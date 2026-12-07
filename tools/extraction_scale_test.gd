extends SceneTree

## C-COAL-SCALE (§17.15, leva 3) — seed de minas derivado do depósito.
##
## Garantias:
##   a) com `day0_goods` ON a capacidade nominal de uma mina é o TETO FÍSICO
##      declarado do depósito (`max_rate_kt_day`, dado real), dividido pela
##      eficiência da qualidade (a mesma curva do núcleo) — não o alvo do
##      baseline antigo (`extraction_2025.json`) nem o clamp 2..10 t/dia;
##   b) vale para carvão e óleo (e qualquer mineral com a mesma assinatura);
##   c) OFF (default e explícito) é byte-idêntico ao caminho de sempre.
##
## Não roda o tick: prova o CONTRATO do seed. A ponta de produção (a demanda
## derivada `need_N` realizando até o teto) está no teste C++
## `test_goods_indfix2.cpp` (C-COAL-SCALE) e na sonda c1 10d/90d.

const GEO_PATH := "res://core/economy/geography_service.gd"
const GEO := preload("res://core/economy/geography_service.gd")
const CITIES_PATH := "res://data/definitions/scenario/cities.json"

var _failures: Array[String] = []


func _init() -> void:
	var geo = GEO.new()
	if not geo.load_data():
		_fail("geografia: dados naturais não carregaram")
		_finish()
		return
	var cities: Array = _load_array(CITIES_PATH)
	if cities.is_empty():
		_fail("cidades: arquivo vazio/ausente")
		_finish()
		return
	geo.assign_deposits(cities)
	# ON e OFF explícito; o default (sem parâmetros) deve reproduzir o OFF.
	var on: Array = geo.resolve_initial_mines([], cities, true, true)
	var off: Array = geo.resolve_initial_mines([], cities, true, false)
	var default_off: Array = geo.resolve_initial_mines([], cities)
	if JSON.stringify(default_off) != JSON.stringify(off):
		_fail("default de resolve_initial_mines não é idêntico ao OFF explícito")
	_check_mineral(geo, cities, on, off, "coal")
	_check_mineral(geo, cities, on, off, "oil")
	_finish()


func _check_mineral(geo, cities: Array, on: Array, off: Array,
		resource: String) -> void:
	var seeded_checked := false
	var legacy_checked := false
	for city in cities:
		var city_id := String(city.get("id", ""))
		if city_id == "":
			continue
		var minerals: Dictionary = geo._aggregate_deposits(
				geo.deposits_for_city(city_id))
		if not minerals.has(resource):
			continue
		var quality := float(minerals[resource].get("quality", 0.0))
		var efficiency := 0.5 + 0.5 * clampf(quality, 0.0, 1.0)
		var ceiling := float(minerals[resource].get("max_rate_kt_day", 0.0)) * 1000.0
		if ceiling <= 0.0:
			_fail("%s/%s: depósito sem max_rate_kt_day (dado real ausente)"
				% [city_id, resource])
			continue
		var expected := ceiling / efficiency
		var on_row := _mine_row(on, city_id, resource)
		var off_row := _mine_row(off, city_id, resource)
		if on_row.is_empty() or off_row.is_empty():
			_fail("%s/%s: mina ausente no seed" % [city_id, resource])
			continue
		var on_cap := float(on_row["output_tons_per_day"])
		var off_cap := float(off_row["output_tons_per_day"])
		if absf(on_cap - expected) > maxf(0.01, expected * 1e-6):
			_fail("%s/%s: ON=%.3f, teto do depósito=%.3f"
				% [city_id, resource, on_cap, expected])
		var seed_key := city_id + "|" + resource
		if geo._extraction_seed.has(seed_key):
			# Cidade com produção real: OFF continua na capacidade do dado.
			var seed_cap := float(geo._extraction_seed[seed_key]["capacity_t_day"])
			if absf(off_cap - seed_cap / efficiency) > maxf(0.01,
					seed_cap * 1e-6):
				_fail("%s/%s: OFF=%.3f, seed real=%.3f"
					% [city_id, resource, off_cap, seed_cap / efficiency])
			seeded_checked = true
		else:
			# Cidade sem dado: OFF no clamp histórico 2..10 t/dia; ON no teto.
			if off_cap < 1.999 or off_cap > 10.001:
				_fail("%s/%s: OFF fora do clamp 2..10 (%.3f)"
					% [city_id, resource, off_cap])
			if on_cap <= 10.0:
				_fail("%s/%s: ON ainda no clamp antigo (%.3f)"
					% [city_id, resource, on_cap])
			legacy_checked = true
		if seeded_checked and legacy_checked:
			break
	if not seeded_checked:
		_fail("%s: nenhuma cidade com produção real de 2024 testada" % resource)
	if not legacy_checked:
		_fail("%s: nenhuma cidade sem dado (clamp histórico) testada" % resource)


func _mine_row(rows: Array, city_id: String, resource: String) -> Dictionary:
	for row in rows:
		if String(row.get("city_id", "")) == city_id \
				and String(row.get("resource", "")) == resource:
			return row
	return {}


func _load_array(path: String) -> Array:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return []
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_ARRAY else []


func _fail(message: String) -> void:
	_failures.append(message)


func _finish() -> void:
	if _failures.is_empty():
		print("[extraction-scale] OK: teto do depósito no ON; OFF idêntico.")
		quit(0)
	else:
		print("[extraction-scale] FALHAS (%d):" % _failures.size())
		for failure in _failures:
			print(" - " + failure)
		quit(1)
