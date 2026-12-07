#pragma once
// ESCALA §17.16 (fix pontual da industria): DEMANDA DERIVADA DA AGRICULTURA.
//
// A lavoura compra o bem `fertilizer` no mercado da cidade no plantio, mas a
// compra nao entrava na demanda postada (`city_input_demand`) nem na
// necessidade derivada da BOM (`need_N`). Como nenhuma receita consome
// fertilizante, `need_N[fertilizer]` era zero por construcao: a fabrica de
// fertilizante nao encontrava alvo, o fosfato nao tinha consumidor e as minas
// hibernavam. Este helper fecha o canal de fluxo com o dado que ja' existe no
// plano de safra:
//
//   N anual da cultura = n_kg_ha * area_ha * area_scale * sum(share)
//   fertilizante anual = N anual / (conteudo de N do bem * 1000)
//   demanda diaria     = fertilizante anual / 365
//
// Nenhum numero novo: `n_kg_ha` (IFA FUBC), `area_ha` (FAOSTAT), `share` da
// janela (regra declarada pelo AgricultureService) e a constante do bem
// (`kAgriFertilizerNContent`). So' e' lido com `day0_goods` ON; OFF devolve
// zero e nenhuma expressao do caminho legado muda.
#include "sim_constants.h"
#include "world_state.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace ogs {

inline int fertilizer_product_index(const WorldState& ws) {
	if (ws.fertilizer_product >= 0 && ws.fertilizer_product < ws.products) {
		return ws.fertilizer_product;
	}
	for (int product = 0; product < ws.products; ++product) {
		if (ws.product_names[static_cast<std::size_t>(product)]
				== "fertilizer") {
			return product;
		}
	}
	return -1;
}

// Toneladas de fertilizante por dia de UM plano de safra. A compra no plantio
// e' anual; a demanda postada e' o fluxo medio do ciclo (365 d civis do jogo).
inline double crop_plan_fertilizer_t_per_day(const CropPlan& plan) {
	if (!(plan.n_kg_ha > 0.0) || !(plan.area_ha > 0.0)
			|| !(plan.area_scale > 0.0)) {
		return 0.0;
	}
	double share = 0.0;
	for (int index = 0; index < plan.season_count; ++index) {
		share += std::max(0.0, plan.seasons[index].share);
	}
	if (!(share > 0.0)) {
		return 0.0;
	}
	const double annual_fertilizer_t = plan.n_kg_ha * plan.area_ha
		* plan.area_scale * share
		/ (kAgriFertilizerNContent * 1000.0);
	return annual_fertilizer_t / 365.0;
}

// Cidade x produto (mesma indexacao de `city_input_demand`), em t/dia.
inline std::vector<double> agriculture_fertilizer_demand(
		const WorldState& ws) {
	const std::size_t cities = ws.cities.size();
	const std::size_t products = static_cast<std::size_t>(
		std::max(0, ws.products));
	std::vector<double> out(cities * products, 0.0);
	if (!ws.day0_goods) {
		return out;
	}
	const int fert = fertilizer_product_index(ws);
	if (fert < 0 || fert >= ws.products) {
		return out;
	}
	for (const CropPlan& plan : ws.crop_plans) {
		if (plan.city_index < 0
				|| plan.city_index >= static_cast<int>(cities)) {
			continue;
		}
		const double need = crop_plan_fertilizer_t_per_day(plan);
		if (!(need > 0.0)) {
			continue;
		}
		out[static_cast<std::size_t>(plan.city_index) * products
			+ static_cast<std::size_t>(fert)] += need;
	}
	return out;
}

}  // namespace ogs
