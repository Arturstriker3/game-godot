#pragma once
// Energia por predio (desenho power_bybuilding_design.md §2.2/§9 T1 e
// composicao/elasticidade/custo §3.2/§4.1/§5.1 na T2).
//
// T1 e' MEDICAO: converte (intensidade MWh/t x t/dia) no consumo fisico do
// predio. T2 usa o mesmo fisico para REDISTRIBUIR o bloco industrial da ancora
// (conservacao exata), atribuir a conta da cidade ao predio e dar o sinal de
// elasticidade (servicos+outros). Tudo atras de `rework.power_bybuilding` ON;
// OFF = caminho identico ao anterior (nenhum campo escrito/lido).
//
// Definicoes (declaradas no desenho, nao calibradas):
//   * so' predio INDUSTRIAL (`recipe >= 0 || input_product >= 0`) entra;
//     extracao primaria fica fora do fisico;
//   * t/dia planejado = capacity x output_scale x clamp(last_utilization,0,1);
//   * MWh/dia = mwh_per_t(produto) x t/dia.
#include "../../sim_types.h"

#include <algorithm>
#include <map>
#include <string>

namespace ogs {

// Parametros DECLARADOS do desenho (power_bybuilding_design.md §7.1). Nao se
// editam para "fechar" gate: o bloco do rework.json carrega os mesmos valores
// quando/houver o flip; o caminho de laboratorio (`--power-building=1`) usa
// estes defaults compilados.
inline constexpr double kPowerUnmodeledIndustryShare = 0.15;
inline constexpr double kPowerCompositionClampMin = 0.25;
inline constexpr double kPowerCompositionClampMax = 4.0;
inline constexpr double kPowerElasticity = 0.10;
inline constexpr double kPowerElasticityFloor = 0.85;
inline constexpr double kPowerElasticityRefDays = 180.0;
inline constexpr double kPowerElasticityMaxStep = 0.01;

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

// Consumo realizado do predio = planejado x razao servida da cidade (T2 §6.2).
inline double power_building_realized_mwh(double planned_mwh,
		double served_ratio) {
	return std::max(0.0, planned_mwh)
		* std::clamp(served_ratio, 0.0, 1.0);
}

// --- COMPOSICAO (T2, §3.2) -------------------------------------------------
// Peso alvo da cidade: s_c = (1-u) p_c/Sum p + u w_c quando ha' fisico;
// w_c quando a nacao nao tem fisico. `anchor_total <= 0` = 0.
double power_composition_share(double physical_city, double physical_total,
	double anchor_city, double anchor_total, double unmodeled);

// Peso renormalizavel da cidade: k_c * w_c, com k_c = clamp(s_c/w_c). A
// normalizacao final (dividir pela soma da nacao) e' do chamador; a soma dos
// pesos NAO e' 1 antes dela. Cidade de ancora zero nao tem w_c: o proprio
// s_c vira peso (o clamp nao e' aplicavel).
double power_composition_weight(double share, double anchor_city,
	double anchor_total, double clamp_min, double clamp_max);

// --- ELASTICIDADE (T2, §5.1) ----------------------------------------------
// Alvo do fator: clamp(1 - eps*max(0, rel-1), floor, 1). Sem preco/referencia
// (0) = 1, nunca um sinal fabricado. Assimetrico por construcao: preco abaixo
// da referencia NAO induz consumo (fator nunca > 1).
double power_elasticity_target(double average_cost, double reference_cost,
	double epsilon, double floor);

// Guarda anti-oscilacao: |f_t - f_{t-1}| <= max_step, mantendo f em [0,1].
double power_elasticity_step(double target, double previous, double max_step);

} // namespace ogs
