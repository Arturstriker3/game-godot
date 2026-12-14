// FASE 3 MT (docs/economy/parallel_sim.md sec 10.5): determinismo do
// THINK/ACT da perna de compra de `trade_arbitrage` em 1 e 4 threads.
//
// Mundo de bolso com tres vendedores e tres compradores por produto (dois
// produtos nao alimentares), centros coincidentes (frete zero), caixa privado
// folgado e falta real; o primeiro comprador esgota vendedores baratos, o
// seguinte e' clampado pelo estoque vivo e o ultimo encontra a escada do THINK
// toda esgotada. `timber` ainda tem MA30 com dado e um vendedor acima da guarda
// 3x, exercitando `guard_blocked`/`reference` no ACT. O THINK paralelo por
// comprador tem de produzir o mesmo save/status (digest FNV), as mesmas
// estatisticas da arbitragem e os mesmos embarques em 1 e 4 threads.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {

void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

void add_city(ogs::test::PocketWorld& world, const std::string& id,
		const std::string& nation) {
	ogs::City city;
	city.id = id;
	city.name = id;
	city.nation = nation;
	city.home_nation = nation;
	city.landmass = "L1";
	city.center = {0.0, 0.0};
	city.population = 500000.0;
	city.simulation_population = 500000.0;
	city.pop.population = 500000.0;
	world.ws.city_lookup[city.id] =
		static_cast<int>(world.ws.cities.size());
	world.ws.cities.push_back(std::move(city));
	world.core.rebuild_indexes(true);
}

void build_world(ogs::test::PocketWorld& world, bool arb_sell) {
	const int timber = world.product("timber");
	const int planks = world.product("planks");
	REQUIRE(timber >= 0);
	REQUIRE(planks >= 0);
	add_city(world, "BETA", "AAA");
	add_city(world, "GAMMA", "BBB");
	add_city(world, "DELTA", "BBB");
	add_city(world, "EPSILON", "AAA");
	seed_cash(world, 1000000.0);
	for (ogs::City& city : world.ws.cities) {
		city.center = {0.0, 0.0};
		city.landmass = "L1";
		for (int product = 0; product < world.ws.products; ++product) {
			city.markets[product].price = world.ws.base_prices[product];
			city.markets[product].stock = 0.0;
			city.markets[product].effective = 0.0;
			city.markets[product].demand = 0.0;
		}
	}
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.external_rework.world_trade = true;
	world.ws.prices_rework.arbitrage = true;
	world.ws.prices_rework.arb_sell = arb_sell;

	// [0] AGRA, [1] PORTUS, [2] BETA, [3] GAMMA, [4] DELTA, [5] EPSILON.
	// timber: vendedores AGRA(55@20) GAMMA(40@18) BETA(80@25, bolha);
	// compradores PORTUS(100) DELTA(90) EPSILON(70).
	ogs::City& agra = world.ws.cities[0];
	ogs::City& beta = world.ws.cities[2];
	ogs::City& gamma = world.ws.cities[3];
	agra.markets[timber].stock = 55.0;
	agra.markets[timber].price = 20.0;
	beta.markets[timber].stock = 80.0;
	beta.markets[timber].price = 25.0;
	gamma.markets[timber].stock = 40.0;
	gamma.markets[timber].price = 18.0;
	// planks: vendedores AGRA(30@28) GAMMA(100@30); compradores os tres.
	agra.markets[planks].stock = 30.0;
	agra.markets[planks].price = 28.0;
	gamma.markets[planks].stock = 100.0;
	gamma.markets[planks].price = 30.0;
	for (int buyer : {1, 4, 5}) {
		world.ws.cities[buyer].markets[timber].price = 100.0;
		world.ws.cities[buyer].markets[planks].price = 100.0;
	}
	// O prologo captura os precos de ABERTURA (M9).
	world.core.prologue();
	world.ws.cities[1].markets[timber].effective = 100.0;
	world.ws.cities[4].markets[timber].effective = 90.0;
	world.ws.cities[5].markets[timber].effective = 70.0;
	world.ws.cities[1].markets[planks].effective = 80.0;
	world.ws.cities[4].markets[planks].effective = 70.0;
	world.ws.cities[5].markets[planks].effective = 60.0;
	// MA30 de timber = 7 -> guarda 3x = 21: BETA(25) bloqueada, AGRA/GAMMA
	// passam. planks fica sem dado (sem guarda).
	world.ws.world_price.ensure(world.ws.products);
	for (int i = 0; i < ogs::WorldPrice::kMinTxns; ++i) {
		world.ws.world_price.note(timber, 7.0, 1.0);
	}
	world.ws.world_price.finalize_day(world.ws.day);
	REQUIRE(world.ws.world_price.row(timber, world.ws.day).has_data);
}

struct Result {
	std::uint64_t digest = 0;
	int shipments = 0;
	double tons = 0.0;
	double value = 0.0;
	int guard_blocked = 0;
	std::vector<std::string> reference;
	std::vector<int> shipments_by_product;
	std::vector<double> tons_by_product;
	std::vector<double> spread_samples;
	std::size_t transit = 0;
	std::size_t orders = 0;
	double port_blocked_total = 0.0;
	double seller_port_used = 0.0;
};

Result run_world(int threads, bool arb_sell) {
	ogs::test::PocketWorld world;
	build_world(world, arb_sell);
	world.core.set_sim_threads(threads);
	world.core.trade_arbitrage();
	Result out;
	out.digest = ogs::test::digest(world.ws, world.core);
	const ogs::ArbStats& stats = world.core.arb_stats();
	out.shipments = stats.shipments + stats.sell_shipments;
	out.tons = stats.tons + stats.sell_tons;
	out.value = stats.value + stats.sell_value;
	out.guard_blocked = stats.guard_blocked
		+ stats.sell_guard_blocked;
	out.reference = stats.reference;
	out.shipments_by_product = stats.shipments_by_product;
	out.tons_by_product = stats.tons_by_product;
	out.spread_samples = stats.spread_samples;
	out.transit = world.ws.in_transit.size();
	out.orders = world.ws.last_orders.size();
	for (const auto& row : world.core.port_blocked_by_nation()) {
		out.port_blocked_total += row.second;
	}
	out.seller_port_used = world.ws.ports.empty()
		? 0.0 : world.ws.ports[0].used_today_t;
	return out;
}

// FASE 3 MT + QA: caso de cais PARCIAL no fast-fail da arbitragem. Vendedor
// e comprador em massas de terra diferentes, com portos presentes mas o cais
// do vendedor limitado a 5 t/dia: o fast-fail do ACT detecta `limit < amount`
// e cai no `settle_shipment` (que aplica o bloqueio parcial no mapa de cais e
// consome o restante). Tem de ser identico em 1 e 4 threads.
Result run_partial_port(int threads) {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.port_budget = true;
	world.ws.prices_rework.arbitrage = true;
	world.ws.prices_rework.arb_sell = false;
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[0].landmass = "L1";
	world.ws.cities[1].center = {2000.0, 0.0};
	world.ws.cities[1].landmass = "L2";
	// Reconstroi a tabela de massas (L2 entra) e os indices das cidades.
	world.core.rebuild_indexes(true);
	ogs::Port seller_port;
	seller_port.id = "P_L1";
	seller_port.name = "Porto L1";
	seller_port.nation = "AAA";
	seller_port.landmass = "L1";
	seller_port.center = {0.0, 0.0};
	seller_port.host_city = "AGRA";
	seller_port.capacity_t_per_day = 5.0;
	ogs::Port buyer_port;
	buyer_port.id = "P_L2";
	buyer_port.name = "Porto L2";
	buyer_port.nation = "AAA";
	buyer_port.landmass = "L2";
	buyer_port.center = {2000.0, 0.0};
	buyer_port.host_city = "PORTUS";
	buyer_port.capacity_t_per_day = 100.0;
	world.ws.ports.push_back(seller_port);
	world.ws.ports.push_back(buyer_port);
	// `prologue()` so' refaz o indice de construcoes; as massas de terra das
	// cidades mudaram depois do PocketWorld, entao o rebuild completo aqui e'
	// o que da' `landmass_index` distintos (L1 != L2) e faz a rota ser
	// maritima (sem isso o teste shipa por terra e nao toca o cais).
	world.core.rebuild_indexes(true);
	world.ws.cities[0].markets[timber].stock = 30.0;
	world.ws.cities[0].markets[timber].price = 20.0;
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price = 100.0;
	world.core.prologue();
	world.ws.cities[1].markets[timber].effective = 20.0;
	world.ws.cities[1].markets[timber].demand = 0.0;
	world.core.set_sim_threads(threads);
	world.core.trade_arbitrage();
	Result out;
	out.digest = ogs::test::digest(world.ws, world.core);
	const ogs::ArbStats& stats = world.core.arb_stats();
	out.shipments = stats.shipments + stats.sell_shipments;
	out.tons = stats.tons + stats.sell_tons;
	out.value = stats.value + stats.sell_value;
	out.guard_blocked = stats.guard_blocked
		+ stats.sell_guard_blocked;
	out.reference = stats.reference;
	out.transit = world.ws.in_transit.size();
	out.orders = world.ws.last_orders.size();
	for (const auto& row : world.core.port_blocked_by_nation()) {
		out.port_blocked_total += row.second;
	}
	out.seller_port_used = world.ws.ports.empty()
		? 0.0 : world.ws.ports[0].used_today_t;
	return out;
}

}  // namespace

TEST_CASE("FASE 3 MT: arbitragem compra THINK/ACT deterministico em 1 e 4 threads") {
	for (const bool arb_sell : {false, true}) {
		const Result one = run_world(1, arb_sell);
		const Result four = run_world(4, arb_sell);
		// O cenario casa de verdade: houve compra, guarda e sobra esgotada.
		CHECK(one.shipments > 0);
		CHECK(one.tons > 0.0);
		CHECK(one.value > 0.0);
		CHECK(one.guard_blocked > 0);
		CHECK(one.transit > 0);
		CHECK(one.orders > 0);
		// THINK/ACT (clamp vivo no ACT) identico em 1 e 4 threads.
		CHECK(one.digest == four.digest);
		CHECK(one.shipments == four.shipments);
		CHECK(one.tons == four.tons);
		CHECK(one.value == four.value);
		CHECK(one.guard_blocked == four.guard_blocked);
		CHECK(one.reference == four.reference);
		CHECK(one.shipments_by_product == four.shipments_by_product);
		CHECK(one.tons_by_product == four.tons_by_product);
		CHECK(one.spread_samples == four.spread_samples);
		CHECK(one.transit == four.transit);
		CHECK(one.orders == four.orders);
	}
}

TEST_CASE("FASE 3 MT: fast-fail de cais parcial deterministico em 1 e 4 threads") {
	const Result one = run_partial_port(1);
	const Result four = run_partial_port(4);
	// O cais do vendedor limita o lote a 5 t e o resto (15 t) fica bloqueado.
	CHECK(one.shipments > 0);
	CHECK(one.tons > 0.0);
	CHECK(one.tons < 20.0);
	CHECK(one.port_blocked_total > 0.0);
	CHECK(one.seller_port_used > 0.0);
	CHECK(one.digest == four.digest);
	CHECK(one.shipments == four.shipments);
	CHECK(one.tons == four.tons);
	CHECK(one.value == four.value);
	CHECK(one.port_blocked_total == four.port_blocked_total);
	CHECK(one.seller_port_used == four.seller_port_used);
	CHECK(one.orders == four.orders);
}
