#pragma once
// ESCALA §17.16 (religacao da Parte E): FERTILIZANTE DA AGRICULTURA.
//
// A fonte de verdade do consumo e' a COMPRA REAL da lavoura no mercado da
// cidade (`agriculture.cpp`: `buy_fertilizer`). Ela posta `desired`/`effective`
// e paga; a tonelada que casa vira `demand`/`sold`. Ela tambem e' o que a
// camada de comércio le como alvo de estoque de QUALQUER consumidor
// (`agriculture_fertilizer_demand_posted` -> `city_input_demand`): sem isso o
// pedido da lavoura nunca vira pedido nacional/mundial, `coverage` nao ve
// `fertilizer`/`phosphate` e o sinal de reabertura (C-REOPEN) fica cego para a
// raiz. A tonelada CONSUMIDA continua saindo so' da compra real.
//
// Este helper cobre os usos de SEED, ambos so' com `day0_goods` ON:
//   1. dimensionar a industria de fertilizante na fechadura transitiva do dia 0
//      (`goods_seed.cpp`), que e' o dado que cria a planta;
//   2. o ESTOQUE DE ABERTURA da primeira janela de plantio (bootstrap), o
//      analogo do estoque de abertura dos insumos (§17.2.5): o MESMO
//      coeficiente de dias (`day0_input_stock_days`) aplicado ao fluxo diario,
//      nao o lote inteiro da janela (o lote inteiro pre-posicionado na cidade
//      do consumidor substituia meses de compra de comercio e cegava o canal).
//
// A conta e' a do dado, sem numero novo:
//   N da safra = n_kg_ha * area_ha * area_scale * share
//   fertilizante = N / (kAgriFertilizerNContent * 1000)
//   taxa diaria  = fertilizante anual / 365 (dimensao da industria)
//   lote do dia  = fertilizante da janela / duracao da janela (compra real)
//
// `n_kg_ha` (IFA FUBC), `area_ha` (FAOSTAT), `share` (janela declarada pelo
// AgricultureService) e a constante do bem. OFF devolve zero e nenhuma
// expressao do caminho legado muda.
#include "agriculture.h"
#include "goods_seed.h"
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

// Estoque de abertura da primeira janela de plantio, em toneladas de
// fertilizante: o MESMO coeficiente de dias do estoque de abertura dos
// insumos (§17.2.5, `goods_seed::day0_input_stock_days`) aplicado ao fluxo
// diario da lavoura (`anual / 365`). Nao e' o lote inteiro da janela: 173,78 Mt
// pre-posicionados na cidade do consumidor (77,6% do consumo anual) substituem
// meses de compra de comercio e cegam `coverage`/C-REOPEN (achado do gate 90 d
// da Parte E). A tonelada comprada dia a dia continua saindo so' da compra
// real (`buy_fertilizer`).
inline double crop_plan_bootstrap_fertilizer_t(const CropPlan& plan,
		double stock_days) {
	if (!(stock_days > 0.0)) {
		return 0.0;
	}
	return crop_plan_fertilizer_t_per_day(plan) * stock_days;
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
	const double stock_days = goods_seed::day0_input_stock_days(ws);
	if (!(stock_days > 0.0)) {
		return out;
	}
	for (const CropPlan& plan : ws.crop_plans) {
		if (plan.city_index < 0
				|| plan.city_index >= static_cast<int>(cities)) {
			continue;
		}
		const double need = crop_plan_bootstrap_fertilizer_t(plan, stock_days);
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

// Cidade x produto (mesma indexacao de `city_input_demand`), em t/dia: a
// demanda que a lavoura POSTA HOJE na camada de comércio. A taxa e' a MESMA da
// compra real (`agriculture.cpp::buy_fertilizer`): o lote da safra dividido
// pela duracao da janela de PLANTIO em curso. Fora da janela nao ha aplicacao,
// entao a postagem e' zero — como o consumo. E' o alvo de estoque que qualquer
// consumidor publica para `trade_goods`/`trade_national`/`trade_world`; a
// tonelada consumida continua saindo so' da compra real (nada de dupla
// contagem). So' com `day0_goods` ON; OFF devolve zero.
inline std::vector<double> agriculture_fertilizer_demand_posted(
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
	const GameDate today = game_date_from_day(ws.day);
	for (const CropPlan& plan : ws.crop_plans) {
		if (plan.city_index < 0
				|| plan.city_index >= static_cast<int>(cities)) {
			continue;
		}
		double daily = 0.0;
		for (int index = 0; index < plan.season_count; ++index) {
			const CropSeasonPlan& season = plan.seasons[index];
			if (!(season.share > 0.0)) {
				continue;
			}
			const int length = window_length(season.plant_start_doy,
				season.plant_end_doy);
			if (length <= 0) {
				continue;
			}
			if (window_position(today.doy, season.plant_start_doy,
					season.plant_end_doy) < 0) {
				continue;
			}
			daily += crop_season_fertilizer_t_annual(plan, index)
				/ static_cast<double>(length);
		}
		if (!(daily > 0.0)) {
			continue;
		}
		out[static_cast<std::size_t>(plan.city_index) * products
			+ static_cast<std::size_t>(fert)] += daily;
	}
	return out;
}

}  // namespace ogs
