// ESCALA §17.13/B1: seed dos portos reais (`ports_day0`).
//
// O nucleo recebe os portos do GDScript. Com a flag ON, o dicionario do porto
// traz `capacity_t_per_day` (K_p(0) = a_n * R_p / 365) e
// `init_port_capacities` NAO pode sobrescreve-la pela formula de populacao.
// OFF (ou porto sem o campo) continua exatamente a formula antiga.
#include "doctest/doctest.h"

#include "pocket_world.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <cmath>

using ogs::test::PocketWorld;

namespace {

ogs::Port make_port(const char* id, bool data_capacity, double capacity,
                    const char* host) {
    ogs::Port port;
    port.id = id;
    port.name = id;
    port.nation = "AAA";
    port.landmass = "L1";
    port.host_city = host;
    port.data_capacity = data_capacity;
    port.center = {1000.0, 500.0};
    if (data_capacity) {
        port.base_capacity_t_per_day = capacity;
        port.capacity_t_per_day = capacity;
    }
    return port;
}

} // namespace

TEST_CASE("ports_day0: capacidade do arquivo vence a formula de populacao") {
    PocketWorld world;
    world.ws.ports.clear();
    world.ws.ports.push_back(make_port("AAA-DATA", true, 1234.5, "AGRA"));
    world.core.init_port_capacities();

    REQUIRE(world.ws.ports.size() == 1);
    CHECK(world.ws.ports[0].data_capacity);
    CHECK(std::abs(world.ws.ports[0].base_capacity_t_per_day - 1234.5) < 1e-9);
    CHECK(std::abs(world.ws.ports[0].capacity_t_per_day - 1234.5) < 1e-9);
    CHECK(world.ws.ports[0].host_city == "AGRA");
}

TEST_CASE("ports_day0: porto no_data fica com capacidade 0 declarada") {
    PocketWorld world;
    world.ws.ports.clear();
    world.ws.ports.push_back(make_port("AAA-NODATA", true, 0.0, "AGRA"));
    world.core.init_port_capacities();

    REQUIRE(world.ws.ports.size() == 1);
    CHECK(world.ws.ports[0].data_capacity);
    CHECK(world.ws.ports[0].base_capacity_t_per_day == 0.0);
    CHECK(world.ws.ports[0].capacity_t_per_day == 0.0);
}

TEST_CASE("ports_day0: OFF mantem a formula por populacao byte a byte") {
    PocketWorld world;
    world.ws.ports.clear();
    world.ws.ports.push_back(make_port("AAA-LEGACY", false, 9999.0, "AGRA"));
    world.core.init_port_capacities();

    REQUIRE(world.ws.ports.size() == 1);
    // Fixture: AGRA tem simulation_population = 1.000.000 e a formula e'
    // 1.000 + 0,002 x pop = 3.000 t/dia (o valor 9999 nao e' lido no OFF).
    CHECK_FALSE(world.ws.ports[0].data_capacity);
    CHECK(std::abs(world.ws.ports[0].base_capacity_t_per_day - 3000.0) < 1e-9);
    CHECK(std::abs(world.ws.ports[0].capacity_t_per_day - 3000.0) < 1e-9);
}

TEST_CASE("ports_day0: sem sede resolve a cidade e preserva a capacidade") {
    PocketWorld world;
    world.ws.ports.clear();
    world.ws.ports.push_back(make_port("AAA-NOHOST", true, 77.0, ""));
    world.core.init_port_capacities();

    REQUIRE(world.ws.ports.size() == 1);
    CHECK(world.ws.ports[0].data_capacity);
    CHECK(world.ws.ports[0].host_city == "AGRA");
    CHECK(std::abs(world.ws.ports[0].capacity_t_per_day - 77.0) < 1e-9);
}
