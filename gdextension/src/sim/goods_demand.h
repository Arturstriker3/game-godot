#pragma once
// ESCALA §17 — G4/G5: funcoes PURAS do circuito de bens finais.
//
// G5: o split COICOP do `B_n` chega por nacao x produto; o loader normaliza e
// rejeita arquivo degenerado, sem inventar share.
// G4: a producao roda antes do consumo; o sinal de demanda corrente e' a
// demanda FINANCIADA do dia anterior. A regra abaixo e' a mesma reposicao de
// estoque de `production.cpp`, aplicada quando ha' sinal maior que `sold_prev`
// (o gargalo declarado no G2). Nao cria demanda: se ninguem pagou, devolve -1.
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ogs::goods_demand {

// Normaliza shares nao negativas para soma 1. Devolve false (sem tocar no
// vetor) se vazio, com NaN/Inf/negativo ou soma <= 0 — no_data, nunca chute.
inline bool normalize_shares(double* shares, std::size_t count) {
	if (shares == nullptr || count == 0) {
		return false;
	}
	double sum = 0.0;
	for (std::size_t index = 0; index < count; ++index) {
		const double value = shares[index];
		if (!std::isfinite(value) || value < 0.0) {
			return false;
		}
		sum += value;
	}
	if (!(sum > 0.0) || !std::isfinite(sum)) {
		return false;
	}
	for (std::size_t index = 0; index < count; ++index) {
		shares[index] /= sum;
	}
	return true;
}

// G4: alvo de producao contra a demanda corrente (t/dia). Devolve -1 quando
// o sinal nao supera `sold_prev` (o chamador segue o caminho legado). Caso
// contrario repoe o estoque-alvo de `cover_days` com a taxa diaria
// `max(sold_prev, demand_prev)` e `recovery` — a mesma formula do legado.
inline double target_with_demand(double sold_prev, double demand_prev,
		double stock_before, double cover_days, double recovery) {
	if (!std::isfinite(demand_prev) || !std::isfinite(sold_prev)
			|| !std::isfinite(stock_before) || !std::isfinite(cover_days)
			|| !std::isfinite(recovery)) {
		return -1.0;
	}
	if (!(demand_prev > sold_prev) || !(demand_prev > 0.0)) {
		return -1.0;
	}
	const double daily = std::max(sold_prev, demand_prev);
	const double desired_stock = daily * std::max(0.0, cover_days);
	const double target = daily
		+ (desired_stock - std::max(0.0, stock_before))
			* std::max(0.0, recovery);
	return target > 0.0 ? target : 0.0;
}

// §17.16 (C-DERIVED-DEMAND): alvo de FLUXO da necessidade derivada da BOM.
// A diferenca para `target_with_demand` e' o estoque: o alvo derivado e' o
// que a receita do consumidor exige, nao um varejo a repor. `stock_before` e'
// o estoque do CONSUMIDOR (semeado com `day0_input_stock_days` — 10 dias, mais
// que a cobertura de 3), entao usa-lo na reposicao zerava o alvo inteiro
// (need + (3*need - 10*need)*0,5 < 0). Aqui a reposicao so' ACELERA quando o
// estoque esta' abaixo do alvo de cobertura; nunca para a producao por o
// estoque estar acima. O piso e' a propria necessidade (> 0). Devolve -1
// quando nao ha necessidade, como a funcao acima.
inline double target_with_demand_flow(double need, double stock_before,
		double cover_days, double recovery) {
	if (!std::isfinite(need) || !std::isfinite(stock_before)
			|| !std::isfinite(cover_days) || !std::isfinite(recovery)) {
		return -1.0;
	}
	if (!(need > 0.0)) {
		return -1.0;
	}
	const double daily = need;
	const double desired_stock = daily * std::max(0.0, cover_days);
	const double target = daily
		+ std::max(0.0, desired_stock - std::max(0.0, stock_before))
			* std::max(0.0, recovery);
	return target > 0.0 ? target : 0.0;
}

}  // namespace ogs::goods_demand
