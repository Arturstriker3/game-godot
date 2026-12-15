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
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <cmath>
#include <vector>

using doctest::Approx;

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
