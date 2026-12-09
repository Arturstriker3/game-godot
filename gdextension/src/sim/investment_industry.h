#pragma once
// FB b2 (rework.investment_endogenous + sub-chave `industry`) - investimento
// endogeno INDUSTRIAL.
//
// Funcoes PURAS do desenho (docs/economy/rework/FB2_desenho.md, D-FB2-01..15):
//   a) margem do livro por PLANTA e EMA de 30 d (D-FB2-02/03);
//   b) gatilho mensal margem >= 6% E unmet >= 8% (D-FB2-04);
//   c) gate de insumo local/importavel/downstream (D-FB2-12);
//   d) tamanho/orcamento na escala do bootstrap (D-FB2-05/06);
//   e) depreciacao 4%/2% com manutencao (D-FB2-07);
//   f) saida -5% por 6 meses -> encolhe 10%/mes (D-FB2-08);
//   g) ociosidade D-083 -> hibernacao (D-FB2-09).
//
// A integracao com o dia vive em `industry_investment.cpp`; aqui ficam apenas
// as regras testaveis sem Godot. Nenhum numero novo: as constantes estao em
// `sim_constants.h` e sao defaults declarados.
#include "investment_endogenous.h"
#include "sim_constants.h"
#include "sim_types.h"

#include <algorithm>
#include <cmath>

namespace ogs {
namespace investment_industry {

using investment_endogenous::Reject;

inline bool finite(double value) {
	return std::isfinite(value);
}

// D-FB2-01: investimento industrial = receita ou insumo declarado. Fazenda de
// cesta (primaria sem receita e sem insumo) fica fora do GATILHO, mas dentro
// da depreciacao/saida.
inline bool is_industrial(const Building& building) {
	return building.recipe >= 0 || building.input_product >= 0;
}

inline bool is_mine(const Building& building) {
	return building.recipe < 0 && building.input_product < 0;
}

// D-FB2-07: industria/equipamento 4%/ano; extracao/estrutura 2%/ano.
inline double depreciation_rate(const Building& building) {
	return is_industrial(building)
		? kIndustryInvestmentDepreciationEquipment
		: kIndustryInvestmentDepreciationStructure;
}

// k.9: capital_per_capacity degenerado (~1 nas refinarias semeadas) nao usa a
// formula de depreciacao/exit.
inline bool valid_capital_per_capacity(double capital_per_capacity) {
	return finite(capital_per_capacity)
		&& capital_per_capacity >= kIndustryInvestmentMinCapitalPerCapacity;
}

// Gatilho (b): os tres juntos. A ordem publica o primeiro gate que barra.
inline Reject entry_gate(double ema, int observations, double share_unmet,
		bool input_ok, bool downstream_ok) {
	if (observations < kIndustryInvestmentMinObs || !finite(ema)
			|| !finite(share_unmet)) {
		return Reject::kNoData;
	}
	if (!input_ok) {
		return Reject::kNoInput;
	}
	if (!downstream_ok) {
		return Reject::kNoDownstream;
	}
	if (share_unmet < kIndustryInvestmentUnmetShare) {
		return Reject::kUnmetLow;
	}
	if (ema < kIndustryInvestmentEntryMargin) {
		return Reject::kMarginLow;
	}
	return Reject::kNone;
}

// Gate de insumo (D-FB2-12): local OU importavel. O chamador resolve as duas
// pernas com o mercado/capacidade da cidade e publica o contador.
inline bool input_ok(bool local, bool importable) {
	return local || importable;
}

// D-FB2-09: ociosidade (workers=0 ou utilization=0) por 30 d.
inline bool idle_should_hibernate(int idle_days) {
	return idle_days >= kIndustryInvestmentIdleDays;
}

// D-FB2-07: manutencao mensal = metade da baixa; sem caixa o ativo decai 2x.
inline double maintenance_cost(double capacity, double capital_per_unit,
		double annual_rate) {
	if (!finite(capacity) || !finite(capital_per_unit)
			|| capacity <= 0.0 || capital_per_unit <= 0.0) {
		return 0.0;
	}
	return capacity * capital_per_unit * (annual_rate / 12.0)
		* std::clamp(kIndustryInvestmentMaintenanceShare, 0.0, 1.0);
}

// §2.1 (rework.plant_maintenance): accrual DIARIO do custo de manutencao.
// E' o mesmo valor mensal rateado por 365 (a taxa anual efetiva ja' inclui a
// share): a EMA de margem nao ve um pico mensal. Custo NAO monetario; o caixa
// continua sendo debitado no fechamento mensal (D-FB2-07). OFF nao chama.
inline double maintenance_accrual(double capacity, double capital_per_unit,
		double annual_rate) {
	if (!finite(capacity) || !finite(capital_per_unit)
			|| !finite(annual_rate) || capacity <= 0.0
			|| capital_per_unit <= 0.0) {
		return 0.0;
	}
	return capacity * capital_per_unit * (annual_rate / 365.0)
		* std::clamp(kIndustryInvestmentMaintenanceShare, 0.0, 1.0);
}

// §2.1 (rework.maintenance_efficiency): fator DIARIO 1,0 -> retencao da D-126
// no horizonte `mothball_days`. `unpaid_days` e' o contador proprio da
// manutencao (sobe 1/dia enquanto a ultima cobranca mensal nao foi paga e zera
// quando paga); `loss_days` continua sendo o gatilho de hibernacao/leilao.
inline double maintenance_efficiency_factor(int unpaid_days, int mothball_days,
		double retention) {
	if (unpaid_days <= 0) {
		return 1.0;
	}
	const double horizon = double(std::max(1, mothball_days));
	const double progress = std::clamp(double(unpaid_days) / horizon, 0.0, 1.0);
	const double keep = std::clamp(retention, 0.0, 1.0);
	return 1.0 - (1.0 - keep) * progress;
}

// D-FB2-08: encolhe 10%/mes. `jobs` cai na mesma proporcao; `workers` fica
// limitado a `jobs`. Devolve os trabalhadores liberados (pending_layoffs).
inline double shrink_building(Building& building, double rate =
		kIndustryInvestmentShrinkRate) {
	const double before = std::max(0.0, building.workers);
	const double shrink = std::clamp(rate, 0.0, 1.0);
	building.capacity = std::max(0.0, building.capacity * (1.0 - shrink));
	building.jobs = std::max(0.0, building.jobs * (1.0 - shrink));
	building.workers = std::min(std::max(0.0, building.workers),
		building.jobs);
	return std::max(0.0, before - building.workers);
}

inline bool should_close(double capacity, double capital_stock,
		double min_capacity) {
	return !finite(capacity) || !finite(capital_stock)
		|| capacity < min_capacity - 1e-9 || capital_stock <= 1e-9;
}

// QA t16 estendido ao setor industrial (D-FB2-15): o livro do dia nao pode
// pagar mais folha/opex/insumo do que a receita + o caixa disponivel. E'
// diagnostico (nao muda o mundo): a correcao da contabilidade e' decisao
// separada. NaN/inf nunca passam.
inline double book_headroom(double costs, double revenue, double cash) {
	return std::max(0.0, finite(revenue) ? revenue : 0.0)
		+ std::max(0.0, finite(cash) ? cash : 0.0)
		- std::max(0.0, finite(costs) ? costs : 0.0);
}

inline bool book_within_revenue_cash(double costs, double revenue,
		double cash) {
	return finite(costs) && finite(revenue) && finite(cash)
		&& book_headroom(costs, revenue, cash) >= -1e-9;
}

// Saldo de capital da planta para a depreciacao (inicializa no primeiro mes).
inline double capital_stock(double current, double capacity,
		double capital_per_capacity) {
	if (finite(current) && current > 0.0) {
		return current;
	}
	if (!finite(capacity) || !finite(capital_per_capacity)
			|| capacity <= 0.0 || capital_per_capacity <= 0.0) {
		return 0.0;
	}
	return capacity * capital_per_capacity;
}

} // namespace investment_industry
} // namespace ogs
