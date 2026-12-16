#pragma once
// G2 (spec G2_bootstrap_industrial.md §3) — DEMANDA POTENCIAL NA VISÃO DA IA.
//
// Potencial[produto] de uma cidade = demanda final de `needs.json` (mesmas
// âncoras do consumo, incluindo o computador institucional) propagada para
// TRÁS pela árvore de receitas vigente, com desconto por profundidade.
//
// Regras declaradas:
//   * uma rota por produto (maior soma qty/yield entre as receitas que o
//     produzem; empate = ordem do JSON = menor índice de receita);
//   * profundidade máxima 8 (corte de ciclo);
//   * produtos sem receita (minério/fazenda primária) NÃO recebem potencial;
//   * substitutos dividem a categoria igualmente;
//   * `durable_scale` como no consumo (reposição anual de duráveis);
//   * cap = teto por produto como múltiplo da âncora final da cidade.
//
// A mesma função serve os dois usos: física (semente A, soma mundial) e sinal
// (B, piso por cidade em `snapshot_ai_view`). Nada aqui toca o mundo vivo.
#include "world_state.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ogs {

struct PotentialDemandIndex {
	// Receitas por produto de saída (índices em `WorldState::recipes`).
	std::vector<std::vector<int>> recipes_by_output;
	// Rota escolhida por produto (-1 = sem receita).
	std::vector<int> chosen_recipe;
};

// R8.5 etapa 1 (rework.fleet_replacement_signal): sinal de demanda de
// reposicao da frota a industria (docs/economy/fleet_r8.md secao R8.5).
// Leitura pura de `ws.fleet_pools` (baixas recentes x 1 veiculo / 30 dias em
// t/dia para truck/cargo_ship/cargo_plane), rateada de forma determinista
// entre as cidades da nacao proporcional a `simulation_population` (cidade de
// peso positivo; ordem estavel do vetor de cidades). Flag OFF / sem
// fleet_acquisition+entities = tudo zero (ausencia honesta, sem alocacao).
void fleet_replacement_signal_grid(const WorldState& ws,
	std::vector<double>& out);
// Ancora da cidade (vetor `ws.products`, zero fora dos 3 bens de veiculo).
void fleet_replacement_city_anchor(const WorldState& ws, int city_index,
	std::vector<double>& out);
// Total diario da nacao para um bem (0 quando o bem nao e' de veiculo ou a
// flag esta OFF).
double fleet_replacement_nation_product(const WorldState& ws,
	const std::string& nation, int product);
// Assinatura runtime do sinal para invalidar o cache mensal do piso entre
// recalculos (nao persistida). 0 com a flag OFF.
double fleet_replacement_signal_signature(const WorldState& ws);

// R8.5: regra unica de resolucao da flag `rework.fleet_replacement_signal`
// (loader e testes). Exige `fleet_acquisition` ON; sem ela a config e'
// recusada com `config_error` preenchido e a flag fica desligada. Sem pedido
// nao ha erro (OFF silencioso).
bool fleet_replacement_signal_resolve(bool requested,
	bool fleet_acquisition, std::string* config_error = nullptr);

// Monta o índice de rotas (uma vez por snapshot/semeadura).
void build_potential_demand_index(const WorldState& ws,
	PotentialDemandIndex& index);

// Potencial por produto de UMA cidade. `out` fica com `ws.products` posições.
// Sem `needs_loaded` ou cidade inválida, devolve tudo zero (ausência honesta).
// `include_fleet_signal` (R8.5): o uso A (semente fisica dia 0,
// `potential_demand_world`) passa false para manter a semente intocada; o uso
// B (piso da IA/cache) usa o default true.
void potential_demand_for_city(const WorldState& ws,
	const PotentialDemandIndex& index, int city_index,
	const AiBrainParams& params, std::vector<double>& out,
	bool include_fleet_signal = true);

// Soma mundial do potencial (âncora física da semente A).
void potential_demand_world(const WorldState& ws,
	const PotentialDemandIndex& index, const AiBrainParams& params,
	std::vector<double>& out);

// ---------------------------------------------------------------------------
// G2 (perf) — CACHE MENSAL do piso por cidade.
//
// A propagacao depende de: populacao da cidade, needs.json (categorias,
// durabilidade, governo), receitas vigentes (rota escolhida) e os parametros
// do piso. Nada disso muda dentro do mes, entao o piso e recalculado no dia 0
// e a cada `potential_demand.recompute_days` dias (default 30) e reusado nos
// dias do meio. A populacao flutua dia a dia; o cache a congela DE PROPOSITO
// (piso mensal declarado, determinista): o custo por dia deixa de pagar a
// propagacao e a trajetoria continua reproduzivel.
//
// `stale` = cache vazio, dimensoes diferentes, definicoes mudadas, dia
// andou para tras (save/load) ou o periodo venceu.
// ---------------------------------------------------------------------------
struct PotentialDemandCache {
	// Piso por cidade x produto (indice = city * products + product).
	std::vector<double> values;
	int cities = 0;
	int products = 0;
	int day = -1;  // dia do ultimo recalculo (ws.day)
	// Assinatura minima das definicoes que mudam a propagacao.
	std::size_t recipes = 0;
	std::size_t needs_levels = 0;
	std::size_t government_products = 0;
	double durable_decay = 0.0;
	double discount = -1.0;
	double cap = -1.0;
	bool needs_loaded = false;
	// R8.5: assinatura do sinal de reposicao da frota (runtime, so' ON;
	// OFF fica false/0 e nao altera o save).
	bool fleet_signal = false;
	double fleet_signal_signature = 0.0;
};

bool potential_demand_cache_stale(const WorldState& ws,
	const PotentialDemandCache& cache);

// Recalcula o piso de TODAS as cidades e carimba o cache com o dia corrente.
void potential_demand_refresh_cache(const WorldState& ws,
	PotentialDemandCache& cache);

} // namespace ogs
