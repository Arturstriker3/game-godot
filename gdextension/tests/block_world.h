#pragma once
// Fixture "mundo de bloco" dos testes unitarios C++ (FASE Blocos / F0.2).
//
// Um BlocoWorld monta um WorldState MINIMO a partir de
// tests/fixtures/blocks/<bloco>.json: 2-3 cidades sinteticas, poucos bens,
// predios/portos/frota (ou plano de safra/silo, ou jornada/rampa/jazida da
// producao) declarados. NAO carrega o
// mundo real, NAO usa o Godot
// e NAO contem dado de jogo — os numeros existem so para a fase ser coerente e
// deterministica. Ver docs/economy/blocks/README.md ("A fixture nao e dado").
//
// Contrato:
//   * `core` guarda uma referencia para `ws` — BlockWorld nao e copiavel;
//   * os indices derivados (cidade/nacao/predios) sao reconstruidos aqui;
//   * a frota declarada no fixture substitui a frota derivada de `init_fleets`
//     (os indices de produto continuam sendo resolvidos por `init_fleets`);
//   * a carga em transito declarada (`in_transit`) entra como embarque ja'
//     agendado; `phase_arrival` e' quem faz o ciclo de vida;
//   * o teste chama as fases publicas de `SimCore` (ex.: prologue,
//     phase_prices, phase_trade), nunca membros privados.

#include "sim/world_state.h"
#include "sim/sim_core.h"

#include <cstddef>
#include <string>

namespace ogs::test {

// Caminho absoluto de uma fixture de bloco (OPENGS_SOURCE_DIR fixado no CMake).
// `name` e' o nome do arquivo, com ou sem `.json`.
std::string block_fixture_path(const std::string& name);

struct BlockWorld {
	WorldState ws;
	SimCore core{ws};

	// Carrega e monta a fixture. `fixture` e' o nome do arquivo em
	// tests/fixtures/blocks/ (ex.: "market_3c.json").
	explicit BlockWorld(const std::string& fixture);
	BlockWorld(const BlockWorld&) = delete;
	BlockWorld& operator=(const BlockWorld&) = delete;

	// Indice do bem pelo id (-1 se ausente).
	int product(const std::string& id) const;
	// Indice da receita pelo id (-1 se ausente).
	int recipe(const std::string& id) const;
	// Indice da cidade pelo id; aborta o teste se ausente.
	std::size_t city_index(const std::string& id) const;
	// Cidade pelo id; aborta o teste se ausente.
	const City& city(const std::string& id) const;
	City& city(const std::string& id);
	// Predio pelo id (nullptr se ausente).
	Building* building(const std::string& id);
	const Building* building(const std::string& id) const;
};

} // namespace ogs::test
