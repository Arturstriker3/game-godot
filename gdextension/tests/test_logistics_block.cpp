// FASE Blocos / F3.2 - casos do bloco B8 (Frete e Logistica) sobre a fixture
// freight_2c (1 nacao, 2 cidades em massas diferentes, 1 frota, 1 porto e 2
// cargas em transito com dia de chegada fixo).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `phase_arrival` entrega o embarque no dia agendado e libera a frota;
//   * `route_demand` + `fleet_reserve` consomem o combustivel de cada modal
//     pela `ModeSpec` e prendem os veiculos do trecho;
//   * `port_charge`/`port_remaining_tons` registram fila e demurrage acima da
//     capacidade declarada do cais;
//   * `settle_freight` leva o frete do pagador ao dono da frota sem criar
//     dinheiro (soma zero no ledger).
//
// A fixture declara 1 porto (criterio B8). A perna maritima do nucleo exige
// dois cais; o cais de DESTINO usado no caso de diesel e' scaffolding do teste
// (comentado no lugar), nunca dado de jogo. Nenhum numero aqui e' dado de
// simulacao. Ver docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

// ModeSpec do nucleo (coefficiente fisico de combustivel por modal), repetido
// aqui como valor LITERAL de proposito: se o nucleo mudar a calibragem, este
// teste falha e o numero tem que ser renegociado com o dono, nao recalculado.
constexpr double kTruckFuelPerTonKm = 0.00004;
constexpr double kShipFuelPerTonKm = 0.000003;
constexpr double kPlaneFuelPerTonKm = 0.0002;
constexpr double kTruckCostPerTonKm = 0.0015;
constexpr double kShipCostPerTonKm = 0.0003;
constexpr double kPlaneCostPerTonKm = 0.012;
constexpr double kTruckFleetPerTonKm = 0.00003;
constexpr double kShipFleetPerTonKm = 0.000006;
constexpr double kPlaneFleetPerTonKm = 0.000225;

bool allowed_by(const std::vector<std::string>& patterns,
		const std::string& path) {
	for (const std::string& pattern : patterns) {
		if (ogs::test::path_matches(pattern, path)) {
			return true;
		}
	}
	return false;
}

} // namespace

TEST_CASE("frete: fixture freight_2c carrega 2 cidades, 1 frota, 1 porto e cargas") {
	ogs::test::BlockWorld world("freight_2c.json");

	CHECK(world.ws.products == 3);
	CHECK(world.ws.cities.size() == 2);
	CHECK(world.product("wheat") == 0);
	CHECK(world.product("diesel") == 1);
	CHECK(world.product("jet_fuel") == 2);
	CHECK(world.ws.day == 0);

	// Massas diferentes: a rota da fixture e' caminhao -> navio -> caminhao.
	CHECK(world.city("ORIG").landmass == "L1");
	CHECK(world.city("DEST").landmass == "L2");

	REQUIRE(world.ws.ports.size() == 1);
	const ogs::Port& port = world.ws.ports[0];
	CHECK(port.id == "ORIG_PORT");
	CHECK(port.host_city == "ORIG");
	CHECK(port.data_capacity);
	CHECK(port.base_capacity_t_per_day == Approx(1000.0));
	CHECK(port.capacity_t_per_day == Approx(1000.0));

	REQUIRE(world.ws.fleets.count("AAA") == 1);
	const ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	CHECK(fleet.trucks == Approx(10.0));
	CHECK(fleet.ships == Approx(2.0));
	CHECK(fleet.planes == Approx(1.0));
	CHECK(fleet.diesel == Approx(500.0));
	CHECK(fleet.jet_fuel == Approx(100.0));
	CHECK(fleet.spare_parts == Approx(5.0));

	// O preco do grau que cada modal queima vem do catalogo da fixture.
	CHECK(world.core.fleet_fuel_price(ogs::TransportMode::Truck)
		== Approx(40.0));
	CHECK(world.core.fleet_fuel_price(ogs::TransportMode::Ship)
		== Approx(40.0));
	CHECK(world.core.fleet_fuel_price(ogs::TransportMode::Plane)
		== Approx(80.0));

	// Duas cargas ja' agendadas pelo comercio (dado de TESTE).
	REQUIRE(world.ws.in_transit.size() == 2);
	CHECK(world.ws.in_transit[0].to_city == "DEST");
	CHECK(world.ws.in_transit[0].product == 0);
	CHECK(world.ws.in_transit[0].amount == Approx(120.0));
	CHECK(world.ws.in_transit[0].arrival_day == 2);
	CHECK(world.ws.in_transit[1].to_city == "ORIG");
	CHECK(world.ws.in_transit[1].product == 1);
	CHECK(world.ws.in_transit[1].arrival_day == 4);

	// Capacidade declarada nao e' sobrescrita pela formula de populacao.
	world.core.init_port_capacities();
	CHECK(world.ws.ports[0].capacity_t_per_day == Approx(1000.0));
	CHECK(world.ws.ports[0].used_today_t == Approx(0.0));
}

TEST_CASE("frete: embarque chega no dia agendado, nem antes nem depois") {
	ogs::test::BlockWorld world("freight_2c.json");
	const int wheat = world.product("wheat");
	const int diesel = world.product("diesel");
	ogs::City& orig = world.city("ORIG");
	ogs::City& dest = world.city("DEST");
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	// Reserva que o comercio fez no embarque (runtime, fora do save): o
	// `phase_arrival` devolve os veiculos na chegada.
	fleet.trucks_busy = 3.0;
	fleet.ships_busy = 1.0;
	const double orig_diesel_before = orig.markets[diesel].stock;

	// Dia 1: nenhuma das duas cargas venceu (2 e 4).
	world.ws.day = 1;
	world.core.phase_arrival();
	CHECK(world.ws.in_transit.size() == 2);
	CHECK(dest.markets[wheat].stock == Approx(0.0));
	CHECK(fleet.trucks_busy == Approx(3.0));
	CHECK(fleet.ships_busy == Approx(1.0));

	// Dia 2: a carga para DEST chega exatamente no dia previsto.
	world.ws.day = 2;
	world.core.phase_arrival();
	CHECK(world.ws.in_transit.size() == 1);
	CHECK(dest.markets[wheat].stock == Approx(120.0));
	// A carga maritima libera 2 caminhoes e 1 navio.
	CHECK(fleet.trucks_busy == Approx(1.0));
	CHECK(fleet.ships_busy == Approx(0.0));

	// Dia 3: nada muda; a segunda carga continua no mar/estrada.
	world.ws.day = 3;
	world.core.phase_arrival();
	CHECK(world.ws.in_transit.size() == 1);
	CHECK(dest.markets[wheat].stock == Approx(120.0));
	CHECK(orig.markets[diesel].stock == Approx(orig_diesel_before));

	// Dia 4: a segunda carga entra em ORIG e o transito esvazia.
	world.ws.day = 4;
	world.core.phase_arrival();
	CHECK(world.ws.in_transit.empty());
	CHECK(orig.markets[diesel].stock == Approx(orig_diesel_before + 40.0));
	CHECK(fleet.trucks_busy == Approx(0.0));

	// Repetir o dia nao entrega a mesma carga de novo.
	world.core.phase_arrival();
	CHECK(orig.markets[diesel].stock == Approx(orig_diesel_before + 40.0));
}

TEST_CASE("frete: diesel por modal segue a ModeSpec na rota da fixture") {
	ogs::test::BlockWorld world("freight_2c.json");
	ogs::City& orig = world.city("ORIG");
	ogs::City& dest = world.city("DEST");
	REQUIRE(world.ws.ports.size() == 1);
	const ogs::Port& orig_port = world.ws.ports[0];

	// Scaffolding do teste: a travessia maritima do nucleo exige o cais de
	// destino. A fixture declara so' o cais de origem (criterio B8); este
	// segundo cais existe apenas para a conta da perna de navio.
	ogs::Port dest_pier;
	dest_pier.id = "DEST_PIER";
	dest_pier.name = "Cais de Destino";
	dest_pier.nation = "AAA";
	dest_pier.landmass = "L2";
	dest_pier.host_city = "DEST";
	dest_pier.center = ogs::MapPoint{1500.0, 1120.0};
	dest_pier.data_capacity = true;
	dest_pier.base_capacity_t_per_day = 500.0;
	dest_pier.capacity_t_per_day = 500.0;
	world.ws.ports.push_back(dest_pier);

	const double leg_t1 = world.core.distance_km(orig.center, orig_port.center);
	const double leg_ship = world.core.distance_km(orig_port.center,
		world.ws.ports[1].center);
	const double leg_t2 = world.core.distance_km(world.ws.ports[1].center,
		dest.center);
	REQUIRE(leg_t1 > 1.0);
	REQUIRE(leg_ship > 1.0);
	REQUIRE(leg_t2 > 1.0);

	const double tons = 100.0;
	const ogs::TransportDemand demand =
		world.core.route_demand(orig, dest, 0, 1, tons);
	// Dois trechos de caminhao (coleta/entrega no cais) e um de navio.
	CHECK(demand.distance_truck_km == Approx(leg_t1 + leg_t2));
	CHECK(demand.distance_ship_km == Approx(leg_ship));
	CHECK(demand.trucks == Approx(8.0));  // ceil(100/25) x 2 pernas
	CHECK(demand.ships == Approx(1.0));   // ceil(100/2000)
	CHECK(demand.planes == Approx(0.0));
	CHECK(demand.diesel == Approx(tons * (leg_t1 * kTruckFuelPerTonKm
		+ leg_ship * kShipFuelPerTonKm + leg_t2 * kTruckFuelPerTonKm)));
	CHECK(demand.jet_fuel == Approx(0.0));

	// A reserva desconta exatamente o diesel do pedido e prende os veiculos.
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	const double diesel_before = fleet.diesel;
	world.core.fleet_reserve("AAA", demand);
	CHECK(fleet.diesel == Approx(diesel_before - demand.diesel));
	CHECK(fleet.diesel_used_today == Approx(demand.diesel));
	CHECK(fleet.fuel_used_today == Approx(demand.diesel));
	CHECK(fleet.trucks_busy == Approx(demand.trucks));
	CHECK(fleet.ships_busy == Approx(demand.ships));

	// Combustivel curto limita o lote (o teto de capacidade segue inteiro).
	// Solta os veiculos presos acima para isolar a falta de diesel.
	fleet.trucks_busy = 0.0;
	fleet.ships_busy = 0.0;
	fleet.diesel = demand.diesel * 0.5;
	bool fuel_limited = false;
	const double scale = world.core.fleet_capacity_scale("AAA", demand,
		fuel_limited);
	CHECK(scale == Approx(0.5));
	CHECK(fuel_limited);

	// Aviao: o nucleo nao emite frete aereo hoje; o coeficiente fisico entra
	// na tarifa unitaria, entao a conta e' verificavel por modal.
	const double jet_price = world.core.fleet_fuel_price(
		ogs::TransportMode::Plane);
	CHECK(jet_price == Approx(80.0));
	const double plane_km = leg_t1 + leg_ship + leg_t2;
	const double plane_unit = world.core.leg_unit_freight(
		ogs::TransportMode::Plane, plane_km);
	CHECK(plane_unit == Approx(plane_km * (kPlaneCostPerTonKm
		+ kPlaneFuelPerTonKm * jet_price + kPlaneFleetPerTonKm)));
	// A parte que sobra ao descontar a tarifa e' combustivel + uso da frota.
	CHECK(plane_unit - world.core.leg_unit_freight_food(
		ogs::TransportMode::Plane, plane_km)
		== Approx(plane_km * (kPlaneFuelPerTonKm * jet_price
			+ kPlaneFleetPerTonKm)));
	// Caminhao e navio: mesma decomposicao (diesel no lugar do querosene).
	CHECK(world.core.leg_unit_freight(ogs::TransportMode::Truck, plane_km)
		- world.core.leg_unit_freight_food(ogs::TransportMode::Truck, plane_km)
		== Approx(plane_km * (kTruckFuelPerTonKm * 40.0
			+ kTruckFleetPerTonKm)));
	CHECK(world.core.leg_unit_freight(ogs::TransportMode::Ship, plane_km)
		- world.core.leg_unit_freight_food(ogs::TransportMode::Ship, plane_km)
		== Approx(plane_km * (kShipFuelPerTonKm * 40.0
			+ kShipFleetPerTonKm)));

	// Tempo de calendario do aviao: 800 km/h em 24 h de jornada, 3 h de solo e
	// um lote de transbordo.
	const ogs::Leg plane_leg = world.core.make_leg(ogs::TransportMode::Plane,
		"ORIG", "DEST", orig.center, dest.center, 10.0);
	const double plane_distance = world.core.distance_km(orig.center,
		dest.center);
	CHECK(plane_leg.trips == 1);
	CHECK(plane_leg.cost == Approx(10.0 * plane_distance
		* kPlaneCostPerTonKm));
	CHECK(plane_leg.transit_hours == Approx(
		plane_distance / 800.0 + 3.0 + ogs::kLoadHoursPerBatch));
}

TEST_CASE("frete: porto acima da capacidade entra em fila e paga demurrage") {
	ogs::test::BlockWorld world("freight_2c.json");
	world.core.init_port_capacities();
	REQUIRE(world.ws.ports.size() == 1);
	ogs::Port& port = world.ws.ports[0];
	REQUIRE(port.capacity_t_per_day == Approx(1000.0));
	world.core.reset_port_usage();

	// 1.500 t num cais de 1.000 t/dia: 500 t entram na fila, meio dia de
	// atraso e demurrage pela formula do nucleo (excesso x dias x preco).
	// B8: o cais devolve `Money` (ticks) e o teste compara o valor quantizado.
	ogs::Money demurrage = ogs::Money{};
	const double delay_days = world.core.port_charge(port, 1500.0, demurrage);
	CHECK(port.used_today_t == Approx(1500.0));
	CHECK(port.queue_t == Approx(500.0));
	CHECK(delay_days == Approx(0.5));
	CHECK(port.delay_hours == Approx(12.0));
	CHECK(demurrage == ogs::port_to_money(500.0 * 0.5
		* ogs::kPortDemurragePerTonDay));
	CHECK(port.demurrage == demurrage);
	// O resto de admissao do cais zera: nada passa sem fila.
	CHECK(world.core.port_remaining_tons(0, false) == Approx(0.0));

	// Mais 200 t: a fila vira o pico (700 t) e o atraso acumula.
	ogs::Money extra = ogs::Money{};
	const double extra_delay = world.core.port_charge(port, 200.0, extra);
	CHECK(extra == ogs::port_to_money(700.0 * 0.7
		* ogs::kPortDemurragePerTonDay));
	CHECK(extra_delay == Approx(0.7));
	CHECK(port.queue_t == Approx(700.0));
	CHECK(port.delay_hours == Approx(12.0 + 0.7 * ogs::kHoursPerDay));
	CHECK(port.demurrage == demurrage + extra);
	CHECK(world.core.port_remaining_tons(0, false) == Approx(0.0));
}

TEST_CASE("frete: frete pago sai do pagador e chega ao dono da frota") {
	ogs::test::BlockWorld world("freight_2c.json");
	REQUIRE(world.ws.external_rework.freight_owner);
	ogs::City& buyer = world.city("DEST");
	ogs::City& owner = world.city("ORIG");
	const double money_before = world.core.money_total();
	const double buyer_before = ogs::port_to_double(buyer.firm_cash);
	const double owner_before = ogs::port_to_double(owner.firm_cash);
	const double freight = 150.0;

	// O comprador paga o frete pelo canal das firmas (o mesmo que autorizou a
	// carga) e o liquidador credita o dono da frota na regiao de origem.
	REQUIRE(buyer.trade_firm_pay(false, freight, ogs::City::kR1TradeDomestic)
		== Approx(freight));
	world.core.settle_freight(buyer, owner, ogs::port_to_money(freight));

	CHECK(ogs::port_to_double(buyer.firm_cash) == Approx(buyer_before - freight));
	CHECK(ogs::port_to_double(owner.firm_cash) == Approx(owner_before + freight));
	CHECK(ogs::port_to_double(owner.freight_revenue) == Approx(freight));
	CHECK(world.ws.freight_owner_activity["ORIG"] == Approx(freight));
	// Transferencia estrita: o dinheiro do mundo nao muda.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	// O vaso legado de transporte nao recebe credito com a flag ligada.
	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(0.0));

	// Desligada a flag, o caminho historico credita o proprio pagador (o
	// dinheiro continua conservado; so' o dono do frete muda).
	ogs::test::BlockWorld historical("freight_2c.json");
	historical.ws.external_rework.freight_owner = false;
	ogs::City& payer = historical.city("DEST");
	ogs::City& seller = historical.city("ORIG");
	const double historical_money = historical.core.money_total();
	const double payer_firm = ogs::port_to_double(payer.firm_cash);
	REQUIRE(payer.trade_firm_pay(false, freight,
		ogs::City::kR1TradeDomestic) == Approx(freight));
	historical.core.settle_freight(payer, seller, ogs::port_to_money(freight));
	CHECK(ogs::port_to_double(payer.firm_cash) == Approx(payer_firm - freight));
	CHECK(ogs::port_to_double(payer.freight_revenue) == Approx(freight));
	CHECK(ogs::port_to_double(seller.freight_revenue) == Approx(0.0));
	CHECK(historical.core.money_total()
		== Approx(historical_money).epsilon(1e-9));
}

TEST_CASE("contrato: logistics.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("logistics"), contract, error), error);
	CHECK(contract.block == "logistics");
	CHECK(contract.fixture == "freight_2c.json");
	REQUIRE(contract.phases.size() == 2);
	CHECK(contract.phases[0] == "phase_arrival");
	CHECK(contract.phases[1] == "phase_fleet");
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: freight_2c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("logistics"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.in_transit.size() == 2);
	// B8 nao depende de `prologue`; o dia e' o da chegada do primeiro
	// embarque (arrival_day 2), como num save em curso. O segundo pedido
	// (arrival_day 4) sobrevive, entao o `in_transit` nao esvazia no diff.
	world.ws.day = 2;
	const ogs::test::LeafMap before =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	for (const std::string& phase : contract.phases) {
		REQUIRE_MESSAGE(
			ogs::test::run_block_phase(world.core, phase, error), error);
	}
	const ogs::test::LeafMap after =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	const std::vector<ogs::test::LeafChange> changes =
		ogs::test::diff_leaves(before, after);
	CHECK_FALSE(changes.empty());

	std::string outside;
	for (const ogs::test::LeafChange& change : changes) {
		if (!allowed_by(contract.allow, change.path)) {
			outside += "\n  " + change.path;
		}
	}
	CHECK_MESSAGE(outside.empty(),
		"escritas fora do contrato congelado:" << outside);

	// Entrada congelada sem efeito e' aviso, nunca erro (caso degenerado).
	std::string stale;
	for (const std::string& pattern : contract.allow) {
		bool used = false;
		for (const ogs::test::LeafChange& change : changes) {
			if (ogs::test::path_matches(pattern, change.path)) {
				used = true;
				break;
			}
		}
		if (!used) {
			stale += "\n  " + pattern;
		}
	}
	WARN_MESSAGE(stale.empty(),
		"entradas congeladas sem efeito neste caso:" << stale);
}
