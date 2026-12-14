// ESCALA §17.12 leva A — ESCOAMENTO: raiz, camada mundial e reserva de comida.
//
// Garantias:
//   a) com o combo G4 ligado (`day0_goods` + `day0_realistic` +
//      `basket_reanchor`) a camada MUNDIAL (R3c) deixa de ser zero: a partilha
//      do teto compartilhado e' derivada da demanda que a nacao NAO cobre
//      localmente (nacional x mundial), nunca de um 512 novo;
//   b) a reserva de comida e' dinamica (volume importavel do dia / lote medio
//      do porto + folga declarada) e cresce com a demanda — nao e' 512 fixo;
//   c) sem o combo o plano NAO e' usado: as camadas voltam ao teto unico de
//      antes (OFF/OFF-combo com o mesmo comportamento de sempre);
//   d) o teto global NAO muda (1024; a candidata 1 fica para a leva B).
//
// Fixture `pocket_world` (2 cidades AAA) + cidade estrangeira BBB; numeros
// sinteticos de teste, nenhum dado de simulacao.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

// Cidade estrangeira BBB que pode VENDER (estoque) ou COMPRAR (demanda).
ogs::City& add_foreign_city(ogs::test::PocketWorld& world, const char* id,
		const char* nation) {
	ogs::City foreign;
	foreign.id = id;
	foreign.name = id;
	foreign.nation = nation;
	foreign.home_nation = nation;
	foreign.landmass = "L1";
	foreign.center = {200.0, 200.0};
	foreign.population = 500000.0;
	foreign.simulation_population = 500000.0;
	foreign.pop.population = 500000.0;
	for (int p = 0; p < world.ws.products; ++p) {
		foreign.markets[p].price = world.ws.base_prices[p];
	}
	world.ws.cities.push_back(std::move(foreign));
	world.core.rebuild_indexes(true);
	return world.ws.cities.back();
}

// Demanda de insumo de `product` numa cidade (caminho legado do nucleo).
void add_input_demand(ogs::test::PocketWorld& world, int city_index,
		int product, double capacity) {
	ogs::Building building;
	building.id = "DEMAND-" + std::to_string(city_index);
	building.city = world.ws.cities[static_cast<std::size_t>(city_index)].id;
	building.output_product = world.product("timber");
	building.input_product = product;
	building.input_per_output = 1.0;
	building.capacity = capacity;
	building.output_scale = 1.0;
	building.jobs = 1.0;
	building.production_efficiency = 1.0;
	world.ws.buildings.push_back(std::move(building));
	world.core.rebuild_indexes(true);
}

void enable_combo(ogs::test::PocketWorld& world) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.day0_goods = true;
	world.ws.day0_realistic = true;
	world.ws.basket_reanchor = true;
	world.ws.r3.enabled = true;
}

}  // namespace

TEST_CASE("§17.12 leva A: camada mundial viva no dia 1 (partilha derivada)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	// AAA: AGRA precisa de 1.500 t/dia; PORTUS vende 1.000 t.
	// A nao-atendivel localmente (3.500 t) e' a demanda da camada MUNDIAL.
	world.ws.cities[0].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].stock = 1000.0;
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	add_input_demand(world, 0, timber, 1500.0);
	ogs::City& seller = add_foreign_city(world, "FORA", "BBB");
	seller.markets[timber].stock = 5000.0;
	enable_combo(world);

	world.core.phase_national();
	const double national = world.ws.r3.day_flow["shipments_national"];
	CHECK(national >= 1.0);
	CHECK(world.ws.r3.day_flow["shipment_food_reserve"] >= 0.0);
	// A partilha sai da demanda: nacional > 0 (ha' oferta local) e mundial
	// recebe o resto do teto (nao nasce em zero).
	CHECK(world.ws.r3.day_flow["layer_demand_national"] > 0.0);
	CHECK(world.ws.r3.day_flow["layer_demand_world"] > 0.0);

	world.core.phase_world();
	INFO("flows world_demand=" << world.ws.r3.day_flow["world_demand"]
		<< " world_matched=" << world.ws.r3.day_flow["world_matched"]
		<< " world_trade_value=" << world.ws.r3.day_flow["world_trade_value"]
		<< " transit=" << world.ws.in_transit.size()
		<< " shipments_today=" << world.ws.shipments_today);
	CHECK(world.ws.r3.day_flow["shipments_world"] >= 1.0);
	// Alguma carga saiu de BBB para AAA (a camada mundial casou).
	bool cross_border = false;
	for (const ogs::Shipment& shipment : world.ws.in_transit) {
		if (shipment.to_city == "AGRA" && shipment.fleet_nation == "BBB") {
			cross_border = true;
		}
	}
	CHECK(cross_border);
	// O teto global continua o mesmo.
	CHECK(world.ws.shipments_today <= static_cast<int>(
		ogs::kMaxShipmentsPerDayShared));
}

TEST_CASE("§17.12 leva A: reserva de comida nasce da necessidade do dia") {
	// A necessidade vem da POPULACAO (`pop.need` e' zerado pelo phase_reset
	// antes desta fase — era o bug do d10: reserva = 8, so' a folga).
	// Duas cidades de 1 M hab: necessidade de um dia = 600 t-eq; alvo de
	// cobertura de 3 d = 1.800 t-eq -> reserva >= 2 lotes de 1.000 t.
	ogs::test::PocketWorld hungry;
	const int wheat = hungry.product("wheat");
	REQUIRE(wheat >= 0);
	hungry.ws.food_products = {wheat};
	hungry.ws.food_factors = {1.0};
	for (ogs::City& city : hungry.ws.cities) {
		city.population = 1000000.0;
		city.simulation_population = 1000000.0;
		city.pop.population = 1000000.0;
		city.pop.need = 0.0;  // posicao do phase_reset, nao a do dia anterior
		city.markets[wheat].stock = 0.0;
	}
	seed_cash(hungry, 1000000.0);
	enable_combo(hungry);
	hungry.core.phase_national();
	const double hungry_reserve =
		hungry.ws.r3.day_flow["shipment_food_reserve"];

	// Com estoque acima do alvo de cobertura a cidade nao precisa importar:
	// a reserva cai para a folga declarada.
	ogs::test::PocketWorld fed;
	fed.ws.food_products = {wheat};
	fed.ws.food_factors = {1.0};
	for (ogs::City& city : fed.ws.cities) {
		city.population = 1000000.0;
		city.simulation_population = 1000000.0;
		city.pop.population = 1000000.0;
		city.pop.need = 0.0;
		city.markets[wheat].stock = 8000.0;
	}
	seed_cash(fed, 1000000.0);
	enable_combo(fed);
	fed.core.phase_national();
	const double fed_reserve = fed.ws.r3.day_flow["shipment_food_reserve"];

	// O valor antigo (8) e' exatamente a folga: a reserva tem de passar dele.
	CHECK(hungry_reserve > 8.0);
	CHECK(hungry_reserve >= 2.0);
	CHECK(fed_reserve < hungry_reserve);
	// A necessidade publicada e' a da populacao, nao a de `pop.need` (zero).
	CHECK(hungry.ws.r3.day_flow["food_need_ge"] == Approx(1800.0));
	CHECK(fed.ws.r3.day_flow["food_need_ge"] == 0.0);
}

TEST_CASE("§17.12 leva A: d1 reserva pela necessidade e TWN-like recebe comida") {
	// Cidade que precisa importar TUDO (estoque zero, como TWN/XKX/LCA) num
	// mundo recem-nascido: `pop.need` esta zerado (phase_reset), mas a
	// populacao ja' conhece a necessidade desde o d0.
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};
	ogs::City& twn_like = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];
	twn_like.population = 10000000.0;
	twn_like.simulation_population = 10000000.0;
	twn_like.pop.population = 10000000.0;
	twn_like.pop.need = 0.0;
	twn_like.markets[wheat].stock = 0.0;
	twn_like.markets[wheat].price = world.ws.base_prices[wheat];
	seller.population = 500000.0;
	seller.simulation_population = 500000.0;
	seller.pop.population = 500000.0;
	seller.pop.need = 0.0;
	seller.markets[wheat].stock = 100000.0;
	seller.markets[wheat].price = world.ws.base_prices[wheat];
	twn_like.center = {0.0, 0.0};
	seller.center = {1200.0, 800.0};
	seed_cash(world, 10000000.0);
	enable_combo(world);

	world.core.phase_national();
	const double reserve = world.ws.r3.day_flow["shipment_food_reserve"];
	// Necessidade importavel do d1: 10 M x kNeedPerCapita x cover_days.
	const double importable =
		twn_like.simulation_population * ogs::kNeedPerCapita
		* world.ws.inventory_cover_days;
	CHECK(reserve >= std::ceil(importable / ogs::kPortBaseTons));
	CHECK(reserve > 8.0);  // o valor do bug (so' kFoodPlanSlack)

	// Posicao do `trade_food` no dia: a fase de renda ja' materializou a
	// refeicao (pop.need). O importador recebe embarque de comida no d1.
	for (ogs::City& city : world.ws.cities) {
		city.pop.need = city.simulation_population * ogs::kNeedPerCapita;
	}
	world.core.phase_trade();
	bool shipped = false;
	for (const ogs::Shipment& shipment : world.ws.in_transit) {
		if (shipment.to_city == twn_like.id && shipment.product == wheat
				&& shipment.amount > 0.0) {
			shipped = true;
		}
	}
	CHECK(shipped);
}

TEST_CASE("§17.12 leva A: sem o combo o plano nao existe (OFF intocado)") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	world.ws.cities[0].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].stock = 1000.0;
	add_input_demand(world, 0, timber, 1500.0);
	ogs::City& seller = add_foreign_city(world, "FORA", "BBB");
	seller.markets[timber].stock = 5000.0;
	// Camadas ligadas, combo DESLIGADO: caminho antigo, teto unico.
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.r3.enabled = true;

	world.core.phase_national();
	world.core.phase_world();
	CHECK(world.ws.r3.day_flow.count("shipment_food_reserve") == 0);
	CHECK(world.ws.r3.day_flow.count("layer_demand_world") == 0);
	// A camada mundial continua rodando como antes (sem reserva derivada).
	CHECK(world.ws.r3.day_flow["shipments_world"] >= 1.0);
}
