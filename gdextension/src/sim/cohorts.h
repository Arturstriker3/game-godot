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
#include "world_state.h"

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

// R5c - mulheres em idade fertil (15-49) das 8 faixas: 15-24, 25-34, 35-44
// inteiras e a fracao `phi` (45-49) de 45-54. `phi` e' o MESMO usado na
// derivacao de `k_tfr` no load (kTfrPhi4549).
inline double female_fertile_total(const std::vector<CohortCell>& cells,
		double phi) {
	return band_female(cells, 1) + band_female(cells, 2)
		+ band_female(cells, 3) + phi * band_female(cells, 4);
}

// R5c - nascimentos do mes. Flag OFF: a MESMA expressao do legado
// (`total * CBR/1000/12`), bit a bit. ON com k valido: k * TFR * W15-49 / 12
// (TFR = WPP puro; modificadores OFF). k invalido (nacao sem TFR/W15-49)
// mantem o caminho CBR e publica `tfr_k_source = "none"`.
inline double births_month8(const std::vector<CohortCell>& cells,
		double total, const AgeStructure8& structure, bool tfr_on) {
	if (tfr_on && structure.k_valid && structure.tfr > 0.0) {
		return structure.k_tfr * structure.tfr
			* female_fertile_total(cells, kTfrPhi4549) / 12.0;
	}
	return total * structure.births_per_1000 / 1000.0 / 12.0;
}

// R5c - reparte as mortes das 5 faixas antigas nas 8. A massa de cada faixa
// antiga e' FIXA (vem de `mortality_month`, que normaliza por `shape_total`):
// aqui so' se decide como ela se divide entre as duas metades.
//
//   * `weight8 == nullptr` (flag OFF ou nacao sem D6): a duplicacao declarada
//     do R5a - proporcional as pessoas de cada metade (pesos iguais);
//   * `weight8 != nullptr` (D6/R5-D10): forma = pessoas * indice WPP da faixa,
//     que refina o gradiente de 25-44, 45-64 e 65+ sem mudar a massa.
// Zero pessoas na metade => zero mortes nela (nada e' inventado).
inline void death_split8(const std::vector<CohortCell>& cells,
		const double death_band[kAgeBands], const double* weight8,
		double out[kCohortBands]) {
	for (int b = 0; b < kCohortBands; ++b) {
		out[b] = 0.0;
	}
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	for (int old = 0; old < kAgeBands; ++old) {
		double parts[kCohortBands] = {};
		double parts_total = 0.0;
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] != old) {
				continue;
			}
			parts[b] = std::max(0.0, band_total(cells, b));
			parts_total += parts[b];
		}
		if (parts_total <= kEps) {
			continue;
		}
		const double mass = std::max(0.0, death_band[old]);
		if (weight8 != nullptr) {
			double shape[kCohortBands] = {};
			double shape_total = 0.0;
			for (int b = 0; b < kCohortBands; ++b) {
				if (kCohortOldBand[b] != old) {
					continue;
				}
				shape[b] = parts[b] * std::max(0.0, weight8[b]);
				shape_total += shape[b];
			}
			if (shape_total > kEps) {
				for (int b = 0; b < kCohortBands; ++b) {
					if (kCohortOldBand[b] == old) {
						out[b] = mass * shape[b] / shape_total;
					}
				}
				continue;
			}
		}
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] == old) {
				out[b] = mass * parts[b] / parts_total;
			}
		}
	}
}

// R5c (fix do QA) - piso DECLARADO da participacao 65+ para publicar e0.
// Abaixo dele a tabua abreviada de 8 faixas nao estima e0: a coorte idosa e'
// minuscula (cidade-estado de migrantes) e a faixa 75+ aberta explode o
// calculo (ARE/QAT chegavam a 118/113 anos sem o D6 e a numeros ainda acima
// do plausivel com ele). Nesse caso o e0 e' `no_data` (0,0 + flag no status),
// nunca um numero inventado. O limiar e' o declarado no R5.md §R5c-4:
// 2,0% de participacao 65+ no pool.
constexpr double kE0MinShare65 = 0.02;

// Teto DECLARADO de plausibilidade do e0. Mesmo com a coorte 65+ acima de 2%
// (ela envelhece dentro do ano), a tabua abreviada continua explodindo em
// estrutura de migrantes (ARE 121,0 e QAT 114,2 no dia 365). Nenhuma populacao
// real tem e0 acima de ~87 anos (WPP); 100 e' o teto folgado acima do qual o
// valor e' artefato, nao estimativa. Acima dele: `no_data`, nunca numero
// absurdo.
constexpr double kE0MaxPlausible = 100.0;

// Resultado da tabua: `e0` (0,0 quando `no_data`) e o motivo, sempre com a
// participacao 65+ medida para o status/prova.
struct LifeTable8 {
	double e0 = 0.0;
	bool no_data = false;
	double share65 = 0.0;
};

// R5c - expectativa de vida (tabua ABREVIADA) a partir das 8 faixas:
//   mx_i = mortes_i / pop_i (anualizada), q_i = 1 - exp(-mx_i * largura_i),
//   75+ aberta (L = sobreviventes / mx), e0 = Sigma L_i / l_0.
// As mortes usam a mesma base de `mortality_month` (CDR) e a mesma reparticao
// de `death_split8`; `weight8` e' o D6 (nullptr = duplicacao). Metrica
// derivada, nunca semeada.
inline LifeTable8 life_table_8bands(const std::vector<CohortCell>& cells,
		bool ready, double deaths_month, double cdr_per_1000,
		const double* weight8) {
	LifeTable8 table;
	if (!ready || cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return table;
	}
	const double total = people_total(cells);
	if (total <= 1e-9) {
		return table;
	}
	table.share65 = (band_total(cells, 6) + band_total(cells, 7)) / total;
	if (table.share65 < kE0MinShare65) {
		table.no_data = true;
		return table;
	}
	double pop5[kAgeBands] = {};
	for (int b = 0; b < kCohortBands; ++b) {
		pop5[kCohortOldBand[b]] += std::max(0.0, band_total(cells, b));
	}
	double shape5[kAgeBands];
	double shape5_total = 0.0;
	for (int old = 0; old < kAgeBands; ++old) {
		shape5[old] = std::max(0.0, pop5[old]) * kAgeDeathWeight[old];
		shape5_total += shape5[old];
	}
	if (shape5_total <= 1e-12) {
		return table;
	}
	const double base_deaths = total * std::max(0.0, cdr_per_1000)
		/ 1000.0 / 12.0;
	const double deaths = std::max(std::max(0.0, deaths_month), base_deaths);
	if (deaths <= 1e-12) {
		return table;
	}
	double death5[kAgeBands];
	for (int old = 0; old < kAgeBands; ++old) {
		death5[old] = deaths * shape5[old] / shape5_total;
	}
	double death8[kCohortBands];
	death_split8(cells, death5, weight8, death8);
	// Larguras em anos; 75+ e' aberta (largura 0).
	static const double kWidth[kCohortBands] = {
		15.0, 10.0, 10.0, 10.0, 10.0, 10.0, 10.0, 0.0};
	double survivors = total;
	double person_years = 0.0;
	for (int b = 0; b < kCohortBands; ++b) {
		const double people = std::max(0.0, band_total(cells, b));
		const double mx_year = people > 1e-9
			? (death8[b] / people) * 12.0 : 0.0;
		if (b == kCohortBands - 1) {
			if (mx_year > 1e-12) {
				person_years += survivors / mx_year;
			}
			break;
		}
		const double q = std::clamp(
			1.0 - std::exp(-mx_year * kWidth[b]), 0.0, 1.0);
		const double next = survivors * (1.0 - q);
		person_years += 0.5 * (survivors + next) * kWidth[b];
		survivors = next;
	}
	table.e0 = person_years / total;
	if (table.e0 > kE0MaxPlausible) {
		table.e0 = 0.0;
		table.no_data = true;
	}
	return table;
}

// Compatibilidade (teste/consumidores antigos): e0 puro, 0,0 quando no_data.
inline double life_expectancy_8bands(const std::vector<CohortCell>& cells,
		bool ready, double deaths_month, double cdr_per_1000,
		const double* weight8) {
	return life_table_8bands(cells, ready, deaths_month, cdr_per_1000, weight8)
		.e0;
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
	// R5d: a mobilidade/migracao pode esvaziar uma celula; o emprego
	// persistente nunca pode passar das pessoas (o pool continua conservado).
	for (CohortCell& cell : cells) {
		cell.employed = std::min(cell.employed, cell.people);
		cell.unemployed = std::min(cell.unemployed, cell.people);
	}
	// A coluna efetiva é a verdade publicada (diferença de arredondamento).
	project_strata_into(cells, stratum_people);
}

// A poupança da célula é a projeção da poupança do estrato (R5a). O resíduo
// vai para a célula mais populosa do estrato, então `Σ células == Σ estrato`.
// B1: a fonte e' dinheiro (ticks) e a projeção converte UMA vez por estrato.
inline void sync_savings(std::vector<CohortCell>& cells,
		const Money* stratum_savings) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double total = std::max(Money{}, stratum_savings[s])
			.to_units_double();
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
