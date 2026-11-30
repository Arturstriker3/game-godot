// R4b-1 - arbitragem "comprar barato" (rework.prices.arbitrage).
//
// Prova a passada isolada (`SimCore::trade_arbitrage`, chamada pelo
// `phase_trade` no fim do dia) com o fixture `pocket_world`:
//   a) OFF e' inerte (digest identico);
//   b) spread abaixo de `arb_min_spread` nao entra;
//   c) comida (food_calories > 0) nunca entra, nem com preco atrativo;
//   d) guarda 3x do MA30 bloqueia a ORIGEM bolha e libera a origem barata;
//   e) a liquidacao conserva o dinheiro (Sigma debito == Sigma credito) e
//      respeita o caixa privado, a sobra do vendedor, o teto de embarques e a
//      frota;
//   f) o par entre nacoes usa a liquidacao mundial (BoP/world_price) e o
//      domestico usa a nacional.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_constants.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = firm;
		city.service_cash = 0.0;
		city.government_budget = 0.0;
	}
	world.core.set_regional_cash(true);
}

void flags_on(ogs::test::PocketWorld& world) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.external_rework.world_trade = true;
	world.ws.prices_rework.arbitrage = true;
}

// Semeia o par AGRA (vendedor) / PORTUS (comprador) para `product`, sem
// frete (mesma massa e mesmo centro), captura a abertura no prologo e cria a
// falta real de PORTUS. `seller_stock` e' o estoque do vendedor.
void prepare_pair(ogs::test::PocketWorld& world, int product,
		double seller_price, double buyer_price,
		double seller_stock = 100.0, double buyer_effective = 100.0) {
	seed_cash(world, 1000000.0);
	flags_on(world);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {0.0, 0.0};
	ogs::City& agra = world.ws.cities[0];
	ogs::City& portus = world.ws.cities[1];
	agra.markets[product].stock = seller_stock;
	agra.markets[product].price = seller_price;
	portus.markets[product].stock = 0.0;
	portus.markets[product].price = buyer_price;
	// O prologo captura os precos de ABERTURA (M9) e zera `last_orders`.
	world.core.prologue();
	portus.markets[product].effective = buyer_effective;
	portus.markets[product].demand = 0.0;
}

// Terceira cidade, de OUTRA nacao (BBB), para o caminho mundial.
void add_foreign_seller(ogs::test::PocketWorld& world, int product,
		double price, double stock) {
	ogs::City foreign;
	foreign.id = "LIMA";
	foreign.name = "Lima";
	foreign.nation = "BBB";
	foreign.home_nation = "BBB";
	foreign.landmass = "L1";
	foreign.center = {0.0, 0.0};
	foreign.simulation_population = 1000000.0;
	foreign.population = 1000000.0;
	foreign.markets[product].stock = stock;
	foreign.markets[product].price = price;
	foreign.firm_sub = 0.0;
	foreign.private_cash = 0.0;
	world.ws.city_lookup[foreign.id] =
		static_cast<int>(world.ws.cities.size());
	world.ws.cities.push_back(foreign);
	world.core.rebuild_indexes();
}

}  // namespace

TEST_CASE("R4b-1: OFF e inerte (digest identico)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 100.0);
	world.ws.prices_rework.arbitrage = false;
	const std::uint64_t before = ogs::test::digest(world.ws, world.core);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.ws.cities[0].markets[timber].stock == Approx(100.0));
	CHECK(ogs::test::digest(world.ws, world.core) == before);
	CHECK(world.core.arb_stats().shipments == 0);
	CHECK(world.core.arb_stats().tons == Approx(0.0));
}

TEST_CASE("R4b-1: spread abaixo do limiar nao entra") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	// delivered = 97, ref = 100 -> spread 3% < 5%.
	prepare_pair(world, timber, 97.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();
	const double money_before = world.core.money_total();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().shipments == 0);
	CHECK(world.core.arb_stats().tons == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("R4b-1: compra barata liquida e conserva o dinheiro") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();
	const double money_before = world.core.money_total();
	const double seller_stock_before =
		world.ws.cities[0].markets[timber].stock;

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	const ogs::Shipment& shipment = world.ws.in_transit.back();
	CHECK(shipment.to_city == "PORTUS");
	CHECK(shipment.product == timber);
	CHECK(shipment.amount > 0.0);
	CHECK(world.ws.cities[0].markets[timber].stock
		== Approx(seller_stock_before - shipment.amount));
	CHECK(world.ws.cities[1].imported[timber] == Approx(shipment.amount));
	CHECK(world.ws.cities[1].import_price[timber] == Approx(20.0));
	REQUIRE(!world.ws.last_orders.empty());
	const ogs::TradeOrder& order = world.ws.last_orders.back();
	CHECK(order.scope == ogs::MarketScope::National);
	CHECK(!order.legs.empty());
	// Sem moeda criada/destruida e Sigma debito == Sigma credito na passada.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.shipments == 1);
	CHECK(stats.tons == Approx(shipment.amount));
	CHECK(stats.value > 0.0);
	CHECK(stats.debit_sum == Approx(stats.credit_sum).epsilon(1e-9));
	CHECK(stats.spread_le0 == 0);
	CHECK(stats.spread_samples.size() == 1);
	CHECK(stats.spread_samples.front() > 0.0);
	CHECK(stats.reference[static_cast<std::size_t>(timber)]
		== std::string("local_pair"));
}

TEST_CASE("R4b-1: comida nunca entra na arbitragem (D5)") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};
	prepare_pair(world, wheat, 20.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().shipments == 0);
	CHECK(world.ws.cities[0].markets[wheat].stock == Approx(100.0));
}

TEST_CASE("R4b-1: guarda 3x do MA30 bloqueia a origem bolha") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	// MA30 = 10 (3 transacoes de 1 t a 10/t). A origem a 40 custa 4x o MA30.
	prepare_pair(world, timber, 40.0, 100.0);
	world.ws.world_price.ensure(world.ws.products);
	for (int i = 0; i < ogs::WorldPrice::kMinTxns; ++i) {
		world.ws.world_price.note(timber, 10.0, 1.0);
	}
	world.ws.world_price.finalize_day(world.ws.day);
	REQUIRE(world.ws.world_price.row(timber, world.ws.day).has_data);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().shipments == 0);
	CHECK(world.core.arb_stats().guard_blocked > 0);
	CHECK(world.core.arb_stats().reference[static_cast<std::size_t>(timber)]
		== std::string("local_pair+ma30_guard"));
}

TEST_CASE("R4b-1: guarda 3x libera a origem abaixo do limiar") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	// MA30 = 10; origem a 20 custa 2x -> passa; o comprador paga 100.
	prepare_pair(world, timber, 20.0, 100.0);
	world.ws.world_price.ensure(world.ws.products);
	for (int i = 0; i < ogs::WorldPrice::kMinTxns; ++i) {
		world.ws.world_price.note(timber, 10.0, 1.0);
	}
	world.ws.world_price.finalize_day(world.ws.day);
	REQUIRE(world.ws.world_price.row(timber, world.ws.day).has_data);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	CHECK(world.core.arb_stats().shipments == 1);
	CHECK(world.core.arb_stats().cif_over_ma30_sum[
		static_cast<std::size_t>(timber)] > 0.0);
	CHECK(world.core.arb_stats().reference[static_cast<std::size_t>(timber)]
		== std::string("local_pair+ma30_guard"));
}

TEST_CASE("R4b-1: caixa privado limita a quantidade") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 100.0, 100.0, 100.0);
	// O comprador so' tem 50 de caixa privado: 2,5 t a 20/t.
	ogs::City& portus = world.ws.cities[1];
	portus.firm_sub = 50.0;
	portus.service_sub = 0.0;
	portus.private_cash = 50.0;
	portus.firm_cash = 0.0;
	portus.service_cash = 0.0;

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == 1);
	const double amount = world.ws.in_transit.back().amount;
	CHECK(amount > 0.0);
	CHECK(amount <= 2.5 + 1e-9);
	CHECK(amount * 20.0 <= 50.0 + 1e-9);
	CHECK(portus.private_cash >= -1e-9);
}

TEST_CASE("R4b-1: teto compartilhado de embarques e' respeitado") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 100.0);
	world.ws.shipments_today = ogs::kMaxShipmentsPerDayShared;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().shipments == 0);
}

TEST_CASE("R4b-1: frota sem caminhao bloqueia o embarque") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 10000.0);
	// Rota nao-trivial: com distancia zero o transporte nao pede caminhao.
	world.ws.cities[1].center = {1200.0, 800.0};
	auto fleet = world.ws.fleets.find("AAA");
	REQUIRE(fleet != world.ws.fleets.end());
	fleet->second.trucks = 0.0;
	fleet->second.trucks_busy = 0.0;
	fleet->second.diesel = 0.0;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().shipments == 0);
	CHECK(fleet->second.queue_today > 0.0);
}

TEST_CASE("R4b-1: par entre nacoes usa a liquidacao mundial") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_pair(world, timber, 20.0, 100.0);
	// O vendedor domestico nao tem estoque; a oferta barata e' de BBB.
	world.ws.cities[0].markets[timber].stock = 0.0;
	add_foreign_seller(world, timber, 20.0, 100.0);
	// A cidade estrangeira entrou depois do primeiro prologo: recaptura a
	// abertura (tres cidades) e mantem a falta real de PORTUS.
	world.core.prologue();
	world.ws.external_rework.bop = true;
	world.ws.bop.enabled = true;
	const double money_before = world.core.money_total();
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	const ogs::Shipment& shipment = world.ws.in_transit.back();
	CHECK(shipment.fleet_nation == "BBB");
	CHECK(world.ws.cities[2].markets[timber].stock
		== Approx(100.0 - shipment.amount));
	REQUIRE(!world.ws.last_orders.empty());
	CHECK(world.ws.last_orders.back().scope
		== ogs::MarketScope::International);
	CHECK(world.ws.world_price.last_supplier["AAA|timber"] == "BBB");
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.debit_sum == Approx(stats.credit_sum).epsilon(1e-9));
}
