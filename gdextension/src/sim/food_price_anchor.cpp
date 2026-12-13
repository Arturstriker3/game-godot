#include "sim/food_price_anchor.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace ogs::food_anchor {

namespace {

constexpr double kEps = 1e-12;

double clamp01(double value) {
	return std::clamp(value, 0.0, 1.0);
}

}  // namespace

Resolution resolve(double configured, double k_min,
		const std::vector<FarmRow>& farms) {
	Resolution out;
	const double floor = std::clamp(k_min, 0.0, 1.0);
	double factor = std::clamp(configured, floor, 1.0);
	if (!std::isfinite(factor)) {
		factor = 1.0;
	}
	double solvency = 0.0;
	std::string binding;
	for (const FarmRow& farm : farms) {
		if (!std::isfinite(farm.revenue) || !std::isfinite(farm.cost)
				|| !(farm.revenue > kEps)) {
			continue;
		}
		const double ratio = farm.cost / farm.revenue;
		if (!std::isfinite(ratio)) {
			continue;
		}
		if (ratio > solvency) {
			solvency = ratio;
			binding = farm.nation;
		}
	}
	out.solvency = solvency;
	out.binding_nation = binding;
	if (solvency > factor) {
		out.solvency_bound = true;
		out.solvency_above_one = solvency > 1.0;
		factor = std::clamp(solvency, floor, 1.0);
	}
	out.factor = clamp01(factor);
	return out;
}

double share_after_anchor(double food_share, double other_share, double factor) {
	const double food = std::max(0.0, food_share);
	const double other = std::max(0.0, other_share);
	const double spend = factor * food;
	const double total = other + spend;
	return total > 1e-12 ? spend / total : 0.0;
}

double factor_for_share(double target, double food_share, double other_share) {
	const double t = std::clamp(target, 0.0, 1.0 - 1e-9);
	const double food = std::max(0.0, food_share);
	const double other = std::max(0.0, other_share);
	if (!(food > 1e-12) || !(other > 0.0) || !(t > 0.0)) {
		return 0.0;
	}
	return t * other / ((1.0 - t) * food);
}

}  // namespace ogs::food_anchor

namespace ogs {

void SimCore::set_food_price_anchor(bool on, double factor, double k_min) {
	ws_.food_price_anchor = on;
	ws_.food_price_anchor_factor = std::clamp(factor, 0.0, 1.0);
	ws_.food_price_anchor_k_min = std::clamp(k_min, 0.0, 1.0);
	if (!on) {
		ws_.food_price_anchor_applied = 1.0;
		ws_.food_price_anchor_solvency = 0.0;
		ws_.food_price_anchor_binding_nation.clear();
		ws_.food_price_anchor_solvency_bound = false;
		ws_.food_price_anchor_solvency_above_one = false;
		ws_.food_price_anchor_applied_done = false;
		return;
	}
	// Caminho de LOAD: os precos ja' estao no save. A renda externa usa o
	// fator configurado (o init do mundo novo sobrescreve com o efetivo,
	// que pode subir pela solvencia da fazenda).
	ws_.food_price_anchor_applied = std::clamp(
		ws_.food_price_anchor_factor, ws_.food_price_anchor_k_min, 1.0);
}

void SimCore::apply_food_price_anchor() {
	// So' no caminho ON e uma vez por mundo novo. OFF/Load nao re-ancoram
	// (save antigo mantem os precos salvos; nenhuma migracao silenciosa).
	if (!ws_.food_price_anchor || ws_.food_price_anchor_applied_done
			|| !ws_.day0_realistic) {
		return;
	}
	// Indice cidade -> nacao (nao depende de `city_lookup`, que so' e'
	// reconstruido no caminho full).
	std::unordered_map<std::string, const City*> city_by_id;
	city_by_id.reserve(ws_.cities.size());
	for (const City& city : ws_.cities) {
		city_by_id.emplace(city.id, &city);
	}
	std::vector<food_anchor::FarmRow> farms;
	farms.reserve(ws_.buildings.size());
	for (const Building& building : ws_.buildings) {
		// So' a FAZENDA primaria (sem insumo). A cadeia processada tem o
		// insumo na mesma cesta: receita e custo caem juntos e nao fixam o
		// piso de solvencia da producao agricola.
		if (building.input_product >= 0) {
			continue;
		}
		const int product = building.output_product;
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		if (food_calories(product) <= 0.0) {
			continue;
		}
		const auto found = city_by_id.find(building.city);
		if (found == city_by_id.end()) {
			continue;
		}
		const City& city = *found->second;
		const double suitability = std::clamp(
			city.suitability[product], 0.0, 1.0);
		const double effective_output = building.capacity * suitability;
		const double price = ws_.base_prices[product];
		const double revenue = effective_output * price;
		const double cost = building.jobs * building.wage
			+ port_to_double(building.opex);
		farms.push_back({city.nation, revenue, cost});
	}
	const food_anchor::Resolution resolution = food_anchor::resolve(
		ws_.food_price_anchor_factor, ws_.food_price_anchor_k_min, farms);
	const double factor = resolution.factor;
	// Escala o preco-base (CPI re-baseado junto) e o preco de mercado de cada
	// cidade. Mesmo fator para os 5 primarios e a cadeia processada: os precos
	// RELATIVOS entre alimentos sao preservados.
	std::vector<int> scaled;
	scaled.reserve(ws_.food_products.size());
	for (const int product : ws_.food_products) {
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		if (std::find(scaled.begin(), scaled.end(), product) != scaled.end()) {
			continue;
		}
		scaled.push_back(product);
		ws_.base_prices[product] *= factor;
		for (City& city : ws_.cities) {
			city.markets[product].price *= factor;
		}
	}
	ws_.food_price_anchor_applied = factor;
	ws_.food_price_anchor_solvency = resolution.solvency;
	ws_.food_price_anchor_binding_nation = resolution.binding_nation;
	ws_.food_price_anchor_solvency_bound = resolution.solvency_bound;
	ws_.food_price_anchor_solvency_above_one =
		resolution.solvency_above_one;
	ws_.food_price_anchor_applied_done = true;
}

}  // namespace ogs
