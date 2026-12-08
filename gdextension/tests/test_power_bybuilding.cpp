// Energia por predio — T1 (dado + medicao). Desenho
// `power_bybuilding_design.md` §2.2/§9.
//
// O teste trava a UNIDADE e o CONTRATO da medicao:
//   * t/dia planejado = capacity x output_scale x clamp(last_utilization,0,1);
//   * MWh/dia = mwh_per_t x t/dia (sem conversao escondida);
//   * so' predio industrial (recipe >= 0 || input_product >= 0);
//   * produto/intensidade ausente ou <= 0 = 0 MWh (nunca numero inventado);
//   * a flag `power_bybuilding` e' inerte e o setter descarta lixo.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' o mundo de bolso e o
// estado extra (predio) e' montado no teste. Os valores de intensidade sao os
// declarados na tabela §2.3 (aluminio 15, chips 7.830 MWh/t).
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/power_bybuilding.h"
#include "sim/sim_types.h"

#include <map>
#include <string>

using doctest::Approx;

namespace {

ogs::Building industrial_building(double capacity, double output_scale,
		double last_utilization) {
	ogs::Building building;
	building.id = "TEST-INDUSTRIAL";
	building.recipe = 0;  // industrial
	building.output_product = 0;
	building.capacity = capacity;
	building.output_scale = output_scale;
	building.last_utilization = last_utilization;
	return building;
}

}  // namespace

TEST_CASE("power_bybuilding: so' predio industrial entra no fisico") {
	ogs::Building industrial = industrial_building(10.0, 1.0, 1.0);
	CHECK(ogs::power_building_is_industrial(industrial));

	ogs::Building primary_recipe;
	primary_recipe.recipe = -1;
	primary_recipe.input_product = -1;
	CHECK_FALSE(ogs::power_building_is_industrial(primary_recipe));

	// Receita industrial OU insumo de fabrica: a mesma condicao de
	// `production.cpp:497` para aplicar `power_industry_factor`.
	ogs::Building input_only;
	input_only.recipe = -1;
	input_only.input_product = 3;
	CHECK(ogs::power_building_is_industrial(input_only));
}

TEST_CASE("power_bybuilding: t/dia planejado usa a operacao do dia anterior") {
	ogs::Building building = industrial_building(10.0, 0.5, 0.4);
	CHECK(ogs::power_building_plan_t(building) == Approx(2.0));

	// Clamp da utilizacao: nao passa de 1 e nao fica negativa.
	building.last_utilization = 2.0;
	CHECK(ogs::power_building_plan_t(building) == Approx(5.0));
	building.last_utilization = -0.5;
	CHECK(ogs::power_building_plan_t(building) == Approx(0.0));

	// Capacidade/output_scale negativos nao viram consumo negativo.
	building = industrial_building(-10.0, -0.5, 1.0);
	CHECK(ogs::power_building_plan_t(building) == Approx(0.0));
}

TEST_CASE("power_bybuilding: MWh/dia = MWh/t x t/dia") {
	const std::map<std::string, double> intensity = {
		{"aluminum_ingot", 15.0},
		{"chips", 7830.0},
		{"steel", 0.5},
	};
	// 2 t/dia de aluminio a 15 MWh/t.
	ogs::Building building = industrial_building(4.0, 1.0, 0.5);
	CHECK(ogs::power_physical_plan_mwh(intensity, "aluminum_ingot", building)
		== Approx(30.0));
	// 1 t/dia de chips a 7.830 MWh/t: a unidade e' MWh/t (nao kWh/t).
	building = industrial_building(1.0, 1.0, 1.0);
	CHECK(ogs::power_physical_plan_mwh(intensity, "chips", building)
		== Approx(7830.0));
	CHECK(ogs::power_physical_plan_mwh(intensity, "steel", building)
		== Approx(0.5));
	// Produto ausente ou intensidade invalida = 0 (declare a lacuna).
	CHECK(ogs::power_physical_plan_mwh(intensity, "absent_product", building)
		== Approx(0.0));
	const std::map<std::string, double> bad = {
		{"absent_product", 0.0},
		{"negative", -1.0},
	};
	CHECK(ogs::power_physical_plan_mwh(bad, "absent_product", building)
		== Approx(0.0));
	CHECK(ogs::power_physical_plan_mwh(bad, "negative", building)
		== Approx(0.0));
}

TEST_CASE("power_bybuilding: flag OFF por default e setter descarta lixo") {
	ogs::test::PocketWorld world;
	CHECK_FALSE(world.ws.power_bybuilding);
	CHECK(world.ws.power_intensity_mwh_per_t.empty());

	world.core.set_power_bybuilding(true);
	CHECK(world.ws.power_bybuilding);

	world.core.set_power_intensity({
		{"aluminum_ingot", 15.0},
		{"zero", 0.0},
		{"negative", -3.0},
	});
	CHECK(world.ws.power_intensity_mwh_per_t.size() == 1);
	CHECK(world.ws.power_intensity_mwh_per_t.at("aluminum_ingot")
		== Approx(15.0));

	// Reaplicar troca o mapa inteiro (nenhum valor velho sobrevive).
	world.core.set_power_intensity({{"steel", 0.5}});
	CHECK(world.ws.power_intensity_mwh_per_t.size() == 1);
	CHECK(world.ws.power_intensity_mwh_per_t.count("aluminum_ingot") == 0);

	world.core.set_power_bybuilding(false);
	CHECK_FALSE(world.ws.power_bybuilding);
}
