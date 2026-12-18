cmake_minimum_required(VERSION 3.25)

project(economy_gdextension LANGUAGES CXX)

# Evita que o Godot tente importar os .obj/.a da pasta de build como recursos.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/.gdignore" "")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Testes unitários C++ do núcleo de simulação (FASE 2, docs/testing/cpp_unit_tests.md).
# Compilam opengs_sim + doctest e NÃO dependem de godot-cpp. Para rodar só eles:
#   cmake -S gdextension -B gdextension/build-unit-tests -G Ninja \
#         -DOPENGS_BUILD_UNIT_TESTS=ON -DOPENGS_BUILD_EXTENSION=OFF
option(OPENGS_BUILD_UNIT_TESTS "Compila o executável sim_unit_tests (núcleo C++, sem Godot)" OFF)
# A DLL do Godot (godot-cpp) continua sendo o alvo padrão do projeto.
option(OPENGS_BUILD_EXTENSION "Compila a DLL economy_gdextension (requer godot-cpp)" ON)

if(OPENGS_BUILD_EXTENSION)
    # godot-cpp: use -DGODOTCPP_DIR ou a variável de ambiente GODOTCPP_DIR.
    if(NOT DEFINED GODOTCPP_DIR)
        if(DEFINED ENV{GODOTCPP_DIR})
            set(GODOTCPP_DIR "$ENV{GODOTCPP_DIR}" CACHE PATH "Caminho do godot-cpp")
        else()
            message(FATAL_ERROR "Defina -DGODOTCPP_DIR=<pasta do godot-cpp>, a variável de ambiente GODOTCPP_DIR, ou configure com -DOPENGS_BUILD_EXTENSION=OFF.")
        endif()
    endif()
    set(GODOTCPP_API_VERSION "4.7" CACHE STRING "Versão da API do Godot alvo")
    add_subdirectory(
        "${GODOTCPP_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/godot-cpp"
        EXCLUDE_FROM_ALL
    )
endif()

# ---------------------------------------------------------------------------
# opengs_sim — o núcleo da simulação como biblioteca estática C++ pura (A1a).
# STL e o nlohmann vendorizado apenas: NADA de godot-cpp aqui, para que um
# executável headless (CLI) rode o mundo com a mesma ordem do dia. A DLL do
# Godot consome esta biblioteca e só converte tipos na borda (edge/).
# ---------------------------------------------------------------------------
add_library(opengs_sim STATIC
    src/sim/profiling.cpp
    src/sim/sim_core.cpp
    src/sim/sim_day.cpp
    src/sim/blocks/money/bop.cpp
    src/sim/blocks/money/exchange.cpp
    src/sim/blocks/logistics/arrival.cpp
    src/sim/blocks/logistics/fleets.cpp
    src/sim/blocks/logistics/freight.cpp
    src/sim/blocks/logistics/ports.cpp
    src/sim/fleet_diag.cpp
    src/sim/blocks/market/trade.cpp
    src/sim/blocks/market/b2b.cpp
    src/sim/blocks/market/arbitrage.cpp
    src/sim/blocks/market/phase.cpp
    src/sim/blocks/market/food_trade.cpp
    src/sim/blocks/market/goods_trade.cpp
    src/sim/blocks/market/national.cpp
    src/sim/blocks/market/world.cpp
    src/sim/blocks/production/recipe.cpp
    src/sim/blocks/production/production_day.cpp
    src/sim/blocks/production/raw.cpp
    src/sim/blocks/production/mines.cpp
    src/sim/blocks/production/efficiency.cpp
    src/sim/blocks/agri/agriculture.cpp
    src/sim/blocks/agri/seasonal_credit.cpp
    src/sim/balance.cpp
    src/sim/blocks/money/bank_credit.cpp
    src/sim/blocks/money/bank_capital.cpp
    src/sim/blocks/money/bank_seed.cpp
    src/sim/blocks/money/bank_period.cpp
    src/sim/blocks/money/bank_crisis.cpp
    src/sim/blocks/money/deposit.cpp
    src/sim/blocks/crisis/crisis.cpp
    src/sim/ai_brain.cpp
    src/sim/blocks/money/stock.cpp
    src/sim/blocks/money/central_bank.cpp
    src/sim/blocks/money/monetary.cpp
    src/sim/blocks/agri/storage.cpp
    src/sim/blocks/market/price_day.cpp
    src/sim/blocks/market/clamp.cpp
    src/sim/blocks/market/cost.cpp
    src/sim/blocks/power/dispatch.cpp
    src/sim/blocks/power/interconnect.cpp
    src/sim/blocks/power/plants.cpp
    src/sim/blocks/power/retail.cpp
    src/sim/blocks/power/power_bybuilding.cpp
    src/sim/blocks/consumption/income.cpp
    src/sim/blocks/consumption/basket.cpp
    src/sim/blocks/consumption/maslow.cpp
    src/sim/blocks/consumption/consume.cpp
    src/sim/blocks/people/labor_day.cpp
    src/sim/blocks/people/wages.cpp
    src/sim/services.cpp
    src/sim/day0_realistic.cpp
    src/sim/food_price_anchor.cpp
    src/sim/blocks/money/fiscal.cpp
    src/sim/blocks/money/treasury.cpp
    src/sim/blocks/money/state_levers.cpp
    src/sim/blocks/money/fx.cpp
    src/sim/blocks/crisis/investment.cpp
    src/sim/blocks/production/industry_investment.cpp
    src/sim/blocks/production/plant_maintenance.cpp
    src/sim/blocks/production/construction.cpp
    src/sim/blocks/people/demography.cpp
    src/sim/blocks/people/cohorts.cpp
    src/sim/blocks/people/strata.cpp
    src/sim/region.cpp
    src/sim/blocks/people/migration.cpp
    src/sim/property.cpp
    src/sim/urban_land.cpp
    src/sim/blocks/money/city_gov.cpp
    src/sim/housing.cpp
    src/sim/blocks/people/informal.cpp
    src/sim/blocks/people/dissatisfaction.cpp
    src/sim/blocks/people/mortality.cpp
    src/sim/blocks/people/underemployment.cpp
    src/sim/scenario_fixture.cpp
    src/sim/commands.cpp
    src/sim/actions.cpp
    src/sim/potential_demand.cpp
    src/sim/bootstrap.cpp
    src/sim/goods_seed.cpp
    src/sim/goods_seed_apply.cpp
    src/sim/vehicle_seed.cpp
    src/sim/vehicle_seed_apply.cpp
    src/sim/vehicle_inputs.cpp
    src/sim/vehicle_inputs_apply.cpp
    src/sim/vehicle_pop_demand.cpp
    src/sim/ai/ai_templates.cpp
    src/sim/ai/ai_view.cpp
    src/sim/ai/ai_risk.cpp
    src/sim/ai/ai_private.cpp
    src/sim/ai/ai_group.cpp
    src/sim/ai/ai_government.cpp
    src/sim/ai/ai_storage.cpp
    src/sim/ai/ai_phase.cpp
    src/sim/save_value.cpp
    src/sim/save_state.cpp
    src/sim/save/money_io.cpp
    src/sim/save/city.cpp
    src/sim/save/pop.cpp
    src/sim/save/region.cpp
    src/sim/save/power.cpp
    src/sim/save/finance.cpp
    src/sim/save_definitions.cpp
)

target_include_directories(opengs_sim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

set_target_properties(opengs_sim PROPERTIES
    CXX_EXTENSIONS OFF
    # A estática entra na DLL compartilhada: precisa de PIC.
    POSITION_INDEPENDENT_CODE ON
)

# ---------------------------------------------------------------------------
# economy_gdextension — a DLL do Godot: registra a classe e faz a ponte de
# tipos (edge/). O resto (sim/) vem de opengs_sim.
# ---------------------------------------------------------------------------
if(OPENGS_BUILD_EXTENSION)
add_library(economy_gdextension SHARED
    src/register_types.cpp
    src/economy_sim.cpp
    src/edge/commands_bridge.cpp
    src/edge/definitions_loader.cpp
    src/edge/save_load.cpp
    src/edge/status_cache.cpp
    src/edge/status_city.cpp
    src/edge/status_nation.cpp
    src/edge/value_bridge.cpp
)

target_link_libraries(economy_gdextension PRIVATE godot-cpp opengs_sim)

# Perfil por fase do tick (src/sim/profiling.h): só no build de desenvolvimento.
# Em release OGS_PROFILING não é definido e as macros OGS_SIM_* expandem para
# `((void)0)` — custo zero, nenhum steady_clock::now(), nenhum símbolo.
#
# OGS_PROFILE_RELEASE=ON liga o mesmo perfil num build Release. É um build de
# MEDIÇÃO (A0, docs/plans/perf_pop_financas_plano.md): o release publicado
# continua sem perfil e o perfil adiciona só um relógio por fase por dia.
# Use uma pasta própria (gdextension/build-profile-release) — ela escreve a DLL
# no mesmo nome template_release do build normal.
#
# Vale para os DOIS alvos: o perfil vive no núcleo (opengs_sim) e as macros de
# escopo também aparecem na fachada.
# FASE 0 MT (docs/economy/parallel_sim.md sec 6): o perfil por fase entra em
# Debug E Release. O custo quando desligado no runtime (`OGS_PROFILE` ausente /
# `set_profiling(false)`) e so a checagem do toggle: nenhum relogio e lido e
# nenhum contador e guardado. `OGS_PROFILE_RELEASE` fica por compatibilidade.
option(OGS_PROFILE_RELEASE "Compatibilidade: o perfil agora entra em Debug e Release" ON)
target_compile_definitions(opengs_sim PRIVATE OGS_PROFILING)
target_compile_definitions(economy_gdextension PRIVATE OGS_PROFILING)

get_target_property(WE_GODOTCPP_PLATFORM godot-cpp GODOTCPP_PLATFORM)
get_target_property(WE_GODOTCPP_TARGET godot-cpp GODOTCPP_TARGET)
get_target_property(WE_GODOTCPP_ARCH godot-cpp GODOTCPP_ARCH)

set_target_properties(economy_gdextension PROPERTIES
    CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    PREFIX ""
    OUTPUT_NAME "economy_gdextension.${WE_GODOTCPP_PLATFORM}.${WE_GODOTCPP_TARGET}.${WE_GODOTCPP_ARCH}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin"
)

# Runtime C++ estático no MinGW: a DLL não exige libstdc++/libgcc ao lado.
if(MINGW)
    target_link_options(economy_gdextension PRIVATE -static -static-libgcc -static-libstdc++)
endif()
endif() # OPENGS_BUILD_EXTENSION

# ---------------------------------------------------------------------------
# opengs_sim_cli — executável headless (A1): roda N dias SÓ do núcleo a partir
# de um snapshot JSON e grava o mundo resultante no MESMO formato, para a
# comparação campo a campo contra o replay do Godot
# (tools/world_equivalence_compare.py). Não usa godot-cpp: linka só opengs_sim.
# ---------------------------------------------------------------------------
add_executable(opengs_sim_cli src/cli/main.cpp)

target_link_libraries(opengs_sim_cli PRIVATE opengs_sim)

set_target_properties(opengs_sim_cli PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin"
)

# Runtime C++ estático no MinGW: o .exe roda sem libstdc++/libgcc ao lado.
if(MINGW)
    target_link_options(opengs_sim_cli PRIVATE -static -static-libgcc -static-libstdc++)
endif()

# ---------------------------------------------------------------------------
# sim_unit_tests — testes unitários do núcleo em Milissegundos (FASE 2).
# Header-only doctest (MIT, gdextension/third_party/doctest) + opengs_sim.
# Nada de godot-cpp: o alvo compila e roda no headless da máquina.
# Documentação (compilar, rodar, fixture, teste novo):
# docs/testing/cpp_unit_tests.md.
# ---------------------------------------------------------------------------
if(OPENGS_BUILD_UNIT_TESTS)
    add_executable(sim_unit_tests
        tests/main.cpp
        tests/pocket_world.cpp
        tests/block_world.cpp
        tests/block_contract.cpp
        tests/test_bank.cpp
        tests/test_bank_rework.cpp
        tests/test_bank_resolution.cpp
        tests/test_efficiency.cpp
        tests/test_mass_balance.cpp
        tests/test_military_goods.cpp
        tests/test_roundtrip.cpp
        tests/test_determinism.cpp
        tests/test_crisis.cpp
        tests/test_ai_brain.cpp
        tests/test_ai_groups_mt.cpp
        tests/test_services_external_mt.cpp
        tests/test_arbitrage_mt.cpp
        tests/test_mt_determinism.cpp
        tests/test_g2_bootstrap.cpp     
        tests/test_goods_seed.cpp       
        tests/test_goods_g4_g5.cpp
        tests/test_goods_indfix.cpp
        tests/test_goods_indfix2.cpp
        tests/test_regional_cash.cpp
        tests/test_national_treasury.cpp
        tests/test_firms_own_cash.cpp
        tests/test_external_probe.cpp
    tests/test_national_layer.cpp
        tests/test_freight_owner.cpp
        tests/test_world_trade.cpp
    tests/test_goods_flow.cpp
        tests/test_services_grant.cpp
        tests/test_bop.cpp
        tests/test_save_v45.cpp
        tests/test_prices_cost.cpp
        tests/test_basket_split.cpp
        tests/test_income_close.cpp
        tests/test_basket_reanchor.cpp
        tests/test_food_price_anchor.cpp
        tests/test_services_demand.cpp
        tests/test_day0_realistic.cpp
        tests/test_service_aggregate.cpp
        tests/test_service_aggregate_day.cpp
        tests/test_service_aggregate_save.cpp
        tests/test_service_aggregate_zone.cpp
        tests/test_service_formal_aggregate.cpp
        tests/test_cohorts.cpp
    tests/test_arbitrage.cpp
        tests/test_seasonal_grace.cpp
        tests/test_maslow.cpp
        tests/test_tfr.cpp
        tests/test_employment.cpp
        tests/test_education.cpp
        tests/test_informality_default.cpp
        tests/test_informality_endogenous.cpp
        tests/test_underemployment.cpp
        tests/test_investment_endogenous.cpp
        tests/test_investment_industry.cpp
        tests/test_migration_trajectory.cpp
        tests/test_ports_day0.cpp
        tests/test_ports_budget.cpp
        tests/test_power_fuel.cpp
        tests/test_power_bybuilding.cpp
        tests/test_power_private.cpp
        tests/test_b2b.cpp
        tests/test_market_block.cpp
        tests/test_power_block.cpp
        tests/test_agri_block.cpp
        tests/test_seasonal_credit.cpp
        tests/test_logistics_block.cpp
        tests/test_crisis_block.cpp
        tests/test_production_block.cpp
        tests/test_people_block.cpp
        tests/test_consumption_block.cpp                                                               
        tests/test_money_block.cpp                                                                     
        tests/test_block_contract.cpp                                                                  
        tests/test_money.cpp
        tests/test_money_save.cpp
        tests/test_housing.cpp
        tests/test_housing_credit.cpp
        tests/test_housing_supply.cpp
        tests/test_fleet_diag.cpp
        tests/test_fleet_entities.cpp
        tests/test_fleet_freight.cpp
        tests/test_fleet_acquisition.cpp
        tests/test_fleet_replacement_signal.cpp
        tests/test_vehicle_seed.cpp
        tests/test_vehicle_inputs.cpp
        tests/test_b2b_allocation.cpp
        tests/test_market_stock_clamp.cpp
    )

    target_link_libraries(sim_unit_tests PRIVATE opengs_sim)

    target_include_directories(sim_unit_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tests"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    )

    # A fixture (tests/fixtures/pocket_world.json) é lida do worktree em
    # runtime; o caminho é fixado na compilação para o teste rodar de
    # qualquer diretório.
    target_compile_definitions(sim_unit_tests PRIVATE
        OPENGS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        OPENGS_REPO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/.."
    )

    set_target_properties(sim_unit_tests PROPERTIES
        CXX_EXTENSIONS OFF
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )

    # Runtime C++ estático no MinGW: o .exe roda sem libstdc++/libgcc ao lado.
    if(MINGW)
        target_link_options(sim_unit_tests PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

