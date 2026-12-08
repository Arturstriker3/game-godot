#pragma once
// Energia por predio (desenho power_bybuilding_design.md §2.2/§9 T1).
//
// MEDICAO, nao regra: este modulo so' converte (intensidade MWh/t x t/dia) no
// consumo fisico do predio. A demanda/tick NAO leem nada daqui; o status
// `power.by_building` e' o unico consumidor, e so' com a flag
// `rework.power_bybuilding` ON. OFF = caminho identico ao anterior.
//
// Definicoes (declaradas no desenho, nao calibradas):
//   * so' predio INDUSTRIAL (`recipe >= 0 || input_product >= 0`) entra;
//     extracao primaria fica fora do fisico;
//   * t/dia planejado = capacity x output_scale x clamp(last_utilization,0,1);
//   * MWh/dia = mwh_per_t(produto) x t/dia.
#include "sim_types.h"

#include <map>
#include <string>

namespace ogs {

// Mesma condicao de `production.cpp` para aplicar `power_industry_factor`.
bool power_building_is_industrial(const Building& building);

// Producao planejada do dia em t (operacao do dia anterior, nao o
// `desired_output` do dia). Clamp em [0,1] e capacidades negativas em 0.
double power_building_plan_t(const Building& building);

// Consumo fisico planejado em MWh/dia. Produto ausente ou intensidade nao
// positiva = 0 (nunca um numero inventado).
double power_physical_plan_mwh(
	const std::map<std::string, double>& intensity_mwh_per_t,
	const std::string& product_id, const Building& building);

} // namespace ogs
