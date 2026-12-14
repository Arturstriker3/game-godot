// F1.2 (blocos) — sim/blocks/power/interconnect.cpp: rede, declaração e
// obras de interconexão. Movido VERBATIM de `grid.cpp`; nenhuma regra,
// ordem ou número mudou. A fase do dia (despacho por mérito) vive em
// dispatch.cpp.
#include "power_internal.h"

#include "../../sim_core.h"
#include "../../world_state.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace ogs {

void after_load(WorldState& ws) {
	// Sem estado de energia semeado (`power_cities` vazio) nada é criado aqui:
	// a ausência é declarada e o PowerService decide o que aplicar. O vetor
	// só é realinhado quando já existe estado (save v35/semeado).
	if (!ws.power_cities.empty()
			&& ws.power_cities.size() != ws.cities.size()) {
		ws.power_cities.resize(ws.cities.size());
	}
	for (PowerPlant& plant : ws.power_plants) {
		if (plant.city_index < 0
				|| plant.city_index >= static_cast<int>(ws.cities.size())) {
			plant.city_index = -1;
		}
	}
	for (auto& row : ws.power_grids) {
		PowerGridState& grid = row.second;
		grid.connected = 0;
		grid.partial = 0;
		grid.isolated = 0;
		grid.exists = false;
	}
	for (std::size_t index = 0; index < ws.power_cities.size()
			&& index < ws.cities.size(); ++index) {
		PowerGridState& grid = ws.power_grids[ws.cities[index].nation];
		grid.nation = ws.cities[index].nation;
		const PowerCityState& state = ws.power_cities[index];
		if (state.connection == POWER_CONNECTED) {
			grid.connected += 1;
			grid.exists = true;
		} else if (state.connection == POWER_PARTIAL) {
			grid.partial += 1;
			grid.exists = true;
		} else {
			grid.isolated += 1;
		}
	}
	ws.power_ready = ws.power_ready && !ws.power_cities.empty();
	// Usinas privadas: save antigo sem dono nominal e usina nova concluída
	// recebem dono inteiro pelo maior déficit de alvo. Idempotente; OFF no-op.
	assign_energy_owners(ws);
}

// E5 (D-117) — semeia as interconexões do ano-base. A capacidade do dado é
// escalada pela fração simulada da nação IMPORTADORA (o fluxo do dado é a
// importação dela, como a demanda Ember), do mesmo jeito que o parque.
void seed_interconnects(WorldState& ws,
		const std::vector<InterconnectDef>& defs, bool only_missing) {
	if (only_missing && ws.power_interconnects_ready) {
		return;
	}
	if (defs.empty()) {
		ws.interconnects.clear();
		ws.power_interconnects_ready = true;
		return;
	}
	if (ws.power_grids.empty()) {
		// Sem redes declaradas ainda: não marca pronto (o chamador reaplica
		// depois de `set_power_definitions`).
		return;
	}
	std::map<std::string, double> sim_pop;
	std::map<std::string, double> shown_pop;
	for (const City& city : ws.cities) {
		if (city.population > 0.0 && city.simulation_population > 0.0) {
			sim_pop[city.nation] += city.simulation_population;
			shown_pop[city.nation] += city.population;
		}
	}
	const auto nation_scale = [&sim_pop, &shown_pop](
			const std::string& nation) {
		const auto sim = sim_pop.find(nation);
		const auto shown = shown_pop.find(nation);
		if (sim == sim_pop.end() || shown == shown_pop.end()
				|| shown->second <= 0.0) {
			return 1.0;
		}
		return std::clamp(sim->second / shown->second, 0.0, 1.0);
	};
	// R6: com `power_fuel` ON a linha usa a mesma fração simulada oficial do
	// parque/demanda (power.h); OFF fica na fração por nação.
	const auto line_scale = [&ws, &nation_scale](const std::string& nation) {
		return power_scale_fraction(ws.power_params, ws.power_fuel,
			nation_scale(nation));
	};
	ws.interconnects.clear();
	for (const InterconnectDef& def : defs) {
		if (def.a.empty() || def.b.empty() || def.a == def.b
				|| !(def.capacity_mw > 0.0)) {
			continue;
		}
		// Só redes NACIONAIS comerciam (D-116): operador + conectada nos dois
		// lados. Rede parcial/isolada fica de fora da E5.
		const auto grid_a = ws.power_grids.find(def.a);
		const auto grid_b = ws.power_grids.find(def.b);
		if (grid_a == ws.power_grids.end() || grid_b == ws.power_grids.end()
				|| !grid_a->second.exists || !grid_b->second.exists
				|| grid_a->second.connected <= 0
				|| grid_b->second.connected <= 0) {
			continue;
		}
		const std::string& deficit_nation = def.importer.empty()
			? def.a : def.importer;
		InterconnectState line;
		line.a = def.a;
		line.b = def.b;
		line.capacity_mw = def.capacity_mw * line_scale(deficit_nation);
		line.built_day = ws.day;
		line.initial = true;
		// E7 (D-120): contrato de suprimento do ano-base. A direção é a do
		// dado (`importer`); a quantidade média (MW) é escalada pela fração
		// simulada do importador — a mesma escala da capacidade e do parque —
		// e nunca passa da capacidade da linha. Sem `importer` (par só de
		// capacidade), o contrato fica 0: a linha segue só no mercado de sobra.
		if (!def.importer.empty()
				&& (def.importer == def.a || def.importer == def.b)) {
			line.contract_importer = def.importer;
			line.contract_exporter = def.importer == def.a ? def.b : def.a;
			line.contract_mw = std::min(line.capacity_mw,
				std::max(0.0, def.contract_mw)
				* line_scale(line.contract_importer));
		}
		ws.interconnects.push_back(line);
	}
	std::stable_sort(ws.interconnects.begin(), ws.interconnects.end(),
		[](const InterconnectState& left, const InterconnectState& right) {
			if (left.a != right.a) {
				return left.a < right.a;
			}
			return left.b < right.b;
		});
	ws.power_interconnects_ready = true;
}

// ---------------------------------------------------------------------------
// SimCore — API de declaração/obra.
// ---------------------------------------------------------------------------
void SimCore::set_power_city(const std::string& city_id, int connection,
		double line_mw, double access_pct) {
	City* city = find_city(city_id);
	if (city == nullptr) {
		return;
	}
	const std::size_t index = static_cast<std::size_t>(city - ws_.cities.data());
	if (ws_.power_cities.size() != ws_.cities.size()) {
		ws_.power_cities.resize(ws_.cities.size());
	}
	PowerCityState& state = ws_.power_cities[index];
	state.has_data = true;
	state.connection = std::clamp(connection, 0, 2);
	state.line_mw = std::max(0.0, line_mw);
	state.access_pct = std::clamp(access_pct, 0.0, 100.0);
	after_load(ws_);
}

bool SimCore::build_power_line(const std::string& city_id, double mw,
		const std::string& group_id, std::string* err) {
	const auto fail = [&err](const char* message) {
		if (err != nullptr) {
			*err = message;
		}
		return false;
	};
	City* city = find_city(city_id);
	if (city == nullptr) {
		return fail("cidade desconhecida");
	}
	if (!(mw > 0.0)) {
		return fail("capacidade inválida");
	}
	if (ws_.power_cities.size() != ws_.cities.size()) {
		ws_.power_cities.resize(ws_.cities.size());
	}
	const std::size_t index = static_cast<std::size_t>(city - ws_.cities.data());
	PowerCityState& state = ws_.power_cities[index];
	for (const ConstructionProject& project : ws_.construction_projects) {
		if (project.kind == CONSTRUCTION_POWER_LINE
				&& project.city == city->id) {
			return fail("obra em andamento");
		}
	}
	const PowerParams& params = ws_.power_params;
	const double cost = mw * params.capex_per_mw_line;
	Money* cash = nullptr;
	std::string owner = "state";
	if (group_id.empty()) {
		cash = &city->government_budget;
	} else {
		Group* group = find_group(group_id);
		if (group == nullptr) {
			return fail("grupo desconhecido");
		}
		cash = &group->cash;
		owner = group->origin_nation == city->nation
			? "national:" + group->id
			: "foreign:" + group->id + "@" + group->origin_nation;
	}
	if (*cash < port_to_money(cost)) {
		return fail("orçamento insuficiente");
	}
	ConstructionProject project;
	project.id = "PWL-" + city->id + "-" + std::to_string(ws_.day);
	project.building_id = project.id;
	project.city = city->id;
	project.owner = owner;
	project.group_id = group_id;
	project.kind = CONSTRUCTION_POWER_LINE;
	project.power_mw = mw;
	project.output_product = -1;
	// B3: quantiza o capex UMA vez; o caixa e o orcamento da obra usam o
	// MESMO Money (sem residuo de arredondamento entre o debito e o projeto).
	const Money cost_ticks = port_to_money_bounded(cost,
		port_to_double(*cash));
	if (cost_ticks.ticks <= 0) {
		return fail("orçamento insuficiente");
	}
	project.total_cost = cost_ticks;
	project.duration_days = params.build_days_line;
	*cash -= cost_ticks;
	add_construction_project(project);
	(void)state;
	return true;
}

void SimCore::set_power_interconnects(
		const std::vector<InterconnectDef>& defs, bool only_missing) {
	seed_interconnects(ws_, defs, only_missing);
}

// E5 (D-117) — obra de interconexão entre duas REDES NACIONAIS. Mesmo padrão
// da linha de cidade (`build_power_line`): paga `capex_per_mw_line` × MW do
// caixa do dono, entra na fila §15 e, ao concluir, soma capacidade ao par.
bool SimCore::build_interconnect(const std::string& nation_a,
		const std::string& nation_b, double mw, const std::string& group_id,
		std::string* err) {
	const auto fail = [&err](const char* message) {
		if (err != nullptr) {
			*err = message;
		}
		return false;
	};
	if (nation_a.empty() || nation_b.empty() || nation_a == nation_b) {
		return fail("nações inválidas");
	}
	if (!(mw > 0.0)) {
		return fail("capacidade inválida");
	}
	const auto grid_a = ws_.power_grids.find(nation_a);
	const auto grid_b = ws_.power_grids.find(nation_b);
	if (grid_a == ws_.power_grids.end() || !grid_a->second.exists
			|| grid_a->second.connected <= 0) {
		return fail("rede nacional ausente: nação A");
	}
	if (grid_b == ws_.power_grids.end() || !grid_b->second.exists
			|| grid_b->second.connected <= 0) {
		return fail("rede nacional ausente: nação B");
	}
	std::string a = nation_a;
	std::string b = nation_b;
	if (b < a) {
		std::swap(a, b);
	}
	for (const ConstructionProject& project : ws_.construction_projects) {
		if (project.kind == CONSTRUCTION_INTERCONNECT
				&& project.power_nation_a == a
				&& project.power_nation_b == b) {
			return fail("obra em andamento");
		}
	}
	// Cidade que assina a obra: a maior CONECTADA da nação A (determinístico:
	// ordem do vetor, empate fica com a primeira).
	City* owner_city = nullptr;
	const std::size_t city_count = std::min(ws_.power_cities.size(),
		ws_.cities.size());
	for (std::size_t index = 0; index < city_count; ++index) {
		City& city = ws_.cities[index];
		if (city.nation != a
				|| ws_.power_cities[index].connection != POWER_CONNECTED) {
			continue;
		}
		if (owner_city == nullptr
				|| city.simulation_population > owner_city->simulation_population) {
			owner_city = &city;
		}
	}
	if (owner_city == nullptr) {
		return fail("cidade conectada ausente na nação A");
	}
	const PowerParams& params = ws_.power_params;
	const double cost = mw * params.capex_per_mw_line;
	Money* cash = nullptr;
	std::string owner = "state";
	if (group_id.empty()) {
		cash = &owner_city->government_budget;
	} else {
		Group* group = find_group(group_id);
		if (group == nullptr) {
			return fail("grupo desconhecido");
		}
		cash = &group->cash;
		owner = group->origin_nation == a
			? "national:" + group->id
			: "foreign:" + group->id + "@" + group->origin_nation;
	}
	if (*cash < port_to_money(cost)) {
		return fail("orçamento insuficiente");
	}
	ConstructionProject project;
	project.id = "PWI-" + a + "-" + b + "-" + std::to_string(ws_.day)
		+ "-" + std::to_string(ws_.construction_projects.size());
	project.building_id = project.id;
	project.city = owner_city->id;
	project.owner = owner;
	project.group_id = group_id;
	project.kind = CONSTRUCTION_INTERCONNECT;
	project.power_nation_a = a;
	project.power_nation_b = b;
	project.power_mw = mw;
	project.output_product = -1;
	// B3: mesma porta da linha de cidade (caixa e projeto no mesmo Money).
	const Money cost_ticks = port_to_money_bounded(cost,
		port_to_double(*cash));
	if (cost_ticks.ticks <= 0) {
		return fail("orçamento insuficiente");
	}
	project.total_cost = cost_ticks;
	project.duration_days = params.build_days_line;
	*cash -= cost_ticks;
	add_construction_project(project);
	return true;
}

} // namespace ogs
