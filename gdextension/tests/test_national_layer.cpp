// R3a - camada nacional (rework.external.national_layer).
//
// Garantias com o fixture `pocket_world` e o mesmo caminho do nucleo:
//   a) com a flag OFF `phase_national()` e no-op bit-identico (digest igual);
//   b) com a flag ON o excedente de AGRA (mesma nacao AAA) atende a demanda
//      insatisfeita de PORTUS, liquidando por `firm_pay`/`firm_receive`;
//   c) a liquidacao conserva o dinheiro total e o frete interno vai ao setor
//      privado da regiao de ORIGEM (firm_sub do vendedor), nao ao comprador;
//   d) o matching e deterministico (duas rodadas identicas, mesmo digest);
//   e) nao cruza a fronteira: um vendedor de outra nacao nao e usado.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cstdint>
#include <string>

using doctest::Approx;

namespace {

// Semeia o pool privado (R1a) com o mesmo caixa de firmas em todas as cidades.
void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = firm;
		city.service_cash = 0.0;
		city.government_budget = 0.0;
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
	const double agra_firm_before = world.ws.cities[0].firm_sub;
	const double agra_service_before = world.ws.cities[0].service_sub;
	const double portus_firm_before = world.ws.cities[1].firm_sub;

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
	// O pool privado do comprador pagou; o do vendedor recebeu (bens + frete).
	const double agra_gain = world.ws.cities[0].firm_sub - agra_firm_before;
	const double portus_loss = portus_firm_before
		- world.ws.cities[1].firm_sub;
	CHECK(agra_gain > 0.0);
	CHECK(portus_loss > 0.0);
	CHECK(agra_gain == Approx(portus_loss).epsilon(1e-9));
	// Frete interno vai ao setor privado da origem (firm_sub), nao ao
	// service_sub de ninguem.
	CHECK(world.ws.cities[0].service_sub == Approx(agra_service_before));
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
