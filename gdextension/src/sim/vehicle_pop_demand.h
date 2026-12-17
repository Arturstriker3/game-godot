#pragma once
// R8.7 (rework.vehicle_pop_demand) - consumo pequeno de veiculos pelas
// familias. Parametros DECLARADOS (declared:balancing; decisao do dono
// 17/12/2026) e deterministicos: truck como veiculo pessoal/comercial
// escalado por quintil; ship/plane fracao simbolica so no quintil mais rico
// (s=4) de paises de alta renda (income_groups == "HIC", dado carregado).
#include "world_state.h"

#include <string>

namespace ogs {
namespace vehicle_pop_demand {

constexpr int kModalTruck = 0;
constexpr int kModalShip = 1;
constexpr int kModalPlane = 2;
constexpr int kModalCount = 3;

// Peso declarado por quintil (0 = 20% mais pobre ... 4 = 20% mais rico):
// soma 4,0; o topo compra 48x o fundo (escalado por renda/caixa via budget).
double quintile_weight(int quintile);

// Unidades/ano por pessoa do quintil (antes do limite de orcamento/estoque).
// truck: 1,5e-8 * peso; ship: 2,0e-8 (so s=4 HIC); plane: 8,0e-9 (so s=4 HIC).
double annual_units_per_capita(int modal, int quintile, bool high_income);

// Demanda diaria em toneladas (1 t = 1 veiculo) para `people` pessoas.
double daily_want_tons(int modal, int quintile, double people,
	bool high_income);

// Pais de alta renda = grupo de renda "HIC" do dado carregado (labor_market).
bool is_high_income(const WorldState& ws, const std::string& nation);

}  // namespace vehicle_pop_demand
}  // namespace ogs
