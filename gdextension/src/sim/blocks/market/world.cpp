// Mercado: camada mundial de matching (F8.2 — separação de `trade.cpp` em
// `food_trade.cpp`, `goods_trade.cpp`, `national.cpp` e `world.cpp`).
// `SimCore::phase_world` e `SimCore::trade_world` movidas byte-idênticas de
// `trade.cpp`: nenhuma linha do corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"

#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {

void SimCore::phase_world() {
	trade_world();
}

void SimCore::trade_world() {
	// R3c - camada mundial de matching (`rework.external.world_trade`).
	//
	// Roda DEPOIS de `trade_national` e ANTES de `phase_raw`: o que a nacao ja
	// resolveu internamente nao volta; o residuo exportavel de uma cidade
	// atende a demanda insatisfeita de uma cidade de OUTRA nacao. O fantasma
	// nao participa (`phase_raw` bloqueia a demanda externa com a flag).
	//
	// Determinismo: chaves inteiras, `std::map` ordenado e `stable_sort` com
	// desempate completo (custo entregue; nacao vendedora; cidade vendedora).
	// Bonus de permanencia declarado: o fornecedor de ontem tem 1% de vantagem
	// na ORDENACAO (nao no preco pago).
	//
	// Liquidacao: caixa REAL do comprador (`firm_sub` + claim sacavel, via
	// `trade_firm_room(true)`), sem governo e sem divida implicita. O vendedor
	// recebe os bens em `firm_receive`; o frete segue `settle_freight` (R3b:
	// setor privado da origem com `freight_owner`). Tarifa = 0 nesta fase
	// (gancho politico), entao o CIF medido e FOB + frete.
	if (!ws_.external_rework.world_trade) {
		return;  // OFF: no-op bit-identico ao R3b
	}
	if (ws_.cities.empty() || ws_.products <= 0) {
		return;
	}
	ws_.world_price.ensure(ws_.products);
	// Mesmo piso da camada nacional (§13.10/§17, Maslow): com o combo G4 a
	// camada mundial para na sobra do teto medida pelo plano do dia — a
	// reserva de comida derivada nunca e' consumida pelas camadas de insumo.
	const bool combo = ws_.day0_goods && ws_.day0_realistic
		&& ws_.basket_reanchor;
	if (combo && !port_budget_on()) {
		ensure_shipment_plan();
	}
	if (port_budget_on()) {
		ensure_port_food_reserve();
	}
	const std::size_t shipment_cap = port_budget_on()
		? fleet_iteration_guard()
		: (combo ? shipment_plan_world_cap_ : kMaxShipmentsPerDayShared);
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);

	// 1. Necessidade diaria das construcoes locais (mesma conta do
	// `trade_goods` e do `trade_national`; R4b-0: helper unico).
	const std::vector<double> city_demand = city_input_demand();

	// 2. Transito a caminho da cidade, por produto (inclui a camada nacional).
	std::vector<double> in_transit(city_demand.size(), 0.0);
	for (const Shipment& shipment : ws_.in_transit) {
		const auto found = ws_.city_lookup.find(shipment.to_city);
		if (found == ws_.city_lookup.end()) {
			continue;
		}
		const std::size_t offset =
			static_cast<std::size_t>(found->second) * n_products
			+ static_cast<std::size_t>(shipment.product);
		if (offset < in_transit.size()) {
			in_transit[offset] += shipment.amount;
		}
	}

	// 3. Porto nacional de cada cidade (mesma nacao + massa de terra).
	std::vector<int> city_port(city_count, -1);
	std::vector<double> city_to_port_dist(city_count, 0.0);
	if (!ws_.ports.empty()) {
		std::unordered_map<std::string, std::vector<int>> ports_by_region;
		ports_by_region.reserve(ws_.ports.size() * 2);
		for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
			const Port& port = ws_.ports[pi];
			ports_by_region[port.nation + '\n' + port.landmass]
				.push_back(static_cast<int>(pi));
		}
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const City& city = ws_.cities[ci];
			const auto found = ports_by_region.find(city.nation + '\n'
				+ city.landmass);
			if (found == ports_by_region.end()) {
				continue;
			}
			int best_port = -1;
			double best_distance = 0.0;
			for (const int pi : found->second) {
				const double distance = distance_km(
					city.center, ws_.ports[static_cast<std::size_t>(pi)].center);
				if (best_port < 0 || distance < best_distance) {
					best_port = pi;
					best_distance = distance;
				}
			}
			city_port[ci] = best_port;
			city_to_port_dist[ci] = best_distance;
		}
	}

	struct WorldBuyer {
		int city_index;
		double gap;
		double daily;
	};
	struct WorldSeller {
		int city_index;
		double sellable;
	};

	OfferLadderParams ladder_params;
	ladder_params.price_source = OfferPriceSource::Market;
	ladder_params.scope = OfferScope::CrossNation;
	ladder_params.apply_tariff = false;
	ladder_params.supplier_bonus = true;
	ShipmentParams shipment_params;
	shipment_params.check_capacity = true;
	shipment_params.cap_by_payable = true;
	shipment_params.payment = ShipmentPaymentMode::FirmOnly;
	shipment_params.reconcile_to_paid = false;
	shipment_params.freight_from_unit = true;
	shipment_params.freight_channel = ShipmentFreightChannel::SettleFreight;
	shipment_params.order_freight_from_legs = true;
	// B2: a camada mundial so' usa `resto_p - r_p` do cais.
	shipment_params.respect_food_reserve = port_budget_on();

	std::size_t shipments = static_cast<std::size_t>(
		std::max(0, ws_.shipments_today));
	// ESCALA §19.13 (b2b_v1): o residuo do contrato depois da camada nacional,
	// ainda antes do spot mundial. O caixa aqui e' o de firmas (R3c).
	trade_b2b_contracts(true, shipment_cap, shipments, city_demand,
		in_transit, city_port, city_to_port_dist);
	const std::size_t shipments_start = shipments;
	for (int product = 0; product < ws_.products; ++product) {
		if (food_calories(product) > 0.0) {
			continue;  // cesta alimentar: `trade_food` (prioridade de fase)
		}
		const std::string& product_id =
			ws_.product_names[static_cast<std::size_t>(product)];
		std::vector<WorldBuyer> buyers;
		std::vector<WorldSeller> sellers;
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			const double daily = city_demand[offset];
			const Market& market = ws_.cities[ci].markets[product];
			const double stock = std::max(0.0, market.stock);
			if (daily > 1e-9) {
				const double target = daily * ws_.inventory_cover_days;
				const double gap = target - (stock + in_transit[offset]);
				if (gap > 1e-9) {
					buyers.push_back({static_cast<int>(ci), gap, daily});
				}
			}
			const double sellable = ws_.b2b_allocation
				? stock - b2b_allocation_sell_reserve(city_demand, ci,
					product)
				: stock - daily;
			if (sellable > 1e-9 && market.price > 0.0) {
				sellers.push_back({static_cast<int>(ci), sellable});
			}
		}
		if (buyers.empty() || sellers.empty()) {
			continue;
		}
		// Compradores com menor cobertura relativa primeiro; empate por
		// indice de cidade (ordem estavel, sem hash).
		std::stable_sort(buyers.begin(), buyers.end(),
			[](const WorldBuyer& left, const WorldBuyer& right) {
				const double left_ratio = left.gap / std::max(1e-9, left.daily);
				const double right_ratio = right.gap / std::max(1e-9, right.daily);
				if (left_ratio != right_ratio) {
					return left_ratio > right_ratio;
				}
				return left.city_index < right.city_index;
			});
		for (WorldBuyer& buyer : buyers) {
			if (shipments >= shipment_cap) {
				break;
			}
			City& buyer_city = ws_.cities[static_cast<std::size_t>(buyer.city_index)];
			const int buyer_port_index =
				city_port[static_cast<std::size_t>(buyer.city_index)];
			double remaining = std::max(0.0, buyer.gap);
			if (remaining <= 1e-9) {
				continue;
			}
			ws_.r3.note_coverage_posted(true, product, remaining);
			const std::string supplier_key = buyer_city.nation + "|" + product_id;
			std::string last_supplier;
			const auto last_found = ws_.world_price.last_supplier.find(supplier_key);
			if (last_found != ws_.world_price.last_supplier.end()) {
				last_supplier = last_found->second;
			}
			std::vector<int> seller_indices;
			seller_indices.reserve(sellers.size());
			for (const WorldSeller& seller_row : sellers) {
				seller_indices.push_back(seller_row.city_index);
			}
			// `saw_foreign_seller` preserva a declaracao de `unserved` mesmo
			// quando nenhum vendedor estrangeiro tem oferta valida no dia.
			bool saw_foreign_seller = false;
			for (const WorldSeller& seller_row : sellers) {
				if (seller_row.city_index == buyer.city_index) {
					continue;
				}
				if (ws_.cities[static_cast<std::size_t>(seller_row.city_index)]
						.nation != buyer_city.nation) {
					saw_foreign_seller = true;
					break;
				}
			}
			std::vector<ArbOffer> offers;
			ladder_params.last_supplier = last_supplier;
			build_offer_ladder(product, buyer.city_index, city_demand,
				city_port, city_to_port_dist, seller_indices,
				ladder_params, offers);
			if (offers.empty()) {
				if (saw_foreign_seller) {
					ws_.world_price.note_unserved(product, remaining);
					if (ws_.r3.enabled) {
						ws_.r3.note("world_unserved", buyer_city.nation, remaining);
					}
				}
				continue;
			}
			if (ws_.r3.enabled) {
				ws_.r3.note("world_demand", buyer_city.nation, remaining);
			}
			for (const ArbOffer& offer : offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				City& seller = ws_.cities[static_cast<std::size_t>(
					offer.seller_index)];
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * n_products
					+ static_cast<std::size_t>(product);
				const double sellable = ws_.b2b_allocation
					? std::max(0.0,
						seller.markets[product].stock
							- b2b_allocation_sell_reserve(city_demand,
								static_cast<std::size_t>(
									offer.seller_index),
								product))
					: std::max(0.0,
						seller.markets[product].stock
							- city_demand[seller_offset]);
				if (sellable <= 1e-9) {
					continue;
				}
				const double amount = std::min(remaining, sellable);
				if (amount <= 1e-9) {
					continue;
				}
				const ArbShipmentResult settled = settle_shipment(product,
					buyer.city_index, offer.seller_index, offer, amount,
					city_port[static_cast<std::size_t>(offer.seller_index)],
					buyer_port_index, shipment_params);
				if (!settled.settled) {
					continue;
				}
				remaining -= settled.amount;
				ws_.r3.note_coverage_matched(true, product, settled.amount);
				++shipments;
			}
		}
	}
	ws_.shipments_today = static_cast<int>(shipments);
	// Medicao (so com a sonda): embarques de bens da camada MUNDIAL no dia
	// (delta desta camada; `shipments` e' cumulativo desde `trade_food`).
	ws_.r3.note("shipments_world", "",
		static_cast<double>(shipments - shipments_start));
}

}  // namespace ogs
