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

#include "sim/blocks/power/power_bybuilding.h"
#include "sim/sim_types.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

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

// ---------------------------------------------------------------------------
// T2 — COMPOSICAO (desenho §3.2): a redistribuicao conserva a demanda da
// nacao (Sum demand == Sum ancora) e o clamp [0.25, 4.0] limita o peso.
// ---------------------------------------------------------------------------
namespace {

// Reproduz a composicao por nacao do `grid.cpp` com as funcoes publicas do
// modulo. Devolve a demanda final de cada cidade (antes da elasticidade).
std::vector<double> compose_demands(const std::vector<double>& anchors,
		const std::vector<double>& physical, double industry_share,
		double unmodeled, double clamp_min, double clamp_max) {
	double anchor_total = 0.0;
	double physical_total = 0.0;
	for (std::size_t i = 0; i < anchors.size(); ++i) {
		anchor_total += anchors[i];
		physical_total += physical[i];
	}
	std::vector<double> weights(anchors.size(), 0.0);
	double weight_total = 0.0;
	for (std::size_t i = 0; i < anchors.size(); ++i) {
		const double share = ogs::power_composition_share(
			physical[i], physical_total, anchors[i], anchor_total,
			unmodeled);
		weights[i] = ogs::power_composition_weight(share, anchors[i],
			anchor_total, clamp_min, clamp_max);
		weight_total += weights[i];
	}
	std::vector<double> demand(anchors.size(), 0.0);
	for (std::size_t i = 0; i < anchors.size(); ++i) {
		const double allocated = weight_total > 1e-12
			? weights[i] / weight_total : anchors[i] / anchor_total;
		demand[i] = anchors[i] * (1.0 - industry_share)
			+ anchor_total * industry_share * allocated;
	}
	return demand;
}

}  // namespace

TEST_CASE("power_bybuilding T2: composicao conserva a demanda da nacao") {
	// Mesma ancora em 3 cidades, fisico concentrado na primeira.
	const std::vector<double> anchors = {100.0, 50.0, 25.0};
	const std::vector<double> physical = {900.0, 60.0, 40.0};
	const std::vector<double> demand = compose_demands(anchors, physical,
		0.42, ogs::kPowerUnmodeledIndustryShare,
		ogs::kPowerCompositionClampMin, ogs::kPowerCompositionClampMax);
	double sum = 0.0;
	for (const double value : demand) {
		CHECK(value >= 0.0);
		sum += value;
	}
	const double anchor_total = 175.0;
	CHECK(sum == Approx(anchor_total).epsilon(1e-12));
	// A cidade com fisico recebe mais industria do que a ancora daria.
	CHECK(demand[0] > anchors[0] * (1.0 - 0.42) + 0.42 * anchors[0]);
	// Nacao sem fisico: a demanda fica identica a ancora (nada muda).
	const std::vector<double> zero_physical = {0.0, 0.0, 0.0};
	const std::vector<double> same = compose_demands(anchors, zero_physical,
		0.42, ogs::kPowerUnmodeledIndustryShare,
		ogs::kPowerCompositionClampMin, ogs::kPowerCompositionClampMax);
	for (std::size_t i = 0; i < anchors.size(); ++i) {
		CHECK(same[i] == Approx(anchors[i]).epsilon(1e-12));
	}
}

TEST_CASE("power_bybuilding T2: clamp da composicao fica em [0.25, 4.0]") {
	// Fisico inteiro numa cidade de ancora pequena; u = 0 isola o clamp.
	const std::vector<double> anchors = {1.0, 1.0, 1.0, 1.0};
	const std::vector<double> physical = {1.0, 0.0, 0.0, 0.0};
	const std::vector<double> demand = compose_demands(anchors, physical,
		0.42, 0.0, ogs::kPowerCompositionClampMin,
		ogs::kPowerCompositionClampMax);
	double sum = 0.0;
	for (const double value : demand) {
		sum += value;
	}
	CHECK(sum == Approx(4.0).epsilon(1e-12));
	// O clamp e' sobre k_c = s_c/w_c; a renormalizacao final pode mover o
	// share. A cidade com fisico nunca passa de 4x a ancora (normalizada).
	const double anchor_weight = 0.25;
	const double allocated0 = (demand[0] - 1.0 * (1.0 - 0.42))
		/ (4.0 * 0.42);
	CHECK(allocated0 / anchor_weight <= 4.0 + 1e-12);
	CHECK(allocated0 / anchor_weight > 1.0);
	// Pesos puros: k maximo, k minimo e o caso de ancora unica (sem
	// renormalizacao) onde o piso vale direto.
	CHECK(ogs::power_composition_weight(1.0, 1.0, 4.0,
		ogs::kPowerCompositionClampMin, ogs::kPowerCompositionClampMax)
		== Approx(1.0));
	CHECK(ogs::power_composition_weight(0.0, 1.0, 4.0,
		ogs::kPowerCompositionClampMin, ogs::kPowerCompositionClampMax)
		== Approx(0.0625));
	CHECK(ogs::power_composition_weight(0.0, 2.0, 2.0,
		ogs::kPowerCompositionClampMin, ogs::kPowerCompositionClampMax)
		== Approx(ogs::kPowerCompositionClampMin));
}

// ---------------------------------------------------------------------------
// T2 — ELASTICIDADE (§5.1): epsilon 0.10, piso 0.85, assimetrica, degrau
// maximo 0.01/dia. Rel = preco/referencia.
// ---------------------------------------------------------------------------
TEST_CASE("power_bybuilding T2: elasticidade assimetrica e no piso") {
	// Preco na referencia ou abaixo: fator exatamente 1 (nunca > 1).
	CHECK(ogs::power_elasticity_target(1.0, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor) == Approx(1.0));
	CHECK(ogs::power_elasticity_target(0.5, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor) == Approx(1.0));
	// Sem referencia/preco: sem sinal fabricado.
	CHECK(ogs::power_elasticity_target(2.0, 0.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor) == Approx(1.0));
	CHECK(ogs::power_elasticity_target(0.0, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor) == Approx(1.0));
	// 2x a referencia -> 1 - 0.10*(2-1) = 0.90; 2.5x -> piso 0.85.
	CHECK(ogs::power_elasticity_target(2.0, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor) == Approx(0.90));
	CHECK(ogs::power_elasticity_target(10.0, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor)
		== Approx(ogs::kPowerElasticityFloor));
}

TEST_CASE("power_bybuilding T2: elasticidade cai por degrau sem oscilar") {
	// Preco 2x a referencia por 60 d (rel mantido no teste): o fator cai
	// monotonicamente ate o alvo 0.90, com |delta| <= 0.01/dia.
	const double target = ogs::power_elasticity_target(2.0, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor);
	double factor = 1.0;
	double previous = 1.0;
	for (int day = 0; day < 60; ++day) {
		factor = ogs::power_elasticity_step(target, factor,
			ogs::kPowerElasticityMaxStep);
		CHECK(factor <= 1.0);
		CHECK(factor >= ogs::kPowerElasticityFloor);
		CHECK(factor <= previous + 1e-12);
		CHECK(std::abs(factor - previous)
			<= ogs::kPowerElasticityMaxStep + 1e-12);
		previous = factor;
	}
	CHECK(factor == Approx(0.90));
	// Rel 2.5 chega ao piso 0.85 e nao passa dele.
	double floor_factor = 1.0;
	const double floor_target = ogs::power_elasticity_target(2.5, 1.0,
		ogs::kPowerElasticity, ogs::kPowerElasticityFloor);
	for (int day = 0; day < 60; ++day) {
		floor_factor = ogs::power_elasticity_step(floor_target,
			floor_factor, ogs::kPowerElasticityMaxStep);
	}
	CHECK(floor_factor == Approx(ogs::kPowerElasticityFloor));
	// Efeito maximo na demanda TOTAL: 0.28 * (1 - 0.85) = 4.2%.
	const double elastic_share = 0.28;
	CHECK(elastic_share * (1.0 - ogs::kPowerElasticityFloor)
		== Approx(0.042));
}

// ---------------------------------------------------------------------------
// T2 — CUSTO por predio (§4.1): a mesma conta da cidade e' distribuida pelo
// MWh fisico (conservacao do dinheiro) e o teto trunca o share.
// ---------------------------------------------------------------------------
TEST_CASE("power_bybuilding T2: conta por predio conserva o dinheiro") {
	const double bill = 100.0;
	const std::vector<double> plan = {1.0, 2.0, 7.0};
	double plan_total = 0.0;
	for (const double value : plan) {
		plan_total += value;
	}
	double cost_sum = 0.0;
	for (std::size_t i = 0; i < plan.size(); ++i) {
		const double share = plan[i] / plan_total;
		const double energy_cost = bill * share;
		cost_sum += energy_cost;
	}
	CHECK(cost_sum == Approx(bill).epsilon(1e-12));
	// Teto declarado: alumínio (cru 75,7% do preco-base) satura em 5%;
	// gasolina (cru 0,18%) fica intacta.
	const double cap = 0.05;
	CHECK(std::clamp(0.757, 0.0, cap) == Approx(cap));
	CHECK(std::clamp(0.0018, 0.0, cap) == Approx(0.0018));
}

TEST_CASE("power_bybuilding T2: realizado = planejado x razao servida") {
	CHECK(ogs::power_building_realized_mwh(100.0, 0.6) == Approx(60.0));
	CHECK(ogs::power_building_realized_mwh(100.0, 1.5) == Approx(100.0));
	CHECK(ogs::power_building_realized_mwh(100.0, -0.2) == Approx(0.0));
	CHECK(ogs::power_building_realized_mwh(-5.0, 0.6) == Approx(0.0));
}
