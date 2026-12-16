// Módulo de domínio: fiscal — equalização fiscal nacional e dividendos
// (S14 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../city_gov.h"
#include "../../profiling.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {
void SimCore::phase_fiscal() {
	OGS_SIM_PHASE_BEGIN();
	// R6 t5 (diagnostico, so com OGS_BANK_TRACE): dinheiro do mundo em cada
	// fronteira interna da fase fiscal (reconciliacao, prefeitura, dividendos).
	const bool fiscal_trace =
		std::getenv("OGS_BANK_TRACE") != nullptr;
	const double money_start = fiscal_trace ? money_total() : 0.0;
	if (fiscal_trace) {
		std::fprintf(stdout,
			"[fiscal-trace] day=%d step=start money=%.6f\n",
			ws_.day, money_start);
	}
	// R1b: fecha o gasto público das fases anteriores contra o Tesouro antes de
	// o caixa municipal/fechamento mensal decidir com os contadores do limite.
	reconcile_regional_budget();
	if (fiscal_trace) {
		std::fprintf(stdout,
			"[fiscal-trace] day=%d step=reconcile money=%.6f d=%.6f\n",
			ws_.day, money_total(), money_total() - money_start);
	}
	// §19 W2: prefeitura — IPTU, taxas locais, repasse do tesouro nacional,
	// manutenção urbana, obras e decisão de adensar/expandir/moradia social.
	{
		OGS_SIM_ZONE(kPhaseFiscalCityGov);
		city_gov::tick(ws_, ws_.day, this);
	}
	if (fiscal_trace) {
		std::fprintf(stdout,
			"[fiscal-trace] day=%d step=city_gov money=%.6f d=%.6f\n",
			ws_.day, money_total(), money_total() - money_start);
	}
	// Equalização fiscal per capita dentro de cada nação: o orçamento público é
	// repartido entre as cidades proporcionalmente à população. Uma cidade rica
	// financia a segurança alimentar de uma cidade pobre da mesma nação (ex.:
	// Paris sustenta Cayenne). Conserva dinheiro — só move government_budget
	// entre cidades da MESMA nação.
	//
	// R1b: com o Tesouro Nacional ligado a equalização DIÁRIA morre — o gasto
	// público é bancado pelo Tesouro até o limite mensal de cada região
	// (proporcional à população, com piso por região).
	if (!ws_.national_treasury) {
		OGS_SIM_ZONE(kPhaseFiscalEqualize);
		std::unordered_map<std::string, std::vector<City*>> by_nation;
		by_nation.reserve(ws_.cities.size() / 4 + 8);
		for (City& city : ws_.cities) {
			by_nation[city.nation].push_back(&city);
		}
		// Cada nação é independente: a ordem de varredura não muda o resultado.
		for (auto& entry : by_nation) {
			std::vector<City*>& cities = entry.second;
			// D-139 (leva 2): o rateio conserva o total EXATO em ticks
			// (maior-resto por população); nenhuma cidade re-quantiza.
			Money total_budget = Money{};
			double total_population = 0.0;
			std::vector<double> weights;
			weights.reserve(cities.size());
			for (City* city : cities) {
				total_budget += city->government_budget;
				total_population += city->simulation_population;
				weights.push_back(std::max(0.0, city->simulation_population));
			}
			if (cities.size() < 2 || total_population <= 0.0) {
				continue;
			}
			const std::vector<Money> parts =
				split_largest_remainder(total_budget, weights);
			for (std::size_t slot = 0; slot < cities.size(); ++slot) {
				cities[slot]->government_budget = parts[slot];
			}
		}
	}
	if (ws_.groups.empty()) {
		// Sem grupos não há dividendo, mas a fase continua cronometrada.
		OGS_SIM_PHASE_LAP(kPhaseFiscal);
		return;
	}
	// Recuperação lenta da confiança depois do prazo da nacionalização.
	for (auto it = ws_.confidence_penalty_day.begin();
			it != ws_.confidence_penalty_day.end();) {
		if (ws_.day >= it->second) {
			auto confidence = ws_.confidence.find(it->first);
			if (confidence != ws_.confidence.end()) {
				confidence->second = std::min(1.0, confidence->second + 0.005);
			}
			if (confidence == ws_.confidence.end()
					|| confidence->second >= 1.0) {
				it = ws_.confidence_penalty_day.erase(it);
				continue;
			}
		}
		++it;
	}
	{
		OGS_SIM_ZONE(kPhaseFiscalGroups);
		// R8.4 iteracao 2 (rework.fleet_acquisition): retencao DIARIA da
		// reserva de capex no fiscal do grupo, ANTES do dividendo do dia:
		// min(falta_para_o_alvo, kFleetCapexReserveShareMax x lucro_do_dia),
		// com alvo = baixas do mes anterior x preco-ancora por modal
		// (rolling; 1o mes usa as baixas correntes ou a estimativa pelo wear).
		// Reter so' marca destinacao dentro do caixa; o dividendo do dia sai
		// do que resta.
		const bool fleet_reserve_daily = ws_.fleet_acquisition
			&& ws_.fleet_entities;
		std::unordered_map<std::string, double> fleet_reserve_targets;
		if (fleet_reserve_daily) {
			fleet_reserve_targets = fleet_capex_reserve_targets_by_group();
		}
		for (std::size_t index = 0; index < ws_.groups.size(); ++index) {
			Group& group = ws_.groups[index];
			// R6: fecha a amostra da media movel de compras B2B do dia que
			// terminou (uma por grupo por dia). Roda antes do `continue` para
			// grupos sem dividendo tambem manterem a janela em dia.
			group.b2b_spend_advance_day(ws_.day);
			double day_profit = 0.0;
			if (fleet_reserve_daily) {
				day_profit = std::max(0.0,
					group.profit_total - group.fleet_month_profit_base);
				group.fleet_month_profit_base = group.profit_total;
			}
			if (group.state_owned || group.distributable.ticks <= 0) {
				continue;
			}
			// Dividendo ao estrato dono: fração do lucro acumulado. O que sobra
			// fica como capital para o próximo investimento.
			// R6: a saida e' limitada ao caixa DISPONIVEL - a reserva de
			// capital de giro fica no grupo para o pagador B2B do dia seguinte.
			// A trava nunca deixa o caixa negativo: o pagamento e' <= spendable.
			// §12.3.6(c): o caixa do credito de CAPACIDADE do dia nao pode sair
			// como dividendo (a concessao vira payout e o grupo fica com a
			// divida e sem o ativo).
			double available = group.spendable_cash();
			if (group.credit_reopen_day == ws_.day) {
				available = std::max(0.0, available
					- std::max(0.0, group.credit_reopen_today));
			}
			// §13.4(b): o caixa do crédito de SAFRA concedido hoje também não
			// pode sair como dividendo. Aqui ele já saiu do grupo no mesmo dia
			// (transferido ao pool da cidade); a subtração é o cuidado barato
			// que fecha desembolso parcial ou estorno no mesmo dia.
			if (group.credit_season_day == ws_.day) {
				available = std::max(0.0, available
					- std::max(0.0, port_to_double(
						group.credit_season_today)));
			}
			// R8.4 iteracao 2: a reserva ja' designada nao e' caixa livre para
			// dividendo (fica protegida ate' ser gasta pela aquisicao).
			if (ws_.fleet_acquisition && group.fleet_capex_reserve.ticks > 0) {
				available = std::max(0.0, available
					- port_to_double(group.fleet_capex_reserve));
			}
			double payable = port_to_double(group.distributable)
				* kGroupDividendShare;
			payable = std::min(payable, available);
			if (payable <= 1e-9) {
				continue;
			}
			// B1 (vazamento residual): payout quantizado UMA vez, limitado ao
			// caixa EFETIVO em ticks, pago ANTES do credito.
			Money payout = port_to_money_bounded(payable,
				group.liquid_cash());
			// R8.4 iteracao 2: retem a reserva diaria antes de pagar o
			// dividendo do dia = min(falta_para_o_alvo,
			// kFleetCapexReserveShareMax x lucro_do_dia). O dividendo e'
			// reduzido exatamente pelo valor retido e o distributivo segue
			// apenas o lucro APOS a reserva.
			if (fleet_reserve_daily && payout.ticks > 0) {
				double target = 0.0;
				const auto target_it = fleet_reserve_targets.find(group.id);
				if (target_it != fleet_reserve_targets.end()) {
					target = target_it->second;
				}
				const double falta = std::max(0.0, target
					- port_to_double(group.fleet_capex_reserve));
				if (falta > 1e-12) {
					const double cap_profit = std::max(0.0, day_profit)
						* kFleetCapexReserveShareMax;
					const double desired_units = std::min(falta,
						std::max(0.0, cap_profit));
					Money reserve_add = port_to_money_floor(
						std::max(0.0, desired_units));
					reserve_add = std::min(reserve_add, payout);
					reserve_add = std::min(reserve_add,
						port_to_money_floor(available));
					if (reserve_add.ticks > 0) {
						group.fleet_capex_reserve += reserve_add;
						group.distributable = std::max(Money{},
							group.distributable - reserve_add);
						payout -= reserve_add;
					}
				}
			}
			if (payout.ticks <= 0) {
				continue;
			}
			double host_total = 0.0;
			for (const auto& row : group.profit_by_host) {
				host_total += std::max(0.0, row.second);
			}
			if (host_total <= 1e-9) {
				// D-139 (leva 2): o grupo paga o MESMO `Money` que as
				// famílias recebem (duas pontas `Money`, sem segunda porta).
				const Money paid_money =
					group.pay_cash_money(payout);
				const double paid_units = port_to_double(paid_money);
				if (!(paid_units > 0.0)) {
					continue;
				}
				const double credited = credit_nation_households(
					group.origin_nation, paid_units);
				if (credited < paid_units) {
					// Sem cidade da origem para receber: devolve ao pagador.
					group.cash += port_to_money(paid_units - credited);
				}
				if (credited > 0.0) {
					group.distributable = std::max(Money{},
						group.distributable - port_to_money(credited));
					group.dividends_total += credited;
					ws_.group_flows[group.origin_nation].dividends += credited;
				}
				continue;
			}
			// D-139 (leva 2): o grupo paga o MESMO `Money` que as famílias
			// recebem (duas pontas `Money`, sem segunda porta).
			const Money paid_money = group.pay_cash_money(payout);
			const double paid_units = port_to_double(paid_money);
			if (!(paid_units > 0.0)) {
				continue;
			}
			double credited_total = credit_nation_households(
				group.origin_nation, paid_units);
			if (credited_total < paid_units) {
				// Sem cidade da origem para receber: devolve ao pagador.
				group.cash += port_to_money(paid_units - credited_total);
				credited_total = 0.0;
			}
			if (!(credited_total > 0.0)) {
				continue;
			}
			std::vector<std::string> exhausted;
			for (auto& row : group.profit_by_host) {
				// A atribuicao aos anfitrioes e' contabil (nao move dinheiro):
				// as fracoes do payout JA' creditado somam `credited_total`.
				const double share =
					credited_total * std::max(0.0, row.second) / host_total;
				if (share <= 0.0) {
					continue;
				}
				if (row.first == group.origin_nation) {
					ws_.group_flows[row.first].dividends += share;
				} else {
					// Repatriação: sai do anfitrião, entra na origem.
					ws_.group_flows[row.first].repatriated_out += share;
					ws_.group_flows[group.origin_nation].repatriated_in += share;
				}
				row.second -= share;
				if (row.second <= 1e-9) {
					exhausted.push_back(row.first);
				}
			}
			for (const std::string& host : exhausted) {
				group.profit_by_host.erase(host);
			}
			// O caixa JA' foi debitado pelo `pay_cash` acima; aqui so' entra a
			// contabilidade (sem segundo pagamento).
			group.distributable = std::max(Money{},
				group.distributable - port_to_money(credited_total));
			group.dividends_total += credited_total;
		}
	}

	if (fiscal_trace) {
		std::fprintf(stdout,
			"[fiscal-trace] day=%d step=end money=%.6f d=%.6f\n",
			ws_.day, money_total(), money_total() - money_start);
	}
	OGS_SIM_PHASE_LAP(kPhaseFiscal);
}
} // namespace ogs
