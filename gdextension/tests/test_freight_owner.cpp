// R3b - frete ao dono da frota (rework.external.freight_owner / `freight`).
//
// Garantias, no mesmo caminho do nucleo:
//   a) flag OFF e o caminho historico, termo a termo (comprador credita a si
//      mesmo e a taxa de acesso vai ao vaso `transport_cash`);
//   b) flag ON: TODO frete vai ao setor privado da regiao de ORIGEM. O frete
//      do embarque entra no bolso de FIRMAS (`firm_sub`, canal R1: foi o
//      bolso que pagou a carga) e alimenta a base de rateio da rampa; a taxa
//      de acesso regional segue no `service_sub`. `service_sub` nao compra
//      comida;
//   c) a rampa devolve o estoque legado em parcelas pro rata a atividade de
//      frete por cidade, no maximo `fracao` por dia, sem criar dinheiro;
//   d) sem atividade medida nao ha rateio (o estoque fica; nada e inventado);
//   e) flag OFF torna a rampa inerte;
//   f) o estoque legado e serializado; a base de rateio e os contadores da
//      sonda ficam fora do save e zeram no load;
//   g) `freight_owner` sozinha ja move o custo operacional da frota para o
//      bolso privado (receita e custo no mesmo lado, sem subsidio implicito).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cstdint>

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

}  // namespace

TEST_CASE("R3b: flag OFF mantem o caminho historico do frete") {
	ogs::test::PocketWorld helper;
	ogs::test::PocketWorld historical;
	for (ogs::test::PocketWorld* world : {&helper, &historical}) {
		seed_cash(*world, 1000000.0);
		world->ws.external_rework.freight_owner = false;
		world->ws.transport_cash = ogs::port_to_money(100.0);
	}
	ogs::City& helper_buyer = helper.ws.cities[0];
	ogs::City& helper_seller = helper.ws.cities[1];
	helper.core.settle_freight(helper_buyer, helper_seller,
		ogs::port_to_money(50.0));
	helper.core.settle_transport_fee(helper_seller, ogs::port_to_money(25.0));

	ogs::City& buyer = historical.ws.cities[0];
	ogs::City& seller = historical.ws.cities[1];
	buyer.service_receive(50.0);
	buyer.freight_revenue += ogs::port_to_money(50.0);
	historical.ws.transport_cash += ogs::port_to_money(25.0);

	// Nenhum numero do mundo muda: destino e aritmetica identicos.
	CHECK(ogs::test::digest(helper.ws, helper.core)
		== ogs::test::digest(historical.ws, historical.core));
	CHECK(ogs::port_to_double(helper_buyer.service_sub) == Approx(50.0));
	CHECK(ogs::port_to_double(helper_seller.service_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(helper_buyer.freight_revenue) == Approx(50.0));
	CHECK(ogs::port_to_double(helper.ws.transport_cash) == Approx(125.0));
	CHECK(helper.ws.freight_owner_activity.empty());
	CHECK(helper.ws.r3.total_flow.empty());
}

TEST_CASE("R3b: ON credita o frete no setor privado da origem") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	ogs::City& buyer = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];

	world.core.settle_freight(buyer, seller, ogs::port_to_money(40.0));

	// Comprador nao recebe nada; a origem recebe o frete no bolso de FIRMAS
	// (canal R1 de autorizacao por origem), nunca no de servicos.
	CHECK(ogs::port_to_double(buyer.service_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(buyer.firm_sub) == Approx(1000000.0));
	CHECK(ogs::port_to_double(seller.service_sub) == Approx(0.0));
	CHECK(ogs::port_to_double(seller.firm_sub) == Approx(1000040.0));
	CHECK(ogs::port_to_double(seller.freight_revenue) == Approx(40.0));
	CHECK(world.ws.freight_owner_activity["PORTUS"] == Approx(40.0));
	CHECK(world.ws.r3.freight_owner_city["AAA|PORTUS"] == Approx(40.0));
	CHECK(world.ws.r3.freight_route["AAA>AAA"] == Approx(40.0));
	CHECK(world.ws.r3.total_flow["freight_owner"] == Approx(40.0));
	// `transport_cash` nao recebe credito novo.
	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(0.0));
}

TEST_CASE("R3b fix: frete ON financia a compra de comida da origem") {
	// Diagnostico do R3b: o credito em `service_sub` nao compra comida e a
	// origem passa fome (escada 96 -> 93 -> 114). O fix move o frete para o
	// `firm_sub`, o mesmo bolso que autorizou a carga (`trade_firm_pay`).
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	ogs::City& buyer = world.ws.cities[0];
	ogs::City& seller = world.ws.cities[1];
	const double money_before = world.core.money_total();
	const double seller_firm_sub_before = ogs::port_to_double(seller.firm_sub);
	const double seller_firm_room_before = seller.firm_internal_room();
	const double seller_service_room_before = seller.service_liquidity();
	const double seller_service_sub_before = ogs::port_to_double(seller.service_sub);
	// O comprador paga a carga no canal R1 (firm_sub); o liquidador do frete
	// so credita o recebedor. Sem o debito, o teste mediria dinheiro criado.
	REQUIRE(buyer.trade_firm_pay(false, 40.0, ogs::City::kR1TradeDomestic)
		== Approx(40.0));

	world.core.settle_freight(buyer, seller, ogs::port_to_money(40.0));

	// Transferencia estrita: nada criado.
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	// O poder de compra (bolso de firmas) cresce exatamente no frete.
	CHECK(seller.firm_internal_room() - seller_firm_room_before
		== Approx(40.0));
	CHECK(ogs::port_to_double(seller.firm_sub) == Approx(seller_firm_sub_before + 40.0));
	// O bolso de servicos fica intocado: nao recebeu nada.
	CHECK(ogs::port_to_double(seller.service_sub) == Approx(seller_service_sub_before));
	CHECK(seller.service_liquidity() == Approx(seller_service_room_before));
	// A atividade de frete da rampa continua sendo medida na origem.
	CHECK(world.ws.freight_owner_activity["PORTUS"] == Approx(40.0));
}

TEST_CASE("R3b fix: camada nacional com freight_owner leva o frete ao firm_sub") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	world.ws.cities[0].markets[timber].stock = 100.0;
	world.ws.cities[0].markets[timber].price = world.ws.base_prices[timber];
	world.ws.cities[1].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].price = world.ws.base_prices[timber];
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.national_layer = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	const double money_before = world.core.money_total();
	const double agra_firm_before = ogs::port_to_double(world.ws.cities[0].firm_sub);
	const double agra_service_before = ogs::port_to_double(world.ws.cities[0].service_sub);
	const double portus_firm_before = ogs::port_to_double(world.ws.cities[1].firm_sub);

	world.core.phase_national();

	REQUIRE(world.ws.in_transit.size() == 1);
	const double freight = world.ws.r3.day_flow["national_freight"];
	REQUIRE(freight > 0.0);
	const double agra_gain = ogs::port_to_double(world.ws.cities[0].firm_sub) - agra_firm_before;
	const double agra_service_gain =
		ogs::port_to_double(world.ws.cities[0].service_sub) - agra_service_before;
	const double portus_loss = portus_firm_before
		- ogs::port_to_double(world.ws.cities[1].firm_sub);
	// Bens + frete no bolso de firmas da origem, nada no de servicos.
	CHECK(agra_service_gain == Approx(0.0));
	CHECK(agra_gain > freight);
	// B4: bens + frete fecham a menos de um tick por evento de pagamento
	// (quantizaÃ§Ã£o na porta; tol. declarada do desenho Â§4.6 = 10 ticks).
	CHECK(std::abs(agra_gain - (world.ws.r3.national_value["AAA|timber"]
		+ freight)) <= 1e-3);
	CHECK(portus_loss > 0.0);
	CHECK(portus_loss >= agra_gain - 1e-9);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	// A base de rateio da rampa enxerga o frete do embarque nacional.
	CHECK(world.ws.freight_owner_activity["AGRA"] == Approx(freight));
}

TEST_CASE("R3b: ON tira a taxa de acesso regional do vaso transport_cash") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;
	ogs::City& city = world.ws.cities[0];

	world.core.settle_transport_fee(city, ogs::port_to_money(30.0));

	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(0.0));
	CHECK(ogs::port_to_double(city.service_sub) == Approx(30.0));
	CHECK(world.ws.freight_owner_activity["AGRA"] == Approx(30.0));
	CHECK(world.ws.r3.freight_owner_city["AAA|AGRA"] == Approx(30.0));
}

TEST_CASE("R3b: rampa devolve pro rata em parcelas e conserva o dinheiro") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	ogs::ExternalRework flags;
	flags.freight_owner = true;
	flags.probe = false;
	flags.transport_cash_return_daily_frac = 0.01;
	world.core.set_external_rework(flags);
	world.ws.r3.enabled = true;
	world.ws.transport_cash = ogs::port_to_money(1000000.0);
	world.ws.freight_owner_activity["AGRA"] = 300.0;
	world.ws.freight_owner_activity["PORTUS"] = 100.0;
	ogs::City& agra = world.ws.cities[0];
	ogs::City& portus = world.ws.cities[1];
	const double agra_before = ogs::port_to_double(agra.service_sub);
	const double portus_before = ogs::port_to_double(portus.service_sub);
	const double money_before = world.core.money_total();

	world.core.phase_freight_return();

	// 1% do estoque = 10.000, rateado 75%/25% pela atividade de frete.
	CHECK(ogs::port_to_double(agra.service_sub) - agra_before == Approx(7500.0));
	CHECK(ogs::port_to_double(portus.service_sub) - portus_before == Approx(2500.0));
	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(990000.0));
	CHECK(world.ws.r3.total_flow["transport_cash_return"] == Approx(10000.0));
	CHECK(world.ws.r3.transport_return_city["AAA|AGRA"] == Approx(7500.0));
	CHECK(world.ws.r3.transport_return_city["AAA|PORTUS"] == Approx(2500.0));
	// Transferencia estrita: M nao muda (o dinheiro sai do vaso, nao nasce).
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));

	// Parcela seguinte usa o estoque remanescente (990.000 * 1%).
	const double agra_second = ogs::port_to_double(agra.service_sub);
	world.core.phase_freight_return();
	CHECK(ogs::port_to_double(agra.service_sub) - agra_second == Approx(7425.0));
	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(980100.0));
}

TEST_CASE("R3b: rampa sem atividade medida nao rateia nada") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	ogs::ExternalRework flags;
	flags.freight_owner = true;
	flags.transport_cash_return_daily_frac = 0.01;
	world.core.set_external_rework(flags);
	world.ws.transport_cash = ogs::port_to_money(1000.0);
	const double service_before = ogs::port_to_double(world.ws.cities[0].service_sub);

	world.core.phase_freight_return();

	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(1000.0));
	CHECK(ogs::port_to_double(world.ws.cities[0].service_sub) == Approx(service_before));
	CHECK(world.ws.r3.total_flow.empty());
}

TEST_CASE("R3b: a rampa e inerte com a flag OFF") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	world.ws.external_rework.freight_owner = false;
	world.ws.transport_cash_return_daily_frac = 0.01;
	world.ws.transport_cash = ogs::port_to_money(1000.0);
	world.ws.freight_owner_activity["AGRA"] = 10.0;
	const double service_before = ogs::port_to_double(world.ws.cities[0].service_sub);

	world.core.phase_freight_return();

	CHECK(ogs::port_to_double(world.ws.transport_cash) == Approx(1000.0));
	CHECK(ogs::port_to_double(world.ws.cities[0].service_sub) == Approx(service_before));
	CHECK(world.ws.r3.total_flow.empty());
}

TEST_CASE("R3b: estoque legado no save; rateio e contadores ficam fora") {
	ogs::test::PocketWorld source;
	seed_cash(source, 1000000.0);
	source.ws.external_rework.freight_owner = true;
	source.ws.r3.enabled = true;
	source.ws.transport_cash = ogs::port_to_money(1234.5);
	source.ws.freight_owner_activity["AGRA"] = 7.0;
	source.ws.r3.note_transport_return("AAA", "AGRA", 7.0);
	REQUIRE(!source.ws.r3.total_flow.empty());

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	CHECK_FALSE(saved.has("freight_owner_activity"));
	CHECK_FALSE(saved.has("r3"));

	ogs::test::PocketWorld target;
	target.ws.r3.enabled = true;
	ogs::save::from_value(target.ws, target.core, saved);

	CHECK(ogs::port_to_double(target.ws.transport_cash) == Approx(1234.5));
	CHECK(target.ws.freight_owner_activity.empty());
	CHECK(target.ws.r3.total_flow.empty());
	CHECK(target.ws.r3.transport_return_city.empty());
}

TEST_CASE("R3b: frete ao dono nao cria dinheiro quando o comprador nao paga") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	// A fixture nao traz a cesta alimentar; o cenario define trigo como comida.
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};
	ogs::City& agra = world.ws.cities[0];
	ogs::City& portus = world.ws.cities[1];
	// AGRA tem o estoque; PORTUS esta sem caixa e sem poupanca.
	agra.markets[wheat].stock = 10000.0;
	agra.markets[wheat].price = world.ws.base_prices[wheat];
	portus.markets[wheat].stock = 0.0;
	portus.markets[wheat].price = world.ws.base_prices[wheat];
	agra.center = {0.0, 0.0};
	portus.center = {1200.0, 800.0};
	agra.pop.need = 0.0;
	portus.pop.need = 1000.0;
	portus.firm_cash = ogs::port_to_money(0.0);
	portus.service_cash = ogs::port_to_money(0.0);
	portus.private_cash = ogs::port_to_money(0.0);
	portus.firm_sub = ogs::port_to_money(0.0);
	portus.service_sub = ogs::port_to_money(0.0);
	// O escalar de poupanca e a soma dos quintis NAO batem (o cenario que o
	// liquidador antigo aceitava e que criava dinheiro quando o comprador
	// pagava o frete a outra cidade).
	portus.pop.savings = ogs::port_to_money(100000.0);
	for (ogs::Money& stratum : portus.pop.stratum_savings) {
		stratum = ogs::port_to_money(200.0);
	}
	world.ws.external_rework.freight_owner = true;
	const double money_before = world.core.money_total();

	world.core.phase_trade();

	// A carga saiu (o cenario e o do caminho real, nao um no-op).
	REQUIRE(!world.ws.in_transit.empty());
	// Nenhuma moeda criada: o comprador sem caixa nao paga frete a outra
	// cidade. (O caminho antigo nao via o problema porque o credito ficava na
	// propria cidade do comprador.)
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("R3b: freight_owner sozinha ja move o custo da frota ao privado") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	world.ws.external_rework.freight_owner = true;
	world.ws.external_rework.national_layer = false;
	world.ws.cities[0].service_receive(1000.0);
	const int diesel = world.ws.fleet_product_diesel;
	REQUIRE(diesel >= 0);
	world.ws.cities[1].markets[diesel].stock = 10.0;
	world.ws.cities[1].markets[diesel].price = 40.0;
	const double gov_before = ogs::port_to_double(world.ws.cities[0].government_budget);
	const double private_before = world.ws.cities[0].private_total();
	double spent = 0.0;
	double unfilled = 0.0;
	world.core.fleet_buy_core("AAA", diesel, 2.0, 1.0, spent, unfilled);

	CHECK(spent > 0.0);
	CHECK(ogs::port_to_double(world.ws.cities[0].government_budget) == Approx(gov_before));
	CHECK(world.ws.cities[0].private_total()
		== Approx(private_before - spent).epsilon(1e-9));
}
