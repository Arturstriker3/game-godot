extends SceneTree

## R7.2 - contrato de publicacao no STATUS REAL (get_urban_city /
## get_region_status / get_status nations[]) da fachada Godot.
##
## sim_unit_tests linka so opengs_sim (sem godot-cpp), entao este teste
## headless exercita a EconomySim compilada:
##   (1) flag OFF: chaves novas (`cap_rate_effective`, `price_to_income`)
##       AUSENTES em cidade/regiao/nacao e `price` de get_urban_city igual ao
##       legado rent*12/kUrbanCapRate;
##   (2) flag ON: chaves novas presentes nos tres pontos; `price` e
##       `price_to_income` da cidade seguem a formula exata da secao 4.2 (com
##       deficit_pct clampado), teto 8x nunca ultrapassado; `cap_rate_effective`
##       e `price_to_income` da regiao reproduzem a cidade; os agregados da
##       nacao usam deficit somado e media ponderada pelo estoque do tier;
##   (3) com ON, as chaves de leitura JA existentes que derivam de `price`
##       (`price` de get_urban_city e o agregado R7.0 `housing_price_to_income`)
##       refletem o preco derivado (aqui forcado a morder o teto 8x).
##
##   godot --headless --path . --script res://tools/housing_market_status_test.gd

const CITIES_PATH := "res://data/definitions/scenario/cities.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
const BUILDINGS_PATH := "res://data/definitions/scenario/buildings.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const CURRENCIES_PATH := "res://data/definitions/economy/currencies.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const URBAN_LAND_PATH := "res://data/definitions/economy/urban_land.json"
const HOUSING_CITY_PATH := "res://data/definitions/economy/housing_city.json"
const HOUSING_PATH := "res://data/definitions/economy/housing.json"
const MUNICIPAL_FINANCE_PATH := "res://data/definitions/economy/municipal_finance.json"

const CITY := "BRA-SAO"
const CITY2 := "BRA-BEL"
const NATION := "BRA"
const TIERS := 3
const CAP_RATE := 0.05
const CAP_FLOOR := 0.03
const SCARCITY_SLOPE := 0.5
const PRICE_INCOME_MAX := 8.0
## Money no save v48+ e' INT em ticks de 1e-4 (kMoneyScale = 10000).
const MONEY_SCALE := 10000.0
const NEW_KEYS := ["cap_rate_effective", "price_to_income"]
const EPS := 1.0e-6

var _failures: Array[String] = []


func _init() -> void:
	_test_off()
	_test_on()
	if _failures.is_empty():
		print("[housing_status] OK: OFF sem chaves novas e preco legado; "
			+ "ON publica cidade/regiao/nacao com preco derivado e teto 8x.")
		quit(0)
	else:
		print("[housing_status] FALHAS (%d):" % _failures.size())
		for failure in _failures:
			print(" - " + failure)
		quit(1)


func _fail(message: String) -> void:
	_failures.append(message)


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
	return data if typeof(data) == TYPE_ARRAY else []


func _load_dict(path: String) -> Dictionary:
	var data: Variant = _load_json(path)
	return data if typeof(data) == TYPE_DICTIONARY else {}


func _close(a: float, b: float) -> bool:
	return absf(a - b) <= EPS * maxf(1.0, maxf(absf(a), absf(b)))


func _make_world(housing_market: bool) -> EconomySim:
	var sim := EconomySim.new()
	sim.set_goods(_load_array(GOODS_PATH))
	sim.set_recipes(_load_array(RECIPES_PATH))
	sim.set_needs(_load_dict(NEEDS_PATH))
	sim.set_services(_load_dict(SERVICES_PATH))
	sim.set_currencies(_load_dict(CURRENCIES_PATH))
	sim.set_sector_employment(_load_dict(SECTOR_EMPLOYMENT_PATH))
	if not sim.has_method("set_rework_params"):
		_fail("DLL sem set_rework_params (desatualizada?)")
		return sim
	sim.set_rework_params({"housing_market": housing_market})
	var cities: Array = []
	var sao: Dictionary = {}
	for raw: Variant in _load_array(CITIES_PATH):
		var city := raw as Dictionary
		var id := String(city.get("id", ""))
		if id == CITY or id == CITY2:
			cities.append(city)
			if id == CITY:
				sao = city
	if cities.size() != 2:
		_fail("fixture: esperava BRA-SAO e BRA-BEL no cities.json (%d)" % cities.size())
		return sim
	sim.initialize_world(cities, _load_array(PORTS_PATH),
		_load_array(BUILDINGS_PATH))
	sim.set_urban(
		_load_dict(URBAN_LAND_PATH),
		_load_dict(HOUSING_CITY_PATH),
		_load_dict(HOUSING_PATH),
		_load_dict(MUNICIPAL_FINANCE_PATH))
	# Regiao pronta para get_region_status (os valores mantem a cidade viva).
	sim.set_city_region(CITY, {
		"name": "Regiao de teste",
		"population_region": float(sao.get("population", 0.0)),
		"urban_population": float(sao.get("sim_population", 0.0)),
		"urban_share": 0.5,
		"states": [],
	})
	sim.tick_day()
	return sim


func _nation(status: Dictionary, tag: String) -> Dictionary:
	for raw: Variant in status.get("nations", []):
		var nation := raw as Dictionary
		if String(nation.get("tag", "")) == tag:
			return nation
	return {}


func _absent(dict: Dictionary, label: String) -> void:
	for key in NEW_KEYS:
		if dict.has(key):
			_fail("%s: chave nova '%s' presente com a flag OFF" % [label, key])


func _snap_city(snapshot: Dictionary, city_id: String) -> Dictionary:
	for raw: Variant in snapshot.get("cities", []):
		var city := raw as Dictionary
		if String(city.get("id", "")) == city_id:
			return city
	return {}


func _snap_urban(snapshot: Dictionary, city_id: String) -> Dictionary:
	for raw: Variant in snapshot.get("urban", []):
		var entry := raw as Dictionary
		if String(entry.get("city", "")) == city_id:
			return entry
	return {}


func _snap_housing(snapshot: Dictionary, city_id: String) -> Dictionary:
	for raw: Variant in snapshot.get("housing", []):
		var entry := raw as Dictionary
		if String(entry.get("city", "")) == city_id:
			return entry
	return {}


## Formula da secao 4.2 aplicada ao estado corrente do snapshot.
func _expected_city(snapshot: Dictionary, city_id: String) -> Dictionary:
	var city := _snap_city(snapshot, city_id)
	var urban := _snap_urban(snapshot, city_id)
	var housing := _snap_housing(snapshot, city_id)
	if city.is_empty() or urban.is_empty() or housing.is_empty():
		return {}
	var households := float(housing.get("households", 0.0))
	var units: Array = urban.get("units", [])
	var stock := 0.0
	var tier_stock: Array[float] = [0.0, 0.0, 0.0]
	for density in units.size():
		var row: Array = units[density]
		for tier in TIERS:
			var value := float(row[tier]) if tier < row.size() else 0.0
			stock += maxf(0.0, value)
			tier_stock[tier] += maxf(0.0, value)
	if stock <= 0.0:
		return {}
	var hh := households if households > 0.0 else stock
	var deficit_units := maxf(0.0, hh - stock)
	var deficit_pct := clampf(deficit_units / maxf(1.0, hh), 0.0, 1.0)
	var cap_eff := maxf(CAP_FLOOR,
		CAP_RATE / (1.0 + SCARCITY_SLOPE * deficit_pct))
	var disposable := maxf(0.0,
		float((city.get("pop", {}) as Dictionary).get("disposable", 0.0))
		/ MONEY_SCALE)
	var income_month := disposable * 30.0 / hh if hh > 1e-9 else 0.0
	var income_year := income_month * 12.0
	var rent: Array = urban.get("rent", [])
	var prices: Array[float] = [0.0, 0.0, 0.0]
	var pti: Array[float] = [0.0, 0.0, 0.0]
	for tier in TIERS:
		var monthly := maxf(0.0, float(rent[tier]))
		prices[tier] = minf(monthly * 12.0 / cap_eff,
			PRICE_INCOME_MAX * income_year)
		pti[tier] = maxf(0.0, prices[tier]) / income_year \
			if income_year > 1e-9 else 0.0
	return {
		"deficit_units": deficit_units,
		"households": hh,
		"cap": cap_eff,
		"price": prices,
		"pti": pti,
		"tier_stock": tier_stock,
	}


func _test_off() -> void:
	var sim := _make_world(false)
	for city_id in [CITY, CITY2]:
		var urban := sim.get_urban_city(city_id)
		if urban.is_empty():
			_fail("OFF: get_urban_city(%s) vazio" % city_id)
			continue
		_absent(urban, "OFF urban %s" % city_id)
		var rent: Array = urban.get("rent", [])
		var price: Array = urban.get("price", [])
		if price.size() != TIERS or rent.size() != TIERS:
			_fail("OFF urban %s: rent/price sem %d tiers" % [city_id, TIERS])
			continue
		for tier in TIERS:
			var legacy := float(rent[tier]) * 12.0 / CAP_RATE
			if not _close(float(price[tier]), legacy):
				_fail("OFF urban %s tier %d: price %.9f != legado %.9f" % [
					city_id, tier, float(price[tier]), legacy])
	var region := sim.get_region_status(CITY)
	if region.is_empty():
		_fail("OFF: get_region_status(BRA-SAO) vazio")
	else:
		_absent(region, "OFF region")
		if not region.has("housing_price_to_income"):
			_fail("OFF region: perdeu housing_price_to_income R7.0")
	var status := sim.get_status()
	var nation := _nation(status, NATION)
	if nation.is_empty():
		_fail("OFF: nacao %s ausente no get_status" % NATION)
	else:
		_absent(nation, "OFF nation")
		if not nation.has("housing_price_to_income"):
			_fail("OFF nation: perdeu housing_price_to_income R7.0")


func _test_on() -> void:
	# Forca uma renda disponivel pequena na cidade BRA-SAO para o teto 8x
	# morder no status real (prova que `price` e o agregado derivado mudam).
	var sim := _make_world(true)
	var tweak: Dictionary = sim.to_dict()
	var city_snap := _snap_city(tweak, CITY)
	if city_snap.is_empty():
		_fail("ON: snapshot sem cidade %s" % CITY)
		return
	var pop_snap: Dictionary = city_snap.get("pop", {})
	# 1.0 unidade em ticks (INT, como o save v48+ exige).
	pop_snap["disposable"] = int(1.0 * MONEY_SCALE)
	sim.from_dict(tweak)
	# Sem novo tick: o preco ON e' derivado na leitura a partir da renda atual.
	var snapshot: Dictionary = sim.to_dict()
	var urban := sim.get_urban_city(CITY)
	if urban.is_empty():
		_fail("ON: get_urban_city(%s) vazio" % CITY)
		return
	for key in NEW_KEYS:
		if not urban.has(key):
			_fail("ON urban: chave nova '%s' ausente" % key)
	if urban.get("cap_rate_effective") == null \
			or urban.get("price_to_income") == null:
		_fail("ON urban: chaves novas nulas com dado urbano")
		return
	var exp := _expected_city(snapshot, CITY)
	if exp.is_empty():
		_fail("ON: expectativa da cidade vazia")
		return
	var cap_eff := float(urban["cap_rate_effective"])
	if not _close(cap_eff, float(exp["cap"])):
		_fail("ON urban: cap_rate_effective %.9f != %.9f" % [
			cap_eff, float(exp["cap"])])
	var price: Array = urban.get("price", [])
	var pti: Array = urban.get("price_to_income", [])
	var exp_price: Array = exp["price"]
	var exp_pti: Array = exp["pti"]
	if pti.size() != TIERS or price.size() != TIERS:
		_fail("ON urban: price/price_to_income sem %d tiers" % TIERS)
		return
	for tier in TIERS:
		if not _close(float(price[tier]), float(exp_price[tier])):
			_fail("ON urban tier %d: price %.9f != formula %.9f" % [
				tier, float(price[tier]), float(exp_price[tier])])
		if not _close(float(pti[tier]), float(exp_pti[tier])):
			_fail("ON urban tier %d: price_to_income %.9f != %.9f" % [
				tier, float(pti[tier]), float(exp_pti[tier])])
		if float(pti[tier]) > PRICE_INCOME_MAX + 1e-9:
			_fail("ON urban tier %d: price_to_income %.9f > 8" % [
				tier, float(pti[tier])])
	# Prova do teto: com renda 1.0/dia a derivada fica em 8x renda e difere do
	# `price` legado (que nao tem teto).
	var legacy_drift := 0.0
	var rent: Array = urban.get("rent", [])
	for tier in TIERS:
		var legacy := float(rent[tier]) * 12.0 / CAP_RATE
		legacy_drift = maxf(legacy_drift, absf(float(price[tier]) - legacy))
	if legacy_drift <= 1e-6:
		_fail("ON urban: price derivado nao difere do legado (teto nao mordeu)")
	# O agregado R7.0 `housing_price_to_income` da cidade/regiao reflete o preco
	# derivado (mesma razao do `price_to_income` novo).
	var hpti: Array = urban.get("housing_price_to_income", [])
	if hpti.size() != TIERS:
		_fail("ON urban: housing_price_to_income sem %d tiers" % TIERS)
	else:
		for tier in TIERS:
			if not _close(float(hpti[tier]), float(pti[tier])):
				_fail("ON urban tier %d: housing_price_to_income %.9f != novo %.9f" % [
					tier, float(hpti[tier]), float(pti[tier])])

	var region := sim.get_region_status(CITY)
	if region.is_empty():
		_fail("ON: get_region_status(BRA-SAO) vazio")
	else:
		for key in NEW_KEYS:
			if not region.has(key) or region.get(key) == null:
				_fail("ON region: chave nova '%s' ausente/nula" % key)
		if region.get("cap_rate_effective") != null:
			if not _close(float(region["cap_rate_effective"]), cap_eff):
				_fail("ON region: cap %.9f != cidade %.9f" % [
					float(region["cap_rate_effective"]), cap_eff])
		var r_pti: Array = region.get("price_to_income", [])
		var r_hpti: Array = region.get("housing_price_to_income", [])
		if r_pti.size() != TIERS or r_hpti.size() != TIERS:
			_fail("ON region: price_to_income/housing_price_to_income sem tiers")
		else:
			for tier in TIERS:
				if not _close(float(r_pti[tier]), float(pti[tier])):
					_fail("ON region tier %d: price_to_income %.9f != cidade %.9f" % [
						tier, float(r_pti[tier]), float(pti[tier])])
				if not _close(float(r_hpti[tier]), float(r_pti[tier])):
					_fail("ON region tier %d: housing_price_to_income %.9f != novo %.9f" % [
						tier, float(r_hpti[tier]), float(r_pti[tier])])

	var status := sim.get_status()
	var nation := _nation(status, NATION)
	if nation.is_empty():
		_fail("ON: nacao %s ausente no get_status" % NATION)
		return
	for key in NEW_KEYS:
		if not nation.has(key) or nation.get(key) == null:
			_fail("ON nation: chave nova '%s' ausente/nula" % key)
	if nation.get("cap_rate_effective") == null \
			or nation.get("price_to_income") == null:
		return
	# Agregacao declarada: deficit_pct somado + media ponderada pelo estoque do
	# tier (o MESMO peso do agregado R7.0 `housing_price_to_income`).
	var exp1 := _expected_city(snapshot, CITY)
	var exp2 := _expected_city(snapshot, CITY2)
	if exp1.is_empty() or exp2.is_empty():
		_fail("ON nation: expectativa de uma das cidades BRA vazia")
		return
	var hh_sum := float(exp1["households"]) + float(exp2["households"])
	var deficit_sum := float(exp1["deficit_units"]) + float(exp2["deficit_units"])
	var agg_pct := clampf(deficit_sum / maxf(1.0, hh_sum), 0.0, 1.0)
	var agg_cap := maxf(CAP_FLOOR, CAP_RATE / (1.0 + SCARCITY_SLOPE * agg_pct))
	if not _close(float(nation["cap_rate_effective"]), agg_cap):
		_fail("ON nation: cap %.9f != agregado %.9f" % [
			float(nation["cap_rate_effective"]), agg_cap])
	var n_pti: Array = nation.get("price_to_income", [])
	var n_hpti: Array = nation.get("housing_price_to_income", [])
	if n_pti.size() != TIERS or n_hpti.size() != TIERS:
		_fail("ON nation: price_to_income/housing_price_to_income sem tiers")
		return
	for tier in TIERS:
		var w1 := float(exp1["tier_stock"][tier])
		var w2 := float(exp2["tier_stock"][tier])
		var w := w1 + w2
		var expected_pti := 0.0
		if w > 1e-9:
			expected_pti = (float(exp1["pti"][tier]) * w1
				+ float(exp2["pti"][tier]) * w2) / w
		if float(n_pti[tier]) > PRICE_INCOME_MAX + 1e-9:
			_fail("ON nation tier %d: price_to_income %.9f > 8" % [
				tier, float(n_pti[tier])])
		if not _close(float(n_pti[tier]), expected_pti):
			_fail("ON nation tier %d: price_to_income %.9f != ponderado %.9f" % [
				tier, float(n_pti[tier]), expected_pti])
		if not _close(float(n_hpti[tier]), float(n_pti[tier])):
			_fail("ON nation tier %d: housing_price_to_income %.9f != novo %.9f" % [
				tier, float(n_hpti[tier]), float(n_pti[tier])])
