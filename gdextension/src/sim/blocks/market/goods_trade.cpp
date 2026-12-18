// Mercado: comércio inter-cidades de todos os bens não alimentares (F8.2 —
// separação de `trade.cpp` em `food_trade.cpp`, `goods_trade.cpp`,
// `national.cpp` e `world.cpp`). `SimCore::trade_goods` movida byte-idêntica de
// `trade.cpp`: nenhuma linha do corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"
#include "market_internal.h"
#include "trade_payment.h"

#include "../../bop.h"
#include "../../goods_seed.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ogs {

using market_detail::same_landmass_city;

void SimCore::trade_goods() {
	// Comércio inter-cidades de TODOS os bens não alimentares (insumos e bens
	// industriais). A cesta alimentar continua no trade_food (validado);
	// aqui a demanda é a necessidade DIÁRIA das construções locais (receitas ou
	// insumo legado). Reaproveita a mesma malha de rotas/frete/portos do
	// comércio de alimento: caminhão na mesma massa de terra, navio entre
	// massas com porto nacional nas duas pontas.
	if (ws_.cities.empty() || ws_.products <= 0) {
		return;
	}
	OGS_SIM_ZONE(kPhaseTradeGoods);
	// Zonas acumuladoras por comprador (A7): zeram antes do laço do dia.
	OGS_SIM_PHASE_RESET(kPhaseTradeGoodsCand);
	OGS_SIM_PHASE_RESET(kPhaseTradeGoodsOffers);
	OGS_SIM_PHASE_RESET(kPhaseTradeGoodsSettle);
	const std::size_t city_count = ws_.cities.size();
	// Necessidade diária de insumo por cidade/produto (capacidade nominal,
	// não a produção do dia: o estoque-alvo é o que mantém a fábrica operando).
	std::vector<double> city_demand = city_input_demand();
	// ESCALA §17/G4 (combo day0_realistic + basket_reanchor + day0_goods):
	// o comprador FAMILIA de bens finais entra no mesmo `trade_goods` que ja'
	// atende insumo. O alvo e' estoque de varejo (`daily x cover_days`), nao
	// spot: a compra chega pelo `phase_arrival` existente. `daily` e' a
	// demanda FINANCIADA de ontem (G5); sem sinal, nao ha' pedido.
	const bool g4_retail = ws_.day0_goods && ws_.day0_realistic
		&& ws_.basket_reanchor;
	if (g4_retail && ws_.goods_demand_prev.size() == city_demand.size()) {
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			for (int product = 0; product < ws_.products; ++product) {
				if (!goods_seed::is_final_goods(
						ws_.product_names[static_cast<std::size_t>(product)])) {
					continue;
				}
				const std::size_t offset =
					ci * static_cast<std::size_t>(ws_.products)
					+ static_cast<std::size_t>(product);
				city_demand[offset] += std::max(0.0,
					ws_.goods_demand_prev[offset]);
			}
		}
	}
	// Trânsito a caminho da cidade, por produto.
	std::vector<double> in_transit(city_demand.size(), 0.0);
	for (const Shipment& shipment : ws_.in_transit) {
		const auto found = ws_.city_lookup.find(shipment.to_city);
		if (found == ws_.city_lookup.end()) {
			continue;
		}
		const std::size_t offset =
			static_cast<std::size_t>(found->second) * static_cast<std::size_t>(ws_.products)
			+ static_cast<std::size_t>(shipment.product);
		if (offset < in_transit.size()) {
			in_transit[offset] += shipment.amount;
		}
	}
	// Porto nacional de cada cidade (mesma nação + massa de terra). Sem porto,
	// a cidade só comercia por caminhão dentro da própria massa.
	std::vector<int> city_port(city_count, -1);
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
			const auto found = ports_by_region.find(city.nation + '\n' + city.landmass);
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
		}
	}
	// Grade espacial (~250 km por célula) para os K vizinhos.
	const double cell = kTradeCellMapUnits;
	const int grid_w = std::max(1, static_cast<int>(std::ceil(kMapWidth / cell)));
	const int grid_h = std::max(1, static_cast<int>(std::ceil(kMapHeight / cell)));
	std::vector<std::vector<int>> grid(static_cast<std::size_t>(grid_w * grid_h));
	auto cell_index = [cell, grid_w, grid_h](const MapPoint& point) {
		const int ix = std::clamp(static_cast<int>(point.x / cell), 0, grid_w - 1);
		const int iy = std::clamp(static_cast<int>(point.y / cell), 0, grid_h - 1);
		return iy * grid_w + ix;
	};
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		grid[static_cast<std::size_t>(cell_index(ws_.cities[ci].center))]
			.push_back(static_cast<int>(ci));
	}
	const int k_neighbors = std::max(1, ws_.trade_neighbors);
	const int k_external = std::max(0, ws_.trade_external);
	const bool shared_shipment_cap =
		ws_.external_rework.national_layer || port_budget_on();
	const std::size_t shipment_cap = port_budget_on()
		? fleet_iteration_guard()
		: (shared_shipment_cap
			? kMaxShipmentsPerDayShared : kMaxShipmentsPerDay);
	std::size_t shipments = shared_shipment_cap
		? static_cast<std::size_t>(std::max(0, ws_.shipments_today)) : 0;
	const std::size_t shipments_start = shipments;
	{
		OGS_SIM_ZONE(kPhaseTradeGoodsLoop);
		// Itera só os produtos com demanda E oferta no dia (nunca 114 × cidades).
		for (int product = 0; product < ws_.products && shipments < shipment_cap;
				++product) {
		if (food_calories(product) > 0.0) {
			continue;  // cesta alimentar: trade_food
		}
		struct Buyer {
			int city_index;
			double gap;
			double daily;
		};
		struct Seller {
			int city_index;
			double sellable;
			double price;
		};
		std::vector<Buyer> buyers;
		std::vector<Seller> sellers;
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * static_cast<std::size_t>(ws_.products)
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
			// Vendedor: estoque acima da própria necessidade de 1 dia.
			const double own_need = ws_.b2b_allocation
				? b2b_allocation_sell_reserve(city_demand, ci, product)
				: daily;
			const double sellable = stock - own_need;
			if (sellable > 1e-9 && market.price > 0.0) {
				sellers.push_back({static_cast<int>(ci), sellable,
					market.price * competitiveness(ws_.cities[ci].nation)});
			}
		}
		if (buyers.empty() || sellers.empty()) {
			continue;
		}
		std::stable_sort(buyers.begin(), buyers.end(),
			[](const Buyer& left, const Buyer& right) {
				return left.gap / std::max(1e-9, left.daily)
					> right.gap / std::max(1e-9, right.daily);
			});
		// Ofertas globais mais baratas: o "mercado externo" do comprador.
		std::vector<int> cheapest(sellers.size());
		for (std::size_t i = 0; i < cheapest.size(); ++i) {
			cheapest[i] = static_cast<int>(i);
		}
		std::stable_sort(cheapest.begin(), cheapest.end(),
			[&sellers](int left, int right) {
				return sellers[static_cast<std::size_t>(left)].price
					< sellers[static_cast<std::size_t>(right)].price;
			});
		for (Buyer& buyer : buyers) {
			if (shipments >= shipment_cap) {
				break;
			}
			City& buyer_city = ws_.cities[static_cast<std::size_t>(buyer.city_index)];
			const std::size_t buyer_offset =
				static_cast<std::size_t>(buyer.city_index) * static_cast<std::size_t>(ws_.products)
				+ static_cast<std::size_t>(product);
			double remaining = std::max(0.0, buyer.gap);
			if (remaining <= 1e-9) {
				continue;
			}
			// Candidatos: K vizinhos vendedores + M ofertas mais baratas.
			std::vector<int> candidates;
			{
			OGS_SIM_ZONE_ADD(kPhaseTradeGoodsCand);
			const int bx = std::clamp(
				static_cast<int>(buyer_city.center.x / cell), 0, grid_w - 1);
			const int by = std::clamp(
				static_cast<int>(buyer_city.center.y / cell), 0, grid_h - 1);
			const int max_radius = std::min(8,
				std::max(std::max(bx, grid_w - 1 - bx), std::max(by, grid_h - 1 - by)));
			int cells_budget = std::min(grid_w * grid_h, 512);
			for (int radius = 0; radius <= max_radius && cells_budget > 0; ++radius) {
				if (static_cast<int>(candidates.size()) >= k_neighbors) {
					break;
				}
				for (int ix = bx - radius; ix <= bx + radius; ++ix) {
					for (int iy = by - radius; iy <= by + radius; ++iy) {
						if (ix != bx - radius && ix != bx + radius
								&& iy != by - radius && iy != by + radius) {
							continue;
						}
						if (ix < 0 || ix >= grid_w || iy < 0 || iy >= grid_h
								|| cells_budget <= 0) {
							continue;
						}
						--cells_budget;
						for (const int si : grid[static_cast<std::size_t>(iy * grid_w + ix)]) {
							if (si == buyer.city_index) {
								continue;
							}
							const std::size_t offset =
								static_cast<std::size_t>(si) * static_cast<std::size_t>(ws_.products)
								+ static_cast<std::size_t>(product);
							const double candidate_reserve = ws_.b2b_allocation
								? b2b_allocation_sell_reserve(city_demand,
									static_cast<std::size_t>(si), product)
								: city_demand[offset];
							if (city_demand[offset] >= 0.0
									&& ws_.cities[static_cast<std::size_t>(si)]
										.markets[product].stock
										- candidate_reserve > 1e-9) {
								candidates.push_back(si);
							}
						}
					}
				}
			}
			const int external_limit = std::min(k_external,
				static_cast<int>(cheapest.size()));
			for (int i = 0; i < external_limit; ++i) {
				const int si = sellers[static_cast<std::size_t>(
					cheapest[static_cast<std::size_t>(i)])].city_index;
				if (si != buyer.city_index) {
					candidates.push_back(si);
				}
			}
			std::sort(candidates.begin(), candidates.end());
			candidates.erase(std::unique(candidates.begin(), candidates.end()),
				candidates.end());
			}
			struct Offer {
				int seller_index;
				double unit_cost;      // âncora: origem + frete + tarifa (ordena)
				double unit_freight;
				double origin_anchor;  // origem efetiva na âncora
				double unit_tariff;
				double delivered;      // moeda do comprador (exibição)
			};
			std::vector<Offer> offers;
			{
			OGS_SIM_ZONE_ADD(kPhaseTradeGoodsOffers);
			offers.reserve(candidates.size());
			for (const int si : candidates) {
				City& seller = ws_.cities[static_cast<std::size_t>(si)];
				const std::size_t offset =
					static_cast<std::size_t>(si) * static_cast<std::size_t>(ws_.products)
					+ static_cast<std::size_t>(product);
				const double offer_reserve = ws_.b2b_allocation
					? b2b_allocation_sell_reserve(city_demand,
						static_cast<std::size_t>(si), product)
					: city_demand[offset];
				if (seller.markets[product].stock - offer_reserve <= 1e-9) {
					continue;
				}
				double unit_freight = 0.0;
				if (same_landmass_city(seller, buyer_city)) {
					unit_freight = leg_unit_freight(TransportMode::Truck,
						distance_km(seller.center, buyer_city.center));
				} else {
					const int seller_port = city_port[static_cast<std::size_t>(si)];
					const int buyer_port = city_port[static_cast<std::size_t>(buyer.city_index)];
					if (seller_port < 0 || buyer_port < 0) {
						continue;
					}
					const Port& sp = ws_.ports[static_cast<std::size_t>(seller_port)];
					const Port& bp = ws_.ports[static_cast<std::size_t>(buyer_port)];
					unit_freight =
						leg_unit_freight(TransportMode::Truck,
							distance_km(seller.center, sp.center))
						+ leg_unit_freight(TransportMode::Ship,
							distance_km(sp.center, bp.center))
						+ leg_unit_freight(TransportMode::Truck,
							distance_km(bp.center, buyer_city.center));
				}
				const double origin_anchor = seller.markets[product].price
					* competitiveness(seller.nation);
				const double tariff_factor =
					tariff_rate_cities(buyer_city, seller, product);
				const double unit_tariff =
					(origin_anchor + unit_freight) * tariff_factor;
				const double delivered_anchor =
					origin_anchor + unit_freight + unit_tariff;
				const double buyer_fx = fx_rate(buyer_city.nation);
				const double delivered =
					delivered_anchor / std::max(1e-9, buyer_fx);
				offers.push_back({si, delivered_anchor,
					unit_freight, origin_anchor, unit_tariff,
					delivered});
			}
			std::stable_sort(offers.begin(), offers.end(),
				[](const Offer& left, const Offer& right) {
					return left.unit_cost < right.unit_cost;
				});
			}
			{
			OGS_SIM_ZONE_ADD(kPhaseTradeGoodsSettle);
			for (const Offer& offer : offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				City& seller = ws_.cities[static_cast<std::size_t>(offer.seller_index)];
				// R3c: o cross-border de bens e feito por `trade_world` antes
				// desta fase; aqui so o comercio domestico (sem dupla compra).
				if (ws_.external_rework.world_trade
						&& seller.nation != buyer_city.nation) {
					continue;
				}
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * static_cast<std::size_t>(ws_.products)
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
				// Capacidade de transporte do comprador (mesmo teto do alimento).
				double imported_total = 0.0;
				for (int p = 0; p < ws_.products; ++p) {
					imported_total += buyer_city.imported[p];
				}
				const double room = std::max(0.0,
					buyer_city.simulation_population * kTradeCapacityPerCapita
					- imported_total);
				double amount = std::min(remaining, std::min(sellable, room));
				if (amount <= 1e-9) {
					continue;
				}
				// Pagamento: firma doméstica (comprador) -> firma vendedora +
				// frete ao serviço do comprador. Governo cobre o que a firma não
				// puder (insumo essencial), conservando o dinheiro.
				// R1a (QA t167): só o vendedor de fora do país é pagamento
				// EXTERNO; outra cidade do mesmo país usa o sub-saldo.
				const bool abroad = seller.nation != buyer_city.nation;
				const double unit_cost = offer.unit_cost;
				// G4: familia e' a compradora FINAL do varejo. Como no
				// `trade_food` (mesmo precedente), quando firma+governo nao
				// cobrem a carga a poupanca das familias paga; o bem chega ao
				// mercado e ela o compra no dia seguinte — o mesmo dinheiro,
				// nao uma transferencia nova. Sem a flag, so' firma+governo.
				const double savings = g4_retail
					? (ws_.external_rework.freight_owner
						? household_payable(buyer_city.pop)
						: std::max(0.0, port_to_double(
							buyer_city.pop.savings)))
					: 0.0;
				const double payable = buyer_city.trade_firm_room(abroad,
						amount * unit_cost)
					+ std::max(0.0,
						port_to_double(buyer_city.government_budget))
					+ savings;
				if (amount * unit_cost > payable) {
					amount = unit_cost > 0.0 ? payable / unit_cost : 0.0;
				}
				if (amount <= 1e-9) {
					continue;
				}
				// ESCALA §17.13/B2: mesmo teto por cais da comida. Bens usam o
				// resto inteiro (a reserva da comida ja' foi gasta/liberada
				// antes desta fase); a diferenca vira `port_blocked_t`.
				if (port_budget_on() && !same_landmass_city(seller, buyer_city)) {
					const int seller_port_index =
						city_port[static_cast<std::size_t>(offer.seller_index)];
					const int buyer_port_index =
						city_port[static_cast<std::size_t>(buyer.city_index)];
					const double allowed = port_budget_limit(seller_port_index,
						buyer_port_index, seller.nation, buyer_city.nation,
						false, amount);
					if (allowed <= 1e-9) {
						continue;
					}
					amount = allowed;
				}
				// F4: frota livre + combustível da nação vendedora. Sem veículo
				// ou sem fuel a carga não sai (a fila do dia alimenta a reposição
				// do governo); com capacidade parcial, embarca proporcional.
				const bool fleet_same_landmass =
					same_landmass_city(seller, buyer_city);
				TransportDemand transport = route_demand(seller, buyer_city,
					fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(
						offer.seller_index)],
					fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(
						buyer.city_index)], amount);
				bool fuel_limited = false;
				const double fleet_scale = fleet_capacity_scale(
					seller.nation, transport, fuel_limited);
				if (fleet_scale < 1.0) {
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
					if (fleet_scale <= 1e-9) {
						continue;
					}
					amount *= fleet_scale;
					transport = route_demand(seller, buyer_city,
						fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(
							offer.seller_index)],
						fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(
							buyer.city_index)], amount);
				}
				const double total_cost = amount * unit_cost;
				const double firm_share = std::min(total_cost,
					buyer_city.trade_firm_room(abroad));
				const double gov_share = std::min(total_cost - firm_share,
					std::max(0.0,
						port_to_double(buyer_city.government_budget)));
				const double savings_share = g4_retail
					? std::max(0.0, total_cost - firm_share - gov_share) : 0.0;
				const double paid = firm_share + gov_share + savings_share;
				if (paid <= 1e-9) {
					continue;
				}
				const double goods_value = amount * offer.origin_anchor;
				const double freight = amount * offer.unit_freight;
				const double tariff_paid = amount * offer.unit_tariff;
				// B4 (fix dia-0): o lote inteiro passa UMA vez pela porta de
				// ticks (bens + frete + tarifa) e os pagadores debitam EXATAMENTE
				// esse total. As duas reparticoes sao por maior-resto (soma
				// exata) e a fatia do governo fica presa ao orcamento em ticks.
				market::TradePayment payment =
					market::split_trade_payment(paid, goods_value, freight,
						tariff_paid, firm_share, gov_share, savings_share,
						port_to_double(buyer_city.government_budget));
				if (payment.credited().ticks <= 0) {
					continue;
				}
				const Money savings_charged = payment.savings.ticks > 0
					? charge_households(buyer_city.pop, payment.savings)
					: Money{};
				const double firm_paid = buyer_city.trade_firm_pay(abroad,
					port_to_double(payment.firm),
					abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
				if (buyer_city.r1_diag && abroad) {
					// R1a (t163): comercio internacional do dia (valor de origem).
					buyer_city.r1_import_abroad += goods_value;
					seller.r1_export_abroad += goods_value;
				}
				// D-139 (leva 2): o contador debita o MESMO `Money` do rateio.
				buyer_city.government_budget -= payment.government;
				// Caca de conservacao: o lote credita so' o que os pagadores
				// debitaram de fato (firma/claim e poupanca podem pagar menos).
				const double firm_refund = market::cap_trade_payment(payment,
					firm_paid, savings_charged, goods_value, freight,
					tariff_paid);
				if (firm_refund > 0.0) {
					buyer_city.firm_receive(firm_refund);
				}
				seller.firm_receive(port_to_double(payment.goods));
				// R3b: frete ao dono da frota (origem do embarque) com a flag;
				// OFF, o caminho historico (comprador credita a si mesmo).
				settle_freight(buyer_city, seller, payment.freight);
				buyer_city.government_budget += payment.tariff;
				buyer_city.tariff_revenue += payment.tariff;

				seller.markets[product].stock -= amount;
				seller.markets[product].desired += amount;
				seller.markets[product].demand += amount;
				seller.markets[product].sold += amount;
				seller.markets[product].effective += amount;
				seller.revenue_by_product[product] += payment.goods;
				seller.exported[product] += amount;
				seller.export_value[product] += payment.goods;
				// R3.0 (sonda): comercio internacional de bens (FOB, frete e
				// tarifa do comprador) para o futuro BoP.
				if (ws_.r3.enabled && abroad) {
					const std::string& product_id =
						ws_.product_names[static_cast<std::size_t>(product)];
					ws_.r3.note_export_real(seller.nation, product_id,
						port_to_double(payment.goods), amount);
					ws_.r3.note_import_real(buyer_city.nation, product_id,
						port_to_double(payment.goods), amount);
					ws_.r3.note("goods_export_fob", seller.nation,
						port_to_double(payment.goods));
					ws_.r3.note("goods_import_fob", buyer_city.nation,
						port_to_double(payment.goods));
					ws_.r3.note("freight_cross_border", buyer_city.nation,
						port_to_double(payment.freight));
					ws_.r3.note("tariff_cross_border", buyer_city.nation,
						port_to_double(payment.tariff));
				}
				// R3e: par de CA FOB (soma zero; domestico cancela).
				bop::note_ca(ws_, seller.nation,
					port_to_double(payment.goods));
				bop::note_ca(ws_, buyer_city.nation,
					-port_to_double(payment.goods));
				buyer_city.imported[product] += amount;
				buyer_city.import_value[product] +=
					payment.goods + payment.freight;
				buyer_city.import_freight[product] += payment.freight;

				TradeOrder order;
				order.from_city = seller.id;
				order.to_city = buyer_city.id;
				order.from_nation = seller.nation;
				order.to_nation = buyer_city.nation;
				const double lane_km = distance_km(seller.center, buyer_city.center);
				order.scope = (seller.nation == buyer_city.nation
					|| lane_km <= kRegionalRadiusKm)
					? MarketScope::Regional : MarketScope::International;
				order.product = product;
				order.amount = amount;
				order.origin_price = offer.origin_anchor
					/ std::max(1e-9, fx_rate(seller.nation));
				order.origin_price_anchor = offer.origin_anchor;
				order.tariff = port_to_double(payment.tariff);
				order.delivered_price = offer.delivered;
				order.fx_rate = fx_rate(buyer_city.nation);
				order.seller_fx_rate = fx_rate(seller.nation);
				order.buyer_currency = currency_code(buyer_city.nation);
				order.seller_currency = currency_code(seller.nation);
				// F5: a cotação que forma o preço interno é o CIF do bem na
				// âncora (origem efetiva + tarifa), sem o frete-serviço — mesma
				// regra do comércio de comida.
				buyer_city.import_price[product] = offer.origin_anchor
					+ offer.unit_tariff;
				double total_transit = 0.0;
				double total_freight_cost = 0.0;
				double port_delay_days = 0.0;
				if (same_landmass_city(seller, buyer_city)) {
					Leg leg = make_leg(TransportMode::Truck, seller.id, buyer_city.id,
						seller.center, buyer_city.center, amount);
					total_transit = leg.transit_hours;
					total_freight_cost = leg.cost;
					order.legs.push_back(std::move(leg));
				} else {
					const int seller_port = city_port[static_cast<std::size_t>(
						offer.seller_index)];
					const int buyer_port = city_port[static_cast<std::size_t>(buyer.city_index)];
					if (seller_port >= 0 && buyer_port >= 0) {
						Port& sp = ws_.ports[static_cast<std::size_t>(seller_port)];
						Port& bp = ws_.ports[static_cast<std::size_t>(buyer_port)];
						if (distance_km(seller.center, sp.center) > 1.0) {
							Leg leg = make_leg(TransportMode::Truck, seller.id, sp.id,
								seller.center, sp.center, amount);
							total_transit += leg.transit_hours;
							total_freight_cost += leg.cost;
							order.legs.push_back(std::move(leg));
						}
						{
							Leg leg = make_leg(TransportMode::Ship, sp.id, bp.id,
								sp.center, bp.center, amount);
							total_transit += leg.transit_hours;
							total_freight_cost += leg.cost;
							order.legs.push_back(std::move(leg));
						}
						if (distance_km(bp.center, buyer_city.center) > 1.0) {
							Leg leg = make_leg(TransportMode::Truck, bp.id, buyer_city.id,
								bp.center, buyer_city.center, amount);
							total_transit += leg.transit_hours;
							total_freight_cost += leg.cost;
							order.legs.push_back(std::move(leg));
						}
						total_transit += 2.0 * kPortHandlingHours;
						// B8: `port_charge` ja' devolve ticks; a conta limitada
						// (contador municipal) debita e devolve o EFETIVO no
						// mesmo tipo, e o frete recebe exatamente esse `Money`.
						Money demurrage = Money{};
						port_delay_days += port_charge(sp, amount, demurrage);
						port_delay_days += port_charge(bp, amount, demurrage);
						const Money demurrage_paid =
							treasury::take_budget_money(buyer_city, demurrage);
						// R3b: demurrage e frete de porta – vai ao setor
						// privado da origem com a flag (OFF, ao comprador).
						settle_demurrage(buyer_city, seller, demurrage_paid);
						total_freight_cost += port_to_double(demurrage_paid);
						total_transit += port_delay_days * kHoursPerDay;
					}
				}
				order.transit_hours = total_transit;
				order.freight_cost = total_freight_cost;
				ws_.last_orders.push_back(std::move(order));
				const int arrival_day =
					ws_.day + 1 + static_cast<int>(std::ceil(port_delay_days));
				// F4: reserva os veículos até a chegada e debita o combustível.
				// `transport` já é o embarque do lote final (recalculado acima
				// quando a frota limitou a carga; senão, o cálculo inicial) — a
				// 3ª chamada era idêntica e só repetia o haversine. Bit-idêntico.
				fleet_reserve(seller.nation, transport);
				Shipment shipment;
				shipment.to_city = buyer_city.id;
				shipment.product = product;
				shipment.amount = amount;
				shipment.arrival_day = arrival_day;
				shipment.fleet_nation = seller.nation;
				// Caminhões de coleta/entrega voltam no mesmo dia (ver
				// trade_food); o navio fica reservado até a chegada.
				shipment.fleet_trucks = fleet_same_landmass ? transport.trucks : 0.0;
				shipment.fleet_ships = transport.ships;
				shipment.fleet_planes = transport.planes;
				shipment.diesel = transport.diesel;
				shipment.jet_fuel = transport.jet_fuel;
				ws_.in_transit.push_back(std::move(shipment));
				in_transit[buyer_offset] += amount;
				remaining -= amount;
				++shipments;
			}
			}
		}
		}
	}
	if (shared_shipment_cap) {
		ws_.shipments_today = static_cast<int>(shipments);
	}
	// Medicao (so com a sonda): embarques de bens do dia.
	ws_.r3.note("shipments_goods", "",
		static_cast<double>(shipments - shipments_start));
}

}  // namespace ogs
