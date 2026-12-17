// R8.6 (rework.vehicle_seed) — aplicacao da semente dia-0 de veiculos e da
// cadeia companheira ao WorldState. Planejamento puro em `sim/vehicle_seed.*`.
// Nasce como ativo herdado do dia 0 (`funding none`), `owner = private` (D4a)
// e `strategic = true`; o `seed_industry` chama antes de
// `promote_private_buildings_to_groups` (D4b), entao o dono vira grupo.
// OFF = nenhum estado novo; ON so em mundo novo com day0_goods.
#include "sim/vehicle_seed.h"

#include "sim/efficiency.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ogs {

void SimCore::set_vehicle_seed(bool on) {
	// Configuracao de mundo novo; desligar depois do mundo nao apaga o
	// estado (o save e' a verdade) e apenas impede uma nova semeadura.
	ws_.vehicle_seed = on;
	if (!on) {
		ws_.vehicle_seed_seeded = false;
	}
}

int SimCore::seed_vehicle_day0() {
	if (!ws_.vehicle_seed || ws_.vehicle_seed_seeded) {
		return 0;
	}
	if (!ws_.world_mode || !ws_.day0_goods) {
		ws_.vehicle_seed_config_error =
			"vehicle_seed exige world_mode + day0_goods";
		return 0;
	}
	const vehicle_seed::Plan plan = vehicle_seed::plan(ws_);
	int created = 0;
	for (const vehicle_seed::Row& row : plan.rows) {
		if (row.recipe < 0
				|| row.recipe >= static_cast<int>(ws_.recipes.size())) {
			continue;
		}
		if (row.product < 0 || row.product >= ws_.products) {
			continue;
		}
		City* city = nullptr;
		for (City& candidate : ws_.cities) {
			if (candidate.id == row.city) {
				city = &candidate;
				break;
			}
		}
		if (city == nullptr) {
			continue;
		}
		// Idempotencia: nunca duplica o mesmo id na mesma cidade.
		bool exists = false;
		for (const Building& building : ws_.buildings) {
			if (building.city == row.city
					&& building.id == row.building_id) {
				exists = true;
				break;
			}
		}
		if (exists) {
			continue;
		}
		const Recipe& recipe = ws_.recipes[static_cast<std::size_t>(
			row.recipe)];
		if (recipe.yield <= 0.0) {
			continue;
		}
		Building building;
		building.id = row.building_id;
		building.city = city->id;
		building.kind = 0;
		building.resource = row.good;
		building.owner = "private";
		building.input_product = recipe.input_count > 0
			? recipe.inputs[0] : -1;
		building.input_per_output = recipe.input_count > 0
			? recipe.input_qty[0] / recipe.yield : 0.0;
		building.output_product = row.product;
		building.recipe = row.recipe;
		building.capacity = row.capacity;
		for (int level = 0; level < kEducationLevels; ++level) {
			building.education_mix[level] = recipe.education_mix[level];
		}
		building.capital_per_capacity = row.capacity > 0.0
			? std::max(1.0, row.cost / row.capacity)
			: kCapitalPerCapacity;
		building.jobs = row.capacity * recipe.jobs_per_ton;
		building.wage = recipe.wage;
		building.opex = port_to_money(row.capacity * recipe.opex_per_ton);
		// Ativo herdado do dia 0: maduro, sem rampa (mesmo tratamento do
		// bootstrap `funding none` / D-125).
		eff::mature(building, true);
		building.strategic = true;
		const std::size_t building_index = ws_.buildings.size();
		ws_.buildings.push_back(std::move(building));
		const std::size_t city_index = static_cast<std::size_t>(
			city - ws_.cities.data());
		if (city_index < ws_.buildings_by_city.size()) {
			ws_.buildings_by_city[city_index].push_back(
				static_cast<int>(building_index));
		} else {
			rebuild_indexes();
		}
		++created;
	}
	ws_.vehicle_seed_plants = created;
	ws_.vehicle_seed_seeded = true;
	return created;
}

}  // namespace ogs
