#pragma once
// R6d (rework.underemployment) - subemprego D4 ATRAS DE FLAG.
//
// Funcoes PURAS do contrato do subemprego. O `SimCore` chama estes helpers em
// `labor.cpp` (matriz/renda/promocao), no save/status e nos testes. Sem a
// flag, nenhuma delas e' chamada e o mundo continua o de hoje.
//
// Decisoes aplicadas (docs/economy/rework/R6d_desenho.md, leva 2):
//   D1  subemprego por nivel de origem: taxa no emprego do nivel + taxa global
//       + `share_LF` (fracao da forca), publicadas separadas do ILO;
//   D2  ordem propria > abaixo > informal > desempregado; a vaga do nivel e'
//       reservada para o subemprego antes do `employment::step`;
//   D3  o relogio do R6c PAUSA enquanto subempregado (ele e' `employed`, nao
//       entra no pool de desemprego/faixas); a separacao entra na faixa 0-3;
//   D4  salario = salario do slot (ja' era); a media paga por nivel corrige
//       a distribuicao por estrato quando ON, preservando o total;
//   D5  matriz 3x3 + marcador no save aditivo;
//   D6  identidade de pessoas por nivel com residual publicado;
//   D7  flag default false, sem flip nesta leva;
//   D8  D4 nao reduz o ILO; a prioridade pode deslocar contratacoes (medido);
//   D9  prioridade mantida + deslocamento publicado;
//   D10 D4 primeiro; o equilibrio e' criterio do flip.
//
// Determinismo: ordem fixa origem -> slot; nenhuma iteracao sobre hash.

#include "sim_constants.h"

#include <algorithm>
#include <cmath>

namespace ogs::underemployment {

constexpr double kEps = 1e-12;

inline double safe_nonneg(double value) {
	return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}

// `assigned[origem][slot]` -> matriz de subemprego (somente slot < origem),
// totais por origem e por slot. Somente leitura; nao cria/apaga pessoas.
inline void build_matrix(
		const double assigned[kEducationLevels][kEducationLevels],
		double matrix[kEducationLevels][kEducationLevels],
		double by_origin[kEducationLevels],
		double by_slot[kEducationLevels],
		double& total) {
	total = 0.0;
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		by_origin[origin] = 0.0;
		by_slot[origin] = 0.0;
		for (int slot = 0; slot < kEducationLevels; ++slot) {
			matrix[origin][slot] = 0.0;
		}
	}
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		for (int slot = 0; slot < origin; ++slot) {
			const double value = safe_nonneg(assigned[origin][slot]);
			matrix[origin][slot] = value;
			by_origin[origin] += value;
			by_slot[slot] += value;
			total += value;
		}
	}
}

// Taxa `people / base` presa em [0,1]; denominador invalido devolve 0.
inline double rate(double people, double base) {
	if (!(base > kEps) || !std::isfinite(base)
			|| !std::isfinite(people)) {
		return 0.0;
	}
	return std::clamp(people / base, 0.0, 1.0);
}

// Media efetivamente PAGA por nivel (wage_income / employed). `use_paid`
// false mantem a formula antiga (salario de mercado) bit a bit. Nivel vazio
// cai no salario de mercado (borda declarada; nada divide por zero).
inline void paid_average(
		const Money wage_income[kEducationLevels],
		const double employed[kEducationLevels],
		const double wage_by_level[kEducationLevels],
		bool use_paid,
		double out[kEducationLevels]) {
	for (int level = 0; level < kEducationLevels; ++level) {
		if (use_paid && safe_nonneg(employed[level]) > kEps) {
			out[level] = std::max(Money{}, wage_income[level])
				.to_units_double() / safe_nonneg(employed[level]);
		} else {
			out[level] = safe_nonneg(wage_by_level[level]);
		}
	}
}

// Perda declarada de renda do subemprego:
// gap[origem] = Sigma_{slot < origem} under[origem][slot]
//               x (wage_by_level[origem] - wage_by_level[slot]).
inline void income_gap(
		const double matrix[kEducationLevels][kEducationLevels],
		const double wage_by_level[kEducationLevels],
		double gap[kEducationLevels]) {
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		double value = 0.0;
		for (int slot = 0; slot < origin; ++slot) {
			value += safe_nonneg(matrix[origin][slot])
				* (wage_by_level[origin] - wage_by_level[slot]);
		}
		gap[origin] = std::isfinite(value) ? value : 0.0;
	}
}

// Reserva da vaga do nivel antes do matching: min(subemprego de ontem, vaga).
inline double reservation(double under_prev, double vacancy) {
	return std::min(safe_nonneg(under_prev), safe_nonneg(vacancy));
}

// Promocao efetiva: quanto o emprego no proprio nivel subiu no dia.
inline double promotion(double own_new, double own_prev) {
	return std::max(0.0, safe_nonneg(own_new) - safe_nonneg(own_prev));
}

// Identidade de pessoas por nivel:
//   people[level] = own + under + unemployed + inactive
// com `inactive = people - labor_force` (dependentes/estudantes/aposentados
// que ja' estao fora da forca). O residual e' publicado, nunca escondido.
inline double level_identity_residual(
		const double assigned[kEducationLevels][kEducationLevels],
		const double people[kEducationLevels],
		const double labor_force_by_level[kEducationLevels],
		const double unemployed_by_level[kEducationLevels]) {
	double residual = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		const double p = safe_nonneg(people[level]);
		const double force = safe_nonneg(labor_force_by_level[level]);
		const double inactive = p - force;
		double employed = 0.0;
		for (int slot = 0; slot < kEducationLevels; ++slot) {
			employed += safe_nonneg(assigned[level][slot]);
		}
		residual += p - (employed + safe_nonneg(unemployed_by_level[level])
			+ inactive);
	}
	return std::isfinite(residual) ? residual : 0.0;
}

// Identidade da coorte/estrato (visao declarada):
//   people[s] = employed[s] + informal[s] + truly[s] + inactive[s].
inline double stratum_identity_residual(double people, double employed,
		double informal, double truly_unemployed, double inactive) {
	return safe_nonneg(people)
		- (safe_nonneg(employed) + safe_nonneg(informal)
			+ safe_nonneg(truly_unemployed) + safe_nonneg(inactive));
}

}  // namespace ogs::underemployment
