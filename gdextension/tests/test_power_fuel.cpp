// Leva P / etapa 1 (power_design.md §3, §6; ESCALA §19.3/§19.6): consertos de
// fundacao das usinas de energia.
//
//   1. UNIDADE: o espelho legado declara `fuel_t_per_mwh` em t/kWh; a massa
//      fisica da usina e' t/MWh. A flag `power_fuel` aplica a conversao
//      declarada (x1000) UMA vez e este teste TRAVA a unidade (gas 0,18
//      t/MWh, carvao 0,35, uranio 2,5e-5, oleo 0,23, biomassa 0,6).
//   2. DEMANDA NO MERCADO: a tonelada do dia entra em `city_input_demand`
//      (alvo de estoque da camada nacional/mundial) e em `desired`/`effective`
//      ANTES do comercio; a liquidacao nao cria demanda nova.
//   3. FOLHA: com a flag a usina paga o salario-dia do mundo
//      (`salary_day_xgs`), nao o 20,0 fixo (362x o salario).
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' o mundo de bolso e o
// estado extra (usina, estoque, preco) e' montado no teste. A faixa de massa
// do gas (1,28-1,36 Mt/dia) e' a do §7.1 do desenho para a geracao MEDIDA.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/blocks/power/power.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <map>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

// O fixture de bolso nao tem `gas`: o combustivel e' resolvido pelo ID do bem
// (`fuel_product_of`), entao o teste renomeia o bem de indice 4 ("oil") e
// publica preco/estoque no mercado da cidade. Nao muda o dado de jogo.
int gas_product(ogs::test::PocketWorld& world) {
	const int gas = world.product("oil");
	REQUIRE(gas >= 0);
	world.ws.product_names[static_cast<std::size_t>(gas)] = "gas";
	world.ws.product_lookup.erase("oil");
	world.ws.product_lookup["gas"] = gas;
	world.ws.cities[0].markets[gas].price = 10.0;
	return gas;
}

ogs::PowerPlant make_gas_plant(double generated_mwh) {
	ogs::PowerPlant plant;
	plant.id = "GAS-TEST";
	plant.city_index = 0;  // AGRA
	plant.fuel = ogs::POWER_GAS;
	plant.mw = 1000.0;
	plant.owner_nation = "AAA";
	plant.capex = 0.0;
	plant.opex_per_mwh = 0.0;
	plant.jobs = 0.0;
	plant.wage = 0.0;
	plant.generated_mwh = generated_mwh;
	plant.initial = true;
	return plant;
}

}  // namespace

TEST_CASE("power_fuel: a unidade e' t/MWh, nao t/kWh (P-D1)") {
	ogs::PowerParams params;
	// O espelho legado (power_params.json e o default de sim/power.h) declara
	// t/kWh; o caminho legado le exatamente esse numero.
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_GAS, false)
		== Approx(0.00018));
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_GAS, true)
		== Approx(0.18));
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_COAL, true)
		== Approx(0.35));
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_OIL, true)
		== Approx(0.23));
	// P0 (§19.2): 2,5e-5 t/MWh = 2,5e-8 t/kWh no espelho legado.
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_NUCLEAR, true)
		== Approx(2.5e-5));
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_BIOMASS, true)
		== Approx(0.60));
	// Renovavel nao tem insumo: a conversao nao inventa massa.
	CHECK(ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_SOLAR, true)
		== Approx(0.0));
	CHECK(ogs::kFuelUnitTPerKwhToTPerMwh == 1000.0);

	// Sanidade de ordem de grandeza com a geracao MEDIDA do desenho (§2.3/§7.1,
	// default de 10 d): gas 7.542.789 MWh/dia a 0,15-0,18 t/MWh = 1,13-1,36
	// Mt/dia (a faixa do dado real). O bug antigo dava 1.358 t/dia (x1000 a
	// menos); este teste reprova se a escala voltar para t/kWh.
	const double gas_day_mwh = 7542789.0;
	const double gas_mass = gas_day_mwh
		* ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_GAS, true);
	CHECK(gas_mass > 1.2e6);
	CHECK(gas_mass < 1.4e6);
	const double coal_mass = 8092269.0
		* ogs::power_fuel_rate_t_per_mwh(params, ogs::POWER_COAL, true);
	CHECK(coal_mass > 2.8e6);  // 0,35 t/MWh: 2,83 Mt/dia
	CHECK(coal_mass < 3.0e6);
}

TEST_CASE("power_fuel: demanda do dia entra no mercado antes do comercio") {
	ogs::test::PocketWorld world;
	const int gas = gas_product(world);
	world.ws.power_fuel = true;
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	world.ws.cities[0].markets[gas].stock = 1000.0;
	world.ws.power_plants.push_back(make_gas_plant(13200.0));

	const double tons = 13200.0
		* ogs::power_fuel_rate_t_per_mwh(world.ws.power_params,
			ogs::POWER_GAS, true);

	world.core.post_power_fuel_demand();
	REQUIRE(world.ws.power_fuel_demand.size()
		== world.ws.cities.size() * static_cast<std::size_t>(world.ws.products));
	CHECK(world.ws.power_fuel_demand[static_cast<std::size_t>(gas)]
		== Approx(tons));
	// Sinal de demanda no mercado da usina (pedido do dia, como a lavoura).
	CHECK(world.ws.cities[0].markets[gas].desired == Approx(tons));
	CHECK(world.ws.cities[0].markets[gas].effective == Approx(tons));
	// A lista de alvo de estoque que a camada nacional/mundial le inclui a
	// tonelada da usina.
	const std::vector<double> city_demand =
		world.core.city_input_demand_for_diag();
	REQUIRE(city_demand.size() > static_cast<std::size_t>(gas));
	CHECK(city_demand[static_cast<std::size_t>(gas)] >= tons - 1e-6);

	// Liquidacao: compra o estoque local e o residuo cai no fallback medido;
	// nao cria demanda nova (`effective` nao recebe a tonelada de novo).
	world.core.phase_power_settle();
	CHECK(world.ws.power_fuel_consumed_t[ogs::POWER_GAS] == Approx(tons));
	CHECK(world.ws.power_fuel_local_t[ogs::POWER_GAS] == Approx(1000.0));
	CHECK(world.ws.power_fuel_import_t[ogs::POWER_GAS]
		== Approx(tons - 1000.0));
	CHECK(world.ws.cities[0].markets[gas].effective == Approx(tons));
	CHECK(world.ws.cities[0].markets[gas].stock == Approx(0.0));
}

TEST_CASE("power_fuel: conta de luz vira receita do caixa da usina (B1)") {
	ogs::test::PocketWorld world;
	const int gas = gas_product(world);
	world.ws.power_fuel = true;
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	ogs::PowerCityState& state = world.ws.power_cities[0];
	state.has_data = true;
	state.connection = ogs::POWER_ISOLATED;
	state.served_mwh = 1000.0;
	state.tariff = 100.0;
	world.ws.cities[0].pop.savings = ogs::port_to_money(1.0e9);
	world.ws.cities[0].markets[gas].stock = 100.0;
	world.ws.cities[0].markets[gas].price = 10.0;
	ogs::PowerPlant plant = make_gas_plant(100.0);
	plant.opex_per_mwh = 0.01;
	plant.jobs = 1.0;
	plant.wage = 0.05;
	world.ws.power_plants.push_back(plant);

	const double money_before = world.core.money_total();
	world.core.phase_power_settle();

	// A conta de luz (30% das familias = 30.000) entra no caixa da usina e
	// paga o custo do dia (combustivel/O&M/salario); o residuo fica la'.
	CHECK(world.ws.power_plants[0].cash.ticks > 0);
	CHECK(world.ws.power_fuel_consumed_t[ogs::POWER_GAS]
		== Approx(100.0 * 0.18));
	CHECK(world.ws.power_fuel_local_t[ogs::POWER_GAS]
		== Approx(100.0 * 0.18));
	CHECK(world.ws.power_fuel_import_t[ogs::POWER_GAS] == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("power_fuel: usina debita EXATO o combustivel local+importado (B2)") {
	// Regressao do fix de B2: a conta de combustivel da usina atravessa UMA
	// vez a porta `Money` (floor no pagador) e o rateio local/importado e' por
	// maior-resto. Antes a parcela importada era arredondada para tick e a
	// local/debito ficavam crus, criando sub-tick por usina (sonda 1d:
	// +153 ticks/dia no passo `pay`). Aqui a importacao e' > 0 e os valores
	// sao fracionarios em sub-tick, entao o erro antigo apareceria.
	ogs::test::PocketWorld world;
	const int gas = gas_product(world);
	world.ws.power_fuel = true;
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	ogs::PowerCityState& state = world.ws.power_cities[0];
	state.has_data = true;
	state.connection = ogs::POWER_ISOLATED;
	state.served_mwh = 1000.0;
	state.tariff = 100.0;
	// Atacado zero: a usina nao recebe margem de rede; a conta das familias
	// vira receita integral da geracao (o delta da poupanca abaixo a mede).
	state.price = 0.0;
	state.average_cost = 0.0;
	// So' as familias pagam: nenhuma parcela industrial/servico/governo.
	world.ws.power_params.share_industry = 0.0;
	world.ws.power_params.share_services = 0.0;
	world.ws.power_params.share_other = 0.0;
	world.ws.cities[0].pop.savings = ogs::port_to_money(1.0e9);
	// Importacao > 0: o estoque local (0,37 t) cobre so' parte das 18,22 t.
	world.ws.cities[0].markets[gas].stock = 0.37;
	// Preco fracionario: a conversao do combustivel cai entre ticks.
	world.ws.cities[0].markets[gas].price = 10.1234567;
	world.ws.cities[0].firm_cash = ogs::port_to_money(0.0);
	ogs::PowerPlant plant = make_gas_plant(101.234);
	plant.cash = ogs::port_to_money(1000.0);
	plant.opex_per_mwh = 0.0;
	plant.jobs = 0.0;
	plant.wage = 0.0;
	world.ws.power_plants.push_back(plant);

	const ogs::Money foreign_before = world.ws.foreign_cash;
	const ogs::Money pop_before = world.ws.cities[0].pop.savings;
	const ogs::Money plant_before = world.ws.power_plants[0].cash;
	const double money_before = world.core.money_total();

	world.core.phase_power_settle();

	const ogs::PowerPlant& after = world.ws.power_plants[0];
	REQUIRE(world.ws.power_fuel_local_t[ogs::POWER_GAS] > 0.0);
	REQUIRE(world.ws.power_fuel_import_t[ogs::POWER_GAS] > 0.0);
	// O caixa da usina nunca fica negativo.
	CHECK(after.cash.ticks >= 0);
	// Com atacado zero a conta das familias vira receita integral da usina;
	// o delta da poupanca das familias e' essa receita (sem salario no dia).
	const ogs::Money revenue = pop_before - world.ws.cities[0].pop.savings;
	REQUIRE(revenue.ticks > 0);
	// O credito local (caixa das firmas) e o importado (exterior) sao o que a
	// usina debita: o mesmo `Money` da porta, sem segunda quantizacao.
	const double local_credit = ogs::port_to_double(world.ws.cities[0].firm_cash);
	const ogs::Money import_credit = world.ws.foreign_cash - foreign_before;
	// B6: o caixa da usina e' `Money`, entao o delta ja' e' tick inteiro.
	const ogs::Money plant_debit = plant_before + revenue - after.cash;
	CHECK(local_credit > 0.0);
	CHECK(import_credit.ticks > 0);
	// Cada credito e' um numero INTEIRO de ticks (maior-resto, porta unica).
	CHECK(ogs::port_to_double(ogs::port_to_money(local_credit))
		== local_credit);
	const ogs::Money credited = ogs::port_to_money(
		local_credit + ogs::port_to_double(import_credit));
	CHECK(plant_debit.ticks > 0);
	CHECK(credited.ticks == plant_debit.ticks);
	// Conservacao do mundo: nenhum sub-tick ganho nem perdido.
	CHECK(ogs::port_to_money(world.core.money_total() - money_before)
		.is_zero());
}

TEST_CASE("power_fuel: OFF mantem o caminho anterior (sem demanda nova)") {
	ogs::test::PocketWorld world;
	const int gas = gas_product(world);
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	world.ws.power_plants.push_back(make_gas_plant(13200.0));
	REQUIRE(world.ws.power_fuel == false);

	world.core.post_power_fuel_demand();
	CHECK(world.ws.power_fuel_demand.empty());
	CHECK(world.ws.cities[0].markets[gas].effective == Approx(0.0));
	CHECK(world.ws.cities[0].markets[gas].desired == Approx(0.0));
	// A liquisacao legada continua postando `effective` com a taxa t/kWh.
	world.core.phase_power_settle();
	CHECK(world.ws.cities[0].markets[gas].effective
		== Approx(13200.0 * 0.00018));
	CHECK(world.ws.power_fuel_consumed_t[ogs::POWER_GAS] == Approx(0.0));
}

TEST_CASE("power_fuel: folha da usina no salario-dia do mundo (P-D7)") {
	ogs::PowerParams params;
	ogs::PowerNationDef nation;
	ogs::PowerCityDef def;
	def.park[ogs::POWER_GAS] = 100.0;
	def.cap[ogs::POWER_GAS] = 100.0;
	std::map<std::string, ogs::PowerNationDef> nations;
	nations["AAA"] = nation;
	std::map<std::string, ogs::PowerCityDef> cities;
	cities["AGRA"] = def;
	cities["PORTUS"] = def;

	SUBCASE("flag ON: wage = salary_day_xgs (nao o 20,0 fixo)") {
		ogs::test::PocketWorld world;
		world.ws.power_fuel = true;
		world.core.set_power_definitions(params, nations, cities, false);
		REQUIRE(!world.ws.power_plants.empty());
		// O fixture nao semeia wage_by_level: a ancora cai no salario inicial
		// declarado do nucleo (kLaborWageInitial), nunca em 0.
		CHECK(world.ws.power_params.salary_day_xgs
			== Approx(ogs::kLaborWageInitial));
		for (const ogs::PowerPlant& plant : world.ws.power_plants) {
			CHECK(plant.wage == Approx(ogs::kLaborWageInitial));
			CHECK(plant.wage < 1.0);
		}
	}

	SUBCASE("flag OFF: wage = 20,0 (caminho anterior bit a bit)") {
		ogs::test::PocketWorld world;
		REQUIRE(world.ws.power_fuel == false);
		world.core.set_power_definitions(params, nations, cities, false);
		REQUIRE(!world.ws.power_plants.empty());
		for (const ogs::PowerPlant& plant : world.ws.power_plants) {
			CHECK(plant.wage == Approx(20.0));
		}
	}
}

TEST_CASE("power_anchor: escala simulada e nivel de partida so' no caminho ON") {
	ogs::PowerParams params;
	params.demand_scale = 0.25;
	params.price_anchor = 0.40;
	params.retail_network_share_on = 0.35;
	// Os helpers são a porta única da regra: OFF devolve o caminho anterior.
	CHECK(ogs::power_price_anchor(params, false) == Approx(1.0));
	CHECK(ogs::power_price_anchor(params, true) == Approx(0.40));
	CHECK(ogs::power_retail_network_share(params, false)
		== Approx(params.retail_network_share));
	CHECK(ogs::power_retail_network_share(params, true) == Approx(0.35));
	CHECK(ogs::power_scale_fraction(params, false, 0.3) == Approx(0.3));
	CHECK(ogs::power_scale_fraction(params, true, 0.3) == Approx(0.25));
	// Sem escala declarada (0) o ON cai na escala legada do chamador.
	params.demand_scale = 0.0;
	CHECK(ogs::power_scale_fraction(params, true, 0.3) == Approx(0.3));
	params.demand_scale = 0.25;

	ogs::PowerNationDef nation;
	nation.access_pct = 100.0;
	nation.loss_pct = 0.0;
	nation.demand_base_mwh_day = 1000.0;
	nation.has_demand = true;
	ogs::PowerCityDef def;
	def.access_pct = 100.0;
	def.loss_pct = 0.0;
	def.park[ogs::POWER_GAS] = 100.0;
	def.cap[ogs::POWER_GAS] = 100.0;
	std::map<std::string, ogs::PowerNationDef> nations;
	nations["AAA"] = nation;
	std::map<std::string, ogs::PowerCityDef> cities;
	cities["AGRA"] = def;
	cities["PORTUS"] = def;

	SUBCASE("ON: parque e demanda-base usam a fracao simulada oficial") {
		ogs::test::PocketWorld world;
		world.ws.power_fuel = true;
		world.core.set_power_definitions(params, nations, cities, false);
		REQUIRE(world.ws.power_cities.size() == 2);
		double demand = 0.0;
		double mw = 0.0;
		for (const ogs::PowerCityState& state : world.ws.power_cities) {
			demand += state.demand_base_mwh;
		}
		for (const ogs::PowerPlant& plant : world.ws.power_plants) {
			mw += plant.mw;
		}
		CHECK(demand == Approx(1000.0 * 0.25));
		CHECK(mw == Approx(200.0 * 0.25));
	}

	SUBCASE("OFF: escala legada (sim/exibida) e custo integral") {
		ogs::test::PocketWorld world;
		REQUIRE(world.ws.power_fuel == false);
		world.core.set_power_definitions(params, nations, cities, false);
		REQUIRE(world.ws.power_cities.size() == 2);
		double demand = 0.0;
		double mw = 0.0;
		for (const ogs::PowerCityState& state : world.ws.power_cities) {
			demand += state.demand_base_mwh;
		}
		for (const ogs::PowerPlant& plant : world.ws.power_plants) {
			mw += plant.mw;
		}
		// O fixture tem sim_population == population (fração 1).
		CHECK(demand == Approx(1000.0));
		CHECK(mw == Approx(200.0));
	}
}
