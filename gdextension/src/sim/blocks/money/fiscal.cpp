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
			double total_budget = 0.0;
			double total_population = 0.0;
			for (City* city : cities) {
				total_budget += city->government_budget;
				total_population += city->simulation_population;
			}
			if (cities.size() < 2 || total_population <= 0.0) {
				continue;
			}
			for (City* city : cities) {
				city->government_budget =
					total_budget * (city->simulation_population / total_population);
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
		for (std::size_t index = 0; index < ws_.groups.size(); ++index) {
			Group& group = ws_.groups[index];
			// R6: fecha a amostra da media movel de compras B2B do dia que
			// terminou (uma por grupo por dia). Roda antes do `continue` para
			// grupos sem dividendo tambem manterem a janela em dia.
			group.b2b_spend_advance_day(ws_.day);
			if (group.state_owned || group.distributable <= 1e-9) {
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
			double payable = group.distributable * kGroupDividendShare;
			payable = std::min(payable, available);
			if (payable <= 1e-9) {
				continue;
			}
			double host_total = 0.0;
			for (const auto& row : group.profit_by_host) {
				host_total += std::max(0.0, row.second);
			}
			if (host_total <= 1e-9) {
				// B1 (vazamento residual): o payout e' quantizado UMA vez e
				// limitado ao caixa EFETIVO em ticks; o pagamento vem ANTES do
				// credito e as familias recebem o MESMO Money pago.
				const Money payout = port_to_money_bounded(
					payable, group.liquid_cash());
				const double paid = group.pay_cash(port_to_double(payout));
				if (!(paid > 0.0)) {
					continue;
				}
				// `pay_cash` divide o pagamento entre caixa e deposito e cada
				// perna e' quantizada: o EFETIVO pode nao ser multiplo de tick
				// (fracao do caixa). Quantiza o EFETIVO uma vez (floor: a fracao
				// fica com o pagador, doc 3.3) e credita o MESMO Money.
				const Money paid_money = Money::from_units_floor(paid);
				const double paid_units = port_to_double(paid_money);
				group.cash += paid - paid_units;
				const double credited = credit_nation_households(
					group.origin_nation, paid_units);
				if (credited < paid_units) {
					// Sem cidade da origem para receber: devolve ao pagador.
					group.cash += paid_units - credited;
				}
				if (credited > 0.0) {
					group.distributable = std::max(0.0, group.distributable - credited);
					group.dividends_total += credited;
					ws_.group_flows[group.origin_nation].dividends += credited;
				}
				continue;
			}
			// B1 (vazamento residual): payout quantizado UMA vez, limitado ao
			// caixa EFETIVO em ticks, pago ANTES do credito; o credito usa o
			// valor EFETIVO e a fracao de tick volta ao pagador.
			const Money payout = port_to_money_bounded(
				payable, group.liquid_cash());
			const double paid = group.pay_cash(port_to_double(payout));
			if (!(paid > 0.0)) {
				continue;
			}
			// `pay_cash` divide o pagamento entre caixa e deposito e cada perna e'
			// quantizada: o EFETIVO pode nao ser multiplo de tick (fracao do
			// caixa). Quantiza o EFETIVO uma vez (floor: a fracao fica com o
			// pagador, doc 3.3) e usa o MESMO Money nas duas pontas.
			const Money paid_money = Money::from_units_floor(paid);
			const double paid_units = port_to_double(paid_money);
			group.cash += paid - paid_units;
			double credited_total = credit_nation_households(
				group.origin_nation, paid_units);
			if (credited_total < paid_units) {
				// Sem cidade da origem para receber: devolve ao pagador.
				group.cash += paid_units - credited_total;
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
			group.distributable = std::max(0.0,
				group.distributable - credited_total);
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
