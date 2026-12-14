// Módulo de domínio: SEMEADURA e consultas — identidade dos papéis
// (`role_key`, `role_from_key`, `bank_id`), criação e busca (`ensure`, `find`,
// `find_id`), definições do dado (`apply_definitions`, `declared_share`,
// `merge_into`), a migração do load (`rebuild_claims_after_load`), o capital
// semeado no dia 0 (`seed_capital`) e as consultas de estado (`equity`,
// `retained`, `total_deposits`, `totals`, `total_group_debt`,
// `total_group_arrears`, `deposits_total`, `claim_of`).
// F9.2: funções movidas verbatim de `bank.cpp` (split do bloco Dinheiro).
#include "../../bank.h"


#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "money_internal.h"

namespace ogs {
namespace bank {

namespace {

// Funde um banco no outro conservando TODOS os valores (nada some): usado
// quando o dado diz que não há banco estrangeiro na nação.
void merge_into(Bank& into, const Bank& from) {
	into.loans += from.loans;
	into.arrears += from.arrears;
	into.deposits += from.deposits;
	into.deposits_funding += from.deposits_funding;
	into.capital_target += from.capital_target;
	into.capital_ratio_target = std::max(into.capital_ratio_target,
		from.capital_ratio_target);
	into.seed_scale = std::max(into.seed_scale, from.seed_scale);
	into.reference_scale = std::max(into.reference_scale,
		from.reference_scale);
	into.gov_bonds += from.gov_bonds;
	if (into.charter.empty() || into.charter == "no_data") {
		into.charter = from.charter;
	}
	into.bc_borrowing += from.bc_borrowing;
	into.cash += from.cash;
	into.capital += from.capital;
	into.interest_income += from.interest_income;
	into.interest_expense += from.interest_expense;
	into.writeoffs += from.writeoffs;
	into.dividends += from.dividends;
	into.remittance += from.remittance;
	into.remittance_origin += from.remittance_origin;
	into.harvest_interest += from.harvest_interest;
	into.defaults += from.defaults;
	into.loans_count += from.loans_count;
	into.last_default_day = std::max(into.last_default_day,
		from.last_default_day);
	into.last_dividend_day = std::max(into.last_dividend_day,
		from.last_dividend_day);
	// C6 (D-114): estado de crise tambem e' conservado na fusao por definicao
	// (0 no mundo novo; so importa se o dado mudar no meio de uma crise).
	into.confidence = std::min(into.confidence, from.confidence);
	into.run_withdrawn += from.run_withdrawn;
	into.run_cash += from.run_cash;
	into.run_public += from.run_public;
	into.lolr_borrowed += from.lolr_borrowed;
	into.lolr_interest += from.lolr_interest;
	into.insured_payout += from.insured_payout;
	into.bailin_cut += from.bailin_cut;
	into.treasury_rescue += from.treasury_rescue;
	into.capital_flight += from.capital_flight;
}

} // namespace

const char* role_key(int role) {
	switch (role) {
	case kRolePublic:
		return "public";
	case kRolePrivate:
		return "private";
	case kRoleForeign:
		return "foreign";
	default:
		return "";
	}
}

int role_from_key(const std::string& key) {
	if (key == "public") {
		return kRolePublic;
	}
	if (key == "private") {
		return kRolePrivate;
	}
	if (key == "foreign") {
		return kRoleForeign;
	}
	return -1;
}

std::string bank_id(const std::string& nation, int role) {
	return nation + "/" + std::string(role_key(role));
}

const std::string& currency_of_nation(const WorldState& ws,
		const std::string& nation) {
	static const std::string kEmpty;
	for (const Currency& currency : ws.currencies) {
		for (const std::string& member : currency.nations) {
			if (member == nation) {
				return currency.code;
			}
		}
	}
	return kEmpty;
}

// R2b1 (fix A1): migracao do load. Save v44 antigo (e v43) nao traz
// `debt_claims`: a divida agregada existente e' atribuida ao credor que a
// regra de hoje escolheria (plano 7.4: `lender()` para grupos, banco publico
// para a cidade; deterministico e documentado). Claims ja' presentes sao
// mantidos; se a soma ficar abaixo do agregado (save parcial/misto), o gap
// vai ao credor de fallback para `Σclaims == agregado`. Nada de dinheiro e'
// criado: so' a atribuicao do ativo/passivo por credor.
void rebuild_claims_after_load(WorldState& ws) {
	if (!ws.banks_rework.enabled || !ws.banks_rework.deposits) {
		return;
	}
	const auto gap_to_claim = [](std::vector<BankLoan>& claims,
			const std::string& bank_id, double debt, double arrears) {
		const double gap_debt = debt;
		const double gap_arrears = arrears;
		if (gap_debt <= 1e-9 && gap_arrears <= 1e-9) {
			return;
		}
		BankLoan& claim = loan_claim(claims, bank_id);
		if (gap_debt > 0.0) {
			claim.principal += port_to_money(gap_debt);
		}
		if (gap_arrears > 0.0) {
			claim.arrears += gap_arrears;
		}
	};
	for (Group& group : ws.groups) {
		const double debt = std::max(0.0, port_to_double(group.debt));
		const double arrears = std::max(0.0, group.credit_arrears);
		if (debt + arrears <= 1e-9) {
			continue;
		}
		double sum_debt = 0.0;
		double sum_arrears = 0.0;
		for (const BankLoan& claim : group.debt_claims) {
			sum_debt += std::max(0.0, port_to_double(claim.principal));
			sum_arrears += std::max(0.0, claim.arrears);
		}
		if (sum_debt + sum_arrears <= 1e-9) {
			const Bank* bank = lender(ws, group);
			if (bank != nullptr) {
				gap_to_claim(group.debt_claims, bank->id, debt, arrears);
			}
			continue;
		}
		const double gap_debt = debt - sum_debt;
		const double gap_arrears = arrears - sum_arrears;
		if (gap_debt <= 1e-9 && gap_arrears <= 1e-9) {
			continue;
		}
		const Bank* bank = lender(ws, group);
		const std::string fallback = bank != nullptr ? bank->id
			: (group.debt_claims.empty() ? std::string()
				: group.debt_claims.front().bank_id);
		if (!fallback.empty()) {
			gap_to_claim(group.debt_claims, fallback,
				std::max(0.0, gap_debt), std::max(0.0, gap_arrears));
		}
	}
	for (City& city : ws.cities) {
		// B5e: agregado e claims sao `Money`; o gap e' comparado e somado
		// EXATO em ticks (o gap negativo, claim acima do agregado, nao e'
		// ajustado - como antes).
		const Money debt = std::max(Money{}, city.firm_debt);
		const double arrears = std::max(0.0, city.firm_credit_arrears);
		if (debt.ticks <= 0 && arrears <= 1e-9) {
			continue;
		}
		Money sum_debt{};
		double sum_arrears = 0.0;
		for (const BankLoan& claim : city.firm_debt_claims) {
			sum_debt += std::max(Money{}, claim.principal);
			sum_arrears += std::max(0.0, claim.arrears);
		}
		const Bank* public_bank = find(ws, city.nation, kRolePublic);
		if (sum_debt.ticks <= 0 && sum_arrears <= 1e-9) {
			if (public_bank != nullptr) {
				gap_to_claim(city.firm_debt_claims, public_bank->id,
					port_to_double(debt), arrears);
			}
			continue;
		}
		const Money gap_debt = debt - sum_debt;
		const double gap_arrears = arrears - sum_arrears;
		if (gap_debt.ticks <= 0 && gap_arrears <= 1e-9) {
			continue;
		}
		const std::string fallback = public_bank != nullptr
			? public_bank->id
			: (city.firm_debt_claims.empty() ? std::string()
				: city.firm_debt_claims.front().bank_id);
		if (!fallback.empty()) {
			gap_to_claim(city.firm_debt_claims, fallback,
				port_to_double(std::max(Money{}, gap_debt)),
				std::max(0.0, gap_arrears));
		}
	}
}

Bank& ensure(WorldState& ws, const std::string& nation, int role) {
	const std::string id = bank_id(nation, role);
	Bank& bank = ws.banks[id];
	if (bank.id.empty()) {
		bank.id = id;
		bank.nation = nation;
		bank.currency = currency_of_nation(ws, nation);
		bank.role = role;
		bank.owner_kind = role == kRolePublic ? "state"
			: (role == kRolePrivate ? "national" : "foreign");
		bank.name_status = "no_data";
		renormalize(ws, nation);
	}
	return bank;
}

Bank& ensure(WorldState& ws, const std::string& nation) {
	return ensure(ws, nation, kRolePublic);
}

const Bank* find(const WorldState& ws, const std::string& nation, int role) {
	const auto found = ws.banks.find(bank_id(nation, role));
	return found == ws.banks.end() ? nullptr : &found->second;
}

const Bank* find(const WorldState& ws, const std::string& nation) {
	if (const Bank* bank = find(ws, nation, kRolePublic)) {
		return bank;
	}
	for (const auto& row : ws.banks) {
		if (row.second.nation == nation) {
			return &row.second;
		}
	}
	return nullptr;
}

const Bank* find_id(const WorldState& ws, const std::string& id) {
	const auto found = ws.banks.find(id);
	return found == ws.banks.end() ? nullptr : &found->second;
}

double declared_share(const WorldState& ws, const std::string& nation,
		int role) {
	const Bank* bank = find(ws, nation, role);
	return bank == nullptr ? 0.0 : bank->share;
}

void apply_definitions(WorldState& ws, const std::vector<NameData>& defs) {
	for (const NameData& data : defs) {
		if (data.nation.empty()) {
			continue;
		}
		Bank& pub = ensure(ws, data.nation, kRolePublic);
		pub.name = data.public_name;
		pub.name_status = data.public_present && !data.public_name.empty()
			? "present" : "no_data";
		Bank& pri = ensure(ws, data.nation, kRolePrivate);
		pri.name = data.private_name;
		pri.name_status = data.private_present && !data.private_name.empty()
			? "present" : "no_data";
		const bool wants_foreign = data.foreign_present
			&& !data.foreign_origin.empty();
		const auto existing = ws.banks.find(bank_id(data.nation, kRoleForeign));
		if (wants_foreign) {
			Bank& fgn = ensure(ws, data.nation, kRoleForeign);
			fgn.name = data.foreign_name;
			fgn.name_status = data.foreign_present
				&& !data.foreign_name.empty() ? "present" : "no_data";
			fgn.owner_nation = data.foreign_origin;
		} else if (existing != ws.banks.end()) {
			// Sem estrangeiro no dado: funde no privado conservando valores.
			merge_into(pri, existing->second);
			ws.banks.erase(existing);
		}
		renormalize(ws, data.nation);
	}
}

double equity(const Bank& bank) {
	return port_to_double(bank.cash) + port_to_double(bank.loans)
		+ bank.arrears
		- bank.bc_borrowing - port_to_double(bank.deposits)
		- port_to_double(bank.deposits_funding);
}

double retained(const Bank& bank) {
	return equity(bank) - port_to_double(bank.capital);
}

double total_deposits(const Bank& bank) {
	return std::max(0.0, port_to_double(bank.deposits))
		+ std::max(0.0, port_to_double(bank.deposits_funding));
}

Totals totals(const WorldState& ws) {
	Totals out;
	for (const auto& row : ws.banks) {
		const Bank& bank = row.second;
		out.loans += port_to_double(bank.loans);
		out.arrears += bank.arrears;
		out.deposits += port_to_double(bank.deposits);
		out.deposits_funding += port_to_double(bank.deposits_funding);
		out.capital_target += bank.capital_target;
		out.bc_borrowing += bank.bc_borrowing;
		out.cash += port_to_double(bank.cash);
		out.capital += port_to_double(bank.capital);
		out.writeoffs += bank.writeoffs;
		out.interest_income += bank.interest_income;
		out.interest_expense += bank.interest_expense;
		out.dividends += bank.dividends;
		out.remittance += bank.remittance;
		out.remittance_origin += bank.remittance_origin;
		// B7: o acumulador e' `Money`; o agregado de diagnostico (`Totals`)
		// continua `double` e le pela porta uma vez.
		out.harvest_interest += port_to_double(bank.harvest_interest);
		out.defaults += bank.defaults;
		out.loans_count += bank.loans_count;
		out.equity += equity(bank);
		out.retained += retained(bank);
		out.banks += 1;
	}
	const double assets = out.loans + out.arrears;
	out.capital_ratio = assets > 1e-9 ? out.equity / assets : 0.0;
	out.paid_in_ratio = assets > 1e-9 ? out.capital / assets : 0.0;
	return out;
}

double total_group_debt(const WorldState& ws) {
	double total = 0.0;
	for (const Group& group : ws.groups) {
		total += port_to_double(group.debt);
	}
	return total;
}

double total_group_arrears(const WorldState& ws) {
	double total = 0.0;
	for (const Group& group : ws.groups) {
		total += group.credit_arrears;
	}
	return total;
}

double deposits_total(const WorldState& ws) {
	double total = 0.0;
	for (const auto& row : ws.banks) {
		total += std::max(0.0, port_to_double(row.second.deposits));
	}
	return total;
}

double claim_of(const WorldState& ws, const std::string& bank_id) {
	double total = 0.0;
	for (const City& city : ws.cities) {
		if (const City::BankAccount* account = find_account(city, bank_id)) {
			total += std::max(0.0, port_to_double(account->firm))
				+ std::max(0.0, port_to_double(account->service));
		}
	}
	for (const Group& group : ws.groups) {
		if (group.deposit_bank_id == bank_id) {
			total += std::max(0.0, port_to_double(group.bank_deposit));
		}
	}
	return total;
}

void seed_capital(WorldState& ws) {
	const BanksRework& br = ws.banks_rework;
	if (!br.enabled || !br.capital || !br.seed_enabled) {
		return;
	}
	if (br.seed_source == "loaded_save") {
		return;
	}
	if (br.seeded) {
		return;
	}
	if (!ws.bank_seed.loaded || ws.bank_seed.nations.empty()) {
		ws.banks_rework.seed_source = "no_model_gdp";
		return;
	}
	const double target_ratio = ws.bank_seed.capital_to_loans_target > 0.0
		? ws.bank_seed.capital_to_loans_target : 0.10;
	for (const auto& row : ws.bank_seed.nations) {
		const std::string& nation = row.first;
		const BankSeedRow& seed = row.second;
		const double model_target = target_ratio * std::max(0.0, seed.steady_loans);
		const double reference_target = seed.reference_target > 0.0
			? seed.reference_target
			: (seed.has_capital_pct_gdp
				? seed.capital_pct_gdp * std::max(0.0, seed.model_gdp_annual)
				: 0.0);
		// Papéis presentes SOMENTE (`present`); none/no_data nunca capitaliza.
		std::vector<Bank*> present;
		std::vector<double> present_weight;
		double weight_sum = 0.0;
		for (const int role : {kRolePublic, kRolePrivate, kRoleForeign}) {
			Bank* bank = find_mut(ws, nation, role);
			if (bank == nullptr || !bank_present(*bank)) {
				if (bank != nullptr) {
					bank->charter = bank->name_status == "none"
						? "none" : "no_data";
					bank->seed_scale = 0.0;
					bank->reference_scale = 0.0;
					bank->capital_target = 0.0;
				}
				continue;
			}
			// `bank.share` fica com a renormalizacao da C4/C5 (soma 1 sobre as
			// LINHAS de banco existentes, inclusive `no_data`): a C5 rateia as
			// acoes do grupo por ela. O seed usa o peso local so para o alvo.
			const double weight = role == kRolePublic ? kSharePublic
				: (role == kRolePrivate ? kSharePrivate : kShareForeign);
			weight_sum += weight;
			present.push_back(bank);
			present_weight.push_back(weight);
		}
		if (present.empty() || weight_sum <= 1e-9) {
			continue;
		}
		for (std::size_t slot = 0; slot < present.size(); ++slot) {
			Bank* bank = present[slot];
			bank->capital_target = model_target * present_weight[slot]
				/ weight_sum;
			bank->capital_ratio_target = br.dividend_target_ratio;
			bank->charter = "declared";
			bank->seed_scale = 0.0;
			bank->reference_scale = 0.0;
			bank->public_cap_deferred.clear();
		}
		// P1: privado no dia 0 (realocacao das familias); publico = 0 no dia 0
		// (o Tesouro nasce vazio e a capitalizacao entra no fecho mensal);
		// estrangeiro = 0.
		if (Bank* private_bank = find_mut(ws, nation, kRolePrivate)) {
			if (bank_present(*private_bank)
					&& private_bank->capital_target > 1e-9) {
				const double want = private_bank->capital_target;
				const Money paid = pay_from_households(ws, nation,
					port_to_money(want));
				if (paid.ticks > 0) {
					// B5a: caixa e capital com o MESMO valor quantizado.
					private_bank->cash += paid;
					private_bank->capital += paid;
				}
				private_bank->seed_scale = want > 0.0
					? paid.to_units_double() / want : 0.0;
			}
		}
		for (Bank* bank : present) {
			if (bank->role == kRolePrivate) {
				continue;
			}
			bank->seed_scale = 0.0;
		}
		if (reference_target > 0.0) {
			for (Bank* bank : present) {
				const double role_reference = reference_target * bank->share;
				if (role_reference > 1e-9) {
					bank->reference_scale = role_reference > 1e-9
						? port_to_double(bank->capital) / role_reference
						: 0.0;
				}
			}
		}
	}
	ws.banks_rework.seed_source = "world_new";
	ws.banks_rework.seeded = true;
}

} // namespace bank
} // namespace ogs
