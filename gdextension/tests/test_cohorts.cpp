// R5a - coortes 8x5 com split de genero (save v46).
//
// Casos:
//   1) semeadura das celulas a partir da estrutura de OITO faixas: massa
//      exata (Sigma people == population), faixas do dado e split feminino;
//   2) semeadura a partir das margens legadas (migracao v45 -> v46):
//      cada faixa antiga preservada e a soma dos quintis == population;
//   3) flag OFF nao aloca nada (nem no save);
//   4) round-trip v46 bit-exato (save -> load -> save);
//   5) v45 -> v46: o save antigo ganha celulas derivadas das chaves gravadas,
//      edu_years = -1 (no_data) e EMAs = 0, sem inventar nada;
//   6) layout invalido e' erro de load (cohorts_load_errors), nunca
//      interpretacao parcial das celulas corrompidas.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/cohorts.h"
#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_day.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace {

// Estrutura de teste DECLARADA (nao e' dado de jogo): oito faixas somando 1 e
// shares femininos dentro de cada faixa. O fixture do mundo de bolso nao tem
// demografia nacional; o teste monta a definicao para exercitar as contas.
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

void enable_cohorts(ogs::WorldState& ws) {
	ws.people_rework.cohorts = true;
	ws.age_structures8["AAA"] = make_structure8();
}

// Perfil de 5 faixas a partir da populacao atual (margens "legadas"), com os
// campos derivados ja' canonicos (como no fim de um tick de verdade).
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

// Campos derivados que o load recalcula ao fim (students/dependents):
// um save "canonico" tem de fecha-los como um tick de verdade.
void canonicalize(ogs::Pop& pop) {
	pop.students = pop.children + pop.studying[0] + pop.studying[1];
	pop.dependents = std::max(0.0, pop.population - pop.labor_force);
}

double relative_error(double measured, double expected) {
	const double scale = std::max(1.0, std::fabs(expected));
	return std::fabs(measured - expected) / scale;
}

// Primeira linha diferente de dois dumps (mensagem curta; o dump inteiro e'
// enorme e nao ajuda no log do runner).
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

} // namespace

TEST_CASE("R5a: semeadura pela estrutura de 8 faixas tem massa e faixas exatas") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities[0];
	prepare_legacy_demography(city, world.core);
	enable_cohorts(world.ws);
	world.core.seed_cohorts_from_legacy(city);

	REQUIRE(city.pop.cohorts_ready);
	REQUIRE(city.pop.cohorts.size()
		== static_cast<std::size_t>(ogs::kCohortCells));
	const double total = ogs::cohorts::people_total(city.pop.cohorts);
	CHECK(relative_error(total, city.pop.population) <= 1e-12);
	// Sigma das celulas == Sigma das faixas antigas (a migracao preserva cada
	// faixa de origem, projeto P4).
	for (int old = 0; old < ogs::kAgeBands; ++old) {
		double halves = 0.0;
		for (int band = 0; band < ogs::kCohortBands; ++band) {
			if (ogs::kCohortOldBand[band] == old) {
				halves += ogs::cohorts::band_total(city.pop.cohorts, band);
			}
		}
		CHECK(relative_error(halves, city.pop.age_band[old]) <= 1e-12);
	}
	// Split feminino: mulheres/pessoas eh a razao do dado, faixa a faixa.
	const ogs::AgeStructure8 structure = make_structure8();
	double women = 0.0;
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		const double people = ogs::cohorts::band_total(city.pop.cohorts, band);
		const double female = ogs::cohorts::band_female(city.pop.cohorts, band);
		CHECK(relative_error(female, people * structure.female_share[band])
			<= 1e-12);
		women += female;
	}
	CHECK(relative_error(ogs::cohorts::female_total(city.pop.cohorts), women)
		<= 1e-12);
	// A poupanca da celula eh a projecao da poupanca do quintil.
	double strata_savings = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		strata_savings += ogs::port_to_double(city.pop.stratum_savings[s]);
	}
	CHECK(relative_error(ogs::cohorts::savings_total(city.pop.cohorts),
		strata_savings) <= 1e-12);
	// Nenhuma celula negativa.
	for (const ogs::CohortCell& cell : city.pop.cohorts) {
		CHECK(cell.people >= 0.0);
		CHECK(cell.female >= 0.0);
		CHECK(cell.female <= cell.people + 1e-9);
	}
}

TEST_CASE("R5a: semeadura direta do dado (sem margens legadas) fecha a populacao") {
	ogs::test::PocketWorld world;
	enable_cohorts(world.ws);
	ogs::City& city = world.ws.cities[0];
	city.pop.demography_ready = true;
	city.pop.cohorts.clear();
	city.pop.cohorts_ready = false;
	world.core.seed_cohorts(city);

	REQUIRE(city.pop.cohorts_ready);
	const ogs::AgeStructure8 structure = make_structure8();
	const double population = city.pop.population;
	CHECK(relative_error(ogs::cohorts::people_total(city.pop.cohorts),
		population) <= 1e-12);
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		CHECK(relative_error(ogs::cohorts::band_total(city.pop.cohorts, band),
			population * structure.band[band]) <= 1e-9);
	}
}

TEST_CASE("R5a: flag OFF nao aloca celulas nem grava a chave no save") {
	ogs::test::PocketWorld world;
	REQUIRE_FALSE(world.ws.people_rework.cohorts);
	for (const ogs::City& city : world.ws.cities) {
		CHECK(city.pop.cohorts.empty());
		CHECK_FALSE(city.pop.cohorts_ready);
		CHECK(city.region.cohorts.empty());
		CHECK_FALSE(city.region.cohorts_ready);
	}
	const ogs::save::Value saved = ogs::save::to_value(world.ws, world.core);
	for (int index = 0; index < saved["cities"].size(); ++index) {
		CHECK_FALSE(saved["cities"][index]["pop"].has("cohorts"));
	}
}

TEST_CASE("R5a: round-trip v46 preserva as 40 celulas bit a bit") {
	ogs::test::PocketWorld source;
	prepare_legacy_demography(source.ws.cities[0], source.core);
	enable_cohorts(source.ws);
	source.core.seed_cohorts_from_legacy(source.ws.cities[0]);
	source.core.apply_demography(source.ws.cities[0]);
	canonicalize(source.ws.cities[0].pop);
	REQUIRE(source.ws.cities[0].pop.cohorts_ready);
	// Valores nao triviais nos campos que o R5a ainda nao move (o save carrega
	// os nove campos; o proximo tick eh quem os recalcula).
	ogs::CohortCell& cell = source.ws.cities[0].pop.cohorts[3 * 5 + 2];
	cell.employed = 1234.5;
	cell.unemployed = 67.5;
	cell.edu_years = 7.25f;
	cell.hires_ema = 1.5f;
	cell.layoffs_ema = 0.75f;
	cell.u_rate_ema = 0.125f;

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	const std::string before = ogs::save::dump_json(saved);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved["cities"][0]["pop"].has("cohorts"));

	ogs::test::PocketWorld target;
	enable_cohorts(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.cohorts_load_errors == 0);
	REQUIRE(target.ws.cities[0].pop.cohorts_ready);
	CHECK(target.ws.cities[0].pop.cohorts.size()
		== static_cast<std::size_t>(ogs::kCohortCells));
	const ogs::CohortCell& loaded = target.ws.cities[0].pop.cohorts[3 * 5 + 2];
	CHECK(loaded.employed == doctest::Approx(1234.5));
	CHECK(loaded.unemployed == doctest::Approx(67.5));
	CHECK(loaded.edu_years == doctest::Approx(7.25f));
	CHECK(loaded.hires_ema == doctest::Approx(1.5f));
	CHECK(loaded.layoffs_ema == doctest::Approx(0.75f));
	CHECK(loaded.u_rate_ema == doctest::Approx(0.125f));
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	const std::string after_json = ogs::save::dump_json(after);
	CHECK_MESSAGE(after_json == before, first_difference(before, after_json));
}

TEST_CASE("R5a: load preserva as faixas exatas e o tick seguinte e' identico") {
	// O bug do round-trip: a mobilidade de estrato chama `sync_people`, que
	// redesenha as celulas dentro de cada faixa; a soma por faixa pode ficar
	// 1 ulp atras do `age_band` da memoria. Gravar a PROJECAO das celulas e
	// restaura-la no load fazia o proximo tick divergir do caminho direto
	// (`children`, `students` e `life_expectancy`).
	ogs::test::PocketWorld source;
	prepare_legacy_demography(source.ws.cities[0], source.core);
	enable_cohorts(source.ws);
	source.core.seed_cohorts_from_legacy(source.ws.cities[0]);
	source.core.apply_demography(source.ws.cities[0]);
	canonicalize(source.ws.cities[0].pop);
	REQUIRE(source.ws.cities[0].pop.cohorts_ready);

	// Faixa 0 um ulp acima da projecao das celulas (o estado que a mobilidade
	// deixa na memoria), com os derivados recalculados a partir dela — e' o que
	// um tick de verdade teria no dia do save.
	ogs::Pop& memory = source.ws.cities[0].pop;
	const double nudged = std::nextafter(memory.age_band[0],
		memory.age_band[0] + 1.0);
	REQUIRE(nudged != memory.age_band[0]);
	memory.age_band[0] = nudged;
	source.core.apply_demography(source.ws.cities[0], false);
	canonicalize(memory);
	CHECK(memory.children == memory.age_band[0]);

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);

	ogs::test::PocketWorld target;
	enable_cohorts(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.cohorts_load_errors == 0);
	REQUIRE(target.ws.cities[0].pop.cohorts_ready);
	// O load devolve o valor da memoria, nao a projecao das celulas.
	CHECK(target.ws.cities[0].pop.age_band[0] == nudged);
	CHECK(target.ws.cities[0].pop.children == memory.children);
	CHECK(target.ws.cities[0].pop.health_need_factor
		== memory.health_need_factor);
	CHECK(target.ws.cities[0].pop.education_need_factor
		== memory.education_need_factor);

	// Trajetoria: um tick nos dois lados tem de fechar no mesmo documento.
	ogs::tick_day(source.ws, source.core);
	ogs::tick_day(target.ws, target.core);
	const std::string after_source = ogs::save::dump_json(
		ogs::save::to_value(source.ws, source.core));
	const std::string after_target = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK_MESSAGE(after_source == after_target,
		first_difference(after_source, after_target));
}

TEST_CASE("R5a: v45 -> v46 deriva as celulas das margens gravadas") {
	ogs::test::PocketWorld source;
	prepare_legacy_demography(source.ws.cities[0], source.core);
	const double population = source.ws.cities[0].pop.population;
	const double saved_bands[ogs::kAgeBands] = {
		source.ws.cities[0].pop.age_band[0],
		source.ws.cities[0].pop.age_band[1],
		source.ws.cities[0].pop.age_band[2],
		source.ws.cities[0].pop.age_band[3],
		source.ws.cities[0].pop.age_band[4]};
	ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE_FALSE(saved["cities"][0]["pop"].has("cohorts"));
	saved["version"] = 45;

	ogs::test::PocketWorld target;
	enable_cohorts(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.cohorts_load_errors == 0);
	REQUIRE(target.ws.cities[0].pop.cohorts_ready);
	// Populacao e cada faixa antiga preservadas (nada inventado para tras).
	CHECK(relative_error(target.ws.cities[0].pop.population, population)
		<= 1e-12);
	for (int old = 0; old < ogs::kAgeBands; ++old) {
		double halves = 0.0;
		for (int band = 0; band < ogs::kCohortBands; ++band) {
			if (ogs::kCohortOldBand[band] == old) {
				halves += ogs::cohorts::band_total(
					target.ws.cities[0].pop.cohorts, band);
			}
		}
		CHECK(relative_error(halves, saved_bands[old]) <= 1e-12);
	}
	// Sentinela e EMAs: -1 e 0, nada inventado.
	for (const ogs::CohortCell& cell : target.ws.cities[0].pop.cohorts) {
		CHECK(cell.edu_years == doctest::Approx(-1.0f));
		CHECK(cell.hires_ema == doctest::Approx(0.0f));
		CHECK(cell.layoffs_ema == doctest::Approx(0.0f));
		CHECK(cell.u_rate_ema == doctest::Approx(0.0f));
		CHECK(cell.employed == doctest::Approx(0.0));
	}
	// O save seguinte ja eh v46 e carrega o bloco.
	const ogs::save::Value after =
		ogs::save::to_value(target.ws, target.core);
	CHECK(int(after["version"]) == ogs::kSaveVersion);
	CHECK(after["cities"][0]["pop"].has("cohorts"));
}

TEST_CASE("R5a: layout invalido eh erro de load, sem leitura parcial") {
	ogs::test::PocketWorld source;
	prepare_legacy_demography(source.ws.cities[0], source.core);
	enable_cohorts(source.ws);
	source.core.seed_cohorts_from_legacy(source.ws.cities[0]);
	source.core.apply_demography(source.ws.cities[0]);
	REQUIRE(source.ws.cities[0].pop.cohorts_ready);
	ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	// Corrompe o layout (fields != 9) e um valor (nao pode ser lido).
	saved["cities"][0]["pop"]["cohorts"]["fields"] = 8;
	saved["cities"][0]["pop"]["cohorts"]["cells"][0] = 1e9;
	const double population = source.ws.cities[0].pop.population;

	ogs::test::PocketWorld target;
	enable_cohorts(target.ws);
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.cohorts_load_errors >= 1);
	// O bloco corrompido nunca eh interpretado: as celulas sao derivadas das
	// MARGENS GRAVADAS (age_band x stratum_people), como na migracao v45->v46,
	// e a massa fecha na populacao gravada. O valor 1e9 nao aparece.
	REQUIRE(target.ws.cities[0].pop.cohorts_ready);
	CHECK(relative_error(ogs::cohorts::people_total(
		target.ws.cities[0].pop.cohorts), population) <= 1e-12);
	for (int old = 0; old < ogs::kAgeBands; ++old) {
		double halves = 0.0;
		for (int band = 0; band < ogs::kCohortBands; ++band) {
			if (ogs::kCohortOldBand[band] == old) {
				halves += ogs::cohorts::band_total(
					target.ws.cities[0].pop.cohorts, band);
			}
		}
		CHECK(relative_error(halves,
			source.ws.cities[0].pop.age_band[old]) <= 1e-12);
	}
}

TEST_CASE("R5d: sem coortes no save, load com emprego NAO semeia (marcador)") {
	// O bug do round-trip do emprego: uma cidade pode estar sem celulas no dia
	// do save (a semeadura e' mensal, por cadencia A6). O load semeava as
	// celulas e o motor de emprego (`cohorts_ready`) passava a rodar so' no
	// braco split. O bloco `employment` grava a prontidao e o load devolve o
	// estado da MEMORIA, sem reprojetar faixas nem trocar escalares.
	ogs::test::PocketWorld source;
	ogs::City& city = source.ws.cities[0];
	prepare_legacy_demography(city, source.core);
	enable_cohorts(source.ws);
	source.ws.people_rework.employment = true;
	REQUIRE_FALSE(city.pop.cohorts_ready);
	canonicalize(city.pop);
	const double age_before = city.pop.age_band[2];
	const double working_before = city.pop.working_age;
	const double population_before = city.pop.population;
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	const ogs::save::Value& saved_pop = saved["cities"][0]["pop"];
	REQUIRE(saved_pop.has("employment"));
	CHECK_FALSE(bool(saved_pop["employment"]["cohorts_ready"]));

	ogs::test::PocketWorld target;
	enable_cohorts(target.ws);
	target.ws.people_rework.employment = true;
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.cohorts_load_errors == 0);
	CHECK_FALSE(target.ws.cities[0].pop.cohorts_ready);
	CHECK(target.ws.cities[0].pop.cohorts.empty());
	// Faixas e escalares GRAVADOS (nada reprojetado).
	CHECK(target.ws.cities[0].pop.age_band[2] == age_before);
	CHECK(target.ws.cities[0].pop.working_age == working_before);
	CHECK(target.ws.cities[0].pop.population == population_before);
}
