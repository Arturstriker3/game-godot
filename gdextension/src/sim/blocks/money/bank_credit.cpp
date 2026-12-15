// Módulo de domínio: CRÉDITO bancário — a política efetiva e a taxa do
// empréstimo (`policy`, `loan_rate`), a oferta e a capacidade de cada banco
// (`offer_rate`, `capacity`), o limite do tomador (`credit_limit`), o credor
// sorteado (`lender`), a concessão ao grupo e à cidade (`lend`, `lend_city`),
// os claims de dívida por credor (`credit_bank_present`, `solvency_ratio`,
// `find_loan`, `choose_credit_bank`, `record_loan`) e o juro do envelope da
// safra (`receive_harvest_interest`). A política efetiva vive em
// `money_internal.h` porque a fase do dia também a lê.
// F9.2: funções movidas verbatim de `bank.cpp` (split do bloco Dinheiro).
#include "../../bank.h"

#include "../../balance.h"
#include "../../bank_crisis.h"
#include "../../central_bank.h"
#include "../../monetary.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "money_internal.h"

namespace ogs {
namespace bank {

Policy policy(const WorldState& ws) { return effective_policy(ws); }

double loan_rate(const WorldState& ws, const std::string& nation) {
	const Policy pol = effective_policy(ws);
	return monetary::rate_for_nation(ws, nation) + pol.spread;
}

namespace {

bool credit_bank_present(const Bank& bank) {
	return bank.name_status == "present" && bank.absorbed_into.empty();
}

double solvency_ratio(const Bank& bank) {
	const double loans = std::max(0.0, port_to_double(bank.loans));
	if (loans <= 1e-9) {
		return 1.0;
	}
	return std::clamp(equity(bank) / loans, 0.0, 1.0);
}

// Menor taxa ofertada com capacidade; desempate deterministico por
// capacidade e id (nunca pela ordem de insercao do mapa).
Bank* choose_credit_bank(WorldState& ws, const std::string& nation) {
	Bank* best = nullptr;
	double best_rate = 0.0;
	double best_cap = 0.0;
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.nation != nation || !credit_bank_present(bank)) {
			continue;
		}
		const double rate = offer_rate(ws, bank);
		const double cap = capacity(ws, bank);
		// R2b2: so entra na escolha o banco com capacidade NOVA positiva; sem
		// nenhum, o pedido e' recusado (nao se cria banco nem se ignora a folga).
		if (!(cap > 1e-9)) {
			continue;
		}
		const bool better_rate = best == nullptr
			|| rate < best_rate - 1e-12;
		const bool same_rate = best != nullptr
			&& std::fabs(rate - best_rate) <= 1e-12;
		const bool better_cap = same_rate && (cap > best_cap + 1e-9
			|| (std::fabs(cap - best_cap) <= 1e-9 && bank.id < best->id));
		if (better_rate || better_cap) {
			best = &bank;
			best_rate = rate;
			best_cap = cap;
		}
	}
	return best;
}

void record_loan(WorldState& ws, std::vector<BankLoan>& claims, Bank& bank,
		double amount) {
	BankLoan& claim = loan_claim(claims, bank.id);
	claim.principal += port_to_money(amount);
	claim.rate_add = offer_rate(ws, bank) - loan_rate(ws, bank.nation);
}

// §12.6.5 (R6): teto DIARIO de emissao da parcela de divida do fundo de
// capitalizacao: `kControlledEmissionShareOfM0` (1% do M0/dia), o MESMO teto
// do LoLR da C6. Moeda sem BC (dolarizado/sem moeda propria) e' divida
// externa (`external_bonds`) e nao emite: o estoque do fundo (0,25% do PIB)
// e' o teto declarado para esse ramo.
double capacity_debt_room(const WorldState& ws, const std::string& nation) {
	const std::string code = currency_of_nation(ws, nation);
	if (code.empty()) {
		return 1e18;
	}
	if (std::find(ws.fx_no_policy_nations.begin(),
			ws.fx_no_policy_nations.end(), nation)
			!= ws.fx_no_policy_nations.end()) {
		return 1e18;
	}
	const auto state = ws.monetary.find(code);
	if (state == ws.monetary.end()) {
		return 1e18;
	}
	int index = -1;
	for (std::size_t slot = 0; slot < ws.currencies.size(); ++slot) {
		if (ws.currencies[slot].code == code) {
			index = static_cast<int>(slot);
			break;
		}
	}
	if (index < 0) {
		return 1e18;
	}
	const central_bank::MoneyAllocation money =
		central_bank::allocate_money(ws, ws.m0_last);
	const double m0 = index < static_cast<int>(money.by_currency.size())
		? std::max(0.0,
			money.by_currency[static_cast<std::size_t>(index)])
		: 0.0;
	const double cap = monetary::kControlledEmissionShareOfM0 * m0;
	return std::max(0.0, cap - std::max(0.0, state->second.emission_today));
}

enum class FundOutcome { kNotNeeded, kApplied, kRefused };

// O fundo so' age com o bloco ligado, os depositos (o `capacity()` que ele
// destrava) e o Tesouro Nacional (o pagador). Sem isso, o `lend` de
// capacidade segue o caminho de hoje bit a bit.
bool capacity_fund_active(const WorldState& ws) {
	const BanksRework& br = ws.banks_rework;
	return br.capacity_fund && br.enabled && br.deposits
		&& treasury::enabled(ws);
}

// §12.6.3-C (R6): capitaliza o banco PUBLICO pelo gap EXATO do pedido de
// capacidade (`needed`), sob demanda, imediatamente antes do desembolso.
// Earmark: o capital injetado e' exatamente o que o `lend` seguinte precisa,
// entao `equity/target - loans` fica ~0 e nenhum outro emprestimo entra no
// mesmo dia com ele. `kNotNeeded` = o capital nao era o gargalo (nada
// mutado); `kRefused` = um teto do §12.6.5 barrou (nada mutado, o motivo vai
// em `error` e vira o contador `tesouro_teto`).
FundOutcome capacity_fund_top_up(WorldState& ws, Bank& bank, double needed,
		std::string* error) {
	const BanksRework& br = ws.banks_rework;
	if (!capacity_fund_active(ws)) {
		return FundOutcome::kNotNeeded;
	}
	if (bank.role != kRolePublic || !credit_bank_present(bank)) {
		return FundOutcome::kNotNeeded;  // privado/estrangeiro: vale so' A/B
	}
	const double target = bank.capital_ratio_target > 0.0
		? bank.capital_ratio_target : br.dividend_target_ratio;
	if (!(target > 1e-9) || !(needed > 1e-9)) {
		return FundOutcome::kNotNeeded;
	}
	ws.reopen_credit_roll_day();  // normaliza a janela dia/mes do fundo
	const double equity_before = equity(bank);
	const double loans = std::max(0.0, port_to_double(bank.loans));
	if (equity_before / target - loans + 1e-9 >= needed) {
		return FundOutcome::kNotNeeded;  // capital nao trava
	}
	// Gap de capital do pedido (§12.6.3): target x (loans + pedido) - equity.
	// E' o REQUISITO (double); o Tesouro e o titulo pagos pelo fundo sao
	// `Money` e fecham na grade de ticks (ver o teste dos tetos).
	const double gap = std::max(0.0,
		target * (loans + needed) - equity_before);
	if (gap <= 1e-9) {
		return FundOutcome::kNotNeeded;
	}
	// A injecao tambem sobe o CAIXA (cash+capital): ela destrava liquidez na
	// mesma proporcao gap/min_reserve. Se nem depois disso o banco comporta o
	// pedido, o capital nao era o gargalo e nada e' alocado (I9).
	const double min_reserve = std::max(0.0,
		br.liquidity_min_reserve_ratio);
	const double liquidity_hr = min_reserve > 1e-9
		? std::max(0.0, std::max(0.0, port_to_double(bank.cash))
			/ min_reserve
			- total_deposits(bank))
		: 1e18;
	const double liquidity_after = min_reserve > 1e-9
		? liquidity_hr + gap / min_reserve : 1e18;
	if (liquidity_after + 1e-9 < needed) {
		return FundOutcome::kNotNeeded;
	}
	const std::string& nation = bank.nation;
	// Teto de ESTOQUE: 0,25% do PIB anual do modelo, por nacao. Sem PIB
	// declarado o teto nao e' verificavel: o fundo nao age (nada inventado).
	const double gdp = bank_crisis::nation_gdp(ws, nation);
	if (!(gdp > 1e-9)) {
		if (error != nullptr) {
			*error = "fundo sem PIB";
		}
		return FundOutcome::kRefused;
	}
	const double stock = [&ws, &nation]() {
		const auto found = ws.capacity_fund_stock.find(nation);
		return found == ws.capacity_fund_stock.end() ? 0.0 : found->second;
	}();
	if (stock + gap > br.capacity_fund_max_pct_gdp * gdp + 1e-9) {
		if (error != nullptr) {
			*error = "fundo de capitalizacao no teto";
		}
		return FundOutcome::kRefused;
	}
	// Teto de CAIXA por mes: a fracao declarada do disponivel acima do piso de
	// `floor_days` de gasto publico (os mesmos numeros do
	// `capitalize_public_monthly`), acumulada no mes.
	const double balance = treasury::balance(ws, nation);
	const double day = static_cast<double>(std::max(1, ws.day));
	const double daily_spend = std::max(0.0, ws.treasury_spent_total / day);
	const double floor = br.capacity_fund_floor_days * daily_spend;
	const double cash_available = std::max(0.0, balance - floor);
	const double month_allow = br.capacity_fund_ticket_frac * cash_available;
	const double month_used = [&ws, &nation]() {
		const auto found = ws.capacity_fund_month_cash.find(nation);
		return found == ws.capacity_fund_month_cash.end()
			? 0.0 : found->second;
	}();
	// D-139 (leva 3): quantiza o gap UMA vez e monta os planos em ticks; o
	// Tesouro e o titulo entregam exatamente as parcelas quantizadas.
	const Money gap_money = port_to_money(gap);
	const double gap_units = port_to_double(gap_money);
	if (gap_units <= 1e-9) {
		return FundOutcome::kNotNeeded;
	}
	const double cash_room = std::max(0.0, month_allow - month_used);
	const Money cash_plan_money = port_to_money(std::min({
		gap_units, cash_available, cash_room }));
	const Money debt_plan_money = gap_money - cash_plan_money;
	const double debt_plan = port_to_double(debt_plan_money);
	const double debt_room = capacity_debt_room(ws, nation);
	if (debt_plan > debt_room + 1e-9) {
		if (error != nullptr) {
			*error = "fundo de capitalizacao no teto";
		}
		return FundOutcome::kRefused;
	}
	// 1. Transferencia (Dinheiro constante): Tesouro debita, banco credita
	// caixa+capital. 2. Divida publica pelo resto (D-138: o Tesouro carrega o
	// saldo negativo via titulo; com BC o BC monetiza e registra emissao).
	double paid_cash = 0.0;
	if (cash_plan_money.ticks > 0) {
		paid_cash = treasury::spend(ws, nation,
			port_to_double(cash_plan_money));
	}
	const Money paid_money = port_to_money(paid_cash);
	const Money debt_money = gap_money - paid_money;
	double raised = 0.0;
	if (debt_money.ticks > 0) {
		raised = bank_crisis::rescue_with_debt(ws, nation,
			port_to_double(debt_money), nullptr);
	}
	const Money injected = paid_money + port_to_money(raised);
	if (injected != gap_money) {
		// Defensivo: os tetos foram checados ANTES de mutar; `rescue_with_debt`
		// entrega o valor inteiro. Se um dia nao entregar, nao deixa capital
		// parcial: o pedido falha e o chamador nao reabre.
		if (error != nullptr) {
			*error = "fundo de capitalizacao incompleto";
		}
		return FundOutcome::kRefused;
	}
	// O caixa do banco e' `Money`; a injecao entra uma vez em ticks e o
	// capital/estoque acumulam o MESMO valor.
	const double injected_units = port_to_double(injected);
	bank.cash += injected;
	bank.capital += injected;
	ws.capacity_fund_allocated += injected_units;
	ws.capacity_fund_treasury += paid_cash;
	ws.capacity_fund_debt += raised;
	ws.capacity_fund_stock[nation] += injected_units;
	ws.capacity_fund_month_cash[nation] += paid_cash;
	ws.capacity_fund_today += injected_units;
	ws.capacity_fund_nation_today[nation] += injected_units;
	ws.capacity_fund_day = ws.day;
	++ws.capacity_fund_events;
	++ws.capacity_fund_events_today;
	return FundOutcome::kApplied;
}

} // namespace

double offer_rate(const WorldState& ws, const Bank& bank) {
	const Policy pol = effective_policy(ws);
	const double base = monetary::rate_for_nation(ws, bank.nation)
		+ pol.spread;
	if (!claims_mode(ws)) {
		return base;
	}
	// Spread ADITIVO por solidez, centrado na media dos bancos presentes da
	// nacao: o nivel medio de juros nao muda (a soma dos desvios e' 0).
	double sum = 0.0;
	int count = 0;
	for (const auto& row : ws.banks) {
		const Bank& peer = row.second;
		if (peer.nation != bank.nation || !credit_bank_present(peer)) {
			continue;
		}
		sum += solvency_ratio(peer);
		++count;
	}
	if (count < 2) {
		return base;
	}
	constexpr double kSolvencySpread = 0.02;  // 2 p.p. de amplitude
	const double mean = sum / static_cast<double>(count);
	const double delta = kSolvencySpread * (mean - solvency_ratio(bank));
	return std::max(0.0, base + delta);
}

double capacity(const WorldState& ws, const Bank& bank) {
	const BanksRework& br = ws.banks_rework;
	if (!br.enabled || !br.deposits) {
		return 1e18;
	}
	const double target = bank.capital_ratio_target > 0.0
		? bank.capital_ratio_target : br.dividend_target_ratio;
	const double capital_headroom = target > 1e-9
		? std::max(0.0, equity(bank) / target
			- std::max(0.0, port_to_double(bank.loans)))
		: 1e18;
	const double min_reserve = std::max(0.0,
		br.liquidity_min_reserve_ratio);
	const double liquidity_headroom = min_reserve > 1e-9
		? std::max(0.0, std::max(0.0, port_to_double(bank.cash))
			/ min_reserve
			- total_deposits(bank))
		: 1e18;
	return std::min(capital_headroom, liquidity_headroom);
}

double credit_limit(const WorldState& ws, const balance::GroupSheet& sheet,
		double rate) {
	const Policy pol = effective_policy(ws);
	if (!pol.enabled) {
		return 0.0;
	}
	const double loan = rate > 0.0 ? rate
		: loan_rate(ws, sheet.origin_nation);
	// 1. Alavancagem: dívida ≤ leverage_cap × patrimônio líquido do grupo.
	const double by_leverage = pol.leverage_cap
		* std::max(0.0, sheet.net_worth());
	// 2. Cobertura de juros: o lucro anual medido tem de cobrir o juro anual
	// por `interest_cover`. Juro maior encurta o crédito — é o canal pelo qual
	// "alavancagem responde ao juro".
	const double annual_flow = std::max(0.0, sheet.daily_profit)
		* kDaysPerYear;
	const double by_cover = loan > 1e-9
		? annual_flow / (loan * pol.interest_cover) : by_leverage;
	const double limit = std::min(by_leverage, by_cover) - sheet.debt
		- sheet.payables;
	return std::max(0.0, limit);
}

double credit_limit(const WorldState& ws, const Group& group, double rate) {
	if (!effective_policy(ws).enabled) {
		return 0.0;
	}
	return credit_limit(ws, balance::group_sheet(ws, group), rate);
}

// §12.3.2: MESMA fórmula de `credit_limit`, com a margem PROJETADA
// anualizada no lugar do lucro do último dia. Usada só pelo portão de
// reabertura de capacidade (planta hibernada tem lucro do dia ≈ 0).
double credit_limit_for_capacity(const WorldState& ws,
		const balance::GroupSheet& sheet, double projected_annual_flow,
		double rate) {
	const Policy pol = effective_policy(ws);
	if (!pol.enabled) {
		return 0.0;
	}
	const double loan = rate > 0.0 ? rate
		: loan_rate(ws, sheet.origin_nation);
	const double by_leverage = pol.leverage_cap
		* std::max(0.0, sheet.net_worth());
	const double annual_flow = std::max(0.0, projected_annual_flow);
	const double by_cover = loan > 1e-9
		? annual_flow / (loan * pol.interest_cover) : by_leverage;
	const double limit = std::min(by_leverage, by_cover) - sheet.debt
		- sheet.payables;
	return std::max(0.0, limit);
}

double credit_limit_for_capacity(const WorldState& ws, const Group& group,
		double projected_annual_flow, double rate) {
	if (!effective_policy(ws).enabled) {
		return 0.0;
	}
	return credit_limit_for_capacity(ws, balance::group_sheet(ws, group),
		projected_annual_flow, rate);
}

int reopen_credit_max_per_nation_day(const WorldState& ws) {
	return ws.bank_reopen_credit_max_per_nation_day > 0
		? ws.bank_reopen_credit_max_per_nation_day
		: kReopenCreditMaxPerNationDayDefault;
}

// §13 (R6): perfil de crédito de safra (custeio). A linha nova nasce atrás de
// flag (`bank_seasonal_credit_enabled`, default false em bank_credit.json).
bool seasonal_credit_enabled(const WorldState& ws) {
	return ws.bank_seasonal_credit_enabled;
}

int seasonal_credit_lead_days(const WorldState& ws) {
	return ws.bank_seasonal_credit_lead_days > 0
		? ws.bank_seasonal_credit_lead_days
		: kSeasonalCreditLeadDaysDefault;
}

double seasonal_credit_revenue_share(const WorldState& ws) {
	return ws.bank_seasonal_credit_revenue_share > 0.0
		? ws.bank_seasonal_credit_revenue_share
		: kSeasonalCreditRevenueShareDefault;
}

int seasonal_credit_max_per_nation_day(const WorldState& ws) {
	return ws.bank_seasonal_credit_max_per_nation_day > 0
		? ws.bank_seasonal_credit_max_per_nation_day
		: kSeasonalCreditMaxPerNationDayDefault;
}

const char* reopen_credit_refusal_reason(const std::string& error) {
	// §12.3.9 (R6-diag): as mensagens abaixo sao as EXATAS do `lend` (este TU).
	// O portao de reabertura colapsava todas em "banco"; separa-las revela se a
	// recusa dominante e' capacidade do banco, limite projetado ou "tudo ou nada".
	if (error == "sem capacidade de credito") {
		return "banco_sem_capacidade";
	}
	if (error == "nacao sem banco") {
		return "banco_sem_banco";
	}
	if (error == "credito cortado pelo capital do banco") {
		return "banco_cortado_capital";
	}
	if (error == "abaixo do minimo (tudo ou nada)") {
		return "banco_tudo_ou_nada";
	}
	if (error == "sem limite de credito") {
		return "banco_sem_limite";
	}
	// §12.6.3-C (R6): recusa dos TETOS do fundo de capitalizacao (estoque,
	// caixa/mes ou emissao/dia). Contador proprio: nao e' falta de capital do
	// banco nem falta de liquidez.
	if (error == "fundo de capitalizacao no teto"
			|| error == "fundo sem PIB"
			|| error == "fundo de capitalizacao incompleto") {
		return "tesouro_teto";
	}
	return "banco_outro";
}

const Bank* lender(const WorldState& ws, const Group& group) {
	// Crédito dirigido: grupo estatal toma do banco público.
	if (group.state_owned) {
		if (const Bank* bank = find(ws, group.origin_nation, kRolePublic)) {
			return bank;
		}
	}
	// Demais: sorteio determinístico do papel contra as participações.
	const std::uint64_t roll = stable_hash(group.id) % 10000ULL;
	double cumulative = 0.0;
	const Bank* last = nullptr;
	for (const int role : {kRolePublic, kRolePrivate, kRoleForeign}) {
		const Bank* bank = find(ws, group.origin_nation, role);
		if (bank == nullptr || !bank->absorbed_into.empty()) {
			continue;
		}
		// R2c: um banco liquidado/deserto nao volta ao sorteio. So vale com o
		// resolvedor novo: o C6 legado mantem a regra bit a bit.
		if (ws.banks_rework.enabled && ws.banks_rework.resolution
				&& bank->resolved) {
			continue;
		}
		last = bank;
		cumulative += bank->share * 10000.0;
		if (static_cast<double>(roll) < cumulative) {
			return bank;
		}
	}
	return last;
}

Bank* lender(WorldState& ws, const Group& group) {
	// Garante os dois bancos institucionais antes de escolher (o estrangeiro
	// só existe se o dado o declarou).
	ensure(ws, group.origin_nation, kRolePublic);
	ensure(ws, group.origin_nation, kRolePrivate);
	const Bank* chosen = lender(static_cast<const WorldState&>(ws), group);
	if (chosen == nullptr) {
		return nullptr;
	}
	const auto found = ws.banks.find(chosen->id);
	return found == ws.banks.end() ? nullptr : &found->second;
}

bool lend(WorldState& ws, const std::string& group_id, double amount,
		double* out_amount, std::string* error,
		const double* limit_override, double min_amount,
		Money* out_money, std::string* out_bank_id) {
	if (out_amount != nullptr) {
		*out_amount = 0.0;
	}
	if (out_money != nullptr) {
		*out_money = Money{};
	}
	if (out_bank_id != nullptr) {
		out_bank_id->clear();
	}
	const Policy pol = effective_policy(ws);
	if (!pol.enabled) {
		if (error != nullptr) {
			*error = "credito desligado";
		}
		return false;
	}
	if (!(amount > 0.0) || !std::isfinite(amount)) {
		if (error != nullptr) {
			*error = "valor invalido";
		}
		return false;
	}
	Group* group = nullptr;
	for (Group& row : ws.groups) {
		if (row.id == group_id) {
			group = &row;
			break;
		}
	}
	if (group == nullptr) {
		if (error != nullptr) {
			*error = "grupo desconhecido";
		}
		return false;
	}
	// §12.3.2: o portão de capacidade passa o limite projetado; sem override o
	// limite é o de sempre (lucro do último dia), bit a bit.
	const bool capacity_gate = limit_override != nullptr;
	const double limit = limit_override != nullptr
		? std::max(0.0, *limit_override) : credit_limit(ws, *group);
	if (limit <= 1e-9) {
		if (error != nullptr) {
			*error = "sem limite de credito";
		}
		return false;
	}
	Bank* bank = lender(ws, *group);
	if (claims_mode(ws)) {
		// R2b2: com depositos o credor e' o banco de menor taxa COM capacidade.
		// Sem nenhum, recusa — nao se cai no lender() (que ignoraria a folga).
		bank = choose_credit_bank(ws, group->origin_nation);
		if (bank == nullptr && capacity_gate && capacity_fund_active(ws)) {
			// §12.6.3-C: sem banco com folga, o FUNDO pode capitalizar o banco
			// PUBLICO da nacao sob demanda. Sem publico presente o fundo e'
			// inerte e a recusa continua a de hoje.
			Bank* public_bank = find_mut(ws, group->origin_nation,
				kRolePublic);
			if (public_bank != nullptr
					&& credit_bank_present(*public_bank)) {
				bank = public_bank;
			}
		}
		if (bank == nullptr) {
			if (error != nullptr) {
				*error = "sem capacidade de credito";
			}
			return false;
		}
	}
	if (bank == nullptr) {
		if (error != nullptr) {
			*error = "nacao sem banco";
		}
		return false;
	}
	// C6 (D-114): banco abaixo do indice de capital minimo corta credito novo
	// proporcionalmente (1,0 acima do minimo; 0 sem credito). No mundo base a
	// razao esta acima do piso declarado e o fator e' 1.
	const double tightening = bank_crisis::credit_factor(ws, *bank);
	double granted = std::min(amount, limit * tightening);
	// B5a: o valor concedido e' quantizado UMA vez (ticks) ANTES do fundo, da
	// capacidade e do tudo-ou-nada: todos comparam o numero que o ledger grava.
	granted = port_to_double(port_to_money(granted));
	const Money min_required = min_amount > 0.0
		? port_to_money(min_amount) : Money{};
	if (claims_mode(ws)) {
		// §12.6.3-C (R6): se o CAPITAL do banco publico e' o gargalo para ESTE
		// pedido, o fundo injeta o gap exato (earmark por pedido) antes do
		// desembolso e o lend segue na mesma chamada. Pedido que nem passaria
		// no tudo-ou-nada nao capitaliza nada (I9).
		if (capacity_gate && granted > 1e-9
				&& (min_required.ticks <= 0
					|| port_to_money(granted) >= min_required)) {
			std::string fund_error;
			const FundOutcome outcome = capacity_fund_top_up(ws, *bank,
				granted, &fund_error);
			if (outcome == FundOutcome::kRefused) {
				if (error != nullptr) {
					*error = fund_error;
				}
				return false;
			}
		}
		// R2b2: a capacidade NOVA do banco limita o desembolso.
		granted = std::min(granted, capacity(ws, *bank));
	}
	const Money disbursed = port_to_money(granted);
	const double granted_units = port_to_double(disbursed);
	if (granted <= 1e-9) {
		if (error != nullptr) {
			*error = "credito cortado pelo capital do banco";
		}
		return false;
	}
	// §12.3.2 (tudo ou nada): abaixo do mínimo o empréstimo NÃO é tomado e
	// nada é mutado (divida sem o ativo de volta é o pior dos dois mundos).
	if (min_required.ticks > 0 && disbursed < min_required) {
		if (error != nullptr) {
			*error = "abaixo do minimo (tudo ou nada)";
		}
		return false;
	}
	// Dinheiro BANCÁRIO: o banco cria o depósito do tomador (M1), não M0.
	// B5a: um unico `Money` desembolsado alimenta ativo (loans), passivo
	// (deposits), claim e divida do tomador - os dois lados do lancamento saem
	// do MESMO valor quantizado.
	bank->loans += disbursed;
	bank->deposits += disbursed;
	bank->loans_count += 1;
	if (claims_mode(ws)) {
		// R2b1: grava o credor no claim do tomador (servicing por banco).
		record_loan(ws, group->debt_claims, *bank, granted_units);
	}
	// D-139 (leva 2): o caixa do grupo é `Money` e recebe o MESMO `Money`
	// desembolsado (sem segunda quantização).
	group->cash += disbursed;
	group->debt += disbursed;
	group->credit_total += granted_units;
	if (out_amount != nullptr) {
		*out_amount = granted_units;
	}
	if (out_money != nullptr) {
		*out_money = disbursed;
	}
	if (out_bank_id != nullptr) {
		*out_bank_id = bank->id;
	}
	return true;
}

bool lend_city(WorldState& ws, const std::string& city_id, double amount,
		double* out_amount, std::string* error) {
	if (out_amount != nullptr) {
		*out_amount = 0.0;
	}
	const Policy pol = effective_policy(ws);
	if (!pol.enabled) {
		if (error != nullptr) {
			*error = "credito desligado";
		}
		return false;
	}
	if (!(amount > 0.0) || !std::isfinite(amount)) {
		if (error != nullptr) {
			*error = "valor invalido";
		}
		return false;
	}
	City* city = nullptr;
	for (City& row : ws.cities) {
		if (row.id == city_id) {
			city = &row;
			break;
		}
	}
	if (city == nullptr) {
		if (error != nullptr) {
			*error = "cidade desconhecida";
		}
		return false;
	}
	// R2b1: com depositos, o banco e' escolhido por taxa/capacidade entre os
	// papeis PRESENTES da nacao (nao ha mais monopolio publico). Se a cidade
	// ja tem divida com um credor E esse credor segue presente com capacidade,
	// o novo desembolso continua nele para o par tomador<->banco seguir unico
	// no servico; sem divida, sem capacidade ou banco absorvido, compete.
	Bank* bank = nullptr;
	if (claims_mode(ws)) {
		for (BankLoan& claim : city->firm_debt_claims) {
			if (port_to_double(claim.principal) + claim.arrears > 1e-9) {
				const auto found = ws.banks.find(claim.bank_id);
				if (found != ws.banks.end()
						&& credit_bank_present(found->second)
						&& capacity(ws, found->second) > 1e-9) {
					bank = &found->second;
				}
				break;
			}
		}
		if (bank == nullptr) {
			bank = choose_credit_bank(ws, city->nation);
			if (bank == nullptr) {
				if (error != nullptr) {
					*error = "sem capacidade de credito";
				}
				return false;
			}
		}
	}
	if (bank == nullptr) {
		// C4 (D-110): sem depositos, o credito de giro usa o banco PUBLICO
		// que JA existe (caminho de hoje, bit a bit).
		bank = find_mut(ws, city->nation, kRolePublic);
		// R2c (QA t206): uma casca liquidada/absorvida nao pode receber
		// credito novo. `no_data` continua valendo: e' o banco de dado
		// ausente do C4 legado (nao uma casca pos-resolucao).
		if (bank != nullptr && (!bank->absorbed_into.empty()
				|| bank->name_status == "none")) {
			bank = nullptr;
		}
	}
	if (bank == nullptr) {
		if (error != nullptr) {
			*error = "nacao sem banco publico";
		}
		return false;
	}
	const double tightening = bank_crisis::credit_factor(ws, *bank);
	double granted = amount * std::clamp(tightening, 0.0, 1.0);
	if (claims_mode(ws)) {
		// R2b2: a capacidade NOVA do banco limita o desembolso.
		granted = std::min(granted, capacity(ws, *bank));
	}
	if (granted <= 1e-9) {
		if (error != nullptr) {
			*error = "credito cortado pelo capital do banco";
		}
		return false;
	}
	// Dinheiro BANCÁRIO: depósito do tomador (M1), não M0.
	// B5a: um unico `Money` desembolsado alimenta ativo, passivo, claim e a
	// divida agregada da cidade.
	const Money disbursed = port_to_money(granted);
	const double granted_units = port_to_double(disbursed);
	bank->loans += disbursed;
	bank->deposits += disbursed;
	bank->loans_count += 1;
	if (claims_mode(ws)) {
		record_loan(ws, city->firm_debt_claims, *bank, granted_units);
	}
	city->firm_receive(granted_units);
	// B5e: a divida agregada recebe o MESMO `Money` desembolsado (sem porta).
	city->firm_debt += disbursed;
	city->firm_credit_total += granted_units;
	if (out_amount != nullptr) {
		*out_amount = granted_units;
	}
	return true;
}

Money receive_harvest_interest(WorldState& ws, const std::string& nation,
		Money amount, const std::string& bank_id) {
	if (amount.ticks <= 0) {
		return Money{};
	}
	Bank* bank = nullptr;
	if (!bank_id.empty()) {
		const auto found = ws.banks.find(bank_id);
		if (found != ws.banks.end()
				&& found->second.absorbed_into.empty()
				&& found->second.name_status != "none") {
			bank = &found->second;
		}
	}
	if (bank == nullptr && claims_mode(ws)) {
		// R2b1: o juro da safra vai ao banco escolhido pela competicao (o
		// mesmo criterio de taxa/capacidade do credito), nao ao publico fixo.
		bank = choose_credit_bank(ws, nation);
	}
	if (bank == nullptr) {
		bank = find_mut(ws, nation, kRolePublic);
		// R2c (QA t206): o juro da safra nao credita casca morta.
		if (bank != nullptr && (!bank->absorbed_into.empty()
				|| bank->name_status == "none")) {
			bank = nullptr;
		}
	}
	if (bank == nullptr) {
		return Money{};
	}
	// B7/D-139: o tomador quantizou o juro UMA vez; o banco credita o MESMO
	// `Money` no caixa (tambem `Money` na leva 3) e no acumulador do manifesto.
	// Nenhuma segunda conversao no caminho.
	bank->cash += amount;
	bank->harvest_interest += amount;
	return amount;
}

} // namespace bank
} // namespace ogs
