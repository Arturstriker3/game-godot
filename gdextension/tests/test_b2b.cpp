// ESCALA §19.13 (rework.external.b2b_v1) — canal de FLUXO comprador-grande
// -> produtor (C-B2B-CHANNEL v1).
//
// Garantias com o fixture `pocket_world` e o caminho real do nucleo:
//   a) o contrato casa o FLUXO diario do comprador (sem o proxy por habitante
//      que limita o spot), nacional primeiro e mundial so' no residuo;
//   b) o produtor sem `sold_prev` recebe o termo de fluxo no alvo (OFF 0 /
//      ON > 0), com o teto do deposito;
//   c) o cais da leva B2 limita o lote do contrato e o bloqueio e' MEDIDO
//      (`b2b_blocked_port_t`), nunca importado por baixo;
//   d) o fallback de importacao com premio vira o residual medido
//      (`b2b_import_residual_t` = `power_fuel_import_t`);
//   e) OFF e' inerte: nenhuma fase/campo novo, sem bloco `b2b` no save.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' o mundo de bolso e a
// demanda vem do proprio `city_input_demand` (receita/capacidade declarada).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/efficiency.h"
#include "sim/blocks/power/power.h"
#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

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

void seed_contract(ogs::test::PocketWorld& world) {
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.b2b_v1 = true;
}

// Zera o pool municipal de todas as cidades (sub-saldos e governo).
void zero_city_cash(ogs::test::PocketWorld& world) {
	for (ogs::City& city : world.ws.cities) {
		city.private_cash = ogs::port_to_money(0.0);
		city.firm_sub = ogs::port_to_money(0.0);
		city.service_sub = ogs::port_to_money(0.0);
		city.firm_cash = ogs::port_to_money(0.0);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
}

ogs::Group* find_group(ogs::test::PocketWorld& world,
		const std::string& id) {
	for (ogs::Group& group : world.ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

// Soma o que esta' em transito para (cidade, produto). O contrato pode dividir
// o lote em mais de um embarque (vendedores diferentes), entao o teste soma.
double transit_amount(const ogs::test::PocketWorld& world,
		const std::string& to_city, int product) {
	double total = 0.0;
	for (const ogs::Shipment& shipment : world.ws.in_transit) {
		if (shipment.to_city == to_city && shipment.product == product) {
			total += shipment.amount;
		}
	}
	return total;
}

double transit_amount(const ogs::test::PocketWorld& world,
		const std::string& to_city, int product, const std::string& nation) {
	double total = 0.0;
	for (const ogs::Shipment& shipment : world.ws.in_transit) {
		if (shipment.to_city == to_city && shipment.product == product
				&& shipment.fleet_nation == nation) {
			total += shipment.amount;
		}
	}
	return total;
}

// Terceira cidade de OUTRA nacao (BBB), mesma massa de terra. Serve de
// comprador (com demanda propria) ou de vendedor (so' estoque/preco).
std::size_t add_foreign_city(ogs::test::PocketWorld& world,
		const std::string& id, const std::string& nation,
		double stock_product, int product, double price) {
	ogs::City foreign;
	foreign.id = id;
	foreign.name = id;
	foreign.nation = nation;
	foreign.home_nation = nation;
	foreign.landmass = "L1";
	foreign.center = {100.0, 100.0};
	foreign.population = 500000.0;
	foreign.simulation_population = 500000.0;
	foreign.pop.population = 500000.0;
	for (int p = 0; p < world.ws.products; ++p) {
		foreign.markets[p].price = world.ws.base_prices[p];
	}
	world.ws.cities.push_back(std::move(foreign));
	world.core.rebuild_indexes(true);
	const std::size_t index = world.ws.cities.size() - 1;
	world.ws.cities[index].markets[product].stock = stock_product;
	world.ws.cities[index].markets[product].price = price;
	return index;
}

// Cidade BBB com uma refinaria que consome `oil` (receita do fixture).
std::size_t add_foreign_oil_buyer(ogs::test::PocketWorld& world) {
	const std::size_t index = add_foreign_city(world, "FORA", "BBB",
		0.0, world.product("timber"), 0.0);
	ogs::Building refinery;
	refinery.id = "FORA_REFINERY";
	refinery.city = "FORA";
	refinery.owner = "private";
	refinery.output_product = world.product("gasoline");
	refinery.recipe = world.recipe("gasoline_a");
	refinery.capacity = 10.0;
	refinery.output_scale = 1.0;
	refinery.input_product = -1;
	ogs::eff::mature(refinery, false);
	refinery.jobs = refinery.capacity * 1.0;
	refinery.workers = refinery.jobs;
	world.ws.buildings.push_back(refinery);
	world.core.rebuild_indexes(true);
	return index;
}

void add_oil_well(ogs::test::PocketWorld& world, int oil) {
	ogs::Building well;
	well.id = "AGRA_OIL";
	well.city = "AGRA";
	well.owner = "private";
	well.output_product = oil;
	well.recipe = -1;
	well.input_product = -1;
	well.capacity = 100.0;
	well.output_scale = 1.0;
	ogs::eff::mature(well, false);
	well.jobs = 0.0;
	well.workers = 0.0;
	world.ws.buildings.push_back(well);
	world.core.rebuild_indexes(true);
}

// Duas cidades em massas diferentes: rota maritima (ocupa os dois cais).
void seed_route(ogs::test::PocketWorld& world, double seller_capacity,
		double buyer_capacity) {
	world.ws.cities[0].center = {100.0, 100.0};
	world.ws.cities[1].center = {2100.0, 1100.0};
	world.ws.cities[0].landmass = "LANDS";
	world.ws.cities[1].landmass = "LANDN";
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

// O fixture nao tem `gas`: o combustivel e' resolvido pelo ID do bem; o teste
// renomeia o bem de indice 4 ("oil") como em test_power_fuel.
int gas_product(ogs::test::PocketWorld& world) {
	const int gas = world.product("oil");
	REQUIRE(gas >= 0);
	world.ws.product_names[static_cast<std::size_t>(gas)] = "gas";
	world.ws.product_lookup.erase("oil");
	world.ws.product_lookup["gas"] = gas;
	world.ws.cities[0].markets[gas].price = 10.0;
	return gas;
}

ogs::PowerPlant make_gas_plant(double generated_mwh) {
	ogs::PowerPlant plant;
	plant.id = "GAS-TEST";
	plant.city_index = 1;  // PORTUS (compradora)
	plant.fuel = ogs::POWER_GAS;
	plant.mw = 1000.0;
	plant.owner_nation = "AAA";
	plant.capex = 0.0;
	plant.opex_per_mwh = 0.0;
	plant.jobs = 0.0;
	plant.wage = 0.0;
	plant.generated_mwh = generated_mwh;
	plant.initial = true;
	return plant;
}

// Demanda do comprador de PORTUS por `timber` (serraria do fixture).
double portus_timber_flow(ogs::test::PocketWorld& world, int timber) {
	const std::size_t products =
		static_cast<std::size_t>(world.ws.products);
	const std::vector<double> demand =
		world.core.city_input_demand_for_diag();
	REQUIRE(demand.size() == world.ws.cities.size() * products);
	return demand[1 * products + static_cast<std::size_t>(timber)];
}

// Roda SO' o contrato B2B da camada nacional (sem o spot que vem depois no
// `phase_national`) para isolar a identidade/ordem do pagador do ator. As
// entradas sao as mesmas que a fase monta num dia novo: demanda de insumo,
// transito vazio, sem cais (mesma massa de terra).
void run_national_contract_only(ogs::test::PocketWorld& world) {
	const std::size_t products =
		static_cast<std::size_t>(world.ws.products);
	const std::size_t city_count = world.ws.cities.size();
	const std::vector<double> demand =
		world.core.city_input_demand_for_diag();
	REQUIRE(demand.size() == city_count * products);
	std::vector<double> in_transit(city_count * products, 0.0);
	std::vector<int> city_port(city_count, -1);
	std::vector<double> city_to_port_dist(city_count, 0.0);
	std::size_t shipments = 0;
	world.core.trade_b2b_contracts(false, 1000000, shipments, demand,
		in_transit, city_port, city_to_port_dist);
}

}  // namespace

TEST_CASE("B2B: contrato casa o fluxo sem o proxy por habitante") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 1.0);  // o proxy (1 t/dia) e' menor que o fluxo

	// Comprador com 2 dias de estoque: gap = 1 dia de fluxo; o proxy por
	// habitante (1 t/dia) cortaria o spot, o contrato nao.
	world.ws.cities[1].simulation_population = 1000.0;
	world.ws.cities[1].pop.population = 1000.0;
	world.ws.cities[1].markets[timber].stock = 2.0 * flow;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	seed_contract(world);

	world.core.phase_national();

	const double shipped = transit_amount(world, "PORTUS", timber);
	CHECK(shipped == Approx(flow).epsilon(1e-9));
	CHECK(world.core.b2b_demand_today()[static_cast<std::size_t>(timber)]
		== Approx(flow));
	CHECK(world.core.b2b_posted_today()[static_cast<std::size_t>(timber)]
		== Approx(flow));
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks, mas NESTE
		// caminho fecha no epsilon estrito (medido: passa em 1e-9). Nao
		// afrouxar sem nova medicao (ver os casos de pagador com caixa).
		== Approx(flow).epsilon(1e-9));
	CHECK(world.core.b2b_matched_world_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	// O vendedor perdeu o que embarcou; o comprador recebe no dia seguinte.
	CHECK(world.ws.cities[0].markets[timber].stock
		== Approx(100.0 - flow));
	CHECK(world.ws.cities[1].markets[timber].stock
		== Approx(2.0 * flow));
	// Sem dupla compra: estoque + transito = alvo de cobertura (3 dias).
	CHECK(world.ws.cities[1].markets[timber].stock + shipped
		== Approx(3.0 * flow).epsilon(1e-9));
}

TEST_CASE("B2B: prioridade nacional antes do vendedor externo mais barato") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 0.0);

	world.ws.cities[1].simulation_population = 1000.0;
	world.ws.cities[1].pop.population = 1000.0;
	world.ws.cities[1].markets[timber].stock = 2.0 * flow;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	// Vendedor nacional caro; externo barato e com estoque de sobra.
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	add_foreign_city(world, "FORA", "BBB", 1000.0, timber, 1.0);
	seed_cash(world, 1000000.0);
	seed_contract(world);

	world.core.phase_national();
	world.core.phase_world();

	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks, mas NESTE
		// caminho fecha no epsilon estrito (medido: passa em 1e-9). Nao
		// afrouxar sem nova medicao (ver os casos de pagador com caixa).
		== Approx(flow).epsilon(1e-9));
	// O contrato e' residual: o nacional cobriu o dia inteiro.
	CHECK(world.core.b2b_matched_world_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	const double national = transit_amount(world, "PORTUS", timber, "AAA");
	const double foreign = transit_amount(world, "PORTUS", timber, "BBB");
	CHECK(national == Approx(flow).epsilon(1e-9));
	CHECK(foreign == Approx(0.0));
	CHECK(world.ws.cities[0].markets[timber].stock
		== Approx(100.0 - flow));
}

TEST_CASE("B2B: o cais limita o lote e o bloqueio e' medido") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);

	world.ws.cities[1].markets[timber].stock = 2.0 * flow;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	// Cais de 2 t/dia nas duas pontas; sem cesta alimentar nao ha' reserva.
	seed_route(world, 2.0, 2.0);
	world.ws.food_products.clear();
	world.ws.food_factors.clear();
	seed_contract(world);
	world.ws.external_rework.port_budget = true;

	world.core.phase_national();

	const double shipped = transit_amount(world, "PORTUS", timber);
	CHECK(shipped == Approx(2.0).epsilon(1e-9));
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] == Approx(2.0).epsilon(1e-9));
	CHECK(world.core.b2b_blocked_port_today()[
		static_cast<std::size_t>(timber)]
		== Approx(flow - 2.0).epsilon(1e-9));
	// O spot nao fura o cais ja' consumido pelo contrato.
	CHECK(world.ws.ports[0].used_today_t == Approx(2.0).epsilon(1e-9));
	CHECK(world.ws.ports[1].used_today_t == Approx(2.0).epsilon(1e-9));
	CHECK(world.ws.in_transit.size() == 1);
}

// REGRESSAO (reserva de giro): o ator adianta o lote CHEIO e o D5 devolve o
// que a liquidacao nao consumiu no mesmo dia. A nota da reserva tem de ser o
// LIQUIDO do lote (a demanda pedida ao grupo, UMA vez, menos o estorno) e
// nunca o preparo bruto - que inflava a reserva ~77x e zerava o
// `spendable_cash` (portao de reabertura de minas fechado no gate 90 d).
TEST_CASE("B2B: nota da reserva conta o lote uma vez e desconta o estorno") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	// Cais de 2 t/dia nas duas pontas: o settle consome 2 t e o estorno
	// devolve o resto do lote no MESMO dia (mesmo desenho da camada mundial).
	seed_route(world, 2.0, 2.0);
	world.ws.food_products.clear();
	world.ws.food_factors.clear();
	seed_contract(world);
	world.ws.external_rework.port_budget = true;
	// N "tentativas" de compra no MESMO lote: N predios do MESMO grupo na
	// mesma celula. A demanda pedida a ele e' uma so'.
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	REQUIRE(sawmill->owner == "national:AAA_WOOD");
	const int extra_buildings = 3;
	for (int extra = 1; extra <= extra_buildings; ++extra) {
		ogs::Building clone = *sawmill;
		clone.id = "PORTUS_SAWMILL_" + std::to_string(extra);
		world.ws.buildings.push_back(clone);
	}
	world.core.rebuild_indexes(true);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(1000000.0);  // paga o lote cheio -> estorno grande
	const double cash_before = ogs::port_to_double(owner->cash);

	world.core.phase_national();

	// O cais limitou o lote: houve bloqueio fisico e estorno do preparo.
	const double blocked_port = world.core.b2b_blocked_port_today()[
		static_cast<std::size_t>(timber)];
	REQUIRE(blocked_port > 0.0);
	// O que a liquidacao consumiu de fato (= valor casado do contrato).
	const double net = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	REQUIRE(net > 0.0);
	// Nota do dia = liquido consumido (uma vez por grupo x lote). Com o
	// preparo BRUTO (bug do 77x) esta nota seria ~flow/2 vezes maior e as
	// N copias do predio a multiplicariam de novo sem o dedupe.
	CHECK(owner->b2b_spend_today == Approx(net).epsilon(1e-6));
	// O estorno devolveu o resto do preparo ao MESMO caixa no mesmo dia:
	// o caixa do grupo cai so' pelo liquido, nunca pelo bruto.
	CHECK(ogs::port_to_double(owner->cash) == Approx(cash_before - net).epsilon(1e-6));
}

TEST_CASE("B2B: importacao com premio publicada como residual medido") {
	ogs::test::PocketWorld world;
	const int gas = gas_product(world);
	seed_cash(world, 1000000.0);
	world.ws.power_fuel = true;
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	world.ws.cities[1].markets[gas].stock = 0.0;
	world.ws.cities[1].markets[gas].price = 10.0;
	world.ws.power_plants.push_back(make_gas_plant(13200.0));
	seed_contract(world);

	const double tons = 13200.0
		* ogs::power_fuel_rate_t_per_mwh(world.ws.power_params,
			ogs::POWER_GAS, true);
	world.core.post_power_fuel_demand();
	// Sem produtor com estoque, o contrato nao casa; a usina importa o dia.
	world.ws.cities[0].markets[gas].stock = 0.0;
	world.ws.cities[0].markets[gas].price = 10.0;
	world.core.phase_national();
	world.core.phase_power_settle();

	CHECK(world.ws.power_fuel_import_t[ogs::POWER_GAS]
		== Approx(tons).epsilon(1e-6));
	CHECK(world.core.b2b_import_residual_today()[
		static_cast<std::size_t>(gas)] == Approx(tons).epsilon(1e-6));
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(gas)] == Approx(0.0));
}

TEST_CASE("B2B: produtor sem sold_prev e' 0 OFF e > 0 ON") {
	auto build = [](bool on) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		const int oil = world->product("oil");
		REQUIRE(oil >= 0);
		add_foreign_oil_buyer(*world);
		add_oil_well(*world, oil);
		world->ws.day0_goods = true;
		world->ws.external_rework.national_layer = true;
		world->ws.external_rework.world_trade = true;
		world->ws.external_rework.b2b_v1 = on;
		// A cidade AGRA precisa da aptidao/terra para a extracao declarada.
		world->ws.cities[0].suitability[oil] = 1.0;
		world->ws.cities[0].land_capacity[oil] = 0.0;
		world->ws.cities[0].markets[oil].stock = 0.0;
		world->ws.cities[0].markets[oil].price =
			world->ws.base_prices[oil];
		seed_cash(*world, 1000000.0);
		world->core.phase_production();
		return world;
	};
	auto off = build(false);
	auto on = build(true);
	const int oil = off->product("oil");
	REQUIRE(oil >= 0);
	CHECK(off->ws.cities[0].markets[oil].stock == Approx(0.0));
	CHECK(on->ws.cities[0].markets[oil].stock > 0.0);
}

TEST_CASE("B2B: blocked_cash mede o shortfall unico por comprador") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	// Comprador sem estoque (room = fluxo) e SEM caixa; dois vendedores no
	// mesmo pais. O contador antigo somava `flow` uma vez por vendedor.
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	const std::size_t second = add_foreign_city(world, "AGRA2", "AAA",
		100.0, timber, world.ws.base_prices[timber]);
	world.ws.cities[second].landmass = world.ws.cities[0].landmass;
	world.ws.cities[second].center = world.ws.cities[0].center;
	// Zera o caixa de TODAS as cidades (o pool unificado usa os sub-saldos) e
	// tambem o caixa dos DONOS: o pagador por ator (D1) procura primeiro o
	// caixa da serraria/fabrica da celula; sem isso o caso nao seria "sem
	// caixa" e o ator (grupo AAA_WOOD) pagaria o lote.
	for (ogs::City& city : world.ws.cities) {
		city.private_cash = ogs::port_to_money(0.0);
		city.firm_sub = ogs::port_to_money(0.0);
		city.service_sub = ogs::port_to_money(0.0);
		city.firm_cash = ogs::port_to_money(0.0);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
	}
	seed_contract(world);

	world.core.phase_national();

	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	// Unico por comprador/dia: o fluxo inteiro, nao 2x o fluxo.
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)]
		== Approx(flow).epsilon(1e-6));
	// Valor do shortfall no preco ofertado (CIF); so' precisa ser > 0.
	CHECK(world.core.b2b_blocked_cash_value_today()[
		static_cast<std::size_t>(timber)] > 0.0);
}

TEST_CASE("B2B: ator com caixa paga o lote e blocked_cash e' zero") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	// Comprador sem estoque (room = fluxo); vendedor com estoque; pool
	// municipal ZERADO: so' o caixa do dono da serraria (AAA_WOOD) pode pagar.
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(1000000.0);
	const double owner_before = ogs::port_to_double(owner->cash);
	seed_contract(world);
	const double money_before = world.core.money_total();

	world.core.phase_national();

	// O lote fecha pelo caixa do ator; nada sobra para `blocked_cash`.
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks. Medido
		// neste cenario: 9,09090667 t para fluxo 9,09090909 t (delta
		// relativo 2,4e-7). 1e-7 reprova; 1e-6 e' o menor decimal estavel.
		== Approx(flow).epsilon(1e-6));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0).epsilon(1e-9));
	// O debito do dono e' exatamente o valor pago (sem pagador duplo).
	CHECK(owner_before - ogs::port_to_double(owner->cash)
		== Approx(world.core.b2b_matched_value_today()[
			static_cast<std::size_t>(timber)]).epsilon(1e-6));
	// Soma-zero: o credito do vendedor (bens + frete) fecha o debito.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: ator sem caixa cai no pool municipal e mede o shortfall") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
	}
	seed_contract(world);

	world.core.phase_national();

	// Fallback explicito: sem caixa do ator nem do pool, blocked_cash mede o
	// fluxo inteiro (o mesmo numero publico do --r5-diag).
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(flow).epsilon(1e-6));
	const ogs::City& buyer = world.ws.cities[1];
	CHECK(ogs::port_to_double(buyer.firm_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(buyer.government_budget) == Approx(0.0));
	for (const ogs::Group& group : world.ws.groups) {
		CHECK(ogs::port_to_double(group.cash) == Approx(0.0));
	}
}

TEST_CASE("B2B: adiantamento parcial do ator nao debita duas vezes") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	// Dois vendedores no mesmo pais tentam consumir o MESMO caixa do ator.
	const std::size_t second = add_foreign_city(world, "AGRA2", "AAA",
		100.0, timber, world.ws.base_prices[timber]);
	world.ws.cities[second].landmass = world.ws.cities[0].landmass;
	world.ws.cities[second].center = world.ws.cities[0].center;
	zero_city_cash(world);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(50.0);  // cobre so' parte de um lote
	seed_contract(world);
	const double money_before = world.core.money_total();

	world.core.phase_national();

	// O caixa do dono e' debitado UMA vez e nunca fica negativo.
	CHECK(ogs::port_to_double(owner->cash) == Approx(0.0).epsilon(1e-9));
	CHECK(world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)] == Approx(50.0).epsilon(1e-6));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] > 0.0);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: consumidor com grupo dono paga do caixa do grupo") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	// R6 (identidade): o `owner` e' estatal, mas o JV declara o grupo dono em
	// `partner_group`. O debito tem de sair do caixa do GRUPO, nunca do
	// tesouro municipal.
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->owner = "state";
	sawmill->partner_group = "AAA_WOOD";
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(1000000.0);
	world.ws.cities[1].government_budget = ogs::port_to_money(1000.0);
	const double owner_before = ogs::port_to_double(owner->cash);
	const long long gov_ticks_before =
		world.ws.cities[1].government_budget.ticks;
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	// O caixa do grupo paga o lote cheio; nada sobra para `blocked_cash`.
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks. Medido
		// neste cenario: 9,09090667 t para fluxo 9,09090909 t (delta
		// relativo 2,4e-7). 1e-7 reprova; 1e-6 e' o menor decimal estavel.
		== Approx(flow).epsilon(1e-6));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0).epsilon(1e-9));
	// Debito exato do grupo; o tesouro municipal fica intocado.
	const double paid = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	CHECK(paid > 0.0);
	CHECK(owner_before - ogs::port_to_double(owner->cash) == Approx(paid).epsilon(1e-6));
	// D-139 (leva 2): o contador municipal e' `Money` - exato em ticks (o
	// print em unidades escondia 1 tick pagos pelo arredondamento das pernas).
	CHECK(world.ws.cities[1].government_budget.ticks == gov_ticks_before);
	// O valor entrou no pool (`firm_receive`) e o settle o debita: soma-zero.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: comprador state paga do tesouro sem dupla contagem") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	// Estatal GENUINO: sem grupo dono. O tesouro municipal paga, e o settle
	// nao pode debitar o mesmo valor outra vez.
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->owner = "state";
	sawmill->partner_group.clear();
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
	}
	world.ws.cities[1].government_budget = ogs::port_to_money(1000000.0);
	const double gov_before = ogs::port_to_double(world.ws.cities[1].government_budget);
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks. Medido
		// neste cenario: 9,09091000 t para fluxo 9,09090909 t (delta
		// relativo 9,0e-8). 1e-8 reprova; 1e-7 e' o menor decimal estavel.
		== Approx(flow).epsilon(1e-7));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0).epsilon(1e-9));
	const double paid = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	REQUIRE(paid > 0.0);
	// Debito do tesouro == valor pago (uma vez, nao 2x).
	CHECK(gov_before - ogs::port_to_double(world.ws.cities[1].government_budget) == Approx(paid).epsilon(1e-6));
	// Soma-zero: tesouro -> pool -> vendedor.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: tesouro parcial nao paga o lote duas vezes") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	// Estatal sem grupo com tesouro PARCIAL (X < valor do lote): o ator paga
	// X e o settle so' pode consumir esse credito (FirmOnly POR LOTE). O
	// tesouro nunca e' debitado uma segunda vez pelo mesmo lote.
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->owner = "state";
	sawmill->partner_group.clear();
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
	}
	const double treasury = 100.0;
	world.ws.cities[1].government_budget = ogs::port_to_money(treasury);
	const double gov_before = ogs::port_to_double(world.ws.cities[1].government_budget);
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	const double paid = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	REQUIRE(paid > 0.0);
	// O lote fica capado pelo caixa; o residuo e' publicado, nao pago.
	CHECK(paid == Approx(treasury).epsilon(1e-6));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] > 0.0);
	// Debito do tesouro == pago (uma vez), nunca 2x; sem negativo.
	CHECK(gov_before - ogs::port_to_double(world.ws.cities[1].government_budget) == Approx(paid).epsilon(1e-6));
	CHECK(ogs::port_to_double(world.ws.cities[1].government_budget) >= -1e-9);
	for (const ogs::Group& group : world.ws.groups) {
		CHECK(ogs::port_to_double(group.cash) == Approx(0.0).epsilon(1e-12));
	}
	// Soma-zero: tesouro -> pool -> vendedor (nada preso no pool).
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: grupo sem caixa cai no pool e mede o shortfall") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	// Grupo dono sem caixa; o pool municipal tem SO' 1 unidade: cobre parte
	// do lote e o resto fica em `blocked_cash`. Nem o grupo nem o pool sao
	// cobrados duas vezes (nada fica negativo).
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::Money{};
	world.ws.cities[1].private_cash = ogs::port_to_money(1.0);
	world.ws.cities[1].firm_sub = ogs::port_to_money(1.0);
	world.ws.cities[1].firm_cash = ogs::port_to_money(1.0);
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	const double matched = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	CHECK(matched > 0.0);
	CHECK(matched <= 1.0 + 1e-6);
	CHECK(matched < flow * world.ws.base_prices[timber]);
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] > 0.0);
	CHECK(ogs::port_to_double(owner->cash) == Approx(0.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(world.ws.cities[1].firm_sub) >= -1e-9);
	CHECK(ogs::port_to_double(world.ws.cities[1].private_cash) >= -1e-9);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("B2B: alvo do produtor usa o casado do dia anterior") {
	auto build = [](bool limited) {
		auto world = std::make_unique<ogs::test::PocketWorld>();
		seed_cash(*world, 1000000.0);
		const int oil = world->product("oil");
		REQUIRE(oil >= 0);
		add_foreign_oil_buyer(*world);
		add_oil_well(*world, oil);
		world->ws.day0_goods = true;
		world->ws.external_rework.national_layer = true;
		world->ws.external_rework.world_trade = true;
		world->ws.external_rework.b2b_v1 = true;
		world->ws.cities[0].suitability[oil] = 1.0;
		world->ws.cities[0].land_capacity[oil] = 0.0;
		world->ws.cities[0].markets[oil].stock = 0.0;
		world->ws.cities[0].markets[oil].price =
			world->ws.base_prices[oil];
		seed_cash(*world, 1000000.0);
		// Retrato manual do dia anterior: posted alto e casado quase zero.
		const std::size_t n =
			static_cast<std::size_t>(world->ws.products);
		world->ws.b2b_posted_t.assign(n, 0.0);
		world->ws.b2b_matched_national_t.assign(n, 0.0);
		world->ws.b2b_matched_world_t.assign(n, 0.0);
		if (limited) {
			world->ws.b2b_posted_t[static_cast<std::size_t>(oil)] =
				1000.0;
			world->ws.b2b_matched_national_t[
				static_cast<std::size_t>(oil)] = 1.0;
		}
		world->core.reset_b2b_counters_if_new_day();
		world->core.phase_production();
		return world;
	};
	auto full = build(false);
	auto limited = build(true);
	const int oil = full->product("oil");
	REQUIRE(oil >= 0);
	const double full_stock =
		full->ws.cities[0].markets[static_cast<std::size_t>(oil)].stock;
	const double limited_stock =
		limited->ws.cities[0].markets[static_cast<std::size_t>(oil)].stock;
	CHECK(full_stock > 0.0);
	CHECK(limited_stock < full_stock);
}

TEST_CASE("B2B: OFF e' inerte e nao grava bloco no save") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 1.0);

	world.ws.cities[1].simulation_population = 1000.0;
	world.ws.cities[1].pop.population = 1000.0;
	world.ws.cities[1].markets[timber].stock = 2.0 * flow;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.b2b_v1 = false;

	const ogs::save::Value before =
		ogs::save::to_value(world.ws, world.core);
	REQUIRE_FALSE(before.has("b2b"));
	const std::uint64_t digest_before =
		ogs::test::digest(world.ws, world.core);

	world.core.phase_national();
	world.core.phase_world();

	// Nenhum contador novo; a camada continua com o proxy do spot (1 t/dia).
	CHECK(world.core.b2b_posted_today().empty());
	CHECK(world.core.b2b_matched_national_today().empty());
	CHECK(world.core.b2b_matched_world_today().empty());
	const ogs::save::Value after =
		ogs::save::to_value(world.ws, world.core);
	CHECK_FALSE(after.has("b2b"));
	CHECK(transit_amount(world, "PORTUS", timber)
		== Approx(1.0).epsilon(1e-9));
	CHECK(ogs::test::digest(world.ws, world.core) != digest_before);

	// A flag so' vale como composicao: sem `national_layer`/`world_trade` o
	// nucleo tambem a trata como desligada (mesmo se ligada a mao).
	ogs::test::PocketWorld partial;
	seed_cash(partial, 1000000.0);
	partial.ws.external_rework.b2b_v1 = true;
	partial.ws.external_rework.national_layer = true;
	partial.ws.external_rework.world_trade = false;
	partial.ws.cities[0].markets[timber].stock = 100.0;
	partial.ws.cities[0].markets[timber].price =
		partial.ws.base_prices[timber];
	partial.core.phase_national();
	CHECK(partial.core.b2b_posted_today().empty());
}

// EXPERIMENTO (diagnostico): a reserva efetiva e' capada a
// kGroupReserveCashCapFrac x caixa liquido, na fonte unica (`spendable_cash`).
TEST_CASE("B2B: cap da reserva efetiva limita o desconto do spendable") {
	ogs::Group high;
	high.ws_link = nullptr;  // caminho caixa puro
	// Caixa 100 e reserva calculada 500 (media 250 x k=2): a reserva efetiva
	// cai para 0,5 x 100 = 50 e o spendable nao zera.
	high.cash = ogs::port_to_money(100.0);
	high.b2b_spend_note(250.0, 0);
	high.b2b_spend_advance_day(1);
	REQUIRE(high.working_capital_reserve() == Approx(500.0).epsilon(1e-9));
	CHECK(high.spendable_cash() == Approx(50.0).epsilon(1e-9));

	// Caixa 100 e reserva calculada 20 (media 10 x k=2): abaixo do cap, o
	// desconto continua sendo a reserva cheia.
	ogs::Group low;
	low.ws_link = nullptr;
	low.cash = ogs::port_to_money(100.0);
	low.b2b_spend_note(10.0, 0);
	low.b2b_spend_advance_day(1);
	REQUIRE(low.working_capital_reserve() == Approx(20.0).epsilon(1e-9));
	CHECK(low.spendable_cash() == Approx(80.0).epsilon(1e-9));
}

TEST_CASE("B2B: reserva de capital de giro trava dividendo e paga no dia seguinte") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(1000000.0);
	seed_contract(world);

	// Dia 0: compra B2B REAL. O ator paga o lote inteiro (pool zerado) e o
	// valor pago vira a amostra diaria da media movel.
	world.ws.day = 0;
	world.core.phase_national();
	const double paid_day0 = 1000000.0 - ogs::port_to_double(owner->cash);
	REQUIRE(paid_day0 > 0.0);

	// Dias 1..N-1 com o MESMO total diario, pelo registrador que o pagador
	// usa (`Group::b2b_spend_note`). Cada virada de dia fecha uma amostra.
	const int days = 10;
	for (int day = 1; day < days; ++day) {
		owner->b2b_spend_note(paid_day0, day);
		owner->b2b_spend_advance_day(day + 1);
	}
	world.ws.day = days;
	// Janela cheia com `days` amostras identicas: media = Y, reserva = k*Y.
	REQUIRE(owner->b2b_spend_window_count == days);
	CHECK(owner->b2b_spend_average()
		== Approx(paid_day0).epsilon(1e-9));
	CHECK(owner->working_capital_reserve()
		== Approx(ogs::kGroupWorkingCapitalDays * paid_day0)
			.epsilon(1e-9));

	// Lucro X >> caixa; sem a reserva o dividendo (80% de X) levaria TODO o
	// caixa e o lote do dia seguinte nao teria pagador.
	const double cash_before = 4.0 * paid_day0;
	owner->cash = ogs::port_to_money(cash_before);
	owner->distributable = ogs::port_to_money(100.0 * paid_day0);
	owner->profit_by_host.clear();
	owner->profit_by_host["AAA"] = 100.0 * paid_day0;
	const double money_before = world.core.money_total();
	world.core.phase_fiscal();
	// Dividendo reduzido em ~reserva: pagou so' o spendable e reteve k*Y.
	const double reserve = ogs::kGroupWorkingCapitalDays * paid_day0;
	CHECK(owner->dividends_total
		== Approx(cash_before - reserve).epsilon(1e-6));
	CHECK(ogs::port_to_double(owner->cash) == Approx(reserve).epsilon(1e-6));
	CHECK(owner->cash.ticks >= 0);
	// Conservacao: o dividendo e' transferencia (caixa -> familias), nao
	// criacao/destruicao de dinheiro.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));

	// Dia seguinte: EXPERIMENTO do cap -- o caixa ficou em k*Y, entao a
	// reserva efetiva cai a kGroupReserveCashCapFrac * caixa e o spendable
	// e' a outra metade. O pagador B2B continua vendo o caixa CHEIO.
	// D-139 (leva 1): o payout ja' sai na grade de ticks e o caixa do grupo
	// ainda e' `double`, entao sobra < 1 tick de residuo no caixa retido; a
	// comparacao fica na escala de tick (a leva 2, caixa do grupo em `Money`,
	// devolve a igualdade exata).
	CHECK(owner->spendable_cash()
		== Approx(ogs::kGroupReserveCashCapFrac * reserve).epsilon(2e-4));
	CHECK(owner->liquid_cash() > 0.0);
	world.ws.in_transit.clear();
	world.ws.shipments_today = 0;
	world.core.reset_b2b_counters_if_new_day();
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	const double money_next = world.core.money_total();
	world.core.phase_national();
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] > 0.0);
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0).epsilon(1e-6));
	CHECK(owner->cash.ticks >= 0);
	CHECK(world.core.money_total() == Approx(money_next).epsilon(1e-6));

	// R6-RISCO 1: grupo DESCAPITALIZADO. A janela da reserva e' alimentada
	// pela DEMANDA pedida ao grupo no lote (antes do cap de caixa), nao pelo
	// pago; com o pago, este cenario daria media ~0, reserva ~0 e o caixa do
	// grupo nunca se reconstruiria (espiral). Mesmo setup do primeiro cenario,
	// com o caixa do dono em zero.
	ogs::test::PocketWorld broke;
	seed_cash(broke, 1000000.0);
	const int broke_timber = broke.product("timber");
	REQUIRE(broke_timber >= 0);
	REQUIRE(portus_timber_flow(broke, broke_timber) > 2.0);
	broke.ws.cities[1].markets[broke_timber].stock = 0.0;
	broke.ws.cities[1].markets[broke_timber].price =
		broke.ws.base_prices[broke_timber];
	broke.ws.cities[0].markets[broke_timber].stock = 100.0;
	broke.ws.cities[0].markets[broke_timber].price =
		broke.ws.base_prices[broke_timber];
	zero_city_cash(broke);
	ogs::Group* broke_owner = find_group(broke, "AAA_WOOD");
	REQUIRE(broke_owner != nullptr);
	broke_owner->cash = ogs::Money{};
	seed_contract(broke);

	// (i) Dia 0 com caixa ZERO: o lote NAO e' pago (pool tambem zerado), mas
	// a janela acumula pela demanda pedida ao grupo.
	broke.ws.day = 0;
	broke.core.phase_national();
	CHECK(ogs::port_to_double(broke_owner->cash) == Approx(0.0).epsilon(1e-12));
	CHECK(broke.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(broke_timber)] > 0.0);
	// O shortfall em dinheiro do lote (pool zero) e' a propria demanda pedida
	// ao grupo; a janela registra exatamente esse valor, nao o pago.
	const double demand = broke.core.b2b_blocked_cash_value_today()[
		static_cast<std::size_t>(broke_timber)];
	REQUIRE(demand > 0.0);
	CHECK(broke_owner->b2b_spend_today == Approx(demand).epsilon(1e-9));

	// (ii) Virada de dia: a amostra fechada e' a demanda e a reserva alvo
	// passa a existir apesar de o pago ter sido 0.
	broke_owner->b2b_spend_advance_day(1);
	CHECK(broke_owner->b2b_spend_window_count == 1);
	CHECK(broke_owner->b2b_spend_average()
		== Approx(demand).epsilon(1e-9));
	CHECK(broke_owner->working_capital_reserve()
		== Approx(ogs::kGroupWorkingCapitalDays * demand).epsilon(1e-9));
	CHECK(broke_owner->spendable_cash() == Approx(0.0).epsilon(1e-9));

	// (iii) Reconstrucao: a mesma demanda nos dias seguintes mantem a reserva;
	// com caixa 3 x demanda o spendable e' positivo e a fase fiscal nao drena
	// abaixo da reserva (espiral rompida).
	const int broke_days = 10;
	for (int day = 1; day < broke_days; ++day) {
		broke_owner->b2b_spend_note(demand, day);
		broke_owner->b2b_spend_advance_day(day + 1);
	}
	broke.ws.day = broke_days;
	REQUIRE(broke_owner->b2b_spend_window_count == broke_days);
	CHECK(broke_owner->b2b_spend_average()
		== Approx(demand).epsilon(1e-9));
	const double broke_reserve =
		ogs::kGroupWorkingCapitalDays * demand;
	CHECK(broke_owner->working_capital_reserve()
		== Approx(broke_reserve).epsilon(1e-9));
	broke_owner->cash = ogs::port_to_money(3.0 * demand);
	// EXPERIMENTO do cap: reserva efetiva = min(2*D, 0,5*3*D) = 1,5*D.
	const double broke_effective = std::min(broke_reserve,
		ogs::kGroupReserveCashCapFrac * ogs::port_to_double(broke_owner->cash));
	CHECK(broke_owner->spendable_cash() > 0.0);
	CHECK(broke_owner->spendable_cash()
		== Approx(ogs::port_to_double(broke_owner->cash) - broke_effective).epsilon(1e-9));
	broke_owner->distributable = ogs::port_to_money(100.0 * demand);
	broke_owner->profit_by_host.clear();
	broke_owner->profit_by_host["AAA"] = 100.0 * demand;
	const double broke_money_before = broke.core.money_total();
	broke.core.phase_fiscal();
	// D-139 (leva 2): o caixa e' `Money`; com 3 x D impar a reserva efetiva cai
	// meio tick fora da grade e o payout arredonda - o retido fica a no maximo
	// 1 tick do alvo. Comparacao na escala de tick (nao em `double` absoluto).
	CHECK(broke_owner->cash.ticks + 1
		>= ogs::port_to_money(broke_effective).ticks);
	CHECK(ogs::port_to_double(broke_owner->cash)
		== Approx(broke_effective).epsilon(1e-6));
	CHECK(broke_owner->working_capital_reserve()
		== Approx(broke_reserve).epsilon(1e-9));
	// Dividendo e' transferencia (caixa -> familias): soma-zero no dia.
	CHECK(broke.core.money_total()
		== Approx(broke_money_before).epsilon(1e-6));
}

// B1 (vazamento residual da fase `fiscal`): o payout do dividendo e' quantizado
// UMA vez e limitado ao caixa EFETIVO em ticks. Antes, o credito as familias era
// `port_to_money(payable)` (arredonda 0,5 para longe do 0) e o grupo pagava so'
// o que tinha: quando o payout encostava no caixa com fracao de tick >= 0,5,
// ate' meio tick por grupo era CRIADO todo dia (a sonda 10d media +98 ticks).
TEST_CASE("FISCAL: dividendo no limite do caixa nao cria fracao de tick") {
	ogs::test::PocketWorld world;
	seed_cash(world, 0.0);
	zero_city_cash(world);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->distributable = ogs::port_to_money(1000000.0);
	owner->profit_by_host.clear();
	owner->profit_by_host["AAA"] = 1.0;
	owner->dividends_total = 0.0;
	// Sem amostra B2B a reserva de capital de giro e' zero: o spendable e' o
	// caixa cheio, em ticks exatos (D-139, leva 2: `Group::cash` e' `Money`).
	owner->cash = ogs::port_to_money(1000.0001);
	const double money_before = world.core.money_total();
	world.core.phase_fiscal();
	// O grupo paga o caixa inteiro em ticks e as familias recebem exatamente
	// esse Money; nao sobra fracao no pagador.
	CHECK(owner->dividends_total == Approx(1000.0001).epsilon(1e-12));
	CHECK(ogs::port_to_double(owner->cash) == Approx(0.0).epsilon(1e-12));
	CHECK(owner->cash.ticks >= 0);
	CHECK(world.core.money_total()
		== Approx(money_before).epsilon(1e-12));
}

TEST_CASE("D4b: segunda passada promove a industria privada nova, sem duplicar") {
	ogs::test::PocketWorld world;
	// Mundo recem-inicializado: o `seed_groups` do dia 0 ainda vai rodar.
	world.ws.groups.clear();
	world.ws.group_lookup.clear();
	world.ws.groups_seeded = false;
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	// A industria semeada ainda NAO existia quando a primeira passada rodou:
	// aqui a serraria e' "estatal" no seed e vira privada depois (D4a).
	sawmill->owner = "state";
	sawmill->partner_group.clear();
	world.core.seed_groups();
	// A lavoura privada do dia 0 ganhou grupo; a serraria ficou de fora.
	REQUIRE(!world.ws.groups.empty());
	const std::size_t seeded = world.ws.groups.size();
	CHECK(sawmill->owner == "state");

	// D4a/D4b: a planta industrial semeada nasce `private` e a segunda
	// passada a promove ao grupo dono.
	sawmill->owner = "private";
	world.core.promote_private_buildings_to_groups();
	CHECK(world.ws.groups.size() == seeded + 1);
	REQUIRE(sawmill->owner.rfind("national:", 0) == 0);
	const std::string owner = sawmill->owner;
	const std::size_t promoted = world.ws.groups.size();

	// Idempotente: nenhum predio `private` sobrando = nenhum grupo novo, e o
	// dono gravado nao muda.
	world.core.promote_private_buildings_to_groups();
	CHECK(world.ws.groups.size() == promoted);
	CHECK(sawmill->owner == owner);
	// Ids unicos: a segunda passada continua a numeracao (nao recomeca em 0)
	// e o lookup acompanha a lista.
	CHECK(world.ws.group_lookup.size() == world.ws.groups.size());
}

TEST_CASE("D4: consumidor privado promovido paga do caixa do grupo") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	// Ordem do dia 0: `seed_groups` antes da industria. A serraria nasce
	// privada DEPOIS da primeira passada (D4a) e so' a segunda a promove
	// (D4b); o pagador B2B tem de achar o caixa DESSE grupo.
	world.ws.groups.clear();
	world.ws.group_lookup.clear();
	world.ws.groups_seeded = false;
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->owner = "state";
	sawmill->partner_group.clear();
	world.core.seed_groups();
	sawmill->owner = "private";
	world.core.promote_private_buildings_to_groups();
	REQUIRE(sawmill->owner.rfind("national:", 0) == 0);
	const std::string group_id = sawmill->owner.substr(9);
	ogs::Group* owner = find_group(world, group_id);
	REQUIRE(owner != nullptr);
	zero_city_cash(world);
	owner->cash = ogs::port_to_money(1000000.0);
	world.ws.cities[1].government_budget = ogs::port_to_money(1000.0);
	const double owner_before = ogs::port_to_double(owner->cash);
	const long long gov_ticks_before =
		world.ws.cities[1].government_budget.ticks;
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	// O grupo promovido paga o lote; o tesouro municipal fica intocado.
	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)]
		// B4: a quantidade segue o pagamento quantizado em ticks. MEDIDO na
		// suite completa: 9,09090667 t para fluxo 9,09090909 t (delta
		// relativo 2,4e-7); isolado o caso fecha exato. 1e-6 cobre os dois
		// contextos (1e-7 reprova na suite completa).
		== Approx(flow).epsilon(1e-6));
	CHECK(world.core.b2b_blocked_cash_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0).epsilon(1e-9));
	const double paid = world.core.b2b_matched_value_today()[
		static_cast<std::size_t>(timber)];
	REQUIRE(paid > 0.0);
	CHECK(owner_before - ogs::port_to_double(owner->cash) == Approx(paid).epsilon(1e-6));
	// D-139 (leva 2): tesouro municipal intocado - comparacao em ticks.
	CHECK(world.ws.cities[1].government_budget.ticks == gov_ticks_before);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("D5: recusa do embarque devolve o adiantamento ao caixa do grupo") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	const double flow = portus_timber_flow(world, timber);
	REQUIRE(flow > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	ogs::Group* owner = find_group(world, "AAA_WOOD");
	REQUIRE(owner != nullptr);
	owner->cash = ogs::port_to_money(1000000.0);
	// Rota real (cidades afastadas): sem frete nao haveria demanda de frota.
	world.ws.cities[0].center = {5000.0, 3000.0};
	world.ws.cities[1].center = {6000.0, 3200.0};
	// Sem caminhao livre a liquidacao RECUSA o lote: `settled.settled=false` e
	// `settled.paid=0`. O ator ja' tinha adiantado o valor cheio no pool, e o
	// estorno tem de devolver TUDO ao caixa do grupo no mesmo dia.
	auto fleet = world.ws.fleets.find("AAA");
	REQUIRE(fleet != world.ws.fleets.end());
	fleet->second.trucks = 0.0;
	fleet->second.trucks_busy = 0.0;
	fleet->second.health[0] = 1.0;
	const double owner_before = ogs::port_to_double(owner->cash);
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	// Nada saiu do grupo: o adiantamento voltou inteiro (sem dupla devolucao).
	CHECK(ogs::port_to_double(owner->cash) == Approx(owner_before).epsilon(1e-6));
	// O pool municipal e o tesouro ficaram como estavam (nada retido).
	CHECK(ogs::port_to_double(world.ws.cities[1].firm_sub) == Approx(0.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(world.ws.cities[1].private_cash) == Approx(0.0).epsilon(1e-9));
	CHECK(ogs::port_to_double(world.ws.cities[1].government_budget) == Approx(0.0).epsilon(1e-9));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}

TEST_CASE("D5: recusa nao credita quem nao pagou (tesouro volta, grupos intocados)") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	REQUIRE(portus_timber_flow(world, timber) > 2.0);
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price =
		world.ws.base_prices[timber];
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price =
		world.ws.base_prices[timber];
	zero_city_cash(world);
	// Estatal GENUINO (sem grupo dono): quem adiantou foi o tesouro municipal
	// e so' ele pode receber o estorno; nenhum grupo pode ganhar dinheiro.
	ogs::Building* sawmill = world.building("PORTUS_SAWMILL");
	REQUIRE(sawmill != nullptr);
	sawmill->owner = "state";
	sawmill->partner_group.clear();
	for (ogs::Group& group : world.ws.groups) {
		group.cash = ogs::Money{};
	}
	world.ws.cities[1].government_budget = ogs::port_to_money(1000000.0);
	world.ws.cities[0].center = {5000.0, 3000.0};
	world.ws.cities[1].center = {6000.0, 3200.0};
	auto fleet = world.ws.fleets.find("AAA");
	REQUIRE(fleet != world.ws.fleets.end());
	fleet->second.trucks = 0.0;
	fleet->second.trucks_busy = 0.0;
	fleet->second.health[0] = 1.0;
	const double gov_before = ogs::port_to_double(world.ws.cities[1].government_budget);
	seed_contract(world);
	const double money_before = world.core.money_total();

	run_national_contract_only(world);

	CHECK(world.core.b2b_matched_national_today()[
		static_cast<std::size_t>(timber)] == Approx(0.0));
	// Devolucao exata e unica: uma recusa nunca debita o tesouro.
	CHECK(ogs::port_to_double(world.ws.cities[1].government_budget) == Approx(gov_before).epsilon(1e-6));
	for (const ogs::Group& group : world.ws.groups) {
		CHECK(ogs::port_to_double(group.cash) == Approx(0.0).epsilon(1e-9));
	}
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
}
