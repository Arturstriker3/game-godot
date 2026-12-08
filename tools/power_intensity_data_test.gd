extends SceneTree

## Energia por predio — TAREFA 1 ("dado + medicao"): teste da TABELA/UNIDADE.
##
##   godot --headless --path . --script res://tools/power_intensity_data_test.gd
##
## Le `data/definitions/energy/power_intensity_2026.json` e cobra o contrato do
## desenho `power_bybuilding_design.md` §2.3/§9:
##   * 100% do by_product com `data_status` em
##     {published, inherited, derived, absent};
##   * linha nao-absent: valor finito > 0 e `source_id` XOR `inherited_from`;
##   * absent: sem valor e sem origem (demanda 0 declarada);
##   * todo output de `recipes.json` coberto (com valor ou absent);
##   * valores-chave da tabela §2.3 batem (aluminio 15, aco 0,5, chips 7.830);
##   * a conversao do wafer fecha 1.000 kWh/wafer / 0,128 kg = 7.812,5 kWh/kg;
##   * os cinco ids de fonte existem em `_sources.json`.
## Nao inicializa mundo: roda em milissegundos e nao mede o tick.

const PATH := "res://data/definitions/energy/power_intensity_2026.json"
const SOURCES_PATH := "res://data/definitions/energy/_sources.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"

const ALLOWED := ["published", "inherited", "derived", "absent"]
const POWER_SOURCES := [
	"iea_industry_tracking",
	"iai_aluminium",
	"eia_refinery",
	"semi_wafer_energy",
	"process_range_declared",
]
const KEY_VALUES := {
	"aluminum_ingot": 15.0,
	"copper_ingot": 1.0,
	"lead_ingot": 0.5,
	"steel": 0.5,
	"steel_sheet": 0.6,
	"construction_material": 0.1,
	"chemicals": 1.0,
	"plastic": 1.0,
	"gasoline": 0.15,
	"diesel": 0.15,
	"jet_fuel": 0.15,
	"paper": 0.7,
	"fabric": 1.0,
	"medicine": 2.0,
	"truck": 0.8,
	"chips": 7830.0,
	"microchips": 7830.0,
	"circuit_board": 8.0,
	"phone": 3.0,
	"computer": 3.0,
}

var _failures: Array[String] = []
var _checks := 0


func _init() -> void:
	_run.call_deferred()


func _check(condition: bool, message: String) -> void:
	_checks += 1
	if not condition:
		_failures.append(message)


## JSON `null` nao pode ir para o construtor `String` (erro de runtime).
func _text(value: Variant) -> String:
	if value == null:
		return ""
	return String(value)


func _read_json(path: String) -> Variant:
	if not FileAccess.file_exists(path):
		return null
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return null
	var text := file.get_as_text()
	file.close()
	if text.begins_with("\ufeff"):
		text = text.substr(1)
	return JSON.parse_string(text)


func _run() -> void:
	var data: Variant = _read_json(PATH)
	if typeof(data) != TYPE_DICTIONARY:
		_fail("intensidade: JSON nao carregou (%s)" % PATH)
		_finish()
		return
	var doc: Dictionary = data
	var meta: Dictionary = doc.get("meta", {})
	if typeof(meta) != TYPE_DICTIONARY:
		_fail("intensidade: meta ausente")
		meta = {}
	var rows: Variant = doc.get("by_product", [])
	if typeof(rows) != TYPE_ARRAY or (rows as Array).is_empty():
		_fail("intensidade: by_product vazio")
		_finish()
		return

	_check(String(meta.get("unit", "")) ==
			"MWh per tonne of recipe output (t/day)",
			"unit != MWh/t (t/dia)")
	_check(String(meta.get("formula", "")).contains("last_utilization"),
			"formula nao referencia last_utilization")

	var wafer: Dictionary = meta.get("wafer_conversion", {})
	_check(is_equal_approx(float(wafer.get("kwh_per_kg", 0.0)), 7812.5),
			"wafer: kwh_per_kg != 7.812,5")
	_check(is_equal_approx(float(wafer.get("mwh_per_t_used", 0.0)), 7830.0),
			"wafer: mwh_per_t_used != 7.830")
	_check(is_equal_approx(float(wafer.get("kg_per_wafer", 0.0)), 0.128),
			"wafer: kg_per_wafer != 0,128")
	_check(is_equal_approx(1000.0 / float(wafer.get("kg_per_wafer", 1.0)),
			float(wafer.get("kwh_per_kg", 0.0))),
			"wafer: 1.000 kWh / kg nao fecha 7.812,5")

	var sources_doc: Variant = _read_json(SOURCES_PATH)
	var source_status: Dictionary = {}
	if typeof(sources_doc) == TYPE_DICTIONARY:
		for entry: Variant in (sources_doc as Dictionary).get("sources", []):
			if typeof(entry) == TYPE_DICTIONARY:
				source_status[String((entry as Dictionary).get("id", ""))] = \
					String((entry as Dictionary).get("status", ""))
	for source_id in POWER_SOURCES:
		_check(source_status.has(source_id),
				"_sources.json sem a fonte %s" % source_id)
		_check(source_status.get(source_id, "") in ["used", "citation_only"],
				"fonte %s fora de used/citation_only" % source_id)

	var seen: Dictionary = {}
	var by_id: Dictionary = {}
	for row_value: Variant in rows:
		if typeof(row_value) != TYPE_DICTIONARY:
			_fail("by_product: linha nao-dicionario")
			continue
		var row: Dictionary = row_value
		var id := String(row.get("id", ""))
		var status := String(row.get("data_status", ""))
		_check(id != "", "linha sem id")
		_check(not seen.has(id), "produto duplicado: %s" % id)
		seen[id] = true
		by_id[id] = row
		_check(status in ALLOWED, "%s: data_status invalido (%s)" % [id, status])
		var value: Variant = row.get("mwh_per_t")
		if status == "absent":
			_check(value == null, "%s: absent com valor" % id)
			_check(_text(row.get("source_id", "")) == ""
					and _text(row.get("inherited_from", "")) == "",
					"%s: absent com origem" % id)
			continue
		_check((typeof(value) == TYPE_FLOAT or typeof(value) == TYPE_INT)
				and float(value) > 0.0 and is_finite(float(value)),
				"%s: mwh_per_t invalido" % id)
		var has_source := _text(row.get("source_id", "")) != ""
		var has_inherited := _text(row.get("inherited_from", "")) != ""
		_check(has_source != has_inherited,
				"%s: precisa de source_id XOR inherited_from" % id)
		if has_source:
			_check(_text(row.get("source_id", "")) in POWER_SOURCES,
					"%s: source_id fora do registro" % id)

	var recipes: Variant = _read_json(RECIPES_PATH)
	if typeof(recipes) != TYPE_ARRAY:
		_fail("recipes.json nao carregou")
	else:
		for recipe_value: Variant in recipes:
			if typeof(recipe_value) != TYPE_DICTIONARY:
				continue
			var output := String((recipe_value as Dictionary).get("output", ""))
			if output != "":
				_check(seen.has(output),
						"output de recipes.json sem linha: %s" % output)

	for product: Variant in KEY_VALUES:
		_check(by_id.has(product), "produto-chave ausente: %s" % product)
		if by_id.has(product):
			var got := float((by_id[product] as Dictionary).get("mwh_per_t", 0.0))
			_check(is_equal_approx(got, float(KEY_VALUES[product])),
					"%s: %.6f != %.6f" % [product, got,
						float(KEY_VALUES[product])])
	var chips: Dictionary = by_id.get("chips", {})
	_check(String(chips.get("data_status", "")) == "derived",
			"chips: data_status != derived")
	_check(String(chips.get("source_id", "")) == "semi_wafer_energy",
			"chips: source_id != semi_wafer_energy")

	_finish()


func _fail(message: String) -> void:
	_failures.append(message)


func _finish() -> void:
	if _failures.is_empty():
		print("[pb1] OK: tabela/unidade da energia por predio (%d checagens)"
				% _checks)
		quit(0)
	else:
		for failure in _failures:
			push_error("[pb1] " + failure)
		quit(1)
