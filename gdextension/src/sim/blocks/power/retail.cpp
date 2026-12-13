// H1f — sim/power/retail.cpp: liquidação do dia (tarifa de varejo paga,
// remuneração do atacado, combustível, O&M/salários e lucro do dono).
// Blocos movidos VERBATIM de `sim/power.cpp`; nenhuma regra, ordem ou número
// mudou.
#include "power_internal.h"

#include "../../bop.h"
#include "../../crisis.h"
#include "../../sim_core.h"
#include "../../treasury.h"
#include "../../world_state.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace ogs {

namespace {

// Guarda de faixa do índice de cidade da usina antes de indexar `cities`.
// `assert` em debug (estado impossível, denuncia o produtor do dado) e skip
// determinístico em release: um índice inválido não pode ler memória fora do
// vetor nem mudar a ordem do fecho.
bool plant_city_in_range(const WorldState& ws, const PowerPlant& plant) {
	const bool ok = plant.city_index >= 0
		&& plant.city_index < static_cast<int>(ws.cities.size());
	assert(ok);
	return ok;
}

} // namespace

using namespace power_detail;

// ---------------------------------------------------------------------------
// Liquidação financeira do dia (depois da contabilidade): consumidor paga ao
// gerador; combustível sai do mercado; O&M/salários e lucro do dono. Soma
// zero sempre — o caixa agregado do setor (`power_cash`) entra em money_total.
// ---------------------------------------------------------------------------
void SimCore::phase_power_settle() {
	if (!ws_.power_ready || ws_.power_cities.size() != ws_.cities.size()) {
		return;
	}
	// B1 (leva P): com `power_fuel` ON a conta de luz e' a receita da usina
	// geradora e cada usina paga o proprio custo do seu caixa. OFF segue no
	// bloco legado abaixo, byte-identico.
	if (ws_.power_fuel) {
		phase_power_settle_plant_cash();
		return;
	}
	WorldState& ws = ws_;
	const PowerParams& params = ws.power_params;
	double pool = ws.power_cash;
	// 1. Consumidor paga a TARIFA de varejo: famílias, firmas, serviços e
	// governo (E7/D-120). O gerador recebe o custo médio de atacado; a
	// diferença (rede + tributos + repasse de escassez) fica com a
	// distribuidora/Estado pelo caixa que já existe. Só o servido é cobrado; o
	// que o caixa não cobre NÃO vira dívida (perda do setor). Soma zero: o
	// dinheiro que sai do consumidor entra no caixa do setor ou no orçamento
	// do Estado, nunca some nem é criado.
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		const PowerCityState& state = ws.power_cities[index];
		if (!state.has_data || state.served_mwh <= 0.0) {
			continue;
		}
		const double tariff = state.tariff > 0.0 ? state.tariff : state.price;
		if (tariff <= 0.0) {
			continue;
		}
		const double served = state.served_mwh;
		const double bill_h = served * params.share_households * tariff;
		const double bill_i = served * params.share_industry * tariff;
		const double bill_s = served * params.share_services * tariff;
		const double bill_g = served * params.share_other * tariff;
		// B2: as familias pagam pela porta unica; o efetivo (tick, limitado ao
		// caixa) e' o que entra no pool.
		const Money charged_h = charge_households(city.pop,
			port_to_money(bill_h));
		const double paid_h = port_to_double(charged_h);
		pool += paid_h;
		// R1a: pagamento ao setor de energia e EXTERNO ao caixa privado; com o
		// caixa unico ele sai do pool uma vez e respeita o sub-teto do setor
		// (fatia da receita medida). Desligado, e a conta de antes.
		const double paid_i = std::min(bill_i,
			city.firm_external_room_request(bill_i));
		city.firm_external_pay(paid_i, City::kR1Energy);
		pool += paid_i;
		const double paid_s = std::min(bill_s,
			city.service_external_room_request(bill_s));
		city.service_external_pay(paid_s, City::kR1Energy);
		pool += paid_s;
		const double paid_g = treasury::take_budget(city, bill_g);
		pool += paid_g;
		// Remuneração do atacado (custo médio do período). A tarifa é
		// normalmente maior; a margem vai ao Estado/distribuidora. Se a tarifa
		// ficar abaixo do atacado, o Estado cobre até o próprio orçamento; o
		// resto é perda do setor (não se cria dinheiro).
		const double wholesale = state.average_cost > 0.0
			? state.average_cost : state.price;
		const double paid_total = paid_h + paid_i + paid_s + paid_g;
		const double margin = paid_total - served * wholesale;
		double to_state = 0.0;
		// R1c (QA t177): deficit que o Estado NAO cobriu no dia. Com a flag ON
		// e o deficit integral; com OFF, o excedente ao orcamento da cidade.
		// So medicao: nao muda a liquidacao.
		double uncovered = 0.0;
		if (margin > 0.0) {
			to_state = margin;
		} else if (margin < 0.0) {
			// R1c: com `firms_own_cash` ligada o Estado nao cobre
			// automaticamente o deficit tarifario do setor eletrico (aporte
			// publico automatico a empresa); a diferenca fica como perda
			// declarada do setor.
			to_state = ws.firms_own_cash ? 0.0
				: -std::min(-margin,
					std::max(0.0, city.government_budget));
			uncovered = -margin + to_state;
		}
		if (to_state > 0.0) {
			pool -= to_state;
			city.government_budget += to_state;
		} else if (to_state < 0.0) {
			// B4: o subsidio debita o contador em ticks e vai ao pool com o
			// MESMO valor (o `to_state`/`uncovered` acompanham o efetivo).
			// Bounded: se o orcamento nao cobre, o subsidio paga o que da e o
			// resto fica declarado como `uncovered` (nao cria dinheiro).
			const double subsidy =
				treasury::take_budget(city, -to_state);
			to_state = -subsidy;
			uncovered = -margin + to_state;
			pool += subsidy;
		}
		const auto grid_found = ws.power_grids.find(city.nation);
		if (grid_found != ws.power_grids.end()) {
			grid_found->second.retail_margin += to_state;
			grid_found->second.retail_uncovered += uncovered;
		}
	}
	// 2. Custo das usinas do dia: combustível (mercado) + O&M + salários.
	const std::size_t plant_count = ws.power_plants.size();
	std::vector<double> fuel_local(plant_count, 0.0);
	std::vector<double> fuel_import(plant_count, 0.0);
	std::vector<int> fuel_product(plant_count, -1);
	std::vector<double> opex(plant_count, 0.0);
	std::vector<double> wages(plant_count, 0.0);
	double total_cost = 0.0;
	const int month = month_of_day(ws.day);
	for (std::size_t p = 0; p < plant_count; ++p) {
		PowerPlant& plant = ws.power_plants[p];
		plant.day_cost = 0.0;
		const double gen = plant.generated_mwh;
		if (gen <= 0.0 || !plant_city_in_range(ws, plant)) {
			continue;
		}
		City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
		// Leva P (etapa 1): com a flag `power_fuel`, a taxa e' a massa real em
		// t/MWh; OFF le a taxa anterior (t/kWh) bit a bit.
		const double fuel_rate = power_fuel_rate_t_per_mwh(params, plant.fuel,
			ws.power_fuel);
		if (power_fuel_is_thermal(plant.fuel) && fuel_rate > 0.0) {
			const int product = fuel_product_of(ws, plant.fuel);
			const double tons = gen * fuel_rate;
			double price = 0.0;
			double local = 0.0;
			double imported = 0.0;
			if (product >= 0 && product < ws.products) {
				price = city.markets[product].price;
				if (price <= 0.0) {
					price = base_price(product);
				}
				Market& market = city.markets[product];
				local = std::min(tons, std::max(0.0, market.stock));
				// O combustível comprado sai do estoque do mercado da usina e
				// entra na demanda efetiva do dia (o preço reage à térmica).
				market.stock -= local;
				ws.consumed_today[product] += local;
				// Leva P: com a flag a demanda do dia ja' foi postada em
				// `phase_power`, ANTES de production/national/world/trade; a
				// liquidacao nao cria demanda nova. OFF mantem o sinal daqui.
				if (!ws.power_fuel) {
					market.effective += tons;
				}
				imported = std::max(0.0, tons - local);
			}
			if (ws.power_fuel) {
				ws.power_fuel_consumed_t[plant.fuel] += tons;
				ws.power_fuel_local_t[plant.fuel] += local;
				ws.power_fuel_import_t[plant.fuel] += imported;
			}
			fuel_product[p] = product;
			fuel_local[p] = local * price;
			fuel_import[p] = imported * price
				* params.fuel_import_premium;
			// F5: valor do combustivel importado (com premio) por fonte.
			ws.power_fuel_import_value[plant.fuel] += fuel_import[p];
		}
		// Salários seguem a operação do dia (geração ÷ disponibilidade).
		double cf = std::clamp(params.cf[plant.fuel], 0.0, 1.0);
		if (plant.fuel == POWER_SOLAR) {
			const PowerCityState& state =
				ws.power_cities[static_cast<std::size_t>(plant.city_index)];
			if (state.solar_month[month] > 0.0) {
				cf = std::clamp(state.solar_month[month], 0.0, 1.0);
			}
		}
		const double avail_mw = std::max(0.0, plant.mw) * cf;
		const double operating = avail_mw > 1e-9
			? std::clamp((gen / 24.0) / avail_mw, 0.0, 1.0) : 0.0;
		opex[p] = gen * plant.opex_per_mwh;
		wages[p] = plant.jobs * plant.wage * operating;
		total_cost += fuel_local[p] + fuel_import[p] + opex[p] + wages[p];
		// D-126: custo de caixa do dia da usina (o que a crise compara com a
		// receita do despacho; não inclui o custo fixo da capacidade ociosa).
		plant.day_cost = fuel_local[p] + fuel_import[p] + opex[p]
			+ wages[p];
	}
	// 3. Paga o custo até o caixa (parcial = perda declarada do setor):
	// combustível aos produtores (ou ao exterior), O&M/salários na cidade.
	const double pay_ratio = total_cost > 1e-9
		? std::clamp(pool / total_cost, 0.0, 1.0) : 0.0;
	// R1c (QA t177): custo de geracao do dia que o pool NAO conseguiu pagar.
	// Perda declarada do setor (nao vira divida) e contador da sonda
	// `--r1-diag`; nao muda `pay_ratio` nem os pagamentos.
	ws.power_cost_unpaid = std::max(0.0, total_cost - pool);
	double paid_total = 0.0;
	for (std::size_t p = 0; p < plant_count; ++p) {
		const PowerPlant& plant = ws.power_plants[p];
		if (plant.generated_mwh <= 0.0) {
			continue;
		}
		// Guarda de faixa: `assert` em debug e skip determinístico em release.
		if (!plant_city_in_range(ws, plant)) {
			continue;
		}
		City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
		const double fuel_paid = (fuel_local[p] + fuel_import[p]) * pay_ratio;
		if (fuel_paid > 0.0 && fuel_product[p] >= 0
				&& fuel_product[p] < ws.products) {
			// O combustível LOCAL saiu do mercado da própria cidade: quem
			// vendeu foram as firmas dessa cidade (é a única origem que o
			// mercado registra). A parcela IMPORTADA sai do país.
			const double fuel_list = fuel_local[p] + fuel_import[p];
			const double local_share = fuel_list > 1e-12
				? fuel_local[p] / fuel_list : 0.0;
			// R1a: receita do gerador e do O&M entra pelo credito do setor de
			// firmas (com o caixa unico, credita o pool; desligado, o caixa).
			city.firm_receive(fuel_paid * local_share);
			// R3.0 (sonda): combustivel importado do setor eletrico.
			ws.r3.note("fuel_import", city.nation,
				fuel_paid * (1.0 - local_share));
			ws.foreign_cash += port_to_money(fuel_paid * (1.0 - local_share));
			// R3e: combustivel importado (importacao de bens CA -valor;
			// dF = +valor, X sobe).
			bop::note_x(ws, city.nation, "fuel_import",
				fuel_paid * (1.0 - local_share),
				-fuel_paid * (1.0 - local_share), 0.0);
			paid_total += fuel_paid;
		}
		const double opex_paid = opex[p] * pay_ratio;
		city.firm_receive(opex_paid);
		paid_total += opex_paid;
		const double wages_paid = wages[p] * pay_ratio;
		// B2: o credito das familias e' quantizado; o pool perde o MESMO
		// valor efetivo (senao a fracao de tick viraria dinheiro perdido).
		const Money wages_money = port_to_money(wages_paid);
		credit_households(city.pop, wages_money);
		paid_total += port_to_double(wages_money);
	}
	pool = std::max(0.0, pool - paid_total);
	// 4. Lucro (o que sobrou) ao dono; soma zero (sai de `power_cash`).
	double generated_total = 0.0;
	for (const PowerPlant& plant : ws.power_plants) {
		generated_total += std::max(0.0, plant.generated_mwh);
	}
	const double profit_total = pool;
	std::size_t last_owner = plant_count;
	for (std::size_t p = 0; p < plant_count; ++p) {
		if (ws.power_plants[p].generated_mwh > 0.0
				&& ws.power_plants[p].city_index >= 0) {
			last_owner = p;
		}
	}
	double distributed = 0.0;
	for (std::size_t p = 0; p < plant_count; ++p) {
		const PowerPlant& plant = ws.power_plants[p];
		if (plant.generated_mwh <= 0.0 || generated_total <= 1e-9
				|| profit_total <= 0.0) {
			continue;
		}
		// Guarda de faixa: `assert` em debug e skip determinístico em release.
		if (!plant_city_in_range(ws, plant)) {
			continue;
		}
		City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
		const double profit = p == last_owner
			? std::max(0.0, profit_total - distributed)
			: profit_total * plant.generated_mwh / generated_total;
		distributed += profit;
		if (plant.owner_group.empty()) {
			city.government_budget += profit;
		} else {
			Group* group = find_group(plant.owner_group);
			if (group != nullptr) {
				group->cash += profit;
			} else {
				city.government_budget += profit;
			}
		}
	}
	// ESCALA §19.13 (b2b_v1): o fallback de importacao com premio vira o
	// RESIDUAL MEDIDO do canal. O mesmo numero do `power_fuel_import_t` por
	// fonte e' copiado para o produto; nao ha teto novo nem importacao por
	// baixo — o status/save leem o que de fato faltou.
	if (b2b_on()) {
		reset_b2b_counters_if_new_day();
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			const int product = fuel_product_of(ws, fuel);
			if (product >= 0 && product < ws.products) {
				ws.b2b_import_residual_t[
					static_cast<std::size_t>(product)] =
					ws.power_fuel_import_t[fuel];
			}
		}
	}
	ws.power_cash = 0.0;
}

// B1 (`power_fuel` ON): a conta de luz paga por familias/industria/servico/
// governo de cada cidade vira RECEITA da usina que gerou a energia; a usina
// paga combustivel (do proprio mercado, via canal B2B), O&M e salarios do
// PROPRIO caixa. Se o caixa nao cobre, a D-126 entra como reserva (mesmo
// teto/credor da escada da crise). Hidro/solar/eolica sem combustivel seguem
// a mesma regra (receita -> O&M/salarios -> residuo no caixa). Nada e'
// criado/destruido: a soma dos creditos = a soma das contas pagas e o M1 do
// emprestimo entra em `bank_money_today` para o invariante do dia.
void SimCore::phase_power_settle_plant_cash() {
	if (!ws_.power_ready || ws_.power_cities.size() != ws_.cities.size()) {
		return;
	}
	WorldState& ws = ws_;
	const PowerParams& params = ws.power_params;
	const std::size_t city_count = ws.cities.size();
	const std::size_t plant_count = ws.power_plants.size();
	// QA t156: marcas de dinheiro dentro da liquidacao (so' com OGS_BANK_TRACE).
	// Cada passo e' uma transferencia esperada; um passo que muda o total e'
	// o candidato do drift de conservacao.
	static const bool settle_trace =
		std::getenv("OGS_BANK_TRACE") != nullptr;
	const double trace_money_start = settle_trace ? money_total() : 0.0;
	const auto trace_settle = [&](const char* step) {
		if (!settle_trace) {
			return;
		}
		const double now = money_total();
		double debug_budget = 0.0;
		double debug_works = 0.0;
		for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
			debug_budget += ws.cities[ci].government_budget;
			if (ci < ws.city_gov.size()) {
				debug_works += ws.city_gov[ci].cash;
			}
		}
		std::fprintf(stdout,
			"[power-trace] day=%d step=%s money=%.6f d_step=%.6f"
			" treasury=%.6f plants=%.6f companies=%.6f"
			" budget=%.6f works=%.6f sum=%.6f\n",
			ws.day, step, now, now - trace_money_start,
			treasury::total_balance(ws), [&] {
				double sum = 0.0;
				for (const PowerPlant& plant : ws.power_plants) {
					sum += plant.cash;
				}
				return sum;
			}(), [&] {
				double sum = 0.0;
				for (const EnergyCompany& company : ws.energy_companies) {
					sum += company.cash;
				}
				return sum;
			}(), debug_budget, debug_works, now + debug_budget + debug_works);
	};
	trace_settle("start");
	ws.power_cash = 0.0;
	// QA t156: soma do split da conta publica (conta cobrada x o que o
	// Tesouro de fato pagou) e do destino da conta coletada.
	double tr_bill_gov = 0.0;
	double tr_real_treasury = 0.0;
	double tr_generation = 0.0;
	double tr_network = 0.0;
	for (auto& row : ws.power_grids) {
		row.second.retail_margin = 0.0;
	}
	// Usinas privadas: a margem EMA 30 d do cérebro D-131 usa a amostra do
	// dia, não um acumulado. Só com a flag ON; OFF não toca no livro.
	if (ws.private_plants) {
		for (EnergyCompany& company : ws.energy_companies) {
			company.last_day_revenue = 0.0;
			company.last_day_cost = 0.0;
		}
	}

	// 1. Coleta a conta por cidade. As expressoes sao as mesmas do caminho
	// legado; a diferenca e' que o dinheiro vai para os geradores, nao para
	// um pool global.
	std::vector<double> city_bill(city_count, 0.0);
	std::vector<double> city_bill_isolated(city_count, 0.0);
	for (std::size_t index = 0; index < city_count; ++index) {
		City& city = ws.cities[index];
		const PowerCityState& state = ws.power_cities[index];
		if (!state.has_data || state.served_mwh <= 0.0) {
			continue;
		}
		const double tariff = state.tariff > 0.0 ? state.tariff : state.price;
		if (tariff <= 0.0) {
			continue;
		}
		const double served = state.served_mwh;
		const double bill_h = served * params.share_households * tariff;
		const double bill_i = served * params.share_industry * tariff;
		const double bill_s = served * params.share_services * tariff;
		const double bill_g = served * params.share_other * tariff;
		const Money charged_h = charge_households(city.pop,
			port_to_money(bill_h));
		const double paid_h = port_to_double(charged_h);
		const double paid_i = std::min(bill_i,
			city.firm_external_room_request(bill_i));
		city.firm_external_pay(paid_i, City::kR1Energy);
		const double paid_s = std::min(bill_s,
			city.service_external_room_request(bill_s));
		city.service_external_pay(paid_s, City::kR1Energy);
		// O contador regional e' o LIMITE do mes; o gasto publico debita este
		// contador e a reconciliacao do dia cobra o Tesouro (contrato R1b).
		// Debitar o Tesouro direto aqui deixaria o contador "nao gasto" e a
		// fase fiscal gastaria o mesmo limite de novo (QA t151).
		// B4: valor do contador quantizado UMA vez (a contraparte recebe o
		// mesmo tick; o fecho do Tesouro cai em ticks exatos).
		double paid_g = port_to_double(port_to_money_bounded(bill_g,
			std::max(0.0, city.government_budget)));
		if (treasury::enabled(ws)) {
			// R1b/t151: o contador e' LIMITE do mes; o caixa e' o Tesouro.
			// O governo paga ate' o limite do contador (o que a cidade pode
			// gastar no mes) E ate' o saldo do Tesouro; o que nao cai no
			// limite simplesmente nao e' pago no dia. O gasto ja' reconciliado
			// sai tambem da abertura do mes (`regional_budget_open_services`),
			// para a reconciliacao do fecho nao cobrar duas vezes nem adiar a
			// parcela que a usina ja' recebeu. O Tesouro so' debita o que vai
			// ser creditado: sem o teto do contador, a parcela acima do limite
			// saia do Tesouro e nao entrava em `paid_total` — dinheiro
			// destruido todo dia (QA t156: 851,39 no dia 4).
			// R6 t5: o limite e' a ABERTURA restante, nao o contador. Uma
			// receita (margem de rede/devolucao) credita o contador sem subir
			// o limite; pagar a partir dela estourava `open - paid_g`, o
			// max(0, ...) da abertura engolia o excedente e a reconciliacao
			// cobrava o Tesouro de novo (drift 0,5127 no dia 8 da sonda ON).
			paid_g = std::min(paid_g, std::max(0.0,
				city.regional_budget_open_services));
			const double real = treasury::spend(ws, city.nation, paid_g);
			paid_g = real;
			tr_real_treasury += real;
			city.government_budget -= paid_g;
			// Absorve na abertura EXATAMENTE o que o Tesouro pagou, para a
			// reconciliacao nao cobrar a mesma parcela de novo.
			city.regional_budget_open_services -= paid_g;
		} else {
			city.government_budget -= paid_g;
		}
		tr_bill_gov += paid_g;
		// F2 (t151): restaura o SPLIT do caminho legado. So' a parcela de
		// GERACAO (`served x atacado`) e' receita das usinas; a margem de
		// rede/tributos (a tarifa menos o atacado) vai ao Estado pelo caixa
		// que ja' existe — orcamento da cidade no OFF, contador reconciliado
		// no Tesouro no ON (a reconciliacao do dia coleta a receita). O que o
		// consumidor NAO pagou nao vira receita de ninguem (perda do setor).
		const double paid_total = paid_h + paid_i + paid_s + paid_g;
		const double wholesale = state.average_cost > 0.0
			? state.average_cost : state.price;
		const double generation_bill = wholesale > 0.0
			? std::min(paid_total, served * wholesale) : paid_total;
		const double network_margin = paid_total - generation_bill;
		city_bill[index] = generation_bill;
		tr_generation += generation_bill;
		tr_network += network_margin;
		const auto grid_found = ws.power_grids.find(city.nation);
		if (grid_found != ws.power_grids.end()) {
			if (network_margin > 0.0) {
				grid_found->second.retail_margin += network_margin;
			}
		}
		if (network_margin > 0.0) {
			// Receita publica pelo contador: a reconciliacao do dia (antes do
			// fecho) leva o excedente ao Tesouro. Mesmo caminho do legado.
			city.government_budget += network_margin;
		}
		const auto grid_check = ws.power_grids.find(city.nation);
		const bool national = state.connection != POWER_ISOLATED
			&& grid_check != ws.power_grids.end()
			&& grid_check->second.exists;
		if (!national) {
			city_bill_isolated[index] = city_bill[index];
			city_bill[index] = 0.0;
		}
	}
	if (settle_trace) {
		std::fprintf(stdout,
			"[power-trace] day=%d step=bills-split bill_gov=%.6f"
			" treasury_spent=%.6f generation=%.6f network=%.6f"
			" gap=%.6f\n",
			ws.day, tr_bill_gov, tr_real_treasury, tr_generation,
			tr_network, tr_real_treasury - tr_bill_gov);
	}
	trace_settle("bills");

	// 2. Custo do dia por usina (combustivel + O&M + salarios proporcionais).
	std::vector<double> fuel_local(plant_count, 0.0);
	std::vector<double> fuel_import(plant_count, 0.0);
	std::vector<int> fuel_product(plant_count, -1);
	std::vector<double> opex(plant_count, 0.0);
	std::vector<double> wages(plant_count, 0.0);
	std::vector<double> cost(plant_count, 0.0);
	const int month = month_of_day(ws.day);
	for (std::size_t p = 0; p < plant_count; ++p) {
		PowerPlant& plant = ws.power_plants[p];
		plant.day_cost = 0.0;
		const double gen = plant.generated_mwh;
		if (gen <= 0.0 || !plant_city_in_range(ws, plant)) {
			continue;
		}
		City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
		const double fuel_rate = power_fuel_rate_t_per_mwh(params, plant.fuel,
			ws.power_fuel);
		if (power_fuel_is_thermal(plant.fuel) && fuel_rate > 0.0) {
			const int product = fuel_product_of(ws, plant.fuel);
			const double tons = gen * fuel_rate;
			double price = 0.0;
			double local = 0.0;
			double imported = 0.0;
			if (product >= 0 && product < ws.products) {
				price = city.markets[product].price;
				if (price <= 0.0) {
					price = base_price(product);
				}
				Market& market = city.markets[product];
				local = std::min(tons, std::max(0.0, market.stock));
				market.stock -= local;
				ws.consumed_today[product] += local;
				imported = std::max(0.0, tons - local);
			}
			ws.power_fuel_consumed_t[plant.fuel] += tons;
			ws.power_fuel_local_t[plant.fuel] += local;
			ws.power_fuel_import_t[plant.fuel] += imported;
			fuel_product[p] = product;
			fuel_local[p] = local * price;
			fuel_import[p] = imported * price
				* params.fuel_import_premium;
			ws.power_fuel_import_value[plant.fuel] += fuel_import[p];
		}
		double cf = std::clamp(params.cf[plant.fuel], 0.0, 1.0);
		if (plant.fuel == POWER_SOLAR) {
			const PowerCityState& state = ws.power_cities[
				static_cast<std::size_t>(plant.city_index)];
			if (state.solar_month[month] > 0.0) {
				cf = std::clamp(state.solar_month[month], 0.0, 1.0);
			}
		}
		const double avail_mw = std::max(0.0, plant.mw) * cf;
		const double operating = avail_mw > 1e-9
			? std::clamp((gen / 24.0) / avail_mw, 0.0, 1.0) : 0.0;
		opex[p] = gen * plant.opex_per_mwh;
		wages[p] = plant.jobs * plant.wage * operating;
		cost[p] = fuel_local[p] + fuel_import[p] + opex[p] + wages[p];
		plant.day_cost = cost[p];
		// F3 (t151): o DONO da usina ja' adiantou ao pool da cidade o
		// combustivel local no ato do B2B. A usina deixa de pagar essa
		// parcela (reembolso em especie); o excedente volta do pool para o
		// caixa da usina e e' varrido ao dono no fecho. Nada e' criado: o
		// dinheiro saiu do dono para o pool no match.
		if (p < plant_fuel_prepaid_day_.size()
				&& plant_fuel_prepaid_day_[p] > 0.0) {
			const double prepaid = std::max(0.0,
				plant_fuel_prepaid_day_[p]);
			const double applied = std::min(prepaid, fuel_local[p]);
			fuel_local[p] -= applied;
			cost[p] -= applied;
			plant.day_cost = cost[p];
			// A empresa pagou o adiantamento no trade: conta como custo do
			// dia (o settle cobra so' o resto; a soma fecha o custo local).
			if (ws.private_plants && !plant.owner_company.empty()) {
				EnergyCompany* owner_company =
					find_energy_company(ws, plant.owner_company);
				if (owner_company != nullptr) {
					owner_company->cost_total += applied;
					owner_company->last_day_cost += applied;
				}
			}
			const double excess = prepaid - applied;
			if (excess > 1e-9) {
				const double refund = city.firm_pay(excess,
					City::kR1Energy);
				plant.cash += std::max(0.0, refund);
			}
		}
	}

	trace_settle("costs");

	// 3. Reparte a conta coletada entre as usinas geradoras. Por nacao/rede:
	// a parcela da conta que corresponde a energia importada vai aos
	// exportadores, proporcional ao `export_mwh` da rede; o resto fica com as
	// plantas da propria nacao. Cidade isolada paga as plantas da cidade. O
	// que nao tiver gerador fica no caixa do setor (`power_cash`), nunca some.
	std::map<std::string, double> nation_bill;
	std::map<std::string, double> nation_gen;
	std::map<std::string, double> nation_import;
	std::map<std::string, double> nation_export;
	std::map<std::string, std::vector<int>> nation_plants;
	std::vector<std::vector<int>> city_plants(city_count);
	std::vector<double> plant_revenue(plant_count, 0.0);
	double total_bill = 0.0;
	double total_gen = 0.0;
	for (std::size_t index = 0; index < city_count; ++index) {
		total_bill += city_bill[index] + city_bill_isolated[index];
		if (city_bill[index] > 0.0) {
			nation_bill[ws.cities[index].nation] += city_bill[index];
		}
	}
	for (std::size_t p = 0; p < plant_count; ++p) {
		const PowerPlant& plant = ws.power_plants[p];
		if (plant.generated_mwh <= 0.0
				|| !plant_city_in_range(ws, plant)) {
			continue;
		}
		const City& city =
			ws.cities[static_cast<std::size_t>(plant.city_index)];
		nation_gen[city.nation] += plant.generated_mwh;
		total_gen += plant.generated_mwh;
		nation_plants[city.nation].push_back(static_cast<int>(p));
		city_plants[static_cast<std::size_t>(plant.city_index)]
			.push_back(static_cast<int>(p));
	}
	for (const auto& row : nation_bill) {
		const auto grid = ws.power_grids.find(row.first);
		if (grid == ws.power_grids.end()) {
			continue;
		}
		nation_import[row.first] =
			std::max(0.0, grid->second.import_mwh);
		nation_export[row.first] =
			std::max(0.0, grid->second.export_mwh);
	}
	double unallocated = total_bill;
	const auto distribute = [&](const std::vector<int>& plants,
			double pool) {
		if (!(pool > 0.0) || plants.empty()) {
			return;
		}
		double gen_sum = 0.0;
		for (const int plant_index : plants) {
			gen_sum += std::max(0.0,
				ws.power_plants[static_cast<std::size_t>(plant_index)]
					.generated_mwh);
		}
		if (!(gen_sum > 1e-9)) {
			return;
		}
		double given = 0.0;
		for (std::size_t slot = 0; slot < plants.size(); ++slot) {
			const std::size_t plant_index =
				static_cast<std::size_t>(plants[slot]);
			const double gen = std::max(0.0,
				ws.power_plants[plant_index].generated_mwh);
			const double share = slot + 1 == plants.size()
				? std::max(0.0, pool - given)
				: pool * gen / gen_sum;
			plant_revenue[plant_index] += share;
			given += share;
		}
		unallocated -= pool;
	};
	std::map<std::string, double> own_pool;
	double export_pool = 0.0;
	for (const auto& row : nation_bill) {
		const double gen = nation_gen[row.first];
		const double imported = nation_import[row.first];
		const double supply = gen + imported;
		const double own_share = supply > 1e-9
			? std::clamp(gen / supply, 0.0, 1.0) : 0.0;
		own_pool[row.first] = row.second * own_share;
		export_pool += row.second * (1.0 - own_share);
	}
	double export_total = 0.0;
	for (const auto& row : nation_export) {
		export_total += row.second;
	}
	std::map<std::string, double> exporter_receive;
	if (export_pool > 1e-9) {
		if (export_total > 1e-9) {
			for (const auto& row : nation_export) {
				exporter_receive[row.first] =
					export_pool * row.second / export_total;
			}
		}
		// Sem exportador declarado a parcela simplesmente continua em
		// `unallocated` (ja' esta' la'; nao somar de novo).
	}
	for (std::size_t index = 0; index < city_count; ++index) {
		if (city_bill_isolated[index] > 0.0) {
			distribute(city_plants[index], city_bill_isolated[index]);
		}
	}
	for (const auto& row : own_pool) {
		double pool = row.second;
		const auto found = exporter_receive.find(row.first);
		if (found != exporter_receive.end()) {
			pool += found->second;
		}
		const auto plants = nation_plants.find(row.first);
		if (plants != nation_plants.end()) {
			distribute(plants->second, pool);
		}
		// Sem planta na nacao o pool fica em `unallocated` (ja' contado).
	}
	// Exportadores cuja nacao nao tinha conta propria tambem recebem.
	for (const auto& row : exporter_receive) {
		if (own_pool.find(row.first) != own_pool.end()) {
			continue;
		}
		const auto plants = nation_plants.find(row.first);
		if (plants != nation_plants.end()) {
			distribute(plants->second, row.second);
		}
		// Sem planta o valor continua em `unallocated`.
	}
	if (unallocated > 1e-9) {
		if (total_gen > 1e-9) {
			std::vector<int> all_plants;
			all_plants.reserve(plant_count);
			for (std::size_t p = 0; p < plant_count; ++p) {
				if (ws.power_plants[p].generated_mwh > 0.0) {
					all_plants.push_back(static_cast<int>(p));
				}
			}
			distribute(all_plants, unallocated);
		} else {
			ws.power_cash += unallocated;
			unallocated = 0.0;
		}
	}
	// Ajuste de fecho: a soma dos creditos tem de ser EXATAMENTE a conta
	// coletada (o resto de ponto flutuante nao pode virar dinheiro novo).
	double credited = ws.power_cash;
	for (const double value : plant_revenue) {
		credited += value;
	}
	const double rounding = total_bill - credited;
	if (std::abs(rounding) > 1e-12) {
		if (total_gen > 1e-9) {
			for (std::size_t p = plant_count; p > 0; --p) {
				const std::size_t plant_index = p - 1;
				if (ws.power_plants[plant_index].generated_mwh > 0.0) {
					plant_revenue[plant_index] += rounding;
					break;
				}
			}
		} else {
			ws.power_cash += rounding;
		}
	}
	for (std::size_t p = 0; p < plant_count; ++p) {
		ws.power_plants[p].cash += plant_revenue[p];
	}
	trace_settle("revenue");

	// 4. A usina paga o custo do dia do PROPRIO caixa. Se faltar, a D-126
	// (mesmo credor/teto) entra como reserva; o resto fica como perda
	// declarada do setor, como no caminho legado.
	double total_cost = 0.0;
	double total_paid = 0.0;
	for (std::size_t p = 0; p < plant_count; ++p) {
		PowerPlant& plant = ws.power_plants[p];
		if (plant.generated_mwh <= 0.0 || !plant_city_in_range(ws, plant)) {
			continue;
		}
		const double plant_cost = cost[p];
		if (!(plant_cost > 1e-9)) {
			continue;
		}
		total_cost += plant_cost;
		City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
		// Usinas privadas: dono nominal tem precedência. A empresa privada
		// injeta equity do caixa ACUMULADO (dias anteriores; a varredura é
		// depois do pagamento); a campeã estatal é coberta pelo Tesouro (ON)
		// ou pelo orçamento da cidade (OFF). Grupo F9 e estado legado mantêm a
		// D-126 como hoje (sem crédito novo para empresa no v1).
		EnergyCompany* owner_company = nullptr;
		if (ws.private_plants && !plant.owner_company.empty()) {
			owner_company = find_energy_company(ws, plant.owner_company);
		}
		if (plant.cash + 1e-9 < plant_cost) {
			const double gap = plant_cost - plant.cash;
			if (owner_company != nullptr) {
				if (energy_company_is_state(*owner_company)) {
					double injected = 0.0;
					if (treasury::enabled(ws)) {
						injected = treasury::spend(ws, city.nation, gap);
					} else {
						injected = treasury::take_budget(city, gap);
					}
					plant.cash += injected;
				} else {
					const double injected = std::min(gap,
						std::max(0.0, owner_company->cash));
					owner_company->cash -= injected;
					plant.cash += injected;
				}
			} else {
				double granted = 0.0;
				crisis::borrow_plant_working_capital(ws, *this, plant,
					gap, &granted, &ws.bank_money_today);
			}
		}
		const double available = std::max(0.0, plant.cash);
		const double pay_ratio = std::clamp(available / plant_cost,
			0.0, 1.0);
		const double fuel_want = (fuel_local[p] + fuel_import[p])
			* pay_ratio;
		// B2: a conta de combustivel passa UMA vez pela porta (floor no
		// pagador) e o rateio local/importado e' por maior-resto. A usina
		// debita EXATAMENTE o `Money` que os recebedores creditam; antes a
		// parcela importada era arredondada e a local/débito ficavam crus,
		// criando sub-tick por usina (sonda 1d: +153 ticks/dia no passo `pay`).
		double fuel_paid = 0.0;
		if (fuel_want > 0.0) {
			const double fuel_list = fuel_local[p] + fuel_import[p];
			const double local_share = fuel_list > 1e-12
				? fuel_local[p] / fuel_list : 0.0;
			const Money fuel_money = port_to_money_bounded(
				fuel_want, fuel_want);
			fuel_paid = port_to_double(fuel_money);
			if (fuel_paid > 0.0 && fuel_product[p] >= 0
					&& fuel_product[p] < ws.products) {
				const std::vector<Money> parts = split_largest_remainder(
					fuel_money,
					{fuel_paid * local_share,
						fuel_paid * (1.0 - local_share)});
				const double local_paid = port_to_double(parts[0]);
				const double import_paid = port_to_double(parts[1]);
				city.firm_receive(local_paid);
				ws.r3.note("fuel_import", city.nation, import_paid);
				ws.foreign_cash += parts[1];
				bop::note_x(ws, city.nation, "fuel_import",
					import_paid, -import_paid, 0.0);
			} else {
				// Sem produto/recebedor o combustivel nao e' debitado (o
				// dinheiro fica no caixa da usina, nao vira perda silenciosa).
				fuel_paid = 0.0;
			}
		}
		const double opex_paid = opex[p] * pay_ratio;
		city.firm_receive(opex_paid);
		const double wages_paid = wages[p] * pay_ratio;
		const Money wages_money = port_to_money(wages_paid);
		credit_households(city.pop, wages_money);
		const double wages_units = port_to_double(wages_money);
		plant.cash = std::max(0.0,
			plant.cash - fuel_paid - opex_paid - wages_units);
		total_paid += fuel_paid + opex_paid + wages_units;
		// Contabilidade do dono (não cria dinheiro): receita creditada e custo
		// efetivamente pago no dia, para a margem EMA do cérebro D-131.
		if (owner_company != nullptr) {
			owner_company->revenue_total += plant_revenue[p];
			owner_company->last_day_revenue += plant_revenue[p];
			const double paid = fuel_paid + opex_paid + wages_paid;
			owner_company->cost_total += paid;
			owner_company->last_day_cost += paid;
		}
		const double unpaid = plant_cost
			- (fuel_paid + opex_paid + wages_paid);
		if (unpaid > 1e-9) {
			const auto grid = ws.power_grids.find(city.nation);
			if (grid != ws.power_grids.end()) {
				grid->second.retail_uncovered += unpaid;
			}
		}
	}
	trace_settle("pay");
	// 5. Usinas privadas: varre o resíduo do dia de TODAS as usinas (inclusive
	// as que não geraram) para o dono nominal. O caixa de giro vive na empresa;
	// `plant.cash` fecha em 0. Nada de dinheiro novo: a soma dos créditos é
	// exatamente o caixa varrido.
	if (ws.private_plants) {
		for (std::size_t p = 0; p < plant_count; ++p) {
			PowerPlant& plant = ws.power_plants[p];
			if (!plant_city_in_range(ws, plant)) {
				continue;
			}
			double surplus = std::max(0.0, plant.cash);
			plant.cash = 0.0;
			if (!(surplus > 0.0)) {
				continue;
			}
			City& city =
				ws.cities[static_cast<std::size_t>(plant.city_index)];
			if (!plant.owner_company.empty()) {
				EnergyCompany* company = find_energy_company(ws,
					plant.owner_company);
				if (company == nullptr) {
					city.government_budget += surplus;
				} else if (energy_company_is_state(*company)) {
					if (treasury::enabled(ws)) {
						treasury::credit_dividend(ws, city.nation, surplus);
					} else {
						city.government_budget += surplus;
					}
				} else {
					company->cash += surplus;
				}
			} else if (!plant.owner_group.empty()) {
				Group* group = find_group(plant.owner_group);
				if (group != nullptr) {
					group->cash += surplus;
				} else {
					city.government_budget += surplus;
				}
			} else {
				city.government_budget += surplus;
			}
		}
	}
	ws.power_cost_unpaid = std::max(0.0, total_cost - total_paid);
	trace_settle("end");
	// ESCALA §19.13 (b2b_v1): o fallback de importacao com premio segue o
	// residual medido do canal (mesmo numero de `power_fuel_import_t`).
	if (b2b_on()) {
		reset_b2b_counters_if_new_day();
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			const int product = fuel_product_of(ws, fuel);
			if (product >= 0 && product < ws.products) {
				ws.b2b_import_residual_t[
					static_cast<std::size_t>(product)] =
					ws.power_fuel_import_t[fuel];
			}
		}
	}
}


} // namespace ogs
