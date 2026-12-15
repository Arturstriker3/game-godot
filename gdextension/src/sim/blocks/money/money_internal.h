// Helpers compartilhados do bloco Dinheiro (F9.2 — `bank.cpp` separado em
// `bank_credit.cpp`, `bank_capital.cpp`, `bank_seed.cpp` e `bank_period.cpp`).
// Antes viviam no namespace anônimo de `bank.cpp`; como mais de uma TU usa os
// mesmos nomes, a definição passa a ser UMA só aqui (`inline`, sem ODR).
// Precedente: `market_internal.h` (F8.2/F8.4), `consumption_internal.h` (F7.1),
// `logistics_internal.h` (F3.2) e `production_internal.h` (F5.1).
// F9.2: os corpos são os de hoje, byte a byte — só ganharam `inline` para
// caber no header. Nenhum foi renomeado, reordenado ou alterado.
#ifndef OGS_SIM_BLOCKS_MONEY_MONEY_INTERNAL_H
#define OGS_SIM_BLOCKS_MONEY_MONEY_INTERNAL_H

#include "../../bank.h"


#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ogs {
namespace bank {

inline Policy effective_policy(const WorldState& ws) {
	Policy out;
	out.enabled = ws.bank_credit_enabled;
	out.spread = ws.bank_spread > 0.0 ? ws.bank_spread : kSpreadDefault;
	out.leverage_cap = ws.bank_leverage_cap > 0.0 ? ws.bank_leverage_cap
		: kLeverageCapDefault;
	out.interest_cover = ws.bank_interest_cover > 0.0
		? ws.bank_interest_cover : kInterestCoverDefault;
	out.default_days = ws.bank_default_days > 0 ? ws.bank_default_days
		: kDefaultDaysDefault;
	out.interest_arrears_days = ws.bank_interest_arrears_days > 0
		? ws.bank_interest_arrears_days : kInterestArrearsDaysDefault;
	out.repay_share = ws.bank_repay_share > 0.0 ? ws.bank_repay_share
		: kRepayShareDefault;
	out.dividend_payout = kDividendPayoutDefault;
	return out;
}

// Maior cidade da nação (o "tesouro nacional" do modelo): o orçamento dela
// paga o capital do banco público, como a cidade do cofre paga o ouro.
inline City* treasury_city(WorldState& ws, const std::string& nation) {
	City* best = nullptr;
	for (City& city : ws.cities) {
		if (city.nation != nation) {
			continue;
		}
		if (best == nullptr
				|| city.simulation_population > best->simulation_population) {
			best = &city;
		}
	}
	return best;
}

inline Bank* find_mut(WorldState& ws, const std::string& nation, int role) {
	const auto found = ws.banks.find(bank_id(nation, role));
	return found == ws.banks.end() ? nullptr : &found->second;
}

// FNV-1a estável: o tomador de cada grupo não pode mudar entre processos nem
// entre save/load (o hash da libc não é estável por implementação).
inline std::uint64_t stable_hash(const std::string& text) {
	std::uint64_t hash = 1469598103934665603ULL;
	for (const char c : text) {
		hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
		hash *= 1099511628211ULL;
	}
	return hash;
}

// Participações declaradas: com estrangeiro 0,45/0,40/0,15; sem estrangeiro
// 0,55/0,45 (0,55/0,45 do doc §3). Renormaliza entre os papéis EXISTENTES.
inline void renormalize(WorldState& ws, const std::string& nation) {
	Bank* pub = find_mut(ws, nation, kRolePublic);
	Bank* pri = find_mut(ws, nation, kRolePrivate);
	Bank* fgn = find_mut(ws, nation, kRoleForeign);
	// C6 (D-114): papel absorvido pelo banco publico fica como CASCA (share 0)
	// e nao volta a participar do sorteio de tomador quando as definicoes sao
	// reaplicadas depois de um save.
	// R2c: o mesmo vale para o papel LIQUIDADO/DESERTO (`name_status="none"`,
	// sem `absorbed_into`): a participacao sai do sorteio e a fatia restante e
	// renormalizada entre os bancos presentes. Sem isso um papel criado depois
	// aloca so `20 % x soma das shares` aos bancos e fica com acoes sem dono.
	const auto active = [](Bank* bank) {
		return bank != nullptr && bank->absorbed_into.empty()
			&& bank->name_status != "none";
	};
	for (Bank* bank : {pub, pri, fgn}) {
		if (bank != nullptr && !active(bank)) {
			bank->share = 0.0;
		}
	}
	const int count = (active(pub) ? 1 : 0) + (active(pri) ? 1 : 0)
		+ (active(fgn) ? 1 : 0);
	if (count == 0) {
		return;
	}
	if (count == 1) {
		Bank* only = active(pub) ? pub : (active(pri) ? pri : fgn);
		only->share = 1.0;
		return;
	}
	// R2c (QA t206): TODOS os pares seguem o mesmo peso declarado, nao um
	// caso a caso. Com o estrangeiro presente os pesos sao 0,45/0,40/0,15;
	// sem ele, 0,55/0,45 (doc §3). Normalizar entre os papeis ATIVOS fecha 1
	// em qualquer combinacao restante (publico+privado, publico+estrangeiro,
	// privado+estrangeiro) e nunca deixa a share antiga do papel removido.
	const bool with_foreign = active(fgn);
	const double wp = active(pub)
		? (with_foreign ? kSharePublic : 0.55) : 0.0;
	const double wq = active(pri)
		? (with_foreign ? kSharePrivate : 0.45) : 0.0;
	const double wf = with_foreign ? kShareForeign : 0.0;
	const double total = wp + wq + wf;
	if (total <= 0.0) {
		return;
	}
	if (active(pub)) {
		pub->share = wp / total;
	}
	if (active(pri)) {
		pri->share = wq / total;
	}
	if (active(fgn)) {
		fgn->share = wf / total;
	}
}

// Claim de divida do tomador por credor (ordenado por bank_id).
inline BankLoan& loan_claim(std::vector<BankLoan>& claims, const std::string& id) {
	auto found = std::lower_bound(claims.begin(), claims.end(), id,
		[](const BankLoan& claim, const std::string& bank_id) {
			return claim.bank_id < bank_id;
		});
	if (found != claims.end() && found->bank_id == id) {
		return *found;
	}
	BankLoan claim;
	claim.bank_id = id;
	return *claims.insert(found, claim);
}

inline const BankLoan* find_loan(const std::vector<BankLoan>& claims,
		const std::string& id) {
	const auto found = std::lower_bound(claims.begin(), claims.end(), id,
		[](const BankLoan& claim, const std::string& bank_id) {
			return claim.bank_id < bank_id;
		});
	return found != claims.end() && found->bank_id == id ? &*found : nullptr;
}

inline BankLoan* find_loan_mut(std::vector<BankLoan>& claims,
		const std::string& id) {
	auto found = std::lower_bound(claims.begin(), claims.end(), id,
		[](const BankLoan& claim, const std::string& bank_id) {
			return claim.bank_id < bank_id;
		});
	return found != claims.end() && found->bank_id == id ? &*found : nullptr;
}

inline bool claims_mode(const WorldState& ws) {
	return ws.banks_rework.enabled && ws.banks_rework.deposits;
}

// Capital pago pelas famílias da nação: sai da poupança das cidades na ordem
// de tamanho, CONSERVADO. A poupança tem duas camadas (`pop.savings` é
// reconstruída de `pop.stratum_savings` na renda do dia): debitar só o escalar
// faria o dinheiro voltar — as duas andam juntas.
inline Money debit_households(Pop& pop, Money amount) {
	const Money total = household_savings_sum(pop);
	if (total.ticks <= 0 || amount.ticks <= 0) {
		return Money{};
	}
	const Money take = amount.ticks < total.ticks ? amount : total;
	std::vector<double> weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		weights[static_cast<std::size_t>(s)] =
			std::max(Money{}, pop.stratum_savings[s]).to_units_double();
	}
	const std::vector<Money> parts = split_largest_remainder(take, weights);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_savings[s] = std::max(Money{},
			pop.stratum_savings[s] - parts[static_cast<std::size_t>(s)]);
	}
	pop.savings = household_savings_sum(pop);
	return take;
}

inline Money pay_from_households(WorldState& ws, const std::string& nation,
		Money amount) {
	std::vector<City*> cities;
	for (City& city : ws.cities) {
		if (city.nation == nation) {
			cities.push_back(&city);
		}
	}
	std::sort(cities.begin(), cities.end(), [](const City* a, const City* b) {
		if (a->simulation_population != b->simulation_population) {
			return a->simulation_population > b->simulation_population;
		}
		return a->id < b->id;
	});
	Money paid = Money{};
	for (City* city : cities) {
		if (paid.ticks >= amount.ticks) {
			break;
		}
		paid += debit_households(city->pop, amount - paid);
	}
	return paid;
}

inline bool bank_present(const Bank& bank) {
	return bank.name_status == "present" && bank.absorbed_into.empty();
}

inline const City::BankAccount* find_account(const City& city,
		const std::string& bank_id) {
	auto found = std::lower_bound(city.bank_accounts.begin(),
		city.bank_accounts.end(), bank_id,
		[](const City::BankAccount& account, const std::string& id) {
			return account.bank_id < id;
		});
	return found != city.bank_accounts.end() && found->bank_id == bank_id
		? &*found : nullptr;
}

} // namespace bank
} // namespace ogs

#endif  // OGS_SIM_BLOCKS_MONEY_MONEY_INTERNAL_H
