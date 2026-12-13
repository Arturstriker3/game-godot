// Módulo de domínio: geometria e frete (S8 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../bop.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cmath>
#include <string>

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
