// Módulo de domínio: CAPITAL e contas de depósito — injeção de capital
// (`inject_capital`), alvo e piso de capital (`deposit_claims_total`,
// `liquidity_floor`), fecho mensal do capital público
// (`capitalize_public_monthly`), participações (`refresh_shares`), realocação
// dos claims quando um banco sai (`reassign_claims`, `reassign_debt_claims`) e
// o sweep/alocação dos depósitos de funding (`sweep_deposits`,
// `allocate_deposits_monthly`, `cut_funding_claims`) com as contas
// cidade↔banco que ele usa (`account_of`, `deposit_bank_scores`,
// `choose_deposit_bank`, `sweep_city_sub`).
// F9.2: funções movidas verbatim de `bank.cpp` (split do bloco Dinheiro).
#include "../../bank.h"

#include "../../balance.h"
#include "../../bop.h"
#include "../../deposit.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "money_internal.h"

namespace ogs {
namespace bank {

double inject_capital(WorldState& ws, const std::string& nation, int role,
		double amount, double* out_paid, std::string* error) {
	if (out_paid != nullptr) {
		*out_paid = 0.0;
	}
	if (!(amount > 0.0) || !std::isfinite(amount)) {
		if (error != nullptr) {
			*error = "valor invalido";
		}
		return 0.0;
	}
	if (role < kRolePublic || role > kRoleForeign) {
		if (error != nullptr) {
			*error = "papel de banco desconhecido";
		}
		return 0.0;
	}
	double paid = 0.0;
	if (role == kRolePublic) {
		City* city = treasury_city(ws, nation);
		if (city == nullptr) {
			if (error != nullptr) {
				*error = "nacao sem cidade";
			}
			return 0.0;
		}
		paid = treasury::take_budget(*city, amount);
		if (paid <= 0.0) {
			if (error != nullptr) {
				*error = "orcamento insuficiente";
			}
			return 0.0;
		}
	} else if (role == kRolePrivate) {
		const Money households = pay_from_households(ws, nation,
			port_to_money(amount));
		if (households.ticks <= 0) {
			if (error != nullptr) {
				*error = "poupanca das familias insuficiente";
			}
			return 0.0;
		}
		paid = households.to_units_double();
	} else {
		// Capital estrangeiro: sai da posição do exterior (pode ser negativa
		// por desenho; a C1 já publica `external` assim). B5a: quantiza UMA
		// vez; o exterior debita o MESMO `Money` que vira caixa/capital.
		const Money foreign_money = port_to_money(amount);
		paid = port_to_double(foreign_money);
		// R3.0 (sonda): capital estrangeiro de banco (papel `foreign`).
		ws.r3.note("bank_foreign_capital", nation, paid);
		ws.foreign_cash -= foreign_money;
		// R3e: capital estrangeiro e' entrada de capital (KA +paid), financiada
		// pelo fantasma (dF = -paid; X cai).
		bop::note_x(ws, nation, "bank_foreign_capital", -paid, 0.0, paid);
	}
	Bank& bank = ensure(ws, nation, role);
	// B5a: caixa e claim do dono com o MESMO valor quantizado. No caminho
	// estrangeiro `paid` ja' e' o `port_to_double` de `foreign_money`, entao
	// esta porta devolve os mesmos ticks (sem segunda quantizacao efetiva).
	const Money injected = port_to_money(paid);
	paid = port_to_double(injected);
	bank.cash += injected;
	bank.capital += injected;
	if (out_paid != nullptr) {
		*out_paid = paid;
	}
	return paid;
}

double inject_capital(WorldState& ws, const std::string& nation, double amount,
		double* out_paid, std::string* error) {
	return inject_capital(ws, nation, kRolePublic, amount, out_paid, error);
}

namespace {

constexpr double kDaysPerMonth = 365.0 / 12.0;

City::BankAccount* account_of(City& city, const std::string& bank_id) {
	auto found = std::lower_bound(city.bank_accounts.begin(),
		city.bank_accounts.end(), bank_id,
		[](const City::BankAccount& account, const std::string& id) {
			return account.bank_id < id;
		});
	if (found != city.bank_accounts.end() && found->bank_id == bank_id) {
		return &*found;
	}
	City::BankAccount account;
	account.bank_id = bank_id;
	return &*city.bank_accounts.insert(found, account);
}

// Score do deposito por relacionamento + solidez + pendulo deterministico.
// Devolve os papeis PRESENTES da nacao que passam pelo piso de solidez, com
// o score declarado. A ordem segue `ws.banks` (mapa ordenado por id), entao
// o vetor e' deterministico. Usado pela escolha (maior score) e pela
// alocacao mensal normalizada (pesos).
std::vector<std::pair<Bank*, double>> deposit_bank_scores(
		WorldState& ws, const City& city, bool firm) {
	const BanksRework& br = ws.banks_rework;
	std::vector<Bank*> candidates;
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.nation != city.nation || !bank_present(bank)) {
			continue;
		}
		candidates.push_back(&bank);
	}
	std::vector<std::pair<Bank*, double>> scored;
	if (candidates.empty()) {
		return scored;
	}
	const auto solvency_of = [](const Bank& bank) {
		const double assets = port_to_double(bank.loans) + bank.arrears;
		if (assets <= 1e-9) {
			return 0.0;
		}
		return std::clamp(equity(bank) / assets, 0.0, 1.0);
	};
	// Solidez minima: quando ha algum banco acima do piso, os abaixo ficam
	// fora da alocacao (o piso de 8% declarado no bloco).
	bool any_solid = false;
	for (const Bank* bank : candidates) {
		if (solvency_of(*bank) >= br.alloc_min_capital_ratio) {
			any_solid = true;
			break;
		}
	}
	const double total_claim = std::max(1e-9, city.claim_total());
	const std::uint64_t month = static_cast<std::uint64_t>(
		std::max(0, ws.day) / static_cast<int>(kDaysPerMonth));
	for (Bank* bank : candidates) {
		const double sol = solvency_of(*bank);
		if (any_solid && sol < br.alloc_min_capital_ratio) {
			continue;
		}
		double relation = 0.0;
		if (const City::BankAccount* account =
				find_account(city, bank->id)) {
			relation = (std::max(0.0, port_to_double(account->firm))
				+ std::max(0.0, port_to_double(account->service)))
				/ total_claim;
		}
		const std::uint64_t roll = stable_hash(city.id + "|"
			+ std::string(role_key(bank->role)) + "|"
			+ std::to_string(month) + (firm ? "|f" : "|s"));
		const double unit = static_cast<double>(roll % 10000ULL) / 10000.0;
		const double pendulum = 1.0 - br.alloc_pendulum_month
			+ 2.0 * br.alloc_pendulum_month * unit;
		const double score = br.alloc_w_rel * relation
			+ br.alloc_w_sol * sol + br.alloc_w_pend * pendulum;
		scored.push_back({bank, score});
	}
	return scored;
}

// Escolhe o banco do deposito (maior score). Sem banco presente devolve
// nullptr (o caixa fica em casa).
Bank* choose_deposit_bank(WorldState& ws, const City& city, bool firm) {
	const std::vector<std::pair<Bank*, double>> scored =
		deposit_bank_scores(ws, city, firm);
	Bank* best = nullptr;
	double best_score = -1.0e300;
	for (const auto& row : scored) {
		Bank* bank = row.first;
		const double score = row.second;
		if (best == nullptr || score > best_score
				|| (score == best_score && bank->id < best->id)) {
			best = bank;
			best_score = score;
		}
	}
	return best;
}

// Move caixa do setor privado da cidade para o banco e cria o claim.
void sweep_city_sub(WorldState& ws, City& city, bool firm, double amount) {
	if (amount <= 1e-9) {
		return;
	}
	Bank* bank = choose_deposit_bank(ws, city, firm);
	if (bank == nullptr) {
		return;
	}
	const double value = std::min(amount,
		firm ? std::max(0.0, port_to_double(city.firm_sub))
			: std::max(0.0, port_to_double(city.service_sub)));
	if (value <= 1e-9) {
		return;
	}
	City::BankAccount* account = account_of(city, bank->id);
	// B5a: o claim, o caixa que o lastreia e D_f com o MESMO valor quantizado.
	const Money ticks = port_to_money(value);
	const double moved = port_to_double(ticks);
	if (firm) {
		account->firm += ticks;
		city.firm_sub = std::max(Money{}, city.firm_sub - ticks);
		city.firm_cash = city.firm_sub;
	} else {
		account->service += ticks;
		city.service_sub = std::max(Money{}, city.service_sub - ticks);
		city.service_cash = city.service_sub;
	}
	city.private_cash = std::max(Money{}, city.private_cash - ticks);
	bank->cash += ticks;
	bank->deposits_funding += ticks;
}

} // namespace

double deposit_claims_total(const WorldState& ws) {
	double total = 0.0;
	for (const City& city : ws.cities) {
		total += city.claim_total();
	}
	for (const Group& group : ws.groups) {
		total += std::max(0.0, port_to_double(group.bank_deposit));
	}
	return total;
}

double liquidity_floor(const WorldState& ws, const Bank& bank) {
	return std::max(0.0, ws.banks_rework.liquidity_min_reserve_ratio)
		* total_deposits(bank);
}

void capitalize_public_monthly(WorldState& ws) {
	const BanksRework& br = ws.banks_rework;
	if (!br.enabled || !br.capital || !br.seed_enabled) {
		return;
	}
	if (br.seed_source == "loaded_save") {
		return;
	}
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.role != kRolePublic || !bank_present(bank)) {
			continue;
		}
		if (bank.capital_target <= 1e-9) {
			bank.public_cap_deferred = "no_model_target";
			continue;
		}
		const double remaining = std::max(0.0,
			bank.capital_target - port_to_double(bank.capital));
		if (remaining <= 1e-9) {
			bank.public_cap_deferred.clear();
			continue;
		}
		if (!treasury::enabled(ws)) {
			bank.public_cap_deferred = "treasury_disabled";
			continue;
		}
		const double balance = treasury::balance(ws, bank.nation);
		const double day = static_cast<double>(std::max(1, ws.day));
		const double daily_spend = std::max(0.0,
			ws.treasury_spent_total / day);
		const double floor = br.seed_floor_days_treasury * daily_spend;
		const double available = std::max(0.0, balance - floor);
		const double ticket = br.seed_public_month_frac * available;
		const double pay = std::min(remaining, ticket);
		const double min_ticket = br.seed_public_min_ticket_frac * remaining;
		if (pay <= 1e-9 || pay < min_ticket) {
			bank.public_cap_deferred = "ticket_below_min";
			continue;
		}
		const double paid = treasury::spend(ws, bank.nation, pay);
		if (paid <= 1e-9) {
			bank.public_cap_deferred = "no_treasury_cash";
			continue;
		}
		// B5a: caixa e capital do banco com o MESMO valor quantizado.
		const Money injected = port_to_money(paid);
		bank.cash += injected;
		bank.capital += injected;
		bank.public_cap_deferred.clear();
		if (bank.capital_target > 1e-9) {
			bank.seed_scale = port_to_double(bank.capital)
				/ bank.capital_target;
		}
	}
}

void sweep_deposits(WorldState& ws) {
	const BanksRework& br = ws.banks_rework;
	if (!br.enabled || !br.deposits) {
		return;
	}
	// R2b1: o claim e' sacavel no mesmo dia - liga cidades/grupos ao mundo
	// (o ponteiro e' derivado e nao entra no save).
	deposit::link(ws);
	// R2b1: no fecho mensal a custodia e' realocada pelo score declarado
	// antes do sweep do dia (o novo funding ja entra no banco escolhido).
	allocate_deposits_monthly(ws);
	for (City& city : ws.cities) {
		// R2a (QA B4): colchao pela media de 30 dias do gasto com comida, nao
		// pelo valor do dia. Um dia de escassez nao pode encolher o piso. A
		// ultima amostra e' substituida se o sweep rodar de novo no mesmo dia
		// (teste/chamada repetida nao duplica o dia).
		const double sample = std::max(0.0,
			port_to_double(city.pop.food_spend));
		if (city.food_spend_hist_day == ws.day && city.food_spend_hist_n > 0) {
			city.food_spend_hist[
				(city.food_spend_hist_pos + 29) % 30] = sample;
		} else {
			city.food_spend_hist[city.food_spend_hist_pos] = sample;
			city.food_spend_hist_pos =
				(city.food_spend_hist_pos + 1) % 30;
			city.food_spend_hist_n = std::min(city.food_spend_hist_n + 1, 30);
			city.food_spend_hist_day = ws.day;
		}
		double food_daily = 0.0;
		for (int slot = 0; slot < city.food_spend_hist_n; ++slot) {
			food_daily += city.food_spend_hist[slot];
		}
		food_daily = city.food_spend_hist_n > 0
			? food_daily / static_cast<double>(city.food_spend_hist_n)
			: 0.0;
		const double budget = std::max(0.0,
			city.regional_budget_limit_month);
		city.protected_cash = std::max(0.0, br.protected_food_months)
			* kDaysPerMonth * food_daily + budget;
		if (!city.unified_cash) {
			continue;
		}
		const double total = std::max(0.0, port_to_double(city.private_cash));
		if (total <= 1e-9) {
			continue;
		}
		const double firm_sub = std::max(0.0,
			port_to_double(city.firm_sub));
		const double service_sub = std::max(0.0,
			port_to_double(city.service_sub));
		const double firm_share = total > 1e-9 ? firm_sub / total : 0.0;
		const double firm_excess = std::max(0.0,
			firm_sub - city.protected_cash * firm_share);
		const double service_excess = std::max(0.0,
			service_sub - city.protected_cash * (1.0 - firm_share));
		sweep_city_sub(ws, city, true, firm_excess);
		sweep_city_sub(ws, city, false, service_excess);
	}
	// Empresas: o excesso do caixa do grupo acima do float (5 dias de custo
	// medido) vai ao banco de relacionamento (o mesmo `lender()`).
	const std::vector<balance::GroupSheet> sheets = balance::group_sheets(ws);
	for (std::size_t index = 0; index < ws.groups.size(); ++index) {
		Group& group = ws.groups[index];
		const double daily_cost = index < sheets.size()
			? std::max(0.0, sheets[index].daily_cost) : 0.0;
		if (daily_cost <= 1e-9) {
			continue;
		}
		const double float_cash = 5.0 * daily_cost;
		const double excess = std::max(0.0,
			port_to_double(group.cash) - float_cash);
		if (excess <= 1e-9) {
			continue;
		}
		// O claim do grupo e' UM so (deposit_bank_id): se ele ja tem deposito num
		// banco presente, o sweep continua nele. Trocar de banco deixaria a
		// passividade D_f no antigo e o claim apontando para o novo (Σ claims
		// != Σ D_f). A competicao por banco e' do R2b, nao do sweep.
		Bank* bank = nullptr;
		if (port_to_double(group.bank_deposit) > 1e-9
				&& !group.deposit_bank_id.empty()) {
			const auto current = ws.banks.find(group.deposit_bank_id);
			if (current != ws.banks.end() && bank_present(current->second)) {
				bank = &current->second;
			}
		}
		if (bank == nullptr) {
			bank = lender(ws, group);
		}
		if (bank == nullptr) {
			continue;
		}
		// O lender() ja devolve o banco mutavel; garante o papel presente.
		if (!bank_present(*bank)) {
			continue;
		}
		const double value = std::min(excess,
			std::max(0.0, port_to_double(group.cash)));
		if (value <= 1e-9) {
			continue;
		}
		// B5a: claim do grupo, caixa do banco e D_f com o MESMO `Money`.
		// B4 (fix dia-0): o sweep debita o caixa `double` do grupo. A parcela
		// quantizada usa o MESMO `Money` nos dois lados e nunca passa de
		// floor(caixa) em ticks - `port_to_money` arredondava o excesso PARA
		// CIMA e deixava o caixa negativo em fracao de tick (sonda
		// b5_branch10: G-*-electronics, -0,000038 etc.).
		const Money ticks = port_to_money_bounded(value,
			port_to_double(group.cash));
		const double moved = port_to_double(ticks);
		group.cash -= ticks;
		group.bank_deposit += ticks;
		group.deposit_bank_id = bank->id;
		bank->cash += ticks;
		bank->deposits_funding += ticks;
	}
}

void allocate_deposits_monthly(WorldState& ws) {
	const BanksRework& br = ws.banks_rework;
	if (!br.enabled || !br.deposits) {
		return;
	}
	if (ws.day <= 0 || ws.day % kDividendPeriodDays != 0) {
		return;
	}
	deposit::link(ws);
	for (City& city : ws.cities) {
		if (city.bank_accounts.empty()) {
			continue;
		}
		for (const bool firm : {true, false}) {
			// R2b1 (fix B1): alocacao NORMALIZADA pelos scores (relacionamento
			// + solidez + pendulo): o claim se reparte pelos bancos na
			// proporcao do score, em vez de ir 100% para o melhor. O pendulo
			// vira peso mensal deterministico (hash estavel por cidade/papel).
			const std::vector<std::pair<Bank*, double>> scored =
				deposit_bank_scores(ws, city, firm);
			if (scored.empty()) {
				continue;
			}
			double total = 0.0;
			for (const City::BankAccount& account : city.bank_accounts) {
				total += std::max(0.0, firm
					? port_to_double(account.firm)
					: port_to_double(account.service));
			}
			if (total <= 1e-9) {
				continue;
			}
			double sum_weight = 0.0;
			for (const auto& row : scored) {
				sum_weight += std::max(0.0, row.second);
			}
			if (sum_weight <= 1e-9) {
				continue;
			}
			std::map<std::string, double> target_of;
			for (const auto& row : scored) {
				target_of[row.first->id] = total
					* std::max(0.0, row.second) / sum_weight;
			}
			// Conjunto deterministico de bancos: contas atuais + alvos.
			std::vector<std::string> ids;
			for (const City::BankAccount& account : city.bank_accounts) {
				ids.push_back(account.bank_id);
			}
			for (const auto& row : target_of) {
				ids.push_back(row.first);
			}
			std::sort(ids.begin(), ids.end());
			ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
			// Cria as contas dos alvos ANTES de tomar referencias (o insert
			// invalida o vetor de contas).
			for (const std::string& id : ids) {
				account_of(city, id);
			}
			for (const std::string& src_id : ids) {
				const auto source = ws.banks.find(src_id);
				if (source == ws.banks.end()) {
					continue;
				}
				Bank& from = source->second;
				City::BankAccount* src = account_of(city, src_id);
				Money& src_claim = firm ? src->firm : src->service;
				double src_units = std::max(0.0, port_to_double(src_claim));
				const auto src_target = target_of.find(src_id);
				const double target_src = src_target == target_of.end()
					? 0.0 : src_target->second;
				const double excess = src_units - std::max(0.0, target_src);
				if (excess <= 1e-9) {
					continue;
				}
				// Move claim e caixa de lastro JUNTOS; a parcela sacavel e'
				// PRO RATA (covered): nao leva todo o caixa do banco de
				// origem e nao deixa os outros depositantes sem lastro.
				const double funding = std::max(0.0,
					port_to_double(from.deposits_funding));
				const double covered = funding > 1e-9
					? std::min(excess, std::max(0.0,
						port_to_double(from.cash))
						* std::min(1.0, excess / funding))
					: 0.0;
				double move = covered;
				if (move <= 1e-9) {
					continue;
				}
				for (const std::string& dst_id : ids) {
					if (move <= 1e-9) {
						break;
					}
					if (dst_id == src_id) {
						continue;
					}
					const auto dst_target = target_of.find(dst_id);
					if (dst_target == target_of.end()) {
						continue;
					}
					const auto destination = ws.banks.find(dst_id);
					if (destination == ws.banks.end()) {
						continue;
					}
					Bank& to = destination->second;
					City::BankAccount* dst = account_of(city, dst_id);
					Money& dst_claim = firm ? dst->firm : dst->service;
					const double deficit = std::max(0.0, dst_target->second)
						- std::max(0.0, port_to_double(dst_claim));
					if (deficit <= 1e-9) {
						continue;
					}
					const double x = std::min(move, deficit);
					// B5a: claim de origem/destino, caixa e D_f dos dois bancos
					// saem do MESMO valor quantizado.
					const Money ticks = port_to_money(x);
					const double moved = port_to_double(ticks);
					src_claim -= ticks;
					src_units -= moved;
					dst_claim += ticks;
					from.cash = std::max(Money{}, from.cash - ticks);
					from.deposits_funding -= ticks;
					if (from.deposits_funding.ticks < 0) {
						from.deposits_funding = Money{};
					}
					to.cash += ticks;
					to.deposits_funding += ticks;
					move -= moved;
				}
				if (src_claim.ticks < 0) {
					src_claim = Money{};
				}
			}
		}
	}
}

void reassign_claims(WorldState& ws, const std::string& from_bank,
		const std::string& to_bank) {
	if (from_bank.empty() || to_bank.empty() || from_bank == to_bank) {
		return;
	}
	for (City& city : ws.cities) {
		auto found = std::lower_bound(city.bank_accounts.begin(),
			city.bank_accounts.end(), from_bank,
			[](const City::BankAccount& account, const std::string& id) {
				return account.bank_id < id;
			});
		if (found == city.bank_accounts.end()
				|| found->bank_id != from_bank) {
			continue;
		}
		const Money firm_claim = found->firm.ticks > 0 ? found->firm : Money{};
		const Money service_claim =
			found->service.ticks > 0 ? found->service : Money{};
		city.bank_accounts.erase(found);
		if (firm_claim.ticks > 0 || service_claim.ticks > 0) {
			City::BankAccount* target = account_of(city, to_bank);
			target->firm += firm_claim;
			target->service += service_claim;
		}
	}
	for (Group& group : ws.groups) {
		if (group.deposit_bank_id == from_bank) {
			group.deposit_bank_id = to_bank;
		}
	}
}

void reassign_debt_claims(WorldState& ws, const std::string& from_bank,
		const std::string& to_bank) {
	if (from_bank.empty() || to_bank.empty() || from_bank == to_bank) {
		return;
	}
	const auto move = [&](std::vector<BankLoan>& claims) {
		for (std::size_t index = 0; index < claims.size();) {
			BankLoan& claim = claims[index];
			if (claim.bank_id != from_bank) {
				++index;
				continue;
			}
			const Money principal =
				claim.principal.ticks > 0 ? claim.principal : Money{};
			const double arrears = std::max(0.0, claim.arrears);
			const std::int64_t carry = claim.interest_carry;
			claims.erase(claims.begin()
				+ static_cast<std::ptrdiff_t>(index));
			if (principal.ticks == 0 && arrears <= 1e-9) {
				continue;
			}
			BankLoan& target = loan_claim(claims, to_bank);
			target.principal += principal;
			target.arrears += arrears;
			// B5b (doc 3.1): merge de claims soma os carries por modulo D; a
			// parte inteira (<= 1 tick por merge) e' descartada, nunca vira
			// principal.
			target.interest_carry = merge_carries(
				target.interest_carry, carry);
		}
	};
	for (Group& group : ws.groups) {
		move(group.debt_claims);
	}
	for (City& city : ws.cities) {
		move(city.firm_debt_claims);
	}
	// R7.3: os contratos hipotecarios sao claims do perfil no mesmo banco;
	// acompanham o credor quando a carteira e' movida (absorcao/charter).
	for (CityHousing& house : ws.housing) {
		for (CityHousingLoan& loan : house.housing_loans) {
			if (loan.bank_id == from_bank) {
				loan.bank_id = to_bank;
			}
		}
	}
}

void refresh_shares(WorldState& ws, const std::string& nation) {
	renormalize(ws, nation);
}

double cut_funding_claims(WorldState& ws, const std::string& bank_id,
		double amount) {
	const auto found = ws.banks.find(bank_id);
	if (found == ws.banks.end()) {
		return 0.0;
	}
	Bank& bank = found->second;
	const double funding = std::max(0.0, port_to_double(bank.deposits_funding));
	const double total = std::min(std::max(0.0, amount), funding);
	if (total <= 1e-9) {
		return 0.0;
	}
	const double factor = 1.0 - total / std::max(1e-9, funding);
	// B5a: o corte percorre claims e D_f em TICKS; a soma e' exata.
	Money cut{};
	for (City& city : ws.cities) {
		for (City::BankAccount& account : city.bank_accounts) {
			if (account.bank_id != bank_id) {
				continue;
			}
			const Money firm = port_to_money(
				std::max(0.0, port_to_double(account.firm)) * factor);
			const Money service = port_to_money(
				std::max(0.0, port_to_double(account.service)) * factor);
			cut += (account.firm - firm) + (account.service - service);
			account.firm = firm;
			account.service = service;
		}
	}
	for (Group& group : ws.groups) {
		if (group.deposit_bank_id != bank_id) {
			continue;
		}
		const Money left = port_to_money(
			std::max(0.0, port_to_double(group.bank_deposit)) * factor);
		cut += group.bank_deposit - left;
		group.bank_deposit = left;
	}
	bank.deposits_funding -= cut;
	if (bank.deposits_funding.ticks < 0) {
		bank.deposits_funding = Money{};
	}
	return port_to_double(cut);
}

} // namespace bank
} // namespace ogs
