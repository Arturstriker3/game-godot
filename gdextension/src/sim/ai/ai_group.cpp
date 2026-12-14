// Implementação de ai_group.h (A5): porte fiel do investidor por grupo do
// GDScript (`core/economy/ai/group_investor.gd`) sobre o retrato do dia.
//
// Regra de ouro deste arquivo: cada função é a TRANSCRIÇÃO de uma função do
// GDScript — mesma ordem de leitura, mesmas condições, mesmas constantes e
// mesmas operações em ponto flutuante. Não introduza critério novo nem
// "simplifique" a ordem dos testes: o aceite é a equivalência com o GDScript.
//
// Diferenças de CONTEXTO (as únicas):
//   * o fatiamento por frame (`queue_day` / `run_slice` / `drain`) não existe:
//     `run` faz o dia inteiro de uma vez;
//   * os dados do dia vêm de `AiView` (ai_view.h) em vez do dicionário
//     `status`/`light` (a base por recurso é montada do mesmo retrato);
//   * os sinais leves (`light`) viram `ai_market`/`ai_pop` e a base de obras
//     `c_output`/`c_capacity` da view;
//   * a tarifa vem de `SimCore::tariff_rate_text` (o `get_tariff` textual do
//     GDScript já resolve o nome do bem para o índice do núcleo);
//   * estado entre dias: só `AiState::group_cash`; `_policy_cache`,
//     `_tariff_cache`, `_incumbents` e `_base` são locais ao dia (o GDScript os
//     zera em `_prepare_caches`/`_load_signals`, que aqui é o começo de `run`);
//   * nenhum log de decisão (`_decisions`): não tem efeito no mundo nem entra
//     no save.
//
// FASE 1 MT (docs/economy/parallel_sim.md sec 10.3): `run` agora tem os três
// passos do padrão THINK/ACT:
//   1. prefixo serial: fila, sinais do dia, bases por recurso e caches
//      congelados (policy/incumbents/seed/nation_capacity);
//   2. THINK paralelo por grupo (pool proprio, `parallel_for`): cada slot le
//      SOMENTE o retrato e o `AiState` do inicio da fase e escreve SOMENTE no
//      proprio scratch (melhor oportunidade, runner-up, contadores e caches
//      locais de preco esperado/tarifa) — nenhuma escrita no mundo, fila ou
//      estado compartilhado;
//   3. ACT serial em ordem fixa (id lexicografico do grupo): re-checagem
//      barata contra o estado vivo, aplica com as mesmas funcoes do serial
//      (empréstimo + `group_invest`), conflito -> runner-up com teto R=1 ou
//      perde a vez, e reducao dos contadores locais na ordem do ACT.
//
// A troca de semantica (THINK ve o estado do inicio da fase; ACT ordena por
// id) e declarada em sec 10.3.4: invariância em N e obrigatoria; identidade
// byte a byte com a trajetoria serial antiga e medida e reportada.

#include "ai_group.h"

#include "ai_phase.h"
#include "ai_private.h"
#include "ai_templates.h"
#include "ai_view.h"

#include "../actions.h"
#include "../ai_brain.h"
#include "../bank.h"
#include "../bank_crisis.h"
#include "../efficiency.h"
#include "../profiling.h"
#include "../stock.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ogs {
namespace {

// Constantes de `group_investor.gd` (mesmos valores, mesmo significado).
constexpr double kMinCapital = 6000.0;
constexpr double kMaxCapacity = 12.0;
constexpr double kMinReturn = 0.0018;
constexpr double kFoodSecureSatisfaction = 0.98;
// D-131 fase C: mesma barreira de sítio do investidor privado
// (`kMinSuitability` em ai_private.cpp). Sem ela o grupo tentava toda cidade,
// inclusive aptidão 0 (produção zero, sem receita).
constexpr double kMinSuitability = 0.30;
constexpr double kCashShare = 0.5;

// Cesta alimentar na ORDEM de decisão (== `Templates.FOOD_RESOURCES`).
constexpr const char* kFoodResources[] = {
	"wheat", "rice", "maize", "potato", "soy",
};

bool is_food_resource(const std::string& resource) {
	for (const char* name : kFoodResources) {
		if (resource == name) {
			return true;
		}
	}
	return false;
}

// Política de IDE da nação anfitriã para um setor (== `_policy`).
struct FdiPolicyRow {
	int mode = 0;  // 0 open, 1 restricted, 2 joint_venture, 3 closed
	double min_local = 0.0;
};

// Parâmetros do template pré-lidos uma vez por recurso/dia
// (== `_resource_context`). `tmpl` continua válido: aponta para
// `ctx.templates.all`, que vive o dia inteiro.
struct ResourceContext {
	const AiTemplate* tmpl = nullptr;
	int product = -1;
	bool is_food = false;
	// Custo puramente interno (jobs × salário + opex): piso do custo variável,
	// usado para descartar candidato sem montar receita.
	double base_unit = 0.0;
	int input_product = -1;
	double input_ratio = 0.0;
	bool has_recipes = false;
	double capital_per_capacity = 2000.0;
};

// Candidato já aceito da base de um recurso (== entrada de `_base[r]`).
struct ResourceCandidate {
	int city = -1;
	std::string resource;
	int product = -1;
	double margin = 0.0;
	double capital_per_capacity = 0.0;
	std::string recipe;
	bool is_food = false;
	double price = 0.0;
	double shortage = 0.0;
	double desired = 0.0;
	// D-131 fase C: oferta efetiva/demanda futura do escopo no dia (R2), para
	// o preço esperado do forecast — o mesmo par que o privado usa.
	double supply_future = 0.0;
	double demand_future = 0.0;
	// D-125: eficiência média esperada da rampa (a mesma conta do investidor
	// privado, `ai_expected_new_efficiency`); 1,0 na cesta alimentar.
	double ramp = 1.0;
	// G2 perf rodada 3: o bem tem lacuna REAL no mercado do dia (ou venda).
	// Só candidatos com lacuna real recebem forecast em toda cidade; o sinal
	// do piso de demanda potencial fica restrito à cidade-semente da nação.
	bool real_gap = false;
};

// Melhor oportunidade de um grupo (== retorno de `_score_candidate`).
struct Opportunity {
	bool valid = false;
	int city = -1;
	std::string resource;
	int product = -1;
	std::string recipe;
	double capacity = 0.0;
	double cost = 0.0;
	double margin = 0.0;
	double score = 0.0;
	bool foreign = false;
	std::string partner;
	double local_share = 0.0;
	// FASE 1 MT: lacuna congelada do candidato e marca de comida, usadas pela
	// re-checagem barata da lacuna no ACT (`supply_effective`/`pending_add`).
	double shortage = 0.0;
	bool is_food = false;
};

// ============================================================================
// FASE 1 MT — caches congelados do dia (prefixo serial, leitura no THINK).
// ============================================================================
struct DayCaches {
	// Sinais do dia.
	bool food_secure = true;
	// Capacidade futura em obras por produto, somada em TODAS as cidades
	// (== `_pending_global`).
	std::vector<double> pending_global;
	// Política de IDE por chave nação|setor (primeira linha vence).
	std::unordered_map<std::string, FdiPolicyRow> policy_cache;
	// Índice "nação|recurso" → ids dos grupos donos (== `_incumbents`).
	std::unordered_map<std::string, std::unordered_set<std::string>> incumbents;
	// G2 perf rodada 3: cidade-semente por nação (maior necessidade de comida,
	// proxy determinístico da população).
	std::unordered_map<std::string, int> seed_city;
	// Capacidade EXISTENTE por nação × produto (soma da view).
	std::unordered_map<std::string, std::vector<double>> nation_capacity;
	// Base por recurso, válida para o dia (== `_base`, já completa).
	std::unordered_map<std::string, std::vector<ResourceCandidate>> base;
	// D-125: média da rampa por (produto, classe) — usada só no prefixo serial.
	std::unordered_map<long long, double> ramp_cache;
	// [MT] id do grupo → ponteiro para a linha viva em ws.groups (primeiro id
	// encontrado, a mesma regra da busca linear do serial). Apenas leitura no
	// THINK; no ACT o ponteiro continua válido (ws.groups não e redimensionado
	// pela fase da IA).
	std::unordered_map<std::string, const Group*> world_groups;
	// [MT] D-126/R5: chaves "grupo|produto" com planta do grupo em loss_days
	// acima do limite (o mesmo predicado de `ai_risk::loss_blocked`). Antes
	// cada candidato varria ws.buildings (~48 mil); agora o prefixo varre uma
	// vez e o THINK consulta o conjunto, somente leitura.
	std::unordered_set<std::string> loss_blocked;
};

// ============================================================================
// FASE 1 MT — scratch por slot do THINK (um por grupo da fila do dia).
// ============================================================================
struct SlotScratch {
	struct BrainEntry {
		double value = 0.0;
		double price = 0.0;
		bool append = false;
		bool in_state_cache = false;
	};
	int group_index = -1;
	bool has_capital = false;
	bool best_valid = false;
	Opportunity best;
	bool runner_valid = false;
	Opportunity runner_up;
	// Contadores/diagnostico locais do slot (reduzidos em ordem no ACT).
	int attempts = 0;
	int rejected = 0;
	std::array<int, 7> gate_rejected{};
	int zero_revenue = 0;
	int loss_blocked = 0;
	int risk_rejected = 0;
	int exposure_rejected = 0;
	int herd_rejected = 0;
	// Amostras unicas por (produto, gate) no slot, na ordem da decisao.
	std::vector<AiForecastSample> samples;
	// Cache local do preco esperado (chave cidade×produto, a mesma de
	// ai_private.cpp) e ordem de primeiro uso para o commit serial.
	std::unordered_map<std::uint64_t, BrainEntry> brain_cache;
	std::vector<std::uint64_t> brain_order;
	// Cache local de tarifas (substitui o cache diario mutavel compartilhado).
	std::unordered_map<std::string, double> tariff_cache;
};

// Contexto SO LEITURA do THINK: nenhuma referencia mutavel ao mundo, fila ou
// estado compartilhado e alcancavel por este tipo (T1 do sec 10.2).
struct ThinkContext {
	const WorldState& ws;
	const SimCore& core;
	const AiTemplates& templates;
	const AiView& view;
	const AiState& state;
	const DayCaches& caches;
	// Usado apenas pelos helpers puros que ja recebem `const AiContext&`
	// (`ai_expected_new_efficiency`, `ai_brain_construction_days`).
	const AiContext& ai_ctx;
	int day = 0;
};

bool has_capital_state(const AiState& state, int group_index) {
	if (group_index < 0
			|| group_index >= static_cast<int>(state.group_cash.size())) {
		return false;
	}
	// C3 (D-107): o crédito disponível também conta como capital de decisão
	// (zero quando a mecânica está desligada).
	double available =
		state.group_cash[static_cast<std::size_t>(group_index)];
	if (group_index < static_cast<int>(state.group_credit.size())) {
		available +=
			state.group_credit[static_cast<std::size_t>(group_index)];
	}
	return available >= kMinCapital;
}

// Recursos na ordem de decisão: a cesta alimentar sempre; o setor do grupo só
// quando o mundo está com a comida segura. Os recursos do setor saem do
// goods.json na ordem dos produtos (== `_sector_of`, montado do arquivo), com
// duplicatas de comida puladas como no laço original.
void resources_for_ctx(const WorldState& ws, bool food_secure,
		const std::string& sector, std::vector<std::string>& out) {
	out.clear();
	for (const char* name : kFoodResources) {
		out.emplace_back(name);
	}
	// D-131 fase C: com o cérebro ligado o setor do grupo também é avaliado
	// mesmo com a comida abaixo de 0,98. O motivo: o R1/R5 já reprova um
	// projeto insolvente ou que nasceria para hibernar, e a cesta alimentar
	// continua sendo avaliada PRIMEIRO na mesma decisão (o score decide). O
	// portão de comida de 0,98 era a proteção do mundo sem forecast; o caminho
	// `enabled=false` mantém exatamente a regra antiga.
	if (!food_secure && !ws.ai_brain.enabled) {
		return;
	}
	const int named = std::min(
		std::min(static_cast<int>(ws.product_names.size()),
			static_cast<int>(ws.product_sectors.size())),
		ws.products);
	for (int product = 0; product < named; ++product) {
		const std::string& declared =
			ws.product_sectors[static_cast<std::size_t>(product)];
		if (declared.empty() || declared != sector) {
			continue;
		}
		const std::string& resource =
			ws.product_names[static_cast<std::size_t>(product)];
		if (resource.empty()) {
			continue;
		}
		if (is_food_resource(resource)) {
			continue;
		}
		out.push_back(resource);
	}
}

bool is_seed_city_ctx(const ThinkContext& tc, int city_index) {
	if (city_index < 0 || city_index >= tc.view.cities) {
		return false;
	}
	const std::string& nation =
		tc.view.city_rows[static_cast<std::size_t>(city_index)].nation;
	const auto found = tc.caches.seed_city.find(nation);
	return found != tc.caches.seed_city.end() && found->second == city_index;
}

double seed_capacity_ctx(const ThinkContext& tc, const std::string& nation,
		int product) {
	if (product < 0) {
		return 0.0;
	}
	const auto found = tc.caches.nation_capacity.find(nation);
	if (found == tc.caches.nation_capacity.end()
			|| product >= static_cast<int>(found->second.size())) {
		return 0.0;
	}
	return found->second[static_cast<std::size_t>(product)];
}

FdiPolicyRow fdi_policy_ctx(const ThinkContext& tc, const std::string& nation,
		const std::string& sector) {
	const auto found = tc.caches.policy_cache.find(nation + "|" + sector);
	return found == tc.caches.policy_cache.end() ? FdiPolicyRow{} : found->second;
}

double nation_confidence_ctx(const ThinkContext& tc,
		const std::string& nation) {
	const auto found = tc.ws.confidence.find(nation);
	return found == tc.ws.confidence.end() ? 1.0 : found->second;
}

double tariff_rate_slot(const ThinkContext& tc, SlotScratch& slot,
		const std::string& nation, const std::string& origin, int product) {
	const std::string key =
		nation + "|" + origin + "|" + std::to_string(product);
	const auto cached = slot.tariff_cache.find(key);
	if (cached != slot.tariff_cache.end()) {
		return cached->second;
	}
	const double value = tc.core.tariff_rate_text(nation, origin, product);
	slot.tariff_cache.emplace(key, value);
	return value;
}

bool is_incumbent_ctx(const ThinkContext& tc, const std::string& group_id,
		const std::string& nation, const std::string& resource) {
	const auto found = tc.caches.incumbents.find(nation + "|" + resource);
	if (found == tc.caches.incumbents.end()) {
		return false;
	}
	return found->second.find(group_id) != found->second.end();
}

// == `_partner_for`: sócio nacional não estatal com caixa para a cota.
std::string partner_for_ctx(const ThinkContext& tc, const AiGroupRow& group,
		const std::string& nation, double required) {
	const AiView& view = tc.view;
	for (int index = 0; index < static_cast<int>(view.groups.size()); ++index) {
		const AiGroupRow& candidate =
			view.groups[static_cast<std::size_t>(index)];
		if (candidate.id == group.id) {
			continue;
		}
		if (candidate.origin_nation != nation) {
			continue;
		}
		if (candidate.state_owned) {
			continue;
		}
		const double cash = index < static_cast<int>(tc.state.group_cash.size())
			? tc.state.group_cash[static_cast<std::size_t>(index)] : 0.0;
		if (cash >= required) {
			return candidate.id;
		}
	}
	return std::string();
}

// Preço esperado do dia no THINK: puro em relacao ao estado congelado. Usa um
// cache por slot e registra a chave para o commit serial (uma atualizacao por
// chave no estado compartilhado, feita depois da barreira — o mesmo valor que
// `brain_expected_price` gravaria na primeira visita do dia).
double expected_price_slot(const ThinkContext& tc, SlotScratch& slot,
		int city_index, int product, double price, double supply_future,
		double demand_future) {
	const std::uint64_t key = static_cast<std::uint64_t>(city_index) * 1000000ULL
		+ static_cast<std::uint64_t>(product);
	const auto cached = slot.brain_cache.find(key);
	if (cached != slot.brain_cache.end()) {
		return cached->second.value;
	}
	const AiBrainParams& params = tc.ws.ai_brain;
	SlotScratch::BrainEntry entry;
	entry.price = price;
	bool resolved = false;
	if (tc.state.brain_cache_day == tc.day) {
		const auto found = tc.state.brain_price_expected.find(key);
		if (found != tc.state.brain_price_expected.end()) {
			entry.value = found->second;
			entry.in_state_cache = true;
			resolved = true;
		}
	}
	if (!resolved) {
		std::vector<double> history_copy;
		const std::vector<double>* history = nullptr;
		const auto found_history = tc.state.brain_price_history.find(key);
		if (found_history != tc.state.brain_price_history.end()) {
			history = &found_history->second;
		}
		// A mesma regra de `operator[]` do mapa original: chave ausente vale 0.
		int last_day = 0;
		const auto found_day = tc.state.brain_price_day.find(key);
		if (found_day != tc.state.brain_price_day.end()) {
			last_day = found_day->second;
		}
		entry.append = last_day != tc.day;
		if (entry.append) {
			if (history != nullptr) {
				history_copy = *history;
			}
			history_copy.push_back(price);
			const std::size_t max_history = static_cast<std::size_t>(
				std::max(1, params.history_days));
			while (history_copy.size() > max_history) {
				history_copy.erase(history_copy.begin());
			}
			history = &history_copy;
		}
		static const std::vector<double> kEmptyHistory;
		const std::vector<double>& series =
			history != nullptr ? *history : kEmptyHistory;
		const double trend = ai_brain::price_trend(params, series);
		entry.value = ai_brain::expected_price(params, price, trend,
			supply_future, demand_future);
	}
	slot.brain_order.push_back(key);
	slot.brain_cache.emplace(key, entry);
	return entry.value;
}

// == `_score_candidate`: risco/retorno do grupo para um candidato (THINK).
bool score_candidate_ctx(const ThinkContext& tc, SlotScratch& slot,
		int group_index, const ResourceCandidate& entry, Opportunity& out) {
	const AiView& view = tc.view;
	const AiState& state = tc.state;
	if (group_index < 0
			|| group_index >= static_cast<int>(state.group_cash.size())) {
		return false;
	}
	const AiGroupRow& group = view.groups[static_cast<std::size_t>(group_index)];
	const double cash =
		state.group_cash[static_cast<std::size_t>(group_index)];
	// C3 (D-107): o crédito disponível do dia entra como capacidade de capex
	// (zero quando a mecânica desligada — o mundo default não muda).
	const double credit =
		group_index < static_cast<int>(state.group_credit.size())
		? state.group_credit[static_cast<std::size_t>(group_index)] : 0.0;
	const double available = cash + credit;
	const double capital_per_capacity = entry.capital_per_capacity;
	if (capital_per_capacity <= 0.0) {
		return false;
	}
	const AiCityRow& city = view.city_rows[static_cast<std::size_t>(entry.city)];
	const std::string& city_nation = city.nation;
	const std::string& origin = group.origin_nation;
	const std::string& group_sector = group.sector;
	const std::string& resource = entry.resource;
	const bool foreign = city_nation != origin;
	const bool brain = tc.ws.ai_brain.enabled;
	double margin = entry.margin;
	const double shortage = entry.shortage;
	const double desired = entry.desired;
	if (foreign) {
		// IDE só quando o mercado local justifica e a abertura permite.
		if (shortage <= 0.0 && desired < 1.0) {
			return false;
		}
		const FdiPolicyRow policy = fdi_policy_ctx(tc, city_nation, group_sector);
		if (policy.mode == 3) {
			return false;
		}
		if (policy.mode == 1
				&& !is_incumbent_ctx(tc, group.id, city_nation, resource)) {
			return false;
		}
	}
	double capacity = 0.0;
	double cost = 0.0;
	if (brain) {
		// D-131 fase C (R5) — paridade com o privado: a capacidade NÃO é mais
		// `caixa × 0,5 / capital`; o teto é a lacuna do escopo e o forecast
		// mensal fecha o caixa com o crédito de investimento do grupo
		// (`bank::credit_limit`, já com o aperto do banco). Sem lacuna não há
		// obra (a concorrência da R2 já entrou em `shortage`).
		if (shortage < 0.5) {
			return false;
		}
		const AiTemplate* tmpl = tc.templates.by_resource(entry.resource);
		if (tmpl == nullptr) {
			return false;
		}
		// Gate barato ANTES do forecast: nem a capacidade minima (0,5) cabe no
		// caixa x capital_share + credito bruto. O forecast reprovaria no gate
		// (6); aqui economiza o calculo mensal inteiro. Usa o credito ANTES do
		// aperto do banco (limite superior), entao nunca rejeita um projeto que
		// o forecast aprovaria.
		const double spendable = cash * tc.ws.ai_brain.capital_share + credit;
		if (spendable < 0.5 * capital_per_capacity) {
			return false;
		}
		const int recipe_index =
			entry.recipe.empty() ? -1 : tc.core.recipe_index(entry.recipe);
		int input_product = tmpl->input;
		double input_ratio = tmpl->input_ratio;
		double jobs_per_capacity = tmpl->jobs_per_ton;
		double wage = tmpl->wage;
		double opex_per_ton = tmpl->opex_per_ton;
		if (recipe_index >= 0
				&& recipe_index < static_cast<int>(view.recipes.size())) {
			const Recipe& recipe =
				view.recipes[static_cast<std::size_t>(recipe_index)];
			if (recipe.input_count > 0) {
				input_product = recipe.inputs[0];
				input_ratio = recipe.input_qty[0] / recipe.yield;
				jobs_per_capacity = recipe.jobs_per_ton;
				wage = recipe.wage;
				opex_per_ton = recipe.opex_per_ton;
			}
		}
		// O preço esperado (R3) é o mesmo do privado, com a oferta/demanda do
		// escopo da R2; a margem só muda na parcela do preço.
		const double price_expected = expected_price_slot(tc, slot, entry.city,
			entry.product, entry.price, entry.supply_future,
			entry.demand_future);
		margin = entry.margin + (price_expected - entry.price);
		if (margin <= 0.0) {
			return false;
		}
		// Gate barato do payback D-125 ANTES do forecast: payback = capex /
		// (margem x capacidade x eficiencia) = capital / (margem x eficiencia),
		// independente da capacidade. Para nao-food a eficiencia usada pelo
		// forecast e a MESMA `entry.ramp` (ai_expected_new_efficiency), entao
		// reprovar aqui e o gate (e) exato; so evita montar o fluxo mensal.
		const double payback_limit = tmpl->is_recipe ? 730.0
			: (tc.templates.is_bulk_low_value(entry.resource) ? 730.0
				: 150.0);
		if (!entry.is_food) {
			const double cheap_payback = capital_per_capacity
				/ std::max(margin * entry.ramp, 1e-6);
			if (cheap_payback > payback_limit + 1e-6) {
				return false;
			}
		}
		// R5: planta do MESMO grupo no bem e já na escada D-126 há 30 dias.
		// G2 perf rodada 4: a varredura dos prédios (cara) roda DEPOIS dos
		// gates baratos; o conjunto de rejeições é o mesmo (o predicado só
		// depende de grupo + bem, não do caixa). [MT] o prefixo precomputa o
		// conjunto uma vez; o THINK só consulta.
		const std::string loss_key =
			group.id + "|" + std::to_string(entry.product);
		if (tc.caches.loss_blocked.find(loss_key)
				!= tc.caches.loss_blocked.end()) {
			slot.loss_blocked += 1;
			return false;
		}
		ai_brain::ForecastInput in;
		in.cash = cash;
		in.credit_approved = credit;
		const Group* world_group = nullptr;
		const auto found_group = tc.caches.world_groups.find(group.id);
		if (found_group != tc.caches.world_groups.end()) {
			world_group = found_group->second;
		}
		if (world_group != nullptr) {
			if (const Bank* bank = bank::lender(
					static_cast<const WorldState&>(tc.ws), *world_group)) {
				in.credit_approved *= bank_crisis::credit_factor(tc.ws, *bank);
			}
		}
		in.candidate_capacity = std::clamp(shortage, 0.5, kMaxCapacity);
		in.unit_capex = capital_per_capacity;
		in.efficiency_class = eff::classify_new(tc.ws,
			tc.ws.cities[static_cast<std::size_t>(entry.city)],
			entry.product, recipe_index, input_product);
		in.from_efficiency = eff::curve(tc.ws, in.efficiency_class).start;
		in.equipment_active = false;
		in.construction_days = ai_brain_construction_days(tc.ai_ctx, *tmpl,
			entry.is_food, tc.templates.is_mineral(entry.resource),
			in.candidate_capacity, recipe_index);
		in.aptitude = 1.0;
		if (recipe_index < 0 && entry.product >= 0
				&& entry.product < static_cast<int>(city.suitability.size())) {
			in.aptitude = std::clamp(
				city.suitability[static_cast<std::size_t>(entry.product)],
				0.0, 1.0);
		}
		in.stage_factor = 1.0;
		in.area_scale = 1.0;
		in.jobs_per_capacity = jobs_per_capacity;
		in.wage = wage;
		in.opex_per_ton = opex_per_ton;
		in.input_ratio = input_ratio;
		in.input_price = input_product >= 0
			? ai_market(view, entry.city, input_product, kAiPrice) : 0.0;
		in.price_expected = price_expected;
		in.loan_rate_annual = bank::loan_rate(tc.ws, city.nation);
		in.margin_per_ton = margin;
		in.expected_efficiency =
			ai_expected_new_efficiency(tc.ai_ctx, entry.city, *tmpl);
		in.payback_limit_days = payback_limit;
		in.min_capacity = 0.5;
		slot.attempts += 1;
		const ai_brain::ForecastResult forecast = [&]() {
			OGS_SIM_ZONE_ADD(kPhaseAiForecast);
			return ai_brain::forecast_monthly(tc.ws.ai_brain, tc.ws, in);
		}();
		if (!forecast.pass || forecast.capacity < 0.5) {
			slot.rejected += 1;
			// D-131 fase C (diagnóstico): gate que reprovou + amostra.
			const int gate = forecast.failed_gate >= 0
					&& forecast.failed_gate <= 6
				? forecast.failed_gate : 0;
			slot.gate_rejected[static_cast<std::size_t>(gate)] += 1;
			if (forecast.revenue_total <= 1e-9) {
				slot.zero_revenue += 1;
			}
			if (tc.state.brain_group_samples.size() < 10
					&& forecast.failed_gate != 0) {
				bool seen_combo = false;
				for (const AiForecastSample& row :
						tc.state.brain_group_samples) {
					if (row.product == entry.product
							&& row.gate == forecast.failed_gate) {
						seen_combo = true;
						break;
					}
				}
				if (!seen_combo) {
					for (const AiForecastSample& row : slot.samples) {
						if (row.product == entry.product
								&& row.gate == forecast.failed_gate) {
							seen_combo = true;
							break;
						}
					}
				}
				if (!seen_combo) {
					AiForecastSample sample;
					sample.day = tc.day;
					sample.city = entry.city;
					sample.product = entry.product;
					sample.gate = forecast.failed_gate;
					sample.cash = in.cash;
					sample.credit = in.credit_approved;
					sample.capex = forecast.capex;
					sample.revenue = forecast.revenue_total;
					sample.cost = forecast.cost_total;
					sample.payback = forecast.payback_days;
					sample.trough = forecast.trough_profit;
					sample.min_balance = forecast.min_balance;
					sample.final_balance = forecast.final_balance;
					sample.cap_max = forecast.cap_max;
					sample.capacity = forecast.capacity;
					sample.price = in.price_expected;
					sample.margin = in.margin_per_ton;
					slot.samples.push_back(sample);
				}
			}
			return false;
		}
		capacity = forecast.capacity;
		cost = capacity * capital_per_capacity;
	} else {
		capacity = std::clamp(available * kCashShare / capital_per_capacity,
			0.5, kMaxCapacity);
		cost = capacity * capital_per_capacity;
		if (cost > available) {
			capacity = available / capital_per_capacity;
			cost = capacity * capital_per_capacity;
		}
	}
	if (capacity < 0.5) {
		return false;
	}
	// Rampa de operação: a planta nova não entrega a capacidade cheia no dia 1
	// (D-125) — o retorno usa a média da curva, como o investidor privado.
	const double ramp = entry.ramp;
	const double profit_day = margin * capacity * ramp;
	if (profit_day <= 0.0) {
		return false;
	}
	double risk = 1.0;
	std::string partner;
	double local_share = 0.0;
	if (foreign) {
		const FdiPolicyRow policy = fdi_policy_ctx(tc, city_nation, group_sector);
		const double tariff =
			tariff_rate_slot(tc, slot, city_nation, origin, entry.product);
		// IDE evita a tarifa: quanto maior a tarifa, mais o investimento local
		// compensa (o risco de mercado cresce, mas o prêmio também).
		risk *= 1.0 + std::max(0.0, 0.4 - tariff) * 2.0;
		risk *= 1.0 + (1.0 - nation_confidence_ctx(tc, city_nation)) * 2.0;
		if (policy.mode == 2) {
			local_share = policy.min_local;
			if (local_share <= 0.0) {
				local_share = 0.3;
			}
			partner = partner_for_ctx(tc, group, city_nation, cost * local_share);
			if (partner.empty()) {
				return false;
			}
			risk *= 1.0 + local_share;
		}
	}
	const double score = profit_day / std::max(cost, 1.0) / risk
		* ogs::stock::investment_factor(tc.ws, group.id);
	// D-131 fase B (R4): tetos de exposição do grupo e anti-manada global.
	if (tc.ws.ai_brain.enabled) {
		const int sector = ai_risk::sector_slot(state.brain_exposure,
			entry.product);
		const AiExposure* exposure = ai_risk::group_exposure(
			state.brain_exposure, group.id);
		AiExposure empty;
		if (exposure == nullptr) {
			empty.by_product.assign(static_cast<std::size_t>(
				state.brain_exposure.products), 0.0);
			empty.by_sector.assign(static_cast<std::size_t>(
				state.brain_exposure.sectors), 0.0);
			exposure = &empty;
		}
		if (!ai_risk::exposure_allows(tc.ws.ai_brain, *exposure,
				entry.product, sector, cost, cash + credit)) {
			slot.risk_rejected += 1;
			slot.exposure_rejected += 1;
			return false;
		}
		const double existing_capacity = entry.product >= 0
			&& entry.product < static_cast<int>(
				state.brain_supply.world_capacity.size())
			? state.brain_supply.world_capacity[
				static_cast<std::size_t>(entry.product)]
			: 0.0;
		if (!ai_risk::herd_allows(state, tc.ws.ai_brain, entry.product,
				entry.is_food, tc.day, capacity, existing_capacity)) {
			slot.risk_rejected += 1;
			slot.herd_rejected += 1;
			return false;
		}
	}
	out = Opportunity();
	out.valid = true;
	out.city = entry.city;
	out.resource = resource;
	out.product = entry.product;
	out.recipe = entry.recipe;
	out.capacity = capacity;
	out.cost = cost;
	out.margin = margin;
	out.score = score;
	out.foreign = foreign;
	out.partner = std::move(partner);
	out.local_share = local_share;
	out.shortage = shortage;
	out.is_food = entry.is_food;
	return true;
}

// == `_begin_group` + `_advance_group` + `_finish_group`: melhor e segunda
// melhor oportunidade do grupo (THINK, somente leitura).
void think_group(const ThinkContext& tc, int group_index, SlotScratch& slot) {
	slot = SlotScratch();
	slot.group_index = group_index;
	const AiView& view = tc.view;
	if (group_index < 0
			|| group_index >= static_cast<int>(view.groups.size())) {
		return;
	}
	if (!has_capital_state(tc.state, group_index)) {
		return;
	}
	slot.has_capital = true;
	const AiGroupRow& group = view.groups[static_cast<std::size_t>(group_index)];
	std::vector<std::string> resources;
	resources_for_ctx(tc.ws, tc.caches.food_secure, group.sector, resources);
	// `_best_score` começa em MIN_RETURN: só uma oportunidade ESTRITAMENTE
	// melhor vence (empate fica com o primeiro recurso/cidade da ordem).
	// D-131 fase C: com o cérebro ligado o R1/R5 já é o portão duro de
	// solvência/payback; o score volta a ser só RANKING (o corte antigo de
	// 0,18%/dia bloqueava projetos que o forecast aprova). Desligado mantém
	// exatamente a regra antiga.
	double best_score = tc.ws.ai_brain.enabled ? 0.0 : kMinReturn;
	double runner_score = best_score;
	for (const std::string& resource : resources) {
		const auto found = tc.caches.base.find(resource);
		if (found == tc.caches.base.end()) {
			continue;
		}
		const std::vector<ResourceCandidate>& candidates = found->second;
		for (const ResourceCandidate& entry : candidates) {
			Opportunity candidate;
			if (!score_candidate_ctx(tc, slot, group_index, entry, candidate)) {
				continue;
			}
			if (candidate.score > best_score) {
				if (slot.best_valid) {
					slot.runner_up = slot.best;
					slot.runner_valid = true;
					runner_score = best_score;
				}
				slot.best = candidate;
				slot.best_valid = true;
				best_score = candidate.score;
			} else if (candidate.score > runner_score) {
				slot.runner_up = candidate;
				slot.runner_valid = true;
				runner_score = candidate.score;
			}
		}
	}
}

// Trabalho de UM dia de decisões de grupo. Vive na pilha de `run`: nada aqui
// sobrevive ao dia (o caixa local é `ctx.state.group_cash`).
struct GroupDay {
	explicit GroupDay(AiContext& context) : ctx(context) {}

	AiContext& ctx;
	DayCaches caches;
	// Fila de grupos da vez, na ordem do ranking (usada no prefixo para
	// construir as bases na mesma ordem de antes).
	std::vector<int> queue;
	// Fila do THINK/ACT: os mesmos grupos em ordem lexicográfica de id.
	std::vector<int> act_queue;

	// == `drain()`: prefixo serial + THINK paralelo + ACT serial.
	void run();
	bool has_capital(int group_index) const;
	void resources_for(const std::string& sector,
		std::vector<std::string>& out) const;
	bool resource_context(const std::string& resource, ResourceContext& out)
		const;
	const std::vector<ResourceCandidate>& base_for(const std::string& resource);
	void append_candidate(std::vector<ResourceCandidate>& out, int city_index,
		const std::string& resource, const ResourceContext& context);
	double ramp_efficiency(const AiTemplate& tmpl, int city_index,
		EfficiencyClass cls);
	void load_signals();
	bool compute_food_secure(const AiView& view) const;
	bool is_seed_city(int city_index) const;
	double seed_capacity(const std::string& nation, int product) const;
};

// ============================================================================
// ACT serial — re-checagem barata e aplicacao das intencoes.
// ============================================================================
struct GroupApplier {
	AiContext& ctx;
	const DayCaches& caches;

	// Passo 1 do sec 10.3.3: re-checagem barata contra o estado vivo, sem
	// forecast. `false` = conflito (tenta o runner-up ou perde a vez).
	bool recheck(int group_index, const Opportunity& opportunity) const;
	// Passo 2: mesmas funcoes do serial (empréstimo + group_invest), com o
	// debito local do caixa. Devolve `true` quando a obra foi criada.
	bool execute(int group_index, const Opportunity& opportunity);
	bool try_apply(int group_index, const Opportunity& opportunity) {
		if (!recheck(group_index, opportunity)) {
			return false;
		}
		const bool created = execute(group_index, opportunity);
		if (created) {
			ctx.state.brain_group_executed += 1;
		}
		return created;
	}
};

void apply_brain_price_updates(AiContext& ctx,
		const std::vector<SlotScratch>& slots);
void reduce_slot_counters(AiState& state, const SlotScratch& slot);

void GroupDay::run() {
	const AiView& view = ctx.view;
	// `_prepare_slice` passo 0: fila da vez, na ordem do ranking (a view já é
	// o `get_group_ranking` do dia). A6: período no estado do mundo (antes 30).
	queue.clear();
	// G2 perf: com o cerebro ligado a varredura do grupo segue
	// `scan_interval_days` (default 30, o mesmo mensal da A6); desligado fica
	// exatamente a cadencia do CadenceState (`monthly_period`), bit a bit.
	const int interval = ctx.ws.ai_brain.enabled
		? std::max(1, ctx.ws.ai_brain.scan_interval_days)
		: std::max(1, ctx.ws.cadence.monthly_period);
	for (int index = 0; index < static_cast<int>(view.groups.size()); ++index) {
		if (ai_scan_due(ctx.day, index, interval)) {
			queue.push_back(index);
		}
	}
	// `_prepare_slice` passo 1: comida segura + sinais do dia, ANTES dos
	// grupos (a ordem de `_load_signals` em relação à fila não muda valores).
	caches.food_secure = compute_food_secure(view);
	load_signals();
	// G2 perf rodada 3: cidade-semente por nação (maior `pop.need`, empate no
	// menor índice). Determinístico e independente do piso.
	caches.seed_city.clear();
	for (int index = 0; index < view.cities; ++index) {
		const std::string& nation =
			view.city_rows[static_cast<std::size_t>(index)].nation;
		const double need = ai_pop(view, index, kAiNeed);
		auto found = caches.seed_city.find(nation);
		if (found == caches.seed_city.end()) {
			caches.seed_city.emplace(nation, index);
		} else if (need > ai_pop(view, found->second, kAiNeed)) {
			found->second = index;
		}
	}
	// Capacidade existente por nação × produto (para a semente do piso).
	caches.nation_capacity.clear();
	for (const auto& row : caches.seed_city) {
		caches.nation_capacity[row.first].assign(
			static_cast<std::size_t>(std::max(0, view.products)), 0.0);
	}
	for (int index = 0; index < view.cities; ++index) {
		const std::string& nation =
			view.city_rows[static_cast<std::size_t>(index)].nation;
		auto found = caches.nation_capacity.find(nation);
		if (found == caches.nation_capacity.end()) {
			continue;
		}
		std::vector<double>& capacity = found->second;
		for (int slot = ai_b_begin(view, index); slot < ai_b_end(view, index);
				++slot) {
			const int product = view.b_output[static_cast<std::size_t>(slot)];
			if (product < 0 || product >= view.products) {
				continue;
			}
			capacity[static_cast<std::size_t>(product)] +=
				std::max(0.0, view.b_capacity[static_cast<std::size_t>(slot)]);
		}
	}
	// [MT] índice grupo → linha viva em ws.groups (primeiro id vence, igual à
	// busca linear original). Leitura apenas no THINK.
	caches.world_groups.clear();
	for (const Group& row : ctx.ws.groups) {
		if (caches.world_groups.find(row.id) == caches.world_groups.end()) {
			caches.world_groups.emplace(row.id, &row);
		}
	}
	// [MT] prefixo serial: constroi a base de cada recurso pedido pela fila,
	// na ordem do ranking (preserva a ordem de construcao do serial antigo).
	// A partir daqui `caches` e somente leitura no THINK.
	for (const int index : queue) {
		if (!has_capital(index)) {
			continue;
		}
		std::vector<std::string> resources;
		resources_for(
			view.groups[static_cast<std::size_t>(index)].sector, resources);
		for (const std::string& resource : resources) {
			base_for(resource);
		}
	}
	// [MT] fila do THINK/ACT em ordem fixa de id lexicografico (sec 10.3.3).
	act_queue = queue;
	std::sort(act_queue.begin(), act_queue.end(),
		[&view](int a, int b) {
			return view.groups[static_cast<std::size_t>(a)].id
				< view.groups[static_cast<std::size_t>(b)].id;
		});
	std::vector<SlotScratch> slots(act_queue.size());
	const ThinkContext tc{ctx.ws, ctx.core, ctx.templates, ctx.view,
		static_cast<const AiState&>(ctx.state), caches,
		static_cast<const AiContext&>(ctx), ctx.day};
	auto think_units = [&](std::size_t begin, std::size_t end) {
		for (std::size_t position = begin; position < end; ++position) {
			think_group(tc, act_queue[position], slots[position]);
		}
	};
	if (!act_queue.empty()) {
		// [MT] pool proprio, particao estatica em blocos contiguos da fila
		// (ordenada por id). `min_parallel = 2`: a fila diaria de grupos e
		// menor que o piso de cidades do pool (kThreadPoolMinCities), mas o
		// custo por grupo justifica usar as threads quando ha mais de um.
		ctx.core.thread_pool().parallel_for(act_queue.size(), think_units,
			kPhaseAiGroups, 2);
	}
	// [MT] atualiza o cache compartilhado de preco esperado UMA vez, serial,
	// com o mesmo resultado que a primeira visita de cada chave do dia faria.
	apply_brain_price_updates(ctx, slots);
	// [MT] ACT serial em ordem fixa (id) com conflito -> runner-up (R=1).
	GroupApplier applier{ctx, caches};
	for (std::size_t position = 0; position < act_queue.size(); ++position) {
		SlotScratch& slot = slots[position];
		if (slot.best_valid) {
			const bool applied =
				applier.try_apply(slot.group_index, slot.best);
			if (!applied && slot.runner_valid) {
				applier.try_apply(slot.group_index, slot.runner_up);
			}
		}
		reduce_slot_counters(ctx.state, slot);
	}
}

bool GroupDay::has_capital(int group_index) const {
	return has_capital_state(ctx.state, group_index);
}

void GroupDay::resources_for(const std::string& sector,
		std::vector<std::string>& out) const {
	resources_for_ctx(ctx.ws, caches.food_secure, sector, out);
}

bool GroupDay::resource_context(const std::string& resource,
		ResourceContext& out) const {
	const AiTemplate* tmpl = ctx.templates.by_resource(resource);
	if (tmpl == nullptr || tmpl->product < 0) {
		return false;
	}
	out = ResourceContext();
	out.tmpl = tmpl;
	out.product = tmpl->product;
	out.is_food = ctx.templates.is_food(resource);
	out.base_unit = tmpl->jobs_per_ton * tmpl->wage + tmpl->opex_per_ton;
	out.input_product = tmpl->input;
	out.input_ratio = tmpl->input_ratio;
	// `has_recipes` = o template tem alternativas (== `template.has("recipes")`).
	out.has_recipes = tmpl->is_recipe;
	out.capital_per_capacity = tmpl->capital_per_capacity;
	return true;
}

const std::vector<ResourceCandidate>& GroupDay::base_for(
		const std::string& resource) {
	const auto found = caches.base.find(resource);
	if (found != caches.base.end()) {
		return found->second;
	}
	std::vector<ResourceCandidate> out;
	ResourceContext context;
	// Recurso sem template fecha a base vazia na hora.
	if (resource_context(resource, context)) {
		for (int city_index = 0; city_index < ctx.view.cities; ++city_index) {
			append_candidate(out, city_index, resource, context);
		}
	}
	return caches.base.emplace(resource, std::move(out)).first->second;
}

void GroupDay::append_candidate(std::vector<ResourceCandidate>& out,
		int city_index, const std::string& resource,
		const ResourceContext& context) {
	const AiView& view = ctx.view;
	const int product = context.product;
	if (product < 0 || product >= view.products) {
		return;
	}
	// R2/Q-014: lavouras industriais (algodão/madeira) não têm mercado próprio
	// formado — a escassez que vale é a DEMANDA DERIVADA da cadeia a jusante já
	// instalada, líquida da capacidade do próprio insumo.
	double derived_gap = 0.0;
	if (ctx.templates.is_land_competing(resource)) {
		derived_gap =
			ai_derived_input_demand(view, ctx.templates, city_index, product)
			- ai_existing_capacity(view, city_index, product);
		if (derived_gap <= 0.0) {
			return;
		}
	}
	const double price = ai_market(view, city_index, product, kAiPrice);
	if (price <= 0.0) {
		return;
	}
	double shortage = ai_market(view, city_index, product, kAiShortage);
	const double sold = ai_market(view, city_index, product, kAiSold);
	const double desired = ai_market(view, city_index, product, kAiDesired);
	if (derived_gap > shortage) {
		shortage = derived_gap;
	}
	// §15/D-060: a escassez efetiva desconta a capacidade futura em obras — a
	// lacuna já atendida por uma obra em voo (local ou global) não dispara
	// outro candidato. R3/Q-014: na CESTA ALIMENTAR o pending GLOBAL não
	// desconta; a obra LOCAL continua descontando.
	const bool is_food = context.is_food;
	const bool brain = ctx.ws.ai_brain.enabled;
	const double raw_shortage = std::max(0.0, shortage);
	// G2 perf rodada 3: o piso de demanda potencial infla `desired`/`shortage`
	// em TODA a view. O candidato passa a exigir lacuna ou venda REAIS; sem
	// isso, só a cidade-semente da nação (e só se ainda não tem o bem) enxerga
	// o sinal do piso. Sem esta barreira, o piso transforma 849 cidades × bem
	// em candidato e o forecast do grupo (o custo dominante do dia) explode.
	const double real_shortage =
		ai_market(view, city_index, product, kAiRealShortage);
	const double real_desired =
		ai_market(view, city_index, product, kAiRealDesired);
	const bool real_gap = real_shortage > 0.0 || sold > 0.0
		|| real_desired > 0.0;
	if (!real_gap) {
		if (!is_seed_city(city_index)
				|| seed_capacity(
					view.city_rows[static_cast<std::size_t>(city_index)].nation,
					product) > 0.0) {
			return;
		}
	}
	double scope_supply = 0.0;
	double scope_demand = 0.0;
	if (brain) {
		// D-131 fase B (R2): oferta efetiva do escopo (comida = região; demais
		// = mundo) já inclui obras em voo e `pending_committed` da fase. O
		// gatilho local continua sendo o teto da lacuna.
		const bool region_scope = is_food
			? ctx.ws.ai_brain.scope_food == 0
			: ctx.ws.ai_brain.scope_other == 0;
		const int region = region_scope ? ai_risk::region_slot(
			ctx.state.brain_supply,
			view.city_rows[static_cast<std::size_t>(city_index)].landmass) : -1;
		scope_supply = ai_risk::supply_effective(
			ctx.state.brain_supply, ctx.state, product, region, region_scope);
		scope_demand = ai_risk::demand_future(ctx.state.brain_supply,
			product, region, region_scope,
			ctx.ws.ai_brain.demand_growth_days);
		shortage = std::min(raw_shortage, std::max(0.0, scope_demand - scope_supply));
	} else {
		shortage = std::max(0.0,
			shortage - ai_pending_capacity(view, city_index, product));
		if (product < static_cast<int>(caches.pending_global.size()) && !is_food) {
			shortage = std::max(0.0,
				shortage - caches.pending_global[static_cast<std::size_t>(product)]);
		}
	}
	if (is_food) {
		// Comida: só onde há escassez local (nunca em excesso).
		if (shortage <= 0.0) {
			return;
		}
	} else if (shortage <= 0.0 && sold <= 0.0 && desired <= 0.0) {
		return;
	}
	const double base_unit = context.base_unit;
	// O corte por custo base é necessário, nunca suficiente: o insumo só
	// encarece — filtrar por ele não muda quem ganha.
	if (price <= base_unit) {
		return;
	}
	const std::vector<double>& suitability =
		view.city_rows[static_cast<std::size_t>(city_index)].suitability;
	// D-131 fase C (correção de escala): o privado só considera sítio com
	// aptidão mínima (`kMinSuitability`) e depósito para minério. O grupo
	// avaliava TODAS as cidades, inclusive aptidão 0 (receita zero e gate (d)
	// garantido) — 24% dos forecasts eram lixo. Mesma barreira dos dois lados.
	if (ctx.ws.ai_brain.enabled && !context.has_recipes) {
		const double aptitude = product < static_cast<int>(suitability.size())
			? suitability[static_cast<std::size_t>(product)] : 0.0;
		if (aptitude < kMinSuitability) {
			return;
		}
		if (ctx.templates.is_mineral(resource)
				&& !ai_has_deposit(view, city_index, product)) {
			return;
		}
	}
	// §15/D-060: lavouras industriais só são viáveis em terra boa.
	if (ctx.templates.is_land_competing(resource)) {
		if (product >= static_cast<int>(suitability.size())
				|| suitability[static_cast<std::size_t>(product)] < 0.50) {
			return;
		}
	}
	// Alternativa de menor custo corrente na cidade (== `_light_best_recipe`)
	// — devolve índice em `view.recipes`, -1 quando nenhuma serve.
	const int recipe_index =
		ai_best_recipe(view, ctx.templates, city_index, *context.tmpl);
	if (context.has_recipes && recipe_index < 0) {
		return;
	}
	double capital_per_capacity = context.capital_per_capacity;
	double unit_cost = base_unit;
	std::string recipe_id;
	if (recipe_index >= 0) {
		const Recipe& recipe =
			view.recipes[static_cast<std::size_t>(recipe_index)];
		capital_per_capacity = recipe.capital_per_capacity;
		recipe_id = recipe.id;
		for (int slot = 0; slot < recipe.input_count; ++slot) {
			unit_cost += recipe.input_qty[slot] / recipe.yield
				* ai_market(view, city_index, recipe.inputs[slot], kAiPrice);
		}
		// F0 (D-123): a receita é um LOTE com co-produção — o valor de mercado
		// de TODAS as saídas extras abate o custo, igual ao `pick_recipe` e à
		// margem da firma. Era o defeito do diagnóstico t138: sem o crédito, a
		// refinaria custava 45/0,45 = 100/t contra 78,61 da gasolina e a IA
		// nunca a escolhia, então gasolina/diesel/querosene ficavam em 0.
		for (int slot = 0; slot < recipe.byproduct_count; ++slot) {
			const int byproduct = recipe.byproducts[slot];
			if (byproduct < 0 || byproduct >= view.products) {
				continue;
			}
			double price = ai_market(view, city_index, byproduct, kAiPrice);
			if (price <= 0.0) {
				// Fallback único do co-produto sem mercado (t145): âncora
				// do catálogo, o mesmo valor do `pick_recipe` e da margem.
				price = ai_base_price(view, byproduct);
			}
			unit_cost -= recipe.byproduct_qty[slot] * price / recipe.yield;
		}
		unit_cost = std::max(0.0, unit_cost);
	} else if (context.input_product >= 0) {
		unit_cost += context.input_ratio
			* ai_market(view, city_index, context.input_product, kAiPrice);
	}
	// §15/D-060: aptidão < 1,0 reduz a produção → custo por tonelada produzida
	// sobe para custo ÷ aptidão (mesmo gate do privado/governo).
	if (!context.has_recipes && !ctx.templates.is_mineral(resource)) {
		if (product >= 0 && product < static_cast<int>(suitability.size())) {
			const double apt = suitability[static_cast<std::size_t>(product)];
			if (apt > 0.0 && apt < 1.0) {
				unit_cost = unit_cost / apt;
			}
		}
	}
	if (capital_per_capacity <= 0.0) {
		return;
	}
	const double margin = price - unit_cost;
	if (margin <= 0.0) {
		return;
	}
	// D-125: o retorno desconta a rampa de maturação, como no investidor
	// privado (`ai_expected_new_efficiency`). A cesta alimentar mantém o peso
	// cheio: a comida é prioridade declarada do grupo e o candidato só nasce
	// com escassez local.
	double ramp = 1.0;
	if (!is_food && context.tmpl != nullptr) {
		const City& city = ctx.ws.cities[static_cast<std::size_t>(city_index)];
		const EfficiencyClass cls = eff::classify_new(ctx.ws, city, product,
			recipe_index, context.input_product);
		ramp = ramp_efficiency(*context.tmpl, city_index, cls);
	}
	ResourceCandidate entry;
	entry.city = city_index;
	entry.resource = resource;
	entry.product = product;
	entry.margin = margin;
	entry.capital_per_capacity = capital_per_capacity;
	entry.recipe = recipe_id;
	entry.is_food = is_food;
	entry.price = price;
	entry.shortage = shortage;
	entry.desired = desired;
	entry.ramp = ramp;
	entry.supply_future = scope_supply;
	entry.demand_future = scope_demand;
	entry.real_gap = real_gap;
	out.push_back(std::move(entry));
}

double GroupDay::ramp_efficiency(const AiTemplate& tmpl, int city_index,
		EfficiencyClass cls) {
	const long long key = static_cast<long long>(tmpl.product)
		* (static_cast<long long>(EfficiencyClass::kRanch) + 1)
		+ static_cast<int>(cls);
	const auto found = caches.ramp_cache.find(key);
	if (found != caches.ramp_cache.end()) {
		return found->second;
	}
	const double value = ai_expected_new_efficiency(ctx, city_index, tmpl);
	caches.ramp_cache[key] = value;
	return value;
}

void GroupDay::load_signals() {
	// `_measure_pending_global`: capacidade futura em obras por produto, somada
	// em TODAS as cidades (ordem da tabela plana `c_*`).
	const AiView& view = ctx.view;
	caches.pending_global.assign(
		static_cast<std::size_t>(std::max(view.products, 0)), 0.0);
	for (std::size_t index = 0; index < view.c_output.size(); ++index) {
		const int product = view.c_output[index];
		if (product >= 0 && product < view.products) {
			caches.pending_global[static_cast<std::size_t>(product)] +=
				view.c_capacity[index];
		}
	}
	// [MT] politica de IDE congelada do dia (primeira linha vence, igual ao
	// lookup linear original).
	caches.policy_cache.clear();
	for (const FdiPolicy& entry : ctx.ws.fdi_policies) {
		const std::string key = entry.nation + "|" + entry.sector;
		if (caches.policy_cache.find(key) != caches.policy_cache.end()) {
			continue;
		}
		FdiPolicyRow row;
		row.mode = entry.mode;
		row.min_local = entry.min_local;
		caches.policy_cache.emplace(key, row);
	}
	// [MT] incumbentes construidos no prefixo (era lazy no primeiro candidato
	// IDE); mesmo conteudo, agora imutavel no THINK.
	caches.incumbents.clear();
	for (std::size_t index = 0; index < view.i_city.size(); ++index) {
		const int city_index = view.i_city[index];
		std::string city_nation;
		if (city_index >= 0 && city_index < view.cities) {
			city_nation = view.city_rows[
				static_cast<std::size_t>(city_index)].nation;
		}
		const std::string key =
			city_nation + "|" + view.i_resource[index];
		caches.incumbents[key].insert(view.i_owner_group[index]);
	}
	// [MT] R5 (D-126): conjunto de bloqueios do dia, uma varredura de
	// ws.buildings no prefixo (mesmo predicado de ai_risk::loss_blocked com
	// owner_id de grupo). Leitura somente no THINK.
	caches.loss_blocked.clear();
	if (ctx.ws.ai_brain.enabled && ctx.ws.crisis.enabled) {
		OGS_SIM_ZONE(kPhaseAiLossScan);
		const int limit = std::max(1, ctx.ws.ai_brain.block_loss_days);
		for (const Building& building : ctx.ws.buildings) {
			if (building.output_product < 0 || building.bankrupt
					|| building.loss_days < limit) {
				continue;
			}
			std::string group_id;
			const std::string& owner = building.owner;
			if (owner.rfind("national:", 0) == 0) {
				group_id = owner.substr(9);
			} else if (owner.rfind("foreign:", 0) == 0) {
				const std::string rest = owner.substr(8);
				const std::size_t at = rest.find('@');
				group_id = at == std::string::npos ? rest : rest.substr(0, at);
			}
			if (group_id.empty()) {
				continue;
			}
			caches.loss_blocked.insert(group_id + "|"
				+ std::to_string(building.output_product));
		}
	}
}

bool GroupDay::compute_food_secure(const AiView& view) const {
	// Satisfação alimentar média do mundo (== `light.p_satisfaction`): sem
	// cidade (status vazio) o mundo é considerado seguro.
	double total = 0.0;
	int count = 0;
	for (int city_index = 0; city_index < view.cities; ++city_index) {
		total += ai_pop(view, city_index, kAiSatisfaction);
		++count;
	}
	if (count == 0) {
		return true;
	}
	return total / static_cast<double>(count) >= kFoodSecureSatisfaction;
}

bool GroupDay::is_seed_city(int city_index) const {
	if (city_index < 0 || city_index >= ctx.view.cities) {
		return false;
	}
	const std::string& nation =
		ctx.view.city_rows[static_cast<std::size_t>(city_index)].nation;
	const auto found = caches.seed_city.find(nation);
	return found != caches.seed_city.end() && found->second == city_index;
}

double GroupDay::seed_capacity(const std::string& nation, int product) const {
	if (product < 0) {
		return 0.0;
	}
	const auto found = caches.nation_capacity.find(nation);
	if (found == caches.nation_capacity.end()
			|| product >= static_cast<int>(found->second.size())) {
		return 0.0;
	}
	return found->second[static_cast<std::size_t>(product)];
}

bool GroupApplier::recheck(int group_index,
		const Opportunity& opportunity) const {
	const AiView& view = ctx.view;
	if (group_index < 0
			|| group_index >= static_cast<int>(view.groups.size())
			|| opportunity.city < 0
			|| opportunity.city >= view.cities) {
		return false;
	}
	const AiGroupRow& group =
		view.groups[static_cast<std::size_t>(group_index)];
	const std::string& city_id =
		view.city_rows[static_cast<std::size_t>(opportunity.city)].id;
	const bool brain = ctx.ws.ai_brain.enabled;
	// 1. Lacuna viva do escopo (pending_add de grupos anteriores do ACT).
	if (brain) {
		const bool region_scope = opportunity.is_food
			? ctx.ws.ai_brain.scope_food == 0
			: ctx.ws.ai_brain.scope_other == 0;
		const int region = region_scope ? ai_risk::region_slot(
			ctx.state.brain_supply,
			view.city_rows[static_cast<std::size_t>(opportunity.city)]
				.landmass) : -1;
		const double supply_now = ai_risk::supply_effective(
			ctx.state.brain_supply, ctx.state, opportunity.product, region,
			region_scope);
		const double demand_now = ai_risk::demand_future(ctx.state.brain_supply,
			opportunity.product, region, region_scope,
			ctx.ws.ai_brain.demand_growth_days);
		const double gap_now = std::max(0.0, demand_now - supply_now);
		const double shortage_now = std::min(opportunity.shortage, gap_now);
		if (shortage_now < 0.5) {
			return false;
		}
	}
	// 2. Tetos de exposicao e anti-manada vivos.
	if (brain) {
		const double cash =
			group_index < static_cast<int>(ctx.state.group_cash.size())
			? ctx.state.group_cash[static_cast<std::size_t>(group_index)] : 0.0;
		const double credit =
			group_index < static_cast<int>(ctx.state.group_credit.size())
			? ctx.state.group_credit[static_cast<std::size_t>(group_index)]
			: 0.0;
		const int sector = ai_risk::sector_slot(ctx.state.brain_exposure,
			opportunity.product);
		const AiExposure* exposure = ai_risk::group_exposure(
			ctx.state.brain_exposure, group.id);
		AiExposure empty;
		if (exposure == nullptr) {
			empty.by_product.assign(static_cast<std::size_t>(
				ctx.state.brain_exposure.products), 0.0);
			empty.by_sector.assign(static_cast<std::size_t>(
				ctx.state.brain_exposure.sectors), 0.0);
			exposure = &empty;
		}
		if (!ai_risk::exposure_allows(ctx.ws.ai_brain, *exposure,
				opportunity.product, sector, opportunity.cost, cash + credit)) {
			return false;
		}
		const double existing_capacity = opportunity.product >= 0
			&& opportunity.product < static_cast<int>(
				ctx.state.brain_supply.world_capacity.size())
			? ctx.state.brain_supply.world_capacity[
				static_cast<std::size_t>(opportunity.product)]
			: 0.0;
		if (!ai_risk::herd_allows(ctx.state, ctx.ws.ai_brain,
				opportunity.product, opportunity.is_food, ctx.day,
				opportunity.capacity, existing_capacity)) {
			return false;
		}
	}
	// 3. Obra em andamento do mesmo produto na cidade (mesma regra de
	// action_group_invest).
	for (const ConstructionProject& in_flight : ctx.ws.construction_projects) {
		if (!in_flight.expand_existing && in_flight.city == city_id
				&& in_flight.output_product == opportunity.product) {
			return false;
		}
	}
	// 4. Caixa vivo do grupo, do parceiro e limite do banco.
	const Group* world_group = nullptr;
	const auto found_group = caches.world_groups.find(group.id);
	if (found_group != caches.world_groups.end()) {
		world_group = found_group->second;
	}
	if (world_group == nullptr) {
		return false;
	}
	double local_share = 0.0;
	if (opportunity.foreign && !opportunity.partner.empty()) {
		local_share = std::clamp(opportunity.local_share, 0.0, 1.0);
		if (local_share <= 0.0) {
			local_share = 0.3;
		}
		const std::string& city_nation =
			view.city_rows[static_cast<std::size_t>(opportunity.city)].nation;
		const Group* partner = nullptr;
		const auto found_partner = caches.world_groups.find(opportunity.partner);
		if (found_partner != caches.world_groups.end()) {
			partner = found_partner->second;
		}
		if (partner == nullptr || partner->origin_nation != city_nation
				|| partner->state_owned) {
			return false;
		}
		const double partner_cost = opportunity.cost * local_share;
		const double pcommitted = committed_construction(ctx.ws, city_id,
			opportunity.partner);
		if (pcommitted + partner_cost > partner->liquid_cash()) {
			return false;
		}
	}
	const double owner_cost = opportunity.cost
		- opportunity.cost * local_share;
	const double committed = committed_construction(ctx.ws, city_id, group.id);
	const double local_cash =
		group_index < static_cast<int>(ctx.state.group_cash.size())
		? ctx.state.group_cash[static_cast<std::size_t>(group_index)] : 0.0;
	const double credit =
		group_index < static_cast<int>(ctx.state.group_credit.size())
		? ctx.state.group_credit[static_cast<std::size_t>(group_index)] : 0.0;
	// `has_capital` vivo (caixa do grupo + credito restante) antes de decidir
	// se a obra cabe no fluxo de caixa local do dia.
	if (local_cash + credit < kMinCapital) {
		return false;
	}
	const double gap_request = opportunity.cost - local_cash;
	double max_borrow = 0.0;
	if (gap_request > 1e-9) {
		double limit = bank::credit_limit(ctx.ws, *world_group);
		const Bank* bank = bank::lender(
			static_cast<const WorldState&>(ctx.ws), *world_group);
		if (bank != nullptr) {
			limit *= bank_crisis::credit_factor(ctx.ws, *bank);
			limit = std::min(limit, bank::capacity(ctx.ws, *bank));
			if (!bank->absorbed_into.empty()) {
				limit = 0.0;
			}
		} else {
			limit = 0.0;
		}
		max_borrow = std::min(gap_request, std::max(0.0, limit));
	}
	if (committed + owner_cost > local_cash + max_borrow) {
		return false;
	}
	return true;
}

bool GroupApplier::execute(int group_index,
		const Opportunity& opportunity) {
	const AiView& view = ctx.view;
	const AiGroupRow& group =
		view.groups[static_cast<std::size_t>(group_index)];
	const std::string& city_id =
		view.city_rows[static_cast<std::size_t>(opportunity.city)].id;
	// `"GRP-" + id sem '-' + "-" + dia` (== `String(group["id"]).replace`).
	std::string group_tag;
	group_tag.reserve(group.id.size());
	for (const char letter : group.id) {
		if (letter != '-') {
			group_tag.push_back(letter);
		}
	}
	const std::string building_id =
		"GRP-" + group_tag + "-" + std::to_string(ctx.day);
	// C3 (D-107): se o capex passar do caixa local, o grupo toma crédito do
	// banco agregado ANTES da obra (o pedido é um comando A3 registrado no
	// log). O limite do dia já entrou em `group_credit` na visão do dia.
	const int cash_slot = group_index >= 0
			&& group_index < static_cast<int>(ctx.state.group_cash.size())
		? group_index : -1;
	if (cash_slot >= 0) {
		const double gap = opportunity.cost
			- ctx.state.group_cash[static_cast<std::size_t>(cash_slot)];
		if (gap > 1e-9) {
			const AiActionResult borrow = ai_emit_group_borrow(ctx, group.id,
				gap);
			if (borrow.cost > 0.0) {
				ctx.state.group_cash[static_cast<std::size_t>(cash_slot)] +=
					borrow.cost;
			}
		}
	}
	const AiActionResult result = ai_emit_group_invest(ctx, group.id, city_id,
		building_id, opportunity.resource, opportunity.product,
		opportunity.capacity, opportunity.recipe, opportunity.partner);
	if (!result.created) {
		return false;
	}
	ctx.state.brain_group_created += 1;
	// Mantém o caixa local em dia para as próximas decisões do mesmo dia.
	if (cash_slot >= 0) {
		ctx.state.group_cash[static_cast<std::size_t>(cash_slot)] -=
			result.cost;
	}
	return true;
}

// [MT] commit unico e serial do cache de preco esperado (pos-barraira).
void apply_brain_price_updates(AiContext& ctx,
		const std::vector<SlotScratch>& slots) {
	if (!ctx.ws.ai_brain.enabled) {
		return;
	}
	AiState& state = ctx.state;
	const AiBrainParams& params = ctx.ws.ai_brain;
	if (state.brain_cache_day != ctx.day) {
		state.brain_price_expected.clear();
		state.brain_cache_day = ctx.day;
	}
	std::unordered_set<std::uint64_t> applied;
	for (const SlotScratch& slot : slots) {
		for (const std::uint64_t key : slot.brain_order) {
			if (!applied.insert(key).second) {
				continue;
			}
			const auto found = slot.brain_cache.find(key);
			if (found == slot.brain_cache.end()) {
				continue;
			}
			const SlotScratch::BrainEntry& entry = found->second;
			if (entry.in_state_cache) {
				continue;
			}
			if (entry.append) {
				std::vector<double>& history = state.brain_price_history[key];
				int& last_day = state.brain_price_day[key];
				if (last_day != ctx.day) {
					history.push_back(entry.price);
					const std::size_t max_history = static_cast<std::size_t>(
						std::max(1, params.history_days));
					while (history.size() > max_history) {
						history.erase(history.begin());
					}
					last_day = ctx.day;
				}
			}
			state.brain_price_expected[key] = entry.value;
		}
	}
}

// [MT] reducao ordenada dos contadores/amostras do slot (na ordem do ACT).
void reduce_slot_counters(AiState& state, const SlotScratch& slot) {
	state.brain_group_attempts += slot.attempts;
	state.brain_group_rejected += slot.rejected;
	for (std::size_t gate = 0; gate < slot.gate_rejected.size(); ++gate) {
		state.brain_group_gate_rejected[gate] += slot.gate_rejected[gate];
	}
	state.brain_group_zero_revenue += slot.zero_revenue;
	state.brain_loss_blocked += slot.loss_blocked;
	state.brain_risk_rejected += slot.risk_rejected;
	state.brain_exposure_rejected += slot.exposure_rejected;
	state.brain_herd_rejected += slot.herd_rejected;
	for (const AiForecastSample& sample : slot.samples) {
		if (state.brain_group_samples.size() >= 10) {
			break;
		}
		bool seen_combo = false;
		for (const AiForecastSample& row : state.brain_group_samples) {
			if (row.product == sample.product && row.gate == sample.gate) {
				seen_combo = true;
				break;
			}
		}
		if (!seen_combo) {
			state.brain_group_samples.push_back(sample);
		}
	}
}

} // namespace

void AiGroupInvestor::run(AiContext& ctx) {
	GroupDay day(ctx);
	day.run();
}

} // namespace ogs

