// Módulo de domínio: comércio (S9 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../bop.h"
#include "../../crisis.h"
#include "../../goods_seed.h"
#include "../../blocks/power/power_internal.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "market_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace ogs {

using market_detail::same_landmass_city;

std::vector<double> SimCore::city_input_demand() const {
	// R4b-0 (M1): a conta de `trade.cpp:1177/1750/2216` passa a ter uma
	// unica implementacao. Capacidade nominal (nao a producao do dia) x
	// insumo da receita ou insumo legado. Ordem de soma identica a das tres
	// copias originais: cidade -> predio -> slot da receita.
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	std::vector<double> city_demand(city_count * n_products, 0.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		const City& city = ws_.cities[ci];
		for (const int bi : ws_.buildings_by_city[ci]) {
			const Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			const double capacity = building.capacity * building.output_scale;
			if (capacity <= 0.0) {
				continue;
			}
			if (building.recipe >= 0
					&& building.recipe < static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe =
					ws_.recipes[static_cast<std::size_t>(building.recipe)];
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int product = recipe.inputs[slot];
					if (product < 0 || product >= ws_.products) {
						continue;
					}
					city_demand[ci * n_products + static_cast<std::size_t>(product)]
						+= capacity * recipe.input_qty[slot] / recipe.yield;
				}
			} else if (building.input_product >= 0
					&& building.input_product < ws_.products) {
				city_demand[ci * n_products
						+ static_cast<std::size_t>(building.input_product)]
					+= capacity * building.input_per_output;
			}
		}
	}
	// §17.16 (fecho da Parte E): a lavoura e' consumidora de `fertilizer` como
	// qualquer predio. A MESMA taxa da compra real
	// (`agriculture.cpp::buy_fertilizer` = lote da janela em curso / duracao)
	// entra nesta lista — que e' o alvo de estoque da camada de comercio de
	// TODO consumidor. Sem a linha, a compra local nunca vira pedido
	// nacional/mundial: `coverage` nao ve `fertilizer`/`phosphate`, a fabrica
	// nao tem venda e o sinal de reabertura (C-REOPEN) fica cego para a raiz.
	// Nao e' dupla contagem: aqui e' demanda de ESTOQUE-ALVO (como a
	// capacidade nominal das fabricas); a tonelada consumida continua saindo
	// so' de `buy_fertilizer`. So' com `day0_goods` ON.
	if (ws_.day0_goods) {
		const std::vector<double> agriculture =
			agriculture_fertilizer_demand_posted(ws_);
		if (agriculture.size() == city_demand.size()) {
			for (std::size_t at = 0; at < city_demand.size(); ++at) {
				city_demand[at] += agriculture[at];
			}
		}
	}
	// Leva P (etapa 1 / P1): combustivel das usinas JA' DESPACHADAS no dia.
	// A lista e' a taxa do dia (t/dia) por cidade x produto, montada no fim de
	// `phase_power`; a tonelada consumida continua saindo so' da compra real
	// (`phase_power_settle`). Sem a linha, o pedido da usina nunca vira pedido
	// nacional/mundial e `coverage` nao ve' gas/carvao/uranio. Vazia com OFF.
	if (!ws_.power_fuel_demand.empty()
			&& ws_.power_fuel_demand.size() == city_demand.size()) {
		for (std::size_t at = 0; at < city_demand.size(); ++at) {
			city_demand[at] += ws_.power_fuel_demand[at];
		}
	}
	return city_demand;
}

std::vector<double> SimCore::city_operated_input_demand() const {
	// D16 (R4b-2 t3): mesma ordem de soma de `city_input_demand`, mas com a
	// REGUA OPERADA do R4a (D2): capacidade x output_scale x `operating_of`.
	// O piso de 5% de `operating_of` para industria e' o que impede a reserva
	// de virar zero quando a planta ficou sem estoque no proprio dia (o caso
	// do exportador puro: `market.demand == 0`, `sold_prev == 0`).
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	std::vector<double> city_demand(city_count * n_products, 0.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		if (ci >= ws_.buildings_by_city.size()) {
			continue;
		}
		const City& city = ws_.cities[ci];
		for (const int bi : ws_.buildings_by_city[ci]) {
			if (bi < 0 || static_cast<std::size_t>(bi) >= ws_.buildings.size()) {
				continue;
			}
			const Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			const double capacity = building.capacity * building.output_scale;
			if (capacity <= 0.0) {
				continue;
			}
			const double operating = operating_of(city, building);
			if (!(operating > 0.0)) {
				continue;
			}
			if (building.recipe >= 0
					&& building.recipe < static_cast<int>(ws_.recipes.size())) {
				const Recipe& recipe =
					ws_.recipes[static_cast<std::size_t>(building.recipe)];
				if (!(recipe.yield > 0.0)) {
					continue;
				}
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int product = recipe.inputs[slot];
					if (product < 0 || product >= ws_.products) {
						continue;
					}
					city_demand[ci * n_products
							+ static_cast<std::size_t>(product)]
						+= capacity * operating * recipe.input_qty[slot]
							/ recipe.yield;
				}
			} else if (building.input_product >= 0
					&& building.input_product < ws_.products) {
				city_demand[ci * n_products
						+ static_cast<std::size_t>(building.input_product)]
					+= capacity * operating * building.input_per_output;
			}
		}
	}
	return city_demand;
}

bool SimCore::b2b_on() const {
	// O B2B e' composicao das camadas nacional + mundial (o loader desliga e
	// avisa quando falta uma); exigir as duas aqui mantem o caminho OFF sem
	// nenhuma fase nova mesmo se a flag for ligada por um teste isolado.
	return ws_.external_rework.b2b_v1
		&& ws_.external_rework.national_layer
		&& ws_.external_rework.world_trade;
}

std::vector<double> SimCore::b2b_contract_demand() const {
	if (!b2b_on()) {
		return {};
	}
	// O fluxo ja' modelado: insumo industrial + combustivel da usina +
	// fertilizante da lavoura. A parcela de bem final do varejo (G4) NAO entra
	// aqui -- ela e' adicionada em `trade_goods` e continua no caminho antigo.
	return city_input_demand();
}

void SimCore::reset_b2b_counters_if_new_day() {
	if (!b2b_on()) {
		return;
	}
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	if (b2b_counter_day_ == ws_.day
			&& ws_.b2b_posted_t.size() == n_products) {
		return;
	}
	// F2: antes de zerar, retrata o CASADO/POSTADO do dia anterior. O alvo do
	// produtor (phase_production) roda antes do contrato do dia e precisa do
	// realizado de ontem; o dia em que os contadores mudam e' a unica janela
	// correta para o retrato. Num primeiro dia (ou apos load, que recomeca o
	// marcador em -1) o retrato usa os contadores correntes do save.
	const bool day_changed = b2b_counter_day_ != ws_.day;
	if (day_changed) {
		b2b_prev_matched_t_.assign(n_products, 0.0);
		if (ws_.b2b_matched_national_t.size() == n_products
				&& ws_.b2b_matched_world_t.size() == n_products) {
			for (std::size_t product = 0; product < n_products;
					++product) {
				b2b_prev_matched_t_[product] =
					ws_.b2b_matched_national_t[product]
					+ ws_.b2b_matched_world_t[product];
			}
		}
		if (ws_.b2b_posted_t.size() == n_products) {
			b2b_prev_posted_t_ = ws_.b2b_posted_t;
		} else {
			b2b_prev_posted_t_.assign(n_products, 0.0);
		}
		// F2 (a1): a janela do alvo tem a MESMA largura de
		// `inventory_cover_days` (o horizonte que o proprio alvo dimensiona).
		// Anexa o retrato de ontem ao anel; anel vazio = caminho de 1 dia.
		const int cover = std::max(1,
			static_cast<int>(std::floor(ws_.inventory_cover_days)));
		const std::size_t window_size =
			static_cast<std::size_t>(cover) * n_products;
		if (ws_.b2b_window_cover != cover
				|| ws_.b2b_posted_window.size() != window_size
				|| ws_.b2b_matched_window.size() != window_size) {
			ws_.b2b_window_cover = cover;
			ws_.b2b_posted_window.assign(window_size, 0.0);
			ws_.b2b_matched_window.assign(window_size, 0.0);
			ws_.b2b_window_pos = 0;
			ws_.b2b_window_filled = 0;
		}
		const std::size_t slot =
			static_cast<std::size_t>(ws_.b2b_window_pos);
		for (std::size_t product = 0; product < n_products; ++product) {
			const std::size_t at = slot * n_products + product;
			ws_.b2b_posted_window[at] = product < b2b_prev_posted_t_.size()
				? std::max(0.0, b2b_prev_posted_t_[product]) : 0.0;
			ws_.b2b_matched_window[at] = product < b2b_prev_matched_t_.size()
				? std::max(0.0, b2b_prev_matched_t_[product]) : 0.0;
		}
		ws_.b2b_window_pos = (ws_.b2b_window_pos + 1) % cover;
		ws_.b2b_window_filled = std::min(cover,
			ws_.b2b_window_filled + 1);
	}
	ws_.b2b_demand_t.assign(n_products, 0.0);
	ws_.b2b_posted_t.assign(n_products, 0.0);
	ws_.b2b_matched_national_t.assign(n_products, 0.0);
	ws_.b2b_matched_world_t.assign(n_products, 0.0);
	ws_.b2b_matched_value.assign(n_products, 0.0);
	ws_.b2b_matched_value_national.assign(n_products, 0.0);
	ws_.b2b_matched_value_world.assign(n_products, 0.0);
	ws_.b2b_matched_fob_national.assign(n_products, 0.0);
	ws_.b2b_matched_fob_world.assign(n_products, 0.0);
	ws_.b2b_matched_freight_national.assign(n_products, 0.0);
	ws_.b2b_matched_freight_world.assign(n_products, 0.0);
	ws_.b2b_blocked_port_t.assign(n_products, 0.0);
	ws_.b2b_blocked_cash_t.assign(n_products, 0.0);
	ws_.b2b_blocked_cash_value.assign(n_products, 0.0);
	ws_.b2b_blocked_fleet_t.assign(n_products, 0.0);
	ws_.b2b_import_residual_t.assign(n_products, 0.0);
	b2b_contract_room_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_delivered_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_paid_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_price_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_cash_blocked_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_port_blocked_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_contract_fleet_blocked_day_.assign(
		ws_.cities.size() * n_products, 0.0);
	b2b_national_done_ = false;
	b2b_world_done_ = false;
	b2b_counter_day_ = ws_.day;
}

void SimCore::trade_b2b_contracts(bool cross_nation,
		std::size_t shipment_cap, std::size_t& shipments,
		const std::vector<double>& city_demand,
		std::vector<double>& in_transit,
		const std::vector<int>& city_port,
		const std::vector<double>& city_to_port_dist) {
	// ESCALA §19.13: contrato de FLUXO comprador-grande -> produtor, antes do
	// spot da mesma camada. Nacional primeiro (`cross_nation=false`), mundial
	// depois, e a mundial so' cobre o RESIDUO do contrato do dia. O lote e'
	// admitido por caixa + cais (B2) + frota; o proxy por habitante fica no
	// spot (nao no contrato), como manda o desenho.
	if (!b2b_on()) {
		return;
	}
	const std::size_t city_count = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	if (city_demand.size() != city_count * n_products) {
		return;
	}
	reset_b2b_counters_if_new_day();
	// F4 (t151): a janela de compra da lavoura usa a receita/caixa da propria
	// cidade e, quando ele nao cobre o fertilizante do dia, a RESERVA D-126
	// (capital de giro da cidade, `crisis::borrow_city`). O emprestimo cria
	// M1 bancario e entra em `bank_money_today` (o invariante o registra); a
	// safra vende no mercado e a divida e' servida pelo fluxo da cidade.
	// Roda uma vez por dia (camada nacional), so' com a demanda postada.
	if (!cross_nation && ws_.day0_goods
			&& ws_.fertilizer_product >= 0
			&& ws_.fertilizer_product < ws_.products) {
		const int fert = ws_.fertilizer_product;
		const std::vector<double> agri =
			agriculture_fertilizer_demand_posted(ws_);
		if (agri.size() == city_count * n_products) {
			for (std::size_t ci = 0; ci < city_count; ++ci) {
				const std::size_t at = ci * n_products
					+ static_cast<std::size_t>(fert);
				const double need_t = std::max(0.0, agri[at]);
				if (need_t <= 1e-9) {
					continue;
				}
				City& city = ws_.cities[ci];
				const double price = city.markets[fert].price > 0.0
					? city.markets[fert].price : base_price(fert);
				const double need_value = need_t * price;
				const double room = city.trade_firm_room(true);
				if (need_value <= room + 1e-9) {
					continue;
				}
				double granted = 0.0;
				std::string error;
				if (crisis::borrow_city(ws_, city.id,
						need_value - room, &granted, &error)
						&& granted > 0.0) {
					ws_.bank_money_today += granted;
				}
			}
		}
	}
	// F3 (t151): o combustivel da usina e' pago pelo DONO no ato do match.
	// Antes o pagador era o pool de firmas da cidade (o caixa da usina em
	// `plant.cash` nao era lido); o mundo tinha <=91 M de pool e o gas ficava
	// 72,4% bloqueado. O mapa abaixo lista as usinas da celula cidade x
	// produto e o teto do adiantamento (custo local esperado do dia).
	std::map<std::size_t, std::vector<int>> power_fuel_plants;
	std::vector<double> power_fuel_budget;
	const bool plant_pay = ws_.power_fuel
		&& !ws_.power_fuel_demand.empty();
	if (plant_pay) {
		power_fuel_budget.assign(ws_.power_plants.size(), 0.0);
		if (plant_fuel_prepaid_day_.size()
				!= ws_.power_plants.size()) {
			plant_fuel_prepaid_day_.assign(
				ws_.power_plants.size(), 0.0);
		}
		for (std::size_t p = 0; p < ws_.power_plants.size(); ++p) {
			const PowerPlant& plant = ws_.power_plants[p];
			if (plant.city_index < 0
					|| plant.city_index >= static_cast<int>(city_count)
					|| plant.generated_mwh <= 0.0
					|| !power_fuel_is_thermal(plant.fuel)) {
				continue;
			}
			const int fuel_product = power_detail::fuel_product_of(ws_,
				plant.fuel);
			if (fuel_product < 0 || fuel_product >= ws_.products) {
				continue;
			}
			const double rate = power_fuel_rate_t_per_mwh(
				ws_.power_params, plant.fuel, true);
			if (rate <= 0.0) {
				continue;
			}
			const Market& market = ws_.cities[static_cast<std::size_t>(
				plant.city_index)].markets[fuel_product];
			const double price = market.price > 0.0 ? market.price
				: base_price(fuel_product);
			const double expected = plant.generated_mwh * rate * price;
			if (expected <= 1e-9) {
				continue;
			}
			const std::size_t cell =
				static_cast<std::size_t>(plant.city_index) * n_products
				+ static_cast<std::size_t>(fuel_product);
			power_fuel_plants[cell].push_back(static_cast<int>(p));
			power_fuel_budget[p] = expected;
		}
	}
	if (b2b_contract_room_day_.size() != city_demand.size()) {
		b2b_contract_room_day_.assign(city_demand.size(), 0.0);
	}
	if (b2b_contract_delivered_day_.size() != city_demand.size()) {
		b2b_contract_delivered_day_.assign(city_demand.size(), 0.0);
	}
	if (cross_nation) {
		if (b2b_world_done_) {
			return;
		}
		b2b_world_done_ = true;
	} else {
		if (b2b_national_done_) {
			return;
		}
		b2b_national_done_ = true;
	}
	const double cover = std::max(0.0, ws_.inventory_cover_days);

	struct B2BBuyer {
		int city_index;
		double flow;
		double room;
		double coverage_gap;
	};
	std::vector<double> total_room(n_products, 0.0);
	std::vector<std::vector<B2BBuyer>> buyers_by_product(n_products);
	std::vector<std::vector<int>> sellers_by_product(n_products);
	for (std::size_t product = 0; product < n_products; ++product) {
		if (food_calories(static_cast<int>(product)) > 0.0) {
			continue;  // comida: `trade_food` + reserva por cais
		}
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products + product;
			const double flow = std::max(0.0, city_demand[offset]);
			const Market& market = ws_.cities[ci].markets[product];
			const double stock = std::max(0.0, market.stock);
			const double gap = std::max(0.0,
				flow * cover - (stock + std::max(0.0, in_transit[offset])));
			double room = std::min(flow, gap);
			if (cross_nation) {
				// Residuo do contrato postado pela camada nacional.
				const double already = std::max(0.0,
					b2b_contract_delivered_day_[offset]);
				room = std::min(room, std::max(0.0,
					b2b_contract_room_day_[offset] - already));
			} else {
				b2b_contract_room_day_[offset] = room;
			}
			if (room > 1e-9) {
				const double coverage_gap = flow > 1e-9
					? gap / flow : 0.0;
				buyers_by_product[product].push_back(
					{static_cast<int>(ci), flow, room, coverage_gap});
				total_room[product] += room;
			}
			if (!cross_nation) {
				ws_.b2b_demand_t[product] += flow;
			}
		}
		// Vendedor: o mesmo conjunto do spot (estoque acima da propria
		// necessidade de 1 dia e preco formado). O contrato nao inventa oferta.
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products + product;
			const Market& market = ws_.cities[ci].markets[product];
			const double sellable = std::max(0.0,
				market.stock - std::max(0.0, city_demand[offset]));
			if (sellable > 1e-9 && market.price > 0.0) {
				sellers_by_product[product].push_back(
					static_cast<int>(ci));
			}
		}
	}
	if (!cross_nation) {
		for (std::size_t product = 0; product < n_products; ++product) {
			ws_.b2b_posted_t[product] += total_room[product];
		}
	}

	// Prioridade C-DERIVED-PRIORITY: o cais/frota escassos vao ao produto com
	// maior volume de contrato; empate pelo indice de catalogo (determinismo).
	std::vector<int> product_order;
	product_order.reserve(n_products);
	for (std::size_t product = 0; product < n_products; ++product) {
		if (total_room[product] > 1e-9) {
			product_order.push_back(static_cast<int>(product));
		}
	}
	std::stable_sort(product_order.begin(), product_order.end(),
		[&total_room](int left, int right) {
			const double l = total_room[static_cast<std::size_t>(left)];
			const double r = total_room[static_cast<std::size_t>(right)];
			if (l != r) {
				return l > r;
			}
			return left < right;
		});

	OfferLadderParams ladder_params;
	ladder_params.price_source = OfferPriceSource::Market;
	ladder_params.scope = cross_nation
		? OfferScope::CrossNation : OfferScope::SameNation;
	ladder_params.apply_tariff = false;
	ladder_params.supplier_bonus = cross_nation;
	ShipmentParams shipment_params;
	// O contrato NAO passa pelo proxy `kTradeCapacityPerCapita`: capacidade e'
	// infraestrutura (cais/frota/caixa), nao um teto de contagem de pessoas.
	shipment_params.check_capacity = false;
	shipment_params.cap_by_payable = true;
	shipment_params.payment = cross_nation
		? ShipmentPaymentMode::FirmOnly
		: ShipmentPaymentMode::FirmAndGovernment;
	shipment_params.reconcile_to_paid = !cross_nation;
	shipment_params.freight_from_unit = true;
	shipment_params.freight_channel = cross_nation
		? ShipmentFreightChannel::SettleFreight
		: ShipmentFreightChannel::NationalLegacy;
	shipment_params.order_freight_from_legs = cross_nation;
	shipment_params.respect_food_reserve = port_budget_on();

	for (const int product : product_order) {
		const int product_index = product;
		std::vector<B2BBuyer>& buyers =
			buyers_by_product[static_cast<std::size_t>(product_index)];
		if (buyers.empty()) {
			continue;
		}
		std::vector<int>& sellers =
			sellers_by_product[static_cast<std::size_t>(product_index)];
		if (sellers.empty()) {
			continue;
		}
		std::stable_sort(buyers.begin(), buyers.end(),
			[](const B2BBuyer& left, const B2BBuyer& right) {
				if (left.coverage_gap != right.coverage_gap) {
					return left.coverage_gap > right.coverage_gap;
				}
				return left.city_index < right.city_index;
			});
		const std::string& product_id =
			ws_.product_names[static_cast<std::size_t>(product_index)];
		for (B2BBuyer& buyer : buyers) {
			if (shipments >= shipment_cap) {
				break;
			}
			double remaining = std::max(0.0, buyer.room);
			if (remaining <= 1e-9) {
				continue;
			}
			const std::size_t buyer_offset =
				static_cast<std::size_t>(buyer.city_index) * n_products
				+ static_cast<std::size_t>(product_index);
			City& buyer_city =
				ws_.cities[static_cast<std::size_t>(buyer.city_index)];
			std::vector<int> seller_indices = sellers;
			std::vector<ArbOffer> offers;
			ladder_params.last_supplier.clear();
			if (cross_nation) {
				const auto last_found = ws_.world_price.last_supplier.find(
					buyer_city.nation + "|" + product_id);
				if (last_found != ws_.world_price.last_supplier.end()) {
					ladder_params.last_supplier = last_found->second;
				}
			}
			build_offer_ladder(product_index, buyer.city_index, city_demand,
				city_port, city_to_port_dist, seller_indices,
				ladder_params, offers);
			// F1: preco ofertado do comprador, usado no valor do shortfall
			// quando o caixa recusa ANTES de qualquer lote. O ladder e'
			// ordenado por custo entregue; o primeiro e' o melhor preco.
			if (!offers.empty() && offers.front().delivered > 1e-9
					&& b2b_contract_price_day_[buyer_offset] <= 1e-9) {
				b2b_contract_price_day_[buyer_offset] =
					offers.front().delivered;
			}
			for (const ArbOffer& offer : offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				City& seller = ws_.cities[static_cast<std::size_t>(
					offer.seller_index)];
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * n_products
					+ static_cast<std::size_t>(product_index);
				const double sellable = std::max(0.0,
					seller.markets[product_index].stock
						- std::max(0.0, city_demand[seller_offset]));
				if (sellable <= 1e-9) {
					continue;
				}
				const double amount = std::min(remaining, sellable);
				if (amount <= 1e-9) {
					continue;
				}
				// F3: adianta do DONO da usina o que falta de caixa para
				// este lote, ate o custo local esperado do combustivel do
				// dia. O valor entra no pool da cidade (onde o pagador do
				// B2B procura), e o settle o reembolsa reduzindo o custo da
				// usina. Transferencia pura: nada e' criado.
				if (plant_pay) {
					const auto owners =
						power_fuel_plants.find(buyer_offset);
					if (owners != power_fuel_plants.end()
							&& buyer_offset
								< ws_.power_fuel_demand.size()
							&& ws_.power_fuel_demand[buyer_offset]
								> 0.0) {
						const double room_now =
							buyer_city.trade_firm_room(cross_nation);
						double need = std::max(0.0,
							amount * offer.delivered - room_now);
						for (const int plant_index : owners->second) {
							if (need <= 1e-9) {
								break;
							}
							PowerPlant& plant =
								ws_.power_plants[static_cast<std::size_t>(
									plant_index)];
							const double already = plant_index
									< static_cast<int>(
										plant_fuel_prepaid_day_.size())
								? plant_fuel_prepaid_day_[static_cast<
									std::size_t>(plant_index)] : 0.0;
							const double budget = std::max(0.0,
								power_fuel_budget[static_cast<std::size_t>(
									plant_index)] - already);
							if (budget <= 1e-9) {
								continue;
							}
							const double want = std::min(need, budget);
							const double paid =
								crisis::debit_plant_owner(ws_,
									buyer_city, plant, want);
							if (paid <= 1e-9) {
								continue;
							}
							buyer_city.firm_receive(paid);
							plant_fuel_prepaid_day_[static_cast<
								std::size_t>(plant_index)] += paid;
							need -= paid;
						}
					}
				}
				const ArbShipmentResult settled = settle_shipment(
					product_index, buyer.city_index, offer.seller_index,
					offer, amount,
					city_port[static_cast<std::size_t>(offer.seller_index)],
					city_port[static_cast<std::size_t>(buyer.city_index)],
					shipment_params);
				// Caps medidos: cais/frota sao recursos fisicos, mas o
				// shortfall e' POR COMPRADOR (o mesmo lote era somado uma vez
				// por vendedor). Acumula no comprador e fecha no fim da
				// camada, como o caixa do F1.
				if (settled.blocked_port > 1e-9) {
					b2b_contract_port_blocked_day_[buyer_offset] +=
						settled.blocked_port;
				}
				if (settled.blocked_fleet > 1e-9) {
					b2b_contract_fleet_blocked_day_[buyer_offset] +=
						settled.blocked_fleet;
				}
				// F1: o caixa NAO acumula a tonelada por vendedor (o mesmo
				// shortfall era contado 223x). Marca o comprador e o shortfall
				// unico e' fechado no fim da camada mundial, abaixo.
				if (settled.blocked_cash > 1e-9) {
					b2b_contract_cash_blocked_day_[buyer_offset] = 1.0;
				}
				if (!settled.settled) {
					continue;
				}
				in_transit[buyer_offset] += settled.amount;
				b2b_contract_delivered_day_[buyer_offset] +=
					settled.amount;
				b2b_contract_paid_day_[buyer_offset] += settled.paid;
				ws_.b2b_matched_value[product_index] += settled.paid;
				// a2: o valor executado e a decomposicao FOB/frete por
				// camada. A soma das duas camadas = `matched_value`; FOB +
				// frete = valor pago (CIF), ao centavo.
				if (cross_nation) {
					ws_.b2b_matched_value_world[product_index] +=
						settled.paid;
					ws_.b2b_matched_fob_world[product_index] +=
						settled.goods_value;
					ws_.b2b_matched_freight_world[product_index] +=
						settled.freight;
				} else {
					ws_.b2b_matched_value_national[product_index] +=
						settled.paid;
					ws_.b2b_matched_fob_national[product_index] +=
						settled.goods_value;
					ws_.b2b_matched_freight_national[product_index] +=
						settled.freight;
				}
				remaining -= settled.amount;
				if (cross_nation) {
					ws_.b2b_matched_world_t[product_index] +=
						settled.amount;
				} else {
					ws_.b2b_matched_national_t[product_index] +=
						settled.amount;
				}
				++shipments;
			}
		}
	}
	// F1: fecha o bloqueio de caixa por COMPRADOR (nao por vendedor). O
	// shortfall unico e' `room - delivered` (capado em `room`) dos compradores
	// que efetivamente esbarraram no caixa; o valor usa o preco executado
	// quando houve lote e o preco ofertado quando nao houve. Roda ao fim de
	// CADA camada: a nacional publica o retrato do dia e a mundial o refaz com
	// o que ela tambem entregou.
	{
		ws_.b2b_blocked_cash_t.assign(n_products, 0.0);
		ws_.b2b_blocked_cash_value.assign(n_products, 0.0);
		// F5 (t151): o mesmo fecho agregado POR CIDADE para o digest.
		ws_.b2b_blocked_cash_city_t.assign(ws_.cities.size(), 0.0);
		ws_.b2b_blocked_cash_city_value.assign(ws_.cities.size(), 0.0);
		const std::size_t cells = ws_.cities.size() * n_products;
		const std::size_t limit = std::min(cells, std::min(
			std::min(b2b_contract_room_day_.size(),
				b2b_contract_delivered_day_.size()),
			std::min(b2b_contract_cash_blocked_day_.size(),
				std::min(b2b_contract_paid_day_.size(),
					b2b_contract_price_day_.size()))));
		for (std::size_t offset = 0; offset < limit; ++offset) {
			if (b2b_contract_cash_blocked_day_.size() <= offset
					|| b2b_contract_cash_blocked_day_[offset] <= 0.5) {
				continue;
			}
			const double room = std::max(0.0,
				b2b_contract_room_day_[offset]);
			if (room <= 1e-9) {
				continue;
			}
			const double delivered =
				b2b_contract_delivered_day_.size() > offset
					? std::max(0.0, b2b_contract_delivered_day_[offset])
					: 0.0;
			const double shortfall =
				std::min(room, std::max(0.0, room - delivered));
			if (shortfall <= 1e-9) {
				continue;
			}
			const std::size_t product = offset % n_products;
			double price = 0.0;
			if (delivered > 1e-9
					&& b2b_contract_paid_day_.size() > offset) {
				price = b2b_contract_paid_day_[offset] / delivered;
			}
			if (price <= 1e-9
					&& b2b_contract_price_day_.size() > offset) {
				price = std::max(0.0,
					b2b_contract_price_day_[offset]);
			}
			ws_.b2b_blocked_cash_t[product] += shortfall;
			ws_.b2b_blocked_cash_value[product] += shortfall * price;
			const std::size_t city_index = offset / n_products;
			if (city_index < ws_.b2b_blocked_cash_city_t.size()) {
				ws_.b2b_blocked_cash_city_t[city_index] += shortfall;
				ws_.b2b_blocked_cash_city_value[city_index] +=
					shortfall * price;
			}
		}
	}
	// F1/a3: o MESMO fecho por comprador para o cais e a frota. O contador
	// antigo somava a tonelada recusada uma vez por vendedor (porto 1,02 Mt
	// > posted 0,60); agora o shortfall e' `min(room - delivered,
	// soma_dos_bloqueios_do_comprador)` e nunca passa do que o comprador
	// pediu. Roda uma vez por camada para nao repetir o mesmo lote.
	{
		ws_.b2b_blocked_port_t.assign(n_products, 0.0);
		ws_.b2b_blocked_fleet_t.assign(n_products, 0.0);
		const std::size_t cells = ws_.cities.size() * n_products;
		const std::size_t limit = std::min(cells, std::min(
			std::min(b2b_contract_room_day_.size(),
				b2b_contract_delivered_day_.size()),
			std::min(b2b_contract_port_blocked_day_.size(),
				b2b_contract_fleet_blocked_day_.size())));
		for (std::size_t offset = 0; offset < limit; ++offset) {
			const double room = std::max(0.0,
				b2b_contract_room_day_[offset]);
			if (room <= 1e-9) {
				continue;
			}
			const double delivered = offset
					< b2b_contract_delivered_day_.size()
				? std::max(0.0, b2b_contract_delivered_day_[offset])
				: 0.0;
			const double shortfall_room =
				std::max(0.0, room - delivered);
			const double port = std::min(shortfall_room,
				std::max(0.0,
					b2b_contract_port_blocked_day_[offset]));
			const double fleet = std::min(shortfall_room,
				std::max(0.0,
					b2b_contract_fleet_blocked_day_[offset]));
			if (port <= 1e-9 && fleet <= 1e-9) {
				continue;
			}
			const std::size_t product = offset % n_products;
			ws_.b2b_blocked_port_t[product] += port;
			ws_.b2b_blocked_fleet_t[product] += fleet;
		}
	}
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
		const double sellable = seller.markets[product].stock
			- city_demand[seller_offset];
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
		gov_room = std::max(0.0, buyer.government_budget);
		const double payable = firm_room + gov_room;
		const double before_cash = amount;
		if (amount * offer.delivered > payable) {
			amount = payable / offer.delivered;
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
		if (amount * offer.delivered > payable) {
			amount = payable / offer.delivered;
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
		const double firm_share = std::min(total_cost, firm_room);
		const double gov_share = std::min(total_cost - firm_share, gov_room);
		paid = firm_share + gov_share;
		if (paid <= 1e-9) {
			return out;
		}
		// O valor efetivamente pago vira a quantidade (conservacao ao
		// centavo), como na R3a.
		if (paid < total_cost - 1e-9 && offer.delivered > 0.0) {
			settled_amount = paid / offer.delivered;
		}
		buyer.trade_firm_pay(false, firm_share, City::kR1TradeDomestic);
		buyer.government_budget -= gov_share;
	} else {
		// Caixa PRIVADO do comprador (sub-saldo de firmas + claim sacavel),
		// `trade_firm_pay` com o fluxo R1 da origem.
		paid = buyer.trade_firm_pay(abroad, total_cost,
			abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
		if (paid <= 1e-9) {
			return out;
		}
		if (params.reconcile_to_paid) {
			// Arbitragem: a quantidade e' reajustada ao debitado para o par
			// fechar ao centavo.
			settled_amount = paid / offer.delivered;
		}
	}
	const double goods_value = settled_amount * offer.origin_anchor;
	// R3a/R3c: frete = quantidade x frete unitario (aritmetica original).
	// Arbitragem: o frete absorve o residuo de arredondamento (goods + frete
	// == paid).
	const double freight = params.freight_from_unit
		? settled_amount * offer.unit_freight : paid - goods_value;
	if (freight < 0.0) {
		out.paid = paid;
		out.goods_value = goods_value;
		out.freight = freight;
		trace_leave("freight_negative");
		return out;
	}
	seller.firm_receive(goods_value);
	if (params.freight_channel == ShipmentFreightChannel::NationalLegacy) {
		// R3a: frete interno ao setor privado da origem via `firm_receive`
		// (com `freight_owner`) ou como servico (sem a flag).
		if (ws_.external_rework.freight_owner) {
			seller.firm_receive(freight);
			ws_.freight_owner_activity[seller.id] += freight;
			ws_.r3.note_freight_owner(seller.nation, seller.id,
				buyer.nation, freight);
		} else {
			seller.service_receive(freight);
		}
	} else {
		settle_freight(buyer, seller, freight);
	}
	seller.markets[product].stock -= settled_amount;
	seller.markets[product].desired += settled_amount;
	seller.markets[product].demand += settled_amount;
	seller.markets[product].sold += settled_amount;
	seller.markets[product].effective += settled_amount;
	seller.revenue_by_product[product] += goods_value;
	seller.exported[product] += settled_amount;
	seller.export_value[product] += goods_value;
	buyer.imported[product] += settled_amount;
	buyer.import_value[product] += goods_value + freight;
	buyer.import_freight[product] += freight;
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
				goods_value, settled_amount);
			ws_.r3.note_import_real(buyer.nation, product_id,
				goods_value, settled_amount);
			ws_.r3.note("goods_export_fob", seller.nation, goods_value);
			ws_.r3.note("goods_import_fob", buyer.nation, goods_value);
			ws_.r3.note("freight_cross_border", buyer.nation, freight);
			ws_.r3.note("world_matched", buyer.nation, settled_amount);
			ws_.r3.note("world_trade_value", buyer.nation,
				goods_value + freight);
		}
		// R3e: par de CA FOB (soma zero).
		bop::note_ca(ws_, seller.nation, goods_value);
		bop::note_ca(ws_, buyer.nation, -goods_value);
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
			const double sellable = stock - daily;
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
		for (const ArbBuyer& buyer : buyers) {
			if (shipments >= shipment_cap) {
				break;
			}
			double remaining = buyer.unmet_net;
			if (remaining <= 1e-9) {
				continue;
			}
			build_offer_ladder(product, buyer.city_index, city_demand,
				city_port, city_to_port_dist, seller_indices,
				ladder_params, offers);
			if (offers.empty()) {
				continue;
			}
			if (arb_stats_.reference[static_cast<std::size_t>(product)].empty()) {
				arb_stats_.reference[static_cast<std::size_t>(product)] =
					world_row.has_data ? "local_pair+ma30_guard"
						: "local_pair";
			}
			City& buyer_city = ws_.cities[static_cast<std::size_t>(
				buyer.city_index)];
			for (const ArbOffer& offer : offers) {
				if (remaining <= 1e-9 || shipments >= shipment_cap) {
					break;
				}
				// D14: 5% do preco local do comprador. A escada esta' ordenada
				// pelo entregue; o primeiro abaixo do limiar encerra o laco.
				const double spread = buyer.ref_local - offer.delivered;
				if (spread < prices.arb_min_spread * buyer.ref_local) {
					break;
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
				City& seller = ws_.cities[static_cast<std::size_t>(
					offer.seller_index)];
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * n_products
					+ static_cast<std::size_t>(product);
				const double seller_sellable = std::max(0.0,
					seller.markets[product].stock - city_demand[seller_offset]);
				if (seller_sellable <= 1e-9) {
					continue;
				}
				const bool abroad = seller.nation != buyer_city.nation;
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
				const bool fleet_same_landmass =
					same_landmass_city(seller, buyer_city);
				const int seller_port = fleet_same_landmass ? -1
					: city_port[static_cast<std::size_t>(offer.seller_index)];
				const int buyer_port = fleet_same_landmass ? -1
					: city_port[static_cast<std::size_t>(buyer.city_index)];
				const ArbShipmentResult settled = settle_shipment(product,
					buyer.city_index, offer.seller_index, offer, amount,
					seller_port, buyer_port, shipment_params);
				if (!settled.settled) {
					continue;
				}
				remaining -= settled.amount;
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

void SimCore::phase_trade() {
	trade_food();
	trade_goods();
	// R4b-1 (D10/C2): ULTIMO passo de `phase_trade`, depois de TODO o
	// comercio e do consumo das familias, e ANTES do `finalize_day` do preco
	// mundial. OFF = no-op bit-identico.
	trade_arbitrage();
	// R3c: fecha o dia do preco mundial DEPOIS de toda a liquidacao do dia
	// (trade_world + comida; o cross-border de bens ja foi feito antes). O
	// anel e runtime puro: com a flag OFF nada e escrito.
	if (ws_.external_rework.world_trade) {
		ws_.world_price.finalize_day(ws_.day);
		if (ws_.r3.enabled) {
			ws_.world_price.observe(ws_.day);
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseTrade);
}
} // namespace ogs
