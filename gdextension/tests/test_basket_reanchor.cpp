// ESCALA §13.10/§13.11 — re-ancora da cesta NAO-SERVICO
// (`rework.basket_reanchor`).
//
// Provas:
//   1) ponto fixo do §13.10.3: USA t=6,77% e NGA t=20,11% fecham por
//      construcao (`C = F/t`, `H = sigma*C`, `B = (1-t-sigma)/t * F`);
//   2) guardas: `t`/`sigma` invalidos, `t+sigma >= 1` e budget negativo
//      ficam fora (no_data), sem divisao;
//   3) viabilidade §13.11: carencia > 0 onde a renda nao cobre e = 0 no
//      HIC-like; a realizacao cai proporcionalmente sem inventar renda;
//   4) water-filling por estrato: capa o quintil sem orcamento e redistribui
//      a sobra aos que tem folga (a mesma regra do servico);
//   5) integracao no `allocate_maslow`: alvo/realizado/carencia publicados e
//      conservacao (deduzir o gasto da poupanca deixa `money_total` igual);
//   6) OFF: flag default false, nenhum campo da cesta publicado.
//
// Os numeros de preco/custo sao parametros do TESTE (mundo de bolso), nao dado
// de simulacao.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/services_demand.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/urban_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>

using doctest::Approx;

namespace {

constexpr std::size_t kCityIndex = 0;
constexpr double kPeoplePerStratum = 20000.0;

void enable_maslow(ogs::WorldState& ws) {
	ws.people_rework.maslow = true;
	ws.people_rework.cohorts = true;
	for (int k = 0; k < 3; ++k) {
		ws.people_rework.maslow_elasticity[k] = ogs::kMaslowElasticity[k];
		ws.people_rework.maslow_income_exponent[k] =
			ogs::kMaslowIncomeExponent[k];
	}
	ws.people_rework.maslow_elasticity_valid = true;
	ws.people_rework.maslow_income_exponent_valid = true;
}

ogs::NeedsCategory category(const std::string& id, double per_capita_day,
		int product) {
	ogs::NeedsCategory item;
	item.id = id;
	item.per_capita_day = per_capita_day;
	item.substitutes.push_back(product);
	item.equivalence.push_back(1.0);
	return item;
}

void load_needs(ogs::WorldState& ws, int product) {
	ws.needs_loaded = true;
	ws.needs_food_level = 0;
	ws.needs_levels.assign(3, ogs::NeedsLevel{});
	ws.needs_levels[0].id = "basic";
	ws.needs_levels[0].weight = 1.0;
	ws.needs_levels[0].categories.push_back(
		category("food", ogs::kNeedPerCapita, product));
	ws.needs_levels[0].categories.push_back(
		category("clothing", 0.00002, product));
	ws.needs_levels[1].id = "life";
	ws.needs_levels[1].weight = 1.0;
	ws.needs_levels[1].categories.push_back(
		category("comfort", 0.00005, product));
	ws.needs_levels[2].id = "luxury";
	ws.needs_levels[2].weight = 1.0;
	ws.needs_levels[2].categories.push_back(
		category("luxury", 0.00002, product));
}

void seed_city(ogs::City& city, double budget_per_stratum) {
	city.simulation_population = kPeoplePerStratum * ogs::kIncomeStrata;
	city.pop.population = city.simulation_population;
	city.pop.cohorts.assign(ogs::kCohortCells, ogs::CohortCell{});
	city.pop.cohorts_ready = true;
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			ogs::CohortCell& cell = city.pop.cohorts[
				static_cast<std::size_t>(band * ogs::kIncomeStrata + s)];
			cell.people = kPeoplePerStratum / ogs::kCohortBands;
		}
	}
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_people[s] = kPeoplePerStratum;
		city.pop.stratum_net_income[s] = budget_per_stratum;
		city.pop.stratum_savings[s] = ogs::port_to_money(1000.0);
		city.pop.stratum_saving_rate[s] = 0.0;
		city.pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		city.pop.stratum_rent_bill[s] = 0.0;
	}
	city.pop.savings = ogs::port_to_money(1000.0 * ogs::kIncomeStrata);
	city.pop.satisfaction = 1.0;
	city.pop.level_want.assign(3, 0.0);
	city.pop.level_consumed.assign(3, 0.0);
	city.pop.level_satisfaction.assign(3, 0.0);
	city.pop.level_spend.assign(ogs::kMaxNeedsLevels, 0.0);
}

ogs::CityAccumScratch make_scratch(ogs::WorldState& ws) {
	ogs::CityAccumScratch scratch;
	scratch.consumed_total.assign(
		static_cast<std::size_t>(ws.products), 0.0);
	scratch.consumed_today.assign(
		static_cast<std::size_t>(ws.products), 0.0);
	scratch.n_products = static_cast<std::size_t>(ws.products);
	return scratch;
}

struct MaslowInputs {
	double need_s[ogs::kIncomeStrata] = {};
	double consumed_s[ogs::kIncomeStrata] = {};
	double people_s[ogs::kIncomeStrata] = {};
	double food_spend_s[ogs::kIncomeStrata] = {};
	double needs_budget[ogs::kIncomeStrata] = {};
	double spend_s[ogs::kIncomeStrata] = {};
	double cumulative_cost[ogs::kMaxNeedsLevels] = {};
	double food_unit_cost = 0.0;
	double needs_spent = 0.0;
};

MaslowInputs make_inputs(double budget_per_stratum, double cost0,
		double cost_life, double cost_lux) {
	MaslowInputs in;
	in.food_unit_cost = 40.0;
	in.cumulative_cost[0] = cost0;
	in.cumulative_cost[1] = cost0 + cost_life;
	in.cumulative_cost[2] = cost0 + cost_life + cost_lux;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		in.people_s[s] = kPeoplePerStratum;
		in.need_s[s] = kPeoplePerStratum * ogs::kNeedPerCapita;
		in.consumed_s[s] = in.need_s[s];
		in.food_spend_s[s] = 1.0;
		in.needs_budget[s] = budget_per_stratum;
	}
	return in;
}

}  // namespace

TEST_CASE("ESC13.10: ponto fixo USA 6,77% e NGA 20,11% pela formula") {
	// USA: t = share_food_hfce, sigma = service share_total, F = comida.
	const auto usa = ogs::services_demand::basket_anchor(
		1.129, 1.432, 0.6063, 0.0677, 1.0e9);
	REQUIRE(usa.valid);
	CHECK(usa.consumption_target == Approx(1.129 / 0.0677));
	CHECK(usa.food_spend / usa.consumption_target
		== Approx(0.0677).epsilon(1e-12));
	CHECK(usa.non_service_target == Approx(
		(1.0 - 0.6063) * usa.consumption_target));
	CHECK(usa.service_target == Approx(0.6063 * usa.consumption_target));
	CHECK(usa.basket_target == Approx(
		usa.non_service_target - usa.food_spend));
	CHECK(usa.goods_target == Approx(usa.basket_target - 1.432));
	// Forma fechada do doc: B = (1-t-sigma)/t * F.
	CHECK(usa.basket_target == Approx(
		(1.0 - 0.0677 - 0.6063) / 0.0677 * 1.129));

	// NGA: o mesmo fecho por construcao.
	const auto nga = ogs::services_demand::basket_anchor(
		0.418, 0.039, 0.5340, 0.2011, 1.0e9);
	REQUIRE(nga.valid);
	CHECK(nga.food_spend / nga.consumption_target
		== Approx(0.2011).epsilon(1e-12));
	CHECK(nga.basket_target == Approx(
		(1.0 - 0.2011 - 0.5340) / 0.2011 * 0.418));
	CHECK(nga.goods_target == Approx(nga.basket_target - 0.039));
}

TEST_CASE("ESC13.10: guardas t/sigma/t+sigma/budget ficam fora (no_data)") {
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		1.0, 0.0, 0.5, 0.0, 10.0).valid);  // t <= 0
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		1.0, 0.0, 0.5, 0.5, 10.0).valid);  // t+sigma >= 1
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		1.0, 0.0, 1.0, 0.1, 10.0).valid);  // sigma >= 1
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		0.0, 0.0, 0.5, 0.1, 10.0).valid);  // F <= 0
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		1.0, 0.0, 0.5, 0.1, -1.0).valid);  // budget < 0
	CHECK_FALSE(ogs::services_demand::basket_anchor(
		std::nan(""), 0.0, 0.5, 0.1, 10.0).valid);  // NaN
}

TEST_CASE("ESC13.11: carencia > 0 na renda curta e = 0 no HIC-like") {
	const auto hic = ogs::services_demand::basket_anchor(
		1.0, 1.0, 0.60, 0.10, 100.0);
	REQUIRE(hic.valid);
	CHECK_FALSE(hic.budget_capped);
	CHECK(hic.shortfall_budget == Approx(0.0));
	CHECK(hic.goods_feasible == Approx(hic.goods_target));
	CHECK(hic.service_feasible == Approx(hic.service_target));

	// LIC-like: C = 5, C_max = 1 + 0 + 0,5 = 1,5 -> bens nao cabem e o
	// servico consome o orcamento. A carencia e' declarada, nao calibrada.
	const auto lic = ogs::services_demand::basket_anchor(
		1.0, 0.0, 0.53, 0.20, 0.5);
	REQUIRE(lic.valid);
	CHECK(lic.budget_capped);
	CHECK(lic.shortfall_budget > 0.0);
	CHECK(lic.goods_feasible >= 0.0);
	CHECK(lic.goods_feasible + lic.service_feasible
		== Approx(0.5).epsilon(1e-12));
	// §13.10/§13.11 (Maslow): a comida e' paga ANTES da re-ancora; o corte
	// de renda cai so' em B e H, nunca em F. C factivel = F + aluguel +
	// orcamento (o piso fisico e' preservado).
	CHECK(lic.food_spend == Approx(1.0));
	CHECK(lic.consumption_feasible == Approx(
		lic.food_spend + lic.rent + lic.budget).epsilon(1e-12));
	CHECK(lic.goods_feasible < lic.goods_target);
	CHECK(lic.service_feasible < lic.service_target);
	// A share do servico e' respeitada quando o piso de renda permite.
	CHECK(lic.service_feasible <= 0.53 * lic.consumption_feasible + 1e-12);
}

TEST_CASE("ESC13.10: water-filling capa o quintil e redistribui a sobra") {
	double weight[5] = {1.0, 1.0, 1.0, 1.0, 1.0};
	double cap[5] = {0.1, 10.0, 10.0, 10.0, 10.0};
	double out[5] = {};
	ogs::services_demand::water_fill(4.0, weight, cap, 5, out);
	CHECK(out[0] == Approx(0.1));
	CHECK(out[1] + out[2] + out[3] + out[4] == Approx(3.9));
	CHECK(out[1] == Approx(0.975));
}

TEST_CASE("ESC13.10: allocate_maslow re-ancora, publica e conserva") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	world.ws.services_demand = true;
	world.ws.day0_realistic = true;
	world.ws.basket_reanchor = true;
	world.ws.food_consumption_shares["AAA"] = 0.10;
	world.ws.service_consumption_shares["AAA"] = 0.50;
	ogs::City& city = world.ws.cities[kCityIndex];
	city.nation = "AAA";
	seed_city(city, 100.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
	}
	city.markets[product].stock = 1.0e9;

	MaslowInputs in = make_inputs(100.0, 0.001, 0.0001, 0.0001);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	const double money_before = world.core.money_total();
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s,
		kPeoplePerStratum * ogs::kIncomeStrata, in.food_spend_s,
		in.needs_budget, in.food_unit_cost, in.spend_s, in.needs_spent);

	REQUIRE(city.pop.basket_reanchor_valid);
	CHECK(city.pop.basket_food_share == Approx(0.10));
	CHECK(city.pop.basket_service_share == Approx(0.50));
	// F = 5 XGS/dia; C = F/t = 50; N = 25; B = 20; G = B - 2,5 = 17,5.
	CHECK(city.pop.basket_consumption_target == Approx(50.0));
	CHECK(city.pop.basket_target == Approx(20.0));
	CHECK(city.pop.basket_goods_target == Approx(17.5));
	CHECK(city.pop.basket_service_target == Approx(25.0));
	CHECK(city.pop.basket_realized
		== Approx(city.pop.basket_goods_realized + 2.5));
	CHECK(city.pop.basket_shortfall >= 0.0);
	CHECK(city.pop.basket_shortfall_budget >= 0.0);
	CHECK(city.pop.basket_shortfall_offer >= 0.0);
	// O gasto (bens + servico) nunca passa o orcamento disponivel.
	double budget_total = 0.0;
	double spend_total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		budget_total += in.needs_budget[s];
		spend_total += in.spend_s[s];
	}
	CHECK(spend_total <= budget_total + 1e-9);
	// A publicacao deriva do mesmo ato: realizada = bens + servico.
	CHECK(spend_total == Approx(city.pop.basket_goods_realized
		+ ogs::port_to_double(city.pop.service_spend)).epsilon(1e-12));

	// Conservacao: o caller deduz o gasto da poupanca; o vendedor recebe o
	// mesmo valor. `money_total` nao muda (nada de dinheiro novo).
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_savings[s] = ogs::port_to_money(std::max(0.0,
			ogs::port_to_double(city.pop.stratum_savings[s]) - in.spend_s[s]));
	}
	double settled_savings = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		settled_savings += ogs::port_to_double(city.pop.stratum_savings[s]);
	}
	// B2: o escalar e' `Money` (cache da soma dos quintis).
	city.pop.savings = ogs::port_to_money(settled_savings);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
	CHECK(world.ws.maslow_diag.violations == 0);
}

TEST_CASE("ESC13.10: basket_reanchor OFF nao publica cesta") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	world.ws.services_demand = true;
	world.ws.day0_realistic = true;
	world.ws.basket_reanchor = false;
	world.ws.food_consumption_shares["AAA"] = 0.10;
	world.ws.service_consumption_shares["AAA"] = 0.50;
	ogs::City& city = world.ws.cities[kCityIndex];
	city.nation = "AAA";
	seed_city(city, 100.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
	}
	city.markets[product].stock = 1.0e9;
	MaslowInputs in = make_inputs(100.0, 0.001, 0.0001, 0.0001);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s,
		kPeoplePerStratum * ogs::kIncomeStrata, in.food_spend_s,
		in.needs_budget, in.food_unit_cost, in.spend_s, in.needs_spent);
	CHECK_FALSE(city.pop.basket_reanchor_valid);
	CHECK(city.pop.basket_target == 0.0);
	CHECK(city.pop.basket_shortfall == 0.0);
	CHECK(world.ws.maslow_diag.violations == 0);
}
