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
	// B6: o pool do setor e' `Money`; cada pagamento entra quantizado UMA vez.
	Money pool = ws.power_cash;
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
		pool += charged_h;
		// R1a: pagamento ao setor de energia e EXTERNO ao caixa privado; com o
		// caixa unico ele sai do pool uma vez e respeita o sub-teto do setor
		// (fatia da receita medida). Desligado, e a conta de antes.
		// B6: o pedido passa UMA vez pela porta (floor no sub-teto) e o
		// efetivo devolvido e' o piso em ticks do debito; a fracao de tick
		// volta ao pagador (nunca vira dinheiro no pool).
		const Money request_i = port_to_money_bounded(bill_i,
			city.firm_external_room_request(bill_i));
		const double paid_i_units = request_i.ticks > 0
			? city.firm_external_pay(port_to_double(request_i),
				City::kR1Energy) : 0.0;
		const Money paid_i = std::min(request_i,
			Money::from_units_floor(paid_i_units));
		if (paid_i_units > port_to_double(paid_i)) {
			city.firm_receive(paid_i_units - port_to_double(paid_i));
		}
		pool += paid_i;
		const Money request_s = port_to_money_bounded(bill_s,
			city.service_external_room_request(bill_s));
		const double paid_s_units = request_s.ticks > 0
			? city.service_external_pay(port_to_double(request_s),
				City::kR1Energy) : 0.0;
		const Money paid_s = std::min(request_s,
			Money::from_units_floor(paid_s_units));
		if (paid_s_units > port_to_double(paid_s)) {
			city.service_receive(paid_s_units - port_to_double(paid_s));
		}
		pool += paid_s;
		// B6: contador municipal pela porta limitada; o efetivo ja' em ticks.
		const Money paid_g = treasury::take_budget_money(city,
			port_to_money(bill_g));
		pool += paid_g;
		// Remuneração do atacado (custo médio do período). A tarifa é
		// normalmente maior; a margem vai ao Estado/distribuidora. Se a tarifa
		// ficar abaixo do atacado, o Estado cobre até o próprio orçamento; o
		// resto é perda do setor (não se cria dinheiro).
		const double wholesale = state.average_cost > 0.0
			? state.average_cost : state.price;
		const Money paid_total = charged_h + paid_i + paid_s + paid_g;
		// B6: a conta de geracao e' quantizada UMA vez; a margem e' a
		// diferenca EXATA em ticks (pode ser negativa = subsidio).
		const Money wholesale_total = port_to_money(served * wholesale);
		const Money margin = paid_total - wholesale_total;
		Money to_state{};
		// R1c (QA t177): deficit que o Estado NAO cobriu no dia. Com a flag ON
		// e o deficit integral; com OFF, o excedente ao orcamento da cidade.
		// So medicao: nao muda a liquidacao.
		Money uncovered{};
		if (margin.ticks > 0) {
			to_state = margin;
		} else if (margin.ticks < 0) {
			// R1c: com `firms_own_cash` ligada o Estado nao cobre
			// automaticamente o deficit tarifario do setor eletrico (aporte
			// publico automatico a empresa); a diferenca fica como perda
			// declarada do setor.
			const Money want = -margin;
			if (!ws.firms_own_cash) {
				// B4/B6: o subsidio debita o contador em ticks e vai ao pool
				// com o MESMO valor; o nao coberto fica declarado.
				const Money subsidy =
					treasury::take_budget_money(city, want);
				to_state = -subsidy;
			}
			uncovered = want + to_state;
		}
		if (to_state.ticks > 0) {
			pool -= to_state;
			city.government_budget += port_to_double(to_state);
		} else if (to_state.ticks < 0) {
			pool += -to_state;
		}
		const auto grid_found = ws.power_grids.find(city.nation);
		if (grid_found != ws.power_grids.end()) {
			grid_found->second.retail_margin += to_state;
			grid_found->second.retail_uncovered +=
				port_to_double(uncovered);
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
		? std::clamp(port_to_double(pool) / total_cost, 0.0, 1.0) : 0.0;
	// R1c (QA t177): custo de geracao do dia que o pool NAO conseguiu pagar.
	// Perda declarada do setor (nao vira divida) e contador da sonda
	// `--r1-diag`; nao muda `pay_ratio` nem os pagamentos.
	ws.power_cost_unpaid = std::max(0.0, total_cost - port_to_double(pool));
	// B6: cada perna e' quantizada UMA vez e limitada ao pool restante
	// (floor, nunca acima do caixa); os recebedores creditam o MESMO `Money`.
	Money paid_total{};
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
		const Money remaining = pool - paid_total;
		const double fuel_want = (fuel_local[p] + fuel_import[p])
			* pay_ratio;
		Money fuel_money{};
		if (fuel_want > 0.0 && fuel_product[p] >= 0
				&& fuel_product[p] < ws.products) {
			fuel_money = port_to_money_bounded(fuel_want,
				port_to_double(remaining));
			if (fuel_money.ticks > 0) {
				// O combustível LOCAL saiu do mercado da própria cidade: quem
				// vendeu foram as firmas dessa cidade (é a única origem que o
				// mercado registra). A parcela IMPORTADA sai do país. O rateio
				// e' por maior-resto: local + importado == fuel_money EXATO.
				const std::vector<Money> parts =
					split_largest_remainder(fuel_money,
						{fuel_local[p], fuel_import[p]});
				// R1a: receita do gerador e do O&M entra pelo credito do
				// setor de firmas (com o caixa unico, credita o pool).
				city.firm_receive(port_to_double(parts[0]));
				// R3.0 (sonda): combustivel importado do setor eletrico.
				ws.r3.note("fuel_import", city.nation,
					port_to_double(parts[1]));
				ws.foreign_cash += parts[1];
				// R3e: combustivel importado (importacao de bens CA -valor;
				// dF = +valor, X sobe).
				bop::note_x(ws, city.nation, "fuel_import",
					port_to_double(parts[1]),
					-port_to_double(parts[1]), 0.0);
			}
		}
		const Money opex_money = port_to_money_bounded(
			opex[p] * pay_ratio,
			port_to_double(remaining - fuel_money));
		city.firm_receive(port_to_double(opex_money));
		const Money wages_money = port_to_money_bounded(
			wages[p] * pay_ratio,
			port_to_double(remaining - fuel_money - opex_money));
		credit_households(city.pop, wages_money);
		paid_total += fuel_money + opex_money + wages_money;
	}
	if (paid_total.ticks < pool.ticks) {
		pool -= paid_total;
	} else {
		// Tolerancia declarada de 1 tick pos-debito: o pagador fica com a
		// fracao de tick e o pool nunca fica negativo.
		pool = Money{};
	}
	// 4. Lucro (o que sobrou) ao dono; soma zero (sai de `power_cash`).
	double generated_total = 0.0;
	std::vector<double> profit_weights(plant_count, 0.0);
	for (std::size_t p = 0; p < plant_count; ++p) {
		const PowerPlant& plant = ws.power_plants[p];
		const double generated = std::max(0.0, plant.generated_mwh);
		generated_total += generated;
		if (generated > 0.0 && plant_city_in_range(ws, plant)) {
			profit_weights[p] = generated;
		}
	}
	if (pool.ticks > 0 && generated_total > 1e-9) {
		// B6: rateio por maior-resto sobre os ticks; a soma das partes e' o
		// pool EXATO (nenhum sub-tick criado nem perdido).
		const std::vector<Money> profit =
			split_largest_remainder(pool, profit_weights);
		for (std::size_t p = 0; p < plant_count; ++p) {
			if (profit[p].ticks <= 0) {
				continue;
			}
			const PowerPlant& plant = ws.power_plants[p];
			if (!plant_city_in_range(ws, plant)) {
				continue;
			}
			City& city =
				ws.cities[static_cast<std::size_t>(plant.city_index)];
			if (plant.owner_group.empty()) {
				city.government_budget += port_to_double(profit[p]);
			} else {
				Group* group = find_group(plant.owner_group);
				if (group != nullptr) {
					group->cash += port_to_double(profit[p]);
				} else {
					city.government_budget += port_to_double(profit[p]);
				}
			}
		}
		pool = Money{};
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
	ws.power_cash = pool;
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
					sum += port_to_double(plant.cash);
				}
				return sum;
			}(), [&] {
				double sum = 0.0;
				for (const EnergyCompany& company : ws.energy_companies) {
					sum += port_to_double(company.cash);
				}
				return sum;
			}(), debug_budget, debug_works, now + debug_budget + debug_works);
	};
	trace_settle("start");
	ws.power_cash = Money{};
	// QA t156: soma do split da conta publica (conta cobrada x o que o
	// Tesouro de fato pagou) e do destino da conta coletada.
	double tr_bill_gov = 0.0;
	double tr_real_treasury = 0.0;
	double tr_generation = 0.0;
	double tr_network = 0.0;
	for (auto& row : ws.power_grids) {
		row.second.retail_margin = Money{};
	}
	// Usinas privadas: a margem EMA 30 d do cérebro D-131 usa a amostra do
	// dia, não um acumulado. Só com a flag ON; OFF não toca no livro.
	if (ws.private_plants) {
		for (EnergyCompany& company : ws.energy_companies) {
			company.last_day_revenue = Money{};
			company.last_day_cost = Money{};
		}
	}

	// 1. Coleta a conta por cidade. As expressoes sao as mesmas do caminho
	// legado; a diferenca e' que o dinheiro vai para os geradores, nao para
	// um pool global.
	std::vector<Money> city_bill(city_count, Money{});
	std::vector<Money> city_bill_isolated(city_count, Money{});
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
		// B6: pedido quantizado UMA vez, limitado ao sub-teto do setor; o
		// efetivo devolvido e' o piso em ticks do que a firma pagou e a fracao
		// de tick volta para a firma (nunca vira dinheiro no pool).
		const Money request_i = port_to_money_bounded(bill_i,
			city.firm_external_room_request(bill_i));
		const double paid_i_units = request_i.ticks > 0
			? city.firm_external_pay(port_to_double(request_i),
				City::kR1Energy) : 0.0;
		const Money paid_i = std::min(request_i,
			Money::from_units_floor(paid_i_units));
		if (paid_i_units > port_to_double(paid_i)) {
			city.firm_receive(paid_i_units - port_to_double(paid_i));
		}
		const Money request_s = port_to_money_bounded(bill_s,
			city.service_external_room_request(bill_s));
		const double paid_s_units = request_s.ticks > 0
			? city.service_external_pay(port_to_double(request_s),
				City::kR1Energy) : 0.0;
		const Money paid_s = std::min(request_s,
			Money::from_units_floor(paid_s_units));
		if (paid_s_units > port_to_double(paid_s)) {
			city.service_receive(paid_s_units - port_to_double(paid_s));
		}
		// O contador regional e' o LIMITE do mes; o gasto publico debita este
		// contador e a reconciliacao do dia cobra o Tesouro (contrato R1b).
		// Debitar o Tesouro direto aqui deixaria o contador "nao gasto" e a
		// fase fiscal gastaria o mesmo limite de novo (QA t151).
		// B4: valor do contador quantizado UMA vez (a contraparte recebe o
		// mesmo tick; o fecho do Tesouro cai em ticks exatos).
		Money paid_g = port_to_money_bounded(bill_g,
			std::max(0.0, city.government_budget));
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
			const Money open_cap = Money::from_units_floor(
				std::max(0.0, city.regional_budget_open_services));
			if (paid_g.ticks > open_cap.ticks) {
				paid_g = open_cap;
			}
			// B6: o Tesouro devolve o EFETIVO no MESMO `Money` (uma
			// quantizacao so'); o contador absorve exatamente o que saiu do
			// ledger. Re-quantizar o devolvido com floor perdia 1 tick por
			// cidade (59 ticks no dia 1 da sonda ON).
			paid_g = treasury::spend_money(ws, city.nation, paid_g);
			tr_real_treasury += port_to_double(paid_g);
			city.government_budget -= port_to_double(paid_g);
			// Absorve na abertura EXATAMENTE o que o Tesouro pagou, para a
			// reconciliacao nao cobrar a mesma parcela de novo.
			city.regional_budget_open_services -= port_to_double(paid_g);
		} else {
			city.government_budget -= port_to_double(paid_g);
		}
		tr_bill_gov += port_to_double(paid_g);
		// F2 (t151): restaura o SPLIT do caminho legado. So' a parcela de
		// GERACAO (`served x atacado`) e' receita das usinas; a margem de
		// rede/tributos (a tarifa menos o atacado) vai ao Estado pelo caixa
		// que ja' existe — orcamento da cidade no OFF, contador reconciliado
		// no Tesouro no ON (a reconciliacao do dia coleta a receita). O que o
		// consumidor NAO pagou nao vira receita de ninguem (perda do setor).
		const Money paid_total = charged_h + paid_i + paid_s + paid_g;
		const double wholesale = state.average_cost > 0.0
			? state.average_cost : state.price;
		// B6: a fatia de geracao e' o `Money` da conta limitado ao atacado;
		// a margem de rede e' a diferenca EXATA em ticks.
		const Money generation_bill = wholesale > 0.0
			? std::min(paid_total, port_to_money(served * wholesale))
			: paid_total;
		const Money network_margin = paid_total - generation_bill;
		city_bill[index] = generation_bill;
		tr_generation += port_to_double(generation_bill);
		tr_network += port_to_double(network_margin);
		const auto grid_found = ws.power_grids.find(city.nation);
		if (grid_found != ws.power_grids.end()) {
			if (network_margin.ticks > 0) {
				grid_found->second.retail_margin += network_margin;
			}
		}
		if (network_margin.ticks > 0) {
			// Receita publica pelo contador: a reconciliacao do dia (antes do
			// fecho) leva o excedente ao Tesouro. Mesmo caminho do legado.
			city.government_budget += port_to_double(network_margin);
		}
		const auto grid_check = ws.power_grids.find(city.nation);
		const bool national = state.connection != POWER_ISOLATED
			&& grid_check != ws.power_grids.end()
			&& grid_check->second.exists;
		if (!national) {
			city_bill_isolated[index] = city_bill[index];
			city_bill[index] = Money{};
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
					// B6: acumuladores em ticks (o adiantamento ja' saiu do
					// dono no trade; aqui so' se registra o custo do dia).
					owner_company->cost_total += port_to_money(applied);
					owner_company->last_day_cost += port_to_money(applied);
				}
			}
			const double excess = prepaid - applied;
			if (excess > 1e-9) {
				// B6: o pedido vai em ticks e a usina credita o PISO do que a
				// firma pagou; a fracao de tick volta para a firma.
				const Money want = port_to_money_bounded(excess, excess);
				const double refund = want.ticks > 0
					? city.firm_pay(port_to_double(want), City::kR1Energy)
					: 0.0;
				const Money refund_money = std::min(want,
					Money::from_units_floor(refund));
				plant.cash += refund_money;
				if (refund > port_to_double(refund_money)) {
					city.firm_receive(refund - port_to_double(refund_money));
				}
			}
		}
	}

	trace_settle("costs");

	// 3. Reparte a conta coletada entre as usinas geradoras. Por nacao/rede:
	// a parcela da conta que corresponde a energia importada vai aos
	// exportadores, proporcional ao `export_mwh` da rede; o resto fica com as
	// plantas da propria nacao. Cidade isolada paga as plantas da cidade. O
	// que nao tiver gerador fica no caixa do setor (`power_cash`), nunca some.
	std::map<std::string, Money> nation_bill;
	std::map<std::string, double> nation_gen;
	std::map<std::string, double> nation_import;
	std::map<std::string, double> nation_export;
	std::map<std::string, std::vector<int>> nation_plants;
	std::vector<std::vector<int>> city_plants(city_count);
	std::vector<Money> plant_revenue(plant_count, Money{});
	Money total_bill{};
	double total_gen = 0.0;
	for (std::size_t index = 0; index < city_count; ++index) {
		total_bill += city_bill[index] + city_bill_isolated[index];
		if (city_bill[index].ticks > 0) {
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
	Money unallocated = total_bill;
	// B6: rateio por maior-resto sobre os ticks gerados (soma exata; o
	// pagador nao perde fracao de tick por perna).
	const auto distribute = [&](const std::vector<int>& plants,
			Money pool) {
		if (pool.ticks <= 0 || plants.empty()) {
			return;
		}
		std::vector<double> weights(plants.size(), 0.0);
		double gen_sum = 0.0;
		for (std::size_t slot = 0; slot < plants.size(); ++slot) {
			const double gen = std::max(0.0,
				ws.power_plants[static_cast<std::size_t>(plants[slot])]
					.generated_mwh);
			weights[slot] = gen;
			gen_sum += gen;
		}
		if (!(gen_sum > 1e-9)) {
			return;
		}
		const std::vector<Money> parts =
			split_largest_remainder(pool, weights);
		for (std::size_t slot = 0; slot < plants.size(); ++slot) {
			plant_revenue[static_cast<std::size_t>(plants[slot])]
				+= parts[slot];
		}
		unallocated -= pool;
	};
	std::map<std::string, Money> own_pool;
	Money export_pool{};
	for (const auto& row : nation_bill) {
		const double gen = nation_gen[row.first];
		const double imported = nation_import[row.first];
		const double supply = gen + imported;
		const double own_share = supply > 1e-9
			? std::clamp(gen / supply, 0.0, 1.0) : 0.0;
		const std::vector<Money> halves = split_largest_remainder(
			row.second, {own_share, 1.0 - own_share});
		own_pool[row.first] = halves[0];
		export_pool += halves[1];
	}
	double export_total = 0.0;
	for (const auto& row : nation_export) {
		export_total += row.second;
	}
	std::map<std::string, Money> exporter_receive;
	if (export_pool.ticks > 0 && export_total > 1e-9) {
		std::vector<std::string> nations;
		std::vector<double> weights;
		nations.reserve(nation_export.size());
		weights.reserve(nation_export.size());
		for (const auto& row : nation_export) {
			nations.push_back(row.first);
			weights.push_back(row.second);
		}
		const std::vector<Money> parts =
			split_largest_remainder(export_pool, weights);
		for (std::size_t i = 0; i < nations.size(); ++i) {
			exporter_receive[nations[i]] = parts[i];
		}
		// Sem exportador declarado a parcela simplesmente continua em
		// `unallocated` (ja' esta' la'; nao somar de novo).
	}
	for (std::size_t index = 0; index < city_count; ++index) {
		if (city_bill_isolated[index].ticks > 0) {
			distribute(city_plants[index], city_bill_isolated[index]);
		}
	}
	for (const auto& row : own_pool) {
		Money pool = row.second;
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
	if (unallocated.ticks > 0) {
		if (total_gen > 1e-9) {
			std::vector<int> all_plants;
			all_plants.reserve(plant_count);
			for (std::size_t p = 0; p < plant_count; ++p) {
				if (ws.power_plants[p].generated_mwh > 0.0
						&& plant_city_in_range(ws, ws.power_plants[p])) {
					all_plants.push_back(static_cast<int>(p));
				}
			}
			distribute(all_plants, unallocated);
		} else {
			ws.power_cash += unallocated;
			unallocated = Money{};
		}
	}
	// Fecho exato por construcao (maior-resto): a soma dos creditos e' a
	// conta coletada. O antigo ajuste de `double` deixa de existir.
	for (std::size_t p = 0; p < plant_count; ++p) {
		ws.power_plants[p].cash += plant_revenue[p];
	}
	trace_settle("revenue");

	// 4. A usina paga o custo do dia do PROPRIO caixa. Se faltar, a D-126
	// (mesmo credor/teto) entra como reserva; o resto fica como perda
	// declarada do setor, como no caminho legado.
	double total_cost = 0.0;
	Money total_paid{};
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
		// B6: a injecao (equity/Tesouro/contador) entra no caixa da usina
		// quantizada UMA vez e limitada ao caixa do pagador.
		if (port_to_double(plant.cash) + 1e-9 < plant_cost) {
			const double gap = plant_cost - port_to_double(plant.cash);
			if (owner_company != nullptr) {
				if (energy_company_is_state(*owner_company)) {
					Money injected{};
					if (treasury::enabled(ws)) {
						// B6: uma quantizacao so' e o EFETIVO devolvido e'
						// o que entra no caixa da usina.
						injected = treasury::spend_money(ws, city.nation,
							port_to_money_bounded(gap, gap));
					} else {
						injected = treasury::take_budget_money(city,
							port_to_money_bounded(gap, gap));
					}
					plant.cash += injected;
				} else {
					const Money injected = port_to_money_bounded(
						std::min(gap,
							port_to_double(owner_company->cash)),
						port_to_double(owner_company->cash));
					owner_company->cash -= injected;
					plant.cash += injected;
				}
			} else {
				double granted = 0.0;
				crisis::borrow_plant_working_capital(ws, *this, plant,
					gap, &granted, &ws.bank_money_today);
			}
		}
		const double available = port_to_double(plant.cash);
		const double pay_ratio = std::clamp(available / plant_cost,
			0.0, 1.0);
		const double fuel_want = (fuel_local[p] + fuel_import[p])
			* pay_ratio;
		// B2/B6: a conta de combustivel passa UMA vez pela porta (floor no
		// pagador) e o rateio local/importado e' por maior-resto. A usina
		// debita EXATAMENTE o `Money` que os recebedores creditam.
		Money fuel_money{};
		if (fuel_want > 0.0) {
			fuel_money = port_to_money_bounded(fuel_want,
				port_to_double(plant.cash));
			if (fuel_money.ticks > 0 && fuel_product[p] >= 0
					&& fuel_product[p] < ws.products) {
				const std::vector<Money> parts = split_largest_remainder(
					fuel_money,
					{fuel_local[p], fuel_import[p]});
				city.firm_receive(port_to_double(parts[0]));
				ws.r3.note("fuel_import", city.nation,
					port_to_double(parts[1]));
				ws.foreign_cash += parts[1];
				bop::note_x(ws, city.nation, "fuel_import",
					port_to_double(parts[1]),
					-port_to_double(parts[1]), 0.0);
			} else {
				// Sem produto/recebedor o combustivel nao e' debitado (o
				// dinheiro fica no caixa da usina, nao vira perda silenciosa).
				fuel_money = Money{};
			}
		}
		const Money opex_money = port_to_money_bounded(
			opex[p] * pay_ratio,
			port_to_double(plant.cash - fuel_money));
		city.firm_receive(port_to_double(opex_money));
		const Money wages_money = port_to_money_bounded(
			wages[p] * pay_ratio,
			port_to_double(plant.cash - fuel_money - opex_money));
		credit_households(city.pop, wages_money);
		const Money paid = fuel_money + opex_money + wages_money;
		plant.cash = plant.cash - paid;
		if (plant.cash.ticks < 0) {
			// Tolerancia declarada de 1 tick pos-debito.
			plant.cash = Money{};
		}
		total_paid += paid;
		// Contabilidade do dono (não cria dinheiro): receita creditada e custo
		// efetivamente pago no dia, para a margem EMA do cérebro D-131.
		if (owner_company != nullptr) {
			owner_company->revenue_total += plant_revenue[p];
			owner_company->last_day_revenue += plant_revenue[p];
			owner_company->cost_total += paid;
			owner_company->last_day_cost += paid;
		}
		const double unpaid = plant_cost - port_to_double(paid);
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
			Money surplus = plant.cash;
			plant.cash = Money{};
			if (surplus.ticks <= 0) {
				continue;
			}
			City& city =
				ws.cities[static_cast<std::size_t>(plant.city_index)];
			if (!plant.owner_company.empty()) {
				EnergyCompany* company = find_energy_company(ws,
					plant.owner_company);
				if (company == nullptr) {
					city.government_budget += port_to_double(surplus);
				} else if (energy_company_is_state(*company)) {
					if (treasury::enabled(ws)) {
						treasury::credit_dividend(ws, city.nation,
							port_to_double(surplus));
					} else {
						city.government_budget += port_to_double(surplus);
					}
				} else {
					company->cash += surplus;
				}
			} else if (!plant.owner_group.empty()) {
				Group* group = find_group(plant.owner_group);
				if (group != nullptr) {
					group->cash += port_to_double(surplus);
				} else {
					city.government_budget += port_to_double(surplus);
				}
			} else {
				city.government_budget += port_to_double(surplus);
			}
		}
	}
	ws.power_cost_unpaid = std::max(0.0, total_cost - port_to_double(total_paid));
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
