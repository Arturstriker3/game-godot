#pragma once
#include <cstddef>
#include <string>
#include <vector>
// §19 (W3) — MERCADO DE MORADIA. C++ puro (só STL), nada de godot_cpp.
//
// A lógica roda UMA vez por tick em `sim/housing.cpp` (SimCore::phase_housing),
// logo DEPOIS da renda/consumo da POP (fase 5) e ANTES dos serviços/comércio:
// o aluguel é cobrado da RENDA do dia, depois da comida e ANTES do consumo de
// life/luxury — a fase de renda reserva `daily_rent_obligation` no orçamento
// discricionário e `phase_housing` executa a transferência. Nada é criado nem
// destruído: todo fluxo é transferência entre contas que já existem (POP,
// firmas, prefeitura, setor de serviços).
//
// Modelo (agregado por cidade, sem agente por prédio):
//  - demanda por padrão = domicílios do estrato (classe de consumo da POP);
//    a base `households` vem do estoque da fonte (que É população ÷ tamanho do
//    domicílio — housing_city.json), então o mundo nasce em equilíbrio;
//  - oferta = unidades do padrão (depreciação anual remove a mesma fração);
//    excesso de demanda num padrão TRANSBORDA para o padrão abaixo (filtragem);
//  - aluguel mensal se move no máximo ±2%/mês pelo desequilíbrio, ancorado na
//    renda do estrato (teto de ônus de aluguel);
//  - preço do imóvel = aluguel × 12 ÷ cap rate (§19.6, 0,05/ano);
//  - construção (§15, tipo "moradia"): incorporadora constrói MID/HIGH quando
//    o preço cobre o custo com margem E há falta; a POP autoconsntrói LOW
//    POPULAR/MEDIO com a poupança acima da reserva de comida. A obra entra na
//    FILA ÚNICA da cidade (`ws.construction_projects`, kind
//    CONSTRUCTION_HOUSING) e avança no tick do §15: materiais do mercado
//    local, mão de obra do setor de construção e entrega das unidades ao fim
//    do prazo. O capital é reservado pelo próprio dono na abertura (a parcela
//    de TERRA é creditada à prefeitura);
//  - favela SÓ no último caso: falta popular prolongada, nenhuma vaga em
//    padrão algum e aluguel popular acima do ônus suportável.
//
// `housing_stress` (0..1) é o sinal publicado por cidade para o W4 (migração)
// e para a UI: falta de unidade no padrão popular + ônus de aluguel acima do
// teto. Não há campo "stress" em outro lugar do núcleo.

namespace ogs {

struct WorldState;
struct ConstructionProject;
struct CityHousing;
struct HousingMetrics;
struct Pop;
class SimCore;

// Dono da obra de moradia — vai em `ConstructionProject::housing_owner`
// (a obra mora na fila única §15, kind CONSTRUCTION_HOUSING). O máximo de
// obras de moradia SIMULTÂNEAS por cidade na fila é kHousingMaxProjects.
enum HousingProjectState : int {
	HOUSING_PROJECT_IDLE = 0,
	HOUSING_PROJECT_PRIVATE = 1,     // incorporadora (capital privado)
	HOUSING_PROJECT_SELF = 2,        // autoconsntrução da POP (poupança)
	HOUSING_PROJECT_GOVERNMENT = 3,  // moradia social (caixa da prefeitura, W2)
};

constexpr int kHousingMaxProjects = 4;

namespace housing {

// R7.1 (docs/economy/housing_r7.md secao 3): rating de credito deterministico
// do tomador (cidade, quintil). Tudo leitura em double, sem RNG e sem mutar o
// estado; a classe e' contrato do spec (A, BBB, BB, B, CCC).
struct CreditRating {
	bool valid = false;
	int stratum = 0;
	std::string rating;
	double score = 0.0;
	double rank_s = 0.0;
	double inc = 0.0;
	double formal = 0.0;
	double history = 0.5;
	std::string history_source = "none";
	double cushion = 0.0;
};

// Classe declarada de uma pontuacao 0..100: A >= 80, BBB >= 65, BB >= 50,
// B >= 35, CCC < 35.
const char* credit_rating_class(double score);

// R7.1: funcao PURA do estado do dia para (cidade, quintil s). `valid=false`
// quando falta dado honesto (cidade/quintil sem dado urbano, sem strata_ready,
// populacao do quintil nao positiva ou sem domicilios). O colchao quando
// Maslow ON usa `core.full_basket_daily_pc` (a mesma cesta do R5-D7); OFF usa
// 6 x reserva de comida de 30 d. `history_source` e' "none" enquanto o campo
// persistido estiver no neutro 0.5 ("sem historico"), senao "rent".
CreditRating credit_rating(const WorldState& ws, const SimCore& core,
	std::size_t city_index, int stratum);

// R7.1: linhas de status por cidade/quintil. Vazio quando a flag
// `rework.housing_rating` esta OFF (ausencia de chaves no status, nao zero);
// com a flag ON devolve os quintis validos (vazio se nao houver dado).
std::vector<CreditRating> credit_ratings(const WorldState& ws,
	const SimCore& core, std::size_t city_index);

// R7.2 (docs/economy/housing_r7.md secao 4.2): cap rate efetivo por deficit
// (piso kHousingCapRateFloor) e preco da unidade com teto preco/renda
// (kHousingPriceIncomeMax x renda anual do domicilio). Ambos leitura pura.
// `market_unit_price` aplica a formula EXATA
// min(rent*12/cap_rate_eff, kHousingPriceIncomeMax * renda_anual): com renda
// anual 0 o teto vale e o preco resultante e' 0 (nunca o valor sem teto).
double effective_cap_rate(double deficit_pct);
double market_unit_price(double rent_month, double cap_rate_effective,
	double income_year);

// R7.2: status do mercado minimo por cidade. Vazio/invalido quando a flag
// `rework.housing_market` esta OFF (ausencia de chaves no status) ou quando a
// cidade nao tem dado urbano (estoque zero). `cap_rate_effective` e o cap
// rate efetivo do deficit corrente; `price_to_income` e' price[tier] / renda
// anual do domicilio, nos mesmos tiers de CityHousing.
struct HousingMarketMetrics {
	bool valid = false;
	double deficit_pct = 0.0;
	double cap_rate_effective = 0.0;
	// R7.2 (correcao pos-sonda): preco DERIVADO diario (funcao pura do aluguel,
	// deficit e renda correntes; nao e' estado persistido) e a razao
	// price/renda anual por tier.
	double price[3] = {};
	double price_to_income[3] = {};  // TIER_COUNT (housing.h nao inclui urban_types.h)
};
HousingMarketMetrics market_metrics(const WorldState& ws,
	std::size_t city_index);

// R7.2: agregacao declarada de `market_metrics` para regiao/nacao (mesma
// convencao do agregado R7.0 `aggregate_metrics`): `deficit_pct` = soma dos
// deficit_units / max(1, soma dos households) clampado 0..1;
// `cap_rate_effective` = effective_cap_rate(deficit_pct agregado);
// `price_to_income[tier]` e `price[tier]` = media ponderada pelo estoque do
// tier (a mesma massa do `housing_price_to_income` agregado). Lista sem
// cidade valida (ou flag OFF/estoque zero) devolve invalid = ausencia.
HousingMarketMetrics aggregate_market_metrics(const WorldState& ws,
	const std::vector<std::size_t>& city_indices);

// Custo de UMA unidade (igual ao de antes): anos de aluguel + land_price × m².
// `city_index` sem dado urbano devolve 0 (ausência explícita).
double build_cost_unit(const WorldState& ws, std::size_t city_index,
	int density, int tier);

// Moradia na fila única: valida caixa do dono, cobra o `total_cost` do dono,
// monta o ConstructionProject kind HOUSING e chama
// core.add_construction_project (que credita a terra à prefeitura e
// reserva o resto). `owner_state` = HOUSING_PROJECT_PRIVATE (caixa das firmas)
// | SELF (poupança da POP) | GOVERNMENT (caixa da prefeitura). false + nada
// pago quando não cabe.
bool start_project(WorldState& ws, SimCore& core, std::size_t city_index,
	int owner_state, int density, int tier, double units);

// Aluguel que os inquilinos devem pagar HOJE (XGS/dia): fatura mensal ÷ 30,
// limitada pelo teto de ônus (kHousingRentBurdenCap) da renda dos
// inquilinos. É a MESMA conta que phase_housing usa para pagar; a fase de
// renda (consumption.cpp) a desconta do orçamento discricionário do dia, para
// o aluguel sair da RENDA depois da comida e ANTES de life/luxury (Q-015/B2).
// Nunca maior que a fatura nem que o teto de ônus; 0 sem dado urbano.
double daily_rent_obligation(const WorldState& ws, std::size_t city_index);

// Nº de obras de moradia em andamento nesta cidade (nunca maior que
// kHousingMaxProjects).
int project_count(const WorldState& ws, std::size_t city_index);

// Moradia social em andamento nesta cidade? (a prefeitura financia uma por vez)
bool has_social_project(const WorldState& ws, std::size_t city_index);

// Obra de moradia da PREFEITURA (moradia social popular). As unidades são
// reduzidas ao que o caixa paga (mínimo 1); dono GOVERNMENT e posse indo para
// OWNER_GOVERNMENT na entrega.
bool start_social_housing(WorldState& ws, SimCore& core, std::size_t city_index,
	double units);

// Conclusão (chamada por construction.cpp): soma as unidades (densidade×padrão)
// e a fração de POSSE do dono do projeto; tenure novo como aluguel só no caso
// GOVERNMENT (comportamento atual do W3).
void apply_completed_project(WorldState& ws,
	const ConstructionProject& project);

// R7.4 (QA R7.4 bloqueio 3): regra UNICA de validacao da flag
// `rework.housing_supply` (exige `housing_market` E `housing_credit`). O
// loader (edge) e os testes C++ usam esta funcao; `config_error` recebe o
// motivo quando a flag e' recusada (string vazia quando nao ha erro).
bool resolve_supply_flag(bool requested, bool market, bool credit,
	std::string* config_error);

// R7.0: metricas derivadas de deficit/abrigo/preco-renda/participacao da
// construcao (docs/economy/housing_r7.md secao 4.1). Funcao PURA: le o
// WorldState e nao muta nada; nao roda no tick nem altera save/trajetoria.
// Cidade sem dado urbano (indice fora de `ws.housing` ou estoque zero) devolve
// `valid=false` (ausencia explicita no status).
HousingMetrics metrics(const WorldState& ws, std::size_t city_index);

// R7.3 (docs/economy/housing_r7.md secao 4.3): colchao de poupanca do
// tomador (cidade, quintil) em XGS — 6 meses da cesta completa da familia
// quando Maslow ON (a mesma formula do R5-D7 usada no rating) ou 6 x reserva
// de comida de 30 d; 0 sem dado honesto. Leitura pura.
double household_cushion_target(const WorldState& ws, const SimCore& core,
	std::size_t city_index, int stratum);

// R7.3 (save v50): garante `owner_units` semeado de `house.units` quando o
// vetor aditivo ainda esta vazio (fixture/save antigo = tudo FIRM).
void ensure_owner_units(CityHousing& house);

// R7.3 (secao 4.3): transfere `units` de FIRM para HOUSEHOLD no tier alvo
// (owner_units, owner_share global recomputado em unidades, `house.tenure` e
// `pop.stratum_tenure` cedendo RENT -> OWN). Usado pela venda a vista e pela
// origem hipotecaria — a mesma posse nos dois caminhos.
void apply_sale_transfer(WorldState& ws, std::size_t city_index, int stratum,
	int tier, double units);

// R7.3 etapa 3 (secao 5.3): retomada da garantia hipotecaria. As unidades
// saem de HOUSEHOLD para FIRM (posse do banco no estoque, que segue FIRM) e o
// `owner_share` e' recomputado em unidades; a posse do quintil e do tier cede
// OWN -> RENT (inverso de `apply_sale_transfer`). Devolve as unidades
// efetivamente transferidas (limitadas ao que HOUSEHOLD tinha no tier).
double apply_repossession_transfer(WorldState& ws, std::size_t city_index,
	int stratum, int tier, double units);

// R7.3 etapa 1: venda a vista FIRM -> HOUSEHOLD no fechamento mensal da
// cidade (docs/economy/housing_r7.md secao 4.3). SO roda com
// `rework.housing_credit` ON (e exige market+rating configurados no load):
// quintil com posse ALUGADA, unidade FIRM no tier alvo (mapa declarado
// kHousingTierOfQuintil) e poupanca cobrindo price[tier] da secao 4.2 SEM
// tocar o colchao paga de `stratum_savings` ao pool de firmas da cidade pelo
// MESMO `Money` (soma-zero em ticks). Atualiza owner_units/owner_share/tenure
// e os contadores persistidos. Devolve o numero de unidades vendidas.
int cash_sales_month(WorldState& ws, SimCore& core, std::size_t city_index);

// R7.1/R7.3: atualiza o historico de credito dos quintis (EMA H=90) a partir
// do aluguel pago (`stratum_rent_paid`) contra a obrigacao reservada
// (`stratum_rent_bill`) e da parcela da hipoteca paga (`stratum_mortgage_paid`)
// contra a devida (`stratum_mortgage_bill`). So atualiza quintil com obrigacao
// no dia; cosmetico (nao cria nem move Money). `phase_housing` chama SO com
// `rework.housing_rating` ON; OFF mantem o campo no default 0.5.
void update_credit_history(Pop& pop);

// Agrega metricas validas por nacao/regiao (somas de fluxo/estoque e medias
// ponderadas declaradas: preco/renda por estoque do tier; estresse por
// domicilios; participacao da construcao por capacidade).
HousingMetrics aggregate_metrics(const std::vector<HousingMetrics>& list);

} // namespace housing

} // namespace ogs
