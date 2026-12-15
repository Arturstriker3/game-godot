#include "status_nation.h"

#include "economy_sim.h"
#include "sim/bank.h"
#include "sim/cohorts.h"
#include "sim/employment.h"
#include "sim/housing.h"
#include "sim/people_metrics.h"
#include "sim/treasury.h"

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace godot {

using namespace ogs;

Dictionary EconomySim::nation_labor_state_to_dict() const {
	// R5a: retrato semanal de trabalho das nações como estado de STATUS. Só o
	// `get_status()` o publica; a simulação não o lê. Vai no documento para um
	// save→load no mesmo dia publicar o mesmo retrato do caminho direto.
	Dictionary block;
	block["day"] = labor_snapshot_day_;
	Array nations;
	for (const NationLaborSnapshot& snap : labor_snapshot_) {
		Dictionary row;
		row["tag"] = String(snap.tag.c_str());
		row["working_age"] = snap.working_age;
		row["labor_force"] = snap.labor_force;
		row["employed"] = snap.employed;
		row["unemployed"] = snap.unemployed;
		row["students"] = snap.students;
		row["recruit_reserve"] = snap.recruit_reserve;
		row["income_population"] = snap.income_population;
		row["productivity_weighted"] = snap.productivity_weighted;
		row["minimum_wage"] = snap.minimum_wage;
		row["wage_rigidity"] = snap.wage_rigidity;
		Array education;
		Array labor_force_by_level;
		Array employed_by_level;
		Array unemployed_by_level;
		Array vacancies_by_level;
		Array wage_weighted;
		Array wage_weight;
		Array income_share;
		for (int level = 0; level < kEducationLevels; ++level) {
			education.append(snap.education[level]);
			labor_force_by_level.append(snap.labor_force_by_level[level]);
			employed_by_level.append(snap.employed_by_level[level]);
			unemployed_by_level.append(snap.unemployed_by_level[level]);
			vacancies_by_level.append(snap.vacancies_by_level[level]);
			wage_weighted.append(snap.wage_weighted[level]);
			wage_weight.append(snap.wage_weight[level]);
		}
		for (int level = 0; level < kIncomeLevels; ++level) {
			income_share.append(snap.income_share[level]);
		}
		row["education"] = education;
		row["labor_force_by_level"] = labor_force_by_level;
		row["employed_by_level"] = employed_by_level;
		row["unemployed_by_level"] = unemployed_by_level;
		row["vacancies_by_level"] = vacancies_by_level;
		row["wage_weighted"] = wage_weighted;
		row["wage_weight"] = wage_weight;
		row["income_share"] = income_share;
		nations.append(row);
	}
	block["nations"] = nations;
	return block;
}

void EconomySim::nation_labor_state_from_dict(const Dictionary& data) {
	labor_snapshot_.clear();
	labor_snapshot_day_ = -1;
	if (data.is_empty()) {
		return;
	}
	const Array nations = data.get("nations", Array());
	for (int i = 0; i < nations.size(); ++i) {
		if (nations[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary row = nations[i];
		NationLaborSnapshot snap;
		snap.tag = std::string(
			String(row.get("tag", "")).utf8().get_data());
		snap.working_age = double(row.get("working_age", 0.0));
		snap.labor_force = double(row.get("labor_force", 0.0));
		snap.employed = double(row.get("employed", 0.0));
		snap.unemployed = double(row.get("unemployed", 0.0));
		snap.students = double(row.get("students", 0.0));
		snap.recruit_reserve = double(row.get("recruit_reserve", 0.0));
		snap.income_population = double(row.get("income_population", 0.0));
		snap.productivity_weighted =
			double(row.get("productivity_weighted", 0.0));
		snap.minimum_wage = double(row.get("minimum_wage", 0.0));
		snap.wage_rigidity = double(row.get("wage_rigidity", 0.0));
		const auto read_values = [&row](const char* key, double* out,
				int count) {
			const Array values = row.get(key, Array());
			for (int level = 0; level < count && level < values.size();
					++level) {
				out[level] = double(values[level]);
			}
		};
		read_values("education", snap.education, kEducationLevels);
		read_values("labor_force_by_level", snap.labor_force_by_level,
			kEducationLevels);
		read_values("employed_by_level", snap.employed_by_level,
			kEducationLevels);
		read_values("unemployed_by_level", snap.unemployed_by_level,
			kEducationLevels);
		read_values("vacancies_by_level", snap.vacancies_by_level,
			kEducationLevels);
		read_values("wage_weighted", snap.wage_weighted,
			kEducationLevels);
		read_values("wage_weight", snap.wage_weight, kEducationLevels);
		read_values("income_share", snap.income_share, kIncomeLevels);
		labor_snapshot_.push_back(snap);
	}
	const int day = int(data.get("day", -1));
	if (day >= 0) {
		labor_snapshot_day_ = day;
	}
}

void EconomySim::capture_nation_labor() {
	// S17/A4: o agregado `nations[].labor` Ã© semanal. Capturado no fecho do dia
	// `day % 7 == 0` como doubles puros, para um `get_status()` sob demanda em
	// qualquer dia publicar exatamente o que a publicaÃ§Ã£o diÃ¡ria antiga
	// publicaria (o retrato semanal mais recente). A simulaÃ§Ã£o nÃ£o muda.
	labor_snapshot_.clear();
	std::unordered_map<std::string, int> index;
	index.reserve(ws_.cities.size() * 2);
	for (const City& city : ws_.cities) {
		auto found = index.find(city.nation);
		if (found == index.end()) {
			found = index.emplace(city.nation,
				static_cast<int>(labor_snapshot_.size())).first;
			labor_snapshot_.push_back(NationLaborSnapshot{});
			labor_snapshot_.back().tag = city.nation;
		}
		NationLaborSnapshot& snap =
			labor_snapshot_[static_cast<std::size_t>(found->second)];
		snap.working_age += city.pop.working_age;
		snap.labor_force += city.pop.labor_force;
		snap.employed += city.pop.employed;
		snap.unemployed += city.pop.unemployed;
		snap.students += city.pop.students;
		snap.recruit_reserve += city.pop.recruit_reserve;
		snap.income_population += std::max(0.0, city.simulation_population);
		snap.productivity_weighted += effective_productivity(city)
			* std::max(0.0, city.simulation_population);
		for (int level_index = 0; level_index < kIncomeLevels; ++level_index) {
			snap.income_share[level_index] +=
				city.pop.income_level_share[level_index]
				* std::max(0.0, city.simulation_population);
		}
		for (int level = 0; level < kEducationLevels; ++level) {
			snap.education[level] += city.pop.education[level];
			snap.labor_force_by_level[level] +=
				city.pop.labor_force_by_level[level];
			snap.employed_by_level[level] += city.pop.employed_by_level[level];
			snap.unemployed_by_level[level] +=
				city.pop.unemployed_by_level[level];
			snap.vacancies_by_level[level] +=
				city.pop.vacancies_by_level[level];
			snap.wage_weighted[level] += city.pop.wage_by_level[level]
				* city.pop.labor_force_by_level[level];
			snap.wage_weight[level] += city.pop.labor_force_by_level[level];
		}
	}
	for (NationLaborSnapshot& snap : labor_snapshot_) {
		const auto minimum = ws_.minimum_wages.find(snap.tag);
		snap.minimum_wage = minimum != ws_.minimum_wages.end()
			? std::max(0.0, minimum->second) : 0.0;
		snap.wage_rigidity = ws_.wage_rigidity;
	}
	labor_snapshot_day_ = ws_.day;
}

const EconomySim::NationLaborSnapshot* EconomySim::find_labor_snapshot(
		const std::string& tag) const {
	for (const NationLaborSnapshot& snap : labor_snapshot_) {
		if (snap.tag == tag) {
			return &snap;
		}
	}
	return nullptr;
}

void EconomySim::build_nations(StatusCache& cache,
		const std::vector<double>& in_transit_by_city) {
	const StatusKeys& k = status_keys_;
	// NaÃ§Ãµes agregadas (telas de polÃ­tica/economia), na ordem de apariÃ§Ã£o.
	// Uma Ãºnica passada sobre as cidades (antes: naÃ§Ã£o Ã— cidade Ã— construÃ§Ã£o).
	struct NationTotals {
		double population = 0.0;
		double production = 0.0;
		double stockpile = 0.0;
		double need = 0.0;
		double deficit = 0.0;
		double in_transit = 0.0;
		int city_count = 0;
		// F7: mercado de trabalho agregado (soma das cidades da naÃ§Ã£o).
		double working_age = 0.0;
		double labor_force = 0.0;
		double employed = 0.0;
		double unemployed = 0.0;
		double students = 0.0;
		double recruit_reserve = 0.0;
		double education[kEducationLevels] = {};
		double labor_force_by_level[kEducationLevels] = {};
		double employed_by_level[kEducationLevels] = {};
		double unemployed_by_level[kEducationLevels] = {};
		double vacancies_by_level[kEducationLevels] = {};
		double wage_weighted[kEducationLevels] = {};
		double wage_weight[kEducationLevels] = {};
		// F7 calibraÃ§Ã£o: fatia da POP da naÃ§Ã£o por nÃ­vel de consumo
		// (0 = nenhum, 1 = basic, 2 = life, 3 = luxury).
		double income_share[kIncomeLevels] = {};
		double income_population = 0.0;
		// F7 calibraÃ§Ã£o: TFP nacional ponderada pela populaÃ§Ã£o de simulaÃ§Ã£o.
		double productivity_weighted = 0.0;
		// B6: patrimÃ´nio por quintil somado nas cidades + regiÃµes da naÃ§Ã£o
		// (poupanÃ§a + imÃ³vel + terra + participaÃ§Ãµes) â€” base do Gini de riqueza.
		double wealth[kIncomeStrata] = {};
		// R5.0: métricas de pessoas (derivadas). Somadas TODO dia (o `labor`
		// acima mantém a cadência semanal; a taxa agregada é leitura barata).
		double labor_force_daily = 0.0;
		double unemployed_daily = 0.0;
		// R5d: história do desemprego (EMA ponderada pela força), postos
		// sazonais fechados no dia e salário médio por nível para o prêmio
		// consecutivo (diagnóstico).
		double unemployment_ema_weighted = 0.0;
		double seasonal_layoffs = 0.0;
		double study_enrollment = 0.0;
		// R5d: desconto de informalidade da metrica ILO. Soma de
		// `unemployed x informal_share` (absorvidos) e da informalidade
		// ponderada pela forca. Medicao pura; nunca lida pelo tick.
		double unemployment_absorbed = 0.0;
		double informality_weighted = 0.0;
		// R6c: estoque informal explicito (ON) e truly_unemployed agregados.
		double informal_stock = 0.0;
		double informality_force_weighted = 0.0;
		double truly_unemployed = 0.0;
		// R6d: subemprego D4 agregado (so' ON). `employed_daily` e' o
		// denominador da taxa no emprego; a matriz e' somada por origem/slot.
		double employed_daily = 0.0;
		double underemployed = 0.0;
		double underemployed_by_origin[kEducationLevels] = {};
		double underemployed_by_slot[kEducationLevels] = {};
		double underemployed_employed_by_level[kEducationLevels] = {};
		double underemployed_matrix[kEducationLevels][kEducationLevels] = {};
		double underemployed_income_gap[kEducationLevels] = {};
		double underemployed_promoted_today[kEducationLevels] = {};
		double underemployed_reserved_today[kEducationLevels] = {};
		double underemployed_displaced_today = 0.0;
		double underemployment_conservation_residual = 0.0;
		double underemployment_identity_residual = 0.0;
		double wage_level_weighted[kEducationLevels] = {};
		double wage_level_force[kEducationLevels] = {};
		double life_weighted = 0.0;
		double life_population = 0.0;
		// R5c (fix do QA): pools cujo e0 foi SUPRIMIDO pela guarda 65+ e pools
		// com e0 publicado. A nação só fica `no_data` quando nenhum pool
		// contribui e ao menos um foi suprimido (nunca silêncio).
		int life_no_data_pools = 0;
		int life_valid_pools = 0;
		// R5b: eixo Maslow somado (cidade + interior) para o status nacional.
		double maslow_spend[kMaslowLevels] = {};
		double maslow_level[kMaslowLevels] = {};
		// ESCALA §13.10/§13.11: cesta nao-servico derivada (so' ON).
		int basket_valid_cities = 0;
		int basket_no_data_cities = 0;
		int basket_capped_cities = 0;
		double basket_food_spend = 0.0;
		double basket_rent = 0.0;
		double basket_budget = 0.0;
		double basket_consumption_target = 0.0;
		double basket_consumption_realized = 0.0;
		double basket_target = 0.0;
		double basket_realized = 0.0;
		double basket_shortfall = 0.0;
		double basket_goods_target = 0.0;
		double basket_goods_feasible = 0.0;
		double basket_goods_realized = 0.0;
		double basket_shortfall_budget = 0.0;
		double basket_shortfall_offer = 0.0;
		double basket_service_target = 0.0;
		double basket_service_realized = 0.0;
		// R7.0: metricas derivadas de moradia por cidade (agregadas no fim).
		std::vector<HousingMetrics> housing_metrics;
		// R7.2 (so com a flag ON): cidades do agregado para o cap rate e o
		// preco/renda nacionais (agregacao declarada em housing.h).
		std::vector<std::size_t> housing_market_cities;
		// R7.3 etapa 2 (so com `rework.housing_credit` ON): agregado nacional
		// do perfil hipotecario (somas das cidades da nacao).
		int housing_credit_active = 0;
		double housing_credit_principal = 0.0;
		double housing_credit_arrears = 0.0;
		double housing_credit_days_sum = 0.0;
		int housing_credit_days_count = 0;
		int housing_credit_grants[5] = {};
		int housing_credit_refusals[HOUSING_LOAN_REFUSAL_COUNT] = {};
		std::map<std::string, double> housing_credit_bank_exposure;
		double housing_credit_quintil_exposure[kIncomeStrata] = {};
		int housing_credit_defaults = 0;
		int housing_credit_repossessions = 0;
		double housing_credit_repossessed_units = 0.0;
		double housing_credit_reo_units = 0.0;
		double housing_credit_reo_book_value = 0.0;
		int housing_credit_reo_resales = 0;
		int housing_credit_reo_auctions = 0;
		double housing_credit_principal_created = 0.0;
		double housing_credit_principal_paid = 0.0;
		double housing_credit_interest_paid = 0.0;
	};
	// S17: cadÃªncia do agregado `labor` (semanal), POR SLOT como sempre foi.
	// A4: um slot parado (o jogo/agendador nÃ£o constrÃ³i status todo dia) Ã©
	// semeado pelo retrato semanal em vez de publicar valores de semanas atrÃ¡s
	// â€” Ã© o valor que a publicaÃ§Ã£o diÃ¡ria teria no Ãºltimo mÃºltiplo de 7.
	const bool seed_labor = status_seed_labor_from_snapshot_
		&& labor_snapshot_day_ >= 0 && (ws_.day % 7) != 0
		&& (!cache.labor_cadence_built
			|| labor_snapshot_day_ > cache.labor_values_day);
	const bool labor_due = !cache.labor_cadence_built
		|| (ws_.day % 7 == 0) || seed_labor;
	std::vector<std::string> nation_order;
	std::vector<NationTotals> nation_totals;
	std::unordered_map<std::string, int> nation_slot;
	nation_slot.reserve(ws_.cities.size() * 2);
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		const City& city = ws_.cities[city_index];
		auto found = nation_slot.find(city.nation);
		if (found == nation_slot.end()) {
			found = nation_slot.emplace(city.nation,
				static_cast<int>(nation_order.size())).first;
			nation_order.push_back(city.nation);
			nation_totals.push_back(NationTotals{});
		}
		NationTotals& totals = nation_totals[static_cast<std::size_t>(found->second)];
		totals.housing_metrics.push_back(ogs::housing::metrics(ws_, city_index));
		if (ws_.housing_market) {
			totals.housing_market_cities.push_back(city_index);
		}
		if (ws_.housing_credit && city_index < ws_.housing.size()) {
			const CityHousing& house = ws_.housing[city_index];
			totals.housing_credit_defaults += house.credit_defaults;
			totals.housing_credit_repossessions += house.credit_repossessions;
			totals.housing_credit_repossessed_units +=
				house.credit_repossessed_units;
			totals.housing_credit_reo_units +=
				ogs::bank::reo_units_city(ws_, city_index);
			totals.housing_credit_reo_book_value +=
				ogs::bank::reo_book_value_city(ws_, city_index);
			totals.housing_credit_reo_resales += house.reo_resales;
			totals.housing_credit_reo_auctions += house.reo_auctions;
			totals.housing_credit_principal_created +=
				port_to_double(house.credit_principal_created);
			totals.housing_credit_principal_paid +=
				port_to_double(house.credit_principal_paid);
			totals.housing_credit_interest_paid +=
				port_to_double(house.credit_interest_paid);
			for (int rating = 0; rating < 5; ++rating) {
				totals.housing_credit_grants[rating] +=
					house.credit_grants_by_rating[rating];
			}
			for (int reason = 0; reason < HOUSING_LOAN_REFUSAL_COUNT;
					++reason) {
				totals.housing_credit_refusals[reason] +=
					house.credit_refusals[reason];
			}
			for (const CityHousingLoan& loan : house.housing_loans) {
				if (loan.state == HOUSING_LOAN_REPOSSESSED) {
					continue;
				}
				++totals.housing_credit_active;
				const double principal = port_to_double(loan.principal);
				totals.housing_credit_principal += principal;
				totals.housing_credit_arrears +=
					port_to_double(loan.arrears);
				totals.housing_credit_days_sum +=
					static_cast<double>(loan.days_overdue);
				++totals.housing_credit_days_count;
				totals.housing_credit_bank_exposure[loan.bank_id] +=
					principal;
				if (loan.stratum >= 0 && loan.stratum < kIncomeStrata) {
					totals.housing_credit_quintil_exposure[loan.stratum] +=
						principal;
				}
			}
		}
		++totals.city_count;
		totals.population += city.population;
		totals.stockpile += city.markets[0].stock;
		totals.need += city.pop.need;
		totals.deficit += std::max(0.0, city.pop.need - city.pop.consumed);
		// B6: riqueza nacional = urbana + regiÃ£o (patrimÃ´nio por quintil).
		for (int s = 0; s < kIncomeStrata; ++s) {
			totals.wealth[s] += std::max(0.0, city.pop.stratum_wealth[s])
				+ std::max(0.0, city.region.stratum_wealth[s]);
		}
		// R5.0: força e expectativa de vida somadas todo dia para as métricas de
		// pessoas (nada aqui alimenta uma regra). A e0 da nação é a média
		// ponderada de cidade + interior: a mesma tábua de 5 faixas em cada
		// pool, nunca uma soma de mortes de coberturas diferentes.
		totals.labor_force_daily += city.pop.labor_force;
		totals.unemployed_daily += city.pop.unemployed;
		{
			// R5d: o desconto usa o estado de informalidade VIGENTE da cidade
			// (B7, ja' saveado). Ponderar o absorvido pelo desemprego de cada
			// cidade e' a mesma conta do helper por pool, agregada.
			const double informal =
				std::clamp(city.pop.informal_share, 0.0, 1.0);
			totals.unemployment_absorbed += city.pop.unemployed * informal;
			totals.informality_weighted += informal * city.pop.labor_force;
		}
		if (ws_.informality_endogenous && city.pop.informal_endogenous_ready) {
			double stock = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				stock += std::max(0.0, city.pop.informal_stock[s]);
			}
			totals.informal_stock += stock;
			totals.informality_force_weighted += stock;
			totals.truly_unemployed += std::max(0.0,
				city.pop.unemployed - stock);
		}
		// R6d (so' ON): soma o subemprego por origem/slot e os residuos. O
		// denominador da taxa e' o emprego do dia; a leitura nao alimenta
		// nenhuma regra.
		totals.employed_daily += std::max(0.0, city.pop.employed);
		if (ws_.underemployment && city.pop.underemployment_ready) {
			totals.underemployed += city.pop.underemployed;
			totals.underemployed_displaced_today +=
				city.pop.underemployed_displaced_today;
			totals.underemployment_conservation_residual +=
				city.pop.underemployment_conservation_residual;
			totals.underemployment_identity_residual +=
				city.pop.underemployment_identity_residual;
			for (int level = 0; level < kEducationLevels; ++level) {
				totals.underemployed_by_origin[level] +=
					city.pop.underemployed_by_origin[level];
				totals.underemployed_by_slot[level] +=
					city.pop.underemployed_by_slot[level];
				totals.underemployed_employed_by_level[level] +=
					std::max(0.0, city.pop.employed_by_level[level]);
				totals.underemployed_income_gap[level] +=
					city.pop.underemployed_income_gap[level];
				totals.underemployed_promoted_today[level] +=
					city.pop.underemployed_promoted_today[level];
				totals.underemployed_reserved_today[level] +=
					city.pop.underemployed_reserved_today[level];
			}
			for (int origin = 0; origin < kEducationLevels; ++origin) {
				for (int slot = 0; slot < kEducationLevels; ++slot) {
					totals.underemployed_matrix[origin][slot] +=
						city.pop.underemployed_matrix[origin][slot];
				}
			}
		}
		totals.unemployment_ema_weighted += city.pop.unemployment_history
			* city.pop.labor_force;
		totals.seasonal_layoffs += city.pop.seasonal_layoffs;
		totals.study_enrollment += city.pop.study_enrollment;
		for (int level = 0; level < kEducationLevels; ++level) {
			const double force = city.pop.labor_force_by_level[level];
			totals.wage_level_weighted[level] +=
				city.pop.wage_by_level[level] * force;
			totals.wage_level_force[level] += force;
		}
		for (int k2 = 0; k2 < kMaslowLevels; ++k2) {
			totals.maslow_spend[k2] += std::max(0.0,
				port_to_double(city.pop.maslow_spend[k2]))
				+ std::max(0.0, city.region.maslow_spend[k2]);
			totals.maslow_level[k2] += std::max(0.0, city.pop.maslow_level[k2])
				+ std::max(0.0, city.region.maslow_level[k2]);
		}
		if (ws_.basket_reanchor) {
			const Pop& pop = city.pop;
			if (pop.basket_reanchor_valid) {
				++totals.basket_valid_cities;
			} else {
				++totals.basket_no_data_cities;
			}
			if (pop.basket_budget_capped) {
				++totals.basket_capped_cities;
			}
			totals.basket_food_spend += std::max(0.0,
				port_to_double(pop.food_spend));
			totals.basket_rent += std::max(0.0, pop.basket_realized
				- pop.basket_goods_realized);
			totals.basket_budget += std::max(0.0, pop.basket_budget);
			totals.basket_consumption_target += std::max(0.0,
				pop.basket_consumption_target);
			totals.basket_consumption_realized += std::max(0.0,
				pop.basket_consumption_realized);
			totals.basket_target += std::max(0.0, pop.basket_target);
			totals.basket_realized += std::max(0.0, pop.basket_realized);
			totals.basket_shortfall += std::max(0.0,
				pop.basket_shortfall);
			totals.basket_goods_target += std::max(0.0,
				pop.basket_goods_target);
			totals.basket_goods_feasible += std::max(0.0,
				pop.basket_goods_feasible);
			totals.basket_goods_realized += std::max(0.0,
				pop.basket_goods_realized);
			totals.basket_shortfall_budget += std::max(0.0,
				pop.basket_shortfall_budget);
			totals.basket_shortfall_offer += std::max(0.0,
				pop.basket_shortfall_offer);
			totals.basket_service_target += std::max(0.0,
				pop.basket_service_target);
			totals.basket_service_realized += std::max(0.0,
				pop.basket_service_realized);
		}
		{
			const auto structure = ws_.age_structures.find(city.nation);
			const double cdr = structure != ws_.age_structures.end()
				? structure->second.deaths_per_1000 : 0.0;
			const bool tfr_on = ws_.people_rework.tfr;
			const auto mortality = ws_.mortality8.find(city.nation);
			const double* weight8 = tfr_on && mortality != ws_.mortality8.end()
				&& mortality->second.valid ? mortality->second.weight : nullptr;
			double city_life = 0.0;
			bool city_no_data = false;
			if (tfr_on && city.pop.cohorts_ready) {
				const cohorts::LifeTable8 table = cohorts::life_table_8bands(
					city.pop.cohorts, city.pop.demography_ready,
					city.pop.deaths_total, cdr, weight8);
				city_life = table.e0;
				city_no_data = table.no_data;
			} else {
				city_life = ogs::life_expectancy_5bands(city.pop.age_band,
					city.pop.demography_ready, city.pop.deaths_total, cdr);
			}
			const double city_pop = std::max(0.0, city.simulation_population);
			if (city_no_data) {
				++totals.life_no_data_pools;
			} else if (city_life > 0.0 && city_pop > 0.0) {
				totals.life_weighted += city_life * city_pop;
				totals.life_population += city_pop;
				++totals.life_valid_pools;
			}
			if (city.region.ready) {
				double region_life = 0.0;
				bool region_no_data = false;
				if (tfr_on && city.region.cohorts_ready) {
					const cohorts::LifeTable8 table =
						cohorts::life_table_8bands(city.region.cohorts,
							city.region.demography_ready,
							city.region.deaths_total, cdr, weight8);
					region_life = table.e0;
					region_no_data = table.no_data;
				} else {
					region_life = ogs::life_expectancy_5bands(
						city.region.age_band, city.region.demography_ready,
						city.region.deaths_total, cdr);
				}
				const double region_pop =
					std::max(0.0, city.region.region_pop);
				if (region_no_data) {
					++totals.life_no_data_pools;
				} else if (region_life > 0.0 && region_pop > 0.0) {
					totals.life_weighted += region_life * region_pop;
					totals.life_population += region_pop;
					++totals.life_valid_pools;
				}
			}
		}
		if (labor_due) {
			totals.working_age += city.pop.working_age;
			totals.labor_force += city.pop.labor_force;
			totals.employed += city.pop.employed;
			totals.unemployed += city.pop.unemployed;
			totals.students += city.pop.students;
			totals.recruit_reserve += city.pop.recruit_reserve;
			totals.income_population += std::max(0.0, city.simulation_population);
			totals.productivity_weighted += effective_productivity(city)
				* std::max(0.0, city.simulation_population);
			for (int level_index = 0; level_index < kIncomeLevels; ++level_index) {
				totals.income_share[level_index] +=
					city.pop.income_level_share[level_index]
					* std::max(0.0, city.simulation_population);
			}
			for (int level = 0; level < kEducationLevels; ++level) {
				totals.education[level] += city.pop.education[level];
				totals.labor_force_by_level[level] +=
					city.pop.labor_force_by_level[level];
				totals.employed_by_level[level] += city.pop.employed_by_level[level];
				totals.unemployed_by_level[level] +=
					city.pop.unemployed_by_level[level];
				totals.vacancies_by_level[level] +=
					city.pop.vacancies_by_level[level];
				totals.wage_weighted[level] += city.pop.wage_by_level[level]
					* city.pop.labor_force_by_level[level];
				totals.wage_weight[level] += city.pop.labor_force_by_level[level];
			}
		}
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.input_product < 0) {
				totals.production += building.capacity * building.output_scale;
			}
		}
	}
	for (std::size_t index = 0; index < in_transit_by_city.size(); ++index) {
		const double amount = in_transit_by_city[index];
		if (amount == 0.0) {
			continue;
		}
		const auto slot = nation_slot.find(ws_.cities[index].nation);
		if (slot != nation_slot.end()) {
			nation_totals[static_cast<std::size_t>(slot->second)].in_transit += amount;
		}
	}
	static const std::pair<const char*, const char*> kNames[] = {
		{"GBR", "England"}, {"FRA", "France"}, {"DEU", "Germany"},
		{"NED", "Netherlands"}, {"BEL", "Belgium"},
	};
	cache.nations.resize(nation_order.size());
	cache.nation_slots.resize(nation_order.size());
	for (std::size_t index = 0; index < nation_order.size(); ++index) {
		const std::string& tag = nation_order[index];
		const NationTotals& totals = nation_totals[index];
		StatusNationSlot& slot = cache.nation_slots[index];
		Dictionary& nation = slot.dict;
		nation[k.tag] = String(tag.c_str());
		const char* display = tag.c_str();
		for (const auto& [code, name] : kNames) {
			if (tag == code) {
				display = name;
			}
		}
		nation[k.name] = String(display);
		nation[k.city_count] = totals.city_count;
		// R5.0: métricas de pessoas do agregado nacional (sem flag). A taxa usa
		// a força do dia; a expectativa de vida usa as coortes e as mortes do
		// último fechamento (ou a CDR base antes do primeiro mês).
		nation[k.unemployment_rate] = totals.labor_force_daily > 1e-9
			? totals.unemployed_daily / totals.labor_force_daily : 0.0;
		// R5d (decisao do dono, "descontar informalidade"): metrica ILO =
		// taxa formal menos os absorvidos pela informalidade vigente. A taxa
		// antiga continua publicada com o MESMO valor em `unemployment_rate`
		// e tambem pelo nome explicito `unemployment_formal`. `informality_rate`
		// e' o desconto efetivo (informalidade ponderada pela forca de trabalho).
		nation[k.unemployment_formal] = nation[k.unemployment_rate];
		{
			// R5d: a nacao usa o MESMO helper do pool. A informalidade efetiva
			// do desconto e' o absorvido (Sigma u x inf) sobre o desemprego
			// agregado; assim a formula tem uma fonte so' (employment.h) e a
			// agregacao nao pode divergir do caminho por cidade.
			const double effective_informal =
				totals.unemployed_daily > 1e-12
				? std::clamp(totals.unemployment_absorbed
					/ totals.unemployed_daily, 0.0, 1.0) : 0.0;
			nation[k.unemployment_ilo] = employment::published_ilo_rate(
				totals.unemployed_daily, totals.labor_force_daily,
				effective_informal, ws_.day0_realistic);
		}
		nation[k.informality_rate] = totals.labor_force_daily > 1e-9
			? std::clamp(totals.informality_weighted
				/ totals.labor_force_daily, 0.0, 1.0) : 0.0;
		// R6c (so' ON): estoque explicito e a leitura B7 (fracao da forca).
		// `unemployment_ilo` acima continua a formula do R5d com a leitura do
		// desemprego; nada aqui alimenta o tick.
		if (ws_.informality_endogenous) {
			nation["informal_stock"] = totals.informal_stock;
			nation["truly_unemployed"] = totals.truly_unemployed;
			nation["informality_force_share"] =
				totals.labor_force_daily > 1e-9
				? std::clamp(totals.informality_force_weighted
					/ totals.labor_force_daily, 0.0, 1.0) : 0.0;
		}
		// R6d (so' ON): subemprego D4 agregado por origem/slot + taxa no
		// emprego + share da forca. Separado do ILO e da informalidade.
		if (ws_.underemployment) {
			nation["underemployment"] = totals.underemployed;
			nation["underemployment_rate"] =
				totals.employed_daily > 1e-9
				? std::clamp(totals.underemployed / totals.employed_daily,
					0.0, 1.0) : 0.0;
			nation["underemployment_share_labor_force"] =
				totals.labor_force_daily > 1e-9
				? std::clamp(totals.underemployed / totals.labor_force_daily,
					0.0, 1.0) : 0.0;
			nation["underemployed_displaced_today"] =
				totals.underemployed_displaced_today;
			nation["underemployment_conservation_residual"] =
				totals.underemployment_conservation_residual;
			nation["underemployment_identity_residual"] =
				totals.underemployment_identity_residual;
			Array by_origin;
			Array by_slot;
			Array rate_by_level;
			Array income_gap;
			Array promoted;
			Array reserved;
			by_origin.resize(kEducationLevels);
			by_slot.resize(kEducationLevels);
			rate_by_level.resize(kEducationLevels);
			income_gap.resize(kEducationLevels);
			promoted.resize(kEducationLevels);
			reserved.resize(kEducationLevels);
			for (int level = 0; level < kEducationLevels; ++level) {
				by_origin[level] = totals.underemployed_by_origin[level];
				by_slot[level] = totals.underemployed_by_slot[level];
				rate_by_level[level] =
					totals.underemployed_employed_by_level[level] > 1e-9
					? std::clamp(totals.underemployed_by_origin[level]
						/ totals.underemployed_employed_by_level[level],
						0.0, 1.0) : 0.0;
				income_gap[level] = totals.underemployed_income_gap[level];
				promoted[level] = totals.underemployed_promoted_today[level];
				reserved[level] = totals.underemployed_reserved_today[level];
			}
			nation["underemployed_by_origin"] = by_origin;
			nation["underemployed_by_slot"] = by_slot;
			nation["underemployment_rate_by_level"] = rate_by_level;
			nation["underemployed_income_gap"] = income_gap;
			nation["underemployed_promoted_today"] = promoted;
			nation["underemployed_reserved_today"] = reserved;
			Array matrix;
			matrix.resize(kEducationLevels);
			for (int origin = 0; origin < kEducationLevels; ++origin) {
				Array row;
				row.resize(kEducationLevels);
				for (int slot = 0; slot < kEducationLevels; ++slot) {
					row[slot] =
						totals.underemployed_matrix[origin][slot];
				}
				matrix[origin] = row;
			}
			nation["underemployed_matrix"] = matrix;
		}
		// R5d: só com a flag de emprego; OFF mantém o status do R5c.
		if (ws_.people_rework.employment) {
			nation[k.unemployment_history] = totals.labor_force_daily > 1e-9
				? totals.unemployment_ema_weighted
					/ totals.labor_force_daily : 0.0;
			nation[k.seasonal_layoffs] = totals.seasonal_layoffs;
			nation[k.study_enrollment] = totals.study_enrollment;
			double wage_level[kEducationLevels] = {};
			for (int level = 0; level < kEducationLevels; ++level) {
				wage_level[level] = totals.wage_level_force[level] > 1e-9
					? totals.wage_level_weighted[level]
						/ totals.wage_level_force[level] : 0.0;
			}
			Array premium;
			for (int dst = 1; dst < kEducationLevels; ++dst) {
				premium.append(wage_level[dst]
					/ std::max(wage_level[dst - 1], 1e-9));
			}
			nation[k.study_premium] = premium;
		}
		nation[k.life_expectancy] = totals.life_population > 1e-9
			? totals.life_weighted / totals.life_population : 0.0;
		// R5c: diagnostico por nacao da demografia TFR (so' com a flag ON; OFF
		// nao ganha chave nova). `tfr_k_source = "none"` = caminho CBR legado
		// (nunca k interpolado); `tfr_seed_error` = erro de identidade do dia 0.
		if (ws_.people_rework.tfr) {
			const auto structure8 = ws_.age_structures8.find(tag);
			if (structure8 != ws_.age_structures8.end()) {
				nation[k.tfr] = structure8->second.tfr;
				nation[k.tfr_k] = structure8->second.k_tfr;
				nation[k.tfr_k_source] = String(structure8->second.k_valid
					? "wpp2026" : "none");
				nation[k.tfr_seed_error] =
					structure8->second.seed_identity_error;
			} else {
				nation[k.tfr] = 0.0;
				nation[k.tfr_k] = 0.0;
				nation[k.tfr_k_source] = String("none");
				nation[k.tfr_seed_error] = 0.0;
			}
			// R5c (fix do QA): o D6 e' DECLARADO por nacao. Nacao sem o
			// arquivo (ou com o mapa vazio por bind ausente) aparece como
			// `duplication_fallback` em vez de cair em silencio.
			const auto mortality = ws_.mortality8.find(tag);
			const bool d6 = mortality != ws_.mortality8.end()
				&& mortality->second.valid;
			nation[k.mortality_source] = String(
				d6 ? "d6" : "duplication_fallback");
			// e0 suprimido pela guarda 65+ (nenhum pool contribuiu e ao menos
			// um foi barrado). Sem nenhum pool pronto, a chave fica false:
			// ausencia de demografia e' outra coisa, nao esta guarda.
			nation[k.life_expectancy_no_data] =
				totals.life_valid_pools == 0 && totals.life_no_data_pools > 0;
		}
		// R5e: origem declarada da escolaridade da nacão (só com a flag ON).
		if (ws_.people_rework.education) {
			const auto attainment = ws_.education_attainments.find(tag);
			nation["education_seed"] = String(
				attainment != ws_.education_attainments.end()
					&& attainment->second.valid
					? "barro_lee" : "no_data");
		}
		const bool maslow_on = ws_.people_rework.maslow
			&& ws_.people_rework.maslow_elasticity_valid
			&& ws_.people_rework.maslow_income_exponent_valid;
		if (maslow_on) {
			if (!slot.maslow_built) {
				slot.maslow_spend.resize(kMaslowLevels);
				slot.maslow_level.resize(kMaslowLevels);
				nation[k.maslow_spend] = slot.maslow_spend;
				nation[k.maslow_level] = slot.maslow_level;
				slot.maslow_built = true;
			}
			for (int k2 = 0; k2 < kMaslowLevels; ++k2) {
				slot.maslow_spend[k2] = totals.maslow_spend[k2];
				slot.maslow_level[k2] = totals.maslow_level[k2];
			}
		} else if (!slot.people_built) {
			slot.maslow_spend = Array();
			slot.maslow_level = Array();
			nation[k.maslow_spend] = slot.maslow_spend;
			nation[k.maslow_level] = slot.maslow_level;
			slot.maslow_built = false;
		}
		// ESCALA §13.10/§13.11: carencia da cesta nao-servico por nacao (so'
		// com a flag ON; OFF nao ganha chave nova).
		if (ws_.basket_reanchor) {
			Dictionary basket;
			basket["valid_cities"] = totals.basket_valid_cities;
			basket["no_data_cities"] = totals.basket_no_data_cities;
			basket["budget_capped_cities"] =
				totals.basket_capped_cities;
			basket["food_spend"] = totals.basket_food_spend;
			basket["rent"] = totals.basket_rent;
			basket["budget"] = totals.basket_budget;
			basket["consumption_target"] =
				totals.basket_consumption_target;
			basket["consumption_realized"] =
				totals.basket_consumption_realized;
			basket["basket_target"] = totals.basket_target;
			basket["basket_realized"] = totals.basket_realized;
			basket["basket_shortfall"] = totals.basket_shortfall;
			basket["goods_target"] = totals.basket_goods_target;
			basket["goods_feasible"] = totals.basket_goods_feasible;
			basket["goods_realized"] = totals.basket_goods_realized;
			basket["shortfall_budget"] =
				totals.basket_shortfall_budget;
			basket["shortfall_offer"] = totals.basket_shortfall_offer;
			basket["service_target"] = totals.basket_service_target;
			basket["service_realized"] =
				totals.basket_service_realized;
			basket["shortfall_share"] = totals.basket_target > 0.0
				? totals.basket_shortfall / totals.basket_target : 0.0;
			basket["food_over_c"] =
				totals.basket_consumption_realized > 0.0
					? totals.basket_food_spend
						/ totals.basket_consumption_realized : 0.0;
			basket["service_over_c"] =
				totals.basket_consumption_realized > 0.0
					? totals.basket_service_realized
						/ totals.basket_consumption_realized : 0.0;
			nation["basket_reanchor"] = basket;
		}
		if (!slot.people_built) {
			slot.people_built = true;
		}
		// R1b: saldo do Tesouro da nacao (so com a flag ligada; OFF nao ganha
		// chave nova, preservando o status anterior).
		if (ws_.national_treasury) {
			nation["treasury_cash"] = treasury::balance(ws_, tag);
		}
		// R7.0: metricas derivadas de moradia (soma por cidade da nacao;
		// medias ponderadas declaradas no agregado). Sem dado urbano = null.
		write_housing_metrics(nation,
			ogs::housing::aggregate_metrics(totals.housing_metrics));
		// R7.2: chaves novas de mercado (cap rate efetivo e preco/renda)
		// agregadas por nacao SO com a flag ON; OFF ausente, ON sem dado
		// urbano = null.
		if (ws_.housing_market) {
			write_housing_market(nation,
				ogs::housing::aggregate_market_metrics(ws_,
					totals.housing_market_cities));
		}
		// R7.3 etapa 2: bloco `housing_credit` agregado por nacao SO com a
		// flag ON; OFF nao cria chave alguma.
		if (ws_.housing_credit) {
			Dictionary credit;
			credit["active_contracts"] = totals.housing_credit_active;
			credit["principal_outstanding"] =
				totals.housing_credit_principal;
			credit["arrears_outstanding"] = totals.housing_credit_arrears;
			credit["days_overdue_average"] =
				totals.housing_credit_days_count > 0
				? totals.housing_credit_days_sum
					/ static_cast<double>(totals.housing_credit_days_count)
				: 0.0;
			Dictionary grants;
			static const char* kRatingNames[5] = {
				"A", "BBB", "BB", "B", "CCC"};
			for (int rating = 0; rating < 5; ++rating) {
				grants[kRatingNames[rating]] =
					totals.housing_credit_grants[rating];
			}
			credit["grants_by_rating"] = grants;
			Dictionary refusals;
			refusals["rating"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_RATING];
			refusals["entrada"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_DOWN_PAYMENT];
			refusals["limite"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_LIMIT];
			refusals["banco"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_BANK];
			refusals["cooldown"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_COOLDOWN];
			refusals["estoque"] = totals.housing_credit_refusals[
				HOUSING_LOAN_REFUSAL_STOCK];
			credit["refusals"] = refusals;
			Dictionary exposure_by_bank;
			for (const auto& row : totals.housing_credit_bank_exposure) {
				exposure_by_bank[String(row.first.c_str())] = row.second;
			}
			credit["exposure_by_bank"] = exposure_by_bank;
			Array quintil_exposure;
			for (int s = 0; s < kIncomeStrata; ++s) {
				quintil_exposure.append(
					totals.housing_credit_quintil_exposure[s]);
			}
			credit["exposure_by_quintil"] = quintil_exposure;
			credit["defaults"] = totals.housing_credit_defaults;
			credit["repossessions"] = totals.housing_credit_repossessions;
			credit["repossessed_units"] =
				totals.housing_credit_repossessed_units;
			credit["reo_units"] = totals.housing_credit_reo_units;
			credit["reo_book_value"] =
				totals.housing_credit_reo_book_value;
			credit["reo_resales"] = totals.housing_credit_reo_resales;
			credit["reo_auctions"] = totals.housing_credit_reo_auctions;
			credit["credit_principal_created"] =
				totals.housing_credit_principal_created;
			credit["credit_principal_paid"] =
				totals.housing_credit_principal_paid;
			credit["credit_interest_paid"] =
				totals.housing_credit_interest_paid;
			nation["housing_credit"] = credit;
		}
		nation[k.population] = totals.population;
		nation[k.production] = totals.production;
		nation[k.stockpile] = totals.stockpile;
		nation[k.need] = totals.need;
		nation[k.deficit] = totals.deficit;
		nation[k.in_transit] = totals.in_transit;
		// B6: Gini de riqueza da naÃ§Ã£o (poupanÃ§a + imÃ³vel + terra + aÃ§Ãµes).
		nation[k.wealth_gini] = ogs::SimCore::quintile_gini(
			totals.wealth, kIncomeStrata);
		// F4: frota/combustÃ­vel da naÃ§Ã£o (a UI e a IA leem daqui; a fila do dia
		// Ã© o sinal de compra de veÃ­culos/combustÃ­vel). O sub-dicionÃ¡rio e o
		// Array de saÃºde sÃ£o reaproveitados entre ticks (byte-idÃªntico: mesmos
		// valores, sÃ³ sem realocar os contÃªineres).
		const auto fleet_found = ws_.fleets.find(tag);
		if (fleet_found != ws_.fleets.end()) {
			const Fleet& fleet = fleet_found->second;
			Dictionary& fleet_dict = slot.fleet;
			fleet_dict[k.trucks] = fleet.trucks;
			fleet_dict[k.ships] = fleet.ships;
			fleet_dict[k.planes] = fleet.planes;
			fleet_dict[k.fuel] = fleet.diesel + fleet.jet_fuel;
			fleet_dict[k.diesel] = fleet.diesel;
			fleet_dict[k.diesel_target] = fleet.diesel_target;
			fleet_dict[k.jet_fuel] = fleet.jet_fuel;
			fleet_dict[k.jet_target] = fleet.jet_target;
			fleet_dict[k.spare_parts] = fleet.spare_parts;
			if (!slot.fleet_built) {
				slot.fleet_health.resize(3);
				fleet_dict[k.health] = slot.fleet_health;
				slot.fleet_built = true;
			}
			slot.fleet_health[0] = fleet.health[0];
			slot.fleet_health[1] = fleet.health[1];
			slot.fleet_health[2] = fleet.health[2];
			fleet_dict[k.fuel_used] = fleet.fuel_used_today;
			fleet_dict[k.diesel_used] = fleet.diesel_used_today;
			fleet_dict[k.jet_used] = fleet.jet_used_today;
			fleet_dict[k.queue] = fleet.queue_today;
			fleet_dict[k.missed_no_fleet] = fleet.missed_no_fleet;
			fleet_dict[k.missed_no_fuel] = fleet.missed_no_fuel;
			fleet_dict[k.source] = fleet.derived ? "derived" : "declared";
			nation[k.fleet] = fleet_dict;
		}
		// F7: mercado de trabalho da naÃ§Ã£o (telas de polÃ­tica/trabalho). O
		// sub-dicionÃ¡rio e os Arrays de nÃ­veis sÃ£o reaproveitados entre ticks.
		// S17: cadÃªncia semanal POR SLOT (como sempre foi). A4: o primeiro
		// build de um slot frio â€” jogo/agendador nÃ£o constroem status todo dia â€”
		// Ã© semeado pelo retrato semanal, o mesmo valor que a publicaÃ§Ã£o diÃ¡ria
		// teria no Ãºltimo mÃºltiplo de 7.
		if (labor_due) {
			Dictionary& labor = slot.labor;
			const NationLaborSnapshot* snap = find_labor_snapshot(tag);
			if (seed_labor && snap != nullptr) {
				labor[k.working_age] = snap->working_age;
				labor[k.labor_force] = snap->labor_force;
				labor[k.employed] = snap->employed;
				labor[k.unemployed] = snap->unemployed;
				labor[k.students] = snap->students;
				labor[k.recruit_reserve] = snap->recruit_reserve;
				if (!slot.labor_built) {
					slot.education.resize(3);
					slot.labor_force_by_level.resize(3);
					slot.employed_by_level.resize(3);
					slot.unemployed_by_level.resize(3);
					slot.vacancies_by_level.resize(3);
					slot.unemployment_by_level.resize(kEducationLevels);
					slot.wage_by_level.resize(kEducationLevels);
					slot.income_share.resize(kIncomeLevels);
					labor[k.education] = slot.education;
					labor[k.labor_force_by_level] = slot.labor_force_by_level;
					labor[k.employed_by_level] = slot.employed_by_level;
					labor[k.unemployed_by_level] = slot.unemployed_by_level;
					labor[k.vacancies_by_level] = slot.vacancies_by_level;
					labor[k.unemployment_by_level] = slot.unemployment_by_level;
					labor[k.wage_by_level] = slot.wage_by_level;
					labor[k.income_level_share] = slot.income_share;
					slot.labor_built = true;
				}
				for (int level = 0; level < kEducationLevels; ++level) {
					slot.education[level] = snap->education[level];
					slot.labor_force_by_level[level] =
						snap->labor_force_by_level[level];
					slot.employed_by_level[level] = snap->employed_by_level[level];
					slot.unemployed_by_level[level] =
						snap->unemployed_by_level[level];
					slot.vacancies_by_level[level] = snap->vacancies_by_level[level];
					slot.unemployment_by_level[level] =
						snap->labor_force_by_level[level] > 1e-9
						? snap->unemployed_by_level[level]
							/ snap->labor_force_by_level[level] : 0.0;
					slot.wage_by_level[level] = snap->wage_weight[level] > 1e-9
						? snap->wage_weighted[level] / snap->wage_weight[level]
						: snap->minimum_wage;
				}
				labor[k.minimum_wage] = snap->minimum_wage;
				labor[k.wage_rigidity] = snap->wage_rigidity;
				for (int level_index = 0; level_index < kIncomeLevels; ++level_index) {
					slot.income_share[level_index] =
						snap->income_population > 1e-9
						? snap->income_share[level_index]
							/ snap->income_population : 0.0;
				}
				labor[k.productivity_index] = snap->income_population > 1e-9
					? snap->productivity_weighted / snap->income_population : 1.0;
			} else {
				labor[k.working_age] = totals.working_age;
				labor[k.labor_force] = totals.labor_force;
				labor[k.employed] = totals.employed;
				labor[k.unemployed] = totals.unemployed;
				labor[k.students] = totals.students;
				labor[k.recruit_reserve] = totals.recruit_reserve;
				if (!slot.labor_built) {
					slot.education.resize(3);
					slot.labor_force_by_level.resize(3);
					slot.employed_by_level.resize(3);
					slot.unemployed_by_level.resize(3);
					slot.vacancies_by_level.resize(3);
					slot.unemployment_by_level.resize(kEducationLevels);
					slot.wage_by_level.resize(kEducationLevels);
					slot.income_share.resize(kIncomeLevels);
					labor[k.education] = slot.education;
					labor[k.labor_force_by_level] = slot.labor_force_by_level;
					labor[k.employed_by_level] = slot.employed_by_level;
					labor[k.unemployed_by_level] = slot.unemployed_by_level;
					labor[k.vacancies_by_level] = slot.vacancies_by_level;
					labor[k.unemployment_by_level] = slot.unemployment_by_level;
					labor[k.wage_by_level] = slot.wage_by_level;
					labor[k.income_level_share] = slot.income_share;
					slot.labor_built = true;
				}
				for (int level = 0; level < kEducationLevels; ++level) {
					slot.education[level] = totals.education[level];
					slot.labor_force_by_level[level] =
						totals.labor_force_by_level[level];
					slot.employed_by_level[level] =
						totals.employed_by_level[level];
					slot.unemployed_by_level[level] =
						totals.unemployed_by_level[level];
					slot.vacancies_by_level[level] =
						totals.vacancies_by_level[level];
					slot.unemployment_by_level[level] =
						totals.labor_force_by_level[level] > 1e-9
						? totals.unemployed_by_level[level]
							/ totals.labor_force_by_level[level] : 0.0;
					slot.wage_by_level[level] = totals.wage_weight[level] > 1e-9
						? totals.wage_weighted[level] / totals.wage_weight[level]
						: (ws_.minimum_wages.find(tag) != ws_.minimum_wages.end()
							? std::max(0.0, ws_.minimum_wages.at(tag)) : 0.0);
				}
				const auto minimum = ws_.minimum_wages.find(tag);
				labor[k.minimum_wage] = minimum != ws_.minimum_wages.end()
					? std::max(0.0, minimum->second) : 0.0;
				labor[k.wage_rigidity] = ws_.wage_rigidity;
				for (int level_index = 0; level_index < kIncomeLevels; ++level_index) {
					slot.income_share[level_index] =
						totals.income_population > 1e-9
						? totals.income_share[level_index]
							/ totals.income_population : 0.0;
				}
				labor[k.productivity_index] = totals.income_population > 1e-9
					? totals.productivity_weighted / totals.income_population : 1.0;
			}
			nation[k.labor] = labor;
		}
		cache.nations[index] = nation;
	}
	if (labor_due) {
		cache.labor_values_day = seed_labor ? labor_snapshot_day_ : ws_.day;
	}
	cache.labor_cadence_built = true;
}

} // namespace godot
