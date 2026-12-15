// H1g — save/load por domínio: população por cidade.
//
// Blocos movidos VERBATIM de save_state.cpp (mesmas linhas, mesma ordem de
// escrita de chaves). Qualquer reordenação muda os bytes do save.
#include "save_internal.h"

#include "../cohorts.h"
#include "../sim_constants.h"
#include "../sim_core.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ogs::save {
using namespace detail;

namespace pop {

void write(Dictionary& entry, const City& city, const WorldState& ws,
		const SimCore& core) {
	Dictionary pop = make_object();
	pop["population"] = city.pop.population;
	pop["labor_force"] = city.pop.labor_force;
	pop["employed"] = city.pop.employed;
	pop["unemployed"] = city.pop.unemployed;
	pop["dependents"] = city.pop.dependents;
	pop["wage_income"] = city.pop.wage_income;
	pop["capital_income"] = city.pop.capital_income;
	pop["transfers"] = city.pop.transfers;
	// B2: as folhas do consumo saem pela porta unica de escrita (`Money`).
	money_to_save(pop["taxes"], city.pop.taxes, "cities[*].pop.taxes");
	money_to_save(pop["service_spend"],
		city.pop.service_spend, "cities[*].pop.service_spend");
	money_to_save(pop["disposable"],
		city.pop.disposable, "cities[*].pop.disposable");
	money_to_save(pop["external_income"],
		city.pop.external_income, "cities[*].pop.external_income");
	money_to_save(pop["food_spend"],
		city.pop.food_spend, "cities[*].pop.food_spend");
	pop["consumed"] = city.pop.consumed;
	pop["need"] = city.pop.need;
	pop["satisfaction"] = city.pop.satisfaction;
	// B2: quando os quintis existem, a poupança gravada é a SOMA deles
	// (mesma ordem do load) — o round-trip sem tick fica bit-exato; o
	// escalar é só um cache da soma. A folha é `Money`, pela porta única.
	Money savings_saved = city.pop.savings;
	if (city.pop.strata_ready) {
		savings_saved = household_savings_sum(city.pop);
	}
	money_to_save(pop["savings"], savings_saved, "cities[*].pop.savings");
	// C1 (save v26): salário atrasado a receber (ativo das famílias;
	// não é poupança e não entra em `money_total`). B1: folha `Money`.
	money_to_save(pop["arrears"],
		city.pop.arrears_receivable, "cities[*].pop.arrears");
	Array desired_by_category = make_array();
	Array consumed_by_category = make_array();
	for (int product = 0; product < static_cast<int>(ws.food_products.size()); ++product) {
		desired_by_category.append(city.pop.desired_by_category[product]);
		consumed_by_category.append(city.pop.consumed_by_category[product]);
	}
	pop["desired_by_category"] = desired_by_category;
	pop["consumed_by_category"] = consumed_by_category;
	// F3: estado das necessidades (níveis, duráveis e gasto próprio). Campos
	// aditivos: save v4 anterior continua carregando (default zero).
	Dictionary needs_state = make_object();
	needs_state["level"] = city.pop.needs_level;
	needs_state["satisfaction"] = city.pop.needs_satisfaction;
	needs_state["spend"] = 0.0;
	money_to_save(needs_state["spend"],
		city.pop.needs_spend, "cities[*].pop.needs.spend");
	needs_state["durable_spend"] = city.pop.durable_spend;
	Array level_satisfaction = make_array();
	Array level_want = make_array();
	Array level_consumed = make_array();
	for (int level = 0; level < kMaxNeedsLevels; ++level) {
		level_satisfaction.append(level < static_cast<int>(
			city.pop.level_satisfaction.size()) ? city.pop.level_satisfaction[level] : 0.0);
		level_want.append(level < static_cast<int>(
			city.pop.level_want.size()) ? city.pop.level_want[level] : 0.0);
		level_consumed.append(level < static_cast<int>(
			city.pop.level_consumed.size()) ? city.pop.level_consumed[level] : 0.0);
	}
	needs_state["level_satisfaction"] = level_satisfaction;
	needs_state["level_want"] = level_want;
	needs_state["level_consumed"] = level_consumed;
	Dictionary durable_stock = make_object();
	for (int product = 0; product < ws.products
			&& product < static_cast<int>(city.pop.durable_stock.size()); ++product) {
		if (city.pop.durable_stock[static_cast<std::size_t>(product)] > 0.0) {
			durable_stock[String(core.product_name(product))] =
				city.pop.durable_stock[static_cast<std::size_t>(product)];
		}
	}
	needs_state["durable_stock"] = durable_stock;
	pop["needs"] = needs_state;
	// B1 (save v16): coortes etárias (5 faixas) e os pesos de referência de
	// saúde/educação do dia da semeadura. Array vazio = cidade sem estrutura
	// nacional (perfil paramétrico legado, sem coorte a persistir).
	// R5a: quando as coortes estão prontas, `age_bands` é o VALOR EXATO da
	// memória — que pode estar 1 ulp à frente da projeção das células após a
	// mobilidade de estrato (`sync_people`). Gravar a projeção recalculada e
	// restaurá-la no load fazia o próximo tick divergir do caminho direto.
	const bool cohorts_ready = city.pop.cohorts_ready
		&& city.pop.cohorts.size() == static_cast<std::size_t>(kCohortCells);
	Array age_bands = make_array();
	if (city.pop.demography_ready) {
		for (int band = 0; band < kAgeBands; ++band) {
			age_bands.append(std::max(0.0, city.pop.age_band[band]));
		}
	}
	pop["age_bands"] = age_bands;
	pop["health_weight_ref"] = std::max(0.0, city.pop.health_weight_ref);
	pop["education_weight_ref"] =
		std::max(0.0, city.pop.education_weight_ref);
	// R5a (save v46, aditivo): 40 células × 9 campos. Só existe com a flag
	// `rework.people.cohorts` e fonte demográfica; OFF continua sem a chave e
	// com o save v45 byte a byte.
	if (cohorts_ready) {
		Dictionary cohorts_block = make_object();
		cohorts_block["ready"] = true;
		cohorts_block["bands"] = Array{kCohortBands, kCohortStrata};
		cohorts_block["fields"] = kCohortFields;
		// A poupança da célula é a projeção da poupança do estrato (mesma
		// fórmula do load) — o arquivo fecha o invariante em qualquer leitura.
		std::vector<CohortCell> cohort_view = city.pop.cohorts;
		cohorts::sync_savings(cohort_view, city.pop.stratum_savings);
		Array cells = make_array();
		cells.resize(kCohortCells * kCohortFields);
		for (int band = 0; band < kCohortBands; ++band) {
			for (int stratum = 0; stratum < kCohortStrata; ++stratum) {
				const CohortCell& cell = cohort_view[
					static_cast<std::size_t>(
						cohorts::index(band, stratum))];
				const int base = (band * kCohortStrata + stratum)
					* kCohortFields;
				cells[base + 0] = std::max(0.0, cell.people);
				cells[base + 1] = std::max(0.0, cell.female);
				cells[base + 2] = std::max(0.0, cell.employed);
				cells[base + 3] = std::max(0.0, cell.unemployed);
				cells[base + 4] = std::max(0.0, cell.savings);
				cells[base + 5] = double(cell.edu_years);
				cells[base + 6] = double(cell.hires_ema);
				cells[base + 7] = double(cell.layoffs_ema);
				cells[base + 8] = double(cell.u_rate_ema);
			}
		}
		cohorts_block["cells"] = cells;
		// R5d: demissões de planta pendentes (estado de um dia). Só existe com
		// a flag de emprego; OFF mantém o save do R5c byte a byte.
		if (ws.people_rework.employment) {
			Array pending;
			pending.resize(kEducationLevels);
			for (int level = 0; level < kEducationLevels; ++level) {
				pending[level] = std::max(0.0,
					city.pop.pending_layoffs[level]);
			}
			cohorts_block["pending_layoffs"] = pending;
		}
		pop["cohorts"] = cohorts_block;
	}
	// R5e (save v46, aditivo, SO com a flag de educacao): marcador da semente
	// de `edu_years` e a origem declarada. Como no R5d, o load NAO pode
	// semear escolaridade que a memoria nao tinha (a semeadura e' mensal);
	// `cohorts_ready` aqui e' a MESMA prontidao das celulas. OFF continua o
	// save byte a byte anterior.
	if (ws.people_rework.education) {
		Dictionary education_state = make_object();
		education_state["cohorts_ready"] = cohorts_ready;
		education_state["seeded"] = city.pop.education_seeded;
		education_state["source"] = String(
			city.pop.education_source.c_str());
		pop["education"] = education_state;
	}
	// R5d (save v46, aditivo, SO com a flag de emprego): prontidão das coortes
	// do dia. `labor_day` escolhe o pêndulo × alocação legada por
	// `cohorts_ready`; como a semeadura é mensal (cadência A6), uma cidade
	// pode estar sem células no dia do save. A ausência do bloco `cohorts`
	// sozinha não distingue "ainda não semeou" de "save anterior ao v46" — o
	// marcador é o que o load precisa para NÃO criar estado que a memória não
	// tinha. OFF mantém o save do R5c byte a byte.
	if (ws.people_rework.employment) {
		Dictionary employment_state = make_object();
		employment_state["cohorts_ready"] = cohorts_ready;
		pop["employment"] = employment_state;
	}
	// F7: mercado de trabalho e educação (save v9). Bloco aditivo: os campos
	// de compatibilidade acima continuam iguais.
	Dictionary labor = make_object();
	labor["working_age"] = city.pop.working_age;
	labor["retirees"] = city.pop.retirees;
	labor["students"] = city.pop.students;
	// 15.6-A(f): `children` e' derivado de `age_band[0]`, mas a migracao diaria
	// move a faixa sem re-derivar o escalar (so' o mes demografico o faz). Sem
	// gravar, o load refazia `children` do `age_band` ja' migrado e o
	// `students` do dia seguinte divergia no RT (campo derivado recomputado).
	// Aditivo e SO' com a flag de migracao: save OFF continua byte a byte.
	if (ws.people_rework.migration) {
		labor["children"] = city.pop.children;
	}
	labor["recruit_reserve"] = city.pop.recruit_reserve;
	labor["education"] = Array{city.pop.education[0],
		city.pop.education[1], city.pop.education[2]};
	labor["participation"] = Array{city.pop.participation[0],
		city.pop.participation[1], city.pop.participation[2]};
	labor["labor_force_by_level"] = Array{
		city.pop.labor_force_by_level[0],
		city.pop.labor_force_by_level[1],
		city.pop.labor_force_by_level[2]};
	labor["employed_by_level"] = Array{city.pop.employed_by_level[0],
		city.pop.employed_by_level[1], city.pop.employed_by_level[2]};
	labor["unemployed_by_level"] = Array{
		city.pop.unemployed_by_level[0],
		city.pop.unemployed_by_level[1],
		city.pop.unemployed_by_level[2]};
	labor["vacancies_by_level"] = Array{
		city.pop.vacancies_by_level[0],
		city.pop.vacancies_by_level[1],
		city.pop.vacancies_by_level[2]};
	labor["unfilled_by_level"] = Array{
		city.pop.unfilled_by_level[0],
		city.pop.unfilled_by_level[1],
		city.pop.unfilled_by_level[2]};
	labor["wage_by_level"] = Array{city.pop.wage_by_level[0],
		city.pop.wage_by_level[1], city.pop.wage_by_level[2]};
	Array wage_income_levels = make_array();
	wage_income_levels.resize(kEducationLevels);
	for (int level = 0; level < kEducationLevels; ++level) {
		money_to_save(wage_income_levels[level],
			city.pop.wage_income_by_level[level], "cities[*].pop.labor.wage_income_by_level[*]");
	}
	labor["wage_income_by_level"] = wage_income_levels;
	labor["studying"] = Array{city.pop.studying[0], city.pop.studying[1]};
	labor["income_level"] = city.pop.income_level;
	labor["wage_anchored"] = city.pop.wage_anchored;
	labor["income_level_share"] = Array{city.pop.income_level_share[0],
		city.pop.income_level_share[1], city.pop.income_level_share[2],
		city.pop.income_level_share[3]};
	labor["income_level_by_stratum"] = Array{
		city.pop.stratum_income_level[0],
		city.pop.stratum_income_level[1],
		city.pop.stratum_income_level[2]};
	pop["labor"] = labor;
	// B2 (save v17): cinco quintis de renda. Aditivo — o save anterior
	// migra semeando a proxy do Gini declarado (strata.cpp).
	Dictionary strata = make_object();
	Array strata_income_share = make_array();
	Array strata_people = make_array();
	Array strata_wage_factor = make_array();
	Array strata_capital_share = make_array();
	Array strata_savings = make_array();
	Array strata_debt = make_array();
	Array strata_equity = make_array();
	Array strata_wealth = make_array();
	Array strata_saving_rate = make_array();
	Array strata_net_income = make_array();
	Array strata_rent_paid = make_array();
	Array strata_credit_history = make_array();
	Array strata_level = make_array();
	Array strata_education = make_array();
	Array strata_tenure = make_array();
	Array strata_lifecycle = make_array();
	strata_savings.resize(kIncomeStrata);
	strata_debt.resize(kIncomeStrata);
	for (int s = 0; s < kIncomeStrata; ++s) {
		strata_income_share.append(city.pop.strata_income_share[s]);
		strata_people.append(city.pop.stratum_people[s]);
		strata_wage_factor.append(city.pop.stratum_wage_factor[s]);
		strata_capital_share.append(city.pop.stratum_capital_share[s]);
		money_to_save(strata_savings[s],
			city.pop.stratum_savings[s], "cities[*].pop.strata.savings[*]");
		money_to_save(strata_debt[s],
			city.pop.stratum_debt[s], "cities[*].pop.strata.debt[*]");
		strata_equity.append(city.pop.stratum_equity[s]);
		strata_wealth.append(city.pop.stratum_wealth[s]);
		strata_saving_rate.append(city.pop.stratum_saving_rate[s]);
		strata_net_income.append(city.pop.stratum_net_income[s]);
		strata_rent_paid.append(city.pop.stratum_rent_paid[s]);
		// R7.1 (save v49, aditivo): historico de credito por quintil (0..1).
		strata_credit_history.append(city.pop.stratum_credit_history[s]);
		strata_level.append(city.pop.stratum_level[s]);
		Array education_row = make_array();
		Array tenure_row = make_array();
		for (int e = 0; e < kEducationLevels; ++e) {
			education_row.append(city.pop.stratum_education_mix[s][e]);
		}
		for (int kind = 0; kind < kStrataTenureCount; ++kind) {
			tenure_row.append(city.pop.stratum_tenure[s][kind]);
		}
		strata_education.append(education_row);
		strata_tenure.append(tenure_row);
	}
	for (int band = 0; band < 5; ++band) {
		strata_lifecycle.append(city.pop.lifecycle_saving[band]);
	}
	strata["ready"] = city.pop.strata_ready;
	strata["income_share"] = strata_income_share;
	strata["people"] = strata_people;
	strata["wage_factor"] = strata_wage_factor;
	strata["capital_share"] = strata_capital_share;
	strata["savings"] = strata_savings;
	strata["debt"] = strata_debt;
	strata["equity"] = strata_equity;
	strata["wealth"] = strata_wealth;
	strata["saving_rate"] = strata_saving_rate;
	strata["net_income"] = strata_net_income;
	strata["rent_paid"] = strata_rent_paid;
	strata["credit_history"] = strata_credit_history;
	strata["level"] = strata_level;
	strata["education"] = strata_education;
	strata["tenure"] = strata_tenure;
	strata["lifecycle"] = strata_lifecycle;
	pop["strata"] = strata;
	// B7 (save v22): informalidade, mortalidade e insatisfação (urbano).
	pop["informal"] = save_informal_block(city.pop.informal_share,
		city.pop.informal_labor_share, city.pop.informal_income,
		city.pop.informal_wage_bill, city.pop.informal_service_workers,
		city.pop.informal_service_output, city.pop.informal_service_demand,
		city.pop.informal_service_revenue, city.pop.informal_service_price,
		city.pop.informal_service_share,
		"cities[*].pop.informal.service.revenue");
	// R6c (rework.informality_endogenous, D7): bloco ADITIVO por cidade. So'
	// e' gravado com a flag ON e depois da semeadura: estoque por estrato, as
	// 4 faixas de duracao do fluxo novo, a rampa restante, o ultimo mes e os
	// fluxos do ultimo fechamento. `informal_share` NAO e' gravado (derivado
	// no load). Save OFF nao ganha a chave e continua byte-identico.
	if (ws.informality_endogenous && city.pop.informal_endogenous_ready) {
		Dictionary block;
		block["version"] = 1;
		block["enabled"] = true;
		Array stock = make_array();
		Array bins = make_array();
		for (int s = 0; s < kIncomeStrata; ++s) {
			stock.append(std::max(0.0, city.pop.informal_stock[s]));
			Array row = make_array();
			for (int bin = 0; bin < 4; ++bin) {
				row.append(std::max(0.0,
					city.pop.informal_duration_bins[s][bin]));
			}
			bins.append(row);
		}
		block["informal_stock"] = stock;
		block["duration_bins"] = bins;
		block["ramp_months_left"] = city.pop.informal_ramp_months_left;
		block["last_month"] = city.pop.informal_last_month;
		block["converted_month"] = city.pop.informal_converted_month;
		block["formalized_month"] = city.pop.informal_formalized_month;
		// Desemprego do ultimo sync (derivado do dia). Salvo para o round-trip
		// bit-exato: entre o sync e o fim do dia outra fase pode mexer em U.
		block["unemployed_prev"] = city.pop.informal_unemployed_prev;
		pop["informality_endogenous"] = block;
	}
	// R6d (rework.underemployment, D5): bloco ADITIVO por cidade. So' com a
	// flag ON e depois da primeira matriz gravada: matriz 3x3 (origem -> slot)
	// + marcador `last_day`. Save OFF nao ganha a chave e continua
	// byte-identico. Load antigo/bloco ausente semeia vazio (ninguem marcado).
	if (ws.underemployment && city.pop.underemployment_ready) {
		Dictionary block;
		block["version"] = 1;
		block["enabled"] = true;
		Array matrix = make_array();
		for (int origin = 0; origin < kEducationLevels; ++origin) {
			Array row = make_array();
			for (int slot = 0; slot < kEducationLevels; ++slot) {
				row.append(std::max(0.0, slot < origin
					? city.pop.underemployed_matrix[origin][slot] : 0.0));
			}
			matrix.append(row);
		}
		block["matrix"] = matrix;
		block["last_day"] = city.pop.underemployment_last_day;
		pop["underemployment"] = block;
	}
	pop["mortality"] = save_mortality_block(city.pop.deaths_expected,		city.pop.deaths_total, city.pop.excess_deaths_total,
		city.pop.excess_deaths_famine_total, city.pop.famine_months,
		city.pop.food_price_ref, city.pop.food_inflation_month,
		city.pop.health_access_ref, city.pop.satisfaction_prev);
	pop["dissatisfaction"] = save_dissatisfaction_block(
		city.pop.dissatisfaction, city.pop.dissatisfaction_by_stratum,
		city.pop.dissatisfaction_unemployment, city.pop.dissatisfaction_rent,
		city.pop.dissatisfaction_food, city.pop.dissatisfaction_inflation,
		city.pop.dissatisfaction_informality);
	entry["pop"] = pop;
}

void read(Dictionary& entry, City& city, WorldState& ws,
		SimCore& core, int version) {
	Dictionary pop = entry.get("pop", Dictionary());
	city.pop.population = double(pop.get("population", city.simulation_population));
	// R5a: populacao gravada — usada para validar as margens de estrato e as
	// celulas e para restaurar o caminho legado se o bloco `cohorts` for
	// rejeitado pelo load (o apply_demography troca a populacao pela soma das
	// celulas so quando elas sao a verdade).
	const double saved_population = city.pop.population;
	city.pop.labor_force = double(pop.get("labor_force", 0.0));
	city.pop.employed = double(pop.get("employed", 0.0));
	city.pop.unemployed = double(pop.get("unemployed", 0.0));
	city.pop.dependents = double(pop.get("dependents", 0.0));
	city.pop.wage_income = double(pop.get("wage_income", 0.0));
	city.pop.capital_income = double(pop.get("capital_income", 0.0));
	city.pop.transfers = double(pop.get("transfers", 0.0));
	// B2: única porta de LEITURA de dinheiro no save (v47 = FLOAT em
	// unidades; v48+ = INT em ticks). Recusa = folha zerada, nunca valor
	// inventado.
	const auto read_money = [&](const char* key, const char* path,
			Money& out) {
		if (!money_from_save(pop.get(key, 0), version, path, out)) {
			out = Money{};
		}
	};
	read_money("taxes", "cities[*].pop.taxes", city.pop.taxes);
	read_money("service_spend", "cities[*].pop.service_spend",
		city.pop.service_spend);
	read_money("disposable", "cities[*].pop.disposable",
		city.pop.disposable);
	read_money("external_income", "cities[*].pop.external_income",
		city.pop.external_income);
	read_money("food_spend", "cities[*].pop.food_spend", city.pop.food_spend);
	city.pop.consumed = double(pop.get("consumed", 0.0));
	city.pop.need = double(pop.get("need", 0.0));
	city.pop.satisfaction = double(pop.get("satisfaction", 0.0));
	read_money("savings", "cities[*].pop.savings", city.pop.savings);
	// C1 (save v26): salário atrasado a receber. v25 e anteriores = 0.
	if (version >= 26) {
		if (!money_from_save(pop.get("arrears", 0), version,
				"cities[*].pop.arrears", city.pop.arrears_receivable)) {
			city.pop.arrears_receivable = Money{};
		}
		city.pop.arrears_receivable = std::max(Money{},
			city.pop.arrears_receivable);
	} else {
		city.pop.arrears_receivable = Money{};
	}
	// F3: estado das necessidades (aditivo; save anterior = zero).
	core.init_pop_needs(city.pop);
	Dictionary needs_state = pop.get("needs", Dictionary());
	city.pop.needs_level = int(needs_state.get("level", 0));
	city.pop.needs_satisfaction = double(needs_state.get("satisfaction",
		city.pop.satisfaction));
	city.pop.needs_spend = Money{};
	if (!money_from_save(needs_state.get("spend", 0), version,
			"cities[*].pop.needs.spend", city.pop.needs_spend)) {
		city.pop.needs_spend = Money{};
	}
	city.pop.durable_spend = double(needs_state.get("durable_spend", 0.0));
	Array saved_level_sat = needs_state.get("level_satisfaction", Array());
	Array saved_level_want = needs_state.get("level_want", Array());
	Array saved_level_cons = needs_state.get("level_consumed", Array());
	for (int level = 0; level < kMaxNeedsLevels; ++level) {
		city.pop.level_satisfaction[level] = level < saved_level_sat.size()
			? double(saved_level_sat[level]) : 0.0;
		city.pop.level_want[level] = level < saved_level_want.size()
			? double(saved_level_want[level]) : 0.0;
		city.pop.level_consumed[level] = level < saved_level_cons.size()
			? double(saved_level_cons[level]) : 0.0;
	}
	Dictionary saved_durable = needs_state.get("durable_stock", Dictionary());
	for (int product = 0; product < ws.products
			&& product < static_cast<int>(city.pop.durable_stock.size()); ++product) {
		const String key = String(core.product_name(product));
		if (saved_durable.has(key)) {
			city.pop.durable_stock[static_cast<std::size_t>(product)] =
				std::max(0.0, double(saved_durable[key]));
		}
	}
	// F7: mercado de trabalho e educação (save v9). Save v8 e anteriores não
	// têm o bloco: o perfil é derivado do índice de renda já gravado. A
	// força de trabalho, o emprego e os salários são recalculados pelo
	// mesmo modelo do primeiro dia (migração documentada).
	Dictionary saved_labor = pop.get("labor", Dictionary());
	const bool has_labor = version >= 9 && !saved_labor.is_empty();
	if (!has_labor) {
		core.apply_labor_profile(city);
	} else {
		Pop& labor_pop = city.pop;
		labor_pop.working_age = std::max(0.0,
			double(saved_labor.get("working_age", labor_pop.working_age)));
		labor_pop.retirees = std::max(0.0,
			double(saved_labor.get("retirees", 0.0)));
		labor_pop.students = std::max(0.0,
			double(saved_labor.get("students", 0.0)));
		// 15.6-A(f): restaura o `children` EXATO gravado (pode estar atras do
		// `age_band[0]` depois do fluxo diario de migracao). Sem o campo
		// (save antigo/OFF) mantem o comportamento anterior; com ele, o
		// `students` recomputado logo abaixo usa a mesma memoria do save.
		if (ws.people_rework.migration && saved_labor.has("children")) {
			labor_pop.children = std::max(0.0,
				double(saved_labor.get("children", labor_pop.children)));
		}
		labor_pop.recruit_reserve = std::max(0.0,
			double(saved_labor.get("recruit_reserve", 0.0)));
		const auto read_levels = [&saved_labor](const char* key,
				double* out, int count) {
			const Array values = saved_labor.get(key, Array());
			for (int level = 0; level < count; ++level) {
				out[level] = level < values.size()
					? std::max(0.0, double(values[level])) : out[level];
			}
		};
		read_levels("education", labor_pop.education,
			kEducationLevels);
		read_levels("participation", labor_pop.participation,
			kEducationLevels);
		read_levels("labor_force_by_level", labor_pop.labor_force_by_level,
			kEducationLevels);
		read_levels("employed_by_level", labor_pop.employed_by_level,
			kEducationLevels);
		read_levels("unemployed_by_level", labor_pop.unemployed_by_level,
			kEducationLevels);
		read_levels("vacancies_by_level", labor_pop.vacancies_by_level,
			kEducationLevels);
		// B6: o save JÁ grava `unfilled_by_level` mas o load não o lia — o
		// round-trip sem tick deixava de ser bit-exato (campo derivado que
		// volta do save; o próximo `labor_day` o recalcula).
		read_levels("unfilled_by_level", labor_pop.unfilled_by_level,
			kEducationLevels);
		read_levels("wage_by_level", labor_pop.wage_by_level,
			kEducationLevels);
		// B1: folha por nivel e' `Money`; save antigo (FLOAT de unidades) e
		// v48+ (INT de ticks) passam pela porta unica.
		{
			const Array values = saved_labor.get("wage_income_by_level", Array());
			for (int level = 0; level < kEducationLevels; ++level) {
				const std::string path =
					"cities[*].pop.labor.wage_income_by_level["
					+ std::to_string(level) + "]";
				if (level < values.size()) {
					if (!money_from_save(values[level], version, path,
							labor_pop.wage_income_by_level[level])) {
						labor_pop.wage_income_by_level[level] = Money{};
					}
				} else {
					labor_pop.wage_income_by_level[level] = Money{};
				}
			}
		}
		read_levels("studying", labor_pop.studying,
			kEducationLevels - 1);
		// B1: `students` é a POP fora da força em formação — crianças
		// (coorte 0-14) + quem estuda (ver apply_labor_profile/labor_day).
		labor_pop.students = labor_pop.children + labor_pop.studying[0]
			+ labor_pop.studying[1];
		labor_pop.income_level = std::clamp(
			int(saved_labor.get("income_level", 1)), 0, 3);
		// F7 calibração: blocos aditivos. Save anterior ao calibração (v9
		// sem eles) cai no nível único e mantém o salário carregado como
		// histórico (wage_anchored = true, com inércia).
		const bool has_strata = saved_labor.has("income_level_by_stratum");
		if (has_strata) {
			const Array strata = saved_labor.get("income_level_by_stratum", Array());
			for (int stratum = 0; stratum < kEducationLevels; ++stratum) {
				labor_pop.stratum_income_level[stratum] = stratum < strata.size()
					? std::clamp(int(strata[stratum]), 0, 3)
					: labor_pop.income_level;
			}
		} else {
			for (int stratum = 0; stratum < kEducationLevels; ++stratum) {
				labor_pop.stratum_income_level[stratum] = labor_pop.income_level;
			}
		}
		const Array share = saved_labor.get("income_level_share", Array());
		for (int level_index = 0; level_index < kIncomeLevels; ++level_index) {
			labor_pop.income_level_share[level_index] = level_index < share.size()
				? std::clamp(double(share[level_index]), 0.0, 1.0) : 0.0;
		}
		if (share.is_empty()) {
			labor_pop.income_level_share[labor_pop.income_level] = 1.0;
		}
		labor_pop.wage_anchored = bool(saved_labor.get("wage_anchored", true));
		labor_pop.labor_force = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			labor_pop.labor_force +=
				labor_pop.labor_force_by_level[level];
		}
		labor_pop.employed = 0.0;
		labor_pop.unemployed = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			labor_pop.employed += labor_pop.employed_by_level[level];
			labor_pop.unemployed += labor_pop.unemployed_by_level[level];
		}
		labor_pop.wage_income = 0.0;
		for (int level = 0; level < kEducationLevels; ++level) {
			labor_pop.wage_income +=
				labor_pop.wage_income_by_level[level].to_units_double();
		}
		labor_pop.dependents = std::max(0.0,
			city.pop.population - labor_pop.labor_force);
	}
	// B1 (save v16): coortes etárias, DEPOIS do bloco de trabalho. O save v16
	// restaura as bandas e reaplica o que é derivado delas (idade ativa,
	// crianças, fatores de saúde/educação). O v15 e anteriores não têm as
	// bandas: são semeadas da estrutura nacional e a escolaridade guardada é
	// reescalada pela razão da idade ativa, para o perfil paramétrico antigo
	// não ficar inconsistente com as coortes até o primeiro mês. Sem dado
	// para a nação, a cidade fica no perfil paramétrico legado.
	double saved_age_values[kAgeBands] = {};
	bool has_saved_age_values = false;
	// R5a: as margens de estrato são lidas aqui ANTES da semeadura derivada
	// (v45→v46) e do `apply_demography`; o bloco `strata` completo continua
	// sendo lido na posição original (mesmos valores, sem reordenar a escrita).
	// A validação do estrato (§2.1: Σ people == population) só invalida o
	// estrato com a flag de coortes ligada — o caminho OFF continua intocado.
	bool legacy_strata_ok = false;
	if (version >= 17) {
		const Dictionary early_strata = pop.get("strata", Dictionary());
		if (!early_strata.is_empty()) {
			const Array early_people = early_strata.get("people", Array());
			const Array early_savings = early_strata.get("savings", Array());
			for (int s = 0; s < kIncomeStrata; ++s) {
				if (s < early_people.size()) {
					city.pop.stratum_people[s] =
						std::max(0.0, double(early_people[s]));
				}
				if (s < early_savings.size()) {
					const std::string path =
						"cities[*].pop.strata.savings["
						+ std::to_string(s) + "]";
					if (!money_from_save(early_savings[s], version, path,
							city.pop.stratum_savings[s])) {
						city.pop.stratum_savings[s] = Money{};
					}
				}
			}
			city.pop.strata_ready = bool(early_strata.get("ready", true));
			double strata_people_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				strata_people_total += city.pop.stratum_people[s];
			}
			legacy_strata_ok = city.pop.strata_ready
				&& (saved_population <= 0.0
					? strata_people_total <= 1e-12
					: strata_people_total > 1.0e-12
						&& std::fabs(strata_people_total - saved_population)
							<= 1e-6 * std::max(1.0, saved_population));
			if (ws.people_rework.cohorts && !legacy_strata_ok) {
				// Margens de estrato que não fecham com a população não podem
				// semear células: o pool fica no caminho legado (nada inventado).
				city.pop.strata_ready = false;
			}
		}
	}
	// R5a (save v46): bloco aditivo `cohorts`. O layout é VERIFICADO
	// (`bands == [8,5]`, `fields == 9`, `cells == 360`); qualquer outro valor é
	// erro de load — o pool cai no caminho legado, sem interpretação parcial.
	// A coerência com as chaves antigas (`age_bands`) também é checada.
	// R5d: bloco `employment` (só existe com a flag de emprego no save). Ele
	// diz se o pool TINHA células no dia — o load não pode semeá-las.
	bool employment_marker = false;
	bool employment_cohorts_ready = false;
	if (version >= 46) {
		const Dictionary employment_state =
			pop.get("employment", Dictionary());
		if (!employment_state.is_empty()) {
			employment_marker = true;
			employment_cohorts_ready =
				bool(employment_state.get("cohorts_ready", false));
		}
	}
	// R5e: marcador proprio da escolaridade (bloco aditivo, so' com a flag).
	// `cohorts_ready` e' a mesma prontidao das celulas; `seeded`/`source`
	// dizem se `edu_years` ja' foi semeado na memoria. Os dois marcadores
	// (emprego e educacao) precisam concordar quando coexistem.
	bool education_marker = false;
	bool education_cohorts_ready = false;
	bool marker_education_seeded = false;
	std::string marker_education_source;
	if (version >= 46) {
		const Dictionary education_state =
			pop.get("education", Dictionary());
		if (!education_state.is_empty()) {
			education_marker = true;
			education_cohorts_ready =
				bool(education_state.get("cohorts_ready", false));
			marker_education_seeded =
				bool(education_state.get("seeded", false));
			const String source = String(
				education_state.get("source", String()));
			marker_education_source =
				std::string(source.utf8().get_data());
		}
	}
	bool marker_cohorts_ready = employment_marker
		? employment_cohorts_ready : education_cohorts_ready;
	if (employment_marker && education_marker
			&& employment_cohorts_ready != education_cohorts_ready) {
		++ws.cohorts_load_errors;
	}
	bool saved_cells_ok = false;
	if (version >= 46) {
		const Dictionary block = pop.get("cohorts", Dictionary());
		if (!block.is_empty() && bool(block.get("ready", false))) {
			const Array bands = block.get("bands", Array());
			const Array cells = block.get("cells", Array());
			const bool layout_ok = bands.size() == 2
				&& int(bands[0]) == kCohortBands
				&& int(bands[1]) == kCohortStrata
				&& int(block.get("fields", 0)) == kCohortFields
				&& cells.size() == kCohortCells * kCohortFields;
			if (layout_ok) {
				city.pop.cohorts.assign(kCohortCells, CohortCell{});
				for (int band = 0; band < kCohortBands; ++band) {
					for (int stratum = 0; stratum < kCohortStrata;
							++stratum) {
						const int base = (band * kCohortStrata + stratum)
							* kCohortFields;
						CohortCell& cell = city.pop.cohorts[
							static_cast<std::size_t>(
								cohorts::index(band, stratum))];
						cell.people = std::max(0.0, double(cells[base + 0]));
						cell.female = std::max(0.0, double(cells[base + 1]));
						cell.employed = std::max(0.0,
							double(cells[base + 2]));
						cell.unemployed = std::max(0.0,
							double(cells[base + 3]));
						cell.savings = std::max(0.0, double(cells[base + 4]));
						cell.edu_years = float(double(cells[base + 5]));
						cell.hires_ema = float(double(cells[base + 6]));
						cell.layoffs_ema = float(double(cells[base + 7]));
						cell.u_rate_ema = float(double(cells[base + 8]));
					}
				}
				// R5d: demissões de planta pendentes (uma vez, no próximo
				// labor_day). Ausente = 0 (save do R5c ou flag OFF).
				for (int level = 0; level < kEducationLevels; ++level) {
					city.pop.pending_layoffs[level] = 0.0;
				}
				const Array pending = block.get("pending_layoffs", Array());
				if (pending.size() == kEducationLevels) {
					for (int level = 0; level < kEducationLevels; ++level) {
						city.pop.pending_layoffs[level] = std::max(0.0,
							double(pending[level]));
					}
				}
				saved_cells_ok = true;
			} else {
				++ws.cohorts_load_errors;
			}
			// §3.2.1: `ready` exige Σ people == population (≤ 1e-9 relativo) e
			// nenhuma celula com mais mulheres que pessoas. Divergencia = bloco
			// inconsistente (erro de load, sem correcao silenciosa).
			if (saved_cells_ok) {
				double cells_total = 0.0;
				bool female_ok = true;
				for (const CohortCell& cell : city.pop.cohorts) {
					cells_total += cell.people;
					if (cell.female > cell.people + 1e-9) {
						female_ok = false;
						break;
					}
				}
				const bool population_ok = saved_population <= 0.0
					|| std::fabs(cells_total - saved_population)
						<= 1e-9 * std::max(1.0, saved_population);
				if (!female_ok || !population_ok) {
					saved_cells_ok = false;
					++ws.cohorts_load_errors;
					city.pop.cohorts.clear();
				}
			}
		}
	}
	{
		const Array saved_age_bands = pop.get("age_bands", Array());
		double age_total = 0.0;
		const bool has_age_bands = version >= 16
			&& saved_age_bands.size() >= kAgeBands;
		for (int band = 0; band < kAgeBands && has_age_bands; ++band) {
			saved_age_values[band] =
				std::max(0.0, double(saved_age_bands[band]));
			age_total += saved_age_values[band];
		}
		has_saved_age_values = has_age_bands && age_total > 0.0;
		// A idade do save de 8 faixas precisa bater com a projeção das
		// células (≤ 1e-9 relativo); divergência = erro de load.
		if (saved_cells_ok && has_saved_age_values) {
			double projected[kAgeBands];
			cohorts::project_age_bands(city.pop.cohorts, projected);
			for (int band = 0; band < kAgeBands; ++band) {
				const double tolerance =
					1e-9 * std::max(1.0, saved_age_values[band]);
				if (std::fabs(projected[band] - saved_age_values[band])
						> tolerance) {
					saved_cells_ok = false;
					break;
				}
			}
			if (!saved_cells_ok) {
				++ws.cohorts_load_errors;
				city.pop.cohorts.clear();
			}
		}
		city.pop.cohorts_ready = saved_cells_ok;
		// R5e: o marcador da escolaridade e' a verdade da semente; sem o
		// bloco (save anterior ao R5e) a flag ON migra no proximo passo.
		city.pop.education_seeded = education_marker
			? marker_education_seeded : false;
		city.pop.education_source = education_marker
			? marker_education_source : std::string();
		// R5d/R5e: qualquer marcador presente e o bloco `cohorts` têm de
		// concordar; divergência é erro de load (sem interpretação parcial
		// nem correção silenciosa do estado).
		const bool marker_present = employment_marker || education_marker;
		if (marker_present && marker_cohorts_ready != saved_cells_ok) {
			++ws.cohorts_load_errors;
		}
		if (has_saved_age_values) {
			city.pop.health_weight_ref = std::max(0.0,
				double(pop.get("health_weight_ref", 0.0)));
			city.pop.education_weight_ref = std::max(0.0,
				double(pop.get("education_weight_ref", 0.0)));
			// `demography_ready` ANTES da derivacao/apply: a semeadura das
			// coortes exige o perfil etario pronto (§3.2 regra 1).
			city.pop.demography_ready = true;
			if (city.pop.cohorts_ready) {
				// v46 com células: as FAIXAS GRAVADAS são o estado EXATO da
				// memória e já batem com as células (≤ 1e-9). Elas não são
				// reescritas pela projeção: `sync_people` (mobilidade de
				// estrato) deixa as células 1 ulp à frente do `age_band`, e o
				// load precisa devolver exatamente o que o caminho direto tem.
				// `apply_demography(..., false)` recalcula só os derivados NÃO
				// gravados (crianças, fatores de saúde/educação) a partir das
				// faixas restauradas; os escalares gravados são restaurados do
				// documento em seguida.
				for (int band = 0; band < kAgeBands; ++band) {
					city.pop.age_band[band] = saved_age_values[band];
				}
				const double saved_population_value = city.pop.population;
				const double saved_simulation = city.simulation_population;
				const double saved_working_age = std::max(0.0,
					double(saved_labor.get("working_age",
						city.pop.working_age)));
				const double saved_retirees = std::max(0.0,
					double(saved_labor.get("retirees", city.pop.retirees)));
				const double saved_students = std::max(0.0,
					double(saved_labor.get("students", city.pop.students)));
				const double saved_recruit = std::max(0.0,
					double(saved_labor.get("recruit_reserve",
						city.pop.recruit_reserve)));
				const double saved_dependents = std::max(0.0,
					double(saved_labor.get("dependents",
						city.pop.dependents)));
				core.apply_demography(city, false, false);
				city.pop.population = saved_population_value;
				city.simulation_population = saved_simulation;
				city.pop.working_age = saved_working_age;
				city.pop.retirees = saved_retirees;
				city.pop.students = saved_students;
				// 15.6-A(f): mesmo motivo do bloco acima — o
				// `apply_demography` refez `children` do `age_band`; devolve o
				// escalar gravado para o proximo `labor_day` partir da mesma
				// memoria do save.
				if (ws.people_rework.migration && saved_labor.has("children")) {
					city.pop.children = std::max(0.0,
						double(saved_labor.get("children",
							city.pop.children)));
				}
				city.pop.recruit_reserve = saved_recruit;
				city.pop.dependents = saved_dependents;
			} else {
				for (int band = 0; band < kAgeBands; ++band) {
					city.pop.age_band[band] = saved_age_values[band];
				}
				// R5d: com o bloco `employment` (flag de emprego no save) o
				// estado de prontidão vem do DOCUMENTO. Pool sem células no
				// save = pool sem células na memória: o load NÃO semeia (a
				// cadência mensal do caminho direto semeia no mesmo dia nos
				// dois braços). Só save antigo (sem o bloco) migra aqui.
				const bool allow_seed = !marker_present;
				if (ws.people_rework.cohorts && legacy_strata_ok && allow_seed) {
					// v45→v46 (e bloco de celulas rejeitado): as 40 celulas
					// nascem das margens GRAVADAS (`age_band[5]` ×
					// `stratum_people[5]`), com as razoes do dado de 8 faixas.
					// Nada e' inventado para tras.
					core.seed_cohorts_from_legacy(city);
				}
				core.apply_demography(city, true, allow_seed);
				if (marker_present) {
					// Sem células, `apply_demography` recalcula os escalares
					// pelas faixas (pode mover 1 ulp) e trocaria a população
					// pela soma. Devolve os valores GRAVADOS da memória.
					city.pop.population = saved_population;
					city.simulation_population = std::max(0.0, saved_population);
					city.pop.working_age = std::max(0.0,
						double(saved_labor.get("working_age",
							city.pop.working_age)));
					city.pop.retirees = std::max(0.0,
						double(saved_labor.get("retirees", city.pop.retirees)));
					city.pop.students = std::max(0.0,
						double(saved_labor.get("students", city.pop.students)));
					// 15.6-A(f): o `apply_demography` acima refez `children`
					// do `age_band`; o valor gravado e' a memoria do save.
					if (ws.people_rework.migration
							&& saved_labor.has("children")) {
						city.pop.children = std::max(0.0,
							double(saved_labor.get("children",
								city.pop.children)));
					}
					city.pop.recruit_reserve = std::max(0.0,
						double(saved_labor.get("recruit_reserve",
							city.pop.recruit_reserve)));
					city.pop.dependents = std::max(0.0,
						double(pop.get("dependents", city.pop.dependents)));
				} else {
					// O bloco de trabalho acima montou `students` antes de as
					// coortes existirem (`children` ainda 0). Recalcula aqui
					// para o status logo após o load e um save sem tick
					// fecharem exato.
					// 15.6-A(f): usa o `children` GRAVADO (o `age_band` ja'
					// migrou); sem o campo, o derivado abaixo.
					if (ws.people_rework.migration
							&& saved_labor.has("children")) {
						city.pop.children = std::max(0.0,
							double(saved_labor.get("children",
								city.pop.children)));
					}
					city.pop.students = city.pop.children
						+ city.pop.studying[0] + city.pop.studying[1];
					city.pop.dependents = std::max(0.0,
						city.pop.population - city.pop.labor_force);
				}
			}
		} else {
			const double old_working = std::max(0.0, city.pop.working_age);
			core.seed_demography(city);
			if (city.pop.demography_ready) {
				const double new_working = city.pop.age_band[1]
					+ city.pop.age_band[2] + city.pop.age_band[3];
				const double ratio = old_working > 1e-6
					? std::clamp(new_working / old_working, 0.5, 2.0) : 1.0;
				for (int level = 0; level < kEducationLevels; ++level) {
					city.pop.education[level] *= ratio;
				}
				for (int track = 0; track < kEducationLevels - 1; ++track) {
					city.pop.studying[track] *= ratio;
				}
				core.apply_demography(city);
				city.pop.labor_force = 0.0;
				city.pop.employed = 0.0;
				city.pop.unemployed = 0.0;
				for (int level = 0; level < kEducationLevels; ++level) {
					const double studying = level < kEducationLevels - 1
						? city.pop.studying[level] : 0.0;
					city.pop.labor_force_by_level[level] = std::max(0.0,
						city.pop.education[level]
							* city.pop.participation[level] - studying);
					city.pop.employed_by_level[level] = std::min(
						city.pop.employed_by_level[level],
						city.pop.labor_force_by_level[level]);
					city.pop.unemployed_by_level[level] = std::max(0.0,
						city.pop.labor_force_by_level[level]
							- city.pop.employed_by_level[level]);
					city.pop.labor_force +=
						city.pop.labor_force_by_level[level];
					city.pop.employed += city.pop.employed_by_level[level];
					city.pop.unemployed += city.pop.unemployed_by_level[level];
				}
				city.pop.students = city.pop.children
					+ city.pop.studying[0] + city.pop.studying[1];
				city.pop.dependents = std::max(0.0,
					city.pop.population - city.pop.labor_force);
			}
		}
	}
	// B2 (save v17): cinco quintis de renda. Save v16 e anteriores não têm
	// o bloco: a semeadura acontece no FIM do load (depois do bloco
	// `urban`, para a posse de moradia já estar carregada) com a proxy do
	// Gini declarado. A poupança escalar existente é repartida pela renda.
	const Dictionary saved_strata = pop.get("strata", Dictionary());
	// R7.1 (save v49, aditivo): campo ausente no load (save v48 ou antigo)
	// recebe o default neutro 0.5 ("sem historico"). Derivado da memoria; nunca
	// inventa valor para tras.
	for (int s = 0; s < kIncomeStrata; ++s) {
		city.pop.stratum_credit_history[s] = 0.5;
	}
	if (version >= 17 && !saved_strata.is_empty()) {
		const auto read_strata = [&saved_strata](const char* key,
				double* out) {
			const Array values = saved_strata.get(key, Array());
			for (int s = 0; s < kIncomeStrata; ++s) {
				if (s < values.size()) {
					out[s] = std::max(0.0, double(values[s]));
				}
			}
		};
		read_strata("income_share", city.pop.strata_income_share);
		read_strata("people", city.pop.stratum_people);
		read_strata("wage_factor", city.pop.stratum_wage_factor);
		read_strata("capital_share", city.pop.stratum_capital_share);
		{
			const Array savings = saved_strata.get("savings", Array());
			const Array debt = saved_strata.get("debt", Array());
			for (int s = 0; s < kIncomeStrata; ++s) {
				const std::string savings_path =
					"cities[*].pop.strata.savings[" + std::to_string(s) + "]";
				const std::string debt_path =
					"cities[*].pop.strata.debt[" + std::to_string(s) + "]";
				if (s < savings.size()) {
					if (!money_from_save(savings[s], version, savings_path,
							city.pop.stratum_savings[s])) {
						city.pop.stratum_savings[s] = Money{};
					}
				}
				if (s < debt.size()) {
					if (!money_from_save(debt[s], version, debt_path,
							city.pop.stratum_debt[s])) {
						city.pop.stratum_debt[s] = Money{};
					}
				}
			}
		}
		read_strata("equity", city.pop.stratum_equity);
		read_strata("wealth", city.pop.stratum_wealth);
		read_strata("saving_rate", city.pop.stratum_saving_rate);
		read_strata("net_income", city.pop.stratum_net_income);
		read_strata("rent_paid", city.pop.stratum_rent_paid);
		// R7.1 (save v49): historico de credito por quintil, clampado em 0..1.
		// Ausente/ilegivel mantem o default 0.5 semeado acima.
		const Array credit_history =
			saved_strata.get("credit_history", Array());
		for (int s = 0; s < kIncomeStrata
				&& s < credit_history.size(); ++s) {
			const double value = double(credit_history[s]);
			city.pop.stratum_credit_history[s] = std::isfinite(value)
				? std::clamp(value, 0.0, 1.0) : 0.5;
		}
		const Array levels = saved_strata.get("level", Array());
		for (int s = 0; s < kIncomeStrata; ++s) {
			city.pop.stratum_level[s] = s < levels.size()
				? std::clamp(int(levels[s]), 0, kIncomeLevels - 1) : 0;
		}
		const Array education = saved_strata.get("education", Array());
		for (int s = 0; s < kIncomeStrata && s < education.size(); ++s) {
			if (education[s].get_type() != Variant::ARRAY) {
				continue;
			}
			const Array row = education[s];
			for (int e = 0; e < kEducationLevels && e < row.size(); ++e) {
				city.pop.stratum_education_mix[s][e] =
					std::max(0.0, double(row[e]));
			}
		}
		const Array tenure = saved_strata.get("tenure", Array());
		for (int s = 0; s < kIncomeStrata && s < tenure.size(); ++s) {
			if (tenure[s].get_type() != Variant::ARRAY) {
				continue;
			}
			const Array row = tenure[s];
			for (int kind = 0; kind < kStrataTenureCount
					&& kind < row.size(); ++kind) {
				city.pop.stratum_tenure[s][kind] =
					std::max(0.0, double(row[kind]));
			}
		}
		const Array lifecycle = saved_strata.get("lifecycle", Array());
		for (int band = 0; band < 5 && band < lifecycle.size(); ++band) {
			city.pop.lifecycle_saving[band] =
				std::max(0.0, double(lifecycle[band]));
		}
		city.pop.strata_ready = bool(saved_strata.get("ready", true));
		// R5a: com a flag de coortes ligada, margens de estrato que nao fecham
		// com a populacao nao valem (Σ stratum_people == population, §2.1).
		// Sem a flag o comportamento e' exatamente o anterior.
		if (city.pop.strata_ready && ws.people_rework.cohorts) {
			double strata_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				strata_total += city.pop.stratum_people[s];
			}
			const bool strata_ok = city.pop.population <= 0.0
				? strata_total <= 1e-12
				: strata_total > 1.0e-12
					&& std::fabs(strata_total - city.pop.population)
						<= 1e-6 * std::max(1.0, city.pop.population);
			if (!strata_ok) {
				city.pop.strata_ready = false;
			}
		}
		// O escalar da cidade É a soma dos quintis (round-trip exato).
		if (city.pop.strata_ready) {
			city.pop.savings = household_savings_sum(city.pop);
		}
		// R5a: com as células prontas, as margens de estrato do save precisam
		// bater com a projeção delas (≤ 1e-9 relativo). Divergência = bloco
		// inconsistente: o pool volta ao caminho legado das chaves antigas.
		if (city.pop.cohorts_ready) {
			double projected[kIncomeStrata];
			cohorts::project_strata(city.pop.cohorts, projected);
			bool coherent = true;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double tolerance = 1e-9 * std::max(1.0,
					city.pop.stratum_people[s]);
				if (std::fabs(projected[s] - city.pop.stratum_people[s])
						> tolerance) {
					coherent = false;
					break;
				}
			}
			if (coherent) {
				// A poupança da célula é a projeção da poupança do estrato
				// (mesma fórmula da escrita) — round-trip bit-exato.
				cohorts::sync_savings(city.pop.cohorts,
					city.pop.stratum_savings);
			} else {
				++ws.cohorts_load_errors;
				city.pop.cohorts.clear();
				city.pop.cohorts_ready = false;
				if (has_saved_age_values) {
					for (int band = 0; band < kAgeBands; ++band) {
						city.pop.age_band[band] = saved_age_values[band];
					}
					core.apply_demography(city);
					city.pop.population = saved_population;
					city.simulation_population = std::max(0.0,
						saved_population);
					// 15.6-A(f): devolve o `children` gravado (ou o derivado,
					// num save sem o campo) antes de recomputar `students`.
					if (ws.people_rework.migration
							&& saved_labor.has("children")) {
						city.pop.children = std::max(0.0,
							double(saved_labor.get("children",
								city.pop.children)));
					}
					city.pop.students = city.pop.children
						+ city.pop.studying[0] + city.pop.studying[1];
					city.pop.dependents = std::max(0.0,
						city.pop.population - city.pop.labor_force);
				}
			}
		}
	}
	// R5a (v45 → v46): o save antigo não tem células. Com a flag ON e as
	// margens de 5 faixas × estrato carregadas, deriva as 40 células pelas
	// razões do dado de 8 faixas (nada é inventado para trás; edu = -1).
	// É o caso de um save < v16 (sem `age_bands` no arquivo): a derivação roda
	// depois da semeadura de demografia, já com o perfil pronto.
	if (version < 46 && ws.people_rework.cohorts
			&& city.pop.cohorts_ready == false
			&& city.pop.demography_ready && city.pop.strata_ready) {
		core.seed_cohorts_from_legacy(city);
		if (city.pop.cohorts_ready) {
			core.apply_demography(city);
			city.pop.savings = household_savings_sum(city.pop);
			cohorts::sync_savings(city.pop.cohorts,
				city.pop.stratum_savings);
		}
	}
	// B7 (save v22): informalidade, mortalidade e insatisfação (urbano).
	// v21 e anteriores migram depois (segunda passada, com o dado da nação).
	if (version >= 22) {
		load_informal_block(pop.get("informal", Dictionary()), version,
			city.pop.informal_share, city.pop.informal_labor_share,
			city.pop.informal_income, city.pop.informal_wage_bill,
			city.pop.informal_service_workers, city.pop.informal_service_output,
			city.pop.informal_service_demand, city.pop.informal_service_revenue,
			city.pop.informal_service_price, city.pop.informal_service_share,
			"cities[*].pop.informal.service.revenue");
		load_mortality_block(pop.get("mortality", Dictionary()),
			city.pop.deaths_expected, city.pop.deaths_total,
			city.pop.excess_deaths_total, city.pop.excess_deaths_famine_total,
			city.pop.famine_months, city.pop.food_price_ref,
			city.pop.food_inflation_month, city.pop.health_access_ref,
			city.pop.satisfaction_prev);
		load_dissatisfaction_block(pop.get("dissatisfaction", Dictionary()),
			city.pop.dissatisfaction, city.pop.dissatisfaction_by_stratum,
			city.pop.dissatisfaction_unemployment, city.pop.dissatisfaction_rent,
			city.pop.dissatisfaction_food, city.pop.dissatisfaction_inflation,
			city.pop.dissatisfaction_informality);
		city.pop.informality_seeded = true;
	}
	// R6c (rework.informality_endogenous, D7): estado ADITIVO. Com o bloco,
	// le e NUNCA re-semeia; sem o bloco, o marcador fica falso e o load (fim de
	// `from_value`) semeia pela rampa com o estado CORRENTE (dia 0 = estado
	// atual). O save OFF ignora a chave.
	city.pop.informal_endogenous_ready = false;
	city.pop.informal_ramp_months_left = 0;
	city.pop.informal_last_month = -1;
	city.pop.informal_converted_month = 0.0;
	city.pop.informal_formalized_month = 0.0;
	city.pop.informal_unemployed_prev = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		city.pop.informal_stock[s] = 0.0;
		for (int bin = 0; bin < 4; ++bin) {
			city.pop.informal_duration_bins[s][bin] = 0.0;
		}
	}
	if (ws.informality_endogenous) {
		const Variant found = pop.get("informality_endogenous", Variant());
		if (found.get_type() == Variant::DICTIONARY) {
			const Dictionary block = found;
			const Array stock = block.get("informal_stock", Array());
			for (int s = 0; s < kIncomeStrata && s < stock.size(); ++s) {
				const double value = double(stock[s]);
				city.pop.informal_stock[s] =
					std::isfinite(value) ? std::max(0.0, value) : 0.0;
			}
			const Array bins = block.get("duration_bins", Array());
			for (int s = 0; s < kIncomeStrata && s < bins.size(); ++s) {
				if (bins[s].get_type() != Variant::ARRAY) {
					continue;
				}
				const Array row = bins[s];
				for (int bin = 0; bin < 4 && bin < row.size(); ++bin) {
					const double value = double(row[bin]);
					city.pop.informal_duration_bins[s][bin] =
						std::isfinite(value) ? std::max(0.0, value) : 0.0;
				}
			}
			city.pop.informal_ramp_months_left = std::clamp(
				int(block.get("ramp_months_left", 0)), 0, 120);
			city.pop.informal_last_month =
				int(block.get("last_month", -1));
			city.pop.informal_converted_month = std::max(0.0,
				double(block.get("converted_month", 0.0)));
			city.pop.informal_formalized_month = std::max(0.0,
				double(block.get("formalized_month", 0.0)));
			city.pop.informal_endogenous_ready =
				bool(block.get("enabled", true))
				&& int(block.get("version", 0)) >= 1;
			city.pop.informal_unemployed_prev = std::max(0.0,
				double(block.get("unemployed_prev",
					city.pop.unemployed)));
			if (city.pop.informal_endogenous_ready) {
				// R5d: `informal_share` DERIVADO do estoque no load e leituras
				// por estrato recomputadas do mesmo estoque. A fonte fecha as
				// duas leituras em `phase_social`, entao o load reproduz o
				// estado salvo sem depender da data do save.
				core.refresh_informality_endogenous_shares(city.pop);
			}
		}
	}
	// R6d (rework.underemployment, D5): estado ADITIVO. Com o bloco, le a
	// matriz 3x3 e NUNCA re-semeia; sem o bloco, o marcador fica falso e o
	// primeiro `labor_day` recomputa a partir da cascata (dia 0 honesto:
	// ninguem marcado). O save OFF ignora a chave.
	city.pop.underemployment_ready = false;
	city.pop.underemployment_last_day = -1;
	city.pop.underemployed = 0.0;
	city.pop.underemployment_rate = 0.0;
	city.pop.underemployment_share_labor_force = 0.0;
	city.pop.underemployed_displaced_today = 0.0;
	city.pop.underemployment_conservation_residual = 0.0;
	city.pop.underemployment_identity_residual = 0.0;
	for (int origin = 0; origin < kEducationLevels; ++origin) {
		city.pop.underemployed_by_origin[origin] = 0.0;
		city.pop.underemployed_by_slot[origin] = 0.0;
		city.pop.underemployed_rate_by_origin[origin] = 0.0;
		city.pop.underemployed_income_gap[origin] = 0.0;
		city.pop.underemployed_avg_slot_wage[origin] = 0.0;
		city.pop.underemployed_promoted_today[origin] = 0.0;
		city.pop.underemployed_reserved_today[origin] = 0.0;
		for (int slot = 0; slot < kEducationLevels; ++slot) {
			city.pop.underemployed_matrix[origin][slot] = 0.0;
		}
	}
	if (ws.underemployment) {
		const Variant found = pop.get("underemployment", Variant());
		if (found.get_type() == Variant::DICTIONARY) {
			const Dictionary block = found;
			const Array matrix = block.get("matrix", Array());
			for (int origin = 0; origin < kEducationLevels
					&& origin < matrix.size(); ++origin) {
				if (matrix[origin].get_type() != Variant::ARRAY) {
					continue;
				}
				const Array row = matrix[origin];
				for (int slot = 0; slot < kEducationLevels
						&& slot < row.size(); ++slot) {
					if (slot >= origin) {
						continue;
					}
					const double value = double(row[slot]);
					city.pop.underemployed_matrix[origin][slot] =
						std::isfinite(value) ? std::max(0.0, value) : 0.0;
				}
			}
			city.pop.underemployment_last_day =
				int(block.get("last_day", -1));
			city.pop.underemployment_ready =
				bool(block.get("enabled", true))
				&& int(block.get("version", 0)) >= 1;
			if (city.pop.underemployment_ready) {
				// Totais/taxas/renda/residuos DERIVADOS da matriz. A matriz
				// persistida e' a fonte; nenhum numero e' re-semeado.
				core.refresh_underemployment(city.pop);
			}
		}
	}
}

void read_categories(const Dictionary& entry, City& city,
		const WorldState& ws) {
	const Dictionary pop = entry.get("pop", Dictionary());
	Array desired_by_category = pop.get("desired_by_category", Array());
	Array consumed_by_category = pop.get("consumed_by_category", Array());
	city.pop.desired_by_category.assign(ws.food_products.size(), 0.0);
	city.pop.consumed_by_category.assign(ws.food_products.size(), 0.0);
	for (int product = 0; product < static_cast<int>(ws.food_products.size()); ++product) {
		city.pop.desired_by_category[product] =
			product < desired_by_category.size()
				? double(desired_by_category[product]) : 0.0;
		city.pop.consumed_by_category[product] =
			product < consumed_by_category.size()
				? double(consumed_by_category[product]) : 0.0;
	}
}

} // namespace pop

} // namespace ogs::save
