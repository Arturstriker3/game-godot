// R8.7 (rework.vehicle_inputs) - aplicacao da semente dia-0 minima de tires
// + rubber ao WorldState (mesmo contrato de R8.6: funding none, owner
// private promovido em D4b, strategic=true, idempotente, mundo novo).
#include "sim/vehicle_inputs.h"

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

void SimCore::set_vehicle_inputs(bool on) {
	ws_.vehicle_inputs = on;
	if (!on) {
		ws_.vehicle_inputs_seeded = false;
	}
}

int SimCore::seed_vehicle_inputs_day0() {
	if (!ws_.vehicle_inputs || ws_.vehicle_inputs_seeded) {
		return 0;
	}
	if (!ws_.world_mode || !ws_.day0_goods) {
		ws_.vehicle_inputs_config_error =
			"vehicle_inputs exige world_mode + day0_goods";
		return 0;
	}
	const vehicle_inputs::Plan plan = vehicle_inputs::plan(ws_);
	int created = 0;
	for (const vehicle_inputs::Row& row : plan.rows) {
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
	ws_.vehicle_inputs_plants = created;
	ws_.vehicle_inputs_seeded = true;
	return created;
}

}  // namespace ogs
