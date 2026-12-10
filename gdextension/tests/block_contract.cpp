// Implementacao do contrato v1 por diff de save (ver block_contract.h).
#include "block_contract.h"

#include "sim/sim_core.h"

#include <cmath>
#include <sstream>

namespace ogs::test {
namespace {

const save::Value kEmpty;

const save::Value& field(const save::Value& value, const char* key) {
	return value.get(key, kEmpty);
}

std::string text(const save::Value& value, const char* key) {
	const save::Value& item = field(value, key);
	return item.get_type() == save::Value::STRING
		? static_cast<std::string>(item) : std::string();
}

// Texto canonico de uma folha. Inclui o tipo para que uma troca INT->FLOAT
// (que muda o JSON do save) apareca como mudanca. FLOAT usa hexfloat: e' o
// mesmo double bit a bit, sem depender do arredondamento do stream.
std::string scalar_text(const save::Value& value) {
	switch (value.get_type()) {
	case save::Value::NIL:
		return "nil";
	case save::Value::BOOL:
		return static_cast<bool>(value) ? "bool:true" : "bool:false";
	case save::Value::INT:
		return "int:" + std::to_string(static_cast<long long>(value));
	case save::Value::FLOAT: {
		const double number = static_cast<double>(value);
		if (std::isnan(number)) {
			return "float:nan";
		}
		if (std::isinf(number)) {
			return number < 0.0 ? "float:-inf" : "float:inf";
		}
		std::ostringstream out;
		out << std::hexfloat << number;
		return "float:" + out.str();
	}
	case save::Value::STRING:
		return "str:" + static_cast<std::string>(value);
	case save::Value::ARRAY:
		return "array:[]";
	case save::Value::DICTIONARY:
		return "dict:{}";
	}
	return "nil";
}

void flatten_into(const save::Value& value, const std::string& prefix,
		LeafMap& out) {
	if (value.get_type() == save::Value::DICTIONARY) {
		if (value.size() == 0) {
			out[prefix] = "dict:{}";
			return;
		}
		for (const auto& entry : value.entries()) {
			const std::string path = prefix.empty()
				? entry.first : prefix + "." + entry.first;
			flatten_into(entry.second, path, out);
		}
		return;
	}
	if (value.get_type() == save::Value::ARRAY) {
		if (value.size() == 0) {
			out[prefix] = "array:[]";
			return;
		}
		for (int index = 0; index < value.size(); ++index) {
			flatten_into(value[index],
				prefix + "[" + std::to_string(index) + "]", out);
		}
		return;
	}
	out[prefix] = scalar_text(value);
}

} // namespace

LeafMap flatten_leaves(const save::Value& root) {
	LeafMap leaves;
	flatten_into(root, std::string(), leaves);
	return leaves;
}

std::vector<LeafChange> diff_leaves(const LeafMap& before,
		const LeafMap& after) {
	std::vector<LeafChange> changes;
	auto left = before.begin();
	auto right = after.begin();
	while (left != before.end() || right != after.end()) {
		if (right == after.end()
				|| (left != before.end() && left->first < right->first)) {
			changes.push_back(LeafChange{left->first, left->second,
				std::string()});
			++left;
			continue;
		}
		if (left == before.end() || right->first < left->first) {
			changes.push_back(LeafChange{right->first, std::string(),
				right->second});
			++right;
			continue;
		}
		if (left->second != right->second) {
			changes.push_back(LeafChange{left->first, left->second,
				right->second});
		}
		++left;
		++right;
	}
	return changes;
}

bool path_matches(const std::string& pattern, const std::string& path) {
	std::size_t pattern_index = 0;
	std::size_t path_index = 0;
	std::size_t star_index = std::string::npos;
	std::size_t star_path = 0;
	while (path_index < path.size()) {
		if (pattern_index < pattern.size()
				&& pattern[pattern_index] == '*') {
			star_index = pattern_index++;
			star_path = path_index;
		} else if (pattern_index < pattern.size()
				&& pattern[pattern_index] == path[path_index]) {
			++pattern_index;
			++path_index;
		} else if (star_index != std::string::npos) {
			pattern_index = star_index + 1;
			path_index = ++star_path;
		} else {
			return false;
		}
	}
	while (pattern_index < pattern.size()
			&& pattern[pattern_index] == '*') {
		++pattern_index;
	}
	return pattern_index == pattern.size();
}

std::string contract_path(const std::string& name) {
	const std::string base = std::string(OPENGS_SOURCE_DIR)
		+ "/tests/fixtures/blocks/contracts/";
	return name.size() >= 5 && name.compare(name.size() - 5, 5, ".json") == 0
		? base + name : base + name + ".writes.json";
}

bool load_contract(const std::string& path, WriteContract& out,
		std::string& error) {
	save::Value root;
	if (!save::parse_json_file(path, root, error)) {
		return false;
	}
	if (root.get_type() != save::Value::DICTIONARY) {
		error = "contrato: raiz nao e' objeto (" + path + ")";
		return false;
	}
	out = WriteContract{};
	out.block = text(root, "block");
	out.fixture = text(root, "fixture");
	if (out.block.empty() || out.fixture.empty()) {
		error = "contrato: 'block'/'fixture' ausentes (" + path + ")";
		return false;
	}
	const save::Value& phases = field(root, "phases");
	if (phases.get_type() != save::Value::ARRAY) {
		error = "contrato: 'phases' ausente (" + path + ")";
		return false;
	}
	for (int index = 0; index < phases.size(); ++index) {
		out.phases.push_back(static_cast<std::string>(phases[index]));
	}
	const save::Value& allow = field(root, "allow");
	if (allow.get_type() != save::Value::ARRAY) {
		error = "contrato: 'allow' ausente (" + path + ")";
		return false;
	}
	for (int index = 0; index < allow.size(); ++index) {
		out.allow.push_back(static_cast<std::string>(allow[index]));
	}
	return true;
}

bool run_block_phase(SimCore& core, const std::string& name,
		std::string& error) {
	if (name == "phase_prices") {
		core.phase_prices();
		return true;
	}
	if (name == "phase_trade") {
		core.phase_trade();
		return true;
	}
	if (name == "phase_national") {
		// B4/F8.5: camada nacional (spot + contrato B2B). No-op sem a flag
		// `rework.external.national_layer`.
		core.phase_national();
		return true;
	}
	if (name == "phase_world") {
		// B4/F8.5: camada mundial (spot + residuo do contrato B2B). No-op
		// sem `rework.external.world_trade`.
		core.phase_world();
		return true;
	}
	if (name == "phase_clamp") {
		// B4/F8.5: limite diario unico por mercado, depois de toda regra de
		// preco.
		core.phase_clamp();
		return true;
	}
	if (name == "phase_power") {
		core.phase_power();
		return true;
	}
	if (name == "phase_power_settle") {
		core.phase_power_settle();
		return true;
	}
	if (name == "phase_agriculture") {
		core.phase_agriculture();
		return true;
	}
	if (name == "phase_storage") {
		core.phase_storage();
		return true;
	}
	if (name == "phase_arrival") {
		core.phase_arrival();
		return true;
	}
	if (name == "phase_fleet") {
		core.phase_fleet();
		return true;
	}
	if (name == "phase_crisis") {
		// `SimCore::phase_crisis` e' a porta do dia do B9: roda
		// `ogs::crisis::phase(ws, core, &bank_money_delta)` e soma o dinheiro
		// bancario do dia em `bank_money_today`, como no tick.
		core.phase_crisis();
		return true;
	}
	if (name == "phase_production") {
		core.phase_production();
		return true;
	}
	if (name == "phase_raw") {
		core.phase_raw();
		return true;
	}
	if (name == "phase_labor") {
		core.phase_labor();
		return true;
	}
	if (name == "phase_demography") {
		core.phase_demography();
		return true;
	}
	if (name == "phase_strata") {
		core.phase_strata();
		return true;
	}
	if (name == "phase_migration") {
		core.phase_migration();
		return true;
	}
	if (name == "phase_social") {
		core.phase_social();
		return true;
	}
	if (name == "phase_income") {
		// B2 (F7.2): a porta do dia do bloco Consumo. Aloca a renda por
		// quintil, compra a cesta (split/legado), sobe a escada de Maslow e
		// fecha a poupanca das familias; so' leitura/escrita publica.
		core.phase_income();
		return true;
	}
	if (name == "phase_bank_deposits") {
		// B5/F9.3: sweep diario dos depositos de funding (regioes + empresas).
		// No-op sem `rework.banks.deposits`.
		core.phase_bank_deposits();
		return true;
	}
	if (name == "phase_credit") {
		// B5/F9.3: a fase bancaria do dia (juro, atraso, amortizacao, calote e
		// dividendo mensal) pelo `bank::phase` do bloco Dinheiro.
		core.phase_credit();
		return true;
	}
	if (name == "phase_fiscal") {
		// B5/F9.3: reconciliacao do Tesouro + prefeitura + dividendos dos
		// grupos. Com o Tesouro ligado a equalizacao diaria nao roda.
		core.phase_fiscal();
		return true;
	}
	if (name == "phase_fx") {
		// B5/F9.3: cambio do dia (drift do flutuante e defesa da banda com as
		// reservas declaradas).
		core.phase_fx();
		return true;
	}
	if (name == "phase_monetary") {
		// B5/F9.3: taxa basica por moeda (regra de Taylor) e emissao do BC
		// controlado ate o teto de senhoriagem.
		core.phase_monetary();
		return true;
	}
	error = "contrato: fase desconhecida: " + name;
	return false;
}

} // namespace ogs::test
