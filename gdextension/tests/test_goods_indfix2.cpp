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
	building.opex = capacity * 2.0;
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
	city.government_budget = 1000.0;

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
	off_city.government_budget = 1000.0;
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

// §17.16: a agricultura e' consumidora de fertilizante. O consumo do plantio
// entra na demanda postada (`city_input_demand`) e na necessidade derivada
// (`need_N`), entao uma mina de fosfato sem venda local passa a produzir por
// causa do plano de safra. OFF permanece intocado.
TEST_CASE(
	"§17.16: agricultura posta demanda de fertilizante e acorda o fosfato") {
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
			ogs::Building* mine = add_plant(
				ws, "FOSFATO", "AAA_CITY", phosphate, -1, 10.0);
			mine->stage_reserve_kt = 1000.0;
			mine->stage_mined_kt = 0.0;
			ws.cities[0].deposits[phosphate].tracked = true;
			ws.cities[0].deposits[phosphate].quality = 1.0;
			ws.cities[0].deposits[phosphate].initial_kt = 1000.0;
			ws.cities[0].deposits[phosphate].remaining_kt = 1000.0;
			core.rebuild_indexes();
			ws.goods_demand_prev.assign(
				ws.cities.size() * ws.products, 0.0);
		}

		void add_crop(double n_kg_ha) {
			ogs::CropSeasonPlan season;
			season.plant_start_doy = 1;
			season.plant_end_doy = 10;
			season.harvest_start_doy = 100;
			season.harvest_end_doy = 110;
			season.share = 1.0;
			core.set_crop_plan("AAA_CITY", wheat, 365.0, 1.0, {season});
			core.set_fertilizer_n("AAA_CITY", wheat, n_kg_ha);
			core.rebuild_crop_indexes();
		}

		void reset_day() {
			for (int product = 0; product < ws.products; ++product) {
				ws.cities[0].markets[product].supply = 0.0;
				ws.cities[0].markets[product].sold_prev = 0.0;
				ws.cities[0].markets[product].stock = 0.0;
				ws.produced_today[product] = 0.0;
			}
		}
	};

	AgriWorld world;
	// 300 kg N/ha * 365 ha / (0,30 * 1000) = 365 t/ano = 1 t/dia.
	world.add_crop(300.0);

	const std::vector<double> agri =
		world.core.agriculture_input_demand_for_diag();
	REQUIRE(agri.size() == 3);
	CHECK(agri[world.fertilizer] == Approx(1.0).epsilon(1e-9));

	// A demanda POSTADA (o que o comercio ve) inclui o fertilizante da
	// agricultura, mesmo sem nenhuma fabrica na cidade.
	const std::vector<double> posted =
		world.core.city_input_demand_for_diag();
	REQUIRE(posted.size() == 3);
	CHECK(posted[world.fertilizer] == Approx(1.0).epsilon(1e-9));

	// Sem venda local e com `cover=0` o bootstrap da mina e' zero. A
	// necessidade derivada da agricultura (fertilizer 1 -> phosphate 1) e' o
	// unico sinal que faz a mina produzir.
	world.reset_day();
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.phosphate]
		== Approx(1.0).epsilon(1e-6));

	// OFF: nenhuma demanda nova; o caminho legado do bootstrap primario
	// continua produzindo a capacidade (10), nao a necessidade derivada (1).
	world.ws.day0_goods = false;
	world.reset_day();
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.phosphate]
		== Approx(10.0).epsilon(1e-6));
	const std::vector<double> off_agri =
		world.core.agriculture_input_demand_for_diag();
	REQUIRE(off_agri.size() == 3);
	CHECK(off_agri[world.fertilizer] == Approx(0.0).epsilon(kEps));
	const std::vector<double> off_posted =
		world.core.city_input_demand_for_diag();
	REQUIRE(off_posted.size() == 3);
	CHECK(off_posted[world.fertilizer] == Approx(0.0).epsilon(kEps));
}

// §17.16 (fecho): a compra da lavoura e' o FLUXO diario que ela posta, nao o
// anual lump. Com estoque de sobra no mercado a lavoura leva 1 t/dia (a
// necessidade anual / 365) e o rendimento fica cheio; OFF mantem a compra
// anual do plantio (todo o estoque de uma vez).
TEST_CASE(
	"§17.16 fecho: lavoura compra o fluxo diario e a transacao fecha") {
	struct FlowWorld {
		ogs::WorldState ws;
		ogs::SimCore core{ws};
		int phosphate = 0;
		int fertilizer = 1;
		int wheat = 2;

		FlowWorld() {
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

		void add_crop(double n_kg_ha) {
			ogs::CropSeasonPlan season;
			season.plant_start_doy = 1;
			season.plant_end_doy = 10;
			season.harvest_start_doy = 100;
			season.harvest_end_doy = 110;
			season.share = 1.0;
			core.set_crop_plan("AAA_CITY", wheat, 365.0, 1.0, {season});
			core.set_fertilizer_n("AAA_CITY", wheat, n_kg_ha);
			core.rebuild_crop_indexes();
		}
	};

	FlowWorld world;
	// 300 kg N/ha * 365 ha / (0,30 * 1000) = 365 t/ano = 1 t/dia.
	world.add_crop(300.0);
	// Fabrica de fertilizante local: 1 t fosfato -> 1 t fertilizante.
	add_plant(world.ws, "FERT", "AAA_CITY", world.fertilizer, 0, 1.0);
	world.ws.cities[0].markets[world.phosphate].stock = 10.0;
	world.core.rebuild_indexes();

	// Dia 1 (dentro do plantio 1..10): a planta produz e a lavoura compra
	// exatamente o fluxo diario (1 t), nao as 365 t do ano.
	world.ws.fertilizer_product = world.fertilizer;
	world.ws.day = 1;
	world.ws.cities[0].markets[world.fertilizer].stock = 0.0;
	world.ws.cities[0].markets[world.fertilizer].sold = 0.0;
	world.core.phase_production();
	CHECK(world.ws.produced_today[world.fertilizer]
		== Approx(0.964).epsilon(1e-2));
	const double stock_after = world.ws.cities[0].markets[world.fertilizer].stock;
	REQUIRE(stock_after > 0.9);
	CHECK(world.ws.cities[0].markets[world.phosphate].sold
		== Approx(stock_after).epsilon(1e-6));
	// Estoque de sobra: a lavoura leva so' 1 t (o fluxo do dia).
	world.ws.cities[0].markets[world.fertilizer].stock = 10.0;
	world.ws.cities[0].markets[world.fertilizer].sold = 0.0;
	world.core.phase_agriculture();
	const ogs::Market& fert_market =
		world.ws.cities[0].markets[world.fertilizer];
	CHECK(fert_market.sold == Approx(1.0).epsilon(1e-6));
	CHECK(fert_market.stock == Approx(9.0).epsilon(1e-6));
	// Comprou o fluxo do dia: rendimento acima do piso (a primeira parcela do
	// ciclo civil nao e' comprada — o dia 0 e' estado inicial —, entao a
	// razao so' converge para 1 ao longo do ciclo).
	const double first_yield =
		world.ws.crop_plans[0].state[0].yield_scale;
	CHECK(first_yield > ogs::kAgriNoFertilizerYieldFloor + 1e-6);
	CHECK(world.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(1.0).epsilon(1e-6));

	// Com estoque grande, o dia seguinte compra outra vez so' o fluxo (nunca
	// o anual de uma vez).
	world.ws.day = 2;
	world.ws.cities[0].markets[world.fertilizer].stock = 100.0;
	world.ws.cities[0].markets[world.fertilizer].sold = 0.0;
	world.core.phase_agriculture();
	CHECK(world.ws.cities[0].markets[world.fertilizer].sold
		== Approx(1.0).epsilon(1e-6));
	CHECK(world.ws.cities[0].markets[world.fertilizer].stock
		== Approx(99.0).epsilon(1e-6));
	// A compra acumulou (2 t em 2 dias) e o rendimento subiu em direcao a 1.
	CHECK(world.ws.crop_plans[0].state[0].fertilizer_t
		== Approx(2.0).epsilon(1e-6));
	CHECK(world.ws.crop_plans[0].state[0].yield_scale > first_yield);

	// OFF: o caminho legado continua levando o estoque inteiro no plantio.
	FlowWorld off;
	off.add_crop(300.0);
	off.ws.day0_goods = false;
	off.ws.day = 1;
	off.ws.cities[0].markets[off.fertilizer].stock = 100.0;
	off.core.rebuild_indexes();
	off.ws.fertilizer_product = off.fertilizer;
	off.core.phase_agriculture();
	CHECK(off.ws.cities[0].markets[off.fertilizer].sold
		== Approx(100.0).epsilon(1e-6));
	CHECK(off.ws.cities[0].markets[off.fertilizer].stock
		== Approx(0.0).epsilon(1e-9));
}
