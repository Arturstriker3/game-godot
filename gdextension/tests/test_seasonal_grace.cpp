// R5a - conserto do caso sazonal da D-126 (sonda r5a_falencias_diag.md).
//
// A fazenda de trigo de CHL-SAN e' lucrativa no ciclo completo, mas a
// entressafra dura mais que os 50 dias de `crisis.mothball_days`: ela
// acumulava `loss_days` no periodo sem colheita, hibernava e era leiloada no
// 60o dia de manutencao impaga, 14 dias antes da safra seguinte. A regra
// `seasonal_offseason_grace` (atras de `people_rework.cohorts`) pausa o
// RELOGIO DE EXECUCAO fora da janela de colheita do plano.
//
// Nenhum numero aqui e' dado de simulacao: o fixture e' o mundo de bolso e as
// janelas existem so' para posicionar o dia dentro/fora da colheita.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/agriculture.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <stdexcept>
#include <string>
#include <vector>

namespace {

ogs::Building* building_by_id(ogs::test::PocketWorld& world,
		const std::string& id) {
	ogs::Building* found = world.building(id);
	if (found == nullptr) {
		throw std::runtime_error("pocket_world: predio ausente: " + id);
	}
	return found;
}

ogs::CropSeasonPlan window(int plant_start, int plant_end,
		int harvest_start, int harvest_end) {
	ogs::CropSeasonPlan season;
	season.plant_start_doy = plant_start;
	season.plant_end_doy = plant_end;
	season.harvest_start_doy = harvest_start;
	season.harvest_end_doy = harvest_end;
	season.share = 1.0;
	return season;
}

// Dia civil que cai na doy pedida (2027 e' o ano inicial; doy 1 = dia 0).
void set_doy(ogs::test::PocketWorld& world, int doy) {
	world.ws.day = doy - 1;
}

} // namespace

TEST_CASE("R5a: fazenda sazonal pausa o relogio fora da janela de colheita") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	ogs::Building* farm = building_by_id(world, "AGRA_FARM");
	farm->output_product = wheat;
	// Colheita em meados do ano (doy 200..250); plantio antes (100..150).
	std::vector<ogs::CropSeasonPlan> seasons{
		window(100, 150, 200, 250)};
	world.core.set_crop_plan("AGRA", wheat, 100.0, 3.0, seasons);
	world.ws.people_rework.cohorts = true;

	// Dia 1 (doy 1): entre a colheita anterior e o proximo plantio/colheita.
	set_doy(world, 1);
	CHECK(world.core.seasonal_offseason_grace(*farm));

	// Dentro da janela de plantio: a lavoura ainda nao vende, mas o custo de
	// plantio e' capital de giro -- o relogio continua pausado.
	set_doy(world, 120);
	CHECK(world.core.seasonal_offseason_grace(*farm));

	// Dentro da janela de colheita ha' venda possivel: o relogio corre.
	set_doy(world, 210);
	CHECK_FALSE(world.core.seasonal_offseason_grace(*farm));
}

TEST_CASE("R5a: sem a flag do R5a o caminho e' o legado (bit a bit)") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	ogs::Building* farm = building_by_id(world, "AGRA_FARM");
	farm->output_product = wheat;
	std::vector<ogs::CropSeasonPlan> seasons{
		window(100, 150, 200, 250)};
	world.core.set_crop_plan("AGRA", wheat, 100.0, 3.0, seasons);
	world.ws.people_rework.cohorts = false;
	set_doy(world, 1);
	CHECK_FALSE(world.core.seasonal_offseason_grace(*farm));
}

TEST_CASE("R5a: zumbi de verdade (sem safra prometida) continua no relogio") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	const int timber = world.product("timber");
	REQUIRE(wheat >= 0);
	REQUIRE(timber >= 0);
	ogs::Building* farm = building_by_id(world, "AGRA_FARM");
	world.ws.people_rework.cohorts = true;
	set_doy(world, 1);

	// (a) Par sem plano de safra: nenhuma promessa de colheita, relogio corre.
	farm->output_product = timber;
	CHECK_FALSE(world.core.seasonal_offseason_grace(*farm));

	// (b) Plano com janela mas SEM safra prometida (area/rendimento zerados):
	// `set_crop_plan` recusa a definicao, entao o par continua sem plano.
	std::vector<ogs::CropSeasonPlan> seasons{window(100, 150, 200, 250)};
	world.core.set_crop_plan("AGRA", wheat, 0.0, 3.0, seasons);
	world.core.set_crop_plan("AGRA", wheat, 100.0, 0.0, seasons);
	farm->output_product = wheat;
	CHECK_FALSE(world.core.seasonal_offseason_grace(*farm));
}

TEST_CASE("R5a: predio nao agricola nunca entra na carencia sazonal") {
	ogs::test::PocketWorld world;
	ogs::Building* sawmill = building_by_id(world, "PORTUS_SAWMILL");
	REQUIRE(sawmill->recipe >= 0);
	world.ws.people_rework.cohorts = true;
	set_doy(world, 1);
	CHECK_FALSE(world.core.seasonal_offseason_grace(*sawmill));
}
