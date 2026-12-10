// Módulo de domínio: trabalho — demissões de plantas, classes de renda, salários
// e perfil de trabalho (F6.2: split de labor.cpp em labor_day.cpp + wages.cpp).
// SimCore: record_plant_layoffs, refresh_income_classes, update_wages, apply_labor_profile.
#include "../../sim_core.h"

#include "../../bank.h"
#include "../../cohorts.h"
#include "../../education.h"
#include "../../employment.h"
#include "../../investment_endogenous.h"
#include "../../monetary.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "../../services_demand.h"
#include "../../underemployment.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ogs {
void SimCore::record_plant_layoffs(City& city, const Building& building) {
	if (!ws_.people_rework.employment) {
		return;
	}
	Pop& pop = city.pop;
	if (!pop.cohorts_ready
			|| pop.cohorts.size() != static_cast<std::size_t>(kCohortCells)) {
		return;
	}
	const double workers = std::max(0.0, building.workers);
	if (workers <= 1e-12) {
		// A ordem importa: `phase_crisis` roda DEPOIS de `phase_labor`, então
		// `building.workers` é o emprego do dia. Se algum dia a ordem mudar, o
		// teste de unidade (`workers > 0` na captura) reprova em vez de demitir
		// zero em silêncio.
		return;
	}
	double mix_total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		mix_total += std::max(0.0, building.education_mix[level]);
	}
	if (mix_total <= 1e-12) {
		return;
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.pending_layoffs[level] += workers
			* std::max(0.0, building.education_mix[level]) / mix_total;
	}
}
void SimCore::refresh_income_classes(City& city) const {
	Pop& pop = city.pop;
	const double population = std::max(0.0, city.simulation_population);
	// B2/F7 (correção): a classe de consumo PUBLICADA (basic/life/luxury) é o
	// contrato legado que serviços (split da demanda das famílias) e a IA de
	// investimento consomem. Ela NÃO pode ser derivada do `stratum_level` do
	// dia: o nível é o teto que o quintil conseguiu pagar HOJE (flutua com o
	// caixa do dia e pode zerar num mundo de renda realizada baixa), e a
	// primeira versão da B2 publicava 100% basic (serviços liam a classe
	// zerada pelo `phase_reset`). A leitura segue a âncora do F7 — índice de
	// renda real da cidade (`external_income_index`, dado de PIB PPP) e Gini
	// declarado —, enquanto o CONSUMO, a poupança e o patrimônio continuam
	// por QUINTIL (B2). O Gini que o status publica como medido
	// (`strata_gini`) continua sendo o dos estratos.
	const double gini = std::clamp(city.income_gini, 0.0, 1.0);
	double basic_cost = 0.0;
	if (population > 1e-9) {
		basic_cost = level_basket_cost(city, 0) / population;
	}
	// Sem Gini declarado (cidade sintética/save antigo) ou sem preço de cesta
	// (mundo sem needs.json): espelha os estratos de escolaridade. É o
	// comportamento anterior, preservado fora do cenário real.
	if (gini <= 0.0 || basic_cost <= 1e-12) {
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.class_population[level] = std::max(0.0, pop.stratum_population[level]);
			pop.class_income_level[level] = pop.stratum_income_level[level];
		}
		return;
	}
	// Log-normal: sigma do Gini (2Φ(σ/√2)-1 = G) e média ancorada no PIB PPP
	// per capita real, em cestas básicas (média mundial = kIncomeAnchorWorldMean).
	double sigma = std::sqrt(2.0) * normal_quantile(0.5 * (1.0 + gini));
	sigma = std::clamp(sigma, 0.15, 1.50);
	const double index = std::clamp(city.external_income_index, 0.01, 8.0);
	const double mean_units = kIncomeAnchorWorldMean * index;
	const double mu = std::log(mean_units) - 0.5 * sigma * sigma;
	// Limiares de classe em cestas básicas: pobreza = 1×; luxo = 7×.
	const double basic_share = std::clamp(
		normal_cdf((0.0 - mu) / sigma), 0.0, 1.0);
	const double luxury_share = std::clamp(
		1.0 - normal_cdf((std::log(kIncomeLuxuryMultiple) - mu) / sigma),
		0.0, 1.0);
	const double life_share = std::max(
		0.0, 1.0 - basic_share - luxury_share);
	pop.class_population[0] = population * basic_share;
	pop.class_population[1] = population * life_share;
	pop.class_population[2] = population * luxury_share;
	// basic compra só o nível 0; life, 0-1; luxury, todos (caps em 1-based).
	pop.class_income_level[0] = 1;
	pop.class_income_level[1] = 2;
	pop.class_income_level[2] = kMaxNeedsLevels;
}

// ------------------------------------------------------------------
// F7 — salários ao fechamento do dia.
// ------------------------------------------------------------------

void SimCore::update_wages(City& city, double building_margin) {
	Pop& pop = city.pop;
	const auto minimum = ws_.minimum_wages.find(city.nation);
	double floor = minimum != ws_.minimum_wages.end()
		? std::max(0.0, minimum->second) : 0.0;
	const double margin = std::clamp(building_margin, -0.25, 0.25);
	// 1. Parcela do trabalho no valor adicionado do dia. `city.gdp` é o valor
	// adicionado das construções (receita − insumos) + a receita de serviços,
	// já calculado nesta fase. A faixa 50–65% acompanha a renda real do país
	// (países ricos têm setor de serviços maior e participação do trabalho
	// maior); não é um multiplicador de preço.
	const double t = std::clamp(
		std::clamp(city.external_income_index, 0.0, 8.0) / kLaborIncomeSaturation,
		0.0, 1.0);
	const double labor_share = kLaborShareLow
		+ (kLaborShareHigh - kLaborShareLow) * t;
	double filled_total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		filled_total += std::max(0.0, pop.filled_by_slot[level]);
	}
	// F7 calibração — PISO DE SUBSISTÊNCIA. Com a TFP como FATOR COMPLETO
	// (nível do país, não prêmio), um país de PIB PPP per capita 0,37 teria
	// alvo salarial abaixo da cesta alimentar. O piso garante que um emprego
	// pague a comida de um trabalhador e seus dependentes (população ÷ vagas
	// preenchidas) pelo alimento mais barato por caloria. Não cria dinheiro: o
	// pagamento continua limitado ao caixa da firma (pay_scale).
	if (filled_total > 1e-9 && city.simulation_population > 0.0) {
		double cheapest_food = 0.0;
		for (int slot = 0;
				slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (factor <= 0.0) {
				continue;
			}
			const double per_calorie = city.markets[product].price / factor;
			if (per_calorie > 0.0
					&& (cheapest_food <= 0.0 || per_calorie < cheapest_food)) {
				cheapest_food = per_calorie;
			}
		}
		if (cheapest_food > 0.0) {
			floor = std::max(floor,
				cheapest_food * kNeedPerCapita
					* city.simulation_population / filled_total);
		}
	}
	const double productivity = effective_productivity(city);
	const double value_added = std::max(0.0, city.gdp) * productivity;
	// R5d / R5-D11: o piso de subsistência deixa de achatar os três níveis.
	// `floor_lvl = floor_base x ratio[level] / ratio[0]` usa a MESMA razão que
	// o modelo já calcula no dia; `floor_lvl <= 100` é garantido na expressão
	// (o clamp nunca recebe lo > hi). OFF mantém o piso escalar bit a bit.
	// R5e: com a escolaridade ON o piso por nivel do R5d tambem vale. Sem
	// ele o premio consecutivo nao existe em pais pobre e a escola nao abre
	// (A8/N3); o mecanismo de salario e' o mesmo, so' passa a valer.
	// R5e-QA (DIAGNOSTICO): `education_floor_off` desliga SO' o escalonamento
	// por nivel (o piso base/subsistencia continua) para isolar o piso herdado
	// do R5d do efeito da escolaridade. Default false = regra de hoje.
	const bool employment_floor = (ws_.people_rework.employment
		|| ws_.people_rework.education)
		&& !ws_.people_rework.education_floor_off;
	const auto floor_for_level = [&](int level, const double* ratio) {
		if (!employment_floor) {
			return floor;
		}
		const double base_ratio = ratio != nullptr
			? std::max(ratio[0], 1e-9) : kLaborWageRatio[0];
		const double level_ratio = ratio != nullptr
			? ratio[level] : kLaborWageRatio[level];
		return floor * level_ratio / base_ratio;
	};
	// TFP nacional (`derived:gdp_ppp`): o valor adicionado POR TRABALHADOR
	// usado na âncora é o do país relativo à média mundial. O pagamento
	// continua limitado ao caixa da firma (pay_scale), então a TFP muda a
	// divisão salário/lucro — não a quantidade de dinheiro em circulação.
	if (filled_total <= 1e-9 || value_added <= 1e-9) {
		// Sem emprego ou sem valor adicionado no dia: não há âncora nova. Os
		// salários ficam onde estavam (o piso continua valendo).
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.wage_by_level[level] = std::max(
				floor_for_level(level, nullptr), pop.wage_by_level[level]);
		}
		return;
	}
	const double wage_bill_target = labor_share * value_added;
	const double average_target = wage_bill_target / filled_total;
	// 2. Prêmio RELATIVO por nível: razão fixa pequena × aperto do mercado do
	// nível (escassez sobe, sobra derruba) × margem das firmas. A normalização
	// por Σ(vagas × razão) mantém a folha total = parcela × VA: o aperto muda a
	// distribuição entre os níveis, não o tamanho da folha.
	double ratio[kEducationLevels];
	double ratio_weighted = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		const double supply = std::max(pop.labor_force_by_level[level], 1e-9);
		const double demand = std::max(0.0, pop.vacancies_by_level[level]);
		const double unfilled = std::max(0.0, pop.unfilled_by_level[level]);
		const double jobless = std::max(0.0, pop.unemployed_by_level[level]);
		const double scale = std::max(std::max(demand, supply), 1e-9);
		const double tightness = std::clamp(
			(unfilled - jobless) / scale, -1.0, 1.0);
		double margin_factor = 1.0;
		if (margin > 0.0 && tightness > 0.0) {
			margin_factor = 1.0 + kLaborWageMarginGain * margin;
		} else if (margin < 0.0) {
			margin_factor = std::clamp(
				1.0 + kLaborWageMarginGain * margin, 0.85, 1.0);
		}
		ratio[level] = kLaborWageRatio[level]
			* (1.0 + kLaborWageTightnessGain * tightness) * margin_factor;
		ratio[level] = std::max(ratio[level], 0.10);
		ratio_weighted += pop.filled_by_slot[level] * ratio[level];
	}
	if (ratio_weighted <= 1e-12) {
		return;
	}
	// 3. Alvo por nível e passo diário limitado pela rigidez. O primeiro ajuste
	// de uma cidade sem histórico (âncora inicial = palpite de criação do
	// mundo) entra direto: não é um salário observado que precise de inércia.
	const bool anchored = pop.wage_anchored;
	for (int level = 0; level < kEducationLevels; ++level) {
		// Σ(vagas × salário) = parcela × VA: o salário do nível é o salário
		// médio e a razão normalizada redistribui a folha entre os níveis.
		const double floor_lvl = floor_for_level(level, ratio);
		const double target = std::max(floor_lvl,
			average_target * filled_total * ratio[level] / ratio_weighted);
		const double current = pop.wage_by_level[level];
		double next = target;
		if (anchored) {
			const double step = std::max(current, target) * ws_.wage_rigidity;
			next = current + std::clamp(target - current, -step, step);
		}
		pop.wage_by_level[level] = std::clamp(next, floor_lvl,
			std::max(floor_lvl, 100.0));
	}
	pop.wage_anchored = true;
}
void SimCore::apply_labor_profile(City& city) {
	Pop& pop = city.pop;
	// B1: semeia/reaplica as coortes etárias ANTES de ler a população. Com dado
	// nacional, idade ativa, aposentados, crianças e reserva recrutável vêm da
	// demografia; sem dado, o perfil paramétrico abaixo segue valendo.
	apply_demography(city);
	const double population = std::max(0.0, city.simulation_population);
	pop.population = population;
	const double t = std::clamp(
		std::clamp(city.external_income_index, 0.0, 8.0) / kLaborIncomeSaturation,
		0.0, 1.0);
	if (!pop.demography_ready) {
		pop.children = 0.0;
		pop.working_age = population * (kLaborWorkingAgeLow
			+ (kLaborWorkingAgeHigh - kLaborWorkingAgeLow) * t);
		pop.retirees = population * (kLaborRetireeLow
			+ (kLaborRetireeHigh - kLaborRetireeLow) * t);
		pop.recruit_reserve = pop.working_age * kLaborRecruitShare;
	}
	// R5e: com a escolaridade real semeada, `education[3]` e' DERIVADA das
	// celulas e `studying` e' a coorte em formacao do estado (nao se re-semeia
	// o perfil parametrico por cima). OFF/no_data mantem o perfil de hoje
	// bit a bit.
	const bool education_active = education_on(pop);
	if (!education_active) {
		const double basic = kLaborBasicEduLow
			+ (kLaborBasicEduHigh - kLaborBasicEduLow) * t;
		double higher = kLaborHigherEduLow
			+ (kLaborHigherEduHigh - kLaborHigherEduLow) * t;
		higher = std::min(higher, std::max(0.0, 1.0 - basic - 0.02));
		const double intermediate = std::max(0.0, 1.0 - basic - higher);
		pop.education[0] = pop.working_age * basic;
		pop.education[1] = pop.working_age * intermediate;
		pop.education[2] = pop.working_age * higher;
		const double student_share = kLaborStudentShareLow
			+ (kLaborStudentShareHigh - kLaborStudentShareLow) * t;
		const double students = pop.working_age * student_share;
		pop.studying[0] = students * 0.60;
		pop.studying[1] = students * 0.40;
	} else {
		refresh_education(pop);
	}
	const double country_participation = kLaborParticipationLow
		+ (kLaborParticipationHigh - kLaborParticipationLow) * t;
	const double scale = country_participation / kLaborParticipationByLevel[0];
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.participation[level] = std::clamp(
			kLaborParticipationByLevel[level] * scale, 0.35, 0.92);
	}
	pop.students = pop.children + pop.studying[0] + pop.studying[1];
	const double factor = labor_income_factor(city.external_income_index);
	const auto minimum = ws_.minimum_wages.find(city.nation);
	const double floor = minimum != ws_.minimum_wages.end()
		? std::max(0.0, minimum->second) : 0.0;
	pop.labor_force = 0.0;
	// R5e-QA (DIAGNOSTICO): mesmo interruptor do `update_wages`; aqui ele
	// decide o salario do dia 0 (a escola abre ou nao).
	const bool employment_floor = (ws_.people_rework.employment
		|| ws_.people_rework.education)
		&& !ws_.people_rework.education_floor_off && pop.cohorts_ready;
	for (int level = 0; level < kEducationLevels; ++level) {
		const double studying = level < kEducationLevels - 1
			? pop.studying[level] : 0.0;
		pop.labor_force_by_level[level] = std::max(0.0,
			pop.education[level] * pop.participation[level] - studying);
		pop.employed_by_level[level] = 0.0;
		pop.unemployed_by_level[level] = pop.labor_force_by_level[level];
		pop.vacancies_by_level[level] = 0.0;
		pop.unfilled_by_level[level] = 0.0;
		pop.wage_income_by_level[level] = 0.0;
		// R5d: o piso por nível vale desde a semeadura (o gate "a escola abre"
		// do dia 0 depende do prêmio consecutivo existir no primeiro salário).
		const double floor_level = employment_floor
			? floor * kLaborWageRatio[level] / kLaborWageRatio[0] : floor;
		pop.wage_by_level[level] = std::max(floor_level,
			kLaborWageInitial * kLaborWageRatio[level] * factor);
		pop.labor_force += pop.labor_force_by_level[level];
	}
	pop.wage_anchored = false;
	pop.employed = 0.0;
	pop.unemployed = pop.labor_force;
	pop.dependents = std::max(0.0, population - pop.labor_force);
	pop.wage_income = 0.0;
	// A renda básica é sempre permitida; life/luxury dependem da renda real
	// (income_level calculado no fim da fase de renda).
	pop.income_level = 1;
	if (pop.level_spend.size() != ws_.needs_levels.size()) {
		pop.level_spend.assign(ws_.needs_levels.size(), 0.0);
	}
	refresh_strata(pop);
	refresh_income_classes(city);
	// B2: semeia os quintis sem dado de nação (proxy do Gini declarado ou
	// quintis iguais). `set_city_strata` (dado observado) re-semeia depois.
	if (!pop.strata_ready) {
		seed_strata(city, nullptr);
		// R5e: a semente das coortes derivou `education[3]` das celulas
		// DEPOIS do `refresh_strata` acima; recompila os espelhos para o dia 0
		// ja' sair coerente com o dado. OFF nao paga este caminho.
		if (education_on(pop)) {
			refresh_strata(pop);
			refresh_income_classes(city);
		}
	}
}
} // namespace ogs
