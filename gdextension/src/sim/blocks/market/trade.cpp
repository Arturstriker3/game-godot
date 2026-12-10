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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace ogs {

namespace {
// A2: mesma massa de terra comparando o ÍNDICE derivado (o laço de compradores
// compara centenas de pares por dia). Se algum dos dois não tiver índice — só
// possível em estado montado à mão — cai na comparação textual original.
inline bool same_landmass_city(const City& left, const City& right) {
	if (left.landmass_index >= 0 && right.landmass_index >= 0) {
		return left.landmass_index == right.landmass_index;
	}
	return left.landmass == right.landmass;
}

// A7: folga de entradas do anel guardadas no plano do comprador, ALÉM de
// `min(k_neighbors, reachable_sellers)`. O plano precisa ser um superconjunto do
// que a liquidação consome — inclusive quando alguns dos vendedores mais
// próximos se esgotam durante o dia e o `partial_sort` desce na lista. Cada
// entrada a mais custa varredura de anel, um haversine e ofertas (vendedor ×
// slots) na fase paralela; medido: 64 de folga davam 72 entradas por comprador
// (3× o necessário) e dobravam o custo. 8 cobre a escuridão típica do dia.
constexpr int kFoodPlanSlack = 8;

// A7b — orçamento de células da varredura do anel, por comprador e por dia.
// Limite de segurança: nenhum comprador visita mais células que a grade
// inteira. Com oferta escassa (fim do dia, porto bloqueando rotas), o anel
// tentava provar que não havia mais ninguém até o fim do mapa para cada
// comprador; 1.024 células (raio ~16, ~4.000 km) já cobrem o alcance
// econômico — além dele entra o mercado externo (M ofertas mais baratas do
// globo), que é anexado sempre.
constexpr int kFoodScanBudget = 1024;

// A7b — fronteira de retomada da varredura do anel de UM comprador do dia:
// onde o plano parou e quanto do orçamento de células sobrou. Fica aqui (e não
// em `FoodTradePlan`) para manter esta fase dentro de `trade.cpp`; é scratch do
// dia, não entra no save.
struct FoodScanTail {
	int radius = 0;  // primeiro raio NÃO varrido (fronteira de retomada)
	int budget = 0;  // células que sobraram do orçamento da varredura
};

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

void SimCore::trade_food() {
	// Comércio genérico de alimento (cesta de calorias, B3) entre cidades do
	// mundo real: cidades com déficit compram das que têm excedente, escolhendo
	// o alimento que entregar a caloria mais barata (preço + frete por
	// tonelada-equivalente de grão), mais perto primeiro quando há empate. O
	// frete é serviço (conserva o dinheiro): com `freight_owner` vai ao setor
	// privado da região de ORIGEM (R3b); sem a flag, ao do comprador.
	//
	// Porto (docs/economy/port_design.md): a travessia entre massas de terra
	// passa obrigatoriamente por um porto da nação em cada ponta; a capacidade
	// diária do cais é consumida aqui e o excesso vira fila (atraso + demurrage).
	OGS_SIM_ZONE(kPhaseTradeFood);
	// B2: com o teto por cais ON o uso do dia ja' foi zerado no primeiro uso
	// (camada nacional/mundial); zerar aqui apagaria o consumo delas. OFF
	// mantem o reset unico desta fase, byte a byte.
	if (port_budget_on()) {
		ensure_port_budget_day();
	} else {
		reset_port_usage();
	}

	// A7: estado do dia compartilhado pelas três fases (preparo → cálculo
	// paralelo → liquidação serial). `sellable_ge` e as tabelas abaixo são as do
	// TOPO do dia: a fase de cálculo só as LÊ (nunca escreve em `ws_`), e a
	// liquidação reaplica o filtro de `sellable_ge` como hoje.
	std::vector<FoodBuyer> buyers;
	std::vector<double> sellable_ge;
	std::vector<int> city_port;
	std::vector<std::vector<int>> grid;
	std::vector<char> cell_has_seller;
	std::vector<std::vector<int>> offers_by_slot;
	std::vector<double> city_competitive;
	std::vector<double> city_fx;
	std::vector<double> city_to_port_dist;
	std::vector<int> sellers_in_landmass;
	std::vector<int> port_sellers_in_landmass;
	int port_sellers_total = 0;
	const std::size_t city_count = ws_.cities.size();
	const double cell = kTradeCellMapUnits;
	const int grid_w = std::max(1, static_cast<int>(std::ceil(kMapWidth / cell)));
	const int grid_h = std::max(1, static_cast<int>(std::ceil(kMapHeight / cell)));
	const bool exhaustive = city_count <= kTradeExhaustiveLimit;
	const int k_neighbors = std::max(1, ws_.trade_neighbors);
	const int k_external = std::max(0, ws_.trade_external);
	int sellers_left = 0;
	// R3a ON: teto UNICO do dia (nacional + comida + bens). OFF: contador
	// local de 512, caminho bit-identico ao anterior.
	// B2: com `port_budget` os tetos de CONTAGEM viram instrumentacao; o
	// unico limite global e' a guarda de iteracao derivada da frota (cada lote
	// ocupa ao menos um veiculo).
	const bool shared_shipment_cap =
		ws_.external_rework.national_layer || port_budget_on();
	const std::size_t shipment_cap = port_budget_on()
		? fleet_iteration_guard()
		: (shared_shipment_cap
			? kMaxShipmentsPerDayShared : kMaxShipmentsPerDay);
	std::size_t shipments = shared_shipment_cap
		? static_cast<std::size_t>(std::max(0, ws_.shipments_today)) : 0;
	const std::size_t shipments_start = shipments;
	// Medicao: toneladas de comida efetivamente importadas no dia.
	double food_tons_day = 0.0;

	{
	OGS_SIM_ZONE(kPhaseTradeFoodPrep);

	// Posição alimentar de cada cidade em toneladas-equivalentes de grão:
	// (estoque local + em trânsito) × fator calórico.
	std::vector<double> food_ge(ws_.cities.size(), 0.0);
	for (std::size_t i = 0; i < ws_.cities.size(); ++i) {
		const City& city = ws_.cities[i];
		double ge = 0.0;
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			ge += city.markets[product].stock * food_calories(product);
		}
		food_ge[i] = ge;
	}
	// Chegada em trânsito por cidade: uma passada única com o índice de
	// cidades. Antes, cada carga varria TODAS as cidades comparando strings
	// (O(cargas × cidades) por dia, ~440 mil comparações com 512 cargas e 858
	// cidades no cenário real).
	for (const Shipment& shipment : ws_.in_transit) {
		const auto found = ws_.city_lookup.find(shipment.to_city);
		if (found == ws_.city_lookup.end()) {
			continue;
		}
		const std::size_t i = static_cast<std::size_t>(found->second);
		food_ge[i] += shipment.amount * food_calories(shipment.product);
	}

	// Excedente vendável por cidade: o vendedor exporta o que sobra ACIMA da
	// própria necessidade de UM dia (não do buffer de cobertura). A fase 4 já
	// consome a refeição do dia; exigir a cobertura de 3 dias inteiros trava a
	// exportação — a produção visa exatamente `sold_prev × cover_days`, então o
	// estoque estaciona na cobertura e nada fica vendável (nenhuma cidade
	// exporta, e as deficitárias morrem de fome). Manter 1 dia preserva o buffer
	// mínimo e deixa o excedente fluir para quem tem déficit.
	sellable_ge.assign(ws_.cities.size(), 0.0);
	for (std::size_t i = 0; i < ws_.cities.size(); ++i) {
		sellable_ge[i] = std::max(0.0, food_ge[i] - ws_.cities[i].pop.need);
	}

	for (std::size_t i = 0; i < ws_.cities.size(); ++i) {
		// Cobertura-alvo em dias (como o mercado legado usa kCoverDays): a cidade
		// importa para manter um estoque de alguns dias, não só o déficit do dia.
		const double target = ws_.cities[i].pop.need * ws_.inventory_cover_days;
		const double gap = target - food_ge[i];
		if (gap > 1e-9) {
			buyers.push_back({static_cast<int>(i), &ws_.cities[i], gap});
		}
	}
	if (buyers.empty()) {
		ws_.r3.note("food_buyers", "", 0.0);
		return;
	}
	ws_.r3.note("food_buyers", "", static_cast<double>(buyers.size()));

	// Quantos vendedores existem no mundo hoje. Sem nenhum, nenhum comprador
	// pode ser atendido: sair aqui evita varrer a grade inteira por comprador
	// (medido em 650 cidades, dia 1: 1,4 s só provando que não havia oferta).
	int total_sellers = 0;
	for (std::size_t i = 0; i < sellable_ge.size(); ++i) {
		if (sellable_ge[i] > 1e-9) {
			++total_sellers;
		}
	}
	if (total_sellers == 0) {
		return;
	}

	// Compradores com MENOR COBERTURA RELATIVA primeiro (gap / necessidade):
	// sob escassez, todas as cidades convergem para a mesma fração atendida.
	// A ordem anterior era gap ABSOLUTO ascendente — ou seja, completava o
	// buffer de quem já estava quase cheio e deixava as megacidades (Baku,
	// Xangai, São Paulo) no fim da fila todos os dias; com a oferta mundial
	// abaixo da necessidade, elas nunca eram alcançadas (§19).
	std::stable_sort(buyers.begin(), buyers.end(),
		[](const FoodBuyer& left, const FoodBuyer& right) {
			const double left_need = std::max(1e-9, left.city->pop.need);
			const double right_need = std::max(1e-9, right.city->pop.need);
			return left.gap / left_need > right.gap / right_need;
		});

	// Índice espacial e ofertas por produto, montados UMA vez por dia.
	//
	// Antes, cada comprador varria TODAS as cidades e ordenava todas as ofertas
	// do mundo (frete por par) — O(cidades²), ~500 ms/dia com 650 cidades.
	// Agora o comprador avalia só os K vendedores mais próximos (grade) mais as
	// M ofertas mais baratas por caloria do globo, que representam o mercado
	// externo. São vendedores REAIS: o dinheiro continua indo para uma firma
	// existente, sem mercado agregado artificial.
	// Porto nacional de cada cidade (mesma nação e massa de terra), escolhido
	// uma vez por dia: o mais próximo é o de menor frete terrestre. É o porto
	// que a cidade usa para exportar/importar — `port_of` só aponta a sede.
	city_port.assign(city_count, -1);
	if (!ws_.ports.empty()) {
		// Baldes por (nação, massa de terra): a cidade só compara com os portos
		// que pode usar (porto nacional na própria massa), não com os ~138 do
		// mundo. Custa uma fração de uma passada cidades × portos.
		std::unordered_map<std::string, std::vector<int>> ports_by_region;
		ports_by_region.reserve(ws_.ports.size() * 2);
		for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
			const Port& port = ws_.ports[pi];
			ports_by_region[port.nation + '\n' + port.landmass]
				.push_back(static_cast<int>(pi));
		}
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const City& city = ws_.cities[ci];
			const auto found =
				ports_by_region.find(city.nation + '\n' + city.landmass);
			if (found == ports_by_region.end()) {
				continue;
			}
			int best_port = -1;
			double best_distance = 0.0;
			for (const int pi : found->second) {
				const double distance =
					distance_km(city.center, ws_.ports[static_cast<std::size_t>(pi)].center);
				if (best_port < 0 || distance < best_distance) {
					best_port = pi;
					best_distance = distance;
				}
			}
			city_port[ci] = best_port;
		}
	}
	grid.assign(static_cast<std::size_t>(grid_w * grid_h), std::vector<int>());
	// Bitmask de células com pelo menos um vendedor: quando a oferta do dia é
	// escassa (regra do porto deixa parte do mundo sem rota marítima), o anel
	// varria a grade inteira por comprador. A máscara evita tocar nas ~12 mil
	// listas vazias (cache miss por célula) sem mudar QUEM é candidato: o
	// filtro de `sellable_ge` dentro de scan_cell continua valendo.
	cell_has_seller.assign(static_cast<std::size_t>(grid_w * grid_h), 0);
	auto cell_index = [cell, grid_w, grid_h](const MapPoint& point) {
		const int ix = std::clamp(static_cast<int>(point.x / cell), 0, grid_w - 1);
		const int iy = std::clamp(static_cast<int>(point.y / cell), 0, grid_h - 1);
		return iy * grid_w + ix;
	};
	for (std::size_t si = 0; si < city_count; ++si) {
		const int index = cell_index(ws_.cities[si].center);
		grid[static_cast<std::size_t>(index)].push_back(static_cast<int>(si));
		if (sellable_ge[si] > 1e-9) {
			cell_has_seller[static_cast<std::size_t>(index)] = 1;
		}
	}

	// Ofertas por slot da cesta, ordenadas pelo custo por caloria do preço
	// (preço/fator, sem frete): as M primeiras formam o mercado externo.
	offers_by_slot.assign(ws_.food_products.size(), std::vector<int>());
	for (std::size_t si = 0; si < city_count; ++si) {
		if (sellable_ge[si] <= 1e-9) {
			continue;
		}
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (factor <= 0.0) {
				continue;
			}
			const double price = ws_.cities[si].markets[product].price
				* competitiveness(ws_.cities[si].nation);
			const double sellable_tons = std::min(
				ws_.cities[si].markets[product].stock, sellable_ge[si] / factor);
			if (sellable_tons > 1e-9 && price > 0.0) {
				offers_by_slot[slot].push_back(static_cast<int>(si));
			}
		}
	}
	for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
		const int product = food_product(slot);
		std::vector<int>& list = offers_by_slot[slot];
		// Dentro de um slot o fator calórico é o mesmo para todos: ordenar pelo
		// preço equivale a ordenar pelo custo por caloria (sem frete).
		std::stable_sort(list.begin(), list.end(), [this, product](int l, int r) {
			return ws_.cities[static_cast<std::size_t>(l)].markets[product].price
				* competitiveness(ws_.cities[static_cast<std::size_t>(l)].nation)
				< ws_.cities[static_cast<std::size_t>(r)].markets[product].price
				* competitiveness(ws_.cities[static_cast<std::size_t>(r)].nation);
		});
	}

	// Pré-calcula por cidade (uma vez por dia) os valores puros de nação usados
	// no laço quente de ofertas: competitividade e câmbio. Eram lookups de hash
	// por string DENTRO do laço por oferta (custo dominante em debug). São
	// funções puras do estado, que não muda durante o comércio (o câmbio roda
	// na fase fx, depois) — bit-idêntico.
	city_competitive.assign(city_count, 1.0);
	city_fx.assign(city_count, 1.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		const std::string& nation = ws_.cities[ci].nation;
		city_competitive[ci] = competitiveness(nation);
		city_fx[ci] = fx_rate(nation);
	}
	// Distância cidade → próprio porto (pré-calculada uma vez por dia): remove
	// 2 dos 3 haversines por candidato na travessia marítima do laço quente.
	city_to_port_dist.assign(city_count, 0.0);
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		if (city_port[ci] >= 0) {
			city_to_port_dist[ci] = distance_km(
				ws_.cities[ci].center,
				ws_.ports[static_cast<std::size_t>(city_port[ci])].center);
		}
	}

	// Nunca vale a pena procurar mais vizinhos do que existem vendedores no mundo:
	// quando há menos ofertas que K, o anel para de expandir assim que todas
	// foram vistas (antes ele varria a grade inteira para provar isso, o que
	// custava ~1,4 s por dia com 650 cidades). `sellers_left` cai quando um
	// vendedor se esgota no meio do dia.
	sellers_left = total_sellers;

	// Vendedores alcançáveis por um comprador (regra do porto): na mesma massa
	// de terra sempre; entre massas, só se AS DUAS pontas têm porto. Contagens
	// iniciais do dia são um teto (só diminuem quando um vendedor esgota), então
	// nunca descartam um comprador que ainda poderia comprar. Sem isso, um
	// comprador sem rota possível varria a grade inteira (12 mil células) todos
	// os dias atrás de vendedores que nunca poderiam servi-lo.
	// A2: contagem por ÍNDICE de massa de terra (o laço de compradores roda uma
	// vez por cidade/dia; o hash de string saiu do caminho). A tabela é
	// construída a partir das próprias cidades, então todo índice é >= 0.
	const std::size_t landmass_count =
		static_cast<std::size_t>(ws_.landmass_table.size());
	sellers_in_landmass.assign(landmass_count, 0);
	port_sellers_in_landmass.assign(landmass_count, 0);
	port_sellers_total = 0;
	for (std::size_t si = 0; si < city_count; ++si) {
		if (sellable_ge[si] <= 1e-9) {
			continue;
		}
		const int landmass = ws_.cities[si].landmass_index;
		if (landmass < 0) {
			continue;
		}
		++sellers_in_landmass[static_cast<std::size_t>(landmass)];
		if (city_port[si] >= 0) {
			++port_sellers_in_landmass[static_cast<std::size_t>(landmass)];
			++port_sellers_total;
		}
	}
	}  // fim do preparo

	// A7 — oferta (vendedor × slot da cesta): frete (haversine + porto), tarifa,
	// competitividade, câmbio e custo entregue por tonelada-equivalente. Só
	// depende de valores ESTÁVEIS dentro de `phase_trade` (preço de mercado,
	// frete, tarifa, competitividade, câmbio), então vale para qualquer instante
	// do dia. A quantidade vendável NÃO entra aqui: ela é filtro, e o filtro de
	// hoje (`sellable_tons <= 1e-9`) é reaplicado na liquidação.
	const auto append_seller_offers = [&](const FoodBuyer& buyer, int si,
			std::vector<FoodOffer>& out) {
		if (si == buyer.index
				|| sellable_ge[static_cast<std::size_t>(si)] <= 1e-9) {
			return;
		}
		City& seller = ws_.cities[static_cast<std::size_t>(si)];
		double unit_freight = 0.0;
		if (same_landmass_city(seller, *buyer.city)) {
			unit_freight = leg_unit_freight_food(TransportMode::Truck,
				distance_km(seller.center, buyer.city->center));
		} else {
			// Travessia marítima só entre nações COM porto na massa de terra de
			// cada cidade: cidade→porto (caminhão) + porto→porto (navio) +
			// porto→cidade (caminhão). Sem porto de um dos lados, não há oferta.
			const int seller_port = city_port[static_cast<std::size_t>(si)];
			const int buyer_port_index =
				city_port[static_cast<std::size_t>(buyer.index)];
			if (seller_port < 0 || buyer_port_index < 0) {
				return;
			}
			const Port& sp = ws_.ports[static_cast<std::size_t>(seller_port)];
			const Port& bp = ws_.ports[static_cast<std::size_t>(buyer_port_index)];
			unit_freight =
				leg_unit_freight_food(TransportMode::Truck,
					city_to_port_dist[static_cast<std::size_t>(si)])
				+ leg_unit_freight_food(TransportMode::Ship,
					distance_km(sp.center, bp.center))
				+ leg_unit_freight_food(TransportMode::Truck,
					city_to_port_dist[static_cast<std::size_t>(buyer.index)]);
		}
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (factor <= 0.0) {
				continue;
			}
			// Vendável deste produto, limitado pelo excedente total da cidade
			// (acima da cobertura) e pelo estoque físico.
			const double sellable_tons = std::min(
				seller.markets[product].stock,
				sellable_ge[static_cast<std::size_t>(si)] / factor);
			if (sellable_tons <= 1e-9) {
				continue;
			}
			const double price = seller.markets[product].price;
			if (price <= 0.0) {
				continue;
			}
			const double origin_anchor =
				price * city_competitive[static_cast<std::size_t>(si)];
			const double tariff_factor =
				tariff_rate_cities(*buyer.city, seller, product);
			const double unit_tariff =
				(origin_anchor + unit_freight) * tariff_factor;
			// Valor entregue em âncora: é ele que ordena a oferta (sem
			// round-trip de câmbio). A moeda do comprador só divide para
			// exibição — é fator comum, não muda a ordem.
			const double delivered_anchor =
				origin_anchor + unit_freight + unit_tariff;
			const double buyer_fx = city_fx[static_cast<std::size_t>(buyer.index)];
			const double delivered =
				delivered_anchor / std::max(1e-9, buyer_fx);
			const double unit_cost_per_ge = delivered_anchor / factor;
			out.push_back(FoodOffer{si, product, factor, price, origin_anchor,
				unit_freight, unit_tariff, delivered, unit_cost_per_ge});
		}
	};

	// A7 — varredura do anel. É função do DIA (posições, portos, massa de terra
	// e `sellable_ge > 1e-9` no TOPO); a parada (`count >= wanted`,
	// `cells_budget`, raios) é decisão do dia e roda na liquidação. Aqui
	// `wanted_count` só diz quanto o chamador quer acumular.
	// `overshoot_radii`: quantos raios varrer DEPOIS de atingir `wanted_count`.
	// O plano usa 1 para a liquidação sempre ter uma fronteira de raio após o
	// ponto em que os sobreviventes satisfazem `wanted`; a varredura de
	// emergência da liquidação usa 0 (para de onde o laço de hoje pararia).
	//
	// `start_radius`/`start_cells_budget` deixam RETOMAR a passada numa
	// fronteira de raio (A7b): o plano grava onde parou e com quanto orçamento,
	// e a liquidação continua de lá em vez de refazer o anel desde o raio 0.
	// `out` NÃO é limpo — as entradas já acumuladas contam no teste
	// `out.size() >= wanted_count`, exatamente como na passada única de hoje.
	// Devolve o orçamento de células que sobrou; grava em `next_radius` o
	// primeiro raio não varrido e em `complete` se a varredura cobriu tudo.
	const auto scan_ring = [&](const FoodBuyer& buyer, int wanted_count,
			int overshoot_radii, int start_radius, int start_cells_budget,
			int& next_radius, bool& complete, std::vector<FoodRingEntry>& out)
			-> int {
		const int buyer_port = city_port[static_cast<std::size_t>(buyer.index)];
		const int bx = std::clamp(
			static_cast<int>(buyer.city->center.x / cell), 0, grid_w - 1);
		const int by = std::clamp(
			static_cast<int>(buyer.city->center.y / cell), 0, grid_h - 1);
		// Raio máximo ÚTIL: distância de Chebyshev até o canto mais distante
		// da grade. Antes era max(grid_w, grid_h), ou seja, o anel continuava
		// varrendo células vazias muito além do mapa: com grade 157×79 e
		// menos de K vendedores no mundo, cada comprador percorria ~5,2 M
		// células (O(raio³) acumulado) — a rodada ficava minutos parada.
		//
		// Teto ECONÔMICO (regra do porto): sem porto só há caminhão, cujo
		// frete já supera o preço do alimento bem antes de 2.000 km (~8
		// células de 250 km). Com porto, o navio é 5× mais barato e o anel
		// cobre o globo. Sem esse teto, um comprador sem rota marítima
		// varria a grade inteira todos os dias atrás de vendedores que nunca
		// seriam competitivos.
		const int ring_radius_limit = buyer_port >= 0 ? 48 : 8;
		const int max_radius = std::min(std::max(
			std::max(bx, grid_w - 1 - bx), std::max(by, grid_h - 1 - by)),
			ring_radius_limit);
		// Orçamento de células da passada (ver `kFoodScanBudget`): na
		// retomada é o que sobrou do plano, nunca um orçamento novo.
		int cells_budget = std::min(grid_w * grid_h, start_cells_budget);
		auto scan_cell = [&](int ix, int iy, int radius) {
			if (ix < 0 || ix >= grid_w || iy < 0 || iy >= grid_h || cells_budget <= 0) {
				return;
			}
			--cells_budget;
			const std::size_t cell_offset =
				static_cast<std::size_t>(iy * grid_w + ix);
			if (cell_has_seller[cell_offset] == 0) {
				return;
			}
			for (const int si : grid[cell_offset]) {
				if (si == buyer.index || sellable_ge[static_cast<std::size_t>(si)] <= 1e-9) {
					continue;
				}
				// Sem porto, a cidade só compra dentro da própria massa de
				// terra: vendedores do outro lado do mar não são candidatos.
				if (buyer_port < 0
						&& !same_landmass_city(
							ws_.cities[static_cast<std::size_t>(si)],
							*buyer.city)) {
					continue;
				}
				// Distância calculada UMA vez por entrada do anel: o
				// `partial_sort` da liquidação reusa este valor (mesmos
				// números ⇒ mesma permutação).
				out.push_back(FoodRingEntry{si, radius,
					distance_km(ws_.cities[static_cast<std::size_t>(si)].center,
						buyer.city->center)});
			}
		};
		next_radius = start_radius;
		for (int radius = start_radius; radius <= max_radius && cells_budget > 0;
				++radius) {
			if (static_cast<int>(out.size()) >= wanted_count) {
				if (overshoot_radii <= 0) {
					break;
				}
				--overshoot_radii;
			}
			// Só o PERÍMETRO do anel (4 lados, cantos uma vez só): O(raio)
			// por anel em vez de O(raio²) com `continue` nas células internas.
			for (int ix = bx - radius; ix <= bx + radius; ++ix) {
				scan_cell(ix, by - radius, radius);
				if (radius > 0) {
					scan_cell(ix, by + radius, radius);
				}
			}
			for (int iy = by - radius + 1; iy <= by + radius - 1; ++iy) {
				scan_cell(bx - radius, iy, radius);
				if (radius > 0) {
					scan_cell(bx + radius, iy, radius);
				}
			}
			if (cells_budget > 0) {
				// Raio inteiro visitado dentro do orçamento: a retomada
				// começa no próximo.
				next_radius = radius + 1;
			}
		}
		// `false` só quando o teto de entradas do plano cortou o anel.
		complete = static_cast<int>(out.size()) < wanted_count;
		return cells_budget;
	};

	// A7b — onde a varredura do plano de cada comprador parou (raio e orçamento
	// restante), para a liquidação CONTINUAR a passada em vez de refazê-la.
	std::vector<FoodScanTail> scan_tails;

	{
	OGS_SIM_ZONE(kPhaseTradeFoodBuyers);
	{
	OGS_SIM_ZONE(kPhaseTradeFoodCalc);
	// Um plano só-leitura por comprador do dia. Redimensiona quando o número de
	// compradores muda; cada plano REUSA os vetores do dia anterior.
	if (food_plans_.size() < buyers.size()) {
		food_plans_.resize(buyers.size());
	}
	// Fronteira de retomada da varredura (A7b), por comprador do dia. É scratch
	// local desta chamada — cada índice é escrito por um único worker.
	scan_tails.resize(buyers.size());
	// Partição estática por comprador: cada worker escreve só no seu plano, e o
	// bloco de cálculo NÃO escreve em `ws_`. Mundos pequenos continuam seriais
	// (`parallel_for` já trata `< kThreadPoolMinCities`).
	pool().parallel_for(buyers.size(), [&](std::size_t begin, std::size_t end) {
		for (std::size_t bi = begin; bi < end; ++bi) {
			const FoodBuyer& buyer = buyers[bi];
			FoodTradePlan& plan = food_plans_[bi];
			FoodScanTail& tail = scan_tails[bi];
			tail.radius = 0;
			tail.budget = 0;
			plan.active = false;
			plan.exhaustive = exhaustive;
			plan.ring_complete = true;
			plan.ring.clear();
			plan.ext.clear();
			plan.ext_sorted.clear();
			plan.offers.clear();
			plan.universe.clear();

			// Rota possível? Na mesma massa de terra, caminhão direto; entre
			// massas, só com porto nas duas pontas. Comprador sem nenhum
			// vendedor alcançável não gera oferta: sair aqui evita varrer a
			// grade inteira por dia.
			const int buyer_port = city_port[static_cast<std::size_t>(buyer.index)];
			const int buyer_landmass = buyer.city->landmass_index;
			const int local_sellers = buyer_landmass >= 0
				? sellers_in_landmass[static_cast<std::size_t>(buyer_landmass)] : 0;
			const int local_port_sellers = buyer_landmass >= 0
				? port_sellers_in_landmass[static_cast<std::size_t>(buyer_landmass)] : 0;
			const int reachable_sellers = local_sellers + (buyer_port >= 0
				? port_sellers_total - local_port_sellers : 0);
			if (reachable_sellers <= 0) {
				continue;
			}
			plan.active = true;

			if (exhaustive) {
				// Mundo pequeno: todas as cidades vendedoras em ordem crescente,
				// sem partial_sort e sem mercado externo (como hoje).
				plan.ring.reserve(city_count);
				for (std::size_t si = 0; si < city_count; ++si) {
					if (static_cast<int>(si) != buyer.index && sellable_ge[si] > 1e-9) {
						plan.ring.push_back(
							FoodRingEntry{static_cast<int>(si), 0, 0.0});
					}
				}
			} else {
				// O plano guarda `min(k_neighbors, reachable)` entradas MAIS a
				// folga: um superconjunto do que a liquidação consome, mesmo que
				// parte dos vendedores se esgote durante o dia.
				const int wanted_max = std::min(k_neighbors, reachable_sellers);
				int next_radius = 0;
				tail.budget = scan_ring(buyer, wanted_max + kFoodPlanSlack,
					0 /* para na fronteira */, 0 /* desde o raio 0 */,
					kFoodScanBudget, next_radius, plan.ring_complete, plan.ring);
				tail.radius = next_radius;
				// Mercado externo: as M ofertas mais baratas por caloria de cada
				// alimento da cesta (o resto do mundo, do ponto de vista do
				// comprador).
				for (int slot = 0;
						slot < static_cast<int>(ws_.food_products.size()); ++slot) {
					const std::vector<int>& list =
						offers_by_slot[static_cast<std::size_t>(slot)];
					const int limit = std::min(k_external, static_cast<int>(list.size()));
					for (int i = 0; i < limit; ++i) {
						const int si = list[static_cast<std::size_t>(i)];
						if (si != buyer.index) {
							plan.ext.push_back(si);
						}
					}
				}
				plan.ext_sorted.assign(plan.ext.begin(), plan.ext.end());
				std::sort(plan.ext_sorted.begin(), plan.ext_sorted.end());
				plan.ext_sorted.erase(
					std::unique(plan.ext_sorted.begin(), plan.ext_sorted.end()),
					plan.ext_sorted.end());
			}

			// Universo do plano na MESMA ordem de entrada do laço de hoje:
			// crescente por índice de vendedor e, dentro dele, slots da cesta.
			plan.universe.reserve(plan.ring.size() + plan.ext_sorted.size());
			for (const FoodRingEntry& entry : plan.ring) {
				plan.universe.push_back(entry.seller);
			}
			plan.universe.insert(plan.universe.end(), plan.ext_sorted.begin(),
				plan.ext_sorted.end());
			std::sort(plan.universe.begin(), plan.universe.end());
			plan.universe.erase(
				std::unique(plan.universe.begin(), plan.universe.end()),
				plan.universe.end());
			for (const int si : plan.universe) {
				append_seller_offers(buyer, si, plan.offers);
			}
			// A7c: o plano já guarda as ofertas na ORDEM DE CUSTO do dia. O
			// `stable_sort` que a liquidação serial fazia por comprador roda aqui,
			// uma vez, na fase PARALELA e só-leitura (a liquidação só percorre e
			// filtra). É o mesmo `stable_sort` sobre a mesma entrada (vendedor
			// crescente, depois slots da cesta), agora sobre o universo do plano —
			// filtrar depois um prefixo de candidatos preserva a ordem relativa
			// dos empates, que é tudo o que o `stable_sort` de hoje usa para
			// desempatar (ver o comentário do caminho rápido da liquidação).
			std::stable_sort(plan.offers.begin(), plan.offers.end(),
				[](const FoodOffer& left, const FoodOffer& right) {
					return left.unit_cost_per_ge < right.unit_cost_per_ge;
				});
		}
	});
	}

	{
	OGS_SIM_ZONE(kPhaseTradeFoodSettle);
	// A7c: marcas de candidato do dia. Uma passada O(cidades) por dia; depois,
	// `food_candidate_stamp_[vendedor] == bi + 1` responde O(1) "é candidato
	// deste comprador?" sem `binary_search` por oferta.
	if (food_candidate_stamp_.size() < city_count) {
		food_candidate_stamp_.resize(city_count, 0);
	}
	std::fill_n(food_candidate_stamp_.begin(), city_count, 0);
	for (std::size_t bi = 0; bi < buyers.size(); ++bi) {
		if (sellers_left <= 0) {
			break;  // todo o excedente do dia já foi vendido
		}
		const FoodBuyer& buyer = buyers[bi];
		const FoodTradePlan& plan = food_plans_[bi];
		if (!plan.active) {
			continue;
		}
		double remaining = buyer.gap;  // toneladas-equivalentes de grão

		// 1-2. Replay do anel do plano: percorre as entradas na ordem exata de
		// varredura, pula o vendedor já esgotado AGORA, conta os sobreviventes e
		// repete o teste `count >= wanted` a cada fronteira de raio (o `wanted`
		// do momento já embute `sellers_left`). Depois, o `partial_sort` pelas
		// distâncias JÁ calculadas (mesma comparação, mesma permutação).
		if (plan.exhaustive) {
			food_candidates_.clear();
			food_candidates_.reserve(plan.ring.size());
			for (const FoodRingEntry& entry : plan.ring) {
				if (sellable_ge[static_cast<std::size_t>(entry.seller)] > 1e-9) {
					food_candidates_.push_back(entry.seller);
				}
			}
		} else {
			const int buyer_port = city_port[static_cast<std::size_t>(buyer.index)];
			const int buyer_landmass = buyer.city->landmass_index;
			const int local_sellers = buyer_landmass >= 0
				? sellers_in_landmass[static_cast<std::size_t>(buyer_landmass)] : 0;
			const int local_port_sellers = buyer_landmass >= 0
				? port_sellers_in_landmass[static_cast<std::size_t>(buyer_landmass)] : 0;
			const int reachable_sellers = local_sellers + (buyer_port >= 0
				? port_sellers_total - local_port_sellers : 0);
			const int wanted = std::min(k_neighbors,
				std::min(sellers_left, reachable_sellers));
			food_ring_live_.clear();
			int count = 0;
			int current_radius = -1;
			bool stopped = false;
			for (const FoodRingEntry& entry : plan.ring) {
				if (entry.radius != current_radius) {
					// Fronteira de raio: é AQUI que o dia decide parar.
					if (count >= wanted) {
						stopped = true;
						break;
					}
					current_radius = entry.radius;
				}
				if (sellable_ge[static_cast<std::size_t>(entry.seller)] > 1e-9) {
					food_ring_live_.push_back(entry);
					++count;
				}
			}
			if (!stopped && !plan.ring_complete) {
				// O plano foi cortado pelo teto na MESMA fronteira de raio em que
				// a varredura dele parou, então o teste de hoje vale aqui também.
				if (count >= wanted) {
					stopped = true;
				} else {
					// O dia precisa de mais entradas do que o plano guardou:
					// CONTINUA a passada única de hoje a partir da fronteira em
					// que ela parou (A7b) — mesmas células, mesma ordem, mesmo
					// `wanted` do momento e o orçamento de células que sobrou do
					// plano. As entradas já acumuladas contam no teste
					// `out.size() >= wanted` do topo do laço, e o raio 0 nunca é
					// refeito. Candidato fora do universo do plano é detectado
					// pelo `all_planned` abaixo.
					const FoodScanTail& tail = scan_tails[bi];
					int next_radius = tail.radius;  // saídas da varredura:
					bool complete = true;           // não usadas aqui
					scan_ring(buyer, wanted, 0 /* para onde o dia pararia */,
						tail.radius, tail.budget, next_radius, complete,
						food_ring_live_);
				}
			}
			if (static_cast<int>(food_ring_live_.size()) > k_neighbors) {
				std::partial_sort(food_ring_live_.begin(),
					food_ring_live_.begin() + k_neighbors, food_ring_live_.end(),
					[](const FoodRingEntry& left, const FoodRingEntry& right) {
						return left.distance_km < right.distance_km;
					});
				food_ring_live_.resize(static_cast<std::size_t>(k_neighbors));
			}
			food_candidates_.clear();
			food_candidates_.reserve(food_ring_live_.size());
			for (const FoodRingEntry& entry : food_ring_live_) {
				food_candidates_.push_back(entry.seller);
			}
		}
		// 3. União ascendente e única com o mercado externo pré-ordenado.
		std::sort(food_candidates_.begin(), food_candidates_.end());
		food_candidates_union_.clear();
		std::set_union(food_candidates_.begin(), food_candidates_.end(),
			plan.ext_sorted.begin(), plan.ext_sorted.end(),
			std::back_inserter(food_candidates_union_));

		// 4. Ofertas do dia, na ordem de custo — que o PLANO já tem.
		// O plano cobre o universo do comprador? (vendedor sem oferta nenhuma
		// simplesmente não tem oferta no plano — isso NÃO é plano cortado.) A
		// retomada da varredura pode trazer vendedor fora do universo do plano;
		// aí as ofertas são montadas pela MESMA função, na mesma ordem.
		bool all_planned = true;
		for (const int si : food_candidates_union_) {
			if (!std::binary_search(plan.universe.begin(), plan.universe.end(), si)) {
				all_planned = false;
				break;
			}
		}
		// `food_offers_live_` é a lista de ofertas do comprador na ordem em que o
		// laço serial de hoje as percorre, por PONTEIRO: o corpo da liquidação
		// (abaixo, byte a byte o de sempre) roda uma vez só, servindo aos dois
		// caminhos.
		food_offers_live_.clear();
		if (all_planned) {
			// Caminho normal (A7c): NÃO copia bloco nem ordena. `plan.offers` já
			// está na ordem de custo do dia (o `stable_sort` foi pago na fase
			// paralela); aqui é só percorrer e filtrar pela marca de candidato do
			// comprador — O(1) por oferta, sem `binary_search`.
			//
			// Bit-exatidão: hoje o vetor é montado na ordem de candidato
			// ascendente (vendedor crescente, slots da cesta) e ordenado por
			// `stable_sort` pelo custo. O plano guarda as ofertas do UNIVERSO do
			// comprador naquela mesma ordem ascendente de vendedor e recebeu o
			// MESMO `stable_sort`; como o conjunto de candidatos é um subconjunto
			// do universo e ambos estão em ordem ascendente de índice,
			// `candidatos` é uma SUBSEQUÊNCIA de `universo`. `stable_sort` é
			// estável e só compara custo: filtrar a lista já ordenada por custo
			// pela pertinência ao subconjunto preserva a ordem relativa de TODOS
			// os pares de ofertas (para custos diferentes a ordem vem do custo;
			// para custos iguais vem da entrada, e a sub-sequência mantém a
			// entrada). Logo o resultado é a mesma sequência que o `stable_sort`
			// de hoje produz sobre os candidatos.
			const int stamp = static_cast<int>(bi) + 1;
			for (const int si : food_candidates_union_) {
				food_candidate_stamp_[static_cast<std::size_t>(si)] = stamp;
			}
			food_offers_live_.reserve(plan.offers.size());
			for (const FoodOffer& offer : plan.offers) {
				if (food_candidate_stamp_[static_cast<std::size_t>(offer.seller_index)]
						== stamp) {
					food_offers_live_.push_back(&offer);
				}
			}
		} else {
			// Caminho lento (raro): monta as ofertas na ordem de candidato com a
			// MESMA função (mesmos números) e faz o `stable_sort` do dia — como
			// hoje. Nada de merge com o que o plano tinha em ordem de custo.
			food_offers_settle_.clear();
			food_offers_settle_.reserve(
				food_candidates_union_.size() * ws_.food_products.size());
			for (const int si : food_candidates_union_) {
				append_seller_offers(buyer, si, food_offers_settle_);
			}
			// Ordem de custo do dia: o `stable_sort` do laço serial original. O
			// empate preserva a ordem de entrada (vendedor crescente, depois slots
			// da cesta), que é a ordem de montagem acima.
			std::stable_sort(food_offers_settle_.begin(), food_offers_settle_.end(),
				[](const FoodOffer& left, const FoodOffer& right) {
					return left.unit_cost_per_ge < right.unit_cost_per_ge;
				});
			food_offers_live_.reserve(food_offers_settle_.size());
			for (const FoodOffer& offer : food_offers_settle_) {
				food_offers_live_.push_back(&offer);
			}
		}

		// 5. Liquidação: o laço de sempre (orçamento, frota, porto, pedidos).
		for (const FoodOffer* const offer_ptr : food_offers_live_) {
			const FoodOffer& offer = *offer_ptr;
			if (remaining <= 1e-9 || shipments >= shipment_cap) {
				break;
			}
			const int si = offer.seller_index;
			City* seller = &ws_.cities[si];
			const int product = offer.product;
			const double factor = offer.factor;
			const double origin_anchor = offer.origin_anchor;
			const double unit_freight = offer.unit_freight;
			const double unit_tariff = offer.unit_tariff;
			const double unit_cost = origin_anchor + unit_freight + unit_tariff;
			// Vendável recalculado (o excedente total cai a cada embarque).
			const double sellable_tons = std::min(
				seller->markets[product].stock, sellable_ge[si] / factor);
			if (sellable_tons <= 1e-9) {
				continue;
			}

			// Teto de carga diária (capacidade de transporte), em ton-equiv.
			const double capacity_ge =
				buyer.city->simulation_population * kTradeCapacityPerCapita;
			double imported_ge = 0.0;
			for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
				const int p = food_product(slot);
				imported_ge += buyer.city->imported[p] * food_calories(p);
			}
			const double room_ge = std::max(0.0, capacity_ge - imported_ge);
			const double amount_wanted_ge = std::min(
				remaining, std::min(sellable_tons * factor, room_ge));
			if (amount_wanted_ge <= 1e-9) {
				continue;
			}

			// Segurança alimentar: o governo subsidia a parte da importação que a
			// firma não consegue pagar (cidade sem produção/caixa). Conserva
			// dinheiro — firma + governo pagam exatamente o custo (carga + frete).
			// As FAMÍLIAS são as compradoras finais: quando o capital de giro da
			// firma e o orçamento público não cobrem a carga, a poupança das
			// famílias entra como pagamento. O alimento chega ao mercado e é
			// comprado por elas no dia seguinte, devolvendo o caixa à firma — é
			// o mesmo dinheiro, não uma transferência nova. Sem isso, uma cidade
			// com poupança alta e firma sem caixa (São Paulo, 28 M) ficava com
			// fome enquanto o dinheiro dormia na conta das famílias (§19).
			// R1a (continuacao): a parcela da firma respeita o sub-saldo do
			// setor; governo e familias continuam cobrindo o resto. Desligado,
			// o teto e o caixa da firma.
			// R1a (medicao): a cesta alimentar e o pagamento ESSENCIAL - no
			// modo `nonessential` a firma pode usar o pool inteiro, que e o
			// ponto do sub-teto que estrangulava a comida das economias
			// pequenas (food_calories > 0 e a mesma classificacao do food_ratio).
			// R1a (QA t167): o sub-teto EXTERNO so vale para vendedor de fora
			// do pais. Compra de outra cidade do mesmo pais e transferencia
			// dentro do setor privado nacional: autoriza pelo sub-saldo e nao
			// consome o teto do experimento.
			const bool abroad = seller->nation != buyer.city->nation;
			const double firm_cash = buyer.city->trade_firm_room(abroad,
				(amount_wanted_ge / factor) * unit_cost, true);
			const double gov_budget = std::max(0.0, buyer.city->government_budget);
			// R3b: com `freight_owner` o comprador paga o frete de verdade (a
			// outra cidade recebe), entao a parcela das familias tem de ser a
			// que `charge_households` realmente cobra — nunca o escalar quando
			// ele diverge da soma dos quintis (o resto virava dinheiro).
			// OFF mantem o caminho historico, bit a bit.
			const double savings = ws_.external_rework.freight_owner
				? household_payable(buyer.city->pop)
				: std::max(0.0, buyer.city->pop.savings);
			const double payable = firm_cash + gov_budget + savings;
			double amount_tons = amount_wanted_ge / factor;
			if (amount_tons * unit_cost > payable) {
				amount_tons = unit_cost > 0.0 ? payable / unit_cost : 0.0;
			}

			if (amount_tons <= 1e-9) {
				continue;
			}
			double ge = std::min(amount_tons * factor, remaining);
			amount_tons = ge / factor;

			// ESCALA §17.13/B2: a travessia maritima ocupa DOIS cais. O lote e'
			// encolhido ate min(resto vendedor, resto comprador) ANTES da frota;
			// a diferenca vira `port_blocked_t` (demanda nao atendida por porto).
			// A comida usa o resto inteiro (a reserva por cais e' dela).
			if (port_budget_on() && !same_landmass_city(*seller, *buyer.city)) {
				const int seller_port_index =
					city_port[static_cast<std::size_t>(si)];
				const int buyer_port_index = city_port[buyer.index];
				const double allowed = port_budget_limit(seller_port_index,
					buyer_port_index, seller->nation, buyer.city->nation,
					false, amount_tons);
				if (allowed <= 1e-9) {
					continue;
				}
				if (allowed < amount_tons) {
					amount_tons = allowed;
					ge = amount_tons * factor;
				}
			}

			// F4: frota livre + combustível limitam o embarque. Sem um dos dois,
			// a carga não sai (fica na fila da nação vendedora, que é a dona do
			// veículo); com frota parcial, sai proporcional. Portos/fila/
			// transbordo continuam sendo os existentes.
			const bool fleet_same_landmass =
				same_landmass_city(*seller, *buyer.city);
			TransportDemand transport = route_demand(*seller, *buyer.city,
				fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(si)],
				fleet_same_landmass ? -1 : city_port[buyer.index], amount_tons);
			bool fuel_limited = false;
			const double fleet_scale = fleet_capacity_scale(
				seller->nation, transport, fuel_limited);
			if (fleet_scale < 1.0) {
				const double queued_tons = amount_tons * (1.0 - fleet_scale);
				const auto fleet_found = ws_.fleets.find(seller->nation);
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
				amount_tons *= fleet_scale;
				ge = amount_tons * factor;
				transport = route_demand(*seller, *buyer.city,
					fleet_same_landmass ? -1 : city_port[static_cast<std::size_t>(si)],
					fleet_same_landmass ? -1 : city_port[buyer.index], amount_tons);
			}

			const double total_cost = amount_tons * unit_cost;
			const double firm_share = std::min(total_cost, firm_cash);
			const double gov_share = std::min(total_cost - firm_share, gov_budget);
			const double savings_share = std::max(
				0.0, total_cost - firm_share - gov_share);
			const double cost = amount_tons * origin_anchor;
			const double freight = unit_freight * amount_tons;
			const double tariff_paid = unit_tariff * amount_tons;
			// R3c: valor unitario CIF efetivamente executado (FOB + frete, sem
			// tarifa) alimenta o preco mundial emergente. So medicoes; o preco
			// local nao e reescrito nesta fase.
			if (ws_.external_rework.world_trade && abroad) {
				ws_.world_price.note(product, cost + freight, amount_tons);
				ws_.world_price.last_supplier[
					buyer.city->nation + "|"
					+ ws_.product_names[static_cast<std::size_t>(product)]]
					= seller->nation;
			}

			buyer.city->trade_firm_pay(abroad, firm_share,
				abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
			if (buyer.city->r1_diag && abroad) {
				// R1a (t163): comercio internacional do dia (valor de origem).
				buyer.city->r1_import_abroad += cost;
				seller->r1_export_abroad += cost;
			}
			buyer.city->government_budget -= gov_share;
			// B2: a parcela da importação paga pela poupança sai rateada pelos
			// quintis (a soma dos estratos acompanha o escalar).
			if (savings_share > 0.0) {
				charge_households(buyer.city->pop, savings_share);
			}
			seller->firm_receive(cost);
			// R3b: frete ao dono da frota (origem do embarque) com a flag;
			// OFF, o caminho historico (comprador credita a si mesmo).
			settle_freight(*buyer.city, *seller, freight);
			// Tarifa: paga pelo comprador e recebida pelo próprio governo
			// (dinheiro conservado; receita publicada no status).
			buyer.city->government_budget += tariff_paid;
			buyer.city->tariff_revenue += tariff_paid;

			seller->markets[product].stock -= amount_tons;
			seller->markets[product].desired += amount_tons;
			seller->markets[product].demand += amount_tons;
			seller->markets[product].sold += amount_tons;
			seller->markets[product].effective += amount_tons;
			seller->revenue_by_product[product] += cost;
			seller->exported[product] += amount_tons;
			seller->export_value[product] += cost;
			// R3.0 (sonda): comercio internacional de comida (FOB, frete e
			// tarifa do comprador) para o futuro BoP.
			if (ws_.r3.enabled && abroad) {
				const std::string& product_id =
					ws_.product_names[static_cast<std::size_t>(product)];
				ws_.r3.note_export_real(seller->nation, product_id, cost,
					amount_tons);
				ws_.r3.note_import_real(buyer.city->nation, product_id, cost,
					amount_tons);
				ws_.r3.note("goods_export_fob", seller->nation, cost);
				ws_.r3.note("goods_import_fob", buyer.city->nation, cost);
				ws_.r3.note("freight_cross_border", buyer.city->nation,
					freight);
				ws_.r3.note("tariff_cross_border", buyer.city->nation,
					tariff_paid);
			}
			// R3e: bem exportado/importado e' par de CA FOB (soma zero entre
			// os dois paises, sem tocar X). O frete entra em `settle_freight`.
			bop::note_ca(ws_, seller->nation, cost);
			bop::note_ca(ws_, buyer.city->nation, -cost);

			buyer.city->imported[product] += amount_tons;
			buyer.city->import_value[product] += cost + freight;
			buyer.city->import_freight[product] += freight;

			// A2: mesma expressão já calculada acima (`fleet_same_landmass`);
			// os dois lados são puros no laço, então o valor é idêntico.
			const bool same_landmass = fleet_same_landmass;

			// Pedido de comércio para os comboios 3D e o HUD. Na mesma massa de
			// terra vai de caminhão em linha reta; entre massas, o caminhão
			// termina no porto nacional, o navio liga os dois cais e outro
			// caminhão entrega na cidade (infraestrutura nacional: o porto serve
			// a nação toda, não só a cidade-sede).
			TradeOrder order;
			order.from_city = seller->id;
			order.to_city = buyer.city->id;
			order.from_nation = seller->nation;
			order.to_nation = buyer.city->nation;
			const double lane_km = distance_km(seller->center, buyer.city->center);
			order.scope = (seller->nation == buyer.city->nation
				|| lane_km <= kRegionalRadiusKm)
				? MarketScope::Regional : MarketScope::International;
			order.product = product;
			order.amount = amount_tons;
			order.origin_price = origin_anchor
				/ std::max(1e-9, city_fx[static_cast<std::size_t>(si)]);
			order.origin_price_anchor = origin_anchor;
			order.tariff = tariff_paid;
			order.delivered_price = offer.delivered;
			order.fx_rate = city_fx[static_cast<std::size_t>(buyer.index)];
			order.seller_fx_rate = city_fx[static_cast<std::size_t>(si)];
			order.buyer_currency = currency_code(buyer.city->nation);
			order.seller_currency = currency_code(seller->nation);
			// Cotação que forma o preço interno na ÂNCORA: valor CIF do BEM
			// (origem efetiva + tarifa), sem o frete-serviço. O frete fica de
			// fora de propósito — ele é um serviço (pago ao `service_cash` da
			// origem com `freight_owner`, senão ao do comprador; contado à
			// parte em `import_value`), não valor de mercado do bem. Incluí-lo levava qualquer importador
			// remoto ao teto de 3× o preço-base e triplicava o custo alimentar
			// em EGY/MRT/SDN (365 d, `economy_world_test`).
			buyer.city->import_price[product] = origin_anchor + unit_tariff;

			double total_transit = 0.0;
			double total_freight_cost = 0.0;
			double port_delay_days = 0.0;
			if (same_landmass) {
				Leg leg = make_leg(TransportMode::Truck, seller->id, buyer.city->id,
					seller->center, buyer.city->center, amount_tons);
				total_transit = leg.transit_hours;
				total_freight_cost = leg.cost;
				order.legs.push_back(std::move(leg));
			} else {
				const int seller_port_index = city_port[static_cast<std::size_t>(si)];
				const int buyer_port_index = city_port[buyer.index];
				// A oferta só entra na lista com os dois portos (ver o bloco de
				// ofertas); checar aqui é rede de segurança, não caminho normal.
				if (seller_port_index >= 0 && buyer_port_index >= 0) {
					Port& seller_port =
						ws_.ports[static_cast<std::size_t>(seller_port_index)];
					Port& buyer_port =
						ws_.ports[static_cast<std::size_t>(buyer_port_index)];
					// Cidade -> porto do vendedor (caminhão).
					if (distance_km(seller->center, seller_port.center) > 1.0) {
						Leg leg = make_leg(TransportMode::Truck, seller->id,
							seller_port.id, seller->center, seller_port.center, amount_tons);
						total_transit += leg.transit_hours;
						total_freight_cost += leg.cost;
						order.legs.push_back(std::move(leg));
					}
					// Porto -> porto (navio): a única travessia marítima.
					{
						Leg leg = make_leg(TransportMode::Ship, seller_port.id,
							buyer_port.id, seller_port.center, buyer_port.center, amount_tons);
						total_transit += leg.transit_hours;
						total_freight_cost += leg.cost;
						order.legs.push_back(std::move(leg));
					}
					// Porto do comprador -> cidade (caminhão).
					if (distance_km(buyer_port.center, buyer.city->center) > 1.0) {
						Leg leg = make_leg(TransportMode::Truck, buyer_port.id,
							buyer.city->id, buyer_port.center, buyer.city->center, amount_tons);
						total_transit += leg.transit_hours;
						total_freight_cost += leg.cost;
						order.legs.push_back(std::move(leg));
					}
					// Transbordo nos dois cais + fila do dia. O atraso de fila
					// atrasa a CHEGADA em dias inteiros; o demurrage é pago pelo
					// orçamento público do comprador ao setor de frete dele
					// (dinheiro conservado; sem verba, a fila só atrasa).
					total_transit += 2.0 * kPortHandlingHours;
					double demurrage = 0.0;
					port_delay_days +=
						port_charge(seller_port, amount_tons, demurrage);
					port_delay_days +=
						port_charge(buyer_port, amount_tons, demurrage);
					const double demurrage_paid = std::min(
						demurrage, std::max(0.0, buyer.city->government_budget));
					buyer.city->government_budget -= demurrage_paid;
					// R3b: demurrage e frete de porta — vai ao setor privado da
					// origem com a flag (OFF, ao servico do comprador).
					settle_freight(*buyer.city, *seller, demurrage_paid);
					total_freight_cost += demurrage_paid;
					total_transit += port_delay_days * kHoursPerDay;
				}
			}
			order.transit_hours = total_transit;
			order.freight_cost = total_freight_cost;
			ws_.last_orders.push_back(std::move(order));

			const int arrival_day =
				ws_.day + 1 + static_cast<int>(std::ceil(port_delay_days));
			// F4: reserva os veículos até a chegada e debita o combustível.
			// `transport` já é o embarque do lote final (recalculado acima quando
			// a frota limitou a carga; senão, o cálculo inicial) — a 3ª chamada
			// era idêntica e só repetia o haversine. Bit-idêntico.
			fleet_reserve(seller->nation, transport);
			Shipment shipment;
			shipment.to_city = buyer.city->id;
			shipment.product = product;
			shipment.amount = amount_tons;
			shipment.arrival_day = arrival_day;
			shipment.fleet_nation = seller->nation;
			// Caminhões fazem só a coleta/entrega no cais e voltam no mesmo
			// dia; a travessia marítima fica com o navio. Sem isso, o caminhão
			// ficava preso até a chegada e um navio de 2.000 t exigia 80
			// caminhões ocupados por toda a viagem — nenhuma nação pequena
			// conseguia embarcar (ver phase_fleet).
			shipment.fleet_trucks = fleet_same_landmass ? transport.trucks : 0.0;
			shipment.fleet_ships = transport.ships;
			shipment.fleet_planes = transport.planes;
			shipment.diesel = transport.diesel;
			shipment.jet_fuel = transport.jet_fuel;
			ws_.in_transit.push_back(std::move(shipment));

			sellable_ge[si] -= ge;
			if (sellable_ge[si] <= 1e-9) {
				// Esgotou no meio do dia: sai da contagem usada para limitar a
				// expansão do anel dos próximos compradores.
				--sellers_left;
			}
			remaining -= ge;
			++shipments;
			food_tons_day += amount_tons;
		}
		}
		}
	}
	if (shared_shipment_cap) {
		ws_.shipments_today = static_cast<int>(shipments);
	}
	// Medicao (so com a sonda): embarques de comida do dia.
	ws_.r3.note("shipments_food", "",
		static_cast<double>(shipments - shipments_start));
	ws_.r3.note("food_import_tons", "", food_tons_day);
}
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
			const double own_need = daily;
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
							if (city_demand[offset] >= 0.0
									&& ws_.cities[static_cast<std::size_t>(si)]
										.markets[product].stock
										- city_demand[offset] > 1e-9) {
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
				if (seller.markets[product].stock - city_demand[offset] <= 1e-9) {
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
				const double sellable = std::max(0.0,
					seller.markets[product].stock - city_demand[seller_offset]);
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
						: std::max(0.0, buyer_city.pop.savings))
					: 0.0;
				const double payable = buyer_city.trade_firm_room(abroad,
						amount * unit_cost)
					+ std::max(0.0, buyer_city.government_budget)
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
					std::max(0.0, buyer_city.government_budget));
				const double savings_share = g4_retail
					? std::max(0.0, total_cost - firm_share - gov_share) : 0.0;
				const double paid = firm_share + gov_share + savings_share;
				if (paid <= 1e-9) {
					continue;
				}
				if (savings_share > 0.0) {
					charge_households(buyer_city.pop, savings_share);
				}
				const double goods_value = amount * offer.origin_anchor;
				const double freight = amount * offer.unit_freight;
				const double tariff_paid = amount * offer.unit_tariff;
				buyer_city.trade_firm_pay(abroad, firm_share,
					abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
				if (buyer_city.r1_diag && abroad) {
					// R1a (t163): comercio internacional do dia (valor de origem).
					buyer_city.r1_import_abroad += goods_value;
					seller.r1_export_abroad += goods_value;
				}
				buyer_city.government_budget -= gov_share;
				seller.firm_receive(goods_value);
				// R3b: frete ao dono da frota (origem do embarque) com a flag;
				// OFF, o caminho historico (comprador credita a si mesmo).
				settle_freight(buyer_city, seller, freight);
				buyer_city.government_budget += tariff_paid;
				buyer_city.tariff_revenue += tariff_paid;

				seller.markets[product].stock -= amount;
				seller.markets[product].desired += amount;
				seller.markets[product].demand += amount;
				seller.markets[product].sold += amount;
				seller.markets[product].effective += amount;
				seller.revenue_by_product[product] += goods_value;
				seller.exported[product] += amount;
				seller.export_value[product] += goods_value;
				// R3.0 (sonda): comercio internacional de bens (FOB, frete e
				// tarifa do comprador) para o futuro BoP.
				if (ws_.r3.enabled && abroad) {
					const std::string& product_id =
						ws_.product_names[static_cast<std::size_t>(product)];
					ws_.r3.note_export_real(seller.nation, product_id,
						goods_value, amount);
					ws_.r3.note_import_real(buyer_city.nation, product_id,
						goods_value, amount);
					ws_.r3.note("goods_export_fob", seller.nation,
						goods_value);
					ws_.r3.note("goods_import_fob", buyer_city.nation,
						goods_value);
					ws_.r3.note("freight_cross_border", buyer_city.nation,
						freight);
					ws_.r3.note("tariff_cross_border", buyer_city.nation,
						tariff_paid);
				}
				// R3e: par de CA FOB (soma zero; domestico cancela).
				bop::note_ca(ws_, seller.nation, goods_value);
				bop::note_ca(ws_, buyer_city.nation, -goods_value);
				buyer_city.imported[product] += amount;
				buyer_city.import_value[product] += goods_value + freight;
				buyer_city.import_freight[product] += freight;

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
				order.tariff = tariff_paid;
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
						double demurrage = 0.0;
						port_delay_days += port_charge(sp, amount, demurrage);
						port_delay_days += port_charge(bp, amount, demurrage);
						const double demurrage_paid = std::min(demurrage,
							std::max(0.0, buyer_city.government_budget));
						buyer_city.government_budget -= demurrage_paid;
						// R3b: demurrage e frete de porta — vai ao setor
						// privado da origem com a flag (OFF, ao comprador).
						settle_freight(buyer_city, seller, demurrage_paid);
						total_freight_cost += demurrage_paid;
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
			const double sellable = stock - daily;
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
					const double sellable = std::max(0.0,
						seller.markets[product].stock - city_demand[seller_offset]);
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
			const double sellable = stock - daily;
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
				const double sellable = std::max(0.0,
					seller.markets[product].stock - city_demand[seller_offset]);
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
