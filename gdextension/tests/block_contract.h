#pragma once
// Contrato v1 por diff de save (FASE Blocos / F0.3).
//
// Prova que uma fase de bloco NAO ESCREVE estado persistente fora da lista
// congelada em tests/fixtures/blocks/contracts/<bloco>.writes.json. Leitura e'
// livre por desenho: o teste so olha o que mudou no save (save::to_value).
//
// Mecanismo:
//   1. serializa o mundo com save::to_value(ws, core);
//   2. achata as folhas em caminhos (ex.: "cities[0].markets[3].stock");
//   3. roda as fases do bloco (a fixture ja' passou por `prologue`);
//   4. serializa de novo e calcula o diff de folhas;
//   5. compara o diff com a lista congelada.
//
// Uma folha alterada fora da lista REPROVA. Uma entrada da lista que nao
// mudou e' AVISO (WARN), nao erro: um caso degenerado pode nao exercitar um
// caminho sem invalidar o contrato.
//
// Nada aqui e' dado de simulacao nem muda a logica do nucleo: e' so' leitura
// do save e comparacao de texto. Ver docs/economy/blocks/README.md.

#include "sim/save_value.h"

#include <map>
#include <string>
#include <vector>

namespace ogs {

class SimCore;

namespace test {

// Folhas do save achatadas: caminho -> texto canonico (tipo + valor).
using LeafMap = std::map<std::string, std::string>;

// Achata o valor em folhas. Objetos viram `a.b`; arrays viram `a[0]`.
// Contenedores vazios viram uma folha propria (`{}` / `[]`) para que criar ou
// remover um bloco vazio tambem apareca no diff.
LeafMap flatten_leaves(const save::Value& root);

// Uma folha que apareceu, sumiu ou mudou entre dois saves.
struct LeafChange {
	std::string path;
	std::string before;
	std::string after;
};

// Diferenca entre dois estados achatados, ordenada por caminho.
std::vector<LeafChange> diff_leaves(const LeafMap& before, const LeafMap& after);

// Casamento de caminho contra padrao com `*` (qualquer trecho, inclusive
// `.` e `[`). `*` casa zero ou mais caracteres. Sem `?` nem classes.
bool path_matches(const std::string& pattern, const std::string& path);

// Lista congelada de escritas permitidas de um bloco.
struct WriteContract {
	std::string block;             // ex.: "market"
	std::string fixture;           // ex.: "market_3c.json"
	std::vector<std::string> phases; // fases de bloco, em ordem
	std::vector<std::string> allow;  // caminhos/padroes permitidos
};

// Caminho absoluto de uma lista de contrato (OPENGS_SOURCE_DIR fixado no
// CMake). `name` sem `.json` vira `<name>.writes.json` (ex.: "market").
std::string contract_path(const std::string& name);

// Le a lista do disco. `error` fica vazio no sucesso.
bool load_contract(const std::string& path, WriteContract& out,
	std::string& error);

// Executa uma fase publica do bloco pelo nome. Fases suportadas hoje:
// `phase_prices`, `phase_trade`, `phase_national`, `phase_world` e
// `phase_clamp` (B4), `phase_power` e `phase_power_settle`
// (B6), `phase_agriculture` e `phase_storage` (B7), `phase_arrival` e
// `phase_fleet` (B8), `phase_crisis` (B9), `phase_production` e `phase_raw`
// (B3), `phase_labor`, `phase_demography`, `phase_strata`, `phase_migration` e
// `phase_social` (B1/B2/B4/B7), `phase_income` (B2/Consumo) e
// `phase_bank_deposits`, `phase_credit`, `phase_fiscal`, `phase_fx` e
// `phase_monetary` (B5/Dinheiro, F9.3). Nomes
// desconhecidos devolvem false com `error` preenchido — o teste de contrato
// nunca inventa uma fase.
bool run_block_phase(SimCore& core, const std::string& name,
	std::string& error);

} // namespace test
} // namespace ogs
