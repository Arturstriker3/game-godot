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
	// G1: classe ISIC Rev.4 da categoria (ex. "C14") e share da classe no
	// valor adicionado da manufatura por nacao. O plano §17.2.4 usa a soma
	// das classes unicas das 16 como proxy DECLARADO do peso das 16 no
	// emprego manufatureiro (o emprego ISIC 2 digitos nao esta carregado).
	std::string isic_class;
	std::map<std::string, double> class_share_of_manufacturing;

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
	double shortfall_cap16 = 0.0;
	double cap_16 = 0.0;
	bool cap_16_available = false;
	std::string cap_16_source;
	double icon_capped_share = 0.0;
	std::map<std::string, double> coverage;  // categoria -> share coberto
	// §17.12 leva A (candidata 2): raiz da cadeia fechada no seed.
	double root_capacity = 0.0;
	double roots = 0.0;
	double root_local_t = 0.0;
	double root_data_t = 0.0;
	double root_imported_t = 0.0;
	std::map<std::string, double> root_local_by_good;
	std::map<std::string, double> root_data_by_good;
	std::map<std::string, double> root_imported_by_good;
	// §17.16 religado: estoque de abertura de fertilizante da PRIMEIRA janela
	// de plantio (soma do mundo). Só é preenchido com `day0_goods` ON.
	double fertilizer_bootstrap_t = 0.0;
};

}  // namespace ogs
