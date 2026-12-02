#pragma once
// R5e — escolaridade real (Barro-Lee 2010, D1) e progressao por coorte.
//
// Regras puras (sem godot_cpp, sem estado): a semente e a dinamica usam as
// MESMAS funcoes no jogo, no load e nos testes.
//
//   * `edu_years` por celula e' um escalar (P2, 64 B): a media da celula.
//   * As bandas de `education[3]` sao as declaradas no plano §2.5:
//     < 8 anos | 8-12 anos | > 12 anos. O `share_level` do arquivo do D1 e'
//     ATENDIMENTO (lu+lp / ls / lh), outra medida: entra como diagnostico,
//     nunca como gate de identidade (R5.md §R5e).
//   * A semente por faixa usa o gradiente DECLARADO por quintil
//     (`kStrataEducation`) e calibra o fator para a media populacional da
//     faixa reproduzir o arquivo. `edu_years` e' float (64 B); a reproducao
//     fica na precisao do float (~1e-6 ano), nao em 1e-9.
//   * Nacao sem dado: `edu_years = -1` (sentinela no_data) e o perfil
//     parametrico legado continua valendo, declarado no status. Nunca se
//     inventa ano de estudo.
//   * Progressao: so' quem estava em formacao (`studying`) ganha anos; a
//     conclusao soma a duracao da propria formacao (3/4 anos). Adulto que
//     nao estudava nao "teleporta" de banda.

#include "sim_constants.h"
#include "sim_types.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogs::education {

// Bandas de anos de estudo declaradas no plano §2.5 (M15/N8).
constexpr double kBandLowYears = 8.0;
constexpr double kBandHighYears = 12.0;
// Teto de plausibilidade da media de anos da celula. Nenhuma media do arquivo
// do Barro-Lee passa de ~14 anos; 25 e' so' a guarda contra dado corrompido.
constexpr double kYearsMax = 25.0;
// Midpoints das tres bandas para transformar a matriz de nivel declarada
// (`kStrataEducation`) em um fator de anos por estrato. 4 = meio de [0, 8);
// 10 = meio de [8, 12]; 14 = ancora declarada de "> 12" (a banda e' aberta).
constexpr double kBandMidYears[kEducationLevels] = {4.0, 10.0, 14.0};
constexpr double kEps = 1e-12;

// Faixas 1..5 = 15-24 ... 55-64 (idade ativa; a faixa 0 e' 0-14 e 6/7 sao 65+).
inline bool working_age_band(int band) {
	return band >= 1 && band <= 5;
}

// -1 = no_data (sentinela); 0 = <8; 1 = 8-12 (inclusive); 2 = >12.
inline int level_for_years(double years) {
	if (years < 0.0) {
		return -1;
	}
	if (years < kBandLowYears) {
		return 0;
	}
	if (years <= kBandHighYears) {
		return 1;
	}
	return 2;
}

// Fator BRUTO de anos por estrato a partir da matriz declarada de nivel.
// Nao e' dado por pais: e' o gradiente de acesso a escola por renda que a B2
// ja' usava. A calibracao por faixa (media = arquivo) entra em
// `set_band_years`.
inline void strata_factor_raw(
		const double mix[kIncomeStrata][kEducationLevels],
		double out[kIncomeStrata]) {
	for (int s = 0; s < kIncomeStrata; ++s) {
		double years = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			years += std::max(0.0, mix[s][level]) * kBandMidYears[level];
		}
		out[s] = std::max(years, kEps);
	}
}

// Media de anos de UMA faixa, ponderada pelas pessoas. -1 quando qualquer
// celula da faixa esta em no_data (a ausencia nao vira zero).
inline double band_mean_years(const std::vector<CohortCell>& cells, int band) {
	if (band < 0 || band >= kCohortBands
			|| cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return -1.0;
	}
	const int base = band * kCohortStrata;
	double people = 0.0;
	double weighted = 0.0;
	for (int s = 0; s < kCohortStrata; ++s) {
		const CohortCell& cell = cells[static_cast<std::size_t>(base + s)];
		const double p = std::max(0.0, cell.people);
		if (p <= 0.0) {
			continue;
		}
		if (cell.edu_years < 0.0f) {
			return -1.0;
		}
		people += p;
		weighted += p * double(cell.edu_years);
	}
	return people > kEps ? weighted / people : 0.0;
}

// Semeia os anos de UMA faixa. `target < 0` grava a sentinela no_data; caso
// contrario, cada celula recebe `target * fator[s] / media(fator)` e o residuo
// de representacao e' fechado na maior celula, para a media da faixa bater com
// o arquivo na precisao do float.
inline void set_band_years(std::vector<CohortCell>& cells, int band,
		double target, const double factor[kIncomeStrata]) {
	if (band < 0 || band >= kCohortBands
			|| cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	const int base = band * kCohortStrata;
	if (target < 0.0) {
		for (int s = 0; s < kCohortStrata; ++s) {
			cells[static_cast<std::size_t>(base + s)].edu_years = -1.0f;
		}
		return;
	}
	double people = 0.0;
	double factor_weighted = 0.0;
	for (int s = 0; s < kCohortStrata; ++s) {
		const double p = std::max(0.0,
			cells[static_cast<std::size_t>(base + s)].people);
		people += p;
		factor_weighted += p * factor[s];
	}
	if (people <= kEps) {
		for (int s = 0; s < kCohortStrata; ++s) {
			cells[static_cast<std::size_t>(base + s)].edu_years =
				float(std::clamp(target, 0.0, kYearsMax));
		}
		return;
	}
	const double mean_factor = factor_weighted / people;
	if (mean_factor <= kEps) {
		for (int s = 0; s < kCohortStrata; ++s) {
			cells[static_cast<std::size_t>(base + s)].edu_years =
				float(std::clamp(target, 0.0, kYearsMax));
		}
		return;
	}
	int largest = 0;
	double largest_people = -1.0;
	double assigned = 0.0;
	for (int s = 0; s < kCohortStrata; ++s) {
		CohortCell& cell = cells[static_cast<std::size_t>(base + s)];
		const double value = std::clamp(
			target * factor[s] / mean_factor, 0.0, kYearsMax);
		cell.edu_years = float(value);
		assigned += std::max(0.0, cell.people) * value;
		if (cell.people > largest_people) {
			largest_people = cell.people;
			largest = s;
		}
	}
	const double residual = target * people - assigned;
	if (largest_people > kEps) {
		CohortCell& top = cells[static_cast<std::size_t>(base + largest)];
		top.edu_years = float(std::clamp(
			double(top.edu_years) + residual / largest_people,
			0.0, kYearsMax));
	}
}

// Semeia as 8 faixas do arquivo (faixa 0 = 0 por construcao).
inline void seed_cell_years(std::vector<CohortCell>& cells,
		const double target[kCohortBands],
		const double factor[kIncomeStrata]) {
	for (int band = 0; band < kCohortBands; ++band) {
		set_band_years(cells, band, target[band], factor);
	}
}

// Deriva `education[3]` da populacao em IDADE ATIVA (faixas 1..5). Retorna
// false (e nao toca em out) quando ha sentinela no_data: o chamador mantem o
// perfil parametrico legado declarado.
inline bool levels_from_cells(const std::vector<CohortCell>& cells,
		double out[kEducationLevels]) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return false;
	}
	double counts[kEducationLevels] = {};
	for (int band = 1; band <= 5; ++band) {
		for (int s = 0; s < kCohortStrata; ++s) {
			const CohortCell& cell = cells[static_cast<std::size_t>(
				band * kCohortStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= 0.0) {
				continue;
			}
			const int level = level_for_years(double(cell.edu_years));
			if (level < 0) {
				return false;
			}
			counts[level] += p;
		}
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		out[level] = counts[level];
	}
	return true;
}

// Deriva a matriz de nivel por quintil (`stratum_education_mix`) das MESMAS
// celulas (idade ativa). Sem pessoas no estrato, vale a linha declarada de
// `fallback` (nunca uma linha zerada/inventada).
inline void stratum_mix_from_cells(const std::vector<CohortCell>& cells,
		double out[kIncomeStrata][kEducationLevels],
		const double fallback[kIncomeStrata][kEducationLevels]) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		double counts[kEducationLevels] = {};
		double total = 0.0;
		for (int band = 1; band <= 5; ++band) {
			const CohortCell& cell = cells[static_cast<std::size_t>(
				band * kCohortStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= 0.0) {
				continue;
			}
			const int level = level_for_years(double(cell.edu_years));
			if (level < 0) {
				continue;
			}
			counts[level] += p;
			total += p;
		}
		if (total <= kEps) {
			for (int level = 0; level < kEducationLevels; ++level) {
				out[s][level] = std::max(0.0, fallback[s][level]);
			}
			continue;
		}
		for (int level = 0; level < kEducationLevels; ++level) {
			out[s][level] = counts[level] / total;
		}
	}
}

// Avanca os anos de quem CONCLUIU a formacao. `completed` e' o numero de
// pessoas do nivel de origem que concluem no dia; eles sao rateados entre as
// celulas de idade ativa daquele nivel, pro rata das pessoas. A media de cada
// celula sobe pela fracao de concluintes que ela abriga - nao ha' salto de
// adulto que nao estudava. Retorna a massa de anos-pessoa adicionada.
inline double add_completed_years(std::vector<CohortCell>& cells,
		int src_level, double completed, double years_gained) {
	if (src_level < 0 || src_level >= kEducationLevels
			|| completed <= 0.0 || years_gained <= 0.0
			|| cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return 0.0;
	}
	double eligible = 0.0;
	for (int band = 1; band <= 5; ++band) {
		for (int s = 0; s < kCohortStrata; ++s) {
			const CohortCell& cell = cells[static_cast<std::size_t>(
				band * kCohortStrata + s)];
			if (cell.people <= 0.0) {
				continue;
			}
			if (level_for_years(double(cell.edu_years)) == src_level) {
				eligible += cell.people;
			}
		}
	}
	if (eligible <= kEps) {
		return 0.0;
	}
	const double moved = std::min(std::max(0.0, completed), eligible);
	const double gain = moved * years_gained / eligible;
	double person_years = 0.0;
	for (int band = 1; band <= 5; ++band) {
		for (int s = 0; s < kCohortStrata; ++s) {
			CohortCell& cell = cells[static_cast<std::size_t>(
				band * kCohortStrata + s)];
			if (cell.people <= 0.0) {
				continue;
			}
			if (level_for_years(double(cell.edu_years)) != src_level) {
				continue;
			}
			const double before = std::max(0.0, double(cell.edu_years));
			const double after = std::clamp(before + gain, 0.0, kYearsMax);
			cell.edu_years = float(after);
			person_years += std::max(0.0, cell.people) * (after - before);
		}
	}
	return person_years;
}

// Media de anos que o fluxo MENSAL deve deixar em cada faixa: quem sobrevive
// na faixa mantem a media; quem envelhece traz a media da faixa de origem. A
// faixa 0 (0-14) e' 0 por construcao (nascimento entra com 0 ano). `deaths8`
// e `aging[7]` sao as MESMAS massas de `cohort_month`; a media nao muda por
// morte (morte proporcional as pessoas). Faixa em no_data sai -1.
inline void age_band_years(const std::vector<CohortCell>& cells,
		const double deaths8[kCohortBands],
		const double aging[kCohortBands - 1],
		double out[kCohortBands]) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	double mean[kCohortBands];
	bool no_data = false;
	for (int band = 0; band < kCohortBands; ++band) {
		mean[band] = band_mean_years(cells, band);
		if (mean[band] < 0.0) {
			no_data = true;
		}
	}
	if (no_data) {
		for (int band = 0; band < kCohortBands; ++band) {
			out[band] = -1.0;
		}
		return;
	}
	for (int band = 0; band < kCohortBands; ++band) {
		if (band == 0) {
			out[band] = 0.0;
			continue;
		}
		const int base = band * kCohortStrata;
		double people = 0.0;
		for (int s = 0; s < kCohortStrata; ++s) {
			people += std::max(0.0,
				cells[static_cast<std::size_t>(base + s)].people);
		}
		const double outgoing = band < kCohortBands - 1
			? std::max(0.0, aging[band]) : 0.0;
		const double survivors = std::max(0.0,
			people - std::max(0.0, deaths8[band]) - outgoing);
		const double incoming = std::max(0.0, aging[band - 1]);
		const double total = survivors + incoming;
		out[band] = total > kEps
			? (survivors * mean[band] + incoming * mean[band - 1]) / total
			: mean[band];
	}
}

} // namespace ogs::education
