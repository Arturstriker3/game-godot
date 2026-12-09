#pragma once
// PARTE E / D-116 — energia elétrica: usinas, geração, redes por região/
// nacional, despacho por mérito, preço e consequências da falta.
//
// Modelo DETERMINÍSTICO (sem sorteio, ordem fixa por índice):
//   * eletricidade é FLUXO (não estocável); o preço é por REDE em XGS/MWh;
//   * a rede nacional só existe onde o dado público declara OPERADOR
//     NACIONAL, e inclui só as cidades CONECTADAS; cidade parcial troca com
//     a rede até `line_mw`; cidade isolada roda só com as próprias usinas;
//   * demanda = famílias (per capita × acesso) + indústria/serviços/outros
//     (participação declarada) + perdas T&D;
//   * despacho diário por custo marginal; falta = racionamento que limita a
//     produção industrial (quase proporcional), derruba o emprego, os
//     serviços e a satisfação (crescente com a duração), contrai o PIB e a
//     receita dos grupos pelos canais que já existem.
//
// Parâmetros: data/definitions/energy/power_params.json (default de jogo
// declarado, espelho aqui). Números novos NÃO são inventados como dado: são
// modelo declarado, com a fonte pública dos DADOS (acesso/perdas, parque,
// potencial) registrada em docs/economy/E2E3_power_grid.md.

#include "../../sim_constants.h"
#include "../../sim_types.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace ogs {

struct WorldState;

// ---------------------------------------------------------------------------
// Parâmetros de REGRA (não vão ao save; 0 = default declarado daqui).
// ---------------------------------------------------------------------------
struct PowerParams {
	// Demanda: kWh por pessoa/dia no índice de renda 1,0, elasticidade-renda
	// e teto do índice (evita outlier de PPP per capita). Participação por
	// bloco (soma 1,0) — modelo declarado, não dado por país.
	double kwh_per_capita_day = 9.0;
	double income_elasticity = 1.0;
	double income_index_cap = 5.0;
	double share_households = 0.30;
	double share_industry = 0.42;
	double share_services = 0.21;
	double share_other = 0.07;
	double access_floor = 0.02;
	// Fator de capacidade por fonte (anual). Solar pode ser sobreposto pelo
	// PVOUT mensal do Global Solar Atlas (por cidade). Vento sem sazonalidade
	// (o GWA não publica série mensal) — dívida declarada.
	double cf[kPowerFuelCount] = {0.50, 0.22, 0.35, 0.60, 0.55,
		0.40, 0.85, 0.55, 0.45};
	// Perdas T&D: piso técnico > 0, teto do dado, redução pela infra B5.
	double loss_floor_pct = 4.0;
	double loss_max_pct = 40.0;
	double loss_infra_reduction = 0.25;
	// Rede: acesso (%) a partir do qual a nação declara operador nacional; e
	// os cortes do indicador urbano×rural para conectada/parcial.
	double operator_access_pct = 60.0;
	double connected_score = 80.0;
	double partial_score = 50.0;
	// Capacidade inicial da linha da cidade PARCIAL como fração do parque
	// local (MW) — modelo declarado; a obra (§15) troca o estado.
	double partial_line_share = 0.25;
	double partial_line_min_mw = 10.0;
	// Preço: escala do jogo, piso e teto de escassez declarados. D-118 — os
	// parâmetros MONETÁRIOS da energia (piso, teto, O&M, capex e capex de
	// linha) são declarados em SALÁRIO-DIA (unidade do nível salarial do sim)
	// e convertidos para XGS por `resolve_money`, com a âncora derivada do
	// próprio mundo (`salary_day_xgs`). A FORMA do preço não muda: a última
	// usina despachada continua definindo o preço, o teto continua sendo o
	// preço de escassez e o VOLL continua múltiplo do preço da rede.
	double price_scale = 1.0;
	double price_floor_sd = 0.05;
	double price_ceiling_sd = 30.0;
	// Combustível por MWh de térmica (t/MWh) e prêmio do combustível
	// importado quando o mercado local não cobre a compra (declarado).
	// Nuclear: 2,5e-5 t/MWh (faixa real 2,4-2,6e-5; Ember 2024,
	// ESCALA_desenho.md §19.2) = 2,5e-8 t/kWh neste espelho legado
	// (§19.3). O power_params.json acompanha o mesmo numero.
	double fuel_t_per_mwh[kPowerFuelCount] = {0.0, 0.0, 0.0, 0.00035,
		0.00018, 0.00023, 0.000000025, 0.0006, 0.0004};
	double fuel_import_premium = 1.5;
	// Consequências da falta: piso da indústria (geração própria/gerador a
	// diesel), piso quando há usina fóssil na própria cidade, fator de
	// serviços e sensibilidade/prazo da insatisfação.
	double industry_floor = 0.05;
	double self_generation_floor = 0.15;
	double service_factor_min = 0.5;
	// Repasse máximo do custo de energia ao preço industrial, como fração do
	// preço base do bem (modelo declarado): a conta da energia da cidade
	// dividida pelo valor da indústria local pode explodir onde a cidade tem
	// poucas plantas; o excedente fica como perda do setor, não vira preço.
	double industry_cost_share_max = 0.05;
	double stress_per_unserved = 4.0;
	double stress_duration_days = 10.0;
	// Racionamento: fração servida abaixo da qual o dia conta como blecaute.
	double ration_threshold = 0.995;
	// VOLL declarado (múltiplo do preço da rede) para o "PIB perdido".
	double voll_multiple = 100.0;
	// E7 (D-120) — TARIFA DE VAREJO por rede. O consumidor paga a tarifa
	// (= custo médio de geração do período ÷ (1 - parcela de rede/tributos) +
	// repasse de escassez suavizado); o gerador recebe o custo médio do
	// atacado e a diferença fica com a distribuidora/Estado pelo caixa que já
	// existe (`phase_power_settle`). A parcela de rede/varejo é DECLARADA a
	// partir do dado público da composição da tarifa (Eurostat nrg_pc_204 e
	// IEA Energy Prices and Taxes: rede + tributos ≈ 45-60% da tarifa
	// residencial da UE; ver docs/economy/E2E3_power_grid.md §E7). Não é um
	// número por país: o DADO por rede é o custo médio de geração da própria
	// rede, que varia com o parque. `retail_scarcity_days` é a janela da média
	// móvel do repasse de escassez (0 = repasse no mesmo dia).
	double retail_network_share = 0.55;
	double retail_scarcity_days = 30.0;
	// R6 (2026-12) — NÍVEL DE PARTIDA do caminho ON (`power_fuel`), decisão de
	// jogo declarada em docs/economy/power_anchor.md. `price_anchor` multiplica
	// o custo marginal do dia (combustível×âncora + O&M), o piso e o teto de
	// escassez JUNTOS: 1,0 = custo físico integral. NÃO é teto, tabela nem
	// preço fixo — combustível, escassez e racionamento continuam movendo o
	// preço livremente; o fator só ancora o nível do dia 0. `retail_network_share_on`
	// é a fatia de rede/tributos da tarifa nesse caminho (30-50% da conta
	// final); o caminho OFF mantém `retail_network_share` (0,55). `demand_scale`
	// é a fração simulada OFICIAL do mundo (Σ sim_population/Σ population,
	// R5-D1/R5-D8 = 16,68%) usada na âncora Ember, no parque e nas
	// interconexões; 0 = legado (fração urbana por nação). Tudo só com a flag
	// `power_fuel` ON: o OFF segue byte-idêntico.
	double price_anchor = 1.0;
	double retail_network_share_on = 0.40;
	double demand_scale = 0.0;
	// Obra da IA: dias de racionamento que disparam a decisão e o cooldown.
	int build_ration_days = 20;
	int build_cooldown_days = 60;
	// Capacidade nova máxima por decisão da IA, como fração da demanda da
	// rede, e a fração do parque atual usada como teto térmico (potencial).
	double build_share_demand = 0.08;
	double thermal_cap_multiple = 2.0;
	// Custo de obra declarado (SALÁRIO-DIA/MW) e prazo (dias) por fonte.
	double capex_per_mw_sd[kPowerFuelCount] = {900.0, 700.0, 750.0, 1200.0,
		1000.0, 900.0, 2600.0, 800.0, 900.0};
	double opex_per_mwh_sd[kPowerFuelCount] = {0.15, 0.10, 0.12, 0.25, 0.22,
		0.30, 0.35, 0.30, 0.30};
	int build_days_plant = 180;
	int build_days_line = 120;
	// Linha nova: capacidade em MW por custo (SALÁRIO-DIA/MW) e fração da
	// demanda.
	double capex_per_mw_line_sd = 150.0;
	double line_build_share_demand = 0.25;

	// --- D-122: balanceamento das renováveis (decisão de design do dono) ----
	// Renovável (hídrica/solar/eólica) é CARA de construir e produz menos que
	// a térmica: multiplicador de capex por fonte (aplicado só à obra NOVA; o
	// parque do ano-base mantém a calibração Ember), prazo de obra maior para
	// a hídrica, teto de CF da usina nova (potencial do sítio), penalidade de
	// balanceamento (inversor/curtailment sem armazenamento) e crédito de
	// capacidade no pico. TODO valor aqui é DEFAULT DE BALANCEAMENTO
	// DECLARADO, não dado observado (ver D-122 e
	// docs/economy/E2E3_power_grid.md §renováveis).
	// Ordem: hydro, solar, wind, coal, gas, oil, nuclear, biomass, other.
	double capex_mult[kPowerFuelCount] = {2.4, 2.2, 2.2, 1.0, 1.0, 1.0, 1.0,
		1.0, 1.0};
	int build_days_hydro = 420;
	double cf_cap[kPowerFuelCount] = {0.55, 0.25, 0.45, 1.0, 1.0, 1.0, 1.0,
		1.0, 1.0};
	double balance_penalty[kPowerFuelCount] = {0.95, 0.95, 0.90, 1.0, 1.0,
		1.0, 1.0, 1.0, 1.0};
	double capacity_credit[kPowerFuelCount] = {0.55, 0.35, 0.20, 1.0, 1.0,
		1.0, 1.0, 1.0, 1.0};
	// Amplitude da variação DIÁRIA determinística (média exata 1 em qualquer
	// janela de 365 dias, então o ano-base não se move) e a sazonalidade
	// hídrica (cheia/seca; hemisfério pelo centro do mapa).
	double weather_amp[kPowerFuelCount] = {0.0, 0.18, 0.30, 0.0, 0.0, 0.0,
		0.0, 0.0, 0.0};
	double hydro_season_amp = 0.25;
	// Curva declarada do vento: CF = ref × (v/ref_ms)^expoente, com teto em
	// `cf_cap[POWER_WIND]`. v é a média anual do GWA a 100 m (dado E6).
	double wind_cf_ref_ms = 6.0;
	double wind_cf_ref = 0.30;
	double wind_cf_exponent = 3.0;

	// --- D-118: unidade monetária da energia -------------------------------
	// `salary_day_xgs` = XGS por SALÁRIO-DIA, derivado do próprio sim no seed
	// (média ponderada pela população simulada do salário diário semeado do
	// trabalhador não qualificado). 0 = ainda não derivado; a conversão usa o
	// salário inicial declarado do núcleo (kLaborWageInitial). O valor vai ao
	// save no mapa de parâmetros: o load não re-deriva com o salário do dia.
	double salary_day_xgs = 0.0;
	// Valores EFETIVOS em XGS/MWh e XGS/MW, calculados por `resolve_money`
	// (não vão ao save; as usinas guardam o próprio custo resolvido).
	double price_floor = 0.05;
	double price_ceiling = 30.0;
	double capex_per_mw[kPowerFuelCount] = {900.0, 700.0, 750.0, 1200.0,
		1000.0, 900.0, 2600.0, 800.0, 900.0};
	double opex_per_mwh[kPowerFuelCount] = {0.15, 0.10, 0.12, 0.25, 0.22,
		0.30, 0.35, 0.30, 0.30};
	double capex_per_mw_line = 150.0;

	// Converte os parâmetros em SALÁRIO-DIA para XGS com a âncora do mundo.
	// Idempotente (sempre parte dos valores declarados `*_sd`).
	void resolve_money();

	// Preenche os campos presentes no mapa (nomes = campos do JSON).
	void apply(const std::map<std::string, double>& values);
};

// Leva P (etapa 1 / P-D1): o espelho legado (`power_params.json` e o default
// acima) declara o combustivel em t/kWh; a massa FISICA da usina e' t/MWh
// (gas 0,15-0,18 t/MWh = 150-180 kg/MWh, carvao 0,35, uranio 2,5e-5). A
// conversao e' declarada e aplicada UMA vez, no uso, so' com a flag
// `power_fuel` ligada: o JSON continua sendo o espelho do caminho legado, e o
// OFF segue byte-identico. 1 t/kWh = 1000 t/MWh.
inline constexpr double kFuelUnitTPerKwhToTPerMwh = 1000.0;

inline double power_fuel_rate_t_per_mwh(const PowerParams& params, int fuel,
		bool real_mass) {
	if (fuel < 0 || fuel >= kPowerFuelCount) {
		return 0.0;
	}
	const double rate = params.fuel_t_per_mwh[fuel] > 0.0
		? params.fuel_t_per_mwh[fuel] : 0.0;
	return real_mass ? rate * kFuelUnitTPerKwhToTPerMwh : rate;
}

// R6 — nível de partida e escala do caminho ON. As três funções são a única
// porta da regra: com `power_fuel` OFF devolvem exatamente o caminho anterior
// (1,0, `retail_network_share` e a escala legada de quem chama).
inline double power_price_anchor(const PowerParams& params, bool power_fuel) {
	return power_fuel ? std::clamp(params.price_anchor, 0.01, 10.0) : 1.0;
}

inline double power_retail_network_share(const PowerParams& params,
		bool power_fuel) {
	return power_fuel
		? std::clamp(params.retail_network_share_on, 0.0, 0.9)
		: params.retail_network_share;
}

inline double power_scale_fraction(const PowerParams& params, bool power_fuel,
		double legacy) {
	if (!power_fuel) {
		return legacy;
	}
	const double scale = std::clamp(params.demand_scale, 0.0, 1.0);
	return scale > 0.0 ? scale : legacy;
}

// Definições (dado público) por nação e por cidade.
struct PowerNationDef {
	double access_pct = 100.0;
	double access_urban_pct = 100.0;
	double access_rural_pct = 100.0;
	double loss_pct = 10.0;
	bool has_data = false;
	// Ancoragem nacional (D-116): demanda Ember do ano-base em MWh/dia, na
	// escala do mundo real (o núcleo multiplica pela fração simulada) e a
	// geração Ember do MESMO ano por fonte em MWh/ano. -1 = fonte não
	// publicada (sem calibração; fator global declarado); 0 = publicada como
	// zero (a fonte não gera naquele ano). Sem `has_demand`, a demanda usa a
	// curva global declarada (não há dado Ember para a nação).
	double demand_base_mwh_day = 0.0;
	double generation_mwh_year[kPowerFuelCount] = {};
	bool has_demand = false;

	PowerNationDef() {
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			generation_mwh_year[fuel] = -1.0;
		}
	}
};

struct PowerCityDef {
	double access_pct = 100.0;
	double loss_pct = 10.0;
	// Parque instalado inicial e teto (potencial) por fonte, MW.
	double park[kPowerFuelCount] = {};
	double cap[kPowerFuelCount] = {};
	// PVOUT mensal (kWh/kWp/dia) ÷ 24 h = fator de capacidade solar do mês.
	double solar_month[kPowerMonthCount] = {};
	// D-122: vento médio anual a 100 m (GWA, E6). 0 = sem amostra: a usina
	// nova usa o CF declarado (`cf_wind`) sem potencial local.
	double wind_ms = 0.0;
};

// E5 (D-117) — interconexão entre redes NACIONAIS, derivada do dado
// (data/definitions/energy/interconnects.json): par canônico `a < b`, a nação
// importadora do ano-base e a capacidade da linha em MW na escala do DADO
// (o seed multiplica pela fração simulada da nação importadora, como o parque).
struct InterconnectDef {
	std::string a;
	std::string b;
	std::string importer;
	double capacity_mw = 0.0;
	// E7 — CONTRATO DE SUPRIMENTO do ano-base: fluxo BRUTO bilateral médio
	// (MWh/dia ÷ 24 = MW na escala do dado) que o exportador entrega antes de
	// atender a própria demanda marginal, até a capacidade da linha. 0 = sem
	// contrato (a linha só participa do mercado de sobra da E5).
	double contract_mw = 0.0;
};

// Nomes canônicos das fontes (ordem de `PowerFuel`): usado no status/save.
const char* power_fuel_name(int fuel);
// Índice da fonte pelo nome; -1 = desconhecida.
int power_fuel_from_name(const std::string& name);
// Fontes térmicas (compram combustível): carvão, gás, óleo, nuclear, biomassa.
bool power_fuel_is_thermal(int fuel);

// --- D-122: regras declaradas do balanceamento das renováveis ---------------
// Fonte renovável intermitente (hídrica/solar/eólica).
bool power_fuel_is_renewable(int fuel);
// CF de sítio da usina NOVA: solar usa o PVOUT médio, eólica a curva do vento
// (`wind_ms`) e hídrica o CF declarado; teto `cf_cap` e penalidade de
// balanceamento já aplicados. É o que a obra nova rende — o parque do ano-base
// continua calibrado pela Ember (`cf_scale`), não por esta função.
double power_local_cf(const PowerParams& params, int fuel,
	double solar_month_mean, double wind_ms);
// Fator diário determinístico da fonte renovável (média exata 1 em qualquer
// janela de 365 dias): "clima"/sazonalidade com fase derivada da nação e, na
// hídrica, cheia/seca pelo hemisfério (centro do mapa). Térmica = 1.
double power_day_factor(const PowerParams& params, int fuel, int day,
	const std::string& nation, bool southern);
// Crédito de capacidade no pico (fração da potência que conta como firme).
double power_capacity_credit(const PowerParams& params, int fuel);
// Capex da obra NOVA (SALÁRIO-DIA/MW já resolvido em XGS/MW) com o
// multiplicador declarado da fonte.
double power_new_capex_per_mw(const PowerParams& params, int fuel);
// Prazo da obra nova em dias (hídrica tem prazo próprio, maior).
int power_build_days(const PowerParams& params, int fuel);

// D-122: materializa a usina de uma obra concluída (ou obra instantânea de
// teste). Única implementação usada por `complete_project` e pelo hook de
// construção instantânea — os campos da usina nova não podem divergir.
void apply_power_plant_project(WorldState& ws,
	const ConstructionProject& project);

// Aplica as DEFINIÇÕES e semeia o parque inicial. `only_missing` (default
// true) não sobrescreve o estado de um save.
void seed(WorldState& ws, const PowerParams& params,
	const std::map<std::string, PowerNationDef>& nations,
	const std::map<std::string, PowerCityDef>& cities, bool only_missing);

// E5 (D-117): semeia as interconexões do ano-base. Só entram pares cujas duas
// nações têm REDE NACIONAL (operador + ao menos uma cidade conectada) neste
// mundo; a capacidade é escalada pela fração simulada da nação importadora.
// `only_missing` preserva as linhas que vieram de um save (v36+).
void seed_interconnects(WorldState& ws,
	const std::vector<InterconnectDef>& defs, bool only_missing);

// Recalcula os índices derivados depois do load. Cidade sem estado de energia
// continua `power_ready = false` (ausência declarada).
void after_load(WorldState& ws);

// Usinas privadas: passagem idempotente de dono nominal para save antigo
// (parque já semeado) e para usina nova concluída. Só metadado; não move
// dinheiro nem re-semeia MW/capex. No-op com a flag OFF.
void assign_energy_owners(WorldState& ws);

// Mapa nome→valor dos parâmetros de REGRA (os mesmos nomes e as mesmas
// unidades do data/definitions/energy/power_params.json: MONETÁRIOS em
// SALÁRIO-DIA, ver D-118). O save v35+ guarda o mapa para o round-trip não
// perder a regra declarada, e desde D-118 inclui `salary_day_xgs` (a âncora
// XGS por salário-dia derivada do mundo) — `PowerParams::apply` relê.
void power_params_to_map(const PowerParams& params,
	std::map<std::string, double>& out);

} // namespace ogs
