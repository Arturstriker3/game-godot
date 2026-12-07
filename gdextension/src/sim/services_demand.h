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

// ESCALA §13.10/§13.11 — re-ancora da cesta NAO-SERVICO (rework.basket_reanchor).
//
// Identidades fechadas do §13.10.3, sem constante calibrada:
//   C = F / t                              consumo total implicito
//   N = (1 - sigma) * C                    nao-servico (comida + aluguel + bens)
//   H = sigma * C = sigma/(1-sigma) * N    servico (a mesma formula do C-HH-H)
//   B = N - F = (1 - t - sigma)/t * F      cesta fora da comida (aluguel+bens)
//   G = max(0, B - aluguel)                alvo de bens/duráveis
// `budget` e' o que o orcamento do dia ainda pode pagar em bens+servico (a
// comida e o aluguel ja' foram reservados). Onde o alvo nao cabe, `C` e' capado
// em `F + aluguel + budget` e as duas shares caem JUNTAS (realizacao
// proporcional) — nunca se inventa renda. O resíduo (alvo - factivel) e' a
// carencia PUBLICADA; o resíduo de oferta aparece depois (realizado < factivel).
struct BasketAnchorPlan {
	bool valid = false;
	double food_share = 0.0;            // t (share_food_hfce)
	double service_share = 0.0;         // sigma (service share_total)
	double food_spend = 0.0;            // F
	double rent = 0.0;                  // aluguel do modelo de moradia
	double budget = 0.0;                // disposivel para bens+servico
	double consumption_target = 0.0;    // C = F/t
	double non_service_target = 0.0;    // N = (1-sigma)C
	double basket_target = 0.0;         // B = N - F (aluguel+bens)
	double goods_target = 0.0;          // G = max(0, B - aluguel)
	double service_target = 0.0;        // H = sigma*C
	double consumption_cap = 0.0;       // C_max = F + aluguel + budget
	double consumption_feasible = 0.0;  // min(C, C_max)
	double goods_feasible = 0.0;        // G sob o orcamento
	double service_feasible = 0.0;      // H sob o orcamento
	double shortfall_budget = 0.0;      // G - G_factivel (carencia de renda)
	bool budget_capped = false;
};

// Calcula o plano da re-ancora. Guardas do §13.10.3: t <= 0, t >= 1, F <= 0,
// sigma fora de [0,1), t+sigma >= 1, NaN/Inf ou budget negativo -> invalido
// (`no_data`), sem divisao e sem alterar o caminho legado.
inline BasketAnchorPlan basket_anchor(double food_spend, double rent,
		double service_share, double food_share, double budget) {
	BasketAnchorPlan plan;
	if (!std::isfinite(food_spend) || !std::isfinite(rent)
			|| !std::isfinite(service_share) || !std::isfinite(food_share)
			|| !std::isfinite(budget)) {
		return plan;
	}
	if (!(food_spend > 0.0) || rent < 0.0 || budget < 0.0
			|| !(food_share > 0.0) || !(food_share < 1.0)
			|| service_share < 0.0 || !(service_share < 1.0)
			|| food_share + service_share >= 1.0) {
		return plan;
	}
	const double consumption = food_spend / food_share;
	if (!std::isfinite(consumption) || !(consumption > 0.0)) {
		return plan;
	}
	const double non_service = (1.0 - service_share) * consumption;
	const double basket = non_service - food_spend;
	if (!std::isfinite(non_service) || !std::isfinite(basket)) {
		return plan;
	}
	const double goods = std::max(0.0, basket - rent);
	const double service = service_share * consumption;
	const double consumption_cap = food_spend + rent + budget;
	const double consumption_feasible = std::min(consumption,
		consumption_cap);
	const bool capped = consumption > consumption_cap;
	double goods_feasible = goods;
	double service_feasible = service;
	if (capped) {
		goods_feasible = std::max(0.0,
			(1.0 - service_share) * consumption_feasible
				- food_spend - rent);
		service_feasible = std::max(0.0,
			std::min(service_share * consumption_feasible,
				budget - goods_feasible));
	}
	plan.valid = true;
	plan.food_share = food_share;
	plan.service_share = service_share;
	plan.food_spend = food_spend;
	plan.rent = rent;
	plan.budget = budget;
	plan.consumption_target = consumption;
	plan.non_service_target = non_service;
	plan.basket_target = basket;
	plan.goods_target = goods;
	plan.service_target = service;
	plan.consumption_cap = consumption_cap;
	plan.consumption_feasible = consumption_feasible;
	plan.goods_feasible = goods_feasible;
	plan.service_feasible = service_feasible;
	plan.shortfall_budget = std::max(0.0, goods - goods_feasible);
	plan.budget_capped = capped;
	return plan;
}

// Water-filling deterministico: distribui `total` por `weight`, capado por
// `cap`; a sobra dos capados vai aos que tem folga. Mesma regra/ordem do
// water-filling do servico em consumption.cpp (D-ESC-33). `count` pequeno
// (faixas de renda); nada de iteracao sobre hash.
inline void water_fill(double total, const double* weight,
		const double* cap, int count, double* out) {
	for (int index = 0; index < count; ++index) {
		out[index] = 0.0;
	}
	if (!(total > 0.0) || !std::isfinite(total) || count <= 0) {
		return;
	}
	bool active[32] = {};
	if (count > 32) {
		count = 32;
	}
	double remaining = total;
	for (int index = 0; index < count; ++index) {
		active[index] = weight[index] > 0.0 && cap[index] > 0.0;
	}
	for (int pass = 0; pass <= count && remaining > 1e-12; ++pass) {
		double active_weight = 0.0;
		for (int index = 0; index < count; ++index) {
			if (active[index]) {
				active_weight += weight[index];
			}
		}
		if (!(active_weight > 0.0)) {
			break;
		}
		double assigned = 0.0;
		for (int index = 0; index < count; ++index) {
			if (!active[index]) {
				continue;
			}
			const double share = remaining * weight[index] / active_weight;
			const double allowed = std::max(0.0, cap[index] - out[index]);
			double take = std::min(share, allowed);
			if (!std::isfinite(take) || take < 0.0) {
				take = 0.0;
			}
			out[index] += take;
			assigned += take;
			if (out[index] >= cap[index] - 1e-12) {
				active[index] = false;
			}
		}
		if (!(assigned > 0.0)) {
			break;
		}
		remaining = std::max(0.0, remaining - assigned);
	}
}

}  // namespace ogs::services_demand
