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
#include "../../monetary.h"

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
	const double loans = std::max(0.0, bank.loans);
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
	claim.principal += amount;
	claim.rate_add = offer_rate(ws, bank) - loan_rate(ws, bank.nation);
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
		? std::max(0.0, equity(bank) / target - std::max(0.0, bank.loans))
		: 1e18;
	const double min_reserve = std::max(0.0,
		br.liquidity_min_reserve_ratio);
	const double liquidity_headroom = min_reserve > 1e-9
		? std::max(0.0, std::max(0.0, bank.cash) / min_reserve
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
		const double* limit_override, double min_amount) {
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
	// §12.3.2 (tudo ou nada): abaixo do mínimo o empréstimo NÃO é tomado e
	// nada é mutado (divida sem o ativo de volta é o pior dos dois mundos).
	if (min_amount > 0.0 && granted + 1e-9 < min_amount) {
		if (error != nullptr) {
			*error = "abaixo do minimo (tudo ou nada)";
		}
		return false;
	}
	// Dinheiro BANCÁRIO: o banco cria o depósito do tomador (M1), não M0.
	bank->loans += granted;
	bank->deposits += granted;
	bank->loans_count += 1;
	if (claims_mode(ws)) {
		// R2b1: grava o credor no claim do tomador (servicing por banco).
		record_loan(ws, group->debt_claims, *bank, granted);
	}
	group->cash += granted;
	group->debt += granted;
	group->credit_total += granted;
	if (out_amount != nullptr) {
		*out_amount = granted;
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
			if (claim.principal + claim.arrears > 1e-9) {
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
	bank->loans += granted;
	bank->deposits += granted;
	bank->loans_count += 1;
	if (claims_mode(ws)) {
		record_loan(ws, city->firm_debt_claims, *bank, granted);
	}
	city->firm_receive(granted);
	city->firm_debt += granted;
	city->firm_credit_total += granted;
	if (out_amount != nullptr) {
		*out_amount = granted;
	}
	return true;
}

double receive_harvest_interest(WorldState& ws, const std::string& nation,
		double amount, const std::string& bank_id) {
	if (!(amount > 0.0) || !std::isfinite(amount)) {
		return 0.0;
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
		return 0.0;
	}
	bank->cash += amount;
	bank->harvest_interest += amount;
	return amount;
}

} // namespace bank
} // namespace ogs
