// F3.2 (blocos) — sim/blocks/logistics/arrival.cpp: chegada das cargas em
// trânsito e a fase de frota do dia. Movido VERBATIM de `logistics.cpp`;
// nenhuma regra, ordem ou número mudou. Portos em ports.cpp e a frota em
// fleets.cpp.
#include "logistics_internal.h"

#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_core.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

using ogs::logistics_detail::safe_nonneg;

namespace ogs {

void SimCore::phase_arrival() {
	OGS_SIM_PHASE_BEGIN();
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
			// R8.5 iteracao 3 (rework.fleet_replacement_signal): embarque de
			// compra internacional de veiculo pelo pool (canal B2B mundial).
			// O CIF ja' foi pago na liquidacao; na chegada o veiculo entra no
			// pool dono e no agregado nacional (nao no mercado da cidade), com
			// o mesmo atrito/saude legado. Sem pool encontrado (save editado)
			// cai no destino legado para nao perder massa.
			bool delivered_to_pool = false;
			if (!shipment.fleet_pool_id.empty()) {
				int modal = -1;
				for (FleetEntity& pool : ws_.fleet_pools) {
					if (pool.id != shipment.fleet_pool_id) {
						continue;
					}
					if (pool.modal == "truck") {
						modal = 0;
					} else if (pool.modal == "ship") {
						modal = 1;
					} else if (pool.modal == "plane") {
						modal = 2;
					}
					if (modal < 0) {
						break;
					}
					pool.vehicles += shipment.amount;
					const auto fleet_found = ws_.fleets.find(pool.nation);
					if (fleet_found != ws_.fleets.end()) {
						Fleet& fleet = fleet_found->second;
						if (modal == 0) {
							fleet.trucks += shipment.amount;
						} else if (modal == 1) {
							fleet.ships += shipment.amount;
						} else {
							fleet.planes += shipment.amount;
						}
						fleet.vehicles_bought_total += shipment.amount;
						fleet.vehicles_bought_abroad_total +=
							shipment.amount;
					}
					delivered_to_pool = true;
					break;
				}
			}
			if (!delivered_to_pool) {
				if (City* city = find_city(shipment.to_city)) {
					city->markets[shipment.product].stock +=
						shipment.amount;
					city->agri_arrived[shipment.product] += shipment.amount;
				}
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
	if (ws_.fleet_entities && ws_.fleet_pools.empty()) {
		init_fleet_entities();
	}
	// R8.4 iteracao 2: virada do mes (dia 31, 61, 91...) rola as baixas do
	// mes corrente para o alvo rolling da reserva diaria de capex.
	if (ws_.fleet_acquisition && ws_.day > 1 && ws_.day % 30 == 1) {
		fleet_capex_reserve_advance_month();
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
			// R8.4 iteracao 2: com a aquisicao ON, registra as baixas do mes
			// corrente por pool (o pool espelha o agregado antes do sync
			// desta fase) para o alvo rolling da reserva diaria de capex.
			if (ws_.fleet_acquisition && ws_.fleet_entities) {
				for (FleetEntity& pool : ws_.fleet_pools) {
					if (pool.nation != nation) {
						continue;
					}
					pool.month_baixas += std::max(0.0, pool.vehicles)
						* kFleetAttritionMonth;
				}
			}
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
			// R8.3 etapa 1 (rework.fleet_acquisition): com ON a aquisicao de
			// veiculos sai do orcamento publico/private_pay legado e passa a
			// ser do grupo dono do pool (caixa do grupo -> vendedor), no
			// passo diario `fleet_acquisition_step` abaixo. Combustivel e
			// pecas seguem no caminho legado nesta sub-leva. OFF bit a bit.
			if (!ws_.fleet_acquisition) {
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
	}
	// R8.3 etapa 1 (rework.fleet_acquisition): aquisicao diaria pelo grupo
	// dono do pool (no-op com a flag OFF). Roda antes do reset dos medidores
	// do dia para ler `queue_today`; o sync do fim da fase espelha o atrito/
	// health e os veiculos comprados no pool.
	if (ws_.fleet_acquisition) {
		fleet_acquisition_step();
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
	// R8.1: a manutencao mensal e o reset diario passam pelo dono (pool de
	// frota) na sombra: os pools sao atualizados a partir do mesmo agregado
	// nacional que `fleet_capacity_scale` le (zero dinheiro novo).
	if (ws_.fleet_entities) {
		sync_fleet_entities();
	}
}
} // namespace ogs
