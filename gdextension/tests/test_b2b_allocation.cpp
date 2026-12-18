// D-161 (rework.b2b_allocation) - testes unitarios da leva estrutural de
// alocacao do B2B: (d) pedido pela regua operada, (a) reserva pelo realizado
// D16 e (e) rateio deterministico pro-rata entre predios da mesma cidade.
//
// Hostilidades cobertas:
//   * OFF inerte (mesmo resultado do caminho legado, sem chave nova no save);
//   * (d) estoque zero nao posta mais que o fluxo operado e preserva as
//     parcelas nao nominais (fertilizante da lavoura e combustivel da usina);
//   * (a) reserva realizada libera com uso local baixo e mantem com uso alto
//     (vendedor entra na escada/lote pelo mesmo helper);
//   * (e) car x truck: rateio pro-rata deterministico independente da ordem;
//   * conservacao de estoque e dinheiro nos dois caminhos.
//
// Nenhum numero e' dado de simulacao: as fixtures sao sinteticas.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/agriculture_demand.h"
#include "sim/blocks/power/power.h"
#include "sim/efficiency.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

void seed_contract(ogs::test::PocketWorld& world) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.b2b_v1 = true;
}

double transit_amount(const ogs::test::PocketWorld& world,
		const std::string& to_city, int product) {
	double total = 0.0;
	for (const ogs::Shipment& shipment : world.ws.in_transit) {
		if (shipment.to_city == to_city && shipment.product == product) {
			total += shipment.amount;
		}
	}
	return total;
}

double stock_sum(const ogs::test::PocketWorld& world, int product) {
	double total = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		total += city.markets[product].stock;
	}
	return total;
}

double portus_timber_flow(ogs::test::PocketWorld& world, int timber) {
	const std::size_t products =
		static_cast<std::size_t>(world.ws.products);
	const std::vector<double> demand =
		world.core.city_input_demand_for_diag();
	REQUIRE(demand.size() == world.ws.cities.size() * products);
	return demand[1 * products + static_cast<std::size_t>(timber)];
}

void run_national_contract_only(ogs::test::PocketWorld& world) {
	const std::size_t products =
		static_cast<std::size_t>(world.ws.products);
	const std::size_t city_count = world.ws.cities.size();
	const std::vector<double> demand =
		world.core.city_input_demand_for_diag();
	REQUIRE(demand.size() == city_count * products);
	std::vector<double> in_transit(city_count * products, 0.0);
	std::vector<int> city_port(city_count, -1);
	std::vector<double> city_to_port_dist(city_count, 0.0);
	std::size_t shipments = 0;
	world.core.trade_b2b_contracts(false, 1000000, shipments, demand,
		in_transit, city_port, city_to_port_dist);
}

int rename_product(ogs::test::PocketWorld& world, const std::string& from,
		const std::string& to) {
	const int index = world.product(from);
	REQUIRE(index >= 0);
	world.ws.product_names[static_cast<std::size_t>(index)] = to;
	world.ws.product_lookup.erase(from);
	world.ws.product_lookup[to] = index;
	return index;
}

void add_sawmill(ogs::test::PocketWorld& world, const std::string& city_id,
		const std::string& building_id, double last_utilization) {
	const ogs::Building* template_building =
		world.building("PORTUS_SAWMILL");
	REQUIRE(template_building != nullptr);
	ogs::Building building = *template_building;
	building.id = building_id;
	building.city = city_id;
	building.city_index = -1;
	building.last_utilization = last_utilization;
	world.ws.buildings.push_back(building);
	world.core.rebuild_indexes(true);
}

ogs::PowerPlant make_gas_plant(double generated_mwh) {
	ogs::PowerPlant plant;
	plant.id = "GAS-TEST";
	plant.city_index = 1;  // PORTUS (compradora)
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

ogs::Recipe make_recipe(const std::string& id, int output,
		const std::vector<std::pair<int, double>>& inputs, double yield) {
	ogs::Recipe recipe;
	recipe.id = id;
	recipe.output = output;
	recipe.yield = yield;
	recipe.input_count = static_cast<int>(inputs.size());
	for (std::size_t slot = 0; slot < inputs.size(); ++slot) {
		recipe.inputs[slot] = inputs[slot].first;
		recipe.input_qty[slot] = inputs[slot].second;
	}
	recipe.capital_per_capacity = 1000.0;
	recipe.jobs_per_ton = 1.0;
	recipe.wage = 0.0;
	recipe.opex_per_ton = 0.0;
	return recipe;
}

ogs::Building make_building(const std::string& id, const std::string& city,
		int output, int recipe, double capacity, double last_utilization) {
	ogs::Building building;
	building.id = id;
	building.city = city;
	building.owner = "private";
	building.output_product = output;
	building.recipe = recipe;
	building.input_product = -1;
	building.capacity = capacity;
	building.output_scale = 1.0;
	building.jobs = capacity;
	building.workers = capacity;
	building.wage = 0.0;
	building.opex = ogs::Money{};
	building.last_utilization = last_utilization;
	ogs::eff::mature(building, false);
	return building;
}

// Mundo minimo do caso (e): uma cidade, dois predios no MESMO nivel
// topologico (planks e ammo, ambos consumindo timber da mesma cidade) e
// estoque de timber menor que a soma das necessidades. `reverse_order` troca
// o indice global dos predios (o caso car x truck do diagnostico).
ogs::WorldState make_ration_world(bool reverse_order) {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.active = true;
	ws.day = 0;
	ws.products = 3;
	ws.product_names = {"timber", "planks", "ammo"};
	for (int index = 0; index < ws.products; ++index) {
		ws.product_lookup[ws.product_names[static_cast<std::size_t>(index)]]
			= index;
	}
	ws.product_sectors.assign(ws.product_names.size(), "wood");
	ws.base_prices[0] = 30.0;
	ws.base_prices[1] = 60.0;
	ws.base_prices[2] = 200.0;
	ws.recipes.push_back(make_recipe("planks", 1, {{0, 1.0}}, 0.55));
	ws.recipes.push_back(make_recipe("ammo", 2, {{0, 1.0}}, 1.0));
	ws.recipe_lookup["planks"] = 0;
	ws.recipe_lookup["ammo"] = 1;

	ogs::City city;
	city.id = "CITY";
	city.name = "City";
	city.nation = "AAA";
	city.home_nation = "AAA";
	city.landmass = "L1";
	city.population = 100000.0;
	city.simulation_population = 100000.0;
	city.power_industry_factor = 1.0;
	city.markets[0].price = 30.0;
	city.markets[0].stock = 14.0;
	city.markets[1].price = 60.0;
	city.markets[1].sold_prev = 10.0;
	city.markets[2].price = 200.0;
	city.markets[2].sold_prev = 10.0;
	ws.cities.push_back(city);
	ws.city_lookup["CITY"] = 0;

	ogs::Building car = make_building("CAR", "CITY", 1, 0, 10.0, 1.0);
	ogs::Building truck = make_building("TRUCK", "CITY", 2, 1, 10.0, 1.0);
	if (reverse_order) {
		ws.buildings.push_back(truck);
		ws.buildings.push_back(car);
	} else {
		ws.buildings.push_back(car);
		ws.buildings.push_back(truck);
	}
	ws.buildings_by_city.assign(1, {});
	ws.buildings_by_city[0].push_back(0);
	ws.buildings_by_city[0].push_back(1);
	return ws;
}

}  // namespace

TEST_CASE("D-161 B2B allocation: OFF inerte e sem chave nova no save") {
	auto build = [](bool explicit_off) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		const int timber = world->product("timber");
		REQUIRE(timber >= 0);
		world->ws.cities[1].markets[timber].stock = 0.0;
		world->ws.cities[1].markets[timber].price =
			world->ws.base_prices[timber];
		world->ws.cities[0].markets[timber].stock = 100.0;
		world->ws.cities[0].markets[timber].price =
			world->ws.base_prices[timber];
		seed_contract(*world);
		if (explicit_off) {
			world->core.set_b2b_allocation(false);
		}
		run_national_contract_only(*world);
		return world;
	};
	auto control = build(false);
	auto explicit_off = build(true);
	CHECK(ogs::test::digest(control->ws, control->core)
		== ogs::test::digest(explicit_off->ws, explicit_off->core));
	const std::string saved = ogs::save::dump_json(
		ogs::save::to_value(explicit_off->ws, explicit_off->core));
	CHECK(saved.find("b2b_allocation") == std::string::npos);
	// O caminho OFF mantem o pedido explosivo nominal quando o estoque zera.
	const int timber = control->product("timber");
	const double flow = portus_timber_flow(*control, timber);
	CHECK(control->core.b2b_posted_today()[
		static_cast<std::size_t>(timber)] == Approx(flow).epsilon(1e-9));
	CHECK(control->core.b2b_demand_today()[
		static_cast<std::size_t>(timber)] == Approx(flow).epsilon(1e-9));
}

TEST_CASE("D-161 B2B allocation: (d) estoque zero nao posta mais que flow_ref") {
	auto build = [](bool on) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		const int timber = world->product("timber");
		REQUIRE(timber >= 0);
		ogs::Building* sawmill = world->building("PORTUS_SAWMILL");
		REQUIRE(sawmill != nullptr);
		// Planta compradora parada: regua operada no piso de 5%.
		sawmill->last_utilization = 0.0;
		world->ws.cities[1].markets[timber].stock = 0.0;
		world->ws.cities[1].markets[timber].price =
			world->ws.base_prices[timber];
		world->ws.cities[0].markets[timber].stock = 100.0;
		world->ws.cities[0].markets[timber].price =
			world->ws.base_prices[timber];
		seed_contract(*world);
		world->core.set_b2b_allocation(on);
		run_national_contract_only(*world);
		return world;
	};
	auto off = build(false);
	auto on = build(true);
	const int timber = off->product("timber");
	const double nominal = portus_timber_flow(*off, timber);
	const double operated = nominal * 0.05;
	// OFF: pedido explosivo = capacidade nominal inteira.
	CHECK(off->core.b2b_posted_today()[static_cast<std::size_t>(timber)]
		== Approx(nominal).epsilon(1e-9));
	// ON: estoque zero posta exatamente o fluxo operado (piso 5%), nao o nominal.
	CHECK(on->core.b2b_posted_today()[static_cast<std::size_t>(timber)]
		== Approx(operated).epsilon(1e-9));
	CHECK(on->core.b2b_demand_today()[static_cast<std::size_t>(timber)]
		== Approx(nominal).epsilon(1e-9));
	CHECK(transit_amount(*on, "PORTUS", timber)
		== Approx(operated).epsilon(1e-6));
	// Conservacao de estoque e dinheiro.
	CHECK(stock_sum(*on, timber) + transit_amount(*on, "PORTUS", timber)
		== Approx(100.0).epsilon(1e-6));
	CHECK(on->core.money_total()
		== Approx(off->core.money_total()).epsilon(1e-6));
}

TEST_CASE("D-161 B2B allocation: (d) preserva fertilizante e combustivel") {
	SUBCASE("fertilizante da lavoura") {
		ogs::test::PocketWorld world;
		seed_cash(world, 1000000.0);
		const int fert = rename_product(world, "meat", "fertilizer");
		world.ws.fertilizer_product = fert;
		world.ws.day0_goods = true;
		ogs::CropPlan crop;
		crop.city = "PORTUS";
		crop.city_index = 1;
		crop.product = world.product("wheat");
		crop.area_ha = 1000.0;
		crop.area_scale = 1.0;
		crop.n_kg_ha = 100.0;
		crop.season_count = 1;
		crop.seasons[0].plant_start_doy = 1;
		crop.seasons[0].plant_end_doy = 365;
		crop.seasons[0].harvest_start_doy = 1;
		crop.seasons[0].harvest_end_doy = 365;
		crop.seasons[0].share = 1.0;
		world.ws.crop_plans.push_back(crop);
		const std::size_t products =
			static_cast<std::size_t>(world.ws.products);
		const std::vector<double> agri =
			ogs::agriculture_fertilizer_demand_posted(world.ws);
		const double need = agri[1 * products + static_cast<std::size_t>(fert)];
		REQUIRE(need > 1e-9);
		world.ws.cities[1].markets[fert].stock = 0.0;
		world.ws.cities[1].markets[fert].price = 10.0;
		world.ws.cities[0].markets[fert].stock = 100.0;
		world.ws.cities[0].markets[fert].price = 10.0;
		seed_contract(world);
		world.core.set_b2b_allocation(true);
		run_national_contract_only(world);
		CHECK(world.core.b2b_demand_today()[static_cast<std::size_t>(fert)]
			== Approx(need).epsilon(1e-9));
		CHECK(world.core.b2b_posted_today()[static_cast<std::size_t>(fert)]
			== Approx(need).epsilon(1e-9));
		CHECK(transit_amount(world, "PORTUS", fert)
			== Approx(need).epsilon(1e-4));
	}
	SUBCASE("combustivel da usina") {
		ogs::test::PocketWorld world;
		seed_cash(world, 1000000.0);
		const int gas = rename_product(world, "jet_fuel", "gas");
		world.ws.power_fuel = true;
		world.ws.power_ready = true;
		world.ws.power_cities.assign(world.ws.cities.size(),
			ogs::PowerCityState());
		world.ws.cities[1].markets[gas].stock = 0.0;
		world.ws.cities[1].markets[gas].price = 10.0;
		world.ws.cities[0].markets[gas].stock = 100.0;
		world.ws.cities[0].markets[gas].price = 10.0;
		world.ws.power_plants.push_back(make_gas_plant(13200.0));
		seed_contract(world);
		world.core.set_b2b_allocation(true);
		world.core.post_power_fuel_demand();
		const std::size_t products =
			static_cast<std::size_t>(world.ws.products);
		const double tons = world.ws.power_fuel_demand[
			1 * products + static_cast<std::size_t>(gas)];
		REQUIRE(tons > 1e-9);
		run_national_contract_only(world);
		CHECK(world.core.b2b_demand_today()[static_cast<std::size_t>(gas)]
			== Approx(tons).epsilon(1e-9));
		CHECK(world.core.b2b_posted_today()[static_cast<std::size_t>(gas)]
			== Approx(tons).epsilon(1e-9));
	}
}

TEST_CASE("D-161 B2B allocation: (a) reserva pelo realizado libera e mantem") {
	struct Run {
		double shipped = 0.0;
		double stock_total = 0.0;
		double money = 0.0;
	};
	auto run = [](bool on, bool high_realized) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		const int timber = world->product("timber");
		REQUIRE(timber >= 0);
		ogs::Building* buyer = world->building("PORTUS_SAWMILL");
		REQUIRE(buyer != nullptr);
		buyer->last_utilization = 1.0;
		// Oferta local ociosa em AGRA (nominal > realizado): a reserva antiga
		// (nominal) travaria o estoque; a realizada libera.
		add_sawmill(*world, "AGRA", "AGRA_SAWMILL", 0.0);
		world->ws.cities[1].markets[timber].stock = 0.0;
		world->ws.cities[1].markets[timber].price =
			world->ws.base_prices[timber];
		world->ws.cities[0].markets[timber].stock = 12.0;
		world->ws.cities[0].markets[timber].price =
			world->ws.base_prices[timber];
		if (high_realized) {
			world->ws.cities[0].markets[timber].demand = 20.0;
		}
		seed_contract(*world);
		world->core.set_b2b_allocation(on);
		const double money_before = world->core.money_total();
		run_national_contract_only(*world);
		Run out;
		out.shipped = transit_amount(*world, "PORTUS", timber);
		out.stock_total = stock_sum(*world, timber);
		out.money = world->core.money_total() - money_before;
		return out;
	};
	const Run off = run(false, false);
	const Run on_low = run(true, false);
	const Run on_high = run(true, true);
	const double flow = 5.0 * 1.0 / 0.55;  // demanda nominal de timber (5 t planks)
	const double nominal_reserve = flow;
	// OFF mantem a reserva nominal: 12 - 9.09 = 2.91.
	CHECK(off.shipped == Approx(12.0 - nominal_reserve).epsilon(1e-6));
	// ON com uso local realizado baixo (piso operado 5%): reserva 0.4545,
	// libera e o comprador leva o fluxo operado integral (9.09).
	CHECK(on_low.shipped > off.shipped * 2.0);
	CHECK(on_low.shipped == Approx(flow).epsilon(1e-6));
	// ON com uso local alto (demanda realizada 20): reserva volta ao teto
	// nominal e o resultado e' o mesmo do OFF.
	CHECK(on_high.shipped == Approx(off.shipped).epsilon(1e-6));
	// Conservacao: estoque mundial + transito constante e dinheiro conservado.
	for (const Run& result : {off, on_low, on_high}) {
		CHECK(result.stock_total + result.shipped
			== Approx(12.0).epsilon(1e-6));
		CHECK(std::fabs(result.money) < 1e-6);
	}
}

TEST_CASE("D-161 B2B allocation: (e) rateio deterministico car x truck") {
	struct Outputs {
		double car = 0.0;
		double truck = 0.0;
		double timber_stock = 0.0;
		double money_delta = 0.0;
		std::uint64_t digest = 0;
	};
	auto run = [](bool on, bool reverse_order) {
		ogs::WorldState ws = make_ration_world(reverse_order);
		ogs::SimCore core{ws};
		core.set_b2b_allocation(on);
		const double money_before = core.money_total();
		core.phase_production();
		Outputs out;
		out.car = ws.cities[0].markets[1].stock;
		out.truck = ws.cities[0].markets[2].stock;
		out.timber_stock = ws.cities[0].markets[0].stock;
		out.money_delta = core.money_total() - money_before;
		out.digest = ogs::test::digest(ws, core);
		return out;
	};
	const double total_need = 10.0 / 0.55 + 10.0;
	const double factor = 14.0 / total_need;
	// OFF: ordem arbitraria por indice (car primeiro) come o timber inteiro.
	const Outputs off = run(false, false);
	CHECK(off.car == Approx(10.0 * (14.0 / (10.0 / 0.55))).epsilon(1e-6));
	CHECK(off.truck == Approx(0.0));
	CHECK(off.timber_stock == Approx(0.0).epsilon(1e-9));
	// ON: pro-rata entre os predios do mesmo nivel (car e truck dividem).
	const Outputs on = run(true, false);
	CHECK(on.car == Approx(10.0 * factor).epsilon(1e-6));
	CHECK(on.truck == Approx(10.0 * factor).epsilon(1e-6));
	CHECK(on.car > 0.0);
	CHECK(on.truck > 0.0);
	CHECK(on.timber_stock == Approx(0.0).epsilon(1e-9));
	// Ordem estavel: inverter o indice dos predios nao muda o rateio ON.
	const Outputs on_reversed = run(true, true);
	CHECK(on_reversed.car == Approx(on.car).epsilon(1e-9));
	CHECK(on_reversed.truck == Approx(on.truck).epsilon(1e-9));
	CHECK(on_reversed.timber_stock == Approx(on.timber_stock).epsilon(1e-9));
	// Determinismo do mesmo caminho.
	const Outputs on_again = run(true, false);
	CHECK(on_again.digest == on.digest);
	// Dinheiro nao muda na fase de producao nos dois caminhos.
	CHECK(std::fabs(on.money_delta) < 1e-6);
	CHECK(std::fabs(off.money_delta) < 1e-6);
}
