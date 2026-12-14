// F3.2 (blocos) — sim/blocks/logistics/ports.cpp: cais, uso do dia,
// orçamento de toneladas e reserva de comida por porto. Movido VERBATIM de
// `logistics.cpp` (que veio de `sim_core.cpp`); nenhuma regra, ordem ou número
// mudou. A frota e a demanda de rota vivem em fleets.cpp e a chegada/fase do
// dia em arrival.cpp.
#include "logistics_internal.h"

#include "../../sim_core.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

using ogs::logistics_detail::safe_nonneg;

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
			port.demurrage = Money{};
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
		port.demurrage = Money{};
		port.pending_capacity_t_per_day = 0.0;
		port.pending_days = 0;
	}
}
void SimCore::reset_port_usage() {
	for (Port& port : ws_.ports) {
		port.used_today_t = 0.0;
		port.queue_t = 0.0;
		port.delay_hours = 0.0;
		port.demurrage = Money{};
	}
}
double SimCore::port_charge(Port& port, double tons, Money& demurrage_out) {
	const double load = safe_nonneg(tons);
	const double capacity = std::max(1.0, port.capacity_t_per_day);
	const double overflow = std::max(0.0, port.used_today_t + load - capacity);
	// Fila medida em dias de capacidade: 1.000 t acima de um cais de 1.000 t/dia
	// custa um dia de atraso; um excesso pequeno atrasa só uma fração do dia.
	const double delay_days = overflow / capacity;
	// B8: o custo de fila e' quantizado UMA vez em ticks; esse MESMO `Money`
	// fica no acumulador do porto e vai ao chamador, que paga exatamente ele.
	const Money demurrage =
		port_to_money(overflow * delay_days * kPortDemurragePerTonDay);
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
} // namespace ogs
