extends SceneTree

## R5c (fix do QA bloqueante) -- o D6 tem de estar LIGADO.
##
## O QA do R5c achou `set_mortality_by_age8` definido no C++ mas SEM
## `ClassDB::bind_method`: o `has_method` do GDScript era falso, o arquivo
## `mortality_by_age_2026.json` nunca era carregado e o split de mortes/o e0
## caiam na duplicacao em silencio. Este teste e' o guarda de regressao do
## bind: se alguem remover o `bind_method`, ele falha em milissegundos.
##
## 1. `ClassDB.class_get_method_list("EconomySim")` tem `set_mortality_by_age8`
##    e `get_mortality_by_age8_info`.
## 2. Economia vazia + arquivo real: 179 nacoes carregadas (o dado versionado).
## 3. Dicionario vazio nao quebra e devolve 0 (sem inventar nacao).
##
## Uso: godot --headless --path . --script res://tools/r5c_bind_test.gd

const MORTALITY_BY_AGE_PATH := \
	"res://data/definitions/population/mortality_by_age_2026.json"
const EXPECTED_NATIONS := 179

var _failures: Array[String] = []


func _init() -> void:
	_check(ClassDB.class_exists("EconomySim"),
		"ClassDB sem EconomySim (extensao nao carregada)")
	if _failures.is_empty():
		_check_binds()
		_check_load()
	if _failures.is_empty():
		print("[r5c-bind] OK: bind do D6 presente e %d nacoes carregadas."
			% EXPECTED_NATIONS)
		quit(0)
	else:
		for failure in _failures:
			printerr("[r5c-bind] FALHA: %s" % failure)
		quit(1)


func _check(condition: bool, message: String) -> void:
	if not condition:
		_failures.append(message)


func _check_binds() -> void:
	var names: Array[String] = []
	for method: Dictionary in ClassDB.class_get_method_list("EconomySim", true):
		names.append(String(method.get("name", "")))
	_check(names.has("set_mortality_by_age8"),
		"set_mortality_by_age8 SEM ClassDB::bind_method (D6 desligado)")
	_check(names.has("get_mortality_by_age8_info"),
		"get_mortality_by_age8_info SEM ClassDB::bind_method")


func _load_json(path: String) -> Dictionary:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return {}
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_DICTIONARY else {}


func _check_load() -> void:
	var data := _load_json(MORTALITY_BY_AGE_PATH)
	_check(Dictionary(data.get("nations", {})).size() == EXPECTED_NATIONS,
		"arquivo D6 nao tem %d nacoes" % EXPECTED_NATIONS)
	var sim: Object = EconomySim.new()
	if not sim.has_method("get_mortality_by_age8_info"):
		_failures.append("EconomySim sem get_mortality_by_age8_info")
		return
	sim.set_mortality_by_age8(data)
	var info: Variant = sim.get_mortality_by_age8_info()
	_check(info is Dictionary, "get_mortality_by_age8_info nao devolveu Dictionary")
	if info is Dictionary:
		var loaded := int((info as Dictionary).get("nations", 0))
		_check(loaded == EXPECTED_NATIONS,
			"D6 carregou %d/%d nacoes" % [loaded, EXPECTED_NATIONS])
	# Dicionario vazio: nao quebra e nao inventa nacao.
	var empty := EconomySim.new()
	empty.set_mortality_by_age8({})
	var empty_info: Variant = empty.get_mortality_by_age8_info()
	if empty_info is Dictionary:
		_check(int((empty_info as Dictionary).get("nations", -1)) == 0,
			"dicionario vazio deveria deixar mortality8 em 0")
	else:
		_failures.append("info vazia nao devolveu Dictionary")
	# Tipo invalido no setter nao pode derrubar o processo.
	empty.set_mortality_by_age8("invalido")
