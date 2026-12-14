// ESCALA leva 4 — dia 0 realista (D-ESC-11/12/17/18).
//
// Prova o contrato do seed:
//   a) ponto fixo fecha (P = formal x w_s; R = P/h; H = phi R;
//      C >= H + piso da cesta e C <= Y);
//   b) split informal soma (formal + informal_service == service_jobs) e a
//      conta unica usa S x w_s como teto;
//   c) firmas contam: Sigma business.jobs == formal e Sigma capital_left ==
//      service_cash (nada impresso);
//   d) conservacao do seed: money_total antes == depois (W e' transferencia);
//   e) H4: o pool nao-familias e' transferido das firmas/governo para o
//      servico, sem mudar money_total;
//   f) flag OFF e' inerte (nenhum campo/caminho novo);
//   g) nacao sem dado = no_data visivel, nunca kServiceShare=0,30.
//
// Os numeros do fixture sao PARAMETROS DO TESTE (mundo de bolso), nao dado de
// jogo. O objetivo e' a identidade contabil, nao a aderencia a USA/NGA.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/day0_realistic.h"
#include "sim/employment.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/save_value.h"
#include "sim/sim_labor.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

ogs::day0_realistic::Inputs sample_inputs() {
	ogs::day0_realistic::Inputs in;
	in.labor_force = 1000.0;
	in.unemployment_rate = 0.10;
	in.agriculture_share = 0.20;
	in.industry_share = 0.30;
	in.services_share = 0.50;
	in.informal_share = 0.20;
	in.service_wage = 0.20;
	in.sigma = 0.50;
	in.food_spend = 1.0;
	in.service_cash = 0.0;
	return in;
}

void load_pocket_services(ogs::test::PocketWorld& world) {
	world.ws.service_sectors.assign(2, ogs::ServiceSector{});
	for (int sector = 0; sector < 2; ++sector) {
		ogs::ServiceSector& definition =
			world.ws.service_sectors[static_cast<std::size_t>(sector)];
		definition.id = "s" + std::to_string(sector);
		definition.name_pt = definition.id;
		definition.name_en = definition.id;
		definition.name_es = definition.id;
		definition.price = 1.0;
		definition.min_capacity = 5.0;
		definition.jobs_per_unit = 2.0;
		definition.capital_per_unit = 1.0;
		for (int level = 0; level < ogs::kMaxNeedsLevels; ++level) {
			definition.pop_share[level] = sector == 0 ? 1.0 : 0.5;
		}
	}
	world.ws.services_loaded = true;
}

void seed_pocket_nation(ogs::test::PocketWorld& world) {
	// A fixture tem uma nacao (AAA) e duas cidades. Forca/manha/caixa sao
	// numeros do TESTE.
	for (ogs::City& city : world.ws.cities) {
		city.nation = "AAA";
		city.simulation_population = 500.0;
		city.pop.population = 500.0;
		city.pop.labor_force = 250.0;
		city.pop.savings = ogs::port_to_money(100.0);
		city.service_cash = ogs::port_to_money(10.0);
		// Fontes do H4 (pool nao-familias): caixa das firmas e orcamento do
		// governo. Sao numeros do TESTE, so para a transferencia existir.
		city.firm_cash = ogs::port_to_money(40.0);
		city.government_budget = ogs::port_to_money(20.0);
		city.pop.informal_share = 0.0;
		city.external_income_index = 1.0;
	}
	world.ws.informal_rates["AAA"] = 0.20;
	world.ws.service_consumption_shares["AAA"] = 0.60;
	ogs::WorldState::SectorEmployment2026 row;
	row.agriculture = 0.20;
	row.industry = 0.30;
	row.services = 0.50;
	row.valid = true;
	row.status = "ok";
	world.ws.sector_employment_2026["AAA"] = row;
	world.ws.sector_employment_2026_loaded = true;
	world.ws.unemployment_rates["AAA"] = 0.10;
	world.ws.service_wage_seed["AAA"] = 0.20;
	world.ws.service_wage_seed_loaded = true;
	load_pocket_services(world);
}

// Prepara o mercado de trabalho PERSISTENTE para o contrato do seed: perfil
// de trabalho/educacao antes do seed, sem coorte em formacao (a forca por
// nivel nao muda entre a semeadura e o primeiro dia) e celulas etarias com
// `people` (a fixture nao carrega dado demografico; so' o rateio importa).
void prime_persistent_employment(ogs::test::PocketWorld& world) {
	world.ws.people_rework.employment = true;
	for (ogs::City& city : world.ws.cities) {
		world.core.apply_labor_profile(city);
		for (int level = 0; level < ogs::kEducationLevels; ++level) {
			city.pop.studying[level] = 0.0;
		}
		city.pop.cohorts.assign(ogs::kCohortCells, ogs::CohortCell{});
		const double people_each =
			city.pop.population / double(ogs::kCohortCells);
		for (ogs::CohortCell& cell : city.pop.cohorts) {
			cell.people = people_each;
			cell.female = people_each * 0.5;
		}
		city.pop.cohorts_ready = true;
	}
}

double service_payroll_per_job(const ogs::City& city) {
	double per_job = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		per_job += ogs::kLaborServiceMix[level]
			* city.pop.wage_by_level[level];
	}
	return per_job;
}

}  // namespace

TEST_CASE("ESCALA day0: ponto fixo fecha e consumo paga a cesta") {
	const auto in = sample_inputs();
	const ogs::day0_realistic::Plan plan = ogs::day0_realistic::plan(in);
	REQUIRE(plan.valid);
	CHECK(plan.employed_ilo == Approx(900.0));
	CHECK(plan.service_jobs == Approx(450.0));
	CHECK(plan.informal_service_jobs == Approx(90.0));
	CHECK(plan.formal_service_jobs == Approx(360.0));
	// P = S_formal x w_s; o teto S x w_s e' publicado a parte.
	CHECK(plan.payroll == Approx(360.0 * 0.20));
	CHECK(plan.total_payroll == Approx(450.0 * 0.20));
	// C-H4-DENOM: R/H4 e W usam a base TOTAL (a mesma folha do tick).
	CHECK(plan.revenue == Approx(plan.total_payroll / 0.69));
	CHECK(plan.household_spend == Approx(0.45 * plan.revenue));
	// C = max(H/0,5, H + comida); com sigma 0,5 o envelope manda.
	CHECK(plan.consumption == Approx(plan.household_spend / 0.50));
	CHECK(plan.consumption >= plan.household_spend + in.food_spend - 1e-9);
	CHECK(plan.consumption <= plan.income + 1e-9);
	CHECK(plan.working_capital == Approx(plan.total_payroll));
}

TEST_CASE("ESCALA day0: split informal soma e bordas recusam") {
	const auto in = sample_inputs();
	const ogs::day0_realistic::Plan plan = ogs::day0_realistic::plan(in);
	REQUIRE(plan.valid);
	CHECK(plan.formal_service_jobs + plan.informal_service_jobs
		== Approx(plan.service_jobs));
	// Shamas que nao fecham em 1, w<=0, u fora de [0,1) e L<=0 recusam.
	auto bad = in;
	bad.services_share = 0.40;
	CHECK_FALSE(ogs::day0_realistic::plan(bad).valid);
	bad = in;
	bad.service_wage = 0.0;
	CHECK_FALSE(ogs::day0_realistic::plan(bad).valid);
	bad = in;
	bad.unemployment_rate = 1.0;
	CHECK_FALSE(ogs::day0_realistic::plan(bad).valid);
	bad = in;
	bad.labor_force = 0.0;
	CHECK_FALSE(ogs::day0_realistic::plan(bad).valid);
}

TEST_CASE("ESCALA day0: seed conserva dinheiro, conta firmas e split") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	const double money_before = world.core.money_total();
	const double jobs_before = world.ws.cities[0].service_jobs;
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	CHECK(world.core.money_total() == Approx(money_before));
	double formal = 0.0;
	double informal = 0.0;
	double total = 0.0;
	double business_jobs = 0.0;
	double capital = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		if (!city.day0_seeded) {
			continue;
		}
		formal += city.service_jobs_formal;
		informal += city.service_jobs_informal;
		total += city.service_jobs;
		CHECK(city.service_jobs_formal + city.service_jobs_informal
			== Approx(city.service_jobs));
		CHECK(city.service_jobs > jobs_before);
		CHECK(city.service_wage == Approx(0.20));
	}
	for (const ogs::ServiceBusiness& business : world.ws.service_businesses) {
		business_jobs += business.jobs;
		capital += business.capital_left;
	}
	CHECK(formal + informal == Approx(total));
	CHECK(business_jobs == Approx(formal));
	CHECK(capital == Approx(ogs::port_to_double(world.ws.cities[0].service_cash)
		+ ogs::port_to_double(world.ws.cities[1].service_cash)));
	// W foi transferido da poupanca (nao impresso): o caixa subiu.
	CHECK(ogs::port_to_double(world.ws.cities[0].service_cash) > 10.0);
	CHECK(ogs::port_to_double(world.ws.cities[0].pop.savings) < 100.0);
}

TEST_CASE("ESCALA day0: H4 re-ancora o pool nao-familias sem imprimir") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	const double money_before = world.core.money_total();
	const double firms_before = ogs::port_to_double(world.ws.cities[0].firm_cash)
		+ ogs::port_to_double(world.ws.cities[1].firm_cash);
	const double government_before = ogs::port_to_double(world.ws.cities[0].government_budget)
		+ ogs::port_to_double(world.ws.cities[1].government_budget);
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	// A transferencia e' entre fontes e o setor de servico: o total de
	// dinheiro do mundo nao muda.
	CHECK(world.core.money_total() == Approx(money_before));
	double b2b_paid = 0.0;
	double government_paid = 0.0;
	double target = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		if (!city.day0_seeded) {
			continue;
		}
		CHECK(city.day0_b2b_share + city.day0_government_share
			== Approx(1.0));
		// C-H4-DENOM: W e' a folha TOTAL (a mesma que o tick paga), nao a
		// formal. Com 20% de informalidade o alvo e' MAIOR que o formal.
		CHECK(city.day0_working_capital
			== Approx(city.service_jobs * city.service_wage));
		CHECK(city.day0_working_capital > city.service_jobs_formal
			* city.service_wage + 1e-9);
		// O alvo e' (1 - phi) x R, com R = P/h do proprio seed.
		CHECK(city.day0_nonhousehold_target == Approx(
			(1.0 - ogs::day0_realistic::kSeedHouseholdShare)
			* city.day0_working_capital
			/ ogs::day0_realistic::kSeedPayrollShare));
		CHECK(city.day0_b2b_paid + city.day0_government_paid
			<= city.day0_nonhousehold_target + 1e-9);
		CHECK(city.opex_revenue >= city.day0_b2b_paid - 1e-9);
		CHECK(city.service_government_revenue
			>= city.day0_government_paid - 1e-9);
		b2b_paid += city.day0_b2b_paid;
		government_paid += city.day0_government_paid;
		target += city.day0_nonhousehold_target;
	}
	CHECK(target > 0.0);
	CHECK(b2b_paid + government_paid > 0.0);
	// O caixa das fontes CAIU exatamente o que o servico recebeu.
	const double firms_after = ogs::port_to_double(world.ws.cities[0].firm_cash)
		+ ogs::port_to_double(world.ws.cities[1].firm_cash);
	const double government_after = ogs::port_to_double(world.ws.cities[0].government_budget)
		+ ogs::port_to_double(world.ws.cities[1].government_budget);
	CHECK((firms_before - firms_after) + (government_before
		- government_after) == Approx(b2b_paid + government_paid));
}

TEST_CASE("ESCALA day0: agregado substitui a cauda e preserva somas") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	world.core.set_day0_realistic(true);
	world.core.set_service_tail_aggregate(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	// A cauda nao cria mais linha por firma; tudo vira agregado cidade x setor.
	CHECK(world.ws.service_businesses.empty());
	CHECK_FALSE(world.ws.service_aggregates.empty());
	double formal = 0.0;
	double aggregate_jobs = 0.0;
	double aggregate_capital = 0.0;
	double service_cash = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		if (!city.day0_seeded) {
			continue;
		}
		formal += city.service_jobs_formal;
		service_cash += ogs::port_to_double(city.service_cash);
	}
	int aggregate_count = 0;
	for (const ogs::ServiceAggregate& aggregate : world.ws.service_aggregates) {
		aggregate_count += aggregate.count;
		aggregate_jobs += aggregate.jobs;
		aggregate_capital += aggregate.capital_left;
	}
	CHECK(aggregate_jobs == Approx(formal).epsilon(1e-9));
	CHECK(aggregate_capital == Approx(service_cash).epsilon(1e-9));
	// Contagem publicada = Sigma aggregate.count (nenhuma firma individual).
	CHECK(world.ws.cities[0].service_business_count
		+ world.ws.cities[1].service_business_count == aggregate_count);
	CHECK(aggregate_count > 0);
}

TEST_CASE("ESCALA day0: zona COM lotada limita o agregado e declara o excedente") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	// Capacidade COM por cidade = 50 trabalhadores (FAR LOW=1, 25 m2/worker).
	constexpr double kCapacityWorkers = 50.0;
	const double com_km2 = kCapacityWorkers * 25.0 / 1.0e6;
	world.ws.land.assign(world.ws.cities.size(), ogs::CityLand{});
	for (ogs::CityLand& land : world.ws.land) {
		land.area_km2[ogs::ZONE_COM] = com_km2;
		land.max_density[ogs::ZONE_COM] = ogs::DENSITY_LOW;
		land.zone_fill[ogs::ZONE_COM] = 1.0;
	}
	world.core.set_day0_realistic(true);
	world.core.set_service_tail_aggregate(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	double formal = 0.0;
	double informal = 0.0;
	double aggregate_jobs = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		if (!city.day0_seeded) {
			continue;
		}
		formal += city.service_jobs_formal;
		informal += city.service_jobs_informal;
		CHECK(city.service_jobs_formal <= kCapacityWorkers + 1e-9);
		CHECK(city.service_jobs_formal + city.service_jobs_informal
			== Approx(city.service_jobs));
	}
	for (const ogs::ServiceAggregate& aggregate : world.ws.service_aggregates) {
		aggregate_jobs += aggregate.jobs;
	}
	CHECK(aggregate_jobs == Approx(formal).epsilon(1e-9));
	// O excedente foi DECLARADO, nunca descartado em silencio.
	CHECK(world.ws.day0_config_note.find("com cheio") != std::string::npos);
}

TEST_CASE("ESCALA day0: flag OFF e' inerte") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	const double jobs = world.ws.cities[0].service_jobs;
	const std::size_t businesses = world.ws.service_businesses.size();
	world.core.set_day0_realistic(false);
	world.core.seed_day0_realistic();
	CHECK(world.ws.cities[0].service_jobs == Approx(jobs));
	CHECK(world.ws.service_businesses.size() == businesses);
	CHECK_FALSE(world.ws.day0_seeded);
	CHECK_FALSE(world.ws.cities[0].day0_seeded);
}

// C1 (ESCALA §15.4-A): as 8 nacoes em que `alvo/(1-inf) >= 1` tinham o
// emprego ZERADO no dia 0 (clamp do desemprego formal em 100% da forca). Com
// `u_formal = u_alvo` o emprego fica > 0 e a taxa formal reproduz o alvo.
// Os pares inf/alvo abaixo sao os do diagnostico §15.1 (dado ILOSTAT), nao
// numeros de jogo; o mundo de bolso so' troca a nacao AAA.
TEST_CASE("ESCALA C1: alvo ILO vira u_formal e nao zera o emprego") {
	struct Case {
		const char* tag;
		double informality;
		double target;
	};
	const Case cases[] = {
		{"AGO", 0.953, 0.104},
		{"MWI", 0.925, 0.154},
		{"LSO", 0.891, 0.187},
		{"SDN", 0.942, 0.075},
		{"TCD", 0.976, 0.031},
		{"GAB", 0.861, 0.174},
		{"BFA", 0.938, 0.071},
		{"BWA", 0.756, 0.244},
	};
	for (const Case& item : cases) {
		CAPTURE(item.tag);
		ogs::test::PocketWorld world;
		seed_pocket_nation(world);
		world.ws.informal_rates["AAA"] = item.informality;
		world.ws.unemployment_rates["AAA"] = item.target;
		world.core.set_day0_realistic(true);
		world.core.seed_day0_realistic();
		REQUIRE(world.ws.day0_seeded);
		for (const ogs::City& city : world.ws.cities) {
			REQUIRE(city.day0_seeded);
			REQUIRE(city.pop.labor_force > 0.0);
			// u_formal = u_alvo (o alvo NAO e' mais dividido por 1-inf).
			CHECK(city.pop.unemployed / city.pop.labor_force
				== Approx(item.target).epsilon(1e-9));
			CHECK(city.pop.unemployed
				== Approx(item.target * city.pop.labor_force).epsilon(1e-9));
			CHECK(city.pop.employed > 0.0);
			// C1-A: a metrica publicada no mundo ON e' a taxa do desemprego,
			// sem o desconto, e reproduz o alvo ja' no dia 0.
			CHECK(ogs::employment::published_ilo_rate(
				city.pop.unemployed, city.pop.labor_force, item.informality,
				true) == Approx(item.target).epsilon(1e-9));
			// OFF mantem a formula R5d (u_formal x (1 - informal)).
			CHECK(ogs::employment::published_ilo_rate(
				city.pop.unemployed, city.pop.labor_force, item.informality,
				false) == Approx(item.target * (1.0 - item.informality))
				.epsilon(1e-9));
		}
	}
}

// C2 (ESCALA §15.4): a friccao por nacao e' derivada do alvo. Com o desenho
// C1-A (metrica ILO sem o fator 1-inf) o equilibrio formal do pendulo
// `sep/(match+sep)` e' s* = u_alvo e a metrica publicada (= s*) reproduz o
// alvo. Alvo no teto satura em 0,999 sem match negativo/divisao por zero.
TEST_CASE("ESCALA C2: friccao por nacao reproduz o alvo no equilibrio") {
	const double targets[] = {0.0481, 0.075, 0.104, 0.187};
	for (const double target : targets) {
		const double separation = ogs::employment::kSeparationRateMonth;
		const double s_star = ogs::employment::c2_equilibrium_formal(target);
		REQUIRE(s_star > 0.0);
		REQUIRE(s_star < 1.0);
		const double match = ogs::employment::c2_match_rate_month(
			s_star, separation);
		REQUIRE(match > 0.0);
		REQUIRE(match <= 1.0);
		const double equilibrium = ogs::employment::equilibrium_formal_rate(
			match, separation);
		CHECK(equilibrium == Approx(s_star).epsilon(1e-12));
		// C1-A: a metrica publicada e' a propria taxa formal (sem desconto);
		// o equilibrio reproduz o alvo.
		CHECK(equilibrium == Approx(target).epsilon(1e-9));
	}
	// Alvo no teto (>= 0,999) satura, match no piso, sem NaN.
	const double saturated = ogs::employment::c2_equilibrium_formal(1.2);
	CHECK(saturated == Approx(ogs::employment::kC2EquilibriumCap));
	const double floor_match = ogs::employment::c2_match_rate_month(
		saturated, ogs::employment::kSeparationRateMonth);
	CHECK(floor_match > 0.0);
	CHECK(floor_match <= 1.0);
}

// C2-b (ESCALA §15.4): o FIO do laboratorio, nao so' as funcoes puras. O
// `labor.cpp` deriva a friccao do alvo da nacao (`c2_match_rate_month`) quando
// `day0_realistic` esta' ON e nao ha override explicito; nacao sem alvo fica no
// match global legado. O override explicito de `people.*_rate_month` vence a
// derivacao; com a flag OFF o alvo por nacao nao entra (match global de hoje).
//
// A sonda mede o pool DEPOIS de dois `labor_day`: o primeiro semeia as celulas
// (o passo de matching nao roda) e o segundo aplica as taxas. Entre os dois,
// 20% do emprego da celula e' liberado para que exista desemprego concorrendo a
// vaga; com vaga/caixa fartos a contratacao e' `match_day x desempregados`.
struct LaborProbeOutcome {
	double employed = 0.0;
	double unemployed = 0.0;
};

LaborProbeOutcome run_c2_labor_probe(bool day0_realistic, bool rates_valid,
		bool has_target, double target, double match_month) {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	prime_persistent_employment(world);
	world.core.set_day0_realistic(day0_realistic);
	world.core.seed_day0_realistic();
	if (has_target) {
		world.ws.unemployment_rates["AAA"] = target;
	} else {
		world.ws.unemployment_rates.erase("AAA");
	}
	if (rates_valid) {
		// Override explicito do laboratorio (mesma regra do loader).
		world.ws.people_rework.employment_rates_valid = true;
		world.ws.people_rework.match_rate_month = match_month;
		world.ws.people_rework.separation_rate_month =
			ogs::employment::kSeparationRateMonth;
	}
	// Caixa e vaga de servico fartos: o matching aplica a taxa cheia ao pool.
	for (ogs::City& city : world.ws.cities) {
		city.service_jobs = 400.0;
		city.service_cash = ogs::port_to_money(1.0e6);
	}
	// Dia 1: semeia as celulas persistentes com o E0/estoque.
	world.ws.day += 1;
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	// Abre desemprego para o passo seguinte: 20% do emprego da celula.
	for (ogs::City& city : world.ws.cities) {
		for (ogs::CohortCell& cell : city.pop.cohorts) {
			cell.employed *= 0.8;
		}
	}
	// Dia 2: o unico passo que aplica `rates.match_day`.
	world.ws.day += 1;
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	LaborProbeOutcome out;
	for (const ogs::City& city : world.ws.cities) {
		out.employed += city.pop.employed;
		out.unemployed += city.pop.unemployed;
	}
	return out;
}

TEST_CASE("ESCALA C2: labor_day usa a friccao por nacao e o override vence") {
	constexpr double kTarget = 0.10;
	const double separation = ogs::employment::kSeparationRateMonth;
	const double expected_match = ogs::employment::c2_match_rate_month(
		kTarget, separation);
	// C1-A: s* = u_alvo; match = sep x (1 - s*) / s* = 0,18.
	CHECK(expected_match == Approx(0.18).epsilon(1e-12));

	const LaborProbeOutcome c2 = run_c2_labor_probe(
		true, false, true, kTarget, 0.0);
	const LaborProbeOutcome explicit_derived = run_c2_labor_probe(
		true, true, true, kTarget, expected_match);
	const LaborProbeOutcome explicit_legacy = run_c2_labor_probe(
		true, true, true, kTarget, ogs::employment::kMatchRateMonth);
	const LaborProbeOutcome fallback = run_c2_labor_probe(
		true, false, false, kTarget, 0.0);

	// O match que a cidade usa e' o C2 da nacao: explicitar o mesmo valor
	// produz o MESMO dia (nenhuma outra friccao no caminho).
	CHECK(c2.employed == Approx(explicit_derived.employed).epsilon(1e-12));
	CHECK(c2.unemployed
		== Approx(explicit_derived.unemployed).epsilon(1e-12));
	// O override explicito (0,75 legado) VENCE os 0,18 do C2: mais
	// contratacoes no dia, menos desemprego no fim.
	CHECK(explicit_legacy.unemployed < c2.unemployed - 1e-6);
	CHECK(explicit_legacy.employed > c2.employed + 1e-6);
	// Nacao sem alvo: fallback global legado (0,75 / 0,02).
	CHECK(fallback.employed
		== Approx(explicit_legacy.employed).epsilon(1e-12));
	CHECK(fallback.unemployed
		== Approx(explicit_legacy.unemployed).epsilon(1e-12));

	// Flag OFF: o alvo por nacao nao e' lido; o match global legado fica
	// inalterado (com e sem alvo no mapa, mesmo dia).
	const LaborProbeOutcome off_target = run_c2_labor_probe(
		false, false, true, 0.40, 0.0);
	const LaborProbeOutcome off_no_target = run_c2_labor_probe(
		false, false, false, 0.0, 0.0);
	const LaborProbeOutcome off_legacy = run_c2_labor_probe(
		false, true, true, 0.40, ogs::employment::kMatchRateMonth);
	const LaborProbeOutcome off_zero = run_c2_labor_probe(
		false, true, true, 0.40, 0.0);
	CHECK(off_target.employed
		== Approx(off_no_target.employed).epsilon(1e-12));
	CHECK(off_target.unemployed
		== Approx(off_no_target.unemployed).epsilon(1e-12));
	CHECK(off_target.employed
		== Approx(off_legacy.employed).epsilon(1e-12));
	CHECK(off_target.unemployed
		== Approx(off_legacy.unemployed).epsilon(1e-12));
	// Contraprova: a sonda realmente sente o match (match 0 nao contrata).
	CHECK(off_legacy.employed > off_zero.employed + 1e-6);
}

// C3 corrigido (ESCALA §15.6-A): `service_demand_ema` e `service_v_posted`
// nascem do FLUXO de vagas novas do primeiro tick (`E0 x separacao_dia`), nao
// do estoque de servico semeado. O fluxo e' a reposicao natural do E0
// (servico + industria + agricultura), a mesma taxa que decai o legado; a EMA
// e' o fluxo convertido para unidades (`/ jobs_per_unit`). Semear o estoque
// inteiro fazia `service_jobs - posted` clampar em 0 e zerava a folha.
TEST_CASE("ESCALA 15.6-A C3: V_posted do seed e' fluxo de vagas, nao estoque") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	world.ws.services_demand = true;
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	const double separation_day = ogs::employment::kSeparationRateMonth
		/ ogs::employment::kDaysPerMonth;
	for (const ogs::City& city : world.ws.cities) {
		if (!city.day0_seeded) {
			continue;
		}
		const double e0 = city.day0_service_jobs_ilo
			+ city.day0_industry_jobs_ilo + city.day0_agri_jobs_ilo;
		const double expected_flow = e0 * separation_day;
		double ema_jobs = 0.0;
		double posted = 0.0;
		for (int sector = 0; sector < ogs::kMaxServiceSectors; ++sector) {
			const std::size_t index = static_cast<std::size_t>(sector);
			if (index < world.ws.service_sectors.size()) {
				ema_jobs += std::max(0.0, city.service_demand_ema[sector])
					* std::max(0.0,
						world.ws.service_sectors[index].jobs_per_unit);
			}
			posted += std::max(0.0, city.service_v_posted[sector]);
		}
		CHECK(expected_flow > 0.0);
		CHECK(ema_jobs == Approx(expected_flow).epsilon(1e-9));
		CHECK(posted == Approx(expected_flow).epsilon(1e-9));
		// C-SEED (ESCALA §15.7.4): o seed entrega o PISO do contrato de
		// FLUXO — v0 = sigma_dia x (1 - s*) x L0 — e nao um pedaco do
		// estoque. No dia 0 o fluxo e' exatamente o piso: nada `constrained`
		// e o u* implicito e' o proprio alvo.
		const double target = 0.10;
		const double floor_flow = separation_day * (1.0 - target)
			* city.pop.labor_force;
		CHECK(expected_flow == Approx(floor_flow).epsilon(1e-9));
		CHECK(city.service_flow_floor == Approx(floor_flow).epsilon(1e-9));
		CHECK_FALSE(city.service_flow_constrained);
		CHECK(city.service_flow_u_implicit == Approx(target).epsilon(1e-9));
		CHECK(city.service_jobs_posted == Approx(expected_flow).epsilon(1e-9));
		CHECK(city.service_demand_day == world.ws.day);
	}
}

// ESCALA §15.7.4/§15.7.6 — C-MATCH-TIME: o ponto fixo do contrato de fluxo.
// Com {sep, match_n, v0} do seed e `hires = min(match_day x U, v)` (via a
// vaga em estoque-equivalente `v / match_day`), `u` converge para o alvo
// tanto na alta informalidade (SDN-like) quanto no HIC. Abaixo de v0 o alvo
// implicito e' `1 - v/(sep_dia x L)` — a declaracao `constrained`.
namespace {

double flow_fixed_point(double target, double initial_u, double flow_scale,
		int days) {
	constexpr double kLaborForce = 3000.0;
	double matrix[ogs::kIncomeStrata][ogs::kEducationLevels] = {};
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		matrix[stratum][0] = 1.0;
	}
	double participation[ogs::kEducationLevels] = {};
	participation[0] = 1.0;
	double target_force[ogs::kEducationLevels] = {kLaborForce, 0.0, 0.0};
	double legacy[ogs::kEducationLevels] = {
		kLaborForce * (1.0 - initial_u), 0.0, 0.0};
	std::vector<ogs::CohortCell> cells(ogs::kCohortCells);
	for (ogs::CohortCell& cell : cells) {
		cell.people = 100.0;  // 40 celulas x 100 > 3000 (teto nao morde)
		cell.female = 50.0;
	}
	ogs::employment::StepResult state = ogs::employment::seed(
		cells, matrix, participation, target_force, legacy);
	const double separation_month = ogs::employment::kSeparationRateMonth;
	const double equilibrium = ogs::employment::c2_equilibrium_formal(target);
	const ogs::employment::Rates rates = ogs::employment::rates_from_month(
		ogs::employment::c2_match_rate_month(equilibrium, separation_month),
		separation_month);
	const double v0 = ogs::employment::flow_floor(equilibrium,
		rates.separation_day, kLaborForce);
	const double flow = std::max(0.0, flow_scale) * v0;
	for (int day = 0; day < days; ++day) {
		double vacancy[ogs::kEducationLevels] = {};
		vacancy[0] = state.employed_by_level[0]
			+ ogs::employment::flow_vacancy_equivalent(flow,
				rates.match_day);
		double pending[ogs::kEducationLevels] = {};
		state = ogs::employment::step(cells, matrix, participation,
			target_force, vacancy, rates, pending, /*flow=*/true);
	}
	return state.labor_force > ogs::employment::kEmploymentEps
		? state.unemployed / state.labor_force : 0.0;
}

}  // namespace

TEST_CASE("ESCALA 15.7 C-MATCH-TIME: fluxo converge para u_alvo (SDN-like e HIC)") {
	// u_alvo medidos: SDN 7,53% (informalidade 0,81) e USA 4,28% (HIC).
	const double targets[] = {0.0753, 0.0428};
	for (const double target : targets) {
		// Os dois lados do ponto fixo: partindo acima e abaixo do alvo.
		const double from_high = flow_fixed_point(target, 0.30, 1.0, 30000);
		const double from_low = flow_fixed_point(target, 0.01, 1.0, 30000);
		CHECK(std::fabs(from_high - target) < 1e-5);
		CHECK(std::fabs(from_low - target) < 1e-5);
	}
	// Abaixo do piso (v = 0,5 v0) o alvo implicito e' 1 - v/(sep_dia L),
	// multiplicando (1 - s*) por 0,5; acima do piso o fluxo nao morde.
	const double target = 0.0753;
	const double separation_day = ogs::employment::kSeparationRateMonth
		/ ogs::employment::kDaysPerMonth;
	const double labor_force = 3000.0;
	const double equilibrium = ogs::employment::c2_equilibrium_formal(target);
	const double v0 = ogs::employment::flow_floor(equilibrium, separation_day,
		labor_force);
	const double half = flow_fixed_point(target, 0.10, 0.5, 30000);
	CHECK(std::fabs(half - ogs::employment::flow_equilibrium(0.5 * v0,
		separation_day, labor_force)) < 1e-5);
	CHECK(half > target + 0.01);
	// C-MATCH-TIME na algebra: estoque-equivalente e fluxo sao a mesma conta.
	for (const double flow : {0.0, 0.5, 1.0, 2.0, 10.0}) {
		const double v = flow * v0;
		const double match_day = 0.01;
		const double candidates = 100.0;
		CHECK(match_day * std::min(candidates,
			ogs::employment::flow_vacancy_equivalent(v, match_day))
			== Approx(std::min(match_day * candidates, v)).epsilon(1e-12));
	}
}

// ESCALA §15.7.4 (QA de 06/12, §22/§27): a vaga ABERTA do slot e' um recurso
// do DIA, nao por escolaridade. Duas escolaridades sem vaga propria (2 e 1)
// disputam o mesmo slot 0 com fluxo `v`; com a vaga em fluxo-equivalente a
// contratacao total fica limitada a `v`. Com o decremento por `hired`
// (= match_dia x take) o slot reabria e as duas escolaridades somavam ~2v.
// E' o teste de 2 escolaridades pedido pelo QA.
TEST_CASE("ESCALA 15.7 vaga aberta nao serve 2 escolaridades no mesmo dia") {
	constexpr double kLaborForcePair = 2000.0;  // 2 niveis x 1000 cada
	constexpr double kFlowPerDay = 30.0;         // fluxo do unico slot aberto
	double matrix[ogs::kIncomeStrata][ogs::kEducationLevels] = {};
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		matrix[stratum][1] = 0.5;
		matrix[stratum][2] = 0.5;
	}
	double participation[ogs::kEducationLevels] = {0.0, 1.0, 1.0};
	double target_force[ogs::kEducationLevels] = {
		0.0, kLaborForcePair / 2.0, kLaborForcePair / 2.0};
	double legacy[ogs::kEducationLevels] = {};
	std::vector<ogs::CohortCell> cells(ogs::kCohortCells);
	for (ogs::CohortCell& cell : cells) {
		cell.people = 100.0;
		cell.female = 50.0;
	}
	const ogs::employment::StepResult seeded = ogs::employment::seed(
		cells, matrix, participation, target_force, legacy);
	REQUIRE(seeded.labor_force == Approx(kLaborForcePair).epsilon(1e-9));
	const ogs::employment::Rates rates = ogs::employment::rates_from_month(
		1.0, ogs::employment::kSeparationRateMonth);  // match_dia = 1/30
	double vacancy[ogs::kEducationLevels] = {};
	// So' o slot 0 tem vaga, e ela chega em FLUXO-equivalente (pessoas).
	vacancy[0] = ogs::employment::flow_vacancy_equivalent(
		kFlowPerDay, rates.match_day);
	double pending[ogs::kEducationLevels] = {};
	const ogs::employment::StepResult step = ogs::employment::step(
		cells, matrix, participation, target_force, vacancy, rates, pending,
		/*vacancy_in_flow_equivalent=*/true);
	// A vaga e' um fluxo: a contratacao total nao passa de `v`. Com o bug
	// (decremento por `hired`) as duas escolaridades reusavam o mesmo slot e
	// o total passava de ~2v.
	CHECK(step.hires <= kFlowPerDay + 1e-9);
	CHECK(step.hires == Approx(kFlowPerDay).epsilon(1e-12));
}


// C4 (ESCALA §15.4): as 9 nacoes `no_data` entram no dado por PROXY declarado
// (mediana do grupo/global renormalizada), com `proxy=true`; o loader aceita a
// linha como valida e publica a contagem em `proxy_flag`. As 170 observadas
// NAO levam a flag — inclusive as 14 que ja' vinham de `group_median` sem
// serem `no_data` (status "proxy", flag falsa). O doctest le o JSON REAL e
// aplica a MESMA regra de aceitacao do loader (share em 1 +- 1e-4); depois
// prova que o seed consome a linha proxy como VALIDA (DMA semeia o share de
// servico do proxy, nunca kServiceShare=0,30).
TEST_CASE("ESCALA C4: 9 no_data entram por proxy e o seed as consome") {
	ogs::save::Value root;
	std::string error;
	REQUIRE(ogs::save::parse_json_file(std::string(OPENGS_REPO_DIR)
		+ "/data/definitions/economy/sector_employment_2026.json",
		root, error));
	const ogs::save::Value empty;
	const ogs::save::Value& nations = root.get("nations", empty);
	REQUIRE(nations.get_type() == ogs::save::Value::DICTIONARY);
	std::map<std::string, ogs::WorldState::SectorEmployment2026> parsed;
	for (const auto& [tag, entry] : nations.entries()) {
		if (entry.get_type() != ogs::save::Value::DICTIONARY) {
			continue;
		}
		ogs::WorldState::SectorEmployment2026 row;
		row.agriculture = double(entry.get("agri",
			ogs::save::Value(-1.0)));
		row.industry = double(entry.get("industry",
			ogs::save::Value(-1.0)));
		row.services = double(entry.get("services",
			ogs::save::Value(-1.0)));
		row.share_of_total = double(entry.get("share_of_total",
			ogs::save::Value(-1.0)));
		row.status = std::string(entry.get("status",
			ogs::save::Value("")));
		row.proxy = bool(entry.get("proxy", ogs::save::Value(false)));
		// Regra de aceitacao do loader (definitions_loader.cpp: termos
		// nao-negativos e soma em 1 +- 1e-4; a linha proxy tambem passa).
		const double sum = row.agriculture + row.industry + row.services;
		if (!std::isfinite(sum) || row.agriculture < 0.0
				|| row.industry < 0.0 || row.services < 0.0
				|| std::fabs(sum - 1.0) > 1e-4) {
			continue;
		}
		row.valid = true;
		parsed[tag] = row;
	}
	// 179 linhas aceitas (170 observadas + 9 proxy): nenhuma cai no
	// `continue`, inclusive as 9 no_data.
	CHECK(parsed.size() == 179);
	int proxy_flag = 0;
	int status_proxy = 0;
	std::set<std::string> flagged;
	for (const auto& [tag, row] : parsed) {
		CHECK(row.valid);
		CHECK(std::fabs(row.agriculture + row.industry + row.services - 1.0)
			<= 1e-4);
		if (row.status == "proxy") {
			++status_proxy;
		}
		if (row.proxy) {
			++proxy_flag;
			flagged.insert(tag);
		}
	}
	// `status_proxy` (23) NAO e' a flag: 14 linhas sao mediana de grupo com
	// dado; so' as 9 `no_data` recebem proxy=true.
	CHECK(status_proxy == 23);
	CHECK(proxy_flag == 9);
	const std::set<std::string> no_data = {
		"CAF", "DMA", "ERI", "KNA", "LBY", "PRK", "SAH", "TKM", "XKX"};
	CHECK(flagged == no_data);
	CHECK(static_cast<int>(parsed.size()) - proxy_flag == 170);
	for (const auto& [tag, row] : parsed) {
		if (no_data.count(tag) == 0) {
			CHECK_FALSE(row.proxy);
		}
	}
	// Shares dos 9 fecham em 1 no aperto (foram renormalizados).
	for (const std::string& tag : no_data) {
		const auto found = parsed.find(tag);
		REQUIRE(found != parsed.end());
		const double sum = found->second.agriculture
			+ found->second.industry + found->second.services;
		CHECK(std::fabs(sum - 1.0) <= 1e-6);
	}

	// O seed consome a linha proxy como VALIDADE (o loader a aceita): a cidade
	// DMA semeia o share de servico do proxy, com o alvo C1 do dia 0.
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	world.ws.sector_employment_2026 = parsed;
	world.ws.sector_employment_2026_loaded = true;
	world.ws.informal_rates["DMA"] = 0.20;
	world.ws.service_consumption_shares["DMA"] = 0.60;
	world.ws.unemployment_rates["DMA"] = 0.10;
	world.ws.service_wage_seed["DMA"] = 0.20;
	for (ogs::City& city : world.ws.cities) {
		city.nation = "DMA";
	}
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	const double services_share = parsed.at("DMA").services;
	for (const ogs::City& city : world.ws.cities) {
		REQUIRE(city.day0_seeded);
		// Plano C1: employed = L x (1 - u_alvo); servico = plano x share.
		const double expected_jobs = city.pop.labor_force * (1.0 - 0.10)
			* services_share;
		CHECK(city.service_jobs == Approx(expected_jobs).epsilon(1e-9));
		CHECK(city.service_jobs_formal + city.service_jobs_informal
			== Approx(city.service_jobs));
	}
}

// Sustentacao leva A (ESCALA §14.6 C-EMP-SEED): o E0 semeado e' o ESTOQUE de
// emprego que o tick le. O primeiro `labor_day` do mundo com `day0_realistic`
// NAO pode re-semear as celulas a partir das vagas de servico: industria e
// agricultura ILO do dia 0 nao tem vaga modelada e virariam desemprego em um
// tick. O teste liga o mercado persistente, sintetiza as celulas e prova que
// o dia 1 conserva o E0 (a semeadura do dia nao aplica separacao).
TEST_CASE("ESCALA sust C-EMP-SEED: dia 1 preserva o E0 do seed") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	prime_persistent_employment(world);
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	double e0 = 0.0;
	double service_jobs = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		e0 += city.pop.employed;
		service_jobs += city.service_jobs;
	}
	REQUIRE(e0 > 0.0);
	// O E0 do desenho inclui industria+agricultura: e' MAIOR que o estoque de
	// servico. Sem o fix, o primeiro dia perderia essa diferenca.
	REQUIRE(e0 > service_jobs);
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	double e1 = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		e1 += city.pop.employed;
	}
	CHECK(e1 == Approx(e0).epsilon(1e-9));
}

// Sustentacao leva A (ESCALA §14.6 C-WAGE-SEED): o `w_s` do seed E' o
// `pop.wage_by_level` que a folha le. A folha por posto do dia 1 tem de ser
// `w_s` (uma fonte so') e o fechamento do dia nao pode reancorar direto na
// TFP (salto), porque a ancora ja' vem marcada.
TEST_CASE("ESCALA sust C-WAGE-SEED: folha do dia 1 = P e sem salto") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	prime_persistent_employment(world);
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	for (const ogs::City& city : world.ws.cities) {
		CHECK(city.pop.wage_anchored);
		// Sigma(mix x salario) == w_s: a folha por posto paga o w_s do seed.
		CHECK(service_payroll_per_job(city) == Approx(0.20).epsilon(1e-12));
	}
	// Caixa folgado: a folha do dia 1 e' a CONTRATADA (sem C1), para medir o P.
	for (ogs::City& city : world.ws.cities) {
		city.service_cash = ogs::port_to_money(1.0e6);
	}
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	for (const ogs::City& city : world.ws.cities) {
		const double power = std::clamp(city.power_service_factor, 0.0, 1.0);
		const double expected = city.service_jobs * power * 0.20;
		CHECK(city.service_wage_bill == Approx(expected).epsilon(1e-9));
	}
}

// ESCALA §15.6-A (fix do C3): no tick ON o estoque PAGO de servico e'
// formal + informal + legado. O pool informal do seed e' emprego own-account
// (caso NGA-like: informalidade alta) e tem de entrar em `service_jobs` e na
// folha (`service_payroll_full`); antes do fix o credito
// `service_jobs - posted` clampava em 0 e a folha informal sumia.
TEST_CASE("ESCALA 15.6-A: folha ON paga informal e legado") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	// NGA-like: informalidade alta — 85% do servico e' own-account.
	world.ws.informal_rates["AAA"] = 0.85;
	prime_persistent_employment(world);
	world.ws.services_demand = true;
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);
	double stock = 0.0;
	double informal = 0.0;
	double formal = 0.0;
	for (ogs::City& city : world.ws.cities) {
		REQUIRE(city.day0_seeded);
		// Um legado residual declarado: o fix soma informal E legado.
		city.service_jobs_legacy = 0.10 * city.service_jobs_informal;
		// Caixa folgado: o caso mede a BASE da folha, nao a liquidez.
		city.service_cash = ogs::port_to_money(1.0e6);
		stock += city.service_jobs;
		informal += city.service_jobs_informal;
		formal += city.service_jobs_formal;
	}
	REQUIRE(informal > 0.0);
	REQUIRE(formal > 0.0);
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	double full_bill = 0.0;
	double wage_income = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		// O total do tick inclui formal + informal + legado.
		CHECK(city.service_jobs == Approx(city.service_jobs_formal
			+ city.service_jobs_informal + city.service_jobs_legacy)
			.epsilon(1e-9));
		CHECK(city.service_jobs > city.service_jobs_formal);
		const double power = std::clamp(city.power_service_factor, 0.0, 1.0);
		const double per_job = service_payroll_per_job(city);
		const double expected = city.service_jobs * power * per_job;
		// A folha cheia cobre todo o estoque pago (informal + legado + formal).
		CHECK(city.service_payroll_full
			== Approx(expected).epsilon(1e-9));
		CHECK(city.service_payroll_full > city.service_jobs_formal
			* power * per_job);
		full_bill += city.service_payroll_full;
		wage_income += city.pop.wage_income;
	}
	// Nao colapsa: a folha do setor cobre o informal (e o legado) no salario
	// por posto semeado. Sem o fix, `full_service_bill` contava so' o formal.
	CHECK(full_bill > 0.9 * informal * 0.20);
	CHECK(wage_income > 0.5 * informal * 0.20);
	// Informalidade alta: o pool own-account domina o estoque semeado.
	CHECK(informal > 0.8 * stock);
}

// Sustentacao leva A (ESCALA §14.6 C-MATCH): `V_posted` e' um FLUXO de vagas
// novas, nao estoque total. O `employment::step` subtrai o emprego do estoque;
// passar so' o fluxo zerava `open_slot` e as separacoes nunca eram repostas.
// Com vaga+caixa o dia seguinte repoe a separacao; sem caixa (V_posted=0) o
// emprego apenas decai pela separacao natural.
void prime_match_world(ogs::test::PocketWorld& world, bool with_cash) {
	seed_pocket_nation(world);
	prime_persistent_employment(world);
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	// C2 (friccao por nacao) e' neutralizado: este caso mede o FLUXO
	// V_posted do C-MATCH, nao a derivacao do alvo. O override explicito de
	// `people.*_rate_month` vence a derivacao (mesma regra do loader).
	world.ws.people_rework.employment_rates_valid = true;
	world.ws.people_rework.match_rate_month = ogs::employment::kMatchRateMonth;
	world.ws.people_rework.separation_rate_month =
		ogs::employment::kSeparationRateMonth;
	// A fixture traz 2 setores; `labor_day` percorre kMaxServiceSectors.
	world.ws.service_sectors.resize(ogs::kMaxServiceSectors);
	world.ws.services_demand = true;
	for (ogs::City& city : world.ws.cities) {
		for (int sector = 0; sector < ogs::kMaxServiceSectors; ++sector) {
			// Demanda em unidades = 100 x jobs_per_unit -> V_ema ~ 200.
			city.service_markets[sector].demand = 100.0;
		}
		city.service_cash = ogs::port_to_money(with_cash ? 1.0e6 : 0.0);
		// C3 marcaria a cidade no seed; aqui a demanda do teste manda.
		city.service_demand_day = -1;
	}
	world.core.seed_services_demand();
}

TEST_CASE("ESCALA sust C-MATCH: separacoes repostas com vaga e caixa") {
	REQUIRE(ogs::kMaxServiceSectors >= 3);
	const double sep = ogs::employment::kSeparationRateMonth
		/ ogs::employment::kDaysPerMonth;
	{
		ogs::test::PocketWorld world;
		prime_match_world(world, true);
		REQUIRE(world.ws.day0_seeded);
		double e1 = 0.0;
		for (ogs::City& city : world.ws.cities) {
			world.core.labor_day(city);
			e1 += city.pop.employed;
		}
		REQUIRE(e1 > 0.0);
		world.ws.day = 1;
		double e2 = 0.0;
		for (ogs::City& city : world.ws.cities) {
			world.core.labor_day(city);
			e2 += city.pop.employed;
		}
		// A separacao natural foi reposta: o emprego NAO cai a taxa de
		// separacao (o defeito antigo zerava `open_slot`).
		CHECK(e2 > e1 * (1.0 - sep) + 1e-9);
	}
	{
		ogs::test::PocketWorld world;
		prime_match_world(world, false);
		REQUIRE(world.ws.day0_seeded);
		double e1 = 0.0;
		for (ogs::City& city : world.ws.cities) {
			world.core.labor_day(city);
			e1 += city.pop.employed;
		}
		REQUIRE(e1 > 0.0);
		world.ws.day = 1;
		double e2 = 0.0;
		for (ogs::City& city : world.ws.cities) {
			world.core.labor_day(city);
			e2 += city.pop.employed;
		}
		// Sem caixa nao ha vaga postada: so' a separacao natural.
		CHECK(e2 <= e1);
		CHECK(e2 == Approx(e1 * (1.0 - sep)).epsilon(1e-6));
	}
}

TEST_CASE("ESCALA day0: nacao sem dado e' no_data visivel") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	world.ws.sector_employment_2026.clear();
	world.ws.sector_employment_2026_loaded = false;
	const double jobs = world.ws.cities[0].service_jobs;
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	CHECK_FALSE(world.ws.day0_seeded);
	CHECK(world.ws.day0_config_note.find("no_data") != std::string::npos);
	// Nunca cai no kServiceShare=0,30: o emprego de hoje fica intacto.
	CHECK(world.ws.cities[0].service_jobs == Approx(jobs));
}

// ESCALA §18.4 (C-MATCH-FLOOR-RATE): o chamador do piso por TAXA. O `labor_day`
// publicava v0 = sep x E0 (nivel do seed); com L crescendo o piso ficava para
// tras e o `constrained`/u* comparavam contra o estoque do dia 0. Agora
// `flow_floor(s*, sep, pop.labor_force)` acompanha a forca do dia: o piso
// cresce proporcional a L e, com a postagem no piso, u* continua em s*.
TEST_CASE("ESCALA 18.4 C-MATCH-FLOOR-RATE: piso do dia acompanha L_t") {
	ogs::test::PocketWorld world;
	seed_pocket_nation(world);
	// `labor_day` percorre kMaxServiceSectors: o fixture cresce para a mesma
	// dimensao (mesma preparacao de test_service_formal_aggregate.cpp).
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	world.ws.services_loaded = true;
	for (int sector = 0; sector < ogs::kMaxServiceSectors; ++sector) {
		ogs::ServiceSector& definition = world.ws.service_sectors[
			static_cast<std::size_t>(sector)];
		definition.id = "s" + std::to_string(sector);
		definition.name_pt = definition.id;
		definition.name_en = definition.id;
		definition.name_es = definition.id;
		definition.price = 1.0;
		definition.jobs_per_unit = 2.0;
		definition.capital_per_unit = 1.0;
		definition.min_capacity = 5.0;
		for (int level = 0; level < ogs::kMaxNeedsLevels; ++level) {
			definition.pop_share[level] = 1.0;
		}
	}
	prime_persistent_employment(world);
	world.ws.services_demand = true;
	world.core.set_day0_realistic(true);
	world.core.seed_day0_realistic();
	REQUIRE(world.ws.day0_seeded);

	const double target = 0.10;
	const double separation_day = ogs::employment::kSeparationRateMonth
		/ ogs::employment::kDaysPerMonth;
	const double growth = 1.10;  // L_t = 1,10 x L0 (parametro do teste)
	world.ws.day = 1;
	for (ogs::City& city : world.ws.cities) {
		REQUIRE(city.day0_seeded);
		// Caixa folgado: a vaga postada e' a EMA, nao o cap de liquidez.
		city.service_cash = ogs::port_to_money(1.0e6);
		// Sem fluxo de escola: a forca cresce EXATAMENTE pela escala das
		// celulas (o premio 1,15 abriria `studying` e tiraria gente da forca).
		city.pop.wage_by_level[1] = city.pop.wage_by_level[0];
		city.pop.wage_by_level[2] = city.pop.wage_by_level[0];
	}
	// Dia 1: semeia o emprego persistente das celulas (o piso ainda e' o do
	// seed, calculado com a forca de ANTES de zerar `studying`). O segundo
	// `labor_day` com L0 constante publica o piso por TAXA na forca do dia.
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	for (ogs::City& city : world.ws.cities) {
		world.core.labor_day(city);
	}
	for (ogs::City& city : world.ws.cities) {
		const double labor0 = city.pop.labor_force;
		REQUIRE(labor0 > 0.0);
		const double floor0 = city.service_flow_floor;
		// No dia 1 o piso por taxa reproduz o nivel do seed: sep x E0.
		CHECK(floor0 == Approx(separation_day * (1.0 - target) * labor0)
			.epsilon(1e-9));
		// Cresce L (educacao e celulas na MESMA proporcao).
		city.pop.population *= growth;
		for (int level = 0; level < ogs::kEducationLevels; ++level) {
			city.pop.education[level] *= growth;
		}
		for (ogs::CohortCell& cell : city.pop.cohorts) {
			cell.people *= growth;
			cell.female *= growth;
		}
		const double expected_labor = labor0 * growth;
		const double expected_floor = separation_day * (1.0 - target)
			* expected_labor;
		// Posta exatamente o piso por TAXA: cada setor entrega
		// `piso / (kMaxServiceSectors x jobs_per_unit)`.
		const double ema = expected_floor
			/ (double(ogs::kMaxServiceSectors) * 2.0);
		for (int sector = 0; sector < ogs::kMaxServiceSectors; ++sector) {
			city.service_demand_ema[sector] = ema;
		}
		world.core.labor_day(city);
		CHECK(city.pop.labor_force == Approx(expected_labor).epsilon(1e-9));
		CHECK(city.service_flow_floor == Approx(expected_floor).epsilon(1e-9));
		CHECK(city.service_flow_floor / floor0 == Approx(growth)
			.epsilon(1e-9));
		CHECK(city.service_jobs_posted == Approx(expected_floor)
			.epsilon(1e-9));
		CHECK_FALSE(city.service_flow_constrained);
		// u* implicito NAO deriva: continua o alvo.
		CHECK(city.service_flow_u_implicit == Approx(target).epsilon(1e-9));
	}
}
