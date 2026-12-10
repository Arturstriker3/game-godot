// R6d (rework.underemployment) - estado e leituras do subemprego D4.
//
// A matriz 3x3 e' o unico estado persistido. Tudo o mais (by_origin, by_slot,
// taxas, perda de renda, media paga e residuos de identidade) e' DERIVADO da
// matriz + `employed_by_level`/`wage_income_by_level`. O passo diario que
// preenche a matriz vive em `labor.cpp` (cascata + reserva); este arquivo tem
// a transicao de configuracao e o refresh usado no load/status/testes.
//
// Determinismo: ordem fixa origem -> slot; nenhuma iteracao sobre hash.

#include "../../sim_core.h"

#include "../../underemployment.h"

#include <algorithm>
#include <cmath>

namespace ogs {

void SimCore::set_underemployment(bool on) {
	ws_.underemployment = on;
}

void SimCore::refresh_underemployment(Pop& pop) const {
	// Reconstroi a alocacao: diagonal = emprego no proprio nivel; abaixo da
	// diagonal = a matriz persistida. A matriz e' normalizada (>=0, finita) e
	// clampada pelo emprego do nivel (borda: `underemployed > employed`).
	double assigned[kEducationLevels][kEducationLevels] = {};
	double by_origin[kEducationLevels] = {};
	double by_slot[kEducationLevels] = {};
	double total = 0.0;
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		for (int slot = 0; slot < origin; ++slot) {
			assigned[origin][slot] =
				underemployment::safe_nonneg(pop.underemployed_matrix[origin][slot]);
		}
	}
	underemployment::build_matrix(assigned,
		pop.underemployed_matrix, pop.underemployed_by_origin,
		pop.underemployed_by_slot, pop.underemployed);
	// Diagonal: emprego do nivel menos o subemprego daquele nivel.
	for (int level = 0; level < kEducationLevels; ++level) {
		assigned[level][level] = std::max(0.0,
			underemployment::safe_nonneg(pop.employed_by_level[level])
			- pop.underemployed_by_origin[level]);
	}
	// Clamp global: o subemprego nunca passa do emprego (invariante).
	const double employed = underemployment::safe_nonneg(pop.employed);
	if (pop.underemployed > employed + underemployment::kEps
			&& pop.underemployed > underemployment::kEps) {
		const double keep = employed / pop.underemployed;
		for (int origin = 0; origin < kEducationLevels; ++origin) {
			for (int slot = 0; slot < kEducationLevels; ++slot) {
				pop.underemployed_matrix[origin][slot] *= keep;
			}
		}
	}
	// Recalcula totais a partir da matriz ja' clampada (sem alias: a funcao
	// zera a saida antes de ler a entrada).
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		for (int slot = 0; slot < origin; ++slot) {
			assigned[origin][slot] = pop.underemployed_matrix[origin][slot];
		}
	}
	underemployment::build_matrix(assigned, pop.underemployed_matrix,
		pop.underemployed_by_origin, pop.underemployed_by_slot,
		pop.underemployed);
	for (int level = 0; level < kEducationLevels; ++level) {
		assigned[level][level] = std::max(0.0,
			underemployment::safe_nonneg(pop.employed_by_level[level])
			- pop.underemployed_by_origin[level]);
	}
	pop.underemployment_rate = underemployment::rate(
		pop.underemployed, pop.employed);
	pop.underemployment_share_labor_force = underemployment::rate(
		pop.underemployed, pop.labor_force);
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		pop.underemployed_rate_by_origin[origin] =
			underemployment::rate(pop.underemployed_by_origin[origin],
				pop.employed_by_level[origin]);
	}
	underemployment::income_gap(pop.underemployed_matrix,
		pop.wage_by_level, pop.underemployed_income_gap);
	double paid[kEducationLevels] = {};
	underemployment::paid_average(pop.wage_income_by_level,
		pop.employed_by_level, pop.wage_by_level, true, paid);
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.underemployed_avg_slot_wage[level] = paid[level];
	}
	pop.underemployment_identity_residual =
		underemployment::level_identity_residual(assigned, pop.education,
			pop.labor_force_by_level, pop.unemployed_by_level);
	// Visao da coorte/estrato (D6): a informalidade e' estado (R6c ON) ou a
	// leitura B7 (OFF). O residual e' publicado, nunca escondido.
	double people_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		people_total += underemployment::safe_nonneg(pop.stratum_people[s]);
	}
	double stratum_residual = 0.0;
	const double unemployed = underemployment::safe_nonneg(pop.unemployed);
	const double force = underemployment::safe_nonneg(pop.labor_force);
	if (people_total > underemployment::kEps) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double people =
				underemployment::safe_nonneg(pop.stratum_people[s]);
			const double share = people / people_total;
			const double unemployed_s = unemployed * share;
			const double labor_force_s = force * share;
			const double employed_s = std::max(0.0,
				labor_force_s - unemployed_s);
			double informal_s = 0.0;
			if (ws_.informality_endogenous
					&& pop.informal_endogenous_ready) {
				informal_s = underemployment::safe_nonneg(
					pop.informal_stock[s]);
			} else {
				informal_s = std::max(0.0,
					pop.informal_labor_share[s] * unemployed_s);
			}
			const double truly_s = std::max(0.0, unemployed_s - informal_s);
			const double inactive_s = people - labor_force_s;
			stratum_residual += underemployment::stratum_identity_residual(
				people, employed_s, informal_s, truly_s, inactive_s);
		}
	}
	pop.underemployment_conservation_residual = stratum_residual;
}

}  // namespace ogs
