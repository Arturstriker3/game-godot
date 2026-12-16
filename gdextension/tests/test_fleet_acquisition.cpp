// R8.3 etapa 1 - aquisicao a vista e baixa (desgaste) de veiculos pelo grupo
// dono do pool FleetEntity (docs/economy/fleet_r8.md; numeracao da instrucao,
// escopo R8.2 do doc; flag `rework.fleet_acquisition`, default OFF, exige
// fleet_entities+fleet_freight, save v53 aditivo).
//
// Casos C++:
//   * OFF inerte: sem compra pelo grupo, sem folha/campo novo no save;
//   * ON compra exata: grupo paga -> vendedor (soma-zero em ticks), estoque
//     sai do vendedor e o veiculo entra no pool/frota; contadores capex;
//   * recusa sem caixa e recusa sem estoque: nada muda;
//   * desgaste/baixa reusa atrito/health legado, espelha no pool e nao move
//     dinheiro;
//   * determinismo (duas execucoes independentes = mesmo save/digest);
//   * save v53 round-trip preserva contadores e estado; OFF sem chaves novas.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/money.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_day.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdint>
#include <string>

using doctest::Approx;

namespace {

ogs::Group* find_group(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

ogs::FleetEntity* find_pool(ogs::WorldState& ws, const std::string& modal) {
	for (ogs::FleetEntity& entity : ws.fleet_pools) {
		if (entity.nation == "AAA" && entity.modal == modal) {
			return &entity;
		}
	}
	return nullptr;
}

void setup_fleet_acquisition(ogs::test::BlockWorld& world,
		double group_cash_units = 1000000.0) {
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.ws.fleet_acquisition = true;
	world.core.rebuild_indexes(true);
	if (ogs::Group* group = find_group(world.ws, "G-TRANSPORT")) {
		group->cash = ogs::port_to_money(group_cash_units);
	}
	world.core.init_fleet_entities();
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

struct AcquisitionRun {
	std::uint64_t digest = 0;
	std::string save_json;
};

AcquisitionRun run_acquisition_world() {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world);
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	fleet.target_ships = fleet.ships + 3.0;
	world.core.phase_fleet();
	AcquisitionRun out;
	out.digest = ogs::test::digest(world.ws, world.core);
	out.save_json = ogs::save::dump_json(
		ogs::save::to_value(world.ws, world.core));
	return out;
}

}  // namespace

TEST_CASE("R8.3 etapa 1: OFF e' inerte (sem compra do grupo, sem folha nova)") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.ws.fleet_acquisition = false;
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	const std::int64_t group_cash_before = group->cash.ticks;
	const double fleet_trucks_before = fleet.trucks;
	const double stock_before =
		world.city("AGRA").markets[world.product("truck")].stock;
	const std::int64_t money_before = world.core.money_total_ticks();

	world.core.phase_fleet();
	world.core.fleet_acquisition_step();

	CHECK(group->cash.ticks == group_cash_before);
	CHECK(group->fleet_capex_total.ticks == 0);
	CHECK(fleet.trucks == Approx(fleet_trucks_before));
	CHECK(fleet.capex_total.ticks == 0);
	CHECK(world.city("AGRA").markets[world.product("truck")].stock
		== Approx(stock_before));
	CHECK(world.core.money_total_ticks() == money_before);
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	const ogs::save::Value& groups = saved["groups"];
	for (int index = 0; index < groups.size(); ++index) {
		CHECK_FALSE(groups[index].has("fleet_capex_total"));
	}
	const ogs::save::Value& saved_fleets = saved["fleets"];
	for (int index = 0; index < saved_fleets.size(); ++index) {
		CHECK_FALSE(saved_fleets[index].has("capex_total"));
	}
}

TEST_CASE("R8.3 etapa 1: compra a vista conserva em ticks (grupo -> vendedor)") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world);
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	ogs::FleetEntity* pool = find_pool(world.ws, "truck");
	REQUIRE(group != nullptr);
	REQUIRE(pool != nullptr);
	const int truck = world.product("truck");
	ogs::City& agra = world.city("AGRA");
	ogs::City& portus = world.city("PORTUS");
	const std::int64_t money_before = world.core.money_total_ticks();
	const std::int64_t group_cash_before = group->cash.ticks;
	const std::int64_t agra_firm_before = agra.firm_cash.ticks;
	const double agra_stock_before = agra.markets[truck].stock;
	const double portus_stock_before = portus.markets[truck].stock;
	const double fleet_trucks_before = fleet.trucks;

	world.core.phase_fleet();

	// 2 caminhoes a 100 un (AGRA e' o vendedor mais barato); PORTUS (120)
	// nao e' tocado.
	const ogs::Money expected = ogs::port_to_money(2.0 * 100.0);
	CHECK(fleet.trucks == Approx(fleet_trucks_before + 2.0));
	CHECK(pool->vehicles == Approx(12.0));
	CHECK(fleet.vehicles_bought_total == Approx(2.0));
	CHECK(agra.markets[truck].stock == Approx(agra_stock_before - 2.0));
	CHECK(portus.markets[truck].stock == Approx(portus_stock_before));
	CHECK(group->cash.ticks == group_cash_before - expected.ticks);
	CHECK(agra.firm_cash.ticks == agra_firm_before + expected.ticks);
	CHECK(agra.revenue_by_product[truck].ticks == expected.ticks);
	CHECK(group->fleet_capex_total.ticks == expected.ticks);
	CHECK(fleet.capex_total.ticks == expected.ticks);
	CHECK(world.core.money_total_ticks() == money_before);

	// Repetir no mesmo dia nao recompra (capacidade ja' alcancou o alvo).
	world.core.phase_fleet();
	CHECK(fleet.trucks == Approx(fleet_trucks_before + 2.0));
	CHECK(group->cash.ticks == group_cash_before - expected.ticks);
}

TEST_CASE("R8.3 etapa 1: teto diario por pool limita a compra") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world);
	world.ws.day = 1;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 10.0;
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	const int truck = world.product("truck");
	const double stock_before = world.city("AGRA").markets[truck].stock;

	world.core.phase_fleet();
	CHECK(fleet.trucks == Approx(14.0));
	CHECK(find_pool(world.ws, "truck")->vehicles == Approx(14.0));
	CHECK(world.city("AGRA").markets[truck].stock
		== Approx(stock_before - 4.0));
	CHECK(group->fleet_capex_total.ticks
		== ogs::port_to_money(4.0 * 100.0).ticks);

	world.ws.day = 2;
	world.core.phase_fleet();
	CHECK(fleet.trucks == Approx(18.0));
	CHECK(group->fleet_capex_total.ticks
		== ogs::port_to_money(8.0 * 100.0).ticks);
}

TEST_CASE("R8.3 etapa 1: recusa sem caixa e sem estoque nao move nada") {
	// 1) Grupo sem caixa: nenhuma compra, nenhum dinheiro, nenhum contador.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		setup_fleet_acquisition(world, 0.0);
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 2.0;
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		const std::int64_t group_cash_before = group->cash.ticks;
		const double stock_before =
			world.city("AGRA").markets[world.product("truck")].stock;
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		CHECK(group->cash.ticks == group_cash_before);
		CHECK(group->cash.ticks == 0);
		CHECK(group->fleet_capex_total.ticks == 0);
		CHECK(fleet.trucks == Approx(10.0));
		CHECK(fleet.capex_total.ticks == 0);
		CHECK(find_pool(world.ws, "truck")->vehicles == Approx(10.0));
		CHECK(world.city("AGRA").markets[world.product("truck")].stock
			== Approx(stock_before));
		CHECK(world.core.money_total_ticks() == money_before);
	}
	// 2) Estoque zero nos vendedores: o veiculo tem de existir no mercado.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		const int truck = world.product("truck");
		world.city("AGRA").markets[truck].stock = 0.0;
		world.city("PORTUS").markets[truck].stock = 0.0;
		setup_fleet_acquisition(world);
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 2.0;
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		const std::int64_t group_cash_before = group->cash.ticks;
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		CHECK(group->cash.ticks == group_cash_before);
		CHECK(group->fleet_capex_total.ticks == 0);
		CHECK(fleet.trucks == Approx(10.0));
		CHECK(fleet.capex_total.ticks == 0);
		CHECK(world.city("AGRA").markets[truck].stock == Approx(0.0));
		CHECK(world.core.money_total_ticks() == money_before);
	}
}

TEST_CASE("R8.3 etapa 1: desgaste/baixa conserva (veiculo some, dinheiro nao)") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world, 0.0);
	world.ws.day = 30;
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	// Sem compra de combustivel no mes (estoques acima do alvo), sem pecas
	// (health cai) e sem caixa do grupo (acquisition nao repoe).
	fleet.diesel = fleet.diesel_target + 1000.0;
	fleet.jet_fuel = fleet.jet_target + 1000.0;
	fleet.spare_parts = 0.0;
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	const std::int64_t money_before = world.core.money_total_ticks();
	const std::int64_t group_cash_before = group->cash.ticks;
	const double trucks_before = fleet.trucks;
	const double ships_before = fleet.ships;
	const double planes_before = fleet.planes;
	const double keep = 1.0 - ogs::kFleetAttritionMonth;

	world.core.phase_fleet();

	CHECK(fleet.trucks == Approx(trucks_before * keep));
	CHECK(fleet.ships == Approx(ships_before * keep));
	CHECK(fleet.planes == Approx(planes_before * keep));
	CHECK(fleet.health[0] == Approx(1.0 - ogs::kFleetHealthLossMonth));
	CHECK(find_pool(world.ws, "truck")->vehicles
		== Approx(trucks_before * keep));
	CHECK(find_pool(world.ws, "truck")->health
		== Approx(1.0 - ogs::kFleetHealthLossMonth));
	CHECK(group->cash.ticks == group_cash_before);
	CHECK(group->fleet_capex_total.ticks == 0);
	CHECK(world.core.money_total_ticks() == money_before);
}

TEST_CASE("R8.3 etapa 1: determinismo entre execucoes independentes") {
	const AcquisitionRun first = run_acquisition_world();
	const AcquisitionRun second = run_acquisition_world();
	CHECK(first.digest == second.digest);
	CHECK(first.save_json == second.save_json);
}

TEST_CASE("R8.3 etapa 1: save v54 round-trip preserva contadores e estado") {
	ogs::test::BlockWorld source("fleet_acquisition.json");
	setup_fleet_acquisition(source);
	source.ws.day = 1;
	ogs::Fleet& fleet = source.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 2.0;
	source.core.phase_fleet();
	// A fixture sintetica nao traz dado regional; o load legado semeia
	// `region.strata` quando o marcador esta false (migracao pre-existente).
	// Marca o estado como pronto para o round-trip medir so o save v53.
	for (ogs::City& city : source.ws.cities) {
		city.region.strata_ready = true;
	}
	REQUIRE(ogs::kSaveVersion == 54);
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved["groups"].size() > 0);
	CHECK(saved["groups"][0].has("fleet_capex_total"));
	CHECK(saved["groups"][0].has("fleet_capex_reserve"));
	REQUIRE(saved["fleets"].size() > 0);
	CHECK(saved["fleets"][0].has("capex_total"));
	REQUIRE(saved["fleet_entities"].size() > 0);
	CHECK(saved["fleet_entities"][0].has("month_baixas"));
	const std::string before = ogs::save::dump_json(saved);

	ogs::test::BlockWorld target("fleet_acquisition.json");
	setup_fleet_acquisition(target);
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CAPTURE(ogs::save::money_load_diagnostics().code);
	CAPTURE(ogs::save::money_load_diagnostics().path);
	CAPTURE(ogs::save::money_load_diagnostics().detail);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	ogs::Group* restored_group = find_group(target.ws, "G-TRANSPORT");
	REQUIRE(restored_group != nullptr);
	CHECK(restored_group->cash.ticks
		== find_group(source.ws, "G-TRANSPORT")->cash.ticks);
	CHECK(restored_group->fleet_capex_total.ticks
		== find_group(source.ws, "G-TRANSPORT")->fleet_capex_total.ticks);
	CHECK(restored_group->fleet_capex_total.ticks
		== ogs::port_to_money(200.0).ticks);
	CHECK(target.ws.fleets.at("AAA").capex_total.ticks
		== source.ws.fleets.at("AAA").capex_total.ticks);
	CHECK(target.ws.fleets.at("AAA").trucks
		== Approx(source.ws.fleets.at("AAA").trucks));
	ogs::FleetEntity* restored_pool = find_pool(target.ws, "truck");
	REQUIRE(restored_pool != nullptr);
	CHECK(restored_pool->vehicles
		== Approx(find_pool(source.ws, "truck")->vehicles));
	const int truck = target.product("truck");
	CHECK(target.city("AGRA").markets[truck].stock
		== Approx(source.city("AGRA").markets[truck].stock));
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	const std::string after_json = ogs::save::dump_json(after);
	CAPTURE(first_difference(before, after_json));
	CHECK(after_json == before);
}

namespace {

// R8.4 etapa 1: prepara o fechamento mensal da fixture (dia 30, grupo dono
// com 10 caminhoes, 2 navios e 1 aviao; atrito de 0,2%/mes).
void prepare_monthly_group(ogs::test::BlockWorld& world,
		double profit_total_units, double distributable_units) {
	setup_fleet_acquisition(world, 1000000.0);
	world.ws.day = 30;
	world.core.phase_fleet();
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	group->cash = ogs::port_to_money(1000000.0);
	group->distributable = ogs::port_to_money(distributable_units);
	group->profit_total = profit_total_units;
	group->fleet_month_profit_base = 0.0;
	group->dividends_total = 0.0;
}

double expected_monthly_fleet_need(ogs::test::BlockWorld& world) {
	const double anchor_truck =
		world.core.fleet_vehicle_anchor_price("AAA", 0);
	const double anchor_ship =
		world.core.fleet_vehicle_anchor_price("AAA", 1);
	const double anchor_plane =
		world.core.fleet_vehicle_anchor_price("AAA", 2);
	return (10.0 * ogs::kFleetAttritionMonth) * anchor_truck
		+ (2.0 * ogs::kFleetAttritionMonth) * anchor_ship
		+ (1.0 * ogs::kFleetAttritionMonth) * anchor_plane;
}

}  // namespace

TEST_CASE("R8.4 etapa 1: reserva = baixas x preco-ancora com teto e dividendo reduzido exatamente") {
	// 1) Sem teto de lucro: reserva = baixas do mes x preco-ancora por modal.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		prepare_monthly_group(world, 1000.0, 1000.0);
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		const double need = expected_monthly_fleet_need(world);
		CHECK(need == Approx(34.0));
		const ogs::Money expected_reserve =
			ogs::port_to_money_floor(need);
		const std::int64_t money_before =
			world.core.money_total_ticks();
		const std::int64_t cash_before = group->cash.ticks;

		world.core.phase_fiscal();

		CHECK(group->fleet_capex_reserve.ticks
			== expected_reserve.ticks);
		// Dividendo de 80% de 1000 = 800; reduzido EXATAMENTE pela reserva.
		CHECK(group->dividends_total == Approx(800.0
			- ogs::port_to_double(expected_reserve)));
		CHECK(group->cash.ticks == cash_before
			- ogs::port_to_money_bounded(800.0
				- ogs::port_to_double(expected_reserve),
				ogs::port_to_double(group->cash)).ticks);
		// Lucro distribuivel segue o lucro APOS a reserva: 1000 - 34 - 766.
		CHECK(ogs::port_to_double(group->distributable)
			== Approx(200.0));
		CHECK(world.core.money_total_ticks() == money_before);
	}
	// 2) Teto kFleetCapexReserveShareMax (20%) do lucro do mes.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		prepare_monthly_group(world, 100.0, 100.0);
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		const ogs::Money expected_reserve = ogs::port_to_money_floor(
			100.0 * ogs::kFleetCapexReserveShareMax);
		REQUIRE(expected_reserve.ticks
			== ogs::port_to_money(20.0).ticks);
		const std::int64_t money_before =
			world.core.money_total_ticks();

		world.core.phase_fiscal();

		CHECK(group->fleet_capex_reserve.ticks
			== expected_reserve.ticks);
		// Dividendo cheio seria 80; retido o teto de 20 -> pago 60.
		CHECK(group->dividends_total == Approx(60.0));
		CHECK(ogs::port_to_double(group->distributable)
			== Approx(20.0));
		CHECK(world.core.money_total_ticks() == money_before);
	}
}

TEST_CASE("R8.4 etapa 1: OFF e' inerte na reserva mensal e no save") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world, 1000000.0);
	world.ws.fleet_acquisition = false;
	world.ws.day = 30;
	world.core.phase_fleet();
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	group->cash = ogs::port_to_money(1000000.0);
	group->distributable = ogs::port_to_money(1000.0);
	group->profit_total = 1000.0;
	group->fleet_month_profit_base = 0.0;
	group->dividends_total = 0.0;
	const std::int64_t money_before = world.core.money_total_ticks();

	world.core.phase_fiscal();

	CHECK(group->fleet_capex_reserve.ticks == 0);
	CHECK(group->dividends_total == Approx(800.0));
	CHECK(world.core.money_total_ticks() == money_before);
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	const ogs::save::Value& groups = saved["groups"];
	for (int index = 0; index < groups.size(); ++index) {
		CHECK_FALSE(groups[index].has("fleet_capex_reserve"));
		CHECK_FALSE(groups[index].has("fleet_month_profit_base"));
	}
	const ogs::save::Value& pools = saved["fleet_entities"];
	for (int index = 0; index < pools.size(); ++index) {
		CHECK_FALSE(pools[index].has("month_baixas"));
	}
}

TEST_CASE("R8.4 etapa 1: compra consome a reserva primeiro e depois o caixa livre") {
	// Reserva maior que o gasto: todo o capex sai da reserva.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		setup_fleet_acquisition(world, 1000.0);
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 1.0;
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		group->fleet_capex_reserve = ogs::port_to_money(500.0);
		const ogs::Money spent = ogs::port_to_money(100.0);
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		CHECK(fleet.trucks == Approx(11.0));
		CHECK(group->cash.ticks
			== ogs::port_to_money(1000.0).ticks - spent.ticks);
		CHECK(group->fleet_capex_reserve.ticks
			== ogs::port_to_money(400.0).ticks);
		// Caixa livre (cash - reserva) intacto: 500 antes, 500 depois.
		CHECK(group->cash.ticks - group->fleet_capex_reserve.ticks
			== ogs::port_to_money(500.0).ticks);
		CHECK(group->fleet_capex_total.ticks == spent.ticks);
		CHECK(world.core.money_total_ticks() == money_before);
	}
	// Reserva menor que o gasto: consome a reserva e o resto do caixa livre.
	{
		ogs::test::BlockWorld world("fleet_acquisition.json");
		setup_fleet_acquisition(world, 1000.0);
		world.ws.day = 1;
		ogs::Fleet& fleet = world.ws.fleets.at("AAA");
		fleet.target_trucks = fleet.trucks + 1.0;
		ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
		REQUIRE(group != nullptr);
		group->fleet_capex_reserve = ogs::port_to_money(50.0);
		const ogs::Money spent = ogs::port_to_money(100.0);
		const std::int64_t money_before = world.core.money_total_ticks();

		world.core.phase_fleet();

		CHECK(fleet.trucks == Approx(11.0));
		CHECK(group->cash.ticks
			== ogs::port_to_money(1000.0).ticks - spent.ticks);
		CHECK(group->fleet_capex_reserve.ticks == 0);
		CHECK(group->fleet_capex_total.ticks == spent.ticks);
		CHECK(world.core.money_total_ticks() == money_before);
	}
}

TEST_CASE("R8.4 etapa 1: destino da reserva na estatizacao/morte do grupo") {
	ogs::test::BlockWorld world("fleet_acquisition.json");
	setup_fleet_acquisition(world, 1000.0);
	world.ws.day = 30;
	ogs::Group* group = find_group(world.ws, "G-TRANSPORT");
	REQUIRE(group != nullptr);
	ogs::FleetEntity* pool = find_pool(world.ws, "truck");
	REQUIRE(pool != nullptr);
	group->cash = ogs::port_to_money(1000.0);
	group->distributable = ogs::port_to_money(1000.0);
	group->profit_total = 1000.0;
	group->fleet_capex_reserve = ogs::port_to_money(300.0);
	// Estatizacao (nao existe remocao de Group no nucleo): reserva e' designacao
	// dentro de group.cash e fica com o proprio grupo; estado nao paga dividendo
	// nem acumula reserva nova.
	group->state_owned = true;
	pool->month_baixas = 1.0;
	const std::int64_t money_before = world.core.money_total_ticks();
	const std::int64_t reserve_before = group->fleet_capex_reserve.ticks;
	const std::int64_t cash_before = group->cash.ticks;

	world.core.phase_fiscal();

	CHECK(group->fleet_capex_reserve.ticks == reserve_before);
	CHECK(group->cash.ticks == cash_before);
	CHECK(group->dividends_total == 0.0);
	CHECK(world.core.money_total_ticks() == money_before);
	// Nao existe credito de reserva a terceiro no save de mundo sem o grupo:
	// pool orfao (dono inexistente) nao gasta reserva de ninguem (I6).
	const std::string saved_owner = pool->owner_group_id;
	pool->owner_group_id = "G-NAO-EXISTE";
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.target_trucks = fleet.trucks + 1.0;
	const std::int64_t cash_after_state = group->cash.ticks;
	const std::int64_t reserve_after_state =
		group->fleet_capex_reserve.ticks;
	world.core.fleet_acquisition_step();
	CHECK(group->cash.ticks == cash_after_state);
	CHECK(group->fleet_capex_reserve.ticks == reserve_after_state);
	CHECK(world.core.money_total_ticks() == money_before);
	pool->owner_group_id = saved_owner;
}

TEST_CASE("R8.4 etapa 1: save v54 round-trip preserva reserva, base do lucro e baixas do mes") {
	ogs::test::BlockWorld source("fleet_acquisition.json");
	prepare_monthly_group(source, 1000.0, 1000.0);
	ogs::FleetEntity* source_pool = find_pool(source.ws, "truck");
	REQUIRE(source_pool != nullptr);
	const std::int64_t monthly_baixas_before_ticks =
		source_pool->month_baixas > 0.0 ? 1 : 0;
	REQUIRE(monthly_baixas_before_ticks == 1);
	source.core.phase_fiscal();
	ogs::Group* source_group = find_group(source.ws, "G-TRANSPORT");
	REQUIRE(source_group != nullptr);
	REQUIRE(source_group->fleet_capex_reserve.ticks > 0);
	// Mantem um contador mensal nao zerado para o round-trip.
	source_pool->month_baixas = 0.75;
	for (ogs::City& city : source.ws.cities) {
		city.region.strata_ready = true;
	}
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(ogs::kSaveVersion == 54);
	REQUIRE(saved["groups"].size() > 0);
	CHECK(saved["groups"][0].has("fleet_capex_reserve"));
	CHECK(saved["groups"][0].has("fleet_month_profit_base"));
	const std::string before = ogs::save::dump_json(saved);

	ogs::test::BlockWorld target("fleet_acquisition.json");
	setup_fleet_acquisition(target);
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CAPTURE(ogs::save::money_load_diagnostics().code);
	CAPTURE(ogs::save::money_load_diagnostics().path);
	CAPTURE(ogs::save::money_load_diagnostics().detail);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	ogs::Group* restored_group = find_group(target.ws, "G-TRANSPORT");
	REQUIRE(restored_group != nullptr);
	CHECK(restored_group->fleet_capex_reserve.ticks
		== source_group->fleet_capex_reserve.ticks);
	CHECK(restored_group->fleet_month_profit_base
		== Approx(source_group->fleet_month_profit_base));
	ogs::FleetEntity* restored_pool = find_pool(target.ws, "truck");
	REQUIRE(restored_pool != nullptr);
	CHECK(restored_pool->month_baixas == Approx(0.75));
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	const std::string after_json = ogs::save::dump_json(after);
	CAPTURE(first_difference(before, after_json));
	CHECK(after_json == before);
}
