#pragma once
// ESCALA leva 4 (D-ESC-11/12/18) — algebra PURA do dia 0 realista.
//
// O seed do mundo novo (atras de `rework.day0_realistic`) e' um ponto fixo
// contabil. Este header isola as contas do contrato (sem WorldState, sem
// godot-cpp) para o teste C++ provar:
//   E0 = L x (1 - u_ILO)      (D-ESC-11: shares ILO sao shares do EMPREGO)
//   S  = s x E0; I = i x E0; A = a x E0
//   informal_service = S x informal_share   (D-ESC-18: alocacao declarada)
//   formal = S - informal_service
//   P  = formal x w_s         (folha FORMAL; o pool informal e' medido a parte)
//   S x w_s                   (teto total; base da folha que o tick paga)
//   R  = (S x w_s) / h; H = phi x R
//   C  = max(H / sigma, H + comida + aluguel + bens) <= Y
//   firmas = formal / jobs_per_firm
//   W  = S x w_s (um dia de folha na MESMA base que o tick paga)
// Nenhum numero de nacao mora aqui: L, shares, u e w_s chegam do dado/boot.
// O `seed_day0_realistic` (SimCore) so' aplica o plano as cidades, rateando
// pela forca de trabalho e conservando o dinheiro.

#include <algorithm>
#include <cmath>
#include <string>

namespace ogs::day0_realistic {

// D-ESC-13: calibracao declarada do ponto fixo. h no topo da faixa medida
// (0,48-0,69) e phi no piso da banda (0,45-0,55); o preco do servico NAO muda.
constexpr double kSeedPayrollShare = 0.69;       // h = folha / receita
constexpr double kSeedHouseholdShare = 0.45;     // phi = familias / receita
// D-ESC-16: jobs_per_firm alvo do catalogo (media ponderada 28,5).
constexpr double kJobsPerFirm = 28.5;
constexpr double kEps = 1e-12;

struct Inputs {
	// R5d: forca de trabalho da nacao (soma das cidades).
	double labor_force = 0.0;
	// labor_market_2026.json: taxa ILO (fracao 0..1).
	double unemployment_rate = 0.0;
	// sector_employment_2026.json: shares fechados do emprego (0..1).
	double agriculture_share = 0.0;
	double industry_share = 0.0;
	double services_share = 0.0;
	// informality.json / B7: taxa de informalidade vigente (0..1).
	double informal_share = 0.0;
	// D-ESC-12: salario convergido do estrato (XGS/dia por posto).
	double service_wage = 0.0;
	// ICP 2021: servico / consumo. Sem dado, 1,0 (envelope = H).
	double sigma = 1.0;
	// Piso do consumo (XGS/dia): comida + aluguel + bens ja medidos no mundo.
	double food_spend = 0.0;
	double rent_spend = 0.0;
	double goods_spend = 0.0;
	// Demais componentes da renda do dia 0 (teto do doc §11.2).
	double capital_income = 0.0;
	double external_income = 0.0;
	// Caixa do setor de servicos ANTES do capital de giro.
	double service_cash = 0.0;
};

struct Plan {
	bool valid = false;
	std::string error;
	// Emprego ILO (pessoas).
	double employed_ilo = 0.0;
	double service_jobs = 0.0;
	double industry_jobs = 0.0;
	double agriculture_jobs = 0.0;
	// Split informal (D-ESC-18). `service_jobs` = formal + informal.
	double informal_service_jobs = 0.0;
	double formal_service_jobs = 0.0;
	double informal_payroll = 0.0;
	// Contabilidade do servico (XGS/dia).
	double payroll = 0.0;          // folha FORMAL (o que o setor paga)
	double total_payroll = 0.0;    // S x w_s (teto do doc, formal+informal)
	double revenue = 0.0;
	double household_spend = 0.0;
	double consumption = 0.0;
	double income = 0.0;
	// Estoque de firmas e capital de giro (D-ESC-16/D-ESC-14).
	double firms = 0.0;
	double working_capital = 0.0;
	double working_capital_transfer = 0.0;
};

// Envelope C = max(H/sigma, H + piso) com sigma do ICP. Separado do ponto fixo
// para o teste cobrir sigma explicito e o seed usar o dado quando carregado.
inline double consumption_floor(double household_spend, double sigma,
		double food_spend, double rent_spend, double goods_spend) {
	const double envelope = (std::isfinite(sigma) && sigma > kEps)
		? household_spend / sigma : household_spend;
	const double basket = household_spend + std::max(0.0, food_spend)
		+ std::max(0.0, rent_spend) + std::max(0.0, goods_spend);
	return std::max(envelope, basket);
}

struct PlanResult {
	Plan plan;
	double consumption = 0.0;
};

// Ponto fixo. `max_firms` e' o teto representativo de engenharia (0 = sem
// teto); `firms` continua sendo a razao alvo e o seed agrega os postos quando
// o teto morde, preservando formal_jobs.
inline Plan plan(const Inputs& in, double jobs_per_firm = kJobsPerFirm,
		double max_firms = 0.0) {
	Plan out;
	if (!std::isfinite(in.labor_force) || in.labor_force <= kEps) {
		out.error = "labor_force invalida";
		return out;
	}
	if (!std::isfinite(in.unemployment_rate)
			|| in.unemployment_rate < 0.0 || in.unemployment_rate >= 1.0) {
		out.error = "unemployment_rate invalida";
		return out;
	}
	const double shares = in.agriculture_share + in.industry_share
		+ in.services_share;
	if (!std::isfinite(shares) || std::fabs(shares - 1.0) > 1e-4) {
		out.error = "shares setoriais nao fecham em 1";
		return out;
	}
	if (!std::isfinite(in.service_wage) || in.service_wage <= kEps) {
		out.error = "service_wage invalida";
		return out;
	}
	if (!std::isfinite(in.informal_share)
			|| in.informal_share < 0.0 || in.informal_share >= 1.0) {
		out.error = "informal_share invalida";
		return out;
	}
	if (!std::isfinite(jobs_per_firm) || jobs_per_firm <= kEps) {
		out.error = "jobs_per_firm invalido";
		return out;
	}
	const double h = kSeedPayrollShare;
	const double phi = kSeedHouseholdShare;
	// D-ESC-11.
	out.employed_ilo = in.labor_force * (1.0 - in.unemployment_rate);
	out.service_jobs = std::max(0.0, in.services_share * out.employed_ilo);
	out.industry_jobs = std::max(0.0, in.industry_share * out.employed_ilo);
	out.agriculture_jobs = std::max(0.0,
		in.agriculture_share * out.employed_ilo);
	// D-ESC-18: o servico informal e' a fatia do servico no emprego informal.
	out.informal_service_jobs = std::max(0.0,
		out.service_jobs * in.informal_share);
	out.formal_service_jobs = std::max(0.0,
		out.service_jobs - out.informal_service_jobs);
	// Folha FORMAL. O pool informal e' medido a parte (mesmo w_s declarado; o
	// doc usa w_s em todo o emprego como teto).
	out.payroll = out.formal_service_jobs * in.service_wage;
	out.total_payroll = out.service_jobs * in.service_wage;
	out.informal_payroll = out.informal_service_jobs * in.service_wage;
	out.revenue = h > kEps ? out.total_payroll / h : 0.0;
	out.household_spend = phi * out.revenue;
	out.consumption = consumption_floor(out.household_spend, in.sigma,
		in.food_spend, in.rent_spend, in.goods_spend);
	out.income = out.payroll + out.informal_payroll
		+ out.industry_jobs * in.service_wage
		+ out.agriculture_jobs * in.service_wage
		+ std::max(0.0, in.capital_income) + std::max(0.0, in.external_income);
	out.firms = out.formal_service_jobs / jobs_per_firm;
	if (max_firms > kEps && out.firms > max_firms) {
		out.firms = max_firms;
	}
	out.working_capital = out.total_payroll;
	out.working_capital_transfer = std::max(0.0,
		out.working_capital - std::max(0.0, in.service_cash));
	out.valid = true;
	return out;
}

}  // namespace ogs::day0_realistic
