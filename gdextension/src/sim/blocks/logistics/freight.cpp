// Módulo de domínio: geometria e frete (S8 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../bop.h"
#include "../../sim_constants.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {
// Coordenadas do mapa (px -> graus) e trigonometria de `distance_km`.
double to_lon(double x) {
	return x / ogs::kMapWidth * 360.0 - 180.0;
}

double to_lat(double y) {
	return 90.0 - y / ogs::kMapHeight * 180.0;
}

double radians(double degrees) {
	return degrees * ogs::kPi / 180.0;
}
} // namespace

namespace ogs {
const ModeSpec& SimCore::spec(TransportMode mode) {
	// capacidade de lote = carga útil de uma composição/frota padrão.
	// custo em unidades monetárias por tonelada-quilômetro.
	//
	// Re-âncora do frete (2026-12, doutrina relaxada pelo dono SÓ para frete):
	// alvo funcional declarado = granel marítimo ~5–15% do valor da carga numa
	// rota típica, doméstico curto mais barato que importar e aéreo viável para
	// bens de alto valor. A derivação (UNCTAD RMT 2025, IATA, BTS e a escala de
	// preço do jogo) está em docs/economy/freight_anchor.md; os desvios do dado
	// bruto são escolha de jogo declarada, não orçamento de USD.
	//
	// Tarifa + frota (monetárias) foram re-ancoradas; `fuel_per_ton_km` continua
	// o coeficiente FÍSICO da F4 (t de fuel por t·km: caminhão com retorno
	// vazio 0,00004; navio 0,000003; avião 0,0002), pago pelo preço do grau que
	// o modal queima. Com a tarifa nova o combustível físico é ~50% do frete:
	// é ele que deixa o preço subir em guerra/escassez de diesel/querosene, sem
	// inflar o frete no mundo calmo. O uso da frota (`fleet_cost_per_ton_km`)
	// segue ~2–5% da tarifa e existe para o veículo ser um custo real, não só
	// um contador de capacidade.
	//
	// O avião não é emitido pelo núcleo hoje (o modo aéreo da F1 não está no
	// HEAD); a tarifa fica ancorada para quando o embarque aéreo voltar: em
	// 8.000 km um trecho aéreo custa ~224 XGS/t, ~4,6% de componentes
	// eletrônicos (4.851,56) e ~1,5% de chips (15.234,86), mas ~165% de
	// remédios (135,94) — no dado do jogo só bens acima de ~1.500 XGS/t pagam
	// o avião. A participação aérea de ~35% do comércio mundial em VALOR é a
	// motivação do alvo, não um número calibrado por modal.
	//
	// Tempo de calendário (2026-11): caminhão a 62 km/h mas só 10 h/dia de
	// jornada (~600 km/dia com o desvio de estrada); navio 33 km/h 24 h
	// (~790 km/dia); avião 800 km/h com ~3 h de solo. Sem a jornada do
	// caminhão, um trecho de 700 km "chegava" em 11 h e o veículo parecia um
	// trem no mapa.
	static const ModeSpec kTruck{
		TransportMode::Truck, "truck", 62.0, 25.0, 0.0015, 6.0, 0.00004,
		0.00003, 10.0, 1.35};
	static const ModeSpec kShip{
		TransportMode::Ship, "ship", 33.0, 2000.0, 0.0003, 24.0, 0.000003,
		0.000006, 24.0, 1.15};
	static const ModeSpec kPlane{
		TransportMode::Plane, "plane", 800.0, 20.0, 0.012, 3.0, 0.0002,
		0.000225, 24.0, 1.0};

	switch (mode) {
		case TransportMode::Ship:
			return kShip;
		case TransportMode::Plane:
			return kPlane;
		case TransportMode::Truck:
		default:
			return kTruck;
	}
}
const char* SimCore::scope_name(MarketScope scope) {
	switch (scope) {
		case MarketScope::National:
			return "nacional";
		case MarketScope::International:
			return "internacional";
		case MarketScope::Regional:
		default:
			return "regional";
	}
}
Leg SimCore::make_leg(TransportMode mode, const std::string& from,
		const std::string& to, const MapPoint& from_point, const MapPoint& to_point,
		double load_tons) const {
	const ModeSpec& mode_spec = spec(mode);
	const double distance = distance_km(from_point, to_point);

	// Viagens necessárias para escoar o lote (cada lote = um veículo). A frota
	// parte em comboio: o prazo é o do veículo mais o embarque dos lotes, não
	// `tempo × nº de veículos`. O transbordo soma a sobrecarga de carga/descarga.
	const int trips = std::max(1, static_cast<int>(std::ceil(load_tons / mode_spec.batch_capacity_tons)));
	// Velocidade de calendário: a velocidade de cruzeiro vale só durante a
	// jornada diária (caminhão 10 h; navio/avião 24 h). O `route_factor` cobre
	// o desvio da rota real em relação à linha reta.
	const double effective_speed =
		mode_spec.speed_kmh * mode_spec.duty_hours_per_day / kHoursPerDay;
	const double routed_distance = distance * mode_spec.route_factor;
	const double hours = routed_distance / effective_speed + mode_spec.turnaround_hours
	                     + static_cast<double>(trips) * kLoadHoursPerBatch;

	Leg leg;
	leg.mode = mode;
	leg.from = from;
	leg.to = to;
	leg.from_point = from_point;
	leg.to_point = to_point;
	leg.distance_km = distance;
	leg.load_tons = load_tons;
	leg.trips = trips;
	leg.transit_hours = hours;
	leg.cost = load_tons * distance * mode_spec.cost_per_ton_km;
	// §2.3 (R6): o frete RODOVIARIO charged (a perna real) paga o acesso da
	// regiao de ORIGEM com o mesmo helper do primario (B5). Navio/aviao ficam
	// em 1,0; perna com origem em porto (sem cidade) tambem. OFF = 1,0 byte a
	// byte. O `leg_unit_freight` (estimativa de ranking no trade) continua a
	// tarifa-base: o custo COBRADO e' este.
	if (ws_.infra_freight && mode == TransportMode::Truck) {
		const City* origin = find_city(from);
		if (origin != nullptr && origin->region.ready) {
			leg.cost *= infra_access_multiplier(
				origin->region, ws_.infra_access_penalty);
		}
	}
	return leg;
}
double SimCore::distance_km(const MapPoint& a, const MapPoint& b) const {
	const double lat1 = radians(to_lat(a.y));
	const double lat2 = radians(to_lat(b.y));
	const double dlat = radians(to_lat(b.y) - to_lat(a.y));

	// Mundo cilíndrico: a longitude dá a volta em ±180°, então a rota sempre usa
	// o caminho mais curto (ex.: Havaí -> Japão cruza o Pacífico, não o Atlântico).
	double dlon_degrees = to_lon(b.x) - to_lon(a.x);
	if (dlon_degrees > 180.0) {
		dlon_degrees -= 360.0;
	} else if (dlon_degrees < -180.0) {
		dlon_degrees += 360.0;
	}
	const double dlon = radians(dlon_degrees);

	const double s1 = std::sin(dlat / 2.0);
	const double s2 = std::sin(dlon / 2.0);
	const double h = s1 * s1 + std::cos(lat1) * std::cos(lat2) * s2 * s2;
	return 2.0 * kEarthRadiusKm * std::asin(std::sqrt(h));
}
double SimCore::leg_unit_freight(TransportMode mode,
		double distance_km_value) const {
	const ModeSpec& mode_spec = spec(mode);
	return distance_km_value * (mode_spec.cost_per_ton_km
		+ mode_spec.fuel_per_ton_km * fleet_fuel_price(mode)
		+ mode_spec.fleet_cost_per_ton_km);
}
double SimCore::leg_unit_freight_food(TransportMode mode,
		double distance_km_value) const {
	// Só a tarifa: comida não paga o sobrepreço de fuel/frota. O veículo e o
	// combustível continuam exigidos no embarque (route_demand), então a
	// frota segue sendo um gargalo físico — o que muda é quem absorve o custo.
	return distance_km_value * spec(mode).cost_per_ton_km;
}

bool SimCore::settle_fleet_freight(City& buyer, City& seller, Money freight) {
	// R8.2 etapa 1 (rework.fleet_freight): o pagador ja' debitou o MESMO
	// `Money`; aqui so' se escolhe o recebedor e cada parte sai por
	// `split_largest_remainder` (soma exata em ticks, nunca re-quantizada).
	const auto nearest_port = [this](const City& city) -> int {
		int best = -1;
		double best_distance = 0.0;
		for (std::size_t pi = 0; pi < ws_.ports.size(); ++pi) {
			const Port& port = ws_.ports[pi];
			if (port.nation != city.nation || port.landmass != city.landmass) {
				continue;
			}
			const double distance = distance_km(city.center, port.center);
			if (best < 0 || distance < best_distance) {
				best = static_cast<int>(pi);
				best_distance = distance;
			}
		}
		return best;
	};
	const auto group_index_for = [this](const std::string& id) -> int {
		if (id.empty()) {
			return -1;
		}
		const auto found = ws_.group_lookup.find(id);
		if (found != ws_.group_lookup.end() && found->second >= 0
				&& found->second < static_cast<int>(ws_.groups.size())
				&& ws_.groups[static_cast<std::size_t>(found->second)].id == id) {
			return found->second;
		}
		for (std::size_t index = 0; index < ws_.groups.size(); ++index) {
			if (ws_.groups[index].id == id) {
				return static_cast<int>(index);
			}
		}
		return -1;
	};
	bool any_seller_pool = false;
	for (const FleetEntity& entity : ws_.fleet_pools) {
		if (entity.nation == seller.nation) {
			any_seller_pool = true;
			break;
		}
	}
	if (!any_seller_pool) {
		return false;
	}
	// Pesos por modal da rota: mesma massa de terra = caminhao; entre massas,
	// caminhao cidade->porto + navio porto->porto + caminhao porto->cidade,
	// com o peso de cada modal pela tarifa REGULADA do ModeSpec por km
	// (`leg_unit_freight`). Sem par de portos validos, caminhao (fallback
	// deterministico declarado).
	std::vector<std::pair<std::string, double>> modal_weights;
	if (seller.landmass == buyer.landmass) {
		modal_weights.emplace_back("truck", 1.0);
	} else {
		const int seller_port = nearest_port(seller);
		const int buyer_port = nearest_port(buyer);
		double truck_weight = 0.0;
		double ship_weight = 0.0;
		if (seller_port >= 0 && buyer_port >= 0) {
			const Port& sp = ws_.ports[static_cast<std::size_t>(seller_port)];
			const Port& bp = ws_.ports[static_cast<std::size_t>(buyer_port)];
			truck_weight = leg_unit_freight(TransportMode::Truck,
				distance_km(seller.center, sp.center))
				+ leg_unit_freight(TransportMode::Truck,
					distance_km(bp.center, buyer.center));
			ship_weight = leg_unit_freight(TransportMode::Ship,
				distance_km(sp.center, bp.center));
		}
		if (truck_weight > 0.0) {
			modal_weights.emplace_back("truck", truck_weight);
		}
		if (ship_weight > 0.0) {
			modal_weights.emplace_back("ship", ship_weight);
		}
		if (modal_weights.empty()) {
			modal_weights.emplace_back("truck", 1.0);
		}
	}
	std::vector<double> modal_w;
	modal_w.reserve(modal_weights.size());
	for (const auto& row : modal_weights) {
		modal_w.push_back(row.second);
	}
	const std::vector<Money> modal_parts =
		split_largest_remainder(freight, modal_w);
	std::map<std::string, double> ca_by_nation;
	const auto credit_legacy = [&](Money part) {
		if (part.ticks <= 0) {
			return;
		}
		const double units = port_to_double(part);
		seller.firm_receive_money(part);
		seller.freight_revenue += part;
		ws_.freight_owner_activity[seller.id] += units;
		ws_.r3.note_freight_owner(seller.nation, seller.id, buyer.nation,
			units);
		ca_by_nation[seller.nation] += units;
	};
	for (std::size_t modal_slot = 0; modal_slot < modal_weights.size();
			++modal_slot) {
		const Money modal_part = modal_parts[modal_slot];
		if (modal_part.ticks <= 0) {
			continue;
		}
		std::vector<std::size_t> candidates;
		for (std::size_t index = 0; index < ws_.fleet_pools.size(); ++index) {
			const FleetEntity& entity = ws_.fleet_pools[index];
			if (entity.nation != seller.nation
					|| entity.modal != modal_weights[modal_slot].first) {
				continue;
			}
			if (group_index_for(entity.owner_group_id) < 0) {
				continue;
			}
			candidates.push_back(index);
		}
		if (candidates.empty()) {
			credit_legacy(modal_part);
			continue;
		}
		std::sort(candidates.begin(), candidates.end(),
			[this](std::size_t left, std::size_t right) {
				const FleetEntity& a = ws_.fleet_pools[left];
				const FleetEntity& b = ws_.fleet_pools[right];
				if (a.id != b.id) {
					return a.id < b.id;
				}
				return left < right;
			});
		std::vector<double> weights;
		weights.reserve(candidates.size());
		for (const std::size_t index : candidates) {
			const FleetEntity& entity = ws_.fleet_pools[index];
			weights.push_back(std::max(0.0,
				entity.vehicles * entity.health - entity.busy));
		}
		const std::vector<Money> pool_parts =
			split_largest_remainder(modal_part, weights);
		for (std::size_t slot = 0; slot < candidates.size(); ++slot) {
			const Money part = pool_parts[slot];
			if (part.ticks <= 0) {
				continue;
			}
			FleetEntity& entity = ws_.fleet_pools[candidates[slot]];
			const int group_index = group_index_for(entity.owner_group_id);
			if (group_index < 0) {
				credit_legacy(part);
				continue;
			}
			Group& group = ws_.groups[static_cast<std::size_t>(group_index)];
			const double units = port_to_double(part);
			group.fleet_freight_total += part;
			group.fleet_freight_today += part;
			// R8.2 (fecho QA, bloqueio 1): a receita de frete segue o MESMO
			// caminho fiscal de `route_group_profit`, sem re-quantizar o
			// `Money` recebido. O total (part) ja' esta' em maos; o imposto
			// e' separado por maior-resto em ticks e a soma continua exata.
			group.revenue_total += units;
			group.profit_total += units;
			if (group.state_owned) {
				// Estatal: lucro -> orcamento do anfitriao (cidade vendedora),
				// como `route_group_profit`; o grupo nao retem caixa.
				seller.government_budget += part;
			} else {
				const double holiday =
					sector_tax_holiday(seller.nation, group.sector);
				const double tax_rate = std::clamp(
					kCorporateTaxRate * (1.0 - holiday), 0.0, 1.0);
				Money tax_money{};
				Money net_money{};
				if (tax_rate <= 0.0) {
					net_money = part;
				} else if (tax_rate >= 1.0) {
					tax_money = part;
				} else {
					const std::vector<Money> split =
						split_largest_remainder(part,
							{tax_rate, 1.0 - tax_rate});
					tax_money = split[0];
					net_money = split[1];
				}
				if (tax_money.ticks > 0) {
					const double tax_paid = port_to_double(tax_money);
					seller.government_budget += tax_money;
					group.taxes_total += tax_paid;
					ws_.group_flows[seller.nation].taxes += tax_paid;
				}
				group.cash += net_money;
				group.distributable += net_money;
				group.profit_by_host[seller.nation] +=
					port_to_double(net_money);
				// Incentivo (mesma regra de `route_group_profit`): subsidio
				// ad valorem sobre a receita, pago pelo orcamento do
				// anfitriao (0 por padrao; nao paga com `firms_own_cash`).
				if (!ws_.firms_own_cash) {
					const double subsidy_rate =
						sector_subsidy(seller.nation, group.sector);
					if (subsidy_rate > 0.0 && units > 0.0) {
						const double subsidy = treasury::take_budget(
							seller, units * subsidy_rate);
						if (subsidy > 0.0) {
							const Money subsidy_money =
								port_to_money(subsidy);
							group.cash += subsidy_money;
							group.distributable += subsidy_money;
							ws_.group_flows[seller.nation].subsidy += subsidy;
						}
					}
				}
			}
			ws_.fleet_freight_paid_total += part;
			entity.freight_total += part;
			entity.freight_today += part;
			const auto fleet_found = ws_.fleets.find(entity.nation);
			if (fleet_found != ws_.fleets.end()) {
				fleet_found->second.freight_total += part;
				fleet_found->second.freight_today += part;
			}
			const std::string owner_nation = !group.origin_nation.empty()
				? group.origin_nation : entity.nation;
			ws_.freight_owner_activity[entity.base_city] += units;
			ws_.r3.note_freight_owner(owner_nation, entity.base_city,
				buyer.nation, units);
			ca_by_nation[owner_nation] += units;
		}
	}
	for (const auto& row : ca_by_nation) {
		if (row.second != 0.0) {
			bop::note_ca(ws_, row.first, row.second);
		}
	}
	bop::note_ca(ws_, buyer.nation, -port_to_double(freight));
	return true;
}

void SimCore::settle_freight(City& buyer, City& seller, Money freight) {
	if (freight.ticks <= 0) {
		return;
	}
	const double amount = port_to_double(freight);
	if (!ws_.external_rework.freight_owner) {
		// Caminho historico, termo a termo: o comprador credita a si mesmo.
		buyer.service_receive(amount);
		buyer.freight_revenue += freight;
		return;
	}
	// R8.2 etapa 1 (rework.fleet_freight): com ON o frete vai ao grupo dono
	// do pool FleetEntity da nacao vendedora; sem pool/grupo dono cai no
	// caminho legado de origem (nacoes sem grupo incluidas).
	if (ws_.fleet_freight) {
		if (ws_.fleet_entities && ws_.fleet_pools.empty()
				&& !ws_.fleets.empty()) {
			init_fleet_entities();
		}
		if (!ws_.fleet_pools.empty()
				&& settle_fleet_freight(buyer, seller, freight)) {
			return;
		}
	}
	// R3b (fix aprovado 29/11/2026): o frete e a receita do canal R1 de
	// autorizacao por ORIGEM. O comprador pagou a carga com `trade_firm_pay`
	// (firm_sub do comprador) e a receita volta ao bolso de FIRMAS da regiao
	// de origem - analogo ao `trade_firm_pay`, do lado do recebedor. O
	// `service_sub` nao participa da compra de comida (nem de salarios e
	// insumos); creditar ali deixava a origem com fome (escada 96 -> 93 ->
	// 114 do diagnostico do R3b). O `firm_sub` circula em salarios, insumos e
	// comida.
	seller.firm_receive(amount);
	seller.freight_revenue += freight;
	ws_.freight_owner_activity[seller.id] += amount;
	ws_.r3.note_freight_owner(seller.nation, seller.id, buyer.nation,
		amount);
	// R3e (§2.5): frete cross-border e' exportacao de servico da origem e
	// importacao do comprador; domestico cancela no par.
	bop::note_ca(ws_, seller.nation, amount);
	bop::note_ca(ws_, buyer.nation, -amount);
}

void SimCore::settle_demurrage(City& buyer, City& seller, Money value) {
	// R8.2 etapa 1: demurrage continua no destino legado da R3b (origem no
	// ON, comprador no OFF) ate decisao explicita (fleet_r8.md secao 7).
	if (value.ticks <= 0) {
		return;
	}
	const double amount = port_to_double(value);
	if (!ws_.external_rework.freight_owner) {
		buyer.service_receive(amount);
		buyer.freight_revenue += value;
		return;
	}
	seller.firm_receive_money(value);
	seller.freight_revenue += value;
	ws_.freight_owner_activity[seller.id] += amount;
	ws_.r3.note_freight_owner(seller.nation, seller.id, buyer.nation,
		amount);
	bop::note_ca(ws_, seller.nation, amount);
	bop::note_ca(ws_, buyer.nation, -amount);
}

void SimCore::settle_transport_fee(City& origin, Money value) {
	if (value.ticks <= 0) {
		return;
	}
	if (!ws_.external_rework.freight_owner) {
		// BORDA: o vaso do mundo e' `Money`; quem paga ja debitou e o valor
		// entra aqui com a MESMA quantizacao (uma por pagamento).
		ws_.transport_cash += value;
		return;
	}
	// R3b: taxa de acesso da propria regiao (comida regional, pulmao de
	// armazenagem) deixa de entrar no vaso global e vai ao setor de servicos
	// da cidade de origem. O pagador ja debitou; nada e criado.
	const double amount = port_to_double(value);
	origin.service_receive(amount);
	ws_.freight_owner_activity[origin.id] += amount;
	ws_.r3.note_freight_owner(origin.nation, origin.id, origin.nation, amount);
}
} // namespace ogs
