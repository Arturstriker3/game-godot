#pragma once
// DADO ESTATICO do G1 (`goods_production_2026.json`): share de valor por
// nacao x categoria das 16 categorias da industria de bens. Definicao pura
// (sem WorldState/Godot) para o parser da borda e o planejador compartilharem
// o mesmo tipo.
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ogs {

struct GoodsProductionCategory {
	std::string id;
	double world_value_usd = 0.0;
	std::vector<std::pair<std::string, double>> nations;  // ISO3 -> share

	double nation_share(const std::string& nation) const {
		for (const auto& row : nations) {
			if (row.first == nation) {
				return row.second;
			}
		}
		return 0.0;
	}
};

struct GoodsProductionData {
	bool loaded = false;
	std::vector<GoodsProductionCategory> categories;
	std::map<std::string, std::size_t> index;

	const GoodsProductionCategory* find(const std::string& id) const {
		const auto found = index.find(id);
		return found == index.end() ? nullptr : &categories[found->second];
	}
};

// Relatorio do seed §17 (publicado em status/save aditivo). Numeros em
// t/dia e XGS/dia; `icons`/`aggregates` sao linhas, `firm_count` a contagem
// estatistica da cauda.
struct GoodsSeedReport {
	bool enabled = false;
	bool seeded = false;
	std::string source;
	double target_value = 0.0;
	double seed_value = 0.0;
	double icons = 0.0;
	double aggregates = 0.0;
	double icon_capacity = 0.0;
	double aggregate_capacity = 0.0;
	double firm_count = 0.0;
	double shortfall_land = 0.0;
	double shortfall_jobs = 0.0;
	double icon_capped_share = 0.0;
	std::map<std::string, double> coverage;  // categoria -> share coberto
};

}  // namespace ogs
