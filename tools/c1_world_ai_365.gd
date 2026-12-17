extends SceneTree

const TmpPaths := preload("res://tools/tmp_paths.gd")

## C1 — mundo real com IA por N dias, com a contabilidade por balanço ligada.
##
##   godot --headless --path . --script res://tools/c1_world_ai_365.gd -- \
##     [--days=365] [--out=docs/economy/perf/c1_world_ai_365.json] [--power=0]
##     [--refining=0] [--refining-diag=1] [--fuel-diag=1] [--oil-diag=1]
##     [--crisis=0] [--bootstrap=0] [--bootstrap-path=<arquivo.json>]
##
## `--crisis=0` é o braço "sem a sobrevivência em crise" do A/B da D-126 (só
## medição): o JSON é aplicado com `enabled=0`, então o mundo roda como antes
## da D-126. Não existe no jogo: separa o efeito da crise da medição.
##
## R5e-QA (DIAGNOSTICO, so laboratorio): `--edu-floor-off` roda a educacao ON
## com o piso salarial por nivel desligado (piso base/subsistencia continuam);
## `--edu-parametric-mix` roda a educacao ON com `education[3]` das celulas mas
## o `stratum_education_mix` parametrico do R5d. Nenhum dos dois existe no
## jogo; sem a flag o mundo/gate e' bit a bit o de hoje.
##
## `--power=0` é o braço "sem energia" do A/B (só medição): não aplica o dado
## de energia, então o mundo roda como antes da E2/E3. O controle versionado
## (`c6_gate_base.json`) é uma rodada antiga sem energia; esta flag reproduz o
## mesmo braço no código de hoje. `--refining=0` é o braço "sem refino" do A/B
## de falências da F0 (só medição): separa o que a semente de refino causa do
## que já existia. `--refining-diag=1` publica, no dia 1 e no fecho, capacidade,
## produção, vendas, estoque, preço, folha+opex e receita de cada
## `SEED-REFINERY-*` e a oferta de petróleo do cenário.
##
## Monta o mundo pelo caminho do AUTOLOAD (cidades + geografia real + infra B5
## inicial + camada urbana + B7 + agricultura sazonal + armazenagem G2 + IA do
## núcleo, `threads=1`) e mede o aceite da C1:
##   * INVARIANTE FINANCEIRO do dia (soma das posições = 0) e conservação de
##     caixa — 0 violações;
##   * falências e dias travados;
##   * drift do caixa: pico do ACUMULADO contra o dia 0 (`drift_cumulative`) e
##     máximo do |delta| diário contra o dia anterior (`drift_daily_max`);
##   * PORTÃO DE COMIDA do M2 (média de 30 d de consumido/necessidade por nação,
##     < 0,975 = fora) — a base da D-101 é 85/179;
##   * BALANÇO por nação (PL das famílias/firmas/governo, patrimônio B6,
##     estoque G2, salário atrasado e liquidez × solvência das plantas).
##
## Só medição: não move dinheiro nem muda regra. `--days` curto serve de fumaça.

const GeoScript := preload("res://core/economy/geography_service.gd")
const LandPropertyScript := preload("res://core/economy/land_property.gd")
const AgriScript := preload("res://core/economy/agriculture_service.gd")
const StorageScript := preload("res://core/economy/storage_service.gd")
const PowerScript := preload("res://core/economy/power_service.gd")
const RefiningScript := preload("res://core/economy/refining_service.gd")
const RegionDataScript := preload("res://core/economy/region_data.gd")
const TrajectoryDigest := preload("res://tools/trajectory_digest.gd")

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
## ESCALA §17.13/B1: portos reais (só com --ports-day0=1 e day0_realistic).
const PORTS_2026_PATH := "res://data/definitions/economy/ports_2026.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
## ESCALA §17 (G1/G5): dado de produção por nação×categoria e split ICP do
## B_n. Só é lido com `rework.day0_goods` ON; inerte no OFF.
const GOODS_PRODUCTION_PATH := \
	"res://data/definitions/economy/goods_production_2026.json"
const GOODS_CONSUMPTION_SHARES_PATH := \
	"res://data/definitions/economy/goods_consumption_shares.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
## D-125: defaults de balanceamento da eficiência de produção (mesmo caminho
## do autoload; o espelho C++ é o fallback).
const EFFICIENCY_PATH := "res://data/definitions/production/efficiency.json"
## D-126: defaults de balanceamento da sobrevivência em crise (mesmo caminho do
## autoload; o espelho compilado em `sim/crisis.h` é o fallback).
const CRISIS_PATH := "res://data/definitions/economy/crisis.json"
## D-131: cérebro econômico da IA (fase A; preço esperado + previsão de caixa).
const AI_BRAIN_PATH := "res://data/definitions/economy/ai_brain.json"
## G2: semente industrial do dia 0 (participação real × âncora × seed_fraction).
const BOOTSTRAP_PATH := "res://data/definitions/economy/bootstrap_industry.json"
## R1a: flags do rework (caixa unico regional). Override por env/arg para A/B.
const REWORK_PATH := "res://data/definitions/economy/rework.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const CURRENCIES_PATH := "res://data/definitions/economy/currencies.json"
const FX_REGIMES_PATH := "res://data/definitions/economy/fx_regimes_2026.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const AGE_STRUCTURE_PATH := "res://data/definitions/population/age_structure_2026.json"
## R5a: estrutura de 8 faixas (mesma fonte/ano do arquivo de 5). So' e' lida
## com `rework.people.cohorts`; sem ela todo pool fica `cohorts_ready = false`.
const AGE_STRUCTURE_8_PATH := "res://data/definitions/population/age_structure_8bands_2026.json"
## R5c: mortalidade por faixa da WPP (D6). Definição estática; o núcleo só a lê
## com `people.tfr` ON. Ausente = duplicação declarada.
const MORTALITY_BY_AGE_PATH := "res://data/definitions/population/mortality_by_age_2026.json"
## R5e: escolaridade por faixa do Barro-Lee 2010 (D1).
const EDUCATION_ATTAINMENT_PATH := "res://data/definitions/population/education_attainment.json"
## R5f: trajetoria de urbanizacao da WUP (D2). Definicao estatica; so' e'
## lida com `people.migration`.
const URBAN_TRAJECTORY_PATH := "res://data/definitions/population/urban_trajectory_wup.json"
const INFORMALITY_PATH := "res://data/definitions/economy/informality.json"
## R5g: grupo de renda por nacao (World Bank CLASS, D3) usado como default de
## informalidade quando a nacao nao tem dado ILOSTAT.
const LABOR_MARKET_PATH := "res://data/definitions/economy/labor_market_2026.json"
const HEALTH_ACCESS_PATH := "res://data/definitions/population/health_access.json"
## R6b: participacao de servicos no consumo por nacao (ICP 2021, share_total).
## So' e' lida com --services-demand=1; sem o arquivo a nacao cai no fallback
## do grupo (guarda anti-silencio imprime o erro quando a flag esta ON).
const SERVICE_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/service_consumption_shares.json"
const FOOD_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/food_consumption_shares.json"
## ESCALA leva 4 (D-ESC-11/12): emprego setorial ILO 2026 e w_s convergido.
## So' sao LIDOS com `day0_realistic` ON; a carga e' inerte no OFF.
const SECTOR_EMPLOYMENT_2026_PATH := "res://data/definitions/economy/sector_employment_2026.json"
const SERVICE_WAGE_SEED_PATH := "res://data/definitions/economy/service_wage_seed_2026.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"
# C4 (D-110): bancos com dono (nomes fictícios/genéricos; presença do estrangeiro).
const BANKS_PATH := "res://data/definitions/economy/banks.json"
# R2a: dado do seed por nacao (steady_loans medido + referencia real).
const BANK_SEED_PATH := "res://data/definitions/economy/bank_seed.json"

const GATE := 0.975
const WINDOW := 30
# R6a Leva 3 — banda re-derivada do portão de comida. O limiar físico é o
# mesmo (0,975 = no máximo 2,5% da necessidade mensal não atendida); a janela
# começa no dia 2 porque o dia 1 não tem compra de mercado em nenhum run (14
# nações fecham o dia 1 em razão 0; no 10 d isso vale 10% da média). A banda
# antiga (dias 1..N) fica em `--food-gate=legacy` para comparabilidade.
# Diagnóstico completo: G:/opengs_tmp/r6/r6a_gate_diag.md.
const GATE_V2_MIN_DAY := 2
# E2/E3/E5 (D-117) — diagnóstico fino: a lista de edifícios é fotografada a
# cada N dias e sempre no dia em que o contador de falências muda, para nomear
# a firma que fechou (o núcleo apaga o edifício no tick, então só um retrato
# anterior permite o registro por entidade).
const BANKRUPTCY_SNAPSHOT_DAYS := 5
# Calibração pré-C6 (D-113): a política monetária é amostrada ao longo do ano
# (trajetória MENSAL da mediana da taxa e da inflação), não só no fecho. Sem
# isso o colapso da taxa no 1º ano só aparecia como um número final.
const MONETARY_SAMPLE_DAYS := [7, 15, 30, 45, 60, 63, 90, 120, 150, 180, 210,
	240, 270, 300, 330, 365]
const SAMPLE_NATIONS: Array[String] = ["USA", "CHN", "IND", "BRA", "DEU", "NGA",
	"RUS", "IDN", "MEX", "ZAF"]
# E2/E3 (D-117): nações do diagnóstico fino de energia (QA t80) — sempre no
# bloco `energy_economy.sample`, além do topo/base por conta/PIB.
const ENERGY_SAMPLE_NATIONS: Array[String] = ["USA", "CHN", "IND", "BRA", "DEU",
	"GBR", "DNK", "BGD", "THA", "ITA", "FRA", "NGA", "JPN", "CAN", "MEX",
	"NLD", "BEL", "NOR", "SWE", "IRL", "LAO", "MYS"]

var _days := 365
## Honestidade do gate (R6): quando o invariante reverte o dia, `ws_.day` volta
## ao dia anterior e o laço repetiria a MESMA tentativa até o fim, copiando as
## séries do dia congelado. Aborta depois de N tentativas do mesmo dia
## (`--max-stall=N`, padrão 3; `OGS_C1_MAX_STALL` para o runner).
var _max_stall := 3
# Diagnostico (env/arg): grava o snapshot do FIM de um dia arbitrario para
# replay curto. Desligado por padrao (`_save_at_day < 0`): nenhum arquivo e
# escrito e o mundo roda bit a bit como hoje.
var _save_at_day := -1
var _save_path := ""
var _saved_day := false
var _property := false
# E2/E3 (D-119): braço "sem energia" do A/B, só medição (`--power=0`). Reproduz
# o mundo do controle (c6_gate_base) no código de hoje: sem o dado de energia
# aplicado não há parque, preço, racionamento nem ligação — o resto do mundo é
# o mesmo. Não existe no jogo; é parâmetro de linha de comando.
var _power_on := true
# F0/D-124: braco A/B SEM a semente de refino (`--refining=0`), so medicao.
# Nao existe no jogo: separa as falencias que o refino causa das que ja existem.
var _refining_on := true
# D-126: braço A/B SEM a sobrevivência em crise (`--crisis=0`), só medição.
# Não existe no jogo: separa o efeito da D-126 (demissão, crédito, hibernação,
# leilão) da medição do portão.
var _crisis_on := true
# D-131: braço A/B do cérebro econômico (`--ai-brain=1` / `OGS_C1_AI_BRAIN=1`).
# O JSON commitado vem com `enabled=true` (default do jogo desde a fase C); a
# flag `0` DESLIGA só nesta rodada de laboratório (o caminho off bit a bit).
var _ai_brain_on := false
var _ai_brain_set := false
# G2: braço A/B da semente industrial (`--bootstrap=0` / OGS_C1_BOOTSTRAP=0).
# Sem a flag vale o `enabled` do JSON (default do jogo = ligado).
var _bootstrap_on := true
var _bootstrap_set := false
# G3: braço A/B de um LOTE (`--bootstrap-path=` / OGS_C1_BOOTSTRAP_PATH):
# mede o mesmo código com outro catálogo de semente, sem tocar o dado do jogo.
var _bootstrap_path := BOOTSTRAP_PATH
# R1a: braco A/B do caixa unico regional (--regional-cash=0/1 / OGS_C1_REGIONAL_CASH).
# Sem override vale o enabled do rework.json (default do jogo = LIGADO desde o
# merge do R1, 27/11/2026; `--regional-cash=0` e o caminho legado bit a bit).
var _regional_cash_on := false
var _regional_cash_set := false
# R1a (medicao R1a-M1/M2): override do modo do sub-teto externo
# (`--external-subceiling=off|all|nonessential` / OGS_C1_EXTERNAL_SUBCEILING).
# Sem override vale o rework.json (default "off"). Só laboratório.
var _external_subceiling := ""
var _external_subceiling_set := false
# R1b: braço A/B do Tesouro Nacional + orçamento regional
# (`--national-treasury=0/1` / OGS_C1_NATIONAL_TREASURY). Sem override vale o
# enabled do rework.json (default do jogo = LIGADO desde o merge do R1).
var _national_treasury_on := false
var _national_treasury_set := false
# R1c: braço A/B das empresas operando 100% do caixa próprio
# (`--firms-own-cash=0/1` / OGS_C1_FIRMS_OWN_CASH). Sem override vale o
# enabled do rework.json (default do jogo = LIGADO desde o merge do R1).
var _firms_own_cash_on := false
var _firms_own_cash_set := false
# Leva P (etapa 1): combustivel da usina dentro do mercado + massa em t/MWh +
# folha no salario-dia (`--power-fuel=0/1` / OGS_C1_POWER_FUEL). Sem override
# vale o rework.json (default DESLIGADO: o mundo anterior bit a bit).
var _power_fuel_on := false
var _power_fuel_set := false
# Usinas privadas (rework.private_plants): dono nominal/escrituração e mix
# estatal. Depende de `power_fuel`; sem override vale o rework.json (OFF).
var _private_plants_on := false
var _private_plants_set := false
# T1 da energia por predio: medicao fisica do status (`--power-building=0/1` /
# OGS_C1_POWER_BUILDING). Sem override vale o rework.json (default DESLIGADO:
# OFF byte-identico; ON nao muda o tick, so' o status/by_building).
var _power_building_on := false
var _power_building_set := false
# T1 da energia por predio: fisico do dia 0 (depois do seed, antes do 1o tick)
# medido por `get_power_status().by_building`; -1 = flag OFF/ausente.
var _power_day0_physical := -1.0
# R2a (rework.banks): flags do bloco de bancos. Sem override vale o que o
# rework.json declara (default do jogo = DESLIGADO). So laboratorio:
# `--banks=0/1` (enabled), `--banks-capital=0/1`, `--banks-deposits=0/1`,
# `--banks-seed=0/1` (seed.enabled), `--bank-seed=<arquivo.json>` (dado do seed
# por nacao) e `--banks-diag` (captura d0/30/60/90, so leitura).
var _banks_on := false
var _banks_set := false
var _banks_capital_on := false
var _banks_capital_set := false
var _banks_deposits_on := false
var _banks_deposits_set := false
var _banks_resolution_on := false
var _banks_resolution_set := false
var _banks_seed_on := false
var _banks_seed_set := false
var _bank_seed_path := ""
var _banks_diag := false
# R2b1 (diagnostico, so leitura): `--group-probe=<id>` imprime a serie diaria
# de caixa, deposito, claims e divida de UM grupo (cash/deposit/claims). Nao
# altera o mundo; serve para achar o debito que cruza o caixa.
var _group_probe_id := ""
var _group_probe_rows: Array = []
# R2a: PIB diario medido por nacao (soma) e os retratos dos bancos.
var _banks_gdp: Dictionary = {}
var _banks_gdp_days := 0
var _banks_timeline: Array = []
# R1a (diagnostico): serie diaria das entradas que o portao de comida e o
# credito leem, para decompor o efeito do caixa unico. So medicao
# (--r1-diag / OGS_C1_R1_DIAG=1): nao altera o mundo.
var _r1_diag := false
# R3.0 (diagnostico): sonda do setor externo (`--r3-diag` / OGS_C1_R3_DIAG=1):
# fluxos do fantasma por sitio, comercio por nacao/produto, frete/tarifa e
# `transport_cash`. So leitura: com a flag desligada o mundo e bit-identico.
var _r3_diag := false
# §17.16 (diagnostico): consumo diario de fertilizante da lavoura
# (`--agri-diag`). Le `get_agriculture_status().fertilizer_today_t` e o
# `fertilizer_bootstrap_t` do seed. So leitura: com a flag desligada o JSON e'
# exatamente o de antes e o sha nao muda.
var _agri_diag := false
# R4a0 (diagnostico): instrumentacao do pilar de precos (`--r4-diag` /
# OGS_C1_R4_DIAG=1). Serie diaria dos indices (cesta corrente + cesta fixa do
# dia 30), chain_input/correlacao e a matriz cidade x produto no fecho. So
# leitura: com a flag desligada o JSON e' exatamente o de antes.
var _r4_diag := false
# R5.0 (diagnostico de pessoas): instrumentacao do status (unemployment_rate,
# life_expectancy, maslow_* vazios, cohorts sob demanda) e export por nacao/dia
# + por pool nos dias 0/10/90/365 (`--r5-diag` / OGS_C1_R5_DIAG=1). So leitura:
# com a flag desligada o JSON e' exatamente o de antes e o sha nao muda.
# §18.6 (PARTE 2): com `--r5-diag`, cada linha de `r5_diag.series[].nations[]`
# tambem leva as 7 series ausentes (comida, safra real, importacao, trabalho,
# servico, preco) + massa salarial/renda, por nacao/dia. Publicacao apenas:
# nao muda o tick nem o `trajectory_sha256`.
var _r5_diag := false
const R5_POOL_DAYS := [0, 10, 90, 365]
# R5a: braço A/B da estrutura de coortes (`--people-cohorts=0/1` /
# OGS_C1_PEOPLE_COHORTS). Sem override vale o rework.json (bloco `people`, OFF
# compilado nesta branch). Só laboratório: não é feature do jogador.
var _people_cohorts_on := false
var _people_cohorts_set := false
# R5b: braço A/B do consumo Maslow (`--people-maslow=0/1`) e as DUAS curvas
# declaradas (`--maslow-elasticity=e2,e3,e4` / `--maslow-income-exponent=g2,g3,g4`).
# Sem override vale o rework.json (arrays `null` = flag desligada no load).
var _people_maslow_on := false
var _people_maslow_set := false
# R5c: braço A/B da demografia TFR (`--people-tfr=0/1` /
# OGS_C1_PEOPLE_TFR). Exige coortes (N10); OFF mantém a demografia legada
# bit a bit. TFR = WPP puro (modificadores OFF).
var _people_tfr_on := false
var _people_tfr_set := false
# R5d: braco A/B do emprego persistente (`--people-employment=0/1` /
# OGS_C1_PEOPLE_EMPLOYMENT). Exige coortes (N10); OFF mantem o mercado de
# trabalho do R5c bit a bit.
var _people_employment_on := false
var _people_employment_set := false
# R5e: braco A/B da escolaridade real (`--people-education=0/1` /
# OGS_C1_PEOPLE_EDUCATION). Exige coortes (N10); o seed e' o D1
# (`--people-education-seed=barro_lee|none`, default barro_lee).
var _people_education_on := false
var _people_education_set := false
var _people_education_seed := "barro_lee"
var _people_education_seed_set := false
# R5f: braco A/B da migracao por trajetoria (`--people-migration=0/1` /
# OGS_C1_PEOPLE_MIGRATION). Exige coortes (N10); OFF mantem o mecanismo de
# gap de utilidade bit a bit.
var _people_migration_on := false
var _people_migration_set := false
# R5e-QA (DIAGNOSTICO, so laboratorio): com a educacao ON, separa as duas
# causas possiveis do delta de comida/falencias. `--edu-floor-off` mantem a
# escolaridade ON mas desliga o piso salarial por nivel (o piso base e o de
# subsistencia continuam); `--edu-parametric-mix` mantem `education[3]` das
# celulas mas deixa o `stratum_education_mix` parametrizado do R5d. Defaults
# false: sem a flag o mundo/gate e' bit a bit o de hoje.
var _edu_floor_off := false
var _edu_parametric_mix := false
# R5d (calibracao, so laboratorio): taxas MENSais do pendulo
# (`--people-match-rate=` / `--people-separation-rate=`; env
# OGS_C1_PEOPLE_MATCH_RATE/OGS_C1_PEOPLE_SEPARATION_RATE). Sem override vale
# `employment.h` (0,45 / 0,02). O load exige o PAR valido, entao os dois andam
# juntos; o artefato de calibracao registra o valor efetivo em
# `r5_diag.config.people_flags`.
var _people_match_rate := -1.0
var _people_separation_rate := -1.0
var _maslow_elasticity := PackedFloat64Array()
var _maslow_income_exponent := PackedFloat64Array()
# R5b: curvas PROVISÓRIAS DECLARADAS do laboratório — mesmos valores de
# `sim_constants.h` (kMaslowElasticity/kMaslowIncomeExponent), registrados em
# docs/economy/rework/R5.md §R5b. Usadas quando o braço A/B pede Maslow sem
# passar as curvas na linha de comando.
const MASLOW_ELASTICITY_DECLARED := [0.60, 0.30, 0.15]
const MASLOW_INCOME_EXPONENT_DECLARED := [0.0, 0.5, 1.0]
# R4a (rework.prices.floor_cost): braço A/B do piso = custo variável
# (`--prices-floor=0/1` / OGS_C1_PRICES_FLOOR). Sem override vale o
# rework.json — que NAO tem o bloco `prices` nesta branch, ou seja, OFF. Só
# laboratório: o flip do jogo é o R4c1.
var _prices_floor_on := false
var _prices_floor_set := false
# R4b-1 (rework.prices.arbitrage): braço A/B da arbitragem "comprar barato"
# (`--prices-arbitrage=0/1` / OGS_C1_PRICES_ARBITRAGE). Sem override vale o
# rework.json — que NÃO tem o bloco `prices` nesta branch, ou seja, OFF. Só
# laboratório: o flip do jogo é o R4c2.
var _prices_arbitrage_on := false
var _prices_arbitrage_set := false
# R4b-2: sub-parametro da perna de VENDA (`--prices-arb-sell=0/1` /
# OGS_C1_PRICES_ARB_SELL). Default do nucleo = true quando `arbitrage` liga;
# `=0` e' o braco OFF/controle que reproduz o ON do R4b-1 bit a bit.
var _prices_arb_sell_on := true
var _prices_arb_sell_set := false
# R6a (rework.basket_split): braço A/B da repartição corrigida da cesta
# alimentar (`--basket-split=0/1` / OGS_C1_BASKET_SPLIT). Sem override vale o
# rework.json (default ON desde o flip R6a); `=0` reproduz o caminho legado.
var _basket_split_on := false
var _basket_split_set := false
# R6b (rework.services_demand): braço A/B dos serviços por demanda
# (`--services-demand=0/1` / OGS_C1_SERVICES_DEMAND). Sem override vale o
# rework.json (default FALSE — flip proibido nesta leva).
var _services_demand_on := false
var _services_demand_set := false
# R6c (rework.informality_endogenous): braço A/B da informalidade endógena
# (`--informality-endogenous=0/1` / OGS_C1_INFORMALITY_ENDOGENOUS). Sem
# override vale o rework.json (default FALSE — flip proibido até R6d).
# `--informality-curve=slow|fast` só troca a curva DECLARADA para medir
# sensibilidade; não é calibração e não escolhe variante.
var _informality_endogenous_on := false
var _informality_endogenous_set := false
var _informality_curve := "central"
# R6d (rework.underemployment): braco A/B do subemprego D4
# (`--underemployment=0/1` / OGS_C1_UNDEREMPLOYMENT). Sem override vale o
# rework.json (default FALSE -- flip proibido nesta leva).
var _underemployment_on := false
var _underemployment_set := false
# FB b1 (rework.investment_endogenous): braco A/B do investimento endogeno em
# SERVICOS (`--investment-endogenous=0/1` / OGS_C1_INVESTMENT_ENDOGENOUS).
# Sem override vale o rework.json (default FALSE -- sem flip nesta leva).
var _investment_endogenous_on := false
var _investment_endogenous_set := false
# FB b2 (sub-chave `industry`): braco A/B do investimento INDUSTRIAL
# (`--investment-industry=0/1` / OGS_C1_INVESTMENT_INDUSTRY). Sem override
# vale o rework.json (default FALSE -- sem flip nesta leva).
var _investment_industry_on := false
var _investment_industry_set := false
# R7.2 (rework.housing_market): braco A/B do mercado de moradia
# (`--housing-market=0/1` / OGS_C1_HOUSING_MARKET; default do rework.json).
# `--housing-check=<arquivo>` grava a sonda read-only de status ao fim do run
# (chaves novas, price_to_income e housing_stress por cidade/nacao).
var _housing_market_on := false
var _housing_market_set := false
# R7.1 (rework.housing_rating): historico de credito do tomador
# (`--housing-rating=0/1` / OGS_C1_HOUSING_RATING; default do rework.json).
var _housing_rating_on := false
var _housing_rating_set := false
# R7.3 (rework.housing_credit): perfil hipotecario e venda a vista
# (`--housing-credit=0/1` / OGS_C1_HOUSING_CREDIT; default do rework.json).
var _housing_credit_on := false
var _housing_credit_set := false
# R7.4 (rework.housing_supply): construcao recalibrada, POPULAR pelo
# incorporador, social contraciclico e migracao com housing_stress
# (`--housing-supply=0/1` / OGS_C1_HOUSING_SUPPLY; exige market+credit ON).
var _housing_supply_on := false
var _housing_supply_set := false
# R8.0 (rework.fleet_diag): diagnostico SO LEITURA da frota real x derivada
# (`--fleet-diag=0/1` / OGS_C1_FLEET_DIAG; default do rework.json). Com ON o
# JSON da sonda ganha `fleet_diag` e `status_without_fleet_diag_sha256`.
var _fleet_diag_on := false
var _fleet_diag_set := false
# R8.1 (rework.fleet_entities): pool de frota por dono/modal/classe (migracao
# em sombra; ON so' publica o bloco aditivo no status e o bloco no save).
# `--fleet-entities=0/1` / OGS_C1_FLEET_ENTITIES; default do rework.json. Com
# ON o JSON da sonda ganha `fleet_entities` e `status_without_fleet_entities_sha256`.
var _fleet_entities_on := false
var _fleet_entities_set := false
# R8.2 etapa 1 (rework.fleet_freight): frete pago ao grupo dono do pool de
# frota (exige fleet_entities ON; sem ela a config e' recusada pelo loader).
# `--fleet-freight=0/1` / OGS_C1_FLEET_FREIGHT; default do rework.json. Com a
# flag pedida (ON ou OFF explicito) o JSON ganha o diagnostico somente leitura
# `fleet_freight_diag` (pago ao dono x legado na origem x total).
var _fleet_freight_on := false
var _fleet_freight_set := false
# R8.3 etapa 1 da instrucao (rework.fleet_acquisition): aquisicao a vista e
# baixa de veiculos pelo grupo dono do pool (exige fleet_entities E
# fleet_freight ON; o loader recusa sem as duas). `--fleet-acquisition=0/1` /
# OGS_C1_FLEET_ACQUISITION; default do rework.json. Com a flag pedida o JSON
# ganha o diagnostico somente leitura `fleet_acquisition_diag`.
var _fleet_acquisition_on := false
var _fleet_acquisition_set := false
# R8.5 etapa 1 da instrucao (rework.fleet_replacement_signal): sinal de
# demanda de reposicao da frota no potential_demand da industria (exige
# fleet_acquisition ON; o loader recusa sem ela). `--fleet-replacement-signal=0/1`
# / OGS_C1_FLEET_REPLACEMENT_SIGNAL; default do rework.json.
var _fleet_replacement_signal_on := false
var _fleet_replacement_signal_set := false
# D-161: trace read-only opcional (OGS_VSEED_TRACE_PATH) da serie de compras
# da frota a cada 10 dias; sem a env nada e' aberto e o JSON nao muda.
var _vseed_file: FileAccess = null
var _vseed_last_day := 0
# R8.6 (rework.vehicle_seed): semente dia-0 de fabricas de veiculos e cadeia
# companheira (exige day0_goods ON; o loader recusa sem ele).
# `--vehicle-seed=0/1` / OGS_C1_VEHICLE_SEED; default do rework.json.
var _vehicle_seed_on := false
var _vehicle_seed_set := false
# R8.7 (rework.vehicle_inputs): semente dia-0 minima tires+rubber e sinal
# 1 nivel aos insumos diretos (exige day0_goods ON; loader recusa sem ele).
# `--vehicle-inputs=0/1` / OGS_C1_VEHICLE_INPUTS; default do rework.json.
var _vehicle_inputs_on := false
var _vehicle_inputs_set := false
# R8.7 (rework.vehicle_pop_demand): consumo pequeno de veiculos pelas pops
# (truck por quintil; ship/plane no topo HIC). `--vehicle-pop-demand=0/1` /
# OGS_C1_VEHICLE_POP_DEMAND; default do rework.json.
var _vehicle_pop_demand_on := false
var _vehicle_pop_demand_set := false
# D-161 (rework.b2b_allocation): leva estrutural de alocacao do B2B (d/a/e).
# `--b2b-allocation=0/1` / OGS_C1_B2B_ALLOCATION; default do rework.json.
var _b2b_allocation_on := false
var _b2b_allocation_set := false
var _housing_market_check_path := ""
# ESCALA leva 4 (rework.day0_realistic): braco A/B do seed do dia 0 realista
# (`--day0-realistic=0/1` / OGS_C1_DAY0_REALISTIC). Sem override vale o
# rework.json (default FALSE -- SEM flip nesta leva). So' roda em mundo novo e
# exige services_demand + informality_endogenous + investment_endogenous.
var _day0_realistic_on := false
var _day0_realistic_set := false
# D-MEM-03 (rework.service_tail_aggregate): braco A/B da cauda de servicos
# agregada (`--service-tail-aggregate=0/1` / OGS_C1_SERVICE_TAIL_AGGREGATE).
# Exige day0_realistic ON; sem override vale o rework.json (default FALSE).
var _service_tail_aggregate_on := false
var _service_tail_aggregate_set := false
# H5 (rework.food_price_anchor): braco A/B da re-ancora da comida pelo preco
# relativo (`--food-price-anchor=F` / OGS_C1_FOOD_PRICE_ANCHOR). F e' o fator k
# estatico (0 desliga; >0 liga com o fator). Exige day0_realistic ON.
var _food_price_anchor_on := false
var _food_price_anchor_set := false
var _food_price_anchor_factor := 0.69
# ESCALA §13.10/§13.11 (rework.basket_reanchor): re-âncora da cesta não-serviço
# (`--basket-reanchor=0/1` / OGS_C1_BASKET_REANCHOR). Sem override vale o
# rework.json (default FALSE); só é efetiva com day0_realistic ON.
var _basket_reanchor_on := false
var _basket_reanchor_set := false
# ESCALA §17 (G2/G5) (rework.day0_goods): seed da indústria de bens por valor
# (`--day0-goods=0/1` / OGS_C1_DAY0_GOODS). Sem override vale o rework.json
# (default FALSE); só é efetiva com day0_realistic ON.
var _day0_goods_on := false
var _day0_goods_set := false
# ESCALA §17.13/B1 (rework.ports_day0): seed dos portos reais
# (`--ports-day0=0/1` / OGS_C1_PORTS_DAY0). Sem override vale o rework.json
# (default FALSE); só é efetiva com day0_realistic ON.
var _ports_day0_on := false
var _ports_day0_set := false
# ESCALA §17.13/B2 (rework.external.port_budget): teto de embarques derivado
# dos portos (`--port-budget=0/1` / OGS_C1_PORT_BUDGET). Sem override vale o
# rework.json (default FALSE); só é efetiva com ports_day0 + day0_realistic ON.
# Só medição no harness: liga o caminho e publica a utilização por nação.
var _port_budget_on := false
var _port_budget_set := false
var _port_util_max_by_nation := {}
var _port_max_port_by_nation := {}
var _port_pressure_max_by_nation := {}
var _port_run_used_sum := 0.0
var _port_run_capacity_sum := 0.0
var _port_run_days := 0
# ESCALA §19.13 (rework.external.b2b_v1): canal de FLUXO comprador-grande ->
# produtor (`--b2b=0/1` / OGS_C1_B2B). DEFAULT OFF; so' vale com
# national_layer + world_trade. So' medição no harness: o JSON ganha o bloco
# `b2b` do status do dia final quando a flag esta' efetiva.
var _b2b_on := false
var _b2b_set := false
# R6a Leva 3: modo da banda do portão de comida (`--food-gate=v2|legacy` /
# OGS_C1_FOOD_GATE). `v2` (default) mede a satisfação média a partir do dia 2;
# `legacy` reproduz a janela antiga (dias 1..N) para comparação histórica.
var _food_gate_mode := "v2"
# Perfil por fase do tick (`--profile` / OGS_C1_PROFILE). So' leitura: liga o
# profiler do nucleo (Debug) e publica `get_profile()` no JSON; nao muda regra.
var _profile_on := false
# R4a0: acumuladores do diagnostico (preenchidos so com --r4-diag).
var _r4_series: Array = []
var _r4_chain_input: Array = []
var _r4_prices_by_product: Dictionary = {}
# Series declaradamente AGREGADAS entre cidades (ver `series_aggregation` no
# nucleo): preco por produto-dia (p10/p50/p90) e estoque dos insumos
# essenciais por produto-dia (p10/p50/p90 + n_zero). A matriz completa
# cidade x produto x dia nao e' publicada (849 cidades).
var _r4_price_series: Array = []
var _r4_stock_series: Array = []
var _r4_sell_stock_series: Array = []
var _r4_essential_inputs: Array = []
# R5.0: acumuladores do diagnostico de pessoas (so com --r5-diag).
var _r5_series: Array = []
var _r5_pools: Array = []
# R3a (rework.external.national_layer): braço A/B da camada nacional
# (`--national-layer=0/1` / OGS_C1_NATIONAL_LAYER=1). Sem override vale o
# rework.json (default true desde o R3f). Com a flag ON, o excedente de uma cidade atende
# primeiro a demanda insatisfeita de outra cidade da mesma nação; OFF é
# bit-idêntico ao R3.0.
var _national_layer_on := false
var _national_layer_set := false
# R3b (rework.external.freight_owner): braco A/B do frete ao dono da frota
# (`--freight-owner=0/1` / OGS_C1_FREIGHT_OWNER). Sem override vale o
# rework.json (default true desde o R3f). Com a flag ON, TODO frete (nacional, domestico
# e internacional) vai ao setor privado da regiao de origem e `transport_cash`
# deixa de receber credito novo. `--transport-return-frac=X` sobrescreve a
# fracao diaria da rampa do estoque legado (default 0,005, a balancear).
# `--seed-transport-cash=N` e SO laboratorio: semeia o vaso legado para medir
# a rampa como se o mundo tivesse vindo de um save da economia anterior.
var _freight_owner_on := false
var _freight_owner_set := false
# R3c (rework.external.world_trade): braco A/B do matching entre paises e do
# preco mundial emergente (`--world-trade=0/1` / OGS_C1_WORLD_TRADE=1). Sem
# override vale o rework.json (default true desde o R3f). OFF e bit-identico ao R3b.
var _world_trade_on := false
var _world_trade_set := false
# R3d (rework.external.services_grant): braco A/B dos servicos com comprador
# real + tetos da renda de subsistencia (`--services-grant=0/1` /
# OGS_C1_SERVICES_GRANT). Sem override vale o rework.json (default true desde o R3f).
# `--grant-sunset=0/1` liga o interruptor da fase politica (default false).
var _services_grant_on := false
var _services_grant_set := false
var _grant_sunset_on := false
var _grant_sunset_set := false
# R3e (rework.external.bop): braco A/B do balanco de pagamentos + fx_private
# (`--bop=0/1` / OGS_C1_BOP). Sem override vale o rework.json (default true desde o R3f).
var _bop_on := false
var _bop_set := false
# R3c: `--world-min-volume-share=X` (0 desliga) sobrescreve o default do
# nucleo (0,01 PROVISORIO, a calibrar pelo dono). -1 = usa o default.
var _world_min_volume_share := -1.0
# R3c: amostra de bens cuja serie diaria de preco mundial o probe publica.
const WORLD_PRICE_SAMPLE := ["wheat", "oil", "cotton", "iron", "copper"]
var _transport_return_frac := 0.0
var _transport_return_frac_set := false
var _seed_transport_cash := 0.0
# R3b (diagnóstico, só leitura): `--r3-savings-diag=1` /
# OGS_C1_R3_SAVINGS_DIAG fotografa, por cidade, `pop.savings` (o escalar) e a
# soma dos quintis (`pop.income_strata.savings`) — as duas bases que
# `household_payable` alterna no caminho com `freight_owner` em `trade_food`.
# `--r3-savings-days=1,7,11,16,20,30` escolhe os dias fotografados. Nada é
# escrito no mundo: só `get_city_rows()` (leitura) e um bloco no JSON.
var _r3_savings_diag := false
var _r3_savings_days: Array[int] = [1, 7, 11, 16, 20, 30]
var _r3_savings_rows: Dictionary = {}
# R1a (t163): países do recorte da instrumentação por país/mês.
const R1_FOCUS := ["VCT", "TTO", "JAM", "QAT", "SOM"]
const R1_FLOW_NAMES := ["other", "wages", "imports_abroad",
	"trade_domestic", "energy", "finance", "taxes", "invest", "dividends"]
# Somas mensais por país (chave "mes|pais"), só com --r1-diag.
var _r1_nations: Dictionary = {}
# R1c (diagnóstico): contadores dos TRÊS aportes públicos automáticos que a
# flag `rework.firms_own_cash` desliga, por nação observada. Só leitura
# (`get_r1_diag_status`, `get_city_status`, `get_investment_status`): nada é
# movido e o sha da trajetória não muda.
#   aporte 1 - subsídio setorial ad valorem: `flows.subsidy` do grupo (total).
#   aporte 2 - cobertura do prejuízo da planta estratégica do bootstrap: o
#              prejuízo diário das plantas `SEED-*` (menos `SEED-REFINERY-*`,
#              que não são marcadas estratégicas). Com a flag OFF o Estado zera
#              esse prejuízo; com a flag ON a firma o absorve.
#   aporte 3 - cobertura do déficit tarifário: `retail_margin` negativo do dia
#              (o Estado cobre a diferença do pool elétrico).
const R1C_WATCH := ["CAF", "LSO", "ETH", "LVA", "RUS", "CIV", "DJI", "JAM",
	"QAT", "FIN", "JPN", "PRK", "BRB", "MYS", "KNA", "SOM", "GBR", "GRC",
	"SGP"]
const R1C_SAMPLE_DAYS := [1, 30, 60, 90, 120, 150, 180, 210, 240, 270, 300,
	330, 360, 365]
var _r1c_nations: Dictionary = {}
var _r1c_config: Dictionary = {}
# R1c (QA t177): totais do dia publicados pelo núcleo com a flag ON
# (`firms_own_cash_uncovered` no status): déficit tarifário NÃO coberto,
# custo de geração não pago pelo pool do setor e prejuízo das plantas
# estratégicas. Só leitura; `retail_margin` sob ON é 0 por construção.
var _r1c_uncovered: Dictionary = {}
# F0/D-124: diagnostico por refinaria semeada (`--refining-diag=1`): no dia 1
# e no fecho, capacidade/producao/vendas/estoque/preco/folha+opex/receita de
# cada `SEED-REFINERY-*` e a oferta de petroleo do cenario.
var _refining_diag := false
# D-125: override de laboratorio dos parametros de eficiencia (JSON com merge
# profundo sobre o arquivo commitado). Nao existe no jogo: serve so ao A/B.
var _eff_override_path := ""
# G2: override de laboratorio do cerebro da IA (JSON com merge profundo sobre
# `ai_brain.json`). Serve so ao A/B do potential_demand; nao existe no jogo.
var _brain_override_path := ""
var _out := "res://docs/economy/perf/c1_world_ai_365.json"
var _fx_seed_days := 0
# C3 (D-107) + D-111: forçar o crédito de empresa por flag. Desde a D-111 o
# default do jogo é LIGADO; a flag continua servindo ao A/B (--credit=0 desliga).
# Só laboratório: não existe botão/atalho/HUD para isso no jogo.
var _credit := false
var _credit_set := false
# §13 (R6): credito de SAFRA (custeio) por flag (--seasonal-credit=0/1 /
# OGS_C1_SEASONAL_CREDIT). Default do dado = DESLIGADO; so' laboratorio.
var _seasonal_credit := false
var _seasonal_credit_set := false
# C4 (D-110) + D-111: A/B do CANAL do juro no envelope de crédito da safra
# (D-105). Desde a D-111 o default do jogo é LIGADO; --harvest-rate=0 desliga.
var _harvest_rate := false
var _harvest_rate_set := false
# E2/E3 (D-117): controle do portão de comida (JSON de uma rodada SEM energia)
# para separar as nações que a energia leva ao limiar das que já estavam lá.
var _control_path := ""
# F0 (D-123): diagnóstico de combustíveis (--fuel-diag=1). Mede por nação, no
# dia 1 e no fecho, oferta × demanda de gasolina/diesel/querosene, capacidade
# de refino e frete da comida importada. Só medição: não muda regra nem mundo.
var _fuel_diag := false
# F0 (D-124 item 1): diagnostico de PETROLEO (--oil-diag=1). Mede oferta,
# demanda, preco e compradores por cidade/rota nos dias 1, 135, 136, 167 e no
# fecho, para separar mina sem comprador de preco de mercado. So medicao.
var _oil_diag := false
# D-125 (diagnóstico do algodão, só medição): por fazenda de algodão, o retrato
# a cada snapshot de falência (5 d e dia de mudança do contador), o preço do
# algodão no mundo e a contagem de fazendas de algodão/têxteis por nação.
# Não existe no jogo: serve só para explicar as falências da rodada base.
var _cotton_diag := false
# G2 (perf): custo por fase do nucleo (`set_profiling(true)` + `get_profile`).
# So medicao: instrumenta sem mudar o mundo (mesmo caminho do b6/g2).
var _profile := false
# G2 perf rodada 3: `tick` (padrão, tick_day + status completo — caminho dos
# goldens) ou `publish` (caminho do jogo: tick_and_publish + get_day_summary).
# Só medição: o mundo é o mesmo.
var _perf_path := "tick"
# G2 (perf): tempo de parede medido no GDScript (tick x status) quando
# `--profile=1`; o profiler do nucleo nao cobre a marshalling do Dictionary.
var _prof_tick_us := 0
var _prof_status_us := 0
var _prof_summary_us := 0
## G2 perf rodada 3: soma por fase AO LONGO DOS DIAS. `get_profile()` devolve os
## slots do ÚLTIMO tick (Zone/lap sobrescrevem), então ler uma vez no fim e
## dividir pelos dias subreporta ~N×. Aqui cada dia é somado.
var _phase_acc: Dictionary = {}
# FASE 0 MT (docs/economy/parallel_sim.md sec 6): serie diaria JSONL por fase.
# Vazio no uso normal; `--profile-jsonl=<path>` ou `OGS_PROFILE_JSONL` escolhe
# o arquivo (default: <out>.profile.jsonl quando o perfil esta ligado).
var _profile_jsonl := ""
# FASE 0 MT (medicao): override de threads do pool (`--threads=N` /
# OGS_C1_THREADS). 0/nada = o default historico do harness (1).
var _sim_threads_override := 0
# FASE MT (gate de determinismo, docs/economy/parallel_sim.md sec 5.2): hashes
# esperados de outra execucao (ex.: N=1). Se qualquer um divergir o run reprova
# com exit != 0. Vazio = nao gateia aquele hash.
var _expect_trajectory_sha := ""
var _expect_save_sha := ""
var _expect_status_sha := ""
var _cotton_farms: Dictionary = {}
var _cotton_counts: Array = []
var _cotton_prices: Array = []
var _cotton_last_day := 0
var _cotton_index := -1
# G1: diag de bens (preço MA30 e oferta/produção por nação) — só medição.
var _goods_diag_ids: Array[String] = []
var _goods_diag_prices: Dictionary = {}
var _goods_diag_supply: Dictionary = {}
var _goods_diag_sold: Dictionary = {}
# ESCALA §17.12 leva A: capacidade instalada e realizado (capacidade x
# utilizacao) por nacao/dia, mais o calendario da amostra. So' medicao.
var _goods_diag_capacity: Dictionary = {}
var _goods_diag_output: Dictionary = {}
var _goods_diag_days: Array[int] = []
var _goods_price_base: Dictionary = {}
var _products: PackedStringArray = PackedStringArray()
# §12.3.9 (R6): serie DIARIA dos pools que estrangulavam a reabertura
# (`spendable_cash`/`working_capital_reserve` agregados dos grupos) e dos
# contadores do credito de CAPACIDADE. So' medicao: leem o status do dia.
var _reopen_credit_days: Array = []
# §13.3.7 (R6): serie diaria dos contadores do credito de SAFRA. So' medicao.
var _seasonal_credit_days: Array = []
# Agregado do mercado de algodão do snapshot corrente (medido dentro da mesma
# passada pesada de `_buildings_snapshot` — sem uma segunda varredura).
var _cotton_day_prices: Array = []
var _cotton_day_sums: Dictionary = {}
const OIL_SAMPLE_DAYS: Array[int] = [1, 30, 60, 90, 120, 135, 136, 167]
# Receitas que produzem combustível: refinaria (co-produção) e as rotas
# alternativas declaradas em recipes.json (GTL/CTL).
const FUEL_RECIPES: Array[String] = ["gasoline_a", "diesel_a", "diesel_b"]
const FUEL_IDS: Array[String] = ["gasoline", "diesel", "jet_fuel"]
# Bens-controle do diagnóstico: se trigo e petróleo medem oferta/demanda e os
# combustíveis não, o zero é do mercado (não da leitura).
const CONTROL_GOODS: Array[String] = ["wheat", "oil"]
# ESCALA §17.4.1: as 16 categorias de bens finais do split COICOP. Com o
# combo G4 ligado o diag de bens é ligado por padrão para medir a evolução
# de produção/alvo e a estabilidade dos shares no 365 d (só medição).
const GOODS_FINAL_DIAG: Array[String] = [
	"clothes", "shoes", "medicine", "antibiotics", "vaccines", "furniture",
	"appliances", "phone", "alcohol", "gasoline", "luxury_furniture",
	"premium_spirits", "jewelry", "computer", "drone", "car",
]
# Metadados de goods.json: setor, se é comida e o tipo (raw/processed).
var _goods_sector: Dictionary = {}
var _goods_food: Dictionary = {}
var _goods_kind: Dictionary = {}


func _init() -> void:
	# Permite rodar pelo runner canônico (tools/run_tests.ps1), que não passa
	# argumentos de usuário: `OGS_C1_OUT` escolhe o arquivo de saída e
	# `OGS_C1_CONTROL` o JSON de controle (o runner de testes não passa args).
	if OS.get_environment("OGS_C1_OUT") != "":
		_out = OS.get_environment("OGS_C1_OUT")
	elif OS.get_environment("OPENGS_TMP").strip_edges() != "":
		# Regra de disco: com OPENGS_TMP definido (o runner sempre define), o
		# JSON grande vai para o disco de temporários, não para o repo nem C:.
		_out = TmpPaths.path("c1_world_ai_365.json")
	# D-131: braço A/B do cérebro econômico pelo runner (que não passa args).
	if OS.get_environment("OGS_C1_AI_BRAIN") != "":
		_ai_brain_on = OS.get_environment("OGS_C1_AI_BRAIN") != "0"
		_ai_brain_set = true
	if OS.get_environment("OGS_C1_BOOTSTRAP") != "":
		_bootstrap_on = OS.get_environment("OGS_C1_BOOTSTRAP") != "0"
		_bootstrap_set = true
	if OS.get_environment("OGS_C1_BOOTSTRAP_PATH") != "":
		_bootstrap_path = OS.get_environment("OGS_C1_BOOTSTRAP_PATH")
	if OS.get_environment("OGS_C1_REGIONAL_CASH") != "":
		_regional_cash_on = OS.get_environment("OGS_C1_REGIONAL_CASH") != "0"
		_regional_cash_set = true
	if OS.get_environment("OGS_C1_EXTERNAL_SUBCEILING") != "":
		_external_subceiling = OS.get_environment("OGS_C1_EXTERNAL_SUBCEILING")
		_external_subceiling_set = true
	if OS.get_environment("OGS_C1_NATIONAL_TREASURY") != "":
		_national_treasury_on = \
			OS.get_environment("OGS_C1_NATIONAL_TREASURY") != "0"
		_national_treasury_set = true
	if OS.get_environment("OGS_C1_FIRMS_OWN_CASH") != "":
		_firms_own_cash_on = \
			OS.get_environment("OGS_C1_FIRMS_OWN_CASH") != "0"
		_firms_own_cash_set = true
	if OS.get_environment("OGS_C1_POWER_FUEL") != "":
		_power_fuel_on = OS.get_environment("OGS_C1_POWER_FUEL") != "0"
		_power_fuel_set = true
	if OS.get_environment("OGS_C1_PRIVATE_PLANTS") != "":
		_private_plants_on = \
			OS.get_environment("OGS_C1_PRIVATE_PLANTS") != "0"
		_private_plants_set = true
	if OS.get_environment("OGS_C1_POWER_BUILDING") != "":
		_power_building_on = \
			OS.get_environment("OGS_C1_POWER_BUILDING") != "0"
		_power_building_set = true
	if OS.get_environment("OGS_C1_R1_DIAG") != "":
		_r1_diag = OS.get_environment("OGS_C1_R1_DIAG") != "0"
	if OS.get_environment("OGS_C1_R3_DIAG") != "":
		_r3_diag = OS.get_environment("OGS_C1_R3_DIAG") != "0"
	if OS.get_environment("OGS_C1_R4_DIAG") != "":
		_r4_diag = OS.get_environment("OGS_C1_R4_DIAG") != "0"
	if OS.get_environment("OGS_C1_R5_DIAG") != "":
		_r5_diag = OS.get_environment("OGS_C1_R5_DIAG") != "0"
	if OS.get_environment("OGS_C1_PROFILE") != "":
		_profile_on = OS.get_environment("OGS_C1_PROFILE") != "0"
	# FASE 0 MT: `OGS_PROFILE=1` liga o perfil em Debug E Release e a serie
	# diaria JSONL (o toggle do nucleo tambem le este ambiente).
	if OS.get_environment("OGS_PROFILE") != "":
		_profile_on = OS.get_environment("OGS_PROFILE") != "0"
		_profile = _profile_on
	if OS.get_environment("OGS_PROFILE_JSONL") != "":
		_profile_jsonl = OS.get_environment("OGS_PROFILE_JSONL")
	if OS.get_environment("OGS_C1_THREADS") != "":
		_sim_threads_override = maxi(0, int(OS.get_environment("OGS_C1_THREADS")))
	if OS.get_environment("OGS_C1_EXPECT_TRAJECTORY_SHA") != "":
		_expect_trajectory_sha = \
			OS.get_environment("OGS_C1_EXPECT_TRAJECTORY_SHA").strip_edges()
	if OS.get_environment("OGS_C1_EXPECT_SAVE_SHA") != "":
		_expect_save_sha = \
			OS.get_environment("OGS_C1_EXPECT_SAVE_SHA").strip_edges()
	if OS.get_environment("OGS_C1_EXPECT_STATUS_SHA") != "":
		_expect_status_sha = \
			OS.get_environment("OGS_C1_EXPECT_STATUS_SHA").strip_edges()
	# FASE 1 MT: `OGS_THREADS=N` (docs/economy/parallel_sim.md sec 5.1) vale
	# quando o harness nao recebeu override proprio; ausente mantem 1.
	if _sim_threads_override <= 0 and OS.get_environment("OGS_THREADS") != "":
		_sim_threads_override = maxi(0, int(OS.get_environment("OGS_THREADS")))
	if OS.get_environment("OGS_C1_PEOPLE_COHORTS") != "":
		_people_cohorts_on = OS.get_environment("OGS_C1_PEOPLE_COHORTS") != "0"
		_people_cohorts_set = true
	if OS.get_environment("OGS_C1_PEOPLE_MASLOW") != "":
		_people_maslow_on = OS.get_environment("OGS_C1_PEOPLE_MASLOW") != "0"
		_people_maslow_set = true
	if OS.get_environment("OGS_C1_PEOPLE_TFR") != "":
		_people_tfr_on = OS.get_environment("OGS_C1_PEOPLE_TFR") != "0"
		_people_tfr_set = true
	if OS.get_environment("OGS_C1_PEOPLE_EMPLOYMENT") != "":
		_people_employment_on = \
			OS.get_environment("OGS_C1_PEOPLE_EMPLOYMENT") != "0"
		_people_employment_set = true
	if OS.get_environment("OGS_C1_PEOPLE_EDUCATION") != "":
		_people_education_on = \
			OS.get_environment("OGS_C1_PEOPLE_EDUCATION") != "0"
		_people_education_set = true
	if OS.get_environment("OGS_C1_PEOPLE_EDUCATION_SEED") != "":
		_people_education_seed = String(
			OS.get_environment("OGS_C1_PEOPLE_EDUCATION_SEED"))
		_people_education_seed_set = true
	if OS.get_environment("OGS_C1_PEOPLE_MIGRATION") != "":
		_people_migration_on = \
			OS.get_environment("OGS_C1_PEOPLE_MIGRATION") != "0"
		_people_migration_set = true
	if OS.get_environment("OGS_C1_EDU_FLOOR_OFF") != "":
		_edu_floor_off = OS.get_environment("OGS_C1_EDU_FLOOR_OFF") != "0"
	if OS.get_environment("OGS_C1_EDU_PARAMETRIC_MIX") != "":
		_edu_parametric_mix = \
			OS.get_environment("OGS_C1_EDU_PARAMETRIC_MIX") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_MATCH_RATE") != "":
		_people_match_rate = float(
			OS.get_environment("OGS_C1_PEOPLE_MATCH_RATE"))
	if OS.get_environment("OGS_C1_PEOPLE_SEPARATION_RATE") != "":
		_people_separation_rate = float(
			OS.get_environment("OGS_C1_PEOPLE_SEPARATION_RATE"))
	if OS.get_environment("OGS_C1_MASLOW_ELASTICITY") != "":
		_maslow_elasticity = _parse_triplet(
			OS.get_environment("OGS_C1_MASLOW_ELASTICITY"))
	if OS.get_environment("OGS_C1_MASLOW_INCOME_EXPONENT") != "":
		_maslow_income_exponent = _parse_triplet(
			OS.get_environment("OGS_C1_MASLOW_INCOME_EXPONENT"))
	if OS.get_environment("OGS_C1_PRICES_FLOOR") != "":
		_prices_floor_on = OS.get_environment("OGS_C1_PRICES_FLOOR") != "0"
		_prices_floor_set = true
	if OS.get_environment("OGS_C1_PRICES_ARBITRAGE") != "":
		_prices_arbitrage_on = \
			OS.get_environment("OGS_C1_PRICES_ARBITRAGE") != "0"
		_prices_arbitrage_set = true
	if OS.get_environment("OGS_C1_PRICES_ARB_SELL") != "":
		_prices_arb_sell_on = \
			OS.get_environment("OGS_C1_PRICES_ARB_SELL") != "0"
		_prices_arb_sell_set = true
	if OS.get_environment("OGS_C1_BASKET_SPLIT") != "":
		_basket_split_on = OS.get_environment("OGS_C1_BASKET_SPLIT") != "0"
		_basket_split_set = true
	if OS.get_environment("OGS_C1_SERVICES_DEMAND") != "":
		_services_demand_on = \
			OS.get_environment("OGS_C1_SERVICES_DEMAND") != "0"
		_services_demand_set = true
	if OS.get_environment("OGS_C1_INFORMALITY_ENDOGENOUS") != "":
		_informality_endogenous_on = \
			OS.get_environment("OGS_C1_INFORMALITY_ENDOGENOUS") != "0"
		_informality_endogenous_set = true
	if OS.get_environment("OGS_C1_INFORMALITY_CURVE") != "":
		_informality_curve = \
			OS.get_environment("OGS_C1_INFORMALITY_CURVE").to_lower()
	if OS.get_environment("OGS_C1_UNDEREMPLOYMENT") != "":
		_underemployment_on = \
			OS.get_environment("OGS_C1_UNDEREMPLOYMENT") != "0"
		_underemployment_set = true
	if OS.get_environment("OGS_C1_INVESTMENT_ENDOGENOUS") != "":
		_investment_endogenous_on = \
			OS.get_environment("OGS_C1_INVESTMENT_ENDOGENOUS") != "0"
		_investment_endogenous_set = true
	if OS.get_environment("OGS_C1_INVESTMENT_INDUSTRY") != "":
		_investment_industry_on = \
			OS.get_environment("OGS_C1_INVESTMENT_INDUSTRY") != "0"
		_investment_industry_set = true
	if OS.get_environment("OGS_C1_HOUSING_MARKET") != "":
		_housing_market_on = \
			OS.get_environment("OGS_C1_HOUSING_MARKET") != "0"
		_housing_market_set = true
	if OS.get_environment("OGS_C1_HOUSING_RATING") != "":
		_housing_rating_on = \
			OS.get_environment("OGS_C1_HOUSING_RATING") != "0"
		_housing_rating_set = true
	if OS.get_environment("OGS_C1_HOUSING_CREDIT") != "":
		_housing_credit_on = \
			OS.get_environment("OGS_C1_HOUSING_CREDIT") != "0"
		_housing_credit_set = true
	if OS.get_environment("OGS_C1_HOUSING_SUPPLY") != "":
		_housing_supply_on = \
			OS.get_environment("OGS_C1_HOUSING_SUPPLY") != "0"
		_housing_supply_set = true
	if OS.get_environment("OGS_C1_HOUSING_CHECK") != "":
		_housing_market_check_path = \
			OS.get_environment("OGS_C1_HOUSING_CHECK").strip_edges()
	if OS.get_environment("OGS_C1_FLEET_DIAG") != "":
		_fleet_diag_on = OS.get_environment("OGS_C1_FLEET_DIAG") != "0"
		_fleet_diag_set = true
	if OS.get_environment("OGS_C1_FLEET_ENTITIES") != "":
		_fleet_entities_on = \
			OS.get_environment("OGS_C1_FLEET_ENTITIES") != "0"
		_fleet_entities_set = true
	if OS.get_environment("OGS_C1_FLEET_FREIGHT") != "":
		_fleet_freight_on = \
			OS.get_environment("OGS_C1_FLEET_FREIGHT") != "0"
		_fleet_freight_set = true
	if OS.get_environment("OGS_C1_FLEET_ACQUISITION") != "":
		_fleet_acquisition_on = \
			OS.get_environment("OGS_C1_FLEET_ACQUISITION") != "0"
		_fleet_acquisition_set = true
	if OS.get_environment("OGS_C1_FLEET_REPLACEMENT_SIGNAL") != "":
		_fleet_replacement_signal_on = \
			OS.get_environment("OGS_C1_FLEET_REPLACEMENT_SIGNAL") != "0"
		_fleet_replacement_signal_set = true
	if OS.get_environment("OGS_C1_VEHICLE_SEED") != "":
		_vehicle_seed_on = OS.get_environment("OGS_C1_VEHICLE_SEED") != "0"
		_vehicle_seed_set = true
	if OS.get_environment("OGS_C1_VEHICLE_INPUTS") != "":
		_vehicle_inputs_on = \
			OS.get_environment("OGS_C1_VEHICLE_INPUTS") != "0"
		_vehicle_inputs_set = true
	if OS.get_environment("OGS_C1_VEHICLE_POP_DEMAND") != "":
		_vehicle_pop_demand_on = \
			OS.get_environment("OGS_C1_VEHICLE_POP_DEMAND") != "0"
		_vehicle_pop_demand_set = true
	if OS.get_environment("OGS_C1_B2B_ALLOCATION") != "":
		_b2b_allocation_on = \
			OS.get_environment("OGS_C1_B2B_ALLOCATION") != "0"
		_b2b_allocation_set = true
	if OS.get_environment("OGS_C1_DAY0_REALISTIC") != "":
		_day0_realistic_on = \
			OS.get_environment("OGS_C1_DAY0_REALISTIC") != "0"
		_day0_realistic_set = true
	if OS.get_environment("OGS_C1_SERVICE_TAIL_AGGREGATE") != "":
		_service_tail_aggregate_on = \
			OS.get_environment("OGS_C1_SERVICE_TAIL_AGGREGATE") != "0"
		_service_tail_aggregate_set = true
	if OS.get_environment("OGS_C1_FOOD_PRICE_ANCHOR") != "":
		var anchor_text := OS.get_environment("OGS_C1_FOOD_PRICE_ANCHOR")
		var anchor_value := float(anchor_text)
		_food_price_anchor_on = anchor_value > 0.0
		# `=1` liga com o fator recomendado (0,69); `=F` usa F como k.
		_food_price_anchor_factor = 0.69 if anchor_text == "1" \
			else anchor_value
		_food_price_anchor_set = true
	if OS.get_environment("OGS_C1_BASKET_REANCHOR") != "":
		_basket_reanchor_on = \
			OS.get_environment("OGS_C1_BASKET_REANCHOR") != "0"
		_basket_reanchor_set = true
	if OS.get_environment("OGS_C1_DAY0_GOODS") != "":
		_day0_goods_on = OS.get_environment("OGS_C1_DAY0_GOODS") != "0"
		_day0_goods_set = true
	if OS.get_environment("OGS_C1_PORTS_DAY0") != "":
		_ports_day0_on = OS.get_environment("OGS_C1_PORTS_DAY0") != "0"
		_ports_day0_set = true
	if OS.get_environment("OGS_C1_PORT_BUDGET") != "":
		_port_budget_on = OS.get_environment("OGS_C1_PORT_BUDGET") != "0"
		_port_budget_set = true
	if OS.get_environment("OGS_C1_B2B") != "":
		_b2b_on = OS.get_environment("OGS_C1_B2B") != "0"
		_b2b_set = true
	if OS.get_environment("OGS_C1_FOOD_GATE") != "":
		_food_gate_mode = OS.get_environment("OGS_C1_FOOD_GATE").to_lower()
	if OS.get_environment("OGS_C1_NATIONAL_LAYER") != "":
		_national_layer_on = \
			OS.get_environment("OGS_C1_NATIONAL_LAYER") != "0"
		_national_layer_set = true
	if OS.get_environment("OGS_C1_FREIGHT_OWNER") != "":
		_freight_owner_on = \
			OS.get_environment("OGS_C1_FREIGHT_OWNER") != "0"
		_freight_owner_set = true
	if OS.get_environment("OGS_C1_WORLD_TRADE") != "":
		_world_trade_on = OS.get_environment("OGS_C1_WORLD_TRADE") != "0"
		_world_trade_set = true
	if OS.get_environment("OGS_C1_SERVICES_GRANT") != "":
		_services_grant_on = \
			OS.get_environment("OGS_C1_SERVICES_GRANT") != "0"
		_services_grant_set = true
	if OS.get_environment("OGS_C1_GRANT_SUNSET") != "":
		_grant_sunset_on = OS.get_environment("OGS_C1_GRANT_SUNSET") != "0"
		_grant_sunset_set = true
	if OS.get_environment("OGS_C1_BOP") != "":
		_bop_on = OS.get_environment("OGS_C1_BOP") != "0"
		_bop_set = true
	if OS.get_environment("OGS_C1_WORLD_MIN_VOLUME_SHARE") != "":
		_world_min_volume_share = float(
			OS.get_environment("OGS_C1_WORLD_MIN_VOLUME_SHARE"))
	if OS.get_environment("OGS_C1_TRANSPORT_RETURN_FRAC") != "":
		_transport_return_frac = float(
			OS.get_environment("OGS_C1_TRANSPORT_RETURN_FRAC"))
		_transport_return_frac_set = true
	if OS.get_environment("OGS_C1_SEED_TRANSPORT_CASH") != "":
		_seed_transport_cash = float(
			OS.get_environment("OGS_C1_SEED_TRANSPORT_CASH"))
	if OS.get_environment("OGS_C1_R3_SAVINGS_DIAG") != "":
		_r3_savings_diag = \
			OS.get_environment("OGS_C1_R3_SAVINGS_DIAG") != "0"
	# R2a (rework.banks): mesmas flags por ambiente, para o runner canonico.
	if OS.get_environment("OGS_C1_SEASONAL_CREDIT") != "":
		_seasonal_credit = \
			OS.get_environment("OGS_C1_SEASONAL_CREDIT") != "0"
		_seasonal_credit_set = true
	if OS.get_environment("OGS_C1_BANKS") != "":
		_banks_on = OS.get_environment("OGS_C1_BANKS") != "0"
		_banks_set = true
	if OS.get_environment("OGS_C1_BANKS_CAPITAL") != "":
		_banks_capital_on = \
			OS.get_environment("OGS_C1_BANKS_CAPITAL") != "0"
		_banks_capital_set = true
	if OS.get_environment("OGS_C1_BANKS_DEPOSITS") != "":
		_banks_deposits_on = \
			OS.get_environment("OGS_C1_BANKS_DEPOSITS") != "0"
		_banks_deposits_set = true
	if OS.get_environment("OGS_C1_BANKS_RESOLUTION") != "":
		_banks_resolution_on = \
			OS.get_environment("OGS_C1_BANKS_RESOLUTION") != "0"
		_banks_resolution_set = true
	if OS.get_environment("OGS_C1_BANKS_SEED") != "":
		_banks_seed_on = OS.get_environment("OGS_C1_BANKS_SEED") != "0"
		_banks_seed_set = true
	if OS.get_environment("OGS_C1_BANK_SEED") != "":
		_bank_seed_path = OS.get_environment("OGS_C1_BANK_SEED")
	if OS.get_environment("OGS_C1_BANKS_DIAG") != "":
		_banks_diag = OS.get_environment("OGS_C1_BANKS_DIAG") != "0"
	if OS.get_environment("OGS_C1_DAYS") != "":
		_days = maxi(1, int(OS.get_environment("OGS_C1_DAYS")))
	if OS.get_environment("OGS_C1_MAX_STALL") != "":
		_max_stall = maxi(1, int(OS.get_environment("OGS_C1_MAX_STALL")))
	if OS.get_environment("OGS_C1_OUT") != "":
		_out = OS.get_environment("OGS_C1_OUT")
	# Diagnostico: snapshot do fim de um dia para replay curto.
	if OS.get_environment("OGS_C1_SAVE_AT_DAY") != "":
		_save_at_day = int(OS.get_environment("OGS_C1_SAVE_AT_DAY"))
	if OS.get_environment("OGS_C1_SAVE_PATH") != "":
		_save_path = OS.get_environment("OGS_C1_SAVE_PATH")
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--days="):
			_days = maxi(1, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--max-stall="):
			_max_stall = maxi(1, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--save-at-day="):
			_save_at_day = int(arg.split("=", true, 1)[1])
		elif arg.begins_with("--save-path="):
			_save_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--property="):
			_property = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--power="):
			_power_on = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--refining="):
			_refining_on = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--crisis="):
			_crisis_on = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--ai-brain="):
			_ai_brain_on = arg.split("=", true, 1)[1] != "0"
			_ai_brain_set = true
		elif arg.begins_with("--bootstrap-path="):
			_bootstrap_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--regional-cash="):
			_regional_cash_on = arg.split("=", true, 1)[1] != "0"
			_regional_cash_set = true
		elif arg.begins_with("--external-subceiling="):
			_external_subceiling = arg.split("=", true, 1)[1]
			_external_subceiling_set = true
		elif arg.begins_with("--national-treasury="):
			_national_treasury_on = arg.split("=", true, 1)[1] != "0"
			_national_treasury_set = true
		elif arg.begins_with("--firms-own-cash="):
			_firms_own_cash_on = arg.split("=", true, 1)[1] != "0"
			_firms_own_cash_set = true
		elif arg.begins_with("--power-fuel="):
			_power_fuel_on = arg.split("=", true, 1)[1] != "0"
			_power_fuel_set = true
		elif arg.begins_with("--private-plants="):
			_private_plants_on = arg.split("=", true, 1)[1] != "0"
			_private_plants_set = true
		elif arg.begins_with("--power-building="):
			_power_building_on = arg.split("=", true, 1)[1] != "0"
			_power_building_set = true
		elif arg.begins_with("--r1-diag"):
			_r1_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--r3-diag"):
			_r3_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--agri-diag"):
			_agri_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--r4-diag"):
			_r4_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--r5-diag"):
			_r5_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--threads="):
			_sim_threads_override = maxi(0, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--expect-trajectory-sha="):
			_expect_trajectory_sha = \
				arg.split("=", true, 1)[1].strip_edges()
		elif arg.begins_with("--expect-save-sha="):
			_expect_save_sha = arg.split("=", true, 1)[1].strip_edges()
		elif arg.begins_with("--expect-status-sha="):
			_expect_status_sha = arg.split("=", true, 1)[1].strip_edges()
		elif arg.begins_with("--profile-jsonl="):
			_profile_jsonl = arg.split("=", true, 1)[1]
			_profile_on = true
			_profile = true
		elif arg.begins_with("--profile"):
			_profile_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_profile = _profile_on
		elif arg.begins_with("--people-cohorts="):
			_people_cohorts_on = arg.split("=", true, 1)[1] != "0"
			_people_cohorts_set = true
		elif arg.begins_with("--people-cohorts"):
			_people_cohorts_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_people_cohorts_set = true
		elif arg.begins_with("--people-maslow="):
			_people_maslow_on = arg.split("=", true, 1)[1] != "0"
			_people_maslow_set = true
		elif arg.begins_with("--people-maslow"):
			_people_maslow_on = true
			_people_maslow_set = true
		elif arg.begins_with("--people-tfr="):
			_people_tfr_on = arg.split("=", true, 1)[1] != "0"
			_people_tfr_set = true
		elif arg.begins_with("--people-tfr"):
			_people_tfr_on = true
			_people_tfr_set = true
		elif arg.begins_with("--people-employment="):
			_people_employment_on = arg.split("=", true, 1)[1] != "0"
			_people_employment_set = true
		elif arg.begins_with("--people-employment"):
			_people_employment_on = true
			_people_employment_set = true
		elif arg.begins_with("--people-education-seed="):
			_people_education_seed = arg.split("=", true, 1)[1]
			_people_education_seed_set = true
		elif arg.begins_with("--people-education="):
			_people_education_on = arg.split("=", true, 1)[1] != "0"
			_people_education_set = true
		elif arg.begins_with("--people-education"):
			_people_education_on = true
			_people_education_set = true
		elif arg.begins_with("--people-migration="):
			_people_migration_on = arg.split("=", true, 1)[1] != "0"
			_people_migration_set = true
		elif arg.begins_with("--people-migration"):
			_people_migration_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_people_migration_set = true
		elif arg.begins_with("--edu-floor-off"):
			_edu_floor_off = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--edu-parametric-mix"):
			_edu_parametric_mix = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-match-rate="):
			_people_match_rate = float(arg.split("=", true, 1)[1])
		elif arg.begins_with("--people-separation-rate="):
			_people_separation_rate = float(
				arg.split("=", true, 1)[1])
		elif arg.begins_with("--maslow-elasticity="):
			_maslow_elasticity = _parse_triplet(
				arg.split("=", true, 1)[1])
		elif arg.begins_with("--maslow-income-exponent="):
			_maslow_income_exponent = _parse_triplet(
				arg.split("=", true, 1)[1])
		elif arg.begins_with("--prices-floor="):
			_prices_floor_on = arg.split("=", true, 1)[1] != "0"
			_prices_floor_set = true
		elif arg.begins_with("--prices-floor"):
			_prices_floor_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_prices_floor_set = true
		elif arg.begins_with("--prices-arbitrage="):
			_prices_arbitrage_on = arg.split("=", true, 1)[1] != "0"
			_prices_arbitrage_set = true
		elif arg.begins_with("--prices-arbitrage"):
			_prices_arbitrage_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_prices_arbitrage_set = true
		elif arg.begins_with("--prices-arb-sell="):
			_prices_arb_sell_on = arg.split("=", true, 1)[1] != "0"
			_prices_arb_sell_set = true
		elif arg.begins_with("--prices-arb-sell"):
			_prices_arb_sell_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_prices_arb_sell_set = true
		elif arg.begins_with("--basket-split="):
			_basket_split_on = arg.split("=", true, 1)[1] != "0"
			_basket_split_set = true
		elif arg.begins_with("--food-gate="):
			_food_gate_mode = arg.split("=", true, 1)[1].to_lower()
		elif arg.begins_with("--basket-split"):
			_basket_split_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_basket_split_set = true
		elif arg.begins_with("--services-demand="):
			_services_demand_on = arg.split("=", true, 1)[1] != "0"
			_services_demand_set = true
		elif arg.begins_with("--services-demand"):
			_services_demand_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_services_demand_set = true
		elif arg.begins_with("--informality-endogenous="):
			_informality_endogenous_on = arg.split("=", true, 1)[1] != "0"
			_informality_endogenous_set = true
		elif arg.begins_with("--informality-endogenous"):
			_informality_endogenous_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_informality_endogenous_set = true
		elif arg.begins_with("--informality-curve="):
			_informality_curve = arg.split("=", true, 1)[1].to_lower()
		elif arg.begins_with("--underemployment="):
			_underemployment_on = arg.split("=", true, 1)[1] != "0"
			_underemployment_set = true
		elif arg.begins_with("--underemployment"):
			_underemployment_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_underemployment_set = true
		elif arg.begins_with("--investment-endogenous="):
			_investment_endogenous_on = \
				arg.split("=", true, 1)[1] != "0"
			_investment_endogenous_set = true
		elif arg.begins_with("--investment-endogenous"):
			_investment_endogenous_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_investment_endogenous_set = true
		elif arg.begins_with("--investment-industry="):
			_investment_industry_on = \
				arg.split("=", true, 1)[1] != "0"
			_investment_industry_set = true
		elif arg.begins_with("--investment-industry"):
			_investment_industry_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_investment_industry_set = true
		elif arg.begins_with("--housing-market="):
			_housing_market_on = arg.split("=", true, 1)[1] != "0"
			_housing_market_set = true
		elif arg == "--housing-market":
			_housing_market_on = true
			_housing_market_set = true
		elif arg.begins_with("--housing-rating="):
			_housing_rating_on = arg.split("=", true, 1)[1] != "0"
			_housing_rating_set = true
		elif arg == "--housing-rating":
			_housing_rating_on = true
			_housing_rating_set = true
		elif arg.begins_with("--housing-credit="):
			_housing_credit_on = arg.split("=", true, 1)[1] != "0"
			_housing_credit_set = true
		elif arg == "--housing-credit":
			_housing_credit_on = true
			_housing_credit_set = true
		elif arg.begins_with("--housing-supply="):
			_housing_supply_on = arg.split("=", true, 1)[1] != "0"
			_housing_supply_set = true
		elif arg == "--housing-supply":
			_housing_supply_on = true
			_housing_supply_set = true
		elif arg.begins_with("--housing-check="):
			_housing_market_check_path = \
				arg.split("=", true, 1)[1].strip_edges()
		elif arg.begins_with("--fleet-diag="):
			_fleet_diag_on = arg.split("=", true, 1)[1] != "0"
			_fleet_diag_set = true
		elif arg == "--fleet-diag":
			_fleet_diag_on = true
			_fleet_diag_set = true
		elif arg.begins_with("--fleet-entities="):
			_fleet_entities_on = arg.split("=", true, 1)[1] != "0"
			_fleet_entities_set = true
		elif arg == "--fleet-entities":
			_fleet_entities_on = true
			_fleet_entities_set = true
		elif arg.begins_with("--fleet-freight="):
			_fleet_freight_on = arg.split("=", true, 1)[1] != "0"
			_fleet_freight_set = true
		elif arg == "--fleet-freight":
			_fleet_freight_on = true
			_fleet_freight_set = true
		elif arg.begins_with("--fleet-acquisition="):
			_fleet_acquisition_on = \
				arg.split("=", true, 1)[1] != "0"
			_fleet_acquisition_set = true
		elif arg == "--fleet-acquisition":
			_fleet_acquisition_on = true
			_fleet_acquisition_set = true
		elif arg.begins_with("--fleet-replacement-signal="):
			_fleet_replacement_signal_on = \
				arg.split("=", true, 1)[1] != "0"
			_fleet_replacement_signal_set = true
		elif arg == "--fleet-replacement-signal":
			_fleet_replacement_signal_on = true
			_fleet_replacement_signal_set = true
		elif arg.begins_with("--vehicle-seed="):
			_vehicle_seed_on = arg.split("=", true, 1)[1] != "0"
			_vehicle_seed_set = true
		elif arg == "--vehicle-seed":
			_vehicle_seed_on = true
			_vehicle_seed_set = true
		elif arg.begins_with("--vehicle-inputs="):
			_vehicle_inputs_on = \
				arg.split("=", true, 1)[1] != "0"
			_vehicle_inputs_set = true
		elif arg == "--vehicle-inputs":
			_vehicle_inputs_on = true
			_vehicle_inputs_set = true
		elif arg.begins_with("--vehicle-pop-demand="):
			_vehicle_pop_demand_on = \
				arg.split("=", true, 1)[1] != "0"
			_vehicle_pop_demand_set = true
		elif arg == "--vehicle-pop-demand":
			_vehicle_pop_demand_on = true
			_vehicle_pop_demand_set = true
		elif arg.begins_with("--b2b-allocation="):
			_b2b_allocation_on = arg.split("=", true, 1)[1] != "0"
			_b2b_allocation_set = true
		elif arg == "--b2b-allocation":
			_b2b_allocation_on = true
			_b2b_allocation_set = true
		elif arg.begins_with("--day0-realistic="):
			_day0_realistic_on = \
				arg.split("=", true, 1)[1] != "0"
			_day0_realistic_set = true
		elif arg.begins_with("--day0-realistic"):
			_day0_realistic_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_day0_realistic_set = true
		elif arg.begins_with("--service-tail-aggregate="):
			_service_tail_aggregate_on = \
				arg.split("=", true, 1)[1] != "0"
			_service_tail_aggregate_set = true
		elif arg.begins_with("--service-tail-aggregate"):
			_service_tail_aggregate_on = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
			_service_tail_aggregate_set = true
		elif arg.begins_with("--food-price-anchor="):
			var anchor_text := arg.split("=", true, 1)[1]
			var anchor_value := float(anchor_text)
			_food_price_anchor_on = anchor_value > 0.0
			_food_price_anchor_factor = 0.69 if anchor_text == "1" \
				else anchor_value
			_food_price_anchor_set = true
		elif arg.begins_with("--food-price-anchor"):
			_food_price_anchor_on = true
			_food_price_anchor_factor = 0.69
			_food_price_anchor_set = true
		elif arg.begins_with("--basket-reanchor="):
			_basket_reanchor_on = arg.split("=", true, 1)[1] != "0"
			_basket_reanchor_set = true
		elif arg.begins_with("--basket-reanchor"):
			_basket_reanchor_on = true
			_basket_reanchor_set = true
		elif arg.begins_with("--day0-goods="):
			_day0_goods_on = arg.split("=", true, 1)[1] != "0"
			_day0_goods_set = true
		elif arg.begins_with("--day0-goods"):
			_day0_goods_on = true
			_day0_goods_set = true
		elif arg.begins_with("--ports-day0="):
			_ports_day0_on = arg.split("=", true, 1)[1] != "0"
			_ports_day0_set = true
		elif arg.begins_with("--ports-day0"):
			_ports_day0_on = true
			_ports_day0_set = true
		elif arg.begins_with("--port-budget="):
			_port_budget_on = arg.split("=", true, 1)[1] != "0"
			_port_budget_set = true
		elif arg.begins_with("--port-budget"):
			_port_budget_on = true
			_port_budget_set = true
		elif arg.begins_with("--b2b="):
			_b2b_on = arg.split("=", true, 1)[1] != "0"
			_b2b_set = true
		elif arg.begins_with("--b2b"):
			_b2b_on = true
			_b2b_set = true
		elif arg.begins_with("--national-layer="):
			_national_layer_on = arg.split("=", true, 1)[1] != "0"
			_national_layer_set = true
		elif arg.begins_with("--freight-owner="):
			_freight_owner_on = arg.split("=", true, 1)[1] != "0"
			_freight_owner_set = true
		elif arg.begins_with("--world-trade="):
			_world_trade_on = arg.split("=", true, 1)[1] != "0"
			_world_trade_set = true
		elif arg.begins_with("--services-grant="):
			_services_grant_on = arg.split("=", true, 1)[1] != "0"
			_services_grant_set = true
		elif arg.begins_with("--grant-sunset="):
			_grant_sunset_on = arg.split("=", true, 1)[1] != "0"
			_grant_sunset_set = true
		elif arg.begins_with("--bop="):
			_bop_on = arg.split("=", true, 1)[1] != "0"
			_bop_set = true
		elif arg.begins_with("--world-min-volume-share="):
			_world_min_volume_share = float(arg.split("=", true, 1)[1])
		elif arg.begins_with("--transport-return-frac="):
			_transport_return_frac = float(arg.split("=", true, 1)[1])
			_transport_return_frac_set = true
		elif arg.begins_with("--seed-transport-cash="):
			_seed_transport_cash = float(arg.split("=", true, 1)[1])
		elif arg.begins_with("--r3-savings-diag"):
			_r3_savings_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--r3-savings-days="):
			var days: Array[int] = []
			for piece: String in arg.split("=", true, 1)[1].split(","):
				if piece.strip_edges().is_valid_int():
					days.append(int(piece))
			if not days.is_empty():
				_r3_savings_days = days
		elif arg.begins_with("--banks-capital="):
			_banks_capital_on = arg.split("=", true, 1)[1] != "0"
			_banks_capital_set = true
		elif arg.begins_with("--banks-deposits="):
			_banks_deposits_on = arg.split("=", true, 1)[1] != "0"
			_banks_deposits_set = true
		elif arg.begins_with("--banks-resolution="):
			_banks_resolution_on = arg.split("=", true, 1)[1] != "0"
			_banks_resolution_set = true
		elif arg.begins_with("--banks-seed="):
			_banks_seed_on = arg.split("=", true, 1)[1] != "0"
			_banks_seed_set = true
		elif arg.begins_with("--banks="):
			_banks_on = arg.split("=", true, 1)[1] != "0"
			_banks_set = true
		elif arg.begins_with("--bank-seed="):
			_bank_seed_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--banks-diag"):
			_banks_diag = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--group-probe="):
			_group_probe_id = arg.split("=", true, 1)[1]
		elif arg.begins_with("--bootstrap="):
			_bootstrap_on = arg.split("=", true, 1)[1] != "0"
			_bootstrap_set = true
		elif arg.begins_with("--refining-diag"):
			var refining_value := "1"
			if arg.contains("="):
				refining_value = arg.split("=", true, 1)[1]
			_refining_diag = refining_value != "0"
		elif arg.begins_with("--out="):
			_out = arg.split("=", true, 1)[1]
		elif arg.begins_with("--credit="):
			_credit = arg.split("=", true, 1)[1] != "0"
			_credit_set = true
		elif arg.begins_with("--seasonal-credit="):
			_seasonal_credit = arg.split("=", true, 1)[1] != "0"
			_seasonal_credit_set = true
		elif arg.begins_with("--seasonal-credit"):
			_seasonal_credit = not arg.contains("=")
			_seasonal_credit_set = true
		elif arg.begins_with("--harvest-rate="):
			_harvest_rate = arg.split("=", true, 1)[1] != "0"
			_harvest_rate_set = true
		elif arg.begins_with("--fx-seed-days="):
			# C2b2 (D-106): cenário de estresse — funda as reservas de cada
			# moeda com N dias de importação MEDIDA do mundo e o peg passa a ser
			# defendido (reserva esgotada = desvalorização forçada).
			_fx_seed_days = maxi(0, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--control="):
			_control_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--eff-override="):
			_eff_override_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--brain-override="):
			_brain_override_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--fuel-diag"):
			var fuel_value := "1"
			if arg.contains("="):
				fuel_value = arg.split("=", true, 1)[1]
			_fuel_diag = fuel_value != "0"
		elif arg.begins_with("--oil-diag"):
			var oil_value := "1"
			if arg.contains("="):
				oil_value = arg.split("=", true, 1)[1]
			_oil_diag = oil_value != "0"
		elif arg.begins_with("--cotton-diag"):
			var cotton_value := "1"
			if arg.contains("="):
				cotton_value = arg.split("=", true, 1)[1]
			_cotton_diag = cotton_value != "0"
		elif arg.begins_with("--profile"):
			var profile_value := "1"
			if arg.contains("="):
				profile_value = arg.split("=", true, 1)[1]
			_profile = profile_value != "0"
		elif arg.begins_with("--perf-path="):
			_perf_path = arg.split("=", true, 1)[1]
		elif arg.begins_with("--goods-diag="):
			# G1: lista de bens a vigiar (ex.: chips,microchips). Só medição.
			for raw_id in arg.split("=", true, 1)[1].split(",", false):
				var good_id := raw_id.strip_edges()
				if not good_id.is_empty():
					_goods_diag_ids.append(good_id)
	if _control_path.is_empty() and OS.get_environment("OGS_C1_CONTROL") != "":
		_control_path = OS.get_environment("OGS_C1_CONTROL")
	# R6a Leva 3: só `legacy` desvia do default; qualquer outro valor é `v2`.
	if _food_gate_mode != "legacy":
		if _food_gate_mode != "v2":
			push_warning("[c1] --food-gate=%s desconhecido; usando v2"
				% _food_gate_mode)
		_food_gate_mode = "v2"
	# R5b (N10): `maslow` exige `cohorts`; o braço A/B liga os dois juntos e,
	# quando as curvas não vieram na linha de comando, usa as DECLARADAS.
	if _people_maslow_on:
		_people_cohorts_on = true
		_people_cohorts_set = true
		if _maslow_elasticity.size() != 3:
			_maslow_elasticity = PackedFloat64Array(
				MASLOW_ELASTICITY_DECLARED)
		if _maslow_income_exponent.size() != 3:
			_maslow_income_exponent = PackedFloat64Array(
				MASLOW_INCOME_EXPONENT_DECLARED)
	# R5c (N10): `tfr` também exige coortes (mulheres férteis são as células).
	if _people_tfr_on:
		_people_cohorts_on = true
		_people_cohorts_set = true
	# R5d (N10): `employment` tambem exige coortes (o emprego e' por celula).
	if _people_employment_on:
		_people_cohorts_on = true
		_people_cohorts_set = true
	# R5e (N10): `education` tambem exige coortes. O default do braco ON e'
	# o D1 (barro_lee); `--people-education-seed=none` testa o legado.
	if _edu_floor_off or _edu_parametric_mix:
		if _people_education_set and not _people_education_on:
			push_error("[c1] --edu-floor-off/--edu-parametric-mix exigem "
				+ "people.education ON (nao use --people-education=0)")
		# Os dois bracos de diagnostico SAO educacao ON: forca a flag e o D1.
		_people_education_on = true
		_people_education_set = true
		_people_education_seed = "barro_lee"
		_people_education_seed_set = true
	if _people_education_on:
		_people_cohorts_on = true
		_people_cohorts_set = true
		if not _people_education_seed_set:
			_people_education_seed = "barro_lee"
	# R5f (N10): `migration` tambem exige coortes (o fluxo e' por celula).
	if _people_migration_on:
		_people_cohorts_on = true
		_people_cohorts_set = true
	_run()


## PARTE E (D-116) — linha do dia de energia (agregados do mundo).
func _power_sample(day: int, power: Dictionary) -> Dictionary:
	var nations: Dictionary = power.get("nations", {})
	var by_building: Dictionary = power.get("by_building", {})
	var grids := 0
	var connected := 0
	var partial := 0
	var isolated := 0
	for tag: Variant in nations:
		var row: Dictionary = nations[tag]
		if not bool(row.get("exists", false)):
			continue
		grids += 1
		connected += int(row.get("connected", 0))
		partial += int(row.get("partial", 0))
		isolated += int(row.get("isolated", 0))
	return {
		"day": day,
		"price": float(power.get("average_price", 0.0)),
		"tariff": float(power.get("average_tariff", 0.0)),
		"served_ratio": float(power.get("served_ratio", 0.0)),
		"demand_mwh": float(power.get("demand_mwh", 0.0)),
		"served_mwh": float(power.get("served_mwh", 0.0)),
		"rationing_cities": int(power.get("rationing_cities", 0)),
		"max_ration_days": int(power.get("max_ration_days", 0)),
		"loss_pct": float(power.get("loss_pct", 0.0)),
		"interconnect_flow_mwh": float(power.get("interconnect_flow_mwh", 0.0)),
		"interconnect_value": float(power.get("interconnect_value", 0.0)),
		"grids": grids,
		"connected": connected,
		"partial": partial,
		"isolated": isolated,
		# T1: -1 no braco OFF (sem `by_building`); ON traz o fisico do dia.
		"physical_plan_mwh": float(
			by_building.get("physical_plan_mwh", -1.0)),
	}


## Fração simulada por nação (D-116): população simulada ÷ população exibida da
## região modelada, com o mesmo clamp [0,1] de `sim/power.cpp`. Parque, demanda
## e capacidade de linha são multiplicados por ela; publicá-la ao lado do
## servido deixa o diagnóstico auditável (déficit × fração simulada).
func _nation_scale(sim: Object) -> Dictionary:
	var sim_pop: Dictionary = {}
	var shown_pop: Dictionary = {}
	var status: Dictionary = sim.get_status()
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		var pop := float(city_row.get("population", 0.0))
		var sim_p := float(city_row.get("simulation_population", 0.0))
		if tag.is_empty() or pop <= 0.0 or sim_p <= 0.0:
			continue
		sim_pop[tag] = float(sim_pop.get(tag, 0.0)) + sim_p
		shown_pop[tag] = float(shown_pop.get(tag, 0.0)) + pop
	var out: Dictionary = {}
	for tag: Variant in sim_pop:
		var shown := float(shown_pop.get(tag, 0.0))
		out[tag] = clampf(float(sim_pop[tag]) / shown, 0.0, 1.0) \
			if shown > 0.0 else 1.0
	return out


## PARTE E (D-116) — digest do ano: preço médio ponderado pelo servido, % de
## demanda servida, racionamento (pico e nações no fecho), conexão por cidade e
## geração por fonte. O top 5 por demanda vem com a capacidade da matriz Ember
## (dado de E1) ao lado — capacidade não é geração, a comparação é declarada.
func _power_digest(sim, samples: Array) -> Dictionary:
	if samples.is_empty():
		return {"ready": false}
	var demand := 0.0
	var served := 0.0
	var bill := 0.0
	var max_ration := 0
	var days_rationing := 0
	var min_ratio := 1.0
	for row: Dictionary in samples:
		demand += float(row.get("demand_mwh", 0.0))
		served += float(row.get("served_mwh", 0.0))
		bill += float(row.get("price", 0.0)) * float(row.get("served_mwh", 0.0))
		max_ration = maxi(max_ration, int(row.get("rationing_cities", 0)))
		if int(row.get("rationing_cities", 0)) > 0:
			days_rationing += 1
		min_ratio = minf(min_ratio, float(row.get("served_ratio", 1.0)))
	var final: Dictionary = sim.get_power_status()
	var nations: Dictionary = final.get("nations", {})
	var grids := 0
	var connected := 0
	var partial := 0
	var isolated := 0
	var rationing: Array = []
	var by_nation: Array = []
	for tag: Variant in nations:
		var row2: Dictionary = nations[tag]
		if not bool(row2.get("exists", false)):
			continue
		grids += 1
		connected += int(row2.get("connected", 0))
		partial += int(row2.get("partial", 0))
		isolated += int(row2.get("isolated", 0))
		by_nation.append({
			"nation": String(tag),
			"price": float(row2.get("price", 0.0)),
			"demand_mwh": float(row2.get("demand_mwh", 0.0)),
			"served_mwh": float(row2.get("served_mwh", 0.0)),
			"served_ratio": float(row2.get("served_ratio", 0.0)),
			"ration_days": int(row2.get("ration_days", 0)),
			"connected": int(row2.get("connected", 0)),
			"partial": int(row2.get("partial", 0)),
			"isolated": int(row2.get("isolated", 0)),
			"import_mwh": float(row2.get("import_mwh", 0.0)),
			"export_mwh": float(row2.get("export_mwh", 0.0)),
			"import_value": float(row2.get("import_value", 0.0)),
			"export_value": float(row2.get("export_value", 0.0)),
			"interconnect_count": int(row2.get("interconnect_count", 0)),
			"generation_mwh_by_fuel": row2.get("generation_mwh_by_fuel", {}),
		})
		if float(row2.get("served_ratio", 1.0)) < 0.995:
			rationing.append(String(tag))
	rationing.sort()
	by_nation.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["served_mwh"]) > float(b["served_mwh"]))
	# Âncora nacional (D-116): o dado Ember do ano-base ao lado do modelo, para
	# cada nação com rede. Sem isso o JSON não permite separar importador real
	# de déficit de capacidade/dado.
	var anchors: Dictionary = _ember_demand()
	var ember: Dictionary = _ember_capacity()
	# Fração simulada por nação (D-116): a MESMA razão que `sim/power.cpp` usa
	# para escalar parque, demanda e linhas (população simulada ÷ população
	# exibida da região modelada). Publicada para o diagnóstico ser auditável:
	# sem ela não se separa "déficit" de "fração simulada".
	var scale_rows: Dictionary = _nation_scale(sim)
	var span_days := float(maxi(1, samples.size()))
	for row5: Dictionary in by_nation:
		var tag5 := String(row5["nation"])
		var anchor: Variant = anchors.get(tag5, null)
		if typeof(anchor) == TYPE_DICTIONARY:
			var ember_row: Dictionary = anchor
			row5["ember_year"] = int(ember_row.get("year", 0))
			row5["ember_demand_twh"] = ember_row.get("demand_twh")
			row5["ember_generation_twh"] = ember_row.get("total_generation_twh")
			row5["ember_net_imports_twh"] = ember_row.get("net_imports_twh")
			row5["ember_low_coverage"] = bool(
				ember_row.get("low_coverage", false))
			row5["ember_has_national_capacity"] = bool(
				ember_row.get("has_national_capacity", false))
		var cap: Variant = ember.get(tag5, null)
		if typeof(cap) == TYPE_DICTIONARY:
			var cap_row: Dictionary = cap
			row5["ember_capacity_year"] = int(cap_row.get("year", 0))
			row5["ember_total_mw"] = float(cap_row.get("total_mw", 0.0))
			row5["ember_by_source"] = cap_row.get("by_source", {})
		# Escala e comparação na unidade do modelo (D-116): a Ember do ano-base
		# entra multiplicada pela fração simulada, a mesma do parque e da
		# demanda. Sem isso, "servido baixo" e "fração simulada baixa" se
		# confundem — foi o que aconteceu no QA t82 (32-35% era o fator de
		# capacidade do parque, não a fração servida).
		var row_scale := float(scale_rows.get(tag5, 1.0))
		row5["model_scale"] = row_scale
		var gen5: Variant = row5.get("ember_generation_twh")
		if typeof(gen5) == TYPE_FLOAT or typeof(gen5) == TYPE_INT:
			var gen_model := float(gen5) * 1000000.0 * row_scale
			row5["ember_generation_mwh_model"] = gen_model
			row5["served_vs_ember_generation"] = (
				float(row5["served_mwh"]) * span_days / gen_model) \
				if gen_model > 0.0 else 0.0
		var dem5: Variant = row5.get("ember_demand_twh")
		if typeof(dem5) == TYPE_FLOAT or typeof(dem5) == TYPE_INT:
			var dem_model := float(dem5) * 1000000.0 * row_scale / 365.0
			row5["demand_vs_ember_demand"] = (
				float(row5["demand_mwh"]) / dem_model) \
				if dem_model > 0.0 else 0.0
	var top: Array = by_nation.slice(0, 5)
	var city_total := connected + partial + isolated
	# Custo de energia da indústria por unidade de valor: as cidades com
	# planta industrial do bootstrap expõem o repasse ao preço.
	var cost_rows: Array = []
	var city_rows: Dictionary = final.get("cities", {})
	for cid: Variant in city_rows:
		var row4: Dictionary = city_rows[cid]
		var per_value := float(row4.get("power_cost_per_value", 0.0))
		if per_value > 0.0:
			cost_rows.append({
				"city": String(cid),
				"nation": String(row4.get("nation", "")),
				"per_value": per_value,
				"cost": float(row4.get("power_cost_industry", 0.0)),
				"price": float(row4.get("price", 0.0)),
				"served_mwh": float(row4.get("served_mwh", 0.0)),
			})
	cost_rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["per_value"]) > float(b["per_value"]))
	# E5 (D-117): importadores do dia (modelo) x importador Ember do ano-base,
	# e a separação do racionamento entre importadores reais e o resto.
	#
	# ATENÇÃO (bug do runner, corrigido): `import_mwh`/`export_mwh` da rede são
	# ACUMULADOS no ano por `power.cpp` (não são resetados no laço diário), então
	# a média em MW é `mwh / (days * 24)` — dividir por 24 infla 365×. A demanda
	# diária da rede, essa sim, vem do dia: o total anual é `demand_mwh * days`.
	var days := maxi(1, samples.size())
	var annual_demand := 0.0
	for row_dem: Dictionary in by_nation:
		annual_demand += float(row_dem.get("demand_mwh", 0.0)) * float(days)
	var importers: Array = []
	var ration_importers: Array = []
	var ration_others: Array = []
	var imported_total := 0.0
	for row6: Dictionary in by_nation:
		var tag6 := String(row6["nation"])
		var imported := float(row6.get("import_mwh", 0.0))
		var exported := float(row6.get("export_mwh", 0.0))
		imported_total += imported
		var ember_net6: Variant = row6.get("ember_net_imports_twh")
		var ember_mw: Variant = null
		if typeof(ember_net6) == TYPE_FLOAT or typeof(ember_net6) == TYPE_INT:
			ember_mw = float(ember_net6) * 1000000.0 / 8760.0
		if imported > 0.0:
			importers.append({
				"nation": tag6,
				"import_mwh": imported,
				"export_mwh": exported,
				"import_value": float(row6.get("import_value", 0.0)),
				"ember_net_imports_twh": ember_net6,
				"served_ratio": float(row6.get("served_ratio", 0.0)),
				"import_mw": imported / (24.0 * float(days)),
				"export_mw": exported / (24.0 * float(days)),
				"import_share": imported / annual_demand if annual_demand > 0.0 else 0.0,
				"ember_import_mw": ember_mw,
			})
		if rationing.has(tag6):
			var is_importer := ember_mw != null and float(ember_mw) > 0.0
			if is_importer:
				ration_importers.append(tag6)
			else:
				ration_others.append(tag6)
	importers.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["import_mwh"]) > float(b["import_mwh"]))
	# T1 da energia por predio: serie do fisico planejado. No braco OFF as
	# amostras trazem -1 (sem `by_building`) e nada e' inventado.
	var physical_first := -1.0
	var physical_max := 0.0
	for row_physical: Dictionary in samples:
		var physical := float(row_physical.get("physical_plan_mwh", -1.0))
		if physical < 0.0:
			continue
		if physical_first < 0.0:
			physical_first = physical
		physical_max = maxf(physical_max, physical)
	var final_by_building: Dictionary = final.get("by_building", {})
	var digest := {
		"ready": true,
		"days": samples.size(),
		# D-118: âncora salário-dia -> XGS derivada do mundo no seed e os
		# limites efetivos da regra (o JSON continua em salário-dia).
		"salary_day_xgs": float(final.get("salary_day_xgs", 0.0)),
		"price_floor": float(final.get("price_floor", 0.0)),
		"price_ceiling": float(final.get("price_ceiling", 0.0)),
		"average_price": bill / served if served > 0.0 else 0.0,
		"average_tariff": float(final.get("average_tariff", 0.0)),
		"served_ratio": served / demand if demand > 0.0 else 1.0,
		"min_served_ratio": min_ratio,
		"days_with_rationing": days_rationing,
		"max_rationing_cities": max_ration,
		"rationing_nations": rationing,
		"rationing_importers": ration_importers,
		"rationing_others": ration_others,
		"nations_detail": by_nation,
		"grids": grids,
		"connected_cities": connected,
		"partial_cities": partial,
		"isolated_cities": isolated,
		"connected_share": float(connected) / float(city_total) if city_total > 0 else 0.0,
		"loss_pct": float(final.get("loss_pct", 0.0)),
		"installed_mw_by_fuel": final.get("installed_mw_by_fuel", {}),
		"generation_mwh_by_fuel": final.get("generation_mwh_by_fuel", {}),
		# T1 da energia por predio: o nucleo so' publica `by_building` com a
		# flag `power_bybuilding` ON. No OFF a chave NAO entra no JSON
		# ("ausencia declarada"; c1 do gate) e o hash da trajetoria nao muda
		# (o digest nao le este bloco).
		# T1: d0 (antes do 1o tick), d1 (1a amostra), fecho e maximo da serie.
		# -1 = flag OFF (ausencia declarada; nao se inventa 0 como medicao).
		"physical_plan_mwh_day0": _power_day0_physical,
		"physical_plan_mwh_first_day": physical_first,
		"physical_plan_mwh_last_day": float(
			final_by_building.get("physical_plan_mwh", -1.0)),
		"physical_plan_mwh_max_day": physical_max,
		# Leva P (etapa 1): consumo de combustivel do dia por fonte (t), taxa
		# em t/MWh e o fallback de importacao. O status so' publica a chave com
		# `power_fuel` ON (no OFF os mapas ficam vazios, sem chave nova no jogo).
		"fuel": final.get("fuel", {}),
		"fuel_import_t": float(final.get("fuel_import_t", 0.0)),
		"fuel_consumed_t": float(final.get("fuel_consumed_t", 0.0)),
		# Caixa agregado do setor elétrico: se o preço recupera o custo marginal,
		# ele não drena; se a escala do preço fosse cortada, este caixa/razão de
		# pagamento cairia (evidência de que preço ≠ amortecedor).
		"power_cash": float(final.get("cash", 0.0)),
		"demand_mwh": float(final.get("demand_mwh", 0.0)),
		"served_mwh": float(final.get("served_mwh", 0.0)),
		"interconnect_links": int(final.get("interconnect_links", 0)),
		"interconnect_flow_mwh": float(final.get("interconnect_flow_mwh", 0.0)),
		"interconnect_sent_mwh": float(final.get("interconnect_sent_mwh", 0.0)),
		"interconnect_value": float(final.get("interconnect_value", 0.0)),
		# Média anual (o `demand_mwh` do fecho é diário; o ledger de comércio é
		# anual). `import_share` = importado no ano / demanda do ano.
		"annual_demand_mwh": annual_demand,
		"annual_import_mwh": imported_total,
		"import_share": imported_total / annual_demand if annual_demand > 0.0 else 0.0,
		"top10_importers": importers.slice(0, 10),
		"top5_by_served": top,
		"industry_cost_top": cost_rows.slice(0, 8),
		"ember_top5_capacity": _ember_top5(),
	}
	# T2 da energia por predio: retrato por cidade (ancora, bloco alocado,
	# fisico, razao de composicao, referencia e fator elastico) SO' com a flag
	# ON. No OFF a chave nao existe e o JSON continua o de antes.
	if final.has("by_building"):
		digest["by_building"] = final_by_building
	if not final_by_building.is_empty():
		digest["cities"] = final.get("cities", {})
	# B1 (`power_fuel` ON): caixa proprio das usinas. O status so' publica a
	# chave com a flag ON; no OFF o JSON fica igual ao anterior (ausencia
	# declarada) e o hash da trajetoria nao depende deste bloco.
	if final.has("plant_cash"):
		digest["plant_cash"] = float(final.get("plant_cash", 0.0))
		digest["plant_cash_positive"] = int(
			final.get("plant_cash_positive", 0))
		digest["plant_cash_by_fuel"] = final.get(
			"plant_cash_by_fuel", {})
		digest["cost_unpaid"] = float(final.get("cost_unpaid", 0.0))
	return digest


func _ember_capacity() -> Dictionary:
	const PATH := "res://data/definitions/energy/national_capacity.json"
	if not FileAccess.file_exists(PATH):
		return {}
	var data: Variant = _load(PATH)
	if typeof(data) != TYPE_DICTIONARY:
		return {}
	var nations: Variant = (data as Dictionary).get("nations", {})
	return nations if typeof(nations) == TYPE_DICTIONARY else {}


func _ember_demand() -> Dictionary:
	const PATH := "res://data/definitions/energy/national_demand.json"
	var data: Variant = _load(PATH)
	if typeof(data) != TYPE_DICTIONARY:
		return {}
	var nations: Variant = (data as Dictionary).get("by_nation", {})
	return nations if typeof(nations) == TYPE_DICTIONARY else {}


func _ember_top5() -> Array:
	const PATH := "res://data/definitions/energy/national_capacity.json"
	var data: Variant = _load(PATH)
	if typeof(data) != TYPE_DICTIONARY:
		return []
	var top: Variant = (data as Dictionary).get("top_by_total_mw", [])
	return top if typeof(top) == TYPE_ARRAY else []


func _load(path: String) -> Variant:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return null
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data


## R5b: lê uma trinca "a,b,c" das curvas declaradas (vazia se inválida).
func _parse_triplet(text: String) -> PackedFloat64Array:
	var out := PackedFloat64Array()
	var parts := text.split(",", false)
	if parts.size() != 3:
		return out
	for part in parts:
		out.append(float(part.strip_edges()))
	return out


## Merge profundo de dicionários (override de laboratório sobre o JSON base).
func _merge_dict(base: Dictionary, extra: Dictionary) -> void:
	for key: Variant in extra:
		var value: Variant = extra[key]
		if value is Dictionary and base.get(key) is Dictionary:
			_merge_dict(base[key], value)
		else:
			base[key] = value


## ESCALA §17.13/B1: espelha o predicado do autoload (`economy.gd`) para
## escolher o arquivo de portos. A flag efetiva exige `ports_day0` +
## `day0_realistic` + o combo (services_demand + informality_endogenous +
## investment_endogenous). Sem override vale o `rework.json`.
func _effective_ports_day0() -> bool:
	var raw := _ports_day0_on
	var day0 := _day0_realistic_on
	var services := _services_demand_on
	var informality := _informality_endogenous_on
	var investment := _investment_endogenous_on
	if not _ports_day0_set or not _day0_realistic_set \
			or not _services_demand_set or not _informality_endogenous_set \
			or not _investment_endogenous_set:
		var defaults: Dictionary = {}
		var loaded: Variant = _load(REWORK_PATH)
		if loaded is Dictionary:
			defaults = loaded
		if not _ports_day0_set:
			raw = bool(defaults.get("ports_day0", false))
		if not _day0_realistic_set:
			day0 = bool(defaults.get("day0_realistic", false))
		if not _services_demand_set:
			services = bool(defaults.get("services_demand", false))
		if not _informality_endogenous_set:
			informality = bool(defaults.get(
				"informality_endogenous", false))
		if not _investment_endogenous_set:
			var value: Variant = defaults.get(
				"investment_endogenous", false)
			if value is Dictionary:
				investment = bool((value as Dictionary).get("on", false))
			else:
				investment = bool(value)
	return raw and day0 and services and informality and investment


## Lê o seed dos portos: o sintético (OFF) ou o arquivo real (ON), com o
## fallback sintético declarado se o arquivo real faltar.
func _load_ports_seed() -> Array:
	var path := PORTS_2026_PATH if _effective_ports_day0() else PORTS_PATH
	var data: Variant = _load(path)
	var ports: Array = []
	if data is Dictionary:
		var block: Variant = (data as Dictionary).get("ports", [])
		if block is Array:
			ports = block
	elif data is Array:
		ports = data
	if ports.is_empty() and path != PORTS_PATH:
		push_error("[c1] ports_day0 ON mas %s ausente/invalido; usando o seed sintetico (declarado)" % path)
		ports = _load(PORTS_PATH)
	return ports


func _make_world() -> Object:
	var cities: Array = _load(CITIES_PATH)
	var ports: Array = _load_ports_seed()
	var buildings: Array = _load(BUILDINGS_PATH)
	var goods: Array = _load(GOODS_PATH)
	if cities.is_empty() or goods.is_empty():
		print("[c1] FALHA: cenário vazio")
		return null
	RegionDataScript.attach(cities)
	var sim = EconomySim.new()
	sim.set_goods(goods)
	sim.set_recipes(_load(RECIPES_PATH))
	# D-125: parâmetros da eficiência de produção (mesma ordem do autoload).
	if sim.has_method("set_efficiency_params"):
		var efficiency: Variant = _load(EFFICIENCY_PATH)
		if efficiency is Dictionary:
			var params: Dictionary = efficiency
			if not _eff_override_path.is_empty():
				var override: Variant = _load(_eff_override_path)
				if override is Dictionary:
					_merge_dict(params, override)
				else:
					print("[c1] FALHA: override de eficiência ilegível: "
						+ _eff_override_path)
					return null
			sim.set_efficiency_params(params)
	# D-126: sobrevivência em crise (demissão, crédito de giro, liquidação,
	# hibernação, leilão e área). Antes do mundo, como no autoload. Só medição:
	# os contadores do fecho vão para o JSON de saída.
	if sim.has_method("set_crisis_params"):
		var crisis: Variant = _load(CRISIS_PATH)
		if crisis is Dictionary:
			var params: Dictionary = crisis
			if not _crisis_on:
				params["enabled"] = 0.0
			sim.set_crisis_params(params)
	# D-131 (fase A): cérebro econômico da IA. O JSON commitado vem com
	# enabled=false; a flag de laboratório só troca esse booleano nesta rodada.
	if sim.has_method("set_ai_brain_params"):
		var brain: Variant = _load(AI_BRAIN_PATH)
		if brain is Dictionary:
			var brain_params: Dictionary = brain.duplicate(true)
			if not _brain_override_path.is_empty():
				var override: Variant = _load(_brain_override_path)
				if override is Dictionary:
					_merge_dict(brain_params, override)
					print("[c1] G2 override do cerebro: " + _brain_override_path)
				else:
					print("[c1] FALHA: override do cerebro ilegivel: "
						+ _brain_override_path)
					return null
			if _ai_brain_set:
				brain_params["enabled"] = 1.0 if _ai_brain_on else 0.0
			sim.set_ai_brain_params(brain_params)
			print("[c1] D-131 cérebro da IA: enabled=%s"
				% ["1" if float(brain_params.get("enabled", 0.0)) > 0.5 else "0"])
	sim.set_needs(_load(NEEDS_PATH))
	# G2: semente industrial por produtores reais (mesma ordem do autoload).
	# R1a: caixa unico regional antes do mundo (mesma ordem do autoload).
	if sim.has_method("set_rework_params"):
		var rework: Variant = _load(REWORK_PATH)
		if rework is Dictionary:
			var rework_params: Dictionary = rework
			if _regional_cash_set or _external_subceiling_set:
				var block: Dictionary = rework_params.get("regional_cash", {})
				if _regional_cash_set:
					block["enabled"] = _regional_cash_on
				if _external_subceiling_set:
					block["external_subceiling"] = _external_subceiling
				rework_params["regional_cash"] = block
			if _national_treasury_set:
				var treasury_block: Dictionary = rework_params.get(
					"national_treasury", {})
				treasury_block["enabled"] = _national_treasury_on
				rework_params["national_treasury"] = treasury_block
			if _firms_own_cash_set:
				var firms_block: Dictionary = rework_params.get(
					"firms_own_cash", {})
				firms_block["enabled"] = _firms_own_cash_on
				rework_params["firms_own_cash"] = firms_block
			# Leva P (etapa 1): `power_fuel` e' laboratorio (default OFF no
			# rework.json ate' o gate de 90 d e o aceite do dono).
			if _power_fuel_set:
				var power_block: Dictionary = rework_params.get(
					"power_fuel", {})
				power_block["enabled"] = _power_fuel_on
				rework_params["power_fuel"] = power_block
			# Usinas privadas: depende de `power_fuel`; sem override vale o
			# rework.json (default OFF, nenhum campo novo).
			if _private_plants_set:
				var plants_block: Dictionary = rework_params.get(
					"private_plants", {})
				plants_block["enabled"] = _private_plants_on
				rework_params["private_plants"] = plants_block
			# T1 da energia por predio: medicao do status, sem tick. O braco
			# OFF continua sem a chave; ON so' acrescenta `by_building`.
			if _power_building_set:
				var pb_block: Dictionary = rework_params.get(
					"power_bybuilding", {})
				pb_block["enabled"] = _power_building_on
				rework_params["power_bybuilding"] = pb_block
			# R2a (rework.banks): A/B do capital/depositos. Sem override vale o
			# rework.json (default do jogo = LIGADO desde o merge do R2).
			if _banks_set or _banks_capital_set or _banks_deposits_set \
					or _banks_resolution_set or _banks_seed_set:
				var banks_block: Dictionary = rework_params.get("banks", {})
				if _banks_set:
					banks_block["enabled"] = _banks_on
				if _banks_capital_set:
					banks_block["capital"] = _banks_capital_on
				if _banks_deposits_set:
					banks_block["deposits"] = _banks_deposits_on
				if _banks_resolution_set:
					banks_block["resolution"] = _banks_resolution_on
				if _banks_seed_set:
					var seed_block: Dictionary = banks_block.get("seed", {})
					seed_block["enabled"] = _banks_seed_on
					banks_block["seed"] = seed_block
				rework_params["banks"] = banks_block
			if _national_layer_set or _freight_owner_set \
					or _world_trade_set or _transport_return_frac_set \
					or _services_grant_set or _grant_sunset_set \
					or _bop_set or _b2b_set:
				var external_block: Dictionary = rework_params.get(
					"external", {})
				if _national_layer_set:
					external_block["national_layer"] = _national_layer_on
				if _freight_owner_set:
					external_block["freight_owner"] = _freight_owner_on
				if _world_trade_set:
					external_block["world_trade"] = _world_trade_on
				if _transport_return_frac_set:
					external_block["transport_cash_return_daily_frac"] = \
						_transport_return_frac
				# R3d: servicos com comprador real + tetos da renda externa.
				if _services_grant_set:
					external_block["services_grant"] = _services_grant_on
				if _grant_sunset_set:
					external_block["grant_sunset"] = _grant_sunset_on
				if _bop_set:
					external_block["bop"] = _bop_on
				# ESCALA §19.13: canal de fluxo B2B (composição das camadas).
				if _b2b_set:
					external_block["b2b_v1"] = _b2b_on
				rework_params["external"] = external_block
			# R4a/R4c1: piso = custo variavel. Desde o R4c1 o rework.json do
			# jogo liga `floor_cost` no default; o override `--prices-floor`
			# liga/desliga so nesta rodada (o combo tudo-false usa =0).
			if _prices_floor_set or _prices_arbitrage_set \
					or _prices_arb_sell_set:
				var prices_block: Dictionary = rework_params.get("prices", {})
				if _prices_floor_set:
					prices_block["floor_cost"] = _prices_floor_on
				if _prices_arbitrage_set:
					prices_block["arbitrage"] = _prices_arbitrage_on
				if _prices_arb_sell_set:
					prices_block["arb_sell"] = _prices_arb_sell_on
				rework_params["prices"] = prices_block
			# R6a (rework.basket_split): A/B da reparticao da cesta. Sem
			# override vale o rework.json (default ON desde o flip R6a).
			if _basket_split_set:
				rework_params["basket_split"] = _basket_split_on
			# R6b (rework.services_demand): A/B dos servicos por demanda. Sem
			# override vale o rework.json (default OFF; flip proibido).
			if _services_demand_set:
				rework_params["services_demand"] = _services_demand_on
			# R6c (rework.informality_endogenous): A/B do absorvedor informal.
			# A curva só é sobrescrita quando pedida (sensibilidade declarada).
			if _informality_endogenous_set:
				rework_params["informality_endogenous"] = \
					_informality_endogenous_on
			# R6d (rework.underemployment): A/B do subemprego D4. Sem override
			# vale o rework.json (default OFF; flip proibido nesta leva).
			if _underemployment_set:
				rework_params["underemployment"] = _underemployment_on
			# FB b1: investimento endogeno em SERVICOS. Sem override vale o
			# rework.json (default FALSE; sem flip nesta leva).
			if _investment_endogenous_set:
				rework_params["investment_endogenous"] = \
					_investment_endogenous_on
			if _investment_industry_set:
				rework_params["investment_endogenous_industry"] = \
					_investment_industry_on
			# R7.2: mercado de moradia (preco derivado na leitura/status).
			if _housing_market_set:
				rework_params["housing_market"] = _housing_market_on
			# R7.1: historico de credito do tomador (rating A-CCC).
			if _housing_rating_set:
				rework_params["housing_rating"] = _housing_rating_on
			# R7.3: perfil hipotecario (exige rating E market ON).
			if _housing_credit_set:
				rework_params["housing_credit"] = _housing_credit_on
			# R7.4: construcao recalibrada (exige market E credit ON).
			if _housing_supply_set:
				rework_params["housing_supply"] = _housing_supply_on
			# R8.0: diagnostico SO LEITURA da frota real x derivada (zero
			# regra; ON so' publica o bloco aditivo no status).
			if _fleet_diag_set:
				rework_params["fleet_diag"] = _fleet_diag_on
			# R8.1: pool de frota com dono (migracao em sombra).
			if _fleet_entities_set:
				rework_params["fleet_entities"] = _fleet_entities_on
			# R8.2 etapa 1: frete pago ao dono da frota (exige
			# fleet_entities ON; o loader recusa sem ela).
			if _fleet_freight_set:
				rework_params["fleet_freight"] = _fleet_freight_on
			# R8.3 etapa 1 da instrucao: aquisicao a vista / baixa pelo
			# grupo dono (exige fleet_entities E fleet_freight ON).
			if _fleet_acquisition_set:
				rework_params["fleet_acquisition"] = _fleet_acquisition_on
			# R8.5 etapa 1 da instrucao: sinal de demanda de reposicao da
			# frota no potential_demand (exige fleet_acquisition ON).
			if _fleet_replacement_signal_set:
				rework_params["fleet_replacement_signal"] = \
					_fleet_replacement_signal_on
			# R8.6: semente dia-0 de veiculos + cadeia companheira (exige
			# day0_goods ON; sem override vale o rework.json, default FALSE).
			if _vehicle_seed_set:
				rework_params["vehicle_seed"] = _vehicle_seed_on
			# R8.7: semente minima tires+rubber + sinal 1 nivel (exige
			# day0_goods ON; sem override vale o rework.json, default FALSE).
			if _vehicle_inputs_set:
				rework_params["vehicle_inputs"] = _vehicle_inputs_on
			# R8.7: consumo pequeno de veiculos pelas pops.
			if _vehicle_pop_demand_set:
				rework_params["vehicle_pop_demand"] = \
					_vehicle_pop_demand_on
			# D-161: leva estrutural de alocacao do B2B (d/a/e).
			if _b2b_allocation_set:
				rework_params["b2b_allocation"] = _b2b_allocation_on
			# ESCALA leva 4: seed do dia 0 realista. Sem override vale o
			# rework.json (default FALSE; SEM flip nesta leva).
			if _day0_realistic_set:
				rework_params["day0_realistic"] = _day0_realistic_on
			if _service_tail_aggregate_set:
				rework_params["service_tail_aggregate"] = \
					_service_tail_aggregate_on
			# H5: re-ancora da comida pelo preco relativo (fator estatico).
			if _food_price_anchor_set:
				var food_block: Dictionary = rework_params.get(
					"food_price_anchor", {})
				food_block["enabled"] = _food_price_anchor_on
				food_block["factor"] = _food_price_anchor_factor
				food_block["k_min"] = 0.5
				rework_params["food_price_anchor"] = food_block
			# ESCALA §13.10/§13.11: re-âncora da cesta não-serviço.
			if _basket_reanchor_set:
				rework_params["basket_reanchor"] = _basket_reanchor_on
			# ESCALA §17 (G2/G5): seed da indústria de bens por valor.
			if _day0_goods_set:
				rework_params["day0_goods"] = _day0_goods_on
			# ESCALA §17.13/B1: seed dos portos reais.
			if _ports_day0_set:
				rework_params["ports_day0"] = _ports_day0_on
			# ESCALA §17.13/B2: teto por cais (bloco `external`).
			if _port_budget_set:
				var external_block: Dictionary = rework_params.get(
					"external", {})
				external_block["port_budget"] = _port_budget_on
				rework_params["external"] = external_block
			# Instrumentação (§13.10/§17, R6b): com o combo G4 ligado, vigia
			# os 16 bens finais por padrão (produção/venda/preço por
			# nação/dia) quando o operador não pediu uma lista explícita.
			# Só medição; nada do tick muda.
			if _basket_reanchor_on and _day0_goods_on \
					and _goods_diag_ids.is_empty():
				for good_id: String in GOODS_FINAL_DIAG:
					_goods_diag_ids.append(good_id)
			if _informality_curve == "slow":
				rework_params["informality_hazard_delay"] = 6.0
				rework_params["informality_hazard_slope"] = 0.03
				rework_params["informality_hazard_max"] = 0.30
			elif _informality_curve == "fast":
				rework_params["informality_hazard_delay"] = 0.0
				rework_params["informality_hazard_slope"] = 0.06
				rework_params["informality_hazard_max"] = 0.50
			# R5a (rework.people): A/B da estrutura de coortes. Sem override
			# vale o rework.json (bloco `people`; default compilado OFF).
			if _people_cohorts_set or _people_maslow_set or _people_tfr_set \
					or _people_employment_set or _people_education_set \
					or _people_migration_set \
					or _edu_floor_off or _edu_parametric_mix \
					or _people_match_rate >= 0.0 \
					or _people_separation_rate >= 0.0 \
					or _maslow_elasticity.size() == 3 \
					or _maslow_income_exponent.size() == 3:
				var people_block: Dictionary = rework_params.get(
					"people", {})
				if _people_cohorts_set:
					people_block["cohorts"] = _people_cohorts_on
				if _people_maslow_set:
					people_block["maslow"] = _people_maslow_on
				if _people_tfr_set:
					people_block["tfr"] = _people_tfr_on
				if _people_employment_set:
					people_block["employment"] = _people_employment_on
				if _people_education_set:
					people_block["education"] = _people_education_on
				if _people_migration_set:
					people_block["migration"] = _people_migration_on
				if _people_education_on or _people_education_seed_set:
					people_block["education_seed"] = _people_education_seed
				# R5e-QA (DIAGNOSTICO): bits so do laboratorio; o rework.json
				# do jogo nao os tem e o loader os deixa false.
				if _edu_floor_off:
					people_block["education_floor_off"] = true
				if _edu_parametric_mix:
					people_block["education_parametric_mix"] = true
				if _people_match_rate >= 0.0 \
						or _people_separation_rate >= 0.0:
					if _people_match_rate >= 0.0 \
							and _people_separation_rate >= 0.0:
						people_block["match_rate_month"] = _people_match_rate
						people_block["separation_rate_month"] = \
							_people_separation_rate
					else:
						push_error("[c1] --people-match-rate e "
							+ "--people-separation-rate exigem o par")
				if _maslow_elasticity.size() == 3:
					people_block["maslow_elasticity"] = [
						_maslow_elasticity[0], _maslow_elasticity[1],
						_maslow_elasticity[2]]
				if _maslow_income_exponent.size() == 3:
					people_block["maslow_income_exponent"] = [
						_maslow_income_exponent[0],
						_maslow_income_exponent[1],
						_maslow_income_exponent[2]]
				rework_params["people"] = people_block
			sim.set_rework_params(rework_params)
			print("[c1] R6a reparticao da cesta: basket_split=%s" % [
				"1" if bool(rework_params.get("basket_split", false)) else "0"])
			var power_fuel_read: Variant = rework_params.get(
				"power_fuel", {})
			var power_fuel_flag := false
			if power_fuel_read is Dictionary:
				power_fuel_flag = bool((power_fuel_read as Dictionary).get(
					"enabled", false))
			print("[c1] P usina: power_fuel=%s" % [
				"1" if power_fuel_flag else "0"])
			var pp_read: Variant = rework_params.get("private_plants", {})
			var pp_flag := false
			if pp_read is Dictionary:
				pp_flag = bool((pp_read as Dictionary).get("enabled", false))
			print("[c1] usinas privadas: private_plants=%s" % [
				"1" if pp_flag else "0"])
			var pb_read: Variant = rework_params.get("power_bybuilding", {})
			var pb_flag := false
			if pb_read is Dictionary:
				pb_flag = bool((pb_read as Dictionary).get("enabled", false))
			else:
				pb_flag = bool(pb_read)
			print("[c1] T1 energia por predio: power_bybuilding=%s" % [
				"1" if pb_flag else "0"])
			print("[c1] R6b servicos por demanda: services_demand=%s" % [
				"1" if bool(rework_params.get("services_demand", false)) else "0"])
			print("[c1] R6c informalidade endogena: informality_endogenous=%s curva=%s d0=%.2f slope=%.2f hmax=%.2f" % [
				"1" if bool(rework_params.get(
					"informality_endogenous", false)) else "0",
				_informality_curve,
				float(rework_params.get("informality_hazard_delay", 3.0)),
				float(rework_params.get("informality_hazard_slope", 0.04)),
				float(rework_params.get("informality_hazard_max", 0.40))])
			print("[c1] R6d subemprego D4: underemployment=%s" % [
				"1" if bool(rework_params.get(
					"underemployment", false)) else "0"])
			print("[c1] FB b1 investimento endogeno (servicos): investment_endogenous=%s" % [
				"1" if bool(rework_params.get(
					"investment_endogenous", false)) else "0"])
			print("[c1] FB b2 investimento industrial: investment_endogenous_industry=%s" % [
				"1" if bool(rework_params.get(
					"investment_endogenous_industry", false)) else "0"])
			print("[c1] ESCALA dia 0 realista: day0_realistic=%s" % [
				"1" if bool(rework_params.get(
					"day0_realistic", false)) else "0"])
			print("[c1] D-MEM-03 cauda de servicos agregada: service_tail_aggregate=%s" % [
				"1" if bool(rework_params.get(
					"service_tail_aggregate", false)) else "0"])
			print("[c1] ESCALA re-ancora da cesta: basket_reanchor=%s" % [
				"1" if bool(rework_params.get(
					"basket_reanchor", false)) else "0"])
			print("[c1] ESCALA industria de bens: day0_goods=%s" % [
				"1" if bool(rework_params.get(
					"day0_goods", false)) else "0"])
			print("[c1] R8.6 semente de veiculos: vehicle_seed=%s" % [
				"1" if bool(rework_params.get(
					"vehicle_seed", false)) else "0"])
			print("[c1] R8.7 insumos/pop: vehicle_inputs=%s vehicle_pop_demand=%s" % [
				"1" if bool(rework_params.get(
					"vehicle_inputs", false)) else "0",
				"1" if bool(rework_params.get(
					"vehicle_pop_demand", false)) else "0"])
			print("[c1] D-161 alocacao B2B: b2b_allocation=%s" % [
				"1" if bool(rework_params.get(
					"b2b_allocation", false)) else "0"])
			print("[c1] ESCALA portos reais: ports_day0=%s" % [
				"1" if bool(rework_params.get(
					"ports_day0", false)) else "0"])
			var external_cfg: Dictionary = rework_params.get("external", {})
			print("[c1] ESCALA teto por cais: port_budget=%s" % [
				"1" if bool(external_cfg.get(
					"port_budget", false)) else "0"])
			var anchor: Dictionary = rework_params.get(
				"food_price_anchor", {})
			print("[c1] H5 ancora da comida: enabled=%s fator=%.4f k_min=%.2f" % [
				"1" if bool(anchor.get("enabled", false)) else "0",
				float(anchor.get("factor", 1.0)),
				float(anchor.get("k_min", 0.5))])
			var rc: Dictionary = rework_params.get("regional_cash", {})
			print("[c1] R1a caixa unico regional: enabled=%s sub-teto=%s" % [
				"1" if bool(rc.get("enabled", false)) else "0",
				String(rc.get("external_subceiling", "off"))])
			var nt: Dictionary = rework_params.get("national_treasury", {})
			print("[c1] R1b Tesouro nacional: enabled=%s" % [
				"1" if bool(nt.get("enabled", false)) else "0"])
			var fc: Dictionary = rework_params.get("firms_own_cash", {})
			print("[c1] R1c empresas no caixa proprio: enabled=%s" % [
				"1" if bool(fc.get("enabled", false)) else "0"])
			var banks_cfg: Dictionary = rework_params.get("banks", {})
			print("[c1] R2a bancos: enabled=%s capital=%s depositos=%s resolucao=%s"
				% ["1" if bool(banks_cfg.get("enabled", false)) else "0",
				"1" if bool(banks_cfg.get("capital", false)) else "0",
				"1" if bool(banks_cfg.get("deposits", false)) else "0",
				"1" if bool(banks_cfg.get("resolution",
					banks_cfg.get("deposits", false))) else "0"])
			var ext_cfg: Dictionary = rework_params.get("external", {})
			print("[c1] R3a camada nacional: national_layer=%s"
				% ["1" if bool(ext_cfg.get("national_layer", false)) else "0"])
			print("[c1] R3b frete ao dono: freight_owner=%s rampa_diaria=%.5f"
				% ["1" if bool(ext_cfg.get("freight_owner", false)) else "0",
				float(ext_cfg.get("transport_cash_return_daily_frac",
					0.005))])
			print("[c1] R3c comercio mundial: world_trade=%s"
				% ["1" if bool(ext_cfg.get("world_trade", false)) else "0"])
			print(("[c1] R3d servicos/renda externa: services_grant=%s "
				+ "grant_sunset=%s grant_share_cap=%.4f "
				+ "position_cap_multiple=%.2f")
				% ["1" if bool(ext_cfg.get("services_grant", false)) else "0",
				"1" if bool(ext_cfg.get("grant_sunset", false)) else "0",
				float(ext_cfg.get("grant_share_cap", 0.0025)),
				float(ext_cfg.get("position_cap_multiple", 1.0))])
			print("[c1] R3e BoP/fx_private: bop=%s"
				% ["1" if bool(ext_cfg.get("bop", false)) else "0"])
			print("[c1] ESCALA B2B: b2b_v1=%s"
				% ["1" if bool(ext_cfg.get("b2b_v1", false)) else "0"])
	if sim.has_method("set_bootstrap_industry"):
		var bootstrap: Variant = _load(_bootstrap_path)
		if bootstrap is Dictionary:
			var bootstrap_params: Dictionary = bootstrap
			if _bootstrap_set:
				bootstrap_params["enabled"] = _bootstrap_on
			sim.set_bootstrap_industry(bootstrap_params)
			print("[c1] G2 bootstrap industrial: enabled=%s"
				% ["1" if bool(bootstrap_params.get("enabled", false)) else "0"])
	# ESCALA §17 (G1/G5): dado de produção e split ICP do B_n. Definição
	# estática de boot; inerte no OFF e só lida com `day0_goods` ON.
	if sim.has_method("set_goods_production"):
		sim.set_goods_production(_load(GOODS_PRODUCTION_PATH))
	if sim.has_method("set_goods_consumption_shares"):
		sim.set_goods_consumption_shares(
			_load(GOODS_CONSUMPTION_SHARES_PATH))
	sim.set_services(_load(SERVICES_PATH))
	# C2c (D-108): regime real por moeda ANTES do carregamento das moedas.
	if sim.has_method("set_fx_regimes"):
		sim.set_fx_regimes(_load(FX_REGIMES_PATH))
	sim.set_currencies(_load(CURRENCIES_PATH))
	sim.set_sector_employment(_load(SECTOR_EMPLOYMENT_PATH))
	# ESCALA leva 4 (D-ESC-11/12): emprego setorial ILO 2026 e w_s convergido.
	# Carga inerte no OFF; com day0_realistic ON a ausencia e' defeito visivel
	# no proprio seed (no_data), nunca fallback mudo para 0,30 / 0,15.
	if sim.has_method("set_sector_employment_2026"):
		sim.set_sector_employment_2026(
			_load(SECTOR_EMPLOYMENT_2026_PATH))
	if sim.has_method("get_sector_employment_2026_info"):
		var info: Variant = sim.get_sector_employment_2026_info()
		if info is Dictionary:
			print("[c1] ESCALA emprego ILO 2026: %d nacoes" % [
				int((info as Dictionary).get("nations", 0))])
	if sim.has_method("set_service_wage_seed"):
		sim.set_service_wage_seed(_load(SERVICE_WAGE_SEED_PATH))
	if sim.has_method("get_service_wage_seed_info"):
		var wage_info: Variant = sim.get_service_wage_seed_info()
		if wage_info is Dictionary:
			print("[c1] ESCALA w_s medido: %d nacoes" % [
				int((wage_info as Dictionary).get("nations", 0))])
	sim.set_age_structure(_load(AGE_STRUCTURE_PATH))
	# R5a: estrutura de 8 faixas (definicao estatica; lida so' com a flag).
	if sim.has_method("set_age_structure8"):
		sim.set_age_structure8(_load(AGE_STRUCTURE_8_PATH))
	# R5c: mortalidade por faixa (WPP/D6); definicao estatica, so' lida com
	# `people.tfr` ON.
	if sim.has_method("set_mortality_by_age8"):
		var mortality: Variant = _load(MORTALITY_BY_AGE_PATH)
		if mortality is Dictionary:
			sim.set_mortality_by_age8(mortality)
			# R5c (fix do QA): prova visivel do boot. Sem a chave o D6 nao foi
			# carregado e o split de mortes cairia na duplicacao.
			var loaded := -1
			if sim.has_method("get_mortality_by_age8_info"):
				var info: Variant = sim.get_mortality_by_age8_info()
				if info is Dictionary:
					loaded = int((info as Dictionary).get("nations", 0))
			var expected := (mortality.get("nations", {}) as Dictionary).size()
			print("[c1] R5c D6 mortalidade: %d/%d nacoes" % [loaded, expected])
			if _people_tfr_on and loaded != expected:
				push_error("R5c: D6 incompleto (%d/%d) com TFR ON"
					% [loaded, expected])
	# R5e: escolaridade por faixa (D1). Definicao estatica, antes do mundo.
	if sim.has_method("set_education_attainment"):
		var education: Variant = _load(EDUCATION_ATTAINMENT_PATH)
		if education is Dictionary:
			sim.set_education_attainment(education)
			var edu_info: Dictionary = {}
			if sim.has_method("get_education_attainment_info"):
				var info: Variant = sim.get_education_attainment_info()
				if info is Dictionary:
					edu_info = info
			var expected_edu := (education.get("nations", {}) as Dictionary).size()
			# R5e-QA (fix do QA): a guarda anti-silencio confere a FONTE
			# declarada; sem `barro_lee` o D1 nao pode fingir que semeou.
			var source_text := String(education.get("source", ""))
			var source_ok := source_text.to_lower().contains("barro")
			print("[c1] R5e D1 escolaridade: %d/%d nacoes (status=%s, ano=%s, no_data=%s, fonte_ok=%s)"
				% [int(edu_info.get("nations", 0)), expected_edu,
				str(edu_info.get("status", "missing")),
				str(edu_info.get("seed_year", 0)),
				str(edu_info.get("missing", 0)),
				"1" if source_ok else "0"])
			if _people_education_on and (int(edu_info.get("nations", 0)) == 0
					or str(edu_info.get("status", "missing")) == "missing"
					or not source_ok):
				push_error("R5e: D1 ausente/empty/sem fonte Barro-Lee com "
					+ "education ON (nations=%d, status=%s, source=%s)"
					% [int(edu_info.get("nations", 0)),
					str(edu_info.get("status", "missing")), source_text])
	# R5f: trajetoria de urbanizacao (D2). Definicao estatica, antes do mundo.
	if sim.has_method("set_urban_trajectory"):
		var trajectory: Variant = _load(URBAN_TRAJECTORY_PATH)
		var traj_dict: Dictionary = trajectory if trajectory is Dictionary else {}
		sim.set_urban_trajectory(traj_dict)
		var traj_info: Dictionary = {}
		if sim.has_method("get_urban_trajectory_info"):
			var info: Variant = sim.get_urban_trajectory_info()
			if info is Dictionary:
				traj_info = info
		var expected_traj := (traj_dict.get("nations", {}) as Dictionary).size()
		var traj_source := String(traj_dict.get("source", ""))
		var traj_source_ok := traj_source.to_lower().contains(
			"world urbanization") or traj_source.to_lower().contains("wup")
		print("[c1] R5f D2 urbanizacao: %d/%d nacoes (status=%s, base=%s, fonte_ok=%s)"
			% [int(traj_info.get("nations", 0)), expected_traj,
			str(traj_info.get("status", "missing")),
			str(traj_info.get("base_year", 0)),
			"1" if traj_source_ok else "0"])
		if _people_migration_on and (int(traj_info.get("nations", 0)) == 0
				or str(traj_info.get("status", "missing")) == "missing"
				or not traj_source_ok
				or int(traj_dict.get("base_year", 0)) != 2026):
			push_error("R5f: D2 ausente/empty/sem fonte WUP/base 2026 com "
				+ "migration ON (nations=%d, status=%s, base=%s, source=%s)"
				% [int(traj_info.get("nations", 0)),
				str(traj_info.get("status", "missing")),
				str(traj_dict.get("base_year", 0)), traj_source])
	if sim.has_method("set_income_groups"):
		var labor_market: Variant = _load(LABOR_MARKET_PATH)
		var labor_dict: Dictionary = labor_market if labor_market is Dictionary else {}
		sim.set_income_groups(labor_dict)
		if sim.has_method("get_income_groups_info"):
			var group_info: Variant = sim.get_income_groups_info()
			var gi: Dictionary = group_info if group_info is Dictionary else {}
			var counts: Dictionary = gi.get("groups", {}) as Dictionary
			print("[c1] R5g grupo de renda: %d nacoes (HIC=%d UMC=%d LMC=%d LIC=%d INX=%d)"
				% [int(gi.get("nations", 0)),
				int(counts.get("HIC", 0)), int(counts.get("UMC", 0)),
				int(counts.get("LMC", 0)), int(counts.get("LIC", 0)),
				int(counts.get("INX", 0))])
	if sim.has_method("set_service_consumption_shares"):
		sim.set_service_consumption_shares(_load(SERVICE_CONSUMPTION_SHARES_PATH))
		if sim.has_method("get_service_consumption_shares_info"):
			var shares_info: Variant = sim.get_service_consumption_shares_info()
			var si: Dictionary = shares_info if shares_info is Dictionary else {}
			print("[c1] R6b ICP 2021: %d nacoes com share_total"
				% int(si.get("nations", 0)))
			var services_on := false
			if sim.has_method("get_rework_params"):
				var rp: Variant = sim.get_rework_params()
				services_on = bool((rp as Dictionary).get("services_demand", false))
			if services_on and int(si.get("nations", 0)) <= 0:
				push_error("R6b: services_demand ON e share_total ICP ausente/vazio")
	# H5: dado ICP da comida (share_food_hfce por nacao). Leitura inerte com a
	# ancora OFF; com ela ON, ausencia e' erro visivel.
	if sim.has_method("set_food_consumption_shares"):
		sim.set_food_consumption_shares(_load(FOOD_CONSUMPTION_SHARES_PATH))
		if sim.has_method("get_food_consumption_shares_info"):
			var food_info: Variant = sim.get_food_consumption_shares_info()
			var fi: Dictionary = food_info if food_info is Dictionary else {}
			print("[c1] H5 ICP 2021: %d nacoes com food/HFCE"
				% int(fi.get("nations", 0)))
	sim.set_informality(_load(INFORMALITY_PATH))
	sim.set_health_access(_load(HEALTH_ACCESS_PATH))
	sim.set_sim_threads(_sim_threads_override if _sim_threads_override > 0 else 1)
	var geo := GeoScript.new()
	geo.load_data()
	buildings = geo.resolve_initial_farms(buildings, cities)
	if geo.has_method("resolve_initial_mines"):
		buildings = geo.resolve_initial_mines(buildings, cities)
	sim.initialize_world(cities, ports, buildings)
	GeoScript.apply_initial_infra(sim)
	# R3b (laboratorio): semeia o vaso legado de `transport_cash` para medir a
	# rampa como um save migrado da economia anterior. Default 0 (mundo novo:
	# o fluxo novo ja nasce no setor privado, sem estoque a devolver).
	if _seed_transport_cash > 0.0 and sim.has_method("seed_transport_cash"):
		var seeded: float = sim.seed_transport_cash(_seed_transport_cash)
		print("[c1] R3b rampa: transport_cash semeado = %.2f" % seeded)
	# C4 (D-110): bancos com dono do dado (nomes fictícios/genéricos). Depois do
	# mundo: a moeda de cada nação e o BC da C2a já existem.
	if sim.has_method("set_bank_definitions"):
		sim.set_bank_definitions(_load(BANKS_PATH))
	# R2a: dado do seed por nacao DEPOIS de banks.json (os papeis `present`
	# vem do dado) e antes do primeiro dia. Sem arquivo, o status declara
	# `no_model_gdp` e nada e capitalizado.
	if sim.has_method("set_bank_seed"):
		var seed_path := _bank_seed_path
		if seed_path.is_empty():
			seed_path = BANK_SEED_PATH
		if FileAccess.file_exists(seed_path):
			var seed_data: Variant = _load(seed_path)
			if seed_data is Dictionary:
				sim.set_bank_seed(seed_data)
				print("[c1] R2a seed dos bancos: " + seed_path)
		elif _banks_diag or _banks_capital_set:
			print("[c1] R2a seed dos bancos: ausente (" + seed_path + ")")
	if sim.has_method("set_urban"):
		sim.set_urban(_load(URBAN_LAND_PATH), _load(HOUSING_CITY_PATH),
			_load(HOUSING_PATH), _load(MUNICIPAL_FINANCE_PATH))
	var centers: Array = []
	for city: Dictionary in cities:
		centers.append({
			"id": String(city.get("id", "")),
			"nation": String(city.get("nation", "")),
			"center": Vector2(float(city.get("x", 0.0)),
				float(city.get("y", 0.0))),
		})
	# C-COAL-SCALE (§17.15): o harness tem de espelhar o caminho do jogo —
	# `Economy` passa o `day0_goods` EFETIVO ao `apply_to_sim`, que declara o
	# teto físico do depósito em `land_capacity`. Sem isso a sonda ON rodava
	# com o seed legado e sem teto (o caminho ON nunca era exercitado).
	var goods_day0_on := _day0_goods_on
	if sim.has_method("get_rework_params"):
		var rp: Variant = sim.get_rework_params()
		if rp is Dictionary:
			goods_day0_on = bool((rp as Dictionary).get("day0_goods", false))
	geo.apply_to_sim(sim, centers, goods_day0_on)
	# ESCALA leva 4 (D-ESC-17): seed do dia 0 depois da geografia (forca/renda/
	# precos finais) e antes do primeiro tick. No-op com a flag OFF; o load de
	# save nunca chama este metodo (save legado nao re-semeia).
	if sim.has_method("apply_day0_realistic"):
		sim.apply_day0_realistic()
	# B6 (patrimônio da região): o autoload aplica em produção; aqui é opcional
	# para o A/B do 365 d continuar comparável ao mundo da D-101.
	if _property:
		LandPropertyScript.apply(sim)
	if sim.has_method("set_crop_plan"):
		var agri := AgriScript.new()
		agri.apply_to_sim(sim, cities, geo, {
			"calendar_nations": agri.calendar_nations(cities),
			"initial_stock": true,
			"farms": AgriScript.farms_of(buildings),
		})
	if sim.has_method("set_storage_capacity"):
		var storage := StorageScript.new()
		storage.apply_to_sim(sim, cities, buildings,
			{"only_missing": true, "initial_stock": true})
	# PARTE E (D-116): energia — parque, acesso/perdas e potencial do dado
	# público, declarados depois do mundo e antes da IA (mesma ordem do autoload).
	if _power_on and sim.has_method("set_power_definitions"):
		var power := PowerScript.new()
		var power_report := power.apply_to_sim(sim, cities, {"only_missing": true})
		print(("[c1] energia: parque=%.0f MW cidades=%d nações=%d operador=%d "
			+ "âncora=%d geração_real=%d") % [
			float(power_report.get("park_mw", 0.0)),
			int(power_report.get("cities_with_park", 0)),
			int(power_report.get("nations", 0)),
			(power_report.get("operator_nations", []) as Array).size(),
			int(power_report.get("nations_with_demand_anchor", 0)),
			int(power_report.get("nations_with_generation_calibration", 0))])
	# F0/D-124: refino do dado (EI 2024) calibrado pela demanda do dia 1 e pelo
	# teto da oferta simulada de petroleo; mesma ordem do autoload (ENERGIA ->
	# REFINO -> IA) e `seed_industry` ANTES do refino. `--refining=0` e o braco
	# A/B de medicao (nao existe no jogo).
	if _refining_on:
		var refining := RefiningScript.new()
		var refining_report := refining.apply_to_sim(sim, cities, ports,
			{"geo": geo})
		print(("[c1] refino: nações=%d plantas=%d capacidade=%.1f t/dia "
			+ "maduras=%d (%s)") % [
			(refining_report.get("nations", []) as Array).size(),
			int(refining_report.get("applied", 0)),
			float(refining_report.get("capacity_t_per_day", 0.0)),
			int(refining_report.get("matured", 0)),
			String(refining_report.get("reason", "ok"))])
	else:
		print("[c1] refino: DESLIGADO por flag (--refining=0, braço A/B de medição)")
	# T1 da energia por predio: a medicao do fisico do dia 0 vem DEPOIS do
	# `seed_industry` do refino (que cria as plantas do bootstrap). Medir antes
	# daria 0 (nenhum predio industrial ainda). Fica antes do 1o tick, com
	# `last_utilization=1,0` default — a referencia de 0,72 TWh/dia do desenho.
	if sim.has_method("get_power_status"):
		var power_day0: Dictionary = sim.get_power_status()
		var by_building0: Dictionary = power_day0.get("by_building", {})
		_power_day0_physical = float(
			by_building0.get("physical_plan_mwh", -1.0))
	sim.set_ai_enabled(true)
	# D-111: sem flag vale o default do jogo (LIGADO). Com flag, ela MANDA --
	# inclusive `--credit=0`/`--harvest-rate=0` (braço "off" do A/B).
	if _credit_set:
		sim.set_bank_credit(_credit)
		print("[c1] C3: credito de empresa %s por flag (--credit=%d)"
			% ["LIGADO" if _credit else "DESLIGADO", 1 if _credit else 0])
	if _seasonal_credit_set and sim.has_method("set_bank_seasonal_credit"):
		sim.set_bank_seasonal_credit(_seasonal_credit)
		print("[c1] §13: credito de safra %s por flag (--seasonal-credit=%d)"
			% ["LIGADO" if _seasonal_credit else "DESLIGADO",
			1 if _seasonal_credit else 0])
	if _harvest_rate_set:
		sim.set_balance({
			"harvest_credit_rate": 1.0 if _harvest_rate else 0.0,
			"income_basket_margin": 0.0,
		})
		print("[c1] C4: juro do envelope da safra %s por flag (--harvest-rate=%d)"
			% ["LIGADO" if _harvest_rate else "DESLIGADO",
				1 if _harvest_rate else 0])
	return sim


## FASE 0 MT (parallel_sim.md sec 6): subfases que ja estao contidas no slot
## pai (`trade` contem trade_*; `ai` contem ai_*; `services` contem
## services_decisions; `fiscal` contem fiscal_*; `arrival` contem
## arrival_transit). `phases_us` nao soma pai+filho.
const PROFILE_NESTED_PHASES: Array[String] = [
	"trade_food", "trade_food_buyers", "trade_goods", "trade_goods_loop",
	"trade_food_prep", "trade_food_calc", "trade_food_settle",
	"trade_goods_cand", "trade_goods_offers", "trade_goods_settle",
	"trade_national", "trade_arb",
	"ai_view", "ai_floor", "ai_prepare", "ai_supply_cache",
	"ai_exposure_cache", "ai_groups", "ai_private", "ai_gov", "ai_storage",
	"ai_refinery", "ai_loss_scan", "ai_forecast",
	"services_decisions", "arrival_transit",
	"fiscal_city_gov", "fiscal_equalize", "fiscal_groups",
]

func _profile_clean_phases(raw: Dictionary) -> Dictionary:
	var out: Dictionary = {}
	for key: Variant in raw:
		var name := String(key)
		if PROFILE_NESTED_PHASES.has(name):
			continue
		out[name] = int(round(float(raw[key])))
	return out

## FASE 3 MT: fases aninhadas (ex.: `trade_arb` dentro de `trade`) tambem
## publicadas, em campo separado, para nao somar pai+filho em `phases_us`.
func _profile_nested_phases(raw: Dictionary) -> Dictionary:
	var out: Dictionary = {}
	for key: Variant in raw:
		var name := String(key)
		if not PROFILE_NESTED_PHASES.has(name):
			continue
		out[name] = int(round(float(raw[key])))
	return out

func _profile_worker_phases(raw: Dictionary) -> Dictionary:
	var out: Dictionary = {}
	for key: Variant in raw:
		var value := int(round(float(raw[key])))
		if value > 0:
			out[String(key)] = value
	return out

func _sha256_text(text: String) -> String:
	var ctx := HashingContext.new()
	if ctx.start(HashingContext.HASH_SHA256) != OK:
		return ""
	ctx.update(text.to_utf8_buffer())
	return ctx.finish().hex_encode()


## G2 (perf): custo por fase do nucleo (`get_profile`, µs acumulados) em µs/dia.
func _profile_block(sim: Object) -> Dictionary:
	var raw: Dictionary = sim.get_profile()
	var total_us := 0.0
	var per_phase: Dictionary = {}
	for key: Variant in raw:
		var value := float(raw[key])
		per_phase[String(key)] = value
		total_us += value
	var per_day: Dictionary = {}
	for key: Variant in per_phase:
		per_day[key] = float(per_phase[key]) / float(maxi(1, _days))
	return {
		"total_us": total_us,
		"total_us_per_day": total_us / float(maxi(1, _days)),
		"per_phase_us": per_phase,
		"per_phase_us_per_day": per_day,
	}


func _food_ratio(status: Dictionary) -> Dictionary:
	# Dono único da conta (portão e hash): tools/trajectory_digest.gd.
	return TrajectoryDigest.food_ratios(status)


## R1a (diagnóstico): uma linha por dia com as entradas que o portão de comida e
## o crédito leem — comida, folha/atraso, caixa privado, M0/M1, empréstimos,
## gatilhos da crise. Só leitura (`get_status`/`get_balance_status`/
## `get_central_bank_status`/`get_bank_status`/`get_crisis_status`).
## R3.0 (diagnostico): uma linha por dia com os fluxos do fantasma por sitio,
## a posicao externa, `transport_cash` e os componentes do futuro BoP. So
## leitura (`get_r3_diag_status`): nada move dinheiro e o sha nao muda.
func _r3_diag_row(sim: Object, status: Dictionary, day: int) -> Dictionary:
	var out := {"day": day}
	if not sim.has_method("get_r3_diag_status"):
		return out
	var probe: Dictionary = sim.get_r3_diag_status()
	out["enabled"] = bool(probe.get("enabled", false))
	var flows: Dictionary = probe.get("flows", {})
	out["flows"] = flows
	out["freight_owner_today"] = float(flows.get("freight_owner", 0.0))
	out["transport_return_today"] = float(
		flows.get("transport_cash_return", 0.0))
	out["foreign_cash"] = float(probe.get("foreign_cash", 0.0))
	out["transport_cash"] = float(probe.get("transport_cash", 0.0))
	out["money_total"] = float(probe.get("money_total", 0.0))
	out["emission_today"] = float(probe.get("emission_today", 0.0))
	out["bank_money_today"] = float(probe.get("bank_money_today", 0.0))
	# R3c: serie diaria do preco mundial (amostra de 5 bens). O nucleo publica
	# todos os produtos; o probe guarda a amostra para o JSON nao explodir.
	var world_price: Dictionary = probe.get("world_price", {})
	var sample := {}
	for product_id: String in WORLD_PRICE_SAMPLE:
		if world_price.has(product_id):
			sample[product_id] = world_price[product_id]
	out["world_price"] = sample
	# R3d: servicos com comprador real e o resto da oferta sem comprador.
	out["services_real_today"] = float(
		flows.get("services_export_real", 0.0))
	out["services_import_today"] = float(
		flows.get("services_import_paid", 0.0))
	out["services_unserved_today"] = float(flows.get("services_unserved", 0.0))
	out["grant"] = probe.get("grant", {})
	# C-COVERAGE-POSTED (§17.15): demanda postada x casada do dia por produto
	# (nacional e mundial). Publica a serie completa; 0 = sem pedido/oferta.
	out["coverage"] = probe.get("coverage_today", {})
	return out


## ESCALA §17.12 leva A: serie explicita dos embarques por camada (o
## `r3_diag[].flows` continua sendo a fonte). `national` e' o contador da
## camada nacional (cumulativo desde zero, porque ela roda primeiro);
## `food`/`goods`/`world` sao os deltas da propria camada no dia.
func _shipments_by_layer_series(rows: Array) -> Array:
	var out: Array = []
	for row: Dictionary in rows:
		var flows: Dictionary = row.get("flows", {})
		out.append({
			"day": int(row.get("day", 0)),
			"food": float(flows.get("shipments_food", 0.0)),
			"national": float(flows.get("shipments_national", 0.0)),
			"world": float(flows.get("shipments_world", 0.0)),
			"goods": float(flows.get("shipments_goods", 0.0)),
			"food_import_tons": float(flows.get("food_import_tons", 0.0)),
			"world_matched": float(flows.get("world_matched", 0.0)),
		})
	return out


## R4a0: uma linha diaria do diagnostico de precos (so' com --r4-diag).
## Le `get_price_diagnostics(false)`; nada no mundo muda.
func _r4_diag_row(sim: Object, day_now: int) -> Dictionary:
	if not sim.has_method("get_price_diagnostics"):
		return {}
	var diag: Dictionary = sim.call("get_price_diagnostics", false)
	var floor: Dictionary = diag.get("floor", {})
	var ceiling: Dictionary = diag.get("ceiling", {})
	var arb: Dictionary = diag.get("arb", {})
	var sell: Dictionary = arb.get("sell", {})
	var payroll: Dictionary = diag.get("payroll_ratio", {})
	var no_cost: Dictionary = diag.get("no_cost_floor", {})
	var no_operated: Dictionary = diag.get("no_operated_capacity", {})
	var freight: Dictionary = diag.get("freight_share", {})
	var sample: Dictionary = diag.get("sample", {})
	# R4b-1 (M1): a serie e' DIARIA. `arb.debit_sum`/`credit_sum` do nucleo
	# sao acumulados do run; guarda o acumulado e publica o delta do dia para
	# que sum(serie) bata com o valor final (`arb.value`), nao com a soma dos
	# acumulados (1,49 bi no run de 365 d).
	var arb_debit_cumulative := float(arb.get("debit_sum", 0.0))
	var arb_credit_cumulative := float(arb.get("credit_sum", 0.0))
	var sell_debit_cumulative := float(sell.get("debit_sum", 0.0))
	var sell_credit_cumulative := float(sell.get("credit_sum", 0.0))
	var arb_debit_prev := 0.0
	var arb_credit_prev := 0.0
	var sell_debit_prev := 0.0
	var sell_credit_prev := 0.0
	if not _r4_series.is_empty():
		var previous := _r4_series.back() as Dictionary
		arb_debit_prev = float(previous.get("arb_debit_sum_cumulative",
			previous.get("arb_debit_sum", 0.0)))
		arb_credit_prev = float(previous.get("arb_credit_sum_cumulative",
			previous.get("arb_credit_sum", 0.0)))
		sell_debit_prev = float(previous.get("sell_debit_sum_cumulative",
			previous.get("sell_debit_sum", 0.0)))
		sell_credit_prev = float(previous.get("sell_credit_sum_cumulative",
			previous.get("sell_credit_sum", 0.0)))
	var row := {
		"day": day_now,
		"price_index": float(diag.get("price_index", 0.0)),
		"price_index_fixed": float(diag.get("price_index_fixed", 0.0)),
		"floor_p10": float(floor.get("p10", 0.0)),
		"floor_p50": float(floor.get("p50", 0.0)),
		"ceil_p50": float(ceiling.get("p50_ratio", 0.0)),
		"ceil_p90": float(ceiling.get("p90_ratio", 0.0)),
		"ceil_p50_floor": float(ceiling.get("p50_ratio_floor", 0.0)),
		"ceil_p90_floor": float(ceiling.get("p90_ratio_floor", 0.0)),
		"target_violations_legacy":
			int(ceiling.get("target_violations_legacy", 0)),
		"target_violations_floor":
			int(ceiling.get("target_violations_floor", 0)),
		"target_violations_floor_le1":
			int(ceiling.get("target_violations_floor_imbalance_le1", 0)),
		"target_violations_floor_gt1":
			int(ceiling.get("target_violations_floor_imbalance_gt1", 0)),
		"n_floor_le1": int(ceiling.get("n_floor_imbalance_le1", 0)),
		"n_floor_gt1": int(ceiling.get("n_floor_imbalance_gt1", 0)),
		"sample_n_in": int(sample.get("n_in", 0)),
		"sample_n_out_frozen": int(sample.get("n_out_frozen", 0)),
		"sample_n_out_moving_cost": int(sample.get("n_out_moving_cost", 0)),
		"sample_n_out_origin_bound": int(sample.get("n_out_origin_bound", 0)),
		"sample_prev_available": bool(sample.get("prev_available", false)),
		"sample_moving_excluded": bool(sample.get("moving_excluded", false)),
		"sample_moving_basis": String(sample.get("moving_basis", "none")),
		"sample_moving_window_days": int(sample.get("moving_window_days", 0)),
		"sample_moving_window_target":
			int(sample.get("moving_window_target", 0)),
		"sample_moving_threshold": float(sample.get("moving_threshold", 0.0)),
		"sample_moving_measured_pairs":
			int(sample.get("moving_measured_pairs", 0)),
		"sample_moved_any": int(sample.get("moved_any", 0)),
		"sample_moving_ratio_max": float(sample.get("moving_ratio_max", 0.0)),
		"sample_moving_gt_05pct": int(sample.get("moving_gt_05pct", 0)),
		"arb_tons": float(arb.get("tons", 0.0)),
		"arb_value": float(arb.get("value", 0.0)),
		"arb_tons_today": float(arb.get("tons_today", 0.0)),
		"arb_value_today": float(arb.get("value_today", 0.0)),
		"spread_mean": float(arb.get("spread_mean", 0.0)),
		"spread_p50": float(arb.get("spread_p50", 0.0)),
		"spread_mean_today": float(arb.get("spread_mean_today", 0.0)),
		"spread_p50_today": float(arb.get("spread_p50_today", 0.0)),
		"arb_shipments": int(arb.get("shipments", 0)),
		"arb_shipments_today": int(arb.get("shipments_today", 0)),
		"arb_days_active": int(arb.get("days_active", 0)),
		"arb_guard_blocked": int(arb.get("guard_blocked", 0)),
		"arb_reference": arb.get("reference", {}),
		"arb_cif_over_ma30": arb.get("cif_over_ma30", {}),
		"arb_tons_by_product": arb.get("tons_by_product", {}),
		"spread_le0_shipments": int(arb.get("spread_le0_shipments", 0)),
		"food_products": arb.get("food_products", []),
		# R4b-2: perna de venda publicada SEPARADA da compra; o gate D usa
		# `sell_stock_by_pair`/`sell_today_by_pair`.
		"sell_tons": float(sell.get("tons", 0.0)),
		"sell_value": float(sell.get("value", 0.0)),
		"sell_tons_today": float(sell.get("tons_today", 0.0)),
		"sell_value_today": float(sell.get("value_today", 0.0)),
		"sell_spread_mean": float(sell.get("spread_mean", 0.0)),
		"sell_spread_p50": float(sell.get("spread_p50", 0.0)),
		"sell_spread_mean_today":
			float(sell.get("spread_mean_today", 0.0)),
		"sell_spread_p50_today": float(sell.get("spread_p50_today", 0.0)),
		"sell_shipments": int(sell.get("shipments", 0)),
		"sell_shipments_today": int(sell.get("shipments_today", 0)),
		"sell_days_active": int(sell.get("days_active", 0)),
		"sell_guard_blocked": int(sell.get("guard_blocked", 0)),
		"sell_spread_le0_shipments":
			int(sell.get("spread_le0_shipments", 0)),
		"sell_reference": sell.get("reference", {}),
		"sell_tons_by_product": sell.get("tons_by_product", {}),
		"sell_stock_by_pair": sell.get("stock_by_pair", {}),
		"sell_today_by_pair": sell.get("today_by_pair", {}),
		"sell_essential_by_pair": sell.get("essential_by_pair", {}),
		"sell_debit_sum": sell_debit_cumulative - sell_debit_prev,
		"sell_debit_sum_cumulative": sell_debit_cumulative,
		"sell_credit_sum": sell_credit_cumulative - sell_credit_prev,
		"sell_credit_sum_cumulative": sell_credit_cumulative,
		"arb_debit_sum": arb_debit_cumulative - arb_debit_prev,
		"arb_debit_sum_cumulative": arb_debit_cumulative,
		"arb_credit_sum": arb_credit_cumulative - arb_credit_prev,
		"arb_credit_sum_cumulative": arb_credit_cumulative,
		"freight_share_total": float(freight.get("total", 0.0)),
		"freight_value": float(freight.get("freight_value", 0.0)),
		"import_value": float(freight.get("import_value", 0.0)),
		"payroll_ratio_p50": float(payroll.get("p50", 0.0)),
		"no_cost_floor_total": _r4_dict_sum_int(no_cost),
		"no_operated_total": _r4_dict_sum_int(no_operated),
	}
	if _r4_essential_inputs.is_empty():
		_r4_essential_inputs = (diag.get("essential_inputs", []) as Array).duplicate()
	# Series agregadas por produto (escolha declarada no nucleo e no JSON).
	_r4_price_series.append({
		"day": day_now,
		"products": diag.get("price_series", {}),
	})
	_r4_stock_series.append({
		"day": day_now,
		"products": diag.get("stock_series", {}),
	})
	_r4_sell_stock_series.append({
		"day": day_now,
		"pairs": sell.get("stock_by_pair", {}),
		"today": sell.get("today_by_pair", {}),
		"essential": sell.get("essential_by_pair", {}),
	})
	# Series por produto (preco de fecho) para a correlacao de cadeia.
	var prices: Dictionary = diag.get("product_price", {})
	for key: Variant in prices:
		var product_id := String(key)
		if not _r4_prices_by_product.has(product_id):
			_r4_prices_by_product[product_id] = []
		(_r4_prices_by_product[product_id] as Array).append(
			float(prices[key]))
	_r4_chain_input.append(diag.get("chain_input", {}))
	return row


func _r4_dict_sum_int(values: Dictionary) -> int:
	var total := 0
	for key: Variant in values:
		total += int(values[key])
	return total


## Percentil com interpolacao linear (mesma convencao do nucleo).
func _r4_pct(values: Array, q: float) -> float:
	if values.is_empty():
		return 0.0
	var sorted := values.duplicate()
	sorted.sort()
	if q <= 0.0:
		return float(sorted[0])
	if q >= 1.0:
		return float(sorted[sorted.size() - 1])
	var pos := q * float(sorted.size() - 1)
	var lo := int(floor(pos))
	var hi := mini(lo + 1, sorted.size() - 1)
	return lerpf(float(sorted[lo]), float(sorted[hi]), pos - float(lo))


func _r4_pearson(xs: Array, ys: Array) -> float:
	var n := mini(xs.size(), ys.size())
	if n < 3:
		return 0.0
	var sum_x := 0.0
	var sum_y := 0.0
	for i in n:
		sum_x += float(xs[i])
		sum_y += float(ys[i])
	var mean_x := sum_x / float(n)
	var mean_y := sum_y / float(n)
	var num := 0.0
	var var_x := 0.0
	var var_y := 0.0
	for i in n:
		var a := float(xs[i]) - mean_x
		var b := float(ys[i]) - mean_y
		num += a * b
		var_x += a * a
		var_y += b * b
	if var_x <= 1e-18 or var_y <= 1e-18:
		return 0.0
	return num / sqrt(var_x * var_y)


func _r4_log_diffs(values: Array) -> Array:
	var out: Array = []
	for i in range(1, values.size()):
		var previous := float(values[i - 1])
		var current := float(values[i])
		if previous > 0.0 and current > 0.0:
			out.append(log(current / previous))
		else:
			out.append(0.0)
	return out


## Gate de espiral (§4.3-B): |corr| >= 0,9 em janelas de 30 d por >= 10 janelas.
func _r4_corr_spike(xs: Array, ys: Array) -> bool:
	const WINDOW := 30
	var windows := xs.size() - WINDOW + 1
	var hits := 0
	for start in range(0, maxi(0, windows)):
		var corr := _r4_pearson(xs.slice(start, start + WINDOW),
			ys.slice(start, start + WINDOW))
		if absf(corr) >= 0.9:
			hits += 1
	return hits >= 10


## R4a0/gate D (agregado): corridas de >= 3 dias consecutivos em que o
## produto ficou zerado. `require_all` = todas as cidades (n_zero == n);
## senao, a mediana das cidades (p50 == 0). Declarado no `stock_zero_runs_note`.
func _r4_stock_zero_runs(require_all: bool) -> Array:
	var by_product: Dictionary = {}
	for row: Variant in _r4_stock_series:
		var record := row as Dictionary
		var day := int(record.get("day", 0))
		var products: Dictionary = record.get("products", {})
		for key: Variant in products:
			var bucket := products[key] as Dictionary
			var n := int(bucket.get("n", 0))
			var zero := false
			if n > 0:
				if require_all:
					zero = int(bucket.get("n_zero", 0)) == n
				else:
					zero = float(bucket.get("p50", 0.0)) <= 0.0
			if not by_product.has(key):
				by_product[key] = []
			(by_product[key] as Array).append([day, zero])
	var runs: Array = []
	for key: Variant in by_product:
		var points: Array = by_product[key]
		var start := -1
		var length := 0
		var last := -1
		for point: Variant in points:
			var pair := point as Array
			var day := int(pair[0])
			var is_zero := bool(pair[1])
			if is_zero and start >= 0 and day == last + 1:
				length += 1
			elif is_zero:
				start = day
				length = 1
			else:
				if length >= 3:
					runs.append({
						"product": String(key),
						"start_day": start,
						"end_day": last,
						"days": length,
					})
				start = -1
				length = 0
			last = day
		if length >= 3:
			runs.append({
				"product": String(key),
				"start_day": start,
				"end_day": last,
				"days": length,
			})
	return runs


## R4b-2/gate D: corridas de >= 3 dias consecutivos com stock = 0 nos pares
## (cidade vendedora, produto) que tiveram venda de arbitragem. A serie e'
## publicada so' para esses pares; o periodo comeca no primeiro dia com venda
## do par (nao se atribui ao par um zero anterior a ele). O gate compara com o
## braco de controle (R4b-1 ON) antes de reprovar.
func _r4_sell_zero_runs() -> Array:
	var stock_by_pair: Dictionary = {}
	var first_sell: Dictionary = {}
	var essential_any: Dictionary = {}
	for row: Variant in _r4_sell_stock_series:
		var record := row as Dictionary
		var day := int(record.get("day", 0))
		var pairs: Dictionary = record.get("pairs", {})
		for key: Variant in pairs:
			var pair := String(key)
			if not stock_by_pair.has(pair):
				stock_by_pair[pair] = []
			(stock_by_pair[pair] as Array).append(
				[day, float(pairs[key])])
		var essential: Dictionary = record.get("essential", {})
		for key: Variant in essential:
			if bool(essential[key]):
				essential_any[String(key)] = true
		var today: Dictionary = record.get("today", {})
		for key: Variant in today:
			if float(today[key]) <= 0.0:
				continue
			var pair := String(key)
			if not first_sell.has(pair):
				first_sell[pair] = day
	var runs: Array = []
	for key: Variant in stock_by_pair:
		var pair := String(key)
		if not first_sell.has(pair):
			continue
		var first := int(first_sell[pair])
		var points: Array = stock_by_pair[key]
		var start := -1
		var length := 0
		var last_day := -1
		for point: Variant in points:
			var item := point as Array
			var day := int(item[0])
			if day < first:
				continue
			var is_zero := float(item[1]) <= 1e-9
			if is_zero and start >= 0 and day == last_day + 1:
				length += 1
			elif is_zero:
				start = day
				length = 1
			else:
				if length >= 3:
					runs.append({
						"pair": pair,
						"start_day": start,
						"end_day": last_day,
						"days": length,
						"essential": bool(essential_any.get(pair, false)),
					})
				start = -1
				length = 0
			last_day = day
		if length >= 3:
			runs.append({
				"pair": pair,
				"start_day": start,
				"end_day": last_day,
				"days": length,
				"essential": bool(essential_any.get(pair, false)),
			})
	return runs


## R4a0: fecha o diagnostico (matriz em arquivo proprio + correlacoes). So
## leitura; com --r4-diag desligado esta funcao nao e' chamada.
func _r4_finish(sim: Object, out_path: String) -> Dictionary:
	if not sim.has_method("get_price_diagnostics"):
		return {}
	var close: Dictionary = sim.call("get_price_diagnostics", true)
	var matrix: Array = close.get("city_matrix", [])
	close.erase("city_matrix")
	var matrix_path := String(out_path).get_basename() + "_r4_matrix.json"
	var matrix_sha := ""
	if not matrix.is_empty():
		var file := FileAccess.open(matrix_path, FileAccess.WRITE)
		if file != null:
			file.store_string(JSON.stringify(matrix, "  ", true))
			file.close()
			matrix_sha = FileAccess.get_sha256(matrix_path)
	# Correlacao por cadeia (produto de saida x produto de insumo) sobre os
	# diferenciais diarios de log-preco.
	var chain_corr := {}
	var chain_spikes: Array = []
	var corr_values: Array = []
	var chains: Array = close.get("chains", [])
	for chain: Variant in chains:
		var output := String((chain as Dictionary).get("output", ""))
		var input := String((chain as Dictionary).get("input", ""))
		if output.is_empty() or input.is_empty():
			continue
		if not _r4_prices_by_product.has(output) \
				or not _r4_prices_by_product.has(input):
			continue
		var dxs := _r4_log_diffs(
			_r4_prices_by_product[output] as Array)
		var dys := _r4_log_diffs(
			_r4_prices_by_product[input] as Array)
		var corr := _r4_pearson(dxs, dys)
		var key := "%s<-%s" % [output, input]
		chain_corr[key] = corr
		corr_values.append(corr)
		if _r4_corr_spike(dxs, dys):
			chain_spikes.append(key)
	# Dispersao p90/p10 entre cidades, por produto (matriz ja' sem congelados).
	var by_product := {}
	for row: Variant in matrix:
		var record := row as Dictionary
		var product := String(record.get("product", ""))
		if not by_product.has(product):
			by_product[product] = []
		(by_product[product] as Array).append(float(record.get("price", 0.0)))
	var dispersion := {}
	var dispersion_values: Array = []
	for product_key: Variant in by_product:
		var product_id := String(product_key)
		var values: Array = by_product[product_key]
		var p10 := _r4_pct(values, 0.10)
		var p90 := _r4_pct(values, 0.90)
		var ratio := (p90 / p10) if p10 > 0.0 else 0.0
		dispersion[product_id] = ratio
		if ratio > 0.0:
			dispersion_values.append(ratio)
	# Conservacao da passada (N2): soma dos valores DIARIOS de debito/credito
	# (delta do acumulado por dia), igual ao total final `arb.value`.
	var debit_sum := 0.0
	var credit_sum := 0.0
	var spread_le0 := 0
	var sell_debit_sum := 0.0
	var sell_credit_sum := 0.0
	var sell_spread_le0 := 0
	for row: Variant in _r4_series:
		var record := row as Dictionary
		debit_sum += float(record.get("arb_debit_sum", 0.0))
		credit_sum += float(record.get("arb_credit_sum", 0.0))
		spread_le0 += int(record.get("spread_le0_shipments", 0))
		sell_debit_sum += float(record.get("sell_debit_sum", 0.0))
		sell_credit_sum += float(record.get("sell_credit_sum", 0.0))
		sell_spread_le0 += int(record.get("sell_spread_le0_shipments", 0))
	# Gate explicito de comida (D5): a lista de alimentos vem do nucleo e a
	# venda nao pode ter tonelada em nenhum deles.
	var close_arb: Dictionary = close.get("arb", {})
	var close_sell: Dictionary = close_arb.get("sell", {})
	var close_sell_tons: Dictionary = close_sell.get("tons_by_product", {})
	var food_products: Array = close_arb.get("food_products", [])
	var sell_food_tons := 0.0
	for food: Variant in food_products:
		var food_id := String(food)
		if close_sell_tons.has(food_id):
			sell_food_tons += float(close_sell_tons[food_id])
	return {
		"series": _r4_series,
		"chain_input": _r4_chain_input,
		"close": close,
		"chain_corr": chain_corr,
		"chain_corr_p50": _r4_pct(corr_values, 0.50),
		"chain_spikes": chain_spikes,
		"p90_p10": dispersion,
		"p90_p10_p50": _r4_pct(dispersion_values, 0.50),
		"arb_debit_sum_series": debit_sum,
		"arb_credit_sum_series": credit_sum,
		"arb_debit_equals_credit": absf(debit_sum - credit_sum) <= 1e-6,
		"spread_le0_shipments_series": spread_le0,
		"price_series": _r4_price_series,
		"stock_series": _r4_stock_series,
		"essential_inputs": _r4_essential_inputs,
		"stock_zero_runs": _r4_stock_zero_runs(true),
		"stock_zero_majority_runs": _r4_stock_zero_runs(false),
		"stock_zero_runs_note":
			"AGREGADO por produto (p10/p50/p90 + n_zero entre cidades), nao por "
			+ "par cidade x produto: `stock_zero_runs` exige TODAS as cidades "
			+ "com stock=0; `stock_zero_majority_runs` usa p50=0. Preserva a "
			+ "tendencia, mas o gate D do R4b-2 deve confirmar o PAR na matriz "
			+ "completa antes de reprovar. R4a0 nao executa arbitragem.",
		# R4b-2: publicacao separada da venda e serie de stock do vendedor.
		"sell_debit_sum_series": sell_debit_sum,
		"sell_credit_sum_series": sell_credit_sum,
		"sell_debit_equals_credit": absf(sell_debit_sum - sell_credit_sum)
			<= 1e-6,
		"sell_spread_le0_shipments_series": sell_spread_le0,
		"sell_food_tons": sell_food_tons,
		"sell_food_untouched": absf(sell_food_tons) <= 1e-9,
		"sell_stock_series": _r4_sell_stock_series,
		"sell_stock_zero_runs": _r4_sell_zero_runs(),
		"sell_stock_zero_runs_note":
			"PAR cidade vendedora x produto que teve venda de arbitragem; "
			+ "corrida >=3 dias com stock=0 a partir do primeiro dia com venda "
			+ "do par. O gate D compara com o braco de controle (R4b-1 ON) "
			+ "antes de atribuir a venda.",
		"matrix_path": matrix_path,
		"matrix_sha256": matrix_sha,
		"matrix_rows": matrix.size(),
	}


## §18.6 (PARTE 2): as 7 séries por nação/dia que o raw não publicava + a
## massa salarial/renda. Só leitura: razão do portão (`ratios`), status leve
## (força/desemprego/preço da comida), colunas cacheadas do dia (folha/renda,
## importação, serviço, desemprego por escolaridade) e o status da agricultura
## (safra real por `crop_plan`/`agri_harvests_today`). Nação sem fonte fica com
## a sentinela -1 (não se inventa zero).
func _nation_day_series(sim: Object, status: Dictionary,
		ratios: Dictionary) -> Dictionary:
	var out: Dictionary = {}
	# 1) Razão consumido/necessidade: a mesma conta do portão.
	for tag: Variant in ratios:
		var row := _nation_day_row(out, String(tag))
		row["food_ratio"] = float(ratios[tag])
	# 2/4/6) Uma passada no status leve: comida, força, emprego e preço.
	var light: Dictionary = status.get("light", {})
	var need: PackedFloat64Array = light.get("p_need", PackedFloat64Array())
	var consumed: PackedFloat64Array = light.get(
		"p_consumed", PackedFloat64Array())
	var force: PackedFloat64Array = light.get(
		"p_labor_force", PackedFloat64Array())
	var unemployed: PackedFloat64Array = light.get(
		"p_unemployed", PackedFloat64Array())
	var price: PackedFloat64Array = light.get(
		"m_price", PackedFloat64Array())
	var stock: PackedFloat64Array = light.get(
		"m_stock", PackedFloat64Array())
	var cities: Array = Array(status.get("cities", []))
	var product_count := int(light.get("product_count", _products.size()))
	if cities.size() > 0 and need.size() >= cities.size() \
			and consumed.size() >= cities.size() \
			and force.size() >= cities.size() \
			and unemployed.size() >= cities.size():
		for slot in cities.size():
			var tag := String((cities[slot] as Dictionary).get("nation", ""))
			if tag.is_empty():
				continue
			var row := _nation_day_row(out, tag)
			row["food_need_t"] = float(row.get("food_need_t", 0.0)) \
				+ float(need[slot])
			row["food_consumed_t"] = float(row.get("food_consumed_t", 0.0)) \
				+ float(consumed[slot])
			var f := float(force[slot])
			var u := float(unemployed[slot])
			row["labor_force_day"] = float(
				row.get("labor_force_day", 0.0)) + f
			row["unemployed_day"] = float(
				row.get("unemployed_day", 0.0)) + u
			row["employed_day"] = float(row.get("employed_day", 0.0)) \
				+ maxf(0.0, f - u)
			if product_count <= 0 \
					or price.size() < (slot + 1) * product_count \
					or stock.size() < (slot + 1) * product_count:
				continue
			var sum := float(row.get("food_price_sum", 0.0))
			var weight := float(row.get("food_price_weight", 0.0))
			var base := slot * product_count
			for product in mini(product_count, _products.size()):
				var good_id := String(_products[product])
				if not bool(_goods_food.get(good_id, false)):
					continue
				var w := maxf(1.0, float(stock[base + product]))
				sum += float(price[base + product]) * w
				weight += w
			row["food_price_sum"] = sum
			row["food_price_weight"] = weight
	# 3/4/7 + massa salarial/renda + serviço) Colunas cacheadas do dia.
	_nation_columns_day(sim, out)
	# 2) Safra real por nação.
	_nation_agri_day(sim, out)
	for tag: Variant in out:
		var row: Dictionary = out[tag]
		var weight := float(row.get("food_price_weight", 0.0))
		row["food_price"] = float(row.get("food_price_sum", 0.0)) / weight \
			if weight > 0.0 else -1.0
		row.erase("food_price_sum")
		row.erase("food_price_weight")
		var by_level: Array = Array(row.get("labor_force_by_level", []))
		var un_level: Array = Array(row.get("unemployed_by_level", []))
		var rates: Array = []
		for level in un_level.size():
			var lf := float(by_level[level]) if level < by_level.size() else 0.0
			rates.append(float(un_level[level]) / lf if lf > 1e-9 else 0.0)
		row["unemployment_by_level"] = rates
	return out


func _nation_day_row(out: Dictionary, tag: String) -> Dictionary:
	var row: Dictionary = out.get(tag, {})
	out[tag] = row
	return row


## Colunas do dia (`get_city_columns`, cacheada pelo núcleo): soma por nação.
## `service_*` só tem valor com `rework.services_demand` ON; quem chama decide
## se publica o número ou a sentinela -1.
func _nation_columns_day(sim: Object, out: Dictionary) -> void:
	if not sim.has_method("get_city_columns"):
		return
	var columns: Dictionary = sim.get_city_columns()
	var nations: PackedStringArray = columns.get("nation", PackedStringArray())
	if nations.is_empty():
		return
	var columns_to_sum := {
		"wage_income": "wage_income",
		"disposable": "disposable",
		"food_import_t": "food_import_t",
		"service_jobs_posted": "service_jobs_posted",
		"service_flow_floor": "service_flow_floor",
	}
	for column: String in columns_to_sum:
		var values: PackedFloat64Array = columns.get(
			column, PackedFloat64Array())
		var key := String(columns_to_sum[column])
		for index in mini(nations.size(), values.size()):
			var row := _nation_day_row(out, String(nations[index]))
			row[key] = float(row.get(key, 0.0)) + float(values[index])
	var constrained: PackedFloat64Array = columns.get(
		"service_flow_constrained", PackedFloat64Array())
	for index in mini(nations.size(), constrained.size()):
		var row := _nation_day_row(out, String(nations[index]))
		row["service_flow_constrained"] = int(
			row.get("service_flow_constrained", 0)) \
			+ (1 if float(constrained[index]) > 0.5 else 0)
	# Desemprego por escolaridade: acumula as três colunas e publica os arrays.
	var force_level: Array = []
	var un_level: Array = []
	for level in 3:
		force_level.append(columns.get(
			"labor_force_l%d" % level, PackedFloat64Array()))
		un_level.append(columns.get(
			"unemployed_l%d" % level, PackedFloat64Array()))
	var force_acc: Dictionary = {}
	var un_acc: Dictionary = {}
	for index in nations.size():
		var tag := String(nations[index])
		var f: Array = force_acc.get(tag, [0.0, 0.0, 0.0])
		var u: Array = un_acc.get(tag, [0.0, 0.0, 0.0])
		for level in 3:
			var force_values: PackedFloat64Array = force_level[level]
			var un_values: PackedFloat64Array = un_level[level]
			if index < force_values.size():
				f[level] = float(f[level]) + float(force_values[index])
			if index < un_values.size():
				u[level] = float(u[level]) + float(un_values[index])
		force_acc[tag] = f
		un_acc[tag] = u
	for tag: Variant in force_acc:
		var row := _nation_day_row(out, String(tag))
		row["labor_force_by_level"] = force_acc[tag]
		row["unemployed_by_level"] = un_acc[tag]


## Safra real por nação: `delivered_today_t` e `production_year_t` dos planos
## de cultura (`get_agriculture_status`), filtrando os produtos alimentares.
func _nation_agri_day(sim: Object, out: Dictionary) -> void:
	if not sim.has_method("get_agriculture_status"):
		return
	var agri: Dictionary = sim.get_agriculture_status()
	for entry: Variant in Array(agri.get("nations", [])):
		var nation := entry as Dictionary
		var tag := String(nation.get("nation", ""))
		if tag.is_empty():
			continue
		var harvest := 0.0
		var production := 0.0
		for crop: Variant in Array(nation.get("crops", [])):
			var crop_row := crop as Dictionary
			var product := String(crop_row.get("product", ""))
			if not bool(_goods_food.get(product, false)):
				continue
			harvest += float(crop_row.get("delivered_today_t", 0.0))
			production += float(crop_row.get("production_year_t", 0.0))
		var row := _nation_day_row(out, tag)
		row["harvest_today_t"] = harvest
		row["production_year_t"] = production


## R5.0: uma linha diaria do diagnostico de pessoas, agregada por nacao.
## Le `status.nations` (chaves novas do R5.0: `unemployment_rate` e
## `life_expectancy`); nada aqui muda o mundo. Desde a PARTE 2 do §18.6 cada
## linha também leva as séries por nação/dia (ver `_nation_day_series`).
func _r5_nation_row(sim: Object, status: Dictionary, day_now: int,
		ratios: Dictionary) -> Dictionary:
	# Instrumentação §13.10/§17: com a re-âncora ON, publica por nação o
	# realizado/alvo da cesta e a carência separada (renda × oferta). Só
	# leitura do status derivado; nada entra no save.
	var basket_by_tag: Dictionary = {}
	if _basket_reanchor_on and sim != null \
			and sim.has_method("get_basket_reanchor_info"):
		var basket_info: Dictionary = sim.get_basket_reanchor_info()
		basket_by_tag = basket_info.get("nations", {})
	var day_series := _nation_day_series(sim, status, ratios)
	# `service_jobs_posted`/`service_flow_*` só existem com a flag ON; sem ela a
	# linha publica -1 (sem dado), nunca o zero do estado não usado.
	var services_on := false
	if sim != null and sim.has_method("get_rework_params"):
		services_on = bool(Dictionary(sim.get_rework_params()).get(
			"services_demand", false))
	var rows: Array = []
	for entry: Variant in Array(status.get("nations", [])):
		var nation := entry as Dictionary
		var tag := String(nation.get("tag", ""))
		var row := {
			"tag": tag,
			"population": float(nation.get("population", 0.0)),
			"unemployment_rate": float(nation.get("unemployment_rate", 0.0)),
			"unemployment_formal": float(
				nation.get("unemployment_formal", 0.0)),
			"unemployment_ilo": float(nation.get("unemployment_ilo", 0.0)),
			"informality_rate": float(
				nation.get("informality_rate", 0.0)),
			"underemployment": float(nation.get("underemployment", 0.0)),
			"underemployment_rate": float(
				nation.get("underemployment_rate", 0.0)),
			"underemployment_share_labor_force": float(
				nation.get("underemployment_share_labor_force", 0.0)),
			"underemployed_by_origin": Array(
				nation.get("underemployed_by_origin", [])),
			"underemployed_by_slot": Array(
				nation.get("underemployed_by_slot", [])),
			"underemployment_rate_by_level": Array(
				nation.get("underemployment_rate_by_level", [])),
			"underemployed_matrix": Array(
				nation.get("underemployed_matrix", [])),
			"underemployed_income_gap": Array(
				nation.get("underemployed_income_gap", [])),
			"underemployed_promoted_today": Array(
				nation.get("underemployed_promoted_today", [])),
			"underemployed_reserved_today": Array(
				nation.get("underemployed_reserved_today", [])),
			"underemployed_displaced_today": float(
				nation.get("underemployed_displaced_today", 0.0)),
			"underemployment_conservation_residual": float(
				nation.get("underemployment_conservation_residual", 0.0)),
			"underemployment_identity_residual": float(
				nation.get("underemployment_identity_residual", 0.0)),
			"life_expectancy": float(nation.get("life_expectancy", 0.0)),
			"life_expectancy_no_data": bool(
				nation.get("life_expectancy_no_data", false)),
			"mortality_source": String(nation.get("mortality_source", "")),
			"tfr": float(nation.get("tfr", 0.0)),
			"tfr_k": float(nation.get("tfr_k", 0.0)),
			"tfr_k_source": String(nation.get("tfr_k_source", "")),
			"tfr_seed_error": float(nation.get("tfr_seed_error", 0.0)),
			"unemployment_history": float(
				nation.get("unemployment_history", 0.0)),
			"seasonal_layoffs": float(nation.get("seasonal_layoffs", 0.0)),
			"study_enrollment": float(nation.get("study_enrollment", 0.0)),
			"study_premium": Array(nation.get("study_premium", [])),
			"education_seed": String(nation.get("education_seed", "")),
		}
		# §18.6 (PARTE 2): séries por nação/dia. Sentinela -1 onde a fonte não
		# existe para a nação naquele dia.
		var series: Dictionary = day_series.get(tag, {})
		row["food_ratio"] = float(series.get("food_ratio", -1.0))
		row["food_need_t"] = float(series.get("food_need_t", -1.0))
		row["food_consumed_t"] = float(series.get("food_consumed_t", -1.0))
		row["labor_force_day"] = float(series.get("labor_force_day", -1.0))
		row["employed_day"] = float(series.get("employed_day", -1.0))
		row["unemployed_day"] = float(series.get("unemployed_day", -1.0))
		row["harvest_today_t"] = float(series.get("harvest_today_t", -1.0))
		row["production_year_t"] = float(
			series.get("production_year_t", -1.0))
		row["food_import_t"] = float(series.get("food_import_t", -1.0))
		row["food_price"] = float(series.get("food_price", -1.0))
		row["wage_income"] = float(series.get("wage_income", -1.0))
		row["disposable"] = float(series.get("disposable", -1.0))
		row["labor_force_by_level"] = Array(
			series.get("labor_force_by_level", []))
		row["unemployment_by_level"] = Array(
			series.get("unemployment_by_level", []))
		if services_on:
			row["service_jobs_posted"] = float(
				series.get("service_jobs_posted", 0.0))
			row["service_flow_floor"] = float(
				series.get("service_flow_floor", 0.0))
			row["service_flow_constrained"] = int(
				series.get("service_flow_constrained", 0))
		else:
			row["service_jobs_posted"] = -1.0
			row["service_flow_floor"] = -1.0
			row["service_flow_constrained"] = -1
		if not basket_by_tag.is_empty():
			row["basket"] = basket_by_tag.get(tag, {})
		rows.append(row)
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return String(a["tag"]) < String(b["tag"]))
	return {"day": day_now, "nations": rows}


## R5e: media de anos de estudo do pool, ponderada pelas pessoas e ignorando
## a sentinela -1 (no_data). -1 quando nenhuma celula tem dado.
func _pool_mean_edu_years(cohorts: Array) -> float:
	var people := 0.0
	var weighted := 0.0
	for band: Variant in cohorts:
		if not band is Array:
			continue
		for cell: Variant in band:
			if not cell is Dictionary:
				continue
			var p := float((cell as Dictionary).get("people", 0.0))
			var years := float((cell as Dictionary).get("edu_years", -1.0))
			if p > 0.0 and years >= 0.0:
				people += p
				weighted += p * years
	return weighted / people if people > 0.0 else -1.0


## R5.0: retrato por pool (cidade urbana + interior) nos dias de gate. Usa a
## ficha pesada (`get_city_status`) — so nesses dias —, de onde saem os arrays
## Maslow (vazios ate o R5b), `cohorts` (vazio ate o R5a) e a e0 do interior.
func _r5_pool_snapshot(sim: Object, status: Dictionary, day_now: int) -> Dictionary:
	var pools: Array = []
	for entry: Variant in Array(status.get("cities", [])):
		var city_id := String((entry as Dictionary).get("id", ""))
		var card: Dictionary = sim.get_city_status(city_id)
		var pop: Dictionary = card.get("pop", {})
		var region: Dictionary = {}
		if sim.has_method("get_region_status"):
			region = sim.get_region_status(city_id)
		pools.append({
			"id": city_id,
			"nation": String(card.get("nation", "")),
			"population": float(card.get("population", 0.0)),
			"simulation_population": float(card.get("simulation_population", 0.0)),
			"unemployment_rate": float(card.get("unemployment_rate", 0.0)),
			"unemployment_formal": float(
				card.get("unemployment_formal", 0.0)),
			"unemployment_ilo": float(card.get("unemployment_ilo", 0.0)),
			"informality_rate": float(card.get("informality_rate", 0.0)),
			"underemployment": float(card.get("underemployment", 0.0)),
			"underemployment_rate": float(
				card.get("underemployment_rate", 0.0)),
			"underemployment_share_labor_force": float(
				card.get("underemployment_share_labor_force", 0.0)),
			"underemployed_by_origin": Array(
				card.get("underemployed_by_origin", [])),
			"underemployed_by_slot": Array(
				card.get("underemployed_by_slot", [])),
			"underemployment_rate_by_level": Array(
				card.get("underemployment_rate_by_level", [])),
			"underemployed_matrix": Array(
				card.get("underemployed_matrix", [])),
			"underemployed_income_gap": Array(
				card.get("underemployed_income_gap", [])),
			"underemployed_promoted_today": Array(
				card.get("underemployed_promoted_today", [])),
			"underemployed_reserved_today": Array(
				card.get("underemployed_reserved_today", [])),
			"underemployed_displaced_today": float(
				card.get("underemployed_displaced_today", 0.0)),
			"underemployment_conservation_residual": float(
				card.get("underemployment_conservation_residual", 0.0)),
			"underemployment_identity_residual": float(
				card.get("underemployment_identity_residual", 0.0)),
			"unemployment_history": float(
				card.get("unemployment_history", 0.0)),
			"seasonal_layoffs": float(card.get("seasonal_layoffs", 0.0)),
			"study_enrollment": float(card.get("study_enrollment", 0.0)),
			"study_premium": Array(card.get("study_premium", [])),
			"labor_force": float(pop.get("labor_force", 0.0)),
			"employed": float(pop.get("employed", 0.0)),
			"unemployed": float(pop.get("unemployed", 0.0)),
			"education": Array(pop.get("education", [])),
			"education_seed": String(pop.get("education_seed", "")),
			"edu_years": _pool_mean_edu_years(Array(pop.get("cohorts", []))),
			"studying": Array(pop.get("studying", [])),
			"labor_force_by_level": Array(
				pop.get("labor_force_by_level", [])),
			"employed_by_level": Array(pop.get("employed_by_level", [])),
			"unemployed_by_level": Array(
				pop.get("unemployed_by_level", [])),
			"life_expectancy": float(card.get("life_expectancy", 0.0)),
			"life_expectancy_no_data": bool(
				card.get("life_expectancy_no_data", false)),
			"age_bands": Array(pop.get("age_bands", [])),
			"cohorts_ready": bool(pop.get("cohorts_ready", false)),
			"cohorts_size": Array(pop.get("cohorts", [])).size(),
			"cohorts": Array(pop.get("cohorts", [])),
			"maslow_spend": Array(pop.get("maslow_spend", [])),
			"maslow_level": Array(pop.get("maslow_level", [])),
			"region": {
				"region_population": float(region.get("region_population", 0.0)),
				"unemployment_rate": float(
					region.get("unemployment_rate", 0.0)),
				"unemployment_history": float(
					region.get("unemployment_history", 0.0)),
				"unemployment_scope": String(
					region.get("unemployment_scope", "")),
				"seasonal_layoffs": float(
					region.get("seasonal_layoffs", 0.0)),
				"age_bands": Array(region.get("age_bands", [])),
				"cohorts_ready": bool(region.get("cohorts_ready", false)),
				"cohorts": Array(region.get("cohorts", [])),
				"life_expectancy": float(region.get("life_expectancy", 0.0)),
				"life_expectancy_no_data": bool(
					region.get("life_expectancy_no_data", false)),
				"maslow_spend": Array(region.get("maslow_spend", [])),
				"maslow_level": Array(region.get("maslow_level", [])),
			},
		})
	return {"day": day_now, "pools": pools}


## R5.0: fecha o diagnostico (serie por nacao/dia, pools de gate e agregados do
## fecho). A populacao-ponderada usa a populacao exibida de cada nacao.
func _r5_finish(sim: Object, status_final: Dictionary) -> Dictionary:
	var nations: Array = Array(status_final.get("nations", []))
	var population := 0.0
	var unemployment_weighted := 0.0
	var unemployment_ilo_weighted := 0.0
	var underemployment_people := 0.0
	var employed_people := 0.0
	var labor_force_people := 0.0
	var life_weighted := 0.0
	var life_population := 0.0
	for entry: Variant in nations:
		var nation := entry as Dictionary
		var pop := float(nation.get("population", 0.0))
		population += pop
		unemployment_weighted += float(nation.get("unemployment_rate", 0.0)) * pop
		unemployment_ilo_weighted += float(
			nation.get("unemployment_ilo", 0.0)) * pop
		underemployment_people += float(
			nation.get("underemployment", 0.0))
		var force := float(nation.get("labor_force", 0.0))
		var unemployed := float(nation.get("unemployed", 0.0))
		labor_force_people += force
		employed_people += maxf(0.0, force - unemployed)
		var e0 := float(nation.get("life_expectancy", 0.0))
		if e0 > 0.0:
			life_weighted += e0 * pop
			life_population += pop
	# R6d: o `labor` nacional e' semanal; o close global do subemprego usa o
	# retrato por pool do ULTIMO dia de gate (emprego/forca do dia), a mesma
	# fonte diaria das taxas por nacao. Sem pools, fica o acumulado das nacoes.
	if not _r5_pools.is_empty():
		var last_pool: Dictionary = _r5_pools[_r5_pools.size() - 1]
		var pool_under := 0.0
		var pool_employed := 0.0
		var pool_labor_force := 0.0
		for entry: Variant in Array(last_pool.get("pools", [])):
			var pool := entry as Dictionary
			pool_under += float(pool.get("underemployment", 0.0))
			pool_employed += float(pool.get("employed", 0.0))
			pool_labor_force += float(pool.get("labor_force", 0.0))
		if pool_employed > 0.0:
			underemployment_people = pool_under
			employed_people = pool_employed
			labor_force_people = pool_labor_force
	var people_flags := {}
	var services_demand := false
	if sim.has_method("get_rework_params"):
		var rework: Dictionary = sim.get_rework_params()
		people_flags = Dictionary(rework.get("people", {}))
		services_demand = bool(rework.get("services_demand", false))
	return {
		"config": {
			"people_flags": people_flags,
			"pool_days": R5_POOL_DAYS,
			"status_keys": ["unemployment_rate", "unemployment_formal",
				"unemployment_ilo", "informality_rate",
				"underemployment", "underemployment_rate",
				"underemployment_share_labor_force",
				"underemployed_by_origin", "underemployed_by_slot",
				"underemployed_matrix", "underemployment_rate_by_level",
				"underemployed_displaced_today",
				"underemployment_conservation_residual",
				"underemployment_identity_residual",
				"life_expectancy",
				"life_expectancy_no_data", "mortality_source",
				"maslow_spend", "maslow_level", "cohorts", "cohorts_ready",
				"age_bands", "tfr", "tfr_k", "tfr_k_source",
				"tfr_seed_error", "unemployment_history", "seasonal_layoffs",
				"study_premium", "study_enrollment", "education_seed",
				# §18.6 (PARTE 2): séries por nação/dia publicadas em cada
				# linha de `series[].nations[]` (sentinelas: -1 sem dado,
				# `service_*` = -1 sem `services_demand`).
				"food_ratio", "food_need_t", "food_consumed_t",
				"labor_force_day", "employed_day", "unemployed_day",
				"labor_force_by_level", "unemployment_by_level",
				"harvest_today_t", "production_year_t", "food_import_t",
				"food_price", "wage_income", "disposable",
				"service_jobs_posted", "service_flow_floor",
				"service_flow_constrained"],
			"nation_day_series": [
				"food_ratio (need/consumed por nação-dia; §18.6-1)",
				"harvest_today_t + production_year_t (safra real via "
					+ "get_agriculture_status; §18.6-2)",
				"food_import_t (importação alimentar da cidade somada por "
					+ "nação; §18.6-3)",
				"labor_force_day/employed_day/unemployed_day (§18.6-4)",
				"service_jobs_posted/service_flow_floor/"
					+ "service_flow_constrained (só ON; §18.6-5)",
				"food_price (preço médio da comida ponderado por estoque; "
					+ "§18.6-6)",
				"unemployment_by_level (desemprego por escolaridade; "
					+ "§18.6-7)",
				"wage_income/disposable (massa salarial e renda "
					+ "disponível por nação-dia)",
			],
			"services_demand": services_demand,
			"tfr_source": "wpp2026_pure" if bool(
				people_flags.get("tfr", false)) else "off",
			"people_tfr": status_final.get("people_tfr", {}),
			"people_education": status_final.get("people_education", {}),
			"people_migration": status_final.get("people_migration", {}),
		},
		"series": _r5_series,
		"pools": _r5_pools,
		"maslow": status_final.get("maslow", {}),
		"close": {
			"day": int(status_final.get("day", 0)),
			"population": population,
			"unemployment_rate": unemployment_weighted / population \
				if population > 0.0 else 0.0,
			"unemployment_ilo": unemployment_ilo_weighted / population \
				if population > 0.0 else 0.0,
			"underemployment": underemployment_people,
			"underemployment_rate": underemployment_people / employed_people \
				if employed_people > 0.0 else 0.0,
			"underemployment_share_labor_force": \
				underemployment_people / labor_force_people \
				if labor_force_people > 0.0 else 0.0,
			"life_expectancy": life_weighted / life_population \
				if life_population > 0.0 else 0.0,
			"nations": nations.size(),
			"series_days": _r5_series.size(),
			"pool_snapshots": _r5_pools.size(),
		},
	}


## R3.0: fecha a sonda do run (totais por fluxo/nacao, comercio por
## nacao/produto, servicos e os bolsos de `M`). So leitura.
func _r3_diag_totals(sim: Object) -> Dictionary:
	if not sim.has_method("get_r3_diag_status"):
		return {}
	var probe: Dictionary = sim.get_r3_diag_status()
	var out := {
		"enabled": bool(probe.get("enabled", false)),
		"totals": probe.get("totals", {}),
		"by_nation": probe.get("by_nation", {}),
		"exports": probe.get("exports", {}),
		"export_qty": probe.get("export_qty", {}),
		"imports": probe.get("imports", {}),
		"import_qty": probe.get("import_qty", {}),
		"phantom_exports": probe.get("phantom_exports", {}),
		"phantom_qty": probe.get("phantom_qty", {}),
		"services_exports": probe.get("services_exports", {}),
		"services_real": probe.get("services_real", {}),
		"services_real_qty": probe.get("services_real_qty", {}),
		"unserved_services": probe.get("unserved_services", {}),
		"grant": probe.get("grant", {}),
		"national_value": probe.get("national_value", {}),
		"national_qty": probe.get("national_qty", {}),
		"national_balance": probe.get("national_balance", {}),
		"freight_owner_city": probe.get("freight_owner_city", {}),
		"freight_route": probe.get("freight_route", {}),
		"transport_return_city": probe.get("transport_return_city", {}),
		"transport_cash_return_daily_frac": float(
			probe.get("transport_cash_return_daily_frac", 0.0)),
		"foreign_cash": float(probe.get("foreign_cash", 0.0)),
		"transport_cash": float(probe.get("transport_cash", 0.0)),
		"money_total": float(probe.get("money_total", 0.0)),
		"emission_today": float(probe.get("emission_today", 0.0)),
		"bank_money_today": float(probe.get("bank_money_today", 0.0)),
		"external": probe.get("external", {}),
		"world_price": probe.get("world_price", {}),
		"bop": probe.get("bop", {}),
	}
	if sim.has_method("get_world_price_metrics"):
		out["world_price_metrics"] = sim.get_world_price_metrics()
	if sim.has_method("get_balance_status"):
		out["balance"] = sim.get_balance_status()
	return out


## R3b (diagnóstico, só leitura): por cidade, `pop.savings` (o escalar que o
## caminho OFF usa na compra de comida) e a soma dos quintis (a base que
## `household_payable` devolve no caminho com `freight_owner`), mais o caixa que
## o `trade_food` soma em `payable`. Só leitura (`get_city_status`): nada é
## movido e o sha da trajetória não muda.
func _r3_savings_sample(sim: Object, day: int) -> void:
	if not sim.has_method("get_city_status") \
			or not sim.has_method("get_city_columns"):
		return
	# `get_city_rows` (heavy=false) não publica `pop`; a ficha por cidade
	# (`get_city_status`, heavy=true) publica `pop.savings` e
	# `pop.income_strata.savings`. Slot frio por chamada: não escreve no mundo.
	var columns: Dictionary = sim.get_city_columns()
	var ids: PackedStringArray = columns.get("id", PackedStringArray())
	var rows: Array = []
	var gaps: Array = []
	for city_id: String in ids:
		var info: Dictionary = sim.get_city_status(city_id)
		var pop: Dictionary = info.get("pop", {})
		var savings := float(pop.get("savings", 0.0))
		var strata: Dictionary = pop.get("income_strata", {})
		var quintis: Array = strata.get("savings", [])
		var total := 0.0
		for value: Variant in quintis:
			total += maxf(0.0, float(value))
		var row := {
			"nation": String(info.get("nation", "")),
			"city": city_id,
			"savings": savings,
			"quintis": total,
			"gap": savings - total,
			"quintis_count": quintis.size(),
			# Caixa que o `trade_food` soma em `payable` (firm_cash +
			# government_budget + savings) e o pool privado regional.
			"firm_cash": float(info.get("firm_cash", 0.0)),
			"service_cash": float(info.get("service_cash", 0.0)),
			"gov_budget": float(info.get("government_budget", 0.0)),
			"private_cash": float(info.get("private_cash", 0.0)),
			"population": float(info.get("population", 0.0)),
		}
		rows.append(row)
		if savings - total > 1.0:
			gaps.append(row)
	_r3_savings_rows[day] = rows
	var sorted_gaps: Array = gaps.duplicate()
	sorted_gaps.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["gap"]) > float(b["gap"]))
	var parts := PackedStringArray()
	for index in mini(5, sorted_gaps.size()):
		var top: Dictionary = sorted_gaps[index]
		parts.append("%s/%s gap=%.1f (sav=%.1f quintis=%.1f)"
			% [String(top["nation"]), String(top["city"]),
			float(top["gap"]), float(top["savings"]), float(top["quintis"])])
	print("[r3b] caixa dia %d: %d cidades, %d com escalar > quintis; top: %s"
		% [day, rows.size(), gaps.size(), " | ".join(parts)])


## R3.0: resumo curto da sonda no console (o JSON tem a serie completa).
func _print_r3_diag(report: Dictionary) -> void:
	var totals: Dictionary = report.get("totals", {})
	print("[r3] sonda externa: foreign_cash=%.2f transport_cash=%.2f "
		% [float(report.get("foreign_cash", 0.0)),
		float(report.get("transport_cash", 0.0))])
	var n_exports := (report.get("exports", {}) as Dictionary).size()
	var n_imports := (report.get("imports", {}) as Dictionary).size()
	print("[r3] fluxos: %d categorias; comercio: %d exportacoes, %d importacoes"
		% [totals.size(), n_exports, n_imports])
	var national_demand := float(totals.get("national_demand", 0.0))
	var national_matched := float(totals.get("national_matched", 0.0))
	if national_demand > 0.0:
		print("[r3a] camada nacional: demanda=%.2f casado=%.2f cobertura=%.3f frete=%.2f"
			% [national_demand, national_matched,
			national_matched / national_demand,
			float(totals.get("national_freight", 0.0))])
	print("[r3b] frete ao dono: creditado=%.2f devolvido=%.2f restante=%.2f frac=%.5f"
		% [float(totals.get("freight_owner", 0.0)),
		float(totals.get("transport_cash_return", 0.0)),
		float(report.get("transport_cash", 0.0)),
		float(report.get("transport_cash_return_daily_frac", 0.0))])
	_print_world_price_metrics(report.get("world_price_metrics", {}))
	_print_r3d_diag(report)
	_print_r3e_diag(report)


## R3d (§2.7 e §2.10): resumo imprimivel dos servicos com comprador REAL, da
## oferta sem comprador e dos tetos da renda externa de subsistencia. So
## leitura: os numeros vem do bloco `r3_diag_final` da mesma sonda.
func _print_r3d_diag(report: Dictionary) -> void:
	var services_real := 0.0
	var unserved := {}
	for key: String in report.get("services_real", {}):
		services_real += float(report["services_real"][key])
	for key: String in report.get("unserved_services", {}):
		unserved[key] = float(report["unserved_services"][key])
	var unserved_total := 0.0
	for key: String in unserved:
		unserved_total += float(unserved[key])
	var imports_paid := float((report.get("totals", {}) as Dictionary).get(
		"services_import_paid", 0.0))
	var top := _top_unserved(unserved)
	print(("[r3d] servicos reais: recebido=%.2f importado=%.2f "
		+ "sem_comprador=%.2f (%d nacao|setor, top %d)")
		% [services_real, imports_paid, unserved_total, unserved.size(),
		top.size()])
	if not top.is_empty():
		print("[r3d] unserved_services: " + ", ".join(top))
	var grant: Dictionary = report.get("grant", {})
	if grant.is_empty():
		return
	print(("[r3d] renda externa: nominal=%.2f pago_fantasma=%.2f "
		+ "pago_tesouro=%.2f piso_sem_cobertura=%.2f")
		% [float(grant.get("nominal", 0.0)), float(grant.get("paid", 0.0)),
		float(grant.get("treasury", 0.0)),
		float(grant.get("uncovered", 0.0))])
	print(("[r3d] tetos: share_of_money=%.5f cap=%.4f "
		+ "position_over_money=%.4f multiple=%.2f dias_teto=%d "
		+ "limitado_pelo_piso=%s sunset=%s")
		% [float(grant.get("share_of_money", 0.0)),
		float(grant.get("share_cap", 0.0)),
		float(grant.get("position_over_money", 0.0)),
		float(grant.get("position_cap_multiple", 0.0)),
		int(grant.get("cap_days", 0)),
		"1" if bool(grant.get("bound_by_floor", false)) else "0",
		"1" if bool(grant.get("sunset", false)) else "0"])


## R3e: resumo do BoP. Amostra determinista de 5 nacoes com CA/KA/dR/X do run
## e o residual do invariante `Sigma(CA+KA+dR)+dX=0` (ultimo dia + maximo do
## run). `X` da nacao e' o dF (variação de `foreign_cash` atribuida a ela).
func _print_r3e_diag(report: Dictionary) -> void:
	var bop: Dictionary = report.get("bop", {})
	if bop.is_empty():
		return
	var ca: Dictionary = bop.get("ca", {})
	var ka: Dictionary = bop.get("ka", {})
	var dr: Dictionary = bop.get("dr", {})
	var df: Dictionary = bop.get("df", {})
	var settlement: Dictionary = bop.get("settlement_n", {})
	var nations: Array = ca.keys()
	nations.sort()
	var sample := mini(5, nations.size())
	for index in sample:
		var tag := String(nations[index])
		print("[r3e] %s CA=%.2f KA=%.2f dR=%.2f X=%.2f S=%.2f" % [
			tag, float(ca.get(tag, 0.0)), float(ka.get(tag, 0.0)),
			float(dr.get(tag, 0.0)), float(df.get(tag, 0.0)),
			float(settlement.get(tag, 0.0))])
	print(("[r3e] identidade: residual=%.9f max=%.9f violacoes=%d "
		+ "dx_dia=%.2f fechado=%s moeda=%s")
		% [float(bop.get("identity_residual", 0.0)),
		float(bop.get("max_abs_residual", 0.0)),
		int(bop.get("violations", 0)),
		float(bop.get("dx_day", 0.0)),
		"1" if not bool(bop.get("unclosed", false)) else "0",
		String(bop.get("reserves_unit", ""))])
	# Gate 4 por nacao: CA_n + KA_n + dR_n + dF_n = 0 (settlement_n no KA) e
	# Sigma_n settlement_n = 0. Tolerancia float por nacao documentada no
	# `bop.cpp` (`1e-3 + 1e-12 * bruto_n`).
	var settlement_sum := 0.0
	for tag: String in settlement:
		settlement_sum += float(settlement[tag])
	print("[r3e] nacao: max=%.9f pior=%s violacoes=%d settlement_soma=%.9f" % [
		float(bop.get("max_abs_nation_residual", 0.0)),
		String(bop.get("nation_residual_worst", "")),
		int(bop.get("nation_violations", 0)), settlement_sum])
	var fx_private: Dictionary = bop.get("fx_private", {})
	if not fx_private.is_empty():
		var rows: Array = []
		for code: String in fx_private:
			rows.append("%s=%.2f" % [code, float(fx_private[code])])
		rows.sort()
		print("[r3e] fx_private: " + ", ".join(rows))


## R3d: os 5 maiores `nacao|setor` sem comprador (o JSON tem o mapa completo).
func _top_unserved(unserved: Dictionary) -> Array:
	var rows: Array = []
	for key: String in unserved:
		rows.append({"key": key, "qty": float(unserved[key])})
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if not is_equal_approx(float(a["qty"]), float(b["qty"])):
			return float(a["qty"]) > float(b["qty"])
		return String(a["key"]) < String(b["key"]))
	var out: Array = []
	for index in mini(5, rows.size()):
		out.append("%s=%.2f" % [String(rows[index]["key"]),
			float(rows[index]["qty"])])
	return out


## R3c (§2.9): resumo imprimivel das metricas de OBSERVACAO do matching e do
## preco mundial. Nao decide nada; o JSON tem o detalhe por produto.
func _print_world_price_metrics(metrics: Dictionary) -> void:
	if metrics.is_empty() or not bool(metrics.get("enabled", false)):
		return
	print(("[r3c] matching 30d: switch_rate=%.4f (%d/%d pares), "
		+ "flip_flop_pairs=%d (volta em <=%dd), unserved_share=%.4f")
		% [float(metrics.get("switch_rate", 0.0)),
		int(metrics.get("switched_pairs", 0)),
		int(metrics.get("switch_pairs", 0)),
		int(metrics.get("flip_flop_pairs", 0)),
		int(metrics.get("flip_flop_days", 5)),
		float(metrics.get("unserved_share", 0.0))])
	print(("[r3c] coverage>=0,50: %d/%d produtos medidos (sem comercio=%d); "
		+ "yoy max=%.4f (%s)")
		% [int(metrics.get("coverage_ok", 0)),
		int(metrics.get("coverage_total", 0)),
		int(metrics.get("coverage_no_trade", 0)),
		float(metrics.get("max_yoy_oscillation", 0.0)),
		String(metrics.get("max_yoy_product", ""))])
	print(("[r3c] publicacao: min_txns=%d min_volume_share=%.4f (provisorio) "
		+ "bonus_permanencia=%.3f")
		% [int(metrics.get("min_txns", 3)),
		float(metrics.get("min_volume_share", 0.0)),
		float(metrics.get("supplier_bonus", 0.0))])
	var fails := PackedStringArray()
	var products: Dictionary = metrics.get("products", {})
	for product_id: String in products:
		var item: Dictionary = products[product_id]
		var measured := float(item.get("volume_t", 0.0)) \
			+ float(item.get("unserved_t", 0.0))
		if measured <= 0.0 or bool(item.get("coverage_ok", false)):
			continue
		fails.append("%s=%.3f" % [product_id,
			float(item.get("coverage", 0.0))])
	if not fails.is_empty():
		print("[r3c] coverage <0,50 (%d): %s"
			% [fails.size(), ", ".join(fails)])


func _r1_diag_row(sim: Object, status: Dictionary, day: int) -> Dictionary:
	var light: Dictionary = status.get("light", {})
	var need: PackedFloat64Array = light.get("p_need", PackedFloat64Array())
	var consumed: PackedFloat64Array = light.get("p_consumed", PackedFloat64Array())
	var need_total := 0.0
	var consumed_total := 0.0
	for value: float in need:
		need_total += value
	for value: float in consumed:
		consumed_total += value
	# Agregados leves de TODAS as cidades (cache diária do mapa):
	# renda disponível = disposable_per_capita × população simulada.
	var disposable := 0.0
	var firm_cash := 0.0
	var service_cash := 0.0
	var government_budget := 0.0
	var city_count := 0
	if sim.has_method("get_city_columns"):
		var columns: Dictionary = sim.get_city_columns()
		var cap: PackedFloat64Array = columns.get(
			"disposable_per_capita", PackedFloat64Array())
		var sim_pop: PackedFloat64Array = columns.get(
			"simulation_population", PackedFloat64Array())
		var firm_cash_col: PackedFloat64Array = columns.get(
			"firm_cash", PackedFloat64Array())
		var service_cash_col: PackedFloat64Array = columns.get(
			"service_cash", PackedFloat64Array())
		var government_budget_col: PackedFloat64Array = columns.get(
			"government_budget", PackedFloat64Array())
		city_count = mini(cap.size(), sim_pop.size())
		for index in city_count:
			disposable += cap[index] * sim_pop[index]
		for index in mini(city_count, firm_cash_col.size()):
			firm_cash += firm_cash_col[index]
		for index in mini(city_count, service_cash_col.size()):
			service_cash += service_cash_col[index]
		for index in mini(city_count, government_budget_col.size()):
			government_budget += government_budget_col[index]
	# Amostra fixa de cidades (1 em cada ~30) para os fluxos que o status
	# diário leve não publica (folha/consumo das famílias). Mesmo índice nos
	# dois braços do A/B; a soma é comparável, não é o total do mundo.
	var wage_income := 0.0
	var food_spend := 0.0
	var service_spend := 0.0
	var needs_spend := 0.0
	var sample_consumed := 0.0
	var sample_savings := 0.0
	var sample_cities := 0
	if sim.has_method("get_city_status") and sim.has_method("get_city_columns"):
		var columns: Dictionary = sim.get_city_columns()
		var ids: PackedStringArray = columns.get("id", PackedStringArray())
		var step := maxi(1, ids.size() / 30)
		for index in range(0, ids.size(), step):
			var city_status: Dictionary = sim.get_city_status(ids[index])
			var pop: Dictionary = city_status.get("pop", {})
			if pop.is_empty():
				continue
			wage_income += float(pop.get("wage_income", 0.0))
			food_spend += float(pop.get("food_spend", 0.0))
			service_spend += float(pop.get("service_spend", 0.0))
			needs_spend += float(pop.get("needs_spend", 0.0))
			sample_consumed += float(pop.get("consumed", 0.0))
			sample_savings += float(pop.get("savings", 0.0))
			sample_cities += 1
	var out := {
		"day": day,
		"food_sum": TrajectoryDigest.food_sum(_food_ratio(status)),
		"need_t": need_total,
		"consumed_t": consumed_total,
		"hh_disposable": disposable,
		"hh_savings_sample": sample_savings,
		"sample_cities": sample_cities,
		"hh_wage_income": wage_income,
		"hh_food_spend": food_spend,
		"hh_service_spend": service_spend,
		"hh_needs_spend": needs_spend,
		"food_price": (food_spend / sample_consumed)
			if sample_consumed > 1e-9 else 0.0,
		"firm_cash": firm_cash,
		"service_cash": service_cash,
		"government_budget": government_budget,
		"city_count": city_count,
	}
	# R1b: Tesouro Nacional + orçamento regional. Só leitura; zero/ausente com
	# a flag desligada.
	if sim.has_method("get_r1_diag_status"):
		var treasury_diag: Dictionary = sim.get_r1_diag_status()
		var treasury_block: Dictionary = treasury_diag.get("treasury", {})
		out["treasury_total"] = float(treasury_block.get("total", 0.0))
		out["treasury_collected"] = float(
			treasury_block.get("collected_total", 0.0))
		out["treasury_spent"] = float(
			treasury_block.get("spent_total", 0.0))
		out["treasury_enabled"] = bool(
			treasury_block.get("enabled", false))
		# R1b sanidade: quantas regiões nunca tiveram dotação (ou serviços
		# zerados por falta de limite) e o gasto público acumulado. Só leitura.
		var budget_spent_total := 0.0
		var budget_zero := 0
		for raw_city: Variant in Array(treasury_diag.get("cities", [])):
			var city_row: Dictionary = raw_city
			var limit := float(
				city_row.get("regional_budget_limit_month", 0.0))
			var spent := float(
				city_row.get("regional_budget_spent_total", 0.0))
			budget_spent_total += spent
			if limit <= 0.0:
				budget_zero += 1
		out["regional_budget_spent_total"] = budget_spent_total
		out["regional_budget_zero_cities"] = budget_zero
	# Comida por uso: o status publica o total consumido/produzido por produto
	# (todos os usos, inclusive insumo de planta/serviço). Separar isso do
	# `p_consumed` das famílias é o que mostra quem comeu a prateleira.
	var food_consumed_t := 0.0
	var food_produced_t := 0.0
	var food_sold_t := 0.0
	var food_demand_t := 0.0
	var consumed_by_product: PackedFloat64Array = status.get(
		"consumed_total", PackedFloat64Array())
	var produced_by_product: PackedFloat64Array = status.get(
		"produced_today", PackedFloat64Array())
	var market_totals: Dictionary = status.get("market_totals", {})
	var sold_by_product: PackedFloat64Array = market_totals.get(
		"sold", PackedFloat64Array())
	var demand_by_product: PackedFloat64Array = market_totals.get(
		"demand", PackedFloat64Array())
	if not _products.is_empty():
		for index in _products.size():
			var good := String(_products[index])
			if not bool(_goods_food.get(good, false)):
				continue
			if index < consumed_by_product.size():
				food_consumed_t += consumed_by_product[index]
			if index < produced_by_product.size():
				food_produced_t += produced_by_product[index]
			if index < sold_by_product.size():
				food_sold_t += sold_by_product[index]
			if index < demand_by_product.size():
				food_demand_t += demand_by_product[index]
	out["food_consumed_t"] = food_consumed_t
	out["food_produced_t"] = food_produced_t
	out["food_sold_t"] = food_sold_t
	out["food_demand_t"] = food_demand_t
	# Estoque privado de comida por nação (só leitura): a prateleira de amanhã.
	if sim.has_method("get_nation_rows"):
		var food_stock := 0.0
		for nation_row: Dictionary in sim.get_nation_rows():
			var by_product: Dictionary = nation_row.get(
				"private_by_product", {})
			for good: Variant in by_product:
				if bool(_goods_food.get(String(good), false)):
					food_stock += float(by_product[good])
		out["private_food_stock_t"] = food_stock
	if sim.has_method("get_balance_status"):
		var bal: Dictionary = sim.get_balance_status()
		var invariant: Dictionary = bal.get("invariant", {})
		out["arrears_plants"] = float(invariant.get("arrears_plants", 0.0))
		out["arrears_service"] = float(invariant.get("arrears_service", 0.0))
		out["arrears_rural"] = float(invariant.get("arrears_rural", 0.0))
		var world: Dictionary = bal.get("world", {})
		var families: Dictionary = world.get("families", {})
		out["families_cash"] = float(families.get("cash", 0.0))
		out["families_receivables"] = float(
			families.get("receivables", 0.0))
	if sim.has_method("get_central_bank_status"):
		var bank: Dictionary = sim.get_central_bank_status()
		var totals: Dictionary = bank.get("totals", {})
		out["m0"] = float(totals.get("m0", 0.0))
		out["m1"] = float(totals.get("m1", 0.0))
		out["emission_total"] = float(totals.get("emission_total", 0.0))
	if sim.has_method("get_bank_status"):
		var banks: Dictionary = sim.get_bank_status()
		var totals: Dictionary = banks.get("totals", {})
		out["loans"] = float(totals.get("loans", 0.0))
		out["loans_count"] = int(totals.get("loans_count", 0))
		out["group_debt"] = float(totals.get("group_debt", 0.0))
		out["bank_arrears"] = float(totals.get("arrears", 0.0))
		out["deposits"] = float(totals.get("deposits", 0.0))
		out["credit_capacity"] = TrajectoryDigest.totals(sim).get(
			"credit_capacity", -1.0)
	if sim.has_method("get_crisis_status"):
		var crisis: Dictionary = sim.get_crisis_status()
		out["crisis_loans"] = float(crisis.get("loans", 0.0))
		out["crisis_layoffs"] = int(crisis.get("layoffs", 0))
		out["crisis_liquidations"] = int(crisis.get("liquidations", 0))
		out["crisis_mothballs"] = int(crisis.get("mothballs", 0))
		out["crisis_renegotiations"] = int(
			crisis.get("renegotiations", 0))
		out["crisis_jobs_cut"] = float(crisis.get("jobs_cut", 0.0))
		# Gatilhos do crédito de giro por cidade (espelho de `get_crisis_status`).
		var firm_debt := 0.0
		var credit_arrears := 0.0
		var credit_defaults := 0
		var credit_rate_add := 0.0
		var credit_cities := 0
		for city_row: Dictionary in crisis.get("cities", []):
			firm_debt += float(city_row.get("firm_debt", 0.0))
			credit_arrears += float(
				city_row.get("firm_credit_arrears", 0.0))
			credit_defaults += int(
				city_row.get("firm_credit_defaults", 0))
			credit_rate_add += float(
				city_row.get("firm_credit_rate_add", 0.0))
			credit_cities += 1
		out["firm_debt"] = firm_debt
		out["firm_credit_arrears"] = credit_arrears
		out["firm_credit_defaults"] = credit_defaults
		out["firm_credit_rate_add"] = credit_rate_add \
			/ float(maxi(1, credit_cities))
	out["bankruptcies"] = int(status.get("bankruptcies", 0))
	out["money_total"] = float(status.get("money_total", 0.0))
	return out


## F0 (D-123): diagnóstico de combustíveis por nação. Mede, no dia `day`:
## oferta e demanda de mercado de gasolina/diesel/querosene, estoque, preço
## local ponderado pelo estoque, capacidade instalada de refino/rotas por
## receita e o frete pago por tonelada de comida importada (ordens do dia).
## Só leitura (`get_city_status`, `get_trade_orders`): nada é movido.
## R1a (t163): soma o livro do dia (`get_r1_diag_status`) por nação e acumula
## em meses de 30 d para o recorte R1_FOCUS + agregado do mundo ("_ALL").
## Só leitura: não altera o mundo.
func _r1_blank_flows() -> Array:
	var flows: Array = []
	for _name: String in R1_FLOW_NAMES:
		flows.append(0.0)
	return flows


func _r1_add_city(per_nation: Dictionary, key: String, row: Dictionary) -> void:
	var acc: Dictionary = per_nation.get(key, {})
	if acc.is_empty():
		acc = {
			"firm_out": _r1_blank_flows(),
			"service_out": _r1_blank_flows(),
			"firm_in": 0.0,
			"service_in": 0.0,
			"cut_firm": 0.0,
			"cut_n_firm": 0,
			"cut_service": 0.0,
			"cut_n_service": 0,
			"import_abroad": 0.0,
			"export_abroad": 0.0,
			"private_cash": 0.0,
			"firm_sub": 0.0,
			"service_sub": 0.0,
			"firm_cash": 0.0,
			"service_cash": 0.0,
			"unified": false,
		}
	var firm_out: Array = acc["firm_out"]
	var service_out: Array = acc["service_out"]
	var row_firm: PackedFloat64Array = row.get(
		"firm_out", PackedFloat64Array())
	var row_service: PackedFloat64Array = row.get(
		"service_out", PackedFloat64Array())
	for index in R1_FLOW_NAMES.size():
		if index < row_firm.size():
			firm_out[index] = float(firm_out[index]) + float(row_firm[index])
		if index < row_service.size():
			service_out[index] = float(service_out[index]) \
				+ float(row_service[index])
	acc["firm_in"] = float(acc["firm_in"]) + float(row.get("firm_in", 0.0))
	acc["service_in"] = float(acc["service_in"]) \
		+ float(row.get("service_in", 0.0))
	acc["cut_firm"] = float(acc["cut_firm"]) \
		+ float(row.get("cut_firm", 0.0))
	acc["cut_n_firm"] = int(acc["cut_n_firm"]) \
		+ int(row.get("cut_n_firm", 0))
	acc["cut_service"] = float(acc["cut_service"]) \
		+ float(row.get("cut_service", 0.0))
	acc["cut_n_service"] = int(acc["cut_n_service"]) \
		+ int(row.get("cut_n_service", 0))
	acc["import_abroad"] = float(acc["import_abroad"]) \
		+ float(row.get("import_abroad", 0.0))
	acc["export_abroad"] = float(acc["export_abroad"]) \
		+ float(row.get("export_abroad", 0.0))
	acc["private_cash"] = float(acc["private_cash"]) \
		+ float(row.get("private_cash", 0.0))
	acc["firm_sub"] = float(acc["firm_sub"]) \
		+ float(row.get("firm_sub", 0.0))
	acc["service_sub"] = float(acc["service_sub"]) \
		+ float(row.get("service_sub", 0.0))
	acc["firm_cash"] = float(acc["firm_cash"]) \
		+ float(row.get("firm_cash", 0.0))
	acc["service_cash"] = float(acc["service_cash"]) \
		+ float(row.get("service_cash", 0.0))
	acc["unified"] = bool(acc["unified"]) or bool(row.get("unified", false))
	per_nation[key] = acc


func _r1_collect_nations(sim: Object, day: int) -> void:
	if not sim.has_method("get_r1_diag_status"):
		return
	var diag: Dictionary = sim.get_r1_diag_status()
	if not bool(diag.get("enabled", false)):
		return
	var month := (maxi(1, day) - 1) / 30 + 1
	var per_nation: Dictionary = {}
	for raw: Variant in Array(diag.get("cities", [])):
		var row: Dictionary = raw
		var nation := String(row.get("nation", ""))
		if R1_FOCUS.has(nation):
			_r1_add_city(per_nation, nation, row)
		_r1_add_city(per_nation, "_ALL", row)
	for nation_key: Variant in per_nation:
		var day_acc: Dictionary = per_nation[nation_key]
		var key := "%d|%s" % [month, String(nation_key)]
		var acc: Dictionary = _r1_nations.get(key, {})
		if acc.is_empty():
			acc = {
				"month": month,
				"nation": String(nation_key),
				"firm_out": _r1_blank_flows(),
				"service_out": _r1_blank_flows(),
				"firm_in": 0.0,
				"service_in": 0.0,
				"cut_firm": 0.0,
				"cut_n_firm": 0,
				"cut_service": 0.0,
				"cut_n_service": 0,
				"import_abroad": 0.0,
				"export_abroad": 0.0,
				"private_cash": 0.0,
				"firm_cash": 0.0,
				"service_cash": 0.0,
				"unified": false,
			}
		var firm_out: Array = acc["firm_out"]
		var service_out: Array = acc["service_out"]
		var day_firm: Array = day_acc["firm_out"]
		var day_service: Array = day_acc["service_out"]
		for index in R1_FLOW_NAMES.size():
			firm_out[index] = float(firm_out[index]) + float(day_firm[index])
			service_out[index] = float(service_out[index]) \
				+ float(day_service[index])
		for scalar_key: String in [
				"firm_in", "service_in", "cut_firm", "cut_service",
				"import_abroad", "export_abroad"]:
			acc[scalar_key] = float(acc[scalar_key]) \
				+ float(day_acc[scalar_key])
		for count_key: String in ["cut_n_firm", "cut_n_service"]:
			acc[count_key] = int(acc[count_key]) + int(day_acc[count_key])
		# Caixa: retrato do FIM do dia (o último dia do mês fica no registro).
		acc["private_cash"] = float(day_acc["private_cash"])
		acc["firm_sub"] = float(day_acc["firm_sub"])
		acc["service_sub"] = float(day_acc["service_sub"])
		acc["firm_cash"] = float(day_acc["firm_cash"])
		acc["service_cash"] = float(day_acc["service_cash"])
		acc["unified"] = bool(day_acc["unified"])
		_r1_nations[key] = acc


func _r1c_acc(nation: String) -> Dictionary:
	if not _r1c_nations.has(nation):
		_r1c_nations[nation] = {
			"nation": nation,
			"subsidy_paid": 0.0,
			"strategic_loss": 0.0,
			"strategic_plants": 0,
			"tariff_paid": 0.0,
			"tariff_surplus": 0.0,
			"tariff_uncovered": 0.0,
			"strategic_uncovered": 0.0,
			"samples": [],
		}
	return _r1c_nations[nation]


## R1c: um retrato do dia por nação observada. `retail_margin` do dia mede o
## aporte 3; o prejuízo das plantas `SEED-*` mede o aporte 2 que o Estado
## cobriria; orçamento e caixa explicam o canal (comércio exterior).
func _r1c_collect(sim: Object, status: Dictionary, power: Dictionary,
		history: Array, ratio: Dictionary, day: int) -> void:
	var watch: Dictionary = {}
	for tag: String in R1C_WATCH:
		watch[tag] = true
	# Aporte 3 do dia (o grid zera `retail_margin` no despacho): negativo =
	# o Estado cobriu o déficit do pool daquela nação.
	var nations: Dictionary = power.get("nations", {})
	for tag: Variant in nations:
		if not watch.has(String(tag)):
			continue
		var row: Dictionary = nations[tag]
		var margin := float(row.get("retail_margin", 0.0))
		# QA t177: sob ON `retail_margin` é 0 por construção; o déficit real
		# (não coberto) vem em `retail_uncovered`.
		var uncovered_day := float(row.get("retail_uncovered", 0.0))
		var acc := _r1c_acc(String(tag))
		acc["tariff_uncovered"] = float(acc["tariff_uncovered"]) \
			+ uncovered_day
		if margin < 0.0:
			acc["tariff_paid"] = float(acc["tariff_paid"]) - margin
		else:
			acc["tariff_surplus"] = float(acc["tariff_surplus"]) + margin
	# Contadores do núcleo (QA t177): déficit não coberto e custo não pago do
	# setor elétrico (+ prejuízo estratégico agregado). Só com a flag ON.
	var uncovered: Dictionary = status.get("firms_own_cash_uncovered", {})
	if not uncovered.is_empty():
		for field: String in ["strategic_loss_total", "power_tariff_deficit",
				"power_cost_unpaid"]:
			_r1c_uncovered[field] = float(_r1c_uncovered.get(field, 0.0)) \
				+ float(uncovered.get(field, 0.0))
		var by_nation: Dictionary = uncovered.get("strategic_by_nation", {})
		for tag: Variant in by_nation:
			var acc := _r1c_acc(String(tag))
			acc["strategic_uncovered"] = float(acc["strategic_uncovered"]) \
				+ float(by_nation[tag])
	if not sim.has_method("get_r1_diag_status"):
		return
	var diag: Dictionary = sim.get_r1_diag_status()
	var per_nation: Dictionary = {}
	for raw: Variant in Array(diag.get("cities", [])):
		var row: Dictionary = raw
		var tag := String(row.get("nation", ""))
		if not watch.has(tag):
			continue
		var acc: Dictionary = per_nation.get(tag, {
			"budget": 0.0, "private_cash": 0.0, "firm_cash": 0.0,
			"service_cash": 0.0, "import_abroad": 0.0, "export_abroad": 0.0,
			"strategic_loss": 0.0, "strategic_plants": 0,
		})
		acc["budget"] = float(acc["budget"]) \
			+ float(row.get("government_budget", 0.0))
		acc["private_cash"] = float(acc["private_cash"]) \
			+ float(row.get("private_cash", 0.0))
		acc["firm_cash"] = float(acc["firm_cash"]) \
			+ float(row.get("firm_cash", 0.0))
		acc["service_cash"] = float(acc["service_cash"]) \
			+ float(row.get("service_cash", 0.0))
		acc["import_abroad"] = float(acc["import_abroad"]) \
			+ float(row.get("import_abroad", 0.0))
		acc["export_abroad"] = float(acc["export_abroad"]) \
			+ float(row.get("export_abroad", 0.0))
		# Aporte 2 do dia: prejuízo das plantas estratégicas (`SEED-*`), que a
		# cobertura pública zera para a firma quando a flag está OFF.
		var city_status: Dictionary = sim.get_city_status(String(row.get("id", "")))
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			var building_id := String(building_row.get("id", ""))
			if not building_id.begins_with("SEED-"):
				continue
			if building_id.begins_with("SEED-REFINERY-"):
				continue
			var profit := float(building_row.get("profit", 0.0))
			if profit < 0.0:
				acc["strategic_loss"] = float(acc["strategic_loss"]) - profit
				acc["strategic_plants"] = int(acc["strategic_plants"]) + 1
		per_nation[tag] = acc
	for tag: Variant in per_nation:
		var acc := _r1c_acc(String(tag))
		var snapshot: Dictionary = per_nation[tag]
		acc["strategic_loss"] = float(acc["strategic_loss"]) \
			+ float(snapshot["strategic_loss"])
		acc["strategic_plants"] = maxi(int(acc["strategic_plants"]),
			int(snapshot["strategic_plants"]))
		if not R1C_SAMPLE_DAYS.has(day):
			continue
		var avg := 0.0
		var measured := 0
		for day_ratio: Dictionary in history:
			if (day_ratio as Dictionary).has(String(tag)):
				avg += float((day_ratio as Dictionary)[String(tag)])
				measured += 1
		var today := float((ratio as Dictionary).get(String(tag), 1.0))
		(acc["samples"] as Array).append({
			"day": day,
			"food": today,
			"food_avg30": avg / float(maxi(1, measured)),
			"budget": float(snapshot["budget"]),
			"private_cash": float(snapshot["private_cash"]),
			"firm_cash": float(snapshot["firm_cash"]),
			"service_cash": float(snapshot["service_cash"]),
			"import_abroad": float(snapshot["import_abroad"]),
			"export_abroad": float(snapshot["export_abroad"]),
			"strategic_loss_total": float(acc["strategic_loss"]),
			"strategic_uncovered_total": float(acc["strategic_uncovered"]),
			"tariff_uncovered_total": float(acc["tariff_uncovered"]),
			"power_cost_unpaid_total": float(
				_r1c_uncovered.get("power_cost_unpaid", 0.0)),
		})


## R1c: no fecho, preenche o aporte 1 (`flows.subsidy`, acumulado do grupo) e a
## configuração de incentivo que o alimenta.
func _r1c_finish(sim: Object) -> void:
	for tag: Variant in _r1c_nations:
		_r1c_nations[tag]["subsidy_paid"] = 0.0
	if not sim.has_method("get_investment_status"):
		return
	var invest: Dictionary = sim.get_investment_status()
	var subsidies: Array = []
	for raw: Variant in Array(invest.get("flows", [])):
		var row: Dictionary = raw
		var tag := String(row.get("nation", ""))
		if _r1c_nations.has(tag):
			_r1c_nations[tag]["subsidy_paid"] = float(row.get("subsidy", 0.0))
	var incentives: Array = Array(invest.get("sector_incentives", []))
	var total := 0.0
	for raw: Variant in incentives:
		var row: Dictionary = raw
		var rate := float(row.get("subsidy", 0.0))
		total += rate
		if rate > 0.0:
			subsidies.append({
				"nation": String(row.get("nation", "")),
				"sector": String(row.get("sector", "")),
				"subsidy": rate,
				"tax_holiday": float(row.get("tax_holiday", 0.0)),
			})
	_r1c_config = {
		"incentive_count": incentives.size(),
		"incentive_subsidy_total": total,
		"incentive_with_subsidy": subsidies,
	}


func _r1c_report() -> Dictionary:
	var nations: Array = []
	var keys: Array = _r1c_nations.keys()
	keys.sort()
	var subsidy := 0.0
	var strategic := 0.0
	var tariff := 0.0
	var tariff_uncovered := 0.0
	var strategic_uncovered := 0.0
	for key: Variant in keys:
		var acc: Dictionary = _r1c_nations[key]
		subsidy += float(acc["subsidy_paid"])
		strategic += float(acc["strategic_loss"])
		tariff += float(acc["tariff_paid"])
		tariff_uncovered += float(acc["tariff_uncovered"])
		strategic_uncovered += float(acc["strategic_uncovered"])
		nations.append(acc)
	return {
		"watch": R1C_WATCH,
		"sample_days": R1C_SAMPLE_DAYS,
		"world_subsidy_paid": subsidy,
		"world_strategic_loss": strategic,
		"world_tariff_paid": tariff,
		# QA t177: o que o Estado deixou de pagar (medida real, não tautológica).
		"world_tariff_uncovered": tariff_uncovered,
		"world_strategic_uncovered": strategic_uncovered,
		"world_strategic_uncovered_core": float(
			_r1c_uncovered.get("strategic_loss_total", 0.0)),
		"world_power_cost_unpaid": float(
			_r1c_uncovered.get("power_cost_unpaid", 0.0)),
		"world_power_tariff_deficit": float(
			_r1c_uncovered.get("power_tariff_deficit", 0.0)),
		"config": _r1c_config,
		"nations": nations,
	}


## Converte o acumulador mensal em linhas legíveis (listas de saída por nome).
func _r1_nations_report() -> Array:
	var rows: Array = []
	var keys: Array = _r1_nations.keys()
	keys.sort()
	for key: Variant in keys:
		var acc: Dictionary = _r1_nations[key]
		var firm_out: Dictionary = {}
		var service_out: Dictionary = {}
		var total_out := 0.0
		var total_in := float(acc["firm_in"]) + float(acc["service_in"])
		for index in R1_FLOW_NAMES.size():
			var name := String(R1_FLOW_NAMES[index])
			var firm_value := float(acc["firm_out"][index])
			var service_value := float(acc["service_out"][index])
			firm_out[name] = firm_value
			service_out[name] = service_value
			total_out += firm_value + service_value
		rows.append({
			"month": int(acc["month"]),
			"nation": String(acc["nation"]),
			"firm_out": firm_out,
			"service_out": service_out,
			"total_out": total_out,
			"total_in": total_in,
			"net_out": total_out - total_in,
			"cut_firm": float(acc["cut_firm"]),
			"cut_n_firm": int(acc["cut_n_firm"]),
			"cut_service": float(acc["cut_service"]),
			"cut_n_service": int(acc["cut_n_service"]),
			"import_abroad": float(acc["import_abroad"]),
			"export_abroad": float(acc["export_abroad"]),
			"net_abroad": float(acc["import_abroad"]) \
				- float(acc["export_abroad"]),
			"private_cash": float(acc["private_cash"]),
			"firm_sub": float(acc["firm_sub"]),
			"service_sub": float(acc["service_sub"]),
			"firm_cash": float(acc["firm_cash"]),
			"service_cash": float(acc["service_cash"]),
			"unified": bool(acc["unified"]),
		})
	return rows


func _fuel_report(sim: Object, status: Dictionary, day: int) -> Dictionary:
	var products: PackedStringArray = sim.get_products()
	var tracked: Dictionary = {}
	for good_id: String in FUEL_IDS + CONTROL_GOODS:
		var index := products.find(good_id)
		if index >= 0:
			tracked[index] = good_id
	var markets: Dictionary = {}
	var refining: Dictionary = {}
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		if tag.is_empty():
			continue
		var city_status: Dictionary = sim.get_city_status(
			String(city_row.get("id", "")))
		var entry: Dictionary = markets.get(tag, {})
		for market_row: Dictionary in (city_status.get("markets", []) as Array):
			var product_index := int(market_row.get("product", -1))
			if not tracked.has(product_index):
				continue
			var good_id := String(tracked[product_index])
			var row: Dictionary = entry.get(good_id,
				{"supply": 0.0, "demand": 0.0, "desired": 0.0, "sold": 0.0,
				"shortage": 0.0, "stock": 0.0,
				"price_sum": 0.0, "price_weight": 0.0})
			row["supply"] = float(row["supply"]) \
				+ float(market_row.get("supply", 0.0))
			row["demand"] = float(row["demand"]) \
				+ float(market_row.get("demand", 0.0))
			# A necessidade das POPs entra em `desired` (não em `demand`): sem
			# isso o combustível parece não ter consumidor no mundo.
			row["desired"] = float(row["desired"]) \
				+ float(market_row.get("desired", 0.0))
			row["sold"] = float(row["sold"]) \
				+ float(market_row.get("sold", 0.0))
			row["shortage"] = float(row["shortage"]) \
				+ float(market_row.get("shortage", 0.0))
			row["stock"] = float(row["stock"]) \
				+ float(market_row.get("stock", 0.0))
			var weight := maxf(1.0, float(market_row.get("stock", 0.0)))
			row["price_sum"] = float(row["price_sum"]) \
				+ float(market_row.get("price", 0.0)) * weight
			row["price_weight"] = float(row["price_weight"]) + weight
			entry[good_id] = row
		markets[tag] = entry
		var capacity: Dictionary = refining.get(tag, {})
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			var recipe := String(building_row.get("recipe", ""))
			if not FUEL_RECIPES.has(recipe):
				continue
			capacity[recipe] = float(capacity.get(recipe, 0.0)) \
				+ float(building_row.get("capacity", 0.0)) \
				* float(building_row.get("output_scale", 0.0))
		refining[tag] = capacity
	# Frete da comida importada: ordens do dia (custo e toneladas por destino).
	var imports: Dictionary = {}
	for order: Dictionary in sim.get_trade_orders():
		var good := String(order.get("good", ""))
		if not bool(_goods_food.get(good, false)):
			continue
		var to_tag := String(order.get("to_nation", ""))
		if to_tag.is_empty():
			continue
		var row: Dictionary = imports.get(to_tag,
			{"tons": 0.0, "freight": 0.0})
		row["tons"] = float(row["tons"]) + float(order.get("amount", 0.0))
		row["freight"] = float(row["freight"]) \
			+ float(order.get("freight_cost", 0.0))
		imports[to_tag] = row
	var rows: Dictionary = {}
	var world: Dictionary = {}
	for good_id: String in FUEL_IDS + CONTROL_GOODS:
		world[good_id] = {"supply": 0.0, "demand": 0.0, "desired": 0.0,
			"sold": 0.0, "shortage": 0.0, "stock": 0.0}
	var world_refining: Dictionary = {}
	for tag: Variant in markets:
		var tag_text := String(tag)
		var entry: Dictionary = markets[tag]
		var row: Dictionary = {"nation": tag_text}
		for good_id: String in FUEL_IDS + CONTROL_GOODS:
			var market: Dictionary = entry.get(good_id, {})
			var supply := float(market.get("supply", 0.0))
			var demand := float(market.get("demand", 0.0))
			var desired := float(market.get("desired", 0.0))
			var sold := float(market.get("sold", 0.0))
			var shortage := float(market.get("shortage", 0.0))
			var stock := float(market.get("stock", 0.0))
			var weight := float(market.get("price_weight", 0.0))
			row["%s_supply" % good_id] = supply
			row["%s_demand" % good_id] = demand
			row["%s_desired" % good_id] = desired
			row["%s_sold" % good_id] = sold
			row["%s_shortage" % good_id] = shortage
			row["%s_stock" % good_id] = stock
			row["%s_price" % good_id] = float(market.get("price_sum", 0.0)) / weight \
				if weight > 0.0 else 0.0
			world[good_id]["supply"] = float(world[good_id]["supply"]) + supply
			world[good_id]["demand"] = float(world[good_id]["demand"]) + demand
			world[good_id]["desired"] = float(world[good_id]["desired"]) + desired
			world[good_id]["sold"] = float(world[good_id]["sold"]) + sold
			world[good_id]["shortage"] = float(world[good_id]["shortage"]) + shortage
			world[good_id]["stock"] = float(world[good_id]["stock"]) + stock
		var capacity: Dictionary = refining.get(tag_text, {})
		var refinery_capacity := float(capacity.get("gasoline_a", 0.0))
		var alternative_capacity := float(capacity.get("diesel_a", 0.0)) \
			+ float(capacity.get("diesel_b", 0.0))
		row["refinery_capacity"] = refinery_capacity
		row["alternative_diesel_capacity"] = alternative_capacity
		world_refining["gasoline_a"] = float(world_refining.get("gasoline_a", 0.0)) \
			+ refinery_capacity
		world_refining["alternative_diesel"] = \
			float(world_refining.get("alternative_diesel", 0.0)) \
			+ alternative_capacity
		var imported: Dictionary = imports.get(tag_text, {})
		var tons := float(imported.get("tons", 0.0))
		row["food_import_t"] = tons
		row["food_freight_per_t"] = float(imported.get("freight", 0.0)) / tons \
			if tons > 0.0 else 0.0
		# Frota: diesel/querosene em estoque contra o alvo (o canal físico do
		# frete — sem diesel o embarque é escalado, mesmo com tarifa baixa).
		if sim.has_method("get_fleet"):
			var fleet: Dictionary = sim.get_fleet(tag_text)
			row["fleet_trucks"] = float(fleet.get("trucks", 0.0))
			row["fleet_ships"] = float(fleet.get("ships", 0.0))
			row["fleet_diesel"] = float(fleet.get("diesel", 0.0))
			row["fleet_diesel_target"] = float(fleet.get("diesel_target", 0.0))
			row["fleet_jet"] = float(fleet.get("jet_fuel", 0.0))
			row["fleet_jet_target"] = float(fleet.get("jet_target", 0.0))
		rows[tag_text] = row
	return {
		"day": day,
		"world": world,
		"world_refining": world_refining,
		"nations": rows,
	}


## Linha curta de console para o diagnóstico de combustível (só leitura).
func _print_fuel_report(report: Dictionary) -> void:
	var world: Dictionary = report.get("world", {})
	var refining: Dictionary = report.get("world_refining", {})
	var parts: Array[String] = []
	for fuel: String in FUEL_IDS:
		var row: Dictionary = world.get(fuel, {})
		parts.append("%s oferta=%.1f demanda=%.1f desejo=%.1f vendido=%.1f estoque=%.0f" % [fuel,
			float(row.get("supply", 0.0)), float(row.get("demand", 0.0)),
			float(row.get("desired", 0.0)), float(row.get("sold", 0.0)),
			float(row.get("stock", 0.0))])
	var check: Array[String] = []
	for good_id: String in CONTROL_GOODS:
		var row: Dictionary = world.get(good_id, {})
		check.append("%s oferta=%.1f demanda=%.1f" % [good_id,
			float(row.get("supply", 0.0)), float(row.get("demand", 0.0))])
	print("[fuel] dia %d | %s | %s | refino gasoline_a=%.1f alt_diesel=%.1f"
		% [int(report.get("day", 0)), " | ".join(parts), " | ".join(check),
			float(refining.get("gasoline_a", 0.0)),
			float(refining.get("alternative_diesel", 0.0))])
	var nations: Dictionary = report.get("nations", {})
	for tag: String in ["KNA", "KWT", "CIV", "USA", "SAU", "RUS"]:
		if not nations.has(tag):
			continue
		var row: Dictionary = nations[tag]
		print(("[fuel] %s diesel oferta=%.2f demanda=%.2f desejo=%.2f preço=%.2f "
			+ "| gas oferta=%.2f demanda=%.2f desejo=%.2f preço=%.2f | jet "
			+ "oferta=%.2f demanda=%.2f | refino=%.1f alt=%.1f | frota "
			+ "diesel=%.1f/%.1f | frete comida=%.2f/t (%.0f t)") % [tag,
			float(row.get("diesel_supply", 0.0)),
			float(row.get("diesel_demand", 0.0)),
			float(row.get("diesel_desired", 0.0)),
			float(row.get("diesel_price", 0.0)),
			float(row.get("gasoline_supply", 0.0)),
			float(row.get("gasoline_demand", 0.0)),
			float(row.get("gasoline_desired", 0.0)),
			float(row.get("gasoline_price", 0.0)),
			float(row.get("jet_fuel_supply", 0.0)),
			float(row.get("jet_fuel_demand", 0.0)),
			float(row.get("refinery_capacity", 0.0)),
			float(row.get("alternative_diesel_capacity", 0.0)),
			float(row.get("fleet_diesel", 0.0)),
			float(row.get("fleet_diesel_target", 0.0)),
			float(row.get("food_freight_per_t", 0.0)),
			float(row.get("food_import_t", 0.0))])


## F0/D-124: diagnóstico por refinaria semeada. Lê `get_city_status` e os
## mercados da cidade (só leitura). Vendas/estoque/preço de cada grau são do
## MERCADO da cidade, não da planta (o status não separa venda por construção);
## como o seed cria no máximo uma refinaria por cidade, na prática é a planta.
## `produced_main` = utilização × capacidade (saída principal, gasolina);
## `folha` = workers × wage e `opex_pago_est` = opex × max(0,05, uso) — o opex
## efetivamente pago também é limitado pelo caixa da firma (núcleo), por isso é
## uma estimativa. `costs` do status já inclui insumo (input_value).
func _refining_report(sim: Object, status: Dictionary, day: int) -> Dictionary:
	var products: PackedStringArray = sim.get_products()
	var fuel_index: Dictionary = {}
	for good_id: String in FUEL_IDS:
		var index := products.find(good_id)
		if index >= 0:
			fuel_index[good_id] = index
	var world_fuel: Dictionary = {}
	for good_id: String in FUEL_IDS:
		world_fuel[good_id] = {"desired": 0.0, "demand": 0.0, "supply": 0.0,
			"sold": 0.0, "stock": 0.0}
	var seeded: Array = []
	var nations: Dictionary = {}
	var world := {"capacity": 0.0, "produced_main": 0.0, "revenue": 0.0,
		"costs": 0.0, "input_value": 0.0, "folha": 0.0, "opex_pago_est": 0.0,
		"profit": 0.0}
	var oil_mine_capacity := 0.0
	var gas_mine_capacity := 0.0
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var cid := String(city_row.get("id", ""))
		var nation := String(city_row.get("nation", ""))
		var city_status: Dictionary = sim.get_city_status(cid)
		var market_by_index: Dictionary = {}
		for market_row: Dictionary in (city_status.get("markets", []) as Array):
			var product_index := int(market_row.get("product", -1))
			market_by_index[product_index] = market_row
		for good_id: String in FUEL_IDS:
			if not fuel_index.has(good_id):
				continue
			var market: Dictionary = market_by_index.get(
				int(fuel_index[good_id]), {})
			var agg: Dictionary = world_fuel[good_id]
			agg["desired"] = float(agg["desired"]) \
				+ float(market.get("desired", 0.0))
			agg["demand"] = float(agg["demand"]) \
				+ float(market.get("demand", 0.0))
			agg["supply"] = float(agg["supply"]) \
				+ float(market.get("supply", 0.0))
			agg["sold"] = float(agg["sold"]) + float(market.get("sold", 0.0))
			agg["stock"] = float(agg["stock"]) + float(market.get("stock", 0.0))
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			var building_id := String(building_row.get("id", ""))
			var output := int(building_row.get("output_product", -1))
			# Oferta primária do cenário (todas as minas, não só as semeadas).
			if output >= 0 and output < products.size():
				var output_name := String(products[output])
				if output_name == "oil":
					oil_mine_capacity += float(building_row.get("capacity", 0.0))
				elif output_name == "gas":
					gas_mine_capacity += float(building_row.get("capacity", 0.0))
			if not building_id.begins_with("SEED-REFINERY-"):
				continue
			var capacity := float(building_row.get("capacity", 0.0))
			var utilization := float(building_row.get("utilization", 0.0))
			var workers := float(building_row.get("workers", 0.0))
			var wage := float(building_row.get("wage", 0.0))
			var opex := float(building_row.get("opex", 0.0))
			var last_util := float(building_row.get("last_utilization", 0.0))
			var row := {
				"building_id": building_id,
				"city": cid,
				"nation": nation,
				"capacity": capacity,
				"output_scale": float(building_row.get("output_scale", 0.0)),
				"utilization": utilization,
				"produced_main": utilization * capacity,
				"revenue": float(building_row.get("revenue", 0.0)),
				"costs": float(building_row.get("costs", 0.0)),
				"input_value": float(building_row.get("input_value", 0.0)),
				"jobs": float(building_row.get("jobs", 0.0)),
				"workers": workers,
				"wage": wage,
				"opex": opex,
				"folha": workers * wage,
				"opex_pago_est": opex * clampf(last_util, 0.05, 1.0),
				"profit": float(building_row.get("profit", 0.0)),
				"loss_days": int(building_row.get("loss_days", 0)),
			}
			for good_id: String in FUEL_IDS:
				if not fuel_index.has(good_id):
					continue
				var market: Dictionary = market_by_index.get(
					int(fuel_index[good_id]), {})
				row["%s_sold" % good_id] = float(market.get("sold", 0.0))
				row["%s_stock" % good_id] = float(market.get("stock", 0.0))
				row["%s_price" % good_id] = float(market.get("price", 0.0))
				row["%s_desired" % good_id] = float(market.get("desired", 0.0))
			seeded.append(row)
			world["capacity"] = float(world["capacity"]) + capacity
			world["produced_main"] = float(world["produced_main"]) \
				+ utilization * capacity
			for key in ["revenue", "costs", "input_value", "profit"]:
				world[key] = float(world[key]) + float(row[key])
			world["folha"] = float(world["folha"]) + workers * wage
			world["opex_pago_est"] = float(world["opex_pago_est"]) \
				+ opex * clampf(last_util, 0.05, 1.0)
			var nation_row: Dictionary = nations.get(nation, {
				"capacity": 0.0, "plants": 0})
			nation_row["capacity"] = float(nation_row["capacity"]) + capacity
			nation_row["plants"] = int(nation_row["plants"]) + 1
			nations[nation] = nation_row
	if float(world["capacity"]) > 0.0:
		world["utilization"] = float(world["produced_main"]) \
			/ float(world["capacity"])
	else:
		world["utilization"] = 0.0
	return {
		"day": day,
		"seeded_count": seeded.size(),
		"world": world,
		"world_fuel": world_fuel,
		"oil_mine_capacity_t_per_day": oil_mine_capacity,
		"gas_mine_capacity_t_per_day": gas_mine_capacity,
		"nations": nations,
		"seeded": seeded,
	}


## Linha curta de console do diagnóstico de refino (só leitura).
func _print_refining_report(report: Dictionary) -> void:
	var world: Dictionary = report.get("world", {})
	var fuel: Dictionary = report.get("world_fuel", {})
	var gasoline: Dictionary = fuel.get("gasoline", {})
	var diesel: Dictionary = fuel.get("diesel", {})
	var jet: Dictionary = fuel.get("jet_fuel", {})
	print(("[refino] dia %d | plantas=%d capacidade=%.1f t/dia uso=%.3f | "
		+ "receita=%.0f custos=%.0f lucro=%.0f | gasolina desejo=%.1f "
		+ "vendido=%.1f oferta=%.1f | diesel vendido=%.1f | querosene vendido=%.1f "
		+ "| mina petroleo=%.1f t/dia") % [
		int(report.get("day", 0)), int(report.get("seeded_count", 0)),
		float(world.get("capacity", 0.0)), float(world.get("utilization", 0.0)),
		float(world.get("revenue", 0.0)), float(world.get("costs", 0.0)),
		float(world.get("profit", 0.0)), float(gasoline.get("desired", 0.0)),
		float(gasoline.get("sold", 0.0)), float(gasoline.get("supply", 0.0)),
		float(diesel.get("sold", 0.0)), float(jet.get("sold", 0.0)),
		float(report.get("oil_mine_capacity_t_per_day", 0.0))])


## F0 (D-124 item 1): diagnostico de PETROLEO. Mede, no dia `day`, oferta,
## demanda, desejo, vendido, estoque e preco do petroleo no mundo e por nacao;
## o estado de cada mina de petroleo (capacidade, uso, receita, lucro,
## loss_days); e os pedidos de comercio de petroleo por rota (origem ->
## destino, quantidade, frete, preco entregue). So leitura.
func _oil_report(sim: Object, status: Dictionary, day: int) -> Dictionary:
	var products: PackedStringArray = sim.get_products()
	var oil_index := products.find("oil")
	if oil_index < 0:
		return {"day": day, "reason": "core_without_oil"}
	var world := {"supply": 0.0, "demand": 0.0, "desired": 0.0, "sold": 0.0,
		"stock": 0.0, "price_sum": 0.0, "price_weight": 0.0}
	var nations: Dictionary = {}
	var cities: Array = []
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var city_id := String(city_row.get("id", ""))
		var nation := String(city_row.get("nation", ""))
		var city_status: Dictionary = sim.get_city_status(city_id)
		var market: Dictionary = {}
		for market_row: Dictionary in (city_status.get("markets", []) as Array):
			if int(market_row.get("product", -1)) == oil_index:
				market = market_row
				break
		var mine_rows: Array = []
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			if int(building_row.get("output_product", -1)) != oil_index:
				continue
			mine_rows.append({
				"id": String(building_row.get("id", "")),
				"capacity": float(building_row.get("capacity", 0.0)),
				"utilization": float(building_row.get("utilization", 0.0)),
				"revenue": float(building_row.get("revenue", 0.0)),
				"profit": float(building_row.get("profit", 0.0)),
				"loss_days": int(building_row.get("loss_days", 0)),
			})
		# Agregado do mundo/nação pelo mercado da cidade.
		var stock := float(market.get("stock", 0.0))
		var weight := maxf(1.0, stock)
		for key in ["supply", "demand", "desired", "sold", "stock"]:
			world[key] = float(world[key]) + float(market.get(key, 0.0))
		world["price_sum"] = float(world["price_sum"]) \
			+ float(market.get("price", 0.0)) * weight
		world["price_weight"] = float(world["price_weight"]) + weight
		var nation_row: Dictionary = nations.get(nation,
			{"supply": 0.0, "demand": 0.0, "desired": 0.0, "sold": 0.0,
			"stock": 0.0, "price_sum": 0.0, "price_weight": 0.0,
			"mines": 0, "mine_capacity": 0.0})
		for key in ["supply", "demand", "desired", "sold", "stock"]:
			nation_row[key] = float(nation_row[key]) + float(market.get(key, 0.0))
		nation_row["price_sum"] = float(nation_row["price_sum"]) \
			+ float(market.get("price", 0.0)) * weight
		nation_row["price_weight"] = float(nation_row["price_weight"]) + weight
		nation_row["mines"] = int(nation_row["mines"]) + mine_rows.size()
		for mine: Dictionary in mine_rows:
			nation_row["mine_capacity"] = float(nation_row["mine_capacity"]) \
				+ float(mine["capacity"])
		nations[nation] = nation_row
		# Cidade entra no retrato se tem mina de petroleo ou e dos EUA com
		# refinaria (as duas minas que quebram e as plantas vizinhas).
		var is_us := nation == "USA"
		var has_refinery := false
		if is_us:
			for building_row: Dictionary in (city_status.get("buildings", []) as Array):
				if String(building_row.get("id", "")).begins_with("SEED-REFINERY-"):
					has_refinery = true
					break
		if mine_rows.is_empty() and not has_refinery:
			continue
		cities.append({
			"city": city_id, "nation": nation,
			"mine": mine_rows,
			"oil": {
				"supply": float(market.get("supply", 0.0)),
				"demand": float(market.get("demand", 0.0)),
				"desired": float(market.get("desired", 0.0)),
				"sold": float(market.get("sold", 0.0)),
				"stock": stock,
				"price": float(market.get("price", 0.0)),
			},
		})
	if float(world["price_weight"]) > 0.0:
		world["price"] = float(world["price_sum"]) / float(world["price_weight"])
	else:
		world["price"] = 0.0
	for tag: Variant in nations:
		var row: Dictionary = nations[tag]
		row["price"] = float(row["price_sum"]) / float(row["price_weight"]) \
			if float(row["price_weight"]) > 0.0 else 0.0
	# Pedidos de petroleo do ultimo tick: quem compra de quem e por quanto.
	var routes: Dictionary = {}
	var us_routes: Array = []
	for order: Dictionary in sim.get_trade_orders():
		if String(order.get("good", "")) != "oil":
			continue
		var key := "%s>%s" % [String(order.get("from_city", "")),
			String(order.get("to_city", ""))]
		var row: Dictionary = routes.get(key, {
			"from_city": String(order.get("from_city", "")),
			"to_city": String(order.get("to_city", "")),
			"from_nation": String(order.get("from_nation", "")),
			"to_nation": String(order.get("to_nation", "")),
			"amount": 0.0, "freight": 0.0, "orders": 0,
			"delivered_price": float(order.get("delivered_price", 0.0)),
			"origin_price": float(order.get("origin_price", 0.0)),
			"transit_hours": float(order.get("transit_hours", 0.0)),
		})
		row["amount"] = float(row["amount"]) + float(order.get("amount", 0.0))
		row["freight"] = float(row["freight"]) + float(order.get("freight_cost", 0.0))
		row["orders"] = int(row["orders"]) + 1
		routes[key] = row
		if String(order.get("from_nation", "")) == "USA" \
				or String(order.get("to_nation", "")) == "USA":
			us_routes.append(order)
	return {
		"day": day,
		"world": world,
		"nations": nations,
		"cities": cities,
		"routes": routes.values(),
		"us_orders": us_routes,
	}


func _print_oil_report(report: Dictionary) -> void:
	var world: Dictionary = report.get("world", {})
	var usa: Dictionary = (report.get("nations", {}) as Dictionary).get("USA", {})
	print(("[oleo] dia %d | mundo oferta=%.1f demanda=%.1f desejo=%.1f "
		+ "vendido=%.1f estoque=%.1f preco=%.2f | USA oferta=%.1f demanda=%.1f "
		+ "vendido=%.1f preco=%.2f minas=%d cap=%.1f") % [
		int(report.get("day", 0)), float(world.get("supply", 0.0)),
		float(world.get("demand", 0.0)), float(world.get("desired", 0.0)),
		float(world.get("sold", 0.0)), float(world.get("stock", 0.0)),
		float(world.get("price", 0.0)), float(usa.get("supply", 0.0)),
		float(usa.get("demand", 0.0)), float(usa.get("sold", 0.0)),
		float(usa.get("price", 0.0)), int(usa.get("mines", 0)),
		float(usa.get("mine_capacity", 0.0))])


func _food_gate(history: Array, gate_value: float = GATE) -> Dictionary:
	var tags: Dictionary = {}
	for day_ratio in history:
		for tag in (day_ratio as Dictionary):
			if not tags.has(tag):
				tags[tag] = {"sum": 0.0, "days": 0}
			tags[tag]["sum"] = float(tags[tag]["sum"]) \
				+ float((day_ratio as Dictionary)[tag])
			tags[tag]["days"] = int(tags[tag]["days"]) + 1
	var values: Array = []
	var mean_acc := 0.0
	for tag in tags:
		var entry: Dictionary = tags[tag]
		var value := float(entry["sum"]) / float(maxi(1, int(entry["days"])))
		values.append({"nation": String(tag), "food_avg30": value})
		mean_acc += value
	values.sort_custom(func(a, b): return float(a["food_avg30"]) < float(b["food_avg30"]))
	var median := 0.0
	if not values.is_empty():
		var middle := values.size() / 2
		median = float(values[middle]["food_avg30"]) if values.size() % 2 == 1 \
			else (float(values[middle - 1]["food_avg30"])
				+ float(values[middle]["food_avg30"])) / 2.0
	var below: Array = []
	for row: Dictionary in values:
		if float(row["food_avg30"]) < gate_value:
			below.append(String(row["nation"]))
	return {
		"nations": values.size(),
		"gate": gate_value,
		"median": median,
		"mean": mean_acc / float(maxi(1, values.size())),
		"below_gate": below.size(),
		"below": below,
		"worst": values.slice(0, mini(10, values.size())),
		# F0/D-123: a média de 30 d de TODAS as nações no fecho. `gate_first`
		# guarda o valor do dia em que a nação cruzou (no dia 1 um importador
		# sem estoque mede 0) — este bloco é o número do portão.
		"ratios": values,
	}


## Série diária do portão de comida (só medição; não altera o mundo). Cada
## linha traz o retrato do DIA (razão de cada nação) e o da JANELA de 30 d que
## termina no dia — que é exatamente a métrica de `_food_gate`. Serve para
## separar piora transitória de piora estrutural; antes só existia o número do
## fecho.
func _food_series(food_history: Array) -> Dictionary:
	var rows: Array = []
	for index in food_history.size():
		var ratio: Dictionary = food_history[index]
		var ratios_sorted: Array = []
		var worst: Array = []
		var total := 0.0
		for tag: Variant in ratio:
			var value := float(ratio[tag])
			ratios_sorted.append(value)
			worst.append({"nation": String(tag), "ratio": value})
			total += value
		ratios_sorted.sort()
		worst.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
			return float(a["ratio"]) < float(b["ratio"]))
		var below: Array = []
		for row: Dictionary in worst:
			if float(row["ratio"]) < GATE:
				below.append(String(row["nation"]))
		# Janela móvel de WINDOW dias (a métrica do portão no dia).
		var window_start := maxi(0, index - WINDOW + 1)
		var window_sums: Dictionary = {}
		var window_days: Dictionary = {}
		for window_index in range(window_start, index + 1):
			var window_ratio: Dictionary = food_history[window_index]
			for tag: Variant in window_ratio:
				window_sums[tag] = float(window_sums.get(tag, 0.0)) \
					+ float(window_ratio[tag])
				window_days[tag] = int(window_days.get(tag, 0)) + 1
		var window_means: Array = []
		for tag: Variant in window_sums:
			window_means.append(float(window_sums[tag])
				/ float(maxi(1, int(window_days[tag]))))
		window_means.sort()
		var below_window := 0
		for value: Variant in window_means:
			if float(value) < GATE:
				below_window += 1
		rows.append({
			"day": index + 1,
			"below_gate": below.size(),
			"median": _median_sorted(ratios_sorted),
			"mean": total / float(maxi(1, worst.size())),
			"worst": worst.slice(0, mini(5, worst.size())),
			"below": below,
			# Janela de 30 d terminando no dia: é a métrica de `_food_gate`.
			"below_gate_window": below_window,
			"median_window": _median_sorted(window_means),
		})
	return {"gate": GATE, "window": WINDOW, "series": rows}


## ESCALA §17.13/B2: amostra diaria da utilizacao dos cais por nacao (só
## medição). `status.ports[].throughput` = `used_today_t` do dia; a capacidade
## e' o K_p(0) da B1. Guarda o MAXIMO do run por nacao para o criterio do dono.
func _port_budget_sample(status: Dictionary) -> void:
	var day := int(status.get("day", 0))
	var blocked_map: Dictionary = (status.get("port_budget", {}) as Dictionary) \
		.get("blocked_by_nation", {})
	var per_nation: Dictionary = {}
	var total_used := 0.0
	var total_capacity := 0.0
	for port: Dictionary in status.get("ports", []):
		var nation := String(port.get("nation", ""))
		var capacity := float(port.get("capacity_t_per_day", 0.0))
		var used := float(port.get("throughput", 0.0))
		if nation.is_empty():
			continue
		var row: Dictionary = per_nation.get(nation, {})
		if row.is_empty():
			row = {"capacity": 0.0, "used": 0.0}
		row["capacity"] = float(row["capacity"]) + capacity
		row["used"] = float(row["used"]) + used
		per_nation[nation] = row
		total_used += used
		total_capacity += capacity
		if capacity <= 0.0:
			continue
		var utilization := used / capacity
		var previous := float(_port_util_max_by_nation.get(nation, 0.0))
		if utilization > previous:
			_port_util_max_by_nation[nation] = utilization
			_port_max_port_by_nation[nation] = {
				"day": day,
				"id": String(port.get("id", "")),
				"capacity_t_per_day": capacity,
				"used_today_t": used,
				"utilization": utilization,
			}
	_port_run_used_sum += total_used
	_port_run_capacity_sum += total_capacity
	_port_run_days += 1
	for nation: Variant in per_nation:
		var capacity := float((per_nation[nation] as Dictionary)["capacity"])
		var used := float((per_nation[nation] as Dictionary)["used"])
		var blocked := float(blocked_map.get(nation, 0.0))
		var pressure := (used + blocked) / capacity if capacity > 0.0 \
			else (1.0 if blocked > 0.0 else 0.0)
		var previous := float((_port_pressure_max_by_nation.get(
			nation, {}) as Dictionary).get("pressure", 0.0))
		if pressure > previous:
			_port_pressure_max_by_nation[nation] = {
				"day": day,
				"pressure": pressure,
				"used_today_t": used,
				"blocked_today_t": blocked,
				"capacity_t_per_day": capacity,
			}


func _port_percentile(sorted_values: Array, fraction: float) -> float:
	if sorted_values.is_empty():
		return 0.0
	var index := int(ceil(fraction * float(sorted_values.size()))) - 1
	return float(sorted_values[clampi(index, 0, sorted_values.size() - 1)])


## ESCALA §17.13/B2: relatorio de utilizacao/saturacao por nacao no fecho.
## "Saturado" = porto (ou nacao) acima de 90% em qualquer dia do run; o
## criterio do dono e' que NENHUMA nacao fique estrangulada no comercio base.
func _port_budget_report(status: Dictionary) -> Dictionary:
	var saturation := 0.90
	var by_nation: Dictionary = {}
	var all_utils: Array = []
	var saturated_ports: Array = []
	var total_capacity := 0.0
	var total_used := 0.0
	for port: Dictionary in status.get("ports", []):
		var nation := String(port.get("nation", ""))
		var capacity := float(port.get("capacity_t_per_day", 0.0))
		var used := float(port.get("throughput", 0.0))
		if capacity <= 0.0:
			continue
		var utilization := used / capacity
		total_capacity += capacity
		total_used += used
		all_utils.append(utilization)
		var row: Dictionary = by_nation.get(nation, {})
		if row.is_empty():
			row = {"ports": 0, "capacity_t": 0.0, "used_t": 0.0,
				"utils": []}
		row["ports"] = int(row["ports"]) + 1
		row["capacity_t"] = float(row["capacity_t"]) + capacity
		row["used_t"] = float(row["used_t"]) + used
		(row["utils"] as Array).append(utilization)
		by_nation[nation] = row
		if utilization > saturation:
			saturated_ports.append({
				"id": String(port.get("id", "")),
				"nation": nation,
				"utilization": utilization,
			})
	var nations_out: Dictionary = {}
	var port_saturated_nations: Array = []
	var aggregate_saturated_nations: Array = []
	for nation: Variant in by_nation:
		var row: Dictionary = by_nation[nation]
		var utils: Array = row["utils"]
		utils.sort()
		var max_final := float(utils[utils.size() - 1]) if not utils.is_empty() else 0.0
		var p95 := _port_percentile(utils, 0.95)
		var run_max := float(_port_util_max_by_nation.get(
			String(nation), max_final))
		var capacity := float(row["capacity_t"])
		var pressure: Dictionary = _port_pressure_max_by_nation.get(
			String(nation), {})
		var pressure_max := float(pressure.get("pressure", 0.0))
		nations_out[String(nation)] = {
			"ports": int(row["ports"]),
			"capacity_t_per_day": capacity,
			"used_today_t": float(row["used_t"]),
			"realized_over_capacity": float(row["used_t"]) / capacity \
				if capacity > 0.0 else 0.0,
			"max": max_final,
			"p95": p95,
			"run_max": run_max,
			"run_max_port": _port_max_port_by_nation.get(
				String(nation), {}),
			"demand_pressure_max": pressure_max,
			"demand_pressure_worst": pressure,
			"blocked_today_t": float(
				(status.get("port_budget", {}) as Dictionary)
					.get("blocked_by_nation", {}).get(nation, 0.0)),
		}
		if run_max > saturation or max_final > saturation:
			port_saturated_nations.append(String(nation))
		if pressure_max > saturation:
			aggregate_saturated_nations.append(String(nation))
	all_utils.sort()
	var overall_max := float(all_utils[all_utils.size() - 1]) \
		if not all_utils.is_empty() else 0.0
	var status_budget: Dictionary = status.get("port_budget", {})
	return {
		"saturation_threshold": saturation,
		"nations": nations_out,
		"port_saturated_nations": port_saturated_nations,
		"aggregate_saturated_nations": aggregate_saturated_nations,
		"saturated_ports": saturated_ports,
		"overall": {
			"ports": all_utils.size(),
			"capacity_t_per_day": total_capacity,
			"used_today_t": total_used,
			"realized_over_capacity": total_used / total_capacity \
				if total_capacity > 0.0 else 0.0,
			"run_realized_over_capacity": _port_run_used_sum \
				/ _port_run_capacity_sum if _port_run_capacity_sum > 0.0 \
				else 0.0,
			"run_days": _port_run_days,
			"max": overall_max,
			"p95": _port_percentile(all_utils, 0.95),
		},
		"food_reserve_t": float(status_budget.get("food_reserve_t", 0.0)),
		"blocked_by_nation": status_budget.get("blocked_by_nation", {}),
	}


func _median_sorted(values: Array) -> float:
	var count := values.size()
	if count == 0:
		return 0.0
	if count % 2 == 1:
		return float(values[count / 2])
	return (float(values[count / 2 - 1]) + float(values[count / 2])) / 2.0


## C2b1 (D-104): política monetária medida no fecho do mundo — taxa básica por
## moeda e inflação por país. A inflação de 12 meses só existe com 13 amostras
## do CPI (dia 390); antes disso a ANUALIZADA é publicada no lugar e a ausência
## do número de 12 meses é declarada (`nations_has_12m`).
func _monetary_report(sim: Object) -> Dictionary:
	var bank: Dictionary = sim.get_central_bank_status()
	var rates: Array = []
	var controlled := 0
	var with_inflation := 0
	var currencies: Dictionary = bank.get("currencies", {})
	for code: Variant in currencies:
		var row: Dictionary = currencies[code]
		var policy: Dictionary = row.get("policy", {})
		rates.append(float(policy.get("rate", 0.0)) * 100.0)
		if String(policy.get("independence_effective", "")) == "controlled":
			controlled += 1
		if bool(policy.get("has_inflation", false)):
			with_inflation += 1
	var infl_12m: Array = []
	var infl_ann: Array = []
	var cpi: Dictionary = bank.get("cpi", {})
	for nation: Variant in cpi:
		var row: Dictionary = cpi[nation]
		if bool(row.get("has_12m", false)):
			infl_12m.append(float(row.get("inflation_12m", 0.0)) * 100.0)
		if bool(row.get("has_annualized", false)):
			infl_ann.append(float(row.get("inflation_annualized", 0.0)) * 100.0)
	var totals: Dictionary = bank.get("totals", {})
	return {
		"currencies": currencies.size(),
		"controlled": controlled,
		"currencies_with_inflation": with_inflation,
		"rate_pct": _spread(rates),
		"inflation_12m_pct": _spread(infl_12m),
		"nations_has_12m": infl_12m.size(),
		"inflation_annualized_pct": _spread(infl_ann),
		"nations_annualized": infl_ann.size(),
		"emission_total": float(totals.get("emission_total", 0.0)),
		"emission_today": float(totals.get("emission_today", 0.0)),
		"securities": float(totals.get("securities", 0.0)),
		"government_debt": float(totals.get("government_debt", 0.0)),
	}


## C2c (D-108): regimes reais — mistura inicial/efetiva, âncoras, trava de
## união e as desvalorizações forçadas do mundo default (quais moedas).
func _monetary_timeline_row(sim: Object, day: int) -> Dictionary:
	# Calibração pré-C6 (D-113): uma linha por amostra do ano com a distribuição
	# da taxa básica, do alvo da regra e do hiato por moeda, e da inflação por
	# país. Só medição — lê o status público da C2a/C2b1.
	var bank: Dictionary = sim.get_central_bank_status()
	var rates: Array = []
	var targets: Array = []
	var gaps: Array = []
	var infl_used: Array = []
	var currencies: Dictionary = bank.get("currencies", {})
	for code: Variant in currencies:
		var row: Dictionary = currencies[code]
		var policy: Dictionary = row.get("policy", {})
		rates.append(float(policy.get("rate", 0.0)) * 100.0)
		targets.append(float(policy.get("target_rate", 0.0)) * 100.0)
		gaps.append(float(policy.get("gap", 0.0)))
		if bool(policy.get("has_inflation", false)):
			infl_used.append(float(policy.get("inflation_used", 0.0)) * 100.0)
	var infl_12m: Array = []
	var infl_ann: Array = []
	var cpi: Dictionary = bank.get("cpi", {})
	for nation: Variant in cpi:
		var row: Dictionary = cpi[nation]
		if bool(row.get("has_12m", false)):
			infl_12m.append(float(row.get("inflation_12m", 0.0)) * 100.0)
		if bool(row.get("has_annualized", false)):
			infl_ann.append(float(row.get("inflation_annualized", 0.0)) * 100.0)
	return {
		"day": day,
		"rate_pct": _spread(rates),
		"target_pct": _spread(targets),
		"gap_pp": _spread(gaps),
		"inflation_used_pct": _spread(infl_used),
		"inflation_12m_pct": _spread(infl_12m),
		"nations_has_12m": infl_12m.size(),
		"inflation_annualized_pct": _spread(infl_ann),
	}


func _fx_summary(sim: Object) -> Dictionary:
	var bank: Dictionary = sim.get_central_bank_status()
	var currencies: Dictionary = bank.get("currencies", {})
	var by_regime: Dictionary = {}
	var by_anchor: Dictionary = {}
	var devalued: Array = []
	var devaluations := 0
	var locked := 0
	for code: Variant in currencies:
		var row: Dictionary = currencies[code]
		var fx: Dictionary = row.get("fx", {})
		var regime := String(fx.get("regime_saved", ""))
		by_regime[regime] = int(by_regime.get(regime, 0)) + 1
		var anchor := String(fx.get("anchor", ""))
		if not anchor.is_empty():
			by_anchor[anchor] = int(by_anchor.get(anchor, 0)) + 1
		if bool(fx.get("locked", false)):
			locked += 1
		var count := int(fx.get("devaluations", 0))
		devaluations += count
		if count > 0:
			devalued.append({"currency": String(code), "count": count,
				"last_day": int(fx.get("last_event_day", -1))})
	return {
		"source": String(bank.get("monetary_policy", {}).get(
			"regime_source", "")),
		"by_regime": by_regime,
		"by_anchor": by_anchor,
		"locked_currencies": locked,
		"devaluations": devaluations,
		"devalued_currencies": devalued,
	}


## D-105: estado da flag de juro no envelope de crédito da safra. `-1` = build
## sem a flag (base C2a), onde o termo não existe.
func _harvest_credit_rate(sim: Object) -> Variant:
	if not sim.has_method("get_central_bank_status"):
		return -1
	var bank: Dictionary = sim.get_central_bank_status()
	var policy: Dictionary = bank.get("monetary_policy", {})
	if not policy.has("harvest_credit_rate"):
		return -1
	return bool(policy.get("harvest_credit_rate", false))


## C2b2 (D-106): relatório do cenário de câmbio — quantas moedas desvalorizaram,
## quantas ficaram sem reserva, cobertura e eventos. Só medição.
func _fx_report(sim: Object, seed_days: int) -> Dictionary:
	var bank: Dictionary = sim.get_central_bank_status()
	var totals: Dictionary = bank.get("totals", {})
	var currencies: Dictionary = bank.get("currencies", {})
	var devalued: Array = []
	var funded := 0
	var coverage_sum := 0.0
	var coverage_n := 0
	for code: Variant in currencies:
		var fx: Dictionary = (currencies[code] as Dictionary).get("fx", {})
		if bool(fx.get("funded", false)):
			funded += 1
		if int(fx.get("devaluations", 0)) > 0:
			devalued.append({
				"currency": String(code),
				"devaluations": int(fx.get("devaluations", 0)),
				"deviation": float(fx.get("deviation", 0.0)),
			})
		var cover := float(fx.get("coverage", 0.0))
		if cover > 0.0:
			coverage_sum += cover
			coverage_n += 1
	devalued.sort_custom(func(a, b):
		return int(a["devaluations"]) > int(b["devaluations"]))
	return {
		"seed_days": seed_days,
		"funded_currencies": funded,
		"devaluations": int(totals.get("devaluations", 0)),
		"currencies_devalued": devalued.size(),
		"devalued_top": devalued.slice(0, mini(10, devalued.size())),
		"reserves": float(totals.get("reserves", 0.0)),
		"vault_gold_tonnes": float(totals.get("vault_gold_tonnes", 0.0)),
		"coverage_mean": coverage_sum / float(maxi(1, coverage_n)),
		"events": (bank.get("fx_events", []) as Array).slice(0, 10),
	}


func _spread(values: Array) -> Dictionary:
	if values.is_empty():
		return {"n": 0, "median": 0.0, "p10": 0.0, "p90": 0.0}
	var sorted := values.duplicate()
	sorted.sort()
	var n := sorted.size()
	var median := float(sorted[n / 2]) if n % 2 == 1 \
		else (float(sorted[n / 2 - 1]) + float(sorted[n / 2])) * 0.5
	return {
		"n": n,
		"median": median,
		"p10": float(sorted[clampi(int(floor(0.10 * (n - 1))), 0, n - 1)]),
		"p90": float(sorted[clampi(int(ceil(0.90 * (n - 1))), 0, n - 1)]),
	}


## Delta diário do invariante de conservação de dinheiro em TICKS. O núcleo
## (`check_invariants`) compara em int64 com tolerância zero e só publica a
## violação quando o delta é != 0 (`delta_ticks=`); sem violação de dinheiro
## num dia aceito, o delta diário é 0 exato.
func _invariant_money_delta_ticks(summary: Dictionary) -> int:
	for violation: Variant in Array(summary.get("invariant_violations", [])):
		var text := String(violation)
		if not text.contains("dinheiro"):
			continue
		var marker := "delta_ticks="
		var index := text.find(marker)
		if index >= 0:
			var tail := text.substr(index + marker.length())
			return int(tail.get_slice(" ", 0))
	return 0


## Ulp binary64 na magnitude de `units` (unidades), convertido para ticks
## (1 unidade = 1e4 ticks). É o piso do ruído híbrido da lista em double —
## em ~6,5e9 unidades dá ~0,0095 tick, o `tick_resid` do `[audit-trace]` —
## diagnóstico de representação, não erro de conservação.
func _money_ulp_ticks(units: float) -> float:
	var magnitude := absf(units)
	if magnitude <= 0.0 or not is_finite(magnitude):
		return 0.0
	var exponent := int(floor(log(magnitude) / log(2.0)))
	return pow(2.0, float(exponent - 52)) * 10000.0


func _balance_report(sim: Object, status: Dictionary) -> Dictionary:
	if not sim.has_method("get_balance_status"):
		# Build sem a C1 (A/B): o resto do harness continua comparável.
		return {"invariant": {"ok": true}, "arrears": {}, "world": {},
			"sample_nations": {}, "nations": 0}
	var balance: Dictionary = sim.get_balance_status()
	var world: Dictionary = balance.get("world", {})
	var by_nation: Dictionary = balance.get("by_nation", {})
	var cities: Array = status.get("cities", [])
	var population_by_nation := {}
	for city: Dictionary in cities:
		var tag := String(city.get("nation", ""))
		population_by_nation[tag] = float(population_by_nation.get(tag, 0.0)) \
			+ float(city.get("simulation_population", 0.0))
	var sample: Dictionary = {}
	for tag in SAMPLE_NATIONS:
		if not by_nation.has(tag):
			continue
		var row: Dictionary = by_nation[tag]
		var fam: Dictionary = row.get("families", {})
		var firms: Dictionary = row.get("firms", {})
		var gov: Dictionary = row.get("government", {})
		var people := float(population_by_nation.get(tag, 0.0))
		sample[tag] = {
			"families_net_worth": float(fam.get("net_worth", 0.0)),
			"families_cash": float(fam.get("cash", 0.0)),
			"families_property": float(fam.get("property", 0.0)),
			"families_receivables": float(fam.get("receivables", 0.0)),
			"firms_net_worth": float(firms.get("net_worth", 0.0)),
			"firms_inventory": float(firms.get("inventory", 0.0)),
			"firms_payables": float(firms.get("payables", 0.0)),
			"government_net_worth": float(gov.get("net_worth", 0.0)),
			"net_worth_per_capita": float(fam.get("net_worth", 0.0))
				/ people if people > 0.0 else 0.0,
		}
	var families: Dictionary = world.get("families", {})
	var firms: Dictionary = world.get("firms", {})
	var government: Dictionary = world.get("government", {})
	var external: Dictionary = world.get("external", {})
	var solvency: Dictionary = world.get("firms_solvency", {})
	var invariant: Dictionary = balance.get("invariant", {})
	return {
		"invariant": invariant,
		"arrears": {
			"plants": float(invariant.get("arrears_plants", 0.0)),
			"service": float(invariant.get("arrears_service", 0.0)),
			"rural": float(invariant.get("arrears_rural", 0.0)),
		},
		"world": {
			"families_net_worth": float(families.get("net_worth", 0.0)),
			"families_cash": float(families.get("cash", 0.0)),
			"families_receivables": float(families.get("receivables", 0.0)),
			"families_property": float(families.get("property", 0.0)),
			"families_inventory": float(families.get("inventory", 0.0)),
			"firms_net_worth": float(firms.get("net_worth", 0.0)),
			"firms_inventory": float(firms.get("inventory", 0.0)),
			"firms_fixed_capital": float(firms.get("fixed_capital", 0.0)),
			"firms_payables": float(firms.get("payables", 0.0)),
			"government_net_worth": float(government.get("net_worth", 0.0)),
			"government_inventory": float(government.get("inventory", 0.0)),
			"external_cash": float(external.get("cash", 0.0)),
			"firms_solvency": solvency,
		},
		"sample_nations": sample,
		"nations": by_nation.size(),
	}


## R2b1 (diagnostico, so leitura): uma linha por dia para o grupo sondado. A
## leitura e' depois do tick; quando o invariante reverte o dia, o caixa aqui
## ja voltou ao valor de abertura — o debito exato aparece no trace
## `[crisis-auction-buyer]` (OGS_CRISIS_TRACE=1).
func _group_probe_row(sim, day_now: int) -> void:
	if _group_probe_id.is_empty():
		return
	for group: Dictionary in sim.get_groups():
		if String(group.get("id", "")) != _group_probe_id:
			continue
		var row := {
			"day": day_now,
			"cash": float(group.get("cash", 0.0)),
			"bank_deposit": float(group.get("bank_deposit", 0.0)),
			"liquid_cash": float(group.get("liquid_cash", 0.0)),
			"debt": float(group.get("debt", 0.0)),
			"credit_arrears": float(group.get("credit_arrears", 0.0)),
			"claim_principal": float(group.get("claim_principal", 0.0)),
			"claim_arrears": float(group.get("claim_arrears", 0.0)),
		}
		_group_probe_rows.append(row)
		print("[probe] grupo=%s dia=%d cash=%.2f deposito=%.2f liquido=%.2f divida=%.2f atraso=%.2f claim=%.2f"
			% [_group_probe_id, day_now, row["cash"], row["bank_deposit"],
				row["liquid_cash"], row["debt"], row["credit_arrears"],
				row["claim_principal"] + row["claim_arrears"]])
		return


## R8.2 etapa 1 (rework.fleet_freight): diagnostico SOMENTE LEITURA do frete
## pago ao dono da frota x o que ficou no caminho legado da origem
## (`cities[*].freight_revenue`, inclui paises sem grupo dono e demurrage).
## Sem a flag pedida o JSON nao ganha chave (OFF padrao inalterado).
func _fleet_freight_report(sim, status_final: Dictionary,
		origin_cumulative: float = -1.0) -> Dictionary:
	var report: Dictionary = {}
	var ff_value: Variant = status_final.get("fleet_freight", null)
	var ff_status: Dictionary = ff_value \
		if typeof(ff_value) == TYPE_DICTIONARY else {}
	report["status_block_present"] = not ff_status.is_empty()
	var paid_total := float(ff_status.get("paid_total", 0.0))
	report["fleet_freight_paid_total"] = paid_total
	var groups_value: Variant = sim.get_groups() \
		if sim.has_method("get_groups") else []
	var groups: Array = groups_value if typeof(groups_value) == TYPE_ARRAY \
		else []
	var group_rows: Array = []
	var groups_sum := 0.0
	var groups_today := 0.0
	var groups_positive := 0
	var groups_revenue := 0.0
	var groups_profit := 0.0
	var groups_dividends := 0.0
	var groups_taxes := 0.0
	for group_value: Variant in groups:
		if typeof(group_value) != TYPE_DICTIONARY:
			continue
		var group: Dictionary = group_value
		var total := float(group.get("fleet_freight_total", 0.0))
		if total <= 0.0:
			continue
		groups_positive += 1
		groups_sum += total
		groups_today += float(group.get("fleet_freight_today", 0.0))
		groups_revenue += float(group.get("revenue_total", 0.0))
		groups_profit += float(group.get("profit_total", 0.0))
		groups_dividends += float(group.get("dividends_total", 0.0))
		groups_taxes += float(group.get("taxes_total", 0.0))
		group_rows.append({
			"id": String(group.get("id", "")),
			"name": String(group.get("name", "")),
			"origin_nation": String(group.get("origin_nation", "")),
			"sector": String(group.get("sector", "")),
			"state_owned": bool(group.get("state_owned", false)),
			"fleet_freight_total": total,
			"fleet_freight_today": float(
				group.get("fleet_freight_today", 0.0)),
			"cash": float(group.get("cash", 0.0)),
			"revenue_total": float(group.get("revenue_total", 0.0)),
			"profit_total": float(group.get("profit_total", 0.0)),
			"dividends_total": float(group.get("dividends_total", 0.0)),
			"taxes_total": float(group.get("taxes_total", 0.0)),
		})
	group_rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if float(a["fleet_freight_total"]) != \
				float(b["fleet_freight_total"]):
			return float(a["fleet_freight_total"]) > \
				float(b["fleet_freight_total"])
		return String(a["id"]) < String(b["id"]))
	report["groups_freight_sum"] = groups_sum
	report["groups_freight_today_sum"] = groups_today
	report["groups_positive"] = groups_positive
	report["groups_freight_revenue_total"] = groups_revenue
	report["groups_freight_profit_total"] = groups_profit
	report["groups_freight_dividends_total"] = groups_dividends
	report["groups_freight_taxes_total"] = groups_taxes
	report["groups_top"] = group_rows.slice(0, 5)
	var origin_total := 0.0
	var origin_by_nation: Dictionary = {}
	var cities_value: Variant = status_final.get("cities", [])
	if typeof(cities_value) == TYPE_ARRAY:
		for city_value: Variant in (cities_value as Array):
			if typeof(city_value) != TYPE_DICTIONARY:
				continue
			var city_row: Dictionary = city_value
			var fr := float(city_row.get("freight_revenue", 0.0))
			if fr == 0.0:
				continue
			origin_total += fr
			var nation := String(city_row.get("nation", ""))
			origin_by_nation[nation] = \
				float(origin_by_nation.get(nation, 0.0)) + fr
	# `cities[*].freight_revenue` e' o fluxo do DIA (reset no prologo): o
	# campo antigo `origin_freight_total` e' mantido como alias desse valor
	# diario; `origin_freight_today` e' o nome honesto.
	report["origin_freight_today"] = origin_total
	report["origin_freight_total"] = origin_total
	var origin_sorted: Array = origin_by_nation.keys()
	origin_sorted.sort_custom(func(a: Variant, b: Variant) -> bool:
		var va := float(origin_by_nation[a])
		var vb := float(origin_by_nation[b])
		if va != vb:
			return va > vb
		return String(a) < String(b))
	var origin_rows: Array = []
	for nation_key: Variant in origin_sorted:
		origin_rows.append({
			"nation": String(nation_key),
			"freight_revenue": float(origin_by_nation[nation_key]),
		})
	report["origin_by_nation"] = origin_rows
	report["origin_nations"] = origin_rows.size()
	report["total_freight_today"] = groups_today + origin_total
	if origin_cumulative >= 0.0:
		report["origin_freight_cumulative"] = origin_cumulative
		report["total_freight_cumulative"] = paid_total + origin_cumulative
	report["status_groups_count"] = \
		int((ff_status.get("groups", []) as Array).size()) \
		if ff_status.has("groups") else 0
	report["status_fleets_count"] = \
		int((ff_status.get("fleets", []) as Array).size()) \
		if ff_status.has("fleets") else 0
	var entities: Array = []
	if status_final.has("fleet_entities"):
		var fe_value: Variant = status_final.get("fleet_entities", {})
		var fe: Dictionary = fe_value \
			if typeof(fe_value) == TYPE_DICTIONARY else {}
		for row_value: Variant in (fe.get("entities", []) as Array):
			if typeof(row_value) != TYPE_DICTIONARY:
				continue
			var er: Dictionary = row_value
			var ft := float(er.get("freight_total", 0.0))
			if ft <= 0.0:
				continue
			entities.append({
				"id": String(er.get("id", "")),
				"owner_group_id": String(er.get("owner_group_id", "")),
				"nation": String(er.get("nation", "")),
				"modal": String(er.get("modal", "")),
				"freight_total": ft,
				"freight_today": float(er.get("freight_today", 0.0)),
			})
		entities.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
			if float(a["freight_total"]) != float(b["freight_total"]):
				return float(a["freight_total"]) > \
					float(b["freight_total"])
			return String(a["id"]) < String(b["id"]))
	report["entities_positive"] = entities.size()
	report["entities_top"] = entities.slice(0, 5)
	return report


## R8.3 etapa 1 da instrucao (rework.fleet_acquisition): resumo somente leitura
## da frota no dia corrente (agregado nacional via get_fleet + pools do status
## + estoque de veiculos no mercado). Chamado so' quando a flag e' pedida.
func _fleet_acquisition_summary(sim, status: Dictionary) -> Dictionary:
	var summary: Dictionary = {}
	var trucks := 0.0
	var ships := 0.0
	var planes := 0.0
	var capacity_tons := 0.0
	var vehicles_bought_total := 0.0
	var vehicles_bought_domestic_total := 0.0
	var vehicles_bought_abroad_total := 0.0
	var capex_total := 0.0
	var health_weighted_sum := 0.0
	var health_vehicles := 0.0
	var nations: Variant = status.get("nations", [])
	if typeof(nations) != TYPE_ARRAY:
		nations = []
	for row_value: Variant in (nations as Array):
		if typeof(row_value) != TYPE_DICTIONARY:
			continue
		var row: Dictionary = row_value
		var tag := String(row.get("tag", ""))
		if tag == "" or not sim.has_method("get_fleet"):
			continue
		var fleet: Dictionary = sim.get_fleet(tag)
		if fleet.is_empty() or fleet.has("error"):
			continue
		var ft := float(fleet.get("trucks", 0.0))
		var fs := float(fleet.get("ships", 0.0))
		var fp := float(fleet.get("planes", 0.0))
		trucks += ft
		ships += fs
		planes += fp
		capacity_tons += float(fleet.get("capacity_tons", 0.0))
		vehicles_bought_total += float(
			fleet.get("vehicles_bought_total", 0.0))
		# R8.5 iteracao 3: diagnostico domesticas x internacionais (so' com a
		# flag fleet_replacement_signal ON; ausente = 0).
		vehicles_bought_domestic_total += float(
			fleet.get("vehicles_bought_domestic_total", 0.0))
		vehicles_bought_abroad_total += float(
			fleet.get("vehicles_bought_abroad_total", 0.0))
		capex_total += float(fleet.get("capex_total", 0.0))
		var health: Variant = fleet.get("health", [])
		if typeof(health) == TYPE_ARRAY and (health as Array).size() >= 3:
			health_weighted_sum += ft * float((health as Array)[0]) \
				+ fs * float((health as Array)[1]) \
				+ fp * float((health as Array)[2])
			health_vehicles += ft + fs + fp
	summary["fleet"] = {
		"trucks": trucks,
		"ships": ships,
		"planes": planes,
		"vehicles": trucks + ships + planes,
		"capacity_tons": capacity_tons,
		"vehicles_bought_total": vehicles_bought_total,
		"vehicles_bought_domestic_total": vehicles_bought_domestic_total,
		"vehicles_bought_abroad_total": vehicles_bought_abroad_total,
		"capex_total": capex_total,
		"health_weighted": health_weighted_sum / health_vehicles \
			if health_vehicles > 0.0 else 0.0,
	}
	var fe_summary: Dictionary = {}
	var fe_value: Variant = status.get("fleet_entities", {})
	var fe: Dictionary = fe_value if typeof(fe_value) == TYPE_DICTIONARY \
		else {}
	var by_modal: Dictionary = {}
	var pool_vehicles := 0.0
	var pool_effective := 0.0
	var pool_capacity := 0.0
	var pool_busy := 0.0
	var entities: Variant = fe.get("entities", [])
	if typeof(entities) != TYPE_ARRAY:
		entities = []
	for entity_value: Variant in (entities as Array):
		if typeof(entity_value) != TYPE_DICTIONARY:
			continue
		var er: Dictionary = entity_value
		var modal := String(er.get("modal", ""))
		var vehicles := float(er.get("vehicles", 0.0))
		var health := float(er.get("health", 0.0))
		var capacity := float(er.get("capacity_tons_day", 0.0))
		pool_vehicles += vehicles
		pool_effective += vehicles * health
		pool_capacity += capacity
		pool_busy += float(er.get("busy", 0.0))
		var mrow: Dictionary = by_modal.get(modal, {
			"pool_count": 0,
			"vehicles": 0.0,
			"effective": 0.0,
			"capacity_tons_day": 0.0,
		})
		mrow["pool_count"] = int(mrow["pool_count"]) + 1
		mrow["vehicles"] = float(mrow["vehicles"]) + vehicles
		mrow["effective"] = float(mrow["effective"]) + vehicles * health
		mrow["capacity_tons_day"] = \
			float(mrow["capacity_tons_day"]) + capacity
		by_modal[modal] = mrow
	fe_summary["count"] = (entities as Array).size()
	fe_summary["vehicles"] = pool_vehicles
	fe_summary["effective"] = pool_effective
	fe_summary["health_weighted"] = pool_effective / pool_vehicles \
		if pool_vehicles > 0.0 else 0.0
	fe_summary["capacity_tons_day"] = pool_capacity
	fe_summary["busy"] = pool_busy
	fe_summary["by_modal"] = by_modal
	summary["fleet_entities"] = fe_summary
	summary["vehicle_market"] = _fleet_acquisition_vehicle_market(sim, status)
	return summary


## Estoque/demanda do dia dos bens de veiculo no mercado das cidades
## (`get_city_status` detalhado por cidade; so' chamado com a flag pedida).
func _fleet_acquisition_vehicle_market(sim, status: Dictionary) -> Dictionary:
	var out: Dictionary = {
		"queried": false,
		"cities": 0,
		"stock": {},
		"sold_today": {},
		"demand_today": {},
	}
	if not sim.has_method("get_city_status") \
			or not sim.has_method("get_products"):
		return out
	var names: Variant = sim.get_products()
	if typeof(names) != TYPE_ARRAY:
		return out
	var wanted := {"truck": true, "cargo_ship": true, "cargo_plane": true}
	var index_to_key: Dictionary = {}
	for index in (names as Array).size():
		var product_name := String((names as Array)[index])
		if wanted.has(product_name):
			index_to_key[index] = product_name
	if index_to_key.is_empty():
		return out
	var stocks: Dictionary = {}
	var sold: Dictionary = {}
	var demand: Dictionary = {}
	for key: Variant in index_to_key.values():
		stocks[String(key)] = 0.0
		sold[String(key)] = 0.0
		demand[String(key)] = 0.0
	var cities_value: Variant = status.get("cities", [])
	if typeof(cities_value) != TYPE_ARRAY:
		return out
	var queried := 0
	for city_value: Variant in (cities_value as Array):
		if typeof(city_value) != TYPE_DICTIONARY:
			continue
		var city_id := String((city_value as Dictionary).get("id", ""))
		if city_id == "":
			continue
		var detail: Dictionary = sim.get_city_status(city_id)
		queried += 1
		var markets: Variant = detail.get("markets", [])
		if typeof(markets) != TYPE_ARRAY:
			continue
		for market_value: Variant in (markets as Array):
			if typeof(market_value) != TYPE_DICTIONARY:
				continue
			var market: Dictionary = market_value
			var product_index := int(market.get("product", -1))
			if not index_to_key.has(product_index):
				continue
			var key := String(index_to_key[product_index])
			stocks[key] = float(stocks[key]) \
				+ float(market.get("stock", 0.0))
			sold[key] = float(sold[key]) \
				+ float(market.get("sold", 0.0))
			demand[key] = float(demand[key]) \
				+ float(market.get("demand", 0.0))
	out["queried"] = true
	out["cities"] = queried
	out["stock"] = stocks
	out["sold_today"] = sold
	out["demand_today"] = demand
	return out


## R8.3 etapa 2: diagnostico SOMENTE LEITURA da aquisicao a vista (capex dos
## grupos, conservacao dos contadores grupo/frota, veiculos comprados x
## baixados e capacidade frente ao desgaste). Sem a flag pedida nao aparece.
func _fleet_acquisition_report(sim, status_final: Dictionary,
		start_summary: Dictionary) -> Dictionary:
	var report: Dictionary = {}
	var groups_value: Variant = sim.get_groups() \
		if sim.has_method("get_groups") else []
	var groups: Array = groups_value if typeof(groups_value) == TYPE_ARRAY \
		else []
	var capex_sum := 0.0
	var groups_positive := 0
	var group_rows: Array = []
	for group_value: Variant in groups:
		if typeof(group_value) != TYPE_DICTIONARY:
			continue
		var group: Dictionary = group_value
		var capex := float(group.get("fleet_capex_total", 0.0))
		if capex <= 0.0:
			continue
		groups_positive += 1
		capex_sum += capex
		group_rows.append({
			"id": String(group.get("id", "")),
			"name": String(group.get("name", "")),
			"origin_nation": String(group.get("origin_nation", "")),
			"sector": String(group.get("sector", "")),
			"state_owned": bool(group.get("state_owned", false)),
			"fleet_capex_total": capex,
			"cash": float(group.get("cash", 0.0)),
			"revenue_total": float(group.get("revenue_total", 0.0)),
			"fleet_freight_total": float(
				group.get("fleet_freight_total", 0.0)),
			"taxes_total": float(group.get("taxes_total", 0.0)),
		})
	group_rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if float(a["fleet_capex_total"]) != float(b["fleet_capex_total"]):
			return float(a["fleet_capex_total"]) > \
				float(b["fleet_capex_total"])
		return String(a["id"]) < String(b["id"]))
	report["groups_positive"] = groups_positive
	report["groups_capex_sum"] = capex_sum
	report["groups_top"] = group_rows.slice(0, 5)
	var end_summary := _fleet_acquisition_summary(sim, status_final)
	report["fleet_start"] = start_summary
	report["fleet_end"] = end_summary
	var start_fleet: Dictionary = start_summary.get("fleet", {})
	var end_fleet: Dictionary = end_summary.get("fleet", {})
	var start_fe: Dictionary = start_summary.get("fleet_entities", {})
	var end_fe: Dictionary = end_summary.get("fleet_entities", {})
	var fleets_capex := float(end_fleet.get("capex_total", 0.0))
	report["fleets_capex_sum"] = fleets_capex
	report["fleets_capex_diff"] = fleets_capex - capex_sum
	var bought_start := float(start_fleet.get("vehicles_bought_total", 0.0))
	var bought_end := float(end_fleet.get("vehicles_bought_total", 0.0))
	report["vehicles_bought_start"] = bought_start
	report["vehicles_bought_end"] = bought_end
	report["vehicles_bought_delta"] = bought_end - bought_start
	var domestic_start := float(
		start_fleet.get("vehicles_bought_domestic_total", 0.0))
	var domestic_end := float(
		end_fleet.get("vehicles_bought_domestic_total", 0.0))
	var abroad_start := float(
		start_fleet.get("vehicles_bought_abroad_total", 0.0))
	var abroad_end := float(
		end_fleet.get("vehicles_bought_abroad_total", 0.0))
	report["vehicles_bought_domestic_delta"] = domestic_end - domestic_start
	report["vehicles_bought_abroad_delta"] = abroad_end - abroad_start
	var veh_start := float(start_fe.get("vehicles", 0.0))
	var veh_end := float(end_fe.get("vehicles", 0.0))
	report["vehicles_start"] = veh_start
	report["vehicles_end"] = veh_end
	report["vehicles_delta"] = veh_end - veh_start
	report["vehicles_retired_implied"] = veh_start \
		+ (bought_end - bought_start) - veh_end
	report["effective_start"] = float(start_fe.get("effective", 0.0))
	report["effective_end"] = float(end_fe.get("effective", 0.0))
	var cap_start := float(start_fe.get("capacity_tons_day", 0.0))
	var cap_end := float(end_fe.get("capacity_tons_day", 0.0))
	report["capacity_tons_day_start"] = cap_start
	report["capacity_tons_day_end"] = cap_end
	report["capacity_tons_day_delta_pct"] = \
		(cap_end - cap_start) / cap_start * 100.0 \
		if cap_start > 0.0 else 0.0
	return report


func _run() -> void:
	var sim = _make_world()
	if sim == null:
		quit(1)
		return
	# Perfil por fase: liga depois do seed do dia 0 (mede o tick, não o boot).
	if _profile_on and sim.has_method("set_profiling"):
		sim.set_profiling(true)
	# D-125: índice do algodão no mundo (diagnóstico do algodão).
	_products = sim.get_products()
	# R1a (t163): livro de medição por cidade (só com --r1-diag).
	if sim.has_method("set_r1_diag"):
		sim.set_r1_diag(_r1_diag)
	# R3.0: sonda do setor externo (`--r3-diag`). So leitura.
	if sim.has_method("set_r3_diag"):
		sim.set_r3_diag(_r3_diag)
	# R3c: fracao minima de volume do dia (publicacao do preco mundial).
	if _world_min_volume_share >= 0.0 \
			and sim.has_method("set_world_price_min_volume_share"):
		sim.set_world_price_min_volume_share(_world_min_volume_share)
		print("[c1] R3c min_volume_share=%.4f" % _world_min_volume_share)
	_cotton_index = _products.find("cotton")
	if _profile and sim.has_method("set_profiling"):
		sim.set_profiling(true)
	# FASE 0 MT: liga o perfil (OGS_PROFILE/--profile) depois do boot.
	var _prof_active: bool = _profile_on or _profile
	if _prof_active and sim.has_method("set_profiling"):
		sim.set_profiling(true)
	if _fx_seed_days > 0 and sim.has_method("seed_central_bank_reserves"):
		# C2b2 (D-106): o cenário funda as reservas DEPOIS de 30 dias de comércio
		# (no dia 0 não há importação medida); o laço abaixo faz a chamada.
		print("[c1] cenário C2b2: reservas = %d dias de importação no dia 30"
			% _fx_seed_days)
	var status_start: Dictionary = sim.get_status()
	var money_start := float(status_start.get("money_total", 0.0))
	# R8.3 etapa 2: retrato da frota/estoque no dia 0 (so' com a flag pedida;
	# OFF continua sem nenhuma leitura/call extra).
	var fleet_acquisition_start: Dictionary = {}
	if _fleet_acquisition_set:
		fleet_acquisition_start = _fleet_acquisition_summary(
			sim, status_start)
	# R5.0: retrato por pool do dia 0 (antes do primeiro tick). So com --r5-diag.
	if _r5_diag:
		_r5_pools.append(_r5_pool_snapshot(sim, sim.get_status(), 0))
	# R2a: retrato do dia 0 (mundo novo, seed pendente) antes do primeiro tick.
	if _banks_diag:
		var status_d0: Dictionary = sim.get_status()
		_banks_timeline.append(_banks_snapshot(sim, 0, status_d0))
	var history: Array = []
	# R6a Leva 3: janela da banda nova (dias 2..N). Independente de `--r3-diag`
	# e pequena (≤30 entradas); `history` continua sendo a janela histórica.
	var gate_history: Array = []
	# R3.0/R3a (diagnóstico): série diária completa do portão de comida.
	var food_history: Array = []
	var violation_count := 0
	var violation_samples: Array = []
	# Relatório: série diária do delta do invariante de conservação em TICKS
	# (tolerância zero no núcleo; 0 exato quando o dia passa). O ruído híbrido
	# em double (`[audit-trace]` ~0,0095 tick) fica só como diagnóstico.
	var invariant_daily_ticks: Array = []
	var invariant_daily_max_abs := 0
	var stalled := 0
	var same_day_retries := 0
	# Drift honesto: `drift_cumulative` e' o pico do acumulado contra o dia 0;
	# `drift_daily_max` e' o maximo do |delta| de um dia contra o anterior.
	var drift_cumulative := 0.0
	var drift_daily_max := 0.0
	var money_prev := money_start
	# D-131 (medicao): o contador bancario acumula `bank_money_today` dos dias
	# validos MAIS os emprestimos de grupo/cidade pos-tick (ai_phase,
	# commands_bridge, crisis), que nao passam por `bank_money_today`. Guarda o
	# segundo fluxo em separado (so com --r3-diag, que publica a serie diaria)
	# para fechar `contador == serie + posttick` no fim do run.
	var bank_money_counter_start := float(
		status_start.get("bank_money_delta_total", 0.0))
	var bank_money_counter_prev := bank_money_counter_start
	var bank_money_series_sum := 0.0
	var bank_money_posttick_total := 0.0
	var bank_money_posttick_min := 0.0
	var bank_money_last_day := 0
	var bank_money_counter_end := bank_money_counter_start
	var bank_money_closed_total := bank_money_counter_start
	var bank_money_reconcile_ok := true
	var bank_money_reconcile := {"measured": false, "ok": true}
	# R8.2 etapa 1: soma diaria do caminho legado de frete (cities[*].freight_revenue
	# e' o fluxo do dia; acumula so' leitura para comparar ON x OFF).
	var fleet_freight_origin_cumulative := 0.0
	var fleet_freight_origin_last_day := -1
	var day_before := int(sim.get_status().get("day", 0))
	var hash_lines := PackedStringArray()
	var wall_start := Time.get_ticks_msec()
	var stock_start: Dictionary = {}
	var stock_formed: Dictionary = {}
	var stock_timeline: Array = []
	var monetary_timeline: Array = []
	var power_samples: Array = []
	var power_timeline: Array = []
	# R1a: série diária do diagnóstico (só com --r1-diag).
	var r1_diag: Array = []
	# R3.0: serie diaria da sonda do setor externo (so com --r3-diag).
	var r3_diag: Array = []
	# §17.16 (sonda): consumo diario de fertilizante da lavoura (--agri-diag).
	var agri_diag: Array = []
	# E2/E3/E5 (D-117) — diagnóstico por entidade e escala econômica.
	var bankruptcies_detail: Array = []
	var buildings_prev: Dictionary = {}
	var buildings_prev_day := 0
	var bankrupt_counter := 0
	var energy_by_nation: Dictionary = {}
	var gate_first: Dictionary = {}
	var link_flow: Dictionary = {}
	var food_price_base: Dictionary = {}
	var fuel_reports: Dictionary = {}
	# F0/D-124: diagnostico por refinaria semeada (so com --refining-diag=1).
	var refining_reports: Dictionary = {}
	# F0/D-124 item 1: diagnostico de petroleo (so com --oil-diag=1).
	var oil_reports: Dictionary = {}
	_load_goods_meta()

	# FASE 0 MT: abre o JSONL da serie diaria e guarda os metadados da rodada.
	var _prof_jsonl_file: FileAccess = null
	var _prof_build: Dictionary = {}
	var _prof_env: Dictionary = {}
	var _prof_world: Dictionary = {}
	var _prof_prev_cpu := 0.0
	var _prof_wall_total := 0.0
	var _prof_cpu_total := 0.0
	var _prof_phases_total: Dictionary = {}
	var _prof_nested_total: Dictionary = {}
	var _prof_worker_total: Dictionary = {}
	var _prof_pool_total: Dictionary = {
		"threads": 0, "chunks": 0, "idle_us": 0.0, "imbalance_us": 0.0,
	}
	var _prof_days_emitted := 0
	var _prof_detail_supported: bool = sim.has_method("get_profile_detail")
	if _prof_active:
		if _prof_detail_supported:
			if _profile_jsonl.is_empty():
				_profile_jsonl = _out.get_basename() + ".profile.jsonl"
			var _detail0: Dictionary = sim.get_profile_detail()
			_prof_build = _detail0.get("build", {})
			_prof_env = _detail0.get("env", {})
			_prof_world = _detail0.get("world", {})
			_prof_prev_cpu = float(sim.get_process_cpu_us()) \
				if sim.has_method("get_process_cpu_us") \
				else float(_detail0.get("process_cpu_us", 0.0))
			var _dll_path := \
				"res://gdextension/bin/economy_gdextension.windows.template_debug.x86_64.dll"
			if not FileAccess.file_exists(_dll_path):
				_dll_path = \
					"res://gdextension/bin/economy_gdextension.windows.template_release.x86_64.dll"
			_prof_build["dll_sha256"] = \
				FileAccess.get_sha256(_dll_path) if FileAccess.file_exists(_dll_path) else ""
			_prof_jsonl_file = FileAccess.open(_profile_jsonl, FileAccess.WRITE)
			if _prof_jsonl_file == null:
				push_error("[c1] nao abriu JSONL de perfil: " + _profile_jsonl)
			print("[c1] perfil FASE 0 MT: jsonl=%s build=%s"
				% [_profile_jsonl, str(_prof_build)])
		else:
			push_warning("[c1] get_profile_detail ausente na DLL; "
				+ "serie diaria de perfil indisponivel")

	for day in _days:
		var _day_wall_start := Time.get_ticks_usec() if _prof_active else 0
		var _day_detail: Dictionary = {}
		if _fx_seed_days > 0 and day == 30:
			# Câmbio: as reservas do cenário são 30 dias da importação MEDIDA do
			# mundo (dia 30; no dia 0 não há comércio).
			var seeded: float = sim.seed_central_bank_reserves(_fx_seed_days)
			print("[c1] cenário C2b2: reservas = %.3f âncora no dia 30" % seeded)
		var _tick_start := Time.get_ticks_usec() if _profile else 0
		var summary: Dictionary = {}
		if _perf_path == "publish":
			# G2 perf rodada 3: mede o caminho REAL do jogo separando o dia
			# (`tick_and_publish`, no worker) do resumo leve (`get_day_summary`,
			# na main). O `tick_day()` dos goldens monta o status completo do
			# mundo e não é o caminho do jogo.
			sim.tick_and_publish()
			if _profile:
				_prof_tick_us += Time.get_ticks_usec() - _tick_start
			var _summary_start := Time.get_ticks_usec() if _profile else 0
			summary = sim.get_day_summary()
			if _profile:
				_prof_summary_us += Time.get_ticks_usec() - _summary_start
		else:
			summary = sim.tick_day()
			if _profile:
				_prof_tick_us += Time.get_ticks_usec() - _tick_start
		if _prof_active:
			if _prof_detail_supported:
				_day_detail = sim.get_profile_detail()
			var _day_phases_acc: Dictionary = _day_detail.get("phases_us", {})
			if _day_phases_acc.is_empty() and _profile:
				_day_phases_acc = sim.get_profile()
			for key: Variant in _day_phases_acc:
				_phase_acc[key] = float(_phase_acc.get(key, 0.0)) \
					+ float(_day_phases_acc[key])
		elif _profile:
			var day_profile: Dictionary = sim.get_profile()
			for key: Variant in day_profile:
				_phase_acc[key] = float(_phase_acc.get(key, 0.0)) \
					+ float(day_profile[key])
		# Honestidade (R6): `tick_day()` devolve `get_status()`, e depois de um
		# revert o status pode ser o do dia anterior em cache (`status_built_day_
		# == ws_.day`). O resumo leve é montado do zero a cada chamada e lê
		# `ws_.invariant_violations` do TICK — é a fonte do gate.
		var tick_summary: Dictionary = summary
		if _perf_path != "publish" and sim.has_method("get_day_summary"):
			tick_summary = sim.get_day_summary()
		for violation in Array(tick_summary.get("invariant_violations", [])):
			violation_count += 1
			if violation_samples.size() < 10:
				violation_samples.append("dia %d: %s"
					% [day + 1, String(violation)])
		var day_now := int(summary.get("day", 0))
		var day_invariant_ticks := _invariant_money_delta_ticks(tick_summary)
		_group_probe_row(sim, day_now)
		if day_now > day_before:
			invariant_daily_ticks.append(day_invariant_ticks)
			invariant_daily_max_abs = maxi(invariant_daily_max_abs,
				absi(day_invariant_ticks))
		if day_now <= day_before:
			stalled += 1
			same_day_retries += 1
			if same_day_retries >= _max_stall:
				# Gate honesto (R6): um dia que o invariante reverte N vezes não
				# vira N dias medidos. Aborta com código != 0 e as violações do
				# tick na saída, em vez de copiar as séries do dia congelado.
				print("[c1] FALHA: dia %d travado após %d tentativas "
					% [int(tick_summary.get("day", day_now)),
						same_day_retries]
					+ "(violações=%d); abortando" % violation_count)
				for violation in Array(tick_summary.get(
						"invariant_violations", [])):
					print("[c1] FALHA violação: %s" % String(violation))
				quit(1)
				return
		else:
			same_day_retries = 0
		day_before = day_now
		# Diagnostico: grava o snapshot do FIM do dia pedido (antes do dia
		# seguinte, que e' o que viola). Sem `--save-at-day`, inerte.
		if _save_at_day > 0 and day_now == _save_at_day and not _saved_day:
			_saved_day = true
			var save_path := _save_path
			if save_path.is_empty():
				save_path = _out.get_base_dir().path_join(
					"credfix_save%d.json" % day_now)
			var save_ok: bool = sim.to_snapshot_file(save_path)
			print("[c1] save d%d: %s (%s)"
				% [day_now, save_path, "ok" if save_ok else "FALHOU"])
		var _status_start := Time.get_ticks_usec() if _profile else 0
		var status: Dictionary = sim.get_status()
		if _profile:
			_prof_status_us += Time.get_ticks_usec() - _status_start
		var _vseed_path := OS.get_environment("OGS_VSEED_TRACE_PATH")
		if _vseed_path != "" and day_now > _vseed_last_day \
				and day_now % 10 == 0:
			_vseed_last_day = day_now
			if _vseed_file == null:
				_vseed_file = FileAccess.open(_vseed_path, FileAccess.WRITE)
			if _vseed_file != null:
				var _trace_bought := 0.0
				var _trace_dom := 0.0
				var _trace_abroad := 0.0
				var _trace_capex := 0.0
				var _trace_trucks := 0.0
				var _trace_ships := 0.0
				var _trace_planes := 0.0
				var _trace_cap := 0.0
				var _trace_n_abroad := 0
				var _trace_n_dom := 0
				var _trace_nats: Variant = status.get("nations", [])
				if typeof(_trace_nats) == TYPE_ARRAY:
					for _trace_nv: Variant in (_trace_nats as Array):
						if typeof(_trace_nv) != TYPE_DICTIONARY:
							continue
						var _trace_n: Dictionary = _trace_nv
						var _trace_tag := String(_trace_n.get("tag", ""))
						if _trace_tag == "" or not sim.has_method("get_fleet"):
							continue
						var _trace_f: Dictionary = sim.get_fleet(_trace_tag)
						if _trace_f.is_empty() or _trace_f.has("error"):
							continue
						var _trace_d := float(_trace_f.get(
							"vehicles_bought_domestic_total", 0.0))
						var _trace_i := float(_trace_f.get(
							"vehicles_bought_abroad_total", 0.0))
						_trace_dom += _trace_d
						_trace_abroad += _trace_i
						if _trace_i > 0.0:
							_trace_n_abroad += 1
						if _trace_d > 0.0:
							_trace_n_dom += 1
						_trace_bought += float(_trace_f.get(
							"vehicles_bought_total", 0.0))
						_trace_capex += float(_trace_f.get("capex_total", 0.0))
						_trace_trucks += float(_trace_f.get("trucks", 0.0))
						_trace_ships += float(_trace_f.get("ships", 0.0))
						_trace_planes += float(_trace_f.get("planes", 0.0))
						_trace_cap += float(_trace_f.get(
							"capacity_tons", 0.0))
				_vseed_file.store_line(JSON.stringify({
					"day": day_now,
					"bought_total": _trace_bought,
					"bought_domestic": _trace_dom,
					"bought_abroad": _trace_abroad,
					"capex_total": _trace_capex,
					"n_domestic": _trace_n_dom,
					"n_abroad": _trace_n_abroad,
					"trucks": _trace_trucks,
					"ships": _trace_ships,
					"planes": _trace_planes,
					"capacity_tons": _trace_cap,
				}))
				_vseed_file.flush()
		if _fleet_freight_set and day_now > fleet_freight_origin_last_day:
			for city_row: Variant in (status.get("cities", []) as Array):
				if typeof(city_row) == TYPE_DICTIONARY:
					fleet_freight_origin_cumulative += float(
						(city_row as Dictionary).get("freight_revenue", 0.0))
			fleet_freight_origin_last_day = day_now
		# ESCALA §17.13/B2: amostra diaria da utilizacao dos cais por nacao
		# para medir saturacao no 10 d (criterio do dono). So' medicao.
		if _port_budget_on and _effective_ports_day0():
			_port_budget_sample(status)
		var money := float(status.get("money_total", 0.0))
		if money_start > 0.0:
			drift_cumulative = maxf(drift_cumulative,
				absf(money - money_start) / money_start)
		if money_prev > 0.0:
			drift_daily_max = maxf(drift_daily_max,
				absf(money - money_prev) / money_prev)
		money_prev = money
		# R2a: PIB por nacao (anualizado no fim) e retratos d30/d60/d90.
		if _banks_diag:
			_banks_accumulate_gdp(status)
			if [30, 60, 90].has(day_now):
				_banks_timeline.append(_banks_snapshot(sim, day_now, status))
		var ratio := _food_ratio(status)
		history.append(ratio)
		if history.size() > WINDOW:
			history.pop_front()
		if day_now >= GATE_V2_MIN_DAY:
			gate_history.append(ratio.duplicate())
			if gate_history.size() > WINDOW:
				gate_history.pop_front()
		# Série diária completa (o `history` acima é a janela de 30 d do
		# portão); usada só pela sonda `--r3-diag`.
		if _r3_diag:
			food_history.append(ratio.duplicate())
		if _r1_diag:
			r1_diag.append(_r1_diag_row(sim, status, day_now))
			_r1_collect_nations(sim, day_now)
		if _r3_diag:
			var r3_row: Dictionary = _r3_diag_row(sim, status, day_now)
			r3_diag.append(r3_row)
			# D-131 (medicao): incremento do contador no dia = `bank_money_today`
			# (acumulado no phase_invariants) + lancamentos pos-tick diretos.
			# Um tick revertido nao avanca `day_now` e nao soma nada.
			if day_now > bank_money_last_day:
				var bank_today := float(r3_row.get("bank_money_today", 0.0))
				var counter_now := float(
					status.get("bank_money_delta_total", 0.0))
				var day_posttick := counter_now - bank_money_counter_prev \
					- bank_today
				bank_money_series_sum += bank_today
				bank_money_posttick_total += day_posttick
				bank_money_posttick_min = minf(bank_money_posttick_min,
					day_posttick)
				bank_money_counter_prev = counter_now
				bank_money_last_day = day_now
		if _agri_diag and sim.has_method("get_agriculture_status"):
			var agri_day: Dictionary = sim.get_agriculture_status()
			agri_diag.append({
				"day": day_now,
				"fertilizer_today_t": float(
					agri_day.get("fertilizer_today_t", 0.0)),
				"delivered_today_t": float(
					agri_day.get("delivered_today_t", 0.0)),
				"harvests_today": int(agri_day.get("harvests_today", 0)),
			})
		if _r4_diag:
			_r4_series.append(_r4_diag_row(sim, day_now))
		if _r5_diag:
			_r5_series.append(_r5_nation_row(sim, status, day_now, ratio))
			if R5_POOL_DAYS.has(day_now):
				_r5_pools.append(_r5_pool_snapshot(sim, status, day_now))
		if _r3_savings_diag and _r3_savings_days.has(day_now):
			_r3_savings_sample(sim, day_now)
		if not _goods_diag_ids.is_empty():
			_goods_diag_sample(day_now, status)
		# §12.3.9 (R6): agregados do dia do credito de capacidade + os pools
		# (spendable/reserva dos grupos) que nao eram serializados.
		var reopen_day: Dictionary = status.get("reopen_credit", {})
		var seasonal_day: Dictionary = status.get("seasonal_credit", {})
		if not seasonal_day.is_empty():
			_seasonal_credit_days.append({
				"day": int(day_now),
				"granted_total": float(
					seasonal_day.get("granted", 0.0)),
				"count_total": int(seasonal_day.get("count", 0)),
				"refunded_total": float(
					seasonal_day.get("refunded", 0.0)),
				"repaid_total": float(
					seasonal_day.get("repaid", 0.0)),
				"defaults_total": int(
					seasonal_day.get("defaults", 0)),
				"outstanding_total": float(
					seasonal_day.get("outstanding", 0.0)),
				"stamp_room": float(
					seasonal_day.get("stamp_room", 0.0)),
			})
		if not reopen_day.is_empty():
			_reopen_credit_days.append({
				"day": int(day_now),
				"granted_total": float(reopen_day.get("granted", 0.0)),
				"count_total": int(reopen_day.get("count", 0)),
				"repaid_total": float(reopen_day.get("repaid", 0.0)),
				"defaults_total": int(reopen_day.get("defaults", 0)),
				"outstanding_total": float(
					reopen_day.get("outstanding", 0.0)),
				"spendable_cash_total": float(
					reopen_day.get("spendable_cash_total", 0.0)),
				"working_capital_reserve_total": float(
					reopen_day.get("working_capital_reserve_total", 0.0)),
				# §12.3.9 (R6-diag): headroom agregado dos bancos (capital_ratio
				# medio e capacidade de emprestimo livre) e o breakdown de caixa
				# dos grupos donos de mina de fosfato hibernada. Agregados; so'
				# medicao (nao altera regra).
				"bank_capital_ratio_mean": float(
					reopen_day.get("bank_capital_ratio_mean", 0.0)),
				"bank_capacity_total": float(
					reopen_day.get("bank_capacity_total", 0.0)),
				"bank_capital_headroom_total": float(
					reopen_day.get("bank_capital_headroom_total", 0.0)),
				"bank_liquidity_headroom_total": float(
					reopen_day.get("bank_liquidity_headroom_total", 0.0)),
				"banks_with_capacity": int(
					reopen_day.get("banks_with_capacity", 0)),
				"phos_hibernated_buildings": int(
					reopen_day.get("phos_hibernated_buildings", 0)),
				"phos_owner_groups": int(
					reopen_day.get("phos_owner_groups", 0)),
				"phos_cash_total": float(
					reopen_day.get("phos_cash_total", 0.0)),
				"phos_reserve_effective_total": float(
					reopen_day.get("phos_reserve_effective_total", 0.0)),
				"phos_credit_earmark_total": float(
					reopen_day.get("phos_credit_earmark_total", 0.0)),
				"phos_spendable_total": float(
					reopen_day.get("phos_spendable_total", 0.0)),
				# §12.6.3-C (R6): fundo de capitalizacao do banco publico —
				# serie DIARIA (fluxo/eventos do dia) + estoque acumulado e o
				# uso do teto de 0,25% do PIB. `refused` (inclui tesouro_teto)
				# vai no `final` do bloco reopen_credit.
				"fund_today": float(reopen_day.get("fund_today", 0.0)),
				"fund_today_events": int(
					reopen_day.get("fund_today_events", 0)),
				"fund_stock_total": float(
					reopen_day.get("fund_stock_total", 0.0)),
				"fund_pct_gdp": float(
					reopen_day.get("fund_pct_gdp", 0.0)),
			})
		if _fuel_diag and day_now == 1:
			# F0 (D-123): retrato do dia 1 — antes de qualquer obra da IA.
			var fuel_day1 := _fuel_report(sim, status, day_now)
			fuel_reports["day_1"] = fuel_day1
			_print_fuel_report(fuel_day1)
		if _refining_diag and day_now == 1:
			refining_reports["day_1"] = _refining_report(sim, status, day_now)
		if _oil_diag and OIL_SAMPLE_DAYS.has(day_now):
			var oil_sample := _oil_report(sim, status, day_now)
			oil_reports["day_%d" % day_now] = oil_sample
			_print_oil_report(oil_sample)
		# E2/E3/E5 (D-117): energia do dia — uma leitura por dia serve à
		# amostra do ano, ao ledger por ligação e ao diagnóstico por nação.
		var power_day: Dictionary = {}
		if sim.has_method("get_power_status"):
			power_day = sim.get_power_status()
		if bool(power_day.get("ready", false)):
			var power_row := _power_sample(day_now, power_day)
			power_samples.append(power_row)
			if int(day_now) % 30 == 0 or day == _days - 1:
				power_timeline.append(power_row)
			_accumulate_energy(energy_by_nation, status, power_day)
			_accumulate_links(link_flow, power_day)
		# Cadeia do portão: primeiro dia em que a média de 30 d cruza o limiar.
		_track_gate_first(history, gate_first, day_now)
		if _r1_diag:
			_r1c_collect(sim, status, power_day, history, ratio, day_now)
		# Falências por entidade: o núcleo apaga o edifício no tick, então o
		# retrato anterior (a cada N dias e no dia da mudança) é o que nomeia a
		# firma que fechou. `get_city_status` é consulta de leitura.
		var bankrupt_now := int(status.get("bankruptcies", 0))
		if bankrupt_now != bankrupt_counter \
				or day_now % BANKRUPTCY_SNAPSHOT_DAYS == 0:
			var snapshot := _buildings_snapshot(sim,
				status.get("cities", []) as Array, power_day)
			if bankrupt_now != bankrupt_counter and not buildings_prev.is_empty():
				var vanished: Array = []
				for building_id: Variant in buildings_prev:
					if snapshot.has(building_id):
						continue
					var record: Dictionary = \
						(buildings_prev[building_id] as Dictionary).duplicate()
					record["day"] = day_now
					record["last_seen_day"] = buildings_prev_day
					record["counter_delta"] = bankrupt_now - bankrupt_counter
					vanished.append(record)
				vanished.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
					return String(a["building_id"]) < String(b["building_id"]))
				bankruptcies_detail.append_array(vanished)
			buildings_prev = snapshot
			buildings_prev_day = day_now
			bankrupt_counter = bankrupt_now
			if _cotton_diag:
				_cotton_accumulate(day_now, snapshot, status)
		if day_now == 1:
			# Preço-base da comida para medir o repasse no ano (uma passada
			# pesada no começo; o resto lê só mercados das nações do portão).
			food_price_base = _food_price_by_nation(sim, status)
		var balance_block: Dictionary = status.get("balance", {})
		# C2b1-fix (D-105): linha canônica única (dinheiro 6 casas, falências,
		# comida, M0, estoque privado, crédito). Ver
		# tools/trajectory_digest.gd e docs/economy/inv_c2b1_gate/README.md.
		hash_lines.append(TrajectoryDigest.line(day_now, status, sim))
		if day == 0 and sim.has_method("get_stock_status"):
			# C5 (D-112): a bolsa nasce no primeiro tick; a variação do ano é
			# medida deste fechamento até o último.
			stock_start = sim.get_stock_status()
		if day_now == 63 and sim.has_method("get_stock_status"):
			# C5-fix (D-112): o índice só é publicado depois do aquecimento;
			# os papéis são medidos do dia de formação até o fim do ano.
			stock_formed = sim.get_stock_status()
		if [63, 120, 200, 300, 365].has(day_now) and sim.has_method("get_stock_status"):
			stock_timeline.append(_stock_timeline_row(sim, day_now))
		# Calibração pré-C6 (D-113): trajetória monetária mensal (mediana/p10/p90).
		if MONETARY_SAMPLE_DAYS.has(day_now):
			monetary_timeline.append(_monetary_timeline_row(sim, day_now))
		# FASE 0 MT: linha JSONL do dia (fases, worker_us, pool, CPU x parede).
		if _prof_active and _prof_jsonl_file != null and _prof_detail_supported:
			var _cpu_now := float(sim.get_process_cpu_us()) \
				if sim.has_method("get_process_cpu_us") \
				else float(_day_detail.get("process_cpu_us", 0.0))
			var _cpu_day := maxf(0.0, _cpu_now - _prof_prev_cpu)
			_prof_prev_cpu = _cpu_now
			var _wall_day := float(Time.get_ticks_usec() - _day_wall_start)
			var _phases_day := _profile_clean_phases(
				_day_detail.get("phases_us", {}))
			var _nested_day := _profile_nested_phases(
				_day_detail.get("phases_us", {}))
			var _worker_day := _profile_worker_phases(
				_day_detail.get("worker_us", {}))
			var _counters_day: Dictionary = _day_detail.get("counters", {})
			var _pool_raw: Dictionary = _day_detail.get("pool", {})
			var _pool_day := {
				"threads": int(_pool_raw.get("threads", 0)),
				"chunks": int(_pool_raw.get("chunks", 0)),
				"idle_us": int(round(float(_pool_raw.get("idle_us", 0.0)))),
				"imbalance_us": int(round(
					float(_pool_raw.get("imbalance_us", 0.0)))),
			}
			var _row := {
				"type": "day",
				"day": day_now,
				"wall_us": int(round(_wall_day)),
				"cpu_us": int(round(_cpu_day)),
				"tick_us_total": int(round(
					float(_counters_day.get("tick_us_total", 0.0)))),
				"tick_us_core": int(round(
					float(_counters_day.get("tick_us_core", 0.0)))),
				"tick_us_ai": int(round(
					float(_counters_day.get("tick_us_ai", 0.0)))),
				"tick_us_status": int(round(
					float(_counters_day.get("tick_us_status", 0.0)))),
				"phases_us": _phases_day,
				"phases_nested_us": _nested_day,
				"worker_us": _worker_day,
				"pool": _pool_day,
				"build": _prof_build,
				"env": _prof_env,
				"world": _prof_world,
			}
			_prof_jsonl_file.store_line(JSON.stringify(_row))
			_prof_days_emitted += 1
			_prof_wall_total += _wall_day
			_prof_cpu_total += _cpu_day
			for key: Variant in _phases_day:
				_prof_phases_total[key] = \
					float(_prof_phases_total.get(key, 0.0)) \
					+ float(_phases_day[key])
			for key: Variant in _nested_day:
				_prof_nested_total[key] = \
					float(_prof_nested_total.get(key, 0.0)) \
					+ float(_nested_day[key])
			for key: Variant in _worker_day:
				_prof_worker_total[key] = \
					float(_prof_worker_total.get(key, 0.0)) \
					+ float(_worker_day[key])
			_prof_pool_total["threads"] = _pool_day["threads"]
			_prof_pool_total["chunks"] = \
				int(_prof_pool_total.get("chunks", 0)) + _pool_day["chunks"]
			_prof_pool_total["idle_us"] = \
				float(_prof_pool_total.get("idle_us", 0.0)) + _pool_day["idle_us"]
			_prof_pool_total["imbalance_us"] = \
				float(_prof_pool_total.get("imbalance_us", 0.0)) \
				+ _pool_day["imbalance_us"]
		if int(day_now) % 30 == 0 or day == _days - 1:
			print("[c1] progresso dia %d/%d t=%.1fs"
				% [int(day_now), _days,
					(Time.get_ticks_msec() - wall_start) / 1000.0])

	var status_final: Dictionary = sim.get_status()
	var money_end := float(status_final.get("money_total", 0.0))
	var hybrid_residue_diag_ulp_ticks := _money_ulp_ticks(money_end)
	# D-131 (medicao): fecha a identidade do contador bancario ao fim do run.
	# `bank_money_delta_total` = inicial + sum(serie diaria) + posttick. O
	# posttick foi medido dia a dia (incremento do contador - bank_money_today);
	# nao e' um residuo do fecho. O assert tambem recusa posttick negativo (o
	# caminho pos-tick so cria M1; negativo = contador/serie fora do contrato).
	bank_money_counter_end = float(
		status_final.get("bank_money_delta_total", 0.0))
	bank_money_closed_total = bank_money_counter_start \
		+ bank_money_series_sum + bank_money_posttick_total
	if _r3_diag:
		var reconcile_tol := maxf(1e-6,
			absf(bank_money_counter_end) * 1e-12)
		var closed_ok := absf(
			bank_money_counter_end - bank_money_closed_total) <= reconcile_tol
		var posttick_ok := bank_money_posttick_min >= -reconcile_tol
		bank_money_reconcile_ok = closed_ok and posttick_ok
		bank_money_reconcile = {
			"measured": true,
			"ok": bank_money_reconcile_ok,
			"days": bank_money_last_day,
			"counter_start": bank_money_counter_start,
			"counter_total": bank_money_counter_end,
			"series_total": bank_money_series_sum,
			"posttick_total": bank_money_posttick_total,
			"posttick_min": bank_money_posttick_min,
			"closed_total": bank_money_closed_total,
			"residual": bank_money_counter_end - bank_money_closed_total,
		}
	# R2a: retrato do fecho (depois do ultimo tick; nao altera o mundo).
	if _banks_diag:
		_banks_timeline.append(_banks_snapshot(sim, int(status_final.get("day",
			0)), status_final))
	if _fuel_diag:
		# F0 (D-123): retrato do fecho (mesmo dia do portão, média de 30 d).
		var fuel_final := _fuel_report(sim, status_final,
			int(status_final.get("day", 0)))
		fuel_reports["final"] = fuel_final
		_print_fuel_report(fuel_final)
	if _refining_diag:
		var refining_final := _refining_report(sim, status_final,
			int(status_final.get("day", 0)))
		refining_reports["final"] = refining_final
		_print_refining_report(refining_final)
	if _oil_diag:
		var oil_final := _oil_report(sim, status_final,
			int(status_final.get("day", 0)))
		oil_reports["final"] = oil_final
		_print_oil_report(oil_final)
	if _r1_diag:
		_r1c_finish(sim)
	# R3.0: fecha a sonda do setor externo (totais do run; so leitura).
	var r3_final: Dictionary = {}
	if _r3_diag:
		r3_final = _r3_diag_totals(sim)
		_print_r3_diag(r3_final)
	# R4a0: fecha o diagnostico de precos (matriz em arquivo proprio).
	var r4_final: Dictionary = {}
	if _r4_diag:
		r4_final = _r4_finish(sim, _out)
		print("[c1] R4a0: %d dias de serie; matriz=%s (%d linhas, sha=%s)"
			% [_r4_series.size(), String(r4_final.get("matrix_path", "")),
				int(r4_final.get("matrix_rows", 0)),
				String(r4_final.get("matrix_sha256", "")).substr(0, 8)])
	# R5.0: fecha o diagnostico de pessoas (serie por nacao/dia + pools).
	var r5_final: Dictionary = {}
	if _r5_diag:
		r5_final = _r5_finish(sim, status_final)
		var r5_close: Dictionary = r5_final.get("close", {})
		print("[c1] R5.0: %d dias x %d nacoes; pools=%d; desemprego=%.6f; e0=%.4f"
			% [int(r5_close.get("series_days", 0)),
				int(r5_close.get("nations", 0)),
				int(r5_close.get("pool_snapshots", 0)),
				float(r5_close.get("unemployment_rate", 0.0)),
				float(r5_close.get("life_expectancy", 0.0))])
	var food_legacy := _food_gate(history, GATE)
	var food_v2 := _food_gate(gate_history, GATE)
	var food: Dictionary = food_v2 if _food_gate_mode == "v2" else food_legacy
	var balance := _balance_report(sim, status_final)
	var trajectory := TrajectoryDigest.sha256(hash_lines)
	# E2/E3/E5 (D-117) — diagnóstico fino do portão e da escala econômica.
	var gate_below: Array = food.get("below", [])
	var control_below := _control_below()
	var gate_extras: Array = []
	for tag: Variant in gate_below:
		if not control_below.has(String(tag)):
			gate_extras.append(String(tag))
	var power_final: Dictionary = sim.get_power_status() \
		if sim.has_method("get_power_status") else {}
	var food_chain := _food_chain(sim, status_final, power_final, gate_below,
		control_below, gate_first, food_price_base, food.get("ratios", []))
	var service_failed := 0
	if sim.has_method("get_service_bankruptcies"):
		service_failed = int(sim.get_service_bankruptcies())
	var out := {
		"days": _days,
		# Perfil por fase (µs acumulados); vazio sem `--profile`.
		"profile": (sim.get_profile()
			if (_profile_on and sim.has_method("get_profile")) else {}),
		"threads": _sim_threads_override if _sim_threads_override > 0 else 1,
		"property": _property,
		"final_day": int(status_final.get("day", 0)),
		"stalled_days": stalled,
		"gate_ok": stalled == 0 and violation_count == 0,
		"invariant_violations": violation_count,
		"invariant_violation_samples": violation_samples,
		"bankruptcies": int(status_final.get("bankruptcies", -1)),
		"money_start": money_start,
		"money_end": money_end,
		# D-126: soma assinada do M1 criado/destruido nos dias validos. O
		# invariante fecha `money_end - money_start = emission_total + este
		# contador`; o drift de credito e' este valor / money_start.
		# D-131: inclui os lancamentos pos-tick; `bank_money_reconcile` publica
		# serie + posttick e o fecho `contador == serie + posttick`.
		"bank_money_delta_total": bank_money_counter_end,
		# D-131: os dois fluxos somados pelo contador. `measured=false` quando o
		# run nao publicou a serie diaria (`--r3-diag` desligado).
		"bank_money_series_total": float(
			bank_money_reconcile.get("series_total", 0.0)),
		"bank_money_posttick_total": float(
			bank_money_reconcile.get("posttick_total", 0.0)),
		"bank_money_reconcile": bank_money_reconcile,
		"drift": (money_end - money_start) / money_start if money_start > 0.0 else 0.0,
		# Pico do drift ACUMULADO contra o dia 0 (nome honesto do antigo campo).
		"drift_cumulative": drift_cumulative,
		# Maximo do |delta| diario contra o dia anterior (o numero que
		# `max_daily_drift` sempre quis medir; o antigo gravava o acumulado).
		"drift_daily_max": drift_daily_max,
		# DEPRECATED (mantido 1 versao): alias de `drift_cumulative` com o
		# rotulo errado. Use `drift_cumulative` / `drift_daily_max`.
		"max_daily_drift": drift_cumulative,
		# Relatório (promessa ao dono): resíduo principal = delta diário do
		# invariante de conservação em TICKS (tolerância zero; 0 exato quando
		# passa). O ruído híbrido em double fica só como diagnóstico.
		"invariant_daily_delta_ticks": invariant_daily_ticks,
		"invariant_daily_delta_ticks_max_abs": invariant_daily_max_abs,
		"hybrid_residue_diag_ulp_ticks": hybrid_residue_diag_ulp_ticks,
		"hybrid_residue_diag_note": "ulp binary64 de money_total; nao e erro de conservacao",
		# R6a Leva 3: as duas bandas lado a lado. `food_gate` é a banda velha
		# (dias 1..N), preservada para comparabilidade; `food_gate_v2` é a banda
		# nova (dias 2..N). A manchete (`portão=`/`food_chain`) segue o modo.
		"food_gate": food_legacy,
		"food_gate_v2": food_v2,
		"balance": balance,
		"trajectory_sha256": trajectory,
		"trajectory_fields": TrajectoryDigest.FIELDS,
		"trajectory_end": TrajectoryDigest.totals(sim),
		"harvest_credit_rate": _harvest_credit_rate(sim),
		"monetary": _monetary_report(sim),
		"fx": _fx_summary(sim),
		# C4 (D-110): totais dos bancos no fim do mundo — depósitos, retido,
		# dividendo e remessa do banco estrangeiro. Só medição.
		"banks": _banks_totals(sim),
		# C6 (D-114): crise bancária no fecho — confiança, corridas,
		# resoluções, fundo de seguro e redesconto. Só medição.
		"bank_crisis": _bank_crisis_report(sim),
		# D-126: sobrevivência em crise no fecho — demissões/rescisão, crédito de
		# giro e renegociações, liquidações ao exterior, hibernações/reaberturas,
		# leilões (com/sem comprador) e redução de área. Só medição.
		"crisis": _crisis_report(sim),
		"crisis_on": _crisis_on,
		"crisis_entities": _crisis_entities(sim),
		# D-131 (fase A): parâmetros/contadores do cérebro e investimentos de
		# plantas novas emitidos pela IA. Só medição.
		"ai_brain": _ai_brain_report(sim),
		"stock": _stock_report(sim, stock_start, status_final, stock_formed),
		"stock_timeline": stock_timeline,
		"monetary_timeline": monetary_timeline,
		# R1a (diagnóstico): série diária das entradas do portão e do crédito.
		"r1_diag": r1_diag,
		"r1_diag_nations": _r1_nations_report() if _r1_diag else [],
		"r1c_diag": _r1c_report() if _r1_diag else {},
		# PARTE E (D-116): energia — preço médio, % servida, racionamento,
		# conexão das cidades e geração por fonte. Só medição.
		"power": _power_digest(sim, power_samples) if _power_on else {},
		"power_timeline": power_timeline,
		"power_off": not _power_on,
		# E2/E3/E5 (D-117) — diagnóstico por entidade e escala econômica.
		# Falência = edifício da firma apagado pelo núcleo; `bank_events` cobre
		# banco (crise C6) e `service_bankruptcies` cobre firma de serviço.
		"bankruptcies_detail": bankruptcies_detail,
		"service_bankruptcies": service_failed,
		"food_chain": food_chain,
		"food_gate_extras": gate_extras,
		"food_gate_control": _control_path,
		"goods_diag": _goods_diag_report() if not _goods_diag_ids.is_empty() else {},
		# §12.3.9 (R6): serie diaria dos pools (spendable/reserva dos grupos) e
		# dos contadores do credito de CAPACIDADE (emitidos, valor, amortizado,
		# defaults). Sem essa evidencia o QA so' tinha leitura indireta.
		"reopen_credit": {
			"daily": _reopen_credit_days,
			"final": status_final.get("reopen_credit", {}),
		},
		# §13 (R6): serie diaria + final do credito de SAFRA (custeio).
		"seasonal_credit": {
			"daily": _seasonal_credit_days,
			"final": status_final.get("seasonal_credit", {}),
		},
		# G2/G3: agregado da semente industrial (plantas, shortfall e residual)
		# lido do status do dia final; só medição.
		"bootstrap": status_final.get("bootstrap", {}),
		"efficiency_override": _eff_override_path,
		"brain_override": _brain_override_path,
		"fuel_diag": fuel_reports,
		"refining_diag": refining_reports,
		"oil_diag": oil_reports,
		"energy_economy": _energy_economy(energy_by_nation, power_final) \
			if _power_on else {},
		# F5 (t151): drift por fonte + bloqueio de caixa do B2B por cidade.
		"circulation": _circulation_report(status_final, power_final,
			money_start, money_end, bank_money_reconcile),
		"interconnect_links": _link_report(link_flow, power_final) \
			if _power_on else {},
		"wall_s": (Time.get_ticks_msec() - wall_start) / 1000.0,
	}
	# R3.0 (diagnostico): serie diaria e totais da sonda externa. Sem a flag o
	# JSON continua exatamente o de antes.
	if _r3_diag:
		out["r3_diag"] = r3_diag
		out["r3_diag_final"] = r3_final
		# ESCALA §17.12 leva A: leitura direta dos contadores por camada.
		out["shipments_by_layer"] = _shipments_by_layer_series(r3_diag)
		# Série diária do portão de comida (sha-neutra: só o JSON cresce).
		out["food_series"] = _food_series(food_history)
	# §17.16 (sonda): consumo diario de fertilizante da lavoura. Sem a flag o
	# JSON continua exatamente o de antes (sha-neutro: so leitura).
	if _agri_diag:
		var seed_info: Dictionary = {}
		if sim.has_method("get_goods_seed_info"):
			seed_info = sim.get_goods_seed_info()
		var fertilizer_total := 0.0
		for row: Variant in agri_diag:
			fertilizer_total += float(
				(row as Dictionary).get("fertilizer_today_t", 0.0))
		out["agri_diag"] = {
			"fertilizer_bootstrap_t": float(
				seed_info.get("fertilizer_bootstrap_t", 0.0)),
			"fertilizer_total_t": fertilizer_total,
			"days": agri_diag,
		}
	# R4a0 (diagnostico): serie diaria, chain_corr, dispersao e matriz. Sem a
	# flag o JSON continua exatamente o de antes.
	if _r4_diag:
		out["r4_diag"] = r4_final
		# D-161: opt-in de medicao para a sonda de precos 20 d (serie diaria
		# de `product_price` por produto); sem a env o JSON nao muda.
		if OS.get_environment("OGS_R4_PRICES_BY_PRODUCT") != "":
			r4_final["prices_by_product"] = _r4_prices_by_product
			out["r4_diag"] = r4_final
	# R5.0 (diagnostico): serie por nacao/dia, retratos por pool nos dias de
	# gate e agregados do fecho. Sem a flag o JSON continua o de antes.
	if _r5_diag:
		out["r5_diag"] = r5_final
	# R5f: diagnostico por nacao da trajetoria (ancora, fluxo, teto). So'
	# aparece com a flag ON; o status diario ja' leva o resumo
	# `people_migration`.
	if _people_migration_on and sim.has_method("get_migration_trajectory_info"):
		out["migration_trajectory"] = sim.get_migration_trajectory_info()
	# R3b (diagnóstico): retratos por cidade de `pop.savings` × soma dos
	# quintis, só com `--r3-savings-diag=1`. Sem a flag o JSON não muda.
	if _r3_savings_diag:
		out["r3_savings_diag"] = {
			"days": _r3_savings_days,
			"rows": _r3_savings_rows,
		}
	# G2 (perf): custo por fase do nucleo (us/dia); so instrumentacao.
	if _profile:
		out["profile"] = _profile_block(sim)
		out["profile"]["harness_tick_us_per_day"] = \
			float(_prof_tick_us) / float(maxi(1, _days))
		out["profile"]["harness_status_us_per_day"] = \
			float(_prof_status_us) / float(maxi(1, _days))
		out["profile"]["harness_summary_us_per_day"] = \
			float(_prof_summary_us) / float(maxi(1, _days))
		out["profile"]["perf_path"] = _perf_path
	# FASE 0 MT: caminho da serie diaria JSONL (quando o perfil foi ligado).
	if _prof_active and _prof_detail_supported:
		out["profile_jsonl"] = _profile_jsonl
	# R2a (rework.banks): retratos d0/30/60/90/fim (capital, seed_scale,
	# funding, claim, adequacao e PIB anualizado por nacao). So com
	# `--banks-diag`: sem a flag o JSON e exatamente o de antes.
	if _banks_diag:
		out["banks_diag"] = _banks_diag_block(sim)
	if not _group_probe_id.is_empty():
		out["group_probe"] = _group_probe_rows
	if _fx_seed_days > 0:
		out["fx_scenario"] = _fx_report(sim, _fx_seed_days)
	if _cotton_diag:
		# D-125: diagnóstico do algodão (só medição).
		out["cotton_diag"] = _cotton_report(sim)
	# ESCALA §17.13/B2: bloco de medicao do teto por cais no fecho. So' com a
	# flag pedida; sem ela o JSON continua exatamente o de antes.
	if _port_budget_on and _effective_ports_day0():
		out["port_budget"] = _port_budget_report(status_final)
	# ESCALA §19.13: contadores do canal B2B do dia final (so' com a flag; o
	# OFF continua exatamente o JSON de antes).
	if _b2b_on:
		out["b2b"] = status_final.get("b2b", {})
	# C3/D-111: o bloco do crédito é medido sempre que o mundo tem crédito
	# ligado — por flag de laboratório OU por default do jogo (D-111).
	var credit := _credit_report(sim)
	if _credit or bool(credit["enabled"]):
		out["credit"] = credit
	# D-131 (medicao): regressao futura da contabilidade. Com a serie diaria
	# ligada, `contador == serie + posttick` tem de fechar (e nenhum posttick
	# pode ser negativo). Falha aborta o run com exit != 0, como o gate.
	if _r3_diag and not bank_money_reconcile_ok:
		print("[c1] FALHA: contador bancario nao fecha: contador=%.6f "
			% bank_money_counter_end
			+ "serie=%.6f posttick=%.6f fechado=%.6f residual=%.6f "
			% [bank_money_series_sum, bank_money_posttick_total,
				bank_money_closed_total,
				bank_money_counter_end - bank_money_closed_total]
			+ "posttick_min=%.6f dias=%d"
			% [bank_money_posttick_min, bank_money_last_day])
		quit(1)
		return
	# R8.0 (rework.fleet_diag): bloco SO LEITURA do status final com a flag ON.
	# `status_without_fleet_diag_sha256` re-hasheia o status sem a chave nova
	# (mesma serializacao do hash de status) para provar que ON x OFF difere so'
	# pelo bloco aditivo. Sem a flag o JSON da sonda continua exatamente igual.
	# R8.7 (rework.vehicle_inputs / rework.vehicle_pop_demand): blocos
	# aditivos SO com a flag ON (OFF sem chave no status, JSON identico).
	if status_final.has("vehicle_inputs"):
		out["vehicle_inputs"] = status_final.get("vehicle_inputs", {})
	if status_final.has("vehicle_pop_demand"):
		out["vehicle_pop_demand"] = status_final.get(
			"vehicle_pop_demand", {})
	if status_final.has("fleet_diag"):
		out["fleet_diag"] = status_final.get("fleet_diag", {})
		var status_wo_fleet: Dictionary = status_final.duplicate()
		status_wo_fleet.erase("fleet_diag")
		out["status_without_fleet_diag_sha256"] = \
			_sha256_text(JSON.stringify(status_wo_fleet))
	# R8.1 (rework.fleet_entities): bloco dos pools com dono com a flag ON.
	# `status_without_fleet_entities_sha256` re-hasheia o status sem a chave
	# nova (mesma serializacao do hash de status) para provar que ON x OFF
	# difere so' pelo bloco aditivo. Sem a flag o JSON continua exatamente igual.
	if status_final.has("fleet_entities"):
		out["fleet_entities"] = status_final.get("fleet_entities", {})
		var status_wo_fleet_entities: Dictionary = status_final.duplicate()
		status_wo_fleet_entities.erase("fleet_entities")
		out["status_without_fleet_entities_sha256"] = \
			_sha256_text(JSON.stringify(status_wo_fleet_entities))
	# R8.2 etapa 1 (rework.fleet_freight): diagnostico somente leitura do
	# frete ao dono x origem; so' e' emitido quando a flag de laboratorio e'
	# pedida (ON ou OFF explicito), para o JSON OFF sem argumento continuar
	# identico ao pin.
	if _fleet_freight_set:
		var ff_diag := _fleet_freight_report(sim, status_final,
			fleet_freight_origin_cumulative)
		out["fleet_freight_diag"] = ff_diag
		if status_final.has("fleet_freight"):
			out["fleet_freight"] = status_final.get("fleet_freight", {})
		print(("[c1] R8.2 frete: pago_acum=%.4f origem_acum=%.4f " \
			+ "total_acum=%.4f hoje_grupos=%.4f hoje_origem=%.4f " \
			+ "hoje_total=%.4f grupos=%d")
			% [float(ff_diag.get("fleet_freight_paid_total", 0.0)),
				float(ff_diag.get("origin_freight_cumulative", 0.0)),
				float(ff_diag.get("total_freight_cumulative", 0.0)),
				float(ff_diag.get("groups_freight_today_sum", 0.0)),
				float(ff_diag.get("origin_freight_today", 0.0)),
				float(ff_diag.get("total_freight_today", 0.0)),
				int(ff_diag.get("groups_positive", 0))])
	# R8.3 etapa 1 da instrucao (rework.fleet_acquisition): diagnostico somente
	# leitura da aquisicao a vista / baixa; so' e' emitido quando a flag de
	# laboratorio e' pedida (OFF sem argumento mantem o JSON anterior).
	if _fleet_acquisition_set:
		var fa_diag := _fleet_acquisition_report(sim, status_final,
			fleet_acquisition_start)
		out["fleet_acquisition_diag"] = fa_diag
		print(("[c1] R8.3 aquisicao: capex_grupos=%.4f capex_frotas=%.4f " \
			+ "diff=%.6f grupos=%d comprados=%.4f (dom=%.4f intl=%.4f) " \
			+ "veiculos=%.1f->%.1f " \
			+ "baixados_impl=%.1f cap_t_dia=%.1f->%.1f (%.2f%%)")
			% [float(fa_diag.get("groups_capex_sum", 0.0)),
				float(fa_diag.get("fleets_capex_sum", 0.0)),
				float(fa_diag.get("fleets_capex_diff", 0.0)),
				int(fa_diag.get("groups_positive", 0)),
				float(fa_diag.get("vehicles_bought_delta", 0.0)),
				float(fa_diag.get("vehicles_bought_domestic_delta", 0.0)),
				float(fa_diag.get("vehicles_bought_abroad_delta", 0.0)),
				float(fa_diag.get("vehicles_start", 0.0)),
				float(fa_diag.get("vehicles_end", 0.0)),
				float(fa_diag.get("vehicles_retired_implied", 0.0)),
				float(fa_diag.get("capacity_tons_day_start", 0.0)),
				float(fa_diag.get("capacity_tons_day_end", 0.0)),
				float(fa_diag.get("capacity_tons_day_delta_pct", 0.0))])
	# FASE MT (sec 5.2): os TRES hashes (trajectory + save + status) sao o
	# criterio de determinismo. Reporta sempre no stdout; com `--expect-*-sha`
	# (ou OGS_C1_EXPECT_*_SHA) compara com a referencia e reprova se qualquer
	# um divergir.
	var _need_hashes := _prof_active \
		or _expect_trajectory_sha != "" or _expect_save_sha != "" \
		or _expect_status_sha != ""
	var _final_save_sha := ""
	var _final_status_sha := ""
	if _need_hashes:
		_final_status_sha = _sha256_text(JSON.stringify(status_final))
		if sim.has_method("to_snapshot"):
			_final_save_sha = _sha256_text(JSON.stringify(sim.to_snapshot()))
	out["save_sha256"] = _final_save_sha
	out["status_sha256"] = _final_status_sha
	var _hash_gate_failed := false
	print("[c1] hashes: trajectory=%s save=%s status=%s"
		% [trajectory, _final_save_sha, _final_status_sha])
	if _expect_trajectory_sha != "" \
			and trajectory != _expect_trajectory_sha:
		print("[c1] FALHA hash gate: trajectory=%s esperado=%s"
			% [trajectory, _expect_trajectory_sha])
		_hash_gate_failed = true
	if _expect_save_sha != "" and _final_save_sha != _expect_save_sha:
		print("[c1] FALHA hash gate: save=%s esperado=%s"
			% [_final_save_sha, _expect_save_sha])
		_hash_gate_failed = true
	if _expect_status_sha != "" \
			and _final_status_sha != _expect_status_sha:
		print("[c1] FALHA hash gate: status=%s esperado=%s"
			% [_final_status_sha, _expect_status_sha])
		_hash_gate_failed = true
	if _hash_gate_failed:
		out["gate_ok"] = false
	out["hash_gate_failed"] = _hash_gate_failed
	# FASE 0 MT: linha de resumo do JSONL (totais, hashes e metadados).
	if _prof_active and _prof_jsonl_file != null and _prof_detail_supported:
		var _hash_block := {
			"trajectory_sha256": trajectory,
			"save_sha256": _final_save_sha,
			"status_sha256": _final_status_sha,
		}
		var _denom := float(maxi(1, _prof_days_emitted))
		var _phases_per_day: Dictionary = {}
		for key: Variant in _prof_phases_total:
			_phases_per_day[key] = \
				float(_prof_phases_total[key]) / _denom
		var _nested_per_day: Dictionary = {}
		for key: Variant in _prof_nested_total:
			_nested_per_day[key] = \
				float(_prof_nested_total[key]) / _denom
		var _worker_per_day: Dictionary = {}
		for key: Variant in _prof_worker_total:
			_worker_per_day[key] = \
				float(_prof_worker_total[key]) / _denom
		var _summary := {
			"type": "summary",
			"days": _prof_days_emitted,
			"wall_us_total": int(round(_prof_wall_total)),
			"wall_us_per_day": int(round(_prof_wall_total / _denom)),
			"cpu_us_total": int(round(_prof_cpu_total)),
			"cpu_us_per_day": int(round(_prof_cpu_total / _denom)),
			"phases_us_per_day": _phases_per_day,
			"phases_nested_us_per_day": _nested_per_day,
			"worker_us_per_day": _worker_per_day,
			"pool": _prof_pool_total,
			"build": _prof_build,
			"env": _prof_env,
			"world": _prof_world,
			"hash": _hash_block,
		}
		_prof_jsonl_file.store_line(JSON.stringify(_summary))
		_prof_jsonl_file.close()
		_prof_jsonl_file = null
		print("[c1] perfil FASE 0 MT: jsonl=%s dias=%d"
			% [_profile_jsonl, _prof_days_emitted])
	var file := FileAccess.open(_out, FileAccess.WRITE)
	if file == null:
		print("[c1] FALHA: não escreveu " + _out)
	else:
		file.store_string(JSON.stringify(out, "  ", true))
		file.close()
	var recon_label := "n/d"
	if _r3_diag:
		recon_label = "ok" if bank_money_reconcile_ok else "NAO"
	print("[c1] dias=%d falências=%d violações=%d travados=%d "
		% [_days, int(out["bankruptcies"]), violation_count, stalled]
		+ "residuo_inv_ticks=%d drift=%.6f "
		% [invariant_daily_max_abs, float(out["drift"])]
		+ "drift_cum=%.6f drift_dia_max=%.6f banco(recon=%s serie=%.6f "
		% [float(out["drift_cumulative"]), float(out["drift_daily_max"]),
			recon_label, bank_money_series_sum]
		+ "posttick=%.6f) portão=%d/%d mediana=%.4f trajectory=%s"
		% [bank_money_posttick_total, int(food["below_gate"]),
			int(food["nations"]), float(food["median"]),
			String(out["trajectory_sha256"]).substr(0, 8)])
	print("[c1] residuo principal (invariante ticks): max_abs_dia=%d "
		% invariant_daily_max_abs
		+ "serie=%s (tolerancia zero; violacoes=%d)"
		% [str(invariant_daily_ticks), violation_count])
	print("[c1] diagnostico residuo hibrido (ulp binary64 de money_total; "
		+ "nao e erro de conservacao): ulp_ticks=%.6f"
		% hybrid_residue_diag_ulp_ticks)
	var gate_window_label := "dias 2..N" if _food_gate_mode == "v2" \
		else "dias 1..N (legado)"
	print("[c1] gate R6a: modo=%s limiar=%.3f janela=%s | v2 abaixo=%d/%d "
		% [_food_gate_mode, float(food_v2.get("gate", GATE)),
			gate_window_label, int(food_v2["below_gate"]),
			int(food_v2["nations"])]
		+ "mediana=%.4f | legado abaixo=%d/%d mediana=%.4f"
		% [float(food_v2["median"]), int(food_legacy["below_gate"]),
			int(food_legacy["nations"]), float(food_legacy["median"])])
	print("[c1] D-117: extras vs controle=%d %s | falências por entidade=%d"
		% [gate_extras.size(), str(gate_extras), bankruptcies_detail.size()])
	if not bankruptcies_detail.is_empty():
		var lines := PackedStringArray()
		for record: Dictionary in bankruptcies_detail:
			lines.append("%s/%s/%s dia %d" % [String(record.get("nation", "")),
				String(record.get("sector", "")), String(record.get("building_id", "")),
				int(record.get("day", 0))])
		print("[c1] D-117 falências: " + " | ".join(lines))
	if _cotton_diag:
		print(_cotton_summary(out.get("cotton_diag", {}), bankruptcies_detail))
	if not _goods_diag_ids.is_empty():
		_print_goods_diag(out["goods_diag"])
	var crisis_report: Dictionary = out.get("bank_crisis", {})
	print("[c1] C6: corridas=%d resoluções=%d eventos=%d fundo=%.2f prêmios=%.2f "
		% [int(crisis_report.get("runs", 0)),
		int(crisis_report.get("resolutions", 0)),
		int(crisis_report.get("crisis_events", 0)),
		float(crisis_report.get("fund", 0.0)),
		float(crisis_report.get("premiums", 0.0))]
		+ "redesconto=%.2f fuga=%.2f confiança_min=%.4f"
		% [float(crisis_report.get("lolr_borrowed", 0.0)),
		float(crisis_report.get("capital_flight", 0.0)),
		float(crisis_report.get("confidence_min", 1.0))])
	var d126: Dictionary = out.get("crisis", {})
	if not d126.is_empty():
		print("[c1] D-126: demissões=%d vagas_cortadas=%.1f rescisão=%.0f "
			% [int(d126.get("layoffs", 0)), float(d126.get("jobs_cut", 0.0)),
				float(d126.get("severance_paid", 0.0))]
			+ "crédito=%.0f renegociações=%d multa=%.0f "
			% [float(d126.get("loans", 0.0)),
				int(d126.get("renegotiations", 0)),
				float(d126.get("penalty_paid", 0.0))]
			+ "liquidações=%d (%.0f t) hibernações=%d reaberturas=%d "
			% [int(d126.get("liquidations", 0)),
				float(d126.get("liquidated_t", 0.0)),
				int(d126.get("mothballs", 0)), int(d126.get("reopens", 0))]
			+ "leilões=%d sem_comprador=%d usinas=%d área=%d"
			% [int(d126.get("auctions", 0)), int(d126.get("auctions_unsold", 0)),
				int(d126.get("power_auctions", 0)),
				int(d126.get("farm_area_reductions", 0))])
		var entities: Dictionary = out.get("crisis_entities", {})
		if not entities.is_empty():
			print("[c1] D-126 hibernados por produto (top): %s | usinas=%d | estágios=%s"
				% [str(entities.get("mothballed_by_product", {})),
					int(entities.get("mothballed_plants", 0)),
					str(entities.get("buildings_by_stage", {}))])
	var d131: Dictionary = out.get("ai_brain", {})
	if not d131.is_empty():
		print("[c1] D-131 IA: enabled=%s tentativas=%d rejeitadas=%d (%.1f%%) "
			% ["1" if bool(d131.get("enabled", false)) else "0",
				int(d131.get("attempts", 0)), int(d131.get("rejected", 0)),
				float(d131.get("reject_share", 0.0)) * 100.0]
			+ "investimentos=%d (privado=%d grupo=%d)"
			% [int(d131.get("investments_total", 0)),
				int(d131.get("investments_private", 0)),
				int(d131.get("investments_group", 0))])
		# Precedência: `%` liga mais que `+`; agrupa as duas partes antes de formatar
		# (senão o primeiro trecho sai com os `%d` literais).
		print(("[c1] D-131 B: candidatos únicos/mês=%d rejeitados caixa/mês=%d "
			+ "risco=%d anti-manada máx 30d=%d")
			% [int(d131.get("unique_candidates_month", 0)),
				int(d131.get("unique_rejected_month", 0)),
				int(d131.get("risk_rejected", 0)),
				int(d131.get("herd_max_plants_30d", 0))])
	print("[c1] balanço: financeiro=%.6f caixa_residual=%.6f PL_famílias=%.0f "
		% [float((balance["invariant"] as Dictionary).get("financial_sum", 0.0)),
			float((balance["invariant"] as Dictionary).get("cash_residual", 0.0)),
			float((balance["world"] as Dictionary).get("families_net_worth", 0.0))]
		+ "atrasado=%.0f saída=" % float((balance["invariant"] as Dictionary)
			.get("receivables", 0.0)) + _out)
	var stock_line: Dictionary = out.get("stock", {})
	if not stock_line.is_empty():
		print("[c1] bolsa (C5): indice=%.1f variacao p10/p50/p90=%.2f%%/%.2f%%/%.2f%%"
			% [float(stock_line.get("index_global", 100.0)),
				100.0 * float(stock_line.get("variation_p10", 0.0)),
				100.0 * float(stock_line.get("variation_p50", 0.0)),
				100.0 * float(stock_line.get("variation_p90", 0.0))]
			+ " confianca p10/p50/p90=%.3f/%.3f/%.3f papeis=%d dividendo=%.0f"
			% [float(stock_line.get("confidence_p10", 1.0)),
				float(stock_line.get("confidence_p50", 1.0)),
				float(stock_line.get("confidence_p90", 1.0)),
				int(stock_line.get("listed", 0)),
				float(stock_line.get("dividends_paid", 0.0))]
			+ " investimento=%.0f"
			% float(stock_line.get("investment_capex_total", 0.0)))
	# Gate de fecho (R6): um dia travado ou uma violação do invariante REPROVA.
	# `final_day < days` significa que o mundo não mediu o que foi pedido; não
	# há "OK" por ter iterado o laço `days` vezes.
	if stalled > 0 or violation_count > 0 or _hash_gate_failed:
		print("[c1] FALHA: gate de conservação/determinismo reprovado — "
			+ "travados=%d violações=%d hash_gate_failed=%s último_dia=%d/%d"
			% [stalled, violation_count, str(_hash_gate_failed),
				int(out["final_day"]), _days])
		quit(1)
		return
	print("[c1] OK: %d d medidos" % _days)
	if _credit or bool(credit["enabled"]):
		print("[c1] crédito (C3): ligado=%s empréstimos=%d dívida=%.3f "
			% [str(credit["enabled"]), int(credit["loans_count"]),
				float(credit["group_debt"])]
			+ "calotes=%d baixas=%.3f patrimônio_banco=%.3f"
			% [int(credit["defaults"]), float(credit["writeoffs"]),
				float(credit["equity"])])
	if _housing_market_check_path != "" and sim.has_method("get_urban_city"):
		# R7.2: leitura only do status/urbano no fecho (nao muda o mundo nem o
		# JSON principal). Conta cidades com price_to_income, pares > 8x,
		# housing_stress maximo e chaves novas nas nacoes do status final.
		var check_cities: Array = _load(CITIES_PATH)
		var check_with := 0
		var check_pairs := 0
		var check_over8 := 0
		var check_null := 0
		var check_max_pti := -1.0
		var check_worst := ""
		var check_max_stress := -1.0
		# R7.3: agregados read-only do onus de aluguel e do perfil
		# hipotecario (chaves SO quando o status publica; OFF inalterado).
		var check_max_rent_burden := -1.0
		var check_over_rent_cap := 0
		var check_credit_cities := 0
		var check_dry_sales := 0
		var check_dry_sale_value := 0.0
		var check_rent_redirected := 0.0
		var check_dry_refusals := {"stock": 0, "savings": 0, "price": 0}
		var check_grants := {"A": 0, "BBB": 0, "BB": 0, "B": 0, "CCC": 0}
		var check_credit_refusals := {
			"rating": 0, "entrada": 0, "limite": 0,
			"banco": 0, "cooldown": 0, "estoque": 0,
		}
		var check_credit_active := 0
		var check_credit_principal := 0.0
		var check_credit_arrears := 0.0
		var check_credit_defaults := 0
		var check_credit_repossessions := 0
		var check_credit_reo_units := 0.0
		var check_credit_reo_resales := 0
		var check_credit_reo_auctions := 0
		var check_credit_principal_created := 0.0
		var check_credit_principal_paid := 0.0
		var check_credit_interest_paid := 0.0
		# R7.4: agregados read-only dos contadores de construcao recalibrada
		# (chaves SO quando o status publica, ou seja, com housing_supply ON).
		var check_supply_cities := 0
		var check_supply_popular_cities := 0
		var check_supply_dev_projects := [[0, 0], [0, 0], [0, 0]]
		var check_supply_dev_units := [
			[0.0, 0.0], [0.0, 0.0], [0.0, 0.0]]
		var check_supply_popular_projects := 0
		var check_supply_popular_units := 0.0
		var check_supply_social_opened := 0
		var check_supply_social_units := 0.0
		var check_supply_social_open := 0
		var check_supply_social_open_units := 0.0
		var check_supply_poor_above := 0
		var check_supply_pop_block_self := 0
		var check_supply_pop_block_slot := 0
		var check_supply_pop_block_price := 0
		var check_supply_pop_block_units := 0
		var check_max_poor_shortage := -1.0
		var check_poor_above_cities := 0
		var check_supply_dev_open := 0
		var check_supply_dev_open_units := 0.0
		# R7.4 (QA R7.4 bloqueio 1): deficit por tier, participacao da
		# construcao de moradia e contadores MID/ALTO por tier/bloqueio.
		var check_deficit_tier_sum := [0.0, 0.0, 0.0]
		var check_deficit_tier_max := [0.0, 0.0, 0.0]
		var check_deficit_tier_cities := [0, 0, 0]
		var check_shelter_shortfall_total := 0.0
		var check_share_scanned := 0
		var check_share_max := 0.0
		var check_share_sum := 0.0
		var check_share_positive := 0
		var check_raw_deficit_tier_sum := [0.0, 0.0, 0.0]
		var check_raw_deficit_tier_max := [0.0, 0.0, 0.0]
		var check_raw_deficit_tier_cities := [0, 0, 0]
		var check_supply_tier_shortage_cities := [0, 0, 0]
		var check_supply_tier_shortage_events := [0, 0, 0]
		var check_supply_tier_blocked_price := [0, 0, 0]
		var check_supply_tier_blocked_cash := [0, 0, 0]
		var check_supply_tier_blocked_slot := [0, 0, 0]
		var check_supply_tier_blocked_cost := [0, 0, 0]
		var check_supply_tier_blocked_start := [0, 0, 0]
		var check_cities_stress_positive := 0
		var check_cities_stress_half := 0
		var check_migration_city_in := 0.0
		var check_migration_city_out := 0.0
		for check_c: Variant in check_cities:
			var check_cid := String((check_c as Dictionary).get("id", ""))
			var check_u: Dictionary = sim.get_urban_city(check_cid)
			if check_u.is_empty():
				continue
			if check_u.has("housing_stress") \
					and check_u["housing_stress"] != null:
				check_max_stress = maxf(check_max_stress,
					float(check_u["housing_stress"]))
			# R7.4 (QA R7.4 bloqueio 1): deficit final por tier e
			# participacao da construcao de moradia no status.
			if check_u.has("housing_deficit_by_tier") \
					and check_u["housing_deficit_by_tier"] != null:
				var check_dbt: Array = check_u["housing_deficit_by_tier"]
				for check_t in mini(3, check_dbt.size()):
					var check_dv := float(check_dbt[check_t])
					check_deficit_tier_sum[check_t] += check_dv
					check_deficit_tier_max[check_t] = maxf(
						float(check_deficit_tier_max[check_t]), check_dv)
					if check_dv > 1e-9:
						check_deficit_tier_cities[check_t] += 1
			if check_u.has("housing_shelter_shortfall_units") \
					and check_u["housing_shelter_shortfall_units"] != null:
				check_shelter_shortfall_total += float(
					check_u["housing_shelter_shortfall_units"])
			if check_u.has("housing_construction_share") \
					and check_u["housing_construction_share"] != null:
				var check_share := float(
					check_u["housing_construction_share"])
				check_share_scanned += 1
				check_share_sum += check_share
				check_share_max = maxf(check_share_max, check_share)
				if check_share > 1e-9:
					check_share_positive += 1
			if check_u.has("rent_burden") \
					and check_u["rent_burden"] != null:
				var check_rb := float(check_u["rent_burden"])
				check_max_rent_burden = maxf(check_max_rent_burden,
					check_rb)
				if check_rb > 0.40 + 1e-9:
					check_over_rent_cap += 1
			if check_u.has("housing_credit_dry_sales"):
				check_credit_cities += 1
				check_dry_sales += int(check_u["housing_credit_dry_sales"])
				check_dry_sale_value += float(check_u.get(
					"housing_credit_dry_sale_value", 0.0))
				check_rent_redirected += float(check_u.get(
					"housing_credit_rent_redirected", 0.0))
				var check_dr: Dictionary = check_u.get(
					"housing_credit_dry_sale_refusals", {})
				for check_k: String in check_dry_refusals.keys():
					check_dry_refusals[check_k] = int(
						check_dry_refusals[check_k]) + int(
						check_dr.get(check_k, 0))
				var check_hc: Dictionary = check_u.get(
					"housing_credit", {})
				var check_g: Dictionary = check_hc.get(
					"grants_by_rating", {})
				for check_k: String in check_grants.keys():
					check_grants[check_k] = int(check_grants[check_k]) \
						+ int(check_g.get(check_k, 0))
				var check_r: Dictionary = check_hc.get("refusals", {})
				for check_k: String in check_credit_refusals.keys():
					check_credit_refusals[check_k] = int(
						check_credit_refusals[check_k]) + int(
						check_r.get(check_k, 0))
				check_credit_active += int(check_hc.get(
					"active_contracts", 0))
				check_credit_principal += float(check_hc.get(
					"principal_outstanding", 0.0))
				check_credit_arrears += float(check_hc.get(
					"arrears_outstanding", 0.0))
				check_credit_defaults += int(check_hc.get("defaults", 0))
				check_credit_repossessions += int(check_hc.get(
					"repossessions", 0))
				check_credit_reo_units += float(check_hc.get(
					"reo_units", 0.0))
				check_credit_reo_resales += int(check_hc.get(
					"reo_resales", 0))
				check_credit_reo_auctions += int(check_hc.get(
					"reo_auctions", 0))
				check_credit_principal_created += float(check_hc.get(
					"credit_principal_created", 0.0))
				check_credit_principal_paid += float(check_hc.get(
					"credit_principal_paid", 0.0))
				check_credit_interest_paid += float(check_hc.get(
					"credit_interest_paid", 0.0))
			if check_u.has("housing_supply"):
				check_supply_cities += 1
				var check_cs: Dictionary = check_u["housing_supply"]
				var check_dp: Array = check_cs.get(
					"dev_projects_by_tier_trigger", [])
				var check_du: Array = check_cs.get(
					"dev_units_by_tier_trigger", [])
				for check_t in 3:
					if check_t < check_dp.size():
						var check_rp: Variant = check_dp[check_t]
						check_supply_dev_projects[check_t][0] = int(
							check_supply_dev_projects[check_t][0]) \
							+ int((check_rp as Array)[0])
						check_supply_dev_projects[check_t][1] = int(
							check_supply_dev_projects[check_t][1]) \
							+ int((check_rp as Array)[1])
					if check_t < check_du.size():
						var check_ru: Variant = check_du[check_t]
						check_supply_dev_units[check_t][0] = float(
							check_supply_dev_units[check_t][0]) \
							+ float((check_ru as Array)[0])
						check_supply_dev_units[check_t][1] = float(
							check_supply_dev_units[check_t][1]) \
							+ float((check_ru as Array)[1])
				var check_pop_projects := int(
					check_cs.get("popular_dev_projects", 0))
				if check_pop_projects > 0:
					check_supply_popular_cities += 1
				check_supply_popular_projects += check_pop_projects
				check_supply_popular_units += float(
					check_cs.get("popular_dev_units", 0.0))
				check_supply_social_opened += int(
					check_cs.get("social_opened", 0))
				check_supply_social_units += float(
					check_cs.get("social_units", 0.0))
				var check_raw: Array = check_cs.get(
					"tier_raw_deficit", [])
				for check_t in mini(3, check_raw.size()):
					var check_rdv := float(check_raw[check_t])
					check_raw_deficit_tier_sum[check_t] += check_rdv
					check_raw_deficit_tier_max[check_t] = maxf(
						float(check_raw_deficit_tier_max[check_t]), check_rdv)
					if check_rdv > 1e-9:
						check_raw_deficit_tier_cities[check_t] += 1
				var check_seen: Array = check_cs.get(
					"tier_shortage_seen", [])
				var check_events: Array = check_cs.get(
					"tier_shortage_events", [])
				var check_bprice: Array = check_cs.get(
					"tier_blocked_price", [])
				var check_bcash: Array = check_cs.get(
					"tier_blocked_cash", [])
				var check_bslot: Array = check_cs.get(
					"tier_blocked_slot", [])
				var check_bcost: Array = check_cs.get(
					"tier_blocked_cost", [])
				var check_bstart: Array = check_cs.get(
					"tier_blocked_start", [])
				for check_t in 3:
					if check_t < check_seen.size() \
							and bool(check_seen[check_t]):
						check_supply_tier_shortage_cities[check_t] += 1
					if check_t < check_events.size():
						check_supply_tier_shortage_events[check_t] += int(
							check_events[check_t])
					if check_t < check_bprice.size():
						check_supply_tier_blocked_price[check_t] += int(
							check_bprice[check_t])
					if check_t < check_bcash.size():
						check_supply_tier_blocked_cash[check_t] += int(
							check_bcash[check_t])
					if check_t < check_bslot.size():
						check_supply_tier_blocked_slot[check_t] += int(
							check_bslot[check_t])
					if check_t < check_bcost.size():
						check_supply_tier_blocked_cost[check_t] += int(
							check_bcost[check_t])
					if check_t < check_bstart.size():
						check_supply_tier_blocked_start[check_t] += int(
							check_bstart[check_t])
				check_supply_social_open += int(
					check_cs.get("social_open", 0))
				check_supply_social_open_units += float(
					check_cs.get("social_open_units", 0.0))
				check_supply_poor_above += int(
					check_cs.get("poor_above_events", 0))
				check_supply_pop_block_self += int(check_cs.get(
					"popular_blocked_self_social", 0))
				check_supply_pop_block_slot += int(check_cs.get(
					"popular_blocked_slot", 0))
				check_supply_pop_block_price += int(check_cs.get(
					"popular_blocked_price", 0))
				check_supply_pop_block_units += int(check_cs.get(
					"popular_blocked_units", 0))
				var check_poor := float(check_cs.get("poor_shortage", 0.0))
				check_max_poor_shortage = maxf(check_max_poor_shortage,
					check_poor)
				if check_poor > 0.05 + 1e-9:
					check_poor_above_cities += 1
				check_supply_dev_open += int(
					check_cs.get("dev_open", 0))
				check_supply_dev_open_units += float(
					check_cs.get("dev_open_units", 0.0))
				var check_stress := 0.0
				if check_u.has("housing_stress") \
						and check_u["housing_stress"] != null:
					check_stress = float(check_u["housing_stress"])
				if check_stress > 1e-12:
					check_cities_stress_positive += 1
				if check_stress >= 0.5 - 1e-9:
					check_cities_stress_half += 1
				check_migration_city_in += float(check_u.get(
					"region_migration_city_in", 0.0))
				check_migration_city_out += float(check_u.get(
					"region_migration_city_out", 0.0))
			if check_u.get("price_to_income") == null:
				check_null += 1
				continue
			check_with += 1
			for check_pti_v: Variant in (check_u["price_to_income"] as Array):
				var check_pti := float(check_pti_v)
				check_pairs += 1
				if check_pti > check_max_pti:
					check_max_pti = check_pti
					check_worst = check_cid
				if check_pti > 8.0 + 1e-9:
					check_over8 += 1
		var nations_with_market := 0
		var nations_null_market := 0
		for check_n: Variant in status_final.get("nations", []):
			var check_nd := check_n as Dictionary
			if check_nd.get("price_to_income") == null \
					or check_nd.get("cap_rate_effective") == null:
				nations_null_market += 1
			else:
				nations_with_market += 1
		var check_report := {
			"cities_with_pti": check_with, "cities_null": check_null,
			"pairs": check_pairs, "over8": check_over8,
			"max_pti": check_max_pti, "worst": check_worst,
			"max_stress": check_max_stress,
			"max_rent_burden": check_max_rent_burden,
			"over_rent_cap": check_over_rent_cap,
			"nations_with_market": nations_with_market,
			"nations_null_market": nations_null_market,
			"deficit_units_by_tier": check_deficit_tier_sum,
			"max_deficit_units_by_tier": check_deficit_tier_max,
			"cities_deficit_by_tier": check_deficit_tier_cities,
			"shelter_shortfall_total": check_shelter_shortfall_total,
			"construction_share_cities": check_share_scanned,
			"max_construction_share": check_share_max,
			"mean_construction_share": (
				check_share_sum / float(check_share_scanned)
				if check_share_scanned > 0 else 0.0),
			"cities_construction_share_positive": check_share_positive,
		}
		if check_credit_cities > 0:
			check_report["housing_credit_cities"] = check_credit_cities
			check_report["dry_sales"] = check_dry_sales
			check_report["dry_sale_value"] = check_dry_sale_value
			check_report["rent_redirected"] = check_rent_redirected
			check_report["dry_sale_refusals"] = check_dry_refusals
			check_report["grants_by_rating"] = check_grants
			check_report["credit_refusals"] = check_credit_refusals
			check_report["active_contracts"] = check_credit_active
			check_report["principal_outstanding"] = check_credit_principal
			check_report["arrears_outstanding"] = check_credit_arrears
			check_report["defaults"] = check_credit_defaults
			check_report["repossessions"] = check_credit_repossessions
			check_report["reo_units"] = check_credit_reo_units
			check_report["reo_resales"] = check_credit_reo_resales
			check_report["reo_auctions"] = check_credit_reo_auctions
			check_report["credit_principal_created"] = \
				check_credit_principal_created
			check_report["credit_principal_paid"] = \
				check_credit_principal_paid
			check_report["credit_interest_paid"] = \
				check_credit_interest_paid
		if check_supply_cities > 0:
			check_report["housing_supply_cities"] = check_supply_cities
			check_report["supply_dev_projects_by_tier_trigger"] = \
				check_supply_dev_projects
			check_report["supply_dev_units_by_tier_trigger"] = \
				check_supply_dev_units
			check_report["supply_popular_dev_projects"] = \
				check_supply_popular_projects
			check_report["supply_popular_dev_units"] = \
				check_supply_popular_units
			check_report["supply_popular_cities"] = \
				check_supply_popular_cities
			check_report["supply_social_opened"] = \
				check_supply_social_opened
			check_report["supply_social_units"] = \
				check_supply_social_units
			check_report["raw_deficit_units_by_tier"] = \
				check_raw_deficit_tier_sum
			check_report["max_raw_deficit_units_by_tier"] = \
				check_raw_deficit_tier_max
			check_report["cities_raw_deficit_by_tier"] = \
				check_raw_deficit_tier_cities
			check_report["supply_tier_shortage_cities"] = \
				check_supply_tier_shortage_cities
			check_report["supply_tier_shortage_events"] = \
				check_supply_tier_shortage_events
			check_report["supply_tier_blocked_price"] = \
				check_supply_tier_blocked_price
			check_report["supply_tier_blocked_cash"] = \
				check_supply_tier_blocked_cash
			check_report["supply_tier_blocked_slot"] = \
				check_supply_tier_blocked_slot
			check_report["supply_tier_blocked_cost"] = \
				check_supply_tier_blocked_cost
			check_report["supply_tier_blocked_start"] = \
				check_supply_tier_blocked_start
			check_report["supply_social_open"] = check_supply_social_open
			check_report["supply_social_open_units"] = \
				check_supply_social_open_units
			check_report["supply_poor_above_events"] = \
				check_supply_poor_above
			check_report["supply_popular_blocked_self_social"] = \
				check_supply_pop_block_self
			check_report["supply_popular_blocked_slot"] = \
				check_supply_pop_block_slot
			check_report["supply_popular_blocked_price"] = \
				check_supply_pop_block_price
			check_report["supply_popular_blocked_units"] = \
				check_supply_pop_block_units
			check_report["max_poor_shortage"] = check_max_poor_shortage
			check_report["cities_poor_above"] = check_poor_above_cities
			check_report["supply_dev_open"] = check_supply_dev_open
			check_report["supply_dev_open_units"] = \
				check_supply_dev_open_units
			check_report["cities_stress_positive"] = \
				check_cities_stress_positive
			check_report["cities_stress_ge_half"] = \
				check_cities_stress_half
			check_report["migration_city_in"] = check_migration_city_in
			check_report["migration_city_out"] = check_migration_city_out
		print("[housing-check] " + JSON.stringify(check_report))
		var check_f := FileAccess.open(_housing_market_check_path,
			FileAccess.WRITE)
		if check_f != null:
			check_f.store_string(JSON.stringify(check_report, "  ", true))
			check_f.close()
	quit(0)


## D-131 (fase A): parâmetros/contadores do cérebro da IA e as plantas novas
## emitidas pela IA (`build` AI-* e `group_invest` AI-GRP-*). Só medição.
func _ai_brain_report(sim) -> Dictionary:
	if not sim.has_method("get_ai_brain_status"):
		return {}
	var status: Dictionary = sim.get_ai_brain_status()
	var private_builds := 0
	var group_builds := 0
	for entry: Variant in sim.get_command_log():
		if not entry is Dictionary:
			continue
		var command: Dictionary = entry
		var kind := String(command.get("type", ""))
		var strings: Array = command.get("s", [])
		if strings.size() < 2:
			continue
		var target := String(strings[1])
		if kind == "build" and target.begins_with("AI-") \
				and not target.begins_with("AI-GRP-"):
			private_builds += 1
		elif kind == "group_invest" and target.begins_with("AI-GRP-"):
			group_builds += 1
	return {
		"enabled": float((status.get("params", {}) as Dictionary)
			.get("enabled", 0.0)) > 0.5,
		"params": status.get("params", {}),
		"attempts": int(status.get("attempts", 0)),
		"rejected": int(status.get("rejected", 0)),
		"reject_share": float(status.get("reject_share", 0.0)),
		"investments_private": private_builds,
		# O log do grupo usa o id `GRP-*` (não `AI-GRP-*`); o contador do
		# núcleo é a fonte do que foi REALMENTE criado.
		"investments_group": int(status.get("group_created", group_builds)),
		"investments_total": private_builds
			+ int(status.get("group_created", group_builds)),
		"unique_candidates_month":
			int(status.get("unique_candidates_month", 0)),
		"unique_rejected_month":
			int(status.get("unique_rejected_month", 0)),
		"risk_rejected": int(status.get("risk_rejected", 0)),
		# D-131 fase C: distribuição por gate e contadores do grupo.
		"exposure_rejected": int(status.get("exposure_rejected", 0)),
		"herd_rejected": int(status.get("herd_rejected", 0)),
		"loss_blocked": int(status.get("loss_blocked", 0)),
		"competition_skipped": int(status.get("competition_skipped", 0)),
		"group_attempts": int(status.get("group_attempts", 0)),
		"group_rejected": int(status.get("group_rejected", 0)),
		"herd_max_plants_30d": int(status.get("herd_max_plants_30d", 0)),
		# D-131 fase C (diagnóstico): reprovações por gate e amostras.
		"gate_rejected": status.get("gate_rejected", {}),
		"group_gate_rejected": status.get("group_gate_rejected", {}),
		"samples": status.get("samples", []),
		"group_samples": status.get("group_samples", []),
		"zero_revenue": int(status.get("zero_revenue", 0)),
		"group_zero_revenue": int(status.get("group_zero_revenue", 0)),
		"group_executed": int(status.get("group_executed", 0)),
		"group_created": int(status.get("group_created", 0)),
	}


## D-126: contadores da sobrevivência em crise no fecho (só medição). O status
## do núcleo é a fonte única; o nome do campo segue o contrato do `crisis.json`.
func _crisis_report(sim) -> Dictionary:
	if not sim.has_method("get_crisis_status"):
		return {}
	var status: Dictionary = sim.get_crisis_status()
	var params: Dictionary = status.get("params", {})
	return {
		"enabled": float(params.get("enabled", 0.0)) > 0.5,
		"layoffs": int(status.get("layoffs", 0)),
		"jobs_cut": float(status.get("jobs_cut", 0.0)),
		"severance_paid": float(status.get("severance_paid", 0.0)),
		"loans": float(status.get("loans", 0.0)),
		"renegotiations": int(status.get("renegotiations", 0)),
		"penalty_paid": float(status.get("penalty_paid", 0.0)),
		"liquidations": int(status.get("liquidations", 0)),
		"liquidated_t": float(status.get("liquidated_t", 0.0)),
		"liquidated_value": float(status.get("liquidated_value", 0.0)),
		"mothballs": int(status.get("mothballs", 0)),
		"reopens": int(status.get("reopens", 0)),
		"reopen_paid": float(status.get("reopen_paid", 0.0)),
		"auctions": int(status.get("auctions", 0)),
		"auction_value": float(status.get("auction_value", 0.0)),
		"auctions_unsold": int(status.get("auctions_unsold", 0)),
		"farm_area_reductions": int(status.get("farm_area_reductions", 0)),
		"power_auctions": int(status.get("power_auctions", 0)),
		"power_auction_value": float(status.get("power_auction_value", 0.0)),
	}


## D-126: onde a crise está, por produto (só medição). Ajuda a separar a
## hibernação de fazenda (sazonal) da de indústria quando o portão se move.
func _crisis_entities(sim) -> Dictionary:
	if not sim.has_method("get_crisis_status"):
		return {}
	var status: Dictionary = sim.get_crisis_status()
	var by_product: Dictionary = {}
	var stage_counts: Dictionary = {}
	var unavailable_by_product: Dictionary = {}
	var unavailable_plants := 0
	for row_value: Variant in status.get("buildings", []):
		var row: Dictionary = row_value
		var stage := int(row.get("crisis_stage", 0))
		if stage > 0:
			var stage_key := str(stage)
			stage_counts[stage_key] = int(stage_counts.get(stage_key, 0)) + 1
		if bool(row.get("mothballed", false)):
			var product := String(row.get("output_product", "?"))
			by_product[product] = int(by_product.get(product, 0)) + 1
		# ESCOPO §17.14 (C-TRADE-COVERAGE): motivo declarado do insumo que
		# faltou (cobertura mundial < limiar), por produto.
		if row.has("input_unavailable"):
			var missing := String(row.get("input_unavailable", ""))
			if not missing.is_empty():
				unavailable_plants += 1
				unavailable_by_product[missing] = int(
					unavailable_by_product.get(missing, 0)) + 1
	var top: Array = []
	for product: Variant in by_product:
		top.append([String(product), int(by_product[product])])
	top.sort_custom(func(a: Array, b: Array) -> bool:
		return int(a[1]) > int(b[1]))
	var top_dict: Dictionary = {}
	for index in mini(top.size(), 12):
		top_dict[String(top[index][0])] = int(top[index][1])
	var unavailable_top: Array = []
	for product: Variant in unavailable_by_product:
		unavailable_top.append(
			[String(product), int(unavailable_by_product[product])])
	unavailable_top.sort_custom(func(a: Array, b: Array) -> bool:
		return int(a[1]) > int(b[1]))
	var unavailable_dict: Dictionary = {}
	for index in mini(unavailable_top.size(), 12):
		var key := String(unavailable_top[index][0])
		unavailable_dict[key] = int(unavailable_top[index][1])
	var plants_mothballed := 0
	for plant_value: Variant in status.get("power_plants", []):
		if bool((plant_value as Dictionary).get("mothballed", false)):
			plants_mothballed += 1
	return {
		"mothballed_by_product": top_dict,
		"mothballed_products": top.size(),
		"mothballed_plants": plants_mothballed,
		"buildings_by_stage": stage_counts,
		"input_unavailable_by_product": unavailable_dict,
		"input_unavailable_plants": unavailable_plants,
	}


func _credit_report(sim) -> Dictionary:
	# C3 (D-107) + D-111: o crédito de empresa medido no fim do mundo. Medido
	# sempre que o mundo tem crédito ligado (default do jogo ou flag).
	var bank: Dictionary = sim.get_bank_status()
	var totals: Dictionary = bank.get("totals", {})
	return {
		"enabled": bool((bank.get("policy", {}) as Dictionary).get(
			"enabled", false)),
		"group_debt": float(totals.get("group_debt", 0.0)),
		"loans": float(totals.get("loans", 0.0)),
		"bc_borrowing": float(totals.get("bc_borrowing", 0.0)),
		"capital": float(totals.get("capital", 0.0)),
		"equity": float(totals.get("equity", 0.0)),
		"loans_count": int(totals.get("loans_count", 0)),
		"defaults": int(totals.get("defaults", 0)),
		"writeoffs": float(totals.get("writeoffs", 0.0)),
	}


## C6 (D-114): medição da crise no fecho do mundo (só leitura).
func _bank_crisis_report(sim) -> Dictionary:
	if not sim.has_method("get_bank_status"):
		return {}
	var status: Dictionary = sim.get_bank_status()
	var totals: Dictionary = status.get("totals", {})
	var out := {}
	for key in ["confidence_min", "confidence_max", "confidence_sum", "fund",
			"premiums", "payouts", "runs", "run_days", "resolutions",
			"run_withdrawn", "run_cash", "run_public", "capital_flight",
			"lolr_borrowed", "lolr_interest", "insured_payout", "bailin_cut",
			"treasury_rescue", "crisis_events"]:
		out[key] = totals.get(key, 0.0)
	out["insurance"] = status.get("insurance", [])
	out["events"] = status.get("events", [])
	return out


func _banks_totals(sim) -> Dictionary:
	# C4 (D-110): agregados dos bancos na data final (medidos do estado).
	var status: Dictionary = sim.get_bank_status()
	var totals: Dictionary = status.get("totals", {})
	var out := {}
	var keys := ["cash", "capital", "equity", "deposits", "loans",
		"interest_income", "interest_expense", "retained", "dividends",
		"remittance", "remittance_origin", "harvest_interest",
		"defaults", "writeoffs", "loans_count", "m0", "m1",
		"deposits_funding", "deposits_total", "capital_target",
		"capital_ratio", "paid_in_ratio"]
	for key in keys:
		out[key] = totals.get(key, 0.0)
	return out


## R2a (rework.banks): retrato por nacao dos bancos num dia — capital pago,
## alvo do modelo, seeding, funding, claim, adequacao e o PIB anualizado
## medido ate aqui. So leitura.
func _banks_snapshot(sim, day: int, status: Dictionary) -> Dictionary:
	if not sim.has_method("get_bank_status"):
		return {"day": day}
	var bank_status: Dictionary = sim.get_bank_status()
	var totals: Dictionary = bank_status.get("totals", {})
	var gdp_nations := _banks_gdp_annual()
	var nations: Array = []
	for row: Dictionary in (bank_status.get("nations", []) as Array):
		var tag := String(row.get("nation", ""))
		nations.append({
			"nation": tag,
			"banks": int(row.get("banks", 0)),
			"capital": float(row.get("capital", 0.0)),
			"capital_target": float(row.get("capital_target", 0.0)),
			"seed_scale": float(row.get("seed_scale", 0.0)),
			"equity": float(row.get("equity", 0.0)),
			"loans": float(row.get("loans", 0.0)),
			"equity_ratio": float(row.get("equity_ratio", 0.0)),
			"deposits": float(row.get("deposits", 0.0)),
			"deposits_funding": float(row.get("deposits_funding", 0.0)),
			"model_gdp_annual": float(gdp_nations.get(tag, 0.0)),
		})
	# Papeis por banco (nome, charter, seed_scale) para o relatorio.
	var roles: Array = []
	for row: Dictionary in (bank_status.get("banks", []) as Array):
		roles.append({
			"id": String(row.get("id", "")),
			"nation": String(row.get("nation", "")),
			"role": String(row.get("role", "")),
			"charter": String(row.get("charter", "")),
			"status": String(row.get("name_status", "")),
			"capital": float(row.get("capital", 0.0)),
			"capital_target": float(row.get("capital_target", 0.0)),
			"seed_scale": float(row.get("seed_scale", 0.0)),
			"reference_scale": float(row.get("reference_scale", 0.0)),
			"reference_gap": float(row.get("reference_gap", 0.0)),
			"public_cap_deferred": String(row.get("public_cap_deferred", "")),
		})
	return {
		"day": day,
		"money_total": float(status.get("money_total", 0.0)),
		"rework": sim.get_rework_params().get("banks", {})
			if sim.has_method("get_rework_params") else {},
		"totals": {
			"capital": float(totals.get("capital", 0.0)),
			"capital_target": float(totals.get("capital_target", 0.0)),
			"paid_in_ratio": float(totals.get("paid_in_ratio", 0.0)),
			"capital_ratio": float(totals.get("capital_ratio", 0.0)),
			"loans": float(totals.get("loans", 0.0)),
			"equity": float(totals.get("equity", 0.0)),
			"deposits": float(totals.get("deposits", 0.0)),
			"deposits_funding": float(totals.get("deposits_funding", 0.0)),
			"deposit_claims": float(totals.get("deposit_claims", 0.0)),
			"broad_money": float(totals.get("broad_money", 0.0)),
			"m0_gross": float(totals.get("m0_gross", 0.0)),
			"m0_net": float(totals.get("m0_net", 0.0)),
			"m1": float(totals.get("m1", 0.0)),
			"dividends": float(totals.get("dividends", 0.0)),
			"retained": float(totals.get("retained", 0.0)),
			"defaults": int(totals.get("defaults", 0)),
			"banks": int(totals.get("banks", 0)),
			"seed_source": String(totals.get("seed_source", "")),
		},
		"nations": nations,
		"roles": roles,
	}


## R2a: acumula o PIB diario por nacao a partir do status (mesma unidade XGS
## do resto do harness). Anualiza x365 no fim.
func _banks_accumulate_gdp(status: Dictionary) -> void:
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		if tag.is_empty():
			continue
		_banks_gdp[tag] = float(_banks_gdp.get(tag, 0.0)) \
			+ float(city_row.get("gdp", 0.0))
	_banks_gdp_days += 1


func _banks_gdp_annual() -> Dictionary:
	var out := {}
	if _banks_gdp_days <= 0:
		return out
	var scale := 365.0 / float(_banks_gdp_days)
	for tag: Variant in _banks_gdp:
		out[String(tag)] = float(_banks_gdp[tag]) * scale
	return out


## R2a: bloco publicado no JSON (`--banks-diag`): flags efetivas, origem do
## seed, retratos e o PIB anualizado medido por nacao.
func _banks_diag_block(sim) -> Dictionary:
	var banks_cfg: Dictionary = {}
	if sim.has_method("get_rework_params"):
		banks_cfg = sim.get_rework_params().get("banks", {})
	return {
		"requested": {
			"enabled": _banks_on,
			"capital": _banks_capital_on,
			"deposits": _banks_deposits_on,
			"seed": _banks_seed_on,
			"seed_path": _bank_seed_path if not _bank_seed_path.is_empty() \
				else BANK_SEED_PATH,
		},
		"effective": banks_cfg,
		"seed_source": String(banks_cfg.get("seed_source", "")),
		"gdp_annual": _banks_gdp_annual(),
		"timeline": _banks_timeline,
	}


## Percentil linear de uma lista JÁ ordenada (0..1); vazio = 0.
func _pct(values: Array, fraction: float) -> float:
	if values.is_empty():
		return 0.0
	var position := fraction * float(values.size() - 1)
	var low := int(floor(position))
	var high := int(ceil(position))
	var weight := position - float(low)
	return float(values[low]) * (1.0 - weight) + float(values[high]) * weight


func _stock_report(sim, start: Dictionary, final_status: Dictionary,
		formed: Dictionary = {}) -> Dictionary:
	# C5 (D-112): índice das praças no ano (variação por bolsa), confiança
	# final, dividendos/remessa e o investimento medido dos grupos. Só medição.
	if not sim.has_method("get_stock_status"):
		return {}
	var end: Dictionary = sim.get_stock_status()
	var totals: Dictionary = end.get("totals", {})
	var out: Dictionary = {
		"index_global": float(totals.get("index_global", 100.0)),
		"market_cap": float(totals.get("market_cap", 0.0)),
		"book_equity": float(totals.get("book_equity", 0.0)),
		"listed": int(totals.get("listed", 0)),
		"exchanges": int(totals.get("exchanges", 0)),
		"dividends_paid": float(totals.get("dividends_paid", 0.0)),
		"remittance": float(totals.get("remittance", 0.0)),
		"remittance_origin": float(totals.get("remittance_origin", 0.0)),
		"equity_identity": float(totals.get("equity_identity", 0.0)),
	}
	var start_index: Dictionary = {}
	for row: Dictionary in start.get("exchanges", []):
		start_index[String(row.get("nation", ""))] = float(
			row.get("index", 100.0))
	var changes: Array = []
	var confidences: Array = []
	for row: Dictionary in end.get("exchanges", []):
		var nation := String(row.get("nation", ""))
		confidences.append(float(row.get("confidence", 1.0)))
		if not start_index.has(nation):
			continue
		var base := float(start_index[nation])
		if base <= 0.0 or float(row.get("index_base", 0.0)) <= 0.0:
			continue
		changes.append(float(row.get("index", 100.0)) / base - 1.0)
	changes.sort()
	confidences.sort()
	out["exchange_changes"] = changes.size()
	out["variation_p10"] = _pct(changes, 0.10)
	out["variation_p50"] = _pct(changes, 0.50)
	out["variation_p90"] = _pct(changes, 0.90)
	out["confidence_p10"] = _pct(confidences, 0.10)
	out["confidence_p50"] = _pct(confidences, 0.50)
	out["confidence_p90"] = _pct(confidences, 0.90)
	var qs: Array = []
	for row: Dictionary in end.get("tickers", []):
		if bool(row.get("listed", false)):
			qs.append(float(row.get("q", 0.0)))
	qs.sort()
	out["q_p50"] = _pct(qs, 0.50)
	# Investimento total medido: capex acumulado dos grupos (C3/C4).
	var invested := 0.0
	for group: Dictionary in sim.get_groups():
		invested += float(group.get("capex_total", 0.0))
	out["investment_capex_total"] = invested
	out["bankruptcies"] = int(final_status.get("bankruptcies", -1))
	# C5-fix (D-112): variação por PAPEL da formação do índice até o fim do ano,
	# com a causa medida (lucro de referência e confiança da praça).
	var paper_changes: Array = []
	var paper_detail: Array = []
	# D-113: piso de base da variação = preço mínimo de listagem declarado.
	var base_floor := float((end.get("policy", {}) as Dictionary).get(
		"min_listed_price", 0.0))
	var below_base := 0
	var base_ema: Dictionary = {}
	var base_conf: Dictionary = {}
	var base_price: Dictionary = {}
	var base_rate: Dictionary = {}
	var end_rate: Dictionary = {}
	for row: Dictionary in formed.get("exchanges", []):
		base_conf[String(row.get("nation", ""))] = float(
			row.get("confidence", 1.0))
		base_rate[String(row.get("nation", ""))] = float(
			row.get("policy_rate", 0.0))
	for row: Dictionary in end.get("exchanges", []):
		end_rate[String(row.get("nation", ""))] = float(
			row.get("policy_rate", 0.0))
	for row: Dictionary in formed.get("tickers", []):
		base_ema[String(row.get("group_id", ""))] = float(
			row.get("profit_ema", 0.0))
		base_price[String(row.get("group_id", ""))] = float(
			row.get("price", 0.0))
	for row: Dictionary in end.get("tickers", []):
		if not bool(row.get("listed", false)):
			continue
		var group_id := String(row.get("group_id", ""))
		var old_price := float(base_price.get(group_id, 0.0))
		if old_price <= 0.0 or not base_price.has(group_id):
			continue
		# D-113: a bolsa não publica variação percentual sobre base abaixo do
		# piso de listagem declarado. Papel assim é CONTADO, não escondido.
		if old_price < base_floor:
			below_base += 1
			continue
		var new_price := float(row.get("price", 0.0))
		var change := new_price / old_price - 1.0
		var old_ema := float(base_ema.get(group_id, 0.0))
		var new_ema := float(row.get("profit_ema", 0.0))
		var nation := String(row.get("exchange", ""))
		var old_conf := float(base_conf.get(nation, 1.0))
		var new_conf := float(_confidence_of(end, nation))
		paper_changes.append(change)
		paper_detail.append({
			"group_id": group_id,
			"nation": nation,
			"change": change,
			"price_start": old_price,
			"price_end": new_price,
			"profit_ema_start": old_ema,
			"profit_ema_end": new_ema,
			"profit_change": (new_ema / old_ema - 1.0) if old_ema > 0.0 else null,
			"confidence_start": old_conf,
			"confidence_end": new_conf,
			"confidence_change": new_conf / old_conf - 1.0 if old_conf > 0.0 else null,
			"rate_start": float(base_rate.get(nation, 0.0)),
			"rate_end": float(end_rate.get(nation, 0.0)),
			"pe": float(row.get("pe", 0.0)),
			"q": float(row.get("q", 0.0)),
		})
	paper_changes.sort()
	out["paper_changes"] = paper_changes.size()
	out["paper_below_base"] = below_base
	out["paper_base_floor"] = base_floor
	out["paper_variation_p10"] = _pct(paper_changes, 0.10)
	out["paper_variation_p50"] = _pct(paper_changes, 0.50)
	out["paper_variation_p90"] = _pct(paper_changes, 0.90)
	# Calibração pré-C6 (D-113): PORTE do papel no dia de formação — preço e
	# lucro anualizado medido. É o que define micro-cap de base ~0 (a variação
	# relativa sobre preço perto de zero não é informação de mercado).
	var formation_price: Array = []
	var formation_earnings: Array = []
	for row: Dictionary in formed.get("tickers", []):
		formation_price.append(float(row.get("price", 0.0)))
		formation_earnings.append(float(row.get("profit_ema", 0.0)) * 365.0)
	formation_price.sort()
	formation_earnings.sort()
	out["formation_papers"] = formation_price.size()
	out["formation_price_pct"] = {
		"p1": _pct(formation_price, 0.01),
		"p5": _pct(formation_price, 0.05),
		"p10": _pct(formation_price, 0.10),
		"p25": _pct(formation_price, 0.25),
		"p50": _pct(formation_price, 0.50),
		"p90": _pct(formation_price, 0.90),
		"p99": _pct(formation_price, 0.99),
	}
	out["formation_earnings_pct"] = {
		"p1": _pct(formation_earnings, 0.01),
		"p5": _pct(formation_earnings, 0.05),
		"p10": _pct(formation_earnings, 0.10),
		"p25": _pct(formation_earnings, 0.25),
		"p50": _pct(formation_earnings, 0.50),
		"p90": _pct(formation_earnings, 0.90),
		"p99": _pct(formation_earnings, 0.99),
	}
	paper_detail.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return absf(float(a["change"])) > absf(float(b["change"])))
	out["paper_extremes"] = paper_detail.slice(0, 5)
	return out


## Linha do tempo agregada da bolsa (só medição): o que move o índice — lucro
## de referência, patrimônio medido, múltiplo (taxa) ou confiança.
func _stock_timeline_row(sim, day: int) -> Dictionary:
	var status: Dictionary = sim.get_stock_status()
	var totals: Dictionary = status.get("totals", {})
	var earnings := 0.0
	for row: Dictionary in status.get("tickers", []):
		if bool(row.get("listed", false)):
			earnings += float(row.get("profit_ema", 0.0))
	var rates: Array = []
	var confs: Array = []
	for row: Dictionary in status.get("exchanges", []):
		rates.append(float(row.get("policy_rate", 0.0)))
		confs.append(float(row.get("confidence", 1.0)))
	rates.sort()
	confs.sort()
	return {
		"day": day,
		"listed": int(totals.get("listed", 0)),
		"market_cap": float(totals.get("market_cap", 0.0)),
		"book_equity": float(totals.get("book_equity", 0.0)),
		"index_global": float(totals.get("index_global", 100.0)),
		"earnings_daily_sum": earnings,
		"rate_median": _pct(rates, 0.50),
		"confidence_median": _pct(confs, 0.50),
	}


## Confiança da praça no status (1.0 se a nação não aparece).
func _confidence_of(status: Dictionary, nation: String) -> float:
	for row: Dictionary in status.get("exchanges", []):
		if String(row.get("nation", "")) == nation:
			return float(row.get("confidence", 1.0))
	return 1.0


# ---------------------------------------------------------------------------
# E2/E3/E5 (D-117) — diagnóstico fino (só medição; nada move dinheiro).
# ---------------------------------------------------------------------------

## Metadados de goods.json: setor (agricultura/indústria alimentícia), se é
## comida e o tipo (raw/intermediate/final). Uma leitura por rodada.
func _load_goods_meta() -> void:
	_goods_sector.clear()
	_goods_food.clear()
	_goods_kind.clear()
	var goods: Variant = _load(GOODS_PATH)
	if typeof(goods) != TYPE_ARRAY:
		return
	for item: Variant in goods:
		if typeof(item) != TYPE_DICTIONARY:
			continue
		var row: Dictionary = item
		var good_id := String(row.get("id", ""))
		_goods_sector[good_id] = String(row.get("sector", ""))
		_goods_food[good_id] = bool(row.get("food", false))
		_goods_kind[good_id] = String(row.get("kind", ""))
		_goods_price_base[good_id] = float(row.get("base_price", 0.0))


## Retrato dos edifícios (id → última operação conhecida) + energia da cidade.
## Consulta de leitura (`get_city_status`); não altera o mundo nem o status
## leve que alimenta o hash de trajetória.
func _buildings_snapshot(sim: Object, cities: Array, power: Dictionary) -> Dictionary:
	var products: PackedStringArray = sim.get_products()
	var power_cities: Dictionary = power.get("cities", {})
	var out: Dictionary = {}
	if _cotton_diag:
		_cotton_day_prices = []
		_cotton_day_sums = {"sold": 0.0, "supply": 0.0, "demand": 0.0,
			"stock": 0.0, "shortage": 0.0, "surplus": 0.0}
	for city_row: Dictionary in cities:
		var cid := String(city_row.get("id", ""))
		var city_status: Dictionary = sim.get_city_status(cid)
		var grid_row: Dictionary = power_cities.get(cid, {})
		var markets: Array = city_status.get("markets", [])
		if _cotton_diag and _cotton_index >= 0 and _cotton_index < markets.size():
			_cotton_market_add(markets[_cotton_index])
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			var output_index := int(building_row.get("output_product", -1))
			var output_name := ""
			if output_index >= 0 and output_index < products.size():
				output_name = products[output_index]
			var market_row: Dictionary = {}
			if output_index >= 0 and output_index < markets.size():
				market_row = markets[output_index]
			var building_id := String(building_row.get("id", ""))
			out[building_id] = {
				"building_id": building_id,
				"city": cid,
				"nation": String(city_status.get("nation", "")),
				"sector": output_name,
				"owner": String(building_row.get("owner", "")),
				"revenue": float(building_row.get("revenue", 0.0)),
				"costs": float(building_row.get("costs", 0.0)),
				"profit": float(building_row.get("profit", 0.0)),
				"loss_days": int(building_row.get("loss_days", 0)),
				"capacity": float(building_row.get("capacity", 0.0)),
				"utilization": float(building_row.get("utilization", 0.0)),
				# D-125 (diagnóstico do algodão): equipe, eficiência e mercado
				# do produto da própria construção.
				"jobs": float(building_row.get("jobs", 0.0)),
				"workers": float(building_row.get("workers", 0.0)),
				"efficiency": float(building_row.get(
					"production_efficiency", -1.0)),
				"equipment": float(building_row.get("equipment", -1.0)),
				"last_utilization": float(building_row.get(
					"last_utilization", -1.0)),
				"market_price": float(market_row.get("price", 0.0)),
				"market_sold": float(market_row.get("sold", 0.0)),
				"market_stock": float(market_row.get("stock", 0.0)),
				"market_supply": float(market_row.get("supply", 0.0)),
				"market_demand": float(market_row.get("demand", 0.0)),
				"market_shortage": float(market_row.get("shortage", 0.0)),
				"market_surplus": float(market_row.get("surplus", 0.0)),
				"power_price": float(grid_row.get("price", 0.0)),
				"power_cost_industry": float(
					grid_row.get("power_cost_industry", 0.0)),
				"power_served_ratio": float(
					grid_row.get("served_ratio", 1.0)),
				"power_ration_days": int(grid_row.get("ration_days", 0)),
			}
	return out


# --- D-125: diagnóstico do algodão (só medição) ------------------------------
## Retrato por snapshot de falência: cada fazenda de algodão com equipe,
## eficiência, produção, receita/custo e mercado; a oferta/demanda de algodão
## no mundo; e a contagem de algodão/têxteis por nação. Nada muda o mundo.
func _cotton_accumulate(day_now: int, snapshot: Dictionary,
		status: Dictionary) -> void:
	var firm_cash: Dictionary = {}
	for city_row: Dictionary in (status.get("cities", []) as Array):
		firm_cash[String(city_row.get("id", ""))] = float(
			city_row.get("firm_cash", 0.0))
	var counts := {"day": day_now, "cotton_world": 0, "cotton_by_nation": {},
		"fabric_world": 0, "fabric_by_nation": {},
		"clothes_world": 0, "clothes_by_nation": {}}
	for building_id: Variant in snapshot:
		var record: Dictionary = snapshot[building_id]
		var sector := String(record.get("sector", ""))
		var nation := String(record.get("nation", ""))
		if sector == "fabric":
			counts["fabric_world"] = int(counts["fabric_world"]) + 1
			(counts["fabric_by_nation"] as Dictionary)[nation] = int(
				(counts["fabric_by_nation"] as Dictionary).get(nation, 0)) + 1
		elif sector == "clothes":
			counts["clothes_world"] = int(counts["clothes_world"]) + 1
			(counts["clothes_by_nation"] as Dictionary)[nation] = int(
				(counts["clothes_by_nation"] as Dictionary).get(nation, 0)) + 1
		elif sector != "cotton":
			continue
		counts["cotton_world"] = int(counts["cotton_world"]) + 1
		(counts["cotton_by_nation"] as Dictionary)[nation] = int(
			(counts["cotton_by_nation"] as Dictionary).get(nation, 0)) + 1
		var entry: Dictionary = _cotton_farms.get(String(building_id), {})
		if entry.is_empty():
			entry = {
				"building_id": String(building_id),
				"city": String(record.get("city", "")),
				"nation": nation,
				"owner": String(record.get("owner", "")),
				"ai_built": String(building_id).begins_with("AI-"),
				"first_seen_day": day_now,
				# Janela honesta do nascimento: entre o snapshot anterior e este.
				"born_after_day": _cotton_last_day,
				"rows": [],
			}
			_cotton_farms[String(building_id)] = entry
		(entry["rows"] as Array).append({
			"day": day_now,
			"firm_cash": float(firm_cash.get(String(record.get("city", "")),
				0.0)),
			"jobs": float(record.get("jobs", 0.0)),
			"workers": float(record.get("workers", 0.0)),
			"capacity": float(record.get("capacity", 0.0)),
			"efficiency": float(record.get("efficiency", -1.0)),
			"equipment": float(record.get("equipment", -1.0)),
			"utilization": float(record.get("utilization", 0.0)),
			"last_utilization": float(record.get("last_utilization", -1.0)),
			"revenue": float(record.get("revenue", 0.0)),
			"costs": float(record.get("costs", 0.0)),
			"profit": float(record.get("profit", 0.0)),
			"loss_days": int(record.get("loss_days", 0)),
			"price": float(record.get("market_price", 0.0)),
			"sold": float(record.get("market_sold", 0.0)),
			"stock": float(record.get("market_stock", 0.0)),
			"supply": float(record.get("market_supply", 0.0)),
			"demand": float(record.get("market_demand", 0.0)),
			"shortage": float(record.get("market_shortage", 0.0)),
			"surplus": float(record.get("market_surplus", 0.0)),
		})
	_cotton_last_day = day_now
	_cotton_counts.append(counts)
	_cotton_prices.append(_cotton_market_row(day_now))


## Soma o mercado de algodão de uma cidade (dentro de `_buildings_snapshot`).
func _cotton_market_add(market: Dictionary) -> void:
	var price := float(market.get("price", 0.0))
	if price > 0.0:
		_cotton_day_prices.append(price)
	for field: String in ["sold", "supply", "demand", "stock", "shortage",
			"surplus"]:
		_cotton_day_sums[field] = float(_cotton_day_sums.get(field, 0.0)) \
			+ float(market.get(field, 0.0))


## Oferta/demanda/preço do algodão no mundo no dia (mercados das cidades).
func _cotton_market_row(day_now: int) -> Dictionary:
	if _cotton_index < 0:
		return {"day": day_now}
	var prices: Array = _cotton_day_prices.duplicate()
	prices.sort()
	var median := 0.0
	if not prices.is_empty():
		median = float(prices[prices.size() / 2])
	var mean := 0.0
	if not prices.is_empty():
		for price: Variant in prices:
			mean += float(price)
		mean /= float(prices.size())
	return {"day": day_now, "cities": prices.size(), "mean": mean,
		"median": median, "min": float(prices[0]) if not prices.is_empty() else 0.0,
		"max": float(prices[-1]) if not prices.is_empty() else 0.0,
		"sold": float(_cotton_day_sums.get("sold", 0.0)),
		"supply": float(_cotton_day_sums.get("supply", 0.0)),
		"demand": float(_cotton_day_sums.get("demand", 0.0)),
		"stock": float(_cotton_day_sums.get("stock", 0.0)),
		"shortage": float(_cotton_day_sums.get("shortage", 0.0)),
		"surplus": float(_cotton_day_sums.get("surplus", 0.0))}


## Fecha o bloco do diagnóstico: planos de safra de algodão (definições do
## núcleo) para dizer se a cidade da fazenda tem plano sazonal fixo.
func _cotton_report(sim: Object) -> Dictionary:
	var plan_cities: Array = []
	var plan_rows: Array = []
	var snapshot: Dictionary = {}
	if sim.has_method("to_snapshot"):
		snapshot = sim.to_snapshot()
	var definitions: Dictionary = snapshot.get("definitions", {})
	for plan: Variant in (definitions.get("crop_plans", []) as Array):
		if typeof(plan) != TYPE_DICTIONARY:
			continue
		var row: Dictionary = plan
		if String(row.get("product", "")) != "cotton":
			continue
		var city := String(row.get("city", ""))
		if not plan_cities.has(city):
			plan_cities.append(city)
		plan_rows.append({"city": city,
			"area_ha": float(row.get("area_ha", 0.0)),
			"yield_t_ha": float(row.get("yield_t_ha", 0.0))})
	for building_id: Variant in _cotton_farms:
		var entry: Dictionary = _cotton_farms[building_id]
		entry["has_crop_plan"] = plan_cities.has(String(entry.get("city", "")))
	return {"farms": _cotton_farms, "prices": _cotton_prices,
		"counts": _cotton_counts, "cotton_plan_cities": plan_cities,
		"cotton_plans": plan_rows}


## Resumo impresso do diagnóstico do algodão: as fazendas fechadas, o último
## retrato antes da falência e a trajetória do preço.
func _cotton_summary(diag: Dictionary, bankruptcies: Array) -> String:
	var farms: Dictionary = diag.get("farms", {})
	var counts: Array = diag.get("counts", [])
	var lines := PackedStringArray()
	var last_count: Dictionary = counts[counts.size() - 1] if not counts.is_empty() else {}
	lines.append("[c1] D-125 algodão: fazendas=%d planos=%d fechadas=%d %s" % [
		farms.size(), (diag.get("cotton_plan_cities", []) as Array).size(),
		bankruptcies.size(),
		"mundo=%d" % int(last_count.get("cotton_world", 0))])
	for record: Dictionary in bankruptcies:
		var id := String(record.get("building_id", ""))
		if not id.begins_with("AI-COTTON"):
			continue
		var entry: Dictionary = farms.get(id, {})
		var rows: Array = entry.get("rows", [])
		var last: Dictionary = rows[rows.size() - 1] if not rows.is_empty() else {}
		lines.append(("  %s %s/%s nasceu>%d fechou=%d plano=%s "
			+ "eff=%.3f workers=%.1f/%.1f util=%.3f preço=%.2f "
			+ "rev=%.2f custo=%.2f loss=%d") % [
			id, String(entry.get("nation", "")),
			String(entry.get("city", "")),
			int(entry.get("born_after_day", 0)), int(record.get("day", 0)),
			"sim" if bool(entry.get("has_crop_plan", false)) else "nao",
			float(last.get("efficiency", -1.0)),
			float(last.get("workers", 0.0)), float(last.get("jobs", 0.0)),
			float(last.get("utilization", 0.0)), float(last.get("price", 0.0)),
			float(last.get("revenue", 0.0)), float(last.get("costs", 0.0)),
			int(last.get("loss_days", 0))])
	var price_lines := PackedStringArray()
	for row: Variant in (diag.get("prices", []) as Array):
		var price_row: Dictionary = row
		var day := int(price_row.get("day", 0))
		if day in [5, 90, 180, 270, 365]:
			price_lines.append("d%d mediana=%.3f min=%.2f max=%.2f sold=%.1f stock=%.0f" % [
				day, float(price_row.get("median", 0.0)),
				float(price_row.get("min", 0.0)), float(price_row.get("max", 0.0)),
				float(price_row.get("sold", 0.0)), float(price_row.get("stock", 0.0))])
	lines.append("  preço: " + " | ".join(price_lines))
	return "\n".join(lines)


## Acumula, por nação, a conta de energia e o PIB do dia (mesma unidade XGS:
## as duas grandezas saem do status do mesmo mundo). A razão anual é o teste de
## escala econômica do preço.
func _accumulate_energy(acc: Dictionary, status: Dictionary,
		power: Dictionary) -> void:
	var power_cities: Dictionary = power.get("cities", {})
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		if tag.is_empty():
			continue
		var entry: Dictionary = acc.get(tag, {
			"bill": 0.0, "gen_cost": 0.0, "gdp": 0.0,
			"demand_mwh": 0.0, "served_mwh": 0.0})
		entry["gdp"] = float(entry["gdp"]) \
			+ float(city_row.get("gdp", 0.0))
		var cid := String(city_row.get("id", ""))
		var grid_row: Dictionary = power_cities.get(cid, {})
		if not grid_row.is_empty():
			var served := float(grid_row.get("served_mwh", 0.0))
			entry["bill"] = float(entry["bill"]) \
				+ served * float(grid_row.get("tariff",
					grid_row.get("price", 0.0)))
			# F5 (t151): custo de GERACAO medido (servido x atacado), a
			# parcela que fica com a usina; o resto da conta e' margem.
			entry["gen_cost"] = float(entry["gen_cost"]) \
				+ served * float(grid_row.get("average_cost", 0.0))
			entry["demand_mwh"] = float(entry["demand_mwh"]) \
				+ float(grid_row.get("demand_mwh", 0.0))
			entry["served_mwh"] = float(entry["served_mwh"]) + served
		acc[tag] = entry


## Acumula o fluxo anual de cada ligação (o status por ligação é do dia).
func _accumulate_links(acc: Dictionary, power: Dictionary) -> void:
	var nations: Dictionary = power.get("nations", {})
	for row: Dictionary in (power.get("interconnects", []) as Array):
		var a := String(row.get("a", ""))
		var b := String(row.get("b", ""))
		if a.is_empty() or b.is_empty():
			continue
		var key := a + "-" + b
		var entry: Dictionary = acc.get(key, {
			"a": a, "b": b,
			"capacity_mw": float(row.get("capacity_mw", 0.0)),
			"flow_mwh": 0.0,
			"sent_mwh": 0.0,
			"value": 0.0,
			"flow_days": 0,
			"importer_days": 0,
			"importer_short_days": 0,
			"importers": {},
		})
		var flow := float(row.get("flow_mwh", 0.0))
		entry["flow_mwh"] = float(entry["flow_mwh"]) + flow
		entry["sent_mwh"] = float(entry["sent_mwh"]) \
			+ float(row.get("sent_mwh", 0.0))
		entry["value"] = float(entry["value"]) + float(row.get("value", 0.0))
		if flow > 0.0:
			entry["flow_days"] = int(entry["flow_days"]) + 1
		var importer := String(row.get("importer", ""))
		if not importer.is_empty():
			entry["importer_days"] = int(entry["importer_days"]) + 1
			var seen: Dictionary = entry["importers"]
			seen[importer] = int(seen.get(importer, 0)) + 1
			if nations.has(importer) and float((nations[importer] as Dictionary)
					.get("served_ratio", 1.0)) < 0.995:
				entry["importer_short_days"] = \
					int(entry["importer_short_days"]) + 1
		acc[key] = entry


## Primeiro dia em que a média de 30 d por nação cruza o portão de comida.
func _track_gate_first(history: Array, gate_first: Dictionary,
		day: int) -> void:
	var sums: Dictionary = {}
	for day_ratio: Dictionary in history:
		for tag: Variant in day_ratio:
			var tag_text := String(tag)
			var entry: Dictionary = sums.get(tag_text, {"sum": 0.0, "days": 0})
			entry["sum"] = float(entry["sum"]) + float(day_ratio[tag])
			entry["days"] = int(entry["days"]) + 1
			sums[tag_text] = entry
	for tag: Variant in sums:
		var tag_text := String(tag)
		if gate_first.has(tag_text):
			continue
		var entry: Dictionary = sums[tag]
		var average := float(entry["sum"]) / float(maxi(1, int(entry["days"])))
		if average < GATE:
			gate_first[tag_text] = {"day": day, "food_avg30": average}


## Nações que já cruzavam o portão no controle sem energia (rodada anterior).
func _control_below() -> Array:
	if _control_path.is_empty():
		return []
	var data: Variant = _load(_control_path)
	if typeof(data) != TYPE_DICTIONARY:
		return []
	var gate: Variant = (data as Dictionary).get(
		"food_gate_v2" if _food_gate_mode == "v2" else "food_gate", {})
	if typeof(gate) != TYPE_DICTIONARY and _food_gate_mode == "v2":
		# Controle antigo (sem a banda v2): compara com a banda legada dele.
		gate = (data as Dictionary).get("food_gate", {})
	if typeof(gate) != TYPE_DICTIONARY:
		return []
	var below: Variant = (gate as Dictionary).get("below", [])
	return below if typeof(below) == TYPE_ARRAY else []


## Preço médio da comida por nação (ponderado por estoque) — base do ano e
## fecho. Mercados só existem no `get_city_status` (passada pesada).
func _food_price_by_nation(sim: Object, status: Dictionary) -> Dictionary:
	var products: PackedStringArray = sim.get_products()
	var raw: Dictionary = {}
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		if tag.is_empty():
			continue
		var cid := String(city_row.get("id", ""))
		var city_status: Dictionary = sim.get_city_status(cid)
		var entry: Dictionary = raw.get(tag, {"sum": 0.0, "weight": 0.0})
		for market_row: Dictionary in (city_status.get("markets", []) as Array):
			var product_index := int(market_row.get("product", -1))
			if product_index < 0 or product_index >= products.size():
				continue
			var good_id := products[product_index]
			if not bool(_goods_food.get(good_id, false)):
				continue
			var weight := maxf(1.0, float(market_row.get("stock", 0.0)))
			entry["sum"] = float(entry["sum"]) \
				+ float(market_row.get("price", 0.0)) * weight
			entry["weight"] = float(entry["weight"]) + weight
		raw[tag] = entry
	var out: Dictionary = {}
	for tag: Variant in raw:
		var entry: Dictionary = raw[tag]
		var weight := float(entry["weight"])
		out[String(tag)] = float(entry["sum"]) / weight if weight > 0.0 \
			else 0.0
	return out


func _empty_food_entry() -> Dictionary:
	return {
		"population": 0.0,
		"labor_force": 0.0,
		"unemployed": 0.0,
		"satisfaction_weighted": 0.0,
		"food_spend": 0.0,
		"gdp": 0.0,
		"agro_output_t": 0.0,
		"food_output_t": 0.0,
		"food_revenue": 0.0,
		"food_buildings": 0,
		"price_sum": 0.0,
		"price_weight": 0.0,
		"power_demand": 0.0,
		"power_served": 0.0,
		"power_bill": 0.0,
		"max_ration_days": 0,
		"isolated_cities": 0,
	}


## Cadeia do portão: agro, indústria alimentícia, renda/desemprego, preço e
## energia no fecho, para as nações do portão e do controle. Passada pesada
## única (mercados exigem `get_city_status`).
func _food_chain(sim: Object, status: Dictionary, power: Dictionary,
		gate_below: Array, control_below: Array, gate_first: Dictionary,
		price_base: Dictionary, final_ratios: Array) -> Array:
	var final_lookup: Dictionary = {}
	for ratio_row: Dictionary in final_ratios:
		final_lookup[String(ratio_row.get("nation", ""))] = \
			float(ratio_row.get("food_avg30", -1.0))
	var wanted: Dictionary = {}
	for tag: Variant in gate_below:
		wanted[String(tag)] = true
	for tag: Variant in control_below:
		wanted[String(tag)] = true
	if wanted.is_empty():
		return []
	var products: PackedStringArray = sim.get_products()
	var power_cities: Dictionary = power.get("cities", {})
	# §18.6-2: a safra REAL por nação vem de `crop_plan`/
	# `agri_harvests_today` (`get_agriculture_status`), não de
	# `capacity × utilization × output_scale` — que saía 0,000 nas 52 do
	# portão. `food_output_t` segue a saída industrial (processados).
	var harvest_by_nation: Dictionary = {}
	if sim.has_method("get_agriculture_status"):
		var agri: Dictionary = sim.get_agriculture_status()
		for entry: Variant in Array(agri.get("nations", [])):
			var nation := entry as Dictionary
			var harvest_tag := String(nation.get("nation", ""))
			if harvest_tag.is_empty():
				continue
			var harvest := 0.0
			for crop: Variant in Array(nation.get("crops", [])):
				var crop_row := crop as Dictionary
				if bool(_goods_food.get(
						String(crop_row.get("product", "")), false)):
					harvest += float(
						crop_row.get("delivered_today_t", 0.0))
			harvest_by_nation[harvest_tag] = harvest
	var acc: Dictionary = {}
	for city_row: Dictionary in (status.get("cities", []) as Array):
		var tag := String(city_row.get("nation", ""))
		if not wanted.has(tag):
			continue
		var cid := String(city_row.get("id", ""))
		var city_status: Dictionary = sim.get_city_status(cid)
		var entry: Dictionary = acc.get(tag, _empty_food_entry())
		var pop: Dictionary = city_status.get("pop", {})
		var people := float(pop.get("population", 0.0))
		entry["population"] = float(entry["population"]) + people
		entry["labor_force"] = float(entry["labor_force"]) \
			+ float(pop.get("labor_force", 0.0))
		entry["unemployed"] = float(entry["unemployed"]) \
			+ float(pop.get("unemployed", 0.0))
		entry["satisfaction_weighted"] = \
			float(entry["satisfaction_weighted"]) \
			+ float(pop.get("satisfaction", 0.0)) * people
		entry["food_spend"] = float(entry["food_spend"]) \
			+ float(pop.get("food_spend", 0.0))
		entry["gdp"] = float(entry["gdp"]) \
			+ float(city_status.get("gdp", 0.0))
		for building_row: Dictionary in (city_status.get("buildings", []) as Array):
			var output_index := int(building_row.get("output_product", -1))
			if output_index < 0 or output_index >= products.size():
				continue
			var good_id := products[output_index]
			if not bool(_goods_food.get(good_id, false)):
				continue
			var produced := float(building_row.get("capacity", 0.0)) \
				* float(building_row.get("utilization", 0.0)) \
				* float(building_row.get("output_scale", 0.0))
			# A safra bruta é medida pela agricultura (acima); aqui fica só a
			# saída industrial de comida processada.
			if String(_goods_kind.get(good_id, "")) != "raw":
				entry["food_output_t"] = float(entry["food_output_t"]) \
					+ produced
			entry["food_revenue"] = float(entry["food_revenue"]) \
				+ float(building_row.get("revenue", 0.0))
			entry["food_buildings"] = int(entry["food_buildings"]) + 1
		for market_row: Dictionary in (city_status.get("markets", []) as Array):
			var product_index := int(market_row.get("product", -1))
			if product_index < 0 or product_index >= products.size():
				continue
			var good_id := products[product_index]
			if not bool(_goods_food.get(good_id, false)):
				continue
			var weight := maxf(1.0, float(market_row.get("stock", 0.0)))
			entry["price_sum"] = float(entry["price_sum"]) \
				+ float(market_row.get("price", 0.0)) * weight
			entry["price_weight"] = float(entry["price_weight"]) + weight
		var grid_row: Dictionary = power_cities.get(cid, {})
		if not grid_row.is_empty():
			var demand := float(grid_row.get("demand_mwh", 0.0))
			var served := float(grid_row.get("served_mwh", 0.0))
			entry["power_demand"] = float(entry["power_demand"]) + demand
			entry["power_served"] = float(entry["power_served"]) + served
			entry["power_bill"] = float(entry["power_bill"]) \
				+ served * float(grid_row.get("price", 0.0))
			entry["max_ration_days"] = maxi(int(entry["max_ration_days"]),
				int(grid_row.get("ration_days", 0)))
			if String(grid_row.get("connection", "")) == "isolated":
				entry["isolated_cities"] = \
					int(entry["isolated_cities"]) + 1
		acc[tag] = entry
	var rows: Array = []
	for tag: Variant in acc:
		var tag_text := String(tag)
		var entry: Dictionary = acc[tag]
		var people := float(entry["population"])
		var labor := float(entry["labor_force"])
		var weight := float(entry["price_weight"])
		var price := float(entry["price_sum"]) / weight if weight > 0.0 \
			else 0.0
		var base := float(price_base.get(tag_text, 0.0))
		var demand := float(entry["power_demand"])
		var served := float(entry["power_served"])
		var gate_row: Dictionary = {}
		if gate_first.has(tag_text):
			gate_row = gate_first[tag_text]
		rows.append({
			"nation": tag_text,
			"in_gate": gate_below.has(tag_text),
			"in_control": control_below.has(tag_text),
			"gate_day": int(gate_row.get("day", -1)),
			"food_avg30": float(gate_row.get("food_avg30", -1.0)),
			# Média de 30 d no fecho (o número do portão; `food_avg30` acima é
			# o valor do dia em que a nação cruzou pela primeira vez).
			"food_final30": float(final_lookup.get(tag_text, -1.0)),
			"population": people,
			"gdp": float(entry["gdp"]),
			"gdp_per_capita": float(entry["gdp"]) / people if people > 0.0 \
				else 0.0,
			"unemployment": float(entry["unemployed"]) / labor if labor > 0.0 \
				else 0.0,
			"satisfaction": float(entry["satisfaction_weighted"]) / people \
				if people > 0.0 else 0.0,
			"food_spend_per_capita": float(entry["food_spend"]) / people \
				if people > 0.0 else 0.0,
			# Safra real do dia (t/dia) por nação; 0 quando a nação não tem
			# plano de cultura (não há safra local a medir).
			"agro_output_t": float(harvest_by_nation.get(tag_text, 0.0)),
			"food_output_t": float(entry["food_output_t"]),
			"food_buildings": int(entry["food_buildings"]),
			"food_revenue": float(entry["food_revenue"]),
			"food_price": price,
			"food_price_ratio": price / base if base > 0.0 else 0.0,
			"power_served": served / demand if demand > 0.0 else 1.0,
			"power_price": float(entry["power_bill"]) / served if served > 0.0 \
				else 0.0,
			"power_ration_days": int(entry["max_ration_days"]),
			"isolated_cities": int(entry["isolated_cities"]),
		})
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["food_avg30"]) < float(b["food_avg30"]))
	return rows


## Escala econômica do preço: conta de energia / PIB por nação, e a parcela da
## energia no valor industrial (`power_cost_per_value`, já limitado por
## `industry_cost_share_max`). Referência pública no bloco `reference`.
func _energy_economy(acc: Dictionary, power: Dictionary) -> Dictionary:
	var rows: Array = []
	var percents: Array = []
	var total_bill := 0.0
	var total_gen := 0.0
	var total_gdp := 0.0
	for tag: Variant in acc:
		var entry: Dictionary = acc[tag]
		var gdp := float(entry.get("gdp", 0.0))
		if gdp <= 0.0:
			continue
		var bill := float(entry.get("bill", 0.0))
		total_bill += bill
		total_gen += float(entry.get("gen_cost", 0.0))
		total_gdp += gdp
		var percent := bill / gdp * 100.0
		percents.append(percent)
		rows.append({
			"nation": String(tag),
			"bill": bill,
			"gdp": gdp,
			"bill_pct_gdp": percent,
			"demand_mwh": float(entry.get("demand_mwh", 0.0)),
			"served_mwh": float(entry.get("served_mwh", 0.0)),
		})
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["bill_pct_gdp"]) > float(b["bill_pct_gdp"]))
	percents.sort()
	var industry: Array = []
	var power_cities: Dictionary = power.get("cities", {})
	for cid: Variant in power_cities:
		var value := float((power_cities[cid] as Dictionary)
			.get("power_cost_per_value", 0.0)) * 100.0
		if value > 0.0:
			industry.append(value)
	industry.sort()
	var low_start := maxi(0, rows.size() - 10)
	var sample: Array = []
	for row: Dictionary in rows:
		var tag := String(row["nation"])
		if ENERGY_SAMPLE_NATIONS.has(tag):
			sample.append(row)
	# F5 (t151): decomposicao da conta — o gate via 21,66% e nao via que
	# 11,97 pp era margem de rede e 5,05 pp era premio de importacao.
	var premium_rate := float(power.get("fuel_import_premium", 1.5))
	var import_value := float(power.get("fuel_import_value", 0.0))
	var import_premium := import_value * (1.0 - 1.0 / premium_rate) \
		if premium_rate > 1.0 else 0.0
	return {
		"countries": rows.size(),
		"bill_decomposition": {
			"total_bill": total_bill,
			"generation_cost": total_gen,
			"network_margin": maxf(0.0, total_bill - total_gen),
			"import_fuel_value": import_value,
			"import_premium": import_premium,
			"import_premium_rate": premium_rate,
			"implicit_gdp": total_gdp,
			"generation_pct_gdp": total_gen / total_gdp * 100.0 \
				if total_gdp > 0.0 else 0.0,
			"margin_pct_gdp": maxf(0.0, total_bill - total_gen) \
				/ total_gdp * 100.0 if total_gdp > 0.0 else 0.0,
			"premium_pct_gdp": import_premium / total_gdp * 100.0 \
				if total_gdp > 0.0 else 0.0,
		},
		"bill_pct_gdp": {
			"p10": _pct(percents, 0.10),
			"p50": _pct(percents, 0.50),
			"p90": _pct(percents, 0.90),
			"max": _pct(percents, 1.0),
		},
		"bill_pct_gdp_top": rows.slice(0, mini(10, rows.size())),
		"bill_pct_gdp_low": rows.slice(low_start, rows.size()),
		"aggregate_bill_pct_gdp": total_bill / total_gdp * 100.0 \
			if total_gdp > 0.0 else 0.0,
		"sample": sample,
		"industry_cost_pct_value": {
			"cities": industry.size(),
			"p10": _pct(industry, 0.10),
			"p50": _pct(industry, 0.50),
			"p90": _pct(industry, 0.90),
			"max": _pct(industry, 1.0),
			"cap_pct": 5.0,
		},
		"reference": {
			"bill_pct_gdp_band": [1.5, 4.0],
			"bill_pct_gdp_source": "IEA World Energy Outlook/World Energy "
				+ "Investment; Eurostat electricity prices; Banco Mundial "
				+ "(gasto de eletricidade ~1,5-4% do PIB na maioria dos paises)",
			"industry_cost_pct_value_band": [1.0, 4.0],
			"industry_cost_pct_value_source": "IEA/World Bank: intensidade "
				+ "eletrica industrial ~0,2-0,4 kWh por US$ de valor agregado "
				+ "a preco de ~0,08-0,12 US$/kWh (faixa de custo 1,5-4%)",
		},
	}


## F5 (t151): circulação do dinheiro no fecho — drift por fonte, caixa das
## usinas/empresas e o bloqueio de caixa do B2B por cidade. Só medição.
func _circulation_report(status: Dictionary, power: Dictionary,
		money_start: float, money_end: float,
		bank_money_reconcile: Dictionary) -> Dictionary:
	var banks: Dictionary = status.get("banks", {})
	var crisis: Dictionary = status.get("crisis", {})
	var treasury: Dictionary = status.get("treasury", {})
	var b2b: Dictionary = status.get("b2b", {})
	return {
		"money_start": money_start,
		"money_end": money_end,
		"drift": money_end - money_start,
		"drift_pct": (money_end - money_start) / money_start \
			if money_start > 0.0 else 0.0,
		"bank_money_delta_total": float(
			status.get("bank_money_delta_total", 0.0)),
		# D-131 (medicao): o contador inclui os emprestimos de grupo/cidade
		# pos-tick; a serie diaria de `bank_money_today` nao os ve. Estes dois
		# campos fecham `contador == serie + posttick` (so com --r3-diag).
		"bank_money_series_total": float(
			bank_money_reconcile.get("series_total", 0.0)),
		"bank_money_posttick_total": float(
			bank_money_reconcile.get("posttick_total", 0.0)),
		"bank_money_reconcile_measured": bool(
			bank_money_reconcile.get("measured", false)),
		"bank_money_reconcile_ok": bool(
			bank_money_reconcile.get("ok", false)),
		"deposits": float(banks.get("deposits", 0.0)),
		"loans": float(banks.get("loans", 0.0)),
		"crisis_loans": float(crisis.get("loans", 0.0)),
		"treasury_dividend_total": float(
			treasury.get("dividend_total", 0.0)),
		"plant_cash_total": float(power.get("plant_cash_total", 0.0)),
		"energy_company_cash_total": float(
			power.get("energy_company_cash_total", 0.0)),
		"blocked_cash_city": b2b.get("blocked_cash_city", []),
	}


## Fluxo anual por ligação e as ligações com capacidade e fluxo zero (a
## pergunta do QA: o exportador vizinho tinha excedente no modelo?).
func _link_report(acc: Dictionary, power: Dictionary) -> Dictionary:
	var static_links: Dictionary = {}
	var data: Variant = _load("res://data/definitions/energy/interconnects.json")
	if typeof(data) == TYPE_DICTIONARY:
		for row: Dictionary in ((data as Dictionary).get("links", []) as Array):
			var key := "%s-%s" % [String(row.get("a", "")),
				String(row.get("b", ""))]
			static_links[key] = row
	var nations: Dictionary = power.get("nations", {})
	var rows: Array = []
	var zero: Array = []
	for key: Variant in acc:
		var key_text := String(key)
		var entry: Dictionary = acc[key]
		var capacity := float(entry.get("capacity_mw", 0.0))
		var flow := float(entry.get("flow_mwh", 0.0))
		var base: Dictionary = static_links.get(key_text, {})
		var importer := String(base.get("importer", ""))
		var importer_row: Dictionary = nations.get(importer, {})
		var exporter := String(base.get("exporter", ""))
		var exporter_row: Dictionary = nations.get(exporter, {})
		var row := {
			"a": String(entry.get("a", "")),
			"b": String(entry.get("b", "")),
			"capacity_mw": capacity,
			"flow_mwh": flow,
			"flow_mw_avg": flow / (24.0 * float(maxi(1, _days))),
			"flow_days": int(entry.get("flow_days", 0)),
			"utilization": flow / (24.0 * capacity * float(maxi(1, _days))) \
				if capacity > 0.0 else 0.0,
			"data_importer": importer,
			"data_exporter": exporter,
			"importer_served_ratio": float(
				importer_row.get("served_ratio", 1.0)),
			"exporter_served_ratio": float(
				exporter_row.get("served_ratio", 1.0)),
			"importer_short_days": int(entry.get("importer_short_days", 0)),
			"importers_seen": entry.get("importers", {}),
		}
		rows.append(row)
		if capacity > 0.0 and flow <= 0.0:
			zero.append(row)
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["flow_mwh"]) > float(b["flow_mwh"]))
	zero.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["importer_served_ratio"]) < float(
			b["importer_served_ratio"]))
	var with_flow := 0
	for row: Dictionary in rows:
		if float(row["flow_mwh"]) > 0.0:
			with_flow += 1
	return {
		"links": rows.size(),
		"links_with_flow": with_flow,
		"links_zero_flow": zero.size(),
		"top_by_flow": rows.slice(0, mini(15, rows.size())),
		"zero_flow": zero.slice(0, mini(30, zero.size())),
	}


# ---------------------------------------------------------------------------
# G1 — diag de bens (preço MA30 e oferta/produção por nação). Só medição.
# ---------------------------------------------------------------------------

## Amostra diária barata: `status.light` traz preço/vendido/oferta por cidade
## sem chamar `get_city_status`. `m_supply` é a oferta ao mercado do dia e serve
## de proxy de produção por nação (mesma leitura do `price_trajectory_365`).
func _goods_diag_sample(day: int, status: Dictionary) -> void:
	var light: Dictionary = status.get("light", {})
	var per_city := int(light.get("product_count", 0))
	var products: Array = status.get("products", [])
	var prices: PackedFloat64Array = light.get("m_price", PackedFloat64Array())
	var sold: PackedFloat64Array = light.get("m_sold", PackedFloat64Array())
	var supply: PackedFloat64Array = light.get("m_supply", PackedFloat64Array())
	var b_offs: Array = light.get("b_offset", [])
	var b_out: Array = light.get("b_output_product", [])
	var b_cap: Array = light.get("b_capacity", [])
	var b_util: Array = light.get("b_utilization", [])
	var cities: Array = status.get("cities", [])
	if per_city <= 0 or products.is_empty():
		return
	_goods_diag_days.append(day)
	for good_id: String in _goods_diag_ids:
		var index := products.find(good_id)
		if index < 0:
			continue
		var weighted := 0.0
		var weight := 0.0
		var plain := 0.0
		var priced := 0
		var by_nation: Dictionary = {}
		var sold_by_nation: Dictionary = {}
		var capacity_by_nation: Dictionary = {}
		var output_by_nation: Dictionary = {}
		for slot in cities.size():
			var at: int = slot * per_city + index
			if at >= prices.size():
				break
			var price := float(prices[at])
			var quantity := float(sold[at]) if at < sold.size() else 0.0
			var nation := String((cities[slot] as Dictionary).get("nation", ""))
			if price > 0.0:
				priced += 1
				plain += price
				weighted += price * quantity
				weight += quantity
			var produced := float(supply[at]) if at < supply.size() else 0.0
			if produced > 0.0 or quantity > 0.0:
				if not nation.is_empty():
					if produced > 0.0:
						by_nation[nation] = float(by_nation.get(nation, 0.0)) + produced
					if quantity > 0.0:
						sold_by_nation[nation] = \
							float(sold_by_nation.get(nation, 0.0)) + quantity
			# ESCALA §17.12 leva A: capacidade instalada e realizado
			# (capacidade x utilizacao) da firma, por nacao. Mesmos arrays
			# `light` que a IA le; nada do tick muda.
			if slot + 1 < b_offs.size() and not nation.is_empty():
				var b0 := int(b_offs[slot])
				var b1 := int(b_offs[slot + 1])
				for bi in range(b0, b1):
					if bi >= b_out.size() or int(b_out[bi]) != index:
						continue
					var cap := float(b_cap[bi]) if bi < b_cap.size() else 0.0
					var util := float(b_util[bi]) if bi < b_util.size() else 0.0
					if cap > 0.0:
						capacity_by_nation[nation] = float(
							capacity_by_nation.get(nation, 0.0)) + cap
					if cap * util > 0.0:
						output_by_nation[nation] = float(
							output_by_nation.get(nation, 0.0)) + cap * util
		var mean := 0.0
		if weight > 0.0:
			mean = weighted / weight
		elif priced > 0:
			mean = plain / float(priced)
		var series: Array = _goods_diag_prices.get(good_id, [])
		series.append(mean)
		_goods_diag_prices[good_id] = series
		var supply_series: Array = _goods_diag_supply.get(good_id, [])
		supply_series.append(by_nation)
		_goods_diag_supply[good_id] = supply_series
		var sold_series: Array = _goods_diag_sold.get(good_id, [])
		sold_series.append(sold_by_nation)
		_goods_diag_sold[good_id] = sold_series
		var capacity_series: Array = _goods_diag_capacity.get(good_id, [])
		capacity_series.append(capacity_by_nation)
		_goods_diag_capacity[good_id] = capacity_series
		var output_series: Array = _goods_diag_output.get(good_id, [])
		output_series.append(output_by_nation)
		_goods_diag_output[good_id] = output_series


func _mean_price(series: Array) -> float:
	var total := 0.0
	var count := 0
	for value: Variant in series:
		var price := float(value)
		if price > 0.0:
			total += price
			count += 1
	return total / count if count > 0 else 0.0


func _avg30_by_nation(series: Array) -> Dictionary:
	var window: Array = series.slice(
		maxi(0, series.size() - WINDOW), series.size())
	var totals: Dictionary = {}
	for day_row: Dictionary in window:
		for nation in day_row:
			totals[nation] = float(totals.get(nation, 0.0)) \
				+ float(day_row[nation])
	var days := maxi(1, window.size())
	var by_nation: Dictionary = {}
	for nation in totals:
		by_nation[nation] = float(totals[nation]) / float(days)
	return {"by_nation": by_nation, "days": days}


func _sum_by_nation(row: Dictionary) -> float:
	var total := 0.0
	for value: Variant in row.values():
		total += float(value)
	return total


## ESCALA §17.12 leva A: serie diaria do bem (global, somando as nacoes) com
## capacidade instalada, realizado (capacidade x utilizacao), oferta de
## mercado e vendido; `realized_over_capacity` e' a razao do dia.
func _goods_diag_daily(good_id: String) -> Array:
	var capacity_series: Array = _goods_diag_capacity.get(good_id, [])
	var output_series: Array = _goods_diag_output.get(good_id, [])
	var supply_series: Array = _goods_diag_supply.get(good_id, [])
	var sold_series: Array = _goods_diag_sold.get(good_id, [])
	var count := mini(_goods_diag_days.size(),
		mini(capacity_series.size(), mini(output_series.size(),
		mini(supply_series.size(), sold_series.size()))))
	var daily: Array = []
	for i in count:
		var capacity := _sum_by_nation(capacity_series[i])
		var output := _sum_by_nation(output_series[i])
		var supply := _sum_by_nation(supply_series[i])
		var sold := _sum_by_nation(sold_series[i])
		daily.append({
			"day": int(_goods_diag_days[i]),
			"capacity_units": capacity,
			"output_units": output,
			"supply_units": supply,
			"sold_units": sold,
			"realized_over_capacity": (output / capacity) if capacity > 0.0 else 0.0,
		})
	return daily


func _goods_diag_report() -> Dictionary:
	var out: Dictionary = {}
	for good_id: String in _goods_diag_ids:
		var series: Array = _goods_diag_prices.get(good_id, [])
		var first := series.slice(0, mini(WINDOW, series.size()))
		var last := series.slice(maxi(0, series.size() - WINDOW), series.size())
		var supply := _avg30_by_nation(_goods_diag_supply.get(good_id, []))
		var sold := _avg30_by_nation(_goods_diag_sold.get(good_id, []))
		var capacity := _avg30_by_nation(_goods_diag_capacity.get(good_id, []))
		var output := _avg30_by_nation(_goods_diag_output.get(good_id, []))
		var nations: Dictionary = {}
		for nation in supply["by_nation"]:
			if float(supply["by_nation"][nation]) > 1e-9:
				nations[nation] = true
		for nation in sold["by_nation"]:
			if float(sold["by_nation"][nation]) > 1e-9:
				nations[nation] = true
		var base := float(_goods_price_base.get(good_id, 0.0))
		var ma30_last := _mean_price(last)
		var capacity_total := _sum_by_nation(capacity["by_nation"])
		var output_total := _sum_by_nation(output["by_nation"])
		out[good_id] = {
			"base_price": base,
			"ma30_first": _mean_price(first),
			"ma30_last": ma30_last,
			"ratio_last_base": ma30_last / base if base > 0.0 else 0.0,
			"producing_nations_30d": nations.size(),
			"supply_avg30_by_nation": supply["by_nation"],
			"sold_avg30_by_nation": sold["by_nation"],
			"capacity_avg30_by_nation": capacity["by_nation"],
			"output_avg30_by_nation": output["by_nation"],
			"realized_over_capacity_avg30": (output_total / capacity_total) \
				if capacity_total > 0.0 else 0.0,
			"daily": _goods_diag_daily(good_id),
		}
	return out


func _print_goods_diag(report: Dictionary) -> void:
	for good_id in report:
		var row: Dictionary = report[good_id]
		var supply_total := 0.0
		for value: Variant in (row["supply_avg30_by_nation"] as Dictionary).values():
			supply_total += float(value)
		var sold_total := 0.0
		for value: Variant in (row["sold_avg30_by_nation"] as Dictionary).values():
			sold_total += float(value)
		print("[c1] G1 %s: base=%.2f MA30_dia0=%.2f MA30_final=%.2f razão=%.4f supply30d=%.4f sold30d=%.4f t/dia em %d países"
			% [String(good_id), float(row["base_price"]),
			float(row["ma30_first"]), float(row["ma30_last"]),
			float(row["ratio_last_base"]), supply_total, sold_total,
			int(row["producing_nations_30d"])])


