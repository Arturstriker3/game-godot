// Módulo de domínio: consumo — needs, cestas, alimento, categorias, governo
// e duráveis (S11 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "consumption_internal.h"

#include "../../sim_core.h"

#include "../../bop.h"
#include "../../household_close.h"
#include "../../profiling.h"
#include "../../housing.h"
#include "../../sim_constants.h"
#include "../../treasury.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

using ogs::consumption_detail::needs_level_elasticity;

namespace ogs {

// ------------------------------------------------------------------
// F7/F9 — renda das famílias, impostos, transferências e consumo (cesta
// alimentar, níveis de necessidade e classes de renda).
// ------------------------------------------------------------------

void SimCore::phase_income() {
	OGS_SIM_PHASE_BEGIN();
	// 5. Renda das famílias, impostos, transferências e consumo alimentar.
	// S16: a renda/consumo é independente por cidade (escreve só na própria
	// cidade e nos seus mercados; lê só dados globais imutáveis no dia). Os
	// acumuladores (`foreign_cash` = subtração; `consumed_total`/`consumed_today`
	// = somas) vão para um scratch por cidade e são reduzidos em ordem crescente
	// de cidade numa passada serial — a MESMA ordem do loop serial.
	CityAccumScratch scratch;
	scratch.foreign.assign(ws_.cities.size(), Money{});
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
	scratch.maslow_diag.assign(ws_.cities.size(),
		CityAccumScratch::MaslowDiagSlot{});
	scratch.treasury_collect.assign(ws_.cities.size(), 0.0);
	scratch.vehicle_pop_units.assign(ws_.cities.size() * 3, 0.0);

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
		const double position = std::max(0.0, -port_to_double(ws_.foreign_cash));
		const double money_ex_x = money - port_to_double(ws_.foreign_cash);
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
		pop.capital_income = port_to_double(city.capital_income_next);
		city.capital_income_next = Money{};
		pop.rent_income = city.rent_income_next;
		city.rent_income_next = Money{};
		// B7: o imposto incide só sobre a parcela FORMAL do salário. A soma por
		// quintil (e o `pop.taxes`) é calculada em refresh_strata_taxes, que
		// também preenche a renda de mercado dos quintis (com a penalidade
		// informal). Roda aqui, antes de transferências/disponível/gasto.
		refresh_strata_taxes(city);
		// Orçamento público equilibrado: tudo o que é arrecadado volta como
		// transferência. Sem isso, o governo acumula receita e drena demanda.
		pop.transfers = port_to_double(pop.taxes) * kTransferShare;
		pop.disposable = port_to_money(std::max(0.0,
			pop.wage_income + pop.capital_income + port_to_double(pop.rent_income)
			+ pop.transfers - port_to_double(pop.taxes)));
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
		pop.external_income = port_to_money(city.simulation_population
			* kExternalIncomePerCapita
			// H5/D-ESC-27: mesmo fator do preco da comida no piso externo.
			* ws_.food_price_anchor_applied
			* std::min(city.external_income_index, kExternalIncomeIndexCap));
		// R3d (§2.7): com os tetos ligados, o pagamento do dia e o do orcamento
		// da cidade (`grant_budget_city_`). Cidade COM estrato aplica o corte
		// progressivo dentro de `refresh_strata_income`; cidade SEM estrato
		// (cenario sintetico) recebe o orcamento proporcional aqui mesmo. O
		// realizado vai para `grant_paid_city_` (o ghost debita so ele).
		if (grant_caps) {
			const double nominal = std::max(0.0,
				port_to_double(pop.external_income));
			if (pop.strata_ready) {
				// `refresh_strata_income` grava realizado e piso pendente.
			} else if (ws_.external_rework.grant_sunset
					|| grant_nominal_city[city_index] <= 1e-9) {
				pop.external_income = Money{};
				grant_paid_city_[city_index] = 0.0;
			} else {
				pop.external_income = port_to_money(nominal * std::min(1.0,
					grant_budget_city_[city_index]
						/ grant_nominal_city[city_index]));
				grant_paid_city_[city_index] =
					port_to_double(pop.external_income);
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
			pop.service_spend = Money{};
		} else {
			const double basket_cost = pop.need * food_unit_cost
				* kServiceFoodGuardDays;
			const double domestic_income = std::max(0.0,
				port_to_double(pop.disposable)
					- port_to_double(pop.external_income));
			double service_base = domestic_income;
			if (basket_cost > 0.0 && domestic_income
					+ std::max(0.0, port_to_double(pop.savings))
					< basket_cost) {
				service_base = std::max(0.0, domestic_income - basket_cost);
			}
			// B2: quantiza UMA vez e credita o MESMO valor no setor de
			// servicos (o caixa dele e' `double`, mas a fonte e' o tick).
			pop.service_spend = port_to_money(service_base * kServiceSpendShare);
			city.service_receive(port_to_double(pop.service_spend));
		}
		// R1b: o imposto de renda do modelo e 100% rebatido (kTransferShare=1),
		// entao o liquido e zero; se a politica mudar, o liquido passa a entrar
		// no Tesouro da nacao com a flag ligada.
		const double net_tax = port_to_double(pop.taxes) - pop.transfers;
		if (ws_.national_treasury && net_tax > 0.0) {
			// Coleta diferida para a passada serial em ordem de cidade (evita
			// escrever no mesmo mapa nation_treasury de varias threads).
			scratch.treasury_collect[city_index] = net_tax;
		} else {
			city.government_budget += port_to_money(net_tax);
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
			pop.stratum_wage_income[level] =
				port_to_double(pop.wage_income_by_level[level]);
			pop.stratum_external_income[level] =
				port_to_double(pop.external_income) * share;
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
				cash[s] = std::max(Money{}, pop.stratum_savings[s])
					.to_units_double()
					+ std::max(0.0, pop.stratum_net_income[s])
					- std::max(0.0, pop.stratum_service_spend[s]);
			}
		} else {
			// Cidade sem estrato semeado (não acontece no mundo real; cenário
			// sintético antigo): um único orçamento no quintil do meio, para a
			// fase nunca perder dinheiro.
			cash[kIncomeStrata / 2] = std::max(0.0,
				port_to_double(pop.savings) + port_to_double(pop.disposable)
				- port_to_double(pop.service_spend));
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
		// B1 (vazamento residual): o top-up sai do contador em ticks
		// (`take_budget`) e entra nos quintis pelo MESMO `Money` rateado por
		// maior-resto — antes a distribuicao em `double` deixava a fracao de
		// tick no fecho da renda.
		auto add_cash = [&](Money amount) {
			if (amount.ticks <= 0) {
				return;
			}
			std::vector<double> weights(kIncomeStrata, 0.0);
			for (int s = 0; s < kIncomeStrata; ++s) {
				weights[static_cast<std::size_t>(s)] = basket_short_total > 1e-9
					? basket_short[s] / basket_short_total
					: (people_total > 1e-9
						? people_s[s] / people_total
						: 1.0 / double(kIncomeStrata));
			}
			const std::vector<Money> parts = split_largest_remainder(
				amount, weights);
			for (int s = 0; s < kIncomeStrata; ++s) {
				cash[s] += port_to_double(parts[static_cast<std::size_t>(s)]);
			}
		};
		double food_topup_local = 0.0;
		if (food_local_cost > 0.0 && cash_total() < food_local_cost) {
			// B4: contador pela porta unica (ticks); o credito das familias e'
			// o MESMO valor - o fecho do Tesouro cai em ticks exatos.
			food_topup_local = treasury::take_budget(city,
				food_local_cost - cash_total());
			if (food_topup_local > 0.0) {
				const Money topup = port_to_money(food_topup_local);
				add_cash(topup);
				pop.transfers += port_to_double(topup);
			}
		}
		double food_topup_import = 0.0;
		if (food_import_cost > 0.0) {
			const double own_left = std::max(0.0, cash_total() - food_local_cost);
			const double shortfall = std::max(0.0, food_import_cost - own_left);
			food_topup_import = treasury::take_budget(city, shortfall);
			if (food_topup_import > 0.0) {
				// Fica com as famílias: a importação é paga na fase 6 com
				// `pop.savings` quando firma e governo não cobrem.
				const Money topup = port_to_money(food_topup_import);
				add_cash(topup);
				pop.transfers += port_to_double(topup);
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
		// B1 (vazamento residual): o gasto de comida e' acumulado em ticks; o
		// credito ao vendedor e o debito dos quintis usam ESTE `Money`.
		Money food_spend_money = Money{};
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
			// B1 (vazamento residual): quantiza a compra UMA vez; o vendedor
			// recebe o MESMO `Money` que sera' debitado das familias.
			const Money paid_money = port_to_money(paid);
			const double paid_units = port_to_double(paid_money);
			market.stock -= quantity;
			market.demand += quantity;
			market.sold += quantity;
			food_budget -= paid_units;
			food_spend += paid_units;
			food_spend_money += paid_money;
			consumed += quantity * factor;
			pop.consumed_by_category[slot] += quantity;
			city.revenue_by_product[product] += paid_money;
			city.firm_receive(paid_units);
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
				food_budget, consumed, food_spend, food_spend_money, scratch);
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
			// O CUSTO continua atribuído POR PESSOA (regra declarada); o
			// debito de caixa abaixo e' que vai pelo caixa de cada quintil.
			food_spend_s[s] = port_to_double(food_spend_money) * share;
		}
		{
			// B1 (vazamento residual): o gasto de comida debita os quintis com
			// o MESMO `Money` creditado ao vendedor, rateado por maior-resto
			// sobre o caixa de cada um. A soma debitada e' exatamente o
			// `food_spend_money` (antes o `double` de cada quintil deixava a
			// fracao de tick no fecho da renda).
			std::vector<double> cash_weights(kIncomeStrata, 0.0);
			double cash_weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				cash_weights[static_cast<std::size_t>(s)] =
					std::max(0.0, cash[s]);
				cash_weight_total += cash_weights[static_cast<std::size_t>(s)];
			}
			if (cash_weight_total <= 1e-12) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					cash_weights[static_cast<std::size_t>(s)] = 1.0;
				}
			}
			const std::vector<Money> parts = split_largest_remainder(
				food_spend_money, cash_weights);
			for (int s = 0; s < kIncomeStrata; ++s) {
				// D-143: sem clamp por estrato; um eventual deficit sub-tick
				// (ou 1 tick de arredondamento) e' descontado no total do
				// fecho (`split_household_savings` soma o caixa cru), nunca
				// vira dinheiro novo.
				cash[s] -= port_to_double(
					parts[static_cast<std::size_t>(s)]);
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
		pop.food_spend = food_spend_money;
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
			// (ERI-KER, dia 74: 14,23 XGS). B1: o estorno e' em ticks (o
			// caixa dos quintis ja' esta' alinhado ao tick) e o governo
			// recebe o MESMO `Money`.
			const Money topup_money = port_to_money(food_topup_local);
			// D-142: o estorno e' limitado ao EFETIVO que sobrou em caixa
			// (floor em ticks), nunca ao top-up inteiro. Antes, quando o caixa
			// pos-comida era menor que o top-up, o contador recebia o top-up
			// cheio e as familias perdiam so' o caixa restante: a diferenca
			// ficava no `money_total` (drift 391,5893/dia a partir do dia 37
			// do gate 90 d).
			const Money cash_money = port_to_money_floor(
				std::max(0.0, cash_total()));
			const Money refundable = topup_money.ticks < cash_money.ticks
				? topup_money : cash_money;
			Money left = refundable;
			for (int s = 0; s < kIncomeStrata && left.ticks > 0; ++s) {
				int top = 0;
				for (int t = 1; t < kIncomeStrata; ++t) {
					if (cash[t] > cash[top]) {
						top = t;
					}
				}
				const Money available = port_to_money_floor(
					std::max(0.0, cash[top]));
				const Money take = available.ticks < left.ticks
					? available : left;
				cash[top] = std::max(0.0, cash[top]
					- port_to_double(take));
				left -= take;
			}
			const Money refunded = refundable - left;
			if (refunded.ticks > 0) {
				city.government_budget += refunded;
				pop.transfers -= port_to_double(refunded);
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
					std::max(Money{}, pop.stratum_savings[s]).to_units_double(),
					food_reserve);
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
				pop.needs_spend = port_to_money(needs_spent);
			}
			// R8.7 (rework.vehicle_pop_demand): consumo pequeno de veiculos
			// pelas familias pelo caminho de consumo existente. Sai do
			// orcamento discricionario (needs_budget - spend_s), depois de
			// comida/necessidades reservadas; OFF nao executa nada.
			if (ws_.vehicle_pop_demand) {
				consume_pop_vehicles(city, city_index, scratch, people_s,
					needs_budget, spend_s);
			}
			// A sobra do orçamento de necessidades (o que não foi gasto) fica
			// com o estrato como poupança; o gasto efetivo já saiu de
			// `needs_budget` por referência.
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double spent = spend_s[s];
				// D-143: o deficit fica no caixa do estrato e e' absorvido
				// pelo total cru do fecho (sem clamp que criaria dinheiro).
				cash[s] -= spent;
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
		if (pop.strata_ready) {
			// B1 (vazamento residual): quantiza o TOTAL das familias UMA vez e
			// rateia por maior-resto (mesma funcao do teste de regressao). A
			// soma dos quintis e' exatamente o total; o unico arredondamento e'
			// o do total (<= meio tick por cidade, e zero quando o caixa ja'
			// esta' alinhado ao tick).
			const std::vector<Money> parts = split_household_savings(
				cash, static_cast<std::size_t>(kIncomeStrata));
			for (int s = 0; s < kIncomeStrata; ++s) {
				pop.stratum_savings[s] = parts[static_cast<std::size_t>(s)];
			}
		}
		// B1: soma exata em ticks (nenhuma segunda quantizacao).
		pop.savings = household_savings_sum(pop);
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city, kPhaseIncome);

	// Reduções seriais em ordem crescente de cidade (a ordem do loop serial):
	// diag do Maslow (contadores e maximos por cidade), coleta ao Tesouro e,
	// em seguida, o fecho de renda externa/consumo abaixo.
	for (std::size_t city_index = 0; city_index < ws_.cities.size();
			++city_index) {
		const CityAccumScratch::MaslowDiagSlot& slot =
			scratch.maslow_diag[city_index];
		if (slot.checked) {
			WorldState::MaslowDiag& diag = ws_.maslow_diag;
			diag.checks += 1;
			diag.cells += slot.cells;
			diag.max_identity_error = std::max(diag.max_identity_error,
				slot.max_identity_error);
			diag.max_budget_error = std::max(diag.max_budget_error,
				slot.max_budget_error);
			diag.max_double_entry_error = std::max(
				diag.max_double_entry_error, slot.max_double_entry_error);
			if (slot.violation) {
				diag.violations += 1;
			}
		}
		if (scratch.treasury_collect[city_index] > 0.0) {
			treasury::collect(ws_, ws_.cities[city_index].nation,
				scratch.treasury_collect[city_index]);
		}
	}

	// Redução serial em ordem crescente de cidade (a ordem do loop serial).
	double grant_paid_total = 0.0;
	double grant_treasury_total = 0.0;
	double grant_uncovered_total = 0.0;
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		// R3.0 (sonda): renda externa de subsistencia -> debito no fantasma.
		// R3d: com os tetos ligados o debito e o REALIZADO (o que os quintis
		// receberam), nunca o nominal. B5a: o debito usa o MESMO `Money` que a
		// cidade creditou (sem round-trip por `double`).
		const Money foreign_money = grant_caps
			? port_to_money(grant_paid_city_[city_index])
			: scratch.foreign[city_index];
		const double foreign_paid = port_to_double(foreign_money);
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
		ws_.foreign_cash -= foreign_money;
		grant_paid_total += foreign_paid;
		// R3d (§2.7): piso dos 2 quintis inferiores que o teto prendeu -> pago
		// pelo Tesouro como transferencia DOMESTICA (nao cresce a posicao
		// externa). Sem caixa no Tesouro, nada e creditado: o valor fica em
		// `floor_uncovered` (nunca dinheiro inventado).
		if (grant_caps && grant_floor_pending_city_[city_index] > 1e-9) {
			City& city = ws_.cities[city_index];
			const double pending = grant_floor_pending_city_[city_index];
			// D-139: quantiza o pedido UMA vez e credita nas familias o MESMO
			// `Money` que saiu do Tesouro (antes o debito era `double` e o
			// credito `port_to_money`, perdendo ate meio tick por cidade).
			const Money floor_pending = port_to_money_floor(pending);
			const Money paid_money = treasury::spend_money(ws_, city.nation,
				floor_pending);
			const double paid = port_to_double(paid_money);
			if (paid > 0.0) {
				Pop& pop = city.pop;
				if (pop.strata_ready) {
					const double p0 = std::max(0.0, pop.stratum_people[0]);
					const double p1 = std::max(0.0, pop.stratum_people[1]);
					const double people = p0 + p1;
					if (people > 1e-9) {
						const std::vector<Money> parts = split_largest_remainder(
							paid_money, std::vector<double>{p0, p1});
						pop.stratum_savings[0] += parts[0];
						pop.stratum_savings[1] += parts[1];
						pop.savings = household_savings_sum(pop);
					} else {
						pop.savings += paid_money;
					}
				} else {
					pop.savings += paid_money;
				}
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
		if (ws_.vehicle_pop_demand) {
			const std::size_t base = city_index * 3;
			if (base + 2 < scratch.vehicle_pop_units.size()) {
				ws_.vehicle_pop_demand_diag.truck +=
					scratch.vehicle_pop_units[base + 0];
				ws_.vehicle_pop_demand_diag.ship +=
					scratch.vehicle_pop_units[base + 1];
				ws_.vehicle_pop_demand_diag.plane +=
					scratch.vehicle_pop_units[base + 2];
			}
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
} // namespace ogs
