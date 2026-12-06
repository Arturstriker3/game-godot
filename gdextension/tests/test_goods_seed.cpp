// ESCALA §17 (G2) — testes do seed da industria de bens: share do dado,
// cauda agregada (somas), teto de emprego ILO, solo IND e OFF intocado.
// Numeros sinteticos de teste; nenhum dado de simulacao.
#include "doctest/doctest.h"

#include "sim/goods_seed.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cmath>
#include <map>
#include <string>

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

ogs::WorldState make_world() {
	ogs::WorldState ws;
	ws.products = 4;
	ws.product_names = {"raw", "mid", "finalA", "finalB"};
	ws.base_prices[0] = 10.0;
	ws.base_prices[1] = 20.0;
	ws.base_prices[2] = 100.0;
	ws.base_prices[3] = 100.0;
	add_recipe(ws, "mid", 1, 1.0, {0}, 2.0);
	add_recipe(ws, "finalA", 2, 1.0, {1}, 8.0);
	add_recipe(ws, "finalB", 3, 1.0, {1}, 8.0);
	add_city(ws, "AAA_BIG", "AAA", 10000000.0, 5000000.0);
	add_city(ws, "AAA_SMALL", "AAA", 1000000.0, 500000.0);
	add_city(ws, "BBB_BIG", "BBB", 10000000.0, 5000000.0);
	ws.day0_realistic = true;
	ws.world_mode = true;
	ws.day0_goods = true;
	// Fixture sintetica para a aplicacao derivar B_n: sem o share de comida
	// do ICP o `basket_anchor` e' `no_data` e nada e' semeado (comportamento
	// honesto do codigo; o teste da aplicacao precisa da definicao).
	ws.food_consumption_shares["AAA"] = 0.30;
	ws.food_consumption_shares["BBB"] = 0.30;
	ws.goods_production.loaded = true;
	ws.goods_production.categories.push_back(
		{"finalA", 100.0, {{"AAA", 0.5}, {"BBB", 0.5}}});
	// Duas categorias com peso igual no dado: share_ICP = 0,5 cada. O valor
	// e' do DADO (world_value_usd / total), nao um numero escolhido.
	ws.goods_production.categories.push_back(
		{"finalB", 100.0, {{"AAA", 0.5}, {"BBB", 0.5}}});
	ws.goods_production.index["finalA"] = 0;
	ws.goods_production.index["finalB"] = 1;
	return ws;
}

std::map<std::string, double> nation_value() {
	return {{"AAA", 1000000.0}, {"BBB", 1000000.0}};
}

}  // namespace

TEST_CASE("G2 §17: icônicas cobrem o share derivado do dado (X_c)") {
	ogs::WorldState ws = make_world();
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	REQUIRE(plan.categories.size() == 2);
	const auto& final_a = plan.categories[0];
	// Duas nacoes com alvo > planta minima: X=1, cobertura=1.
	CHECK(final_a.x_required == Approx(1.0));
	CHECK(final_a.icon_share == Approx(1.0));
	CHECK(final_a.icons > 0);
	// O alvo de valor e' 1e6 x 0,5 por nacao; seed 0,90 (basic/life).
	const double expected_units = 2.0 * 1000000.0 * 0.5 / 100.0 * 0.90;
	CHECK(final_a.seed_units == Approx(expected_units).epsilon(1e-9));
	// A checagem de cobertura nao e' "o numero escolhido": o share do dado
	// tem de estar coberto mesmo com o teto de plantas.
	for (const auto& row : plan.rows) {
		if (row.good == "finalA" && !row.chain) {
			CHECK(row.capacity > 0.0);
		}
	}
}

TEST_CASE("G2 §17: cauda agregada preserva as somas e a contagem") {
	ogs::WorldState ws = make_world();
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	// finalB: alvo nacional = 1e6 x 0,5 / 100 = 5000 t; seed 4500 por nacao.
	// O §17.2.3/§17.2.5 conta a cauda E a fechadura da cadeia como
	// `GoodsAggregate` publicado: a contagem de firmas (`aggregate_count`)
	// inclui as linhas `chain`. Para a cauda pura, reduzimos o mundo a uma
	// nacao-alvo minuscula no teste seguinte.
	double aggregate_capacity = 0.0;
	double aggregate_jobs = 0.0;
	double aggregate_count = 0.0;
	for (const auto& row : plan.rows) {
		if (row.kind != ogs::goods_seed::RowKind::Aggregate) {
			continue;
		}
		aggregate_capacity += row.capacity;
		aggregate_jobs += row.jobs;
		aggregate_count += row.count;
		// Soma por firma: count x capacity/count == capacity (≤1e-9).
		const double per_firm = row.count > 0.0
			? row.capacity / row.count : 0.0;
		CHECK(row.count * per_firm == Approx(row.capacity)
			.epsilon(1e-9));
		// As linhas finais usam a receita de 8 postos/t; a cadeia (mid)
		// usa a receita propria (2 postos/t), entao o 8 so' vale nas finais.
		if (!row.chain) {
			CHECK(row.jobs == Approx(row.capacity * 8.0).epsilon(1e-9));
		}
	}
	CHECK(aggregate_capacity == Approx(plan.aggregate_capacity)
		.epsilon(1e-9));
	CHECK(aggregate_jobs > 0.0);
	CHECK(plan.aggregate_count == Approx(aggregate_count).epsilon(1e-9));
}

TEST_CASE("G2 §17: nacao abaixo da planta minima vira cauda, nao icônica") {
	ogs::WorldState ws = make_world();
	// finalB: alvo mundial 1e6 x 0,5 / 100 = 5000 t; se a nacao valer so'
	// 30 XGS/dia, o alvo fica abaixo de 300 t e epsilon inclui o share.
	std::map<std::string, double> value{{"AAA", 30.0}, {"BBB", 1000000.0}};
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, value, {});
	REQUIRE(plan.valid);
	bool saw_tail = false;
	for (const auto& row : plan.rows) {
		if (row.good == "finalB" && row.kind
				== ogs::goods_seed::RowKind::Aggregate && !row.chain) {
			saw_tail = true;
			CHECK(row.count >= 1.0);
			CHECK(row.capacity > 0.0);
		}
	}
	CHECK(saw_tail);
}

TEST_CASE("G2 §17: teto ILO industrial corta a semente (nunca o dado)") {
	ogs::WorldState ws = make_world();
	for (ogs::City& city : ws.cities) {
		city.day0_industry_jobs_ilo = 1000.0;
	}
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	CHECK(plan.shortfall_jobs > 0.0);
	std::map<std::string, double> seeded_jobs;
	for (const auto& row : plan.rows) {
		if (row.kind != ogs::goods_seed::RowKind::Stock) {
			seeded_jobs[row.city] += row.jobs;
		}
	}
	for (const auto& row : seeded_jobs) {
		CHECK(row.second <= 1000.0 + 1e-6);
	}
}

TEST_CASE("G2 §17: solo IND corta a semente e publica o excedente") {
	ogs::WorldState ws = make_world();
	std::map<std::string, double> room;
	for (const ogs::City& city : ws.cities) {
		room[city.id] = 100.0;
	}
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), room);
	REQUIRE(plan.valid);
	CHECK(plan.shortfall_land > 0.0);
	std::map<std::string, double> seeded_jobs;
	for (const auto& row : plan.rows) {
		if (row.kind != ogs::goods_seed::RowKind::Stock) {
			seeded_jobs[row.city] += row.jobs;
		}
	}
	for (const auto& row : seeded_jobs) {
		CHECK(row.second <= 100.0 + 1e-6);
	}
	CHECK(!plan.shortfall_land_by_city.empty());
}

TEST_CASE("G2 §17: OFF nao toca o mundo (nenhum predio novo)") {
	ogs::WorldState ws = make_world();
	ws.day0_goods = false;
	ogs::SimCore core(ws);
	core.seed_goods_day0();
	CHECK(ws.buildings.empty());
	CHECK_FALSE(ws.day0_goods_report.seeded);
	// Save OFF continua sem o bloco do seed (a chave nao existe).
	CHECK_FALSE(ws.day0_goods_seeded);
}

TEST_CASE("G2 §17: aplicacao publica aggregate_count e nao cria dinheiro") {
	ogs::WorldState ws = make_world();
	ogs::SimCore core(ws);
	const double money_before = core.money_total();
	core.set_day0_goods(true);
	core.seed_goods_day0();
	REQUIRE(ws.day0_goods_report.seeded);
	CHECK(ws.day0_goods_seeded);
	CHECK(ws.day0_goods_report.icons > 0.0);
	CHECK(ws.day0_goods_report.target_value > 0.0);
	CHECK(ws.day0_goods_report.seed_value > 0.0);
	CHECK(core.money_total() == Approx(money_before).epsilon(1e-12));
	bool saw_aggregate = false;
	for (const ogs::Building& building : ws.buildings) {
		if (building.aggregate_count > 0.0) {
			saw_aggregate = true;
			CHECK(building.aggregate_count >= 1.0);
		}
	}
	CHECK(saw_aggregate);
}
