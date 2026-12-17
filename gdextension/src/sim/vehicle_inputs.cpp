// R8.7 (rework.vehicle_inputs) - tabela/planejamento puro da semente dia-0
// dos insumos de veiculo (iteracao 1: tires + rubber; iteracao 2: engine,
// naval_hull, steel_structure, sensors, electrical_material) e ancora 1 nivel
// aos insumos diretos. Sem godot-cpp, sem dinheiro.
// docs/economy/vehicle_inputs_r8_7.md (secao 7).
#include "sim/vehicle_inputs.h"

#include "sim/potential_demand.h"
#include "sim/vehicle_seed.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ogs {
namespace vehicle_inputs {
namespace {

constexpr double kMinCapacity = 0.05;
// Totais declarados por bem (t/d) e contagem de plantas.
constexpr double kTiresTotal = 20.0;
constexpr double kRubberTotal = 20.0;
constexpr double kEngineTotal = 60.0;
constexpr double kNavalHullTotal = 6.0;
constexpr double kSteelStructureTotal = 6.0;
constexpr double kSensorsTotal = 12.0;
constexpr double kElectricalMaterialTotal = 6.0;
constexpr int kTiresPlants = 5;
constexpr int kRubberPlants = 4;
constexpr int kEnginePlants = 5;
constexpr int kNavalHullPlants = 3;
constexpr int kSteelStructurePlants = 3;
constexpr int kSensorsPlants = 5;
constexpr int kElectricalMaterialPlants = 5;

struct RawPlant {
	const char* good;
	const char* nation;
	double capacity;
};

// Tabela declarada (declared:balancing; decisoes do dono 17/12/2026):
// paises produtores reais. Cada linha e' UMA planta; shares somam 1 por bem.
// Iteracao 2 (D-160): engine = 60 t/d = 25 da frota semeada (truck 20 +
// cargo_ship 4 + cargo_plane 1) + 24,22 da fabrica de car no d90 do gate
// anterior + 10,78 de folga (21,9%); naval_hull/steel_structure 6 t/d
// adicionais (R8.6 ja semeia 4 de cada, total 10); sensors 12 t/d (demanda
// d90 9,87); electrical_material 6 t/d adicionais (R8.6 ja semeia 5, total
// 11 >= demanda 8,90).
const RawPlant kInputRaw[] = {
	// Pneus: 20,0 t/d em 5 plantas (CHN/IND/USA/JPN/THA).
	{"tires", "CHN", 7.0},
	{"tires", "IND", 4.0},
	{"tires", "USA", 4.0},
	{"tires", "JPN", 3.0},
	{"tires", "THA", 2.0},
	// Borracha: 20,0 t/d em 4 plantas (THA/IDN/VNM/MYS).
	{"rubber", "THA", 8.0},
	{"rubber", "IDN", 4.0},
	{"rubber", "VNM", 4.0},
	{"rubber", "MYS", 4.0},
	// Motores (iteracao 2): 60,0 t/d em 5 plantas (CHN/DEU/USA/JPN/IND).
	{"engine", "CHN", 24.0},
	{"engine", "DEU", 12.0},
	{"engine", "USA", 9.0},
	{"engine", "JPN", 9.0},
	{"engine", "IND", 6.0},
	// Casco naval: 6,0 t/d adicionais em 3 plantas, junto dos estaleiros
	// (CHN/KOR/JPN); a R8.6 ja semeia 4,0 t/d nos mesmos paises.
	{"naval_hull", "CHN", 3.0},
	{"naval_hull", "KOR", 2.0},
	{"naval_hull", "JPN", 1.0},
	// Estrutura de aco: 6,0 t/d adicionais em 3 plantas (CHN/KOR/JPN), 1:1
	// com o casco naval e consumo de obras; R8.6 ja semeia 4,0 t/d.
	{"steel_structure", "CHN", 3.0},
	{"steel_structure", "KOR", 2.0},
	{"steel_structure", "JPN", 1.0},
	// Sensores: 12,0 t/d em 5 plantas (USA/JPN/DEU/CHN/KOR).
	{"sensors", "USA", 4.0},
	{"sensors", "JPN", 3.0},
	{"sensors", "DEU", 2.0},
	{"sensors", "CHN", 2.0},
	{"sensors", "KOR", 1.0},
	// Material eletrico: 6,0 t/d adicionais em 5 plantas
	// (USA/JPN/DEU/CHN/KOR); R8.6 ja semeia 5,0 t/d no fecho navio+aviao.
	{"electrical_material", "USA", 2.0},
	{"electrical_material", "JPN", 1.5},
	{"electrical_material", "DEU", 1.0},
	{"electrical_material", "CHN", 1.0},
	{"electrical_material", "KOR", 0.5},
};



// Lista fechada (ordem estavel) do sinal 1 nivel.
const char* const kSignalInputs[] = {
	"tires",
	"batteries",
	"engine",
	"chassis",
	"electrical_material",
	"sensors",
	"naval_hull",
	"fuselage",
	"special_alloy",
	"aluminum_ingot",
};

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

int vehicle_recipe(const WorldState& ws, int product) {
	if (product < 0 || product >= ws.products) {
		return -1;
	}
	return find_recipe(ws, ws.product_names[static_cast<std::size_t>(
		product)], product);
}

double input_ratio(const WorldState& ws, int recipe_index, int input) {
	if (recipe_index < 0
			|| recipe_index >= static_cast<int>(ws.recipes.size())) {
		return 0.0;
	}
	const Recipe& recipe = ws.recipes[static_cast<std::size_t>(recipe_index)];
	if (recipe.yield <= 0.0 || input < 0) {
		return 0.0;
	}
	double ratio = 0.0;
	for (int slot = 0; slot < recipe.input_count; ++slot) {
		if (recipe.inputs[slot] == input) {
			ratio += recipe.input_qty[slot] / recipe.yield;
		}
	}
	return ratio;
}

bool signal_input_name(const std::string& name) {
	for (const char* listed : kSignalInputs) {
		if (name == listed) {
			return true;
		}
	}
	return false;
}

// Propaga a ancora de UM veiculo para a lista fechada: 1 nivel direto da
// receita + o elo fuselagem->special_alloy/aluminum_ingot (os unicos dois
// insumos da lista que sao consumidos pela fuselagem). Nada fora da lista e'
// escrito (rubber, tungsten_ingot, carbon_fiber, etc.).
void accumulate_vehicle_anchor(const WorldState& ws, int vehicle_product,
		double amount, std::vector<double>& out_row) {
	if (!(amount > 0.0)) {
		return;
	}
	const int recipe_index = vehicle_recipe(ws, vehicle_product);
	if (recipe_index < 0) {
		return;
	}
	const Recipe& recipe = ws.recipes[static_cast<std::size_t>(recipe_index)];
	if (recipe.yield <= 0.0) {
		return;
	}
	for (int slot = 0; slot < recipe.input_count; ++slot) {
		const int input = recipe.inputs[slot];
		if (input < 0 || input >= ws.products) {
			continue;
		}
		const double ratio = recipe.input_qty[slot] / recipe.yield;
		if (ratio <= 0.0 || !is_signal_input(ws, input)) {
			continue;
		}
		out_row[static_cast<std::size_t>(input)] += amount * ratio;
		// Elo declarado da lista: fuselagem -> special_alloy/aluminum_ingot.
		const int input_recipe = vehicle_recipe(ws, input);
		if (input_recipe < 0) {
			continue;
		}
		const Recipe& nested =
			ws.recipes[static_cast<std::size_t>(input_recipe)];
		if (nested.yield <= 0.0) {
			continue;
		}
		for (int sub = 0; sub < nested.input_count; ++sub) {
			const int sub_input = nested.inputs[sub];
			if (sub_input < 0 || sub_input >= ws.products
					|| !is_signal_input(ws, sub_input)) {
				continue;
			}
			const std::string& name =
				ws.product_names[static_cast<std::size_t>(sub_input)];
			if (name != "special_alloy" && name != "aluminum_ingot") {
				continue;
			}
			const double sub_ratio = nested.input_qty[sub] / nested.yield;
			if (sub_ratio > 0.0) {
				out_row[static_cast<std::size_t>(sub_input)] +=
					amount * ratio * sub_ratio;
			}
		}
	}
}

}  // namespace

const std::vector<PlantSpec>& input_plants() {
	static const std::vector<PlantSpec> plants = [] {
		std::vector<PlantSpec> out;
		for (const RawPlant& raw : kInputRaw) {
			PlantSpec spec;
			spec.good = raw.good;
			spec.nation = raw.nation;
			spec.capacity = raw.capacity;
			out.push_back(spec);
		}
		return out;
	}();
	return plants;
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
	const std::vector<PlantSpec>& plants = input_plants();
	std::map<std::string, double> total;
	std::map<std::string, int> count;
	for (const PlantSpec& spec : plants) {
		if (!std::isfinite(spec.capacity)
				|| spec.capacity < kMinCapacity) {
			return fail("capacity_min: " + spec.good + "/" + spec.nation);
		}
		if (spec.good != "tires" && spec.good != "rubber"
				&& spec.good != "engine" && spec.good != "naval_hull"
				&& spec.good != "steel_structure"
				&& spec.good != "sensors"
				&& spec.good != "electrical_material") {
			return fail("good desconhecido: " + spec.good);
		}
		total[spec.good] += spec.capacity;
		++count[spec.good];
	}
	const std::map<std::string, double> expected_total = {
		{"tires", kTiresTotal},
		{"rubber", kRubberTotal},
		{"engine", kEngineTotal},
		{"naval_hull", kNavalHullTotal},
		{"steel_structure", kSteelStructureTotal},
		{"sensors", kSensorsTotal},
		{"electrical_material", kElectricalMaterialTotal},
	};
	const std::map<std::string, int> expected_count = {
		{"tires", kTiresPlants},
		{"rubber", kRubberPlants},
		{"engine", kEnginePlants},
		{"naval_hull", kNavalHullPlants},
		{"steel_structure", kSteelStructurePlants},
		{"sensors", kSensorsPlants},
		{"electrical_material", kElectricalMaterialPlants},
	};
	for (const auto& entry : expected_total) {
		if (!close_enough(total[entry.first], entry.second)) {
			return fail(entry.first + ": total fora da tabela");
		}
		if (count[entry.first] != expected_count.at(entry.first)) {
			return fail(entry.first + ": contagem fora da tabela");
		}
	}
	if (total.size() != expected_total.size()
			|| count.size() != expected_count.size()) {
		return fail("tabela de insumos inesperada");
	}
	for (const auto& entry : total) {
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
	return true;
}

Plan plan(const WorldState& ws) {
	Plan out;
	std::map<std::string, int> serial_by_good_city;
	const auto append = [&out, &ws, &serial_by_good_city](
			const PlantSpec& spec) {
		const int city_index = vehicle_seed::host_city_index(ws,
			spec.nation);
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
		const std::string serial_key = spec.good + "|" + city.id;
		auto serial_found = serial_by_good_city.find(serial_key);
		if (serial_found == serial_by_good_city.end()) {
			// Conta as plantas dia-0 ja existentes desse bem na cidade
			// (bootstrap/seed_goods/R8.6): o serial novo comeca depois delas
			// para o id `SEED-<good>[-<n>]-<city>` nunca colidir com uma
			// semente anterior (ex.: sensors em DEU/CHN/KOR do seed_goods).
			int existing = 0;
			for (const Building& building : ws.buildings) {
				if (building.city == city.id
						&& building.resource == spec.good) {
					++existing;
				}
			}
			serial_found = serial_by_good_city
				.emplace(serial_key, existing).first;
		}
		int& serial = serial_found->second;
		++serial;
		row.building_id = serial == 1
			? "SEED-" + spec.good + "-" + city.id
			: "SEED-" + spec.good + "-" + std::to_string(serial) + "-"
				+ city.id;
		out.rows.push_back(row);
	};
	for (const PlantSpec& spec : input_plants()) {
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
	if (!day0_goods) {
		if (error != nullptr) {
			*error = "rework.vehicle_inputs requer rework.day0_goods ON";
		}
		return false;
	}
	return true;
}

bool is_signal_input(const WorldState& ws, int product) {
	if (product < 0 || product >= ws.products) {
		return false;
	}
	return signal_input_name(
		ws.product_names[static_cast<std::size_t>(product)]);
}

void signal_input_products(const WorldState& ws, std::vector<int>& out) {
	out.clear();
	for (const char* name : kSignalInputs) {
		const int product = find_product(ws, name);
		if (product >= 0) {
			out.push_back(product);
		}
	}
}

void fleet_input_anchor_grid(const WorldState& ws,
		std::vector<double>& out) {
	const int products = std::max(0, ws.products);
	const std::size_t cities = ws.cities.size();
	out.assign(cities * static_cast<std::size_t>(products), 0.0);
	if (!ws.vehicle_inputs || !ws.fleet_replacement_signal
			|| !ws.fleet_acquisition || !ws.fleet_entities || cities == 0
			|| products == 0) {
		return;
	}
	std::vector<double> vehicle_anchor;
	std::vector<double> row(static_cast<std::size_t>(products), 0.0);
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		fleet_replacement_city_anchor(ws, static_cast<int>(city_index),
			vehicle_anchor);
		std::fill(row.begin(), row.end(), 0.0);
		const int vehicles[3] = {ws.fleet_product_truck,
			ws.fleet_product_ship, ws.fleet_product_plane};
		for (int modal = 0; modal < 3; ++modal) {
			const int vehicle = vehicles[modal];
			if (vehicle < 0 || vehicle >= products) {
				continue;
			}
			const double amount =
				vehicle_anchor[static_cast<std::size_t>(vehicle)];
			if (amount > 0.0) {
				accumulate_vehicle_anchor(ws, vehicle, amount, row);
			}
		}
		for (int product = 0; product < products; ++product) {
			out[city_index * static_cast<std::size_t>(products)
				+ static_cast<std::size_t>(product)] =
				row[static_cast<std::size_t>(product)];
		}
	}
}

void fleet_input_city_anchor(const WorldState& ws, int city_index,
		std::vector<double>& out) {
	const int products = std::max(0, ws.products);
	out.assign(static_cast<std::size_t>(products), 0.0);
	if (!ws.vehicle_inputs || !ws.fleet_replacement_signal
			|| !ws.fleet_acquisition || !ws.fleet_entities || products == 0
			|| city_index < 0
			|| city_index >= static_cast<int>(ws.cities.size())) {
		return;
	}
	std::vector<double> vehicle_anchor;
	fleet_replacement_city_anchor(ws, city_index, vehicle_anchor);
	const int vehicles[3] = {ws.fleet_product_truck,
		ws.fleet_product_ship, ws.fleet_product_plane};
	for (int modal = 0; modal < 3; ++modal) {
		const int vehicle = vehicles[modal];
		if (vehicle < 0 || vehicle >= products) {
			continue;
		}
		const double amount =
			vehicle_anchor[static_cast<std::size_t>(vehicle)];
		if (amount > 0.0) {
			accumulate_vehicle_anchor(ws, vehicle, amount, out);
		}
	}
}

}  // namespace vehicle_inputs
}  // namespace ogs
