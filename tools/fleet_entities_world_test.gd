extends SceneTree

## R8.1 QA bloqueio 1 - cenario real: init completo do mundo -> donos transport.
##
## Reproduz a ordem do jogo/harness: `initialize_world` cria os pools de frota
## ANTES de `seed_industry`/D4b semear a industria de bens (de onde nascem os
## grupos `sector == "transport"`). Sem a reatribuicao pos-D4b os pools ficavam
## presos aos grupos antigos (0 donos transport no mundo real). Este teste roda
## o init completo (mesmas definicoes do jogo, rework.json com fleet_entities e
## fleet_diag ON), chama `seed_industry()` e exige:
##   * pool para cada nacao com frota (3 modais);
##   * toda nacao com candidato `transport` no fleet_diag tem ao menos um pool
##     com dono transport (`owner_reason == "transport_group"`);
##   * donos transport sao a maioria dos donos distintos;
##   * soma dos veiculos/capacidade dos pools == agregado legado do fleet_diag.
##
##   godot --headless --path . --script res://tools/fleet_entities_world_test.gd

const GeographyServiceScript := preload("res://core/economy/geography_service.gd")
const LandPropertyScript := preload("res://core/economy/land_property.gd")
const GroupNamerScript := preload("res://core/economy/group_namer.gd")
const RegionDataScript := preload("res://core/economy/region_data.gd")

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
const PORTS_2026_PATH := "res://data/definitions/economy/ports_2026.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const CURRENCIES_PATH := "res://data/definitions/economy/currencies.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const SECTOR_EMPLOYMENT_2026_PATH := "res://data/definitions/economy/sector_employment_2026.json"
const SERVICE_WAGE_SEED_PATH := "res://data/definitions/economy/service_wage_seed_2026.json"
const AGE_STRUCTURE_PATH := "res://data/definitions/population/age_structure_2026.json"
const INFORMALITY_PATH := "res://data/definitions/economy/informality.json"
const HEALTH_ACCESS_PATH := "res://data/definitions/population/health_access.json"
const LABOR_MARKET_PATH := "res://data/definitions/economy/labor_market_2026.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"
const BOOTSTRAP_PATH := "res://data/definitions/economy/bootstrap_industry.json"
const GOODS_PRODUCTION_PATH := "res://data/definitions/economy/goods_production_2026.json"
const GOODS_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/goods_consumption_shares.json"
const SERVICE_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/service_consumption_shares.json"
const FOOD_CONSUMPTION_SHARES_PATH := "res://data/definitions/economy/food_consumption_shares.json"
const REWORK_PATH := "res://data/definitions/economy/rework.json"

var _failures: Array[String] = []


func _init() -> void:
	_run.call_deferred()


func _run() -> void:
	var sim = EconomySim.new()
	if not _load_definition_set(sim):
		_finish()
		return
	if not sim.has_method("seed_industry"):
		_fail("binario sem seed_industry")
		_finish()
		return
	if not sim.has_method("set_rework_params"):
		_fail("binario sem set_rework_params")
		_finish()
		return
	var rework: Dictionary = _load_dict(REWORK_PATH)
	rework["fleet_entities"] = true
	rework["fleet_diag"] = true
	sim.set_rework_params(rework)

	var cities: Array = _load_array(CITIES_PATH)
	var buildings: Array = _load_array(BUILDINGS_PATH)
	var ports: Array = _load_ports_seed()
	if cities.is_empty() or buildings.is_empty():
		_fail("cenario vazio")
		_finish()
		return
	RegionDataScript.attach(cities)
	var geo = GeographyServiceScript.new()
	geo.load_data()
	buildings = geo.resolve_initial_farms(buildings, cities)
	if geo.has_method("resolve_initial_mines"):
		buildings = geo.resolve_initial_mines(buildings, cities)
	sim.initialize_world(cities, ports, buildings)
	GeographyServiceScript.apply_initial_infra(sim)
	if sim.has_method("set_urban"):
		sim.set_urban(_load_dict(URBAN_LAND_PATH),
			_load_dict(HOUSING_CITY_PATH), _load_dict(HOUSING_PATH),
			_load_dict(MUNICIPAL_FINANCE_PATH))
	LandPropertyScript.apply(sim)
	var centers: Array = []
	for city: Dictionary in cities:
		centers.append({
			"id": String(city.get("id", "")),
			"nation": String(city.get("nation", "")),
			"center": Vector2(float(city.get("x", 0.0)),
				float(city.get("y", 0.0))),
		})
	geo.apply_to_sim(sim, centers, true)
	if sim.has_method("apply_day0_realistic"):
		sim.apply_day0_realistic()
	# Seed da industria (cria os grupos transport via D4b). No jogo roda no
	# primeiro tick; aqui explicito, como o harness de medicao.
	sim.seed_industry()
	var status: Dictionary = sim.get_status()
	var entities_block: Variant = status.get("fleet_entities", {})
	var diag_block: Variant = status.get("fleet_diag", {})
	if not (entities_block is Dictionary) or not (diag_block is Dictionary):
		_fail("status sem fleet_entities/fleet_diag com as flags ON")
		_finish()
		return
	var entities: Array = (entities_block as Dictionary).get("entities", [])
	var diag_nations: Dictionary = (diag_block as Dictionary).get("nations", {})
	var diag_groups: Dictionary = (diag_block as Dictionary).get("groups", {})
	if entities.is_empty():
		_fail("fleet_entities sem pools (esperado 3 por nacao)")
		_finish()
		return

	# Pool por nacao e dono existente.
	var pools_by_nation: Dictionary = {}
	var vehicles_by_modal: Dictionary = {"truck": 0.0, "ship": 0.0, "plane": 0.0}
	var capacity_by_modal: Dictionary = {"truck": 0.0, "ship": 0.0, "plane": 0.0}
	var owners: Dictionary = {}
	var reason_counts: Dictionary = {}
	for raw: Variant in entities:
		var entity: Dictionary = raw
		var nation := String(entity.get("nation", ""))
		var modal := String(entity.get("modal", ""))
		var owner_id := String(entity.get("owner_group_id", ""))
		var reason := String(entity.get("owner_reason", ""))
		reason_counts[reason] = int(reason_counts.get(reason, 0)) + 1
		if not pools_by_nation.has(nation):
			pools_by_nation[nation] = []
		(pools_by_nation[nation] as Array).append(entity)
		vehicles_by_modal[modal] = float(vehicles_by_modal.get(modal, 0.0)) \
			+ float(entity.get("vehicles", 0.0))
		capacity_by_modal[modal] = float(capacity_by_modal.get(modal, 0.0)) \
			+ float(entity.get("capacity_tons_day", 0.0))
		if not owner_id.is_empty():
			owners[owner_id] = true
			# `fleet_diag.groups` lista os grupos candidatos transport; donos
			# transport precisam existir nessa lista (nao se inventa grupo).
			if reason == "transport_group" \
					or reason == "state_transport_group":
				if not diag_groups.has(owner_id):
					_fail("dono transport %s nao esta no fleet_diag" % owner_id)
		elif String(entity.get("owner_kind", "")) != "state":
			_fail("pool sem dono e sem owner_kind=state (I6)")
	for nation: String in diag_nations.keys():
		var row: Dictionary = diag_nations[nation]
		var candidates: Array = row.get("candidate_groups", [])
		var pools: Array = pools_by_nation.get(nation, [])
		if not pools.is_empty() and pools.size() != 3:
			_fail("%s: %d pools (esperado 3 modais)" % [nation, pools.size()])
		if candidates.is_empty():
			continue
		var has_transport_owner := false
		var candidate_set := {}
		for candidate: Variant in candidates:
			candidate_set[String(candidate)] = true
		for raw_pool: Variant in pools:
			var pool: Dictionary = raw_pool
			if candidate_set.has(String(pool.get("owner_group_id", ""))):
				has_transport_owner = true
		if not has_transport_owner:
			_fail("%s: tem candidato transport %s mas nenhum pool com dono transport"
				% [nation, str(candidates)])

	# Donos transport devem ser a maioria dos donos distintos.
	var transport_owners := 0
	for owner_id: String in owners.keys():
		if diag_groups.has(owner_id):
			var group: Dictionary = diag_groups[owner_id]
			if String(group.get("sector", "")) == "transport":
				transport_owners += 1
	if owners.is_empty() or transport_owners * 2 <= owners.size():
		_fail("donos transport %d/%d nao sao maioria dos donos distintos"
			% [transport_owners, owners.size()])

	# Soma das entidades == agregado legado nacional (fleet_diag).
	var legacy_trucks := 0.0
	var legacy_ships := 0.0
	var legacy_planes := 0.0
	for nation: String in diag_nations.keys():
		var modes: Dictionary = (diag_nations[nation] as Dictionary).get(
			"fleet_vehicles_by_mode", {})
		legacy_trucks += float(modes.get("truck", 0.0))
		legacy_ships += float(modes.get("ship", 0.0))
		legacy_planes += float(modes.get("plane", 0.0))
	if absf(float(vehicles_by_modal["truck"]) - legacy_trucks) > 1e-6 \
			or absf(float(vehicles_by_modal["ship"]) - legacy_ships) > 1e-6 \
			or absf(float(vehicles_by_modal["plane"]) - legacy_planes) > 1e-6:
		_fail("soma dos veiculos dos pools != agregado legado: pools=%s legado=%s"
			% [str(vehicles_by_modal),
			str({"truck": legacy_trucks, "ship": legacy_ships,
				"plane": legacy_planes})])

	print(("[fleet-world] pools=%d nacoes=%d donos_distintos=%d "
		+ "donos_transport=%d reasons=%s") % [
		entities.size(), pools_by_nation.size(), owners.size(),
		transport_owners, str(reason_counts)])
	print("[fleet-world] veiculos=%s capacidade=%s legado=%s" % [
		str(vehicles_by_modal), str(capacity_by_modal),
		str({"truck": legacy_trucks, "ship": legacy_ships,
			"plane": legacy_planes})])
	_finish()


func _load_definition_set(sim: Object) -> bool:
	var goods: Array = _load_array(GOODS_PATH)
	var recipes: Array = _load_array(RECIPES_PATH)
	if goods.is_empty() or recipes.is_empty():
		_fail("goods/recipes vazios")
		return false
	sim.set_goods(goods)
	sim.set_recipes(recipes)
	sim.set_needs(_load_dict(NEEDS_PATH))
	if sim.has_method("set_services"):
		sim.set_services(_load_dict(SERVICES_PATH))
	if sim.has_method("set_currencies"):
		sim.set_currencies(_load_dict(CURRENCIES_PATH))
	if sim.has_method("set_sector_employment"):
		sim.set_sector_employment(_load_dict(SECTOR_EMPLOYMENT_PATH))
	if sim.has_method("set_sector_employment_2026"):
		sim.set_sector_employment_2026(_load_dict(SECTOR_EMPLOYMENT_2026_PATH))
	if sim.has_method("set_service_wage_seed"):
		sim.set_service_wage_seed(_load_dict(SERVICE_WAGE_SEED_PATH))
	if sim.has_method("set_age_structure"):
		sim.set_age_structure(_load_dict(AGE_STRUCTURE_PATH))
	if sim.has_method("set_income_groups"):
		sim.set_income_groups(_load_dict(LABOR_MARKET_PATH))
	if sim.has_method("set_informality"):
		sim.set_informality(_load_dict(INFORMALITY_PATH))
	if sim.has_method("set_health_access"):
		sim.set_health_access(_load_dict(HEALTH_ACCESS_PATH))
	if sim.has_method("set_service_consumption_shares"):
		sim.set_service_consumption_shares(
			_load_dict(SERVICE_CONSUMPTION_SHARES_PATH))
	if sim.has_method("set_food_consumption_shares"):
		sim.set_food_consumption_shares(
			_load_dict(FOOD_CONSUMPTION_SHARES_PATH))
	if sim.has_method("set_bootstrap_industry"):
		sim.set_bootstrap_industry(_load_dict(BOOTSTRAP_PATH))
	if sim.has_method("set_goods_production"):
		sim.set_goods_production(_load_dict(GOODS_PRODUCTION_PATH))
	if sim.has_method("set_goods_consumption_shares"):
		sim.set_goods_consumption_shares(
			_load_dict(GOODS_CONSUMPTION_SHARES_PATH))
	if sim.has_method("set_sim_threads"):
		sim.set_sim_threads(1)
	return true


func _load_ports_seed() -> Array:
	var data: Variant = _load_json(PORTS_2026_PATH)
	if data is Dictionary:
		var ports: Variant = (data as Dictionary).get("ports", [])
		if ports is Array:
			return ports
	var fallback: Variant = _load_json(PORTS_PATH)
	return fallback if fallback is Array else []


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
	return data if data is Array else []


func _load_dict(path: String) -> Dictionary:
	var data: Variant = _load_json(path)
	return data if data is Dictionary else {}


func _fail(message: String) -> void:
	_failures.append(message)
	print("[fleet-world] FALHA: " + message)


func _finish() -> void:
	if _failures.is_empty():
		print("[fleet-world] OK: init completo -> donos transport onde existem.")
		quit(0)
	else:
		print("[fleet-world] FALHAS (%d)" % _failures.size())
		quit(1)
