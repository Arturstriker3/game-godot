// R5c - demografia TFR (R5_plano.md §2.3, §4.3-D e anexo A1).
//
// Casos:
//   1) `derive_tfr_k` com o ARQUIVO REAL: para as nações amostra (e para as
//      179) o k derivado reproduz o CBR do arquivo no dia 0 (identidade por
//      construção, erro de arredondamento de double);
//   2) `births_month8`: OFF é EXATAMENTE a expressão do legado
//      (total*CBR/1000/12); ON com k válido reproduz o CBR no dia 0;
//   3) `death_split8`: a massa de cada faixa antiga é preservada na
//      duplicação (pesos iguais) e no gradiente D6;
//   4) `life_expectancy_8bands`: tábua abreviada finita e sã, e o gradiente
//      D6 muda a repartição dentro de 65+ sem mudar a massa;
//   5) guarda do e0 (fix do QA): participação 65+ abaixo do limiar declarado
//      (2,0%) ou e0 acima do teto de plausibilidade (100 anos) devolve
//      `no_data`, nunca um e0 de 100+ anos.
#include "doctest/doctest.h"
#include "nlohmann/json.hpp"
#include "pocket_world.h"

#include "sim/cohorts.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr const char* kBandKeys[8] = {
	"age_0_14", "age_15_24", "age_25_34", "age_35_44",
	"age_45_54", "age_55_64", "age_65_74", "age_75_plus"};

nlohmann::json load_repo_json(const std::string& relative) {
	std::ifstream in(std::string(OPENGS_REPO_DIR) + "/" + relative);
	REQUIRE(in.good());
	nlohmann::json value;
	in >> value;
	return value;
}

ogs::AgeStructure8 structure_from_json(const nlohmann::json& nation) {
	ogs::AgeStructure8 structure;
	for (int band = 0; band < 8; ++band) {
		structure.band[band] = nation["bands"][kBandKeys[band]]
			.get<double>();
		structure.female_share[band] = nation["female_share"][kBandKeys[band]]
			.get<double>();
	}
	structure.births_per_1000 = nation["cbr_per_1000"].get<double>();
	structure.deaths_per_1000 = nation["cdr_per_1000"].get<double>();
	structure.tfr = nation["tfr_2026"].get<double>();
	ogs::derive_tfr_k(structure);
	structure.valid = true;
	return structure;
}

double relative_error(double measured, double expected) {
	return std::fabs(measured - expected) / std::max(1.0, std::fabs(expected));
}

// Células da fixture com pessoas em todas as faixas (as mesmas margens dos
// testes do R5a), para exercitar a repartição de mortes sem dado de jogo.
void seed_cells(ogs::City& city) {
	city.pop.cohorts.assign(ogs::kCohortCells, ogs::CohortCell{});
	city.pop.cohorts_ready = true;
	const double band_people[8] = {
		3000.0, 2000.0, 1800.0, 1500.0, 1200.0, 900.0, 600.0, 400.0};
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		for (int s = 0; s < ogs::kCohortStrata; ++s) {
			ogs::CohortCell& cell = city.pop.cohorts[
				static_cast<std::size_t>(band * ogs::kCohortStrata + s)];
			cell.people = band_people[band] / ogs::kCohortStrata;
			cell.female = cell.people * 0.51;
		}
	}
	city.pop.stratum_people[0] = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_people[s] = ogs::cohorts::people_total(
			city.pop.cohorts) / ogs::kIncomeStrata;
	}
}

} // namespace

TEST_CASE("R5c: k_tfr do arquivo real reproduz o CBR no dia 0") {
	const nlohmann::json data = load_repo_json(
		"data/definitions/population/age_structure_8bands_2026.json");
	const nlohmann::json& nations = data["nations"];
	REQUIRE(nations.size() == 179);
	const char* sample[8] = {"AFG", "BRA", "IND", "JPN",
		"KOR", "NGA", "QAT", "USA"};
	double errors[179] = {};
	int count = 0;
	for (auto it = nations.begin(); it != nations.end(); ++it) {
		const ogs::AgeStructure8 structure = structure_from_json(it.value());
		CHECK(structure.k_valid);
		if (!structure.k_valid) {
			continue;
		}
		const double cbr_rate = structure.births_per_1000 / 1000.0;
		const double model_rate = structure.k_tfr * structure.tfr
			* structure.w15_49_frac;
		const double error = std::fabs(model_rate - cbr_rate)
			/ std::max(cbr_rate, 1e-12);
		errors[count++] = error;
	}
	REQUIRE(count == 179);
	std::sort(errors, errors + count);
	// Erro do dia 0: de arredondamento de double (<= 1e-12). O p95 publicado
	// no R5.md sai daqui.
	CHECK(errors[count - 1] <= 1e-12);
	CHECK(errors[static_cast<int>(0.95 * count)] <= 1e-15);
	// Amostra: cada nação fecha a identidade e o k fica na faixa do dado
	// (derivado de mulheres férteis, não da aproximação de ambos os sexos do
	// anexo A1, por isso ~2x o p50 do anexo).
	for (const char* tag : sample) {
		const ogs::AgeStructure8 structure =
			structure_from_json(nations[tag]);
		REQUIRE(structure.k_valid);
		CHECK(structure.seed_identity_error <= 1e-12);
		CHECK(structure.k_tfr > 0.0);
		CHECK(structure.k_tfr < 0.10);
		CHECK(structure.w15_49_frac > 0.0);
		CHECK(structure.w15_49_frac < 0.60);
	}
}

TEST_CASE("R5c: nascimentos OFF sao a expressao legada e ON fecha o CBR") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities[0];
	ogs::AgeStructure8 structure;
	structure.births_per_1000 = 30.0;
	structure.deaths_per_1000 = 8.0;
	structure.tfr = 3.0;
	for (int band = 0; band < 8; ++band) {
		structure.band[band] = 1.0 / 8.0;
		structure.female_share[band] = 0.50;
	}
	ogs::derive_tfr_k(structure);
	structure.valid = true;
	REQUIRE(structure.k_valid);
	// Células semeadas pela MESMA estrutura do load (é o que o poço faz no
	// dia 0): W15-49/P das células == w15_49_frac usado em k.
	world.ws.people_rework.cohorts = true;
	world.ws.age_structures8["AAA"] = structure;
	city.pop.demography_ready = true;
	world.core.seed_cohorts(city);
	REQUIRE(city.pop.cohorts_ready);
	const double total = ogs::cohorts::people_total(city.pop.cohorts);
	REQUIRE(total > 0.0);

	const double off_births = ogs::cohorts::births_month8(
		city.pop.cohorts, total, structure, false);
	CHECK(off_births == total * structure.births_per_1000 / 1000.0 / 12.0);
	const double on_births = ogs::cohorts::births_month8(
		city.pop.cohorts, total, structure, true);
	const double expected = total * structure.births_per_1000 / 1000.0 / 12.0;
	// Identidade do dia 0 (gate D): k*TFR*W15-49 == CBR*P, erro só de
	// arredondamento de double.
	CHECK(std::fabs(on_births - expected) / expected <= 1e-12);

	// k inválido (nação sem TFR) mantém o caminho CBR mesmo com a flag ON.
	ogs::AgeStructure8 no_k = structure;
	no_k.k_valid = false;
	CHECK(ogs::cohorts::births_month8(city.pop.cohorts, total, no_k, true)
		== off_births);
}

TEST_CASE("R5c: reparticao de mortes preserva a massa da faixa antiga") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities[0];
	seed_cells(city);
	const double death5[ogs::kAgeBands] = {10.0, 5.0, 8.0, 6.0, 20.0};
	double duplicated[ogs::kCohortBands];
	ogs::cohorts::death_split8(city.pop.cohorts, death5, nullptr, duplicated);
	double gradient[ogs::kCohortBands];
	const double weight8[8] = {0.84, 0.29, 0.40, 0.62,
		1.31, 2.99, 7.39, 21.44};
	ogs::cohorts::death_split8(city.pop.cohorts, death5, weight8, gradient);
	for (int old = 0; old < ogs::kAgeBands; ++old) {
		double dup_mass = 0.0;
		double grad_mass = 0.0;
		for (int b = 0; b < ogs::kCohortBands; ++b) {
			if (ogs::kCohortOldBand[b] == old) {
				dup_mass += duplicated[b];
				grad_mass += gradient[b];
			}
		}
		CHECK(relative_error(dup_mass, death5[old]) <= 1e-12);
		CHECK(relative_error(grad_mass, death5[old]) <= 1e-12);
	}
	// Dentro do par, a duplicação é proporcional às pessoas e o D6 é
	// proporcional a pessoas * índice.
	const double pop6 = ogs::cohorts::band_total(city.pop.cohorts, 6);
	const double pop7 = ogs::cohorts::band_total(city.pop.cohorts, 7);
	CHECK(relative_error(duplicated[6], death5[4] * pop6 / (pop6 + pop7))
		<= 1e-12);
	CHECK(relative_error(gradient[6], death5[4]
		* (pop6 * weight8[6]) / (pop6 * weight8[6] + pop7 * weight8[7]))
		<= 1e-12);
	// Massa total idêntica nos dois modos.
	double dup_total = 0.0;
	double grad_total = 0.0;
	for (int b = 0; b < ogs::kCohortBands; ++b) {
		dup_total += duplicated[b];
		grad_total += gradient[b];
	}
	CHECK(relative_error(dup_total, grad_total) <= 1e-12);

	const double e0_dup = ogs::cohorts::life_expectancy_8bands(
		city.pop.cohorts, true, 0.0, 8.0, nullptr);
	const double e0_grad = ogs::cohorts::life_expectancy_8bands(
		city.pop.cohorts, true, 0.0, 8.0, weight8);
	CHECK(std::isfinite(e0_dup));
	CHECK(std::isfinite(e0_grad));
	CHECK(e0_dup > 20.0);
	CHECK(e0_dup < 100.0);
	CHECK(e0_grad > 20.0);
	CHECK(e0_grad < 100.0);
}

TEST_CASE("R5c: guarda do e0 suprime coorte 65+ minuscula") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities[0];
	seed_cells(city);
	// Pool normal (65+ ~9,6%): e0 publicado, sem no_data.
	const ogs::cohorts::LifeTable8 normal = ogs::cohorts::life_table_8bands(
		city.pop.cohorts, true, 0.0, 8.0, nullptr);
	CHECK_FALSE(normal.no_data);
	CHECK(normal.e0 > 20.0);
	CHECK(normal.e0 < 100.0);
	CHECK(normal.share65 > ogs::cohorts::kE0MinShare65);

	// Pool de migrantes: 65+ ~1,0% (abaixo do limiar declarado). A tábua
	// abreviada não estima e0 aqui; devolve no_data e ZERO, nunca 100+ anos.
	std::vector<ogs::CohortCell> young(ogs::kCohortCells);
	const double band_people[8] = {
		4000.0, 2000.0, 1800.0, 1500.0, 1200.0, 900.0, 100.0, 20.0};
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		for (int s = 0; s < ogs::kCohortStrata; ++s) {
			ogs::CohortCell& cell = young[static_cast<std::size_t>(
				band * ogs::kCohortStrata + s)];
			cell.people = band_people[band] / ogs::kCohortStrata;
			cell.female = cell.people * 0.45;
		}
	}
	const double weight8[8] = {0.84, 0.29, 0.40, 0.62,
		1.31, 2.99, 7.39, 21.44};
	const ogs::cohorts::LifeTable8 guarded = ogs::cohorts::life_table_8bands(
		young, true, 0.0, 8.0, weight8);
	CHECK(guarded.no_data);
	CHECK(guarded.e0 == 0.0);
	CHECK(guarded.share65 < ogs::cohorts::kE0MinShare65);
	// O wrapper de compatibilidade devolve 0,0 no caso suprimido.
	CHECK(ogs::cohorts::life_expectancy_8bands(
		young, true, 0.0, 8.0, weight8) == 0.0);

	// Teto de plausibilidade (dia 365): a coorte 65+ JA' passou de 2,0% (ela
	// envelhece dentro do ano), mas a tabua abreviada segue explodindo em
	// estrutura de migrantes. e0 acima de 100 anos e' artefato -> no_data.
	std::vector<ogs::CohortCell> exploding(ogs::kCohortCells);
	const double exploding_bands[8] = {
		3000.0, 1800.0, 1600.0, 1400.0, 1200.0, 1000.0, 200.0, 60.0};
	for (int band = 0; band < ogs::kCohortBands; ++band) {
		for (int s = 0; s < ogs::kCohortStrata; ++s) {
			ogs::CohortCell& cell = exploding[static_cast<std::size_t>(
				band * ogs::kCohortStrata + s)];
			cell.people = exploding_bands[band]
				/ ogs::kCohortStrata;
			cell.female = cell.people * 0.45;
		}
	}
	const ogs::cohorts::LifeTable8 ceiling = ogs::cohorts::life_table_8bands(
		exploding, true, 0.0, 1.0, weight8);
	CHECK(ceiling.share65 >= ogs::cohorts::kE0MinShare65);
	CHECK(ceiling.no_data);
	CHECK(ceiling.e0 == 0.0);
}
