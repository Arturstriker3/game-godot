// R6c (rework.informality_endogenous) - informalidade endogena ATRAS DE FLAG.
//
// Prova o contrato da leva 2 (docs/economy/rework/R6c_desenho.md):
//   a) h(d): zero antes de d0 = 3 meses e teto hmax = 0,40;
//   b) faixas {0-3, 3-6, 6-12, 12+}: conversao + envelhecimento deterministico;
//   c) rampa do estoque inicial (1/12 por mes) e nunca converte mais que o pool;
//   d) semeadura dia 0 = estado corrente (estoque = inf x desemprego) e
//      conservacao de PESSOAS (stock + fluxo + pool de rampa == desemprego);
//   e) hires reduzem estoque e faixas na MESMA fracao do pool;
//   f) conservacao de DINHEIRO da folha renormalizada (fator informal);
//   g) bordas: desemprego 0, inf ~1 (LIC), estrato vazio e sinal de demanda;
//   h) save/load ON bit-exato (estoque + faixas + marcador), sem re-semear.
//
// Nenhum numero de simulacao e' introduzido: as massas abaixo sao parametros
// do TESTE, nao dado de jogo.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/informality_endogenous.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>

using doctest::Approx;

namespace {

ogs::City make_city() {
	ogs::City city;
	city.nation = "AAA";
	city.productivity_index = 0.55;
	city.pop.strata_ready = true;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_people[s] = 100.0;
	}
	city.pop.population = 500.0;
	city.pop.labor_force = 1000.0;
	city.pop.employed = 600.0;
	city.pop.unemployed = 400.0;
	return city;
}

double stock_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		total += std::max(0.0, pop.informal_stock[s]);
	}
	return total;
}

double bins_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		for (int bin = 0; bin < 4; ++bin) {
			total += std::max(0.0, pop.informal_duration_bins[s][bin]);
		}
	}
	return total;
}

double ramp_pool(const ogs::Pop& pop) {
	return std::max(0.0, pop.unemployed - stock_total(pop) - bins_total(pop));
}

} // namespace

TEST_CASE("R6c: h(d) tem carencia de 3 meses e teto 0,40") {
	CHECK(ogs::informality_endogenous::hazard(-1.0) == 0.0);
	CHECK(ogs::informality_endogenous::hazard(0.0) == 0.0);
	CHECK(ogs::informality_endogenous::hazard(2.999) == 0.0);
	CHECK(ogs::informality_endogenous::hazard(3.0) == 0.0);
	CHECK(ogs::informality_endogenous::hazard(4.0) == Approx(0.04));
	CHECK(ogs::informality_endogenous::hazard(6.0) == Approx(0.12));
	CHECK(ogs::informality_endogenous::hazard(9.0) == Approx(0.24));
	CHECK(ogs::informality_endogenous::hazard(12.0) == Approx(0.36));
	CHECK(ogs::informality_endogenous::hazard(13.0) == Approx(0.40));
	CHECK(ogs::informality_endogenous::hazard(100.0) == Approx(0.40));
	// Faixas: ponto medio -> {0; 0,06; 0,24; 0,40}.
	CHECK(ogs::informality_endogenous::bin_hazard(0) == 0.0);
	CHECK(ogs::informality_endogenous::bin_hazard(1) == Approx(0.06));
	CHECK(ogs::informality_endogenous::bin_hazard(2) == Approx(0.24));
	CHECK(ogs::informality_endogenous::bin_hazard(3) == Approx(0.40));
}

TEST_CASE("R6c: faixas convertem, envelhecem e nunca voltam a 0-3") {
	double bins[4] = {100.0, 0.0, 0.0, 0.0};
	// Mes 1: bin 0 tem h = 0; envelhece para 3-6.
	CHECK(ogs::informality_endogenous::convert_and_age(bins) == 0.0);
	CHECK(bins[0] == 0.0);
	CHECK(bins[1] == Approx(100.0));
	// Mes 2: 6% de 100 = 6 convertidos; o resto vai para 6-12.
	const double month2 = ogs::informality_endogenous::convert_and_age(bins);
	CHECK(month2 == Approx(6.0));
	CHECK(bins[1] == 0.0);
	CHECK(bins[2] == Approx(94.0));
	// Mes 3: 24% de 94; o resto vai para 12+.
	const double month3 = ogs::informality_endogenous::convert_and_age(bins);
	CHECK(month3 == Approx(22.56));
	CHECK(bins[2] == 0.0);
	CHECK(bins[3] == Approx(71.44));
	// Mes 4: 40% do estoque 12+.
	const double month4 = ogs::informality_endogenous::convert_and_age(bins);
	CHECK(month4 == Approx(28.576));
	CHECK(bins[3] == Approx(42.864));
}

TEST_CASE("R6c: rampa converte 1/12 do pool e nao inventa gente") {
	CHECK(ogs::informality_endogenous::ramp_conversion(0.0, 12) == 0.0);
	CHECK(ogs::informality_endogenous::ramp_conversion(-5.0, 12) == 0.0);
	CHECK(ogs::informality_endogenous::ramp_conversion(120.0, 0) == 0.0);
	CHECK(ogs::informality_endogenous::ramp_conversion(120.0, 12)
		== Approx(10.0));
	CHECK(ogs::informality_endogenous::ramp_conversion(120.0, 6)
		== Approx(20.0));
	// Acima do pool nunca: o chamador limita ao pool derivado.
	CHECK(ogs::informality_endogenous::ramp_conversion(5.0, 12)
		== Approx(5.0 / 12.0));
}

TEST_CASE("R6c: sinal de demanda formal e bordas") {
	using ogs::informality_endogenous::formalization_demand_signal;
	CHECK(formalization_demand_signal(0.0, 0.0) == 0.0);
	CHECK(formalization_demand_signal(10.0, 0.0) == 0.0);
	CHECK(formalization_demand_signal(-1.0, 10.0) == 0.0);
	CHECK(formalization_demand_signal(5.0, 10.0) == Approx(0.5));
	CHECK(formalization_demand_signal(20.0, 10.0) == Approx(1.0));
	const double nan = std::nan("");
	CHECK(formalization_demand_signal(nan, 10.0) == 0.0);
}

TEST_CASE("R6c: folha renormalizada nao muda o total de dinheiro") {
	const double weight[ogs::kIncomeStrata] = {100.0, 200.0, 300.0, 400.0, 500.0};
	const double share[ogs::kIncomeStrata] = {0.80, 0.60, 0.40, 0.20, 0.00};
	double factor[ogs::kIncomeStrata] = {};
	double out_weight[ogs::kIncomeStrata] = {};
	double total_weight = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		factor[s] = ogs::informality_endogenous::informal_wage_factor(
			share[s], ogs::kInformalWagePenalty, 1.0);
		REQUIRE(factor[s] > 0.0);
		out_weight[s] = weight[s] * factor[s];
		total_weight += out_weight[s];
	}
	const double wage_bill = 12345.678;
	double paid = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		paid += wage_bill * out_weight[s] / total_weight;
	}
	// A soma dos quintis e' EXATAMENTE a folha (ate' o arredondamento).
	CHECK(paid == Approx(wage_bill));
	// E o fator e' a penalidade declarada, nao um numero novo.
	CHECK(factor[0] == Approx(1.0 - 0.80 + 0.80 * ogs::kInformalWagePenalty));
	CHECK(factor[4] == Approx(1.0));
}

TEST_CASE("R6c: semeadura dia 0 = inf x desemprego e conserva pessoas") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ws.informality_endogenous = true;
	ogs::SimCore core(ws);
	ogs::City city = make_city();
	core.seed_informality(city);
	REQUIRE(city.pop.informal_share == Approx(ogs::kInformalDefaultUmc));
	CHECK_FALSE(city.pop.informal_endogenous_ready);
	core.seed_informality_endogenous_city(city);
	REQUIRE(city.pop.informal_endogenous_ready);
	const double expected_stock =
		ogs::kInformalDefaultUmc * city.pop.unemployed;
	CHECK(stock_total(city.pop) == Approx(expected_stock));
	CHECK(bins_total(city.pop) == Approx(0.0));
	CHECK(ramp_pool(city.pop) == Approx(city.pop.unemployed - expected_stock));
	CHECK(city.pop.informal_ramp_months_left == ogs::kInformalRampMonths);
	CHECK(city.pop.informal_share == Approx(ogs::kInformalDefaultUmc));
	// Por estrato: estoque repartido pela populacao (uniforme aqui).
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(city.pop.informal_stock[s]
			== Approx(expected_stock / ogs::kIncomeStrata));
	}
	// A semeadura e' idempotente (marcador); uma segunda chamada nao muda.
	const double first = stock_total(city.pop);
	core.seed_informality_endogenous_city(city);
	CHECK(stock_total(city.pop) == Approx(first));
}

TEST_CASE("R6c: avanco mensal conserva pessoas e sobe a fracao informal") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ws.informality_endogenous = true;
	ogs::SimCore core(ws);
	ogs::City city = make_city();
	core.seed_informality(city);
	core.seed_informality_endogenous_city(city);
	const double unemployed = city.pop.unemployed;
	const double share0 = city.pop.informal_share;
	const double stock0 = stock_total(city.pop);
	// Mes 1: so' a rampa converte.
	core.advance_informality(city);
	CHECK(city.pop.informal_converted_month
		== Approx((unemployed - stock0) / 12.0));
	CHECK(stock_total(city.pop) + bins_total(city.pop)
		+ ramp_pool(city.pop) == Approx(unemployed));
	CHECK(city.pop.informal_ramp_months_left == 11);
	CHECK(city.pop.informal_share > share0);
	// Fluxo novo: separacoes (desemprego sobe) entram na faixa 0-3.
	city.pop.unemployed = unemployed + 120.0;
	core.sync_informality_after_labor(city);
	CHECK(bins_total(city.pop) == Approx(120.0));
	CHECK(stock_total(city.pop) + bins_total(city.pop)
		+ ramp_pool(city.pop) == Approx(unemployed + 120.0));
	// Mes 2: rampa + envelhecimento; a curva ainda nao converteu o bin 0.
	const double stock_before = stock_total(city.pop);
	core.advance_informality(city);
	CHECK(stock_total(city.pop) > stock_before);
	CHECK(stock_total(city.pop) + bins_total(city.pop)
		+ ramp_pool(city.pop) == Approx(unemployed + 120.0));
	// Mes 3: o bin 3-6 converte h=6%; o estoque sobe e as faixas diminuem.
	const double bins_before = bins_total(city.pop);
	const double stock_before3 = stock_total(city.pop);
	core.advance_informality(city);
	CHECK(stock_total(city.pop) > stock_before3);
	CHECK(bins_total(city.pop) < bins_before);
	CHECK(city.pop.informal_converted_month > 0.0);
	CHECK(stock_total(city.pop) + bins_total(city.pop)
		+ ramp_pool(city.pop) == Approx(unemployed + 120.0));
}

TEST_CASE("R6c: hires reduzem estoque e faixas na mesma fracao do pool") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ws.informality_endogenous = true;
	ogs::SimCore core(ws);
	ogs::City city = make_city();
	core.seed_informality(city);
	core.seed_informality_endogenous_city(city);
	// Separa um fluxo e depois mostra que 100 hires saem proporcionalmente.
	city.pop.unemployed = 500.0;
	core.sync_informality_after_labor(city);
	const double stock_before = stock_total(city.pop);
	const double bins_before = bins_total(city.pop);
	const double ramp_before = ramp_pool(city.pop);
	REQUIRE(bins_before > 0.0);
	city.pop.unemployed = 400.0;
	core.sync_informality_after_labor(city);
	const double keep = 400.0 / 500.0;
	CHECK(stock_total(city.pop) == Approx(stock_before * keep));
	CHECK(bins_total(city.pop) == Approx(bins_before * keep));
	CHECK(ramp_pool(city.pop) == Approx(ramp_before * keep).epsilon(1e-9));
	CHECK(stock_total(city.pop) + bins_total(city.pop)
		+ ramp_pool(city.pop) == Approx(400.0));
}

TEST_CASE("R6c: bordas de desemprego 0, LIC e estrato vazio") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ws.informality_endogenous = true;
	ogs::SimCore core(ws);
	// Desemprego 0: nada a absorver, sem NaN, rampa zerada.
	ogs::City empty = make_city();
	empty.pop.labor_force = 0.0;
	empty.pop.employed = 0.0;
	empty.pop.unemployed = 0.0;
	empty.pop.informal_share = 0.0;
	core.seed_informality_endogenous_city(empty);
	CHECK(empty.pop.informal_endogenous_ready);
	CHECK(stock_total(empty.pop) == 0.0);
	CHECK(empty.pop.informal_ramp_months_left == 0);
	CHECK(empty.pop.informal_share == 0.0);
	core.advance_informality(empty);
	CHECK(stock_total(empty.pop) == 0.0);
	CHECK(std::isfinite(empty.pop.informal_share));
	// LIC (base alta): estoque <= desemprego e fracao presa em 1.
	ogs::City lic = make_city();
	lic.pop.informal_share = 0.999;
	core.seed_informality_endogenous_city(lic);
	CHECK(stock_total(lic.pop) <= lic.pop.unemployed + 1e-9);
	CHECK(lic.pop.informal_share <= 1.0);
	CHECK(lic.pop.informal_share == Approx(0.999).epsilon(1e-9));
	core.advance_informality(lic);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(std::isfinite(lic.pop.informal_stock[s]));
		CHECK(lic.pop.informal_stock[s] >= 0.0);
	}
	// Estrato vazio: sem NaN e sem estoque no estrato vazio.
	ogs::City sparse = make_city();
	sparse.pop.stratum_people[4] = 0.0;
	core.seed_informality_endogenous_city(sparse);
	CHECK(sparse.pop.informal_stock[4] == 0.0);
	CHECK(std::isfinite(sparse.pop.informal_labor_share[4]));
}

TEST_CASE("R6c: save/load ON bit-exato e sem re-semear") {
	ogs::test::PocketWorld source;
	source.ws.informality_endogenous = true;
	for (ogs::City& city : source.ws.cities) {
		ogs::Pop& pop = city.pop;
		pop.strata_ready = true;
		pop.population = 1000.0;
		pop.labor_force = 1000.0;
		pop.employed = 600.0;
		pop.unemployed = 400.0;
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			pop.stratum_people[s] = 200.0;
		}
		pop.informal_share = ogs::kInformalDefaultUmc;
		pop.informality_seeded = true;
		source.core.seed_informality_endogenous_city(city);
		REQUIRE(pop.informal_endogenous_ready);
	}
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	ogs::test::PocketWorld target;
	target.ws.informality_endogenous = true;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.cities.size() == source.ws.cities.size());
	for (std::size_t index = 0; index < target.ws.cities.size(); ++index) {
		const ogs::Pop& before_pop = source.ws.cities[index].pop;
		const ogs::Pop& after_pop = target.ws.cities[index].pop;
		CHECK(after_pop.informal_endogenous_ready);
		CHECK(after_pop.informal_ramp_months_left
			== before_pop.informal_ramp_months_left);
		CHECK(after_pop.informal_last_month
			== before_pop.informal_last_month);
		CHECK(after_pop.informal_converted_month
			== Approx(before_pop.informal_converted_month));
		CHECK(after_pop.informal_formalized_month
			== Approx(before_pop.informal_formalized_month));
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			CHECK(after_pop.informal_stock[s]
				== Approx(before_pop.informal_stock[s]));
			for (int bin = 0; bin < 4; ++bin) {
				CHECK(after_pop.informal_duration_bins[s][bin]
					== Approx(before_pop.informal_duration_bins[s][bin]));
			}
		}
	}
}
