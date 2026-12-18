// Mercado: contrato B2B (camadas nacional e mundial) - F8.3, separação de
// `trade.cpp` em `b2b.cpp`, `arbitrage.cpp` e `phase.cpp`.
// `SimCore::b2b_on`, `b2b_contract_demand`, `reset_b2b_counters_if_new_day` e
// `trade_b2b_contracts` movidas byte-idênticas de `trade.cpp`: nenhuma linha do
// corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../crisis.h"
#include "../../seasonal_credit.h"
#include "../../treasury.h"
#include "../../blocks/power/power_internal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {

namespace {

// D1 (pagador por ator): a identidade do pagador e' o dono do predio que JA'
// EXISTE na celula cidade x produto (o consumidor industrial). O molde do F3
// e' `crisis::debit_plant_owner`; aqui o dono vem de `Building::owner` (e do
// `partner_group` no JV) e o caixa e' o mesmo leitor de
// `industry_investment.cpp` (`industry_owner_cash`):
// `state` -> governo da cidade; `national:<g>`/`foreign:<g>@<n>` -> grupo
// (`Group::liquid_cash`); `private` -> o pool da cidade (comportamento atual,
// nada a adiantar: a fonte e o destino seriam o mesmo pool).
std::string b2b_owner_group_id(const std::string& owner) {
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
	return {};
}

// F9 (perf): indice do grupo pelo mapa `group_lookup` (id -> indice em
// `ws.groups`). -1 = id vazio/ausente. O mapa e' mantido por todo caminho
// que cria grupo (seed/save/lever) e reindexado no restore; aqui ele so' e'
// lido, entao save/determinismo seguem intactos.
int b2b_group_index(const WorldState& ws, const std::string& id) {
	if (id.empty()) {
		return -1;
	}
	const auto found = ws.group_lookup.find(id);
	if (found == ws.group_lookup.end()) {
		return -1;
	}
	const int index = found->second;
	if (index < 0 || index >= static_cast<int>(ws.groups.size())
			|| ws.groups[static_cast<std::size_t>(index)].id != id) {
		return -1;
	}
	return index;
}

// R6 (identidade do pagador): grupo DONO da firma compradora, quando existe.
// `owner` carrega o grupo (`national:<g>` / `foreign:<g>@<n>`); no JV o
// parceiro nacional divide o ativo em `partner_group` e e' o dono quando o
// `owner` nao e' de grupo. Sem grupo resolvido (estatal genuino / privado
// agregado) devolve -1 e a estrada `state` continua no tesouro municipal.
int b2b_consumer_group_index(const WorldState& ws,
		const Building& building) {
	const int owner_index = b2b_group_index(ws,
		b2b_owner_group_id(building.owner));
	if (owner_index >= 0) {
		return owner_index;
	}
	return b2b_group_index(ws, building.partner_group);
}

// R6 (nota da reserva): uma entrada por grupo x lote. `asked` e' a demanda
// pedida ao grupo no lote (a primeira chamada; as seguintes sao residuo do
// MESMO lote) e `refunded` o que o estorno D5 devolveu a ele nesse lote. A
// nota final e' `asked - refunded`: o valor LIQUIDO consumido mais a demanda
// que o caixa do grupo nao conseguiu pagar - nunca o preparo BRUTO, que volta
// no mesmo dia (98,7% na camada mundial) e inflava a reserva ~77x.
struct B2bLotNote {
	int group_index = -1;
	double asked = 0.0;
	double refunded = 0.0;
};

// Debita o caixa do dono por INDICE de grupo (>= 0); -1 e' o tesouro
// municipal do comprador `state`. Devolve o valor efetivamente debitado
// (<= amount); `private`/dono ausente devolvem 0 e o pool municipal segue
// pagando (D2). R6 (identidade): o grupo REAL do comprador tem prioridade
// sobre o estado - se o predio e' de grupo (`owner` ou `partner_group`), o
// caixa debitado e' o dele; so' o comprador estatal sem grupo dono cai no
// orcamento municipal. D5: `payer_group` (opcional) devolve QUEM pagou
// (-1 = tesouro municipal) para o estorno do adiantamento ir ao mesmo caixa.
// `lot_notes` acumula a demanda e o estorno por grupo x lote (ver
// `B2bLotNote`): um grupo com N predios consumidores na mesma celula recebe
// N chamadas com o residuo do MESMO lote, mas a demanda pedida a ele e' uma
// so'. Indice fora do vetor (save editado) devolve 0: sem debito, o pool
// cobre o residuo.
double b2b_debit_owner(WorldState& ws, City& city, int group_index,
		double amount, std::vector<B2bLotNote>* lot_notes,
		int* payer_group) {
	if (!(amount > 0.0)) {
		return 0.0;
	}
	if (group_index >= 0) {
		if (group_index >= static_cast<int>(ws.groups.size())) {
			return 0.0;
		}
		Group& group = ws.groups[static_cast<std::size_t>(group_index)];
		// R6: o pagador ve o caixa CHEIO (`liquid_cash`), nunca o spendable -
		// a reserva de capital de giro existe exatamente para ele. A DEMANDA
		// do dia (o valor pedido ao grupo no lote, antes do cap de caixa)
		// alimenta a media movel da reserva (trava de saida de
		// dividendos/investimento); nenhum credito/debito extra. Anotar a
		// demanda, e nao o pago, evita a espiral: com caixa zero o pago e' 0
		// e a reserva nunca reconstruiria capital de giro. A demanda entra
		// UMA vez por grupo x lote; o estorno D5 do proprio lote e'
		// descontado no fecho (fora daqui), entao a nota e' o LIQUIDO.
		if (lot_notes != nullptr) {
			bool noted = false;
			for (const B2bLotNote& note : *lot_notes) {
				if (note.group_index == group_index) {
					noted = true;
					break;
				}
			}
			if (!noted) {
				B2bLotNote note;
				note.group_index = group_index;
				note.asked = amount;
				lot_notes->push_back(note);
			}
		}
		const double paid = std::min(amount,
			std::max(0.0, group.liquid_cash()));
		// B4 (fix conservacao): o saque do claim e' quantizado a tick. O
		// chamador credita o pool com o valor devolvido, entao devolve o
		// EFETIVO de `pay_cash` (antes devolvia o `paid` nao quantizado e
		// cada lote deixava ate' meio tick em circulacao - ~151 ticks/dia
		// na camada mundial, 4 mil lotes).
		const double paid_out = group.pay_cash(paid);
		if (payer_group != nullptr && paid_out > 0.0) {
			*payer_group = group_index;
		}
		return paid_out;
	}
	// -1: tesouro municipal do comprador estatal sem grupo dono.
	const double paid = treasury::take_budget(city, amount);
	if (payer_group != nullptr && paid > 0.0) {
		*payer_group = -1;
	}
	return paid;
}

// D5 (ESTORNO DO ADIANTAMENTO). O ator adianta o valor CHEIO no pool antes do
// `settle_shipment`, mas a liquidacao pode ser menor - cap de cais/frota/
// quantidade ou recusa completa (`settled = false`, `paid = 0`). O residuo
// fica no pool municipal, isto e', dinheiro do pagador parado em outro caixa.
// O estorno devolve `adiantado - settled.paid` ao MESMO pagador, no mesmo dia:
// `group_index` -1 = tesouro municipal do comprador. O valor sai do pool
// (`trade_firm_pay`) e vai para o pagador - transferencia pura, soma zero.
// Cada pagador recebe no maximo o que adiantou (nunca credita quem nao pagou).
// `refunded_out` (opcional) devolve o estorno POR PAGADOR na ordem de `payers`;
// e' o que a nota da reserva desconta do lote (R6).
struct B2bPrepay {
	int group_index = -1;  // -1 = tesouro municipal do comprador
	double amount = 0.0;
};

double b2b_refund_prepay(WorldState& ws, City& city, bool abroad,
		const std::vector<B2bPrepay>& payers, double prepaid,
		double settled_paid, std::vector<double>* refunded_out = nullptr) {
	if (refunded_out != nullptr) {
		refunded_out->assign(payers.size(), 0.0);
	}
	const double want = prepaid - std::max(0.0, settled_paid);
	if (!(want > 1e-9)) {
		return 0.0;
	}
	const double moved = city.trade_firm_pay(abroad, want,
		abroad ? City::kR1ImportsAbroad : City::kR1TradeDomestic);
	double left = moved;
	for (std::size_t index = 0; index < payers.size(); ++index) {
		if (left <= 1e-9) {
			break;
		}
		const B2bPrepay& payer = payers[index];
		const double refund = std::min(payer.amount, left);
		// D-139 (leva 2): estorno quantizado UMA vez (floor; a fração fica com
		// o pagador) e creditado no MESMO `Money` em qualquer das pontas.
		const Money refund_money = port_to_money_floor(refund);
		// Indice invalido (save editado): o dinheiro nao se cria nem
		// desaparece - volta ao tesouro municipal do comprador.
		if (payer.group_index < 0
				|| payer.group_index >= static_cast<int>(ws.groups.size())) {
			city.government_budget += refund_money;
		} else {
			ws.groups[static_cast<std::size_t>(payer.group_index)].cash +=
				refund_money;
		}
		if (refunded_out != nullptr) {
			(*refunded_out)[index] = refund;
		}
		left -= refund;
	}
	return moved - left;
}

// D1/R6 (perf): mapa celula (cidade x produto) -> indices de grupo dono dos
// predios consumidores, na ORDEM de `ws.buildings_by_city`; -1 = tesouro
// municipal do comprador estatal. Elegibilidade identica a regra do pagador:
// grupo dono (`owner`/`partner_group`) ou `owner == "state"`; `private`/dono
// ausente sem grupo fica fora (o pool ja' paga). Percorre os insumos da
// receita (ou `input_product`) em vez dos 125 produtos: mesma pertinencia
// por produto, sem O(B x P) por camada.
void build_b2b_actor_map(const WorldState& ws, std::size_t city_count,
		std::size_t n_products,
		std::unordered_map<std::size_t, std::vector<int>>& out) {
	out.clear();
	for (std::size_t ci = 0; ci < city_count; ++ci) {
		if (ci >= ws.buildings_by_city.size()) {
			continue;
		}
		for (const int bi : ws.buildings_by_city[ci]) {
			if (bi < 0
					|| bi >= static_cast<int>(ws.buildings.size())) {
				continue;
			}
			const Building& building =
				ws.buildings[static_cast<std::size_t>(bi)];
			// R6: o consumidor e' elegivel quando tem grupo dono (mesmo que o
			// `owner` seja `state` num JV) ou quando e' estatal sem grupo (o
			// tesouro municipal paga).
			const int group_index = b2b_consumer_group_index(ws, building);
			if (building.owner != "state" && group_index < 0) {
				continue;
			}
			const int actor = group_index;  // -1 = tesouro municipal
			const auto push = [&out, ci, n_products, actor](int product) {
				if (product < 0
						|| product >= static_cast<int>(n_products)) {
					return;
				}
				out[ci * n_products
					+ static_cast<std::size_t>(product)].push_back(actor);
			};
			if (building.recipe >= 0
					&& building.recipe
						< static_cast<int>(ws.recipes.size())) {
				const Recipe& recipe = ws.recipes[static_cast<std::size_t>(
					building.recipe)];
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int product = recipe.inputs[slot];
					bool duplicate = false;
					for (int prev = 0; prev < slot; ++prev) {
						if (recipe.inputs[prev] == product) {
							duplicate = true;
							break;
						}
					}
					if (!duplicate) {
						push(product);
					}
				}
			} else if (building.input_product >= 0) {
				push(building.input_product);
			}
		}
	}
}

} // namespace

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
	// D-161 (d): fluxo operado do comprador (regua operada + parcelas nao
	// nominais preservadas: fertilizante da lavoura e combustivel da usina).
	// Vazio com a flag OFF; nenhum calculo extra no caminho OFF.
	std::vector<double> flow_ref_grid;
	if (ws_.b2b_allocation) {
		flow_ref_grid = city_operated_input_demand();
		const std::size_t expected_grid = city_count * n_products;
		if (flow_ref_grid.size() != expected_grid) {
			flow_ref_grid.assign(expected_grid, 0.0);
		}
		if (ws_.day0_goods) {
			const std::vector<double> agriculture =
				agriculture_fertilizer_demand_posted(ws_);
			if (agriculture.size() == flow_ref_grid.size()) {
				for (std::size_t at = 0; at < flow_ref_grid.size(); ++at) {
					flow_ref_grid[at] += agriculture[at];
				}
			}
		}
		if (!ws_.power_fuel_demand.empty()
				&& ws_.power_fuel_demand.size() == flow_ref_grid.size()) {
			for (std::size_t at = 0; at < flow_ref_grid.size(); ++at) {
				flow_ref_grid[at] += ws_.power_fuel_demand[at];
			}
		}
	}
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
				// §13 (R6): o carimbo do crédito de safra é um earmark SÓ do
				// fertilizante (outros produtos não o enxergam). O dinheiro do
				// carimbo já foi creditado no pool da cidade por
				// `phase_seasonal_credit` (`city.firm_receive`), então
				// `trade_firm_room(true)` JÁ o inclui — somá-lo de novo ao room
				// contava o mesmo caixa duas vezes e fazia a cidade deixar de
				// pedir ao `crisis::borrow_city` o trecho coberto pelo carimbo,
				// deixando o contrato de fertilizante curto. O carimbo só é
				// decrementado pela parte da necessidade do dia que excedeu o
				// room próprio da cidade (o que ele efetivamente cobriu).
				const double stamp_room =
					seasonal_credit::stamp_total_units(city, fert);
				const double room = city.trade_firm_room(true);
				if (stamp_room > 1e-9 && need_value > 0.0) {
					const double own_room =
						std::max(0.0, room - stamp_room);
					const double covered = std::min(stamp_room,
						std::max(0.0, need_value - own_room));
					if (covered > 1e-9) {
						seasonal_credit::consume_stamp(city, fert, covered);
					}
				}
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
	// F9 (perf): o guard roda antes do mapa - a 2a chamada da mesma camada no
	// dia nao paga a reconstrucao de estrutura que ninguem usa.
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
	if (b2b_contract_room_day_.size() != city_demand.size()) {
		b2b_contract_room_day_.assign(city_demand.size(), 0.0);
	}
	if (b2b_contract_delivered_day_.size() != city_demand.size()) {
		b2b_contract_delivered_day_.assign(city_demand.size(), 0.0);
	}
	// D1/R6: mapa celula (cidade x produto) -> indices de grupo dono dos
	// predios consumidores (ver `build_b2b_actor_map`); -1 = tesouro
	// municipal. Cacheado por dia em `b2b_actors_`: donos e contagens nao
	// mudam entre as camadas nacional e mundial.
	if (b2b_actors_day_ != ws_.day
			|| b2b_actors_buildings_ != ws_.buildings.size()
			|| b2b_actors_groups_ != ws_.groups.size()) {
		build_b2b_actor_map(ws_, city_count, n_products, b2b_actors_);
		b2b_actors_day_ = ws_.day;
		b2b_actors_buildings_ = ws_.buildings.size();
		b2b_actors_groups_ = ws_.groups.size();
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
			const double nominal_flow = std::max(0.0, city_demand[offset]);
			double flow = nominal_flow;
			if (ws_.b2b_allocation) {
				const double operated = offset < flow_ref_grid.size()
					? std::max(0.0, flow_ref_grid[offset]) : 0.0;
				flow = std::min(nominal_flow, operated);
			}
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
				ws_.b2b_demand_t[product] += nominal_flow;
			}
		}
		// Vendedor: o mesmo conjunto do spot (estoque acima da propria
		// necessidade de 1 dia e preco formado). O contrato nao inventa oferta.
		for (std::size_t ci = 0; ci < city_count; ++ci) {
			const std::size_t offset = ci * n_products + product;
			const Market& market = ws_.cities[ci].markets[product];
			const double sellable = ws_.b2b_allocation
				? std::max(0.0, market.stock - std::max(0.0,
					b2b_allocation_sell_reserve(city_demand, ci,
						static_cast<int>(product))))
				: std::max(0.0,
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
	// D2 (diagnostico, sem UI/save): quanto o ator pagou nesta camada e o
	// RESIDUO que o pool municipal teve de cobrir. O fallback tambem aparece
	// nos numeros existentes: `blocked_cash` continua sendo fechado sobre o
	// room do comprador, entao ator sem caixa = blocked_cash > 0.
	double actor_prepaid_total = 0.0;
	double actor_fallback_total = 0.0;
	// D5 (diagnostico, so stdout): quanto do adiantado veio de GRUPO e quanto
	// do tesouro municipal, e quanto o estorno devolveu no dia.
	double actor_prepaid_group_total = 0.0;
	double actor_prepaid_treasury_total = 0.0;
	double actor_refunded_total = 0.0;
	// R6: demanda e estorno do grupo NESTE lote. Declarado fora dos lacos e
	// limpo a cada oferta: sem alocacao por oferta.
	std::vector<B2bLotNote> lot_notes;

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
				city_port, city_to_port_dist, sellers,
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
				// R6: demanda e estorno do grupo NESTE lote. Um grupo com
				// varios predios consumidores na mesma celula recebe uma
				// chamada por predio (demanda, depois residuos); a demanda
				// pedida ao grupo e' contada UMA vez por lote e o estorno D5
				// e' descontado antes da nota.
				lot_notes.clear();
				City& seller = ws_.cities[static_cast<std::size_t>(
					offer.seller_index)];
				const std::size_t seller_offset =
					static_cast<std::size_t>(offer.seller_index) * n_products
					+ static_cast<std::size_t>(product_index);
				const double sellable = ws_.b2b_allocation
					? std::max(0.0,
						seller.markets[product_index].stock
						- std::max(0.0, b2b_allocation_sell_reserve(
							city_demand,
							static_cast<std::size_t>(offer.seller_index),
							product_index)))
					: std::max(0.0,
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
							// D-139 (leva 1): o pool recebe o EFETIVO
							// quantizado; o adiantamento registrado usa o
							// MESMO valor para o estorno fechar exato.
							const double credited =
								buyer_city.firm_receive(paid);
							plant_fuel_prepaid_day_[static_cast<
								std::size_t>(plant_index)] += credited;
							need -= credited;
						}
					}
				}
				// D1/R6 (ordem): o dono do consumidor industrial paga PRIMEIRO
				// o valor CHEIO do lote; o pool municipal cobre so' o RESIDUO.
				// O valor debitado entra no pool (`firm_receive`) antes do
				// `settle_shipment`, que o debita junto com o resto (duas
				// pernas, soma-zero). O ator sem caixa deixa o residuo no pool
				// (D2, `blocked_cash`).
				const bool fuel_cell = plant_pay
					&& power_fuel_plants.find(buyer_offset)
						!= power_fuel_plants.end();
				// D5: quem adiantou e quanto neste lote (por pagador, na ordem
				// do debito). Vazio = nenhum ator pagou (celula de combustivel
				// da usina, ou tudo no pool) e nao ha o que estornar.
				double paid_by_actor = 0.0;
				// D5/R6b: quanto do adiantamento DESTE lote veio do TESOURO
				// municipal (payer_group < 0). Decide o modo do settle por lote.
				double treasury_prepaid_lot = 0.0;
				std::vector<B2bPrepay> prepayers;
				if (!fuel_cell) {
					// D-139 (leva 2): o valor CIF do lote e' DINHEIRO - quantiza
					// UMA vez (tick mais proximo), antes de pedir ao pagador. Sem
					// isso a demanda anotada (`asked` da reserva) e o adiantamento
					// ficavam fora da grade: a media da reserva nao fechava com o
					// valor pago e o residuo virava `blocked_cash` fantasma.
					const double full_value = port_to_double(
						port_to_money(amount * offer.delivered));
					const auto actor = b2b_actors_.find(buyer_offset);
					if (actor != b2b_actors_.end()) {
						for (const int group_index : actor->second) {
							if (full_value - paid_by_actor <= 1e-9) {
								break;
							}
							int payer_group = -1;
							const double paid =
								b2b_debit_owner(ws_, buyer_city,
									group_index,
									full_value - paid_by_actor,
									&lot_notes,
									&payer_group);
							if (paid <= 1e-9) {
								continue;
							}
							// D-139 (leva 1): o pool recebe o EFETIVO
							// quantizado; o adiantamento por pagador (D5) usa o
							// MESMO valor - o estorno devolve exatamente o que
							// entrou, sem deixar 1 tick de residuo.
							const double credited =
								buyer_city.firm_receive(paid);
							paid_by_actor += credited;
							actor_prepaid_total += credited;
							if (payer_group < 0) {
								actor_prepaid_treasury_total += credited;
								treasury_prepaid_lot += credited;
							} else {
								actor_prepaid_group_total += credited;
							}
							prepayers.push_back({payer_group, credited});
						}
					}
					// Anti-dupla (FirmOnly): o comprador `state` sem grupo ja'
					// foi debitado no orcamento municipal acima; somar
					// `government_budget` ao pool aqui contaria o mesmo caixa
					// duas vezes. O pool do contrato enxerga so' caixa de
					// firmas (`trade_firm_room`) e o `settle` consome o que o
					// ator ja' creditou.
					const double need = std::max(0.0,
						full_value - paid_by_actor);
					actor_fallback_total += need;
				}
				// D5/R6b (anti-dupla POR LOTE): se ESTE lote recebeu
				// adiantamento do TESOURO municipal, o `settle` NAO pode ver o
				// orcamento de novo - o ator ja' o debitou. `FirmOnly` paga so'
				// do caixa de firmas (onde o adiantamento foi creditado) e o
				// residuo fica em `blocked_cash`; o estorno devolve ao MESMO
				// tesouro o que a liquidacao nao consumiu. Lote pago por grupo
				// (ou sem ator) mantem o modo da camada: a economia dos
				// compradores de grupo nao muda.
				ShipmentParams lot_params = shipment_params;
				if (treasury_prepaid_lot > 1e-9) {
					lot_params.payment = ShipmentPaymentMode::FirmOnly;
				}
				const ArbShipmentResult settled = settle_shipment(
					product_index, buyer.city_index, offer.seller_index,
					offer, amount,
					city_port[static_cast<std::size_t>(offer.seller_index)],
					city_port[static_cast<std::size_t>(buyer.city_index)],
					lot_params);
				// D5 (estorno do adiantamento): o settle consome o pool pelo
				// que liquidou (`settled.paid`, 0 na recusa). O que o ator
				// adiantou ALEM disso volta ao mesmo caixa NO MESMO DIA - sem
				// dupla contagem (so' a diferenca) e sem creditar quem nao
				// pagou (lista por pagador).
				if (!prepayers.empty()) {
					std::vector<double> refunded_by_payer;
					actor_refunded_total += b2b_refund_prepay(ws_,
						buyer_city, cross_nation, prepayers,
						paid_by_actor, settled.paid,
						&refunded_by_payer);
					for (std::size_t p = 0; p < prepayers.size(); ++p) {
						const int payer = prepayers[p].group_index;
						if (payer < 0) {
							continue;  // tesouro municipal: sem reserva
						}
						for (B2bLotNote& note : lot_notes) {
							if (note.group_index == payer) {
								note.refunded += refunded_by_payer[p];
								break;
							}
						}
					}
				}
				// R6 (nota da reserva): fecha a nota do lote com o LIQUIDO.
				// A demanda pedida ao grupo conta UMA vez (dedupe do lote) e
				// o estorno D5 do MESMO lote e' descontado. Com o preparo
				// integral devolvido a nota e' so' o que a liquidacao
				// consumiu; sem caixa (pago 0) o estorno e' 0 e a nota e' a
				// demanda inteira - o grupo descapitalizado segue protegido.
				for (const B2bLotNote& note : lot_notes) {
					const double noted = std::max(0.0,
						note.asked - note.refunded);
					if (noted > 0.0) {
						ws_.groups[static_cast<std::size_t>(
							note.group_index)].b2b_spend_note(noted, ws_.day);
					}
				}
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
			// D-139 (leva 2): o valor bloqueado e' DINHEIRO - publica na grade
			// de ticks (mesma porta do `asked` da reserva do grupo), para o diag
			// nao divergir por fracao de tick.
			ws_.b2b_blocked_cash_value[product] += port_to_double(
				port_to_money(shortfall * price));
			const std::size_t city_index = offset / n_products;
			if (city_index < ws_.b2b_blocked_cash_city_t.size()) {
				ws_.b2b_blocked_cash_city_t[city_index] += shortfall;
				ws_.b2b_blocked_cash_city_value[city_index] +=
					port_to_double(port_to_money(shortfall * price));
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
	// D2: linha de diagnostico (stdout, sem save/UI). `pool_fallback` e' o
	// RESIDUO que o pool municipal teve de cobrir; o recusado tambem aparece
	// em `b2b_blocked_cash_*` (o numero publico do --r5-diag). D5: `by_group`
	// / `by_treasury` abrem o `actor_prepaid` por fonte do caixa e `refunded`
	// e' o adiantamento devolvido no mesmo dia (nao consumido pela liquidacao).
	if (actor_prepaid_total > 1e-6 || actor_fallback_total > 1e-6
			|| actor_refunded_total > 1e-6) {
		std::fprintf(stdout,
			"[b2b-payer] day=%d layer=%s actor_prepaid=%.6f"
			" pool_fallback=%.6f by_group=%.6f by_treasury=%.6f"
			" refunded=%.6f\n", ws_.day,
			cross_nation ? "world" : "national", actor_prepaid_total,
			actor_fallback_total, actor_prepaid_group_total,
			actor_prepaid_treasury_total, actor_refunded_total);
	}
}

} // namespace ogs
