// R8.0 - diagnostico de leitura da frota real x derivada (docs/economy/
// fleet_r8.md secao 5, flag `rework.fleet_diag`, default OFF).
//
// Testes C++ de derivacao PURA sobre a fixture sintetica `freight_2c`
// (frota declarada AAA: 10 caminhoes / 2 navios / 1 aviao), `market_3c`
// (comercio real com caminhao) e o mundo de bolso (grupos candidatos):
//   * inventario por modal e capacidade efetiva de hoje (veiculos x saude -
//     ocupados, x lote do ModeSpec);
//   * frota derivada x dona (hoje: dona = 0, sem FleetEntity ate R8.1);
//   * dono candidato: grupos existentes do setor `transport`;
//   * frete atual pago a origem (soma exata de City::freight_revenue em ticks);
//   * lotes por modal/classe com cargo_class_source `missing`/`declared_default`;
//   * `air_legs_emitted == 0` com avioes comprados e comercio ativo (a lacuna
//     declarada: nenhum caminho de comercio chama make_leg(Plane));
//   * zero escrita: derivacao e' const, digest do save e money_total intactos;
//     flag default false e nao serializada (save identico com flag ON).
//
// Nenhum numero aqui e' dado de simulacao: sao andaime de teste (o lote de
// 25/2000/20 t do ModeSpec e' repetido literal como em test_logistics_block).
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/fleet_diag.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <string>

using doctest::Approx;

namespace {

// Lotes do ModeSpec (literais de proposito, como no test_logistics_block).
constexpr double kTruckBatchTons = 25.0;
constexpr double kShipBatchTons = 2000.0;
constexpr double kPlaneBatchTons = 20.0;

ogs::fleet_diag::CargoClassMap missing_classes() {
	ogs::fleet_diag::CargoClassMap classes;
	classes.source = "missing";
	return classes;
}

} // namespace

TEST_CASE("R8.0: inventario por modal e capacidade efetiva de hoje") {
	ogs::test::BlockWorld world("freight_2c.json");
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	fleet.trucks = 10.0;
	fleet.ships = 2.0;
	fleet.planes = 1.0;
	fleet.health[0] = 0.8;
	fleet.health[1] = 0.5;
	fleet.health[2] = 1.0;
	fleet.trucks_busy = 2.0;
	fleet.ships_busy = 0.5;
	fleet.planes_busy = 2.0;  // acima da frota: capacidade satura em 0
	fleet.derived = true;

	const ogs::fleet_diag::FleetDiag diag =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	REQUIRE(diag.nations.size() == 1);
	const ogs::fleet_diag::NationFleetDiag& row = diag.nations[0];
	CHECK(row.nation == "AAA");
	// Inventario: contagem nominal de Fleet (1 t do bem = 1 veiculo).
	CHECK(row.vehicles.truck == Approx(10.0));
	CHECK(row.vehicles.ship == Approx(2.0));
	CHECK(row.vehicles.plane == Approx(1.0));
	// Capacidade efetiva = max(0, veiculos x saude - ocupados) x lote do modo.
	CHECK(row.capacity_tons_day.truck
		== Approx((10.0 * 0.8 - 2.0) * kTruckBatchTons));
	CHECK(row.capacity_tons_day.ship
		== Approx((2.0 * 0.5 - 0.5) * kShipBatchTons));
	CHECK(row.capacity_tons_day.plane == Approx(0.0));
	// Frota derivada x dona: R8.0 nao tem FleetEntity (dona = 0).
	CHECK(row.derived);
	CHECK(row.total_vehicles == Approx(13.0));
	CHECK(row.derived_vehicles == Approx(13.0));
	CHECK(row.owned_vehicles == Approx(0.0));

	// Fleet::derived=false e' declarada como tal (nao vira derivada por conta).
	fleet.derived = false;
	const ogs::fleet_diag::FleetDiag declared =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	REQUIRE(declared.nations.size() == 1);
	CHECK_FALSE(declared.nations[0].derived);
	CHECK(declared.nations[0].derived_vehicles == Approx(0.0));
	CHECK(declared.nations[0].owned_vehicles == Approx(0.0));
}

TEST_CASE("R8.0: dono candidato sao grupos existentes do setor transport") {
	ogs::test::PocketWorld world;
	// Mundo de bolso: grupos AAA_WOOD (wood) e AAA_FUEL (energy) -- nenhum e'
	// candidato; a ausencia e' declarada com lista vazia.
	{
		const ogs::fleet_diag::FleetDiag diag =
			ogs::fleet_diag::derive(world.ws, missing_classes());
		REQUIRE(diag.groups.empty());
		REQUIRE(diag.nations.size() == 1);
		CHECK(diag.nations[0].candidate_groups.empty());
	}
	// Grupos do setor transport entram em ordem de ws.groups, com state_owned
	// preservado; os demais setores continuam fora.
	ogs::Group private_transport;
	private_transport.id = "G-AAA-transport-0";
	private_transport.origin_nation = "AAA";
	private_transport.sector = "transport";
	private_transport.state_owned = false;
	world.ws.groups.push_back(private_transport);
	ogs::Group public_transport;
	public_transport.id = "G-AAA-transport-1";
	public_transport.origin_nation = "AAA";
	public_transport.sector = "transport";
	public_transport.state_owned = true;
	world.ws.groups.push_back(public_transport);
	const std::size_t groups_before = world.ws.groups.size();

	const ogs::fleet_diag::FleetDiag diag =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	CHECK(world.ws.groups.size() == groups_before);  // nada criado/mutado
	REQUIRE(diag.groups.size() == 2);
	CHECK(diag.groups[0].id == "G-AAA-transport-0");
	CHECK(diag.groups[0].nation == "AAA");
	CHECK(diag.groups[0].sector == "transport");
	CHECK_FALSE(diag.groups[0].state_owned);
	CHECK(diag.groups[0].vehicles.truck == Approx(0.0));
	CHECK(diag.groups[0].capacity_tons_day.truck == Approx(0.0));
	CHECK(diag.groups[1].id == "G-AAA-transport-1");
	CHECK(diag.groups[1].state_owned);
	REQUIRE(diag.nations.size() == 1);
	REQUIRE(diag.nations[0].candidate_groups.size() == 2);
	CHECK(diag.nations[0].candidate_groups[0] == "G-AAA-transport-0");
	CHECK(diag.nations[0].candidate_groups[1] == "G-AAA-transport-1");
}

TEST_CASE("R8.0: frete atual pago a origem soma City::freight_revenue em ticks") {
	ogs::test::BlockWorld world("freight_2c.json");
	REQUIRE(world.ws.external_rework.freight_owner);
	ogs::City& buyer = world.city("DEST");
	ogs::City& origin = world.city("ORIG");
	const double money_before = world.core.money_total();
	const double freight = 150.0;
	REQUIRE(buyer.trade_firm_pay(false, freight,
		ogs::City::kR1TradeDomestic) == Approx(freight));
	world.core.settle_freight(buyer, origin, ogs::port_to_money(freight));

	const ogs::fleet_diag::FleetDiag diag =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	// R3b ON credita a cidade de ORIGEM; a soma em ticks pela porta devolve o
	// mesmo valor quantizado do frete.
	CHECK(diag.freight_paid_to_origin_total
		== Approx(ogs::port_to_double(ogs::port_to_money(freight))));
	CHECK(ogs::port_to_double(origin.freight_revenue) == Approx(freight));
	CHECK(ogs::port_to_double(buyer.freight_revenue) == Approx(0.0));
	// A derivacao nao cria nem destrói dinheiro.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("R8.0: lotes por modal/classe e fonte declarada x ausente") {
	ogs::test::BlockWorld world("freight_2c.json");
	const int wheat = world.product("wheat");
	const int diesel = world.product("diesel");
	REQUIRE(wheat == 0);
	REQUIRE(diesel == 1);
	world.ws.last_orders.clear();
	{
		ogs::TradeOrder order;
		order.product = wheat;
		ogs::Leg truck;
		truck.mode = ogs::TransportMode::Truck;
		ogs::Leg ship;
		ship.mode = ogs::TransportMode::Ship;
		order.legs = {truck, ship};
		world.ws.last_orders.push_back(order);
	}
	{
		// Dois trechos de caminhao no MESMO lote contam o lote uma vez.
		ogs::TradeOrder order;
		order.product = diesel;
		ogs::Leg first;
		first.mode = ogs::TransportMode::Truck;
		ogs::Leg second;
		second.mode = ogs::TransportMode::Truck;
		order.legs = {first, second};
		world.ws.last_orders.push_back(order);
	}
	{
		// Produto fora do catalogo: fallback declarado (ou missing).
		ogs::TradeOrder order;
		order.product = -1;
		ogs::Leg truck;
		truck.mode = ogs::TransportMode::Truck;
		order.legs = {truck};
		world.ws.last_orders.push_back(order);
	}

	// Sem tabela carregada (R8.0): fonte "missing" e classe "missing".
	const ogs::fleet_diag::FleetDiag absent =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	CHECK(absent.cargo_class_source == "missing");
	REQUIRE(absent.freight_lots_by_mode_class.count("truck") == 1);
	REQUIRE(absent.freight_lots_by_mode_class.count("ship") == 1);
	CHECK(absent.freight_lots_by_mode_class.at("truck").at("missing") == 3);
	CHECK(absent.freight_lots_by_mode_class.at("ship").at("missing") == 1);
	CHECK(absent.freight_lots_by_mode_class.at("plane").empty());

	// Tabela declarada (contrato da R8.4): produto mapeado usa a classe; o
	// ausente cai no fallback declarado "container".
	ogs::fleet_diag::CargoClassMap declared;
	declared.source = "declared_default";
	declared.product_class["wheat"] = "bulk";
	const ogs::fleet_diag::FleetDiag mapped =
		ogs::fleet_diag::derive(world.ws, declared);
	CHECK(mapped.cargo_class_source == "declared_default");
	CHECK(mapped.freight_lots_by_mode_class.at("truck").at("bulk") == 1);
	CHECK(mapped.freight_lots_by_mode_class.at("truck").at("container") == 2);
	CHECK(mapped.freight_lots_by_mode_class.at("ship").at("bulk") == 1);
	CHECK(mapped.freight_lots_by_mode_class.at("plane").empty());
	CHECK(std::abs(mapped.air_legs_emitted) == 0);
	CHECK(mapped.air_status == "unsupported");
}

TEST_CASE("R8.0: air_legs_emitted == 0 com avioes comprados e comercio ativo") {
	ogs::test::BlockWorld world("market_3c.json");
	const int wheat = world.product("wheat");
	REQUIRE(wheat == 0);
	ogs::Fleet& fleet = world.ws.fleets.at("AAA");
	REQUIRE(fleet.planes == Approx(0.0));
	// Scaffolding: o unico bem comprado pelo `fleet_buy_core` e' lido como
	// aviao para provar que comprar avioes nao nasce perna aerea.
	world.ws.fleet_product_plane = wheat;
	double spent = 0.0;
	double unfilled = 0.0;
	const double bought = world.core.fleet_buy_core(
		"AAA", wheat, 3.0, 1.0, spent, unfilled);
	REQUIRE(bought == Approx(3.0));
	REQUIRE(fleet.planes == Approx(3.0));
	REQUIRE(fleet.vehicles_bought_total == Approx(3.0));

	// Comercio real do dia: a ordem AGRA -> PORTUS nasce com perna de caminhao.
	world.core.prologue();
	world.core.phase_trade();
	REQUIRE(!world.ws.last_orders.empty());
	bool has_leg = false;
	for (const ogs::TradeOrder& order : world.ws.last_orders) {
		for (const ogs::Leg& leg : order.legs) {
			has_leg = true;
			CHECK(leg.mode != ogs::TransportMode::Plane);
		}
	}
	REQUIRE(has_leg);

	const ogs::fleet_diag::FleetDiag diag =
		ogs::fleet_diag::derive(world.ws, missing_classes());
	CHECK(diag.air_legs_emitted == 0);
	CHECK(diag.air_status == "unsupported");
	CHECK(diag.freight_lots_by_mode_class.at("plane").empty());
	REQUIRE(diag.nations.size() == 1);
	CHECK(diag.nations[0].vehicles.plane == Approx(3.0));
}

TEST_CASE("R8.0: derivacao e' so leitura e a flag nao entra no save") {
	ogs::test::PocketWorld world;
	REQUIRE_FALSE(world.ws.fleet_diag);
	const std::uint64_t before = ogs::test::digest(world.ws, world.core);
	const double money_before = world.core.money_total();

	// Flag ON nao e' serializada: o save/digest continua identico.
	world.ws.fleet_diag = true;
	CHECK(ogs::test::digest(world.ws, world.core) == before);
	// Derivacao pura nao muda estado, save nem dinheiro.
	(void)ogs::fleet_diag::derive(world.ws, missing_classes());
	ogs::fleet_diag::CargoClassMap declared;
	declared.source = "declared_default";
	declared.product_class["wheat"] = "bulk";
	(void)ogs::fleet_diag::derive(world.ws, declared);
	CHECK(ogs::test::digest(world.ws, world.core) == before);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-12));
}
