// Módulo de domínio: estratos de renda com patrimônio (B2).
//
// A POP é cinco QUINTIS de renda por cidade, numa dimensão separada da
// escolaridade (3 níveis). A escolaridade define o acesso à vaga; o quintil
// define a renda de capital/dispersão salarial, o consumo, a poupança, a
// dívida (0 até a Parte C), o patrimônio e a posse de moradia.
//
// O que é DADO (`data/definitions/economy/inequality.json`, lido pelo
// GeographyService): os quintis de renda observados por nação (World Bank
// SI.DST, 154/179) e o Gini (SI.POV.GINI). O que é MODELO DECLARADO
// (sim_constants.h): o gradiente de escolaridade por quintil, a dispersão
// salarial dentro do nível, a concentração da riqueza, as taxas de poupança
// por quintil e por faixa etária e a mobilidade. Sem dado por nação, a
// repartição inicial é a proxy lognormal do Gini declarado (mesma família
// usada pela F7).
//
// O Gini do dia 365 NÃO é ancorado: ele é medido das rendas efetivamente pagas
// (salário por escolaridade × dispersão, capital/aluguel pelos donos,
// transferência per capita). Ver `docs/economy/B2_strata.md`.
//
// C++ puro (STL via sim_core.h), sem godot_cpp.

#include "../../sim_core.h"

#include "../../cohorts.h"
#include "../../informality_endogenous.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "../../underemployment.h"
#include "../../urban_types.h"

#include <algorithm>
#include <cstddef>
#include <cmath>

namespace ogs {

namespace {

constexpr double kStrataEps = 1e-9;

// Padrão de moradia de cada quintil (liga ao estoque/dado do §19): os dois
// quintis de baixo moram no popular, os dois do meio no médio, o topo no alto.
constexpr int kStrataTier[kIncomeStrata] = {
	TIER_POPULAR, TIER_POPULAR, TIER_MEDIO, TIER_MEDIO, TIER_ALTO};

double safe_nonneg(double value) {
	return std::max(0.0, std::isfinite(value) ? value : 0.0);
}

void normalize(double* values, int count) {
	double total = 0.0;
	for (int i = 0; i < count; ++i) {
		values[i] = safe_nonneg(values[i]);
		total += values[i];
	}
	if (total <= kStrataEps) {
		for (int i = 0; i < count; ++i) {
			values[i] = 1.0 / double(count);
		}
		return;
	}
	for (int i = 0; i < count; ++i) {
		values[i] /= total;
	}
}

// B7 — renda de MERCADO dos quintis: salário (com penalidade informal),
// capital e aluguel recebido pelos donos. A folha total NÃO muda: o peso do
// quintil é multiplicado pelo fator informal e renormalizado. `informal_income`
// guarda a renda informal do dia por quintil (informativa).
void compute_strata_market(Pop& pop, bool use_paid_average) {
	// 1. Salário: peso por quintil (composição educacional × dispersão).
	// R6d (D-R6d-4): com o subemprego ON, o peso usa a MEDIA PAGA por nivel
	// (`wage_income_by_level / employed_by_level`), nao o salario de mercado.
	// A renormalizacao abaixo preserva `pop.wage_income` (nada e' criado); a
	// perda do subemprego passa a aparecer na distribuicao por estrato. OFF
	// mantem a formula antiga bit a bit (`wage_by_level`).
	double paid_average[kEducationLevels] = {};
	underemployment::paid_average(pop.wage_income_by_level,
		pop.employed_by_level, pop.wage_by_level, use_paid_average,
		paid_average);
	double wage_weight[kIncomeStrata] = {};
	for (int s = 0; s < kIncomeStrata; ++s) {
		double w = 0.0;
		for (int e = 0; e < kEducationLevels; ++e) {
			w += pop.stratum_education_mix[s][e]
				* paid_average[e];
		}
		w *= std::max(pop.stratum_wage_factor[s], 0.02);
		wage_weight[s] = w * std::max(pop.stratum_people[s], 0.0);
	}
	double informal_factor[kIncomeStrata] = {};
	double wage_total_weight = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		informal_factor[s] = informality_endogenous::informal_wage_factor(
			pop.informal_labor_share[s], kInformalWagePenalty,
			pop.informal_crisis_factor);
		wage_weight[s] *= informal_factor[s];
		wage_total_weight += wage_weight[s];
	}
	const double wage_bill = std::max(0.0, pop.wage_income);
	// B1: a folha dos quintis sai de UM `Money` (o total do dia) e o rateio
	// por maior-resto fecha a soma EXATA nas partes.
	std::vector<double> wage_weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		wage_weights[static_cast<std::size_t>(s)] = wage_weight[s];
	}
	const std::vector<Money> wage_parts = wage_total_weight > kStrataEps
		? split_largest_remainder(port_to_money(wage_bill), wage_weights)
		: std::vector<Money>(kIncomeStrata, Money{});
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_wage[s] = wage_parts[static_cast<std::size_t>(s)];
		pop.informal_income[s] = informal_factor[s] > kStrataEps
			? port_to_double(pop.stratum_wage[s])
				* pop.informal_labor_share[s]
				* kInformalWagePenalty * pop.informal_crisis_factor
				/ informal_factor[s] : 0.0;
	}
	// 2. Capital e aluguel recebido pelos DONOS (participação de riqueza).
	// B1 (vazamento residual): os dois totais sao `Money` e o rateio por
	// maior-resto fecha a soma por estrato EXATA — o fecho da renda deixa de
	// carregar a fracao de tick que cada estrato recebia em `double`.
	const Money capital_money = port_to_money(std::max(0.0,
		pop.capital_income));
	const Money rent_money = std::max(Money{}, pop.rent_income);
	double capital_weight_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		capital_weight_total += pop.stratum_capital_share[s];
	}
	std::vector<double> capital_weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		capital_weights[static_cast<std::size_t>(s)] =
			capital_weight_total > kStrataEps
				? pop.stratum_capital_share[s] / capital_weight_total
				: 1.0 / double(kIncomeStrata);
	}
	const std::vector<Money> capital_parts = split_largest_remainder(
		capital_money, capital_weights);
	const std::vector<Money> rent_parts = split_largest_remainder(
		rent_money, capital_weights);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_capital[s] =
			port_to_double(capital_parts[static_cast<std::size_t>(s)]);
		pop.stratum_rent[s] =
			port_to_double(rent_parts[static_cast<std::size_t>(s)]);
	}
}

} // namespace

// ---------------------------------------------------------------------------
// Semeadura
// ---------------------------------------------------------------------------
// `shares` = quintis de renda OBSERVADOS (fração da renda total, soma ~1) ou
// `nullptr`. A população de cada quintil é 20% (quintil = 20% de pessoas by
// definition); o dado entra na repartição da RENDA, não no tamanho do grupo.
void SimCore::seed_strata(City& city, const double* shares) {
	Pop& pop = city.pop;
	// B2 (correção): registra a ORIGEM da repartição. `set_income_gini` só
	// re-semeia a proxy; quintis observados nunca são sobrescritos por ela.
	pop.strata_from_data = shares != nullptr;
	double income_share[kIncomeStrata];
	if (shares != nullptr) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			income_share[s] = safe_nonneg(shares[s]);
		}
		double sum = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			sum += income_share[s];
		}
		if (sum <= kStrataEps) {
			for (int s = 0; s < kIncomeStrata; ++s) {
				income_share[s] = 1.0 / double(kIncomeStrata);
			}
		} else {
			for (int s = 0; s < kIncomeStrata; ++s) {
				income_share[s] /= sum;
			}
		}
	} else {
		// Proxy lognormal do Gini declarado: sigma do Gini e a fração da renda
		// de cada quintil pela integral da lognormal entre os quantis. Sem Gini
		// (cidade sintética): quintis iguais — ausência explícita.
		const double gini = std::clamp(city.income_gini, 0.0, 1.0);
		if (gini <= kStrataEps) {
			for (int s = 0; s < kIncomeStrata; ++s) {
				income_share[s] = 1.0 / double(kIncomeStrata);
			}
		} else {
			double sigma = std::sqrt(2.0) * normal_quantile(0.5 * (1.0 + gini));
			sigma = std::clamp(sigma, 0.15, 1.50);
			// Média 1 em unidades relativas (μ = −σ²/2 não entra na fração de
			// cada quintil: as duas pontas se cancelam na normalização).
			double previous = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double upper = double(s + 1) / double(kIncomeStrata);
				// E[X · 1{q_prev<X<Q_next}] / E[X] = Φ(z_next − σ) − Φ(z_prev − σ),
				// com z = Φ⁻¹(q) porque x_q = exp(μ + σ·z). A versão anterior
				// tomava log(Φ⁻¹(q)) — Φ⁻¹ é negativo para q < 0,5 — e devolvia
				// quintis 0,0 nas duas metades pobres (Q5 = 73% com Gini 0,41).
				const double z_prev = normal_quantile(previous);
				const double z_next = normal_quantile(upper);
				income_share[s] = std::max(0.0,
					normal_cdf(z_next - sigma) - normal_cdf(z_prev - sigma));
				previous = upper;
			}
			normalize(income_share, kIncomeStrata);
		}
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.strata_income_share[s] = income_share[s];
	}
	// População: 20% cada; se a cidade já tem população, ela manda.
	rescale_strata_population(pop);
	// Composição educacional, dispersão salarial (calibrada nos quintis) e
	// participação no capital (riqueza mais concentrada que a renda).
	double wage_weight[kIncomeStrata] = {};
	for (int s = 0; s < kIncomeStrata; ++s) {
		double mix[kEducationLevels];
		double mix_sum = 0.0;
		for (int e = 0; e < kEducationLevels; ++e) {
			pop.stratum_education_mix[s][e] =
				kStrataEducation[s][e];
			mix[e] = pop.stratum_education_mix[s][e];
			mix_sum += mix[e];
		}
		normalize(mix, kEducationLevels);
		for (int e = 0; e < kEducationLevels; ++e) {
			pop.stratum_education_mix[s][e] = mix[e];
		}
		// Peso salarial relativo da composição (prêmio por escolaridade do
		// próprio modelo; o nível absoluto vem do mercado de trabalho).
		double w = 0.0;
		for (int e = 0; e < kEducationLevels; ++e) {
			w += mix[e] * kLaborWageRatio[e];
		}
		wage_weight[s] = std::max(w, kStrataEps);
	}
	// Fração da renda que o capital/aluguel deve preencher (modelo). A renda
	// salarial semeada é o resto; `wage_factor` é a dispersão DENTRO do nível
	// que reproduz os quintis observados, normalizada para média 1.
	double wage_target[kIncomeStrata];
	double wage_target_sum = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double capital_share = std::clamp(
			kStrataCapitalIncomeShare, 0.0, 0.9);
		wage_target[s] = income_share[s] * (1.0 - capital_share);
		wage_target_sum += wage_target[s];
	}
	if (wage_target_sum > kStrataEps) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			wage_target[s] /= wage_target_sum;
		}
	}
	double scale = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		scale += wage_target[s] / wage_weight[s];
	}
	const double u = scale > kStrataEps ? 1.0 / scale : 1.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_wage_factor[s] = std::clamp(
			wage_target[s] * u / (1.0 / double(kIncomeStrata)) / wage_weight[s],
			0.02, 60.0);
	}
	// Capital/aluguel: participação âˆ renda^expoente (riqueza mais concentrada).
	double capital_weight[kIncomeStrata];
	for (int s = 0; s < kIncomeStrata; ++s) {
		capital_weight[s] = std::pow(std::max(income_share[s], 1e-6),
			kStrataWealthConcentration);
	}
	normalize(capital_weight, kIncomeStrata);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_capital_share[s] = capital_weight[s];
	}
	// Posse de moradia: do dado §19 por padrão (housing_city) para o quintil.
	// `ws_.housing` é vetor paralelo a `cities` (mesmo índice).
	const std::size_t city_index = static_cast<std::size_t>(
		&city - ws_.cities.data());
	const CityHousing* house = city_index < ws_.housing.size()
		? &ws_.housing[city_index] : nullptr;
	bool has_tenure = false;
	for (int tier = 0; tier < TIER_COUNT && !has_tenure && house != nullptr;
			++tier) {
		for (int kind = 0; kind < TENURE_COUNT; ++kind) {
			if (house->tenure[tier][kind] > kStrataEps) {
				has_tenure = true;
				break;
			}
		}
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		const int tier = kStrataTier[s];
		if (has_tenure) {
			for (int kind = 0; kind < TENURE_COUNT; ++kind) {
				pop.stratum_tenure[s][kind] =
					safe_nonneg(house->tenure[tier][kind]);
			}
			double sum = pop.stratum_tenure[s][0] + pop.stratum_tenure[s][1]
				+ pop.stratum_tenure[s][2];
			if (sum > kStrataEps) {
				for (int kind = 0; kind < TENURE_COUNT; ++kind) {
					pop.stratum_tenure[s][kind] = std::clamp(
						pop.stratum_tenure[s][kind] / sum, 0.0, 1.0);
				}
			}
		} else {
			// Sem dado urbano (cenário sintético): ausência explícita. A
			// cidade não cobra aluguel e o status publica 0.
			for (int kind = 0; kind < TENURE_COUNT; ++kind) {
				pop.stratum_tenure[s][kind] = 0.0;
			}
		}
		// A favela (§19) é o ÚLTIMO caso do padrão popular: só o quintil mais
		// pobre pode ter posse informal. Se o dado do padrão popular (que
		// também sustenta o Q2) traz informal, o Q2 é renormalizado para
		// própria/alugada.
		if (s > 0 && pop.stratum_tenure[s][TENURE_INFORMAL] > kStrataEps) {
			const double informal = pop.stratum_tenure[s][TENURE_INFORMAL];
			const double legal = 1.0 - informal;
			pop.stratum_tenure[s][TENURE_INFORMAL] = 0.0;
			if (legal > kStrataEps) {
				pop.stratum_tenure[s][TENURE_OWN] /= legal;
				pop.stratum_tenure[s][TENURE_RENT] /= legal;
			} else {
				pop.stratum_tenure[s][TENURE_RENT] = 1.0;
			}
		}
		pop.stratum_level[s] = 0;
		pop.stratum_debt[s] = Money{};
		pop.stratum_equity[s] = 0.0;
	}
	// Poupança existente (escalar da cidade) repartida pela renda: o dinheiro
	// já está no mundo, só passa a ter dono. B1: um `Money` dividido por
	// maior-resto — a soma dos quintis é exatamente a poupança semeada.
	const Money total_savings = std::max(Money{},
		pop.savings);
	std::vector<double> income_weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		income_weights[static_cast<std::size_t>(s)] = income_share[s];
	}
	const std::vector<Money> savings_parts =
		split_largest_remainder(total_savings, income_weights);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_savings[s] = savings_parts[static_cast<std::size_t>(s)];
		pop.stratum_wealth[s] = port_to_double(pop.stratum_savings[s]);
		pop.stratum_wage[s] = Money{};
		pop.stratum_capital[s] = 0.0;
		pop.stratum_rent[s] = 0.0;
		pop.stratum_transfer[s] = 0.0;
		pop.stratum_net_income[s] = 0.0;
		pop.stratum_rent_paid[s] = 0.0;
		pop.stratum_rent_bill[s] = 0.0;
		pop.stratum_mortgage_paid[s] = 0.0;
		pop.stratum_mortgage_bill[s] = 0.0;
		pop.stratum_food_spend[s] = 0.0;
		pop.stratum_need[s] = 0.0;
		pop.stratum_consumed[s] = 0.0;
	}
	pop.strata_ready = true;
	refresh_saving_rates(city);
	// R5a: com as coortes ligadas e a fonte de 8 faixas presente, semeia as
	// células agora (população e margens de estrato já existem).
	seed_cohorts(city);
	if (pop.cohorts_ready) {
		cohorts::project_age_bands(pop.cohorts, pop.age_band);
		pop.population = cohorts::people_total(pop.cohorts);
		sync_cohorts(pop);
	}
	// B7: semeia a informalidade (urbano + interior) a partir do dado nacional
	// (ou âncora de renda) e a referência de saúde. Idempotente (flag interna).
	seed_informality(city);
}

void SimCore::rescale_strata_population(Pop& pop) const {
	// Sem estrato semeado, a população de cada quintil é só 20% (leitura).
	double total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		total += safe_nonneg(pop.stratum_people[s]);
	}
	double next[kIncomeStrata];
	if (total <= kStrataEps) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			next[s] = safe_nonneg(pop.population) / double(kIncomeStrata);
		}
	} else {
		const double population = safe_nonneg(pop.population);
		for (int s = 0; s < kIncomeStrata; ++s) {
			next[s] = population * safe_nonneg(pop.stratum_people[s]) / total;
		}
	}
	// R5a: as células acompanham as margens de estrato (a idade preservada).
	// Mas `sync_people` NÃO é idempotente (é um ajuste proporcional às duas
	// margens): reaplicá-lo a margens que já fecham mudaria as células e o save
	// deixaria de fazer round-trip bit-exato. Com coortes prontas, só há
	// ressincronização quando as margens mudam de fato (mobilidade, migração ou
	// demografia); no load as margens gravadas são idempotentes e as células
	// ficam intactas. Sem coortes, a atribuição é exatamente a de antes.
	const bool cohorts = pop.cohorts_ready && pop.strata_ready;
	if (cohorts) {
		bool changed = false;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double previous = pop.stratum_people[s];
			if (std::fabs(next[s] - previous) >
					1e-12 * std::max(1.0, std::fabs(previous))) {
				changed = true;
				break;
			}
		}
		if (!changed) {
			return;
		}
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_people[s] = next[s];
	}
	if (cohorts) {
		sync_cohorts(pop);
	}
}

// ---------------------------------------------------------------------------
// Renda do dia por estrato
// ---------------------------------------------------------------------------
void SimCore::refresh_saving_rates(City& city) {
	Pop& pop = city.pop;
	// Ciclo de vida (B1): peso de cada faixa na taxa. Sem demografia, a
	// composição é derivada da idade ativa/aposentados paramétrica.
	double share[5] = {};
	if (pop.demography_ready) {
		double total = 0.0;
		for (int band = 0; band < 5; ++band) {
			share[band] = safe_nonneg(pop.age_band[band]);
			total += share[band];
		}
		if (total > kStrataEps) {
			for (int band = 0; band < 5; ++band) {
				share[band] /= total;
			}
		}
	} else {
		const double working = safe_nonneg(pop.working_age);
		const double olds = safe_nonneg(pop.retirees);
		const double total = std::max(working + olds, kStrataEps);
		share[1] = working * 0.20 / total;
		share[2] = working * 0.45 / total;
		share[3] = working * 0.35 / total;
		share[4] = olds / total;
	}
	double factor = 0.0;
	double weight = 0.0;
	for (int band = 0; band < 5; ++band) {
		pop.lifecycle_saving[band] = kStrataLifecycleSaving[band];
		factor += share[band] * kStrataLifecycleSaving[band];
		weight += share[band];
	}
	factor = weight > kStrataEps ? factor / weight : 1.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_saving_rate[s] = std::clamp(
			kStrataSavingRate[s] * factor, 0.0, 0.60);
	}
}

void SimCore::refresh_strata_taxes(City& city) {
	Pop& pop = city.pop;
	if (!pop.strata_ready) {
		pop.taxes = port_to_money((pop.wage_income + pop.capital_income
			+ port_to_double(pop.rent_income)) * kTaxRate);
		return;
	}
	rescale_strata_population(pop);
	refresh_saving_rates(city);
	compute_strata_market(pop, ws_.underemployment);
	// B7: o imposto incide SÓ sobre a parcela FORMAL do salário (o informal não
	// paga imposto de renda nem contribuição); capital e aluguel por inteiro.
	double taxes_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		taxes_total += (port_to_double(pop.stratum_wage[s])
				* (1.0 - pop.informal_labor_share[s])
			+ pop.stratum_capital[s] + pop.stratum_rent[s]) * kTaxRate;
	}
	pop.taxes = port_to_money(taxes_total);
}

void SimCore::refresh_strata_income(City& city) {
	Pop& pop = city.pop;
	if (!pop.strata_ready) {
		return;
	}
	rescale_strata_population(pop);
	refresh_saving_rates(city);
	// 1-2. Salário (com penalidade informal), capital e aluguel pelos donos.
	compute_strata_market(pop, ws_.underemployment);
	// 3. Transferências (devolução do imposto) e renda externa de subsistência.
	// A transferência é pro-rata ao imposto pago (orçamento equilibrado). A
	// renda externa mistura um piso igual (comida) com a renda de mercado (ver
	// kStrataExternalEqualShare) — as duas somam o total da cidade.
	const double transfers = std::max(0.0, pop.transfers);
	const double external = std::max(0.0,
		port_to_double(pop.external_income));
	double people_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		people_total += std::max(0.0, pop.stratum_people[s]);
	}
	double market_weight[kIncomeStrata] = {};
	double market_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		market_weight[s] = port_to_double(pop.stratum_wage[s])
			+ pop.stratum_capital[s] + pop.stratum_rent[s];
		market_total += market_weight[s];
	}
	double external_share[kIncomeStrata];
	double transfer_share_arr[kIncomeStrata] = {};
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double equal = people_total > kStrataEps
			? std::max(0.0, pop.stratum_people[s]) / people_total
			: 1.0 / double(kIncomeStrata);
		const double market = market_total > kStrataEps
			? market_weight[s] / market_total : equal;
		external_share[s] = kStrataExternalEqualShare * equal
			+ (1.0 - kStrataExternalEqualShare) * market;
		// Transferência = devolução do imposto arrecadado (orçamento
		// equilibrado), na proporção do imposto pago. Aposentadoria/assistência
		// por idade fica para a fase que cruzar idade × estrato (limite da B2).
		transfer_share_arr[s] = market_total > kStrataEps
			? market_weight[s] / market_total : equal;
	}
	// B1 (vazamento residual): a transferência e' `Money` rateado por
	// maior-resto (soma exata por estrato); antes cada estrato recebia a
	// fracao de tick em `double`.
	{
		const std::vector<Money> transfer_parts = split_largest_remainder(
			port_to_money(transfers), std::vector<double>(
				transfer_share_arr, transfer_share_arr + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			pop.stratum_transfer[s] =
				port_to_double(transfer_parts[static_cast<std::size_t>(s)]);
		}
	}
	// Imposto, renda disponível e gasto em serviços. B7: imposto só sobre a
	// parcela FORMAL do salário; a soma dos estratos é o total da cidade
	// (`pop.taxes` já foi calculado por refresh_strata_taxes; aqui só se usa o
	// mesmo imposto por estrato para a renda líquida e o gasto em serviços).
	// R3d (§2.7): com a flag `services_grant`, o grant do dia passa pelos tetos
	// em série. O corte é PROGRESSIVO - os 2 quintis inferiores (piso do R1a)
	// recebem primeiro; o excedente do piso, quando o teto prende, é pago pelo
	// Tesouro no fecho serial de `phase_income`. Só os 3 quintis superiores
	// perdem renda; o realizado e o piso pendente voltam em `grant_paid_city_`
	// / `grant_floor_pending_city_` (o ghost debita exatamente o realizado).
	double grant_share_value[kIncomeStrata] = {};
	double grant_paid_value[kIncomeStrata] = {};
	for (int s = 0; s < kIncomeStrata; ++s) {
		grant_share_value[s] = external * external_share[s];
		grant_paid_value[s] = grant_share_value[s];
	}
	const std::ptrdiff_t city_offset =
		static_cast<std::ptrdiff_t>(&city - ws_.cities.data());
	const bool grant_capped = ws_.external_rework.services_grant
		&& city_offset >= 0
		&& static_cast<std::size_t>(city_offset) < ws_.cities.size()
		&& grant_budget_city_.size() == ws_.cities.size()
		&& grant_paid_city_.size() == ws_.cities.size()
		&& grant_floor_pending_city_.size() == ws_.cities.size();
	if (grant_capped) {
		const std::size_t ci = static_cast<std::size_t>(city_offset);
		const double budget = std::min(external, grant_budget_city_[ci]);
		double floor_sum = 0.0;
		for (int s = 0; s < 2 && s < kIncomeStrata; ++s) {
			floor_sum += grant_share_value[s];
		}
		const double top_sum = std::max(0.0, external - floor_sum);
		const double floor_paid = std::min(floor_sum, budget);
		const double top_paid =
			std::min(top_sum, std::max(0.0, budget - floor_paid));
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (s < 2) {
				grant_paid_value[s] = floor_sum > 1e-12
					? floor_paid * grant_share_value[s] / floor_sum : 0.0;
			} else {
				grant_paid_value[s] = top_sum > 1e-12
					? top_paid * grant_share_value[s] / top_sum : 0.0;
			}
		}
		grant_paid_city_[ci] = floor_paid + top_paid;
		grant_floor_pending_city_[ci] = ws_.external_rework.grant_sunset
			? 0.0 : std::max(0.0, floor_sum - floor_paid);
		// B1 (vazamento residual): o realizado por estrato e' o MESMO `Money`
		// que o fantasma debita (`grant_paid_city_`), rateado por maior-resto
		// sobre a fatia de cada um — a soma por estrato fecha exata.
		const Money grant_money = port_to_money(grant_paid_city_[ci]);
		const std::vector<Money> grant_parts = split_largest_remainder(
			grant_money, std::vector<double>(
				grant_paid_value, grant_paid_value + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			grant_paid_value[s] =
				port_to_double(grant_parts[static_cast<std::size_t>(s)]);
		}
		grant_paid_city_[ci] = port_to_double(grant_money);
	} else {
		// B1 (vazamento residual): sem teto, a renda externa por estrato e'
		// o `Money` da cidade rateado pela chave (soma exata).
		const Money external_money = port_to_money(external);
		const std::vector<Money> external_parts = split_largest_remainder(
			external_money, std::vector<double>(
				external_share, external_share + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			grant_paid_value[s] =
				port_to_double(external_parts[static_cast<std::size_t>(s)]);
		}
	}
	double service_weight[kIncomeStrata] = {};
	double taxes_total = 0.0;
	double tax_weight[kIncomeStrata] = {};
	double taxable_arr[kIncomeStrata] = {};
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double wage_money = port_to_double(pop.stratum_wage[s]);
		const double taxable = wage_money + pop.stratum_capital[s]
			+ pop.stratum_rent[s];
		taxable_arr[s] = taxable;
		const double tax_s = (wage_money
				* (1.0 - pop.informal_labor_share[s])
			+ pop.stratum_capital[s] + pop.stratum_rent[s]) * kTaxRate;
		tax_weight[s] = std::max(0.0, tax_s);
		taxes_total += tax_s;
	}
	pop.taxes = port_to_money(taxes_total);
	// B1 (vazamento residual): o imposto debitado dos quintis soma EXATAMENTE
	// o `Money` arrecadado (`pop.taxes`), rateado por maior-resto sobre a
	// carga de cada estrato. Antes cada `tax_s` era um `double` e a soma
	// diferia do credito do Tesouro em ate meio tick por cidade.
	const std::vector<Money> tax_parts = split_largest_remainder(
		pop.taxes, std::vector<double>(tax_weight, tax_weight + kIncomeStrata));
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double tax_s = port_to_double(tax_parts[static_cast<std::size_t>(s)]);
		const double stratum_external = grant_paid_value[s];
		pop.stratum_net_income[s] = std::max(0.0,
			taxable_arr[s] + stratum_external + pop.stratum_transfer[s]
				- tax_s);
		service_weight[s] = std::max(0.0,
			taxable_arr[s] + pop.stratum_transfer[s] - tax_s);
	}
	// B1 (vazamento residual): o gasto em servicos debitado dos quintis e' o
	// MESMO `Money` que o setor recebe (`pop.service_spend`), rateado por
	// maior-resto — antes cada estrato levava a fracao de tick em `double`.
	{
		const std::vector<Money> service_parts = split_largest_remainder(
			std::max(Money{}, pop.service_spend), std::vector<double>(
				service_weight, service_weight + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			pop.stratum_service_spend[s] =
				port_to_double(service_parts[static_cast<std::size_t>(s)]);
		}
	}
}

// ---------------------------------------------------------------------------
// Dinheiro das famílias depois da fase de renda
// ---------------------------------------------------------------------------
// As fases seguintes (aluguel, importação, serviços) debitam/creditam o
// escalar `pop.savings`. Para a soma dos quintis nunca divergir do escalar, o
// débito é rateado pela poupança de cada estrato (quem tem mais, paga mais) e
// o crédito, pela mesma chave. Sem estrato semeado, só o escalar se move.
// ---------------------------------------------------------------------------
// Gini dos quintis
// ---------------------------------------------------------------------------
double SimCore::strata_gini(const Pop& pop) const {
	// Gini da renda média por quintil (20% de população cada): soma das
	// diferenças pareadas sobre 2·n²·média. É MEDIDO das rendas efetivamente
	// pagas — não é âncora de nada.
	double mean[kIncomeStrata] = {};
	double total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double people = std::max(pop.stratum_people[s], 0.0);
		mean[s] = people > kStrataEps
			? std::max(0.0, pop.stratum_net_income[s]) / people : 0.0;
		total += mean[s];
	}
	const double average = total / double(kIncomeStrata);
	if (average <= kStrataEps) {
		return 0.0;
	}
	double sum = 0.0;
	for (int a = 0; a < kIncomeStrata; ++a) {
		for (int b = 0; b < kIncomeStrata; ++b) {
			sum += std::fabs(mean[a] - mean[b]);
		}
	}
	return std::clamp(sum / (2.0 * double(kIncomeStrata)
		* double(kIncomeStrata) * average), 0.0, 1.0);
}

Money SimCore::charge_households(Pop& pop, Money want) const {
	// B2/B1: a porta das familias. O pedido ja' chega em ticks; o debito e'
	// limitado ao que as familias realmente tem (`port_to_money_bounded`: o
	// caixa nunca fica negativo) e a funcao devolve o EFETIVO - quem chama
	// credita esse MESMO `Money` na contraparte, sem segunda quantizacao.
	const double payable = household_payable(pop);
	const Money effective = port_to_money_bounded(
		port_to_double(want), payable);
	if (effective.ticks <= 0) {
		return Money{};
	}
	// O escalar e a soma dos quintis andam juntos: so' sai o que a poupanca
	// das familias realmente tem. O debito por quintil e' o rateio por
	// maior-resto do MESMO `effective` (soma exata por construcao).
	pop.savings = pop.savings - effective;
	if (!pop.strata_ready) {
		return effective;
	}
	const Money total_money = household_savings_sum(pop);
	if (total_money.ticks <= 0) {
		return effective;
	}
	std::vector<double> weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		weights[static_cast<std::size_t>(s)] =
			port_to_double(std::max(Money{}, pop.stratum_savings[s]));
	}
	const std::vector<Money> parts = split_largest_remainder(effective, weights);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_savings[s] = std::max(Money{},
			pop.stratum_savings[s] - parts[static_cast<std::size_t>(s)]);
	}
	return effective;
}

double SimCore::household_payable(const Pop& pop) const {
	// Espelha exatamente a base de `charge_households`: soma dos quintis
	// quando `strata_ready` e o total nao e nulo; senao o escalar. B1: a soma
	// dos quintis e' exata em ticks; a leitura para a porta e' UMA.
	if (!pop.strata_ready) {
		return std::max(Money{}, pop.savings).to_units_double();
	}
	const Money total = household_savings_sum(pop);
	if (total.ticks <= 0) {
		return std::max(Money{}, pop.savings).to_units_double();
	}
	return total.to_units_double();
}

void SimCore::credit_households(Pop& pop, Money amount) const {
	if (amount.ticks <= 0) {
		return;
	}
	pop.savings += amount;
	if (!pop.strata_ready) {
		return;
	}
	const Money total_money = household_savings_sum(pop);
	if (total_money.ticks <= 0) {
		// Sem quintis utilizaveis o credito fica so' no escalar-base; nao
		// recompomos o escalar pela soma (o fixture/mundo pode nao ter
		// quintis, e recompensa-lo destruiria o caixa).
		pop.stratum_savings[0] += amount;
		return;
	}
	std::vector<double> weights(kIncomeStrata, 0.0);
	for (int s = 0; s < kIncomeStrata; ++s) {
		weights[static_cast<std::size_t>(s)] =
			port_to_double(std::max(Money{}, pop.stratum_savings[s]));
	}
	const std::vector<Money> parts = split_largest_remainder(amount, weights);
	for (int s = 0; s < kIncomeStrata; ++s) {
		pop.stratum_savings[s] += parts[static_cast<std::size_t>(s)];
	}
}

// ---------------------------------------------------------------------------
// Mobilidade mensal (A6) e patrimônio
// ---------------------------------------------------------------------------
void SimCore::phase_strata() {
	// Cadência mensal escalonada por índice de cidade (A6), laço SERIAL pela
	// mesma razão da demografia: ordem fixa = determinismo.
	const int month_period = ws_.cadence.monthly_period;
	for (std::size_t city_index = 0; city_index < ws_.cities.size();
			++city_index) {
		City& city = ws_.cities[city_index];
		Pop& pop = city.pop;
		if (pop.strata_ready) {
			rescale_strata_population(pop);
			if (cadence_due(ws_.day, city_index, month_period)) {
				// Renda per capita relativa: quem está acima da média da
				// cidade tem chance pequena de subir; abaixo, de descer.
				// Fluxo pequeno e determinístico (sem sorteio).
				double income_per_capita[kIncomeStrata] = {};
				double income_total = 0.0;
				double people_total = 0.0;
				for (int s = 0; s < kIncomeStrata; ++s) {
					const double people = std::max(0.0, pop.stratum_people[s]);
					people_total += people;
					income_total += std::max(0.0, pop.stratum_net_income[s]);
				}
				const double mean = people_total > kStrataEps
					? income_total / people_total : 0.0;
				if (mean > kStrataEps) {
					for (int s = 0; s < kIncomeStrata; ++s) {
						income_per_capita[s] = std::max(0.0,
							pop.stratum_net_income[s])
							/ std::max(pop.stratum_people[s], kStrataEps);
					}
					// De baixo para cima e de cima para baixo numa passada:
					// cada par adjacente move no máximo `rate` do estrato.
					double next_people[kIncomeStrata];
					Money next_savings[kIncomeStrata];
					for (int s = 0; s < kIncomeStrata; ++s) {
						next_people[s] = pop.stratum_people[s];
						next_savings[s] = pop.stratum_savings[s];
					}
					for (int s = 0; s + 1 < kIncomeStrata; ++s) {
						const double pull = std::clamp(
							income_per_capita[s] / mean - 1.0, -1.0, 1.0);
						if (std::fabs(pull) < 1e-6) {
							continue;
						}
						const double rate = kStrataMobilityRate * std::fabs(pull);
						const double movers = std::min(
							pop.stratum_people[s], pop.stratum_people[s] * rate);
						if (movers <= kStrataEps) {
							continue;
						}
						const double share = movers
							/ std::max(pop.stratum_people[s], kStrataEps);
						// B1: a fracao de tick fica com o estrato de origem;
						// o MESMO `Money` sai de um e entra no outro.
						const Money savings = port_to_money_bounded(
							port_to_double(pop.stratum_savings[s]) * share,
							port_to_double(pop.stratum_savings[s]));
						const int target = pull > 0.0 ? s + 1 : s - 1;
						if (target < 0 || target >= kIncomeStrata) {
							continue;
						}
						next_people[s] -= movers;
						next_savings[s] -= savings;
						next_people[target] += movers;
						next_savings[target] += savings;
					}
					for (int s = 0; s < kIncomeStrata; ++s) {
						pop.stratum_people[s] = std::max(0.0, next_people[s]);
						pop.stratum_savings[s] = std::max(Money{},
							next_savings[s]);
					}
					// R5a: a mobilidade move PESSOAS; as células (8 faixas)
					// acompanham as novas margens preservando a idade.
					sync_cohorts(pop);
				}
			}
		}
		if (cadence_due(ws_.day, city_index, month_period)) {
			// R6c: passo MENSAL da informalidade endogena (rampa -> curva),
			// antes da formalizacao. Ordem declarada e testada.
			if (ws_.informality_endogenous && city.pop.informal_endogenous_ready
					&& city.pop.informal_last_month != ws_.day) {
				advance_informality(city);
				city.pop.informal_last_month = ws_.day;
			}
			update_strata_wealth(city);
			// B7: formalização mensal do trabalho informal (urbano + interior,
			// cadência A6 — mesmo dia do fechamento de estratos).
			formalize_informality(city);
		}
	}
}

void SimCore::update_strata_wealth(City& city) {
	Pop& pop = city.pop;
	if (!pop.strata_ready) {
		return;
	}
	// Tamanho do domicílio: a fonte define `households` = população ÷ tamanho,
	// então a razão devolve o tamanho sem inventar número. Sem dado: 1 pessoa.
	const std::size_t city_index = static_cast<std::size_t>(
		&city - ws_.cities.data());
	const CityHousing* house = city_index < ws_.housing.size()
		? &ws_.housing[city_index] : nullptr;
	const double population = std::max(pop.population, kStrataEps);
	const double household_size = house != nullptr
		&& house->households > kStrataEps
		? std::clamp(population / house->households, 1.0, 8.0) : 1.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		const int tier = kStrataTier[s];
		const double own_units = std::max(0.0, pop.stratum_people[s])
			* std::clamp(pop.stratum_tenure[s][TENURE_OWN], 0.0, 1.0)
			/ household_size;
		const double home_value = house != nullptr ? own_units
			* std::max(0.0, house->price[tier]) : 0.0;
		pop.stratum_wealth[s] = port_to_double(std::max(Money{},
			pop.stratum_savings[s]))
			+ home_value + std::max(0.0, pop.stratum_equity[s]);
	}
}

} // namespace ogs


