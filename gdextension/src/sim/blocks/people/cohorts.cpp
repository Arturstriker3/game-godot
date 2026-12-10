// R5a — coortes 8×5 com split de gênero: semeadura, projeções e fluxo mensal.
//
// Contrato (R5_plano.md §2.1, §3.1, §3.2):
//   * 40 células por pool = 8 faixas × 5 estratos; gênero é SPLIT na célula.
//   * `Σ células.people == pool.population` e `Σ células.savings == pool.savings`
//     quando `cohorts_ready`.
//   * `age_band[5]` e `stratum_people[5]` são projeções P4 das células.
//   * a flag OFF não aloca nada (`cohorts` vazio) e o mundo/save são os de
//     antes, bit a bit.
//
// A regra DEMOGRÁFICA não muda no R5a: nascimentos continuam CBR e mortes
// CDR/pesos legados; o que muda é a ESTRUTURA que recebe o fluxo (8 faixas,
// envelhecimento 1/largura, R5-D15). TFR × mulheres férteis é o R5c.

#include "../../sim_core.h"

#include "../../cohorts.h"
#include "../../education.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace ogs {

namespace {

// Corrige a soma de um vetor para `target` somando o resíduo no maior slot.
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

// Preenche as células a partir das margens de faixa (8) e de estrato do pool.
// Cada faixa fecha na própria soma (célula mais populosa absorve o resíduo) e
// o split feminino da faixa é preservado.
template <typename Pool>
void fill_cells_from_bands(Pool& pool, const AgeStructure8& structure,
		const double band[kCohortBands], const double women[kCohortBands],
		const double* band_years = nullptr) {
	std::vector<CohortCell>& cells = pool.cohorts;
	double years_factor[kIncomeStrata] = {};
	if (band_years != nullptr) {
		education::strata_factor_raw(kStrataEducation, years_factor);
	}
	// R5d: o fluxo mensal reconstroi as PESSOAS por faixa/estrato; o EMPREGO
	// persistente e a historia (EMAs) da celula NAO podem ser zerados pelo
	// envelhecimento. Guarda o estado anterior e reescala pela variacao de
	// pessoas da mesma celula (a distribuicao entre estratos e' preservada).
	std::vector<CohortCell> previous;
	if (cells.size() == static_cast<std::size_t>(kCohortCells)) {
		previous = cells;
	}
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
			if (previous.size() == static_cast<std::size_t>(kCohortCells)) {
				const CohortCell& old = previous[static_cast<std::size_t>(
					cohorts::index(b, s))];
				const double scale = old.people > cohorts::kEps
					? cell.people / old.people : 0.0;
				cell.employed = std::min(cell.people,
					std::max(0.0, old.employed * scale));
				cell.unemployed = std::min(cell.people,
					std::max(0.0, old.unemployed * scale));
				cell.hires_ema = old.hires_ema;
				cell.layoffs_ema = old.layoffs_ema;
				cell.u_rate_ema = old.u_rate_ema;
				cell.edu_years = old.edu_years;
			}
		}
		// R5e: com a escolaridade ativa, a media de anos vem do fluxo da
		// coorte (quem envelhece traz os anos da faixa de origem). OFF
		// preserva o `edu_years` da mesma celula (bit a bit).
		if (band_years != nullptr) {
			education::set_band_years(cells, b, band_years[b], years_factor);
		}
	}
	cohorts::sync_savings(cells, pool.stratum_savings);
	(void)structure;
}

// Razões do dado de 8 faixas dentro de uma faixa antiga (5). Usada na
// migração v45→v46 (o save antigo só tem as 5 faixas).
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
	// A soma das faixas é a população (resíduo na maior faixa).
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
// conta de `mortality_month`); a reparticao nas metades e' proporcional as
// pessoas de cada metade (duplicacao do R5a) e, com o D6 (`weight8`), o
// gradiente dentro do par vem do indice WPP - a massa de mortes da faixa
// antiga e' identica nos dois casos. Nascimentos: CBR legado quando a flag
// `tfr` esta OFF (bit a bit) ou TFR x mulheres ferteis x k_tfr quando ON.
template <typename Pool>
void cohort_month(Pool& pool, const AgeStructure8& structure,
		const double death_band[kAgeBands], const double* death_weight8,
		bool tfr_on, bool education_on) {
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
	double births = cohorts::births_month8(
		cells, total, structure, tfr_on);
	// Mortes nas 8 faixas (mesma massa das 5).
	double death8[kCohortBands] = {};
	cohorts::death_split8(cells, death_band, death_weight8, death8);
	// Envelhecimento 1/largura (R5-D15): fração anual / 12.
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
	// Mulheres: o sexo acompanha o fluxo na proporção da faixa de origem; a
	// faixa 0 recebe a razão feminina do dado (sexo ao nascer não é inventado).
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
	// R5e: a media de anos por faixa acompanha o envelhecimento (quem sai
	// leva a propria escolaridade; nascimento entra com 0). OFF = nullptr e
	// o `edu_years` continua preservado pela celula, bit a bit.
	double years_next[kCohortBands] = {};
	const double* years_ptr = nullptr;
	if (education_on) {
		education::age_band_years(cells, death8, aging, years_next);
		years_ptr = years_next;
	}
	fill_cells_from_bands(pool, structure, next, women_next, years_ptr);
}

// Número de nascimentos do mês: a estrutura tem as taxas do arquivo de 5
// faixas; o pool de 8 só precisa da mesma CBR.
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
	seed_education(pop, city.nation);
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
	seed_region_education(region, city.nation);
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
	seed_education(pop, city.nation);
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
	seed_region_education(region, city.nation);
}

// R5e — a escolaridade so' e' ativa quando o dado do D1 foi escolhido E o
// pool tem a semente. `no_data` NAO ativa: o perfil parametrico legado fica
// declarado no status (nunca um ano de estudo inventado).
bool SimCore::education_on(const Pop& pop) const {
	return ws_.people_rework.education
		&& ws_.people_rework.education_seed == "barro_lee"
		&& pop.cohorts_ready && pop.education_seeded
		&& pop.education_source == "barro_lee";
}

bool SimCore::education_on(const Region& region) const {
	return ws_.people_rework.education
		&& ws_.people_rework.education_seed == "barro_lee"
		&& region.cohorts_ready && region.education_seeded
		&& region.education_source == "barro_lee";
}

void SimCore::seed_education(Pop& pop, const std::string& nation) {
	if (!ws_.people_rework.education
			|| ws_.people_rework.education_seed != "barro_lee"
			|| !pop.cohorts_ready
			|| pop.cohorts.size()
				!= static_cast<std::size_t>(kCohortCells)
			|| pop.education_seeded) {
		return;
	}
	const auto found = ws_.education_attainments.find(nation);
	if (found == ws_.education_attainments.end() || !found->second.valid) {
		// Ausencia DECLARADA: a sentinela -1 continua e o perfil parametrico
		// legado vale; o status publica `education_source = "no_data"`.
		pop.education_seeded = true;
		pop.education_source = "no_data";
		return;
	}
	double factor[kIncomeStrata];
	education::strata_factor_raw(kStrataEducation, factor);
	education::seed_cell_years(pop.cohorts, found->second.years, factor);
	pop.education_seeded = true;
	pop.education_source = "barro_lee";
	refresh_education(pop);
}

void SimCore::seed_region_education(Region& region, const std::string& nation) {
	if (!ws_.people_rework.education
			|| ws_.people_rework.education_seed != "barro_lee"
			|| !region.cohorts_ready
			|| region.cohorts.size()
				!= static_cast<std::size_t>(kCohortCells)
			|| region.education_seeded) {
		return;
	}
	const auto found = ws_.education_attainments.find(nation);
	if (found == ws_.education_attainments.end() || !found->second.valid) {
		region.education_seeded = true;
		region.education_source = "no_data";
		return;
	}
	double factor[kIncomeStrata];
	education::strata_factor_raw(kStrataEducation, factor);
	education::seed_cell_years(region.cohorts, found->second.years, factor);
	region.education_seeded = true;
	region.education_source = "barro_lee";
}

void SimCore::refresh_education(Pop& pop) const {
	if (!education_on(pop)) {
		return;
	}
	double levels[kEducationLevels] = {};
	if (education::levels_from_cells(pop.cohorts, levels)) {
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.education[level] = levels[level];
		}
	}
	// R5e-QA (DIAGNOSTICO): `education_parametric_mix` mantem o
	// `stratum_education_mix` do `seed_strata` (kStrataEducation). A
	// `education[3]` continua vindo das celulas; so' a matriz de nivel por
	// quintil fica parametrica. Default false = composicao das celulas.
	if (!ws_.people_rework.education_parametric_mix) {
		education::stratum_mix_from_cells(pop.cohorts,
			pop.stratum_education_mix, kStrataEducation);
	}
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
	const bool tfr_on = ws_.people_rework.tfr;
	const auto mortality = ws_.mortality8.find(city.nation);
	const double* death_weight8 = tfr_on
		&& mortality != ws_.mortality8.end() && mortality->second.valid
		? mortality->second.weight : nullptr;
	cohort_month(pop, found->second, death_band, death_weight8, tfr_on,
		education_on(pop));
	pop.population = cohorts::people_total(pop.cohorts);
	// R5e: a media de anos por faixa acabou de acompanhar o envelhecimento;
	// `education[3]` e a matriz de nivel sao derivadas das celulas.
	refresh_education(pop);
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
	const bool tfr_on = ws_.people_rework.tfr;
	const auto mortality = ws_.mortality8.find(city.nation);
	const double* death_weight8 = tfr_on
		&& mortality != ws_.mortality8.end() && mortality->second.valid
		? mortality->second.weight : nullptr;
	cohort_month(region, found->second, death_band, death_weight8, tfr_on,
		education_on(region));
	// O contrato legado do interior é `region_pop == Σ age_band[5]` (o load
	// recomputa a projeção das células em `apply_region_demography`). Usar a
	// soma das células aqui deixaria uma diferença de 1 ulp no load.
	double bands[kAgeBands];
	cohorts::project_age_bands(region.cohorts, bands);
	double total = 0.0;
	for (int b = 0; b < kAgeBands; ++b) {
		region.age_band[b] = bands[b];
		total += bands[b];
	}
	region.region_pop = total;
	// O interior mantém o contrato legado de quintis iguais (20% cada); as
	// células são redistribuídas dentro de cada faixa preservando o total.
	for (int s = 0; s < kIncomeStrata; ++s) {
		region.stratum_people[s] = total / double(kIncomeStrata);
	}
	sync_region_cohorts(region);
}

} // namespace ogs
