// FASE Blocos / F6.4 - casos do bloco Pessoas (B1/B2/B4/B7) sobre a fixture
// people_1c (1 nacao, 1 cidade-polo de 60 mil habitantes, 20 mil no interior,
// 1 bem e 1 predio primario com 20 mil vagas).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `apply_labor_profile`/`apply_demography`/`seed_region` (o mesmo caminho
//     do load) semeiam forca de trabalho, educacao, quintis e o interior;
//   * `phase_labor`/`labor_day` alocam a forca nas vagas e pagam a folha;
//   * `update_wages` ancora o salario na parcela do trabalho do valor
//     adicionado do dia e respeita a rigidez;
//   * `phase_migration` move o exodo rural para o polo (pessoas e poupanca
//     conservadas);
//   * `compute_dissatisfaction`/`phase_social` medem a insatisfacao 0..1.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e existe so'
// para cada regra ser observavel em milissegundos. Os casos de 240 mini-dias
// nao repetem a formula do nucleo: usam as constantes publicas de
// `sim_constants.h`/`sim_labor.h` e as identidades que a fase garante. Ver
// docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_labor.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

using ogs::test::LeafChange;
using ogs::test::LeafMap;

// Soma do valor das vagas preenchidas (a mesma conta de `update_wages`).
double wage_bill(const ogs::Pop& pop) {
	double total = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		total += pop.filled_by_slot[level] * pop.wage_by_level[level];
	}
	return total;
}

// Parcela do trabalho no valor adicionado do dia (a ancora de `update_wages`).
double labor_bill_target(const ogs::test::BlockWorld& world,
		const ogs::City& city) {
	const double t = std::clamp(city.external_income_index
		/ ogs::kLaborIncomeSaturation, 0.0, 1.0);
	const double share = ogs::kLaborShareLow
		+ (ogs::kLaborShareHigh - ogs::kLaborShareLow) * t;
	const double value_added = std::max(0.0, city.gdp)
		* world.core.effective_productivity(city);
	return share * value_added;
}

bool allowed_by(const std::vector<std::string>& patterns,
		const std::string& path) {
	for (const std::string& pattern : patterns) {
		if (ogs::test::path_matches(pattern, path)) {
			return true;
		}
	}
	return false;
}

} // namespace

TEST_CASE("pessoas: fixture people_1c carrega cidade, interior e perfil") {
	ogs::test::BlockWorld world("people_1c.json");
	const int wheat = world.product("wheat");

	CHECK(world.ws.products == 1);
	CHECK(world.ws.cities.size() == 1);
	CHECK(wheat == 0);
	CHECK(world.ws.day == 0);

	ogs::City& city = world.city("PEOPLE");
	ogs::Building* farm = world.building("PEOPLE_FARM");
	REQUIRE(farm != nullptr);
	CHECK(farm->jobs == Approx(20000.0));
	CHECK(farm->city == "PEOPLE");

	// Definicao estatica: a estrutura etaria entra pelo mesmo parser do save e
	// a cidade nasce com a demografia da nacao.
	const auto structure = world.ws.age_structures.find("AAA");
	REQUIRE(structure != world.ws.age_structures.end());
	CHECK(structure->second.valid);
	CHECK(city.pop.demography_ready);
	double bands = 0.0;
	for (int band = 0; band < ogs::kAgeBands; ++band) {
		bands += city.pop.age_band[band];
	}
	CHECK(bands == Approx(60000.0));
	CHECK(city.pop.children == Approx(city.pop.age_band[0]));

	// Perfil de trabalho: forca semeada, ninguem empregado no dia 0 e salario
	// inicial positivo (o ajuste para a ancora e' do fechamento do dia).
	CHECK(city.pop.labor_force > 0.0);
	double force_by_level = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		force_by_level += city.pop.labor_force_by_level[level];
		CHECK(city.pop.wage_by_level[level] > 0.0);
		CHECK(city.pop.employed_by_level[level] == Approx(0.0));
	}
	CHECK(force_by_level == Approx(city.pop.labor_force));
	CHECK(city.pop.unemployed == Approx(city.pop.labor_force));
	CHECK_FALSE(city.pop.wage_anchored);

	// Quintis e interior: o resumo exibido fecha e o rural tem quantidade e
	// renda declaradas (a migracao depende disso).
	CHECK(city.pop.strata_ready);
	double people = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		people += city.pop.stratum_people[s];
	}
	CHECK(people == Approx(city.pop.population));
	ogs::Region& region = city.region;
	CHECK(region.ready);
	CHECK(region.demography_ready);
	CHECK(region.strata_ready);
	CHECK(region.region_pop == Approx(20000.0));
	CHECK(region.income == Approx(1.0));
	// Populacao exibida = urbano + interior (invariante B3).
	CHECK(city.population == Approx(80000.0));

	// Vaga de moradia declarada (sem ela a migracao B4 nao acolhe ninguem).
	REQUIRE(world.ws.housing.size() == 1);
	CHECK(world.ws.housing[0].vacancy[0] == Approx(2000.0));
	CHECK(world.ws.housing[0].households == Approx(12000.0));
}

TEST_CASE("pessoas: labor_day emprega nas vagas e paga a folha") {
	ogs::test::BlockWorld world("people_1c.json");
	ogs::City& city = world.city("PEOPLE");
	ogs::Building& farm = *world.building("PEOPLE_FARM");

	const double jobs = farm.jobs;
	REQUIRE(jobs > 0.0);
	// A fixture nasce com desemprego: forca maior que as vagas.
	REQUIRE(city.pop.labor_force > jobs);
	const double firm_before = ogs::port_to_double(city.firm_cash);

	world.core.phase_labor();

	// Todas as vagas preenchidas; o resto da forca fica desempregado.
	CHECK(city.pop.employed == Approx(jobs));
	CHECK(city.pop.employed + city.pop.unemployed
		== Approx(city.pop.labor_force));
	CHECK(city.pop.unemployed > 0.0);
	CHECK(farm.workers == Approx(jobs));
	// A folha do dia e' a do predio (sem servico) e o caixa cobre: nada atrasa.
	CHECK(farm.paid_wages.ticks > 0);
	CHECK(city.pop.wage_income
		== Approx(ogs::port_to_double(farm.paid_wages)));
	CHECK(ogs::port_to_double(farm.wage_arrears) == Approx(0.0));
	// O caixa da firma paga a folha e o opex do dia (sem banco publico, o juro
	// da safra nao e' cobrado).
	CHECK(city.opex_revenue > 0.0);
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_before
		- ogs::port_to_double(farm.paid_wages) - city.opex_revenue));
	// A alocacao alimenta a ancora salarial do fechamento.
	double filled = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		filled += city.pop.filled_by_slot[level];
	}
	CHECK(filled == Approx(jobs));
}

TEST_CASE("pessoas: update_wages ancora na parcela do trabalho e tem rigidez") {
	ogs::test::BlockWorld world("people_1c.json");
	ogs::City& city = world.city("PEOPLE");
	world.core.phase_labor();

	REQUIRE_FALSE(city.pop.wage_anchored);
	const double target = labor_bill_target(world, city);
	REQUIRE(target > 0.0);

	// Primeiro ajuste de cidade sem ancora entra direto no alvo:
	// Sigma(vagas x salario) = parcela do trabalho x valor adicionado.
	world.core.update_wages(city, 0.0);
	CHECK(wage_bill(city.pop) == Approx(target));
	CHECK(city.pop.wage_anchored);

	// Mesmo valor adicionado: o alvo nao mudou e a rigidez nao move nada.
	const double wage_before = city.pop.wage_by_level[0];
	world.core.update_wages(city, 0.0);
	CHECK(city.pop.wage_by_level[0] == Approx(wage_before));

	// Valor adicionado dobra: o alvo do nivel dobra e o passo e' limitado por
	// `wage_rigidity` sobre o MAIOR entre o salario atual e o alvo (1%/dia),
	// em vez de saltar para o dobro no mesmo dia.
	city.gdp *= 2.0;
	world.core.update_wages(city, 0.0);
	CHECK(city.pop.wage_by_level[0] == Approx(
		wage_before * (1.0 + 2.0 * world.ws.wage_rigidity)));
	CHECK(wage_bill(city.pop) > target);
	CHECK(wage_bill(city.pop) < 2.0 * target);
}

TEST_CASE("pessoas: phase_migration move o exodo e conserva pessoas e dinheiro") {
	ogs::test::BlockWorld world("people_1c.json");
	ogs::City& city = world.city("PEOPLE");
	ogs::Region& region = city.region;

	world.core.phase_labor();
	const double urban_before = city.pop.population;
	const double rural_before = region.region_pop;
	const double money_before = world.core.money_total();
	const double savings_before = ogs::port_to_double(city.pop.savings);
	const double region_cash_before = ogs::port_to_double(region.cash);
	REQUIRE(rural_before > 0.0);
	// Renda urbana esperada acima da rural: o gap dispara o exodo.
	const double urban_per_head = city.pop.wage_income
		/ std::max(city.pop.labor_force, 1e-9);
	const double rural_per_head = region.income / rural_before;
	REQUIRE(urban_per_head > rural_per_head);

	world.ws.day = 0;  // dia da cadencia A6 da cidade 0
	world.core.phase_migration();

	// Pessoas mudaram de lugar, o total nao mudou.
	CHECK(city.pop.population > urban_before);
	CHECK(region.region_pop < rural_before);
	CHECK(city.pop.population + region.region_pop
		== Approx(urban_before + rural_before));
	// A vaga de moradia do polo acomoda todo o fluxo do mes (nada vai ao anel).
	CHECK(region.ring_population == Approx(0.0));
	// O migrante leva a poupanca per capita: sai do caixa do interior e entra
	// na poupanca das familias. O dinheiro do mundo nao muda.
	CHECK(ogs::port_to_double(city.pop.savings) > savings_before);
	CHECK(ogs::port_to_double(region.cash) < region_cash_before);
	CHECK(world.core.money_total() == Approx(money_before));
	// Acumulador e fluxo do mes do exodo contam o mesmo movimento.
	CHECK(region.migration_rural_in_total > 0.0);
	CHECK(region.migration_month_rural_in > 0.0);
	CHECK(region.migration_rural_in_total
		== Approx(region.migration_month_rural_in));
}

TEST_CASE("pessoas: insatisfacao mede comida e desemprego em 0..1") {
	ogs::test::BlockWorld world("people_1c.json");
	ogs::City& city = world.city("PEOPLE");
	ogs::Pop& pop = city.pop;

	REQUIRE(pop.strata_ready);
	// Andaime do caso: zera os outros componentes para isolar a comida.
	city.power_stress = 0.0;
	pop.unemployed = 0.0;
	pop.labor_force = 1000.0;
	pop.food_inflation_month = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_need[s] = 100.0;
		pop.stratum_consumed[s] = 0.0;
		pop.stratum_rent_paid[s] = 0.0;
		pop.stratum_net_income[s] = 0.0;
		pop.informal_labor_share[s] = 0.0;
	}
	const double urban_weight = ogs::kDissatisfactionUnemployment
		+ ogs::kDissatisfactionRent + ogs::kDissatisfactionFood
		+ ogs::kDissatisfactionInflation
		+ ogs::kDissatisfactionInformality;
	REQUIRE(urban_weight > 0.0);

	// Comida nenhuma: o componente de comida e' o peso normalizado.
	world.core.compute_dissatisfaction(city);
	CHECK(pop.dissatisfaction
		== Approx(ogs::kDissatisfactionFood / urban_weight));
	CHECK(pop.dissatisfaction_food
		== Approx(ogs::kDissatisfactionFood / urban_weight));
	CHECK(pop.dissatisfaction_unemployment == Approx(0.0));

	// Cesta plena (consumido == necessidade): o mesmo componente zera.
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_consumed[s] = pop.stratum_need[s];
	}
	world.core.compute_dissatisfaction(city);
	CHECK(pop.dissatisfaction == Approx(0.0));
	CHECK(pop.dissatisfaction_food == Approx(0.0));

	// `phase_social` aplica a mesma medicao sem mover dinheiro nem pessoas.
	pop.unemployed = 500.0;
	const double money_before = world.core.money_total();
	const double population_before = pop.population;
	world.core.phase_social();
	CHECK(pop.dissatisfaction_unemployment > 0.0);
	CHECK(pop.dissatisfaction > 0.0);
	CHECK(pop.population == Approx(population_before));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("pessoas: 240 mini-dias mantem emprego, salario e migracao") {
	ogs::test::BlockWorld world("people_1c.json");
	ogs::City& city = world.city("PEOPLE");
	ogs::Region& region = city.region;
	ogs::Building& farm = *world.building("PEOPLE_FARM");

	const double jobs = farm.jobs;
	const double urban_start = city.pop.population;
	const double rural_start = region.region_pop;

	for (int day = 0; day < 240; ++day) {
		world.ws.day = day;
		// Ordem do dia real reduzida ao bloco: estratos (A6), demografia (A6),
		// trabalho, salario, migracao e fase social.
		world.core.phase_strata();
		world.core.phase_demography();
		world.core.phase_labor();
		world.core.update_wages(city, 0.0);

		// A migracao (quando a janela mensal abre) conserva pessoas e dinheiro.
		const double people_before = city.pop.population + region.region_pop;
		const double money_before = world.core.money_total();
		world.core.phase_migration();
		CHECK(city.pop.population + region.region_pop == Approx(people_before));
		CHECK(world.core.money_total() == Approx(money_before));

		world.core.phase_social();

		CHECK(city.pop.employed == Approx(jobs));
		CHECK(city.pop.employed + city.pop.unemployed
			== Approx(city.pop.labor_force));
		CHECK(city.pop.dissatisfaction >= 0.0);
		CHECK(city.pop.dissatisfaction <= 1.0);
	}

	// O exodo aconteceu de fato ao longo dos meses e o polo cresceu.
	CHECK(region.migration_rural_in_total > 0.0);
	CHECK(city.pop.population > urban_start);
	CHECK(region.region_pop < rural_start);
	// A folha continua ancorada na parcela do trabalho do valor adicionado.
	CHECK(wage_bill(city.pop) == Approx(labor_bill_target(world, city)));
	CHECK(city.pop.wage_by_level[0] > 0.0);
	CHECK(farm.paid_wages.ticks > 0);
	CHECK(ogs::port_to_double(city.firm_cash) > 0.0);
}

TEST_CASE("contrato: people.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("people"), contract, error), error);
	CHECK(contract.block == "people");
	CHECK(contract.fixture == "people_1c.json");
	REQUIRE(contract.phases.size() == 3);
	CHECK(contract.phases[0] == "phase_labor");
	CHECK(contract.phases[1] == "phase_migration");
	CHECK(contract.phases[2] == "phase_social");
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: people_1c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("people"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.cities.size() == 1);
	const LeafMap before =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	for (const std::string& phase : contract.phases) {
		REQUIRE_MESSAGE(
			ogs::test::run_block_phase(world.core, phase, error), error);
	}
	const LeafMap after =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	const std::vector<LeafChange> changes =
		ogs::test::diff_leaves(before, after);
	CHECK_FALSE(changes.empty());

	std::string outside;
	for (const LeafChange& change : changes) {
		if (!allowed_by(contract.allow, change.path)) {
			outside += "\n  " + change.path;
		}
	}
	CHECK_MESSAGE(outside.empty(),
		"escritas fora do contrato congelado:" << outside);

	// Entrada congelada sem efeito e' aviso, nunca erro (caso degenerado).
	std::string stale;
	for (const std::string& pattern : contract.allow) {
		bool used = false;
		for (const LeafChange& change : changes) {
			if (ogs::test::path_matches(pattern, change.path)) {
				used = true;
				break;
			}
		}
		if (!used) {
			stale += "\n  " + pattern;
		}
	}
	WARN_MESSAGE(stale.empty(),
		"entradas congeladas sem efeito neste caso:" << stale);
}
