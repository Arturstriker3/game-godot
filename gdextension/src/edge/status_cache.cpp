#include "status_cache.h"

#include "economy_sim.h"
#include "sim/balance.h"
#include "sim/bank_crisis.h"
#include "sim/fleet_diag.h"
#include "sim/profiling.h"
#include "sim/sim_constants.h"
#include "sim/stock.h"

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace godot {

using namespace ogs;

void EconomySim::fill_light_signals(StatusCache& cache) const {
	const StatusKeys& k = status_keys_;
	const std::size_t cities = ws_.cities.size();
	const std::size_t products = static_cast<std::size_t>(ws_.products);
	const std::size_t market_len = cities * products;

	// Mercados: 7 campos que a IA lÃª (preÃ§o Ã¢ncora, estoque, oferta, excedente,
	// vendido, escassez, desejado). SÃ£o os MESMOS doubles do bloco pesado por
	// cidade (`source.price` etc. em fill_city_status) â€” bit a bit.
	cache.light_m_price.resize(static_cast<int>(market_len));
	cache.light_m_stock.resize(static_cast<int>(market_len));
	cache.light_m_supply.resize(static_cast<int>(market_len));
	cache.light_m_surplus.resize(static_cast<int>(market_len));
	cache.light_m_sold.resize(static_cast<int>(market_len));
	cache.light_m_shortage.resize(static_cast<int>(market_len));
	cache.light_m_desired.resize(static_cast<int>(market_len));
	double* lm_price = cache.light_m_price.ptrw();
	double* lm_stock = cache.light_m_stock.ptrw();
	double* lm_supply = cache.light_m_supply.ptrw();
	double* lm_surplus = cache.light_m_surplus.ptrw();
	double* lm_sold = cache.light_m_sold.ptrw();
	double* lm_shortage = cache.light_m_shortage.ptrw();
	double* lm_desired = cache.light_m_desired.ptrw();

	// POP: 5 escalares que a IA lÃª por cidade (necessidade alimentar, consumo,
	// satisfaÃ§Ã£o alimentar, forÃ§a de trabalho e desemprego).
	cache.light_p_need.resize(static_cast<int>(cities));
	cache.light_p_consumed.resize(static_cast<int>(cities));
	cache.light_p_satisfaction.resize(static_cast<int>(cities));
	cache.light_p_labor_force.resize(static_cast<int>(cities));
	cache.light_p_unemployed.resize(static_cast<int>(cities));
	double* lp_need = cache.light_p_need.ptrw();
	double* lp_consumed = cache.light_p_consumed.ptrw();
	double* lp_satisfaction = cache.light_p_satisfaction.ptrw();
	double* lp_labor_force = cache.light_p_labor_force.ptrw();
	double* lp_unemployed = cache.light_p_unemployed.ptrw();

	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		const City& city = ws_.cities[city_index];
		const std::size_t base = city_index * products;
		for (int product = 0; product < ws_.products; ++product) {
			const Market& market = city.markets[product];
			const std::size_t at = base + static_cast<std::size_t>(product);
			lm_price[at] = market.price;
			lm_stock[at] = market.stock;
			lm_supply[at] = market.supply;
			lm_surplus[at] = market.surplus;
			lm_sold[at] = market.sold;
			lm_shortage[at] = market.shortage;
			lm_desired[at] = market.desired;
		}
		lp_need[city_index] = city.pop.need;
		lp_consumed[city_index] = city.pop.consumed;
		lp_satisfaction[city_index] = city.pop.satisfaction;
		lp_labor_force[city_index] = city.pop.labor_force;
		lp_unemployed[city_index] = city.pop.unemployed;
	}

	// Incumbentes (F9): pares (cidade, recurso) com dono-grupo â€” o que o
	// group_investor montava varrendo city["buildings"] de TODAS as cidades.
	// Mesmo filtro do GDScript: owner_group e resource nÃ£o-vazios. Ordem:
	// cidade â†’ construÃ§Ã£o (buildings_by_city), idÃªntica ao Array do bloco pesado.
	cache.light_i_city.clear();
	cache.light_i_resource.clear();
	cache.light_i_owner_group.clear();
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			std::string group_id;
			std::string origin_nation;
			owner_kind(building.owner, &group_id, &origin_nation);
			if (group_id.empty() || building.resource.empty()) {
				continue;
			}
			cache.light_i_city.push_back(static_cast<int32_t>(city_index));
			cache.light_i_resource.push_back(String(building.resource.c_str()));
			cache.light_i_owner_group.push_back(String(group_id.c_str()));
		}
	}

	// ConstruÃ§Ãµes (CSR): o que a IA por cidade lÃª â€” produto de saÃ­da, dono,
	// capacidade, utilizaÃ§Ã£o, custos e aptidÃ£o do sÃ­tio. SÃ£o os MESMOS valores
	// do bloco pesado (fill_city_status), na ordem cidade â†’ construÃ§Ã£o
	// (buildings_by_city). `site_suitability` = suitability do produto de saÃ­da.
	cache.light_b_offset.clear();
	cache.light_b_id.clear();
	cache.light_b_output_product.clear();
	cache.light_b_owner.clear();
	cache.light_b_capacity.clear();
	cache.light_b_utilization.clear();
	cache.light_b_costs.clear();
	cache.light_b_site_suitability.clear();
	cache.light_b_offset.push_back(0);
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		const City& bcity = ws_.cities[city_index];
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			cache.light_b_id.push_back(String(building.id.c_str()));
			cache.light_b_output_product.push_back(building.output_product);
			cache.light_b_owner.push_back(String(building.owner.c_str()));
			cache.light_b_capacity.push_back(building.capacity);
			cache.light_b_utilization.push_back(building.utilization);
			cache.light_b_costs.push_back(port_to_double(building.costs));
			cache.light_b_site_suitability.push_back(
				bcity.suitability[building.output_product]);
		}
		cache.light_b_offset.push_back(
			static_cast<int32_t>(cache.light_b_output_product.size()));
	}

	// Jazidas (CSR): o que a IA por cidade lÃª â€” recurso (nome do produto),
	// reserva restante e fator de profundidade, mais o bloco estÃ¡tico completo
	// para a tabela ser um substituto do dicionÃ¡rio pesado. Mesmas jazidas
	// rastreadas do bloco pesado (deposit.tracked), ordem de produto.
	cache.light_d_offset.clear();
	cache.light_d_product.clear();
	cache.light_d_resource.clear();
	cache.light_d_initial_kt.clear();
	cache.light_d_remaining_kt.clear();
	cache.light_d_quality.clear();
	cache.light_d_depth_m.clear();
	cache.light_d_efficiency.clear();
	cache.light_d_opex_factor.clear();
	cache.light_d_extracted_kt.clear();
	cache.light_d_depleted.clear();
	cache.light_d_offset.push_back(0);
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		const City& dcity = ws_.cities[city_index];
		for (int product = 0; product < ws_.products; ++product) {
			const Deposit& deposit = dcity.deposits[product];
			if (!deposit.tracked) {
				continue;
			}
			cache.light_d_product.push_back(product);
			cache.light_d_resource.push_back(String(product_name(product)));
			cache.light_d_initial_kt.push_back(deposit.initial_kt);
			cache.light_d_remaining_kt.push_back(deposit.remaining_kt);
			cache.light_d_quality.push_back(deposit.quality);
			cache.light_d_depth_m.push_back(deposit.depth_m);
			cache.light_d_efficiency.push_back(extraction_efficiency(deposit));
			cache.light_d_opex_factor.push_back(depth_opex_factor(deposit));
			cache.light_d_extracted_kt.push_back(deposit.extracted_kt);
			// D-086 (decisÃ£o do dono): o recurso nunca acaba â€” `d_depleted` Ã©
			// SEMPRE 0 (campo mantido por contrato do bloco `light`).
			cache.light_d_depleted.push_back(0);
		}
		cache.light_d_offset.push_back(
			static_cast<int32_t>(cache.light_d_product.size()));
	}

	// Obras em andamento (CSR, Â§15): o que a IA lÃª para nÃ£o reconstruir a
	// mesma lacuna enquanto uma obra estÃ¡ em voo (direÃ§Ã£o de calibraÃ§Ã£o do
	// D-060). Ordem cidade â†’ obra (ordem de criaÃ§Ã£o do vetor
	// construction_projects), determinÃ­stica. `c_expand` = 1 marca expansÃ£o de
	// prÃ©dio existente (o produto JÃ existe na cidade); 0 Ã© obra nova.
	cache.light_c_offset.clear();
	cache.light_c_output_product.clear();
	cache.light_c_capacity.clear();
	cache.light_c_expand.clear();
	cache.light_c_offset.push_back(0);
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		const std::string& ocity = ws_.cities[city_index].id;
		for (const ConstructionProject& project : ws_.construction_projects) {
			if (project.city != ocity) {
				continue;
			}
			cache.light_c_output_product.push_back(project.output_product);
			cache.light_c_capacity.push_back(project.capacity);
			cache.light_c_expand.push_back(project.expand_existing ? 1 : 0);
		}
		cache.light_c_offset.push_back(
			static_cast<int32_t>(cache.light_c_output_product.size()));
	}

	// Dictionary Ã© por referÃªncia: pendura os arrays (o `ptrw` desanexa o
	// buffer por copy-on-write, entÃ£o reassocia a cada dia) e sÃ³ cria as
	// chaves escalares uma vez.
	Dictionary& light = cache.light;
	if (!cache.light_filled) {
		light[k.product_count] = static_cast<int>(products);
		light[k.city_count] = static_cast<int>(cities);
		cache.light_filled = true;
	}
	light[k.m_price] = cache.light_m_price;
	light[k.m_stock] = cache.light_m_stock;
	light[k.m_supply] = cache.light_m_supply;
	light[k.m_surplus] = cache.light_m_surplus;
	light[k.m_sold] = cache.light_m_sold;
	light[k.m_shortage] = cache.light_m_shortage;
	light[k.m_desired] = cache.light_m_desired;
	light[k.p_need] = cache.light_p_need;
	light[k.p_consumed] = cache.light_p_consumed;
	light[k.p_satisfaction] = cache.light_p_satisfaction;
	light[k.p_labor_force] = cache.light_p_labor_force;
	light[k.p_unemployed] = cache.light_p_unemployed;
	light[k.i_city] = cache.light_i_city;
	light[k.i_resource] = cache.light_i_resource;
	light[k.i_owner_group] = cache.light_i_owner_group;
	light[k.b_offset] = cache.light_b_offset;
	light[k.b_id] = cache.light_b_id;
	light[k.b_output_product] = cache.light_b_output_product;
	light[k.b_owner] = cache.light_b_owner;
	light[k.b_capacity] = cache.light_b_capacity;
	light[k.b_utilization] = cache.light_b_utilization;
	light[k.b_costs] = cache.light_b_costs;
	light[k.b_site_suitability] = cache.light_b_site_suitability;
	light[k.d_offset] = cache.light_d_offset;
	light[k.d_product] = cache.light_d_product;
	light[k.d_resource] = cache.light_d_resource;
	light[k.d_initial_kt] = cache.light_d_initial_kt;
	light[k.d_remaining_kt] = cache.light_d_remaining_kt;
	light[k.d_quality] = cache.light_d_quality;
	light[k.d_depth_m] = cache.light_d_depth_m;
	light[k.d_efficiency] = cache.light_d_efficiency;
	light[k.d_opex_factor] = cache.light_d_opex_factor;
	light[k.d_extracted_kt] = cache.light_d_extracted_kt;
	light[k.d_depleted] = cache.light_d_depleted;
	light[k.c_offset] = cache.light_c_offset;
	light[k.c_output_product] = cache.light_c_output_product;
	light[k.c_capacity] = cache.light_c_capacity;
	light[k.c_expand] = cache.light_c_expand;
}

// ---------------------------------------------------------------------------
// A4: pedaÃ§os do status extraÃ­dos para as consultas sob demanda reusarem o
// MESMO cÃ³digo (mesmos valores, mesma ordem de chaves). Movidos de
// `get_status()` sem mudanÃ§a de lÃ³gica.
// ---------------------------------------------------------------------------

void EconomySim::build_ports(StatusCache& cache) {
	const StatusKeys& k = status_keys_;
	cache.ports.resize(ws_.ports.size());
	cache.port_slots.resize(ws_.ports.size());
	for (std::size_t index = 0; index < ws_.ports.size(); ++index) {
		const Port& port = ws_.ports[index];
		Dictionary& dict = cache.port_slots[index];
		dict[k.id] = String(port.id.c_str());
		dict[k.name] = String(port.name.c_str());
		dict[k.nation] = String(port.nation.c_str());
		dict[k.x] = port.center.x;
		dict[k.y] = port.center.y;
		dict[k.landmass] = String(port.landmass.c_str());
		// Capacidade/fila (port_design.md Â§2): o porto serve a naÃ§Ã£o toda;
		// `host_city` Ã© sÃ³ a sede (Ã¢ncora e base da capacidade).
		dict[k.host_city] = String(port.host_city.c_str());
		const double base = std::max(1.0, port.base_capacity_t_per_day);
		dict[k.level] = std::max(1, static_cast<int>(std::ceil(
			port.capacity_t_per_day / base)));
		dict[k.capacity_t_per_day] = port.capacity_t_per_day;
		dict[k.throughput] = port.used_today_t;
		dict[k.queue] = port.queue_t;
		dict[k.delay_hours] = port.delay_hours;
		dict[k.utilization] = port.capacity_t_per_day > 0.0
			? port.used_today_t / port.capacity_t_per_day : 0.0;
		cache.ports[index] = dict;
	}
}

void EconomySim::build_orders(StatusCache& cache) {
	const StatusKeys& k = status_keys_;
	cache.orders.resize(ws_.last_orders.size());
	cache.order_slots.resize(ws_.last_orders.size());
	cache.order_leg_slots.resize(ws_.last_orders.size());
	if (cache.order_leg_entry.size() < cache.order_slots.size()) {
		cache.order_leg_entry.resize(cache.order_slots.size());
	}
	for (std::size_t index = 0; index < ws_.last_orders.size(); ++index) {
		const TradeOrder& order = ws_.last_orders[index];
		Dictionary& dict = cache.order_slots[index];
		dict[k.from_city] = String(order.from_city.c_str());
		dict[k.to_city] = String(order.to_city.c_str());
		dict[k.from_nation] = String(order.from_nation.c_str());
		dict[k.to_nation] = String(order.to_nation.c_str());
		dict[k.scope] = String(scope_name(order.scope));
		dict[k.origin_price] = order.origin_price;
		dict[k.origin_price_anchor] = order.origin_price_anchor;
		dict[k.tariff] = order.tariff;
		dict[k.delivered_price] = order.delivered_price;
		dict[k.fx_rate] = order.fx_rate;
		dict[k.seller_fx_rate] = order.seller_fx_rate;
		dict[k.buyer_currency] = String(order.buyer_currency.c_str());
		dict[k.seller_currency] = String(order.seller_currency.c_str());
		dict[k.good] = order.product >= 0 && order.product < ws_.products
			? String(product_name(order.product)) : String("wheat");
		dict[k.amount] = order.amount;
		dict[k.transit_hours] = order.transit_hours;
		dict[k.freight_cost] = order.freight_cost;
		Array& legs = cache.order_leg_slots[index];
		legs.resize(order.legs.size());
		std::vector<Dictionary>& leg_entries = cache.order_leg_entry[index];
		if (leg_entries.size() < order.legs.size()) {
			leg_entries.resize(order.legs.size());
		}
		for (std::size_t leg_index = 0; leg_index < order.legs.size(); ++leg_index) {
			Dictionary& leg_dict = leg_entries[leg_index];
			fill_leg_status(leg_dict, order.legs[leg_index]);
			legs[leg_index] = leg_dict;
		}
		dict[k.legs] = legs;
		cache.orders[index] = dict;
	}
}

void EconomySim::build_currencies(StatusCache& cache) {
	const StatusKeys& k = status_keys_;
	cache.currencies.resize(static_cast<int>(ws_.currencies.size()));
	for (std::size_t index = 0; index < ws_.currencies.size(); ++index) {
		const Currency& currency = ws_.currencies[index];
		Dictionary entry;
		entry[k.code] = String(currency.code.c_str());
		entry[k.rate] = currency.rate;
		entry[k.regime] = currency.floating ? "float" : "peg";
		entry[k.fallback] = currency.fallback;
		entry[k.trade_balance] = currency.balance_ema;
		entry[k.source] = String(currency.source.c_str());
		cache.currencies[static_cast<int>(index)] = entry;
	}
}

void EconomySim::build_tariffs(StatusCache& cache) {
	const StatusKeys& k = status_keys_;
	cache.tariffs.resize(static_cast<int>(ws_.tariffs.size()));
	for (std::size_t index = 0; index < ws_.tariffs.size(); ++index) {
		const Tariff& tariff = ws_.tariffs[index];
		Dictionary entry;
		entry[k.buyer] = String(tariff.buyer.c_str());
		entry[k.seller] = String(tariff.seller.c_str());
		entry[k.product] = String(tariff.product.c_str());
		entry[k.rate] = tariff.rate;
		cache.tariffs[static_cast<int>(index)] = entry;
	}
}

// R8.0 (rework.fleet_diag): bloco SO LEITURA do status com a derivacao pura
// de `ogs::fleet_diag::derive`. `cargo_class.json` e' da R8.4: em R8.0 a
// tabela esta vazia e o status declara `cargo_class_source = "missing"`
// (ausencia honesta, I6). Nenhum campo que sai daqui e' dinheiro novo nem
// escrita de estado: os valores derivados de Money saem em ticks convertidos
// uma vez pela porta.
Dictionary EconomySim::build_fleet_diag() const {
	ogs::fleet_diag::CargoClassMap classes;
	classes.source = "missing";
	const ogs::fleet_diag::FleetDiag diag =
		ogs::fleet_diag::derive(ws_, classes);
	auto mode_numbers = [](const ogs::fleet_diag::ModeNumbers& values) {
		Dictionary out;
		out["truck"] = values.truck;
		out["ship"] = values.ship;
		out["plane"] = values.plane;
		return out;
	};
	Dictionary out;
	out["cargo_class_source"] =
		String(diag.cargo_class_source.c_str());
	out["air_legs_emitted"] =
		static_cast<int64_t>(diag.air_legs_emitted);
	out["air_status"] = String(diag.air_status.c_str());
	out["freight_paid_to_origin_total"] =
		diag.freight_paid_to_origin_total;
	Dictionary lots;
	for (const auto& mode_row : diag.freight_lots_by_mode_class) {
		Dictionary classes_dict;
		for (const auto& row : mode_row.second) {
			classes_dict[String(row.first.c_str())] =
				static_cast<int64_t>(row.second);
		}
		lots[String(mode_row.first.c_str())] = classes_dict;
	}
	out["freight_lots_by_mode_class"] = lots;
	Dictionary nations_out;
	for (const auto& nation : diag.nations) {
		Dictionary row;
		row["fleet_vehicles_by_mode"] = mode_numbers(nation.vehicles);
		row["fleet_capacity_tons_day_by_mode"] =
			mode_numbers(nation.capacity_tons_day);
		Dictionary derived_vs_owned;
		derived_vs_owned["derived"] = nation.derived;
		derived_vs_owned["source"] =
			String(nation.derived ? "derived" : "declared");
		derived_vs_owned["derived_vehicles"] = nation.derived_vehicles;
		derived_vs_owned["owned_vehicles"] = nation.owned_vehicles;
		derived_vs_owned["total_vehicles"] = nation.total_vehicles;
		row["fleet_derived_vs_owned"] = derived_vs_owned;
		Array candidate_groups;
		for (const std::string& id : nation.candidate_groups) {
			candidate_groups.append(String(id.c_str()));
		}
		row["candidate_groups"] = candidate_groups;
		nations_out[String(nation.nation.c_str())] = row;
	}
	out["nations"] = nations_out;
	Dictionary groups_out;
	for (const auto& group : diag.groups) {
		Dictionary row;
		row["nation"] = String(group.nation.c_str());
		row["sector"] = String(group.sector.c_str());
		row["state_owned"] = group.state_owned;
		row["fleet_vehicles_by_mode"] = mode_numbers(group.vehicles);
		row["fleet_capacity_tons_day_by_mode"] =
			mode_numbers(group.capacity_tons_day);
		const double owned_vehicles = group.vehicles.truck
			+ group.vehicles.ship + group.vehicles.plane;
		Dictionary derived_vs_owned;
		// R8.0: nenhuma FleetEntity ainda (R8.1); com pools ON o dono
		// publicado e' `pool` (zero = ausencia declarada "none").
		derived_vs_owned["derived"] = false;
		derived_vs_owned["source"] =
			String(owned_vehicles > 0.0 ? "pool" : "none");
		derived_vs_owned["derived_vehicles"] = 0.0;
		derived_vs_owned["owned_vehicles"] = owned_vehicles;
		derived_vs_owned["total_vehicles"] = owned_vehicles;
		row["fleet_derived_vs_owned"] = derived_vs_owned;
		groups_out[String(group.id.c_str())] = row;
	}
	out["groups"] = groups_out;
	return out;
}

// R8.1 (rework.fleet_entities): bloco de LEITURA dos pools de frota com dono.
// Publicado so' com a flag ON; OFF nao cria chave nenhuma. A classe de carga
// continua "missing" (cargo_class.json e' da R8.4, ausencia honesta I6).
Dictionary EconomySim::build_fleet_entities() const {
	Dictionary out;
	out["source"] = String("pool");
	out["cargo_class_source"] = String("missing");
	out["count"] = static_cast<int64_t>(ws_.fleet_pools.size());
	Array entities;
	for (const ogs::FleetEntity& entity : ws_.fleet_pools) {
		Dictionary row;
		row["id"] = String(entity.id.c_str());
		row["owner_group_id"] = String(entity.owner_group_id.c_str());
		// Alias de leitura pedido pelo desenho (`dono group_id`).
		row["group_id"] = String(entity.owner_group_id.c_str());
		row["owner_kind"] = String(entity.owner_kind.c_str());
		row["owner_reason"] = String(entity.owner_reason.c_str());
		row["nation"] = String(entity.nation.c_str());
		row["base_city"] = String(entity.base_city.c_str());
		row["modal"] = String(entity.modal.c_str());
		row["cargo_class"] = String(entity.cargo_class.c_str());
		row["vehicles"] = entity.vehicles;
		row["health"] = entity.health;
		row["busy"] = entity.busy;
		row["diesel"] = entity.diesel;
		row["jet_fuel"] = entity.jet_fuel;
		row["spare_parts"] = entity.spare_parts;
		if (ws_.fleet_freight) {
			row["freight_total"] = ogs::port_to_double(entity.freight_total);
			row["freight_today"] = ogs::port_to_double(entity.freight_today);
		}
		const ogs::TransportMode mode = entity.modal == "ship"
			? ogs::TransportMode::Ship
			: (entity.modal == "plane" ? ogs::TransportMode::Plane
				: ogs::TransportMode::Truck);
		const double batch =
			ogs::SimCore::spec(mode).batch_capacity_tons;
		row["capacity_tons_day"] = std::max(0.0,
			entity.vehicles * entity.health - entity.busy) * batch;
		entities.append(row);
	}
	out["entities"] = entities;
	return out;
}

Dictionary EconomySim::get_status() {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	// Snapshot do dia jÃ¡ publicado: devolve o mesmo dicionÃ¡rio (a UI lÃª o dia
	// inteiro; mutaÃ§Ãµes entre ticks sÃ³ valem no prÃ³ximo status).
	if (status_live_ >= 0 && status_built_day_ == ws_.day) {
		return status_slots_[status_live_].root;
	}
	const int slot_index = status_live_ < 0 ? 0 : 1 - status_live_;
	StatusCache& cache = status_slots_[slot_index];
	const StatusKeys& k = status_keys_;
	Dictionary& root = cache.root;

	// Subdivisao da fase status na medicao por fase (sem custo no jogo): as 4 marcas
	// `OGS_SIM_PHASE_LAP(part)` abaixo gravam em `status_sub_us_`.
#if defined(OGS_PROFILING)
	ogs::profile::Sink status_sink{status_sub_us_, 4, &profile_};
	const ogs::profile::SinkScope status_scope(&status_sink);
#endif

	root[k.mode] = "demo";
	root[k.day] = ws_.day;
	root[k.calendar_day] = ws_.day;
	// R1b/R1c: configuracao invalida das flags do rework exposta no status (a
	// chave so existe quando ha erro - OFF continua sem chave nova).
	if (!ws_.treasury_config_error.empty()) {
		root["treasury_config_error"] = String(
			ws_.treasury_config_error.c_str());
	} else {
		root.erase("treasury_config_error");
	}
	if (!ws_.firms_config_error.empty()) {
		root["firms_own_cash_config_error"] = String(
			ws_.firms_config_error.c_str());
	} else {
		root.erase("firms_own_cash_config_error");
	}
	// R8.6 (rework.vehicle_seed): config invalida visivel no status; OFF sem
	// erro nao cria chave nova.
	if (!ws_.vehicle_seed_config_error.empty()) {
		root["vehicle_seed_config_error"] = String(
			ws_.vehicle_seed_config_error.c_str());
	} else {
		root.erase("vehicle_seed_config_error");
	}
	// R8.7 (rework.vehicle_inputs / rework.vehicle_pop_demand): blocos
	// aditivos SO com a flag ON; OFF (sem erro) nao cria chave nova.
	if (!ws_.vehicle_inputs_config_error.empty()) {
		root["vehicle_inputs_config_error"] = String(
			ws_.vehicle_inputs_config_error.c_str());
	} else {
		root.erase("vehicle_inputs_config_error");
	}
	if (ws_.vehicle_inputs) {
		Dictionary vehicle_inputs;
		vehicle_inputs["enabled"] = true;
		vehicle_inputs["seeded_plants"] = ws_.vehicle_inputs_plants;
		root["vehicle_inputs"] = vehicle_inputs;
	} else {
		root.erase("vehicle_inputs");
	}
	if (ws_.vehicle_pop_demand) {
		Dictionary pop_demand;
		pop_demand["enabled"] = true;
		pop_demand["truck_total"] =
			ws_.vehicle_pop_demand_diag.truck;
		pop_demand["ship_total"] = ws_.vehicle_pop_demand_diag.ship;
		pop_demand["plane_total"] =
			ws_.vehicle_pop_demand_diag.plane;
		root["vehicle_pop_demand"] = pop_demand;
	} else {
		root.erase("vehicle_pop_demand");
	}
	// R5b: diagnóstico ACUMULADO das identidades do `maslow_spend` (máximos de
	// erro relativo e violações). Só aparece com `people.maslow` ON; OFF não
	// ganha chave nova (o status do R5a continua bit a bit).
	if (ws_.people_rework.maslow
			&& ws_.people_rework.maslow_elasticity_valid
			&& ws_.people_rework.maslow_income_exponent_valid) {
		Dictionary maslow;
		maslow["checks"] = static_cast<int64_t>(ws_.maslow_diag.checks);
		maslow["cells"] = static_cast<int64_t>(ws_.maslow_diag.cells);
		maslow["violations"] =
			static_cast<int64_t>(ws_.maslow_diag.violations);
		maslow["max_identity_error"] = ws_.maslow_diag.max_identity_error;
		maslow["max_budget_error"] = ws_.maslow_diag.max_budget_error;
		maslow["max_double_entry_error"] =
			ws_.maslow_diag.max_double_entry_error;
		root["maslow"] = maslow;
	} else {
		root.erase("maslow");
	}
	// R5c (fix do QA): diagnostico da carga do D6 e do fallback declarado.
	// `mortality_status = "missing"` e' o erro que ANTES era silencioso (bind
	// ausente -> mapa vazio -> split de mortes na duplicacao). So com a flag
	// TFR ON; OFF nao ganha chave nova.
	if (ws_.people_rework.tfr) {
		Dictionary people;
		people["age_structure8_nations"] =
			static_cast<int64_t>(ws_.age_structures8.size());
		people["mortality8_nations"] =
			static_cast<int64_t>(ws_.mortality8.size());
		int64_t fallback = 0;
		for (const auto& entry : ws_.age_structures8) {
			const auto found = ws_.mortality8.find(entry.first);
			if (found == ws_.mortality8.end() || !found->second.valid) {
				++fallback;
			}
		}
		people["mortality_fallback_nations"] = fallback;
		people["mortality_status"] = ws_.mortality8.empty()
			? String("missing")
			: String(fallback > 0 ? "partial" : "ok");
		root["people_tfr"] = people;
	} else {
		root.erase("people_tfr");
	}
	// R5e: diagnostico da carga do D1 e do no_data declarado. So' com a flag
	// de educacao ON; OFF nao ganha chave nova. `status` nunca e' silencioso:
	// "missing" = arquivo/bind ausente; "partial" = nacoes sem dado.
	if (ws_.people_rework.education) {
		Dictionary people;
		people["attainment_nations"] =
			static_cast<int64_t>(ws_.education_attainments.size());
		int64_t missing = 0;
		for (const auto& entry : ws_.age_structures8) {
			const auto found = ws_.education_attainments.find(entry.first);
			if (found == ws_.education_attainments.end()
					|| !found->second.valid) {
				++missing;
			}
		}
		people["no_data_nations"] = missing;
		people["status"] = ws_.education_attainments.empty()
			? String("missing")
			: String(missing > 0 ? "partial" : "ok");
		int seed_year = 0;
		for (const auto& entry : ws_.education_attainments) {
			if (entry.second.valid) {
				seed_year = entry.second.year;
				break;
			}
		}
		people["seed_year"] = seed_year;
		people["education_seed"] = String(
			ws_.people_rework.education_seed.c_str());
		root["people_education"] = people;
	} else {
		root.erase("people_education");
	}
	// R5f: diagnostico da carga do D2 e da ancora da migracao. So' com a flag
	// de migracao ON; OFF nao ganha chave nova. `status = "missing"` com a
	// flag ON e' o erro que a guarda do boot tambem publica (nada silencioso);
	// `partial` = nacao sem linha em D2 fica no mecanismo de utilidade legado.
	if (ws_.people_rework.migration) {
		Dictionary people;
		people["trajectory_nations"] =
			static_cast<int64_t>(ws_.urban_trajectories.size());
		std::map<std::string, bool> with_data;
		for (const auto& entry : ws_.urban_trajectories) {
			with_data[entry.first] = entry.second.valid;
		}
		int64_t missing = 0;
		for (const City& city : ws_.cities) {
			const auto found = with_data.find(city.nation);
			if (found == with_data.end() || !found->second) {
				++missing;
			}
		}
		people["no_data_cities"] = missing;
		people["status"] = ws_.urban_trajectories.empty()
			? String("missing")
			: String(missing > 0 ? "partial" : "ok");
		int base_year = 0;
		int last_year = 0;
		for (const auto& entry : ws_.urban_trajectories) {
			if (entry.second.valid) {
				base_year = entry.second.base_year;
				last_year = entry.second.last_year;
				break;
			}
		}
		people["base_year"] = base_year;
		people["last_year"] = last_year;
		people["anchor_nations"] =
			static_cast<int64_t>(ws_.migration_anchor_u0.size());
		people["anchor_day"] = ws_.migration_anchor_day;
		people["capped_months"] = ws_.migration_capped_months;
		people["unallocated"] = ws_.migration_unallocated_total;
		people["flow_last"] = ws_.migration_flow_last;
		people["flow_last_day"] = ws_.migration_flow_last_day;
		people["load_errors"] = ws_.migration_load_errors;
		people["error"] = ws_.urban_trajectories.empty()
			|| ws_.migration_load_errors > 0;
		root["people_migration"] = people;
	} else {
		root.erase("people_migration");
	}
	// R1c (QA t177): contadores dos aportes automaticos que a flag desliga.
	// Com a flag ON `retail_margin` e 0 por construcao; aqui vao o deficit
	// tarifario NAO coberto, o custo de geracao nao pago e o prejuizo das
	// plantas estrategicas (building.profit negativo agregado). So leitura:
	// so aparecem com a flag ON (OFF sem chave nova) e nao movem dinheiro.
	if (ws_.firms_own_cash) {
		Dictionary uncovered;
		double strategic_total = 0.0;
		Dictionary strategic_by_nation;
		for (const Building& building : ws_.buildings) {
			if (!building.strategic || building.profit.ticks >= 0) {
				continue;
			}
			const double loss = -port_to_double(building.profit);
			strategic_total += loss;
			if (building.city_index < 0
					|| building.city_index
						>= static_cast<int>(ws_.cities.size())) {
				continue;
			}
			const String nation(ws_.cities[static_cast<std::size_t>(
				building.city_index)].nation.c_str());
			strategic_by_nation[nation] = static_cast<double>(
				strategic_by_nation.get(nation, 0.0)) + loss;
		}
		double tariff_total = 0.0;
		for (const auto& row : ws_.power_grids) {
			tariff_total += row.second.retail_uncovered;
		}
		uncovered["strategic_loss_total"] = strategic_total;
		uncovered["strategic_by_nation"] = strategic_by_nation;
		uncovered["power_tariff_deficit"] = tariff_total;
		uncovered["power_cost_unpaid"] = ws_.power_cost_unpaid;
		root["firms_own_cash_uncovered"] = uncovered;
	} else {
		root.erase("firms_own_cash_uncovered");
	}
	// G2: diagnóstico da semente (critério 9: residual e falta publicados).
	if (ws_.bootstrap.loaded) {
		Dictionary bootstrap;
		bootstrap["enabled"] = ws_.bootstrap.enabled;
		bootstrap["plants"] = ws_.bootstrap_plants;
		bootstrap["shortfall"] = ws_.bootstrap_shortfall;
		bootstrap["unseeded_share"] = ws_.bootstrap_unseeded_share;
		root["bootstrap"] = bootstrap;
	}
	root[k.money_total] = money_total();
	// D-126: dinheiro bancário criado/destruído (M1) acumulado nos dias válidos.
	// `money_total` pode crescer por crédito legítimo; os guardas de conservação
	// somam este contador ao total inicial em vez de exigir constância.
	root[k.bank_money_delta_total] = ws_.bank_money_delta_total;
	root[k.transport_cash] = port_to_double(ws_.transport_cash);
	root[k.foreign_cash] = port_to_double(ws_.foreign_cash);
	root[k.construction_cash] = port_to_double(ws_.construction_cash);
	// C1 (D-102): identidade financeira do dia. `financial_sum` Ã© o novo
	// invariante (tem de ser 0); `cash_residual` Ã© a checagem cruzada entre a
	// enumeraÃ§Ã£o do balanÃ§o e o `money_total` acima. O detalhe por agente sai
	// sob demanda em `get_balance_status()` (A4).
	{
		const ogs::balance::Ledger book = ogs::balance::ledger(ws_,
			money_total(), sim_core_.money_total_ticks());
		Dictionary balance;
		balance["money_total"] = book.money_total;
		balance["cash_total"] = book.cash_total();
		balance["cash_residual"] = book.cash_residual();
		balance["receivables"] = book.receivables;
		balance["payables"] = book.payables;
		balance["arrears_plants"] = book.arrears_plants;
		balance["arrears_service"] = book.arrears_service;
		balance["arrears_rural"] = book.arrears_rural;
		balance["monetary_base"] = book.monetary_base;
		balance["monetary_claims"] = book.monetary_claims;
		balance["government_debt"] = book.government_debt;
		// C3 (D-107): o crÃ©dito de empresa Ã© zero no default do jogo; os dois
		// nÃºmeros ficam no resumo diÃ¡rio para o painel/diagnÃ³stico nÃ£o precisar
		// montar o status inteiro.
		balance["group_debt"] = book.group_debt;
		balance["bank_loan_assets"] = book.bank_loans;
		// C5 (D-112): aÃ§Ã£o dos dois lados (carteiras = emissores) pelo mesmo
		// valor de mercado. ValorizaÃ§Ã£o nÃ£o cria dinheiro; o dividendo sim.
		balance["stock_assets"] = book.stock_assets;
		balance["stock_claims"] = book.stock_claims;
		balance["financial_sum"] = book.financial_sum();
		balance["ok"] = std::abs(book.financial_sum()) <= 1e-3
			&& book.cash_residual_ticks() == 0;
		root["balance"] = balance;
	}
	// C5 (D-112): resumo barato da bolsa (Ã­ndice global e confianÃ§a mediana).
	{
		const ogs::stock::Policy pol = ogs::stock::policy(ws_);
		Dictionary stock;
		stock["enabled"] = pol.enabled;
		double cap = 0.0;
		double base_cap = 0.0;
		double dividends_today = 0.0;
		int listed = 0;
		std::vector<double> confidences;
		confidences.reserve(ws_.stock_exchanges.size());
		for (const auto& row : ws_.stock_exchanges) {
			base_cap += std::max(0.0, row.second.index_base);
			confidences.push_back(row.second.confidence);
		}
		for (const auto& row : ws_.stock_tickers) {
			if (!row.second.listed) {
				continue;
			}
			listed += 1;
			cap += ogs::stock::market_cap(row.second);
			if (row.second.dividend_day == ws_.day) {
				dividends_today += row.second.dividend_last;
			}
		}
		double confidence_p50 = 1.0;
		if (!confidences.empty()) {
			std::sort(confidences.begin(), confidences.end());
			confidence_p50 = confidences[confidences.size() / 2];
		}
		stock["index_global"] = base_cap > 0.0
			? cap / base_cap * 100.0 : 100.0;
		stock["market_cap"] = cap;
		stock["listed"] = listed;
		stock["confidence_p50"] = confidence_p50;
		stock["dividends_today"] = dividends_today;
		root["stock"] = stock;
	}
	root[k.bankruptcies] = ws_.bankruptcies;
	root[k.depleted_mines] = ws_.depleted_mines;
	// B4: totais de migraÃ§Ã£o do mundo (acumulados) + urbanizaÃ§Ã£o CORRENTE.
	// O urbano vivo Ã© `simulation_population` (Î£ coortes, acompanha demografia e
	// migraÃ§Ã£o); a regiÃ£o viva Ã© `region.region_pop` (Î£ coortes do interior).
	// `region.urban_population`/`region.population_region` sÃ£o a SEED do dia 0 e
	// nÃ£o podem ser usados aqui.
	{
		double rural_in = 0.0;
		double city_in = 0.0;
		double city_out = 0.0;
		double urban = 0.0;
		double region_pop = 0.0;
		for (const City& city : ws_.cities) {
			const Region& r = city.region;
			rural_in += r.migration_rural_in_total;
			city_in += r.migration_city_in_total;
			city_out += r.migration_city_out_total;
			urban += city.simulation_population;
			region_pop += r.region_pop;
		}
		Dictionary migration;
		migration["rural_in_total"] = rural_in;
		migration["city_in_total"] = city_in;
		migration["city_out_total"] = city_out;
		migration["urban_population"] = urban;
		migration["region_population"] = region_pop;
		migration["urbanization"] = (urban + region_pop) > 0.0
			? urban / (urban + region_pop) : 0.0;
		root[k.migration] = migration;
	}
	// F8: catÃ¡logo de serviÃ§os (uma vez) + contadores de negÃ³cios do dia.
	if (ws_.services_loaded && !cache.service_sectors_filled) {
		cache.service_sectors = get_service_sectors();
		root[k.service_sectors] = cache.service_sectors;
		cache.service_sectors_filled = true;
	}
	root[k.service_businesses] = get_service_business_count();
	root[k.service_bankruptcies] = ws_.service_bankruptcies;
	// ESCALA §17.13/B2 (port_budget): instrumentacao aditiva. OFF nao cria a
	// chave (status/digest byte-identicos ao de hoje).
	if (sim_core_.port_budget_effective()) {
		Dictionary port_budget;
		port_budget["food_reserve_t"] =
			sim_core_.port_food_reserve_today_t();
		Dictionary blocked;
		for (const auto& row : sim_core_.port_blocked_by_nation()) {
			blocked[String(row.first.c_str())] = row.second;
		}
		port_budget["blocked_by_nation"] = blocked;
		root["port_budget"] = port_budget;
	}
	// ESCALA §19.13 (b2b_v1): instrumentacao aditiva do canal de fluxo.
	// OFF nao cria a chave (status/digest byte-identicos ao de hoje).
	if (sim_core_.b2b_effective()) {
		const auto to_dict = [this](const std::vector<double>& values) {
			Dictionary out;
			const std::size_t count = static_cast<std::size_t>(
				std::max(0, ws_.products));
			const std::size_t limit = std::min(count, values.size());
			for (std::size_t product = 0; product < limit; ++product) {
				if (values[product] == 0.0) {
					continue;  // esparso: zero e' ausencia
				}
				out[String(product_name(static_cast<int>(product)))] =
					values[product];
			}
			return out;
		};
		Dictionary b2b;
		b2b["demand_t"] = to_dict(sim_core_.b2b_demand_today());
		b2b["posted_t"] = to_dict(sim_core_.b2b_posted_today());
		b2b["matched_national_t"] =
			to_dict(sim_core_.b2b_matched_national_today());
		b2b["matched_world_t"] =
			to_dict(sim_core_.b2b_matched_world_today());
		// F1: valor executado (qty x preco pago, CIF) e preco medio por bem.
		// `price_avg` e' derivado (`matched_value / matched_t`); nunca um
		// preco de contrato fixado.
		const std::vector<double>& matched_value =
			sim_core_.b2b_matched_value_today();
		b2b["matched_value"] = to_dict(matched_value);
		const std::vector<double>& matched_national =
			sim_core_.b2b_matched_national_today();
		const std::vector<double>& matched_world =
			sim_core_.b2b_matched_world_today();
		Dictionary price_avg;
		const std::size_t product_count = static_cast<std::size_t>(
			std::max(0, ws_.products));
		for (std::size_t product = 0; product < product_count; ++product) {
			const double national = product < matched_national.size()
				? matched_national[product] : 0.0;
			const double world = product < matched_world.size()
				? matched_world[product] : 0.0;
			const double tons = national + world;
			const double value = product < matched_value.size()
				? matched_value[product] : 0.0;
			if (tons > 1e-9 && value > 0.0) {
				price_avg[String(product_name(
					static_cast<int>(product)))] = value / tons;
			}
		}
		b2b["price_avg"] = price_avg;
		// F1/a2: valor executado por camada e a decomposicao FOB/frete do
		// lote. A soma nacional+mundial fecha `matched_value`; FOB+frete
		// fecha o CIF pago. Sem preco de contrato inventado.
		const std::vector<double>& value_national =
			sim_core_.b2b_matched_value_national_today();
		const std::vector<double>& value_world =
			sim_core_.b2b_matched_value_world_today();
		const std::vector<double>& fob_national =
			sim_core_.b2b_matched_fob_national_today();
		const std::vector<double>& fob_world =
			sim_core_.b2b_matched_fob_world_today();
		const std::vector<double>& freight_national =
			sim_core_.b2b_matched_freight_national_today();
		const std::vector<double>& freight_world =
			sim_core_.b2b_matched_freight_world_today();
		b2b["matched_value_national"] = to_dict(value_national);
		b2b["matched_value_world"] = to_dict(value_world);
		b2b["matched_fob_national"] = to_dict(fob_national);
		b2b["matched_fob_world"] = to_dict(fob_world);
		b2b["matched_freight_national"] = to_dict(freight_national);
		b2b["matched_freight_world"] = to_dict(freight_world);
		Dictionary price_avg_national;
		Dictionary price_avg_world;
		Dictionary matched_fob;
		Dictionary matched_freight;
		Dictionary freight_share;
		for (std::size_t product = 0; product < product_count; ++product) {
			const double national_t = product < matched_national.size()
				? matched_national[product] : 0.0;
			const double world_t = product < matched_world.size()
				? matched_world[product] : 0.0;
			const double national_v = product < value_national.size()
				? value_national[product] : 0.0;
			const double world_v = product < value_world.size()
				? value_world[product] : 0.0;
			if (national_t > 1e-9 && national_v > 0.0) {
				price_avg_national[String(product_name(
					static_cast<int>(product)))] =
					national_v / national_t;
			}
			if (world_t > 1e-9 && world_v > 0.0) {
				price_avg_world[String(product_name(
					static_cast<int>(product)))] =
					world_v / world_t;
			}
			const double fob = (product < fob_national.size()
					? fob_national[product] : 0.0)
				+ (product < fob_world.size()
					? fob_world[product] : 0.0);
			const double freight = (product < freight_national.size()
					? freight_national[product] : 0.0)
				+ (product < freight_world.size()
					? freight_world[product] : 0.0);
			if (fob > 1e-9 || freight > 1e-9) {
				const String key = String(product_name(
					static_cast<int>(product)));
				matched_fob[key] = fob;
				matched_freight[key] = freight;
				if (fob + freight > 1e-9) {
					freight_share[key] = freight / (fob + freight);
				}
			}
		}
		b2b["price_avg_national"] = price_avg_national;
		b2b["price_avg_world"] = price_avg_world;
		b2b["matched_fob"] = matched_fob;
		b2b["matched_freight"] = matched_freight;
		b2b["freight_share"] = freight_share;
		b2b["blocked_port_t"] =
			to_dict(sim_core_.b2b_blocked_port_today());
		b2b["blocked_cash_t"] =
			to_dict(sim_core_.b2b_blocked_cash_today());
		b2b["blocked_cash_value"] =
			to_dict(sim_core_.b2b_blocked_cash_value_today());
		b2b["blocked_fleet_t"] =
			to_dict(sim_core_.b2b_blocked_fleet_today());
		b2b["import_residual_t"] =
			to_dict(sim_core_.b2b_import_residual_today());
		// F5 (t151): bloqueio de caixa do dia POR CIDADE (soma dos produtos).
		Array blocked_city;
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			const double value = index
					< ws_.b2b_blocked_cash_city_value.size()
				? ws_.b2b_blocked_cash_city_value[index] : 0.0;
			if (value <= 1e-9) {
				continue;
			}
			Dictionary row;
			row["id"] = String(ws_.cities[index].id.c_str());
			row["nation"] = String(ws_.cities[index].nation.c_str());
			row["value"] = value;
			row["t"] = index < ws_.b2b_blocked_cash_city_t.size()
				? ws_.b2b_blocked_cash_city_t[index] : 0.0;
			blocked_city.append(row);
		}
		b2b["blocked_cash_city"] = blocked_city;
		root["b2b"] = b2b;
	} else {
		root.erase("b2b");
	}
	// R8.0 (rework.fleet_diag): diagnostico SO LEITURA da frota real x derivada,
	// dono candidato, classe de carga, frete atual x dono real e lotes por
	// modal/classe. OFF nao cria chave nova (status/digest byte-identicos).
	if (ws_.fleet_diag) {
		root["fleet_diag"] = build_fleet_diag();
	} else {
		root.erase("fleet_diag");
	}
	// R8.1 (rework.fleet_entities): inventario dos pools de frota com dono.
	// OFF nao cria chave nova (status/digest byte-identicos).
	if (ws_.fleet_entities) {
		root["fleet_entities"] = build_fleet_entities();
	} else {
		root.erase("fleet_entities");
	}
	// R8.2 etapa 1 (rework.fleet_freight): contadores de leitura do frete pago
	// ao dono da frota. OFF nao cria chave nova.
	if (ws_.fleet_freight) {
		Dictionary ff;
		ff["paid_total"] =
			ogs::port_to_double(ws_.fleet_freight_paid_total);
		Array group_rows;
		for (const ogs::Group& group : ws_.groups) {
			if (group.fleet_freight_total.ticks <= 0) {
				continue;
			}
			Dictionary row;
			row["id"] = String(group.id.c_str());
			row["fleet_freight_total"] =
				ogs::port_to_double(group.fleet_freight_total);
			row["fleet_freight_today"] =
				ogs::port_to_double(group.fleet_freight_today);
			group_rows.append(row);
		}
		ff["groups"] = group_rows;
		Array fleet_rows;
		for (const ogs::FleetEntity& entity : ws_.fleet_pools) {
			if (entity.freight_total.ticks <= 0) {
				continue;
			}
			Dictionary row;
			row["id"] = String(entity.id.c_str());
			row["owner_group_id"] =
				String(entity.owner_group_id.c_str());
			row["freight_total"] =
				ogs::port_to_double(entity.freight_total);
			row["freight_today"] =
				ogs::port_to_double(entity.freight_today);
			fleet_rows.append(row);
		}
		ff["fleets"] = fleet_rows;
		root["fleet_freight"] = ff;
	} else {
		root.erase("fleet_freight");
	}

	// §12.3.9 (R6): OBSERVABILIDADE do credito de CAPACIDADE e dos pools que o
	// estrangulavam. Antes o QA so' tinha evidencia indireta: `spendable_cash`
	// e `working_capital_reserve` nao eram serializados. Agregados por dia:
	//   * granted/count/repaid/defaults/outstanding do emprestimo de reabertura;
	//   * soma de `spendable_cash` e da reserva de giro dos grupos;
	//   * recusas por motivo (nunca se emite emprestimo "para ver").
	{
		Dictionary reopen;
		reopen["granted"] = ws_.reopen_credit_granted;
		reopen["count"] = ws_.reopen_credit_count;
		reopen["repaid"] = ws_.reopen_credit_repaid;
		reopen["defaults"] = ws_.reopen_credit_defaults;
		double outstanding_total = 0.0;
		double spendable_total = 0.0;
		double reserve_total = 0.0;
		for (const Group& group : ws_.groups) {
			outstanding_total += std::max(0.0,
				group.credit_reopen_outstanding);
			spendable_total += std::max(0.0, group.spendable_cash());
			reserve_total += std::max(0.0, group.working_capital_reserve());
		}
		reopen["outstanding"] = outstanding_total;
		reopen["spendable_cash_total"] = spendable_total;
		reopen["working_capital_reserve_total"] = reserve_total;
		{
			// §12.3.9 (R6-diag): HEADROOM AGREGADO dos bancos presentes. O
			// gate capcred mediu `capital_ratio` 10,38% contra alvo 15,5% e
			// hipotetizou capacidade zero; aqui a folga de capital e de
			// liquidez (as duas parcelas de `bank::capacity`) e' medida e
			// serializada por dia, sem mudar regra. Sem `rework.banks.deposits`
			// a capacidade e' irrestrita e as somas ficam 0 (bandeira abaixo).
			const BanksRework& br = ws_.banks_rework;
			const bool banks_on = br.enabled && br.deposits;
			double equity_total = 0.0;
			double loans_total = 0.0;
			double capital_headroom_total = 0.0;
			double liquidity_headroom_total = 0.0;
			double capacity_total = 0.0;
			int banks_present = 0;
			int banks_with_capacity = 0;
			for (const auto& row : ws_.banks) {
				const Bank& bank = row.second;
				if (bank.name_status != "present"
						|| !bank.absorbed_into.empty()) {
					continue;
				}
				++banks_present;
				const double bank_equity = bank::equity(bank);
				equity_total += bank_equity;
				loans_total += std::max(0.0, port_to_double(bank.loans));
				if (!banks_on) {
					continue;
				}
				const double target = bank.capital_ratio_target > 0.0
					? bank.capital_ratio_target : br.dividend_target_ratio;
				const double min_reserve = std::max(0.0,
					br.liquidity_min_reserve_ratio);
				const double capital_hr = target > 1e-9
					? std::max(0.0, bank_equity / target
						- std::max(0.0,
						port_to_double(bank.loans))) : 1e18;
				const double liquidity_hr = min_reserve > 1e-9
					? std::max(0.0, std::max(0.0,
						port_to_double(bank.cash)) / min_reserve
						- bank::total_deposits(bank)) : 1e18;
				const double cap = std::min(capital_hr, liquidity_hr);
				if (cap > 1e-9) {
					++banks_with_capacity;
				}
				// 1e18 e' o sentinela de "irrestrito": nao somar em JSON.
				if (capital_hr < 1e17) {
					capital_headroom_total += capital_hr;
				}
				if (liquidity_hr < 1e17) {
					liquidity_headroom_total += liquidity_hr;
				}
				if (cap < 1e17) {
					capacity_total += cap;
				}
			}
			reopen["banks_present"] = banks_present;
			reopen["banks_rework_on"] = banks_on;
			reopen["banks_with_capacity"] = banks_with_capacity;
			reopen["bank_equity_total"] = equity_total;
			reopen["bank_loans_total"] = loans_total;
			reopen["bank_capital_ratio_mean"] = loans_total > 1e-9
				? equity_total / loans_total : 0.0;
			reopen["bank_capital_headroom_total"] = capital_headroom_total;
			reopen["bank_liquidity_headroom_total"] =
				liquidity_headroom_total;
			reopen["bank_capacity_total"] = capacity_total;
		}
		{
			// §12.3.9 (R6-diag): BREAKDOWN DE CAIXA dos grupos donos de mina
			// de FOSFATO hibernada. O gate capcred viu `spendable_cash_total`
			// cair de 3,29 M para 0,28 M enquanto a reserva de giro "bruta"
			// somava 964,9 M. A reserva EFETIVA e' `min(bruta, cap x liquido)`;
			// so' assim se distingue "a reserva prende o caixa" de "o caixa nao
			// existe e a reserva bruta e' ficticia". Nao ha earmark separado de
			// dividendo/manutencao/expansao no nucleo: as unicas travas sao a
			// reserva de giro e o earmark do credito do dia.
			int phosphate_index = -1;
			for (std::size_t index = 0; index < ws_.product_names.size();
					++index) {
				if (ws_.product_names[index] == "phosphate") {
					phosphate_index = static_cast<int>(index);
					break;
				}
			}
			const auto group_id_of_owner = [](const std::string& owner) {
				static const std::string national = "national:";
				static const std::string foreign = "foreign:";
				if (owner.rfind(national, 0) == 0) {
					return owner.substr(national.size());
				}
				if (owner.rfind(foreign, 0) == 0) {
					std::string id = owner.substr(foreign.size());
					const std::size_t at = id.find('@');
					if (at != std::string::npos) {
						id = id.substr(0, at);
					}
					return id;
				}
				return std::string();
			};
			std::vector<std::string> phos_owners;
			int phos_buildings = 0;
			if (phosphate_index >= 0) {
				for (const Building& building : ws_.buildings) {
					if (!building.mothballed
							|| building.output_product != phosphate_index) {
						continue;
					}
					++phos_buildings;
					const std::string id = group_id_of_owner(building.owner);
					if (id.empty()) {
						continue;
					}
					if (std::find(phos_owners.begin(), phos_owners.end(), id)
							== phos_owners.end()) {
						phos_owners.push_back(id);
					}
				}
			}
			double p_cash = 0.0;
			double p_liquid = 0.0;
			double p_reserve_raw = 0.0;
			double p_reserve_effective = 0.0;
			double p_credit_earmark = 0.0;
			double p_spendable = 0.0;
			int p_groups = 0;
			for (const std::string& id : phos_owners) {
				const auto found = ws_.group_lookup.find(id);
				if (found == ws_.group_lookup.end() || found->second < 0
						|| found->second
							>= static_cast<int>(ws_.groups.size())) {
					continue;
				}
				const Group& group = ws_.groups[
					static_cast<std::size_t>(found->second)];
				if (group.id != id) {
					continue;
				}
				++p_groups;
				const double liquid = std::max(0.0, group.liquid_cash());
				const double raw = std::max(0.0,
					group.working_capital_reserve());
				p_cash += std::max(0.0, port_to_double(group.cash));
				p_liquid += liquid;
				p_reserve_raw += raw;
				p_reserve_effective += std::max(0.0,
					std::min(raw, kGroupReserveCashCapFrac * liquid));
				if (group.credit_reopen_day == ws_.day) {
					p_credit_earmark += std::max(0.0,
						group.credit_reopen_today);
				}
				p_spendable += std::max(0.0, group.spendable_cash());
			}
			reopen["phos_hibernated_buildings"] = phos_buildings;
			reopen["phos_owner_groups"] = p_groups;
			reopen["phos_cash_total"] = p_cash;
			reopen["phos_liquid_total"] = p_liquid;
			reopen["phos_reserve_raw_total"] = p_reserve_raw;
			reopen["phos_reserve_effective_total"] = p_reserve_effective;
			reopen["phos_credit_earmark_total"] = p_credit_earmark;
			reopen["phos_spendable_total"] = p_spendable;
		}
		Array refused;
		for (const auto& row : ws_.reopen_credit_refused) {
			Dictionary entry;
			entry["reason"] = String(row.first.c_str());
			entry["count"] = row.second;
			refused.append(entry);
		}
		reopen["refused"] = refused;
		// §12.6.3-C (R6): FUNDO de capitalizacao do banco publico. Serie
		// diaria = os campos de FLUXO do dia (`fund_today`, `fund_today_events`)
		// que o harness grava por dia + o estoque acumulado e o uso do teto de
		// 0,25% do PIB. `tesouro_teto` aparece em `refused` quando um teto
		// barrou a capitalizacao (nada mutado).
		reopen["fund_enabled"] = ws_.banks_rework.capacity_fund;
		reopen["fund_allocated"] = ws_.capacity_fund_allocated;
		reopen["fund_treasury_paid"] = ws_.capacity_fund_treasury;
		reopen["fund_debt_raised"] = ws_.capacity_fund_debt;
		reopen["fund_events"] = ws_.capacity_fund_events;
		reopen["fund_today"] = ws_.capacity_fund_today;
		reopen["fund_today_events"] = ws_.capacity_fund_events_today;
		double fund_stock = 0.0;
		double fund_gdp = 0.0;
		Array fund_nations;
		for (const auto& row : ws_.capacity_fund_stock) {
			const double gdp = bank_crisis::nation_gdp(ws_, row.first);
			fund_stock += row.second;
			fund_gdp += gdp;
			Dictionary entry;
			entry["nation"] = String(row.first.c_str());
			entry["stock"] = row.second;
			entry["today"] = ws_.capacity_fund_nation_today.count(row.first)
				? ws_.capacity_fund_nation_today.at(row.first) : 0.0;
			entry["gdp"] = gdp;
			entry["pct_gdp"] = gdp > 1e-9 ? row.second / gdp : 0.0;
			fund_nations.append(entry);
		}
		reopen["fund_stock_total"] = fund_stock;
		reopen["fund_pct_gdp"] =
			fund_gdp > 1e-9 ? fund_stock / fund_gdp : 0.0;
		reopen["fund_nations"] = fund_nations;
		root["reopen_credit"] = reopen;
	}

	// §13.3.7 (R6): OBSERVABILIDADE do credito de SAFRA (custeio). Bloco
	// aditivo; com a feature nunca ligada/estado zerado o status fica
	// byte-identico ao anterior (I6). Volumes em unidades para leitura.
	{
		bool has_state = ws_.bank_seasonal_credit_enabled
			|| ws_.seasonal_credit_granted.ticks > 0
			|| ws_.seasonal_credit_refunded.ticks > 0
			|| ws_.seasonal_credit_repaid.ticks > 0
			|| ws_.seasonal_credit_count > 0
			|| ws_.seasonal_credit_defaults > 0
			|| ws_.seasonal_credit_day >= 0
			|| !ws_.seasonal_credit_per_nation_today.empty()
			|| !ws_.seasonal_credit_refused.empty();
		for (const City& city : ws_.cities) {
			if (!city.agri_seasonal_credit_room.empty()) {
				has_state = true;
				break;
			}
		}
		if (has_state) {
			Dictionary seasonal;
			seasonal["enabled"] = ws_.bank_seasonal_credit_enabled;
			seasonal["granted"] =
				port_to_double(ws_.seasonal_credit_granted);
			seasonal["count"] = ws_.seasonal_credit_count;
			seasonal["refunded"] =
				port_to_double(ws_.seasonal_credit_refunded);
			seasonal["repaid"] =
				port_to_double(ws_.seasonal_credit_repaid);
			seasonal["defaults"] = ws_.seasonal_credit_defaults;
			double outstanding_total = 0.0;
			for (const Group& group : ws_.groups) {
				outstanding_total += std::max(0.0,
					port_to_double(group.credit_season_outstanding));
			}
			seasonal["outstanding"] = outstanding_total;
			double stamp_total = 0.0;
			for (const City& city : ws_.cities) {
				for (const City::SeasonalCreditGrant& grant
						: city.agri_seasonal_credit_room) {
					stamp_total += std::max(0.0,
						port_to_double(grant.room));
				}
			}
			seasonal["stamp_room"] = stamp_total;
			Dictionary refused;
			for (const auto& row : ws_.seasonal_credit_refused) {
				if (!row.first.empty() && row.second > 0) {
					refused[String(row.first.c_str())] = row.second;
				}
			}
			seasonal["refused"] = refused;
			root["seasonal_credit"] = seasonal;
		} else {
			root.erase("seasonal_credit");
		}
	}

	// CabeÃ§alho: os contÃªineres sÃ£o pendurados no dicionÃ¡rio UMA vez; a partir
	// daÃ­ sÃ³ sÃ£o redimensionados/reescritos no lugar.
	if (!cache.header_filled) {
		cache.products.resize(ws_.products);
		for (int index = 0; index < ws_.products; ++index) {
			cache.products[index] = String(product_name(index));
		}
		cache.tot_produced.resize(ws_.products);
		cache.tot_consumed.resize(ws_.products);
		cache.tot_produced_today.resize(ws_.products);
		cache.tot_consumed_today.resize(ws_.products);
		root[k.capital_cost_per_capacity] = kCapitalPerCapacity;
		root[k.products] = cache.products;
		root[k.cities] = cache.cities;
		root[k.ports] = cache.ports;
		root[k.trade_orders] = cache.orders;
		root[k.nations] = cache.nations;
		root[k.currencies] = cache.currencies;
		root[k.tariffs] = cache.tariffs;
		root[k.invariant_violations] = cache.violations;
		root[k.market_totals] = cache.market_totals;
		root[k.produced_total] = cache.tot_produced;
		root[k.consumed_total] = cache.tot_consumed;
		root[k.produced_today] = cache.tot_produced_today;
		root[k.consumed_today] = cache.tot_consumed_today;
		root[k.light] = cache.light;
		cache.header_filled = true;
	}

	cache.violations.resize(ws_.invariant_violations.size());
	for (std::size_t index = 0; index < ws_.invariant_violations.size(); ++index) {
		cache.violations[index] = String(ws_.invariant_violations[index].c_str());
	}

	// Carga em trÃ¢nsito por cidade numa passada Ãºnica. Antes, cada cidade
	// varria TODAS as cargas do mundo (O(cidades Ã— cargas) por dia).
	// A4: mesma passada Ãºnica do status, agora em `compute_in_transit`.
	compute_in_transit(cache.in_transit_by_city);
	OGS_SIM_PHASE_LAP(3);

	// Totais do sistema por produto â€” a mesma soma que a IA fazia em GDScript
	// sobre `cities[]` (858 cidades Ã— 21 mercados, ~13 ms no frame da virada).
	// Aqui Ã© uma passada de doubles na memÃ³ria do nÃºcleo, na thread do tick.
	cache.tot_surplus.resize(ws_.products);
	cache.tot_sold.resize(ws_.products);
	cache.tot_demand.resize(ws_.products);
	for (int product = 0; product < ws_.products; ++product) {
		cache.tot_surplus[product] = 0.0;
		cache.tot_sold[product] = 0.0;
		cache.tot_demand[product] = 0.0;
	}
	// Soma sÃ³ os valores positivos, na ordem das cidades: idÃªntico (bit a bit)
	// ao laÃ§o que o `PrivateInvestor.prepare_totals` fazia.
	for (const City& city : ws_.cities) {
		for (int product = 0; product < ws_.products; ++product) {
			const Market& market = city.markets[product];
			if (market.surplus > 0.0) {
				cache.tot_surplus[product] += market.surplus;
			}
			if (market.sold > 0.0) {
				cache.tot_sold[product] += market.sold;
			}
			// F3: a IA usa este agregado como "existe demanda corrente no
			// sistema". Com bens finais ainda sem produtor, `demand` (compras
			// realizadas) Ã© zero e sÃ³ `desired` carrega a necessidade das POPs â€”
			// publicar `desired` permite a fÃ¡brica nascer onde hÃ¡ demanda real.
			if (market.desired > 0.0) {
				cache.tot_demand[product] += market.desired;
			}
		}
	}
	// Packed arrays sÃ£o COW: depois de mutar o buffer da cache, o dicionÃ¡rio
	// precisa receber a referÃªncia de novo (senÃ£o o consumidor lÃª o dia anterior).
	cache.market_totals[k.surplus] = cache.tot_surplus;
	cache.market_totals[k.sold] = cache.tot_sold;
	cache.market_totals[k.demand] = cache.tot_demand;

	// Sinais leves por cidade (S7-c): arrays planos para a varredura diÃ¡ria da
	// IA (mercados, POP e incumbentes) â€” o detalhe pesado por cidade fica sob
	// demanda em get_city_status(id) na prÃ³xima fatia.
	fill_light_signals(cache);

	cache.cities.resize(ws_.cities.size());
	cache.city_slots.resize(ws_.cities.size());
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		StatusCitySlot& slot = cache.city_slots[city_index];
		fill_city_status(city_index, slot,
			cache.in_transit_by_city[city_index], false);
		cache.cities[city_index] = slot.dict;
	}
	OGS_SIM_PHASE_LAP(0);

	// Portos (modo mundo) para o minimapa e o mundo 3D. A4: o mesmo cÃ³digo
	// atende `get_ports()`.
	build_ports(cache);

	// Pedidos de comÃ©rcio do Ãºltimo tick (comboios 3D e HUD). A4: o mesmo
	// cÃ³digo atende `get_trade_orders()`.
	build_orders(cache);
	OGS_SIM_PHASE_LAP(1);

	// NaÃ§Ãµes agregadas (telas de polÃ­tica/economia). A4: o mesmo cÃ³digo
	// atende `get_nation_rows()`/`get_nation_status(tag)`.
	if (labor_snapshot_day_ < 0) {
		capture_nation_labor();
	}
	build_nations(cache, cache.in_transit_by_city);

	for (int index = 0; index < ws_.products; ++index) {
		cache.tot_produced[index] = ws_.produced[index];
		cache.tot_consumed[index] = ws_.consumed_total[index];
		cache.tot_produced_today[index] = ws_.produced_today[index];
		cache.tot_consumed_today[index] = ws_.consumed_today[index];
	}
	// F5: moedas e tarifas para a UI da F6. A4: o mesmo cÃ³digo atende
	// `get_currencies()`/`get_tariffs()`.
	build_currencies(cache);
	build_tariffs(cache);
	OGS_SIM_PHASE_LAP(2);
	status_live_ = slot_index;
	status_built_day_ = ws_.day;
	return root;
}
} // namespace godot
