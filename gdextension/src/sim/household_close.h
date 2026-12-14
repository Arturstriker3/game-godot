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

// `cash[s]` chega em unidades. O peso do rateio e' `max(0, cash[s])` (um
// estrato nunca recebe saldo negativo), mas o TOTAL e' a soma CRUA: D-143 -
// se um estrato estourou o caixa em 1 tick por arredondamento de pagamento
// (`cash[s] < 0`), ignorar a parcela negativa no total criava exatamente esse
// tick no `money_total` (o credor ja' tinha recebido o pagamento cheio). A
// soma crua desconta o deficit do total e o rateio o absorve nos positivos.
inline std::vector<Money> split_household_savings(const double* cash,
		std::size_t count) {
	std::vector<double> weights(count, 0.0);
	double total_units = 0.0;
	for (std::size_t s = 0; s < count; ++s) {
		weights[s] = std::max(0.0, cash[s]);
		total_units += cash[s];
	}
	return split_largest_remainder(
		port_to_money(std::max(0.0, total_units)), weights);
}

} // namespace ogs
