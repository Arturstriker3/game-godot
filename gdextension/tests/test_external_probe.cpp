// R3.0 - sonda do setor externo (rework.external.probe).
//
// A sonda e SO leitura: acumula, por sitio do fantasma e por nacao, os fluxos
// que hoje so existem como debito/credito em `foreign_cash`, alem do comercio
// internacional por nacao/produto e das exportacoes ao fantasma. Com
// `enabled == false` nenhuma escrita acontece (o mundo fica bit-identico).
//
// Casos:
//   a) desligada, `note*` nao escreve nada;
//   b) ligada, fluxo do dia, total do run e total por nacao acompanham;
//   c) `reset_day` zera o dia e preserva os totais; `reset_all` zera tudo;
//   d) comercio real, exportacao ao fantasma e servicos ficam em mapas
//      separados, com valor e quantidade (unit value = valor/quantidade).
#include "doctest/doctest.h"

#include "nlohmann/json.hpp"

#include "sim/world_state.h"

#include <fstream>
#include <map>
#include <set>
#include <string>

using ogs::R3Diag;

namespace {

nlohmann::json load_repo_json(const std::string& relative) {
	std::ifstream in(std::string(OPENGS_REPO_DIR) + "/" + relative);
	REQUIRE_MESSAGE(in.good(), "JSON do repo ausente: " << relative);
	nlohmann::json value;
	in >> value;
	return value;
}

}  // namespace

TEST_CASE("R3.0: sonda desligada nao escreve nada") {
	R3Diag probe;
	probe.note("subsistence_grant", "AAA", 12.5);
	probe.note_export_real("AAA", "wheat", 100.0, 2.5);
	probe.note_export_phantom("AAA", "iron", 50.0, 1.0);
	probe.note_service_export("AAA", "tourism", 7.0);
	CHECK(probe.day_flow.empty());
	CHECK(probe.total_flow.empty());
	CHECK(probe.total_by_nation.empty());
	CHECK(probe.export_value.empty());
	CHECK(probe.phantom_value.empty());
	CHECK(probe.service_value.empty());
}

TEST_CASE("R3.0: sonda acumula fluxo do dia, total e por nacao") {
	R3Diag probe;
	probe.enabled = true;
	probe.note("subsistence_grant", "AAA", 10.0);
	probe.note("subsistence_grant", "BBB", 4.0);
	probe.note("gold_convert", "AAA", 1.0);
	CHECK(probe.day_flow["subsistence_grant"] == doctest::Approx(14.0));
	CHECK(probe.total_flow["subsistence_grant"] == doctest::Approx(14.0));
	CHECK(probe.total_by_nation["subsistence_grant|AAA"]
		== doctest::Approx(10.0));
	CHECK(probe.total_by_nation["subsistence_grant|BBB"]
		== doctest::Approx(4.0));
	// O mesmo fluxo continua somando no dia seguinte sem reset.
	probe.note("subsistence_grant", "AAA", 2.0);
	CHECK(probe.day_flow["subsistence_grant"] == doctest::Approx(16.0));
	CHECK(probe.total_flow["subsistence_grant"] == doctest::Approx(16.0));
}

TEST_CASE("R3.0: reset do dia preserva os totais; reset_all zera tudo") {
	R3Diag probe;
	probe.enabled = true;
	probe.note("fuel_import", "AAA", 3.0);
	probe.note_export_real("AAA", "wheat", 9.0, 1.5);
	probe.reset_day();
	CHECK(probe.day_flow.empty());
	CHECK(probe.total_flow["fuel_import"] == doctest::Approx(3.0));
	CHECK(probe.export_value["AAA|wheat"] == doctest::Approx(9.0));
	probe.note("fuel_import", "AAA", 1.0);
	CHECK(probe.day_flow["fuel_import"] == doctest::Approx(1.0));
	CHECK(probe.total_flow["fuel_import"] == doctest::Approx(4.0));
	probe.reset_all();
	CHECK(probe.day_flow.empty());
	CHECK(probe.total_flow.empty());
	CHECK(probe.total_by_nation.empty());
	CHECK(probe.export_value.empty());
	CHECK(probe.export_qty.empty());
	CHECK(probe.import_value.empty());
	CHECK(probe.import_qty.empty());
	CHECK(probe.phantom_value.empty());
	CHECK(probe.phantom_qty.empty());
	CHECK(probe.service_value.empty());
}

TEST_CASE("R3.0: comercio real, fantasma e servicos em mapas separados") {
	R3Diag probe;
	probe.enabled = true;
	probe.note_export_real("AAA", "wheat", 100.0, 2.5);
	probe.note_import_real("BBB", "wheat", 100.0, 2.5);
	probe.note_export_phantom("AAA", "iron", 50.0, 1.0);
	probe.note_service_export("AAA", "tourism", 7.0);
	CHECK(probe.export_value["AAA|wheat"] == doctest::Approx(100.0));
	CHECK(probe.export_qty["AAA|wheat"] == doctest::Approx(2.5));
	CHECK(probe.import_value["BBB|wheat"] == doctest::Approx(100.0));
	CHECK(probe.import_qty["BBB|wheat"] == doctest::Approx(2.5));
	CHECK(probe.phantom_value["AAA|iron"] == doctest::Approx(50.0));
	CHECK(probe.phantom_qty["AAA|iron"] == doctest::Approx(1.0));
	CHECK(probe.service_value["AAA|tourism"] == doctest::Approx(7.0));
	// O fantasma nao entra no comercio real e vice-versa.
	CHECK(probe.export_value.count("AAA|iron") == 0);
	CHECK(probe.phantom_value.count("AAA|wheat") == 0);
	// Os fluxos agregados do BoP sao a soma dos sitios.
	CHECK(probe.total_flow["goods_export_real"] == doctest::Approx(100.0));
	CHECK(probe.total_flow["goods_import_real"] == doctest::Approx(100.0));
	CHECK(probe.total_flow["goods_export_phantom"] == doctest::Approx(50.0));
	CHECK(probe.total_flow["services_export_phantom"]
		== doctest::Approx(7.0));
	// Unit value (valor/quantidade) e recuperavel sem mapa extra.
	const double unit_value = probe.export_value["AAA|wheat"]
		/ probe.export_qty["AAA|wheat"];
	CHECK(unit_value == doctest::Approx(40.0));
}

TEST_CASE("R3.0: mapa HS6->bem e parser de dados versionados") {
	const nlohmann::json map = load_repo_json(
		"data/definitions/economy/trade_goods_map.json");
	const nlohmann::json goods = load_repo_json(
		"data/definitions/economy/goods.json");
	const nlohmann::json sources = load_repo_json(
		"data/definitions/economy/external_sources.json");
	REQUIRE(map["schema"] == 1);
	REQUIRE(map.contains("entries"));
	REQUIRE(map["entries"].is_array());
	REQUIRE(map["entries"].size() > 0);
	// O catalogo de bens e a fonte de verdade dos nomes.
	std::set<std::string> good_ids;
	for (const auto& good : goods) {
		good_ids.insert(good.at("id").get<std::string>());
	}
	std::set<std::string> source_ids;
	for (const auto& row : sources.at("sources").items()) {
		source_ids.insert(row.key());
	}
	CHECK(sources.at("spec_9_6_bi").at("status") == "no_data");
	std::map<std::string, double> factor_by_hs6;
	int mapped = 0;
	int no_data = 0;
	for (const auto& entry : map["entries"]) {
		const std::string hs6 = entry.at("hs6").get<std::string>();
		REQUIRE(hs6.size() == 6);
		for (const char ch : hs6) {
			REQUIRE(ch >= '0');
			REQUIRE(ch <= '9');
		}
		const std::string status = entry.at("status").get<std::string>();
		const std::string source = entry.at("source").get<std::string>();
		CHECK(source_ids.count(source) == 1);
		if (status == "mapped") {
			++mapped;
			const std::string good = entry.at("good").get<std::string>();
			CHECK(good_ids.count(good) == 1);
			const double factor = entry.at("factor").get<double>();
			CHECK(factor > 0.0);
			CHECK(factor <= 1.0 + 1e-9);
			factor_by_hs6[hs6] += factor;
		} else {
			REQUIRE(status == "no_data");
			++no_data;
			CHECK(entry.at("good").is_null());
			CHECK(entry.at("factor").get<double>() == 0.0);
			CHECK(!entry.at("reason").get<std::string>().empty());
		}
	}
	CHECK(mapped > 0);
	CHECK(no_data > 0);
	for (const auto& row : factor_by_hs6) {
		// Um HS6 pode ter mais de uma atribuicao, mas a soma nao passa de 1.
		CHECK(row.second <= 1.0 + 1e-9);
	}
}
