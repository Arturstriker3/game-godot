// H5 (D-ESC-21..30) — re-ancora da comida pelo PRECO RELATIVO.
//
// Prova, no mundo de bolso:
//   a) OFF e' inerte (preco-base e mercado intactos; fator efetivo 1,0);
//   b) ON multiplica base/mercado dos produtos de comida pelo k;
//   c) k <= 1 e k >= k_min (a ancora so' barateia e respeita o piso);
//   d) a solvencia da fazenda (custo/receita) ELEVA o k e declara a nacao que
//      fixa o piso;
//   e) a necessidade fisica nao muda: com orcamento suficiente o consumo do
//      dia continua igual a necessidade (piso nunca violado);
//   f) a identidade do §13.3 (comida/HCE com quantidade fixa) fecha o alvo ICP
//      com renda adequada: o `k_n` derivado leva o share medido ao alvo.
//
// Os numeros de preco/custo sao parametros do TESTE (mundo de bolso), nao dado
// de simulacao.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/food_price_anchor.h"
#include "sim/sim_constants.h"

#include <cmath>
#include <vector>

using doctest::Approx;

namespace {

constexpr int kCityIndex = 0;

void configure_food(ogs::test::PocketWorld& world, int product,
		double base_price) {
	world.ws.food_products = {product};
	world.ws.food_factors = {1.0};
	world.ws.base_prices[product] = base_price;
	for (ogs::City& city : world.ws.cities) {
		city.pop.desired_by_category.assign(1, 0.0);
		city.pop.consumed_by_category.assign(1, 0.0);
		city.markets[product].price = base_price;
		city.markets[product].stock = 1.0e9;
		city.suitability[product] = 1.0;
	}
}

// Fazenda primaria com receita = capacity * price e custo = jobs*wage + opex.
void add_farm(ogs::test::PocketWorld& world, int product, double capacity,
		double jobs, double wage, double opex) {
	ogs::Building farm;
	farm.id = "FARM-1";
	farm.city = world.ws.cities[kCityIndex].id;
	farm.output_product = product;
	farm.input_product = -1;
	farm.capacity = capacity;
	farm.jobs = jobs;
	farm.wage = wage;
	farm.opex = ogs::port_to_money(opex);
	farm.owner = "private";
	world.ws.buildings.push_back(farm);
}

ogs::CityAccumScratch make_scratch(const ogs::WorldState& ws) {
	ogs::CityAccumScratch scratch;
	const std::size_t count = static_cast<std::size_t>(ws.products);
	scratch.consumed_total.assign(count, 0.0);
	scratch.consumed_today.assign(count, 0.0);
	scratch.n_products = count;
	return scratch;
}

}  // namespace

TEST_CASE("H5: ancora OFF e' inerte e nao escala preco") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_food(world, wheat, 40.0);
	world.ws.day0_realistic = true;
	world.core.set_food_price_anchor(false, 0.5, 0.5);
	world.core.apply_food_price_anchor();

	CHECK(world.ws.base_prices[wheat] == Approx(40.0));
	CHECK(world.ws.cities[kCityIndex].markets[wheat].price
		== Approx(40.0));
	CHECK(world.ws.food_price_anchor_applied == Approx(1.0));
	CHECK_FALSE(world.ws.food_price_anchor_applied_done);
}

TEST_CASE("H5: fator ON escala base e mercado pelo k") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_food(world, wheat, 40.0);
	add_farm(world, wheat, 100.0, 100.0, 1.0, 100.0);
	world.ws.day0_realistic = true;
	world.core.set_food_price_anchor(true, 0.5, 0.5);
	world.core.apply_food_price_anchor();

	CHECK(world.ws.food_price_anchor_applied == Approx(0.5));
	CHECK(world.ws.base_prices[wheat] == Approx(20.0));
	CHECK(world.ws.cities[kCityIndex].markets[wheat].price
		== Approx(20.0));
	// A necessidade fisica nao muda.
	CHECK(ogs::kNeedPerCapita == Approx(0.0003));
	// O CPI usa a base re-escalada: preco/base continua 1.
	CHECK(world.ws.cities[kCityIndex].markets[wheat].price
		/ world.ws.base_prices[wheat] == Approx(1.0));
}

TEST_CASE("H5: solvencia da fazenda eleva o k e declara a nacao") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_food(world, wheat, 40.0);
	// receita = 100 * 40 = 4.000; custo = 100*1 + 3.100 = 3.200 -> 0,8.
	add_farm(world, wheat, 100.0, 100.0, 1.0, 3100.0);
	world.ws.day0_realistic = true;
	world.core.set_food_price_anchor(true, 0.5, 0.5);
	world.core.apply_food_price_anchor();

	CHECK(world.ws.food_price_anchor_solvency == Approx(0.8));
	CHECK(world.ws.food_price_anchor_applied == Approx(0.8));
	CHECK(world.ws.food_price_anchor_solvency_bound);
	CHECK_FALSE(world.ws.food_price_anchor_solvency_above_one);
	CHECK(std::string(world.ws.food_price_anchor_binding_nation)
		== world.ws.cities[kCityIndex].nation);
	CHECK(world.ws.base_prices[wheat] == Approx(32.0));
}

TEST_CASE("H5: k fica em [k_min, 1] e a fazenda ja' quebrada nao encarece") {
	using ogs::food_anchor::Resolution;
	using ogs::food_anchor::FarmRow;

	// k_min=0,5: o fator pedido abaixo do piso sobe para 0,5.
	Resolution low = ogs::food_anchor::resolve(0.2, 0.5, {});
	CHECK(low.factor == Approx(0.5));

	// configured > 1 e' tratado como 1 (a ancora so' barateia).
	Resolution high = ogs::food_anchor::resolve(1.5, 0.5, {});
	CHECK(high.factor == Approx(1.0));

	// Fazenda ja' no prejuizo no preco-base (custo/receita = 1,2): k=1,0 e o
	// residuo e' declarado.
	Resolution broken = ogs::food_anchor::resolve(
		0.5, 0.5, {FarmRow{"NGA", 100.0, 120.0}});
	CHECK(broken.factor == Approx(1.0));
	CHECK(broken.solvency_bound);
	CHECK(broken.solvency_above_one);
	CHECK(broken.binding_nation == "NGA");
}

TEST_CASE("H5: piso fisico preservado — consumo do dia = necessidade") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	configure_food(world, wheat, 40.0);
	add_farm(world, wheat, 100.0, 100.0, 1.0, 100.0);
	world.ws.day0_realistic = true;
	world.core.set_food_price_anchor(true, 0.5, 0.5);
	world.core.apply_food_price_anchor();

	ogs::City& city = world.ws.cities[kCityIndex];
	const double need = city.pop.population * ogs::kNeedPerCapita;
	const double budget_cap = need * city.markets[wheat].price;
	double budget = budget_cap;  // `budget` e' in/out: volta com o saldo
	double consumed = 0.0;
	double spend = 0.0;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.consume_food_basket_split(city, kCityIndex, need, budget,
		consumed, spend, scratch);

	CHECK(consumed == Approx(need).epsilon(1e-9));
	CHECK(spend <= budget_cap + 1e-9);
	// A quantidade e' a necessidade: o preco menor so' reduziu o gasto.
	CHECK(spend == Approx(need * 20.0).epsilon(1e-9));
}

TEST_CASE("H5: identidade comida/HCE fecha o alvo ICP com renda adequada") {
	using ogs::food_anchor::factor_for_share;
	using ogs::food_anchor::share_after_anchor;

	// NGA-like: comida = 30% do HCE, resto = 70%, alvo ICP = 20,1%.
	const double k_nga = factor_for_share(0.201, 0.30, 0.70);
	CHECK(k_nga == Approx(0.201 * 0.70 / (0.799 * 0.30)).epsilon(1e-9));
	CHECK(share_after_anchor(0.30, 0.70, k_nga)
		== Approx(0.201).epsilon(1e-9));

	// USA-like: comida = 14,1%, resto = 85,9%, alvo ICP = 6,8%.
	const double k_usa = factor_for_share(0.068, 0.141, 0.859);
	CHECK(share_after_anchor(0.141, 0.859, k_usa)
		== Approx(0.068).epsilon(1e-9));

	// Bordas: alvo zero/um, comida zero e resto zero nao dividem.
	CHECK(factor_for_share(0.0, 0.3, 0.7) == Approx(0.0));
	CHECK(factor_for_share(0.2, 0.0, 1.0) == Approx(0.0));
	CHECK(share_after_anchor(0.0, 1.0, 0.5) == Approx(0.0));
}
