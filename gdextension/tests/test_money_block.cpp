// FASE Blocos / F9.3 - bloco B5 (Dinheiro): credito, sweep, resolucao de
// claims, orcamento e cambio sobre a fixture money_1n.json.
//
// A fixture e' ANDAIME DE TESTE (nao e' dado de jogo): 1 nacao, 2 cidades,
// 3 bancos por papel, Tesouro nacional com orcamento regional, 2 moedas e um
// grupo com um predio de lucro declarado. Cada caso monta o mundo de novo e
// chama as MESMAS portas publicas do jogo (`bank::lend`/`lend_city`,
// `bank::phase`, `bank::sweep_deposits`, `capitalize_public_monthly`,
// `inject_capital`, `reassign_*`/`cut_funding_claims`, `treasury::*`,
// `exchange::tick` e `bop::*`). As assercoes sao de invariante (conservacao de
// dinheiro, limite/capacidade, identidade de claims e do balanco de
// pagamentos), nunca de calibracao. Ver docs/economy/blocks/README.md (7.31).
#include "doctest/doctest.h"
#include "block_world.h"

#include "sim/bank.h"
#include "sim/balance.h"
#include "sim/bop.h"
#include "sim/central_bank.h"
#include "sim/exchange.h"
#include "sim/monetary.h"
#include "sim/save_value.h"
#include "sim/sim_core.h"
#include "sim/treasury.h"

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

const ogs::save::Value& field(const ogs::save::Value& value, const char* key) {
	static const ogs::save::Value kEmpty;
	return value.get(key, kEmpty);
}

ogs::Group& group_of(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("money: grupo ausente: " + id);
}

double funding_total(const ogs::WorldState& ws) {
	double total = 0.0;
	for (const auto& row : ws.banks) {
		total += ogs::port_to_double(row.second.deposits_funding);
	}
	return total;
}

double bank_cash_total(const ogs::WorldState& ws) {
	double total = 0.0;
	for (const auto& row : ws.banks) {
		total += ogs::port_to_double(row.second.cash);
	}
	return total;
}

int currency_index(const ogs::WorldState& ws, const std::string& code) {
	for (std::size_t index = 0; index < ws.currencies.size(); ++index) {
		if (ws.currencies[index].code == code) {
			return static_cast<int>(index);
		}
	}
	return -1;
}

// Sandbox: zera a posicao de um banco para o caso comecar de um estado
// conhecido (nao e' regra de jogo, e' andaime do teste).
void reset_bank(ogs::Bank& bank, double cash, double capital) {
	bank.cash = ogs::port_to_money(cash);
	bank.capital = ogs::port_to_money(capital);
	bank.loans = ogs::port_to_money(0.0);
	bank.arrears = 0.0;
	bank.deposits = ogs::port_to_money(0.0);
	bank.deposits_funding = ogs::port_to_money(0.0);
	bank.bc_borrowing = 0.0;
}

} // namespace

TEST_CASE("dinheiro: fixture money_1n carrega nacao, cidades, bancos, orcamento e moedas") {
	ogs::test::BlockWorld world("money_1n.json");

	CHECK(world.ws.products == 2);
	CHECK(world.ws.cities.size() == 2);
	CHECK(world.ws.groups.size() == 2);
	// 3 bancos por papel, todos presentes (nada e' inventado pelo loader).
	REQUIRE(world.ws.banks.size() == 3);
	const ogs::Bank* pub = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	const ogs::Bank* pri = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	const ogs::Bank* fgn = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRoleForeign);
	REQUIRE(pub != nullptr);
	REQUIRE(pri != nullptr);
	REQUIRE(fgn != nullptr);
	CHECK(pub->name_status == "present");
	CHECK(pub->share == Approx(0.45));
	CHECK(pri->share == Approx(0.40));
	CHECK(fgn->share == Approx(0.15));
	// B5d: a fixture declara dinheiro em TICKS (INT) e o loader le pela porta
	// unica (`Money::from_ticks`); as assercoes sao exatas, nao `Approx`.
	CHECK(pub->cash == ogs::Money::from_ticks(50000000));
	CHECK(pub->capital == ogs::Money::from_ticks(50000000));
	CHECK(pub->capital_target == 1000.0);
	CHECK(pri->cash == ogs::Money::from_ticks(20000000));
	CHECK(pri->capital == ogs::Money::from_ticks(20000000));
	CHECK(fgn->cash == ogs::Money::from_ticks(5000000));
	CHECK(fgn->capital == ogs::Money::from_ticks(5000000));
	CHECK(fgn->owner_kind == "foreign");
	CHECK(fgn->owner_nation == "BBB");
	// Rework bancario ligado nas 3 camadas (R2a/R2b) e o BoP ligado.
	CHECK(world.ws.regional_cash);
	CHECK(world.ws.banks_rework.enabled);
	CHECK(world.ws.banks_rework.capital);
	CHECK(world.ws.banks_rework.deposits);
	CHECK(world.ws.banks_rework.seed_source == "world_new");
	CHECK(world.ws.bop.enabled);
	// Tesouro nacional ligado com o saldo declarado (o resto do orcamento
	// nasce do `start_month`, nao de numero inventado).
	CHECK(world.ws.national_treasury);
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 1000.0);
	// Moedas: XGS (reserva, peg) e AAA_CR (flutuante, taxa base 2,0).
	REQUIRE(world.ws.currencies.size() == 2);
	const int aaa = currency_index(world.ws, "AAA_CR");
	REQUIRE(aaa >= 0);
	CHECK(world.ws.currencies[static_cast<std::size_t>(aaa)].rate
		== Approx(2.0));
	CHECK(world.ws.currencies[static_cast<std::size_t>(aaa)].floating);
	CHECK(world.ws.monetary.at("AAA_CR").rate == Approx(0.04));
	// Predio do grupo: lucro declarado e' o lastro da cobertura de juros.
	const ogs::Building* mill = world.building("BANK_MILL");
	REQUIRE(mill != nullptr);
	CHECK(mill->owner == "national:AAA_FIRMS");
	CHECK(ogs::port_to_double(mill->profit) == Approx(10.0));
}

TEST_CASE("dinheiro: a fixture money_1n declara as folhas monetarias em TICKS (INT)") {
	// B5d: dinheiro da fixture e' tick inteiro (unidade do save v48). A
	// varredura abaixo reprova se alguem voltar a declarar a folha em FLOAT -
	// o loader aceita por compatibilidade, mas a fixture do bloco e' exata.
	ogs::save::Value root;
	std::string error;
	REQUIRE_MESSAGE(ogs::save::parse_json_file(
		ogs::test::block_fixture_path("money_1n.json"), root, error), error);

	std::string outside;
	const auto require_int = [&outside](const ogs::save::Value& value,
			const std::string& path) {
		// Ausente = default do struct (nao e' folha da fixture); declarada
		// monetaria, tem de ser INT.
		if (value.get_type() != ogs::save::Value::NIL
				&& value.get_type() != ogs::save::Value::INT) {
			outside += "\n  " + path;
		}
	};
	const ogs::save::Value& cities = field(root, "cities");
	for (int index = 0; index < cities.size(); ++index) {
		const ogs::save::Value& row = cities[index];
		for (const char* key : {"firm_cash", "service_cash",
				"government_budget"}) {
			require_int(field(row, key),
				"cities[" + std::to_string(index) + "]." + key);
		}
	}
	const ogs::save::Value& buildings = field(root, "buildings");
	for (int index = 0; index < buildings.size(); ++index) {
		require_int(field(buildings[index], "opex"),
			"buildings[" + std::to_string(index) + "].opex");
	}
	const ogs::save::Value& groups = field(root, "groups");
	for (int index = 0; index < groups.size(); ++index) {
		require_int(field(groups[index], "cash"),
			"groups[" + std::to_string(index) + "].cash");
	}
	const ogs::save::Value& money = field(root, "money");
	const ogs::save::Value& banks = field(money, "banks");
	for (int index = 0; index < banks.size(); ++index) {
		const ogs::save::Value& row = banks[index];
		for (const char* key : {"cash", "capital", "capital_target"}) {
			require_int(field(row, key),
				"money.banks[" + std::to_string(index) + "]." + key);
		}
	}
	const ogs::save::Value& balance = field(field(money, "treasury"),
		"balance");
	for (const auto& entry : balance.entries()) {
		require_int(entry.second, "money.treasury.balance." + entry.first);
	}
	CHECK_MESSAGE(outside.empty(),
		"folhas monetarias em FLOAT na fixture:" << outside);

	// E o valor carrega exato: 5.000 unidades = 50.000.000 ticks.
	ogs::test::BlockWorld world("money_1n.json");
	const ogs::Bank* pub = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	REQUIRE(pub != nullptr);
	CHECK(pub->cash == ogs::Money::from_ticks(50000000));
	CHECK(pub->capital.ticks == 50000000);
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 1000.0);
	CHECK(ogs::port_to_double(group_of(world.ws, "AAA_FIRMS").cash)
		== 1000.0);
}

TEST_CASE("dinheiro: taxa do emprestimo = taxa basica da moeda + spread da politica") {
	ogs::test::BlockWorld world("money_1n.json");

	const ogs::bank::Policy policy = ogs::bank::policy(world.ws);
	CHECK(policy.enabled);
	CHECK(policy.spread == Approx(0.02));
	// A taxa basica vem da moeda da nacao (AAA_CR, 4%) e o spread declarado
	// soma 2 p.p.; o mesmo numero que a fase de credito usa.
	CHECK(ogs::bank::loan_rate(world.ws, "AAA") == Approx(0.06));
	CHECK(ogs::monetary::rate_for_nation(world.ws, "AAA") == Approx(0.04));
	// Nacao sem moeda declarada: a taxa e' AUSENTE (0), nunca inventada.
	CHECK(ogs::monetary::rate_for_nation(world.ws, "BBB") == 0.0);
}

TEST_CASE("dinheiro: limite de credito segue alavancagem e cobertura de juros") {
	ogs::test::BlockWorld world("money_1n.json");

	ogs::Group& firms = group_of(world.ws, "AAA_FIRMS");
	const ogs::balance::GroupSheet sheet =
		ogs::balance::group_sheet(world.ws, firms);
	REQUIRE(sheet.net_worth() == Approx(1000.0));
	REQUIRE(sheet.daily_profit == Approx(10.0));
	const double rate = ogs::bank::loan_rate(world.ws, "AAA");
	const double by_leverage = 1.0 * sheet.net_worth();
	const double by_cover = sheet.daily_profit * ogs::bank::kDaysPerYear
		/ (rate * ogs::bank::kInterestCoverDefault);
	const double expected = std::min(by_leverage, by_cover) - sheet.debt
		- sheet.payables;
	CHECK(ogs::bank::credit_limit(world.ws, firms) == Approx(expected));
	// A alavancagem (1x o patrimonio) e' o ramo que prende: 1.000.
	CHECK(ogs::bank::credit_limit(world.ws, firms) == Approx(1000.0));

	// Grupo sem lucro medido: a cobertura de juros zera o limite (nao se
	// inventa credito para quem nao cobre o juro).
	ogs::Group& loss = group_of(world.ws, "AAA_LOSS");
	CHECK(ogs::bank::credit_limit(world.ws, loss) == 0.0);
}

TEST_CASE("dinheiro: lend cria deposito bancario, respeita o limite e recusa sem limite") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::Group& firms = group_of(world.ws, "AAA_FIRMS");
	const double limit = ogs::bank::credit_limit(world.ws, firms);
	REQUIRE(limit > 0.0);
	const double money_before = world.core.money_total();

	// Pedido acima do limite: o concedido e' exatamente o limite.
	double granted = 0.0;
	std::string error;
	REQUIRE(ogs::bank::lend(world.ws, "AAA_FIRMS", limit * 2.5, &granted,
		&error));
	CHECK(error.empty());
	CHECK(granted == limit);
	// O emprestimo cria DEPOSITO (dinheiro bancario): `money_total` sobe pelo
	// concedido e o passivo do banco cresce junto (D_l).
	CHECK(world.core.money_total() - money_before == granted);
	CHECK(ogs::port_to_double(firms.cash) == 1000.0 + granted);
	// B5d: os dois lados do lancamento saem do MESMO numero quantizado.
	const ogs::Money disbursed = ogs::port_to_money(granted);
	CHECK(firms.debt == disbursed);
	REQUIRE(firms.debt_claims.size() == 1);
	CHECK(firms.debt_claims[0].principal == disbursed);
	const ogs::Bank* lender = ogs::bank::find_id(world.ws,
		firms.debt_claims[0].bank_id);
	REQUIRE(lender != nullptr);
	CHECK(lender->loans == disbursed);
	CHECK(lender->deposits == disbursed);

	// Grupo sem lucro: recusa por limite e nada e' criado.
	double refused = 99.0;
	CHECK_FALSE(ogs::bank::lend(world.ws, "AAA_LOSS", 100.0, &refused,
		&error));
	CHECK(refused == 0.0);
	CHECK(error == "sem limite de credito");

	// Credito desligado: a mesma porta recusa antes de olhar o limite.
	const double money_mid = world.core.money_total();
	world.ws.bank_credit_enabled = false;
	CHECK_FALSE(ogs::bank::lend(world.ws, "AAA_FIRMS", 10.0, &refused,
		&error));
	CHECK(error == "credito desligado");
	CHECK(world.core.money_total() == Approx(money_mid));
}

TEST_CASE("dinheiro: a capacidade nova do banco limita o desembolso") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::Group& firms = group_of(world.ws, "AAA_FIRMS");

	// So' o papel privado tem folga: capital 10 e caixa 10, alvo de
	// adequacao de 10% -> capacidade = min(10/0,10; 10/0,10) = 100.
	ogs::Bank& public_bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	ogs::Bank& private_bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	ogs::Bank& foreign_bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRoleForeign);
	reset_bank(public_bank, 0.0, 0.0);
	reset_bank(foreign_bank, 0.0, 0.0);
	reset_bank(private_bank, 10.0, 0.0);
	CHECK(ogs::bank::capacity(world.ws, private_bank) == Approx(100.0));

	const double money_before = world.core.money_total();
	double granted = 0.0;
	std::string error;
	REQUIRE(ogs::bank::lend(world.ws, "AAA_FIRMS", 500.0, &granted, &error));
	CHECK(granted == 100.0);
	const ogs::Money disbursed = ogs::port_to_money(granted);
	CHECK(private_bank.loans == disbursed);
	CHECK(private_bank.deposits == disbursed);
	CHECK(world.core.money_total() - money_before == granted);
}

TEST_CASE("dinheiro: lend_city financia o caixa das firmas e registra o claim") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::City& city = world.city("BANK");
	const double private_before = city.private_total();
	const double money_before = world.core.money_total();

	double granted = 0.0;
	std::string error;
	REQUIRE(ogs::bank::lend_city(world.ws, "BANK", 300.0, &granted, &error));
	CHECK(granted == 300.0);
	CHECK(city.firm_debt == ogs::port_to_money(300.0));
	CHECK(city.private_total() - private_before == granted);
	const ogs::Money disbursed = ogs::port_to_money(granted);
	REQUIRE(city.firm_debt_claims.size() == 1);
	CHECK(city.firm_debt_claims[0].principal == disbursed);
	const ogs::Bank* bank = ogs::bank::find_id(world.ws,
		city.firm_debt_claims[0].bank_id);
	REQUIRE(bank != nullptr);
	CHECK(bank->role == ogs::bank::kRolePublic);
	CHECK(bank->loans == disbursed);
	CHECK(bank->deposits == disbursed);
	CHECK(world.core.money_total() - money_before == granted);

	// Cidade desconhecida e valor invalido sao recusados sem tocar o estado.
	double refused = 1.0;
	CHECK_FALSE(ogs::bank::lend_city(world.ws, "NAO_EXISTE", 10.0, &refused,
		&error));
	CHECK(refused == 0.0);
	CHECK(error == "cidade desconhecida");
}

TEST_CASE("dinheiro: sweep move o excesso das regioes e o claim fecha com o funding") {
	ogs::test::BlockWorld world("money_1n.json");
	const double money_before = world.core.money_total();
	const double cash_before = bank_cash_total(world.ws);
	const double group_before =
		ogs::port_to_double(group_of(world.ws, "AAA_FIRMS").cash);
	REQUIRE(world.core.money_total() > 0.0);

	// Todo o caixa privado esta acima do colchao protegido (sem gasto de
	// comida e sem limite regional): 1.700 vai ao banco e vira claim.
	world.core.phase_bank_deposits();

	CHECK(world.city("BANK").private_total() == 0.0);
	CHECK(world.city("TOWN").private_total() == 0.0);
	CHECK(bank_cash_total(world.ws) - cash_before == 1700.0);
	CHECK(funding_total(world.ws) == 1700.0);
	// O claim do depositante e o D_f do banco sao o MESMO dinheiro.
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== funding_total(world.ws));
	// O caixa do mundo nao muda: so' troca de bolso (regiao -> banco).
	CHECK(world.core.money_total() == money_before);
	// O grupo sem custo medido fica com o caixa (nao ha "excesso" a varrer).
	CHECK(ogs::port_to_double(group_of(world.ws, "AAA_FIRMS").cash)
		== group_before);

	// Repetir o dia nao duplica o sweep (nao ha mais excesso).
	const double funding_once = funding_total(world.ws);
	world.core.phase_bank_deposits();
	CHECK(funding_total(world.ws) == funding_once);
	CHECK(world.core.money_total() == money_before);
}

TEST_CASE("dinheiro: capitalizacao publica mensal paga do Tesouro e conserva dinheiro") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::Bank& public_bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	// Banco nasce sem capital pago e com alvo de 100; o Tesouro tem 1.000.
	public_bank.capital = ogs::port_to_money(0.0);
	public_bank.capital_target = 100.0;
	const double money_before = world.core.money_total();
	const double treasury_before = ogs::treasury::balance(world.ws, "AAA");
	REQUIRE(treasury_before == Approx(1000.0));

	ogs::bank::capitalize_public_monthly(world.ws);

	// Aporte de 10% do saldo disponivel: 100 sai do Tesouro e vira caixa e
	// capital do banco. Nenhum dinheiro e' criado.
	CHECK(public_bank.capital == ogs::Money::from_ticks(1000000));
	CHECK(ogs::port_to_double(public_bank.cash) == 5100.0);
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 900.0);
	CHECK(public_bank.seed_scale == Approx(1.0));
	CHECK(world.ws.treasury_spent_total == 100.0);
	CHECK(world.core.money_total() == money_before);

	// Alvo atingido: a segunda passada nao paga de novo.
	ogs::bank::capitalize_public_monthly(world.ws);
	CHECK(public_bank.capital == ogs::Money::from_ticks(1000000));
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 900.0);
}

TEST_CASE("dinheiro: inject_capital privado sai da poupanca e conserva dinheiro") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::City& city = world.city("BANK");
	// Poupanca das familias declarada no caso (o bloco Pessoas nao roda aqui).
	city.pop.stratum_savings[4] = ogs::port_to_money(300.0);
	city.pop.savings = ogs::port_to_money(300.0);
	ogs::Bank& private_bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	const double money_before = world.core.money_total();

	double paid = 0.0;
	std::string error;
	CHECK(ogs::bank::inject_capital(world.ws, "AAA",
		ogs::bank::kRolePrivate, 200.0, &paid, &error) == 200.0);
	CHECK(paid == 200.0);
	CHECK(ogs::port_to_double(private_bank.cash) == 2200.0);
	CHECK(private_bank.capital == ogs::Money::from_ticks(22000000));
	CHECK(ogs::port_to_double(city.pop.savings) == 100.0);
	CHECK(city.pop.stratum_savings[4].ticks
		== ogs::port_to_money(100.0).ticks);
	CHECK(world.core.money_total() == money_before);

	// Pedido acima da poupanca paga so' o que existe (nunca cria dinheiro).
	CHECK(ogs::bank::inject_capital(world.ws, "AAA",
		ogs::bank::kRolePrivate, 500.0, &paid, &error) == 100.0);
	CHECK(ogs::port_to_double(city.pop.savings) == 0.0);
	CHECK(world.core.money_total() == money_before);
}

TEST_CASE("dinheiro: phase_credit cobra juro e amortiza destruindo deposito") {
	ogs::test::BlockWorld world("money_1n.json");
	double granted = 0.0;
	std::string error;
	REQUIRE(ogs::bank::lend(world.ws, "AAA_FIRMS", 400.0, &granted, &error));
	REQUIRE(granted == Approx(400.0));
	double deposits_before = 0.0;
	for (const auto& row : world.ws.banks) {
		deposits_before += ogs::port_to_double(row.second.deposits);
	}
	const double money_before = world.core.money_total();

	double delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &delta);

	// Sem insolvencia. Juro pago e amortizacao destroem deposito do tomador
	// e caixa: o `money_total` cai exatamente o que o banco reporta.
	CHECK(defaults == 0);
	double deposits_after = 0.0;
	for (const auto& row : world.ws.banks) {
		deposits_after += ogs::port_to_double(row.second.deposits);
	}
	CHECK(deposits_after < deposits_before);
	CHECK(deposits_after == 0.0);
	const double observed = world.core.money_total() - money_before;
	CHECK(observed == -(deposits_before - deposits_after));
	CHECK(delta == observed);
	// O juro do dia consumiu parte do deposito antes da amortizacao: sobra um
	// residuo de divida menor que um dia de juro, nunca capitalizada calada.
	CHECK(ogs::port_to_double(group_of(world.ws, "AAA_FIRMS").debt) < 1.0);
}

TEST_CASE("dinheiro: resolucao de claims move o claim sem criar nem destruir dinheiro") {
	ogs::test::BlockWorld world("money_1n.json");
	world.core.phase_bank_deposits();

	// Banco com claim de funding e outro presente para receber a carteira.
	std::string from;
	std::string to;
	for (const auto& row : world.ws.banks) {
		if (ogs::port_to_double(row.second.deposits_funding) > 1e-9) {
			from = row.first;
		} else if (row.second.name_status == "present") {
			to = row.first;
		}
	}
	REQUIRE_FALSE(from.empty());
	REQUIRE_FALSE(to.empty());
	const double money_before = world.core.money_total();
	const double funding_before = funding_total(world.ws);
	const double claims_before = ogs::bank::deposit_claims_total(world.ws);

	// Bail-in pro rata de 100: o claim e o D_f caem JUNTOS, sem tocar caixa.
	const double cut = ogs::bank::cut_funding_claims(world.ws, from, 100.0);
	CHECK(cut == Approx(100.0));
	CHECK(funding_total(world.ws) == Approx(funding_before - cut));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== Approx(claims_before - cut));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== funding_total(world.ws));
	CHECK(world.core.money_total() == money_before);

	// Carteira de divida: o credor que sai passa a divida ao comprador.
	double granted = 0.0;
	std::string error;
	REQUIRE(ogs::bank::lend(world.ws, "AAA_FIRMS", 50.0, &granted, &error));
	// O emprestimo cria deposito bancario: o `money_total` sobe pelo concedido
	// e o valor vira a referencia do resto do caso.
	const double money_after_lend = world.core.money_total();
	CHECK(money_after_lend == Approx(money_before + granted));
	ogs::Group& firms = group_of(world.ws, "AAA_FIRMS");
	REQUIRE(firms.debt_claims.size() == 1);
	const std::string debt_from = firms.debt_claims[0].bank_id;
	const double principal_before = ogs::port_to_double(firms.debt_claims[0].principal);
	std::string debt_to;
	for (const auto& row : world.ws.banks) {
		if (row.first != debt_from) {
			debt_to = row.first;
			break;
		}
	}
	REQUIRE_FALSE(debt_to.empty());
	ogs::bank::reassign_debt_claims(world.ws, debt_from, debt_to);
	REQUIRE(firms.debt_claims.size() == 1);
	CHECK(firms.debt_claims[0].bank_id == debt_to);
	CHECK(ogs::port_to_double(firms.debt_claims[0].principal) == Approx(principal_before));

	// Contas de deposito da cidade: o claim muda de dono, a soma nao muda.
	const double city_claims_before = world.city("BANK").claim_total()
		+ world.city("TOWN").claim_total();
	ogs::bank::reassign_claims(world.ws, from, to);
	CHECK(world.city("BANK").claim_total() + world.city("TOWN").claim_total()
		== city_claims_before);
	CHECK(world.core.money_total() == money_after_lend);
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== funding_total(world.ws));
}

TEST_CASE("dinheiro: orcamento regional rateia o Tesouro e a reconciliacao conserva dinheiro") {
	ogs::test::BlockWorld world("money_1n.json");
	ogs::City& bank_city = world.city("BANK");
	ogs::City& town = world.city("TOWN");
	// O load ja' abriu o mes com saldo 0; o caso abre com 1.000 no Tesouro.
	const double money_before = world.core.money_total();
	const double limit_total = ogs::treasury::start_month(world.ws);

	// Rateio por populacao com piso por regiao: 75% / 25% de 1.000. Sem a
	// camada urbana (sem `CityGov`) a fatia de obras fica nos servicos.
	CHECK(limit_total == 1000.0);
	CHECK(bank_city.regional_budget_limit_month == 750.0);
	CHECK(town.regional_budget_limit_month == 250.0);
	CHECK(ogs::port_to_double(bank_city.government_budget) == Approx(750.0));
	CHECK(ogs::port_to_double(town.government_budget) == Approx(250.0));
	// A dotacao e' LIMITE, nao carteira: o dinheiro continua no Tesouro.
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 1000.0);
	CHECK(world.core.money_total() == money_before);

	// A regiao gasta 100 pagando a um grupo: o dinheiro sai do contador e
	// entra no caixa do grupo; a reconciliacao da fase fiscal debita o
	// Tesouro pelo mesmo valor (o total nao muda).
	bank_city.government_budget -= ogs::port_to_money(100.0);
	group_of(world.ws, "AAA_FIRMS").cash += ogs::port_to_money(100.0);
	CHECK(world.core.money_total() == money_before + 100.0);
	world.core.phase_fiscal();
	CHECK(ogs::treasury::balance(world.ws, "AAA") == 900.0);
	CHECK(bank_city.regional_budget_spent_month == 100.0);
	CHECK(ogs::treasury::balance(world.ws, "AAA")
		+ ogs::port_to_double(group_of(world.ws, "AAA_FIRMS").cash)
		== 2000.0);
	CHECK(world.core.money_total() == money_before);
}

TEST_CASE("dinheiro: cambio flutuante respeita a banda e o peg segue a paridade") {
	ogs::test::BlockWorld world("money_1n.json");
	const int index = currency_index(world.ws, "AAA_CR");
	REQUIRE(index >= 0);
	ogs::Currency& currency = world.ws.currencies[
		static_cast<std::size_t>(index)];
	REQUIRE(currency.rate == Approx(2.0));
	const double money_before = world.core.money_total();

	// Superavit medido: a pressao positiva valoriza 0,05%/dia e fica dentro
	// da banda +-10% do base (2,0 -> <= 2,2).
	currency.balance_ema = 500.0;
	currency.gross_ema = 1000.0;
	world.core.phase_fx();
	CHECK(currency.rate > 2.0);
	CHECK(currency.rate <= Approx(2.2));
	CHECK(world.core.money_total() == Approx(money_before));

	// No teto da banda o passo nao estoura: a taxa fica em 2,2.
	currency.rate = 2.2;
	currency.balance_ema = 500.0;
	world.core.phase_fx();
	CHECK(currency.rate == Approx(2.2));

	// Regime fixo: a taxa segue a paridade declarada (1,5), nao o drift.
	currency.floating = false;
	currency.exchange_regime = ogs::central_bank::kRegimePeg;
	world.ws.fx["AAA_CR"].parity = 1.5;
	world.core.phase_fx();
	CHECK(currency.rate == Approx(1.5));
	CHECK(ogs::exchange::effective_regime(world.ws, currency)
		== ogs::central_bank::kRegimePeg);
}

TEST_CASE("dinheiro: bop fecha a identidade do dia e conta a violacao") {
	ogs::test::BlockWorld world("money_1n.json");
	REQUIRE(world.ws.bop.enabled);
	world.ws.day = 0;

	// Exportacao de 40 paga pelo exterior: X cai 40 e o CA sobe 40 (o mesmo
	// ponto em que o nucleo move `foreign_cash`).
	ogs::bop::reset_day(world.ws);
	world.ws.foreign_cash -= ogs::port_to_money(40.0);
	ogs::bop::note_x(world.ws, "AAA", "export", -40.0, 40.0, 0.0);
	ogs::bop::close_day(world.ws);
	CHECK(world.ws.bop.closed_day == 0);
	CHECK(world.ws.bop.dx_day == Approx(-40.0));
	CHECK(std::abs(world.ws.bop.identity_residual) < 1e-9);
	CHECK(std::abs(world.ws.bop.mirror_residual) < 1e-9);
	CHECK(std::abs(world.ws.bop.nation_residual_day) < 1e-9);
	CHECK(world.ws.bop.violations == 0);
	CHECK(world.ws.bop.ca.at("AAA") == Approx(40.0));
	CHECK(world.ws.bop.df.at("AAA") == Approx(-40.0));
	CHECK(world.ws.bop.ca_currency.at("AAA_CR") == Approx(40.0));
	// Idempotente no mesmo dia.
	ogs::bop::close_day(world.ws);
	CHECK(world.ws.bop.violations == 0);

	// X se move sem contrapartida: a identidade acusa a violacao.
	world.ws.day = 1;
	ogs::bop::reset_day(world.ws);
	world.ws.foreign_cash -= ogs::port_to_money(10.0);
	ogs::bop::close_day(world.ws);
	CHECK(world.ws.bop.unclosed);
	CHECK(world.ws.bop.identity_residual == Approx(-10.0));
	CHECK(world.ws.bop.violations == 1);

	// Defesa cambial: a reserva vendida grava dR/KA do par na nacao e move o
	// ativo externo privado; a identidade do dia fecha.
	world.ws.day = 2;
	ogs::bop::reset_day(world.ws);
	const int index = currency_index(world.ws, "AAA_CR");
	REQUIRE(index >= 0);
	ogs::bop::note_defence(world.ws,
		world.ws.currencies[static_cast<std::size_t>(index)], 30.0, true);
	ogs::bop::close_day(world.ws);
	CHECK(world.ws.bop.dr.at("AAA") == Approx(30.0));
	CHECK(world.ws.bop.ka.at("AAA") == Approx(-30.0));
	CHECK(world.ws.bop.fx_private.at("AAA_CR") == Approx(30.0));
	CHECK(std::abs(world.ws.bop.identity_residual) < 1e-9);
	CHECK(world.ws.bop.violations == 1);
}


namespace {

// D-140 (QA a): so' a mensagem da conservacao de dinheiro (as demais
// identidades da fixture nao entram nesta assercao).
std::vector<std::string> conservation_violations(
		const std::vector<std::string>& violations) {
	std::vector<std::string> out;
	for (const std::string& row : violations) {
		if (row.rfind("dinheiro não conservado (ticks)", 0) == 0) {
			out.push_back(row);
		}
	}
	return out;
}

} // namespace

// D-140/QA c - POR QUE A IDENTIDADE EXATA MORA AQUI: a conservacao de dinheiro
// e' comparada tick a tick NESTE caso (`check_invariants` com tolerancia zero:
// 1 tick injetado reprova). Os ~150 `money_total() == Approx(...)` espalhados
// pelos testes de comportamento continuam em unidades DE PROPOSITO: ali a
// assercao e' "o total nao se moveu neste cenario", e meio tick e' ruido de
// exibicao (`Money` -> unidades -> `double`); reescrever todos para igualdade
// de ticks nao acrescentaria cobertura e acoplaria cada cenario a aritmetica do
// acumulador. Nao relaxe ESTE caso: e' ele que paga a tolerancia zero.
TEST_CASE("dinheiro: conservacao em ticks tem tolerancia ZERO (1 tick injetado reprova)") {
	ogs::test::BlockWorld world("money_1n.json");
	// A criacao legitima do dia e' contada em ticks; zera para isolar a injecao.
	world.ws.emission_today = 0.0;
	world.ws.bank_money_today = 0.0;
	const std::int64_t before_ticks = world.core.money_total_ticks();
	const double before_units = world.core.money_total();
	REQUIRE(before_ticks != 0);  // o teste nao e' vacuo

	// Sem vazamento, a conservacao EXATA passa.
	CHECK(conservation_violations(
		world.core.check_invariants(before_units, before_ticks)).empty());

	// Um UNICO tick num caixa `Money` tem de reprovar (a tolerancia antiga
	// de 1e-3 unidade = 10 ticks deixaria passar).
	world.ws.transport_cash += ogs::Money::from_ticks(1);
	const std::vector<std::string> flagged = conservation_violations(
		world.core.check_invariants(before_units, before_ticks));
	REQUIRE(flagged.size() == 1);
	CHECK(flagged[0].find("delta_ticks=1") != std::string::npos);

	// A enumeracao de caixa do balanco NAO acusa: o tick injetado entrou nos
	// dois lados; quem aponta o dinheiro criado do nada e' a conservacao.
	for (const std::string& row : world.core.check_invariants(
			before_units, before_ticks)) {
		CHECK(row.rfind("enumera", 0) != 0);
	}

	// Devolver o tick faz a conservacao voltar a fechar.
	world.ws.transport_cash -= ogs::Money::from_ticks(1);
	CHECK(conservation_violations(
		world.core.check_invariants(before_units, before_ticks)).empty());
}
