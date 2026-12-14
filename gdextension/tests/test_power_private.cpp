// Usinas privadas v1 (`private_plants_design.md` §3/§4/§9): fatia exata do
// parque entre as 6 empresas da nação, escrita do lucro/prejuízo no dono
// (Tesouro/cidade para a campeã estatal; caixa da empresa para as privadas),
// conservação exata do dinheiro e OFF inerte.
//
// A fixture é o mundo de bolso (1 nação AAA, 2 cidades). Os parques/plantas
// usados aqui são montados no teste; nenhum número é dado de simulação. O mix
// 0,483 é o default DECLARADO ancorado na IEA 2016 (o mesmo do arquivo de
// `state_ownership_2026.json`).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/blocks/power/power.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/treasury.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

constexpr double kStateShare = 0.483;

ogs::EnergyCompany make_company(const std::string& nation, int slot) {
	ogs::EnergyCompany company;
	company.nation = nation;
	company.slot = slot;
	if (slot == 0) {
		company.id = nation + "-national";
		company.name = "National Energy";
		company.role = "national";
		company.kind = "state";
	} else if (slot <= 3) {
		company.id = nation + "-regional" + std::to_string(slot);
		company.name = "Regional Energy " + std::to_string(slot);
		company.role = "regional";
		company.kind = "national";
	} else {
		company.id = nation + "-private" + std::to_string(slot - 3);
		company.name = "Private Energy " + std::to_string(slot - 3);
		company.role = "private";
		company.kind = "national";
	}
	return company;
}

std::vector<ogs::EnergyCompany> six_companies(const std::string& nation) {
	std::vector<ogs::EnergyCompany> out;
	for (int slot = 0; slot < 6; ++slot) {
		out.push_back(make_company(nation, slot));
	}
	return out;
}

std::map<std::string, ogs::StateOwnershipDef> ownership(
		const std::string& nation) {
	std::map<std::string, ogs::StateOwnershipDef> out;
	ogs::StateOwnershipDef def;
	def.state_share_capacity = kStateShare;
	def.basis = "declared_default";
	out[nation] = def;
	return out;
}

// Cidades/parques do teste. O fixture já tem AGRA/PORTUS (nação AAA).
void apply_test_park(ogs::test::PocketWorld& world, bool private_on) {
	world.core.set_power_fuel(true);
	world.core.set_private_plants(private_on);
	world.core.set_energy_companies(six_companies("AAA"), ownership("AAA"));
	ogs::PowerParams params;
	std::map<std::string, ogs::PowerNationDef> nations;
	nations["AAA"] = ogs::PowerNationDef();
	std::map<std::string, ogs::PowerCityDef> cities;
	ogs::PowerCityDef agra;
	agra.park[ogs::POWER_GAS] = 100.0;
	agra.cap[ogs::POWER_GAS] = 100.0;
	ogs::PowerCityDef portus;
	portus.park[ogs::POWER_GAS] = 50.0;
	portus.cap[ogs::POWER_GAS] = 50.0;
	cities["AGRA"] = agra;
	cities["PORTUS"] = portus;
	world.core.set_power_definitions(params, nations, cities, false);
}

double mw_of_owner(const ogs::WorldState& ws, const std::string& owner) {
	double total = 0.0;
	for (const ogs::PowerPlant& plant : ws.power_plants) {
		if (plant.owner_company == owner) {
			total += plant.mw;
		}
	}
	return total;
}

// Prepara uma usina gerando no mercado isolado de AGRA e roda a liquidação.
ogs::PowerPlant add_test_plant(ogs::test::PocketWorld& world,
		const std::string& owner_company, double generated_mwh) {
	world.ws.power_ready = true;
	world.ws.power_cities.assign(world.ws.cities.size(),
		ogs::PowerCityState());
	ogs::PowerCityState& state = world.ws.power_cities[0];
	state.has_data = true;
	state.connection = ogs::POWER_ISOLATED;
	state.served_mwh = 1000.0;
	state.tariff = 100.0;
	world.ws.cities[0].pop.savings = ogs::port_to_money(1.0e9);
	world.ws.cities[0].government_budget = ogs::port_to_money(0.0);
	ogs::PowerPlant plant;
	plant.id = "PWR-TEST-" + owner_company;
	plant.city_index = 0;
	plant.fuel = ogs::POWER_GAS;
	plant.mw = 1000.0;
	plant.owner_nation = "AAA";
	plant.owner_company = owner_company;
	plant.capex = 0.0;
	plant.opex_per_mwh = 0.01;
	plant.jobs = 0.0;
	plant.wage = 0.0;
	plant.generated_mwh = generated_mwh;
	plant.initial = true;
	world.ws.power_plants.push_back(plant);
	return plant;
}

}  // namespace

TEST_CASE("private_plants: fatia exata 48,3% / 10,34% por nação") {
	ogs::test::PocketWorld world;
	apply_test_park(world, true);

	REQUIRE(world.ws.private_plants);
	REQUIRE(world.ws.energy_companies.size() == 6);
	REQUIRE(!world.ws.power_plants.empty());
	CHECK(world.ws.energy_seed_mode == "sliced_exact");

	double total_mw = 0.0;
	for (const ogs::PowerPlant& plant : world.ws.power_plants) {
		total_mw += plant.mw;
		CHECK(!plant.owner_company.empty());
		CHECK(plant.owner_group.empty());
		CHECK(plant.id.find("-o") != std::string::npos);
	}
	CHECK(total_mw == Approx(150.0).epsilon(1e-12));
	CHECK(mw_of_owner(world.ws, "AAA-national")
		== Approx(kStateShare * 150.0).epsilon(1e-9));
	for (int slot = 1; slot < 6; ++slot) {
		const ogs::EnergyCompany& company =
			world.ws.energy_companies[static_cast<std::size_t>(slot)];
		CHECK(mw_of_owner(world.ws, company.id)
			== Approx((1.0 - kStateShare) / 5.0 * 150.0)
				.epsilon(1e-9));
	}
	// O capex total do parque é preservado (escala proporcional da fatia).
	double capex_total = 0.0;
	for (const ogs::PowerPlant& plant : world.ws.power_plants) {
		capex_total += plant.capex;
	}
	CHECK(capex_total == Approx(150.0 * world.ws.power_params.capex_per_mw[
		ogs::POWER_GAS]).epsilon(1e-9));
	// Dinheiro nasce em 0 nas fatias; nenhum caixa é criado no seed.
	for (const ogs::PowerPlant& plant : world.ws.power_plants) {
		CHECK(plant.cash.is_zero());
	}

	// Determinismo: uma segunda semeadura produz a mesma fatia.
	ogs::test::PocketWorld again;
	apply_test_park(again, true);
	REQUIRE(again.ws.power_plants.size() == world.ws.power_plants.size());
	for (std::size_t index = 0; index < world.ws.power_plants.size();
			++index) {
		CHECK(again.ws.power_plants[index].id
			== world.ws.power_plants[index].id);
		CHECK(again.ws.power_plants[index].owner_company
			== world.ws.power_plants[index].owner_company);
		CHECK(again.ws.power_plants[index].mw
			== Approx(world.ws.power_plants[index].mw).epsilon(1e-12));
	}
}

TEST_CASE("private_plants: lucro privado vai ao caixa da empresa e conserva") {
	ogs::test::PocketWorld world;
	world.core.set_power_fuel(true);
	world.core.set_private_plants(true);
	world.core.set_energy_companies(six_companies("AAA"), ownership("AAA"));
	add_test_plant(world, "AAA-private1", 100.0);

	const double money_before = world.core.money_total();
	const double city_before = ogs::port_to_double(world.ws.cities[0].government_budget);
	const double treasury_before = ogs::treasury::total_balance(world.ws);

	world.core.phase_power_settle();

	const ogs::EnergyCompany* company = nullptr;
	for (const ogs::EnergyCompany& row : world.ws.energy_companies) {
		if (row.id == "AAA-private1") {
			company = &row;
			break;
		}
	}
	REQUIRE(company != nullptr);
	CHECK(world.ws.power_plants[0].cash.is_zero());
	CHECK(company->cash.ticks > 0);
	CHECK(company->last_day_revenue.ticks > 0);
	CHECK(company->cost_total.ticks > 0);
	// Nada de aporte público: nem cidade nem Tesouro recebem o lucro privado.
	CHECK(ogs::port_to_double(world.ws.cities[0].government_budget) == Approx(city_before).epsilon(1e-12));
	CHECK(ogs::treasury::total_balance(world.ws)
		== Approx(treasury_before).epsilon(1e-12));
	// Conservação EXATA do dinheiro do mundo.
	CHECK(world.core.money_total()
		== Approx(money_before).epsilon(1e-9));
}

TEST_CASE("private_plants: lucro da campeã estatal vai ao Tesouro") {
	ogs::test::PocketWorld world;
	world.core.set_power_fuel(true);
	world.core.set_private_plants(true);
	world.core.set_energy_companies(six_companies("AAA"), ownership("AAA"));
	// Tesouro válido (o teste não passa pelo loader que valida regional_cash).
	world.ws.regional_cash = true;
	world.ws.national_treasury = true;
	world.ws.treasury_config_error.clear();
	add_test_plant(world, "AAA-national", 100.0);

	const double money_before = world.core.money_total();
	const double dividend_before = world.ws.treasury_dividend_total;

	world.core.phase_power_settle();

	const ogs::EnergyCompany* champion = nullptr;
	for (const ogs::EnergyCompany& row : world.ws.energy_companies) {
		if (row.id == "AAA-national") {
			champion = &row;
			break;
		}
	}
	REQUIRE(champion != nullptr);
	CHECK(world.ws.power_plants[0].cash.is_zero());
	// A campeã não acumula caixa próprio no v1.
	CHECK(champion->cash.is_zero());
	CHECK(world.ws.treasury_dividend_total > dividend_before);
	CHECK(ogs::treasury::total_balance(world.ws) > 0.0);
	CHECK(world.core.money_total()
		== Approx(money_before).epsilon(1e-9));
}

TEST_CASE("private_plants: OFF é inerte (B1 mantém o resíduo na usina)") {
	ogs::test::PocketWorld world;
	// Catálogo/mix chegam, mas a flag está OFF: o núcleo não guarda nada.
	world.core.set_power_fuel(true);
	world.core.set_private_plants(false);
	CHECK(world.core.set_energy_companies(
		six_companies("AAA"), ownership("AAA")) == 0);
	CHECK(world.ws.energy_companies.empty());
	CHECK(world.ws.state_ownership.empty());

	ogs::PowerParams params;
	std::map<std::string, ogs::PowerNationDef> nations;
	nations["AAA"] = ogs::PowerNationDef();
	std::map<std::string, ogs::PowerCityDef> cities;
	ogs::PowerCityDef agra;
	agra.park[ogs::POWER_GAS] = 100.0;
	agra.cap[ogs::POWER_GAS] = 100.0;
	cities["AGRA"] = agra;
	cities["PORTUS"] = agra;
	world.core.set_power_definitions(params, nations, cities, false);
	REQUIRE(!world.ws.power_plants.empty());
	for (const ogs::PowerPlant& plant : world.ws.power_plants) {
		CHECK(plant.owner_company.empty());
		CHECK(plant.owner_group.empty());
	}
	// A liquidação B1 segue o caminho anterior: o resíduo FICA no caixa da
	// usina (não é varrido) e nenhuma empresa aparece.
	ogs::PowerCityState& state = world.ws.power_cities[0];
	state.has_data = true;
	state.connection = ogs::POWER_ISOLATED;
	state.served_mwh = 1000.0;
	state.tariff = 100.0;
	world.ws.cities[0].pop.savings = ogs::port_to_money(1.0e9);
	world.ws.cities[0].markets[4].stock = 100.0;
	world.ws.cities[0].markets[4].price = 10.0;
	world.ws.power_plants[0].generated_mwh = 100.0;
	const double money_before = world.core.money_total();
	world.core.phase_power_settle();
	CHECK(world.ws.power_plants[0].cash.ticks > 0);
	CHECK(world.ws.energy_companies.empty());
	CHECK(world.core.money_total()
		== Approx(money_before).epsilon(1e-9));
}

TEST_CASE("private_plants: config inválida sem power_fuel desliga a flag") {
	ogs::test::PocketWorld world;
	REQUIRE_FALSE(world.ws.power_fuel);
	world.core.set_private_plants(true);
	CHECK_FALSE(world.ws.private_plants);
	CHECK(!world.ws.private_plants_config_error.empty());
}
