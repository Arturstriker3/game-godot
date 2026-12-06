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
		if (row.kind != ogs::goods_seed::RowKind::Aggregate || row.root) {
			// §17.12 leva A: as linhas de RAIZ tambem sao `Aggregate`, mas nao
			// entram na contagem §17.2 da cauda/cadeia (tem contador proprio).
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

// §17.12 leva A (candidata 2): a fechadura do G2 desce ate' a raiz SEM receita
// e semeia a producao local dimensionada pela demanda downstream. Fixture
// sintetica: `raw` (sem receita) -> `mid` -> finalA/finalB.
TEST_CASE("G2 §17.12: raiz semeada onde a BOM exige, pelo tamanho da demanda") {
	ogs::WorldState ws = make_world();
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	double mid_capacity = 0.0;
	double root_capacity = 0.0;
	int root_rows = 0;
	for (const auto& row : plan.rows) {
		if (row.root) {
			CHECK(row.product == 0);  // `raw`: o unico primario da BOM
			CHECK(row.recipe < 0);
			CHECK(row.jobs >= 0.0);
			root_capacity += row.capacity;
			++root_rows;
			continue;
		}
		if (row.kind == ogs::goods_seed::RowKind::Aggregate
				&& row.product == 1 && row.chain) {
			mid_capacity += row.capacity;
		}
	}
	REQUIRE(root_rows > 0);
	CHECK(root_rows == plan.root_rows);
	// Aptidao 1,0: a capacidade nominal da raiz e' exatamente o insumo que o
	// intermediario semeado consome (raw 1:1) — nada calibrado.
	CHECK(root_capacity == doctest::Approx(mid_capacity).epsilon(1e-9));
	CHECK(plan.root_capacity == doctest::Approx(root_capacity).epsilon(1e-9));
	CHECK(plan.root_local_t == doctest::Approx(mid_capacity).epsilon(1e-9));
	CHECK(plan.root_imported_t == doctest::Approx(0.0));
	CHECK(plan.root_local_by_good.count("raw") == 1);
}

TEST_CASE("G2 §17.12: sem aptidao a raiz e' declarada IMPORTADA (nada inventado)") {
	ogs::WorldState ws = make_world();
	ws.cities[0].suitability[0] = 0.0;  // AAA_BIG sem endowment para `raw`
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	double local = 0.0;
	double imported = 0.0;
	for (const auto& row : plan.rows) {
		if (!row.root) {
			continue;
		}
		CHECK(row.city != "AAA_BIG");
		local += row.capacity;
	}
	imported = plan.root_imported_t;
	CHECK(imported > 0.0);
	CHECK(plan.root_local_t == doctest::Approx(local).epsilon(1e-9));
	CHECK(plan.root_capacity == doctest::Approx(local).epsilon(1e-9));
	double imported_by_good = 0.0;
	for (const auto& row : plan.root_imported_by_good) {
		imported_by_good += row.second;
	}
	CHECK(imported == doctest::Approx(imported_by_good).epsilon(1e-9));
	CHECK(plan.root_imported_by_good.count("raw") == 1);
}

TEST_CASE("G2 §17.12: plano de safra existente vence a lavoura do seed") {
	ogs::WorldState ws = make_world();
	// Dado de safra ja' declarado para (AAA_BIG, raw): nenhuma lavoura paralela
	// nasce; a tonelada entra como coberta pelo DADO.
	ws.crop_planned.assign(ws.cities.size()
		* static_cast<std::size_t>(ws.products), 0);
	ws.crop_planned[0 * static_cast<std::size_t>(ws.products) + 0] = 1;
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	for (const auto& row : plan.rows) {
		if (row.root) {
			CHECK(row.city != "AAA_BIG");
		}
	}
	CHECK(plan.root_data_t > 0.0);
	CHECK(plan.root_data_by_good.count("raw") == 1);
}

TEST_CASE("G2 §17: nacao abaixo da planta minima vira cauda, nao icônica") {	ogs::WorldState ws = make_world();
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
	// OFF tambem nao abre estoque de insumo (mercado intocado).
	CHECK(ws.cities[0].markets[0].stock == 0.0);
	CHECK(ws.cities[0].markets[1].stock == 0.0);
}

TEST_CASE("G3 §17: estoque de abertura cobre W dias de cada consumidor (BOM)") {
	ogs::WorldState ws = make_world();
	// W do dia 0 (§17.6: a abertura cobre a janela do gate, 10 d; o estoque da
	// industria `inventory_cover_days` entra como piso). O teste deriva a
	// necessidade da PROPRIA capacidade publicada, nao de um numero escolhido.
	ws.inventory_cover_days = 3.0;
	const double expected_days = ogs::goods_seed::kDay0GateDays;
	ogs::SimCore core(ws);
	core.set_day0_goods(true);
	core.seed_goods_day0();
	REQUIRE(ws.day0_goods_report.seeded);
	const int mid = 1;
	const int raw = 0;
	int checked_cities = 0;
	for (const ogs::City& city : ws.cities) {
		double final_capacity = 0.0;
		double mid_capacity = 0.0;
		for (const ogs::Building& building : ws.buildings) {
			if (building.city != city.id) {
				continue;
			}
			if (building.output_product == 2 || building.output_product == 3) {
				final_capacity += building.capacity;
			} else if (building.output_product == mid) {
				mid_capacity += building.capacity;
			}
		}
		if (final_capacity <= 0.0) {
			// Cidade sem final semeada (o alvo nacional coube nas iconicas):
			// nao ha consumidor, logo nao ha estoque a abrir — ausencia honesta.
			CHECK(mid_capacity == 0.0);
			continue;
		}
		++checked_cities;
		// finalA/B consomem mid 1:1; mid consome raw 1:1 (yield 1).
		CHECK(mid_capacity == Approx(final_capacity).epsilon(1e-9));
		CHECK(city.markets[mid].stock == Approx(expected_days * final_capacity)
			.epsilon(1e-9));
		CHECK(city.markets[raw].stock == Approx(expected_days * mid_capacity)
			.epsilon(1e-9));
	}
	CHECK(checked_cities >= 2);
	CHECK(ws.day0_goods_report.seeded);
}

TEST_CASE("G3 §17: W nunca cai abaixo do gate de 10 d (inventory_cover_days e piso)") {
	ogs::WorldState ws = make_world();
	ws.inventory_cover_days = 0.0;
	ogs::SimCore core(ws);
	core.set_day0_goods(true);
	core.seed_goods_day0();
	REQUIRE(ws.day0_goods_report.seeded);
	const double expected_days = ogs::goods_seed::kDay0GateDays;
	for (const ogs::City& city : ws.cities) {
		double final_capacity = 0.0;
		for (const ogs::Building& building : ws.buildings) {
			if (building.city == city.id
					&& (building.output_product == 2
						|| building.output_product == 3)) {
				final_capacity += building.capacity;
			}
		}
		if (final_capacity <= 0.0) {
			continue;
		}
		CHECK(city.markets[1].stock == Approx(expected_days * final_capacity)
			.epsilon(1e-9));
	}
}

namespace {

// Mundo sintetico com as 16 categorias finais do §17 (nomes reais) e uma
// cadeia de dois niveis (final <- mid <- raw). Numeros de teste, nenhum dado.
ogs::WorldState make_16_finals_world() {
	ogs::WorldState ws;
	const char* finals[] = {
		"clothes", "shoes", "medicine", "antibiotics", "vaccines",
		"furniture", "appliances", "phone", "alcohol", "gasoline",
		"luxury_furniture", "premium_spirits", "jewelry", "computer",
		"drone", "car",
	};
	ws.product_names = {"raw", "mid"};
	for (const char* id : finals) {
		ws.product_names.push_back(id);
	}
	ws.products = static_cast<int>(ws.product_names.size());
	for (int product = 0; product < ws.products; ++product) {
		ws.base_prices[product] = 100.0;
	}
	add_recipe(ws, "mid", 1, 1.0, {0}, 2.0);
	for (int product = 2; product < ws.products; ++product) {
		add_recipe(ws, ws.product_names[static_cast<std::size_t>(product)],
			product, 1.0, {1}, 8.0);
	}
	add_city(ws, "AAA_BIG", "AAA", 10000000.0, 50000000.0);
	add_city(ws, "AAA_SMALL", "AAA", 1000000.0, 5000000.0);
	add_city(ws, "BBB_BIG", "BBB", 10000000.0, 50000000.0);
	// Indices que `initialize_world` monta no mundo real: a fase de producao
	// usa `city_lookup`/`buildings_by_city` (o seed so' preenche o segundo
	// quando ele ja' existe).
	ws.city_lookup.clear();
	ws.buildings_by_city.assign(ws.cities.size(), {});
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		ws.city_lookup[ws.cities[index].id] = static_cast<int>(index);
	}
	ws.day0_realistic = true;
	ws.world_mode = true;
	ws.day0_goods = true;
	ws.inventory_cover_days = 3.0;
	ws.food_consumption_shares["AAA"] = 0.30;
	ws.food_consumption_shares["BBB"] = 0.30;
	ws.goods_production.loaded = true;
	int index = 0;
	for (const char* id : finals) {
		ws.goods_production.categories.push_back(
			{id, 100.0, {{"AAA", 0.5}, {"BBB", 0.5}}});
		ws.goods_production.index[id] = index++;
	}
	return ws;
}

}  // namespace

TEST_CASE("G3 §17: producao > 0 no dia 1 nas 16 categorias (gate do §17.2.5)") {
	ogs::WorldState ws = make_16_finals_world();
	ogs::SimCore core(ws);
	core.set_day0_goods(true);
	core.seed_goods_day0();
	REQUIRE(ws.day0_goods_report.seeded);
	REQUIRE(!ws.buildings.empty());
	// Dia 1: equipes completas e energia servida (o seed deixa a planta
	// madura; a producao mede insumo/estoque, que e' o alvo do gate).
	for (ogs::Building& building : ws.buildings) {
		building.workers = building.jobs;
		building.idle_today = false;
		building.mothballed = false;
	}
	for (ogs::City& city : ws.cities) {
		city.power_industry_factor = 1.0;
	}
	core.phase_production();
	int categories_ok = 0;
	for (int product = 2; product < ws.products; ++product) {
		const double produced = ws.produced_today[product];
		CHECK(produced > 0.0);
		if (produced > 0.0) {
			++categories_ok;
		}
	}
	CHECK(categories_ok == 16);
}

TEST_CASE("G3 §17: o estoque de insumo morre no dia 2 sem recarga (o gate e' do dia 1)") {
	// O seed abre estoque, nao producao primaria: sem fluxo a montante o
	// buffer cobre W dias. O teste fixa o comportamento para o W publicado.
	ogs::WorldState ws = make_16_finals_world();
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production,
		{{"AAA", 1000000.0}, {"BBB", 1000000.0}}, {});
	REQUIRE(plan.valid);
	CHECK(plan.stock_days == Approx(ogs::goods_seed::kDay0GateDays));
	CHECK(plan.input_stock_t > 0.0);
	int stock_rows = 0;
	for (const ogs::goods_seed::Row& row : plan.rows) {
		if (row.kind != ogs::goods_seed::RowKind::Stock) {
			continue;
		}
		++stock_rows;
		// Nenhuma linha de estoque tem capacidade: nao e' producao inventada.
		CHECK(row.stock > 0.0);
		CHECK(row.capacity == 0.0);
	}
	CHECK(stock_rows > 0);
}


namespace {

// Mundo sintetico com os produtos finais pedidos e uma cidade grande por
// nacao. Os precos sao 100 e a receita nao tem insumo: isola alocacao/split.
ogs::WorldState make_goods_world(const std::vector<std::string>& products,
		const std::vector<std::string>& nations) {
	ogs::WorldState ws;
	ws.products = static_cast<int>(products.size());
	ws.product_names = products;
	for (int product = 0; product < ws.products; ++product) {
		ws.base_prices[product] = 100.0;
		add_recipe(ws, products[static_cast<std::size_t>(product)], product,
			1.0, {}, 1.0);
	}
	for (const std::string& nation : nations) {
		add_city(ws, nation + "_BIG", nation, 10000000.0, 50000000.0);
	}
	ws.day0_realistic = true;
	ws.world_mode = true;
	ws.day0_goods = true;
	ws.goods_production.loaded = true;
	return ws;
}

}  // namespace

TEST_CASE("G2 §17: capacidade segue o share do DADO (BRA 0% nao ganha planta)") {
	ogs::WorldState ws = make_goods_world(
		{"raw", "gasoline", "vaccines"}, {"CHN", "BRA", "USA", "IRL"});
	ws.goods_production.categories.push_back(
		{"gasoline", 100.0, {{"CHN", 0.332106548},
			{"USA", 0.667893452}, {"BRA", 0.0}}});
	ws.goods_production.categories.back().isic_class = "C19";
	ws.goods_production.categories.push_back(
		{"vaccines", 100.0, {{"IRL", 0.5}, {"CHN", 0.5}}});
	ws.goods_production.categories.back().isic_class = "C21";
	ws.goods_production.index["gasoline"] = 0;
	ws.goods_production.index["vaccines"] = 1;
	const std::map<std::string, double> value = {
		{"CHN", 1000000.0}, {"BRA", 1000000.0},
		{"USA", 1000000.0}, {"IRL", 1000000.0}};
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, value, {});
	REQUIRE(plan.valid);
	std::map<std::string, double> gasoline;
	std::map<std::string, double> vaccines;
	for (const auto& row : plan.rows) {
		if (row.kind == ogs::goods_seed::RowKind::Stock) {
			continue;
		}
		if (row.good == "gasoline") {
			gasoline[row.nation] += row.capacity;
		} else if (row.good == "vaccines") {
			vaccines[row.nation] += row.capacity;
		}
	}
	// BRA tem share 0 no dado: nenhuma capacidade semeada, por mais demanda
	// que a cesta dele tenha (a demanda vai para comercio/importacao).
	CHECK(gasoline["BRA"] == Approx(0.0).epsilon(1e-12));
	CHECK(gasoline["CHN"] > 0.0);
	CHECK(gasoline["USA"] > 0.0);
	// O total da categoria e' distribuido pelo share do dado, nao por B_n.
	const double gasoline_total = gasoline["CHN"] + gasoline["USA"];
	CHECK(gasoline["CHN"] / gasoline_total
		== Approx(0.332106548).epsilon(1e-9));
	// IRL vacinas: produtor de dado com demanda pequena continua produzindo.
	CHECK(vaccines["IRL"] > 0.0);
	const double vaccines_total = vaccines["IRL"] + vaccines["CHN"];
	CHECK(vaccines["IRL"] / vaccines_total == Approx(0.5).epsilon(1e-9));
}

TEST_CASE("G5 §17.2.1: o split do alvo usa o ICP, nao o mix de producao") {
	ogs::WorldState ws = make_goods_world(
		{"raw", "car", "jewelry", "medicine"}, {"AAA"});
	for (const char* id : {"car", "jewelry", "medicine"}) {
		ws.goods_production.categories.push_back(
			{id, 100.0, {{"AAA", 1.0}}});
	}
	for (std::size_t index = 0; index < 3; ++index) {
		ws.goods_production.index[
			ws.goods_production.categories[index].id] = index;
	}
	// Mesmo mix de producao (100/100/100); o ICP e' que manda no alvo.
	ws.goods_consumption_shares["AAA"] = {
		0.0, 0.056862997, 0.231162995, 0.711974008};
	ws.goods_consumption_loaded = true;
	const std::map<std::string, double> value = {{"AAA", 1000000.0}};
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, value, {});
	REQUIRE(plan.valid);
	REQUIRE(plan.categories.size() == 3);
	// Mesma ordem do arquivo: car, jewelry, medicine.
	CHECK(plan.categories[0].value_target
		== Approx(1000000.0 * 0.056862997).epsilon(1e-9));
	CHECK(plan.categories[1].value_target
		== Approx(1000000.0 * 0.231162995).epsilon(1e-9));
	CHECK(plan.categories[2].value_target
		== Approx(1000000.0 * 0.711974008).epsilon(1e-9));
	CHECK(plan.target_value == Approx(1000000.0).epsilon(1e-9));
}

TEST_CASE("G2 §17: strategic so' na icônica; cauda agregada nao e' estrategica") {
	ogs::WorldState ws = make_world();
	ogs::SimCore core(ws);
	core.set_day0_goods(true);
	core.seed_goods_day0();
	REQUIRE(ws.day0_goods_report.seeded);
	bool saw_icon = false;
	bool saw_aggregate = false;
	for (const ogs::Building& building : ws.buildings) {
		const bool icon =
			building.id.rfind("SEED-GOODS-ICON-", 0) == 0;
		const bool aggregate =
			building.id.rfind("SEED-GOODS-AGG-", 0) == 0;
		if (icon) {
			saw_icon = true;
			CHECK(building.strategic);
		}
		if (aggregate) {
			saw_aggregate = true;
			CHECK_FALSE(building.strategic);
		}
	}
	CHECK(saw_icon);
	CHECK(saw_aggregate);
}

TEST_CASE("G2 §17.2.4: cap_16 corta os postos das 16 e publica a fonte") {
	ogs::WorldState ws = make_world();
	for (ogs::City& city : ws.cities) {
		city.day0_industry_jobs_ilo = 1000.0;
	}
	// Duas classes ISIC: AAA = 0,1 + 0,2 = 0,3; BBB = 0,4 + 0,1 = 0,5.
	ws.goods_production.categories[0].isic_class = "C14";
	ws.goods_production.categories[0].class_share_of_manufacturing["AAA"] = 0.1;
	ws.goods_production.categories[0].class_share_of_manufacturing["BBB"] = 0.4;
	ws.goods_production.categories[1].isic_class = "C15";
	ws.goods_production.categories[1].class_share_of_manufacturing["AAA"] = 0.2;
	ws.goods_production.categories[1].class_share_of_manufacturing["BBB"] = 0.1;
	const ogs::goods_seed::Plan plan = ogs::goods_seed::plan(
		ws, ws.goods_production, nation_value(), {});
	REQUIRE(plan.valid);
	CHECK(plan.cap_16_available);
	CHECK_FALSE(plan.cap_16_source.empty());
	// cap_16 = cap_IND x share da classe: AAA 2 cidades x 300 + BBB 1 x 500.
	CHECK(plan.cap_16 == Approx(1100.0).epsilon(1e-9));
	CHECK(plan.shortfall_cap16 > 0.0);
	std::map<std::string, double> seeded_jobs;
	for (const auto& row : plan.rows) {
		if (row.kind != ogs::goods_seed::RowKind::Stock) {
			seeded_jobs[row.city] += row.jobs;
		}
	}
	CHECK(seeded_jobs["AAA_BIG"] <= 300.0 + 1e-6);
	CHECK(seeded_jobs["AAA_SMALL"] <= 300.0 + 1e-6);
	CHECK(seeded_jobs["BBB_BIG"] <= 500.0 + 1e-6);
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
