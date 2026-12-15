// migration.cpp — B4: migração mensal (êxodo rural → polo urbano e cidade →
// cidade na mesma nação). Conserva pessoas e dinheiro. Cadência A6 (mesma
// agenda da B3): cada cidade roda no seu dia (`cadence_due(day, city_index,
// monthly_period)`), num laço SERIAL determinístico.
//
// Modelo (docs/economy/B4_migration.md):
//   - Êxodo rural: migra quando a renda urbana esperada (salário × chance de
//     emprego − custo de moradia) supera a renda rural por pessoa pela margem
//     `kMigrationGapThreshold`. O fluxo é `migration_monthly_max(ws)` por mês
//     (0,0075 com a flag `people.migration`; 0,005 no legado OFF),
//     saturado pelo diferencial e limitado pela VAGA de moradia no destino
//     (unidades vazias do mercado de moradia, W3).
//   - Cidade → cidade (mesma nação): a fonte empurra para as cidades de maior
//     utilidade (renda líquida esperada + serviços), mesma taxa e mesmo limite
//     de vaga. Internacional fica FORA desta fase (registrado no doc).
//   - Estrutura: migrantes mais jovens (kMigrationAgeWeight) e, no êxodo, dos
//     quintis mais baixos (kMigrationStrataWeight). A poupança per capita do
//     estrato de origem acompanha o migrante — dinheiro conservado.
//
// C++ puro (STL via sim_core.h), sem godot_cpp.

#include "../../sim_core.h"

#include "../../cohorts.h"
#include "../../housing.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ogs {

namespace {

constexpr double kMigEps = 1e-12;

// R5g-QA: teto mensal dependente da flag `people.migration`. OFF fica no valor
// legado da B4 (pins R5f byte-iguais); ON usa o teto calibrado do rework.
double migration_monthly_max(const WorldState& ws) {
	return ws.people_rework.migration
		? kMigrationMonthlyMax : kMigrationMonthlyMaxLegacy;
}

// Piscina de pessoas: coortes (age_band) + quintis (stratum_people) + poupança
// por quintil (stratum_savings) + o escalar de dinheiro (region.cash ou
// pop.savings — em ambos, o invariante é escalar = Σ poupança dos quintis).
// Region e Pop têm a mesma forma; os ponteiros evitam duplicar a mecânica.
// R5a: `cohorts` é o vetor 8×5 do mesmo pool (vazio com a flag OFF); quando
// existe, a retirada/entrada é aplicada também nas células, faixa a faixa.
struct Pool {
	double* age_band;         // [kAgeBands]
	double* stratum_people;   // [kIncomeStrata]
	Money* stratum_savings;   // [kIncomeStrata]
	// B1: os dois pools guardam o escalar em `Money` (ticks): `region.cash` ou
	// `pop.savings` (cache da soma dos quintis). Exatamente um e' nao-nulo.
	Money* cash = nullptr;   // region.cash
	Money* savings = nullptr; // pop.savings
	std::vector<CohortCell>* cohorts = nullptr;  // nullptr/vazio = sem R5a
};

// B1: aplica o delta de dinheiro da movimentacao em ticks. O escalar nunca
// fica negativo; a fracao de tick fica no pagador (o receiver usa o MESMO
// `Money`).
void pool_cash_delta(Pool& p, Money delta) {
	if (p.savings != nullptr) {
		const Money next = *p.savings + delta;
		*p.savings = next.ticks < 0 ? Money{} : next;
		return;
	}
	if (p.cash != nullptr) {
		const Money next = *p.cash + delta;
		*p.cash = next.ticks < 0 ? Money{} : next;
	}
}

// Aplica um delta de PESSOAS nas 5 faixas antigas às 8 faixas do pool. A
// repartição dentro de cada faixa antiga segue as células correntes; o resíduo
// vai para a célula maior. As margens de estrato são ressincronizadas depois.
void cohort_age_delta(std::vector<CohortCell>& cells,
		const double age_delta[kAgeBands]) {
	if (cells.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	for (int old = 0; old < kAgeBands; ++old) {
		const double delta = age_delta[old];
		if (std::abs(delta) <= kMigEps) {
			continue;
		}
		double parts_total = 0.0;
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] == old) {
				parts_total += cohorts::band_total(cells, b);
			}
		}
		if (parts_total <= kMigEps) {
			continue;
		}
		for (int b = 0; b < kCohortBands; ++b) {
			if (kCohortOldBand[b] != old) {
				continue;
			}
			const double band_before = cohorts::band_total(cells, b);
			double change = delta * band_before / parts_total;
			if (std::abs(change) <= kMigEps) {
				continue;
			}
			double assigned = 0.0;
			int largest = 0;
			double largest_value = -1.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				CohortCell& cell = cells[static_cast<std::size_t>(
					cohorts::index(b, s))];
				const double share = band_before > kMigEps
					? std::max(0.0, cell.people) / band_before
					: 1.0 / double(kIncomeStrata);
				const double moved = change * share;
				cell.people = std::max(0.0, cell.people + moved);
				assigned += moved;
				if (cell.people > largest_value) {
					largest_value = cell.people;
					largest = s;
				}
			}
			CohortCell& top = cells[static_cast<std::size_t>(
				cohorts::index(b, largest))];
			top.people = std::max(0.0, top.people + (change - assigned));
			const double band_after = cohorts::band_total(cells, b);
			const double ratio = band_before > kMigEps
				? std::clamp(cohorts::band_female(cells, b)
					/ std::max(band_after, kMigEps), 0.0, 1.0)
				: 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				CohortCell& cell = cells[static_cast<std::size_t>(
					cohorts::index(b, s))];
				cell.female = cell.people * ratio;
			}
		}
	}
}

double pool_population(const Pool& p) {
	double total = 0.0;
	for (int b = 0; b < kAgeBands; ++b) {
		total += std::max(0.0, p.age_band[b]);
	}
	if (total > kMigEps) {
		return total;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		total += std::max(0.0, p.stratum_people[s]);
	}
	return total;
}

// Retira `migrants` pessoas da piscina repartidas por peso etário e por peso
// de estrato, carregando a poupança per capita do estrato de origem. Preenche
// age_out/strata_out/savings_out e devolve o número efetivo (== migrants).
double pool_take(Pool& p, double migrants, const double* age_weight,
		const double* strata_weight, double* age_out, double* strata_out,
		Money* savings_out) {
	for (int b = 0; b < kAgeBands; ++b) {
		age_out[b] = 0.0;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		strata_out[s] = 0.0;
		savings_out[s] = Money{};
	}
	const double total = pool_population(p);
	if (total <= kMigEps || migrants <= kMigEps) {
		return 0.0;
	}
	migrants = std::min(migrants, total);
	// Composição etária (peso relativo por faixa); a última faixa absorve o
	// resíduo para a soma sair EXATA (conservação bit a bit).
	double age_weight_total = 0.0;
	for (int b = 0; b < kAgeBands; ++b) {
		age_weight_total += std::max(0.0, p.age_band[b]) * age_weight[b];
	}
	double age_acc = 0.0;
	for (int b = 0; b + 1 < kAgeBands; ++b) {
		age_out[b] = age_weight_total > kMigEps
			? migrants * std::max(0.0, p.age_band[b]) * age_weight[b]
				/ age_weight_total
			: migrants / double(kAgeBands);
		age_acc += age_out[b];
	}
	age_out[kAgeBands - 1] = migrants - age_acc;
	// Composição de estrato (peso relativo por quintil).
	double strata_weight_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		strata_weight_total += std::max(0.0, p.stratum_people[s])
			* strata_weight[s];
	}
	double strata_acc = 0.0;
	for (int s = 0; s + 1 < kIncomeStrata; ++s) {
		strata_out[s] = strata_weight_total > kMigEps
			? migrants * std::max(0.0, p.stratum_people[s]) * strata_weight[s]
				/ strata_weight_total
			: migrants / double(kIncomeStrata);
		strata_acc += strata_out[s];
	}
	strata_out[kIncomeStrata - 1] = migrants - strata_acc;
	// Poupança que acompanha: per capita do estrato de origem × pessoas do
	// estrato (clamp defensivo; nunca excede a poupança do estrato). B1: a
	// fracao de tick fica na origem e o MESMO `Money` viaja para o destino.
	Money total_savings = Money{};
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double savings_units = std::max(Money{},
			p.stratum_savings[s]).to_units_double();
		const double per_person = p.stratum_people[s] > kMigEps
			? savings_units / p.stratum_people[s]
			: 0.0;
		savings_out[s] = port_to_money_bounded(strata_out[s] * per_person,
			savings_units);
		total_savings += savings_out[s];
	}
	// Debita.
	if (p.cohorts != nullptr && !p.cohorts->empty()) {
		double age_removed[kAgeBands];
		for (int b = 0; b < kAgeBands; ++b) {
			age_removed[b] = -age_out[b];
		}
		cohort_age_delta(*p.cohorts, age_removed);
	}
	for (int b = 0; b < kAgeBands; ++b) {
		p.age_band[b] = std::max(0.0, p.age_band[b] - age_out[b]);
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		p.stratum_people[s] = std::max(0.0, p.stratum_people[s] - strata_out[s]);
		p.stratum_savings[s] = std::max(Money{},
			p.stratum_savings[s] - savings_out[s]);
	}
	if (p.cohorts != nullptr && p.cohorts->size()
			== static_cast<std::size_t>(kCohortCells)) {
		cohorts::sync_people(*p.cohorts, p.stratum_people);
		cohorts::sync_savings(*p.cohorts, p.stratum_savings);
	}
	pool_cash_delta(p, -total_savings);
	return migrants;
}

// Credita migrantes na piscina destino (mesma composição/poupança que saíram).
void pool_add(Pool& p, const double* age_in, const double* strata_in,
		const Money* savings_in) {
	if (p.cohorts != nullptr && !p.cohorts->empty()) {
		double delta[kAgeBands];
		for (int b = 0; b < kAgeBands; ++b) {
			delta[b] = std::max(0.0, age_in[b]);
		}
		cohort_age_delta(*p.cohorts, delta);
	}
	for (int b = 0; b < kAgeBands; ++b) {
		p.age_band[b] += std::max(0.0, age_in[b]);
	}
	Money total_savings_money = Money{};
	for (int s = 0; s < kIncomeStrata; ++s) {
		p.stratum_people[s] += std::max(0.0, strata_in[s]);
		const Money saving = std::max(Money{}, savings_in[s]);
		p.stratum_savings[s] += saving;
		total_savings_money += saving;
	}
	if (p.cohorts != nullptr && p.cohorts->size()
			== static_cast<std::size_t>(kCohortCells)) {
		cohorts::sync_people(*p.cohorts, p.stratum_people);
		cohorts::sync_savings(*p.cohorts, p.stratum_savings);
	}
	pool_cash_delta(p, total_savings_money);
}

// R5f: `dependents` e' derivado de `population - labor_force` (labor.cpp).
// O movimento de pessoas muda a populacao no meio do dia; sem esta passada o
// valor exibido/salvo fica defasado do que o load reconstroi.
void refresh_dependents(Pop& pop) {
	pop.dependents = std::max(0.0, pop.population - pop.labor_force);
}

// Vaga de moradia no destino (pessoas): unidades vazias × pessoas por
// domicílio. 0 = sem vaga (destino cheio) — a migração não entra além do que o
// mercado de moradia comporta.
double urban_vacancy_people(const WorldState& ws, std::size_t ci) {
	if (ci >= ws.housing.size()) {
		return 0.0;
	}
	const CityHousing& house = ws.housing[ci];
	double units = 0.0;
	for (int t = 0; t < TIER_COUNT; ++t) {
		units += std::max(0.0, house.vacancy[t]);
	}
	if (units <= kMigEps) {
		return 0.0;
	}
	const double households = house.households > 0.0 ? house.households : 0.0;
	if (households <= kMigEps) {
		return 0.0;
	}
	const double pop = house.pop_anchor > 0.0
		? house.pop_anchor
		: std::max(1.0, ws.cities[ci].simulation_population);
	return units * (pop / households);
}

// Utilidade urbana de uma cidade (por trabalhador/dia): salário × chance de
// emprego − aluguel + serviços. Lê os sinais do fechamento anterior (estado
// persistido — moradia/salários do dia já rodado), como a mobilidade B2.
// B6: o custo de moradia é o que o migrante REALMENTE pagaria — o aluguel
// urbano se há vaga no polo; sem vaga, o aluguel do ANEL periurbano (por
// pessoa/dia), que é o destino do excedente. Sem dado de propriedade, o anel
// custa 0 e o comportamento é o da B4 sozinha.
double city_utility(WorldState& ws, SimCore& core, std::size_t ci) {
	const City& city = ws.cities[ci];
	const double labor_force = std::max(1.0, city.pop.labor_force);
	// Salário urbano × chance de emprego = (folha ÷ empregados) × (empregados ÷
	// força de trabalho) = folha ÷ força. A folha só paga os empregados, então
	// o quociente JÁ embute a chance de emprego (evita o duplo desconto).
	const double expected = std::max(0.0, city.pop.wage_income) / labor_force;
	double rent = std::max(0.0, housing::daily_rent_obligation(ws, ci))
		/ labor_force;
	if (urban_vacancy_people(ws, ci) <= kMigEps) {
		// Polo cheio: quem chega assenta no anel e paga o aluguel de lá.
		rent = core.ring_home_cost_per_day(city);
	}
	const double services = std::max(0.0, city.service_revenue)
		/ std::max(1.0, city.simulation_population);
	double utility = expected - rent + kMigrationServiceWeight * services;
	// R7.4 (secao 6.3): com `rework.housing_supply` ON o custo de moradia do
	// destino entra como penalidade determinista
	// stress_penalty = kMigrationHousingStressWeight * housing_stress,
	// multiplicando o atrativo do destino (mais estresse -> menos atrativo,
	// nos dois sinais). Sem RNG; OFF mantem a utilidade legada byte a bit.
	if (ws.housing_supply && ci < ws.housing.size()) {
		const double stress = std::clamp(
			ws.housing[ci].housing_stress, 0.0, 1.0);
		const double penalty = kMigrationHousingStressWeight * stress;
		utility *= utility >= 0.0 ? (1.0 - penalty) : (1.0 + penalty);
	}
	return utility;
}

// Êxodo rural: interior → polo urbano da MESMA cidade. Devolve o nº de pessoas
// movidas (0 = sem fluxo: sem dado, sem diferencial ou sem vaga no destino).
double migrate_region_to_urban(WorldState& ws, SimCore& core, std::size_t ci) {
	City& city = ws.cities[ci];
	Region& region = city.region;
	Pop& pop = city.pop;
	if (!region.ready || !region.demography_ready || !region.strata_ready
			|| !pop.demography_ready || !pop.strata_ready) {
		return 0.0;
	}
	const double region_pop = std::max(0.0, region.region_pop);
	if (region_pop <= kMigEps) {
		return 0.0;
	}
	// B6: quem já mora no anel não é mais população rural (não entra no êxodo).
	const double rural_pop = std::max(0.0, region_pop - region.ring_population);
	if (rural_pop <= kMigEps) {
		return 0.0;
	}
	const double rural_income = std::max(0.0, region.income) / region_pop;
	const double urban_net = city_utility(ws, core, ci);
	const double gap = rural_income > kMigEps
		? (urban_net - rural_income) / rural_income : 0.0;
	if (gap <= kMigrationGapThreshold) {
		return 0.0;
	}
	const double drive = std::clamp(
		(gap - kMigrationGapThreshold) / kMigrationGapScale, 0.0, 1.0);
	double migrants = rural_pop * migration_monthly_max(ws) * drive;
	// B5: região sem infraestrutura expulsa mais gente (fator sobre o fluxo,
	// sinal correto: infra baixa → fator > 1; pessoas continuam conservadas).
	migrants *= core.infra_exodus_multiplier(region);
	// B7: fome prolongada no interior empurra o êxodo (pressão extra declarada).
	if (region.famine_months >= kFamineMigrationMonths) {
		migrants *= (1.0 + kFamineMigrationBoost);
	}
	// B6: o limite de vagas considera o ANEL periurbano. Quando o polo está
	// cheio, o excedente do êxodo assenta no anel (vaga mensal declarada) em
	// vez de ser barrado — sem criar pessoas: o morador do anel continua em
	// `region_pop` (é um SUBCONJUNTO do interior).
	const double urban_room = urban_vacancy_people(ws, ci);
	const double ring_room = core.ring_vacancy_people(city);
	const double room_total = urban_room + ring_room;
	if (room_total <= kMigEps) {
		return 0.0;
	}
	migrants = std::min(migrants, room_total);
	if (migrants <= kMigEps) {
		return 0.0;
	}

	const double planned_urban = std::min(migrants, urban_room);
	double moved_urban = 0.0;
	if (planned_urban > kMigEps) {
		Pool src{region.age_band, region.stratum_people, region.stratum_savings,
			&region.cash, nullptr, &region.cohorts};
		Pool dst{pop.age_band, pop.stratum_people, pop.stratum_savings,
			nullptr, &pop.savings, &pop.cohorts};
		double age_out[kAgeBands];
		double strata_out[kIncomeStrata];
		Money savings_out[kIncomeStrata];
		moved_urban = pool_take(src, planned_urban, kMigrationAgeWeight,
			kMigrationStrataWeight, age_out, strata_out, savings_out);
		pool_add(dst, age_out, strata_out, savings_out);
	}
	double moved_ring = 0.0;
	const double planned_ring = migrants - moved_urban;
	if (planned_ring > kMigEps) {
		moved_ring = std::min(planned_ring, std::max(0.0,
			region.region_pop - region.ring_population));
		if (moved_ring > kMigEps) {
			region.ring_population += moved_ring;
			region.migration_ring_in_total += moved_ring;
			region.migration_month_ring_in += moved_ring;
		}
	}

	region.migration_rural_in_total += moved_urban;
	region.migration_month_rural_in = moved_urban;
	if (moved_urban + moved_ring <= kMigEps) {
		return 0.0;
	}
	// O interior perdeu gente (para o urbano) e o urbano ganhou: reaplica os
	// totais derivados. O anel não muda o total do interior.
	core.apply_demography(city);
	core.apply_region_demography(city);
	refresh_dependents(city.pop);
	return moved_urban + moved_ring;
}

// Cidade → cidade (mesma nação): a cidade fonte `ci` empurra para cidades de
// maior utilidade. Fonte-cêntrico (determinístico): cada cidade, no seu dia da
// cadência, distribui a própria saída. Devolve o total que saiu.
double migrate_city_out(WorldState& ws, SimCore& core, std::size_t ci,
		const std::vector<double>& utility) {
	City& src = ws.cities[ci];
	Pop& spop = src.pop;
	if (!spop.demography_ready || !spop.strata_ready) {
		return 0.0;
	}
	const double src_pop = std::max(0.0, spop.population);
	if (src_pop <= kMigEps) {
		return 0.0;
	}
	const double u_i = utility[ci];
	// Soma das utilidades acima da minha (e o máximo), na minha nação.
	double nation_max = u_i;
	double weight_sum = 0.0;
	for (std::size_t j = 0; j < ws.cities.size(); ++j) {
		if (j == ci || ws.cities[j].nation != src.nation) {
			continue;
		}
		const double u_j = utility[j];
		if (u_j <= u_i) {
			continue;
		}
		nation_max = std::max(nation_max, u_j);
		weight_sum += (u_j - u_i);
	}
	if (weight_sum <= kMigEps) {
		return 0.0;
	}
	const double gap = std::max(0.0, nation_max - u_i)
		/ std::max(std::abs(u_i), kMigEps);
	if (gap <= kMigrationGapThreshold) {
		return 0.0;
	}
	const double drive = std::clamp(
		(gap - kMigrationGapThreshold) / kMigrationGapScale, 0.0, 1.0);
	const double out_total = src_pop * migration_monthly_max(ws) * drive;
	if (out_total <= kMigEps) {
		return 0.0;
	}

	// B7: fome prolongada na cidade empurra a saída (pressão extra declarada),
	// limitada pela vaga de moradia do destino no laço abaixo.
	double out_boosted = out_total;
	if (spop.famine_months >= kFamineMigrationMonths) {
		out_boosted *= (1.0 + kFamineMigrationBoost);
	}
	// Reaplica o teto por vaga em cada destino (o laço já faz `min(m, vaga)`).

	// Perfil de estrato da cidade → cidade: proporcional à população (o
	// diferencial atrai todas as faixas; só o êxodo rural enviesa o estrato).
	static constexpr double kUniformStrata[kIncomeStrata] = {1.0, 1.0, 1.0, 1.0, 1.0};
	Pool sp{spop.age_band, spop.stratum_people, spop.stratum_savings,
		nullptr, &spop.savings, &spop.cohorts};
	double moved_total = 0.0;
	for (std::size_t j = 0; j < ws.cities.size(); ++j) {
		if (j == ci || ws.cities[j].nation != src.nation) {
			continue;
		}
		const double u_j = utility[j];
		if (u_j <= u_i) {
			continue;
		}
		City& dst = ws.cities[j];
		Pop& dpop = dst.pop;
		if (!dpop.demography_ready || !dpop.strata_ready) {
			continue;
		}
		double m = out_boosted * (u_j - u_i) / weight_sum;
		m = std::min(m, urban_vacancy_people(ws, j));
		if (m <= kMigEps) {
			continue;
		}
		double age_out[kAgeBands];
		double strata_out[kIncomeStrata];
		Money savings_out[kIncomeStrata];
		Pool dp{dpop.age_band, dpop.stratum_people, dpop.stratum_savings,
			nullptr, &dpop.savings, &dpop.cohorts};
		const double moved = pool_take(sp, m, kMigrationAgeWeight,
			kUniformStrata, age_out, strata_out, savings_out);
		pool_add(dp, age_out, strata_out, savings_out);
		src.region.migration_city_out_total += moved;
		dst.region.migration_city_in_total += moved;
		// Fluxo do mês do DESTINO: a entrada conta na janela do próprio destino
		// (cada cidade mede no seu dia A6; o reset acontece lá, numa passada
		// anterior à migração do dia, então nada é zerado por outra cidade).
		dst.region.migration_month_city_in += moved;
		moved_total += moved;
		core.apply_demography(dst);
		core.reconcile_city_population(dst);
		refresh_dependents(dpop);
	}
	if (moved_total > kMigEps) {
		src.region.migration_month_city_out = moved_total;
		core.apply_demography(src);
		core.reconcile_city_population(src);
		refresh_dependents(spop);
	}
	return moved_total;
}

// ---------------------------------------------------------------------------
// R5f - trajetoria nacional (D2): variavel agregada por nacao. `population` e'
// `Sum city.population` (a populacao exibida da nacao), `urban` e'
// `Sum simulation_population` e `rural` e' `Sum (region_pop - ring_population)`.
// ---------------------------------------------------------------------------
struct NationTotals {
	double population = 0.0;
	double urban = 0.0;
	double rural = 0.0;
	std::vector<std::size_t> cities;
};

double rural_pop_of(const Region& region) {
	return std::max(0.0, std::max(0.0, region.region_pop)
		- std::max(0.0, region.ring_population));
}

std::map<std::string, NationTotals> nation_totals(const WorldState& ws) {
	std::map<std::string, NationTotals> out;
	for (std::size_t i = 0; i < ws.cities.size(); ++i) {
		const City& city = ws.cities[i];
		if (city.nation.empty()) {
			continue;
		}
		NationTotals& totals = out[city.nation];
		totals.population += std::max(0.0, city.population);
		totals.urban += std::max(0.0, city.simulation_population);
		totals.rural += city.region.ready
			? rural_pop_of(city.region) : 0.0;
		totals.cities.push_back(i);
	}
	return out;
}

// Congela U_n(0) no primeiro tick com a flag: a ancora e' o nivel do PROPRIO
// mundo, nunca o nivel do WUP. Nacao sem D2 nao recebe ancora.
void freeze_migration_anchors(WorldState& ws,
		const std::map<std::string, NationTotals>& totals) {
	bool added = false;
	for (const auto& row : totals) {
		if (row.second.population <= kMigEps) {
			continue;
		}
		if (ws.urban_trajectories.find(row.first)
				== ws.urban_trajectories.end()) {
			continue;
		}
		if (ws.migration_anchor_u0.find(row.first)
				!= ws.migration_anchor_u0.end()) {
			continue;
		}
		ws.migration_anchor_u0[row.first] = std::clamp(
			row.second.urban / row.second.population, 0.0, 1.0);
		added = true;
	}
	if (added && ws.migration_anchor_day < 0) {
		ws.migration_anchor_day = ws.day;
	}
	if (ws.migration_anchor_base_year == 0) {
		for (const auto& row : ws.urban_trajectories) {
			if (row.second.valid) {
				ws.migration_anchor_base_year = row.second.base_year;
				break;
			}
		}
	}
}

double move_pool_people(Pool& src, Pool& dst, double planned) {
	double age_out[kAgeBands];
	double strata_out[kIncomeStrata];
	Money savings_out[kIncomeStrata];
	const double moved = pool_take(src, planned, kMigrationAgeWeight,
		kMigrationStrataWeight, age_out, strata_out, savings_out);
	if (moved > kMigEps) {
		pool_add(dst, age_out, strata_out, savings_out);
	}
	return moved;
}

} // namespace

void SimCore::phase_migration_trajectory() {
	if (!ws_.people_rework.migration) {
		return;
	}
	const std::map<std::string, NationTotals> totals = nation_totals(ws_);
	freeze_migration_anchors(ws_, totals);
	const int period = std::max(1, ws_.cadence.monthly_period);
	if (ws_.day <= 0 || (ws_.day % period) != 0) {
		return;
	}
	std::map<std::string, MigrationNationDiag> diag;
	double flow_last = 0.0;
	for (const auto& row : totals) {
		const std::string& nation = row.first;
		const NationTotals& t = row.second;
		if (t.population <= kMigEps) {
			continue;
		}
		MigrationNationDiag entry;
		entry.urban_share = std::clamp(t.urban / t.population, 0.0, 1.0);
		const auto capped_previous =
			ws_.migration_capped_nation.find(nation);
		if (capped_previous != ws_.migration_capped_nation.end()) {
			entry.capped_months = capped_previous->second;
		}
		const auto trajectory = ws_.urban_trajectories.find(nation);
		if (trajectory == ws_.urban_trajectories.end()
				|| !trajectory->second.valid) {
			entry.has_data = false;
			diag[nation] = entry;
			continue;
		}
		entry.has_data = true;
		entry.wup_level_2026 = trajectory->second.share[0];
		const auto anchor = ws_.migration_anchor_u0.find(nation);
		if (anchor == ws_.migration_anchor_u0.end()) {
			diag[nation] = entry;
			continue;
		}
		entry.u0 = anchor->second;
		const double years = double(ws_.day) / 365.0;
		const double current_delta = trajectory->second.delta_at(years);
		const double next_delta = trajectory->second.delta_at(
			years + 1.0 / 12.0);
		const double target = std::clamp(
			entry.u0 + next_delta, 0.0, 1.0);
		entry.target_delta = next_delta;
		double flow = (target - entry.urban_share) * t.population;
		// Trajetoria crescente: nao ha migracao de volta (plano §2.6). Decrescente
		// (DeltaWUP negativo) o fluxo reverso e' permitido, com o MESMO teto.
		const bool declining = next_delta < current_delta - kMigEps;
		if (!declining) {
			flow = std::max(0.0, flow);
		}
		if (std::fabs(flow) <= kMigEps) {
			diag[nation] = entry;
			continue;
		}
		const double source_stock = flow > 0.0 ? t.rural : t.urban;
		double cap = migration_monthly_max(ws_) * source_stock;
		cap = std::min(cap, source_stock);
		if (std::fabs(flow) > cap + kMigEps) {
			flow = flow > 0.0 ? cap : -cap;
			entry.capped = true;
			++entry.capped_months;
			++ws_.migration_capped_months;
			++ws_.migration_capped_nation[nation];
		}
		entry.flow = flow;
		flow_last += flow;
		const double magnitude = std::fabs(flow);
		double moved_nation = 0.0;
		for (const std::size_t ci : t.cities) {
			if (ci >= ws_.cities.size()) {
				continue;
			}
			City& city = ws_.cities[ci];
			Region& region = city.region;
			Pop& pop = city.pop;
			if (!region.ready) {
				continue;
			}
			const double source_i = flow > 0.0
				? rural_pop_of(region)
				: std::max(0.0, city.simulation_population);
			if (source_i <= kMigEps || source_stock <= kMigEps) {
				continue;
			}
			const double planned = magnitude * source_i / source_stock;
			if (planned <= kMigEps) {
				continue;
			}
			if (!region.demography_ready || !region.strata_ready
					|| !pop.demography_ready || !pop.strata_ready) {
				ws_.migration_unallocated_total += planned;
				continue;
			}
			double moved = 0.0;
			if (flow > 0.0) {
				const double urban_room = urban_vacancy_people(ws_, ci);
				const double ring_room = ring_vacancy_people(city);
				const double room = urban_room + ring_room;
				if (room <= kMigEps) {
					ws_.migration_unallocated_total += planned;
					continue;
				}
				moved = std::min(planned, room);
				const double to_urban = std::min(moved, urban_room);
				if (to_urban > kMigEps) {
					Pool src{region.age_band, region.stratum_people,
						region.stratum_savings, &region.cash, nullptr,
						&region.cohorts};
					Pool dst{pop.age_band, pop.stratum_people,
						pop.stratum_savings, nullptr, &pop.savings,
						&pop.cohorts};
					move_pool_people(src, dst, to_urban);
					region.migration_rural_in_total += to_urban;
					region.migration_month_rural_in += to_urban;
					apply_demography(city);
					apply_region_demography(city);
					refresh_dependents(pop);
				}
				const double to_ring = moved - to_urban;
				if (to_ring > kMigEps) {
					const double ring_cap = std::max(0.0,
						region.region_pop - region.ring_population);
					const double ring_moved = std::min(to_ring, ring_cap);
					region.ring_population += ring_moved;
					region.migration_ring_in_total += ring_moved;
					region.migration_month_ring_in += ring_moved;
					moved = to_urban + ring_moved;
				}
				reconcile_city_population(city);
			} else {
				moved = std::min(planned,
					std::max(0.0, pop.population));
				if (moved > kMigEps) {
					Pool src{pop.age_band, pop.stratum_people,
						pop.stratum_savings, nullptr, &pop.savings,
						&pop.cohorts};
					Pool dst{region.age_band, region.stratum_people,
						region.stratum_savings, &region.cash, nullptr,
						&region.cohorts};
					move_pool_people(src, dst, moved);
					region.migration_rural_in_total -= moved;
					region.migration_month_rural_in -= moved;
					apply_demography(city);
					apply_region_demography(city);
					refresh_dependents(pop);
					reconcile_city_population(city);
				}
			}
			moved_nation += moved;
			if (planned - moved > kMigEps) {
				ws_.migration_unallocated_total += planned - moved;
			}
		}
		(void)moved_nation;
		diag[nation] = entry;
	}
	ws_.migration_diag = std::move(diag);
	ws_.migration_flow_last = flow_last;
	ws_.migration_flow_last_day = ws_.day;
}

void SimCore::phase_migration() {
	// Laço SERIAL (determinístico). A utilidade de cada cidade é um retrato
	// congelado no topo do dia (como o plano de comércio A7): a migração de uma
	// cidade não realimenta a decisão de outra no MESMO dia.
	const int month_period = ws_.cadence.monthly_period;
	const std::size_t n = ws_.cities.size();
	const bool trajectory_on = ws_.people_rework.migration;
	if (trajectory_on) {
		// R5f: camada NACIONAL da trajetória. Congela U_n(0) no primeiro tick
		// com a flag e, no início de cada janela mensal (dia % período == 0),
		// calcula F_n e rateia pro rata do estoque de ORIGEM. Nação sem D2
		// continua no mecanismo de utilidade abaixo.
		phase_migration_trajectory();
	}
	std::vector<double> utility(n, 0.0);
	for (std::size_t i = 0; i < n; ++i) {
		utility[i] = city_utility(ws_, *this, i);
	}
	// Passada 1 — RESET dos fluxos do mês para as cidades que fecham HOJE.
	// Roda ANTES de qualquer migração: a entrada cidade→cidade de outra cidade
	// no mesmo dia não pode ser zerada por um reset posterior. R5f: os fluxos
	// rurais do fechamento nacional ficam publicados até a próxima janela (o
	// reset do dia da cadência não os apaga).
	for (std::size_t i = 0; i < n; ++i) {
		if (!cadence_due(ws_.day, i, month_period)) {
			continue;
		}
		Region& region = ws_.cities[i].region;
		if (!region.ready) {
			continue;  // sem dado de região = inerte
		}
		const bool national_anchor = trajectory_on
			&& ws_.urban_trajectories.find(
				ws_.cities[i].nation) != ws_.urban_trajectories.end();
		if (!national_anchor) {
			region.migration_month_rural_in = 0.0;
			region.migration_month_ring_in = 0.0;
		}
		region.migration_month_city_in = 0.0;
		region.migration_month_city_out = 0.0;
		region.migration_month_net = 0.0;
		region.migration_month_rate = 0.0;
	}
	// Passada 2 — MIGRAÇÃO: êxodo rural (interior → polo urbano) e cidade →
	// cidade (mesma nação), na ordem fixa das cidades. R5f: na nação com
	// trajetória o êxodo já rodou na camada nacional; o gap de utilidade fica
	// só para a nação sem D2 (no_data honesto).
	for (std::size_t i = 0; i < n; ++i) {
		if (!cadence_due(ws_.day, i, month_period)) {
			continue;
		}
		City& city = ws_.cities[i];
		if (!city.region.ready) {
			continue;
		}
		const bool national_anchor = trajectory_on
			&& ws_.urban_trajectories.find(city.nation)
				!= ws_.urban_trajectories.end();
		if (!national_anchor) {
			migrate_region_to_urban(ws_, *this, i);
		}
		migrate_city_out(ws_, *this, i, utility);
	}
	// Passada 3 — TAXA LÍQUIDA do mês (fração da população exibida), já com a
	// entrada cidade→cidade completa (todas as fontes rodaram na passada 2).
	for (std::size_t i = 0; i < n; ++i) {
		if (!cadence_due(ws_.day, i, month_period)) {
			continue;
		}
		City& city = ws_.cities[i];
		Region& region = city.region;
		if (!region.ready) {
			continue;
		}
		const double total_pop = std::max(1.0,
			city.simulation_population + std::max(0.0, region.region_pop));
		region.migration_month_net = region.migration_month_rural_in
			+ region.migration_month_city_in - region.migration_month_city_out;
		region.migration_month_rate = region.migration_month_net / total_pop;
	}
}

} // namespace ogs
