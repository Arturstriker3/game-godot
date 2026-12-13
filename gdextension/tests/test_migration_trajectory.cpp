// R5f - migracao por trajetoria de urbanizacao (D2/§2.6).
//
// Casos:
//   1) interpolacao da serie: DeltaWUP(2026) = 0 e o passo mensal e' 1/12 do
//      anual (sem teleporte);
//   2) teto `kMigrationMonthlyMax` mordendo no fluxo campo->cidade;
//   3) fluxo REVERSO quando a trajetoria declina, com o mesmo teto;
//   4) no_data: nacao sem D2 fica fora da ancora e nao movimenta nada;
//   5) conservacao de massa exata por nacao em ambos os sentidos;
//   6) save/load: bloco aditivo `migration_trajectory` com marcador de
//      prontidao; OFF nao ganha a chave.
//
// O fixture e' o mundo de bolso; os numeros de populacao/fluxo sao montados
// aqui SO' para exercitar as contas (nao sao dado de jogo).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_day.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>

using doctest::Approx;

namespace {

constexpr double kEps = 1e-9;

ogs::AgeStructure8 make_structure8() {
	ogs::AgeStructure8 structure;
	const double bands[8] = {0.20, 0.15, 0.13, 0.12,
		0.11, 0.09, 0.07, 0.13};
	const double female[8] = {0.49, 0.50, 0.505, 0.51,
		0.515, 0.52, 0.54, 0.60};
	for (int band = 0; band < 8; ++band) {
		structure.band[band] = bands[band];
		structure.female_share[band] = female[band];
	}
	structure.births_per_1000 = 0.0;
	structure.deaths_per_1000 = 0.0;
	structure.valid = true;
	return structure;
}

// Serie sintetica: delta(y) = anual * (y - 2026), saturando o nivel em [0,1].
ogs::UrbanTrajectory make_trajectory(double annual_delta) {
	ogs::UrbanTrajectory trajectory;
	trajectory.base_year = 2026;
	trajectory.last_year = 2050;
	trajectory.valid = true;
	for (int year = 0; year <= 24; ++year) {
		trajectory.delta[year] = annual_delta * double(year);
		trajectory.share[year] = std::clamp(
			0.5 + annual_delta * double(year), 0.0, 1.0);
	}
	return trajectory;
}

void seed_pool_values(ogs::Pop& pop, double people) {
	const double shares[ogs::kAgeBands] = {0.30, 0.18, 0.28, 0.16, 0.08};
	pop.population = people;
	pop.demography_ready = true;
	pop.strata_ready = true;
	pop.labor_force = people * 0.60;
	pop.employed = people * 0.55;
	pop.unemployed = people * 0.05;
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		pop.age_band[band] = people * shares[band];
	}
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		pop.stratum_people[stratum] = people / double(ogs::kIncomeStrata);
		pop.stratum_savings[stratum] = ogs::port_to_money(0.0);
	}
	pop.savings = ogs::port_to_money(0.0);
	pop.wage_income = 0.0;
}

void seed_region_values(ogs::Region& region, double people) {
	const double shares[ogs::kAgeBands] = {0.30, 0.18, 0.28, 0.16, 0.08};
	region.ready = true;
	region.demography_ready = true;
	region.strata_ready = true;
	region.region_pop = people;
	region.ring_population = 0.0;
	region.income = 0.0;
	region.cash = ogs::port_to_money(0.0);
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		region.age_band[band] = people * shares[band];
	}
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		region.stratum_people[stratum] =
			people / double(ogs::kIncomeStrata);
		region.stratum_savings[stratum] = ogs::port_to_money(0.0);
	}
}

// Monta os dois pools (urbano/interior) de uma cidade e as coortes 8x5.
void prepare_city(ogs::test::PocketWorld& world, ogs::City& city,
		double urban, double rural) {
	seed_pool_values(city.pop, urban);
	seed_region_values(city.region, rural);
	world.core.seed_cohorts_from_legacy(city);
	world.core.seed_region_cohorts_from_legacy(city);
	world.core.apply_demography(city);
	world.core.apply_region_demography(city);
	world.core.reconcile_city_population(city);
}

void prepare_world(ogs::test::PocketWorld& world, double urban,
		double rural) {
	world.ws.day = 30;
	world.ws.cadence.monthly_period = 30;
	world.ws.people_rework.migration = true;
	world.ws.people_rework.cohorts = true;
	world.ws.age_structures8["AAA"] = make_structure8();
	world.ws.housing.resize(world.ws.cities.size());
	for (ogs::CityHousing& house : world.ws.housing) {
		house.vacancy[0] = 1.0e6;
		house.households = 1.0e6;
		house.pop_anchor = 1.0e6;
	}
	for (ogs::City& city : world.ws.cities) {
		prepare_city(world, city, urban, rural);
	}
}

double nation_mass(const ogs::WorldState& ws) {
	double total = 0.0;
	for (const ogs::City& city : ws.cities) {
		total += std::max(0.0, city.pop.population);
		total += std::max(0.0, city.region.region_pop);
	}
	return total;
}

} // namespace

TEST_CASE("R5f: DeltaWUP(2026)=0 e o passo mensal e' 1/12 do anual") {
	ogs::UrbanTrajectory trajectory = make_trajectory(0.12);
	CHECK(trajectory.delta_at(0.0) == Approx(0.0));
	CHECK(trajectory.delta_at(1.0) == Approx(0.12));
	CHECK(trajectory.delta_at(1.0 / 12.0) == Approx(0.01));
	const double step = trajectory.delta_at(2.0 / 12.0)
		- trajectory.delta_at(1.0 / 12.0);
	CHECK(step == Approx(0.01));
	// Depois do ultimo ano a serie satura (nunca extrapola).
	CHECK(trajectory.delta_at(100.0) == Approx(0.12 * 24.0));
}

TEST_CASE("R5f: teto aplicado no fluxo campo->cidade") {
	ogs::test::PocketWorld world;
	prepare_world(world, 10000.0, 100000.0);
	world.ws.urban_trajectories["AAA"] = make_trajectory(0.10);
	const double rural_stock = 2.0 * 100000.0;
	const double before = nation_mass(world.ws);

	world.core.phase_migration();

	const double cap = ogs::kMigrationMonthlyMax * rural_stock;
	CHECK(world.ws.migration_anchor_day == 30);
	REQUIRE(world.ws.migration_anchor_u0.count("AAA") == 1);
	CHECK(world.ws.migration_anchor_u0["AAA"] == Approx(20000.0 / 220000.0));
	CHECK(world.ws.migration_capped_months == 1);
	CHECK(world.ws.migration_flow_last > 0.0);
	CHECK(world.ws.migration_flow_last <= cap + 1e-6);
	CHECK(world.ws.migration_flow_last == Approx(cap));
	const auto diag = world.ws.migration_diag.find("AAA");
	REQUIRE(diag != world.ws.migration_diag.end());
	CHECK(diag->second.has_data);
	CHECK(diag->second.capped);
	CHECK(diag->second.capped_months == 1);
	// Conservacao de massa exata por nacao (migracao nao cria nem destroi).
	CHECK(std::fabs(nation_mass(world.ws) - before)
		<= 1e-9 * std::max(1.0, before));
}

TEST_CASE("R5f: trajetoria negativa gera fluxo reverso com o mesmo teto") {
	ogs::test::PocketWorld world;
	prepare_world(world, 100000.0, 1000.0);
	world.ws.urban_trajectories["AAA"] = make_trajectory(-0.20);
	const double urban_stock = 2.0 * 100000.0;
	const double before = nation_mass(world.ws);

	world.core.phase_migration();

	const double cap = ogs::kMigrationMonthlyMax * urban_stock;
	CHECK(world.ws.migration_flow_last < 0.0);
	CHECK(-world.ws.migration_flow_last <= cap + 1e-6);
	CHECK(-world.ws.migration_flow_last == Approx(cap));
	CHECK(world.ws.migration_capped_months == 1);
	CHECK(std::fabs(nation_mass(world.ws) - before)
		<= 1e-9 * std::max(1.0, before));
	// O urbano perdeu e o interior ganhou; nenhum pool ficou negativo.
	for (const ogs::City& city : world.ws.cities) {
		CHECK(city.pop.population >= 0.0);
		CHECK(city.region.region_pop >= 0.0);
	}
}

TEST_CASE("R5f: nacao sem D2 fica em no_data e nao ancora") {
	ogs::test::PocketWorld world;
	prepare_world(world, 10000.0, 100000.0);
	const double before = nation_mass(world.ws);

	world.core.phase_migration_trajectory();

	CHECK(world.ws.urban_trajectories.empty());
	CHECK(world.ws.migration_anchor_u0.empty());
	CHECK(world.ws.migration_anchor_day == -1);
	CHECK(world.ws.migration_flow_last == Approx(0.0));
	CHECK(world.ws.migration_capped_months == 0);
	const auto diag = world.ws.migration_diag.find("AAA");
	REQUIRE(diag != world.ws.migration_diag.end());
	CHECK_FALSE(diag->second.has_data);
	CHECK(diag->second.flow == Approx(0.0));
	CHECK(nation_mass(world.ws) == Approx(before));
}

TEST_CASE("R5f: save so' grava o bloco aditivo com a flag e o load o restaura") {
	ogs::test::PocketWorld source;
	source.ws.people_rework.migration = true;
	source.ws.migration_anchor_day = 1;
	source.ws.migration_anchor_base_year = 2026;
	source.ws.migration_anchor_u0["AAA"] = 0.25;
	source.ws.migration_capped_months = 2;
	source.ws.migration_capped_nation["AAA"] = 2;
	source.ws.migration_flow_last = -123.5;
	source.ws.migration_flow_last_day = 30;
	const ogs::save::Value saved = ogs::save::to_value(
		source.ws, source.core);

	ogs::test::PocketWorld target;
	target.ws.people_rework.migration = true;
	ogs::save::from_value(target.ws, target.core, saved);

	CHECK(target.ws.migration_anchor_day == 1);
	CHECK(target.ws.migration_anchor_base_year == 2026);
	REQUIRE(target.ws.migration_anchor_u0.count("AAA") == 1);
	CHECK(target.ws.migration_anchor_u0["AAA"] == Approx(0.25));
	CHECK(target.ws.migration_capped_months == 2);
	CHECK(target.ws.migration_capped_nation["AAA"] == 2);
	CHECK(target.ws.migration_flow_last == Approx(-123.5));
	CHECK(target.ws.migration_flow_last_day == 30);
	CHECK(target.ws.migration_load_errors == 0);
	CHECK(ogs::save::dump_json(saved)
		== ogs::save::dump_json(ogs::save::to_value(
			target.ws, target.core)));
}

TEST_CASE("R5f: OFF nao grava a chave migration_trajectory") {
	ogs::test::PocketWorld source;
	source.ws.migration_anchor_day = 1;
	source.ws.migration_anchor_u0["AAA"] = 0.25;
	const std::string dump = ogs::save::dump_json(
		ogs::save::to_value(source.ws, source.core));
	CHECK(dump.find("migration_trajectory") == std::string::npos);
}

TEST_CASE("15.6-A(f): load restaura `children` exato e o tick seguinte fecha") {
	// A migracao diaria move `age_band[0]` sem re-derivar `children` (so' o
	// mes demografico o faz). O save gravava `students` (derivado do children
	// STALE), mas nao o `children`; o load o refazia do band ja' migrado e o
	// `students` do dia seguinte divergia no RT. Com a migracao ON o valor
	// exato viaja no bloco `labor`.
	ogs::test::PocketWorld source;
	source.ws.people_rework.migration = true;
	ogs::City& city = source.ws.cities[0];
	ogs::Pop& memory = city.pop;
	memory.demography_ready = true;
	const double shares[5] = {0.30, 0.18, 0.28, 0.16, 0.08};
	const double population = std::max(0.0, memory.population);
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		memory.age_band[band] = population * shares[band];
	}
	source.core.apply_demography(city);
	memory.studying[0] = 1200.0;
	memory.studying[1] = 800.0;
	// Fluxo de migracao: a faixa cai, o escalar `children` fica atras.
	memory.age_band[0] -= 3.0;
	memory.students = memory.children + memory.studying[0]
		+ memory.studying[1];
	memory.dependents = std::max(0.0,
		memory.population - memory.labor_force);
	const double stale_children = memory.children;
	const double stale_students = memory.students;
	REQUIRE(stale_children != memory.age_band[0]);

	const ogs::save::Value saved = ogs::save::to_value(
		source.ws, source.core);

	ogs::test::PocketWorld target;
	target.ws.people_rework.migration = true;
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.cities[0].pop.children == stale_children);
	CHECK(target.ws.cities[0].pop.students == stale_students);

	ogs::tick_day(source.ws, source.core);
	ogs::tick_day(target.ws, target.core);
	// O proximo `labor_day` recomputa `students` do `children`: a memoria tem
	// de ser a mesma dos dois lados (o fixture de bolso diverge em
	// `foreign_cash` por falta de definicao, fora deste bloco).
	CHECK(source.ws.cities[0].pop.children
		== target.ws.cities[0].pop.children);
	CHECK(source.ws.cities[0].pop.students
		== target.ws.cities[0].pop.students);
}
