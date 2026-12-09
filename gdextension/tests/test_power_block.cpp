// FASE Blocos / F1.3 - casos do bloco B6 (Energia) sobre a fixture power_1n
// (1 nacao, 2 cidades - 1 conectada e 1 isolada -, gas 100 MW e hidro 50 MW).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `phase_power` faz demanda -> merito -> preco marginal -> racionamento;
//   * `phase_power_settle` cobra a conta, paga combustivel/O&M/salarios e
//     conserva o dinheiro do mundo.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e serve so
// para provar cada regra do bloco em milissegundos. Ver
// docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_world.h"

#include "sim/blocks/power/power.h"
#include "sim/sim_core.h"
#include "sim/sim_labor.h"

#include <cmath>

using doctest::Approx;

namespace {

// Custo marginal declarado da usina no despacho (mesma formula de
// `phase_power`, caminho OFF): (ancora * combustivel + O&M) * price_anchor.
double plant_cost(const ogs::WorldState& ws, int fuel, double fuel_price,
		bool local) {
	const ogs::PowerParams& params = ws.power_params;
	const double anchor = params.salary_day_xgs > 0.0
		? params.salary_day_xgs : ogs::kLaborWageInitial;
	const double rate = ogs::power_fuel_rate_t_per_mwh(params, fuel,
		ws.power_fuel);
	const double fuel_cost = ogs::power_fuel_is_thermal(fuel)
		? rate * fuel_price * (local ? 1.0 : params.fuel_import_premium) : 0.0;
	return (anchor * fuel_cost + params.opex_per_mwh[fuel])
		* ogs::power_price_anchor(params, ws.power_fuel);
}

} // namespace

TEST_CASE("energia: fixture power_1n carrega 1 nacao, 2 cidades e 2 usinas") {
	ogs::test::BlockWorld world("power_1n.json");

	CHECK(world.ws.products == 1);
	CHECK(world.ws.cities.size() == 2);
	REQUIRE(world.ws.power_ready);
	REQUIRE(world.ws.power_cities.size() == 2);
	REQUIRE(world.ws.power_plants.size() == 2);
	CHECK(world.ws.power_cities[world.city_index("GRID")].connection
		== ogs::POWER_CONNECTED);
	CHECK(world.ws.power_cities[world.city_index("ISLE")].connection
		== ogs::POWER_ISOLATED);
	REQUIRE(world.ws.power_grids.count("AAA") == 1);
	CHECK(world.ws.power_grids.at("AAA").exists);
	CHECK(world.ws.power_grids.at("AAA").connected == 1);
	CHECK(world.ws.power_grids.at("AAA").isolated == 1);
	// Parametros monetarios resolvidos a partir da ancora declarada.
	CHECK(world.ws.power_params.price_ceiling
		== Approx(world.ws.power_params.price_ceiling_sd
			* ogs::kLaborWageInitial));
}

TEST_CASE("energia: merito despacha hidro antes do gas e preco = ultima ligada") {
	ogs::test::BlockWorld world("power_1n.json");
	const std::size_t grid = world.city_index("GRID");
	const double hydro_cost = plant_cost(world.ws, ogs::POWER_HYDRO, 40.0, true);
	const double gas_cost = plant_cost(world.ws, ogs::POWER_GAS, 40.0, true);
	REQUIRE(gas_cost > hydro_cost);

	world.core.phase_power();

	const ogs::PowerCityState& state = world.ws.power_cities[grid];
	// Hidro disponivel = 50 MW x CF 0,50 x 24 h = 600 MWh; o gas cobre o
	// restante da demanda fixa de 900 MWh/dia.
	CHECK(world.ws.power_plants[0].generated_mwh == Approx(600.0));
	CHECK(world.ws.power_plants[1].generated_mwh == Approx(300.0));
	CHECK(state.demand_mwh == Approx(900.0));
	CHECK(state.served_mwh == Approx(900.0));
	CHECK(state.price == Approx(gas_cost));
	CHECK(world.ws.power_grids.at("AAA").price == Approx(gas_cost));
	// O excedente hidraulico nao existe neste dia: a usina foi inteira.
	CHECK(world.ws.power_grids.at("AAA").curtailment_mwh == Approx(0.0));
}

TEST_CASE("energia: demanda coberta so pela hidro usa o custo da hidro") {
	ogs::test::BlockWorld world("power_1n.json");
	const std::size_t grid = world.city_index("GRID");
	const double hydro_cost = plant_cost(world.ws, ogs::POWER_HYDRO, 40.0, true);
	// 500 MWh/dia cabem nos 600 MWh da hidro: o gas nao e' despachado.
	world.ws.power_cities[grid].demand_base_mwh = 500.0;

	world.core.phase_power();

	const ogs::PowerCityState& state = world.ws.power_cities[grid];
	CHECK(world.ws.power_plants[0].generated_mwh == Approx(500.0));
	CHECK(world.ws.power_plants[1].generated_mwh == Approx(0.0));
	CHECK(state.price == Approx(hydro_cost));
	CHECK(state.served_mwh == Approx(500.0));
}

TEST_CASE("energia: racionamento acima da capacidade marca o teto e a falta") {
	ogs::test::BlockWorld world("power_1n.json");
	const std::size_t grid = world.city_index("GRID");
	// Capacidade do dia = hidro 600 + gas 1320 = 1920 MWh < 2000 MWh.
	world.ws.power_cities[grid].demand_base_mwh = 2000.0;

	world.core.phase_power();

	const ogs::PowerCityState& state = world.ws.power_cities[grid];
	CHECK(state.demand_mwh == Approx(2000.0));
	CHECK(state.served_mwh == Approx(1920.0));
	CHECK(state.price == Approx(world.ws.power_params.price_ceiling));
	CHECK(state.ration_days == 1);
	CHECK(state.lost_gdp > 0.0);
	// A falta limita a indústria e os servicos e deixa a cidade insatisfeita.
	CHECK(world.city("GRID").power_served_ratio == Approx(0.96));
	CHECK(world.city("GRID").power_industry_factor < 1.0);
	CHECK(world.city("GRID").power_service_factor < 1.0);
	CHECK(world.city("GRID").power_stress > 0.0);
}

TEST_CASE("energia: ilha isolada nao recebe energia da rede nacional") {
	ogs::test::BlockWorld world("power_1n.json");
	const std::size_t isle = world.city_index("ISLE");

	world.core.phase_power();

	const ogs::PowerCityState& state = world.ws.power_cities[isle];
	// A rede AAA tem sobra (900 MWh de 1920 MWh), mas a ilha nao tem usina e
	// nao troca com a rede: fica sem energia.
	CHECK(state.demand_mwh == Approx(100.0));
	CHECK(state.served_mwh == Approx(0.0));
	CHECK(state.price == Approx(world.ws.power_params.price_ceiling));
	CHECK(world.city("ISLE").power_served_ratio == Approx(0.0));
	CHECK(world.city("GRID").power_served_ratio == Approx(1.0));
}

TEST_CASE("energia: liquidacao conserva o dinheiro e consome combustivel") {
	ogs::test::BlockWorld world("power_1n.json");
	const int gas = world.product("gas");
	REQUIRE(gas == 0);
	const std::size_t grid = world.city_index("GRID");
	const double stock_before = world.city("GRID").markets[gas].stock;
	const double money_before = world.core.money_total();

	world.core.phase_power();
	world.core.phase_power_settle();

	// A conta das familias/firmas/servicos/governo vira receita e custo sem
	// criar nem destruir dinheiro; o caixa agregado do setor fecha em zero.
	CHECK(std::abs(world.core.money_total() - money_before) < 1e-6);
	CHECK(world.ws.power_cash == Approx(0.0));
	// O gas queimado pelo despacho saiu do mercado local (300 MWh x 0,00018
	// t/MWh no caminho legado OFF).
	const double burned = 300.0 * ogs::power_fuel_rate_t_per_mwh(
		world.ws.power_params, ogs::POWER_GAS, world.ws.power_fuel);
	CHECK(burned > 0.0);
	CHECK(world.city("GRID").markets[gas].stock
		== Approx(stock_before - burned));
	// A hidro nao compra combustivel.
	CHECK(world.ws.power_params.opex_per_mwh[ogs::POWER_HYDRO] > 0.0);
	CHECK(world.ws.power_plants[0].generated_mwh == Approx(600.0));
	CHECK(world.ws.power_plants[1].generated_mwh == Approx(300.0));
	CHECK(world.ws.power_cities[grid].served_mwh == Approx(900.0));
}
