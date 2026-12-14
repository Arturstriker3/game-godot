// R3a - camada nacional (rework.external.national_layer).
//
// Garantias com o fixture `pocket_world` e o mesmo caminho do nucleo:
//   a) com a flag OFF `phase_national()` e no-op bit-identico (digest igual);
//   b) com a flag ON o excedente de AGRA (mesma nacao AAA) atende a demanda
//      insatisfeita de PORTUS, liquidando por `firm_pay`/`firm_receive`;
//   c) a liquidacao conserva o dinheiro total: bens no `firm_sub` do vendedor
//      e frete no `service_sub` do vendedor (R3a, flag `freight_owner` OFF);
//      com `freight_owner` ON (fix R3b) o frete vai ao `firm_sub` da origem;
//   d) o matching e deterministico (duas rodadas identicas, mesmo digest);
//   e) nao cruza a fronteira: um vendedor de outra nacao nao e usado;
//   f) a ordem publicada tem legs/transito reais (comboio 3D);
//   g) o teto de 512/dia e compartilhado com comida e bens;
//   h) o custo da frota sai do bolso privado de servicos com a flag ON;
//   i) o load zera a sonda/acumuladores de runtime (nada sobrevive ao save).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cstdint>
#include <string>

using doctest::Approx;

namespace {

// Semeia o pool privado (R1a) com o mesmo caixa de firmas em todas as cidades.
void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

// AGRA (indice 0) tem estoque de tora; PORTUS (indice 1) tem a serraria.
void seed_timber(ogs::test::PocketWorld& world, double agra_stock,
		double portus_stock) {
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	world.ws.cities[0].markets[timber].stock = agra_stock;
	world.ws.cities[0].markets[timber].price = world.ws.base_prices[timber];
	world.ws.cities[1].markets[timber].stock = portus_stock;
	world.ws.cities[1].markets[timber].price = world.ws.base_prices[timber];
}

}  // namespace

TEST_CASE("R3a: flag OFF e inerte (digest identico)") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	seed_timber(world, 100.0, 0.0);
	world.ws.external_rework.national_layer = false;
	const std::uint64_t before = ogs::test::digest(world.ws, world.core);
	const double money_before = world.core.money_total();
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.phase_national();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.ws.cities[0].markets[world.product("timber")].stock
		== Approx(100.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::test::digest(world.ws, world.core) == before);
}

TEST_CASE("R3a: camada nacional casa dentro da nacao e conserva") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	seed_timber(world, 100.0, 0.0);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.national_layer = true;
	world.ws.r3.enabled = true;

	const double money_before = world.core.money_total();
	const double agra_firm_before = ogs::port_to_double(world.ws.cities[0].firm_sub);
	const double agra_service_before = ogs::port_to_double(world.ws.cities[0].service_sub);
	const double portus_firm_before = ogs::port_to_double(world.ws.cities[1].firm_sub);

	world.core.phase_national();

	REQUIRE(world.ws.in_transit.size() == 1);
	const ogs::Shipment& shipment = world.ws.in_transit[0];
	CHECK(shipment.to_city == "PORTUS");
	CHECK(shipment.product == timber);
	CHECK(shipment.amount > 0.0);
	CHECK(shipment.fleet_nation == "AAA");
	const double amount = shipment.amount;

	// O vendedor perdeu exatamente o que embarcou.
	CHECK(world.ws.cities[0].markets[timber].stock == Approx(100.0 - amount));
	// O comprador nao recebe na hora: a carga chega no dia seguinte.
	CHECK(world.ws.cities[1].markets[timber].stock == Approx(0.0));
	// O pool privado do comprador pagou bens + frete; o vendedor recebeu os
	// bens no `firm_sub` e o frete no `service_sub` (frete e servico; o fix
	// R3b move o frete ao `firm_sub` somente com `freight_owner` ON).
	const double agra_gain = ogs::port_to_double(world.ws.cities[0].firm_sub) - agra_firm_before;
	const double agra_service_gain =
		ogs::port_to_double(world.ws.cities[0].service_sub) - agra_service_before;
	const double portus_loss = portus_firm_before
		- ogs::port_to_double(world.ws.cities[1].firm_sub);
	CHECK(agra_gain > 0.0);
	CHECK(agra_service_gain > 0.0);
	CHECK(portus_loss > 0.0);
	CHECK(std::abs(agra_gain + agra_service_gain - portus_loss) <= 1e-3);
	// O frete nao entrou no bolso de bens.
	CHECK(world.ws.r3.national_value["AAA|timber"] == Approx(agra_gain));
	// Legs/transito reais na ordem publicada (comboio 3D no comercio interno).
	REQUIRE(!world.ws.last_orders.empty());
	const ogs::TradeOrder& order = world.ws.last_orders.back();
	CHECK(order.scope == ogs::MarketScope::National);
	CHECK(!order.legs.empty());
	CHECK(order.transit_hours > 0.0);
	// Nenhuma moeda criada/destruida.
	CHECK(world.core.money_total() == Approx(money_before));
	// Sonda R3a publicada.
	CHECK(world.ws.r3.national_value["AAA|timber"] > 0.0);
	CHECK(world.ws.r3.national_qty["AAA|timber"] == Approx(amount));
	CHECK(world.ws.r3.national_balance["AAA|timber"] > 0.0);
	CHECK(world.ws.r3.day_flow["national_trade_value"] > 0.0);
	CHECK(world.ws.r3.day_flow["national_freight"] > 0.0);
}

TEST_CASE("R3a: matching deterministico na mesma nacao") {
	ogs::test::PocketWorld first;
	ogs::test::PocketWorld second;
	for (ogs::test::PocketWorld* world : {&first, &second}) {
		seed_cash(*world, 1000000.0);
		seed_timber(*world, 100.0, 0.0);
		world->ws.cities[0].center = {0.0, 0.0};
		world->ws.cities[1].center = {1200.0, 800.0};
		world->ws.external_rework.national_layer = true;
		world->core.phase_national();
	}
	REQUIRE(first.ws.in_transit.size() == 1);
	REQUIRE(second.ws.in_transit.size() == 1);
	CHECK(first.ws.in_transit[0].amount
		== Approx(second.ws.in_transit[0].amount).epsilon(1e-12));
	CHECK(ogs::test::digest(first.ws, first.core)
		== ogs::test::digest(second.ws, second.core));
}

TEST_CASE("R3a: saldo nacional e snapshot diario, nunca soma do run") {
	ogs::R3Diag probe;
	probe.enabled = true;
	probe.note_national_balance("AAA", "timber", 5.0);
	CHECK(probe.national_balance["AAA|timber"] == Approx(5.0));
	probe.reset_day();
	CHECK(probe.national_balance.empty());
	// No dia seguinte o saldo e REESCRITO (7), nao somado ao anterior.
	probe.note_national_balance("AAA", "timber", 7.0);
	CHECK(probe.national_balance["AAA|timber"] == Approx(7.0));
}

TEST_CASE("R3a: teto unico do dia e compartilhado com comida e bens") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	seed_timber(world, 100.0, 0.0);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.national_layer = true;
	world.ws.shipments_today =
		static_cast<int>(ogs::kMaxShipmentsPerDayShared) - 1;

	world.core.phase_national();

	CHECK(world.ws.shipments_today
		== static_cast<int>(ogs::kMaxShipmentsPerDayShared));
	CHECK(world.ws.in_transit.size() <= 1);
}

TEST_CASE("R3a: custo da frota sai do bolso privado com a flag ON") {
	ogs::test::PocketWorld on;
	seed_cash(on, 1000000.0);
	on.ws.external_rework.national_layer = true;
	on.ws.cities[0].service_receive(1000.0);
	const int diesel = on.ws.fleet_product_diesel;
	REQUIRE(diesel >= 0);
	on.ws.cities[1].markets[diesel].stock = 10.0;
	on.ws.cities[1].markets[diesel].price = 40.0;
	const double gov_before = ogs::port_to_double(on.ws.cities[0].government_budget);
	const double private_before = on.ws.cities[0].private_total();
	const double seller_before = ogs::port_to_double(on.ws.cities[1].firm_sub);
	double spent = 0.0;
	double unfilled = 0.0;
	on.core.fleet_buy_core("AAA", diesel, 2.0, 1.0, spent, unfilled);
	CHECK(spent > 0.0);
	CHECK(ogs::port_to_double(on.ws.cities[0].government_budget) == Approx(gov_before));
	// O pagador (sede AGRA) perde do bolso privado; o vendedor (PORTUS)
	// recebe no bolso de firmas: transferencia privada, sem subsidio publico.
	CHECK(on.ws.cities[0].private_total()
		== Approx(private_before - spent).epsilon(1e-9));
	CHECK(ogs::port_to_double(on.ws.cities[1].firm_sub)
		== Approx(seller_before + spent).epsilon(1e-9));

	// OFF: o caminho antigo (orcamento publico) continua.
	ogs::test::PocketWorld off;
	seed_cash(off, 1000000.0);
	off.ws.cities[0].government_budget = ogs::port_to_money(1000.0);
	off.ws.cities[1].markets[diesel].stock = 10.0;
	off.ws.cities[1].markets[diesel].price = 40.0;
	const double off_service_before = ogs::port_to_double(off.ws.cities[0].service_sub);
	spent = 0.0;
	unfilled = 0.0;
	off.core.fleet_buy_core("AAA", diesel, 2.0, 1.0, spent, unfilled);
	CHECK(spent > 0.0);
	CHECK(ogs::port_to_double(off.ws.cities[0].government_budget) == Approx(1000.0 - spent));
	CHECK(ogs::port_to_double(off.ws.cities[0].service_sub) == Approx(off_service_before));
}

TEST_CASE("R3a: load zera a sonda sem tocar no formato do save") {
	ogs::test::PocketWorld source;
	seed_cash(source, 1000000.0);
	seed_timber(source, 100.0, 0.0);
	source.ws.cities[0].center = {0.0, 0.0};
	source.ws.cities[1].center = {1200.0, 800.0};
	source.ws.external_rework.national_layer = true;
	source.ws.r3.enabled = true;
	source.core.phase_national();
	REQUIRE(!source.ws.r3.total_flow.empty());
	REQUIRE(!source.ws.r3.national_value.empty());

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	CHECK_FALSE(saved.has("r3"));
	CHECK_FALSE(saved.has("external_rework"));

	ogs::test::PocketWorld target;
	target.ws.r3.enabled = true;
	ogs::save::from_value(target.ws, target.core, saved);

	CHECK(target.ws.r3.enabled);
	CHECK(target.ws.r3.total_flow.empty());
	CHECK(target.ws.r3.national_value.empty());
	CHECK(target.ws.r3.national_balance.empty());
	CHECK(target.ws.shipments_today == 0);
}

TEST_CASE("R3a: nao cruza a fronteira (vendedor de outra nacao nao e usado)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	seed_timber(world, 0.0, 0.0);

	// Vendedor da nacao BBB na MESMA massa de terra: so a fronteira o exclui.
	ogs::City foreign;
	foreign.id = "FORA";
	foreign.name = "Fora";
	foreign.nation = "BBB";
	foreign.home_nation = "BBB";
	foreign.landmass = "L1";
	foreign.center = {100.0, 100.0};
	foreign.population = 500000.0;
	foreign.simulation_population = 500000.0;
	foreign.pop.population = 500000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		foreign.markets[product].price = world.ws.base_prices[product];
	}
	world.ws.cities.push_back(std::move(foreign));
	world.core.rebuild_indexes(true);
	const std::size_t bbb = world.ws.cities.size() - 1;
	world.ws.cities[bbb].markets[timber].stock = 100.0;
	world.ws.cities[bbb].markets[timber].price = world.ws.base_prices[timber];
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.national_layer = true;

	world.core.phase_national();

	CHECK(world.ws.in_transit.empty());
	CHECK(world.ws.cities[bbb].markets[timber].stock == Approx(100.0));
	CHECK(world.ws.cities[1].markets[timber].stock == Approx(0.0));
}
