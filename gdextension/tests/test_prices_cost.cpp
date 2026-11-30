// R4a0 - testes do custo variavel unitario (`sim/prices_cost.cpp`).
//
// Prova que o caminho LEGADO (Market + capacidade nominal) reproduz, expressao
// por expressao, o que `prices.cpp`/`production.cpp` faziam, e que a leitura
// OPERADA do R4a (D2/D3) diverge onde deve divergir. Nada aqui liga regra: as
// flags de `rework.prices` continuam sem efeito nesta sub-fase.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/prices_cost.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

ogs::City& city_ref(ogs::test::PocketWorld& world, const std::string& id) {
	return world.ws.cities[static_cast<std::size_t>(
		world.ws.city_lookup.at(id))];
}

} // namespace

TEST_CASE("R4a0: custo legado agregado reproduz prices.cpp bit a bit") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	const int timber = world.product("timber");
	ogs::City& portus = city_ref(world, "PORTUS");
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->capacity = 5.0;
	sawmill->output_scale = 1.0;
	sawmill->workers = 4.0;
	sawmill->jobs = 6.0;
	sawmill->wage = 2.0;
	sawmill->opex = 30.0;
	portus.markets[timber].price = 30.0;
	portus.power_cost_per_value = 0.02;

	// Mesmas expressoes e mesma ordem de soma do legado.
	const double labor = (4.0 * 2.0 + 30.0) / 5.0;
	const double input = 1.0 / 0.55 * 30.0;  // recipe.yield do fixture
	const double power = 0.02 * 60.0;        // base do planks
	const double expected = labor + input + power;

	const double value = world.core.unit_variable_cost(portus, planks,
		ogs::PriceSource::Market, ogs::LaborCostSource::LegacyNominal);
	CHECK(value == expected);

	// O predio isolado tambem reproduz as expressoes de production.cpp.
	CHECK(world.core.building_unit_labor_opex(portus, *sawmill,
		ogs::LaborCostSource::LegacyNominal) == (4.0 * 2.0 + 30.0) / 5.0);
	const double recipe_yield = 0.55;
	CHECK(world.core.building_unit_input_cost(portus, *sawmill,
		sawmill->recipe, recipe_yield, ogs::PriceSource::Market)
		== 1.0 / recipe_yield * 30.0);
	// Co-produto (receita de serragem) preservado: 0,12/0,55 * preco.
	portus.markets[world.product("sawdust")].price = 15.0;
	CHECK(world.core.building_unit_byproduct_revenue(portus, *sawmill,
		sawmill->recipe, recipe_yield, ogs::PriceSource::Market)
		== 0.12 / recipe_yield * 15.0);
}

TEST_CASE("R4a0: Market usa o fechamento e OpenSnapshot usa a abertura") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	const int timber = world.product("timber");
	ogs::City& portus = city_ref(world, "PORTUS");
	world.ws.cities[static_cast<std::size_t>(
		world.ws.city_lookup.at("PORTUS"))].markets[timber].price = 30.0;
	// O prologo captura os precos de ABERTURA antes de qualquer fase.
	world.core.prologue();
	portus.markets[timber].price = 40.0;

	CHECK(world.core.unit_input_cost(portus, planks,
		ogs::PriceSource::Market) == Approx(1.0 / 0.55 * 40.0));
	CHECK(world.core.unit_input_cost(portus, planks,
		ogs::PriceSource::OpenSnapshot) == Approx(1.0 / 0.55 * 30.0));
	CHECK(world.core.unit_input_cost(portus, planks,
		ogs::PriceSource::Market)
		!= world.core.unit_input_cost(portus, planks,
			ogs::PriceSource::OpenSnapshot));
}

TEST_CASE("R4a0: regua operada diverge da nominal na industria") {
	ogs::test::PocketWorld world;
	const int planks = world.product("planks");
	ogs::City& portus = city_ref(world, "PORTUS");
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->capacity = 5.0;
	sawmill->output_scale = 1.0;
	sawmill->workers = 2.0;
	sawmill->jobs = 6.0;
	sawmill->wage = 2.0;
	sawmill->opex = 30.0;
	sawmill->last_utilization = 0.50;
	portus.markets[world.product("timber")].price = 30.0;

	const double nominal = world.core.unit_labor_opex(portus, planks,
		ogs::LaborCostSource::LegacyNominal);
	// D2: numerador e denominador carregam `operating`; aqui a folha observada
	// (`workers`) e' menor que os empregos declarados (`jobs`), entao diverge.
	const double operated = world.core.unit_labor_opex(portus, planks,
		ogs::LaborCostSource::Operated);
	CHECK(nominal == Approx((2.0 * 2.0 + 30.0) / 5.0));
	CHECK(operated == Approx((6.0 * 2.0 + 30.0) / 5.0));
	CHECK(operated != Approx(nominal));
}

TEST_CASE("R4a0: primario usa a regua DECLARADA (D3) na leitura operada") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	ogs::City& agra = city_ref(world, "AGRA");
	ogs::Building* farm = world.building("AGRA_FARM");
	REQUIRE(farm != nullptr);
	farm->capacity = 10.0;
	farm->output_scale = 1.0;
	farm->workers = 4.0;
	farm->jobs = 8.0;
	farm->wage = 2.0;
	farm->opex = 20.0;

	// Sem deposito rastreado, `depth_opex_factor` = 1,0: a tabela declara
	// wheat = 7,5 empregos/t * 2,0 + 2,5 opex/t = 17,5.
	CHECK(world.core.unit_labor_opex(agra, wheat,
		ogs::LaborCostSource::Operated) == Approx(17.5));
	CHECK(world.core.unit_labor_opex(agra, wheat,
		ogs::LaborCostSource::LegacyNominal) == Approx((4.0 * 2.0 + 20.0) / 10.0));
}
