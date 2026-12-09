// FASE Blocos / F0.2 - fumaca do bloco B4 (Mercado) com a fixture
// market_3c.json (1 nacao, 3 cidades, 2 bens, porto e frota minimos).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `phase_prices` reage a demanda efetiva e respeita o passo diario;
//   * `phase_trade` (que chama `trade_food` + `trade_goods`) move o estoque
//     entre cidades, agenda o embarque e conserva o dinheiro.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e serve so
// para provar que o mundo de bloco roda em milissegundos, sem o boot do mundo
// real. Ver docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_world.h"

#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

double shipped_to(const ogs::WorldState& ws, const std::string& city,
		int product) {
	double total = 0.0;
	for (const ogs::Shipment& shipment : ws.in_transit) {
		if (shipment.to_city == city && shipment.product == product) {
			total += shipment.amount;
		}
	}
	return total;
}

} // namespace

TEST_CASE("mercado: fixture market_3c carrega 3 cidades, 2 bens e frota") {
	ogs::test::BlockWorld world("market_3c.json");

	CHECK(world.ws.products == 2);
	CHECK(world.ws.cities.size() == 3);
	CHECK(world.product("wheat") == 0);
	CHECK(world.product("planks") == 1);
	CHECK(world.city("AGRA").markets[world.product("wheat")].stock
		== Approx(500.0));
	CHECK(world.city("PORTUS").simulation_population == Approx(500000.0));
	REQUIRE(world.ws.ports.size() == 1);
	CHECK(world.ws.ports[0].nation == "AAA");
	REQUIRE(world.ws.fleets.count("AAA") == 1);
	CHECK(world.ws.fleets.at("AAA").trucks == Approx(10.0));
}

TEST_CASE("mercado: phase_prices reage e respeita o passo diario") {
	ogs::test::BlockWorld world("market_3c.json");
	const int wheat = world.product("wheat");
	REQUIRE(wheat == 0);
	ogs::City& agra = world.city("AGRA");
	ogs::City& portus = world.city("PORTUS");
	const double open_agra = agra.markets[wheat].price;
	const double open_portus = portus.markets[wheat].price;
	// Demanda efetiva acima do disponivel: o preco da cidade com produtor
	// sobe, limitado ao passo diario (5% do base ou 6% da abertura).
	agra.markets[wheat].effective = 1000.0;
	world.core.prologue();
	world.core.phase_prices();

	const double step = std::max(
		world.ws.base_prices[wheat] * 0.05,
		open_agra * ogs::kPriceMaxDailyMove);
	CHECK(agra.markets[wheat].price > open_agra);
	CHECK(agra.markets[wheat].price <= open_agra + step + 1e-9);
	// Cidade sem produtor e sem importacao do dia nao inventa cotacao.
	CHECK(portus.markets[wheat].price == Approx(open_portus));
}

TEST_CASE("mercado: phase_trade move estoque e conserva dinheiro") {
	ogs::test::BlockWorld world("market_3c.json");
	const int wheat = world.product("wheat");
	REQUIRE(wheat == 0);
	ogs::City& agra = world.city("AGRA");
	ogs::City& portus = world.city("PORTUS");
	const double seller_stock_before = agra.markets[wheat].stock;
	// O predio PORTUS_BOARD pede 10 t x 2,0 = 20 t/dia de wheat; alvo de
	// cobertura de 3 dias (60 t) e' o lote esperado.
	const double daily = 20.0;
	const double expected = daily * world.ws.inventory_cover_days;

	world.core.prologue();
	const double money_before = world.core.money_total();
	world.core.phase_trade();

	const double shipped = shipped_to(world.ws, "PORTUS", wheat);
	CHECK(shipped == Approx(expected));

	// O estoque do vendedor cai exatamente o que saiu e o comprador registra
	// a importacao do dia.
	CHECK(agra.markets[wheat].stock
		== Approx(seller_stock_before - shipped));
	CHECK(portus.imported[wheat] == Approx(shipped));
	REQUIRE(world.ws.last_orders.size() == 1);
	CHECK(world.ws.last_orders[0].from_city == "AGRA");
	CHECK(world.ws.last_orders[0].to_city == "PORTUS");

	// O pagamento da carga + frete conserva o dinheiro do mundo.
	CHECK(std::abs(world.core.money_total() - money_before) < 1e-6);
}
