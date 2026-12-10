// Módulo de domínio: clamp de preços — `SimCore::phase_clamp` (o limite
// diário único por mercado, aplicado depois de todas as regras de preço). O
// `price_guard` (proteção numérica D-091) vive em `market_internal.h` porque
// as DUAS fases o chamam. F8.4: corpo movido verbatim de `prices.cpp` (S10 do
// docs/economy/core_refactor_plan.md).
#include "../../sim_core.h"

#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "market_internal.h"

namespace ogs {
using ogs::market_detail::price_guard;

void SimCore::phase_clamp() {
	// 9. Limite diário único por mercado, aplicado depois de todas as regras
	// de preço (importação, custo e escassez). D-091: SEM banda econômica fixa
	// — o preço varia livremente. D-092: o limite é 5% do base ou 6% do preço
	// de abertura (o mesmo passo do `phase_prices`), mais a guarda numérica
	// (finito e > 0). S16: o clamp é independente por cidade×produto (escreve
	// só no próprio mercado; lê só o preço de abertura imutável do dia) — sem
	// acumulador global, paralelizável sem redução e bit-idêntico ao serial.
	auto process_city = [this](std::size_t begin, std::size_t end) {
		for (std::size_t city_index = begin; city_index < end; ++city_index) {
			for (int product = 0; product < ws_.products; ++product) {
				Market& market = ws_.cities[city_index].markets[product];
				const double base = base_price(product);
				// Sem banda, um choque extremo pode deixar o preço de abertura
				// NaN/inf/≤0: a guarda usa o preço corrente como âncora, então
				// `lower <= upper` sempre vale (step > 0).
				const double open = price_guard(
					open_prices()[city_index][product], market.price);
				const double step = std::max(
					base * 0.05, open * kPriceMaxDailyMove);
				const double lower = open - step;
				const double upper = open + step;
				market.price = std::clamp(market.price, lower, upper);
				market.price = price_guard(market.price, open);
			}
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city);

	OGS_SIM_PHASE_LAP(kPhaseClamp);
}
} // namespace ogs
