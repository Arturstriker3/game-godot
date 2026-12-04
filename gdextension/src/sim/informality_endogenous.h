#pragma once
// R6c (rework.informality_endogenous) - informalidade endogena ATRAS DE FLAG.
//
// Funcoes PURAS do canal de absorcao informal. Elas NAO tocam o WorldState: o
// `SimCore` chama estes helpers em `informality.cpp` (conversao, rampa,
// formalizacao e agregados) e em `strata.cpp` (fator de renda informal). Sem a
// flag, nenhuma delas e' chamada e o mundo continua o de hoje.
//
// Decisoes aplicadas (docs/economy/rework/R6c_desenho.md, leva 2):
//   D1  rampa de 12 meses para o estoque inicial + curva para o fluxo novo;
//   D2  curva central d0 = 3, slope = 0,04/mes, hmax = 0,40 (calibravel, mas
//       NUNCA calibrada contra o ILO; as variantes sao so' medidas);
//   D3  kInformalWagePenalty = 0,75 mantido (renormalizacao da folha);
//   D4  funding existente: renormalizacao da folha + D1 como demanda do
//       servico informal (D1 sozinho NAO paga a massa informal);
//   D5  ILO mantido em u(1-inf)/L, com o estoque explicito publicado para
//       auditoria. `informal_share` tem DUAS leituras declaradas:
//         - R5d: fracao do desemprego absorvido (usada pela metrica ILO);
//         - B7:  fracao da forca de trabalho (publicada para o canal de
//                servicos/renda; derivada de `informal_stock / forca`);
//   D6  `kFormalizationDemand` no driver de formalizacao + pendulo mantido.
//
// Determinismo: ordem fixa (estrato -> faixa); nenhuma iteracao sobre hash.

#include "sim_constants.h"

#include <algorithm>
#include <cmath>

namespace ogs::informality_endogenous {

// Faixas de duracao do fluxo novo (meses sem vaga formal): {0-3, 3-6, 6-12,
// 12+}. O representante de cada faixa e' o PONTO MEDIO da faixa; a conversao
// mensal de uma faixa e' `h(representante)` (taxa mensal).
constexpr int kDurationBins = 4;
constexpr double kBinMidpoint[kDurationBins] = {1.5, 4.5, 9.0, 18.0};

// h(d) = 0 se d < d0; min(hmax, slope * (d - d0)) caso contrario. d em meses.
// Negativo/NaN devolve 0 (borda explicita; nada de hazard negativo).
inline double hazard(double d, double delay_months = kInformalHazardDelayMonths,
		double slope = kInformalHazardSlope, double hmax = kInformalHazardMax) {
	if (!std::isfinite(d) || !std::isfinite(delay_months)
			|| !std::isfinite(slope) || !std::isfinite(hmax)) {
		return 0.0;
	}
	if (d < delay_months) {
		return 0.0;
	}
	return std::clamp(slope * (d - delay_months), 0.0, std::max(0.0, hmax));
}

// Taxa mensal de uma faixa: h no ponto medio. Central: {0; 0,06; 0,24; 0,40}.
inline double bin_hazard(int bin, double delay_months = kInformalHazardDelayMonths,
		double slope = kInformalHazardSlope, double hmax = kInformalHazardMax) {
	if (bin < 0 || bin >= kDurationBins) {
		return 0.0;
	}
	return hazard(kBinMidpoint[bin], delay_months, slope, hmax);
}

// Converte uma faixa e ENVELHECE as faixas (converte no d atual, depois anda
// uma faixa; a 12+ acumula). Devolve as pessoas convertidas. A ordem e'
// declarada: conversao -> envelhecimento -> entrada do fluxo novo (bin 0).
inline double convert_and_age(double bins[kDurationBins],
		double delay_months = kInformalHazardDelayMonths,
		double slope = kInformalHazardSlope, double hmax = kInformalHazardMax) {
	if (bins == nullptr) {
		return 0.0;
	}
	double converted = 0.0;
	for (int bin = 0; bin < kDurationBins; ++bin) {
		const double value = std::max(0.0, std::isfinite(bins[bin]) ? bins[bin] : 0.0);
		const double rate = bin_hazard(bin, delay_months, slope, hmax);
		const double moved = value * rate;
		bins[bin] = std::max(0.0, value - moved);
		converted += moved;
	}
	// Envelhecimento na ordem fixa (nao usar laco crescente: bin[i] leria o
	// valor novo de bin[i-1]).
	bins[3] += bins[2];
	bins[2] = bins[1];
	bins[1] = bins[0];
	bins[0] = 0.0;
	return converted;
}

// Rampa do estoque inicial: 1/ramp_months_left do pool corrente por mes. Ao
// fim dos 12 meses o pool chega a 0; hires reduzem o pool e a rampa acompanha
// (nunca converte mais gente do que existe).
inline double ramp_conversion(double pool, int months_left) {
	if (!(pool > 0.0) || !std::isfinite(pool) || months_left <= 0) {
		return 0.0;
	}
	return pool / double(months_left);
}

// Sinal de demanda formal (D-R6c-6): V_posted / V*, preso em [0,1]. Sem alvo
// (V* <= 0) o sinal e' 0 (ausencia explicita, nao demanda inventada).
inline double formalization_demand_signal(double posted, double star) {
	if (!(star > 0.0) || !std::isfinite(posted) || !std::isfinite(star)) {
		return 0.0;
	}
	return std::clamp(posted / star, 0.0, 1.0);
}

// Fator de renda informal do quintil: (1 - share) + share * penalty * crisis.
// A folha total NAO muda; o chamador renormaliza os pesos.
inline double informal_wage_factor(double informal_share, double penalty,
		double crisis_factor) {
	const double share = std::clamp(
		std::isfinite(informal_share) ? informal_share : 0.0, 0.0, 1.0);
	const double penalty_safe = std::isfinite(penalty) ? penalty : 0.0;
	const double crisis = std::clamp(
		std::isfinite(crisis_factor) ? crisis_factor : 1.0, 0.0, 1.0);
	return (1.0 - share) + share * penalty_safe * crisis;
}

// R5d/B7: as DUAS leituras do mesmo estoque. `share_unemployed` e' a fracao do
// desemprego absorvido (ILO); `share_force` e' a fracao da forca de trabalho
// (publicacao B7). Ambas presas em [0,1]; denominador invalido = 0.
inline double share_of_pool(double people, double pool) {
	if (!(pool > 0.0) || !std::isfinite(people) || !std::isfinite(pool)) {
		return 0.0;
	}
	return std::clamp(people / pool, 0.0, 1.0);
}

}  // namespace ogs::informality_endogenous
