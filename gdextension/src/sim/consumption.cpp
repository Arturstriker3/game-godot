// Módulo de domínio: consumo — needs, cestas, alimento, categorias, governo
// e duráveis (S11 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "sim_core.h"

#include "bop.h"
#include "goods_seed.h"
#include "profiling.h"
#include "housing.h"
#include "services_demand.h"
#include "sim_constants.h"
#include "sim_labor.h"
#include "treasury.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ogs {

namespace {
// D-092: elasticidade-preço da demanda por classe de necessidade. A ordem dos
// níveis em needs.json é básico → vida → luxo; qualquer nível além do segundo
// é tratado como luxo (declarado, não inferido de id).
double needs_level_elasticity(int level_index) {
	if (level_index <= 0) {
		return kPriceElasticityBasic;
	}
	if (level_index == 1) {
		return kPriceElasticityLife;
	}
	return kPriceElasticityLuxury;
}
} // namespace

void SimCore::init_pop_needs(Pop& pop) const {
	if (pop.level_want.size() != kMaxNeedsLevels) {
		pop.level_want.assign(kMaxNeedsLevels, 0.0);
	}
	if (pop.level_consumed.size() != kMaxNeedsLevels) {
		pop.level_consumed.assign(kMaxNeedsLevels, 0.0);
	}
	if (pop.level_satisfaction.size() != kMaxNeedsLevels) {
		pop.level_satisfaction.assign(kMaxNeedsLevels, 0.0);
	}
	// F7: gasto por nível (custo unitário da cesta para o teto de renda).
	if (pop.level_spend.size() != kMaxNeedsLevels) {
		pop.level_spend.assign(kMaxNeedsLevels, 0.0);
	}
	// `resize` preserva o prefixo: um bem novo não zera o estoque durável.
	if (pop.durable_stock.size() != static_cast<std::size_t>(std::max(0, ws_.products))) {
		pop.durable_stock.resize(static_cast<std::size_t>(std::max(0, ws_.products)), 0.0);
	}
}

// ------------------------------------------------------------------
// R6a — repartição CORRIGIDA da cesta alimentar (rework.basket_split).
// Diagnóstico: docs/economy/rework/R6a_desenho.md. O caminho antigo (loop
// de `phase_income`) reparte a necessidade por shares e a reduz
// multiplicativamente a cada produto; aqui a alocação é proporcional com
// water-filling determinístico, a elasticidade é POR PRODUTO e o orçamento
// corta na ordem de custo/caloria (substituição declarada). Nenhum bem é
// criado: só se compra até o estoque. Somas sempre em ordem fixa de slot.
// ------------------------------------------------------------------
void SimCore::consume_food_basket_split(City& city, std::size_t city_index,
		double need_total, double& budget, double& consumed, double& spend,
		CityAccumScratch& scratch) {
	const int product_count = ws_.products;
	const int slot_count = static_cast<int>(ws_.food_products.size());
	if (product_count <= 0 || slot_count <= 0) {
		return;
	}
	if (!std::isfinite(need_total) || !(need_total > 1e-12)) {
		return;
	}
	if (!std::isfinite(budget)) {
		budget = 0.0;
	}
	// Linha da cesta: um único registro por PRODUTO (a lista pode repetir um
	// id; o primeiro slot vence — tratar como conjunto, declarado no doc).
	struct BasketRow {
		int slot = -1;
		int product = -1;
		double factor = 0.0;
		double price = 0.0;
		double stock = 0.0;
		double avail_ge = 0.0;   // A_i = S_i * f_i
		double desire_ge = 0.0;  // passo 1: x_i = N * A_i / A
		double buy_tons = 0.0;   // passo 3: x_i * scale_i / f_i
		double cost_per_cal = 0.0;
		double quantity = 0.0;   // financiado (pós-orçamento)
	};
	std::vector<BasketRow> rows;
	rows.reserve(static_cast<std::size_t>(slot_count));
	std::vector<char> seen(static_cast<std::size_t>(product_count), 0);
	double avail_total = 0.0;
	for (int slot = 0; slot < slot_count; ++slot) {
		const int product = food_product(slot);
		if (product < 0 || product >= product_count) {
			continue;
		}
		if (seen[static_cast<std::size_t>(product)] != 0) {
			continue;  // produto duplicado: conjunto (primeiro slot manda)
		}
		seen[static_cast<std::size_t>(product)] = 1;
		BasketRow row;
		row.slot = slot;
		row.product = product;
		row.factor = food_calories(product);
		const Market& market = city.markets[product];
		row.price = market.price;
		row.stock = std::max(0.0, market.stock);
		// Passo 1: produto inválido (fator/preço) ou sem estoque sai do ativo.
		if (!(row.factor > 0.0) || !(row.price > 0.0)
				|| !(row.stock > 0.0)) {
			continue;
		}
		row.avail_ge = row.stock * row.factor;
		if (!std::isfinite(row.avail_ge) || !(row.avail_ge > 0.0)) {
			continue;
		}
		avail_total += row.avail_ge;  // ordem fixa de slot
		rows.push_back(row);
	}
	if (rows.empty() || !std::isfinite(avail_total)
			|| !(avail_total > 0.0)) {
		// A = 0: não há alocação física. A compra é zero e nada é criado; o
		// desejo físico continua publicado no primeiro produto válido (mesmo
		// fallback do caminho legado) para a IA enxergar a falta.
		for (int slot = 0; slot < slot_count; ++slot) {
			const int product = food_product(slot);
			if (product < 0 || product >= product_count) {
				continue;
			}
			const double factor = food_calories(product);
			Market& market = city.markets[product];
			if (!(factor > 0.0) || !(market.price > 0.0)) {
				continue;
			}
			const double desire_tons = need_total / factor;
			market.desired += desire_tons;
			market.latent += desire_tons;
			if (slot < static_cast<int>(city.pop.desired_by_category.size())) {
				city.pop.desired_by_category[static_cast<std::size_t>(slot)]
					+= desire_tons;
			}
			break;
		}
		return;
	}
	// Passo 1: alvo físico proporcional à disponibilidade.
	for (BasketRow& row : rows) {
		row.desire_ge = need_total * (row.avail_ge / avail_total);
	}
	// Passo 2: water-filling determinístico. Cada passada usa o R do INÍCIO
	// (não o decrementa dentro do laço — isso reproduziria o defeito), limita
	// cada produto pelo estoque e redistribui a sobra entre os não saturados.
	std::vector<double> capacity(rows.size());
	std::vector<double> alloc(rows.size(), 0.0);
	for (std::size_t i = 0; i < rows.size(); ++i) {
		capacity[i] = rows[i].avail_ge;
	}
	double remaining = need_total;
	for (std::size_t pass = 0; pass <= rows.size()
			&& remaining > 1e-12; ++pass) {
		double active_total = 0.0;
		for (std::size_t i = 0; i < rows.size(); ++i) {
			if (capacity[i] > 1e-12) {
				active_total += rows[i].avail_ge;
			}
		}
		if (!(active_total > 0.0)) {
			break;
		}
		double assigned = 0.0;
		for (std::size_t i = 0; i < rows.size(); ++i) {
			if (capacity[i] <= 1e-12) {
				continue;
			}
			const double share = remaining * (rows[i].avail_ge / active_total);
			double take = std::min(share, capacity[i]);
			if (!std::isfinite(take) || take < 0.0) {
				take = 0.0;
			}
			alloc[i] += take;
			capacity[i] = std::max(0.0, capacity[i] - take);
			assigned += take;
		}
		if (!(assigned > 0.0)) {
			break;
		}
		remaining = std::max(0.0, remaining - assigned);
	}
	// Passo 3: elasticidade POR PRODUTO (scale_i, como hoje) e orçamento.
	const double available_budget = std::max(0.0, budget);
	double planned = 0.0;
	for (std::size_t i = 0; i < rows.size(); ++i) {
		BasketRow& row = rows[i];
		const double scale = price_demand_scale(
			row.price, base_price(row.product), kPriceElasticityBasic);
		row.buy_tons = (alloc[i] * scale) / row.factor;
		if (!std::isfinite(row.buy_tons) || row.buy_tons < 0.0) {
			row.buy_tons = 0.0;
		}
		row.buy_tons = std::min(row.buy_tons, row.stock);
		row.cost_per_cal = row.price / row.factor;
		planned += row.buy_tons * row.price;
	}
	double money = available_budget;
	std::vector<std::size_t> order(rows.size());
	for (std::size_t i = 0; i < rows.size(); ++i) {
		order[i] = i;
	}
	if (!(planned <= available_budget)) {
		// Substituição por preço DECLARADA: menor custo por caloria primeiro,
		// desempate por slot. O que não couber fica NÃO consumido.
		std::stable_sort(order.begin(), order.end(),
			[&rows](std::size_t a, std::size_t b) {
				const double ca = rows[a].cost_per_cal;
				const double cb = rows[b].cost_per_cal;
				if (ca < cb) {
					return true;
				}
				if (ca > cb) {
					return false;
				}
				return rows[a].slot < rows[b].slot;
			});
		for (const std::size_t index : order) {
			BasketRow& row = rows[index];
			if (row.buy_tons <= 0.0 || !(row.price > 0.0)) {
				continue;
			}
			const double affordable = money / row.price;
			row.quantity = std::max(0.0,
				std::min(row.buy_tons, affordable));
			row.quantity = std::min(row.quantity, row.stock);
			money = std::max(0.0, money - row.quantity * row.price);
		}
	} else {
		// Orçamento cobre o plano: compra o alvo elástico, em ordem de slot.
		for (BasketRow& row : rows) {
			if (!(row.price > 0.0)) {
				continue;
			}
			row.quantity = std::min(row.buy_tons, row.stock);
			row.quantity = std::min(row.quantity, money / row.price);
			row.quantity = std::max(0.0, row.quantity);
			money = std::max(0.0, money - row.quantity * row.price);
		}
	}
	// Publicação e compra em ordem fixa de slot. `desired`/`latent` são o
	// desejo FÍSICO (D-091/D-092); `effective` é só a quantidade financiada.
	const std::size_t n_products = static_cast<std::size_t>(product_count);
	for (BasketRow& row : rows) {
		Market& market = city.markets[row.product];
		const double desire_tons = row.desire_ge / row.factor;
		market.desired += desire_tons;
		market.effective += row.quantity;
		market.latent += std::max(0.0, desire_tons - row.quantity);
		if (row.slot >= 0 && row.slot
				< static_cast<int>(city.pop.desired_by_category.size())) {
			city.pop.desired_by_category[static_cast<std::size_t>(row.slot)]
				+= desire_tons;
		}
		if (row.quantity <= 0.0) {
			continue;
		}
		const double paid = row.quantity * row.price;
		market.stock = std::max(0.0, market.stock - row.quantity);
		market.demand += row.quantity;
		market.sold += row.quantity;
		budget = std::max(0.0, budget - paid);
		spend += paid;
		consumed += row.quantity * row.factor;
		if (row.slot >= 0 && row.slot
				< static_cast<int>(city.pop.consumed_by_category.size())) {
			city.pop.consumed_by_category[static_cast<std::size_t>(row.slot)]
				+= row.quantity;
		}
		city.revenue_by_product[row.product] += paid;
		city.firm_receive(paid);
		const std::size_t index = city_index * n_products
			+ static_cast<std::size_t>(row.product);
		if (index < scratch.consumed_total.size()) {
			scratch.consumed_total[index] += row.quantity;
		}
		if (index < scratch.consumed_today.size()) {
			scratch.consumed_today[index] += row.quantity;
		}
	}
}

// ------------------------------------------------------------------
// F7/F9 — renda das famílias, impostos, transferências e consumo (cesta
// alimentar, níveis de necessidade e classes de renda).
// ------------------------------------------------------------------

void SimCore::phase_income() {
	// 5. Renda das famílias, impostos, transferências e consumo alimentar.
	// S16: a renda/consumo é independente por cidade (escreve só na própria
	// cidade e nos seus mercados; lê só dados globais imutáveis no dia). Os
	// acumuladores (`foreign_cash` = subtração; `consumed_total`/`consumed_today`
	// = somas) vão para um scratch por cidade e são reduzidos em ordem crescente
	// de cidade numa passada serial — a MESMA ordem do loop serial.
	CityAccumScratch scratch;
	scratch.foreign.assign(ws_.cities.size(), 0.0);
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);
	// G4: o buffer de demanda corrente e' runtime; um load o perde e ele
	// reaquece no primeiro consumo (derivado de fluxo, nao vai ao save).
	if (ws_.day0_goods && ws_.day0_realistic && ws_.basket_reanchor
			&& ws_.goods_demand_prev.size()
				!= ws_.cities.size() * n_products) {
		ws_.goods_demand_prev.assign(ws_.cities.size() * n_products, 0.0);
	}
	scratch.consumed_total.assign(ws_.cities.size() * n_products, 0.0);
	scratch.consumed_today.assign(ws_.cities.size() * n_products, 0.0);
	scratch.n_products = n_products;

	// R3d (§2.7, decisao do dono de 28/11/2026): TETOS EM SERIE da renda
	// externa de subsistencia. So com `services_grant`.
	//  1) fluxo:  grant_nominal <= grant_share_cap x M_exX   (0,25%/dia)
	//  2) estoque: P_RoW <= position_cap_multiple x M_exX    (1,0x)
	// `M_exX = M - X` (o credito concedido ao RoW nao encolhe o teto). O corte
	// e progressivo - primeiro os 3 quintis superiores; o piso dos 2 quintis
	// inferiores NUNCA e cortado (o excedente dele, quando o teto prende, e pago
	// pelo Tesouro como transferencia domestica). O orcamento de cada cidade e
	// alocado em ordem de cidade pela fatia do nominal (deterministico) e
	// aplicado em `refresh_strata_income`; o realizado volta em
	// `grant_paid_city_` e o ghost debita exatamente ele.
	const bool grant_caps = ws_.external_rework.services_grant;
	std::vector<double> grant_nominal_city(ws_.cities.size(), 0.0);
	double grant_nominal_total = 0.0;
	if (grant_caps) {
		for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
			const City& city = ws_.cities[ci];
			const double nominal = ws_.external_rework.grant_sunset ? 0.0
				: std::max(0.0, city.simulation_population
					* kExternalIncomePerCapita
					// H5/D-ESC-27: o piso externo acompanha o preco da comida
					// (1,0 com a ancora OFF: bit a bit).
					* ws_.food_price_anchor_applied
					* std::min(city.external_income_index,
						kExternalIncomeIndexCap));
			grant_nominal_city[ci] = nominal;
			grant_nominal_total += nominal;
		}
		const double money = money_total();
		const double position = std::max(0.0, -ws_.foreign_cash);
		const double money_ex_x = money - ws_.foreign_cash;
		const double flow_cap = std::max(0.0,
			ws_.external_rework.grant_share_cap * money_ex_x);
		const double stock_room = std::max(0.0,
			ws_.external_rework.position_cap_multiple * money_ex_x - position);
		const double allowed = std::min(flow_cap, stock_room);
		const bool capped = grant_nominal_total > allowed + 1e-9;
		if (capped && !ws_.external_rework.grant_sunset) {
			ws_.r3.grant_cap_days += 1;
		}
		ws_.r3.grant_nominal = grant_nominal_total;
		ws_.r3.grant_share_of_money = money_ex_x > 0.0
			? grant_nominal_total / money_ex_x : 0.0;
		ws_.r3.position_over_money = money_ex_x > 0.0
			? position / money_ex_x : 0.0;
		grant_budget_city_.assign(ws_.cities.size(), 0.0);
		grant_paid_city_.assign(ws_.cities.size(), 0.0);
		grant_floor_pending_city_.assign(ws_.cities.size(), 0.0);
		for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
			grant_budget_city_[ci] = grant_nominal_total > 1e-9
				? grant_nominal_city[ci] * allowed / grant_nominal_total : 0.0;
		}
	}

	auto process_city = [this, &scratch, n_products, grant_caps,
			&grant_nominal_city](
			std::size_t begin, std::size_t end) {
		for (std::size_t city_index = begin; city_index < end; ++city_index) {
			City& city = ws_.cities[city_index];
		Pop& pop = city.pop;
		pop.capital_income = city.capital_income_next;
		city.capital_income_next = 0.0;
		pop.rent_income = city.rent_income_next;
		city.rent_income_next = 0.0;
		// B7: o imposto incide só sobre a parcela FORMAL do salário. A soma por
		// quintil (e o `pop.taxes`) é calculada em refresh_strata_taxes, que
		// também preenche a renda de mercado dos quintis (com a penalidade
		// informal). Roda aqui, antes de transferências/disponível/gasto.
		refresh_strata_taxes(city);
		// Orçamento público equilibrado: tudo o que é arrecadado volta como
		// transferência. Sem isso, o governo acumula receita e drena demanda.
		pop.transfers = pop.taxes * kTransferShare;
		pop.disposable = std::max(0.0,
			pop.wage_income + pop.capital_income + pop.rent_income
			+ pop.transfers - pop.taxes);
		// Renda externa (serviços urbanos/pesca/turismo): o resto do mundo paga
		// por serviços da cidade. Entra no orçamento das famílias e sai do setor
		// externo — é a renda que financia a importação de alimento onde não há
		// terra produtiva. Não é tributada nem infla a folha doméstica (§20).
		// O índice por cidade vem do PIB PPP per capita da nação (GeographyService,
		// nations.csv), normalizado para média mundial = 1,0; cidade sem índice
		// declarado (cenário sintético, save antigo) mantém a média (1,0).
		//
		// F7 calibração: é um PISO DE SUBSISTÊNCIA, então o índice é limitado à
		// média mundial (kExternalIncomeIndexCap). Escalado até o topo, esse
		// bloco sozinho pagava 3× a cesta completa das famílias dos EUA/DEU e
		// punha o mundo inteiro no nível luxury. A renda acima da subsistência
		// vem do valor adicionado (salário + lucro), medido na cidade.
		pop.external_income = city.simulation_population
			* kExternalIncomePerCapita
			// H5/D-ESC-27: mesmo fator do preco da comida no piso externo.
			* ws_.food_price_anchor_applied
			* std::min(city.external_income_index, kExternalIncomeIndexCap);
		// R3d (§2.7): com os tetos ligados, o pagamento do dia e o do orcamento
		// da cidade (`grant_budget_city_`). Cidade COM estrato aplica o corte
		// progressivo dentro de `refresh_strata_income`; cidade SEM estrato
		// (cenario sintetico) recebe o orcamento proporcional aqui mesmo. O
		// realizado vai para `grant_paid_city_` (o ghost debita so ele).
		if (grant_caps) {
			const double nominal = std::max(0.0, pop.external_income);
			if (pop.strata_ready) {
				// `refresh_strata_income` grava realizado e piso pendente.
			} else if (ws_.external_rework.grant_sunset
					|| grant_nominal_city[city_index] <= 1e-9) {
				pop.external_income = 0.0;
				grant_paid_city_[city_index] = 0.0;
			} else {
				pop.external_income = nominal * std::min(1.0,
					grant_budget_city_[city_index]
						/ grant_nominal_city[city_index]);
				grant_paid_city_[city_index] = pop.external_income;
			}
		}
		pop.disposable += pop.external_income;
		scratch.foreign[city_index] += pop.external_income;

		// Necessidade alimentar do dia em toneladas-equivalentes de grão (B3) e
		// custo EFETIVO da cesta: os preços dos alimentos que a cidade REALMENTE
		// tem em estoque (na proporção de disponibilidade usada na compra) mais
		// o resíduo importado ao CIF conhecido. Antes, o subsídio usava o
		// alimento mais barato do MUNDO — pão/processado sem estoque local — e
		// subestimava em 3-4× o custo do grão da prateleira; a cidade comprava
		// só uma fração da necessidade mesmo gastando todo o orçamento
		// (NGA-LAG, SYR-DAM, SOL-HAR em 365 d).
		pop.need = city.simulation_population * kNeedPerCapita;
		double food_local_cost = 0.0;
		double food_import_cost = 0.0;
		double food_unit_cost = 0.0;
		food_basket_cost(city, pop.need, food_local_cost, food_import_cost,
			food_unit_cost);

		// A renda externa é renda de subsistência: o gasto discricionário em
		// serviços incide só sobre a renda DOMÉSTICA. Sem isso a cidade sem
		// terra gastava 45% da renda externa em serviços e sobrava menos que a
		// cesta (TKM ficava em 64% em 730 d, §20). A comida tem prioridade de
		// ORDENAÇÃO (é comprada antes de life/luxury e o governo cobre o que
		// faltar); o setor de serviços continua sendo a fonte de renda dos
		// empregos residuais, por isso não é zerado pela cesta.
		// F8 — FREIO DE FOME: quando a cidade não consegue cobrir a cesta nem
		// com a poupança mais a renda doméstica do dia, o gasto em serviços só
		// consome o que passar da cesta; sem essa situação, vale a fração de 45%
		// da renda doméstica (comportamento F7), que financia o setor cuja folha
		// e lucro voltam para a POP. A condição é de AFORDABILIDADE, não a
		// satisfação de ontem: cidade nova (sem comida comprada ainda) não pode
		// cair num laço de "sem serviço → sem renda → sem comida".
		// R5b: o Maslow exige as células e as duas curvas declaradas (§2.2).
		// Combinação inválida já foi tratada no load (flag OFF + motivo); aqui
		// o pool sem coortes prontas cai no caminho legado, por cidade.
		const bool maslow_on = ws_.people_rework.maslow
			&& ws_.people_rework.maslow_elasticity_valid
			&& ws_.people_rework.maslow_income_exponent_valid
			&& pop.cohorts_ready
			&& pop.cohorts.size() == static_cast<std::size_t>(kCohortCells);
		if (maslow_on) {
			// O rateio compulsório de 45% MORRE: o degrau 2 é pago depois da
			// comida e da reserva de aluguel, no alocador (mesmo ato de compra).
			pop.service_spend = 0.0;
		} else {
			const double basket_cost = pop.need * food_unit_cost
				* kServiceFoodGuardDays;
			const double domestic_income =
				std::max(0.0, pop.disposable - pop.external_income);
			double service_base = domestic_income;
			if (basket_cost > 0.0 && domestic_income + std::max(0.0, pop.savings)
					< basket_cost) {
				service_base = std::max(0.0, domestic_income - basket_cost);
			}
			pop.service_spend = service_base * kServiceSpendShare;
			city.service_receive(pop.service_spend);
		}
		// R1b: o imposto de renda do modelo e 100% rebatido (kTransferShare=1),
		// entao o liquido e zero; se a politica mudar, o liquido passa a entrar
		// no Tesouro da nacao com a flag ligada.
		const double net_tax = pop.taxes - pop.transfers;
		if (ws_.national_treasury && net_tax > 0.0) {
			treasury::collect(ws_, city.nation, net_tax);
		} else {
			city.government_budget += net_tax;
		}

		// F7 calibração — RENDA POR ESTRATO. A folha por escolaridade vem do
		// mercado de trabalho (já paga e escalada pela liquidez); o lucro vai só
		// para os DONOS (estrato superior); a renda externa de subsistência é
		// uniforme per capita. O orçamento de compra continua sendo o da cidade
		// (o dinheiro é conservado); o que muda por estrato é QUEM pode comprar
		// cada nível de cesta.
		double stratum_pop_sum = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			stratum_pop_sum += std::max(0.0, pop.stratum_population[level]);
		}
		for (int level = 0; level < kEducationLevels; ++level) {
			const double share = stratum_pop_sum > 1e-9
				? std::max(0.0, pop.stratum_population[level]) / stratum_pop_sum
				: 1.0 / double(kEducationLevels);
			pop.stratum_wage_income[level] = pop.wage_income_by_level[level];
			pop.stratum_external_income[level] = pop.external_income * share;
			pop.stratum_capital_income[level] = 0.0;
			pop.stratum_disposable[level] =
				pop.stratum_wage_income[level]
				+ pop.stratum_external_income[level];
		}
		// Lucro (renda de capital) só para os donos: o estrato de escolaridade
		// superior. Dividi-lo igualmente entre toda a POP é o que fazia
		// 832/834 cidades caírem no nível máximo de consumo.
		pop.stratum_capital_income[kEducationLevels - 1] =
			std::max(0.0, pop.capital_income);
		pop.stratum_disposable[kEducationLevels - 1] +=
			std::max(0.0, pop.capital_income);

		// F7 calibração — classes de consumo do dia (Gini declarado ancorado no
		// índice de renda; ver `refresh_income_classes`). Continuam publicadas
		// (contrato de status/UI e testes legados); a B2 NÃO consome mais por
		// elas: o consumo, a poupança e o patrimônio são por QUINTIL.
		refresh_income_classes(city);
		// B2: renda dos cinco quintis a partir dos MESMOS totais do dia
		// (conservação por construção — ver strata.cpp).
		refresh_strata_income(city);
		double cash[kIncomeStrata] = {};
		double food_spend_s[kIncomeStrata] = {};
		double consumed_s[kIncomeStrata] = {};
		double need_s[kIncomeStrata] = {};
		double people_s[kIncomeStrata] = {};
		double people_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			people_s[s] = std::max(0.0, pop.stratum_people[s]);
			people_total += people_s[s];
			// A necessidade alimentar é per capita: cada quintil come a sua.
			need_s[s] = people_s[s] * kNeedPerCapita;
		}
		const bool strata_live = pop.strata_ready && people_total > 1e-9;
		if (strata_live) {
			for (int s = 0; s < kIncomeStrata; ++s) {
				cash[s] = std::max(0.0, pop.stratum_savings[s])
					+ std::max(0.0, pop.stratum_net_income[s])
					- std::max(0.0, pop.stratum_service_spend[s]);
			}
		} else {
			// Cidade sem estrato semeado (não acontece no mundo real; cenário
			// sintético antigo): um único orçamento no quintil do meio, para a
			// fase nunca perder dinheiro.
			cash[kIncomeStrata / 2] = std::max(0.0,
				pop.savings + pop.disposable - pop.service_spend);
		}
		const double cash_start = [&cash]() {
			double total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				total += cash[s];
			}
			return total;
		}();
		auto cash_total = [&cash]() {
			double total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				total += cash[s];
			}
			return total;
		};
		// Subsídio de subsistência: o governo garante a cesta alimentar mínima
		// de quem não a alcança. O valor sai do orçamento público e entra nos
		// estratos com maior FALTA para a cesta (proporcional), de forma
		// determinística. Primeiro a parcela que está na prateleira; depois o
		// resíduo importado ao CIF conhecido.
		double basket_short[kIncomeStrata] = {};
		double basket_short_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double target = need_s[s] * food_unit_cost
				* kServiceFoodGuardDays;
			basket_short[s] = std::max(0.0, target - cash[s]);
			basket_short_total += basket_short[s];
		}
		auto add_cash = [&](double amount) {
			if (amount <= 0.0) {
				return;
			}
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = basket_short_total > 1e-9
					? basket_short[s] / basket_short_total
					: (people_total > 1e-9
						? people_s[s] / people_total
						: 1.0 / double(kIncomeStrata));
				cash[s] += amount * share;
			}
		};
		double food_topup_local = 0.0;
		if (food_local_cost > 0.0 && cash_total() < food_local_cost) {
			food_topup_local = std::min(food_local_cost - cash_total(),
				std::max(0.0, city.government_budget));
			if (food_topup_local > 0.0) {
				add_cash(food_topup_local);
				city.government_budget -= food_topup_local;
				pop.transfers += food_topup_local;
			}
		}
		double food_topup_import = 0.0;
		if (food_import_cost > 0.0) {
			const double own_left = std::max(0.0, cash_total() - food_local_cost);
			const double shortfall = std::max(0.0, food_import_cost - own_left);
			food_topup_import = std::min(shortfall,
				std::max(0.0, city.government_budget));
			if (food_topup_import > 0.0) {
				// Fica com as famílias: a importação é paga na fase 6 com
				// `pop.savings` quando firma e governo não cobrem.
				add_cash(food_topup_import);
				city.government_budget -= food_topup_import;
				pop.transfers += food_topup_import;
			}
		}

		// Consumo alimentar (B2). A cesta é comprada do orçamento AGREGADO da
		// cidade — as famílias compartilham a mesa (era assim no modelo anterior,
		// e é o que evita o pobre passar fome enquanto o rico tem caixa parado).
		// Cada quintil consome a MESMA necessidade per capita; o CUSTO é
		// atribuído por pessoa, então a fração da renda gasta em comida cai com
		// o estrato sem racionar o acesso à prateleira. O dinheiro sai do caixa
		// dos quintis na proporção do caixa de cada um.
		double consumed = 0.0;      // toneladas-equivalentes de grão
		double food_spend = 0.0;
		double total_avail = 0.0;
		std::vector<double> avail_ge(ws_.food_products.size(), 0.0);
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			avail_ge[slot] = city.markets[product].stock * food_calories(product);
			total_avail += avail_ge[slot];
		}
		double remaining_need_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			remaining_need_total += need_s[s];
		}
		double food_budget = cash_total();
		if (!ws_.basket_split) {
		for (int slot = 0;
				slot < static_cast<int>(ws_.food_products.size())
				&& remaining_need_total > 1e-12; ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (factor <= 0.0) {
				continue;
			}
			Market& market = city.markets[product];
			const double price = market.price;
			if (price <= 0.0) {
				continue;
			}
			double want_ge = total_avail > 0.0
				? remaining_need_total * (avail_ge[slot] / total_avail)
				: (slot == 0 ? remaining_need_total : 0.0);
			want_ge = std::min(want_ge, remaining_need_total);
			// D-092: o desejo publicado (`desired`) mantém a regra da D-091
			// (limitado pelo orçamento, sinal da IA); a quantidade COMPRADA ao
			// preço corrente leva a elasticidade de básico.
			const double need_tons = want_ge / factor;
			double desired_tons = need_tons;
			if (desired_tons * price > food_budget) {
				desired_tons = std::max(0.0, food_budget) / price;
			}
			if (desired_tons <= 1e-12) {
				continue;
			}
			const double demand_scale = price_demand_scale(
				price, base_price(product), kPriceElasticityBasic);
			const double buy_tons = desired_tons * demand_scale;
			market.desired += desired_tons;
			// D-091: a comida é financiada (desired_tons já vem limitado pelo
			// orçamento), então entra integral na pressão de preço — menos a
			// elasticidade de básico (D-092).
			market.effective += std::max(0.0, buy_tons);
			pop.desired_by_category[slot] += desired_tons;
			const double quantity = std::min(buy_tons, market.stock);
			if (quantity <= 0.0) {
				continue;
			}
			const double paid = quantity * price;
			market.stock -= quantity;
			market.demand += quantity;
			market.sold += quantity;
			food_budget -= paid;
			food_spend += paid;
			consumed += quantity * factor;
			pop.consumed_by_category[slot] += quantity;
			city.revenue_by_product[product] += paid;
			city.firm_receive(paid);
			scratch.consumed_total[city_index * n_products
				+ static_cast<std::size_t>(product)] += quantity;
			scratch.consumed_today[city_index * n_products
				+ static_cast<std::size_t>(product)] += quantity;
			remaining_need_total -= quantity * factor;
		}
		} else {
			// R6a (rework.basket_split): repartição corrigida. O caminho
			// antigo acima continua intocado atrás do if; este só roda com a
			// flag ligada. `desired`/`latent` recebem o desejo físico e
			// `effective` a quantidade financiada (D-091/D-092).
			consume_food_basket_split(city, city_index, remaining_need_total,
				food_budget, consumed, food_spend, scratch);
		}
		// Atribuição por pessoa: necessidade e custo da cesta.
		pop.need = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			pop.need += need_s[s];
		}
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double share = pop.need > 1e-9
				? need_s[s] / pop.need : 0.0;
			consumed_s[s] = consumed * share;
			food_spend_s[s] = food_spend * share;
		}
		{
			const double cash_before = cash_total();
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = cash_before > 1e-9
					? std::max(0.0, cash[s]) / cash_before : 0.0;
				cash[s] = std::max(0.0, cash[s] - food_spend * share);
			}
		}
		// F9 — PISO DE SUBSISTÊNCIA AGRÍCOLA (autoconsumo em espécie). Só age
		// quando a cidade NÃO conseguiu cobrir a cesta: as famílias agrícolas
		// comem da própria produção, limitado pela necessidade das famílias e
		// por uma fração da produção local. O alimento sai do ESTOQUE
		// (conservação): não é comprado, então não há pagamento nem criação de
		// comida.
		double in_kind = 0.0;
		double remaining_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			remaining_total += std::max(0.0, need_s[s] - consumed_s[s]);
		}
		if (remaining_total > 1e-9 && city.agri_output_tons > 0.0
				&& city.sector_workers[0] > 0.0) {
			const double farm_household_size = std::clamp(
				city.simulation_population
					/ std::max(city.pop.labor_force, 1e-9), 1.0, 6.0);
			const double household_need = city.sector_workers[0]
				* farm_household_size * kNeedPerCapita;
			// G: com plano sazonal a produção do dia é a da SAFRA (média anual
			// em t/dia), não a capacidade nominal da fazenda — o autoconsumo não
			// pode drenar um estoque que a lavoura só repõe na colheita.
			const double farm_output = city.agri_seasonal_daily > 0.0
				? city.agri_seasonal_daily : city.agri_output_tons;
			const double own_production = farm_output
				* ws_.agri_own_consumption_share;
			in_kind = std::min(
				std::min(remaining_total, household_need), own_production);
			double left = in_kind;
			for (int slot = 0;
					slot < static_cast<int>(ws_.food_products.size())
					&& left > 1e-12; ++slot) {
				const int product = food_product(slot);
				const double factor = food_calories(product);
				if (factor <= 0.0) {
					continue;
				}
				Market& market = city.markets[product];
				const double available = std::max(0.0, market.stock * factor);
				const double take = std::min(left, available);
				if (take <= 1e-12) {
					continue;
				}
				const double tons = take / factor;
				market.stock = std::max(0.0, market.stock - tons);
				pop.consumed_by_category[slot] += tons;
				// G: consumo em espécie medido à parte (o `consumed_by_category`
				// mistura compra de mercado + em espécie; a conta da entressafra
				// precisa separar as duas).
				if (slot < kMaxFoodProducts) {
					city.agri_in_kind[slot] += tons;
				}
				scratch.consumed_total[city_index * n_products
					+ static_cast<std::size_t>(product)] += tons;
				scratch.consumed_today[city_index * n_products
					+ static_cast<std::size_t>(product)] += tons;
				left -= take;
			}
			in_kind -= left;
			consumed += in_kind;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = pop.need > 1e-9
					? need_s[s] / pop.need : 0.0;
				consumed_s[s] += in_kind * share;
			}
		}
		city.in_kind_food = in_kind;
		for (int s = 0; s < kIncomeStrata; ++s) {
			pop.stratum_need[s] = need_s[s];
			pop.stratum_food_spend[s] = food_spend_s[s];
			pop.stratum_consumed[s] = consumed_s[s];
		}
		pop.consumed = consumed;
		pop.food_spend = food_spend;
		pop.satisfaction = pop.need > 0.0
			? std::clamp(consumed / pop.need, 0.0, 1.0) : 1.0;
		// B7: a mortalidade mensal roda ANTES da renda (usa a satisfação de
		// ontem); guarda o retrato do dia para o próximo fechamento.
		pop.satisfaction_prev = pop.satisfaction;
		// B7: inflação de comida do fechamento mensal (cadência A6): o primeiro
		// fechamento só grava a referência; os seguintes publicam a variação.
		if (cadence_due(ws_.day, city_index, ws_.cadence.monthly_period)) {
			if (pop.food_price_ref <= 0.0) {
				pop.food_price_ref = food_unit_cost;
				pop.food_inflation_month = 0.0;
			} else if (pop.food_price_ref > 0.0) {
				pop.food_inflation_month = food_unit_cost
					/ pop.food_price_ref - 1.0;
				pop.food_price_ref = food_unit_cost;
			}
		}

		// Subsídio de subsistência LOCAL não gasto volta ao governo: sem isso, a
		// cidade sem estoque de alimento convertia o subsídio em poupança e ele
		// acabava financiando life/luxury (dinheiro conservado, mas fora do
		// destino). A parcela de IMPORTAÇÃO não volta: ela precisa continuar com
		// as famílias até a fase 6 pagar a carga.
		if (food_topup_local > 0.0) {
			// Devolve no máximo o que SOBROU em caixa: a sobra é o top-up (o
			// último dinheiro a entrar). Devolver `top-up − sobra` devolvia
			// justamente o que foi gasto em comida — dinheiro criado
			// (ERI-KER, dia 74: 14,23 XGS).
			double refunded = std::min(food_topup_local,
				std::max(0.0, cash_total()));
			double left = refunded;
			for (int s = 0; s < kIncomeStrata && left > 1e-12; ++s) {
				int top = 0;
				for (int t = 1; t < kIncomeStrata; ++t) {
					if (cash[t] > cash[top]) {
						top = t;
					}
				}
				const double take = std::min(left, std::max(0.0, cash[top]));
				cash[top] = std::max(0.0, cash[top] - take);
				left -= take;
			}
			refunded -= left;
			if (refunded > 0.0) {
				city.government_budget += refunded;
				pop.transfers -= refunded;
			}
		}

		// F3: necessidades em três níveis (basic/life/luxury) POR ESTRATO. O
		// orçamento é sequencial: o alimento já foi pago; aqui entram as demais
		// categorias do basic, depois life e por último luxury. O teto de cada
		// quintil vem da sua renda per capita aos preços de hoje.
		if (ws_.needs_loaded) {
			// Duráveis: descarte com perda de durable_replacement_per_year.
			for (int product = 0; product < ws_.products; ++product) {
				if (product < static_cast<int>(pop.durable_stock.size())
						&& product < static_cast<int>(ws_.product_durable.size())
						&& ws_.product_durable[static_cast<std::size_t>(product)] != 0) {
					pop.durable_stock[static_cast<std::size_t>(product)] =
						std::max(0.0,
							pop.durable_stock[static_cast<std::size_t>(product)]
							* (1.0 - ws_.durable_decay));
				}
			}
			// Teto de consumo por quintil: custo acumulado da cesta aos preços
			// de hoje contra a renda per capita do estrato. O nível vale para
			// o gasto; a falta de renda NÃO inventa consumo com poupança.
			double cumulative_cost[kMaxNeedsLevels] = {};
			{
				double running_cost = 0.0;
				const double basket_population =
					std::max(1e-9, city.simulation_population);
				for (int level_index = 0;
						level_index < static_cast<int>(ws_.needs_levels.size())
						&& level_index < kMaxNeedsLevels; ++level_index) {
					running_cost += level_basket_cost(city, level_index);
					cumulative_cost[level_index] = running_cost / basket_population;
				}
			}
			// R5b (R5-D7): colchão de 6 MESES = 180 dias de cesta COMPLETA
			// (degraus 0 e 2..4; aluguel fora), aos preços do dia. O plano
			// §2.2 escreve `(cushion_months / 12) · cesta_mensal`, que dá meio
			// mês — a decisão do dono é 6 meses; a unidade implementada é
			// `cushion_months × 30` dias. Com maslow OFF fica `kFoodReserveDays`
			// (3650) e o mundo é bit a bit o de antes.
			const double cushion_days = ws_.people_rework.cushion_months * 30.0;
			const double full_basket_pc = maslow_on
				? full_basket_daily_pc(city, food_unit_cost) : 0.0;
			int level_cap[kIncomeStrata] = {};
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double per_capita = people_s[s] > 1e-9
					? std::max(0.0, pop.stratum_net_income[s]) / people_s[s]
					: 0.0;
				for (int level_index = 0;
						level_index < static_cast<int>(ws_.needs_levels.size())
						&& level_index < kMaxNeedsLevels; ++level_index) {
					if (per_capita + 1e-12 >= cumulative_cost[level_index]
							* ws_.income_basket_margin) {
						level_cap[s] = level_index + 1;
					} else {
						break;
					}
				}
				pop.stratum_level[s] = level_cap[s];
			}
			// Reserva de comida, aluguel e poupança-alvo: o que o estrato NÃO
			// pode gastar em life/luxury hoje. O aluguel é reservado por
			// inquilino (posse do §19 por estrato) e a poupança-alvo é a taxa
			// do quintil × ciclo de vida (B1) sobre a renda acima de comida e
			// aluguel. Reservar não gasta: fica na poupança do estrato.
			const double rent_obligation =
				housing::daily_rent_obligation(ws_, city_index);
			double tenant_weight[kIncomeStrata] = {};
			double tenant_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				tenant_weight[s] = people_s[s] * std::clamp(
					pop.stratum_tenure[s][TENURE_RENT], 0.0, 1.0);
				tenant_total += tenant_weight[s];
			}
			double needs_budget[kIncomeStrata] = {};
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double rent_reserve = tenant_total > 1e-9
					? rent_obligation * tenant_weight[s] / tenant_total : 0.0;
				pop.stratum_rent_bill[s] = rent_reserve;
				const double food_reserve = maslow_on
					? cushion_days * full_basket_pc * people_s[s]
					: need_s[s] * kFoodReserveDays * food_unit_cost;
				const double protected_savings = std::min(
					std::max(0.0, pop.stratum_savings[s]), food_reserve);
				const double saving_target = pop.stratum_saving_rate[s]
					* std::max(0.0, pop.stratum_net_income[s]
						- food_spend_s[s] - rent_reserve);
				needs_budget[s] = std::max(0.0, cash[s]
					- protected_savings - rent_reserve - saving_target);
			}
			double needs_spent = 0.0;
			double spend_s[kIncomeStrata] = {};
			for (double& level_spend : pop.level_spend) {
				level_spend = 0.0;
			}
			if (maslow_on) {
				allocate_maslow(city, city_index, scratch, cumulative_cost,
					need_s, consumed_s, people_s, people_total, food_spend_s,
					needs_budget, food_unit_cost, spend_s, needs_spent);
			} else {
				double weighted = 0.0;
				double weight_sum = 0.0;
				double spend_total_prev = 0.0;
				for (int level_index = 0;
						level_index < static_cast<int>(ws_.needs_levels.size())
						&& level_index < kMaxNeedsLevels; ++level_index) {
					const NeedsLevel& level =
						ws_.needs_levels[static_cast<std::size_t>(level_index)];
					double level_want = 0.0;
					double level_got = 0.0;
					if (level_index == 0) {
						pop.level_spend[0] += food_spend;
					}
					for (int s = 0; s < kIncomeStrata; ++s) {
						if (people_s[s] <= 1e-9) {
							continue;
						}
						const bool affordable = level_index == 0
							|| level_index + 1 <= level_cap[s];
						for (const NeedsCategory& category : level.categories) {
							// A cesta alimentar básica tem laço próprio (validado) e
							// já foi consumida acima; reaproveita `need/consumed` do
							// estrato para não cobrar duas vezes a mesma refeição.
							if (level_index == ws_.needs_food_level
									&& category.id == std::string("food")) {
								level_want += need_s[s];
								level_got += consumed_s[s];
								continue;
							}
							const double want_ge = category.per_capita_day * people_s[s];
							level_want += want_ge;
							if (!affordable) {
								// Renda insuficiente: não compra (o consumo efetivo
								// respeita a renda), mas a NECESSIDADE entra no
								// mercado como desejo — o sinal de escassez da IA.
								register_category_demand(city, category, want_ge);
								continue;
							}
							level_got += consume_category(
								city, category, want_ge, needs_budget[s], spend_s[s],
								scratch, city_index,
								needs_level_elasticity(level_index));
						}
					}
					double spend_level = 0.0;
					for (int s = 0; s < kIncomeStrata; ++s) {
						spend_level += spend_s[s];
					}
					needs_spent = spend_level;
					pop.level_spend[level_index] += spend_level - spend_total_prev;
					spend_total_prev = spend_level;
					pop.level_want[level_index] = level_want;
					pop.level_consumed[level_index] = level_got;
					const double satisfaction = level_want > 0.0
						? std::clamp(level_got / level_want, 0.0, 1.0) : 0.0;
					pop.level_satisfaction[level_index] = satisfaction;
					if (level_want > 0.0 && level.weight > 0.0) {
						weighted += satisfaction * level.weight;
						weight_sum += level.weight;
					}
				}
				pop.needs_satisfaction = weight_sum > 0.0
					? std::clamp(weighted / weight_sum, 0.0, 1.0) : 0.0;
				// F8: gancho de saúde privada.
				pop.needs_satisfaction = std::clamp(pop.needs_satisfaction
					+ kServiceHealthSatisfactionBonus * city.private_health_cover,
					0.0, 1.0);
				// Nível alcançado = maior nível com pelo menos metade da cesta.
				pop.needs_level = 0;
				for (int level_index = 0;
						level_index < static_cast<int>(ws_.needs_levels.size())
						&& level_index < kMaxNeedsLevels; ++level_index) {
					if (pop.level_satisfaction[level_index] >= 0.5) {
						pop.needs_level = level_index + 1;
					} else {
						break;
					}
				}
				pop.needs_spend = needs_spent;
			}
			// A sobra do orçamento de necessidades (o que não foi gasto) fica
			// com o estrato como poupança; o gasto efetivo já saiu de
			// `needs_budget` por referência.
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double spent = spend_s[s];
				cash[s] = std::max(0.0, cash[s] - spent);
			}
			// Fatia da POP em cada nível de consumo alcançado (por quintil).
			for (int level_index = 0; level_index < kIncomeLevels;
					++level_index) {
				pop.income_level_share[level_index] = 0.0;
			}
			const double city_population = city.simulation_population;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const int reached = std::clamp(level_cap[s], 0, kIncomeLevels - 1);
				pop.income_level_share[reached] += people_s[s];
			}
			double population_seen = 0.0;
			int median_level = 0;
			bool median_found = false;
			for (int level_index = 0; level_index < kIncomeLevels;
					++level_index) {
				const double share = city_population > 1e-9
					? pop.income_level_share[level_index] / city_population : 0.0;
				pop.income_level_share[level_index] = std::clamp(share, 0.0, 1.0);
				if (!median_found) {
					population_seen += pop.income_level_share[level_index]
						* city_population;
					if (population_seen >= city_population * 0.5) {
						median_level = level_index;
						median_found = true;
					}
				}
			}
			pop.income_level = median_level;
		} else {
			// Sem needs.json (AGRIA/PORTUS e saves antigos): um único nível,
			// exatamente o comportamento validado.
			pop.needs_satisfaction = pop.satisfaction;
			pop.level_want[0] = pop.need;
			pop.level_consumed[0] = pop.consumed;
			pop.level_satisfaction[0] = pop.satisfaction;
			pop.needs_level = pop.satisfaction >= 0.5 ? 1 : 0;
			for (int level_index = 0; level_index < kIncomeLevels;
					++level_index) {
				pop.income_level_share[level_index] = 0.0;
			}
			pop.income_level_share[pop.income_level] = 1.0;
		}
		// Consumo institucional do Estado (paper/computer) — decisão §12.10.
		consume_government(city, scratch, city_index);
		// Fecha a poupança: a soma dos quintis É o escalar da cidade.
		pop.savings = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (pop.strata_ready) {
				pop.stratum_savings[s] = std::max(0.0, cash[s]);
				pop.savings += pop.stratum_savings[s];
			} else {
				pop.savings += std::max(0.0, cash[s]);
			}
		}
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city);

	// Redução serial em ordem crescente de cidade (a ordem do loop serial).
	double grant_paid_total = 0.0;
	double grant_treasury_total = 0.0;
	double grant_uncovered_total = 0.0;
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		// R3.0 (sonda): renda externa de subsistencia -> debito no fantasma.
		// R3d: com os tetos ligados o debito e o REALIZADO (o que os quintis
		// receberam), nunca o nominal.
		const double foreign_paid = grant_caps
			? grant_paid_city_[city_index] : scratch.foreign[city_index];
		// R3e (§2.6/§2.7): a renda de subsistencia e' uma LINHA do BoP -
		// transferencia recebida (+G no CA) financiada pelo fantasma (dF = -G;
		// X -= G). O piso pago pelo Tesouro e' transferencia DOMESTICA e nao
		// passa por aqui.
		bop::note_x(ws_, ws_.cities[city_index].nation,
			"subsistence_transfer", -foreign_paid, foreign_paid, 0.0);
		if (ws_.r3.enabled) {
			ws_.r3.note("subsistence_grant",
				ws_.cities[city_index].nation, foreign_paid);
		}
		ws_.foreign_cash -= foreign_paid;
		grant_paid_total += foreign_paid;
		// R3d (§2.7): piso dos 2 quintis inferiores que o teto prendeu -> pago
		// pelo Tesouro como transferencia DOMESTICA (nao cresce a posicao
		// externa). Sem caixa no Tesouro, nada e creditado: o valor fica em
		// `floor_uncovered` (nunca dinheiro inventado).
		if (grant_caps && grant_floor_pending_city_[city_index] > 1e-9) {
			City& city = ws_.cities[city_index];
			const double pending = grant_floor_pending_city_[city_index];
			const double paid = treasury::spend(ws_, city.nation, pending);
			if (paid > 0.0) {
				Pop& pop = city.pop;
				if (pop.strata_ready) {
					const double p0 = std::max(0.0, pop.stratum_people[0]);
					const double p1 = std::max(0.0, pop.stratum_people[1]);
					const double people = p0 + p1;
					if (people > 1e-9) {
						pop.stratum_savings[0] += paid * p0 / people;
						pop.stratum_savings[1] += paid * p1 / people;
					}
				}
				pop.savings += paid;
				grant_treasury_total += paid;
			}
			grant_uncovered_total += pending - paid;
		}
		for (int product = 0; product < ws_.products; ++product) {
			ws_.consumed_total[product] += scratch.consumed_total[
				city_index * n_products + static_cast<std::size_t>(product)];
			ws_.consumed_today[product] += scratch.consumed_today[
				city_index * n_products + static_cast<std::size_t>(product)];
		}
	}
	if (grant_caps) {
		ws_.r3.grant_paid = grant_paid_total;
		ws_.r3.grant_treasury = grant_treasury_total;
		ws_.r3.grant_uncovered = grant_uncovered_total;
		ws_.r3.grant_bound_by_floor = grant_uncovered_total > 0.0
			|| grant_treasury_total > 0.0;
	}

	OGS_SIM_PHASE_LAP(kPhaseIncome);
}
double SimCore::level_basket_cost(const City& city,
		int level_index) const {
	if (level_index < 0
			|| level_index >= static_cast<int>(ws_.needs_levels.size())) {
		return 0.0;
	}
	const NeedsLevel& level =
		ws_.needs_levels[static_cast<std::size_t>(level_index)];
	const double population = std::max(0.0, city.simulation_population);
	double cost = 0.0;
	for (const NeedsCategory& category : level.categories) {
		double want = category.per_capita_day * population;
		if (want <= 0.0) {
			continue;
		}
		// Duráveis comprados com poupança: a quantidade declarada é a posse e o
		// fluxo diário de renda precisa cobrir apenas a REPOSIÇÃO anual
		// (`durable_replacement_per_year`), não uma compra por mês. Sem isso o
		// telefone (0,000225 t/mês) custava ~1/3 de toda a renda diária e
		// travava life/luxury em qualquer nação.
		const double replacement = std::clamp(ws_.durable_decay * 365.0, 0.0, 0.99);
		double cheapest = 0.0;  // preço por tonelada-equivalente
		bool has_durable = false;
		double cheapest_durable = 0.0;
		for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
			const int product = category.substitutes[slot];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			const double factor = category.equivalence[slot];
			if (factor <= 0.0) {
				continue;
			}
			const double price = city.markets[product].price;
			if (price <= 0.0) {
				continue;
			}
			const double per_ge = price / factor;
			const bool durable =
				product < static_cast<int>(ws_.product_durable.size())
				&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
			if (durable) {
				if (!has_durable || per_ge < cheapest_durable) {
					has_durable = true;
					cheapest_durable = per_ge;
				}
				continue;
			}
			if (cheapest <= 0.0 || per_ge < cheapest) {
				cheapest = per_ge;
			}
		}
		if (cheapest > 0.0) {
			cost += want * cheapest;
		} else if (has_durable) {
			// Só há substituto durável: cobra a reposição, não a posse inteira.
			cost += want * (replacement / 12.0) * cheapest_durable;
		}
	}
	return cost;
}
double SimCore::category_basket_cost_per_capita(const City& city,
		const NeedsCategory& category) const {
	// Mesma escolha de `level_basket_cost` (menor preço por unidade de
	// equivalência; durável cobra a reposição anual), mas devolvendo o custo
	// por unidade de `per_capita_day` — usado SÓ no colchão do R5b.
	const double replacement = std::clamp(ws_.durable_decay * 365.0, 0.0, 0.99);
	double cheapest = 0.0;
	double cheapest_durable = 0.0;
	bool has_durable = false;
	for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double factor = category.equivalence[slot];
		if (factor <= 0.0) {
			continue;
		}
		const double price = city.markets[product].price;
		if (price <= 0.0) {
			continue;
		}
		const double per_ge = price / factor;
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		if (durable) {
			if (!has_durable || per_ge < cheapest_durable) {
				has_durable = true;
				cheapest_durable = per_ge;
			}
			continue;
		}
		if (cheapest <= 0.0 || per_ge < cheapest) {
			cheapest = per_ge;
		}
	}
	if (cheapest > 0.0) {
		return cheapest;
	}
	if (has_durable) {
		return (replacement / 12.0) * cheapest_durable;
	}
	return 0.0;
}
double SimCore::full_basket_daily_pc(const City& city,
		double food_unit_cost) const {
	// Composição declarada (R5-D7/§2.2): comida do degrau 0 aos preços do dia
	// MAIS as categorias não-alimentares dos níveis 0..2 (serviços básicos,
	// conforto e luxo). O aluguel (degrau 1) NÃO entra: é reserva, não cesta.
	double cost = std::max(0.0, kNeedPerCapita) * std::max(0.0, food_unit_cost);
	const int levels = std::min(static_cast<int>(ws_.needs_levels.size()),
		kMaxNeedsLevels);
	for (int level_index = 0; level_index < levels; ++level_index) {
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		for (const NeedsCategory& category : level.categories) {
			if (level_index == ws_.needs_food_level
					&& category.id == std::string("food")) {
				continue;
			}
			cost += std::max(0.0, category.per_capita_day)
				* category_basket_cost_per_capita(city, category);
		}
	}
	return cost;
}
void SimCore::allocate_maslow(City& city, std::size_t city_index,
		CityAccumScratch& scratch, const double* cumulative_cost,
		const double* need_s, const double* consumed_s,
		const double* people_s, double people_total,
		const double* food_spend_s, const double* needs_budget,
		double food_unit_cost, double* spend_s, double& needs_spent) {
	(void)food_unit_cost;
	Pop& pop = city.pop;
	const PeopleRework& pr = ws_.people_rework;
	const double eps = 1e-9;
	const int needs_levels = std::min(
		static_cast<int>(ws_.needs_levels.size()), kMaxNeedsLevels);

	for (int k = 0; k < kMaslowLevels; ++k) {
		pop.maslow_spend[k] = 0.0;
		pop.maslow_level[k] = 0.0;
		pop.maslow_service_money[k] = 0.0;
	}

	double ref_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		ref_total += std::max(0.0, needs_budget[s]);
	}
	const double ref_pool = people_total > eps
		? ref_total / people_total : 0.0;

	// Alvos por estrato (degraus 2, 3 e 4) e demandas por estrato, rateados às
	// células por população (R5_plano.md §2.2). A célula é o eixo elástico: a
	// fatia depende da renda per capita DELA contra o orçamento médio do pool.
	double target[3][kIncomeStrata] = {};
	double demand_basic[kIncomeStrata] = {};
	double demand_life[kIncomeStrata] = {};
	double demand_lux[kIncomeStrata] = {};
	long long cell_count = 0;
	double max_budget_error = 0.0;
	const double cost0 = cumulative_cost[0];
	const double cost_life = std::max(0.0,
		cumulative_cost[1] - cumulative_cost[0]);
	const double cost_lux = std::max(0.0,
		cumulative_cost[2] - cumulative_cost[1]);
	for (int band = 0; band < kCohortBands; ++band) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			const CohortCell& cell = pop.cohorts[static_cast<std::size_t>(
				band * kIncomeStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= eps || people_s[s] <= eps) {
				continue;
			}
			const double R = std::max(0.0, needs_budget[s]) * p / people_s[s];
			const double cesta_pc = food_spend_s[s] / people_s[s];
			const double rent_pc = pop.stratum_rent_bill[s] / people_s[s];
			const double renda_pc = R / p;
			const double ratio = std::clamp(
				renda_pc / std::max(ref_pool, 1e-6), 1e-6, 1e4);
			double share[3];
			for (int k = 0; k < 3; ++k) {
				share[k] = std::clamp(
					pr.maslow_elasticity[k] * std::pow(ratio,
						std::max(0.0, pr.maslow_income_exponent[k])),
					0.0, 1.0);
			}
			const double d_basic = std::max(0.0, cost0 - cesta_pc - rent_pc)
				* p;
			const double d_life = cost_life * p;
			const double d_lux = cost_lux * p;
			const double g_basic = std::min(d_basic, share[0] * R);
			const double rest_basic = std::max(0.0, R - g_basic);
			const double g_life = std::min(d_life, share[1] * rest_basic);
			const double g_lux = std::min(d_lux,
				share[2] * std::max(0.0, rest_basic - g_life));
			target[0][s] += g_basic;
			target[1][s] += g_life;
			target[2][s] += g_lux;
			demand_basic[s] += d_basic;
			demand_life[s] += d_life;
			demand_lux[s] += d_lux;
			const double overspend = (g_basic + g_life + g_lux) - R;
			max_budget_error = std::max(max_budget_error,
				std::max(0.0, overspend) / std::max(1.0, std::fabs(R)));
			++cell_count;
		}
	}

	// Degraus 0 e 1 fecham por construção com os agregados que já existem:
	// comida comprada e reserva de aluguel (o MESMO número, não uma cópia).
	double rent_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		rent_total += std::max(0.0, pop.stratum_rent_bill[s]);
	}
	pop.maslow_spend[0] = pop.food_spend;
	pop.maslow_spend[1] = rent_total;

	// ESCALA §13.10/§13.11 (rework.basket_reanchor): re-ancora da cesta
	// NAO-SERVICO. `t` = food/HFCE e `sigma` = service/HFCE sao DADO ICP; o
	// aluguel vem do modelo de moradia; `F` e' a comida realizada. O alvo de
	// bens `G = (1-t-sigma)/t * F - aluguel` e' um VALOR (nao uma constante):
	// a quantidade comprada e' derivada dele aos precos correntes. Onde o
	// orcamento nao cobre, `B` e `H` caem JUNTOS (realizacao proporcional) e a
	// carencia e' publicada; nunca se inventa renda. OFF = caminho legado.
	bool reanchor_active = false;
	bool reanchor_valid = false;
	services_demand::BasketAnchorPlan reanchor_plan;
	double reanchor_food_total = 0.0;
	double reanchor_scale[2][kIncomeStrata] = {};
	// G5 (§17.4.1): split COICOP do `B_n`. O alvo de valor de cada estrato
	// (`reanchor_goods_raw`) e o orcamento factivel (`reanchor_goods_budget`)
	// sao distribuidos pelas shares da nacao; sem dado da nacao o caminho
	// existente (massa do needs.json) continua, declarado.
	double reanchor_goods_raw[kIncomeStrata] = {};
	double reanchor_goods_budget[kIncomeStrata] = {};
	const std::vector<double>* reanchor_shares = nullptr;
	bool reanchor_g5 = false;
	if (ws_.basket_reanchor && ws_.day0_realistic) {
		const double food_share = nation_food_share(city);
		const double service_share = nation_service_share(city);
		double budget_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			reanchor_food_total += std::max(0.0, food_spend_s[s]);
			budget_total += std::max(0.0, needs_budget[s]);
		}
		reanchor_plan = services_demand::basket_anchor(reanchor_food_total,
			rent_total, service_share, food_share, budget_total);
		reanchor_valid = reanchor_plan.valid;
		reanchor_active = true;
		if (reanchor_valid) {
			// Distribuicao da CARENCIA por estrato pelo water-filling: o
			// desejo (alvo bruto) alimenta o mercado mesmo sem renda; o
			// orcamento factivel e' o que cada quintil pode pagar hoje.
			double weight[kIncomeStrata] = {};
			double weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				weight[s] = std::max(0.0, food_spend_s[s])
					+ std::max(0.0, pop.stratum_rent_bill[s]);
				weight_total += weight[s];
			}
			if (!(weight_total > eps)) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					weight[s] = std::max(0.0, target[1][s])
						+ std::max(0.0, target[2][s]);
					weight_total += weight[s];
				}
			}
			if (!(weight_total > eps)) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					weight[s] = 1.0;
				}
				weight_total = static_cast<double>(kIncomeStrata);
			}
			double cap[kIncomeStrata] = {};
			double goods_budget_s[kIncomeStrata] = {};
			for (int s = 0; s < kIncomeStrata; ++s) {
				cap[s] = std::max(0.0, needs_budget[s]);
			}
			services_demand::water_fill(reanchor_plan.goods_feasible,
				weight, cap, kIncomeStrata, goods_budget_s);
			// G5: shares COICOP por produto da nacao. Soma 1 no loader; a
			// verificacao aqui impede um arquivo corrompido de virar regra.
			if (ws_.day0_goods) {
				const auto found = ws_.goods_consumption_shares.find(
					city.nation);
				if (found != ws_.goods_consumption_shares.end()
						&& found->second.size()
							== static_cast<std::size_t>(ws_.products)) {
					double share_sum = 0.0;
					for (const double share : found->second) {
						share_sum += std::max(0.0, share);
					}
					if (share_sum > eps) {
						reanchor_shares = &found->second;
					}
				}
			}
			const double population = std::max(1e-9,
				city.simulation_population);
			const double life_cost =
				level_basket_cost(city, 1) / population;
			const double lux_cost =
				level_basket_cost(city, 2) / population;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = weight_total > eps
					? weight[s] / weight_total : 0.0;
				const double raw_s = reanchor_plan.goods_target * share;
				const double base_life = std::max(0.0, target[1][s]);
				const double base_lux = std::max(0.0, target[2][s]);
				const double base_sum = base_life + base_lux;
				const double life_share = base_sum > eps
					? base_life / base_sum : 1.0;
				const double budget_life = goods_budget_s[s] * life_share;
				const double budget_lux = goods_budget_s[s]
					* (1.0 - life_share);
				const double want_life = raw_s * life_share;
				const double want_lux = raw_s * (1.0 - life_share);
				reanchor_goods_raw[s] = raw_s;
				reanchor_goods_budget[s] = goods_budget_s[s];
				const double catalog_life = life_cost * people_s[s];
				const double catalog_lux = lux_cost * people_s[s];
				reanchor_scale[0][s] = catalog_life > eps
					? want_life / catalog_life
					: (want_life > eps ? 1.0 : 0.0);
				reanchor_scale[1][s] = catalog_lux > eps
					? want_lux / catalog_lux
					: (want_lux > eps ? 1.0 : 0.0);
				// O orcamento efetivo do estrato (o que ele paga) e' o
				// water-filling; o desejo acima dele fica latente no mercado.
				target[1][s] = budget_life;
				target[2][s] = budget_lux;
			}
			reanchor_g5 = reanchor_shares != nullptr;
		}
	}

	// R6b (rework.services_demand, D1) + C-HH-H (leva B): envelope DOMESTICO de
	// servicos. A participacao de servicos no consumo e' a da NACAO — dado ICP
	// 2021 (`share_total`) ou fallback declarado do grupo de renda. `target` da'
	// a FORMA por degrau (basico < conforto < luxo); o TOTAL do servico e'
	// derivado do CONSUMO (comida + aluguel + bens realizados) por
	// `service_total_for_consumption` (S/(S+nao-servico) == sigma), DEPOIS que
	// os bens foram comprados, e capado pelo que sobrou do orcamento do dia.
	// O servico e' aditivo aos bens (nao reduz o `target`): comida e aluguel
	// continuam pagos primeiro e a poupanca-alvo continua reservada. Sem renda
	// sobrando a fatia realizada fica abaixo de sigma — nunca inventa gasto.
	double service_money[services_demand::kEnvelopeLevels][kIncomeStrata] = {};
	double basic_service_total = 0.0;
	double life_service_total = 0.0;
	double lux_service_total = 0.0;
	double basic_service_spend = 0.0;
	if (ws_.services_demand) {
		const double nation_share = nation_service_share(city);
		for (int s = 0; s < kIncomeStrata; ++s) {
			double slot_target[services_demand::kEnvelopeLevels] = {
				target[0][s], target[1][s], target[2][s]};
			double slot_money[services_demand::kEnvelopeLevels];
			services_demand::service_envelope(
				slot_target, nation_share, slot_money);
			for (int slot = 0; slot < services_demand::kEnvelopeLevels;
					++slot) {
				service_money[slot][s] = slot_money[slot];
			}
		}
	} else {
		// OFF: caminho legado bit a bit. O rateio do degrau basico acontece
		// ANTES da compra de life/luxury, como antes do C-HH-H.
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase] = 0.0;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 1] = 0.0;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 2] = 0.0;
		double total_basic = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			total_basic += target[0][s];
		}
		total_basic = std::max(0.0, total_basic);
		basic_service_spend = total_basic;
		pop.maslow_spend[2] = basic_service_spend;
		pop.service_spend = total_basic;
		if (pop.service_spend > 0.0) {
			city.service_receive(pop.service_spend);
		}
		for (int s = 0; s < kIncomeStrata; ++s) {
			spend_s[s] += target[0][s];
		}
	}

	// Degraus 3 e 4 compram as categorias dos níveis 1 e 2 (`life`/`luxury`),
	// limitados pelo alvo elástico do estrato. O estoque pode limitar a compra;
	// a sobra fica na poupança, nunca é consumo inventado.
	double paid_by_level[2][kIncomeStrata] = {};
	double got_by_stratum[2][kIncomeStrata] = {};
	double want_by_stratum[2][kIncomeStrata] = {};
	// G5 (§17.4.1): compra por PRODUTO com o split COICOP. Cada produto
	// recebe a fatia de valor do estrato no alvo (`B`) e no orcamento
	// factivel; a familia paga o preco do dia e a firma recebe pelo canal
	// existente (`firm_receive`). O desejo integral entra em `desired`; a
	// compra e' limitada por orcamento e estoque — a carência continua
	// publicada e nao ha' compra dupla com o caminho por categoria.
	if (reanchor_g5 && reanchor_valid && reanchor_shares != nullptr) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			const double raw_value = std::max(0.0, reanchor_goods_raw[s]);
			const double budget_value = std::max(0.0,
				reanchor_goods_budget[s]);
			if (!(raw_value > eps) && !(budget_value > eps)) {
				continue;
			}
			double paid_local[2] = {};
			double want_local[2] = {};
			double got_local[2] = {};
			for (int product = 0; product < ws_.products; ++product) {
				const double share = std::max(0.0,
					(*reanchor_shares)[static_cast<std::size_t>(product)]);
				if (share <= 0.0) {
					continue;
				}
				const std::string& id =
					ws_.product_names[static_cast<std::size_t>(product)];
				if (!goods_seed::is_final_goods(id)) {
					continue;
				}
				const int slot = goods_seed::is_luxury(id) ? 1 : 0;
				const double want_value = raw_value * share;
				const double product_budget = budget_value * share;
				const double paid = consume_goods_value(city, product,
					want_value, product_budget, scratch, city_index);
				want_local[slot] += want_value;
				got_local[slot] += paid;
				paid_local[slot] += paid;
			}
			for (int slot = 0; slot < 2; ++slot) {
				paid_by_level[slot][s] = paid_local[slot];
				got_by_stratum[slot][s] = got_local[slot];
				want_by_stratum[slot][s] = want_local[slot];
				spend_s[s] += paid_local[slot];
			}
		}
	}
	for (int slot = 0; slot < 2 && !reanchor_g5; ++slot) {
		const int level_index = slot + 1;
		if (level_index >= needs_levels) {
			continue;
		}
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			double budget = std::max(0.0,
				target[static_cast<std::size_t>(slot + 1)][s]);
			double spent = 0.0;
			double want_local = 0.0;
			double got_local = 0.0;
			// ESCALA §13.10: com a re-ancora o alvo e' um VALOR; a quantidade
			// desejada e' escalada por `alvo/custo da cesta` aos precos do dia.
			// O desejo integral vai ao mercado (sinal da IA) e o orcamento
			// factivel limita so' a compra.
			const double want_scale = reanchor_valid
				? reanchor_scale[slot][s] : 1.0;
			for (const NeedsCategory& category : level.categories) {
				const double want_ge = std::max(0.0,
					category.per_capita_day) * people_s[s] * want_scale;
				want_local += want_ge;
				got_local += consume_category(city, category, want_ge,
					budget, spent, scratch, city_index,
					needs_level_elasticity(level_index));
			}
			paid_by_level[slot][s] = spent;
			got_by_stratum[slot][s] = got_local;
			want_by_stratum[slot][s] = want_local;
			spend_s[s] += spent;
		}
	}

	// C-HH-H: o servico do dia e' uma FATIA DO CONSUMO TOTAL, decidida depois
	// dos bens realizados. `non_service` = comida + aluguel + bens efetivamente
	// pagos; `S/(S+non_service) == sigma` da' o total que o envelope deve pagar.
	// `budget_room` = o que ainda cabe no orcamento do dia depois dos bens
	// (comida, aluguel e poupanca-alvo ja' reservados em `needs_budget`), de
	// modo que a soma bens+servico nunca passa da renda disponivel.
	if (ws_.services_demand) {
		const double nation_share = nation_service_share(city);
		// O share sigma e' do CONSUMO AGREGADO da cidade. Aplicar a identidade
		// por quintil e depois somar subestima: o quintil pobre bate no teto de
		// renda e o rico, com consumo nao-servico pequeno, nao puxa o total.
		// Aqui o total S e' unico (Sigma S_s / (Sigma S_s + Sigma N_s) == sigma)
		// e o water-filling distribui por consumo nao-servico, capado pelo
		// orcamento de cada quintil; a sobra dos capados vai aos com folga.
		double non_service_s[kIncomeStrata] = {};
		double room_s[kIncomeStrata] = {};
		double shape_s[kIncomeStrata] = {};
		double service_s[kIncomeStrata] = {};
		double non_service_total = 0.0;
		double room_total = 0.0;
		double shape_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double goods_spend = paid_by_level[0][s] + paid_by_level[1][s];
			non_service_s[s] = std::max(0.0, food_spend_s[s])
				+ std::max(0.0, pop.stratum_rent_bill[s])
				+ std::max(0.0, goods_spend);
			room_s[s] = std::max(0.0,
				needs_budget[s] - std::max(0.0, goods_spend));
			shape_s[s] = service_money[0][s] + service_money[1][s]
				+ service_money[2][s];
			non_service_total += non_service_s[s];
			room_total += room_s[s];
			shape_total += shape_s[s];
		}
		const double service_total =
			services_demand::service_total_for_consumption(
				non_service_total, room_total, nation_share);
		if (service_total > 1e-12) {
			double weight_s[kIncomeStrata] = {};
			double weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				weight_s[s] = non_service_total > 1e-12
					? non_service_s[s] : shape_s[s];
				weight_total += weight_s[s];
			}
			if (weight_total > 1e-12) {
				char active[kIncomeStrata] = {};
				for (int s = 0; s < kIncomeStrata; ++s) {
					active[s] = 1;
				}
				double remaining = service_total;
				for (int pass = 0; pass <= kIncomeStrata
						&& remaining > 1e-12; ++pass) {
					double active_weight = 0.0;
					for (int s = 0; s < kIncomeStrata; ++s) {
						if (active[s] != 0) {
							active_weight += weight_s[s];
						}
					}
					if (!(active_weight > 0.0)) {
						break;
					}
					double assigned = 0.0;
					for (int s = 0; s < kIncomeStrata; ++s) {
						if (active[s] == 0) {
							continue;
						}
						const double share = remaining
							* weight_s[s] / active_weight;
						const double allowed = std::max(0.0,
							room_s[s] - service_s[s]);
						double take = std::min(share, allowed);
						if (!std::isfinite(take) || take < 0.0) {
							take = 0.0;
						}
						service_s[s] += take;
						assigned += take;
						if (service_s[s] >= room_s[s] - 1e-9) {
							active[s] = 0;
						}
					}
					if (!(assigned > 0.0)) {
						break;
					}
					remaining = std::max(0.0, remaining - assigned);
				}
				for (int s = 0; s < kIncomeStrata; ++s) {
					if (!(service_s[s] > 1e-12)) {
						continue;
					}
					if (shape_s[s] > 1e-12) {
						const double scale = service_s[s] / shape_s[s];
						for (int slot = 0;
								slot < services_demand::kEnvelopeLevels;
								++slot) {
							service_money[slot][s] *= scale;
						}
					} else {
						// Sem alvo discricionario (renda so cobre comida/
						// aluguel): o servico incide sobre a cesta basica.
						service_money[0][s] = service_s[s];
					}
					basic_service_total += service_money[0][s];
					life_service_total += service_money[1][s];
					lux_service_total += service_money[2][s];
					spend_s[s] += service_s[s];
				}
			}
		}
		basic_service_spend = basic_service_total;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase] =
			basic_service_total;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 1] =
			life_service_total;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 2] =
			lux_service_total;
		pop.maslow_spend[2] = basic_service_spend;
		pop.service_spend = basic_service_spend + life_service_total
			+ lux_service_total;
		if (pop.service_spend > 0.0) {
			city.service_receive(pop.service_spend);
		}
	}

	// Degrau 0: comida já comprada + a cesta básica NÃO-alimentar entregue como
	// fração do pool (proxy declarado: o pool é dinheiro; a quantidade é
	// dinheiro / custo da cesta, não um segundo consumo).
	double want_level[kMaxNeedsLevels] = {};
	double got_level[kMaxNeedsLevels] = {};
	if (needs_levels > 0) {
		const NeedsLevel& level0 = ws_.needs_levels[0];
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			want_level[0] += need_s[s];
			got_level[0] += consumed_s[s];
			const double fraction = demand_basic[s] > eps
				? std::clamp(target[0][s] / demand_basic[s], 0.0, 1.0) : 1.0;
			for (const NeedsCategory& category : level0.categories) {
				if (category.id == std::string("food")) {
					continue;
				}
				const double want_ge = std::max(0.0,
					category.per_capita_day) * people_s[s];
				want_level[0] += want_ge;
				got_level[0] += want_ge * fraction;
				// O bem não é comprado neste caminho: a necessidade entra no
				// mercado como desejo/latente (sinal de escassez da IA).
				register_category_demand(city, category, want_ge);
			}
		}
	}
	for (int slot = 0; slot < 2; ++slot) {
		const int level_index = slot + 1;
		if (level_index >= needs_levels) {
			continue;
		}
		for (int s = 0; s < kIncomeStrata; ++s) {
			want_level[level_index] += want_by_stratum[slot][s];
			got_level[level_index] += got_by_stratum[slot][s];
		}
	}

	// As duas visões no MESMO ato: `level_spend[0]` inclui a comida (por isso a
	// subtração do gate), [1] e [2] são os degraus 3 e 4.
	double total_life = 0.0;
	double total_lux = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		total_life += paid_by_level[0][s];
		total_lux += paid_by_level[1][s];
	}
	// R6b: o degrau COMPROMETIDO inclui a fatia de servico (paga no mesmo
	// ato); sem a flag os totais sao os de hoje.
	const double life_committed = total_life
		+ (ws_.services_demand ? life_service_total : 0.0);
	const double lux_committed = total_lux
		+ (ws_.services_demand ? lux_service_total : 0.0);
	pop.maslow_spend[3] = life_committed;
	pop.maslow_spend[4] = lux_committed;
	if (pop.level_spend.size() >= static_cast<std::size_t>(kMaxNeedsLevels)) {
		pop.level_spend[0] = pop.food_spend + basic_service_spend;
		pop.level_spend[1] = life_committed;
		pop.level_spend[2] = lux_committed;
	}
	needs_spent = basic_service_spend + life_committed + lux_committed;

	// ESCALA §13.10/§13.11: publica o realizado/alvo da cesta e a carencia.
	// Tudo derivado; nada entra no save. A carencia separa o que a RENDA cortou
	// (`shortfall_budget`) do que a OFERTA/estoque nao entregou
	// (`shortfall_offer`) — os dois publicados, nenhum calibrado.
	if (reanchor_active) {
		pop.basket_reanchor_valid = reanchor_valid;
		if (reanchor_valid) {
			const double goods_realized = total_life + total_lux;
			pop.basket_food_share = reanchor_plan.food_share;
			pop.basket_service_share = reanchor_plan.service_share;
			pop.basket_budget = reanchor_plan.budget;
			pop.basket_consumption_target =
				reanchor_plan.consumption_target;
			pop.basket_consumption_realized = reanchor_food_total
				+ rent_total + goods_realized + pop.service_spend;
			pop.basket_target = reanchor_plan.basket_target;
			pop.basket_realized = rent_total + goods_realized;
			pop.basket_shortfall = std::max(0.0,
				pop.basket_target - pop.basket_realized);
			pop.basket_goods_target = reanchor_plan.goods_target;
			pop.basket_goods_feasible = reanchor_plan.goods_feasible;
			pop.basket_goods_realized = goods_realized;
			pop.basket_shortfall_budget =
				reanchor_plan.shortfall_budget;
			pop.basket_shortfall_offer = std::max(0.0,
				reanchor_plan.goods_feasible - goods_realized);
			pop.basket_service_target = reanchor_plan.service_target;
			pop.basket_service_realized = pop.service_spend;
			pop.basket_budget_capped = reanchor_plan.budget_capped;
		} else {
			// no_data/guardas: nenhuma divisao, nenhuma cesta publicada.
			pop.basket_food_share = 0.0;
			pop.basket_service_share = 0.0;
			pop.basket_budget = 0.0;
			pop.basket_consumption_target = 0.0;
			pop.basket_consumption_realized = 0.0;
			pop.basket_target = 0.0;
			pop.basket_realized = 0.0;
			pop.basket_shortfall = 0.0;
			pop.basket_goods_target = 0.0;
			pop.basket_goods_feasible = 0.0;
			pop.basket_goods_realized = 0.0;
			pop.basket_shortfall_budget = 0.0;
			pop.basket_shortfall_offer = 0.0;
			pop.basket_service_target = 0.0;
			pop.basket_service_realized = 0.0;
			pop.basket_budget_capped = false;
		}
	}

	// G4: guarda a demanda FINANCIADA de bens finais para a producao do dia
	// seguinte (a producao roda antes do consumo). So' com o combo ON; fora
	// dele o buffer nem e' escrito. `effective` ja' e' o que o orcamento
	// bancou — o desejo latente nao vira alvo de producao.
	if (ws_.day0_goods && ws_.day0_realistic && ws_.basket_reanchor
			&& !ws_.goods_demand_prev.empty()) {
		for (int product = 0; product < ws_.products; ++product) {
			const std::string& id =
				ws_.product_names[static_cast<std::size_t>(product)];
			if (!goods_seed::is_final_goods(id)) {
				continue;
			}
			const std::size_t offset = city_index
				* static_cast<std::size_t>(ws_.products)
				+ static_cast<std::size_t>(product);
			if (offset < ws_.goods_demand_prev.size()) {
				ws_.goods_demand_prev[offset] = std::max(0.0,
					city.markets[product].effective);
			}
		}
	}

	// Satisfação por nível (mesma média ponderada do caminho legado).
	double weighted = 0.0;
	double weight_sum = 0.0;
	for (int level_index = 0; level_index < needs_levels; ++level_index) {
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		const double want = want_level[level_index];
		const double got = got_level[level_index];
		pop.level_want[level_index] = want;
		pop.level_consumed[level_index] = got;
		const double satisfaction = want > 0.0
			? std::clamp(got / want, 0.0, 1.0) : 0.0;
		pop.level_satisfaction[level_index] = satisfaction;
		if (want > 0.0 && level.weight > 0.0) {
			weighted += satisfaction * level.weight;
			weight_sum += level.weight;
		}
	}
	pop.needs_satisfaction = weight_sum > 0.0
		? std::clamp(weighted / weight_sum, 0.0, 1.0) : 0.0;
	pop.needs_satisfaction = std::clamp(pop.needs_satisfaction
		+ kServiceHealthSatisfactionBonus * city.private_health_cover,
		0.0, 1.0);
	pop.needs_level = 0;
	for (int level_index = 0; level_index < needs_levels; ++level_index) {
		if (pop.level_satisfaction[level_index] >= 0.5) {
			pop.needs_level = level_index + 1;
		} else {
			break;
		}
	}
	pop.needs_spend = needs_spent;

	// `maslow_level[k]` = pessoas que atingiram AO MENOS o degrau k (cumulativo,
	// contagem, não fração). Degrau 1 é a reserva de aluguel, que sempre existe
	// quando a comida foi paga; os demais exigem a demanda plenamente atendida.
	for (int band = 0; band < kCohortBands; ++band) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			const CohortCell& cell = pop.cohorts[static_cast<std::size_t>(
				band * kIncomeStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= eps) {
				continue;
			}
			if (pop.satisfaction < 0.5) {
				continue;
			}
			pop.maslow_level[0] += p;
			pop.maslow_level[1] += p;
			const double basic_commit = ws_.services_demand
				? service_money[0][s] : target[0][s];
			if (demand_basic[s] > eps
					&& basic_commit + 1e-6 < demand_basic[s]) {
				continue;
			}
			pop.maslow_level[2] += p;
			if (want_by_stratum[0][s] > eps
					&& got_by_stratum[0][s] + 1e-9 < want_by_stratum[0][s]) {
				continue;
			}
			pop.maslow_level[3] += p;
			if (want_by_stratum[1][s] > eps
					&& got_by_stratum[1][s] + 1e-9 < want_by_stratum[1][s]) {
				continue;
			}
			pop.maslow_level[4] += p;
		}
	}

	// Identidades do gate B (relativas; 0 = exato). `level_spend` pode estar
	// menor que `kMaxNeedsLevels` num mundo sem `init_pop_needs` (teste/chamada
	// direta): a leitura é guardada e devolve 0 como a escrita acima.
	auto level_spend_at = [&pop](std::size_t index) {
		return index < pop.level_spend.size() ? pop.level_spend[index] : 0.0;
	};
	const double id0 = std::fabs(pop.maslow_spend[0] - pop.food_spend)
		/ std::max(1.0, std::fabs(pop.food_spend));
	const double id1 = std::fabs(pop.maslow_spend[1] - rent_total)
		/ std::max(1.0, std::fabs(rent_total));
	const double id2 = std::fabs(pop.maslow_spend[2]
		- (level_spend_at(0) - pop.food_spend))
		/ std::max(1.0, std::fabs(pop.maslow_spend[2]));
	const double id3 = std::fabs(pop.maslow_spend[3] - level_spend_at(1))
		/ std::max(1.0, std::fabs(pop.maslow_spend[3]));
	const double id4 = std::fabs(pop.maslow_spend[4] - level_spend_at(2))
		/ std::max(1.0, std::fabs(pop.maslow_spend[4]));
	const double identity_error = std::max(std::max(id0, id1),
		std::max(std::max(id2, id3), id4));
	// Débito e crédito usam o MESMO valor em cada compra (dinheiro conservado).
	const double double_entry_error = std::fabs(
		(basic_service_spend + life_committed + lux_committed
			+ pop.food_spend)
		- (pop.service_spend + total_life + total_lux + pop.food_spend))
		/ std::max(1.0, basic_service_spend + life_committed
			+ lux_committed + pop.food_spend);
	WorldState::MaslowDiag& diag = ws_.maslow_diag;
	diag.checks += 1;
	diag.cells += cell_count;
	diag.max_identity_error = std::max(diag.max_identity_error, identity_error);
	diag.max_budget_error = std::max(diag.max_budget_error, max_budget_error);
	diag.max_double_entry_error = std::max(diag.max_double_entry_error,
		double_entry_error);
	if (identity_error > 1e-6 || max_budget_error > 1e-6
			|| double_entry_error > 1e-9) {
		diag.violations += 1;
	}
}
double SimCore::maslow_region_service_pool(const City& city,
		double* basic_cost_pc_out) const {
	const Region& region = city.region;
	const double population = std::max(0.0, region.region_pop);
	if (!region.ready || population <= 1e-9) {
		if (basic_cost_pc_out != nullptr) {
			*basic_cost_pc_out = 0.0;
		}
		return 0.0;
	}
	const PeopleRework& pr = ws_.people_rework;
	if (!pr.maslow || !pr.maslow_elasticity_valid
			|| !pr.maslow_income_exponent_valid) {
		if (basic_cost_pc_out != nullptr) {
			*basic_cost_pc_out = 0.0;
		}
		return 0.0;
	}
	// Custo da cesta básica NÃO-alimentar do degrau 2 aos preços da cidade-polo.
	double basic_cost_pc = 0.0;
	if (!ws_.needs_levels.empty()) {
		const NeedsLevel& level0 = ws_.needs_levels[0];
		for (const NeedsCategory& category : level0.categories) {
			if (category.id == std::string("food")) {
				continue;
			}
			basic_cost_pc += std::max(0.0, category.per_capita_day)
				* category_basket_cost_per_capita(city, category);
		}
	}
	const double food_pc = region.food_need > 1e-9
		? std::max(0.0, region.food_spend) / region.food_need : 0.0;
	const double food_cost_pc = std::max(0.0, kNeedPerCapita) * food_pc;
	const double income_pc = std::max(0.0, region.income) / population;
	const double R_pc = std::max(0.0, income_pc - food_cost_pc);
	double reference = R_pc;
	if (region.strata_ready) {
		double income_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			income_total += std::max(0.0, region.stratum_net_income[s]);
		}
		reference = std::max(0.0, income_total / population - food_cost_pc);
	}
	const double ratio = std::clamp(R_pc / std::max(reference, 1e-6),
		1e-6, 1e4);
	const double share = std::clamp(pr.maslow_elasticity[0]
		* std::pow(ratio, std::max(0.0, pr.maslow_income_exponent[0])),
		0.0, 1.0);
	if (basic_cost_pc_out != nullptr) {
		*basic_cost_pc_out = basic_cost_pc;
	}
	return std::min(basic_cost_pc, share * R_pc) * population;
}

void SimCore::food_basket_cost(const City& city, double need,
		double& local_cost, double& import_cost, double& per_ge) const {
	local_cost = 0.0;
	import_cost = 0.0;
	per_ge = 0.0;
	const int slots = std::min(
		static_cast<int>(ws_.food_products.size()), kMaxFoodProducts);
	if (slots <= 0) {
		return;
	}
	// Uma passada: guarda a disponibilidade e o preço por tonelada-equivalente
	// de cada slot (evita repetir a busca de fator calórico, que é O(slots)).
	double stock_ge[kMaxFoodProducts];
	double unit_price[kMaxFoodProducts];
	double total_avail = 0.0;
	double cheapest = 0.0;
	double cheapest_import = 0.0;
	for (int slot = 0; slot < slots; ++slot) {
		const int product = food_product(slot);
		const double factor = food_calories(product);
		stock_ge[slot] = 0.0;
		unit_price[slot] = 0.0;
		if (factor <= 0.0) {
			continue;
		}
		stock_ge[slot] = std::max(0.0, city.markets[product].stock) * factor;
		total_avail += stock_ge[slot];
		const double price = city.markets[product].price;
		if (price > 0.0) {
			unit_price[slot] = price / factor;
			if (cheapest <= 0.0 || unit_price[slot] < cheapest) {
				cheapest = unit_price[slot];
			}
		}
		// CIF conhecido: origem efetiva + tarifa (sem o frete, que é serviço
		// doméstico do comprador). É o preço que o importador realmente paga.
		const double cif = city.import_price[product];
		if (cif > 0.0) {
			const double unit = cif / factor;
			if (cheapest_import <= 0.0 || unit < cheapest_import) {
				cheapest_import = unit;
			}
		}
	}
	if (cheapest_import <= 0.0) {
		cheapest_import = cheapest;
	}
	if (cheapest <= 0.0) {
		cheapest = cheapest_import;
	}
	if (cheapest <= 0.0) {
		return;
	}
	if (total_avail <= 0.0 || need <= 0.0) {
		import_cost = std::max(0.0, need) * cheapest_import;
		per_ge = cheapest_import;
		return;
	}
	// Mesma proporção de disponibilidade usada na compra (B3). O custo é o da
	// cesta que a cidade consegue montar hoje; o que faltar para a necessidade
	// é importado ao CIF conhecido.
	double covered = 0.0;
	for (int slot = 0; slot < slots; ++slot) {
		if (stock_ge[slot] <= 0.0 || unit_price[slot] <= 0.0) {
			continue;
		}
		const double want = std::min(need, need * (stock_ge[slot] / total_avail));
		local_cost += want * unit_price[slot];
		covered += want;
	}
	const double residual = std::max(0.0, need - covered);
	import_cost = residual * cheapest_import;
	per_ge = (local_cost + import_cost) / need;
}
bool SimCore::category_top_market(City& city,
		const NeedsCategory& category, Market*& market, double& factor,
		double& durable_scale) {
	// Substituto PREFERIDO da categoria: o primeiro com preço de mercado e
	// equivalência válidas. É nele que o desejo da categoria é registrado como
	// sinal de mercado (a cesta tenta os substitutos nesta ordem).
	for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double slot_factor = category.equivalence[slot];
		if (slot_factor <= 0.0 || city.markets[product].price <= 0.0) {
			continue;
		}
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		market = &city.markets[product];
		factor = slot_factor;
		durable_scale = durable
			? std::clamp(ws_.durable_decay * 365.0 / 12.0, 0.0, 1.0) : 1.0;
		return true;
	}
	return false;
}
void SimCore::register_category_demand(City& city,
		const NeedsCategory& category, double want_ge) {
	if (want_ge <= 0.0) {
		return;
	}
	Market* market = nullptr;
	double factor = 0.0;
	double durable_scale = 1.0;
	if (!category_top_market(city, category, market, factor, durable_scale)) {
		return;
	}
	if (durable_scale <= 0.0) {
		return;
	}
	// Desejo declarado do tamanho da NECESSIDADE, independentemente de renda
	// ou estoque: é o sinal que a IA lê (`market.shortage`) para abrir a
	// cadeia do bem final. A compra efetiva fica na consume_category e
	// respeita orçamento e estoque; nada é comprado aqui. Como não há renda
	// por trás, o valor entra também em `latent`: a IA vê a escassez, mas o
	// preço não sobe por desejo sem poder de compra.
	const double desired_tons = want_ge / factor * durable_scale;
	market->desired += desired_tons;
	market->latent += desired_tons;
}
double SimCore::consume_category(City& city,
		const NeedsCategory& category, double want_ge, double& budget,
		double& spend, CityAccumScratch& scratch, std::size_t city_index,
		double elasticity) {
	if (want_ge <= 0.0 || category.substitutes.empty()) {
		return 0.0;
	}
	// Demanda DESEJADA da categoria: registrada pelo tamanho do desejo no
	// substituto preferido, não pelo estoque. É o sinal de escassez que a IA
	// lê; a compra abaixo é que respeita caixa e estoque. A parcela que o
	// orçamento do dia não cobre entra em `latent` e não pressiona o preço.
	// D-092: a quantidade COMPRADA ao preço corrente cai com a elasticidade da
	// classe (básico pouco, luxo muito); o desejo físico continua integral em
	// `desired` para o investimento ver a falta.
	double demand_scale = 1.0;
	{
		Market* signal_market = nullptr;
		double signal_factor = 0.0;
		double signal_scale = 1.0;
		if (category_top_market(city, category, signal_market,
				signal_factor, signal_scale) && signal_scale > 0.0) {
			double signal_base = 0.0;
			for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
				const int product = category.substitutes[slot];
				if (product < 0 || product >= ws_.products) {
					continue;
				}
				if (&city.markets[product] == signal_market) {
					signal_base = base_price(product);
					break;
				}
			}
			demand_scale = price_demand_scale(
				signal_market->price, signal_base, elasticity);
			const double full_tons = want_ge / signal_factor * signal_scale;
			const double elastic_tons = full_tons * demand_scale;
			const double backed_tons = std::min(elastic_tons,
				signal_market->price > 0.0
					? std::max(0.0, budget) / signal_market->price : 0.0);
			signal_market->desired += full_tons;
			signal_market->latent += std::max(0.0, full_tons - backed_tons);
			// D-091: só a parcela financiada (backed_tons) pressiona o preço;
			// o desejo acima do orçamento do dia fica em `latent` (sinal da IA).
			signal_market->effective += backed_tons;
		}
	}
	double remaining = want_ge * demand_scale;
	double consumed_ge = 0.0;
	for (std::size_t slot = 0;
			slot < category.substitutes.size() && remaining > 1e-12; ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double factor = category.equivalence[slot];
		if (factor <= 0.0) {
			continue;
		}
		Market& market = city.markets[product];
		const double price = market.price;
		if (price <= 0.0) {
			continue;
		}
		// Durável: a posse declarada custa um fluxo de REPOSIÇÃO anual, não uma
		// compra por mês (um telefone por pessoa/mês drenava toda a renda).
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		const double durable_scale = durable
			? std::clamp(ws_.durable_decay * 365.0 / 12.0, 0.0, 1.0) : 1.0;
		double desired_tons = durable_scale > 0.0
			? remaining / factor * durable_scale : 0.0;
		// Compra efetiva: o desejo limitado pelo estoque e pelo orçamento do dia.
		double quantity = std::min(desired_tons, std::max(0.0, market.stock));
		if (quantity * price > budget) {
			quantity = std::max(0.0, budget) / price;
		}
		if (quantity <= 1e-12) {
			continue;
		}
		const double paid = quantity * price;
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		budget -= paid;
		spend += paid;
		city.revenue_by_product[product] += paid;
		city.firm_receive(paid);
		scratch.consumed_total[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		scratch.consumed_today[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		const double got_ge = durable_scale > 0.0
			? quantity * factor / durable_scale : 0.0;
		consumed_ge += got_ge;
		remaining = std::max(0.0, remaining - got_ge);
		if (durable) {
			if (product < static_cast<int>(city.pop.durable_stock.size())) {
				city.pop.durable_stock[static_cast<std::size_t>(product)] += quantity;
			}
			city.pop.durable_spend += paid;
		}
	}
	return consumed_ge;
}
double SimCore::consume_goods_value(City& city, int product,
		double want_value, double budget_value,
		CityAccumScratch& scratch, std::size_t city_index) {
	if (product < 0 || product >= ws_.products) {
		return 0.0;
	}
	Market& market = city.markets[static_cast<std::size_t>(product)];
	const double price = market.price;
	if (!(price > 0.0) || !std::isfinite(price)) {
		return 0.0;
	}
	const double want_value_sane = std::max(0.0,
		std::isfinite(want_value) ? want_value : 0.0);
	const double budget_sane = std::max(0.0,
		std::isfinite(budget_value) ? budget_value : 0.0);
	if (!(want_value_sane > 0.0) && !(budget_sane > 0.0)) {
		return 0.0;
	}
	const double want_tons = want_value_sane / price;
	const double budget_tons = budget_sane / price;
	// Sinal de mercado: desejo integral e parcela FINANCIADA (D-091).
	market.desired += want_tons;
	const double backed_tons = std::min(want_tons, budget_tons);
	market.effective += std::max(0.0, backed_tons);
	market.latent += std::max(0.0, want_tons - backed_tons);
	double quantity = std::min(want_tons,
		std::min(std::max(0.0, market.stock), budget_tons));
	if (!(quantity > 1e-12)) {
		return 0.0;
	}
	const double paid = quantity * price;
	market.stock = std::max(0.0, market.stock - quantity);
	market.demand += quantity;
	market.sold += quantity;
	city.revenue_by_product[static_cast<std::size_t>(product)] += paid;
	city.firm_receive(paid);
	scratch.consumed_total[city_index * scratch.n_products
		+ static_cast<std::size_t>(product)] += quantity;
	scratch.consumed_today[city_index * scratch.n_products
		+ static_cast<std::size_t>(product)] += quantity;
	const bool durable =
		product < static_cast<int>(ws_.product_durable.size())
		&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
	if (durable) {
		if (product < static_cast<int>(city.pop.durable_stock.size())) {
			city.pop.durable_stock[static_cast<std::size_t>(product)]
				+= quantity;
		}
		city.pop.durable_spend += paid;
	}
	return paid;
}
void SimCore::consume_government(City& city,
		CityAccumScratch& scratch, std::size_t city_index) {
	if (!ws_.needs_loaded || ws_.government_products.empty()) {
		return;
	}
	// Teto prudencial: a compra institucional não pode consumir mais que uma
	// fração do valor da cesta alimentar diária da cidade. Sem o teto, o
	// computer (preço alto) drenava o orçamento que importa comida em nações
	// sem terra (EGY 1,000 → 0,708 em 365 d).
	double cheapest_food = 0.0;
	for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
		const int product = food_product(slot);
		const double factor = food_calories(product);
		if (factor <= 0.0) {
			continue;
		}
		const double per_calorie = city.markets[product].price / factor;
		if (per_calorie > 0.0
				&& (cheapest_food <= 0.0 || per_calorie < cheapest_food)) {
			cheapest_food = per_calorie;
		}
	}
	double budget = std::max(0.0, city.government_budget);
	if (cheapest_food > 0.0) {
		const double food_value = city.simulation_population
			* kNeedPerCapita * cheapest_food;
		budget = std::min(budget,
			food_value * kGovernmentGoodsFoodShare);
	} else {
		budget = std::min(budget, budget * 0.01);
	}
	// Divisão igual entre os bens institucionais: o computer (caro) não pode
	// consumir a cota inteira e deixar o paper sem compra.
	const double per_product_budget = budget / std::max<std::size_t>(
		1, ws_.government_products.size());
	for (std::size_t index = 0; index < ws_.government_products.size(); ++index) {
		const int product = ws_.government_products[index];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double want = ws_.government_per_capita_day[index]
			* city.simulation_population;
		if (want <= 1e-12) {
			continue;
		}
		Market& market = city.markets[product];
		const double price = market.price;
		if (price <= 0.0) {
			continue;
		}
		double desired_tons = want;
		if (desired_tons * price > per_product_budget) {
			desired_tons = std::max(0.0, per_product_budget) / price;
		}
		if (desired_tons <= 1e-12) {
			continue;
		}
		market.desired += desired_tons;
		// D-091: compra institucional financiada pelo orçamento público.
		market.effective += desired_tons;
		const double quantity = std::min(desired_tons,
			std::max(0.0, market.stock));
		if (quantity <= 0.0) {
			continue;
		}
		const double paid = quantity * price;
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		city.government_budget -= paid;
		city.government_goods_spend += paid;
		city.firm_receive(paid);
		city.revenue_by_product[product] += paid;
		scratch.consumed_total[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		scratch.consumed_today[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
	}
}
} // namespace ogs
