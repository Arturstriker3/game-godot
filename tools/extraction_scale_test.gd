extends SceneTree

## C-COAL-SCALE (§17.15, leva 3 refinada) — seed legado + teto do depósito.
##
## Garantias:
##   a) o seed da mina volta ao LEGADO: `resolve_initial_mines` não lê a flag
##      `day0_goods`; a capacidade nominal de uma cidade com produção real é a
##      do dado dividida pela eficiência da qualidade, e a cidade sem dado fica
##      no clamp histórico 2..10 t/dia ("mina pequena");
##   b) com `day0_goods` ON o `apply_to_sim` declara o TETO FÍSICO do depósito
##      no canal `land_capacity` (dado real `max_rate_kt_day`), sem inflar a
##      capacidade semeada ("teto alto");
##   c) com `day0_goods` OFF nenhum mineral ganha teto em `land_capacity`
##      (caminho de sempre).
##
## Não roda o tick: prova o CONTRATO do seed e da declaração. A ponta de
## produção (demanda derivada realizando até o teto) está no teste C++
## `test_goods_indfix2.cpp` (C-COAL-SCALE) e na sonda c1 10d/90d.

const GEO := preload("res://core/economy/geography_service.gd")
const CITIES_PATH := "res://data/definitions/scenario/cities.json"

## Sim-mock: só captura `set_land_capacity`; os demais setores são inertes
## (o teste mede a DECLARAÇÃO do teto, não o mundo).
class MockSim:
	var land_capacity: Dictionary = {}

	func set_external_income_index(_city_id: String, _value: float) -> void:
		pass

	func set_suitability(_city_id: String, _product: String, _value: float) -> void:
		pass

	func set_land_capacity(city_id: String, product: String, value: float) -> void:
		land_capacity[city_id + "|" + product] = value

	func set_deposit(_city_id: String, _product: String, _reserve_kt: float,
			_quality: float, _depth_m: int) -> void:
		pass

	func set_external_demand(_city_id: String, _product: String,
			_value: float) -> void:
		pass

	func set_income_gini(_city_id: String, _value: float) -> void:
		pass

	func set_city_strata(_city_id: String, _quintiles: Array) -> void:
		pass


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
	var centers: Array = _centers(cities)
	geo.assign_deposits(centers)
	# O seed não tem mais parâmetro de flag: default e explícito devem ser o
	# MESMO caminho legado (nenhuma inflação por `day0_goods`).
	var seed_default: Array = geo.resolve_initial_mines([], centers)
	var seed_explicit: Array = geo.resolve_initial_mines([], centers, true)
	if JSON.stringify(seed_default) != JSON.stringify(seed_explicit):
		_fail("default de resolve_initial_mines não é idêntico ao explícito")
	# Declaração do teto: OFF não declara mineral; ON declara o dado real.
	var sim_off = MockSim.new()
	var sim_on = MockSim.new()
	geo.apply_to_sim(sim_off, centers, false)
	geo.apply_to_sim(sim_on, centers, true)
	_check_mineral(geo, centers, seed_default, sim_off, sim_on, "coal")
	_check_mineral(geo, centers, seed_default, sim_off, sim_on, "oil")
	_finish()


func _check_mineral(geo, cities: Array, seed_rows: Array, sim_off,
		sim_on, resource: String) -> void:
	var seeded_checked := false
	var legacy_checked := false
	var ceiling_checked := false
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
		var row := _mine_row(seed_rows, city_id, resource)
		if row.is_empty():
			_fail("%s/%s: mina ausente no seed" % [city_id, resource])
			continue
		var capacity := float(row["output_tons_per_day"])
		var key := city_id + "|" + resource
		if geo._extraction_seed.has(key):
			# Cidade com produção real: capacidade do dado / eficiência.
			var seed_cap := float(geo._extraction_seed[key]["capacity_t_day"])
			var expected := seed_cap / efficiency
			if absf(capacity - expected) > maxf(0.01, expected * 1e-6):
				_fail("%s/%s: capacidade=%.3f, seed real=%.3f"
					% [city_id, resource, capacity, expected])
			seeded_checked = true
		else:
			# Cidade sem dado: clamp histórico 2..10 t/dia (legado).
			if capacity < 1.999 or capacity > 10.001:
				_fail("%s/%s: capacidade fora do clamp 2..10 (%.3f)"
					% [city_id, resource, capacity])
			legacy_checked = true
		# OFF não declara teto de mineral (o canal é gated).
		if sim_off.land_capacity.has(key):
			_fail("%s/%s: OFF declarou land_capacity mineral (%.3f)"
				% [city_id, resource, float(sim_off.land_capacity[key])])
		# ON declara o teto físico do depósito, dado real.
		if not sim_on.land_capacity.has(key):
			_fail("%s/%s: ON não declarou land_capacity" % [city_id, resource])
		else:
			var declared := float(sim_on.land_capacity[key])
			if absf(declared - ceiling) > maxf(0.01, ceiling * 1e-6):
				_fail("%s/%s: ON land_capacity=%.3f, teto do depósito=%.3f"
					% [city_id, resource, declared, ceiling])
		ceiling_checked = true
		if seeded_checked and legacy_checked:
			break
	if not seeded_checked:
		_fail("%s: nenhuma cidade com produção real de 2024 testada" % resource)
	if not legacy_checked:
		_fail("%s: nenhuma cidade sem dado (clamp histórico) testada" % resource)
	if not ceiling_checked:
		_fail("%s: nenhum depósito com teto declarado testado" % resource)


func _centers(cities: Array) -> Array:
	var out: Array = []
	for city in cities:
		out.append({
			"id": String(city.get("id", "")),
			"nation": String(city.get("nation", "")),
			"center": Vector2(float(city.get("x", 0.0)), float(city.get("y", 0.0))),
		})
	return out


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
		print("[extraction-scale] OK: seed legado; teto do depósito no ON via land_capacity.")
		quit(0)
	else:
		print("[extraction-scale] FALHAS (%d):" % _failures.size())
		for failure in _failures:
			print(" - " + failure)
		quit(1)
