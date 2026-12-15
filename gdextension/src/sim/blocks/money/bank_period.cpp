// Módulo de domínio: FASE bancária do dia — `phase` (juro, atraso, amortização,
// calote e dividendo mensal), o fecho mensal exposto `pay_dividends`, o
// servicing dos claims da cidade (`service_city_claims`) e o pagamento que ele
// usa (`city_business_daily_cost`, `pay_group_capped`, `pay_city_sub`,
// `pay_city_liquid`, `outstanding_claims`, `first_outstanding_claim`), mais a
// regra do dividendo compartilhada com a fase (`distribute_dividends`) e as
// duas pontas de saída dela (`credit_households`, `origin_amount`).
// F9.2: funções movidas verbatim de `bank.cpp` (split do bloco Dinheiro).
#include "../../bank.h"

#include "../../balance.h"
#include "../../bop.h"
#include "../../deposit.h"
#include "../../exchange.h"
#include "../../housing.h"
#include "../../monetary.h"
#include "../../sim_constants.h"
#include "../../sim_core.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "money_internal.h"

namespace ogs {
namespace bank {

namespace {

// Credita as famílias na mesma camada (dividendo do banco privado): entra no
// estrato mais alto (são os donos do banco no modelo) e a escalar acompanha.
// B1: o valor ja' chega em ticks; o estrato e o escalar recebem o MESMO `Money`.
void credit_households(Pop& pop, Money amount) {
	if (amount.ticks <= 0) {
		return;
	}
	pop.stratum_savings[kIncomeStrata - 1] += amount;
	pop.savings = household_savings_sum(pop);
}

// Converte um valor em âncora para a moeda do país de origem do banco
// estrangeiro pela paridade da C2c. 0 = moeda de origem ausente (declarado).
double origin_amount(const WorldState& ws, const Bank& bank, double anchor) {
	const std::string& code = currency_of_nation(ws, bank.owner_nation);
	if (code.empty()) {
		return 0.0;
	}
	for (const Currency& currency : ws.currencies) {
		if (currency.code == code) {
			return anchor * exchange::parity_of(ws, currency);
		}
	}
	return 0.0;
}

// B5a: quantiza `units` UMA vez e devolve o `Money` que os DOIS lados do
// lancamento usam (debito do ledger e credito da contraparte). Clampa ao saldo
// para o ledger nunca ficar negativo; a perda de arredondamento e' de menos de
// 1 tick (1e-4 unidade), abaixo da tolerancia de conservacao (1e-3).
Money b5a_take(const Money& balance, double units) {
	Money amount = port_to_money(units);
	if (amount.ticks < 0) {
		amount = Money{};
	}
	const Money limit = balance.ticks > 0 ? balance : Money{};
	if (amount > limit) {
		amount = limit;
	}
	return amount;
}

// D-139: `floor` na grade de ticks do EFETIVO que sai de um caixa `double`.
// O pagador nunca paga a fracao sub-tick: ela fica com ele, e o valor que os
// dois lados lancam e' o MESMO `Money` (sem arredondar para cima, que criava
// dinheiro quando a contraparte queimava o `Money` arredondado). A porta
// `port_to_money_floor` absorve o ulp de uma soma em `double`.
inline double floor_units(double units) {
	return port_to_double(port_to_money_floor(units));
}


// B5b: principal do claim nunca negativo (a porta de juro exige >= 0).
Money claim_principal(const BankLoan& claim) {
	return claim.principal.ticks > 0 ? claim.principal : Money{};
}

// B5b (doc 3.1): claim sem principal nem atraso descarta o carry — o juro
// nunca cobrado nao e' dinheiro e nao pode ressuscitar num claim fechado.
void settle_carry(BankLoan& claim) {
	if (claim.principal.ticks <= 0 && claim.arrears <= 1e-9) {
		claim.interest_carry = 0;
	}
}

// B5b: juro do dia pelo carry inteiro do claim. O campo e' o numerador
// pendente (unidades de 1/D tick); a conta em 128 bits fica em MoneyCarry.
Money accrue_interest(BankLoan& claim, double annual_rate) {
	MoneyCarry carry;
	carry.residual = claim.interest_carry;
	const Money accrued = carry.accrue(claim_principal(claim), annual_rate);
	claim.interest_carry = carry.residual;
	return accrued;
}

// R7.3 (secao 5.2): juro diario do contrato hipotecario pelo MESMO carry dos
// claims (`BankLoan::interest_carry`, doc 3.1); o resto < 1 tick fica no
// devedor ate completar o tick. Principal nunca negativo.
Money accrue_housing_interest(CityHousingLoan& loan, double annual_rate) {
	MoneyCarry carry;
	carry.residual = std::clamp<std::int64_t>(loan.interest_carry, 0,
		kMoneyCarryDenom - 1);
	const Money principal = loan.principal.ticks > 0
		? loan.principal : Money{};
	const Money accrued = carry.accrue(principal,
		std::max(0.0, annual_rate));
	loan.interest_carry = carry.residual;
	return accrued;
}

void distribute_dividends(WorldState& ws, const Policy& pol) {
	const BanksRework& br = ws.banks_rework;
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		const double profit = retained(bank);
		if (profit <= 1e-9) {
			continue;
		}
		if (br.enabled && br.capital) {
			// R2a: retém até a meta de adequação (com rampa de 24 meses) e
			// distribui só o EXCEDENTE DE CAIXA. O dividendo debita o caixa do
			// banco e credita o dono: transferência, nunca criação de depósito.
			const double assets = port_to_double(bank.loans) + bank.arrears;
			const double current = assets > 1e-9
				? equity(bank) / assets : 1.0;
			const double target = bank.capital_ratio_target > 0.0
				? bank.capital_ratio_target : br.dividend_target_ratio;
			const double day_frac = std::clamp(
				static_cast<double>(ws.day) / 730.0, 0.0, 1.0);
			const double target_eff = std::min(target,
				current + (target - current) * day_frac);
			const double retain = std::max(0.0, target_eff * assets
				- equity(bank));
			// R2a (QA M2): o piso de caixa do dividendo e o knob declarado
			// `dividend.cash_floor_ratio` (fracao dos depositos totais, como o
			// `liquidity.min_reserve_ratio`). Default 0,10 nos dois -> o
			// caminho de jogo nao muda; o campo deixa de ser morto.
			const double floor = br.dividend_cash_floor_ratio
				* total_deposits(bank);
			double payout = std::min(
				std::max(0.0, profit - retain),
				std::max(0.0, port_to_double(bank.cash) - floor));
			if (payout <= 1e-9) {
				continue;
			}
			// B5a (fronteira): o dividendo e' quantizado UMA vez e o banco
			// debita EXATAMENTE o `Money` que a contraparte credita. Antes o
			// caixa saia em `double` cru e o Tesouro/exterior recebia o
			// arredondado - a diferenca de meio tick ficava no `money_total`.
			const Money payout_money = port_to_money(payout);
			payout = port_to_double(payout_money);
			bool credited = true;
			if (bank.owner_kind == "state") {
				if (treasury::enabled(ws)) {
					treasury::collect_money(ws, bank.nation, payout_money);
				} else {
					City* city = treasury_city(ws, bank.nation);
					if (city == nullptr) {
						credited = false;
					} else {
						city->government_budget += payout_money;
					}
				}
			} else if (bank.owner_kind == "national") {
				City* city = treasury_city(ws, bank.nation);
				if (city == nullptr) {
					credited = false;
				} else {
					credit_households(city->pop, payout_money);
				}
			} else {
				// R3.0 (sonda): dividendo/remessa paga ao dono estrangeiro.
				ws.r3.note("bank_dividend_foreign", bank.nation, payout);
				ws.foreign_cash += payout_money;
				// R3e: renda primaria paga ao exterior (CA -payout), financiada
				// por X (dF = +payout).
				bop::note_x(ws, bank.nation, "income_paid_abroad", payout,
					-payout, 0.0);
				bank.remittance += payout;
				bank.remittance_origin += origin_amount(ws, bank, payout);
			}
			if (!credited) {
				continue;
			}
			bank.cash -= payout_money;
			bank.dividends += payout;
			bank.last_dividend_day = ws.day;
			continue;
		}
		// Caminho legado (banks.capital desligado): 50% do lucro retido vira
		// depósito do dono, como na C4. Nenhum número muda no OFF.
		double payout = pol.dividend_payout * profit;
		if (payout <= 1e-9) {
			continue;
		}
		// O dividendo cria o depósito do dono e reduz o patrimônio do banco:
		// o lucro retido vira dinheiro do dono, sem destruir a identidade.
		// B5a: deposito criado, divida do dono e as duas pontas usam o MESMO
		// `Money` (ticks); o caminho de estorno debita o mesmo valor.
		const Money created = port_to_money(payout);
		payout = port_to_double(created);
		bank.deposits += created;
		if (bank.owner_kind == "state") {
			City* city = treasury_city(ws, bank.nation);
			if (city == nullptr) {
				bank.deposits -= created;
				continue;
			}
			city->government_budget += created;
		} else if (bank.owner_kind == "national") {
			City* city = treasury_city(ws, bank.nation);
			if (city == nullptr) {
				bank.deposits -= created;
				continue;
			}
			credit_households(city->pop, created);
		} else {
			// R3.0 (sonda): dividendo/remessa paga ao dono estrangeiro.
			ws.r3.note("bank_dividend_foreign", bank.nation, payout);
			ws.foreign_cash += created;
			// R3e: renda primaria paga ao exterior (CA -payout; dF = +payout).
			bop::note_x(ws, bank.nation, "income_paid_abroad", payout,
				-payout, 0.0);
			bank.remittance += payout;
			bank.remittance_origin += origin_amount(ws, bank, payout);
		}
		bank.dividends += payout;
		bank.last_dividend_day = ws.day;
	}
}

// D-126: custo diário efetivo das firmas privadas/estatais e dos serviços da
// cidade — base do capital de giro protegido e do teto do crédito de crise.
double city_business_daily_cost(const WorldState& ws, std::size_t city_index) {
	if (city_index >= ws.cities.size()) {
		return 0.0;
	}
	const City& city = ws.cities[city_index];
	double cost = std::max(0.0, city.service_wage_bill)
		+ std::max(0.0, city.service_input_cost);
	if (city_index < ws.buildings_by_city.size()) {
		for (const int bi : ws.buildings_by_city[city_index]) {
			const Building& building =
				ws.buildings[static_cast<std::size_t>(bi)];
			if (building.owner == "private" || building.owner == "state") {
				cost += std::max(0.0, port_to_double(building.paid_wages))
					+ std::max(0.0, port_to_double(building.paid_opex));
			}
		}
	}
	return cost;
}

// R2b1: paga o grupo ao banco com a ordem caixa -> deposito. A parcela de
// caixa e' limitada por `cash_cap` (o D_l do credor, como no caminho legado);
// a parcela de claim sai do banco de relacionamento e volta como caixa.
struct GroupPaid {
	double cash = 0.0;
	double claim = 0.0;
	double total() const { return cash + claim; }
};

GroupPaid pay_group_capped(WorldState& ws, Group& group, double value,
		double cash_cap) {
	GroupPaid out;
	if (!(value > 0.0)) {
		return out;
	}
	// D-139 (leva 2): o caixa do grupo e' `Money`; o pedido e o teto quantizam
	// UMA vez (floor) e o debito move o MESMO `Money` que o chamador usa.
	const Money want = port_to_money_floor(value);
	if (want.ticks <= 0) {
		return out;
	}
	const Money cash_room = std::min(std::max(Money{}, group.cash),
		std::max(Money{}, port_to_money_floor(cash_cap)));
	const Money cash_part = std::min(want, cash_room);
	out.cash = port_to_double(cash_part);
	group.cash -= cash_part;
	const double need = port_to_double(want) - out.cash;
	if (need > 1e-9) {
		out.claim = deposit::withdraw_group(ws, group, need);
		// withdraw_group credita o caixa do pagador; o pagamento debita.
		const Money claim_ticks = port_to_money_floor(out.claim);
		group.cash -= claim_ticks;
		if (group.cash.ticks < 0) {
			group.cash = Money{};
		}
	}
	return out;
}

// Mesma ordem caixa -> deposito para um sub-saldo da cidade. `cash_cap` e' o
// D_l do credor (a parcela de caixa que pode ser destruida como deposito).
double pay_city_sub(WorldState& ws, City& city, bool firm, double value,
		double cash_cap, double* cash_paid, double* claim_paid) {
	if (cash_paid != nullptr) {
		*cash_paid = 0.0;
	}
	if (claim_paid != nullptr) {
		*claim_paid = 0.0;
	}
	if (!(value > 0.0)) {
		return 0.0;
	}
	const double sub = firm
		? std::max(0.0, port_to_double(city.firm_sub))
		: std::max(0.0, port_to_double(city.service_sub));
	// D-139: a parcela de caixa (double) sai na grade de ticks; o resto do
	// pagamento vira claim e a queima usa o MESMO `Money`.
	const double cash = floor_units(
		std::min({value, sub, std::max(0.0, cash_cap)}));
	if (cash > 0.0) {
		if (firm) {
			city.firm_pay(cash, City::kR1Finance);
		} else {
			city.service_pay(cash, City::kR1Finance);
		}
	}
	double claim = 0.0;
	const double need = value - cash;
	if (need > 1e-9) {
		claim = deposit::withdraw_city(ws, city, firm, need);
		if (claim > 0.0) {
			if (firm) {
				city.firm_pay(claim, City::kR1Finance);
			} else {
				city.service_pay(claim, City::kR1Finance);
			}
		}
	}
	if (cash_paid != nullptr) {
		*cash_paid = cash;
	}
	if (claim_paid != nullptr) {
		*claim_paid = claim;
	}
	return cash + claim;
}

// Paga um valor ao banco usando firmas e depois servicos (a mesma ordem do
// caminho legado), devolvendo a ORIGEM do dinheiro.
double pay_city_liquid(WorldState& ws, City& city, double value,
		double cash_cap, double* cash_paid, double* claim_paid) {
	double cash_total = 0.0;
	double claim_total = 0.0;
	double left = value;
	double cap = std::max(0.0, cash_cap);
	if (left > 0.0) {
		const double firm_value = std::min(left,
			std::max(0.0, city.firm_liquidity()));
		if (firm_value > 0.0) {
			double c = 0.0;
			double k = 0.0;
			const double paid = pay_city_sub(ws, city, true, firm_value, cap,
				&c, &k);
			cash_total += c;
			claim_total += k;
			cap = std::max(0.0, cap - c);
			left -= paid;
		}
	}
	if (left > 0.0) {
		const double service_value = std::min(left,
			std::max(0.0, city.service_liquidity()));
		if (service_value > 0.0) {
			double c = 0.0;
			double k = 0.0;
			pay_city_sub(ws, city, false, service_value, cap, &c, &k);
			cash_total += c;
			claim_total += k;
			left -= c + k;
		}
	}
	if (cash_paid != nullptr) {
		*cash_paid = cash_total;
	}
	if (claim_paid != nullptr) {
		*claim_paid = claim_total;
	}
	return cash_total + claim_total;
}

// R2b1: claims com saldo em aberto (principal ou juros vencidos).
int outstanding_claims(const std::vector<BankLoan>& claims) {
	int count = 0;
	for (const BankLoan& claim : claims) {
		if (port_to_double(claim.principal) + claim.arrears > 1e-9) {
			++count;
		}
	}
	return count;
}

BankLoan* first_outstanding_claim(std::vector<BankLoan>& claims) {
	for (BankLoan& claim : claims) {
		if (port_to_double(claim.principal) + claim.arrears > 1e-9) {
			return &claim;
		}
	}
	return nullptr;
}

const BankLoan* first_outstanding_claim(const std::vector<BankLoan>& claims) {
	for (const BankLoan& claim : claims) {
		if (port_to_double(claim.principal) + claim.arrears > 1e-9) {
			return &claim;
		}
	}
	return nullptr;
}

} // namespace

// R2b1: servicing da cidade POR CREDOR (`firm_debt_claims`). Cada claim paga
// juro/amortizacao ao proprio banco; juro nao pago vira atraso do claim. A
// renegociacao e a execucao SO rodam com UM credor em aberto: com varios, o
// caso e' de resolucao do R2c — executar por credor tomaria o mesmo caixa
// duas vezes. Os agregados `firm_debt`/`firm_credit_arrears` acompanham.
void service_city_claims(WorldState& ws, std::size_t city_index,
		const Policy& pol, Money* money_delta) {
	City& city = ws.cities[city_index];
	const double add = std::max(0.0, city.firm_credit_rate_add);
	// 1. Juro por credor (a taxa e' a oferta do banco do claim + premio do dia).
	double unpaid_total = 0.0;
	for (BankLoan& claim : city.firm_debt_claims) {
		if (port_to_double(claim.principal) + claim.arrears <= 1e-9) {
			continue;
		}
		const auto found = ws.banks.find(claim.bank_id);
		if (found == ws.banks.end()) {
			continue;
		}
		Bank& bank = found->second;
		const double rate = loan_rate(ws, bank.nation) + claim.rate_add + add;
		// B5b: juro quantizado em ticks com carry do claim; o resto (< 1 tick)
		// fica no devedor ate completar o tick (doc 3.1).
		const Money accrued = accrue_interest(claim, std::max(0.0, rate));
		const double interest = port_to_double(accrued);
		if (interest <= 1e-12) {
			continue;
		}
		const double claim_room = std::max(0.0,
			city.firm_liquidity() - city.private_total());
		const double deposit_room = std::max(0.0,
			port_to_double(bank.deposits));
		const double target = std::min({ interest,
			std::max(0.0, city.firm_liquidity()),
			deposit_room + claim_room });
		double cash_paid = 0.0;
		double claim_paid = 0.0;
		const double paid = pay_city_liquid(ws, city, target,
			deposit_room, &cash_paid, &claim_paid);
		if (paid > 0.0) {
			// B5a: o deposito destruido e `money_delta` usam o MESMO `Money`.
			const Money burned = b5a_take(bank.deposits, cash_paid);
			bank.deposits -= burned;
			bank.cash += port_to_money(claim_paid);
			bank.interest_income += paid;
			if (money_delta != nullptr) {
				*money_delta -= burned;
			}
		}
		const double unpaid = std::max(0.0, interest - paid);
		if (unpaid > 1e-12) {
			claim.arrears += unpaid;
			city.firm_credit_arrears += unpaid;
			bank.arrears += unpaid;
			unpaid_total += unpaid;
		}
	}
	// O dia de atraso conta UMA vez, nao uma por credor.
	if (unpaid_total > 1e-12) {
		city.firm_credit_default_days += 1;
	} else {
		city.firm_credit_default_days = 0;
	}
	// 2. Amortizacao: so o excedente ao capital de giro, repartido entre os
	// claims em ordem de banco (determinista).
	const double working = kWorkingCapitalDays
		* city_business_daily_cost(ws, city_index);
	const double excess = std::max(0.0, city.firm_liquidity() - working);
	// B5b (doc 3.3): amortizacao = floor(receita x participacao); o resto fica
	// com o pagador (nunca vira carry). B5e: o orcamento e o teto (divida
	// agregada) sao `Money`, entao a parcela sai exata em ticks.
	Money budget = std::min(Money::from_units_floor(
		std::max(0.0, pol.repay_share) * excess),
		std::max(Money{}, city.firm_debt));
	for (BankLoan& claim : city.firm_debt_claims) {
		if (budget.ticks <= 0) {
			break;
		}
		if (claim.principal.ticks <= 0) {
			continue;
		}
		const auto found = ws.banks.find(claim.bank_id);
		if (found == ws.banks.end()) {
			continue;
		}
		Bank& bank = found->second;
		const double claim_room = std::max(0.0,
			city.firm_liquidity() - city.private_total());
		const double deposit_room = std::max(0.0,
			port_to_double(bank.deposits));
		const double want = std::min({ port_to_double(claim.principal),
			port_to_double(budget), deposit_room + claim_room });
		if (want <= 1e-9) {
			continue;
		}
		double cash_paid = 0.0;
		double claim_paid = 0.0;
		const double repay = pay_city_liquid(ws, city, want,
			deposit_room, &cash_paid, &claim_paid);
		if (repay <= 1e-9) {
			continue;
		}
		// B5a: principal do claim, divida agregada da cidade e ativo do banco
		// com o MESMO `Money`; o deposito queimado fecha com `money_delta`.
		const Money repaid = b5a_take(claim.principal, repay);
		const double repaid_units = port_to_double(repaid);
		claim.principal -= repaid;
		// B5e: agregado e claim sao `Money`; baixa exata da mesma parcela.
		city.firm_debt = city.firm_debt > repaid
			? city.firm_debt - repaid : Money{};
		bank.loans -= b5a_take(bank.loans, repaid_units);
		const Money burned = b5a_take(bank.deposits, cash_paid);
		bank.deposits -= burned;
		bank.cash += port_to_money(claim_paid);
		if (money_delta != nullptr) {
			*money_delta -= burned;
		}
		budget -= repaid;
	}
	// B5b: claim quitado (principal + arrears == 0) descarta o carry.
	for (BankLoan& claim : city.firm_debt_claims) {
		settle_carry(claim);
	}
	// 3. Renegociacao (max. declarado) SO com um credor em aberto: com varios,
	// a multa/capitalizacao de um claim mudaria a divida dos demais.
	BankLoan* single = outstanding_claims(city.firm_debt_claims) == 1
		? first_outstanding_claim(city.firm_debt_claims) : nullptr;
	if (single != nullptr
			&& ws.crisis.enabled
			&& city.firm_credit_arrears > 1e-9
			&& city.firm_credit_renegotiations
				< std::max(0, ws.crisis.credit_max_renegotiations)
			&& city.firm_credit_default_days
				>= std::max(1, ws.crisis.credit_renegotiation_days)) {
		const auto found = ws.banks.find(single->bank_id);
		if (found != ws.banks.end()) {
			Bank& bank = found->second;
			const double fee = std::max(0.0, ws.crisis.credit_penalty
				* (port_to_double(single->principal) + single->arrears));
			const double claim_room = std::max(0.0,
				city.firm_liquidity() - city.private_total());
			const double deposit_room = std::max(0.0,
				port_to_double(bank.deposits));
			const double target = std::min({ fee,
				std::max(0.0, city.firm_liquidity()),
				deposit_room + claim_room });
			double cash_paid = 0.0;
			double claim_paid = 0.0;
			const double paid = pay_city_liquid(ws, city, target,
				deposit_room, &cash_paid, &claim_paid);
			if (paid > 0.0) {
				const Money burned = b5a_take(bank.deposits, cash_paid);
				bank.deposits -= burned;
				bank.cash += port_to_money(claim_paid);
				bank.interest_income += paid;
				if (money_delta != nullptr) {
					*money_delta -= burned;
				}
				// B9: acumulador em ticks (uma quantizacao no acumulador).
				ws.crisis_penalty_paid += port_to_money(paid);
			}
			const double capitalized = std::max(0.0, fee - paid);
			const double recap = single->arrears + capitalized;
			// B5a/B5e: claim, divida agregada e ativo do banco com o MESMO
			// `Money`; o agregado sobe em ticks exatos.
			const Money recap_money = port_to_money(recap);
			single->principal += recap_money;
			single->arrears = 0.0;
			single->default_days = 0;
			city.firm_debt += recap_money;
			bank.loans += recap_money;
			bank.arrears = std::max(0.0,
				bank.arrears - city.firm_credit_arrears);
			city.firm_credit_arrears = 0.0;
			city.firm_credit_default_days = 0;
			city.firm_credit_renegotiations += 1;
			ws.crisis_renegotiations += 1;
		}
	}
	// 4. Execucao/calote: SO com um credor em aberto (R2b1). O caixa tomado
	// vira caixa do banco (nele ou no banco de onde o claim foi sacado) e a
	// parcela do claim e' sacada no mesmo dia; o resto e' perda do credor.
	if (outstanding_claims(city.firm_debt_claims) != 1) {
		return;
	}
	BankLoan* only = first_outstanding_claim(city.firm_debt_claims);
	if (only == nullptr || city.firm_credit_default_days
			< std::max(1, pol.default_days)
			|| city.firm_credit_renegotiations
				< std::max(0, ws.crisis.credit_max_renegotiations)) {
		return;
	}
	const auto found = ws.banks.find(only->bank_id);
	if (found == ws.banks.end()) {
		return;
	}
	Bank& bank = found->second;
	const double claim = port_to_double(only->principal) + only->arrears;
	const double claim_room = std::max(0.0,
		city.firm_liquidity() - city.private_total());
	const double deposit_room = std::max(0.0,
		port_to_double(bank.deposits));
	const double target = std::min({ claim,
		std::max(0.0, city.firm_liquidity()),
		deposit_room + claim_room });
	double cash_paid = 0.0;
	double claim_paid = 0.0;
	const double seized = pay_city_liquid(ws, city, target,
		deposit_room, &cash_paid, &claim_paid);
	if (seized > 0.0) {
		const Money burned = b5a_take(bank.deposits, cash_paid);
		bank.deposits -= burned;
		bank.cash += burned + port_to_money(claim_paid);
	}
	// B5e: o passivo local baixa o principal EXATO do claim em ticks (o banco
	// baixa o mesmo `Money`, limitado ao proprio ativo).
	const Money default_principal = only->principal;
	bank.loans -= b5a_take(bank.loans,
		port_to_double(default_principal));
	bank.arrears = std::max(0.0, bank.arrears - only->arrears);
	bank.writeoffs += std::max(0.0, claim - seized);
	bank.defaults += 1;
	bank.last_default_day = ws.day;
	city.firm_debt = city.firm_debt > default_principal
		? city.firm_debt - default_principal : Money{};
	city.firm_credit_arrears = std::max(0.0,
		city.firm_credit_arrears - only->arrears);
	only->principal = Money{};
	only->arrears = 0.0;
	settle_carry(*only);
	only->default_days = 0;
	city.firm_credit_default_days = 0;
	city.firm_credit_defaults += 1;
}

// R7.3 (docs/economy/housing_r7.md secao 5.2): servico diario do perfil
// hipotecario por cidade. Juro accrua com carry; a parcela_max = 0,30 x
// renda mensal do domicilio / 30; o pagamento sai da poupanca do quintil
// ACIMA da reserva/colchao, ordem juros/atraso -> principal, rateado por
// maior-resto entre contratos do quintil (ordem por id); a porta de pagamento
// e' a dos claims: queima deposito do banco ate `bank.deposits` e o resto vai
// a `bank.cash` (o M1 criado na origem e' destruido na amortizacao). O nao
// pago vira arrears do contrato + `bank.arrears`, `days_overdue` sobe 1 e o
// estado fica DELINQUENT. Idempotente por dia (`CityHousing::service_day`).
bool service_housing_loans_city(WorldState& ws, const SimCore& core,
		std::size_t city_index, Money* money_delta) {
	if (!ws.housing_credit) {
		return false;  // OFF: nenhum fluxo muda (bit a bit)
	}
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()) {
		return false;
	}
	City& city = ws.cities[city_index];
	CityHousing& house = ws.housing[city_index];
	Pop& pop = city.pop;
	if (house.service_day == ws.day) {
		return false;  // ja serviu nesta cidade hoje
	}
	house.service_day = ws.day;
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_mortgage_paid[s] = 0.0;
		pop.stratum_mortgage_bill[s] = 0.0;
	}
	if (!pop.strata_ready || house.housing_loans.empty()) {
		return true;
	}
	double people_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		people_total += std::max(0.0, pop.stratum_people[s]);
	}
	const double households = std::max(0.0, house.households);
	// 1. Juro do dia em todos os contratos (ordem da lista = id).
	for (CityHousingLoan& loan : house.housing_loans) {
		if (loan.state == HOUSING_LOAN_REPOSSESSED) {
			continue;
		}
		loan.principal = loan.principal.ticks > 0
			? loan.principal : Money{};
		loan.arrears = loan.arrears.ticks > 0 ? loan.arrears : Money{};
		if (loan.principal.ticks <= 0) {
			loan.interest_carry = 0;
		}
		const auto found = ws.banks.find(loan.bank_id);
		if (found == ws.banks.end()) {
			continue;  // banco ausente: nao se inventa recebedor
		}
		Bank& bank = found->second;
		const Money accrued = accrue_housing_interest(loan, loan.rate);
		if (accrued.ticks > 0) {
			loan.arrears += accrued;
			bank.arrears += port_to_double(accrued);
			house.credit_arrears_added += accrued;
		}
	}
	// 2. Parcela e pagamento por quintil.
	for (int s = 0; s < kIncomeStrata; ++s) {
		std::vector<std::size_t> indices;
		for (std::size_t i = 0; i < house.housing_loans.size(); ++i) {
			const CityHousingLoan& loan = house.housing_loans[i];
			if (loan.stratum != s
					|| loan.state == HOUSING_LOAN_REPOSSESSED) {
				continue;
			}
			if (loan.principal.ticks + loan.arrears.ticks <= 0) {
				continue;
			}
			if (ws.banks.find(loan.bank_id) == ws.banks.end()) {
				continue;
			}
			indices.push_back(i);
		}
		if (indices.empty()) {
			continue;
		}
		// Renda mensal por domicilio do quintil (mesma base do rating R7.1).
		double income_month = 0.0;
		const double people_s = std::max(0.0, pop.stratum_people[s]);
		if (households > 1e-9 && people_total > 1e-9 && people_s > 1e-9) {
			const double households_s = households * people_s / people_total;
			if (households_s > 1e-9) {
				income_month = std::max(0.0, pop.stratum_net_income[s])
					* 30.0 / households_s;
			}
		}
		const double parcela_units =
			kMortgageIncomeShare * income_month / 30.0;
		const Money parcela_max = parcela_units > 0.0
			? port_to_money(parcela_units) : Money{};
		std::vector<Money> dues(indices.size(), Money{});
		Money total_due{};
		for (std::size_t i = 0; i < indices.size(); ++i) {
			const CityHousingLoan& loan = house.housing_loans[indices[i]];
			const Money debt = loan.principal + loan.arrears;
			dues[i] = std::min(debt, parcela_max);
			total_due += dues[i];
		}
		if (total_due.ticks <= 0) {
			continue;
		}
		const Money reserve_money = port_to_money(std::max(0.0,
			housing::household_cushion_target(ws, core, city_index, s)));
		const Money savings = std::max(Money{}, pop.stratum_savings[s]);
		const Money available = savings > reserve_money
			? savings - reserve_money : Money{};
		const Money budget = std::min(total_due, available);
		std::vector<Money> pays(indices.size(), Money{});
		if (budget.ticks >= total_due.ticks) {
			pays = dues;
		} else if (budget.ticks > 0) {
			std::vector<double> weights(indices.size(), 0.0);
			for (std::size_t i = 0; i < indices.size(); ++i) {
				weights[i] = std::max(0.0, dues[i].to_units_double());
			}
			pays = split_largest_remainder(budget, weights);
		}
		pop.stratum_mortgage_bill[s] = port_to_double(total_due);
		Money paid_total{};
		for (std::size_t i = 0; i < indices.size(); ++i) {
			CityHousingLoan& loan = house.housing_loans[indices[i]];
			const auto found = ws.banks.find(loan.bank_id);
			if (found == ws.banks.end()) {
				continue;
			}
			Bank& bank = found->second;
			Money pay = std::min(pays[i], dues[i]);
			if (pay.ticks < 0) {
				pay = Money{};
			}
			// Ordem juros/atraso primeiro, depois principal.
			const Money pay_arrears = std::min(pay, loan.arrears);
			loan.arrears -= pay_arrears;
			const Money rest_after_arrears = pay - pay_arrears;
			const Money pay_principal = std::min(rest_after_arrears,
				loan.principal);
			loan.principal -= pay_principal;
			const Money paid_now = pay_arrears + pay_principal;
			if (pay_arrears.ticks > 0) {
				bank.arrears = std::max(0.0,
					bank.arrears - port_to_double(pay_arrears));
				bank.interest_income += port_to_double(pay_arrears);
			}
			if (pay_principal.ticks > 0) {
				bank.loans -= b5a_take(bank.loans,
					port_to_double(pay_principal));
			}
			house.credit_interest_paid += pay_arrears;
			house.credit_principal_paid += pay_principal;
			// O que faltar da parcela vira arrears (juros e principal
			// vencidos): reclassifica principal nao pago e marca atraso.
			const Money shortfall = dues[i] - paid_now;
			if (shortfall.ticks > 0) {
				const Money move = std::min(shortfall, loan.principal);
				if (move.ticks > 0) {
					loan.principal -= move;
					loan.arrears += move;
					bank.loans -= b5a_take(bank.loans,
						port_to_double(move));
					bank.arrears += port_to_double(move);
				}
				loan.days_overdue += 1;
				loan.state = HOUSING_LOAN_DELINQUENT;
			} else if (loan.principal.ticks + loan.arrears.ticks <= 0) {
				loan.days_overdue = 0;
				loan.state = HOUSING_LOAN_ACTIVE;
			} else if (loan.arrears.ticks > 0) {
				loan.state = HOUSING_LOAN_DELINQUENT;
			} else {
				loan.days_overdue = 0;
				loan.state = HOUSING_LOAN_ACTIVE;
			}
			if (paid_now.ticks > 0) {
				pop.stratum_savings[s] = std::max(Money{},
					pop.stratum_savings[s] - paid_now);
				paid_total += paid_now;
				// Porta de pagamento dos claims: queima deposito ate
				// bank.deposits; o resto entra no caixa do banco.
				const Money burned = std::min(paid_now,
					std::max(Money{}, bank.deposits));
				if (burned.ticks > 0) {
					bank.deposits -= burned;
					if (bank.deposits.ticks < 0) {
						bank.deposits = Money{};
					}
					if (money_delta != nullptr) {
						*money_delta -= burned;
					}
				}
				const Money rest_cash = paid_now - burned;
				if (rest_cash.ticks > 0) {
					bank.cash += rest_cash;
				}
			}
		}
		pop.stratum_mortgage_paid[s] = port_to_double(paid_total);
	}
	// 2b. R7.3 etapa 3 (secao 5.3): calote, retomada REO e cooldown.
	// Gatilho: days_overdue >= policy.default_days (o MESMO default do
	// credito existente, bank_credit.json; sem numero paralelo) ou atraso de
	// juros acima de policy.interest_arrears_days. Escrituracao igual a do
	// credito existente: o saldo aberto sai de stratum_debt e de
	// bank.loans/arrears, entra em bank.writeoffs (valor) e bank.defaults
	// (contador); contrato -> REPOSSESSED; history do quintil -> 0; cooldown
	// kMortgageDefaultCooldownDays (rating travado em CCC, sem credito novo).
	const Policy pol = effective_policy(ws);
	for (CityHousingLoan& loan : house.housing_loans) {
		if (loan.state == HOUSING_LOAN_REPOSSESSED) {
			continue;
		}
		const Money outstanding = loan.principal + loan.arrears;
		if (outstanding.ticks <= 0) {
			continue;
		}
		const bool overdue_default = pol.default_days > 0
			&& loan.days_overdue >= pol.default_days;
		const bool interest_default = loan.arrears.ticks > 0
			&& pol.interest_arrears_days > 0
			&& loan.days_overdue > pol.interest_arrears_days;
		if (!overdue_default && !interest_default) {
			continue;
		}
		const auto found = ws.banks.find(loan.bank_id);
		if (found == ws.banks.end()) {
			continue;  // banco ausente: nao se inventa recebedor
		}
		Bank& bank = found->second;
		const Money principal = loan.principal;
		const Money arrears_money = loan.arrears;
		bank.loans -= b5a_take(bank.loans, port_to_double(principal));
		bank.arrears = std::max(0.0,
			bank.arrears - port_to_double(arrears_money));
		bank.writeoffs += port_to_double(outstanding);
		bank.defaults += 1;
		bank.last_default_day = ws.day;
		// Retomada da garantia: HOUSEHOLD -> FIRM (estoque segue FIRM) e
		// OWN -> RENT; unidades vao para Bank::reo_units[cidade][tier] e o
		// valor de livro para Bank::reo_book_value (audit, Money).
		const int stratum = std::clamp(loan.stratum, 0, kIncomeStrata - 1);
		const int tier = std::clamp(loan.tier, 0, TIER_COUNT - 1);
		const double moved = housing::apply_repossession_transfer(ws,
			city_index, stratum, tier, loan.units);
		if (moved > 0.0) {
			ensure_reo_shape(bank, ws.cities.size());
			if (bank.reo_units[city_index][tier] <= 1e-9) {
				bank.reo_since_day[city_index][tier] = ws.day;
			}
			bank.reo_units[city_index][tier] += moved;
			bank.reo_book_value += outstanding;
			house.credit_repossessions += 1;
			house.credit_repossessed_units += moved;
		}
		loan.principal = Money{};
		loan.arrears = Money{};
		loan.interest_carry = 0;
		loan.state = HOUSING_LOAN_REPOSSESSED;
		pop.stratum_credit_history[stratum] = 0.0;
		house.credit_default_day[stratum] = ws.day;
		house.credit_defaults += 1;
	}
	// 3. Identidade do tomador: stratum_debt = soma dos saldos hipotecarios
	// do quintil; contratos quitados saem da lista (carry zerado).
	for (int s = 0; s < kIncomeStrata; ++s) {
		Money total{};
		for (const CityHousingLoan& loan : house.housing_loans) {
			if (loan.stratum == s) {
				total += loan.principal + loan.arrears;
			}
		}
		pop.stratum_debt[s] = total;
	}
	house.housing_loans.erase(std::remove_if(house.housing_loans.begin(),
		house.housing_loans.end(), [](const CityHousingLoan& loan) {
			return loan.state != HOUSING_LOAN_REPOSSESSED
				&& loan.principal.ticks <= 0 && loan.arrears.ticks <= 0;
		}), house.housing_loans.end());
	if (pop.strata_ready) {
		pop.savings = household_savings_sum(pop);
	}
	return true;
}

// R2a: fecho mensal do dividendo pela MESMA regra que a fase usa. Exposto para
// o teste unitario provar a transferencia (caixa debitado, Δdepositos = 0 e
// `money_total` constante) sem depender dos outros passos do dia.
void pay_dividends(WorldState& ws) {
	distribute_dividends(ws, policy(ws));
}

int phase(WorldState& ws, double* bank_money_delta, const SimCore* core) {
	if (bank_money_delta != nullptr) {
		*bank_money_delta = 0.0;
	}
	// R2b1: servicing e pagamentos leem o claim sacavel do dia.
	deposit::link(ws);
	// Fluxo de dinheiro BANCÁRIO do dia (o que o invariante soma ao
	// `money_total`): juro pago e amortização destroem depósito e caixa do
	// tomador; o dividendo converte patrimônio do banco em depósito do dono.
	// A execução do calote apenas troca depósito do grupo por caixa do banco
	// (os dois já estão em `money_total`): não cria nem destrói dinheiro e
	// fica FORA deste fluxo.
	// D-139: o fluxo bancario do dia e' acumulado em TICKS (`Money`), nao em
	// `double`: a soma de queimas/amortizacoes e' exata e `bank_money_today`
	// recebe a diferenca de Money, sem uma fracao sub-tick de re-soma.
	Money money_delta{};
	// Sem crédito e sem posição o dia não muda: o mundo default é o mesmo.
	bool any = false;
	for (const auto& row : ws.banks) {
		if (row.second.loans.ticks > 0 || row.second.arrears > 0.0
				|| row.second.deposits.ticks > 0
				|| row.second.deposits_funding.ticks > 0
				|| row.second.bc_borrowing > 0.0
				|| row.second.cash.ticks != 0) {
			any = true;
			break;
		}
	}
	if (!any) {
		return 0;
	}
	const Policy pol = effective_policy(ws);
	// R2b1 (fix A1): o modo claims e' POR TOMADOR, nao global. Um mundo misto
	// (save migrado sem claims + emprestimo novo com claim) nao pode congelar
	// a divida legada: quem tem claim e' servido por ele; quem nao tem
	// continua no caminho antigo (`lender()`/publico), sem divida zumbi.
	const bool claims_mode_on = claims_mode(ws);
	const std::vector<balance::GroupSheet> sheets = balance::group_sheets(ws);
	// Credor de cada grupo (regra declarada do §3), calculado uma vez.
	std::vector<std::string> lenders(ws.groups.size());
	for (std::size_t index = 0; index < ws.groups.size(); ++index) {
		const Bank* bank = lender(ws, ws.groups[index]);
		lenders[index] = bank == nullptr ? std::string() : bank->id;
	}
	int defaults = 0;
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.loans.ticks <= 0 && bank.arrears <= 0.0
				&& bank.deposits.ticks <= 0
				&& bank.deposits_funding.ticks <= 0
				&& bank.bc_borrowing <= 0.0) {
			continue;
		}
		const double rate = loan_rate(ws, bank.nation);
		const double base_rate = monetary::rate_for_nation(ws, bank.nation);
		for (std::size_t index = 0; index < ws.groups.size(); ++index) {
			Group& group = ws.groups[index];
			const bool claims = claims_mode_on && !group.debt_claims.empty();
			BankLoan* loan = claims
				? find_loan_mut(group.debt_claims, bank.id) : nullptr;
			if (claims) {
				if (loan == nullptr || port_to_double(loan->principal)
						+ loan->arrears <= 1e-9) {
					continue;
				}
			} else if (lenders[index] != bank.id) {
				continue;
			}
			if (loan == nullptr && group.debt.ticks <= 0
					&& group.credit_arrears <= 0.0) {
				group.credit_default_days = 0;
				continue;
			}
			// R2b1: no modo claims o juro/amortizacao/calote recaem SOBRE a
			// divida do credor visitado (o grupo pode ter dois bancos).
			const double loan_principal = loan != nullptr
				? std::max(0.0, port_to_double(loan->principal))
				: std::max(0.0, port_to_double(group.debt));
			const double loan_arrears = loan != nullptr
				? std::max(0.0, loan->arrears)
				: std::max(0.0, group.credit_arrears);
			const double loan_add = loan != nullptr ? loan->rate_add : 0.0;
			// 1. Juro do dia. O caixa do grupo É o depósito dele no banco:
			// pagar juro destrói depósito e vira patrimônio do banco. O que o
			// caixa não cobre vira juro VENCIDO dos dois lados — nunca
			// capitalizado em silêncio. D-126: o capital de giro de crise paga
			// a taxa do banco + o prêmio declarado do grupo.
			const double group_rate = rate + loan_add
				+ std::max(0.0, group.credit_rate_add);
			// B5b: no modo claims o juro usa o carry do claim (doc 3.1) e o
			// resto < 1 tick fica com o devedor; o caminho legado (sem claim)
			// segue quantizado no dia, sem carry.
			const Money accrued = claims
				? accrue_interest(*loan, std::max(0.0, group_rate))
				: port_to_money(loan_principal * group_rate / kDaysPerYear);
			const double interest = port_to_double(accrued);
			double paid_interest = 0.0;
			if (claims) {
				const GroupPaid paid = pay_group_capped(ws, group, interest,
					std::max(0.0, port_to_double(bank.deposits)));
				paid_interest = paid.total();
				const Money burned = b5a_take(bank.deposits, paid.cash);
				bank.deposits -= burned;
				bank.cash += port_to_money(paid.claim);
				bank.interest_income += paid_interest;
				money_delta -= burned;
			} else {
				paid_interest = floor_units(std::min({
					std::max(0.0, port_to_double(group.cash)),
					std::max(0.0, interest),
					std::max(0.0, port_to_double(bank.deposits)) }));
				if (paid_interest > 0.0) {
					group.cash -= port_to_money(paid_interest);
					const Money burned = b5a_take(bank.deposits,
						paid_interest);
					bank.deposits -= burned;
					bank.interest_income += port_to_double(burned);
					money_delta -= burned;
				}
			}
			if (paid_interest > 0.0) {
				// Reserva herdada da C3 (save migrado): se o banco ainda deve
				// ao BC, paga a parcela da taxa básica em caixa — o M0
				// correspondente é destruído e registrado na emissão do dia.
				const Money base_money = port_to_money(std::min({
					port_to_double(bank.cash),
					bank.bc_borrowing * base_rate / kDaysPerYear,
					std::max(0.0, paid_interest) }));
				const double base_part = port_to_double(base_money);
				if (base_part > 0.0) {
					bank.cash -= base_money;
					bank.bc_borrowing -= base_part;
					bank.interest_expense += base_part;
					ws.emission_today -= base_part;
				}
			}
			const double unpaid = std::max(0.0, interest - paid_interest);
			if (unpaid > 0.0) {
				if (loan != nullptr) {
					loan->arrears += unpaid;
				}
				group.credit_arrears += unpaid;
				bank.arrears += unpaid;
				group.credit_arrears_days += 1;
			} else {
				group.credit_arrears_days = 0;
			}
			// D-126: UMA renegociação do capital de giro em atraso, com multa.
			// A multa é paga ao banco (destrói depósito) e o atraso é
			// reclassificado em principal — nenhum dinheiro é criado.
			if (ws.crisis.enabled
					&& group.credit_arrears > 1e-9
					&& (!claims
						|| outstanding_claims(group.debt_claims) <= 1)
					&& group.credit_renegotiations
						< std::max(0, ws.crisis.credit_max_renegotiations)
					&& group.credit_arrears_days
						>= std::max(1, ws.crisis.credit_renegotiation_days)) {
				const double base = claims
					? loan_principal + loan_arrears
					: port_to_double(group.debt) + group.credit_arrears;
				const double fee = std::max(0.0,
					ws.crisis.credit_penalty * base);
				double penalty = 0.0;
				if (claims) {
					const GroupPaid paid = pay_group_capped(ws, group, fee,
						std::max(0.0, port_to_double(bank.deposits)));
					penalty = paid.total();
					const Money burned = b5a_take(bank.deposits, paid.cash);
					bank.deposits -= burned;
					bank.cash += port_to_money(paid.claim);
					bank.interest_income += penalty;
					money_delta -= burned;
				} else {
					penalty = floor_units(std::min({
						std::max(0.0, port_to_double(group.cash)), fee,
						std::max(0.0, port_to_double(bank.deposits)) }));
					if (penalty > 0.0) {
						group.cash -= port_to_money(penalty);
						const Money burned = b5a_take(bank.deposits,
							penalty);
						bank.deposits -= burned;
						bank.interest_income += port_to_double(burned);
						money_delta -= burned;
					}
				}
				// D-126: a parte da multa que o caixa não cobre é capitalizada
				// no principal (o tomador deve os 5% a mais). Nenhum dinheiro é
				// criado: só a dívida e o ativo do banco crescem juntos.
				// B5a: divida do grupo, ativo do banco e claim com o MESMO
				// `Money`.
				const double capitalized = std::max(0.0, fee - penalty);
				const double recap = group.credit_arrears + capitalized;
				const Money recap_money = port_to_money(recap);
				group.debt += recap_money;
				bank.loans += recap_money;
				if (loan != nullptr) {
					loan->principal += recap_money;
					loan->arrears = 0.0;
					loan->default_days = 0;
				}
				bank.arrears = std::max(0.0,
					bank.arrears - group.credit_arrears);
				group.credit_arrears = 0.0;
				group.credit_arrears_days = 0;
				group.credit_renegotiations += 1;
				// D-126: o premio `credit_rate_add` entra UMA vez, quando o
				// credito de giro e' concedido (crisis::borrow_group). A
				// renegociacao capitaliza a multa, mas nao soma o premio de novo.
				ws.crisis_renegotiations += 1;
				// B9: a multa capitalizada tambem entra no acumulador em ticks.
				ws.crisis_penalty_paid += port_to_money(fee);
			}
			// 2. Amortização: só o excedente ao capital de giro (30 dias de
			// custo efetivamente pago) e na fração declarada. Destrói depósito.
			const double working = kWorkingCapitalDays
				* std::max(0.0, sheets[index].daily_cost);
			const double excess = std::max(0.0,
				(claims ? group.liquid_cash()
					: port_to_double(group.cash)) - working);
			if (claims) {
				const double deposit_room = std::max(0.0,
					port_to_double(bank.deposits));
				// B5b (doc 3.3): amortizacao = floor(receita x participacao);
				// o resto fica com o pagador (nao vira carry).
				const double repay = std::min({ loan_principal,
					port_to_double(Money::from_units_floor(
						std::max(0.0, pol.repay_share) * excess)),
					deposit_room
						+ (group.liquid_cash()
							- port_to_double(group.cash)) });
				if (repay > 0.0) {
					const GroupPaid paid = pay_group_capped(ws, group, repay,
						deposit_room);
					// §12.3.4 (R6): a amortização é por RECEITA (excedente ao
					// giro), não parcela fixa — cobre a sazonalidade. A fatia
					// de CAPACIDADE dentro do claim agregado é atribuída aqui
					// (paga por último, depois do giro).
					// B5a: principal, divida agregada, ativo e claim com o
					// MESMO `Money`; o deposito queimado fecha com o delta.
					const Money repaid = b5a_take(group.debt, paid.total());
					const double repaid_units = port_to_double(repaid);
					// §13: atribuição única entre os perfis do mesmo claim
					// (geral -> safra -> capacidade; capacidade segue por
					// último, como no §12.3.4). Sem safra, bit a bit igual.
					const Group::CreditRepaySplit split =
						group.credit_repay_profiles(repaid);
					const double reopen_part = split.reopen;
					group.debt -= repaid;
					group.credit_repaid += repaid_units;
					ws.reopen_credit_repaid += reopen_part;
					if (split.season.ticks > 0) {
						ws.seasonal_credit_repaid += split.season;
					}
					bank.loans -= b5a_take(bank.loans, repaid_units);
					const Money burned = b5a_take(bank.deposits, paid.cash);
					bank.deposits -= burned;
					// A parcela do claim ja saiu do caixa e volta ao banco no
					// pagamento do principal (nao destroi D_l).
					bank.cash += port_to_money(paid.claim);
					money_delta -= burned;
					if (loan != nullptr) {
						loan->principal -= b5a_take(loan->principal,
							repaid_units);
					}
				}
			} else {
				const double deposit_room = std::max(0.0,
					port_to_double(bank.deposits));
				// B5b (doc 3.3): amortizacao = floor(receita x participacao).
				const double repay = std::min({ port_to_double(group.debt),
					port_to_double(Money::from_units_floor(
						std::max(0.0, pol.repay_share) * excess)),
					deposit_room });
				if (repay > 0.0) {
					Money repaid = b5a_take(group.debt, repay);
					// B4 (fix dia-0): o debito de caixa `double` usa o MESMO
					// `Money` nos dois lados e nunca passa de floor(caixa) em
					// ticks - o arredondamento ao tick mais proximo deixava o
					// caixa negativo em fracao de tick.
					const Money cash_limit = port_to_money_bounded(repay,
						port_to_double(group.cash));
					if (repaid > cash_limit) {
						repaid = cash_limit;
					}
					const double repaid_units = port_to_double(repaid);
					group.cash -= repaid;
					group.debt -= repaid;
					group.credit_repaid += repaid_units;
					bank.loans -= b5a_take(bank.loans, repaid_units);
					bank.deposits -= b5a_take(bank.deposits, repaid_units);
					money_delta -= repaid;
				}
			}
			// B5b: claim quitado pela amortizacao do dia descarta o carry.
			if (loan != nullptr) {
				settle_carry(*loan);
			}
			// 3. Insolvência: ativos reais + caixa não cobrem a dívida. Conta
			// dias e, passado o prazo, o credor executa. R2b1: com varios
			// credores o dia conta UMA vez (so no primeiro claim em aberto) e
			// a execucao e' bloqueada enquanto houver mais de um credor.
			const bool default_tick = !claims
				|| (first_outstanding_claim(group.debt_claims) != nullptr
					&& first_outstanding_claim(group.debt_claims)->bank_id
						== bank.id);
			if (default_tick) {
				if (sheets[index].net_worth() < 0.0) {
					group.credit_default_days += 1;
				} else {
					group.credit_default_days = 0;
				}
			}
			if (group.credit_default_days < pol.default_days) {
				continue;
			}
			if (claims && outstanding_claims(group.debt_claims) > 1) {
				continue;
			}
			// R6 (d66): o default tem de usar o principal/atraso CORRENTES. A
			// amortizacao e a renegociacao acima ja' mexeram no claim e nos
			// agregados; `loan_principal`/`loan_arrears` sao do inicio da
			// iteracao. Usar o valor velho aqui baixava `bank.loans`/`debt`
			// pelo principal antigo e zerava o claim ja' reduzido: a diferenca
			// ficava so' no livro do banco (gap do dia 66).
			const double default_principal = loan != nullptr
				? std::max(0.0, port_to_double(loan->principal))
				: std::max(0.0, port_to_double(group.debt));
			const double default_arrears = loan != nullptr
				? std::max(0.0, loan->arrears)
				: std::max(0.0, group.credit_arrears);
			const double claim = claims
				? default_principal + default_arrears
				: port_to_double(group.debt) + group.credit_arrears;
			double seized = 0.0;
			if (claims) {
				const double deposit_room = std::max(0.0,
					port_to_double(bank.deposits));
				GroupPaid paid = pay_group_capped(ws, group,
					std::min(claim, group.liquid_cash()), deposit_room);
				seized = paid.total();
				// O caixa tomado sai do depósito e vira caixa do banco; a
				// parcela do claim já foi retirada e devolvida.
				// B5a: deposito queimado e caixa do banco com o MESMO `Money`.
				const Money burned = b5a_take(bank.deposits, paid.cash);
				bank.deposits -= burned;
				bank.cash += burned;
				bank.cash += port_to_money(paid.claim);
			} else {
				const double deposit_room = std::max(0.0,
					port_to_double(bank.deposits));
				seized = std::min({
					std::max(0.0, port_to_double(group.cash)),
					claim, deposit_room });
				if (seized > 0.0) {
					// O caixa tomado sai do depósito e vira caixa do banco: os dois
					// lados já estão em `money_total`, então não há criação nem
					// destruição de dinheiro (por isso `money_delta` não muda).
					// B4 (fix dia-0): o caixa tomado usa o MESMO `Money` dos
					// dois lados e nunca passa de floor(caixa) em ticks.
					Money burned = b5a_take(bank.deposits, seized);
					const Money cash_limit = port_to_money_bounded(seized,
						port_to_double(group.cash));
					if (burned > cash_limit) {
						burned = cash_limit;
					}
					group.cash -= burned;
					seized = port_to_double(burned);
					bank.deposits -= burned;
					bank.cash += burned;
				}
			}
			const double writeoff = std::max(0.0, claim - seized);
			bank.loans -= b5a_take(bank.loans,
				claims ? default_principal : port_to_double(group.debt));
			bank.arrears = std::max(0.0,
				bank.arrears - (claims ? default_arrears
					: group.credit_arrears));
			bank.writeoffs += writeoff;
			bank.defaults += 1;
			bank.last_default_day = ws.day;
			if (claims) {
				group.debt -= b5a_take(group.debt, default_principal);
			} else {
				group.debt = Money{};
			}
			// §12.3.5 (R6): o crédito de capacidade é mais um crédito do grupo
			// no MESMO claim; o calote segue a semântica de cfa67681. Aqui só se
			// separa a fatia de capacidade para a medição (e para o portão não
			// repetir a aposta sem limite).
			if (group.credit_reopen_outstanding > 1e-9) {
				ws.reopen_credit_defaults += 1;
				group.credit_reopen_outstanding = 0.0;
			}
			// §13.3.6: o crédito de safra é mais um claim do grupo no MESMO
			// banco; o calote segue a semântica de cfa67681. A fatia sazonal é
			// só zerada para a medição/portão S6 da safra seguinte.
			if (group.credit_season_outstanding.ticks > 0) {
				ws.seasonal_credit_defaults += 1;
				group.credit_season_outstanding = Money{};
			}
			group.credit_arrears = claims
				? std::max(0.0, group.credit_arrears - default_arrears)
				: 0.0;
			if (loan != nullptr) {
				loan->principal = Money{};
				loan->arrears = 0.0;
				settle_carry(*loan);
				loan->default_days = 0;
			}
			group.credit_default_days = 0;
			group.credit_defaults += 1;
			// Execução: as construções do grupo fecham (a mesma regra de
			// falência das firmas; o atrasado delas é baixado no caminho
			// existente, dos dois lados, como a C1 já faz).
			for (Building& building : ws.buildings) {
				if (building.bankrupt) {
					continue;
				}
				const std::string national = "national:" + group.id;
				const std::string foreign = "foreign:" + group.id + "@";
				if (building.owner == national
						|| building.owner.rfind(foreign, 0) == 0) {
					// D-126: a execução bancária entra na fila da crise como
					// falência (o prédio vai a leilão antes de sumir). Sem a
					// crise ligada, preserva a regra antiga.
					if (ws.crisis.enabled) {
						building.loss_days = std::max(building.loss_days,
							ws.crisis.bankrupt_days);
					} else {
						building.bankrupt = true;
					}
				}
			}
			defaults += 1;
		}
	}
	// 4. D-126: crédito de capital de giro das firmas privadas/serviços da
	// cidade (credor = banco público). Mesma matemática da C3: juro e
	// amortização destroem depósito; 1 renegociação com multa; calote depois
	// do prazo. O caixa agregado da cidade é o tomador.
	for (std::size_t city_index = 0; city_index < ws.cities.size();
			++city_index) {
		City& city = ws.cities[city_index];
		if (city.firm_debt.ticks <= 0 && city.firm_credit_arrears <= 0.0) {
			city.firm_credit_default_days = 0;
			continue;
		}
		// R2b1: com depositos o servicing e' por credor e a execucao
		// multi-credor fica bloqueada (ver `service_city_claims`). O modo e'
		// POR CIDADE: divida legada (sem claim) segue o caminho antigo e nao
		// zumbifica quando outro tomador cria o primeiro claim.
		const bool city_claims = claims_mode_on
			&& !city.firm_debt_claims.empty();
		if (city_claims) {
			service_city_claims(ws, city_index, pol, &money_delta);
			continue;
		}
		Bank* city_bank = nullptr;
		if (city_claims) {
			for (const BankLoan& loan : city.firm_debt_claims) {
				if (port_to_double(loan.principal) + loan.arrears > 1e-9) {
					const auto found = ws.banks.find(loan.bank_id);
					if (found != ws.banks.end()) {
						city_bank = &found->second;
					}
					break;
				}
			}
		}
		if (city_bank == nullptr) {
			city_bank = &ensure(ws, city.nation, kRolePublic);
		}
		if (city_bank->id.empty()) {
			city_bank = &ensure(ws, city.nation);
		}
		if (city_bank == nullptr) {
			continue;
		}
		const double city_rate = loan_rate(ws, city.nation)
			+ std::max(0.0, city.firm_credit_rate_add);
		double paid_interest = 0.0;
		double interest = 0.0;
		if (city_claims) {
			// B5a: juro do dia quantizado UMA vez (ticks).
			interest = port_to_double(port_to_money(
				port_to_double(city.firm_debt) * city_rate / kDaysPerYear));
			double cash_paid = 0.0;
			double claim_paid = 0.0;
			const double deposit_room = std::max(0.0,
				port_to_double(city_bank->deposits));
			paid_interest = pay_city_liquid(ws, city, interest,
				deposit_room, &cash_paid, &claim_paid);
			const Money burned = b5a_take(city_bank->deposits, cash_paid);
			city_bank->deposits -= burned;
			city_bank->cash += port_to_money(claim_paid);
			city_bank->interest_income += paid_interest;
			money_delta -= burned;
			if (interest - paid_interest > 1e-12) {
				city.firm_credit_arrears += interest - paid_interest;
				city_bank->arrears += interest - paid_interest;
				city.firm_credit_default_days += 1;
			} else {
				city.firm_credit_default_days = 0;
			}
		} else {
			// B5a: juro do dia quantizado UMA vez (ticks).
			interest = port_to_double(port_to_money(std::min(
				port_to_double(city.firm_debt) * city_rate / kDaysPerYear,
				std::max(0.0, port_to_double(city_bank->deposits)))));
			double remaining = std::max(0.0, interest);
			const double from_firm = floor_units(std::min(remaining,
				city.firm_external_room_request(remaining)));
			if (from_firm > 0.0) {
				city.firm_external_pay(from_firm, City::kR1Finance);
				paid_interest += from_firm;
				remaining -= from_firm;
			}
			if (remaining > 0.0) {
				const double from_service = floor_units(std::min(remaining,
					city.service_external_room_request(remaining)));
				if (from_service > 0.0) {
					city.service_external_pay(from_service, City::kR1Finance);
					paid_interest += from_service;
					remaining -= from_service;
				}
			}
			if (paid_interest > 0.0) {
				const Money burned = b5a_take(city_bank->deposits,
					paid_interest);
				city_bank->deposits -= burned;
				city_bank->interest_income += port_to_double(burned);
				money_delta -= burned;
			}
			if (remaining > 1e-12) {
				city.firm_credit_arrears += remaining;
				city_bank->arrears += remaining;
				city.firm_credit_default_days += 1;
			} else {
				city.firm_credit_default_days = 0;
			}
		}
		// Amortização só do excedente ao capital de giro protegido.
		const double working = kWorkingCapitalDays
			* city_business_daily_cost(ws, city_index);
		const double excess = std::max(0.0, city.firm_liquidity() - working);
		if (city_claims) {
			const double claim_room = std::max(0.0,
				city.firm_liquidity() - city.private_total());
			const double deposit_room = std::max(0.0,
				port_to_double(city_bank->deposits));
			const double want_repay = std::min({ port_to_double(city.firm_debt),
				pol.repay_share * excess,
				deposit_room + claim_room });
			double cash_paid = 0.0;
			double claim_paid = 0.0;
			const double repay = pay_city_liquid(ws, city, want_repay,
				deposit_room, &cash_paid, &claim_paid);
			if (repay > 0.0) {
				// B5a/B5e: divida da cidade e ativo do banco com o MESMO
				// `Money`; o passivo local baixa em ticks exatos.
				const Money repaid = port_to_money(repay);
				const double repaid_units = port_to_double(repaid);
				city.firm_debt = city.firm_debt > repaid
					? city.firm_debt - repaid : Money{};
				city_bank->loans -= b5a_take(city_bank->loans,
					repaid_units);
				const Money burned = b5a_take(city_bank->deposits,
					cash_paid);
				city_bank->deposits -= burned;
				city_bank->cash += port_to_money(claim_paid);
				money_delta -= burned;
			}
		} else {
			const double want_repay = std::min({ port_to_double(city.firm_debt),
				pol.repay_share * excess,
				std::max(0.0, port_to_double(city_bank->deposits)) });
			const double repay = std::min(want_repay,
				city.firm_external_room_request(want_repay));
			if (repay > 0.0) {
				const Money repaid = port_to_money(repay);
				const double repaid_units = port_to_double(repaid);
				city.firm_external_pay(repaid_units, City::kR1Finance);
				city.firm_debt = city.firm_debt > repaid
					? city.firm_debt - repaid : Money{};
				city_bank->loans -= b5a_take(city_bank->loans,
					repaid_units);
				city_bank->deposits -= b5a_take(city_bank->deposits,
					repaid_units);
				money_delta -= repaid;
			}
		}
		// Renegociação (máx. declarado): multa + atraso capitalizado.
		if (ws.crisis.enabled
				&& city.firm_credit_arrears > 1e-9
				&& city.firm_credit_renegotiations
					< std::max(0, ws.crisis.credit_max_renegotiations)
				&& city.firm_credit_default_days
					>= std::max(1, ws.crisis.credit_renegotiation_days)) {
			const double base = port_to_double(city.firm_debt)
				+ city.firm_credit_arrears;
			const double fee = std::max(0.0,
				ws.crisis.credit_penalty * base);
			if (city_claims) {
				const double claim_room = std::max(0.0,
					city.firm_liquidity() - city.private_total());
				const double deposit_room = std::max(0.0,
					port_to_double(city_bank->deposits));
				const double target = std::min({ fee,
					city.firm_liquidity(),
					deposit_room + claim_room });
				double cash_paid = 0.0;
				double claim_paid = 0.0;
				const double paid = pay_city_liquid(ws, city, target,
					deposit_room, &cash_paid, &claim_paid);
				if (paid > 0.0) {
					const Money burned = b5a_take(city_bank->deposits,
						cash_paid);
					city_bank->deposits -= burned;
					city_bank->cash += port_to_money(claim_paid);
					city_bank->interest_income += paid;
					money_delta -= burned;
					// B9: acumulador em ticks (uma quantizacao).
					ws.crisis_penalty_paid += port_to_money(paid);
				}
				// B5a/B5e: divida agregada e ativo do banco com o MESMO
				// `Money`.
				const Money recap = port_to_money(
					std::max(0.0, fee - paid));
				city.firm_debt += recap;
				city_bank->loans += recap;
			} else {
				const double penalty = floor_units(std::min({
					std::max(0.0, city.private_total()),
					fee,
					std::max(0.0, port_to_double(city_bank->deposits)) }));
				if (penalty > 0.0) {
					double left = penalty;
					const double p_firm = floor_units(std::min(left,
						city.firm_external_room_request(left)));
					city.firm_external_pay(p_firm, City::kR1Finance);
					left -= p_firm;
					if (left > 0.0) {
						const double p_service = floor_units(std::min(left,
							city.service_external_room_request(left)));
						city.service_external_pay(p_service, City::kR1Finance);
						left -= p_service;
					}
					const double paid = penalty - left;
					const Money burned = b5a_take(city_bank->deposits,
						paid);
					city_bank->deposits -= burned;
					city_bank->interest_income += port_to_double(burned);
					money_delta -= burned;
					// B9: acumulador em ticks (uma quantizacao).
					ws.crisis_penalty_paid += port_to_money(paid);
				}
				// D-126: a parte da multa que o caixa não cobre é capitalizada
				// no principal — dívida e ativo do banco crescem juntos, sem
				// dinheiro.
				const Money recap = port_to_money(
					city.firm_credit_arrears
					+ std::max(0.0, fee - penalty));
				city.firm_debt += recap;
				city_bank->loans += recap;
			}
			city_bank->arrears = std::max(0.0,
				city_bank->arrears - city.firm_credit_arrears);
			city.firm_credit_arrears = 0.0;
			city.firm_credit_default_days = 0;
			city.firm_credit_renegotiations += 1;
			// D-126: o premio `credit_rate_add` entra UMA vez, quando o credito
			// de giro e' concedido (crisis::borrow_city). A renegociacao
			// capitaliza a multa, mas nao soma o premio de novo.
			ws.crisis_renegotiations += 1;
		}
		// Calote após a renegociação: o caixa é tomado e o resto é perda do
		// banco. Trocar depósito por caixa não muda o `money_total`.
		if (city.firm_credit_default_days
				>= std::max(1, pol.default_days)
				&& city.firm_credit_renegotiations
					>= std::max(0, ws.crisis.credit_max_renegotiations)) {
			const double claim = port_to_double(city.firm_debt)
				+ city.firm_credit_arrears;
			const double available = city.private_liquidity();
			const double seized = floor_units(std::min({ available, claim,
				std::max(0.0, port_to_double(city_bank->deposits)) }));
			if (seized > 0.0) {
				double left = seized;
				const double s_firm = floor_units(std::min(left,
					city.firm_external_room_request(left)));
				city.firm_external_pay(s_firm, City::kR1Finance);
				left -= s_firm;
				if (left > 0.0) {
					const double s_service = floor_units(std::min(left,
						city.service_external_room_request(left)));
					city.service_external_pay(s_service, City::kR1Finance);
					left -= s_service;
				}
				const Money burned = b5a_take(city_bank->deposits,
					seized - left);
				city_bank->deposits -= burned;
				city_bank->cash += burned;
			}
			city_bank->loans -= b5a_take(city_bank->loans,
				port_to_double(city.firm_debt));
			city_bank->arrears = std::max(0.0,
				city_bank->arrears - city.firm_credit_arrears);
			city_bank->writeoffs += std::max(0.0,
				claim - seized);
			city_bank->defaults += 1;
			city_bank->last_default_day = ws.day;
			city.firm_debt = Money{};
			city.firm_credit_arrears = 0.0;
			city.firm_credit_default_days = 0;
			city.firm_credit_defaults += 1;
		}
	}
	// 3b. R7.3: servico diario do perfil hipotecario (mesmo modulo de credito).
	// Idempotente por dia: se `phase_housing` ja serviu a cidade hoje,
	// `service_housing_loans_city` devolve false e o historico nao e' tocado
	// de novo. Os testes diretos de `bank::phase` tambem recebem o servico.
	if (ws.housing_credit) {
		SimCore local(ws);
		const SimCore& core_ref = core != nullptr ? *core : local;
		for (std::size_t city_index = 0; city_index < ws.cities.size();
				++city_index) {
			if (!service_housing_loans_city(ws, core_ref, city_index,
					&money_delta)) {
				continue;
			}
			if (ws.housing_rating && city_index < ws.housing.size()) {
				housing::update_credit_history(ws.cities[city_index].pop);
				// R7.3 etapa 3: no dia do calote o historico fica em 0.
				Pop& pop = ws.cities[city_index].pop;
				const CityHousing& house = ws.housing[city_index];
				for (int s = 0; s < kIncomeStrata; ++s) {
					if (house.credit_default_day[s] == ws.day) {
						pop.stratum_credit_history[s] = 0.0;
					}
				}
			}
		}
	}
	// 4. Dividendo mensal ao dono (lucro retido × payout declarado).
	if (ws.day > 0 && ws.day % kDividendPeriodDays == 0) {
		Money deposits_before{};
		if (!(ws.banks_rework.enabled && ws.banks_rework.capital)) {
			for (const auto& row : ws.banks) {
				deposits_before += std::max(Money{}, row.second.deposits);
			}
		}
		distribute_dividends(ws, pol);
		if (!(ws.banks_rework.enabled && ws.banks_rework.capital)) {
			Money deposits_after{};
			for (const auto& row : ws.banks) {
				deposits_after += std::max(Money{}, row.second.deposits);
			}
			// Caminho legado: o dividendo credita o dono e cria o depósito
			// correspondente (dinheiro bancário do dia). No R2a o dividendo é
			// transferência de caixa e `money_delta` não muda.
			money_delta += deposits_after - deposits_before;
		}
	}
	if (bank_money_delta != nullptr) {
		*bank_money_delta = port_to_double(money_delta);
	}
	return defaults;
}

} // namespace bank
} // namespace ogs
