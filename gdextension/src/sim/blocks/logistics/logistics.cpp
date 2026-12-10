// Módulo de domínio: logística — chegada, frota, portos e demanda de rota
// (S8 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace {
// Segurança numérica: nada de NaN/Inf no estado nem nos outputs.
inline double safe_nonneg(double v) {
	return std::isfinite(v) ? std::max(0.0, v) : 0.0;
}
} // namespace

namespace ogs {
void SimCore::tick_port_expansion() {
	for (Port& port : ws_.ports) {
		if (port.pending_capacity_t_per_day <= 1e-9) {
			continue;
		}
		if (port.pending_days > 0) {
			--port.pending_days;
		}
		if (port.pending_days <= 0) {
			port.capacity_t_per_day += port.pending_capacity_t_per_day;
			port.pending_capacity_t_per_day = 0.0;
		}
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
}
const Port* SimCore::nearest_port(const std::string& nation,
		const std::string& landmass, const MapPoint& from) const {
	// Porto mais próximo da mesma nação e da mesma massa de terra. Dinâmico:
	// adicionar um porto em ports.json já o torna disponível para o roteamento.
	const Port* best = nullptr;
	double best_distance = 0.0;
	for (const Port& port : ws_.ports) {
		if (port.nation != nation || port.landmass != landmass) {
			continue;
		}
		const double distance = distance_km(from, port.center);
		if (best == nullptr || distance < best_distance) {
			best = &port;
			best_distance = distance;
		}
	}
	return best;
}
Port* SimCore::find_port(const std::string& id) {
	for (Port& port : ws_.ports) {
		if (port.id == id) {
			return &port;
		}
	}
	return nullptr;
}
int SimCore::city_index_near(const std::string& nation,
		const std::string& landmass, const MapPoint& from) const {
	int best = -1;
	double best_distance = 0.0;
	for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
		const City& city = ws_.cities[index];
		if (city.nation != nation || city.landmass != landmass) {
			continue;
		}
		const double distance = distance_km(from, city.center);
		if (best < 0 || distance < best_distance) {
			best = static_cast<int>(index);
			best_distance = distance;
		}
	}
	return best;
}
void SimCore::init_port_capacities() {
	// Capacidade de nível 1 pela população de simulação da cidade-sede. Sem
	// `port_of` válido (mundo sem dono declarado para o cais), usa a cidade da
	// nação/massa mais próxima do cais; sem nenhuma, o piso de referência.
	for (Port& port : ws_.ports) {
		// ESCALA §17.13/B1: porto semeado do arquivo real ja' traz K_p(0).
		// A capacidade e' do dado (inclusive 0 declarado para `no_data`) e nao
		// pode ser sobrescrita pela formula de populacao. A cidade-sede vazia
		// ainda e' resolvida pelo fallback, so' para status/roteamento.
		if (port.data_capacity) {
			if (port.host_city.empty()) {
				const int near = city_index_near(port.nation, port.landmass,
					port.center);
				if (near >= 0) {
					port.host_city =
						ws_.cities[static_cast<std::size_t>(near)].id;
				}
			}
			port.used_today_t = 0.0;
			port.queue_t = 0.0;
			port.delay_hours = 0.0;
			port.demurrage = 0.0;
			port.pending_capacity_t_per_day = 0.0;
			port.pending_days = 0;
			continue;
		}
		double population = 0.0;
		const City* host = port.host_city.empty()
			? nullptr : find_city(port.host_city);
		if (host != nullptr) {
			population = host->simulation_population;
		} else {
			const int near = city_index_near(port.nation, port.landmass, port.center);
			if (near >= 0) {
				port.host_city = ws_.cities[static_cast<std::size_t>(near)].id;
				population =
					ws_.cities[static_cast<std::size_t>(near)].simulation_population;
			}
		}
		port.base_capacity_t_per_day = std::clamp(
			kPortBaseTons + kPortTonsPerCapita * safe_nonneg(population),
			kPortBaseTons, kPortMaxTons);
		port.capacity_t_per_day = port.base_capacity_t_per_day;
		port.used_today_t = 0.0;
		port.queue_t = 0.0;
		port.delay_hours = 0.0;
		port.demurrage = 0.0;
		port.pending_capacity_t_per_day = 0.0;
		port.pending_days = 0;
	}
}
void SimCore::reset_port_usage() {
	for (Port& port : ws_.ports) {
		port.used_today_t = 0.0;
		port.queue_t = 0.0;
		port.delay_hours = 0.0;
		port.demurrage = 0.0;
	}
}
double SimCore::port_charge(Port& port, double tons, double& demurrage_out) {
	const double load = safe_nonneg(tons);
	const double capacity = std::max(1.0, port.capacity_t_per_day);
	const double overflow = std::max(0.0, port.used_today_t + load - capacity);
	// Fila medida em dias de capacidade: 1.000 t acima de um cais de 1.000 t/dia
	// custa um dia de atraso; um excesso pequeno atrasa só uma fração do dia.
	const double delay_days = overflow / capacity;
	const double demurrage = overflow * delay_days * kPortDemurragePerTonDay;
	port.used_today_t += load;
	port.queue_t = std::max(port.queue_t, overflow);
	port.delay_hours += delay_days * kHoursPerDay;
	port.demurrage += demurrage;
	demurrage_out += demurrage;
	return delay_days;
}
// ---------------------------------------------------------------------------
// ESCALA §17.13/B2: teto de embarques derivado dos portos.
//
// O recurso escasso deixa de ser "1024 embarques" e passa a ser tonelada/dia
// de cais POR PORTO. Cada tonelada maritima ocupa DOIS cais (origem e
// destino); a admissao encolhe o lote ate `min(resto_vendedor, resto_comprador)`
// (a mesma mecanica do `fleet_capacity_scale`, nunca rejeicao em bloco). A
// comida reserva tonelada por cais ANTES das camadas nacional/mundial.
// Tudo atras de `rework.external.port_budget`; OFF nao executa nenhum destes
// caminhos (bit a bit o de hoje).
// ---------------------------------------------------------------------------
bool SimCore::port_budget_on() const {
	return ws_.external_rework.port_budget;
}

void SimCore::ensure_port_budget_day() {
	if (!port_budget_on()) {
		return;
	}
	if (port_budget_day_ == ws_.day) {
		return;
	}
	// Primeiro uso do dia (a camada nacional roda antes da comida): zera uso e
	// publica o bloqueio do dia. A comida NAO zera de novo (senao apagaria o
	// consumo das camadas que rodaram antes dela).
	port_budget_day_ = ws_.day;
	reset_port_usage();
	port_blocked_by_nation_.clear();
	port_food_reserve_.clear();
	port_food_reserve_day_ = -1;
}

double SimCore::port_remaining_tons(int port_index,
		bool subtract_reserve) const {
	if (port_index < 0
			|| static_cast<std::size_t>(port_index) >= ws_.ports.size()) {
		return 0.0;
	}
	const std::size_t index = static_cast<std::size_t>(port_index);
	const Port& port = ws_.ports[index];
	double rest = std::max(0.0,
		safe_nonneg(port.capacity_t_per_day) - safe_nonneg(port.used_today_t));
	if (subtract_reserve && port_food_reserve_.size() == ws_.ports.size()) {
		rest = std::max(0.0, rest - safe_nonneg(port_food_reserve_[index]));
	}
	return rest;
}

double SimCore::port_budget_limit(int seller_port, int buyer_port,
		const std::string& seller_nation, const std::string& buyer_nation,
		bool subtract_reserve, double tons) {
	if (!port_budget_on() || tons <= 1e-9) {
		return tons;
	}
	double limit = tons;
	// Sem cais de um dos lados nao ha travessia maritima admissivel: o lote
	// inteiro fica como demanda nao atendida. A nacao do lado sem porto e' a
	// dona do bloqueio (nao se inventa cais).
	std::string blocked_nation;
	if (seller_port < 0 || buyer_port < 0) {
		limit = 0.0;
		blocked_nation = seller_port < 0 ? seller_nation : buyer_nation;
	} else {
		const double seller_rest =
			port_remaining_tons(seller_port, subtract_reserve);
		const double buyer_rest =
			port_remaining_tons(buyer_port, subtract_reserve);
		if (seller_rest < limit || buyer_rest < limit) {
			if (seller_rest <= buyer_rest) {
				limit = seller_rest;
				blocked_nation = ws_.ports[
					static_cast<std::size_t>(seller_port)].nation;
			} else {
				limit = buyer_rest;
				blocked_nation = ws_.ports[
					static_cast<std::size_t>(buyer_port)].nation;
			}
		}
	}
	limit = std::clamp(limit, 0.0, tons);
	const double blocked = tons - limit;
	if (blocked > 1e-9 && !blocked_nation.empty()) {
		port_blocked_by_nation_[blocked_nation] += blocked;
	}
	return limit;
}

void SimCore::port_budget_consume(int port_index, double tons) {
	if (!port_budget_on() || tons <= 1e-9 || port_index < 0
			|| static_cast<std::size_t>(port_index) >= ws_.ports.size()) {
		return;
	}
	// `settle_shipment` nao chamava `port_charge` (demurrage dormente em B2):
	// consome o cais direto, sem fila/atraso. As camadas de comida/bens usam
	// `port_charge` (que ja' contabiliza `used_today_t`).
	ws_.ports[static_cast<std::size_t>(port_index)].used_today_t +=
		safe_nonneg(tons);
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

double SimCore::port_food_reserve_today_t() const {
	double total = 0.0;
	for (const double reserve : port_food_reserve_) {
		total += safe_nonneg(reserve);
	}
	return total;
}

void SimCore::ensure_port_food_reserve() {
	if (!port_budget_on()) {
		return;
	}
	ensure_port_budget_day();
	if (port_food_reserve_day_ == ws_.day
			&& port_food_reserve_.size() == ws_.ports.size()) {
		return;
	}
	port_food_reserve_.assign(ws_.ports.size(), 0.0);
	port_food_reserve_day_ = ws_.day;
	if (ws_.ports.empty() || ws_.food_products.empty() || ws_.cities.empty()) {
		return;
	}
	// Posicao alimentar do topo do dia (mesma conta de `ensure_shipment_plan`):
	// estoque local + em transito, em tonelada-equivalente de grao.
	std::vector<double> food_ge(ws_.cities.size(), 0.0);
	for (std::size_t i = 0; i < ws_.cities.size(); ++i) {
		const City& city = ws_.cities[i];
		double ge = 0.0;
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size());
				++slot) {
			const int product = food_product(slot);
			ge += city.markets[product].stock * food_calories(product);
		}
		food_ge[i] = ge;
	}
	for (const Shipment& shipment : ws_.in_transit) {
		const auto found = ws_.city_lookup.find(shipment.to_city);
		if (found == ws_.city_lookup.end()) {
			continue;
		}
		food_ge[static_cast<std::size_t>(found->second)] += shipment.amount
			* food_calories(shipment.product);
	}
	// Porto nacional de cada cidade (mesma nacao + massa), o mesmo pi(c) das
	// camadas de comercio.
	std::vector<int> city_port(ws_.cities.size(), -1);
	std::unordered_map<std::string, std::vector<int>> ports_by_region;
	ports_by_region.reserve(ws_.ports.size() * 2);
	for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
		const Port& port = ws_.ports[pi];
		ports_by_region[port.nation + '\n' + port.landmass]
			.push_back(static_cast<int>(pi));
	}
	for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
		const City& city = ws_.cities[ci];
		const auto found = ports_by_region.find(city.nation + '\n'
			+ city.landmass);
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
		city_port[ci] = best_port;
	}
	// Quinhão por cais: necessidade importavel (F_b) + sobra exportavel (F_s)
	// das cidades mapeadas em pi(c), somadas no porto. `importable` era
	// tratado como tonelada no §17.12 (`importable / kPortBaseTons`); aqui a
	// mesma convencao (tonelada-equivalente de grao) define o quinhão, sem
	// constante nova.
	for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
		const int port_index = city_port[ci];
		if (port_index < 0) {
			continue;
		}
		const City& city = ws_.cities[ci];
		const double need_ge =
			safe_nonneg(city.simulation_population) * kNeedPerCapita;
		const double after_meal = std::max(0.0, food_ge[ci] - need_ge);
		const double import_ge = std::max(0.0,
			need_ge * ws_.inventory_cover_days - after_meal);
		const double sellable_ge = std::max(0.0, after_meal - need_ge);
		// C-INPUT-PORT-RESERVE (§17.15): a reserva existe para nao deixar a
		// cidade sem COMIDA; a SOBRA exportavel nao precisa ocupar o cais.
		// Com `day0_goods` ON reserva so a necessidade importavel (F_b) e
		// devolve a janela do insumo; OFF mantem `import_ge + sellable_ge`
		// byte a byte.
		port_food_reserve_[static_cast<std::size_t>(port_index)] +=
			ws_.day0_goods ? import_ge : import_ge + sellable_ge;
	}
	// A reserva nunca passa do resto do cais no inicio do dia.
	for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
		const double rest = port_remaining_tons(static_cast<int>(pi), false);
		port_food_reserve_[pi] = std::min(
			port_food_reserve_[pi], std::max(0.0, rest));
	}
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
		private_budget = std::max(0.0, hq_city.government_budget);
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
		double paid = cost;
		if (private_owner) {
			// `private_pay` debita serviços e depois firmas (com saque de
			// claim) e devolve o efetivo; a quantidade acompanha o pagamento
			// para conservar bens == dinheiro.
			double remaining_cost = cost;
			for (const int index : cities_found->second) {
				if (remaining_cost <= 1e-9) {
					break;
				}
				remaining_cost -= ws_.cities[static_cast<std::size_t>(index)]
					.private_pay(remaining_cost, City::kR1TradeDomestic);
			}
			paid = cost - remaining_cost;
			if (paid <= 1e-9) {
				continue;
			}
			if (paid < cost - 1e-9) {
				quantity = paid / seller_entry.price;
			}
		} else {
			hq_city.government_budget -= cost;
		}
		seller.firm_receive(paid);
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		seller.revenue_by_product[product_index] += paid;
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
	} else if (product_index == ws_.fleet_product_ship) {
		fleet.ships += bought;
		fleet.vehicles_bought_total += bought;
	} else if (product_index == ws_.fleet_product_plane) {
		fleet.planes += bought;
		fleet.vehicles_bought_total += bought;
	}
	spent_out = spent;
	unfilled_out = remaining;
	return bought;
}
void SimCore::phase_arrival() {
	// 1. Chegada das cargas pedidas no dia anterior. Compacção in-place: os
	// pedidos que ainda não venceram são copiados para a frente do vetor (na
	// mesma ordem) e a cauda é descartada. É o mesmo resultado do `erase`
	// serial, mas O(n) em vez de O(n²): cada sobrevivente move-se no máximo uma
	// vez. Bit-idêntico — a ordem de chegada (read 0..n-1) e os efeitos
	// colaterais (estoque + liberação de frota) são os mesmos do laço original.
	{
	OGS_SIM_ZONE(kPhaseArrivalTransit);
	// G: zera o medidor de CHEGADAS do dia (t que entram fisicamente no
	// estoque). O `imported` do mercado conta a COMPRA e é zerado no
	// `phase_reset` logo depois desta fase, então ele não serve para fechar a
	// conta da entressafra. Só os bens da cadeia são zerados (12 por cidade).
	for (City& city : ws_.cities) {
		for (const int product : ws_.agri_chain) {
			if (product >= 0 && product < ws_.products) {
				city.agri_arrived[product] = 0.0;
			}
		}
	}
	const std::size_t count = ws_.in_transit.size();
	std::size_t write = 0;
	for (std::size_t read = 0; read < count; ++read) {
		Shipment& shipment = ws_.in_transit[read];
		if (shipment.arrival_day <= ws_.day) {
			if (City* city = find_city(shipment.to_city)) {
				city->markets[shipment.product].stock += shipment.amount;
				city->agri_arrived[shipment.product] += shipment.amount;
			}
			// F4: libera os veículos reservados pelo pedido (o combustível já
			// foi consumido no embarque).
			TransportDemand done;
			done.trucks = shipment.fleet_trucks;
			done.ships = shipment.fleet_ships;
			done.planes = shipment.fleet_planes;
			fleet_release(shipment.fleet_nation, done);
			continue;
		}
		if (write != read) {
			ws_.in_transit[write] = std::move(ws_.in_transit[read]);
		}
		++write;
	}
	ws_.in_transit.resize(write);
	}

	OGS_SIM_PHASE_LAP(kPhaseArrival);
}
void SimCore::phase_fleet() {
	// 2b. F4: manutenção/compra mensal da frota e zera a fila do dia.
	if (ws_.fleets.empty() && !ws_.cities.empty()) {
		init_fleets();
	}
	if (ws_.fleets.empty()) {
		return;
	}
	if (ws_.day % 30 == 0) {
		// Manutenção mensal: peças, saúde e atrito; depois a reposição do
		// governo. Usa a fila do dia anterior (antes do reset abaixo).
		for (const std::string& nation : ws_.fleet_order) {
			const auto found = ws_.fleets.find(nation);
			if (found == ws_.fleets.end()) {
				continue;
			}
			Fleet& fleet = found->second;
			const double parts_need = fleet.trucks * kFleetPartsPerTruckMonth
				+ fleet.ships * kFleetPartsPerShipMonth
				+ fleet.planes * kFleetPartsPerPlaneMonth;
			if (parts_need > 1e-9) {
				const double available = std::max(0.0, fleet.spare_parts);
				const double used = std::min(available, parts_need);
				fleet.spare_parts = available - used;
				fleet.parts_used_total += used;
				const double ratio = used / parts_need;
				for (int mode = 0; mode < 3; ++mode) {
					if (ratio >= 0.999) {
						fleet.health[mode] = std::min(1.0,
							fleet.health[mode] + kFleetHealthRecoveryMonth);
					} else {
						fleet.health[mode] = std::max(kFleetHealthFloor,
							fleet.health[mode]
							- kFleetHealthLossMonth * (1.0 - ratio));
					}
				}
			}
			// Atrito: acidentes/obsolescência consomem 0,2% da frota por mês.
			const double keep = 1.0 - kFleetAttritionMonth;
			fleet.trucks *= keep;
			fleet.ships *= keep;
			fleet.planes *= keep;

			// Reposição do governo: combustível, peças e veículos. A fila do mês
			// acelera a reposição: +50% no alvo e os veículos necessários para
			// escoar a carga barrada em ~10 dias.
			const bool food_secure = nation_food_secure(nation);
			const double diesel_day = fleet.trucks * kFleetFuelPerTruckDay
				+ fleet.ships * kFleetFuelPerShipDay;
			const double jet_day = fleet.planes * kFleetFuelPerPlaneDay;
			const double total_day = diesel_day + jet_day;
			const double diesel_share = total_day > 1e-12 ? diesel_day / total_day : 1.0;
			const double jet_share = total_day > 1e-12 ? jet_day / total_day : 0.0;
			const double per_capita_floor =
				nation_sim_population(nation) * kFleetFuelPerCapita;
			fleet.diesel_target = std::max(fleet.diesel_target,
				std::max(diesel_day * kFleetFuelDays, per_capita_floor * diesel_share));
			fleet.jet_target = std::max(fleet.jet_target,
				std::max(jet_day * kFleetFuelDays, per_capita_floor * jet_share));
			const double parts_target = kFleetPartsTargetMonths * parts_need;
			const double urgency = fleet.queue_today > 1e-9 ? 1.5 : 1.0;
			const double queued_trucks = fleet.queue_today / (25.0 * 10.0);
			const double queued_ships = fleet.queue_today / (2000.0 * 10.0);
			double spent = 0.0;
			double unfilled = 0.0;
			// Sem folga alimentar, o orçamento público fica com a comida: só
			// repõe em emergência (cada grau abaixo de 20% do alvo, peças
			// abaixo de um mês). Com folga, a reposição segue o alvo normal.
			const bool diesel_emergency = fleet.diesel < fleet.diesel_target * 0.20;
			const bool jet_emergency = fleet.jet_fuel < fleet.jet_target * 0.20;
			const bool parts_emergency = fleet.spare_parts < parts_need;
			if (ws_.fleet_product_diesel >= 0 && fleet.diesel < fleet.diesel_target
					&& (food_secure || diesel_emergency)) {
				fleet_buy_core(nation, ws_.fleet_product_diesel,
					fleet.diesel_target - fleet.diesel, kFleetBudgetShare,
					spent, unfilled);
			}
			if (ws_.fleet_product_jet >= 0 && fleet.jet_fuel < fleet.jet_target
					&& (food_secure || jet_emergency)) {
				fleet_buy_core(nation, ws_.fleet_product_jet,
					fleet.jet_target - fleet.jet_fuel, kFleetBudgetShare,
					spent, unfilled);
			}
			if (ws_.fleet_product_parts >= 0 && fleet.spare_parts < parts_target
					&& (food_secure || parts_emergency)) {
				fleet_buy_core(nation, ws_.fleet_product_parts,
					parts_target - fleet.spare_parts, kFleetBudgetShare,
					spent, unfilled);
			}
			if (!food_secure) {
				continue;
			}
			if (ws_.fleet_product_truck >= 0) {
				const double target = std::max(fleet.target_trucks, fleet.trucks)
					* urgency + queued_trucks;
				if (fleet.trucks < target) {
					fleet_buy_core(nation, ws_.fleet_product_truck,
						target - fleet.trucks, kFleetBudgetShare, spent, unfilled);
				}
			}
			if (ws_.fleet_product_ship >= 0) {
				const double target = std::max(fleet.target_ships, fleet.ships)
					* urgency + queued_ships;
				if (fleet.ships < target) {
					fleet_buy_core(nation, ws_.fleet_product_ship,
						target - fleet.ships, kFleetBudgetShare, spent, unfilled);
				}
			}
			if (ws_.fleet_product_plane >= 0) {
				const double target = std::max(fleet.target_planes, fleet.planes) * urgency;
				if (fleet.planes < target) {
					fleet_buy_core(nation, ws_.fleet_product_plane,
						target - fleet.planes, kFleetBudgetShare, spent, unfilled);
				}
			}
		}
	}
	// Métricas do dia: fila e combustível consumido são diários. Os caminhões
	// de coleta/entrega do cais também são liberados aqui (ver
	// trade_food): eles voltam no mesmo dia, enquanto navios e aviões
	// seguem reservados até a chegada.
	for (auto& entry : ws_.fleets) {
		entry.second.fuel_used_today = 0.0;
		entry.second.diesel_used_today = 0.0;
		entry.second.jet_used_today = 0.0;
		entry.second.queue_today = 0.0;
		entry.second.missed_no_fleet = 0.0;
		entry.second.missed_no_fuel = 0.0;
		entry.second.trucks_busy = 0.0;
	}
}
} // namespace ogs
