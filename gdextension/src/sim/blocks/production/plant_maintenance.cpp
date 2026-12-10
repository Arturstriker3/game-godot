// F5 (blocos) - manutencao de planta e liga/desliga do investimento
// industrial. Movido VERBATIM de `industry_investment.cpp`:
// `set_investment_industry` e `phase_plant_maintenance` (corpos byte a
// byte; nenhuma regra, ordem ou numero mudou). O resto do circuito
// (observacao do livro, fechamento mensal e obra) continua em
// `industry_investment.cpp`; o helper `industry_capital_per_capacity`
// vive em `production_internal.h`.
#include "../../sim_core.h"
#include "production_internal.h"

#include "../../investment_industry.h"

#include <cstddef>

using ogs::production_detail::industry_capital_per_capacity;

namespace ogs {

void SimCore::set_investment_industry(bool on) {
	ws_.investment_endogenous_industry = on;
}

// §2.1 (R6): accrual diario da manutencao + a curva diaria da eficiencia.
// Roda ANTES da contabilidade (o custo do dia ja' entra em `costs`/margem) e
// antes da producao (o fator ja' limita o teto). Nao move dinheiro: o caixa
// continua sendo debitado no fechamento mensal do b2 (D-FB2-07).
void SimCore::phase_plant_maintenance() {
	if (!ws_.plant_maintenance && !ws_.maintenance_efficiency) {
		return;
	}
	for (std::size_t city_index = 0; city_index < ws_.cities.size();
			++city_index) {
		if (city_index >= ws_.buildings_by_city.size()) {
			continue;
		}
		for (const int bi : ws_.buildings_by_city[city_index]) {
			Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.bankrupt || building.demolished) {
				continue;
			}
			const double cpc = industry_capital_per_capacity(ws_, building);
			if (cpc <= 0.0 || building.capacity <= 1e-9) {
				continue;
			}
			if (ws_.plant_maintenance) {
				const double rate =
					investment_industry::depreciation_rate(building);
				building.maintenance_cost_today =
					investment_industry::maintenance_accrual(
						building.capacity, cpc, rate);
			}
			if (ws_.maintenance_efficiency) {
				if (building.maintenance_delinquent
						&& building.maintenance_unpaid_days < 100000) {
					++building.maintenance_unpaid_days;
				}
				building.maintenance_factor =
					investment_industry::maintenance_efficiency_factor(
						building.maintenance_unpaid_days,
						ws_.crisis.mothball_days,
						ws_.crisis.mothball_efficiency_retention);
			}
		}
	}
}

} // namespace ogs
