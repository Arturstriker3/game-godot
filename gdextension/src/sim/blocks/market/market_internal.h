// Helpers compartilhados do bloco de mercado (F8.2 — `trade.cpp` separado em
// `food_trade.cpp`, `goods_trade.cpp`, `national.cpp` e `world.cpp`).
// Antes viviam no namespace anônimo de `trade.cpp`; como mais de uma TU usa os
// mesmos nomes, a definição passa a ser UMA só aqui (`inline`, sem ODR).
// Precedente: `logistics_internal.h` (F3.2) e `consumption_internal.h` (F7.1).
//
// F8.4: `price_guard` nasceu no namespace anônimo de `prices.cpp`, mas as DUAS
// fases de preço (`phase_prices` e `phase_clamp`, agora em TUs separadas) o
// chamam. O corpo é o de hoje, byte a byte — só ganhou `inline` para caber no
// header; valor, tipo e a semântica de NaN/Inf não mudaram.
#ifndef OGS_SIM_BLOCKS_MARKET_MARKET_INTERNAL_H
#define OGS_SIM_BLOCKS_MARKET_MARKET_INTERNAL_H

#include "../../sim_core.h"

#include <cmath>

namespace ogs {
namespace market_detail {

// Proteção NUMÉRICA (D-091): o preço precisa ser finito e > 0. Sem teto
// econômico, a única defesa contra NaN/inf/overflow do cálculo de escassez é
// manter o preço anterior — nunca se publica preço inválido nem se deixa o
// mercado divergir. Não é uma banda econômica: vale para QUALQUER nível de
// preço, só descarta resultados não representáveis.
inline double price_guard(double candidate, double previous) {
	if (std::isfinite(candidate) && candidate > 0.0) {
		return candidate;
	}
	return std::isfinite(previous) && previous > 0.0 ? previous : 1.0;
}

// A2: mesma massa de terra comparando o ÍNDICE derivado (o laço de compradores
// compara centenas de pares por dia). Se algum dos dois não tiver índice — só
// possível em estado montado à mão — cai na comparação textual original.
inline bool same_landmass_city(const City& left, const City& right) {
	if (left.landmass_index >= 0 && right.landmass_index >= 0) {
		return left.landmass_index == right.landmass_index;
	}
	return left.landmass == right.landmass;
}

// A7: folga de entradas do anel guardadas no plano do comprador, ALÉM de
// `min(k_neighbors, reachable_sellers)`. O plano precisa ser um superconjunto do
// que a liquidação consome — inclusive quando alguns dos vendedores mais
// próximos se esgotam durante o dia e o `partial_sort` desce na lista. Cada
// entrada a mais custa varredura de anel, um haversine e ofertas (vendedor ×
// slots) na fase paralela; medido: 64 de folga davam 72 entradas por comprador
// (3× o necessário) e dobravam o custo. 8 cobre a escuridão típica do dia.
inline constexpr int kFoodPlanSlack = 8;

}  // namespace market_detail
}  // namespace ogs

#endif  // OGS_SIM_BLOCKS_MARKET_MARKET_INTERNAL_H
