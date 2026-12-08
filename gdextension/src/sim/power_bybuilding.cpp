// Energia por predio (T1 — dado + medicao). Ver power_bybuilding.h.
#include "power_bybuilding.h"

#include <algorithm>
#include <cmath>

namespace ogs {

bool power_building_is_industrial(const Building& building) {
	return building.recipe >= 0 || building.input_product >= 0;
}

double power_building_plan_t(const Building& building) {
	const double capacity = std::max(0.0, building.capacity);
	const double scale = std::max(0.0, building.output_scale);
	const double utilization = std::clamp(building.last_utilization, 0.0, 1.0);
	return capacity * scale * utilization;
}

double power_physical_plan_mwh(
		const std::map<std::string, double>& intensity_mwh_per_t,
		const std::string& product_id, const Building& building) {
	const auto found = intensity_mwh_per_t.find(product_id);
	if (found == intensity_mwh_per_t.end()) {
		return 0.0;
	}
	if (!std::isfinite(found->second) || found->second <= 0.0) {
		return 0.0;
	}
	return found->second * power_building_plan_t(building);
}

} // namespace ogs
