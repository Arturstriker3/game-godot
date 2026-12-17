// R8.6 (rework.vehicle_seed) — semente dia-0 de fabricas de veiculos +
// cadeia companheira (docs/economy/vehicle_seed.md; D-158).
// Cobre: tabela (totais/shares/capacidades), plano deterministico (cidade =
// maior do pais, capital no empate), OFF inerte, ON cria as 50 plantas com as
// capacidades certas, idempotencia, dono privado -> grupo em D4b e
// determinismo entre execucoes.
#include "doctest/doctest.h"

#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/vehicle_seed.h"
#include "sim/world_state.h"

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

struct ExpectedNation {
	const char* nation;
	double population;
	const char* city;
};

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
	// Soma exata em binario (0,5+0,25+0,25): o save/load normaliza o mix e
	// 0,6+0,3+0,1 muda 1 ulp no round-trip do documento.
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

ogs::WorldState make_world() {
	ogs::WorldState ws;
	const std::vector<std::string> goods = {
		"truck", "cargo_ship", "cargo_plane", "naval_hull", "fuselage",
		"electrical_material", "steel_structure", "hardware",
		"special_alloy", "carbon_fiber",
	};
	ws.products = static_cast<int>(goods.size());
	ws.product_names = goods;
	for (std::size_t index = 0; index < goods.size(); ++index) {
		ws.product_lookup[goods[index]] = static_cast<int>(index);
	}
	ws.product_sectors.assign(goods.size(), "transport");
	for (std::size_t index = 0; index < goods.size(); ++index) {
		add_recipe(ws, goods[index], static_cast<int>(index));
	}
	// Uma cidade por pais da tabela; duas cidades extras para provar a escolha
	// da maior (CHN: Xangai > Pequim; USA: NYC > Washington).
	const ExpectedNation nations[] = {
		{"CHN", 20000000.0, "CHN-SHA"},
		{"USA", 18000000.0, "USA-NYC"},
		{"JPN", 14000000.0, "JPN-TOK"},
		{"IND", 22000000.0, "IND-DEL"},
		{"DEU", 4000000.0, "DEU-BER"},
		{"MEX", 9000000.0, "MEX-MEX"},
		{"KOR", 10000000.0, "KOR-SEO"},
		{"BRA", 12000000.0, "BRA-SAO"},
		{"FRA", 11000000.0, "FRA-PAR"},
		{"CAN", 6000000.0, "CAN-TOR"},
	};
	for (const ExpectedNation& nation : nations) {
		add_city(ws, nation.city, nation.nation, nation.population, false);
	}
	add_city(ws, "CHN-BJS", "CHN", 15000000.0, true);
	add_city(ws, "USA-WAS", "USA", 5000000.0, true);
	ws.buildings_by_city.assign(ws.cities.size(), {});
	ws.city_lookup.clear();
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		ws.city_lookup[ws.cities[index].id] = static_cast<int>(index);
	}
	ws.world_mode = true;
	ws.day0_goods = true;
	ws.day0_realistic = true;
	ws.vehicle_seed = true;
	return ws;
}

// Primeira linha diferente de dois dumps (diagnostico curto do round-trip).
std::string first_difference(const std::string& left,
		const std::string& right) {
	std::size_t line = 1;
	std::size_t begin_left = 0;
	std::size_t begin_right = 0;
	std::string previous;
	while (begin_left <= left.size() && begin_right <= right.size()) {
		std::size_t end_left = left.find('\n', begin_left);
		std::size_t end_right = right.find('\n', begin_right);
		if (end_left == std::string::npos) { end_left = left.size(); }
		if (end_right == std::string::npos) { end_right = right.size(); }
		const std::string left_line = left.substr(begin_left,
			end_left - begin_left);
		const std::string right_line = right.substr(begin_right,
			end_right - begin_right);
		if (left_line != right_line) {
			return "linha " + std::to_string(line) + "\n  contexto: "
				+ previous + "\n  antes: " + left_line
				+ "\n  depois: " + right_line;
		}
		previous = left_line;
		if (end_left == left.size() || end_right == right.size()) {
			break;
		}
		begin_left = end_left + 1;
		begin_right = end_right + 1;
		++line;
	}
	return "sem linha diferente (tamanho diverge)";
}

std::map<std::string, double> capacity_by_good(const ogs::WorldState& ws,
		const std::string& nation) {
	std::map<std::string, double> out;
	for (const ogs::Building& building : ws.buildings) {
		if (building.city.empty()) {
			continue;
		}
		const std::string city_nation =
			building.city.substr(0, 3) == "CHN" ? "CHN"
			: building.city.substr(0, 3) == "USA" ? "USA"
			: building.city.substr(0, 3) == "JPN" ? "JPN"
			: building.city.substr(0, 3) == "IND" ? "IND"
			: building.city.substr(0, 3) == "DEU" ? "DEU"
			: building.city.substr(0, 3) == "MEX" ? "MEX"
			: building.city.substr(0, 3) == "KOR" ? "KOR"
			: building.city.substr(0, 3) == "BRA" ? "BRA"
			: building.city.substr(0, 3) == "FRA" ? "FRA"
			: building.city.substr(0, 3) == "CAN" ? "CAN"
			: "";
		if (city_nation != nation) {
			continue;
		}
		out[building.resource] += building.capacity;
	}
	return out;
}

}  // namespace

TEST_CASE("R8.6 vehicle_seed: tabela valida (totais, shares, capacity_min)") {
	std::string error = "x";
	CHECK(ogs::vehicle_seed::validate(&error));
	CHECK(error.empty());
	const auto& vehicles = ogs::vehicle_seed::vehicle_plants();
	REQUIRE(vehicles.size() == 18u);
	std::map<std::string, double> total;
	std::map<std::string, int> count;
	for (const auto& spec : vehicles) {
		CHECK(std::isfinite(spec.capacity));
		CHECK(spec.capacity >= 0.05);
		CHECK_FALSE(spec.companion);
		total[spec.good] += spec.capacity;
		++count[spec.good];
	}
	CHECK(total["truck"] == Approx(20.0));
	CHECK(total["cargo_ship"] == Approx(4.0));
	CHECK(total["cargo_plane"] == Approx(1.0));
	CHECK(count["truck"] == 9);
	CHECK(count["cargo_ship"] == 4);
	CHECK(count["cargo_plane"] == 5);
	// Cadeia companheira: 7 insumos ausentes no dia 0, nenhum `tires`/`steel`.
	const auto companions = ogs::vehicle_seed::companion_plants();
	std::set<std::string> companion_goods;
	std::map<std::string, double> companion_total;
	for (const auto& spec : companions) {
		CHECK(spec.companion);
		CHECK(std::isfinite(spec.capacity));
		CHECK(spec.capacity >= 0.05);
		companion_goods.insert(spec.good);
		companion_total[spec.good] += spec.capacity;
	}
	CHECK(companions.size() == 32u);
	for (const char* id : {"naval_hull", "steel_structure", "hardware",
			"fuselage", "special_alloy", "carbon_fiber",
			"electrical_material"}) {
		CHECK(companion_goods.count(id) == 1u);
	}
	CHECK(companion_goods.count("tires") == 0u);
	CHECK(companion_goods.count("steel") == 0u);
	CHECK(companion_total["naval_hull"] == Approx(4.0));
	CHECK(companion_total["steel_structure"] == Approx(4.0));
	CHECK(companion_total["hardware"] == Approx(4.0));
	CHECK(companion_total["fuselage"] == Approx(1.0));
	CHECK(companion_total["special_alloy"] == Approx(1.0));
	CHECK(companion_total["carbon_fiber"] == Approx(1.0));
	CHECK(companion_total["electrical_material"] == Approx(5.0));
}

TEST_CASE("R8.6 vehicle_seed: plano deterministico e cidade-anfitria") {
	const ogs::WorldState ws = make_world();
	std::string error;
	REQUIRE(ogs::vehicle_seed::validate(&error));
	const ogs::vehicle_seed::Plan plan = ogs::vehicle_seed::plan(ws);
	CHECK(plan.missing_city == 0);
	CHECK(plan.missing_recipe == 0);
	REQUIRE(plan.rows.size() == 50u);
	std::set<std::string> ids;
	for (const auto& row : plan.rows) {
		CHECK(ids.insert(row.building_id).second);
		CHECK(row.recipe >= 0);
		CHECK(row.capacity > 0.0);
		CHECK(row.cost == Approx(row.capacity * 9000.0));
	}
	// CHN: Xangai (20 M) ganha de Pequim (15 M, capital); duas plantas de
	// truck (5+4) e duas de ship (1.5+1) com ids serializados.
	auto find_row = [&plan](const std::string& good,
			const std::string& nation) {
		std::vector<ogs::vehicle_seed::Row> out;
		for (const auto& row : plan.rows) {
			if (row.good == good && row.nation == nation) {
				out.push_back(row);
			}
		}
		return out;
	};
	const auto chn_truck = find_row("truck", "CHN");
	REQUIRE(chn_truck.size() == 2u);
	CHECK(chn_truck[0].city == "CHN-SHA");
	CHECK(chn_truck[1].city == "CHN-SHA");
	CHECK(chn_truck[0].building_id == "SEED-truck-CHN-SHA");
	CHECK(chn_truck[1].building_id == "SEED-truck-2-CHN-SHA");
	CHECK(chn_truck[0].capacity + chn_truck[1].capacity == Approx(9.0));
	const auto chn_hull = find_row("naval_hull", "CHN");
	REQUIRE(chn_hull.size() == 1u);
	CHECK(chn_hull[0].capacity == Approx(2.5));
	CHECK(chn_hull[0].building_id == "SEED-naval_hull-CHN-SHA");
	const auto usa_truck = find_row("truck", "USA");
	REQUIRE(usa_truck.size() == 1u);
	CHECK(usa_truck[0].city == "USA-NYC");
	const auto usa_em = find_row("electrical_material", "USA");
	REQUIRE(usa_em.size() == 1u);
	CHECK(usa_em[0].capacity == Approx(0.4));
	const auto bra_alloy = find_row("special_alloy", "BRA");
	REQUIRE(bra_alloy.size() == 1u);
	CHECK(bra_alloy[0].capacity == Approx(0.1));
	const auto kor_hw = find_row("hardware", "KOR");
	REQUIRE(kor_hw.size() == 1u);
	CHECK(kor_hw[0].capacity == Approx(1.0));
	// Segunda chamada do plano devolve exatamente a mesma sequencia.
	const ogs::vehicle_seed::Plan again = ogs::vehicle_seed::plan(ws);
	REQUIRE(again.rows.size() == plan.rows.size());
	for (std::size_t i = 0; i < plan.rows.size(); ++i) {
		CHECK(again.rows[i].building_id == plan.rows[i].building_id);
		CHECK(again.rows[i].city == plan.rows[i].city);
		CHECK(again.rows[i].capacity == Approx(plan.rows[i].capacity));
	}
}

TEST_CASE("R8.6 vehicle_seed: empate de populacao usa capital e depois id") {
	ogs::WorldState ws;
	ws.products = 1;
	ws.product_names = {"truck"};
	add_recipe(ws, "truck", 0);
	// DEU esta na tabela: duas cidades de mesma populacao, a capital vence.
	add_city(ws, "DEU-ZZZ", "DEU", 5000000.0, true);
	add_city(ws, "DEU-AAA", "DEU", 5000000.0, false);
	const ogs::vehicle_seed::Plan plan = ogs::vehicle_seed::plan(ws);
	bool found = false;
	for (const auto& row : plan.rows) {
		if (row.good == "truck" && row.nation == "DEU") {
			CHECK(row.city == "DEU-ZZZ");
			found = true;
		}
	}
	CHECK(found);

	ogs::WorldState tie = ws;
	tie.cities.clear();
	add_city(tie, "DEU-B", "DEU", 5000000.0, false);
	add_city(tie, "DEU-A", "DEU", 5000000.0, false);
	const ogs::vehicle_seed::Plan tie_plan = ogs::vehicle_seed::plan(tie);
	bool found_tie = false;
	for (const auto& row : tie_plan.rows) {
		if (row.good == "truck" && row.nation == "DEU") {
			CHECK(row.city == "DEU-A");
			found_tie = true;
		}
	}
	CHECK(found_tie);
}

TEST_CASE("R8.6 vehicle_seed: regra da flag e OFF inerte") {
	std::string error;
	CHECK_FALSE(ogs::vehicle_seed::resolve_flag(false, true, &error));
	CHECK(error.empty());
	CHECK_FALSE(ogs::vehicle_seed::resolve_flag(true, false, &error));
	CHECK(error.find("day0_goods") != std::string::npos);
	CHECK(ogs::vehicle_seed::resolve_flag(true, true, &error));
	CHECK(error.empty());

	ogs::WorldState ws = make_world();
	ws.vehicle_seed = false;
	ogs::SimCore core(ws);
	REQUIRE(core.seed_vehicle_day0() == 0);
	CHECK(ws.buildings.empty());
	CHECK_FALSE(ws.vehicle_seed_seeded);
	CHECK(ws.vehicle_seed_plants == 0);
	// ON sem day0_goods tambem nao semeia (guarda do nucleo).
	ws.vehicle_seed = true;
	ws.day0_goods = false;
	CHECK(core.seed_vehicle_day0() == 0);
	CHECK(ws.buildings.empty());
	CHECK_FALSE(ws.vehicle_seed_seeded);
}

TEST_CASE("R8.6 vehicle_seed: ON cria 50 plantas com capacidades da tabela") {
	ogs::WorldState ws = make_world();
	ogs::SimCore core(ws);
	const int created = core.seed_vehicle_day0();
	CHECK(created == 50);
	CHECK(ws.vehicle_seed_plants == 50);
	REQUIRE(ws.buildings.size() == 50u);
	CHECK(ws.vehicle_seed_seeded);
	std::map<std::string, double> world_total;
	std::set<std::string> ids;
	for (const ogs::Building& building : ws.buildings) {
		CHECK(building.owner == "private");
		CHECK(building.strategic);
		CHECK(building.recipe >= 0);
		CHECK(building.production_efficiency == Approx(1.0));
		CHECK(building.equipment_active);
		CHECK(ids.insert(building.id).second);
		world_total[building.resource] += building.capacity;
	}
	CHECK(world_total["truck"] == Approx(20.0));
	CHECK(world_total["cargo_ship"] == Approx(4.0));
	CHECK(world_total["cargo_plane"] == Approx(1.0));
	CHECK(world_total["naval_hull"] == Approx(4.0));
	CHECK(world_total["steel_structure"] == Approx(4.0));
	CHECK(world_total["hardware"] == Approx(4.0));
	CHECK(world_total["fuselage"] == Approx(1.0));
	CHECK(world_total["special_alloy"] == Approx(1.0));
	CHECK(world_total["carbon_fiber"] == Approx(1.0));
	CHECK(world_total["electrical_material"] == Approx(5.0));
	// Por pais: a cadeia companheira acompanha o consumidor no mesmo pais.
	const auto chn = capacity_by_good(ws, "CHN");
	CHECK(chn.at("truck") == Approx(9.0));
	CHECK(chn.at("cargo_ship") == Approx(2.5));
	CHECK(chn.at("naval_hull") == Approx(2.5));
	CHECK(chn.at("steel_structure") == Approx(2.5));
	CHECK(chn.at("hardware") == Approx(2.5));
	CHECK(chn.at("electrical_material") == Approx(2.5));
	const auto usa = capacity_by_good(ws, "USA");
	CHECK(usa.at("cargo_plane") == Approx(0.4));
	CHECK(usa.at("fuselage") == Approx(0.4));
	CHECK(usa.at("special_alloy") == Approx(0.4));
	CHECK(usa.at("carbon_fiber") == Approx(0.4));
	CHECK(usa.at("electrical_material") == Approx(0.4));
	// Idempotencia: segunda chamada nao duplica.
	CHECK(core.seed_vehicle_day0() == 0);
	CHECK(ws.buildings.size() == 50u);
	// D4b: predios private sao promovidos a grupo dono depois do seed.
	core.promote_private_buildings_to_groups();
	for (const ogs::Building& building : ws.buildings) {
		CHECK(building.owner.rfind("national:G-", 0) == 0);
	}
}

TEST_CASE("R8.6 vehicle_seed: determinismo entre execucoes independentes") {
	ogs::WorldState first = make_world();
	ogs::SimCore first_core(first);
	CHECK(first_core.seed_vehicle_day0() == 50);
	ogs::WorldState second = make_world();
	ogs::SimCore second_core(second);
	CHECK(second_core.seed_vehicle_day0() == 50);
	REQUIRE(first.buildings.size() == second.buildings.size());
	for (std::size_t i = 0; i < first.buildings.size(); ++i) {
		CHECK(first.buildings[i].id == second.buildings[i].id);
		CHECK(first.buildings[i].city == second.buildings[i].city);
		CHECK(first.buildings[i].output_product
			== second.buildings[i].output_product);
		CHECK(first.buildings[i].capacity
			== Approx(second.buildings[i].capacity));
		CHECK(first.buildings[i].recipe == second.buildings[i].recipe);
	}
}

TEST_CASE("R8.6 vehicle_seed: save/load round-trip com semente ON") {
	ogs::WorldState source = make_world();
	source.active = true;
	for (ogs::City& city : source.cities) {
		city.region.strata_ready = true;
		city.pop.strata_ready = true;
	}
	ogs::SimCore source_core(source);
	// Frota nacional semeada como no bootstrap: sem isso o load deriva
	// `fleets` vazia e o documento nao fecha o round-trip.
	source_core.init_fleets();
	REQUIRE(source_core.seed_vehicle_day0() == 50);
	// Fluxo real do seed_industry: a semente nasce private e vira grupo dono
	// em D4b antes do save do mundo.
	source_core.promote_private_buildings_to_groups();
	REQUIRE(source.buildings.size() == 50u);
	// D4b cria um grupo dono por nacao com predio (10 nacoes da tabela).
	REQUIRE(source.groups.size() == 10u);

	const ogs::save::Value saved =
		ogs::save::to_value(source, source_core);
	// A flag e o contador da semente sao configuracao de mundo novo, nao
	// estado serializado: o save nao ganha chave nova.
	CHECK_FALSE(saved.has("vehicle_seed"));
	CHECK_FALSE(saved.has("vehicle_seed_plants"));
	const std::string before = ogs::save::dump_json(saved);

	ogs::WorldState target = make_world();
	target.active = false;
	target.vehicle_seed = false;
	ogs::SimCore target_core(target);
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target, target_core, saved);
	CAPTURE(ogs::save::money_load_diagnostics().code);
	CAPTURE(ogs::save::money_load_diagnostics().path);
	CAPTURE(ogs::save::money_load_diagnostics().detail);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.active);
	REQUIRE(target.buildings.size() == 50u);
	REQUIRE(target.groups.size() == source.groups.size());
	for (std::size_t i = 0; i < source.groups.size(); ++i) {
		CHECK(target.groups[i].id == source.groups[i].id);
	}
	for (std::size_t i = 0; i < source.buildings.size(); ++i) {
		CHECK(target.buildings[i].id == source.buildings[i].id);
		CHECK(target.buildings[i].city == source.buildings[i].city);
		CHECK(target.buildings[i].resource == source.buildings[i].resource);
		CHECK(target.buildings[i].owner == source.buildings[i].owner);
		CHECK(target.buildings[i].output_product
			== source.buildings[i].output_product);
		CHECK(target.buildings[i].recipe == source.buildings[i].recipe);
		CHECK(target.buildings[i].capacity
			== Approx(source.buildings[i].capacity));
		CHECK(target.buildings[i].strategic == source.buildings[i].strategic);
	}
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target, target_core));
	const bool same = after == before;
	CHECK_MESSAGE(same, first_difference(before, after));
	// Load e determinista: um segundo load do mesmo documento devolve o mesmo
	// dump (e o mesmo estado do mundo semeado direto).
	ogs::WorldState again = make_world();
	again.vehicle_seed = false;
	ogs::SimCore again_core(again);
	ogs::save::from_value(again, again_core, saved);
	const std::string again_dump = ogs::save::dump_json(
		ogs::save::to_value(again, again_core));
	const bool again_same = again_dump == before;
	CHECK_MESSAGE(again_same, first_difference(before, again_dump));
	// Semente ja aplicada no save: o load nao re-semeia nem duplica plantas.
	again_core.set_vehicle_seed(true);
	CHECK(again_core.seed_vehicle_day0() == 0);
	CHECK(again.buildings.size() == 50u);
}
