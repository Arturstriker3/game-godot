// Módulo de domínio: comércio (S9 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../bop.h"
#include "../../crisis.h"
#include "../../goods_seed.h"
#include "../../blocks/power/power_internal.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "market_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace ogs {

using market_detail::same_landmass_city;

std::vector<double> SimCore::city_input_demand() const {
	// R4b-0 (M1): a conta de `trade.cpp:1177/1750/2216` passa a ter uma
	// unica implementacao. Capacidade nominal (nao a producao do dia) x
	// insumo da receita ou insumo legado. Ordem de soma identica a das tres
	// copias originais: cidade -> predio -> slot da receita.
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	std::vector<double> city_demand(city_count * n_products, 0.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		const City& city = ws_.cities[ci];
		for (const int bi : ws_.buildings_by_city[ci]) {
			const Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			const double capacity = building.capacity * building.output_scale;
			if (capacity <= 0.0) {
				continue;
			}
			if (building.recipe >= 0
					&& building.recipe < static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe =
					ws_.recipes[static_cast<std::size_t>(building.recipe)];
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int product = recipe.inputs[slot];
					if (product < 0 || product >= ws_.products) {
						continue;
					}
					city_demand[ci * n_products + static_cast<std::size_t>(product)]
						+= capacity * recipe.input_qty[slot] / recipe.yield;
				}
			} else if (building.input_product >= 0
					&& building.input_product < ws_.products) {
				city_demand[ci * n_products
						+ static_cast<std::size_t>(building.input_product)]
					+= capacity * building.input_per_output;
			}
		}
	}
	// §17.16 (fecho da Parte E): a lavoura e' consumidora de `fertilizer` como
	// qualquer predio. A MESMA taxa da compra real
	// (`agriculture.cpp::buy_fertilizer` = lote da janela em curso / duracao)
	// entra nesta lista — que e' o alvo de estoque da camada de comercio de
	// TODO consumidor. Sem a linha, a compra local nunca vira pedido
	// nacional/mundial: `coverage` nao ve `fertilizer`/`phosphate`, a fabrica
	// nao tem venda e o sinal de reabertura (C-REOPEN) fica cego para a raiz.
	// Nao e' dupla contagem: aqui e' demanda de ESTOQUE-ALVO (como a
	// capacidade nominal das fabricas); a tonelada consumida continua saindo
	// so' de `buy_fertilizer`. So' com `day0_goods` ON.
	if (ws_.day0_goods) {
		const std::vector<double> agriculture =
			agriculture_fertilizer_demand_posted(ws_);
		if (agriculture.size() == city_demand.size()) {
			for (std::size_t at = 0; at < city_demand.size(); ++at) {
				city_demand[at] += agriculture[at];
			}
		}
	}
	// Leva P (etapa 1 / P1): combustivel das usinas JA' DESPACHADAS no dia.
	// A lista e' a taxa do dia (t/dia) por cidade x produto, montada no fim de
	// `phase_power`; a tonelada consumida continua saindo so' da compra real
	// (`phase_power_settle`). Sem a linha, o pedido da usina nunca vira pedido
	// nacional/mundial e `coverage` nao ve' gas/carvao/uranio. Vazia com OFF.
	if (!ws_.power_fuel_demand.empty()
			&& ws_.power_fuel_demand.size() == city_demand.size()) {
		for (std::size_t at = 0; at < city_demand.size(); ++at) {
			city_demand[at] += ws_.power_fuel_demand[at];
		}
	}
	return city_demand;
}

std::vector<double> SimCore::city_operated_input_demand() const {
	// D16 (R4b-2 t3): mesma ordem de soma de `city_input_demand`, mas com a
	// REGUA OPERADA do R4a (D2): capacidade x output_scale x `operating_of`.
	// O piso de 5% de `operating_of` para industria e' o que impede a reserva
	// de virar zero quando a planta ficou sem estoque no proprio dia (o caso
	// do exportador puro: `market.demand == 0`, `sold_prev == 0`).
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	std::vector<double> city_demand(city_count * n_products, 0.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		if (ci >= ws_.buildings_by_city.size()) {
			continue;
		}
		const City& city = ws_.cities[ci];
		for (const int bi : ws_.buildings_by_city[ci]) {
			if (bi < 0 || static_cast<std::size_t>(bi) >= ws_.buildings.size()) {
				continue;
			}
			const Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			const double capacity = building.capacity * building.output_scale;
			if (capacity <= 0.0) {
				continue;
			}
			const double operating = operating_of(city, building);
			if (!(operating > 0.0)) {
				continue;
			}
			if (building.recipe >= 0
					&& building.recipe < static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe =
					ws_.recipes[static_cast<std::size_t>(building.recipe)];
				if (!(recipe.yield > 0.0)) {
					continue;
				}
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int product = recipe.inputs[slot];
					if (product < 0 || product >= ws_.products) {
						continue;
					}
					city_demand[ci * n_products
							+ static_cast<std::size_t>(product)]
						+= capacity * operating * recipe.input_qty[slot]
							/ recipe.yield;
				}
			} else if (building.input_product >= 0
					&& building.input_product < ws_.products) {
				city_demand[ci * n_products
						+ static_cast<std::size_t>(building.input_product)]
					+= capacity * operating * building.input_per_output;
			}
		}
	}
	return city_demand;
}

} // namespace ogs
