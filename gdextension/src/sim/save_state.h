#pragma once
// Serialização save/load dentro da biblioteca de simulação, sem godot-cpp:
// porte mecânico de edge/save_load.cpp para ogs::save, sobre o shim de valor
// save_value.h (Array/Dictionary/Variant são aliases de Value; String é a
// string UTF-8 do shim).
//
// O formato (chaves, ordem de inserção e tipos) é o do save real: o save_sha256
// do jogo depende dele, então nada aqui pode "melhorar" sem quebrar saves.

#include "save_value.h"
#include "world_state.h"

namespace ogs {
class SimCore;
struct PotentialDemandCache;
}

namespace ogs::save {

// Serializa todo o estado do cenário (save). Sem lock: quem chama segura o mutex.
// `potential_cache` (G2) é o cache mensal do piso de demanda potencial; quando
// o ponteiro é nulo (ou o cache está vazio) a chave não é gravada — save antigo
// continua válido e o load simplesmente recalcula o piso.
Value to_value(const WorldState& ws, const SimCore& core,
	const PotentialDemandCache* potential_cache = nullptr);

// Restaura o estado do cenário a partir de to_value() (load + migrações).
// Sem lock: quem chama segura o mutex e invalida o cache de status.
//
// D-140 (QA b): a recusa é sinalizada por `ws.active == false` +
// `ws.load_refused == true` (o resto do load não roda). Quem chama NÃO pode
// tratar isso como "mundo vazio" e inicializar um cenário novo.
void from_value(WorldState& ws, SimCore& core, const Value& data,
	PotentialDemandCache* potential_cache = nullptr);

// D-140 (QA b): um tick só pode auto-inicializar o cenário quando o mundo
// nunca foi carregado (bootstrap). Depois de um load RECUSADO, devolve false -
// o tick precisa falhar de forma explícita, nunca inventar um mundo novo.
inline bool may_bootstrap(const WorldState& ws) {
	return !ws.active && !ws.load_refused;
}

} // namespace ogs::save
