// D-126: sobrevivencia em crise. Porte dos casos da bateria Godot
// (tools/d126_crisis_test.gd) para o mundo de bolso, sem godot-cpp:
// demissao/rescisao, credito de giro, renegociacao bancaria, leilao e
// hibernacao de usina pela necessidade de pico x reserva.
//
// Nenhum numero aqui e dado de simulacao: o fixture e o mundo de bolso e o
// estado extra (caixa do grupo, usinas) e montado no teste, como o save de
// stress da bateria Godot.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/bank.h"
#include "sim/balance.h"
#include "sim/crisis.h"
#include "sim/deposit.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <string>

using doctest::Approx;

namespace {

ogs::Group& group_by_id(ogs::test::PocketWorld& world, const std::string& id) {
	for (ogs::Group& group : world.ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("pocket_world: grupo ausente: " + id);
}

ogs::City& city_by_id(ogs::test::PocketWorld& world, const std::string& id) {
	for (ogs::City& city : world.ws.cities) {
		if (city.id == id) {
			return city;
		}
	}
	throw std::runtime_error("pocket_world: cidade ausente: " + id);
}

ogs::Bank& public_bank(ogs::test::PocketWorld& world) {
	return ogs::bank::ensure(world.ws, "AAA", ogs::bank::kRolePublic);
}

// Usina de teste: nao existe no fixture; o estado vem daqui (test state).
void add_plant(ogs::test::PocketWorld& world, const std::string& id,
		int fuel, double mw, double opex_per_mwh, const std::string& owner) {
	ogs::PowerPlant plant;
	plant.id = id;
	plant.city_index = 0;  // AGRA
	plant.fuel = fuel;
	plant.mw = mw;
	plant.owner_group = owner;
	plant.owner_nation = "AAA";
	plant.capex = 1000.0;
	plant.opex_per_mwh = opex_per_mwh;
	plant.jobs = 10.0;
	plant.wage = 10.0;
	plant.day_avail_mw = mw;
	plant.production_efficiency = 1.0;
	plant.loss_days = 55;  // acima de mothball_days (50)
	world.ws.power_plants.push_back(plant);
}

// Rede AAA com demanda medida e CF declarado (ausencia declarada nao hiberna).
void seed_grid(ogs::test::PocketWorld& world, double demand_mwh) {
	if (world.ws.power_cities.size() < world.ws.cities.size()) {
		world.ws.power_cities.resize(world.ws.cities.size());
	}
	ogs::PowerGridState& grid = world.ws.power_grids["AAA"];
	grid.nation = "AAA";
	grid.exists = true;
	grid.demand_mwh = demand_mwh;
	grid.price = 0.0;
	world.ws.crisis.power_reserve_margin = 0.15;
	world.ws.power_params.cf[ogs::POWER_COAL] = 1.0;
	world.ws.power_params.cf[ogs::POWER_OIL] = 1.0;
}

} // namespace

TEST_CASE("D-126: rescisao reduz caixa e trabalhadores com conservacao") {
	ogs::test::PocketWorld world;
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::Group& owner = group_by_id(world, "AAA_WOOD");
	ogs::City& portus = city_by_id(world, "PORTUS");

	// Estado de teste: caixa do dono suficiente e trabalhadores preenchidos
	// (o fixture nasce sem operacao, como o mundo inicial).
	owner.cash = ogs::port_to_money(100000.0);
	mill->workers = mill->jobs;
	REQUIRE(mill->jobs > 1.0);
	REQUIRE(mill->wage > 0.0);

	const double jobs_before = mill->jobs;
	const double cash_before = ogs::port_to_double(owner.cash);
	const double savings_before = ogs::port_to_double(portus.pop.savings);
	const double money_before = world.core.money_total();

	std::string error;
	const bool ok = ogs::crisis::layoff(world.ws, world.core, "PORTUS",
		"PORTUS_SAWMILL", 0.5, &error);
	CHECK_MESSAGE(ok, error);

	const double per_job = mill->wage * world.ws.crisis.severance_days;
	const double cut = jobs_before * 0.5;
	// B9: a rescisao e' quantizada UMA vez; o dono paga exatamente esse
	// valor e as familias recebem o mesmo `Money`.
	const double paid = ogs::port_to_double(
		ogs::port_to_money(cut * per_job));

	CHECK(mill->jobs == Approx(jobs_before - cut));
	CHECK(mill->workers == Approx(mill->jobs));
	CHECK(mill->last_layoff_day == world.ws.day);
	CHECK(ogs::port_to_double(owner.cash) == Approx(cash_before - paid));
	// A rescisao vai as familias: nenhum dinheiro e criado nem destruido.
	CHECK(ogs::port_to_double(portus.pop.savings) == Approx(savings_before + paid));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.ws.crisis_layoffs == 1);
	CHECK(world.ws.crisis_jobs_cut == Approx(cut));
	CHECK(ogs::port_to_double(world.ws.crisis_severance_paid) == Approx(paid));
}

TEST_CASE("D-126: credito de giro so com banco existente") {
	SUBCASE("com banco publico o credito entra no caixa e vira divida") {
		ogs::test::PocketWorld world;
		ogs::City& agra = city_by_id(world, "AGRA");
		agra.firm_cash = ogs::port_to_money(10000.0);
		ogs::Bank& bank = public_bank(world);
		const double money_before = world.core.money_total();

		std::string error;
		const bool ok = ogs::crisis::borrow_working_capital(world.ws,
			world.core, "AGRA", 500.0, &error);
		CHECK_MESSAGE(ok, error);

		CHECK(agra.firm_debt == ogs::port_to_money(500.0));
		CHECK(ogs::port_to_double(agra.firm_cash) == Approx(10500.0));
		CHECK(ogs::port_to_double(bank.loans) == Approx(500.0));
		CHECK(ogs::port_to_double(bank.deposits) == Approx(500.0));
		// Dinheiro bancario: o total sobe exatamente o concedido (M1).
		CHECK(world.core.money_total() == Approx(money_before + 500.0));
	}

	SUBCASE("sem banco na nacao nao ha credito (nunca se cria banco)") {
		ogs::test::PocketWorld world;
		ogs::City& agra = city_by_id(world, "AGRA");
		agra.firm_cash = ogs::port_to_money(10000.0);
		world.ws.banks.clear();  // nacao sem banco publico
		const double money_before = world.core.money_total();

		std::string error;
		const bool ok = ogs::crisis::borrow_working_capital(world.ws,
			world.core, "AGRA", 500.0, &error);
		CHECK_FALSE(ok);
		CHECK(error.find("banco") != std::string::npos);
		CHECK(agra.firm_debt == ogs::Money{});
		CHECK(ogs::port_to_double(agra.firm_cash) == Approx(10000.0));
		CHECK(world.ws.banks.empty());
		CHECK(ogs::port_to_double(world.ws.crisis_loans) == Approx(0.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}
}

TEST_CASE("D-126: renegociacao cobra a multa uma vez e capitaliza o resto") {
	ogs::test::PocketWorld world;
	ogs::Group group;
	group.id = "AAA_RENEG";
	group.name = group.id;
	group.origin_nation = "AAA";
	group.state_owned = true;  // credor declarado: banco publico
	group.debt = ogs::port_to_money(100000.0);
	group.cash = ogs::Money{};  // multa nao cabe no caixa: capitaliza
	group.credit_rate_add = world.ws.crisis.credit_rate_add;
	group.credit_arrears_days = world.ws.crisis.credit_renegotiation_days;
	world.ws.groups.push_back(group);
	world.core.rebuild_indexes();

	ogs::Bank& bank = public_bank(world);
	bank.loans = ogs::port_to_money(100000.0);
	bank.cash = ogs::Money{};
	bank.deposits = ogs::port_to_money(0.0);
	bank.arrears = 0.0;

	const double rate = ogs::bank::loan_rate(world.ws, "AAA")
		+ world.ws.crisis.credit_rate_add;
	const double interest = 100000.0 * rate / ogs::bank::kDaysPerYear;
	const double fee = world.ws.crisis.credit_penalty * (100000.0 + interest);
	const double money_before = world.core.money_total();

	double delta = 123.0;
	CHECK(ogs::bank::phase(world.ws, &delta) == 0);

	ogs::Group& after = group_by_id(world, "AAA_RENEG");
	CHECK(after.credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(after.debt) == Approx(100000.0 + interest + fee));
	CHECK(after.credit_renegotiations == 1);
	CHECK(after.credit_rate_add
		== Approx(world.ws.crisis.credit_rate_add));
	CHECK(world.ws.crisis_renegotiations == 1);
	CHECK(ogs::port_to_double(world.ws.crisis_penalty_paid)
		== Approx(ogs::port_to_double(ogs::port_to_money(fee))));
	// A capitalizacao cresce divida e ativo do banco juntos; nenhum dinheiro
	// e criado nem destruido (o fluxo bancario do dia fica em zero).
	CHECK(ogs::port_to_double(bank.loans) == Approx(100000.0 + interest + fee));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(delta == Approx(0.0));

	// Dias seguintes: a multa NAO e aplicada de novo (premio unico).
	const double debt_after_renegotiation = ogs::port_to_double(after.debt);
	ogs::bank::phase(world.ws, nullptr);
	ogs::bank::phase(world.ws, nullptr);
	const double debt_later = ogs::port_to_double(after.debt);
	CHECK(world.ws.crisis_renegotiations == 1);
	CHECK(after.credit_rate_add
		== Approx(world.ws.crisis.credit_rate_add));
	CHECK(debt_later - debt_after_renegotiation
		<= debt_after_renegotiation * rate / ogs::bank::kDaysPerYear * 2.0
			+ 1e-6);
}

TEST_CASE("D-126: leilao transfere o predio com conservacao") {
	ogs::test::PocketWorld world;
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");
	// Comprador de teste: sem caixa no fixture, o predio iria a falencia.
	buyer.cash = ogs::port_to_money(20000.0);
	const double seller_cash = ogs::port_to_double(seller.cash);
	const double money_before = world.core.money_total();
	// B9: o preco do leilao e' quantizado uma vez (ticks) e e' esse valor que
	// o comprador paga, o vendedor recebe e o acumulador registra.
	const double price = ogs::port_to_double(ogs::port_to_money(10000.0
		* (1.0 - world.ws.crisis.auction_discount)));

	std::string error;
	const bool ok = ogs::crisis::auction(world.ws, world.core, "PORTUS",
		"PORTUS_SAWMILL", &error);
	CHECK_MESSAGE(ok, error);

	// O predio NAO e apagado: muda de dono com o desconto do leilao.
	ogs::Building* after = world.building("PORTUS_SAWMILL");
	REQUIRE(after != nullptr);
	CHECK(after->owner == "national:AAA_FUEL");
	CHECK_FALSE(after->bankrupt);
	CHECK(after->local_share == Approx(0.0));
	CHECK(ogs::port_to_double(buyer.cash) == Approx(20000.0 - price));
	CHECK(ogs::port_to_double(seller.cash) == Approx(seller_cash + price));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.ws.crisis_auctions == 1);
	CHECK(ogs::port_to_double(world.ws.crisis_auction_value) == Approx(price));
}

// R2b1 (caso exato do 365 d ON): o comprador do leilao e' autorizado por
// `liquid_cash()` (caixa + deposito sacavel) e pagava so' com `cash`, deixando
// o caixa negativo (G-AUS-mining-11 no dia 118). O pagamento agora segue a
// ordem caixa -> deposito do `Group::pay_cash`; aqui o preco cabe no deposito
// e NAO no caixa.
TEST_CASE("R2b1: leilao autorizado por liquid_cash nao deixa cash negativo") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.name = "AAA bank";
	bank.name_status = "present";
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");

	// Unico candidato: o leilao escolhe o primeiro grupo com liquidez.
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
	}
	seller.debt = ogs::port_to_money(0.0);
	seller.credit_arrears = 0.0;
	const double book = std::max(1.0,
		std::max(0.0, mill->capital_per_capacity)
			* std::max(0.0, mill->capacity));
	const double price = ogs::port_to_double(ogs::port_to_money(
		book * (1.0 - std::clamp(
			world.ws.crisis.auction_discount, 0.0, 1.0))));
	REQUIRE(price > 1.0);
	buyer.cash = ogs::port_to_money(price * 0.25);  // so' um quarto em caixa
	buyer.bank_deposit = ogs::port_to_money(price);          // o resto esta' no deposito
	buyer.deposit_bank_id = bank.id;
	bank.cash = ogs::port_to_money(price);  // lastro do claim
	bank.deposits_funding = ogs::port_to_money(price);
	ogs::deposit::link(world.ws);
	REQUIRE(buyer.liquid_cash() >= price);
	REQUIRE(ogs::port_to_double(buyer.cash) < price);

	const double money_before = world.core.money_total();
	std::string error;
	const bool ok = ogs::crisis::auction(world.ws, world.core, "PORTUS",
		"PORTUS_SAWMILL", &error);
	CHECK_MESSAGE(ok, error);

	// Caixa nunca negativo: a parcela que o caixa nao cobre sai do claim.
	CHECK(ogs::port_to_double(buyer.cash) >= 0.0);
	CHECK(ogs::port_to_double(buyer.cash) == Approx(0.0));
	CHECK(ogs::port_to_double(buyer.bank_deposit) == Approx(price * 0.25));
	CHECK(ogs::port_to_double(bank.cash) == Approx(price * 0.25));
	CHECK(ogs::port_to_double(bank.deposits_funding) == Approx(price * 0.25));
	CHECK(ogs::port_to_double(seller.cash) == Approx(price));
	CHECK(world.core.money_total() == Approx(money_before));
}

// R2b1 (segundo defeito do dia 118): o produto do leilao reduzia o AGREGADO
// do vendedor no `lender()` e deixava os claims de outro banco em aberto
// (juros gap no invariante). Agora paga os claims POR CREDOR, na ordem do
// vetor, e o par agregado<->claim<->banco fica exato.
TEST_CASE("R2b1: leilao paga os claims do vendedor por credor") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
	ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	pub.name = "AAA public";
	pub.name_status = "present";
	ogs::Bank& pri = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	pri.name = "AAA private";
	pri.name_status = "present";
	for (auto& row : world.ws.banks) {
		row.second.loans = ogs::port_to_money(0.0);
		row.second.arrears = 0.0;
		row.second.deposits = ogs::port_to_money(0.0);
		row.second.deposits_funding = ogs::port_to_money(0.0);
		row.second.cash = ogs::Money{};
	}
	ogs::Building* mill = world.building("PORTUS_SAWMILL");
	REQUIRE(mill != nullptr);
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.debt = ogs::port_to_money(0.0);
		group.credit_arrears = 0.0;
		group.debt_claims.clear();
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
	}
	// Vendedor com DOIS credores: o agregado precisa espelhar os claims.
	seller.debt_claims = {
		ogs::BankLoan{pub.id, ogs::port_to_money(800.0), 200.0, 0.0, 0},
		ogs::BankLoan{pri.id, ogs::port_to_money(500.0), 500.0, 0.0, 0},
	};
	std::sort(seller.debt_claims.begin(), seller.debt_claims.end(),
		[](const ogs::BankLoan& a, const ogs::BankLoan& b) {
			return a.bank_id < b.bank_id;
		});
	seller.debt = ogs::port_to_money(1300.0);
	seller.credit_arrears = 700.0;
	pub.loans = ogs::port_to_money(800.0);
	pub.arrears = 200.0;
	pub.deposits = ogs::port_to_money(1000.0);
	pri.loans = ogs::port_to_money(500.0);
	pri.arrears = 500.0;
	pri.deposits = ogs::port_to_money(1000.0);
	const double book = std::max(1.0,
		std::max(0.0, mill->capital_per_capacity)
			* std::max(0.0, mill->capacity));
	const double price = ogs::port_to_double(ogs::port_to_money(
		book * (1.0 - std::clamp(
			world.ws.crisis.auction_discount, 0.0, 1.0))));
	REQUIRE(price > 2000.0);
	buyer.cash = ogs::port_to_money(price);
	ogs::deposit::link(world.ws);
	REQUIRE(std::abs(ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks()).financial_sum()) < 1e-6);

	double bank_delta = 0.0;
	std::string error;
	const double money_before = world.core.money_total();
	const bool ok = ogs::crisis::auction(world.ws, world.core, "PORTUS",
		"PORTUS_SAWMILL", &error);
	CHECK_MESSAGE(ok, error);

	CHECK(ogs::port_to_double(seller.debt) == Approx(0.0));
	CHECK(seller.credit_arrears == Approx(0.0));
	for (const ogs::BankLoan& claim : seller.debt_claims) {
		CHECK(ogs::port_to_double(claim.principal) + claim.arrears == Approx(0.0));
	}
	CHECK(ogs::port_to_double(pub.loans) == Approx(0.0));
	CHECK(pub.arrears == Approx(0.0));
	CHECK(ogs::port_to_double(pub.deposits) == Approx(0.0));
	CHECK(ogs::port_to_double(pri.loans) == Approx(0.0));
	CHECK(pri.arrears == Approx(0.0));
	CHECK(ogs::port_to_double(pri.deposits) == Approx(0.0));
	CHECK(ogs::port_to_double(seller.cash) == Approx(price - 2000.0));
	// A dívida paga destrói depósito (fora do money_total): o caixa do mundo
	// cai exatamente pelo valor dos claims quitados.
	CHECK(world.core.money_total() == Approx(money_before - 2000.0));
	// O livro do mundo continua fechando: sem claim órfão no outro banco.
	CHECK(std::abs(ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks()).financial_sum()) < 1e-6);
}

TEST_CASE("D-126: hibernacao de usina respeita o pico x reserva") {
	SUBCASE("necessaria nao hiberna, excedente hiberna") {
		// Demanda 100 MWh x 1,15 = 115 MWh de capacidade firme; a de carvao
		// entrega 120 MWh e cobre sozinha o prefixo de merito.
		ogs::test::PocketWorld world;
		seed_grid(world, 100.0);
		add_plant(world, "COAL", ogs::POWER_COAL, 5.0, 0.10, "AAA_FUEL");
		add_plant(world, "OIL", ogs::POWER_OIL, 5.0, 0.20, "AAA_FUEL");

		double delta = 0.0;
		ogs::crisis::phase(world.ws, world.core, &delta);

		CHECK_FALSE(world.ws.power_plants[0].mothballed);
		CHECK(world.ws.power_plants[1].mothballed);
		CHECK(world.ws.crisis_mothballs == 1);
	}

	SUBCASE("quando o ativo nao cobre o pico a hibernada e necessaria") {
		// Carvao entrega 105 MWh: cobre a demanda (100) mas nao o pico com
		// margem (115). O oleo deixa de ser excedente e nao hiberna.
		ogs::test::PocketWorld world;
		seed_grid(world, 100.0);
		add_plant(world, "COAL", ogs::POWER_COAL, 105.0 / 24.0, 0.10,
			"AAA_FUEL");
		add_plant(world, "OIL", ogs::POWER_OIL, 5.0, 0.20, "AAA_FUEL");

		double delta = 0.0;
		ogs::crisis::phase(world.ws, world.core, &delta);

		CHECK_FALSE(world.ws.power_plants[0].mothballed);
		CHECK_FALSE(world.ws.power_plants[1].mothballed);
		CHECK(world.ws.crisis_mothballs == 0);
	}
}

// R6 (dia 66 do gate "atacado/pagador"): o leilao de USINA pagava o credito
// do vendedor pelo caminho legado — reduzia o AGREGADO `debt` e o
// `bank.loans` pelo valor cheio pago, sem separar principal de atraso e sem
// baixar o claim. Quando o pagamento incluia atraso, o agregado do tomador
// parava em zero e o banco continuava caindo: gap NEGATIVO no principal com
// `juros gap == 0` (o defeito medido no dia 66). O par
// banco<->claim<->agregado tem de sair do MESMO numero ja' calculado.
TEST_CASE("R6: leilao de usina baixa principal e atraso do claim juntos") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
	ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	pub.name = "AAA public";
	pub.name_status = "present";
	pub.share = 1.0;
	for (auto& row : world.ws.banks) {
		row.second.loans = ogs::port_to_money(0.0);
		row.second.arrears = 0.0;
		row.second.deposits = ogs::port_to_money(0.0);
		row.second.deposits_funding = ogs::port_to_money(0.0);
		row.second.cash = ogs::Money{};
	}
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.debt = ogs::port_to_money(0.0);
		group.credit_arrears = 0.0;
		group.debt_claims.clear();
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
	}
	// Vendedor ESTATAL toma do banco publico (lender deterministico). O
	// pagamento do leilao inclui atraso: principal 100 + atraso 0.478357.
	seller.state_owned = true;
	seller.debt = ogs::port_to_money(100.0);
	seller.credit_arrears = 0.478357;
	seller.debt_claims = {
		ogs::BankLoan{pub.id, ogs::port_to_money(100.0), 0.478357, 0.0, 0},
	};
	// Outro tomador mantem o livro do banco consistente ANTES do leilao: o
	// banco nao zera `loans` ao pagar o vendedor.
	ogs::Group& other = group_by_id(world, "AAA_FUEL");
	other.debt = ogs::port_to_money(4900.0);
	other.debt_claims = {
		ogs::BankLoan{pub.id, ogs::port_to_money(4900.0), 0.0, 0.0, 0},
	};
	pub.loans = ogs::port_to_money(5000.0);
	pub.arrears = 0.478357;
	pub.deposits = ogs::port_to_money(6000.0);
	add_plant(world, "WOOD_PLANT", ogs::POWER_COAL, 5.0, 0.10,
		"AAA_WOOD");
	seed_grid(world, 0.0);
	ogs::PowerPlant& plant = world.ws.power_plants.back();
	const double price = std::max(1.0, plant.capex)
		* (1.0 - std::clamp(world.ws.crisis.auction_discount, 0.0, 1.0));
	buyer.cash = ogs::port_to_money(price);
	// Hibernada sem pagar a manutencao (grace 0): o proximo `phase` leiloa.
	plant.mothballed = true;
	plant.mothball_unpaid_days = 0;
	world.ws.crisis.mothball_grace_days = 0;
	ogs::deposit::link(world.ws);
	const ogs::balance::Ledger before = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	REQUIRE(before.bank_loans - before.group_debt == Approx(0.0));

	double delta = 0.0;
	ogs::crisis::phase(world.ws, world.core, &delta);

	// A usina foi vendida ao comprador (nao ao Estado).
	CHECK(plant.owner_group == "AAA_FUEL");
	const ogs::balance::Ledger after = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	// O invariante de credito: banco e tomador pelo MESMO valor, sem gap de
	// principal nem de juros.
	CHECK(after.bank_loans - after.group_debt == Approx(0.0).epsilon(1e-12));
	CHECK(after.bank_arrears - after.group_arrears
		== Approx(0.0).epsilon(1e-12));
	// Claim e agregado quitados exatamente: nada orfao.
	CHECK(ogs::port_to_double(seller.debt) == Approx(0.0));
	CHECK(seller.credit_arrears == Approx(0.0));
	CHECK(seller.debt_claims.size() == 1);
	CHECK(ogs::port_to_double(seller.debt_claims[0].principal) == Approx(0.0));
	CHECK(seller.debt_claims[0].arrears == Approx(0.0));
	CHECK(ogs::port_to_double(pub.loans) == Approx(4900.0));
	CHECK(pub.arrears == Approx(0.0));
	// O vendedor recebe o preco menos o que quitou; o comprador pagou tudo.
	CHECK(ogs::port_to_double(seller.cash) == Approx(price - 100.478357));
	CHECK(ogs::port_to_double(buyer.cash) == Approx(0.0));
}

// R6 (par do caso acima, modo SEM claims): o leilao de USINA nao pode voltar a
// pagar o credor pelo caminho que baixa o banco pelo valor CHEIO (principal +
// atraso) e o agregado do tomador so' ate zero. Sem claims ativos o pagamento
// sai pelo ramo legado de `pay_seller_creditors`, que tem de separar principal
// de atraso nos DOIS lados — banco (`loans`/`arrears`) e tomador
// (`debt`/`credit_arrears`) — para o invariante de credito continuar fechando.
TEST_CASE("R6: leilao de usina sem claims separa principal e atraso") {
	ogs::test::PocketWorld world;
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = false;
	world.core.set_banks_rework(cfg);
	ogs::Bank& pub = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	pub.name = "AAA public";
	pub.name_status = "present";
	pub.share = 1.0;
	for (auto& row : world.ws.banks) {
		row.second.loans = ogs::port_to_money(0.0);
		row.second.arrears = 0.0;
		row.second.deposits = ogs::port_to_money(0.0);
		row.second.deposits_funding = ogs::port_to_money(0.0);
		row.second.cash = ogs::Money{};
	}
	ogs::Group& seller = group_by_id(world, "AAA_WOOD");
	ogs::Group& buyer = group_by_id(world, "AAA_FUEL");
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
		group.debt = ogs::port_to_money(0.0);
		group.credit_arrears = 0.0;
		group.debt_claims.clear();
		group.bank_deposit = ogs::port_to_money(0.0);
		group.deposit_bank_id.clear();
	}
	// Vendedor estatal (lender deterministico) devendo 100 + 0.478357.
	seller.state_owned = true;
	seller.debt = ogs::port_to_money(100.0);
	seller.credit_arrears = 0.478357;
	ogs::Group& other = group_by_id(world, "AAA_FUEL");
	other.debt = ogs::port_to_money(4900.0);
	pub.loans = ogs::port_to_money(5000.0);
	pub.arrears = 0.478357;
	pub.deposits = ogs::port_to_money(6000.0);
	add_plant(world, "WOOD_PLANT", ogs::POWER_COAL, 5.0, 0.10,
		"AAA_WOOD");
	seed_grid(world, 0.0);
	ogs::PowerPlant& plant = world.ws.power_plants.back();
	const double price = std::max(1.0, plant.capex)
		* (1.0 - std::clamp(world.ws.crisis.auction_discount, 0.0, 1.0));
	buyer.cash = ogs::port_to_money(price);
	plant.mothballed = true;
	plant.mothball_unpaid_days = 0;
	world.ws.crisis.mothball_grace_days = 0;
	ogs::deposit::link(world.ws);
	const ogs::balance::Ledger before = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	REQUIRE(before.bank_loans - before.group_debt == Approx(0.0));
	REQUIRE(before.bank_arrears - before.group_arrears == Approx(0.0));

	double delta = 0.0;
	ogs::crisis::phase(world.ws, world.core, &delta);

	CHECK(plant.owner_group == "AAA_FUEL");
	const ogs::balance::Ledger after = ogs::balance::ledger(world.ws,
		world.core.money_total(), world.core.money_total_ticks());
	CHECK(after.bank_loans - after.group_debt == Approx(0.0).epsilon(1e-12));
	CHECK(after.bank_arrears - after.group_arrears
		== Approx(0.0).epsilon(1e-12));
	// Banco e tomador baixados pelo MESMO numero, separado por natureza.
	CHECK(ogs::port_to_double(seller.debt) == Approx(0.0));
	CHECK(seller.credit_arrears == Approx(0.0));
	CHECK(ogs::port_to_double(pub.loans) == Approx(4900.0));
	CHECK(pub.arrears == Approx(0.0));
	CHECK(ogs::port_to_double(pub.deposits) == Approx(6000.0 - 100.478357));
	CHECK(ogs::port_to_double(seller.cash) == Approx(price - 100.478357));
}
