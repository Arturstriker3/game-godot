// R5a â€” coortes 8Ã—5 com split de gÃªnero: semeadura, projeÃ§Ãµes e fluxo mensal.
//
// Contrato (R5_plano.md Â§2.1, Â§3.1, Â§3.2):
//   * 40 cÃ©lulas por pool = 8 faixas Ã— 5 estratos; gÃªnero Ã© SPLIT na cÃ©lula.
//   * `Î£ cÃ©lulas.people == pool.population` e `Î£ cÃ©lulas.savings == pool.savings`
//     quando `cohorts_ready`.
//   * `age_band[5]` e `stratum_people[5]` sÃ£o projeÃ§Ãµes P4 das cÃ©lulas.
//   * a flag OFF nÃ£o aloca nada (`cohorts` vazio) e o mundo/save sÃ£o os de
//     antes, bit a bit.
//
// A regra DEMOGRÃFICA nÃ£o muda no R5a: nascimentos continuam CBR e mortes
// CDR/pesos legados; o que muda Ã© a ESTRUTURA que recebe o fluxo (8 faixas,
// envelhecimento 1/largura, R5-D15). TFR Ã— mulheres fÃ©rteis Ã© o R5c.

#include "sim_core.h"

#include "cohorts.h"
#include "sim_constants.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogs {

namespace {

// Corrige a soma de um vetor para `target` somando o resÃ­duo no maior slot.
void close_sum(double* values, int count, double target) {
	double total = 0.0;
	int largest = 0;
	for (int i = 0; i < count; ++i) {
		if (values[i] > values[largest]) {
			largest = i;
		}
		total += values[i];
	}
	values[largest] += target - total;
}

// Preenche as cÃ©lulas a partir das margens de faixa (8) e de estrato do pool.
// Cada faixa fecha na prÃ³pria soma (cÃ©lula mais populosa absorve o resÃ­duo) e
// o split feminino da faixa Ã© preservado.
template <typename Pool>
void fill_cells_from_bands(Pool& pool, const AgeStructure8& structure,
		const double band[kCohortBands], const double women[kCohortBands]) {
	std::vector<CohortCell>& cells = pool.cohorts;
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		cells.assign(kCohortCells, CohortCell{});
	} else {
		for (CohortCell& cell : cells) {
			cell = CohortCell{};
		}
	}
	double strata_sum = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		strata_sum += std::max(0.0, pool.stratum_people[s]);
	}
	for (int b = 0; b < kCohortBands; ++b) {
		const double target = std::max(0.0, band[b]);
		const double ratio = target > cohorts::kEps
			? std::clamp(women[b] / target, 0.0, 1.0) : 0.0;
		double assigned = 0.0;
		int largest = 0;
		double largest_value = -1.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			CohortCell& cell = cells[static_cast<std::size_t>(
				cohorts::index(b, s))];
			cell.people = strata_sum > cohorts::kEps
				? target * std::max(0.0, pool.stratum_people[s]) / strata_sum
				: target / double(kIncomeStrata);
			assigned += cell.people;
			if (cell.people > largest_value) {
				largest_value = cell.people;
				largest = s;
			}
		}
		CohortCell& top = cells[static_cast<std::size_t>(
			cohorts::index(b, largest))];
		top.people = std::max(0.0, top.people + (target - assigned));
		for (int s = 0; s < kIncomeStrata; ++s) {
			CohortCell& cell = cells[static_cast<std::size_t>(
				cohorts::index(b, s))];
			cell.female = cell.people * ratio;
		}
	}
	cohorts::sync_savings(cells, pool.stratum_savings);
	(void)structure;
}

// RazÃµes do dado de 8 faixas dentro de uma faixa antiga (5). Usada na
// migraÃ§Ã£o v45â†’v46 (o save antigo sÃ³ tem as 5 faixas).
void old_band_weights(const AgeStructure8& structure, int old_band,
		double out[kCohortBands]) {
	double total = 0.0;
	for (int b = 0; b < kCohortBands; ++b) {
		out[b] = kCohortOldBand[b] == old_band
			? std::max(0.0, structure.band[b]) : 0.0;
		total += out[b];
	}
	if (total <= cohorts::kEps) {
		int count = 0;
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] == old_band) {
				++count;
			}
		}
		for (int b = 0; b < kCohortBands; ++b) {
			out[b] = kCohortOldBand[b] == old_band
				? 1.0 / double(std::max(1, count)) : 0.0;
		}
		return;
	}
	for (int b = 0; b < kCohortBands; ++b) {
		out[b] /= total;
	}
}

template <typename Pool>
void seed_pool_from_legacy(Pool& pool, const AgeStructure8& structure,
		double population) {
	if (pool.cohorts_ready) {
		return;
	}
	if (population <= cohorts::kEps) {
		pool.cohorts.clear();
		pool.cohorts_ready = false;
		return;
	}
	double band[kCohortBands] = {};
	double women[kCohortBands] = {};
	for (int old = 0; old < kAgeBands; ++old) {
		const double people = std::max(0.0, pool.age_band[old]);
		if (people <= 0.0) {
			continue;
		}
		double weights[kCohortBands];
		old_band_weights(structure, old, weights);
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] != old) {
				continue;
			}
			band[b] = people * weights[b];
			women[b] = band[b] * std::clamp(structure.female_share[b],
				0.0, 1.0);
		}
	}
	double total = 0.0;
	for (int b = 0; b < kCohortBands; ++b) {
		total += band[b];
	}
	// A soma das faixas Ã© a populaÃ§Ã£o (resÃ­duo na maior faixa).
	close_sum(band, kCohortBands, population);
	fill_cells_from_bands(pool, structure, band, women);
	pool.cohorts_ready = true;
}

template <typename Pool>
void seed_pool_from_data(Pool& pool, const AgeStructure8& structure,
		double population) {
	if (pool.cohorts_ready) {
		return;
	}
	if (population <= cohorts::kEps) {
		pool.cohorts.clear();
		pool.cohorts_ready = false;
		return;
	}
	double band[kCohortBands] = {};
	double women[kCohortBands] = {};
	for (int b = 0; b < kCohortBands; ++b) {
		band[b] = population * std::clamp(structure.band[b], 0.0, 1.0);
	}
	close_sum(band, kCohortBands, population);
	for (int b = 0; b < kCohortBands; ++b) {
		women[b] = band[b] * std::clamp(structure.female_share[b], 0.0, 1.0);
	}
	fill_cells_from_bands(pool, structure, band, women);
	pool.cohorts_ready = true;
}

// Fluxo mensal das 8 faixas. `death_band` chega nas 5 faixas legadas (mesma
// conta de `mortality_month`); a repartiÃ§Ã£o nas metades Ã© proporcional Ã s
// pessoas de cada metade e o resÃ­duo volta para a metade maior â€” a massa de
// mortes Ã© idÃªntica Ã  do legado.
template <typename Pool>
void cohort_month(Pool& pool, const AgeStructure8& structure,
		const double death_band[kAgeBands]) {
	std::vector<CohortCell>& cells = pool.cohorts;
	if (cells.size() != static_cast<std::size_t>(kCohortCells)
			|| !pool.cohorts_ready) {
		return;
	}
	double band[kCohortBands];
	double women[kCohortBands];
	double total = 0.0;
	for (int b = 0; b < kCohortBands; ++b) {
		band[b] = std::max(0.0, cohorts::band_total(cells, b));
		women[b] = std::max(0.0, cohorts::band_female(cells, b));
		total += band[b];
	}
	if (total <= cohorts::kEps) {
		return;
	}
	const double births = total * structure.births_per_1000 / 1000.0 / 12.0;
	// Mortes nas 8 faixas (mesma massa das 5).
	double death8[kCohortBands] = {};
	for (int old = 0; old < kAgeBands; ++old) {
		double parts[kCohortBands] = {};
		double parts_total = 0.0;
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] != old) {
				continue;
			}
			parts[b] = band[b];
			parts_total += parts[b];
		}
		if (parts_total <= cohorts::kEps) {
			continue;
		}
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] != old) {
				continue;
			}
			death8[b] = std::max(0.0, death_band[old]) * parts[b] / parts_total;
		}
	}
	// Envelhecimento 1/largura (R5-D15): fraÃ§Ã£o anual / 12.
	double aging[kCohortBands - 1] = {};
	for (int b = 0; b + 1 < kCohortBands; ++b) {
		aging[b] = band[b] * kAgeAgingAnnual8[b] / 12.0;
	}
	double next[kCohortBands];
	double women_next[kCohortBands];
	next[0] = band[0] + births - death8[0] - aging[0];
	for (int b = 1; b + 1 < kCohortBands; ++b) {
		next[b] = band[b] + aging[b - 1] - death8[b] - aging[b];
	}
	next[kCohortBands - 1] = band[kCohortBands - 1] + aging[kCohortBands - 2]
		- death8[kCohortBands - 1];
	// Mulheres: o sexo acompanha o fluxo na proporÃ§Ã£o da faixa de origem; a
	// faixa 0 recebe a razÃ£o feminina do dado (sexo ao nascer nÃ£o Ã© inventado).
	const double births_female_share = std::clamp(
		structure.female_share[0], 0.0, 1.0);
	double ratio[kCohortBands] = {};
	for (int b = 0; b < kCohortBands; ++b) {
		ratio[b] = band[b] > cohorts::kEps
			? std::clamp(women[b] / band[b], 0.0, 1.0) : 0.0;
		next[b] = std::max(0.0, next[b]);
	}
	women_next[0] = std::max(0.0, women[0]
		+ births * births_female_share
		- death8[0] * ratio[0] - aging[0] * ratio[0]);
	for (int b = 1; b + 1 < kCohortBands; ++b) {
		women_next[b] = std::max(0.0, women[b]
			+ aging[b - 1] * ratio[b - 1]
			- death8[b] * ratio[b] - aging[b] * ratio[b]);
	}
	women_next[kCohortBands - 1] = std::max(0.0,
		women[kCohortBands - 1]
			+ aging[kCohortBands - 2] * ratio[kCohortBands - 2]
			- death8[kCohortBands - 1] * ratio[kCohortBands - 1]);
	for (int b = 0; b < kCohortBands; ++b) {
		women_next[b] = std::min(women_next[b], next[b]);
	}
	fill_cells_from_bands(pool, structure, next, women_next);
}

// NÃºmero de nascimentos do mÃªs: a estrutura tem as taxas do arquivo de 5
// faixas; o pool de 8 sÃ³ precisa da mesma CBR.
} // namespace

void SimCore::seed_cohorts(City& city) {
	Pop& pop = city.pop;
	if (!ws_.people_rework.cohorts || pop.cohorts_ready) {
		return;
	}
	if (!pop.demography_ready || !pop.strata_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	seed_pool_from_data(pop, found->second, std::max(0.0, pop.population));
}

void SimCore::seed_region_cohorts(City& city) {
	Region& region = city.region;
	if (!ws_.people_rework.cohorts || region.cohorts_ready) {
		return;
	}
	if (!region.ready || !region.demography_ready || !region.strata_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	seed_pool_from_data(region, found->second, std::max(0.0, region.region_pop));
}

void SimCore::seed_cohorts_from_legacy(City& city) {
	Pop& pop = city.pop;
	if (!ws_.people_rework.cohorts || pop.cohorts_ready
			|| !pop.demography_ready || !pop.strata_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	seed_pool_from_legacy(pop, found->second, std::max(0.0, pop.population));
}

void SimCore::seed_region_cohorts_from_legacy(City& city) {
	Region& region = city.region;
	if (!ws_.people_rework.cohorts || region.cohorts_ready
			|| !region.ready || !region.demography_ready
			|| !region.strata_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	seed_pool_from_legacy(region, found->second,
		std::max(0.0, region.region_pop));
}

void SimCore::sync_cohorts(Pop& pop) const {
	if (!pop.cohorts_ready
			|| pop.cohorts.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	cohorts::sync_people(pop.cohorts, pop.stratum_people);
	cohorts::sync_savings(pop.cohorts, pop.stratum_savings);
}

void SimCore::sync_region_cohorts(Region& region) const {
	if (!region.cohorts_ready
			|| region.cohorts.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	cohorts::sync_people(region.cohorts, region.stratum_people);
	cohorts::sync_savings(region.cohorts, region.stratum_savings);
}

void SimCore::apply_cohorts_month(City& city) {
	Pop& pop = city.pop;
	if (!pop.cohorts_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	double death_band[kAgeBands] = {};
	mortality_month(pop, city, death_band);
	cohort_month(pop, found->second, death_band);
	pop.population = cohorts::people_total(pop.cohorts);
}

void SimCore::apply_region_cohorts_month(City& city) {
	Region& region = city.region;
	if (!region.cohorts_ready) {
		return;
	}
	const auto found = ws_.age_structures8.find(city.nation);
	if (found == ws_.age_structures8.end() || !found->second.valid) {
		return;
	}
	double death_band[kAgeBands] = {};
	region_mortality_month(region, city, death_band);
	cohort_month(region, found->second, death_band);
	const double total = cohorts::people_total(region.cohorts);
	region.region_pop = total;
	// O interior mantÃ©m o contrato legado de quintis iguais (20% cada); as
	// cÃ©lulas sÃ£o redistribuÃ­das dentro de cada faixa preservando o total.
	for (int s = 0; s < kIncomeStrata; ++s) {
		region.stratum_people[s] = total / double(kIncomeStrata);
	}
	sync_region_cohorts(region);
	double bands[kAgeBands];
	cohorts::project_age_bands(region.cohorts, bands);
	for (int b = 0; b < kAgeBands; ++b) {
		region.age_band[b] = bands[b];
	}
}

} // namespace ogs
