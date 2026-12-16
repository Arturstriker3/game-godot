// R8.1 - titularidade do pool de frota (docs/economy/fleet_r8.md secao 5,
// flag `rework.fleet_entities`, default OFF, save v51 aditivo).
//
// Casos C++:
//   * migracao determinista: donos sao grupos existentes (preferencia
//     transport privado, ordem por id) ou estatal declarado com motivo (I6);
//   * soma de veiculos/capacidade dos pools == agregado nacional legado
//     (capacidade bit a bit, mesma expressao de `fleet_capacity_scale`);
//   * duas chamadas = mesmo resultado; 100 repeticoes = mesmo save/digest;
//   * flag OFF inerte: nenhum pool, bloco de save ou chave de status novo;
//   * round-trip do save v51 preserva os pools; save antigo (v50/sem bloco)
//     semeia deterministicamente da frota nacional carregada;
//   * fase de frota/compra/reserva atualiza os pools pelo dono sem mudar o
//     agregado nacional nem dinheiro (sombra da R8.1);
//   * QA R8.1 bloqueio 1: mundo real nasce sem grupos transport e ganha esses
//     grupos em seed_industry/D4b; a reatribuicao pos-D4b aplica a mesma
//     regra determinista e preserva os valores dos pools;
//   * QA R8.1 bloqueio 2: 1 vs 8 threads identicos com fleet_entities ON e
//     duas execucoes independentes do mundo do zero = mesmos donos/digest.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_day.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

constexpr double kTruckBatchTons = 25.0;
constexpr double kShipBatchTons = 2000.0;
constexpr double kPlaneBatchTons = 20.0;

ogs::Group make_group(const std::string& id, const std::string& nation,
		const std::string& sector, bool state_owned = false) {
	ogs::Group group;
	group.id = id;
	group.name = id;
	group.origin_nation = nation;
	group.sector = sector;
	group.state_owned = state_owned;
	return group;
}

void add_transport_groups(ogs::test::BlockWorld& world) {
	// Ordem de insercao NAO e' a ordem por id de proposito: a atribuicao
	// declara ordem determinista por id dentro da preferencia transport.
	world.ws.groups.push_back(
		make_group("G-B-transport", "AAA", "transport"));
	world.ws.groups.push_back(
		make_group("G-A-transport", "AAA", "transport"));
	world.core.rebuild_indexes(true);
}

void seed_fleet_values(ogs::WorldState& ws, bool with_busy) {
	ogs::Fleet& fleet = ws.fleets.at("AAA");
	fleet.trucks = 10.0;
	fleet.ships = 2.0;
	fleet.planes = 1.0;
	fleet.health[0] = 0.8;
	fleet.health[1] = 0.5;
	fleet.health[2] = 1.0;
	fleet.trucks_busy = with_busy ? 2.0 : 0.0;
	fleet.ships_busy = with_busy ? 0.5 : 0.0;
	fleet.planes_busy = with_busy ? 2.0 : 0.0;  // acima da frota: satura em 0
	fleet.diesel = 500.0;
	fleet.jet_fuel = 100.0;
	fleet.spare_parts = 5.0;
	fleet.derived = true;
	if (!with_busy) {
		ws.in_transit.clear();
	}
}

double sum_modal(const std::vector<ogs::FleetEntity>& pools,
		const std::string& modal, double ogs::FleetEntity::*field) {
	double total = 0.0;
	for (const ogs::FleetEntity& entity : pools) {
		if (entity.modal == modal) {
			total += entity.*field;
		}
	}
	return total;
}

std::string first_difference(const std::string& left,
		const std::string& right) {
	std::size_t begin_left = 0;
	std::size_t begin_right = 0;
	std::string previous;
	std::size_t line = 1;
	while (begin_left <= left.size() && begin_right <= right.size()) {
		std::size_t end_left = left.find('\n', begin_left);
		std::size_t end_right = right.find('\n', begin_right);
		if (end_left == std::string::npos) { end_left = left.size(); }
		if (end_right == std::string::npos) { end_right = right.size(); }
		const std::string left_line =
			left.substr(begin_left, end_left - begin_left);
		const std::string right_line =
			right.substr(begin_right, end_right - begin_right);
		if (left_line != right_line) {
			return "linha " + std::to_string(line) + " antes=" + left_line
				+ " depois=" + right_line + " ctx=" + previous;
		}
		previous = left_line;
		if (end_left == left.size() || end_right == right.size()) {
			break;
		}
		begin_left = end_left + 1;
		begin_right = end_right + 1;
		++line;
	}
	return "sem linha diferente";
}

bool same_pool(const ogs::FleetEntity& left, const ogs::FleetEntity& right) {
	return left.id == right.id
		&& left.owner_group_id == right.owner_group_id
		&& left.owner_kind == right.owner_kind
		&& left.owner_reason == right.owner_reason
		&& left.nation == right.nation
		&& left.base_city == right.base_city
		&& left.modal == right.modal
		&& left.cargo_class == right.cargo_class
		&& left.vehicles == right.vehicles
		&& left.health == right.health
		&& left.busy == right.busy
		&& left.diesel == right.diesel
		&& left.jet_fuel == right.jet_fuel
		&& left.spare_parts == right.spare_parts;
}

struct FleetDeterminismRun {
	std::uint64_t digest = 0;
	std::string save_json;
	std::vector<ogs::FleetEntity> pools;
	int day = 0;
};

void setup_pocket_fleet_world(ogs::test::PocketWorld& world) {
	world.ws.fleet_entities = true;
	// Grupo transport existente (como no mundo real depois do D4b): a
	// preferencia determinista por transport precisa aparecer nos pools.
	ogs::Group transport = make_group("AAA_TRANSPORT", "AAA", "transport");
	world.ws.groups.push_back(transport);
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
}

FleetDeterminismRun run_pocket_fleet_world(int threads, int days) {
	ogs::test::PocketWorld world;
	setup_pocket_fleet_world(world);
	world.core.set_sim_threads(threads);
	for (int day = 0; day < days; ++day) {
		ogs::tick_day(world.ws, world.core);
	}
	FleetDeterminismRun out;
	out.digest = ogs::test::digest(world.ws, world.core);
	out.save_json = ogs::save::dump_json(
		ogs::save::to_value(world.ws, world.core));
	out.pools = world.ws.fleet_pools;
	out.day = world.ws.day;
	return out;
}

} // namespace

TEST_CASE("R8.1: migracao determinista e soma de capacidade bit a bit") {
	ogs::test::BlockWorld world("freight_2c.json");
	add_transport_groups(world);
	seed_fleet_values(world.ws, true);
	world.ws.fleet_entities = true;
	const double money_before = world.core.money_total();
	const ogs::Fleet fleet_before = world.ws.fleets.at("AAA");

	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);

	// Ordem determinista por id dentro de "transport": G-A, G-B. Havendo
	// grupo transport privado, os 3 modais rotacionam SO entre eles (a
	// preferencia declarada se realiza); o grupo privado AAA_FIRMS so seria
	// usado se nao houvesse transport.
	std::map<std::string, const ogs::FleetEntity*> by_modal;
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		CHECK(by_modal.count(entity.modal) == 0);
		by_modal[entity.modal] = &entity;
		CHECK(entity.nation == "AAA");
		CHECK(entity.base_city == "ORIG");
		CHECK(entity.cargo_class == "missing");
		CHECK(entity.owner_kind == "private");
		CHECK_FALSE(entity.owner_group_id.empty());
		bool exists = false;
		for (const ogs::Group& group : world.ws.groups) {
			if (group.id == entity.owner_group_id) {
				exists = true;
				break;
			}
		}
		CHECK_MESSAGE(exists, "dono deve ser grupo existente: "
			<< entity.owner_group_id);
	}
	REQUIRE(by_modal.size() == 3);
	CHECK(by_modal.at("truck")->owner_group_id == "G-A-transport");
	CHECK(by_modal.at("truck")->owner_reason == "transport_group");
	CHECK(by_modal.at("ship")->owner_group_id == "G-B-transport");
	CHECK(by_modal.at("ship")->owner_reason == "transport_group");
	CHECK(by_modal.at("plane")->owner_group_id == "G-A-transport");
	CHECK(by_modal.at("plane")->owner_reason == "transport_group");
	CHECK(by_modal.at("truck")->id == "F-G-A-transport-0");
	CHECK(by_modal.at("ship")->id == "F-G-B-transport-1");
	CHECK(by_modal.at("plane")->id == "F-G-A-transport-2");

	// Soma dos veiculos por modal == agregado nacional migrado (exato).
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::vehicles) == fleet_before.trucks);
	CHECK(sum_modal(world.ws.fleet_pools, "ship",
		&ogs::FleetEntity::vehicles) == fleet_before.ships);
	CHECK(sum_modal(world.ws.fleet_pools, "plane",
		&ogs::FleetEntity::vehicles) == fleet_before.planes);

	// Capacidade total por modal == capacidade efetiva legada, bit a bit
	// (mesma expressao de fleet_capacity_scale x lote do ModeSpec).
	double truck_capacity = 0.0;
	double ship_capacity = 0.0;
	double plane_capacity = 0.0;
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		const double free_units = std::max(0.0,
			entity.vehicles * entity.health - entity.busy);
		if (entity.modal == "truck") {
			truck_capacity += free_units * kTruckBatchTons;
		} else if (entity.modal == "ship") {
			ship_capacity += free_units * kShipBatchTons;
		} else {
			plane_capacity += free_units * kPlaneBatchTons;
		}
	}
	CHECK(truck_capacity == std::max(0.0,
		fleet_before.trucks * fleet_before.health[0]
		- fleet_before.trucks_busy) * kTruckBatchTons);
	CHECK(ship_capacity == std::max(0.0,
		fleet_before.ships * fleet_before.health[1]
		- fleet_before.ships_busy) * kShipBatchTons);
	CHECK(plane_capacity == std::max(0.0,
		fleet_before.planes * fleet_before.health[2]
		- fleet_before.planes_busy) * kPlaneBatchTons);
	CHECK(plane_capacity == 0.0);

	// Estoque de pecas/combustivel somado == nacional (rateio deterministico).
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::diesel)
		+ sum_modal(world.ws.fleet_pools, "ship",
			&ogs::FleetEntity::diesel)
		+ sum_modal(world.ws.fleet_pools, "plane",
			&ogs::FleetEntity::diesel) == Approx(fleet_before.diesel));
	CHECK(sum_modal(world.ws.fleet_pools, "plane",
		&ogs::FleetEntity::jet_fuel) == fleet_before.jet_fuel);
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::spare_parts)
		+ sum_modal(world.ws.fleet_pools, "ship",
			&ogs::FleetEntity::spare_parts)
		+ sum_modal(world.ws.fleet_pools, "plane",
			&ogs::FleetEntity::spare_parts) == Approx(fleet_before.spare_parts));

	// Nenhum dinheiro muda de mao e o agregado nacional fica intacto (sombra).
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
	CHECK(world.ws.fleets.at("AAA").trucks == fleet_before.trucks);
	CHECK(world.ws.fleets.at("AAA").diesel == fleet_before.diesel);

	// Duas chamadas = mesmo resultado; 100 repeticoes = mesmo digest.
	const std::vector<ogs::FleetEntity> first = world.ws.fleet_pools;
	const std::uint64_t digest_before =
		ogs::test::digest(world.ws, world.core);
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == first.size());
	for (std::size_t index = 0; index < first.size(); ++index) {
		CHECK(same_pool(world.ws.fleet_pools[index], first[index]));
	}
	CHECK(ogs::test::digest(world.ws, world.core) == digest_before);
	for (int repeat = 0; repeat < 100; ++repeat) {
		world.core.init_fleet_entities();
	}
	REQUIRE(world.ws.fleet_pools.size() == first.size());
	for (std::size_t index = 0; index < first.size(); ++index) {
		CHECK(same_pool(world.ws.fleet_pools[index], first[index]));
	}
	CHECK(ogs::test::digest(world.ws, world.core) == digest_before);
}

TEST_CASE("R8.1: sem grupo existente o dono e' estatal declarado com motivo") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.ws.groups.clear();
	seed_fleet_values(world.ws, false);
	world.ws.fleet_entities = true;
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		CHECK(entity.owner_group_id.empty());
		CHECK(entity.owner_kind == "state");
		CHECK(entity.owner_reason == "no_existing_group");
		CHECK(entity.id == "F-state-AAA-"
			+ std::to_string(entity.modal == "truck" ? 0
				: (entity.modal == "ship" ? 1 : 2)));
	}
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::vehicles) == 10.0);
	CHECK(sum_modal(world.ws.fleet_pools, "ship",
		&ogs::FleetEntity::vehicles) == 2.0);
	CHECK(sum_modal(world.ws.fleet_pools, "plane",
		&ogs::FleetEntity::vehicles) == 1.0);
}

TEST_CASE("R8.1: flag OFF e' inerte (sem pool, sem bloco de save, sem digest)") {
	ogs::test::BlockWorld world("freight_2c.json");
	REQUIRE_FALSE(world.ws.fleet_entities);
	const std::uint64_t digest_before =
		ogs::test::digest(world.ws, world.core);
	const double money_before = world.core.money_total();
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	CHECK(int(saved["version"]) == ogs::kSaveVersion);
	CHECK(ogs::kSaveVersion == 53);
	CHECK_FALSE(saved.has("fleet_entities"));

	// Chamadas com a flag OFF nao criam pools nem alteram estado/dinheiro.
	world.core.init_fleet_entities();
	world.core.sync_fleet_entities();
	world.core.sync_fleet_entities_for_nation("AAA");
	CHECK(world.ws.fleet_pools.empty());
	CHECK(ogs::test::digest(world.ws, world.core) == digest_before);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
	const ogs::save::Value after =
		ogs::save::to_value(world.ws, world.core);
	CHECK_FALSE(after.has("fleet_entities"));
	CHECK(ogs::save::dump_json(after) == ogs::save::dump_json(saved));
}

TEST_CASE("R8.1: save v51 round-trip preserva os pools bit a bit") {
	ogs::test::PocketWorld source;
	seed_fleet_values(source.ws, false);
	source.ws.fleet_entities = true;
	source.core.init_fleet_entities();
	REQUIRE(source.ws.fleet_pools.size() == 3);

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved.has("fleet_entities"));
	CHECK(saved["fleet_entities"].size() == 3);
	const std::string before = ogs::save::dump_json(saved);

	ogs::test::PocketWorld target;
	target.ws.fleet_entities = true;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.active);
	REQUIRE(target.ws.fleet_pools.size() == source.ws.fleet_pools.size());
	for (std::size_t index = 0; index < source.ws.fleet_pools.size(); ++index) {
		CHECK(same_pool(target.ws.fleet_pools[index],
			source.ws.fleet_pools[index]));
	}
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	const std::string after_text = ogs::save::dump_json(after);
	CHECK_MESSAGE(after_text == before,
		"round-trip v51 deve devolver o mesmo documento: "
		<< first_difference(before, after_text));
}

TEST_CASE("R8.1: save antigo (v50, sem bloco) semeia os pools determinista") {
	// Save v50 (flag OFF): o documento nao tem `fleet_entities`. Carregar
	// com a flag ON migra deterministicamente da frota/grupos carregados.
	ogs::test::PocketWorld legacy;
	seed_fleet_values(legacy.ws, false);
	const ogs::save::Value saved =
		ogs::save::to_value(legacy.ws, legacy.core);
	REQUIRE_FALSE(saved.has("fleet_entities"));
	ogs::save::Value old = saved;
	old["version"] = 50;

	ogs::test::PocketWorld expected;
	seed_fleet_values(expected.ws, false);
	expected.ws.fleet_entities = true;
	expected.core.init_fleet_entities();
	REQUIRE(expected.ws.fleet_pools.size() == 3);

	ogs::test::PocketWorld loaded;
	seed_fleet_values(loaded.ws, false);
	loaded.ws.fleet_entities = true;
	// O load sobrescreve a frota pelo documento antigo (mesmos valores).
	ogs::save::from_value(loaded.ws, loaded.core, old);
	REQUIRE(loaded.ws.active);
	REQUIRE(loaded.ws.fleet_pools.size() == expected.ws.fleet_pools.size());
	for (std::size_t index = 0; index < expected.ws.fleet_pools.size();
			++index) {
		CHECK(same_pool(loaded.ws.fleet_pools[index],
			expected.ws.fleet_pools[index]));
	}
	CHECK(sum_modal(loaded.ws.fleet_pools, "truck",
		&ogs::FleetEntity::vehicles) == 10.0);
	CHECK(sum_modal(loaded.ws.fleet_pools, "ship",
		&ogs::FleetEntity::vehicles) == 2.0);
	CHECK(sum_modal(loaded.ws.fleet_pools, "plane",
		&ogs::FleetEntity::vehicles) == 1.0);
	// Re-salvar com ON grava o bloco na versao atual.
	const ogs::save::Value resaved =
		ogs::save::to_value(loaded.ws, loaded.core);
	CHECK(int(resaved["version"]) == ogs::kSaveVersion);
	CHECK(resaved.has("fleet_entities"));
}

TEST_CASE("R8.1: reserva, compra e fase de frota atualizam pools pelo dono") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.ws.fleet_entities = true;
	world.ws.in_transit.clear();
	seed_fleet_values(world.ws, false);
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);

	// Reserva e liberacao: busy e combustivel do pool somam o nacional.
	ogs::TransportDemand demand;
	demand.trucks = 2.0;
	demand.ships = 1.0;
	demand.diesel = 10.0;
	world.core.fleet_reserve("AAA", demand);
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	CHECK(fleet.trucks_busy == Approx(2.0));
	CHECK(fleet.diesel == Approx(490.0));
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::busy) == fleet.trucks_busy);
	CHECK(sum_modal(world.ws.fleet_pools, "ship",
		&ogs::FleetEntity::busy) == fleet.ships_busy);
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::diesel)
		+ sum_modal(world.ws.fleet_pools, "ship",
			&ogs::FleetEntity::diesel) == Approx(fleet.diesel));
	// Chegada da carga libera o navio reservado e o pool acompanha.
	ogs::Shipment arriving;
	arriving.to_city = "DEST";
	arriving.product = 0;
	arriving.amount = 1.0;
	arriving.arrival_day = world.ws.day;
	arriving.fleet_nation = "AAA";
	arriving.fleet_ships = 1.0;
	world.ws.in_transit.push_back(arriving);
	world.core.phase_arrival();
	CHECK(fleet.ships_busy == Approx(0.0));
	CHECK(sum_modal(world.ws.fleet_pools, "ship",
		&ogs::FleetEntity::busy) == 0.0);
	CHECK(fleet.trucks_busy == Approx(2.0));

	// Compra no mercado (diesel: produto 1 da fixture) atualiza o pool.
	const int diesel = world.product("diesel");
	REQUIRE(diesel == 1);
	double spent = 0.0;
	double unfilled = 0.0;
	const double bought = world.core.fleet_buy_core(
		"AAA", diesel, 10.0, 1.0, spent, unfilled);
	REQUIRE(bought > 0.0);
	CHECK(fleet.diesel == Approx(490.0 + bought));
	CHECK(sum_modal(world.ws.fleet_pools, "truck",
		&ogs::FleetEntity::diesel)
		+ sum_modal(world.ws.fleet_pools, "ship",
			&ogs::FleetEntity::diesel) == Approx(fleet.diesel));

	// Fase de frota ON (manutencao mensal + compras) tem o mesmo agregado
	// nacional e o mesmo dinheiro que a fase OFF (sombra da R8.1).
	ogs::test::BlockWorld on("freight_2c.json");
	ogs::test::BlockWorld off("freight_2c.json");
	on.ws.fleet_entities = true;
	on.ws.in_transit.clear();
	off.ws.in_transit.clear();
	seed_fleet_values(on.ws, false);
	seed_fleet_values(off.ws, false);
	on.core.init_fleet_entities();
	REQUIRE(on.ws.fleet_pools.size() == 3);

	on.ws.day = 30;
	off.ws.day = 30;
	on.core.phase_fleet();
	off.core.phase_fleet();
	const ogs::Fleet& on_fleet = on.ws.fleets.at("AAA");
	const ogs::Fleet& off_fleet = off.ws.fleets.at("AAA");
	CHECK(on_fleet.trucks == off_fleet.trucks);
	CHECK(on_fleet.ships == off_fleet.ships);
	CHECK(on_fleet.planes == off_fleet.planes);
	CHECK(on_fleet.health[0] == off_fleet.health[0]);
	CHECK(on_fleet.health[1] == off_fleet.health[1]);
	CHECK(on_fleet.health[2] == off_fleet.health[2]);
	CHECK(on_fleet.diesel == off_fleet.diesel);
	CHECK(on_fleet.jet_fuel == off_fleet.jet_fuel);
	CHECK(on_fleet.spare_parts == off_fleet.spare_parts);
	CHECK(on.core.money_total() == Approx(off.core.money_total()).epsilon(1e-9));
	CHECK(sum_modal(on.ws.fleet_pools, "truck",
		&ogs::FleetEntity::vehicles) == on_fleet.trucks);
	CHECK(sum_modal(on.ws.fleet_pools, "ship",
		&ogs::FleetEntity::vehicles) == on_fleet.ships);
	CHECK(sum_modal(on.ws.fleet_pools, "plane",
		&ogs::FleetEntity::vehicles) == on_fleet.planes);
	CHECK(sum_modal(on.ws.fleet_pools, "truck",
		&ogs::FleetEntity::diesel)
		+ sum_modal(on.ws.fleet_pools, "ship",
			&ogs::FleetEntity::diesel) == Approx(on_fleet.diesel));
}

TEST_CASE("R8.1 QA bloqueio 1: reassign pos-D4b prefere grupo transport") {
	// Reproduz a ordem do mundo real: initialize_world cria os pools quando
	// ainda so existem grupos nao-transport; seed_industry/D4b depois cria o
	// grupo transport a partir de um predio privado do setor. A reatribuicao
	// determinista (mesma regra, ordem por id) deve mover os donos para
	// transport sem alterar veiculos/estoques/estado dos pools.
	ogs::test::BlockWorld world("freight_2c.json");
	seed_fleet_values(world.ws, false);
	world.ws.fleet_entities = true;
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		CHECK(entity.owner_group_id == "AAA_FIRMS");
		CHECK(entity.owner_reason == "existing_group");
	}
	const std::vector<ogs::FleetEntity> before = world.ws.fleet_pools;

	// D4b: predio privado com produto do setor transport e promocao a grupo.
	const int transport_product = world.product("wheat");
	REQUIRE(transport_product >= 0);
	world.ws.product_sectors[static_cast<std::size_t>(transport_product)]
		= "transport";
	ogs::Building transport_building;
	transport_building.id = "SEED-TRANSPORT-ORIG";
	transport_building.city = "ORIG";
	transport_building.owner = "private";
	transport_building.output_product = transport_product;
	transport_building.recipe = -1;
	transport_building.input_product = -1;
	transport_building.capacity = 10.0;
	world.ws.buildings.push_back(transport_building);
	world.core.rebuild_indexes(true);
	world.core.promote_private_buildings_to_groups();
	std::string transport_group;
	for (const ogs::Group& group : world.ws.groups) {
		if (group.origin_nation == "AAA" && group.sector == "transport"
				&& !group.state_owned) {
			transport_group = group.id;
			break;
		}
	}
	REQUIRE_FALSE(transport_group.empty());

	world.core.reassign_fleet_entity_owners();
	REQUIRE(world.ws.fleet_pools.size() == before.size());
	std::map<std::string, const ogs::FleetEntity*> by_modal;
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		by_modal[entity.modal] = &entity;
		// Valores fisicos preservados bit a bit pela reatribuicao.
		const ogs::FleetEntity* previous = nullptr;
		for (const ogs::FleetEntity& old : before) {
			if (old.modal == entity.modal) {
				previous = &old;
				break;
			}
		}
		REQUIRE(previous != nullptr);
		CHECK(entity.vehicles == previous->vehicles);
		CHECK(entity.health == previous->health);
		CHECK(entity.busy == previous->busy);
		CHECK(entity.diesel == previous->diesel);
		CHECK(entity.jet_fuel == previous->jet_fuel);
		CHECK(entity.spare_parts == previous->spare_parts);
		CHECK(entity.nation == previous->nation);
		CHECK(entity.base_city == previous->base_city);
	}
	REQUIRE(by_modal.size() == 3);
	// Ordem determinista: existindo transport privado, os 3 modais sao dele
	// (rotacao sobre os candidatos transport); AAA_FIRMS fica de fora.
	CHECK(by_modal.at("truck")->owner_group_id == transport_group);
	CHECK(by_modal.at("truck")->owner_reason == "transport_group");
	CHECK(by_modal.at("truck")->id == "F-" + transport_group + "-0");
	CHECK(by_modal.at("ship")->owner_group_id == transport_group);
	CHECK(by_modal.at("ship")->owner_reason == "transport_group");
	CHECK(by_modal.at("ship")->id == "F-" + transport_group + "-1");
	CHECK(by_modal.at("plane")->owner_group_id == transport_group);
	CHECK(by_modal.at("plane")->owner_reason == "transport_group");
	CHECK(by_modal.at("plane")->id == "F-" + transport_group + "-2");

	// Idempotente: repetir a reatribuicao nao muda nada.
	const std::vector<ogs::FleetEntity> after = world.ws.fleet_pools;
	const std::uint64_t digest = ogs::test::digest(world.ws, world.core);
	world.core.reassign_fleet_entity_owners();
	REQUIRE(world.ws.fleet_pools.size() == after.size());
	for (std::size_t index = 0; index < after.size(); ++index) {
		CHECK(same_pool(world.ws.fleet_pools[index], after[index]));
	}
	CHECK(ogs::test::digest(world.ws, world.core) == digest);
}

TEST_CASE("R8.1 QA bloqueio 2: 1 vs 8 threads identicos com fleet_entities ON") {
	const FleetDeterminismRun one = run_pocket_fleet_world(1, 3);
	const FleetDeterminismRun eight = run_pocket_fleet_world(8, 3);
	CHECK(one.day == 3);
	CHECK(eight.day == 3);
	CHECK(one.digest == eight.digest);
	CHECK(one.save_json == eight.save_json);
	REQUIRE(one.pools.size() == eight.pools.size());
	REQUIRE(one.pools.size() == 3);
	for (std::size_t index = 0; index < one.pools.size(); ++index) {
		CHECK(same_pool(one.pools[index], eight.pools[index]));
		CHECK(one.pools[index].owner_group_id
			== eight.pools[index].owner_group_id);
	}
	// O dono preferido (transport) aparece nos dois mundos.
	bool has_transport = false;
	for (const ogs::FleetEntity& entity : one.pools) {
		if (entity.owner_group_id == "AAA_TRANSPORT"
				&& entity.owner_reason == "transport_group") {
			has_transport = true;
		}
	}
	CHECK(has_transport);
}

TEST_CASE("R8.1 QA bloqueio 2: duas execucoes independentes = mesmos donos") {
	// Dois mundos construidos do zero (sem compartilhar estado) = mesma
	// atribuicao de donos, mesmos pools e mesmo save/digest.
	const FleetDeterminismRun first = run_pocket_fleet_world(2, 3);
	const FleetDeterminismRun second = run_pocket_fleet_world(2, 3);
	CHECK(first.digest == second.digest);
	CHECK(first.save_json == second.save_json);
	REQUIRE(first.pools.size() == second.pools.size());
	for (std::size_t index = 0; index < first.pools.size(); ++index) {
		CHECK(same_pool(first.pools[index], second.pools[index]));
	}
}
