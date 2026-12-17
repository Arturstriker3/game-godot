#pragma once
// R8.6 (rework.vehicle_seed) — semente dia-0 de fabricas de veiculos
// (`truck`, `cargo_ship`, `cargo_plane`) e da cadeia companheira ausente
// (insumos sem NENHUMA planta dia-0 no mundo). Tabela de capacidade ABSOLUTA
// por pais (padrao da semente das eletricas), nao `producers x ancora`.
// docs/economy/vehicle_seed.md secao 8/9; decisao D-158 no GAME_STATE.md.
#include "sim_types.h"
#include "world_state.h"

#include <string>
#include <vector>

namespace ogs {
namespace vehicle_seed {

// Especificacao de uma planta da tabela (uma linha por planta declarada).
struct PlantSpec {
	std::string good;      // bem produzido (`truck`, `naval_hull`, ...)
	std::string nation;    // ISO3
	double capacity = 0.0; // t/dia (1 t = 1 veiculo para os finais)
	bool companion = false;
};

// Linha executavel do plano: bem, nacao, cidade-anfitria, receita e custo
// de livro. A aplicacao e' feita por `SimCore::seed_vehicle_day0`.
struct Row {
	std::string good;
	std::string nation;
	std::string city;
	std::string building_id;
	int product = -1;
	int recipe = -1;
	double capacity = 0.0;
	double cost = 0.0;
};

struct Plan {
	std::vector<Row> rows;
	int missing_city = 0;
	int missing_recipe = 0;
};

// Plantas finais da tabela declarada (18 plantas, 20/4/1 t/dia).
const std::vector<PlantSpec>& vehicle_plants();

// Cadeia companheira derivada (`capacity_from` dos finais): insumos sem
// planta dia-0 no mundo, nos mesmos paises/cidades dos consumidores.
std::vector<PlantSpec> companion_plants();

// Valida a tabela: capacidades finitas e >= kMinCapacity, shares somam 1 por
// bem final, totais e contagem esperados. Devolve false com mensagem.
bool validate(std::string* error);

// Cidade-anfitria determinista: maior `simulation_population` da nacao;
// empate -> capital; empate -> menor id. Reutilizada pela R8.7.
int host_city_index(const WorldState& ws, const std::string& nation);

// Plano deterministico para o mundo: cidade-anfitria = maior cidade do pais
// (capital no empate; id asc no desempate final), receita do produto e ids
// `SEED-<good>[-<n>]-<city>`.
Plan plan(const WorldState& ws);

// Regra unica da flag: ON exige day0_goods ON (mundo novo).
bool resolve_flag(bool requested, bool day0_goods, std::string* error);

}  // namespace vehicle_seed
}  // namespace ogs
