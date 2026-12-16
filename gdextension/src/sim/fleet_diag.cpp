// R8.0 - diagnostico de leitura da frota real x derivada (docs/economy/
// fleet_r8.md secao 5). Derivacao PURA: nenhuma escrita em WorldState, save
// ou dinheiro; o status so chama esta funcao com `rework.fleet_diag` ON.
#include "fleet_diag.h"

#include "sim_core.h"
#include "world_state.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ogs {
namespace fleet_diag {
namespace {

const char* mode_key(TransportMode mode) {
	switch (mode) {
		case TransportMode::Ship:
			return "ship";
		case TransportMode::Plane:
			return "plane";
		case TransportMode::Truck:
		default:
			return "truck";
	}
}

// Capacidade efetiva de hoje: a mesma expressao de `fleet_capacity_scale`
// (veiculos x saude - ocupados), nunca negativa, vezes a carga de um lote do
// `ModeSpec` (o piso fisico de `route_demand`).
double effective_capacity_tons(double vehicles, double health, double busy,
		double batch_capacity_tons) {
	const double free_units = std::max(0.0, vehicles * health - busy);
	return free_units * batch_capacity_tons;
}

} // namespace

FleetDiag derive(const WorldState& ws, const CargoClassMap& classes) {
	FleetDiag out;
	out.cargo_class_source = classes.source;

	// ---- donos candidatos: grupos existentes do setor `transport` ----------
	// `ws.groups` e' vetor determinista (criado por promote_private_buildings_
	// to_groups em ordem de bucket/id). Onde nao houver grupo do setor, a lista
	// fica vazia (ausencia declarada; nunca se cria empresa fantasma).
	std::map<std::string, std::vector<std::string>> candidates_by_nation;
	std::map<std::string, std::size_t> group_rows;
	for (const Group& group : ws.groups) {
		if (group.sector != "transport") {
			continue;
		}
		GroupFleetDiag entry;
		entry.id = group.id;
		entry.nation = group.origin_nation;
		entry.sector = group.sector;
		entry.state_owned = group.state_owned;
		group_rows[group.id] = out.groups.size();
		out.groups.push_back(std::move(entry));
		candidates_by_nation[group.origin_nation].push_back(group.id);
	}

	// R8.1: com `rework.fleet_entities` ON os pools existem e a frota dona
	// por grupo/nacao deixa de ser zero (R8.0 nao tinha FleetEntity). Sem
	// pools (OFF) os numeros continuam zero, ausencia declarada.
	std::map<std::string, double> owned_vehicles_by_nation;
	const double diag_truck_batch =
		SimCore::spec(TransportMode::Truck).batch_capacity_tons;
	const double diag_ship_batch =
		SimCore::spec(TransportMode::Ship).batch_capacity_tons;
	const double diag_plane_batch =
		SimCore::spec(TransportMode::Plane).batch_capacity_tons;
	for (const FleetEntity& entity : ws.fleet_pools) {
		const double vehicles = std::max(0.0, entity.vehicles);
		owned_vehicles_by_nation[entity.nation] += vehicles;
		const auto row = group_rows.find(entity.owner_group_id);
		if (row == group_rows.end()
				|| row->second >= out.groups.size()) {
			continue;
		}
		GroupFleetDiag& group = out.groups[row->second];
		double batch = diag_truck_batch;
		if (entity.modal == "ship") {
			group.vehicles.ship += vehicles;
			group.capacity_tons_day.ship += effective_capacity_tons(
				entity.vehicles, entity.health, entity.busy,
				diag_ship_batch);
			continue;
		}
		if (entity.modal == "plane") {
			group.vehicles.plane += vehicles;
			group.capacity_tons_day.plane += effective_capacity_tons(
				entity.vehicles, entity.health, entity.busy,
				diag_plane_batch);
			continue;
		}
		group.vehicles.truck += vehicles;
		group.capacity_tons_day.truck += effective_capacity_tons(
			entity.vehicles, entity.health, entity.busy, batch);
	}

	// ---- frota por nacao (hoje: nacional derivada de init_fleets) ----------
	std::vector<std::string> nation_order;
	std::set<std::string> seen;
	for (const std::string& nation : ws.fleet_order) {
		if (seen.insert(nation).second) {
			nation_order.push_back(nation);
		}
	}
	// Rede de seguranca deterministica: qualquer frota fora de `fleet_order`
	// entra em ordem lexicografica (nunca a ordem do unordered_map).
	std::vector<std::string> leftovers;
	for (const auto& row : ws.fleets) {
		if (seen.find(row.first) == seen.end()) {
			leftovers.push_back(row.first);
		}
	}
	std::sort(leftovers.begin(), leftovers.end());
	for (const std::string& nation : leftovers) {
		nation_order.push_back(nation);
	}

	const double truck_batch =
		SimCore::spec(TransportMode::Truck).batch_capacity_tons;
	const double ship_batch =
		SimCore::spec(TransportMode::Ship).batch_capacity_tons;
	const double plane_batch =
		SimCore::spec(TransportMode::Plane).batch_capacity_tons;

	for (const std::string& nation : nation_order) {
		const auto found = ws.fleets.find(nation);
		if (found == ws.fleets.end()) {
			continue;
		}
		const Fleet& fleet = found->second;
		NationFleetDiag row;
		row.nation = nation;
		row.vehicles.truck = std::max(0.0, fleet.trucks);
		row.vehicles.ship = std::max(0.0, fleet.ships);
		row.vehicles.plane = std::max(0.0, fleet.planes);
		row.capacity_tons_day.truck = effective_capacity_tons(fleet.trucks,
			fleet.health[0], fleet.trucks_busy, truck_batch);
		row.capacity_tons_day.ship = effective_capacity_tons(fleet.ships,
			fleet.health[1], fleet.ships_busy, ship_batch);
		row.capacity_tons_day.plane = effective_capacity_tons(fleet.planes,
			fleet.health[2], fleet.planes_busy, plane_batch);
		row.derived = fleet.derived;
		row.total_vehicles = row.vehicles.truck + row.vehicles.ship
			+ row.vehicles.plane;
		row.derived_vehicles = fleet.derived ? row.total_vehicles : 0.0;
		const auto owned = owned_vehicles_by_nation.find(nation);
		row.owned_vehicles = owned == owned_vehicles_by_nation.end()
			? 0.0 : owned->second;
		const auto candidates = candidates_by_nation.find(nation);
		if (candidates != candidates_by_nation.end()) {
			row.candidate_groups = candidates->second;
		}
		out.nations.push_back(std::move(row));
	}

	// ---- lotes do dia por modal e classe de carga --------------------------
	for (const char* mode : {"truck", "ship", "plane"}) {
		out.freight_lots_by_mode_class[mode];
	}
	for (const TradeOrder& order : ws.last_orders) {
		std::string cargo_class = "missing";
		if (order.product >= 0
				&& order.product < static_cast<int>(ws.product_names.size())) {
			const std::string& product =
				ws.product_names[static_cast<std::size_t>(order.product)];
			const auto row = classes.product_class.find(product);
			if (row != classes.product_class.end()) {
				cargo_class = row->second;
			} else if (classes.source != "missing") {
				cargo_class = classes.fallback;
			}
		} else if (classes.source != "missing") {
			cargo_class = classes.fallback;
		}
		// Um lote (pedido) pode ter mais de uma perna do mesmo modal (coleta +
		// entrega no cais): conta o lote UMA vez por modal usado.
		bool used[3] = {false, false, false};
		for (const Leg& leg : order.legs) {
			const int slot = leg.mode == TransportMode::Truck ? 0
				: (leg.mode == TransportMode::Ship ? 1 : 2);
			if (leg.mode == TransportMode::Plane) {
				++out.air_legs_emitted;
			}
			if (!used[slot]) {
				used[slot] = true;
				++out.freight_lots_by_mode_class[mode_key(leg.mode)][cargo_class];
			}
		}
	}
	out.air_status = out.air_legs_emitted > 0 ? "emitted" : "unsupported";

	// ---- frete atual pago a origem (R3b) -----------------------------------
	// Soma exata em ticks de `City::freight_revenue` (Money) e UMA conversao
	// pela porta. Com `rework.external.freight_owner` ON (default do jogo) o
	// `settle_freight` credita a cidade de ORIGEM do embarque; no caminho
	// legado OFF o credito vai ao comprador - o diagnostico le o que o mundo
	// atual faz, sem mudar o destino (o dono real da frota e' o R8.3).
	std::int64_t freight_ticks = 0;
	for (const City& city : ws.cities) {
		freight_ticks += city.freight_revenue.ticks;
	}
	out.freight_paid_to_origin_total =
		port_to_double(Money::from_ticks(freight_ticks));

	return out;
}

} // namespace fleet_diag
} // namespace ogs
