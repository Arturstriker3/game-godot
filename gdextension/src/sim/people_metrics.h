#pragma once

// R5.0 — métricas de pessoas publicadas no status (instrumentação, sem flag).
//
// Nada aqui altera o mundo: são funções de LEITURA sobre `age_band`/mortes que
// o tick já mantém. A expectativa de vida é a tábua abreviada de 5 faixas do
// §2.3 do `docs/economy/rework/R5_plano.md`:
//   mx_i = mortes_i / pop_i
//   q_i  = 1 - exp(-mx_i · largura_i)
//   e0   = Σ L_i / l_0
// As mortes por faixa são repartidas pela MESMA forma de `kAgeDeathWeight`
// usada por `SimCore::mortality_month`; 65+ é intervalo aberto (L = l / mx).
//
// Sem o primeiro fechamento mensal (`deaths_month == 0`) a tábua usa a CDR
// nacional base — a mesma que `mortality_month` aplicaria —, em vez de
// inventar uma taxa. Cidade sem demografia devolve 0,0 (ausência declarada).
// Nenhuma chave de save nasce daqui: é derivado, como no §3.2 do plano.

#include "sim_constants.h"

#include <algorithm>
#include <cmath>

namespace ogs {

inline double life_expectancy_5bands(const double age_band[kAgeBands],
		bool ready, double deaths_month, double cdr_per_1000) {
	if (!ready) {
		return 0.0;
	}
	double total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		total += std::max(0.0, age_band[band]);
	}
	if (total <= 1e-9) {
		return 0.0;
	}
	// Mortes da tábua: o total do último fechamento mensal, mas nunca abaixo da
	// base declarada pela CDR. A mortalidade roda na cadência mensal escalonada
	// por cidade; uma cidade que ainda não fechou o mês teria `deaths_month = 0`
	// e a tábua explodiria. O piso é a MESMA CDR que `mortality_month` aplica
	// (mortes esperadas = total · CDR/1000/12), não um número inventado.
	const double base_deaths = total * std::max(0.0, cdr_per_1000)
		/ 1000.0 / 12.0;
	double deaths = std::max(std::max(0.0, deaths_month), base_deaths);
	if (deaths <= 1e-12) {
		return 0.0;
	}
	double shape[kAgeBands];
	double shape_total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		shape[band] = std::max(0.0, age_band[band]) * kAgeDeathWeight[band];
		shape_total += shape[band];
	}
	if (shape_total <= 1e-12) {
		return 0.0;
	}
	// Larguras das faixas em anos (0-14, 15-24, 25-44, 45-64, 65+ aberta).
	static const double kWidth[kAgeBands] = {15.0, 10.0, 20.0, 20.0, 0.0};
	double survivors = total;
	double person_years = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		const double people = std::max(0.0, age_band[band]);
		const double deaths_band = deaths * shape[band] / shape_total;
		const double mx_year = people > 1e-9
			? (deaths_band / people) * 12.0 : 0.0;
		if (band == kAgeBands - 1) {
			if (mx_year > 1e-12) {
				person_years += survivors / mx_year;
			}
			break;
		}
		const double q = std::clamp(
			1.0 - std::exp(-mx_year * kWidth[band]), 0.0, 1.0);
		const double next = survivors * (1.0 - q);
		person_years += 0.5 * (survivors + next) * kWidth[band];
		survivors = next;
	}
	return person_years / total;
}

} // namespace ogs
