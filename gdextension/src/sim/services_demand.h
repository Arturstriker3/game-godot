#pragma once
// R6b (rework.services_demand) — servicos por DEMANDA (atras de flag).
//
// Funcoes puras do canal de vagas de servico. Elas NAO tocam o WorldState: o
// `SimCore` chama estes helpers em `consumption.cpp` (envelope D1),
// `services.cpp` (V*, EMA, V_posted) e `labor.cpp` (legado/folha unica). Sem
// flag, nenhuma delas e' chamada e o mundo continua o de hoje.
//
// Decisoes aplicadas (docs/economy/rework/R6b_desenho.md, leva 2):
//   D1  envelope domestico = service_share por nivel Maslow x nacao. O
//       `share_total` do ICP 2021 (service_consumption_shares.json) e' a
//       PARTICIPACAO de servicos no consumo da nacao; o agregado por nivel e'
//       renormalizado para bater exatamente esse share. Nacao SEM dado cai no
//       fallback declarado do grupo de renda (`kServicesShare*`, mediana ICP
//       2021 do grupo) e a inclinacao `kServicesShareSlope` mantem a
//       distribuicao basico < conforto < luxo; comida/aluguel ficam fora (nao
//       sao comprados como servico no modelo).
//   D2  folha unica: `service_jobs_formal` = Sigma business.jobs +
//       Sigma aggregate.jobs (a cauda migrada da D-MEM); o publicado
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
#include <string>

namespace ogs::services_demand {

// Degraus do envelope (Maslow 2 = servicos basicos, 3 = conforto, 4 = luxo).
constexpr int kEnvelopeLevels = 3;
// Ordem fixa dos degraus do envelope no eixo `target`.
constexpr int kEnvelopeMaslowBase = 2;

// Fracao AGREGADA de fallback por GRUPO de renda (nação sem `share_total` no
// ICP 2021). Os valores sao a mediana ICP do grupo (sim_constants.h); nao ha
// mapeamento por quintil: o share e' da NACAO, nao do quintil. Grupo
// desconhecido/INX usa a mediana geral do ICP (kServicesShareInx).
inline double fallback_share(const std::string& income_group) {
	if (income_group == "LIC") {
		return kServicesShareLic;
	}
	if (income_group == "LMC") {
		return kServicesShareLmc;
	}
	if (income_group == "UMC") {
		return kServicesShareUmc;
	}
	if (income_group == "HIC") {
		return kServicesShareHic;
	}
	return kServicesShareInx;
}

// D1 — envelope domestico de UM quintil da nacao.
//
// `target[3]` e' o orcamento do quintil nos degraus 2..4 (o que
// `allocate_maslow` ja' calculou). `aggregate` e' a participacao de servicos
// no consumo da NACAO (dado ICP `share_total` ou fallback do grupo), em 0..1.
// `out[3]` recebe a fatia de SERVICO de cada degrau.
//
// A matriz por nivel e' derivada do agregado com inclinacao declarada
// `kServicesShareSlope` e offsets fixos {-1, 0, +2} em torno da media
// ponderada do proprio dia:
//
//   raw_l   = aggregate + slope * (offset_l - media)
//   alpha   = maior fator em [0,1] que mantem aggregate + alpha*dev_l em [0,1]
//   share_l = aggregate + alpha * dev_l
//   money_l = share_l * target_l
//
// Como Sigma_l dev_l * target_l = 0, Sigma_l share_l * target_l continua
// exatamente `aggregate` * Sigma_l target_l mesmo quando o clamp seria
// necessario (a inclinacao e' comprimida, nao a soma). O gasto de servico
// compete com os bens no MESMO orcamento (nada de renda nova) e o agregado da
// nacao bate o share do dado.
inline void service_envelope(const double target[kEnvelopeLevels],
		double aggregate, double out[kEnvelopeLevels]) {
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
	const double share = std::isfinite(aggregate)
		? std::clamp(aggregate, 0.0, 1.0) : 0.0;
	const double offsets[kEnvelopeLevels] = {-1.0, 0.0, 2.0};
	double mean = 0.0;
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		mean += clamped[level] / total * offsets[level];
	}
	double deviation[kEnvelopeLevels];
	double slope_factor = 1.0;
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		deviation[level] = kServicesShareSlope * (offsets[level] - mean);
		if (deviation[level] > 0.0) {
			slope_factor = std::min(slope_factor,
				(1.0 - share) / deviation[level]);
		} else if (deviation[level] < 0.0) {
			slope_factor = std::min(slope_factor,
				share / -deviation[level]);
		}
	}
	slope_factor = std::clamp(slope_factor, 0.0, 1.0);
	for (int level = 0; level < kEnvelopeLevels; ++level) {
		out[level] = (share + slope_factor * deviation[level])
			* clamped[level];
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

// C-HH-H (sustentacao leva B) — TOTAL de servico do dia a partir do CONSUMO.
//
// O envelope acima entrega a fatia de servico de um ORCAMENTO (os degraus
// 2..4 do Maslow). O contrato do consumo, porem, e' a PARTICIPACAO de servico
// no CONSUMO TOTAL (comida + aluguel + bens + servico): com `aggregate` = sigma
// do dado, S/(S + nao_servico) == sigma => S = sigma/(1-sigma) * nao_servico.
// Isso e' a definicao de share, nao uma constante nova. O servico e' ADDITIVO
// aos bens (nao sai da cesta de bens); a comida e o aluguel continuam pagos
// primeiro. `budget_room` e' o que o orcamento do dia ainda pode pagar em
// bens+servico (renda acima do piso de comida/poupanca-alvo): o total nunca
// passa dele, entao sem renda sobrando a fatia realizada fica abaixo de sigma
// em vez de inventar gasto. `aggregate >= 1` nao tem solucao com piso de
// comida; vale o `budget_room`.
inline double service_total_for_consumption(double non_service,
		double budget_room, double aggregate) {
	if (!(budget_room > 0.0) || !std::isfinite(budget_room)) {
		return 0.0;
	}
	const double share = std::isfinite(aggregate)
		? std::clamp(aggregate, 0.0, 1.0) : 0.0;
	if (!(non_service > 0.0) || !std::isfinite(non_service) || share <= 0.0) {
		return 0.0;
	}
	if (share >= 1.0) {
		return budget_room;
	}
	const double desired = share / (1.0 - share) * non_service;
	if (!std::isfinite(desired) || !(desired > 0.0)) {
		return 0.0;
	}
	return std::min(desired, budget_room);
}

// D2 — folha publicada: exatamente formal + legado + informal (o legado ja'
// vem decaido por `legacy_after_separation`). ESCALA §15.6-A: o pool informal
// semeado (`service_jobs_informal`) e' EMPREGO pago, nao uma segunda contagem
// de vagas; exclui-lo do estoque tirava a folha de quem o ocupa (bug do C3).
// Nenhum reajuste residual entra aqui.
inline double published_jobs(double formal, double legacy,
		double informal = 0.0) {
	return formal + legacy + std::max(0.0, informal);
}

// D2/fix 4 — fecho da contabilidade (`phase_accounting`). Com ON o publicado
// e' a folha unica e NAO e' puxado de volta para `service_supply` (o defeito
// media +0,14M..+6,42M por nacao no 90 d). Com OFF o ajuste residual de sempre
// fica intocado: 10% do gap por dia (`kServiceAdjust`).
inline double accounting_jobs(bool services_demand_on, double current,
		double formal, double legacy, double service_supply,
		double adjust, double informal = 0.0) {
	if (services_demand_on) {
		return published_jobs(formal, legacy, informal);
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
