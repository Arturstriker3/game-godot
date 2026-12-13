// R3e - save v45 (agora v47 com o R5a e o D-MEM): BoP/fx_private + anel do
// MA30 do preco mundial. O bump v45 -> v46 e' ADITIVO (bloco `pop.cohorts`);
// casos continuam valendo byte a byte quando `rework.people.cohorts` esta'
// OFF, que e' o default compilado.
//
// Casos:
//   a) save com as flags OFF nao ganha as chaves `bop`/`world_price` (o
//      mundo/arquivo continua o do v44) nem `cohorts`;
//   b) um save v44 carrega limpo: bop/fx_private vazios, world_price vazio,
//      sem semear nada para tras;
//   c) round-trip com BoP e preco mundial ligados devolve o MESMO documento
//      (ordem de chaves e tipos preservados).
//   d) save sem `bop` carregado com a flag ON nao semeia BoP.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <string>

namespace {

void enable_bop(ogs::WorldState& ws) {
	ws.external_rework.bop = true;
	ws.bop.enabled = true;
}

void enable_world_price(ogs::WorldState& ws) {
	ws.external_rework.world_trade = true;
	ws.world_price.ensure(ws.products);
}

} // namespace

TEST_CASE("R3e: save OFF sem as flags nao grava bop/world_price nem cohorts") {
	ogs::test::PocketWorld world;
	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	CHECK(int(saved["version"]) == ogs::kSaveVersion);
	CHECK_FALSE(saved.has("bop"));
	CHECK_FALSE(saved.has("world_price"));
	CHECK_FALSE(saved["cities"][0]["pop"].has("cohorts"));
}

TEST_CASE("R3e: save v44 carrega limpo (migracao sem semear)") {
	ogs::test::PocketWorld source;
	ogs::save::Value saved = ogs::save::to_value(source.ws, source.core);
	// Fixture v44: o arquivo antigo nao tinha os blocos novos.
	saved["version"] = 44;
	REQUIRE_FALSE(saved.has("bop"));
	REQUIRE_FALSE(saved.has("world_price"));
	ogs::test::PocketWorld target;
	enable_bop(target.ws);
	enable_world_price(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.active);
	CHECK(target.ws.bop.enabled);
	CHECK(target.ws.bop.ca.empty());
	CHECK(target.ws.bop.fx_private.empty());
	CHECK(target.ws.world_price.ring.empty());
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	CHECK(int(after["version"]) == ogs::kSaveVersion);
}

TEST_CASE("R3e: save sem bop carregado com flag ON nao semeia BoP") {
	ogs::test::PocketWorld source;  // flags OFF: o documento nao tem `bop`
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE_FALSE(saved.has("bop"));
	ogs::test::PocketWorld target;
	enable_bop(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.active);
	CHECK(target.ws.bop.enabled);
	CHECK(target.ws.bop.ca.empty());
	CHECK(target.ws.bop.ka.empty());
	CHECK(target.ws.bop.settlement.empty());
	CHECK(target.ws.bop.fx_private.empty());
	CHECK(target.ws.bop.violations == 0);
}

TEST_CASE("R3e: round-trip v45 preserva BoP/fx_private e o anel MA30") {
	ogs::test::PocketWorld source;
	enable_bop(source.ws);
	enable_world_price(source.ws);
	ogs::WorldState& ws = source.ws;
	ws.bop.ca["AAA"] = 123.5;
	ws.bop.ka["AAA"] = -23.5;
	ws.bop.dr["AAA"] = 7.0;
	ws.bop.df["AAA"] = -100.0;
	ws.bop.ca_day["AAA"] = 12.0;
	ws.bop.fx_private["AAA"] = 7.0;
	ws.bop.flow_day["subsistence_transfer"] = -100.0;
	ws.bop.settlement["AAA"] = -123.5;
	ws.bop.settlement_day["AAA"] = -12.0;
	ws.bop.fx_private_shortfall["AAA"] = 1.5;
	ws.bop.identity_residual = 0.0000001;
	ws.bop.max_abs_residual = 0.0000001;
	ws.bop.max_abs_nation_residual = 0.0000002;
	ws.bop.nation_violations = 0;
	ws.bop.reserves_financing_day = 7.0;
	ws.bop.day = 3;
	ws.bop.closed_day = 3;
	// Anel do preco mundial: 2 produtos com dois dias cada.
	ws.world_price.day_value[0] = 11.0;
	ws.world_price.day_volume[0] = 2.0;
	ws.world_price.day_txns[0] = 4;
	ws.world_price.day_units[0] = {5.0, 6.0};
	ws.world_price.last_supplier["AAA|wheat"] = "BBB";
	ogs::WorldPrice::SupplierEntry history;
	history.day = 3;
	history.seller = "BBB";
	ws.world_price.supplier_history["AAA|wheat"].push_back(history);
	ogs::WorldPrice::Day day;
	day.day = 2;
	day.has_data = true;
	day.value = 10.0;
	day.volume = 2.0;
	day.unit = 5.0;
	day.p10 = 4.5;
	day.p90 = 5.5;
	day.unserved = 0.5;
	day.txns = 3;
	ws.world_price.ring[0].push_back(day);
	ws.world_price.yoy_start_day[0] = 2;
	ws.world_price.yoy_start_ma30[0] = 5.0;
	const ogs::save::Value saved =
		ogs::save::to_value(ws, source.core);
	const std::string before = ogs::save::dump_json(saved);
	REQUIRE(saved.has("bop"));
	REQUIRE(saved.has("world_price"));

	ogs::test::PocketWorld target;
	enable_bop(target.ws);
	enable_world_price(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.bop.ca["AAA"] == doctest::Approx(123.5));
	CHECK(target.ws.bop.fx_private["AAA"] == doctest::Approx(7.0));
	CHECK(target.ws.bop.settlement["AAA"] == doctest::Approx(-123.5));
	CHECK(target.ws.bop.settlement_day["AAA"] == doctest::Approx(-12.0));
	CHECK(target.ws.bop.fx_private_shortfall["AAA"] == doctest::Approx(1.5));
	CHECK(target.ws.bop.max_abs_nation_residual == doctest::Approx(0.0000002));
	CHECK(target.ws.bop.day == 3);
	CHECK(target.ws.bop.closed_day == 3);
	REQUIRE(target.ws.world_price.ring.size() > 0);
	REQUIRE(target.ws.world_price.ring[0].size() == 1);
	CHECK(target.ws.world_price.ring[0][0].unit == doctest::Approx(5.0));
	CHECK(target.ws.world_price.last_supplier["AAA|wheat"] == "BBB");
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	CHECK(ogs::save::dump_json(after) == before);
}
