// FB b2 (rework.investment_endogenous + sub-chave `industry`) - investimento
// endogeno INDUSTRIAL.
//
// Cobre o contrato do desenho FB2:
//   a) EMA 30 d do livro da planta, com semeadura na primeira observacao;
//   b) gatilho mensal margem >= 6% + unmet >= 8% e o gate de insumo
//      local/importavel/downstream;
//   c) tamanho/orcamento e funding caixa->poupanca->credito conservado;
//   d) depreciacao 4%/2% com manutencao e baixa 2x sem caixa;
//   e) saida gradual e hibernacao D-083 (mina sem trabalhador);
//   f) bordas (NaN, cpc degenerado, fila) e flag OFF inerte;
//   g) save aditivo por predio bit-exato;
//   h) assert t16 industrial.
//
// Os numeros sao fixture de teste, nao dado de simulacao.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/bank.h"
#include "sim/crisis.h"
#include "sim/deposit.h"
#include "sim/investment_endogenous.h"
#include "sim/investment_industry.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"

#include <cmath>
#include <stdexcept>
#include <string>

using doctest::Approx;

namespace {

ogs::Building* add_factory(ogs::test::PocketWorld& world,
		const std::string& id, const std::string& city_id,
		const std::string& recipe_id, double capacity) {
	ogs::Building building;
	building.id = id;
	building.city = city_id;
	building.owner = "private";
	building.output_product = world.product("planks");
	building.recipe = world.recipe(recipe_id);
	building.input_product = -1;
	building.capacity = capacity;
	building.capital_per_capacity = 1000.0;
	building.jobs = capacity;
	building.wage = 1.0;
	building.opex = ogs::port_to_money(capacity);
	building.output_scale = 1.0;
	building.utilization = 1.0;
	building.workers = capacity * 0.5;
	world.ws.buildings.push_back(building);
	world.core.rebuild_indexes();
	return &world.ws.buildings.back();
}

void enable_industry(ogs::test::PocketWorld& world) {
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(true);
}

void seed_book(ogs::Building& building, double revenue, double wages,
		double input, double opex) {
	building.revenue = ogs::port_to_money(revenue);
	building.paid_wages = ogs::port_to_money(wages);
	building.input_value = ogs::port_to_money(input);
	building.paid_opex = ogs::port_to_money(opex);
	building.costs = building.paid_wages + building.input_value
		+ building.paid_opex;
	building.profit = building.revenue - building.costs;
}

ogs::Group& group_by_id(ogs::test::PocketWorld& world, const std::string& id) {
	for (ogs::Group& group : world.ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("pocket_world: grupo ausente: " + id);
}

ogs::City& city_by_id(ogs::test::PocketWorld& world, const std::string& id) {
	for (ogs::City& city : world.ws.cities) {
		if (city.id == id) {
			return city;
		}
	}
	throw std::runtime_error("pocket_world: cidade ausente: " + id);
}

std::string first_difference(const std::string& left,
		const std::string& right) {
	std::size_t line = 1;
	std::size_t begin_left = 0;
	std::size_t begin_right = 0;
	std::string previous;
	while (begin_left <= left.size() && begin_right <= right.size()) {
		std::size_t end_left = left.find('\n', begin_left);
		std::size_t end_right = right.find('\n', begin_right);
		if (end_left == std::string::npos) { end_left = left.size(); }
		if (end_right == std::string::npos) { end_right = right.size(); }
		const std::string left_line = left.substr(begin_left,
			end_left - begin_left);
		const std::string right_line = right.substr(begin_right,
			end_right - begin_right);
		if (left_line != right_line) {
			return "linha " + std::to_string(line) + "\n  contexto: "
				+ previous + "\n  antes: " + left_line
				+ "\n  depois: " + right_line;
		}
		previous = left_line;
		if (end_left == left.size() || end_right == right.size()) {
			break;
		}
		begin_left = end_left + 1;
		begin_right = end_right + 1;
		++line;
	}
	return "sem linha diferente (tamanho diverge)";
}

}  // namespace

TEST_CASE("FB2: EMA por planta semeia na primeira observacao e usa 1/30") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	seed_book(*factory, 100.0, 30.0, 10.0, 10.0);
	factory->margin_obs = 0;
	factory->margin_ema = 0.0;
	world.ws.day = 1;
	world.core.industry_investment_observe(world.ws.cities[0]);
	CHECK(factory->margin_ema == Approx(0.50));
	CHECK(factory->margin_obs == 1);
	CHECK(factory->margin_last_day == 1);
	// Segunda amostra: 200 de receita e 50 de custos = 0,75.
	seed_book(*factory, 200.0, 30.0, 10.0, 10.0);
	world.core.industry_investment_observe(world.ws.cities[0]);
	CHECK(factory->margin_ema == Approx(0.50 + (0.75 - 0.50) / 30.0));
	CHECK(factory->margin_obs == 2);
	// Receita zero/NaN nao atualiza a EMA.
	factory->revenue = ogs::Money{};
	world.core.industry_investment_observe(world.ws.cities[0]);
	CHECK(factory->margin_ema == Approx(0.50 + (0.75 - 0.50) / 30.0));
	CHECK(factory->margin_obs == 2);
}

TEST_CASE("FB2: gatilho exige margem, unmet, observacoes e insumo") {
	namespace inv = ogs::investment_industry;
	using inv::Reject;
	const double ema = 0.20;
	const double unmet = 0.50;
	const int min_obs = ogs::kIndustryInvestmentMinObs;
	CHECK(inv::entry_gate(ema, min_obs - 1, unmet, true, true)
		== Reject::kNoData);
	CHECK(inv::entry_gate(std::nan(""), min_obs, unmet, true, true)
		== Reject::kNoData);
	CHECK(inv::entry_gate(ema, min_obs, unmet, false, true)
		== Reject::kNoInput);
	CHECK(inv::entry_gate(ema, min_obs, unmet, true, false)
		== Reject::kNoDownstream);
	CHECK(inv::entry_gate(ogs::kIndustryInvestmentEntryMargin - 0.01,
		min_obs, unmet, true, true) == Reject::kMarginLow);
	CHECK(inv::entry_gate(ema, min_obs,
		ogs::kIndustryInvestmentUnmetShare - 0.01, true, true)
		== Reject::kUnmetLow);
	CHECK(inv::entry_gate(ema, min_obs, unmet, true, true)
		== Reject::kNone);
	// Local OU importavel fecha a perna do insumo.
	CHECK(inv::input_ok(true, false));
	CHECK(inv::input_ok(false, true));
	CHECK_FALSE(inv::input_ok(false, false));
}

TEST_CASE("FB2: funding de caixa conserva o dinheiro e cria a expansao") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	city.firm_cash = ogs::port_to_money(1.0e6);
	city.pop.savings = ogs::port_to_money(0.0);
	const double capital = 20'000.0;
	const double before = world.core.money_total();
	world.core.industry_start_project(city, static_cast<int>(
		factory - world.ws.buildings.data()), 10.0, capital);
	REQUIRE(world.ws.construction_projects.size() == 1);
	const ogs::ConstructionProject& project =
		world.ws.construction_projects.back();
	CHECK(project.industry_expansion);
	CHECK(project.expand_existing);
	CHECK(project.capacity == Approx(10.0));
	CHECK(project.total_cost == ogs::port_to_money(capital));
	CHECK(world.core.money_total() == Approx(before));
	CHECK(city.industry_investment_started == 1);
	CHECK(city.industry_investment_capex_total == Approx(capital));
}

TEST_CASE("D-139 (leva 4): poupanca do funding industrial entra no fundo da obra") {
	// O funding industrial usa caixa -> poupanca -> credito. A poupanca
	// debitada das familias tem de virar orcamento da obra: antes o debito
	// era executado e ninguem recebia (dinheiro DESTRUIDO; sonda 8 d: -4
	// ticks em LSO-MAP no dia 7 e -2 em CAN-HAP no dia 8).
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	// Populacao zero: a reserva alimentar (que a poupanca preserva) e' nula,
	// entao o excedente que financia a obra e' a poupanca inteira.
	city.simulation_population = 0.0;
	city.firm_cash = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(5000.0);
	const double savings_before = ogs::port_to_double(city.pop.savings);
	const double before = world.core.money_total();
	world.core.industry_start_project(city, static_cast<int>(
		factory - world.ws.buildings.data()), 10.0, 6000.0);
	REQUIRE(world.ws.construction_projects.size() == 1);
	const ogs::ConstructionProject& project =
		world.ws.construction_projects.back();
	const double savings_paid =
		savings_before - ogs::port_to_double(city.pop.savings);
	REQUIRE(savings_paid > 0.0);
	// Orcamento = caixa do dono + poupanca das familias (o capital inteiro).
	CHECK(ogs::port_to_double(project.total_cost)
		== Approx(1000.0 + savings_paid).epsilon(1e-9));
	// Cada pagador debitou o que a obra recebeu: nada criado/destruido.
	CHECK(world.core.money_total() == Approx(before).epsilon(1e-9));
}

TEST_CASE("FB2: funding sem caixa/banco nao cria ativo nem dinheiro") {
	ogs::test::PocketWorld world(false);
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	city.firm_cash = ogs::port_to_money(0.0);
	city.pop.savings = ogs::port_to_money(0.0);
	const double before = world.core.money_total();
	world.core.industry_start_project(city, static_cast<int>(
		factory - world.ws.buildings.data()), 10.0, 20'000.0);
	CHECK(world.ws.construction_projects.empty());
	CHECK(world.core.money_total() == Approx(before));
	CHECK(city.firm_debt == ogs::Money{});
}

TEST_CASE("FB2: depreciacao 4% ao ano com manutencao e baixa 2x sem caixa") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 100.0);
	ogs::City& city = world.ws.cities[0];
	factory->capital_per_capacity = 1000.0;
	factory->capital_stock = ogs::port_to_money(100'000.0);
	factory->jobs = 100.0;
	factory->workers = 50.0;
	factory->margin_obs = 0;
	city.firm_cash = ogs::port_to_money(1.0e9);
	world.core.industry_investment_monthly(city);
	const double monthly = ogs::kIndustryInvestmentDepreciationEquipment / 12.0;
	CHECK(factory->capacity == Approx(100.0 * (1.0 - monthly)));
	CHECK(ogs::port_to_double(factory->capital_stock)
		== Approx(100'000.0 * (1.0 - monthly)));
	CHECK(factory->jobs == Approx(100.0 * (1.0 - monthly)));
	CHECK(city.industry_depreciation_month > 0.0);
	CHECK(city.industry_depreciation_due > 0.0);
	// Sem caixa para a manutencao: a taxa do mes dobra.
	ogs::Building* second = add_factory(world, "AGRA_FACTORY_2", "AGRA",
		"planks", 100.0);
	second->capital_per_capacity = 1000.0;
	second->capital_stock = ogs::port_to_money(100'000.0);
	second->margin_obs = 0;
	city.firm_cash = ogs::port_to_money(0.0);
	city.pop.savings = ogs::port_to_money(0.0);
	const int loss_before = second->loss_days;
	world.core.industry_investment_monthly(city);
	CHECK(second->capacity == Approx(100.0 * (1.0 - 2.0 * monthly)));
	CHECK(second->loss_days == loss_before + 1);
}

TEST_CASE("B4 call-site: manutencao de meio tick era recusada DEPOIS do debito e agora paga") {
	// Reproduz em miniatura o bug das 41,692 unidades: a manutencao mensal de
	// uma planta estatal tem fracao de tick (41,692016…) e o caixa e' JUSTO.
	// `industry_debit_owner` passa por `treasury::take_budget`, que quantiza ao
	// tick mais proximo: aqui o efetivo e' 41,6920 (arredonda para BAIXO). Sem
	// a tolerancia de 1 tick no call-site, a aprovacao comparava o efetivo com
	// o valor nao quantizado, recusava DEPOIS do debito e as 41,692 unidades
	// desapareciam do `money_total` (a contraparte nao recebia).
	ogs::test::PocketWorld world;
	enable_industry(world);
	world.ws.plant_maintenance = true;
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 100.0);
	factory->owner = "state";  // unico dono cujo debito quantiza em ticks
	factory->capital_per_capacity = 250.1521;
	factory->capital_stock = ogs::port_to_money(
		100.0 * factory->capital_per_capacity);
	factory->margin_obs = 0;
	ogs::City& city = world.ws.cities[0];
	const double maintenance = ogs::investment_industry::maintenance_cost(
		factory->capacity, factory->capital_per_capacity,
		ogs::investment_industry::depreciation_rate(*factory));
	REQUIRE(maintenance == Approx(41.6920167).epsilon(1e-6));
	// O tick mais proximo e' 41,6920: o efetivo fica 0,166 tick ABAIXO do
	// valor cobrado. Esse e' o caso que a tolerancia de 1 tick cobre.
	const double effective = ogs::port_to_double(ogs::port_to_money(maintenance));
	REQUIRE(effective == Approx(41.6920).epsilon(1e-9));
	REQUIRE(effective < maintenance);

	city.government_budget = ogs::port_to_money(maintenance);  // caixa justo
	const double service_before = ogs::port_to_double(city.service_cash);
	const double money_before = world.core.money_total();
	const double capacity_before = factory->capacity;
	const int loss_before = factory->loss_days;
	const double monthly = ogs::investment_industry::depreciation_rate(
		*factory) / 12.0;

	world.core.industry_investment_monthly(city);

	// Pagou: sem divida de manutencao e sem a baixa 2x do ativo.
	CHECK(factory->maintenance_paid_today == Approx(maintenance));
	CHECK(factory->loss_days == loss_before);
	CHECK_FALSE(factory->maintenance_delinquent);
	CHECK(factory->maintenance_unpaid_days == 0);
	// Unidades preservadas: a depreciacao e' a normal do mes (nao 2x).
	CHECK(factory->capacity == Approx(capacity_before * (1.0 - monthly)));
	// O dinheiro saiu do contador e chegou ao servico pelo MESMO efetivo. O
	// contador e' `Money`: nasce com `port_to_money(maintenance)` (41,6920 =
	// 416.920 ticks) e paga o proprio efetivo, entao fecha EXATO em zero - a
	// fracao de tick (41,6920167 - 41,6920) nunca existiu no caixa.
	CHECK(ogs::port_to_double(city.government_budget) == Approx(0.0));
	CHECK(ogs::port_to_double(city.service_cash) - service_before == Approx(effective));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
}

// D-139 (leva 2): transferencia grupo -> cidade tick-exata nas DUAS pontas.
// O dono grupo paga a manutencao pelo `Group::pay_cash` (floor em ticks) e a
// cidade credita no servico o valor EFETIVO devolvido. Antes o chamador
// devolvia o valor PEDIDO, entao a cidade recebia a fracao sub-tick que o
// grupo nao pagou - dinheiro criado na ponta recipiente a cada manutencao.
TEST_CASE("D-139: grupo -> cidade credita o MESMO ticks que o caixa debita") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	world.ws.plant_maintenance = true;
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY_T", "AGRA",
		"planks", 100.0);
	ogs::Group& group = group_by_id(world, "AAA_WOOD");
	factory->owner = "national:" + group.id;
	// maintenance = capacity * cpc * (taxa/12) * share = cpc / 6. Com
	// cpc = 250,1525 a manutencao e' 41,69208333 -> 416.920,8333 ticks:
	// floor (416.920) != round (416.921) e o bug antigo creditava o round.
	factory->capital_per_capacity = 250.1525;
	factory->capital_stock = ogs::port_to_money(
		100.0 * factory->capital_per_capacity);
	factory->margin_obs = 0;
	ogs::City& city = world.ws.cities[0];
	group.cash = ogs::port_to_money(1000.0);
	group.distributable = ogs::Money{};

	const double maintenance = ogs::investment_industry::maintenance_cost(
		factory->capacity, factory->capital_per_capacity,
		ogs::investment_industry::depreciation_rate(*factory));
	REQUIRE(maintenance > 0.0);
	const ogs::Money expected = ogs::port_to_money_floor(maintenance);
	REQUIRE(expected.ticks > 0);
	REQUIRE(ogs::port_to_money(maintenance).ticks != expected.ticks);

	const long long cash_before = group.cash.ticks;
	const long long service_before = city.service_cash.ticks;
	const double money_before = world.core.money_total();

	world.core.industry_investment_monthly(city);

	REQUIRE_FALSE(factory->maintenance_delinquent);
	const long long debited = cash_before - group.cash.ticks;
	const long long credited = city.service_cash.ticks - service_before;
	CHECK(debited == expected.ticks);
	CHECK(credited == debited);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
}

TEST_CASE("FB2: D-083 mina ociosa hiberna sem apagar divida") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::City& city = world.ws.cities[0];
	const int oil = world.product("oil");
	city.deposits[oil].tracked = true;
	city.deposits[oil].initial_kt = 1000.0;
	city.deposits[oil].remaining_kt = 1000.0;
	ogs::Building mine;
	mine.id = "AGRA_MINE";
	mine.city = "AGRA";
	mine.owner = "private";
	mine.recipe = -1;
	mine.input_product = -1;
	mine.output_product = oil;
	mine.capacity = 10.0;
	mine.capital_per_capacity = 2000.0;
	mine.jobs = 10.0;
	mine.workers = 0.0;
	mine.utilization = 0.0;
	mine.ramp_days = 0;
	mine.transition_days = 0;
	world.ws.buildings.push_back(mine);
	world.core.rebuild_indexes();
	ogs::Building& added = world.ws.buildings.back();
	city.firm_debt = ogs::port_to_money(50.0);
	for (int day = 0; day < ogs::kIndustryInvestmentIdleDays; ++day) {
		world.ws.day = day;
		world.core.industry_investment_observe(city);
	}
	CHECK(added.idle_days == ogs::kIndustryInvestmentIdleDays);
	CHECK(added.mothballed);
	CHECK(added.hibernated_by_b2);
	CHECK(city.industry_diag_idle_hibernate == 1);
	CHECK(city.firm_debt == ogs::port_to_money(50.0));
}

TEST_CASE("FB2: bordas - cpc degenerado, NaN e fila") {
	namespace inv = ogs::investment_industry;
	CHECK(inv::valid_capital_per_capacity(2000.0));
	CHECK_FALSE(inv::valid_capital_per_capacity(1.0));
	ogs::Building industrial;
	industrial.recipe = 0;
	ogs::Building primary;
	primary.recipe = -1;
	primary.input_product = -1;
	CHECK(inv::depreciation_rate(industrial) ==
		Approx(ogs::kIndustryInvestmentDepreciationEquipment));
	CHECK(inv::depreciation_rate(primary) ==
		Approx(ogs::kIndustryInvestmentDepreciationStructure));
	CHECK(inv::idle_should_hibernate(ogs::kIndustryInvestmentIdleDays));
	CHECK_FALSE(inv::idle_should_hibernate(
		ogs::kIndustryInvestmentIdleDays - 1));
	// cpc degenerado: o fechamento mensal usa a referencia da receita (k.9) e
	// nao divide por zero. Sem caixa, a baixa e' 2x.
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	factory->capital_per_capacity = 1.0;
	factory->capital_stock = ogs::Money{};
	const double capacity = factory->capacity;
	world.core.industry_investment_monthly(world.ws.cities[0]);
	CHECK(factory->capacity < capacity);
	CHECK(factory->capacity > 0.0);
}

TEST_CASE("FB2: flag OFF (mestra ou sub-chave) e' inerte") {
	ogs::test::PocketWorld world;
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	factory->margin_obs = 7;
	factory->margin_ema = 0.42;
	city.industry_profit_month = 1000.0;
	const double before = world.core.money_total();
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(false);
	world.core.industry_investment_observe(city);
	world.core.industry_investment_monthly(city);
	CHECK(factory->margin_obs == 7);
	CHECK(factory->margin_ema == Approx(0.42));
	CHECK(city.industry_profit_month == Approx(1000.0));
	CHECK(world.ws.construction_projects.empty());
	CHECK(world.core.money_total() == Approx(before));
	// Sub-chave ON sem a mestra tambem nao executa.
	world.core.set_investment_endogenous(false);
	world.core.set_investment_industry(true);
	world.core.industry_investment_observe(city);
	world.core.industry_investment_monthly(city);
	CHECK(factory->margin_obs == 7);
	CHECK(world.ws.construction_projects.empty());
}

TEST_CASE("FB2: fechamento mensal cria expansao quando o gatilho fecha") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	const int planks = world.product("planks");
	const int timber = world.product("timber");
	city.markets[planks].desired = 100.0;
	city.markets[planks].shortage = 50.0;
	city.markets[timber].stock = 100.0;
	city.firm_cash = ogs::port_to_money(1.0e6);
	city.pop.savings = ogs::port_to_money(0.0);
	city.industry_profit_month = 1.0e6;
	factory->margin_ema = 0.20;
	factory->margin_obs = ogs::kIndustryInvestmentMinObs;
	factory->margin_last_day = 30;
	world.ws.day = 30;
	world.core.industry_investment_monthly(city);
	REQUIRE(world.ws.construction_projects.size() == 1);
	CHECK(world.ws.construction_projects.back().industry_expansion);
	CHECK(city.industry_investment_started == 1);
	CHECK(city.industry_diag_no_input == 0);
	CHECK(city.industry_diag_no_downstream == 0);
}

TEST_CASE("FB2: gate de insumo barra planta sem insumo nem importacao") {
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	const int planks = world.product("planks");
	const int timber = world.product("timber");
	city.markets[planks].desired = 100.0;
	city.markets[planks].shortage = 50.0;
	city.markets[timber].stock = 0.0;
	city.import_price[timber] = 0.0;
	city.suitability[timber] = 0.0;
	city.industry_profit_month = 1.0e6;
	factory->margin_ema = 0.20;
	factory->margin_obs = ogs::kIndustryInvestmentMinObs;
	world.core.industry_investment_monthly(city);
	CHECK(world.ws.construction_projects.empty());
	CHECK(city.industry_diag_no_input >= 1);
}

TEST_CASE("FB2: t16 industrial acusa livro acima de receita + caixa") {
	namespace inv = ogs::investment_industry;
	CHECK(inv::book_within_revenue_cash(100.0, 80.0, 40.0));
	CHECK(inv::book_headroom(100.0, 80.0, 40.0) == Approx(20.0));
	CHECK_FALSE(inv::book_within_revenue_cash(100.0, 30.0, 40.0));
	CHECK_FALSE(inv::book_within_revenue_cash(
		std::nan(""), 10.0, 10.0));
	ogs::test::PocketWorld world;
	enable_industry(world);
	ogs::Building* factory = add_factory(world, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	ogs::City& city = world.ws.cities[0];
	city.firm_cash = ogs::port_to_money(0.0);
	const long long before = city.industry_t16_violations;
	seed_book(*factory, 10.0, 100.0, 50.0, 50.0);
	world.core.industry_investment_observe(city);
	CHECK(city.industry_t16_violations == before + 1);
}

TEST_CASE("FB2: save/load roundtrip preserva o bloco industrial") {
	ogs::test::PocketWorld source;
	enable_industry(source);
	source.ws.investment_industry_day = 7;
	ogs::Building* factory = add_factory(source, "AGRA_FACTORY", "AGRA",
		"planks", 10.0);
	factory->margin_ema = 0.123;
	factory->margin_obs = ogs::kIndustryInvestmentMinObs;
	factory->margin_last_day = 7;
	factory->capital_stock = ogs::port_to_money(9000.0);
	factory->consecutive_loss_months = 2;
	factory->shrinking = true;
	factory->idle_days = 4;
	factory->hibernated_by_b2 = true;
	ogs::City& city = source.ws.cities[0];
	city.industry_investment_day = 7;
	city.industry_profit_month = 42.0;
	city.industry_investment_budget = 21.0;
	city.industry_depreciation_month = 1.25;
	city.industry_depreciation_due = 3.5;
	city.industry_capital_stock = 100.0;
	city.industry_investment_capex_total = 20.0;
	city.industry_investment_started = 1;
	city.industry_investment_completed = 0;
	const std::string before = ogs::save::dump_json(
		ogs::save::to_value(source.ws, source.core));

	ogs::test::PocketWorld target;
	enable_industry(target);
	ogs::save::from_value(target.ws, target.core,
		ogs::save::to_value(source.ws, source.core));
	const ogs::Building* loaded = target.building("AGRA_FACTORY");
	REQUIRE(loaded != nullptr);
	CHECK(loaded->margin_ema == Approx(0.123));
	CHECK(loaded->margin_obs == ogs::kIndustryInvestmentMinObs);
	CHECK(ogs::port_to_double(loaded->capital_stock) == Approx(9000.0));
	CHECK(loaded->consecutive_loss_months == 2);
	CHECK(loaded->shrinking);
	CHECK(loaded->idle_days == 4);
	CHECK(loaded->hibernated_by_b2);
	CHECK(target.ws.investment_industry_day == 7);
	const ogs::City& loaded_city = target.ws.cities[0];
	CHECK(loaded_city.industry_investment_day == 7);
	CHECK(loaded_city.industry_profit_month == Approx(42.0));
	CHECK(loaded_city.industry_investment_budget == Approx(21.0));
	CHECK(loaded_city.industry_depreciation_due == Approx(3.5));
	CHECK(loaded_city.industry_investment_started == 1);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK_MESSAGE(after == before, first_difference(before, after));
}

// D-FB2 (fix de conservacao): o fechamento industrial chama `crisis::auction`
// fora do `crisis::phase`. O leilao paga os credores do vendedor com os
// depositos do banco (dinheiro fora do `money_total`), entao o delta precisa
// entrar em `bank_money_today`; sem isso o invariante do dia acusa dinheiro
// nao conservado e reverte o tick (ON 90 d parava no dia 90).
TEST_CASE("FB2: fechamento industrial com leilao conserva dinheiro bancario") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
	enable_industry(world);
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.name = "AAA bank";
	bank.name_status = "present";

	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");
	ogs::City& portus = city_by_id(world, "PORTUS");

	// Estado de teste: caixa/deposito limpos, o vendedor deve 1000 ao banco e
	// o comprador tem caixa para o leilao (o preco fica abaixo de 10000).
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.debt = ogs::port_to_money(0.0);
		group.credit_arrears = 0.0;
		group.debt_claims.clear();
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
	}
	for (auto& row : world.ws.banks) {
		row.second.loans = ogs::port_to_money(0.0);
		row.second.arrears = 0.0;
		row.second.deposits = ogs::port_to_money(0.0);
		row.second.deposits_funding = ogs::port_to_money(0.0);
		row.second.cash = ogs::Money{};
	}
	seller.debt_claims = { ogs::BankLoan{bank.id,
		ogs::port_to_money(800.0), 200.0, 0.0, 0} };
	seller.debt = ogs::port_to_money(800.0);
	seller.credit_arrears = 200.0;
	bank.loans = ogs::port_to_money(800.0);
	bank.arrears = 200.0;
	bank.deposits = ogs::port_to_money(1000.0);
	buyer.cash = ogs::port_to_money(10000.0);
	ogs::deposit::link(world.ws);

	// Planta no limiar de fechamento: cpc alto, capacidade no piso e 6 meses
	// de margem < -5%; o encolhe de 10% leva a capacidade abaixo do minimo.
	mill->capital_per_capacity = 100000.0;
	mill->capacity = ogs::kIndustryInvestmentMinCapacity;
	mill->jobs = mill->capacity;
	mill->workers = 0.0;
	mill->capital_stock = ogs::Money{};
	mill->margin_ema = -0.10;
	mill->consecutive_loss_months = ogs::kIndustryInvestmentShrinkMonths;
	mill->shrinking = false;

	world.ws.bank_money_today = 0.0;
	const double money_before = world.core.money_total();
	world.core.industry_investment_monthly(portus);

	// O predio passou pelo leilao (comprador AAA_FUEL, nao falencia) e a
	// divida do vendedor foi quitada com os depositos do banco.
	REQUIRE(world.ws.crisis_auctions == 1);
	CHECK(mill->owner == "national:AAA_FUEL");
	CHECK_FALSE(mill->bankrupt);
	CHECK(ogs::port_to_double(seller.debt) == Approx(0.0));
	CHECK(seller.credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(0.0));
	// O dinheiro bancario destruido (deposito pago ao credor) foi registrado:
	// a conservacao global fecha com o delta do dia.
	CHECK(world.ws.bank_money_today == Approx(-1000.0));
	const double money_after = world.core.money_total();
	CHECK(money_after == Approx(money_before + world.ws.bank_money_today));
	// Comprador pagou o preco; vendedor recebeu o resto depois dos credores.
	REQUIRE(ogs::port_to_double(buyer.cash) >= 0.0);
	CHECK(ogs::port_to_double(seller.cash) > 0.0);
}

TEST_CASE("FB2: depreciacao industrial nao cria dinheiro na distribuicao") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	enable_industry(world);
	world.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
	world.ws.day = 2;  // fora da cadencia mensal das duas cidades
	ogs::City& city = world.ws.cities[0];
	city.unified_cash = true;
	city.simulation_population = 0.0;
	city.pop.population = 0.0;
	city.pop.savings = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(100000.0);
	city.firm_cash = ogs::port_to_money(100000.0);
	city.service_sub = ogs::port_to_money(0.0);
	city.service_cash = ogs::port_to_money(0.0);
	city.private_cash = ogs::port_to_money(100000.0);
	city.government_budget = ogs::port_to_money(0.0);
	city.regional_budget_open_services = 0.0;
	city.regional_budget_open_works = 0.0;
	ogs::Building* priv = add_factory(world, "dep-priv", city.id,
		"planks", 10.0);
	// O accounting recalcula o livro da planta: receita rateada do produto e
	// custo = folha + opex + insumo. Receita 2.000 e custo 1.000 => lucro
	// privado 1.000. Nao ha planta estatal, entao o lucro estatal e' zero.
	city.revenue_by_product[priv->output_product] = ogs::port_to_money(2000.0);
	priv->paid_wages = ogs::port_to_money(1000.0);
	priv->paid_opex = ogs::Money{};
	priv->input_value = ogs::Money{};
	// A depreciação não monetária do b2 consome metade do lucro: o total
	// positivo fica 500, abaixo do lucro privado (1000). Sem o teto em [0,1]
	// da fatia privada, a parcela estatal vira −500 e o crédito de
	// `capital_income_next` excede o débito da firma em exatamente 500.
	city.industry_depreciation_due = 500.0;
	const double money_before = world.core.money_total();

	world.core.phase_accounting();

	CHECK(ogs::port_to_double(city.government_budget) == Approx(0.0).epsilon(1e-9));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}
