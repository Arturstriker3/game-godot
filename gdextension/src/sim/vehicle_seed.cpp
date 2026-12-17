// R8.6 (rework.vehicle_seed) — tabela e planejamento puro da semente dia-0 de
// veiculos e da cadeia companheira. Sem godot-cpp, sem dinheiro.
// docs/economy/vehicle_seed.md; decisao D-158 no GAME_STATE.md.
#include "sim/vehicle_seed.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ogs {
namespace vehicle_seed {
namespace {

// Tabela declarada (docs/economy/vehicle_seed.md secao 1; params_source
// declared:balancing). Cada linha e' UMA planta; CHN tem 2 de truck e 2 de
// cargo_ship.
constexpr double kMinCapacity = 0.05;
constexpr double kTruckTotal = 20.0;
constexpr double kShipTotal = 4.0;
constexpr double kPlaneTotal = 1.0;
constexpr int kTruckPlants = 9;
constexpr int kShipPlants = 4;
constexpr int kPlanePlants = 5;

const char* const kTruckGood = "truck";
const char* const kShipGood = "cargo_ship";
const char* const kPlaneGood = "cargo_plane";

struct RawPlant {
	const char* good;
	const char* nation;
	double capacity;
};

const RawPlant kVehicleRaw[] = {
	// Caminhoes (truck): 20,0 t/dia em 9 plantas, 8 paises.
	{kTruckGood, "CHN", 5.0},
	{kTruckGood, "CHN", 4.0},
	{kTruckGood, "USA", 3.0},
	{kTruckGood, "JPN", 2.0},
	{kTruckGood, "IND", 2.0},
	{kTruckGood, "DEU", 1.0},
	{kTruckGood, "MEX", 1.0},
	{kTruckGood, "KOR", 1.0},
	{kTruckGood, "BRA", 1.0},
	// Navios (cargo_ship): 4,0 t/dia em 4 plantas, 3 paises.
	{kShipGood, "CHN", 1.5},
	{kShipGood, "CHN", 1.0},
	{kShipGood, "KOR", 1.0},
	{kShipGood, "JPN", 0.5},
	// Avioes (cargo_plane): 1,0 t/dia em 5 plantas, 5 paises.
	{kPlaneGood, "USA", 0.4},
	{kPlaneGood, "DEU", 0.2},
	{kPlaneGood, "FRA", 0.2},
	{kPlaneGood, "BRA", 0.1},
	{kPlaneGood, "CAN", 0.1},
};

// Ordem determinista dos insumos da cadeia companheira (capacidade derivada
// dos finais por `capacity_from`; 1:1 nas receitas atuais).
const char* const kCompanionOrder[] = {
	"naval_hull",
	"steel_structure",
	"hardware",
	"fuselage",
	"special_alloy",
	"carbon_fiber",
	"electrical_material",
};

// Ordem de nacoes da tabela (primeira aparicao em kVehicleRaw).
const std::vector<std::string>& nation_order() {
	static const std::vector<std::string> order = [] {
		std::vector<std::string> out;
		std::set<std::string> seen;
		for (const RawPlant& raw : kVehicleRaw) {
			if (seen.insert(raw.nation).second) {
				out.push_back(raw.nation);
			}
		}
		return out;
	}();
	return order;
}

bool close_enough(double a, double b) {
	return std::fabs(a - b) <= 1e-9;
}

int find_product(const WorldState& ws, const std::string& good) {
	for (std::size_t index = 0; index < ws.product_names.size(); ++index) {
		if (ws.product_names[index] == good) {
			return static_cast<int>(index);
		}
	}
	return -1;
}

int find_recipe(const WorldState& ws, const std::string& good, int product) {
	int fallback = -1;
	for (std::size_t index = 0; index < ws.recipes.size(); ++index) {
		if (ws.recipes[index].id == good
				&& ws.recipes[index].output == product) {
			return static_cast<int>(index);
		}
		if (ws.recipes[index].output == product && fallback < 0) {
			fallback = static_cast<int>(index);
		}
	}
	return fallback;
}

// Cidade-anfitria determinista: maior `simulation_population` da nacao;
// empate -> capital; empate -> menor id.
int choose_city(const WorldState& ws, const std::string& nation) {
	int best = -1;
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		const City& city = ws.cities[index];
		if (city.nation != nation) {
			continue;
		}
		if (best < 0) {
			best = static_cast<int>(index);
			continue;
		}
		const City& current = ws.cities[static_cast<std::size_t>(best)];
		if (city.simulation_population != current.simulation_population) {
			if (city.simulation_population > current.simulation_population) {
				best = static_cast<int>(index);
			}
			continue;
		}
		if (city.capital != current.capital) {
			if (city.capital) {
				best = static_cast<int>(index);
			}
			continue;
		}
		if (city.id < current.id) {
			best = static_cast<int>(index);
		}
	}
	return best;
}

}  // namespace

const std::vector<PlantSpec>& vehicle_plants() {
	static const std::vector<PlantSpec> plants = [] {
		std::vector<PlantSpec> out;
		for (const RawPlant& raw : kVehicleRaw) {
			PlantSpec spec;
			spec.good = raw.good;
			spec.nation = raw.nation;
			spec.capacity = raw.capacity;
			spec.companion = false;
			out.push_back(spec);
		}
		return out;
	}();
	return plants;
}

std::vector<PlantSpec> companion_plants() {
	// Necessidade por (nacao, bem final): soma das capacidades finais.
	std::map<std::string, double> ship_by_nation;
	std::map<std::string, double> plane_by_nation;
	for (const PlantSpec& spec : vehicle_plants()) {
		if (spec.good == kShipGood) {
			ship_by_nation[spec.nation] += spec.capacity;
		} else if (spec.good == kPlaneGood) {
			plane_by_nation[spec.nation] += spec.capacity;
		}
	}
	std::vector<PlantSpec> out;
	for (const char* good : kCompanionOrder) {
		const std::string name(good);
		for (const std::string& nation : nation_order()) {
			double capacity = 0.0;
			if (name == "naval_hull" || name == "steel_structure"
					|| name == "hardware") {
				// naval_hull <- steel_structure + steel (1:1);
				// steel_structure <- steel + hardware (1:1);
				// hardware <- iron_ingot (1:1): corrente 1:1 com cargo_ship.
				capacity = ship_by_nation[nation];
			} else if (name == "fuselage" || name == "special_alloy"
					|| name == "carbon_fiber") {
				// fuselage <- aluminum_ingot + special_alloy + carbon_fiber
				// (1:1): corrente 1:1 com cargo_plane.
				capacity = plane_by_nation[nation];
			} else if (name == "electrical_material") {
				// Consumido 1:1 por cargo_ship E cargo_plane.
				capacity = ship_by_nation[nation] + plane_by_nation[nation];
			}
			if (capacity <= 0.0) {
				continue;
			}
			PlantSpec spec;
			spec.good = name;
			spec.nation = nation;
			spec.capacity = capacity;
			spec.companion = true;
			out.push_back(spec);
		}
	}
	return out;
}

bool validate(std::string* error) {
	if (error != nullptr) {
		error->clear();
	}
	const auto fail = [error](const std::string& message) {
		if (error != nullptr) {
			*error = message;
		}
		return false;
	};
	const std::vector<PlantSpec>& plants = vehicle_plants();
	std::map<std::string, double> total_by_good;
	std::map<std::string, int> count_by_good;
	std::set<std::pair<std::string, std::string>> known;
	for (const PlantSpec& spec : plants) {
		if (!std::isfinite(spec.capacity)
				|| spec.capacity < kMinCapacity) {
			return fail("capacity_min: " + spec.good + "/" + spec.nation);
		}
		if (spec.good != kTruckGood && spec.good != kShipGood
				&& spec.good != kPlaneGood) {
			return fail("good desconhecido: " + spec.good);
		}
		total_by_good[spec.good] += spec.capacity;
		++count_by_good[spec.good];
		known.insert({spec.good, spec.nation});
	}
	if (!close_enough(total_by_good[kTruckGood], kTruckTotal)
			|| count_by_good[kTruckGood] != kTruckPlants) {
		return fail("truck: total/contagem fora da tabela");
	}
	if (!close_enough(total_by_good[kShipGood], kShipTotal)
			|| count_by_good[kShipGood] != kShipPlants) {
		return fail("cargo_ship: total/contagem fora da tabela");
	}
	if (!close_enough(total_by_good[kPlaneGood], kPlaneTotal)
			|| count_by_good[kPlaneGood] != kPlanePlants) {
		return fail("cargo_plane: total/contagem fora da tabela");
	}
	// Shares por bem somam 1 (nao ha produtor residual escondido).
	for (const auto& entry : total_by_good) {
		if (entry.second <= 0.0) {
			return fail("total zero: " + entry.first);
		}
		double share_sum = 0.0;
		for (const PlantSpec& spec : plants) {
			if (spec.good == entry.first) {
				share_sum += spec.capacity / entry.second;
			}
		}
		if (!close_enough(share_sum, 1.0)) {
			return fail("shares nao somam 1: " + entry.first);
		}
	}
	// Cadeia companheira: 7 insumos, todos finitos e >= capacity_min.
	const std::vector<PlantSpec> companions = companion_plants();
	std::map<std::string, double> companion_total;
	for (const PlantSpec& spec : companions) {
		if (!std::isfinite(spec.capacity)
				|| spec.capacity < kMinCapacity) {
			return fail("companion capacity_min: " + spec.good + "/"
				+ spec.nation);
		}
		companion_total[spec.good] += spec.capacity;
	}
	const std::map<std::string, double> expected = {
		{"naval_hull", kShipTotal},
		{"steel_structure", kShipTotal},
		{"hardware", kShipTotal},
		{"fuselage", kPlaneTotal},
		{"special_alloy", kPlaneTotal},
		{"carbon_fiber", kPlaneTotal},
		{"electrical_material", kShipTotal + kPlaneTotal},
	};
	for (const auto& entry : expected) {
		if (!close_enough(companion_total[entry.first], entry.second)) {
			return fail("companion total: " + entry.first);
		}
	}
	if (companion_total.size() != expected.size()) {
		return fail("companion: lista de insumos inesperada");
	}
	(void)known;
	return true;
}

Plan plan(const WorldState& ws) {
	Plan out;
	std::map<std::string, int> serial_by_good_city;
	const auto append = [&out, &ws, &serial_by_good_city](
			const PlantSpec& spec) {
		const int city_index = choose_city(ws, spec.nation);
		if (city_index < 0) {
			++out.missing_city;
			return;
		}
		const City& city = ws.cities[static_cast<std::size_t>(city_index)];
		const int product = find_product(ws, spec.good);
		if (product < 0) {
			++out.missing_recipe;
			return;
		}
		const int recipe = find_recipe(ws, spec.good, product);
		if (recipe < 0) {
			++out.missing_recipe;
			return;
		}
		const Recipe& chosen = ws.recipes[static_cast<std::size_t>(recipe)];
		Row row;
		row.good = spec.good;
		row.nation = spec.nation;
		row.city = city.id;
		row.product = product;
		row.recipe = recipe;
		row.capacity = spec.capacity;
		row.cost = spec.capacity * chosen.capital_per_capacity;
		int& serial = serial_by_good_city[spec.good + "|" + city.id];
		++serial;
		row.building_id = serial == 1
			? "SEED-" + spec.good + "-" + city.id
			: "SEED-" + spec.good + "-" + std::to_string(serial) + "-"
				+ city.id;
		out.rows.push_back(row);
	};
	// Insumos antes dos pais (ordem da cadeia), depois os finais na ordem da
	// tabela (truck -> cargo_ship -> cargo_plane).
	for (const PlantSpec& spec : companion_plants()) {
		append(spec);
	}
	for (const PlantSpec& spec : vehicle_plants()) {
		append(spec);
	}
	return out;
}

bool resolve_flag(bool requested, bool day0_goods, std::string* error) {
	if (error != nullptr) {
		error->clear();
	}
	if (!requested) {
		return false;
	}
	// D-158: a semente e' de mundo novo e convive com o seed por valor das 16
	// categorias; ON sem day0_goods e' config invalida (flag desligada).
	if (!day0_goods) {
		if (error != nullptr) {
			*error = "rework.vehicle_seed requer rework.day0_goods ON";
		}
		return false;
	}
	return true;
}

}  // namespace vehicle_seed
}  // namespace ogs
