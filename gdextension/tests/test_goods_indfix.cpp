// ESCALA §17.14 — leva 1 do fix da hibernacao/colapso da industria.
//
// Candidatas mecanicas implementadas juntas (todas atras de `day0_goods`):
//   1. C-IDLE-STOCK       — a mina que vende do estoque nao e' ociosa;
//   2. C-COAL-ROOT        — raiz pelo `kind` declarado (coal e' raw);
//   3. C-ROOT-STOCK       — raiz nao produz capacidade cheia com estoque cheio;
//   4. C-TRADE-COVERAGE   — insumo com cobertura < 0,5 publica `input_unavailable`;
//   5. C-INPUT-EFFECTIVE  — planta sem venda publica a demanda efetiva do insumo.
//
// Fixture `pocket_world` + mundos sinteticos; numeros de teste, nenhum dado de
// simulacao.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/goods_seed.h"
#include "sim/sim_core.h"
#include "sim/sim_constants.h"
#include "sim/world_state.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void add_recipe(ogs::WorldState& ws, const std::string& id, int output,
		double yield, const std::vector<int>& inputs, double jobs_per_ton) {
	ogs::Recipe recipe;
	recipe.id = id;
	recipe.output = output;
	recipe.yield = yield;
	recipe.input_count = static_cast<int>(inputs.size());
	for (std::size_t slot = 0; slot < inputs.size(); ++slot) {
		recipe.inputs[slot] = inputs[slot];
		recipe.input_qty[slot] = 1.0;
	}
	recipe.jobs_per_ton = jobs_per_ton;
	recipe.capital_per_capacity = 1000.0;
	recipe.education_mix[0] = 0.6;
	recipe.education_mix[1] = 0.3;
	recipe.education_mix[2] = 0.1;
	ws.recipes.push_back(recipe);
}

void add_city(ogs::WorldState& ws, const std::string& id,
		const std::string& nation, double population, double industry_jobs) {
	ogs::City city;
	city.id = id;
	city.nation = nation;
	city.simulation_population = population;
	city.pop.labor_force = population * 0.5;
	city.day0_industry_jobs_ilo = industry_jobs;
	city.day0_household_income = 1000000.0;
	city.day0_food_spend_value = 100000.0;
	ws.cities.push_back(city);
}

void enable_industry(ogs::test::PocketWorld& world) {
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(true);
}

ogs::Building* add_mine(ogs::test::PocketWorld& world,
		const std::string& id, const std::string& city_id, int product,
		double capacity) {
	ogs::Building mine;
	mine.id = id;
	mine.city = city_id;
	mine.owner = "private";
	mine.recipe = -1;
	mine.input_product = -1;
	mine.output_product = product;
	mine.capacity = capacity;
	mine.capital_per_capacity = 2000.0;
	mine.jobs = capacity;
	mine.workers = capacity;
	mine.utilization = 0.0;
	mine.output_scale = 1.0;
	mine.ramp_days = 0;
	mine.transition_days = 0;
	world.ws.buildings.push_back(mine);
	world.core.rebuild_indexes();
	return &world.ws.buildings.back();
}

// Mercado com o anel do preco mundial declarado para `product`: volume 1,
// nao atendido 99 => cobertura 0,01 (< kInputCoverageUnavailable).
void seed_world_coverage(ogs::WorldState& ws, int product,
		double volume, double unserved) {
	if (ws.world_price.products != ws.products) {
		ws.world_price.products = ws.products;
		ws.world_price.ring.assign(
			static_cast<std::size_t>(ws.products), {});
	}
	if (ws.world_price.ring.size()
			< static_cast<std::size_t>(ws.products)) {
		ws.world_price.ring.resize(
			static_cast<std::size_t>(ws.products));
	}
	ogs::WorldPrice::Day day;
	day.day = ws.day;
	day.has_data = true;
	day.value = volume;
	day.volume = volume;
	day.unserved = unserved;
	day.txns = 3;
	ws.world_price.ring[static_cast<std::size_t>(product)].push_back(day);
}

}  // namespace

TEST_CASE("§17.14 C-IDLE-STOCK: mina que vende do estoque nao hiberna") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	world.ws.inventory_cover_days = 3.0;
	world.ws.inventory_recovery = 0.5;
	enable_industry(world);
	ogs::City& city = world.ws.cities[0];
	const int oil = world.product("oil");
	REQUIRE(oil >= 0);
	city.deposits[oil].tracked = true;
	city.deposits[oil].initial_kt = 1000.0;
	city.deposits[oil].remaining_kt = 1000.0;
	ogs::Building* mine = add_mine(world, "AGRA_MINE", city.id, oil, 10.0);
	city.firm_debt = ogs::port_to_money(50.0);

	// Vendendo do estoque: stock > sold_prev * (3 + 1/0,5) = 5x. O alvo de
	// producao e' zero, mas ha' venda real: nao e' ociosidade.
	city.markets[oil].sold_prev = 10.0;
	city.markets[oil].stock = 100.0;
	city.markets[oil].supply = 0.0;
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays; ++day) {
		world.ws.day = day;
		world.core.industry_investment_observe(city);
	}
	CHECK(mine->idle_days == 0);
	CHECK_FALSE(mine->mothballed);

	// Sem venda, a ociosidade conta normalmente (nada muda no D-083): 30 d
	// sem atividade economica hibernam a mina.
	city.markets[oil].sold_prev = 0.0;
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays; ++day) {
		world.ws.day = ogs::kIndustryInvestmentIdleDays + day;
		world.core.industry_investment_observe(city);
	}
	CHECK(mine->idle_days == ogs::kIndustryInvestmentIdleDays);
	CHECK(mine->mothballed);
	CHECK(mine->hibernated_by_b2);
	CHECK(city.industry_diag_idle_hibernate == 1);
}

TEST_CASE("§17.14 C-COAL-ROOT: kind=raw classifica a raiz mesmo com receita") {
	ogs::WorldState ws;
	ws.products = 3;
	ws.product_names = {"wood", "coal", "steel"};
	// Dado declarado do catalogo: coal e' raw; charcoal (wood -> coal) existe.
	ws.product_kind = {"raw", "raw", "final"};
	ws.base_prices[0] = 10.0;
	ws.base_prices[1] = 6.0;
	ws.base_prices[2] = 100.0;
	add_recipe(ws, "charcoal", 1, 1.0, {0}, 6.0);
	add_recipe(ws, "steel", 2, 1.0, {1}, 8.0);
	add_city(ws, "AAA_BIG", "AAA", 10000000.0, 50000000.0);
	ws.day0_realistic = true;
	ws.world_mode = true;
	ws.day0_goods = true;
	ws.food_consumption_shares["AAA"] = 0.30;
	ws.goods_production.loaded = true;
	ws.goods_production.categories.push_back(
		{"steel", 100.0, {{"AAA", 1.0}}});
	ws.goods_production.index["steel"] = 0;
	const std::map<std::string, double> value = {{"AAA", 1000000.0}};

	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, value, {});
	REQUIRE(plan.valid);
	// Carvao e' raiz: mina local, sem planta de receita (charcoal).
	CHECK(plan.root_local_by_good.count("coal") == 1);
	CHECK(plan.root_local_by_good.count("wood") == 0);
	bool coal_root = false;
	bool coal_recipe = false;
	for (const ogs::goods_seed::Row& row : plan.rows) {
		if (row.product != 1) {
			continue;
		}
		if (row.root) {
			coal_root = true;
		}
		// Linha de ESTOQUE de abertura (G3) nao e' producao: so' uma planta
		// de receita (`charcoal`) contaria como producao de carvao.
		if (!row.root && row.recipe >= 0) {
			coal_recipe = true;
		}
	}
	CHECK(coal_root);
	CHECK_FALSE(coal_recipe);

	// Sem o catalogo de kind, mantem a regra anterior (wood e' a raiz e coal
	// vira a planta `charcoal`): nenhum produto muda sem dado declarado.
	ogs::WorldState legacy = ws;
	legacy.product_kind.clear();
	const ogs::goods_seed::Plan old = ogs::goods_seed::plan(
		legacy, legacy.goods_production, value, {});
	REQUIRE(old.valid);
	CHECK(old.root_local_by_good.count("wood") == 1);
	CHECK(old.root_local_by_good.count("coal") == 0);
	bool legacy_coal_recipe = false;
	for (const ogs::goods_seed::Row& row : old.rows) {
		if (row.product == 1 && !row.root && row.recipe >= 0) {
			legacy_coal_recipe = true;
		}
	}
	CHECK(legacy_coal_recipe);
}

TEST_CASE("§17.14 C-ROOT-STOCK: raiz nao produz capacidade cheia com estoque cheio") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	world.ws.inventory_cover_days = 3.0;
	world.ws.inventory_recovery = 0.5;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	ogs::Building* farm = world.building("AGRA_FARM");
	REQUIRE(farm != nullptr);
	REQUIRE(farm->recipe < 0);
	ogs::City& city = world.ws.cities[0];
	city.markets[wheat].supply = 0.0;
	city.power_industry_factor = 1.0;

	// 10 d de estoque de abertura (o seed §17.6) cobrem o alvo de 3 d:
	// produzir capacidade cheia aqui criaria o pico artificial que depois
	// zera a producao por 30 d. Alvo = 0.
	city.markets[wheat].stock = 100.0;
	world.ws.produced_today[wheat] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[wheat] == Approx(0.0).epsilon(1e-12));

	// Sem demanda ainda (o C-DERIVED-DEMAND nao esta' quente neste mundo), a
	// raiz NAO usa a capacidade como taxa diaria: vale o piso de PRIMEIRA
	// oferta do ramo industrial. Com estoque acima dele o alvo e' zero — e' a
	// correcao do dump do d1 (gas_diag §1.2): 1 dia de capacidade no estoque
	// nao deve virar 3 dias de producao.
	city.markets[wheat].stock = 10.0;
	world.ws.produced_today[wheat] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[wheat] == Approx(0.0).epsilon(1e-12));

	// Sem demanda o piso e' ZERO (nao se produz para o que ninguem absorve):
	// nem com estoque zerado a raiz usa a capacidade como taxa. A oferta
	// observavel e' o estoque semeado; a demanda do dia seguinte assume.
	city.markets[wheat].stock = 0.0;
	world.ws.produced_today[wheat] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[wheat] == Approx(0.0).epsilon(1e-12));

	// OFF: caminho legado, capacidade cheia independentemente do estoque.
	world.ws.day0_goods = false;
	city.markets[wheat].stock = 100.0;
	world.ws.produced_today[wheat] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[wheat] == Approx(10.0).epsilon(1e-9));
}

TEST_CASE("§17.14 C-INPUT-EFFECTIVE: planta sem venda nao esconde a demanda") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	const int timber = world.product("timber");
	const int planks = world.product("planks");
	REQUIRE(timber >= 0);
	REQUIRE(planks >= 0);
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::City& city = world.ws.cities[1];
	city.power_industry_factor = 1.0;
	mill->workers = mill->jobs;
	mill->production_efficiency = 1.0;
	mill->ramp_days = 0;
	mill->transition_days = 0;
	mill->idle_today = false;
	city.markets[planks].sold_prev = 0.0;
	city.markets[planks].stock = 0.0;
	city.markets[timber].stock = 0.0;
	city.markets[timber].desired = 0.0;
	city.markets[timber].effective = 0.0;

	world.core.phase_production();
	// O desejo ja' era publicado; com o combo a demanda FINANCIADA tambem e'
	// publicada (o fornecedor/preco deixam de ver zero na planta parada).
	CHECK(city.markets[timber].desired > 0.0);
	CHECK(city.markets[timber].effective > 0.0);

	// OFF: D-091 legado — sem venda no produto, `effective` fica zero.
	ogs::test::PocketWorld off;
	const int off_timber = off.product("timber");
	const int off_planks = off.product("planks");
	ogs::Building* off_mill = off.building("PORTUS_SAWMILL");
	REQUIRE(off_mill != nullptr);
	ogs::City& off_city = off.ws.cities[1];
	off_city.power_industry_factor = 1.0;
	off_mill->workers = off_mill->jobs;
	off_mill->production_efficiency = 1.0;
	off_mill->ramp_days = 0;
	off_mill->transition_days = 0;
	off_city.markets[off_planks].sold_prev = 0.0;
	off_city.markets[off_planks].stock = 0.0;
	off_city.markets[off_timber].stock = 0.0;
	off_city.markets[off_timber].desired = 0.0;
	off_city.markets[off_timber].effective = 0.0;
	off.core.phase_production();
	CHECK(off_city.markets[off_timber].desired > 0.0);
	CHECK(off_city.markets[off_timber].effective == 0.0);
}

TEST_CASE("§17.14 C-TRADE-COVERAGE: cobertura < 0,5 publica input_unavailable") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	const int timber = world.product("timber");
	const int planks = world.product("planks");
	REQUIRE(timber >= 0);
	REQUIRE(planks >= 0);
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::City& city = world.ws.cities[1];
	city.power_industry_factor = 1.0;
	mill->workers = mill->jobs;
	mill->production_efficiency = 1.0;
	mill->ramp_days = 0;
	mill->transition_days = 0;
	mill->idle_today = false;
	city.markets[planks].sold_prev = 0.0;
	city.markets[planks].stock = 0.0;
	city.markets[timber].stock = 0.0;
	// Cobertura de 30 d = 1 / (1 + 99) = 0,01: ausencia declarada.
	seed_world_coverage(world.ws, timber, 1.0, 99.0);
	REQUIRE(world.ws.world_price.row(timber, world.ws.day).coverage
		< ogs::kInputCoverageUnavailable);

	world.core.phase_production();
	// A planta nao produziu (estoque zero) e publicou O MOTIVO — nao um zero
	// silencioso.
	CHECK(world.ws.produced_today[planks] == Approx(0.0).epsilon(1e-12));
	CHECK(mill->input_unavailable_product == timber);
	CHECK(mill->input_unavailable_day == world.ws.day);
	CHECK(mill->input_unavailable_t > 0.0);
	CHECK(city.industry_diag_input_unavailable >= 1);

	// Cobertura >= limiar: nao e' ausencia declarada (a falta pode ser local,
	// mas o insumo existe no mundo).
	ogs::test::PocketWorld covered;
	const int covered_timber = covered.product("timber");
	const int covered_planks = covered.product("planks");
	ogs::Building* covered_mill = covered.building("PORTUS_SAWMILL");
	REQUIRE(covered_mill != nullptr);
	covered.ws.day0_goods = true;
	ogs::City& covered_city = covered.ws.cities[1];
	covered_city.power_industry_factor = 1.0;
	covered_mill->workers = covered_mill->jobs;
	covered_mill->production_efficiency = 1.0;
	covered_mill->ramp_days = 0;
	covered_mill->transition_days = 0;
	covered_city.markets[covered_planks].sold_prev = 0.0;
	covered_city.markets[covered_planks].stock = 0.0;
	covered_city.markets[covered_timber].stock = 0.0;
	seed_world_coverage(covered.ws, covered_timber, 100.0, 1.0);
	REQUIRE(covered.ws.world_price.row(covered_timber,
		covered.ws.day).coverage >= ogs::kInputCoverageUnavailable);
	covered.core.phase_production();
	CHECK(covered_mill->input_unavailable_product == -1);
	CHECK(covered_city.industry_diag_input_unavailable == 0);
}
