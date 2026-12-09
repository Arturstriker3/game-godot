#pragma once
// FB b1 (rework.investment_endogenous) - investimento endogeno em SERVICOS.
//
// Funcoes PURAS do circuito do desenho (docs/economy/rework/FB_desenho.md,
// D-FB-01..16). A integracao com o dia vive em `services.cpp`/`sim_core.cpp`;
// aqui ficam somente as regras testaveis sem Godot nem mundo:
//   a) margem do livro e EMA de 30 d (D-FB-01/02);
//   b) gatilho (margem >= kServiceInvestmentEntryMargin E unmet >=
//      kServiceInvestmentUnmetShare) e sanidade de s_L (D-FB-04/08);
//   c) tamanho do projeto e orcamento mensal (D-FB-03/05);
//   d) funding em ordem, sem dinheiro novo (D-FB-06);
//   e) depreciacao com piso (D-FB-07) e saida gradual (D-FB-09).
//
// Nenhum numero novo de simulacao: os limiares sao as constantes declaradas
// em `sim_constants.h` (defaults de balanceamento, nao dado observado).
#include "sim_constants.h"
#include "sim_types.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ogs {
namespace investment_endogenous {

enum class Reject : int {
	kNone = 0,
	kNoData = 1,
	kUnmetLow = 2,
	kMarginLow = 3,
	kAffordableLow = 4,
	kNoLand = 5,
	kDailyCap = 6,
	kSectorCap = 7,
	kQueueFull = 8,
	kBudgetLow = 9,
	// FB b2 (industria): gates da cadeia de insumo e ociosidade D-083.
	kNoInput = 10,
	kNoImport = 11,
	kNoDownstream = 12,
	kIdleHibernate = 13,
};

inline bool finite(double value) {
	return std::isfinite(value);
}

// Margem do dia: (receita - folha - insumo - servico) / max(receita, eps).
// Receita <= eps ou termo nao finito devolve NaN: o chamador NAO atualiza a
// EMA (D-FB-02/borda 2) e mantem o ultimo valor valido.
inline double margin_sample(double revenue, double wages, double input_cost,
		double service_cost, double maintenance_cost = 0.0) {
	if (!finite(revenue) || revenue <= 1e-9) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	const double costs = wages + input_cost + service_cost
		+ std::max(0.0, finite(maintenance_cost) ? maintenance_cost : 0.0);
	if (!finite(costs) || costs < 0.0) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	return (revenue - costs) / std::max(revenue, 1e-9);
}

inline double ema_step(double current, double sample, double alpha =
		kServiceInvestmentEmaAlpha) {
	if (!finite(sample)) {
		return finite(current) ? current : 0.0;
	}
	if (!finite(current)) {
		return sample;
	}
	const double a = std::clamp(alpha, 0.0, 1.0);
	return current + a * (sample - current);
}

inline double unmet_share(double unmet, double demand) {
	if (!finite(unmet) || !finite(demand) || demand <= 1e-9) {
		return 0.0;
	}
	return std::clamp(unmet / demand, 0.0, 1.0);
}

// s_L = folha / receita (participacao do trabalho). Fora da banda o setor e'
// `no_data` (D-FB-08: evita `maintenance_repair` com margem de 60-90%).
inline double labor_share(double wages, double revenue) {
	if (!finite(wages) || !finite(revenue) || revenue <= 1e-9) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	return wages / revenue;
}

inline bool labor_share_ok(double s_l) {
	return finite(s_l)
		&& s_l >= kServiceInvestmentLaborShareMin
		&& s_l <= kServiceInvestmentLaborShareMax;
}

// Primeiro gate que barra o setor, na ordem declarada do desenho:
// dados -> teto por setor -> unmet -> margem -> (orcamento/solo/caixa sao
// checados pelo chamador, que tem cidade e fila).
inline Reject entry_gate(double ema, int observations, double share_unmet,
		double revenue, double s_l, int active_businesses) {
	if (observations < kServiceInvestmentMinObs || !finite(ema)
			|| !finite(revenue) || revenue <= 1e-9
			|| !labor_share_ok(s_l)) {
		return Reject::kNoData;
	}
	if (active_businesses >= kServiceMaxPerSector) {
		return Reject::kSectorCap;
	}
	if (share_unmet < kServiceInvestmentUnmetShare) {
		return Reject::kUnmetLow;
	}
	if (ema < kServiceInvestmentEntryMargin) {
		return Reject::kMarginLow;
	}
	return Reject::kNone;
}

// D-FB-05: mesmo tamanho de hoje, com piso e teto de financiabilidade.
inline double project_capacity(double unmet, double min_capacity,
		double affordable) {
	if (!finite(unmet) || !finite(min_capacity) || !finite(affordable)
			|| min_capacity <= 0.0 || affordable < min_capacity) {
		return 0.0;
	}
	return std::max(min_capacity, std::min(unmet * 1.25, affordable));
}

// D-FB-03: orcamento mensal de projetos = retencao x lucro positivo do mes.
inline double monthly_budget(double profit_month, double retention =
		kServiceInvestmentRetention) {
	if (!finite(profit_month) || profit_month <= 0.0) {
		return 0.0;
	}
	return std::max(0.0, profit_month) * std::clamp(retention, 0.0, 1.0);
}

// D-FB-06: ordem declarada do funding. O credito e' o resto que falta; o
// chamador so' o obtem se o banco existir e tiver capacidade. A soma e'
// exatamente o capital quando as fontes cobrem (nunca inventa dinheiro).
struct FundingPlan {
	double cash = 0.0;
	double savings = 0.0;
	double credit = 0.0;
	double total() const { return cash + savings + credit; }
};

inline FundingPlan plan_funding(double capital, double cash_available,
		double savings_surplus) {
	FundingPlan plan;
	if (!finite(capital) || capital <= 0.0) {
		return plan;
	}
	plan.cash = std::clamp(std::min(capital,
		std::max(0.0, finite(cash_available) ? cash_available : 0.0)),
		0.0, capital);
	const double after_cash = std::max(0.0, capital - plan.cash);
	plan.savings = std::clamp(std::min(after_cash,
		std::max(0.0, finite(savings_surplus) ? savings_surplus : 0.0)),
		0.0, after_cash);
	plan.credit = std::clamp(capital - plan.cash - plan.savings,
		0.0, capital);
	return plan;
}

// Custo de manutencao mensal declarado: metade da depreciacao e' manutencao
// paga; a outra metade e' baixa contabil (D-FB-07).
inline double maintenance_cost(double capacity, double capital_per_unit,
		double annual_rate = kServiceInvestmentDepreciationService,
		double maintenance_share = kServiceInvestmentMaintenanceShare) {
	if (!finite(capacity) || !finite(capital_per_unit)
			|| capacity <= 0.0 || capital_per_unit <= 0.0) {
		return 0.0;
	}
	return capacity * capital_per_unit * (annual_rate / 12.0)
		* std::clamp(maintenance_share, 0.0, 1.0);
}

struct Depreciation {
	double capacity = 0.0;
	double capital_left = 0.0;
	double writeoff = 0.0;
};

// Baixa mensal. Com manutencao paga a taxa e' a declarada; sem caixa, o
// ativo decai 2x (transparencia: e' perda de ativo, nao dinheiro criado).
// Capacidade em operacao nunca cai abaixo de `min_capacity` por depreciacao;
// abaixo dele apenas a regra de saida (shrink) leva o negocio a fechar.
inline Depreciation depreciate(double capacity, double capital_left,
		double annual_rate, double min_capacity, bool maintenance_paid) {
	Depreciation out;
	out.capacity = std::max(0.0, finite(capacity) ? capacity : 0.0);
	out.capital_left = std::max(0.0, finite(capital_left) ? capital_left : 0.0);
	const double rate = std::max(0.0, finite(annual_rate) ? annual_rate : 0.0)
		/ 12.0 * (maintenance_paid ? 1.0 : 2.0);
	out.writeoff = out.capital_left * rate;
	out.capital_left = std::max(0.0, out.capital_left - out.writeoff);
	out.capacity = out.capacity * (1.0 - rate);
	if (out.capacity > 0.0 && out.capacity < min_capacity
			&& capacity >= min_capacity) {
		out.capacity = std::max(0.0, min_capacity);
	}
	return out;
}

// Saida gradual D-FB-09: 6 meses de margem < -5% marcam o setor; depois
// encolhe 10%/mes. `should_close` so' decide QUANDO; o C6/`service_close`
// decide o COMO e a divida segue com o tomador (nunca some aqui).
inline bool should_shrink(int consecutive_loss_months) {
	return consecutive_loss_months >= kServiceInvestmentShrinkMonths;
}

inline bool should_close(double capacity, double capital_left,
		double min_capacity) {
	return !finite(capacity) || !finite(capital_left)
		|| capacity < min_capacity - 1e-9 || capital_left <= 1e-9;
}

// Ressalva QA t16 (assert obrigatorio, D-FB-13): a folha paga no dia de
// servicos nao pode exceder a receita do dia anterior + o caixa disponivel.
// O numero e' diagnostico e NAO muda o mundo; a correcao da contabilidade
// (salario publicado x livro) e' decisao separada.
inline double wage_headroom(double bill, double revenue, double cash) {
	return std::max(0.0, finite(revenue) ? revenue : 0.0)
		+ std::max(0.0, finite(cash) ? cash : 0.0)
		- std::max(0.0, finite(bill) ? bill : 0.0);
}

inline bool wage_within_revenue_cash(double bill, double revenue,
		double cash) {
	return finite(bill) && finite(revenue) && finite(cash)
		&& wage_headroom(bill, revenue, cash) >= -1e-9;
}

// Encolhe o negocio e devolve os trabalhadores liberados (para o
// `pending_layoffs` da D-126). `jobs` cai na mesma proporcao; nunca aumenta.
inline double shrink_business(ServiceBusiness& business, double rate =
		kServiceInvestmentShrinkRate) {
	const double before = std::max(0.0, business.workers);
	const double shrink = std::clamp(rate, 0.0, 1.0);
	business.capacity = std::max(0.0, business.capacity * (1.0 - shrink));
	business.jobs = std::max(0.0, business.jobs * (1.0 - shrink));
	business.workers = std::min(std::max(0.0, business.workers),
		business.jobs);
	return std::max(0.0, before - business.workers);
}

// Rateia os liberados pela mistura de escolaridade do setor (mesma regra da
// D-126 em `labor.cpp`).
inline void add_layoffs(Pop& pop, double workers,
		const double education_mix[kEducationLevels]) {
	if (!finite(workers) || workers <= 0.0 || education_mix == nullptr) {
		return;
	}
	double mix_total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		mix_total += std::max(0.0, education_mix[level]);
	}
	if (mix_total <= 1e-12) {
		return;
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.pending_layoffs[level] += workers
			* std::max(0.0, education_mix[level]) / mix_total;
	}
}

// Fecha o negocio SEM tocar em divida: `firm_debt`/claims continuam com o
// tomador e o C6 resolve. Usado pelo teste de borda e pela saida.
inline void mark_closed(ServiceBusiness& business) {
	business.bankrupt = true;
	business.capital_left = 0.0;
}

inline int funding_source(const FundingPlan& plan) {
	const bool cash = plan.cash > 1e-9;
	const bool savings = plan.savings > 1e-9;
	const bool credit = plan.credit > 1e-9;
	const int sources = static_cast<int>(cash) + static_cast<int>(savings)
		+ static_cast<int>(credit);
	if (sources == 0) {
		return ServiceCapexProject::kFundingNone;
	}
	if (sources > 1) {
		return ServiceCapexProject::kFundingMixed;
	}
	if (cash) {
		return ServiceCapexProject::kFundingCash;
	}
	if (savings) {
		return ServiceCapexProject::kFundingSavings;
	}
	return ServiceCapexProject::kFundingCredit;
}

} // namespace investment_endogenous
} // namespace ogs
