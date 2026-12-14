// R2b1 - implementacao do deposito liquido (docs/economy/rework/R2_plano.md
// 4.3/4.4). Tudo aqui e' caixa <-> claim do MESMO banco: nenhuma soma muda
// `money_total` e `S claims == S D_f` continua exato.

#include "../../deposit.h"

#include "../../bank.h"
#include "../../world_state.h"

#include <algorithm>
#include <string>

namespace ogs {
namespace deposit {

namespace {

constexpr double kEps = 1e-9;

bool active(const WorldState& ws) {
	return ws.banks_rework.enabled && ws.banks_rework.deposits;
}

const Bank* find_bank(const WorldState& ws, const std::string& id) {
	if (id.empty()) {
		return nullptr;
	}
	const auto found = ws.banks.find(id);
	return found == ws.banks.end() ? nullptr : &found->second;
}

Bank* find_bank_mut(WorldState& ws, const std::string& id) {
	if (id.empty()) {
		return nullptr;
	}
	const auto found = ws.banks.find(id);
	return found == ws.banks.end() ? nullptr : &found->second;
}

// Parcela do claim coberta pelo caixa do banco, pro rata entre TODOS os
// depositantes de funding (o mesmo `bank.cash` lastreia D_f).
double covered(const Bank& bank, double claim) {
	if (!(claim > kEps)) {
		return 0.0;
	}
	const double funding = std::max(0.0,
		port_to_double(bank.deposits_funding));
	if (funding <= kEps) {
		return 0.0;
	}
	const double cash = std::max(0.0, port_to_double(bank.cash));
	return std::min(claim, cash * std::min(1.0, claim / funding));
}

// R2b1 (fix A3): o saque que deixa o caixa ABAIXO do piso de liquidez acende
// o sinal da C6. Nao bloqueia/adia o pagamento (contrato 4.3/4.4: "nao
// bloqueia o pagamento, registra"); conta no maximo uma violacao por dia.
void signal_liquidity(WorldState& ws, Bank& bank) {
	if (port_to_double(bank.cash) + kEps
			>= bank::liquidity_floor(ws, bank)) {
		return;
	}
	if (bank.last_liquidity_floor_breach_day == ws.day) {
		return;
	}
	bank.liquidity_floor_breaches += 1;
	bank.last_liquidity_floor_breach_day = ws.day;
}

} // namespace

void link(WorldState& ws) {
	for (City& city : ws.cities) {
		city.ws_link = &ws;
	}
	for (Group& group : ws.groups) {
		group.ws_link = &ws;
	}
}

double liquid_city(const WorldState& ws, const City& city, bool firm) {
	if (!active(ws)) {
		return 0.0;
	}
	double total = 0.0;
	for (const City::BankAccount& account : city.bank_accounts) {
		const Bank* bank = find_bank(ws, account.bank_id);
		if (bank == nullptr) {
			continue;
		}
		total += covered(*bank, firm ? port_to_double(account.firm)
			: port_to_double(account.service));
	}
	return std::max(0.0, total);
}

double liquid_group(const WorldState& ws, const Group& group) {
	if (!active(ws) || !(port_to_double(group.bank_deposit) > kEps)) {
		return 0.0;
	}
	const Bank* bank = find_bank(ws, group.deposit_bank_id);
	if (bank == nullptr) {
		return 0.0;
	}
	return covered(*bank, port_to_double(group.bank_deposit));
}

double withdraw_city(WorldState& ws, City& city, bool firm, double want) {
	if (!active(ws) || !(want > kEps)) {
		return 0.0;
	}
	double left = want;
	double paid = 0.0;
	for (City::BankAccount& account : city.bank_accounts) {
		if (left <= kEps) {
			break;
		}
		Bank* bank = find_bank_mut(ws, account.bank_id);
		if (bank == nullptr) {
			continue;
		}
		Money& claim = firm ? account.firm : account.service;
		const double claim_units = std::max(0.0, port_to_double(claim));
		const double x = std::min({ left, claim_units,
			covered(*bank, claim_units) });
		if (!(x > kEps)) {
			continue;
		}
		// B5a: um unico `Money` (ticks) alimenta os dois lados do lancamento -
		// claim, D_f e caixa do banco saem pelo MESMO valor quantizado.
		const Money ticks = port_to_money(x);
		const double paid_units = port_to_double(ticks);
		claim -= ticks;
		if (claim.ticks < 0) {
			claim = Money{};
		}
		bank->cash = std::max(Money{}, bank->cash - ticks);
		bank->deposits_funding -= ticks;
		if (bank->deposits_funding.ticks < 0) {
			bank->deposits_funding = Money{};
		}
		if (firm) {
			city.firm_sub += ticks;
			city.firm_cash = city.firm_sub;
		} else {
			city.service_sub += ticks;
			city.service_cash = city.service_sub;
		}
		city.private_cash += ticks;
		left -= paid_units;
		paid += paid_units;
		signal_liquidity(ws, *bank);
	}
	return paid;
}

double withdraw_group(WorldState& ws, Group& group, double want) {
	if (!active(ws) || !(want > kEps)
			|| !(port_to_double(group.bank_deposit) > kEps)) {
		return 0.0;
	}
	Bank* bank = find_bank_mut(ws, group.deposit_bank_id);
	if (bank == nullptr) {
		return 0.0;
	}
	const double claim_units = std::max(0.0,
		port_to_double(group.bank_deposit));
	const double x = std::min({ std::max(0.0, want), claim_units,
		covered(*bank, claim_units) });
	if (!(x > kEps)) {
		return 0.0;
	}
	// B5a: claim, D_f e caixa do banco com o MESMO valor quantizado.
	const Money ticks = port_to_money(x);
	const double paid_units = port_to_double(ticks);
	group.bank_deposit -= ticks;
	if (group.bank_deposit.ticks < 0) {
		group.bank_deposit = Money{};
	}
	bank->cash = std::max(Money{}, bank->cash - ticks);
	bank->deposits_funding -= ticks;
	if (bank->deposits_funding.ticks < 0) {
		bank->deposits_funding = Money{};
	}
	group.cash += ticks;
	signal_liquidity(ws, *bank);
	return paid_units;
}

} // namespace deposit
} // namespace ogs
