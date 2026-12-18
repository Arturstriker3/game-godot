// Mercado: camada nacional — plano de embarque e matching doméstico (F8.2 —
// separação de `trade.cpp` em `food_trade.cpp`, `goods_trade.cpp`,
// `national.cpp` e `world.cpp`). `SimCore::phase_national`,
// `SimCore::ensure_shipment_plan` e `SimCore::trade_national` movidas
// byte-idênticas de `trade.cpp`: nenhuma linha do corpo foi reescrita.
#include "../../sim_core.h"
#include "market_internal.h"

#include "../../profiling.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {

using market_detail::kFoodPlanSlack;

namespace {
// §17.12 leva A (candidata 3): partilha DERIVADA da sobra do teto entre a
// camada nacional e a mundial. A nacional serve o deficit que a propria nacao
// consegue cobrir (`min(oferta vendavel, deficit)` por produto/nacao); a
// mundial serve o que sobra desse deficit (`max(0, deficit - oferta)`), que e'
// exatamente a "demanda nao-atendivel localmente". Nada de constante nova: os
// dois numeros saem do estado do dia (mesma conta de
// `trade_national`/`trade_world`: `city_input_demand` + estoque + transito).
struct LayerDemandTons {
	double national = 0.0;
	double world = 0.0;
};

}  // namespace

void SimCore::phase_national() {
	trade_national();
}

void SimCore::ensure_shipment_plan() {
	// §17.12 leva A (candidatas 3 e 4). O teto global de 1024 NAO muda
	// (candidata 1 fica para a leva B); o que muda e' COMO ele e' partido:
	// a comida reserva o volume de importacao do dia e a sobra vai para
	// nacional x mundial na proporcao do que cada uma consegue atender.
	const bool combo = ws_.day0_goods && ws_.day0_realistic
		&& ws_.basket_reanchor;
	if (!combo) {
		return;
	}
	if (shipment_plan_day_ == ws_.day) {
		return;  // plano do dia ja' calculado (a nacional roda 2x por dia)
	}
	shipment_plan_day_ = ws_.day;
	const std::size_t shared = kMaxShipmentsPerDayShared;
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);

	// 1. Posicao alimentar que o `trade_food` vai encontrar. O `trade_food`
	// roda em `phase_trade`, DEPOIS de `phase_income` consumir a refeicao do
	// dia; aqui (4c-bis, logo apos a producao) o estoque ainda tem essa
	// refeicao. Descontar um dia de necessidade reproduz a posicao da fase —
	// declarado, sem numero novo.
	std::vector<double> food_ge(city_count, 0.0);
	for (std::size_t i = 0; i < city_count; ++i) {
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
	// Necessidade fisica do dia pela POPULACAO — a mesma conta do portao de
	// comida (`population x kNeedPerCapita`). O campo `pop.need` NAO serve
	// aqui: o `phase_reset` o zera antes desta fase, entao le-lo dava zero e a
	// reserva nascia so' com a folga (8); a comida ficava com as sobras do
	// teto e TWN/XKX/LCA zeravam no d10 (sonda goods_flow_on10). Sem cesta
	// alimentar no mundo (fixtures), nao ha' comida a reservar.
	const bool has_food_basket = !ws_.food_products.empty();
	double food_need_ge = 0.0;
	double food_sellable_ge = 0.0;
	for (std::size_t i = 0; i < city_count; ++i) {
		const City& city = ws_.cities[i];
		const double need_ge = has_food_basket
			? city.simulation_population * kNeedPerCapita : 0.0;
		const double after_meal = std::max(0.0, food_ge[i] - need_ge);
		food_sellable_ge += std::max(0.0, after_meal - need_ge);
		food_need_ge += std::max(0.0,
			need_ge * ws_.inventory_cover_days - after_meal);
	}
	// Reserva: volume importavel do dia (a NECESSIDADE medida) / lote medio do
	// porto. `kPortBaseTons` e' a capacidade-base do cais ja' declarada
	// (logistics), usada aqui como lote medio — nenhuma constante nova. A
	// folga pequena reusa `kFoodPlanSlack` (mesma folga do plano de comida).
	const double importable = food_need_ge;
	std::size_t reserve = 0;
	if (importable > 1e-9) {
		reserve = static_cast<std::size_t>(
			std::ceil(importable / kPortBaseTons));
	}
	reserve = std::min(shared, reserve
		+ static_cast<std::size_t>(kFoodPlanSlack));
	shipment_plan_food_reserve_ = reserve;

	// 2. Demanda de insumo industrial por camada (mesma conta das camadas:
	// necessidade diaria das construcoes + estoque + transito).
	const std::vector<double> city_demand = city_input_demand();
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
	LayerDemandTons demand;
	for (int product = 0; product < ws_.products; ++product) {
		if (food_calories(product) > 0.0) {
			continue;  // cesta alimentar: `trade_food`
		}
		std::map<std::string, std::array<double, 2>> by_nation;
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const City& city = ws_.cities[ci];
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			const double daily = city_demand[offset];
			const double stock = std::max(0.0, city.markets[product].stock);
			double gap = 0.0;
			if (daily > 1e-9) {
				gap = std::max(0.0, daily * ws_.inventory_cover_days
					- (stock + in_transit[offset]));
			}
			const double sellable = std::max(0.0, stock - daily);
			std::array<double, 2>& row = by_nation[city.nation];
			row[0] += sellable;
			row[1] += gap;
		}
		for (const auto& row : by_nation) {
			const double servable = std::min(row.second[0], row.second[1]);
			demand.national += servable;
			demand.world += std::max(0.0, row.second[1] - row.second[0]);
		}
	}
	const std::size_t remaining = shared - std::min(shared, reserve);
	const double total = demand.national + demand.world;
	double national_share = 0.0;
	if (total > 1e-9) {
		national_share = demand.national / total;
	} else if (demand.world > 0.0) {
		national_share = 0.0;
	} else {
		// Sem demanda medida: nenhuma camada tem o que mover; a comida fica com
		// a propria reserva e o resto nao e' gasto em embarque vazio.
		national_share = 0.0;
	}
	const std::size_t national_extra = static_cast<std::size_t>(
		static_cast<double>(remaining) * national_share);
	shipment_plan_national_cap_ = reserve + national_extra;
	// A mundial para na sobra do teto (a reserva da comida nunca e' consumida
	// pelas camadas de insumo).
	shipment_plan_world_cap_ = shared - reserve;
	if (ws_.r3.enabled) {
		ws_.r3.note("shipment_food_reserve", "",
			static_cast<double>(reserve));
		ws_.r3.note("shipment_national_cap", "",
			static_cast<double>(shipment_plan_national_cap_));
		ws_.r3.note("shipment_world_budget", "",
			static_cast<double>(shared - reserve));
		ws_.r3.note("food_need_ge", "", food_need_ge);
		ws_.r3.note("food_sellable_ge", "", food_sellable_ge);
		ws_.r3.note("layer_demand_national", "", demand.national);
		ws_.r3.note("layer_demand_world", "", demand.world);
	}
}

void SimCore::trade_national() {
	// R3a - camada nacional (`rework.external.national_layer`). Antes da
	// exportacao ao fantasma (`phase_raw`), o excedente de uma cidade atende a
	// demanda insatisfeita de outra cidade da MESMA nacao. O residuo segue para
	// a camada externa (o fantasma continua vivo no R3a).
	//
	// Matching deterministico (plano R3 §2.2): ofertas = estoque acima da
	// propria necessidade diaria; pedidos = deficit ate `inventory_cover_days`;
	// escada por custo entregue (origem + frete interno, sem tarifa); empate por
	// (produto, nacao vendedora, cidade vendedora, nacao compradora, cidade
	// compradora). Sem `unordered_map` no caminho de decisao.
	//
	// Liquidacao R1/R2: o comprador paga pelo sub-saldo de firmas (com saque de
	// claim, contrato §4.6 do R2); o vendedor recebe bens + frete no mesmo
	// `firm_receive` (setor privado da regiao de origem, decisao do dono). Nada
	// de `transport_cash` novo e nenhuma moeda e criada/destruida.
	if (!ws_.external_rework.national_layer) {
		return;  // OFF: no-op bit-identico ao R3.0
	}
	if (ws_.cities.empty() || ws_.products <= 0) {
		return;
	}
	// ESCALA §13.10/§17 (Maslow e' lei): teto compartilhado de embarques.
	// A camada nacional/mundial move INSUMO industrial (a comida fica no
	// `trade_food`). Com o combo G4 ligado (`day0_goods` + `basket_reanchor`)
	// o teto do dia vem do PLANO DERIVADO (§17.12 leva A): a comida reserva o
	// volume de importacao do dia e a sobra e' partida entre nacional e
	// mundial pela demanda que cada uma consegue atender (`ensure_shipment_plan`).
	// Sem o combo a regra e' a de antes (bit a bit): o teto cheio.
	const bool combo = ws_.day0_goods && ws_.day0_realistic
		&& ws_.basket_reanchor;
	if (combo && !port_budget_on()) {
		ensure_shipment_plan();
	}
	// B2: a reserva de comida e' POR CAIS e precisa existir antes desta
	// camada; o teto de contagem morre e so' a guarda da frota permanece.
	if (port_budget_on()) {
		ensure_port_food_reserve();
	}
	const std::size_t shipment_cap = port_budget_on()
		? fleet_iteration_guard()
		: (combo ? shipment_plan_national_cap_ : kMaxShipmentsPerDayShared);
	OGS_SIM_ZONE(kPhaseTradeNational);
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);

	// 1. Necessidade diaria das construcoes locais (mesma conta do
	// `trade_goods`; R4b-0: helper unico `city_input_demand`).
	const std::vector<double> city_demand = city_input_demand();
	// 2. Trânsito a caminho da cidade, por produto.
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
	// 3. Porto nacional de cada cidade (mesma nação + massa de terra).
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

	struct NatBuyer {
		int city_index;
		double gap;
		double daily;
	};
	struct NatSeller {
		int city_index;
		double sellable;
	};

	OfferLadderParams ladder_params;
	ladder_params.price_source = OfferPriceSource::Market;
	ladder_params.scope = OfferScope::SameNation;
	ladder_params.apply_tariff = false;
	ShipmentParams shipment_params;
	shipment_params.check_capacity = true;
	shipment_params.cap_by_payable = true;
	shipment_params.payment = ShipmentPaymentMode::FirmAndGovernment;
	shipment_params.reconcile_to_paid = true;
	shipment_params.freight_from_unit = true;
	shipment_params.freight_channel = ShipmentFreightChannel::NationalLegacy;
	shipment_params.order_freight_from_legs = false;
	// B2: a camada nacional so' usa `resto_p - r_p` do cais.
	shipment_params.respect_food_reserve = port_budget_on();

	// Teto de embarques COMPARTILHADO com comida e bens quando a camada
	// nacional esta ligada (o `phase_reset` zera `shipments_today`).
	std::size_t shipments = static_cast<std::size_t>(
		std::max(0, ws_.shipments_today));
	// ESCALA §19.13 (b2b_v1): contrato de fluxo ANTES do spot da camada.
	// O lote entra no `in_transit` que o gap do spot desconta (sem dupla compra).
	trade_b2b_contracts(false, shipment_cap, shipments, city_demand,
		in_transit, city_port, city_to_port_dist);
	for (int product = 0; product < ws_.products; ++product) {
		if (food_calories(product) > 0.0) {
			continue;  // cesta alimentar: `trade_food` (R3a nao muda a comida)
		}
		const std::string& product_id =
			ws_.product_names[static_cast<std::size_t>(product)];
		// Agrupa por nacao; `std::map` garante ordem estavel das nacoes.
		std::map<std::string, std::vector<NatBuyer>> buyers_by_nation;
		std::map<std::string, std::vector<NatSeller>> sellers_by_nation;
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
					buyers_by_nation[ws_.cities[ci].nation].push_back(
						{static_cast<int>(ci), gap, daily});
				}
			}
			const double sellable = ws_.b2b_allocation
				? stock - b2b_allocation_sell_reserve(city_demand, ci,
					product)
				: stock - daily;
			if (sellable > 1e-9 && market.price > 0.0) {
				sellers_by_nation[ws_.cities[ci].nation].push_back(
					{static_cast<int>(ci), sellable});
			}
		}
		for (auto& nation_row : buyers_by_nation) {
			const std::string& nation = nation_row.first;
			const auto sellers_found = sellers_by_nation.find(nation);
			if (sellers_found == sellers_by_nation.end()) {
				continue;
			}
			std::vector<NatBuyer>& buyers = nation_row.second;
			std::vector<NatSeller>& sellers = sellers_found->second;
			// Saldo do topo do dia (informativo): excedente - deficit.
			double balance = 0.0;
			for (const NatSeller& seller : sellers) {
				balance += seller.sellable;
			}
			for (const NatBuyer& buyer : buyers) {
				balance -= buyer.gap;
			}
			ws_.r3.note_national_balance(nation, product_id, balance);
			// Compradores com menor cobertura relativa primeiro (mesma regra
			// do `trade_goods`); empate por indice de cidade.
			std::stable_sort(buyers.begin(), buyers.end(),
				[](const NatBuyer& left, const NatBuyer& right) {
					const double left_ratio = left.gap / std::max(1e-9, left.daily);
					const double right_ratio = right.gap / std::max(1e-9, right.daily);
					if (left_ratio != right_ratio) {
						return left_ratio > right_ratio;
					}
					return left.city_index < right.city_index;
				});
			for (NatBuyer& buyer : buyers) {
				if (shipments >= shipment_cap) {
					break;
				}
				City& buyer_city = ws_.cities[static_cast<std::size_t>(buyer.city_index)];
				const int buyer_nation_port = city_port[static_cast<std::size_t>(
					buyer.city_index)];
				double remaining = std::max(0.0, buyer.gap);
				if (remaining <= 1e-9) {
					continue;
				}
				ws_.r3.note_coverage_posted(false, product, remaining);
				if (ws_.r3.enabled) {
					ws_.r3.note("national_demand", buyer_city.nation, remaining);
				}
				std::vector<int> seller_indices;
				seller_indices.reserve(sellers.size());
				for (const NatSeller& seller_row : sellers) {
					seller_indices.push_back(seller_row.city_index);
				}
				std::vector<ArbOffer> offers;
				build_offer_ladder(product, buyer.city_index, city_demand,
					city_port, city_to_port_dist, seller_indices,
					ladder_params, offers);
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
								- b2b_allocation_sell_reserve(
									city_demand,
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
						buyer_nation_port, shipment_params);
					if (!settled.settled) {
						continue;
					}
					in_transit[static_cast<std::size_t>(buyer.city_index)
						* n_products + static_cast<std::size_t>(product)] +=
						settled.amount;
					remaining -= settled.amount;
					ws_.r3.note_coverage_matched(false, product, settled.amount);
					++shipments;
				}
			}
		}
	}
	// Teto unico: entrega a comida e aos bens o que sobrou dos 512/dia.
	ws_.shipments_today = static_cast<int>(shipments);
	ws_.r3.note("shipments_national", "",
		static_cast<double>(shipments));
}

}  // namespace ogs
