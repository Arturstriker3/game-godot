// Mercado: arbitragem (R4b) - F8.3, separação de `trade.cpp` em `b2b.cpp`,
// `arbitrage.cpp` e `phase.cpp`.
// `SimCore::reset_arb_stats`, `build_offer_ladder`, `settle_shipment` e
// `trade_arbitrage` movidas byte-idênticas de `trade.cpp`: nenhuma linha do
// corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"

#include "../../bop.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "market_internal.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <cstdio>
#include <cstdlib>

namespace ogs {

using market_detail::same_landmass_city;

// D-154 (diagnostico): conta os settles FirmOnly em que o arredondamento do
// pagamento para ticks (`port_to_money_bounded`) pedia mais quantidade que o
// `amount` limitado pelo estoque/sellable. O clamp impede o estoque negativo.
namespace {
std::atomic<std::uint64_t> g_settle_clamp_count{0};
}

void SimCore::reset_arb_stats() {
	arb_stats_ = ArbStats{};
}

void SimCore::build_offer_ladder(int product, int buyer_index,
		const std::vector<double>& city_demand,
		const std::vector<int>& city_port,
		const std::vector<double>& city_to_port_dist,
		const std::vector<int>& seller_indices,
		const OfferLadderParams& params,
		std::vector<ArbOffer>& out) const {
	out.clear();
	if (product < 0 || product >= ws_.products) {
		return;
	}
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);
	const City& buyer = ws_.cities[static_cast<std::size_t>(buyer_index)];
	for (const int seller_index : seller_indices) {
		if (seller_index == buyer_index) {
			continue;
		}
		const City& seller = ws_.cities[static_cast<std::size_t>(seller_index)];
		if (params.scope == OfferScope::SameNation) {
			if (seller.nation != buyer.nation) {
				continue;
			}
		} else if (params.scope == OfferScope::CrossNation) {
			if (seller.nation == buyer.nation) {
				continue;
			}
		} else if (seller.nation != buyer.nation
				&& !ws_.external_rework.world_trade) {
			// R4b-1: o par entre nacoes exige a camada mundial; domestico usa
			// a mesma escada (a liquidacao decide o registro nacional/world).
			continue;
		}
		const std::size_t seller_offset =
			static_cast<std::size_t>(seller_index) * n_products
			+ static_cast<std::size_t>(product);
		if (seller_offset >= city_demand.size()) {
			continue;
		}
		const double sellable = ws_.b2b_allocation
			? seller.markets[product].stock
				- b2b_allocation_sell_reserve(city_demand,
					static_cast<std::size_t>(seller_index), product)
			: seller.markets[product].stock - city_demand[seller_offset];
		if (sellable <= 1e-9) {
			continue;
		}
		double price = 0.0;
		if (params.price_source == OfferPriceSource::Open) {
			// M9: os dois lados leem o preco de ABERTURA. Uma escrita
			// intra-dia futura nao muda a escada da passada.
			if (static_cast<std::size_t>(seller_index) >= open_prices_.size()) {
				continue;
			}
			const std::vector<double>& seller_open =
				open_prices_[static_cast<std::size_t>(seller_index)];
			if (static_cast<std::size_t>(product) >= seller_open.size()) {
				continue;
			}
			price = seller_open[static_cast<std::size_t>(product)];
			if (!(price > 0.0) || !std::isfinite(price)) {
				continue;
			}
		} else {
			// R3a/R3c: preco corrente do mercado do vendedor (mesma guarda
			// das listas de oferta das duas camadas).
			price = seller.markets[product].price;
			if (!(price > 0.0)) {
				continue;
			}
		}
		double unit_freight = 0.0;
		if (same_landmass_city(seller, buyer)) {
			unit_freight = leg_unit_freight(TransportMode::Truck,
				distance_km(seller.center, buyer.center));
		} else {
			const int seller_port = city_port[static_cast<std::size_t>(
				seller_index)];
			const int buyer_port = city_port[static_cast<std::size_t>(
				buyer_index)];
			if (seller_port < 0 || buyer_port < 0) {
				continue;
			}
			const Port& sp = ws_.ports[static_cast<std::size_t>(seller_port)];
			const Port& bp = ws_.ports[static_cast<std::size_t>(buyer_port)];
			unit_freight =
				leg_unit_freight(TransportMode::Truck,
					city_to_port_dist[static_cast<std::size_t>(seller_index)])
				+ leg_unit_freight(TransportMode::Ship,
					distance_km(sp.center, bp.center))
				+ leg_unit_freight(TransportMode::Truck,
					city_to_port_dist[static_cast<std::size_t>(buyer_index)]);
		}
		const double origin_anchor = price
			* competitiveness(seller.nation);
		double unit_tariff = 0.0;
		if (params.apply_tariff) {
			const double tariff_factor =
				tariff_rate_cities(buyer, seller, product);
			unit_tariff = (origin_anchor + unit_freight) * tariff_factor;
		}
		const double delivered = origin_anchor + unit_freight + unit_tariff;
		if (params.price_source == OfferPriceSource::Open
				&& (!(delivered > 0.0) || !std::isfinite(delivered))) {
			continue;
		}
		const double sort_cost = params.supplier_bonus
			&& seller.nation == params.last_supplier
			? delivered * (1.0 - WorldPrice::kSupplierBonus) : delivered;
		out.push_back({seller_index, origin_anchor, unit_freight,
			unit_tariff, delivered, sort_cost});
	}
	// Desempate completo: custo de ordenacao, nacao vendedora e cidade
	// vendedora (nunca a ordem do hash). Para R3a (mesma nacao) e para a
	// arbitragem (sem bonus) o primeiro criterio e' o proprio `delivered`;
	// para R3c e' o entregue com o bonus de permanencia de 1%.
	std::stable_sort(out.begin(), out.end(),
		[this](const ArbOffer& left, const ArbOffer& right) {
			if (left.sort_cost != right.sort_cost) {
				return left.sort_cost < right.sort_cost;
			}
			const std::string& left_nation =
				ws_.cities[static_cast<std::size_t>(left.seller_index)].nation;
			const std::string& right_nation =
				ws_.cities[static_cast<std::size_t>(right.seller_index)].nation;
			if (left_nation != right_nation) {
				return left_nation < right_nation;
			}
			return left.seller_index < right.seller_index;
		});
}

// D-139 (leva 2): o caixa paga ticks inteiros. Cortar a quantidade pelo valor
// do lote em `double` puro marcava `blocked_cash` por uma fracao de tick que
// nao existe em dinheiro - o pagador ja' tinha pago TUDO o que o caixa cobria
// (floor do saldo). Comparar o VALOR DO LOTE e o CAIXA ja' na grade de ticks
// deixa o corte so' para a diferenca que o dinheiro consegue representar.
inline bool lot_value_exceeds(double amount, double unit_cif,
		double payable) {
	if (!(amount > 0.0) || !(unit_cif > 0.0) || !(payable > 0.0)) {
		return true;
	}
	return port_to_money_floor(amount * unit_cif)
		> port_to_money_floor(payable);
}

ArbShipmentResult SimCore::settle_shipment(int product, int buyer_index,
		int seller_index, const ArbOffer& offer, double amount,
		int seller_port, int buyer_port,
		const ShipmentParams& params) {
	ArbShipmentResult out;
	if (amount <= 1e-9 || offer.delivered <= 0.0) {
		return out;
	}
	// QA t155: sonda de conservacao do trade B2B. Liga so' com
	// OGS_B2B_TRACE; mede o dinheiro que entrou/saiu da liquadacao e o
	// descasamento `paid x (bens + frete)`. Leitura, nao muda regra.
	static const bool b2b_trace =
		std::getenv("OGS_B2B_TRACE") != nullptr;
	const double trace_money_before = b2b_trace ? money_total() : 0.0;
	const auto trace_leave = [&](const char* why) {
		if (!b2b_trace) {
			return;
		}
		const double delta = money_total() - trace_money_before;
		const double mismatch = out.paid - (out.goods_value + out.freight);
		if (std::abs(delta) <= 1e-6 && std::abs(mismatch) <= 1e-6) {
			return;
		}
		std::fprintf(stdout,
			"[b2b-trace] day=%d why=%s product=%d buyer=%s seller=%s"
			" amount=%.9f paid=%.9f goods=%.9f freight=%.9f"
			" money_delta=%.9f mismatch=%.9f reconcile=%d"
			" freight_unit=%d payment=%d\n",
			ws_.day, why, product,
			buyer_index >= 0
				&& static_cast<std::size_t>(buyer_index) < ws_.cities.size()
				? ws_.cities[static_cast<std::size_t>(buyer_index)].id.c_str()
				: "?",
			seller_index >= 0
				&& static_cast<std::size_t>(seller_index) < ws_.cities.size()
				? ws_.cities[static_cast<std::size_t>(seller_index)].id.c_str()
				: "?",
			amount, out.paid, out.goods_value, out.freight,
			delta, mismatch, params.reconcile_to_paid ? 1 : 0,
			params.freight_from_unit ? 1 : 0,
			static_cast<int>(params.payment));
	};
	// N7: tarifa zero nesta fase. O R4b-1 nao toca `government_budget`; se a
	// fase politica ligar t > 0, a perna fica de fora ate a terceira parte
	// (Tesouro) existir — evita destruir o valor da tarifa no par.
	if (offer.unit_tariff > 1e-9) {
		return out;
	}
	City& buyer = ws_.cities[static_cast<std::size_t>(buyer_index)];
	City& seller = ws_.cities[static_cast<std::size_t>(seller_index)];
	const bool abroad = seller.nation != buyer.nation;
	// R3a/R3c: teto de importacao por habitante (mesma conta das duas
	// camadas). A arbitragem ja' chega limitada pelo caixa/cobertura.
	if (params.check_capacity) {
		double imported_total = 0.0;
		for (int p = 0; p < ws_.products; ++p) {
			imported_total += buyer.imported[p];
		}
		const double room = std::max(0.0,
			buyer.simulation_population * kTradeCapacityPerCapita
			- imported_total);
		amount = std::min(amount, room);
		if (amount <= 1e-9) {
			return out;
		}
	}
	double firm_room = 0.0;
	double gov_room = 0.0;
	if (params.payment == ShipmentPaymentMode::FirmAndGovernment) {
		// R3a: caixa privado da cidade + orcamento municipal.
		firm_room = buyer.trade_firm_room(false);
		gov_room = std::max(0.0,
			port_to_double(buyer.government_budget));
		const double payable = firm_room + gov_room;
		const double before_cash = amount;
		if (lot_value_exceeds(amount, offer.delivered, payable)) {
			amount = port_to_double(port_to_money_floor(payable))
				/ offer.delivered;
		}
		// ESCALA §19.13: mede o que o caixa recusou (o contrato agrega).
		out.blocked_cash = std::max(0.0, before_cash - amount);
		if (amount <= 1e-9) {
			return out;
		}
	} else if (params.cap_by_payable) {
		// R3c: caixa REAL do comprador (sub-saldo de firmas + claim).
		const double payable = buyer.trade_firm_room(abroad);
		const double before_cash = amount;
		if (lot_value_exceeds(amount, offer.delivered, payable)) {
			amount = port_to_double(port_to_money_floor(payable))
				/ offer.delivered;
		}
		out.blocked_cash = std::max(0.0, before_cash - amount);
		if (amount <= 1e-9) {
			return out;
		}
	}
	const bool fleet_same_landmass = same_landmass_city(seller, buyer);
	const int route_seller_port = fleet_same_landmass ? -1 : seller_port;
	const int route_buyer_port = fleet_same_landmass ? -1 : buyer_port;
	// ESCALA §17.13/B2: teto por cais ANTES da frota. Nacional/mundial enxergam
	// `resto_p - r_p` (a reserva da comida); arbitragem enxerga o resto
	// inteiro (a comida ja' rodou). OFF: nenhum caminho novo.
	if (port_budget_on() && !fleet_same_landmass) {
		const double before_port = amount;
		const double allowed = port_budget_limit(route_seller_port,
			route_buyer_port, seller.nation, buyer.nation,
			params.respect_food_reserve, amount);
		// ESCALA §19.13: o cais e' um cap medido do contrato (nunca importacao
		// por baixo); o bloqueio por nacao continua sendo publicado como hoje.
		out.blocked_port = std::max(0.0, before_port - allowed);
		if (allowed <= 1e-9) {
			return out;
		}
		amount = allowed;
	}
	TransportDemand transport = route_demand(seller, buyer,
		route_seller_port, route_buyer_port, amount);
	bool fuel_limited = false;
	const double fleet_scale = fleet_capacity_scale(
		seller.nation, transport, fuel_limited);
	if (fleet_scale < 1.0) {
		const double before_fleet = amount;
		const double queued_tons = amount * (1.0 - fleet_scale);
		const auto fleet_found = ws_.fleets.find(seller.nation);
		if (fleet_found != ws_.fleets.end()) {
			fleet_found->second.queue_today += queued_tons;
			if (fuel_limited) {
				fleet_found->second.missed_no_fuel += queued_tons;
			} else {
				fleet_found->second.missed_no_fleet += queued_tons;
			}
		}
		amount *= fleet_scale;
		// ESCALA §19.13: mede o que a frota recusou (o contrato agrega).
		out.blocked_fleet = std::max(0.0, before_fleet - amount);
		if (fleet_scale <= 1e-9) {
			return out;
		}
		transport = route_demand(seller, buyer, route_seller_port,
			route_buyer_port, amount);
	}
	const double total_cost = amount * offer.delivered;
	if (total_cost <= 1e-9) {
		return out;
	}
	double paid = 0.0;
	double settled_amount = amount;
	if (params.payment == ShipmentPaymentMode::FirmAndGovernment) {
		// B4 (fix dia-0): cada perna e' quantizada UMA vez e presa ao caixa do
		// pagador. O valor debitado e' exatamente o `Money` que a liquidacao
		// credita - antes a soma em double deixava residuo de fracao de tick
		// por lote (o gate de conservacao reprovava).
		const Money firm_money = port_to_money_bounded(
			std::min(total_cost, firm_room), firm_room);
		const double firm_paid = firm_money.ticks > 0
			? buyer.trade_firm_pay(false, port_to_double(firm_money),
				City::kR1TradeDomestic)
			: 0.0;
		const double gov_need = std::max(0.0, total_cost - firm_paid);
		// D-139 (leva 2): se a FIRMA ja' pagou, o resto e' a fracao sub-tick que
		// o floor dela deixou - o orcamento municipal NAO completa essa fracao
		// (antes arredondava 1 tick para cima e o lote recebia mais que o CIF).
		// So' quando o orcamento paga o lote inteiro (firma sem caixa) ele usa
		// a porta normal (tick mais proximo), como nas demais fases.
		const Money gov_money = firm_paid > 0.0
			? port_to_money_floor(std::min(gov_need, gov_room))
			: port_to_money_bounded(std::min(gov_need, gov_room), gov_room);
		if (gov_money.ticks > 0) {
			buyer.government_budget -= gov_money;
		}
		paid = firm_paid + port_to_double(gov_money);
		if (paid <= 1e-9) {
			return out;
		}
		// O valor efetivamente pago vira a quantidade (conservacao ao
		// centavo), como na R3a.
		if (paid < total_cost - 1e-9 && offer.delivered > 0.0) {
			settled_amount = paid / offer.delivered;
		}
	} else {
		// Caixa PRIVADO do comprador (sub-saldo de firmas + claim sacavel),
		// `trade_firm_pay` com o fluxo R1 da origem. B4 (fix dia-0): o
		// pedido passa UMA vez pela porta de ticks (nunca acima do caixa
		// disponivel) e o debito em double e' o mesmo `Money` creditado.
		const double firm_room_pay = params.cap_by_payable
			? buyer.trade_firm_room(abroad) : total_cost;
		const Money request = port_to_money_bounded(total_cost,
			firm_room_pay);
		if (request.ticks <= 0) {
			return out;
		}
		paid = buyer.trade_firm_pay(abroad, port_to_double(request),
			abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
		if (paid <= 1e-9) {
			return out;
		}
		if (params.reconcile_to_paid) {
			// Arbitragem: a quantidade e' reajustada ao debitado para o par
			// fechar ao centavo. D-154: o pagamento em ticks pode arredondar
			// para cima (`port_to_money_bounded`) e pedir mais quantidade que
			// o `amount` ja' limitado pelo estoque/sellable; o vendedor nunca
			// entrega alem do lote (antes o residuo sub-tick deixava o
			// estoque negativo e disparava >100 d).
			const double reconciled = paid / offer.delivered;
			if (reconciled > amount) {
				const std::uint64_t count =
					g_settle_clamp_count.fetch_add(1) + 1;
				const std::string& product_id =
					product >= 0 && static_cast<std::size_t>(product)
						< ws_.product_names.size()
					? ws_.product_names[static_cast<std::size_t>(product)]
					: std::string("?");
				std::fprintf(stdout,
					"[settle-clamp] day=%d product=%s buyer=%s seller=%s"
					" amount=%.12g paid=%.12g reconciled=%.12g excess_t=%.12g"
					" count=%llu\n",
					ws_.day, product_id.c_str(), buyer.id.c_str(),
					seller.id.c_str(), amount, paid, reconciled,
					reconciled - amount,
					static_cast<unsigned long long>(count));
				settled_amount = amount;
			} else {
				settled_amount = reconciled;
			}
		}
	}
	const double goods_value = settled_amount * offer.origin_anchor;
	// R3a/R3c: frete = quantidade x frete unitario (aritmetica original).
	// Arbitragem: o frete absorve o residuo de arredondamento (goods + frete
	// == paid). B4: antes de virar `Money`, o residuo e' preservado em ticks:
	// `goods_money + freight_money == paid_money` exato.
	const double freight = params.freight_from_unit
		? settled_amount * offer.unit_freight : paid - goods_value;
	if (freight < 0.0) {
		out.paid = paid;
		out.goods_value = goods_value;
		out.freight = freight;
		trace_leave("freight_negative");
		return out;
	}
	Money goods_money = port_to_money(goods_value);
	// B4 (fix dia-0): o frete absorve o residuo em ticks, entao
	// `goods_money + freight_money == port_to_money(paid)` EXATO qualquer que
	// seja a fonte do frete (unitaria na R3, residuo na arbitragem). Antes os
	// dois componentes arredondavam de forma independente e o lote deixava
	// ate 1 tick de residuo no ledger.
	Money freight_money = port_to_money(paid) - goods_money;
	if (freight_money.ticks < 0) {
		// Arredondamento de 1 tick no residuo: o pagamento inteiro vai ao
		// bem e o frete fica zero (soma == paid continua exata).
		goods_money = port_to_money(paid);
		freight_money = Money{};
	}
	seller.firm_receive(port_to_double(goods_money));
	if (params.freight_channel == ShipmentFreightChannel::NationalLegacy) {
		// R3a: frete interno ao setor privado da origem via `firm_receive`
		// (com `freight_owner`) ou como servico (sem a flag).
		if (ws_.external_rework.freight_owner) {
			seller.firm_receive(port_to_double(freight_money));
			ws_.freight_owner_activity[seller.id] +=
				port_to_double(freight_money);
			ws_.r3.note_freight_owner(seller.nation, seller.id,
				buyer.nation, port_to_double(freight_money));
		} else {
			seller.service_receive(port_to_double(freight_money));
		}
	} else {
		settle_freight(buyer, seller, freight_money);
	}
	seller.markets[product].stock -= settled_amount;
	seller.markets[product].desired += settled_amount;
	seller.markets[product].demand += settled_amount;
	seller.markets[product].sold += settled_amount;
	seller.markets[product].effective += settled_amount;
	seller.revenue_by_product[product] += goods_money;
	seller.exported[product] += settled_amount;
	seller.export_value[product] += goods_money;
	buyer.imported[product] += settled_amount;
	buyer.import_value[product] += goods_money + freight_money;
	buyer.import_freight[product] += freight_money;
	// D11/R3/B2r: referencia de origem = ancora + tarifa (sem frete), a mesma
	// convencao dos layers de comida/bens. Nunca e' chamada de CIF.
	buyer.import_price[product] = offer.origin_anchor + offer.unit_tariff;
	const std::string& product_id =
		ws_.product_names[static_cast<std::size_t>(product)];
	if (abroad) {
		// R3c: preco mundial emergente = CIF executado (bens + frete, sem
		// tarifa) e o bonus de permanencia do matching normal.
		ws_.world_price.note(product, goods_value + freight, settled_amount);
		const std::string supplier_key = buyer.nation + "|" + product_id;
		ws_.world_price.last_supplier[supplier_key] = seller.nation;
		if (ws_.r3.enabled) {
			ws_.world_price.note_supplier(supplier_key, ws_.day,
				seller.nation);
			ws_.r3.note_export_real(seller.nation, product_id,
				port_to_double(goods_money), settled_amount);
			ws_.r3.note_import_real(buyer.nation, product_id,
				port_to_double(goods_money), settled_amount);
			ws_.r3.note("goods_export_fob", seller.nation,
				port_to_double(goods_money));
			ws_.r3.note("goods_import_fob", buyer.nation,
				port_to_double(goods_money));
			ws_.r3.note("freight_cross_border", buyer.nation,
				port_to_double(freight_money));
			ws_.r3.note("world_matched", buyer.nation, settled_amount);
			ws_.r3.note("world_trade_value", buyer.nation,
				port_to_double(goods_money + freight_money));
		}
		// R3e: par de CA FOB (soma zero).
		bop::note_ca(ws_, seller.nation, port_to_double(goods_money));
		bop::note_ca(ws_, buyer.nation, -port_to_double(goods_money));
	} else {
		// Camada nacional reusada: sondas R3a (sem BoP de bens).
		ws_.r3.note_national(seller.nation, product_id, goods_value,
			settled_amount);
		ws_.r3.note_national_freight(seller.nation, freight);
		ws_.r3.note("national_matched", buyer.nation, settled_amount);
	}
	std::vector<Leg> legs;
	double total_transit = 0.0;
	double total_freight_cost = 0.0;
	if (fleet_same_landmass) {
		Leg leg = make_leg(TransportMode::Truck, seller.id, buyer.id,
			seller.center, buyer.center, settled_amount);
		total_transit = leg.transit_hours;
		total_freight_cost = leg.cost;
		legs.push_back(std::move(leg));
	} else if (route_seller_port >= 0 && route_buyer_port >= 0) {
		Port& sp = ws_.ports[static_cast<std::size_t>(route_seller_port)];
		Port& bp = ws_.ports[static_cast<std::size_t>(route_buyer_port)];
		if (distance_km(seller.center, sp.center) > 1.0) {
			Leg leg = make_leg(TransportMode::Truck, seller.id, sp.id,
				seller.center, sp.center, settled_amount);
			total_transit += leg.transit_hours;
			total_freight_cost += leg.cost;
			legs.push_back(std::move(leg));
		}
		{
			Leg leg = make_leg(TransportMode::Ship, sp.id, bp.id,
				sp.center, bp.center, settled_amount);
			total_transit += leg.transit_hours;
			total_freight_cost += leg.cost;
			legs.push_back(std::move(leg));
		}
		if (distance_km(bp.center, buyer.center) > 1.0) {
			Leg leg = make_leg(TransportMode::Truck, bp.id, buyer.id,
				bp.center, buyer.center, settled_amount);
			total_transit += leg.transit_hours;
			total_freight_cost += leg.cost;
			legs.push_back(std::move(leg));
		}
	}
	Shipment shipment;
	shipment.to_city = buyer.id;
	shipment.product = product;
	shipment.amount = settled_amount;
	shipment.arrival_day = ws_.day + 1;
	shipment.fleet_nation = seller.nation;
	shipment.fleet_trucks = fleet_same_landmass ? transport.trucks : 0.0;
	shipment.fleet_ships = transport.ships;
	shipment.fleet_planes = transport.planes;
	shipment.diesel = transport.diesel;
	shipment.jet_fuel = transport.jet_fuel;
	ws_.in_transit.push_back(std::move(shipment));
	fleet_reserve(seller.nation, transport);
	// B2: consome os DOIS cais com a quantidade efetivamente liquidada (a
	// soma usada e' 2 x toneladas maritimas). OFF: nada e' escrito.
	if (port_budget_on() && !fleet_same_landmass) {
		port_budget_consume(route_seller_port, settled_amount);
		port_budget_consume(route_buyer_port, settled_amount);
	}
	TradeOrder order;
	order.from_city = seller.id;
	order.to_city = buyer.id;
	order.from_nation = seller.nation;
	order.to_nation = buyer.nation;
	order.scope = abroad ? MarketScope::International : MarketScope::National;
	order.product = product;
	order.amount = settled_amount;
	order.origin_price = offer.origin_anchor
		/ std::max(1e-9, fx_rate(seller.nation));
	order.origin_price_anchor = offer.origin_anchor;
	order.tariff = 0.0;
	order.delivered_price = offer.delivered
		/ std::max(1e-9, fx_rate(buyer.nation));
	order.fx_rate = fx_rate(buyer.nation);
	order.seller_fx_rate = fx_rate(seller.nation);
	order.buyer_currency = currency_code(buyer.nation);
	order.seller_currency = currency_code(seller.nation);
	order.freight_cost = params.order_freight_from_legs
		? total_freight_cost : freight;
	order.transit_hours = total_transit;
	order.legs = std::move(legs);
	ws_.last_orders.push_back(std::move(order));
	out.settled = true;
	out.amount = settled_amount;
	out.paid = paid;
	out.goods_value = goods_value;
	out.freight = freight;
	out.tariff = 0.0;
	trace_leave("ok");
	return out;
}

void SimCore::trade_arbitrage() {
	// R4b-1 (rework.prices.arbitrage, default OFF): ultimo passo de
	// `phase_trade`, DEPOIS de `trade_food`/`trade_goods` e do consumo das
	// familias (D9/D10). Enxerga a falta real de INSUMO e de BEM FINAL do dia
	// e consome so' a sobra do teto compartilhado e da frota do R3c.
	if (!ws_.prices_rework.arbitrage) {
		return;  // OFF: no-op bit-identico
	}
	// A flag exige a camada nacional (unico caminho com `shipments_today`); o
	// loader ja' desliga a combinacao invalida, aqui e' defesa para testes.
	if (!ws_.external_rework.national_layer) {
		return;
	}
	if (ws_.cities.empty() || ws_.products <= 0) {
		return;
	}
	OGS_SIM_ZONE(kPhaseTradeArb);
	const PricesRework& prices = ws_.prices_rework;
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);
	const std::size_t n_pairs = city_count * n_products;
	if (static_cast<int>(arb_stats_.reference.size()) != ws_.products) {
		arb_stats_.reference.assign(n_products, std::string());
		arb_stats_.tons_by_product.assign(n_products, 0.0);
		arb_stats_.value_by_product.assign(n_products, 0.0);
		arb_stats_.cif_over_ma30_sum.assign(n_products, 0.0);
		arb_stats_.cif_over_ma30_count.assign(n_products, 0);
		arb_stats_.shipments_by_product.assign(n_products, 0);
		arb_stats_.guard_blocked_by_product.assign(n_products, 0);
		// R4b-2: series da perna de venda, dimensionadas junto.
		arb_stats_.sell_reference.assign(n_products, std::string());
		arb_stats_.sell_tons_by_product.assign(n_products, 0.0);
		arb_stats_.sell_value_by_product.assign(n_products, 0.0);
		arb_stats_.sell_cif_over_ma30_sum.assign(n_products, 0.0);
		arb_stats_.sell_cif_over_ma30_count.assign(n_products, 0);
		arb_stats_.sell_shipments_by_product.assign(n_products, 0);
		arb_stats_.sell_guard_blocked_by_product.assign(n_products, 0);
	}
	// Estatistica do dia (leitura): rola na virada, nao no meio.
	if (arb_stats_.last_day != ws_.day) {
		arb_stats_.last_day = ws_.day;
		arb_stats_.tons_today = 0.0;
		arb_stats_.value_today = 0.0;
		arb_stats_.spread_sum_today = 0.0;
		arb_stats_.shipments_today = 0;
		arb_stats_.spread_le0_today = 0;
		arb_stats_.spread_samples_today.clear();
		arb_stats_.sell_tons_today = 0.0;
		arb_stats_.sell_value_today = 0.0;
		arb_stats_.sell_spread_sum_today = 0.0;
		arb_stats_.sell_shipments_today = 0;
		arb_stats_.sell_spread_le0_today = 0;
		arb_stats_.sell_spread_samples_today.clear();
		arb_stats_.sell_today_by_pair.clear();
	}
	const std::vector<double> city_demand = city_input_demand();
	// D-161: preaquece o cache diario da regua operada ANTES do parallel_for
	// da perna de compra (a escada le a reserva realizada em paralelo).
	if (ws_.b2b_allocation) {
		(void)b2b_allocation_operated_input();
	}
	// Entradas a caminho (do dia anterior e das camadas normal/world): o
	// pedido da arbitragem desconta o que ja' vem (C3).
	std::vector<double> in_transit(n_pairs, 0.0);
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
	// porto nacional de cada cidade (mesma nacao + massa de terra).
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
	struct ArbBuyer {
		int city_index = -1;
		double unmet_net = 0.0;
		double day_need = 0.0;
		double ref_local = 0.0;
	};
	std::size_t shipments = static_cast<std::size_t>(
		std::max(0, ws_.shipments_today));
	// B2: a arbitragem recebe o mesmo teto por cais (o porto nao pode virar
	// porta dos fundos do orcamento); OFF mantem o teto unico de hoje.
	const std::size_t shipment_cap = port_budget_on()
		? fleet_iteration_guard() : kMaxShipmentsPerDayShared;
	const int shipments_start = static_cast<int>(shipments);
	const int active_before = arb_stats_.shipments_today;
	const int sell_active_before = arb_stats_.sell_shipments_today;
	std::vector<int> seller_indices;
	std::vector<ArbBuyer> buyers;
	std::vector<ArbOffer> offers;
	// FASE 3 MT (docs/economy/parallel_sim.md sec 10.5.2): THINK/ACT da perna
	// de compra. `buyer_slots[b]` guarda a escada do b-esimo comprador da
	// ordem fixa do produto; o vetor e' reutilizado entre produtos/dias do
	// mesmo chamado (sem realocar no THINK). A perna de venda continua serial
	// (depende de `in_transit` recalculado depois da compra, sec 10.5.3).
	struct ArbBuyerSlot {
		std::vector<ArbOffer> offers;
	};
	std::vector<ArbBuyerSlot> buyer_slots(city_count);
	// Espelho compacto do estoque vendavel por cidade no produto corrente:
	// evita ler `City.markets[produto]` (objeto grande, salto de cache) em
	// cada oferta pulada do ACT. Mantido em sincronia com o estoque vivo a
	// cada embarque liquidado; e' o mesmo valor de `seller_sellable`.
	std::vector<double> live_sellable(city_count, 0.0);
	// Dados compactos e estaveis da cidade para o ACT (so leitura): indice de
	// nacao/massa, centro e frota da nacao. `City` e' grande e cada oferta
	// lida de um vendedor diferente; estes vetores evitam o salto de cache no
	// caminho quente. `city_fleet` aponta para o valor de `ws_.fleets` (o mapa
	// nao mudou de chaves durante a passada).
	std::vector<int> city_nation_index(city_count, -1);
	std::vector<int> city_landmass_index(city_count, -1);
	std::vector<MapPoint> city_center(city_count);
	std::vector<Fleet*> city_fleet(city_count, nullptr);
	// Cache preguicoso de distancias (so leitura, valido para a passada):
	// `city_pair_distance[buyer * n_cities + seller]` e, para rotas
	// maritimas, `port_pair_distance[a * n_ports + b]`. Evita refazer o
	// haversine nas ~1M de ofertas do ACT; a distancia e' identica bit a bit
	// a `distance_km` dos mesmos pontos. `city_to_port_dist` ja' e' o mesmo
	// `distance_km(city.center, port.center)` calculado no prefixo.
	std::vector<double> city_pair_distance;
	std::vector<double> port_pair_distance;
	bool compact_indexes_ok = true;
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		const City& city = ws_.cities[ci];
		city_nation_index[ci] = city.nation_index;
		city_landmass_index[ci] = city.landmass_index;
		city_center[ci] = city.center;
		if (city.nation_index < 0 || city.landmass_index < 0) {
			compact_indexes_ok = false;
		}
		const auto fleet_found = ws_.fleets.find(city.nation);
		if (fleet_found != ws_.fleets.end()) {
			city_fleet[ci] = &fleet_found->second;
		}
	}
	OfferLadderParams ladder_params;
	ladder_params.price_source = OfferPriceSource::Open;
	ladder_params.scope = OfferScope::AnyWithWorldGate;
	ladder_params.apply_tariff = true;
	ShipmentParams shipment_params;
	shipment_params.check_capacity = false;
	shipment_params.cap_by_payable = false;
	shipment_params.payment = ShipmentPaymentMode::FirmOnly;
	shipment_params.reconcile_to_paid = true;
	shipment_params.freight_from_unit = false;
	shipment_params.freight_channel = ShipmentFreightChannel::SettleFreight;
	shipment_params.order_freight_from_legs = true;
	// Gate D (mitigacao declarada): conjunto de produtos que sao INSUMO de
	// alguma receita em uso no mundo. Calculado UMA vez por passada (o laço de
	// produtos nao pode reconstruir a tabela) e usado para elevar a reserva do
	// vendedor a `inventory_cover_days`; bem final continua em 0,5 dia.
	std::vector<char> essential_in_use;
	const auto uses_as_input = [this](int city_index, int product_index) {
		if (city_index < 0
				|| static_cast<std::size_t>(city_index)
					>= ws_.buildings_by_city.size()) {
			return false;
		}
		for (const int building_index :
				ws_.buildings_by_city[static_cast<std::size_t>(
					city_index)]) {
			if (building_index < 0
					|| static_cast<std::size_t>(building_index)
						>= ws_.buildings.size()) {
				continue;
			}
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(building_index)];
			if (building.recipe >= 0
					&& building.recipe
						< static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe = ws_.recipes[
					static_cast<std::size_t>(building.recipe)];
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					if (recipe.inputs[slot] == product_index) {
						return true;
					}
				}
			} else if (building.input_product == product_index) {
				return true;
			}
		}
		return false;
	};
	if (prices.arb_sell) {
		essential_in_use.assign(n_products, 0);
		for (const Building& building : ws_.buildings) {
			if (building.recipe >= 0
					&& building.recipe
						< static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe =
					ws_.recipes[static_cast<std::size_t>(building.recipe)];
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int input = recipe.inputs[slot];
					if (input >= 0 && input < ws_.products) {
						essential_in_use[static_cast<std::size_t>(input)] = 1;
					}
				}
			} else if (building.input_product >= 0
					&& building.input_product < ws_.products) {
				essential_in_use[static_cast<std::size_t>(
					building.input_product)] = 1;
			}
		}
	}
	for (int product = 0; product < ws_.products; ++product) {
		// D5/M5: comida GATEADA fora da arbitragem no algoritmo. A flag
		// `arb_food` existe so' para provar a exclusao; o loader a sanitiza
		// para false e publica `config_note` quando alguem tenta true.
		if (food_calories(product) > 0.0) {
			continue;
		}
		if (shipments >= shipment_cap) {
			break;
		}
		seller_indices.clear();
		buyers.clear();
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			const Market& market = ws_.cities[ci].markets[product];
			const double daily = offset < city_demand.size()
				? city_demand[offset] : 0.0;
			const double stock = std::max(0.0, market.stock);
			const double sellable = ws_.b2b_allocation
				? stock - b2b_allocation_sell_reserve(city_demand, ci,
					product)
				: stock - daily;
			if (sellable > 1e-9) {
				seller_indices.push_back(static_cast<int>(ci));
			}
			const double unmet = std::max(0.0,
				market.effective - market.demand);
			const double inbound = offset < in_transit.size()
				? in_transit[offset] : 0.0;
			const double unmet_net = std::max(0.0, unmet - inbound);
			const double day_need = std::max(market.demand, market.effective);
			if (unmet_net <= 1e-9 || day_need <= 1e-9) {
				continue;
			}
			if (ci >= open_prices_.size()
					|| static_cast<std::size_t>(product)
						>= open_prices_[ci].size()) {
				continue;
			}
			const double ref_local =
				open_prices_[ci][static_cast<std::size_t>(product)];
			if (!(ref_local > 0.0) || !std::isfinite(ref_local)) {
				continue;
			}
			buyers.push_back({static_cast<int>(ci), unmet_net, day_need,
				ref_local});
		}
		const WorldPrice::Row world_row =
			ws_.world_price.row(product, ws_.day);
		if (!seller_indices.empty() && !buyers.empty()) {
		// Compradores com menor cobertura relativa primeiro; desempate por
		// indice de cidade (ordem deterministica, sem hash).
		std::stable_sort(buyers.begin(), buyers.end(),
			[](const ArbBuyer& left, const ArbBuyer& right) {
				const double left_ratio = left.unmet_net
					/ std::max(1e-9, left.day_need);
				const double right_ratio = right.unmet_net
					/ std::max(1e-9, right.day_need);
				if (left_ratio != right_ratio) {
					return left_ratio > right_ratio;
				}
				return left.city_index < right.city_index;
			});
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			live_sellable[ci] = ws_.b2b_allocation
				? std::max(0.0,
					ws_.cities[ci].markets[product].stock
						- b2b_allocation_sell_reserve(city_demand, ci,
							product))
				: std::max(0.0,
					ws_.cities[ci].markets[product].stock
						- city_demand[offset]);
		}
		// THINK (paralelo por comprador no pool proprio): cada slot monta a
		// escada de ofertas contra o estado congelado do inicio da perna de
		// compra (estoque, `city_demand`, portos, precos de abertura, tarifa).
		// `build_offer_ladder` e' `const` e nada e' escrito no mundo, em
		// estatisticas ou na fila; cada worker escreve somente no seu slot.
		for (std::size_t b = 0; b < buyers.size(); ++b) {
			std::vector<ArbOffer>& slot_offers = buyer_slots[b].offers;
			slot_offers.clear();
			if (slot_offers.capacity() < seller_indices.size()) {
				slot_offers.reserve(seller_indices.size());
			}
		}
		auto arb_think = [this, product, &buyers, &seller_indices,
				&city_demand, &city_port, &city_to_port_dist,
				&ladder_params, &buyer_slots](std::size_t begin,
				std::size_t end) {
			for (std::size_t b = begin; b < end; ++b) {
				build_offer_ladder(product, buyers[b].city_index,
					city_demand, city_port, city_to_port_dist,
					seller_indices, ladder_params,
					buyer_slots[b].offers);
			}
		};
		pool().parallel_for(buyers.size(), arb_think, kPhaseTradeArb, 2);
		// ACT (serial, ordem fixa produto -> comprador ordenado -> oferta da
		// escada): aplica a escada do THINK com os valores VIVOS - quem vem
		// antes consome estoque/caixa/teto; o seguinte e' clampado. A escada
		// do THINK e' superconjunto da escada viva (estoque congelado >=
		// vivo): vendedor esgotado e' pulado pelo mesmo teste de estoque vivo
		// ANTES da guarda MA30 (para nao contar bloqueio de oferta que o
		// serial nem veria na escada) e a publicacao de `reference` exige ao
		// menos uma oferta viva, igual ao `offers.empty()` do caminho serial.
		for (std::size_t b = 0; b < buyers.size(); ++b) {
			if (shipments >= shipment_cap) {
				break;
			}
			const ArbBuyer& buyer = buyers[b];
			double remaining = buyer.unmet_net;
			if (remaining <= 1e-9) {
				continue;
			}
			const std::vector<ArbOffer>& buy_offers =
				buyer_slots[b].offers;
			if (buy_offers.empty()) {
				continue;
			}
			if (arb_stats_.reference[static_cast<std::size_t>(product)].empty()) {
				bool any_live_offer = false;
				for (const ArbOffer& offer : buy_offers) {
					if (live_sellable[static_cast<std::size_t>(
							offer.seller_index)] > 1e-9) {
						any_live_offer = true;
						break;
					}
				}
				if (!any_live_offer) {
					continue;
				}
				arb_stats_.reference[static_cast<std::size_t>(product)] =
					world_row.has_data ? "local_pair+ma30_guard"
						: "local_pair";
			}
			City& buyer_city = ws_.cities[static_cast<std::size_t>(
				buyer.city_index)];
			for (const ArbOffer& offer : buy_offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				// D14: 5% do preco local do comprador. A escada esta' ordenada
				// pelo entregue; o primeiro abaixo do limiar encerra o laco.
				const double spread = buyer.ref_local - offer.delivered;
				if (spread < prices.arb_min_spread * buyer.ref_local) {
					break;
				}
				const std::size_t seller_index =
					static_cast<std::size_t>(offer.seller_index);
				const double seller_sellable = live_sellable[seller_index];
				if (seller_sellable <= 1e-9) {
					continue;
				}
				// D6/M4: nao pagar a bolha da ORIGEM. MA30 com dado e' do
				// fecho anterior (a passada roda antes do finalize_day).
				if (world_row.has_data
						&& (offer.delivered - offer.unit_tariff)
							> prices.bubble_multiple * world_row.ma30) {
					++arb_stats_.guard_blocked;
					++arb_stats_.guard_blocked_by_product[
						static_cast<std::size_t>(product)];
					continue;
				}
				const bool abroad = compact_indexes_ok
					? city_nation_index[seller_index]
						!= buyer_city.nation_index
					: ws_.cities[seller_index].nation != buyer_city.nation;
				// Caixa so' PRIVADO (trade_firm_room): sem governo e sem
				// divida implicita.
				const double cash_room = buyer_city.trade_firm_room(abroad);
				double amount = std::min(remaining, prices.arb_cover_days
					* buyer.day_need);
				amount = std::min(amount, seller_sellable);
				amount = std::min(amount, cash_room
					/ std::max(1e-9, offer.delivered));
				amount = std::min(amount,
					static_cast<double>(shipment_cap - shipments));
				if (amount <= 1e-9) {
					continue;
				}
				// Tarifa > 0: `settle_shipment` recusa antes de qualquer
				// mutacao (N7). Mesmo resultado sem carregar o vendedor.
				if (offer.unit_tariff > 1e-9) {
					continue;
				}
				const bool fleet_same_landmass = compact_indexes_ok
					? city_landmass_index[seller_index]
						== buyer_city.landmass_index
					: same_landmass_city(ws_.cities[seller_index],
						buyer_city);
				const int seller_port = fleet_same_landmass ? -1
					: city_port[seller_index];
				const int buyer_port = fleet_same_landmass ? -1
					: city_port[static_cast<std::size_t>(buyer.city_index)];
				// Fast-fail bit-identico ao trecho inicial de
				// `settle_shipment` nos dois casos que dominam as falhas
				// (medido: ~1,05M de chamadas/dia, 99,7% falham por cais ou
				// frota): (1) travessia maritima sem cais num dos lados ->
				// `port_budget_limit` zera o lote e soma `amount` ao mapa
				// `port_blocked_by_nation_` da nacao sem cais; (2) mesma massa
				// de terra com frota sem capacidade/fuel (escala <= 1e-9) ->
				// soma `queued_tons = amount * (1 - escala)` a
				// `queue_today`/`missed_*` e retorna. As mesmas operacoes em
				// ponto flutuante e a mesma ordem de acumulacao sao mantidas;
				// qualquer outro caso segue para `settle_shipment`.
				bool port_clear_for_fleet = true;
				if (port_budget_on() && !fleet_same_landmass) {
					double limit = amount;
					const std::string* blocked_nation = nullptr;
					if (seller_port < 0 || buyer_port < 0) {
						limit = 0.0;
						blocked_nation = seller_port < 0
							? &ws_.cities[seller_index].nation
							: &buyer_city.nation;
					} else {
						const double seller_rest =
							port_remaining_tons(seller_port, false);
						const double buyer_rest =
							port_remaining_tons(buyer_port, false);
						if (seller_rest < limit || buyer_rest < limit) {
							if (seller_rest <= buyer_rest) {
								limit = seller_rest;
								blocked_nation = &ws_.ports[
									static_cast<std::size_t>(
										seller_port)].nation;
							} else {
								limit = buyer_rest;
								blocked_nation = &ws_.ports[
									static_cast<std::size_t>(
										buyer_port)].nation;
							}
						}
					}
					limit = std::clamp(limit, 0.0, amount);
					if (limit <= 1e-9) {
						const double blocked = amount - limit;
						if (blocked > 1e-9 && blocked_nation != nullptr
								&& !blocked_nation->empty()) {
							port_blocked_by_nation_[*blocked_nation]
								+= blocked;
						}
						continue;
					}
					if (limit < amount) {
						// `settle_shipment` ainda aplica o bloqueio parcial no
						// mapa de cais e a frota sobre o lote reduzido.
						port_clear_for_fleet = false;
					}
				}
				if (port_clear_for_fleet && compact_indexes_ok) {
					Fleet* fleet = city_fleet[seller_index];
					double scale = 1.0;
					bool fuel_limited = false;
					if (fleet != nullptr) {
						TransportDemand demand;
						const auto add_leg = [&demand, amount](
								TransportMode mode, double km) {
							if (km <= 1e-6) {
								return;
							}
							const ModeSpec& mode_spec = spec(mode);
							const double vehicles = std::ceil(amount
								/ std::max(1e-9,
									mode_spec.batch_capacity_tons));
							const double fuel = amount * km
								* mode_spec.fuel_per_ton_km;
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
						if (fleet_same_landmass) {
							if (city_pair_distance.empty()) {
								city_pair_distance.assign(
									city_count * city_count, -1.0);
							}
							const std::size_t pair_index =
								static_cast<std::size_t>(buyer.city_index)
									* city_count + seller_index;
							double& km =
								city_pair_distance[pair_index];
							if (km < 0.0) {
								km = distance_km(
									city_center[seller_index],
									city_center[static_cast<std::size_t>(
										buyer.city_index)]);
							}
							add_leg(TransportMode::Truck, km);
						} else if (seller_port >= 0 && buyer_port >= 0
								&& static_cast<std::size_t>(seller_port)
									< ws_.ports.size()
								&& static_cast<std::size_t>(buyer_port)
									< ws_.ports.size()) {
							const std::size_t port_count =
								ws_.ports.size();
							const std::size_t sp = static_cast<
								std::size_t>(seller_port);
							const std::size_t bp = static_cast<
								std::size_t>(buyer_port);
							double ship_km = 0.0;
							if (port_count <= 1024) {
								if (port_pair_distance.empty()) {
									port_pair_distance.assign(
										port_count * port_count, -1.0);
								}
								double& cached =
									port_pair_distance[
										sp * port_count + bp];
								if (cached < 0.0) {
									cached = distance_km(
										ws_.ports[sp].center,
										ws_.ports[bp].center);
								}
								ship_km = cached;
							} else {
								ship_km = distance_km(
									ws_.ports[sp].center,
									ws_.ports[bp].center);
							}
							add_leg(TransportMode::Truck,
								city_to_port_dist[seller_index]);
							add_leg(TransportMode::Ship, ship_km);
							add_leg(TransportMode::Truck,
								city_to_port_dist[
									static_cast<std::size_t>(
										buyer.city_index)]);
						}
						const auto apply = [&scale](double free_units,
								double need) {
							if (need > 1e-9) {
								scale = std::min(scale,
									std::max(0.0, free_units) / need);
							}
						};
						apply(fleet->trucks * fleet->health[0]
							- fleet->trucks_busy, demand.trucks);
						apply(fleet->ships * fleet->health[1]
							- fleet->ships_busy, demand.ships);
						apply(fleet->planes * fleet->health[2]
							- fleet->planes_busy, demand.planes);
						if (demand.diesel > 1e-9) {
							const double diesel_scale =
								std::max(0.0, fleet->diesel)
								/ demand.diesel;
							if (diesel_scale < scale) {
								scale = diesel_scale;
								fuel_limited = true;
							}
						}
						if (demand.jet_fuel > 1e-9) {
							const double jet_scale =
								std::max(0.0, fleet->jet_fuel)
								/ demand.jet_fuel;
							if (jet_scale < scale) {
								scale = jet_scale;
								fuel_limited = true;
							}
						}
						scale = std::clamp(scale, 0.0, 1.0);
					}
					const double amount_after = amount * scale;
					const double total_cost_after =
						amount_after * offer.delivered;
					bool skip = scale <= 1e-9
						|| total_cost_after <= 1e-9;
					if (!skip) {
						const double firm_room_pay = total_cost_after;
						const Money request = port_to_money_bounded(
							total_cost_after, firm_room_pay);
						skip = request.ticks <= 0;
					}
					if (skip) {
						if (scale < 1.0 && fleet != nullptr) {
							const double queued_tons =
								amount * (1.0 - scale);
							fleet->queue_today += queued_tons;
							if (fuel_limited) {
								fleet->missed_no_fuel += queued_tons;
							} else {
								fleet->missed_no_fleet += queued_tons;
							}
						}
						continue;
					}
				}
				const ArbShipmentResult settled = settle_shipment(product,
					buyer.city_index, offer.seller_index, offer, amount,
					seller_port, buyer_port, shipment_params);
				if (!settled.settled) {
					continue;
				}
				remaining -= settled.amount;
				live_sellable[seller_index] = std::max(0.0,
					seller_sellable - settled.amount);
				++shipments;
				arb_stats_.tons += settled.amount;
				arb_stats_.tons_today += settled.amount;
				arb_stats_.value += settled.paid;
				arb_stats_.value_today += settled.paid;
				arb_stats_.debit_sum += settled.paid;
				arb_stats_.credit_sum += settled.goods_value
					+ settled.freight;
				arb_stats_.spread_sum += spread;
				arb_stats_.spread_sum_today += spread;
				arb_stats_.spread_samples.push_back(spread);
				arb_stats_.spread_samples_today.push_back(spread);
				++arb_stats_.shipments;
				++arb_stats_.shipments_today;
				++arb_stats_.shipments_by_product[
					static_cast<std::size_t>(product)];
				arb_stats_.tons_by_product[static_cast<std::size_t>(product)]
					+= settled.amount;
				arb_stats_.value_by_product[static_cast<std::size_t>(product)]
					+= settled.paid;
				if (spread <= 0.0) {
					++arb_stats_.spread_le0;
					++arb_stats_.spread_le0_today;
				}
				// Publicacao: CIF sem tarifa sobre o MA30 do fecho anterior.
				if (world_row.has_data && world_row.ma30 > 0.0) {
					const double cif_over =
						(offer.delivered - offer.unit_tariff)
							/ world_row.ma30 - 1.0;
					if (std::isfinite(cif_over)) {
						arb_stats_.cif_over_ma30_sum[
							static_cast<std::size_t>(product)] += cif_over;
						++arb_stats_.cif_over_ma30_count[
							static_cast<std::size_t>(product)];
					}
				}
			}
		}
		}  // buy leg (buyers + sellers)
	// R4b-2 (rework.prices.arb_sell): perna de VENDA, DEPOIS da compra e na
	// MESMA passada. `stock_now` ja' e' liquido do comercio normal do dia; a
	// reserva de 0,5 dia (D5) e' da PROPRIA cidade que vende. O destino so'
	// recebe com falta real ou estoque abaixo da propria cobertura (N3).
	if (prices.arb_sell) {
		// C3/N3: `in_transit` recalculado DEPOIS da compra. O que o comercio
		// normal e a perna de compra ja' mandaram ao destino conta como
		// estoque a caminho (chega dia+1) e nao e' pedido de novo.
		std::fill(in_transit.begin(), in_transit.end(), 0.0);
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
		// D16 (R4b-2 t3): RESERVA LOCAL TOTAL. `daily_ref` soma a demanda local
		// realizada (familias + industria que conseguiu comprar + demais usos
		// locais, isto e', `demand - exported`) com a demanda industrial
		// OPERADA das receitas da propria cidade. A segunda parcela e' o que
		// faltava: numa cidade que produz e exporta mas nao conseguiu comprar o
		// proprio insumo no dia, `demand` e `sold_prev` sao 0 e a reserva
		// multiplicava zero. Com a regua operada (D2, piso de 5%) a cobertura
		// nunca e' zero para produto que a industria local usa.
		const std::vector<double> operated_input =
			city_operated_input_demand();
		std::vector<double> sell_reserve(n_pairs, 0.0);
		seller_indices.clear();
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const City& city = ws_.cities[ci];
			const Market& market = city.markets[product];
			const double local_demand = std::max(0.0,
				market.demand - city.exported[product]);
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			const double industry_need = offset < operated_input.size()
				? operated_input[offset] : 0.0;
			// Soma conservadora: `local_demand` ja' inclui a industria que
			// comprou; somar a regua operada cobre tambem a industria que nao
			// conseguiu comprar. O excedente e' o que sobra DEPOIS da reserva.
			const double daily_ref = std::max(
				local_demand + industry_need, market.sold_prev);
			double cover_days = prices.arb_min_cover_days;
			if (essential_in_use[static_cast<std::size_t>(product)]) {
				cover_days = std::max(cover_days, ws_.inventory_cover_days);
			}
			sell_reserve[offset] = cover_days * daily_ref;
			if (market.stock - sell_reserve[offset] > 1e-9) {
				seller_indices.push_back(static_cast<int>(ci));
			}
		}
		struct ArbSellDest {
			int city_index = -1;
			double cap = 0.0;
			double day_need = 0.0;
			double ref_local = 0.0;
		};
		std::vector<ArbSellDest> destinations;
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			if (ci >= open_prices_.size()
					|| static_cast<std::size_t>(product)
						>= open_prices_[ci].size()) {
				continue;
			}
			const City& city = ws_.cities[ci];
			const Market& market = city.markets[product];
			const double local_demand = std::max(0.0,
				market.demand - city.exported[product]);
			const double daily = std::max(local_demand, market.sold_prev);
			const std::size_t offset = ci * n_products
				+ static_cast<std::size_t>(product);
			const double inbound = offset < in_transit.size()
				? in_transit[offset] : 0.0;
			// N3: falta real do dia OU estoque abaixo da cobertura propria.
			const double unmet = std::max(0.0,
				market.effective - market.demand - inbound);
			const double cover_gap = std::max(0.0,
				ws_.inventory_cover_days * daily
					- (market.stock + inbound));
			const double cap = unmet > 1e-9 ? unmet : cover_gap;
			if (cap <= 1e-9) {
				continue;
			}
			const double ref_local =
				open_prices_[ci][static_cast<std::size_t>(product)];
			if (!(ref_local > 0.0) || !std::isfinite(ref_local)) {
				continue;
			}
			destinations.push_back({static_cast<int>(ci), cap, daily,
				ref_local});
		}
		// Destinos mais desabastecidos primeiro (falta/cobertura relativa);
		// desempate por indice de cidade. A escada de ofertas ja' ordena por
		// custo entregue com desempate completo (nacao, cidade).
		std::stable_sort(destinations.begin(), destinations.end(),
			[](const ArbSellDest& left, const ArbSellDest& right) {
				const double left_ratio = left.cap
					/ std::max(1e-9, left.day_need);
				const double right_ratio = right.cap
					/ std::max(1e-9, right.day_need);
				if (left_ratio != right_ratio) {
					return left_ratio > right_ratio;
				}
				return left.city_index < right.city_index;
			});
		// D16 (R4b-2 t3): PRIORIDADE NACIONAL. Duas rodadas deterministicas
		// sobre a MESMA lista ordenada de destinos:
		//   1) SameNation - o excedente do vendedor serve primeiro a demanda
		//      nao atendida da PROPRIA nacao (falta real/N3), mesmo que um
		//      destino estrangeiro pague premio maior (a ordem do laco vem
		//      antes de qualquer comparacao de spread entre nacoes);
		//   2) CrossNation - so' depois, e so' o que sobrou da reserva local e
		//      da rodada nacional, e' elegivel a exportacao, com as regras
		//      existentes (falta real/N3, premio >= 5%, guarda MA30/3, comida
		//      ja' filtrada acima). Sem `world_trade` a rodada 2 nao roda.
		// Copia local: o escopo da escada de COMPRA (AnyWithWorldGate) nao
		// pode ser contaminado pela rodada da venda.
		OfferLadderParams sell_ladder_params = ladder_params;
		for (int national_round = 0; national_round < 2; ++national_round) {
			if (national_round == 1
					&& !ws_.external_rework.world_trade) {
				break;
			}
			sell_ladder_params.scope = national_round == 0
				? OfferScope::SameNation : OfferScope::CrossNation;
		for (const ArbSellDest& destination : destinations) {
			if (shipments >= shipment_cap || seller_indices.empty()) {
				break;
			}
			double remaining = destination.cap;
			build_offer_ladder(product, destination.city_index, sell_reserve,
				city_port, city_to_port_dist, seller_indices,
				sell_ladder_params, offers);
			if (offers.empty()) {
				continue;
			}
			// D6/M4: nao despejar em mercado colapsado. Guarda so' com MA30;
			// no `no_data` segue o par local e a referencia e' publicada. A
			// checagem vem depois da escada para nao contar destino sem oferta
			// valida (ex.: a propria cidade vendedora, excluida no helper).
			if (world_row.has_data
					&& destination.ref_local < world_row.ma30
						/ std::max(1e-9, prices.bubble_multiple)) {
				++arb_stats_.sell_guard_blocked;
				++arb_stats_.sell_guard_blocked_by_product[
					static_cast<std::size_t>(product)];
				continue;
			}
			if (arb_stats_.sell_reference[
					static_cast<std::size_t>(product)].empty()) {
				arb_stats_.sell_reference[static_cast<std::size_t>(product)] =
					world_row.has_data ? "local_pair+ma30_guard"
						: "local_pair";
			}
			City& destination_city = ws_.cities[static_cast<std::size_t>(
				destination.city_index)];
			for (const ArbOffer& offer : offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				// D14: espelho da compra. O preco do DESTINO contra o custo
				// entregue; a escada esta' ordenada por entregue, entao o
				// primeiro abaixo do limiar encerra o laco.
				const double spread =
					destination.ref_local - offer.delivered;
				if (spread < prices.arb_min_spread
						* destination.ref_local) {
					break;
				}
				City& seller = ws_.cities[static_cast<std::size_t>(
					offer.seller_index)];
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * n_products
					+ static_cast<std::size_t>(product);
				// D5: a oferta e' o que sobra da reserva de 0,5 dia. O estoque
				// pode ter caido por vendas a destinos anteriores.
				const double offer_arb = std::max(0.0,
					seller.markets[product].stock
						- sell_reserve[seller_offset]);
				if (offer_arb <= 1e-9) {
					continue;
				}
				const bool abroad = seller.nation != destination_city.nation;
				const double cash_room = destination_city.trade_firm_room(
					abroad);
				double amount = std::min(remaining, offer_arb);
				amount = std::min(amount, cash_room
					/ std::max(1e-9, offer.delivered));
				amount = std::min(amount,
					static_cast<double>(shipment_cap - shipments));
				if (amount <= 1e-9) {
					continue;
				}
				const bool fleet_same_landmass =
					same_landmass_city(seller, destination_city);
				const int seller_port = fleet_same_landmass ? -1
					: city_port[static_cast<std::size_t>(offer.seller_index)];
				const int destination_port = fleet_same_landmass ? -1
					: city_port[static_cast<std::size_t>(
						destination.city_index)];
				const ArbShipmentResult settled = settle_shipment(product,
					destination.city_index, offer.seller_index, offer,
					amount, seller_port, destination_port,
					shipment_params);
				if (!settled.settled) {
					continue;
				}
				remaining -= settled.amount;
				++shipments;
				arb_stats_.sell_tons += settled.amount;
				arb_stats_.sell_tons_today += settled.amount;
				arb_stats_.sell_value += settled.paid;
				arb_stats_.sell_value_today += settled.paid;
				arb_stats_.sell_debit_sum += settled.paid;
				arb_stats_.sell_credit_sum += settled.goods_value
					+ settled.freight;
				arb_stats_.sell_spread_sum += spread;
				arb_stats_.sell_spread_sum_today += spread;
				arb_stats_.sell_spread_samples.push_back(spread);
				arb_stats_.sell_spread_samples_today.push_back(spread);
				++arb_stats_.sell_shipments;
				++arb_stats_.sell_shipments_today;
				if (abroad) {
					arb_stats_.sell_foreign_tons += settled.amount;
					++arb_stats_.sell_foreign_shipments;
				} else {
					arb_stats_.sell_national_tons += settled.amount;
					++arb_stats_.sell_national_shipments;
				}
				++arb_stats_.sell_shipments_by_product[
					static_cast<std::size_t>(product)];
				arb_stats_.sell_tons_by_product[
					static_cast<std::size_t>(product)] += settled.amount;
				arb_stats_.sell_value_by_product[
					static_cast<std::size_t>(product)] += settled.paid;
				if (spread <= 0.0) {
					++arb_stats_.sell_spread_le0;
					++arb_stats_.sell_spread_le0_today;
				}
				// Gate D: par vendedor x produto e tonelagem do dia. O estoque
				// diario e' lido do `ws_` no diagnostico.
				const std::pair<int, int> pair_key =
					std::make_pair(offer.seller_index, product);
				arb_stats_.sell_stock_by_pair[pair_key] = 0.0;
				arb_stats_.sell_today_by_pair[pair_key] += settled.amount;
				const bool essential_for_seller =
					uses_as_input(offer.seller_index, product);
				const auto essential_found =
					arb_stats_.sell_essential_by_pair.find(pair_key);
				if (essential_found == arb_stats_.sell_essential_by_pair.end()) {
					arb_stats_.sell_essential_by_pair[pair_key] =
						essential_for_seller;
				} else if (essential_for_seller) {
					essential_found->second = true;
				}
				// Publicacao simetrica: CIF sem tarifa sobre o MA30 anterior.
				if (world_row.has_data && world_row.ma30 > 0.0) {
					const double cif_over =
						(offer.delivered - offer.unit_tariff)
							/ world_row.ma30 - 1.0;
					if (std::isfinite(cif_over)) {
						arb_stats_.sell_cif_over_ma30_sum[
							static_cast<std::size_t>(product)] += cif_over;
						++arb_stats_.sell_cif_over_ma30_count[
							static_cast<std::size_t>(product)];
					}
				}
			}
		}
		}  // for (national_round)
	}
	}  // for (product)
	if (static_cast<int>(shipments) > shipments_start) {
		ws_.shipments_today = static_cast<int>(shipments);
	}
	if (arb_stats_.shipments_today > active_before
			&& arb_stats_.last_active_day != ws_.day) {
		arb_stats_.last_active_day = ws_.day;
		++arb_stats_.days_active;
	}
	if (arb_stats_.sell_shipments_today > sell_active_before
			&& arb_stats_.sell_last_active_day != ws_.day) {
		arb_stats_.sell_last_active_day = ws_.day;
		++arb_stats_.sell_days_active;
	}
	ws_.r3.note("shipments_arbitrage", "",
		static_cast<double>(shipments - static_cast<std::size_t>(
			shipments_start)));
}

} // namespace ogs
