// ESCALA §17.13/B2 (rework.external.port_budget): teto de embarques derivado
// dos portos.
//
// Garantias com o fixture `pocket_world` e o mesmo caminho do nucleo:
//   a) OFF e' inerte: capacidade 0 no cais nao limita nada e nenhum uso/bloqueio
//      e' escrito (o caminho de hoje permanece byte a byte);
//   b) o lote maritimo e' limitado por min(resto vendedor, resto comprador) --
//      o cais que prende encolhe o lote e publica `port_blocked_t` na nacao;
//   c) conservacao no agregado maritimo: cada embarque consome os DOIS cais
//      (usado_vendedor = usado_comprador = toneladas; soma = 2 x toneladas);
//   d) a reserva de comida e' POR CAIS e e' subtraida ANTES da camada nacional
//      (`resto_p - r_p`): cidade importadora com cais todo reservado nao deixa
//      a industria usar o porto.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <string>
#include <memory>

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

void seed_timber(ogs::test::PocketWorld& world, double seller_stock,
		double buyer_stock) {
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	world.ws.cities[0].markets[timber].stock = seller_stock;
	world.ws.cities[0].markets[timber].price = world.ws.base_prices[timber];
	world.ws.cities[1].markets[timber].stock = buyer_stock;
	world.ws.cities[1].markets[timber].price = world.ws.base_prices[timber];
}

// Duas cidades em massas diferentes: a rota e' maritima e ocupa os dois cais.
void seed_route(ogs::test::PocketWorld& world, double seller_capacity,
		double buyer_capacity) {
	world.ws.cities[0].center = {100.0, 100.0};
	world.ws.cities[1].center = {2100.0, 1100.0};
	world.ws.cities[0].landmass = "LANDS";
	world.ws.cities[1].landmass = "LANDN";
	// O fixture nasce com indice de massa igual; o teste monta a rota a mao,
	// entao zera o indice para `same_landmass_city` comparar o texto.
	world.ws.cities[0].landmass_index = -1;
	world.ws.cities[1].landmass_index = -1;
	world.ws.ports.clear();
	ogs::Port seller_port;
	seller_port.id = "AAA-S";
	seller_port.name = "S";
	seller_port.nation = "AAA";
	seller_port.landmass = "LANDS";
	seller_port.center = {100.0, 100.0};
	seller_port.host_city = "AGRA";
	seller_port.base_capacity_t_per_day = seller_capacity;
	seller_port.capacity_t_per_day = seller_capacity;
	ogs::Port buyer_port;
	buyer_port.id = "AAA-B";
	buyer_port.name = "B";
	buyer_port.nation = "AAA";
	buyer_port.landmass = "LANDN";
	buyer_port.center = {2100.0, 1100.0};
	buyer_port.host_city = "PORTUS";
	buyer_port.base_capacity_t_per_day = buyer_capacity;
	buyer_port.capacity_t_per_day = buyer_capacity;
	world.ws.ports.push_back(seller_port);
	world.ws.ports.push_back(buyer_port);
	// Frota abundante: o teto medido aqui e' o CAIS, nao o veiculo.
	ogs::Fleet fleet;
	fleet.trucks = 100000.0;
	fleet.ships = 100000.0;
	fleet.planes = 0.0;
	fleet.diesel = 1.0e18;
	fleet.jet_fuel = 1.0e18;
	fleet.health[0] = 1.0;
	fleet.health[1] = 1.0;
	fleet.health[2] = 1.0;
	world.ws.fleets["AAA"] = fleet;
}

void enable_national_layer(ogs::test::PocketWorld& world, bool port_budget) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.port_budget = port_budget;
}

}  // namespace

TEST_CASE("B2 port_budget: OFF e inerte mesmo com cais de capacidade zero") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	seed_timber(world, 10000.0, 0.0);
	seed_route(world, 0.0, 0.0);
	enable_national_layer(world, false);

	world.core.phase_national();

	REQUIRE(world.ws.in_transit.size() == 1);
	CHECK(world.ws.in_transit[0].amount > 0.0);
	// OFF: nenhuma escrita nova no porto nem bloqueio publicado.
	CHECK(world.ws.ports[0].used_today_t == Approx(0.0));
	CHECK(world.ws.ports[1].used_today_t == Approx(0.0));
	CHECK(world.core.port_blocked_by_nation().empty());
	CHECK(world.core.port_food_reserve_today_t() == Approx(0.0));
}

TEST_CASE("B2 port_budget: lote limitado pelos DOIS cais e conservado") {
	// O vendedor e' o gargalo: capacidade 6 t/dia no cais de origem.
	ogs::test::PocketWorld seller_bound;
	seed_cash(seller_bound, 1000000.0);
	seed_timber(seller_bound, 10000.0, 0.0);
	seed_route(seller_bound, 6.0, 9.0);
	seller_bound.ws.food_products.clear();
	seller_bound.ws.food_factors.clear();
	enable_national_layer(seller_bound, true);

	seller_bound.core.phase_national();

	REQUIRE(seller_bound.ws.in_transit.size() == 1);
	const double seller_amount = seller_bound.ws.in_transit[0].amount;
	CHECK(seller_amount == Approx(6.0).epsilon(1e-9));
	CHECK(seller_bound.ws.ports[0].used_today_t
		== Approx(seller_amount).epsilon(1e-9));
	CHECK(seller_bound.ws.ports[1].used_today_t
		== Approx(seller_amount).epsilon(1e-9));
	const auto blocked = seller_bound.core.port_blocked_by_nation();
	REQUIRE(blocked.find("AAA") != blocked.end());
	CHECK(blocked.at("AAA") > 0.0);

	// O comprador e' o gargalo: capacidade 4 t/dia no cais de destino.
	ogs::test::PocketWorld buyer_bound;
	seed_cash(buyer_bound, 1000000.0);
	seed_timber(buyer_bound, 10000.0, 0.0);
	seed_route(buyer_bound, 9.0, 4.0);
	buyer_bound.ws.food_products.clear();
	buyer_bound.ws.food_factors.clear();
	enable_national_layer(buyer_bound, true);

	buyer_bound.core.phase_national();

	REQUIRE(buyer_bound.ws.in_transit.size() == 1);
	const double buyer_amount = buyer_bound.ws.in_transit[0].amount;
	CHECK(buyer_amount == Approx(4.0).epsilon(1e-9));
	CHECK(buyer_bound.ws.ports[0].used_today_t
		== Approx(buyer_amount).epsilon(1e-9));
	CHECK(buyer_bound.ws.ports[1].used_today_t
		== Approx(buyer_amount).epsilon(1e-9));
}

// C-INPUT-PORT-RESERVE (§17.15): com `day0_goods` ON a reserva de comida do
// cais e' SO a necessidade importavel (F_b); a sobra exportavel (F_s) deixa de
// ocupar o porto. OFF mantem `import_ge + sellable_ge` por expressao.
TEST_CASE("C-INPUT-PORT-RESERVE: day0_goods reserva so o importavel") {
	auto build = [](bool day0_goods, double& need0, double& need1) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		seed_timber(*world, 10000.0, 0.0);
		const int wheat = world->product("wheat");
		REQUIRE(wheat >= 0);
		world->ws.food_products = {wheat};
		world->ws.food_factors = {1.0};
		world->ws.inventory_cover_days = 1.0;
		need0 = world->ws.cities[0].simulation_population * ogs::kNeedPerCapita;
		need1 = world->ws.cities[1].simulation_population * ogs::kNeedPerCapita;
		REQUIRE(need0 > 0.0);
		REQUIRE(need1 > 0.0);
		// Cidade 0 tem SOBRA exportavel (10 dias de necessidade); cidade 1 tem
		// exatamente a necessidade do dia (F_b = need, F_s = 0).
		world->ws.cities[0].markets[wheat].stock = need0 * 10.0;
		world->ws.cities[1].markets[wheat].stock = need1;
		seed_route(*world, 1.0e6, 1.0e6);
		enable_national_layer(*world, true);
		world->ws.day0_goods = day0_goods;
		world->core.phase_national();
		return world;
	};
	double off_need0 = 0.0;
	double off_need1 = 0.0;
	auto off = build(false, off_need0, off_need1);
	// OFF: F_b(0)=0, F_s(0)=8 x need0; F_b(1)=need1, F_s(1)=0.
	CHECK(off->core.port_food_reserve_today_t()
		== Approx(8.0 * off_need0 + off_need1).epsilon(1e-6));
	double on_need0 = 0.0;
	double on_need1 = 0.0;
	auto on = build(true, on_need0, on_need1);
	// ON: so a necessidade importavel (a sobra da cidade 0 nao e' reservada).
	CHECK(on->core.port_food_reserve_today_t()
		== Approx(on_need1).epsilon(1e-6));
	CHECK(on_need0 == Approx(off_need0).epsilon(1e-9));
	CHECK(on_need1 == Approx(off_need1).epsilon(1e-9));
}


TEST_CASE("B2 port_budget: reserva de comida por cais fica antes da industria") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	seed_timber(world, 10000.0, 0.0);
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	// O fixture nao carrega a cesta alimentar; o teste declara o trigo como
	// comida (caloria 1, a mesma do dado) para medir a reserva por cais.
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};
	world.ws.inventory_cover_days = 1.0;
	// PORTUS e' a importadora: sem estoque, a necessidade do dia vira F_b.
	const double buyer_need = world.ws.cities[1].simulation_population
		* ogs::kNeedPerCapita;
	REQUIRE(buyer_need > 0.0);
	world.ws.cities[1].markets[wheat].stock = 0.0;
	// AGRA exportadora com estoque EXATAMENTE igual a propria necessidade:
	// F_s = 0, entao a reserva do cais dela e' zero.
	const double seller_need = world.ws.cities[0].simulation_population
		* ogs::kNeedPerCapita;
	world.ws.cities[0].markets[wheat].stock = seller_need;
	// O cais do comprador tem capacidade EXATAMENTE igual a reserva: sobra 0
	// para a camada nacional, mesmo com demanda industrial de sobra.
	seed_route(world, 1.0e6, buyer_need);
	enable_national_layer(world, true);

	world.core.phase_national();

	// As DUAS cidades tem necessidade de um dia (F_b = need, F_s = 0): a
	// reserva total e' a soma dos dois cais; o cais do comprador fica com
	// capacidade == reserva, logo sobra zero para a industria.
	CHECK(world.core.port_food_reserve_today_t()
		== Approx(seller_need + buyer_need).epsilon(1e-6));
	CHECK(world.ws.in_transit.empty());
	CHECK(world.ws.ports[1].used_today_t == Approx(0.0));
	const auto blocked = world.core.port_blocked_by_nation();
	REQUIRE(blocked.find("AAA") != blocked.end());
	CHECK(blocked.at("AAA") > 0.0);
}
