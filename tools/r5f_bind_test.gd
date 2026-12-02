extends SceneTree

## R5f -- guarda de regressao do bind e da carga do D2 (trajetoria de
## urbanizacao da WUP) e da guarda anti-silencio do boot.
##
## A licao do R5c: metodo definido no C++ sem `ClassDB::bind_method` faz o
## `has_method` do GDScript falhar e o arquivo nunca chega ao nucleo; a
## trajetoria cairia no mecanismo de utilidade em silencio. Este teste falha em
## milissegundos se o bind sumir.
##
## 1. `ClassDB.class_get_method_list("EconomySim")` tem
##    `set_urban_trajectory`, `get_urban_trajectory_info` e
##    `get_migration_trajectory_info`.
## 2. Arquivo versionado: 179 nacoes, base 2026, ultimo ano 2050.
## 3. Dicionario vazio/ano-base errado/tipo invalido nao quebra e nao inventa
##    nacao (a serie que nao fecha e' descartada, nunca extrapolada).
## 4. Guarda anti-silencio do boot (`Economy.migration_boot_status`): com
##    migration ON, D2 vazio/ausente/sem fonte WUP/base != 2026 produzem erro
##    visivel; com o arquivo valido nao ha erro; OFF permanece silencioso.
## 5. `people.migration` sem coortes cai para OFF com nota (o fluxo e' por
##    celula; nao ha caminho de coorte sem celulas).
##
## Uso: godot --headless --path . --script res://tools/r5f_bind_test.gd

const EconomyScript := preload("res://core/economy/economy.gd")
const URBAN_TRAJECTORY_PATH := \
	"res://data/definitions/population/urban_trajectory_wup.json"
const EXPECTED_NATIONS := 179
const EXPECTED_BASE_YEAR := 2026
const EXPECTED_LAST_YEAR := 2050

var _failures: Array[String] = []


func _init() -> void:
	_check(ClassDB.class_exists("EconomySim"),
		"ClassDB sem EconomySim (extensao nao carregada)")
	if _failures.is_empty():
		_check_binds()
		_check_load()
		_check_boot_guard()
		_check_cohorts_requirement()
	if _failures.is_empty():
		print(("[r5f-bind] OK: bind do D2 presente; %d nacoes, base %d, "
			+ "ultimo ano %d.") % [EXPECTED_NATIONS, EXPECTED_BASE_YEAR,
			EXPECTED_LAST_YEAR])
		quit(0)
	else:
		for failure in _failures:
			printerr("[r5f-bind] FALHA: %s" % failure)
		quit(1)


func _check(condition: bool, message: String) -> void:
	if not condition:
		_failures.append(message)


func _check_binds() -> void:
	var names: Array[String] = []
	for method: Dictionary in ClassDB.class_get_method_list("EconomySim", true):
		names.append(String(method.get("name", "")))
	for expected: String in ["set_urban_trajectory",
			"get_urban_trajectory_info", "get_migration_trajectory_info"]:
		_check(names.has(expected),
			"%s SEM ClassDB::bind_method (D2 desligado)" % expected)


func _load_json(path: String) -> Dictionary:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return {}
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_DICTIONARY else {}


func _make_migration_sim() -> Object:
	var sim: Object = EconomySim.new()
	sim.set_rework_params({"people": {
		"cohorts": true, "migration": true}})
	return sim


func _check_load() -> void:
	var data := _load_json(URBAN_TRAJECTORY_PATH)
	var nations := Dictionary(data.get("nations", {}))
	_check(nations.size() == EXPECTED_NATIONS,
		"arquivo D2 nao tem %d nacoes (tem %d)"
			% [EXPECTED_NATIONS, nations.size()])
	_check(int(data.get("base_year", 0)) == EXPECTED_BASE_YEAR,
		"arquivo D2 sem base_year=%d" % EXPECTED_BASE_YEAR)
	_check(int(data.get("last_year", 0)) == EXPECTED_LAST_YEAR,
		"arquivo D2 sem last_year=%d" % EXPECTED_LAST_YEAR)
	var sim: Object = EconomySim.new()
	if not sim.has_method("set_urban_trajectory"):
		_failures.append("EconomySim sem set_urban_trajectory")
		return
	sim.set_urban_trajectory(data)
	var info: Variant = sim.get_urban_trajectory_info()
	_check(info is Dictionary,
		"get_urban_trajectory_info nao devolveu Dictionary")
	if info is Dictionary:
		var loaded := int((info as Dictionary).get("nations", 0))
		_check(loaded == EXPECTED_NATIONS,
			"D2 carregou %d/%d nacoes" % [loaded, EXPECTED_NATIONS])
		_check(int((info as Dictionary).get("base_year", 0))
			== EXPECTED_BASE_YEAR, "base_year da carga != %d"
			% EXPECTED_BASE_YEAR)
		_check(int((info as Dictionary).get("last_year", 0))
			== EXPECTED_LAST_YEAR, "last_year da carga != %d"
			% EXPECTED_LAST_YEAR)
		_check(String((info as Dictionary).get("status", "")) == "ok",
			"status da carga valida deveria ser ok")
		_check(not bool((info as Dictionary).get("migration", true)),
			"migration sem a flag deveria ficar OFF")
	# Dicionario vazio: nao quebra e nao inventa nacao.
	var empty := EconomySim.new()
	empty.set_urban_trajectory({})
	var empty_info: Variant = empty.get_urban_trajectory_info()
	if empty_info is Dictionary:
		_check(int((empty_info as Dictionary).get("nations", -1)) == 0,
			"dicionario vazio deveria deixar urban_trajectories em 0")
		_check(String((empty_info as Dictionary).get("status", ""))
			== "missing", "info vazia deveria publicar status=missing")
	else:
		_failures.append("info vazia nao devolveu Dictionary")
	# Ano-base errado: a serie inteira e' descartada (sem extrapolar 2026).
	# O arquivo repete `base_year` em cada nacao; o fixture muda os dois niveis.
	var wrong_base := data.duplicate(true)
	wrong_base["base_year"] = 2025
	var wrong_nations: Dictionary = wrong_base.get("nations", {})
	for tag: Variant in wrong_nations.keys():
		var row: Dictionary = wrong_nations[tag]
		row["base_year"] = 2025
	var wrong_sim := EconomySim.new()
	wrong_sim.set_urban_trajectory(wrong_base)
	var wrong_info: Variant = wrong_sim.get_urban_trajectory_info()
	if wrong_info is Dictionary:
		_check(int((wrong_info as Dictionary).get("nations", -1)) == 0,
			"base 2025 deveria descartar a serie (carregou %d)"
			% int((wrong_info as Dictionary).get("nations", -1)))
		_check(String((wrong_info as Dictionary).get("status", ""))
			== "missing", "base errada deveria publicar status=missing")
	else:
		_failures.append("info com base errada nao devolveu Dictionary")
	# Tipo invalido no setter nao pode derrubar o processo.
	empty.set_urban_trajectory("invalido")


func _errors_of(status: Dictionary) -> PackedStringArray:
	return status.get("errors", PackedStringArray())


func _check_boot_guard() -> void:
	var data := _load_json(URBAN_TRAJECTORY_PATH)
	# 1. D2 valido + migration ON: nenhum erro.
	var valid_sim := _make_migration_sim()
	valid_sim.set_urban_trajectory(data)
	var valid: Dictionary = EconomyScript.migration_boot_status(valid_sim, data)
	_check(bool(valid.get("enabled", false)),
		"guarda: migration deveria estar ON no braco valido")
	_check(_errors_of(valid).is_empty(),
		"guarda: D2 valido nao deveria gerar erro (%s)" % str(_errors_of(valid)))
	_check(int(valid.get("loaded", -1)) == EXPECTED_NATIONS,
		"guarda: D2 valido carregou %d/%d" % [
			int(valid.get("loaded", -1)), EXPECTED_NATIONS])
	_check(bool(valid.get("source_ok", false)),
		"guarda: D2 valido deveria reconhecer a fonte WUP")
	# 2. D2 vazio: erro visivel (nunca status=missing mudo).
	var empty_sim := _make_migration_sim()
	empty_sim.set_urban_trajectory({})
	var empty_status: Dictionary = EconomyScript.migration_boot_status(
		empty_sim, {})
	_check(not _errors_of(empty_status).is_empty(),
		"guarda: D2 vazio com migration ON deveria gerar erro visivel")
	_check(String(empty_status.get("status", "")) == "missing",
		"guarda: D2 vazio deveria publicar status=missing")
	# 3. D2 sem a fonte declarada: erro visivel.
	var no_source: Dictionary = data.duplicate(true)
	no_source.erase("source")
	var no_source_sim := _make_migration_sim()
	no_source_sim.set_urban_trajectory(no_source)
	var no_source_status: Dictionary = EconomyScript.migration_boot_status(
		no_source_sim, no_source)
	_check(not bool(no_source_status.get("source_ok", true)),
		"guarda: D2 sem source deveria marcar source_ok=false")
	_check(not _errors_of(no_source_status).is_empty(),
		"guarda: D2 sem fonte WUP deveria gerar erro visivel")
	# 4. Ano-base diferente de 2026: erro visivel.
	var wrong_base: Dictionary = data.duplicate(true)
	wrong_base["base_year"] = 2025
	var wrong_nations: Dictionary = wrong_base.get("nations", {})
	for tag: Variant in wrong_nations.keys():
		var row: Dictionary = wrong_nations[tag]
		row["base_year"] = 2025
	var wrong_sim := _make_migration_sim()
	wrong_sim.set_urban_trajectory(wrong_base)
	var wrong_status: Dictionary = EconomyScript.migration_boot_status(
		wrong_sim, wrong_base)
	_check(int(wrong_status.get("base_year", 0)) != EXPECTED_BASE_YEAR,
		"guarda: base 2025 deveria aparecer como base errada")
	_check(not _errors_of(wrong_status).is_empty(),
		"guarda: base != 2026 com migration ON deveria gerar erro")
	# 5. OFF continua silencioso (o caminho legado e' valido).
	var off_sim: Object = EconomySim.new()
	off_sim.set_rework_params({"people": {"cohorts": true}})
	off_sim.set_urban_trajectory({})
	var off_status: Dictionary = EconomyScript.migration_boot_status(
		off_sim, {})
	_check(not bool(off_status.get("enabled", true)),
		"guarda: migration OFF deveria ficar disabled")
	_check(_errors_of(off_status).is_empty(),
		"guarda: migration OFF nao deveria gerar erro")


## R5f: `people.migration` sem `people.cohorts` e' forcado OFF com nota; o
## fluxo por trajetoria move pessoas nas celulas.
func _check_cohorts_requirement() -> void:
	var sim: Object = EconomySim.new()
	sim.set_rework_params({"people": {"migration": true}})
	var params: Variant = sim.get_rework_params()
	if not (params is Dictionary):
		_failures.append("get_rework_params nao devolveu Dictionary")
		return
	var people: Variant = (params as Dictionary).get("people", {})
	if not (people is Dictionary):
		_failures.append("get_rework_params.people nao devolveu Dictionary")
		return
	_check(not bool((people as Dictionary).get("migration", true)),
		"people.migration sem coortes deveria cair para OFF")
