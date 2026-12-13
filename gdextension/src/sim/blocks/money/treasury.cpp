// R1b - Tesouro Nacional + orcamento regional. C++ puro (STL), sem godot_cpp
// em sim/. Ver o contrato em treasury.h e a doc em docs/economy/rework/R1.md.
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {
namespace treasury {
namespace {

inline double safe_nonneg(double value) {
	return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}

inline double safe_unit(double value) {
	return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}

} // namespace

bool enabled(const WorldState& ws) {
	return ws.national_treasury && ws.treasury_config_error.empty();
}

void collect(WorldState& ws, const std::string& nation, double amount) {
	const double value = safe_nonneg(amount);
	if (value <= 0.0) {
		return;
	}
	// B5a: porta unica de escrita no ledger (ticks). O acumulador double usa o
	// valor JA' quantizado, entao a contabilidade nao separa dos ticks.
	const Money ticks = port_to_money(value);
	ws.nation_treasury[nation] += ticks;
	ws.treasury_collected_total += port_to_double(ticks);
}

void credit_dividend(WorldState& ws, const std::string& nation,
		double amount) {
	const double value = safe_nonneg(amount);
	if (value <= 0.0) {
		return;
	}
	const Money ticks = port_to_money(value);
	ws.nation_treasury[nation] += ticks;
	ws.treasury_dividend_total += port_to_double(ticks);
}

double balance(const WorldState& ws, const std::string& nation) {
	const auto found = ws.nation_treasury.find(nation);
	return found == ws.nation_treasury.end() ? 0.0
		: port_to_double(found->second);
}

Money spend_money(WorldState& ws, const std::string& nation, Money amount) {
	if (amount.ticks <= 0) {
		return Money{};
	}
	const auto found = ws.nation_treasury.find(nation);
	if (found == ws.nation_treasury.end()) {
		return Money{};
	}
	// B6: o saldo JA' e' `Money`; limita em ticks e debita o MESMO valor que
	// devolve (o credito da contraparte e' exato, sem fracao de tick).
	const Money spendable = std::max(Money{}, found->second);
	const Money paid = std::min(amount, spendable);
	if (paid.ticks <= 0) {
		return Money{};
	}
	found->second -= paid;
	ws.treasury_spent_total += port_to_double(paid);
	return paid;
}

double spend(WorldState& ws, const std::string& nation, double amount) {
	const double value = safe_nonneg(amount);
	if (value <= 0.0) {
		return 0.0;
	}
	// B5a/B6: UMA quantizacao na fronteira; o ledger e o credito usam os
	// mesmos ticks (antes o valor era quantizado aqui e de novo no chamador).
	return port_to_double(spend_money(ws, nation, port_to_money(value)));
}

double total_balance(const WorldState& ws) {
	double total = 0.0;
	for (const auto& row : ws.nation_treasury) {
		total += port_to_double(row.second);
	}
	return total;
}

double budget_weight(double pop_share, int city_count, double floor_fraction) {
	if (city_count <= 0) {
		return 0.0;
	}
	const double share = safe_unit(pop_share);
	const double floor = safe_unit(floor_fraction)
		/ static_cast<double>(city_count);
	return std::max(share, floor);
}

double start_month(WorldState& ws) {
	if (!enabled(ws)) {
		return 0.0;
	}
	const double share = safe_unit(ws.regional_budget_share);
	if (share <= 0.0) {
		// Sem dotacao: os contadores ficam zerados (nada estacionado).
		clear_counters(ws);
		ws.regional_budget_started = true;
		return 0.0;
	}
	// Ordem de primeira aparicao das nacoes (deterministica, como o status).
	std::vector<std::string> order;
	std::unordered_map<std::string, std::vector<std::size_t>> by_nation;
	by_nation.reserve(ws.cities.size() / 4 + 8);
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		const std::string& nation = ws.cities[index].nation;
		auto found = by_nation.find(nation);
		if (found == by_nation.end()) {
			order.push_back(nation);
			found = by_nation.emplace(nation, std::vector<std::size_t>{}).first;
		}
		found->second.push_back(index);
	}
	double limit_total = 0.0;
	for (const std::string& nation : order) {
		const double available =
			safe_nonneg(balance(ws, nation)) * share;
		const std::vector<std::size_t>& cities = by_nation.at(nation);
		double total_population = 0.0;
		for (const std::size_t index : cities) {
			total_population += safe_nonneg(
				ws.cities[index].simulation_population);
		}
		// Sem populacao (save editado/cenario sintetico): rateio igualitario.
		std::vector<double> weights(cities.size(), 0.0);
		double weight_sum = 0.0;
		for (std::size_t slot = 0; slot < cities.size(); ++slot) {
			const double pop_share = total_population > 0.0
				? safe_nonneg(ws.cities[cities[slot]].simulation_population)
					/ total_population
				: 1.0 / static_cast<double>(cities.size());
			weights[slot] = budget_weight(
				pop_share, static_cast<int>(cities.size()),
				ws.regional_budget_floor_fraction);
			weight_sum += weights[slot];
		}
		// Ultima regiao leva o resto EXATO: a soma das dotacoes e igual ao
		// valor disponivel do Tesouro (sem sobra de arredondamento).
		double remaining = available;
		for (std::size_t slot = 0; slot < cities.size(); ++slot) {
			double amount = slot + 1 == cities.size()
				? remaining
				: available * weights[slot] / (weight_sum > 0.0
					? weight_sum : 1.0);
			amount = std::clamp(amount, 0.0, remaining);
			remaining = std::max(0.0, remaining - amount);
			City& city = ws.cities[cities[slot]];
			const double works = safe_unit(ws.regional_budget_works_share)
				* amount;
			const double services = amount - works;
			city.regional_budget_limit_month = amount;
			city.regional_budget_spent_month = 0.0;
			city.regional_budget_deferred_month = 0.0;
			city.government_budget = services;
			if (cities[slot] < ws.city_gov.size()) {
				ws.city_gov[cities[slot]].cash = works;
			} else {
				// Sem camada urbana (save antigo/cenario minimo) nao ha conta
				// de obras: o limite inteiro fica nos servicos.
				city.government_budget += works;
			}
			city.regional_budget_open_services = city.government_budget;
			city.regional_budget_open_works =
				cities[slot] < ws.city_gov.size()
				? ws.city_gov[cities[slot]].cash : 0.0;
			limit_total += amount;
		}
	}
	ws.regional_budget_started = true;
	return limit_total;
}

void absorb_public_cash(WorldState& ws) {
	const std::size_t count = std::min(ws.cities.size(), ws.city_gov.size());
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		double amount = safe_nonneg(city.government_budget);
		if (index < count) {
			amount += safe_nonneg(ws.city_gov[index].cash);
			ws.city_gov[index].cash = 0.0;
		}
		city.government_budget = 0.0;
		if (amount > 0.0) {
			collect(ws, city.nation, amount);
		}
		city.regional_budget_open_services = 0.0;
		city.regional_budget_open_works = 0.0;
	}
}

double reconcile(WorldState& ws) {
	if (!enabled(ws)) {
		return 0.0;
	}
	const std::size_t count = std::min(ws.cities.size(), ws.city_gov.size());
	double spent_total = 0.0;
	// QA t156: totais do fecho (so' com OGS_BANK_TRACE) para ver o que entra
	// (receita publica) e o que sai (despesa) do Tesouro no intervalo.
	double debug_collected = 0.0;
	double debug_paid = 0.0;
	double debug_deferred = 0.0;
	double debug_neg_services = 0.0;
	double debug_neg_works = 0.0;
	std::string debug_neg_id;
	// B4 (diagnostico, so leitura): resto de arredondamento por cidade. O
	// Tesouro e' um ledger de ticks (`cash -= port_to_money(paid)`), mas a
	// contraparte recebeu o `spent` em `double` no ato do gasto; a diferenca
	// `paid - round(paid)` fica em circulacao. Soma do dia = residuo.
	double debug_round = 0.0;
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		// Contadores sao o restante da dotacao do mes; nunca negativos.
		double services_now = safe_nonneg(city.government_budget);
		double works_now = index < count
			? safe_nonneg(ws.city_gov[index].cash) : 0.0;
		// QA t156: contador negativo = gasto acima do limite; o clamp esconde
		// essa parcela da conta `spent` e o Tesouro paga menos do que o gasto
		// criou. Mede o tamanho da fatia clampada.
		if (city.government_budget < -1e-9) {
			debug_neg_services += -city.government_budget;
			if (debug_neg_id.empty()) {
				debug_neg_id = city.id;
			}
		}
		if (index < count && ws.city_gov[index].cash < -1e-9) {
			debug_neg_works += -ws.city_gov[index].cash;
		}
		const double spent =
			(city.regional_budget_open_services - services_now)
			+ (city.regional_budget_open_works - works_now);
		if (spent > 0.0) {
			Money& cash = ws.nation_treasury[city.nation];
			// Vazamento `private_plants` (sonda 10 d, dia 6, drift 53,877):
			// a despesa do intervalo JA' foi executada — a contraparte
			// recebeu no ato (servico, firma, usina). Honorar so' ate' o
			// saldo deixava a diferenca SEM debito nenhum: o clamp do
			// "adiado" (`min(spent - paid, saldo)`) devolvia 0 quando o
			// Tesouro estava zerado e o dinheiro ja' creditado virava M0.
			// O ramo era documentado como inalcancavel, mas o dono ESTATAL
			// da usina privada drena o Tesouro por `treasury::spend` FORA
			// dos contadores regionais (crise/retail), entao a regiao segue
			// com limite que o caixa nao cobre e o fecho cria dinheiro.
			// Correcao: o debito correspondente ao credito ja' dado cai no
			// Tesouro. O saldo pode ficar negativo (divida do Estado) e a
			// dotacao do mes seguinte nasce de max(0, saldo), como antes.
			const double paid = spent;
			cash -= port_to_money(paid);
			debug_round += paid - port_to_double(port_to_money(paid));
			city.regional_budget_spent_month += paid;
			city.regional_budget_spent_total += paid;
			ws.treasury_spent_total += paid;
			spent_total += paid;
			debug_paid += paid;
		} else if (spent < 0.0) {
			// Receita publica do intervalo: entra no Tesouro e NAO aumenta a
			// dotacao do mes (o limite e um teto, nao uma carteira).
			collect(ws, city.nation, -spent);
			debug_round += -spent - port_to_double(port_to_money(-spent));
			debug_collected += -spent;
			city.government_budget = city.regional_budget_open_services;
			if (index < count) {
				ws.city_gov[index].cash = city.regional_budget_open_works;
			}
			services_now = city.government_budget;
			works_now = index < count
				? ws.city_gov[index].cash : 0.0;
		}
		city.regional_budget_open_services = services_now;
		city.regional_budget_open_works = works_now;
	}
	if (std::getenv("OGS_BANK_TRACE") != nullptr) {
		std::fprintf(stdout,
			"[treasury-trace] day=%d reconcile collected=%.6f paid=%.6f"
			" deferred=%.6f spent_total=%.6f neg_services=%.6f"
			" neg_works=%.6f neg_id=%s balance=%.6f round=%.9f"
			" round_ticks=%.2f\n",
			ws.day, debug_collected, debug_paid, debug_deferred,
			spent_total, debug_neg_services, debug_neg_works,
			debug_neg_id.c_str(), total_balance(ws), debug_round,
			debug_round * 10000.0);
	}
	return spent_total;
}

void clear_counters(WorldState& ws) {
	const std::size_t count = std::min(ws.cities.size(), ws.city_gov.size());
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		city.government_budget = 0.0;
		if (index < count) {
			ws.city_gov[index].cash = 0.0;
		}
		city.regional_budget_limit_month = 0.0;
		city.regional_budget_spent_month = 0.0;
		city.regional_budget_deferred_month = 0.0;
		city.regional_budget_open_services = 0.0;
		city.regional_budget_open_works = 0.0;
	}
	ws.regional_budget_started = false;
}

void drain_to_regions(WorldState& ws) {
	// Total publico por nacao = Tesouro + restantes dos contadores virtuais.
	std::map<std::string, Money> per_nation = ws.nation_treasury;
	const std::size_t count = std::min(ws.cities.size(), ws.city_gov.size());
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		per_nation[city.nation] += port_to_money(safe_nonneg(city.government_budget));
		city.government_budget = 0.0;
		if (index < count) {
			per_nation[city.nation] += port_to_money(safe_nonneg(ws.city_gov[index].cash));
			ws.city_gov[index].cash = 0.0;
		}
		city.regional_budget_limit_month = 0.0;
		city.regional_budget_spent_month = 0.0;
		city.regional_budget_deferred_month = 0.0;
		city.regional_budget_open_services = 0.0;
		city.regional_budget_open_works = 0.0;
	}
	ws.nation_treasury.clear();
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		const auto found = per_nation.find(city.nation);
		if (found == per_nation.end()) {
			continue;
		}
		const double amount = port_to_double(found->second);
		per_nation.erase(found);
		// Saldo negativo (divida do Estado) atravessa com o sinal: no mundo
		// OFF o orcamento da cidade E' caixa contado pelo `money_total`, entao
		// descartar o negativo criaria dinheiro ao desligar a flag.
		if (amount != 0.0) {
			city.government_budget += amount;
		}
	}
	// Nacao sem cidade no mundo: o saldo nao se perde. BORDA: soma os ticks
	// (conta pode ser negativa por desenho; o vaso so' recebe o que nao e'
	// divida, como antes com `safe_nonneg`).
	Money leftover = Money{};
	for (const auto& row : per_nation) {
		if (row.second.ticks > 0) {
			leftover += row.second;
		}
	}
	ws.construction_cash += leftover;
	ws.regional_budget_started = false;
}

} // namespace treasury
} // namespace ogs
