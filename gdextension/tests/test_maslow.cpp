// R5b - consumo por degraus de Maslow.
//
// Casos (R5_plano.md Â§2.2 e gate B):
//   1) identidades do gate B no MESMO ato de compra: maslow_spend[0] ==
//      food_spend, [1] == soma da reserva de aluguel, [2] == level_spend[0]
//      menos a comida, [3] == level_spend[1], [4] == level_spend[2], com
//      diagnostico zerado (identidade, orcamento e partida dobrada);
//   2) degrau NAO pago nao desce: demanda do degrau 2 maior que o alvo
//      elastico -> ninguem conta como atingindo 2 (0/1 continuam);
//   3) colchao R5-D7: maslow ON = `cushion_months` x 30 dias de cesta
//      COMPLETA; OFF mantem `kFoodReserveDays` (3650) de comida, bit a bit;
//   4) abertura de negocio (2o uso do colchao): a poupanca que nao cobria a
//      reserva de 10 anos passa a financiar o negocio com o colchao de 6
//      meses (o dono pediu a medida no gate).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/urban_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr std::size_t kCityIndex = 0;
constexpr double kPeoplePerStratum = 20000.0;

double relative_error(double measured, double expected) {
	return std::fabs(measured - expected) / std::max(1.0, std::fabs(expected));
}

// Liga o braco maslow com as curvas PROVISORIAS DECLARADAS (sim_constants.h;
// o plano nao fixa os numeros e o load exige as duas curvas validas).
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

// needs.json minimo: 3 niveis; o basic traz comida + roupa (como o dado).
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

// Cidade pronta para `allocate_maslow`: celulas 8x5 consistentes com as
// margens por estrato (o alocador usa `people_s`, `food_spend_s` e
// `stratum_rent_bill` do chamador).
void seed_city(ogs::City& city, double budget_per_stratum,
		double savings_per_stratum) {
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
		city.pop.stratum_savings[s] = ogs::port_to_money(savings_per_stratum);
		city.pop.stratum_saving_rate[s] = 0.0;
		city.pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		city.pop.stratum_rent_bill[s] = 0.0;
	}
	city.pop.savings = ogs::port_to_money(savings_per_stratum * ogs::kIncomeStrata);
	city.pop.satisfaction = 1.0;
	city.pop.level_want.assign(3, 0.0);
	city.pop.level_consumed.assign(3, 0.0);
	city.pop.level_satisfaction.assign(3, 0.0);
	// O caminho real (`init_pop_needs`) dimensiona as duas visoes; sem isso a
	// identidade do gate nao tem onde ler `level_spend`.
	city.pop.level_spend.assign(ogs::kMaxNeedsLevels, 0.0);
}

// Monta o scratch da mesma forma que `phase_income` (1 cidade por teste).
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

// Entrada balanceada: 20 mil pessoas por quintil, comida de 5 XGS rateada por
// pessoa, reserva de aluguel de 0,5 XGS por quintil.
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

} // namespace

TEST_CASE("R5b maslow: identificades do gate B no mesmo ato de compra") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_city(city, 1.0, 1000.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	double rent_total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
		rent_total += 0.5;
	}
	// Estoque suficiente: conforto e luxo podem ser comprados ate o alvo.
	city.markets[product].stock = 1.0e6;
	MaslowInputs in = make_inputs(1.0, 0.01, 0.01, 0.02);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);

	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, in.food_spend_s, in.needs_budget,
		in.food_unit_cost, in.spend_s, in.needs_spent);

	CHECK(ogs::port_to_double(city.pop.maslow_spend[0])
		== ogs::port_to_double(city.pop.food_spend));
	CHECK(relative_error(ogs::port_to_double(city.pop.maslow_spend[1]),
		rent_total) <= 1e-12);
	CHECK(relative_error(ogs::port_to_double(city.pop.maslow_spend[2]),
		city.pop.level_spend[0] - ogs::port_to_double(city.pop.food_spend))
		<= 1e-12);
	CHECK(relative_error(ogs::port_to_double(city.pop.maslow_spend[3]),
		city.pop.level_spend[1]) <= 1e-12);
	CHECK(relative_error(ogs::port_to_double(city.pop.maslow_spend[4]),
		city.pop.level_spend[2]) <= 1e-12);
	CHECK(ogs::port_to_double(city.pop.maslow_spend[2]) > 0.0);
	// identidade de fluxo: o gasto saido do caixa e' o mesmo das duas visoes.
	double pay = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pay += in.spend_s[s];
	}
	CHECK(relative_error(pay, ogs::port_to_double(city.pop.maslow_spend[2]
		+ city.pop.maslow_spend[3] + city.pop.maslow_spend[4])) <= 1e-12);
	CHECK(world.ws.maslow_diag.checks == 1);
	CHECK(world.ws.maslow_diag.violations == 0);
	CHECK(world.ws.maslow_diag.max_identity_error <= 1e-9);
	CHECK(world.ws.maslow_diag.max_budget_error <= 1e-9);
	CHECK(world.ws.maslow_diag.max_double_entry_error <= 1e-9);
}

TEST_CASE("R5b maslow: degrau nao pago nao desce") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_city(city, 1.0, 1000.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
	}
	city.markets[product].stock = 1.0e6;

	// Demanda do degrau 2 (cesta de 0,01 pc/dia) MUITO acima do alvo elastico
	// do orcamento de 1 XGS por quintil -> 0/1 contam, 2 NAO.
	MaslowInputs in = make_inputs(1.0, 0.01, 0.01, 0.02);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, in.food_spend_s, in.needs_budget,
		in.food_unit_cost, in.spend_s, in.needs_spent);
	const double population = city.simulation_population;
	CHECK(relative_error(city.pop.maslow_level[0], population) <= 1e-12);
	CHECK(relative_error(city.pop.maslow_level[1], population) <= 1e-12);
	CHECK(city.pop.maslow_level[2] == 0.0);
	CHECK(city.pop.maslow_level[3] == 0.0);
	CHECK(city.pop.maslow_level[4] == 0.0);

	// A cesta basica NAO-alimentar quase paga: o alvo cobre a demanda -> 2
	// passa a contar (a escada continua cumulativa, 3/4 seguem limitados).
	world.ws.maslow_diag = ogs::WorldState::MaslowDiag{};
	MaslowInputs cheap = make_inputs(1.0, 0.0001, 0.01, 0.02);
	ogs::CityAccumScratch scratch2 = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch2, cheap.cumulative_cost,
		cheap.need_s, cheap.consumed_s, cheap.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, cheap.food_spend_s, cheap.needs_budget,
		cheap.food_unit_cost, cheap.spend_s, cheap.needs_spent);
	CHECK(relative_error(city.pop.maslow_level[2], population) <= 1e-9);
	CHECK(city.pop.maslow_level[3] <= population + 1e-9);
}

TEST_CASE("C-HH-H: servico e' sigma do consumo total com renda disponivel") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	world.ws.services_demand = true;
	world.ws.service_consumption_shares["AAA"] = 0.5;
	ogs::City& city = world.ws.cities[kCityIndex];
	city.nation = "AAA";
	seed_city(city, 100.0, 1000.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
	}
	city.markets[product].stock = 1.0e6;
	// Cesta barata contra um orcamento grande: sobra renda para o servico.
	MaslowInputs in = make_inputs(100.0, 0.001, 0.0001, 0.0001);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, in.food_spend_s, in.needs_budget,
		in.food_unit_cost, in.spend_s, in.needs_spent);

	double consumption = 0.0;
	for (const ogs::Money value : city.pop.maslow_spend) {
		consumption += std::max(0.0, ogs::port_to_double(value));
	}
	REQUIRE(ogs::port_to_double(city.pop.service_spend) > 0.0);
	REQUIRE(consumption > 0.0);
	// Contrato C-HH-H: S/(S+nao-servico) == sigma do dado.
	CHECK(relative_error(ogs::port_to_double(city.pop.service_spend) / consumption,
		0.5) <= 1e-9);
	// O piso de comida continua pago e o servico nao o consome.
	CHECK(city.pop.maslow_spend[0] == city.pop.food_spend);
	CHECK(consumption >= ogs::port_to_double(city.pop.food_spend));
	CHECK(world.ws.maslow_diag.violations == 0);
}

TEST_CASE("C-HH-H: sem renda o servico nao inventa gasto (piso de comida)") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	world.ws.services_demand = true;
	world.ws.service_consumption_shares["AAA"] = 0.5;
	ogs::City& city = world.ws.cities[kCityIndex];
	city.nation = "AAA";
	seed_city(city, 0.0, 0.0);
	city.pop.food_spend = ogs::port_to_money(5.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = 0.5;
	}
	city.markets[product].stock = 1.0e6;
	MaslowInputs in = make_inputs(0.0, 0.001, 0.0001, 0.0001);
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, in.food_spend_s, in.needs_budget,
		in.food_unit_cost, in.spend_s, in.needs_spent);

	CHECK(ogs::port_to_double(city.pop.service_spend) == 0.0);
	CHECK(city.pop.maslow_spend[0] == city.pop.food_spend);
	CHECK(world.ws.maslow_diag.violations == 0);
}

TEST_CASE("C-HH-H: share sigma e do agregado mesmo com quintis desiguais") {
	ogs::test::PocketWorld world;
	const int product = world.product("planks");
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	enable_maslow(world.ws);
	world.ws.services_demand = true;
	world.ws.service_consumption_shares["AAA"] = 0.5;
	ogs::City& city = world.ws.cities[kCityIndex];
	city.nation = "AAA";
	seed_city(city, 100.0, 1000.0);
	// Dois quintis pobres (sem orcamento, comida+aluguel altos) e tres com
	// folga (comida+aluguel baixos). A identidade sigma e do agregado: a sobra
	// dos ricos tem de pagar o servico que os pobres nao alcancam.
	const double food_s[ogs::kIncomeStrata] = {5.0, 5.0, 1.0, 1.0, 1.0};
	const double rent_s[ogs::kIncomeStrata] = {5.0, 5.0, 0.0, 0.0, 0.0};
	const double budget_s[ogs::kIncomeStrata] = {0.0, 0.0, 100.0, 100.0, 100.0};
	city.pop.food_spend = ogs::port_to_money(13.0);
	MaslowInputs in = make_inputs(100.0, 0.001, 0.0001, 0.0001);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_rent_bill[s] = rent_s[s];
		in.food_spend_s[s] = food_s[s];
		in.needs_budget[s] = budget_s[s];
	}
	city.markets[product].stock = 1.0e6;
	ogs::CityAccumScratch scratch = make_scratch(world.ws);
	world.core.allocate_maslow(city, kCityIndex, scratch, in.cumulative_cost,
		in.need_s, in.consumed_s, in.people_s, kPeoplePerStratum
			* ogs::kIncomeStrata, in.food_spend_s, in.needs_budget,
		in.food_unit_cost, in.spend_s, in.needs_spent);

	double consumption = 0.0;
	for (const ogs::Money value : city.pop.maslow_spend) {
		consumption += std::max(0.0, ogs::port_to_double(value));
	}
	REQUIRE(ogs::port_to_double(city.pop.service_spend) > 0.0);
	REQUIRE(consumption > 0.0);
	CHECK(relative_error(ogs::port_to_double(city.pop.service_spend) / consumption,
		0.5) <= 1e-9);
	// Os pobres nao pagam servico (sem orcamento); o total sai dos ricos.
	CHECK(ogs::port_to_double(city.pop.service_spend) <= 300.0 + 1e-9);
	CHECK(world.ws.maslow_diag.violations == 0);
}

TEST_CASE("R5b maslow: colchao de 6 meses de cesta COMPLETA (180 d)") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int product = world.product("planks");
	REQUIRE(wheat >= 0);
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	world.ws.food_products.assign(1, wheat);
	world.ws.food_factors.assign(1, 1.0);
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_city(city, 1.0, 1000.0);
	city.pop.food_spend = ogs::port_to_money(5.0);

	const double need = city.simulation_population * ogs::kNeedPerCapita;
	double local = 0.0;
	double import = 0.0;
	double per_ge = 0.0;
	world.core.food_basket_cost(city, need, local, import, per_ge);
	REQUIRE(per_ge > 0.0);

	// OFF: exatamente a formula de antes (3650 dias de COMIDA).
	const double off_reserve = world.core.city_food_reserve(city);
	CHECK(off_reserve == need * ogs::kFoodReserveDays * per_ge);

	// ON: `cushion_months` x 30 dias da cesta COMPLETA (degraus 0 e 2..4).
	enable_maslow(world.ws);
	const double full_pc = world.core.full_basket_daily_pc(city, per_ge);
	REQUIRE(full_pc > 0.0);
	const double on_reserve = world.core.city_food_reserve(city);
	const double expected = world.ws.people_rework.cushion_months * 30.0
		* full_pc * city.simulation_population;
	CHECK(relative_error(on_reserve, expected) <= 1e-12);
	CHECK(on_reserve < off_reserve);

	// Unitario declarado (R5-D7): 6 meses = 180 dias, nao meio mes.
	CHECK(world.ws.people_rework.cushion_months == 6.0);
}

TEST_CASE("R5b maslow: colchao menor abre negocio de servico") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int product = world.product("planks");
	REQUIRE(wheat >= 0);
	REQUIRE(product >= 0);
	load_needs(world.ws, product);
	world.ws.food_products.assign(1, wheat);
	world.ws.food_factors.assign(1, 1.0);
	ogs::City& city = world.ws.cities[kCityIndex];
	seed_city(city, 1.0, 1000.0);
	city.pop.food_spend = ogs::port_to_money(5.0);

	const double need = city.simulation_population * ogs::kNeedPerCapita;
	double local = 0.0;
	double import = 0.0;
	double per_ge = 0.0;
	world.core.food_basket_cost(city, need, local, import, per_ge);
	REQUIRE(per_ge > 0.0);
	const double off_reserve = world.core.city_food_reserve(city);
	enable_maslow(world.ws);
	const double on_reserve = world.core.city_food_reserve(city);
	REQUIRE(on_reserve < off_reserve);

	// Setor de servico minimo (sem negocio: liquidez do setor = 0).
	ogs::WorldState& ws = world.ws;
	ws.service_sectors.assign(ogs::kMaxServiceSectors, ogs::ServiceSector{});
	ws.service_sectors[0].id = "basic_services";
	ws.service_sectors[0].jobs_per_unit = 1.0;
	ws.service_sectors[0].min_capacity = 1000.0;
	ws.service_sectors[0].capital_per_unit = 1.0;
	world.core.rebuild_service_indexes();

	// Poupanca acima do colchao de 6 meses e abaixo do de 10 anos.
	const double savings = 0.5 * (on_reserve + off_reserve);
	const double per_stratum = savings / ogs::kIncomeStrata;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_savings[s] = ogs::port_to_money(per_stratum);
	}
	city.pop.savings = ogs::port_to_money(savings);
	const double capital = 10.0;

	CHECK(world.core.service_open(city, 0, 1.0, capital));
	// O dinheiro saiu da poupanca e entrou no setor (nao foi criado).
	CHECK(relative_error(ogs::port_to_double(city.service_cash), capital) <= 1e-12);
	CHECK(ogs::port_to_double(city.pop.savings) < savings);

	// O MESMO mundo com o colchao OFF nao abre: a reserva de 10 anos protege
	// a poupanca inteira (comportamento de antes, bit a bit).
	ogs::test::PocketWorld off_world;
	load_needs(off_world.ws, off_world.product("planks"));
	off_world.ws.food_products.assign(1, off_world.product("wheat"));
	off_world.ws.food_factors.assign(1, 1.0);
	ogs::City& off_city = off_world.ws.cities[kCityIndex];
	seed_city(off_city, 1.0, 1000.0);
	off_city.pop.savings = ogs::port_to_money(off_reserve * 0.5);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		off_city.pop.stratum_savings[s] = ogs::port_to_money(
			ogs::port_to_double(off_city.pop.savings) / ogs::kIncomeStrata);
	}
	off_world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	off_world.ws.service_sectors[0].id = "basic_services";
	off_world.ws.service_sectors[0].jobs_per_unit = 1.0;
	off_world.ws.service_sectors[0].min_capacity = 1000.0;
	off_world.ws.service_sectors[0].capital_per_unit = 1.0;
	off_world.core.rebuild_service_indexes();
	CHECK_FALSE(off_world.core.service_open(off_city, 0, 1.0, capital));
}

