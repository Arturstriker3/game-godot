// R3d - servicos com comprador REAL e tetos da renda externa
// (rework.external.services_grant + grant_share_cap/position_cap_multiple).
//
// Garantias:
//   a) com a flag OFF `phase_services_external()` e no-op bit-identico (digest
//      igual) e o fantasma continua pagando os servicos exportados;
//   b) com a flag ON o servico exportado so e pago por um comprador de OUTRA
//      nacao com caixa real (`service_external_room`): o dinheiro sai do
//      `service_sub` do comprador e entra no do vendedor, sem moeda criada;
//   c) sem comprador a oferta fica em `unserved_services` - nada de fantasma
//      pagando nem receita inventada;
//   d) o matching e deterministico (duas rodadas identicas, mesmo digest);
//   e) §2.7: o teto de FLUXO corta so os 3 quintis superiores (piso dos 2
//      inferiores intacto), o teto de ESTOQUE e' cobrado quando a posicao
//      alcanca o cap (caso sintetico; o default 1,0 nao prende no mundo) e o
//      piso paga o excedente pelo Tesouro como transferencia domestica,
//      publicando o que nao tiver caixa;
//   f) `grant_sunset` desliga a renda sem criar dinheiro e sem pagar o piso.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cstdint>
#include <string>

using doctest::Approx;

namespace {

constexpr int kSectors = ogs::kMaxServiceSectors;

// Pool privado unico (R1a ON): `firm_sub` semeado, `service_sub` zerado.
void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

// Mundo pronto para `phase_income` no fixture: poupanca por QUINTIL (o escalar
// `pop.savings` e' reconstruido dos quintis no fecho) e os vetores de nivel que
// o load preenche a partir de needs.json (ausente no fixture de bolso).
void seed_income_world(ogs::test::PocketWorld& world, double savings_per_city) {
	for (ogs::City& city : world.ws.cities) {
		city.external_income_index = 1.0;
		city.pop.stratum_savings[0] = ogs::port_to_money(0.2 * savings_per_city);
		city.pop.stratum_savings[1] = ogs::port_to_money(0.2 * savings_per_city);
		city.pop.stratum_savings[2] = ogs::port_to_money(0.2 * savings_per_city);
		city.pop.stratum_savings[3] = ogs::port_to_money(0.2 * savings_per_city);
		city.pop.stratum_savings[4] = ogs::port_to_money(0.2 * savings_per_city);
		city.pop.savings = ogs::port_to_money(savings_per_city);
		city.pop.level_want.assign(1, 0.0);
		city.pop.level_consumed.assign(1, 0.0);
		city.pop.level_satisfaction.assign(1, 0.0);
	}
}

// Catalogo minimo: 20 setores (o nucleo indexa por posicao); so o setor 0 e
// exportavel e tem peso de demanda das familias. `min_capacity` alto impede a
// entrada do passo 9 (o teste controla a oferta a mao).
void load_services(ogs::test::PocketWorld& world) {
	world.ws.service_sectors.assign(kSectors, ogs::ServiceSector{});
	for (int sector = 0; sector < kSectors; ++sector) {
		ogs::ServiceSector& definition =
			world.ws.service_sectors[static_cast<std::size_t>(sector)];
		definition.id = "s" + std::to_string(sector);
		definition.name_pt = definition.id;
		definition.name_en = definition.id;
		definition.name_es = definition.id;
		definition.price = sector == 0 ? 100.0 : 1.0;
		definition.min_capacity = 1000.0;
		definition.capital_per_unit = 1.0;
		definition.jobs_per_unit = 1.0;
	}
	ogs::ServiceSector& exportable = world.ws.service_sectors[0];
	exportable.id = "logistics";
	exportable.exportable = true;
	exportable.export_share = 0.2;
	exportable.pop_share[0] = 1.0;
	exportable.pop_share[1] = 1.0;
	exportable.pop_share[2] = 1.0;
	world.ws.services_loaded = true;
	for (ogs::City& city : world.ws.cities) {
		city.service_markets[0].price = 100.0;
		city.service_markets[0].base_price = 100.0;
		city.power_service_factor = 1.0;
		city.external_income_index = 1.0;
	}
	world.core.rebuild_service_indexes();
}

void add_service_business(ogs::test::PocketWorld& world,
		const std::string& city, double capacity) {
	ogs::ServiceBusiness business;
	business.id = static_cast<int>(world.ws.service_businesses.size()) + 1;
	business.sector = 0;
	business.city = city;
	business.capacity = capacity;
	business.jobs = capacity;
	business.workers = capacity;
	business.capital = capacity;
	business.capital_left = capacity;
	business.utilization = 1.0;
	world.ws.service_businesses.push_back(business);
	world.core.rebuild_service_indexes();
}

// Terceira cidade de OUTRA nacao (BBB), importadora de servicos: sem oferta
// propria, com gasto das familias que gera demanda insatisfeita.
void add_foreign_buyer(ogs::test::PocketWorld& world, double service_spend) {
	ogs::City foreign;
	foreign.id = "FORA";
	foreign.name = "Fora";
	foreign.nation = "BBB";
	foreign.home_nation = "BBB";
	foreign.landmass = "L2";
	foreign.center = {4000.0, 4000.0};
	foreign.population = 500000.0;
	foreign.simulation_population = 500000.0;
	foreign.pop.population = 500000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		foreign.markets[product].price = world.ws.base_prices[product];
	}
	foreign.service_markets[0].price = 100.0;
	foreign.service_markets[0].base_price = 100.0;
	foreign.power_service_factor = 1.0;
	foreign.external_income_index = 1.0;
	foreign.firm_cash = ogs::port_to_money(0.0);
	foreign.service_cash = ogs::port_to_money(100000.0);
	foreign.pop.savings = ogs::port_to_money(0.0);
	world.ws.cities.push_back(std::move(foreign));
	world.core.rebuild_indexes(true);
	// Strata semeada (quintis iguais): sem ela `class_population` e' zero e o
	// peso de demanda das familias tambem - o comprador nao teria pedido.
	world.core.seed_strata(world.ws.cities.back(), nullptr);
	world.ws.cities.back().pop.service_spend = ogs::port_to_money(service_spend);
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		world.ws.cities.back().pop.class_population[level] =
			500000.0 / double(ogs::kEducationLevels);
	}
	world.core.rebuild_service_indexes();
}

// Mundo padrao do bloco de servicos: AGRA vende (setor exportavel com
// capacidade), PORTUS (mesma nacao) e' domestico, FORA (BBB) compra.
void build_service_world(ogs::test::PocketWorld& world, bool with_buyer,
		double buyer_spend = 100000.0) {
	seed_cash(world, 1000000.0);
	load_services(world);
	add_service_business(world, "AGRA", 1000.0);
	world.ws.cities[0].pop.service_spend = ogs::port_to_money(0.0);
	world.ws.cities[1].pop.service_spend = ogs::port_to_money(0.0);
	if (with_buyer) {
		add_foreign_buyer(world, buyer_spend);
	}
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.services_grant = true;
	world.ws.r3.enabled = true;
}

}  // namespace

TEST_CASE("R3d: services_grant OFF e inerte e o fantasma continua pagando") {
	ogs::test::PocketWorld plain;
	ogs::test::PocketWorld with_phase;
	for (ogs::test::PocketWorld* world : {&plain, &with_phase}) {
		seed_cash(*world, 1000000.0);
		load_services(*world);
		add_service_business(*world, "AGRA", 1000.0);
		add_foreign_buyer(*world, 100000.0);
		world->ws.external_rework.services_grant = false;
		world->ws.r3.enabled = true;
		world->core.phase_services();
	}
	// OFF: a fase externa nao toca em nada.
	with_phase.core.phase_services_external();

	CHECK(ogs::test::digest(with_phase.ws, with_phase.core)
		== ogs::test::digest(plain.ws, plain.core));
	CHECK(with_phase.ws.r3.service_real_value.empty());
	CHECK(with_phase.ws.r3.service_unserved.empty());
	// Caminho antigo: o fantasma pagou a oferta (200 un a 100 XGS).
	CHECK(plain.ws.cities[0].service_markets[0].exports == Approx(200.0));
	CHECK(plain.ws.cities[0].service_markets[0].export_revenue
		== Approx(20000.0));
}

TEST_CASE("R3d: servico exportado com comprador real conserva o dinheiro") {
	ogs::test::PocketWorld world;
	build_service_world(world, true);
	const double money_before = world.core.money_total();
	const double seller_before = world.ws.cities[0].private_total();
	const double buyer_before = world.ws.cities[2].private_total();

	world.core.phase_services();
	// A oferta do dia ficou reservada e NAO foi paga pelo fantasma.
	CHECK(world.ws.cities[0].service_markets[0].exports == Approx(200.0));
	CHECK(world.ws.cities[0].service_markets[0].export_revenue == Approx(0.0));
	CHECK(world.ws.cities[2].service_markets[0].unmet == Approx(1000.0));

	world.core.phase_services_external();

	// 200 un a 100 XGS: o comprador paga do `service_sub` (caixa real) e o
	// vendedor recebe no mesmo bolso. Nenhuma moeda criada/destruida.
	CHECK(world.ws.cities[2].private_total()
		== Approx(buyer_before - 20000.0).epsilon(1e-9));
	CHECK(world.ws.cities[0].private_total()
		== Approx(seller_before + 20000.0).epsilon(1e-9));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
	// Publicacao: `exports` = entregue, receita so a realizada.
	CHECK(world.ws.cities[0].service_markets[0].exports == Approx(200.0));
	CHECK(world.ws.cities[0].service_markets[0].export_revenue
		== Approx(20000.0));
	CHECK(ogs::port_to_double(world.ws.cities[0].service_markets[0].revenue)
		== Approx(20000.0));
	// A demanda insatisfeita do comprador cai pelo que recebeu.
	CHECK(world.ws.cities[2].service_markets[0].unmet == Approx(800.0));
	// A receita chega ao negocio do setor (mesmo rateio da oferta do dia).
	REQUIRE(world.ws.service_businesses.size() == 1);
	CHECK(world.ws.service_businesses[0].revenue == Approx(20000.0));
	// Sonda R3d: valor/quantidade reais por nacao|setor e o fluxo de fora.
	CHECK(world.ws.r3.service_real_value["AAA|logistics"]
		== Approx(20000.0));
	CHECK(world.ws.r3.service_real_qty["AAA|logistics"] == Approx(200.0));
	CHECK(world.ws.r3.total_flow["services_import_paid"]
		== Approx(20000.0));
	CHECK(world.ws.r3.service_unserved.empty());
	// O fantasma NAO pagou: `foreign_cash` (conta X) fica intacto.
	CHECK(ogs::port_to_double(world.ws.foreign_cash) == Approx(0.0));
}

TEST_CASE("R3d: sem comprador a oferta vira unserved_services") {
	ogs::test::PocketWorld world;
	build_service_world(world, false);
	const double money_before = world.core.money_total();
	const double seller_before = world.ws.cities[0].private_total();

	world.core.phase_services();
	world.core.phase_services_external();

	// Nada foi vendido nem creditado; a oferta inteira e publicada.
	CHECK(world.ws.r3.service_real_value.empty());
	CHECK(world.ws.r3.service_unserved["AAA|logistics"] == Approx(200.0));
	CHECK(world.ws.cities[0].service_markets[0].exports == Approx(0.0));
	CHECK(world.ws.cities[0].service_markets[0].export_revenue == Approx(0.0));
	CHECK(world.ws.cities[0].private_total() == Approx(seller_before));
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::port_to_double(world.ws.foreign_cash) == Approx(0.0));
}

TEST_CASE("R3d: matching de servicos e deterministico") {
	ogs::test::PocketWorld first;
	ogs::test::PocketWorld second;
	for (ogs::test::PocketWorld* world : {&first, &second}) {
		build_service_world(*world, true);
		world->core.phase_services();
		world->core.phase_services_external();
	}
	CHECK(first.ws.r3.service_real_value["AAA|logistics"]
		== Approx(second.ws.r3.service_real_value["AAA|logistics"]));
	CHECK(ogs::test::digest(first.ws, first.core)
		== ogs::test::digest(second.ws, second.core));
}

TEST_CASE("R3d: teto de fluxo corta so os 3 quintis superiores") {
	// Nominal = (1M + 0,5M) x 0,012 x 1,0 = 18.000 XGS/dia. O teto de fluxo
	// fica em 70% do nominal: o piso (2 quintis inferiores) cabe inteiro e o
	// corte cai nos 3 superiores.
	struct Run {
		ogs::test::PocketWorld world;
		double money_before = 0.0;
	};
	Run baseline;
	Run capped;
	for (Run* run : {&baseline, &capped}) {
		ogs::test::PocketWorld& world = run->world;
		seed_income_world(world, 1000000.0);
		world.ws.external_rework.services_grant = false;
		world.ws.r3.enabled = true;
		run->money_before = world.core.money_total();
	}
	capped.world.ws.external_rework.services_grant = true;
	const double nominal = 18000.0;
	capped.world.ws.external_rework.grant_share_cap =
		0.70 * nominal / capped.money_before;

	baseline.world.core.phase_income();
	capped.world.core.phase_income();

	const ogs::R3Diag& diag = capped.world.ws.r3;
	CHECK(diag.grant_nominal == Approx(nominal));
	CHECK(diag.grant_paid == Approx(0.70 * nominal).epsilon(1e-6));
	CHECK(diag.grant_treasury == Approx(0.0));
	CHECK(diag.grant_uncovered == Approx(0.0));
	CHECK_FALSE(diag.grant_bound_by_floor);
	CHECK(diag.grant_cap_days == 1);
	CHECK(diag.grant_share_of_money
		== Approx(nominal / capped.money_before));
	CHECK(diag.position_over_money == Approx(0.0));

	// Piso (quintis 0 e 1) intacto; os 3 superiores perdem a mesma fracao.
	const ogs::Pop& base = baseline.world.ws.cities[0].pop;
	const ogs::Pop& cut = capped.world.ws.cities[0].pop;
	for (int s = 0; s < 2; ++s) {
		CHECK(cut.stratum_net_income[s]
			== Approx(base.stratum_net_income[s]).epsilon(1e-9));
	}
	double delta = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		delta += cut.stratum_net_income[s] - base.stratum_net_income[s];
	}
	// O realizado caiu exatamente do nominal DA CIDADE (12.000 -> 8.400).
	CHECK(delta == Approx(-0.30 * 12000.0).epsilon(1e-6));
	for (int s = 2; s < ogs::kIncomeStrata; ++s) {
		CHECK(cut.stratum_net_income[s] < base.stratum_net_income[s]);
	}
}

TEST_CASE("R3d: teto de ESTOQUE corta quando a posicao alcanca o cap") {
	// O segundo teto e' `P_RoW <= position_cap_multiple x M_exX`. A posicao
	// P_RoW = -X entra no proprio denominador (M_exX = M - X), entao com o
	// default 1,0x ela nunca alcanca o cap no mundo medido (max 0,5129). Este
	// cenario sintetico poe X = -1M (posicao ~0,48 de M_exX) e BAIXA o
	// multiple para o estoque ser o unico corte: (a) 0,40 -> posicao ACIMA do
	// cap, folga zero; (b) folga de 10.000 < nominal de 18.000, corte parcial.
	// O teto de FLUXO e' afrouxado (cap = 1,0) para nao mascarar o estoque.
	struct Run {
		ogs::test::PocketWorld world;
		double money_before = 0.0;
		double money_ex_x = 0.0;
	};
	Run baseline;
	Run over;
	Run partial;
	for (Run* run : {&baseline, &over, &partial}) {
		ogs::test::PocketWorld& world = run->world;
		seed_income_world(world, 1000000.0);
		world.ws.foreign_cash = ogs::port_to_money(-1000000.0);
		world.ws.nation_treasury["AAA"] = ogs::port_to_money(100000.0);
		world.ws.external_rework.services_grant = true;
		world.ws.external_rework.grant_share_cap = 1.0;
		world.ws.r3.enabled = true;
		run->money_before = world.core.money_total();
		run->money_ex_x = run->money_before - ogs::port_to_double(world.ws.foreign_cash);
	}
	// Controle: multiple 1,0 -> folga de 1M; o nominal (18.000) cabe inteiro.
	baseline.world.ws.external_rework.position_cap_multiple = 1.0;
	// Posicao 1M > 0,40 x 2,1M = 0,84M: acima do cap, folga zero.
	over.world.ws.external_rework.position_cap_multiple = 0.40;
	// Folga de 10.000 (position + 10.000 = multiple x M_exX).
	const double position = -ogs::port_to_double(partial.world.ws.foreign_cash);
	partial.world.ws.external_rework.position_cap_multiple =
		(position + 10000.0) / partial.money_ex_x;
	const double over_floor_before =
		ogs::port_to_double(over.world.ws.cities[0].pop.stratum_savings[0])
		+ ogs::port_to_double(
			over.world.ws.cities[0].pop.stratum_savings[1]);

	for (Run* run : {&baseline, &over, &partial}) {
		run->world.core.phase_income();
	}

	// Controle: o fluxo nao prende e o estoque tem folga - paga o nominal.
	CHECK(baseline.world.ws.r3.grant_nominal == Approx(18000.0));
	CHECK(baseline.world.ws.r3.grant_paid == Approx(18000.0).epsilon(1e-6));
	CHECK(baseline.world.ws.r3.grant_cap_days == 0);
	CHECK(baseline.world.ws.r3.position_over_money
		== Approx(position / baseline.money_ex_x).epsilon(1e-9));

	// (a) Posicao ACIMA do cap: o teto de estoque zera o grant. O piso dos 2
	// quintis inferiores (40% de 18.000) continua pago, pelo Tesouro.
	const ogs::R3Diag& capped = over.world.ws.r3;
	CHECK(capped.grant_nominal == Approx(18000.0));
	CHECK(capped.grant_paid == Approx(0.0));
	CHECK(capped.grant_treasury == Approx(0.40 * 18000.0).epsilon(1e-6));
	CHECK(capped.grant_uncovered == Approx(0.0).epsilon(1e-6));
	CHECK(capped.grant_bound_by_floor);
	CHECK(capped.grant_cap_days == 1);
	CHECK(capped.position_over_money
		== Approx(position / over.money_ex_x).epsilon(1e-9));
	// O fantasma nao paga (posicao nao cresce) e M fica conservado.
	CHECK(ogs::port_to_double(over.world.ws.foreign_cash) == Approx(-1000000.0).epsilon(1e-9));
	CHECK(over.world.core.money_total()
		== Approx(over.money_before).epsilon(1e-6));
	// Piso intacto; os 3 superiores nao recebem o grant. O piso dos 2
	// inferiores chega pelo Tesouro em `stratum_savings` (+4.800 em AGRA).
	{
		const ogs::Pop& pop = over.world.ws.cities[0].pop;
		CHECK(pop.stratum_net_income[0] == Approx(0.0));
		CHECK(pop.stratum_net_income[4] == Approx(0.0));
		CHECK(ogs::port_to_double(pop.stratum_savings[0])
			+ ogs::port_to_double(pop.stratum_savings[1])
			- over_floor_before == Approx(4800.0).epsilon(1e-6));
	}

	// (b) Folga de 10.000 < nominal: o estoque corta ate a folga, o piso
	// (7.200) cabe e o topo recebe os 2.800 restantes.
	const ogs::R3Diag& partial_diag = partial.world.ws.r3;
	CHECK(partial_diag.grant_paid == Approx(10000.0).epsilon(1e-6));
	CHECK(partial_diag.grant_treasury == Approx(0.0).epsilon(1e-6));
	CHECK(partial_diag.grant_uncovered == Approx(0.0).epsilon(1e-6));
	CHECK_FALSE(partial_diag.grant_bound_by_floor);
	CHECK(partial_diag.grant_cap_days == 1);
	CHECK(partial_diag.position_over_money
		== Approx(position / partial.money_ex_x).epsilon(1e-9));
	{
		const ogs::Pop& base = baseline.world.ws.cities[0].pop;
		const ogs::Pop& cut = partial.world.ws.cities[0].pop;
		for (int s = 0; s < 2; ++s) {
			CHECK(cut.stratum_net_income[s]
				== Approx(base.stratum_net_income[s]).epsilon(1e-9));
		}
		// AGRA (12.000 de nominal) recebe 10.000 x 12/18 = 6.666,67.
		double delta = 0.0;
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			delta += cut.stratum_net_income[s] - base.stratum_net_income[s];
		}
		CHECK(delta == Approx(-12000.0 + 10000.0 * 12.0 / 18.0)
			.epsilon(1e-6));
	}
	// O fantasma debita o realizado (10.000), nao o nominal.
	CHECK(ogs::port_to_double(partial.world.ws.foreign_cash)
		== Approx(-1010000.0).epsilon(1e-9));
	CHECK(partial.world.core.money_total()
		== Approx(partial.money_before).epsilon(1e-6));
}

TEST_CASE("R3d: piso dos 2 quintis e pago pelo Tesouro quando o teto prende") {
	// Teto de fluxo ZERO: nada sai do fantasma. O piso dos 2 inferiores e
	// coberto pelo Tesouro como transferencia domestica; a posicao externa
	// nao cresce e `M` fica conservado.
	ogs::test::PocketWorld world;
	seed_income_world(world, 1000000.0);
	world.ws.external_rework.services_grant = true;
	world.ws.external_rework.grant_share_cap = 0.0;
	world.ws.r3.enabled = true;
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(100000.0);
	const double money_before = world.core.money_total();
	const double treasury_before = ogs::port_to_double(world.ws.nation_treasury["AAA"]);
	const double floor_before =
		ogs::port_to_double(world.ws.cities[0].pop.stratum_savings[0])
		+ ogs::port_to_double(
			world.ws.cities[0].pop.stratum_savings[1]);
	const double top_before =
		ogs::port_to_double(world.ws.cities[0].pop.stratum_savings[2])
		+ ogs::port_to_double(world.ws.cities[0].pop.stratum_savings[3])
		+ ogs::port_to_double(
			world.ws.cities[0].pop.stratum_savings[4]);

	world.core.phase_income();

	// Piso = 40% do nominal (2 de 5 quintis com peso igual).
	const double floor_total = 0.40 * 18000.0;
	CHECK(world.ws.r3.grant_paid == Approx(0.0));
	CHECK(world.ws.r3.grant_treasury == Approx(floor_total).epsilon(1e-6));
	CHECK(world.ws.r3.grant_uncovered == Approx(0.0));
	CHECK(world.ws.r3.grant_bound_by_floor);
	CHECK(ogs::port_to_double(world.ws.nation_treasury["AAA"])
		== Approx(treasury_before - floor_total).epsilon(1e-6));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
	// AGRA (1M de pop) recebe 4.800 do piso; o resto vai para PORTUS.
	const ogs::Pop& pop = world.ws.cities[0].pop;
	const double floor_after = ogs::port_to_double(pop.stratum_savings[0])
		+ ogs::port_to_double(pop.stratum_savings[1]);
	const double top_after = ogs::port_to_double(pop.stratum_savings[2])
		+ ogs::port_to_double(pop.stratum_savings[3])
		+ ogs::port_to_double(pop.stratum_savings[4]);
	CHECK(floor_after - floor_before == Approx(4800.0).epsilon(1e-6));
	// Os 3 superiores nao recebem renda externa (net income sem o grant).
	CHECK(top_after == Approx(top_before).epsilon(1e-9));
	CHECK(pop.stratum_net_income[0] == Approx(0.0));
	CHECK(pop.stratum_net_income[4] == Approx(0.0));
}

TEST_CASE("R3d: Tesouro sem caixa publica piso_sem_cobertura, sem inventar") {
	ogs::test::PocketWorld world;
	seed_income_world(world, 1000000.0);
	world.ws.external_rework.services_grant = true;
	world.ws.external_rework.grant_share_cap = 0.0;
	world.ws.r3.enabled = true;
	const double money_before = world.core.money_total();
	const double floor_before =
		ogs::port_to_double(world.ws.cities[0].pop.stratum_savings[0])
		+ ogs::port_to_double(
			world.ws.cities[0].pop.stratum_savings[1]);

	world.core.phase_income();

	CHECK(world.ws.r3.grant_paid == Approx(0.0));
	CHECK(world.ws.r3.grant_treasury == Approx(0.0));
	CHECK(world.ws.r3.grant_uncovered == Approx(0.40 * 18000.0)
		.epsilon(1e-6));
	CHECK(world.ws.r3.grant_bound_by_floor);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
	const ogs::Pop& pop = world.ws.cities[0].pop;
	CHECK(ogs::port_to_double(pop.stratum_savings[0])
		+ ogs::port_to_double(pop.stratum_savings[1])
		== Approx(floor_before).epsilon(1e-9));
}

TEST_CASE("R3d: grant_sunset desliga a renda externa sem criar dinheiro") {
	ogs::test::PocketWorld world;
	seed_income_world(world, 1000000.0);
	world.ws.external_rework.services_grant = true;
	world.ws.external_rework.grant_sunset = true;
	world.ws.r3.enabled = true;
	const double money_before = world.core.money_total();
	const double foreign_before = ogs::port_to_double(world.ws.foreign_cash);

	world.core.phase_income();

	CHECK(world.ws.r3.grant_nominal == Approx(0.0));
	CHECK(world.ws.r3.grant_paid == Approx(0.0));
	CHECK(world.ws.r3.grant_treasury == Approx(0.0));
	CHECK(world.ws.r3.grant_uncovered == Approx(0.0));
	CHECK_FALSE(world.ws.r3.grant_bound_by_floor);
	// O fantasma nao paga; a posicao externa nao se move por esta via e nada
	// e inventado nas rendas dos quintis.
	CHECK(ogs::port_to_double(world.ws.foreign_cash) == Approx(foreign_before));
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-6));
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(world.ws.cities[0].pop.stratum_net_income[s] == Approx(0.0));
	}
}
