// FASE Blocos / F4.2 - casos do bloco B9 (Crise e Investimento) sobre a
// fixture crisis_1c (1 nacao, 1 cidade, 2 predios e 1 banco publico).
//
// O teste exercita somente as portas PUBLICAS do nucleo (`ogs::crisis::*` e
// `SimCore`): demissao com rescisao, credito de capital de giro, hibernacao
// com reabertura e leilao. Onde ha transferencia, a soma do dinheiro fecha
// (`SimCore::money_total`); a criacao de deposito do credito de giro e' o
// unico fluxo que AUMENTA o total, e aparece exatamente em
// `WorldState::bank_money_delta_total` (M1 do dia).
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e os valores
// (caixa do dono, dias de prejuizo, manutencao) existem so para cada regra da
// D-126 ser observavel em milissegundos. Os parametros da escada sao lidos do
// estado (`ws.crisis`), nunca repetidos no teste. Ver
// docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

#include "sim/bank.h"
#include "sim/crisis.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

using ogs::test::LeafChange;
using ogs::test::LeafMap;

bool allowed_by(const std::vector<std::string>& patterns,
		const std::string& path) {
	for (const std::string& pattern : patterns) {
		if (ogs::test::path_matches(pattern, path)) {
			return true;
		}
	}
	return false;
}

ogs::Group& group_by_id(ogs::WorldState& ws, const std::string& id) {
	for (ogs::Group& group : ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("crisis_1c: grupo ausente: " + id);
}

// Preco do leilao: valor de livro do predio com o desconto declarado da D-126
// (`auction_discount`), quantizado UMA vez em ticks (B9). Le a capacidade/ativo
// do proprio predio.
double auction_price(const ogs::WorldState& ws, const ogs::Building& building) {
	const double book = std::max(1.0,
		std::max(0.0, building.capital_per_capacity)
			* std::max(0.0, building.capacity));
	return ogs::port_to_double(ogs::port_to_money(
		book * (1.0 - std::clamp(ws.crisis.auction_discount, 0.0, 1.0))));
}

} // namespace

TEST_CASE("crise: fixture crisis_1c carrega 1 cidade, 2 predios e 1 banco") {
	ogs::test::BlockWorld world("crisis_1c.json");

	CHECK(world.ws.products == 1);
	REQUIRE(world.ws.cities.size() == 1);
	REQUIRE(world.ws.buildings.size() == 2);
	REQUIRE(world.ws.banks.size() == 1);
	const ogs::Building* sawmill = world.building("CRIS_SAWMILL");
	const ogs::Building* hangar = world.building("CRIS_HANGAR");
	REQUIRE(sawmill != nullptr);
	REQUIRE(hangar != nullptr);
	CHECK(sawmill->owner == "private");
	CHECK(hangar->owner == "national:AAA_MILL");
	// Estado de teste declarado (andaime da escada, nao dado de jogo).
	CHECK(sawmill->loss_days == 20);
	CHECK(sawmill->workers == Approx(20.0));
	CHECK(sawmill->jobs == Approx(20.0));
	CHECK(hangar->mothballed);
	CHECK(hangar->mothball_day == 0);
	// Um unico banco, criado pelo papel declarado da fixture (sem banco
	// semeado pelo default do loader).
	CHECK(ogs::bank::find(world.ws, "AAA", ogs::bank::kRolePublic) != nullptr);
	CHECK(ogs::bank::find(world.ws, "AAA", ogs::bank::kRolePrivate) == nullptr);
	const ogs::Bank& bank = world.ws.banks.begin()->second;
	CHECK(bank.name_status == "present");
	CHECK(ogs::port_to_double(bank.loans) == Approx(0.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(0.0));
}

TEST_CASE("crise: demissao paga a rescisao e conserva o dinheiro") {
	ogs::test::BlockWorld world("crisis_1c.json");
	ogs::Building* sawmill = world.building("CRIS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	ogs::City& city = world.city("CRIS");
	REQUIRE(sawmill->jobs > 1.0);
	REQUIRE(sawmill->wage > 0.0);

	const double jobs_before = sawmill->jobs;
	const double workers_before = sawmill->workers;
	const double firm_cash_before = ogs::port_to_double(city.firm_cash);
	const double savings_before = ogs::port_to_double(city.pop.savings);
	const double money_before = world.core.money_total();

	std::string error;
	REQUIRE_MESSAGE(ogs::crisis::layoff(world.ws, world.core, "CRIS",
		"CRIS_SAWMILL", 0.5, &error), error);

	const double per_job = sawmill->wage
		* std::max(0.0, world.ws.crisis.severance_days);
	const double cut = jobs_before * 0.5;
	// B9: a rescisao e' quantizada UMA vez; o dono paga e as familias recebem
	// exatamente esse valor.
	const double paid = ogs::port_to_double(
		ogs::port_to_money(cut * per_job));
	REQUIRE(paid > 0.0);

	CHECK(sawmill->jobs == Approx(jobs_before - cut));
	// `workers` (derivado no jogo) nunca fica acima das vagas.
	CHECK(sawmill->workers == Approx(std::min(workers_before,
		sawmill->jobs)));
	CHECK(sawmill->last_layoff_day == world.ws.day);
	CHECK(sawmill->crisis_stage >= 2);
	// Rescisa o caixa do dono e entrega as familias: soma zero.
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_cash_before - paid));
	CHECK(ogs::port_to_double(city.pop.savings) == Approx(savings_before + paid));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
	CHECK(world.ws.crisis_layoffs == 1);
	CHECK(world.ws.crisis_jobs_cut == Approx(cut));
	CHECK(ogs::port_to_double(world.ws.crisis_severance_paid) == Approx(paid));
	// B9: o acumulador guarda o MESMO `Money` que saiu do dono (ticks exatos).
	CHECK(world.ws.crisis_severance_paid == ogs::port_to_money(paid));

	// Predio hibernado nao demite (a saida ja' passou pela R5d).
	error.clear();
	CHECK_FALSE(ogs::crisis::layoff(world.ws, world.core, "CRIS",
		"CRIS_HANGAR", 0.5, &error));
	CHECK_FALSE(error.empty());
}

// B9: a liquidacao de estoque e' um fluxo de dinheiro do bloco: o valor e'
// quantizado UMA vez, o MESMO `Money` sai do `foreign_cash` (conta assinada) e
// entra no dono, e o acumulador registra exatamente esse valor.
TEST_CASE("crise: liquidacao de estoque conserva em ticks (B9)") {
	ogs::test::BlockWorld world("crisis_1c.json");
	ogs::City& city = world.city("CRIS");
	ogs::Market& market = city.markets[0];
	market.stock = 100.0;
	market.price = 60.0;
	const ogs::Money foreign_before = world.ws.foreign_cash;
	const double firm_before = ogs::port_to_double(city.firm_cash);
	const double money_before = world.core.money_total();

	std::string error;
	REQUIRE_MESSAGE(ogs::crisis::liquidate_stock(world.ws, world.core,
		"CRIS", "CRIS_SAWMILL", 0.5, &error), error);

	REQUIRE(world.ws.crisis_liquidated_value.ticks > 0);
	const ogs::Money value = world.ws.crisis_liquidated_value;
	// As duas pontas usam o MESMO `Money`: a compra do exterior debita exato
	// o que o dono recebe (conservacao em ticks).
	CHECK(world.ws.foreign_cash == foreign_before - value);
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_before + ogs::port_to_double(value)));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.ws.crisis_liquidations == 1);
	CHECK(market.stock == Approx(75.0));
}

TEST_CASE("crise: credito de giro cria deposito/divida e respeita o teto") {
	ogs::test::BlockWorld world("crisis_1c.json");
	ogs::City& city = world.city("CRIS");
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	const ogs::Building& sawmill = *world.building("CRIS_SAWMILL");

	// Teto da D-126: fracao declarada dos ativos privados menos a divida. O
	// ativo do predio SO' entra para dono privado/estado; o predio do grupo
	// nao e' ativo da cidade.
	const double assets = city.private_liquidity()
		+ std::max(0.0, sawmill.capital_per_capacity)
			* std::max(0.0, sawmill.capacity);
	const double limit = ogs::crisis::city_credit_limit(world.ws, 0);
	REQUIRE(limit == Approx(world.ws.crisis.credit_asset_share * assets));
	REQUIRE(limit > 500.0);

	const double money_before = world.core.money_total();
	const double loans_before = ogs::port_to_double(bank.loans);
	const double deposits_before = ogs::port_to_double(bank.deposits);
	const double cash_before = ogs::port_to_double(city.firm_cash);

	std::string error;
	REQUIRE_MESSAGE(ogs::crisis::borrow_working_capital(world.ws,
		world.core, "CRIS", 500.0, &error), error);

	CHECK(ogs::port_to_double(city.firm_cash) == Approx(cash_before + 500.0));
	CHECK(city.firm_debt == ogs::port_to_money(500.0));
	CHECK(ogs::port_to_double(bank.loans) == Approx(loans_before + 500.0));
	CHECK(ogs::port_to_double(bank.deposits) == Approx(deposits_before + 500.0));
	CHECK(city.firm_credit_rate_add
		== Approx(world.ws.crisis.credit_rate_add));
	CHECK(ogs::port_to_double(world.ws.crisis_loans) == Approx(500.0));
	// Dinheiro BANCARIO: o total sobe o concedido (M1) e o acumulado auditavel
	// recebe o mesmo valor (o chamador roda fora da fase da crise).
	CHECK(world.core.money_total() == Approx(money_before + 500.0));
	CHECK(world.ws.bank_money_delta_total == Approx(500.0));

	// Pedido acima do teto e' capado pelo limite corrente, nunca pelo pedido.
	const double limit_now = ogs::crisis::city_credit_limit(world.ws, 0);
	const ogs::Money debt_before = city.firm_debt;
	REQUIRE(limit_now > 0.0);
	error.clear();
	REQUIRE_MESSAGE(ogs::crisis::borrow_working_capital(world.ws,
		world.core, "CRIS", 1e9, &error), error);
	CHECK(ogs::port_to_double(city.firm_debt)
		== Approx(ogs::port_to_double(debt_before) + limit_now));

	// Sem necessidade (caixa cobre a janela de giro) nao ha credito novo.
	const double money_after = world.core.money_total();
	error.clear();
	CHECK_FALSE(ogs::crisis::borrow_working_capital(world.ws, world.core,
		"CRIS", 0.0, &error));
	CHECK_FALSE(error.empty());
	CHECK(world.core.money_total() == Approx(money_after));
}

TEST_CASE("crise: hibernacao paga manutencao e reabertura com custo") {
	ogs::test::BlockWorld world("crisis_1c.json");
	ogs::Building* sawmill = world.building("CRIS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	ogs::City& city = world.city("CRIS");

	const double efficiency_before = sawmill->production_efficiency;
	const double money_before = world.core.money_total();

	std::string error;
	REQUIRE_MESSAGE(ogs::crisis::mothball(world.ws, world.core, "CRIS",
		"CRIS_SAWMILL", &error), error);

	CHECK(sawmill->mothballed);
	CHECK(sawmill->mothball_day == world.ws.day);
	CHECK(sawmill->mothball_unpaid_days == 0);
	CHECK(sawmill->reopen_signal_days == 0);
	CHECK(sawmill->crisis_stage >= 5);
	// A eficiencia conquistada e' retida na fracao declarada, nunca zerada.
	CHECK(sawmill->production_efficiency
		== Approx(efficiency_before
			* world.ws.crisis.mothball_efficiency_retention));
	CHECK(world.ws.crisis_mothballs == 1);
	// Hibernar nao move dinheiro; a manutencao minima e' da fase.
	CHECK(world.core.money_total() == Approx(money_before));
	error.clear();
	CHECK_FALSE(ogs::crisis::mothball(world.ws, world.core, "CRIS",
		"CRIS_SAWMILL", &error));
	CHECK_FALSE(error.empty());

	// Reabrir: caminho legado OFF = capacidade x custo declarado por unidade.
	const double cost = ogs::crisis::reopen_cost(world.ws, *sawmill, 0.0);
	REQUIRE(cost == Approx(std::max(0.0, sawmill->capacity)
		* std::max(0.0, world.ws.crisis.reopen_cost_per_capacity)));
	const double firm_cash_before = ogs::port_to_double(city.firm_cash);
	const double service_cash_before = ogs::port_to_double(city.service_cash);
	error.clear();
	REQUIRE_MESSAGE(ogs::crisis::reopen(world.ws, world.core, "CRIS",
		"CRIS_SAWMILL", &error), error);

	CHECK_FALSE(sawmill->mothballed);
	CHECK(sawmill->mothball_day == -1);
	CHECK(ogs::port_to_double(sawmill->reopen_paid_today) == Approx(cost));
	// O premio sai do dono e vai ao setor de servicos da cidade: soma zero.
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_cash_before - cost));
	CHECK(ogs::port_to_double(city.service_cash) == Approx(service_cash_before + cost));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(world.ws.crisis_reopens == 1);
	CHECK(ogs::port_to_double(world.ws.crisis_reopen_paid) == Approx(cost));
	// B9: predio e acumulador guardam o MESMO `Money` pago (ticks exatos).
	CHECK(world.ws.crisis_reopen_paid == ogs::port_to_money(cost));
	CHECK(sawmill->reopen_paid_today == ogs::port_to_money(cost));

	error.clear();
	CHECK_FALSE(ogs::crisis::reopen(world.ws, world.core, "CRIS",
		"CRIS_SAWMILL", &error));
	CHECK_FALSE(error.empty());
}

TEST_CASE("crise: leilao transfere o predio com conservacao") {
	SUBCASE("com comprador o dinheiro troca de mao e o predio muda de dono") {
		ogs::test::BlockWorld world("crisis_1c.json");
		ogs::Building* hangar = world.building("CRIS_HANGAR");
		REQUIRE(hangar != nullptr);
		ogs::Group& seller = group_by_id(world.ws, "AAA_MILL");
		ogs::Group& buyer = group_by_id(world.ws, "AAA_BUYER");
		const double price = auction_price(world.ws, *hangar);
		const double seller_cash = ogs::port_to_double(seller.cash);
		const double buyer_cash = ogs::port_to_double(buyer.cash);
		const double money_before = world.core.money_total();
		REQUIRE(buyer.liquid_cash() >= price);

		double bank_delta = 0.0;
		std::string error;
		REQUIRE_MESSAGE(ogs::crisis::auction(world.ws, world.core, "CRIS",
			"CRIS_HANGAR", &error, &bank_delta), error);

		// O predio NAO e' apagado: muda de dono com o desconto do leilao e
		// volta ao degrau zero da escada.
		CHECK(hangar->owner == "national:AAA_BUYER");
		CHECK_FALSE(hangar->bankrupt);
		CHECK_FALSE(hangar->mothballed);
		CHECK(hangar->local_share == Approx(0.0));
		CHECK(hangar->crisis_stage == 0);
		CHECK(ogs::port_to_double(buyer.cash) == Approx(buyer_cash - price));
		CHECK(ogs::port_to_double(seller.cash) == Approx(seller_cash + price));
		CHECK(world.core.money_total() == Approx(money_before));
		// Nenhum credito do vendedor foi quitado: nada de dinheiro bancario.
		CHECK(bank_delta == Approx(0.0));
		CHECK(world.ws.crisis_auctions == 1);
		CHECK(ogs::port_to_double(world.ws.crisis_auction_value)
			== Approx(price));
		// B9: o acumulador guarda o preco ja' quantizado (um `Money`).
		CHECK(world.ws.crisis_auction_value
			== ogs::port_to_money(price));
	}

	SUBCASE("sem comprador o predio e' marcado falido e nenhum dinheiro se move") {
		ogs::test::BlockWorld world("crisis_1c.json");
		ogs::Building* hangar = world.building("CRIS_HANGAR");
		REQUIRE(hangar != nullptr);
		for (ogs::Group& group : world.ws.groups) {
			group.cash = ogs::Money{};
			group.bank_deposit = ogs::port_to_money(0.0);
			group.deposit_bank_id.clear();
		}
		// O Estado so' compra o que o orcamento declarado cobre (a fixture
		// abre com 0).
		REQUIRE(world.city("CRIS").government_budget.is_zero());
		const double money_before = world.core.money_total();

		double bank_delta = 0.0;
		std::string error;
		CHECK_FALSE(ogs::crisis::auction(world.ws, world.core, "CRIS",
			"CRIS_HANGAR", &error, &bank_delta));
		CHECK_FALSE(error.empty());
		CHECK(hangar->bankrupt);
		CHECK(hangar->owner == "national:AAA_MILL");
		CHECK(world.ws.crisis_auctions == 0);
		CHECK(world.ws.crisis_auctions_unsold == 1);
		CHECK(bank_delta == Approx(0.0));
		CHECK(world.core.money_total() == Approx(money_before));
	}
}

TEST_CASE("contrato: crisis.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("crisis"), contract, error), error);
	CHECK(contract.block == "crisis");
	CHECK(contract.fixture == "crisis_1c.json");
	REQUIRE(contract.phases.size() == 1);
	CHECK(contract.phases[0] == "phase_crisis");
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: crisis_1c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("crisis"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.buildings.size() == 2);
	// B9 nao depende do preco de abertura: sem `prologue`, o retrato e' o dia
	// declarado na fixture (0), como num save em curso. A escada reage ao
	// `loss_days` dos predios (layoff no primeiro; manutencao da hibernacao no
	// segundo).
	const LeafMap before =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	for (const std::string& phase : contract.phases) {
		REQUIRE_MESSAGE(
			ogs::test::run_block_phase(world.core, phase, error), error);
	}
	const LeafMap after =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	const std::vector<LeafChange> changes =
		ogs::test::diff_leaves(before, after);
	CHECK_FALSE(changes.empty());

	std::string outside;
	for (const LeafChange& change : changes) {
		if (!allowed_by(contract.allow, change.path)) {
			outside += "\n  " + change.path;
		}
	}
	CHECK_MESSAGE(outside.empty(),
		"escritas fora do contrato congelado:" << outside);

	// Entrada congelada sem efeito e' aviso, nunca erro (caso degenerado).
	std::string stale;
	for (const std::string& pattern : contract.allow) {
		bool used = false;
		for (const LeafChange& change : changes) {
			if (ogs::test::path_matches(pattern, change.path)) {
				used = true;
				break;
			}
		}
		if (!used) {
			stale += "\n  " + pattern;
		}
	}
	WARN_MESSAGE(stale.empty(),
		"entradas congeladas sem efeito neste caso:" << stale);
}
