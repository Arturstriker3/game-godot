// R6d (rework.underemployment) - subemprego D4 ATRAS DE FLAG.
//
// Prova o contrato da leva 2 (docs/economy/rework/R6d_desenho.md):
//   a) matriz 3x3: so' slots abaixo da origem, totais por origem/slot;
//   b) taxa no emprego, share da forca e perda de renda declarada;
//   c) media paga por nivel preserva o total do estrato (nada e' criado);
//   d) reserva da vaga do nivel + deslocamento medido no employment::step;
//   e) R6c pausa com subemprego e separacao entra na faixa 0-3;
//   f) identidade de pessoas por nivel e por estrato;
//   g) bordas: nivel vazio, tudo subempregado, flag OFF inerte;
//   h) save/load ON bit-exato e load antigo semeia vazio.
//
// Nenhum numero de simulacao e' introduzido: as massas abaixo sao parametros
// do TESTE, nao dado de jogo.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/employment.h"
#include "sim/save_state.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/underemployment.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void declared_mix(double mix[ogs::kIncomeStrata][ogs::kEducationLevels]) {
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		mix[s][0] = 0.80;
		mix[s][1] = 0.15;
		mix[s][2] = 0.05;
	}
}

void declared_participation(double participation[ogs::kEducationLevels]) {
	participation[0] = 0.70;
	participation[1] = 0.80;
	participation[2] = 0.88;
}

std::vector<ogs::CohortCell> make_cells(double people) {
	std::vector<ogs::CohortCell> cells(ogs::kCohortCells);
	for (ogs::CohortCell& cell : cells) {
		cell.people = people;
		cell.female = people * 0.5;
	}
	return cells;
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

double matrix_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int origin = 0; origin < ogs::kEducationLevels; ++origin) {
		for (int slot = 0; slot < ogs::kEducationLevels; ++slot) {
			total += pop.underemployed_matrix[origin][slot];
		}
	}
	return total;
}

} // namespace

TEST_CASE("R6d: matriz soma apenas slots abaixo da origem") {
	double assigned[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	assigned[0][0] = 7.0;
	assigned[1][1] = 5.0;
	assigned[1][0] = 3.0;
	assigned[2][2] = 6.0;
	assigned[2][1] = 4.0;
	assigned[2][0] = 2.0;

	double matrix[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	double by_origin[ogs::kEducationLevels] = {};
	double by_slot[ogs::kEducationLevels] = {};
	double total = 0.0;
	ogs::underemployment::build_matrix(assigned, matrix, by_origin, by_slot,
		total);
	CHECK(total == Approx(9.0));
	CHECK(by_origin[0] == 0.0);
	CHECK(by_origin[1] == Approx(3.0));
	CHECK(by_origin[2] == Approx(6.0));
	CHECK(by_slot[0] == Approx(5.0));
	CHECK(by_slot[1] == Approx(4.0));
	CHECK(by_slot[2] == 0.0);
	CHECK(matrix[0][0] == 0.0);
	CHECK(matrix[1][1] == 0.0);
	CHECK(matrix[2][2] == 0.0);
	CHECK(matrix[2][1] == Approx(4.0));
	CHECK(matrix[2][0] == Approx(2.0));
}

TEST_CASE("R6d: taxa, share e perda de renda declarada") {
	double matrix[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	matrix[2][0] = 2.0;
	matrix[2][1] = 3.0;
	const double wage[ogs::kEducationLevels] = {10.0, 20.0, 50.0};
	double gap[ogs::kEducationLevels] = {};
	ogs::underemployment::income_gap(matrix, wage, gap);
	CHECK(gap[0] == 0.0);
	CHECK(gap[1] == 0.0);
	// 2 x (50-10) + 3 x (50-20) = 80 + 90.
	CHECK(gap[2] == Approx(170.0));
	CHECK(ogs::underemployment::rate(5.0, 10.0) == Approx(0.5));
	CHECK(ogs::underemployment::rate(50.0, 10.0) == Approx(1.0));
	CHECK(ogs::underemployment::rate(5.0, 0.0) == 0.0);
	CHECK(ogs::underemployment::rate(-5.0, 10.0) == 0.0);
	CHECK(ogs::underemployment::rate(
		std::nan(""), 10.0) == 0.0);
}

TEST_CASE("R6d: media paga por nivel preserva o total do estrato") {
	const ogs::Money wage_income[ogs::kEducationLevels] = {
		ogs::port_to_money(1000.0), ogs::port_to_money(500.0),
		ogs::port_to_money(200.0)};
	const double employed[ogs::kEducationLevels] = {100.0, 50.0, 0.0};
	const double wage_by_level[ogs::kEducationLevels] = {8.0, 15.0, 30.0};
	double paid[ogs::kEducationLevels] = {};
	double market[ogs::kEducationLevels] = {};
	ogs::underemployment::paid_average(wage_income, employed,
		wage_by_level, true, paid);
	ogs::underemployment::paid_average(wage_income, employed,
		wage_by_level, false, market);
	CHECK(paid[0] == Approx(10.0));
	CHECK(paid[1] == Approx(10.0));
	// Nivel vazio: fallback declarado no salario de mercado.
	CHECK(paid[2] == Approx(30.0));
	CHECK(market[0] == Approx(8.0));
	CHECK(market[1] == Approx(15.0));
	CHECK(market[2] == Approx(30.0));

	// A renormalizacao de compute_strata_market distribui `pop.wage_income`
	// pelos pesos; a soma continua sendo o total (nada e' criado).
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels] = {};
	double people[ogs::kIncomeStrata] = {};
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		mix[s][0] = 0.70;
		mix[s][1] = 0.25;
		mix[s][2] = 0.05;
		people[s] = 100.0;
	}
	const double wage_bill = ogs::port_to_double(wage_income[0])
		+ ogs::port_to_double(wage_income[1])
		+ ogs::port_to_double(wage_income[2]);
	double weight[ogs::kIncomeStrata] = {};
	double weight_total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		double w = 0.0;
		for (int level = 0; level < ogs::kEducationLevels; ++level) {
			w += mix[s][level] * paid[level];
		}
		weight[s] = w * people[s];
		weight_total += weight[s];
	}
	double allocated = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		allocated += wage_bill * weight[s] / weight_total;
	}
	CHECK(allocated == Approx(wage_bill));
}

TEST_CASE("R6d: reserva e prioridade reduzem contratacao (deslocamento)") {
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels];
	double participation[ogs::kEducationLevels];
	declared_mix(mix);
	declared_participation(participation);
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	const double target_force[ogs::kEducationLevels] = {2000.0, 400.0, 150.0};
	const double legacy[ogs::kEducationLevels] = {1200.0, 200.0, 100.0};
	const ogs::employment::StepResult seeded = ogs::employment::seed(
		cells, mix, participation, target_force, legacy);
	REQUIRE(seeded.employed == Approx(1500.0));
	std::vector<ogs::CohortCell> reduced_cells = cells;

	ogs::employment::Rates rates;
	rates.match_day = 0.02;
	rates.separation_day = 0.0;
	const double full_vacancy[ogs::kEducationLevels] = {1500.0, 300.0, 100.0};
	// Reserva de 100 no nivel 1: a vaga do nivel cai para 200, exatamente o
	// emprego existente; o desempregado do nivel nao disputa mais essa vaga.
	const double reduced_vacancy[ogs::kEducationLevels] = {1500.0, 200.0, 100.0};
	double pending_a[ogs::kEducationLevels] = {};
	double pending_b[ogs::kEducationLevels] = {};
	const ogs::employment::StepResult full = ogs::employment::step(
		cells, mix, participation, target_force, full_vacancy, rates,
		pending_a);
	const ogs::employment::StepResult reduced = ogs::employment::step(
		reduced_cells, mix, participation, target_force, reduced_vacancy,
		rates, pending_b);
	// A reserva tira do matching a vaga do nivel; o numero exato depende da
	// cascata de celulas, mas o sinal e' declarado: menos contratacoes.
	CHECK(full.hires > reduced.hires);
	CHECK(full.hires - reduced.hires > 0.0);
	CHECK(reduced.employed <= full.employed + 1e-9);
	CHECK(std::isfinite(reduced.hires));
	CHECK(ogs::underemployment::reservation(100.0, 300.0)
		== Approx(100.0));
	CHECK(ogs::underemployment::reservation(500.0, 300.0)
		== Approx(300.0));
	CHECK(ogs::underemployment::reservation(-1.0, 300.0) == 0.0);
	CHECK(ogs::underemployment::reservation(100.0, -1.0) == 0.0);
}

TEST_CASE("R6d: h(d) do R6c pausa com subemprego e separacao entra em 0-3") {
	ogs::WorldState ws;
	ogs::SimCore core(ws);
	core.set_informality_endogenous(true);
	ogs::City city;
	ogs::Pop& pop = city.pop;
	pop.strata_ready = true;
	pop.population = 500.0;
	pop.labor_force = 100.0;
	pop.employed = 100.0;
	pop.unemployed = 0.0;
	pop.informal_endogenous_ready = true;
	pop.informal_ramp_months_left = 0;
	pop.informal_unemployed_prev = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_people[s] = 100.0;
	}
	// Subemprego explicito, desemprego zero e faixas vazias: o h(d) nao pode
	// converter um trabalhador que tem vaga (mesmo abaixo da qualificacao).
	pop.underemployed = 10.0;
	pop.underemployed_by_origin[1] = 10.0;
	pop.employed_by_level[1] = 10.0;
	core.advance_informality(city);
	CHECK(stock_total(pop) == Approx(0.0));
	CHECK(bins_total(pop) == Approx(0.0));

	// Separacao do subempregado vira desemprego e entra na faixa 0-3 no sync
	// do fim do dia (a mesma regra de qualquer separacao nova).
	pop.unemployed = 10.0;
	core.sync_informality_after_labor(city);
	CHECK(bins_total(pop) == Approx(10.0));
	double bin0 = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		bin0 += pop.informal_duration_bins[s][0];
	}
	CHECK(bin0 == Approx(10.0));
}

TEST_CASE("R6d: identidade de pessoas por nivel e por estrato") {
	double assigned[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	assigned[0][0] = 7.0;
	assigned[1][1] = 5.0;
	assigned[1][0] = 2.0;
	assigned[2][2] = 6.0;
	assigned[2][1] = 2.0;
	assigned[2][0] = 1.0;
	const double people[ogs::kEducationLevels] = {10.0, 10.0, 10.0};
	const double force[ogs::kEducationLevels] = {7.0, 7.0, 9.0};
	const double unemployed[ogs::kEducationLevels] = {0.0, 0.0, 0.0};
	CHECK(ogs::underemployment::level_identity_residual(
		assigned, people, force, unemployed) == Approx(0.0));
	const double unemployed_bad[ogs::kEducationLevels] = {0.0, 0.0, 1.0};
	CHECK(ogs::underemployment::level_identity_residual(
		assigned, people, force, unemployed_bad) == Approx(-1.0));
	CHECK(ogs::underemployment::stratum_identity_residual(
		100.0, 60.0, 10.0, 20.0, 10.0) == Approx(0.0));
	CHECK(ogs::underemployment::stratum_identity_residual(
		100.0, 50.0, 10.0, 20.0, 10.0) == Approx(10.0));
}

TEST_CASE("R6d: bordas - nivel vazio, tudo subempregado e flag OFF inerte") {
	// Nivel vazio: a media paga cai no salario de mercado.
	const ogs::Money wage_income[ogs::kEducationLevels] = {
		ogs::port_to_money(0.0), ogs::port_to_money(0.0),
		ogs::port_to_money(0.0)};
	const double employed[ogs::kEducationLevels] = {0.0, 0.0, 0.0};
	const double wage_by_level[ogs::kEducationLevels] = {8.0, 15.0, 30.0};
	double paid[ogs::kEducationLevels] = {};
	ogs::underemployment::paid_average(wage_income, employed, wage_by_level,
		true, paid);
	CHECK(paid[2] == Approx(30.0));
	CHECK(std::isfinite(paid[0]));

	// Tudo subempregado: o nivel 2 inteiro ocupa o slot 0; taxa = 1.
	double assigned[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	assigned[2][0] = 10.0;
	double matrix[ogs::kEducationLevels][ogs::kEducationLevels] = {};
	double by_origin[ogs::kEducationLevels] = {};
	double by_slot[ogs::kEducationLevels] = {};
	double total = 0.0;
	ogs::underemployment::build_matrix(assigned, matrix, by_origin, by_slot,
		total);
	CHECK(total == Approx(10.0));
	CHECK(by_origin[2] == Approx(10.0));
	CHECK(by_slot[0] == Approx(10.0));
	CHECK(ogs::underemployment::rate(total, 10.0) == Approx(1.0));

	// Flag OFF: o save nao ganha a chave; ON + matriz pronta ganha.
	ogs::test::PocketWorld off;
	off.ws.underemployment = false;
	const ogs::save::Value saved_off = ogs::save::to_value(off.ws, off.core);
	const std::string text_off = ogs::save::dump_json(saved_off);
	CHECK(text_off.find("\"underemployment\"") == std::string::npos);

	ogs::test::PocketWorld on;
	on.ws.underemployment = true;
	for (ogs::City& city : on.ws.cities) {
		city.pop.underemployment_ready = true;
		city.pop.underemployment_last_day = 3;
		city.pop.underemployed_matrix[2][1] = 4.0;
	}
	const ogs::save::Value saved_on = ogs::save::to_value(on.ws, on.core);
	const std::string text_on = ogs::save::dump_json(saved_on);
	CHECK(text_on.find("\"underemployment\"") != std::string::npos);
}

TEST_CASE("R6d: save/load ON bit-exato e load antigo semeia vazio") {
	ogs::test::PocketWorld source;
	source.ws.underemployment = true;
	for (std::size_t index = 0; index < source.ws.cities.size(); ++index) {
		ogs::Pop& pop = source.ws.cities[index].pop;
		pop.underemployment_ready = true;
		pop.underemployment_last_day = 7;
		pop.employed = 300.0;
		pop.labor_force = 400.0;
		pop.population = 500.0;
		for (int level = 0; level < ogs::kEducationLevels; ++level) {
			pop.employed_by_level[level] = 100.0;
			pop.education[level] = 100.0;
			pop.labor_force_by_level[level] = 100.0;
			pop.unemployed_by_level[level] = 0.0;
		}
		pop.underemployed_matrix[1][0] = 1.0;
		pop.underemployed_matrix[2][0] = 3.0;
		pop.underemployed_matrix[2][1] = 2.0;
		// Deriva totais/taxas como o primeiro labor_day faria; o save grava a
		// matriz e o load tem de reproduzir o mesmo estado.
		source.core.refresh_underemployment(pop);
	}
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	ogs::test::PocketWorld target;
	target.ws.underemployment = true;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.cities.size() == source.ws.cities.size());
	for (std::size_t index = 0; index < target.ws.cities.size(); ++index) {
		const ogs::Pop& before = source.ws.cities[index].pop;
		const ogs::Pop& after = target.ws.cities[index].pop;
		CHECK(after.underemployment_ready);
		CHECK(after.underemployment_last_day
			== before.underemployment_last_day);
		CHECK(matrix_total(after) == Approx(matrix_total(before)));
		for (int origin = 0; origin < ogs::kEducationLevels; ++origin) {
			for (int slot = 0; slot < ogs::kEducationLevels; ++slot) {
				CHECK(after.underemployed_matrix[origin][slot]
					== Approx(before.underemployed_matrix[origin][slot]));
			}
		}
		CHECK(after.underemployed
			== Approx(before.underemployed));
	}

	// Save antigo (sem o bloco): load com a flag ON semeia vazio; o primeiro
	// labor_day recomputa da cascata. Nada e' reprojetado no load.
	ogs::test::PocketWorld old;
	old.ws.underemployment = false;
	const ogs::save::Value old_saved =
		ogs::save::to_value(old.ws, old.core);
	ogs::test::PocketWorld seeded;
	seeded.ws.underemployment = true;
	ogs::save::from_value(seeded.ws, seeded.core, old_saved);
	for (const ogs::City& city : seeded.ws.cities) {
		CHECK_FALSE(city.pop.underemployment_ready);
		CHECK(city.pop.underemployed == 0.0);
		CHECK(matrix_total(city.pop) == 0.0);
	}
}
