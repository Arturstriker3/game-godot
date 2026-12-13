#pragma once
// B1 — fecho da renda: as famílias fecham o dia com UM `Money` por cidade.
//
// Por que existe: a fase de renda decide as compras por quintil em unidades
// (`double`) porque as alocações são proporcionais ao caixa. No fecho, o
// dinheiro REAL é quantizado UMA vez (o total da cidade) e rateado por
// maior-resto. Quantizar quintil a quintil deixava até meio tick por estrato
// por cidade — o vazamento residual nomeado na caça de conservação.
//
// Contrato: a soma das partes é EXATAMENTE `port_to_money(soma dos cash)`.
// Quando os débitos/créditos do dia já usam o MESMO `Money` (B1 nos sítios de
// gasto), a soma cai em tick, `port_to_money` é exato e o fecho não introduz
// arredondamento nenhum.
#include "money.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace ogs {

// `cash[s]` chega em unidades (valores negativos contam como 0, que é o mesmo
// clamp do fecho original). Devolve `count` parcelas em ticks.
inline std::vector<Money> split_household_savings(const double* cash,
		std::size_t count) {
	std::vector<double> weights(count, 0.0);
	double total_units = 0.0;
	for (std::size_t s = 0; s < count; ++s) {
		weights[s] = std::max(0.0, cash[s]);
		total_units += weights[s];
	}
	return split_largest_remainder(port_to_money(total_units), weights);
}

} // namespace ogs
