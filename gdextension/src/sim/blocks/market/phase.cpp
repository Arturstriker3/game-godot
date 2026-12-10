// Mercado: ordem do dia do bloco (`phase_trade`) - F8.3, separação de
// `trade.cpp` em `b2b.cpp`, `arbitrage.cpp` e `phase.cpp`.
// `SimCore::phase_trade` movida byte-idêntica de `trade.cpp`: nenhuma linha do
// corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../bop.h"
#include "../../crisis.h"
#include "../../goods_seed.h"
#include "../../blocks/power/power_internal.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "market_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace ogs {

void SimCore::phase_trade() {
	trade_food();
	trade_goods();
	// R4b-1 (D10/C2): ULTIMO passo de `phase_trade`, depois de TODO o
	// comercio e do consumo das familias, e ANTES do `finalize_day` do preco
	// mundial. OFF = no-op bit-identico.
	trade_arbitrage();
	// R3c: fecha o dia do preco mundial DEPOIS de toda a liquidacao do dia
	// (trade_world + comida; o cross-border de bens ja foi feito antes). O
	// anel e runtime puro: com a flag OFF nada e escrito.
	if (ws_.external_rework.world_trade) {
		ws_.world_price.finalize_day(ws_.day);
		if (ws_.r3.enabled) {
			ws_.world_price.observe(ws_.day);
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseTrade);
}

} // namespace ogs
