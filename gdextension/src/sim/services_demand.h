#pragma once
// R6b (rework.services_demand) — servicos por DEMANDA (atras de flag).
//
// Funcoes puras do canal de vagas de servico. Elas NAO tocam o WorldState: o
// `SimCore` chama estes helpers em `consumption.cpp` (envelope D1),
// `services.cpp` (V*, EMA, V_posted) e `labor.cpp` (legado/folha unica). Sem
// flag, nenhuma delas e' chamada e o mundo continua o de hoje.
//
// Decisoes aplicadas (docs/economy/rework/R6b_desenho.md, leva 2):
//   D1  envelope domestico = service_share por nivel Maslow x quintil, com as
//       constantes PROXY `kServicesShare*` de `sim_constants.h` e a inclinacao
//       declarada `kServicesShareSlope`. O agregado por quintil reproduz a
//       constante do grupo; comida/aluguel ficam fora (nao sao comprados como
//       servico no modelo).
//   D2  folha unica: `service_jobs_formal` = Sigma business.jobs; o publicado
//       `service_jobs` = formal + legado. No fecho da contabilidade o ON NAO
//       volta ao alvo residual (`accounting_jobs`, fix 4 do R6b).
//   D3  legado decai pela separacao natural do R5d e nao e' reposto.
//   D5  demanda total = familias + B2B + governo + exportacao.
//   D6  V_posted = min(V_ema, caixa / (w x kServiceCashBufferDays)).
//   D7  EMA por setor + legado + marcador no save (aditivo).
//
// Determinismo: ordem fixa (stratum -> nivel -> setor); nenhuma iteracao sobre
// hash. Nenhum numero de simulacao e' inventado aqui.

#include "sim_constants.h"

#include <algorithm>
#include <cmath>

namespace ogs::services_demand {

// Degraus do envelope (Maslow 2 = servicos basicos, 3 = conforto, 4 = luxo).
constexpr int kEnvelopeLevels = 3;
// Ordem fixa dos degraus do envelope no eixo `target`.
constexpr int kEnvelopeMaslowBase = 2;

// Fracao AGREGADA declarada do quintil (0 = 20% mais pobres, 4 = 20% mais
// ricos). O proxy ICP tem QUATRO grupos de renda (LIC/LMC/UMC/HIC); os cinco
// quintis sao mapeados em ordem crescente e o topo repete HIC — nenhum quinto
// valor e' inventado. Documentado no R6b_desenho.md §Implementacao.
inline double aggregate_share(int stratum) {
	switch (stratum) {
	case 0:
		return kServicesShareLic;
	case 1:
		return kServicesShareLmc;
	case 2:
		return kServicesShareUmc;
	default:
		return kServicesShareHic;
	}
}

// D1 — envelope domestico de UM quintil.
//
// `target[3]` e' o orcamento do quintil nos degraus 2..4 (o que
// `allocate_maslow` ja' calculou). `out[3]` recebe a fatia de SERVICO de cada
// degrau. A matriz por nivel e' derivada do agregado do quintil com inclinacao
// declarada `kServicesShareSlope` e offsets fixos {-1, 0, +2} em torno da media
// ponderada do proprio dia:
//
//   share_l = clamp(T + slope * (offset_l - media), 0, 1)
//   Sigma_l target_l * share_l = T * Sigma_l target_l   (antes do clamp)
//
// assim o gasto de servico compete com os bens no MESMO orcamento (nada de
// renda nova) e o agregado do quintil e' exatamente a constante do grupo.
inline void service_envelope(const double target[kEnvelopeLevels],
		int stratum, double out[kEnvelopeLevels]) {
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		out[level] = 0.0;
	}
	double clamped[kEnvelopeLevels];
	double total = 0.0;
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		clamped[level] = std::max(0.0, target[level]);
		total += clamped[level];
	}
	if (!(total > 0.0) || !std::isfinite(total)) {
		return;
	}
	const double offsets[kEnvelopeLevels] = {-1.0, 0.0, 2.0};
	double mean = 0.0;
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		mean += clamped[level] / total * offsets[level];
	}
	const double aggregate = aggregate_share(stratum);
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		const double share = std::clamp(aggregate
			+ kServicesShareSlope * (offsets[level] - mean), 0.0, 1.0);
		out[level] = share * clamped[level];
	}
}

// (b) V* = demanda em unidades x trabalhadores por unidade. Setor sem
// produtividade valida (jobs_per_unit <= 0) nao gera vaga; demanda zero ou
// negativa devolve 0 (nunca vaga negativa).
inline double jobs_for_demand(double demand_units, double jobs_per_unit) {
	if (!(demand_units > 0.0) || !(jobs_per_unit > 0.0)
			|| !std::isfinite(demand_units) || !std::isfinite(jobs_per_unit)) {
		return 0.0;
	}
	return demand_units * jobs_per_unit;
}

// EMA declarada (1/30 por dia pelo chamador). `alpha` fora de [0,1] e' preso;
// valor invalido cai no alvo (nada de NaN no save).
inline double ema_step(double current, double target, double alpha) {
	if (!std::isfinite(current)) {
		current = 0.0;
	}
	if (!std::isfinite(target)) {
		target = current;
	}
	alpha = std::clamp(alpha, 0.0, 1.0);
	return current + (target - current) * alpha;
}

// D6 — teto de caixa da vaga postada: sem caixa nao ha vaga; salario invalido
// (<= 0) nao cobra nada, entao o teto e' o proprio V_ema. O caixa disponivel
// ja' exclui credito novo (e' `service_liquidity()`).
inline double posted_cap(double cash, double v_ema, double wage,
		double buffer_days) {
	if (!(cash > 0.0) || !(v_ema > 0.0) || !std::isfinite(cash)) {
		return 0.0;
	}
	if (!(wage > 0.0) || !(buffer_days > 0.0)) {
		return v_ema;
	}
	return std::min(v_ema, cash / (wage * buffer_days));
}

// D2 — folha publicada: exatamente formal + legado (o legado ja' vem decaido
// por `legacy_after_separation`). Nenhum reajuste residual entra aqui.
inline double published_jobs(double formal, double legacy) {
	return formal + legacy;
}

// D2/fix 4 — fecho da contabilidade (`phase_accounting`). Com ON o publicado
// e' a folha unica e NAO e' puxado de volta para `service_supply` (o defeito
// media +0,14M..+6,42M por nacao no 90 d). Com OFF o ajuste residual de sempre
// fica intocado: 10% do gap por dia (`kServiceAdjust`).
inline double accounting_jobs(bool services_demand_on, double current,
		double formal, double legacy, double service_supply,
		double adjust) {
	if (services_demand_on) {
		return published_jobs(formal, legacy);
	}
	return current + (service_supply - current) * adjust;
}

// D3 — separacao natural do legado (taxa DIARIA; `kSeparationRateMonth/30` no
// chamador). Monotonico nao-crescente e nunca negativo.
inline double legacy_after_separation(double legacy, double separation_day) {
	if (!(legacy > 0.0) || !std::isfinite(legacy)) {
		return 0.0;
	}
	const double rate = std::clamp(separation_day, 0.0, 1.0);
	return std::max(0.0, legacy * (1.0 - rate));
}

// D2/C1 — folha unica: paga o que o caixa cobre; o resto e' atraso (passivo,
// nunca moeda nova). `paid <= cash` e `paid + arrears == bill` por construcao.
inline double payroll_paid(double bill, double cash) {
	return std::min(std::max(0.0, bill), std::max(0.0, cash));
}

}  // namespace ogs::services_demand
