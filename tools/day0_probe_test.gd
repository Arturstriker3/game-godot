extends SceneTree

## Escala monetaria (diagnostico puro, SO LEITURA).
##
## Roda o mundo do caminho do autoload com as flags ON do default do laboratorio
## (pessoas + R1/R2/R3/R4 + R6a + b+c+d + invest + industria) por N dias e
## publica, por nacao, a cadeia de razoes da escala de servico:
##   massa salarial (formal+informal), gasto das familias (total e em servico),
##   receita de servico, preco medio, receita por vaga vs salario da vaga,
##   B2B/governo/exportacao de servico e participacao no PIB.
##
## §17.12 leva A (escoamento): publica tambem a serie diaria `goods_flow` com
## o REALIZADO vs CAPACIDADE dos 16 bens finais (B_GOODS, capacidade x
## utilizacao da firma) e os EMBARQUES POR CAMADA do dia (comida, nacional,
## mundial, bens) lidos da sonda R3. So' leitura; nada do tick muda.
##
## NAO muda regra nem dado: monta o mundo, roda o tick e le o status.

const GeoScript := preload("res://core/economy/geography_service.gd")
const AgriScript := preload("res://core/economy/agriculture_service.gd")
const StorageScript := preload("res://core/economy/storage_service.gd")
const PowerScript := preload("res://core/economy/power_service.gd")
const RefiningScript := preload("res://core/economy/refining_service.gd")
const RegionDataScript := preload("res://core/economy/region_data.gd")

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
const EFFICIENCY_PATH := "res://data/definitions/production/efficiency.json"
const CRISIS_PATH := "res://data/definitions/economy/crisis.json"
const AI_BRAIN_PATH := "res://data/definitions/economy/ai_brain.json"
const BOOTSTRAP_PATH := "res://data/definitions/economy/bootstrap_industry.json"
const GOODS_PRODUCTION_PATH := "res://data/definitions/economy/goods_production_2026.json"
const GOODS_CONSUMPTION_PATH := "res://data/definitions/economy/goods_consumption_shares.json"
const REWORK_PATH := "res://data/definitions/economy/rework.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const CURRENCIES_PATH := "res://data/definitions/economy/currencies.json"
const FX_REGIMES_PATH := "res://data/definitions/economy/fx_regimes_2026.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const SECTOR_EMPLOYMENT_2026_PATH := "res://data/definitions/economy/sector_employment_2026.json"
const SERVICE_WAGE_SEED_PATH := "res://data/definitions/economy/service_wage_seed_2026.json"
const SERVICE_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/service_consumption_shares.json"
const FOOD_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/food_consumption_shares.json"
const AGE_STRUCTURE_PATH := "res://data/definitions/population/age_structure_2026.json"
const AGE_STRUCTURE_8_PATH := "res://data/definitions/population/age_structure_8bands_2026.json"
const MORTALITY_BY_AGE_PATH := "res://data/definitions/population/mortality_by_age_2026.json"
const EDUCATION_ATTAINMENT_PATH := "res://data/definitions/population/education_attainment.json"
const URBAN_TRAJECTORY_PATH := "res://data/definitions/population/urban_trajectory_wup.json"
const INFORMALITY_PATH := "res://data/definitions/economy/informality.json"
const LABOR_MARKET_PATH := "res://data/definitions/economy/labor_market_2026.json"
const HEALTH_ACCESS_PATH := "res://data/definitions/population/health_access.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"
const BANKS_PATH := "res://data/definitions/economy/banks.json"
const BANK_SEED_PATH := "res://data/definitions/economy/bank_seed.json"

const NATIONS: Array[String] = ["USA", "NGA", "CHN", "IND", "BRA"]

## §13.11: bens finais NAO-alimentares da cesta (substitutos de needs.json,
## exceto comida). A re-ancora do §13.10 troca o ALVO de valor de bens/duráveis
## por B = N - F; aqui se mede a oferta corrente desses produtos (capacidade das
## firmas + fila de obras) contra essa demanda. So' leitura.
const B_GOODS := {
	"clothes": true, "shoes": true, "medicine": true, "antibiotics": true,
	"vaccines": true, "furniture": true, "appliances": true, "phone": true,
	"alcohol": true, "jewelry": true, "luxury_furniture": true,
	"premium_spirits": true, "computer": true, "drone": true, "car": true,
	"gasoline": true,
}

var _days := 1
var _out := "G:/opengs_tmp/r6/day0_probe.json"
# H5: braco ON/OFF da re-ancora da comida. Sem a flag vale o rework.json
# (default FALSE); `--food-price-anchor=F` liga com o fator estatico F e
# `--food-price-anchor=1` usa o fator recomendado (0,69).
var _food_anchor_on := false
var _food_anchor_factor := 0.69
# ESCALA §13.10/§13.11: braco ON da re-ancora da cesta NAO-SERVICO (t/sigma do
# ICP). Só vale com day0_realistic ON; default FALSE.
var _basket_reanchor_on := false
# ESCALA §17 (G2): braco ON do seed da industria de bens por valor. So' vale
# com day0_realistic ON (default FALSE no jogo).
var _goods_day0_on := false
## H5/sonda: agrega TODAS as nacoes (default: as cinco de NATIONS). Usado para
## as medianas de k_n por grupo de renda; nao muda o mundo.
var _all_nations := false


func _init() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--days="):
			_days = maxi(1, int(arg.split("=", true, 1)[1]))
		elif arg.begins_with("--out="):
			_out = arg.split("=", true, 1)[1]
		elif arg.begins_with("--nations="):
			_all_nations = arg.split("=", true, 1)[1] == "all"
		elif arg.begins_with("--food-price-anchor="):
			var text := arg.split("=", true, 1)[1]
			var value := float(text)
			_food_anchor_on = value > 0.0
			_food_anchor_factor = 0.69 if text == "1" else value
		elif arg.begins_with("--food-price-anchor"):
			_food_anchor_on = true
		elif arg.begins_with("--basket-reanchor="):
			_basket_reanchor_on = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--basket-reanchor"):
			_basket_reanchor_on = true
		elif arg.begins_with("--goods-day0="):
			_goods_day0_on = arg.split("=", true, 1)[1] != "0"
		elif arg.begins_with("--goods-day0"):
			_goods_day0_on = true
	_run.call_deferred()


func _load(path: String) -> Variant:
	if not FileAccess.file_exists(path):
		return null
	return JSON.parse_string(FileAccess.get_file_as_string(path))


func _make_world() -> Object:
	var cities: Array = _load(CITIES_PATH)
	var ports: Array = _load(PORTS_PATH)
	var buildings: Array = _load(BUILDINGS_PATH)
	var goods: Array = _load(GOODS_PATH)
	RegionDataScript.attach(cities)
	var sim = EconomySim.new()
	sim.set_goods(goods)
	sim.set_recipes(_load(RECIPES_PATH))
	if sim.has_method("set_efficiency_params"):
		sim.set_efficiency_params(_load(EFFICIENCY_PATH))
	if sim.has_method("set_crisis_params"):
		sim.set_crisis_params(_load(CRISIS_PATH))
	if sim.has_method("set_ai_brain_params"):
		sim.set_ai_brain_params(_load(AI_BRAIN_PATH))
	sim.set_needs(_load(NEEDS_PATH))
	if sim.has_method("set_rework_params"):
		var rework: Dictionary = _load(REWORK_PATH)
		# ON b+c+d+invest+industria (default do laboratorio dos gates).
		rework["services_demand"] = true
		rework["informality_endogenous"] = true
		rework["underemployment"] = true
		rework["investment_endogenous"] = true
		rework["investment_endogenous_industry"] = true
		rework["day0_realistic"] = true
		# D-MEM-03: cauda de servicos agregada (exige day0_realistic).
		rework["service_tail_aggregate"] = true
		# H5: so' liga a ancora quando o probe pediu (o default do jogo fica
		# FALSE e o OFF e' o mundo atual).
		if _food_anchor_on:
			var food_block: Dictionary = rework.get(
				"food_price_anchor", {})
			food_block["enabled"] = true
			food_block["factor"] = _food_anchor_factor
			food_block["k_min"] = 0.5
			rework["food_price_anchor"] = food_block
		# ESCALA §13.10: re-ancora da cesta nao-servico (so' com day0 ON).
		if _basket_reanchor_on:
			rework["basket_reanchor"] = true
		# ESCALA §17: seed da industria de bens por valor.
		if _goods_day0_on:
			rework["day0_goods"] = true
		sim.set_rework_params(rework)
	if sim.has_method("set_bootstrap_industry"):
		sim.set_bootstrap_industry(_load(BOOTSTRAP_PATH))
	if sim.has_method("set_goods_production"):
		sim.set_goods_production(_load(GOODS_PRODUCTION_PATH))
	if sim.has_method("set_goods_consumption_shares"):
		sim.set_goods_consumption_shares(_load(GOODS_CONSUMPTION_PATH))
	sim.set_services(_load(SERVICES_PATH))
	if sim.has_method("set_fx_regimes"):
		sim.set_fx_regimes(_load(FX_REGIMES_PATH))
	sim.set_currencies(_load(CURRENCIES_PATH))
	sim.set_sector_employment(_load(SECTOR_EMPLOYMENT_PATH))
	if sim.has_method("set_sector_employment_2026"):
		sim.set_sector_employment_2026(_load(SECTOR_EMPLOYMENT_2026_PATH))
	if sim.has_method("set_service_wage_seed"):
		sim.set_service_wage_seed(_load(SERVICE_WAGE_SEED_PATH))
	if sim.has_method("set_service_consumption_shares"):
		sim.set_service_consumption_shares(_load(SERVICE_CONSUMPTION_SHARES_PATH))
	if sim.has_method("set_food_consumption_shares"):
		sim.set_food_consumption_shares(_load(FOOD_CONSUMPTION_SHARES_PATH))
	sim.set_age_structure(_load(AGE_STRUCTURE_PATH))
	if sim.has_method("set_age_structure8"):
		sim.set_age_structure8(_load(AGE_STRUCTURE_8_PATH))
	if sim.has_method("set_mortality_by_age8"):
		sim.set_mortality_by_age8(_load(MORTALITY_BY_AGE_PATH))
	if sim.has_method("set_education_attainment"):
		sim.set_education_attainment(_load(EDUCATION_ATTAINMENT_PATH))
	if sim.has_method("set_urban_trajectory"):
		sim.set_urban_trajectory(_load(URBAN_TRAJECTORY_PATH))
	if sim.has_method("set_income_groups"):
		sim.set_income_groups(_load(LABOR_MARKET_PATH))
	sim.set_informality(_load(INFORMALITY_PATH))
	sim.set_health_access(_load(HEALTH_ACCESS_PATH))
	sim.set_sim_threads(1)
	var geo := GeoScript.new()
	geo.load_data()
	buildings = geo.resolve_initial_farms(buildings, cities)
	if geo.has_method("resolve_initial_mines"):
		buildings = geo.resolve_initial_mines(buildings, cities)
	sim.initialize_world(cities, ports, buildings)
	GeoScript.apply_initial_infra(sim)
	if sim.has_method("set_bank_definitions"):
		sim.set_bank_definitions(_load(BANKS_PATH))
	if sim.has_method("set_bank_seed"):
		sim.set_bank_seed(_load(BANK_SEED_PATH))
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
	geo.apply_to_sim(sim, centers)
	if sim.has_method("apply_day0_realistic"):
		sim.apply_day0_realistic()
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
	if sim.has_method("set_power_definitions"):
		var power := PowerScript.new()
		power.apply_to_sim(sim, cities, {"only_missing": true})
	var refining := RefiningScript.new()
	refining.apply_to_sim(sim, cities, ports, {"geo": geo})
	sim.set_ai_enabled(true)
	# §17.12 leva A: liga a sonda R3 (leitura pura) para publicar os
	# contadores de embarque por camada no `goods_flow`. Sem a sonda os
	# fluxos nao sao escritos; liga-la nao muda dinheiro nem tick.
	if sim.has_method("set_r3_diag"):
		sim.set_r3_diag(true)
	return sim


func _f(d: Dictionary, key: String, fallback: float = 0.0) -> float:
	var v: Variant = d.get(key, fallback)
	if v == null:
		return fallback
	return float(v)


func _arr_sum(d: Dictionary, key: String) -> float:
	var total := 0.0
	for v: Variant in Array(d.get(key, [])):
		total += float(v)
	return total


## H5 §13.3: fator k que fecharia o alvo `target` = comida/(comida+other).
## Devolve -1 quando o alvo/insumo nao existe (no_data honesto).
func _k_n(target: float, food: float, other: float) -> float:
	if target > 0.0 and target < 1.0 and food > 0.0 and other > 0.0:
		return target * other / ((1.0 - target) * food)
	return -1.0


func _median(values: Array) -> float:
	if values.is_empty():
		return -1.0
	var sorted := values.duplicate()
	sorted.sort()
	var n := sorted.size()
	if n % 2 == 1:
		return float(sorted[n / 2])
	return (float(sorted[n / 2 - 1]) + float(sorted[n / 2])) * 0.5


## Mediana de k_n (base e +servico) por grupo de renda, lendo o mapa do
## labor_market_2026.json. So' publica grupo com pelo menos uma nacao valida.
func _group_medians(rows: Dictionary) -> Dictionary:
	var group_map: Dictionary = {}
	var labor: Variant = _load(LABOR_MARKET_PATH)
	if labor is Dictionary:
		var nats: Variant = (labor as Dictionary).get("nations", {})
		if nats is Dictionary:
			for tag: Variant in (nats as Dictionary).keys():
				var info: Variant = (nats as Dictionary)[tag]
				if info is Dictionary:
					group_map[String(tag)] = String(
						(info as Dictionary).get("income_group", ""))
	var groups := {"LIC": [], "LMC": [], "UMC": [], "HIC": [], "INX": []}
	var counts := {"LIC": 0, "LMC": 0, "UMC": 0, "HIC": 0, "INX": 0}
	var base_values := {"LIC": [], "LMC": [], "UMC": [], "HIC": [], "INX": []}
	var serv_values := {"LIC": [], "LMC": [], "UMC": [], "HIC": [], "INX": []}
	for tag: Variant in rows.keys():
		var row: Dictionary = rows[tag]
		var group := String(group_map.get(String(tag), ""))
		if not base_values.has(group):
			continue
		counts[group] = int(counts[group]) + 1
		var kb := float(row.get("k_n_base", -1.0))
		var ks := float(row.get("k_n_serv", -1.0))
		if kb > 0.0:
			(base_values[group] as Array).append(kb)
		if ks > 0.0:
			(serv_values[group] as Array).append(ks)
	var out: Dictionary = {}
	for group: String in groups.keys():
		out[group] = {
			"nations": int(counts[group]),
			"k_n_base_median": _median(base_values[group]),
			"k_n_serv_median": _median(serv_values[group]),
			"k_n_base_valid": (base_values[group] as Array).size(),
			"k_n_serv_valid": (serv_values[group] as Array).size(),
		}
	return out


## ESCALA §13.10/§13.11: resumo por grupo de renda do braco da cesta —
## comida/C e comida/HCE (mediana), serv/C (mediana), carencia e disposable.
func _group_basket(rows: Dictionary) -> Dictionary:
	var group_map: Dictionary = {}
	var labor: Variant = _load(LABOR_MARKET_PATH)
	if labor is Dictionary:
		var nats: Variant = (labor as Dictionary).get("nations", {})
		if nats is Dictionary:
			for tag: Variant in (nats as Dictionary).keys():
				var info: Variant = (nats as Dictionary)[tag]
				if info is Dictionary:
					group_map[String(tag)] = String(
						(info as Dictionary).get("income_group", ""))
	var groups := ["LIC", "LMC", "UMC", "HIC", "INX"]
	var out: Dictionary = {}
	for group: String in groups:
		var food_c: Array = []
		var food_target: Array = []
		var service_c: Array = []
		var shortfall_share: Array = []
		var sums := {
			"disposable": 0.0, "basket_target": 0.0,
			"basket_realized": 0.0, "basket_shortfall": 0.0,
			"basket_goods_target": 0.0, "basket_goods_realized": 0.0,
			"basket_consumption_target": 0.0,
			"basket_consumption_realized": 0.0,
		}
		var valid := 0
		for tag: Variant in rows.keys():
			var row: Dictionary = rows[tag]
			if String(group_map.get(String(tag), "")) != group:
				continue
			if not bool(row.get("basket_valid", false)):
				continue
			valid += 1
			food_c.append(float(row.get("food_over_hce", 0.0)))
			food_target.append(float(row.get("food_target_hfce", -1.0)))
			service_c.append(float(row.get("service_over_c_base", 0.0)))
			shortfall_share.append(float(row.get(
				"basket_shortfall_share", 0.0)))
			for key: String in sums.keys():
				sums[key] = float(sums[key]) + float(row.get(key, 0.0))
		out[group] = {
			"nations_valid": valid,
			"food_over_c_median": _median(food_c),
			"food_over_c_target_median": _median(food_target),
			"service_over_c_median": _median(service_c),
			"shortfall_share_median": _median(shortfall_share),
			"disposable": sums["disposable"],
			"basket_target": sums["basket_target"],
			"basket_realized": sums["basket_realized"],
			"basket_shortfall": sums["basket_shortfall"],
			"basket_goods_target": sums["basket_goods_target"],
			"basket_goods_realized": sums["basket_goods_realized"],
			"basket_consumption_target":
				sums["basket_consumption_target"],
			"basket_consumption_realized":
				sums["basket_consumption_realized"],
		}
	return out


func _new_nation() -> Dictionary:
	return {
		"cities": 0, "population": 0.0, "labor_force": 0.0,
		"employed": 0.0, "unemployed": 0.0,
		"unemployment_ilo_w": 0.0, "unemployment_ilo": 0.0,
		"wage_income": 0.0, "capital_income": 0.0, "external_income": 0.0,
		"transfers": 0.0, "taxes": 0.0, "disposable": 0.0, "savings": 0.0,
		"informal_wage_bill": 0.0, "informal_service_revenue": 0.0,
		"informal_service_workers": 0.0, "informal_service_price_sum": 0.0,
		"informal_service_price_cities": 0.0,
		"food_spend": 0.0, "needs_spend": 0.0, "durable_spend": 0.0,
		"maslow_spend": [0.0, 0.0, 0.0, 0.0, 0.0],
		"household_service_spend": 0.0,
		"wage_by_level": [0.0, 0.0, 0.0],
		"wage_income_by_level": [0.0, 0.0, 0.0],
		"employed_by_level": [0.0, 0.0, 0.0],
		"gdp_daily": 0.0, "opex_revenue": 0.0,
		"service_revenue": 0.0, "service_profit": 0.0, "service_cash": 0.0,
		"service_jobs": 0.0, "service_jobs_filled": 0.0,
		"service_jobs_formal": 0.0, "service_jobs_legacy": 0.0,
		"service_jobs_informal": 0.0, "service_firms_seed": 0.0,
		"service_jobs_posted": 0.0, "service_workers": 0.0,
		"service_flow_floor": 0.0, "service_flow_constrained": 0,
		"service_flow_u_implicit_w": 0.0, "service_flow_u_implicit": 0.0,
		"service_wage_bill_paid": 0.0,
		"service_export_revenue": 0.0, "service_government_revenue": 0.0,
		"service_input_cost": 0.0, "service_businesses": 0.0,
		"t16_violations": 0.0,
		"demand_implied_jobs": 0.0, "household_implied_jobs": 0.0,
		"demand_money": 0.0, "demand_units": 0.0, "served_units": 0.0,
		"service_wage_market_x_jobs": 0.0, "service_jobs_market": 0.0,
		"sectors": {},
		"wage_sample": [], "service_wage_paid_per_job_sample": [],
		# §13.11: oferta/demanda de bens finais (nao-alimentares) somadas das
		# cidades da nacao. Valores em XGS/dia (quantidade x preco do mercado).
		"b_desired_units": 0.0, "b_desired_value": 0.0,
		"b_supply_units": 0.0, "b_supply_value": 0.0,
		"b_sold_units": 0.0, "b_sold_value": 0.0,
		"b_capacity_units": 0.0, "b_capacity_value": 0.0,
		"b_output_units": 0.0, "b_output_value": 0.0,
		"b_build_capacity_units": 0.0, "b_build_capacity_value": 0.0,
		"b_products": {},
		# ESCALA §13.10/§13.11: alvo/realizado/carencia da cesta nao-servico
		# (derivado do core; so' preenchido com basket_reanchor ON).
		"basket_valid": false, "basket_valid_cities": 0.0,
		"basket_no_data_cities": 0.0, "basket_budget_capped_cities": 0.0,
		"basket_food_share": -1.0, "basket_service_share": -1.0,
		"basket_food_spend": 0.0, "basket_rent": 0.0, "basket_budget": 0.0,
		"basket_consumption_target": 0.0, "basket_consumption_realized": 0.0,
		"basket_target": 0.0, "basket_realized": 0.0,
		"basket_shortfall": 0.0, "basket_goods_target": 0.0,
		"basket_goods_feasible": 0.0, "basket_goods_realized": 0.0,
		"basket_shortfall_budget": 0.0, "basket_shortfall_offer": 0.0,
		"basket_service_target": 0.0, "basket_service_realized": 0.0,
		"basket_shortfall_share": 0.0,
	}


## §13.11: acumulador por produto de bens finais (quantidade e valor).
func _new_b_good() -> Dictionary:
	return {
		"desired_units": 0.0, "desired_value": 0.0,
		"supply_units": 0.0, "supply_value": 0.0,
		"sold_units": 0.0, "sold_value": 0.0,
		"capacity_units": 0.0, "capacity_value": 0.0,
		"output_units": 0.0, "output_value": 0.0,
		"build_capacity_units": 0.0, "build_capacity_value": 0.0,
	}


## §17.12 leva A: contadores de embarque por camada do dia. Le a sonda R3
## (`get_r3_diag_status`), que so' mede. `national` e' o contador da camada
## nacional (cumulativo desde zero, porque ela roda primeiro); `food`, `goods`
## e `world` sao os deltas da propria camada no dia.
func _shipment_layers(sim: Object) -> Dictionary:
	if not sim.has_method("get_r3_diag_status"):
		return {}
	var probe: Variant = sim.get_r3_diag_status()
	if not probe is Dictionary:
		return {}
	var flows: Dictionary = (probe as Dictionary).get("flows", {})
	return {
		"food": _f(flows, "shipments_food"),
		"national": _f(flows, "shipments_national"),
		"world": _f(flows, "shipments_world"),
		"goods": _f(flows, "shipments_goods"),
		"food_import_tons": _f(flows, "food_import_tons"),
		"world_matched": _f(flows, "world_matched"),
	}


## §17.12 leva A: REALIZADO vs CAPACIDADE dos B_GOODS por nacao no dia.
## `output_units = capacidade x utilizacao` (o que a firma realizou); o
## `status.light` traz os mesmos arrays que a IA le. So' medicao: nao mexe no
## mundo. Agrega por nao e publica o global do bem no dia.
func _goods_flow_row(sim: Object, day: int) -> Dictionary:
	var status: Dictionary = sim.get_status()
	var row := {
		"day": day,
		"shipments_by_layer": _shipment_layers(sim),
		"goods": {},
	}
	var light: Dictionary = status.get("light", {})
	var per_city := int(light.get("product_count", 0))
	var products: Array = status.get("products", [])
	if per_city <= 0 or products.is_empty():
		return row
	var prices: PackedFloat64Array = light.get("m_price", PackedFloat64Array())
	var supply: PackedFloat64Array = light.get("m_supply", PackedFloat64Array())
	var sold: PackedFloat64Array = light.get("m_sold", PackedFloat64Array())
	var b_offs: Array = light.get("b_offset", [])
	var b_out: Array = light.get("b_output_product", [])
	var b_cap: Array = light.get("b_capacity", [])
	var b_util: Array = light.get("b_utilization", [])
	var cities: Array = status.get("cities", [])
	var goods: Dictionary = row["goods"]
	for good_id: String in B_GOODS.keys():
		var index := products.find(good_id)
		if index < 0:
			continue
		var capacity := 0.0
		var output := 0.0
		var capacity_value := 0.0
		var output_value := 0.0
		var supply_units := 0.0
		var sold_units := 0.0
		var capacity_by_nation: Dictionary = {}
		var output_by_nation: Dictionary = {}
		var supply_by_nation: Dictionary = {}
		var sold_by_nation: Dictionary = {}
		for slot in cities.size():
			var at: int = slot * per_city + index
			if at >= prices.size():
				break
			var price := float(prices[at])
			var nation := String((cities[slot] as Dictionary).get("nation", ""))
			var q_supply := float(supply[at]) if at < supply.size() else 0.0
			var q_sold := float(sold[at]) if at < sold.size() else 0.0
			supply_units += q_supply
			sold_units += q_sold
			if not nation.is_empty():
				if q_supply > 0.0:
					supply_by_nation[nation] = float(
						supply_by_nation.get(nation, 0.0)) + q_supply
				if q_sold > 0.0:
					sold_by_nation[nation] = float(
						sold_by_nation.get(nation, 0.0)) + q_sold
			if slot + 1 >= b_offs.size():
				continue
			var b0 := int(b_offs[slot])
			var b1 := int(b_offs[slot + 1])
			for bi in range(b0, b1):
				if bi >= b_out.size() or int(b_out[bi]) != index:
					continue
				var cap := float(b_cap[bi]) if bi < b_cap.size() else 0.0
				var util := float(b_util[bi]) if bi < b_util.size() else 0.0
				var made := cap * util
				capacity += cap
				output += made
				capacity_value += cap * price
				output_value += made * price
				if not nation.is_empty():
					capacity_by_nation[nation] = float(
						capacity_by_nation.get(nation, 0.0)) + cap
					output_by_nation[nation] = float(
						output_by_nation.get(nation, 0.0)) + made
		goods[good_id] = {
			"capacity_units": capacity,
			"output_units": output,
			"supply_units": supply_units,
			"sold_units": sold_units,
			"capacity_value": capacity_value,
			"output_value": output_value,
			"realized_over_capacity": (output / capacity) if capacity > 0.0 else 0.0,
			"capacity_units_by_nation": capacity_by_nation,
			"output_units_by_nation": output_by_nation,
			"supply_units_by_nation": supply_by_nation,
			"sold_units_by_nation": sold_by_nation,
		}
	return row


func _agg(sim: Object) -> Dictionary:
	var status: Dictionary = sim.get_status()
	var jpu_by_id: Dictionary = {}
	for sector: Dictionary in sim.get_service_sectors():
		jpu_by_id[String(sector.get("id", ""))] = float(sector.get("jobs_per_unit", 0.0))
	var totals: Dictionary = {}
	if _all_nations:
		for city: Dictionary in status.get("cities", []):
			var tag_all := String(city.get("nation", ""))
			if not tag_all.is_empty() and not totals.has(tag_all):
				totals[tag_all] = _new_nation()
	else:
		for tag in NATIONS:
			totals[tag] = _new_nation()
	for city: Dictionary in status.get("cities", []):
		var tag := String(city.get("nation", ""))
		if not totals.has(tag):
			continue
		var row: Dictionary = totals[tag]
		var heavy: Dictionary = sim.get_city_status(String(city.get("id", "")))
		var pop: Dictionary = heavy.get("pop", {})
		var informal: Dictionary = heavy.get("informal", {})
		var inf_service: Dictionary = informal.get("service", {})
		row["cities"] = int(row["cities"]) + 1
		var ppl := _f(pop, "population")
		row["population"] = float(row["population"]) + ppl
		row["labor_force"] = float(row["labor_force"]) + _f(pop, "labor_force")
		row["employed"] = float(row["employed"]) + _f(pop, "employed")
		row["unemployed"] = float(row["unemployed"]) + _f(pop, "unemployed")
		# ILO (R5d): `unemployment_ilo` vem do status leve da cidade; a sonda
		# agrega ponderado por populacao (mesma leitura do gate R5.0).
		row["unemployment_ilo_w"] = float(row["unemployment_ilo_w"]) \
			+ _f(city, "unemployment_ilo") * ppl
		row["wage_income"] = float(row["wage_income"]) + _f(pop, "wage_income")
		row["capital_income"] = float(row["capital_income"]) + _f(pop, "capital_income")
		row["external_income"] = float(row["external_income"]) + _f(pop, "external_income")
		row["transfers"] = float(row["transfers"]) + _f(pop, "transfers")
		row["taxes"] = float(row["taxes"]) + _f(pop, "taxes")
		row["disposable"] = float(row["disposable"]) + _f(pop, "disposable")
		row["savings"] = float(row["savings"]) + _f(pop, "savings")
		row["informal_wage_bill"] = float(row["informal_wage_bill"]) + _f(informal, "wage_bill")
		row["informal_service_revenue"] = float(row["informal_service_revenue"]) + _f(inf_service, "revenue")
		row["informal_service_workers"] = float(row["informal_service_workers"]) + _f(inf_service, "workers")
		var inf_price := _f(inf_service, "price")
		if inf_price > 0.0:
			row["informal_service_price_sum"] = float(row["informal_service_price_sum"]) + inf_price
			row["informal_service_price_cities"] = int(row["informal_service_price_cities"]) + 1
		row["food_spend"] = float(row["food_spend"]) + _f(pop, "food_spend")
		row["needs_spend"] = float(row["needs_spend"]) + _f(pop, "needs_spend")
		row["durable_spend"] = float(row["durable_spend"]) + _f(pop, "durable_spend")
		var ms: Array = pop.get("maslow_spend", [])
		var msr: Array = row["maslow_spend"]
		for k in 5:
			if k < ms.size():
				msr[k] = float(msr[k]) + float(ms[k])
		row["household_service_spend"] = float(row["household_service_spend"]) + _f(pop, "service_spend")
		var wbl: Array = pop.get("wage_by_level", [])
		var wbil: Array = pop.get("wage_income_by_level", [])
		var ebl: Array = pop.get("employed_by_level", [])
		var rwbl: Array = row["wage_by_level"]
		var rwbil: Array = row["wage_income_by_level"]
		var rebl: Array = row["employed_by_level"]
		for k in 3:
			if k < wbl.size():
				rwbl[k] = float(rwbl[k]) + float(wbl[k])
			if k < wbil.size():
				rwbil[k] = float(rwbil[k]) + float(wbil[k])
			if k < ebl.size():
				rebl[k] = float(rebl[k]) + float(ebl[k])
		row["gdp_daily"] = float(row["gdp_daily"]) + _f(city, "gdp")
		row["opex_revenue"] = float(row["opex_revenue"]) + _f(city, "opex_revenue")
		row["service_revenue"] = float(row["service_revenue"]) + _f(city, "service_revenue")
		row["service_profit"] = float(row["service_profit"]) + _f(city, "service_profit")
		row["service_cash"] = float(row["service_cash"]) + _f(city, "service_cash")
		row["service_jobs"] = float(row["service_jobs"]) + _f(city, "service_jobs")
		row["service_jobs_filled"] = float(row["service_jobs_filled"]) + _f(city, "service_jobs_filled")
		row["service_workers"] = float(row["service_workers"]) + _f(city, "service_workers")
		row["service_jobs_formal"] = float(row["service_jobs_formal"]) + _f(city, "service_jobs_formal")
		row["service_jobs_legacy"] = float(row["service_jobs_legacy"]) + _f(city, "service_jobs_legacy")
		row["service_jobs_posted"] = float(row["service_jobs_posted"]) + _f(city, "service_jobs_posted")
		row["service_businesses"] = float(row["service_businesses"]) + _f(city, "service_businesses")
		var sw := _f(city, "service_wage")
		var sj := _f(city, "service_jobs")
		row["service_wage_bill_paid"] = float(row["service_wage_bill_paid"]) + sw * sj
		if (row["service_wage_paid_per_job_sample"] as Array).size() < 6 and sw > 0.0:
			(row["service_wage_paid_per_job_sample"] as Array).append(sw)
		var detail: Dictionary = sim.get_services_detail(String(city.get("id", "")))
		row["service_jobs_formal"] = float(row["service_jobs_formal"]) + _f(detail, "service_jobs_formal")
		row["service_jobs_informal"] = float(row["service_jobs_informal"]) + _f(detail, "service_jobs_informal")
		row["service_firms_seed"] = float(row["service_firms_seed"]) + _f(detail, "service_firms_seed")
		row["service_jobs_legacy"] = float(row["service_jobs_legacy"]) + _f(detail, "service_jobs_legacy")
		row["service_jobs_posted"] = float(row["service_jobs_posted"]) + _f(detail, "service_jobs_posted")
		# ESCALA §15.7.4 (C-KNIFE): piso do fluxo (v0), cidades `constrained`
		# e u* implicito ponderado pela populacao (bloco ON do services detail).
		row["service_flow_floor"] = float(row["service_flow_floor"]) + _f(detail, "service_flow_floor")
		if bool(detail.get("service_flow_constrained", false)):
			row["service_flow_constrained"] = int(row["service_flow_constrained"]) + 1
		row["service_flow_u_implicit_w"] = float(row["service_flow_u_implicit_w"]) + _f(detail, "service_flow_u_implicit") * ppl
		row["service_businesses"] = float(row["service_businesses"]) + _f(detail, "service_businesses")
		row["t16_violations"] = float(row.get("t16_violations", 0.0)) + _f(detail, "t16_violations")
		row["service_export_revenue"] = float(row["service_export_revenue"]) + _f(detail, "service_export_revenue")
		row["service_government_revenue"] = float(row["service_government_revenue"]) + _f(detail, "service_government_revenue")
		row["service_input_cost"] = float(row["service_input_cost"]) + _f(detail, "service_input_cost")
		var wage_sector_base := 0.0
		var mix: Array = [0.62, 0.30, 0.08]
		for k in 3:
			if k < wbl.size():
				wage_sector_base += float(mix[k]) * float(wbl[k])
		if (row["wage_sample"] as Array).size() < 6:
			var sample: Array = []
			for k in 3:
				if k < wbl.size():
					sample.append(float(wbl[k]))
			(row["wage_sample"] as Array).append(sample)
		for sector: Dictionary in detail.get("sectors", []):
			var sid := String(sector.get("id", ""))
			var srow: Dictionary = (row["sectors"] as Dictionary).get(sid, {})
			if srow.is_empty():
				srow = {
					"price": 0.0, "jpu": float(jpu_by_id.get(sid, 0.0)),
					"demand": 0.0, "supply": 0.0,
					"unmet": 0.0, "revenue": 0.0, "jobs": 0.0,
					"pop_demand": 0.0, "export_revenue": 0.0,
					"price_x_demand": 0.0, "price_x_served": 0.0,
					"served": 0.0, "wage_x_jobs": 0.0, "jobs_market": 0.0,
				}
			var demand := _f(sector, "demand")
			var supply := _f(sector, "supply")
			var price := _f(sector, "price")
			var served := minf(supply, demand)
			srow["price"] = price
			srow["demand"] = float(srow["demand"]) + demand
			srow["supply"] = float(srow["supply"]) + supply
			srow["unmet"] = float(srow["unmet"]) + _f(sector, "unmet")
			srow["revenue"] = float(srow["revenue"]) + _f(sector, "revenue")
			srow["jobs"] = float(srow["jobs"]) + _f(sector, "jobs")
			srow["pop_demand"] = float(srow["pop_demand"]) + _arr_sum(sector, "pop_demand")
			srow["export_revenue"] = float(srow["export_revenue"]) + _f(sector, "export_revenue")
			srow["price_x_demand"] = float(srow["price_x_demand"]) + price * demand
			srow["price_x_served"] = float(srow["price_x_served"]) + price * served
			srow["served"] = float(srow["served"]) + served
			srow["wage_x_jobs"] = float(srow["wage_x_jobs"]) + wage_sector_base * _f(sector, "jobs")
			srow["jobs_market"] = float(srow["jobs_market"]) + _f(sector, "jobs")
			(row["sectors"] as Dictionary)[sid] = srow
	# Fecha as derivadas por nacao (todas, quando `--nations=all`).
	for tag: Variant in totals.keys():
		var row: Dictionary = totals[tag]
		var lf := float(row["labor_force"])
		row["unemployment_rate"] = float(row["unemployed"]) / lf if lf > 0.0 else 0.0
		var pp := float(row["population"])
		row["unemployment_ilo"] = float(row["unemployment_ilo_w"]) / pp if pp > 0.0 else 0.0
		row["service_flow_u_implicit"] = float(row["service_flow_u_implicit_w"]) / pp if pp > 0.0 else 0.0
		var jobs_market := float(row["service_jobs_market"])
		for sid: Variant in (row["sectors"] as Dictionary):
			var srow: Dictionary = (row["sectors"] as Dictionary)[sid]
			var jm := float(srow["jobs_market"])
			var pr := float(srow["price"])
			var jpu := float(srow["jpu"])
			var serv := float(srow["served"])
			var rev_per_job := (pr / jpu) if jpu > 0.0 else 0.0
			var demand_units := float(srow["demand"])
			var implied_jobs := demand_units * jpu
			srow["revenue_per_job"] = rev_per_job
			srow["implied_jobs"] = implied_jobs
			srow["avg_price_served"] = (float(srow["price_x_served"]) / serv) if serv > 0.0 else pr
			var wage_avg := (float(srow["wage_x_jobs"]) / jm) if jm > 0.0 else 0.0
			srow["wage_per_job"] = wage_avg
			srow["payroll_share"] = (wage_avg / rev_per_job) if rev_per_job > 0.0 else 0.0
			row["service_wage_market_x_jobs"] = float(row["service_wage_market_x_jobs"]) + float(srow["wage_x_jobs"])
			row["service_jobs_market"] = float(row["service_jobs_market"]) + jm
		var total_served := 0.0
		var total_demand := 0.0
		var total_price_served := 0.0
		var total_price_demand := 0.0
		var total_implied := 0.0
		var total_hh_implied := 0.0
		for sid: Variant in (row["sectors"] as Dictionary):
			var srow: Dictionary = (row["sectors"] as Dictionary)[sid]
			total_served += float(srow["served"])
			total_demand += float(srow["demand"])
			total_price_served += float(srow["price_x_served"])
			total_price_demand += float(srow["price_x_demand"])
			total_implied += float(srow["implied_jobs"])
			total_hh_implied += float(srow["pop_demand"]) * float(srow["jpu"])
		row["served_units"] = total_served
		row["demand_units"] = total_demand
		row["demand_money"] = total_price_demand
		row["demand_implied_jobs"] = total_implied
		row["household_implied_jobs"] = total_hh_implied
		row["avg_service_price_served"] = (total_price_served / total_served) if total_served > 0.0 else 0.0
		row["avg_service_price_demand"] = (total_price_demand / total_demand) if total_demand > 0.0 else 0.0
		row["service_wage_market_x_jobs"] = float(row["service_wage_market_x_jobs"])
		var swj := float(row["service_wage_market_x_jobs"])
		row["service_wage_market_per_job"] = (swj / float(row["service_jobs_market"])) if float(row["service_jobs_market"]) > 0.0 else 0.0
		var paid := float(row["service_wage_bill_paid"])
		row["service_wage_paid_per_job"] = (paid / float(row["service_jobs"])) if float(row["service_jobs"]) > 0.0 else 0.0
		row["service_wage_paid_per_worker"] = (paid / float(row["service_workers"])) if float(row["service_workers"]) > 0.0 else 0.0
		# Gasto das familias total = soma dos degraus Maslow + durareis.
		var msum := 0.0
		for v: Variant in (row["maslow_spend"] as Array):
			msum += float(v)
		row["household_total_spend"] = msum + float(row["durable_spend"])
		var gdp := float(row["gdp_daily"])
		row["service_share_gdp"] = (float(row["service_revenue"]) / gdp) if gdp > 0.0 else 0.0
		var wage := float(row["wage_income"])
		row["wage_income"] = float(row["wage_income"])
		row["informal_share_wage"] = (float(row["informal_wage_bill"]) / wage) if wage > 0.0 else 0.0
		row["consumption_over_wage"] = (float(row["household_total_spend"]) / wage) if wage > 0.0 else 0.0
		row["consumption_over_disposable"] = (float(row["household_total_spend"]) / float(row["disposable"])) if float(row["disposable"]) > 0.0 else 0.0
		row["service_over_consumption"] = (float(row["household_service_spend"]) / float(row["household_total_spend"])) if float(row["household_total_spend"]) > 0.0 else 0.0
		# H5: comida/HCE (a regua do gate, D-ESC-21) e o alvo ICP da nacao
		# (proprio ou mediana do grupo; -1 = no_data).
		var hce := float(row["household_total_spend"])
		var service_spend := float(row["household_service_spend"])
		var c_base := hce
		var c_serv := hce + service_spend
		var food_spend := float(row["food_spend"])
		row["consumption_base"] = c_base
		row["consumption_with_services"] = c_serv
		row["food_over_hce"] = (food_spend / c_base) if c_base > 0.0 else 0.0
		row["food_over_c_base"] = row["food_over_hce"]
		row["food_over_c_serv"] = (food_spend / c_serv) if c_serv > 0.0 else 0.0
		row["food_over_hce_base"] = row["food_over_hce"]
		row["food_over_hce_serv"] = row["food_over_c_serv"]
		row["service_over_c_base"] = (service_spend / c_base) if c_base > 0.0 else 0.0
		row["service_over_c_serv"] = (service_spend / c_serv) if c_serv > 0.0 else 0.0
		row["food_target_hfce"] = -1.0
		if sim.has_method("get_food_consumption_share"):
			row["food_target_hfce"] = float(sim.get_food_consumption_share(tag))
		# H5: k_n diagnostico do §13.3 (o fator que fecharia o alvo com a
		# comida e o resto medidos no dia; <0 quando nao ha alvo). Publica as
		# DUAS convencoes de denominador: maslow+durable e +servico.
		var target := float(row["food_target_hfce"])
		row["k_n_diag"] = _k_n(target, food_spend, c_base - food_spend)
		row["k_n_base"] = row["k_n_diag"]
		row["k_n_serv"] = _k_n(target, food_spend, c_serv - food_spend)
		# Familias por vaga formal de servico (household size declarado 2.5).
		var households := float(row["population"]) / 2.5
		row["households"] = households
		row["households_per_formal_service_job"] = (households / float(row["service_jobs_formal"])) if float(row["service_jobs_formal"]) > 0.0 else 0.0
		row["households_per_demand_implied_job"] = (households / float(row["demand_implied_jobs"])) if float(row["demand_implied_jobs"]) > 0.0 else 0.0
		# Salarios-mes de servico que o gasto ANUAL de servico compra.
		var annual_service_spend := float(row["household_service_spend"]) * 365.0
		var monthly_service_wage := float(row["service_wage_market_per_job"]) * 30.0
		row["annual_service_spend"] = annual_service_spend
		row["service_salary_months_bought"] = (
			annual_service_spend / monthly_service_wage) if monthly_service_wage > 0.0 else 0.0
		row["service_workers_sustained_by_hh_spend"] = float(row["service_salary_months_bought"]) / 12.0
	# --- §13.11: oferta/demanda de bens finais NAO-alimentares por nacao ---
	# Le o bloco `light` do status (mesmos arrays planos que a IA le). Nao muda
	# o mundo: so' soma por nacao o desejado/ofertado/vendido do mercado, a
	# capacidade instalada das firmas e a capacidade em obra (fila do R6b),
	# tudo valorizado pelo preco do mercado da cidade.
	var light: Dictionary = status.get("light", {})
	if not light.is_empty():
		var products: Array = status.get("products", [])
		var pcount := int(light.get("product_count", products.size()))
		var b_offs: Array = light.get("b_offset", [])
		var b_out: Array = light.get("b_output_product", [])
		var b_cap: Array = light.get("b_capacity", [])
		var b_util: Array = light.get("b_utilization", [])
		var c_offs: Array = light.get("c_offset", [])
		var c_out: Array = light.get("c_output_product", [])
		var c_cap: Array = light.get("c_capacity", [])
		var m_des: Array = light.get("m_desired", [])
		var m_sup: Array = light.get("m_supply", [])
		var m_sold: Array = light.get("m_sold", [])
		var m_price: Array = light.get("m_price", [])
		var cities_list: Array = status.get("cities", [])
		for city_index in cities_list.size():
			var tag_b := String((cities_list[city_index] as Dictionary).get("nation", ""))
			if not totals.has(tag_b):
				continue
			var rb: Dictionary = totals[tag_b]
			var mbase := city_index * pcount
			for pidx in mini(pcount, products.size()):
				var pname := String(products[pidx])
				if not B_GOODS.has(pname):
					continue
				var at := mbase + pidx
				var price := float(m_price[at]) if at < m_price.size() else 0.0
				var des := float(m_des[at]) if at < m_des.size() else 0.0
				var sup := float(m_sup[at]) if at < m_sup.size() else 0.0
				var sold := float(m_sold[at]) if at < m_sold.size() else 0.0
				rb["b_desired_units"] = float(rb["b_desired_units"]) + des
				rb["b_desired_value"] = float(rb["b_desired_value"]) + des * price
				rb["b_supply_units"] = float(rb["b_supply_units"]) + sup
				rb["b_supply_value"] = float(rb["b_supply_value"]) + sup * price
				rb["b_sold_units"] = float(rb["b_sold_units"]) + sold
				rb["b_sold_value"] = float(rb["b_sold_value"]) + sold * price
				var bp: Dictionary = (rb["b_products"] as Dictionary).get(pname, _new_b_good())
				bp["desired_units"] = float(bp["desired_units"]) + des
				bp["desired_value"] = float(bp["desired_value"]) + des * price
				bp["supply_units"] = float(bp["supply_units"]) + sup
				bp["supply_value"] = float(bp["supply_value"]) + sup * price
				bp["sold_units"] = float(bp["sold_units"]) + sold
				bp["sold_value"] = float(bp["sold_value"]) + sold * price
				(rb["b_products"] as Dictionary)[pname] = bp
			# Firmas de bens ja instaladas (buildings_by_city da cidade).
			if city_index + 1 < b_offs.size():
				var b0 := int(b_offs[city_index])
				var b1 := int(b_offs[city_index + 1])
				for bi in range(b0, b1):
					if bi >= b_out.size():
						continue
					var bprod := int(b_out[bi])
					if bprod < 0 or bprod >= products.size():
						continue
					var pn := String(products[bprod])
					if not B_GOODS.has(pn):
						continue
					var cap := float(b_cap[bi]) if bi < b_cap.size() else 0.0
					var util := float(b_util[bi]) if bi < b_util.size() else 0.0
					var at2 := mbase + bprod
					var pr2 := float(m_price[at2]) if at2 < m_price.size() else 0.0
					rb["b_capacity_units"] = float(rb["b_capacity_units"]) + cap
					rb["b_capacity_value"] = float(rb["b_capacity_value"]) + cap * pr2
					rb["b_output_units"] = float(rb["b_output_units"]) + cap * util
					rb["b_output_value"] = float(rb["b_output_value"]) + cap * util * pr2
					var bp2: Dictionary = (rb["b_products"] as Dictionary).get(pn, _new_b_good())
					bp2["capacity_units"] = float(bp2["capacity_units"]) + cap
					bp2["capacity_value"] = float(bp2["capacity_value"]) + cap * pr2
					bp2["output_units"] = float(bp2["output_units"]) + cap * util
					bp2["output_value"] = float(bp2["output_value"]) + cap * util * pr2
					(rb["b_products"] as Dictionary)[pn] = bp2
			# Fila de obras de bens (capacidade a nascer = canal R6b/investimento).
			if city_index + 1 < c_offs.size():
				var c0 := int(c_offs[city_index])
				var c1 := int(c_offs[city_index + 1])
				for ci in range(c0, c1):
					if ci >= c_out.size():
						continue
					var cprod := int(c_out[ci])
					if cprod < 0 or cprod >= products.size():
						continue
					var pn2 := String(products[cprod])
					if not B_GOODS.has(pn2):
						continue
					var ccap := float(c_cap[ci]) if ci < c_cap.size() else 0.0
					var at3 := mbase + cprod
					var pr3 := float(m_price[at3]) if at3 < m_price.size() else 0.0
					rb["b_build_capacity_units"] = float(rb["b_build_capacity_units"]) + ccap
					rb["b_build_capacity_value"] = float(rb["b_build_capacity_value"]) + ccap * pr3
					var bp3: Dictionary = (rb["b_products"] as Dictionary).get(pn2, _new_b_good())
					bp3["build_capacity_units"] = float(bp3["build_capacity_units"]) + ccap
					bp3["build_capacity_value"] = float(bp3["build_capacity_value"]) + ccap * pr3
					(rb["b_products"] as Dictionary)[pn2] = bp3
	# ESCALA §13.10/§13.11: alvo/realizado/carencia por nacao (metodo do core).
	if sim.has_method("get_basket_reanchor_info"):
		var info: Variant = sim.get_basket_reanchor_info()
		if info is Dictionary:
			var rows: Variant = (info as Dictionary).get("nations", {})
			if rows is Dictionary:
				# O metodo do core usa os nomes SEM o prefixo `basket_`;
				# o row da sonda usa o prefixo para nao colidir com `pop`.
				var mapping := {
					"basket_valid_cities": "valid_cities",
					"basket_no_data_cities": "no_data_cities",
					"basket_budget_capped_cities": "budget_capped_cities",
					"basket_food_share": "food_share",
					"basket_service_share": "service_share",
					"basket_food_spend": "food_spend",
					"basket_rent": "rent",
					"basket_budget": "budget",
					"basket_consumption_target": "consumption_target",
					"basket_consumption_realized": "consumption_realized",
					"basket_target": "basket_target",
					"basket_realized": "basket_realized",
					"basket_shortfall": "basket_shortfall",
					"basket_goods_target": "goods_target",
					"basket_goods_feasible": "goods_feasible",
					"basket_goods_realized": "goods_realized",
					"basket_shortfall_budget": "shortfall_budget",
					"basket_shortfall_offer": "shortfall_offer",
					"basket_service_target": "service_target",
					"basket_service_realized": "service_realized",
					"basket_shortfall_share": "shortfall_share",
				}
				for tag_b: Variant in (rows as Dictionary).keys():
					var tag_key := String(tag_b)
					if not totals.has(tag_key):
						continue
					var src: Dictionary = (rows as Dictionary)[tag_b]
					var dst: Dictionary = totals[tag_key]
					dst["basket_valid"] = bool(src.get("valid", false))
					for dst_key: String in mapping.keys():
						dst[dst_key] = float(src.get(
							mapping[dst_key], dst.get(dst_key, 0.0)))
	return totals


func _run() -> void:
	var t0 := Time.get_ticks_msec()
	var sim = _make_world()
	if sim == null:
		print("[escala] FALHA: mundo vazio")
		quit(1)
		return
	var report := {
		"generated": Time.get_datetime_string_from_system(true),
		"days": _days,
		"flags": "people+R1/R2/R3/R4+R6a + services_demand + informality_endogenous + underemployment + investment_endogenous + industry + service_tail_aggregate + r3_diag(leitura)",
		"b_goods_set": (B_GOODS as Dictionary).keys(),
		"nations": NATIONS,
		"day0": {},
		"dayN": {},
	}
	# §17.12 leva A: serie diaria realizada/capacidade + embarques por camada.
	var goods_flow: Array = []
	report["day0"] = _agg(sim)
	goods_flow.append(_goods_flow_row(sim, 0))
	report["day0_group_k_n"] = _group_medians(report["day0"])
	if sim.has_method("get_food_price_anchor_info"):
		var anchor_info: Variant = sim.get_food_price_anchor_info()
		report["food_price_anchor"] = anchor_info
		if anchor_info is Dictionary:
			print("[H5] ancora: enabled=%s fator=%.4f aplicado=%.4f solvencia=%.4f binding=%s" % [
				"1" if bool((anchor_info as Dictionary).get("enabled", false)) else "0",
				float((anchor_info as Dictionary).get("factor", 1.0)),
				float((anchor_info as Dictionary).get("applied", 1.0)),
				float((anchor_info as Dictionary).get("solvency", 0.0)),
				String((anchor_info as Dictionary).get("binding_nation", ""))])
	if sim.has_method("get_goods_seed_info"):
		var goods_info: Variant = sim.get_goods_seed_info()
		report["goods_seed"] = goods_info
		if goods_info is Dictionary:
			print("[G2] bens: icônicas=%.0f cauda=%.0f firmas=%.0f alvo=%.0f semente=%.0f" % [
				float((goods_info as Dictionary).get("icons", 0.0)),
				float((goods_info as Dictionary).get("aggregates", 0.0)),
				float((goods_info as Dictionary).get("firm_count", 0.0)),
				float((goods_info as Dictionary).get("target_value", 0.0)),
				float((goods_info as Dictionary).get("seed_value", 0.0))])
	var rework_state: Dictionary = sim.get_rework_params()
	if not bool(rework_state.get("day0_realistic", false)):
		print("[escala] FALHA: day0_realistic nao efetivou (combo incompleto?)")
		quit(1)
		return
	var usa0: Dictionary = report["day0"].get("USA", {})
	var nga0: Dictionary = report["day0"].get("NGA", {})
	if float(usa0.get("service_jobs_formal", 0.0)) <= 0.0 \
			or float(nga0.get("service_jobs_formal", 0.0)) <= 0.0:
		print("[escala] FALHA: seed nao publicou postos formais USA/NGA")
		quit(1)
		return
	for day in _days:
		sim.tick_day()
		goods_flow.append(_goods_flow_row(sim, day + 1))
		if (day + 1) % 30 == 0 or day + 1 == _days:
			print("[escala] dia %d" % (day + 1))
	report["dayN"] = _agg(sim)
	report["goods_flow"] = goods_flow
	report["dayN_group_k_n"] = _group_medians(report["dayN"])
	report["dayN_group_basket"] = _group_basket(report["dayN"])
	report["basket_reanchor_enabled"] = bool(
		(sim.get_rework_params() as Dictionary).get("basket_reanchor", false))
	report["wall_s"] = float(Time.get_ticks_msec() - t0) / 1000.0
	DirAccess.make_dir_recursive_absolute(_out.get_base_dir())
	var file := FileAccess.open(_out, FileAccess.WRITE)
	if file == null:
		print("[escala] FALHA ao escrever " + _out)
		quit(1)
		return
	file.store_string(JSON.stringify(report, "  "))
	file.close()
	print("[escala] OK " + _out)
	quit(0)
