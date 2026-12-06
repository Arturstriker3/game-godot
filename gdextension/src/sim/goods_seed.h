#pragma once
// ESCALA §17 (G2) — planejamento PURO do dia 0 da industria de bens.
//
// O dado (`goods_production_2026.json`, G1) entrega o SHARE de valor por
// nacao x categoria; o alvo da cesta (`B_n` do §13.10) entrega o VALOR. O
// planejador converte valor -> tonelada pelo preco do jogo, separa as
// icônicas (top-N com X_c derivado da planta minima) da cauda agregada
// cidade x categoria e fecha a cadeia de insumos transitiva (~10
// intermediarios) para a planta nao nascer sem insumo no dia 1.
//
// Funcao pura: nao toca WorldState, Godot nem dinheiro. O chamador
// (`EconomySim::seed_goods_day0`) executa as linhas com `build_internal`
// (`funding none`) e o vetor de commodities de abertura.
#include "sim/goods_data.h"
#include "world_state.h"

#include <map>
#include <string>
#include <vector>

namespace ogs::goods_seed {

// "Planta minima viavel" e "teto da planta" em t/dia. DECLARADOS no §17.2.2
// (300-1.500 no desenho; o teto duro de memoria e' 3.000). A planta por
// cidade e' limitada tambem por `kMaxPlantCapacityPer100k` (mecanismo G3,
// correcao 2: max_plant_capacity_per_100k).
constexpr double kPlantMinCapacity = 300.0;
constexpr double kPlantMaxCapacity = 1500.0;
constexpr double kPlantHardCap = 3000.0;
constexpr double kMaxPlantCapacityPer100k = 10.0;
constexpr int kIconTarget = 1500;
constexpr int kIconHardCap = 3000;

using ProductionCategory = GoodsProductionCategory;
using ProductionData = GoodsProductionData;

// Linha executavel. `kind`:
//   Plant     -> icônica individual (Building);
//   Aggregate -> cauda cidade x categoria (Building com `aggregate_count`);
//   Stock     -> estoque de abertura de um primario (sem Building).
enum class RowKind { Plant, Aggregate, Stock };

struct Row {
	RowKind kind = RowKind::Plant;
	std::string good;
	std::string nation;
	std::string city;
	int product = -1;
	int recipe = -1;
	double capacity = 0.0;   // t/dia
	double jobs = 0.0;
	double count = 0.0;      // firmas representadas (aggregate)
	double stock = 0.0;      // t (Stock)
	bool iconic = false;
	bool luxury = false;
	bool chain = false;      // insumo da fechadura transitiva
};

struct CategoryReport {
	std::string id;
	double target_units = 0.0;
	double seed_units = 0.0;
	double value_target = 0.0;
	double value_seed = 0.0;
	double icon_share = 0.0;   // share do dado coberto por icônicas
	double tail_share = 0.0;   // share do dado coberto pela cauda
	double x_required = 1.0;   // X_c derivado da planta minima
	int icons = 0;
	int aggregates = 0;
	double aggregate_count = 0.0;
};

struct Plan {
	bool valid = false;
	std::string error;
	std::vector<Row> rows;  // ordem de dependencia: insumos antes dos pais
	std::vector<CategoryReport> categories;
	double target_value = 0.0;
	double seed_value = 0.0;
	double icons = 0.0;
	double aggregates = 0.0;
	double icon_capacity = 0.0;
	double aggregate_capacity = 0.0;
	double aggregate_count = 0.0;
	double shortfall_land = 0.0;  // t/dia que nao coube na zona IND
	double shortfall_jobs = 0.0;  // postos de planta cortados pelo teto ILO
	double icon_capped_share = 0.0;
	std::map<std::string, double> shortfall_land_by_city;
};

// `nation_goods_value`: valor B_n (XGS/dia) da cesta de bens nao-servico por
// nacao, calculado pelo chamador (a formula do §13.10 precisa do aluguel e da
// renda ja' semeados). `land_room_jobs`: trabalhadores livres na zona IND por
// cidade (vazio = sem limite de solo). Sem o dado ou sem valor, o plano e'
// invalido/parcial — nunca inventa nacao.
Plan plan(const WorldState& ws, const ProductionData& data,
		const std::map<std::string, double>& nation_goods_value,
		const std::map<std::string, double>& land_room_jobs);

// Nivel de necessidade do bem (basic/life = 0 -> seed 0,90; luxury = 1 ->
// 0,10), §17.2.1. Fora das 16 categorias o chamador usa `seed_fraction`.
int goods_level(const std::string& id);
bool is_luxury(const std::string& id);
// §17: produto e' uma das 16 categorias de bem final do seed (nao um
// insumo da cadeia). Usado pelo G4 para limitar a regra de demanda corrente
// ao varejo — insumo nao vira alvo de producao por demanda de consumo.
bool is_final_goods(const std::string& id);

}  // namespace ogs::goods_seed
