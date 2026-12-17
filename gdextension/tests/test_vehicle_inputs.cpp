// R8.7 (rework.vehicle_inputs / rework.vehicle_pop_demand) - testes unitarios
// da semente dia-0 dos insumos de veiculo (iteracao 2: tires, rubber, engine,
// naval_hull, steel_structure, sensors, electrical_material), do sinal 1
// nivel aos insumos diretos, do consumo pequeno de veiculos pelas pops por
// quintil e do bootstrap industrial com compra das pops no d1.
#include "doctest/doctest.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/vehicle_inputs.h"
#include "sim/vehicle_pop_demand.h"
#include "sim/world_state.h"

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void add_recipe(ogs::WorldState& ws, const std::string& id, int output) {
	ogs::Recipe recipe;
	recipe.id = id;
	recipe.output = output;
	recipe.yield = 1.0;
	recipe.input_count = 0;
	recipe.capital_per_capacity = 9000.0;
	recipe.jobs_per_ton = 3.5;
	recipe.wage = 2.0;
	recipe.opex_per_ton = 14.0;
	recipe.education_mix[0] = 0.50;
	recipe.education_mix[1] = 0.25;
	recipe.education_mix[2] = 0.25;
	ws.recipe_lookup[id] = static_cast<int>(ws.recipes.size());
	ws.recipes.push_back(recipe);
}

void add_city(ogs::WorldState& ws, const std::string& id,
		const std::string& nation, double population, bool capital) {
	ogs::City city;
	city.id = id;
	city.name = id;
	city.nation = nation;
	city.simulation_population = population;
	city.population = population;
	city.capital = capital;
	ws.cities.push_back(city);
}

ogs::WorldState make_seed_world() {
	ogs::WorldState ws;
	const std::vector<std::string> goods = {"tires", "rubber", "engine",
		"naval_hull", "steel_structure", "sensors",
		"electrical_material"};
	ws.products = static_cast<int>(goods.size());
	ws.product_names = goods;
	for (std::size_t index = 0; index < goods.size(); ++index) {
		ws.product_lookup[goods[index]] = static_cast<int>(index);
	}
	ws.product_sectors.assign(goods.size(), "transport");
	for (std::size_t index = 0; index < goods.size(); ++index) {
		add_recipe(ws, goods[index], static_cast<int>(index));
	}
	add_city(ws, "CHN-SHA", "CHN", 20000000.0, false);
	add_city(ws, "CHN-BJS", "CHN", 15000000.0, true);
	add_city(ws, "IND-DEL", "IND", 22000000.0, true);
	add_city(ws, "USA-NYC", "USA", 18000000.0, false);
	add_city(ws, "JPN-TOK", "JPN", 14000000.0, true);
	add_city(ws, "DEU-BER", "DEU", 5000000.0, true);
	add_city(ws, "KOR-SEO", "KOR", 10000000.0, true);
	add_city(ws, "THA-BKK", "THA", 10000000.0, true);
	add_city(ws, "THA-CNX", "THA", 2000000.0, false);
	add_city(ws, "IDN-JKT", "IDN", 11000000.0, false);
	add_city(ws, "IDN-SUB", "IDN", 11000000.0, true);
	add_city(ws, "VNM-HAN", "VNM", 8000000.0, true);
	add_city(ws, "MYS-KUL", "MYS", 8000000.0, true);
	ws.buildings_by_city.assign(ws.cities.size(), {});
	ws.city_lookup.clear();
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		ws.city_lookup[ws.cities[index].id] = static_cast<int>(index);
	}
	ws.world_mode = true;
	ws.day0_goods = true;
	ws.day0_realistic = true;
	ws.vehicle_inputs = true;
	return ws;
}

ogs::WorldState make_signal_world() {
	ogs::WorldState ws;
	const std::vector<std::string> goods = {
		"truck", "cargo_ship", "cargo_plane", "chassis", "engine", "tires",
		"batteries", "naval_hull", "fuselage", "electrical_material",
		"sensors", "special_alloy", "aluminum_ingot", "rubber",
		"electronic_components", "carbon_fiber", "tungsten_ingot"};
	ws.products = static_cast<int>(goods.size());
	ws.product_names = goods;
	for (std::size_t index = 0; index < goods.size(); ++index) {
		ws.product_lookup[goods[index]] = static_cast<int>(index);
	}
	ws.product_durable.assign(goods.size(), 0);
	ws.product_sectors.assign(goods.size(), "transport");
	// Receitas com insumos (copia da estrutura de recipes.json).
	const auto add_inputs = [&ws](const std::string& id, int output,
			const std::vector<std::pair<int, double>>& inputs) {
		ogs::Recipe recipe;
		recipe.id = id;
		recipe.output = output;
		recipe.yield = 1.0;
		recipe.input_count = static_cast<int>(inputs.size());
		for (std::size_t i = 0; i < inputs.size(); ++i) {
			recipe.inputs[i] = inputs[i].first;
			recipe.input_qty[i] = inputs[i].second;
		}
		recipe.capital_per_capacity = 1000.0;
		recipe.jobs_per_ton = 1.0;
		ws.recipe_lookup[id] = static_cast<int>(ws.recipes.size());
		ws.recipes.push_back(recipe);
	};
	const auto p = [&ws](const std::string& name) {
		return ws.product_lookup.at(name);
	};
	add_inputs("truck", p("truck"), {{p("chassis"), 1.0},
		{p("engine"), 1.0}, {p("tires"), 1.0}, {p("batteries"), 1.0}});
	add_inputs("cargo_ship", p("cargo_ship"), {{p("naval_hull"), 1.0},
		{p("engine"), 1.0}, {p("electronic_components"), 1.0},
		{p("electrical_material"), 1.0}, {p("sensors"), 1.0}});
	add_inputs("cargo_plane", p("cargo_plane"), {{p("fuselage"), 1.0},
		{p("engine"), 1.0}, {p("electronic_components"), 1.0},
		{p("electrical_material"), 1.0}, {p("sensors"), 1.0}});
	add_inputs("fuselage", p("fuselage"), {{p("aluminum_ingot"), 1.0},
		{p("special_alloy"), 1.0}, {p("carbon_fiber"), 1.0}});
	add_inputs("tires", p("tires"), {{p("rubber"), 1.0}});
	ws.cities.resize(1);
	ws.cities[0].id = "C1";
	ws.cities[0].nation = "AAA";
	ws.cities[0].simulation_population = 100000.0;
	ws.day = 31;
	ws.vehicle_inputs = true;
	ws.fleet_entities = true;
	ws.fleet_freight = true;
	ws.fleet_acquisition = true;
	ws.fleet_replacement_signal = true;
	ws.fleet_product_truck = p("truck");
	ws.fleet_product_ship = p("cargo_ship");
	ws.fleet_product_plane = p("cargo_plane");
	ogs::FleetEntity truck;
	truck.id = "F-A-truck";
	truck.nation = "AAA";
	truck.modal = "truck";
	truck.prev_month_baixas = 30.0;  // 1.0 t/dia
	ogs::FleetEntity ship;
	ship.id = "F-A-ship";
	ship.nation = "AAA";
	ship.modal = "ship";
	ship.prev_month_baixas = 30.0;   // 1.0 t/dia
	ogs::FleetEntity plane;
	plane.id = "F-A-plane";
	plane.nation = "AAA";
	plane.modal = "plane";
	plane.prev_month_baixas = 30.0;  // 1.0 t/dia
	ws.fleet_pools = {truck, ship, plane};
	return ws;
}

ogs::WorldState make_pop_world(const std::string& nation,
		const std::string& group) {
	ogs::WorldState ws;
	const std::vector<std::string> goods = {
		"truck", "cargo_ship", "cargo_plane"};
	ws.products = static_cast<int>(goods.size());
	ws.product_names = goods;
	for (std::size_t index = 0; index < goods.size(); ++index) {
		ws.product_lookup[goods[index]] = static_cast<int>(index);
	}
	ws.product_durable.assign(goods.size(), 1);
	ws.product_sectors.assign(goods.size(), "transport");
	ws.needs_loaded = true;
	ws.income_groups[nation] = group;
	ws.base_prices[0] = 1000.0;
	ws.base_prices[1] = 50000.0;
	ws.base_prices[2] = 50000.0;
	ogs::City city;
	city.id = "C1";
	city.name = "C1";
	city.nation = nation;
	city.simulation_population = 1000000.0;
	city.population = 1000000.0;
	for (int product = 0; product < ws.products; ++product) {
		city.markets[product].stock = 1000.0;
		city.markets[product].price = ws.base_prices[product];
	}
	ws.cities.push_back(city);
	ws.vehicle_pop_demand = true;
	return ws;
}

}  // namespace

TEST_CASE("R8.7 vehicle_inputs: tabela valida (totais, shares, capacity_min)") {
	std::string error = "x";
	CHECK(ogs::vehicle_inputs::validate(&error));
	CHECK(error.empty());
	const auto& plants = ogs::vehicle_inputs::input_plants();
	REQUIRE(plants.size() == 30u);
	std::map<std::string, double> total;
	std::map<std::string, int> count;
	for (const auto& spec : plants) {
		CHECK(std::isfinite(spec.capacity));
		CHECK(spec.capacity >= 0.05);
		total[spec.good] += spec.capacity;
		++count[spec.good];
	}
	CHECK(total["tires"] == Approx(20.0));
	CHECK(total["rubber"] == Approx(20.0));
	CHECK(total["engine"] == Approx(60.0));
	CHECK(total["naval_hull"] == Approx(6.0));
	CHECK(total["steel_structure"] == Approx(6.0));
	CHECK(total["sensors"] == Approx(12.0));
	CHECK(total["electrical_material"] == Approx(6.0));
	CHECK(count["tires"] == 5);
	CHECK(count["rubber"] == 4);
	CHECK(count["engine"] == 5);
	CHECK(count["naval_hull"] == 3);
	CHECK(count["steel_structure"] == 3);
	CHECK(count["sensors"] == 5);
	CHECK(count["electrical_material"] == 5);
	// Paises produtores pedidos na R8.7 (iteracoes 1 e 2).
	std::map<std::string, std::map<std::string, double>> by_good;
	for (const auto& spec : plants) {
		by_good[spec.good][spec.nation] += spec.capacity;
	}
	CHECK(by_good["tires"].count("CHN") == 1);
	CHECK(by_good["tires"].count("IND") == 1);
	CHECK(by_good["tires"].count("USA") == 1);
	CHECK(by_good["tires"].count("JPN") == 1);
	CHECK(by_good["tires"].count("THA") == 1);
	CHECK(by_good["rubber"].count("THA") == 1);
	CHECK(by_good["rubber"].count("IDN") == 1);
	CHECK(by_good["rubber"].count("VNM") == 1);
	CHECK(by_good["rubber"].count("MYS") == 1);
	for (const char* nation : {"CHN", "DEU", "USA", "JPN", "IND"}) {
		CHECK(by_good["engine"].count(nation) == 1);
	}
	for (const char* nation : {"CHN", "KOR", "JPN"}) {
		CHECK(by_good["naval_hull"].count(nation) == 1);
		CHECK(by_good["steel_structure"].count(nation) == 1);
	}
	for (const char* nation : {"USA", "JPN", "DEU", "CHN", "KOR"}) {
		CHECK(by_good["sensors"].count(nation) == 1);
		CHECK(by_good["electrical_material"].count(nation) == 1);
	}
}

TEST_CASE("R8.7 vehicle_inputs: plano deterministico e cidade-anfitria") {
	std::string error;
	REQUIRE(ogs::vehicle_inputs::validate(&error));
	ogs::WorldState ws = make_seed_world();
	const ogs::vehicle_inputs::Plan plan = ogs::vehicle_inputs::plan(ws);
	REQUIRE(plan.rows.size() == 30u);
	CHECK(plan.missing_city == 0);
	CHECK(plan.missing_recipe == 0);
	std::string tires_tha;
	std::string rubber_tha;
	std::string rubber_idn;
	std::string engine_deu;
	std::string engine_chn;
	std::string hull_chn;
	std::string sensors_kor;
	std::string em_usa;
	for (const auto& row : plan.rows) {
		if (row.good == "tires" && row.nation == "THA") {
			tires_tha = row.city;
		}
		if (row.good == "rubber" && row.nation == "THA") {
			rubber_tha = row.city;
		}
		if (row.good == "rubber" && row.nation == "IDN") {
			rubber_idn = row.city;
		}
		if (row.good == "engine" && row.nation == "DEU") {
			engine_deu = row.city;
		}
		if (row.good == "engine" && row.nation == "CHN") {
			engine_chn = row.city;
		}
		if (row.good == "naval_hull" && row.nation == "CHN") {
			hull_chn = row.building_id;
		}
		if (row.good == "sensors" && row.nation == "KOR") {
			sensors_kor = row.city;
		}
		if (row.good == "electrical_material" && row.nation == "USA") {
			em_usa = row.building_id;
		}
	}
	CHECK(tires_tha == "THA-BKK");
	CHECK(rubber_tha == "THA-BKK");
	// Empate de populacao: capital vence (IDN-SUB capital > IDN-JKT).
	CHECK(rubber_idn == "IDN-SUB");
	CHECK(engine_chn == "CHN-SHA");
	CHECK(engine_deu == "DEU-BER");
	CHECK(sensors_kor == "KOR-SEO");
	// Sem planta previa no mundo sintetico, o serial comeca em 1.
	CHECK(hull_chn == "SEED-naval_hull-CHN-SHA");
	CHECK(em_usa == "SEED-electrical_material-USA-NYC");
	const ogs::vehicle_inputs::Plan again = ogs::vehicle_inputs::plan(ws);
	REQUIRE(again.rows.size() == plan.rows.size());
	for (std::size_t i = 0; i < plan.rows.size(); ++i) {
		CHECK(plan.rows[i].building_id == again.rows[i].building_id);
		CHECK(plan.rows[i].city == again.rows[i].city);
		CHECK(plan.rows[i].capacity == Approx(again.rows[i].capacity));
	}
	// Ids distintos entre si (nenhum par colide).
	std::set<std::string> ids;
	for (const auto& row : plan.rows) {
		CHECK(ids.insert(row.building_id).second);
	}
}

TEST_CASE("R8.7 vehicle_inputs: regra da flag e OFF inerte") {
	std::string error;
	CHECK_FALSE(ogs::vehicle_inputs::resolve_flag(false, true, &error));
	CHECK(error.empty());
	CHECK_FALSE(ogs::vehicle_inputs::resolve_flag(true, false, &error));
	CHECK(error.find("day0_goods") != std::string::npos);
	CHECK(ogs::vehicle_inputs::resolve_flag(true, true, &error));
	CHECK(error.empty());

	ogs::WorldState ws = make_seed_world();
	ws.vehicle_inputs = false;
	ogs::SimCore core(ws);
	REQUIRE(core.seed_vehicle_inputs_day0() == 0);
	CHECK(ws.buildings.empty());
	CHECK_FALSE(ws.vehicle_inputs_seeded);
	CHECK(ws.vehicle_inputs_plants == 0);
	ws.vehicle_inputs = true;
	ws.day0_goods = false;
	CHECK(core.seed_vehicle_inputs_day0() == 0);
	CHECK(ws.buildings.empty());
}

TEST_CASE("R8.7 vehicle_inputs: ON cria 30 plantas private e idempotente") {
	ogs::WorldState ws = make_seed_world();
	ogs::SimCore core(ws);
	const int created = core.seed_vehicle_inputs_day0();
	CHECK(created == 30);
	CHECK(ws.vehicle_inputs_plants == 30);
	REQUIRE(ws.buildings.size() == 30u);
	CHECK(ws.vehicle_inputs_seeded);
	std::map<std::string, double> total;
	std::map<std::string, int> per_nation;
	for (const ogs::Building& building : ws.buildings) {
		CHECK(building.owner == "private");
		CHECK(building.strategic);
		CHECK(building.recipe >= 0);
		CHECK(building.production_efficiency == Approx(1.0));
		CHECK(building.equipment_active);
		CHECK(building.id.rfind("SEED-", 0) == 0);
		total[building.resource] += building.capacity;
		++per_nation[building.city.substr(0, 3)];
	}
	CHECK(total["tires"] == Approx(20.0));
	CHECK(total["rubber"] == Approx(20.0));
	CHECK(total["engine"] == Approx(60.0));
	CHECK(total["naval_hull"] == Approx(6.0));
	CHECK(total["steel_structure"] == Approx(6.0));
	CHECK(total["sensors"] == Approx(12.0));
	CHECK(total["electrical_material"] == Approx(6.0));
	CHECK(per_nation["CHN"] > 0);
	CHECK(per_nation["USA"] > 0);
	CHECK(per_nation["JPN"] > 0);
	CHECK(per_nation["DEU"] > 0);
	CHECK(per_nation["KOR"] > 0);
	CHECK(per_nation["IND"] > 0);
	CHECK(core.seed_vehicle_inputs_day0() == 0);
	CHECK(ws.buildings.size() == 30u);
	core.promote_private_buildings_to_groups();
	for (const ogs::Building& building : ws.buildings) {
		CHECK(building.owner.rfind("national:G-", 0) == 0);
	}

	// Com a planta companion da R8.6 ja presente (serial 1), a iteracao 2
	// cria a sua propria planta (serial 2) e nao e' pulada por colisao de id.
	ogs::WorldState ws_existing = make_seed_world();
	ogs::Building companion;
	companion.id = "SEED-naval_hull-CHN-SHA";
	companion.city = "CHN-SHA";
	companion.resource = "naval_hull";
	companion.output_product = ws_existing.product_lookup.at("naval_hull");
	companion.capacity = 4.0;
	ws_existing.buildings.push_back(companion);
	ws_existing.buildings_by_city[ws_existing.city_lookup.at("CHN-SHA")]
		.push_back(0);
	ogs::SimCore core_existing(ws_existing);
	const int created_existing = core_existing.seed_vehicle_inputs_day0();
	CHECK(created_existing == 30);
	bool found_second = false;
	bool found_companion = false;
	for (const ogs::Building& building : ws_existing.buildings) {
		if (building.id == "SEED-naval_hull-2-CHN-SHA"
				&& building.city == "CHN-SHA") {
			found_second = true;
		}
		if (building.id == "SEED-naval_hull-CHN-SHA") {
			found_companion = true;
		}
	}
	CHECK(found_second);
	CHECK(found_companion);
}

TEST_CASE("R8.7 vehicle_inputs: sinal 1 nivel so nos insumos listados") {
	ogs::WorldState ws = make_signal_world();
	std::vector<double> anchor;
	ogs::vehicle_inputs::fleet_input_city_anchor(ws, 0, anchor);
	REQUIRE(anchor.size() == static_cast<std::size_t>(ws.products));
	const auto at = [&ws, &anchor](const std::string& name) {
		const auto found = ws.product_lookup.find(name);
		REQUIRE(found != ws.product_lookup.end());
		return anchor[static_cast<std::size_t>(found->second)];
	};
	// 1 t/dia de cada veiculo -> 1 t/dia dos insumos diretos listados.
	CHECK(at("chassis") == Approx(1.0));
	CHECK(at("engine") == Approx(3.0));  // truck + ship + plane
	CHECK(at("tires") == Approx(1.0));
	CHECK(at("batteries") == Approx(1.0));
	CHECK(at("naval_hull") == Approx(1.0));
	CHECK(at("fuselage") == Approx(1.0));
	CHECK(at("electrical_material") == Approx(2.0));  // ship + plane
	CHECK(at("sensors") == Approx(2.0));              // ship + plane
	// special_alloy/aluminum_ingot entram pelo elo fuselagem (lista fechada).
	CHECK(at("special_alloy") == Approx(1.0));
	CHECK(at("aluminum_ingot") == Approx(1.0));
	// Fora da lista: nada, nem segundo nivel (rubber <- tires).
	CHECK(at("rubber") == Approx(0.0));
	CHECK(at("electronic_components") == Approx(0.0));
	CHECK(at("carbon_fiber") == Approx(0.0));
	CHECK(at("tungsten_ingot") == Approx(0.0));

	// Grade da cidade bate com a ancora da cidade.
	std::vector<double> grid;
	ogs::vehicle_inputs::fleet_input_anchor_grid(ws, grid);
	REQUIRE(grid.size() == anchor.size());
	for (std::size_t i = 0; i < anchor.size(); ++i) {
		CHECK(grid[i] == Approx(anchor[i]));
	}
	// Flag OFF: tudo zero (inerte).
	ws.vehicle_inputs = false;
	std::vector<double> off;
	ogs::vehicle_inputs::fleet_input_city_anchor(ws, 0, off);
	for (const double value : off) {
		CHECK(value == Approx(0.0));
	}
}

TEST_CASE("R8.7 vehicle_pop_demand: parametros por quintil e HIC") {
	CHECK(ogs::vehicle_pop_demand::quintile_weight(0)
		< ogs::vehicle_pop_demand::quintile_weight(4));
	for (int modal = 0; modal < 3; ++modal) {
		CHECK(ogs::vehicle_pop_demand::daily_want_tons(modal, 0, 0.0,
			true) == Approx(0.0));
	}
	// ship/plane so s=4 e HIC.
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(1, 4, true)
		> 0.0);
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(2, 4, true)
		> 0.0);
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(1, 4, false)
		== Approx(0.0));
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(2, 4, false)
		== Approx(0.0));
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(1, 3, true)
		== Approx(0.0));
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(2, 3, true)
		== Approx(0.0));
	CHECK(ogs::vehicle_pop_demand::annual_units_per_capita(0, 4, false)
		> 0.0);
}

TEST_CASE("R8.7 vehicle_pop_demand: consumo por quintil, HIC e conservacao") {
	ogs::WorldState ws = make_pop_world("AAA", "HIC");
	ogs::SimCore core(ws);
	core.set_vehicle_pop_demand(true);
	ogs::City& city = ws.cities[0];
	const double money_before = core.money_total();
	ogs::CityAccumScratch scratch;
	scratch.n_products = static_cast<std::size_t>(ws.products);
	scratch.consumed_total.assign(ws.products, 0.0);
	scratch.consumed_today.assign(ws.products, 0.0);
	scratch.vehicle_pop_units.assign(3, 0.0);
	const double people[5] = {1e6, 1e6, 1e6, 1e6, 1e6};
	const double budget[5] = {1e6, 1e6, 1e6, 1e6, 1e6};
	double spend[5] = {};
	const double total = core.consume_pop_vehicles(city, 0, scratch,
		people, budget, spend);
	CHECK(total > 0.0);
	// Quintis de cima compram mais truck (pesos crescentes).
	CHECK(spend[0] > 0.0);
	CHECK(spend[1] > spend[0]);
	CHECK(spend[2] > spend[1]);
	CHECK(spend[3] > spend[2]);
	CHECK(spend[4] > spend[3]);
	// ship/plane so no topo HIC.
	CHECK(scratch.vehicle_pop_units[0] > 0.0);
	CHECK(scratch.vehicle_pop_units[1] > 0.0);
	CHECK(scratch.vehicle_pop_units[2] > 0.0);
	// Conservacao: debito dos quintis == credito das firmas == total.
	double spend_sum = 0.0;
	for (const double value : spend) {
		spend_sum += value;
	}
	double revenue_sum = 0.0;
	for (int product = 0; product < ws.products; ++product) {
		revenue_sum += ogs::port_to_double(
			city.revenue_by_product[product]);
	}
	CHECK(spend_sum == Approx(revenue_sum).epsilon(1e-9));
	CHECK(core.money_total() == Approx(money_before + spend_sum)
		.epsilon(1e-9));
	// Determinismo: repeticao identica.
	ogs::WorldState ws_b = make_pop_world("AAA", "HIC");
	ogs::SimCore core_b(ws_b);
	core_b.set_vehicle_pop_demand(true);
	ogs::CityAccumScratch scratch_b;
	scratch_b.n_products = static_cast<std::size_t>(ws_b.products);
	scratch_b.consumed_total.assign(ws_b.products, 0.0);
	scratch_b.consumed_today.assign(ws_b.products, 0.0);
	scratch_b.vehicle_pop_units.assign(3, 0.0);
	double spend_b[5] = {};
	const double total_b = core_b.consume_pop_vehicles(ws_b.cities[0], 0,
		scratch_b, people, budget, spend_b);
	CHECK(total_b == Approx(total));
	for (int s = 0; s < 5; ++s) {
		CHECK(spend_b[s] == Approx(spend[s]));
	}
	for (int m = 0; m < 3; ++m) {
		CHECK(scratch_b.vehicle_pop_units[m]
			== Approx(scratch.vehicle_pop_units[m]));
	}

	// Pais de baixa renda (LIC): truck compra, ship/plane zero.
	ogs::WorldState ws_lic = make_pop_world("BBB", "LIC");
	ogs::SimCore core_lic(ws_lic);
	core_lic.set_vehicle_pop_demand(true);
	ogs::CityAccumScratch scratch_lic;
	scratch_lic.n_products = static_cast<std::size_t>(ws_lic.products);
	scratch_lic.consumed_total.assign(ws_lic.products, 0.0);
	scratch_lic.consumed_today.assign(ws_lic.products, 0.0);
	scratch_lic.vehicle_pop_units.assign(3, 0.0);
	double spend_lic[5] = {};
	core_lic.consume_pop_vehicles(ws_lic.cities[0], 0, scratch_lic,
		people, budget, spend_lic);
	CHECK(scratch_lic.vehicle_pop_units[0] > 0.0);
	CHECK(scratch_lic.vehicle_pop_units[1] == Approx(0.0));
	CHECK(scratch_lic.vehicle_pop_units[2] == Approx(0.0));

	// Flag OFF: inerte (nada comprado).
	ogs::WorldState ws_off = make_pop_world("AAA", "HIC");
	ws_off.vehicle_pop_demand = false;
	ogs::SimCore core_off(ws_off);
	ogs::CityAccumScratch scratch_off;
	scratch_off.n_products = static_cast<std::size_t>(ws_off.products);
	scratch_off.consumed_total.assign(ws_off.products, 0.0);
	scratch_off.consumed_today.assign(ws_off.products, 0.0);
	scratch_off.vehicle_pop_units.assign(3, 0.0);
	double spend_off[5] = {};
	const double total_off = core_off.consume_pop_vehicles(
		ws_off.cities[0], 0, scratch_off, people, budget, spend_off);
	CHECK(total_off == Approx(0.0));
	CHECK(ws_off.cities[0].markets[0].stock == Approx(1000.0));
}

namespace {

// Mundo minimo para o bootstrap industrial: 1 cidade, 1 planta de truck com
// receita de 4 insumos em estoque, estoque de truck abaixo do piso de
// bootstrap, pop com orcamento para comprar o varejo no d1.
ogs::WorldState make_bootstrap_world(bool pop_on) {
	ogs::WorldState ws;
	const std::vector<std::string> goods = {
		"truck", "chassis", "engine", "tires", "batteries"};
	ws.products = static_cast<int>(goods.size());
	ws.product_names = goods;
	for (std::size_t index = 0; index < goods.size(); ++index) {
		ws.product_lookup[goods[index]] = static_cast<int>(index);
	}
	ws.product_durable.assign(goods.size(), 0);
	ws.product_durable[0] = 1;
	ws.product_sectors.assign(goods.size(), "transport");
	add_recipe(ws, "truck", 0);
	ogs::Recipe& truck_recipe = ws.recipes.back();
	truck_recipe.input_count = 4;
	for (int slot = 0; slot < 4; ++slot) {
		truck_recipe.inputs[slot] = slot + 1;
		truck_recipe.input_qty[slot] = 1.0;
	}
	ogs::City city;
	city.id = "C1";
	city.name = "C1";
	city.nation = "AAA";
	city.simulation_population = 1000000.0;
	city.population = 1000000.0;
	city.power_industry_factor = 1.0;
	for (int product = 0; product < ws.products; ++product) {
		city.markets[product].stock = product == 0 ? 0.01 : 1000.0;
		city.markets[product].price = product == 0 ? 1000.0 : 10.0;
	}
	ws.cities.push_back(city);
	ws.buildings_by_city.assign(1, {});
	ws.city_lookup["C1"] = 0;
	ws.needs_loaded = true;
	ws.income_groups["AAA"] = "HIC";
	ws.base_prices[0] = 1000.0;
	for (int product = 1; product < ws.products; ++product) {
		ws.base_prices[product] = 10.0;
	}
	ogs::Building plant;
	plant.id = "SEED-truck-C1";
	plant.city = "C1";
	plant.kind = 0;
	plant.resource = "truck";
	plant.owner = "private";
	plant.output_product = 0;
	plant.recipe = 0;
	plant.capacity = 10.0;
	plant.output_scale = 1.0;
	plant.jobs = 10.0;
	plant.workers = 10.0;
	plant.wage = 1.0;
	plant.opex = ogs::port_to_money(10.0);
	plant.production_efficiency = 1.0;
	plant.equipment_active = true;
	plant.strategic = true;
	ws.buildings.push_back(plant);
	ws.buildings_by_city[0].push_back(0);
	ws.vehicle_pop_demand = pop_on;
	return ws;
}

}  // namespace

TEST_CASE("R8.7 vehicle_pop_demand: compra da pop no d1 nao desliga o bootstrap") {
	// Dia 1: a pop compra uma fracao minima de truck (0,00003 t), o que
	// torna sold_prev > 0. No d2 o ramo de bootstrap industrial
	// (production_day.cpp:748) deve continuar ativo: so o varejo das pops
	// comprou, nenhuma venda industrial/ancora houve.
	ogs::WorldState ws = make_bootstrap_world(true);
	ogs::SimCore core(ws);
	ogs::City& city = ws.cities[0];
	ogs::CityAccumScratch scratch;
	scratch.n_products = static_cast<std::size_t>(ws.products);
	scratch.consumed_total.assign(ws.products, 0.0);
	scratch.consumed_today.assign(ws.products, 0.0);
	scratch.vehicle_pop_units.assign(3, 0.0);
	const double people[5] = {200000.0, 200000.0, 200000.0, 200000.0,
		200000.0};
	const double budget[5] = {1e9, 1e9, 1e9, 1e9, 1e9};
	double spend[5] = {};
	const double bought = core.consume_pop_vehicles(city, 0, scratch,
		people, budget, spend);
	REQUIRE(bought > 0.0);
	REQUIRE(city.markets[0].sold > 0.0);
	CHECK(city.markets[0].sold_pop > 0.0);
	CHECK(city.markets[0].sold_pop == city.markets[0].sold);

	// Reset do dia (phase_reset): sold_prev e sold_pop_prev recebem o d1.
	core.phase_reset();
	CHECK(city.markets[0].sold_prev > 0.0);
	CHECK(city.markets[0].sold_pop_prev > 0.0);
	REQUIRE(ws.buildings.size() == 1u);
	ws.buildings[0].workers = ws.buildings[0].jobs;
	core.phase_production();
	// Bootstrap ativo -> primeira oferta = capacidade (10 t), nao sold_prev.
	CHECK(ws.produced_today[0] == Approx(10.0).epsilon(1e-6));

	// OFF preserva a condicao legada expressao por expressao: um sold_prev
	// pequeno sem a flag nao entra no ramo de bootstrap.
	ogs::WorldState ws_off = make_bootstrap_world(false);
	ogs::SimCore core_off(ws_off);
	ogs::City& city_off = ws_off.cities[0];
	city_off.markets[0].sold_prev = 1e-5;
	city_off.markets[0].sold_pop_prev = 1e-5;
	ws_off.buildings[0].workers = ws_off.buildings[0].jobs;
	core_off.phase_production();
	CHECK(ws_off.produced_today[0] < 1.0);
}
