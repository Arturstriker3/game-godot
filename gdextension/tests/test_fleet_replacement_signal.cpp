// R8.5 etapa 1 - sinal de demanda de reposicao da frota a industria atras de
// `rework.fleet_replacement_signal` (docs/economy/fleet_r8.md secao R8.5).
//
// Casos C++:
//   * sinal = baixas recentes / 30 por nacao x modal/veiculo (t/dia), 1o mes
//     com a estimativa da reserva; rateio determinista por populacao entre as
//     cidades da nacao;
//   * ancora entra no final_anchor do potential_demand da cidade certa,
//     propaga pela BOM e NAO toca a semente dia 0 (potential_demand_world);
//   * piso da IA (snapshot/apply_potential_floor) sobe com ON e o real_gap
//     recebe o sinal dos 3 bens; cache invalida por flag/assinatura;
//   * OFF inerte (potential identico ao baseline sem sinal);
//   * config recusada sem fleet_acquisition (regra unica + guarda no nucleo).
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/ai/ai_view.h"
#include "sim/potential_demand.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

ogs::FleetEntity* pool_for(ogs::WorldState& ws, const std::string& modal) {
	for (ogs::FleetEntity& entity : ws.fleet_pools) {
		if (entity.modal == modal) {
			return &entity;
		}
	}
	return nullptr;
}

ogs::FleetEntity* pool_for_nation(ogs::WorldState& ws,
		const std::string& nation, const std::string& modal) {
	for (ogs::FleetEntity& entity : ws.fleet_pools) {
		if (entity.nation == nation && entity.modal == modal) {
			return &entity;
		}
	}
	return nullptr;
}

ogs::Group* group_by_id(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

// R8.5 iteracao 3: cidade estrangeira na mesma massa de terra (L1) com
// estoque/preco de caminhao declarados (fixture de teste, nao dado de jogo).
void add_foreign_city(ogs::test::BlockWorld& world,
		const std::string& nation, const std::string& id,
		double x, double y, double truck_stock, double truck_price) {
	// Copia uma cidade ja' inicializada pela fixture (vetores de Pop etc.
	// dimensionados) e sobrepoe so' identidade/mercado: a fixture continua
	// serializavel em save/round-trip.
	ogs::City city = world.ws.cities.front();
	city.id = id;
	city.name = id;
	city.nation = nation;
	city.home_nation = nation;
	city.landmass = "L1";
	city.center = {x, y};
	city.population = 10000.0;
	city.simulation_population = 10000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		ogs::Market& market = city.markets[product];
		market.stock = 0.0;
		market.demand = 0.0;
		market.supply = 0.0;
		market.desired = 0.0;
		market.sold = 0.0;
		market.sold_prev = 0.0;
		market.effective = 0.0;
		market.shortage = 0.0;
		market.surplus = 0.0;
		market.price =
			world.ws.base_prices[static_cast<std::size_t>(product)];
	}
	world.ws.cities.push_back(city);
	world.core.rebuild_indexes(true);
	ogs::City& added = world.ws.cities.back();
	const int truck = world.product("truck");
	added.markets[truck].stock = truck_stock;
	added.markets[truck].price = truck_price;
}

void add_foreign_fleet(ogs::test::BlockWorld& world,
		const std::string& nation) {
	if (world.ws.fleets.find(nation) == world.ws.fleets.end()) {
		ogs::Fleet fleet;
		fleet.trucks = 40.0;
		fleet.ships = 5.0;
		fleet.planes = 1.0;
		fleet.target_trucks = fleet.trucks;
		fleet.target_ships = fleet.ships;
		fleet.target_planes = fleet.planes;
		fleet.diesel = 100000.0;
		fleet.jet_fuel = 10000.0;
		fleet.spare_parts = 10000.0;
		fleet.diesel_target = 1000.0;
		fleet.jet_target = 100.0;
		world.ws.fleets[nation] = fleet;
		world.ws.fleet_order.push_back(nation);
	}
	const std::string group_id = "G-" + nation + "-transport";
	if (world.ws.group_lookup.find(group_id)
			== world.ws.group_lookup.end()) {
		ogs::Group group;
		group.id = group_id;
		group.name = group_id;
		group.origin_nation = nation;
		group.sector = "transport";
		group.cash = ogs::port_to_money(0.0);
		world.ws.groups.push_back(group);
		world.core.rebuild_indexes(true);
	}
}

// Habilita o canal mundial B2B + as 4 flags de frota da R8.5 e zera o
// estoque domestico de caminhao da nacao AAA.
void setup_international_purchase(ogs::test::BlockWorld& world,
		bool replacement_signal = true) {
	const int truck = world.product("truck");
	for (ogs::City& city : world.ws.cities) {
		if (city.nation == "AAA") {
			city.markets[truck].stock = 0.0;
		}
	}
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.b2b_v1 = true;
	world.ws.external_rework.freight_owner = true;
	world.core.set_external_rework(world.ws.external_rework);
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.ws.fleet_acquisition = true;
	world.ws.fleet_replacement_signal = replacement_signal;
	world.core.rebuild_indexes(true);
	if (ogs::Group* group = group_by_id(world.ws, "G-TRANSPORT")) {
		group->cash = ogs::port_to_money(100000.0);
	}
	world.core.init_fleet_entities();
}

void setup_fleet_flags(ogs::test::BlockWorld& world, bool signal) {
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.ws.fleet_acquisition = true;
	world.ws.fleet_replacement_signal = signal;
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
}

ogs::WorldState make_signal_world() {
	ogs::WorldState ws;
	ws.products = 4;
	ws.product_names = {"truck", "cargo_ship", "cargo_plane", "steel"};
	ws.product_durable.assign(4, 0);
	// truck <- 2 steel (propagacao para tras da ancora).
	ogs::Recipe recipe;
	recipe.id = "truck";
	recipe.output = 0;
	recipe.yield = 1.0;
	recipe.input_count = 1;
	recipe.inputs[0] = 3;
	recipe.input_qty[0] = 2.0;
	recipe.capital_per_capacity = 1000.0;
	recipe.jobs_per_ton = 1.0;
	ws.recipes.push_back(recipe);
	// steel tem receita propria (sem receita o insumo nao recebe potencial).
	ogs::Recipe steel;
	steel.id = "steel";
	steel.output = 3;
	steel.yield = 1.0;
	steel.input_count = 0;
	steel.capital_per_capacity = 1000.0;
	steel.jobs_per_ton = 1.0;
	ws.recipes.push_back(steel);
	ws.needs_loaded = true;
	ws.durable_decay = 0.0;
	ws.fleet_product_truck = 0;
	ws.fleet_product_ship = 1;
	ws.fleet_product_plane = 2;
	ws.cities.resize(2);
	ws.cities[0].id = "C1";
	ws.cities[0].nation = "AAA";
	ws.cities[0].simulation_population = 300000.0;
	ws.cities[1].id = "C2";
	ws.cities[1].nation = "AAA";
	ws.cities[1].simulation_population = 100000.0;
	ws.day = 31;
	ws.fleet_entities = true;
	ws.fleet_freight = true;
	ws.fleet_acquisition = true;
	ws.fleet_replacement_signal = true;
	ogs::FleetEntity truck;
	truck.id = "F-A-truck";
	truck.nation = "AAA";
	truck.modal = "truck";
	truck.prev_month_baixas = 30.0;   // 30/30 = 1.0 t/dia
	ogs::FleetEntity ship;
	ship.id = "F-A-ship";
	ship.nation = "AAA";
	ship.modal = "ship";
	ship.prev_month_baixas = 15.0;    // 0.5 t/dia
	ogs::FleetEntity plane;
	plane.id = "F-A-plane";
	plane.nation = "AAA";
	plane.modal = "plane";
	plane.prev_month_baixas = 3.0;    // 0.1 t/dia
	ws.fleet_pools = {truck, ship, plane};
	return ws;
}

struct VehicleProduction {
	double truck_agra = 0.0;
	double truck_portus = 0.0;
	double ship = 0.0;
	double plane = 0.0;
	double spare = 0.0;
};

// R8.5 iteracao 2: mundo minimo de producao sobre a fixture de frota.
// Plantas primarias (recipe/input -1) para o alvo de producao ser observavel
// sem cadeia de insumos; truck tem DUAS plantas na mesma nacao (60+40) para
// provar o rateio da ancora por capacidade instalada entre plantas do bem.
VehicleProduction run_vehicle_production(bool flag, double baixas_scale) {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_flags(world, flag);
	world.ws.day = 31;
	world.ws.day0_goods = true;
	world.ws.fleet_pools.clear();
	ogs::FleetEntity truck;
	truck.id = "F-AAA-truck";
	truck.nation = "AAA";
	truck.modal = "truck";
	truck.prev_month_baixas = 30.0 * baixas_scale;
	ogs::FleetEntity ship;
	ship.id = "F-AAA-ship";
	ship.nation = "AAA";
	ship.modal = "ship";
	ship.prev_month_baixas = 15.0 * baixas_scale;
	ogs::FleetEntity plane;
	plane.id = "F-AAA-plane";
	plane.nation = "AAA";
	plane.modal = "plane";
	plane.prev_month_baixas = 3.0 * baixas_scale;
	world.ws.fleet_pools = {truck, ship, plane};

	const char* vehicles[3] = {"truck", "cargo_ship", "cargo_plane"};
	for (ogs::City& city : world.ws.cities) {
		for (const char* name : vehicles) {
			const int product = world.product(name);
			REQUIRE(product >= 0);
			city.suitability[product] = 1.0;
			city.markets[product].stock = 0.0;
			city.markets[product].sold_prev = 0.0;
			city.markets[product].supply = 0.0;
			city.markets[product].demand = 0.0;
			city.markets[product].desired = 0.0;
			city.markets[product].effective = 0.0;
		}
		const int spare = world.product("spare_parts");
		REQUIRE(spare >= 0);
		city.suitability[spare] = 1.0;
		city.markets[spare].stock = 0.0;
		city.markets[spare].sold_prev = 2.0;
		city.markets[spare].supply = 0.0;
		city.markets[spare].demand = 0.0;
		city.markets[spare].desired = 0.0;
		city.markets[spare].effective = 0.0;
	}
	auto add_plant = [&world](const std::string& id,
			const std::string& city_id, const std::string& product_name,
			double capacity) {
		ogs::Building building;
		building.id = id;
		building.city = city_id;
		building.output_product = world.product(product_name);
		building.recipe = -1;
		building.input_product = -1;
		building.capacity = capacity;
		building.output_scale = 1.0;
		building.jobs = capacity;
		building.workers = capacity;
		building.production_efficiency = 1.0;
		world.ws.buildings.push_back(building);
	};
	add_plant("AGRA_TRUCK", "AGRA", "truck", 60.0);
	add_plant("PORTUS_TRUCK", "PORTUS", "truck", 40.0);
	add_plant("AGRA_SHIP", "AGRA", "cargo_ship", 50.0);
	add_plant("AGRA_PLANE", "AGRA", "cargo_plane", 50.0);
	add_plant("AGRA_SPARE", "AGRA", "spare_parts", 100.0);
	world.core.rebuild_indexes(true);
	for (int product = 0; product < world.ws.products; ++product) {
		world.ws.produced[product] = 0.0;
		world.ws.produced_today[product] = 0.0;
	}
	world.core.phase_production();
	const int truck_product = world.product("truck");
	VehicleProduction out;
	out.truck_agra = world.city("AGRA").markets[
		static_cast<std::size_t>(truck_product)].supply;
	out.truck_portus = world.city("PORTUS").markets[
		static_cast<std::size_t>(truck_product)].supply;
	out.ship = world.ws.produced_today[world.product("cargo_ship")];
	out.plane = world.ws.produced_today[world.product("cargo_plane")];
	out.spare = world.ws.produced_today[world.product("spare_parts")];
	return out;
}

}  // namespace

TEST_CASE("R8.5 iteracao 2: ancora de reposicao eleva a producao dos 3 veiculos (ON)") {
	const VehicleProduction off = run_vehicle_production(false, 1.0);
	const VehicleProduction on = run_vehicle_production(true, 1.0);
	// OFF: sem venda e sem sinal, os 3 bens de veiculo ficam em zero.
	CHECK(off.truck_agra == Approx(0.0).epsilon(1e-12));
	CHECK(off.truck_portus == Approx(0.0).epsilon(1e-12));
	CHECK(off.ship == Approx(0.0).epsilon(1e-12));
	CHECK(off.plane == Approx(0.0).epsilon(1e-12));
	// ON: producao sobe com ancora > 0, rateada entre as plantas do bem por
	// capacidade: truck 1 t/dia na nacao -> AGRA 60/100 = 0.6, PORTUS 40/100 =
	// 0.4; ship 0.5; plane 0.1 (mesma ancora do potential_demand).
	CHECK(on.truck_agra > 0.0);
	CHECK(on.truck_agra == Approx(0.6));
	CHECK(on.truck_portus == Approx(0.4));
	CHECK(on.truck_agra + on.truck_portus == Approx(1.0));
	CHECK(on.ship == Approx(0.5));
	CHECK(on.plane == Approx(0.1));
	// Nenhum outro bem muda: spare_parts (nao-veiculo) identico ON e OFF.
	CHECK(off.spare == Approx(5.0));
	CHECK(on.spare == off.spare);
}

TEST_CASE("R8.5 iteracao 2: OFF inerte e ancora zero com ON nao muda nada") {
	const VehicleProduction off_with_pools =
		run_vehicle_production(false, 1.0);
	const VehicleProduction off_zero_pools =
		run_vehicle_production(false, 0.0);
	CHECK(off_with_pools.truck_agra == off_zero_pools.truck_agra);
	CHECK(off_with_pools.truck_portus == off_zero_pools.truck_portus);
	CHECK(off_with_pools.ship == off_zero_pools.ship);
	CHECK(off_with_pools.plane == off_zero_pools.plane);
	CHECK(off_with_pools.spare == off_zero_pools.spare);
	// Flag ON com ancora zero (baixas = 0): caminho identico ao OFF.
	const VehicleProduction on_zero = run_vehicle_production(true, 0.0);
	CHECK(on_zero.truck_agra == off_zero_pools.truck_agra);
	CHECK(on_zero.truck_portus == off_zero_pools.truck_portus);
	CHECK(on_zero.ship == off_zero_pools.ship);
	CHECK(on_zero.plane == off_zero_pools.plane);
	CHECK(on_zero.spare == off_zero_pools.spare);
}

TEST_CASE("R8.5: sinal = baixas/30 por nacao/modal e rateio por populacao") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_flags(world, true);
	world.ws.day = 31;
	ogs::FleetEntity* truck = pool_for(world.ws, "truck");
	ogs::FleetEntity* ship = pool_for(world.ws, "ship");
	ogs::FleetEntity* plane = pool_for(world.ws, "plane");
	REQUIRE(truck != nullptr);
	REQUIRE(ship != nullptr);
	REQUIRE(plane != nullptr);
	truck->prev_month_baixas = 30.0;
	ship->prev_month_baixas = 15.0;
	plane->prev_month_baixas = 3.0;
	const int truck_product = world.product("truck");
	const int ship_product = world.product("cargo_ship");
	const int plane_product = world.product("cargo_plane");
	REQUIRE(truck_product >= 0);
	REQUIRE(ship_product >= 0);
	REQUIRE(plane_product >= 0);

	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		truck_product) == Approx(1.0));
	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		ship_product) == Approx(0.5));
	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		plane_product) == Approx(0.1));

	// AGRA 100k / (100k + 50k) = 2/3; PORTUS 1/3.
	const int agra = static_cast<int>(world.city_index("AGRA"));
	const int portus = static_cast<int>(world.city_index("PORTUS"));
	std::vector<double> agra_anchor;
	std::vector<double> portus_anchor;
	ogs::fleet_replacement_city_anchor(world.ws, agra, agra_anchor);
	ogs::fleet_replacement_city_anchor(world.ws, portus, portus_anchor);
	REQUIRE(static_cast<int>(agra_anchor.size()) == world.ws.products);
	REQUIRE(static_cast<int>(portus_anchor.size()) == world.ws.products);
	CHECK(agra_anchor[static_cast<std::size_t>(truck_product)]
		== Approx(2.0 / 3.0));
	CHECK(portus_anchor[static_cast<std::size_t>(truck_product)]
		== Approx(1.0 / 3.0));
	CHECK(agra_anchor[static_cast<std::size_t>(ship_product)]
		== Approx(1.0 / 3.0));
	CHECK(portus_anchor[static_cast<std::size_t>(plane_product)]
		== Approx(1.0 / 30.0));
	// Soma das cidades == sinal da nacao (determinismo do rateio).
	CHECK(agra_anchor[static_cast<std::size_t>(truck_product)]
		+ portus_anchor[static_cast<std::size_t>(truck_product)]
		== Approx(1.0));
	CHECK(agra_anchor[static_cast<std::size_t>(ship_product)]
		+ portus_anchor[static_cast<std::size_t>(ship_product)]
		== Approx(0.5));
	CHECK(agra_anchor[static_cast<std::size_t>(plane_product)]
		+ portus_anchor[static_cast<std::size_t>(plane_product)]
		== Approx(0.1));

	// 1o mes (dia <= 30): max(month_baixas, veiculos * atrito) / 30.
	world.ws.day = 15;
	truck->month_baixas = 3.0;
	truck->prev_month_baixas = 999.0;  // ignorado no 1o mes
	ship->month_baixas = 0.0;
	plane->month_baixas = 0.0;
	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		truck_product) == Approx(3.0 / 30.0));
	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		ship_product) == Approx(2.0 * ogs::kFleetAttritionMonth / 30.0));
	CHECK(ogs::fleet_replacement_nation_product(world.ws, "AAA",
		plane_product) == Approx(1.0 * ogs::kFleetAttritionMonth / 30.0));
}

TEST_CASE("R8.5: ancora aparece no potential da cidade certa e semente intacta") {
	ogs::WorldState ws = make_signal_world();
	ogs::AiBrainParams params;
	params.potential_discount = 0.5;
	params.potential_cap = 1.0;
	ogs::PotentialDemandIndex index;
	ogs::build_potential_demand_index(ws, index);
	std::vector<double> c1;
	std::vector<double> c2;
	ogs::potential_demand_for_city(ws, index, 0, params, c1);
	ogs::potential_demand_for_city(ws, index, 1, params, c2);
	REQUIRE(c1.size() == 4);
	REQUIRE(c2.size() == 4);
	// C1 tem 3/4 da populacao: truck 0.75, ship 0.375, plane 0.075.
	CHECK(c1[0] == Approx(0.75));
	CHECK(c1[1] == Approx(0.375));
	CHECK(c1[2] == Approx(0.075));
	// C2 tem 1/4: truck 0.25, ship 0.125, plane 0.025.
	CHECK(c2[0] == Approx(0.25));
	CHECK(c2[1] == Approx(0.125));
	CHECK(c2[2] == Approx(0.025));
	// Propagacao BOM da ancora de truck -> steel (2 qty x desconto 0.5).
	CHECK(c1[3] == Approx(0.75 * 2.0 * 0.5));
	CHECK(c2[3] == Approx(0.25 * 2.0 * 0.5));
	// Determinismo: segunda chamada devolve o mesmo vetor.
	std::vector<double> again;
	ogs::potential_demand_for_city(ws, index, 0, params, again);
	CHECK(again == c1);

	// Semente dia 0 (uso A, potential_demand_world) NAO recebe o sinal.
	std::vector<double> world_potential;
	ogs::potential_demand_world(ws, index, params, world_potential);
	REQUIRE(world_potential.size() == 4);
	for (double value : world_potential) {
		CHECK(value == Approx(0.0));
	}
}

TEST_CASE("R8.5: piso da IA e real_gap sobem com ON; cache invalida") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_flags(world, false);
	world.ws.day = 31;
	ogs::FleetEntity* truck = pool_for(world.ws, "truck");
	REQUIRE(truck != nullptr);
	truck->prev_month_baixas = 30.0;
	world.ws.needs_loaded = true;
	world.ws.durable_decay = 0.0;
	world.ws.ai_brain.enabled = true;
	world.ws.ai_brain.potential_enabled = true;
	world.ws.ai_brain.potential_discount = 0.5;
	world.ws.ai_brain.potential_cap = 1.0;
	world.ws.ai_brain.potential_recompute_days = 30;
	const int truck_product = world.product("truck");
	REQUIRE(truck_product >= 0);
	REQUIRE(world.ws.cities.size() >= 2);
	const int agra = static_cast<int>(world.city_index("AGRA"));
	const std::size_t slot =
		static_cast<std::size_t>(agra) * static_cast<std::size_t>(
			world.ws.products) + static_cast<std::size_t>(truck_product);

	ogs::PotentialDemandCache cache;
	ogs::AiView off_view;
	ogs::snapshot_ai_view(world.ws, world.core, off_view, &cache);
	CHECK(off_view.markets[slot].desired == Approx(0.0));
	CHECK(off_view.markets[slot].real_desired == Approx(0.0));
	CHECK_FALSE(cache.fleet_signal);
	CHECK(cache.fleet_signal_signature == Approx(0.0));
	CHECK_FALSE(ogs::potential_demand_cache_stale(world.ws, cache));

	// Liga o sinal: flag mudou -> cache stale e piso sobe com o rateio 2/3.
	world.ws.fleet_replacement_signal = true;
	CHECK(ogs::potential_demand_cache_stale(world.ws, cache));
	ogs::AiView on_view;
	ogs::snapshot_ai_view(world.ws, world.core, on_view, &cache);
	CHECK(cache.fleet_signal);
	CHECK(on_view.markets[slot].desired == Approx(2.0 / 3.0));
	CHECK(on_view.markets[slot].shortage == Approx(2.0 / 3.0));
	// real_gap conta o sinal como demanda real dos 3 bens.
	CHECK(on_view.markets[slot].real_desired
		>= 2.0 / 3.0 - 1e-12);
	CHECK(on_view.markets[slot].real_shortage
		>= 2.0 / 3.0 - 1e-12);
	CHECK_FALSE(ogs::potential_demand_cache_stale(world.ws, cache));

	// Mudar as baixas muda a assinatura -> cache invalida entre recalculos.
	truck->prev_month_baixas = 60.0;
	CHECK(ogs::potential_demand_cache_stale(world.ws, cache));

	// Desligar a flag volta ao piso zero e invalida o cache.
	world.ws.fleet_replacement_signal = false;
	CHECK(ogs::potential_demand_cache_stale(world.ws, cache));
	ogs::AiView off_again;
	ogs::snapshot_ai_view(world.ws, world.core, off_again, &cache);
	CHECK(off_again.markets[slot].desired == Approx(0.0));
	CHECK(off_again.markets[slot].real_desired == Approx(0.0));
	CHECK_FALSE(cache.fleet_signal);
}

TEST_CASE("R8.5: OFF e' inerte (potential identico ao baseline)") {
	ogs::WorldState baseline = make_signal_world();
	// Baseline sem o sinal: flag OFF e pools zerados.
	baseline.fleet_replacement_signal = false;
	for (ogs::FleetEntity& pool : baseline.fleet_pools) {
		pool.prev_month_baixas = 0.0;
		pool.month_baixas = 0.0;
		pool.vehicles = 0.0;
	}
	// Necessidade final em truck para o potential nao ser trivialmente zero.
	ogs::NeedsLevel level;
	level.id = "basic";
	ogs::NeedsCategory category;
	category.id = "truck";
	category.per_capita_day = 1e-4;
	category.substitutes.push_back(0);
	category.equivalence.push_back(1.0);
	level.categories.push_back(category);
	baseline.needs_levels.push_back(level);
	ogs::AiBrainParams params;
	params.potential_discount = 0.5;
	params.potential_cap = 1.0;
	ogs::PotentialDemandIndex index;
	ogs::build_potential_demand_index(baseline, index);
	std::vector<double> base_out;
	ogs::potential_demand_for_city(baseline, index, 0, params, base_out);
	REQUIRE(base_out.size() == 4);
	CHECK(base_out[0] == Approx(1e-4 * 300000.0));

	// Mesmo mundo com pools cheios, mas flag OFF: identico bit a bit.
	ogs::WorldState off_world = make_signal_world();
	off_world.fleet_replacement_signal = false;
	off_world.needs_levels = baseline.needs_levels;
	std::vector<double> off_out;
	ogs::potential_demand_for_city(off_world, index, 0, params, off_out);
	REQUIRE(off_out.size() == base_out.size());
	for (std::size_t at = 0; at < off_out.size(); ++at) {
		CHECK(off_out[at] == base_out[at]);
	}
	CHECK(ogs::fleet_replacement_nation_product(off_world, "AAA", 0)
		== 0.0);
	CHECK(ogs::fleet_replacement_signal_signature(off_world) == 0.0);
}

TEST_CASE("R8.5: config recusada sem fleet_acquisition e guarda do nucleo") {
	std::string error;
	CHECK_FALSE(ogs::fleet_replacement_signal_resolve(true, false, &error));
	CHECK(error.find("fleet_acquisition") != std::string::npos);
	error.clear();
	CHECK(ogs::fleet_replacement_signal_resolve(true, true, &error));
	CHECK(error.empty());
	error = "x";
	CHECK_FALSE(ogs::fleet_replacement_signal_resolve(false, false, &error));
	CHECK(error.empty());

	// Guarda no nucleo: flag ON sem a dependencia ON nao gera ancora nem piso.
	ogs::WorldState ws = make_signal_world();
	ws.fleet_acquisition = false;
	std::vector<double> anchor;
	ogs::fleet_replacement_city_anchor(ws, 0, anchor);
	for (double value : anchor) {
		CHECK(value == Approx(0.0));
	}
	CHECK(ogs::fleet_replacement_nation_product(ws, "AAA", 0) == 0.0);
	CHECK(ogs::fleet_replacement_signal_signature(ws) == 0.0);
	std::vector<double> grid;
	ogs::fleet_replacement_signal_grid(ws, grid);
	for (double value : grid) {
		CHECK(value == Approx(0.0));
	}
}

// R8.5 iteracao 3: compra internacional de veiculos pelos pools pelo canal
// B2B mundial (mesma porta de pagamento, frete do ModeSpec via R8.2, embarque
// legado que entrega ao pool na chegada).

TEST_CASE("R8.5 iteracao 3: pool sem vendedor domestico compra do exterior (conservacao + frete)") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	add_foreign_city(world, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_fleet(world, "BBB");
	setup_international_purchase(world);
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	ogs::Group* group = group_by_id(world.ws, "G-TRANSPORT");
	ogs::Group* foreign_group = group_by_id(world.ws, "G-BBB-transport");
	REQUIRE(group != nullptr);
	REQUIRE(foreign_group != nullptr);
	const int truck = world.product("truck");
	ogs::City& agra = world.city("AGRA");
	ogs::City& fora = world.city("FORA");
	ogs::FleetEntity* pool = pool_for_nation(world.ws, "AAA", "truck");
	REQUIRE(pool != nullptr);
	const std::string pool_id = pool->id;

	const std::int64_t money_before = world.core.money_total_ticks();
	const std::int64_t group_before = group->cash.ticks;
	const std::int64_t agra_firm_before = agra.firm_cash.ticks;
	const std::int64_t fora_firm_before = fora.firm_cash.ticks;
	const std::int64_t fora_gov_before = fora.government_budget.ticks;
	const std::int64_t owner_before = foreign_group->cash.ticks;
	const double fora_stock_before = fora.markets[truck].stock;
	const double trucks_before = fleet.trucks;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.phase_fleet();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	const ogs::Shipment& shipment = world.ws.in_transit.back();
	CHECK(shipment.to_city == "AGRA");
	CHECK(shipment.product == truck);
	CHECK(shipment.amount == Approx(2.0));
	CHECK(shipment.arrival_day == world.ws.day + 1);
	CHECK(shipment.fleet_pool_id == pool_id);
	// Estoque sai do vendedor estrangeiro; o mercado domestico fica intacto.
	CHECK(fora.markets[truck].stock == Approx(fora_stock_before - 2.0));
	CHECK(agra.markets[truck].stock == Approx(0.0));
	// Conservacao exata em ticks nas duas pontas.
	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(agra.firm_cash.ticks == agra_firm_before);
	// Save v55 grava o destino pool do embarque (aditivo, so' quando cheio).
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	bool pool_tag_saved = false;
	const ogs::save::Value& saved_transit = saved["in_transit"];
	for (int index = 0; index < saved_transit.size(); ++index) {
		if (saved_transit[index].has("fleet_pool_id")
				&& std::string(static_cast<std::string>(
					saved_transit[index]["fleet_pool_id"])) == pool_id) {
			pool_tag_saved = true;
		}
	}
	CHECK(pool_tag_saved);
	// Pedido do canal mundial (lado comprador AGRA, vendedor FORA).
	REQUIRE(!world.ws.last_orders.empty());
	const ogs::TradeOrder& order = world.ws.last_orders.back();
	CHECK(order.from_city == "FORA");
	CHECK(order.to_city == "AGRA");
	CHECK(order.scope == ogs::MarketScope::International);
	CHECK(order.amount == Approx(2.0));
	const ogs::Money goods_money = ogs::port_to_money(
		order.amount * order.origin_price_anchor);
	CHECK(fora.firm_cash.ticks - fora_firm_before == goods_money.ticks);
	// Grupo paga o CIF (bens + frete) e o frete integra o dono da frota (R8.2).
	const ogs::Money net = ogs::Money{group_before - group->cash.ticks};
	REQUIRE(net.ticks > goods_money.ticks);
	const ogs::Money freight = ogs::Money{net.ticks - goods_money.ticks};
	CHECK(net.ticks == goods_money.ticks + freight.ticks);
	CHECK(group->fleet_capex_total.ticks == net.ticks);
	CHECK(fleet.capex_total.ticks == net.ticks);
	CHECK(foreign_group->fleet_freight_total.ticks == freight.ticks);
	CHECK((foreign_group->cash.ticks - owner_before)
		+ (fora.government_budget.ticks - fora_gov_before)
		== freight.ticks);
	// Ainda em transito: o veiculo nao entrou no pool nem no agregado.
	CHECK(pool->vehicles == Approx(10.0));
	CHECK(fleet.trucks == Approx(trucks_before));
	CHECK(fleet.vehicles_bought_total == Approx(0.0));

	// Chegada no dia seguinte: o veiculo entra no pool dono (nao no mercado).
	world.ws.day += 1;
	world.core.phase_arrival();
	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(pool->vehicles == Approx(12.0));
	CHECK(fleet.trucks == Approx(trucks_before + 2.0));
	CHECK(fleet.vehicles_bought_total == Approx(2.0));
	CHECK(fleet.vehicles_bought_abroad_total == Approx(2.0));
	CHECK(fleet.vehicles_bought_domestic_total == Approx(0.0));
	CHECK(agra.markets[truck].stock == Approx(0.0));
	CHECK(world.core.money_total_ticks() == money_before);
}

TEST_CASE("R8.5 iteracao 3: domestico-primeiro; internacional so' cobre o residuo") {
	// (a) domestico cobre o pedido: nenhum embarque internacional.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		add_foreign_city(world, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
		add_foreign_fleet(world, "BBB");
		setup_international_purchase(world);
		const int truck = world.product("truck");
		world.city("AGRA").markets[truck].stock = 1.0;
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 1.0;
		ogs::Group* group = group_by_id(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		const std::int64_t group_before = group->cash.ticks;
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		CHECK(world.ws.in_transit.empty());
		CHECK(world.city("AGRA").markets[truck].stock == Approx(0.0));
		CHECK(world.city("FORA").markets[truck].stock == Approx(10.0));
		CHECK(pool_for_nation(world.ws, "AAA", "truck")->vehicles
			== Approx(11.0));
		CHECK(fleet.trucks == Approx(11.0));
		CHECK(group->cash.ticks
			== group_before - ogs::port_to_money(1.0 * 100.0).ticks);
		CHECK(world.core.money_total_ticks() == money_before);
	}
	// (b) domestico tem 1 e o pedido e' 2: 1 domestico + 1 internacional.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		add_foreign_city(world, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
		add_foreign_fleet(world, "BBB");
		setup_international_purchase(world);
		const int truck = world.product("truck");
		world.city("AGRA").markets[truck].stock = 1.0;
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 2.0;
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		REQUIRE(world.ws.in_transit.size() == 1);
		CHECK(world.ws.in_transit.back().amount == Approx(1.0));
		CHECK(world.city("AGRA").markets[truck].stock == Approx(0.0));
		CHECK(world.city("FORA").markets[truck].stock == Approx(9.0));
		CHECK(pool_for_nation(world.ws, "AAA", "truck")->vehicles
			== Approx(11.0));
		CHECK(fleet.trucks == Approx(11.0));
		CHECK(world.core.money_total_ticks() == money_before);
		world.ws.day += 1;
		world.core.phase_arrival();
		CHECK(pool_for_nation(world.ws, "AAA", "truck")->vehicles
			== Approx(12.0));
		CHECK(fleet.trucks == Approx(12.0));
		CHECK(fleet.vehicles_bought_domestic_total == Approx(1.0));
		CHECK(fleet.vehicles_bought_abroad_total == Approx(1.0));
	}
}

TEST_CASE("R8.5 iteracao 3: OFF e' inerte na compra internacional") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	add_foreign_city(world, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_fleet(world, "BBB");
	setup_international_purchase(world, false);
	const int truck = world.product("truck");
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	ogs::Group* group = group_by_id(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	const std::int64_t group_before = group->cash.ticks;
	const std::int64_t money_before = world.core.money_total_ticks();
	const double fora_stock_before = world.city("FORA").markets[truck].stock;

	world.core.phase_fleet();

	CHECK(world.ws.in_transit.empty());
	CHECK(world.city("FORA").markets[truck].stock
		== Approx(fora_stock_before));
	CHECK(group->cash.ticks == group_before);
	CHECK(group->fleet_capex_total.ticks == 0);
	CHECK(fleet.capex_total.ticks == 0);
	CHECK(pool_for_nation(world.ws, "AAA", "truck")->vehicles
		== Approx(10.0));
	CHECK(fleet.trucks == Approx(10.0));
	CHECK(world.core.money_total_ticks() == money_before);
}

struct InternationalRun {
	std::uint64_t digest = 0;
	std::string save_json;
	std::size_t shipments = 0;
	double shipment_amount = 0.0;
	double afora_stock = 0.0;
	double zfora_stock = 0.0;
	double trucks_after = 0.0;
};

InternationalRun run_international_cap_tie() {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	add_foreign_city(world, "BBB", "ZFORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_city(world, "BBB", "AFORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_fleet(world, "BBB");
	setup_international_purchase(world);
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 10.0;
	world.core.phase_fleet();
	InternationalRun out;
	out.digest = ogs::test::digest(world.ws, world.core);
	out.save_json = ogs::save::dump_json(
		ogs::save::to_value(world.ws, world.core));
	out.shipments = world.ws.in_transit.size();
	if (!world.ws.in_transit.empty()) {
		out.shipment_amount = world.ws.in_transit.back().amount;
	}
	const int truck = world.product("truck");
	out.afora_stock = world.city("AFORA").markets[truck].stock;
	out.zfora_stock = world.city("ZFORA").markets[truck].stock;
	out.trucks_after = fleet.trucks;
	return out;
}

TEST_CASE("R8.5 iteracao 3: teto diario, desempate por id e determinismo") {
	const InternationalRun first = run_international_cap_tie();
	const InternationalRun second = run_international_cap_tie();
	CHECK(first.shipments == 1);
	// Teto diario de 4 veiculos por pool mantido tambem na compra exterior.
	CHECK(first.shipment_amount == Approx(4.0));
	// Empate de preco+frete: cidade vendedora de menor id recebe a compra.
	CHECK(first.afora_stock == Approx(6.0));
	CHECK(first.zfora_stock == Approx(10.0));
	CHECK(first.trucks_after == Approx(10.0));
	CHECK(first.digest == second.digest);
	CHECK(first.save_json == second.save_json);
}

TEST_CASE("R8.5 iteracao 3: save v55 preserva o destino pool do embarque internacional") {
	ogs::test::BlockWorld source("fleet_acquisition.json");
	add_foreign_city(source, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_fleet(source, "BBB");
	setup_international_purchase(source);
	source.ws.day = 1;
	ogs::Fleet& source_fleet = source.ws.fleets.at("AAA");
	source_fleet.target_trucks = source_fleet.trucks + 2.0;
	source.core.phase_fleet();
	REQUIRE(source.ws.in_transit.size() == 1);
	const std::string pool_id = source.ws.in_transit[0].fleet_pool_id;
	REQUIRE(!pool_id.empty());
	for (ogs::City& city : source.ws.cities) {
		city.region.strata_ready = true;
	}
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved["in_transit"].size() == 1);
	CHECK(saved["in_transit"][0].has("fleet_pool_id"));

	ogs::test::BlockWorld target("fleet_acquisition.json");
	add_foreign_city(target, "BBB", "FORA", 1005.0, 1200.0, 10.0, 200.0);
	add_foreign_fleet(target, "BBB");
	setup_international_purchase(target);
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CAPTURE(ogs::save::money_load_diagnostics().code);
	CAPTURE(ogs::save::money_load_diagnostics().path);
	CAPTURE(ogs::save::money_load_diagnostics().detail);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	REQUIRE(target.ws.in_transit.size() == 1);
	CHECK(target.ws.in_transit[0].fleet_pool_id == pool_id);
	target.ws.day += 1;
	target.core.phase_arrival();
	ogs::FleetEntity* restored =
		pool_for_nation(target.ws, "AAA", "truck");
	REQUIRE(restored != nullptr);
	CHECK(restored->vehicles == Approx(12.0));
	CHECK(target.ws.fleets.at("AAA").vehicles_bought_abroad_total
		== Approx(2.0));
}