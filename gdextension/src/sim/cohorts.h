#pragma once
// R5a — utilidades das coortes 8×5 com split de gênero.
//
// A célula é `CohortCell` (sim_types.h); o vetor é vazio quando a flag
// `rework.people.cohorts` está OFF. Quando `cohorts_ready`, as células são a
// verdade da IDADE e da POPULAÇÃO; `age_band[5]` e `stratum_people[5]` são
// projeções P4 (R5_plano.md §2.1/§3.2). A poupança da célula é uma PROJEÇÃO da
// poupança do estrato no R5a (a regra de consumo/poupança é do R5b): o
// invariante `Σ células.savings == pool.savings` fecha em qualquer leitura.
//
// Números: ordem fixa faixa crescente × estrato crescente (determinismo §3.4).
// Nada aqui inventa dado: as frações vêm de `AgeStructure8`, semeada do
// age_structure_8bands_2026.json (WPP2024, mesma fonte/SHA do de 5 faixas).

#include "sim_constants.h"
#include "sim_types.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogs::cohorts {

constexpr double kEps = 1e-12;

inline int index(int band, int stratum) {
	return band * kCohortStrata + stratum;
}

inline double people_total(const std::vector<CohortCell>& cells) {
	double total = 0.0;
	for (const CohortCell& cell : cells) {
		total += std::max(0.0, cell.people);
	}
	return total;
}

inline double band_total(const std::vector<CohortCell>& cells, int band) {
	if (band < 0 || band >= kCohortBands) {
		return 0.0;
	}
	const int base = band * kCohortStrata;
	double total = 0.0;
	for (int s = 0; s < kCohortStrata; ++s) {
		total += std::max(0.0, cells[static_cast<std::size_t>(base + s)].people);
	}
	return total;
}

inline double band_female(const std::vector<CohortCell>& cells, int band) {
	if (band < 0 || band >= kCohortBands) {
		return 0.0;
	}
	const int base = band * kCohortStrata;
	double total = 0.0;
	for (int s = 0; s < kCohortStrata; ++s) {
		total += std::max(0.0, cells[static_cast<std::size_t>(base + s)].female);
	}
	return total;
}

inline double stratum_total(const std::vector<CohortCell>& cells, int stratum) {
	double total = 0.0;
	for (int b = 0; b < kCohortBands; ++b) {
		total += std::max(0.0,
			cells[static_cast<std::size_t>(index(b, stratum))].people);
	}
	return total;
}

inline double female_total(const std::vector<CohortCell>& cells) {
	double total = 0.0;
	for (const CohortCell& cell : cells) {
		total += std::max(0.0, cell.female);
	}
	return total;
}

inline double savings_total(const std::vector<CohortCell>& cells) {
	double total = 0.0;
	for (const CohortCell& cell : cells) {
		total += std::max(0.0, cell.savings);
	}
	return total;
}

// Projeta as 8 faixas nas 5 antigas (P4): 0-14, 15-24, 25-44, 45-64, 65+.
inline void project_age_bands(const std::vector<CohortCell>& cells,
		double out[kAgeBands]) {
	for (int old = 0; old < kAgeBands; ++old) {
		out[old] = 0.0;
	}
	for (int band = 0; band < kCohortBands; ++band) {
		out[kCohortOldBand[band]] += band_total(cells, band);
	}
}

// Projeta as células por estrato.
inline void project_strata(const std::vector<CohortCell>& cells,
		double out[kIncomeStrata]) {
	for (int s = 0; s < kIncomeStrata; ++s) {
		out[s] = 0.0;
	}
	for (int band = 0; band < kCohortBands; ++band) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			out[s] += std::max(0.0,
				cells[static_cast<std::size_t>(index(band, s))].people);
		}
	}
}

// Recalcula `stratum_people` a partir das células (a idade manda).
inline void project_strata_into(std::vector<CohortCell>& cells,
		double* stratum_people) {
	double projected[kIncomeStrata];
	project_strata(cells, projected);
	for (int s = 0; s < kIncomeStrata; ++s) {
		stratum_people[s] = projected[s];
	}
}

// Redistribui as PESSOAS dentro de cada faixa para bater as colunas de
// `stratum_people`, preservando o total de cada faixa e o split feminino
// (mulheres/pessoas) de cada faixa. Usado depois da mobilidade de estrato e da
// migração, que mexem nas margens legadas sem conhecer as 8 faixas.
inline void sync_people(std::vector<CohortCell>& cells,
		double* stratum_people) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	double stratum_sum = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		stratum_sum += std::max(0.0, stratum_people[s]);
	}
	const double total = people_total(cells);
	if (stratum_sum <= kEps || total <= kEps) {
		project_strata_into(cells, stratum_people);
		return;
	}
	const double scale = total / stratum_sum;
	double column[kIncomeStrata];
	for (int s = 0; s < kIncomeStrata; ++s) {
		column[s] = std::max(0.0, stratum_people[s]) * scale;
	}
	for (int band = 0; band < kCohortBands; ++band) {
		const int base = band * kCohortStrata;
		const double band_people = band_total(cells, band);
		const double band_women = band_female(cells, band);
		const double female_ratio = band_people > kEps
			? std::clamp(band_women / band_people, 0.0, 1.0) : 0.0;
		double assigned = 0.0;
		int largest = 0;
		double largest_value = -1.0;
		for (int s = 0; s < kCohortStrata; ++s) {
			CohortCell& cell = cells[static_cast<std::size_t>(base + s)];
			cell.people = column[s] * band_people / total;
			cell.female = cell.people * female_ratio;
			assigned += cell.people;
			if (cell.people > largest_value) {
				largest_value = cell.people;
				largest = s;
			}
		}
		const double residual = band_people - assigned;
		CohortCell& top = cells[static_cast<std::size_t>(base + largest)];
		top.people = std::max(0.0, top.people + residual);
		top.female = top.people * female_ratio;
	}
	// A coluna efetiva é a verdade publicada (diferença de arredondamento).
	project_strata_into(cells, stratum_people);
}

// A poupança da célula é a projeção da poupança do estrato (R5a). O resíduo
// vai para a célula mais populosa do estrato, então `Σ células == Σ estrato`.
inline void sync_savings(std::vector<CohortCell>& cells,
		const double* stratum_savings) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double total = std::max(0.0, stratum_savings[s]);
		double people = stratum_total(cells, s);
		double assigned = 0.0;
		int largest = 0;
		double largest_value = -1.0;
		for (int band = 0; band < kCohortBands; ++band) {
			CohortCell& cell = cells[static_cast<std::size_t>(index(band, s))];
			cell.savings = people > kEps
				? total * std::max(0.0, cell.people) / people : 0.0;
			assigned += cell.savings;
			if (cell.people > largest_value) {
				largest_value = cell.people;
				largest = band;
			}
		}
		CohortCell& top = cells[static_cast<std::size_t>(index(largest, s))];
		top.savings = std::max(0.0, top.savings + (total - assigned));
	}
}

} // namespace ogs::cohorts
