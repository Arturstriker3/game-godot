#pragma once
// R8.0 - diagnostico de LEITURA da frota real x derivada (docs/economy/
// fleet_r8.md secao 5, flag `rework.fleet_diag`, default OFF).
//
// ZERO REGRA: nada aqui escreve estado, save ou dinheiro. Todas as funcoes
// sao derivacoes puras sobre o WorldState corrente, publicadas no status
// apenas com a flag ON (OFF nao cria chave nova). Onde o dado ainda nao
// existe (classe de carga em R8.4, frota com dono em R8.1) a ausencia e'
// declarada, nunca inventada (I6).
//
// Unidades: veiculos sao a contagem fisica de `Fleet` (1 t do bem = 1
// veiculo); capacidade t/dia e' a dos veiculos LIVRES efetivos
// (`veiculos * health - busy`, a mesma expressao de `fleet_capacity_scale`)
// multiplicada pela carga de um lote do `ModeSpec` (o piso fisico de
// `route_demand`). Dinheiro/frete sai de `Money` em ticks convertido UMA vez
// pela porta `port_to_double` (so leitura de `City::freight_revenue`).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ogs {

struct WorldState;

namespace fleet_diag {

// Contagem por modal (nomes do `ModeSpec`: truck/ship/plane).
struct ModeNumbers {
	double truck = 0.0;
	double ship = 0.0;
	double plane = 0.0;
};

// Inventario derivado de UMA nacao (frota nacional de `init_fleets`).
struct NationFleetDiag {
	std::string nation;
	ModeNumbers vehicles;           // fleet_vehicles_by_mode
	ModeNumbers capacity_tons_day;  // fleet_capacity_tons_day_by_mode
	bool derived = false;           // Fleet::derived (origem derivada)
	double derived_vehicles = 0.0;  // soma nominal dos modais quando derivada
	double owned_vehicles = 0.0;    // R8.0: sem FleetEntity ainda (R8.1)
	double total_vehicles = 0.0;
	// Dono candidato: grupos existentes da nacao com setor `transport` (o
	// gancho natural dos bens truck/cargo_ship/cargo_plane), em ordem de indice.
	std::vector<std::string> candidate_groups;
};

// Dono candidato (grupo existente de setor `transport`). R8.0 nao tem frota
// com dono: os numeros ficam em zero de forma honesta (ausencia declarada).
struct GroupFleetDiag {
	std::string id;
	std::string nation;  // origin_nation do grupo
	std::string sector;
	bool state_owned = false;
	ModeNumbers vehicles;
	ModeNumbers capacity_tons_day;
};

// Tabela DECLARADA produto -> classe de carga. Em R8.0 nenhum arquivo e'
// carregado (`cargo_class.json` e' da R8.4): source = "missing" e os lotes
// ficam na classe "missing". Com source = "declared_default" um produto fora
// da tabela cai no fallback declarado "container" (secao 2.2).
struct CargoClassMap {
	std::map<std::string, std::string> product_class;
	std::string source = "missing";     // "missing" | "declared_default"
	std::string fallback = "container";
};

struct FleetDiag {
	// Ordem deterministica: `ws.fleet_order` e depois sobras lexicograficas.
	std::vector<NationFleetDiag> nations;
	// Grupos candidatos (sector == "transport") na ordem de `ws.groups`.
	std::vector<GroupFleetDiag> groups;
	// Contagem de lotes do dia (`ws.last_orders`) por modal -> classe.
	// Os tres modais sempre existem como chave (mapa vazio quando zero lotes).
	std::map<std::string, std::map<std::string, std::int64_t>>
		freight_lots_by_mode_class;
	// Pernas aereas emitidas (`Leg.mode == Plane`) nos pedidos do dia.
	// Hoje declaradamente 0: nenhum caminho de comercio chama make_leg(Plane).
	std::int64_t air_legs_emitted = 0;
	std::string air_status = "unsupported";
	// Soma das cidades do dia em `City::freight_revenue` (Money/ticks): com o
	// R3b (`freight_owner`) ON e' o frete creditado as cidades de ORIGEM; no
	// caminho legado OFF o credito vai ao comprador (comentado no codigo).
	double freight_paid_to_origin_total = 0.0;
	std::string cargo_class_source = "missing";
};

// Derivacao pura (const): nao altera `ws`. `classes` e' a tabela declarada
// (em R8.0 vazia com source = "missing").
FleetDiag derive(const WorldState& ws, const CargoClassMap& classes);

} // namespace fleet_diag
} // namespace ogs
