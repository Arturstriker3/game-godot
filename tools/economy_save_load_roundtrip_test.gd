extends SceneTree

## Teste de determinismo do save/load do núcleo econômico C++ (revisão Q-008/S5).
##
## Verifica que "salvar no dia N, carregar e rodar até M" produz exatamente o
## mesmo estado que "rodar direto até M". É a guarda da migração do estado para
## `ogs::WorldState` (S5a): se algum campo saiu do save (`to_dict`/
## `from_dict`) ou algum estado transitório do `SimCore` fosse, por engano,
## necessário ao dia seguinte, o caminho "load + continua" divergiria do "direto".
##
## Roda SEM IA (núcleo determinístico): a IA vive em GDScript (EconomicAI) e o
## estado dela NÃO faz parte do save C++ — o determinismo da IA é coberto pelos
## goldens S0 (`real_60_ai`). Aqui o que se isola é o round-trip do núcleo.
##
##   godot --headless --path . --script res://tools/economy_save_load_roundtrip_test.gd \
##     [--days=60] [--save-at=30] [--mode=world|demo] [--people-cohorts=0/1] \
##     [--people-maslow=0/1] [--people-tfr=0/1] [--maslow-elasticity=e2,e3,e4] \
##     [--maslow-income-exponent=g2,g3,g4] [--ports-day0=0/1] [--port-budget=0/1]
##
## ESCALA §17.13/B1/B2 (QA da leva B, §52): o runner passou a aceitar
## `--ports-day0` (seed real, `ports_2026.json`) e `--port-budget` (teto por
## cais, bloco `external`) com o mesmo predicado efetivo do `c1` e do autoload
## — as duas flags so' valem com `day0_realistic` + combo do dia 0. Sem
## override vale o `rework.json` (hoje ambas false), entao o RT default
## continua o pin de antes; `OGS_C1_PORTS_DAY0`/`OGS_C1_PORT_BUDGET` espelham
## as flags por ambiente.
##
## D-MEM-07 (ESCALA §12.7): por padrão (`--phase=both`) o RT roda em DOIS
## processos — `--phase=straight` e `--phase=split` — cada um com UM mundo no
## heap e o save passando por arquivo; os SHA-256 são calculados sobre o
## arquivo (streaming), não sobre uma string gigante comparada em memória. O
## salvar/carregar dentro de um processo continua acessível por
## `--phase=inproc` (caminho antigo, útil em mundo pequeno). `--out-dir`
## (default `%OPENGS_TMP%/r6`, senão `G:/opengs_tmp/r6`) e `--tag` nomeiam os
## arquivos. Nada de temporário vai para o diretório do projeto.
##
## `--people-cohorts=1` (R5a) liga `rework.people.cohorts` e carrega a estrutura
## de OITO faixas antes do mundo: exercita o save v46 (bloco `cohorts`) no
## round-trip real e imprime o tamanho do JSON do save (gate do §4.3-C).
## `--people-maslow=1` (R5b) liga o consumo Maslow (exige coortes, N10) e as
## curvas: sem elas, usa as PROVISÓRIAS DECLARADAS de R5.md §R5b. Os contadores
## acumulados do gate B no status (`status.maslow.cells/checks/max_*`) saem da
## comparação (não são estado salvo); o teste cobra `cells` > 0 e 0 violações.

const GeographyServiceScript := preload("res://core/economy/geography_service.gd")
## B3: dado de região (estados inteiros) — anexa `region` a cada cidade.
const RegionDataScript := preload("res://core/economy/region_data.gd")

const AGRIA_CENTER := Vector2(2532.6, 571.4)
const PORTUS_CENTER := Vector2(2560.4, 543.8)

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
## ESCALA §17.13/B1: seed real de portos (só com `ports_day0` efetivo).
const PORTS_2026_PATH := "res://data/definitions/economy/ports_2026.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
# ESCALA §17 (G2): definicao estatica do G1 (share por nacao x categoria).
# Carga inerte com `day0_goods` OFF; precisa existir nos DOIS mundos do RT
# (o `from_dict` nao a traz do save).
const GOODS_PRODUCTION_PATH := "res://data/definitions/economy/goods_production_2026.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const CURRENCIES_PATH := "res://data/definitions/economy/currencies.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const AGE_STRUCTURE_PATH := "res://data/definitions/population/age_structure_2026.json"
const AGE_STRUCTURE_8_PATH := "res://data/definitions/population/age_structure_8bands_2026.json"
const MORTALITY_BY_AGE_PATH := "res://data/definitions/population/mortality_by_age_2026.json"
const EDUCATION_ATTAINMENT_PATH := "res://data/definitions/population/education_attainment.json"
const URBAN_TRAJECTORY_PATH := "res://data/definitions/population/urban_trajectory_wup.json"
const REWORK_PATH := "res://data/definitions/economy/rework.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"
## R5g: grupo de renda por nacao (D3). So' e' carregado quando o braco
## `--r5g-income-groups=1` pede, para que o round-trip default continue com os
## pins de antes da semente (a semantica de save/load nao muda; a semente muda
## apenas o VALOR inicial de `informal_share` de um mundo novo).
const LABOR_MARKET_PATH := "res://data/definitions/economy/labor_market_2026.json"
## R6b: share_total ICP 2021 por nacao (envelope D1 com `--services-demand=1`).
## A carga e' inerte com a flag OFF, entao nao altera os pins default.
const SERVICE_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/service_consumption_shares.json"
## H5: share_food_hfce ICP 2021 e a ancora de preco (carga inerte no OFF).
const FOOD_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/food_consumption_shares.json"
## ESCALA leva 4 (D-ESC-11/12/17): emprego setorial ILO 2026 e w_s convergido.
## Lidos sempre (carga inerte no OFF); com `day0_realistic` ON a ausencia faz o
## seed recusar em vez de cair no kServiceShare=0,30 / w=0,15.
const SECTOR_EMPLOYMENT_2026_PATH := "res://data/definitions/economy/sector_employment_2026.json"
const SERVICE_WAGE_SEED_PATH := "res://data/definitions/economy/service_wage_seed_2026.json"

var _days := 60
var _save_at := 30
var _mode := "world"
## R5a: braço do save v46 (coortes). Sem a flag, o teste continua o de antes.
var _people_cohorts := false
## R5b: braço do consumo Maslow (exige coortes) e as duas curvas declaradas.
var _people_maslow := false
var _people_tfr := false
## R5d: braco do emprego persistente (exige coortes; save com pending_layoffs).
var _people_employment := false
## R5e: braco da escolaridade real (exige coortes; save com o marcador
## aditivo `education`).
var _people_education := false
var _education_seed := "barro_lee"
var _education_seed_set := false
## R5f: migracao por trajetoria (exige coortes). O D2 e' estatico e entra
## antes do load; o bloco aditivo `migration_trajectory` viaja no save.
var _people_migration := false
# R6a (rework.basket_split): A/B da reparticao corrigida da cesta. Sem
# override vale o rework.json (default ON desde o flip R6a).
var _basket_split_on := false
var _basket_split_set := false
# R6b (rework.services_demand): A/B dos servicos por demanda. Sem override
# vale o rework.json (default FALSE — flip proibido nesta leva).
var _services_demand_on := false
var _services_demand_set := false
# R6c (rework.informality_endogenous): A/B da informalidade endogena. Sem
# override vale o rework.json (default FALSE — flip proibido ate R6d).
var _informality_endogenous_on := false
var _informality_endogenous_set := false
# R6d (rework.underemployment): A/B do subemprego D4. Sem override vale o
# rework.json (default FALSE - flip proibido nesta leva).
var _underemployment_on := false
var _underemployment_set := false
# FB b1 (rework.investment_endogenous): A/B do investimento endogeno em
# SERVICOS. Sem override vale o rework.json (default FALSE; sem flip).
var _investment_endogenous_on := false
var _investment_endogenous_set := false
# FB b2: sub-chave industrial (`--investment-industry=0/1`).
var _investment_industry_on := false
var _investment_industry_set := false
# ESCALA leva 4 (rework.day0_realistic): seed do dia 0 realista. Sem override
# vale o rework.json (default FALSE; sem flip). Exige o combo b+c+d+invest.
var _day0_realistic_on := false
var _day0_realistic_set := false
# D-MEM-03 (rework.service_tail_aggregate): cauda de servicos agregada por
# cidade x setor. So' vale com `day0_realistic` ON; default do rework.json.
var _service_tail_aggregate_on := false
var _service_tail_aggregate_set := false
# H5 (rework.food_price_anchor): ancora da comida pelo preco relativo.
var _food_anchor_on := false
var _food_anchor_factor := 0.69
var _food_anchor_set := false
# ESCALA §13.10/§13.11 (rework.basket_reanchor): re-ancora da cesta
# nao-servico. Sem override vale o rework.json (default FALSE); so' efetiva
# com day0_realistic ON.
var _basket_reanchor_on := false
var _basket_reanchor_set := false
# ESCALA §17 (rework.day0_goods): seed da industria de bens por valor. Sem
# override vale o rework.json (default FALSE); so' efetiva com day0_realistic.
var _day0_goods_on := false
var _day0_goods_set := false
# ESCALA §17.13/B1 (rework.ports_day0): seed dos portos reais. Sem override
# vale o rework.json (default FALSE); exige `day0_realistic` + combo.
var _ports_day0_on := false
var _ports_day0_set := false
# ESCALA §17.13/B2 (rework.external.port_budget): teto de embarques derivado
# dos portos. Sem override vale o rework.json (default FALSE); só é efetiva
# com ports_day0 + day0_realistic ON.
var _port_budget_on := false
var _port_budget_set := false
# D-MEM-07: fase do RT. `both` orquestra `straight`/`split` em dois processos;
# `inproc` mantem o caminho antigo (dois mundos sequenciais no mesmo heap).
var _phase := "both"
var _out_dir := ""
var _tag := "rt"
## R5g: carrega o grupo de renda ANTES do mundo (semente por grupo). Default
## false = pins de save/load inalterados; true = exercita o seed novo.
var _informality_groups := false
var _maslow_elasticity := PackedFloat64Array()
var _maslow_income_exponent := PackedFloat64Array()
# R5b: curvas PROVISÓRIAS DECLARADAS (mesmos números de sim_constants.h e de
# docs/economy/rework/R5.md §R5b). Só valem quando o teste pede Maslow sem
# passar as curvas — a calibração substitui os valores no rework.json.
const MASLOW_ELASTICITY_DECLARED := [0.60, 0.30, 0.15]
const MASLOW_INCOME_EXPONENT_DECLARED := [0.0, 0.5, 1.0]
var _failures: Array[String] = []
## R5a: status final dos dois braços, para publicar o primeiro campo divergente.
## Guarda o JSON (não o dicionário) do save: com o seed dia-0 o dicionário do
## mundo segura vários GB em Variants e o split estourava a memória.
var _straight_status_json := ""
var _split_status_json := ""
var _straight_save_json := ""
var _split_save_json := ""
var _straight_block_bytes := 0
var _straight_block_plants := 0


func _init() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--days="):
			_days = maxi(1, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--save-at="):
			_save_at = clampi(int(arg.split("=", true, 1)[1]), 1, _days - 1)
		elif arg.begins_with("--mode="):
			_mode = String(arg.split("=", true, 1)[1])
		elif arg.begins_with("--people-cohorts"):
			_people_cohorts = not arg.contains("=") \
				or arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-maslow="):
			_people_maslow = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-maslow"):
			_people_maslow = true
		elif arg.begins_with("--people-tfr="):
			_people_tfr = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-tfr"):
			_people_tfr = true
		elif arg.begins_with("--people-employment="):
			_people_employment = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-employment"):
			_people_employment = true
		elif arg.begins_with("--people-education-seed="):
			_education_seed = arg.split("=", true, 1)[1]
			_education_seed_set = true
		elif arg.begins_with("--people-education="):
			_people_education = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-education"):
			_people_education = true
		elif arg.begins_with("--people-migration="):
			_people_migration = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--people-migration"):
			_people_migration = true
		elif arg.begins_with("--r5g-income-groups="):
			_informality_groups = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--r5g-income-groups"):
			_informality_groups = true
		elif arg.begins_with("--basket-split="):
			_basket_split_on = arg.split("=", true, 1)[1] != "0"
			_basket_split_set = true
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
		elif arg.begins_with("--day0-realistic="):
			_day0_realistic_on = arg.split("=", true, 1)[1] != "0"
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
			_food_anchor_on = anchor_value > 0.0
			_food_anchor_factor = 0.69 if anchor_text == "1" \
				else anchor_value
			_food_anchor_set = true
		elif arg.begins_with("--food-price-anchor"):
			_food_anchor_on = true
			_food_anchor_set = true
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
		elif arg.begins_with("--phase="):
			_phase = String(arg.split("=", true, 1)[1])
		elif arg.begins_with("--out-dir="):
			_out_dir = String(arg.split("=", true, 1)[1])
		elif arg.begins_with("--tag="):
			_tag = String(arg.split("=", true, 1)[1])
		elif arg.begins_with("--maslow-elasticity="):
			_maslow_elasticity = _parse_triplet(
				arg.split("=", true, 1)[1])
		elif arg.begins_with("--maslow-income-exponent="):
			_maslow_income_exponent = _parse_triplet(
				arg.split("=", true, 1)[1])
	if OS.get_environment("OGS_C1_PEOPLE_COHORTS") != "":
		_people_cohorts = OS.get_environment("OGS_C1_PEOPLE_COHORTS") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_MASLOW") != "":
		_people_maslow = OS.get_environment("OGS_C1_PEOPLE_MASLOW") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_TFR") != "":
		_people_tfr = OS.get_environment("OGS_C1_PEOPLE_TFR") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_EMPLOYMENT") != "":
		_people_employment = \
			OS.get_environment("OGS_C1_PEOPLE_EMPLOYMENT") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_EDUCATION") != "":
		_people_education = \
			OS.get_environment("OGS_C1_PEOPLE_EDUCATION") != "0"
	if OS.get_environment("OGS_C1_PEOPLE_MIGRATION") != "":
		_people_migration = \
			OS.get_environment("OGS_C1_PEOPLE_MIGRATION") != "0"
	if OS.get_environment("OGS_C1_R5G_INCOME_GROUPS") != "":
		_informality_groups = \
			OS.get_environment("OGS_C1_R5G_INCOME_GROUPS") != "0"
	if OS.get_environment("OGS_C1_BASKET_SPLIT") != "":
		_basket_split_on = OS.get_environment("OGS_C1_BASKET_SPLIT") != "0"
		_basket_split_set = true
	if OS.get_environment("OGS_C1_SERVICES_DEMAND") != "":
		_services_demand_on = \
			OS.get_environment("OGS_C1_SERVICES_DEMAND") != "0"
		_services_demand_set = true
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
	if OS.get_environment("OGS_C1_DAY0_REALISTIC") != "":
		_day0_realistic_on = \
			OS.get_environment("OGS_C1_DAY0_REALISTIC") != "0"
		_day0_realistic_set = true
	if OS.get_environment("OGS_C1_SERVICE_TAIL_AGGREGATE") != "":
		_service_tail_aggregate_on = \
			OS.get_environment("OGS_C1_SERVICE_TAIL_AGGREGATE") != "0"
		_service_tail_aggregate_set = true
	if OS.get_environment("OGS_C1_PORTS_DAY0") != "":
		_ports_day0_on = OS.get_environment("OGS_C1_PORTS_DAY0") != "0"
		_ports_day0_set = true
	if OS.get_environment("OGS_C1_PORT_BUDGET") != "":
		_port_budget_on = OS.get_environment("OGS_C1_PORT_BUDGET") != "0"
		_port_budget_set = true
	if OS.get_environment("OGS_C1_PEOPLE_EDUCATION_SEED") != "":
		_education_seed = String(
			OS.get_environment("OGS_C1_PEOPLE_EDUCATION_SEED"))
		_education_seed_set = true
	# N10: maslow exige coortes; sem curvas explícitas valem as DECLARADAS.
	if _people_maslow:
		_people_cohorts = true
		if _maslow_elasticity.size() != 3:
			_maslow_elasticity = PackedFloat64Array(
				MASLOW_ELASTICITY_DECLARED)
		if _maslow_income_exponent.size() != 3:
			_maslow_income_exponent = PackedFloat64Array(
				MASLOW_INCOME_EXPONENT_DECLARED)
	# R5c (N10): `tfr` tambem exige coortes.
	if _people_tfr:
		_people_cohorts = true
	# R5d (N10): emprego persistente tambem exige coortes.
	if _people_employment:
		_people_cohorts = true
	# R5e (N10): escolaridade tambem exige coortes; ON usa o D1 por default.
	if _people_education:
		_people_cohorts = true
		if not _education_seed_set:
			_education_seed = "barro_lee"
	# R5f (N10): migracao por trajetoria tambem exige coortes.
	if _people_migration:
		_people_cohorts = true
	match _phase:
		"straight":
			_run_phase("straight")
		"split":
			_run_phase("split")
		"inproc":
			_run()
		_:
			_run_two_process()
	if _failures.is_empty():
		quit(0)
	else:
		for failure in _failures:
			print("[roundtrip] FALHA: " + failure)
		quit(1)


func _fail(msg: String) -> void:
	_failures.append(msg)


func _load_json(path: String) -> Variant:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("nao abriu " + path)
		return null
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data


func _load_array(path: String) -> Array:
	var data: Variant = _load_json(path)
	if typeof(data) != TYPE_ARRAY:
		_fail(path + " nao e um array JSON")
		return []
	return data


func _load_dict(path: String) -> Dictionary:
	var data: Variant = _load_json(path)
	if typeof(data) != TYPE_DICTIONARY:
		_fail(path + " nao e um objeto JSON")
		return {}
	return data


func _sha(json_str: String) -> String:
	return json_str.sha256_text()


## R5b: lê uma trinca "a,b,c" das curvas (vazia se a forma for inválida).
func _parse_triplet(text: String) -> PackedFloat64Array:
	var out := PackedFloat64Array()
	var parts := text.split(",", false)
	if parts.size() != 3:
		return out
	for part in parts:
		out.append(float(part.strip_edges()))
	return out


## Carrega as tabelas externas (bens/receitas/necessidades/serviços/moedas/
## emprego) ANTES de inicializar o mundo — mesma ordem do jogo ao vivo. O load
## (`from_dict`) resolve a receita de cada construção por id, então as
## tabelas precisam estar carregadas no destino também.
func _load_chains(sim) -> void:
	sim.set_goods(_load_array(GOODS_PATH))
	sim.set_recipes(_load_array(RECIPES_PATH))
	sim.set_needs(_load_dict(NEEDS_PATH))
	if sim.has_method("set_services"):
		sim.set_services(_load_dict(SERVICES_PATH))
	if sim.has_method("set_currencies"):
		sim.set_currencies(_load_dict(CURRENCIES_PATH))
	# ESCALA §17 (G2): a definicao do G1 nao vai ao save; carrega nos dois
	# mundos do RT. Inerte enquanto `day0_goods` estiver OFF.
	if sim.has_method("set_goods_production"):
		sim.set_goods_production(_load_dict(GOODS_PRODUCTION_PATH))
	if sim.has_method("set_sector_employment"):
		var sector := _load_dict(SECTOR_EMPLOYMENT_PATH)
		if not sector.is_empty():
			sim.set_sector_employment(sector)
	# R5g/R6b: definições estáticas POR NAÇÃO, antes do mundo E antes do
	# `from_dict` (o load não as carrega do save). A informalidade semeia o
	# dia 0; o envelope D1 lê o share ICP TODO dia, então o mundo restaurado
	# precisa do mesmo mapa. Sem a flag R5g, os pins default não mudam.
	if _informality_groups and sim.has_method("set_income_groups"):
		sim.set_income_groups(_load_dict(LABOR_MARKET_PATH))
		var group_info: Dictionary = {}
		if sim.has_method("get_income_groups_info"):
			var raw: Variant = sim.get_income_groups_info()
			if raw is Dictionary:
				group_info = raw
		print("[rt] R5g grupos de renda: %d nacoes" \
			% int(group_info.get("nations", 0)))
	# R6b: share_total ICP 2021 (flag OFF = inerte; ON = lido todo dia).
	if sim.has_method("set_service_consumption_shares"):
		sim.set_service_consumption_shares(
			_load_dict(SERVICE_CONSUMPTION_SHARES_PATH))
		var shares_info: Dictionary = {}
		if sim.has_method("get_service_consumption_shares_info"):
			var raw: Variant = sim.get_service_consumption_shares_info()
			if raw is Dictionary:
				shares_info = raw
		print("[rt] R6b share_total ICP: %d nacoes" \
			% int(shares_info.get("nations", 0)))
	# H5: share_food_hfce ICP 2021 por nacao (carga inerte com a flag OFF). O
	# mesmo mapa precisa estar no mundo restaurado: o `from_dict` nao o traz do
	# save e o mecanismo le no tick. Sem a carga, a guarda H5 cairia na mediana
	# do grupo em silencio.
	if sim.has_method("set_food_consumption_shares"):
		sim.set_food_consumption_shares(
			_load_dict(FOOD_CONSUMPTION_SHARES_PATH))
		var food_info: Dictionary = {}
		if sim.has_method("get_food_consumption_shares_info"):
			var raw_food: Variant = sim.get_food_consumption_shares_info()
			if raw_food is Dictionary:
				food_info = raw_food
		print("[rt] H5 food/HFCE ICP: %d nacoes" \
			% int(food_info.get("nations", 0)))
	# ESCALA leva 4 (D-ESC-12): emprego setorial ILO 2026 + w_s convergido.
	# Carga inerte no OFF; o seed dia-0 usa no mundo direto (nunca no load).
	if sim.has_method("set_sector_employment_2026"):
		sim.set_sector_employment_2026(
			_load_dict(SECTOR_EMPLOYMENT_2026_PATH))
		var sector_info: Dictionary = {}
		if sim.has_method("get_sector_employment_2026_info"):
			var raw_sector: Variant = sim.get_sector_employment_2026_info()
			if raw_sector is Dictionary:
				sector_info = raw_sector
		print("[rt] ESCALA emprego ILO 2026: %d nacoes" \
			% int(sector_info.get("nations", 0)))
	if sim.has_method("set_service_wage_seed"):
		sim.set_service_wage_seed(_load_dict(SERVICE_WAGE_SEED_PATH))
		var wage_info: Dictionary = {}
		if sim.has_method("get_service_wage_seed_info"):
			var raw_wage: Variant = sim.get_service_wage_seed_info()
			if raw_wage is Dictionary:
				wage_info = raw_wage
		print("[rt] ESCALA w_s medido: %d nacoes" \
			% int(wage_info.get("nations", 0)))
	# B1: estrutura etária por nação (definição estática), antes de criar o
	# mundo — e antes do `from_dict`, que semeia as coortes na migração.
	if sim.has_method("set_age_structure"):
		var age_structure := _load_dict(AGE_STRUCTURE_PATH)
		if not age_structure.is_empty():
			sim.set_age_structure(age_structure)
	# R5a/R5b: estrutura de 8 faixas + flags `people` (save v46), antes do
	# mundo e antes do `from_dict` (que deriva as células do v45 no load).
	if _people_cohorts and sim.has_method("set_age_structure8"):
		var age8 := _load_dict(AGE_STRUCTURE_8_PATH)
		if not age8.is_empty():
			sim.set_age_structure8(age8)
		if _people_tfr and sim.has_method("set_mortality_by_age8"):
			var mortality := _load_dict(MORTALITY_BY_AGE_PATH)
			if not mortality.is_empty():
				sim.set_mortality_by_age8(mortality)
		# R5e: escolaridade por faixa (D1), definicao estatica antes do load.
		if _people_education and sim.has_method("set_education_attainment"):
			var education := _load_dict(EDUCATION_ATTAINMENT_PATH)
			if not education.is_empty():
				sim.set_education_attainment(education)
				var info: Variant = {}
				if sim.has_method("get_education_attainment_info"):
					info = sim.get_education_attainment_info()
				print("[rt] R5e D1 escolaridade: %d nacoes (status=%s)" % [
					int((info as Dictionary).get("nations", 0)),
					String((info as Dictionary).get("status", "missing"))])
		# R5f: trajetoria de urbanizacao (D2), definicao estatica antes do load.
		if _people_migration and sim.has_method("set_urban_trajectory"):
			var trajectory := _load_dict(URBAN_TRAJECTORY_PATH)
			if not trajectory.is_empty():
				sim.set_urban_trajectory(trajectory)
				var info: Variant = {}
				if sim.has_method("get_urban_trajectory_info"):
					info = sim.get_urban_trajectory_info()
				print("[rt] R5f D2 urbanizacao: %d nacoes (status=%s)" % [
					int((info as Dictionary).get("nations", 0)),
					String((info as Dictionary).get("status", "missing"))])
		# Só o bloco `people`: o teste isola o núcleo (bancos/externo/preços
		# ficam no default compilado, como no braço sem coortes).
		var people := {"cohorts": true}
		if _people_maslow:
			people["maslow"] = true
			people["maslow_elasticity"] = [
				_maslow_elasticity[0], _maslow_elasticity[1],
				_maslow_elasticity[2]]
			people["maslow_income_exponent"] = [
				_maslow_income_exponent[0], _maslow_income_exponent[1],
				_maslow_income_exponent[2]]
		if _people_tfr:
			people["tfr"] = true
		if _people_employment:
			people["employment"] = true
		if _people_education:
			people["education"] = true
			people["education_seed"] = _education_seed
		if _people_migration:
			people["migration"] = true
		var params := {"people": people}
		# R6a: sem override vale o rework.json (default ON desde o flip do
		# R6a); o `--basket-split=0` explicito reproduz o caminho legado bit
		# a bit (o pin OFF do R5g).
		params["basket_split"] = bool(
			_load_dict(REWORK_PATH).get("basket_split", false))
		if _basket_split_set:
			params["basket_split"] = _basket_split_on
		# R6b (rework.services_demand): sem override vale o rework.json
		# (default FALSE — flip proibido).
		params["services_demand"] = bool(
			_load_dict(REWORK_PATH).get("services_demand", false))
		if _services_demand_set:
			params["services_demand"] = _services_demand_on
		# R6c (rework.informality_endogenous): default do JSON (false).
		params["informality_endogenous"] = bool(
			_load_dict(REWORK_PATH).get("informality_endogenous", false))
		if _informality_endogenous_set:
			params["informality_endogenous"] = _informality_endogenous_on
		# R6d (rework.underemployment): default do JSON (false).
		params["underemployment"] = bool(
			_load_dict(REWORK_PATH).get("underemployment", false))
		if _underemployment_set:
			params["underemployment"] = _underemployment_on
		# FB b1: investimento endogeno em SERVICOS (default false).
		params["investment_endogenous"] = bool(
			_load_dict(REWORK_PATH).get("investment_endogenous", false))
		if _investment_endogenous_set:
			params["investment_endogenous"] = _investment_endogenous_on
		params["investment_endogenous_industry"] = bool(
			_load_dict(REWORK_PATH).get(
				"investment_endogenous_industry", false))
		if _investment_industry_set:
			params["investment_endogenous_industry"] = \
				_investment_industry_on
		# ESCALA leva 4 (rework.day0_realistic): default do JSON (false).
		params["day0_realistic"] = bool(
			_load_dict(REWORK_PATH).get("day0_realistic", false))
		if _day0_realistic_set:
			params["day0_realistic"] = _day0_realistic_on
		# D-MEM-03: cauda agregada (so' efetiva com day0_realistic ON).
		params["service_tail_aggregate"] = bool(
			_load_dict(REWORK_PATH).get("service_tail_aggregate", false))
		if _service_tail_aggregate_set:
			params["service_tail_aggregate"] = _service_tail_aggregate_on
		# H5: re-ancora da comida pelo preco relativo (so' vale com
		# day0_realistic ON; k_min fica 0,5 pela decisao em aberto do §13).
		params["food_price_anchor"] = _food_anchor_param()
		# ESCALA §13.10/§13.11: re-ancora da cesta nao-servico.
		params["basket_reanchor"] = bool(
			_load_dict(REWORK_PATH).get("basket_reanchor", false))
		if _basket_reanchor_set:
			params["basket_reanchor"] = _basket_reanchor_on
		# ESCALA §17 (G2): seed da industria de bens por valor.
		params["day0_goods"] = bool(
			_load_dict(REWORK_PATH).get("day0_goods", false))
		if _day0_goods_set:
			params["day0_goods"] = _day0_goods_on
		# ESCALA §17.13/B1: seed dos portos reais (config de mundo novo;
		# o nucleo sanitiza: exige day0_realistic + combo validos).
		params["ports_day0"] = bool(
			_load_dict(REWORK_PATH).get("ports_day0", false))
		if _ports_day0_set:
			params["ports_day0"] = _ports_day0_on
		# ESCALA §17.13/B2: teto por cais (bloco `external`). Como no c1, o
		# bloco so' e' sobrescrito quando a flag e' pedida; sem override o
		# loader compilado ja' aplica o default do rework.json.
		if _port_budget_set:
			var ext: Dictionary = _load_dict(REWORK_PATH).get(
				"external", {})
			ext = ext.duplicate(true)
			ext["port_budget"] = _port_budget_on
			params["external"] = ext
		sim.set_rework_params(params)
		# R5c (fix do QA): com TFR ON o D6 precisa estar carregado; vazio =
		# split de mortes na duplicacao silenciosa.
		if _people_tfr and sim.has_method("get_mortality_by_age8_info"):
			var info: Variant = sim.get_mortality_by_age8_info()
			var loaded := 0
			if info is Dictionary:
				loaded = int((info as Dictionary).get("nations", 0))
			print("[rt] R5c D6 mortalidade: %d nacoes" % loaded)
			if loaded == 0:
				push_error("R5c: D6 vazio no round-trip com TFR ON")
	else:
		# R6b: sem coortes o bloco `people` fica OFF; a flag de servicos por
		# demanda e' ortogonal e ainda pode ser ligada no laboratorio.
		var services_on := bool(
			_load_dict(REWORK_PATH).get("services_demand", false))
		if _services_demand_set:
			services_on = _services_demand_on
		var informality_on := bool(
			_load_dict(REWORK_PATH).get("informality_endogenous", false))
		if _informality_endogenous_set:
			informality_on = _informality_endogenous_on
		var investment_on := bool(
			_load_dict(REWORK_PATH).get("investment_endogenous", false))
		if _investment_endogenous_set:
			investment_on = _investment_endogenous_on
		var industry_on := bool(
			_load_dict(REWORK_PATH).get(
				"investment_endogenous_industry", false))
		if _investment_industry_set:
			industry_on = _investment_industry_on
		var day0_on := bool(
			_load_dict(REWORK_PATH).get("day0_realistic", false))
		if _day0_realistic_set:
			day0_on = _day0_realistic_on
		var tail_on := bool(
			_load_dict(REWORK_PATH).get("service_tail_aggregate", false))
		if _service_tail_aggregate_set:
			tail_on = _service_tail_aggregate_on
		var food_anchor := _food_anchor_param()
		var basket_reanchor_on := bool(
			_load_dict(REWORK_PATH).get("basket_reanchor", false))
		if _basket_reanchor_set:
			basket_reanchor_on = _basket_reanchor_on
		var day0_goods_on := bool(
			_load_dict(REWORK_PATH).get("day0_goods", false))
		if _day0_goods_set:
			day0_goods_on = _day0_goods_on
		# ESCALA §17.13/B1/B2: portos reais e teto por cais (ortogonais ao
		# bloco `people`; o nucleo so' os efetiva com day0_realistic valido).
		var ports_on := bool(
			_load_dict(REWORK_PATH).get("ports_day0", false))
		if _ports_day0_set:
			ports_on = _ports_day0_on
		var external_on: Dictionary = {}
		if _port_budget_set:
			external_on = _load_dict(REWORK_PATH).get("external", {})
			external_on = external_on.duplicate(true)
			external_on["port_budget"] = _port_budget_on
		if services_on or informality_on or investment_on or industry_on \
				or day0_on or tail_on or basket_reanchor_on \
				or day0_goods_on or ports_on or not external_on.is_empty() \
				or bool(food_anchor.get("enabled", false)):
			sim.set_rework_params({
				"services_demand": services_on,
				"informality_endogenous": informality_on,
				"investment_endogenous": investment_on,
				"investment_endogenous_industry": industry_on,
				"day0_realistic": day0_on,
				"service_tail_aggregate": tail_on,
				"food_price_anchor": food_anchor,
				"basket_reanchor": basket_reanchor_on,
				"day0_goods": day0_goods_on,
				"ports_day0": ports_on,
				"external": external_on,
			})


## H5: bloco `food_price_anchor` efetivo (override > rework.json). Sem override
## vale o JSON (default FALSE); `--food-price-anchor=1` liga com o fator
## recomendado (0,69) e `=F` com F. `k_min` FICA 0,5 — a decisao do alvo e'
## do orquestrador, nao deste harness.
func _food_anchor_param() -> Dictionary:
	var block: Dictionary = {}
	var raw: Variant = _load_dict(REWORK_PATH).get("food_price_anchor", {})
	if raw is Dictionary:
		block = (raw as Dictionary).duplicate(true)
	if _food_anchor_set:
		block["enabled"] = _food_anchor_on
		if _food_anchor_on:
			block["factor"] = _food_anchor_factor
			block["k_min"] = 0.5
	return block


## ESCALA leva 4: `day0_realistic` efetivo (override > rework.json).
func _day0_enabled() -> bool:
	if _day0_realistic_set:
		return _day0_realistic_on
	return bool(_load_dict(REWORK_PATH).get("day0_realistic", false))


## ESCALA §17.13/B1: espelha o predicado do autoload (`economy.gd`) e do `c1`
## para escolher o arquivo de portos. A flag efetiva exige `ports_day0` +
## `day0_realistic` + o combo (services_demand + informality_endogenous +
## investment_endogenous). Sem override vale o `rework.json` (default false).
func _effective_ports_day0() -> bool:
	var raw := _ports_day0_on
	var day0 := _day0_realistic_on
	var services := _services_demand_on
	var informality := _informality_endogenous_on
	var investment := _investment_endogenous_on
	if not _ports_day0_set or not _day0_realistic_set \
			or not _services_demand_set or not _informality_endogenous_set \
			or not _investment_endogenous_set:
		var defaults := _load_dict(REWORK_PATH)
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
## fallback sintético declarado se o arquivo real faltar (mesmo contrato do
## `c1`; OFF lê exatamente `ports.json` byte a byte).
func _load_ports_seed() -> Array:
	var path := PORTS_2026_PATH if _effective_ports_day0() else PORTS_PATH
	var data: Variant = _load_json(path)
	var ports: Array = []
	if data is Dictionary:
		var block: Variant = (data as Dictionary).get("ports", [])
		if block is Array:
			ports = block
	elif data is Array:
		ports = data
	if ports.is_empty() and path != PORTS_PATH:
		push_error("[rt] ports_day0 ON mas %s ausente/invalido; usando o seed sintetico (declarado)" % path)
		ports = _load_array(PORTS_PATH)
	return ports


## §19 (W0): carrega o estado urbano DEPOIS do mundo (casamento por id de
## cidade). Sem os arquivos, as cidades ficam sem dado urbano — o save/load
## continua coberto, com os vetores vazios.
func _load_urban(sim) -> void:
	if not sim.has_method("set_urban"):
		return
	sim.set_urban(
		_load_dict(URBAN_LAND_PATH),
		_load_dict(HOUSING_CITY_PATH),
		_load_dict(HOUSING_PATH),
		_load_dict(MUNICIPAL_FINANCE_PATH))


## Cria o mundo real (cities/ports/buildings.json) sem IA, ou o cenário demo
## AGRIA/PORTUS (initialize_scenario + geografia). Devolve o `EconomySim` pronto.
func _make_world() -> Object:
	var sim = EconomySim.new()
	# Determinismo: o RT isola o NUCLEO. Os gates c1 e a sonda rodam com
	# `set_sim_threads(1)`; aqui o mesmo, para que a unica variavel seja o
	# save/load (nenhuma sensibilidade a ordem de reducao entre os mundos).
	if sim.has_method("set_sim_threads"):
		sim.set_sim_threads(1)
	_load_chains(sim)
	if _mode == "demo":
		sim.initialize_scenario()
		var geo = GeographyServiceScript.new()
		geo.apply_to_sim(sim, [
			{"id": "AGRIA", "center": AGRIA_CENTER},
			{"id": "PORTUS", "center": PORTUS_CENTER},
		])
		_load_urban(sim)
		return sim
	var cities := _load_array(CITIES_PATH)
	var ports := _load_ports_seed()
	var buildings := _load_array(BUILDINGS_PATH)
	if cities.is_empty() or buildings.is_empty():
		_fail("cenario vazio (cidades=%d, construcoes=%d)" % [
			cities.size(), buildings.size()])
		return sim
	# B3: região (estados inteiros) viaja no save pelo bloco `region`.
	RegionDataScript.attach(cities)
	# R5g/R6b já carregaram as definições estáticas no `_load_chains`, comum ao
	# mundo direto e ao restaurado (o `from_dict` não as traz do save).
	sim.initialize_world(cities, ports, buildings)
	_load_urban(sim)
	# ESCALA §17.13/B1/B2 (QA §52): evidência das flags EFETIVAS — o núcleo
	# sanitiza `port_budget` sem `ports_day0` + `day0_realistic` válidos.
	if sim.has_method("get_rework_params"):
		var raw_ports: Variant = sim.get_rework_params()
		if raw_ports is Dictionary:
			var ports_state: Dictionary = raw_ports
			var ext_cfg: Dictionary = {}
			var ext_raw: Variant = ports_state.get("external", {})
			if ext_raw is Dictionary:
				ext_cfg = ext_raw
			print("[rt] ESCALA portos: ports_day0=%s port_budget=%s (seed=%d)" % [
				"1" if bool(ports_state.get("ports_day0", false)) else "0",
				"1" if bool(ext_cfg.get("port_budget", false)) else "0",
				ports.size()])
	# ESCALA leva 4 (D-ESC-17): seed do dia 0 realista so' no mundo direto,
	# depois das definicoes e do urbano, antes do primeiro tick. O load nunca
	# chama este metodo; o save carrega `day0_seeded=true` e nao re-semeia.
	if _day0_enabled() and sim.has_method("apply_day0_realistic"):
		sim.apply_day0_realistic()
		var rework_state: Dictionary = {}
		if sim.has_method("get_rework_params"):
			var raw_params: Variant = sim.get_rework_params()
			if raw_params is Dictionary:
				rework_state = raw_params
		var effective := bool(rework_state.get("day0_realistic", false))
		print("[rt] ESCALA day0_realistic=1 efetivo=%s" % [
			"sim" if effective else "nao"])
		# H5: o fator EFETIVO (a solvencia da fazenda pode subir `applied`
		# acima do `factor` configurado). Evidencia para a sonda/gates.
		if sim.has_method("get_food_price_anchor_info"):
			var raw_anchor: Variant = sim.get_food_price_anchor_info()
			if raw_anchor is Dictionary:
				var anchor: Dictionary = raw_anchor
				print(("[rt] H5 ancora enabled=%s factor=%.4f applied=%.4f " +
					"solvency=%.4f bound=%s nation=%s") % [
						"1" if bool(anchor.get("enabled", false)) else "0",
						float(anchor.get("factor", 1.0)),
						float(anchor.get("applied", 1.0)),
						float(anchor.get("solvency", 0.0)),
						"1" if bool(anchor.get(
							"solvency_bound", false)) else "0",
						String(anchor.get("binding_nation", ""))])
	return sim


## Tica um dia pelo caminho do JOGO (`tick_and_publish` + `get_status`): o
## retrato semanal de trabalho das nações continua valendo após o load. O
## `tick_day()` dos goldens desliga a semeadura semanal e, num cache frio
## (pós-load), publicaria o dia corrente — divergência de STATUS, não de mundo.
func _tick(sim) -> Dictionary:
	sim.tick_and_publish()
	return sim.get_status()


## R5b: o bloco `maslow` do status são CONTADORES acumulados de diagnóstico
## (`cells`, `checks`, `max_*_error`), não estado do mundo — o save não os
## carrega e, depois do load, eles recomeçam do zero. Comparar o bloco faria o
## braço direto (60 d de contagem) divergir do split (30 d + 30 d) mesmo com o
## mundo idêntico. O estado Maslow de verdade (`maslow_spend`/`maslow_level`)
## continua comparado dentro das fichas de cidade/região; aqui o bloco sai da
## comparação e é SUBSTITUÍDO por uma checagem explícita: com Maslow ligado o
## gate B precisa ter rodado (`cells` > 0) e 0 violações (os limiares são os do
## próprio gate: identidade/orçamento <= 1e-6, partida dobrada <= 1e-9).
func _status_for_compare(status: Dictionary) -> Dictionary:
	var out: Dictionary = status.duplicate(true)
	var diag: Variant = out.get("maslow", {})
	if diag is Dictionary and not (diag as Dictionary).is_empty():
		if int((diag as Dictionary).get("cells", 0)) <= 0:
			_fail("maslow: gate B nao rodou (status.maslow.cells = 0)")
		var violations := int((diag as Dictionary).get("violations", 0))
		if violations != 0:
			_fail("maslow: gate B com %d violacoes" % violations)
	out.erase("maslow")
	return out


## Tica `days` dias e devolve {save_sha256, status_sha256} do estado final.
func _run_straight(days: int) -> Dictionary:
	var sim := _make_world()
	for day in days:
		var status: Dictionary = _tick(sim)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("direto: dia %d: invariante violado: %s" % [day + 1, String(violations[0])])
			break
	var save_dict: Dictionary = sim.to_dict()
	_straight_save_json = JSON.stringify(save_dict, "", true, true)
	if save_dict.has("investment_industry"):
		var block: Variant = save_dict["investment_industry"]
		_straight_block_bytes = JSON.stringify(block, "", true, true).length()
		if block is Dictionary:
			var plants: Dictionary = (block as Dictionary).get("plants", {})
			_straight_block_plants = plants.size()
	save_dict = {}
	_straight_status_json = JSON.stringify(
		_status_for_compare(sim.get_status()), "", true, true)
	return _hashes_from(_straight_save_json, _straight_status_json)


## Tica `save_at` dias, salva, carrega num EconomySim novo e tica o restante.
## Devolve {save_sha256, status_sha256} do estado final.
func _run_split(save_at: int, days: int) -> Dictionary:
	var sim := _make_world()
	for day in save_at:
		var status: Dictionary = _tick(sim)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("split: dia %d: invariante violado antes do save: %s" % [
				day + 1, String(violations[0])])
			break
	var snapshot: Dictionary = sim.to_dict()
	# Diagnóstico: serializa o snapshot ANTES do load (o load não pode mutar o
	# documento) e compara com o que o mundo carregado devolve.
	var snapshot_json := JSON.stringify(snapshot, "", true, true)
	# Libera o mundo direto antes de criar o restaurado (pico de memória do
	# split com o seed dia-0); o snapshot em Variant basta para o load.
	sim = null

	var restored = EconomySim.new()
	_load_chains(restored)
	restored.from_dict(snapshot)
	snapshot = {}
	var reloaded_json := JSON.stringify(restored.to_dict(), "", true, true)
	if snapshot_json == reloaded_json:
		print("[roundtrip] load diff: nenhum")
	else:
		var before: Variant = JSON.parse_string(snapshot_json)
		var after: Variant = JSON.parse_string(reloaded_json)
		var load_diff := _first_diff(before, after, "load")
		print("[roundtrip] load diff: " + load_diff)
		var re := RegEx.new()
		re.compile("cities\\[(\\d+)\\]")
		var match := re.search(load_diff)
		if match != null:
			var index := int(match.get_string(1))
			var city_before: Dictionary = before["cities"][index]
			var city_after: Dictionary = after["cities"][index]
			print("[roundtrip] city %s: strata antes=%s depois=%s" % [
				String(city_before.get("id", "?")),
				str(city_before["pop"].get("strata", {})),
				str(city_after["pop"].get("strata", {}))])

	for day in range(save_at, days):
		var status: Dictionary = _tick(restored)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("split: dia %d: invariante violado após carregar: %s" % [
				day + 1, String(violations[0])])
			break
	_split_save_json = JSON.stringify(restored.to_dict(), "", true, true)
	_split_status_json = JSON.stringify(
		_status_for_compare(restored.get_status()), "", true, true)
	return _hashes_from(_split_save_json, _split_status_json)


## Primeiro campo divergente entre dois status (mesma árvore de dicionários).
func _first_diff(left: Variant, right: Variant, path: String) -> String:
	if typeof(left) != typeof(right):
		return "%s: tipo %d != %d" % [path, typeof(left), typeof(right)]
	if left is Dictionary:
		for key: Variant in left.keys():
			if not right.has(key):
				return "%s.%s: ausente no split" % [path, String(key)]
			var diff := _first_diff(left[key], right[key], path + "." + String(key))
			if not diff.is_empty():
				return diff
		for key: Variant in right.keys():
			if not left.has(key):
				return "%s.%s: ausente no direto" % [path, String(key)]
		return ""
	if left is Array:
		if left.size() != right.size():
			return "%s: tamanho %d != %d" % [path, left.size(), right.size()]
		for index in left.size():
			var diff := _first_diff(left[index], right[index],
				path + "[%d]" % index)
			if not diff.is_empty():
				return diff
		return ""
	if left != right:
		return "%s: %s != %s" % [path, str(left), str(right)]
	return ""


## Hash a partir dos JSONs já serializados (mesma forma ordenada/precisão
## total do gate de tamanho, R5_plano.md §4.3-C).
func _hashes_from(save_json: String, status_json: String) -> Dictionary:
	return {
		"save_sha256": _sha(save_json),
		"save_bytes": save_json.length(),
		"status_sha256": _sha(status_json),
	}


# --- D-MEM-07: RT em dois processos, save por arquivo, SHA-256 streaming ---
#
# O caminho `both` NAO segura dois mundos/saves no heap: cada fase roda num
# processo proprio, grava o JSON do save num arquivo em `G:/opengs_tmp/r6` e o
# digest e' o SHA-256 do ARQUIVO. O texto gravado e' o mesmo
# `JSON.stringify(to_dict(), "", true, true)` de antes, entao os pins OFF
# (`21574544...`/`634fabfe...`) continuam valendo.

## Diretorio dos temporarios: nunca o diretorio do projeto.
func _resolve_out_dir() -> String:
	var dir := _out_dir
	if dir.is_empty():
		dir = OS.get_environment("OPENGS_TMP")
		if dir.is_empty():
			dir = "G:/opengs_tmp"
		dir = dir.path_join("r6")
	DirAccess.make_dir_recursive_absolute(dir)
	return dir


func _phase_paths(phase: String) -> Dictionary:
	var dir := _resolve_out_dir()
	return {
		"save": dir.path_join("%s_%s_save.json" % [_tag, phase]),
		"status": dir.path_join("%s_%s_status.json" % [_tag, phase]),
		"result": dir.path_join("%s_%s_result.json" % [_tag, phase]),
	}


func _write_text(path: String, text: String) -> bool:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		_fail("nao abriu para escrita: " + path)
		return false
	file.store_string(text)
	file.close()
	return true


func _read_text(path: String) -> String:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("nao abriu para leitura: " + path)
		return ""
	var text := file.get_as_text()
	file.close()
	return text


func _write_buffer(path: String, bytes: PackedByteArray) -> bool:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		_fail("nao abriu para escrita: " + path)
		return false
	file.store_buffer(bytes)
	file.close()
	return true


## SHA-256 do ARQUIVO (leitura em fluxo pelo engine), nao de uma string
## comparada em memoria. O arquivo e' UTF-8 cru, sem BOM e sem newline extra.
func _file_sha(path: String) -> String:
	if not FileAccess.file_exists(path):
		_fail("arquivo ausente para hash: " + path)
		return ""
	return FileAccess.get_sha256(path)


func _write_result(path: String, data: Dictionary) -> void:
	_write_text(path, JSON.stringify(data, "", true, true))


## Executa uma fase (`straight`/`split`) e grava save + status + resultado.
func _run_phase(phase_name: String) -> void:
	var paths := _phase_paths(phase_name)
	var result: Dictionary
	if phase_name == "straight":
		result = _run_straight_to_file(_days, paths["save"], paths["status"])
	else:
		result = _run_split_to_file(_save_at, _days, paths["save"],
			paths["status"])
	result["phase"] = phase_name
	result["failures"] = _failures.duplicate()
	_write_result(paths["result"], result)
	_print_phase_result(phase_name, result)


## Igual ao `_run_straight`, mas grava o save/status em arquivo e devolve o
## SHA-256 do arquivo. O mundo e' liberado no fim do processo.
func _run_straight_to_file(days: int, save_path: String,
		status_path: String) -> Dictionary:
	var sim := _make_world()
	for day in days:
		var status: Dictionary = _tick(sim)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("direto: dia %d: invariante violado: %s" % [
				day + 1, String(violations[0])])
			break
	var save_dict: Dictionary = sim.to_dict()
	var save_text := JSON.stringify(save_dict, "", true, true)
	var result := {
		"save_sha256": "",
		"save_bytes": save_text.length(),
		"status_sha256": "",
		"save_file": save_path,
		"status_file": status_path,
		"investment_industry_bytes": 0,
		"investment_industry_plants": 0,
	}
	if save_dict.has("investment_industry"):
		var block: Variant = save_dict["investment_industry"]
		result["investment_industry_bytes"] = JSON.stringify(
			block, "", true, true).length()
		if block is Dictionary:
			var plants: Dictionary = (block as Dictionary).get("plants", {})
			result["investment_industry_plants"] = plants.size()
	if _write_text(save_path, save_text):
		result["save_sha256"] = _file_sha(save_path)
	save_text = ""
	save_dict = {}
	var status_json := JSON.stringify(
		_status_for_compare(sim.get_status()), "", true, true)
	if _write_text(status_path, status_json):
		result["status_sha256"] = _file_sha(status_path)
	return result


## Igual ao `_run_split`, mas o snapshot vai para ARQUIVO antes de liberar o
## primeiro mundo; o processo termina com um unico `EconomySim` vivo.
func _run_split_to_file(save_at: int, days: int, save_path: String,
		status_path: String) -> Dictionary:
	var interim_path := save_path + ".day%d" % save_at
	var sim := _make_world()
	for day in save_at:
		var status: Dictionary = _tick(sim)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("split: dia %d: invariante violado antes do save: %s" % [
				day + 1, String(violations[0])])
			break
	var snapshot: Dictionary = sim.to_dict()
	var snapshot_text := JSON.stringify(snapshot, "", true, true)
	_write_text(interim_path, snapshot_text)
	var interim_sha := _file_sha(interim_path)
	snapshot_text = ""
	# O transporte do estado e' BINARIO (`var_to_bytes`): o parser JSON do
	# Godot perde 1 ulp em alguns doubles (`pop.savings` medido) e o
	# `from_snapshot_file` nao restaura o `nation_labor` do v47. O binario
	# preserva os doubles bit a bit e o `from_dict` roda o pos-load completo.
	var transport_path := save_path + ".day%d.bin" % save_at
	var transport := var_to_bytes(snapshot)
	snapshot = {}
	_write_buffer(transport_path, transport)
	transport = PackedByteArray()
	# Libera o mundo direto ANTES de criar o restaurado: o arquivo e' o unico
	# transporte do estado (nunca dois mundos no heap).
	sim = null

	var raw := FileAccess.get_file_as_bytes(transport_path)
	var document: Variant = bytes_to_var(raw)
	raw = PackedByteArray()
	if typeof(document) != TYPE_DICTIONARY:
		_fail("split: transporte do dia %d ilegivel (%s)" % [
			save_at, transport_path])
		return {}
	var restored = EconomySim.new()
	_load_chains(restored)
	restored.from_dict(document as Dictionary)
	document = {}
	# Diagnostico de load: re-serializa e compara o DIGEST (nao guarda as duas
	# copias). Se diferir, le o arquivo de novo so' para apontar o campo.
	var load_diff := ""
	var reloaded_text := JSON.stringify(restored.to_dict(), "", true, true)
	if reloaded_text.sha256_text() == interim_sha:
		print("[roundtrip] load diff: nenhum")
	else:
		var before: Variant = JSON.parse_string(_read_text(interim_path))
		var after: Variant = JSON.parse_string(reloaded_text)
		load_diff = _first_diff(before, after, "load")
		print("[roundtrip] load diff: " + load_diff)
	reloaded_text = ""

	for day in range(save_at, days):
		var status: Dictionary = _tick(restored)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("split: dia %d: invariante violado apos carregar: %s" % [
				day + 1, String(violations[0])])
			break
	var final_dict: Dictionary = restored.to_dict()
	var final_text := JSON.stringify(final_dict, "", true, true)
	var result := {
		"save_sha256": "",
		"save_bytes": final_text.length(),
		"status_sha256": "",
		"save_file": save_path,
		"status_file": status_path,
		"load_diff": load_diff,
	}
	if _write_text(save_path, final_text):
		result["save_sha256"] = _file_sha(save_path)
	final_text = ""
	final_dict = {}
	var status_json := JSON.stringify(
		_status_for_compare(restored.get_status()), "", true, true)
	if _write_text(status_path, status_json):
		result["status_sha256"] = _file_sha(status_path)
	return result


func _print_phase_result(phase: String, result: Dictionary) -> void:
	var mb := float(result.get("save_bytes", 0)) / 1048576.0
	print("[roundtrip] %s save=%s (%.2f MB) status=%s" % [
		phase, String(result.get("save_sha256", "?")), mb,
		String(result.get("status_sha256", "?"))])


## Orquestrador: roda `straight` e `split` em processos separados e compara
## os SHA-256 dos arquivos. Nunca ha' dois mundos (nem dois saves-Dictionary)
## no mesmo heap.
func _run_two_process() -> void:
	var dir := _resolve_out_dir()
	var base_args: Array[String] = []
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--phase=") or arg.begins_with("--out-dir=") \
				or arg.begins_with("--tag="):
			continue
		base_args.append(String(arg))
	var straight := _spawn_phase("straight", base_args, dir)
	var split := _spawn_phase("split", base_args, dir)
	if straight.is_empty() or split.is_empty():
		return
	var straight_mb := float(straight.get("save_bytes", 0)) / 1048576.0
	var split_mb := float(split.get("save_bytes", 0)) / 1048576.0
	print("[roundtrip] direto %dd     save=%s (%.2f MB) status=%s" % [
		_days, straight.get("save_sha256", "?"), straight_mb,
		straight.get("status_sha256", "?")])
	print("[roundtrip] split %d+%dd  save=%s (%.2f MB) status=%s" % [
		_save_at, _days - _save_at, split.get("save_sha256", "?"), split_mb,
		split.get("status_sha256", "?")])
	print("[roundtrip] bloco investment_industry: %d bytes, %d plantas" % [
		int(straight.get("investment_industry_bytes", 0)),
		int(straight.get("investment_industry_plants", 0))])
	if String(straight.get("save_sha256", "")) \
			!= String(split.get("save_sha256", "")):
		var left: Variant = JSON.parse_string(
			_read_text(String(straight.get("save_file", ""))))
		var right: Variant = JSON.parse_string(
			_read_text(String(split.get("save_file", ""))))
		var save_diff := _first_diff(left, right, "save")
		if not save_diff.is_empty():
			print("[roundtrip] primeiro diff no save: " + save_diff)
	if String(straight.get("status_sha256", "")) \
			!= String(split.get("status_sha256", "")):
		var left_status: Variant = JSON.parse_string(
			_read_text(String(straight.get("status_file", ""))))
		var right_status: Variant = JSON.parse_string(
			_read_text(String(split.get("status_file", ""))))
		var diff := _first_diff(left_status, right_status, "status")
		if not diff.is_empty():
			print("[roundtrip] primeiro diff: " + diff)
	if _failures.is_empty():
		if String(straight.get("save_sha256", "")) \
				!= String(split.get("save_sha256", "")):
			_fail("save: direto != split (load no dia %d nao reproduz o estado direto)" % _save_at)
		if String(straight.get("status_sha256", "")) \
				!= String(split.get("status_sha256", "")):
			_fail("status: direto != split (load no dia %d nao reproduz o estado direto)" % _save_at)
		if int(straight.get("save_bytes", 0)) \
				!= int(split.get("save_bytes", 0)):
			_fail("save: tamanho direto != split (%.2f MB vs %.2f MB)" % [
				straight_mb, split_mb])
	if _failures.is_empty():
		print("[roundtrip] OK: save no dia %d + continuar ate %d == rodar %d dias direto (0 diffs)." % [
			_save_at, _days, _days])


func _spawn_phase(phase: String, base_args: Array[String],
		dir: String) -> Dictionary:
	var exe := OS.get_executable_path()
	var project := ProjectSettings.globalize_path("res://")
	var args: Array[String] = [
		"--headless", "--path", project,
		"--script", "res://tools/economy_save_load_roundtrip_test.gd", "--",
	]
	args.append_array(base_args)
	args.append("--phase=" + phase)
	args.append("--out-dir=" + dir)
	args.append("--tag=" + _tag)
	var output: Array = []
	print("[roundtrip] processo %s" % phase)
	var code := OS.execute(exe, args, output, true)
	if not output.is_empty():
		print("\n".join(PackedStringArray(output)))
	if code != 0:
		_fail("processo %s saiu com codigo %d" % [phase, code])
	var result_path := dir.path_join("%s_%s_result.json" % [_tag, phase])
	var text := _read_text(result_path)
	var parsed: Variant = JSON.parse_string(text)
	if typeof(parsed) != TYPE_DICTIONARY:
		_fail("resultado %s ilegivel: %s" % [phase, result_path])
		return {}
	var result: Dictionary = parsed
	var phase_failures: Array = result.get("failures", [])
	for failure in phase_failures:
		_fail("%s: %s" % [phase, String(failure)])
	return result


func _run() -> void:
	var straight := _run_straight(_days)
	var split := _run_split(_save_at, _days)
	var straight_mb := float(straight.get("save_bytes", 0)) / 1048576.0
	var split_mb := float(split.get("save_bytes", 0)) / 1048576.0

	print("[roundtrip] direto %dd     save=%s (%.2f MB) status=%s" % [
		_days, straight.get("save_sha256", "?"), straight_mb,
		straight.get("status_sha256", "?")])
	print("[roundtrip] split %d+%dd  save=%s (%.2f MB) status=%s" % [
		_save_at, _days - _save_at, split.get("save_sha256", "?"), split_mb,
		split.get("status_sha256", "?")])
	print("[roundtrip] bloco investment_industry: %d bytes, %d plantas" % [
		_straight_block_bytes, _straight_block_plants])
	if String(straight.get("save_sha256", "")) != String(split.get("save_sha256", "")):
		var save_diff := _first_diff(
			JSON.parse_string(_straight_save_json),
			JSON.parse_string(_split_save_json), "save")
		if not save_diff.is_empty():
			print("[roundtrip] primeiro diff no save: " + save_diff)
	if String(straight.get("status_sha256", "")) != String(split.get("status_sha256", "")):
		var straight_status: Variant = JSON.parse_string(_straight_status_json)
		var split_status: Variant = JSON.parse_string(_split_status_json)
		var diff := _first_diff(straight_status, split_status, "status")
		if not diff.is_empty():
			print("[roundtrip] primeiro diff: " + diff)

	if _failures.is_empty():
		if String(straight.get("save_sha256", "")) != String(split.get("save_sha256", "")):
			_fail("save: direto != split (load no dia %d não reproduz o estado direto)" % _save_at)
		if String(straight.get("status_sha256", "")) != String(split.get("status_sha256", "")):
			_fail("status: direto != split (load no dia %d não reproduz o estado direto)" % _save_at)
		if int(straight.get("save_bytes", 0)) != int(split.get("save_bytes", 0)):
			_fail("save: tamanho direto != split (%.2f MB vs %.2f MB)" % [
				straight_mb, split_mb])

	if _failures.is_empty():
		print("[roundtrip] OK: save no dia %d + continuar até %d == rodar %d dias direto (0 diffs)." % [
			_save_at, _days, _days])
