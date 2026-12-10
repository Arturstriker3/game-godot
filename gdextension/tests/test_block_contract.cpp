// FASE Blocos / F0.3 - contrato v1 por diff de save.
//
// Duas partes:
//   1. auto-teste do mecanismo (achatar, diff, casamento de padrao);
//   2. primeiro congelamento: market_3c roda `phase_prices` + `phase_trade` e
//      nenhuma folha do save pode mudar fora de
//      tests/fixtures/blocks/contracts/market.writes.json.
//
// Leitura e' livre: o contrato so' prova que o bloco NAO ESCREVE. Nenhum
// numero aqui e' dado de simulacao. Ver docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

#include "sim/save_state.h"

#include <string>
#include <vector>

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

} // namespace

TEST_CASE("contrato: achatamento do save expoe folhas aninhadas") {
	ogs::save::Value root = ogs::save::Value::make_object();
	root["day"] = 3;
	ogs::save::Value market = ogs::save::Value::make_object();
	market["stock"] = 500.0;
	market["price"] = 40.0;
	ogs::save::Value markets = ogs::save::Value::make_array();
	markets.append(market);
	ogs::save::Value city = ogs::save::Value::make_object();
	city["id"] = "AGRA";
	city["markets"] = markets;
	ogs::save::Value cities = ogs::save::Value::make_array();
	cities.append(city);
	root["cities"] = cities;
	root["empty"] = ogs::save::Value::make_object();

	const LeafMap leaves = ogs::test::flatten_leaves(root);
	REQUIRE(leaves.size() == 5);
	CHECK(leaves.at("day") == "int:3");
	CHECK(leaves.at("cities[0].id") == "str:AGRA");
	CHECK(leaves.at("cities[0].markets[0].stock").rfind("float:", 0) == 0);
	CHECK(leaves.at("cities[0].markets[0].price").rfind("float:", 0) == 0);
	CHECK(leaves.at("empty") == "dict:{}");
}

TEST_CASE("contrato: diff separa alteracao, insercao e remocao") {
	const LeafMap before = {
		{"a", "int:1"},
		{"b", "int:2"},
		{"gone", "int:3"},
	};
	const LeafMap after = {
		{"a", "int:1"},
		{"added", "int:4"},
		{"b", "int:9"},
	};
	const std::vector<LeafChange> changes = ogs::test::diff_leaves(before, after);
	REQUIRE(changes.size() == 3);
	CHECK(changes[0].path == "added");
	CHECK(changes[0].before.empty());
	CHECK(changes[0].after == "int:4");
	CHECK(changes[1].path == "b");
	CHECK(changes[1].before == "int:2");
	CHECK(changes[1].after == "int:9");
	CHECK(changes[2].path == "gone");
	CHECK(changes[2].before == "int:3");
	CHECK(changes[2].after.empty());
}

TEST_CASE("contrato: padrao com '*' casa trecho de caminho") {
	CHECK(ogs::test::path_matches("cities[*].markets[*].price",
		"cities[0].markets[1].price"));
	CHECK(ogs::test::path_matches("cities[*].markets[*].price",
		"cities[12].markets[0].price"));
	CHECK(ogs::test::path_matches("cities[0].markets[0].price",
		"cities[0].markets[0].price"));
	CHECK_FALSE(ogs::test::path_matches("cities[*].markets[*].price",
		"cities[0].markets[1].stock"));
	CHECK_FALSE(ogs::test::path_matches("cities[0].*", "cities[1].price"));
	CHECK(ogs::test::path_matches("*", "qualquer.caminho[0]"));
}

TEST_CASE("contrato: market.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("market"), contract, error), error);
	CHECK(contract.block == "market");
	CHECK(contract.fixture == "market_3c.json");
	CHECK_FALSE(contract.phases.empty());
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: market_3c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("market"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	// `prologue` e' kernel (setup): roda antes do retrato para que o diff
	// contenha so' as escritas das fases do bloco.
	world.core.prologue();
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

TEST_CASE("contrato: agri.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("agri"), contract, error), error);
	CHECK(contract.block == "agri");
	CHECK(contract.fixture == "agri_1c.json");
	CHECK(contract.phases.size() == 2);
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: agri_1c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("agri"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.crop_plans.size() == 1);
	// B7 nao depende do preco de abertura, entao nao roda `prologue` (que
	// avanca o relogio em um dia): o retrato tem que ser o dia 149, primeiro
	// dia da janela de colheita. O plantio de marco (dia 59) e' so' para o
	// save congelar o plano COM estado, como num save real em curso; sem ele
	// o save omite o plano intacto e o diff marcaria definicoes como "novas".
	world.ws.day = 59;
	world.core.phase_agriculture();
	world.ws.day = 149;
	REQUIRE(world.ws.crop_plans[0].state[0].planted_year == 2027);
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

TEST_CASE("contrato: power.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("power"), contract, error), error);
	CHECK(contract.block == "power");
	CHECK(contract.fixture == "power_1n.json");
	CHECK(contract.phases.size() == 2);
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: power_1n so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("power"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.power_ready);
	// `prologue` e' kernel (setup), como no contrato do mercado.
	world.core.prologue();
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

// ---------------------------------------------------------------------------
// F8.5 - contrato do Mercado COMPLETO (fixture market_full.json).
//
// market_3c congela so' `phase_prices` + `phase_trade` numa cidade-nacao; aqui
// o mundo de bloco tem duas nacoes, cesta alimentar e cais, entao o contrato
// roda TAMBEM as camadas nacional/mundial (spot e contrato B2B) e o clamp. A
// regra e' a mesma: escrita fora de `allow` reprova; entrada sem efeito e'
// aviso.
// ---------------------------------------------------------------------------

TEST_CASE("contrato: market_full.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("market_full"), contract, error), error);
	CHECK(contract.block == "market");
	CHECK(contract.fixture == "market_full.json");
	CHECK(contract.phases.size() == 5);
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: market_full so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("market_full"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	// `prologue` e' kernel (setup), como nos contratos anteriores.
	world.core.prologue();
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
		bool allowed = false;
		for (const std::string& pattern : contract.allow) {
			if (ogs::test::path_matches(pattern, change.path)) {
				allowed = true;
				break;
			}
		}
		if (!allowed) {
			outside += "\n  " + change.path;
		}
	}
	CHECK_MESSAGE(outside.empty(),
		"escritas fora do contrato congelado:" << outside);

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

// ---------------------------------------------------------------------------
// F9.3 - contrato do bloco Dinheiro (fixture money_1n.json).
//
// `money_1n` declara 1 nacao, 2 cidades, 3 bancos, o Tesouro e 2 moedas, entao
// o contrato roda a fase do dia do B5: sweep de depositos, credito, fiscal,
// cambio e politica monetaria. A regra e' a mesma dos blocos anteriores:
// escrita fora de `allow` reprova; entrada sem efeito e' aviso.
// ---------------------------------------------------------------------------

TEST_CASE("contrato: money.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("money"), contract, error), error);
	CHECK(contract.block == "money");
	CHECK(contract.fixture == "money_1n.json");
	CHECK(contract.phases.size() == 5);
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: money_1n so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("money"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	// `prologue` e' kernel (setup), como nos contratos anteriores.
	world.core.prologue();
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