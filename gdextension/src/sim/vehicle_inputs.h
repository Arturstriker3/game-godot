#pragma once
// R8.7 (rework.vehicle_inputs) - semente dia-0 de insumos de veiculo nos
// produtores reais (iteracao 1: tires + rubber 20+20 t/d; iteracao 2:
// engine 60, naval_hull 6, steel_structure 6, sensors 12, electrical_material
// 6 t/d), mesmo contrato de R8.6; e sinal 1 nivel da demanda de frota (R8.5)
// aos insumos diretos das receitas de veiculo (lista fechada abaixo).
// docs/economy/vehicle_inputs_r8_7.md.
#include "sim_types.h"
#include "world_state.h"

#include <string>
#include <vector>

namespace ogs {
namespace vehicle_inputs {

struct PlantSpec {
	std::string good;      // tires|rubber|engine|naval_hull|...
	std::string nation;    // ISO3
	double capacity = 0.0; // t/dia
};

struct Row {
	std::string good;
	std::string nation;
	std::string city;
	std::string building_id;
	int product = -1;
	int recipe = -1;
	double capacity = 0.0;
	double cost = 0.0;
};

struct Plan {
	std::vector<Row> rows;
	int missing_city = 0;
	int missing_recipe = 0;
};

// Plantas declaradas da iteracao 2 (30: 5 tires, 4 rubber, 5 engine,
// 3 naval_hull, 3 steel_structure, 5 sensors, 5 electrical_material; totais
// 20/20/60/6/6/12/6 t/d, declared:balancing).
const std::vector<PlantSpec>& input_plants();

// Valida a tabela: capacidades finitas e >= kMinCapacity, totais, contagens e
// shares por bem.
bool validate(std::string* error);

// Plano deterministico no mundo: cidade-anfitria = maior cidade do pais
// (capital no empate; id asc), receita do produto, id SEED-<good>-<city>.
// O serial conta as plantas ja existentes do mesmo bem na cidade
// (bootstrap/seed_goods/R8.6): se ja houver uma, a nova entra como
// SEED-<good>-2-<city>, nunca colidindo com semente anterior.
Plan plan(const WorldState& ws);

// Regra unica da flag: ON exige day0_goods ON (mundo novo).
bool resolve_flag(bool requested, bool day0_goods, std::string* error);

// Lista fechada R8.7 dos insumos diretos que recebem o sinal 1 nivel:
// tires, batteries, engine, chassis, electrical_material, sensors,
// naval_hull, fuselage, special_alloy, aluminum_ingot.
bool is_signal_input(const WorldState& ws, int product);
void signal_input_products(const WorldState& ws, std::vector<int>& out);

// Ancora 1 nivel por cidade x produto (t/dia): ancora da frota dos 3
// veiculos -> insumos da receita por qty/yield; special_alloy e
// aluminum_ingot entram pelo elo fuselagem (fechado a lista). Fora da lista
// (ex.: rubber, tungsten_ingot, carbon_fiber) fica zero. OFF = zero.
void fleet_input_anchor_grid(const WorldState& ws,
	std::vector<double>& out);
void fleet_input_city_anchor(const WorldState& ws, int city_index,
	std::vector<double>& out);

}  // namespace vehicle_inputs
}  // namespace ogs
