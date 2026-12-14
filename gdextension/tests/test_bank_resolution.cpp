// R2c - RESOLUCAO BANCARIA, LEILAO, CHARTER E CASCATA.
// So C++ puro: nenhuma API do Godot. Os valores abaixo sao do fixture de
// bolso e existem para provar as identidades de conservacao, nao para
// calibrar o jogo.
//
// Casos (docs/economy/rework/R2_plano.md 5.4/9):
//   * leilao de carteira: comprador paga caixa, book e claims migram juntos;
//   * bail-in pro rata D_f/D_l conserva e o claim acompanha o passivo;
//   * charter publico com teto: Tesouro paga, austeridade corta limites;
//   * acima do teto: deserto explicito (sem banco presente) e reentrada;
//   * cascata do publico: Tesouro recapitaliza com austeridade;
//   * sem Tesouro: bail-in/fundo e valvula <= 1 % M0/dia (nao `rescue_debt`).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/bank.h"
#include "sim/bank_crisis.h"
#include "sim/central_bank.h"
#include "sim/save_state.h"
#include "sim/state_levers.h"
#include "sim/stock.h"
#include "sim/treasury.h"

#include <algorithm>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

constexpr double kEps = 1e-9;

void enable_banks(ogs::test::PocketWorld& world, bool resolution) {
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	cfg.resolution = resolution;
	world.core.set_banks_rework(cfg);
}

void enable_treasury(ogs::test::PocketWorld& world) {
	world.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
	world.core.set_firms_own_cash(true);
}

ogs::Bank& present(ogs::test::PocketWorld& world, int role) {
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA", role);
	bank.name = "AAA bank";
	bank.name_status = "present";
	return bank;
}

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

ogs::BankLoan claim_to(const std::string& bank_id, double principal) {
	ogs::BankLoan claim;
	claim.bank_id = bank_id;
	claim.principal = ogs::port_to_money(principal);
	return claim;
}

// Um tomador com claim no banco que quebra e caixa para o bail-in de D_l.
ogs::Group& borrower(ogs::test::PocketWorld& world,
		const std::string& bank_id, double debt, double cash) {
	ogs::Group& group = world.ws.groups.front();
	group.state_owned = false;
	group.debt = ogs::port_to_money(debt);
	group.credit_arrears = 0.0;
	group.cash = ogs::port_to_money(cash);
	group.debt_claims.clear();
	group.debt_claims.push_back(claim_to(bank_id, debt));
	return group;
}

void set_charter_cap(ogs::test::PocketWorld& world, double gdp,
		double monthly_revenue) {
	ogs::BankSeedRow row;
	row.model_gdp_annual = gdp;
	world.ws.bank_seed.nations["AAA"] = row;
	for (std::size_t index = 0; index < world.ws.cities.size(); ++index) {
		if (index < world.ws.city_gov.size()) {
			world.ws.city_gov[index].target_revenue_month =
				monthly_revenue;
		}
	}
}

// R2c: um papel (ticker) criado DEPOIS da resolucao. O grupo novo e' o unico
// elegivel do fixture; `stock::seed` aloca a carteira padrao (55 % familias,
// 20 % bancos pela participacao declarada, 15 % grupos, 10 % exterior). A
// carteira tem de fechar 100 % das acoes mesmo com banco liquidado/deserto.
const ogs::StockTicker& new_paper(ogs::test::PocketWorld& world,
		const std::string& id) {
	ogs::Group group;
	group.id = id;
	group.name = id;
	group.origin_nation = "AAA";
	group.sector = "manufacturing";
	group.cash = ogs::port_to_money(100.0);
	group.revenue_total = 1000.0;
	group.profit_total = 100.0;
	world.ws.groups.push_back(group);
	world.core.rebuild_indexes();
	ogs::stock::seed(world.ws);
	return world.ws.stock_tickers.at(id);
}

double bank_slice(const ogs::StockHoldings& holdings) {
	double total = 0.0;
	for (const auto& holder : holdings.banks) {
		total += holder.second;
	}
	return total;
}

} // namespace

TEST_CASE("R2c: leilao paga caixa e leva carteira + claim de divida juntos") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	ogs::Bank& buyer = present(world, ogs::bank::kRoleForeign);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(1000.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.bc_borrowing = 100.0;
	failing.capital = ogs::port_to_money(0.0);
	buyer.cash = ogs::port_to_money(700.0);
	buyer.loans = ogs::port_to_money(0.0);
	buyer.arrears = 0.0;
	ogs::Group& group = borrower(world, failing.id, 1000.0, 400.0);
	const double money_before = world.core.money_total();

	const double gap = ogs::bank_crisis::resolve(world.ws, failing.id);
	CHECK(gap == Approx(100.0));
	// 1000 de book com desagio de 30 % = 700 pagos em caixa.
	CHECK(ogs::port_to_double(buyer.cash) == Approx(0.0));
	CHECK(ogs::port_to_double(buyer.loans) == Approx(1000.0));
	CHECK(ogs::port_to_double(failing.loans) == Approx(0.0));
	CHECK(ogs::port_to_double(failing.cash) == Approx(700.0));
	// O claim de divida acompanha a carteira (nada orfao).
	REQUIRE(group.debt_claims.size() == 1);
	CHECK(group.debt_claims.front().bank_id == buyer.id);
	CHECK(ogs::port_to_double(group.debt_claims.front().principal) == Approx(1000.0));
	CHECK(claims_to(world.ws, failing.id) == Approx(0.0));
	// Bail-in de D_l: 0,4 x 1000 = 400, limitado ao caixa do tomador.
	CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	CHECK(ogs::port_to_double(failing.deposits) == Approx(600.0));
	CHECK(failing.bailin_cut == Approx(400.0));
	// O banco sobrevive recapitalizado: caixa 700 cobre 600 + 100 de BC.
	CHECK(failing.resolved);
	CHECK(failing.resolution == "auction+bailin");
	CHECK(world.core.money_total()
		== Approx(money_before - 400.0).epsilon(1e-9));
}

TEST_CASE("R2c: bail-in pro rata D_f/D_l e deserto preservam o passivo") {
	ogs::test::PocketWorld world(false);
	enable_banks(world, true);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);          // D_l
	failing.deposits_funding = ogs::port_to_money(1000.0);  // D_f
	failing.capital = ogs::port_to_money(0.0);
	ogs::City& city = world.ws.cities.front();
	city.bank_accounts.clear();
	ogs::City::BankAccount account;
	account.bank_id = failing.id;
	account.firm = ogs::port_to_money(1000.0);
	city.bank_accounts.push_back(account);
	ogs::Group& group = borrower(world, failing.id, 1000.0, 400.0);
	// Sem teto de charter: o residual vira deserto.
	set_charter_cap(world, 0.0, 0.0);
	const double money_before = world.core.money_total();

	ogs::bank_crisis::resolve(world.ws, failing.id);
	// Alvo nao segurado = 0,4 x 2000 = 800, metade em cada tipo.
	CHECK(failing.bailin_cut == Approx(800.0));
	CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	CHECK(ogs::port_to_double(failing.deposits) == Approx(600.0));
	CHECK(ogs::port_to_double(failing.deposits_funding) == Approx(0.0));
	CHECK(claims_to(world.ws, failing.id) == Approx(0.0));
	// Deserto: o papel nao esta mais presente, mas o passivo nao pago fica
	// declarado na casca (zerar D_l sem cobrar caixa quebraria o invariante).
	CHECK(failing.name_status == "none");
	CHECK(failing.charter == "none");
	CHECK(failing.resolution.find("desert") != std::string::npos);
	CHECK(world.core.money_total()
		== Approx(money_before - 400.0).epsilon(1e-9));
}

TEST_CASE("R2c: charter publico com teto paga o Tesouro e corta orcamentos") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	enable_treasury(world);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.deposits_funding = ogs::port_to_money(0.0);
	failing.capital = ogs::port_to_money(0.0);
	ogs::Group& group = borrower(world, failing.id, 1000.0, 400.0);
	// Teto folgado: 0,5 % de um PIB grande.
	set_charter_cap(world, 1000000000.0, 0.0);
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(1000.0);
	double budget_before = 0.0;
	for (std::size_t index = 0; index < world.ws.cities.size(); ++index) {
		world.ws.cities[index].regional_budget_limit_month = 1000.0;
		budget_before += 1000.0;
	}
	const double money_before = world.core.money_total();

	ogs::bank_crisis::resolve(world.ws, failing.id);
	// Bail-in 400 -> sobram 600; o Tesouro paga 600 dentro do teto.
	CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(400.0).epsilon(1e-9));
	CHECK(failing.absorbed_into
		== ogs::bank::bank_id("AAA", ogs::bank::kRolePublic));
	CHECK(failing.name_status == "none");
	const ogs::Bank* pub = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	REQUIRE(pub != nullptr);
	CHECK(pub->name_status == "present");
	CHECK(pub->charter == "chartered_in_crisis");
	CHECK(ogs::port_to_double(pub->deposits) == Approx(600.0));
	CHECK(ogs::port_to_double(pub->cash) == Approx(600.0));
	CHECK(ogs::port_to_double(pub->capital) == Approx(600.0));
	// Austeridade: os limites regionais caem pro rata no valor pago.
	double budget_after = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		budget_after += city.regional_budget_limit_month;
	}
	CHECK(budget_after == Approx(budget_before - 600.0).epsilon(1e-9));
	CHECK(world.core.money_total()
		== Approx(money_before - 400.0).epsilon(1e-9));
}

TEST_CASE("R2c: austeridade e' limite, nao despesa; reconcile nao cobra o corte") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	enable_treasury(world);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.deposits_funding = ogs::port_to_money(0.0);
	failing.capital = ogs::port_to_money(0.0);
	borrower(world, failing.id, 1000.0, 400.0);
	set_charter_cap(world, 1000000000.0, 0.0);
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(1000.0);
	// Contadores e aberturas do intervalo coerentes: 600 de servicos + 400
	// de obras por cidade (limite 1.000). O resgate de 600 corta 30 %. A
	// fixture de bolso nao monta a camada urbana; o teste a cria como o load.
	world.ws.city_gov.resize(world.ws.cities.size());
	for (std::size_t index = 0; index < world.ws.cities.size(); ++index) {
		ogs::City& city = world.ws.cities[index];
		city.regional_budget_limit_month = 1000.0;
		city.government_budget = ogs::port_to_money(600.0);
		city.regional_budget_open_services = 600.0;
		city.regional_budget_open_works = 400.0;
		world.ws.city_gov[index].cash = ogs::port_to_money(400.0);
	}
	const double money_before = world.core.money_total();

	ogs::bank_crisis::resolve(world.ws, failing.id);
	// Tesouro paga o charter (600) e a austeridade corta 30 % dos limites.
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(400.0).epsilon(1e-9));
	for (const ogs::City& city : world.ws.cities) {
		CHECK(city.regional_budget_limit_month == Approx(700.0));
		CHECK(ogs::port_to_double(city.government_budget) == Approx(420.0));
		// A abertura acompanha o corte: o reconcile nao ve' despesa.
		CHECK(city.regional_budget_open_services == Approx(420.0));
		CHECK(city.regional_budget_open_works == Approx(280.0));
	}
	for (const ogs::CityGov& gov : world.ws.city_gov) {
		CHECK(ogs::port_to_double(gov.cash) == Approx(280.0));
	}
	// O corte do limite nao e' gasto: reconcile do intervalo cobra zero e o
	// Tesouro nao paga duas vezes o resgate.
	CHECK(ogs::treasury::reconcile(world.ws) == Approx(0.0));
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(400.0).epsilon(1e-9));
	CHECK(world.core.money_total()
		== Approx(money_before - 400.0).epsilon(1e-9));
}

TEST_CASE("R2c: custo acima do teto = deserto; charter reabre o banco") {
	ogs::test::PocketWorld world(false);
	enable_banks(world, true);
	enable_treasury(world);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.deposits_funding = ogs::port_to_money(0.0);
	failing.capital = ogs::port_to_money(0.0);
	borrower(world, failing.id, 1000.0, 400.0);
	// Teto minusculo: 0,5 % de 1000 = 5, muito abaixo dos 600 necessarios.
	set_charter_cap(world, 1000.0, 0.0);
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(10000.0);

	ogs::bank_crisis::resolve(world.ws, failing.id);
	CHECK(failing.name_status == "none");
	CHECK(failing.resolution.find("desert") != std::string::npos);
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(10000.0));
	// Nenhum banco presente na nacao = deserto explicito (derivado).
	bool any_present = false;
	for (const auto& row : world.ws.banks) {
		if (row.second.nation == "AAA"
				&& row.second.name_status == "present"
				&& row.second.absorbed_into.empty()) {
			any_present = true;
		}
	}
	CHECK_FALSE(any_present);

	// Reentrada pela alavanca de charter (A3/state_levers): cria o publico
	// pagando do Tesouro e o papel volta a estar presente.
	const ogs::TreasuryBankResult opened =
		ogs::action_charter_public_bank_from_treasury(world.ws, "AAA", 100.0);
	CHECK(opened.created);
	CHECK(opened.error.empty());
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(9900.0).epsilon(1e-9));
	const ogs::Bank* pub = ogs::bank::find(world.ws, "AAA",
		ogs::bank::kRolePublic);
	REQUIRE(pub != nullptr);
	CHECK(pub->name_status == "present");
	CHECK(pub->charter == "chartered_by_lever");
	CHECK(ogs::port_to_double(pub->cash) == Approx(100.0).epsilon(1e-9));
	// Sem saldo a alavanca falha limpa: nada e movido.
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(0.0);
	const ogs::TreasuryBankResult refused =
		ogs::action_charter_public_bank_from_treasury(world.ws, "AAA", 50.0);
	CHECK_FALSE(refused.created);
	CHECK(refused.error == "saldo insuficiente do Tesouro");
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(0.0));
}

TEST_CASE("R2c: cascata do publico recapitaliza pelo Tesouro com austeridade") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	enable_treasury(world);
	ogs::Bank& failing = present(world, ogs::bank::kRolePublic);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.capital = ogs::port_to_money(0.0);
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(1000.0);
	double budget_before = 0.0;
	for (std::size_t index = 0; index < world.ws.cities.size(); ++index) {
		world.ws.cities[index].regional_budget_limit_month = 1000.0;
		budget_before += 1000.0;
	}
	const double money_before = world.core.money_total();

	const double gap = ogs::bank_crisis::resolve(world.ws, failing.id);
	CHECK(gap == Approx(1000.0));
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"]) == Approx(0.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(failing.cash) == Approx(1000.0));
	CHECK(ogs::port_to_double(failing.capital) == Approx(1000.0));
	CHECK(ogs::port_to_double(failing.deposits) == Approx(1000.0));
	CHECK(failing.treasury_rescue == Approx(1000.0));
	CHECK(failing.resolution == "treasury");
	// Nao houve bail-in: o Tesouro cobriu o rombo antes do deposito.
	CHECK(failing.bailin_cut == Approx(0.0));
	// Austeridade: corta pro rata o valor pago (1000 dos 2000 de limite).
	double budget_after = 0.0;
	for (const ogs::City& city : world.ws.cities) {
		budget_after += city.regional_budget_limit_month;
	}
	CHECK(budget_after == Approx(budget_before - gap).epsilon(1e-9));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("R2c: sem Tesouro a valvula emite <= 1 % do M0/dia") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	enable_treasury(world);
	ogs::Bank& failing = present(world, ogs::bank::kRolePublic);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.capital = ogs::port_to_money(0.0);
	borrower(world, failing.id, 1000.0, 400.0);
	// Tesouro vazio: a cascata cai no bail-in/fundo/valvula.
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(0.0);
	// Fundo cobre 590; sobram 10 depois do bail-in de 400.
	world.ws.deposit_insurance["AAA"].fund = ogs::port_to_money(590.0);
	// Moeda controlada com M0 real de 5.000 -> teto de 50 no dia.
	ogs::Currency currency;
	currency.code = "AAA";
	currency.nations = {"AAA"};
	currency.bank_independence = ogs::central_bank::kIndependenceControlled;
	world.ws.currencies.push_back(currency);
	world.ws.currency_by_code["AAA"] = 0;
	// O indice nacao->moeda e' derivado no rebuild_indexes; o teste insere a
	// moeda DEPOIS do PocketWorld, entao alimenta o mapa como o load faz.
	world.ws.nation_currency["AAA"] = 0;
	world.ws.monetary["AAA"] = ogs::MonetaryState();
	ogs::City& city = world.ws.cities.front();
	city.firm_sub = ogs::port_to_money(5000.0);
	city.firm_cash = ogs::port_to_money(5000.0);
	city.private_cash = ogs::port_to_money(5000.0);
	const double m0 = world.core.m0_total();
	REQUIRE(m0 > 0.0);

	ogs::bank_crisis::resolve(world.ws, failing.id, "equity_negative", m0);
	// Bail-in 400 (D_l) + fundo 590 + valvula 10.
	CHECK(failing.bailin_cut == Approx(400.0));
	CHECK(failing.insured_payout == Approx(590.0));
	CHECK(ogs::port_to_double(world.ws.deposit_insurance["AAA"].fund)
		== Approx(0.0));
	const ogs::MonetaryState& state = world.ws.monetary.at("AAA");
	CHECK(state.emission == Approx(10.0));
	CHECK(state.emission <= 0.01 * m0 + 1e-9);
	CHECK(ogs::port_to_double(world.ws.gov_bonds["AAA"]) == Approx(10.0));
	CHECK(ogs::port_to_double(failing.cash) == Approx(600.0));
	CHECK(ogs::port_to_double(failing.deposits) == Approx(600.0));
	CHECK(failing.resolution == "bailin+insurance+valve");
}

TEST_CASE("R2c: liquidacao cancela a participacao e renormaliza; papel novo fecha 100%") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& fgn = present(world, ogs::bank::kRoleForeign);
	// Tres papeis presentes: 0,45 publico / 0,40 privado / 0,15 estrangeiro.
	REQUIRE(world.ws.banks.size() == 3);
	CHECK(pub.share == Approx(0.45));
	CHECK(failing.share == Approx(0.40));
	CHECK(fgn.share == Approx(0.15));
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.deposits_funding = ogs::port_to_money(0.0);
	failing.capital = ogs::port_to_money(0.0);
	ogs::Group& group = borrower(world, failing.id, 1000.0, 400.0);
	// Sem teto de charter (fixture sem PIB): o residual cai na liquidacao.
	set_charter_cap(world, 0.0, 0.0);
	const double money_before = world.core.money_total();

	ogs::bank_crisis::resolve(world.ws, failing.id);
	// O dono do papel perde: a participacao sai do bolo e os bancos que
	// sobraram fecham 1 (0,45 e 0,15 -> 0,75 e 0,25).
	CHECK(failing.name_status == "none");
	CHECK(failing.share == Approx(0.0));
	CHECK(failing.resolution.find("liquidation") != std::string::npos);
	CHECK(pub.share == Approx(0.75));
	CHECK(fgn.share == Approx(0.25));
	CHECK(pub.share + fgn.share == Approx(1.0).epsilon(1e-12));
	// Bail-in de D_l: 0,4 x 1000 = 400, limitado ao caixa do tomador.
	CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	CHECK(world.core.money_total()
		== Approx(money_before - 400.0).epsilon(1e-9));

	// Papel criado DEPOIS da liquidacao: a fatia bancaria e' 20 % das acoes e
	// a carteira fecha bit a bit com as acoes emitidas (nada de 8 % orfao).
	const ogs::StockTicker& ticker = new_paper(world, "G-NEW-liquidation");
	CHECK(ticker.holdings.banks.count(failing.id) == 0);
	CHECK(bank_slice(ticker.holdings)
		== Approx(ticker.shares * 0.20).epsilon(1e-12));
	CHECK(ticker.holdings.total()
		== Approx(ticker.shares).epsilon(1e-12));
}

TEST_CASE("R2c: deserto nao deixa papel novo com acoes orfas") {
	ogs::test::PocketWorld world(false);
	enable_banks(world, true);
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::Money{};
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(1000.0);
	failing.deposits_funding = ogs::port_to_money(0.0);
	failing.capital = ogs::port_to_money(0.0);
	borrower(world, failing.id, 1000.0, 400.0);
	set_charter_cap(world, 0.0, 0.0);

	ogs::bank_crisis::resolve(world.ws, failing.id);
	REQUIRE(failing.name_status == "none");
	CHECK(failing.share == Approx(0.0));
	// Nacao sem banco presente: os 20 % da fatia bancaria vao para as
	// familias, como quando a nacao nao tem papel nenhum.
	const ogs::StockTicker& ticker = new_paper(world, "G-NEW-desert");
	CHECK(ticker.holdings.banks.empty());
	CHECK(ticker.holdings.total()
		== Approx(ticker.shares).epsilon(1e-12));
}

TEST_CASE("QA R2c: liquidacao do publico com privado+estrangeiro preserva a soma") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	ogs::Bank& pri = present(world, ogs::bank::kRolePrivate);
	ogs::Bank& fgn = present(world, ogs::bank::kRoleForeign);
	pub.cash = ogs::Money{};
	pub.loans = ogs::port_to_money(0.0);
	pub.arrears = 0.0;
	pub.deposits = ogs::port_to_money(1000.0);
	pub.deposits_funding = ogs::port_to_money(0.0);
	pub.capital = ogs::port_to_money(0.0);
	borrower(world, pub.id, 1000.0, 400.0);
	set_charter_cap(world, 0.0, 0.0);
	for (ogs::City& city : world.ws.cities) {
		city.government_budget = ogs::port_to_money(0.0);
	}
	const double m0 = world.core.m0_total();
	ogs::bank_crisis::resolve(world.ws, pub.id, "equity_negative", m0);
	CHECK(pub.name_status == "none");
	CHECK(pub.share == Approx(0.0));
	// Par privado+estrangeiro: pesos declarados 0,40/0,15 normalizados.
	CHECK(pri.share + fgn.share == Approx(1.0).epsilon(1e-12));
	CHECK(pri.share == Approx(0.40 / 0.55).epsilon(1e-12));
	CHECK(fgn.share == Approx(0.15 / 0.55).epsilon(1e-12));

	// Segunda liquidacao seguida: so o estrangeiro fica e fecha 100 %.
	pri.cash = ogs::Money{};
	pri.loans = ogs::port_to_money(0.0);
	pri.arrears = 0.0;
	pri.deposits = ogs::port_to_money(1000.0);
	pri.deposits_funding = ogs::port_to_money(0.0);
	pri.capital = ogs::port_to_money(0.0);
	borrower(world, pri.id, 1000.0, 400.0);
	ogs::bank_crisis::resolve(world.ws, pri.id, "equity_negative", m0);
	CHECK(pri.name_status == "none");
	CHECK(pri.share == Approx(0.0));
	CHECK(fgn.share == Approx(1.0).epsilon(1e-12));
}

TEST_CASE("QA R2c: liquidacao paga funding com pro rata de snapshot") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	// Sem bail-in: o corte nao segurado e' zero, o teste isola o pagamento
	// do funding na liquidacao.
	world.ws.bank_crisis.insured_share = 1.0;
	ogs::Bank& failing = present(world, ogs::bank::kRolePrivate);
	failing.cash = ogs::port_to_money(150.0);              // 50 % de D_f
	failing.loans = ogs::port_to_money(0.0);
	failing.arrears = 0.0;
	failing.deposits = ogs::port_to_money(0.0);            // D_l = 0
	failing.deposits_funding = ogs::port_to_money(300.0);  // D_f = 300
	failing.capital = ogs::port_to_money(0.0);
	ogs::City& city = world.ws.cities.front();
	city.bank_accounts.clear();
	ogs::City::BankAccount account;
	account.bank_id = failing.id;
	account.firm = ogs::port_to_money(100.0);
	city.bank_accounts.push_back(account);
	ogs::Group& group = world.ws.groups.front();
	group.deposit_bank_id = failing.id;
	group.bank_deposit = ogs::port_to_money(200.0);
	group.cash = ogs::Money{};
	set_charter_cap(world, 0.0, 0.0);
	const double city_before = ogs::port_to_double(city.private_cash);
	const double money_before = world.core.money_total();

	ogs::bank_crisis::resolve(world.ws, failing.id);
	// Razao fixa 150/300 = 0,50: cidade recebe 50, grupo recebe 100.
	CHECK(ogs::port_to_double(city.private_cash) - city_before == Approx(50.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(group.cash) == Approx(100.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(city.bank_accounts.front().firm) == Approx(0.0));
	CHECK(ogs::port_to_double(group.bank_deposit) == Approx(0.0));
	CHECK(ogs::port_to_double(failing.deposits_funding) == Approx(0.0));
	CHECK(ogs::port_to_double(failing.cash) == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("QA R2c: evento de resolucao sobrevive ao round-trip do save") {
	ogs::test::PocketWorld source;
	source.ws.bank_crisis_events.clear();
	ogs::BankCrisisEvent event;
	event.day = 77;
	event.bank = "AAA/private";
	event.nation = "AAA";
	event.kind = "resolution";
	event.cause = "equity_negative";
	event.gap = 1234.5;
	event.cost_shareholders = 10.0;
	event.cost_depositors = 20.0;
	event.cost_fund = 30.0;
	event.cost_treasury = 40.0;
	event.cost_takeover = 50.0;
	event.capital_flight = 60.0;
	event.lolr = 70.0;
	event.emission = 80.0;
	event.buyer = "BBB/private";
	event.auction_book = 900.0;
	event.auction_price = 630.0;
	event.charter_cost = 110.0;
	event.charter_cap = 120.0;
	event.austerity = 130.0;
	event.desert = true;
	event.recapitalized = true;
	source.ws.bank_crisis_events.push_back(event);
	source.ws.bank_crisis_events_total = 5;

	const ogs::save::Value saved = ogs::save::to_value(source.ws,
		source.core);
	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.bank_crisis_events.size() == 1);
	const ogs::BankCrisisEvent& loaded = target.ws.bank_crisis_events.front();
	CHECK(loaded.day == 77);
	CHECK(loaded.bank == "AAA/private");
	CHECK(loaded.nation == "AAA");
	CHECK(loaded.kind == "resolution");
	CHECK(loaded.cause == "equity_negative");
	CHECK(loaded.gap == Approx(1234.5));
	CHECK(loaded.cost_shareholders == Approx(10.0));
	CHECK(loaded.cost_depositors == Approx(20.0));
	CHECK(loaded.cost_fund == Approx(30.0));
	CHECK(loaded.cost_treasury == Approx(40.0));
	CHECK(loaded.cost_takeover == Approx(50.0));
	CHECK(loaded.capital_flight == Approx(60.0));
	CHECK(loaded.lolr == Approx(70.0));
	CHECK(loaded.emission == Approx(80.0));
	CHECK(loaded.buyer == "BBB/private");
	CHECK(loaded.auction_book == Approx(900.0));
	CHECK(loaded.auction_price == Approx(630.0));
	CHECK(loaded.charter_cost == Approx(110.0));
	CHECK(loaded.charter_cap == Approx(120.0));
	CHECK(loaded.austerity == Approx(130.0));
	CHECK(loaded.desert);
	CHECK(loaded.recapitalized);
	CHECK(target.ws.bank_crisis_events_total == 5);
}

TEST_CASE("QA R2c: juro da safra nao credita casca liquidada") {
	ogs::test::PocketWorld world;
	enable_banks(world, true);
	ogs::Bank& dead = present(world, ogs::bank::kRolePrivate);
	dead.name_status = "none";
	dead.resolved = true;
	dead.cash = ogs::Money{};
	// O publico tambem e' casca: nenhum papel ativo em AAA.
	ogs::Bank& pub = present(world, ogs::bank::kRolePublic);
	pub.name_status = "none";
	pub.resolved = true;
	pub.cash = ogs::port_to_money(7.0);
	const double before = ogs::port_to_double(pub.cash);
	const ogs::Money rejected = ogs::bank::receive_harvest_interest(
		world.ws, "AAA", ogs::port_to_money(100.0), dead.id);
	CHECK(rejected.ticks == 0);
	CHECK(ogs::port_to_double(pub.cash) == Approx(before));
	CHECK(ogs::port_to_double(dead.cash) == Approx(0.0));
	// B7: com credor ativo o juro e' o MESMO `Money` quantizado (ticks), sem
	// segunda conversao no caminho; caixa e acumulador recebem o efetivo.
	ogs::test::PocketWorld live;
	enable_banks(live, true);
	ogs::Bank& receiver = present(live, ogs::bank::kRolePublic);
	const double receiver_cash = ogs::port_to_double(receiver.cash);
	const ogs::Money credited = ogs::bank::receive_harvest_interest(
		live.ws, "AAA", ogs::port_to_money(100.0), receiver.id);
	CHECK(credited.ticks == 1000000);
	CHECK(receiver.harvest_interest.ticks == 1000000);
	CHECK(ogs::port_to_double(receiver.cash) == Approx(receiver_cash + 100.0));
}
