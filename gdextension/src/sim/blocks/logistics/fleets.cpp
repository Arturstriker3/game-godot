// F3.2 (blocos) — sim/blocks/logistics/fleets.cpp: frota nacional (reserva,
// compra, combustível, manutenção mensal), perfil da nação e demanda de rota.
// Movido VERBATIM de `logistics.cpp`; nenhuma regra, ordem ou número mudou.
// Portos em ports.cpp e a fase do dia em arrival.cpp.
#include "logistics_internal.h"

#include "../../sim_core.h"
#include "../../sim_constants.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using ogs::logistics_detail::safe_nonneg;

namespace ogs {
namespace {

struct FleetOwnerPick {
	std::string group_id;
	std::string owner_kind;
	std::string owner_reason;
};

FleetOwnerPick fleet_pick_for_modal(const std::vector<FleetOwnerPick>& picks,
		int modal, const std::string& nation) {
	FleetOwnerPick pick;
	if (picks.empty()) {
		pick.owner_kind = "state";
		pick.owner_reason = "no_existing_group";
		return pick;
	}
	// R8.1: `picks` vem ordenado por preferencia: grupos privados
	// `sector == "transport"` primeiro (ordem por id), depois os demais. Se
	// existe ao menos um grupo transport privado, todos os modais rotacionam
	// SO entre eles; so na ausencia de transport caem nos outros grupos
	// existentes. Sem isso a rotacao pisava em setores novos criados pelo D4b
	// (chemical/electronics) e a preferencia declarada nao se realizava.
	std::size_t preferred = 0;
	while (preferred < picks.size()
			&& picks[preferred].owner_reason == "transport_group") {
		++preferred;
	}
	const std::size_t count = preferred > 0 ? preferred : picks.size();
	return picks[static_cast<std::size_t>(modal) % count];
}

std::string fleet_owner_key(const FleetOwnerPick& pick,
		const std::string& nation) {
	return pick.group_id.empty() ? ("state-" + nation) : pick.group_id;
}

const char* fleet_modal_name(int modal) {
	switch (modal) {
		case 1:
			return "ship";
		case 2:
			return "plane";
		case 0:
		default:
			return "truck";
	}
}

std::string fleet_base_city_id(const WorldState& ws,
		const std::string& nation) {
	// Mesma regra da cidade-sede de `fleet_buy_core`: maior populacao de
	// simulacao; empate pela primeira cidade no indice de `ws.cities`.
	int best = -1;
	double best_population = -1.0;
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		const City& city = ws.cities[index];
		if (city.nation != nation) {
			continue;
		}
		if (best < 0 || city.simulation_population > best_population) {
			best = static_cast<int>(index);
			best_population = city.simulation_population;
		}
	}
	return best >= 0
		? ws.cities[static_cast<std::size_t>(best)].id : std::string();
}

std::vector<FleetOwnerPick> fleet_owner_picks(const WorldState& ws,
		const std::string& nation) {
	// R8.1: donos existentes da nacao, na ordem determinista por id. Ordem de
	// preferencia: grupos privados de transporte (o gancho natural dos bens
	// truck/cargo_ship/cargo_plane), outros privados, depois grupos do Estado
	// existentes (sem inventar empresa). Nacao sem grupo = estatal declarado
	// com motivo (I6), nao se cria empresa fantasma.
	struct Entry {
		int index = 0;
		const Group* group = nullptr;
	};
	std::vector<Entry> buckets[4];
	for (std::size_t index = 0; index < ws.groups.size(); ++index) {
		const Group& group = ws.groups[index];
		if (group.origin_nation != nation) {
			continue;
		}
		int bucket = 3;
		if (!group.state_owned && group.sector == "transport") {
			bucket = 0;
		} else if (!group.state_owned) {
			bucket = 1;
		} else if (group.sector == "transport") {
			bucket = 2;
		}
		buckets[bucket].push_back(
			Entry{static_cast<int>(index), &group});
	}
	const auto by_id = [](const Entry& left, const Entry& right) {
		if (left.group->id != right.group->id) {
			return left.group->id < right.group->id;
		}
		return left.index < right.index;
	};
	for (int bucket = 0; bucket < 4; ++bucket) {
		std::sort(buckets[bucket].begin(), buckets[bucket].end(), by_id);
	}
	std::vector<FleetOwnerPick> picks;
	auto append = [&picks](const Entry& entry, const char* reason) {
		FleetOwnerPick pick;
		pick.group_id = entry.group->id;
		pick.owner_kind = entry.group->state_owned ? "state" : "private";
		pick.owner_reason = reason;
		picks.push_back(std::move(pick));
	};
	for (const Entry& entry : buckets[0]) {
		append(entry, "transport_group");
	}
	for (const Entry& entry : buckets[1]) {
		append(entry, "existing_group");
	}
	for (const Entry& entry : buckets[2]) {
		append(entry, "state_transport_group");
	}
	for (const Entry& entry : buckets[3]) {
		append(entry, "state_group");
	}
	return picks;
}

void fleet_stock_shares(const Fleet& fleet, double diesel[3],
		double jet[3], double parts[3]) {
	for (int modal = 0; modal < 3; ++modal) {
		diesel[modal] = 0.0;
		jet[modal] = 0.0;
		parts[modal] = 0.0;
	}
	// Diesel e' compartilhado por caminhao e navio; o rateio segue a mesma
	// participacao de consumo diario que `init_fleets` usa para o alvo.
	const double truck_diesel =
		safe_nonneg(fleet.trucks) * kFleetFuelPerTruckDay;
	const double ship_diesel =
		safe_nonneg(fleet.ships) * kFleetFuelPerShipDay;
	const double diesel_total = safe_nonneg(fleet.diesel);
	const double diesel_weight = truck_diesel + ship_diesel;
	if (diesel_weight > 1e-12) {
		const double truck_share =
			diesel_total * (truck_diesel / diesel_weight);
		diesel[0] = truck_share;
		diesel[1] = std::max(0.0, diesel_total - truck_share);
	} else {
		diesel[0] = diesel_total;
	}
	// Querosene e' exclusivo do modal aereo.
	jet[2] = safe_nonneg(fleet.jet_fuel);
	// Pecas seguem a participacao de cada modal na necessidade mensal.
	const double weights[3] = {
		safe_nonneg(fleet.trucks) * kFleetPartsPerTruckMonth,
		safe_nonneg(fleet.ships) * kFleetPartsPerShipMonth,
		safe_nonneg(fleet.planes) * kFleetPartsPerPlaneMonth};
	const double parts_total = safe_nonneg(fleet.spare_parts);
	const double parts_weight = weights[0] + weights[1] + weights[2];
	if (parts_weight > 1e-12) {
		parts[0] = parts_total * (weights[0] / parts_weight);
		parts[1] = parts_total * (weights[1] / parts_weight);
		parts[2] = std::max(0.0, parts_total - parts[0] - parts[1]);
	} else {
		parts[0] = parts_total;
	}
}

std::vector<FleetEntity> build_fleet_pools_for_nation(const WorldState& ws,
		const std::string& nation, const Fleet& fleet) {
	std::vector<FleetEntity> out;
	const std::vector<FleetOwnerPick> picks =
		fleet_owner_picks(ws, nation);
	const std::string base_city = fleet_base_city_id(ws, nation);
	double diesel[3];
	double jet[3];
	double parts[3];
	fleet_stock_shares(fleet, diesel, jet, parts);
	const double vehicles[3] = {safe_nonneg(fleet.trucks),
		safe_nonneg(fleet.ships), safe_nonneg(fleet.planes)};
	const double busy[3] = {safe_nonneg(fleet.trucks_busy),
		safe_nonneg(fleet.ships_busy), safe_nonneg(fleet.planes_busy)};
	for (int modal = 0; modal < 3; ++modal) {
		FleetEntity entity;
		const FleetOwnerPick pick = fleet_pick_for_modal(picks, modal, nation);
		const std::string owner_key = fleet_owner_key(pick, nation);
		entity.id = "F-" + owner_key + "-" + std::to_string(modal);
		entity.owner_group_id = pick.group_id;
		entity.owner_kind = pick.owner_kind;
		entity.owner_reason = pick.owner_reason;
		entity.nation = nation;
		entity.base_city = base_city;
		entity.modal = fleet_modal_name(modal);
		entity.cargo_class = "missing";
		entity.vehicles = vehicles[modal];
		entity.health = std::clamp(fleet.health[modal],
			kFleetHealthFloor, 1.0);
		entity.busy = busy[modal];
		entity.diesel = diesel[modal];
		entity.jet_fuel = jet[modal];
		entity.spare_parts = parts[modal];
		out.push_back(std::move(entity));
	}
	return out;
}

std::vector<std::string> fleet_nations_order(const WorldState& ws) {
	std::vector<std::string> order;
	std::set<std::string> seen;
	for (const std::string& nation : ws.fleet_order) {
		if (ws.fleets.find(nation) == ws.fleets.end()) {
			continue;
		}
		if (seen.insert(nation).second) {
			order.push_back(nation);
		}
	}
	std::vector<std::string> leftovers;
	for (const auto& row : ws.fleets) {
		if (seen.find(row.first) == seen.end()) {
			leftovers.push_back(row.first);
		}
	}
	std::sort(leftovers.begin(), leftovers.end());
	order.insert(order.end(), leftovers.begin(), leftovers.end());
	return order;
}

} // namespace

void SimCore::init_fleet_entities() {
	if (!ws_.fleet_entities) {
		ws_.fleet_pools.clear();
		return;
	}
	ws_.fleet_pools.clear();
	for (const std::string& nation : fleet_nations_order(ws_)) {
		const auto found = ws_.fleets.find(nation);
		if (found == ws_.fleets.end()) {
			continue;
		}
		std::vector<FleetEntity> pools =
			build_fleet_pools_for_nation(ws_, nation, found->second);
		ws_.fleet_pools.insert(ws_.fleet_pools.end(),
			std::make_move_iterator(pools.begin()),
			std::make_move_iterator(pools.end()));
	}
}

void SimCore::reassign_fleet_entity_owners() {
	// R8.1 (QA bloqueio 1): `init_fleet_entities` roda em initialize_world
	// antes de `seed_industry`/D4b criar os grupos `sector == "transport"`;
	// sem esta passada os pools nasciam presos aos grupos antigos. Reaplica a
	// MESMA regra determinista de escolha de dono aos pools ja existentes
	// (preserva veiculos, saude, busy e estoques) depois que a industria e os
	// grupos transport existem. No-op com a flag OFF.
	if (!ws_.fleet_entities || ws_.fleet_pools.empty()) {
		return;
	}
	for (const std::string& nation : fleet_nations_order(ws_)) {
		std::size_t start = ws_.fleet_pools.size();
		for (std::size_t index = 0; index < ws_.fleet_pools.size(); ++index) {
			if (ws_.fleet_pools[index].nation == nation) {
				start = index;
				break;
			}
		}
		if (start + 3 > ws_.fleet_pools.size()) {
			continue;
		}
		bool valid = true;
		for (int modal = 0; modal < 3; ++modal) {
			const FleetEntity& entity = ws_.fleet_pools[start + modal];
			if (entity.nation != nation
					|| entity.modal != fleet_modal_name(modal)) {
				valid = false;
				break;
			}
		}
		if (!valid) {
			continue;
		}
		const std::vector<FleetOwnerPick> picks =
			fleet_owner_picks(ws_, nation);
		for (int modal = 0; modal < 3; ++modal) {
			const FleetOwnerPick pick =
				fleet_pick_for_modal(picks, modal, nation);
			FleetEntity& entity = ws_.fleet_pools[start + modal];
			entity.id = "F-" + fleet_owner_key(pick, nation) + "-"
				+ std::to_string(modal);
			entity.owner_group_id = pick.group_id;
			entity.owner_kind = pick.owner_kind;
			entity.owner_reason = pick.owner_reason;
		}
	}
}

void SimCore::sync_fleet_entities() {
	if (!ws_.fleet_entities) {
		return;
	}
	for (const std::string& nation : fleet_nations_order(ws_)) {
		sync_fleet_entities_for_nation(nation);
	}
}

void SimCore::sync_fleet_entities_for_nation(const std::string& nation) {
	if (!ws_.fleet_entities) {
		return;
	}
	const auto found = ws_.fleets.find(nation);
	if (found == ws_.fleets.end()) {
		return;
	}
	std::size_t start = ws_.fleet_pools.size();
	for (std::size_t index = 0; index < ws_.fleet_pools.size(); ++index) {
		if (ws_.fleet_pools[index].nation == nation) {
			start = index;
			break;
		}
	}
	bool valid = start + 3 <= ws_.fleet_pools.size();
	if (valid) {
		for (int modal = 0; modal < 3; ++modal) {
			const FleetEntity& entity = ws_.fleet_pools[start + modal];
			if (entity.nation != nation
					|| entity.modal != fleet_modal_name(modal)) {
				valid = false;
				break;
			}
		}
	}
	if (!valid) {
		init_fleet_entities();
		return;
	}
	const Fleet& fleet = found->second;
	double diesel[3];
	double jet[3];
	double parts[3];
	fleet_stock_shares(fleet, diesel, jet, parts);
	const double vehicles[3] = {safe_nonneg(fleet.trucks),
		safe_nonneg(fleet.ships), safe_nonneg(fleet.planes)};
	const double busy[3] = {safe_nonneg(fleet.trucks_busy),
		safe_nonneg(fleet.ships_busy), safe_nonneg(fleet.planes_busy)};
	for (int modal = 0; modal < 3; ++modal) {
		FleetEntity& entity = ws_.fleet_pools[start + modal];
		entity.vehicles = vehicles[modal];
		entity.health = std::clamp(fleet.health[modal],
			kFleetHealthFloor, 1.0);
		entity.busy = busy[modal];
		entity.diesel = diesel[modal];
		entity.jet_fuel = jet[modal];
		entity.spare_parts = parts[modal];
	}
}

void SimCore::fleet_release(const std::string& nation,
		const TransportDemand& demand) {
	const auto found = ws_.fleets.find(nation);
	if (found == ws_.fleets.end()) {
		return;
	}
	Fleet& fleet = found->second;
	fleet.trucks_busy = std::max(0.0, fleet.trucks_busy - demand.trucks);
	fleet.ships_busy = std::max(0.0, fleet.ships_busy - demand.ships);
	fleet.planes_busy = std::max(0.0, fleet.planes_busy - demand.planes);
	sync_fleet_entities_for_nation(nation);
}

std::size_t SimCore::fleet_iteration_guard() const {
	// Cada lote ocupa ao menos um veiculo (`ceil(tons/batch)` em
	// `route_demand`), logo lotes/dia <= soma dos veiculos das nacoes. Nao e'
	// calibracao: e' o estoque fisico da frota. Mundo antigo sem frota
	// declarada cai no teto historico (rede de seguranca, nao politica).
	double total = 0.0;
	for (const auto& row : ws_.fleets) {
		total += safe_nonneg(row.second.trucks)
			+ safe_nonneg(row.second.ships)
			+ safe_nonneg(row.second.planes);
	}
	if (total < 1.0) {
		return kMaxShipmentsPerDayShared;
	}
	return static_cast<std::size_t>(std::floor(total));
}

double SimCore::nation_sim_population(const std::string& nation) const {
	const auto found = ws_.cities_by_nation.find(nation);
	if (found != ws_.cities_by_nation.end()) {
		double total = 0.0;
		for (const int index : found->second) {
			total += ws_.cities[static_cast<std::size_t>(index)].simulation_population;
		}
		return total;
	}
	double total = 0.0;
	for (const City& city : ws_.cities) {
		if (city.nation == nation) {
			total += city.simulation_population;
		}
	}
	return total;
}
double SimCore::nation_income_index(const std::string& nation) const {
	// PIB PPP per capita já carregado por cidade (external_income_index),
	// ponderado por população: nações ricas têm frota maior por habitante.
	double weighted = 0.0;
	double population = 0.0;
	for (const City& city : ws_.cities) {
		if (city.nation != nation || city.simulation_population <= 0.0) {
			continue;
		}
		weighted += city.external_income_index * city.simulation_population;
		population += city.simulation_population;
	}
	if (population <= 0.0) {
		return 1.0;
	}
	return std::clamp(weighted / population, 0.10, 8.0);
}
bool SimCore::nation_food_secure(const std::string& nation) const {
	const auto found = ws_.cities_by_nation.find(nation);
	if (found == ws_.cities_by_nation.end()) {
		return true;
	}
	double stock_ge = 0.0;
	double need = 0.0;
	for (const int index : found->second) {
		const City& city = ws_.cities[static_cast<std::size_t>(index)];
		// `pop.need` é zerado no reset do dia antes deste tick; a fórmula
		// abaixo é a mesma usada em consume_population.
		need += std::max(0.0, city.simulation_population * kNeedPerCapita);
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (product >= 0 && product < ws_.products && factor > 0.0) {
				stock_ge += std::max(0.0, city.markets[product].stock) * factor;
			}
		}
	}
	if (need <= 1e-9) {
		return true;
	}
	return stock_ge >= need * kFleetFoodSecureDays;
}

void SimCore::init_fleets() {
	ws_.fleet_product_diesel = product_index(std::string("diesel"));
	ws_.fleet_product_jet = product_index(std::string("jet_fuel"));
	ws_.fleet_product_truck = product_index(std::string("truck"));
	ws_.fleet_product_ship = product_index(std::string("cargo_ship"));
	ws_.fleet_product_plane = product_index(std::string("cargo_plane"));
	ws_.fleet_product_parts = product_index(std::string("spare_parts"));
	ws_.fleets.clear();
	ws_.fleet_pools.clear();
	if (ws_.cities.empty()) {
		return;
	}
	// Ordem determinística por primeira aparição da nação (ordem das cidades).
	std::vector<std::string> nations;
	std::unordered_map<std::string, char> seen;
	seen.reserve(ws_.cities.size() * 2);
	for (const City& city : ws_.cities) {
		if (seen.emplace(city.nation, 1).second) {
			nations.push_back(city.nation);
		}
	}
	for (const std::string& nation : nations) {
		const double population = nation_sim_population(nation);
		const double income = nation_income_index(nation);
		const double factor = std::clamp(0.6 + 0.4 * income, 0.6, 2.0);
		Fleet fleet;
		fleet.trucks = std::max(kFleetMinTrucks,
			std::ceil(population * kFleetTrucksPerCapita * factor));
		fleet.ships = std::max(kFleetMinShips,
			std::ceil(population * kFleetShipsPerCapita * factor));
		fleet.planes = std::ceil(population * kFleetPlanesPerCapita * factor);
		fleet.target_trucks = fleet.trucks;
		fleet.target_ships = fleet.ships;
		fleet.target_planes = fleet.planes;
		// F0: reserva por grau. O piso per capita antigo era um único colchão
		// para todos os modais; aqui ele é rateado pela participação de cada
		// grau no consumo diário (nada de constante nova).
		const double diesel_day = fleet.trucks * kFleetFuelPerTruckDay
			+ fleet.ships * kFleetFuelPerShipDay;
		const double jet_day = fleet.planes * kFleetFuelPerPlaneDay;
		const double total_day = diesel_day + jet_day;
		const double diesel_share = total_day > 1e-12 ? diesel_day / total_day : 1.0;
		const double jet_share = total_day > 1e-12 ? jet_day / total_day : 0.0;
		fleet.diesel_target = std::max(diesel_day * kFleetFuelDays,
			population * kFleetFuelPerCapita * diesel_share);
		fleet.jet_target = std::max(jet_day * kFleetFuelDays,
			population * kFleetFuelPerCapita * jet_share);
		fleet.diesel = fleet.diesel_target;
		fleet.jet_fuel = fleet.jet_target;
		fleet.spare_parts = kFleetPartsReserveMonths * (fleet.trucks * kFleetPartsPerTruckMonth
			+ fleet.ships * kFleetPartsPerShipMonth
			+ fleet.planes * kFleetPartsPerPlaneMonth);
		fleet.derived = true;
		ws_.fleets.emplace(nation, fleet);
	}
	ws_.fleet_order = nations;
	if (ws_.fleet_entities) {
		init_fleet_entities();
	}
}

TransportDemand SimCore::route_demand(const City& seller,
		const City& buyer, int seller_port, int buyer_port, double tons) const {
	TransportDemand demand;
	if (tons <= 1e-9) {
		return demand;
	}
	auto add_leg = [&demand, tons](TransportMode mode, double km) {
		if (km <= 1e-6) {
			return;
		}
		const ModeSpec& mode_spec = spec(mode);
		const double vehicles = std::ceil(tons
			/ std::max(1e-9, mode_spec.batch_capacity_tons));
		const double fuel = tons * km * mode_spec.fuel_per_ton_km;
		switch (mode) {
			case TransportMode::Ship:
				demand.diesel += fuel;
				demand.ships += vehicles;
				demand.distance_ship_km += km;
				break;
			case TransportMode::Plane:
				demand.jet_fuel += fuel;
				demand.planes += vehicles;
				break;
			case TransportMode::Truck:
			default:
				demand.diesel += fuel;
				demand.trucks += vehicles;
				demand.distance_truck_km += km;
				break;
		}
	};
	if (seller.landmass == buyer.landmass) {
		add_leg(TransportMode::Truck, distance_km(seller.center, buyer.center));
		return demand;
	}
	if (seller_port < 0 || buyer_port < 0
			|| seller_port >= static_cast<int>(ws_.ports.size())
			|| buyer_port >= static_cast<int>(ws_.ports.size())) {
		return demand;
	}
	const Port& seller_city_port = ws_.ports[static_cast<std::size_t>(seller_port)];
	const Port& buyer_city_port = ws_.ports[static_cast<std::size_t>(buyer_port)];
	add_leg(TransportMode::Truck,
		distance_km(seller.center, seller_city_port.center));
	add_leg(TransportMode::Ship,
		distance_km(seller_city_port.center, buyer_city_port.center));
	add_leg(TransportMode::Truck,
		distance_km(buyer_city_port.center, buyer.center));
	return demand;
}

double SimCore::fleet_capacity_scale(const std::string& nation,
		const TransportDemand& demand, bool& fuel_limited) const {
	fuel_limited = false;
	if (demand.trucks <= 1e-9 && demand.ships <= 1e-9
			&& demand.planes <= 1e-9 && demand.diesel <= 1e-9
			&& demand.jet_fuel <= 1e-9) {
		return 1.0;
	}
	const auto found = ws_.fleets.find(nation);
	if (found == ws_.fleets.end()) {
		// Mundo sem frota declarada (save anterior à F4): não bloqueia.
		return 1.0;
	}
	const Fleet& fleet = found->second;
	double scale = 1.0;
	auto apply = [&scale](double free_units, double need) {
		if (need > 1e-9) {
			scale = std::min(scale, std::max(0.0, free_units) / need);
		}
	};
	// Capacidade efetiva = veículos × saúde − ocupados em trânsito.
	apply(fleet.trucks * fleet.health[0] - fleet.trucks_busy, demand.trucks);
	apply(fleet.ships * fleet.health[1] - fleet.ships_busy, demand.ships);
	apply(fleet.planes * fleet.health[2] - fleet.planes_busy, demand.planes);
	if (demand.diesel > 1e-9) {
		const double diesel_scale = std::max(0.0, fleet.diesel) / demand.diesel;
		if (diesel_scale < scale) {
			scale = diesel_scale;
			fuel_limited = true;
		}
	}
	if (demand.jet_fuel > 1e-9) {
		const double jet_scale = std::max(0.0, fleet.jet_fuel) / demand.jet_fuel;
		if (jet_scale < scale) {
			scale = jet_scale;
			fuel_limited = true;
		}
	}
	return std::clamp(scale, 0.0, 1.0);
}

void SimCore::fleet_reserve(const std::string& nation,
		const TransportDemand& demand) {
	const auto found = ws_.fleets.find(nation);
	if (found == ws_.fleets.end()) {
		return;
	}
	Fleet& fleet = found->second;
	fleet.trucks_busy += demand.trucks;
	fleet.ships_busy += demand.ships;
	fleet.planes_busy += demand.planes;
	fleet.diesel = std::max(0.0, fleet.diesel - demand.diesel);
	fleet.jet_fuel = std::max(0.0, fleet.jet_fuel - demand.jet_fuel);
	fleet.diesel_used_today += demand.diesel;
	fleet.diesel_used_total += demand.diesel;
	fleet.jet_used_today += demand.jet_fuel;
	fleet.jet_used_total += demand.jet_fuel;
	fleet.fuel_used_today += demand.diesel + demand.jet_fuel;
	fleet.fuel_used_total += demand.diesel + demand.jet_fuel;
	sync_fleet_entities_for_nation(nation);
}

double SimCore::fleet_fuel_price(TransportMode mode) const {
	// F0: o custo do trecho usa o grau que o modal queima — avião paga
	// querosene de aviação; caminhão/navio pagam diesel.
	const int product = mode == TransportMode::Plane
		? ws_.fleet_product_jet : ws_.fleet_product_diesel;
	if (product >= 0 && product < ws_.products) {
		return base_price(product);
	}
	// Fallback antes de set_goods (goods.json não carregado): o preço do antigo
	// combustível genérico, mantido só para não inventar valor no bootstrap.
	return 43.5;
}

double SimCore::fleet_buy_core(const std::string& nation, int product_index,
		double amount, double budget_share, double& spent_out,
		double& unfilled_out) {
	spent_out = 0.0;
	unfilled_out = amount;
	const auto fleet_found = ws_.fleets.find(nation);
	if (fleet_found == ws_.fleets.end()) {
		return 0.0;
	}
	const auto cities_found = ws_.cities_by_nation.find(nation);
	if (cities_found == ws_.cities_by_nation.end() || cities_found->second.empty()) {
		return 0.0;
	}
	// Cidade-sede: a maior população de simulação paga a compra do governo.
	int hq = -1;
	double best_population = -1.0;
	for (const int index : cities_found->second) {
		const double population = ws_.cities[static_cast<std::size_t>(index)]
			.simulation_population;
		if (hq < 0 || population > best_population) {
			hq = index;
			best_population = population;
		}
	}
	City& hq_city = ws_.cities[static_cast<std::size_t>(hq)];
	Fleet& fleet = fleet_found->second;
	// O pedido inteiro entra como demanda desejada da sede, mesmo sem estoque:
	// é o sinal que a IA lê para produzir/importar (estado vazio honesto).
	hq_city.markets[product_index].desired += amount;
	// D-091: o pedido da frota é a tentativa efetiva (limitado a
	// `budget_share`); entra na pressão de preço.
	hq_city.markets[product_index].effective += amount;
	// R3a (decisão do dono, §2.5): com `national_layer` ligada, a receita do
	// frete vai ao setor privado da região de origem e o custo operacional da
	// frota (combustível, peças, veículos) sai do MESMO lado privado. A frota
	// é nacional e a sede é a cidade que já pagava; o caixa privado disponível
	// é a soma das cidades da nação (serviços + firmas + claims), cobrado em
	// ordem determinística de cidade. Sem a flag, o caminho antigo (orçamento
	// público) continua bit-idêntico.
	// R3b: com `freight_owner` ligada, a receita do frete tambem esta no lado
	// privado da origem; o custo da frota continua no MESMO bolso (nunca
	// subsidio implicito).
	const bool private_owner = ws_.external_rework.national_layer
		|| ws_.external_rework.freight_owner;
	double private_budget = 0.0;
	if (private_owner) {
		for (const int index : cities_found->second) {
			private_budget += ws_.cities[static_cast<std::size_t>(index)]
				.private_liquidity();
		}
	} else {
		private_budget = std::max(0.0, port_to_double(hq_city.government_budget));
	}
	const double budget = private_budget
		* std::clamp(budget_share, 0.0, 1.0);
	struct Seller {
		int city = 0;
		// Preço na ÂNCORA: os caixas (orçamento do governo) estão em XGS, não
		// na moeda local (plano §5.6). Todas as cidades aqui são da mesma
		// nação, então a conversão preserva a ordem de escolha.
		double price = 0.0;
		double stock = 0.0;
	};
	std::vector<Seller> sellers;
	sellers.reserve(cities_found->second.size());
	for (const int index : cities_found->second) {
		const City& city = ws_.cities[static_cast<std::size_t>(index)];
		const Market& market = city.markets[product_index];
			if (market.stock > 1e-9 && market.price > 0.0) {
				sellers.push_back({index, market.price
					* competitiveness(city.nation), market.stock});
			}
	}
	std::stable_sort(sellers.begin(), sellers.end(),
		[](const Seller& left, const Seller& right) {
			if (left.price != right.price) {
				return left.price < right.price;
			}
			return left.city < right.city;
		});
	double remaining = amount;
	double spent = 0.0;
	for (const Seller& seller_entry : sellers) {
		if (remaining <= 1e-9 || spent >= budget - 1e-9) {
			break;
		}
		City& seller = ws_.cities[static_cast<std::size_t>(seller_entry.city)];
		Market& market = seller.markets[product_index];
		double quantity = std::min(remaining, market.stock);
		if (quantity * seller_entry.price > budget - spent) {
			quantity = (budget - spent) / seller_entry.price;
		}
		if (quantity <= 1e-9) {
			continue;
		}
		const double cost = quantity * seller_entry.price;
		// B8: a compra da frota (combustivel, pecas e veiculos) passa UMA vez
		// pela porta de ticks, presa ao caixa/liquidez do pagador (floor,
		// nunca round-up alem do que existe). O vendedor recebe o MESMO Money
		// e a quantidade acompanha o efetivo (bens == dinheiro).
		const Money request = port_to_money_bounded(cost, budget - spent);
		if (request.ticks <= 0) {
			continue;
		}
		Money paid_money = Money{};
		if (private_owner) {
			// `private_pay` debita serviços e depois firmas (com saque de
			// claim) e devolve o efetivo em unidades; a porta quantiza esse
			// efetivo UMA vez (tolerancia maxima de 1 tick).
			double remaining_cost = port_to_double(request);
			for (const int index : cities_found->second) {
				if (remaining_cost <= 1e-9) {
					break;
				}
				remaining_cost -= ws_.cities[static_cast<std::size_t>(index)]
					.private_pay(remaining_cost, City::kR1TradeDomestic);
			}
			paid_money = port_to_money(std::max(0.0,
				port_to_double(request) - remaining_cost));
			if (paid_money.ticks > request.ticks) {
				paid_money = request;
			}
		} else {
			// Contador municipal: a porta devolve o efetivo ja' em ticks.
			paid_money = treasury::take_budget_money(hq_city, request);
		}
		if (paid_money.ticks <= 0) {
			continue;
		}
		const double paid = port_to_double(paid_money);
		if (paid_money.ticks < request.ticks) {
			quantity = paid / seller_entry.price;
		}
		seller.firm_receive(paid);
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		seller.revenue_by_product[product_index] += paid_money;
		spent += paid;
		remaining -= quantity;
	}
	const double bought = amount - remaining;
	if (product_index == ws_.fleet_product_diesel) {
		fleet.diesel += bought;
		fleet.diesel_bought_total += bought;
		fleet.fuel_bought_total += bought;
	} else if (product_index == ws_.fleet_product_jet) {
		fleet.jet_fuel += bought;
		fleet.jet_bought_total += bought;
		fleet.fuel_bought_total += bought;
	} else if (product_index == ws_.fleet_product_parts) {
		fleet.spare_parts += bought;
	} else if (product_index == ws_.fleet_product_truck) {
		fleet.trucks += bought;
		fleet.vehicles_bought_total += bought;
		fleet.vehicles_bought_domestic_total += bought;
	} else if (product_index == ws_.fleet_product_ship) {
		fleet.ships += bought;
		fleet.vehicles_bought_total += bought;
		fleet.vehicles_bought_domestic_total += bought;
	} else if (product_index == ws_.fleet_product_plane) {
		fleet.planes += bought;
		fleet.vehicles_bought_total += bought;
		fleet.vehicles_bought_domestic_total += bought;
	}
	spent_out = spent;
	unfilled_out = remaining;
	sync_fleet_entities_for_nation(nation);
	return bought;
}

double SimCore::fleet_vehicle_anchor_price(const std::string& nation,
		int modal) const {
	// R8.4 etapa 1: mesmo preco-ancora da compra R8.3 - menor
	// `market.price * competitiveness` entre as cidades vendedoras da nacao
	// com estoque real do bem do modal. Sem vendedor nao se inventa preco (I6).
	int product_index = -1;
	if (modal == 0) {
		product_index = ws_.fleet_product_truck;
	} else if (modal == 1) {
		product_index = ws_.fleet_product_ship;
	} else if (modal == 2) {
		product_index = ws_.fleet_product_plane;
	}
	if (product_index < 0 || product_index >= ws_.products) {
		return 0.0;
	}
	double best = 0.0;
	bool found = false;
	const auto cities_found = ws_.cities_by_nation.find(nation);
	if (cities_found != ws_.cities_by_nation.end()) {
		for (const int ci : cities_found->second) {
			const City& city = ws_.cities[static_cast<std::size_t>(ci)];
			const Market& market = city.markets[product_index];
			if (market.stock <= 1e-9 || market.price <= 0.0) {
				continue;
			}
			const double anchor = market.price * competitiveness(city.nation);
			if (!found || anchor < best) {
				best = anchor;
				found = true;
			}
		}
	} else {
		for (const City& city : ws_.cities) {
			if (city.nation != nation) {
				continue;
			}
			const Market& market = city.markets[product_index];
			if (market.stock <= 1e-9 || market.price <= 0.0) {
				continue;
			}
			const double anchor = market.price * competitiveness(city.nation);
			if (!found || anchor < best) {
				best = anchor;
				found = true;
			}
		}
	}
	return found ? best : 0.0;
}

std::unordered_map<std::string, double>
SimCore::fleet_capex_reserve_targets_by_group() const {
	// R8.4 iteracao 2: ALVO diario da reserva por grupo dono = baixas do mes
	// anterior x preco-ancora por modal (rolling). No 1o mes (dia <= 30) usa
	// as baixas do mes corrente ate aqui ou, antes do atrito mensal, a
	// estimativa pelo wear declarada (`veiculos * kFleetAttritionMonth`).
	// Sem vendedor/estoque para o preco-ancora o alvo e' 0 (I6). Nao move
	// dinheiro nem altera estado; determinista pela ordem dos pools.
	std::unordered_map<std::string, double> targets;
	if (!ws_.fleet_acquisition || !ws_.fleet_entities
			|| ws_.fleet_pools.empty()) {
		return targets;
	}
	for (const FleetEntity& pool : ws_.fleet_pools) {
		if (pool.owner_group_id.empty()) {
			continue;
		}
		int modal = -1;
		if (pool.modal == "truck") {
			modal = 0;
		} else if (pool.modal == "ship") {
			modal = 1;
		} else if (pool.modal == "plane") {
			modal = 2;
		}
		if (modal < 0) {
			continue;
		}
		double baixas = 0.0;
		if (ws_.day <= 30) {
			const double current = std::max(0.0, pool.month_baixas);
			baixas = current > 1e-12
				? current
				: std::max(0.0, pool.vehicles) * kFleetAttritionMonth;
		} else {
			baixas = std::max(0.0, pool.prev_month_baixas);
		}
		if (baixas <= 1e-12) {
			continue;
		}
		const double anchor = fleet_vehicle_anchor_price(pool.nation, modal);
		if (anchor <= 0.0) {
			continue;
		}
		targets[pool.owner_group_id] += baixas * anchor;
	}
	return targets;
}

void SimCore::fleet_capex_reserve_advance_month() {
	// R8.4 iteracao 2: na virada do mes (dia multiplo de 30 + 1) o mes
	// corrente vira "mes anterior" e o contador corrente zera. So' leitura/
	// escrita de contadores fisicos; nenhum fluxo de dinheiro.
	if (!ws_.fleet_acquisition || !ws_.fleet_entities) {
		return;
	}
	for (FleetEntity& pool : ws_.fleet_pools) {
		pool.prev_month_baixas = std::max(0.0, pool.month_baixas);
		pool.month_baixas = 0.0;
	}
}

void SimCore::fleet_acquisition_step() {
	// R8.3 etapa 1 (rework.fleet_acquisition): aquisicao a vista de veiculos
	// pelo grupo dono do pool. Deterministico: pools processados por id; dentro
	// do pool, vendedores da nacao por preco-ancora e indice da cidade (mesma
	// ordem de `fleet_buy_core`). O veiculo tem de existir no estoque do
	// vendedor; o pagamento sai do caixa do grupo (`pay_cash_money`) e entra
	// no vendedor pelo MESMO `Money` (soma-zero exata em ticks). A baixa
	// (atrito/health) continua pela mecanica mensal da frota legada e espelha
	// no pool via `sync_fleet_entities` (sem fluxo de dinheiro).
	if (!ws_.fleet_acquisition || !ws_.fleet_entities
			|| ws_.fleet_pools.empty()) {
		return;
	}
	std::vector<std::size_t> order;
	order.reserve(ws_.fleet_pools.size());
	for (std::size_t index = 0; index < ws_.fleet_pools.size(); ++index) {
		order.push_back(index);
	}
	std::sort(order.begin(), order.end(),
		[this](std::size_t left, std::size_t right) {
			const FleetEntity& a = ws_.fleet_pools[left];
			const FleetEntity& b = ws_.fleet_pools[right];
			if (a.id != b.id) {
				return a.id < b.id;
			}
			return left < right;
		});
	const auto group_index_for = [this](const std::string& id) -> int {
		if (id.empty()) {
			return -1;
		}
		int index = group_index(id);
		if (index >= 0 && index < static_cast<int>(ws_.groups.size())
				&& ws_.groups[static_cast<std::size_t>(index)].id == id) {
			return index;
		}
		for (std::size_t i = 0; i < ws_.groups.size(); ++i) {
			if (ws_.groups[i].id == id) {
				return static_cast<int>(i);
			}
		}
		return -1;
	};
	const auto city_index_for = [this](const std::string& id) -> int {
		if (id.empty()) {
			return -1;
		}
		const auto found = ws_.city_lookup.find(id);
		if (found != ws_.city_lookup.end() && found->second >= 0
				&& found->second < static_cast<int>(ws_.cities.size())
				&& ws_.cities[static_cast<std::size_t>(found->second)].id
					== id) {
			return found->second;
		}
		for (std::size_t i = 0; i < ws_.cities.size(); ++i) {
			if (ws_.cities[i].id == id) {
				return static_cast<int>(i);
			}
		}
		return -1;
	};
	struct Seller {
		int city = 0;
		double price = 0.0;
		double stock = 0.0;
	};
	// R8.5 iteracao 3 (rework.fleet_replacement_signal): quando o mercado
	// domestico nao tem veiculo suficiente, a compra do pool sobe para a
	// camada MUNDIAL pelo MESMO canal B2B (`build_offer_ladder` +
	// `settle_shipment` com o frete do ModeSpec/`settle_freight`; mesmo
	// `Money` nas duas pontas). Estruturas derivadas uma vez por dia e so'
	// quando algum pool precisa cruzar a fronteira (OFF = nem aloca).
	const bool fleet_world_channel =
		ws_.fleet_replacement_signal && b2b_on();
	bool fleet_world_ready = false;
	std::vector<double> fleet_world_city_demand;
	std::vector<int> fleet_world_city_port;
	std::vector<double> fleet_world_city_to_port_dist;
	std::vector<int> fleet_world_sellers[3];
	bool fleet_world_sellers_ready[3] = {false, false, false};
	const auto ensure_fleet_world = [&]() {
		if (fleet_world_ready) {
			return;
		}
		fleet_world_ready = true;
		// Mesma entrada das camadas nacional/mundial (`city_input_demand`):
		// o ladder desconta a necessidade local do vendedor (para veiculos o
		// valor e' zero, mas a chamada e' a do canal existente).
		fleet_world_city_demand = city_input_demand();
		const std::size_t city_count = ws_.cities.size();
		fleet_world_city_port.assign(city_count, -1);
		fleet_world_city_to_port_dist.assign(city_count, 0.0);
		if (ws_.ports.empty()) {
			return;
		}
		std::unordered_map<std::string, std::vector<int>> ports_by_region;
		ports_by_region.reserve(ws_.ports.size() * 2);
		for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
			const Port& port = ws_.ports[pi];
			ports_by_region[port.nation + '\n' + port.landmass]
				.push_back(static_cast<int>(pi));
		}
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const City& city = ws_.cities[ci];
			const auto found = ports_by_region.find(
				city.nation + '\n' + city.landmass);
			if (found == ports_by_region.end()) {
				continue;
			}
			int best_port = -1;
			double best_distance = 0.0;
			for (const int pi : found->second) {
				const double distance = distance_km(city.center,
					ws_.ports[static_cast<std::size_t>(pi)].center);
				if (best_port < 0 || distance < best_distance) {
					best_port = pi;
					best_distance = distance;
				}
			}
			fleet_world_city_port[ci] = best_port;
			fleet_world_city_to_port_dist[ci] = best_distance;
		}
	};
	for (const std::size_t pool_index : order) {
		FleetEntity& pool = ws_.fleet_pools[pool_index];
		int modal = -1;
		if (pool.modal == "truck") {
			modal = 0;
		} else if (pool.modal == "ship") {
			modal = 1;
		} else if (pool.modal == "plane") {
			modal = 2;
		} else {
			continue;
		}
		const auto fleet_found = ws_.fleets.find(pool.nation);
		if (fleet_found == ws_.fleets.end()) {
			continue;
		}
		Fleet& fleet = fleet_found->second;
		int product_index = -1;
		if (modal == 0) {
			product_index = ws_.fleet_product_truck;
		} else if (modal == 1) {
			product_index = ws_.fleet_product_ship;
		} else {
			product_index = ws_.fleet_product_plane;
		}
		if (product_index < 0 || product_index >= ws_.products) {
			continue;
		}
		const int group_index = group_index_for(pool.owner_group_id);
		if (group_index < 0) {
			continue;  // I6: sem grupo dono existente nao se cria fantasma
		}
		Group& group = ws_.groups[static_cast<std::size_t>(group_index)];
		const double spendable = std::max(0.0, group.spendable_cash());
		if (spendable <= 1e-9) {
			continue;  // recusa sem caixa: nenhum estado muda
		}
		if (!nation_food_secure(pool.nation)) {
			continue;  // I9: comida primeiro
		}
		// Alvo legado do modal (mesma formula de `phase_fleet`), comparado
		// com a CAPACIDADE efetiva do pool (`veiculos * health`).
		const double urgency = fleet.queue_today > 1e-9 ? 1.5 : 1.0;
		double base_target = 0.0;
		if (modal == 0) {
			const double base = fleet.target_trucks > 0.0
				? fleet.target_trucks : fleet.trucks;
			base_target = base * urgency
				+ fleet.queue_today / (25.0 * 10.0);
		} else if (modal == 1) {
			const double base = fleet.target_ships > 0.0
				? fleet.target_ships : fleet.ships;
			base_target = base * urgency
				+ fleet.queue_today / (2000.0 * 10.0);
		} else {
			const double base = fleet.target_planes > 0.0
				? fleet.target_planes : fleet.planes;
			base_target = base * urgency;
		}
		const double health = std::clamp(pool.health,
			kFleetHealthFloor, 1.0);
		const double effective = std::max(0.0, pool.vehicles) * health;
		if (effective + 1e-9 >= base_target) {
			continue;
		}
		const double deficit = base_target - effective;
		// Limites por dia: fracao `kFleetBudgetShare` do caixa disponivel do
		// grupo e teto `kFleetAcquisitionMaxVehiclesPerDay` por pool.
		const Money budget_cap = port_to_money_floor(
			spendable * std::clamp(kFleetBudgetShare, 0.0, 1.0));
		if (budget_cap.ticks <= 0) {
			continue;
		}
		double remaining_budget = port_to_double(budget_cap);
		double remaining_qty = std::min(deficit,
			kFleetAcquisitionMaxVehiclesPerDay);
		if (remaining_qty <= 1e-9) {
			continue;
		}
		// Sinal de demanda na cidade-base (mesmo papel de `fleet_buy_core`:
		// estado vazio honesto, o pedido entra como desejo/efetivo mesmo sem
		// estoque; nao move dinheiro).
		const int base_index = city_index_for(pool.base_city);
		if (base_index >= 0) {
			Market& base_market =
				ws_.cities[static_cast<std::size_t>(base_index)]
					.markets[product_index];
			base_market.desired += deficit;
			base_market.effective += deficit;
		}
		// Vendedores: cidades da nacao do pool com estoque real do bem.
		std::vector<int> city_indices;
		const auto cities_found = ws_.cities_by_nation.find(pool.nation);
		if (cities_found != ws_.cities_by_nation.end()) {
			city_indices = cities_found->second;
		} else {
			for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
				if (ws_.cities[ci].nation == pool.nation) {
					city_indices.push_back(static_cast<int>(ci));
				}
			}
		}
		std::vector<Seller> sellers;
		sellers.reserve(city_indices.size());
		for (const int ci : city_indices) {
			const City& city = ws_.cities[static_cast<std::size_t>(ci)];
			const Market& market = city.markets[product_index];
			if (market.stock > 1e-9 && market.price > 0.0) {
				sellers.push_back({ci, market.price
					* competitiveness(city.nation), market.stock});
			}
		}
		std::stable_sort(sellers.begin(), sellers.end(),
			[](const Seller& left, const Seller& right) {
				if (left.price != right.price) {
					return left.price < right.price;
				}
				return left.city < right.city;
			});
		Money spent{};
		double bought = 0.0;
		for (const Seller& seller_entry : sellers) {
			if (remaining_qty <= 1e-9 || remaining_budget <= 1e-9) {
				break;
			}
			City& seller =
				ws_.cities[static_cast<std::size_t>(seller_entry.city)];
			Market& market = seller.markets[product_index];
			double quantity = std::min(remaining_qty, market.stock);
			if (quantity * seller_entry.price > remaining_budget) {
				quantity = remaining_budget / seller_entry.price;
			}
			if (quantity <= 1e-9) {
				continue;
			}
			const Money request = port_to_money_bounded(
				quantity * seller_entry.price, remaining_budget);
			if (request.ticks <= 0) {
				continue;
			}
			const Money paid = group.pay_cash_money(request);
			if (paid.ticks <= 0) {
				break;
			}
			// R8.4 etapa 1: gasta DA RESERVA primeiro (designacao dentro do
			// mesmo caixa; a porta da compra ja' debitou o mesmo Money).
			if (group.fleet_capex_reserve.ticks > 0) {
				const Money from_reserve = std::min(
					paid, group.fleet_capex_reserve);
				if (from_reserve.ticks > 0) {
					group.fleet_capex_reserve -= from_reserve;
				}
			}
			const double paid_units = port_to_double(paid);
			if (paid.ticks < request.ticks) {
				quantity = paid_units / seller_entry.price;
			}
			if (quantity <= 1e-9) {
				break;
			}
			seller.firm_receive_money(paid);
			market.stock -= quantity;
			market.demand += quantity;
			market.sold += quantity;
			seller.revenue_by_product[product_index] += paid;
			spent += paid;
			bought += quantity;
			remaining_qty -= quantity;
			remaining_budget = std::max(0.0,
				remaining_budget - paid_units);
		}
		if (bought > 0.0 && spent.ticks > 0) {
			pool.vehicles += bought;
			if (modal == 0) {
				fleet.trucks += bought;
			} else if (modal == 1) {
				fleet.ships += bought;
			} else {
				fleet.planes += bought;
			}
			fleet.vehicles_bought_total += bought;
			fleet.vehicles_bought_domestic_total += bought;
			group.fleet_capex_total += spent;
			fleet.capex_total += spent;
		}
		// R8.5 iteracao 3: o mercado domestico nao cobriu o pedido restante
		// -> camada MUNDIAL pelo mesmo canal B2B. Limites diarios (10% do
		// caixa disponivel e 4 veiculos/pool) compartilhados com a compra
		// domestica (`remaining_qty`/`remaining_budget`).
		if (!fleet_world_channel || remaining_qty <= 1e-9
				|| remaining_budget <= 1e-9 || base_index < 0
				|| base_index >= static_cast<int>(ws_.cities.size())) {
			continue;
		}
		ensure_fleet_world();
		if (!fleet_world_sellers_ready[modal]) {
			fleet_world_sellers_ready[modal] = true;
			std::vector<int>& sellers_for_modal =
				fleet_world_sellers[modal];
			for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
				const Market& market =
					ws_.cities[ci].markets[product_index];
				if (market.stock > 1e-9 && market.price > 0.0) {
					sellers_for_modal.push_back(static_cast<int>(ci));
				}
			}
		}
		OfferLadderParams fleet_ladder;
		fleet_ladder.price_source = OfferPriceSource::Market;
		fleet_ladder.scope = OfferScope::CrossNation;
		fleet_ladder.apply_tariff = false;
		fleet_ladder.supplier_bonus = false;
		std::vector<ArbOffer> offers;
		build_offer_ladder(product_index, base_index,
			fleet_world_city_demand, fleet_world_city_port,
			fleet_world_city_to_port_dist,
			fleet_world_sellers[modal], fleet_ladder, offers);
		// Ordem determinista pedida: menor preco+frete (`delivered`), empate
		// pelo id da cidade vendedora (e indice como desempate final).
		std::stable_sort(offers.begin(), offers.end(),
			[this](const ArbOffer& left, const ArbOffer& right) {
				if (left.delivered != right.delivered) {
					return left.delivered < right.delivered;
				}
				const std::string& left_id = ws_.cities[
					static_cast<std::size_t>(left.seller_index)].id;
				const std::string& right_id = ws_.cities[
					static_cast<std::size_t>(right.seller_index)].id;
				if (left_id != right_id) {
					return left_id < right_id;
				}
				return left.seller_index < right.seller_index;
			});
		// Mesmo ShipmentParams da camada mundial B2B (`b2b.cpp`): caixa
		// privado (`FirmOnly`), sem teto por habitante, frete unitario do
		// ModeSpec liquidado em `settle_freight` (R8.2: dono da frota) e
		// custo das legs no pedido.
		ShipmentParams fleet_ship;
		fleet_ship.check_capacity = false;
		fleet_ship.cap_by_payable = true;
		fleet_ship.payment = ShipmentPaymentMode::FirmOnly;
		fleet_ship.reconcile_to_paid = false;
		fleet_ship.freight_from_unit = true;
		fleet_ship.freight_channel = ShipmentFreightChannel::SettleFreight;
		fleet_ship.order_freight_from_legs = true;
		fleet_ship.respect_food_reserve = port_budget_on();
		City& buyer_city =
			ws_.cities[static_cast<std::size_t>(base_index)];
		const std::size_t fleet_n_products = static_cast<std::size_t>(
			std::max(0, ws_.products));
		const auto buyer_firm_pool = [&buyer_city]() -> Money {
			return buyer_city.unified_cash
				? buyer_city.firm_sub : buyer_city.firm_cash;
		};
		for (const ArbOffer& offer : offers) {
			if (remaining_qty <= 1e-9 || remaining_budget <= 1e-9) {
				break;
			}
			City& seller = ws_.cities[
				static_cast<std::size_t>(offer.seller_index)];
			const std::size_t seller_offset =
				static_cast<std::size_t>(offer.seller_index)
					* fleet_n_products
				+ static_cast<std::size_t>(product_index);
			const double reserved = seller_offset
					< fleet_world_city_demand.size()
				? std::max(0.0,
					fleet_world_city_demand[seller_offset]) : 0.0;
			const double sellable = std::max(0.0,
				seller.markets[product_index].stock - reserved);
			if (sellable <= 1e-9) {
				continue;
			}
			double quantity = std::min(remaining_qty, sellable);
			if (offer.delivered > 0.0
					&& quantity * offer.delivered > remaining_budget) {
				quantity = remaining_budget / offer.delivered;
			}
			if (quantity <= 1e-9) {
				continue;
			}
			const Money request = port_to_money_bounded(
				quantity * offer.delivered, remaining_budget);
			if (request.ticks <= 0) {
				continue;
			}
			const Money paid = group.pay_cash_money(request);
			if (paid.ticks <= 0) {
				break;
			}
			if (paid.ticks < request.ticks) {
				quantity = port_to_double(paid) / offer.delivered;
			}
			if (quantity <= 1e-9) {
				group.cash += paid;  // nada comprado: devolve integral
				break;
			}
			// MESMA porta de pagamento do B2B: o grupo adianta o CIF no caixa
			// de firmas do comprador e `settle_shipment` (FirmOnly) debita o
			// MESMO `Money`, credita o vendedor e o frete (R8.2).
			buyer_city.firm_receive_money(paid);
			const Money buyer_pool_before = buyer_firm_pool();
			const ArbShipmentResult settled = settle_shipment(
				product_index, base_index, offer.seller_index, offer,
				quantity,
				fleet_world_city_port[
					static_cast<std::size_t>(offer.seller_index)],
				fleet_world_city_port[
					static_cast<std::size_t>(base_index)],
				fleet_ship);
			const Money buyer_pool_after = buyer_firm_pool();
			const Money charged = buyer_pool_before.ticks
					> buyer_pool_after.ticks
				? Money{buyer_pool_before.ticks
					- buyer_pool_after.ticks} : Money{};
			// Estorno do adiantamento nao consumido (o `settle` pode liquidar
			// menos por cais/frota): volta ao MESMO caixa do grupo, soma-zero.
			Money refunded{};
			const Money refund = paid - charged;
			if (refund.ticks > 0) {
				const Money before_refund = buyer_firm_pool();
				buyer_city.trade_firm_pay(true, port_to_double(refund),
					City::kR1ImportsAbroad);
				const Money after_refund = buyer_firm_pool();
				refunded = before_refund.ticks > after_refund.ticks
					? Money{before_refund.ticks - after_refund.ticks}
					: Money{};
				if (refunded.ticks > 0) {
					group.cash += refunded;
				}
			}
			const Money net = paid - refunded;
			if (!settled.settled) {
				continue;  // recusa: o estorno devolveu o adiantamento
			}
			if (net.ticks <= 0) {
				continue;
			}
			// O veiculo viaja no embarque legado (in_transit -> phase_arrival)
			// e a chegada o entrega ao pool (nao ao mercado).
			if (!ws_.in_transit.empty()) {
				ws_.in_transit.back().fleet_pool_id = pool.id;
			}
			if (group.fleet_capex_reserve.ticks > 0) {
				const Money from_reserve =
					std::min(net, group.fleet_capex_reserve);
				if (from_reserve.ticks > 0) {
					group.fleet_capex_reserve -= from_reserve;
				}
			}
			group.fleet_capex_total += net;
			fleet.capex_total += net;
			remaining_qty -= settled.amount;
			remaining_budget = std::max(0.0,
				remaining_budget - port_to_double(net));
		}
	}
}
} // namespace ogs
