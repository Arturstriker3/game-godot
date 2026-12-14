// Testes do banco: conservacao de dinheiro (D-128), identidade do banco e
// credor declarado. So C++ puro: nenhuma API do Godot.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/bank.h"
#include "sim/sim_core.h"

#include <map>
#include <string>

using doctest::Approx;

namespace {

// Grupo estatal sem predios: para o banco publico, com o passivo que o teste
// quiser. `cash` e o deposito do grupo no banco (dinheiro do mundo).
ogs::Group make_group(const std::string& id, double cash) {
	ogs::Group group;
	group.id = id;
	group.name = id;
	group.origin_nation = "AAA";
	group.state_owned = true;
	group.cash = ogs::port_to_money(cash);
	return group;
}

} // namespace

TEST_CASE("bank: posicao vazia nao cria nem destroi dinheiro") {
	ogs::test::PocketWorld world;
	// O fixture cria o banco publico com saldo zero: a fase sai cedo.
	double delta = 123.0;
	const int defaults = ogs::bank::phase(world.ws, &delta);
	CHECK(defaults == 0);
	CHECK(delta == Approx(0.0));
}

TEST_CASE("bank: calote (seizure) conserva o dinheiro - D-128") {
	ogs::test::PocketWorld world;
	world.ws.bank_default_days = 1;  // insolvente hoje -> executa hoje

	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.cash = ogs::Money{};
	bank.deposits = ogs::port_to_money(500.0);  // o caixa do grupo e este deposito
	bank.loans = ogs::port_to_money(0.0);
	bank.arrears = 1000.0;

	ogs::Group group = make_group("AAA_STATE", 500.0);
	group.credit_arrears = 1000.0;  // passivo -> patrimonio negativo
	world.ws.groups.push_back(group);
	world.core.rebuild_indexes();

	const double money_before = world.core.money_total();
	double delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &delta);

	CHECK(defaults == 1);
	// A tomada troca deposito por caixa do banco: o fluxo BANCARIO do dia e 0.
	CHECK(delta == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::port_to_double(world.ws.groups.back().cash) == Approx(0.0));
	CHECK(world.ws.groups.back().credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.cash) == Approx(500.0));
	CHECK(bank.arrears == Approx(0.0));
	CHECK(bank.writeoffs == Approx(500.0));
	CHECK(bank.defaults == 1);
}

TEST_CASE("bank: amortizacao destroi deposito e o delta fecha a identidade - D-128") {
	ogs::test::PocketWorld world;
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.cash = ogs::Money{};
	bank.deposits = ogs::port_to_money(1000.0);
	bank.loans = ogs::port_to_money(400.0);

	ogs::Group group = make_group("AAA_AMORT", 1000.0);
	group.debt = ogs::port_to_money(400.0);  // abaixo de metade do caixa: amortiza inteiro
	world.ws.groups.push_back(group);
	world.core.rebuild_indexes();

	// Juro do dia (taxa basica 0 sem moeda no fixture + spread 2 p.p.).
	const double interest = 400.0 * ogs::bank::loan_rate(world.ws, "AAA")
		/ ogs::bank::kDaysPerYear;
	const double money_before = world.core.money_total();
	double delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &delta);

	CHECK(defaults == 0);
	// Sem caixa de giro (daily_cost 0), metade do caixa amortiza a divida.
	CHECK(ogs::port_to_double(world.ws.groups.back().debt) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.loans) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(1000.0 - interest - 400.0));
	CHECK(delta == Approx(-(400.0 + interest)));
	// money_after = money_before + bank_money_delta (o invariante da D-128).
	CHECK(world.core.money_total() == Approx(money_before + delta));
}

TEST_CASE("bank: patrimonio e lucro retido seguem ativos menos passivos") {
	ogs::Bank bank;
	bank.cash = ogs::port_to_money(100.0);
	bank.loans = ogs::port_to_money(200.0);
	bank.arrears = 50.0;
	bank.bc_borrowing = 20.0;
	bank.deposits = ogs::port_to_money(150.0);
	bank.capital = ogs::port_to_money(40.0);

	CHECK(ogs::bank::equity(bank) == Approx(180.0));
	CHECK(ogs::bank::retained(bank) == Approx(140.0));
}

TEST_CASE("bank: grupo estatal toma do banco publico") {
	ogs::test::PocketWorld world;
	ogs::bank::ensure(world.ws, "AAA", ogs::bank::kRolePublic);
	ogs::bank::ensure(world.ws, "AAA", ogs::bank::kRolePrivate);
	const ogs::Group group = make_group("AAA_STATE", 10.0);

	const ogs::Bank* lender = ogs::bank::lender(world.ws, group);
	REQUIRE(lender != nullptr);
	CHECK(lender->role == ogs::bank::kRolePublic);
}

TEST_CASE("bank: totais somam depositos e divida dos grupos") {
	ogs::test::PocketWorld world;
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.deposits = ogs::port_to_money(250.0);

	ogs::Group first = make_group("AAA_ONE", 0.0);
	first.debt = ogs::port_to_money(100.0);
	ogs::Group second = make_group("AAA_TWO", 0.0);
	second.debt = ogs::port_to_money(50.0);
	world.ws.groups.push_back(first);
	world.ws.groups.push_back(second);

	CHECK(ogs::bank::deposits_total(world.ws) == Approx(250.0));
	CHECK(ogs::bank::total_group_debt(world.ws) == Approx(150.0));
}

TEST_CASE("§12.3.9: recusa de banco separada nos cinco sub-motivos") {
	// Cada mensagem EXATA de `lend` tem um rotulo proprio; desconhecida cai em
	// `banco_outro`. E' o mapa que o portao de reabertura usa para nao colapsar
	// as cinco causas num contador "banco" so'.
	const std::map<std::string, std::string> expected = {
		{"sem capacidade de credito", "banco_sem_capacidade"},
		{"nacao sem banco", "banco_sem_banco"},
		{"credito cortado pelo capital do banco", "banco_cortado_capital"},
		{"abaixo do minimo (tudo ou nada)", "banco_tudo_ou_nada"},
		{"sem limite de credito", "banco_sem_limite"},
	};
	for (const auto& row : expected) {
		CHECK(std::string(ogs::bank::reopen_credit_refusal_reason(
			row.first)) == row.second);
	}
	CHECK(std::string(ogs::bank::reopen_credit_refusal_reason(
		"qualquer outra")) == "banco_outro");
	// Nenhum rotulo se repete: cada causa incrementa o seu proprio contador.
	CHECK(ogs::bank::reopen_credit_refusal_reason("nacao sem banco")
		!= ogs::bank::reopen_credit_refusal_reason("sem limite de credito"));
}

TEST_CASE("§12.3.9: recusas reais de lend caem no sub-motivo certo") {
	// Sem limite: grupo sem patrimonio nem lucro -> `credit_limit` zero antes
	// de qualquer banco. O contador sobe em `banco_sem_limite`.
	{
		ogs::test::PocketWorld world;
		ogs::Group poor = make_group("AAA_POOR", 0.0);
		world.ws.groups.push_back(poor);
		world.core.rebuild_indexes();
		double out = 0.0;
		std::string error;
		std::map<std::string, int> refused;
		if (!ogs::bank::lend(world.ws, "AAA_POOR", 100.0, &out, &error)) {
			++refused[ogs::bank::reopen_credit_refusal_reason(error)];
		}
		CHECK(error == "sem limite de credito");
		CHECK(refused["banco_sem_limite"] == 1);
		CHECK(refused.size() == 1);
	}
	// Sem capacidade: com depositos, o portao exige um banco com capacidade
	// NOVA positiva; o banco zerado nao entra e o pedido e' recusado com
	// `banco_sem_capacidade` (nao mais `banco`).
	{
		ogs::test::PocketWorld world;
		world.ws.banks_rework.enabled = true;
		world.ws.banks_rework.capital = true;
		world.ws.banks_rework.deposits = true;
		ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		bank.name_status = "present";
		bank.share = 1.0;
		bank.cash = ogs::Money{};
		bank.loans = ogs::port_to_money(0.0);
		bank.arrears = 0.0;
		bank.bc_borrowing = 0.0;
		bank.deposits = ogs::port_to_money(0.0);
		bank.deposits_funding = ogs::port_to_money(0.0);
		ogs::Group group = make_group("AAA_CAP", 10.0);
		world.ws.groups.push_back(group);
		world.core.rebuild_indexes();
		const double limit = 1000.0;  // override do portao de capacidade
		double out = 0.0;
		std::string error;
		std::map<std::string, int> refused;
		if (!ogs::bank::lend(world.ws, "AAA_CAP", 100.0, &out, &error,
				&limit)) {
			++refused[ogs::bank::reopen_credit_refusal_reason(error)];
		}
		CHECK(error == "sem capacidade de credito");
		CHECK(refused["banco_sem_capacidade"] == 1);
		// Tudo ou nada: o banco agora tem capacidade, mas o pedido concedido
		// (1000) fica abaixo do minimo (5000) -> recusa em `banco_tudo_ou_nada`.
		bank.cash = ogs::port_to_money(1.0e6);
		double out2 = 0.0;
		std::string error2;
		std::map<std::string, int> refused2;
		if (!ogs::bank::lend(world.ws, "AAA_CAP", 1000.0, &out2, &error2,
				&limit, 5000.0)) {
			++refused2[ogs::bank::reopen_credit_refusal_reason(error2)];
		}
		CHECK(error2 == "abaixo do minimo (tudo ou nada)");
		CHECK(refused2["banco_tudo_ou_nada"] == 1);
	}
}
