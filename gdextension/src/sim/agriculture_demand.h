#pragma once
// ESCALA §17.16 (religacao da Parte E): FERTILIZANTE DA AGRICULTURA.
//
// A fonte de verdade do consumo e' a COMPRA REAL da lavoura no mercado da
// cidade (`agriculture.cpp`: `buy_fertilizer`). Ela posta `desired`/`effective`
// e paga, entao o formulario de demanda sintetica do §17.16.4 sai do caminho
// diario (`city_input_demand`/`need_N`): nada de dupla contagem.
//
// Este helper fica com os dois usos de SEED, ambos so' com `day0_goods` ON:
//   1. dimensionar a industria de fertilizante na fechadura transitiva do dia 0
//      (`goods_seed.cpp`), que e' o dado que cria a planta;
//   2. o ESTOQUE DE ABERTURA da primeira janela de plantio (bootstrap), o
//      analogo do estoque de abertura dos insumos (§17.2.5): a primeira janela
//      nao pode nascer sem adubo.
//
// A conta e' a do dado, sem numero novo:
//   N da safra = n_kg_ha * area_ha * area_scale * share
//   fertilizante = N / (kAgriFertilizerNContent * 1000)
//   taxa diaria  = fertilizante anual / 365 (dimensao da industria)
//
// `n_kg_ha` (IFA FUBC), `area_ha` (FAOSTAT), `share` (janela declarada pelo
// AgricultureService) e a constante do bem. OFF devolve zero e nenhuma
// expressao do caminho legado muda.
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

// Toneladas de fertilizante de UMA safra (share declarado da janela). A compra
// da lavoura e' um FLUXO diario: a mesma taxa que `city_input_demand` posta
// (anual / 365), consumida dia a dia enquanto a lavoura esta' no ciclo. Sem
// isso a lavoura levava o estoque inteiro de uma vez no plantio e o mercado
// (que repoe `inventory_cover_days` dias de fluxo) nunca tinha volume para
// fechar a compra.
inline double crop_season_fertilizer_t_annual(const CropPlan& plan,
		int index) {
	if (index < 0 || index >= plan.season_count) {
		return 0.0;
	}
	if (!(plan.n_kg_ha > 0.0) || !(plan.area_ha > 0.0)
			|| !(plan.area_scale > 0.0)) {
		return 0.0;
	}
	const double share = std::max(0.0, plan.seasons[index].share);
	if (!(share > 0.0)) {
		return 0.0;
	}
	return plan.n_kg_ha * plan.area_ha * plan.area_scale * share
		/ (kAgriFertilizerNContent * 1000.0);
}

inline double crop_season_fertilizer_t_per_day(const CropPlan& plan,
		int index) {
	return crop_season_fertilizer_t_annual(plan, index) / 365.0;
}

// Toneladas de fertilizante por dia de UM plano de safra (soma das safras).
// A compra e' o fluxo diario `anual / 365`; a demanda postada usa a mesma
// taxa, entao sinal e ordem de compra tem a mesma escala.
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

// Toneladas de fertilizante da PRIMEIRA janela de plantio do plano no ano
// civil (a de menor `plant_start_doy`). E' o estoque de abertura do dia 0: o
// lote IFA da primeira safra e' comprado no plantio e o mercado precisa ter o
// bem para a janela nao nascer morta. Uma janela que atravessa o ano e ja'
// estava em curso no dia 0 nao compra retroativo (o estoque carregado
// representa), mas a mesma janela volta a ser a primeira do ano seguinte.
inline double crop_plan_bootstrap_fertilizer_t(const CropPlan& plan) {
	if (!(plan.n_kg_ha > 0.0) || !(plan.area_ha > 0.0)
			|| !(plan.area_scale > 0.0)) {
		return 0.0;
	}
	int first = -1;
	int first_start = 0;
	for (int index = 0; index < plan.season_count; ++index) {
		const int start = plan.seasons[index].plant_start_doy;
		if (plan.seasons[index].share <= 0.0 || start <= 0) {
			continue;
		}
		if (first < 0 || start < first_start) {
			first = index;
			first_start = start;
		}
	}
	if (first < 0) {
		return 0.0;
	}
	return crop_season_fertilizer_t_annual(plan, first);
}

// Cidade x produto (mesma indexacao de `city_input_demand`) com o estoque de
// abertura da primeira janela de plantio, em toneladas. So' com `day0_goods`
// ON; devolve zero no OFF (nenhum caminho legado muda).
inline std::vector<double> agriculture_fertilizer_bootstrap(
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
		const double need = crop_plan_bootstrap_fertilizer_t(plan);
		if (!(need > 0.0)) {
			continue;
		}
		out[static_cast<std::size_t>(plan.city_index) * products
			+ static_cast<std::size_t>(fert)] += need;
	}
	return out;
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
