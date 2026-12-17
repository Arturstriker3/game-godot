// R7.0 — metricas derivadas de moradia (docs/economy/housing_r7.md 4.1).
//
// Casos da derivacao pura sobre a fixture sintetica `housing_1c` (1 cidade
// HOUSE, 1 nacao AAA): formulas exatas com dado urbano, ausencia explicita
// sem dado, Maslow OFF => shelter_unmet ausente, agregado determinista e
// leitura sem mutacao do estado.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/housing.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

// Estado de teste do rating R7.1 sobre a fixture housing_1c: quintis iguais
// (100 pessoas cada, renda diaria 40), renda disponivel 200/dia para 200
// domicilios (30/mes por domicilio), sem informalidade, historico neutro 0.5
// e sem poupanca. A cesta tem 1 alimento (wheat a 30/ge) e necessidade 0.3/dia:
// o alvo do colchao fica 162 por quintil (180 d x 0.009/dia x 100 pessoas).
void setup_rating_world(ogs::test::BlockWorld& world) {
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	pop.strata_ready = true;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_people[s] = 100.0;
		pop.stratum_net_income[s] = 40.0;
		pop.informal_labor_share[s] = 0.0;
		pop.stratum_credit_history[s] = 0.5;
		pop.stratum_savings[s] = ogs::port_to_money(0.0);
	}
	pop.disposable = ogs::port_to_money(200.0);
	pop.need = 0.3;
	pop.food_spend = ogs::port_to_money(9.0);
	world.ws.food_products.clear();
	world.ws.food_factors.clear();
	world.ws.food_products.push_back(0);
	world.ws.food_factors.push_back(1.0);
}

// R7.3: estado de teste da venda a vista FIRM -> HOUSEHOLD sobre housing_1c.
// Quintis 0..4 com 100 pessoas cada; somente Q0 tem posse ALUGADA (os demais
// OWN, para uma unica compra por chamada). owner_share todo FIRM; posse por
// unidade/tier explicita [100, 50, 25] em FIRM; renda disponivel alta
// (12000/dia) para o preco derivado da secao 4.2 ser positivo e o teto 8x
// nao zerar. Flags market+rating ja ligadas (exigencia da housing_credit).
void setup_cash_sale_world(ogs::test::BlockWorld& world) {
	setup_rating_world(world);
	const std::size_t index = world.city_index("HOUSE");
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	world.ws.housing_rating = true;
	world.ws.housing_market = true;
	world.ws.housing_credit = true;
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	pop.disposable = ogs::port_to_money(12000.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		pop.stratum_tenure[s][ogs::TENURE_OWN] = 1.0;
		pop.stratum_tenure[s][ogs::TENURE_INFORMAL] = 0.0;
		pop.stratum_savings[s] = ogs::port_to_money(0.0);
	}
	pop.stratum_tenure[0][ogs::TENURE_RENT] = 1.0;
	pop.stratum_tenure[0][ogs::TENURE_OWN] = 0.0;
	ogs::CityHousing& house = world.ws.housing[index];
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		house.owner_share[owner] = 0.0;
	}
	house.owner_share[ogs::OWNER_FIRM] = 1.0;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		double tier_total = 0.0;
		for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
			tier_total += house.units[density][tier];
		}
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			house.owner_units[tier][owner] = 0.0;
		}
		house.owner_units[tier][ogs::OWNER_FIRM] = tier_total;
	}
}

} // namespace

TEST_CASE("moradia R7.0: fixture housing_1c deriva as formulas exatas") {
	ogs::test::BlockWorld world("housing_1c.json");
	REQUIRE(world.ws.cities.size() == 1);
	REQUIRE(world.ws.housing.size() == 1);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");

	// Obra de moradia ativa: labor 1000/dia? nao: total 1000 em 100 dias =
	// 10/dia; material 100 unidades em 100 dias = 1/dia x preco 30 = 30/dia.
	// Capacidade do setor = max(100, 0) x 20 = 2000/dia; fatia = 40/2000.
	ogs::ConstructionProject project;
	project.id = "HSG-HOUSE-TEST";
	project.city = "HOUSE";
	project.kind = ogs::CONSTRUCTION_HOUSING;
	project.duration_days = 100;
	project.labor_cost_total = ogs::port_to_money(1000.0);
	project.material_count = 1;
	project.materials[0] = 0;
	project.material_qty[0] = 100.0;
	project.paused = false;
	world.ws.construction_projects.push_back(project);

	const ogs::HousingMetrics m = ogs::housing::metrics(world.ws, index);
	REQUIRE(m.valid);

	// Estoque [100, 50, 25] = 175; 200 domicilios => deficit 25 (12.5%).
	CHECK(m.stock_units == Approx(175.0));
	CHECK(m.households == Approx(200.0));
	CHECK(m.deficit_units == Approx(25.0));
	CHECK(m.deficit_pct == Approx(25.0 / 200.0));
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(city.pop.stratum_people[s] == Approx(100.0));
	}

	// Demanda por padrao [120, 50, 30] com escala 1 (ancora 1000): o excesso
	// do alto (5) e do medio (5) desce para o popular => falta [25, 0, 0].
	CHECK(m.deficit_by_tier[ogs::TIER_POPULAR] == Approx(25.0));
	CHECK(m.deficit_by_tier[ogs::TIER_MEDIO] == Approx(0.0));
	CHECK(m.deficit_by_tier[ogs::TIER_ALTO] == Approx(0.0));
	CHECK(m.shelter_shortfall_units == Approx(25.0));

	// Preco/renda: renda mensal = 800 x 30 / 200 = 120; anual = 1440;
	// preco [1440, 2880, 5760] => [1, 2, 4].
	CHECK(m.price_to_income[ogs::TIER_POPULAR] == Approx(1.0));
	CHECK(m.price_to_income[ogs::TIER_MEDIO] == Approx(2.0));
	CHECK(m.price_to_income[ogs::TIER_ALTO] == Approx(4.0));

	// Abrigo (Maslow ON): 100 x (1 - pago/faturado) por quintil:
	// [0, 50, 100, 0, 20] => 170 pessoas sem abrigo completo.
	REQUIRE(m.shelter_unmet_available);
	CHECK(m.shelter_unmet_people == Approx(170.0));

	// Fatia da construcao de moradia na capacidade diaria do setor.
	CHECK(m.construction_capacity
		== Approx(ogs::kConstructionWorkerFloor
			* ogs::kConstructionValuePerWorkerDay));
	CHECK(m.construction_used == Approx(40.0));
	CHECK(m.construction_share == Approx(40.0 / 2000.0));
	CHECK(m.housing_stress == Approx(0.4));
	CHECK(m.informal_units == Approx(12.5));

	// Leitura pura e determinista: duas chamadas iguais e nenhum estado novo.
	const ogs::HousingMetrics again = ogs::housing::metrics(world.ws, index);
	CHECK(again.deficit_units == Approx(m.deficit_units));
	CHECK(again.shelter_unmet_people == Approx(m.shelter_unmet_people));
	CHECK(again.construction_share == Approx(m.construction_share));
}

TEST_CASE("moradia R7.0: sem dado urbano devolve ausencia explicita") {
	ogs::test::BlockWorld world("housing_1c.json");
	const std::size_t index = world.city_index("HOUSE");
	world.ws.housing.clear();
	const ogs::HousingMetrics empty = ogs::housing::metrics(world.ws, index);
	CHECK_FALSE(empty.valid);
	CHECK(empty.deficit_units == Approx(0.0));
	CHECK_FALSE(empty.shelter_unmet_available);

	// Cidade com CityHousing zerado (sem estoque) tambem e' ausencia.
	world.ws.housing.resize(world.ws.cities.size());
	const ogs::HousingMetrics zero = ogs::housing::metrics(world.ws, index);
	CHECK_FALSE(zero.valid);
}

TEST_CASE("moradia R7.0: Maslow OFF declara ausencia de shelter_unmet") {
	ogs::test::BlockWorld world("housing_1c.json");
	const std::size_t index = world.city_index("HOUSE");
	world.ws.people_rework.maslow = false;
	world.ws.people_rework.maslow_elasticity_valid = false;
	world.ws.people_rework.maslow_income_exponent_valid = false;
	const ogs::HousingMetrics m = ogs::housing::metrics(world.ws, index);
	REQUIRE(m.valid);
	CHECK_FALSE(m.shelter_unmet_available);
	// A falta de unidade continua publicada (nao e' proxy de sem-teto).
	CHECK(m.shelter_shortfall_units == Approx(25.0));
	CHECK(m.deficit_units == Approx(25.0));
}

TEST_CASE("moradia R7.0: agregado soma estoque/fluxos e pondera as medias") {
	ogs::test::BlockWorld world("housing_1c.json");
	const std::size_t index = world.city_index("HOUSE");
	const ogs::HousingMetrics a = ogs::housing::metrics(world.ws, index);
	REQUIRE(a.valid);
	ogs::HousingMetrics b = a;
	b.deficit_units = 75.0;
	b.households = 200.0;
	b.stock_units = 175.0;
	b.deficit_by_tier[ogs::TIER_POPULAR] = 75.0;
	b.shelter_shortfall_units = 75.0;
	b.informal_units = 7.5;
	b.housing_stress = 0.2;
	b.construction_used = 60.0;
	b.construction_capacity = 2000.0;
	b.price_to_income[ogs::TIER_POPULAR] = 3.0;
	b.shelter_unmet_people = 30.0;
	const std::vector<ogs::HousingMetrics> list{a, b};
	const ogs::HousingMetrics agg = ogs::housing::aggregate_metrics(list);
	REQUIRE(agg.valid);
	CHECK(agg.deficit_units == Approx(100.0));
	CHECK(agg.households == Approx(400.0));
	CHECK(agg.deficit_pct == Approx(100.0 / 400.0));
	CHECK(agg.deficit_by_tier[ogs::TIER_POPULAR] == Approx(100.0));
	CHECK(agg.informal_units == Approx(20.0));
	CHECK(agg.shelter_unmet_people == Approx(200.0));
	CHECK(agg.housing_stress == Approx((0.4 * 200.0 + 0.2 * 200.0) / 400.0));
	// a nao tem obra (used=0, capacity=2000); b tem 60/2000 => 60/4000.
	CHECK(agg.construction_share == Approx(60.0 / 4000.0));
	// Preco/renda do tier popular ponderado pelo estoque (100 cada):
	// (1 x 100 + 3 x 100) / 200 = 2.
	CHECK(agg.price_to_income[ogs::TIER_POPULAR] == Approx(2.0));

	// Sem nenhuma cidade valida => ausencia explicita.
	const std::vector<ogs::HousingMetrics> none{ogs::HousingMetrics{}};
	const ogs::HousingMetrics empty = ogs::housing::aggregate_metrics(none);
	CHECK_FALSE(empty.valid);
	CHECK_FALSE(empty.shelter_unmet_available);
}

TEST_CASE("moradia R7.1: EMA do historico converge e so atualiza com obrigacao") {
	ogs::Pop pop;
	pop.strata_ready = true;
	// Default neutro 0.5 em todos os quintis.
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(pop.stratum_credit_history[s] == Approx(0.5));
		pop.stratum_rent_bill[s] = 0.0;
		pop.stratum_rent_paid[s] = 0.0;
	}
	// Dia sem obrigacao em quintil algum: o historico nao muda.
	ogs::housing::update_credit_history(pop);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(pop.stratum_credit_history[s] == Approx(0.5));
	}

	// Q1 paga integralmente (on_time = 1); Q2 reserva e nao paga (0);
	// Q3/Q4/Q5 nao tem obrigacao (bill = 0), mesmo com paid > 0: nao mudam.
	pop.stratum_rent_bill[0] = 100.0;
	pop.stratum_rent_paid[0] = 100.0;
	pop.stratum_rent_bill[1] = 100.0;
	pop.stratum_rent_paid[1] = 0.0;
	pop.stratum_rent_paid[2] = 50.0;
	const double ratio = 89.0 / 90.0;
	double expected_bad = 0.5;
	double expected_good = 0.5;
	for (int day = 1; day <= 90; ++day) {
		ogs::housing::update_credit_history(pop);
		expected_good = 1.0 - (1.0 - expected_good) * ratio;
		expected_bad = expected_bad * ratio;
		if (day == 1 || day == 30 || day == 90) {
			CAPTURE(day);
			CHECK(pop.stratum_credit_history[0] == Approx(expected_good));
			CHECK(pop.stratum_credit_history[1] == Approx(expected_bad));
			CHECK(pop.stratum_credit_history[0] > 0.5);
			CHECK(pop.stratum_credit_history[1] < 0.5);
			for (int s = 2; s < ogs::kIncomeStrata; ++s) {
				CHECK(pop.stratum_credit_history[s] == Approx(0.5));
			}
		}
	}
	// Convergencia: apos 90 dias de pagamento integral h = 1 - 0.5*(89/90)^90.
	CHECK(pop.stratum_credit_history[0]
		== Approx(1.0 - 0.5 * std::pow(ratio, 90.0)));
	// Pagamento parcial: on_time = paid / bill (Q5 passa a 80% = sobe).
	pop.stratum_rent_bill[4] = 100.0;
	pop.stratum_rent_paid[4] = 80.0;
	ogs::housing::update_credit_history(pop);
	CHECK(pop.stratum_credit_history[4] == Approx(0.5 + (0.8 - 0.5) / 90.0));
	// Quintil fora da faixa nao e' tocado; valores sao clampados em 0..1.
	pop.stratum_credit_history[0] = 1.0;
	pop.stratum_rent_bill[0] = 100.0;
	pop.stratum_rent_paid[0] = 100.0;
	ogs::housing::update_credit_history(pop);
	CHECK(pop.stratum_credit_history[0] == Approx(1.0));
}

TEST_CASE("moradia R7.1: flag OFF mantem o historico constante 0.5") {
	{  // OFF: phase_housing nao toca o historico nem com aluguel pago/bill.
		ogs::test::BlockWorld world("housing_1c.json");
		world.ws.land.resize(world.ws.cities.size());
		world.ws.city_gov.resize(world.ws.cities.size());
		ogs::City& city = world.city("HOUSE");
		REQUIRE(city.pop.strata_ready);
		CHECK_FALSE(world.ws.housing_rating);
		world.core.phase_housing();
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			CAPTURE(s);
			CHECK(city.pop.stratum_credit_history[s] == Approx(0.5));
		}
	}
	{  // ON: atualiza cada quintil a partir de paid/bill da fixture.
		ogs::test::BlockWorld world("housing_1c.json");
		world.ws.land.resize(world.ws.cities.size());
		world.ws.city_gov.resize(world.ws.cities.size());
		world.ws.housing_rating = true;
		ogs::City& city = world.city("HOUSE");
		world.core.phase_housing();
		// Fixture: paid [100, 50, 0, 100, 80], bill [100 x 5].
		const double on_time[ogs::kIncomeStrata] = {
			1.0, 0.5, 0.0, 1.0, 0.8};
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			CAPTURE(s);
			CHECK(city.pop.stratum_credit_history[s]
				== Approx(0.5 + (on_time[s] - 0.5) / 90.0));
		}
	}
}

TEST_CASE("moradia R7.1: save roundtrip preserva o historico e v48 usa 0.5") {
	ogs::test::PocketWorld source;
	REQUIRE(!source.ws.cities.empty());
	const double values[ogs::kIncomeStrata] = {
		0.91, 0.62, 0.5, 0.27, 0.04};
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		source.ws.cities[0].pop.stratum_credit_history[s] = values[s];
	}
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(saved["cities"][0]["pop"]["strata"].has("credit_history"));
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CAPTURE(s);
		CHECK(double(saved["cities"][0]["pop"]["strata"]
			["credit_history"][s]) == Approx(values[s]));
	}

	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(!target.ws.cities.empty());
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CAPTURE(s);
		CHECK(target.ws.cities[0].pop.stratum_credit_history[s]
			== Approx(values[s]));
	}
	// O documento continua igual depois do round-trip (save_sha256).
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK(after == before);

	// Save v48 sem o campo (NIL/ausente): cada quintil nasce 0.5.
	ogs::save::Value legacy = saved;
	legacy["version"] = 48;
	legacy["cities"][0]["pop"]["strata"]["credit_history"] =
		ogs::save::Value();
	ogs::test::PocketWorld old;
	ogs::save::from_value(old.ws, old.core, legacy);
	REQUIRE(old.ws.active);
	REQUIRE(!old.ws.cities.empty());
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CAPTURE(s);
		CHECK(old.ws.cities[0].pop.stratum_credit_history[s]
			== Approx(0.5));
	}
}

TEST_CASE("moradia R7.1: rating monotono em renda/formalidade/historico/colchao e quintil") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_rating_world(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;

	const ogs::housing::CreditRating base =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	REQUIRE(base.valid);
	CHECK(base.rank_s == Approx(0.5));
	CHECK(base.inc == Approx(0.5));
	CHECK(base.formal == Approx(1.0));
	CHECK(base.history == Approx(0.5));
	CHECK(base.history_source == "none");
	CHECK(base.cushion == Approx(0.0));
	CHECK(base.score == Approx(55.0));
	CHECK(base.rating == "BB");

	// Renda relativa sobe => inc satura em 1 e o score sobe.
	pop.stratum_net_income[2] = 80.0;
	const ogs::housing::CreditRating richer =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(richer.inc == Approx(1.0));
	CHECK(richer.score > base.score);
	CHECK(richer.score == Approx(67.5));
	CHECK(richer.rating == "BBB");
	pop.stratum_net_income[2] = 40.0;

	// Formalidade: 50% informal reduz o score; voltar a 0 restaura.
	pop.informal_labor_share[2] = 0.5;
	const ogs::housing::CreditRating half_formal =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(half_formal.formal == Approx(0.5));
	CHECK(half_formal.score < base.score);
	CHECK(half_formal.score == Approx(45.0));
	pop.informal_labor_share[2] = 0.0;

	// Historico: subir 0.5 -> 0.9 sobe o score e declara fonte "rent".
	pop.stratum_credit_history[2] = 0.9;
	const ogs::housing::CreditRating good_history =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(good_history.history == Approx(0.9));
	CHECK(good_history.history_source == "rent");
	CHECK(good_history.score > base.score);
	CHECK(good_history.score == Approx(63.0));
	pop.stratum_credit_history[2] = 0.1;
	const ogs::housing::CreditRating bad_history =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(bad_history.score < base.score);
	pop.stratum_credit_history[2] = 0.5;

	// Colchao: metade do alvo (81 de 162) => cushion 0.5 e +5 no score;
	// alvo cheio => cushion 1 e +10.
	pop.stratum_savings[2] = ogs::port_to_money(81.0);
	const ogs::housing::CreditRating half_cushion =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(half_cushion.cushion == Approx(0.5));
	CHECK(half_cushion.score == Approx(60.0));
	pop.stratum_savings[2] = ogs::port_to_money(162.0);
	const ogs::housing::CreditRating full_cushion =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(full_cushion.cushion == Approx(1.0));
	CHECK(full_cushion.score == Approx(65.0));
	CHECK(full_cushion.rating == "BBB");
	pop.stratum_savings[2] = ogs::port_to_money(0.0);

	// Maslow OFF: 6 x reserva de comida de 30 d da o MESMO alvo (162) nesta
	// fixture sem categorias nao-alimentares.
	ogs::PeopleRework flags = world.ws.people_rework;
	flags.maslow = false;
	flags.maslow_elasticity_valid = false;
	flags.maslow_income_exponent_valid = false;
	world.core.set_people_rework(flags);
	pop.stratum_savings[2] = ogs::port_to_money(81.0);
	const ogs::housing::CreditRating off_half =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	CHECK(off_half.cushion == Approx(0.5));
	pop.stratum_savings[2] = ogs::port_to_money(0.0);
	flags.maslow = true;
	flags.maslow_elasticity_valid = true;
	flags.maslow_income_exponent_valid = true;
	world.core.set_people_rework(flags);

	// Quintil mais alto >= mais baixo com o resto igual (rank_s = s/4).
	const ogs::housing::CreditRating q1 =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	const ogs::housing::CreditRating q5 =
		ogs::housing::credit_rating(world.ws, world.core, index, 4);
	REQUIRE(q1.valid);
	REQUIRE(q5.valid);
	CHECK(q5.score >= q1.score);
	CHECK(q5.score - q1.score == Approx(25.0));
	for (int s = 1; s < ogs::kIncomeStrata; ++s) {
		const ogs::housing::CreditRating lo =
			ogs::housing::credit_rating(world.ws, world.core, index, s - 1);
		const ogs::housing::CreditRating hi =
			ogs::housing::credit_rating(world.ws, world.core, index, s);
		CAPTURE(s);
		REQUIRE(lo.valid);
		REQUIRE(hi.valid);
		CHECK(hi.score >= lo.score);
	}

	// Sem strata_ready ou sem populacao no quintil: ausencia honesta.
	ogs::test::BlockWorld empty("housing_1c.json");
	setup_rating_world(empty);
	empty.ws.cities[0].pop.strata_ready = false;
	const std::size_t empty_index = empty.city_index("HOUSE");
	CHECK_FALSE(ogs::housing::credit_rating(
		empty.ws, empty.core, empty_index, 0).valid);
	setup_rating_world(empty);
	empty.ws.cities[0].pop.stratum_people[0] = 0.0;
	CHECK_FALSE(ogs::housing::credit_rating(
		empty.ws, empty.core, empty_index, 0).valid);
}

TEST_CASE("moradia R7.1: cortes exatos A/BBB/BB/B/CCC em 80/65/50/35") {
	CHECK(std::string(ogs::housing::credit_rating_class(100.0)) == "A");
	CHECK(std::string(ogs::housing::credit_rating_class(80.0)) == "A");
	CHECK(std::string(ogs::housing::credit_rating_class(79.999)) == "BBB");
	CHECK(std::string(ogs::housing::credit_rating_class(65.0)) == "BBB");
	CHECK(std::string(ogs::housing::credit_rating_class(64.999)) == "BB");
	CHECK(std::string(ogs::housing::credit_rating_class(50.0)) == "BB");
	CHECK(std::string(ogs::housing::credit_rating_class(49.999)) == "B");
	CHECK(std::string(ogs::housing::credit_rating_class(35.0)) == "B");
	CHECK(std::string(ogs::housing::credit_rating_class(34.999)) == "CCC");
	CHECK(std::string(ogs::housing::credit_rating_class(0.0)) == "CCC");

	ogs::test::BlockWorld world("housing_1c.json");
	setup_rating_world(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Pop& pop = world.city("HOUSE").pop;

	// Q5 com tudo no maximo: 25 + 25 + 20 + 20 + 10 = 100 => A.
	pop.stratum_net_income[4] = 80.0;
	pop.informal_labor_share[4] = 0.0;
	pop.stratum_credit_history[4] = 1.0;
	pop.stratum_savings[4] = ogs::port_to_money(162.0);
	const ogs::housing::CreditRating top =
		ogs::housing::credit_rating(world.ws, world.core, index, 4);
	REQUIRE(top.valid);
	CHECK(top.score == Approx(100.0));
	CHECK(top.rating == "A");

	// Q1 tudo no minimo: 0 => CCC.
	pop.stratum_net_income[0] = 0.0;
	pop.informal_labor_share[0] = 1.0;
	pop.stratum_credit_history[0] = 0.0;
	pop.stratum_savings[0] = ogs::port_to_money(0.0);
	const ogs::housing::CreditRating bottom =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	REQUIRE(bottom.valid);
	CHECK(bottom.score == Approx(0.0));
	CHECK(bottom.rating == "CCC");

	// Q1 com inc/formal/colchao no maximo e history 0.5: score exato 65 => BBB.
	pop.stratum_net_income[0] = 80.0;
	pop.informal_labor_share[0] = 0.0;
	pop.stratum_credit_history[0] = 0.5;
	pop.stratum_savings[0] = ogs::port_to_money(162.0);
	const ogs::housing::CreditRating cutoff_bbb =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	REQUIRE(cutoff_bbb.valid);
	CHECK(cutoff_bbb.score == Approx(65.0));
	CHECK(cutoff_bbb.rating == "BBB");
	pop.stratum_credit_history[0] = 0.49;
	const ogs::housing::CreditRating below_bbb =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	CHECK(below_bbb.score < 65.0);
	CHECK(below_bbb.rating == "BB");
}

TEST_CASE("moradia R7.1: rating deterministico em 100 chamadas e em dias iguais") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_rating_world(world);
	const std::size_t index = world.city_index("HOUSE");
	const ogs::housing::CreditRating first =
		ogs::housing::credit_rating(world.ws, world.core, index, 2);
	REQUIRE(first.valid);
	for (int call = 0; call < 100; ++call) {
		CAPTURE(call);
		const ogs::housing::CreditRating again =
			ogs::housing::credit_rating(world.ws, world.core, index, 2);
		CHECK(again.valid == first.valid);
		CHECK(again.score == first.score);
		CHECK(again.rating == first.rating);
		CHECK(again.rank_s == first.rank_s);
		CHECK(again.inc == first.inc);
		CHECK(again.formal == first.formal);
		CHECK(again.history == first.history);
		CHECK(again.cushion == first.cushion);
	}

	// Dois "dias" iguais em dois mundos identicos (phase_housing atualiza o
	// historico com o aluguel da fixture) produzem o MESMO rating.
	ogs::test::BlockWorld a("housing_1c.json");
	ogs::test::BlockWorld b("housing_1c.json");
	setup_rating_world(a);
	setup_rating_world(b);
	a.ws.housing_rating = true;
	b.ws.housing_rating = true;
	a.ws.land.resize(a.ws.cities.size());
	a.ws.city_gov.resize(a.ws.cities.size());
	b.ws.land.resize(b.ws.cities.size());
	b.ws.city_gov.resize(b.ws.cities.size());
	a.core.phase_housing();
	b.core.phase_housing();
	const std::size_t ai = a.city_index("HOUSE");
	const std::size_t bi = b.city_index("HOUSE");
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CAPTURE(s);
		const ogs::housing::CreditRating ra =
			ogs::housing::credit_rating(a.ws, a.core, ai, s);
		const ogs::housing::CreditRating rb =
			ogs::housing::credit_rating(b.ws, b.core, bi, s);
		REQUIRE(ra.valid);
		REQUIRE(rb.valid);
		CHECK(ra.score == rb.score);
		CHECK(ra.rating == rb.rating);
		CHECK(ra.history == rb.history);
	}
}

TEST_CASE("moradia R7.1: flag OFF nao produz linhas de rating no status") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_rating_world(world);
	const std::size_t index = world.city_index("HOUSE");

	// OFF (default): ausencia de chaves — o coletor do status devolve vazio.
	REQUIRE_FALSE(world.ws.housing_rating);
	CHECK(ogs::housing::credit_ratings(
		world.ws, world.core, index).empty());

	// ON: 5 linhas validas, score 0..100, classe A..CCC, historico neutro.
	world.ws.housing_rating = true;
	const std::vector<ogs::housing::CreditRating> rows =
		ogs::housing::credit_ratings(world.ws, world.core, index);
	REQUIRE(rows.size() == ogs::kIncomeStrata);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		const ogs::housing::CreditRating& row = rows[static_cast<std::size_t>(s)];
		CAPTURE(s);
		CHECK(row.valid);
		CHECK(row.stratum == s);
		CHECK(row.score >= 0.0);
		CHECK(row.score <= 100.0);
		CHECK((row.rating == "A" || row.rating == "BBB"
			|| row.rating == "BB" || row.rating == "B"
			|| row.rating == "CCC"));
		CHECK(row.history == Approx(0.5));
		CHECK(row.history_source == "none");
	}

	// Cidade sem dado urbano com a flag ON continua sem linhas (null no status).
	ogs::test::BlockWorld no_urban("housing_1c.json");
	setup_rating_world(no_urban);
	no_urban.ws.housing_rating = true;
	no_urban.ws.housing.clear();
	const std::size_t no_index = no_urban.city_index("HOUSE");
	CHECK(ogs::housing::credit_ratings(
		no_urban.ws, no_urban.core, no_index).empty());
}

TEST_CASE("moradia R7.2: formula exata do cap rate efetivo e preco por deficit") {
	// Funcoes puras da secao 4.2.
	CHECK(ogs::housing::effective_cap_rate(0.0)
		== Approx(ogs::kUrbanCapRate));
	CHECK(ogs::housing::effective_cap_rate(0.25)
		== Approx(ogs::kUrbanCapRate
			/ (1.0 + ogs::kHousingScarcityCapSlope * 0.25)));
	CHECK(ogs::housing::effective_cap_rate(1.0)
		== Approx(ogs::kUrbanCapRate
			/ (1.0 + ogs::kHousingScarcityCapSlope * 1.0)));
	// Piso do cap rate: deficit_pct alto o bastante para a curva cruzar 0.03
	// (a fase/status clampeia o pct em 0..1; o piso e' guarda da formula).
	CHECK(ogs::housing::effective_cap_rate(2.0)
		== Approx(ogs::kHousingCapRateFloor));
	CHECK(ogs::housing::effective_cap_rate(10.0)
		== Approx(ogs::kHousingCapRateFloor));

	// Formula exata com a flag ON (preco derivado diario na leitura/publicacao):
	// preco = rent*12/cap quando abaixo do teto preco/renda. Renda alta
	// (12000/dia => 1800/mes por domicilio, 21600/ano; teto 8x = 172800) para o
	// teto nao morder aqui.
	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.housing_market = true;
	world.ws.cadence.monthly_period = 1;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	ogs::City& city = world.city("HOUSE");
	city.pop.disposable = ogs::port_to_money(12000.0);
	world.core.phase_housing();

	const std::size_t index = world.city_index("HOUSE");
	const ogs::CityHousing& house = world.ws.housing[index];
	double stock_after = 0.0;
	for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
			stock_after += house.units[density][tier];
		}
	}
	const double deficit_units = std::max(0.0, 200.0 - stock_after);
	const double deficit_pct = std::clamp(
		deficit_units / std::max(1.0, 200.0), 0.0, 1.0);
	const double cap = ogs::housing::effective_cap_rate(deficit_pct);
	const double income_year = 1800.0 * 12.0;
	CHECK(deficit_units == Approx(25.0 + 175.0
		* ogs::kUrbanDepreciationPerYear / 365.0));
	REQUIRE(cap == Approx(ogs::kUrbanCapRate
		/ (1.0 + ogs::kHousingScarcityCapSlope * deficit_pct)));
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(m.valid);
	CHECK(m.cap_rate_effective == Approx(cap));
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		// R7.2 (correcao pos-sonda): o preco ON e' derivado na leitura/
		// publicacao (`market_metrics`), nao estado persistido.
		const double expected = std::min(house.rent[tier] * 12.0 / cap,
			ogs::kHousingPriceIncomeMax * income_year);
		CHECK(m.price[tier] == Approx(expected));
		CHECK(m.price[tier] == Approx(house.rent[tier] * 12.0 / cap));
		CHECK(m.price[tier] <= ogs::kHousingPriceIncomeMax * income_year);
		CHECK(m.price_to_income[tier]
			== Approx(m.price[tier] / income_year));
		// O estado legado (`house.price`) segue rent*12/kUrbanCapRate.
		CHECK(house.price[tier] == Approx(house.rent[tier] * 12.0
			/ ogs::kUrbanCapRate));
	}
}

TEST_CASE("moradia R7.2: deficit zero mantem cap rate legado e preco igual ao legado") {
	// Estoque acima dos domicilios (210 > 200; depois da depreciacao de um
	// tick ainda > 200) => deficit_units 0 => cap_rate_eff = kUrbanCapRate.
	ogs::test::BlockWorld legacy("housing_1c.json");
	legacy.ws.housing_market = false;
	legacy.ws.cadence.monthly_period = 1;
	legacy.ws.land.resize(legacy.ws.cities.size());
	legacy.ws.city_gov.resize(legacy.ws.cities.size());
	ogs::City& legacy_city = legacy.city("HOUSE");
	legacy_city.pop.disposable = ogs::port_to_money(8000.0);
	legacy.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = 130.0;
	legacy.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = 50.0;
	legacy.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = 30.0;
	legacy.core.phase_housing();

	ogs::test::BlockWorld market("housing_1c.json");
	market.ws.housing_market = true;
	market.ws.cadence.monthly_period = 1;
	market.ws.land.resize(market.ws.cities.size());
	market.ws.city_gov.resize(market.ws.cities.size());
	ogs::City& market_city = market.city("HOUSE");
	market_city.pop.disposable = ogs::port_to_money(8000.0);
	market.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = 130.0;
	market.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = 50.0;
	market.ws.housing[0].units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = 30.0;
	market.core.phase_housing();

	const std::size_t index = market.city_index("HOUSE");
	const ogs::CityHousing& house = market.ws.housing[index];
	const ogs::housing::HousingMarketMetrics metrics =
		ogs::housing::market_metrics(market.ws, index);
	REQUIRE(metrics.valid);
	CHECK(metrics.deficit_pct == Approx(0.0));
	CHECK(metrics.cap_rate_effective == Approx(ogs::kUrbanCapRate));
	// Preco derivado ON = preco legado (cap rate base) nos tres tiers;
	// o estado legado tambem segue igual ao OFF.
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(house.rent[tier]
			== Approx(legacy.ws.housing[0].rent[tier]));
		CHECK(house.price[tier]
			== Approx(legacy.ws.housing[0].price[tier]));
		CHECK(house.price[tier] == Approx(house.rent[tier] * 12.0
			/ ogs::kUrbanCapRate));
		CHECK(metrics.price[tier] == Approx(house.price[tier]));
	}
}

TEST_CASE("moradia R7.2: teto preco/renda de 8x nunca e' ultrapassado") {
	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.housing_market = true;
	world.ws.cadence.monthly_period = 1;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	// Fixture original: renda anual = (800*30/200)*12 = 1440; o aluguel
	// popular/superior depois do fechamento gera price/cap acima de 8x renda.
	world.core.phase_housing();
	const std::size_t index = world.city_index("HOUSE");
	const ogs::CityHousing& house = world.ws.housing[index];
	const double income_year = (800.0 * 30.0 / 200.0) * 12.0;
	const double cap_price_cap = ogs::kHousingPriceIncomeMax * income_year;
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(m.valid);
	bool capped = false;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(m.price[tier] <= cap_price_cap + 1e-9);
		CHECK(m.price_to_income[tier] <= ogs::kHousingPriceIncomeMax + 1e-9);
		if (house.rent[tier] * 12.0 / m.cap_rate_effective
				> cap_price_cap + 1e-6) {
			capped = true;
			CHECK(m.price[tier] == Approx(cap_price_cap));
		}
		// Estado legado (fluxos) segue rent*12/kUrbanCapRate.
		CHECK(house.price[tier] == Approx(house.rent[tier] * 12.0
			/ ogs::kUrbanCapRate));
	}
	CHECK(capped);
	// Funcao pura: aluguel enorme com renda pequena fica no teto 8x.
	CHECK(ogs::housing::market_unit_price(10000.0, 0.05, 1000.0)
		== Approx(ogs::kHousingPriceIncomeMax * 1000.0));
	CHECK(ogs::housing::market_unit_price(10.0, 0.05, 1000.0)
		== Approx(10.0 * 12.0 / 0.05));
}

TEST_CASE("moradia R7.2: flag OFF mantem preco legado e coletor sem metricas") {
	// O contrato de STATUS real (`get_urban_city`/`get_region_status`/
	// `get_status` com ausencia das chaves novas e `price` legado) e testado no
	// headless Godot em `tools/housing_market_status_test.gd`: este executavel
	// linka so `opengs_sim`, sem godot-cpp. Aqui fica a parte do coletor/fase.
	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.cadence.monthly_period = 1;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	REQUIRE_FALSE(world.ws.housing_market);
	world.core.phase_housing();
	const std::size_t index = world.city_index("HOUSE");
	const ogs::CityHousing& house = world.ws.housing[index];
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		// Preco legado exato: aluguel x 12 / kUrbanCapRate.
		CHECK(house.price[tier] == house.rent[tier] * 12.0
			/ ogs::kUrbanCapRate);
	}
	// OFF: o coletor devolve invalido (status sem as chaves; agregacao idem).
	CHECK_FALSE(ogs::housing::market_metrics(world.ws, index).valid);
	CHECK_FALSE(ogs::housing::aggregate_market_metrics(
		world.ws, {index}).valid);

	// A flag ON publica as metricas por cidade (cap rate e preco/renda) e o
	// preco derivado ja respeita o teto na publicacao.
	world.ws.housing_market = true;
	world.core.phase_housing();
	const ogs::housing::HousingMarketMetrics on =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(on.valid);
	CHECK(on.cap_rate_effective >= ogs::kHousingCapRateFloor);
	CHECK(on.cap_rate_effective <= ogs::kUrbanCapRate);
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(on.price_to_income[tier] <= ogs::kHousingPriceIncomeMax + 1e-9);
		CHECK(world.ws.housing[index].price[tier]
			== Approx(world.ws.housing[index].rent[tier] * 12.0
				/ ogs::kUrbanCapRate));
	}
	// Agregacao de 1 cidade reproduz exatamente a cidade (mesma massa).
	const ogs::housing::HousingMarketMetrics agg =
		ogs::housing::aggregate_market_metrics(world.ws, {index});
	REQUIRE(agg.valid);
	CHECK(agg.deficit_pct == Approx(on.deficit_pct));
	CHECK(agg.cap_rate_effective == Approx(on.cap_rate_effective));
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(agg.price[tier] == Approx(on.price[tier]));
		CHECK(agg.price_to_income[tier]
			== Approx(on.price_to_income[tier]));
	}
}

TEST_CASE("moradia R7.2: ON recalcula preco todo dia mesmo sem fechamento mensal") {
	// Correcao pos-sonda: com a flag ON o preco e' derivado DIARIO. A cidade
	// (indice 0) no dia 1 ainda NAO fechou o mes (cadence 30 d => dia 0), mas
	// o teto 8x ja vale no primeiro dia; OFF segue com o preco legado.
	ogs::test::BlockWorld off("housing_1c.json");
	off.ws.housing_market = false;
	off.ws.cadence.monthly_period = 30;
	off.ws.day = 1;
	off.ws.land.resize(off.ws.cities.size());
	off.ws.city_gov.resize(off.ws.cities.size());
	double rent_before[ogs::TIER_COUNT] = {};
	double price_before[ogs::TIER_COUNT] = {};
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		rent_before[tier] = off.ws.housing[0].rent[tier];
		price_before[tier] = off.ws.housing[0].price[tier];
	}
	off.core.phase_housing();

	ogs::test::BlockWorld on("housing_1c.json");
	on.ws.housing_market = true;
	on.ws.cadence.monthly_period = 30;
	on.ws.day = 1;
	on.ws.land.resize(on.ws.cities.size());
	on.ws.city_gov.resize(on.ws.cities.size());
	on.core.phase_housing();

	const std::size_t index = on.city_index("HOUSE");
	REQUIRE_FALSE(ogs::cadence_due(on.ws.day, index, 30));
	const ogs::CityHousing& house_off = off.ws.housing[index];
	const ogs::CityHousing& house_on = on.ws.housing[index];
	const double households = 200.0;
	double stock = 0.0;
	for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
			stock += house_on.units[density][tier];
		}
	}
	const double deficit_pct = std::clamp(
		std::max(0.0, households - stock) / households, 0.0, 1.0);
	const double cap = ogs::housing::effective_cap_rate(deficit_pct);
	const double income_year = (800.0 * 30.0 / households) * 12.0;
	const double teto = ogs::kHousingPriceIncomeMax * income_year;
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(on.ws, index);
	REQUIRE(m.valid);
	CHECK(m.cap_rate_effective == Approx(cap));
	bool capped = false;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		// Mes sem fechar: aluguel identico OFF x ON (nao houve reajuste mensal).
		CHECK(house_on.rent[tier] == Approx(house_off.rent[tier]));
		CHECK(house_off.rent[tier] == Approx(rent_before[tier]));
		// Estado legado (fluxos) fica exatamente como estava nos dois lados.
		CHECK(house_off.price[tier] == Approx(price_before[tier]));
		CHECK(house_on.price[tier] == Approx(price_before[tier]));
		// ON: preco derivado diario pela formula do 4.2 (aluguel, deficit e
		// renda correntes), com o teto 8x valendo desde o d1.
		const double expected = std::min(
			house_on.rent[tier] * 12.0 / cap, teto);
		CHECK(m.price[tier] == Approx(expected));
		CHECK(m.price[tier] <= teto + 1e-9);
		CHECK(m.price_to_income[tier]
			<= ogs::kHousingPriceIncomeMax + 1e-9);
		if (house_on.rent[tier] * 12.0 / cap > teto + 1e-6) {
			capped = true;
			CHECK(m.price[tier] == Approx(teto));
		}
	}
	CHECK(capped);
	// Preco nao move dinheiro: poupanca identica OFF x ON.
	CHECK(ogs::port_to_double(on.ws.cities[index].pop.savings)
		== Approx(ogs::port_to_double(off.ws.cities[index].pop.savings)));
}

TEST_CASE("moradia R7.2: renda zero respeita o teto 8x e publica preco 0") {
	// Formula exata da secao 4.2: price = min(rent*12/cap_rate_eff, 8*renda).
	// Renda anual 0 => teto 0 => preco 0 (nunca foge para o valor sem teto).
	CHECK(ogs::housing::market_unit_price(120.0, 0.05, 0.0)
		== Approx(0.0));
	CHECK(ogs::housing::market_unit_price(10000.0, 0.03, 0.0)
		== Approx(0.0));
	CHECK(ogs::housing::market_unit_price(0.0, 0.05, 0.0)
		== Approx(0.0));

	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.housing_market = true;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	ogs::City& city = world.city("HOUSE");
	city.pop.disposable = ogs::port_to_money(0.0);
	const std::size_t index = world.city_index("HOUSE");
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(m.valid);
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(m.price[tier] == Approx(0.0));
		CHECK(m.price_to_income[tier] == Approx(0.0));
		CHECK(m.price[tier]
			<= ogs::kHousingPriceIncomeMax * 0.0 + 1e-9);
	}
	// O agregado R7.0 que deriva de `price` tambem zera no caso de renda zero.
	const ogs::HousingMetrics hm = ogs::housing::metrics(world.ws, index);
	REQUIRE(hm.valid);
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(hm.price_to_income[tier] == Approx(0.0));
	}
	// Agregacao por regiao/nacao mantem preco e preco/renda zerados.
	const ogs::housing::HousingMarketMetrics agg =
		ogs::housing::aggregate_market_metrics(world.ws, {index});
	REQUIRE(agg.valid);
	CHECK(agg.cap_rate_effective == Approx(m.cap_rate_effective));
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(agg.price[tier] == Approx(0.0));
		CHECK(agg.price_to_income[tier] == Approx(0.0));
	}
}

TEST_CASE("moradia R7.2: preco nao fica abaixo do custo de construcao no cenario de teste") {
	// A secao 4.2 nao define piso de custo na formula; o teste da spec e' a
	// propriedade no cenario em que o teto 8x nao morde (renda alta): com
	// cap_rate_eff <= kUrbanCapRate o preco pela formula e'
	// rent*12/cap_rate_eff >= rent*12/0.05 = 240*rent, acima do custo de
	// construcao por unidade (rent*12*6 + terra <= 0.45*rent*12/0.05 =>
	// 180*rent no pior caso). A terra entra com preco positivo e alto para o
	// componente de lote valer o teto da kHousingLandShareMax.
	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.housing_market = true;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	ogs::City& city = world.city("HOUSE");
	city.pop.disposable = ogs::port_to_money(12000.0);
	world.ws.land[0].land_price[ogs::ZONE_RES] = 1.0e9;
	const std::size_t index = world.city_index("HOUSE");
	const ogs::CityHousing& house = world.ws.housing[index];
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(m.valid);
	const double income_year = (12000.0 * 30.0 / 200.0) * 12.0;
	const double teto = ogs::kHousingPriceIncomeMax * income_year;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		const double formula = house.rent[tier] * 12.0
			/ m.cap_rate_effective;
		// Cenario honesto: o teto 8x nao morde em nenhum tier.
		REQUIRE(formula <= teto + 1e-9);
		CHECK(m.price[tier] == Approx(formula));
		CHECK(m.price[tier] <= teto + 1e-9);
		CHECK(m.price_to_income[tier]
			<= ogs::kHousingPriceIncomeMax + 1e-9);
		for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
			CAPTURE(density);
			const double cost = ogs::housing::build_cost_unit(
				world.ws, index, density, tier);
			REQUIRE(cost > 0.0);
			CHECK(m.price[tier] >= cost);
		}
	}
}

TEST_CASE("moradia R7.2: cidade sem dado urbano nao publica preco") {
	ogs::test::BlockWorld world("housing_1c.json");
	world.ws.housing_market = true;
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	const std::size_t index = world.city_index("HOUSE");
	// Sem bloco de moradia (indice fora de ws.housing).
	world.ws.housing.clear();
	world.core.phase_housing();
	CHECK_FALSE(ogs::housing::market_metrics(world.ws, index).valid);

	// Cidade com CityHousing zerado (estoque zero): sem preco, ausencia.
	world.ws.housing.resize(world.ws.cities.size());
	world.ws.housing[index].price[ogs::TIER_POPULAR] = 0.0;
	world.core.phase_housing();
	CHECK_FALSE(ogs::housing::market_metrics(world.ws, index).valid);
	CHECK(world.ws.housing[index].price[ogs::TIER_POPULAR] == Approx(0.0));
}

TEST_CASE("moradia R7.3: venda a vista conserva money_total exato em ticks e muda posse/tenure") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_cash_sale_world(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	ogs::CityHousing& house = world.ws.housing[index];

	const ogs::housing::HousingMarketMetrics market =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(market.valid);
	const double price = market.price[ogs::TIER_POPULAR];
	REQUIRE(price > 0.0);
	const ogs::Money price_money = ogs::port_to_money(price);
	const double cushion = ogs::housing::household_cushion_target(
		world.ws, world.core, index, 0);
	REQUIRE(cushion > 0.0);
	const ogs::Money cushion_money = ogs::port_to_money(cushion);
	pop.stratum_savings[0] = price_money + cushion_money
		+ ogs::port_to_money(100.0);
	pop.savings = ogs::household_savings_sum(pop);

	const ogs::Money savings_before = pop.stratum_savings[0];
	const ogs::Money firm_before = city.firm_cash;
	const std::int64_t total_before = world.core.money_total_ticks();
	const double rent_before = house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT];
	const double own_before = house.tenure[ogs::TIER_POPULAR][ogs::TENURE_OWN];
	const double share_house_before = house.owner_share[ogs::OWNER_HOUSEHOLD];
	const double due_before = ogs::housing::daily_rent_obligation(
		world.ws, index);

	const int sold = ogs::housing::cash_sales_month(
		world.ws, world.core, index);
	CHECK(sold == 1);

	// Soma-zero em ticks: debito e credito usam o MESMO Money.
	CHECK(pop.stratum_savings[0] == savings_before - price_money);
	CHECK(city.firm_cash == firm_before + price_money);
	CHECK(world.core.money_total_ticks() == total_before);
	CHECK(pop.savings == ogs::household_savings_sum(pop));

	// Posse por unidade/tier e owner_share recomputado em unidades.
	CHECK(house.dry_sales == 1);
	CHECK(house.dry_sale_value == price_money);
	CHECK(house.owner_units[ogs::TIER_POPULAR][ogs::OWNER_FIRM]
		== Approx(99.0));
	CHECK(house.owner_units[ogs::TIER_POPULAR][ogs::OWNER_HOUSEHOLD]
		== Approx(1.0));
	CHECK(house.owner_units[ogs::TIER_MEDIO][ogs::OWNER_FIRM]
		== Approx(50.0));
	double share_sum = 0.0;
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		share_sum += house.owner_share[owner];
	}
	CHECK(share_sum == Approx(1.0));
	CHECK(house.owner_share[ogs::OWNER_HOUSEHOLD] > share_house_before);
	CHECK(house.owner_share[ogs::OWNER_HOUSEHOLD] - share_house_before
		== Approx(1.0 / 175.0));

	// Tenure: RENT cede a OWN na fracao comprada (tier e quintil).
	const double delta = 1.0 / 100.0;
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		== Approx(rent_before - delta));
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_OWN]
		== Approx(own_before + delta));
	CHECK(pop.stratum_tenure[0][ogs::TENURE_RENT]
		== Approx(1.0 - delta));
	CHECK(pop.stratum_tenure[0][ogs::TENURE_OWN] == Approx(delta));

	// O comprador para de pagar o aluguel daquela unidade: a obrigacao
	// diaria cai exatamente 1 unidade de aluguel / 30 (bill ainda morde).
	const double due_after = ogs::housing::daily_rent_obligation(
		world.ws, index);
	CHECK(due_after < due_before);
	CHECK(due_before - due_after
		== Approx(house.rent[ogs::TIER_POPULAR] / 30.0));
}

TEST_CASE("moradia R7.3: elegibilidade exige poupanca acima do colchao e recusa e' contada") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_cash_sale_world(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	ogs::CityHousing& house = world.ws.housing[index];

	const ogs::housing::HousingMarketMetrics market =
		ogs::housing::market_metrics(world.ws, index);
	REQUIRE(market.valid);
	const double price = market.price[ogs::TIER_POPULAR];
	REQUIRE(price > 0.0);
	const ogs::Money price_money = ogs::port_to_money(price);
	const double cushion = ogs::housing::household_cushion_target(
		world.ws, world.core, index, 0);
	REQUIRE(cushion > 0.0);
	const ogs::Money cushion_money = ogs::port_to_money(cushion);

	// 1 tick abaixo de preco + colchao: recusa contada, nada muda.
	pop.stratum_savings[0] = price_money + cushion_money
		- ogs::Money::from_ticks(1);
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::Money savings_before = pop.stratum_savings[0];
	const ogs::Money firm_before = city.firm_cash;
	const std::int64_t total_before = world.core.money_total_ticks();
	const double rent_before = house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT];
	CHECK(ogs::housing::cash_sales_month(world.ws, world.core, index) == 0);
	CHECK(house.dry_sales == 0);
	CHECK(house.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_SAVINGS] == 1);
	CHECK(house.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_STOCK] == 0);
	CHECK(pop.stratum_savings[0] == savings_before);
	CHECK(city.firm_cash == firm_before);
	CHECK(world.core.money_total_ticks() == total_before);
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		== Approx(rent_before));
	CHECK(house.owner_units[ogs::TIER_POPULAR][ogs::OWNER_HOUSEHOLD]
		== Approx(0.0));

	// Exatamente preco + colchao: elegivel; o colchao fica intocado em ticks.
	pop.stratum_savings[0] = price_money + cushion_money;
	pop.savings = ogs::household_savings_sum(pop);
	const std::int64_t total_second_before =
		world.core.money_total_ticks();
	CHECK(ogs::housing::cash_sales_month(world.ws, world.core, index) == 1);
	CHECK(pop.stratum_savings[0] == cushion_money);
	CHECK(city.firm_cash == firm_before + price_money);
	CHECK(world.core.money_total_ticks() == total_second_before);
}

TEST_CASE("moradia R7.3: aluguel para e rateio de owner_share muda coerente (soma-zero)") {
	ogs::test::BlockWorld on("housing_1c.json");
	ogs::test::BlockWorld off("housing_1c.json");
	setup_cash_sale_world(on);
	setup_cash_sale_world(off);
	off.ws.housing_credit = false;
	const std::size_t index = on.city_index("HOUSE");
	ogs::City& city_on = on.city("HOUSE");
	ogs::CityHousing& house_on = on.ws.housing[index];
	ogs::CityHousing& house_off = off.ws.housing[index];

	const ogs::housing::HousingMarketMetrics market =
		ogs::housing::market_metrics(on.ws, index);
	REQUIRE(market.valid);
	const ogs::Money price_money =
		ogs::port_to_money(market.price[ogs::TIER_POPULAR]);
	const ogs::Money cushion_money = ogs::port_to_money(
		ogs::housing::household_cushion_target(on.ws, on.core, index, 0));
	for (ogs::test::BlockWorld* world : {&on, &off}) {
		world->city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		world->city("HOUSE").pop.savings = ogs::household_savings_sum(
			world->city("HOUSE").pop);
	}
	CHECK(city_on.pop.stratum_savings[0]
		> price_money + cushion_money);
	REQUIRE(ogs::housing::cash_sales_month(on.ws, on.core, index) == 1);

	// Depois da venda o comprador deve menos aluguel que o controle.
	const double due_on = ogs::housing::daily_rent_obligation(on.ws, index);
	const double due_off = ogs::housing::daily_rent_obligation(off.ws, index);
	CHECK(due_on < due_off);

	// phase_housing fora do fechamento mensal: so' o pagamento do aluguel.
	for (ogs::test::BlockWorld* world : {&on, &off}) {
		world->ws.cadence.monthly_period = 30;
		world->ws.day = 1;
	}
	const std::int64_t total_on_before = on.core.money_total_ticks();
	const std::int64_t total_off_before = off.core.money_total_ticks();
	on.core.phase_housing();
	off.core.phase_housing();
	CHECK(on.core.money_total_ticks() == total_on_before);
	CHECK(off.core.money_total_ticks() == total_off_before);

	// Fatia de dono muda coerente: a familia dona passa a receber aluguel
	// (rent_income_next) e o total debitado dos quintis é menor (a unidade
	// vendida deixou de alugar).
	CHECK(house_on.owner_share[ogs::OWNER_HOUSEHOLD] > 0.0);
	CHECK(house_off.owner_share[ogs::OWNER_HOUSEHOLD] == Approx(0.0));
	double share_sum_on = 0.0;
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		share_sum_on += house_on.owner_share[owner];
	}
	CHECK(share_sum_on == Approx(1.0));
	CHECK(house_on.rent_households_month > house_off.rent_households_month);
	CHECK(house_on.rent_households_month > 0.0);
	CHECK(house_on.rent_paid_today < house_off.rent_paid_today);
	CHECK(house_on.rent_redirected.ticks > 0);
	CHECK(house_off.rent_redirected.ticks == 0);
	CHECK(house_on.rent_redirected.to_units_double()
		== Approx(house_on.rent_households_month));
}

TEST_CASE("moradia R7.3: flag OFF nao muda nenhum fluxo (OFF bit a bit)") {
	ogs::test::BlockWorld a("housing_1c.json");
	ogs::test::BlockWorld b("housing_1c.json");
	setup_cash_sale_world(a);
	setup_cash_sale_world(b);
	a.ws.housing_credit = false;  // OFF com market+rating ON (pre-requisitos)
	b.ws.housing_credit = false;
	b.ws.housing_market = false;
	b.ws.housing_rating = false;
	for (ogs::test::BlockWorld* world : {&a, &b}) {
		world->ws.cadence.monthly_period = 1;
		world->ws.day = 0;
		world->city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		world->city("HOUSE").pop.savings = ogs::household_savings_sum(
			world->city("HOUSE").pop);
	}
	const std::size_t index = a.city_index("HOUSE");
	const ogs::CityHousing& house_a = a.ws.housing[index];
	double initial_units[ogs::TIER_COUNT][ogs::OWNER_COUNT] = {};
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			initial_units[tier][owner] = house_a.owner_units[tier][owner];
		}
	}
	const double rent_house_initial = house_a.owner_share[ogs::OWNER_HOUSEHOLD];
	const double tenure_rent_initial =
		house_a.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT];
	const double stratum_rent_initial =
		a.city("HOUSE").pop.stratum_tenure[0][ogs::TENURE_RENT];
	const std::int64_t total_a_before = a.core.money_total_ticks();
	const std::int64_t total_b_before = b.core.money_total_ticks();

	// Com a flag OFF a venda direta e' no-op.
	CHECK(ogs::housing::cash_sales_month(a.ws, a.core, index) == 0);
	CHECK(a.core.money_total_ticks() == total_a_before);

	a.core.phase_housing();
	b.core.phase_housing();
	CHECK(a.core.money_total_ticks() == total_a_before);
	CHECK(b.core.money_total_ticks() == total_b_before);
	CHECK(a.core.money_total_ticks() == b.core.money_total_ticks());

	const ogs::City& city_a = a.city("HOUSE");
	const ogs::City& city_b = b.city("HOUSE");
	CHECK(ogs::port_to_double(city_a.firm_cash)
		== Approx(ogs::port_to_double(city_b.firm_cash)));
	CHECK(ogs::port_to_double(city_a.pop.savings)
		== Approx(ogs::port_to_double(city_b.pop.savings)));
	CHECK(house_a.rent_paid_today
		== Approx(b.ws.housing[index].rent_paid_today));
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		CHECK(house_a.tenure[tier][ogs::TENURE_RENT]
			== Approx(b.ws.housing[index].tenure[tier][ogs::TENURE_RENT]));
		CHECK(house_a.tenure[tier][ogs::TENURE_OWN]
			== Approx(b.ws.housing[index].tenure[tier][ogs::TENURE_OWN]));
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			CAPTURE(owner);
			CHECK(house_a.owner_units[tier][owner]
				== Approx(initial_units[tier][owner]));
		}
	}
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		CAPTURE(owner);
		CHECK(house_a.owner_share[owner]
			== Approx(b.ws.housing[index].owner_share[owner]));
	}
	CHECK(house_a.owner_share[ogs::OWNER_HOUSEHOLD]
		== Approx(rent_house_initial));
	CHECK(house_a.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		== Approx(tenure_rent_initial));
	CHECK(city_a.pop.stratum_tenure[0][ogs::TENURE_RENT]
		== Approx(stratum_rent_initial));
	CHECK(house_a.dry_sales == 0);
	for (int reason = 0; reason < ogs::HOUSING_SALE_REFUSAL_COUNT; ++reason) {
		CHECK(house_a.dry_sale_refusals[reason] == 0);
	}
	CHECK(house_a.dry_sale_value.ticks == 0);
	CHECK(house_a.rent_redirected.ticks == 0);
}

TEST_CASE("moradia R7.3: save v50 preserva posse; load v48/v49 sem os campos = default") {
	ogs::test::PocketWorld source;
	REQUIRE(!source.ws.cities.empty());
	source.ws.land.assign(source.ws.cities.size(), ogs::CityLand{});
	source.ws.housing.assign(source.ws.cities.size(), ogs::CityHousing{});
	source.ws.city_gov.assign(source.ws.cities.size(), ogs::CityGov{});
	ogs::CityHousing& house = source.ws.housing[0];
	house.units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = 10.0;
	house.units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = 5.0;
	house.units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = 2.0;
	house.owner_share[ogs::OWNER_HOUSEHOLD] = 0.25;
	house.owner_share[ogs::OWNER_FIRM] = 0.65;
	house.owner_share[ogs::OWNER_GOVERNMENT] = 0.10;
	house.tenure[ogs::TIER_POPULAR][ogs::TENURE_OWN] = 0.5;
	house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT] = 0.4;
	house.tenure[ogs::TIER_POPULAR][ogs::TENURE_INFORMAL] = 0.1;
	const double owner_units[ogs::TIER_COUNT][ogs::OWNER_COUNT] = {
		{2.5, 7.0, 0.5},
		{1.0, 4.0, 0.0},
		{0.5, 1.25, 0.25}};
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			house.owner_units[tier][owner] = owner_units[tier][owner];
		}
	}
	house.dry_sales = 3;
	house.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_STOCK] = 2;
	house.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_SAVINGS] = 4;
	house.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_PRICE] = 1;
	house.dry_sale_value = ogs::Money::from_ticks(1234567);
	house.rent_redirected = ogs::Money::from_ticks(7654321);
	ogs::Pop& pop = source.ws.cities[0].pop;
	pop.stratum_tenure[0][ogs::TENURE_OWN] = 0.3;
	pop.stratum_tenure[0][ogs::TENURE_RENT] = 0.7;
	pop.stratum_tenure[0][ogs::TENURE_INFORMAL] = 0.0;

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(ogs::kSaveVersion == 55);
	const ogs::save::Value& saved_entry = saved["housing"][0];
	REQUIRE(saved_entry.get_type() == ogs::save::Value::DICTIONARY);
	CHECK(saved_entry.has("owner_units"));
	CHECK(static_cast<long long>(saved_entry["dry_sale_value"]) == 1234567);
	CHECK(static_cast<long long>(saved_entry["rent_redirected"]) == 7654321);

	ogs::test::PocketWorld target;
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	REQUIRE(!target.ws.housing.empty());
	const ogs::CityHousing& restored = target.ws.housing[0];
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		CAPTURE(tier);
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			CAPTURE(owner);
			CHECK(restored.owner_units[tier][owner]
				== Approx(owner_units[tier][owner]));
		}
		CHECK(restored.tenure[tier][ogs::TENURE_RENT]
			== Approx(house.tenure[tier][ogs::TENURE_RENT]));
	}
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		CAPTURE(owner);
		CHECK(restored.owner_share[owner]
			== Approx(house.owner_share[owner]));
	}
	CHECK(restored.dry_sales == 3);
	CHECK(restored.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_STOCK] == 2);
	CHECK(restored.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_SAVINGS] == 4);
	CHECK(restored.dry_sale_refusals[ogs::HOUSING_SALE_REFUSAL_PRICE] == 1);
	CHECK(restored.dry_sale_value.ticks == 1234567);
	CHECK(restored.rent_redirected.ticks == 7654321);
	CHECK(target.ws.cities[0].pop.stratum_tenure[0][ogs::TENURE_RENT]
		== Approx(0.7));
	CHECK(target.ws.cities[0].pop.stratum_tenure[0][ogs::TENURE_OWN]
		== Approx(0.3));
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK(after == before);

	// Save v49 e v48 sem os campos novos: default tudo FIRM no vetor novo,
	// contadores zero; posse/tenure legadas seguem como gravadas (load antigo
	// continua funcionando).
	for (const int legacy_version : {49, 48}) {
		CAPTURE(legacy_version);
		ogs::save::Value legacy = saved;
		legacy["version"] = legacy_version;
		ogs::save::Value& entry = legacy["housing"][0];
		entry["owner_units"] = ogs::save::Value();
		entry["dry_sales"] = ogs::save::Value();
		entry["dry_sale_refusals"] = ogs::save::Value();
		entry["dry_sale_value"] = ogs::save::Value();
		entry["rent_redirected"] = ogs::save::Value();
		ogs::test::PocketWorld old;
		ogs::save::reset_money_load_diagnostics();
		ogs::save::from_value(old.ws, old.core, legacy);
		CHECK(ogs::save::money_load_diagnostics().errors == 0);
		REQUIRE(old.ws.active);
		REQUIRE(!old.ws.housing.empty());
		const ogs::CityHousing& oh = old.ws.housing[0];
		CHECK(oh.owner_units[ogs::TIER_POPULAR][ogs::OWNER_FIRM]
			== Approx(10.0));
		CHECK(oh.owner_units[ogs::TIER_MEDIO][ogs::OWNER_FIRM]
			== Approx(5.0));
		CHECK(oh.owner_units[ogs::TIER_ALTO][ogs::OWNER_FIRM]
			== Approx(2.0));
		for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
			CAPTURE(tier);
			CHECK(oh.owner_units[tier][ogs::OWNER_HOUSEHOLD] == Approx(0.0));
			CHECK(oh.owner_units[tier][ogs::OWNER_GOVERNMENT] == Approx(0.0));
		}
		CHECK(oh.owner_share[ogs::OWNER_HOUSEHOLD] == Approx(0.25));
		CHECK(oh.owner_share[ogs::OWNER_FIRM] == Approx(0.65));
		CHECK(oh.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
			== Approx(0.4));
		CHECK(old.ws.cities[0].pop.stratum_tenure[0][ogs::TENURE_RENT]
			== Approx(0.7));
		CHECK(oh.dry_sales == 0);
		for (int reason = 0; reason < ogs::HOUSING_SALE_REFUSAL_COUNT;
				++reason) {
			CHECK(oh.dry_sale_refusals[reason] == 0);
		}
		CHECK(oh.dry_sale_value.ticks == 0);
		CHECK(oh.rent_redirected.ticks == 0);
	}
}
