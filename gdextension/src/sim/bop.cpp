#include "bop.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>

namespace ogs {
namespace bop {

namespace {

std::string currency_for(const WorldState& ws, const std::string& nation) {
	const auto found = ws.nation_currency.find(nation);
	if (found == ws.nation_currency.end()) {
		return std::string();
	}
	const int index = found->second;
	if (index < 0 || static_cast<std::size_t>(index) >= ws.currencies.size()) {
		return std::string();
	}
	return ws.currencies[static_cast<std::size_t>(index)].code;
}

// Residuo de ponto flutuante tolerado. A soma de milhares de parcelas em um
// mundo de bilhoes de XGS acumula ~1e-4; a tolerancia acompanha a magnitude.
double tolerance(double dx, double gross) {
	return 1e-3 + 1e-12 * (std::abs(dx) + std::max(0.0, gross));
}

void accumulate(std::map<std::string, double>& total,
		const std::map<std::string, double>& day) {
	for (const auto& row : day) {
		if (!row.first.empty() && row.second != 0.0) {
			total[row.first] += row.second;
		}
	}
}

void add_nation_day(const WorldState& ws,
		const std::map<std::string, double>& day,
		std::map<std::string, double>& out, double& gross) {
	for (const auto& row : day) {
		gross += std::abs(row.second);
		const std::string code = currency_for(ws, row.first);
		if (!code.empty()) {
			out[code] += row.second;
		}
	}
}

} // namespace

void reset_day(WorldState& ws) {
	BopState& state = ws.bop;
	if (!state.enabled) {
		return;
	}
	state.reset_day();
	state.day = ws.day;
	state.foreign_start = ws.foreign_cash;
}

void close_day(WorldState& ws) {
	BopState& state = ws.bop;
	if (!state.enabled || state.day != ws.day || state.closed_day == ws.day) {
		return;
	}
	state.dx_day = ws.foreign_cash - state.foreign_start;
	// A moeda comeca com a defesa do dia (gravada por `note_defence`); as
	// contas por nacao sao somadas por moeda aqui. Assim a defesa de uma moeda
	// de um pais so entra UMA vez (pela nacao) e a de moeda compartilhada entra
	// pela moeda (a nacao nao a recebe).
	std::map<std::string, double> ca_currency = state.ca_currency_day;
	std::map<std::string, double> ka_currency = state.ka_currency_day;
	std::map<std::string, double> dr_currency = state.dr_currency_day;
	std::map<std::string, double> df_currency = state.df_currency_day;
	double gross = std::abs(state.dx_day);
	add_nation_day(ws, state.ca_day, ca_currency, gross);
	add_nation_day(ws, state.ka_day, ka_currency, gross);
	add_nation_day(ws, state.dr_day, dr_currency, gross);
	add_nation_day(ws, state.df_day, df_currency, gross);
	state.ca_currency_day = std::move(ca_currency);
	state.ka_currency_day = std::move(ka_currency);
	state.dr_currency_day = std::move(dr_currency);
	state.df_currency_day = std::move(df_currency);
	accumulate(state.ca_currency, state.ca_currency_day);
	accumulate(state.ka_currency, state.ka_currency_day);
	accumulate(state.dr_currency, state.dr_currency_day);
	accumulate(state.df_currency, state.df_currency_day);
	// Identidade do mundo: Sigma_n (CA+KA+dR) + dX = 0. A defesa compartilhada
	// nao aparece em nenhuma nacao, mas KA+dR = 0 na moeda; a de moeda unica
	// entra no par e cancela. O espelho fecha Sigma_n dF = dX.
	double sum_accounts = 0.0;
	for (const auto& row : state.ca_day) {
		sum_accounts += row.second;
	}
	for (const auto& row : state.ka_day) {
		sum_accounts += row.second;
	}
	for (const auto& row : state.dr_day) {
		sum_accounts += row.second;
	}
	double sum_mirror = 0.0;
	for (const auto& row : state.df_day) {
		sum_mirror += row.second;
	}
	state.identity_residual = sum_accounts + state.dx_day;
	// Espelho: `Sigma_n dF_n = dX` (dF ja' e' a contrapartida de X, com o sinal
	// do `foreign_cash`), logo o residuo e' `Sigma dF - dX`.
	state.mirror_residual = sum_mirror - state.dx_day;
	const double limit = tolerance(state.dx_day, gross);
	const bool bad = std::abs(state.identity_residual) > limit
		|| std::abs(state.mirror_residual) > limit;
	state.unclosed = bad;
	if (bad) {
		state.violations += 1;
	}
	state.max_abs_residual = std::max(state.max_abs_residual,
		std::max(std::abs(state.identity_residual),
			std::abs(state.mirror_residual)));
	state.closed_day = ws.day;
}

void note_x(WorldState& ws, const std::string& nation,
		const std::string& category, double x_delta, double ca_value,
		double ka_value) {
	ws.bop.note_x(nation, category, x_delta, ca_value, ka_value);
}

void note_ca(WorldState& ws, const std::string& nation, double value) {
	ws.bop.note_ca(nation, value);
}

void note_defence(WorldState& ws, const Currency& currency,
		double anchor_units, bool reserve_sold) {
	BopState& state = ws.bop;
	if (!state.enabled || !(anchor_units > 0.0)) {
		return;
	}
	const double signed_anchor = reserve_sold ? anchor_units : -anchor_units;
	const std::string& code = currency.code;
	if (currency.nations.size() == 1) {
		// Moeda de um pais so: a nacao publica CA/KA/dR como no exemplo do
		// plano; `close_day` leva o par para a moeda.
		const std::string& nation = currency.nations.front();
		state.note_dr(nation, signed_anchor);
		state.note_ka(nation, -signed_anchor);
	} else {
		// Moeda compartilhada (ECB-style): a unidade observavel e' a moeda.
		state.note_currency_dr(code, signed_anchor);
		state.note_currency_ka(code, -signed_anchor);
	}
	state.fx_private[code] += signed_anchor;
	state.reserves_financing_day += signed_anchor;
}

void note_gold_swap(WorldState& ws, double anchor_value) {
	if (!ws.bop.enabled || anchor_value == 0.0) {
		return;
	}
	// Memo: as duas pernas (reserva-ancora -> ouro) valem o mesmo valor, entao
	// o dR liquido e' 0; publica-se a perna para o gate conferir.
	ws.bop.gold_swap_day += anchor_value;
}

} // namespace bop
} // namespace ogs
