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
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

void flags_on(ogs::test::PocketWorld& world) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.external_rework.world_trade = true;
	world.ws.prices_rework.arbitrage = true;
	// Os casos do R4b-1 isolam a perna de COMPRA: o ON do R4b-1 e' o OFF da
	// perna de venda (encadeamento §4.2). Os casos do R4b-2 ligam `sell_on`.
	world.ws.prices_rework.arb_sell = false;
}

// R4b-2: liga a perna de VENDA (o comprador das fixtures e' a cidade que
// vende; a passada roda a compra e depois a venda).
void sell_on(ogs::test::PocketWorld& world) {
	world.ws.prices_rework.arb_sell = true;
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

// R4b-2: par de VENDA. AGRA vende para PORTUS que esta' abaixo da propria
// cobertura (N3: `effective == demand`, estoque baixo) - assim a perna de
// COMPRA nao dispara e o teste isola a venda. `origin_sold_prev` define a
// reserva local de 0,5 dia; `dest_sold_prev` define a cobertura do destino.
void prepare_sell_pair(ogs::test::PocketWorld& world, int product,
		double origin_price, double dest_price,
		double origin_stock = 100.0, double origin_sold_prev = 10.0,
		double dest_stock = 0.0, double dest_sold_prev = 10.0,
		double dest_effective = 0.0, double dest_demand = 0.0) {
	seed_cash(world, 1000000.0);
	flags_on(world);
	sell_on(world);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {0.0, 0.0};
	ogs::City& agra = world.ws.cities[0];
	ogs::City& portus = world.ws.cities[1];
	agra.markets[product].stock = origin_stock;
	agra.markets[product].price = origin_price;
	portus.markets[product].stock = dest_stock;
	portus.markets[product].price = dest_price;
	world.core.prologue();
	agra.markets[product].demand = 0.0;
	agra.exported[product] = 0.0;
	agra.markets[product].sold_prev = origin_sold_prev;
	portus.markets[product].effective = dest_effective;
	portus.markets[product].demand = dest_demand;
	portus.exported[product] = 0.0;
	portus.markets[product].sold_prev = dest_sold_prev;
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
	foreign.firm_sub = ogs::port_to_money(0.0);
	foreign.private_cash = ogs::port_to_money(0.0);
	world.ws.city_lookup[foreign.id] =
		static_cast<int>(world.ws.cities.size());
	world.ws.cities.push_back(foreign);
	world.core.rebuild_indexes();
}

// D16 (R4b-2 t3): terceira cidade de OUTRA nacao como COMPRADORA (destino
// estrangeiro). Precisa existir ANTES de `seed_cash`/`prologue`, para o caixa
// e o preco de abertura serem semeados como nas demais cidades.
void add_foreign_buyer(ogs::test::PocketWorld& world, int product,
		double price) {
	ogs::City foreign;
	foreign.id = "LIMA";
	foreign.name = "Lima";
	foreign.nation = "BBB";
	foreign.home_nation = "BBB";
	foreign.landmass = "L1";
	foreign.center = {0.0, 0.0};
	foreign.simulation_population = 1000000.0;
	foreign.population = 1000000.0;
	foreign.markets[product].stock = 0.0;
	foreign.markets[product].price = price;
	world.ws.city_lookup[foreign.id] =
		static_cast<int>(world.ws.cities.size());
	world.ws.cities.push_back(foreign);
	world.core.rebuild_indexes();
}

// D16 (R4b-2 t3): industria LOCAL que consome `input_product` (receita
// `recipe_id`) e ja' esta' operando. Usada para provar que a reserva local nao
// e' zero no exportador puro.
void add_local_industry(ogs::test::PocketWorld& world,
		const std::string& city_id, const std::string& recipe_id,
		double capacity) {
	const int recipe_index = world.recipe(recipe_id);
	REQUIRE(recipe_index >= 0);
	const ogs::Recipe& recipe =
		world.ws.recipes[static_cast<std::size_t>(recipe_index)];
	ogs::Building building;
	building.id = city_id + "_" + recipe_id;
	building.city = city_id;
	building.recipe = recipe_index;
	building.output_product = recipe.output;
	building.capacity = capacity;
	building.output_scale = 1.0;
	building.last_utilization = 1.0;
	world.ws.buildings.push_back(building);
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
	portus.firm_sub = ogs::port_to_money(50.0);
	portus.service_sub = ogs::port_to_money(0.0);
	portus.private_cash = ogs::port_to_money(50.0);
	portus.firm_cash = ogs::port_to_money(0.0);
	portus.service_cash = ogs::port_to_money(0.0);

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == 1);
	const double amount = world.ws.in_transit.back().amount;
	CHECK(amount > 0.0);
	CHECK(amount <= 2.5 + 1e-9);
	CHECK(amount * 20.0 <= 50.0 + 1e-9);
	CHECK(ogs::port_to_double(portus.private_cash) >= -1e-9);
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

TEST_CASE("R4b-2: arb_sell=false desliga a perna de venda (encadeamento)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	prepare_sell_pair(world, timber, 20.0, 100.0);
	world.ws.prices_rework.arb_sell = false;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
	CHECK(world.core.arb_stats().sell_tons == Approx(0.0));
	CHECK(world.ws.cities[0].markets[timber].stock == Approx(100.0));
}

TEST_CASE("R4b-2: venda preserva a cobertura de 0,5 dia do vendedor (D5)") {
	ogs::test::PocketWorld world;
	// `planks` NAO e' insumo de receita no fixture: a reserva e' 0,5 dia.
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// Estoque 10, necessidade local 10 -> reserva 0,5 dia = 5; so' 5 sai.
	prepare_sell_pair(world, planks, 20.0, 100.0, 10.0, 10.0, 0.0, 10.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	CHECK(world.ws.in_transit.back().to_city == "PORTUS");
	CHECK(world.ws.in_transit.back().amount == Approx(5.0));
	CHECK(world.ws.cities[0].markets[planks].stock == Approx(5.0));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.shipments == 0);  // perna de compra nao disparou
	CHECK(stats.sell_shipments == 1);
	CHECK(stats.sell_tons == Approx(5.0));
}

TEST_CASE("R4b-2: insumo essencial preserva a cobertura normal (gate D)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	// `timber` e' insumo de receita em uso no mundo (planks/ammo): a reserva
	// sobe para `inventory_cover_days` (3 d) -> estoque 40, necessidade 10,
	// so' 10 sai.
	prepare_sell_pair(world, timber, 20.0, 100.0, 40.0, 10.0, 0.0, 10.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	CHECK(world.ws.in_transit.back().amount == Approx(10.0));
	CHECK(world.ws.cities[0].markets[timber].stock == Approx(30.0));
	CHECK(world.core.arb_stats().sell_shipments == 1);
	CHECK(world.core.arb_stats().sell_essential_by_pair.at({0, timber})
		== false);
}

TEST_CASE("R4b-2: destino sem falta e acima da cobertura nao recebe (N3)") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// Estoque 100 > 3 dias de cobertura (30) e sem falta real.
	prepare_sell_pair(world, planks, 20.0, 100.0, 100.0, 10.0, 100.0, 10.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
	CHECK(world.ws.cities[0].markets[planks].stock == Approx(100.0));
}

TEST_CASE("R4b-2: desconto de cobertura limita o destino sem falta real (N3)") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// Cobertura do destino = 3 x 10 = 30; estoque 20 -> so' 10 de gap.
	prepare_sell_pair(world, planks, 20.0, 100.0, 100.0, 10.0, 20.0, 10.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	CHECK(world.ws.in_transit.back().amount == Approx(10.0));
	CHECK(world.core.arb_stats().sell_shipments == 1);
}

TEST_CASE("R4b-2: comida nunca entra na perna de venda (D5)") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};
	prepare_sell_pair(world, wheat, 20.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
	CHECK(world.ws.cities[0].markets[wheat].stock == Approx(100.0));
}

TEST_CASE("R4b-2: guarda MA30/3 bloqueia destino colapsado (D6)") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// MA30 = 30; destino a 9 < 30/3 = 10: nao despeja no mercado colapsado.
	prepare_sell_pair(world, planks, 1.0, 9.0, 100.0, 10.0, 0.0, 10.0);
	world.ws.world_price.ensure(world.ws.products);
	for (int i = 0; i < ogs::WorldPrice::kMinTxns; ++i) {
		world.ws.world_price.note(planks, 30.0, 1.0);
	}
	world.ws.world_price.finalize_day(world.ws.day);
	REQUIRE(world.ws.world_price.row(planks, world.ws.day).has_data);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
	CHECK(world.core.arb_stats().sell_guard_blocked > 0);
}

TEST_CASE("R4b-2: premio abaixo de 5% do destino nao vende (D14)") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// delivered = 97, destino = 100 -> spread 3% < 5%.
	prepare_sell_pair(world, planks, 97.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
}

TEST_CASE("R4b-2: venda liquida e conserva o dinheiro") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	prepare_sell_pair(world, planks, 20.0, 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();
	const double money_before = world.core.money_total();
	const double stock_before =
		world.ws.cities[0].markets[planks].stock
		+ world.ws.cities[1].markets[planks].stock;

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 1);
	const ogs::Shipment& shipment = world.ws.in_transit.back();
	CHECK(shipment.to_city == "PORTUS");
	CHECK(shipment.product == planks);
	CHECK(shipment.amount > 0.0);
	CHECK(world.ws.cities[0].markets[planks].stock
		== Approx(stock_before - shipment.amount));
	CHECK(world.ws.cities[1].imported[planks] == Approx(shipment.amount));
	CHECK(world.ws.cities[1].import_price[planks] == Approx(20.0));
	REQUIRE(!world.ws.last_orders.empty());
	CHECK(world.ws.last_orders.back().scope == ogs::MarketScope::National);
	// Sem moeda criada/destruida e Sigma debito == Sigma credito na venda.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.shipments == 0);
	CHECK(stats.sell_shipments == 1);
	CHECK(stats.sell_tons == Approx(shipment.amount));
	CHECK(stats.sell_value > 0.0);
	CHECK(stats.sell_debit_sum
		== Approx(stats.sell_credit_sum).epsilon(1e-9));
	CHECK(stats.sell_spread_samples.size() == 1);
	CHECK(stats.sell_spread_samples.front() > 0.0);
	CHECK(stats.sell_reference[static_cast<std::size_t>(planks)]
		== std::string("local_pair"));
	// Gate D: o par vendedor x produto fica registrado para a serie de stock.
	CHECK(stats.sell_stock_by_pair.size() == 1);
	CHECK(stats.sell_today_by_pair.size() == 1);
	CHECK(stats.sell_essential_by_pair.size() == 1);
	CHECK(stats.sell_stock_by_pair.count({0, planks}) == 1);
	CHECK(stats.sell_essential_by_pair.count({0, planks}) == 1);
	CHECK(!stats.sell_essential_by_pair.at({0, planks}));
}

TEST_CASE("R4b-2: venda roda DEPOIS da compra na mesma passada") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// PORTUS com falta real de 50 (compra) e cobertura 3 x 30 = 90; depois
	// da compra o que chega (50) ainda deixa 40 de gap, e a venda cobre 35
	// (50 de estoque restante - 15 de reserva local).
	prepare_sell_pair(world, planks, 20.0, 100.0, 100.0, 30.0, 0.0, 30.0,
		50.0, 0.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 2);
	CHECK(world.ws.in_transit[transit_before].amount == Approx(50.0));
	CHECK(world.ws.in_transit[transit_before + 1].amount == Approx(35.0));
	CHECK(world.ws.cities[0].markets[planks].stock == Approx(15.0));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.shipments == 1);
	CHECK(stats.tons == Approx(50.0));
	CHECK(stats.sell_shipments == 1);
	CHECK(stats.sell_tons == Approx(35.0));
}

TEST_CASE("R4b-2 D16: exportador puro nao vende insumo que a industria local demanda") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	// Exportador puro: nao consumiu o produto hoje (`demand == 0`) e nao
	// vendeu ontem (`sold_prev == 0`). Sem D16 a reserva era 0 e o primeiro
	// embarque esvaziava o estoque; com a regua operada, a industria local
	// (receita planks) reserva 3 dias de insumo.
	prepare_sell_pair(world, timber, 20.0, 100.0, 10.0, 0.0, 0.0, 10.0,
		10.0, 0.0);
	add_local_industry(world, "AGRA", "planks", 100.0);
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.arb_stats().sell_shipments == 0);
	CHECK(world.core.arb_stats().sell_tons == Approx(0.0));
	CHECK(world.ws.cities[0].markets[timber].stock == Approx(10.0));
}

TEST_CASE("R4b-2 D16: compatriota com falta e servido antes do estrangeiro") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// LIMA (BBB) paga premio maior (200) que PORTUS (AAA, 60), mas a demanda
	// nao atendida da propria nacao (50 t) tem primeira pretensao.
	add_foreign_buyer(world, planks, 200.0);
	prepare_sell_pair(world, planks, 20.0, 60.0, 100.0, 10.0, 0.0, 10.0,
		50.0, 0.0);
	ogs::City& lima = world.ws.cities[2];
	lima.markets[planks].effective = 60.0;
	lima.markets[planks].demand = 0.0;
	lima.markets[planks].sold_prev = 10.0;
	lima.exported[planks] = 0.0;
	// Isola a perna de VENDA: sem cobertura de compra, a falta real nao e'
	// pedida pela perna de compra (que roda antes) e o teste mede a venda.
	world.ws.prices_rework.arb_cover_days = 0.0;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 2);
	const ogs::Shipment& first = world.ws.in_transit[transit_before];
	const ogs::Shipment& second = world.ws.in_transit[transit_before + 1];
	CHECK(first.to_city == "PORTUS");
	CHECK(first.amount == Approx(50.0));
	CHECK(second.to_city == "LIMA");
	CHECK(second.amount == Approx(45.0));
	const ogs::ArbStats& stats = world.core.arb_stats();
	CHECK(stats.sell_national_tons == Approx(50.0));
	CHECK(stats.sell_foreign_tons == Approx(45.0));
	CHECK(stats.sell_national_shipments == 1);
	CHECK(stats.sell_foreign_shipments == 1);
}

TEST_CASE("R4b-2 D16: excedente nacional verdadeiro ainda exporta") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	// A nacao so' precisa de 10 t hoje; depois de atendida, as 85 t que
	// sobram do excedente verdadeiro seguem para o destino estrangeiro.
	add_foreign_buyer(world, planks, 200.0);
	prepare_sell_pair(world, planks, 20.0, 60.0, 100.0, 10.0, 0.0, 10.0,
		10.0, 0.0);
	ogs::City& lima = world.ws.cities[2];
	lima.markets[planks].effective = 100.0;
	lima.markets[planks].demand = 0.0;
	lima.markets[planks].sold_prev = 10.0;
	lima.exported[planks] = 0.0;
	world.ws.prices_rework.arb_cover_days = 0.0;
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.trade_arbitrage();

	REQUIRE(world.ws.in_transit.size() == transit_before + 2);
	CHECK(world.ws.in_transit[transit_before].to_city == "PORTUS");
	CHECK(world.ws.in_transit[transit_before].amount == Approx(10.0));
	CHECK(world.ws.in_transit[transit_before + 1].to_city == "LIMA");
	CHECK(world.ws.in_transit[transit_before + 1].amount == Approx(85.0));
	CHECK(world.core.arb_stats().sell_national_tons == Approx(10.0));
	CHECK(world.core.arb_stats().sell_foreign_tons == Approx(85.0));
}
