// G — agricultura sazonal (D-096): plantio/fertilizante, colheita na janela,
// perda de armazenagem e perecibilidade. Ver docs/economy/agriculture_seasonal.md.
//
// O QUE É DADO (AgricultureService -> WorldState, bloco `definitions`):
//   * área colhida (ha) e rendimento (t/ha) por país/cultura (FAOSTAT QCL);
//   * janelas de plantio/colheita por país/cultura (FAO/JRC/USDA NASS/AH-664);
//   * perda pós-colheita e fatia de armazenagem (APHLIS / FAO 2011);
//   * fertilizante N por cultura (IFA FUBC);
//   * estoque de fim de safra e consumo (USDA PSD) -> estoque inicial;
//   * dias de prateleira dos 12 bens da cadeia (FoodKeeper / FAO INPhO).
//
// O QUE É MODELO DECLARADO (constantes em sim_constants.h, calibráveis):
//   * quanto da perda total incide na entrada (kAgriEntryLossShare);
//   * agravamento da perda por armazém ruim (kAgriStorageLossAggravation);
//   * meia-vida do estoque = prazo de prateleira (kAgriShelfHalfLife);
//   * conversão N -> toneladas do bem `fertilizer` (kAgriFertilizerNContent);
//   * piso de rendimento sem fertilizante (kAgriNoFertilizerYieldFloor);
//   * qualidade do armazém derivada da infra B5 quando não declarada.
//
// REGRA DURA: nenhum preço é formado aqui. A sazonalidade entra pelo VOLUME
// (oferta concentrada na colheita, estoque drenando na entressafra); o preço
// livre é o da D-091/D-092 (prices.cpp).

#include "../../agriculture.h"

#include "../../agriculture_demand.h"
#include "../../efficiency.h"

#include "../../balance.h"
#include "../../monetary.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_core.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace ogs {

namespace {

constexpr int kMonthDays[12] = {
	31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

bool is_leap_year(int year) {
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int month_length(int year, int month) {
	if (month == 2 && is_leap_year(year)) {
		return 29;
	}
	return kMonthDays[std::clamp(month, 1, 12) - 1];
}

// Primeiro dia do ano (doy) de um mês, no ano civil dado (bissexto conta).
int first_doy_of_month(int year, int month) {
	int doy = 1;
	for (int m = 1; m < month; ++m) {
		doy += month_length(year, m);
	}
	return doy;
}

} // namespace

int game_year_days(int year) {
	return is_leap_year(year) ? 366 : 365;
}

GameDate game_date_from_day(int day) {
	GameDate date;
	int remaining = std::max(0, day);
	int year = kAgriStartYear;
	for (;;) {
		const int length = game_year_days(year);
		if (remaining < length) {
			break;
		}
		remaining -= length;
		++year;
	}
	date.year = year;
	date.doy = remaining + 1;
	int month = 1;
	int left = remaining + 1;
	while (month < 12 && left > month_length(year, month)) {
		left -= month_length(year, month);
		++month;
	}
	date.month = month;
	date.day = left;
	return date;
}

bool doy_in_window(int doy, int start, int end) {
	if (start <= 0 || end <= 0) {
		return false;
	}
	if (start <= end) {
		return doy >= start && doy <= end;
	}
	return doy >= start || doy <= end;
}

int window_length(int start, int end) {
	if (start <= 0 || end <= 0) {
		return 0;
	}
	if (start <= end) {
		return end - start + 1;
	}
	// Atravessa o ano: conta no calendário de 365 dias (o bissexto só desloca
	// a posição em um dia; a fração entregue continua monotônica).
	return (365 - start + 1) + end;
}

int window_position(int doy, int start, int end) {
	if (!doy_in_window(doy, start, end)) {
		return -1;
	}
	if (start <= end) {
		return doy - start;
	}
	if (doy >= start) {
		return doy - start;
	}
	return (365 - start + 1) + (doy - 1);
}

int window_start_year(int year, int doy, int start) {
	if (start <= 0) {
		return year;
	}
	return doy >= start ? year : year - 1;
}

// ---------------------------------------------------------------------------
// API de declaração
// ---------------------------------------------------------------------------

void SimCore::set_crop_plan(const std::string& city_id, int product,
		double area_ha, double yield_t_ha,
		const std::vector<CropSeasonPlan>& seasons) {
	if (city_id.empty() || product < 0 || product >= ws_.products) {
		return;
	}
	if (!(area_ha > 0.0) || !(yield_t_ha > 0.0) || seasons.empty()) {
		return;
	}
	const int count = std::min(static_cast<int>(seasons.size()),
		kMaxCropSeasons);
	const std::string key = city_id + "|" + std::to_string(product);
	CropPlan plan;
	plan.city = city_id;
	plan.product = product;
	plan.area_ha = area_ha;
	plan.yield_t_ha = yield_t_ha;
	plan.season_count = 0;
	for (int index = 0; index < count; ++index) {
		const CropSeasonPlan& in = seasons[static_cast<std::size_t>(index)];
		// Janela inválida (mês fora de 1..12 convertido para 0) é descartada:
		// a safra sem os dois extremos não entrega nada.
		if (in.harvest_start_doy <= 0 || in.harvest_end_doy <= 0) {
			continue;
		}
		plan.seasons[plan.season_count] = in;
		++plan.season_count;
	}
	if (plan.season_count == 0) {
		return;
	}
	const auto found = ws_.crop_plan_lookup.find(key);
	if (found != ws_.crop_plan_lookup.end()) {
		// Substitui a DEFINIÇÃO preservando o ESTADO já registrado (o service
		// redeclara o plano no load do jogo; a safra em curso não pode ser
		// reentregue).
		CropPlan& target = ws_.crop_plans[static_cast<std::size_t>(found->second)];
		const int keep = std::min(target.season_count, plan.season_count);
		for (int index = 0; index < keep; ++index) {
			plan.state[index] = target.state[index];
		}
		target = plan;
	} else {
		ws_.crop_plan_lookup.emplace(key,
			static_cast<int>(ws_.crop_plans.size()));
		ws_.crop_plans.push_back(plan);
	}
	ws_.crop_index_ready = false;
}

void SimCore::set_crop_initial_stock(const std::string& city_id, int product,
		double tons) {
	if (product < 0 || product >= ws_.products || tons < 0.0) {
		return;
	}
	City* city = find_city(city_id);
	if (city == nullptr) {
		return;
	}
	city->markets[product].stock = tons;
}

void SimCore::set_crop_loss(int product, double loss_pct,
		double storage_share_pct) {
	if (product < 0 || product >= ws_.products) {
		return;
	}
	const std::size_t size = static_cast<std::size_t>(ws_.products);
	if (ws_.crop_loss_pct.size() < size) {
		ws_.crop_loss_pct.resize(size, 0.0);
		ws_.crop_storage_share_pct.resize(size, -1.0);
	}
	ws_.crop_loss_pct[static_cast<std::size_t>(product)] =
		std::clamp(loss_pct, 0.0, 100.0);
	ws_.crop_storage_share_pct[static_cast<std::size_t>(product)] =
		storage_share_pct < 0.0 ? -1.0 : std::clamp(storage_share_pct, 0.0, 100.0);
}

void SimCore::set_shelf_life(int product, int days) {
	if (product < 0 || product >= ws_.products) {
		return;
	}
	const std::size_t size = static_cast<std::size_t>(ws_.products);
	if (ws_.crop_shelf_days.size() < size) {
		ws_.crop_shelf_days.resize(size, 0);
		ws_.crop_shelf_daily.resize(size, 0.0);
	}
	ws_.crop_shelf_days[static_cast<std::size_t>(product)] =
		std::max(0, days);
	// Fração diária de perda com meia-vida = prazo de prateleira (regra
	// declarada em sim_constants.h). Pré-calculada: o tick não paga pow.
	ws_.crop_shelf_daily[static_cast<std::size_t>(product)] = days > 0
		? 1.0 - std::pow(kAgriShelfHalfLife, 1.0 / static_cast<double>(days))
		: 0.0;
	if (std::find(ws_.agri_chain.begin(), ws_.agri_chain.end(), product)
			== ws_.agri_chain.end()) {
		ws_.agri_chain.push_back(product);
	}
}

void SimCore::set_fertilizer_n(const std::string& city_id, int product,
		double n_kg_ha) {
	if (product < 0 || product >= ws_.products || n_kg_ha < 0.0) {
		return;
	}
	const std::string key = city_id + "|" + std::to_string(product);
	const auto found = ws_.crop_plan_lookup.find(key);
	if (found == ws_.crop_plan_lookup.end()) {
		// Sem plano declarado não há safra para fertilizar: ignorado (o
		// service declara o plano antes do N).
		return;
	}
	ws_.crop_plans[static_cast<std::size_t>(found->second)].n_kg_ha =
		std::min(n_kg_ha, 2000.0);
}

void SimCore::set_storage_quality(const std::string& city_id, double quality) {
	City* city = find_city(city_id);
	if (city == nullptr) {
		return;
	}
	city->storage_quality = std::clamp(quality, 0.0, 1.0);
}

void SimCore::rebuild_crop_indexes() {
	ws_.crop_plan_lookup.clear();
	for (std::size_t index = 0; index < ws_.crop_plans.size(); ++index) {
		CropPlan& plan = ws_.crop_plans[index];
		plan.city_index = -1;
		const auto found = ws_.city_lookup.find(plan.city);
		if (found != ws_.city_lookup.end()) {
			plan.city_index = found->second;
		}
		ws_.crop_plan_lookup[plan.city + "|" + std::to_string(plan.product)] =
			static_cast<int>(index);
	}
	ws_.fertilizer_product = product_index("fertilizer");
	const std::size_t cities = ws_.cities.size();
	const std::size_t products = static_cast<std::size_t>(
		std::max(0, ws_.products));
	ws_.crop_planned.assign(cities * products, 0);
	// Bit de trabalho do dia: zerado aqui; `phase_agriculture` o preenche com o
	// calendário de hoje (fora das janelas a fazenda sazonal não trabalha).
	ws_.crop_working.assign(cities * products, 0);
	for (City& city : ws_.cities) {
		city.agri_seasonal_daily = 0.0;
	}
	for (const CropPlan& plan : ws_.crop_plans) {
		if (plan.city_index < 0 || plan.product < 0
				|| plan.product >= ws_.products) {
			continue;
		}
		ws_.crop_planned[static_cast<std::size_t>(plan.city_index) * products
			+ static_cast<std::size_t>(plan.product)] = 1;
		ws_.cities[static_cast<std::size_t>(plan.city_index)]
			.agri_seasonal_daily += plan.area_ha * plan.area_scale
				* plan.yield_t_ha / 365.0;
	}
	ws_.crop_index_ready = true;
}

std::vector<double> SimCore::agriculture_input_demand() const {
	// §17.16 religado: conta de SEED/DIAGNOSTICO (t/dia anualizada). A
	// demanda diaria real e' a compra em `buy_fertilizer`; esta taxa dimensione
	// a fabrica na fechadura do seed e alimenta o diag dos testes.
	return agriculture_fertilizer_demand(ws_);
}

bool SimCore::crop_planned_at(std::size_t city_index, int product) const {
	if (!ws_.crop_index_ready || product < 0 || product >= ws_.products) {
		return false;
	}
	const std::size_t products = static_cast<std::size_t>(ws_.products);
	const std::size_t at = city_index * products
		+ static_cast<std::size_t>(product);
	if (at >= ws_.crop_planned.size()) {
		return false;
	}
	return ws_.crop_planned[at] != 0;
}

bool SimCore::crop_working_at(std::size_t city_index, int product) const {
	// Par SEM plano sazonal trabalha sempre: as demais construções e a fazenda
	// sem calendário seguem o comportamento anterior, intocado.
	if (!crop_planned_at(city_index, product)) {
		return true;
	}
	const std::size_t products = static_cast<std::size_t>(ws_.products);
	if (products == 0) {
		return true;
	}
	const std::size_t at = city_index * products
		+ static_cast<std::size_t>(product);
	// Plano ativo sem bit do dia (índice recém-criado): não paga equipe cheia
	// sem a evidência do calendário.
	if (at >= ws_.crop_working.size()) {
		return false;
	}
	return ws_.crop_working[at] != 0;
}

bool SimCore::seasonal_offseason_grace(const Building& building) const {
	// R5a — conserto do caso sazonal (sonda `r5a_falencias_diag.md`).
	//
	// A fazenda de trigo de CHL-SAN é lucrativa no ciclo completo (receita
	// 4,22 M, lucro +3,89 M), mas a entressafra dura mais que os 50 dias de
	// `crisis.mothball_days`: ela acumulava `loss_days` no período sem colheita
	// (o custo ocioso de 52,83/dia contra uma safra já vendida), hibernava e
	// era leiloada no 60º dia de manutenção impaga, 14 dias antes da safra
	// seguinte. A regra de hibernação tratava a entressafra como planta morta.
	//
	// Semântica declarada: para a fazenda PRIMÁRIA com ciclo de safra conhecido
	// (plano com janela de colheita e área × rendimento positivos), o relógio
	// de EXECUÇÃO da D-126 não corre fora da janela de colheita — a carência
	// cobre o ciclo até a próxima colheita. A dormência em si continua: a
	// fazenda não emprega (D-096) e o custo ocioso é contabilizado; nada é
	// isentado. Margem declarada = 0 dia: o calendário do plano é a fronteira,
	// e a colheita rearma o relógio sem número inventado. Plantas sem plano
	// (`crop_planned_at` falso) e o período de colheita seguem a regra antiga:
	// uma firma sem safra prometida (zumbi) continua morrendo.
	//
	// Ligado só com a flag do R5a; com `people.cohorts` OFF nada muda.
	if (!ws_.people_rework.cohorts) {
		return false;
	}
	if (building.recipe >= 0 || building.input_product >= 0
			|| building.output_product < 0
			|| building.output_product >= ws_.products) {
		return false;
	}
	const auto found = ws_.crop_plan_lookup.find(
		building.city + "|" + std::to_string(building.output_product));
	if (found == ws_.crop_plan_lookup.end()
			|| found->second < 0
			|| found->second >= static_cast<int>(ws_.crop_plans.size())) {
		return false;
	}
	const CropPlan& plan =
		ws_.crop_plans[static_cast<std::size_t>(found->second)];
	if (plan.season_count <= 0 || !(plan.area_ha > 0.0)
			|| !(plan.yield_t_ha > 0.0)) {
		return false;
	}
	const GameDate today = game_date_from_day(ws_.day);
	for (int index = 0; index < plan.season_count; ++index) {
		const CropSeasonPlan& season = plan.seasons[index];
		if (doy_in_window(today.doy, season.harvest_start_doy,
				season.harvest_end_doy)) {
			return false;  // há venda possível: o relógio corre
		}
	}
	return true;
}

double SimCore::city_storage_quality(const City& city) {
	if (city.storage_quality >= 0.0) {
		return std::clamp(city.storage_quality, 0.0, 1.0);
	}
	// Derivado da infra B5 do estado: cobertura ponderada (estrada/energia/
	// água) normalizada pelo nível máximo, escalada entre o piso e 1,0.
	const double levels[3] = {
		static_cast<double>(city.region.infra_road),
		static_cast<double>(city.region.infra_power),
		static_cast<double>(city.region.infra_water)};
	double coverage = 0.0;
	for (int type = 0; type < 3; ++type) {
		coverage += kAgriStorageQualityWeight[type]
			* std::clamp(levels[type] / kInfraMaxLevel, 0.0, 1.0);
	}
	return std::clamp(kAgriStorageQualityFloor
		+ kAgriStorageQualityGain * coverage, 0.0, 1.0);
}

// ---------------------------------------------------------------------------
// Fase
// ---------------------------------------------------------------------------

namespace {

// Fração de perda agravada pela qualidade do armazém (0..kAgriLossCap).
double aggravated_loss(double fraction, double quality) {
	const double factor = 1.0 + kAgriStorageLossAggravation
		* (1.0 - std::clamp(quality, 0.0, 1.0));
	return std::clamp(fraction * factor, 0.0, kAgriLossCap);
}

} // namespace

double SimCore::crop_standing_value(const std::string& city_id,
		int product, double price) const {
	// D-099: valor da safra AINDA NO CAMPO (e da parcela da colheita em curso
	// ainda não entregue), a preço de mercado. É o ativo que sustenta a
	// carência da fazenda com plano até a próxima colheita: o custo de plantio
	// é capital de giro da lavoura em pé, não prejuízo operacional.
	// Devolve 0 para par sem plano — aí não há safra prometida.
	if (price <= 0.0 || city_id.empty() || product < 0) {
		return 0.0;
	}
	const auto found = ws_.crop_plan_lookup.find(
		city_id + "|" + std::to_string(product));
	if (found == ws_.crop_plan_lookup.end()
			|| found->second < 0
			|| found->second >= static_cast<int>(ws_.crop_plans.size())) {
		return 0.0;
	}
	const CropPlan& plan =
		ws_.crop_plans[static_cast<std::size_t>(found->second)];
	if (plan.season_count <= 0) {
		return 0.0;
	}
	const GameDate today = game_date_from_day(ws_.day);
	double standing_t = 0.0;
	for (int index = 0; index < plan.season_count; ++index) {
		const CropSeasonPlan& season = plan.seasons[index];
		const CropSeasonState& state = plan.state[index];
		const int key = window_start_year(today.year, today.doy,
			season.harvest_start_doy);
		const bool current = state.harvest_year == key;
		const double scale = current ? state.harvest_yield_scale
			: state.yield_scale;
		const double area_scale = current ? state.harvest_area_scale
			: state.planted_area_scale;
		const double delivered = current ? state.delivered_t : 0.0;
		const double expected = plan.area_ha * plan.yield_t_ha
			* std::max(0.0, area_scale)
			* std::max(0.0, season.share) * scale;
		standing_t += std::max(0.0, expected - delivered);
	}
	return standing_t * price;
}

double SimCore::crop_liquidity_factor(const City& city,
		const Building& building, double daily_cost) const {
	// D-099: a folha da fazenda COM plano é a folha que a safra paga. O
	// assalariado semeado para a produção diária anterior à G fica grande
	// demais para a área FAOSTAT (ex.: KEN-MOM/soja, 3.253 vagas para uma
	// lavoura de poucas mil t): a firma pagava mais do que a colheita vale e
	// falia. Aqui o custo do dia é limitado ao valor do ativo da safra
	// (estoque + lavoura em pé, na fatia da firma) rateado em
	// kLossDaysBeforeClose dias. O que não se paga é folha REDUZIDA — dinheiro
	// não é criado; emprego e receita continuam como estão.
	if (daily_cost <= 1e-12 || building.recipe >= 0
			|| building.input_product >= 0 || building.output_product < 0
			|| building.output_product >= ws_.products) {
		return 1.0;
	}
	if (ws_.cities.empty()) {
		return 1.0;
	}
	const std::ptrdiff_t city_offset = &city - ws_.cities.data();
	if (city_offset < 0
			|| city_offset >= static_cast<std::ptrdiff_t>(ws_.cities.size())) {
		return 1.0;
	}
	const std::size_t city_index = static_cast<std::size_t>(city_offset);
	if (!crop_planned_at(city_index, building.output_product)
			|| city_index >= ws_.buildings_by_city.size()) {
		return 1.0;
	}
	// C1: o ativo da lavoura vem do BALANÇO (`balance::marketable_assets`), a
	// mesma conta que a D-099 fazia aqui — a regra provisória passou a ter um
	// único dono. `share` 0 = par sem capacidade: comportamento original (1.0).
	const Market& market = city.markets[building.output_product];
	const double price = std::max(0.0, market.price);
	const double share = balance::firm_production_share(ws_, city_index,
		building);
	if (share <= 0.0) {
		return 1.0;
	}
	const double asset = balance::marketable_assets(ws_, city_index, building,
		price, crop_standing_value(city.id, building.output_product, price));
	// C2b1 (D-104) + D-105 (C2b1-fix) + D-111: o crédito da safra pode custar a
	// TAXA BÁSICA da moeda do país, descontando o ENVELOPE da linha (a
	// capacidade que o ativo da lavoura financia em `kLossDaysBeforeClose`
	// dias), não o caixa. Desde a D-111 o juro é LIGADO por padrão
	// (`WorldState::harvest_credit_rate`): o valor cobrado vai ao banco público
	// da nação (C4). O A/B de 365 d desliga/liga por `set_balance`. Taxa 0
	// (nação sem moeda no estado) devolve o comportamento original da D-099.
	const double policy_rate = ws_.harvest_credit_rate
		? monetary::rate_for_nation(ws_, city.nation) : 0.0;
	const double credit_span_years = double(kLossDaysBeforeClose) / 365.0;
	const double cap = asset / (double(kLossDaysBeforeClose)
		* (1.0 + policy_rate * credit_span_years));
	if (daily_cost <= cap) {
		return 1.0;
	}
	return std::clamp(cap / daily_cost, 0.0, 1.0);
}

void SimCore::phase_agriculture() {
	OGS_SIM_PHASE_BEGIN();
	ws_.agri_delivered_today = 0.0;
	ws_.agri_harvests_today = 0;
	ws_.agri_fertilizer_today = 0.0;
	ws_.agri_fertilizer_today_by_nation.clear();
	const bool b2b_consumption = b2b_on();
	if (ws_.crop_plans.empty() && ws_.agri_chain.empty()) {
		return;
	}
	if (!ws_.crop_index_ready) {
		rebuild_crop_indexes();
	}
	for (CropPlan& plan : ws_.crop_plans) {
		plan.delivered_today_t = 0.0;
	}
	const GameDate today = game_date_from_day(ws_.day);
	const int month_key = today.year * 100 + today.month;
	const bool month_changed = ws_.agri_month_key != month_key;
	const bool apply_monthly = month_changed && ws_.day > 1;
	ws_.agri_month_key = month_key;

	const std::size_t cities = ws_.cities.size();
	const std::size_t chain = ws_.agri_chain.size();
	const std::size_t product_count = static_cast<std::size_t>(
		std::max(0, ws_.products));

	// 1b. TRABALHO DO DIA (D-096, folha sazonal): a fazenda COM plano só
	// mantém equipe e paga folha/opex dentro das janelas de PLANTIO ou de
	// COLHEITA. Fora delas o bit é 0 e `phase_labor` (que roda depois) zera
	// vagas, equipe, folha e opex do par — sem safra, não há receita para
	// sustentar folha cheia, e a construção deixava de acumular `loss_days` na
	// entressafra. O bit é derivado do calendário + `ws_.day`: não vai ao save.
	ws_.crop_working.assign(cities * product_count, 0);
	for (const CropPlan& plan : ws_.crop_plans) {
		if (plan.city_index < 0 || plan.product < 0
				|| plan.product >= ws_.products) {
			continue;
		}
		bool working = false;
		for (int index = 0; index < plan.season_count; ++index) {
			const CropSeasonPlan& season = plan.seasons[index];
			if (doy_in_window(today.doy, season.plant_start_doy,
					season.plant_end_doy)
					|| doy_in_window(today.doy, season.harvest_start_doy,
						season.harvest_end_doy)) {
				working = true;
				break;
			}
		}
		ws_.crop_working[static_cast<std::size_t>(plan.city_index)
			* product_count + static_cast<std::size_t>(plan.product)] =
			working ? 1 : 0;
	}

	// 1. Perecibilidade (diária) e perda de armazenagem (mensal) por cidade.
	//    A perda de armazenagem só roda quando o mês vira: a primeira aplicação
	//    acontece no dia 2 (não há mês de estoque no dia 1).
	for (std::size_t city_index = 0; city_index < cities; ++city_index) {
		City& city = ws_.cities[city_index];
		const double quality = city_storage_quality(city);
		if (month_changed) {
			for (std::size_t slot = 0; slot < chain; ++slot) {
				city.agri_loss_perishable[slot] = 0.0;
				city.agri_loss_storage[slot] = 0.0;
			}
		}
		for (std::size_t slot = 0; slot < chain; ++slot) {
			const int product = ws_.agri_chain[slot];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			Market& market = city.markets[product];
			if (market.stock <= 0.0) {
				continue;
			}
			// Reduzir o estoque não pode deixar o mercado negativo.
			if (static_cast<std::size_t>(product) < ws_.crop_shelf_daily.size()) {
				const double daily = ws_.crop_shelf_daily[
					static_cast<std::size_t>(product)];
				if (daily > 0.0 && market.stock > 0.0) {
					const double loss = market.stock
						* std::clamp(daily, 0.0, kAgriLossCap);
					market.stock = std::max(0.0, market.stock - loss);
					city.agri_loss_perishable[slot] += loss;
					ws_.agri_perishable_total[product] += loss;
				}
			}
			if (!apply_monthly) {
				continue;
			}
			if (static_cast<std::size_t>(product)
					>= ws_.crop_loss_pct.size()) {
				continue;
			}
			const double total_pct =
				ws_.crop_loss_pct[static_cast<std::size_t>(product)];
			const double storage_pct = ws_.crop_storage_share_pct[
				static_cast<std::size_t>(product)];
			if (total_pct <= 0.0) {
				continue;
			}
			const double annual = (storage_pct >= 0.0 ? storage_pct
				: total_pct * (1.0 - kAgriEntryLossShare)) / 100.0;
			const double monthly = aggravated_loss(annual / 12.0, quality);
			const double loss = market.stock * monthly;
			market.stock = std::max(0.0, market.stock - loss);
			city.agri_loss_storage[slot] += loss;
			ws_.agri_storage_total[product] += loss;
		}
	}

	if (ws_.crop_plans.empty()) {
		OGS_SIM_PHASE_LAP(kPhaseAgriculture);
		return;
	}

	// 2. Plantio: fertilizante comprado do mercado REAL da cidade. Sem
	//    estoque do bem o rendimento da safra cai (piso de solo natural,
	//    declarado) — o plantio não zera a safra.
	//
	//    ON (§17.16 religado): a compra é a única fonte de demanda. O lote da
	//    safra (fórmula IFA) é distribuído pelos dias da janela de plantio e
	//    posta `desired`/`effective`; o rendimento acompanha o aplicado. O
	//    estoque de abertura da primeira janela vem do seed (bootstrap).
	//    OFF mantém o lote único do caminho legado, byte a byte.
	//
	//    A demanda sintética que o §17.16.4 postava em `city_input_demand` e
	//    no `need_N` saiu do caminho diário: era a mesma tonelada contada duas
	//    vezes. `agriculture_demand.h` fica só com os usos de seed.
	const int fert = ws_.fertilizer_product;
	auto buy_fertilizer = [&](CropPlan& plan, double need_t) {
		if (!(need_t > 0.0) || fert < 0 || fert >= ws_.products) {
			return 0.0;
		}
		if (plan.city_index < 0
				|| plan.city_index >= static_cast<int>(ws_.cities.size())) {
			return 0.0;
		}
		const std::size_t city_index =
			static_cast<std::size_t>(plan.city_index);
		City& city = ws_.cities[city_index];
		Market& market = city.markets[fert];
		// A compra REAL e' a fonte da demanda: o pedido do plantio e' postado
		// como `desired` (industria) e `effective` (comercio), e a tonelada
		// que casa vira `demand`/`sold`. Nada de demanda sintetica paralela.
		// OFF mantem o caminho legado, sem sinal novo.
		if (ws_.day0_goods) {
			market.desired += need_t;
			market.effective += need_t;
		}
		const double bought = std::min(need_t,
			std::max(0.0, market.stock));
		if (bought > 0.0) {
			const double price = market.price > 0.0
				? market.price : base_price(fert);
			market.stock -= bought;
			market.demand += bought;
			market.sold += bought;
			// B3: o valor do fertilizante e' quantizado UMA vez e a MESMA
			// fatia entra na receita do fornecedor e no custo das fazendas
			// (rateio por maior-resto pela capacidade da cultura).
			const Money fert_value = port_to_money(bought * price);
			city.revenue_by_product[fert] += fert_value;
			// Custo do insumo atribuído às fazendas da cultura na
			// cidade, na proporção da capacidade (mesmo critério da
			// contabilidade para a receita do produto).
			std::vector<int> farms;
			std::vector<double> farm_weights;
			double total_capacity = 0.0;
			for (const int bi : ws_.buildings_by_city[city_index]) {
				const Building& building =
					ws_.buildings[static_cast<std::size_t>(bi)];
				if (building.output_product == plan.product
						&& building.recipe < 0
						&& building.input_product < 0) {
					const double weight = building.capacity
						* building.output_scale;
					total_capacity += weight;
					if (weight > 0.0) {
						farms.push_back(bi);
						farm_weights.push_back(weight);
					}
				}
			}
			if (total_capacity > 0.0 && !farms.empty()) {
				const std::vector<Money> parts =
					split_largest_remainder(fert_value, farm_weights);
				for (std::size_t slot = 0; slot < farms.size(); ++slot) {
					ws_.buildings[static_cast<std::size_t>(farms[slot])]
						.input_value += parts[slot];
				}
			}
		}
		return bought;
	};
	if (ws_.day0_goods) {
		// Religacao da Parte E (§17.16): a lavoura compra a FORMULA IFA da
		// safra no PLANTIO, do mercado real da cidade. A compra e' distribuita
		// pelos dias da janela de plantio (lote diario = necessario/duracao),
		// para o fabricante ter sinal dia a dia e o rendimento acompanhar o
		// que foi efetivamente aplicado. O total da janela e' exatamente
		// `n_kg_ha * area * area_scale * share / (N do bem * 1000)`.
		//
		// Uma janela ja' em curso no primeiro dia visto (inicio do mundo em
		// janeiro ou load de save sem o estado) nao compra retroativo: o
		// plantio/adubacao aconteceram antes do relogio e o estoque carregado
		// ja' representa (mesma regra da colheita em curso). O rendimento
		// nasce cheio nesse caso.
		for (CropPlan& plan : ws_.crop_plans) {
			if (plan.city_index < 0
					|| plan.city_index >= static_cast<int>(ws_.cities.size())) {
				continue;
			}
			for (int index = 0; index < plan.season_count; ++index) {
				const CropSeasonPlan& season = plan.seasons[index];
				if (season.share <= 0.0) {
					continue;
				}
				const int length = window_length(season.plant_start_doy,
					season.plant_end_doy);
				if (length <= 0) {
					continue;
				}
				const int position = window_position(today.doy,
					season.plant_start_doy, season.plant_end_doy);
				if (position < 0) {
					continue;
				}
				CropSeasonState& state = plan.state[index];
				const int key = window_start_year(today.year, today.doy,
					season.plant_start_doy);
				const double need_t =
					crop_season_fertilizer_t_annual(plan, index);
				if (state.planted_year != key) {
					state.planted_year = key;
					state.fertilizer_t = 0.0;
					state.planted_area_scale = plan.area_scale;
					state.harvest_area_scale = plan.area_scale;
					state.yield_scale = need_t > 0.0
						? kAgriNoFertilizerYieldFloor : 1.0;
					if (position > 0 && need_t > 0.0) {
						state.fertilizer_t = need_t;
						state.yield_scale = 1.0;
					}
				}
				if (!(need_t > 0.0)) {
					continue;
				}
				// Lote diario do plantio: necessario/duracao da janela. Se o
				// mercado entrega menos, o rendimento fica proporcional ao
				// aplicado e o dia seguinte tenta o restante do lote.
				const double daily = need_t / static_cast<double>(length);
				const double wanted = std::clamp(
					need_t - state.fertilizer_t, 0.0, daily);
				if (wanted > 0.0) {
					const double bought = buy_fertilizer(plan, wanted);
					state.fertilizer_t += bought;
					ws_.agri_fertilizer_today += bought;
					if (b2b_consumption && plan.city_index >= 0
							&& static_cast<std::size_t>(plan.city_index)
								< ws_.cities.size()) {
						ws_.agri_fertilizer_today_by_nation[
							ws_.cities[static_cast<std::size_t>(
								plan.city_index)].nation] += bought;
					}
				}
				const double ratio = std::clamp(
					state.fertilizer_t / need_t, 0.0, 1.0);
				state.yield_scale = kAgriNoFertilizerYieldFloor
					+ (1.0 - kAgriNoFertilizerYieldFloor) * ratio;
			}
		}
	} else {
		for (CropPlan& plan : ws_.crop_plans) {
			if (plan.city_index < 0) {
				continue;
			}
			const double annual_budget = plan.area_ha * plan.area_scale
				* plan.yield_t_ha;
			if (annual_budget <= 0.0) {
				continue;
			}
			for (int index = 0; index < plan.season_count; ++index) {
				const CropSeasonPlan& season = plan.seasons[index];
				if (!doy_in_window(today.doy, season.plant_start_doy,
						season.plant_end_doy)) {
					continue;
				}
				CropSeasonState& state = plan.state[index];
				const int key = window_start_year(today.year, today.doy,
					season.plant_start_doy);
				if (state.planted_year == key) {
					continue;
				}
				state.planted_year = key;
				state.yield_scale = 1.0;
				state.fertilizer_t = 0.0;
				state.planted_area_scale = plan.area_scale;
				state.harvest_area_scale = plan.area_scale;
				const double need_t = plan.n_kg_ha * plan.area_ha
					* plan.area_scale
					* std::max(0.0, season.share)
					/ (kAgriFertilizerNContent * 1000.0);
				const double bought = buy_fertilizer(plan, need_t);
				// F2: no ramo sazonal o comprado tambem e' consumo real. OFF
				// mantem a metrica antiga (bit-identico); ON fecha a conta.
				if (b2b_consumption) {
					ws_.agri_fertilizer_today += bought;
					if (plan.city_index >= 0
							&& static_cast<std::size_t>(plan.city_index)
								< ws_.cities.size()) {
						ws_.agri_fertilizer_today_by_nation[
							ws_.cities[static_cast<std::size_t>(
								plan.city_index)].nation] += bought;
					}
				}
				if (need_t > 0.0 && fert >= 0 && fert < ws_.products) {
					const double ratio = need_t > 0.0
						? std::clamp(bought / need_t, 0.0, 1.0) : 1.0;
					state.yield_scale = kAgriNoFertilizerYieldFloor
						+ (1.0 - kAgriNoFertilizerYieldFloor) * ratio;
					state.fertilizer_t = bought;
				}
			}
		}
	}

	// 3. Colheita: a safra chega CONCENTRADA dentro da janela, em parcelas
	//    iguais por dia, e ZERO fora dela. O acumulado por safra/ano torna a
	//    entrega idempotente (recarregar o mesmo dia não entrega de novo).
	for (CropPlan& plan : ws_.crop_plans) {
		if (plan.city_index < 0) {
			continue;
		}
		City& city = ws_.cities[static_cast<std::size_t>(plan.city_index)];
		const double quality = city_storage_quality(city);
		const double total_pct = static_cast<std::size_t>(plan.product)
			< ws_.crop_loss_pct.size()
			? ws_.crop_loss_pct[static_cast<std::size_t>(plan.product)] : 0.0;
		const double entry_loss = aggravated_loss(
			total_pct / 100.0 * kAgriEntryLossShare, quality);
		const double plan_annual = plan.area_ha * plan.yield_t_ha;
		// D-125: a safra do par (cidade, produto) sai na eficiência média das
		// fazendas que o produzem (ponderada pela capacidade). Fazenda madura
		// = 1.0; fazenda nova aprende ao longo do ciclo.
		const double harvest_fit = eff::harvest_factor(ws_,
			static_cast<std::size_t>(plan.city_index), plan.product);
		for (int index = 0; index < plan.season_count; ++index) {
			const CropSeasonPlan& season = plan.seasons[index];
			const int position = window_position(today.doy,
				season.harvest_start_doy, season.harvest_end_doy);
			if (position < 0) {
				continue;
			}
			CropSeasonState& state = plan.state[index];
			const int key = window_start_year(today.year, today.doy,
				season.harvest_start_doy);
			const int length = window_length(season.harvest_start_doy,
				season.harvest_end_doy);
			if (length <= 0) {
				continue;
			}
			const double fraction = static_cast<double>(position + 1)
				/ static_cast<double>(length);
			if (state.harvest_year != key) {
				state.harvest_year = key;
				state.delivered_t = 0.0;
				// D-126: congela a ÁREA da estação no início da colheita. A
				// redução de crise vale para o próximo plantio; a lavoura em
				// curso mantém a área que foi plantada.
				if (state.planted_year != 0) {
					state.harvest_area_scale = state.planted_area_scale;
				}
				const double annual_budget = plan_annual
					* std::max(0.0, state.harvest_area_scale);
				// Congela o rendimento da safra: o plantio do CICLO SEGUINTE não
				// reescreve o orçamento desta colheita.
				state.harvest_yield_scale = state.yield_scale;
				// Primeira vez que vemos esta instância de colheita JÁ EM CURSO
				// (início do mundo em janeiro, ou load de save sem o estado da
				// safra): o que já passou da janela foi colhido antes do nosso
				// relógio e está no estoque. Marca como entregue para não somar
				// a mesma tonelada duas vezes (nada de lote retroativo).
				if (position > 0) {
					state.delivered_t = annual_budget
						* std::max(0.0, season.share)
						* state.harvest_yield_scale * fraction * harvest_fit;
					continue;
				}
			}
			const double annual_budget = plan_annual
				* std::max(0.0, state.harvest_area_scale);
			const double season_budget = annual_budget
				* std::max(0.0, season.share) * state.harvest_yield_scale
				* harvest_fit;
			const double target = season_budget * fraction;
			const double gross = target - state.delivered_t;
			if (gross <= 1e-12) {
				continue;
			}
			state.delivered_t = target;
			const double net = gross * (1.0 - entry_loss);
			const double lost = gross - net;
			Market& market = city.markets[plan.product];
			market.stock += net;
			market.supply += net;
			if (static_cast<std::size_t>(plan.product) < product_count) {
				ws_.produced[plan.product] += net;
				ws_.produced_today[plan.product] += net;
			}
			ws_.agri_delivered_today += net;
			++ws_.agri_harvests_today;
			plan.delivered_today_t += net;
			// Livro de perdas do mês: a perda de ENTRADA (pós-colheita) fica no
			// estado da safra (`loss_month_t`), porque ela é do PLANO; o livro
			// da cidade guarda só armazenagem + perecibilidade (sem contar a
			// mesma tonelada duas vezes no status).
			const int loss_key = today.year * 100 + today.month;
			if (state.loss_month_key != loss_key) {
				state.loss_month_key = loss_key;
				state.loss_month_t = 0.0;
			}
			state.loss_month_t += lost;
			ws_.agri_entry_total[plan.product] += lost;
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseAgriculture);
}

} // namespace ogs
