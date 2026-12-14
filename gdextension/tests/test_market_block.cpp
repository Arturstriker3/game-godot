// FASE Blocos / F0.2 - fumaca do bloco B4 (Mercado) com a fixture
// market_3c.json (1 nacao, 3 cidades, 2 bens, porto e frota minimos).
//
// F8.5 - COBERTURA: a fixture market_full.json (3 nacoes, 5 cidades, cesta
// alimentar, 3 portos e frota) exercita por portas publicas as camadas que a
// fumaca nao alcancava: `trade_food`, `trade_goods`, `phase_national`,
// `phase_world` (spot e contrato B2B), arbitragem (`trade_arbitrage`),
// `phase_prices` (produtor e importacao) e `phase_clamp`. Os casos assertam
// invariantes (conservacao de massa e de dinheiro, passo diario, bloqueio por
// caixa/cais), nunca a calibracao: a fixture e' andaime de teste, nao dado de
// jogo. Ver docs/economy/blocks/README.md (7.25).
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

#include "sim/blocks/market/trade_payment.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <cmath>
#include <string>

using doctest::Approx;

namespace {

// B4: o pagamento quantiza UMA vez (doc money_int64 §4.6). Durante a leva o
// saldo do mundo pode variar até 1 tick por evento de pagamento; a tolerância
// declarada é |Δmoney_total| <= M0 × 1e-9 (na prática, dezenas de ticks).
double cash_tolerance(double money) {
	return std::max(1e-6, std::abs(money) * 1e-9);
}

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
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

// ---------------------------------------------------------------------------
// F8.5 - cobertura do bloco Mercado (fixture market_full.json).
//
// Cada caso monta o mundo de novo (BlockWorld e' dono do estado) e chama as
// MESMAS portas do jogo: `prologue` (preco de abertura e indices) e as fases
// publicas do bloco. Nenhum numero abaixo e' dado de simulacao: os valores da
// fixture existem para o invariante ser verificavel no papel.
// ---------------------------------------------------------------------------

namespace {

int shipment_count_to(const ogs::WorldState& ws, const std::string& city,
		int product) {
	int count = 0;
	for (const ogs::Shipment& shipment : ws.in_transit) {
		if (shipment.to_city == city && shipment.product == product) {
			++count;
		}
	}
	return count;
}

double order_tons(const ogs::WorldState& ws, const std::string& to,
		int product) {
	double total = 0.0;
	for (const ogs::TradeOrder& order : ws.last_orders) {
		if (order.to_city == to && order.product == product) {
			total += order.amount;
		}
	}
	return total;
}

double order_tariff(const ogs::WorldState& ws, const std::string& to,
		int product) {
	double total = 0.0;
	for (const ogs::TradeOrder& order : ws.last_orders) {
		if (order.to_city == to && order.product == product) {
			total += order.tariff;
		}
	}
	return total;
}

// Massa do produto no mundo: estoque de todas as cidades + carga em transito.
double world_mass(const ogs::WorldState& ws, int product) {
	double total = 0.0;
	for (const ogs::City& city : ws.cities) {
		total += city.markets[product].stock;
	}
	for (const ogs::Shipment& shipment : ws.in_transit) {
		if (shipment.product == product) {
			total += shipment.amount;
		}
	}
	return total;
}

} // namespace

TEST_CASE("mercado: market_full declara nacoes, cesta, portos e flags") {
	ogs::test::BlockWorld world("market_full.json");

	CHECK(world.ws.products == 3);
	REQUIRE(world.ws.food_products.size() == 1);
	CHECK(world.product("wheat") == world.ws.food_products[0]);
	CHECK(world.product("planks") == 1);
	CHECK(world.product("furniture") == 2);
	CHECK(world.ws.cities.size() == 5);
	CHECK(world.ws.ports.size() == 3);
	CHECK(world.ws.external_rework.national_layer);
	CHECK(world.ws.external_rework.world_trade);
	CHECK(world.ws.external_rework.b2b_v1);
	CHECK(world.ws.external_rework.port_budget);
	// A necessidade de comida e' declarada (a renda nao roda neste mundo).
	CHECK(world.city("AGRA").pop.need == Approx(30.0));
	CHECK(world.city("PORTUS").pop.need == Approx(150.0));
	REQUIRE(world.ws.fleets.count("AAA") == 1);
	CHECK(world.ws.fleets.at("AAA").trucks == Approx(40.0));
}

TEST_CASE("mercado: trade_food move comida e conserva estoque e dinheiro") {
	ogs::test::BlockWorld world("market_full.json");
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	ogs::City& agra = world.city("AGRA");
	ogs::City& portus = world.city("PORTUS");
	const double seller_before = agra.markets[wheat].stock;

	world.core.prologue();
	const double money_before = world.core.money_total();
	const double mass_before = world_mass(world.ws, wheat);
	world.core.phase_trade();

	// PORTUS precisa de 150 t/dia e cobre 3 dias; AGRA tem 500 t e precisa de
	// 30 t/dia, entao o lote e' o alvo de cobertura (450 t), e nao o excedente.
	const double shipped = shipped_to(world.ws, "PORTUS", wheat);
	CHECK(shipped == Approx(450.0));
	CHECK(shipment_count_to(world.ws, "PORTUS", wheat) == 1);
	CHECK(agra.markets[wheat].stock == Approx(seller_before - shipped));
	CHECK(portus.imported[wheat] == Approx(shipped));
	CHECK(world_mass(world.ws, wheat) == Approx(mass_before));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: trade_goods conserva estoque, dinheiro e tarifa zero") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& portus = world.city("PORTUS");

	world.core.prologue();
	const double money_before = world.core.money_total();
	const double mass_before = world_mass(world.ws, planks);
	world.core.phase_trade();

	// PORTUS_FURN pede 4 t/dia x 1,5 = 6 t/dia de planks; alvo de 3 dias = 18.
	const double shipped = shipped_to(world.ws, "PORTUS", planks);
	CHECK(shipped == Approx(18.0));
	CHECK(shipment_count_to(world.ws, "PORTUS", planks) == 1);
	CHECK(via.markets[planks].stock == Approx(400.0 - shipped));
	CHECK(portus.imported[planks] == Approx(shipped));
	CHECK(world_mass(world.ws, planks) == Approx(mass_before));

	// Ordem domestica entre VIA e PORTUS, sem tarifa declarada (gancho
	// politico zerado neste bloco).
	REQUIRE(order_tons(world.ws, "PORTUS", planks) == Approx(shipped));
	CHECK(order_tariff(world.ws, "PORTUS", planks) == 0.0);
	bool found = false;
	for (const ogs::TradeOrder& order : world.ws.last_orders) {
		if (order.to_city == "PORTUS" && order.product == planks) {
			found = true;
			CHECK(order.from_city == "VIA");
			CHECK(order.amount == Approx(shipped));
		}
	}
	CHECK(found);
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: tarifa declarada no par domestico e' paga e conserva dinheiro") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& portus = world.city("PORTUS");

	// Tarifa de 10% no par AAA -> AAA (mesma porta do `set_tariff` do jogo).
	ogs::Tariff tariff;
	tariff.buyer = "AAA";
	tariff.seller = "AAA";
	tariff.product = "planks";
	tariff.rate = 0.10;
	world.ws.tariffs.push_back(tariff);
	world.core.rebuild_tariff_lookup();

	world.core.prologue();
	const double money_before = world.core.money_total();
	world.core.phase_trade();

	const double tariff_paid = order_tariff(world.ws, "PORTUS", planks);
	CHECK(tariff_paid > 0.0);
	// A tarifa e' ad valorem sobre (origem + frete) = import_value do bem; o
	// comprador paga e o proprio governo recebe (o dinheiro nao e' criado).
	// B4: tarifa e `import_value` são ticks quantizados na porta; a relação
	// ad valorem fecha a menos de 1 tick (1e-4 unidade) — tolerância declarada.
	CHECK(std::abs(tariff_paid - 0.10 * ogs::port_to_double(
		portus.import_value[planks])) <= 1e-4);
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: phase_national (B2B) agenda lote e conserva dinheiro") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& portus = world.city("PORTUS");

	world.core.prologue();
	const double money_before = world.core.money_total();
	const double mass_before = world_mass(world.ws, planks);
	world.core.phase_national();

	const double shipped = shipped_to(world.ws, "PORTUS", planks);
	CHECK(shipped == Approx(18.0));
	// O contrato B2B move ate UM dia de fluxo (min(fluxo, gap)); o spot cobre o
	// resto do alvo de cobertura. Os dois lotes conservam a massa.
	CHECK(world.core.b2b_matched_national_today()[planks] == Approx(6.0));
	CHECK(world.core.b2b_posted_today()[planks] == Approx(9.0));
	// Demanda postada = fluxo diario de TODOS os compradores do produto
	// (PORTUS 6 + BORE 3), inclusive os que so' a camada mundial atende.
	CHECK(world.core.b2b_demand_today()[planks] == Approx(9.0));
	CHECK(via.markets[planks].stock == Approx(400.0 - shipped));
	CHECK(portus.imported[planks] == Approx(shipped));
	CHECK(world_mass(world.ws, planks) == Approx(mass_before));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
	// FOB + frete do contrato fecham o valor pago (CIF), ao centavo.
	const double matched =
		world.core.b2b_matched_value_national_today()[planks];
	const double fob = world.core.b2b_matched_fob_national_today()[planks];
	const double freight =
		world.core.b2b_matched_freight_national_today()[planks];
	CHECK(matched > 0.0);
	CHECK(matched == Approx(fob + freight).epsilon(1e-9));
}

TEST_CASE("mercado: B2B bloqueia por caixa sem mover estoque nem dinheiro") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& portus = world.city("PORTUS");
	// Comprador sem caixa de firma e sem orcamento: o contrato (firma +
	// governo) nao tem de onde pagar.
	portus.firm_cash = ogs::port_to_money(0.0);
	portus.government_budget = ogs::port_to_money(0.0);

	world.core.prologue();
	const double money_before = world.core.money_total();
	world.core.phase_national();

	CHECK(shipped_to(world.ws, "PORTUS", planks) == 0.0);
	CHECK(world.city("VIA").markets[planks].stock == Approx(400.0));
	CHECK(world.core.b2b_matched_national_today()[planks] == 0.0);
	CHECK(world.core.b2b_blocked_cash_today()[planks] == Approx(6.0));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: B2B mundial bloqueia pelo cais e entrega so' o resto") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& cella = world.city("CELLA");

	world.core.prologue();
	const double money_before = world.core.money_total();
	world.core.phase_national();
	world.core.phase_world();

	// O cais de CCC (10 t/dia) reserva 9 t para a comida da propria cidade
	// (pop 10 mil x 0,0003 x 3 dias); sobra 1 t. O contrato B2B quer 3 t:
	// entrega 1 e bloqueia 2 no cais -- nao ha' lote parcial inventado.
	CHECK(shipped_to(world.ws, "BORE", planks) == Approx(1.0));
	CHECK(shipment_count_to(world.ws, "BORE", planks) == 1);
	CHECK(world.core.b2b_matched_world_today()[planks] == Approx(1.0));
	CHECK(world.core.b2b_blocked_port_today()[planks] == Approx(2.0));
	CHECK(cella.markets[planks].stock == Approx(399.0));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: arbitragem compra barato e conserva dinheiro") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& portus = world.city("PORTUS");

	// Preco de ABERTURA: VIA barata (40) e PORTUS cara (100). A compra usa a
	// escada do preco de abertura dos dois lados. CELLA fica cara para que a
	// oferta escolhida seja unica (determinismo do caso).
	via.markets[planks].price = 40.0;
	portus.markets[planks].price = 100.0;
	world.city("CELLA").markets[planks].price = 200.0;
	ogs::PricesRework flags;
	flags.arbitrage = true;
	flags.arb_sell = false;  // isola a perna de COMPRA (R4b-1)
	world.core.set_prices_rework(flags);

	world.core.prologue();
	// Falta real do dia no comprador (efetiva > demanda) e sem transito.
	portus.markets[planks].effective = 10.0;
	portus.markets[planks].demand = 0.0;
	const double money_before = world.core.money_total();
	world.core.trade_arbitrage();

	const double shipped = shipped_to(world.ws, "PORTUS", planks);
	CHECK(shipped == Approx(10.0));
	CHECK(via.markets[planks].stock == Approx(400.0 - shipped));
	bool bought_from_via = false;
	for (const ogs::TradeOrder& order : world.ws.last_orders) {
		if (order.to_city == "PORTUS" && order.product == planks) {
			bought_from_via = order.from_city == "VIA";
		}
	}
	CHECK(bought_from_via);
	CHECK(world.core.arb_stats().shipments_today == 1);
	CHECK(world.core.arb_stats().tons_today == Approx(shipped));
	// O debito do comprador e o credito (bens + frete) do vendedor fecham.
	CHECK(world.core.arb_stats().debit_sum
		== Approx(world.core.arb_stats().credit_sum).epsilon(1e-9));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: arbitragem ignora spread abaixo do piso") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	REQUIRE(planks >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& portus = world.city("PORTUS");

	// Entrega 99 + frete contra 100 de referencia local: 1% < piso de 5%.
	via.markets[planks].price = 99.0;
	portus.markets[planks].price = 100.0;
	world.city("CELLA").markets[planks].price = 200.0;
	ogs::PricesRework flags;
	flags.arbitrage = true;
	flags.arb_sell = false;
	world.core.set_prices_rework(flags);

	world.core.prologue();
	portus.markets[planks].effective = 10.0;
	portus.markets[planks].demand = 0.0;
	const double money_before = world.core.money_total();
	world.core.trade_arbitrage();

	CHECK(shipped_to(world.ws, "PORTUS", planks) == 0.0);
	CHECK(world.core.arb_stats().shipments_today == 0);
	CHECK(via.markets[planks].stock == Approx(400.0));
	CHECK(std::abs(world.core.money_total() - money_before) < cash_tolerance(money_before));
}

TEST_CASE("mercado: phase_prices disciplina produtor e cidade sem produtor") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	const int wheat = world.product("wheat");
	REQUIRE(planks >= 0);
	REQUIRE(wheat >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& portus = world.city("PORTUS");

	// PORTUS nao tem produtor de planks: a cotacao vem do CIF da importacao.
	portus.import_price[planks] = 50.0;
	portus.imported[planks] = 1.0;
	world.core.prologue();
	world.core.phase_prices();

	// Alvo 50, suavizacao de 20%: 60 + (50 - 60) * 0,20 = 58 (dentro do passo).
	CHECK(portus.markets[planks].price == Approx(58.0));
	// Sem importacao do dia nao se inventa cotacao.
	CHECK(portus.markets[wheat].price == Approx(40.0));
	// VIA tem produtor: custo (opex/capacidade = 4) fica abaixo do base, entao
	// o alvo e' base x (1 + markup 0,08) = 64,8 e o passo diario de 60,96.
	CHECK(via.markets[planks].price == Approx(60.96));
}

TEST_CASE("mercado: phase_clamp limita ao passo diario nos dois sentidos") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	const int wheat = world.product("wheat");
	REQUIRE(planks >= 0);
	REQUIRE(wheat >= 0);
	ogs::City& via = world.city("VIA");
	ogs::City& agra = world.city("AGRA");
	ogs::City& portus = world.city("PORTUS");

	world.core.prologue();
	via.markets[planks].price = 1000.0;
	portus.markets[wheat].price = 0.5;
	agra.markets[wheat].price = 41.0;  // dentro da banda: nao muda
	world.core.phase_clamp();

	// Passo = max(5% do base, 6% da abertura): planks 3,6; wheat 2,4.
	CHECK(via.markets[planks].price == Approx(63.6));
	CHECK(portus.markets[wheat].price == Approx(37.6));
	CHECK(agra.markets[wheat].price == Approx(41.0));
	// Idempotente: o mesmo passo do dia nao acumula.
	world.core.phase_clamp();
	CHECK(via.markets[planks].price == Approx(63.6));
	CHECK(portus.markets[wheat].price == Approx(37.6));
}

TEST_CASE("mercado: prices_cost le a base de custo das cidades do bloco") {
	ogs::test::BlockWorld world("market_full.json");
	const int planks = world.product("planks");
	const int furniture = world.product("furniture");
	REQUIRE(planks >= 0);
	REQUIRE(furniture >= 0);
	ogs::City& portus = world.city("PORTUS");
	ogs::City& via = world.city("VIA");
	ogs::Building* furn = world.building("PORTUS_FURN");
	ogs::Building* saw = world.building("VIA_SAW");
	REQUIRE(furn != nullptr);
	REQUIRE(saw != nullptr);

	world.core.prologue();
	const ogs::UnitCostParts parts = world.core.unit_cost_parts(portus,
		furniture, ogs::PriceSource::Market,
		ogs::LaborCostSource::LegacyNominal);
	CHECK(parts.industrial);
	CHECK(parts.capacity == Approx(furn->capacity));
	// Legado: folha OBSERVADA / capacidade e insumo = preco x input_per_output.
	CHECK(parts.labor_opex
		== Approx((furn->workers * furn->wage
			+ ogs::port_to_double(furn->opex)) / furn->capacity));
	CHECK(parts.input == Approx(planks >= 0
		? portus.markets[planks].price * furn->input_per_output : 0.0));
	CHECK(parts.power == Approx(portus.power_cost_per_value
		* world.ws.base_prices[furniture]));
	CHECK(world.core.unit_variable_cost(portus, furniture,
		ogs::PriceSource::Market, ogs::LaborCostSource::LegacyNominal)
		== Approx(parts.labor_opex + parts.input + parts.power));

	// O predio isolado le a MESMA base do agregado.
	CHECK(world.core.building_unit_input_cost(portus, *furn, furn->recipe,
		0.0, ogs::PriceSource::Market) == Approx(parts.input));
	CHECK(world.core.building_unit_labor_opex(portus, *furn,
		ogs::LaborCostSource::LegacyNominal) == Approx(parts.labor_opex));

	// Produtor primario sem receita: sem insumo e sem energia industrial.
	const ogs::UnitCostParts saw_parts = world.core.unit_cost_parts(via,
		planks, ogs::PriceSource::Market, ogs::LaborCostSource::LegacyNominal);
	CHECK_FALSE(saw_parts.industrial);
	CHECK(saw_parts.input == 0.0);
	CHECK(saw_parts.power == 0.0);
	CHECK(saw_parts.labor_opex
		== Approx((saw->workers * saw->wage
			+ ogs::port_to_double(saw->opex)) / saw->capacity));

	// `OpenSnapshot` congela o preco de ABERTURA; `Market` le o corrente.
	portus.markets[planks].price = 70.0;
	CHECK(world.core.unit_input_cost(portus, furniture,
		ogs::PriceSource::Market) == Approx(70.0 * furn->input_per_output));
	CHECK(world.core.unit_input_cost(portus, furniture,
		ogs::PriceSource::OpenSnapshot)
		== Approx(60.0 * furn->input_per_output));
}

TEST_CASE("B4: lote em ticks - debito do comprador == bens + frete + tarifa") {
	using ogs::Money;
	using ogs::port_to_double;
	// Caso do dia 0: tres componentes com fracao de tick (o que o pagador
	// debitava era a soma em double, nao os ticks creditados).
	const double goods = 0.01234567;
	const double freight = 0.02345678;
	const double tariff = 0.00123456;
	const double paid = goods + freight + tariff;
	const double firm = 0.0201;
	const double gov = 0.0102;
	const double savings = paid - firm - gov;

	SUBCASE("orcamento folgado: as duas reparticoes fecham no mesmo Money") {
		const ogs::market::TradePayment payment =
			ogs::market::split_trade_payment(paid, goods, freight, tariff,
				firm, gov, savings, 1000.0);
		CHECK(payment.debited() == payment.credited());
		CHECK(payment.credited().ticks > 0);
		CHECK(payment.government <= Money::from_units_floor(1000.0));
		// Cada componente fica a menos de 1 tick do seu valor em double.
		CHECK(std::abs(ogs::port_to_double(payment.goods) - goods) < 1e-4);
		CHECK(std::abs(ogs::port_to_double(payment.freight) - freight) < 1e-4);
		CHECK(std::abs(ogs::port_to_double(payment.tariff) - tariff) < 1e-4);
	}

	SUBCASE("orcamento no osso: a fatia do governo cabe no caixa") {
		// O governo era quem cobria o resto; a fatia em ticks e' presa a
		// floor(orcamento) e o excedente de <1 tick vai para a firma.
		const double budget = 0.0100;
		const ogs::market::TradePayment payment =
			ogs::market::split_trade_payment(paid, goods, freight, tariff,
				firm, budget, savings, budget);
		CHECK(payment.debited() == payment.credited());
		CHECK(ogs::port_to_double(payment.government) <= budget);
		CHECK(payment.government.ticks <= 100);
	}

	SUBCASE("caixa fracionario: o teto e' floor, nunca arredonda para cima") {
		// Caixa de 7 ticks e pedido de 7,5: o debito maximo e' 7 ticks.
		const Money spend = ogs::port_to_money_bounded(0.00075, 0.0007);
		CHECK(spend.ticks == 7);
		CHECK(ogs::port_to_double(spend) <= 0.0007);
	}
}

TEST_CASE("B4: lote credita so' o efetivo quando a firma paga menos") {
	using ogs::Money;
	using ogs::port_to_double;
	// Mesmo lote do caso acima, com a firma pagando 0,046 tick a menos que o
	// pedido (fracao que o saque do claim deixa com o pagador). Antes, o
	// vendedor recebia o lote cheio e a diferenca virava dinheiro criado.
	const double goods = 0.01234567;
	const double freight = 0.02345678;
	const double tariff = 0.00123456;
	const double paid = goods + freight + tariff;
	const double firm = 0.0201;
	const double gov = 0.0102;
	const double savings = paid - firm - gov;
	ogs::market::TradePayment payment =
		ogs::market::split_trade_payment(paid, goods, freight, tariff,
			firm, gov, savings, 1000.0);
	const ogs::market::TradePayment requested = payment;
	REQUIRE(payment.firm.ticks > 0);

	SUBCASE("pagamento cheio: o lote nao muda") {
		const double refund = ogs::market::cap_trade_payment(payment,
			ogs::port_to_double(payment.firm), payment.savings, goods, freight,
			tariff);
		CHECK(refund == 0.0);
		CHECK(payment.firm == requested.firm);
		CHECK(payment.credited() == requested.credited());
	}

	SUBCASE("firma paga fracao de tick a menos: credito cai para o efetivo") {
		const double firm_paid =
			ogs::port_to_double(requested.firm) - 0.0000046;
		const double refund = ogs::market::cap_trade_payment(payment,
			firm_paid, payment.savings, goods, freight, tariff);
		const Money effective = Money::from_units_floor(firm_paid);
		// O credito acompanha o efetivo e a fracao volta ao pagador.
		CHECK(payment.firm == effective);
		CHECK(refund > 0.0);
		CHECK(refund == Approx(firm_paid - ogs::port_to_double(effective)));
		CHECK(payment.debited() == payment.credited());
		CHECK(payment.credited()
			== requested.credited() - Money::from_ticks(1));
	}

	SUBCASE("poupanca paga menos: o lote tambem encolhe") {
		const double firm_paid = ogs::port_to_double(requested.firm);
		const Money charged = payment.savings - Money::from_ticks(1);
		const double refund = ogs::market::cap_trade_payment(payment,
			firm_paid, charged, goods, freight, tariff);
		CHECK(refund == 0.0);
		CHECK(payment.savings == charged);
		CHECK(payment.debited() == payment.credited());
		CHECK(payment.credited()
			== requested.credited() - Money::from_ticks(1));
	}
}
