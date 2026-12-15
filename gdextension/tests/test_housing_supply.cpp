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
#include "sim/housing.h"
#include "sim/save/money_io.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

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
