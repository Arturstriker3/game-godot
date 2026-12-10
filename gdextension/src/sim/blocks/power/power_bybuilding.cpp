// Energia por predio (T1 — dado + medicao). Ver power_bybuilding.h.
#include "power_bybuilding.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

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

double power_composition_share(double physical_city, double physical_total,
		double anchor_city, double anchor_total, double unmodeled) {
	if (anchor_total <= 0.0) {
		return 0.0;
	}
	const double w = std::clamp(anchor_city / anchor_total, 0.0, 1.0);
	if (physical_total > 1e-12) {
		const double u = std::clamp(unmodeled, 0.0, 1.0);
		const double p = std::clamp(physical_city / physical_total, 0.0, 1.0);
		return (1.0 - u) * p + u * w;
	}
	// Nacao sem fisico: a ancora de hoje e' a unica informacao; nada muda.
	return w;
}

double power_composition_weight(double share, double anchor_city,
		double anchor_total, double clamp_min, double clamp_max) {
	if (anchor_total <= 0.0) {
		return 0.0;
	}
	const double w = std::clamp(anchor_city / anchor_total, 0.0, 1.0);
	if (w <= 1e-12) {
		// Cidade sem ancora: nao ha' w_c para o clamp; o share e' o peso.
		return std::max(0.0, share);
	}
	const double lo = std::min(clamp_min, clamp_max);
	const double hi = std::max(clamp_min, clamp_max);
	const double k = std::clamp(share / w, lo, hi);
	return k * w;
}

double power_elasticity_target(double average_cost, double reference_cost,
		double epsilon, double floor) {
	if (!(average_cost > 0.0) || !(reference_cost > 0.0)
			|| !std::isfinite(average_cost)
			|| !std::isfinite(reference_cost)) {
		// Sem preco de ontem/referencia: sem sinal. Dia 0 e save antigo caem
		// aqui (fator 1, nenhuma reducao fabricada).
		return 1.0;
	}
	const double relative = average_cost / reference_cost;
	const double above = std::max(0.0, relative - 1.0);
	const double factor = 1.0 - std::max(0.0, epsilon) * above;
	return std::clamp(factor, std::clamp(floor, 0.0, 1.0), 1.0);
}

double power_elasticity_step(double target, double previous, double max_step) {
	const double goal = std::clamp(std::isfinite(target) ? target : 1.0,
		0.0, 1.0);
	const double current = std::clamp(
		std::isfinite(previous) ? previous : 1.0, 0.0, 1.0);
	const double step = std::max(0.0,
		std::isfinite(max_step) ? max_step : 0.0);
	return std::clamp(goal, current - step, current + step);
}

} // namespace ogs
