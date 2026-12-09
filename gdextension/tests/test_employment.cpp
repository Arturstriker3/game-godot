// R5d - emprego persistente (pendulo com memoria), layoffs por education_mix
// e fix do premio consecutivo (piso por nivel).
//
// Casos:
//   1) semeadura a partir da alocacao legada: Sigma employed == legado, nada
//      negativo e o desemprego e' forca - emprego;
//   2) pendulo: demissao persiste (nao zera no dia) e a recolocacao pela taxa
//      mensal aumenta o emprego sem pular de uma vez para a forca cheia;
//   3) demissoes EXTRA de planta entram pelo education_mix e sao rateadas por
//      employed x mix (ninguem demite mais do que emprega);
//   4) premio consecutivo do piso por nivel: 1,15 e 1,1304 > 1,10 ESTRITO; o
//      piso escalar antigo da 1,00 (a escola nao abriria);
//   5) o fluxo mensal das faixas PRESERVA o emprego/EMAs das celulas (o
//      envelhecimento nao pode zerar a memoria do R5d);
//   6) as taxas declaradas dao equilibrio s* = sep/(match+sep) dentro da faixa
//      ILOSTAT dos quatro grupos de renda (R5.md §R5d);
//   7) quando a matriz FIXA de estrato produz forca bruta ABAIXO do alvo
//      parametrico, a celula e' escalada para cima (Sigma celulas == pool) -
//      o clamp antigo deixava a diferenca virar "desemprego" da agregacao;
//   8) regressao (bug c5495718): `SimCore::update_wages` com gdp=0 e comida
//      cara deixa o piso de subsistencia dominante -> premio 1,15 e 1,1304;
//      com `education_floor_off` o piso escalar devolve 1,00/1,00.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/cohorts.h"
#include "sim/employment.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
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

double sum_employed(const std::vector<ogs::CohortCell>& cells) {
	double total = 0.0;
	for (const ogs::CohortCell& cell : cells) {
		total += cell.employed;
	}
	return total;
}

ogs::AgeStructure8 make_structure8() {
	ogs::AgeStructure8 structure;
	const double bands[8] = {0.20, 0.15, 0.13, 0.12,
		0.11, 0.09, 0.07, 0.13};
	const double female[8] = {0.49, 0.50, 0.505, 0.51,
		0.515, 0.52, 0.54, 0.60};
	for (int band = 0; band < 8; ++band) {
		structure.band[band] = bands[band];
		structure.female_share[band] = female[band];
	}
	structure.births_per_1000 = 30.0;
	structure.deaths_per_1000 = 8.0;
	structure.valid = true;
	return structure;
}

void prepare_legacy_demography(ogs::City& city, ogs::SimCore& core) {
	ogs::Pop& pop = city.pop;
	const double shares[5] = {0.30, 0.18, 0.28, 0.16, 0.08};
	const double population = std::max(0.0, pop.population);
	pop.demography_ready = true;
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		pop.age_band[band] = population * shares[band];
	}
	core.apply_demography(city);
}

} // namespace

TEST_CASE("R5d: semeadura do emprego usa a alocacao legada e fecha a forca") {
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels];
	double participation[ogs::kEducationLevels];
	declared_mix(mix);
	declared_participation(participation);
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	const double target_force[ogs::kEducationLevels] = {2000.0, 400.0, 150.0};
	const double legacy[ogs::kEducationLevels] = {1200.0, 200.0, 100.0};
	const ogs::employment::StepResult result = ogs::employment::seed(
		cells, mix, participation, target_force, legacy);
	CHECK(result.employed == doctest::Approx(1500.0).epsilon(1e-9));
	CHECK(result.labor_force == doctest::Approx(2550.0).epsilon(1e-9));
	CHECK(result.unemployed == doctest::Approx(1050.0).epsilon(1e-9));
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		CHECK(result.employed_by_level[level] >= -1e-12);
		CHECK(result.employed_by_level[level]
			<= result.labor_force_by_level[level] + 1e-9);
	}
	for (const ogs::CohortCell& cell : cells) {
		CHECK(cell.employed >= 0.0);
		CHECK(cell.unemployed >= 0.0);
		CHECK(cell.employed + cell.unemployed
			<= cell.people * 0.88 + 1e-9);
	}
}

TEST_CASE("R5d: forca da celula alcanca o alvo quando a matriz fixa e menor") {
	// Correcao do R5d: `kStrataEducation` (fixa) pode dar forca bruta menor
	// que `pop.education` (parametrica). O clamp antigo em 1,0 deixava a
	// diferenca fora das celulas e a agregacao por nivel a contava como
	// desemprego. Aqui o alvo (3950) excede a forca bruta (2240+480+176=2896)
	// e precisa ser alcancado por escala + teto na populacao.
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels];
	double participation[ogs::kEducationLevels];
	declared_mix(mix);
	declared_participation(participation);
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	const double target_force[ogs::kEducationLevels] = {3000.0, 700.0, 250.0};
	const double legacy[ogs::kEducationLevels] = {2000.0, 500.0, 200.0};
	const ogs::employment::StepResult result = ogs::employment::seed(
		cells, mix, participation, target_force, legacy);
	CHECK(result.labor_force == doctest::Approx(3950.0).epsilon(1e-9));
	CHECK(result.employed == doctest::Approx(2700.0).epsilon(1e-9));
	CHECK(result.unemployed == doctest::Approx(1250.0).epsilon(1e-9));
	double force_sum = 0.0;
	for (const ogs::CohortCell& cell : cells) {
		const double force = cell.employed + cell.unemployed;
		force_sum += force;
		CHECK(force >= -1e-9);
		CHECK(force <= cell.people + 1e-9);
	}
	CHECK(force_sum == doctest::Approx(3950.0).epsilon(1e-9));
	// A taxa das celulas e a taxa por nivel sao a MESMA (a divergencia que
	// inflava o status: 26% publicados contra 4,6% das celulas em IND/CHN).
	CHECK(result.unemployed / result.labor_force
		== doctest::Approx((3950.0 - 2700.0) / 3950.0).epsilon(1e-12));
}

TEST_CASE("R5d: pendulo demite, persiste e recoloca pela taxa (sem pular)") {
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels];
	double participation[ogs::kEducationLevels];
	declared_mix(mix);
	declared_participation(participation);
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	const double target_force[ogs::kEducationLevels] = {2000.0, 400.0, 150.0};
	const double legacy[ogs::kEducationLevels] = {1200.0, 200.0, 100.0};
	const ogs::employment::StepResult seeded = ogs::employment::seed(
		cells, mix, participation, target_force, legacy);
	const double employed0 = seeded.employed;
	ogs::employment::Rates rates;
	rates.match_day = 0.02;
	rates.separation_day = 0.01;
	const double no_vacancy[ogs::kEducationLevels] = {0.0, 0.0, 0.0};
	double pending[ogs::kEducationLevels] = {0.0, 0.0, 0.0};
	// Dia sem vaga: a demissao entra uma vez (nao ha recalculo do zero).
	const ogs::employment::StepResult down = ogs::employment::step(
		cells, mix, participation, target_force, no_vacancy, rates, pending);
	CHECK(down.layoffs > 0.0);
	CHECK(down.hires == doctest::Approx(0.0));
	CHECK(down.employed < employed0);
	CHECK(down.employed == doctest::Approx(employed0 - down.layoffs)
		.epsilon(1e-9));
	CHECK(sum_employed(cells) == doctest::Approx(down.employed)
		.epsilon(1e-9));
	// A memoria (EMA) guarda a demissao e o desemprego do dia.
	double ema = 0.0;
	for (const ogs::CohortCell& cell : cells) {
		ema += cell.layoffs_ema;
	}
	CHECK(ema > 0.0);
	// Dia com vagas abertas: recoloca parte dos desempregados, sem saltar de
	// uma vez para a forca cheia.
	const double huge[ogs::kEducationLevels] = {1e9, 1e9, 1e9};
	const ogs::employment::StepResult up = ogs::employment::step(
		cells, mix, participation, target_force, huge, rates, pending);
	CHECK(up.hires > 0.0);
	CHECK(up.employed > down.employed);
	CHECK(up.employed < up.labor_force - 1e-9);
	// Muitos dias com vaga: converge para a forca, nunca passa dela.
	for (int day = 0; day < 500; ++day) {
		ogs::employment::step(cells, mix, participation, target_force,
			huge, rates, pending);
	}
	const double final_employed = sum_employed(cells);
	CHECK(final_employed > up.employed);
	CHECK(final_employed <= 2550.0 + 1e-6);
	double unemployment = 0.0;
	for (const ogs::CohortCell& cell : cells) {
		unemployment += cell.unemployed;
	}
	CHECK(unemployment >= -1e-9);
}

TEST_CASE("R5d: layoffs de planta entram pelo education_mix e nao estouram") {
	// Mix degenerado (todo o emprego no nivel 2) para medir o rateio sem
	// ambiguidade: o pendente do nivel 2 vira demissao do nivel 2.
	double mix[ogs::kIncomeStrata][ogs::kEducationLevels] = {};
	double participation[ogs::kEducationLevels];
	declared_participation(participation);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		mix[s][2] = 1.0;
	}
	std::vector<ogs::CohortCell> cells = make_cells(100.0);
	const double target_force[ogs::kEducationLevels] = {0.0, 0.0, 2600.0};
	const double legacy[ogs::kEducationLevels] = {0.0, 0.0, 1500.0};
	const ogs::employment::StepResult seeded = ogs::employment::seed(
		cells, mix, participation, target_force, legacy);
	CHECK(seeded.employed_by_level[2]
		== doctest::Approx(seeded.employed).epsilon(1e-9));
	ogs::employment::Rates zero;
	zero.match_day = 0.0;
	zero.separation_day = 0.0;
	const double no_vacancy[ogs::kEducationLevels] = {0.0, 0.0, 0.0};
	double pending[ogs::kEducationLevels] = {0.0, 0.0, 600.0};
	const ogs::employment::StepResult result = ogs::employment::step(
		cells, mix, participation, target_force, no_vacancy, zero, pending);
	CHECK(result.layoffs == doctest::Approx(600.0).epsilon(1e-9));
	CHECK(result.employed == doctest::Approx(900.0).epsilon(1e-9));
	CHECK(pending[0] == doctest::Approx(0.0));
	CHECK(pending[1] == doctest::Approx(0.0));
	CHECK(pending[2] == doctest::Approx(0.0));
	// Pendente maior que o emprego do nivel: limitado ao emprego, nunca
	// negativo.
	double huge_pending[ogs::kEducationLevels] = {0.0, 0.0, 1e9};
	const ogs::employment::StepResult capped = ogs::employment::step(
		cells, mix, participation, target_force, no_vacancy, zero,
		huge_pending);
	CHECK(capped.layoffs <= 900.0 + 1e-9);
	CHECK(capped.employed >= 0.0);
}

TEST_CASE("R5d: premio consecutivo do piso por nivel abre a escola (T=1,10)") {
	// Aritmetica do caso "piso domina" com aperto/margem iguais (A8/N3).
	const double floor_base = 1.0;
	const double ratio[ogs::kEducationLevels] = {1.00, 1.15, 1.30};
	double floor_lvl[ogs::kEducationLevels];
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		floor_lvl[level] = floor_base * ratio[level] / ratio[0];
	}
	const double premium_01 = floor_lvl[1] / floor_lvl[0];
	const double premium_12 = floor_lvl[2] / floor_lvl[1];
	const double threshold = 1.10;
	CHECK(premium_01 == doctest::Approx(1.15).epsilon(1e-12));
	CHECK(premium_12 == doctest::Approx(1.1304347826086956).epsilon(1e-12));
	CHECK(premium_01 > threshold);
	CHECK(premium_12 > threshold);
	CHECK(premium_12 - threshold == doctest::Approx(0.0304347826)
		.epsilon(1e-9));
	// Piso ESCALAR antigo: os tres niveis no mesmo piso -> premio 1,00.
	const double scalar_floor = 1.0;
	const double old_premium_01 = scalar_floor / scalar_floor;
	const double old_premium_12 = scalar_floor / scalar_floor;
	CHECK(old_premium_01 == doctest::Approx(1.0));
	CHECK(old_premium_12 == doctest::Approx(1.0));
	CHECK_FALSE(old_premium_01 > threshold);
	CHECK_FALSE(old_premium_12 > threshold);
	// Comparacao ESTRITA: o valor exato do limiar NAO abre.
	const double equal = threshold;
	CHECK_FALSE(equal > threshold);
	// Taxas declaradas: s* = sep/(match+sep) = 0,02/0,77 = 2,597% - o
	// equilibrio FORMAL. A metrica publicada (ILO) desconta a informalidade
	// vigente; a aderencia a banda ILOSTAT e' medida na simulacao de 90 d
	// (R5.md §R5d), nao neste caso estatico.
	const double star = ogs::employment::kSeparationRateMonth
		/ (ogs::employment::kMatchRateMonth
			+ ogs::employment::kSeparationRateMonth);
	CHECK(star == doctest::Approx(0.025974025974026).epsilon(1e-12));
	// O desconto ILO fica ABAIXO do equilibrio formal para informalidade > 0.
	for (const double informal : {0.06, 0.36, 0.85}) {
		const double ilo = ogs::employment::unemployment_ilo_rate(
			star, 1.0, informal);
		CHECK(ilo < star);
		CHECK(ilo == doctest::Approx(star * (1.0 - informal)).epsilon(1e-12));
	}
}

TEST_CASE("R5d: fluxo mensal das faixas preserva emprego e EMAs das celulas") {
	ogs::test::PocketWorld world;
	world.ws.people_rework.cohorts = true;
	world.ws.age_structures8["AAA"] = make_structure8();
	ogs::City& city = world.ws.cities[0];
	prepare_legacy_demography(city, world.core);
	world.core.seed_cohorts_from_legacy(city);
	world.core.apply_demography(city);
	REQUIRE(city.pop.cohorts_ready);
	const double before = sum_employed(city.pop.cohorts);
	// Emprega as duas celulas mais populosas (o fluxo mensal reconstroi as
	// pessoas; o emprego tem de sobreviver).
	int first = 0;
	int second = 1;
	if (city.pop.cohorts[1].people > city.pop.cohorts[0].people) {
		first = 1;
		second = 0;
	}
	for (int index = 2; index < ogs::kCohortCells; ++index) {
		if (city.pop.cohorts[index].people
				> city.pop.cohorts[first].people) {
			second = first;
			first = index;
		} else if (city.pop.cohorts[index].people
				> city.pop.cohorts[second].people) {
			second = index;
		}
	}
	city.pop.cohorts[first].employed = 100.0;
	city.pop.cohorts[first].hires_ema = 3.5f;
	city.pop.cohorts[second].employed = 40.0;
	city.pop.cohorts[second].layoffs_ema = 1.5f;
	const double seeded_employed = before + 140.0;
	CHECK(sum_employed(city.pop.cohorts) == doctest::Approx(seeded_employed));
	world.core.apply_cohorts_month(city);
	const double after = sum_employed(city.pop.cohorts);
	CHECK(after > 0.0);
	CHECK(after <= seeded_employed * 1.05 + 1e-6);
	for (const ogs::CohortCell& cell : city.pop.cohorts) {
		CHECK(cell.employed >= 0.0);
		CHECK(cell.employed <= cell.people + 1e-9);
	}
	CHECK(city.pop.cohorts[first].hires_ema == doctest::Approx(3.5f));
	CHECK(city.pop.cohorts[second].layoffs_ema == doctest::Approx(1.5f));
}

TEST_CASE("R5d: metrica ILO desconta a informalidade vigente (medicao pura)") {
	// Sem informalidade (0 = sem dado de nacao OU setor formalizado), a taxa
	// ILO e' EXATAMENTE a formal - a metrica nao inventa desconto.
	const double force = 1000.0;
	const double without_job = 100.0;
	const double formal = without_job / force;
	CHECK(ogs::employment::unemployment_ilo_rate(
			without_job, force, 0.0) == doctest::Approx(formal).epsilon(1e-15));
	// Informalidade alta absorve parte dos sem vaga formal: ILO < formal.
	const double ilo_high = ogs::employment::unemployment_ilo_rate(
		without_job, force, 0.85);
	CHECK(ilo_high < formal);
	CHECK(ilo_high == doctest::Approx(formal * 0.15).epsilon(1e-12));
	// Informalidade 1 absorve todos: nenhum desempregado ILO (piso exato 0).
	CHECK(ogs::employment::unemployment_ilo_rate(
			without_job, force, 1.0) == doctest::Approx(0.0).epsilon(1e-15));
}

TEST_CASE("R5d: metrica ILO e' monotona e limitada") {
	const double force = 800.0;
	const double without_job = 200.0;
	// Monotonica NAO-CRESCENTE na informalidade vigente.
	double previous = ogs::employment::unemployment_ilo_rate(
		without_job, force, 0.0);
	for (int step = 1; step <= 20; ++step) {
		const double informal = step / 20.0;
		const double rate = ogs::employment::unemployment_ilo_rate(
			without_job, force, informal);
		CHECK(rate <= previous + 1e-15);
		CHECK(rate >= 0.0);
		previous = rate;
	}
	// Monotonica NAO-DECRESCENTE no desemprego formal (informalidade fixa).
	double prior = 0.0;
	for (int step = 0; step <= 20; ++step) {
		const double unemployed = force * step / 20.0;
		const double rate = ogs::employment::unemployment_ilo_rate(
			unemployed, force, 0.5);
		CHECK(rate >= prior - 1e-15);
		CHECK(rate <= 0.5 + 1e-15);
		prior = rate;
	}
	// Limites: forca nula -> 0; entradas fora da faixa sao grampeadas; nunca
	// publica taxa acima da formal nem negativa.
	CHECK(ogs::employment::unemployment_ilo_rate(
			10.0, 0.0, 0.5) == doctest::Approx(0.0));
	CHECK(ogs::employment::unemployment_ilo_rate(
			-5.0, force, 0.5) == doctest::Approx(0.0));
	CHECK(ogs::employment::unemployment_ilo_rate(
			2.0 * force, force, 0.5) == doctest::Approx(0.5));
	CHECK(ogs::employment::unemployment_ilo_rate(
			without_job, force, -1.0) == doctest::Approx(without_job / force));
	CHECK(ogs::employment::unemployment_ilo_rate(
			without_job, force, 2.0) == doctest::Approx(0.0));
	// A funcao e' leitura pura: as entradas nao mudam.
	const double u = without_job;
	const double inf = 0.3;
	(void)ogs::employment::unemployment_ilo_rate(u, force, inf);
	CHECK(u == without_job);
	CHECK(inf == 0.3);
}

TEST_CASE("ESCALA 18.4 C-MATCH-FLOOR-RATE: piso por taxa acompanha L e u nao deriva") {
	// §18.3.4: com L crescendo (~3,2-3,6%/ano nos quatro), o piso-NIVEL
	// (sep x E0) fica para tras e v0/(sep x L_t) cai; o piso-TAXA
	// (sep x (1-s*) x L_t) acompanha a forca do dia e o u* implicito
	// continua em s*. Numeros do teste (u_alvo SDN-like do C-MATCH-TIME).
	const double equilibrium = 0.0753;
	const double separation_month = ogs::employment::kSeparationRateMonth;
	const double separation_day = separation_month
		/ ogs::employment::kDaysPerMonth;
	const double labor0 = 3000.0;
	const double e0 = (1.0 - equilibrium) * labor0;
	const double v0 = ogs::employment::flow_floor(equilibrium,
		separation_day, labor0);
	// No dia 0 a taxa reproduz o NIVEL do seed: sep x E0.
	CHECK(v0 == Approx(separation_day * e0).epsilon(1e-12));
	double prior = v0;
	for (int year = 1; year <= 3; ++year) {
		const double ratio = 1.0 + 0.035 * year;
		const double labor = labor0 * ratio;
		const double floor_rate = ogs::employment::flow_floor(equilibrium,
			separation_day, labor);
		// v0_t cresce PROPORCIONAL a L_t.
		CHECK(floor_rate == Approx(v0 * ratio).epsilon(1e-12));
		CHECK(floor_rate / v0 == Approx(ratio).epsilon(1e-12));
		CHECK(floor_rate > prior);
		// Postando o piso por TAXA, u* = 1 - v0_t/(sep x L_t) = s*.
		CHECK(ogs::employment::flow_equilibrium(floor_rate, separation_day,
			labor) == Approx(equilibrium).epsilon(1e-12));
		prior = floor_rate;
	}
	// Contraprova: o piso-NIVEL do contrato v0 (sep x E0) deriva para cima
	// com L - e' o que o §18.3.4 mediu no d365.
	for (int year = 1; year <= 3; ++year) {
		const double ratio = 1.0 + 0.035 * year;
		const double labor = labor0 * ratio;
		const double level_floor = separation_day * e0;
		CHECK(level_floor == Approx(v0).epsilon(1e-12));
		const double drifted = ogs::employment::flow_equilibrium(level_floor,
			separation_day, labor);
		CHECK(drifted > equilibrium + 0.015 * year);
		CHECK(drifted > ogs::employment::flow_equilibrium(
			ogs::employment::flow_floor(equilibrium, separation_day, labor),
			separation_day, labor) + 0.015 * year);
	}
}

// ---------------------------------------------------------------------------
// Regressao do premio salarial (bug corrigido em c5495718): com gdp=0 (sem
// valor adicionado no dia) o piso de subsistencia e' a UNICA ancora e o piso
// por nivel do R5d tem de sobreviver. O bug achatava os tres niveis no piso
// escalar (premio 1,00), entao a escola nunca abria em pais pobre (A8/N3).
// `SimCore::update_wages` e' publico: o caso exercita o caminho real.
// ---------------------------------------------------------------------------
TEST_CASE("F7: gdp=0 e comida cara mantem o premio por nivel no piso") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities[0];  // AGRA
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	world.ws.food_products = {wheat};
	world.ws.food_factors = {1.0};  // 1 t de trigo = 1 unidade de calorias
	// R5d ligado pelo interruptor do piso por nivel (emprego OU escolaridade).
	world.ws.people_rework.employment = true;
	world.ws.people_rework.education_floor_off = false;
	city.gdp = 0.0;
	city.simulation_population = 1.0e6;
	city.markets[wheat].price = 40.0;  // comida cara: o piso domina
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.filled_by_slot[level] = 1000.0;
		city.pop.wage_by_level[level] = 0.0;
	}

	world.core.update_wages(city, 0.0);
	REQUIRE(city.pop.wage_by_level[0] > 0.0);
	const double premium_01 =
		city.pop.wage_by_level[1] / city.pop.wage_by_level[0];
	const double premium_12 =
		city.pop.wage_by_level[2] / city.pop.wage_by_level[1];
	CHECK(premium_01 == doctest::Approx(1.15).epsilon(1e-12));
	CHECK(premium_12 == doctest::Approx(1.1304347826086956).epsilon(1e-12));
	// Os dois premios passam o limiar ESTRITO da escola (1,10).
	CHECK(premium_01 > world.ws.people_rework.study_premium_threshold);
	CHECK(premium_12 > world.ws.people_rework.study_premium_threshold);

	// `education_floor_off` (laboratorio) desliga SO' o escalonamento por
	// nivel: o piso escalar devolve 1,00/1,00 e a escola nao abriria.
	world.ws.people_rework.education_floor_off = true;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.wage_by_level[level] = 0.0;
	}
	world.core.update_wages(city, 0.0);
	REQUIRE(city.pop.wage_by_level[0] > 0.0);
	CHECK(city.pop.wage_by_level[1] == doctest::Approx(
		city.pop.wage_by_level[0]).epsilon(1e-12));
	CHECK(city.pop.wage_by_level[2] == doctest::Approx(
		city.pop.wage_by_level[0]).epsilon(1e-12));
	CHECK(city.pop.wage_by_level[1] / city.pop.wage_by_level[0]
		== doctest::Approx(1.0).epsilon(1e-12));
	CHECK(city.pop.wage_by_level[2] / city.pop.wage_by_level[1]
		== doctest::Approx(1.0).epsilon(1e-12));
}
