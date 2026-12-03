extends SceneTree

## R5e -- guarda de regressao do bind e da carga do D1 (escolaridade).
##
## A licao do R5c: metodo definido no C++ sem `ClassDB::bind_method` faz o
## `has_method` do GDScript falhar e o arquivo nunca chega ao nucleo; a
## escolaridade cairia em no_data em silencio. Este teste falha em
## milissegundos se o bind sumir.
##
## 1. `ClassDB.class_get_method_list("EconomySim")` tem
##    `set_education_attainment` e `get_education_attainment_info`.
## 2. Arquivo versionado: 140 nacoes com dado, ano 2010, 39 em no_data.
## 3. Com a estrutura de 8 faixas carregada, `missing = 179 - 140`.
## 4. Dicionario vazio/tipo invalido nao quebra e nao inventa nacao.
## 5. Guarda anti-silencio do boot (`Economy.education_boot_status`): com
##    education ON, D1 vazio/ausente/sem fonte Barro-Lee/seed errado produzem
##    erro visivel; com o arquivo valido nao ha erro; OFF permanece silencioso.
##
## Uso: godot --headless --path . --script res://tools/r5e_bind_test.gd

const EconomyScript := preload("res://core/economy/economy.gd")
const EDUCATION_ATTAINMENT_PATH := \
	"res://data/definitions/population/education_attainment.json"
const AGE_STRUCTURE_8_PATH := \
	"res://data/definitions/population/age_structure_8bands_2026.json"
const EXPECTED_NATIONS := 140
const EXPECTED_NO_DATA := 39
const EXPECTED_YEAR := 2010

var _failures: Array[String] = []


func _init() -> void:
	_check(ClassDB.class_exists("EconomySim"),
		"ClassDB sem EconomySim (extensao nao carregada)")
	if _failures.is_empty():
		_check_binds()
		_check_load()
		_check_boot_guard()
	if _failures.is_empty():
		print("[r5e-bind] OK: bind do D1 presente; %d nacoes, %d no_data, ano %d."
			% [EXPECTED_NATIONS, EXPECTED_NO_DATA, EXPECTED_YEAR])
		quit(0)
	else:
		for failure in _failures:
			printerr("[r5e-bind] FALHA: %s" % failure)
		quit(1)


func _check(condition: bool, message: String) -> void:
	if not condition:
		_failures.append(message)


func _check_binds() -> void:
	var names: Array[String] = []
	for method: Dictionary in ClassDB.class_get_method_list("EconomySim", true):
		names.append(String(method.get("name", "")))
	_check(names.has("set_education_attainment"),
		"set_education_attainment SEM ClassDB::bind_method (D1 desligado)")
	_check(names.has("get_education_attainment_info"),
		"get_education_attainment_info SEM ClassDB::bind_method")


func _load_json(path: String) -> Dictionary:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return {}
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_DICTIONARY else {}


func _check_load() -> void:
	var data := _load_json(EDUCATION_ATTAINMENT_PATH)
	var nations := Dictionary(data.get("nations", {}))
	_check(nations.size() == EXPECTED_NATIONS,
		"arquivo D1 nao tem %d nacoes (tem %d)"
			% [EXPECTED_NATIONS, nations.size()])
	_check(int(Dictionary(data.get("coverage", {})).get(
		"nations_no_data", -1)) == EXPECTED_NO_DATA,
		"coverage.nations_no_data != %d" % EXPECTED_NO_DATA)
	var sim: Object = EconomySim.new()
	if not sim.has_method("set_education_attainment"):
		_failures.append("EconomySim sem set_education_attainment")
		return
	# Estrutura de 8 faixas antes: a comparacao "partial" usa 179 nacoes.
	if sim.has_method("set_age_structure8"):
		sim.set_age_structure8(_load_json(AGE_STRUCTURE_8_PATH))
	sim.set_education_attainment(data)
	var info: Variant = sim.get_education_attainment_info()
	_check(info is Dictionary,
		"get_education_attainment_info nao devolveu Dictionary")
	if info is Dictionary:
		var loaded := int((info as Dictionary).get("nations", 0))
		_check(loaded == EXPECTED_NATIONS,
			"D1 carregou %d/%d nacoes" % [loaded, EXPECTED_NATIONS])
		_check(int((info as Dictionary).get("seed_year", 0)) == EXPECTED_YEAR,
			"ano da semente != %d" % EXPECTED_YEAR)
		_check(int((info as Dictionary).get("missing", -1)) == EXPECTED_NO_DATA,
			"missing != %d" % EXPECTED_NO_DATA)
		_check(String((info as Dictionary).get("status", "")) == "partial",
			"status deveria ser partial com 39 nacoes sem dado")
	# Dicionario vazio: nao quebra e nao inventa nacao.
	var empty := EconomySim.new()
	empty.set_education_attainment({})
	var empty_info: Variant = empty.get_education_attainment_info()
	if empty_info is Dictionary:
		_check(int((empty_info as Dictionary).get("nations", -1)) == 0,
			"dicionario vazio deveria deixar education_attainments em 0")
		_check(String((empty_info as Dictionary).get("status", "")) == "missing",
			"info vazia deveria publicar status=missing")
	else:
		_failures.append("info vazia nao devolveu Dictionary")
	# Tipo invalido no setter nao pode derrubar o processo.
	empty.set_education_attainment("invalido")


func _make_edu_sim(seed: String) -> Object:
	var sim: Object = EconomySim.new()
	sim.set_rework_params({"people": {
		"cohorts": true, "education": true, "education_seed": seed}})
	return sim


func _errors_of(status: Dictionary) -> PackedStringArray:
	return status.get("errors", PackedStringArray())


## Guarda anti-silencio do boot (R5e-QA): o contrato e' o mesmo do R5c do D6.
func _check_boot_guard() -> void:
	var data := _load_json(EDUCATION_ATTAINMENT_PATH)
	# 1. D1 valido + seed barro_lee: nenhum erro.
	var valid_sim := _make_edu_sim("barro_lee")
	valid_sim.set_education_attainment(data)
	var valid: Dictionary = EconomyScript.education_boot_status(valid_sim, data)
	_check(bool(valid.get("enabled", false)),
		"guarda: education deveria estar ON no braco valido")
	_check(_errors_of(valid).is_empty(),
		"guarda: D1 valido nao deveria gerar erro (%s)" % str(_errors_of(valid)))
	_check(int(valid.get("loaded", -1)) == EXPECTED_NATIONS,
		"guarda: D1 valido carregou %d/%d" % [
			int(valid.get("loaded", -1)), EXPECTED_NATIONS])
	# 2. D1 vazio: erro visivel (nunca status=missing mudo).
	var empty_sim := _make_edu_sim("barro_lee")
	empty_sim.set_education_attainment({})
	var empty_status: Dictionary = EconomyScript.education_boot_status(
		empty_sim, {})
	_check(not _errors_of(empty_status).is_empty(),
		"guarda: D1 vazio com education ON deveria gerar erro visivel")
	_check(String(empty_status.get("status", "")) == "missing",
		"guarda: D1 vazio deveria publicar status=missing")
	# 3. D1 sem a fonte declarada: erro visivel.
	var no_source: Dictionary = data.duplicate(true)
	no_source.erase("source")
	var no_source_sim := _make_edu_sim("barro_lee")
	no_source_sim.set_education_attainment(no_source)
	var no_source_status: Dictionary = EconomyScript.education_boot_status(
		no_source_sim, no_source)
	_check(not bool(no_source_status.get("source_ok", true)),
		"guarda: D1 sem source deveria marcar source_ok=false")
	_check(not _errors_of(no_source_status).is_empty(),
		"guarda: D1 sem fonte Barro-Lee deveria gerar erro visivel")
	# 4. Seed efetivo diferente de barro_lee: erro visivel.
	var none_sim := _make_edu_sim("none")
	none_sim.set_education_attainment(data)
	var none_status: Dictionary = EconomyScript.education_boot_status(
		none_sim, data)
	_check(not _errors_of(none_status).is_empty(),
		"guarda: seed != barro_lee com education ON deveria gerar erro")
	# 5. OFF continua silencioso (o caminho legado e' valido).
	var off_sim: Object = EconomySim.new()
	off_sim.set_rework_params({"people": {"cohorts": true}})
	off_sim.set_education_attainment({})
	var off_status: Dictionary = EconomyScript.education_boot_status(
		off_sim, {})
	_check(not bool(off_status.get("enabled", true)),
		"guarda: education OFF deveria ficar disabled")
	_check(_errors_of(off_status).is_empty(),
		"guarda: education OFF nao deveria gerar erro")
