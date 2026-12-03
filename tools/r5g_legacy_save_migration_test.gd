extends SceneTree

## R5g Leva 3 — migração de save legado com o flip dos defaults `people.*`.
##
## O jogo passou a nascer com o rework de pessoas LIGADO (`rework.json:people`).
## Um save escrito ANTES do flip (ou antes do R5) não traz os blocos
## `pop.cohorts`/`pop.employment`/`pop.education`; ao carregar com as flags ON
## o load precisa semear as coortes/escolaridade pelo caminho de migração, SEM
## re-semear o que o save já tem (marcadores `cohorts_ready`/`seeded`).
##
## Cobre, com o bloco `people` LIDO DO `rework.json` (o default do jogo):
##   1. Novo jogo nasce ON (coortes prontas depois do 1º dia).
##   2. Save v46 com as flags OFF (sem blocos `people.*`) carrega com ON:
##      semeia cidade e interior, roda 10 d sem violação e salva no formato novo.
##   3. Save pré-R5 (versão 45) carrega com ON e faz o mesmo.
##   4. Round-trip do save NOVO: recarregar devolve o documento bit a bit.
##   5. Sem re-semear: o save novo (com marcadores) carrega sem tocar nas células.
##   6. OFF explícito intacto: o mesmo save legado com `people.*=false` NÃO
##      semeia nada e continua sem os blocos (caminho legado preservado).
##
##   godot --headless --path . --script res://tools/r5g_legacy_save_migration_test.gd

const GeographyServiceScript := preload("res://core/economy/geography_service.gd")
const RegionDataScript := preload("res://core/economy/region_data.gd")

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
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
const LABOR_MARKET_PATH := "res://data/definitions/economy/labor_market_2026.json"
const REWORK_PATH := "res://data/definitions/economy/rework.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"

const DAYS_AFTER_MIGRATION := 10

var _failures: Array[String] = []


func _init() -> void:
	var on_block := _game_people_block()
	if on_block.is_empty():
		_fail("rework.json sem bloco `people`: o flip (default ON) nao entrou")
		_report()
		return
	# O flip so vale se TODAS as flags do R5 estiverem ON no default do jogo.
	for flag in ["cohorts", "maslow", "tfr", "employment", "education",
			"migration"]:
		if not bool(on_block.get(flag, false)):
			_fail("default do jogo com people.%s OFF" % flag)
	if String(on_block.get("education_seed", "")) != "barro_lee":
		_fail("default do jogo sem education_seed=barro_lee")

	var off_block := _off_people_block()

	# 1. Novo jogo nasce ON.
	var fresh := _make_world(on_block, true)
	_tick(fresh)
	_check_cohorts(fresh, "novo jogo ON")
	_check_edu_marker(fresh, "novo jogo ON")
	print("[mig] novo jogo ON: %d cidades com coortes prontas" \
		% _ready_cities(fresh))

	# 2. Save legado do caminho OFF (sem os blocos people.*, versao atual).
	var legacy_sim := _make_world({}, true)
	_tick(legacy_sim)
	var legacy_save: Dictionary = legacy_sim.to_dict()
	if int(legacy_save.get("version", 0)) < 46:
		_fail("binario abaixo do save v46: o teste pressupoe o formato atual")
	if _has_people_blocks(legacy_save):
		_fail("save OFF deveria continuar sem os blocos people.*")
	_migrate_and_check(legacy_save, on_block, "v46 OFF sem blocos", 46, true)

	# 3. Save pre-R5 (v45): o mesmo documento com a versao anterior.
	var v45_save: Dictionary = legacy_save.duplicate(true)
	v45_save["version"] = 45
	_migrate_and_check(v45_save, on_block, "v45 pre-R5", 46, true)

	# 4. OFF explicito continua intacto: sem semeadura e sem blocos novos.
	var off_target := _make_load_target(off_block)
	off_target.from_dict(legacy_save)
	if _has_people_blocks(off_target.to_dict()):
		_fail("OFF explicito semeou blocos people.* (caminho legado quebrado)")
	if _ready_cities(off_target) != 0:
		_fail("OFF explicito deixou coortes prontas")
	if int((off_target.to_dict() as Dictionary).get("version", 0)) \
			!= int(legacy_save.get("version", 0)):
		_fail("OFF explicito alterou a versao do save")
	print("[mig] OFF explicito: save legado carregado sem semear")

	_report()


## Carrega um save legado com o default ON, verifica a semeadura, roda 10 d,
## salva no formato novo e prova o round-trip bit-exato; depois recarrega o save
## NOVO (com marcadores) e exige que nada seja re-semeado.
func _migrate_and_check(legacy: Dictionary, on_block: Dictionary,
		label: String, expected_version: int, has_region: bool) -> void:
	var restored := _make_load_target(on_block)
	restored.from_dict(legacy)
	_check_cohorts(restored, label + " (load)")
	_check_edu_marker(restored, label + " (load)")
	if has_region and _ready_regions(restored) == 0:
		_fail("%s: interior sem coortes apos a migracao" % label)
	# Nao re-semear: o load do save migrado (que agora TEM marcadores) nao pode
	# mudar as celulas.
	var migrated: Dictionary = restored.to_dict()
	var cells_before := _cells_json(migrated)
	var again := _make_load_target(on_block)
	again.from_dict(migrated)
	if _cells_json(again.to_dict()) != cells_before:
		_fail("%s: load re-semeou celulas (marcadores ignorados)" % label)
	# 10 dias sem violacao de invariante.
	_run_days(restored, DAYS_AFTER_MIGRATION, label)
	var new_save: Dictionary = restored.to_dict()
	if int(new_save.get("version", 0)) != expected_version:
		_fail("%s: save novo com versao %d (esperado %d)" % [
			label, int(new_save.get("version", 0)), expected_version])
	if not _has_people_blocks(new_save):
		_fail("%s: save novo sem os blocos people.*" % label)
	# Round-trip bit-exato do save NOVO.
	var round := _make_load_target(on_block)
	round.from_dict(new_save)
	var reloaded_json := JSON.stringify(round.to_dict(), "", true, true)
	var saved_json := JSON.stringify(new_save, "", true, true)
	if reloaded_json != saved_json:
		_fail("%s: round-trip do save NOVO nao e bit-exato: %s" % [
			label, _first_diff(
				JSON.parse_string(saved_json), JSON.parse_string(reloaded_json),
				"save")])
	else:
		print("[mig] %s: 10 d sem violacao; save novo %d B; round-trip bit-exato" \
			% [label, saved_json.length()])


func _report() -> void:
	if _failures.is_empty():
		print("[mig] OK: novo jogo ON, save legado migra ON e round-trip do save novo e bit-exato.")
		quit(0)
	else:
		for failure in _failures:
			print("[mig] FALHA: " + failure)
		quit(1)


func _fail(message: String) -> void:
	_failures.append(message)


func _game_people_block() -> Dictionary:
	var rework := _load_dict(REWORK_PATH)
	var people: Variant = rework.get("people", {})
	if people is Dictionary:
		return (people as Dictionary).duplicate(true)
	return {}


func _off_people_block() -> Dictionary:
	return {
		"cohorts": false,
		"maslow": false,
		"tfr": false,
		"employment": false,
		"education": false,
		"migration": false,
	}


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


## Definicoes estaticas ANTES do mundo/load — a mesma ordem do boot do jogo
## (`core/economy/economy.gd`) para as cadeias e as definicoes do R5.
func _load_chains(sim) -> void:
	sim.set_goods(_load_array(GOODS_PATH))
	sim.set_recipes(_load_array(RECIPES_PATH))
	sim.set_needs(_load_dict(NEEDS_PATH))
	if sim.has_method("set_services"):
		sim.set_services(_load_dict(SERVICES_PATH))
	if sim.has_method("set_currencies"):
		sim.set_currencies(_load_dict(CURRENCIES_PATH))
	if sim.has_method("set_sector_employment"):
		sim.set_sector_employment(_load_dict(SECTOR_EMPLOYMENT_PATH))
	if sim.has_method("set_age_structure"):
		sim.set_age_structure(_load_dict(AGE_STRUCTURE_PATH))
	if sim.has_method("set_age_structure8"):
		sim.set_age_structure8(_load_dict(AGE_STRUCTURE_8_PATH))
	if sim.has_method("set_mortality_by_age8"):
		sim.set_mortality_by_age8(_load_dict(MORTALITY_BY_AGE_PATH))
	if sim.has_method("set_education_attainment"):
		sim.set_education_attainment(_load_dict(EDUCATION_ATTAINMENT_PATH))
	if sim.has_method("set_urban_trajectory"):
		sim.set_urban_trajectory(_load_dict(URBAN_TRAJECTORY_PATH))
	if sim.has_method("set_income_groups"):
		sim.set_income_groups(_load_dict(LABOR_MARKET_PATH))


func _make_load_target(people: Dictionary) -> Object:
	var sim = EconomySim.new()
	_load_chains(sim)
	if not people.is_empty() and sim.has_method("set_rework_params"):
		sim.set_rework_params({"people": people})
	return sim


## Mundo real (mesmas cidades/portos/construcoes do jogo) com o bloco `people`
## pedido — vazio = caminho OFF antigo (save sem os blocos).
func _make_world(people: Dictionary, with_urban: bool) -> Object:
	var sim = EconomySim.new()
	_load_chains(sim)
	if not people.is_empty() and sim.has_method("set_rework_params"):
		sim.set_rework_params({"people": people})
	var cities := _load_array(CITIES_PATH)
	var ports := _load_array(PORTS_PATH)
	var buildings := _load_array(BUILDINGS_PATH)
	RegionDataScript.attach(cities)
	sim.initialize_world(cities, ports, buildings)
	if with_urban and sim.has_method("set_urban"):
		sim.set_urban(
			_load_dict(URBAN_LAND_PATH),
			_load_dict(HOUSING_CITY_PATH),
			_load_dict(HOUSING_PATH),
			_load_dict(MUNICIPAL_FINANCE_PATH))
	return sim


func _tick(sim) -> Dictionary:
	sim.tick_and_publish()
	return sim.get_status()


func _run_days(sim, days: int, label: String) -> void:
	for day in days:
		var status: Dictionary = _tick(sim)
		var violations: Array = status.get("invariant_violations", [])
		if violations.size() > 0:
			_fail("%s: dia %d: invariante violado: %s" % [
				label, day + 1, String(violations[0])])
			return


func _cities(sim) -> Array:
	var save: Dictionary = sim.to_dict()
	var cities: Variant = save.get("cities", [])
	return cities if cities is Array else []


func _has_people_blocks(save: Dictionary) -> bool:
	for city: Variant in save.get("cities", []):
		if typeof(city) != TYPE_DICTIONARY:
			continue
		var pop: Variant = (city as Dictionary).get("pop", {})
		if pop is Dictionary and ((pop as Dictionary).has("cohorts")
				or (pop as Dictionary).has("education")):
			return true
	return false


func _ready_cities(sim) -> int:
	var count := 0
	for city: Variant in _cities(sim):
		var doc: Dictionary = city
		if not _is_populated(doc):
			continue
		var pop: Dictionary = doc.get("pop", {})
		if bool((pop.get("cohorts", {}) as Dictionary).get("ready", false)):
			count += 1
	return count


func _populated_cities(sim) -> int:
	var count := 0
	for city: Variant in _cities(sim):
		if _is_populated(city):
			count += 1
	return count


func _is_populated(city: Variant) -> bool:
	if typeof(city) != TYPE_DICTIONARY:
		return false
	var pop: Variant = (city as Dictionary).get("pop", {})
	if not (pop is Dictionary):
		return false
	return float((pop as Dictionary).get("population", 0.0)) > 0.0


## Pool com populacao 0 e' ausencia declarada: o nucleo nao cria celulas
## (`seed_pool_from_data`/`_from_legacy` saem com `cohorts_ready = false`).
func _ready_regions(sim) -> int:
	var count := 0
	for city: Variant in _cities(sim):
		var doc: Dictionary = city
		var region: Variant = doc.get("region", {})
		if not (region is Dictionary):
			continue
		var block: Variant = (region as Dictionary).get("cohorts", {})
		if not (block is Dictionary):
			continue
		if float((region as Dictionary).get("region_pop", 0.0)) <= 0.0:
			continue
		if bool((block as Dictionary).get("ready", false)):
			count += 1
	return count


func _cells_json(save: Dictionary) -> String:
	var cells: Array = []
	for city: Variant in save.get("cities", []):
		var pop: Variant = (city as Dictionary).get("pop", {})
		if pop is Dictionary:
			cells.append((pop as Dictionary).get("cohorts", {}))
	return JSON.stringify(cells, "", true, true)


func _check_cohorts(sim, label: String) -> void:
	var cities := _cities(sim)
	var expected := _populated_cities(sim)
	var ready := _ready_cities(sim)
	if cities.is_empty():
		_fail("%s: save sem cidades" % label)
		return
	if ready != expected:
		var missing: Array[String] = []
		for city: Variant in cities:
			var doc: Dictionary = city
			if not _is_populated(doc):
				continue
			var pop: Dictionary = doc.get("pop", {})
			if not bool((pop.get("cohorts", {}) as Dictionary).get(
					"ready", false)):
				missing.append(String(doc.get("id", "?")))
		_fail("%s: %d/%d cidades populadas com coortes prontas (faltam %s)" % [
			label, ready, expected, str(missing)])
	# Soma das celulas == populacao do pool (invariante do bloco `ready`).
	for city: Variant in cities:
		var doc: Dictionary = city
		var pop: Dictionary = doc.get("pop", {})
		var block: Dictionary = pop.get("cohorts", {})
		if block.is_empty() or not bool(block.get("ready", false)):
			continue
		var cells: Array = block.get("cells", [])
		var total := 0.0
		for base in range(0, cells.size(), 9):
			total += float(cells[base])
		var population := float(pop.get("population", 0.0))
		if absf(total - population) > 1e-9 * maxf(1.0, population):
			_fail("%s: %s soma das celulas %.9f != populacao %.9f" % [
				label, String(doc.get("id", "?")), total, population])
			return


func _check_edu_marker(sim, label: String) -> void:
	var sources := {}
	for city: Variant in _cities(sim):
		var doc: Dictionary = city
		if not _is_populated(doc):
			continue
		var pop: Dictionary = doc.get("pop", {})
		var education: Dictionary = pop.get("education", {})
		if not bool(education.get("seeded", false)):
			_fail("%s: %s sem o marcador de escolaridade semeada" % [
				label, String(doc.get("id", "?"))])
			return
		var source := String(education.get("source", "?"))
		sources[source] = int(sources.get(source, 0)) + 1
	print("[mig] %s: education_seed=%s" % [label, str(sources)])


## Primeiro campo divergente entre duas arvores (mesmo helper do round-trip).
func _first_diff(left: Variant, right: Variant, path: String) -> String:
	if typeof(left) != typeof(right):
		return "%s: tipo %d != %d" % [path, typeof(left), typeof(right)]
	if left is Dictionary:
		for key: Variant in left.keys():
			if not right.has(key):
				return "%s.%s: ausente no reload" % [path, String(key)]
			var diff := _first_diff(
				left[key], right[key], path + "." + String(key))
			if not diff.is_empty():
				return diff
		for key: Variant in right.keys():
			if not left.has(key):
				return "%s.%s: extra no reload" % [path, String(key)]
		return ""
	if left is Array:
		if left.size() != right.size():
			return "%s: tamanho %d != %d" % [path, left.size(), right.size()]
		for index in left.size():
			var diff := _first_diff(
				left[index], right[index], "%s[%d]" % [path, index])
			if not diff.is_empty():
				return diff
		return ""
	if left is float or right is float:
		if float(left) != float(right):
			return "%s: %.17g != %.17g" % [path, float(left), float(right)]
		return ""
	if left != right:
		return "%s: %s != %s" % [path, str(left), str(right)]
	return ""
