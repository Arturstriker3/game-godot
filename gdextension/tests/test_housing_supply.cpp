// R7.4 etapa 1 - construcao recalibrada, POPULAR pelo incorporador, social
// contraciclico e housing_stress -> migracao, atras de `rework.housing_supply`
// (docs/economy/housing_r7.md secao 6).
//
// Testes C++ puros sobre a fixture sintetica `housing_1c` (1 cidade HOUSE,
// 1 nacao AAA) e o mundo de bolso (2 cidades AAA para a migracao). Os numeros
// existem SO como andaime de teste: reposicao da depreciacao e lote maximo,
// sem deficit e sem preco = nenhuma obra, POPULAR pelo incorporador (e
// prioridade de social/autoconstrucao), moradia social contraciclica
// (stress >= 0,50, caixa e slot livre), penalidade determinista de
// housing_stress na migracao, conservacao em ticks e flag OFF inerte.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/city_gov.h"
#include "sim/deposit.h"
#include "sim/housing.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_day.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

constexpr double kSupplyEps = 1e-9;

void setup_supply_block(ogs::test::BlockWorld& world, bool supply_on,
		bool high_income = true) {
	const std::size_t index = world.city_index("HOUSE");
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	// Sem quintis prontos: a fase de moradia nao abre venda a vista/hipoteca
	// nem paga aluguel por estrato; o foco e' o gatilho de construcao.
	pop.strata_ready = false;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		pop.stratum_tenure[s][ogs::TENURE_OWN] = 1.0;
		pop.stratum_tenure[s][ogs::TENURE_INFORMAL] = 0.0;
	}
	pop.need = 0.3;
	pop.food_spend = ogs::port_to_money(9.0);
	pop.savings = ogs::Money{};
	pop.disposable = ogs::port_to_money(high_income ? 100000.0 : 0.0);
	world.ws.food_products.clear();
	world.ws.food_factors.clear();
	world.ws.food_products.push_back(0);
	world.ws.food_factors.push_back(1.0);
	pop.desired_by_category.assign(world.ws.food_products.size(), 0.0);
	pop.consumed_by_category.assign(world.ws.food_products.size(), 0.0);
	world.ws.cadence.monthly_period = 1;
	world.ws.day = 1;
	world.ws.housing_rating = true;
	world.ws.housing_market = true;
	world.ws.housing_credit = true;
	world.ws.housing_supply = supply_on;
	city.firm_cash = ogs::port_to_money(1.0e9);
	city.firm_sub = ogs::Money{};
	city.unified_cash = false;
	city.service_cash = ogs::Money{};
	city.simulation_population = 1000.0;
	ogs::CityHousing& house = world.ws.housing[index];
	house.condition = 1.0;
	house.households = 200.0;
	house.pop_anchor = 1000.0;
	house.rent_anchored = true;
	house.rent[ogs::TIER_POPULAR] = 120.0;
	house.rent[ogs::TIER_MEDIO] = 240.0;
	house.rent[ogs::TIER_ALTO] = 480.0;
	house.price[ogs::TIER_POPULAR] = 1440.0;
	house.price[ogs::TIER_MEDIO] = 2880.0;
	house.price[ogs::TIER_ALTO] = 5760.0;
	house.rent_cap_ratio[ogs::TIER_POPULAR] = 1.0;
	house.rent_cap_ratio[ogs::TIER_MEDIO] = 1.5;
	house.rent_cap_ratio[ogs::TIER_ALTO] = 2.0;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		house.tenure[tier][ogs::TENURE_OWN] = 1.0;
		house.tenure[tier][ogs::TENURE_RENT] = 0.0;
		house.tenure[tier][ogs::TENURE_INFORMAL] = 0.0;
		house.vacancy[tier] = 0.0;
		for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
			house.units[density][tier] = 0.0;
		}
	}
	house.informal_units = 0.0;
}

void set_units(ogs::test::BlockWorld& world, double popular, double medio,
		double alto) {
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		house.units[density][ogs::TIER_POPULAR] = 0.0;
		house.units[density][ogs::TIER_MEDIO] = 0.0;
		house.units[density][ogs::TIER_ALTO] = 0.0;
	}
	house.units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = popular;
	house.units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = medio;
	house.units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = alto;
}

void set_households_by_tier(ogs::test::BlockWorld& world, double popular,
		double medio, double alto) {
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	house.households_by_tier[ogs::TIER_POPULAR] = popular;
	house.households_by_tier[ogs::TIER_MEDIO] = medio;
	house.households_by_tier[ogs::TIER_ALTO] = alto;
	house.households = popular + medio + alto;
}

int count_projects(const ogs::WorldState& ws, int tier, int owner) {
	int count = 0;
	for (const ogs::ConstructionProject& project : ws.construction_projects) {
		if (project.city != "HOUSE"
				|| project.kind != ogs::CONSTRUCTION_HOUSING) {
			continue;
		}
		if (tier >= 0 && project.housing_tier != tier) {
			continue;
		}
		if (owner >= 0 && project.housing_owner != owner) {
			continue;
		}
		++count;
	}
	return count;
}

const ogs::ConstructionProject* find_project(const ogs::WorldState& ws,
		int tier, int owner) {
	for (const ogs::ConstructionProject& project : ws.construction_projects) {
		if (project.city == "HOUSE"
				&& project.kind == ogs::CONSTRUCTION_HOUSING
				&& project.housing_tier == tier
				&& project.housing_owner == owner) {
			return &project;
		}
	}
	return nullptr;
}

void inject_project(ogs::test::BlockWorld& world, int tier, int owner) {
	ogs::ConstructionProject project;
	project.id = "HSG-TEST-" + std::to_string(owner) + "-"
		+ std::to_string(tier);
	project.city = "HOUSE";
	project.kind = ogs::CONSTRUCTION_HOUSING;
	project.housing_owner = owner;
	project.housing_tier = tier;
	project.housing_density = ogs::DENSITY_LOW;
	project.housing_units = 1.0;
	project.duration_days = ogs::kHousingBuildDays;
	world.ws.construction_projects.push_back(project);
}

std::string first_difference(const std::string& left,
		const std::string& right) {
	std::size_t line = 1;
	std::size_t begin_left = 0;
	std::size_t begin_right = 0;
	std::string previous;
	while (begin_left <= left.size() && begin_right <= right.size()) {
		std::size_t end_left = left.find('\n', begin_left);
		std::size_t end_right = right.find('\n', begin_right);
		if (end_left == std::string::npos) { end_left = left.size(); }
		if (end_right == std::string::npos) { end_right = right.size(); }
		const std::string left_line = left.substr(begin_left,
			end_left - begin_left);
		const std::string right_line = right.substr(begin_right,
			end_right - begin_right);
		if (left_line != right_line) {
			return "linha " + std::to_string(line) + "\n  contexto: "
				+ previous + "\n  antes: " + left_line
				+ "\n  depois: " + right_line;
		}
		previous = left_line;
		if (end_left == left.size() || end_right == right.size()) {
			break;
		}
		begin_left = end_left + 1;
		begin_right = end_right + 1;
		++line;
	}
	return "sem linha diferente (tamanho diverge)";
}

} // namespace

TEST_CASE("moradia R7.4: reposicao da depreciacao repoe metade e conserva ticks") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_supply_block(world, true, true);
	// Sem deficit em tier algum; MID tem estoque grande o bastante para a
	// reposicao (0,5%/ano da depreciacao de 1%/ano) passar de 1 unidade.
	set_units(world, 1000.0, 4000.0, 100.0);
	set_households_by_tier(world, 1000.0, 1000.0, 100.0);
	const std::int64_t money_before = world.core.money_total_ticks();
	world.core.phase_housing();
	CHECK(world.core.money_total_ticks() == money_before);
	const ogs::ConstructionProject* project = find_project(world.ws,
		ogs::TIER_MEDIO, ogs::HOUSING_PROJECT_PRIVATE);
	REQUIRE(project != nullptr);
	const double stock_after_decay = 4000.0 * (1.0 - ogs::kUrbanDepreciationPerYear / 365.0);
	const double expected = stock_after_decay * ogs::kHousingReplacementShare
		* ogs::kUrbanDepreciationPerYear / 12.0;
	CHECK(project->housing_units == Approx(expected));
	CHECK(project->housing_units <= 1000.0 * ogs::kHousingBatchShare + kSupplyEps);
	CHECK(project->housing_units < 1000.0);  // nao e' uma rodada de deficit
}

TEST_CASE("moradia R7.4: sem deficit e sem preco = nenhuma obra; com preco abre reposicao") {
	{
		ogs::test::BlockWorld low("housing_1c.json");
		setup_supply_block(low, true, false);
		set_units(low, 1000.0, 4000.0, 100.0);
		set_households_by_tier(low, 1000.0, 1000.0, 100.0);
		low.core.phase_housing();
		// Renda baixa: preco derivado da secao 4.2 nao cobre custo*(1+margem).
		CHECK(count_projects(low.ws, -1, -1) == 0);
	}
	{
		ogs::test::BlockWorld high("housing_1c.json");
		setup_supply_block(high, true, true);
		set_units(high, 1000.0, 4000.0, 100.0);
		set_households_by_tier(high, 1000.0, 1000.0, 100.0);
		high.core.phase_housing();
		CHECK(count_projects(high.ws, ogs::TIER_MEDIO,
			ogs::HOUSING_PROJECT_PRIVATE) == 1);
	}
}

TEST_CASE("moradia R7.4: reposicao respeita o lote maximo kHousingBatchShare") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_supply_block(world, true, true);
	// Estoque 20x a demanda: reposicao (8,33) > lote maximo (5% da demanda).
	set_units(world, 1010.0, 20000.0, 110.0);
	set_households_by_tier(world, 1000.0, 1000.0, 100.0);
	world.core.phase_housing();
	const ogs::ConstructionProject* project = find_project(world.ws,
		ogs::TIER_MEDIO, ogs::HOUSING_PROJECT_PRIVATE);
	REQUIRE(project != nullptr);
	const double lot_cap = 1000.0 * ogs::kHousingBatchShare;
	CHECK(project->housing_units == Approx(lot_cap));
	CHECK(project->housing_units <= lot_cap + kSupplyEps);
}

TEST_CASE("moradia R7.4: POPULAR pelo incorporador quando a falta popular persiste") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_supply_block(world, true, true);
	// Demanda popular propria 1000 x estoque 800 -> poor_shortage = 0,20 >
	// 0,05; MID/ALTO sem falta relevante e sem autoconstrucao (poupanca 0).
	set_units(world, 800.0, 50.0, 25.0);
	set_households_by_tier(world, 1000.0, 50.0, 30.0);
	const std::int64_t money_before = world.core.money_total_ticks();
	world.core.phase_housing();
	CHECK(world.core.money_total_ticks() == money_before);
	const ogs::ConstructionProject* project = find_project(world.ws,
		ogs::TIER_POPULAR, ogs::HOUSING_PROJECT_PRIVATE);
	REQUIRE(project != nullptr);
	// Lote limitado por kHousingBatchShare (0,5% da demanda filtrada 1005).
	CHECK(project->housing_units
		== Approx(1005.0 * ogs::kHousingBatchShare));
}

TEST_CASE("moradia R7.4: POPULAR nao abre abaixo do limiar nem com social/autoconstrucao") {
	{
		ogs::test::BlockWorld low("housing_1c.json");
		setup_supply_block(low, true, true);
		// poor_shortage = (1000 - 960)/1000 = 0,04 <= 0,05.
		set_units(low, 960.0, 50.0, 25.0);
		set_households_by_tier(low, 1000.0, 50.0, 30.0);
		low.core.phase_housing();
		CHECK(count_projects(low.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_PRIVATE) == 0);
	}
	{
		// Autoconstrucao cobre o lote: a POP tem poupanca e abre SELF POPULAR
		// ANTES do incorporador (prioridade POPULAR).
		ogs::test::BlockWorld self("housing_1c.json");
		setup_supply_block(self, true, true);
		set_units(self, 800.0, 50.0, 25.0);
		set_households_by_tier(self, 1000.0, 50.0, 30.0);
		self.city("HOUSE").pop.savings = ogs::port_to_money(1.0e6);
		self.core.phase_housing();
		CHECK(count_projects(self.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_SELF) == 1);
		CHECK(count_projects(self.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_PRIVATE) == 0);
	}
	{
		// Obra social em andamento cobre o lote: incorporador nao abre POPULAR.
		ogs::test::BlockWorld social("housing_1c.json");
		setup_supply_block(social, true, true);
		set_units(social, 800.0, 50.0, 25.0);
		set_households_by_tier(social, 1000.0, 50.0, 30.0);
		inject_project(social, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT);
		social.core.phase_housing();
		CHECK(count_projects(social.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_PRIVATE) == 0);
	}
}

TEST_CASE("moradia R7.4: social contraciclico exige stress >= 0,50, caixa e slot livre") {
	auto setup_gov = [](ogs::test::BlockWorld& world, bool supply_on,
			double stress, double cash) {
		const std::size_t index = world.city_index("HOUSE");
		world.ws.land.resize(world.ws.cities.size());
		world.ws.city_gov.resize(world.ws.cities.size());
		ogs::City& city = world.city("HOUSE");
		ogs::Pop& pop = city.pop;
		pop.strata_ready = false;
		pop.need = 0.3;
		pop.food_spend = ogs::port_to_money(9.0);
		pop.savings = ogs::Money{};
		pop.disposable = ogs::port_to_money(800.0);
		world.ws.cadence.monthly_period = 1;
		world.ws.day = 1;
		world.ws.housing_rating = true;
		world.ws.housing_market = true;
		world.ws.housing_credit = true;
		world.ws.housing_supply = supply_on;
		city.gdp = 0.0;
		city.simulation_population = 1000.0;
		ogs::CityHousing& house = world.ws.housing[index];
		house.households = 200.0;
		house.pop_anchor = 1000.0;
		house.rent_anchored = true;
		house.rent[ogs::TIER_POPULAR] = 120.0;
		house.rent[ogs::TIER_MEDIO] = 240.0;
		house.rent[ogs::TIER_ALTO] = 480.0;
		house.housing_stress = stress;
		for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		 for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
			house.units[density][tier] = 0.0;
		 }
		}
		house.units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = 100.0;
		house.units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = 50.0;
		house.units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = 25.0;
		world.ws.city_gov[index].cash = ogs::port_to_money(cash);
	};
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_gov(world, true, 0.60, 1.0e6);
		const std::int64_t money_before = world.core.money_total_ticks();
		ogs::city_gov::tick(world.ws, world.ws.day, &world.core);
		CHECK(world.core.money_total_ticks() == money_before);
		CHECK(count_projects(world.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT) == 1);
	}
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_gov(world, true, 0.49, 1.0e6);
		ogs::city_gov::tick(world.ws, world.ws.day, &world.core);
		CHECK(count_projects(world.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT) == 0);
	}
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_gov(world, true, 0.60, 100.0);  // caixa < custo de 1 unidade
		ogs::city_gov::tick(world.ws, world.ws.day, &world.core);
		CHECK(count_projects(world.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT) == 0);
	}
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_gov(world, true, 0.60, 1.0e6);
		inject_project(world, ogs::TIER_POPULAR, ogs::HOUSING_PROJECT_GOVERNMENT);
		ogs::city_gov::tick(world.ws, world.ws.day, &world.core);
		CHECK(count_projects(world.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT) == 1);
	}
	{
		// OFF mantem o gatilho legado por deficit mesmo com stress baixo.
		ogs::test::BlockWorld world("housing_1c.json");
		setup_gov(world, false, 0.10, 1.0e6);
		ogs::city_gov::tick(world.ws, world.ws.day, &world.core);
		CHECK(count_projects(world.ws, ogs::TIER_POPULAR,
			ogs::HOUSING_PROJECT_GOVERNMENT) == 1);
	}
}

TEST_CASE("moradia R7.4: flag OFF mantem construcao legada (sem reposicao)") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_supply_block(world, false, true);
	set_units(world, 1000.0, 4000.0, 100.0);
	set_households_by_tier(world, 1000.0, 1000.0, 100.0);
	const std::int64_t money_before = world.core.money_total_ticks();
	world.core.phase_housing();
	CHECK(world.core.money_total_ticks() == money_before);
	// Sem falta MID/ALTO e sem reposicao no legado: nenhuma obra.
	CHECK(count_projects(world.ws, -1, -1) == 0);
}

TEST_CASE("moradia R7.4: migracao determinista penaliza destino com housing_stress") {
	auto prepare_world = [](ogs::test::PocketWorld& world, double stress_b,
			bool supply_on) {
		world.ws.housing.resize(world.ws.cities.size());
		world.ws.day = 30;
		world.ws.cadence.monthly_period = 1;
		world.ws.housing_rating = true;
		world.ws.housing_market = true;
		world.ws.housing_credit = true;
		world.ws.housing_supply = supply_on;
		world.ws.people_rework.migration = false;
		world.ws.people_rework.cohorts = true;
		const double shares[ogs::kAgeBands] = {0.30, 0.18, 0.28, 0.16, 0.08};
		for (std::size_t i = 0; i < world.ws.cities.size(); ++i) {
			ogs::City& city = world.ws.cities[i];
			ogs::Region& region = city.region;
			ogs::Pop& pop = city.pop;
			pop.population = 1000.0;
			pop.demography_ready = true;
			pop.strata_ready = true;
			pop.labor_force = 600.0;
			pop.employed = 550.0;
			pop.unemployed = 50.0;
			for (int band = 0; band < ogs::kAgeBands; ++band) {
				pop.age_band[band] = 1000.0 * shares[band];
			}
			for (int s = 0; s < ogs::kIncomeStrata; ++s) {
				pop.stratum_people[s] = 200.0;
				pop.stratum_savings[s] = ogs::Money{};
			}
			pop.savings = ogs::Money{};
			// B tem salario-base um pouco maior: com OFF o fluxo vai A -> B.
			pop.wage_income = i == 0 ? 10000.0 : 12000.0;
			city.simulation_population = 1000.0;
			region.ready = true;
			region.demography_ready = true;
			region.strata_ready = true;
			region.region_pop = 1000.0;
			region.ring_population = region.region_pop;  // sem exodo rural
			region.income = 0.0;
			region.cash = ogs::Money{};
			for (int band = 0; band < ogs::kAgeBands; ++band) {
				region.age_band[band] = 1000.0 * shares[band];
			}
			for (int s = 0; s < ogs::kIncomeStrata; ++s) {
				region.stratum_people[s] = 200.0;
				region.stratum_savings[s] = ogs::Money{};
			}
			world.core.seed_cohorts_from_legacy(city);
			world.core.seed_region_cohorts_from_legacy(city);
			world.core.apply_demography(city);
			world.core.apply_region_demography(city);
			world.core.reconcile_city_population(city);
			ogs::CityHousing& house = world.ws.housing[i];
			house.households = 1000.0;
			house.pop_anchor = 1000.0;
			house.vacancy[0] = 1.0e6;
			house.housing_stress = i == 1 ? stress_b : 0.0;
		}
	};
	// OFF: A -> B (B mais atrativa pelo salario); ON: o estresse de B derruba o
	// atrativo e o fluxo para B some (B ainda pode perder para A).
	ogs::test::PocketWorld off(true);
	prepare_world(off, 0.0, false);
	off.core.phase_migration();
	const double flow_b_off = off.ws.cities[1].region.migration_city_in_total;
	CHECK(flow_b_off > kSupplyEps);

	ogs::test::PocketWorld on(true);
	prepare_world(on, 0.80, true);
	on.core.phase_migration();
	const double flow_b_on = on.ws.cities[1].region.migration_city_in_total;
	CHECK(flow_b_on < flow_b_off);
	CHECK(on.ws.cities[0].region.migration_city_in_total
		>= off.ws.cities[0].region.migration_city_in_total);
	// Determinismo: rodada identica em mundo novo da o mesmo fluxo.
	ogs::test::PocketWorld on_again(true);
	prepare_world(on_again, 0.80, true);
	on_again.core.phase_migration();
	CHECK(on_again.ws.cities[1].region.migration_city_in_total
		== Approx(flow_b_on));
	CHECK(on_again.ws.cities[0].region.migration_city_in_total
		== Approx(on.ws.cities[0].region.migration_city_in_total));
}

// ---------------------------------------------------------------------------
// R7.4 QA bloqueio 3 (spec secao 8): capacidade compartilhada moradia+fabrica,
// save round-trip com a flag ON, determinismo 1 vs 8 threads, config recusada.
// ---------------------------------------------------------------------------

TEST_CASE("moradia R7.4: capacidade compartilhada moradia+fabrica na mesma fila") {
	auto setup_queue = [](ogs::test::BlockWorld& world,
			double factory_day, double* housing_day_out) {
		setup_supply_block(world, true, true);
		set_units(world, 1000.0, 4000.0, 100.0);
		set_households_by_tier(world, 1000.0, 1000.0, 100.0);
		// Piso de capacidade: 100 trabalhadores x 20 XGS/dia = 2000/dia.
		world.city("HOUSE").sector_workers[1] = 0.0;
		world.core.phase_housing();
		int housing_index = -1;
		for (std::size_t i = 0; i < world.ws.construction_projects.size(); ++i) {
			const ogs::ConstructionProject& project =
				world.ws.construction_projects[i];
			if (project.kind == ogs::CONSTRUCTION_HOUSING
					&& project.housing_tier == ogs::TIER_MEDIO
					&& project.housing_owner == ogs::HOUSING_PROJECT_PRIVATE) {
				housing_index = static_cast<int>(i);
				break;
			}
		}
		if (housing_index < 0) {
			return false;
		}
		const ogs::ConstructionProject housing =
			world.ws.construction_projects[
				static_cast<std::size_t>(housing_index)];
		double housing_day = ogs::port_to_double(housing.labor_cost_total)
			/ std::max(1, housing.duration_days);
		const ogs::City& city = world.city("HOUSE");
		for (int m = 0; m < housing.material_count; ++m) {
			const int product = housing.materials[m];
			if (product < 0) {
				continue;
			}
			const double price = std::max(1e-9,
				city.markets[static_cast<std::size_t>(product)].price);
			housing_day += housing.material_qty[m]
				/ std::max(1, housing.duration_days) * price;
		}
		if (housing_day_out != nullptr) {
			*housing_day_out = housing_day;
		}
		// Fabrica na MESMA fila unica, depois da moradia (ordem de criacao).
		ogs::ConstructionProject factory;
		factory.id = "FAC-QUEUE-TEST";
		factory.city = "HOUSE";
		factory.owner = "private";
		factory.kind = ogs::CONSTRUCTION_BUILDING;
		factory.duration_days = 100;
		factory.capacity = 1.0;
		factory.material_count = 0;
		factory.labor_cost_total =
			ogs::port_to_money(factory_day * 100.0);
		factory.reserved = ogs::port_to_money(factory_day * 100.0 + 1000.0);
		world.ws.construction_projects.push_back(factory);
		return true;
	};

	const double capacity =
		ogs::kConstructionWorkerFloor * ogs::kConstructionValuePerWorkerDay;
	// Caso 1 (folga): a obra de moradia consome SO a fracao do dia dela; a
	// fabrica atras avanca com a capacidade restante (nao ha roubo do total).
	{
		ogs::test::BlockWorld world("housing_1c.json");
		double housing_day = 0.0;
		const double factory_day = capacity - 400.0;
		REQUIRE(setup_queue(world, factory_day, &housing_day));
		REQUIRE(housing_day > 0.0);
		REQUIRE(housing_day < capacity - factory_day);
		world.core.tick_construction();
		REQUIRE(world.ws.construction_projects.size() == 2);
		const ogs::ConstructionProject& housing =
			world.ws.construction_projects[0];
		const ogs::ConstructionProject& factory =
			world.ws.construction_projects[1];
		CHECK(housing.kind == ogs::CONSTRUCTION_HOUSING);
		CHECK(housing.days_elapsed == 1);
		CHECK_FALSE(housing.paused);
		CHECK(factory.id == "FAC-QUEUE-TEST");
		CHECK(factory.days_elapsed == 1);
		CHECK_FALSE(factory.paused);
	}
	// Caso 2 (apertado): moradia primeiro avanca; a fabrica atras pausa por
	// capacidade, sem furar a ordem nem pular a vez.
	{
		ogs::test::BlockWorld world("housing_1c.json");
		double housing_day = 0.0;
		const double factory_day = capacity - 100.0;
		REQUIRE(setup_queue(world, factory_day, &housing_day));
		// Margem de 100 para o arredondamento ao tick do pagamento.
		REQUIRE(housing_day > capacity - factory_day);
		world.core.tick_construction();
		REQUIRE(world.ws.construction_projects.size() == 2);
		const ogs::ConstructionProject& housing =
			world.ws.construction_projects[0];
		const ogs::ConstructionProject& factory =
			world.ws.construction_projects[1];
		CHECK(housing.kind == ogs::CONSTRUCTION_HOUSING);
		CHECK(housing.days_elapsed == 1);
		CHECK_FALSE(housing.paused);
		CHECK(factory.id == "FAC-QUEUE-TEST");
		CHECK(factory.days_elapsed == 0);
		CHECK(factory.paused);
		CHECK(factory.pause_reason.find("sem capacidade") != std::string::npos);
	}
}

TEST_CASE("moradia R7.4: save round-trip bit-exato com housing_supply ON preserva obras") {
	ogs::test::BlockWorld source("housing_1c.json");
	setup_supply_block(source, true, true);
	// O roundtrip real do jogo carrega estrato pronto (o load re-semeia
	// `strata_ready=false` de proposito, comportamento geral do save); este
	// caso mede o estado das OBRAS com a flag ON, nao o seed de estrato.
	source.city("HOUSE").pop.strata_ready = true;
	set_units(source, 1000.0, 4000.0, 100.0);
	set_households_by_tier(source, 1000.0, 1000.0, 100.0);
	source.city("HOUSE").sector_workers[1] = 0.0;
	source.core.phase_housing();
	REQUIRE(count_projects(source.ws, -1, -1) > 0);
	// Avanca um dia para o estado da obra ter progresso/pagamento parcial.
	source.core.tick_construction();
	REQUIRE(!source.ws.construction_projects.empty());
	const ogs::ConstructionProject src_project =
		source.ws.construction_projects.front();
	// Contador de runtime (diagnostico do gate) nao vai ao save.
	CHECK(source.ws.housing[0].supply_tier_shortage_events[ogs::TIER_ALTO]
		>= 0);

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(ogs::kSaveVersion == 55);
	CHECK_FALSE(saved["housing"][0].has("supply_dev_projects"));
	CHECK_FALSE(saved["housing"][0].has("tier_shortage_seen"));
	CHECK_FALSE(saved["housing"][0].has("tier_blocked_price"));

	ogs::test::BlockWorld target("housing_1c.json");
	target.ws.food_products = source.ws.food_products;
	target.ws.food_factors = source.ws.food_factors;
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	// Flag e configuracao vivem no loader (fora do save): replica o estado ON
	// do source para comparar o documento.
	target.ws.housing_rating = true;
	target.ws.housing_market = true;
	target.ws.housing_credit = true;
	target.ws.housing_supply = true;
	REQUIRE(target.ws.construction_projects.size()
		== source.ws.construction_projects.size());
	const ogs::ConstructionProject& dst_project =
		target.ws.construction_projects.front();
	CHECK(dst_project.id == src_project.id);
	CHECK(dst_project.city == src_project.city);
	CHECK(dst_project.kind == src_project.kind);
	CHECK(dst_project.housing_owner == src_project.housing_owner);
	CHECK(dst_project.housing_tier == src_project.housing_tier);
	CHECK(dst_project.housing_density == src_project.housing_density);
	CHECK(dst_project.housing_units == Approx(src_project.housing_units));
	CHECK(dst_project.total_cost == src_project.total_cost);
	CHECK(dst_project.reserved == src_project.reserved);
	CHECK(dst_project.paid == src_project.paid);
	CHECK(dst_project.labor_paid == src_project.labor_paid);
	CHECK(dst_project.labor_cost_total == src_project.labor_cost_total);
	CHECK(dst_project.days_elapsed == src_project.days_elapsed);
	CHECK(dst_project.duration_days == src_project.duration_days);
	CHECK(dst_project.material_count == src_project.material_count);
	for (int m = 0; m < src_project.material_count; ++m) {
		CHECK(dst_project.materials[m] == src_project.materials[m]);
		CHECK(dst_project.material_qty[m]
			== Approx(src_project.material_qty[m]));
		CHECK(dst_project.material_delivered[m]
			== Approx(src_project.material_delivered[m]));
	}
	// Round-trip bit-exato do documento.
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	const bool same = after == before;
	CHECK_MESSAGE(same, first_difference(before, after));
}

TEST_CASE("moradia R7.4: determinismo threads 1 vs 8 com housing_supply ON") {
	auto prepare_world = [](ogs::test::PocketWorld& world) {
		world.ws.housing.resize(world.ws.cities.size());
		world.ws.land.resize(world.ws.cities.size());
		world.ws.city_gov.resize(world.ws.cities.size());
		world.ws.day = 0;
		world.ws.cadence.monthly_period = 1;
		world.ws.housing_rating = true;
		world.ws.housing_market = true;
		world.ws.housing_credit = true;
		world.ws.housing_supply = true;
		for (std::size_t i = 0; i < world.ws.cities.size(); ++i) {
			ogs::City& city = world.ws.cities[i];
			ogs::Pop& pop = city.pop;
			pop.strata_ready = false;
			pop.need = 0.3;
			pop.food_spend = ogs::port_to_money(9.0);
			pop.savings = ogs::Money{};
			pop.disposable = ogs::port_to_money(100000.0);
			for (int s = 0; s < ogs::kIncomeStrata; ++s) {
				pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
				pop.stratum_tenure[s][ogs::TENURE_OWN] = 1.0;
				pop.stratum_tenure[s][ogs::TENURE_INFORMAL] = 0.0;
			}
			city.simulation_population = 1000.0;
			city.firm_cash = ogs::port_to_money(1.0e9);
			city.firm_sub = ogs::Money{};
			city.unified_cash = false;
			city.service_cash = ogs::Money{};
			city.sector_workers[1] = 0.0;
			ogs::CityHousing& house = world.ws.housing[i];
			house.condition = 1.0;
			house.households = 200.0;
			house.pop_anchor = 1000.0;
			house.rent_anchored = true;
			house.rent[ogs::TIER_POPULAR] = 120.0;
			house.rent[ogs::TIER_MEDIO] = 240.0;
			house.rent[ogs::TIER_ALTO] = 480.0;
			house.price[ogs::TIER_POPULAR] = 1440.0;
			house.price[ogs::TIER_MEDIO] = 2880.0;
			house.price[ogs::TIER_ALTO] = 5760.0;
			house.rent_cap_ratio[ogs::TIER_POPULAR] = 1.0;
			house.rent_cap_ratio[ogs::TIER_MEDIO] = 1.5;
			house.rent_cap_ratio[ogs::TIER_ALTO] = 2.0;
			house.informal_units = 0.0;
			for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
				house.tenure[tier][ogs::TENURE_OWN] = 1.0;
				house.tenure[tier][ogs::TENURE_RENT] = 0.0;
				house.tenure[tier][ogs::TENURE_INFORMAL] = 0.0;
				house.vacancy[tier] = 0.0;
				for (int density = 0; density < ogs::DENSITY_COUNT;
						++density) {
					house.units[density][tier] = 0.0;
				}
			}
			house.units[ogs::DENSITY_LOW][ogs::TIER_POPULAR] = 1000.0;
			house.units[ogs::DENSITY_LOW][ogs::TIER_MEDIO] = 4000.0;
			house.units[ogs::DENSITY_LOW][ogs::TIER_ALTO] = 100.0;
			house.households_by_tier[ogs::TIER_POPULAR] = 1000.0;
			house.households_by_tier[ogs::TIER_MEDIO] = 1000.0;
			house.households_by_tier[ogs::TIER_ALTO] = 100.0;
			house.households = 2100.0;
		}
	};
	struct RunResult {
		std::uint64_t digest = 0;
		int projects = 0;
		int replacement_projects = 0;
		double units = 0.0;
		double stress_sum = 0.0;
	};
	auto run_days = [&prepare_world](int threads) {
		ogs::test::PocketWorld world;
		world.core.set_sim_threads(threads);
		prepare_world(world);
		for (int day = 0; day < 3; ++day) {
			world.ws.day = day;
			for (ogs::City& city : world.ws.cities) {
				city.pop.disposable = ogs::port_to_money(100000.0);
			}
			world.core.phase_housing();
			world.core.tick_construction();
		}
		RunResult out;
		out.digest = ogs::test::digest(world.ws, world.core);
		for (const ogs::ConstructionProject& project :
				world.ws.construction_projects) {
			if (project.kind != ogs::CONSTRUCTION_HOUSING) {
				continue;
			}
			++out.projects;
			out.units += project.housing_units;
		}
		for (const ogs::CityHousing& house : world.ws.housing) {
			for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
				out.replacement_projects +=
					house.supply_dev_projects[tier][1];
				out.stress_sum += house.housing_stress;
			}
		}
		return out;
	};
	const RunResult one = run_days(1);
	const RunResult eight = run_days(8);
	// O cenario exercita a regra ON de verdade (reposicao abriu obra).
	CHECK(one.projects > 0);
	CHECK(one.replacement_projects > 0);
	CHECK(one.units > 0.0);
	CHECK(one.digest == eight.digest);
	CHECK(one.projects == eight.projects);
	CHECK(one.replacement_projects == eight.replacement_projects);
	CHECK(one.units == Approx(eight.units));
	CHECK(one.stress_sum == Approx(eight.stress_sum));
}

TEST_CASE("moradia R7.4: config recusada sem housing_market/housing_credit") {
	std::string error = "sentinel";
	// Sem credit (so market): recusada, flag desligada, motivo visivel.
	CHECK_FALSE(ogs::housing::resolve_supply_flag(
		true, true, false, &error));
	CHECK_FALSE(error.empty());
	CHECK(error.find("housing_market") != std::string::npos);
	CHECK(error.find("housing_credit") != std::string::npos);
	// Sem market (so credit): recusada.
	error = "sentinel";
	CHECK_FALSE(ogs::housing::resolve_supply_flag(
		true, false, true, &error));
	CHECK_FALSE(error.empty());
	CHECK(error.find("housing_market") != std::string::npos);
	CHECK(error.find("housing_credit") != std::string::npos);
	// Sem nenhum dos dois: recusada.
	error = "sentinel";
	CHECK_FALSE(ogs::housing::resolve_supply_flag(
		true, false, false, &error));
	CHECK_FALSE(error.empty());
	// Com os dois: aceita e sem erro.
	error = "sentinel";
	CHECK(ogs::housing::resolve_supply_flag(true, true, true, &error));
	CHECK(error.empty());
	// OFF nunca gera erro, mesmo sem pre-requisitos.
	error = "sentinel";
	CHECK_FALSE(ogs::housing::resolve_supply_flag(
		false, false, false, &error));
	CHECK(error.empty());
}

TEST_CASE("moradia R7.4: start_project credita o custo efetivo e conserva ticks (d361)") {
	// d361/D-142/D-143: `start_project` quantizava o custo pelo PEDIDO e
	// creditava `cost_ticks` mesmo quando o pagador debitava
	// `cost_ticks - 1` (aqui: `firm_pay` saca o claim por conta e cada
	// conta rende 0,4 tick, que arredonda para 0 ticks; o liquido
	// `firm_liquidity` ainda cobre o gate em double, mas o efetivo fica
	// 1 tick abaixo). O projeto tem de valer EXATAMENTE o que foi debitado.
	ogs::test::BlockWorld world("housing_1c.json");
	setup_supply_block(world, true, true);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	const double cost_unit = ogs::housing::build_cost_unit(
		world.ws, index, ogs::DENSITY_LOW, ogs::TIER_POPULAR);
	REQUIRE(cost_unit > 0.0);
	const std::int64_t requested_ticks = 40000000;
	const double target_cost =
		(static_cast<double>(requested_ticks) - 0.4) / 10000.0;
	const double units = target_cost / cost_unit;
	const double total_cost = units * cost_unit;
	REQUIRE(ogs::port_to_money(total_cost).ticks == requested_ticks);

	world.ws.banks.clear();
	city.bank_accounts.clear();
	world.ws.banks_rework.enabled = true;
	world.ws.banks_rework.deposits = true;
	city.unified_cash = true;
	city.firm_sub = ogs::Money::from_ticks(requested_ticks - 1);
	city.firm_cash = city.firm_sub;
	city.service_sub = ogs::Money{};
	city.service_cash = ogs::Money{};
	city.private_cash = city.firm_sub;
	for (int i = 0; i < 2; ++i) {
		const std::string bid = "TEST-BANK-" + std::to_string(i);
		ogs::Bank bank;
		bank.id = bid;
		bank.nation = "AAA";
		bank.name_status = "no_data";
		bank.cash = ogs::Money::from_ticks(1);
		bank.deposits_funding = ogs::Money::from_ticks(5);
		world.ws.banks[bid] = bank;
		ogs::City::BankAccount account;
		account.bank_id = bid;
		account.firm = ogs::Money::from_ticks(2);
		city.bank_accounts.push_back(account);
	}
	ogs::deposit::link(world.ws);
	// Gate em double: firm_sub (N-1 ticks) + 0,8 tick de claim liquido cobre
	// o pedido (N-0,4 tick) e deixa passar; o saque efetivo das duas contas
	// arredonda 0,4 tick para 0 ticks, debitando N-1.
	const std::int64_t money_before = world.core.money_total_ticks();
	REQUIRE(ogs::housing::start_project(world.ws, world.core, index,
		ogs::HOUSING_PROJECT_PRIVATE, ogs::DENSITY_LOW,
		ogs::TIER_POPULAR, units));
	CHECK(world.core.money_total_ticks() == money_before);
	const ogs::ConstructionProject* project = find_project(world.ws,
		ogs::TIER_POPULAR, ogs::HOUSING_PROJECT_PRIVATE);
	REQUIRE(project != nullptr);
	CHECK(project->total_cost.ticks == requested_ticks - 1);
	CHECK(project->reserved + ogs::port_to_money(project->land_cost)
		== project->total_cost);
	CHECK(project->reserved.ticks >= 0);
	CHECK(city.firm_sub.ticks == 0);
}
