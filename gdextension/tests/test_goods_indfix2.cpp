// ESCALA §17.14 — leva 2 do fix da industria (candidatas 2 e 6).
//
//   2. C-DERIVED-DEMAND — o alvo do intermediario/raiz soma a necessidade
//      transitiva da BOM downstream multiplicada pela realizacao do
//      downstream; para de produzir zero com demanda final positiva.
//   6. C-REOPEN         — a hibernada reabre pelo sinal DOWNSTREAM
//      (shortage/`input_unavailable` do produto dela, propagado pela BOM), nao
//      so' pelo preco/mercado local.
//
// Mundos sinteticos de teste; numeros de teste, nenhum dado de simulacao.
// Tudo atras de `day0_goods` (OFF byte-identico).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/agriculture_demand.h"
#include "sim/crisis.h"
#include "sim/goods_demand.h"
#include "sim/goods_seed.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

constexpr double kEps = 1e-9;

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
	ws.recipes.push_back(recipe);
}

void add_city(ogs::WorldState& ws, const std::string& id,
		const std::string& nation, double population) {
	ogs::City city;
	city.id = id;
	city.nation = nation;
	city.simulation_population = population;
	city.pop.labor_force = population * 0.5;
	city.power_industry_factor = 1.0;
	ws.cities.push_back(city);
}

ogs::Building* add_plant(ogs::WorldState& ws, const std::string& id,
		const std::string& city_id, int output, int recipe, double capacity) {
	ogs::Building building;
	building.id = id;
	building.city = city_id;
	building.owner = "private";
	building.recipe = recipe;
	building.input_product = -1;
	building.output_product = output;
	building.capacity = capacity;
	building.capital_per_capacity = 1000.0;
	building.jobs = capacity * 8.0;
	building.workers = building.jobs;
	building.wage = 2.0;
	building.opex = ogs::port_to_money(capacity * 2.0);
	building.utilization = 0.0;
	building.last_utilization = 1.0;
	building.production_efficiency = 1.0;
	building.output_scale = 1.0;
	building.ramp_days = 0;
	building.transition_days = 0;
	ws.buildings.push_back(building);
	return &ws.buildings.back();
}

void enable_industry(ogs::test::PocketWorld& world) {
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(true);
}

void enable_industry(ogs::SimCore& core) {
	core.set_investment_endogenous(true);
	core.set_investment_industry(true);
}

// Mundo de 3 niveis: iron (raiz raw) -> steel -> car (bem final). Uma cidade,
// uma planta por nivel, capacidade 10 t/dia em todas.
struct ChainWorld {
	ogs::WorldState ws;
	ogs::SimCore core{ws};
	int iron = 0;
	int steel = 1;
	int car = 2;

	ChainWorld() {
		ws.active = true;
		ws.world_mode = true;
		ws.day0_goods = true;
		ws.day0_realistic = true;
		ws.basket_reanchor = true;
		ws.inventory_cover_days = 3.0;
		ws.inventory_recovery = 0.5;
		ws.products = 3;
		ws.product_names = {"iron", "steel", "car"};
		ws.product_kind = {"raw", "intermediate", "final"};
		ws.base_prices[0] = 10.0;
		ws.base_prices[1] = 50.0;
		ws.base_prices[2] = 200.0;
		add_recipe(ws, "steel", steel, 1.0, {iron}, 8.0);
		add_recipe(ws, "car", car, 1.0, {steel}, 10.0);
		add_city(ws, "AAA_CITY", "AAA", 1000000.0);
		ws.cities[0].suitability[iron] = 1.0;
		for (int product = 0; product < ws.products; ++product) {
			ws.cities[0].markets[product].price = ws.base_prices[product];
		}
		// Jazida declarada (a raiz e' mina de verdade: `is_mine_building` e o
		// caminho de hibernacao do B2 exigem deposito rastreado).
		ws.cities[0].deposits[iron].tracked = true;
		ws.cities[0].deposits[iron].quality = 1.0;
		ws.cities[0].deposits[iron].initial_kt = 1000.0;
		ws.cities[0].deposits[iron].remaining_kt = 1000.0;
		ogs::Building* mine = add_plant(
			ws, "MINA", ws.cities[0].id, iron, -1, 10.0);
		mine->stage_reserve_kt = 1000.0;
		mine->stage_mined_kt = 0.0;
		add_plant(ws, "ACARIA", ws.cities[0].id, steel, 0, 10.0);
		add_plant(ws, "MONTADORA", ws.cities[0].id, car, 1, 10.0);
		core.rebuild_indexes();
		ws.goods_demand_prev.assign(ws.products, 0.0);
	}

	ogs::City& city() { return ws.cities[0]; }
	ogs::Building* mine() { return building("MINA"); }
	ogs::Building* smelter() { return building("ACARIA"); }
	ogs::Building* assembly() { return building("MONTADORA"); }

	ogs::Building* building(const std::string& id) {
		for (ogs::Building& item : ws.buildings) {
			if (item.id == id) {
				return &item;
			}
		}
		return nullptr;
	}
};

}  // namespace

TEST_CASE(
	"§17.14 C-DERIVED-DEMAND: cadeia de 3 niveis produz com a venda local em zero") {
	ChainWorld world;
	ogs::City& city = world.city();
	REQUIRE(world.mine() != nullptr);
	REQUIRE(world.smelter() != nullptr);
	REQUIRE(world.assembly() != nullptr);

	// A raiz vende do estoque (sold_prev=0 e estoque acima do alvo): pelo
	// caminho local o alvo de producao e' zero. O downstream tambem esta
	// parado: nenhuma venda de steel, e o carro vende do estoque.
	city.markets[world.iron].stock = 100.0;
	city.markets[world.iron].sold_prev = 0.0;
	city.markets[world.steel].stock = 0.0;
	city.markets[world.steel].sold_prev = 0.0;
	city.markets[world.car].stock = 0.0;
	city.markets[world.car].sold_prev = 80.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}

	// Sem demanda final financiada nao existe necessidade derivada: a mina
	// com estoque acima do alvo nao produz (C-ROOT-STOCK), como antes.
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.iron] == Approx(0.0).epsilon(kEps));

	// Com a demanda financiada do carro (100 t/dia) e realizacao 0,8
	// (80 vendidos / 100 demandados), a necessidade derivada e'
	// iron 80 -> steel 80 -> car 80, acima da venda local zero.
	world.ws.goods_demand_prev[world.car] = 100.0;
	world.ws.produced_today[world.iron] = 0.0;
	world.ws.produced_today[world.steel] = 0.0;
	world.ws.produced_today[world.car] = 0.0;
	city.markets[world.iron].stock = 100.0;
	city.markets[world.steel].stock = 0.0;
	city.markets[world.car].stock = 0.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.core.phase_production();
	// Alvo derivado da mina = 80 + (3*80 - 100)*0,5 = 150, limitado pela
	// capacidade efetiva de 10 t/dia.
	CHECK(world.ws.produced_today[world.iron] == Approx(10.0).epsilon(1e-6));
	CHECK(world.ws.produced_today[world.steel] == Approx(10.0).epsilon(1e-6));
	CHECK(city.industry_diag_derived_demand >= 2);

	// Sem vendas finais (realizacao 0) o sinal derivado some por construcao:
	// nao se produz para o que o mercado final nao absorve.
	world.ws.day0_goods = true;
	city.markets[world.car].sold_prev = 0.0;
	city.markets[world.iron].stock = 100.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.ws.produced_today[world.iron] = 0.0;
	world.ws.produced_today[world.steel] = 0.0;
	world.ws.produced_today[world.car] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.iron] == Approx(0.0).epsilon(kEps));
}

TEST_CASE(
	"§17.14 C-ROOT-STOCK: bootstrap da raiz usa a demanda, nao a capacidade") {
	ChainWorld world;
	world.ws.goods_demand_prev[world.car] = 4.0;
	ogs::City& city = world.city();
	REQUIRE(world.mine() != nullptr);
	// Capacidade nominal grande contra demanda pequena: o bootstrap nao pode
	// produzir 3 x capacidade (o dump do d1 do gas, gas_diag §1.2).
	world.mine()->capacity = 1000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	city.markets[world.iron].stock = 0.0;
	city.markets[world.iron].sold_prev = 0.0;
	city.markets[world.steel].stock = 0.0;
	city.markets[world.steel].sold_prev = 0.0;
	city.markets[world.car].stock = 0.0;
	city.markets[world.car].sold_prev = 4.0;

	world.core.phase_production();
	// realizacao = 4/4 = 1; need car=4 -> steel=4 -> iron=4.
	// alvo = 4 + (3*4 - 0)*0,5 = 10 (nao 3 x 1000 = 3000).
	CHECK(world.ws.produced_today[world.iron] == Approx(10.0).epsilon(1e-6));

	// Sem demanda (realizacao 0) e com estoque de abertura acima do piso de
	// primeira oferta: o bootstrap para (nao despeja capacidade).
	world.ws.goods_demand_prev[world.car] = 0.0;
	city.markets[world.car].sold_prev = 0.0;
	city.markets[world.iron].stock = 1000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.ws.produced_today[world.iron] = 0.0;
	world.ws.produced_today[world.steel] = 0.0;
	world.ws.produced_today[world.car] = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.iron] == Approx(0.0).epsilon(kEps));
}

TEST_CASE("§17.14 C-DERIVED-DEMAND: downstream parado nao hiberna a raiz") {
	ChainWorld world;
	enable_industry(world.core);
	ogs::City& city = world.city();
	REQUIRE(world.mine() != nullptr);
	city.markets[world.car].sold_prev = 80.0;
	world.ws.goods_demand_prev[world.car] = 100.0;

	// 31 dias com a venda LOCAL da raiz em zero e o intermediario sem estoque:
	// a usina do carro nao produz, o aco nao vende, e so' a necessidade
	// derivada da BOM mantem a mina produzindo. O estoque da raiz e' reposto
	// a 100 t todo dia (o comercio escoa), entao o alvo derivado continua
	// positivo e a utilizacao nunca zera.
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays + 1; ++day) {
		world.ws.day = day;
		city.markets[world.iron].stock = 100.0;
		city.markets[world.steel].stock = 0.0;
		city.markets[world.iron].supply = 0.0;
		city.markets[world.steel].supply = 0.0;
		city.markets[world.car].supply = 0.0;
		world.ws.produced_today[world.iron] = 0.0;
		world.core.phase_production();
		world.core.industry_investment_observe(city);
	}
	CHECK(world.mine()->utilization > 0.0);
	CHECK(world.mine()->idle_days == 0);
	CHECK_FALSE(world.mine()->mothballed);

	// Controle: sem a demanda derivada (demanda final zerada), a mesma raiz
	// com estoque acima do alvo fica ociosa e hiberna em 30 d — o defeito que
	// a candidata 2 corrige.
	world.ws.goods_demand_prev[world.car] = 0.0;
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays; ++day) {
		world.ws.day = ogs::kIndustryInvestmentIdleDays + 1 + day;
		city.markets[world.iron].stock = 100.0;
		city.markets[world.iron].supply = 0.0;
		city.markets[world.steel].supply = 0.0;
		city.markets[world.car].supply = 0.0;
		world.ws.produced_today[world.iron] = 0.0;
		world.core.phase_production();
		world.core.industry_investment_observe(city);
	}
	CHECK(world.mine()->idle_days >= ogs::kIndustryInvestmentIdleDays);
	CHECK(world.mine()->mothballed);
}

TEST_CASE("§17.14 C-REOPEN: hibernada reabre pelo shortage do downstream") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	world.ws.inventory_cover_days = 3.0;
	world.ws.inventory_recovery = 0.5;
	world.ws.crisis.reopen_cost_per_capacity = 0.0;
	enable_industry(world);
	const int oil = world.product("oil");
	const int chip = world.product("chip");
	REQUIRE(oil >= 0);
	REQUIRE(chip >= 0);
	// `chip` e' produzido a partir de `oil` (fixture): o shortage do chip e' o
	// sinal downstream que sobe pela BOM ate' a raiz.
	const int chip_recipe = world.recipe("chip");
	REQUIRE(chip_recipe >= 0);
	REQUIRE(world.ws.recipes[static_cast<std::size_t>(chip_recipe)]
		.inputs[0] == oil);

	ogs::City& city = world.ws.cities[0];
	ogs::Building mine;
	mine.id = "AGRA_OIL";
	mine.city = city.id;
	mine.owner = "state";
	mine.recipe = -1;
	mine.input_product = -1;
	mine.output_product = oil;
	mine.capacity = 10.0;
	mine.capital_per_capacity = 2000.0;
	mine.jobs = 10.0;
	mine.workers = 0.0;
	mine.utilization = 0.0;
	mine.output_scale = 1.0;
	mine.ramp_days = 0;
	mine.transition_days = 0;
	mine.mothballed = true;
	mine.hibernated_by_b2 = true;
	mine.mothball_day = 0;
	mine.crisis_stage = 5;
	world.ws.buildings.push_back(mine);
	world.core.rebuild_indexes();
	ogs::Building* reopened = world.building("AGRA_OIL");
	REQUIRE(reopened != nullptr);
	city.government_budget = ogs::port_to_money(1000.0);

	// Downstream (outra cidade da nacao) com demanda insatisfeita de chip.
	ogs::City& downstream = world.ws.cities[1];
	downstream.markets[chip].desired = 5.0;
	downstream.markets[chip].demand = 0.0;

	const int signal_days = std::max(1, world.ws.crisis.reopen_signal_days);
	for (int day = 0; day < signal_days; ++day) {
		world.ws.day = day;
		world.core.industry_investment_observe(city);
	}
	CHECK(reopened->reopen_signal_days >= signal_days);
	world.core.industry_investment_monthly(city);
	CHECK_FALSE(reopened->mothballed);
	CHECK_FALSE(reopened->hibernated_by_b2);
	CHECK(world.ws.crisis_reopens == 1);

	// OFF (`day0_goods=false`): nenhum sinal downstream e' lido; a hibernada
	// continua hibernada (o caminho legado nao muda).
	ogs::test::PocketWorld off;
	off.ws.day0_goods = false;
	off.ws.crisis.reopen_cost_per_capacity = 0.0;
	enable_industry(off);
	ogs::City& off_city = off.ws.cities[0];
	ogs::Building off_mine;
	off_mine.id = "AGRA_OIL_OFF";
	off_mine.city = off_city.id;
	off_mine.owner = "state";
	off_mine.recipe = -1;
	off_mine.input_product = -1;
	off_mine.output_product = oil;
	off_mine.capacity = 10.0;
	off_mine.jobs = 10.0;
	off_mine.mothballed = true;
	off_mine.hibernated_by_b2 = true;
	off_mine.crisis_stage = 5;
	off.ws.buildings.push_back(off_mine);
	off.core.rebuild_indexes();
	ogs::Building* off_reopened = off.building("AGRA_OIL_OFF");
	REQUIRE(off_reopened != nullptr);
	off_city.government_budget = ogs::port_to_money(1000.0);
	off.ws.cities[1].markets[chip].desired = 5.0;
	off.ws.cities[1].markets[chip].demand = 0.0;
	for (int day = 0; day < signal_days; ++day) {
		off.ws.day = day;
		off.core.industry_investment_observe(off_city);
	}
	off.core.industry_investment_monthly(off_city);
	CHECK(off_reopened->mothballed);
	CHECK(off.ws.crisis_reopens == 0);
}

TEST_CASE(
	"§17.14 C-REOPEN: custo segue o porte realizado/necessario, nao a capacidade") {
	ogs::test::PocketWorld world;
	world.ws.day0_goods = true;
	const int oil = world.product("oil");
	REQUIRE(oil >= 0);
	ogs::City& city = world.ws.cities[0];
	ogs::Building mine;
	mine.id = "AGRA_OIL_COST";
	mine.city = city.id;
	mine.owner = "state";
	mine.recipe = -1;
	mine.input_product = -1;
	mine.output_product = oil;
	mine.capacity = 100.0;
	mine.output_scale = 1.0;
	mine.last_utilization = 0.1;  // 10 t/dia realizadas
	mine.production_efficiency = 1.0;
	mine.mothballed = true;
	world.ws.buildings.push_back(mine);
	world.core.rebuild_indexes();
	ogs::Building* stored = world.building("AGRA_OIL_COST");
	REQUIRE(stored != nullptr);
	world.ws.crisis.reopen_cost_per_capacity = 20.0;

	// Realizado = 100 x 1 x 0,1 x 1 = 10 t/dia. Demanda a servir 2:
	// custo = 10 x 20 = 200 (legado seria 100 x 20 = 2000).
	CHECK(ogs::crisis::reopen_cost(world.ws, *stored, 2.0)
		== Approx(200.0));
	// Demanda 50 > realizado: custo = 50 x 20 = 1000.
	CHECK(ogs::crisis::reopen_cost(world.ws, *stored, 50.0)
		== Approx(1000.0));
	// Demanda acima do porte operavel: capada em 100 -> 2000.
	CHECK(ogs::crisis::reopen_cost(world.ws, *stored, 500.0)
		== Approx(2000.0));
	// OFF: legado, capacidade nominal x taxa.
	world.ws.day0_goods = false;
	CHECK(ogs::crisis::reopen_cost(world.ws, *stored, 2.0)
		== Approx(2000.0));
	world.ws.day0_goods = true;

	// A acao de reabrir cobra o MESMO porte (fonte unica da formula).
	city.government_budget = ogs::port_to_money(5000.0);
	city.markets[oil].desired = 2.0;
	city.markets[oil].demand = 0.0;
	REQUIRE(ogs::crisis::reopen(world.ws, world.core, city.id, stored->id,
		nullptr));
	CHECK(ogs::port_to_double(stored->reopen_paid_today) == Approx(200.0));
	CHECK(ogs::port_to_double(world.ws.crisis_reopen_paid)
		== Approx(200.0));
}

TEST_CASE(
	"§17.16: raiz com demanda downstream alcancavel nao hiberna") {
	ChainWorld world;
	enable_industry(world.core);
	ogs::City& city = world.city();
	REQUIRE(world.mine() != nullptr);
	// Mina ociosa (utilizacao zero) e sem venda local: so' o sinal downstream
	// do dia (car -> steel -> iron, a mesma conta do C-REOPEN) a mantem fora
	// da hibernacao do B2.
	world.ws.goods_demand_prev[world.car] = 0.0;
	city.markets[world.car].desired = 100.0;
	city.markets[world.car].demand = 0.0;
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays + 1; ++day) {
		world.ws.day = day;
		world.core.industry_investment_observe(city);
	}
	CHECK(world.mine()->idle_days >= ogs::kIndustryInvestmentIdleDays);
	CHECK_FALSE(world.mine()->mothballed);
	CHECK(world.ws.crisis_mothballs == 0);

	// Controle: sem a demanda downstream do dia, a mesma mina hiberna em 30 d.
	ChainWorld control;
	enable_industry(control.core);
	ogs::City& control_city = control.city();
	REQUIRE(control.mine() != nullptr);
	control.ws.goods_demand_prev[control.car] = 0.0;
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays; ++day) {
		control.ws.day = day;
		control.core.industry_investment_observe(control_city);
	}
	CHECK(control.mine()->mothballed);
	CHECK(control.ws.crisis_mothballs == 1);
}

TEST_CASE(
	"C-COAL-SCALE: mina pequena realiza a demanda derivada ate o teto do deposito") {
	// C-COAL-SCALE refinado (§17.15): o seed continua LEGADO (capacidade
	// instalada pequena: empregos/opex nao incham) e o teto FISICO do
	// deposito e' declarado em `city.land_capacity` (o que o
	// GeographyService.apply_to_sim faz com `day0_goods` ON). A mina de 10
	// t/dia produz ate' 5.000 t/dia quando a demanda derivada da BOM pede.
	ChainWorld world;
	ogs::City& city = world.city();
	ogs::Building* mine = world.mine();
	REQUIRE(mine != nullptr);
	mine->capacity = 10.0;
	mine->jobs = mine->capacity * 1.5;
	mine->workers = mine->jobs;
	city.land_capacity[world.iron] = 5000.0;
	// Reserva de estagio folgada: o teto medido aqui e' o deposito, nao o
	// decaimento do estagio (D-086 tem teste proprio).
	mine->stage_reserve_kt = 1.0e9;
	mine->stage_mined_kt = 0.0;

	// Mesma cadeia do caso 1: carro demanda 100/dia e realiza 80 (0,8), entao
	// iron precisa de 80 e o alvo de reposicao com estoque 100 e' 150. A raiz
	// tem venda local minima (1) para NAO cair no bootstrap de estoque da
	// C-ROOT-STOCK (que com a capacidade semeada encheria o alvo).
	city.markets[world.iron].stock = 100.0;
	city.markets[world.iron].sold_prev = 1.0;
	city.markets[world.steel].stock = 0.0;
	city.markets[world.steel].sold_prev = 0.0;
	city.markets[world.car].stock = 0.0;
	city.markets[world.car].sold_prev = 80.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.ws.goods_demand_prev[world.car] = 100.0;
	world.core.phase_production();
	// A capacidade instalada de 10 nao estrangula: o alvo derivado de 150 e'
	// realizado.
	CHECK(world.ws.produced_today[world.iron] == Approx(150.0).epsilon(1e-6));

	// Demanda acima do teto fisico: a producao para no deposito (5.000), nunca
	// na capacidade instalada e nunca acima do teto.
	world.ws.produced_today[world.iron] = 0.0;
	city.markets[world.iron].stock = 0.0;
	city.markets[world.car].sold_prev = 80000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.ws.goods_demand_prev[world.car] = 100000.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.iron] == Approx(5000.0).epsilon(1e-6));
}


// §17.16 religado — A COMPRA REAL é a única fonte de demanda. A lavoura
// compra o lote IFA da safra no plantio, distribuído pelos dias da janela; o
// rendimento acompanha o aplicado. A demanda sintética que o §17.16.4 postava
// em `city_input_demand`/`need_N` não existe mais (nada de dupla contagem).
// OFF mantém o lote único do caminho legado, byte a byte.
TEST_CASE(
	"§17.16 religado: plantio compra a fórmula IFA e o rendimento acompanha") {
	struct BuyWorld {
		ogs::WorldState ws;
		ogs::SimCore core{ws};
		int phosphate = 0;
		int fertilizer = 1;
		int wheat = 2;

		BuyWorld() {
			ws.active = true;
			ws.world_mode = true;
			ws.day0_goods = true;
			ws.day0_realistic = true;
			ws.basket_reanchor = true;
			ws.inventory_cover_days = 0.0;
			ws.inventory_recovery = 0.5;
			ws.products = 3;
			ws.product_names = {"phosphate", "fertilizer", "wheat"};
			ws.product_kind = {"raw", "intermediate", "raw"};
			for (int index = 0; index < ws.products; ++index) {
				ws.product_lookup[ws.product_names[
					static_cast<std::size_t>(index)]] = index;
			}
			ws.base_prices[0] = 10.0;
			ws.base_prices[1] = 20.0;
			ws.base_prices[2] = 5.0;
			add_recipe(ws, "fertilizer", fertilizer, 1.0, {phosphate}, 6.0);
			add_city(ws, "AAA_CITY", "AAA", 1000000.0);
			ws.cities[0].suitability[phosphate] = 1.0;
			ws.cities[0].markets[phosphate].price = 10.0;
			ws.cities[0].markets[fertilizer].price = 20.0;
			ws.cities[0].deposits[phosphate].tracked = true;
			ws.cities[0].deposits[phosphate].quality = 1.0;
			ws.cities[0].deposits[phosphate].initial_kt = 1000.0;
			ws.cities[0].deposits[phosphate].remaining_kt = 1000.0;
			core.rebuild_indexes();
			ws.goods_demand_prev.assign(
				ws.cities.size() * ws.products, 0.0);
		}

		void add_crop() {
			ogs::CropSeasonPlan season;
			season.plant_start_doy = 1;
			season.plant_end_doy = 10;
			season.harvest_start_doy = 100;
			season.harvest_end_doy = 110;
			season.share = 1.0;
			core.set_crop_plan("AAA_CITY", wheat, 365.0, 1.0, {season});
			core.set_fertilizer_n("AAA_CITY", wheat, 300.0);
			core.rebuild_crop_indexes();
		}
	};

	// 300 kg N/ha * 365 ha / (0,30 * 1000) = 365 t na safra = 36,5 t por dia
	// na janela de 10 dias.
	BuyWorld world;
	world.add_crop();
	const double season_need = 365.0;
	const double daily = season_need / 10.0;

	// O helper do SEED continua derivando a taxa anual/365 para dimensionar a
	// fábrica; o comércio lê a taxa da COMPRA (lote da janela / duração) —
	// a mesma que `buy_fertilizer` tenta levar no dia.
	const std::vector<double> agri =
		world.core.agriculture_input_demand_for_diag();
	REQUIRE(agri.size() == 3);
	CHECK(agri[world.fertilizer] == Approx(1.0).epsilon(1e-9));
	const std::vector<double> posted =
		world.core.city_input_demand_for_diag();
	REQUIRE(posted.size() == 3);
	CHECK(posted[world.fertilizer] == Approx(daily).epsilon(1e-6));

	// Primeiro dia da janela com estoque de sobra: leva o lote diário e posta
	// o pedido real (desired/effective); o rendimento nasce em 1/10 do adubo.
	world.ws.day = 0;
	world.ws.fertilizer_product = world.fertilizer;
	ogs::Market& market = world.ws.cities[0].markets[world.fertilizer];
	market.stock = 1000.0;
	world.core.phase_agriculture();
	CHECK(market.sold == Approx(daily).epsilon(1e-6));
	CHECK(market.demand == Approx(daily).epsilon(1e-6));
	CHECK(market.desired == Approx(daily).epsilon(1e-6));
	CHECK(market.effective == Approx(daily).epsilon(1e-6));
	CHECK(market.stock == Approx(1000.0 - daily).epsilon(1e-6));
	CHECK(world.ws.agri_fertilizer_today == Approx(daily).epsilon(1e-6));
	const ogs::CropSeasonState& first =
		world.ws.crop_plans[0].state[0];
	CHECK(first.fertilizer_t == Approx(daily).epsilon(1e-6));
	const double floor = ogs::kAgriNoFertilizerYieldFloor;
	CHECK(first.yield_scale == Approx(floor + (1.0 - floor) * 0.1)
		.epsilon(1e-9));

	// A janela inteira fecha exatamente a fórmula IFA (36,5 t/dia * 10 d).
	for (int day = 1; day < 10; ++day) {
		world.ws.day = day;
		market.stock = 1000.0;
		world.core.phase_agriculture();
	}
	const ogs::CropSeasonState& full =
		world.ws.crop_plans[0].state[0];
	CHECK(full.fertilizer_t == Approx(season_need).epsilon(1e-6));
	CHECK(full.yield_scale == Approx(1.0).epsilon(1e-9));

	// Estoque parcial: aplica o que há e o rendimento fica proporcional; no
	// dia seguinte o restante do lote é tentado de novo.
	BuyWorld partial;
	partial.add_crop();
	partial.ws.day = 0;
	partial.ws.fertilizer_product = partial.fertilizer;
	ogs::Market& partial_market =
		partial.ws.cities[0].markets[partial.fertilizer];
	partial_market.stock = 10.0;
	partial.core.phase_agriculture();
	CHECK(partial_market.sold == Approx(10.0).epsilon(1e-6));
	CHECK(partial.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(10.0).epsilon(1e-6));
	CHECK(partial.ws.crop_plans[0].state[0].yield_scale
		== Approx(floor + (1.0 - floor) * (10.0 / season_need))
		.epsilon(1e-9));
	partial.ws.day = 1;
	partial_market.stock = 100.0;
	partial_market.sold = 0.0;
	partial_market.demand = 0.0;
	partial_market.desired = 0.0;
	partial_market.effective = 0.0;
	partial.core.phase_agriculture();
	CHECK(partial_market.sold == Approx(daily).epsilon(1e-6));
	CHECK(partial.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(10.0 + daily).epsilon(1e-6));

	// OFF: nenhum sinal novo; o lote inteiro da safra é levado no plantio
	// (comportamento legado byte a byte).
	BuyWorld off;
	off.add_crop();
	off.ws.day0_goods = false;
	off.ws.day = 0;
	off.ws.fertilizer_product = off.fertilizer;
	ogs::Market& off_market = off.ws.cities[0].markets[off.fertilizer];
	off_market.stock = 1000.0;
	off.core.phase_agriculture();
	CHECK(off_market.sold == Approx(season_need).epsilon(1e-6));
	CHECK(off_market.stock == Approx(1000.0 - season_need).epsilon(1e-6));
	CHECK(off_market.desired == Approx(0.0).epsilon(kEps));
	CHECK(off_market.effective == Approx(0.0).epsilon(kEps));
	CHECK(off.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(season_need).epsilon(1e-6));
	CHECK(off.ws.crop_plans[0].state[0].yield_scale
		== Approx(1.0).epsilon(1e-9));
	const std::vector<double> off_agri =
		off.core.agriculture_input_demand_for_diag();
	REQUIRE(off_agri.size() == 3);
	CHECK(off_agri[off.fertilizer] == Approx(0.0).epsilon(kEps));
	const std::vector<double> off_posted =
		off.core.city_input_demand_for_diag();
	REQUIRE(off_posted.size() == 3);
	CHECK(off_posted[off.fertilizer] == Approx(0.0).epsilon(kEps));
}

// §17.16 (fecho) — BOOTSTRAP: o seed do dia 0 abre o mercado com o MESMO
// coeficiente de dias do estoque de abertura dos insumos (§17.2.5,
// `day0_input_stock_days`) aplicado ao fluxo diário da lavoura — nunca o lote
// inteiro da primeira janela, que substituía meses de compra de comércio.
// OFF devolve zero.
TEST_CASE(
	"§17.16 religado: bootstrap do fertilizante e fluxo de N dias") {
	ogs::CropPlan plan;
	plan.product = 2;
	plan.city_index = 0;
	plan.n_kg_ha = 300.0;
	plan.area_ha = 365.0;
	plan.area_scale = 1.0;
	plan.season_count = 2;
	plan.seasons[0].plant_start_doy = 305;  // nov (2a janela)
	plan.seasons[0].plant_end_doy = 334;
	plan.seasons[0].harvest_start_doy = 60;
	plan.seasons[0].harvest_end_doy = 90;
	plan.seasons[0].share = 0.5;
	plan.seasons[1].plant_start_doy = 152;  // jun (1a janela)
	plan.seasons[1].plant_end_doy = 180;
	plan.seasons[1].harvest_start_doy = 250;
	plan.seasons[1].harvest_end_doy = 280;
	plan.seasons[1].share = 0.5;
	// 300 * 365 * 0,5 / (0,30 * 1000) = 182,5 t por safra.
	const double per_season = 182.5;
	CHECK(ogs::crop_season_fertilizer_t_annual(plan, 0)
		== Approx(per_season).epsilon(1e-9));
	CHECK(ogs::crop_season_fertilizer_t_annual(plan, 1)
		== Approx(per_season).epsilon(1e-9));
	// Fluxo anual da lavoura = 365 t/ano / 365 = 1 t/dia.
	CHECK(ogs::crop_plan_fertilizer_t_per_day(plan)
		== Approx(1.0).epsilon(1e-9));

	ogs::WorldState ws;
	ws.products = 3;
	ws.product_names = {"phosphate", "fertilizer", "wheat"};
	ws.fertilizer_product = 1;
	ws.day0_goods = true;
	// inventory_cover_days default 3 -> stock_days = max(kDay0GateDays, 3) = 10.
	CHECK(ws.inventory_cover_days == Approx(3.0).epsilon(1e-12));
	const double stock_days = ogs::goods_seed::day0_input_stock_days(ws);
	CHECK(stock_days == Approx(10.0).epsilon(1e-12));
	// O estoque de abertura é o fluxo de 10 dias, não o lote da janela.
	CHECK(ogs::crop_plan_bootstrap_fertilizer_t(plan, stock_days)
		== Approx(10.0).epsilon(1e-9));
	CHECK(ogs::crop_plan_bootstrap_fertilizer_t(plan, stock_days)
		< ogs::crop_season_fertilizer_t_annual(plan, 0));

	// inventory_cover_days maior alonga o estoque de abertura pelo MESMO
	// coeficiente do §17.2.5 (teto de 30 dias).
	ws.inventory_cover_days = 20.0;
	CHECK(ogs::goods_seed::day0_input_stock_days(ws)
		== Approx(20.0).epsilon(1e-12));
	CHECK(ogs::crop_plan_bootstrap_fertilizer_t(plan,
		ogs::goods_seed::day0_input_stock_days(ws))
		== Approx(20.0).epsilon(1e-9));
	ws.inventory_cover_days = 3.0;

	add_city(ws, "AAA_CITY", "AAA", 1000000.0);
	ws.crop_plans.push_back(plan);
	const std::vector<double> boot =
		ogs::agriculture_fertilizer_bootstrap(ws);
	REQUIRE(boot.size() == 3);
	CHECK(boot[ws.fertilizer_product] == Approx(10.0).epsilon(1e-9));

	ws.day0_goods = false;
	const std::vector<double> off_boot =
		ogs::agriculture_fertilizer_bootstrap(ws);
	REQUIRE(off_boot.size() == 3);
	CHECK(off_boot[ws.fertilizer_product] == Approx(0.0).epsilon(kEps));
}

// §17.16 (fecho) — ELO RENDIMENTO: lavoura SEM adubo colhe no piso 0,35.
// A prova é a tonelada entregue no mercado, não só o fator interno: plantio
// com estoque zero, colheita inteira do ciclo e soma do que entrou na
// prateleira = área × produtividade × share × piso.
TEST_CASE("§17.16 religado: lavoura sem adubo colhe no piso 0,35") {
	struct FloorWorld {
		ogs::WorldState ws;
		ogs::SimCore core{ws};
		int phosphate = 0;
		int fertilizer = 1;
		int wheat = 2;

		FloorWorld() {
			ws.active = true;
			ws.world_mode = true;
			ws.day0_goods = true;
			ws.day0_realistic = true;
			ws.basket_reanchor = true;
			ws.products = 3;
			ws.product_names = {"phosphate", "fertilizer", "wheat"};
			ws.product_kind = {"raw", "intermediate", "raw"};
			for (int index = 0; index < ws.products; ++index) {
				ws.product_lookup[ws.product_names[
					static_cast<std::size_t>(index)]] = index;
			}
			ws.base_prices[0] = 10.0;
			ws.base_prices[1] = 20.0;
			ws.base_prices[2] = 5.0;
			add_city(ws, "AAA_CITY", "AAA", 1000000.0);
			core.rebuild_indexes();
			ogs::CropSeasonPlan season;
			season.plant_start_doy = 1;
			season.plant_end_doy = 10;
			season.harvest_start_doy = 100;
			season.harvest_end_doy = 110;
			season.share = 1.0;
			core.set_crop_plan("AAA_CITY", wheat, 365.0, 1.0, {season});
			core.set_fertilizer_n("AAA_CITY", wheat, 300.0);
			core.rebuild_crop_indexes();
			ws.fertilizer_product = fertilizer;
		}
	};

	FloorWorld world;
	CHECK(world.ws.cities[0].markets[world.fertilizer].stock
		== Approx(0.0).epsilon(kEps));
	const double floor = ogs::kAgriNoFertilizerYieldFloor;

	// Dia 0 = 1º de janeiro: primeiro dia da janela de plantio. Mercado SEM
	// fertilizante -> aplica 0 t e o rendimento nasce no piso.
	world.ws.day = 0;
	world.core.phase_agriculture();
	const ogs::CropSeasonState& planted = world.ws.crop_plans[0].state[0];
	CHECK(planted.fertilizer_t == Approx(0.0).epsilon(kEps));
	CHECK(planted.yield_scale == Approx(floor).epsilon(1e-12));
	CHECK(world.ws.agri_fertilizer_today == Approx(0.0).epsilon(kEps));

	// Colheita inteira (d100..d110): o rendimento congelado é o piso e a
	// safra entregue é área × produtividade × piso.
	const double stock_before =
		world.ws.cities[0].markets[world.wheat].stock;
	for (int day = 99; day <= 109; ++day) {
		world.ws.day = day;
		world.core.phase_agriculture();
	}
	const ogs::CropSeasonState& harvested =
		world.ws.crop_plans[0].state[0];
	CHECK(harvested.harvest_yield_scale == Approx(floor).epsilon(1e-12));
	const double delivered =
		world.ws.cities[0].markets[world.wheat].stock - stock_before;
	CHECK(delivered == Approx(365.0 * 1.0 * floor).epsilon(1e-9));
	CHECK(world.ws.agri_harvests_today > 0);

	// Controle: com o adubo da janela inteira no mercado a mesma lavoura
	// rende 1,0 ao fim da janela de plantio (d1..d10).
	FloorWorld fed;
	fed.ws.cities[0].markets[fed.fertilizer].stock = 365.0;
	for (int day = 0; day < 10; ++day) {
		fed.ws.day = day;
		fed.core.phase_agriculture();
	}
	CHECK(fed.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(365.0).epsilon(1e-6));
	CHECK(fed.ws.crop_plans[0].state[0].yield_scale
		== Approx(1.0).epsilon(1e-9));
}

// §17.16 (P1) — o alvo derivado da BOM e' um FLUXO: o estoque do CONSUMIDOR
// (bootstrap de 10 dias, maior que a cobertura de 3) nao pode zera-lo. A
// reposicao so' acelera abaixo da cobertura e o piso e' a propria necessidade.
TEST_CASE("§17.16 C-DERIVED-DEMAND: piso de fluxo no alvo derivado") {
	using ogs::goods_demand::target_with_demand_flow;
	// Estoque de 10 dias > cobertura de 3: alvo = necessidade (nao 0).
	CHECK(target_with_demand_flow(100.0, 1000.0, 3.0, 0.5)
		== Approx(100.0));
	// Estoque exatamente na cobertura: mesma regra.
	CHECK(target_with_demand_flow(100.0, 300.0, 3.0, 0.5)
		== Approx(100.0));
	// Abaixo da cobertura: repoe 50% da distancia (nunca acima de 2,5x).
	CHECK(target_with_demand_flow(100.0, 0.0, 3.0, 0.5)
		== Approx(250.0));
	// Sem necessidade nao ha sinal derivado; NaN tambem cai no -1 (no_data).
	CHECK(target_with_demand_flow(0.0, 0.0, 3.0, 0.5) < 0.0);
	CHECK(target_with_demand_flow(std::nan(""), 0.0, 3.0, 0.5) < 0.0);
}

// §17.16 (P1) — a compra REAL da lavoura e' demanda derivada da BOM: entra
// ANTES da caminhada (fertilizante -> gas/fosfato) e nao e' zerada pelo
// estoque de 10 dias do consumidor. Mundo sintetico: mina de fosfato ->
// fabrica de fertilizante, safra de trigo comprando 36,5 t/dia.
TEST_CASE(
	"§17.16 C-DERIVED-DEMAND: lavoura desce a BOM e o estoque nao zera") {
	struct AgriWorld {
		ogs::WorldState ws;
		ogs::SimCore core{ws};
		int phosphate = 0;
		int fertilizer = 1;
		int wheat = 2;

		AgriWorld() {
			ws.active = true;
			ws.world_mode = true;
			ws.day0_goods = true;
			ws.day0_realistic = true;
			ws.basket_reanchor = true;
			ws.inventory_cover_days = 3.0;
			ws.inventory_recovery = 0.5;
			ws.products = 3;
			ws.product_names = {"phosphate", "fertilizer", "wheat"};
			ws.product_kind = {"raw", "intermediate", "raw"};
			for (int index = 0; index < ws.products; ++index) {
				ws.product_lookup[ws.product_names[
					static_cast<std::size_t>(index)]] = index;
			}
			ws.base_prices[0] = 10.0;
			ws.base_prices[1] = 30.0;
			ws.base_prices[2] = 5.0;
			add_recipe(ws, "fertilizer", fertilizer, 1.0, {phosphate}, 6.0);
			add_city(ws, "AAA_CITY", "AAA", 1000000.0);
			ws.cities[0].suitability[phosphate] = 1.0;
			for (int product = 0; product < ws.products; ++product) {
				ws.cities[0].markets[product].price = ws.base_prices[product];
			}
			ws.cities[0].deposits[phosphate].tracked = true;
			ws.cities[0].deposits[phosphate].quality = 1.0;
			ws.cities[0].deposits[phosphate].initial_kt = 1000.0;
			ws.cities[0].deposits[phosphate].remaining_kt = 1000.0;
			ws.cities[0].land_capacity[phosphate] = 1000.0;
			ogs::Building* mine = add_plant(
				ws, "MINA", ws.cities[0].id, phosphate, -1, 100.0);
			mine->stage_reserve_kt = 1.0e6;
			mine->stage_mined_kt = 0.0;
			add_plant(ws, "FABRICA", ws.cities[0].id, fertilizer, 0, 100.0);
			core.rebuild_indexes();
			ws.goods_demand_prev.assign(
				ws.cities.size() * ws.products, 0.0);
			ws.fertilizer_product = fertilizer;
		}

		void add_crop() {
			ogs::CropSeasonPlan season;
			season.plant_start_doy = 1;
			season.plant_end_doy = 10;
			season.harvest_start_doy = 100;
			season.harvest_end_doy = 110;
			season.share = 1.0;
			core.set_crop_plan("AAA_CITY", wheat, 365.0, 1.0, {season});
			core.set_fertilizer_n("AAA_CITY", wheat, 300.0);
			core.rebuild_crop_indexes();
		}
	};

	AgriWorld world;
	world.add_crop();
	ogs::City& city = world.ws.cities[0];
	// 300 kg N/ha * 365 ha / (0,30 * 1000) = 365 t na safra de 10 dias.
	const double daily = 36.5;
	const double ten_days = daily * 10.0;
	// Sem demanda FINAL: o unico sinal e' a compra real da lavoura.
	CHECK(world.ws.goods_demand_prev[world.fertilizer] == Approx(0.0));
	// Estoque de 10 dias no consumidor e venda local zero: pelo caminho local
	// o alvo da fabrica seria 0 (bootstrap coberto).
	city.markets[world.fertilizer].stock = ten_days;
	city.markets[world.phosphate].stock = ten_days;
	for (int product = 0; product < world.ws.products; ++product) {
		city.markets[product].supply = 0.0;
	}
	world.ws.day = 0;
	world.core.phase_production();
	// A compra postada entra como necessidade derivada ANTES da caminhada: a
	// fabrica produz o fluxo e o fosfato recebe o need_N da receita.
	CHECK(world.ws.produced_today[world.fertilizer]
		== Approx(daily).epsilon(1e-6));
	CHECK(world.ws.produced_today[world.phosphate]
		== Approx(daily).epsilon(1e-6));
	CHECK(city.industry_diag_derived_demand >= 2);

	// OFF: o caminho legado nao le a compra da lavoura como demanda derivada;
	// o estoque acima do alvo mantem a fabrica em zero.
	AgriWorld off;
	off.add_crop();
	off.ws.day0_goods = false;
	ogs::City& off_city = off.ws.cities[0];
	off_city.markets[off.fertilizer].stock = ten_days;
	off_city.markets[off.phosphate].stock = ten_days;
	for (int product = 0; product < off.ws.products; ++product) {
		off_city.markets[product].supply = 0.0;
	}
	off.ws.day = 0;
	off.core.phase_production();
	CHECK(off.ws.produced_today[off.fertilizer] == Approx(0.0).epsilon(kEps));
}
