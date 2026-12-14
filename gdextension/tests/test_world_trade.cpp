// R3c - comercio mundial (rework.external.world_trade).
//
// Garantias:
//   a) com a flag OFF `phase_world()` e no-op bit-identico (digest igual);
//   b) com a flag ON o excedente de uma cidade de OUTRA nacao atende a demanda
//      insatisfeita do comprador, liquidando pelo caixa real (`firm_sub` +
//      claim) e conservando o dinheiro total;
//   c) o matching e deterministico (duas rodadas identicas, mesmo digest);
//   d) o preco mundial MA30 so pondera dias com transacao (`min_txns = 3`);
//      dias `carried` ficam na janela com peso 0 e `age_days` e publicado;
//   e) a sonda publica volume/cobertura do CIF executado;
//   f) §2.9: `min_volume_share` (default provisorio 1%) marca dia irrisorio
//      como `carried`, e as metricas de observacao (switch rate 30 d,
//      flip-flop, cobertura e yoy do MA30) nao alteram a trajetoria.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/world_state.h"

#include <cstdint>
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

// Terceira cidade, de OUTRA nacao (BBB), na mesma massa de terra.
void add_foreign_seller(ogs::test::PocketWorld& world, int product,
		double stock) {
	ogs::City foreign;
	foreign.id = "FORA";
	foreign.name = "Fora";
	foreign.nation = "BBB";
	foreign.home_nation = "BBB";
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
	ogs::City& seller = world.ws.cities.back();
	seller.markets[product].stock = stock;
	seller.markets[product].price = world.ws.base_prices[product];
}

}  // namespace

TEST_CASE("R3c: flag OFF e inerte (digest identico)") {
	ogs::test::PocketWorld world;
	seed_cash(world, 1000000.0);
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	add_foreign_seller(world, timber, 100.0);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.world_trade = false;

	const std::uint64_t before = ogs::test::digest(world.ws, world.core);
	const double money_before = world.core.money_total();
	const std::size_t transit_before = world.ws.in_transit.size();

	world.core.phase_world();

	CHECK(world.ws.in_transit.size() == transit_before);
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::test::digest(world.ws, world.core) == before);
	CHECK(world.ws.world_price.products == 0);
}

TEST_CASE("R3c: matching pais-pais casa e conserva o dinheiro") {
	ogs::test::PocketWorld world;
	const int timber = world.product("timber");
	REQUIRE(timber >= 0);
	seed_cash(world, 1000000.0);
	world.ws.cities[0].markets[timber].stock = 0.0;
	world.ws.cities[1].markets[timber].stock = 0.0;
	add_foreign_seller(world, timber, 100.0);
	world.ws.cities[0].center = {0.0, 0.0};
	world.ws.cities[1].center = {1200.0, 800.0};
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.freight_owner = true;
	world.ws.r3.enabled = true;

	const double money_before = world.core.money_total();
	const double buyer_before = world.ws.cities[1].private_total();
	const double seller_before = world.ws.cities[2].private_total();

	world.core.phase_world();

	REQUIRE(world.ws.in_transit.size() == 1);
	const ogs::Shipment& shipment = world.ws.in_transit[0];
	CHECK(shipment.to_city == "PORTUS");
	CHECK(shipment.product == timber);
	CHECK(shipment.amount > 0.0);
	CHECK(shipment.fleet_nation == "BBB");
	const double amount = shipment.amount;

	// O vendedor perdeu exatamente o que embarcou; o comprador recebe no dia
	// seguinte (nada e creditado em estoque na hora).
	CHECK(world.ws.cities[2].markets[timber].stock
		== Approx(100.0 - amount));
	CHECK(world.ws.cities[1].markets[timber].stock == Approx(0.0));
	// O comprador paga bens + frete; com `freight_owner` os dois entram no
	// bolso privado da origem. Nenhuma moeda criada/destruida.
	CHECK(world.ws.cities[1].private_total() < buyer_before);
	CHECK(world.ws.cities[2].private_total() > seller_before);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	// A sonda R3 publica a perna mundial.
	CHECK(world.ws.r3.day_flow["world_matched"] > 0.0);
	CHECK(world.ws.r3.day_flow["world_trade_value"] > 0.0);
	CHECK(!world.ws.r3.export_value.empty());

	// Uma unica transacao (< min_txns = 3): o dia e `carried`, nunca
	// interpolado. O volume executado continua publicado para a cobertura.
	world.ws.world_price.finalize_day(world.ws.day);
	const ogs::WorldPrice::Row row =
		world.ws.world_price.row(timber, world.ws.day);
	CHECK(row.volume > 0.0);
	CHECK_FALSE(row.has_data);
	CHECK(row.carried_days == 1);
	CHECK(row.age_days == -1);
}

TEST_CASE("R3c: matching deterministico (duas rodadas identicas)") {
	ogs::test::PocketWorld first;
	ogs::test::PocketWorld second;
	for (ogs::test::PocketWorld* world : {&first, &second}) {
		const int timber = world->product("timber");
		REQUIRE(timber >= 0);
		seed_cash(*world, 1000000.0);
		world->ws.cities[0].markets[timber].stock = 0.0;
		world->ws.cities[1].markets[timber].stock = 0.0;
		add_foreign_seller(*world, timber, 100.0);
		world->ws.cities[0].center = {0.0, 0.0};
		world->ws.cities[1].center = {1200.0, 800.0};
		world->ws.external_rework.world_trade = true;
		world->ws.external_rework.freight_owner = true;
		world->core.phase_world();
	}
	REQUIRE(first.ws.in_transit.size() == 1);
	REQUIRE(second.ws.in_transit.size() == 1);
	CHECK(first.ws.in_transit[0].amount
		== Approx(second.ws.in_transit[0].amount).epsilon(1e-12));
	CHECK(ogs::test::digest(first.ws, first.core)
		== ogs::test::digest(second.ws, second.core));
}

TEST_CASE("R3c: MA30 pondera volume e marca dias carried") {
	ogs::WorldPrice price;
	price.ensure(1);
	// Dia 1: 3 transacoes, 10 t cada, CIF 100/t -> unit 100.
	for (int i = 0; i < 3; ++i) {
		price.note(0, 1000.0, 10.0);
	}
	price.finalize_day(1);
	ogs::WorldPrice::Row row = price.row(0, 1);
	CHECK(row.has_data);
	CHECK(row.unit == Approx(100.0));
	CHECK(row.ma30 == Approx(100.0));
	CHECK(row.volume == Approx(30.0));
	CHECK(row.carried_days == 0);
	CHECK(row.age_days == 0);

	// Dia 2: 2 transacoes -> carried (peso 0); MA30 continua 100.
	price.note(0, 400.0, 2.0);
	price.note(0, 400.0, 2.0);
	price.finalize_day(2);
	row = price.row(0, 2);
	CHECK(row.ma30 == Approx(100.0));
	CHECK(row.carried_days == 1);
	CHECK(row.age_days == 1);
	CHECK(row.txns == 2);
	// O dia carried REPETE o ultimo valor valido (dia 1), nunca zero.
	CHECK(row.unit == Approx(100.0));
	CHECK(row.p10 == Approx(100.0));
	CHECK(row.p90 == Approx(100.0));

	// Dia 3: 3 transacoes a 200/t -> (30*100 + 30*200) / 60 = 150.
	for (int i = 0; i < 3; ++i) {
		price.note(0, 2000.0, 10.0);
	}
	price.finalize_day(3);
	row = price.row(0, 3);
	CHECK(row.ma30 == Approx(150.0));
	CHECK(row.unit == Approx(200.0));
	CHECK(row.carried_days == 1);
	CHECK(row.age_days == 0);
	CHECK(row.p10 == Approx(200.0));
	CHECK(row.p90 == Approx(200.0));

	// Dia 4: 1 transacao (< min_txns) -> carried de novo; unit/p10/p90
	// continuam do dia 3 (200), sem interpolar o 100 do dia 4.
	price.note(0, 100.0, 1.0);
	price.finalize_day(4);
	row = price.row(0, 4);
	CHECK(row.carried_days == 2);
	CHECK(row.age_days == 1);
	CHECK(row.unit == Approx(200.0));
	CHECK(row.p10 == Approx(200.0));
	CHECK(row.p90 == Approx(200.0));
	CHECK(row.ma30 == Approx(150.0));

	// Sem nenhuma transacao valida na janela, `no_data` honesto.
	ogs::WorldPrice empty;
	empty.ensure(1);
	empty.finalize_day(1);
	row = empty.row(0, 1);
	CHECK_FALSE(row.has_data);
	CHECK(row.ma30 == Approx(0.0));
	CHECK(row.unit == Approx(0.0));
	CHECK(row.p10 == Approx(0.0));
	CHECK(row.p90 == Approx(0.0));
	CHECK(row.carried_days == 1);
	CHECK(row.age_days == -1);
}

TEST_CASE("R3c: cobertura usa o volume nao atendido declarado") {
	ogs::WorldPrice price;
	price.ensure(1);
	for (int i = 0; i < 3; ++i) {
		price.note(0, 1000.0, 10.0);
	}
	price.note_unserved(0, 10.0);
	price.finalize_day(1);
	const ogs::WorldPrice::Row row = price.row(0, 1);
	CHECK(row.volume == Approx(30.0));
	CHECK(row.coverage == Approx(0.75));
	CHECK(row.unserved == Approx(10.0));
}

TEST_CASE("R3c: min_volume_share marca dia irrisorio como carried") {
	// Dia 1: 300 t (valido). Dia 2: 3 transacoes, mas 0,999 t no total -
	// abaixo de 1% da janela (3,00999 t), entao `carried` mesmo com min_txns.
	ogs::WorldPrice price;
	price.ensure(1);
	for (int i = 0; i < 3; ++i) {
		price.note(0, 10000.0, 100.0);
	}
	price.finalize_day(1);
	CHECK(price.row(0, 1).has_data);
	for (int i = 0; i < 3; ++i) {
		price.note(0, 50.0, 0.333);
	}
	price.finalize_day(2);
	ogs::WorldPrice::Row row = price.row(0, 2);
	CHECK(row.carried_days == 1);
	CHECK(row.age_days == 1);
	CHECK(row.unit == Approx(100.0));
	CHECK(row.txns == 3);

	// `min_volume_share = 0` desliga o criterio: o mesmo dia publica.
	ogs::WorldPrice loose;
	loose.ensure(1);
	loose.min_volume_share = 0.0;
	for (int i = 0; i < 3; ++i) {
		loose.note(0, 10000.0, 100.0);
	}
	loose.finalize_day(1);
	for (int i = 0; i < 3; ++i) {
		loose.note(0, 50.0, 0.333);
	}
	loose.finalize_day(2);
	row = loose.row(0, 2);
	CHECK(row.carried_days == 0);
	CHECK(row.age_days == 0);
	CHECK(row.unit == Approx(150.15015));
}

TEST_CASE("R3c: metricas 2.9 do matching (switch rate e flip-flop)") {
	ogs::WorldPrice price;
	price.ensure(1);
	// Par AAA|0: S1 x3, S2 x1, volta a S1 no dia 39 (<=5 d) -> flip-flop.
	price.note_supplier("AAA|0", 35, "S1");
	price.note_supplier("AAA|0", 36, "S1");
	price.note_supplier("AAA|0", 37, "S1");
	price.note_supplier("AAA|0", 38, "S2");
	price.note_supplier("AAA|0", 39, "S1");
	// Par BBB|0: ultimo (S4) difere do modal (S3) -> trocado.
	price.note_supplier("BBB|0", 35, "S3");
	price.note_supplier("BBB|0", 36, "S3");
	price.note_supplier("BBB|0", 37, "S4");
	// Par parado ha mais de 30 d: fora da janela.
	price.note_supplier("CCC|0", 1, "S5");
	const ogs::WorldPrice::SupplierMetrics metrics =
		price.compute_supplier_metrics(40);
	CHECK(metrics.pairs == 2);
	CHECK(metrics.flip_flop_pairs == 1);
	CHECK(metrics.switched_pairs == 1);
	CHECK(metrics.switch_rate() == Approx(0.5));
}

TEST_CASE("R3c: yoy do MA30 usa a primeira janela completa") {
	ogs::WorldPrice price;
	price.ensure(1);
	// 30 dias a 100/t -> primeiro MA30 completo no dia 30.
	for (int day = 1; day <= 30; ++day) {
		for (int i = 0; i < 3; ++i) {
			price.note(0, 1000.0, 10.0);
		}
		price.finalize_day(day);
		price.observe(day);
	}
	REQUIRE(price.yoy_start_day.size() == 1);
	CHECK(price.yoy_start_day[0] == 30);
	CHECK(price.yoy_start_ma30[0] == Approx(100.0));
	// Dia 31 a 200/t: janela = 29 dias a 100 + 1 a 200 -> 103,333...
	for (int i = 0; i < 3; ++i) {
		price.note(0, 2000.0, 10.0);
	}
	price.finalize_day(31);
	price.observe(31);
	CHECK(price.row(0, 31).ma30 == Approx(103.33333));
	CHECK(price.yoy_oscillation(0, 31) == Approx(0.0333333));
}
