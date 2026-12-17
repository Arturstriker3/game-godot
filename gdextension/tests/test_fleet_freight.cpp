// R8.2 etapa 1 - frete pago ao DONO do pool FleetEntity
// (docs/economy/fleet_r8.md secao 5, R8.3; flag `rework.fleet_freight`,
// default OFF, save v52 aditivo).
//
// Casos C++:
//   * OFF: frete segue o caminho R3b (origem), sem chave/folha nova;
//   * ON: comprador paga X, grupo dono recebe exatamente X em ticks (soma
//     zero), selo/contador/status/BoP no dono real, a origem nao recebe;
//   * rateio deterministico entre pools do mesmo modal (maior-resto, ordem
//     por id): mesma entrada -> mesmas partes, soma exata;
//   * nacao sem grupo dono (BTN/CAF/GRD/LAO/SSD e qualquer pool estatal
//     declarado sem grupo): mantem o frete a origem (regra declarada);
//   * receita de frete entra como receita normal do grupo (distribuivel) e
//     flui no fechamento fiscal (dividendos);
//   * save v52 round-trip com ON preserva os contadores `Money`;
//   * sem RNG; 1 vs 8 threads identicos.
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

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

using doctest::Approx;

namespace {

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

void add_transport_groups(ogs::WorldState& ws) {
	// Inseridos fora da ordem de id de proposito: a ordem determinista e' por
	// id dentro da preferencia transport.
	ws.groups.push_back(make_group("G-B-transport", "AAA", "transport"));
	ws.groups.push_back(make_group("G-A-transport", "AAA", "transport"));
}

void setup_fleet_freight(ogs::test::PocketWorld& world) {
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	add_transport_groups(world.ws);
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
}

ogs::Group* find_group(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

ogs::FleetEntity* find_pool(ogs::WorldState& ws, const std::string& modal,
		const std::string& owner_group_id) {
	for (ogs::FleetEntity& entity : ws.fleet_pools) {
		if (entity.nation == "AAA" && entity.modal == modal
				&& entity.owner_group_id == owner_group_id) {
			return &entity;
		}
	}
	return nullptr;
}

std::map<std::string, std::int64_t> run_split_case(bool reverse_insert) {
	ogs::test::PocketWorld world;
	world.ws.external_rework.freight_owner = true;
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.ws.r3.enabled = true;
	world.ws.groups.push_back(make_group("G-T1", "AAA", "transport"));
	world.ws.groups.push_back(make_group("G-T2", "AAA", "transport"));
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
	// Dois pools do MESMO modal (truck) com donos diferentes, pesos 10 e 5.
	ogs::FleetEntity extra;
	extra.id = "F-EXTRA";
	extra.owner_group_id = "G-T2";
	extra.owner_kind = "private";
	extra.owner_reason = "test";
	extra.nation = "AAA";
	extra.base_city = "AGRA";
	extra.modal = "truck";
	extra.cargo_class = "missing";
	extra.vehicles = 5.0;
	extra.health = 1.0;
	if (reverse_insert) {
		world.ws.fleet_pools.insert(world.ws.fleet_pools.begin(), extra);
	} else {
		world.ws.fleet_pools.push_back(extra);
	}
	for (ogs::FleetEntity& entity : world.ws.fleet_pools) {
		if (entity.modal == "truck" && entity.id != "F-EXTRA") {
			entity.vehicles = 10.0;
			entity.health = 1.0;
			entity.busy = 0.0;
		}
	}
	ogs::City& buyer = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];
	const ogs::Money freight = ogs::Money::from_ticks(1000003);
	world.core.settle_freight(buyer, seller, freight);
	std::map<std::string, std::int64_t> out;
	for (const ogs::Group& group : world.ws.groups) {
		if (group.id == "G-T1" || group.id == "G-T2") {
			out[group.id] = group.fleet_freight_total.ticks;
		}
	}
	return out;
}

struct FleetFreightDeterminismRun {
	std::uint64_t digest = 0;
	std::string save_json;
};

FleetFreightDeterminismRun run_fleet_freight_world(int threads, int days) {
	ogs::test::PocketWorld world;
	setup_fleet_freight(world);
	world.core.set_sim_threads(threads);
	for (int day = 0; day < days; ++day) {
		ogs::tick_day(world.ws, world.core);
	}
	FleetFreightDeterminismRun out;
	out.digest = ogs::test::digest(world.ws, world.core);
	out.save_json = ogs::save::dump_json(
		ogs::save::to_value(world.ws, world.core));
	return out;
}

}  // namespace

TEST_CASE("R8.2 etapa 1: OFF mantem o frete a origem (R3b) sem chave nova") {
	ogs::test::PocketWorld world;
	world.ws.external_rework.freight_owner = true;
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = false;
	add_transport_groups(world.ws);
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
	ogs::City& buyer = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];
	const ogs::Money freight = ogs::Money::from_ticks(400007);
	const std::int64_t seller_before = seller.firm_cash.ticks;
	const double seller_rev_before =
		ogs::port_to_double(seller.freight_revenue);
	std::map<std::string, std::int64_t> group_cash_before;
	for (const ogs::Group& group : world.ws.groups) {
		group_cash_before[group.id] = group.cash.ticks;
	}

	world.core.settle_freight(buyer, seller, freight);

	CHECK(seller.firm_cash.ticks == seller_before + freight.ticks);
	CHECK(ogs::port_to_double(seller.freight_revenue)
		== Approx(seller_rev_before + ogs::port_to_double(freight)));
	for (const ogs::Group& group : world.ws.groups) {
		CHECK(group.cash.ticks == group_cash_before[group.id]);
		CHECK(group.fleet_freight_total.ticks == 0);
		CHECK(group.fleet_freight_today.ticks == 0);
	}
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		CHECK(entity.freight_total.ticks == 0);
		CHECK(entity.freight_today.ticks == 0);
	}
	CHECK(world.ws.fleets.at("AAA").freight_total.ticks == 0);
	CHECK(world.ws.fleet_freight_paid_total.ticks == 0);
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	CHECK_FALSE(saved.has("fleet"));
	const ogs::save::Value& groups = saved["groups"];
	for (int index = 0; index < groups.size(); ++index) {
		CHECK_FALSE(groups[index].has("fleet_freight_total"));
	}
	const ogs::save::Value& saved_fleets = saved["fleets"];
	for (int index = 0; index < saved_fleets.size(); ++index) {
		CHECK_FALSE(saved_fleets[index].has("freight_total"));
	}
}

TEST_CASE("R8.2 etapa 1: ON credita o grupo dono do pool, soma-zero em ticks") {
	ogs::test::PocketWorld world;
	setup_fleet_freight(world);
	ogs::City& buyer = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];
	ogs::Group* truck_owner = find_group(world.ws, "G-A-transport");
	ogs::Group* ship_owner = find_group(world.ws, "G-B-transport");
	REQUIRE(truck_owner != nullptr);
	REQUIRE(ship_owner != nullptr);
	REQUIRE(find_pool(world.ws, "truck", "G-A-transport") != nullptr);
	REQUIRE(find_pool(world.ws, "ship", "G-B-transport") != nullptr);
	REQUIRE(truck_owner->cash.ticks == 0);
	REQUIRE(ship_owner->cash.ticks == 0);

	const ogs::Money freight = ogs::Money::from_ticks(400007);
	const std::int64_t money_before = world.core.money_total_ticks();
	// O pagador ja' debitou o MESMO Money (contrato de settle_freight).
	buyer.firm_cash -= freight;
	const std::int64_t seller_before = seller.firm_cash.ticks;
	const ogs::Money seller_rev_before = seller.freight_revenue;
	const std::int64_t budget_before = seller.government_budget.ticks;
	// Bloqueio 1 do QA: o frete do grupo privado paga o imposto corporativo
	// de 10% na fonte (maior-resto em ticks); o liquido fica no grupo.
	const std::vector<ogs::Money> split = ogs::split_largest_remainder(
		freight, {ogs::kCorporateTaxRate, 1.0 - ogs::kCorporateTaxRate});
	const ogs::Money tax_money = split[0];
	const ogs::Money net_money = split[1];
	REQUIRE(tax_money.ticks > 0);
	REQUIRE(tax_money.ticks + net_money.ticks == freight.ticks);

	world.core.settle_freight(buyer, seller, freight);

	// Soma-zero exato: o que saiu do pagador entrou no grupo dono + imposto.
	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(truck_owner->cash.ticks == net_money.ticks);
	CHECK(truck_owner->fleet_freight_total.ticks == freight.ticks);
	CHECK(truck_owner->fleet_freight_today.ticks == freight.ticks);
	CHECK(truck_owner->distributable.ticks == net_money.ticks);
	CHECK(truck_owner->taxes_total
		== Approx(ogs::port_to_double(tax_money)));
	CHECK(seller.government_budget.ticks
		== budget_before + tax_money.ticks);
	CHECK(world.ws.group_flows["AAA"].taxes
		== Approx(ogs::port_to_double(tax_money)));
	CHECK(truck_owner->profit_by_host["AAA"]
		== Approx(ogs::port_to_double(net_money)));
	CHECK(truck_owner->revenue_total
		== Approx(ogs::port_to_double(freight)));
	CHECK(truck_owner->profit_total
		== Approx(ogs::port_to_double(freight)));
	// A origem nao recebe nada e o outro modal (ship) fica intocado.
	CHECK(seller.firm_cash.ticks == seller_before);
	CHECK(seller.freight_revenue.ticks == seller_rev_before.ticks);
	CHECK(ship_owner->cash.ticks == 0);
	CHECK(world.ws.fleet_freight_paid_total.ticks == freight.ticks);
	CHECK(world.ws.fleets.at("AAA").freight_total.ticks == freight.ticks);
	CHECK(world.ws.fleets.at("AAA").freight_today.ticks == freight.ticks);
	const ogs::FleetEntity* truck_pool =
		find_pool(world.ws, "truck", "G-A-transport");
	REQUIRE(truck_pool != nullptr);
	CHECK(truck_pool->freight_total.ticks == freight.ticks);
	CHECK(truck_pool->freight_today.ticks == freight.ticks);
	// r3 aponta para a cidade-base do dono (nao a cidade vendedora).
	CHECK(world.ws.r3.freight_owner_city["AAA|AGRA"]
		== Approx(ogs::port_to_double(freight)));
	CHECK(world.ws.r3.freight_route["AAA>AAA"]
		== Approx(ogs::port_to_double(freight)));
}

TEST_CASE("R8.2 etapa 1: rateio deterministico entre pools do mesmo modal") {
	const std::map<std::string, std::int64_t> first = run_split_case(false);
	const std::map<std::string, std::int64_t> second = run_split_case(true);
	CHECK(first == second);
	const std::vector<ogs::Money> expected = ogs::split_largest_remainder(
		ogs::Money::from_ticks(1000003), {5.0, 10.0});
	// Ordem por id: "F-EXTRA" (G-T2, 5 veiculos) vem antes do pool transport
	// G-T1 (10 veiculos).
	CHECK(first.at("G-T2") == expected[0].ticks);
	CHECK(first.at("G-T1") == expected[1].ticks);
	CHECK(first.at("G-T1") + first.at("G-T2") == 1000003);
	// Repeticao: mesma entrada -> mesmas partes.
	for (int repeat = 0; repeat < 20; ++repeat) {
		CHECK(run_split_case(repeat % 2 == 0) == first);
	}
}

TEST_CASE("R8.2 etapa 1: nacao sem grupo dono mantem frete a origem") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.ws.groups.clear();
	world.core.rebuild_indexes(true);
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);
	for (const ogs::FleetEntity& entity : world.ws.fleet_pools) {
		CHECK(entity.owner_group_id.empty());
		CHECK(entity.owner_kind == "state");
		CHECK(entity.owner_reason == "no_existing_group");
	}
	ogs::City& buyer = world.city("DEST");
	ogs::City& seller = world.city("ORIG");
	const ogs::Money freight = ogs::Money::from_ticks(400007);
	const std::int64_t money_before = world.core.money_total_ticks();
	buyer.firm_cash -= freight;
	const std::int64_t seller_before = seller.firm_cash.ticks;

	world.core.settle_freight(buyer, seller, freight);

	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(seller.firm_cash.ticks == seller_before + freight.ticks);
	CHECK(seller.freight_revenue.ticks == freight.ticks);
	CHECK(world.ws.fleet_freight_paid_total.ticks == 0);
	CHECK(world.ws.fleets.at("AAA").freight_total.ticks == 0);
	CHECK(world.ws.r3.freight_owner_city["AAA|ORIG"]
		== Approx(ogs::port_to_double(freight)));
}

TEST_CASE("R8.2 etapa 1: receita de frete do grupo flui no fechamento fiscal") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.ws.external_rework.freight_owner = true;
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);
	ogs::Group* owner = find_group(world.ws, "AAA_FIRMS");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::Money{};
	owner->distributable = ogs::Money{};
	owner->revenue_total = 0.0;
	owner->profit_total = 0.0;
	owner->dividends_total = 0.0;
	ogs::City& buyer = world.city("DEST");
	ogs::City& seller = world.city("ORIG");
	const ogs::Money freight = ogs::port_to_money(100000.0);
	const std::vector<ogs::Money> split = ogs::split_largest_remainder(
		freight, {ogs::kCorporateTaxRate, 1.0 - ogs::kCorporateTaxRate});
	const ogs::Money net_money = split[1];
	const std::int64_t money_before = world.core.money_total_ticks();
	buyer.firm_cash -= freight;
	world.core.settle_freight(buyer, seller, freight);
	CHECK(world.core.money_total_ticks() == money_before);
	REQUIRE(owner->distributable.ticks == net_money.ticks);
	REQUIRE(owner->cash.ticks == net_money.ticks);
	CHECK(owner->taxes_total > 0.0);

	world.core.phase_fiscal();

	CHECK(owner->dividends_total > 0.0);
	CHECK(owner->cash.ticks < net_money.ticks);
	CHECK(owner->distributable.ticks < net_money.ticks);
	CHECK(world.core.money_total_ticks() == money_before);
}

TEST_CASE("R8.2 fecho QA: grupo estatal roteia o frete ao orcamento do anfitriao") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.ws.external_rework.freight_owner = true;
	world.ws.fleet_entities = true;
	world.ws.fleet_freight = true;
	world.core.rebuild_indexes(true);
	world.core.init_fleet_entities();
	REQUIRE(world.ws.fleet_pools.size() == 3);
	ogs::Group* owner = find_group(world.ws, "AAA_FIRMS");
	REQUIRE(owner != nullptr);
	owner->state_owned = true;
	owner->cash = ogs::Money{};
	owner->distributable = ogs::Money{};
	owner->taxes_total = 0.0;
	owner->revenue_total = 0.0;
	owner->profit_total = 0.0;
	owner->dividends_total = 0.0;
	ogs::City& buyer = world.city("DEST");
	ogs::City& seller = world.city("ORIG");
	const ogs::Money freight = ogs::port_to_money(100000.0);
	const std::int64_t money_before = world.core.money_total_ticks();
	const std::int64_t budget_before = seller.government_budget.ticks;
	buyer.firm_cash -= freight;
	world.core.settle_freight(buyer, seller, freight);
	CHECK(world.core.money_total_ticks() == money_before);
	// Estatal: nada fica no caixa/dividendavel do grupo; o orcamento do
	// anfitriao recebe o valor cheio, como `route_group_profit` state_owned.
	CHECK(owner->cash.ticks == 0);
	CHECK(owner->distributable.ticks == 0);
	CHECK(owner->taxes_total == 0.0);
	CHECK(seller.government_budget.ticks
		== budget_before + freight.ticks);
	CHECK(owner->fleet_freight_total.ticks == freight.ticks);
	CHECK(world.ws.fleet_freight_paid_total.ticks == freight.ticks);
	CHECK(owner->revenue_total == Approx(ogs::port_to_double(freight)));
	CHECK(owner->profit_total == Approx(ogs::port_to_double(freight)));

	world.core.phase_fiscal();

	CHECK(owner->dividends_total == 0.0);
	CHECK(owner->cash.ticks == 0);
	CHECK(world.core.money_total_ticks() == money_before);
}

TEST_CASE("R8.2 etapa 1: save v52 round-trip preserva os contadores em ticks") {
	ogs::test::PocketWorld source;
	setup_fleet_freight(source);
	REQUIRE(ogs::kSaveVersion == 55);
	ogs::City& buyer = source.ws.cities[0];
	ogs::City& seller = source.ws.cities[1];
	buyer.firm_cash = ogs::port_to_money(1000.0);
	const ogs::Money freight = ogs::Money::from_ticks(400007);
	buyer.firm_cash -= freight;
	source.core.settle_freight(buyer, seller, freight);
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved.has("fleet"));
	CHECK(saved["fleet"].has("freight_paid_total"));
	CHECK(static_cast<long long>(saved["fleet"]["freight_paid_total"])
		== 400007);
	const std::string before = ogs::save::dump_json(saved);

	ogs::test::PocketWorld target;
	target.ws.external_rework.freight_owner = true;
	target.ws.fleet_entities = true;
	target.ws.fleet_freight = true;
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CAPTURE(ogs::save::money_load_diagnostics().code);
	CAPTURE(ogs::save::money_load_diagnostics().path);
	CAPTURE(ogs::save::money_load_diagnostics().detail);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	CHECK(target.ws.fleet_freight_paid_total.ticks == 400007);
	CHECK(target.ws.fleets.at("AAA").freight_total.ticks == 400007);
	REQUIRE(target.ws.fleet_pools.size() == source.ws.fleet_pools.size());
	const ogs::Group* restored_group = find_group(target.ws, "G-A-transport");
	REQUIRE(restored_group != nullptr);
	CHECK(restored_group->fleet_freight_total.ticks == 400007);
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	CHECK(ogs::save::dump_json(after) == before);
}

TEST_CASE("R8.2 etapa 1: 1 vs 8 threads identicos com fleet_freight ON") {
	const FleetFreightDeterminismRun one =
		run_fleet_freight_world(1, 2);
	const FleetFreightDeterminismRun eight =
		run_fleet_freight_world(8, 2);
	CHECK(one.digest == eight.digest);
	CHECK(one.save_json == eight.save_json);
}
