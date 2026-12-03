// R5e - escolaridade real (Barro-Lee 2010, D1) e progressao por coorte.
//
// Casos:
//   1) bandas de `education[3]`: <8 / 8-12 (inclusive) / >12 e sentinela -1;
//   2) semente por faixa: a media de anos reproduz o alvo na precisao do
//      float (64 B, P2) e a soma de `education[3]` e' a idade ativa;
//   3) nacão sem D1 = no_data honesto: edu_years = -1, source "no_data",
//      perfil parametrico legado preservado (sem fallback mudo);
//   4) progressao: so' as celulas do nivel de origem ganham anos, monotona,
//      e a media envelhece com a coorte (sem teleporte de adulto);
//   5) round-trip bit-exato do save com o bloco aditivo `education`;
//   6) OFF (flag de educacao desligada) nao grava o bloco e mantem edu_years
//      em -1, como o save anterior ao R5e.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/cohorts.h"
#include "sim/education.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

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
	structure.births_per_1000 = 30.0;
	structure.deaths_per_1000 = 8.0;
	structure.valid = true;
	return structure;
}

// Alvos DECLARADOS do teste (nao sao dado de jogo): uma nacao ficticia com
// escolaridade crescendo nas faixas jovens. O arquivo real e' coberto pelos
// testes GDScript de bind/round-trip.
ogs::EducationAttainment make_attainment() {
	ogs::EducationAttainment data;
	const double years[8] = {0.0, 8.4, 9.6, 8.7, 6.6, 5.6, 4.1, 4.0};
	for (int band = 0; band < 8; ++band) {
		data.years[band] = years[band];
	}
	data.year = 2010;
	data.valid = true;
	return data;
}

void enable_education(ogs::WorldState& ws, bool with_data) {
	ws.people_rework.cohorts = true;
	ws.people_rework.education = true;
	ws.people_rework.education_seed = "barro_lee";
	ws.age_structures8["AAA"] = make_structure8();
	if (with_data) {
		ws.education_attainments["AAA"] = make_attainment();
	}
}

void prepare_legacy_demography(ogs::City& city, ogs::SimCore& core) {
	ogs::Pop& pop = city.pop;
	const double shares[5] = {0.30, 0.18, 0.28, 0.16, 0.08};
	const double population = std::max(0.0, pop.population);
	pop.demography_ready = true;
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		pop.age_band[band] = population * shares[band];
	}
	core.apply_demography(city);
}

void seed_all(ogs::test::PocketWorld& world) {
	for (ogs::City& city : world.ws.cities) {
		prepare_legacy_demography(city, world.core);
		world.core.seed_cohorts_from_legacy(city);
	}
}

double relative_error(double measured, double expected) {
	return std::fabs(measured - expected)
		/ std::max(1.0, std::fabs(expected));
}

double levels_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		total += pop.education[level];
	}
	return total;
}

std::vector<ogs::CohortCell> make_cells(double people) {
	std::vector<ogs::CohortCell> cells(ogs::kCohortCells);
	for (ogs::CohortCell& cell : cells) {
		cell.people = people;
		cell.female = people * 0.5;
	}
	return cells;
}

} // namespace

TEST_CASE("R5e: bandas de education[3] sao <8, 8-12 inclusive e >12") {
	CHECK(ogs::education::level_for_years(-1.0) == -1);
	CHECK(ogs::education::level_for_years(0.0) == 0);
	CHECK(ogs::education::level_for_years(7.999) == 0);
	CHECK(ogs::education::level_for_years(8.0) == 1);
	CHECK(ogs::education::level_for_years(12.0) == 1);
	CHECK(ogs::education::level_for_years(12.001) == 2);
}

TEST_CASE("R5e: semente por faixa reproduz o alvo e education soma a idade ativa") {
	ogs::test::PocketWorld world;
	enable_education(world.ws, true);
	seed_all(world);
	for (ogs::City& city : world.ws.cities) {
		REQUIRE(city.pop.cohorts_ready);
		REQUIRE(city.pop.education_seeded);
		CHECK(city.pop.education_source == "barro_lee");
		const ogs::EducationAttainment& data =
			world.ws.education_attainments["AAA"];
		for (int band = 0; band < ogs::kCohortBands; ++band) {
			const double mean = ogs::education::band_mean_years(
				city.pop.cohorts, band);
			// `edu_years` e' float (64 B): a reproducao fica na precisao do
			// float, nao em 1e-9. O alvo e' exato no double de entrada.
			CHECK(relative_error(mean, data.years[band]) <= 1e-5);
		}
		const double working = city.pop.age_band[1] + city.pop.age_band[2]
			+ city.pop.age_band[3];
		CHECK(relative_error(levels_total(city.pop), working) <= 1e-9);
		double matrix_total = 0.0;
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			double row = 0.0;
			for (int level = 0; level < ogs::kEducationLevels; ++level) {
				row += city.pop.stratum_education_mix[s][level];
			}
			CHECK(std::fabs(row - 1.0) <= 1e-9);
			matrix_total += row;
		}
		CHECK(std::fabs(matrix_total - double(ogs::kIncomeStrata)) <= 1e-9);
	}
}

TEST_CASE("R5e: nacao sem D1 e' no_data honesto e mantem o perfil legado") {
	ogs::test::PocketWorld world;
	enable_education(world.ws, false);
	// Perfil parametrico DECLARADO do teste (o fixture nao chama
	// apply_labor_profile): o no_data tem de deixa-lo intacto.
	for (ogs::City& city : world.ws.cities) {
		const double working = city.pop.population * 0.62;
		city.pop.education[0] = working * 0.55;
		city.pop.education[1] = working * 0.35;
		city.pop.education[2] = working * 0.10;
	}
	seed_all(world);
	for (ogs::City& city : world.ws.cities) {
		REQUIRE(city.pop.cohorts_ready);
		REQUIRE(city.pop.education_seeded);
		CHECK(city.pop.education_source == "no_data");
		for (const ogs::CohortCell& cell : city.pop.cohorts) {
			CHECK(cell.edu_years < 0.0f);
		}
		// Nada foi inventado: o perfil parametrico continua intacto e
		// nenhuma celula virou "0 ano" por engano.
		const double working = city.pop.population * 0.62;
		CHECK(relative_error(levels_total(city.pop), working) <= 1e-9);
	}
}

TEST_CASE("R5e: progressao soma anos so' na coorte de origem e e' monotona") {
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	for (ogs::CohortCell& cell : cells) {
		cell.edu_years = 4.0f;
	}
	// Uma celula do nivel 1 (8-12) para conferir que ela NAO se move.
	cells[static_cast<std::size_t>(ogs::cohorts::index(2, 0))]
		.edu_years = 9.0f;
	const std::size_t target = static_cast<std::size_t>(
		ogs::cohorts::index(3, 2));
	cells[target].edu_years = 6.0f;
	const double added = ogs::education::add_completed_years(
		cells, 0, 100.0, 3.0);
	CHECK(added > 0.0);
	CHECK(cells[target].edu_years > 6.0f);
	CHECK(cells[static_cast<std::size_t>(ogs::cohorts::index(2, 0))]
		.edu_years == 9.0f);
	for (const ogs::CohortCell& cell : cells) {
		CHECK(cell.people == doctest::Approx(100.0));
		CHECK(cell.edu_years >= 0.0f);
	}
	// Media que envelhece: faixa 1 com 5 anos, faixa 2 com 9; 10 pessoas
	// chegam da faixa 1. A nova media da faixa 2 fica entre 5 e 9.
	std::vector<ogs::CohortCell> aged = make_cells(100.0);
	for (ogs::CohortCell& cell : aged) {
		cell.edu_years = 5.0f;
	}
	for (int s = 0; s < ogs::kCohortStrata; ++s) {
		aged[static_cast<std::size_t>(ogs::cohorts::index(1, s))]
			.edu_years = 5.0f;
		aged[static_cast<std::size_t>(ogs::cohorts::index(2, s))]
			.edu_years = 9.0f;
	}
	double deaths[ogs::kCohortBands] = {};
	double aging[ogs::kCohortBands - 1] = {};
	aging[1] = 10.0; // faixa 1 -> faixa 2
	double years[ogs::kCohortBands] = {};
	ogs::education::age_band_years(aged, deaths, aging, years);
	CHECK(years[2] > 5.0);
	CHECK(years[2] < 9.0);
	CHECK(years[0] == doctest::Approx(0.0));
}

TEST_CASE("R5e: round-trip do save preserva o bloco education e os anos") {
	ogs::test::PocketWorld source;
	enable_education(source.ws, true);
	seed_all(source);
	const ogs::save::Value saved = ogs::save::to_value(
		source.ws, source.core);
	const std::string before = ogs::save::dump_json(saved);

	ogs::test::PocketWorld target;
	enable_education(target.ws, true);
	ogs::save::from_value(target.ws, target.core, saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK_MESSAGE(after == before, "round-trip do save divergiu");
	for (ogs::City& city : target.ws.cities) {
		CHECK(city.pop.education_seeded);
		CHECK(city.pop.education_source == "barro_lee");
		for (const ogs::CohortCell& cell : city.pop.cohorts) {
			CHECK(cell.edu_years >= 0.0f);
		}
	}
}

TEST_CASE("R5e: OFF nao grava o bloco education e mantem edu_years em -1") {
	ogs::test::PocketWorld world;
	world.ws.people_rework.cohorts = true;
	world.ws.people_rework.education = false;
	world.ws.age_structures8["AAA"] = make_structure8();
	world.ws.education_attainments["AAA"] = make_attainment();
	seed_all(world);
	const ogs::save::Value saved = ogs::save::to_value(
		world.ws, world.core);
	const ogs::save::Value& cities = saved["cities"];
	REQUIRE(cities.get_type() == ogs::save::Value::ARRAY);
	for (int index = 0; index < cities.size(); ++index) {
		const ogs::save::Value& city = cities[index];
		const ogs::save::Value& pop = city["pop"];
		REQUIRE(pop.get_type() == ogs::save::Value::DICTIONARY);
		CHECK_FALSE(pop.has("education"));
	}
	for (ogs::City& city : world.ws.cities) {
		CHECK_FALSE(city.pop.education_seeded);
		for (const ogs::CohortCell& cell : city.pop.cohorts) {
			CHECK(cell.edu_years < 0.0f);
		}
	}
}
