#pragma once
// §19 (W0) — solo urbano, moradia e prefeitura por cidade.
// C++ puro (só STL): sem dependência do engine em sim/. As estruturas são
// AGREGADAS por cidade (sem agente por prédio) e vivem em WorldState em vetores
// paralelos a `cities` (mesmo índice). O W0 só define e carrega os dados;
// nenhuma fase diária os muta ainda (W1/W2/W3).

#include "housing.h"
#include "money.h"

namespace ogs {

// Uso do solo. A ordem é a do save e dos arrays por zona — não reordene.
enum Zone : int {
	ZONE_RES = 0,   // residencial
	ZONE_COM = 1,   // comercial/serviços
	ZONE_IND = 2,   // industrial
	ZONE_COUNT = 3,
};

// Gabarito permitido por zona: casa (baixa), prédio (média), torre (alta).
enum Density : int {
	DENSITY_LOW = 0,
	DENSITY_MID = 1,
	DENSITY_HIGH = 2,
	DENSITY_COUNT = 3,
};

// Padrão de renda do estrato (liga ao POPULAR/MEDIO/ALTO da distribuição).
enum Tier : int {
	TIER_POPULAR = 0,
	TIER_MEDIO = 1,
	TIER_ALTO = 2,
	TIER_COUNT = 3,
};

// Dono do imóvel: família (POP), empresa/grupo ou governo (moradia social).
enum Owner : int {
	OWNER_HOUSEHOLD = 0,
	OWNER_FIRM = 1,
	OWNER_GOVERNMENT = 2,
	OWNER_COUNT = 3,
};

// Posse por estrato: própria, alugada ou informal (favela).
enum Tenure : int {
	TENURE_OWN = 0,
	TENURE_RENT = 1,
	TENURE_INFORMAL = 2,
	TENURE_COUNT = 3,
};

// R7.3 (docs/economy/housing_r7.md secao 4.3): motivos de recusa da venda a
// vista FIRM -> HOUSEHOLD, contados no estado persistido (save v50).
enum HousingSaleRefusal : int {
	HOUSING_SALE_REFUSAL_STOCK = 0,    // sem unidade FIRM no tier alvo
	HOUSING_SALE_REFUSAL_SAVINGS = 1,  // poupanca nao cobre preco + colchao
	HOUSING_SALE_REFUSAL_PRICE = 2,    // sem preco de mercado valido
	HOUSING_SALE_REFUSAL_COUNT = 3,
};

// R7.3 (docs/economy/housing_r7.md secao 5.1/5.2): contrato do perfil
// hipotecario do modulo unico de credito. Lista aditiva por cidade no save
// v50; o id deterministico e' HMG-<city>-<quintil>-<dia>. `principal` e'
// o claim de principal (espelho em Bank::loans) e `arrears` e' o juros/atraso
// vencido (espelho em Bank::arrears). Estados ACTIVE/DELINQUENT nesta leva;
// REPOSSESSED fica reservado para o calote/REO da etapa 3.
enum HousingLoanState : int {
	HOUSING_LOAN_ACTIVE = 0,
	HOUSING_LOAN_DELINQUENT = 1,
	HOUSING_LOAN_REPOSSESSED = 2,
};

// Motivos de recusa da concessao hipotecaria (contados por motivo no estado
// persistido): rating/entrada/limite/banco/cooldown/estoque.
enum HousingLoanRefusal : int {
	HOUSING_LOAN_REFUSAL_RATING = 0,
	HOUSING_LOAN_REFUSAL_DOWN_PAYMENT = 1,
	HOUSING_LOAN_REFUSAL_LIMIT = 2,
	HOUSING_LOAN_REFUSAL_BANK = 3,
	HOUSING_LOAN_REFUSAL_COOLDOWN = 4,
	HOUSING_LOAN_REFUSAL_STOCK = 5,
	HOUSING_LOAN_REFUSAL_COUNT = 6,
};

struct CityHousingLoan {
	std::string id;
	std::string bank_id;
	int stratum = 0;
	int tier = 0;
	int density = 0;
	double units = 0.0;
	Money principal = Money{};
	Money arrears = Money{};
	double rate = 0.0;
	int term_days = 0;
	int days_overdue = 0;
	int state = HOUSING_LOAN_ACTIVE;
	// B5b (doc 3.1): numerador pendente de juro diario (< 1 tick) no mesmo
	// carry dos claims; nao e' dinheiro e vai ao save como INT.
	std::int64_t interest_carry = 0;
};

// Solo urbano de uma cidade (dado real do urban_land.json).
struct CityLand {
	// Área construída (km²) por zona. Soma = built_up_km2 da fonte.
	double area_km2[ZONE_COUNT] = {};
	// Gabarito máximo permitido em cada zona (height_class da fonte). No W0 a
	// mesma densidade vale para as três zonas; W1 pode diferenciar por zona.
	Density max_density[ZONE_COUNT] = {DENSITY_LOW, DENSITY_LOW, DENSITY_LOW};
	// Reserva expansível (km²), limitada pela geografia na fonte.
	double reserve_km2 = 0.0;
	// Preço do terreno por zona (XGS/m²). A fonte não publica preço de terra
	// por cidade: começa em 0 (ausência explícita) e o W1 o move com ocupação
	// e renda local.
	double land_price[ZONE_COUNT] = {};
	// População que a infraestrutura atual atende. No W0 = população de
	// simulação da cidade; expansão/adensamento do W2 alteram.
	double infra_capacity = 0.0;
	// Área informal (km²), derivada das unidades informais da fonte (W3 pode
	// urbanizar/regularizar e reduzi-la).
	double informal_km2 = 0.0;
	// §19 (W1 / Q-015-C) — fração do ENVELOPE construtivo (área × FAR ÷ m²)
	// efetivamente construída nesta cidade. O FAR de sim_constants.h é o
	// limite do lote; na escala da cidade só parte dele está construída
	// (ruas, pátios, construção antiga). Preenchido no loader para a MORADIA
	// de modo que a ocupação formal do dia 0 nasça no alvo da faixa de
	// população urbana (kUrbanBandOccupancy); COM/IND ficam em 1,0.
	// 1,0 = sem calibração (save antigo, cenário sintético): comportamento
	// anterior preservado.
	double zone_fill[ZONE_COUNT] = {1.0, 1.0, 1.0};
	// §19 (W1) — demanda de zona não atendida: quantas decisões (abrir negócio
	// de serviço, instalar fábrica) foram barradas por falta de espaço desde o
	// último fechamento de mês. É o sinal que a prefeitura (W2) lê para decidir
	// expandir/adensar; decai à metade por mês (demanda velha não manda).
	double zone_demand[ZONE_COUNT] = {};

	// ------------------------------------------------------------------
	// §19 (integração) — custo crescente do solo (spec, seção "Custo
	// crescente"). Guardam o tamanho da cidade no CARREGAMENTO: o custo de
	// cada km² novo sobe com o raio atual ÷ raio inicial (redes mais longas
	// até o centro) e com a fração da reserva já consumida (o que sobra é o
	// terreno pior — encosta, várzea). Preenchidos no loader e no save; 0 =
	// cidade sem dado (os fatores ficam em 1, sem inventar aumento).
	// ------------------------------------------------------------------
	double initial_area_km2 = 0.0;
	double initial_reserve_km2 = 0.0;
};

// Estoque de moradia de uma cidade, agregado por densidade × padrão.
struct CityHousing {
	// Unidades por densidade e padrão (soma por padrão = housing_stock_by_tier).
	double units[DENSITY_COUNT][TIER_COUNT] = {};
	// Condição média do estoque (0..1). 1,0 = recém-construído; a depreciação
	// anual do W3 reduz.
	double condition = 1.0;
	// Fração do estoque por tipo de dono (soma 1). Household = casa própria da
	// fonte; o restante é atribuído a empresas até W2/W3 criarem moradia social.
	double owner_share[OWNER_COUNT] = {};
	// Posse por estrato: {própria, alugada, informal}; soma 1 por estrato.
	double tenure[TIER_COUNT][TENURE_COUNT] = {};
	// Aluguel mensal por unidade (XGS/unidade/mês) e valor de venda (XGS), por
	// padrão. Fonte em USD/m² × m² da unidade; 0 = sem dado (não se inventa).
	double rent[TIER_COUNT] = {};
	double price[TIER_COUNT] = {};
	// Unidades vazias por padrão. No W0 = 0 (estoque = domicílios da fonte);
	// o mercado do W3 passa a medir vacância.
	double vacancy[TIER_COUNT] = {};
	// Unidades informais (subconjunto do estoque, pela tenure informal).
	double informal_units = 0.0;

	// ------------------------------------------------------------------
	// R7.3 (save v50, aditivo) - VENDA A VISTA FIRM -> HOUSEHOLD e posse por
	// unidade/tier (docs/economy/housing_r7.md secao 4.3). `owner_units[tier]
	// [owner]` guarda as unidades de cada tier por dono (o `owner_share` acima
	// continua sendo a fracao global do estoque, recomputada em unidades a
	// cada transacao). Ausente no load (v49 e anteriores) = default tudo FIRM
	// (sem estado R7.3); `dry_sales`/`dry_sale_refusals` sao contadores nao
	// monetarios e `dry_sale_value`/`rent_redirected` sao estatisticas `Money`
	// do manifesto `money_paths.json` (v2, storage ticks).
	// ------------------------------------------------------------------
	double owner_units[TIER_COUNT][OWNER_COUNT] = {};
	int dry_sales = 0;
	int dry_sale_refusals[HOUSING_SALE_REFUSAL_COUNT] = {};
	Money dry_sale_value = Money{};
	Money rent_redirected = Money{};

	// ------------------------------------------------------------------
	// R7.3 etapa 2 (docs/economy/housing_r7.md secao 5.1/5.2; save v50
	// aditivo): contratos do perfil hipotecario, concessoes por rating,
	// recusas por motivo e estatisticas Money dos fluxos (entrada, principal
	// criado como M1, juros/principal pagos, arrears formados). Persistidos
	// SO com `rework.housing_credit` ON; ausentes no load = default vazio/0.
	// ------------------------------------------------------------------
	std::vector<CityHousingLoan> housing_loans;
	int credit_grants_by_rating[5] = {};
	int credit_refusals[HOUSING_LOAN_REFUSAL_COUNT] = {};
	Money credit_down_payments = Money{};
	Money credit_principal_created = Money{};
	Money credit_interest_paid = Money{};
	Money credit_principal_paid = Money{};
	Money credit_arrears_added = Money{};
	// Ultimo dia em que o quintil comprou (a vista ou financiado): uma unica
	// unidade por comprador-por-mes (guarda contra segunda casa no mesmo
	// fechamento). -1 = nunca comprou.
	int last_purchase_day[5] = {-1, -1, -1, -1, -1};
	// Cap por nacao/dia: janela lazy do dia e contador desta cidade.
	int credit_day = -1;
	int credit_today = 0;
	// Dia em que o servico diario hipotecario ja rodou nesta cidade (guarda de
	// idempotencia entre phase_housing e bank::phase no mesmo dia).
	int service_day = -1;
	// ------------------------------------------------------------------
	// R7.3 etapa 3 (docs/economy/housing_r7.md secao 5.3; save v50 aditivo):
	// calote, retomada REO e revenda. `credit_default_day[s]` e' o dia do
	// ultimo calote do quintil (cooldown kMortgageDefaultCooldownDays, rating
	// travado em CCC); -1 = nunca. `credit_defaults`/`credit_repossessions`/
	// `credit_repossessed_units`/`reo_resales`/`reo_auctions` sao contadores
	// do status; `reo_rent_to_bank` e `reo_sale_proceeds` sao estatisticas
	// `Money` do manifesto money_paths.json (v2, storage ticks).
	// ------------------------------------------------------------------
	int credit_default_day[5] = {-1, -1, -1, -1, -1};
	int credit_defaults = 0;
	int credit_repossessions = 0;
	double credit_repossessed_units = 0.0;
	int reo_resales = 0;
	int reo_auctions = 0;
	Money reo_rent_to_bank = Money{};
	Money reo_sale_proceeds = Money{};

	// ------------------------------------------------------------------
	// §19 W3 — mercado de moradia (ver sim/housing.h para o modelo).
	// Bloco aditivo: save v13 grava estas chaves na entrada `housing`; save
	// anterior ao W3 carrega com os padrões (0 = mercado ainda não rodou, a
	// fase deriva a base do estoque no primeiro tick).
	// ------------------------------------------------------------------
	// Domicílios da cidade (base da demanda por padrão). A fonte define o
	// estoque como população ÷ tamanho do domicílio, então a fase o inicializa
	// com o estoque carregado — equilíbrio inicial explícito, sem inventar
	// tamanho de domicílio que a fonte já embutiu.
	double households = 0.0;
	// Domicílios por padrão (repartição do estoque da fonte, que É a
	// distribuição de renda) e população no carregamento — a demanda de cada
	// padrão escala com a população da cidade.
	double households_by_tier[TIER_COUNT] = {};
	double pop_anchor = 0.0;
	// O nível de aluguel da fonte (USD/m²) é reancorado UMA vez na renda
	// medida do núcleo; depois disso o mercado manda. `rent_cap_ratio` guarda o
	// gradiente de aluguel por padrão da fonte (médio/alto ÷ popular), usado
	// como teto de ônus de cada padrão.
	bool rent_anchored = false;
	double rent_cap_ratio[TIER_COUNT] = {1.0, 1.0, 1.0};
	// Sinal 0..1 de aperto habitacional (falta popular + ônus de aluguel acima
	// do teto). Insumo do W4 (migração) e da UI.
	double housing_stress = 0.0;
	// Dias consecutivos em aperto popular (a favela é o último caso).
	int stress_days = 0;
	// Aluguel efetivamente pago no dia (XGS) e acumulados do mês por dono.
	double rent_paid_today = 0.0;
	double rent_paid_month = 0.0;
	double rent_households_month = 0.0;
	double rent_firms_month = 0.0;
	double rent_government_month = 0.0;
	// Ônus do aluguel no mês (aluguel pago ÷ renda disponível do período).
	double rent_burden = 0.0;
	// R7.3 (QA R7.3 bloqueio 2): base de renda dos inquilinos acumulada no mês
	// corrente (XGS), na MESMA base do teto diário de `daily_rent_obligation`
	// (`income_per_household_month * tenant_units / 30` por dia). Com
	// `housing_credit` ON o ônus do fechamento usa esta soma; a medição antiga
	// usava só a renda do dia do fechamento e estourava o teto 0.40 quando a
	// renda caía dentro do mês. OFF mantém a medição legada bit a bit.
	double rent_income_month = 0.0;
	// Unidades entregues no mês corrente (auditoria/teste).
	double units_built_month = 0.0;
	// Dia do último fechamento mensal processado (ajuste de aluguel/obras).
	int month_marker = 0;
	// ------------------------------------------------------------------
	// R7.4 (docs/economy/housing_r7.md secao 6): contadores de RUNTIME da
	// construcao recalibrada, SO incrementados com `rework.housing_supply` ON
	// e NUNCA persistidos no save (save v50 inalterado; OFF bit a bit). O
	// `--housing-check` do gate agrega estes contadores para evidenciar cada
	// regra. Indice de gatilho: 0 = deficit, 1 = reposicao da depreciacao.
	// ------------------------------------------------------------------
	int supply_dev_projects[TIER_COUNT][2] = {};
	double supply_dev_units[TIER_COUNT][2] = {};
	int supply_popular_dev_projects = 0;
	double supply_popular_dev_units = 0.0;
	int supply_social_opened = 0;
	double supply_social_units = 0.0;
	// R7.4 (QA R7.4 bloqueio 1): diagnostico MID/ALTO por tier. `seen` marca a
	// cidade que viu shortage > 0 em algum fechamento mensal; `events` conta os
	// fechamentos; `blocked_*` explica por que uma obra desejada nao abriu
	// (`price` = preco derivado abaixo de custo*(1+margem), `cash` = caixa
	// insuficiente para 1 unidade, `slot` = kHousingMaxProjects cheio, `cost` =
	// custo unitario indefinido, `start` = start_project recusou). Runtime, nao
	// persistido (save v50 inalterado; OFF inerte).
	bool supply_tier_shortage_seen[TIER_COUNT] = {};
	int supply_tier_shortage_events[TIER_COUNT] = {};
	int supply_tier_blocked_price[TIER_COUNT] = {};
	int supply_tier_blocked_cash[TIER_COUNT] = {};
	int supply_tier_blocked_slot[TIER_COUNT] = {};
	int supply_tier_blocked_cost[TIER_COUNT] = {};
	int supply_tier_blocked_start[TIER_COUNT] = {};
	// Diagnostico da regra POPULAR pelo incorporador (secao 6.2.2): eventos de
	// fechamento com poor_shortage > 0,05 e o motivo de bloqueio, quando houve.
	int supply_poor_above_events = 0;
	int supply_popular_blocked_self_social = 0;
	int supply_popular_blocked_slot = 0;
	int supply_popular_blocked_price = 0;
	int supply_popular_blocked_units = 0;
};

// R7.0 (docs/economy/housing_r7.md secao 4.1): metricas DERIVADAS de moradia
// por cidade (leitura pura, nunca persistidas). `valid=false` = cidade sem
// dado urbano (sem CityHousing com estoque); o status publica ausencia/null.
struct HousingMetrics {
	bool valid = false;
	double deficit_units = 0.0;
	double deficit_by_tier[TIER_COUNT] = {};
	// R7.4 (QA R7.4 bloqueio 1): falta POR TIER antes da filtragem
	// (transbordo MID/ALTO -> POPULAR). `deficit_by_tier` acima e' a demanda
	// filtrada (sempre 0 em MID/ALTO por construcao); este campo preserva o
	// shortage bruto que gerou o transbordo. Leitura pura, nao persistido.
	double raw_deficit_by_tier[TIER_COUNT] = {};
	double deficit_pct = 0.0;
	bool shelter_unmet_available = false;
	double shelter_unmet_people = 0.0;
	double shelter_shortfall_units = 0.0;
	double price_to_income[TIER_COUNT] = {};
	double tier_stock[TIER_COUNT] = {};
	double construction_used = 0.0;
	double construction_capacity = 0.0;
	double construction_share = 0.0;
	double households = 0.0;
	double stock_units = 0.0;
	double housing_stress = 0.0;
	double informal_units = 0.0;
};

// §19 (W2) — obra urbana pedida pela prefeitura. O W2 DECIDE, financia
// (reserva o caixa do projeto) e acompanha o prazo; a execução física por
// materiais do §15 e a conclusão de solo são do W1 (sim/urban_land.cpp) e a
// construção de moradia é do W3 (sim/housing.cpp). Ver o ponto de integração em
// `city_gov.h` (`start_expansion`/`start_densify`/`start_social_housing`).
enum UrbanProjectKind : int {
	URBAN_PROJECT_EXPAND = 0,          // abrir `area_km2` de reserva numa zona
	URBAN_PROJECT_DENSIFY = 1,         // subir o gabarito de uma zona
	URBAN_PROJECT_SOCIAL_HOUSING = 2,  // unidades populares do governo
	URBAN_PROJECT_COUNT = 3,
};

// Slots de obra simultânea por cidade (uma expansão e uma moradia social).
constexpr int kCityGovMaxProjects = 2;

struct CityGovProject {
	UrbanProjectKind kind = URBAN_PROJECT_EXPAND;
	int zone = ZONE_RES;
	// Expansão: km² abertos. Moradia social: unidades populares entregues.
	double area_km2 = 0.0;
	double units = 0.0;
	// Orçamento da obra (XGS): `reserved` é o que ainda não foi pago e entra no
	// dinheiro do mundo (como o fundo das obras do §15).
	// D-141 (QA c): o fundo é dinheiro CONSERVADO (`city_gov::money_total`), por
	// isso agora é `Money` e sai pelo save pela porta única, em ticks - antes
	// era `double` gravado FLOAT enquanto o manifesto o declarava `cash`.
	double cost = 0.0;
	Money reserved = Money{};
	int days_left = 0;
	int created_day = 0;
};

// Prefeitura de uma cidade. Receita = IPTU + taxas locais + repasse nacional;
// despesa = manutenção, infraestrutura/expansão e moradia social. O W0 define
// os parâmetros; o fluxo mensal e as obras são do W2 (sim/city_gov.cpp).
struct CityGov {
	// D-139 (leva 2): caixa da prefeitura em `Money` (ticks). O gasto
	// quantiza UMA vez (floor) e a contraparte credita o EFETIVO.
	Money cash = Money{};
	// Taxa anual do IPTU sobre o valor do estoque (fração) e taxa local sobre
	// o faturamento de serviços da cidade (fração). Repasse como fração da
	// receita municipal alvo — sai do tesouro nacional.
	double iptu_rate = 0.0;
	double fee_rate = 0.0;
	double transfer_share = 0.0;
	// Acumulado do mês corrente por rubrica (zerado no fechamento do mês).
	double month_revenue_iptu = 0.0;
	double month_revenue_fees = 0.0;
	double month_revenue_transfer = 0.0;
	double month_expense_maintenance = 0.0;
	double month_expense_infrastructure = 0.0;
	double month_expense_social_housing = 0.0;
	// §19 (W2) — calibração e obras. `revenue_pct_gdp` é a receita subnacional
	// da fonte (municipal_finance.json, `subnational_revenue_pct_gdp`, fração do
	// PIB) que define o alvo da receita municipal do mês; 0 = sem dado (não se
	// inventa nível de receita: repasse e manutenção ficam em zero).
	double revenue_pct_gdp = 0.0;
	double target_revenue_month = 0.0;
	// Parte do repasse que ESTA cidade pagou do tesouro nacional (para o teste
	// conferir que repasse recebido = repasse pago dentro da nação).
	double month_transfer_paid = 0.0;
	// A6: dia do último fechamento mensal DESTA cidade. O escalonamento roda a
	// prefeitura no dia `(dia - índice) % 30 == 0`; o marcador mede a janela
	// real (a primeira é curta: a cidade começa no dia `índice`) para
	// IPTU/taxas/manutenção/repasse serem proporcionais, e não um mês cheio
	// cobrado sobre poucos dias de PIB.
	int month_marker = 0;
	CityGovProject projects[kCityGovMaxProjects] = {};
	int project_count = 0;
};

} // namespace ogs
