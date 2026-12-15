// Mercado: ordem do dia do bloco (`phase_trade`) - F8.3, separação de
// `trade.cpp` em `b2b.cpp`, `arbitrage.cpp` e `phase.cpp`.
// `SimCore::phase_trade` movida byte-idêntica de `trade.cpp`: nenhuma linha do
// corpo foi reescrita, renomeada ou reordenada.
#include "../../sim_core.h"

#include "../../profiling.h"
#include "../../seasonal_credit.h"


namespace ogs {

void SimCore::phase_trade() {
	OGS_SIM_PHASE_BEGIN();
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
	// §13.3.4 (R6): estorno do carimbo NÃO USADO no último dia da janela de
	// plantio (depois de todo o comércio do dia, para o contrato de hoje ainda
	// ter consumido o carimbo). Roda antes da contabilidade/fiscal/crédito:
	// o grupo recebe e abate o principal no mesmo dia, sem juro sobre o
	// estornado e sem dividendo sobre o caixa de passagem. Flag OFF e/ou sem
	// carimbo = no-op bit a bit.
	for (City& city : ws_.cities) {
		if (seasonal_credit::has_stamp(city)) {
			seasonal_credit::refund_due(ws_, city);
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseTrade);
}

} // namespace ogs
