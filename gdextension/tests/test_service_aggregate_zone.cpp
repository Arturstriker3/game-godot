// FIX da dieta (ESCALA §12.13) — contrato de zona do agregado de servico.
//
// O QA pos-dieta encontrou o solo comercial quebrado no caminho agregado:
// `zone_usage(ZONE_COM)` contava apenas as firmas individuais e ignorava os
// `service_aggregates`, entao a zona parecia vazia e o crescimento era
// aprovado sem solo. Este teste prova:
//   * o uso COM soma os jobs do agregado (mesma unidade das individuais);
//   * cidade com COM lotada barra `service_open`/`service_open_funded`;
//   * com folga, o mesmo crescimento e' aceito e atualiza o agregado.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/urban_land.h"
#include "sim/urban_types.h"
#include "sim/world_state.h"

#include <cmath>

using doctest::Approx;

namespace {

// Capacidade COM = area_m2 x FAR(LOW=1,0) / 25 m2 por trabalhador.
// 0,002 km2 = 80 trabalhadores; 0,01 km2 = 400.
constexpr double kComAreaFull = 0.002;
constexpr double kComAreaRoom = 0.01;

void configure_world(ogs::test::PocketWorld& world, double com_km2) {
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	world.ws.services_loaded = true;
	ogs::ServiceSector& definition = world.ws.service_sectors[0];
	definition.id = "s0";
	definition.name_pt = "s0";
	definition.name_en = "s0";
	definition.name_es = "s0";
	definition.price = 1.0;
	definition.jobs_per_unit = 2.0;
	definition.capital_per_unit = 1.0;
	definition.min_capacity = 5.0;
	definition.pop_share[0] = 1.0;

	world.ws.land.assign(world.ws.cities.size(), ogs::CityLand{});
	for (ogs::CityLand& land : world.ws.land) {
		land.area_km2[ogs::ZONE_COM] = com_km2;
		land.max_density[ogs::ZONE_COM] = ogs::DENSITY_LOW;
		land.zone_fill[ogs::ZONE_COM] = 1.0;
	}

	ogs::City& city = world.ws.cities[0];
	city.service_cash = ogs::port_to_money(1000.0);
	city.pop.savings = ogs::port_to_money(0.0);
	city.service_wage = 0.2;
	city.power_service_factor = 1.0;
	// Caminho ON: o entrante generico e' absorvido pelo agregado.
	world.ws.service_tail_aggregate = true;
}

void add_full_aggregate(ogs::test::PocketWorld& world) {
	ogs::City& city = world.ws.cities[0];
	ogs::ServiceAggregate aggregate;
	aggregate.city = city.id;
	aggregate.sector = 0;
	aggregate.count = 4;
	aggregate.capacity = 40.0;   // 80 jobs / 2 jobs_per_unit
	aggregate.jobs = 80.0;
	aggregate.workers = 80.0;
	aggregate.capital_left = 100.0;
	aggregate.name_seed = 12345ULL;
	world.ws.service_aggregates.push_back(std::move(aggregate));
	world.core.rebuild_service_indexes();
}

}  // namespace

TEST_CASE("FIX dieta: zone_usage COM inclui os jobs do agregado") {
	ogs::test::PocketWorld world;
	configure_world(world, kComAreaFull);
	add_full_aggregate(world);

	CHECK(ogs::urban_land::zone_usage(
		world.ws, 0, ogs::ZONE_COM) == Approx(80.0));
	CHECK(ogs::urban_land::zone_occupancy(
		world.ws, 0, ogs::ZONE_COM) == Approx(1.0));
	CHECK_FALSE(ogs::urban_land::zone_has_room(
		world.ws, 0, ogs::ZONE_COM, 1.0));
}

TEST_CASE("FIX dieta: COM lotada barra o crescimento do agregado") {
	ogs::test::PocketWorld world;
	configure_world(world, kComAreaFull);
	add_full_aggregate(world);
	ogs::City& city = world.ws.cities[0];
	REQUIRE(world.ws.service_aggregates.size() == 1);
	ogs::ServiceAggregate& aggregate = world.ws.service_aggregates[0];

	// A empresa nova ocuparia 2 jobs; a zona ja' esta' exatamente cheia.
	CHECK_FALSE(world.core.service_open(city, 0, 1.0, 1.0));
	CHECK(aggregate.count == 4);
	CHECK(aggregate.jobs == Approx(80.0));
	CHECK(aggregate.capacity == Approx(40.0));
	// A decisao barrada sinaliza demanda de zona (W2), nunca falha em silencio.
	CHECK(world.ws.land[0].zone_demand[ogs::ZONE_COM] > 0.0);

	// O caminho financiado (projeto concluido) usa a MESMA checagem.
	CHECK_FALSE(world.core.service_open_funded(city, 0, 1.0, 1.0, 0.0));
	CHECK(aggregate.count == 4);
	CHECK(aggregate.jobs == Approx(80.0));
	CHECK(world.ws.land[0].zone_demand[ogs::ZONE_COM] > 0.0);
}

TEST_CASE("FIX dieta: COM com folga aceita e atualiza o agregado") {
	ogs::test::PocketWorld world;
	configure_world(world, kComAreaRoom);
	add_full_aggregate(world);
	ogs::City& city = world.ws.cities[0];
	REQUIRE(world.ws.service_aggregates.size() == 1);
	ogs::ServiceAggregate& aggregate = world.ws.service_aggregates[0];
	REQUIRE(ogs::urban_land::zone_has_room(
		world.ws, 0, ogs::ZONE_COM, 2.0));

	CHECK(world.core.service_open(city, 0, 1.0, 1.0));
	CHECK(aggregate.count == 5);
	CHECK(aggregate.jobs == Approx(82.0));
	CHECK(aggregate.capacity == Approx(41.0));
	CHECK(ogs::urban_land::zone_usage(
		world.ws, 0, ogs::ZONE_COM) == Approx(82.0));
}
