// R6a (rework.basket_split) — repartição corrigida da cesta alimentar.
//
// Prova a passada isolada (`SimCore::consume_food_basket_split`, chamada por
// `phase_income` só com a flag ON) no mundo de bolso:
//   a) alocação proporcional pura soma N e conserva estoque/dinheiro;
//   b) cap de estoque não some: Sigma x = min(N, A) e estoque zero sai do ativo;
//   c) orçamento corta na ordem de custo/caloria crescente com desempate por slot;
//   d) conservação de massa e de dinheiro (estoque_antes - depois = Sigma q;
//      gasto = Sigma q_i p_i <= B);
//   e) bordas: A=0, produto único, orçamento zero, N=0, preço inválido e
//      produto duplicado tratado como conjunto.
//
// Os fatores e preços abaixo são parâmetros do TESTE (o fixture é um mundo de
// bolso sem dado de jogo); nenhum número de simulação é introduzido.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_constants.h"

#include <cmath>
#include <vector>

using doctest::Approx;

namespace {

constexpr int kCityIndex = 0;

void configure_basket(ogs::test::PocketWorld& world,
		const std::vector<int>& products,
		const std::vector<double>& factors) {
	REQUIRE(products.size() == factors.size());
	world.ws.food_products = products;
	world.ws.food_factors = factors;
	for (ogs::City& city : world.ws.cities) {
		city.pop.desired_by_category.assign(products.size(), 0.0);
		city.pop.consumed_by_category.assign(products.size(), 0.0);
	}
}

ogs::CityAccumScratch make_scratch(const ogs::WorldState& ws) {
	ogs::CityAccumScratch scratch;
	const std::size_t count = static_cast<std::size_t>(ws.products);
	scratch.consumed_total.assign(count, 0.0);
	scratch.consumed_today.assign(count, 0.0);
	scratch.n_products = count;
	return scratch;
}

void seed_market(ogs::City& city, int product, double stock, double price) {
	city.markets[product].stock = stock;
	city.markets[product].price = price;
}

double stock_of(const ogs::City& city, int product) {
	return city.markets[product].stock;
}

}  // namespace

TEST_CASE("R6a basket_split: alocacao proporcional pura soma N") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	configure_basket(world, {wheat, meat}, {1.0, 0.5});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 10.0);
	seed_market(city, meat, 1000.0, 20.0);
	const double wheat_before = stock_of(city, wheat);
	const double meat_before = stock_of(city, meat);

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	// A_wheat = 1000, A_meat = 500: x = 66,667 / 33,333 t-eq.
	const double x_wheat = 100.0 * (1000.0 / 1500.0);
	const double x_meat = 100.0 * (500.0 / 1500.0);
	const double q_wheat = x_wheat;          // fator 1, scale 1
	const double q_meat = x_meat / 0.5;      // fator 0,5, scale 1
	CHECK(consumed == Approx(100.0).epsilon(1e-9));
	CHECK(wheat_before - stock_of(city, wheat) == Approx(q_wheat).epsilon(1e-9));
	CHECK(meat_before - stock_of(city, meat) == Approx(q_meat).epsilon(1e-9));
	CHECK(spend == Approx(q_wheat * 10.0 + q_meat * 20.0).epsilon(1e-9));
	CHECK(spend <= 1.0e9);
	// `desired` é o desejo físico; `effective` é só a quantidade financiada.
	CHECK(city.markets[wheat].desired == Approx(q_wheat).epsilon(1e-9));
	CHECK(city.markets[meat].desired == Approx(q_meat).epsilon(1e-9));
	CHECK(city.markets[wheat].effective == Approx(q_wheat).epsilon(1e-9));
	CHECK(city.markets[meat].effective == Approx(q_meat).epsilon(1e-9));
	CHECK(city.markets[wheat].latent == Approx(0.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[0] == Approx(q_wheat).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[1] == Approx(q_meat).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: cap de estoque soma min(N, A) sem perder sobra") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	const int oil = world.product("oil");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	REQUIRE(oil >= 0);
	configure_basket(world, {wheat, meat, oil}, {1.0, 1.0, 2.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 10.0, 10.0);
	seed_market(city, meat, 100.0, 10.0);
	seed_market(city, oil, 0.0, 10.0);  // estoque zero: sai do ativo

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 200.0, budget,
		consumed, spend, scratch);

	// A = 10 + 100 = 110 < N: cada produto compra o estoque inteiro.
	CHECK(consumed == Approx(110.0).epsilon(1e-9));
	CHECK(stock_of(city, wheat) == Approx(0.0).epsilon(1e-12));
	CHECK(stock_of(city, meat) == Approx(0.0).epsilon(1e-12));
	CHECK(stock_of(city, oil) == Approx(0.0).epsilon(1e-12));
	CHECK(city.pop.consumed_by_category[0] == Approx(10.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[1] == Approx(100.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[2] == Approx(0.0).epsilon(1e-12));
	// O produto sem estoque não recebe desejo nem compra.
	CHECK(city.markets[oil].desired == Approx(0.0).epsilon(1e-12));
	CHECK(city.markets[oil].effective == Approx(0.0).epsilon(1e-12));
}

TEST_CASE("R6a basket_split: orcamento corta por custo por caloria") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");  // slot 0, caro por caloria
	const int meat = world.product("meat");    // slot 1, barato por caloria
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	configure_basket(world, {wheat, meat}, {1.0, 1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 100.0);  // 100 XGS / cal
	seed_market(city, meat, 1000.0, 10.0);    //  10 XGS / cal
	const double wheat_before = stock_of(city, wheat);

	double budget = 500.0;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	// O alvo seria 50 t de cada; a ordem por custo/caloria compra o barato
	// primeiro e o caro fica sem orçamento.
	CHECK(consumed == Approx(50.0).epsilon(1e-9));
	CHECK(spend == Approx(500.0).epsilon(1e-9));
	CHECK(stock_of(city, meat) == Approx(950.0).epsilon(1e-9));
	CHECK(stock_of(city, wheat) == Approx(wheat_before).epsilon(1e-12));
	CHECK(city.markets[meat].effective == Approx(50.0).epsilon(1e-9));
	CHECK(city.markets[wheat].effective == Approx(0.0).epsilon(1e-12));
	// O desejo físico do caro continua publicado (sinal da IA).
	CHECK(city.markets[wheat].desired == Approx(50.0).epsilon(1e-9));
	CHECK(city.markets[wheat].latent == Approx(50.0).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: desempate de orcamento por slot") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	configure_basket(world, {wheat, meat}, {1.0, 1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 10.0);
	seed_market(city, meat, 1000.0, 10.0);

	double budget = 600.0;  // 50 t do slot 0 + 10 t do slot 1
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	CHECK(spend == Approx(600.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[0] == Approx(50.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[1] == Approx(10.0).epsilon(1e-9));
	CHECK(consumed == Approx(60.0).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: conserva massa e dinheiro") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	configure_basket(world, {wheat, meat}, {1.0, 0.5});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 40.0, 30.0);
	seed_market(city, meat, 60.0, 20.0);
	const double wheat_before = stock_of(city, wheat);
	const double meat_before = stock_of(city, meat);
	const double budget_before = 250.0;

	double budget = budget_before;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	const double q_wheat = wheat_before - stock_of(city, wheat);
	const double q_meat = meat_before - stock_of(city, meat);
	CHECK(q_wheat >= 0.0);
	CHECK(q_meat >= 0.0);
	CHECK(q_wheat <= wheat_before + 1e-12);
	CHECK(q_meat <= meat_before + 1e-12);
	CHECK(spend == Approx(q_wheat * 30.0 + q_meat * 20.0).epsilon(1e-9));
	CHECK(spend <= budget_before + 1e-12);
	CHECK(budget == Approx(budget_before - spend).epsilon(1e-9));
	CHECK(consumed == Approx(q_wheat * 1.0 + q_meat * 0.5).epsilon(1e-9));
	CHECK(scratch.consumed_total[static_cast<std::size_t>(wheat)]
		== Approx(q_wheat).epsilon(1e-9));
	CHECK(scratch.consumed_total[static_cast<std::size_t>(meat)]
		== Approx(q_meat).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: borda A=0 nao compra e publica desejo") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_basket(world, {wheat}, {1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 0.0, 10.0);

	double budget = 1000.0;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(0.0).epsilon(1e-12));
	CHECK(spend == Approx(0.0).epsilon(1e-12));
	CHECK(budget == Approx(1000.0).epsilon(1e-12));
	CHECK(stock_of(city, wheat) == Approx(0.0).epsilon(1e-12));
	CHECK(city.markets[wheat].desired == Approx(100.0).epsilon(1e-9));
	CHECK(city.markets[wheat].latent == Approx(100.0).epsilon(1e-9));
	CHECK(city.markets[wheat].effective == Approx(0.0).epsilon(1e-12));
}

TEST_CASE("R6a basket_split: produto unico limitado pelo estoque") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_basket(world, {wheat}, {1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 40.0, 10.0);

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	// min(N, A) = 40 t; fração = min(1, disponibilidade/N) = 0,4.
	CHECK(consumed == Approx(40.0).epsilon(1e-9));
	CHECK(stock_of(city, wheat) == Approx(0.0).epsilon(1e-12));
	CHECK(spend == Approx(400.0).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: orcamento zero nao compra nem pressiona preco") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_basket(world, {wheat}, {1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 10.0);

	double budget = 0.0;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(0.0).epsilon(1e-12));
	CHECK(spend == Approx(0.0).epsilon(1e-12));
	CHECK(budget == Approx(0.0).epsilon(1e-12));
	CHECK(stock_of(city, wheat) == Approx(1000.0).epsilon(1e-12));
	CHECK(city.markets[wheat].desired == Approx(100.0).epsilon(1e-9));
	CHECK(city.markets[wheat].latent == Approx(100.0).epsilon(1e-9));
	CHECK(city.markets[wheat].effective == Approx(0.0).epsilon(1e-12));
}

TEST_CASE("R6a basket_split: N=0 nao tem efeitos") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_basket(world, {wheat}, {1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 10.0);

	double budget = 1000.0;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 0.0, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(0.0).epsilon(1e-12));
	CHECK(spend == Approx(0.0).epsilon(1e-12));
	CHECK(budget == Approx(1000.0).epsilon(1e-12));
	CHECK(stock_of(city, wheat) == Approx(1000.0).epsilon(1e-12));
	CHECK(city.markets[wheat].desired == Approx(0.0).epsilon(1e-12));
	CHECK(city.markets[wheat].effective == Approx(0.0).epsilon(1e-12));
}

TEST_CASE("R6a basket_split: preco invalido sai do ativo") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	configure_basket(world, {wheat, meat}, {1.0, 1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 0.0);  // preço inválido
	seed_market(city, meat, 1000.0, 10.0);

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(100.0).epsilon(1e-9));
	CHECK(stock_of(city, wheat) == Approx(1000.0).epsilon(1e-12));
	CHECK(stock_of(city, meat) == Approx(900.0).epsilon(1e-9));
	CHECK(city.markets[wheat].desired == Approx(0.0).epsilon(1e-12));
	CHECK(city.markets[meat].desired == Approx(100.0).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: produto duplicado e tratado como conjunto") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int meat = world.product("meat");
	REQUIRE(wheat >= 0);
	REQUIRE(meat >= 0);
	// A lista repete o trigo: o primeiro slot vence e o segundo fica zerado.
	configure_basket(world, {wheat, wheat, meat}, {1.0, 1.0, 0.5});
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_market(city, wheat, 1000.0, 10.0);
	seed_market(city, meat, 1000.0, 20.0);

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(100.0).epsilon(1e-9));
	CHECK(city.pop.consumed_by_category[0] > 0.0);
	CHECK(city.pop.consumed_by_category[1] == Approx(0.0).epsilon(1e-12));
	CHECK(city.pop.consumed_by_category[2] > 0.0);
	// O estoque do trigo foi debitado UMA vez (não duas).
	CHECK(stock_of(city, wheat) == Approx(1000.0 - 100.0
		* (1000.0 / 1500.0)).epsilon(1e-9));
	CHECK(scratch.consumed_total[static_cast<std::size_t>(wheat)]
		== Approx(100.0 * (1000.0 / 1500.0)).epsilon(1e-9));
}

TEST_CASE("R6a basket_split: elasticidade por produto nao redistribui o corte") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_basket(world, {wheat}, {1.0});
	ogs::City& city = world.ws.cities[kCityIndex];
	// Preço = 2x o preço-base (40): scale = 2^-kPriceElasticityBasic.
	seed_market(city, wheat, 1000.0, 2.0 * world.ws.base_prices[wheat]);

	double budget = 1.0e9;
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, 100.0, budget,
		consumed, spend, scratch);

	const double scale = std::pow(
		2.0, -ogs::kPriceElasticityBasic);
	CHECK(consumed == Approx(100.0 * scale).epsilon(1e-9));
	// Limitação declarada: o corte por elasticidade não é redistribuído.
	CHECK(consumed < 100.0);
	CHECK(stock_of(city, wheat) > 0.0);
}
