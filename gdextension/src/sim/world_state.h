#pragma once
// Estado da simulação econômica (S5a-2 do docs/economy/core_refactor_plan.md).
// C++ puro (só STL, via sim_types.h) — nada de godot_cpp. É o "WorldState" que
// o SimCore (sim_core.*) recebe e muta a cada tick; a fachada EconomySim
// (economy_sim.*) guarda UM `WorldState ws_` e converte Godot <-> sim.

#include "sim_constants.h"
#include "sim_types.h"
#include "urban_types.h"
#include "blocks/power/power.h"
#include "sim/goods_data.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ogs {

// A2 — tabela de nomes -> índice inteiro. Só a fronteira de I/O (save, status,
// binding) vê strings; o caminho quente usa o índice.
//
// `names` fica em ORDEM LEXICOGRÁFICA: um mapa ordenado por índice tem, então,
// exatamente a mesma ordem de iteração do antigo std::map<std::string, ...> —
// somas em ponto flutuante dependem da ordem e não podem mudar.
struct NameTable {
	std::vector<std::string> names;               // índice -> nome
	std::unordered_map<std::string, int> lookup;  // nome -> índice

	void clear() {
		names.clear();
		lookup.clear();
	}
	int size() const { return static_cast<int>(names.size()); }
	// -1 quando o nome não está na tabela (ausência explícita).
	int find(const std::string& name) const {
		const auto found = lookup.find(name);
		return found == lookup.end() ? -1 : found->second;
	}
	const std::string& at(int index) const { return names[static_cast<std::size_t>(index)]; }
	// Acrescenta sem ordenar — SÓ no carregamento, antes de build().
	int intern(const std::string& name) {
		const auto found = lookup.find(name);
		if (found != lookup.end()) {
			return found->second;
		}
		const int index = static_cast<int>(names.size());
		names.push_back(name);
		lookup.emplace(names.back(), index);
		return index;
	}
	// Ordena e deduplica a partir do conjunto de nomes observado.
	void build(const std::vector<std::string>& source) {
		clear();
		std::vector<std::string> unique;
		unique.reserve(source.size());
		for (const std::string& name : source) {
			unique.push_back(name);
		}
		std::sort(unique.begin(), unique.end());
		unique.erase(std::unique(unique.begin(), unique.end()), unique.end());
		names = std::move(unique);
		lookup.reserve(names.size() * 2 + 8);
		for (std::size_t index = 0; index < names.size(); ++index) {
			lookup.emplace(names[index], static_cast<int>(index));
		}
	}
};

// A6 — cadência por sistema, escalonada. Cada sistema que sai do diário
// declara um período em dias; a cidade `index` roda o sistema quando
// `(dia - index) % período == 0`. É determinístico (dia + índice bastam, sem
// cursor) e espalha o trabalho: em vez de as 834 cidades fecharem o mês no
// mesmo dia, ~28 por dia. `period <= 1` faz TODAS as cidades rodarem todo dia
// (interruptor de teste; não reproduz o calendário antigo).
inline bool cadence_due(int day, std::size_t index, int period) {
	if (period <= 1) {
		return true;
	}
	const int offset = static_cast<int>(index % static_cast<std::size_t>(period));
	return ((day - offset) % period + period) % period == 0;
}

// Períodos por classe de sistema (A6). Serializado no save (v15): mudar o
// período muda QUANDO cada cidade fecha o mês/semana, então é estado do mundo.
struct CadenceState {
	// Semanal: decisões de abertura/fechamento dos negócios de serviço e a
	// agenda da IA privada/governo.
	int weekly_period = 7;
	// Mensal: preço do solo/zona, fechamento do mês de moradia, fluxo mensal da
	// prefeitura e agenda da IA de grupos.
	int monthly_period = 30;
};

// ---------------------------------------------------------------------------
// D-125 — EFICIÊNCIA DE PRODUÇÃO (estilo HOI4). Espelho C++ dos defaults de
// balanceamento declarados em data/definitions/production/efficiency.json.
// NÃO são dado observado: são regras do jogo (ajustáveis pelo dono). O JSON é
// a fonte de balanceamento; `set_efficiency_params` sobrescreve estes campos e
// o bloco `definitions.efficiency` do save preserva o que foi aplicado.
//
// Curva por classe: linear em dias de operação, `start` no dia 1, `mid` em
// `mid_days` e 1.0 em `full_days` (>= mid_days). Equipamento multiplica o
// passo diário por `equipment_rate_boost` e eleva o teto de `cap_without`
// para 1.0.
// ---------------------------------------------------------------------------
struct EfficiencyCurve {
	EfficiencyCurve() = default;
	EfficiencyCurve(double first, double middle, double middle_days,
			double maturity_days)
		: start(first), mid(middle), mid_days(middle_days),
		  full_days(maturity_days) {}
	double start = 0.30;
	double mid = 0.90;
	double mid_days = 90.0;
	double full_days = 180.0;
};

struct EfficiencyParams {
	// Espelho EXATO de data/definitions/production/efficiency.json: se o JSON
	// não carregar, a simulação usa estes valores e não diverge do arquivo.
	EfficiencyCurve factory{0.30, 0.90, 90.0, 180.0};
	EfficiencyCurve refinery{0.30, 0.90, 90.0, 180.0};
	EfficiencyCurve mine{0.25, 1.0, 240.0, 240.0};
	EfficiencyCurve farm{0.20, 1.0, 365.0, 365.0};
	EfficiencyCurve ranch{0.20, 1.0, 540.0, 540.0};
	// Equipamento (trator / máquina de mineração).
	double equipment_cap_without = 0.85;
	double equipment_rate_boost = 1.5;
	double equipment_fuel_per_capacity_day = 0.0002;
	int equipment_fuel_product = -1;  // resolvido no set_goods (diesel)
	// Dias de transição sem produção na troca de produto.
	int transition_factory_days = 7;
	int transition_refinery_days = 7;
	int transition_military_days = 14;
	int transition_semiconductor_days = 30;
	int transition_mode_days = 3;
	// Retenção da eficiência antiga (mesma família = goods.json.sector).
	double retention_same_family = 0.60;
	double retention_other = 0.0;
	// Modos da refinaria (frações do lote de petróleo: gasolina, diesel, querosene).
	double mode_shares[3][3] = {
		{0.45, 0.29, 0.09},
		{0.38, 0.36, 0.09},
		{0.40, 0.28, 0.15},
	};
	int refinery_gasoline = -1;
	int refinery_diesel = -1;
	int refinery_jet = -1;
	// IA: só troca de modo quando o ganho cobre a transição.
	int ai_mode_cooldown_days = 30;
	int ai_mode_payback_days = 90;
	double ai_mode_min_gain = 0.05;
};

// B1 — estrutura etária observada por nação (age_structure_2026.json). É uma
// DEFINIÇÃO estática (não entra no save nem no tick): a demografia por coortes
// vem depois. Os cinco `band` seguem a ordem do arquivo:
//   0 = 0-14, 1 = 15-24, 2 = 25-44, 3 = 45-64, 4 = 65+.
// Os valores são frações da população; `valid` falso = sem dado para a nação.
struct AgeStructure {
	double band[5] = {};
	double frac_18_49 = 0.0;
	double births_per_1000 = 0.0;
	double deaths_per_1000 = 0.0;
	double tfr = 0.0;
	bool valid = false;
};

// R5a — estrutura etária de OITO faixas (age_structure_8bands_2026.json).
// Mesma fonte/ano/SHA do arquivo de cinco faixas; `band` é a fração da
// população e `female_share` a fração feminina DENTRO da faixa. Definição
// estática, como `AgeStructure` (não é estado do mundo).
struct AgeStructure8 {
	double band[8] = {};
	double female_share[8] = {};
	double births_per_1000 = 0.0;
	double deaths_per_1000 = 0.0;
	// R5c: TFR do WPP (2026) e `k_tfr` derivado no load desta mesma entrada
	// (`tfr` = WPP puro; modificadores OFF). `k_tfr` tem dimensao [1/ano]:
	// k = (CBR/1000) / (TFR * W15-49/P). `k_valid=false` (TFR ou mulheres
	// ferteis ausentes) mantem o caminho CBR legado e publica
	// `tfr_k_source = "none"`; nunca se interpola k.
	double tfr = 0.0;
	double k_tfr = 0.0;
	double w15_49_frac = 0.0;
	// Erro relativo de identidade do dia 0 (motor TFR vs CBR do arquivo),
	// calculado no load a partir da MESMA conta da semeadura. E' diagnostico
	// estatico (nao muda com o tempo nem com o save).
	double seed_identity_error = 0.0;
	bool k_valid = false;
	bool valid = false;
};

// R5c - mortalidade por faixa (mortality_by_age_2026.json, D6/R5-D10).
// `weight` e' o indice de mortalidade relativa por faixa da WPP2024
// (mortes_i/pop_i normalizado para media 1 ponderada por populacao). Ele
// REFINA o gradiente DENTRO de cada par de 8 faixas (25-34/35-44,
// 45-54/55-64, 65-74/75+) sem mudar a massa de mortes da faixa antiga: a
// duplicacao de `kAgeDeathWeight` continua sendo o fallback declarado.
struct MortalityByAge8 {
	double weight[8] = {};
	double e0_wpp = 0.0;
	bool valid = false;
};

// R5e - escolaridade por faixa (education_attainment.json, pipeline D1).
// `years[band]` e' o `yr_sch` medio do Barro-Lee 2010 das 8 faixas; a faixa
// 0-14 e' 0 por construcao. `share[band][3]` e' o share_level de ATENDIMENTO
// gravado pelo builder (lu+lp / ls / lh): diagnostico declarado, NAO gate de
// identidade de anos (R5.md §R5e). Nacao ausente no arquivo fica fora do mapa:
// no_data honesto, nunca interpolacao.
struct EducationAttainment {
	double years[8] = {};
	double share[8][3] = {};
	int year = 0;
	bool valid = false;
};

// R5f - trajetoria de urbanizacao por nacao (urban_trajectory_wup.json, D2).
// `delta[y - base_year] = WUP(y) - WUP(base_year)` e' a VARIACAO da serie, a
// ancora do R5f (o nivel do WUP nunca e' perseguido, §2.6/N1). `share` guarda
// o nivel (WUP) apenas para o diagnostico `nation_urban_gap_definition`.
// Definicao ESTATICA: nao entra no save. Nacao ausente fica fora do mapa e
// continua no mecanismo de gap de utilidade (migration_anchor = "none").
struct UrbanTrajectory {
	static constexpr int kMaxYears = 64;
	double delta[kMaxYears] = {};
	double share[kMaxYears] = {};
	int base_year = 0;
	int last_year = 0;
	bool valid = false;

	// Interpolacao linear entre os anos da serie (o passo mensal e' 1/12 do
	// anual). Antes da base = 0 (DeltaWUP(base) = 0 por definicao); depois do
	// ultimo ano a serie fica no ultimo valor (nunca extrapolamos).
	double delta_at(double years_since_base) const {
		if (!valid || last_year <= base_year || years_since_base <= 0.0) {
			return 0.0;
		}
		const double span = double(last_year - base_year);
		const double position = std::clamp(years_since_base, 0.0, span);
		const int index = std::min(static_cast<int>(position),
			last_year - base_year);
		if (index >= last_year - base_year) {
			return delta[last_year - base_year];
		}
		const double fraction = position - double(index);
		return delta[index] + (delta[index + 1] - delta[index]) * fraction;
	}

	double share_at(double years_since_base) const {
		if (!valid || last_year <= base_year) {
			return 0.0;
		}
		const double span = double(last_year - base_year);
		const double position = std::clamp(years_since_base, 0.0, span);
		const int index = std::min(static_cast<int>(position),
			last_year - base_year);
		if (index >= last_year - base_year) {
			return share[last_year - base_year];
		}
		const double fraction = position - double(index);
		return share[index] + (share[index + 1] - share[index]) * fraction;
	}
};

// R5f - diagnostico do ultimo fechamento nacional (status/gates; nao e' save).
struct MigrationNationDiag {
	double u0 = 0.0;
	double urban_share = 0.0;
	double target_delta = 0.0;
	double flow = 0.0;
	double wup_level_2026 = 0.0;
	bool has_data = false;
	bool capped = false;
	long long capped_months = 0;
};

// R5c - deriva `k_tfr` [1/ano] do dado ja' carregado, replicando EXATAMENTE a
// semeadura das celulas (`seed_pool_from_data`): fracoes do arquivo e o
// residuo de arredondamento (1 - Sigma) na maior faixa, como `close_sum`.
// W15-49 = mulheres de 15-24, 25-34, 35-44 + phi de 45-54. Com o mesmo W nos
// dois lados, o nascimento do dia 0 e' o CBR do arquivo por construcao:
//   k = (CBR/1000) / (TFR * W15-49/P)   [1/ano]   (R5_plano §2.3/N13)
// TFR <= 0 ou W15-49 <= 0: k_valid = false (caminho CBR legado; nunca k
// interpolado).
inline void derive_tfr_k(AgeStructure8& structure) {
	double share_sum = 0.0;
	int largest = 0;
	for (int band = 0; band < 8; ++band) {
		share_sum += structure.band[band];
		if (structure.band[band] > structure.band[largest]) {
			largest = band;
		}
	}
	double w15_49 = 0.0;
	for (int band = 1; band <= 3; ++band) {
		w15_49 += structure.band[band] * structure.female_share[band];
	}
	w15_49 += kTfrPhi4549 * structure.band[4] * structure.female_share[4];
	const double residual = 1.0 - share_sum;
	const double factor = largest == 4 ? kTfrPhi4549
		: (largest >= 1 && largest <= 3 ? 1.0 : 0.0);
	w15_49 += residual * structure.female_share[largest] * factor;
	structure.w15_49_frac = w15_49;
	structure.k_tfr = 0.0;
	structure.k_valid = false;
	if (structure.tfr > 0.0 && w15_49 > 0.0) {
		structure.k_tfr = (structure.births_per_1000 / 1000.0)
			/ (structure.tfr * w15_49);
		structure.k_valid = structure.k_tfr > 0.0;
	}
	const double cbr_rate = structure.births_per_1000 / 1000.0;
	structure.seed_identity_error = cbr_rate > 0.0
		? std::fabs(structure.k_tfr * structure.tfr * w15_49 - cbr_rate)
			/ cbr_rate : 0.0;
}

// C2a (D-103) — série MENSAL do CPI por nação. Só MEDIÇÃO: guarda o índice
// medido a cada 30 dias (o modelo tem 12 meses de 30 dias = anel de 13
// amostras, o que dá 12 meses de intervalo) para a inflação anual. O CPI é a
// cesta do G2 (ver `central_bank::cpi_by_nation`).
struct CpiHistory {
	double samples[13] = {};
	int sample_day[13] = {};
	int count = 0;
};

// ---------------------------------------------------------------------------
// D-126 — SOBREVIVÊNCIA EM CRISE. Espelho C++ dos defaults de balanceamento
// declarados em `data/definitions/economy/crisis.json`. NÃO são dado observado:
// são regras do jogo (rescisão, crédito de giro, deságio de liquidação,
// hibernação, leilão e redução de área). O JSON é a fonte de balanceamento;
// `set_crisis_params` sobrescreve e o bloco `definitions.crisis` do save v41
// preserva o que foi aplicado. A ordem da reação é fixa e não é parâmetro:
// corte -> demissão -> crédito -> liquidação -> hibernação -> leilão.
// ---------------------------------------------------------------------------
struct CrisisParams {
	bool enabled = true;
	int cut_days = 5;
	int layoff_days = 20;
	double layoff_share = 0.25;
	double layoff_min_jobs_share = 0.10;
	double severance_days = 60.0;
	int layoff_cooldown_days = 30;
	int credit_days = 30;
	double credit_working_days = 60.0;
	double credit_asset_share = 0.5;
	double credit_rate_add = 0.02;
	int credit_renegotiation_days = 15;
	double credit_penalty = 0.05;
	int credit_max_renegotiations = 1;
	int liquidate_days = 40;
	double liquidation_discount = 0.30;
	double liquidation_share = 0.5;
	int mothball_days = 50;
	double mothball_opex_share = 0.10;
	double mothball_efficiency_retention = 0.60;
	double reopen_cost_per_capacity = 20.0;
	int reopen_signal_days = 10;
	int mothball_grace_days = 60;
	int bankrupt_days = 60;
	double auction_discount = 0.30;
	double auction_state_share = 0.5;
	double farm_area_reduction = 0.25;
	int farm_area_reduction_days = 30;
	// D-126 (correção): margem de reserva de pico da REDE. O despacho E2/E3
	// não declara margem de reserva (o mérito só cobre a demanda do dia);
	// este default de balanceamento é o que define a capacidade FIRME que a
	// crise deve manter ativa: pico × (1 + margem). Usinas além desse prefixo
	// por custo marginal são excedentes e podem hibernar; as necessárias não.
	double power_reserve_margin = 0.15;
};

// ---------------------------------------------------------------------------
// D-131 — CÉREBRO ECONÔMICO DA IA (fase A: previsão de caixa + preço
// esperado). Espelho C++ dos defaults declarados em
// `data/definitions/economy/ai_brain.json`. NÃO são dado observado: são
// regras de balanceamento declaradas. `set_ai_brain_params` sobrescreve e o
// bloco `definitions.ai_brain` do save v42 preserva o que foi aplicado.
// `enabled=false` (default) mantém as decisões da IA bit a bit como antes.
// ---------------------------------------------------------------------------
struct AiBrainParams {
	// D-131 fase C: o default do JOGO (ai_brain.json) é ligado; este default
	// compilado continua `false` como fallback de save/mundo sem o bloco. O
	// caminho desligado por override (`enabled=false`) é o que garante a
	// equivalência bit a bit nos testes.
	bool enabled = false;
	// R1 — previsão de fluxo de caixa mensal.
	int month_days = 30;
	int months_max = 12;
	int trough_months_max = 6;
	double capital_share = 0.35;
	// R2 — concorrência. `scope_food`/`scope_other` são o enum declarado do
	// JSON (`region` = 0, `world` = 1); o save grava os nomes e o loader
	// converte de volta. A janela da média móvel de demanda é `demand_growth_days`.
	int scope_food = 0;
	int scope_other = 1;
	int demand_growth_days = 30;
	// R3 — preço esperado (média móvel + castigo por excesso).
	int trend_days = 30;
	int history_days = 60;
	double trend_min = 0.5;
	double trend_max = 2.0;
	double elasticity = 0.35;
	double price_floor = 0.60;
	// R4 — exposição e anti-manada (fase B; os defaults já entram no save).
	double max_good_share = 0.35;
	double max_sector_share = 0.60;
	int max_goods_per_agent = 8;
	int max_new_plants_per_good_30d = 3;
	double max_new_capacity_share_30d = 0.25;
	double food_multiplier = 2.0;
	// R5 — vínculo com a D-126.
	int block_loss_days = 30;
	// G2 (spec G2_bootstrap_industrial.md §3): piso de demanda potencial na
	// visão da IA. `enabled` é o default compilado desligado; o jogo liga pelo
	// ai_brain.json. Com `enabled=false` o snapshot não executa o bloco.
	bool potential_enabled = false;
	double potential_discount = 0.5;
	double potential_cap = 1.0;
	// G2 (perf): o piso por cidade e recalculado no dia 0 e a cada N dias
	// (`potential_demand.recompute_days` no ai_brain.json). Entre recalculos
	// vale o valor cacheado -- mensal de proposito, o piso nao acompanha a
	// populacao dia a dia. 1 reproduz o calculo diario antigo.
	int potential_recompute_days = 30;
	// G2 (perf): varredura mensal escalonada do investidor. Com o cerebro
	// ligado, a cidade/grupo `i` so avalia candidatos quando
	// `(dia - i) % scan_interval_days == 0` (offset deterministico, sem
	// cursor no save). Entre varreduras nao ha candidato novo; obras em
	// andamento seguem normais. `enabled=false` ignora este campo e mantem a
	// cadencia antiga (semanal/mensal do CadenceState), bit a bit.
	int scan_interval_days = 30;
};

// ---------------------------------------------------------------------------
// G2 — BOOTSTRAP INDUSTRIAL (spec G2_bootstrap_industrial.md §2).
//
// Definição estática vinda de `data/definitions/economy/bootstrap_industry.json`
// pelo `set_bootstrap_industry` antes de `initialize_world`. NÃO entra no save
// (como `age_structures`): o mundo que nasce já carrega as plantas semeadas.
// `enabled=false`/arquivo ausente = vetor vazio = zero build (mundo idêntico).
// ---------------------------------------------------------------------------
struct BootstrapProducer {
	std::string nation;  // ISO3 do dado; "outros" = residual declarado
	double share = 0.0;
};

struct BootstrapGood {
	std::string id;            // id do bem em goods.json
	std::string source;        // citação da participação real
	std::string params_source; // declared:balancing quando não há fonte
	// G3 (D-G3-1): fração da âncora semeada por bem/lote. 0 = herda
	// `BootstrapIndustry::seed_fraction` (comportamento G2 inalterado).
	double seed_fraction = 0.0;
	// G3 (correção 2): teto da planta em t/dia por 100 mil habitantes
	// simulados, proporcional à cidade-alvo. 0 = usa o teto fixo
	// `BootstrapIndustry::capacity_max` (caminho G2 inalterado). Quando > 0, o
	// alvo do país é dividido pelo número de cidades-alvo e cada planta só é
	// limitada por `valor × população / 100 000` (fábricas de massa são grandes;
	// centenas de plantas minúsculas saturam a semeadura e custam mais tick).
	double max_plant_capacity_per_100k = 0.0;
	// G3 (L2): bem-insumo sem âncora de demanda final própria. Quando declarado,
	// o alvo mundial da semente é o consumo do bem pelos planos JÁ SEMEADOS do
	// bem-fonte (capacidade × qty / yield da receita escolhida), e não
	// `âncora × seed_fraction`. As participações distribuem esse total e são
	// normalizadas sem o residual "outros" (o insumo do lote precisa ser
	// coberto). O bem-fonte deve ser declarado antes deste no JSON.
	std::string capacity_from;
	// G3 (L2, correção 2): `funding` do bem. `true` (ausente/"budget") mantém o
	// caminho G2: a planta só nasce se couber no `budget_share` do orçamento
	// municipal e o custo é debitado. `false` ("none") marca ENTRADA NOVA que é
	// ativo herdado do dia 0 (o mundo real nasce construído): o plano não
	// consome orçamento e a construção não debita nem credita o setor de obras.
	// O custo continua gravado na planta (valor de livro).
	bool funded = true;
	std::vector<BootstrapProducer> producers;
};

struct BootstrapIndustry {
	bool enabled = false;
	bool loaded = false;
	double budget_share = 0.50;
	double seed_fraction = 0.10;
	double capacity_min = 0.05;
	double capacity_max = 20.0;
	int max_cities_per_nation = 1;
	// Insumos primários usados no critério de cidade (§2.3 regra 4).
	std::vector<std::string> score_inputs;
	// Bens na ordem declarada do JSON (ordem da semeadura).
	std::vector<BootstrapGood> goods;
};

// Diagnóstico da semente (status; não vai ao save).
struct BootstrapPlanRow {
	std::string good;
	std::string nation;
	std::string city;
	double capacity = 0.0;
	double cost = 0.0;
	int recipe = -1;
	bool seeded = false;
	// G3 (L2, correção 2): herda o `funding` do bem; `false` = não debita
	// orçamento na execução da semente.
	bool funded = true;
	// "" | "no_city" | "budget" | "capacity" | "no_recipe" | "no_anchor" |
	// "no_input_need" | "no_producer". "capacity" só aparece em bem não
	// financiado (o que sobra não é falta de orçamento, é teto de planta).
	std::string reason = "";
};

// R2a (rework.banks) - CAPITAL + DEPOSITOS DE FUNDING. Flags do bloco
// `banks` de rework.json (defaults DESLIGADOS: sem o bloco, o mundo e o de
// antes). `capital` liga seed/adequacao/dividendo; `deposits` liga o sweep
// regional/empresas e o claim `deposits_funding`. `resolution` e do R2c e
// fica apenas declarado nesta fase.
struct BanksRework {
	bool enabled = false;
	bool capital = false;
	bool deposits = false;
	bool resolution = false;
	// Meta de adequacao (equity/loans) e piso de caixa do dividendo.
	double dividend_target_ratio = 0.10;
	double dividend_cash_floor_ratio = 0.10;
	// Seed P1: privado no dia 0; publico no fecho mensal, limitado ao caixa do
	// Tesouro acima de `floor_days` de gasto.
	bool seed_enabled = true;
	double seed_floor_days_treasury = 3.0;
	double seed_public_month_frac = 0.10;
	double seed_public_min_ticket_frac = 0.25;
	// Depositos: colchao protegido (meses da cesta alimentar) e alocacao.
	double protected_food_months = 6.0;
	double alloc_min_capital_ratio = 0.08;
	double alloc_pendulum_month = 0.10;
	double alloc_w_rel = 0.50;
	double alloc_w_sol = 0.35;
	double alloc_w_pend = 0.15;
	double liquidity_min_reserve_ratio = 0.10;
	// R2c: leilao de carteira (desagio privado/publico) e teto do charter
	// publico emergencial (fracao do PIB anual e meses da receita mensal).
	double auction_discount_private = 0.30;
	double auction_discount_public = 0.45;
	double charter_max_pct_gdp = 0.005;
	double charter_max_treasury_months = 3.0;
	// §12.6.3-C (R6): FUNDO de capitalizacao do banco publico para o credito
	// de capacidade. Ligado, o Tesouro injeta o gap de capital de UM pedido
	// (earmark por pedido, nunca lump-sum) e o banco empresta na mesma
	// chamada. `max_pct_gdp` = teto do estoque acumulado do fundo (fracao do
	// PIB anual do modelo); `ticket_frac` = fracao do caixa do Tesouro acima
	// do piso transferida em DINHEIRO por mes; `floor_days` = dias de gasto
	// publico protegidos (os MESMOS numeros do `capitalize_public_monthly`).
	// O resto do gap vira divida publica (rescue_with_debt, valvula de 1% do
	// M0/dia). OFF = nenhuma linha da regra roda (mundo bit a bit).
	bool capacity_fund = false;
	double capacity_fund_max_pct_gdp = 0.0025;
	double capacity_fund_ticket_frac = 0.10;
	double capacity_fund_floor_days = 3.0;
	// Diagnostico honesto: "world_new" | "loaded_save" | "no_model_gdp" |
	// "disabled".
	std::string seed_source = "disabled";
	// O seed privado já rodou neste mundo (impede dupla semeadura quando
	// `set_bank_definitions` e `set_bank_seed` são chamados em sequência).
	bool seeded = false;
	// Configuracao invalida (capital/deposits sem enabled/regional_cash, ou
	// deposits sem capital): mensagem para log/status; a sub-flag invalida e
	// tratada como desligada.
	std::string config_error;
};

// R2a - dado do seed por nacao (data/definitions/economy/bank_seed.json).
// `steady_loans` e o unico numero que define o ALVO DO MODELO por nacao
// (capital_to_loans_target x steady_loans); a referencia real fica como gap
// publicado, nunca como injecao. Campo sem dado = 0 (ausencia declarada).
struct BankSeedRow {
	double steady_loans = 0.0;
	double model_gdp_annual = 0.0;
	double capital_pct_gdp = 0.0;
	double capital_to_assets = 0.0;
	double reference_target = 0.0;
	bool has_capital_pct_gdp = false;
	std::string confidence = "no_data";
	std::vector<std::string> roles_present;
};

struct BankSeed {
	bool loaded = false;
	double capital_to_loans_target = 0.10;
	std::map<std::string, BankSeedRow> nations;
};

// R3 (rework.external): flags do setor externo. O R3.0 entrega so `probe`
// (sonda de leitura); as demais sub-flags ficam reservadas para R3a-R3e e nao
// tem efeito no nucleo enquanto nao forem implementadas.
struct ExternalRework {
	bool probe = false;
	bool national_layer = false;
	// R3b: frete ao dono da frota. Ligada, TODO frete (domestico e
	// internacional, camada nacional incluida) e creditado ao setor privado da
	// regiao de ORIGEM do embarque; `transport_cash` deixa de receber. A chave
	// do rework.json e `freight_owner` (aceita o alias `freight`).
	bool freight_owner = false;
	bool world_trade = false;
	// R3d (§2.10/§2.7): servicos exportados com comprador REAL (outra nacao,
	// caixa `service_external_room`) e renda externa de subsistencia com os
	// DOIS tetos em serie. Desligada, o fantasma continua comprando servicos e
	// pagando a renda sem teto - mundo bit-identico ao R3c.
	bool services_grant = false;
	bool bop = false;
	// ESCALA §17.13/B2 (rework.external.port_budget): teto de embarques
	// derivado dos portos. Default FALSE; so' vale com `ports_day0` +
	// `day0_realistic` ON (mundo novo). Ligado, o lote maritimo e' limitado
	// por min(resto do cais vendedor, resto do cais comprador), a reserva de
	// comida e' subtraida por cais antes das camadas nacional/mundial e os
	// tetos de CONTAGEM viram instrumentacao (a guarda de laco vem da frota).
	// Configuracao de fluxo: nao vai ao save.
	bool port_budget = false;
	// ESCALA §19.13 (rework.external.b2b_v1): canal de FLUXO comprador-grande
	// -> produtor. Default FALSE; exige `national_layer` e `world_trade` (o
	// loader desliga e avisa quando o combo nao vale). Ligado, o contrato de
	// fluxo roda antes do spot nas camadas nacional/mundial, sem o proxy por
	// habitante, e alimenta o alvo do produtor com um termo de fluxo. OFF =
	// nenhuma fase/campo novo (bit-identico ao mundo sem a flag).
	bool b2b_v1 = false;
	// R3d (§2.7, decisao do dono de 28/11/2026): tetos em serie da renda de
	// subsistencia, so com `services_grant`.
	//  1) fluxo: grant_nominal <= `grant_share_cap` x `M_exX` (0,25%/dia);
	//  2) estoque: `P_RoW = -X <= position_cap_multiple` x `M_exX` (1,0x).
	// Sao defaults DECLARADOS (balanceamento, nao dado observado). O corte e
	// progressivo: primeiro os 3 quintis superiores; o piso dos 2 inferiores
	// nunca e cortado - quando o teto prende, o excedente do piso e pago pelo
	// Tesouro como transferencia domestica (nao cresce a posicao externa).
	double grant_share_cap = 0.0025;
	double position_cap_multiple = 1.0;
	// R3d (§2.7): interruptor da fase politica (default false). Ligado, a renda
	// de subsistencia nao e paga; o mundo do R3 ja vive sem ela.
	bool grant_sunset = false;
	// R3b: fracao diaria com que o estoque LEGADO de `transport_cash` volta ao
	// setor privado (rampa). Default declarado: 0,5%/dia (~84% devolvido em um
	// ano, ~38% em 90 d), pequeno o bastante para nao ser choque; e um numero
	// de BALANCE, nao dado observado. 0 = nao devolve (so o fluxo novo muda).
	double transport_cash_return_daily_frac = 0.005;
};

// R4 (rework.prices) - flags do pilar de PRECOS. As flags MESTRE
// (`floor_cost`/`arbitrage`) tem defaults COMPILADOS OFF: um mundo sem
// definitions (CLI/testes) continua com a regra de hoje, como no
// `ExternalRework` legado. O loader NAO aplica default true: o flip do R4c e'
// explicito no rework.json. No R4a `floor_cost` liga o piso = custo variavel
// (`prices.cpp`/`production.cpp`); as demais seguem so' reservadas/publicadas.
// `arb_sell` (R4b-2) e' sub-parametro da perna de venda, default true, e fica
// inerte enquanto `arbitrage` for false.
struct PricesRework {
	bool floor_cost = false;
	bool arbitrage = false;
	// R4b-2: sub-parametro da perna de VENDA. A perna de compra (R4b-1) e' a
	// passada `arbitrage`; a venda roda na MESMA passada, depois da compra.
	// Default `true` preserva o encadeamento do §4.2 (o ON do R4b-2 e' o ON do
	// R4b-1 com a perna de venda); `false` reproduz o ON do R4b-1 bit a bit e e'
	// o braco OFF/controle da sub-fase. Nao e' um flip do jogo: `arbitrage`
	// continua sendo o unico interruptor do R4c2.
	bool arb_sell = true;
	// D5: exclusao da comida da arbitragem. `true` e' combinacao nao suportada
	// (tratada como false com motivo em `config_note`).
	bool arb_food = false;
	// D14/D5/D6: defaults DECLARADOS de balanceamento, nao dado observado.
	double arb_min_spread = 0.05;
	double arb_cover_days = 1.0;
	double arb_min_cover_days = 0.5;
	double bubble_multiple = 3.0;
	// Diagnostico honesto de configuracao invalida (combinação de flags).
	std::string config_note;
};

// R5 (rework.people) — flags de PESSOAS. Defaults COMPILADOS OFF, como
// `PricesRework`: um mundo sem definitions (CLI/testes) fica bit a bit no
// mundo de hoje. O R5a liga `cohorts` (estrutura 8×5 + save v46); as demais
// flags entram nas sub-fases seguintes e, por ora, são validadas mas não
// mudam regra. Combinações inválidas (maslow/tfr/employment/education sem
// `cohorts`) são desligadas com o motivo em `config_note` (N10).
struct PeopleRework {
	bool cohorts = false;
	bool maslow = false;
	bool tfr = false;
	bool employment = false;
	bool education = false;
	bool migration = false;
	// R5e-QA (DIAGNOSTICO, laboratorio): bits que NAO existem no rework.json e
	// ficam false no jogo/gates. `education_floor_off` mantem a escolaridade ON
	// mas devolve o piso salarial ao valor base (sem o escalonamento por nivel
	// do R5d), para separar o "piso herdado" do efeito da composicao
	// educacional. `education_parametric_mix` mantem `education[3]` derivada das
	// celulas mas NAO reescreve `stratum_education_mix` (fica o mix parametrico
	// declarado), para separar a composicao das celulas do estrato herdado.
	bool education_floor_off = false;
	bool education_parametric_mix = false;
	// Declarados no plano, usados só quando a flag da sub-fase estiver ON.
	double cushion_months = 6.0;
	double study_premium_threshold = 1.10;
	std::string education_seed = "none";
	// Arrays de 3 (degraus 2, 3, 4) do §4.1; `valid` só é true quando os três
	// valores vieram do JSON (null = a calibrar na fase). O R5a não os lê: o
	// bloco é parseado, validado e publicado para o laboratório do R5b.
	double maslow_elasticity[3] = {};
	double maslow_income_exponent[3] = {};
	bool maslow_elasticity_valid = false;
	bool maslow_income_exponent_valid = false;
	// `tfr_exponents` (R5c) e as taxas do pendulo (R5d): opcionais, null no
	// fechamento. Guardados para auditoria/get_rework_params.
	double tfr_exponent_income = 0.0;
	double tfr_exponent_education = 0.0;
	double tfr_exponent_urban = 0.0;
	bool tfr_exponents_valid = false;
	double match_rate_month = 0.0;
	double separation_rate_month = 0.0;
	bool employment_rates_valid = false;
	std::string config_note;
};

// R3c - preco mundial emergente. Por produto, guarda os ultimos 30 dias
// fechados (janela de CALENDARIO) com o valor/volume CIF das transacoes
// internacionais executadas. Dia com menos de `kMinTxns` transacoes ou sem
// volume e `carried` (peso 0 no MA30); nunca se interpola. O indice e
// informativo no R3c: nao reescreve o preco local, apenas alimenta a sonda e
// as fases seguintes. Runtime puro: nao entra no save; com a flag OFF o mundo
// fica bit-identico ao anterior.
struct WorldPrice {
	static constexpr int kWindowDays = 30;
	static constexpr int kMinTxns = 3;
	// Bonus de permanencia declarado (tie-break de ORDENACAO, nao preco):
	// o fornecedor de ontem tem 1% de vantagem na escada do matching.
	static constexpr double kSupplierBonus = 0.01;
	// R3c (plano 2.3): volume minimo do dia como fracao do volume do bem na
	// janela de 30 d. O plano NAO declara um valor (so o nome do parametro);
	// 1% e o default PROVISORIO declarado no R3.md, a calibrar pelo dono.
	// Abaixo disso o dia e `carried` (peso 0); 0 desliga o criterio.
	static constexpr double kMinVolumeShare = 0.01;
	// §2.9: par que volta ao fornecedor anterior em ate 5 d e `flip_flop`.
	static constexpr int kFlipFlopDays = 5;

	struct Day {
		int day = -1;
		bool has_data = false;
		double value = 0.0;
		double volume = 0.0;
		double unit = 0.0;
		double p10 = 0.0;
		double p90 = 0.0;
		double unserved = 0.0;
		int txns = 0;
	};

	struct Row {
		bool has_data = false;
		double ma30 = 0.0;
		double unit = 0.0;
		double volume = 0.0;
		double coverage = 0.0;
		double p10 = 0.0;
		double p90 = 0.0;
		double unserved = 0.0;
		int carried_days = 0;
		int age_days = -1;
		int txns = 0;
	};

	// §2.9 (observacao): historico de fornecedor por par (comprador|produto).
	// Uma entrada por DIA (a ultima execucao do dia manda, como o
	// `last_supplier` usado pelo bonus). So e escrito com a sonda ligada; nao
	// entra no save e nenhuma decisao le estes mapas.
	struct SupplierEntry {
		int day = -1;
		std::string seller;
	};
	struct SupplierChange {
		int day = -1;
		std::string from;
	};
	struct SupplierMetrics {
		int pairs = 0;
		int switched_pairs = 0;
		int flip_flop_pairs = 0;
		double switch_rate() const {
			return pairs > 0
				? static_cast<double>(switched_pairs) / static_cast<double>(pairs)
				: 0.0;
		}
	};

	int products = 0;
	// Parametro de publicacao (nao de trajetoria): fracao minima do volume do
	// bem na janela para o dia valer como preco. Ver kMinVolumeShare.
	double min_volume_share = kMinVolumeShare;
	std::vector<std::vector<Day>> ring;
	std::vector<double> day_value;
	std::vector<double> day_volume;
	std::vector<double> day_unserved;
	std::vector<int> day_txns;
	std::vector<std::vector<double>> day_units;
	// Ultimo fornecedor por (nacao compradora|produto) -> nacao vendedora.
	std::map<std::string, std::string> last_supplier;
	// §2.9: historico observado do fornecedor (janela de 30 d), a ultima
	// troca de cada par e os pares com flip-flop (dia em que foi marcado).
	std::map<std::string, std::vector<SupplierEntry>> supplier_history;
	std::map<std::string, SupplierChange> supplier_change;
	std::map<std::string, int> flip_flop_day;
	// §2.9: MA30 da primeira janela completa (30 d) por produto, base do yoy.
	std::vector<double> yoy_start_ma30;
	std::vector<int> yoy_start_day;

	void ensure(int count) {
		if (count <= products) {
			return;
		}
		const std::size_t size = static_cast<std::size_t>(count);
		ring.resize(size);
		day_value.resize(size, 0.0);
		day_volume.resize(size, 0.0);
		day_unserved.resize(size, 0.0);
		day_txns.resize(size, 0);
		day_units.resize(size);
		yoy_start_ma30.resize(size, 0.0);
		yoy_start_day.resize(size, -1);
		products = count;
	}

	void note(int product, double cif_value, double volume) {
		if (product < 0 || volume <= 0.0 || cif_value <= 0.0) {
			return;
		}
		ensure(product + 1);
		if (product >= products) {
			return;
		}
		const std::size_t index = static_cast<std::size_t>(product);
		day_value[index] += cif_value;
		day_volume[index] += volume;
		++day_txns[index];
		day_units[index].push_back(cif_value / volume);
	}

	void note_unserved(int product, double volume) {
		if (product < 0 || volume <= 0.0) {
			return;
		}
		ensure(product + 1);
		if (product >= products) {
			return;
		}
		day_unserved[static_cast<std::size_t>(product)] += volume;
	}

	// §2.9 (observacao): registra o fornecedor executado de um par
	// (comprador|produto) no dia. Uma entrada por dia: a ultima execucao
	// sobrescreve a do dia (mesma semantica do bonus de permanencia). Detecta
	// a volta ao fornecedor ANTERIOR em ate kFlipFlopDays. Nao move dinheiro,
	// nao toca preco e nao decide nada.
	void note_supplier(const std::string& key, int day,
			const std::string& seller) {
		if (key.empty() || seller.empty()) {
			return;
		}
		std::vector<SupplierEntry>& history = supplier_history[key];
		if (!history.empty() && history.back().day == day) {
			history.back().seller = seller;
			return;
		}
		if (!history.empty() && history.back().seller != seller) {
			const auto previous = supplier_change.find(key);
			if (previous != supplier_change.end() && previous->second.day >= 0
					&& day - previous->second.day <= kFlipFlopDays
					&& previous->second.from == seller) {
				// Guarda o ULTIMO dia marcado: a metrica conta o par se o
				// flip-flop cai na janela corrente.
				flip_flop_day[key] = day;
			}
			supplier_change[key] = SupplierChange{day, history.back().seller};
		}
		history.push_back(SupplierEntry{day, seller});
		const int cutoff = day - kWindowDays + 1;
		while (!history.empty() && history.front().day < cutoff) {
			history.erase(history.begin());
		}
	}

	// §2.9 (observacao): `switch_rate_30d` = pares cujo ultimo fornecedor
	// difere do MODAL da janela de 30 d / pares ativos. Empate do modal vai
	// para o nome lexicograficamente menor (deterministico). `flip_flop_pairs`
	// conta os pares marcados dentro da mesma janela.
	SupplierMetrics compute_supplier_metrics(int current_day) const {
		SupplierMetrics out;
		const int cutoff = current_day - kWindowDays + 1;
		for (const auto& pair : supplier_history) {
			const std::vector<SupplierEntry>& history = pair.second;
			if (history.empty() || history.back().day < cutoff) {
				continue;
			}
			std::map<std::string, int> counts;
			for (const SupplierEntry& entry : history) {
				if (entry.day >= cutoff) {
					++counts[entry.seller];
				}
			}
			if (counts.empty()) {
				continue;
			}
			++out.pairs;
			std::string modal;
			int best = 0;
			for (const auto& count : counts) {
				if (count.second > best) {
					best = count.second;
					modal = count.first;
				}
			}
			if (history.back().seller != modal) {
				++out.switched_pairs;
			}
		}
		for (const auto& entry : flip_flop_day) {
			if (entry.second >= cutoff) {
				++out.flip_flop_pairs;
			}
		}
		return out;
	}

	// §2.9: guarda o MA30 do primeiro dia com JANELA COMPLETA (30 dias de
	// calendario) como base do ano; antes disso um MA30 de 1 dia distorceria
	// a oscilacao. So leitura depois do `finalize_day`; nao altera nada.
	void observe(int current_day) {
		if (products <= 0) {
			return;
		}
		if (static_cast<int>(yoy_start_day.size()) < products) {
			yoy_start_day.resize(static_cast<std::size_t>(products), -1);
			yoy_start_ma30.resize(static_cast<std::size_t>(products), 0.0);
		}
		for (int product = 0; product < products; ++product) {
			const std::size_t index = static_cast<std::size_t>(product);
			if (yoy_start_day[index] >= 0
					|| ring[index].size() < static_cast<std::size_t>(kWindowDays)) {
				continue;
			}
			const Row current = row(product, current_day);
			if (current.has_data && current.ma30 > 0.0) {
				yoy_start_day[index] = current_day;
				yoy_start_ma30[index] = current.ma30;
			}
		}
	}

	// §2.9: abs(MA30(atual)/MA30(inicio) - 1); 0 quando ainda nao ha base.
	double yoy_oscillation(int product, int current_day) const {
		if (product < 0
				|| product >= static_cast<int>(yoy_start_day.size())) {
			return 0.0;
		}
		const std::size_t index = static_cast<std::size_t>(product);
		if (yoy_start_day[index] < 0 || yoy_start_ma30[index] <= 0.0) {
			return 0.0;
		}
		const Row current = row(product, current_day);
		if (!current.has_data || current.ma30 <= 0.0) {
			return 0.0;
		}
		return std::abs(current.ma30 / yoy_start_ma30[index] - 1.0);
	}

	static double percentile(const std::vector<double>& sorted, double q) {
		if (sorted.empty()) {
			return 0.0;
		}
		const double pos = q * static_cast<double>(sorted.size() - 1);
		std::size_t index = static_cast<std::size_t>(pos + 0.5);
		if (index >= sorted.size()) {
			index = sorted.size() - 1;
		}
		return sorted[index];
	}

	void finalize_day(int day) {
		for (int product = 0; product < products; ++product) {
			const std::size_t index = static_cast<std::size_t>(product);
			Day entry;
			entry.day = day;
			entry.txns = day_txns[index];
			entry.volume = day_volume[index];
			entry.value = day_value[index];
			entry.unserved = day_unserved[index];
			// R3c (§2.3): a janela do `min_volume_share` e de ATE 31 dias (os
			// 30 anteriores do anel + o dia; anel incompleto = janela menor).
			// Volume irrisorio frente ao bem na janela vira `carried`, mesmo
			// com transacoes suficientes. `min_volume_share = 0` desliga.
			double window_volume = entry.volume;
			for (const Day& prior : ring[index]) {
				window_volume += prior.volume;
			}
			const bool volume_ok = entry.volume
				>= min_volume_share * window_volume;
			entry.has_data = entry.txns >= kMinTxns
				&& entry.volume > 0.0 && entry.value > 0.0 && volume_ok;
			if (entry.has_data) {
				entry.unit = entry.value / entry.volume;
				std::vector<double> units = day_units[index];
				std::sort(units.begin(), units.end());
				entry.p10 = percentile(units, 0.10);
				entry.p90 = percentile(units, 0.90);
			}
			ring[index].push_back(entry);
			if (static_cast<int>(ring[index].size()) > kWindowDays) {
				ring[index].erase(ring[index].begin());
			}
			day_value[index] = 0.0;
			day_volume[index] = 0.0;
			day_unserved[index] = 0.0;
			day_txns[index] = 0;
			day_units[index].clear();
		}
	}

	Row row(int product, int current_day) const {
		Row out;
		if (product < 0 || product >= products) {
			return out;
		}
		const std::vector<Day>& days = ring[static_cast<std::size_t>(product)];
		double value = 0.0;
		double volume = 0.0;
		double total_volume = 0.0;
		double unserved = 0.0;
		int last_valid_day = -1;
		const Day* last_valid = nullptr;
		for (const Day& day : days) {
			total_volume += day.volume;
			unserved += day.unserved;
			if (day.has_data) {
				value += day.value;
				volume += day.volume;
				if (day.day > last_valid_day) {
					last_valid_day = day.day;
					last_valid = &day;
				}
			} else {
				++out.carried_days;
			}
		}
		out.volume = total_volume;
		out.unserved = unserved;
		out.has_data = volume > 0.0;
		out.ma30 = out.has_data ? value / volume : 0.0;
		out.coverage = (total_volume + unserved) > 0.0
			? total_volume / (total_volume + unserved) : 1.0;
		if (!days.empty()) {
			const Day& last = days.back();
			out.txns = last.txns;
			// Dia `carried` REPETE o ultimo valor executado da janela: nunca
			// publica zero nem interpola. Sem nenhum dia valido, fica 0
			// (`no_data` honesto).
			if (last_valid != nullptr) {
				out.unit = last_valid->unit;
				out.p10 = last_valid->p10;
				out.p90 = last_valid->p90;
				out.age_days = current_day - last_valid_day;
			}
		}
		return out;
	}

	void reset() {
		products = 0;
		ring.clear();
		day_value.clear();
		day_volume.clear();
		day_unserved.clear();
		day_txns.clear();
		day_units.clear();
		last_supplier.clear();
		supplier_history.clear();
		supplier_change.clear();
		flip_flop_day.clear();
		yoy_start_ma30.clear();
		yoy_start_day.clear();
	}
};

// R3.0 - sonda do setor externo. Acumula, por sitio do fantasma e por nacao,
// os fluxos que hoje so existem como debito/credito em `foreign_cash`.
// `enabled == false` nao escreve nada: o mundo fica bit-identico ao de antes
// da sonda. Nada aqui entra no save: e medicao de runtime, zerada no load e
// publicada por `get_r3_diag_status` (so leitura).
struct R3Diag {
	bool enabled = false;
	// Fluxos do dia (zerados no `phase_reset`) e totais do run.
	std::map<std::string, double> day_flow;
	std::map<std::string, double> total_flow;
	// Total por fluxo e nacao: chave "fluxo|nacao".
	std::map<std::string, double> total_by_nation;
	// Comercio internacional de bens liquidado no dia (FOB, valor de origem).
	// Chave "nacao|produto".
	std::map<std::string, double> export_value;
	std::map<std::string, double> export_qty;
	std::map<std::string, double> import_value;
	std::map<std::string, double> import_qty;
	// Exportacao ao fantasma (bens sem comprador real) e servicos.
	std::map<std::string, double> phantom_value;
	std::map<std::string, double> phantom_qty;
	std::map<std::string, double> service_value;
	// R3d - servicos com comprador REAL: valor/quantidade liquidados por
	// "nacao|setor" (vendedor) e o resto da oferta que nao achou comprador,
	// publicado como `unserved_services[nacao][setor]`.
	std::map<std::string, double> service_real_value;
	std::map<std::string, double> service_real_qty;
	std::map<std::string, double> service_unserved;
	// R3d - tetos da renda externa de subsistencia (§2.7). Valores do ULTIMO
	// dia: nominal, pago pelo fantasma, pago pelo Tesouro (piso) e o piso sem
	// cobertura; razoes publicadas (`grant_share_of_money` = nominal/M_exX,
	// `position_over_money` = P_RoW/M_exX) e contadores do run.
	double grant_nominal = 0.0;
	double grant_paid = 0.0;
	double grant_treasury = 0.0;
	double grant_uncovered = 0.0;
	double grant_share_of_money = 0.0;
	double position_over_money = 0.0;
	int grant_cap_days = 0;
	bool grant_bound_by_floor = false;
	// R3a - camada nacional: comercio domestico liquidado ANTES da camada
	// externa. Chave "nacao|produto": valor FOB, quantidade (totais do run) e
	// o saldo (excedente - deficit) do TOPO DO DIA. `national_balance` e
	// snapshot diario: `reset_day` o zera, entao o status publica o saldo do
	// ultimo dia, nunca a soma do ano. Informativo (nao entra no save); so
	// escreve com `enabled == true`.
	std::map<std::string, double> national_value;
	std::map<std::string, double> national_qty;
	std::map<std::string, double> national_balance;
	// C-COVERAGE-POSTED (§17.15): demanda POSTADA x CASADA por produto no dia,
	// nas camadas nacional e mundial. Runtime puro (NAO vai ao save) e so
	// escreve com `enabled`; chave = indice do produto, publicado pelo id em
	// `get_r3_diag_status`. A reserva de 30 d de `world_price` continua sendo
	// a metrica de preco — isto e a leitura honesta pedido x liquidado.
	std::map<int, double> day_posted_national;
	std::map<int, double> day_matched_national;
	std::map<int, double> day_posted_world;
	std::map<int, double> day_matched_world;
	// R3b - frete ao dono: valor creditado ao setor privado da origem, por
	// cidade ("nacao|cidade") e por rota ("nacao_origem>nacao_destino").
	std::map<std::string, double> freight_owner_city;
	std::map<std::string, double> freight_route;
	// R3b - rampa do estoque legado: parcelas devolvidas, por cidade de origem
	// que recebeu ("nacao|cidade").
	std::map<std::string, double> transport_return_city;

	static std::string key2(const std::string& a, const std::string& b) {
		return a + "|" + b;
	}
	void reset_day() {
		day_flow.clear();
		national_balance.clear();
		day_posted_national.clear();
		day_matched_national.clear();
		day_posted_world.clear();
		day_matched_world.clear();
	}
	void reset_all() {
		day_flow.clear();
		total_flow.clear();
		total_by_nation.clear();
		export_value.clear();
		export_qty.clear();
		import_value.clear();
		import_qty.clear();
		phantom_value.clear();
		phantom_qty.clear();
		service_value.clear();
		service_real_value.clear();
		service_real_qty.clear();
		service_unserved.clear();
		grant_nominal = 0.0;
		grant_paid = 0.0;
		grant_treasury = 0.0;
		grant_uncovered = 0.0;
		grant_share_of_money = 0.0;
		position_over_money = 0.0;
		grant_cap_days = 0;
		grant_bound_by_floor = false;
		national_value.clear();
		national_qty.clear();
		national_balance.clear();
		day_posted_national.clear();
		day_matched_national.clear();
		day_posted_world.clear();
		day_matched_world.clear();
		freight_owner_city.clear();
		freight_route.clear();
		transport_return_city.clear();
	}
	void note(const std::string& flow, const std::string& nation,
			double value) {
		if (!enabled || value == 0.0) {
			return;
		}
		day_flow[flow] += value;
		total_flow[flow] += value;
		if (!nation.empty()) {
			total_by_nation[key2(flow, nation)] += value;
		}
	}
	// C-COVERAGE-POSTED: demanda postada e casada do dia por produto.
	void note_coverage_posted(bool world, int product, double value) {
		if (!enabled || product < 0 || !(value > 0.0)) {
			return;
		}
		(world ? day_posted_world : day_posted_national)[product] += value;
	}
	void note_coverage_matched(bool world, int product, double value) {
		if (!enabled || product < 0 || !(value > 0.0)) {
			return;
		}
		(world ? day_matched_world : day_matched_national)[product] += value;
	}
	void note_export_real(const std::string& nation,
			const std::string& product, double value, double qty) {
		if (!enabled || value == 0.0) {
			return;
		}
		const std::string key = key2(nation, product);
		export_value[key] += value;
		export_qty[key] += qty;
		note("goods_export_real", nation, value);
	}
	void note_import_real(const std::string& nation,
			const std::string& product, double value, double qty) {
		if (!enabled || value == 0.0) {
			return;
		}
		const std::string key = key2(nation, product);
		import_value[key] += value;
		import_qty[key] += qty;
		note("goods_import_real", nation, value);
	}
	void note_export_phantom(const std::string& nation,
			const std::string& product, double value, double qty) {
		if (!enabled || value == 0.0) {
			return;
		}
		const std::string key = key2(nation, product);
		phantom_value[key] += value;
		phantom_qty[key] += qty;
		note("goods_export_phantom", nation, value);
	}
	void note_service_export(const std::string& nation,
			const std::string& sector, double value) {
		if (!enabled || value == 0.0) {
			return;
		}
		service_value[key2(nation, sector)] += value;
		note("services_export_phantom", nation, value);
	}
	// R3d: servico exportado e PAGO por um comprador real de outra nacao. O
	// fluxo `services_export_real` e o valor recebido pelo vendedor; a
	// quantidade entregue entra em `service_real_qty`.
	void note_service_real(const std::string& nation,
			const std::string& sector, double value, double qty) {
		if (!enabled || value == 0.0) {
			return;
		}
		const std::string key = key2(nation, sector);
		service_real_value[key] += value;
		service_real_qty[key] += qty;
		note("services_export_real", nation, value);
	}
	// R3d (§2.10): `unserved_services[nacao][setor]` - oferta exportavel que
	// nao achou comprador com caixa. Nada de fantasma pagando.
	void note_service_unserved(const std::string& nation,
			const std::string& sector, double qty) {
		if (!enabled || qty == 0.0) {
			return;
		}
		service_unserved[key2(nation, sector)] += qty;
		note("services_unserved", nation, qty);
	}
	// R3a: comercio liquidado pela camada nacional (domestico). O valor entra
	// no fluxo `national_trade_value`; o frete (pago ao setor privado da regiao
	// de origem) entra em `national_freight`.
	void note_national(const std::string& nation, const std::string& product,
			double value, double qty) {
		if (!enabled || value == 0.0) {
			return;
		}
		const std::string key = key2(nation, product);
		national_value[key] += value;
		national_qty[key] += qty;
		note("national_trade_value", nation, value);
	}
	void note_national_freight(const std::string& nation, double value) {
		note("national_freight", nation, value);
	}
	// Saldo do topo do dia (excedente - deficit) por nacao|produto. Snapshot
	// diario: `reset_day` limpa o mapa e cada dia reescreve a chave (nunca
	// acumula entre dias).
	void note_national_balance(const std::string& nation,
			const std::string& product, double balance) {
		if (!enabled || balance == 0.0) {
			return;
		}
		national_balance[key2(nation, product)] = balance;
	}
	// R3b: frete liquidado no setor privado da regiao de ORIGEM (o dono da
	// frota e o vendedor/embarcador). `freight_owner` soma no fluxo do dia e
	// do run; `freight_owner_city`/`freight_route` guardam o rateio por
	// cidade de origem e por rota (origem -> destino).
	void note_freight_owner(const std::string& origin_nation,
			const std::string& origin_city, const std::string& dest_nation,
			double value) {
		if (!enabled || value == 0.0) {
			return;
		}
		freight_owner_city[key2(origin_nation, origin_city)] += value;
		freight_route[origin_nation + ">" + dest_nation] += value;
		note("freight_owner", origin_nation, value);
	}
	// R3b: parcela da rampa do `transport_cash` legado creditada a uma cidade
	// de origem (transferencia do vaso, sem criar dinheiro).
	void note_transport_return(const std::string& nation,
			const std::string& city, double value) {
		if (!enabled || value == 0.0) {
			return;
		}
		transport_return_city[key2(nation, city)] += value;
		note("transport_cash_return", nation, value);
	}
};

struct WorldState {
	int day = 0;
	// §12 (R6): virada do dia do crédito de CAPACIDADE. O caixa do empréstimo
	// de reabertura é earmark do DIA: a reserva/dividendo não o capturam antes
	// da reabertura. Uma chamada por dia; idempotente dentro do dia.
	void reopen_credit_roll_day() {
		if (reopen_credit_day == day) {
			return;
		}
		reopen_credit_day = day;
		reopen_credit_per_nation_today.clear();
		for (Group& group : groups) {
			group.credit_reopen_today = 0.0;
			group.credit_reopen_day = day;
		}
		// §12.6.3-C (R6): o fluxo do dia do FUNDO de capitalizacao zera na
		// virada; o teto de 10%/mes do caixa transferido vira com o mes.
		capacity_fund_today = 0.0;
		capacity_fund_events_today = 0;
		const int month = std::max(0, day) / 30;  // mes = kDividendPeriodDays
		if (month != capacity_fund_month) {
			capacity_fund_month = month;
			capacity_fund_month_cash.clear();
		}
	}
	// §13 (R6): virada do dia do crédito de SAFRA. Mesmo molde do
	// `reopen_credit_roll_day`: zera o earmark do dia (`credit_season_today`)
	// e o cap por nação/dia. Quando a feature nunca foi ligada (estado default
	// intocado) é no-op — mantém o save/status bit a bit do caminho antigo.
	// Retorna true se rolou o dia.
	bool seasonal_credit_roll_day() {
		// Lazy: a janela só existe depois da primeira concessão (`day >= 0`).
		// Sem concessão nenhuma não grava dia/estado — o caminho sem crédito
		// fica bit a bit igual ao anterior (I6).
		if (seasonal_credit_day < 0 || seasonal_credit_day == day) {
			return false;
		}
		seasonal_credit_day = day;
		seasonal_credit_per_nation_today.clear();
		for (Group& group : groups) {
			group.credit_season_today = Money{};
			group.credit_season_day = day;
		}
		return true;
	}
	// R3a: embarques ja feitos no dia, compartilhados entre a camada nacional,
	// o comercio de comida e o de bens quando `national_layer` esta ligada
	// (teto unico `kMaxShipmentsPerDayShared` = 2 x 512, a capacidade das duas
	// camadas pre-R3a). Runtime puro: zerado no `phase_reset` e nunca
	// serializado; com a flag OFF os tres lacos mantem seus contadores locais
	// como antes.
	int shipments_today = 0;
	CadenceState cadence;
	// D-125: parâmetros de balanceamento da eficiência de produção (defaults
	// declarados no JSON de produção; o save preserva o que foi aplicado).
	EfficiencyParams efficiency;
	// D-126: parâmetros de sobrevivência em crise (defaults declarados no JSON
	// de crise; o save preserva o que foi aplicado).
	CrisisParams crisis;
	// D-131: parâmetros do cérebro econômico da IA (fase A; o save v42
	// preserva o que foi aplicado).
	AiBrainParams ai_brain;
	// G2: bootstrap industrial (definição estática; não vai ao save) e o
	// relatório da semente para o status.
	BootstrapIndustry bootstrap;
	std::vector<BootstrapPlanRow> bootstrap_rows;
	double bootstrap_shortfall = 0.0;
	double bootstrap_unseeded_share = 0.0;
	int bootstrap_plants = 0;

	// Estado do cenário de validação de duas cidades.
	bool active = false;
	// D-140 (QA b): o último load RECUSOU o documento (`from_value` deixou
	// `active` false por recusa, não por mundo vazio). Estado de RUNTIME - não
	// vai para o save. Um tick NÃO pode auto-inicializar o cenário por cima de
	// um load recusado: a fachada devolve/registra falha explícita.
	bool load_refused = false;
	// true quando o demo foi inicializado a partir do mundo real
	// (initialize_world), em vez do cenário AGRIA/PORTUS. Ativa o comércio
	// genérico entre cidades no lugar dos blocos específicos de validação.
	bool world_mode = false;
	// R1a: flag `rework.regional_cash` (data/definitions/economy/rework.json).
	// true = firm_cash+service_cash formam UM caixa privado por regiao
	// (`City::private_cash`). Default false = comportamento anterior.
	bool regional_cash = false;
	// R1a (medicao): modo do sub-teto externo por setor, espelhado em
	// `City::external_subceiling`. Default `off` = sem teto por fatia; quem
	// limita o pagamento externo e o sub-saldo do setor. O teto por fatia
	// (t160-t163) segue como experimento, nao e serializado (configuracao lida
	// do rework.json).
	int external_subceiling = 0;
	// R1b - TESOURO NACIONAL + ORCAMENTO REGIONAL (flag
	// `rework.national_treasury`).
	//
	// Ligada (so com `regional_cash` tambem ligada): a arrecadacao de impostos
	// municipais (IPTU + taxas locais; o imposto de renda do modelo e rebatido
	// 100%, ver kTransferShare) passa a entrar no Tesouro da nacao
	// (`nation_treasury`) em vez do caixa da cidade. A equalizacao fiscal e o
	// repasse municipal morrem. O dinheiro NAO e transferido para a regiao:
	// cada regiao recebe apenas um LIMITE mensal de gasto
	// (`regional_budget_*`), proporcional a populacao com piso minimo; todo
	// gasto publico debita o Tesouro ate esse limite e o que nao for gasto
	// permanece no Tesouro.
	//
	// Desligada (default): nenhuma chave nova no save, nenhum numero muda.
	bool national_treasury = false;
	// Saldo do Tesouro por nacao (XGS). `std::map` pela ordem deterministica do
	// save/status. So tem valores com a flag ligada.
	// B5a: `Money` (ticks 1e-4). O calculo (rateio/equalizacao) segue em double
	// e cruza a porta `port_to_money`/`port_to_double` uma vez por fronteira.
	std::map<std::string, Money> nation_treasury;
	// Parametros declarados do orcamento regional (rework.json):
	//   share                 fracao do saldo do Tesouro disponibilizada como
	//                         limite no mes (1 = todo o saldo);
	//   floor_fraction        piso por regiao como fracao do rateio igualitario
	//                         (peso = max(pop_share, floor/n_regioes));
	//   works_share           fatia do limite reservada a obras
	//                         (`CityGov::cash`); o resto vai para servicos;
	//   maintenance_share     teto da manutencao dentro do limite de servicos.
	double regional_budget_share = 1.0;
	double regional_budget_floor_fraction = 0.5;
	double regional_budget_works_share = 0.35;
	double regional_budget_maintenance_share = 0.5;
	// O primeiro mes foi aberto (sweep do caixa publico + dotacao inicial)?
	// Impede que um segundo apply da mesma configuracao zere o mes em curso.
	bool regional_budget_started = false;
	// Somas acumuladas (so diagnostico/teste; nao entram em decisao):
	// arrecadado no Tesouro e gasto publico debitado do Tesouro. O saldo do
	// Tesouro e o unico caixa publico sob a flag.
	double treasury_collected_total = 0.0;
	double treasury_spent_total = 0.0;
	// Usinas privadas: lucro da campeã estatal creditado como DIVIDENDO no
	// Tesouro (não é imposto; a identidade nova é
	// `arrecadado + dividendos == gasto + saldo`). Só existe com a flag ON.
	double treasury_dividend_total = 0.0;
	// Configuracao invalida (treasury ON sem regional_cash ON): mensagem para
	// o log/status; a flag e tratada como desligada.
	std::string treasury_config_error;
	// R1c - EMPRESAS OPERAM 100% DO CAIXA PROPRIO (flag
	// `rework.firms_own_cash`). Ligada (so com `regional_cash` tambem ligada):
	// morrem os aportes publicos automaticos a empresas/plantas - subsidio
	// setorial ad valorem, cobertura do prejuizo da planta estrategica e a
	// cobertura do deficit tarifario do setor eletrico. Compras publicas
	// legitimas (alimentacao, obras, servicos, frota) seguem pagando pelos
	// canais normais. Desligada (default) = comportamento anterior.
	bool firms_own_cash = false;
	// Configuracao invalida (firms ON sem regional_cash ON): mensagem para o
	// log/status; a flag e tratada como desligada.
	std::string firms_config_error;
	// Parâmetros de balanceamento do cenário demo (configuráveis pelo
	// laboratório; os padrões preservam o comportamento do jogo).
	double natural_unemployment = 0.04;
	double service_wage_adjust = 0.10;
	double service_wage_max = 1.0;
	// F7: rigidez salarial (fração máxima de ajuste por dia) e piso de salário
	// mínimo por nação (0 = desligado). Ganchos de política.
	double wage_rigidity = 0.01;
	// F7 calibração: folga de custo de vida não modelado no gate de renda →
	// nível de consumo. A cesta de needs.json cobre só os bens comerciáveis;
	// moradia/energia/serviços não têm preço no núcleo, então o nível exige uma
	// folga. Sem ela qualquer renda acima da cesta liberava luxury no mundo
	// inteiro (832/834 cidades). Calibrada no economy_world_test.
	double income_basket_margin = 2.30;
	std::unordered_map<std::string, double> minimum_wages;
	// B1: estrutura etária por tag de nação (age_structure_2026.json ->
	// set_age_structure). `std::map` para a ordem determinística do dump.
	std::map<std::string, AgeStructure> age_structures;
	// R5a: estrutura de OITO faixas (age_structure_8bands_2026.json ->
	// set_age_structure8). Mesma natureza estática; só é usada com
	// `people_rework.cohorts`.
	std::map<std::string, AgeStructure8> age_structures8;
	// R5c: mortalidade por faixa da WPP (mortality_by_age_2026.json ->
	// set_mortality_by_age8), mesma natureza estática. Só é lida com
	// `people_rework.tfr` e `R5-D10`; nação ausente fica na duplicação.
	std::map<std::string, MortalityByAge8> mortality8;
	// R5e: escolaridade por faixa (education_attainment.json ->
	// set_education_attainment). Mesma natureza estática: so' e' lida com
	// `people_rework.education` e `education_seed = "barro_lee"`; nacao
	// ausente fica com `edu_years = -1` (no_data) e o perfil parametrico
	// legado, declarado no status.
	std::map<std::string, EducationAttainment> education_attainments;
	// R5f: trajetoria de urbanizacao (D2, urban_trajectory_wup.json ->
	// set_urban_trajectory). Mesma natureza estatica; so' e' lida com
	// `people_rework.migration`. Nacao sem linha fica fora do mapa e o status
	// publica `migration_anchor = "none"` (caminho de utilidade legado).
	std::map<std::string, UrbanTrajectory> urban_trajectories;
	// R5f: ESTADO do R5f (save aditivo so' com `people.migration`). `u0` e' a
	// fracao urbana nacional congelada no primeiro tick com a flag
	// (`Sum sim_population / Sum population`); o alvo persegue a VARIACAO do
	// WUP sobre ele. `anchor_day` marca quando o congelamento aconteceu.
	std::map<std::string, double> migration_anchor_u0;
	int migration_anchor_day = -1;
	int migration_anchor_base_year = 0;
	// Diagnostico acumulado (tambem serializado no bloco aditivo): meses em
	// que o teto `kMigrationMonthlyMax` mordeu, pessoas que nao couberam nas
	// vagas (nao alocadas), fluxo nacional do ultimo fechamento e o dia dele.
	long long migration_capped_months = 0;
	std::map<std::string, long long> migration_capped_nation;
	double migration_unallocated_total = 0.0;
	double migration_flow_last = 0.0;
	int migration_flow_last_day = -1;
	// R5f: erro de load do bloco `migration_trajectory` (marcador de prontidao
	// inconsistente). Runtime puro; o status publica quando > 0.
	int migration_load_errors = 0;
	// R5f: ultimo diagnostico por nacao (status/gates). Runtime puro, nao vai
	// ao save; e' recalculado no fechamento nacional.
	std::map<std::string, MigrationNationDiag> migration_diag;
	// B7: definição estática por tag de nação (informality.json e
	// health_access.json -> set_informality/set_health_access). NÃO entram no
	// save (como `age_structures`): a fração inicial é semeada no dia 0 e a
	// referência de saúde só é lida na semeadura/formalização.
	std::map<std::string, double> informal_rates;
	std::map<std::string, double> health_access;
	// R5g: grupo de renda por tag de nação (HIC/UMC/LMC/LIC/INX) carregado de
	// labor_market_2026.json (`income_group_by_nation`). Definição estática,
	// não entra no save; só é lida quando a nação não tem dado ILOSTAT de
	// informalidade (default por grupo, ver sim_constants.h).
	std::map<std::string, std::string> income_groups;
	// R6b (rework.services_demand): participação de serviços no consumo por
	// tag de nação (0..1) carregada de service_consumption_shares.json
	// (`nations.<tag>.share_total`, ICP 2021). Definição estática, não entra no
	// save; só é lida no envelope ON (`SimCore::nation_service_share`). Nação
	// sem entrada usa o fallback declarado do grupo de renda.
	std::map<std::string, double> service_consumption_shares;
	// H5 (D-ESC-21/22): participacao da comida no consumo das familias por
	// tag de nacao (`share_food_hfce`, ICP 2021) carregada de
	// food_consumption_shares.json. `share_food_aic` e' o secundario publicado
	// (nao usado na regra). `food_consumption_group_median` guarda a mediana do
	// grupo de renda (fallback declarado para nacao sem dado). Definicao
	// estatica de boot: nao entra no save; so' e' lida pelo diagnostico H5 e
	// pelo gate. `food_consumption_loaded` e' o marcador da guarda
	// anti-silencio.
	std::map<std::string, double> food_consumption_shares;
	std::map<std::string, double> food_consumption_share_aic;
	std::map<std::string, double> food_consumption_group_median;
	bool food_consumption_loaded = false;
	// ESCALA §17.4.1/G5 (rework.day0_goods): split do orcamento `B_n` por
	// categoria de bem (ICP 2021 COICOP; `goods_consumption_shares.json`).
	// Vetor no indice de produto (`ws_.products`), soma 1. Definicao estatica
	// de boot; nao entra no save. Nacao sem entrada usa o fallback do G2
	// (share da producao mundial) no consumo — nunca uma share inventada.
	std::map<std::string, std::vector<double>> goods_consumption_shares;
	bool goods_consumption_loaded = false;
	// ------------------------------------------------------------------
	// ESCALA leva 4 (D-ESC-12 / D-ESC-17): definicoes estaticas do dia 0
	// realista. `sector_employment_2026` e' o arquivo novo da leva 3
	// (sector_employment_2026.json -> set_sector_employment_2026); os shares
	// fecham em 1 e a nacao ausente/invalida fica FORA do mapa (no_data), nunca
	// cai no kServiceShare=0,30. `service_wage_seed` e' o salario convergido
	// medido pelo proprio jogo (D-ESC-12), com proxy declarado por grupo de
	// renda. `unemployment_rates` vem do mesmo labor_market_2026.json.
	// Nenhum dos tres entra no save: sao definicoes de boot.
	// ------------------------------------------------------------------
	struct SectorEmployment2026 {
		double agriculture = 0.0;
		double industry = 0.0;
		double services = 0.0;
		double share_of_total = 0.0;
		int year = 0;
		std::string status;
		std::string method;
		std::string group;
		// C4 (ESCALA §15.4): a linha veio do preenchimento declarado das 9
		// nacoes `no_data` (mediana do grupo/global). Nao vai ao save: e'
		// definicao estatica, so' diagnostico.
		bool proxy = false;
		bool valid = false;
	};
	std::map<std::string, SectorEmployment2026> sector_employment_2026;
	bool sector_employment_2026_loaded = false;
	std::map<std::string, double> unemployment_rates;
	std::map<std::string, double> service_wage_seed;
	std::map<std::string, double> service_wage_seed_by_group;
	double service_wage_seed_global = 0.0;
	bool service_wage_seed_loaded = false;
	// ------------------------------------------------------------------
	// G — AGRICULTURA SAZONAL (save v24). Ver gdextension/src/sim/agriculture.h
	// e docs/economy/agriculture_seasonal.md.
	//
	// DEFINIÇÃO (dado): `crop_plans` (área × rendimento e janelas por cidade/
	// produto), `crop_loss_pct`/`crop_storage_share_pct` (perda pós-colheita e
	// a fatia de armazenagem), `crop_shelf_days` (prateleira) e `agri_chain`
	// (os 12 bens da cadeia, cujo produto é resolvido no catálogo). Tudo chega
	// pelo AgricultureService e viaja no bloco `definitions` do snapshot.
	//
	// ESTADO (save): dentro de `CropPlan::state` (ano/entregue/fertilizante).
	// ------------------------------------------------------------------
	std::vector<CropPlan> crop_plans;
	// ------------------------------------------------------------------
	// G2 — ARMAZENAGEM (save v25). Ver gdextension/src/sim/storage.{h,cpp}.
	//
	// `storage_sites` é o armazém AGREGADO por (cidade, tipo, dono): capacidade
	// e estoque guardado (governo × privado). O estoque de mercado continua em
	// `City::markets`; o silo/tanque/gás/pátio ficam na região e a câmara
	// fria/armazém geral na cidade. `storage_product_type` resolve o tipo de
	// cada bem pelo catálogo (nomes de goods.json) e aceita override do dado
	// via `set_storage_product_type` (JSON da G2 quando entrar na base).
	// ------------------------------------------------------------------
	std::vector<StorageSite> storage_sites;
	std::vector<int> storage_product_type;
	bool storage_index_ready = false;
	int storage_products = 0;
	// Chave do mês da perda de armazenagem (derivada; 0 = nunca aplicado).
	int storage_month_key = 0;
	// Índice derivado por chave `cidade|produto` -> posição em `crop_plans`
	// (só leitura depois da carga; não serializado).
	std::map<std::string, int> crop_plan_lookup;
	// Índice derivado: `crop_planned[cidade × products + produto] != 0` quando
	// existe plano sazonal ativo — a produção diária da fazenda é SUPRIMIDA
	// nesse caso (não contar a mesma tonelada duas vezes).
	std::vector<char> crop_planned;
	// Índice derivado do DIA (não serializado): `crop_working[cidade × products
	// + produto] != 0` quando o par COM plano está dentro de uma janela de
	// plantio ou de colheita. Fora delas a fazenda sazonal fica parada — sem
	// equipe, folha ou opex — e não acumula dia de prejuízo na entressafra
	// (D-096: a folha cheia sem safra falia 324 fazendas em 365 d, 85/85
	// primárias no dia 75). Recalculado por `phase_agriculture` a partir do
	// calendário e de `day`; nunca entra no save.
	std::vector<char> crop_working;
	bool crop_index_ready = false;
	// Perda pós-colheita por produto (% do que entra) e a fatia de armazenagem
	// declarada (-1 = sem dado). Indexados pelo produto (-1 se fora).
	std::vector<double> crop_loss_pct;          // % (0..100)
	std::vector<double> crop_storage_share_pct; // % (0..100) ou -1
	// Dias de prateleira por produto (0 = sem dado: NÃO decai).
	std::vector<int> crop_shelf_days;
	// Fração diária de perda por perecibilidade (derivada da meia-vida, para o
	// tick não pagar `pow`).
	std::vector<double> crop_shelf_daily;
	// Bens da cadeia com prateleira publicada, na ordem do arquivo
	// (product_shelf_life.json). Vazio = pereccibilidade desligada.
	std::vector<int> agri_chain;
	// Índice do bem `fertilizer` no catálogo (-1 = não existe).
	int fertilizer_product = -1;
	// Chave de mês do livro de perdas (derivada; 0 = nunca aplicado).
	int agri_month_key = 0;
	// Acumulados desde o dia 0 (derivados, não serializados) — diagnósticos do
	// status/teste: perecibilidade, perda de armazenagem e perda de entrada.
	double agri_perishable_total[kMaxProducts] = {};
	double agri_storage_total[kMaxProducts] = {};
	double agri_entry_total[kMaxProducts] = {};
	// Memória de cálculo do dia (derivada, não serializada): quantas safras
	// entregaram hoje e quantas toneladas brutas entraram. Serve ao status e ao
	// teste de sazonalidade.
	double agri_delivered_today = 0.0;
	int agri_harvests_today = 0;
	// §17.16 religado: fertilizante comprado pela lavoura no plantio hoje
	// (toneladas). Medição do dia, não é estado de save; só é publicado com
	// `day0_goods` ON para o status OFF continuar bit-idêntico.
	double agri_fertilizer_today = 0.0;
	// F2 (B2B): o mesmo consumo do dia, por nacao. O alvo do produtor de
	// fertilizante/fosfato usa o CONSUMIDO (compra real da lavoura), nao o
	// posted dos planos. Runtime puro: a lavoura roda antes da producao e
	// reescreve o mapa todo dia; nao entra no save.
	std::map<std::string, double> agri_fertilizer_today_by_nation;
	// B5 (D-089) - gancho de LABORATÓRIO (set_balance): penalidade MÁXIMA de
	// acesso (estrada 0) usada por `SimCore::infra_access_multiplier`. Padrão =
	// kInfraAccessPenaltyMax; só o A/B da infra a zera para isolar o frete.
	// Não é persistido (knob de calibração, como income_basket_margin).
	double infra_access_penalty = kInfraAccessPenaltyMax;
	// D-105 (C2b1-fix) + C4 (D-110) + D-111: juro da taxa básica no ENVELOPE
	// de crédito da safra (D-099, `SimCore::crop_liquidity_factor`). LIGADO por
	// padrão desde a D-111: a C4 criou o credor (banco público da nação) que
	// recebe o juro (`bank.cash`/`bank.harvest_interest`), então não é mais
	// custo sem recebedor. Sem banco público o valor não é cobrado (D-105).
	// Ligado, o envelope vira `asset / (60 · (1 + r · 60/365))`;
	// declarado em `data/definitions/economy/monetary_policy.json`
	// (`harvest_credit.apply_policy_rate`) e conferido por
	// `tools/c2b1_monetary_test.gd`. Não é persistido (parâmetro de regra, como
	// infra_access_penalty).
	bool harvest_credit_rate = true;
	double inventory_cover_days = 3.0;
	double inventory_recovery = 0.5;
	// Índice espacial do comércio de alimento: por comprador, só os K
	// vendedores mais próximos entram na disputa, além de M ofertas
	// representativas do mercado externo (as mais baratas por caloria no globo).
	// Mundos pequenos (<= kTradeExhaustiveLimit) mantêm a varredura completa
	// para preservar exatamente o comportamento validado no cenário real.
	int trade_neighbors = 12;
	int trade_external = 8;
	std::vector<City> cities;
	std::vector<Building> buildings;
	// §15: obras de construção em andamento (projeto físico). Avançam no prólogo
	// do tick conforme materiais + capacidade do setor de construção.
	std::vector<ConstructionProject> construction_projects;
	// §19 (W0): solo urbano, moradia e prefeitura por cidade. Vetores paralelos
	// a `cities` (mesmo índice), carregados pelo set_urban. Vazios em
	// saves v12 e anteriores e no cenário sintético AGRIA/PORTUS.
	std::vector<CityLand> land;
	std::vector<CityHousing> housing;
	std::vector<CityGov> city_gov;
	// F8: catálogo de serviços e negócios (um vetor global; índices por cidade
	// e por setor são reconstruídos quando o conjunto muda).
	bool services_loaded = false;
	double service_government_share = 0.002;
	bool sector_loaded = false;
	std::vector<SectorAnchor> sector_anchors;
	// Demanda de trabalho agrícola: t/dia × base / TFP^expoente.
	double agri_labor_per_ton = 55.0;
	double agri_labor_exponent = 1.4486;
	double agri_production_band_min = 0.9;
	double agri_production_band_max = 1.1;
	// Autoconsumo máximo das famílias agrícolas, como fração da produção
	// local disponível — o resto da produção vai ao mercado.
	double agri_own_consumption_share = 0.5;
	// Indústria: trabalhadores por unidade de valor adicionado (XGS/dia).
	double industry_labor_per_va = 3.0;
	double industry_labor_exponent = 1.4486;
	std::vector<ServiceSector> service_sectors;
	std::vector<ServiceBusiness> service_businesses;
	// D-MEM-01: cauda agregada cidade x setor. `service_aggregates` existe em
	// paralelo as individuais; a flag decide qual caminho as equacoes usam e o
	// save v47 grava o bloco (OFF mantem o save antigo). O indice por cidade e'
	// derivado (rebuild_service_indexes).
	std::vector<ServiceAggregate> service_aggregates;
	std::vector<std::vector<int>> service_aggregate_by_city;
	std::vector<std::vector<int>> service_by_city;
	std::vector<std::vector<int>> service_by_sector;
	int next_service_business_id = 1;
	int service_bankruptcies = 0;
	// Índices derivados do mundo demo (ver rebuild_indexes).
	std::unordered_map<std::string, int> city_lookup;
	std::vector<std::vector<int>> buildings_by_city;
	// A2: tabelas de nomes -> índice (ver NameTable). Preenchidas no
	// carregamento por rebuild_indexes(true); o tick não as reconstrói.
	NameTable nation_table;
	NameTable landmass_table;
	// A2: tarifa resolvida por índices inteiros. Chave = (comprador+1)<<42 |
	// (vendedor+1)<<21 | (produto+1); -1 codifica o curinga '*'. Preenchida em
	// rebuild_tariff_lookup(); quando `size()` não bate com `tariff_lookup`
	// (alguma linha não resolvível), tariff_rate cai no caminho textual.
	std::unordered_map<std::uint64_t, double> tariff_by_index;
	// F4: cidades por nação (ordem de índice) para a frota/compra do governo.
	std::unordered_map<std::string, std::vector<int>> cities_by_nation;
	std::vector<Shipment> in_transit;
	std::vector<std::string> invariant_violations;
	// Portos do cenário real (modo mundo) e pedidos de comércio do último tick,
	// para a camada visual (minimapa e comboios 3D).
	std::vector<Port> ports;
	std::vector<TradeOrder> last_orders;
	int bankruptcies = 0;
	// D-126: contadores do dia/partida (status e teste; persistidos no v41).
	// B9: os acumuladores MONETARIOS sao `Money` (ticks 1e-4); o save passa
	// pela porta unica (`money_to_save`/`money_from_save`) e o manifesto
	// `money_paths.json` e' a lista fechada (`accumulator`: nunca negativam por
	// desenho do guardiao de sinal).
	int crisis_layoffs = 0;
	double crisis_jobs_cut = 0.0;
	Money crisis_severance_paid = Money{};
	Money crisis_loans = Money{};
	int crisis_renegotiations = 0;
	Money crisis_penalty_paid = Money{};
	int crisis_liquidations = 0;
	double crisis_liquidated_t = 0.0;
	Money crisis_liquidated_value = Money{};
	int crisis_mothballs = 0;
	int crisis_reopens = 0;
	Money crisis_reopen_paid = Money{};
	// §12 (R6) - crédito de CAPACIDADE para reabertura de hibernadas:
	// acumulados de diagnóstico + contador por nação/dia do cap anti-explosão.
	// `reopen_credit_day` carimba o dia da janela (o mapa é zerado na virada);
	// `reopen_credit_refused` conta a recusa por motivo (nunca se emite
	// empréstimo "para ver").
	double reopen_credit_granted = 0.0;
	int reopen_credit_count = 0;
	double reopen_credit_repaid = 0.0;
	int reopen_credit_defaults = 0;
	int reopen_credit_day = -1;
	std::map<std::string, int> reopen_credit_per_nation_today;
	std::map<std::string, int> reopen_credit_refused;
	// §13 (R6) - crÉDITO DE SAFRA (custeio): perfil de giro sazonal do MESMO
	// módulo de crédito. Contadores de diagnóstico + cap por nação/dia, mesmo
	// molde do `reopen_credit_*`; valores monetários em `Money` (ticks) e
	// folhas do manifesto `money_paths.json`. `seasonal_credit_day` carimba o
	// dia da janela (o mapa por nação é zerado na virada).
	Money seasonal_credit_granted = Money{};
	Money seasonal_credit_refunded = Money{};
	Money seasonal_credit_repaid = Money{};
	int seasonal_credit_count = 0;
	int seasonal_credit_defaults = 0;
	int seasonal_credit_day = -1;
	std::map<std::string, int> seasonal_credit_per_nation_today;
	std::map<std::string, int> seasonal_credit_refused;
	// §12.6.3-C (R6) - FUNDO de capitalizacao do banco publico para o credito
	// de capacidade. Fluxo e estoque sao de MEDICAO: o hook em `bank::lend`
	// debita o Tesouro (transferencia; o resto vira divida publica) e credita
	// `cash + capital` do banco publico pelo gap EXATO do pedido. `capacity_
	// fund_stock` e' o estoque acumulado por nacao (base do teto de 0,25% do
	// PIB); `capacity_fund_month_cash` acumula a parcela de CAIXA do mes (teto
	// de 10% do disponivel acima do piso). Zerar/limpar na virada do dia/mes:
	// `reopen_credit_roll_day`.
	double capacity_fund_allocated = 0.0;   // total injetado (caixa + divida)
	double capacity_fund_treasury = 0.0;   // parcela paga com caixa do Tesouro
	double capacity_fund_debt = 0.0;       // parcela virou divida publica
	int capacity_fund_events = 0;          // numero de capitalizacoes
	int capacity_fund_day = -1;
	double capacity_fund_today = 0.0;      // fluxo do dia corrente
	int capacity_fund_events_today = 0;
	int capacity_fund_month = -1;
	std::map<std::string, double> capacity_fund_stock;
	std::map<std::string, double> capacity_fund_month_cash;
	std::map<std::string, double> capacity_fund_nation_today;
	int crisis_auctions = 0;
	Money crisis_auction_value = Money{};
	int crisis_auctions_unsold = 0;
	int crisis_farm_area_reductions = 0;
	int crisis_power_auctions = 0;
	Money crisis_power_auction_value = Money{};
	// D-099: composição das falências do mundo para o diagnóstico do 365 d
	// (contadores de RUNTIME, não serializados; zeram no load). Por produto
	// (`output_product`) e quantas eram primárias COM plano de safra.
	int bankrupt_by_output[kMaxProducts] = {};
	int bankrupt_planned_primary = 0;
	int depleted_mines = 0;
	// BORDA (leva Money int64, sobra do B5): os dois vasos do mundo em ticks
	// (1e-4). `transport_cash` e' o estoque LEGADO de frete que a rampa R3b
	// devolve ao setor privado; `construction_cash` recebe o fundo de obra que
	// nao tem dono localizado. Nenhum pagamento os escreve por `double`: a
	// quantizacao acontece UMA vez na porta que paga (`Money`).
	Money transport_cash = Money{};
	// B5a: posicao externa em `Money` (ver `/sim/money.h`).
	Money foreign_cash = Money{};
	// R3 (rework.external): flags do setor externo, a sonda do R3.0 (runtime),
	// o preco mundial do R3c (serializado no v45 quando `world_trade`) e o
	// balanco de pagamentos do R3e (serializado no v45 quando `bop`).
	ExternalRework external_rework;
	// R4 (rework.prices): flags do pilar de precos (R4a0 = leitura apenas).
	PricesRework prices_rework;
	// R5 (rework.people): flags de pessoas (R5a = cohorts).
	PeopleRework people_rework;
	// R6a (rework.basket_split): reparticao CORRIGIDA da cesta alimentar
	// (water-filling + orcamento por custo/caloria). Default compilado FALSE:
	// o caminho antigo de `consumption.cpp` (phase_income) continua byte a
	// byte o de hoje. Nao e' chave do save: a flag e' configuracao, nao estado.
	bool basket_split = false;
	// R6b (rework.services_demand): servicos por DEMANDA. Default compilado
	// FALSE: OFF = caminho atual intocado (residuo de `phase_accounting`, save
	// e status byte-identicos). ON: envelope D1 no consumo, V*/V_ema/V_posted,
	// folha unica e legado D3. `services_demand_ready` e' o marcador de
	// semeadura (D7): um load sem o bloco semeia pelo estado corrente; um load
	// com o bloco NUNCA re-semeia. Nenhum dos dois vai ao save.
	bool services_demand = false;
	bool services_demand_ready = false;
	// ESCALA leva 4 (D-ESC-17): seed do dia 0 realista. Default compilado
	// FALSE e SEM flip nesta leva; so' vale com services_demand +
	// informality_endogenous + investment_endogenous ON. A flag e'
	// configuracao de MUNDO NOVO: o load nunca re-semeia. `day0_seeded` marca
	// que a semente rodou (save legado/save ON nao roda de novo).
	bool day0_realistic = false;
	bool day0_seeded = false;
	std::string day0_config_note;
	// ESCALA �17.13/B1 (rework.ports_day0): semeia os portos reais de
	// `ports_2026.json` e le' `capacity_t_per_day` do arquivo. Default FALSE;
	// so' vale com `day0_realistic` ON. Configuracao de mundo novo: o load
	// preserva os portos/capacidades do save; o flag nao vai ao save.
	bool ports_day0 = false;
	// ESCALA §17 (rework.day0_goods): seed da industria de bens (16
	// categorias). Default FALSE; so' vale com `day0_realistic` ON e mundo
	// novo. `day0_goods_seeded` impede a segunda semeadura; o load nunca
	// re-semeia. `goods_production` e' a definicao estatica do G1.
	bool day0_goods = false;
	bool day0_goods_seeded = false;
	GoodsProductionData goods_production;
	GoodsSeedReport day0_goods_report;
	// ESCALA §17.14 (C-REOPEN): sinal DOWNSTREAM do dia por nacao x produto —
	// `desired - demand` do dia > 0 (shortage do mercado; o campo `shortage`
	// ja' foi zerado no inicio do dia) ou `input_unavailable` publicado por
	// planta ativa, propagado para os insumos pela BOM. Runtime puro: e'
	// reconstruido todo dia com `day0_goods` ON e nao vai ao save.
	std::map<std::string, std::vector<char>> reopen_downstream_signal;
	int reopen_downstream_signal_day = -1;
	// D-MEM-03 (rework.service_tail_aggregate): cauda generica por
	// cidade x setor. Default COMPILADO FALSE; so' tem efeito com
	// `day0_realistic` ON (a cauda so' existe la). OFF mantem o caminho por
	// firma byte a byte. A flag e' configuracao e nao vai ao save.
	bool service_tail_aggregate = false;
	// H5 (D-ESC-28): re-ancora da comida pelo PREÇO RELATIVO. Default FALSE e
	// so' vale com `day0_realistic` ON (mundo novo). `factor` e' a definicao
	// estatica (`rework.food_price_anchor.factor`, default 1,0); `k_min` e' o
	// piso declarado; `applied` e' o fator efetivo (pode subir por solvencia da
	// fazenda). `kNeedPerCapita` NAO muda: a necessidade fisica e' piso de
	// subsistencia. Nenhum destes campos vai ao save (as consequencias — os
	// precos — ja' estao em `base_prices`/mercados do save).
	bool food_price_anchor = false;
	double food_price_anchor_factor = 1.0;
	double food_price_anchor_k_min = 0.5;
	double food_price_anchor_applied = 1.0;
	double food_price_anchor_solvency = 0.0;
	std::string food_price_anchor_binding_nation;
	bool food_price_anchor_solvency_bound = false;
	bool food_price_anchor_solvency_above_one = false;
	bool food_price_anchor_applied_done = false;
	// ESCALA §13.10/§13.11 (rework.basket_reanchor): re-ancora da cesta
	// NAO-SERVICO pelo DADO ICP (`t` = food/HFCE, `sigma` = service/HFCE) e o
	// aluguel do modelo de moradia. Default FALSE; so' vale com
	// `day0_realistic` ON. Configuracao de fluxo: nao vai ao save (nada e'
	// estado; `t`/`sigma` vem da definicao e o realizado e' derivado todo dia).
	bool basket_reanchor = false;
	// D-MEM-04: relatorio da compactacao one-time no load (save antigo com a
	// flag ON). Transitorio de runtime; nao vai ao save.
	bool service_aggregate_compacted = false;
	int service_aggregate_compacted_firms = 0;
	// R6c (rework.informality_endogenous): informalidade endogena. Default
	// COMPILADO FALSE, flip PROIBIDO nesta fase (so' depois de R6d). ON liga a
	// transicao desempregado->informal por duracao, a rampa de 12 meses, o
	// estoque explicito e o bloco aditivo do save. A curva e' declarada e
	// parametrizavel para o laboratorio (nunca calibrada contra o ILO):
	// `informality_hazard_*` e `informality_ramp_months` sao configuracao, nao
	// estado; nao vao ao save.
	bool informality_endogenous = false;
	double informality_hazard_delay = kInformalHazardDelayMonths;
	double informality_hazard_slope = kInformalHazardSlope;
	double informality_hazard_max = kInformalHazardMax;
	int informality_ramp_months = kInformalRampMonths;
	double informality_formalization_demand = kFormalizationDemand;
	// R6d (rework.underemployment): subemprego D4. Default COMPILADO FALSE e
	// flip PROIBIDO nesta leva. ON liga o estado matriz 3x3, a reserva da vaga
	// do nivel antes do matching, a publicacao por origem/slot e a correcao da
	// media paga por nivel na distribuicao de estratos. A flag e' configuracao
	// de fluxo (nao vai ao save); o bloco de estado so' existe com ela ON.
	bool underemployment = false;
	// FB b1 (rework.investment_endogenous): investimento endogeno em SERVICOS.
	// Default COMPILADO FALSE e SEM flip nesta leva. OFF = nenhum calculo,
	// chave de status ou bloco de save novo (pins do R6a/R6b/R6c/R6d valem).
	// ON liga a EMA de 30 d da margem por cidade x setor, o gatilho
	// margem>=8% + unmet>=10%, a fila/orcamento mensal de projetos, o funding
	// caixa->poupanca->credito, a depreciacao e a saida gradual. A flag e'
	// configuracao de fluxo (nao vai ao save); o bloco aditivo `investment` so'
	// existe com ela ON e o marcador `service_investment_day` por cidade.
	bool investment_endogenous = false;
	// FB b2 (sub-chave `industry`, default false): liga o caminho INDUSTRIAL
	// do investimento endogeno (EMA por planta, gatilho com gate de insumo,
	// depreciacao/saida e ociosidade D-083). A mestra continua dona do bloco
	// de estado; OFF em qualquer uma mantem o mundo byte-identico.
	bool investment_endogenous_industry = false;
	// §2.1 (rework.plant_maintenance, default false): declara/contabiliza a
	// manutencao de TODA planta com `capital_per_capacity` valido no custo,
	// na margem/EMA e no resultado (o caixa continua debitado no fechamento
	// mensal do b2). OFF = nenhum calculo/campo novo no caminho do dia.
	bool plant_maintenance = false;
	// §2.1 (rework.maintenance_efficiency, default false): curva DIARIA de
	// degradacao da eficiencia enquanto a manutencao mensal nao e' paga,
	// ate' `crisis.mothball_efficiency_retention` no horizonte
	// `crisis.mothball_days`. Reusa os numeros da D-126; nao substitui o
	// gatilho de hibernacao (`loss_days`).
	bool maintenance_efficiency = false;
	// §2.2 (rework.demolition_scrap, default false): comando `demolish` com
	// sucata = book x `crisis.auction_discount` (30%, reusa D-126), paga pelo
	// setor de servicos e creditada ao dono (dinheiro conservado).
	bool demolition_scrap = false;
	// §2.3 (rework.infra_production, default false): multiplica o teto da
	// planta INDUSTRIAL (recipe >= 0) por `infra_productivity_multiplier`
	// (1,0-1,30, o mesmo helper do primario/B5).
	bool infra_production = false;
	// §2.3 (rework.infra_freight, default false): multiplica o frete RODOVIARIO
	// (truck) por `infra_access_multiplier` da regiao de ORIGEM (1,0-1,30).
	// Navio/aviao ficam em 1,0 (a estrada nao governa o modal).
	bool infra_freight = false;
	// R7.1 (rework.housing_rating, default false): atualiza o historico de
	// credito do tomador por quintil (EMA H=90 sobre o aluguel pago contra a
	// obrigacao reservada). OFF = campo constante 0.5 e nenhum fluxo muda.
	bool housing_rating = false;
	// R7.2 (rework.housing_market, default false): preco do imovel por cap rate
	// efetivo (deficit) e teto preco/renda DERIVADO DIARIAMENTE no ponto unico
	// de leitura/publicacao (`market_metrics`/`metrics` e status), sem estado
	// mensal persistido; publica `cap_rate_effective`/`price_to_income` em
	// cidade/regiao/nacao e, com ON, `price` (get_urban_city) e o agregado R7.0
	// `housing_price_to_income` refletem o preco derivado. OFF = preco legado
	// `rent*12/kUrbanCapRate` e status sem as chaves novas.
	bool housing_market = false;
	// R7.3 etapa 1 (rework.housing_credit, default false): venda a vista
	// FIRM -> HOUSEHOLD, posse por unidade/tier e save v50. Exige
	// `housing_rating` E `housing_market` ligadas; sem elas a flag e' tratada
	// como desligada e o motivo vai para `housing_credit_config_error`
	// (mesmo padrao dos checks de `banks.*`).
	bool housing_credit = false;
	std::string housing_credit_config_error;
	// R7.4 (rework.housing_supply, default false): construcao recalibrada
	// (reposicao da depreciacao + deficit no gatilho, POPULAR pelo incorporador
	// quando a falta popular persiste), moradia social contraciclica no fluxo
	// mensal do city_gov e `housing_stress` consumido na migracao B4. Exige
	// `housing_market` E `housing_credit` ligadas (depende de R7.2 e R7.3);
	// sem elas a flag e' tratada como desligada e o motivo vai para
	// `housing_supply_config_error` (mesmo padrao de housing_credit/banks.*).
	// OFF mantem construcao, social e migracao byte a byte como antes.
	bool housing_supply = false;
	std::string housing_supply_config_error;
	// R8.0 (rework.fleet_diag, default false): diagnostico SO LEITURA da frota
	// real x derivada (docs/economy/fleet_r8.md secao 5). Publicado no status
	// SO com a flag ON; nenhuma escrita de estado, save ou dinheiro. OFF mantem
	// status/save/digest byte a byte como antes.
	bool fleet_diag = false;
	// R8.1 (rework.fleet_entities, default false): pool de frota com dono
	// (docs/economy/fleet_r8.md secao 5). OFF nao cria estado, bloco de save
	// nem chave de status; ON persiste os pools additively no save v51.
	bool fleet_entities = false;
	// R8.2 etapa 1 / R8.3 (rework.fleet_freight, default false): frete pago
	// ao dono do pool FleetEntity (tarifa ModeSpec inalterada, so' muda quem
	// recebe). Exige fleet_entities ON; OFF bit a bit igual ao R3b.
	bool fleet_freight = false;
	std::string fleet_freight_config_error;
	// R8.3 etapa 1 (rework.fleet_acquisition, default false): aquisicao a vista
	// e baixa de veiculos pelo grupo dono do pool (docs/economy/fleet_r8.md;
	// numeracao da instrucao, escopo R8.2 do doc). Exige fleet_entities E
	// fleet_freight ON; OFF bit a bit igual ao caminho legado.
	bool fleet_acquisition = false;
	std::string fleet_acquisition_config_error;
	// R8.5 etapa 1 (rework.fleet_replacement_signal, default false): sinal de
	// demanda de reposicao da frota a industria (docs/economy/fleet_r8.md secao
	// R8.5). Exige fleet_acquisition ON (que exige fleet_entities +
	// fleet_freight); sem ela a config e' recusada com erro visivel. OFF bit a
	// bit: nao calcula ancora, cache sem assinatura nova, status/save sem
	// chave nova, sem fluxo de dinheiro e sem bump de save.
	bool fleet_replacement_signal = false;
	std::string fleet_replacement_signal_config_error;
	// R8.6 (rework.vehicle_seed, default false): semente dia-0 de fabricas de
	// veiculos + cadeia companheira (docs/economy/vehicle_seed.md; D-158).
	// Exige day0_goods ON e mundo novo; OFF nao toca estado, save ou status.
	bool vehicle_seed = false;
	bool vehicle_seed_seeded = false;
	int vehicle_seed_plants = 0;
	std::string vehicle_seed_config_error;
	// R8.7 (rework.vehicle_inputs, default false): semente dia-0 de tires +
	// rubber (20+20 t/d, declarado) e sinal 1 nivel aos insumos diretos.
	// Exige day0_goods ON e mundo novo; OFF nao toca estado, save ou status.
	bool vehicle_inputs = false;
	bool vehicle_inputs_seeded = false;
	int vehicle_inputs_plants = 0;
	std::string vehicle_inputs_config_error;
	// R8.7 (rework.vehicle_pop_demand, default false): consumo pequeno de
	// veiculos pelas familias (truck por quintil; ship/plane no topo HIC).
	// Dinheiro sai pelo caminho de consumo existente (sem folha nova).
	bool vehicle_pop_demand = false;
	std::string vehicle_pop_demand_config_error;
	// D-161 (rework.b2b_allocation, default false): leva estrutural do B2B.
	// ON: (d) pedido do comprador pela regua operada, (a) reserva do vendedor
	// pelo realizado D16 e (e) rateio deterministico do insumo escasso entre
	// predios da mesma cidade por nivel topologico. OFF bit a bit identico.
	bool b2b_allocation = false;
	// R8.7: diagnostico runtime (nao vai ao save) do consumo de veiculos
	// pelas pops atendido, acumulado por modal (t/dia somado desde o dia 0).
	struct VehiclePopDemandDiag {
		double truck = 0.0;
		double ship = 0.0;
		double plane = 0.0;
	};
	VehiclePopDemandDiag vehicle_pop_demand_diag;
	// Acumulador do mundo (medicao, nao caixa): `fleet.freight_paid_total`.
	Money fleet_freight_paid_total = Money{};
	// Marcador do bloco aditivo `investment_industry` (save). -1 = save
	// antigo/sem bloco: a primeira observacao semeia a EMA do livro corrente,
	// sem reprojetar projeto nenhum.
	int investment_industry_day = -1;
	// R5b: diagnóstico acumulado das identidades do `maslow_spend` (máximos de
	// erro relativo e contagem de violações). Só leitura; não vai ao save e só
	// é publicado no status com `people.maslow` ON.
	struct MaslowDiag {
		double max_identity_error = 0.0;
		double max_budget_error = 0.0;
		double max_double_entry_error = 0.0;
		long long checks = 0;
		long long violations = 0;
		long long cells = 0;
	};
	MaslowDiag maslow_diag;
	// R5a: diagnóstico de load (bloco `cohorts` inconsistente/ilegível). Não
	// vai ao save; o teste e o status podem ler. Incrementa sem derrubar o
	// mundo (o pool cai no caminho legado).
	int cohorts_load_errors = 0;
	R3Diag r3;
	WorldPrice world_price;
	BopState bop;
	// R3b - frete ao dono: fracao diaria da rampa do `transport_cash` legado
	// (vem de rework.external.transport_cash_return_daily_frac) e a atividade
	// de frete acumulada por cidade de ORIGEM (id), base do rateio da rampa.
	// Runtime puro: nunca serializado e zerado no load.
	double transport_cash_return_daily_frac = 0.0;
	std::map<std::string, double> freight_owner_activity;
	// Setor de construção: recebe o capital investido em expansão.
	// BORDA (leva Money int64): ticks 1e-4, como `transport_cash`.
	Money construction_cash = Money{};
	double produced[kMaxProducts] = {};
	double consumed_total[kMaxProducts] = {};
	double produced_today[kMaxProducts] = {};
	double consumed_today[kMaxProducts] = {};
	// ESCALA §17/G4: demanda FINANCIADA de bens finais das familias no dia
	// anterior (cidade x produto, `market.effective` apos o consumo). A
	// producao roda ANTES do consumo, entao este buffer de runtime e' o sinal
	// que tira a planta do `sold_prev` (G2 declarou o gargalo). Entra no save
	// (bloco `day0_goods_seed`) para o RT ser bit-exato; save antigo sem o
	// campo volta vazio e reaquece pelo bootstrap, sem inventar sinal.
	std::vector<double> goods_demand_prev;
	// Produtos ativos (set_goods). 21 por padrão (cenário de validação).
	int products = 21;
	std::vector<std::string> product_names;
	std::unordered_map<std::string, int> product_lookup;
	// Receitas industriais e índice por id (recipes.json).
	std::vector<Recipe> recipes;
	std::unordered_map<std::string, int> recipe_lookup;
	// Cesta alimentar data-driven (needs.json); default = 5 culturas validadas.
	std::vector<int> food_products;
	std::vector<double> food_factors;
	// F3: tabela de necessidades por nível (needs.json), substitutos,
	// equivalência e consumo institucional do governo. `needs_loaded`
	// falso = comportamento de 1 nível (cenário AGRIA/PORTUS e saves antigos).
	std::vector<NeedsLevel> needs_levels;
	bool needs_loaded = false;
	int needs_food_level = -1;
	// Decaimento diário que perde exatamente durable_replacement_per_year em
	// 365 dias: 1 - (1 - r)^(1/365).
	double durable_decay = 0.0;
	std::vector<char> product_durable;  // por produto (goods.json durable)
	std::vector<int> government_products;
	std::vector<double> government_per_capita_day;
	// Bootstrap industrial já executado neste mundo.
	bool industry_seeded = false;
	// F4/F0: frota por nação (ordem determinística em fleet_order) e índices
	// dos bens da frota (diesel/jet_fuel/truck/cargo_ship/cargo_plane/spare_parts).
	std::unordered_map<std::string, Fleet> fleets;
	std::vector<std::string> fleet_order;
	// R8.1: inventario agregado por (dono, modal, classe), ordem determinista
	// de nacao (fleet_order + sobras lexicograficas) e modal truck/ship/plane.
	std::vector<FleetEntity> fleet_pools;
	int fleet_product_diesel = -1;
	int fleet_product_jet = -1;
	int fleet_product_truck = -1;
	int fleet_product_ship = -1;
	int fleet_product_plane = -1;
	int fleet_product_parts = -1;
	// F5: moedas por code/nacao, ordem determinística e tarifas declaradas.
	std::vector<Currency> currencies;
	std::unordered_map<std::string, int> currency_by_code;
	std::unordered_map<std::string, int> nation_currency;
	std::vector<Tariff> tariffs;
	std::unordered_map<std::string, double> tariff_lookup;
	// F9: grupos/empresas, política de IDE, incentivos, confiança e fluxos.
	std::vector<Group> groups;
	std::unordered_map<std::string, int> group_lookup;
	bool groups_seeded = false;
	std::vector<FdiPolicy> fdi_policies;
	std::unordered_map<std::string, int> fdi_lookup;
	std::vector<SectorIncentive> incentives;
	std::unordered_map<std::string, int> incentive_lookup;
	std::unordered_map<std::string, double> confidence;
	std::unordered_map<std::string, int> confidence_penalty_day;
	std::unordered_map<std::string, GroupFlow> group_flows;
	// C2a (D-103) — BANCO CENTRAL POR MOEDA (estado + medição).
	// Política do MUNDO: padrão monetário (central_bank::Standard; 0 =
	// fiduciário, o início declarado pelo plano) e a moeda de reserva global
	// (default USD, também declarado pelo plano — não é dado observado).
	int monetary_standard = 0;
	std::string reserve_currency = "USD";
	// Reserva de ouro do BC por CÓDIGO de moeda (t de ouro fino). Vem do dado
	// real da G2/D-101 (`strategic_reserves.json`) por `set_central_bank_gold`;
	// é ativo REAL (não entra na identidade financeira). `declared` falso =
	// nenhuma reserva declarada ainda (save v26, mundo sem a G2 aplicada).
	std::map<std::string, double> reserve_gold_tonnes;
	bool reserve_gold_declared = false;
	double reserve_gold_unallocated = 0.0;  // nação sem moeda na tabela
	// Série mensal do CPI por nação (medição) e o dia da última amostra.
	std::map<std::string, CpiHistory> cpi_history;
	int cpi_last_observe_day = -1;
	// C2b1 (D-104) — POLÍTICA MONETÁRIA: um estado por MOEDA (a mesma entidade
	// por moeda da C2a), a dívida pública por nação e o M0 criado no dia.
	std::map<std::string, MonetaryState> monetary;
	std::map<std::string, Money> gov_bonds;
	// C6 (D-114): títulos públicos emitidos no resgate de um banco SEM banco
	// central (dolarizado/sem moeda própria, ou moeda sem estado monetário
	// salvo). Não há BC para carregar o papel: ele fica em poder do SETOR
	// EXTERIOR, pago pela posição externa (`foreign_cash`). O título é o claim
	// do credor e entra em `Ledger.external_claims`, fechando a identidade da
	// C1 (sem ele, `financial_sum = −valor`). Save v34.
	std::map<std::string, double> external_bonds;
	// C2b2 (D-106) — CÂMBIO: estado por moeda (paridade, banda, reservas,
	// conversão do ouro), o anel de eventos do status e os parâmetros de regra
	// (largura da banda, fatia de defesa, cobertura do padrão ouro; default de
	// jogo em data/definitions/economy/exchange_policy.json). Save v29.
	std::map<std::string, FxState> fx;
	std::vector<FxEvent> fx_events;
	double fx_band_width = 0.0;        // 0 = default (kBandWidthDefault)
	double fx_defence_share = 0.0;     // 0 = default (kDefenceShareDefault)
	double fx_gold_reserve_ratio = 0.0;// 0 = default (kGoldReserveRatioDefault)
	// C2c (D-108) — REGIME REAL por moeda (IMF AREAER 30/04/2026), ancora
	// (moeda ou cesta), emissor e trava de uniao monetaria. Save v31; mundo
	// sem o dado continua com o regime que veio no save (nada e inventado).
	std::map<std::string, FxRegimeInfo> fx_regime;
	std::string fx_regime_source;              // ex.: "IMF AREAER 2026 (30/04/2026)"
	std::vector<std::string> fx_no_policy_nations;  // dolarizados/sem moeda propria
	double emission_today = 0.0;
	// §12.6.3-C (R6): base M0 do dia (contagem canonica antes da emissao),
	// lida pela valvula de 1%/dia do FUNDO de capitalizacao. Runtime puro:
	// recalculada no `phase_reset`; nao vai ao save.
	double m0_last = 0.0;
	// C4 (D-110): dinheiro BANCÁRIO criado no dia (variação dos depósitos na
	// fase de crédito; positiva ao emprestar/dividendar, negativa ao receber
	// principal/juro e no calote). O BC só cria M0: a conservação do dia vira
	// `money_after = money_before + emission_today + bank_money_today`.
	double bank_money_today = 0.0;
	// D-126: soma ASSINADA do dinheiro bancário criado/destruído (M1) em todos
	// os dias VÁLIDOS desde o dia 0. `money_total` pode crescer legitimamente
	// pelo crédito de giro; os guardas de conservação comparam o fim com
	// `inicial + emissão + bank_money_delta_total`, não com o inicial puro.
	double bank_money_delta_total = 0.0;
	// C3 (D-107) - CRÉDITO DE EMPRESA: banco agregado por nação e as regras do
	// crédito. `bank_credit_enabled` é ESTADO (vai ao save: pode ser ligado por
	// comando A3); os parâmetros abaixo são REGRA (vêm de
	// data/definitions/economy/bank_credit.json, como os do câmbio/emissão) e
	// 0 significa "usar o default declarado em sim/bank.h". LIGADO no mundo
	// novo desde a D-111 (a C4 criou o credor); save antigo sem o bloco do
	// banco continua carregando desligado.
	std::map<std::string, Bank> banks;
	bool bank_credit_enabled = true;	double bank_spread = 0.0;         // 0 = kSpreadDefault (2 p.p.)
	double bank_leverage_cap = 0.0;   // 0 = kLeverageCapDefault (1,0)
	double bank_interest_cover = 0.0; // 0 = kInterestCoverDefault (2,0)
	int bank_default_days = 0;        // 0 = kDefaultDaysDefault (30)
	// R7.3 etapa 3 (secao 5.3): atraso de juros (dias) que tambem dispara o
	// calote; 0 = kInterestArrearsDaysDefault (90, bank_credit.json).
	int bank_interest_arrears_days = 0;
	double bank_repay_share = 0.0;    // 0 = kRepayShareDefault (0,5)
	// §12.3.7 (R6): cap de reaberturas FINANCIADAS por nação/dia.
	// 0 = kReopenCreditMaxPerNationDayDefault (4, bank_credit.json).
	int bank_reopen_credit_max_per_nation_day = 0;
	// §13 (R6): crédito de safra — flag e parâmetros de regra (espelho de
	// bank_credit.json; 0 = default de sim/bank.h). `enabled` é ESTADO (vai ao
	// save quando ligado); os demais são REGRA (como spread/cap do §12).
	// A linha nova nasce ATRÁS DE FLAG (false), para isolar o efeito no gate.
	bool bank_seasonal_credit_enabled = false;
	int bank_seasonal_credit_lead_days = 0;         // 0 = default 10
	double bank_seasonal_credit_revenue_share = 0.0; // 0 = default 0,5
	int bank_seasonal_credit_max_per_nation_day = 0; // 0 = default 24
	// R7.3 (secao 5.1-E8): limites anti-explosao do perfil hipotecario
	// (espelho de bank_credit.json; 0 = default de sim/bank.h).
	int bank_housing_credit_max_per_nation_day = 0;   // 0 = default 8
	double bank_housing_credit_max_share_of_loans = 0.0; // 0 = default 0,30
	// R2a (rework.banks): bloco de politica e o dado do seed por nacao. Sem
	// `banks_rework.enabled` nenhuma chave nova entra no save e nenhuma soma
	// muda (OFF bit a bit).
	BanksRework banks_rework;
	BankSeed bank_seed;
	// C6 (D-114) - CRISE BANCARIA: regras declaradas (bank_crisis.json, espelho
	// em sim/bank_crisis.h), o fundo de seguro por nacao e o anel de eventos.
	// `enabled` e estado (save v34); o resto e REGRA (0 = default declarado).
	// O fundo entra no `money_total` (premio/pagamento conservam dinheiro).
	BankCrisisPolicy bank_crisis;
	std::map<std::string, DepositInsurance> deposit_insurance;
	std::vector<BankCrisisEvent> bank_crisis_events;  // anel de 64
	int bank_crisis_events_total = 0;                // contador total (save)
	// C5 (D-112) - BOLSA: uma praça por nação e um papel por grupo listado.
	// `stock_enabled` é ESTADO (vai ao save); os demais são REGRA (0 = default
	// declarado em sim/stock.h). O canal de investimento (q de Tobin) é uma
	// alavanca de laboratório para o A/B do aceite, não um número de jogo.
	std::map<std::string, StockExchange> stock_exchanges;
	std::map<std::string, StockTicker> stock_tickers;
	bool stock_enabled = true;
	bool stock_investment_channel = true;
	double stock_risk_premium = 0.0;   // 0 = kRiskPremiumDefault (4 %)
	double stock_payout_ratio = 0.0;   // 0 = kPayoutRatioDefault (0,5)
	double stock_step = 0.0;           // 0 = kStepDefault (0,35/semana)
	double stock_expectation_k = 0.0;  // 0 = kExpectationKDefault (5 %/dia)
	// Caixa do governo por nação na ABERTURA do dia: a medição do déficit
	// (runtime; não vai ao save).
	std::map<std::string, double> gov_cash_open;
	// Setor de cada produto (goods.json → sector). Vazio = "primary".
	std::vector<std::string> product_sectors;
	// ESCALA §17.14 (C-COAL-ROOT): `kind` declarado de cada produto
	// (goods.json → kind: raw/final/intermediate/byproduct). A raiz do seed e'
	// o produto DECLARADO raw, nao "produto sem receita". Runtime apenas:
	// reconstruido por `set_goods` (nao vai ao save).
	std::vector<std::string> product_kind;
	// ------------------------------------------------------------------
	// PARTE E / D-116 — ENERGIA (save v35). Ver sim/power.{h,cpp}.
	// `power_cities` é paralelo a `cities`; `power_plants` guarda o parque
	// inicial (semeado do dado) e as usinas construídas; `power_grids` é a
	// rede por nação (só existe onde há operador nacional). `power_cash` é o
	// caixa agregado do setor elétrico (dinheiro do mundo, soma zero).
	// ------------------------------------------------------------------
	std::vector<PowerCityState> power_cities;
	std::vector<PowerPlant> power_plants;
	std::map<std::string, PowerGridState> power_grids;
	// E5 (D-117): interconexões entre redes nacionais (ano-base + obras).
	std::vector<InterconnectState> interconnects;
	bool power_interconnects_ready = false;
	bool power_ready = false;
	// B6: caixa do setor eletrico em ticks (1e-4); entra em `money_total`.
	Money power_cash = Money{};
	// ------------------------------------------------------------------
	// USINAS PRIVADAS (flag `rework.private_plants`, dependente de power_fuel).
	// OFF = nenhum campo é criado/escrito e o caminho B1 fica byte-idêntico.
	// ON: o parque é fatiado entre as 6 empresas do `companies.json` por nação
	// (campeã estatal com S e as 5 domésticas com (1-S)/5) e o resíduo do dia
	// é varrido para o dono (Tesouro/cidade ou caixa da empresa). O caixa da
	// empresa é dinheiro do mundo (money_total/balanço/alocação).
	// ------------------------------------------------------------------
	bool private_plants = false;
	std::string private_plants_config_error;
	std::vector<EnergyCompany> energy_companies;
	// Mix declarado por nação lido de `state_ownership_2026.json`. Só é usado
	// com a flag ON; não é dado observado (default ancorado na IEA 2016).
	std::map<std::string, StateOwnershipDef> state_ownership;
	// Modo da semeadura publicado no status: `sliced_exact` (mundo novo, fatia
	// exata) ou `whole_plant_legacy_save` (save antigo, usina inteira pelo
	// maior déficit de alvo). Persistido só com a flag ON.
	std::string energy_seed_mode = "whole_plant_legacy_save";
	// R1c (diagnostico, QA t177): custo de geracao do dia que o pool do setor
	// eletrico nao pagou (perda declarada, nao divida). Derivado; so status/
	// sonda, nao entra no save.
	double power_cost_unpaid = 0.0;
	// Leva P (etapa 1 / P-D1/P1/P4): combustivel da usina DENTRO do mercado
	// (demanda postada antes de production/national/world/trade), massa em
	// t/MWh (o espelho legado declara t/kWh) e salario da usina ancorado no
	// salario-dia do mundo (`salary_day_xgs`), nao no 20,0 fixo. LIGADA so'
	// pelo bloco `power_fuel` do rework/CLI; DESLIGADA = caminho anterior bit
	// a bit (nenhuma chave nova no save/status, nenhum sinal no mercado).
	bool power_fuel = false;
	// Demanda de combustivel do dia por cidade x produto (t/dia), montada no
	// fim de `phase_power` e lida por `city_input_demand` (a lista que a
	// camada nacional/mundial usa como alvo de estoque). Derivada; nao vai ao
	// save; vazia com a flag OFF.
	std::vector<double> power_fuel_demand;
	// Contadores do dia por fonte (t): consumido, comprado do estoque local e
	// importado (fallback apos o comercio). Derivados; so' status/sonda.
	double power_fuel_consumed_t[kPowerFuelCount] = {};
	double power_fuel_local_t[kPowerFuelCount] = {};
	double power_fuel_import_t[kPowerFuelCount] = {};
	// F5 (conta de luz): valor XGS do combustivel importado por fonte, ja' com
	// o premio de importacao (a parcela de premio e' `valor x (1 - 1/premio)`).
	// Derivado do dia; so' status/sonda.
	double power_fuel_import_value[kPowerFuelCount] = {};
	// T2 da energia por predio (power_bybuilding_design.md §3.2/§4.1/§5.1):
	// flag de COMPOSICAO + ELASTICIDADE + CUSTO por predio. LIGADA so' pelo
	// bloco `power_bybuilding` do rework/CLI; o tick redistribui o bloco
	// industrial da ancora pelo fisico do predio (conservacao exata), aplica
	// a elasticidade leve de servicos+outros e atribui a conta da cidade ao
	// predio. DESLIGADA = nenhuma chave nova, mundo identico.
	bool power_bybuilding = false;
	// Marca de RUNTIME: o `phase_power` ja' calculou o plano fisico do dia
	// (`Building::power_plan_mwh`). Antes do 1o tick (status do dia 0) o plano
	// nao existe e o status cai na formula declarada sobre a capacidade; depois
	// ele publica o MESMO plano que a composicao e a conta usaram (c4).
	// Derivada; nao vai ao save.
	bool power_plan_ready = false;
	// Intensidade eletrica por produto em MWh/t (data/definitions/energy/
	// power_intensity_2026.json, carregada pelo PowerService). Regra declarada,
	// nao persistida; vazia sem o arquivo. So' a medicao do status le o mapa.
	std::map<std::string, double> power_intensity_mwh_per_t;
	// ESCALA §19.13 (rework.external.b2b_v1): contadores do dia do canal B2B,
	// indexados por produto (t/dia). `b2b_demand_t` e' o fluxo modelado por
	// produto (city_input_demand sem a parcela de varejo); `b2b_posted_t` e' o
	// volume efetivamente postado (floor do fluxo pela cobertura); os demais
	// medem o casamento e o que o cais/caixa/frota bloquearam. O residual de
	// importacao com premio e' o mesmo `power_fuel_import_t` por fonte, copiado
	// para o produto. Vazios com a flag OFF; derivados, so' status/save ON.
	std::vector<double> b2b_demand_t;
	std::vector<double> b2b_posted_t;
	std::vector<double> b2b_matched_national_t;
	std::vector<double> b2b_matched_world_t;
	// Valor executado do contrato (XGS/dia): quantidade casada x preco pago
	// (CIF, `settled.paid`). `b2b_avg_price` e' derivado no status
	// (`matched_value / (matched_national_t + matched_world_t)`), nunca um
	// preco de contrato inventado.
	std::vector<double> b2b_matched_value;
	// F1/a2: o mesmo valor executado separado por camada e a decomposicao
	// FOB + frete do lote (`settle_shipment` devolve goods_value/freight).
	// A soma nacional+mundial fecha `b2b_matched_value`; FOB+frete fecha o
	// valor pago (CIF). Aditivo, so' status/save ON.
	std::vector<double> b2b_matched_value_national;
	std::vector<double> b2b_matched_value_world;
	std::vector<double> b2b_matched_fob_national;
	std::vector<double> b2b_matched_fob_world;
	std::vector<double> b2b_matched_freight_national;
	std::vector<double> b2b_matched_freight_world;
	// F2 (a1): janela de `inventory_cover_days` do casado/postado por produto
	// (anel achatado `cover * products`; `window_pos` e' o proximo slot). O
	// fator do alvo e' a razao das somas da janela. Vazio = caminho de 1 dia
	// (bootstrap/d0/load antigo). Aditivo, so' com b2b_v1.
	std::vector<double> b2b_posted_window;
	std::vector<double> b2b_matched_window;
	int b2b_window_cover = 0;
	int b2b_window_pos = 0;
	int b2b_window_filled = 0;
	// F2 (a1): a mesma janela para o insumo da lavoura, por nacao (total
	// postado e consumido do dia). `agri_window_day` evita anexar duas vezes
	// quando a producao roda mais de uma vez no mesmo dia (testes).
	std::map<std::string, std::vector<double>> agri_posted_window;
	std::map<std::string, std::vector<double>> agri_consumed_window;
	int agri_window_pos = 0;
	int agri_window_filled = 0;
	int agri_window_day = -1;
	std::vector<double> b2b_blocked_port_t;
	// Bloqueio de caixa corrigido (ESCALA F1): shortfall UNICO por
	// comprador/dia (`room - delivered`, capado em `room`) e o mesmo shortfall
	// em valor (`shortfall x preco executado/ofertado`). O antigo acumulador
	// somava a mesma tonelada recusada por vendedor.
	std::vector<double> b2b_blocked_cash_t;
	std::vector<double> b2b_blocked_cash_value;
	std::vector<double> b2b_blocked_fleet_t;
	std::vector<double> b2b_import_residual_t;
	// F5 (t151): bloqueio de caixa do dia agregado POR CIDADE (soma dos
	// produtos) em t e XGS, para o digest publicar onde o caixa bateu.
	// Derivado do dia; nao vai ao save.
	std::vector<double> b2b_blocked_cash_city_t;
	std::vector<double> b2b_blocked_cash_city_value;
	// REGRA (não persistida): espelho de data/definitions/energy/power_params.json.
	PowerParams power_params;
	// Preços-base dos bens (data-driven: set_goods/initialize_world).
	double base_prices[kMaxProducts] = {
		40.0, 60.0, 55.0, 42.0, 15.0, 25.0, 3000.0, 10.0, 200.0, 400.0,
		15.0, 5000.0, 6.0, 60.0, 30.0, 45.0, 35.0, 45.0, 70.0, 25.0, 500.0};
	// Retrato do tick reaproveitado entre dias (ver tick_core).
	Snapshot snapshot_buffer;
};

} // namespace ogs

