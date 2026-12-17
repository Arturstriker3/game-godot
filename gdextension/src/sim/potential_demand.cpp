// Implementação da demanda potencial (G2 §3). Ver potential_demand.h.
#include "potential_demand.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>

#include "sim_constants.h"

namespace ogs {
namespace {

// Profundidade máxima da propagação (corte de ciclo declarado).
constexpr int kMaxPotentialDepth = 8;

// R8.5: meses de 30 dias para converter baixas mensais em fluxo t/dia.
constexpr double kFleetReplacementMonthDays = 30.0;

int fleet_modal_index(const std::string& modal) {
	if (modal == "truck") {
		return 0;
	}
	if (modal == "ship") {
		return 1;
	}
	if (modal == "plane") {
		return 2;
	}
	return -1;
}

int fleet_modal_product(const WorldState& ws, int modal) {
	if (modal == 0) {
		return ws.fleet_product_truck;
	}
	if (modal == 1) {
		return ws.fleet_product_ship;
	}
	if (modal == 2) {
		return ws.fleet_product_plane;
	}
	return -1;
}

// Baixas recentes do pool (unidades/mes) com a mesma janela da reserva R8.4:
// `prev_month_baixas` (media mensal natural, dia > 30) e, no 1o mes, a
// estimativa declarada `max(month_baixas, veiculos * kFleetAttritionMonth)`.
double fleet_pool_recent_baixas(const WorldState& ws,
		const FleetEntity& pool) {
	if (ws.day > 30) {
		return std::max(0.0, pool.prev_month_baixas);
	}
	return std::max(std::max(0.0, pool.month_baixas),
		std::max(0.0, pool.vehicles) * kFleetAttritionMonth);
}

// Soma determinista por (nacao, modal) em ordem de id do pool.
std::map<std::string, std::array<double, 3>> fleet_nation_signals(
		const WorldState& ws) {
	std::map<std::string, std::array<double, 3>> out;
	if (!ws.fleet_replacement_signal || !ws.fleet_acquisition
			|| !ws.fleet_entities || ws.fleet_pools.empty()) {
		return out;
	}
	std::vector<std::size_t> order;
	order.reserve(ws.fleet_pools.size());
	for (std::size_t index = 0; index < ws.fleet_pools.size(); ++index) {
		order.push_back(index);
	}
	std::sort(order.begin(), order.end(),
		[&ws](std::size_t left, std::size_t right) {
			const FleetEntity& a = ws.fleet_pools[left];
			const FleetEntity& b = ws.fleet_pools[right];
			if (a.id != b.id) {
				return a.id < b.id;
			}
			return left < right;
		});
	for (const std::size_t index : order) {
		const FleetEntity& pool = ws.fleet_pools[index];
		const int modal = fleet_modal_index(pool.modal);
		if (modal < 0) {
			continue;
		}
		const int product = fleet_modal_product(ws, modal);
		if (product < 0 || product >= ws.products) {
			continue;
		}
		const double baixas = fleet_pool_recent_baixas(ws, pool);
		if (baixas <= 1e-12) {
			continue;
		}
		auto inserted = out.emplace(pool.nation,
			std::array<double, 3>{0.0, 0.0, 0.0});
		inserted.first->second[static_cast<std::size_t>(modal)] +=
			baixas / kFleetReplacementMonthDays;
	}
	return out;
}

std::map<std::string, double> fleet_nation_population(const WorldState& ws) {
	std::map<std::string, double> pop;
	for (const City& city : ws.cities) {
		pop[city.nation] += std::max(0.0, city.simulation_population);
	}
	return pop;
}

} // namespace

bool fleet_replacement_signal_resolve(bool requested,
		bool fleet_acquisition, std::string* config_error) {
	if (config_error != nullptr) {
		config_error->clear();
	}
	if (requested && !fleet_acquisition) {
		if (config_error != nullptr) {
			*config_error =
				"rework.fleet_replacement_signal requer "
				"rework.fleet_acquisition";
		}
		return false;
	}
	return requested && fleet_acquisition;
}

void fleet_replacement_signal_grid(const WorldState& ws,
		std::vector<double>& out) {
	const int products = std::max(0, ws.products);
	const std::size_t cities = ws.cities.size();
	out.assign(cities * static_cast<std::size_t>(products), 0.0);
	if (!ws.fleet_replacement_signal || !ws.fleet_acquisition
			|| !ws.fleet_entities || cities == 0 || products == 0) {
		return;
	}
	const std::map<std::string, std::array<double, 3>> signals =
		fleet_nation_signals(ws);
	if (signals.empty()) {
		return;
	}
	const std::map<std::string, double> populous =
		fleet_nation_population(ws);
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		const City& city = ws.cities[city_index];
		const auto found = signals.find(city.nation);
		if (found == signals.end()) {
			continue;
		}
		const auto pop_found = populous.find(city.nation);
		if (pop_found == populous.end() || pop_found->second <= 1e-9) {
			continue;  // nacao sem populacao: ausencia declarada (I6)
		}
		const double weight =
			std::max(0.0, city.simulation_population) / pop_found->second;
		if (weight <= 0.0) {
			continue;
		}
		for (int modal = 0; modal < 3; ++modal) {
			const double amount =
				found->second[static_cast<std::size_t>(modal)] * weight;
			if (amount <= 0.0) {
				continue;
			}
			const int product = fleet_modal_product(ws, modal);
			if (product < 0 || product >= products) {
				continue;
			}
			out[city_index * static_cast<std::size_t>(products)
				+ static_cast<std::size_t>(product)] += amount;
		}
	}
}

void fleet_replacement_city_anchor(const WorldState& ws, int city_index,
		std::vector<double>& out) {
	const int products = std::max(0, ws.products);
	out.assign(static_cast<std::size_t>(products), 0.0);
	if (!ws.fleet_replacement_signal || !ws.fleet_acquisition
			|| !ws.fleet_entities || products == 0 || city_index < 0
			|| city_index >= static_cast<int>(ws.cities.size())) {
		return;
	}
	const City& city = ws.cities[static_cast<std::size_t>(city_index)];
	const std::map<std::string, std::array<double, 3>> signals =
		fleet_nation_signals(ws);
	const auto found = signals.find(city.nation);
	if (found == signals.end()) {
		return;
	}
	double nation_pop = 0.0;
	for (const City& other : ws.cities) {
		if (other.nation == city.nation) {
			nation_pop += std::max(0.0, other.simulation_population);
		}
	}
	if (nation_pop <= 1e-9) {
		return;
	}
	const double weight =
		std::max(0.0, city.simulation_population) / nation_pop;
	if (weight <= 0.0) {
		return;
	}
	for (int modal = 0; modal < 3; ++modal) {
		const double amount =
			found->second[static_cast<std::size_t>(modal)] * weight;
		if (amount <= 0.0) {
			continue;
		}
		const int product = fleet_modal_product(ws, modal);
		if (product < 0 || product >= products) {
			continue;
		}
		out[static_cast<std::size_t>(product)] += amount;
	}
}

double fleet_replacement_nation_product(const WorldState& ws,
		const std::string& nation, int product) {
	if (product < 0 || product >= ws.products) {
		return 0.0;
	}
	const std::map<std::string, std::array<double, 3>> signals =
		fleet_nation_signals(ws);
	const auto found = signals.find(nation);
	if (found == signals.end()) {
		return 0.0;
	}
	for (int modal = 0; modal < 3; ++modal) {
		if (fleet_modal_product(ws, modal) == product) {
			return found->second[static_cast<std::size_t>(modal)];
		}
	}
	return 0.0;
}

double fleet_replacement_signal_signature(const WorldState& ws) {
	if (!ws.fleet_replacement_signal || !ws.fleet_acquisition
			|| !ws.fleet_entities) {
		return 0.0;
	}
	const std::map<std::string, std::array<double, 3>> signals =
		fleet_nation_signals(ws);
	double signature = 0.0;
	for (const auto& entry : signals) {
		for (int modal = 0; modal < 3; ++modal) {
			signature += static_cast<double>(modal + 1)
				* entry.second[static_cast<std::size_t>(modal)];
		}
	}
	for (const FleetEntity& pool : ws.fleet_pools) {
		signature += std::max(0.0, pool.vehicles) * 1e-6;
	}
	return signature;
}

void build_potential_demand_index(const WorldState& ws,
		PotentialDemandIndex& index) {
	const int products = std::max(0, ws.products);
	index.recipes_by_output.assign(static_cast<std::size_t>(products),
		std::vector<int>());
	for (std::size_t recipe_index = 0; recipe_index < ws.recipes.size();
			++recipe_index) {
		const Recipe& recipe = ws.recipes[recipe_index];
		if (recipe.output < 0 || recipe.output >= products) {
			continue;
		}
		index.recipes_by_output[static_cast<std::size_t>(recipe.output)]
			.push_back(static_cast<int>(recipe_index));
	}
	index.chosen_recipe.assign(static_cast<std::size_t>(products), -1);
	for (int product = 0; product < products; ++product) {
		double best_ratio = -1.0;
		int best = -1;
		// A ordem do JSON (índice crescente) é o desempate declarado.
		for (const int recipe_index :
				index.recipes_by_output[static_cast<std::size_t>(product)]) {
			const Recipe& recipe =
				ws.recipes[static_cast<std::size_t>(recipe_index)];
			if (recipe.yield <= 0.0) {
				continue;
			}
			double ratio = 0.0;
			for (int slot = 0; slot < recipe.input_count; ++slot) {
				ratio += recipe.input_qty[slot] / recipe.yield;
			}
			if (ratio > best_ratio + 1e-12) {
				best_ratio = ratio;
				best = recipe_index;
			}
		}
		index.chosen_recipe[static_cast<std::size_t>(product)] = best;
	}
}

void potential_demand_for_city(const WorldState& ws,
		const PotentialDemandIndex& index, int city_index,
		const AiBrainParams& params, std::vector<double>& out,
		bool include_fleet_signal) {
	const int products = std::max(0, ws.products);
	out.assign(static_cast<std::size_t>(products), 0.0);
	if (!ws.needs_loaded || city_index < 0
			|| city_index >= static_cast<int>(ws.cities.size())) {
		return;  // ausência declarada: sem cesta carregada não há potencial
	}
	const City& city = ws.cities[static_cast<std::size_t>(city_index)];
	const double population = std::max(0.0, city.simulation_population);
	if (population <= 0.0) {
		return;
	}
	const double durable_scale = std::clamp(
		ws.durable_decay * 365.0 / 12.0, 0.0, 1.0);

	// 1. Demanda final (âncora) e acumulador. Substitutos dividem a categoria
	// igualmente; duráveis pagam a reposição anual como no consumo.
	std::vector<double> final_anchor(static_cast<std::size_t>(products), 0.0);
	for (const NeedsLevel& level : ws.needs_levels) {
		for (const NeedsCategory& category : level.categories) {
			int slots = 0;
			for (std::size_t slot = 0; slot < category.substitutes.size();
					++slot) {
				const int product = category.substitutes[slot];
				if (product < 0 || product >= products) {
					continue;
				}
				if (slot < category.equivalence.size()
						&& category.equivalence[slot] > 0.0) {
					++slots;
				}
			}
			if (slots <= 0 || category.per_capita_day <= 0.0) {
				continue;
			}
			const double per_slot =
				category.per_capita_day * population
				/ static_cast<double>(slots);
			for (std::size_t slot = 0; slot < category.substitutes.size();
					++slot) {
				const int product = category.substitutes[slot];
				if (product < 0 || product >= products) {
					continue;
				}
				const double factor = slot < category.equivalence.size()
					? category.equivalence[slot] : 0.0;
				if (factor <= 0.0) {
					continue;
				}
				double tons = per_slot / factor;
				const bool durable =
					product < static_cast<int>(ws.product_durable.size())
					&& ws.product_durable[static_cast<std::size_t>(product)]
						!= 0;
				if (durable) {
					tons *= durable_scale;
				}
				final_anchor[static_cast<std::size_t>(product)] += tons;
			}
		}
	}
	// Computador institucional (governo): mesma âncora do consumo.
	for (std::size_t index = 0; index < ws.government_products.size();
			++index) {
		if (index >= ws.government_per_capita_day.size()) {
			break;
		}
		const int product = ws.government_products[index];
		if (product < 0 || product >= products) {
			continue;
		}
		const double tons =
			std::max(0.0, ws.government_per_capita_day[index]) * population;
		final_anchor[static_cast<std::size_t>(product)] += tons;
	}
	// R8.5: ancora exogena do sinal de reposicao da frota (t/dia por nacao x
	// bem de veiculo, rateada entre as cidades da nacao por populacao). Entra
	// NO MESMO final_anchor, antes da propagacao BOM e do cap; OFF nao calcula.
	if (include_fleet_signal && ws.fleet_replacement_signal) {
		std::vector<double> fleet_anchor;
		fleet_replacement_city_anchor(ws, city_index, fleet_anchor);
		for (int product = 0; product < products; ++product) {
			const double amount =
				fleet_anchor[static_cast<std::size_t>(product)];
			if (amount > 0.0) {
				final_anchor[static_cast<std::size_t>(product)] += amount;
			}
		}
	}
	out = final_anchor;

	// 2. Propagação para trás, uma aresta por nível (frente de onda). Produto
	// sem receita não recebe potencial.
	const double discount = std::clamp(params.potential_discount, 0.0, 1.0);
	std::vector<double> frontier = final_anchor;
	std::vector<double> next(static_cast<std::size_t>(products), 0.0);
	for (int depth = 0; depth < kMaxPotentialDepth; ++depth) {
		std::fill(next.begin(), next.end(), 0.0);
		bool any = false;
		for (int product = 0; product < products; ++product) {
			const double amount = frontier[static_cast<std::size_t>(product)];
			if (amount <= 0.0) {
				continue;
			}
			const int recipe_index =
				index.chosen_recipe[static_cast<std::size_t>(product)];
			if (recipe_index < 0
					|| recipe_index >= static_cast<int>(ws.recipes.size())) {
				continue;
			}
			const Recipe& recipe =
				ws.recipes[static_cast<std::size_t>(recipe_index)];
			if (recipe.yield <= 0.0) {
				continue;
			}
			for (int slot = 0; slot < recipe.input_count; ++slot) {
				const int input = recipe.inputs[slot];
				if (input < 0 || input >= products) {
					continue;
				}
				// Só produtos com receita recebem potencial (minério/fazenda
				// primária ficam de fora).
				if (index.chosen_recipe[static_cast<std::size_t>(input)] < 0) {
					continue;
				}
				const double qty = recipe.input_qty[slot] / recipe.yield;
				if (qty <= 0.0 || discount <= 0.0) {
					continue;
				}
				next[static_cast<std::size_t>(input)] += amount * qty * discount;
				any = true;
			}
		}
		if (!any) {
			break;
		}
		for (int product = 0; product < products; ++product) {
			out[static_cast<std::size_t>(product)] +=
				next[static_cast<std::size_t>(product)];
		}
		frontier.swap(next);
	}

	// 3. Teto: múltiplo da âncora final da cidade (cap=1,0 não limita quem não
	// tem demanda final própria, ex.: chips/microchips).
	if (params.potential_cap > 0.0) {
		for (int product = 0; product < products; ++product) {
			const double anchor =
				final_anchor[static_cast<std::size_t>(product)];
			if (anchor > 0.0) {
				out[static_cast<std::size_t>(product)] = std::min(
					out[static_cast<std::size_t>(product)],
					params.potential_cap * anchor);
			}
		}
	}
}

void potential_demand_world(const WorldState& ws,
		const PotentialDemandIndex& index, const AiBrainParams& params,
		std::vector<double>& out) {
	const int products = std::max(0, ws.products);
	out.assign(static_cast<std::size_t>(products), 0.0);
	std::vector<double> city_potential;
	for (int city_index = 0;
			city_index < static_cast<int>(ws.cities.size()); ++city_index) {
		// R8.5: semente fisica dia 0 (uso A) NAO recebe o sinal da frota; o
		// gate mede a resposta endogena do cerebro industrial.
		potential_demand_for_city(ws, index, city_index, params,
			city_potential, false);
		for (int product = 0; product < products; ++product) {
			out[static_cast<std::size_t>(product)] +=
				city_potential[static_cast<std::size_t>(product)];
		}
	}
}

bool potential_demand_cache_stale(const WorldState& ws,
		const PotentialDemandCache& cache) {
	if (!cache.needs_loaded || cache.day < 0) {
		return true;
	}
	if (cache.cities != static_cast<int>(ws.cities.size())
			|| cache.products != ws.products) {
		return true;
	}
	// "Definicoes mudaram": catalogo, arvore de necessidades e governo.
	if (cache.recipes != ws.recipes.size()
			|| cache.needs_levels != ws.needs_levels.size()
			|| cache.government_products != ws.government_products.size()) {
		return true;
	}
	// Parametros do piso (o override de laboratorio recarrega o cerebro).
	if (cache.durable_decay != ws.durable_decay
			|| cache.discount != ws.ai_brain.potential_discount
			|| cache.cap != ws.ai_brain.potential_cap) {
		return true;
	}
	// R8.5: assinatura do sinal de reposicao da frota (flag e valor mudaram
	// entre recalculos). OFF fica false/0 sem custo.
	if (cache.fleet_signal != ws.fleet_replacement_signal) {
		return true;
	}
	if (ws.fleet_replacement_signal
			&& cache.fleet_signal_signature
				!= fleet_replacement_signal_signature(ws)) {
		return true;
	}
	// Dia andou para tras (save/load ou mundo novo): o cache nao vale.
	if (ws.day < cache.day) {
		return true;
	}
	const int period = std::max(1, ws.ai_brain.potential_recompute_days);
	return ws.day - cache.day >= period;
}

void potential_demand_refresh_cache(const WorldState& ws,
		PotentialDemandCache& cache) {
	const int cities = static_cast<int>(ws.cities.size());
	const int products = std::max(0, ws.products);
	cache.values.assign(
		static_cast<std::size_t>(cities) * static_cast<std::size_t>(products),
		0.0);
	cache.cities = cities;
	cache.products = products;
	cache.day = ws.day;
	cache.recipes = ws.recipes.size();
	cache.needs_levels = ws.needs_levels.size();
	cache.government_products = ws.government_products.size();
	cache.durable_decay = ws.durable_decay;
	cache.discount = ws.ai_brain.potential_discount;
	cache.cap = ws.ai_brain.potential_cap;
	cache.needs_loaded = ws.needs_loaded;
	cache.fleet_signal = ws.fleet_replacement_signal;
	cache.fleet_signal_signature = ws.fleet_replacement_signal
		? fleet_replacement_signal_signature(ws) : 0.0;
	if (!ws.needs_loaded || cities <= 0 || products <= 0) {
		return;  // ausencia honesta: tudo zero, sem propagacao
	}
	PotentialDemandIndex index;
	build_potential_demand_index(ws, index);
	std::vector<double> city_potential;
	for (int city = 0; city < cities; ++city) {
		potential_demand_for_city(ws, index, city, ws.ai_brain,
			city_potential);
		std::copy(city_potential.begin(), city_potential.end(),
			cache.values.begin()
				+ static_cast<std::ptrdiff_t>(city) * products);
	}
}

} // namespace ogs
