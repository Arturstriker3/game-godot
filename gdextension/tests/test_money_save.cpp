// B5c — manifesto `money_paths.json` + guardiao de tipos/sinal do save de
// dinheiro (doc `docs/economy/money_int64.md` §5.2/§5.3/§5.4).
//
// O que estes casos provam:
//   * o JSON e a tabela compilada (usada pelo load) NAO divergem;
//   * o manifesto cobre o `money_total()` — o teste soma as folhas `cash` e
//     `signed` do DOCUMENTO e compara com o agregado do nucleo; folha nova em
//     `money_total` fora do manifesto reprova (o delta aparece);
//   * v47 legado lê FLOAT em unidades (mesmo valor de antes do B5c);
//   * v48 com FLOAT numa folha do manifesto e' RECUSADO (`money_type_mismatch`)
//     — nunca convertido em silencio;
//   * `check_nonneg` por conta (C1): caixa negativa reprova nomeando a conta;
//     `foreign_cash`, `nation_treasury` e `service_profit` (lista fechada de
//     assinadas) passam;
//   * o load real (`from_value`) marca `ws.active = false` quando o guardiao
//     recusa uma folha, e volta a aceitar o save limpo no load seguinte.
//
// A outra metade de `save_mixed_refused` (version = 1047 recusada por release)
// vive em `test_roundtrip.cpp`.

#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using doctest::Approx;

namespace {

namespace save = ogs::save;

struct Leaf {
	std::string path;
	const save::Value* value;
};

// Achata o documento nos mesmos caminhos do manifesto (`a.b`, `a[0].c`).
void collect_leaves(const save::Value& node, const std::string& path,
		std::vector<Leaf>& out) {
	if (node.get_type() == save::Value::DICTIONARY) {
		for (const auto& row : node.entries()) {
			const std::string child =
				path.empty() ? row.first : path + "." + row.first;
			collect_leaves(row.second, child, out);
		}
		return;
	}
	if (node.get_type() == save::Value::ARRAY) {
		for (int index = 0; index < node.size(); ++index) {
			collect_leaves(node[index],
				path + "[" + std::to_string(index) + "]", out);
		}
		return;
	}
	out.push_back(Leaf{path, &node});
}

bool ends_with(const std::string& text, const std::string& suffix) {
	return text.size() >= suffix.size()
		&& text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Soma, no documento, as folhas cujo papel entra em `money_total` (doc §4.2.1:
// `cash` entra; `signed` entra; `cash|limit` entra so' no OFF do Tesouro).
// Devolve `false` se alguma folha monetaria nao for numerica.
bool manifest_cash_total(const save::Value& document, bool national_treasury,
		bool pooled_private, double& total, int& counted) {
	total = 0.0;
	counted = 0;
	std::vector<Leaf> leaves;
	collect_leaves(document, "", leaves);
	const save::MoneyPaths& manifest = save::money_paths();
	for (const Leaf& leaf : leaves) {
		const save::MoneyPath* entry = manifest.match(leaf.path);
		if (entry == nullptr) {
			continue;
		}
		bool counts = false;
		switch (entry->role) {
		case save::MoneyRole::Cash:
		case save::MoneyRole::Signed:
			counts = true;
			break;
		case save::MoneyRole::CashLimit:
			// C4: no ON e' contador de dotacao, nao caixa.
			counts = !national_treasury;
			break;
		default:
			counts = false;
			break;
		}
		if (!counts) {
			continue;
		}
		// R1a: com o pool unico, `money_total` usa `private_cash`; os
		// espelhos `firm_cash`/`service_cash` continuam no save mas nao sao
		// dinheiro duas vezes.
		if (pooled_private
				&& (ends_with(leaf.path, ".firm_cash")
					|| ends_with(leaf.path, ".service_cash"))) {
			continue;
		}
		if (!pooled_private && ends_with(leaf.path, ".private_cash")) {
			continue;
		}
		const save::Value::Type type = leaf.value->get_type();
		if (type != save::Value::FLOAT && type != save::Value::INT) {
			return false;
		}
		// v48: folha migrada sai INT em TICKS; FLOAT continua em unidades ate
		// o bloco dono migrar. Normaliza para unidades para comparar com o
		// agregado `double` do nucleo.
		if (type == save::Value::INT) {
			total += static_cast<double>(static_cast<long long>(*leaf.value))
				/ static_cast<double>(ogs::kMoneyScale);
		} else {
			total += double(*leaf.value);
		}
		++counted;
	}
	return true;
}

std::string manifest_path() {
	return std::string(OPENGS_REPO_DIR)
		+ "/data/definitions/economy/money_paths.json";
}

bool world_has_pooled_cash(const save::Value& document) {
	// Copia: `get` com fallback devolve referencia a um temporario.
	const save::Value cities = document.get("cities", save::Value());
	if (cities.get_type() != save::Value::ARRAY) {
		return false;
	}
	for (int index = 0; index < cities.size(); ++index) {
		if (cities[index].has("private_cash")) {
			return true;
		}
	}
	return false;
}

// Documento de save do mundo de bolso (v47, o mesmo do teste de round-trip).
save::Value pocket_document(ogs::test::PocketWorld& world) {
	return save::to_value(world.ws, world.core);
}

// --- money_paths_complete (doc §5.4/E2) -----------------------------------
//
// Varre os ESCRITORES de save (`gdextension/src/sim/save/*.cpp`) pelas
// chamadas `money_to_save(<slot>, ...)` e reprova quando a folha escrita nao
// esta' no manifesto. Diferente do teste de identidade abaixo (que so' enxerga
// as chaves que o mundo de bolso grava), este pega a folha NOVA esquecida no
// manifesto sem precisar de um mundo que a exercite.
std::string read_text_file(const std::string& path) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return {};
	}
	return std::string(std::istreambuf_iterator<char>(file),
		std::istreambuf_iterator<char>());
}

// Texto do primeiro argumento de `money_to_save(` (posicao `open` do '(') ate
// a virgula de nivel 0. Preserva o texto cru para a allowlist comparar.
std::string first_argument(const std::string& text, std::size_t open) {
	int depth = 0;
	for (std::size_t index = open + 1; index < text.size(); ++index) {
		const char ch = text[index];
		if (ch == '(' || ch == '[' || ch == '{') {
			++depth;
		} else if (ch == ')' || ch == ']' || ch == '}') {
			if (depth == 0) {
				return text.substr(open + 1, index - open - 1);
			}
			--depth;
		} else if (ch == ',' && depth == 0) {
			return text.substr(open + 1, index - open - 1);
		}
	}
	return {};
}

// `slot["key"]` -> `key`; vazio quando o slot nao tem chave literal (celula de
// array montada em memoria, chave dinamica de mapa).
std::string literal_key(const std::string& argument) {
	const std::size_t open = argument.rfind("[\"");
	if (open == std::string::npos) {
		return {};
	}
	const std::size_t close = argument.find("\"]", open);
	if (close == std::string::npos) {
		return {};
	}
	return argument.substr(open + 2, close - open - 2);
}

std::string last_path_segment(const std::string& path) {
	const std::size_t dot = path.rfind('.');
	return dot == std::string::npos ? path : path.substr(dot + 1);
}

// BORDA (teste da migracao v47): percorre o documento e converte cada folha
// INT do manifesto (ticks) para FLOAT em unidades - o formato que o save v47
// real gravava. `carry` (numerador de 1/D tick) e `bool` ficam de fora.
void to_legacy_units(save::Value& node, const std::string& path,
		int& converted) {
	if (node.get_type() == save::Value::DICTIONARY) {
		std::vector<std::string> keys;
		for (const auto& row : node.entries()) {
			keys.push_back(row.first);
		}
		for (const std::string& key : keys) {
			to_legacy_units(node[key],
				path.empty() ? key : path + "." + key, converted);
		}
		return;
	}
	if (node.get_type() == save::Value::ARRAY) {
		for (int index = 0; index < node.size(); ++index) {
			to_legacy_units(node[index],
				path + "[" + std::to_string(index) + "]", converted);
		}
		return;
	}
	if (node.get_type() != save::Value::INT) {
		return;
	}
	const save::MoneyPath* entry = save::money_paths().match(path);
	if (entry == nullptr || entry->role == save::MoneyRole::Carry
			|| entry->role == save::MoneyRole::Bool) {
		return;
	}
	const double units = static_cast<double>(static_cast<long long>(node))
		/ static_cast<double>(ogs::kMoneyScale);
	node = save::Value(units);
	++converted;
}

// Copia o documento sem as chaves de topo indicadas (o v47 nao as tinha).
save::Value without_keys(const save::Value& source,
		const std::vector<std::string>& drop) {
	save::Value out = save::Value::make_object();
	for (const auto& row : source.entries()) {
		bool skip = false;
		for (const std::string& key : drop) {
			if (row.first == key) {
				skip = true;
				break;
			}
		}
		if (!skip) {
			out[row.first] = row.second;
		}
	}
	return out;
}

} // namespace

TEST_CASE("save/dinheiro: manifesto compilado == money_paths.json (B5c)") {
	save::Value root;
	std::string error;
	const bool parsed = save::parse_json_file(manifest_path(), root, error);
	REQUIRE_MESSAGE(parsed, error);
	save::MoneyPaths from_disk;
	const bool loaded = save::money_paths_from_value(root, from_disk, error);
	REQUIRE_MESSAGE(loaded, error);

	const save::MoneyPaths& compiled = save::money_paths();
	CHECK(from_disk.scale == compiled.scale);
	CHECK(from_disk.version == compiled.version);
	REQUIRE(from_disk.paths.size() == compiled.paths.size());
	for (std::size_t index = 0; index < compiled.paths.size(); ++index) {
		CAPTURE(index);
		CHECK(from_disk.paths[index].path == compiled.paths[index].path);
		CHECK(from_disk.paths[index].role == compiled.paths[index].role);
		CHECK(from_disk.paths[index].signed_account
			== compiled.paths[index].signed_account);
	}
}

TEST_CASE("save/dinheiro: paths do manifesto sao unicos e as contas assinadas sao a lista fechada (C1)") {
	const save::MoneyPaths& manifest = save::money_paths();
	for (std::size_t index = 0; index < manifest.paths.size(); ++index) {
		CAPTURE(manifest.paths[index].path);
		CHECK(manifest.find(manifest.paths[index].path) != nullptr);
		for (std::size_t other = index + 1; other < manifest.paths.size();
				++other) {
			CHECK(manifest.paths[index].path != manifest.paths[other].path);
		}
	}
	// Doc §4.2.1: `foreign_cash`, `nation_treasury` e `service_profit`; nenhuma
	// outra conta pode negativar no load.
	std::vector<std::string> signed_accounts;
	for (const save::MoneyPath& entry : manifest.paths) {
		if (entry.signed_account) {
			signed_accounts.push_back(entry.path);
		}
	}
	REQUIRE(signed_accounts.size() == 3);
	CHECK(signed_accounts[0] == "foreign_cash");
	CHECK(signed_accounts[1] == "treasury.nations.*");
	CHECK(signed_accounts[2] == "cities[*].service_profit");
	// Acumulador nunca passa por `check_nonneg`: `service_profit` e
	// `pop.transfers` sao negativos legitimos (medido no save v47). O
	// `pop.transfers` nao precisa de `signed`: o papel `accumulator` ja' o
	// exclui do guardiao (nao e' caixa, e' soma de eventos do periodo).
	REQUIRE(manifest.find("cities[*].pop.transfers") != nullptr);
	CHECK_FALSE(manifest.find("cities[*].pop.transfers")->signed_account);
	CHECK(manifest.find("cities[*].pop.transfers")->role
		== save::MoneyRole::Accumulator);
	// `carry` e' numerador pendente, nao dinheiro escalado.
	REQUIRE(manifest.find("groups[*].debt_claims[*].interest_carry")
		!= nullptr);
	CHECK(manifest.find("groups[*].debt_claims[*].interest_carry")->role
		== save::MoneyRole::Carry);
}

TEST_CASE("save/dinheiro: casamento de padrao nao confunde contas vizinhas") {
	CHECK(save::money_path_matches("cities[*].cash", "cities[0].cash"));
	CHECK_FALSE(save::money_path_matches("cities[*].cash",
		"cities[0].service_cash"));
	CHECK(save::money_path_matches("banks.banks.*.cash",
		"banks.banks.AAA/private.cash"));
	CHECK(save::money_path_matches("groups[*].debt_claims[*].principal",
		"groups[3].debt_claims[1].principal"));
	CHECK_FALSE(save::money_path_matches("groups[*].debt_claims[*].principal",
		"groups[3].debt_claims[1].arrears"));
	CHECK(save::money_path_matches("treasury.nations.*",
		"treasury.nations.XGS"));
	CHECK_FALSE(save::money_path_matches("treasury.nations.*",
		"treasury.collected_total"));
}

TEST_CASE("save/dinheiro: o manifesto cobre todas as folhas de money_total (folha esquecida reprova)") {
	ogs::test::PocketWorld world;
	// Valores NAO nulos nas contas que `money_total()` soma: o mundo de bolso
	// nasce com quase tudo em 0, e uma identidade de zeros nao prova nada. Se
	// uma folha sumir do manifesto, a diferenca aparece aqui.
	world.ws.transport_cash = ogs::port_to_money(11.0);
	world.ws.foreign_cash = ogs::Money::from_units_double(-7.0);
	world.ws.construction_cash = ogs::port_to_money(13.0);
	REQUIRE(world.ws.cities.size() >= 2);
	ogs::City& city = world.ws.cities[0];
	city.firm_cash = ogs::port_to_money(17.0);
	city.service_cash = ogs::port_to_money(19.0);
	city.government_budget = ogs::port_to_money(23.0);
	city.capital_income_next = ogs::port_to_money(29.0);
	city.rent_income_next = ogs::port_to_money(31.0);
	// `pop.savings` no documento e' a SOMA DOS QUINTIS quando `strata_ready`
	// (o escalar e' cache da soma); mexer so' no escalar deixaria o save em 0.
	city.pop.savings = ogs::port_to_money(37.0);
	if (city.pop.strata_ready) {
		for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
			city.pop.stratum_savings[stratum] = ogs::Money{};
		}
		city.pop.stratum_savings[0] = ogs::port_to_money(37.0);
	}
	city.region.cash = ogs::port_to_money(41.0);
	REQUIRE(!world.ws.groups.empty());
	world.ws.groups[0].cash = ogs::port_to_money(43.0);
	REQUIRE(!world.ws.banks.empty());
	world.ws.banks.begin()->second.cash = ogs::port_to_money(47.0);
	world.ws.deposit_insurance["XGS"].fund = ogs::port_to_money(59.0);
	world.ws.construction_projects.push_back(ogs::ConstructionProject{});
	world.ws.construction_projects.back().reserved =
		ogs::port_to_money(53.0);

	const save::Value document = pocket_document(world);
	const bool treasury_on = bool(document.get("national_treasury", false));
	const bool pooled = world_has_pooled_cash(document);

	double manifest_total = 0.0;
	int counted = 0;
	REQUIRE(manifest_cash_total(document, treasury_on, pooled, manifest_total,
		counted));
	// Sanidade: o mundo de bolso tem caixa em varios lugares; se o casamento
	// do manifesto quebrar, a contagem despenca.
	CHECK(counted >= 15);

	// Toda folha `cash`/`signed` incondicional precisa EXISTIR no documento
	// (caminho do manifesto errado = teste reprova).
	std::vector<Leaf> leaves;
	collect_leaves(document, "", leaves);
	for (const char* required : {"transport_cash", "foreign_cash",
			"construction_cash", "cities[*].firm_cash",
			"cities[*].pop.savings", "cities[*].region.cash",
			"banks.banks.*.cash", "groups[*].cash"}) {
		CAPTURE(required);
		bool found = false;
		for (const Leaf& leaf : leaves) {
			if (save::money_path_matches(required, leaf.path)) {
				found = true;
				break;
			}
		}
		CHECK(found);
	}

	// A identidade: soma das folhas do manifesto == agregado do nucleo. Uma
	// folha monetaria nova em `money_total` sem entrada no manifesto aparece
	// aqui como diferenca.
	REQUIRE(world.core.money_total() != 0.0);  // o teste nao e' vacuo
	// Item QA (5) + BORDA: o lado do DOCUMENTO e' misto por desenho - folha
	// migrada sai INT em ticks (v48), folha ainda `double` no nucleo
	// (`groups[*].cash`, `cities[*].firm_cash`, ...) sai FLOAT em unidades. O
	// helper acima normaliza INT/1e4 para comparar com o agregado `double` do
	// nucleo; a identidade continua sendo o detector de folha esquecida.
	CHECK(manifest_total == Approx(world.core.money_total()).epsilon(1e-9));
}

TEST_CASE("save/dinheiro: banks.cash e deposit_insurance.fund saem INT e voltam exatos (D-139 leva 3)") {
	ogs::test::PocketWorld source;
	REQUIRE(!source.ws.banks.empty());
	ogs::Bank& bank = source.ws.banks.begin()->second;
	// Valores nao multiplos de unidade: 1.234.567 ticks e 7.654.321 ticks.
	bank.cash = ogs::Money::from_ticks(1234567);
	source.ws.deposit_insurance["XGS"].fund = ogs::Money::from_ticks(7654321);

	const save::Value document = pocket_document(source);
	std::vector<Leaf> leaves;
	collect_leaves(document, "", leaves);
	const save::Value* cash_leaf = nullptr;
	const save::Value* fund_leaf = nullptr;
	for (const Leaf& leaf : leaves) {
		if (leaf.path.rfind("banks.banks.", 0) == 0
				&& ends_with(leaf.path, ".cash")) {
			cash_leaf = leaf.value;
		}
		if (leaf.path.rfind("bank_crisis.funds.", 0) == 0
				&& ends_with(leaf.path, ".fund")) {
			fund_leaf = leaf.value;
		}
	}
	REQUIRE(cash_leaf != nullptr);
	REQUIRE(fund_leaf != nullptr);
	// A folha `cash` do manifesto e' escrita por `money_to_save`: INT em
	// TICKS, nao FLOAT em unidades.
	CHECK(cash_leaf->get_type() == save::Value::INT);
	CHECK(fund_leaf->get_type() == save::Value::INT);
	CHECK(static_cast<long long>(*cash_leaf) == 1234567);
	CHECK(static_cast<long long>(*fund_leaf) == 7654321);

	ogs::test::PocketWorld target;
	REQUIRE(target.ws.active);
	save::from_value(target.ws, target.core, document);
	CHECK(target.ws.active);
	CHECK(save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.banks.count(bank.id) == 1);
	CHECK(target.ws.banks.at(bank.id).cash.ticks == 1234567);
	REQUIRE(target.ws.deposit_insurance.count("XGS") == 1);
	CHECK(target.ws.deposit_insurance.at("XGS").fund.ticks == 7654321);
	CHECK(target.core.money_total() == Approx(source.core.money_total()));
}

TEST_CASE("money_paths_complete: toda folha escrita por money_to_save esta no manifesto (E2)") {
	namespace fs = std::filesystem;
	const fs::path dir = fs::path(OPENGS_SOURCE_DIR) / "src" / "sim" / "save";
	REQUIRE(fs::is_directory(dir));

	// Call sites sem chave literal: a celula e' montada em memoria e entra no
	// container DEPOIS, entao o caminho final nao aparece na chamada. Qualquer
	// outro slot sem chave reprova — ancore a chave ou registre aqui o caminho
	// do manifesto que o container ja' cobre.
	struct Unanchored {
		const char* file;
		const char* slot;
	};
	const Unanchored allowed[] = {
		{"city.cpp", "revenue_cell"},           // cities[*].revenue_by_product[*]
		{"city.cpp", "service_revenue_cell"},   // cities[*].services[*].revenue
		{"city.cpp", "import_value_cell"},      // cities[*].import_value[*]
		{"city.cpp", "export_value_cell"},      // cities[*].export_value[*]
		{"finance.cpp", "bonds[sim_str(row.first.c_str())]"},  // monetary.gov_bonds.*
		// B1: arrays de folhas Money (o item e' montado no Array e o caminho
		// final depende do indice; o manifesto cobre o padrao `[*]`).
		{"pop.cpp", "wage_income_levels[level]"},  // ...pop.labor.wage_income_by_level[*]
		{"pop.cpp", "strata_savings[s]"},          // ...pop.strata.savings[*]
		{"pop.cpp", "strata_debt[s]"},             // ...pop.strata.debt[*]
		{"region.cpp", "region_savings[s]"},       // ...region.strata.savings[*]
	};
	const std::size_t allowed_count = sizeof(allowed) / sizeof(allowed[0]);
	std::vector<bool> seen(allowed_count, false);

	const save::MoneyPaths& manifest = save::money_paths();
	int files = 0;
	int sites = 0;
	int anchored = 0;
	for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
		if (!entry.is_regular_file() || entry.path().extension() != ".cpp") {
			continue;
		}
		const std::string name = entry.path().filename().string();
		if (name == "money_io.cpp") {
			continue;  // a definicao da porta, nao um escritor
		}
		++files;
		const std::string text = read_text_file(entry.path().string());
		REQUIRE_MESSAGE(!text.empty(), name);
		const std::string needle = "money_to_save(";
		std::size_t at = text.find(needle);
		while (at != std::string::npos) {
			const std::string argument =
				first_argument(text, at + needle.size() - 1);
			const std::string key = literal_key(argument);
			++sites;
			if (key.empty()) {
				bool matched = false;
				for (std::size_t index = 0; index < allowed_count; ++index) {
					if (name == allowed[index].file
							&& argument == allowed[index].slot) {
						seen[index] = true;
						matched = true;
					}
				}
				CHECK_MESSAGE(matched, name
					<< ": call site sem chave literal fora da allowlist: '"
					<< argument << "'");
			} else {
				++anchored;
				// O ultimo segmento do caminho do manifesto e' o nome da folha
				// (o container fica implicito no writer). Chave nova fora do
				// manifesto reprova aqui.
				bool listed = false;
				for (const save::MoneyPath& path : manifest.paths) {
					if (last_path_segment(path.path) == key) {
						listed = true;
						break;
					}
				}
				CHECK_MESSAGE(listed, name << ": folha '" << key
					<< "' escrita por money_to_save e fora do manifesto "
						"money_paths.json");
			}
			at = text.find(needle, at + needle.size());
		}
	}

	// Nao virar vacuidade: os escritores atuais tem 13 call sites (9 com chave
	// literal + 4 allowlistados). Contagem menor = writer sumiu; maior = a
	// varredura nao acompanhou um escritor novo.
	CHECK(files >= 2);
	CHECK(sites >= 13);
	CHECK(anchored >= 9);
	for (std::size_t index = 0; index < allowed_count; ++index) {
		CHECK_MESSAGE(seen[index], "call site sem chave literal sumiu/mudou: "
			<< allowed[index].file << " " << allowed[index].slot);
	}
}

TEST_CASE("save/dinheiro: v47 legado le FLOAT em unidades (mesmo valor de antes)") {
	ogs::Money value;
	save::reset_money_load_diagnostics();
	REQUIRE(save::money_from_save(save::Value(1234.5678), 47,
		"groups[0].cash", value));
	CHECK(value.ticks == ogs::Money::from_units_double(1234.5678).ticks);
	CHECK(save::money_load_diagnostics().errors == 0);

	// v47 com INT tambem era aceito antes (o `double(Value)` do shim
	// convertia); o B5c preserva isso.
	REQUIRE(save::money_from_save(save::Value(77), 47, "groups[0].cash", value));
	CHECK(value.ticks == ogs::Money::from_units_double(77.0).ticks);
}

TEST_CASE("save/dinheiro: v48 recusa FLOAT numa folha do manifesto (money_type_mismatch)") {
	// `save_mixed_refused` (doc §5.4, ii): um save sintetico v48 com FLOAT numa
	// folha do manifesto e' recusado — nunca convertido. O `kSaveVersion` ja'
	// e' 48 (BORDA), entao a regra vale para o save real.
	ogs::Money value;
	save::reset_money_load_diagnostics();
	CHECK_FALSE(save::money_from_save(save::Value(1234.5), 48,
		"groups[0].cash", value));
	CHECK(value.ticks == 0);
	const save::MoneyLoadDiagnostics& diagnostics =
		save::money_load_diagnostics();
	CHECK(diagnostics.errors == 1);
	CHECK(diagnostics.code == save::kMoneyTypeMismatch);
	CHECK(diagnostics.path == "groups[0].cash");

	// INT em v48 e' o formato certo: tudo passa a ser tick.
	save::reset_money_load_diagnostics();
	REQUIRE(save::money_from_save(
		save::Value(static_cast<long long>(123456789)), 48,
		"groups[0].cash", value));
	CHECK(value.ticks == 123456789);
	CHECK(save::money_load_diagnostics().errors == 0);

	// v48 com FLOAT na folha dos vasos do mundo tambem reprova (a BORDA os
	// trouxe para a porta unica): o guardiao cobre `transport_cash`.
	save::reset_money_load_diagnostics();
	CHECK_FALSE(save::money_from_save(save::Value(1.0), 48,
		"transport_cash", value));
	CHECK(save::money_load_diagnostics().code == save::kMoneyTypeMismatch);
	CHECK(save::money_load_diagnostics().path == "transport_cash");

	// Save de dev (`kSaveVersion + 1000`): INT e' aceito como tick.
	save::Value dev_int(static_cast<long long>(40000));
	REQUIRE(save::money_from_save(dev_int, ogs::kSaveVersion + 1000,
		"groups[0].cash", value));
	CHECK(value.ticks == 40000);
}

TEST_CASE("save/dinheiro: folha fora do manifesto reprova (money_path_unlisted)") {
	ogs::Money value;
	save::reset_money_load_diagnostics();
	CHECK_FALSE(save::money_from_save(save::Value(10.0), 47,
		"cities[0].campo_inventado", value));
	CHECK(save::money_load_diagnostics().code == save::kMoneyPathUnlisted);

	// Tipo nao numerico (string) em folha do manifesto tambem e' erro nomeado
	// — antes o shim devolvia 0 em silencio.
	save::reset_money_load_diagnostics();
	CHECK_FALSE(save::money_from_save(save::Value("nada"), 47,
		"foreign_cash", value));
	CHECK(save::money_load_diagnostics().code == save::kMoneyTypeMismatch);
}

TEST_CASE("save/dinheiro: check_nonneg acusa a conta certa no load (C1)") {
	ogs::Money value;
	// Conta de caixa negativa: erro nomeando o caminho.
	save::reset_money_load_diagnostics();
	CHECK_FALSE(save::money_from_save(save::Value(-5.0), 47,
		"cities[0].firm_cash", value));
	CHECK(value.ticks == 0);
	const save::MoneyLoadDiagnostics& diagnostics =
		save::money_load_diagnostics();
	REQUIRE(diagnostics.errors == 1);
	CHECK(diagnostics.code == save::kMoneyNegativeAccount);
	CHECK(diagnostics.path == "cities[0].firm_cash");
	CHECK(diagnostics.detail.find("cities[*].firm_cash") != std::string::npos);

	// Sub-tick negativo (< 0,5 tick) vira 0 ao arredondar e NAO e' violacao:
	// o v47 tem residuos de `double` dessa ordem e eles nao sao divida.
	save::reset_money_load_diagnostics();
	REQUIRE(save::money_from_save(save::Value(-0.00004), 47,
		"cities[0].firm_cash", value));
	CHECK(value.ticks == 0);
	CHECK(save::money_load_diagnostics().errors == 0);

	// Lista fechada de assinadas: `foreign_cash` e o Tesouro podem negativar.
	save::reset_money_load_diagnostics();
	REQUIRE(save::money_from_save(save::Value(-928122843.62), 47,
		"foreign_cash", value));
	CHECK(value.ticks < 0);
	REQUIRE(save::money_from_save(save::Value(-100.0), 47,
		"treasury.nations.XGS", value));
	CHECK(value.ticks < 0);
	// Acumulador nunca passa por check_nonneg: `service_profit` e
	// `pop.transfers` negativos sao legitimos (medido: -69025,31 em 344/849
	// cidades no save v47 de 30 d).
	REQUIRE(save::money_from_save(save::Value(-69025.31), 47,
		"cities[3].service_profit", value));
	CHECK(value.ticks < 0);
	REQUIRE(save::money_from_save(save::Value(-12.0), 47,
		"cities[3].pop.transfers", value));
	CHECK(value.ticks < 0);
	CHECK(save::money_load_diagnostics().errors == 0);
}

TEST_CASE("save/dinheiro: escrita e leitura preservam os ticks (v48)") {
	// BORDA: com `kSaveVersion >= 48` a escrita sai INT cru (ticks) e a
	// leitura devolve os MESMOS ticks (a verdade e' o inteiro).
	ogs::Money original = ogs::Money::from_ticks(123456789);
	save::Value slot;
	save::money_to_save(slot, original);
	CHECK(slot.get_type() == save::Value::INT);
	CHECK(static_cast<long long>(slot) == original.ticks);

	ogs::Money loaded;
	save::reset_money_load_diagnostics();
	REQUIRE(save::money_from_save(slot, ogs::kSaveVersion, "groups[0].cash",
		loaded));
	CHECK(loaded.ticks == original.ticks);

	// A escrita nunca grava caixa negativo.
	save::money_to_save(slot, save::money_clamp_nonneg(
		ogs::Money::from_ticks(-3)));
	CHECK(static_cast<long long>(slot) == 0);
}

TEST_CASE("save/dinheiro: dia 1 do mundo de bolso aceita foreign_cash ASSINADO (9.1a)") {
	// Doc 7.6/9.1: o gate de 90 d abre o dia 1 com o exterior financiando a
	// importacao — `foreign_cash` NEGATIVO. O load tem de aceitar a conta
	// assinada (lista fechada: `foreign_cash` e `treasury.nations.*`) e
	// recusar, nomeando, uma conta de CAIXA comum negativa.
	ogs::test::PocketWorld source;
	source.ws.day = 1;
	source.ws.foreign_cash = ogs::port_to_money(-928122843.62);
	save::Value document = pocket_document(source);

	ogs::test::PocketWorld target;
	REQUIRE(target.ws.active);
	save::from_value(target.ws, target.core, document);
	CHECK(target.ws.active);
	CHECK(save::money_load_diagnostics().errors == 0);
	CHECK(target.ws.day == 1);
	CHECK(target.ws.foreign_cash.ticks < 0);
	CHECK(target.ws.foreign_cash == source.ws.foreign_cash);
	CHECK(target.core.money_total() == source.core.money_total());

	// A MESMA folha assinada continua valendo no dia 1 depois do round-trip.
	save::Value roundtrip = pocket_document(target);
	ogs::test::PocketWorld reloaded;
	REQUIRE(reloaded.ws.active);
	save::from_value(reloaded.ws, reloaded.core, roundtrip);
	CHECK(reloaded.ws.active);
	CHECK(reloaded.ws.foreign_cash.ticks < 0);
	CHECK(save::money_load_diagnostics().errors == 0);

	// Conta de caixa comum (conta bancaria da cidade) negativa no MESMO
	// documento: o guardiao recusa o save e nomeia a conta — o sinal so' e'
	// legal na lista fechada.
	save::Value broken = pocket_document(source);
	save::Value& cities = broken["cities"];
	REQUIRE(cities.get_type() == save::Value::ARRAY);
	REQUIRE(cities.size() > 0);
	save::Value& accounts = cities[0]["bank_accounts"];
	if (accounts.get_type() != save::Value::ARRAY) {
		accounts = save::Value::make_array();
	}
	save::Value account = save::Value::make_object();
	account["bank_id"] = "AAA/public";
	// v48: a folha e' INT em ticks (-5 unidades = -50000 ticks).
	account["firm"] = static_cast<long long>(-50000);
	account["service"] = static_cast<long long>(0);
	accounts.append(account);
	ogs::test::PocketWorld refused;
	REQUIRE(refused.ws.active);
	save::from_value(refused.ws, refused.core, broken);
	CHECK_FALSE(refused.ws.active);
	const save::MoneyLoadDiagnostics& diagnostics =
		save::money_load_diagnostics();
	REQUIRE(diagnostics.errors >= 1);
	CHECK(diagnostics.code == save::kMoneyNegativeAccount);
	CHECK(diagnostics.path == "cities[*].bank_accounts[*].firm");
}

TEST_CASE("save/dinheiro: load real recusa folha migrada invalida e aceita a limpa") {
	ogs::test::PocketWorld source;
	save::Value document = pocket_document(source);
	REQUIRE(document.has("foreign_cash"));

	// Folha migrada com tipo invalido: o guardiao recusa o save inteiro.
	document["foreign_cash"] = "corrompido";
	ogs::test::PocketWorld target;
	REQUIRE(target.ws.active);
	save::from_value(target.ws, target.core, document);
	CHECK_FALSE(target.ws.active);
	CHECK(save::money_load_diagnostics().errors == 1);
	CHECK(save::money_load_diagnostics().code == save::kMoneyTypeMismatch);

	// Load do mesmo mundo com o documento limpo volta a ser aceito (o
	// diagnostico e' zerado no inicio de cada load).
	ogs::test::PocketWorld clean;
	const save::Value saved = pocket_document(clean);
	ogs::test::PocketWorld reloaded;
	REQUIRE(reloaded.ws.active);
	save::from_value(reloaded.ws, reloaded.core, saved);
	CHECK(reloaded.ws.active);
	CHECK(save::money_load_diagnostics().errors == 0);
	CHECK(reloaded.core.money_total() == Approx(clean.core.money_total()));
}

TEST_CASE("save/dinheiro: migracao de leitura v47 -> v48 converte UMA vez e conserva o total (BORDA)") {
	// Doc §5.2: um save v47 guarda FLOAT em unidades. A carga converte cada
	// folha do manifesto com `llround(unidades * 1e4)` UMA vez; depois disso
	// os ticks sao a verdade. O teste monta o v47 a partir de um documento
	// v48 real (INT -> FLOAT), poe um valor sub-tick para provar o
	// arredondamento e compara o total do mundo ANTES e DEPOIS.
	ogs::test::PocketWorld source;
	source.ws.transport_cash = ogs::port_to_money(11.0);
	source.ws.construction_cash = ogs::port_to_money(13.0);
	source.ws.foreign_cash = ogs::Money::from_units_double(-7.0);
	REQUIRE(!source.ws.cities.empty());
	source.ws.cities[0].firm_cash = ogs::port_to_money(17.0);
	REQUIRE(!source.ws.groups.empty());
	source.ws.groups[0].cash = ogs::port_to_money(43.0);

	save::Value document = pocket_document(source);
	int converted = 0;
	to_legacy_units(document, "", converted);
	REQUIRE(converted > 0);
	// Valor sub-tick (0,00005 unidade = 0,5 tick) para provar `llround` meio
	// para longe do zero: 11 + 0,00005 = 11,00005 -> 110001 ticks.
	document["transport_cash"] = 11.00005;
	document["version"] = 47;
	save::Value legacy = without_keys(document,
		{"money_scale", "money_paths_version"});
	REQUIRE(legacy["version"].get_type() == save::Value::INT);
	CHECK_FALSE(legacy.has("money_scale"));

	// Total do mundo ANTES da conversao (soma das folhas `cash` do documento,
	// normalizada para unidades) e o numero de contas que `money_total` soma.
	const bool treasury_on = bool(legacy.get("national_treasury", false));
	const bool pooled = world_has_pooled_cash(legacy);
	double before_units = 0.0;
	int accounts = 0;
	REQUIRE(manifest_cash_total(legacy, treasury_on, pooled, before_units,
		accounts));
	CHECK(accounts > 0);

	ogs::test::PocketWorld target;
	REQUIRE(target.ws.active);
	save::from_value(target.ws, target.core, legacy);
	CHECK(target.ws.active);
	CHECK(save::money_load_diagnostics().errors == 0);
	// A migracao contou as folhas FLOAT convertidas (diagnostico, nao save).
	// O contador conta CHAMADAS: o leitor de `pop.strata.savings` passa duas
	// vezes pela mesma folha (leitura adiantada + final), entao o total pode
	// exceder o numero de folhas distintas do documento.
	CHECK(save::money_load_diagnostics().migrated >= converted);
	// Folha convertida com `llround`: 11,00005 un -> 110001 ticks.
	CHECK(target.ws.transport_cash.ticks == 110001);
	CHECK(target.ws.construction_cash == source.ws.construction_cash);
	CHECK(target.ws.foreign_cash == source.ws.foreign_cash);

	// Total DEPOIS: dentro de 1 tick por conta da identidade (cada conta
	// arredonda isolada; nada e' compensado).
	const double after_units = target.core.money_total();
	CHECK(std::abs(after_units - before_units)
		<= static_cast<double>(accounts) * 1.0e-4);

	// Idempotencia: carregar o v48 gerado de novo devolve os MESMOS ticks
	// (roundtrip proibido; ticks sao a verdade).
	const save::Value v48 = pocket_document(target);
	CHECK(v48["version"].get_type() == save::Value::INT);
	CHECK(static_cast<long long>(v48["version"]) == ogs::kSaveVersion);
	CHECK(v48["money_scale"].get_type() == save::Value::INT);
	CHECK(static_cast<long long>(v48["money_scale"]) == ogs::kMoneyScale);
	CHECK(static_cast<long long>(v48["transport_cash"]) == 110001);
	ogs::test::PocketWorld reloaded;
	REQUIRE(reloaded.ws.active);
	save::from_value(reloaded.ws, reloaded.core, v48);
	CHECK(reloaded.ws.active);
	CHECK(reloaded.ws.transport_cash.ticks == 110001);
	CHECK(reloaded.ws.construction_cash.ticks
		== target.ws.construction_cash.ticks);
	CHECK(reloaded.core.money_total() == Approx(target.core.money_total()));
}

TEST_CASE("save/dinheiro: v48 sem money_scale valido e' recusado (guarda da escala)") {
	ogs::test::PocketWorld source;
	save::Value document = pocket_document(source);
	REQUIRE(static_cast<long long>(document["money_scale"]) == ogs::kMoneyScale);

	// Escala errada: recusa fatal (o mundo nao fica ativo) e nada e' lido.
	save::Value broken = without_keys(document,
		{"money_scale", "money_paths_version"});
	broken["money_scale"] = static_cast<long long>(9000);
	broken["money_paths_version"] = static_cast<long long>(1);
	ogs::test::PocketWorld refused;
	REQUIRE(refused.ws.active);
	save::from_value(refused.ws, refused.core, broken);
	CHECK_FALSE(refused.ws.active);
	CHECK(save::money_load_diagnostics().errors >= 1);
	CHECK(save::money_load_diagnostics().code == save::kMoneyScaleMismatch);

	// v48 sem as chaves (documento invalido): mesma recusa.
	ogs::test::PocketWorld missing;
	REQUIRE(missing.ws.active);
	save::from_value(missing.ws, missing.core,
		without_keys(document, {"money_scale", "money_paths_version"}));
	CHECK_FALSE(missing.ws.active);
	CHECK(save::money_load_diagnostics().code == save::kMoneyScaleMismatch);

	// Documento valido continua sendo aceito.
	ogs::test::PocketWorld ok;
	save::from_value(ok.ws, ok.core, document);
	CHECK(ok.ws.active);
	CHECK(save::money_load_diagnostics().errors == 0);
}

TEST_CASE("save/dinheiro: load recusado NAO vira mundo novo no tick (D-140/QA b)") {
	// O tick da fachada só pode auto-inicializar o cenário quando o mundo
	// nunca foi carregado. Um documento recusado marca `load_refused` e a
	// porta `may_bootstrap` devolve false — falha explícita, nunca um cenário
	// novo silencioso por cima do save inválido.
	ogs::test::PocketWorld source;
	save::Value broken = pocket_document(source);
	broken["foreign_cash"] = "corrompido";

	ogs::test::PocketWorld target;
	REQUIRE(target.ws.active);
	REQUIRE_FALSE(target.ws.load_refused);
	CHECK_FALSE(save::may_bootstrap(target.ws));  // já carregado
	save::from_value(target.ws, target.core, broken);
	CHECK_FALSE(target.ws.active);
	CHECK(target.ws.load_refused);
	CHECK_FALSE(save::may_bootstrap(target.ws));

	// A recusa por VERSÃO futura também arma a mesma trava.
	ogs::test::PocketWorld future;
	future.ws.active = false;
	future.ws.load_refused = false;
	REQUIRE(save::may_bootstrap(future.ws));  // bootstrap legítimo
	save::Value future_doc = pocket_document(source);
	future_doc["version"] = static_cast<long long>(ogs::kSaveVersion) + 1;
	save::from_value(future.ws, future.core, future_doc);
	CHECK_FALSE(future.ws.active);
	CHECK(future.ws.load_refused);
	CHECK_FALSE(save::may_bootstrap(future.ws));

	// Um load LIMPO depois limpa a marca (a recusa vale para o documento
	// recusado, não envenena a instância para sempre).
	save::Value clean = pocket_document(source);
	save::from_value(target.ws, target.core, clean);
	CHECK(target.ws.active);
	CHECK_FALSE(target.ws.load_refused);
	CHECK_FALSE(save::may_bootstrap(target.ws));
}
