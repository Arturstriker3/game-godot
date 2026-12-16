// B5c — implementacao do manifesto `money_paths.json` e das portas de
// leitura/escrita de dinheiro no save. Ver o contrato em `money_io.h`.
#include "money_io.h"

#include "../sim_constants.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ogs::save {

const char* const kMoneyTypeMismatch = "money_type_mismatch";
const char* const kMoneyNegativeAccount = "money_negative_account";
const char* const kMoneyPathUnlisted = "money_path_unlisted";
const char* const kMoneyValueOutOfRange = "money_value_out_of_range";
const char* const kMoneyScaleMismatch = "money_scale_mismatch";
const char* const kMoneyPathNotTicks = "money_path_not_ticks";

const char* money_role_name(MoneyRole role) {
	switch (role) {
	case MoneyRole::Cash: return "cash";
	case MoneyRole::Signed: return "signed";
	case MoneyRole::CashLimit: return "cash|limit";
	case MoneyRole::Obligation: return "obligation";
	case MoneyRole::Carry: return "carry";
	case MoneyRole::Stat: return "stat";
	case MoneyRole::Bool: return "bool";
	}
	return "stat";
}

bool money_role_from_name(const std::string& name, MoneyRole& out) {
	if (name == "cash") { out = MoneyRole::Cash; return true; }
	if (name == "signed") { out = MoneyRole::Signed; return true; }
	if (name == "cash|limit") { out = MoneyRole::CashLimit; return true; }
	if (name == "obligation") { out = MoneyRole::Obligation; return true; }
	if (name == "carry") { out = MoneyRole::Carry; return true; }
	if (name == "stat") { out = MoneyRole::Stat; return true; }
	if (name == "bool") { out = MoneyRole::Bool; return true; }
	return false;
}

const char* money_storage_name(MoneyStorage storage) {
	switch (storage) {
	case MoneyStorage::Ticks: return "ticks";
	case MoneyStorage::Units: return "units";
	case MoneyStorage::Integer: return "integer";
	case MoneyStorage::Bool: return "bool";
	}
	return "units";
}

bool money_storage_from_name(const std::string& name, MoneyStorage& out) {
	if (name == "ticks") { out = MoneyStorage::Ticks; return true; }
	if (name == "units") { out = MoneyStorage::Units; return true; }
	if (name == "integer") { out = MoneyStorage::Integer; return true; }
	if (name == "bool") { out = MoneyStorage::Bool; return true; }
	return false;
}

namespace {

std::vector<std::string> split_on_dot(const std::string& text) {
	std::vector<std::string> tokens;
	std::string current;
	for (char ch : text) {
		if (ch == '.') {
			tokens.push_back(current);
			current.clear();
		} else {
			current.push_back(ch);
		}
	}
	tokens.push_back(current);
	return tokens;
}

// `*` casa o segmento inteiro; `nome[*]` casa `nome[<indice>]` (o indice pode
// ser vazio? nao: o save sempre grava um inteiro). Qualquer outra coisa e'
// literal.
bool token_matches(const std::string& pattern_token, const std::string& token) {
	if (pattern_token == "*") {
		return true;
	}
	static const std::string kIndex = "[*]";
	if (pattern_token.size() > kIndex.size()
			&& pattern_token.compare(pattern_token.size() - kIndex.size(),
				kIndex.size(), kIndex) == 0) {
		const std::string base =
			pattern_token.substr(0, pattern_token.size() - kIndex.size());
		if (token.size() <= base.size() + 2) {
			return false;  // precisa de "[<indice>]" com ao menos 1 digito
		}
		if (token.compare(0, base.size(), base) != 0) {
			return false;
		}
		if (token[base.size()] != '[' || token.back() != ']') {
			return false;
		}
		// Nada de `]`/`[` no meio do indice: `nome[a][b]` nao e' indice.
		return token.find(']') == token.size() - 1
			&& token.find('[') == base.size();
	}
	return pattern_token == token;
}

// Papel efetivo para o guardiao de sinal: `CashLimit` conta como caixa/limite
// (as duas pontas nao podem negativar). `Signed`, `Stat`, `Carry` e `Bool`
// ficam de fora.
bool role_must_be_nonneg(MoneyRole role) {
	return role == MoneyRole::Cash || role == MoneyRole::CashLimit
		|| role == MoneyRole::Obligation;
}

bool refuse(const char* code, const std::string& path, const std::string& detail) {
	MoneyLoadDiagnostics& diagnostics = money_load_diagnostics();
	if (diagnostics.errors == 0) {
		diagnostics.code = code;
		diagnostics.path = path;
		diagnostics.detail = detail;
	}
	++diagnostics.errors;
	return false;
}

MoneyPath make_path(const char* path, MoneyRole role, MoneyStorage storage,
		bool signed_account = false) {
	MoneyPath entry;
	entry.path = path;
	entry.role = role;
	entry.storage = storage;
	entry.signed_account = signed_account;
	return entry;
}

} // namespace

bool money_path_matches(const std::string& pattern, const std::string& path) {
	const std::vector<std::string> pattern_tokens = split_on_dot(pattern);
	const std::vector<std::string> path_tokens = split_on_dot(path);
	if (pattern_tokens.size() != path_tokens.size()) {
		return false;
	}
	for (std::size_t index = 0; index < pattern_tokens.size(); ++index) {
		if (!token_matches(pattern_tokens[index], path_tokens[index])) {
			return false;
		}
	}
	return true;
}

const MoneyPath* MoneyPaths::find(const std::string& pattern) const {
	for (const MoneyPath& entry : paths) {
		if (entry.path == pattern) {
			return &entry;
		}
	}
	return nullptr;
}

const MoneyPath* MoneyPaths::match(const std::string& concrete) const {
	for (const MoneyPath& entry : paths) {
		if (money_path_matches(entry.path, concrete)) {
			return &entry;
		}
	}
	return nullptr;
}

const MoneyPaths& money_paths() {
	// Espelho compilado de data/definitions/economy/money_paths.json v2.
	// A ORDEM e' a do arquivo (o teste de paridade compara a sequencia). Ao
	// mover folha de bloco (B4..B9), o papel muda AQUI e no JSON no mesmo PR.
	static const MoneyPaths table = [] {
		MoneyPaths out;
		out.scale = static_cast<int>(kMoneyScale);
		out.version = 2;
		out.paths = {
			// --- mundo / tesouro / moeda -------------------------------
			make_path("transport_cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("foreign_cash", MoneyRole::Signed, MoneyStorage::Ticks, true),
			make_path("construction_cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("bank_money_delta_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("power.cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("power.energy_companies[*].cash",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("power.energy_companies[*].revenue_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.energy_companies[*].cost_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.energy_companies[*].last_day_revenue",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.energy_companies[*].last_day_cost",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.plants[*].cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("power.cities[*].power_cost_industry",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.grids.*.retail_margin",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.grids.*.import_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.grids.*.export_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.interconnects[*].contract_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("power.interconnects[*].value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// B9 (crise): acumuladores monetarios do bloco `crisis`.
			make_path("crisis.severance_paid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.loans", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.penalty_paid", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.liquidated_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.reopen_paid", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.auction_value", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.power_auction_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("treasury.nations.*",
				MoneyRole::Signed, MoneyStorage::Ticks, true),
			make_path("treasury.collected_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("treasury.spent_total", MoneyRole::Stat, MoneyStorage::Units),
			make_path("monetary.gov_bonds.*",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("monetary.gov_cash_open.*",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("monetary.policies.*.emission",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("monetary.policies.*.securities",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("fx.currencies.*.reserves",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("fx.currencies.*.funded",
				MoneyRole::Bool, MoneyStorage::Bool),
			make_path("bank_crisis.funds.*.fund",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("bank_crisis.funds.*.premiums",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("bank_crisis.funds.*.payouts",
				MoneyRole::Stat, MoneyStorage::Units),
			// --- grupos ------------------------------------------------
			make_path("groups[*].cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("groups[*].distributable",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("groups[*].revenue_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].profit_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].dividends_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].taxes_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].capex_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].debt", MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("groups[*].credit_arrears",
				MoneyRole::Obligation, MoneyStorage::Units),
			make_path("groups[*].credit_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].credit_repaid",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].credit_reopen_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].credit_reopen_outstanding",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].credit_reopen_today",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].bank_deposit",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("groups[*].debt_claims[*].principal",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("groups[*].debt_claims[*].interest_carry",
				MoneyRole::Carry, MoneyStorage::Integer),
			make_path("groups[*].b2b_spend_today",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].b2b_spend_day", MoneyRole::Stat, MoneyStorage::Integer),
			make_path("groups[*].b2b_spend_window[*]",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].b2b_spend_window_sum",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("groups[*].profit_by_host[*].profit",
				MoneyRole::Stat, MoneyStorage::Units),
			// --- cidades -----------------------------------------------
			make_path("cities[*].firm_cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].service_cash",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].private_cash",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].firm_sub", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].service_sub",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].protected_cash",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].government_budget",
				MoneyRole::CashLimit, MoneyStorage::Ticks),
			make_path("cities[*].firm_debt",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].firm_credit_arrears",
				MoneyRole::Obligation, MoneyStorage::Units),
			make_path("cities[*].firm_credit_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_wage_arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].rural_wage_arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].firm_debt_claims[*].principal",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].firm_debt_claims[*].interest_carry",
				MoneyRole::Carry, MoneyStorage::Integer),
			make_path("cities[*].bank_accounts[*].firm",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].bank_accounts[*].service",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].capital_income_next",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].rent_income_next",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].revenue_by_product[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].import_value[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].export_value[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].import_freight[*]",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].tariff_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_wage_bill",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].services[*].revenue",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].service_profit",
				MoneyRole::Stat, MoneyStorage::Units, true),
			make_path("cities[*].opex_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].freight_revenue",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].construction_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].construction_revenue_pending",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_export_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_government_revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_input_cost",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].service_business_profit",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].investment.profit_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].investment_industry_city.profit_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].regional_budget_limit_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].regional_budget_spent_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].regional_budget_spent_total",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].regional_budget_deferred_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].pop.savings",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].pop.labor.wage_income_by_level[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.strata.savings[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.strata.debt[*]",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].pop.informal.service.revenue", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.wage_income",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].pop.capital_income",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].pop.transfers",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].pop.taxes", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.service_spend",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.disposable",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.external_income",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.food_spend",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.needs.spend",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].pop.needs.durable_spend",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].pop.arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("cities[*].region.cash",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("cities[*].region.strata.savings[*]",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].region.informal.service.revenue", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].region.wage_income",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].region.income",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].region.taxes",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("cities[*].region.arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			// --- urbano / prefeitura -----------------------------------
			make_path("urban[*].gov.cash",
				MoneyRole::CashLimit, MoneyStorage::Ticks),
			make_path("urban[*].gov.month_revenue_iptu",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("urban[*].gov.month_revenue_fees",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("urban[*].gov.month_revenue_transfer",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("urban[*].gov.month_expense_maintenance",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("urban[*].gov.month_expense_infrastructure",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("urban[*].gov.month_expense_social_housing",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("city_gov[*].month_transfer_paid",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("city_gov[*].target_revenue_month",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("city_gov[*].projects[*].reserved",
				MoneyRole::Cash, MoneyStorage::Ticks),
			// --- obras / predios / servicos ----------------------------
			make_path("construction_projects[*].reserved",
				MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("construction_projects[*].paid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("construction_projects[*].labor_paid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("construction_projects[*].total_cost",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("construction_projects[*].labor_cost_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("buildings[*].opex", MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("buildings[*].wage_arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("buildings[*].capital_stock",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("service_businesses[*].capital",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].capital_left",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].wages",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].input_cost",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].service_cost",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_businesses[*].profit",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_aggregates[*].capital_left",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_aggregates[*].revenue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("service_aggregates[*].wages",
				MoneyRole::Stat, MoneyStorage::Units),
			// --- bancos ------------------------------------------------
			make_path("banks.banks.*.loans",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("banks.banks.*.arrears",
				MoneyRole::Obligation, MoneyStorage::Units),
			make_path("banks.banks.*.deposits",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("banks.banks.*.bc_borrowing",
				MoneyRole::Obligation, MoneyStorage::Units),
			make_path("banks.banks.*.cash", MoneyRole::Cash, MoneyStorage::Ticks),
			make_path("banks.banks.*.capital",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("banks.banks.*.deposits_funding",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("banks.banks.*.gov_bonds",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("banks.banks.*.capital_target",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.interest_income",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.interest_expense",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.writeoffs",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.dividends",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.remittance",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.remittance_origin",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.harvest_interest",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("banks.banks.*.run_withdrawn",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.run_cash",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.run_public",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.lolr_borrowed",
				MoneyRole::Obligation, MoneyStorage::Units),
			make_path("banks.banks.*.lolr_interest",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.insured_payout",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.bailin_cut",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.treasury_rescue",
				MoneyRole::Stat, MoneyStorage::Units),
			make_path("banks.banks.*.capital_flight",
				MoneyRole::Stat, MoneyStorage::Units),
			// §13 (R6): credito de safra — folhas novas em ticks.
			make_path("crisis.seasonal_credit_granted",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.seasonal_credit_refunded",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("crisis.seasonal_credit_repaid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("groups[*].credit_season_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("groups[*].credit_season_outstanding",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("groups[*].credit_season_today",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("cities[*].agri_seasonal_credit_room[*].room",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R7.3 etapa 1 (save v50): estatisticas `Money` da venda a vista
			// FIRM -> HOUSEHOLD e do aluguel redirecionado as familias.
			make_path("housing[*].dry_sale_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].rent_redirected",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R7.3 etapa 2: contrato hipotecario (obrigacao em ticks) e
			// estatisticas dos fluxos (entrada, principal M1, juros/principal
			// pagos, arrears). Carry de juro como inteiro cru.
			make_path("housing[*].loans[*].principal",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("housing[*].loans[*].arrears",
				MoneyRole::Obligation, MoneyStorage::Ticks),
			make_path("housing[*].loans[*].interest_carry",
				MoneyRole::Carry, MoneyStorage::Integer),
			make_path("housing[*].credit_down_payments",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].credit_principal_created",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].credit_interest_paid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].credit_principal_paid",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].credit_arrears_added",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R7.3 etapa 3: folhas nominais novas do REO (aluguel REO ao
			// banco e produto da venda REO a bank.cash) e valor de livro do
			// REO em `Money` (audit). Estatisticas em ticks.
			make_path("housing[*].reo_rent_to_bank",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("housing[*].reo_sale_proceeds",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("banks.banks.*.reo_book_value",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R8.2 etapa 1 (rework.fleet_freight): contadores em ticks do
			// frete pago ao dono da frota (grupo dono, frota/pool e mundo).
			make_path("groups[*].fleet_freight_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("groups[*].fleet_freight_today",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleets[*].freight_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleets[*].freight_today",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleet_entities[*].freight_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleet_entities[*].freight_today",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleet.freight_paid_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R8.3 etapa 1 (rework.fleet_acquisition): compra de veiculos pelo
			// grupo dono do pool (grupo e frota nacional), em ticks.
			make_path("groups[*].fleet_capex_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
			// R8.4 etapa 1 (rework.fleet_acquisition): reserva de capex
			// designada dentro do caixa do grupo dono do pool (nao e' caixa
			// novo; role=stat).
			make_path("groups[*].fleet_capex_reserve",
				MoneyRole::Stat, MoneyStorage::Ticks),
			make_path("fleets[*].capex_total",
				MoneyRole::Stat, MoneyStorage::Ticks),
		};
		return out;
	}();
	return table;
}

bool money_paths_from_value(const Value& root, MoneyPaths& out,
		std::string& error) {
	out = MoneyPaths{};
	if (root.get_type() != Value::DICTIONARY) {
		error = "manifesto: raiz nao e' objeto";
		return false;
	}
	const int scale = int(root.get("scale", 0));
	if (scale != static_cast<int>(kMoneyScale)) {
		error = "manifesto: scale != " + std::to_string(kMoneyScale);
		return false;
	}
	out.scale = scale;
	out.version = int(root.get("version", 0));
	if (out.version <= 0) {
		error = "manifesto: version ausente";
		return false;
	}
	const Variant paths = root.get("paths", Value());
	if (paths.get_type() != Value::ARRAY || paths.size() == 0) {
		error = "manifesto: 'paths' ausente ou vazio";
		return false;
	}
	for (int index = 0; index < paths.size(); ++index) {
		const Value& row = paths[index];
		if (row.get_type() != Value::DICTIONARY) {
			error = "manifesto: entrada " + std::to_string(index)
				+ " nao e' objeto";
			return false;
		}
		MoneyPath entry;
		entry.path = std::string(String(row.get("path", "")).utf8().get_data());
		if (entry.path.empty()) {
			error = "manifesto: entrada " + std::to_string(index)
				+ " sem 'path'";
			return false;
		}
		const std::string role_name(
			String(row.get("role", "")).utf8().get_data());
		if (!money_role_from_name(role_name, entry.role)) {
			error = "manifesto: role desconhecido '" + role_name + "' em "
				+ entry.path;
			return false;
		}
		const std::string storage_name(
			String(row.get("storage", "")).utf8().get_data());
		if (!money_storage_from_name(storage_name, entry.storage)) {
			error = "manifesto: storage desconhecido '" + storage_name
				+ "' em " + entry.path;
			return false;
		}
		entry.signed_account = bool(row.get("signed", false));
		out.paths.push_back(std::move(entry));
	}
	return true;
}

MoneyLoadDiagnostics& money_load_diagnostics() {
	static MoneyLoadDiagnostics diagnostics;
	return diagnostics;
}

void reset_money_load_diagnostics() {
	money_load_diagnostics() = MoneyLoadDiagnostics{};
}

MoneySaveDiagnostics& money_save_diagnostics() {
	static MoneySaveDiagnostics diagnostics;
	return diagnostics;
}

void reset_money_save_diagnostics() {
	money_save_diagnostics() = MoneySaveDiagnostics{};
}

double migration_grid_tolerance_ticks(std::int64_t ticks) {
	// `ticks / 1e4` volta por `*1e4` com erro de algumas ulps do proprio
	// `double`: 2^-52 do valor, com folga para a ida e a volta (8 ulps). Um
	// piso de 1e-6 tick cobre valores pequenos; uma fracao REAL de tick
	// (>= 0,5) fica ordens de grandeza acima.
	const double magnitude = std::fabs(static_cast<double>(ticks));
	const double noise = magnitude * 8.0 * std::numeric_limits<double>::epsilon();
	return std::max(1e-6, noise);
}

bool money_from_save(const Value& v, int version, const std::string& path,
		Money& out) {
	out = Money{};
	const MoneyPath* entry = money_paths().match(path);
	if (entry == nullptr) {
		return refuse(kMoneyPathUnlisted, path,
			"folha monetaria fora do manifesto (money_paths.json)");
	}
	// D-141 (QA c): folha declarada no manifesto mas gravada em unidades/
	// inteiro cru/bandeira nao e' dinheiro do save em ticks. A porta recusa -
	// quem a le usa o tipo nativo do bloco (`double(row.get(...))`).
	if (entry->storage != MoneyStorage::Ticks) {
		return refuse(kMoneyPathNotTicks, path,
			std::string("folha '") + entry->path + "' e' storage="
				+ money_storage_name(entry->storage)
				+ " (nao passa pela porta de dinheiro)");
	}

	// Save de dev (`kSaveVersion + 1000`): com kSaveVersion = 48 o formato e'
	// todo em ticks; o ramo misto de 1047 foi removido na Etapa E e um 1047
	// antigo e' recusado como versao futura em `from_value`.

	std::int64_t ticks = 0;
	if (version >= 48) {
		if (v.get_type() != Value::INT) {
			return refuse(kMoneyTypeMismatch, path,
				"v48+ exige INT (ticks) na folha do manifesto");
		}
		ticks = static_cast<std::int64_t>(static_cast<long long>(v));
	} else {
		// v47 e anteriores: o documento guarda UNIDADES em FLOAT. Aceitar INT
		// aqui nao muda o comportamento antigo (o `double(Value)` do shim ja'
		// convertia INT), e um tipo que nao e' numero era 0 silencioso antes:
		// agora e' erro nomeado.
		if (v.get_type() != Value::FLOAT && v.get_type() != Value::INT) {
			return refuse(kMoneyTypeMismatch, path,
				"v47 exige FLOAT (unidades) na folha do manifesto");
		}
		const double units = double(v);
		if (!std::isfinite(units)
				|| std::fabs(units)
					> 9223372036854775808.0 / double(kMoneyScale)) {
			return refuse(kMoneyValueOutOfRange, path,
				"unidades fora da faixa int64");
		}
		// Migracao de LEITURA v47 -> v48: `llround(unidades * kMoneyScale)`
		// UMA vez. O documento v47 e' a unica fonte em unidades; a partir do
		// load os ticks sao a verdade (roundtrip proibido).
		if (v.get_type() == Value::FLOAT) {
			++money_load_diagnostics().migrated;
		}
		ticks = Money::from_units_double(units).ticks;
		// D-141 (QA c): residuo POR CONTA. Uma folha que veio de um save v48
		// volta a grade exata (so' o ruido do `double`); uma fracao de tick
		// real registra residuo e conta a folha como fora da grade.
		const double scaled = units * static_cast<double>(kMoneyScale);
		const double off_grid = std::fabs(
			scaled - static_cast<double>(ticks));
		MoneyLoadDiagnostics& diagnostics = money_load_diagnostics();
		diagnostics.migration_residual_ticks += off_grid;
		if (off_grid > migration_grid_tolerance_ticks(ticks)) {
			++diagnostics.migration_offgrid;
		}
	}

	// C1: lista fechada de contas que podem negativar. Acumulador nunca passa
	// por `check_nonneg` (nao e' caixa, e' soma de eventos do periodo).
	if (ticks < 0 && !entry->signed_account
			&& role_must_be_nonneg(entry->role)) {
		return refuse(kMoneyNegativeAccount, path,
			"conta '" + entry->path + "' negativa no load: "
				+ std::to_string(ticks) + " ticks");
	}

	out = Money::from_ticks(ticks);
	return true;
}

void money_to_save(Value& out, Money amount, const std::string& path) {
	// D-141 (QA d): a porta confere o caminho COMPLETO contra o manifesto.
	// Gravar continua acontecendo (nunca um save pela metade), mas a folha
	// errada fica registrada e o teste `money_paths_complete`/`money_save...`
	// reprova. `to_value` zera o diagnostico no inicio de cada save.
	const MoneyPath* entry = money_paths().match(path);
	if (entry == nullptr) {
		MoneySaveDiagnostics& diagnostics = money_save_diagnostics();
		if (diagnostics.errors == 0) {
			diagnostics.code = kMoneyPathUnlisted;
			diagnostics.path = path;
			diagnostics.detail =
				"money_to_save com folha fora do manifesto (money_paths.json)";
		}
		++diagnostics.errors;
	} else if (entry->storage != MoneyStorage::Ticks) {
		MoneySaveDiagnostics& diagnostics = money_save_diagnostics();
		if (diagnostics.errors == 0) {
			diagnostics.code = kMoneyPathNotTicks;
			diagnostics.path = path;
			diagnostics.detail = std::string("money_to_save em folha storage=")
				+ money_storage_name(entry->storage);
		}
		++diagnostics.errors;
	}
	// v48+ (Etapa E/BORDA): INT cru, sem separador decimal (doc §5.2). O save
	// v47 e' somente leitura daqui em diante.
	if (kSaveVersion >= 48) {
		out = Value(static_cast<long long>(amount.ticks));
	} else {
		out = Value(amount.to_units_double());
	}
}

} // namespace ogs::save
