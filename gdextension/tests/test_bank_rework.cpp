// R2a (rework.banks) - testes do capital pago e dos depositos de funding.
// So C++ puro: nenhuma API do Godot, nenhum numero de jogo inventado (os
// valores aqui sao do fixture de bolso e existem para provar as identidades).
//
// Gates cobertos (Â§3.6 e Â§2.7 do docs/economy/rework/R2_plano.md):
//   * conservacao do ciclo (sweep/seed nao criam nem destroem dinheiro);
//   * claim de funding no ledger (Î£ claims == Î£ D_f, ao centavo);
//   * seed sem emissao (privado realocado das familias; publico = 0 no dia 0);
//   * colchao protegido (cesta + orcamento) preservado no sweep;
//   * papel `none`/`no_data` nunca capitalizado;
//   * dividendo: caixa debitado, Î”depositos = 0, `money_total` constante.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/balance.h"
#include "sim/bank.h"
#include "sim/bank_crisis.h"
#include "sim/central_bank.h"
#include "sim/crisis.h"
#include "sim/deposit.h"
#include "sim/save/save_internal.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/treasury.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void enable_banks(ogs::test::PocketWorld& world, bool capital, bool deposits) {
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = capital;
	cfg.deposits = deposits;
	world.core.set_banks_rework(cfg);
}

void enable_treasury(ogs::test::PocketWorld& world) {
	world.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
}

ogs::Bank& present(ogs::test::PocketWorld& world, int role) {
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA", role);
	bank.name = "AAA bank";
	bank.name_status = "present";
	return bank;
}

double stratum_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		total += std::max(ogs::Money{},
			pop.stratum_savings[s]).to_units_double();
	}
	return total;
}

// Soma dos claims de depositante (cidade + grupo) apontando para um banco.
double claims_to(const ogs::WorldState& ws, const std::string& bank_id) {
	double total = 0.0;
	for (const ogs::City& city : ws.cities) {
		for (const ogs::City::BankAccount& account : city.bank_accounts) {
			if (account.bank_id == bank_id) {
				total += std::max(0.0, ogs::port_to_double(account.firm))
					+ std::max(0.0, ogs::port_to_double(account.service));
			}
		}
	}
	for (const ogs::Group& group : ws.groups) {
		if (group.deposit_bank_id == bank_id) {
			total += std::max(0.0, ogs::port_to_double(group.bank_deposit));
		}
	}
	return total;
}

// R2b1: claim de divida por credor (o vetor e' ordenado por `bank_id`).
ogs::BankLoan claim_to(const std::string& bank_id, double principal,
		double arrears = 0.0) {
	ogs::BankLoan claim;
	claim.bank_id = bank_id;
	claim.principal = ogs::port_to_money(principal);
	claim.arrears = arrears;
	return claim;
}

void sort_claims(std::vector<ogs::BankLoan>& claims) {
	std::sort(claims.begin(), claims.end(),
		[](const ogs::BankLoan& a, const ogs::BankLoan& b) {
			return a.bank_id < b.bank_id;
		});
}

} // namespace

TEST_CASE("R2a: sweep conserva o dinheiro e cria claim igual ao funding") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	// Sem piso de comida neste teste: todo o caixa privado e' excesso.
	world.ws.banks_rework.protected_food_months = 0.0;
	present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);

	const double money_before = world.core.money_total();
	const double m0_before = world.core.m0_total();
	ogs::bank::sweep_deposits(world.ws);

	CHECK(world.core.money_total() == Approx(money_before));
	// O funding e' claim lastreado por caixa: nao entra no M0.
	CHECK(world.core.m0_total() == Approx(m0_before));
	CHECK(ogs::bank::deposit_claims_total(world.ws) == Approx(500.0));
	const ogs::bank::Totals totals = ogs::bank::totals(world.ws);
	CHECK(totals.deposits_funding == Approx(500.0));
	CHECK(totals.deposits == Approx(0.0));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(0.0));
	CHECK(ogs::port_to_double(city.firm_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(city.service_sub) == Approx(0.0));
	CHECK(city.claim_total() == Approx(500.0));

	// Ledger: o claim do depositante aparece e fecha com Î£ D_f.
	const ogs::balance::Ledger book = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.deposit_claims == Approx(book.bank_deposits_funding));
	CHECK(book.bank_deposits_funding == Approx(500.0));
	CHECK(book.bank_deposits_loan == Approx(0.0));
}

TEST_CASE("R2a: colchao protegido (cesta + orcamento) nunca e' sweepado") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	// 6 meses de cesta: 6 * (365/12) * 1,0 = 182,5 por dia de comida.
	world.ws.banks_rework.protected_food_months = 6.0;

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(1.0);
	const double floor = 6.0 * 365.0 / 12.0;
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);

	ogs::bank::sweep_deposits(world.ws);

	CHECK(city.protected_cash == Approx(floor));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(floor));
	CHECK(ogs::port_to_double(city.firm_sub) + ogs::port_to_double(city.service_sub) == Approx(floor));
	// O sub que ficou abaixo da fatia protegida nao e' tocado a mais: o
	// excesso sai proporcional ao sub-saldo e o colchao fica inteiro.
	CHECK(ogs::port_to_double(city.firm_sub) == Approx(floor * 0.6));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== Approx(500.0 - floor));

	// Cidade abaixo do piso: nada sai.
	ogs::City& second = world.ws.cities.back();
	second.unified_cash = true;
	second.pop.food_spend = ogs::port_to_money(10.0);
	second.firm_sub = ogs::port_to_money(1.0);
	second.service_sub = ogs::port_to_money(1.0);
	second.firm_cash = ogs::port_to_money(1.0);
	second.service_cash = ogs::port_to_money(1.0);
	second.private_cash = ogs::port_to_money(2.0);
	ogs::bank::sweep_deposits(world.ws);
	CHECK(ogs::port_to_double(second.private_cash) == Approx(2.0));
	CHECK(second.claim_total() == Approx(0.0));
}

TEST_CASE("R2a: seed capitaliza o privado das familias e o publico fica 0") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, false);
	present(world, ogs::bank::kRolePrivate);

	// Alvo do modelo = 10% de 1000 de carteira steady = 100; so dois papeis
	// presentes (publico 0,55 / privado 0,45 renormalizados).
	world.ws.bank_seed.loaded = true;
	world.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	row.confidence = "estimated";
	row.roles_present = {"public", "private"};
	world.ws.bank_seed.nations["AAA"] = row;

	// Familias com 1000 na camada mais alta (as duas camadas andam juntas).
	ogs::City& city = world.ws.cities.front();
	city.pop.stratum_savings[ogs::kIncomeStrata - 1] = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(stratum_total(city.pop));

	const double money_before = world.core.money_total();
	ogs::bank::seed_capital(world.ws);

	CHECK(world.ws.banks_rework.seed_source == "world_new");
	CHECK(world.core.money_total() == Approx(money_before));
	const ogs::Bank* public_bank = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	const ogs::Bank* private_bank = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	REQUIRE(public_bank != nullptr);
	REQUIRE(private_bank != nullptr);
	CHECK(ogs::port_to_double(public_bank->capital) == Approx(0.0));
	CHECK(public_bank->seed_scale == Approx(0.0));
	CHECK(public_bank->charter == "declared");
	CHECK(ogs::port_to_double(private_bank->capital) > 0.0);
	// Shares C4 renormalizadas entre os papeis PRESENTES (0,55 publico e
	// 0,45 privado quando nao ha estrangeiro); aqui o peso declarado e
	// 0,45/0,40 -> privado = 0,40/0,85.
	CHECK(private_bank->capital_target
		== Approx(100.0 * 0.40 / (0.45 + 0.40)));
	CHECK(private_bank->seed_scale == Approx(1.0));
	CHECK(ogs::port_to_double(private_bank->capital) == Approx(ogs::port_to_double(private_bank->cash)));
	// Î£ seed = Î£ capital pago (so o privado).
	CHECK(ogs::bank::totals(world.ws).capital == Approx(ogs::port_to_double(private_bank->capital)));
	// O seed sai das familias (realocacao), nunca de emissao.
	CHECK(ogs::port_to_double(city.pop.savings) == Approx(1000.0
		- ogs::port_to_double(private_bank->capital)));

	// Idempotente: chamar de novo nao semeia outra vez.
	const double capital_once = ogs::port_to_double(private_bank->capital);
	ogs::bank::seed_capital(world.ws);
	CHECK(ogs::port_to_double(ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePrivate)->capital) == Approx(capital_once));
}

TEST_CASE("R2a: papel none/no_data nunca e' capitalizado") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, false);

	ogs::Bank& private_bank = present(world, ogs::bank::kRolePrivate);
	private_bank.name_status = "none";
	private_bank.name.clear();
	world.ws.bank_seed.loaded = true;
	world.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	row.roles_present = {"public", "private"};
	world.ws.bank_seed.nations["AAA"] = row;
	ogs::City& city = world.ws.cities.front();
	city.pop.stratum_savings[ogs::kIncomeStrata - 1] = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(stratum_total(city.pop));

	const double money_before = world.core.money_total();
	ogs::bank::seed_capital(world.ws);

	CHECK(world.core.money_total() == Approx(money_before));
	const ogs::Bank* none_bank = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	REQUIRE(none_bank != nullptr);
	CHECK(ogs::port_to_double(none_bank->capital) == Approx(0.0));
	CHECK(none_bank->capital_target == Approx(0.0));
	CHECK(none_bank->seed_scale == Approx(0.0));
	CHECK(none_bank->charter == "none");
	// A share da C5 nao e' tocada pelo seed: a soma sobre as LINHAS de banco
	// existentes continua 1 (inclusive um papel `no_data`).
	const ogs::Bank* public_bank = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	REQUIRE(public_bank != nullptr);
	CHECK(public_bank->share + none_bank->share == Approx(1.0));
}

TEST_CASE("R2a: dividendo debita caixa, nao cria deposito e conserva T") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, false);
	world.ws.day = 30;  // fecho mensal
	world.ws.national_treasury = false;

	ogs::Bank& bank = present(world, ogs::bank::kRolePublic);
	bank.cash = ogs::port_to_money(500.0);
	bank.capital = ogs::port_to_money(100.0);
	bank.loans = ogs::port_to_money(0.0);
	bank.arrears = 0.0;
	bank.deposits = ogs::port_to_money(0.0);
	bank.deposits_funding = ogs::port_to_money(0.0);
	bank.bc_borrowing = 0.0;

	const double money_before = world.core.money_total();
	ogs::bank::pay_dividends(world.ws);

	CHECK(bank.dividends == Approx(400.0));  // retained 400, sem piso
	CHECK(ogs::port_to_double(bank.cash) == Approx(100.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.deposits_funding) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.capital) == Approx(100.0));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("R2a: seed.enabled=0 nao capitaliza nada") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, false);
	world.ws.banks_rework.seed_enabled = false;
	present(world, ogs::bank::kRolePrivate);
	world.ws.bank_seed.loaded = true;
	world.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	world.ws.bank_seed.nations["AAA"] = row;
	ogs::City& city = world.ws.cities.front();
	city.pop.stratum_savings[ogs::kIncomeStrata - 1] = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(stratum_total(city.pop));

	const double money_before = world.core.money_total();
	ogs::bank::seed_capital(world.ws);
	CHECK(ogs::bank::totals(world.ws).capital == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::port_to_double(city.pop.savings) == Approx(1000.0));
}

TEST_CASE("R2a: save v44 carrega sem capitalizar de novo") {
	ogs::test::PocketWorld source;
	enable_banks(source, true, false);
	present(source, ogs::bank::kRolePrivate);
	source.ws.bank_seed.loaded = true;
	source.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	row.roles_present = {"public", "private"};
	source.ws.bank_seed.nations["AAA"] = row;
	ogs::City& city = source.ws.cities.front();
	city.pop.stratum_savings[ogs::kIncomeStrata - 1] = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(stratum_total(city.pop));
	ogs::bank::seed_capital(source.ws);
	const double capital_before = ogs::port_to_double(
		ogs::bank::find(source.ws, "AAA",
			ogs::bank::kRolePrivate)->capital);
	REQUIRE(capital_before > 0.0);

	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);
	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);

	CHECK(target.ws.banks_rework.enabled);
	CHECK(target.ws.banks_rework.capital);
	CHECK(target.ws.banks_rework.seed_source == "loaded_save");
	const ogs::Bank* loaded = ogs::bank::find(target.ws, "AAA",
		ogs::bank::kRolePrivate);
	REQUIRE(loaded != nullptr);
	CHECK(ogs::port_to_double(loaded->capital) == Approx(capital_before));
	CHECK(loaded->capital_target == Approx(source.ws.banks.find("AAA/private")
		->second.capital_target));
	// O load nao capitaliza retroativamente: chamar o gancho do dia 0 nao move
	// dinheiro nem capital de um mundo carregado.
	const double money_before = target.core.money_total();
	ogs::bank::seed_capital(target.ws);
	CHECK(ogs::port_to_double(ogs::bank::find(target.ws, "AAA",
		ogs::bank::kRolePrivate)->capital) == Approx(capital_before));
	CHECK(target.core.money_total() == Approx(money_before));
}

TEST_CASE("R2a: funding do grupo entra no claim e o sweep e' conservativo") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	present(world, ogs::bank::kRolePublic);

	// Grupo com caixa acima de 5 dias de custo. O `Sheet` vem do balance, que
	// le os predios do fixture; sem custo diario o sweep nao age â€” o teste
	// usa o proprio `daily_cost` medido para nao inventar numero.
	const std::vector<ogs::balance::GroupSheet> sheets =
		ogs::balance::group_sheets(world.ws);
	REQUIRE(!world.ws.groups.empty());
	REQUIRE(sheets.size() == world.ws.groups.size());
	ogs::Group& group = world.ws.groups.front();
	const double cost = std::max(0.0, sheets.front().daily_cost);
	group.cash = ogs::port_to_money(5.0 * cost + 250.0);

	const double money_before = world.core.money_total();
	ogs::bank::sweep_deposits(world.ws);
	CHECK(world.core.money_total() == Approx(money_before));

	if (cost > 1e-9) {
		CHECK(ogs::port_to_double(group.bank_deposit) == Approx(250.0));
		CHECK(ogs::port_to_double(group.cash) == Approx(5.0 * cost));
		CHECK(!group.deposit_bank_id.empty());
		const ogs::balance::Ledger book = ogs::balance::ledger(world.ws,
			world.core.money_total(), world.core.money_total_ticks());
		CHECK(book.deposit_claims == Approx(book.bank_deposits_funding));
	}
}

TEST_CASE("B4: sweep do grupo com caixa fracionario nunca deixa o caixa negativo") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	present(world, ogs::bank::kRolePublic);

	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();
	// O Sheet le `paid_wages + paid_opex` dos predios do grupo: fixa o custo
	// diario medido para o float de 5 dias ser deterministico.
	bool measured = false;
	for (ogs::Building& building : world.ws.buildings) {
		if (building.owner == "national:" + group.id && !measured) {
			building.paid_wages = ogs::port_to_money(1.0);
			measured = true;
		}
	}
	REQUIRE(measured);
	const std::vector<ogs::balance::GroupSheet> sheets =
		ogs::balance::group_sheets(world.ws);
	REQUIRE(sheets.size() == world.ws.groups.size());
	const double cost = std::max(0.0, sheets.front().daily_cost);
	REQUIRE(cost > 1e-9);
	// Sonda b5_branch10 (dia 0): o grupo fica com 5 dias de float + 4,612
	// ticks de excesso. O portao antigo arredondava o excesso PARA CIMA (5
	// ticks) e o caixa terminava em -0,38 tick.
	group.cash = ogs::port_to_money(5.0 * cost + 0.0004612);
	const double before = ogs::port_to_double(group.cash);
	const ogs::Money deposit_before = group.bank_deposit;
	const double money_before = world.core.money_total();

	ogs::bank::sweep_deposits(world.ws);

	const ogs::Money spent_money = group.bank_deposit - deposit_before;
	const double spent = ogs::port_to_double(spent_money);
	CHECK(ogs::port_to_double(group.cash) >= 0.0);
	// O teto e' floor(caixa) em ticks: o debito nunca passa do saldo e o
	// caixa final e' EXATAMENTE o saldo menos o Money creditado no banco.
	CHECK(spent <= before);
	CHECK(ogs::port_to_double(group.cash) == Approx(before - spent));
	CHECK(spent_money.ticks == 5);
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("R2a: capitalizacao publica mensal (piso, ticket e deferral)") {
	SUBCASE("publico = 0 no dia 0 e alvo vem do seed") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		enable_treasury(world);
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		world.ws.bank_seed.loaded = true;
		world.ws.bank_seed.capital_to_loans_target = 0.10;
		ogs::BankSeedRow row;
		row.steady_loans = 1000.0;
		row.roles_present = {"public"};
		world.ws.bank_seed.nations["AAA"] = row;

		const double money_before = world.core.money_total();
		ogs::bank::seed_capital(world.ws);
		CHECK(pub.capital_target == Approx(100.0));
		CHECK(ogs::port_to_double(pub.capital) == Approx(0.0));
		CHECK(ogs::port_to_double(pub.cash) == Approx(0.0));
		CHECK(world.core.money_total() == Approx(money_before));
		// O gancho e' mensal: no dia 0 nao paga nada.
		world.ws.day = 0;
		ogs::bank::capitalize_public_monthly(world.ws);
		CHECK(ogs::port_to_double(pub.capital) == Approx(0.0));
	}

	SUBCASE("ticket = X * (saldo - piso 3 d), conservando T") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		enable_treasury(world);
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		world.ws.bank_seed.loaded = true;
		world.ws.bank_seed.capital_to_loans_target = 0.10;
		ogs::BankSeedRow row;
		row.steady_loans = 1000.0;
		row.roles_present = {"public"};
		world.ws.bank_seed.nations["AAA"] = row;
		ogs::bank::seed_capital(world.ws);

		world.ws.day = 30;
		ogs::treasury::collect(world.ws, "AAA", 1000.0);
		// Gasto/dia = 300/30 = 10 -> piso de 3 d = 30; disponivel 970.
		world.ws.treasury_spent_total = 300.0;
		const double money_before = world.core.money_total();
		ogs::bank::capitalize_public_monthly(world.ws);
		CHECK(ogs::port_to_double(pub.capital) == Approx(97.0));
		CHECK(ogs::port_to_double(pub.cash) == Approx(97.0));
		CHECK(pub.public_cap_deferred.empty());
		CHECK(pub.seed_scale == Approx(0.97));
		CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(903.0));
		CHECK(world.core.money_total() == Approx(money_before));

		// O restante (3) cabe no ticket do mesmo fecho: completa o alvo.
		ogs::bank::capitalize_public_monthly(world.ws);
		CHECK(ogs::port_to_double(pub.capital) == Approx(100.0));
		CHECK(pub.seed_scale == Approx(1.0));
	}

	SUBCASE("ticket abaixo do minimo posterga e declara") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		enable_treasury(world);
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		world.ws.bank_seed.loaded = true;
		world.ws.bank_seed.capital_to_loans_target = 0.10;
		ogs::BankSeedRow row;
		row.steady_loans = 1000.0;
		row.roles_present = {"public"};
		world.ws.bank_seed.nations["AAA"] = row;
		ogs::bank::seed_capital(world.ws);

		world.ws.day = 30;
		ogs::treasury::collect(world.ws, "AAA", 100.0);
		world.ws.treasury_spent_total = 300.0;
		const double money_before = world.core.money_total();
		ogs::bank::capitalize_public_monthly(world.ws);
		// disponivel 70; ticket 7 < 25% de 100 -> posterga.
		CHECK(ogs::port_to_double(pub.capital) == Approx(0.0));
		CHECK(pub.public_cap_deferred == "ticket_below_min");
		CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(100.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}

	SUBCASE("Tesouro desligado e papel sem alvo declarados") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		world.ws.bank_seed.loaded = true;
		world.ws.bank_seed.capital_to_loans_target = 0.10;
		ogs::BankSeedRow row;
		row.steady_loans = 1000.0;
		row.roles_present = {"public"};
		world.ws.bank_seed.nations["AAA"] = row;
		ogs::bank::seed_capital(world.ws);

		world.ws.day = 30;
		ogs::bank::capitalize_public_monthly(world.ws);
		CHECK(ogs::port_to_double(pub.capital) == Approx(0.0));
		CHECK(pub.public_cap_deferred == "treasury_disabled");

		ogs::test::PocketWorld empty;
		enable_banks(empty, true, false);
		ogs::Bank& no_target = present(empty, ogs::bank::kRolePublic);
		empty.ws.day = 30;
		ogs::bank::capitalize_public_monthly(empty.ws);
		CHECK(ogs::port_to_double(no_target.capital) == Approx(0.0));
		CHECK(no_target.public_cap_deferred == "no_model_target");
	}
}

TEST_CASE("R2a: bail-in pro rata entre D_f e D_l e reassign conserva claims") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	// O sorteio de tomador tem de cair no banco que quebra.
	pub.share = 0.0;
	failing.share = 1.0;

	failing.capital = ogs::port_to_money(0.0);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);          // D_l
	failing.deposits_funding = ogs::port_to_money(1000.0);  // D_f
	// Claim do depositante do funding, igual ao passivo.
	ogs::City& city = world.ws.cities.front();
	city.bank_accounts.clear();
	ogs::City::BankAccount account;
	account.bank_id = failing.id;
	account.firm = ogs::port_to_money(1000.0);
	city.bank_accounts.push_back(account);
	// Tomador do banco com caixa para o corte de D_l.
	ogs::Group& group = world.ws.groups.front();
	group.state_owned = false;
	group.debt = ogs::port_to_money(1000.0);
	group.credit_arrears = 0.0;
	group.cash = ogs::port_to_money(400.0);
	// Sem fundo/Tesouro: o residual chega a incorporacao pelo publico.
	world.ws.bank_crisis.treasury_debt_rescue = false;
	world.ws.bank_crisis.takeover_public = true;
	world.ws.national_treasury = false;

	const double money_before = world.core.money_total();
	const double gap = ogs::bank_crisis::resolve(world.ws, failing.id);
	// 0,4 * 2000 de passivo nao segurado = 800, metade em cada tipo.
	CHECK(gap == Approx(2000.0));
	CHECK(failing.bailin_cut == Approx(800.0));
	CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	// O corte de D_l destroi caixa do tomador (a variacao fica registrada).
	CHECK(world.core.money_total() == Approx(money_before - 400.0));

	// Incorporacao pelo publico: passivo e claim andam juntos (o banco quebrado
	// fica como casca zerada, com a ancora da resolucao).
	REQUIRE(failing.absorbed_into == pub.id);
	CHECK(ogs::port_to_double(failing.deposits) == Approx(0.0));
	CHECK(ogs::port_to_double(pub.deposits) == Approx(600.0));
	CHECK(ogs::port_to_double(pub.deposits_funding) == Approx(600.0));
	CHECK(claims_to(world.ws, pub.id) == Approx(ogs::port_to_double(pub.deposits_funding)));
	CHECK(claims_to(world.ws, failing.id) == Approx(0.0));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== Approx(ogs::bank::totals(world.ws).deposits_funding));
}

TEST_CASE("R2a: sweep OFF (deposits=false) e' no-op") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, false);
	present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);

	const double money_before = world.core.money_total();
	const double m0_before = world.core.m0_total();
	const double broad_before = world.core.broad_money();
	ogs::bank::sweep_deposits(world.ws);

	CHECK(ogs::port_to_double(city.private_cash) == Approx(500.0));
	CHECK(ogs::port_to_double(city.firm_sub) == Approx(300.0));
	CHECK(ogs::port_to_double(city.service_sub) == Approx(200.0));
	CHECK(city.claim_total() == Approx(0.0));
	CHECK(city.protected_cash == Approx(0.0));
	CHECK(ogs::bank::totals(world.ws).deposits_funding == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.core.m0_total() == Approx(m0_before));
	CHECK(world.core.broad_money() == Approx(broad_before));
}

TEST_CASE("R2a: load de v43 (sem bloco de politica) com flag ON nao capitaliza") {
	ogs::test::PocketWorld source;
	source.ws.regional_cash = true;
	ogs::Bank& saved_bank = present(source, ogs::bank::kRolePrivate);
	saved_bank.capital = ogs::port_to_money(0.0);
	saved_bank.cash = ogs::Money{};
	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);
	const ogs::save::Value& banks = saved.get("banks", ogs::save::Value());
	REQUIRE(banks.get_type() == ogs::save::Value::DICTIONARY);
	REQUIRE_FALSE(banks.has("rework"));

	ogs::test::PocketWorld target;
	target.core.set_regional_cash(true);
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	target.core.set_banks_rework(cfg);
	ogs::save::from_value(target.ws, target.core, saved);

	CHECK(target.ws.banks_rework.enabled);
	CHECK(target.ws.banks_rework.capital);
	CHECK(target.ws.banks_rework.seed_source == "loaded_save");
	// O estado salvo (capital 0 do v43) nao e' re-semeado.
	target.ws.bank_seed.loaded = true;
	target.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	row.roles_present = {"private"};
	target.ws.bank_seed.nations["AAA"] = row;
	ogs::City& city = target.ws.cities.front();
	city.pop.stratum_savings[ogs::kIncomeStrata - 1] = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(stratum_total(city.pop));
	const double money_before = target.core.money_total();
	ogs::bank::seed_capital(target.ws);
	const ogs::Bank* loaded = ogs::bank::find(target.ws, "AAA",
		ogs::bank::kRolePrivate);
	REQUIRE(loaded != nullptr);
	CHECK(ogs::port_to_double(loaded->capital) == Approx(0.0));
	CHECK(target.core.money_total() == Approx(money_before));
}

TEST_CASE("R2a: reconfigurar depois do load nao reabilita a capitalizacao (M1)") {
	ogs::test::PocketWorld source;
	enable_banks(source, true, false);
	present(source, ogs::bank::kRolePublic);
	source.ws.bank_seed.loaded = true;
	source.ws.bank_seed.capital_to_loans_target = 0.10;
	ogs::BankSeedRow row;
	row.steady_loans = 1000.0;
	row.roles_present = {"public"};
	source.ws.bank_seed.nations["AAA"] = row;
	ogs::bank::seed_capital(source.ws);
	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);

	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.banks_rework.seed_source == "loaded_save");
	const ogs::Bank* pub = ogs::bank::find(target.ws, "AAA",
		ogs::bank::kRolePublic);
	REQUIRE(pub != nullptr);
	const double capital_before = ogs::port_to_double(pub->capital);

	// O que o economy.gd faz ao reaplicar o rework.json: um cfg NOVO (sem
	// seed_source). O estado do mundo carregado nao pode ser apagado.
	ogs::BanksRework again;
	again.enabled = true;
	again.capital = true;
	again.dividend_target_ratio = 0.2;
	target.core.set_banks_rework(again);
	CHECK(target.ws.banks_rework.enabled);
	CHECK(target.ws.banks_rework.dividend_target_ratio == Approx(0.2));
	CHECK(target.ws.banks_rework.seed_source == "loaded_save");

	// Nem o gancho publico mensal nem o seed privado rodam no mundo carregado.
	enable_treasury(target);
	ogs::treasury::collect(target.ws, "AAA", 1000.0);
	target.ws.day = 30;
	target.ws.treasury_spent_total = 300.0;
	const double money_before = target.core.money_total();
	ogs::bank::capitalize_public_monthly(target.ws);
	ogs::bank::seed_capital(target.ws);
	CHECK(ogs::port_to_double(pub->capital) == Approx(capital_before));
	CHECK(target.core.money_total() == Approx(money_before));
	CHECK(ogs::treasury::balance(target.ws, "AAA") == Approx(1000.0));
}

TEST_CASE("R2a: dividendo de familias/exterior e retencao pela rampa") {
	SUBCASE("familia: caixa debitado e savings creditadas, T constante") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		world.ws.day = 0;
		ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
		bank.owner_kind = "national";
		bank.cash = ogs::port_to_money(50.0);
		bank.loans = ogs::port_to_money(1000.0);
		bank.deposits = ogs::port_to_money(1000.0);
		bank.deposits_funding = ogs::port_to_money(0.0);
		bank.capital = ogs::port_to_money(0.0);
		world.ws.banks_rework.dividend_cash_floor_ratio = 0.0;
		ogs::City& city = world.ws.cities.front();
		const double savings_before = ogs::port_to_double(city.pop.savings);
		const double money_before = world.core.money_total();
		ogs::bank::pay_dividends(world.ws);
		// No dia 0 a rampa usa a razao atual (5%) -> nada a reter.
		CHECK(bank.dividends == Approx(50.0));
		CHECK(ogs::port_to_double(bank.cash) == Approx(0.0));
		CHECK(ogs::port_to_double(city.pop.savings) == Approx(savings_before + 50.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}

	SUBCASE("exterior: credita a posicao externa, T constante") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		world.ws.day = 0;
		ogs::Bank& bank = present(world, ogs::bank::kRoleForeign);
		bank.owner_kind = "foreign";
		bank.cash = ogs::port_to_money(50.0);
		bank.loans = ogs::port_to_money(1000.0);
		bank.deposits = ogs::port_to_money(1000.0);
		bank.deposits_funding = ogs::port_to_money(0.0);
		bank.capital = ogs::port_to_money(0.0);
		world.ws.banks_rework.dividend_cash_floor_ratio = 0.0;
		const double foreign_before = ogs::port_to_double(world.ws.foreign_cash);
		const double money_before = world.core.money_total();
		ogs::bank::pay_dividends(world.ws);
		CHECK(bank.dividends == Approx(50.0));
		CHECK(ogs::port_to_double(world.ws.foreign_cash) == Approx(foreign_before + 50.0));
		CHECK(bank.remittance == Approx(50.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}

	SUBCASE("rampa de 24 meses: no dia 730 a meta retem o lucro") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, false);
		world.ws.day = 730;
		ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
		bank.owner_kind = "national";
		bank.cash = ogs::port_to_money(50.0);
		bank.loans = ogs::port_to_money(1000.0);
		bank.deposits = ogs::port_to_money(1000.0);
		bank.deposits_funding = ogs::port_to_money(0.0);
		bank.capital = ogs::port_to_money(0.0);
		world.ws.banks_rework.dividend_cash_floor_ratio = 0.0;
		const double money_before = world.core.money_total();
		ogs::bank::pay_dividends(world.ws);
		// equity = 50, carteira = 1000: 10% exige 100 de patrimonio > lucro 50.
		CHECK(bank.dividends == Approx(0.0));
		CHECK(ogs::port_to_double(bank.cash) == Approx(50.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}
}

TEST_CASE("R2a: broad constante e M1 caindo no sweep") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.banks_rework.protected_food_months = 0.0;
	present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);

	const double money_before = world.core.money_total();
	const double m0_before = world.core.m0_gross();
	const double broad_before = world.core.broad_money();
	const double banks_cash_before = ogs::bank::totals(world.ws).cash;
	ogs::bank::sweep_deposits(world.ws);

	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.core.m0_gross() == Approx(m0_before));
	CHECK(world.core.broad_money() == Approx(broad_before));
	// M1_legacy = T - S bank.cash: o sweep tira 500 do dinheiro fora dos bancos.
	const double m1_before = money_before - banks_cash_before;
	const double m1_after = world.core.money_total()
		- ogs::bank::totals(world.ws).cash;
	CHECK(m1_after == Approx(m1_before - 500.0));
	CHECK(ogs::bank::totals(world.ws).deposits_funding == Approx(500.0));
	CHECK(ogs::bank::deposit_claims_total(world.ws) == Approx(500.0));
}

TEST_CASE("R2a: colchao usa a media de 30 d do food_spend") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.banks_rework.protected_food_months = 6.0;

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.private_cash = ogs::port_to_money(0.0);
	city.food_spend_hist_n = 0;
	city.food_spend_hist_pos = 0;
	city.food_spend_hist_day = -1;
	for (int day = 1; day <= 30; ++day) {
		world.ws.day = day;
		city.pop.food_spend = ogs::port_to_money(1.0);
		ogs::bank::sweep_deposits(world.ws);
	}
	const double full_month = 6.0 * 365.0 / 12.0;
	CHECK(city.protected_cash == Approx(full_month));

	// Dia de escassez (gasto instantaneo 0,1): o colchao NAO encolhe junto.
	world.ws.day = 31;
	city.pop.food_spend = ogs::port_to_money(0.1);
	ogs::bank::sweep_deposits(world.ws);
	const double average = (29.0 * 1.0 + 0.1) / 30.0;
	CHECK(city.protected_cash == Approx(full_month * average));
	CHECK(city.protected_cash > 0.9 * full_month);
}

TEST_CASE("R2b1: saque atomico movo claim/D_f/caixa juntos e conserva") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.banks_rework.protected_food_months = 0.0;
	ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic).name_status = "no_data";
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);
	ogs::bank::sweep_deposits(world.ws);
	REQUIRE(city.claim_total() == Approx(500.0));
	REQUIRE(ogs::port_to_double(bank.cash) == Approx(500.0));

	const double money_before = world.core.money_total();
	const double m0_before = world.core.m0_total();
	const double broad_before = world.core.broad_money();
	const double x = ogs::deposit::withdraw_city(world.ws, city, true, 200.0);

	CHECK(x == Approx(200.0));
	CHECK(ogs::port_to_double(city.firm_sub) == Approx(200.0));
	CHECK(ogs::port_to_double(city.service_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(200.0));
	CHECK(city.claim_total() == Approx(300.0));
	CHECK(ogs::port_to_double(bank.cash) == Approx(300.0));
	CHECK(ogs::port_to_double(bank.deposits_funding) == Approx(300.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.core.m0_total() == Approx(m0_before));
	CHECK(world.core.broad_money() == Approx(broad_before));
	const ogs::balance::Ledger book = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.deposit_claims == Approx(book.bank_deposits_funding));
}

TEST_CASE("R2b1: pagamento usa caixa primeiro e deposito depois") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.banks_rework.protected_food_months = 0.0;
	ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic).name_status = "no_data";
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(300.0);
	city.service_sub = ogs::port_to_money(200.0);
	city.firm_cash = ogs::port_to_money(300.0);
	city.service_cash = ogs::port_to_money(200.0);
	city.private_cash = ogs::port_to_money(500.0);
	ogs::bank::sweep_deposits(world.ws);
	REQUIRE(ogs::port_to_double(city.private_cash) == Approx(0.0));
	REQUIRE(city.claim_total() == Approx(500.0));

	// Float de 100 na frente do deposito: 100 de caixa + 150 de claim.
	city.firm_receive(100.0);
	const double paid = city.firm_pay(250.0);
	CHECK(paid == Approx(250.0));
	CHECK(ogs::port_to_double(city.firm_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(0.0));
	CHECK(city.claim_total() == Approx(350.0));
	CHECK(ogs::port_to_double(bank.cash) == Approx(350.0));
	CHECK(ogs::port_to_double(bank.deposits_funding) == Approx(350.0));
}

TEST_CASE("R2b1: pagamento inteiro coberto pelo deposito") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.banks_rework.protected_food_months = 0.0;
	ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic).name_status = "no_data";
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);

	ogs::City& city = world.ws.cities.front();
	city.unified_cash = true;
	city.regional_budget_limit_month = 0.0;
	city.pop.food_spend = ogs::port_to_money(0.0);
	city.firm_sub = ogs::port_to_money(200.0);
	city.service_sub = ogs::port_to_money(0.0);
	city.firm_cash = ogs::port_to_money(200.0);
	city.service_cash = ogs::port_to_money(0.0);
	city.private_cash = ogs::port_to_money(200.0);
	ogs::bank::sweep_deposits(world.ws);
	REQUIRE(ogs::port_to_double(city.private_cash) == Approx(0.0));

	const double money_before = world.core.money_total();
	const double paid = city.firm_pay(150.0);
	CHECK(paid == Approx(150.0));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(0.0));
	CHECK(city.claim_total() == Approx(50.0));
	CHECK(ogs::port_to_double(bank.cash) == Approx(50.0));
	CHECK(ogs::port_to_double(bank.deposits_funding) == Approx(50.0));
}

TEST_CASE("R2b1: grupo paga juro com o deposito sacavel (pay_group_capped)") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	world.ws.bank_default_days = 30;
	world.ws.crisis.enabled = false;
	ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic).name_status = "no_data";
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();

	// O caminho REAL de producao e' `bank::phase` -> `pay_group_capped`
	// (deposit::pay_group foi removido: so' o teste o chamava).
	const double rate = ogs::bank::loan_rate(world.ws, "AAA");
	// B5b: juro quantizado em ticks (floor + carry do claim comecando em 0).
	const double interest = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(400.0), rate));
	REQUIRE(interest > 1e-9);
	group.cash = ogs::Money{};
	group.debt = ogs::port_to_money(400.0);
	group.credit_arrears = 0.0;
	group.credit_rate_add = 0.0;
	group.credit_default_days = 0;
	group.debt_claims = {claim_to(bank.id, 400.0)};
	group.bank_deposit = ogs::port_to_money(400.0);
	group.deposit_bank_id = bank.id;
	bank.cash = ogs::port_to_money(interest);
	bank.deposits_funding = ogs::port_to_money(400.0);
	bank.loans = ogs::port_to_money(400.0);
	bank.deposits = ogs::port_to_money(0.0);
	ogs::deposit::link(world.ws);

	const double money_before = world.core.money_total();
	double money_delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &money_delta);

	CHECK(defaults == 0);
	// Juro pago pelo claim: sai do funding e volta ao caixa do banco; o
	// principal e o agregado ficam (juro nao e' capitalizado). O grupo do
	// fixture ainda tem um excedente minimo ao capital de giro, entao a
	// amortizacao do dia (fase 2 do servicing) roda; o teste mede a
	// identidade exata em vez de fingir que ela nao existe.
	const double repaid = group.credit_repaid;
	CHECK(repaid >= 0.0);
	// B5b: juro quantizado em ticks (nao ha mais poeira sub-tick no atraso).
	CHECK(bank.interest_income == Approx(interest));
	CHECK(ogs::port_to_double(group.debt_claims[0].principal) == Approx(400.0 - repaid));
	CHECK(ogs::port_to_double(group.bank_deposit)
		== Approx(400.0 - interest - repaid));
	CHECK(ogs::port_to_double(bank.deposits_funding)
		== Approx(400.0 - interest - repaid));
	CHECK(ogs::port_to_double(bank.cash) == Approx(interest));
	CHECK(ogs::port_to_double(group.debt) == Approx(400.0 - repaid));
	CHECK(ogs::port_to_double(bank.loans) == Approx(400.0 - repaid));
	// A parcela paga pelo claim nao destroi M0 (so' troca D_f por caixa).
	CHECK(money_delta == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));
}

// ---------------------------------------------------------------------------
// R2b1: servicing por credor, bloqueio de execucao multi-credor, C6 por claim
// e competicao deterministica por taxa/capacidade.
// ---------------------------------------------------------------------------

TEST_CASE("R2b1: grupo com dois credores paga cada juro ao banco do claim") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();

	const double rate = ogs::bank::loan_rate(world.ws, "AAA");
	// B5b: juro quantizado em ticks (floor + carry de cada claim).
	const double interest_pub = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(600.0), rate));
	const double interest_pri = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(400.0), rate));
	group.cash = ogs::port_to_money(interest_pub + interest_pri);
	group.debt = ogs::port_to_money(1000.0);
	group.credit_arrears = 0.0;
	group.credit_rate_add = 0.0;
	group.bank_deposit = ogs::port_to_money(0.0);
	group.debt_claims = {claim_to(pub.id, 600.0),
		claim_to(pri.id, 400.0)};
	sort_claims(group.debt_claims);
	pub.loans = ogs::port_to_money(600.0);
	pub.deposits = ogs::port_to_money(interest_pub);
	pri.loans = ogs::port_to_money(400.0);
	pri.deposits = ogs::port_to_money(interest_pri);

	double money_delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &money_delta);

	CHECK(defaults == 0);
	// B5b: juro quantizado em ticks (floor + carry de cada claim).
	CHECK(pub.interest_income == Approx(interest_pub));
	CHECK(pri.interest_income == Approx(interest_pri));
	// Juro nao e' capitalizado: principal e agregado ficam iguais.
	CHECK(ogs::port_to_double(group.debt) == Approx(1000.0));
	CHECK(group.credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(group.debt_claims[0].principal) == Approx(400.0));
	CHECK(ogs::port_to_double(group.debt_claims[1].principal) == Approx(600.0));
	CHECK(money_delta == Approx(-(interest_pub + interest_pri)));
}

TEST_CASE("R2b1: execucao multi-credor e' bloqueada e o dia conta uma vez") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	world.ws.bank_default_days = 1;
	world.ws.crisis.enabled = false;
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();

	group.cash = ogs::Money{};
	group.debt = ogs::port_to_money(2.0e9);
	group.credit_arrears = 0.0;
	group.credit_rate_add = 0.0;
	group.credit_default_days = 0;
	group.debt_claims = {claim_to(pub.id, 1.0e9),
		claim_to(pri.id, 1.0e9)};
	sort_claims(group.debt_claims);
	pub.loans = ogs::port_to_money(1.0e9);
	pub.deposits = ogs::port_to_money(0.0);
	pri.loans = ogs::port_to_money(1.0e9);
	pri.deposits = ogs::port_to_money(0.0);

	const int defaults = ogs::bank::phase(world.ws);

	// Dois credores em aberto: nenhum executa (o caixa seria tomado 2x).
	CHECK(defaults == 0);
	CHECK(ogs::port_to_double(group.debt) == Approx(2.0e9));
	CHECK(ogs::port_to_double(group.debt_claims[0].principal) == Approx(1.0e9));
	CHECK(ogs::port_to_double(group.debt_claims[1].principal) == Approx(1.0e9));
	// O dia de atraso conta UMA vez, nao uma por credor.
	CHECK(group.credit_default_days == 1);
	REQUIRE(world.building("PORTUS_SAWMILL") != nullptr);
	CHECK(!world.building("PORTUS_SAWMILL")->bankrupt);
}

TEST_CASE("R2b1: cidade com dois credores paga cada juro ao banco do claim") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	ogs::City& city = world.ws.cities.front();

	const double rate = ogs::bank::loan_rate(world.ws, "AAA");
	// B5b: juro quantizado em ticks (floor + carry de cada claim).
	const double interest_pub = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(600.0), rate));
	const double interest_pri = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(400.0), rate));
	const double interest = interest_pub + interest_pri;
	city.unified_cash = true;
	city.firm_sub = ogs::port_to_money(interest);
	city.firm_cash = ogs::port_to_money(interest);
	city.service_sub = ogs::port_to_money(0.0);
	city.service_cash = ogs::port_to_money(0.0);
	city.private_cash = ogs::port_to_money(interest);
	city.firm_debt = ogs::port_to_money(1000.0);
	city.firm_credit_arrears = 0.0;
	city.firm_credit_rate_add = 0.0;
	city.firm_credit_default_days = 0;
	city.firm_debt_claims = {claim_to(pub.id, 600.0),
		claim_to(pri.id, 400.0)};
	sort_claims(city.firm_debt_claims);
	pub.loans = ogs::port_to_money(600.0);
	pub.deposits = ogs::port_to_money(interest_pub);
	pri.loans = ogs::port_to_money(400.0);
	pri.deposits = ogs::port_to_money(interest_pri);

	const int defaults = ogs::bank::phase(world.ws);

	CHECK(defaults == 0);
	// B5b: juro quantizado em ticks (floor + carry de cada claim).
	CHECK(pub.interest_income == Approx(interest_pub));
	CHECK(pri.interest_income == Approx(interest_pri));
	CHECK(city.firm_debt == ogs::port_to_money(1000.0));
	CHECK(city.firm_credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(city.firm_debt_claims[0].principal) == Approx(400.0));
	CHECK(ogs::port_to_double(city.firm_debt_claims[1].principal) == Approx(600.0));
}

TEST_CASE("R2b1: apply_loss baixa pro rata so o claim do credor") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();
	ogs::City& city = world.ws.cities.front();

	group.debt = ogs::port_to_money(1000.0);
	group.credit_arrears = 0.0;
	group.debt_claims = {claim_to(pub.id, 600.0),
		claim_to(pri.id, 400.0)};
	sort_claims(group.debt_claims);
	city.firm_debt = ogs::port_to_money(400.0);
	city.firm_credit_arrears = 0.0;
	city.firm_debt_claims = {claim_to(pub.id, 400.0)};
	pub.loans = ogs::port_to_money(1000.0);
	pub.arrears = 0.0;
	pri.loans = ogs::port_to_money(400.0);

	const double written = ogs::bank_crisis::apply_loss(world.ws, pub.id,
		300.0);

	// Book do credor = 600 (grupo) + 400 (cidade); 300 pro rata.
	CHECK(written == Approx(300.0));
	CHECK(ogs::port_to_double(group.debt_claims[0].principal) == Approx(400.0));
	CHECK(ogs::port_to_double(group.debt_claims[1].principal) == Approx(420.0));
	CHECK(ogs::port_to_double(city.firm_debt_claims[0].principal) == Approx(280.0));
	CHECK(ogs::port_to_double(group.debt) == Approx(820.0));
	CHECK(city.firm_debt == ogs::port_to_money(280.0));
	CHECK(ogs::port_to_double(pub.loans) == Approx(700.0));
	CHECK(pub.writeoffs == Approx(300.0));
	// O outro credor nao e' tocado.
	CHECK(ogs::port_to_double(pri.loans) == Approx(400.0));
}

namespace {

// Cria os dois papeis e tenta um emprestimo de `amount`; devolve o credor
// gravado no claim (vazio quando recusado). `private_first` varia a ordem de
// criacao para provar que a escolha nao depende dela.
std::string lend_choice(bool private_first, double pub_cash,
		double pri_cash, double pri_deposits, double amount,
		bool* ok_out = nullptr) {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	if (private_first) {
		present(world, ogs::bank::kRolePrivate);
		present(world, ogs::bank::kRolePublic);
	} else {
		present(world, ogs::bank::kRolePublic);
		present(world, ogs::bank::kRolePrivate);
	}
	ogs::Bank& pub = world.ws.banks[ogs::bank::bank_id("AAA",
		ogs::bank::kRolePublic)];
	ogs::Bank& pri = world.ws.banks[ogs::bank::bank_id("AAA",
		ogs::bank::kRolePrivate)];
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();
	group.cash = ogs::Money{};
	group.debt = ogs::port_to_money(0.0);
	group.credit_arrears = 0.0;
	group.debt_claims.clear();
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->capital_per_capacity = 1000.0;
	sawmill->profit = ogs::port_to_money(1000.0);
	// Capacidade = equity/0,10 - loans; liquidez = cash/0,10 - D_t.
	pub.loans = ogs::port_to_money(1000.0);
	pub.deposits = ogs::port_to_money(1000.0);
	pub.cash = ogs::port_to_money(pub_cash);
	pri.loans = ogs::port_to_money(1000.0);
	pri.deposits = ogs::port_to_money(pri_deposits);
	pri.cash = ogs::port_to_money(pri_cash);
	double out = 0.0;
	std::string error;
	const bool ok = ogs::bank::lend(world.ws, group.id, amount, &out,
		&error);
	if (ok_out != nullptr) {
		*ok_out = ok;
	}
	if (!ok || group.debt_claims.empty()) {
		return std::string();
	}
	return group.debt_claims.front().bank_id;
}

} // namespace

TEST_CASE("R2b1: credito escolhe a menor taxa com capacidade (deterministico)") {
	// Privado mais solido => taxa menor; ambos com capacidade positiva.
	const std::string private_choice = lend_choice(false, 250.0, 500.0,
		1000.0, 100.0);
	CHECK(private_choice == ogs::bank::bank_id("AAA",
		ogs::bank::kRolePrivate));
	// A ordem de criacao dos bancos nao muda a escolha.
	CHECK(lend_choice(true, 250.0, 500.0, 1000.0, 100.0)
		== private_choice);

	// Empate de taxa/capacidade: desempate deterministico por id
	// ("AAA/private" < "AAA/public").
	CHECK(lend_choice(false, 500.0, 500.0, 1000.0, 10.0)
		== ogs::bank::bank_id("AAA", ogs::bank::kRolePrivate));
}

TEST_CASE("R2b1: banco sem capacidade nao e' escolhido") {
	// Privado mais solido (taxa menor) mas sem caixa: liquidez 0; o publico
	// (capacidade 500) e' o unico elegivel.
	bool ok = false;
	const std::string choice = lend_choice(false, 250.0, 0.0, 500.0, 100.0,
		&ok);
	CHECK(ok);
	CHECK(choice == ogs::bank::bank_id("AAA", ogs::bank::kRolePublic));
}

TEST_CASE("R2b1: alocacao mensal move claim e lastro juntos") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& a = present(world, ogs::bank::kRolePublic);
	ogs::Bank& b = present(world, ogs::bank::kRolePrivate);
	// Score = solidez pura: sem relacionamento e sem pendulo.
	world.ws.banks_rework.alloc_w_rel = 0.0;
	world.ws.banks_rework.alloc_w_sol = 1.0;
	world.ws.banks_rework.alloc_w_pend = 0.0;
	world.ws.banks_rework.alloc_min_capital_ratio = 0.08;
	a.loans = ogs::port_to_money(1000.0);
	a.deposits = ogs::port_to_money(800.0);
	a.cash = ogs::port_to_money(100.0);      // equity 300 -> solidez 0,30
	b.loans = ogs::port_to_money(1000.0);
	b.deposits = ogs::port_to_money(500.0);
	b.cash = ogs::port_to_money(500.0);      // equity 1000 -> solidez 1,00

	ogs::City& city = world.ws.cities.front();
	city.bank_accounts.clear();
	ogs::City::BankAccount account;
	account.bank_id = a.id;
	account.firm = ogs::port_to_money(100.0);
	city.bank_accounts.push_back(account);
	a.deposits_funding = ogs::port_to_money(100.0);
	a.cash = ogs::port_to_money(200.0);
	const double claims_before = ogs::bank::deposit_claims_total(world.ws);
	const double money_before = world.core.money_total();

	// Fora do fecho mensal: no-op.
	world.ws.day = 29;
	ogs::bank::allocate_deposits_monthly(world.ws);
	CHECK(city.claim_total() == Approx(100.0));
	CHECK(ogs::bank::deposit_claims_total(world.ws) == Approx(claims_before));

	world.ws.day = 30;
	ogs::bank::allocate_deposits_monthly(world.ws);
	// R2b1 (fix B1): alocacao NORMALIZADA pelos scores (nao "tudo no
	// melhor"): 0,30/(0,30+1,00) fica em A e 1,00/(0,30+1,00) vai para B.
	const double total_score = 0.30 + 1.00;
	const double keep_a = 100.0 * 0.30 / total_score;
	const double move_b = 100.0 * 1.00 / total_score;
	CHECK(city.claim_total() == Approx(100.0));
	CHECK(city.bank_accounts.size() == 2);
	const ogs::City::BankAccount* at_a = nullptr;
	const ogs::City::BankAccount* at_b = nullptr;
	for (const ogs::City::BankAccount& row : city.bank_accounts) {
		if (row.bank_id == a.id) {
			at_a = &row;
		}
		if (row.bank_id == b.id) {
			at_b = &row;
		}
	}
	REQUIRE(at_a != nullptr);
	REQUIRE(at_b != nullptr);
	CHECK(ogs::port_to_double(at_a->firm) == Approx(keep_a));
	CHECK(ogs::port_to_double(at_b->firm) == Approx(move_b));
	CHECK(ogs::port_to_double(a.deposits_funding) == Approx(keep_a));
	CHECK(ogs::port_to_double(b.deposits_funding) == Approx(move_b));
	CHECK(ogs::port_to_double(a.cash) == Approx(200.0 - move_b));
	CHECK(ogs::port_to_double(b.cash) == Approx(500.0 + move_b));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== Approx(ogs::bank::totals(world.ws).deposits_funding));
}

// ---------------------------------------------------------------------------
// R2b1 (QA R2b1): A1 (claims no save + migracao por tomador), B4 (invariante
// por tomador/credor), B1 (alocacao pro rata e pendulo deterministico), A3
// (sinal de liquidez), A4 (renegociacao com claim zerado) e B2 (lend_city).
// ---------------------------------------------------------------------------

namespace {

ogs::Group* group_by_id(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

ogs::City* city_by_id(ogs::WorldState& ws, const std::string& id) {
	for (ogs::City& city : ws.cities) {
		if (city.id == id) {
			return &city;
		}
	}
	return nullptr;
}

const ogs::BankLoan* city_claim(const ogs::City& city,
		const std::string& bank_id) {
	for (const ogs::BankLoan& claim : city.firm_debt_claims) {
		if (claim.bank_id == bank_id) {
			return &claim;
		}
	}
	return nullptr;
}

// Soma principal/atraso dos claims de um tomador.
void claim_sums(const std::vector<ogs::BankLoan>& claims, double* principal,
		double* arrears) {
	*principal = 0.0;
	*arrears = 0.0;
	for (const ogs::BankLoan& claim : claims) {
		*principal += std::max(0.0, ogs::port_to_double(claim.principal));
		*arrears += std::max(0.0, claim.arrears);
	}
}

// B4: todo tomador com divida tem claims que somam o agregado, e todo banco
// tem `loans`/`arrears` iguais aos claims dos seus tomadores.
void check_claim_invariant(const ogs::WorldState& ws) {
	for (const ogs::Group& group : ws.groups) {
		if (ogs::port_to_double(group.debt) + group.credit_arrears <= 1e-9) {
			continue;
		}
		double principal = 0.0;
		double arrears = 0.0;
		claim_sums(group.debt_claims, &principal, &arrears);
		CHECK(principal == Approx(ogs::port_to_double(group.debt)));
		CHECK(arrears == Approx(group.credit_arrears));
	}
	for (const ogs::City& city : ws.cities) {
		if (city.firm_debt.ticks <= 0
				&& city.firm_credit_arrears <= 1e-9) {
			continue;
		}
		double principal = 0.0;
		double arrears = 0.0;
		claim_sums(city.firm_debt_claims, &principal, &arrears);
		CHECK(principal == Approx(ogs::port_to_double(city.firm_debt)));
		CHECK(arrears == Approx(city.firm_credit_arrears));
	}
	for (const auto& row : ws.banks) {
		const ogs::Bank& bank = row.second;
		double principal = 0.0;
		double arrears = 0.0;
		for (const ogs::Group& group : ws.groups) {
			for (const ogs::BankLoan& claim : group.debt_claims) {
				if (claim.bank_id == bank.id) {
					principal += std::max(0.0, ogs::port_to_double(claim.principal));
					arrears += std::max(0.0, claim.arrears);
				}
			}
		}
		for (const ogs::City& city : ws.cities) {
			for (const ogs::BankLoan& claim : city.firm_debt_claims) {
				if (claim.bank_id == bank.id) {
					principal += std::max(0.0, ogs::port_to_double(claim.principal));
					arrears += std::max(0.0, claim.arrears);
				}
			}
		}
		CHECK(principal == Approx(std::max(0.0, ogs::port_to_double(bank.loans))));
		CHECK(arrears == Approx(std::max(0.0, bank.arrears)));
	}
}

} // namespace

TEST_CASE("R2b1 (A1): claims de divida sobrevivem ao round-trip do save") {
	ogs::test::PocketWorld source;
	enable_banks(source, true, true);
	source.ws.day = 42;
	ogs::Bank& pub = present(source, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(source, ogs::bank::kRolePrivate);
	REQUIRE(!source.ws.groups.empty());
	ogs::Group& group = source.ws.groups.front();
	group.debt = ogs::port_to_money(1000.0);
	group.credit_arrears = 30.0;
	group.debt_claims = {claim_to(pub.id, 600.0, 20.0),
		claim_to(pri.id, 400.0, 10.0)};
	sort_claims(group.debt_claims);
	// "AAA/private" < "AAA/public": [0] = privado, [1] = publico.
	group.debt_claims[0].rate_add = 0.02;
	group.debt_claims[0].default_days = 5;
	group.debt_claims[1].rate_add = 0.01;
	group.debt_claims[1].default_days = 3;
	pub.loans = ogs::port_to_money(600.0);
	pub.arrears = 20.0;
	pri.loans = ogs::port_to_money(900.0);
	pri.arrears = 35.0;
	ogs::City& city = source.ws.cities.front();
	city.firm_debt = ogs::port_to_money(500.0);
	city.firm_credit_arrears = 25.0;
	city.firm_debt_claims = {claim_to(pri.id, 500.0, 25.0)};
	const std::string group_id = group.id;
	const std::string city_id = city.id;
	const std::string pub_id = pub.id;
	const std::string pri_id = pri.id;

	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);
	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);

	ogs::Group* loaded_group = group_by_id(target.ws, group_id);
	REQUIRE(loaded_group != nullptr);
	REQUIRE(loaded_group->debt_claims.size() == 2);
	CHECK(loaded_group->ws_link == &target.ws);
	CHECK(loaded_group->debt_claims[0].bank_id == pri_id);
	CHECK(ogs::port_to_double(loaded_group->debt_claims[0].principal) == Approx(400.0));
	CHECK(loaded_group->debt_claims[0].arrears == Approx(10.0));
	CHECK(loaded_group->debt_claims[0].rate_add == Approx(0.02));
	CHECK(loaded_group->debt_claims[0].default_days == 5);
	CHECK(loaded_group->debt_claims[1].bank_id == pub_id);
	CHECK(ogs::port_to_double(loaded_group->debt_claims[1].principal) == Approx(600.0));
	CHECK(loaded_group->debt_claims[1].arrears == Approx(20.0));
	CHECK(loaded_group->debt_claims[1].rate_add == Approx(0.01));
	CHECK(loaded_group->debt_claims[1].default_days == 3);
	CHECK(ogs::port_to_double(loaded_group->debt) == Approx(1000.0));
	CHECK(loaded_group->credit_arrears == Approx(30.0));

	ogs::City* loaded_city = city_by_id(target.ws, city_id);
	REQUIRE(loaded_city != nullptr);
	REQUIRE(loaded_city->firm_debt_claims.size() == 1);
	CHECK(loaded_city->firm_debt_claims[0].bank_id == pri_id);
	CHECK(ogs::port_to_double(loaded_city->firm_debt_claims[0].principal) == Approx(500.0));
	CHECK(loaded_city->firm_debt_claims[0].arrears == Approx(25.0));
	CHECK(loaded_city->firm_debt == ogs::port_to_money(500.0));
	check_claim_invariant(target.ws);

	// C6 usa os claims carregados: so' o credor baixado muda, pro rata no
	// book dele (grupo 400+10 + cidade 500+25 = 935; 93,5 = 10%).
	const double written = ogs::bank_crisis::apply_loss(target.ws, pri_id,
		93.5);
	CHECK(written == Approx(93.5));
	CHECK(ogs::port_to_double(loaded_group->debt_claims[0].principal) == Approx(360.0));
	CHECK(loaded_group->debt_claims[0].arrears == Approx(9.0));
	CHECK(ogs::port_to_double(loaded_group->debt_claims[1].principal) == Approx(600.0));
	CHECK(loaded_group->debt_claims[1].arrears == Approx(20.0));
	CHECK(ogs::port_to_double(loaded_city->firm_debt_claims[0].principal) == Approx(450.0));
	CHECK(loaded_city->firm_debt_claims[0].arrears == Approx(22.5));
	CHECK(ogs::port_to_double(loaded_group->debt) == Approx(960.0));
	CHECK(loaded_group->credit_arrears == Approx(29.0));
	check_claim_invariant(target.ws);
}

TEST_CASE("R2b1 (A1): load sem claims atribui a divida legada ao credor") {
	ogs::test::PocketWorld source;
	enable_banks(source, true, true);
	ogs::Bank& pub = present(source, ogs::bank::kRolePublic);
	present(source, ogs::bank::kRolePrivate);
	// Grupo legado: divida agregada sem nenhum claim (save v44 anterior ao
	// fix). `state_owned` fixa o credor em `lender()` = banco publico.
	ogs::Group legacy;
	legacy.id = "AAA_LEGACY";
	legacy.name = legacy.id;
	legacy.origin_nation = "AAA";
	legacy.state_owned = true;
	legacy.debt = ogs::port_to_money(1000.0);
	legacy.credit_arrears = 50.0;
	legacy.cash = ogs::Money{};
	source.ws.groups.push_back(legacy);
	source.core.rebuild_indexes();
	ogs::City& city = source.ws.cities.front();
	city.firm_debt = ogs::port_to_money(400.0);
	city.firm_credit_arrears = 20.0;
	city.firm_debt_claims.clear();
	pub.loans = ogs::port_to_money(1400.0);
	pub.arrears = 70.0;
	const std::string city_id = city.id;
	const std::string pub_id = pub.id;

	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);
	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);

	ogs::Group* loaded = group_by_id(target.ws, "AAA_LEGACY");
	REQUIRE(loaded != nullptr);
	REQUIRE(loaded->debt_claims.size() == 1);
	CHECK(loaded->debt_claims[0].bank_id == pub_id);
	CHECK(ogs::port_to_double(loaded->debt_claims[0].principal) == Approx(1000.0));
	CHECK(loaded->debt_claims[0].arrears == Approx(50.0));
	ogs::City* loaded_city = city_by_id(target.ws, city_id);
	REQUIRE(loaded_city != nullptr);
	REQUIRE(loaded_city->firm_debt_claims.size() == 1);
	CHECK(loaded_city->firm_debt_claims[0].bank_id == pub_id);
	CHECK(ogs::port_to_double(loaded_city->firm_debt_claims[0].principal) == Approx(400.0));
	CHECK(loaded_city->firm_debt_claims[0].arrears == Approx(20.0));
	check_claim_invariant(target.ws);

	// Idempotente: rodar a migracao de novo nao duplica claim nem dinheiro.
	const double money_before = target.core.money_total();
	ogs::bank::rebuild_claims_after_load(target.ws);
	CHECK(loaded->debt_claims.size() == 1);
	CHECK(ogs::port_to_double(loaded->debt_claims[0].principal) == Approx(1000.0));
	CHECK(loaded_city->firm_debt_claims.size() == 1);
	CHECK(target.core.money_total() == Approx(money_before));

	// Servicing roda no caminho por claim (sem divida zumbi).
	target.ws.crisis.enabled = false;
	ogs::Bank& target_pub = target.ws.banks[pub_id];
	target_pub.deposits = ogs::port_to_money(0.0);
	target_pub.cash = ogs::Money{};
	ogs::bank::phase(target.ws);
	CHECK(loaded->credit_arrears > 50.0);
	CHECK(loaded->debt_claims[0].arrears
		== Approx(loaded->credit_arrears));
	check_claim_invariant(target.ws);
}

TEST_CASE("R2b1 (A1): mundo misto serve divida legada e por claim no mesmo dia") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.crisis.enabled = false;
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	REQUIRE(!world.ws.groups.empty());
	const std::string claim_group_id = world.ws.groups.front().id;
	ogs::Group legacy;
	legacy.id = "AAA_LEGACY";
	legacy.name = legacy.id;
	legacy.origin_nation = "AAA";
	legacy.state_owned = true;
	legacy.debt = ogs::port_to_money(600.0);
	legacy.cash = ogs::Money{};
	world.ws.groups.push_back(legacy);
	world.core.rebuild_indexes();

	ogs::Group& claim_group = *group_by_id(world.ws, claim_group_id);
	claim_group.cash = ogs::Money{};
	claim_group.debt = ogs::port_to_money(400.0);
	claim_group.credit_arrears = 0.0;
	claim_group.credit_rate_add = 0.0;
	claim_group.debt_claims = {claim_to(pub.id, 400.0)};
	pub.loans = ogs::port_to_money(1000.0);
	pub.deposits = ogs::port_to_money(0.0);
	pub.cash = ogs::Money{};
	pub.arrears = 0.0;

	CHECK(ogs::bank::phase(world.ws) == 0);
	ogs::Group& after_legacy = *group_by_id(world.ws, "AAA_LEGACY");
	// A divida legada continua sendo servida pelo caminho antigo...
	CHECK(after_legacy.credit_arrears > 0.0);
	CHECK(after_legacy.debt_claims.empty());
	// ...e a divida com claim paga/capitaliza pelo credor do claim.
	CHECK(claim_group.debt_claims[0].arrears > 0.0);
	CHECK(claim_group.credit_arrears
		== Approx(claim_group.debt_claims[0].arrears));
	// Por tomador: o claim soma o agregado do grupo com claim.
	double principal = 0.0;
	double arrears = 0.0;
	claim_sums(claim_group.debt_claims, &principal, &arrears);
	CHECK(principal == Approx(ogs::port_to_double(claim_group.debt)));
	CHECK(arrears == Approx(claim_group.credit_arrears));
	CHECK(ogs::port_to_double(after_legacy.debt) == Approx(600.0));

	// C6 enxerga os dois: o book do credor e' claim + agregado legado.
	const double book = 400.0 + claim_group.debt_claims[0].arrears
		+ ogs::port_to_double(after_legacy.debt) + after_legacy.credit_arrears;
	const double marked = ogs::bank_crisis::apply_loss(world.ws, pub.id,
		100.0);
	CHECK(marked == Approx(100.0));
	const double keep = 1.0 - 100.0 / book;
	CHECK(ogs::port_to_double(claim_group.debt_claims[0].principal) == Approx(400.0 * keep));
	CHECK(ogs::port_to_double(after_legacy.debt) == Approx(600.0 * keep));
	claim_sums(claim_group.debt_claims, &principal, &arrears);
	CHECK(principal == Approx(ogs::port_to_double(claim_group.debt)));
	CHECK(arrears == Approx(claim_group.credit_arrears));
	// O ativo do credor cobre as duas rotas (claim + legado).
	CHECK(ogs::port_to_double(claim_group.debt_claims[0].principal) + ogs::port_to_double(after_legacy.debt)
		== Approx(ogs::port_to_double(pub.loans)));
}

TEST_CASE("R2b1 (B4): S claims == agregado por tomador e book por credor") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.crisis.enabled = false;
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& first = world.ws.groups.front();
	first.cash = ogs::Money{};
	first.debt = ogs::port_to_money(500.0);
	first.credit_arrears = 10.0;
	first.debt_claims = {claim_to(pub.id, 300.0, 7.0),
		claim_to(pri.id, 200.0, 3.0)};
	sort_claims(first.debt_claims);
	ogs::Group second;
	second.id = "AAA_SECOND";
	second.name = second.id;
	second.origin_nation = "AAA";
	second.state_owned = true;
	second.debt = ogs::port_to_money(400.0);
	second.cash = ogs::Money{};
	second.debt_claims = {claim_to(pri.id, 400.0)};
	world.ws.groups.push_back(second);
	world.core.rebuild_indexes();
	ogs::City& city = world.ws.cities.front();
	city.firm_cash = ogs::port_to_money(0.0);
	city.private_cash = ogs::port_to_money(0.0);
	city.firm_debt = ogs::port_to_money(250.0);
	city.firm_credit_arrears = 5.0;
	city.firm_debt_claims = {claim_to(pub.id, 250.0, 5.0)};
	pub.loans = ogs::port_to_money(550.0);
	pub.arrears = 12.0;
	pub.deposits = ogs::port_to_money(0.0);
	pub.cash = ogs::Money{};
	pri.loans = ogs::port_to_money(600.0);
	pri.arrears = 3.0;
	pri.deposits = ogs::port_to_money(0.0);
	pri.cash = ogs::Money{};

	check_claim_invariant(world.ws);
	ogs::bank::phase(world.ws);
	check_claim_invariant(world.ws);
	ogs::bank_crisis::apply_loss(world.ws, pub.id, 55.0);
	check_claim_invariant(world.ws);
}

TEST_CASE("R2b1 (B1): alocacao leva so' a cobertura pro rata do claim") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& a = present(world, ogs::bank::kRolePublic);
	ogs::Bank& b = present(world, ogs::bank::kRolePrivate);
	// Score = solidez pura; piso de solidez zerado.
	world.ws.banks_rework.alloc_w_rel = 0.0;
	world.ws.banks_rework.alloc_w_sol = 1.0;
	world.ws.banks_rework.alloc_w_pend = 0.0;
	world.ws.banks_rework.alloc_min_capital_ratio = 0.0;
	a.loans = ogs::port_to_money(1000.0);
	a.deposits = ogs::port_to_money(100.0);
	a.cash = ogs::port_to_money(50.0);       // equity 950 -> solidez 0,95
	b.loans = ogs::port_to_money(1000.0);
	b.deposits = ogs::port_to_money(950.0);
	b.cash = ogs::Money{};        // equity 50 -> solidez 0,05

	ogs::City& city = world.ws.cities.front();
	city.bank_accounts.clear();
	ogs::City::BankAccount account;
	account.bank_id = a.id;
	account.firm = ogs::port_to_money(100.0);
	city.bank_accounts.push_back(account);
	a.deposits_funding = ogs::port_to_money(100.0);
	const double money_before = world.core.money_total();
	const double score_a = ogs::bank::equity(a) / ogs::port_to_double(a.loans);
	const double score_b = ogs::bank::equity(b) / ogs::port_to_double(b.loans);

	world.ws.day = 30;
	ogs::bank::allocate_deposits_monthly(world.ws);

	// Alvo normalizado: A fica com score_a/(score_a+score_b) e B com o resto.
	// O excedente de A so' leva a cobertura pro rata do caixa
	// (cash/D_f = 50/100 = 50%); o caminho antigo levaria todo o excedente.
	const double target_b = 100.0 * score_b / (score_a + score_b);
	const double excess = target_b;
	const double moved = std::min(excess, 50.0 * (excess / 100.0));
	CHECK(city.claim_total() == Approx(100.0));
	CHECK(ogs::port_to_double(a.deposits_funding) == Approx(100.0 - moved));
	CHECK(ogs::port_to_double(b.deposits_funding) == Approx(moved));
	CHECK(ogs::port_to_double(a.cash) == Approx(50.0 - moved));
	CHECK(ogs::port_to_double(b.cash) == Approx(moved));
	// 2,78 < 5,56: a cobertura pro rata corta o excedente pela metade.
	CHECK(moved < excess);
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::bank::deposit_claims_total(world.ws)
		== Approx(ogs::bank::totals(world.ws).deposits_funding));
}

TEST_CASE("R2b1 (B1): pendulo mensal e' deterministico e muda com o mes") {
	const auto setup = [](ogs::test::PocketWorld& world) {
		enable_banks(world, true, true);
		ogs::Bank& a = present(world, ogs::bank::kRolePublic);
		ogs::Bank& b = present(world, ogs::bank::kRolePrivate);
		// Score = pendulo puro; solidez igual (1,0) e relacionamento zerado.
		world.ws.banks_rework.alloc_w_rel = 0.0;
		world.ws.banks_rework.alloc_w_sol = 0.0;
		world.ws.banks_rework.alloc_w_pend = 1.0;
		world.ws.banks_rework.alloc_min_capital_ratio = 0.8;
		a.loans = ogs::port_to_money(1000.0);
		a.deposits = ogs::port_to_money(0.0);
		a.cash = ogs::port_to_money(100.0);
		b.loans = ogs::port_to_money(1000.0);
		b.deposits = ogs::port_to_money(0.0);
		b.cash = ogs::Money{};
		ogs::City& city = world.ws.cities.front();
		city.bank_accounts.clear();
		ogs::City::BankAccount account;
		account.bank_id = a.id;
		account.firm = ogs::port_to_money(100.0);
		city.bank_accounts.push_back(account);
		a.deposits_funding = ogs::port_to_money(100.0);
		world.ws.day = 30;
	};

	ogs::test::PocketWorld w1;
	ogs::test::PocketWorld w2;
	setup(w1);
	setup(w2);
	ogs::bank::allocate_deposits_monthly(w1.ws);
	ogs::bank::allocate_deposits_monthly(w2.ws);

	ogs::City& c1 = w1.ws.cities.front();
	ogs::City& c2 = w2.ws.cities.front();
	REQUIRE(c1.bank_accounts.size() == 2);
	REQUIRE(c2.bank_accounts.size() == 2);
	const auto share_of = [](const ogs::City& city, const std::string& id) {
		for (const ogs::City::BankAccount& row : city.bank_accounts) {
			if (row.bank_id == id) {
				return ogs::port_to_double(row.firm);
			}
		}
		return -1.0;
	};
	const std::string a_id = ogs::bank::bank_id("AAA",
		ogs::bank::kRolePublic);
	const double share_1 = share_of(c1, a_id);
	const double share_2 = share_of(c2, a_id);
	// Duas construcoes independentes dao o mesmo retrato (hash estavel).
	CHECK(share_1 == Approx(share_2));
	// O pendulo fica em 0,9..1,1: a fatia de A em 40%..62% com dois bancos.
	CHECK(share_1 > 40.0);
	CHECK(share_1 < 62.0);
	CHECK(c1.claim_total() == Approx(100.0));

	// Repetir no mesmo mes e' no-op (o alvo ja foi atingido).
	ogs::bank::allocate_deposits_monthly(w1.ws);
	CHECK(share_of(c1, a_id) == Approx(share_1));

	// Mes seguinte: o hash muda e a fatia muda (procurado em 6 meses para
	// nao depender de uma coincidencia do fixture).
	bool changed = false;
	double previous = share_1;
	for (int day = 60; day <= 210 && !changed; day += 30) {
		w1.ws.day = day;
		ogs::bank::allocate_deposits_monthly(w1.ws);
		const double share = share_of(c1, a_id);
		CHECK(c1.claim_total() == Approx(100.0));
		CHECK(share > 40.0);
		CHECK(share < 62.0);
		CHECK(ogs::bank::deposit_claims_total(w1.ws)
			== Approx(ogs::bank::totals(w1.ws).deposits_funding));
		changed = std::fabs(share - previous) > 1e-6;
		previous = share;
	}
	REQUIRE(changed);
	CHECK(w1.core.money_total() == Approx(w2.core.money_total()));
}

TEST_CASE("R2b1 (A3): saque abaixo do piso acende o sinal uma vez por dia") {
	SUBCASE("abaixo do piso conta um evento por dia e persiste no save") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, true);
		ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic).name_status = "no_data";
		ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
		REQUIRE(!world.ws.groups.empty());
		ogs::Group& group = world.ws.groups.front();
		group.cash = ogs::Money{};
		group.bank_deposit = ogs::port_to_money(50.0);
		group.deposit_bank_id = bank.id;
		bank.deposits = ogs::port_to_money(550.0);
		bank.deposits_funding = ogs::port_to_money(50.0);
		bank.cash = ogs::port_to_money(60.0);   // piso = 10% * (550+50) = 60
		ogs::deposit::link(world.ws);
		world.ws.day = 0;
		CHECK(ogs::bank::liquidity_floor(world.ws, bank) == Approx(60.0));

		// O pagamento NAO e' bloqueado; o saque deixa o caixa abaixo do piso.
		CHECK(ogs::deposit::withdraw_group(world.ws, group, 10.0)
			== Approx(10.0));
		CHECK(ogs::port_to_double(bank.cash) < ogs::bank::liquidity_floor(world.ws, bank));
		CHECK(bank.liquidity_floor_breaches == 1);
		CHECK(bank.last_liquidity_floor_breach_day == 0);
		// Segundo saque no mesmo dia: conta uma vez.
		CHECK(ogs::deposit::withdraw_group(world.ws, group, 10.0)
			== Approx(10.0));
		CHECK(bank.liquidity_floor_breaches == 1);
		// Dia seguinte: novo evento.
		world.ws.day = 1;
		CHECK(ogs::deposit::withdraw_group(world.ws, group, 10.0)
			== Approx(10.0));
		CHECK(bank.liquidity_floor_breaches == 2);
		CHECK(bank.last_liquidity_floor_breach_day == 1);

		// O sinal vai ao save v44 no ON.
		const std::string bank_id = bank.id;
		const ogs::save::Value saved = ogs::save::to_value(world.ws,
			world.core);
		ogs::test::PocketWorld target;
		ogs::save::from_value(target.ws, target.core, saved);
		const ogs::Bank& loaded = target.ws.banks[bank_id];
		CHECK(loaded.liquidity_floor_breaches == 2);
		CHECK(loaded.last_liquidity_floor_breach_day == 1);
	}

	SUBCASE("caixa acima do piso nao acende nada") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, true);
		ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic).name_status = "no_data";
		ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
		REQUIRE(!world.ws.groups.empty());
		ogs::Group& group = world.ws.groups.front();
		group.cash = ogs::Money{};
		group.bank_deposit = ogs::port_to_money(10.0);
		group.deposit_bank_id = bank.id;
		bank.deposits = ogs::port_to_money(500.0);
		bank.deposits_funding = ogs::port_to_money(10.0);
		bank.cash = ogs::port_to_money(100.0);  // piso = 10% * 510 = 51
		ogs::deposit::link(world.ws);
		world.ws.day = 3;
		CHECK(ogs::deposit::withdraw_group(world.ws, group, 5.0)
			== Approx(5.0));
		CHECK(ogs::port_to_double(bank.cash) >= ogs::bank::liquidity_floor(world.ws, bank));
		CHECK(bank.liquidity_floor_breaches == 0);
		CHECK(bank.last_liquidity_floor_breach_day == -1);
	}
}

TEST_CASE("R2b1 (A4): claim zerado nao bloqueia a renegociacao") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	present(world, ogs::bank::kRolePrivate);
	ogs::Group group;
	group.id = "AAA_RENEG";
	group.name = group.id;
	group.origin_nation = "AAA";
	group.state_owned = true;
	group.debt = ogs::port_to_money(100000.0);
	group.cash = ogs::Money{};
	group.credit_rate_add = world.ws.crisis.credit_rate_add;
	group.credit_arrears_days =
		std::max(1, world.ws.crisis.credit_renegotiation_days);
	// Dois claims, mas so' UM em aberto: o zerado (quitado) nao pode travar
	// a renegociacao (o gate antigo olhava `size()`).
	const std::string zero_id = "AAA/private";
	group.debt_claims = {claim_to(zero_id, 0.0),
		claim_to(pub.id, 100000.0)};
	sort_claims(group.debt_claims);
	world.ws.groups.push_back(group);
	world.core.rebuild_indexes();
	pub.loans = ogs::port_to_money(100000.0);
	pub.deposits = ogs::port_to_money(0.0);
	pub.cash = ogs::Money{};
	pub.arrears = 0.0;

	const double rate = ogs::bank::loan_rate(world.ws, "AAA")
		+ world.ws.crisis.credit_rate_add;
	// B5b: juro quantizado em ticks (floor + carry do claim).
	const double interest = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(100000.0), rate));
	const double fee = world.ws.crisis.credit_penalty * 100000.0;

	CHECK(ogs::bank::phase(world.ws) == 0);
	ogs::Group& after = *group_by_id(world.ws, "AAA_RENEG");
	CHECK(after.credit_renegotiations == 1);
	CHECK(after.credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(after.debt) == Approx(100000.0 + interest + fee));
	REQUIRE(after.debt_claims.size() == 2);
	CHECK(after.debt_claims[0].bank_id == zero_id);
	CHECK(ogs::port_to_double(after.debt_claims[0].principal) == Approx(0.0));
	CHECK(after.debt_claims[1].bank_id == pub.id);
	CHECK(ogs::port_to_double(after.debt_claims[1].principal)
		== Approx(100000.0 + interest + fee));
	check_claim_invariant(world.ws);
}

TEST_CASE("R2b1 (B2): lend_city so' mantem o credor com presenca e capacidade") {
	SUBCASE("credor existente sem capacidade perde para quem tem") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, true);
		world.ws.bank_credit_enabled = true;
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(500.0);
		city.firm_credit_arrears = 0.0;
		city.firm_debt_claims = {claim_to(pri.id, 500.0)};
		// Privado sem folga: equity 0 -> capacidade 0.
		pri.loans = ogs::port_to_money(1000.0);
		pri.deposits = ogs::port_to_money(1000.0);
		pri.cash = ogs::Money{};
		// Publico com folga de capital e liquidez.
		pub.loans = ogs::port_to_money(1000.0);
		pub.deposits = ogs::port_to_money(1000.0);
		pub.cash = ogs::port_to_money(200.0);

		double out = 0.0;
		std::string error;
		const bool ok = ogs::bank::lend_city(world.ws, city.id, 100.0,
			&out, &error);
		REQUIRE_MESSAGE(ok, error);
		CHECK(out == Approx(100.0));
		CHECK(city.firm_debt == ogs::port_to_money(600.0));
		const ogs::BankLoan* kept = city_claim(city, pri.id);
		const ogs::BankLoan* added = city_claim(city, pub.id);
		REQUIRE(kept != nullptr);
		REQUIRE(added != nullptr);
		CHECK(ogs::port_to_double(kept->principal) == Approx(500.0));
		CHECK(ogs::port_to_double(added->principal) == Approx(100.0));
	}

	SUBCASE("credor existente com capacidade continua o par tomador<->banco") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, true);
		world.ws.bank_credit_enabled = true;
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(500.0);
		city.firm_credit_arrears = 0.0;
		city.firm_debt_claims = {claim_to(pri.id, 500.0)};
		// Privado presente e com capacidade: mantem o par.
		pri.loans = ogs::port_to_money(1000.0);
		pri.deposits = ogs::port_to_money(500.0);
		pri.cash = ogs::port_to_money(400.0);
		// Publico mais solido (taxa menor), mas nao deve roubar o par.
		pub.loans = ogs::port_to_money(1000.0);
		pub.deposits = ogs::port_to_money(1000.0);
		pub.cash = ogs::port_to_money(1000.0);

		double out = 0.0;
		std::string error;
		const bool ok = ogs::bank::lend_city(world.ws, city.id, 100.0,
			&out, &error);
		REQUIRE_MESSAGE(ok, error);
		CHECK(out == Approx(100.0));
		REQUIRE(city.firm_debt_claims.size() == 1);
		CHECK(city.firm_debt_claims[0].bank_id == pri.id);
		CHECK(ogs::port_to_double(city.firm_debt_claims[0].principal) == Approx(600.0));
		CHECK(city_claim(city, pub.id) == nullptr);
		CHECK(ogs::port_to_double(pub.loans) == Approx(1000.0));
	}

	SUBCASE("credor absorvido nao e' mantido: compete de novo") {
		ogs::test::PocketWorld world;
		enable_banks(world, true, true);
		world.ws.bank_credit_enabled = true;
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(500.0);
		city.firm_credit_arrears = 0.0;
		city.firm_debt_claims = {claim_to(pri.id, 500.0)};
		pri.absorbed_into = pub.id;
		pri.loans = ogs::port_to_money(1000.0);
		pri.deposits = ogs::port_to_money(500.0);
		pri.cash = ogs::port_to_money(400.0);
		pub.loans = ogs::port_to_money(1000.0);
		pub.deposits = ogs::port_to_money(1000.0);
		pub.cash = ogs::port_to_money(200.0);

		double out = 0.0;
		std::string error;
		const bool ok = ogs::bank::lend_city(world.ws, city.id, 100.0,
			&out, &error);
		REQUIRE_MESSAGE(ok, error);
		CHECK(out == Approx(100.0));
		const ogs::BankLoan* kept = city_claim(city, pri.id);
		const ogs::BankLoan* added = city_claim(city, pub.id);
		REQUIRE(kept != nullptr);
		REQUIRE(added != nullptr);
		CHECK(ogs::port_to_double(kept->principal) == Approx(500.0));
		CHECK(ogs::port_to_double(added->principal) == Approx(100.0));
	}
}

// ---------------------------------------------------------------------------
// R6 rodada 2 (ETAPA A): VARREDURA DE SIMETRIA do credito com valores feios.
// Para cada caminho que escreve `bank.loans`/`claim.principal`, a identidade
// tem de sair do MESMO numero: S bank.loans == S debt == S claim.principal.
// Um site que clampa/arredonda so' um lado falha aqui com o valor medido.
// ---------------------------------------------------------------------------
namespace {

void zero_credit(ogs::test::PocketWorld& world) {
	for (auto& row : world.ws.banks) {
		row.second.loans = ogs::port_to_money(0.0);
		row.second.arrears = 0.0;
		row.second.deposits = ogs::port_to_money(0.0);
		row.second.deposits_funding = ogs::port_to_money(0.0);
		row.second.cash = ogs::Money{};
		row.second.capital = ogs::port_to_money(0.0);
		row.second.bc_borrowing = 0.0;
	}
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.debt = ogs::port_to_money(0.0);
		group.credit_arrears = 0.0;
		group.debt_claims.clear();
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
		group.credit_default_days = 0;
		group.credit_arrears_days = 0;
		group.credit_renegotiations = 0;
		group.credit_rate_add = 0.0;
		group.credit_repaid = 0.0;
	}
	for (ogs::City& city : world.ws.cities) {
		city.firm_debt = ogs::Money{};
		city.firm_credit_arrears = 0.0;
		city.firm_debt_claims.clear();
		city.firm_sub = ogs::port_to_money(0.0);
		city.service_sub = ogs::port_to_money(0.0);
		city.firm_cash = ogs::port_to_money(0.0);
		city.service_cash = ogs::port_to_money(0.0);
		city.private_cash = ogs::port_to_money(0.0);
		city.firm_credit_default_days = 0;
		city.firm_credit_renegotiations = 0;
		city.firm_credit_rate_add = 0.0;
	}
}

// B5d/B5e: a simetria do credito e' igualdade EXATA de ticks (int64), sem
// tolerancia: Sigma bank.loans == Sigma debt dos tomadores == Sigma
// claim.principal, depois de CADA operacao de credito. `City::firm_debt` e'
// `Money` desde a B5e, entao a leitura soma os ticks direto (sem porta).
std::int64_t claim_principal_ticks(const ogs::WorldState& ws,
		const std::string& bank_id) {
	std::int64_t total = 0;
	for (const ogs::Group& group : ws.groups) {
		for (const ogs::BankLoan& claim : group.debt_claims) {
			if (claim.bank_id == bank_id) {
				total += claim.principal.ticks;
			}
		}
	}
	for (const ogs::City& city : ws.cities) {
		for (const ogs::BankLoan& claim : city.firm_debt_claims) {
			if (claim.bank_id == bank_id) {
				total += claim.principal.ticks;
			}
		}
	}
	return total;
}

std::int64_t bank_loans_ticks(const ogs::WorldState& ws,
		const std::string& bank_id) {
	const auto found = ws.banks.find(bank_id);
	return found == ws.banks.end() ? 0 : found->second.loans.ticks;
}

std::int64_t total_loans_ticks(const ogs::WorldState& ws) {
	std::int64_t total = 0;
	for (const auto& row : ws.banks) {
		total += row.second.loans.ticks;
	}
	return total;
}

std::int64_t total_debt_ticks(const ogs::WorldState& ws) {
	std::int64_t total = 0;
	for (const ogs::Group& group : ws.groups) {
		total += group.debt.ticks;
	}
	for (const ogs::City& city : ws.cities) {
		total += city.firm_debt.ticks;
	}
	return total;
}

void check_credit(const ogs::test::PocketWorld& world,
		const std::string& bank_id, const char* site, bool with_claims = true) {
	const std::int64_t loans_total = total_loans_ticks(world.ws);
	const std::int64_t debt_total = total_debt_ticks(world.ws);
	CHECK_MESSAGE(loans_total == debt_total,
		site << ": banco-vs-tomadores loans=" << loans_total
			<< " debt=" << debt_total
			<< " delta_ticks=" << (loans_total - debt_total));
	if (with_claims) {
		const std::int64_t loans = bank_loans_ticks(world.ws, bank_id);
		const std::int64_t claims = claim_principal_ticks(world.ws, bank_id);
		CHECK_MESSAGE(loans == claims,
			site << ": loans-vs-claims bank=" << bank_id
				<< " loans=" << loans << " claims=" << claims
				<< " delta_ticks=" << (loans - claims));
	}
}

void check_all_banks(const ogs::test::PocketWorld& world, const char* site) {
	const std::int64_t loans_total = total_loans_ticks(world.ws);
	const std::int64_t debt_total = total_debt_ticks(world.ws);
	CHECK_MESSAGE(loans_total == debt_total,
		site << ": banco-vs-tomadores loans=" << loans_total
			<< " debt=" << debt_total
			<< " delta_ticks=" << (loans_total - debt_total));
	for (const auto& row : world.ws.banks) {
		const std::int64_t claims = claim_principal_ticks(world.ws, row.first);
		CHECK_MESSAGE(row.second.loans.ticks == claims,
			site << ": bank=" << row.first
				<< " loans=" << row.second.loans.ticks << " claims=" << claims
				<< " delta_ticks=" << (row.second.loans.ticks - claims));
	}
}

void base(ogs::test::PocketWorld& world) {
	enable_banks(world, true, true);
	world.ws.bank_credit_enabled = true;
	world.ws.crisis.enabled = false;
	world.ws.day = 0;
	zero_credit(world);
	for (auto& row : world.ws.banks) {
		row.second.name_status = "none";
	}
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	pub.share = 1.0;
	pub.capital = ogs::port_to_money(1e9);
	pub.cash = ogs::port_to_money(1e9);
	pub.capital_ratio_target = 0.10;
	// Lucro declarado alto: o teto de credito do grupo nao corta o pedido.
	for (ogs::Building& building : world.ws.buildings) {
		building.profit = ogs::port_to_money(1e9);
	}
	ogs::deposit::link(world.ws);
}

} // namespace

TEST_CASE("R6: simetria de credito com valores fracionarios") {
	const double debt0 = 1000.123456789;
	const double debt1 = 2000.987654321;
	const double arrears0 = 0.478357;

	SUBCASE("1. desembolso de grupo e cidade") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& group = world.ws.groups.front();
		group.state_owned = true;
		double out = 0.0;
		std::string error;
		REQUIRE_MESSAGE(ogs::bank::lend(world.ws, group.id, debt0, &out,
			&error), error);
		CHECK(out > 0.0);
		check_credit(world, pub.id, "lend_group");
		ogs::City& city = world.ws.cities.front();
		REQUIRE_MESSAGE(ogs::bank::lend_city(world.ws, city.id, debt1,
			&out, &error), error);
		CHECK(out > 0.0);
		check_credit(world, pub.id, "lend_city");
	}

	SUBCASE("2a. amortizacao de grupo com claims") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0);
		group.debt_claims = {claim_to(pub.id, debt0)};
		pub.loans = ogs::port_to_money(debt0);
		group.cash = ogs::port_to_money(1e9);
		pub.deposits = ogs::port_to_money(1e9);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(group.credit_repaid > 0.0);
		check_credit(world, pub.id, "amort_group_claims");
	}

	SUBCASE("2b. amortizacao de cidade com claims") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(debt1);
		city.firm_debt_claims = {claim_to(pub.id, debt1)};
		pub.loans = ogs::port_to_money(debt1);
		city.firm_sub = ogs::port_to_money(1e9);
		city.firm_cash = ogs::port_to_money(1e9);
		city.private_cash = ogs::port_to_money(1e9);
		pub.deposits = ogs::port_to_money(1e9);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		check_credit(world, pub.id, "amort_city_claims");
	}

	SUBCASE("2c. amortizacao de cidade sem claims (legado)") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(debt1);
		city.firm_debt_claims.clear();
		pub.loans = ogs::port_to_money(debt1);
		city.firm_sub = ogs::port_to_money(1e9);
		city.firm_cash = ogs::port_to_money(1e9);
		city.private_cash = ogs::port_to_money(1e9);
		pub.deposits = ogs::port_to_money(1e9);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		check_credit(world, pub.id, "amort_city_legacy", false);
	}

	SUBCASE("3a. juro nao pago vira arrears") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0);
		group.debt_claims = {claim_to(pub.id, debt0)};
		pub.loans = ogs::port_to_money(debt0);
		group.cash = ogs::Money{};
		pub.deposits = ogs::port_to_money(0.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(group.credit_arrears > 0.0);
		check_credit(world, pub.id, "interest_unpaid_group");
	}

	SUBCASE("3b. renegociacao de grupo capitaliza") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.crisis.enabled = true;
		world.ws.crisis.credit_renegotiation_days = 1;
		world.ws.crisis.credit_max_renegotiations = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0);
		group.credit_arrears = arrears0;
		group.credit_arrears_days = 1;
		group.credit_renegotiations = 0;
		group.debt_claims = {claim_to(pub.id, debt0, arrears0)};
		pub.loans = ogs::port_to_money(debt0);
		pub.arrears = arrears0;
		group.cash = ogs::Money{};
		pub.deposits = ogs::port_to_money(0.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(group.credit_renegotiations > 0);
		check_credit(world, pub.id, "reneg_group");
	}

	SUBCASE("3c. renegociacao de cidade com claims") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.crisis.enabled = true;
		world.ws.crisis.credit_renegotiation_days = 1;
		world.ws.crisis.credit_max_renegotiations = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(debt0);
		city.firm_credit_arrears = arrears0;
		city.firm_credit_default_days = 1;
		city.firm_credit_renegotiations = 0;
		city.firm_debt_claims = {claim_to(pub.id, debt0, arrears0)};
		pub.loans = ogs::port_to_money(debt0);
		pub.arrears = arrears0;
		city.firm_sub = ogs::port_to_money(0.0);
		pub.deposits = ogs::port_to_money(0.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(city.firm_credit_renegotiations > 0);
		check_credit(world, pub.id, "reneg_city_claims");
	}

	SUBCASE("3d. renegociacao de cidade sem claims (legado)") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.crisis.enabled = true;
		world.ws.crisis.credit_renegotiation_days = 1;
		world.ws.crisis.credit_max_renegotiations = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(debt0);
		city.firm_credit_arrears = arrears0;
		city.firm_credit_default_days = 1;
		city.firm_credit_renegotiations = 0;
		city.firm_debt_claims.clear();
		pub.loans = ogs::port_to_money(debt0);
		pub.arrears = arrears0;
		city.firm_sub = ogs::port_to_money(0.0);
		city.service_sub = ogs::port_to_money(0.0);
		// Deposito positivo mas caixa da cidade zerado: o juro do dia fica
		// sem pagador e vira atraso ANTES da renegociacao (e' o que liga o
		// contador de dias no caminho legado).
		pub.deposits = ogs::port_to_money(1000.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(city.firm_credit_renegotiations > 0);
		check_credit(world, pub.id, "reneg_city_legacy", false);
	}

	SUBCASE("4a. calote de grupo") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.bank_default_days = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& group = world.ws.groups.front();
		// Divida acima do ativo real do grupo: o dia conta como insolvente
		// (senao o proprio servicing zera `credit_default_days`).
		group.debt = ogs::port_to_money(1e9);
		group.debt_claims = {claim_to(pub.id, 1e9)};
		pub.loans = ogs::port_to_money(1e9);
		group.cash = ogs::Money{};
		group.credit_default_days = 1;
		group.credit_renegotiations = 1;
		pub.deposits = ogs::port_to_money(0.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(group.credit_defaults > 0);
		check_credit(world, pub.id, "default_group");
	}

	SUBCASE("4b. calote de cidade com claims") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.bank_default_days = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_debt = ogs::port_to_money(debt0);
		city.firm_debt_claims = {claim_to(pub.id, debt0)};
		pub.loans = ogs::port_to_money(debt0);
		city.firm_sub = ogs::port_to_money(0.0);
		city.firm_credit_default_days = 1;
		city.firm_credit_renegotiations = 1;
		pub.deposits = ogs::port_to_money(0.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		CHECK(city.firm_credit_defaults > 0);
		check_credit(world, pub.id, "default_city_claims");
	}

	SUBCASE("4c. default DEPOIS de amortizar no mesmo dia (d66)") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.bank_default_days = 1;
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Group& culprit = world.ws.groups.front();
		ogs::Group& other = world.ws.groups[1];
		const double paid_target = 0.478357;
		const double principal = 1e9;
		const double rate = ogs::bank::loan_rate(world.ws, "AAA");
		// B5b: juro quantizado em ticks (floor + carry do claim).
		const double interest = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
			ogs::port_to_money(principal), rate));
		const double working = 30.0
			* ogs::balance::group_sheet(world.ws, culprit).daily_cost;
		// Tomador grande e solvente no MESMO banco: impede que o default
		// (principal antigo) caia no clamp de `bank.loans` e maquie o gap.
		other.state_owned = true;
		other.debt = ogs::port_to_money(1e6);
		other.debt_claims = {claim_to(pub.id, 1e6)};
		other.cash = ogs::port_to_money(2e6);
		other.credit_default_days = 0;
		other.credit_renegotiations = 0;
		// Culpado: amortiza `paid_target` e cai no default na MESMA iteracao.
		culprit.state_owned = true;
		culprit.debt = ogs::port_to_money(principal);
		culprit.debt_claims = {claim_to(pub.id, principal)};
		culprit.cash = ogs::port_to_money(
			interest + working + 2.0 * paid_target + 1e-6);
		culprit.credit_default_days = 1;
		culprit.credit_renegotiations = 1;
		culprit.credit_rate_add = 0.0;
		pub.loans = ogs::port_to_money(principal + 1e6);
		pub.deposits = ogs::port_to_money(1e12);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		// B5b: amortizacao = floor(receita x participacao) (doc 3.3).
		CHECK(culprit.credit_repaid == Approx(
			ogs::port_to_double(ogs::Money::from_units_floor(paid_target))));
		check_credit(world, pub.id, "default_after_amortization");
	}

	SUBCASE("5. claims movem junto com loans na absorcao") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0) + ogs::port_to_money(debt1);
		group.debt_claims = {claim_to(pub.id, debt0),
			claim_to(pri.id, debt1)};
		sort_claims(group.debt_claims);
		pub.loans = ogs::port_to_money(debt0);
		pri.loans = ogs::port_to_money(debt1);
		// O chamador move o livro primeiro, como resolve/faz o auction.
		pub.loans += pri.loans;
		pri.loans = ogs::port_to_money(0.0);
		ogs::bank::reassign_debt_claims(world.ws, pri.id, pub.id);
		check_credit(world, pub.id, "reassign_debt_claims");
	}

	SUBCASE("5b. perda proporcional do banco (apply_loss)") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0);
		group.credit_arrears = arrears0;
		group.debt_claims = {claim_to(pri.id, debt0, arrears0)};
		pri.loans = ogs::port_to_money(debt0);
		pri.arrears = arrears0;
		const double written = ogs::bank_crisis::apply_loss(world.ws,
			pri.id, debt0 * 0.5 + 0.123456789);
		CHECK(written > 0.0);
		check_credit(world, pri.id, "apply_loss");
	}

	SUBCASE("5c. resolucao/absorcao de banco com claim") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::BanksRework cfg;
		cfg.enabled = true;
		cfg.capital = true;
		cfg.deposits = true;
		cfg.resolution = true;
		world.core.set_banks_rework(cfg);
		ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
		ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
		pub.cash = ogs::port_to_money(1e9);
		pub.capital = ogs::port_to_money(1e9);
		pub.share = 1.0;
		pri.share = 0.0;
		ogs::Group& group = world.ws.groups.front();
		group.debt = ogs::port_to_money(debt0);
		group.credit_arrears = arrears0;
		group.debt_claims = {claim_to(pri.id, debt0, arrears0)};
		pri.loans = ogs::port_to_money(debt0);
		pri.arrears = arrears0;
		pri.deposits = ogs::port_to_money(1e6);  // passivo > ativo: insolvente
		pri.deposits_funding = ogs::port_to_money(0.0);
		pri.capital = ogs::port_to_money(0.0);
		pri.cash = ogs::Money{};
		pri.name_status = "present";
		const double gap = ogs::bank_crisis::resolve(world.ws, pri.id);
		CHECK(gap > 0.0);
		check_all_banks(world, "resolve_absorption");
	}

	SUBCASE("6. giro de crise + amortizacao") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		ogs::City& city = world.ws.cities.front();
		city.firm_cash = ogs::port_to_money(10000.0);
		city.firm_sub = ogs::port_to_money(10000.0);
		city.private_cash = ogs::port_to_money(10000.0);
		std::string error;
		REQUIRE_MESSAGE(ogs::crisis::borrow_working_capital(world.ws,
			world.core, city.id, 500.123456789, &error), error);
		check_credit(world, pub.id, "crisis_borrow");
		pub.deposits = ogs::port_to_money(10000.0);
		double money_delta = 0.0;
		ogs::bank::phase(world.ws, &money_delta);
		check_credit(world, pub.id, "crisis_repay");
	}

	SUBCASE("7. merge de claims no load") {
		// B5b: carry != 0 dos dois lados; o merge soma por modulo D e a parte
		// inteira (<= 1 tick) e' descartada (doc 3.1).
		const std::int64_t carry_a = 300000000000LL;
		const std::int64_t carry_b = 100000000000LL;
		REQUIRE(carry_a < ogs::kMoneyCarryDenom);
		REQUIRE(carry_b < ogs::kMoneyCarryDenom);
		ogs::save::Value rows = ogs::save::Value::make_array();
		ogs::save::Value first = ogs::save::Value::make_object();
		first["bank_id"] = "AAA/public";
		first["principal"] = static_cast<long long>(
			ogs::port_to_money(debt0).ticks);
		first["arrears"] = arrears0;
		first["interest_carry"] = static_cast<long long>(carry_a);
		rows.append(first);
		ogs::save::Value second = ogs::save::Value::make_object();
		second["bank_id"] = "AAA/public";
		second["principal"] = static_cast<long long>(
			ogs::port_to_money(debt1).ticks);
		second["arrears"] = 0.0;
		second["interest_carry"] = static_cast<long long>(carry_b);
		rows.append(second);
		std::vector<ogs::BankLoan> out;
		ogs::save::detail::load_bank_claims(out, rows, ogs::kSaveVersion,
			"groups[*].debt_claims[*].principal");
		REQUIRE(out.size() == 1);
		CHECK(ogs::port_to_double(out[0].principal) == Approx(debt0 + debt1));
		CHECK(out[0].arrears == Approx(arrears0));
		CHECK(out[0].interest_carry
			== (carry_a + carry_b) % ogs::kMoneyCarryDenom);

		// Claim sem divida descarta o carry no load (doc 3.1).
		ogs::save::Value closed = ogs::save::Value::make_array();
		ogs::save::Value row = ogs::save::Value::make_object();
		row["bank_id"] = "AAA/public";
		row["principal"] = 0;
		row["arrears"] = 0.0;
		row["interest_carry"] = static_cast<long long>(carry_a);
		closed.append(row);
		std::vector<ogs::BankLoan> settled;
		ogs::save::detail::load_bank_claims(settled, closed, ogs::kSaveVersion,
			"groups[*].debt_claims[*].principal");
		REQUIRE(settled.size() == 1);
		CHECK(settled[0].interest_carry == 0);
	}
}

// ---------------------------------------------------------------------------
// S12 (R6) - CREDITO DE CAPACIDADE (reabertura de planta hibernada).
//
// O credito entra pela infraestrutura de credito que ja' existia
// (`bank::lend` -> `debt`/claims, sem premio de crise); o que e' novo sao o
// LIMITE projetado (`credit_limit_for_capacity`, Â§12.3.2), o tudo-ou-nada, o
// cap por nacao/dia (Â§12.3.7), o earmark do dia (Â§12.3.6 b/c/d) e a atribuicao
// da amortizacao por fracao de receita (Â§12.3.4).
//
// Os valores abaixo sao do fixture de bolso (nao sao dado de jogo): existem
// para provar as identidades e o dimensionamento. O cenario canonico e':
//   * grupo AAA_WOOD dono de uma mina hibernada (`national:AAA_WOOD`), sem
//     receita propria - e' o caso que o credito existe para financiar;
//   * caixa do grupo (100) abaixo do custo de reabertura (10 t x 25 = 250);
//   * demanda insatisfeita de `oil` na cidade dona (o `own_shortage` do b2).
// ---------------------------------------------------------------------------
namespace {

ogs::Group& credit_group(ogs::test::PocketWorld& world,
		const std::string& id) {
	for (ogs::Group& group : world.ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("pocket_world: grupo ausente: " + id);
}

// O canal industrial e' quem chama `industry_investment_monthly` no jogo; o
// teste o liga explicitamente (nada de simular o mes inteiro).
void enable_credit_industry(ogs::test::PocketWorld& world) {
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(true);
}

void add_hibernated_mine(ogs::test::PocketWorld& world, const std::string& id,
		const std::string& owner, int product, int signal_days,
		double capacity, double capital_per_capacity, double opex) {
	ogs::Building mine;
	mine.id = id;
	mine.city = world.ws.cities.front().id;
	mine.owner = owner;
	mine.recipe = -1;
	mine.input_product = -1;
	mine.output_product = product;
	mine.capacity = capacity;
	mine.capital_per_capacity = capital_per_capacity;
	mine.jobs = 0.0;
	mine.workers = 0.0;
	mine.utilization = 0.0;
	mine.output_scale = 1.0;
	mine.opex = ogs::port_to_money(opex);
	mine.wage = 0.0;
	mine.ramp_days = 0;
	mine.transition_days = 0;
	mine.mothballed = true;
	mine.hibernated_by_b2 = true;
	mine.mothball_day = 0;
	mine.crisis_stage = 5;
	mine.reopen_signal_days = signal_days;
	world.ws.buildings.push_back(std::move(mine));
	world.core.rebuild_indexes();
}

// Demanda insatisfeita do produto na cidade (`desired - demand`); o mesmo
// numero e' a demanda que o custo de reabertura serve.
void set_shortage(ogs::test::PocketWorld& world, std::size_t city_index,
		int product, double desired) {
	ogs::City& city = world.ws.cities[city_index];
	city.markets[product].desired = desired;
	city.markets[product].demand = 0.0;
	city.markets[product].shortage = desired;
}

void run_investment(ogs::test::PocketWorld& world) {
	world.core.industry_investment_monthly(world.ws.cities.front());
}

int refusal_count(const ogs::WorldState& ws, const char* reason) {
	const auto found = ws.reopen_credit_refused.find(reason);
	return found == ws.reopen_credit_refused.end() ? 0 : found->second;
}

// Soma do principal dos claims de UM grupo contra um banco (o banco pode ter
// mais de um tomador).
double group_claim_principal(const ogs::Group& group,
		const std::string& bank_id) {
	double total = 0.0;
	for (const ogs::BankLoan& claim : group.debt_claims) {
		if (claim.bank_id == bank_id) {
			total += ogs::port_to_double(claim.principal);
		}
	}
	return total;
}

struct CreditCase {
	ogs::Building* mine = nullptr;
	ogs::Group* group = nullptr;
	ogs::Bank* bank = nullptr;
};

// Mundo canonico do credito de capacidade (Â§12.3.1). `group_cash` e' o caixa
// do grupo ANTES do mes (a manutencao mensal o reduz antes do portao).
CreditCase credit_case(ogs::test::PocketWorld& world, double group_cash,
		double opex, int signal_days, double desired) {
	base(world);
	world.ws.day0_goods = true;
	world.ws.crisis.reopen_cost_per_capacity = 25.0;
	enable_credit_industry(world);
	const int oil = world.product("oil");
	REQUIRE(oil >= 0);
	if (desired > 0.0) {
		set_shortage(world, 0, oil, desired);
	}
	add_hibernated_mine(world, "CREDIT_OIL", "national:AAA_WOOD", oil,
		signal_days, 10.0, 2000.0, opex);
	CreditCase out;
	out.mine = world.building("CREDIT_OIL");
	REQUIRE(out.mine != nullptr);
	out.group = &credit_group(world, "AAA_WOOD");
	out.group->cash = ogs::port_to_money(group_cash);
	out.bank = &present(world, ogs::bank::kRolePublic);
	return out;
}

} // namespace

TEST_CASE("S12 (R6): credito de capacidade - elegibilidade E1-E5") {
	SUBCASE("E1: hibernada sem demanda nao entra no credito") {
		ogs::test::PocketWorld world;
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 0.0);
		run_investment(world);
		// O portao de demanda (industry_investment.cpp:856) filtra ANTES do
		// portao de credito: nao ha pedido nem recusa registrada. Nenhum
		// emprestimo e' emitido "para ver".
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.ws.reopen_credit_granted == 0.0);
		CHECK(world.ws.reopen_credit_refused.empty());
		CHECK(c.mine->mothballed);
		CHECK(ogs::port_to_double(c.group->debt) == 0.0);
		CHECK(ogs::port_to_double(c.bank->loans) == 0.0);
	}

	SUBCASE("E2: relogio de demanda abaixo do limiar recusa") {
		ogs::test::PocketWorld world;
		// 5 dias de sinal contra os 10 declarados (`reopen_signal_days`).
		const CreditCase c = credit_case(world, 100.0, 0.0, 5, 10.0);
		run_investment(world);
		CHECK(refusal_count(world.ws, "sinal") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.ws.reopen_credit_granted == 0.0);
		CHECK(c.mine->mothballed);
		CHECK(ogs::port_to_double(c.group->debt) == 0.0);
		CHECK(ogs::port_to_double(c.bank->loans) == 0.0);
	}

	SUBCASE("E3: backlog menor que um dia operavel recusa") {
		ogs::test::PocketWorld world;
		// 5 t/dia de falta contra 10 t/dia operaveis: nao ha um dia inteiro
		// de producao em falta, entao nao ha o que financiar.
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 5.0);
		run_investment(world);
		CHECK(refusal_count(world.ws, "backlog") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(c.mine->mothballed);
		CHECK(ogs::port_to_double(c.bank->loans) == 0.0);
	}

	SUBCASE("E5: alavancada acima do teto recusa") {
		ogs::test::PocketWorld world;
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
		// Divida acima do patrimonio: o limite projetado zera.
		c.group->debt = ogs::port_to_money(1e9);
		run_investment(world);
		CHECK(refusal_count(world.ws, "limite") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.ws.reopen_credit_granted == 0.0);
		CHECK(c.mine->mothballed);
		CHECK(ogs::port_to_double(c.bank->loans) == 0.0);
	}

	SUBCASE("aprovacao: relogio cheio + backlog >= 1 dia + caixa curto") {
		ogs::test::PocketWorld world;
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
		run_investment(world);
		CHECK(world.ws.reopen_credit_refused.empty());
		CHECK(world.ws.reopen_credit_count == 1);
		CHECK(world.ws.reopen_credit_granted > 0.0);
		CHECK(c.group->credit_reopen_outstanding > 0.0);
		CHECK_FALSE(c.mine->mothballed);
		CHECK_FALSE(c.mine->hibernated_by_b2);
		CHECK(world.ws.crisis_reopens == 1);
	}
}

TEST_CASE("S12 (R6): dimensionamento do credito de capacidade") {
	SUBCASE("limite projetado no lugar do lucro do dia (formula)") {
		ogs::test::PocketWorld world;
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
		// Planta hibernada: lucro do dia 0. O limite CLASSICO fica 0; e' o
		// limite de CAPACIDADE que abre o credito.
		for (ogs::Building& building : world.ws.buildings) {
			building.profit = ogs::Money{};
		}
		const ogs::balance::GroupSheet sheet =
			ogs::balance::group_sheet(world.ws, *c.group);
		REQUIRE(sheet.net_worth() > 0.0);
		CHECK(ogs::bank::credit_limit(world.ws, *c.group) == Approx(0.0));
		const double rate = ogs::bank::loan_rate(world.ws, "AAA");
		const double annual = 250000.0;
		const double limit = ogs::bank::credit_limit_for_capacity(world.ws,
			*c.group, annual);
		// leverage_cap = 1,0 e interest_cover = 2,0 (defaults declarados).
		const double by_leverage = sheet.net_worth();
		const double by_cover = annual / (rate * 2.0);
		CHECK(limit == Approx(std::min(by_leverage, by_cover)
			- sheet.debt - sheet.payables).epsilon(1e-9));
		CHECK(limit > 0.0);
	}

	SUBCASE("custo + 60 d de giro, capado a 50% do ativo") {
		ogs::test::PocketWorld none;
		ogs::test::PocketWorld giro;
		ogs::test::PocketWorld capped;
		const CreditCase c_none = credit_case(none, 100.0, 0.0, 10, 10.0);
		const CreditCase c_giro = credit_case(giro, 100.0, 100.0, 10, 10.0);
		const CreditCase c_capped = credit_case(capped, 100.0, 300.0, 10,
			10.0);
		run_investment(none);
		run_investment(giro);
		run_investment(capped);
		REQUIRE_FALSE(c_none.mine->mothballed);
		REQUIRE_FALSE(c_giro.mine->mothballed);
		REQUIRE_FALSE(c_capped.mine->mothballed);
		// O resto (custo, caixa, limite) e' identico entre os tres mundos: a
		// diferenca do concedido e' SO' o capital de giro de 60 dias.
		// 60 x 100 = 6.000, abaixo de 50% do ativo.
		CHECK(giro.ws.reopen_credit_granted - none.ws.reopen_credit_granted
			== Approx(6000.0).epsilon(1e-9));
		// 60 x 300 = 18.000: capado a 50% do ativo. O ativo e' o do momento do
		// portao (a depreciacao mensal ja' rodou no passo 1).
		const double asset = c_capped.mine->capital_per_capacity
			* c_capped.mine->capacity;
		REQUIRE(0.5 * asset < 18000.0);
		CHECK(capped.ws.reopen_credit_granted
			- giro.ws.reopen_credit_granted
			== Approx(ogs::port_to_double(ogs::port_to_money(0.5 * asset))
				- 6000.0).epsilon(1e-9));
	}

	SUBCASE("tudo ou nada: pedido acima do limite nao vira parcial") {
		ogs::test::PocketWorld world;
		base(world);
		ogs::Group& group = credit_group(world, "AAA_WOOD");
		ogs::Bank& bank = present(world, ogs::bank::kRolePublic);
		const double limit = 200.0;
		double out = -1.0;
		std::string error;
		CHECK_FALSE(ogs::bank::lend(world.ws, group.id, 500.0, &out, &error,
			&limit, 300.0));
		CHECK(out == 0.0);
		CHECK_FALSE(error.empty());
		CHECK(ogs::port_to_double(group.debt) == 0.0);
		CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
		CHECK(ogs::port_to_double(bank.loans) == 0.0);
		CHECK(group.debt_claims.empty());
		// Acima do minimo o contrato antigo continua: concede ate' o limite.
		REQUIRE_MESSAGE(ogs::bank::lend(world.ws, group.id, 500.0, &out,
			&error, &limit, 150.0), error);
		CHECK(out == Approx(200.0));
		CHECK(ogs::port_to_double(group.debt) == Approx(200.0));
	}

	SUBCASE("tudo ou nada no portao: limite menor que o custo nao cria divida") {
		ogs::test::PocketWorld world;
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
		// Alavancagem quase esgotada: sobra limite POSITIVO (nao e' o caso
		// "sem limite") menor que o custo de reabertura (250). O limite e'
		// min(leverage_cap x patrimonio, cobertura) - divida, e o patrimonio
		// ja' desconta a propria divida: `debt` vem do balanco do grupo.
		const ogs::balance::GroupSheet sheet =
			ogs::balance::group_sheet(world.ws, *c.group);
		const double assets = sheet.net_worth() + sheet.debt;
		REQUIRE(assets > 0.0);
		c.group->debt = ogs::port_to_money((assets - 100.0) / 2.0);
		run_investment(world);
		// Â§12.3.9: a recusa "tudo ou nada" tem contador proprio (era "banco").
		CHECK(refusal_count(world.ws, "banco_tudo_ou_nada") == 1);
		CHECK(refusal_count(world.ws, "banco") == 0);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.ws.reopen_credit_granted == 0.0);
		CHECK(c.mine->mothballed);
		CHECK(ogs::port_to_double(c.group->debt) == Approx((assets - 100.0) / 2.0));
		CHECK(ogs::port_to_double(c.bank->loans) == 0.0);
	}

	SUBCASE("cap por nacao/dia: a 2a reabertura financiada espera o dia") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.day0_goods = true;
		world.ws.crisis.reopen_cost_per_capacity = 25.0;
		enable_credit_industry(world);
		const int oil = world.product("oil");
		REQUIRE(oil >= 0);
		set_shortage(world, 0, oil, 10.0);
		add_hibernated_mine(world, "CREDIT_OIL_A", "national:AAA_WOOD", oil,
			10, 10.0, 2000.0, 0.0);
		add_hibernated_mine(world, "CREDIT_OIL_B", "national:AAA_WOOD", oil,
			10, 10.0, 2000.0, 0.0);
		credit_group(world, "AAA_WOOD").cash =
			ogs::port_to_money(100.0);
		// Default declarado do banco: 4 por nacao/dia (bank_credit.json).
		CHECK(ogs::bank::reopen_credit_max_per_nation_day(world.ws) == 4);
		world.ws.bank_reopen_credit_max_per_nation_day = 1;
		CHECK(ogs::bank::reopen_credit_max_per_nation_day(world.ws) == 1);
		run_investment(world);
		CHECK(world.ws.reopen_credit_count == 1);
		CHECK(refusal_count(world.ws, "cap") == 1);
		// Virada do dia: a janela por nacao zera e a segunda reabre.
		world.ws.day += 1;
		world.ws.reopen_credit_roll_day();
		run_investment(world);
		CHECK(world.ws.reopen_credit_count == 2);
	}
}

TEST_CASE(
	"S12 (R6): ciclo completo conservado (emprestimo -> reabertura -> receita -> quitacao)") {
	ogs::test::PocketWorld world;
	const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
	ogs::Group& group = *c.group;
	ogs::Bank& bank = *c.bank;
	// Banco com MAIS DE UM tomador: a amortizacao so' pode destruir deposito
	// que existe (o pool e' `bank.deposits`), e o juro pago em caixa encolhe
	// esse pool. Sem outro tomador o residuo de um dia de juro ficaria
	// "impagavel" por construcao do fixture, nao do credito de capacidade.
	ogs::Group& other = credit_group(world, "AAA_FUEL");
	double other_out = 0.0;
	std::string other_error;
	REQUIRE_MESSAGE(ogs::bank::lend(world.ws, other.id, 1000.0, &other_out,
		&other_error), other_error);
	other.cash = ogs::Money{};  // sem caixa: nao amortiza o proprio credito no teste
	const double loans0 = ogs::port_to_double(bank.loans);

	// 1. Emprestimo de capacidade + reabertura obrigatoria na MESMA chamada.
	run_investment(world);
	REQUIRE_FALSE(c.mine->mothballed);
	const double granted = world.ws.reopen_credit_granted;
	REQUIRE(granted > 0.0);
	CHECK(group.credit_reopen_total == Approx(granted));
	CHECK(group.credit_reopen_outstanding == Approx(granted));
	CHECK(group.credit_reopen_today == Approx(granted));
	CHECK(group.credit_reopen_day == world.ws.day);
	CHECK(world.ws.reopen_credit_count == 1);
	CHECK(ogs::port_to_double(bank.loans) - loans0 == Approx(granted));
	CHECK(ogs::port_to_double(group.debt) == Approx(granted));
	CHECK(group_claim_principal(group, bank.id) == Approx(granted));
	check_all_banks(world, "S12 emprestimo");
	// O caixa do emprestimo pagou a reabertura: nao sobra dividendo. Com o
	// ledger em ticks (B5a) o troco de arredondamento e' < 1 tick; acima
	// disso seria dividendo de verdade.
	CHECK(ogs::port_to_double(group.cash) < 1.0 / static_cast<double>(ogs::kMoneyScale));

	// 2. Producao/receita: o mes produz e o dinheiro entra no caixa do grupo.
	c.mine->revenue = ogs::port_to_money(500.0);
	c.mine->profit = ogs::port_to_money(380.0);
	group.cash += ogs::port_to_money(60.0);

	// 3. Amortizacao por FRACAO DE RECEITA (Â§12.3.4): 50% do excedente ao giro.
	double money_delta = 0.0;
	ogs::bank::phase(world.ws, &money_delta);
	const double repaid = world.ws.reopen_credit_repaid;
	CHECK(repaid > 0.0);
	CHECK(repaid < granted);
	CHECK(group.credit_reopen_outstanding == Approx(granted - repaid)
		.epsilon(1e-9));
	CHECK(ogs::port_to_double(group.debt) < granted + 1e-9);
	CHECK(ogs::port_to_double(group.debt) > 0.0);
	check_all_banks(world, "S12 amortizacao");

	// 4. Quitacao: mais receita zera o claim dos dois lados.
	group.cash += ogs::port_to_money(1000.0);
	ogs::bank::phase(world.ws, &money_delta);
	CHECK(group.credit_reopen_outstanding < 1e-9);
	CHECK(ogs::port_to_double(group.debt) < 1e-9);
	CHECK(group_claim_principal(group, bank.id) < 1e-9);
	CHECK(ogs::port_to_double(bank.loans) - loans0 == Approx(0.0).epsilon(1e-9));
	CHECK(world.ws.reopen_credit_repaid == Approx(granted).epsilon(1e-9));
	check_all_banks(world, "S12 quitacao");
}

TEST_CASE("S12 (R6): default no meio do ciclo cai no caminho existente") {
	ogs::test::PocketWorld world;
	const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
	run_investment(world);
	REQUIRE(c.group->credit_reopen_outstanding > 0.0);
	ogs::Group& group = *c.group;
	ogs::Bank& bank = *c.bank;
	// Mesma montagem do calote de grupo (subcase 4a): divida acima do ativo e
	// prazo vencido. O default e' o de SEMPRE; o credito de capacidade so'
	// separa a fatia para a medicao e para o portao nao repetir a aposta.
	group.debt = ogs::port_to_money(1e9);
	REQUIRE(group.debt_claims.size() == 1);
	group.debt_claims[0].principal = ogs::port_to_money(1e9);
	bank.loans = ogs::port_to_money(1e9);
	group.cash = ogs::Money{};
	group.credit_default_days = 1;
	group.credit_renegotiations = 1;
	bank.deposits = ogs::port_to_money(0.0);
	world.ws.bank_default_days = 1;
	double money_delta = 0.0;
	ogs::bank::phase(world.ws, &money_delta);
	CHECK(group.credit_defaults > 0);
	CHECK(world.ws.reopen_credit_defaults == 1);
	CHECK(group.credit_reopen_outstanding < 1e-9);
	check_all_banks(world, "S12 default no meio do ciclo");
}

TEST_CASE("S12 (R6): reachability do portao de credito no mundo de bolso") {
	SUBCASE("dono grupo: o portao E' alcancado e reabre") {
		ogs::test::PocketWorld world;
		// Caminho: passe 1 nao paga (caixa curto) -> vira candidato ->
		// `industry_try_reopen_credit` (industry_investment.cpp:263) chamado
		// pelo passe 2 (industry_investment.cpp:912) e a reabertura fecha na
		// mesma iteracao (I5).
		const CreditCase c = credit_case(world, 100.0, 0.0, 10, 10.0);
		run_investment(world);
		CHECK(world.ws.reopen_credit_refused.empty());
		CHECK(world.ws.reopen_credit_granted > 0.0);
		CHECK(world.ws.reopen_credit_count == 1);
		CHECK_FALSE(c.mine->mothballed);
		CHECK_FALSE(c.mine->hibernated_by_b2);
		CHECK(world.ws.crisis_reopens == 1);
		check_all_banks(world, "S12 reachability");
	}

	SUBCASE("dono 'state'/'private': `industry_group_id` vazio -> recusa 'dono'") {
		ogs::test::PocketWorld world;
		base(world);
		world.ws.day0_goods = true;
		world.ws.crisis.reopen_cost_per_capacity = 25.0;
		enable_credit_industry(world);
		const int oil = world.product("oil");
		REQUIRE(oil >= 0);
		set_shortage(world, 0, oil, 10.0);
		add_hibernated_mine(world, "STATE_OIL", "state", oil, 10, 10.0,
			2000.0, 0.0);
		// Sem caixa publico o passe 1 nao paga e o portao de credito roda - e
		// recusa, porque so' `national:`/`foreign:` tem grupo tomador
		// (industry_investment.cpp:34). Nenhum emprestimo ao Tesouro.
		world.ws.cities.front().government_budget = ogs::Money{};
		run_investment(world);
		CHECK(refusal_count(world.ws, "dono") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.building("STATE_OIL")->mothballed);
	}
}

// ---------------------------------------------------------------------------
// Â§12.6.3-C (R6) - FUNDING do credito de capacidade: o Tesouro capitaliza o
// banco PUBLICO sob demanda, no gap de capital do pedido (earmark por pedido).
//
// O diagnostico medido (capdiag70, 70 d) e' o cenario destes testes: 68,2% das
// recusas eram `banco_sem_capacidade` (nenhum banco com `capacity() > 0`) e a
// folga que faltava era CAPITAL (liquidez sobrava). Aqui o banco publico
// nasce com equity 0: sem o fundo, o pedido recusa; com o fundo, o gap
// (target x pedido) vira capital e o MESMO pedido e' emitido.
// ---------------------------------------------------------------------------
namespace {

struct FundCase {
	CreditCase c;
	ogs::Bank* bank = nullptr;
};

// Mundo canonico do credito + banco publico SEM capital + Tesouro e PIB
// declarados. `gdp` = PIB anual do modelo (bank_seed); `treasury` = saldo do
// Tesouro da nacao.
FundCase fund_case(ogs::test::PocketWorld& world, double group_cash,
		double treasury, double gdp) {
	FundCase out;
	out.c = credit_case(world, group_cash, 0.0, 10, 10.0);
	ogs::Bank& bank = *out.c.bank;
	bank.capital = ogs::port_to_money(0.0);
	bank.cash = ogs::Money{};
	bank.loans = ogs::port_to_money(0.0);
	bank.arrears = 0.0;
	bank.deposits = ogs::port_to_money(0.0);
	bank.deposits_funding = ogs::port_to_money(0.0);
	bank.bc_borrowing = 0.0;
	bank.capital_ratio_target = 0.10;
	out.bank = &bank;
	ogs::BanksRework cfg = world.ws.banks_rework;
	cfg.capacity_fund = true;
	world.core.set_banks_rework(cfg);
	enable_treasury(world);
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(treasury);
	world.ws.bank_seed.nations["AAA"].model_gdp_annual = gdp;
	world.ws.m0_last = 0.0;
	world.ws.capacity_fund_stock.clear();
	world.ws.capacity_fund_month_cash.clear();
	return out;
}

void set_fund(ogs::test::PocketWorld& world, bool on) {
	ogs::BanksRework cfg = world.ws.banks_rework;
	cfg.capacity_fund = on;
	world.core.set_banks_rework(cfg);
}

// Moeda AAA com BC e estado monetario: a parcela de DIVIDA do fundo vira
// emissao registrada, limitada pela valvula de 1% do M0/dia.
void add_aaa_currency(ogs::test::PocketWorld& world) {
	ogs::Currency currency;
	currency.code = "AAA";
	currency.nations = {"AAA"};
	currency.bank_independence = ogs::central_bank::kIndependenceControlled;
	world.ws.currencies.push_back(currency);
	world.ws.currency_by_code["AAA"] = 0;
	world.ws.nation_currency["AAA"] = 0;
	world.ws.monetary["AAA"] = ogs::MonetaryState();
}

} // namespace

TEST_CASE("S12.6-C (R6): recusa por capital vira capitalizacao sob demanda") {
	SUBCASE("mesmo pedido: banco_sem_capacidade -> capitaliza -> lend passa") {
		ogs::test::PocketWorld world;
		const FundCase f = fund_case(world, 100.0, 1000.0, 1.0e9);
		// OFF: o mundo de hoje. Nenhum banco presente tem folga -> recusa
		// dominante do gate; nada e' capitalizado.
		set_fund(world, false);
		run_investment(world);
		CHECK(refusal_count(world.ws, "banco_sem_capacidade") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(ogs::port_to_double(f.bank->capital) == 0.0);
		CHECK(world.ws.capacity_fund_events == 0);
		CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(1000.0));
		CHECK(f.c.mine->mothballed);

		// ON: o gap EXATO do pedido vira equity do banco publico e o lend
		// segue na mesma chamada.
		set_fund(world, true);
		const double equity0 = ogs::bank::equity(*f.bank);
		const double book0 = ogs::balance::ledger(world.ws,
			world.core.money_total(), world.core.money_total_ticks()).financial_sum();
		const double money0 = world.core.money_total();
		run_investment(world);
		REQUIRE_FALSE(f.c.mine->mothballed);
		REQUIRE(world.ws.reopen_credit_count == 1);
		const double granted = world.ws.reopen_credit_granted;
		REQUIRE(granted > 0.0);
		CHECK(world.ws.capacity_fund_events == 1);
		// Gap = target x pedido - equity = 0,10 x pedido (equity 0). O gap e'
		// um REQUISITO calculado em `double`; a injecao entra na grade de ticks
		// (leva 3), entao a comparacao admite a fracao sub-tick do pedido.
		CHECK(std::abs(world.ws.capacity_fund_allocated - granted * 0.10)
			<= 5.0 / ogs::kMoneyScale);
		CHECK(world.ws.capacity_fund_treasury
			== Approx(world.ws.capacity_fund_allocated));
		CHECK(world.ws.capacity_fund_debt == 0.0);
		// Ramo 1 e' transferencia: nenhuma emissao.
		CHECK(world.ws.emission_today == 0.0);
		CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"])
			== Approx(1000.0 - world.ws.capacity_fund_allocated));
		// I7: equity +alloc, capital +alloc, CAIXA +alloc; loans so' pelo
		// desembolso (o fundo nao cria claim de divida - I11).
		CHECK(ogs::bank::equity(*f.bank)
			== Approx(equity0 + world.ws.capacity_fund_allocated)
				.epsilon(1e-9));
		CHECK(ogs::port_to_double(f.bank->capital) == Approx(world.ws.capacity_fund_allocated));
		CHECK(ogs::port_to_double(f.bank->cash) == Approx(world.ws.capacity_fund_allocated));
		CHECK(ogs::port_to_double(f.bank->loans) == Approx(granted));
		CHECK(ogs::port_to_double(f.c.group->debt) == Approx(granted));
		check_all_banks(world, "S12.6-C transferencia");
		// Earmark: depois do emprestimo a capacidade fica ~0 (nenhum segundo
		// emprestimo entra no mesmo dia com o capital alocado).
		// A capacidade residual e' a fracao sub-tick do gap (a injecao e' o
		// `Money` arredondado): tolerancia de 5 ticks, nao de 1e-6.
		CHECK(std::abs(ogs::bank::capacity(world.ws, *f.bank))
			< 5.0 / ogs::kMoneyScale);
		// I8: dinheiro total muda SO' pelo M1 do emprestimo; o livro fecha.
		CHECK(world.core.money_total() == Approx(money0 + granted));
		CHECK(world.ws.bank_money_today == Approx(granted));
		CHECK(std::abs(ogs::balance::ledger(world.ws,
			world.core.money_total(), world.core.money_total_ticks()).financial_sum() - book0) < 1e-6);
	}
}

TEST_CASE("S12.6-C (R6): tetos do fundo (estoque / mes / dia)") {
	SUBCASE("teto de estoque: 0,25% do PIB -> tesouro_teto, nada mutado") {
		ogs::test::PocketWorld world;
		// PIB 1.000 -> estoque maximo 2,5, abaixo do gap (~25).
		const FundCase f = fund_case(world, 100.0, 1.0e6, 1000.0);
		run_investment(world);
		CHECK(refusal_count(world.ws, "tesouro_teto") == 1);
		CHECK(world.ws.reopen_credit_count == 0);
		CHECK(world.ws.capacity_fund_events == 0);
		CHECK(ogs::port_to_double(f.bank->capital) == 0.0);
		CHECK(world.ws.capacity_fund_stock.empty());
		CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(1.0e6));
		CHECK(f.c.mine->mothballed);
	}

	SUBCASE("sem PIB declarado o teto nao e' verificavel: nao capitaliza") {
		ogs::test::PocketWorld world;
		const FundCase f = fund_case(world, 100.0, 1.0e6, 0.0);
		run_investment(world);
		CHECK(refusal_count(world.ws, "tesouro_teto") == 1);
		CHECK(world.ws.capacity_fund_events == 0);
		CHECK(ogs::port_to_double(f.bank->capital) == 0.0);
	}

	SUBCASE("teto de caixa/mes: so' 10% do disponivel acima do piso") {
		ogs::test::PocketWorld world;
		// Tesouro 100 -> 10 no mes; o gap (~25) nao cabe e a valvula de M0
		// esta zerada -> recusa, sem capital parcial.
		const FundCase f = fund_case(world, 100.0, 100.0, 1.0e9);
		add_aaa_currency(world);
		run_investment(world);
		CHECK(refusal_count(world.ws, "tesouro_teto") == 1);
		CHECK(world.ws.capacity_fund_events == 0);
		CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(100.0));
		CHECK(ogs::port_to_double(f.bank->capital) == 0.0);

		// Com M0 (valvula de 1%/dia) o resto vira divida publica: 10 em caixa
		// + o excedente em titulo/emissao registrada (I10).
		world.ws.cities.front().pop.savings += ogs::port_to_money(1.0e7);  // M0 real das familias
		world.ws.m0_last = world.core.money_total();
		run_investment(world);
		REQUIRE_FALSE(f.c.mine->mothballed);
		const double allocated = world.ws.capacity_fund_allocated;
		REQUIRE(allocated > 0.0);
		CHECK(world.ws.capacity_fund_treasury == Approx(10.0).epsilon(1e-9));
		// D-139 (leva 2): a alocacao e' o REQUISITO em `double`
		// (target x pedido - equity), enquanto o titulo e' `Money` e fecha na
		// grade de ticks. O teste compara o resto arredondado ao tick - a
		// diferenca sub-tick nao e' dinheiro que exista no titulo.
		CHECK(world.ws.capacity_fund_debt
			== Approx(ogs::port_to_double(ogs::port_to_money(
				allocated - 10.0))).epsilon(1e-9));
		CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(90.0));
		CHECK(ogs::port_to_double(world.ws.gov_bonds["AAA"])
			== Approx(world.ws.capacity_fund_debt));
		CHECK(world.ws.emission_today
			== Approx(world.ws.capacity_fund_debt));
		check_all_banks(world, "S12.6-C mes");
	}

	SUBCASE("teto diario de emissao: 1% do M0/dia") {
		ogs::test::PocketWorld world;
		// Tesouro vazio: tudo pela divida; o M0 do mundo de bolso (caixa das
		// familias/grupos/Tesouro) da' 1%/dia bem abaixo do gap (~25).
		const FundCase f = fund_case(world, 100.0, 0.0, 1.0e9);
		add_aaa_currency(world);
		world.ws.m0_last = 0.0;  // base nao declarada: vale o caixa por moeda
		run_investment(world);
		CHECK(refusal_count(world.ws, "tesouro_teto") == 1);
		CHECK(world.ws.capacity_fund_events == 0);
		CHECK(world.ws.emission_today == 0.0);
		CHECK(world.ws.gov_bonds.count("AAA") == 0);
		CHECK(ogs::port_to_double(f.bank->capital) == 0.0);

		// M0 maior: o gap cabe na valvula e o pedido e' emitido com titulo no
		// BC + emissao registrada (nada "aparece" - I10).
		world.ws.cities.front().pop.savings += ogs::port_to_money(1.0e7);  // M0 real das familias
		world.ws.m0_last = world.core.money_total();   // teto 1% >> gap
		const double money0 = world.core.money_total();
		run_investment(world);
		REQUIRE_FALSE(f.c.mine->mothballed);
		const double allocated = world.ws.capacity_fund_allocated;
		REQUIRE(allocated > 0.0);
		CHECK(world.ws.capacity_fund_treasury == 0.0);
		CHECK(world.ws.capacity_fund_debt == Approx(allocated));
		CHECK(ogs::port_to_double(world.ws.gov_bonds["AAA"]) == Approx(allocated));
		CHECK(world.ws.emission_today == Approx(allocated));
		CHECK(ogs::port_to_double(f.bank->capital) == Approx(allocated));
		// Conservacao do dia: dinheiro = emissao + M1 do emprestimo.
		CHECK(world.core.money_total()
			== Approx(money0 + world.ws.emission_today
				+ world.ws.bank_money_today));
		check_all_banks(world, "S12.6-C dia");
	}
}

// B4 (fix conservacao em ticks): o saque do CLAIM e' quantizado a tick, entao
// quem paga com `Group::pay_cash`/`City::firm_pay` so' pode creditar a
// contraparte com o valor EFETIVO devolvido. Antes, `crisis::debit_owner`,
// `crisis::debit_plant_owner` e `b2b_debit_owner` devolviam o valor PEDIDO (nao
// quantizado) e cada lote deixava ate' meio tick em circulacao: a sonda de 2
// dias da branch money/int64 acusava ~151 ticks/dia na camada mundial (4 mil
// lotes). O caso exato: claim de 10 coberto por 1/30 do funding (10 * 1/30 =
// 0,33333...) - 3333 ticks, nao 0,333333...
TEST_CASE("B4: debito do claim devolve o EFETIVO e conserva em ticks") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();
	group.cash = ogs::Money{};                       // paga SO' pelo claim
	group.bank_deposit = ogs::port_to_money(10.0);
	group.deposit_bank_id = bank.id;
	bank.deposits_funding = ogs::port_to_money(30.0);
	bank.cash = ogs::port_to_money(1.0);                        // cobre 1/30 do funding
	ogs::deposit::link(world.ws);
	ogs::PowerPlant plant;
	plant.id = "AAA_PLANT_B4";
	plant.owner_group = group.id;
	plant.city_index = 0;
	world.ws.power_plants.push_back(plant);
	world.core.rebuild_indexes();
	ogs::City& city = world.ws.cities.front();

	const double money_before = world.core.money_total();
	const double paid = ogs::crisis::debit_plant_owner(world.ws, city,
		world.ws.power_plants.back(), 1.0);
	// 10 * 1/30 = 0,3333... -> a carteira de ticks debita 3333 ticks.
	CHECK(paid == Approx(0.3333));
	CHECK(ogs::port_to_money(paid).ticks == 3333);
	// O devolvido e' exatamente o que saiu do dinheiro do mundo.
	CHECK(std::abs(world.core.money_total() - (money_before - paid)) < 1e-9);
	// Quem credita o devolvido fecha a soma exata (sem meio tick).
	city.firm_receive(paid);
	CHECK(std::abs(world.core.money_total() - money_before) < 1e-9);
}

// D-139 (credit/R1b): o caixa do grupo e' `double`, mas o juro pago ao banco
// sai no EFETIVO em ticks (floor). Antes o caixa era debitado em `double` e o
// deposito queimado no arredondamento mais proximo: a diferenca sub-tick
// sobrava no `money_total` a cada servicing. Caso exato: cash meio tick
// ABAIXO do juro -> o pagador paga um tick a menos e fica com a fracao.
TEST_CASE("D-139: grupo com caixa meio tick abaixo do juro paga o floor") {
	ogs::test::PocketWorld world;
	enable_banks(world, true, true);
	world.ws.day = 0;
	world.ws.bank_credit_enabled = true;
	world.ws.crisis.enabled = false;
	ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic).name_status = "no_data";
	ogs::Bank& bank = present(world, ogs::bank::kRolePrivate);
	REQUIRE(!world.ws.groups.empty());
	ogs::Group& group = world.ws.groups.front();

	const double rate = ogs::bank::loan_rate(world.ws, "AAA");
	// B5b: juro quantizado em ticks (carry do claim comecando em 0).
	const double interest = ogs::port_to_double(ogs::MoneyCarry{}.accrue(
		ogs::port_to_money(400.0), rate));
	REQUIRE(interest > 1e-9);
	group.cash = ogs::Money::from_ticks(
		ogs::port_to_money(interest).ticks - 1);  // 1 tick abaixo do juro
	group.debt = ogs::port_to_money(400.0);
	group.credit_arrears = 0.0;
	group.credit_rate_add = 0.0;
	group.credit_default_days = 0;
	group.debt_claims = {claim_to(bank.id, 400.0)};
	group.bank_deposit = ogs::port_to_money(0.0);
	group.deposit_bank_id = bank.id;
	bank.cash = ogs::Money{};
	bank.deposits_funding = ogs::port_to_money(0.0);
	bank.loans = ogs::port_to_money(400.0);
	bank.deposits = ogs::port_to_money(400.0);
	ogs::deposit::link(world.ws);

	// O caixa ANTES da fase e' o pagamento efetivo: o grupo paga tudo o que
	// tem (1 tick abaixo do juro) e termina zerado. Ler `group.cash` DEPOIS da
	// fase mediria o zero, nao o efetivo debitado.
	const ogs::Money paid = group.cash;
	const double money_before = world.core.money_total();
	double money_delta = 0.0;
	const int defaults = ogs::bank::phase(world.ws, &money_delta);

	CHECK(defaults == 0);
	// O juro EFETIVO e' floor(juro - meio tick) = juro - 1 tick.
	REQUIRE(paid.ticks > 0);
	CHECK(paid.ticks == ogs::port_to_money(interest).ticks - 1);
	// `money_delta` e' o MESMO `Money` queimado: exato na grade de ticks.
	CHECK(money_delta == Approx(-ogs::port_to_double(paid)));
	CHECK(std::llround(money_delta * 1e4) == -paid.ticks);
	// O contador do juro recebeu o efetivo; a fracao sub-tick ficou com o
	// pagador (nao virou poeira no total).
	CHECK(bank.interest_income == Approx(ogs::port_to_double(paid)));
	CHECK(group.cash.is_zero());
	// `money_total` cai EXATAMENTE o efetivo pago - sem residuo novo.
	CHECK(std::abs(world.core.money_total()
		- (money_before - ogs::port_to_double(paid))) < 1e-9);
	CHECK(std::llround((money_before - world.core.money_total()) * 1e4)
		== paid.ticks);
}
