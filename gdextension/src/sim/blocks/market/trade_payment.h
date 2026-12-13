#pragma once
// B4 - liquidacao de um LOTE de bens em ticks (1e-4).
//
// O comprador de `goods_trade` paga tres componentes (bens, frete e tarifa) e
// tres fontes de caixa (firma, governo municipal e familias). O contrato do
// B4 e' "o que sai == o que entra, em ticks": o total que os pagadores debitam
// e' o MESMO `Money` que os recebedores creditam. As duas reparticoes usam o
// rateio por maior-resto (doc 3.5), que conserva a soma exata por construcao;
// sem isso a diferenca de arredondamento de ate 1 tick por componente
// criava/destruia dinheiro em cada lote.
//
// O orcamento municipal ainda e' `double`: a fatia do governo e' presa a
// floor(orcamento) em ticks para o caixa nunca ficar negativo (fix do dia-0,
// sonda b5_branch10). A diferenca de <1 tick fica com a firma.
//
// Header-only de proposito: o teste unitario exercita a MESMA conta da fase.

#include "../../money.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogs::market {

struct TradePayment {
	Money goods;
	Money freight;
	Money tariff;
	Money firm;
	Money government;
	Money savings;
	// O que os recebedores creditam (bens + frete + tarifa).
	Money credited() const { return goods + freight + tariff; }
	// O que os pagadores debitam (firma + governo + familias).
	Money debited() const { return firm + government + savings; }
};

inline TradePayment split_trade_payment(double paid, double goods_value,
		double freight, double tariff, double firm_share, double gov_share,
		double savings_share, double government_budget) {
	TradePayment out;
	// Porta unica do lote: o pedido (`paid`) e os tres componentes sao
	// quantizados uma vez, cada um; o total e' o menor dos dois, para o lote
	// nunca pagar mais do que o comprador pediu nem mais do que sera'
	// creditado.
	const Money request = port_to_money(std::max(0.0, paid));
	const Money components = port_to_money(std::max(0.0, goods_value))
		+ port_to_money(std::max(0.0, freight))
		+ port_to_money(std::max(0.0, tariff));
	const Money total = request < components ? request : components;
	const std::vector<Money> values = split_largest_remainder(total,
		{std::max(0.0, goods_value), std::max(0.0, freight),
			std::max(0.0, tariff)});
	out.goods = values[0];
	out.freight = values[1];
	out.tariff = values[2];
	std::vector<Money> payers = split_largest_remainder(total,
		{std::max(0.0, firm_share), std::max(0.0, gov_share),
			std::max(0.0, savings_share)});
	const double budget = std::isfinite(government_budget)
		? std::max(0.0, government_budget) : 0.0;
	const Money gov_cap = Money::from_units_floor(budget);
	if (payers[1] > gov_cap) {
		payers[0] += payers[1] - gov_cap;
		payers[1] = gov_cap;
	}
	out.firm = payers[0];
	out.government = payers[1];
	out.savings = payers[2];
	return out;
}

// Caca de conservacao (B4): `trade_firm_pay`/`charge_households` podem devolver
// MENOS que o pedido (caixa/claim/orcamento limitam o pagamento). O lote so'
// pode creditar o EFETIVO: quantiza o pago da firma UMA vez (floor, doc 3.3 —
// a fracao de tick fica com o pagador) e re-rateia o total efetivo entre bens,
// frete e tarifa por maior-resto. Sem isso a diferenca sub-tick de cada lote
// era CREDITADA ao vendedor (dinheiro criado: a sonda 10d media ~+1 tick/dia
// no caminho do trade). Devolve a fracao que o comprador deve receber de volta
// no proprio caixa (0 = nada foi cortado, lote original intacto).
inline double cap_trade_payment(TradePayment& payment, double firm_paid,
		Money savings_charged, double goods_value, double freight,
		double tariff) {
	const Money firm_effective = Money::from_units_floor(firm_paid);
	const bool firm_short = firm_effective < payment.firm
		&& firm_paid + 1e-9 < port_to_double(payment.firm);
	const bool savings_short = savings_charged < payment.savings;
	if (!firm_short && !savings_short) {
		return 0.0;
	}
	const double refund = firm_short
		? firm_paid - port_to_double(firm_effective) : 0.0;
	if (firm_short) {
		payment.firm = firm_effective;
	}
	payment.savings = savings_charged;
	const Money total = payment.firm + payment.government + payment.savings;
	const std::vector<Money> parts = split_largest_remainder(total,
		{std::max(0.0, goods_value), std::max(0.0, freight),
			std::max(0.0, tariff)});
	payment.goods = parts[0];
	payment.freight = parts[1];
	payment.tariff = parts[2];
	return refund;
}

} // namespace ogs::market
