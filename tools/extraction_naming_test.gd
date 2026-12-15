extends SceneTree

## Teste headless da leva "extracao nomeada + mix estatal" (quick win).
##
## Cobre:
##  - os 5 setores de nome novos (mining/oil_gas/forestry/fishing/livestock)
##    nas 32 linguas: 1 sector_word + 10 types unicos, nativo nas nao latinas;
##  - gerador de nomes deterministico e sem vazio para os setores de extracao;
##  - mapa de setor do GroupNamer: mining->mining, wood->forestry, energy por
##    bem dominante (oil/gas->oil_gas; coal/uranium->mining), food+meat->
##    livestock; nenhum grupo extrativo sai como "construction";
##  - catalogo data/definitions/economy/extraction_companies.json: 179 nacoes
##    x 4 setores modelados x 6 slots = 4.296 nomes; fishing fora;
##  - data/definitions/economy/extraction_ownership.json: contrato de bandas,
##    fontes, goods existentes e fishing modeled=false sem fracoes.
##
## Uso:
##   godot --headless --path . --script res://tools/extraction_naming_test.gd

const BusinessNameGenerator := preload("res://core/culture/business_name_generator.gd")
const CultureDb := preload("res://core/culture/culture_db.gd")
const GroupNamer := preload("res://core/economy/group_namer.gd")

const EXTRACTION_SECTORS: Array[String] = [
	"mining", "oil_gas", "forestry", "fishing", "livestock",
]
const MODELED_SECTORS: Array[String] = [
	"mining", "oil_gas", "forestry", "livestock",
]
const SAMPLE_CULTURES: Array[String] = [
	"brasileiro", "britanico", "japones", "emiratense", "indiano",
]
const NAMES_PATH := "res://data/definitions/culture/business_names/%s.json"
const CATALOG_PATH := "res://data/definitions/economy/extraction_companies.json"
const OWNERSHIP_PATH := "res://data/definitions/economy/extraction_ownership.json"
const GOODS_PATH := "res://data/definitions/economy/goods.json"

var _failures: Array[String] = []


class MockSim:
	var groups: Array = []
	var applied: Dictionary = {}

	func get_group_ranking() -> Array:
		return groups

	func get_groups() -> Array:
		return groups

	func set_group_names(names: Dictionary) -> int:
		applied = names.duplicate()
		return names.size()


func _init() -> void:
	if not BusinessNameGenerator.load_data(true):
		_fail("BusinessNameGenerator nao carregou")
	if not CultureDb.load_data(true):
		_fail("CultureDb nao carregou")
	_check_languages()
	_check_generator()
	_check_sector_map()
	_check_group_namer()
	_check_catalog()
	_check_ownership()
	if _failures.is_empty():
		print("[extraction] OK: 5 setores x 32 linguas, gerador, mapa de setor, "
				+ "catalogo 4.296 nomes e ownership (fishing modeled=false).")
		quit(0)
	else:
		print("[extraction] FALHAS (%d):" % _failures.size())
		for item in _failures:
			print(" - " + item)
		quit(1)


func _fail(message: String) -> void:
	_failures.append(message)


func _read_json(path: String) -> Variant:
	return JSON.parse_string(FileAccess.get_file_as_string(path))


func _check_languages() -> void:
	var codes: Array = BusinessNameGenerator.language_codes()
	if codes.size() != 32:
		_fail("esperava 32 linguas, achei %d" % codes.size())
	var non_latin := {
		"am": true, "ar": true, "bn": true, "el": true, "fa": true,
		"he": true, "hi": true, "ja": true, "ko": true, "ru": true,
		"th": true, "uk": true, "ur": true, "zh": true,
	}
	for code_value in codes:
		var code := String(code_value)
		var data: Variant = _read_json(NAMES_PATH % code)
		if typeof(data) != TYPE_DICTIONARY:
			_fail("%s: JSON invalido" % code)
			continue
		var dictionary: Dictionary = data
		var words: Dictionary = dictionary.get("sector_words", {})
		var types: Dictionary = dictionary.get("types", {})
		if words.size() != 26 or types.size() != 26:
			_fail("%s: %d palavras / %d setores (esperado 26)"
					% [code, words.size(), types.size()])
		var native: Dictionary = dictionary.get("native", {})
		for sector in EXTRACTION_SECTORS:
			var word := String(words.get(sector, ""))
			if word.strip_edges().is_empty():
				_fail("%s.%s: sector_word vazio" % [code, sector])
			var items: Array = types.get(sector, [])
			if items.size() != 10:
				_fail("%s.%s: %d tipos (esperado 10)" % [code, sector, items.size()])
			var seen: Dictionary = {}
			for item_value in items:
				var item := String(item_value)
				if item.strip_edges().is_empty():
					_fail("%s.%s: tipo vazio" % [code, sector])
				var key := item.to_lower()
				if seen.has(key):
					_fail("%s.%s: tipo repetido %s" % [code, sector, item])
				seen[key] = true
			if non_latin.has(code):
				var native_words: Dictionary = native.get("sector_words", {})
				var native_types: Dictionary = native.get("types", {})
				if String(native_words.get(sector, "")).strip_edges().is_empty():
					_fail("%s.native.%s: sector_word vazio" % [code, sector])
				var native_items: Array = native_types.get(sector, [])
				if native_items.size() != 10:
					_fail("%s.native.%s: %d tipos (esperado 10)"
							% [code, sector, native_items.size()])


func _check_generator() -> void:
	for culture in SAMPLE_CULTURES:
		var code: String = BusinessNameGenerator.language_for(culture)
		if code.is_empty():
			_fail("%s: sem lingua mapeada" % culture)
			continue
		if not BusinessNameGenerator.has_sector(code, "mining"):
			_fail("%s: setor mining ausente na lingua %s" % [culture, code])
		for sector in EXTRACTION_SECTORS:
			var first: BusinessNameGenerator = BusinessNameGenerator.new()
			var second: BusinessNameGenerator = BusinessNameGenerator.new()
			var seen: Dictionary = {}
			var marker_hits := 0
			var markers := _markers_for(code, sector)
			for index in 20:
				var a := first.generate(culture, sector, "Lisboa" if index % 2 == 0 else "",
						index + 101)
				var b := second.generate(culture, sector, "Lisboa" if index % 2 == 0 else "",
						index + 101)
				if a.is_empty():
					_fail("%s/%s/%d: nome vazio" % [culture, sector, index])
					continue
				if a != b:
					_fail("%s/%s/%d: nao deterministico (%s != %s)"
							% [culture, sector, index, a, b])
				var key := a.to_lower()
				if seen.has(key):
					_fail("%s/%s: repetido em 20 (%s)" % [culture, sector, a])
				seen[key] = true
				if _has_marker(a, markers):
					marker_hits += 1
			if marker_hits == 0:
				_fail("%s/%s: nenhum nome usa palavra/tipo do setor em 20 amostras"
						% [culture, sector])


func _markers_for(code: String, sector: String) -> Array:
	var data: Variant = _read_json(NAMES_PATH % code)
	var markers: Array = []
	if typeof(data) == TYPE_DICTIONARY:
		var dictionary: Dictionary = data
		var word := String((dictionary.get("sector_words", {}) as Dictionary)
				.get(sector, ""))
		if not word.is_empty():
			markers.append(word.to_lower())
		for item_value in (dictionary.get("types", {}) as Dictionary).get(sector, []):
			markers.append(String(item_value).to_lower())
	return markers


func _has_marker(name: String, markers: Array) -> bool:
	var low := name.to_lower()
	for marker in markers:
		var text := String(marker)
		if not text.is_empty() and low.contains(text):
			return true
	return false


func _check_sector_map() -> void:
	var expected := {
		"mining": "mining",
		"wood": "forestry",
		"energy": "energy",
		"oil_gas": "oil_gas",
		"forestry": "forestry",
		"fishing": "fishing",
		"livestock": "livestock",
		"construction": "construction",
	}
	for sector in expected:
		var got := String(GroupNamer.SECTOR_TO_BUSINESS.get(sector, ""))
		if got != String(expected[sector]):
			_fail("SECTOR_TO_BUSINESS[%s] = '%s' (esperado '%s')"
					% [sector, got, expected[sector]])
	for sector in ["mining", "wood", "oil_gas", "forestry", "fishing", "livestock"]:
		if String(GroupNamer.SECTOR_TO_BUSINESS.get(sector, "")) == "construction":
			_fail("setor extrativo %s ainda mapeia para construction" % sector)
	var good_cases := [
		["mining", "", "mining"],
		["mining", "iron", "mining"],
		["wood", "", "forestry"],
		["wood", "wood", "forestry"],
		["food", "meat", "livestock"],
		["food", "wheat", "food_service"],
		["energy", "", "energy"],
		["energy", "oil", "oil_gas"],
		["energy", "gas", "oil_gas"],
		["energy", "coal", "mining"],
		["energy", "uranium", "mining"],
		["energy", "iron", "energy"],
		["oil_gas", "", "oil_gas"],
		["forestry", "", "forestry"],
		["livestock", "", "livestock"],
	]
	for case in good_cases:
		var got := GroupNamer.business_sector_for(String(case[0]), String(case[1]))
		if got != String(case[2]):
			_fail("business_sector_for('%s','%s') = '%s' (esperado '%s')"
					% [case[0], case[1], got, case[2]])


func _check_group_namer() -> void:
	var sim := MockSim.new()
	sim.groups = [
		{"id": "G-BRA-mining-1", "origin_nation": "BRA",
			"sector": "mining", "dominant_good": "iron"},
		{"id": "G-BRA-energy-1", "origin_nation": "BRA",
			"sector": "energy", "dominant_good": "oil"},
		{"id": "G-BRA-energy-2", "origin_nation": "BRA",
			"sector": "energy", "dominant_good": "coal"},
		{"id": "G-BRA-wood-1", "origin_nation": "BRA",
			"sector": "wood", "dominant_good": "wood"},
		{"id": "G-BRA-food-1", "origin_nation": "BRA",
			"sector": "food", "dominant_good": "meat"},
		{"id": "G-SAU-mining-1", "origin_nation": "SAU",
			"sector": "mining", "dominant_good": "gold"},
		{"id": "G-JPN-mining-1", "origin_nation": "JPN",
			"sector": "mining", "dominant_good": "copper"},
	]
	var applied := GroupNamer.name_groups(sim, {"BRA": "Brasilia", "SAU": "Riade",
			"JPN": "Toquio"})
	if applied != sim.groups.size():
		_fail("name_groups aplicou %d nomes (esperado %d)"
				% [applied, sim.groups.size()])
	for group in sim.groups:
		var id := String(group["id"])
		var name := String(sim.applied.get(id, ""))
		if name.is_empty():
			_fail("grupo %s sem nome" % id)
			continue
		if name == id:
			_fail("grupo %s ficou com name == id" % id)
		if name.to_lower().contains("constr"):
			_fail("grupo extrativo %s saiu como construtora: %s" % [id, name])
	# Mapa opcional de bem dominante por id quando o grupo nao traz o campo.
	var sim2 := MockSim.new()
	sim2.groups = [{"id": "G-BRA-energy-9", "origin_nation": "BRA",
			"sector": "energy"}]
	GroupNamer.name_groups(sim2, {}, {"G-BRA-energy-9": "gas"})
	if String(sim2.applied.get("G-BRA-energy-9", "")).is_empty():
		_fail("name_groups sem dominant_good_by_group nao nomeou")


func _check_catalog() -> void:
	var data: Variant = _read_json(CATALOG_PATH)
	if typeof(data) != TYPE_DICTIONARY:
		_fail("catalogo de extracao ausente/invalido: %s" % CATALOG_PATH)
		return
	var doc: Dictionary = data
	var sectors: Array = doc.get("sectors", [])
	if sectors.size() != MODELED_SECTORS.size():
		_fail("catalogo: %d setores (esperado %d)" % [sectors.size(),
				MODELED_SECTORS.size()])
	for sector in MODELED_SECTORS:
		if not sectors.has(sector):
			_fail("catalogo: setor modelado %s ausente" % sector)
	if sectors.has("fishing"):
		_fail("catalogo: fishing nao pode estar nos setores modelados")
	var fishing: Dictionary = doc.get("fishing", {})
	if bool(fishing.get("modeled", true)):
		_fail("catalogo: fishing deve declarar modeled=false")
	var nations: Dictionary = doc.get("nations", {})
	if nations.size() != 179:
		_fail("catalogo: %d nacoes (esperado 179)" % nations.size())
	var seen_ids: Dictionary = {}
	var seen_names: Dictionary = {}
	var total := 0
	var present := 0
	var sample_lines: Array[String] = []
	var sample_sector := {
		"BRA": "mining", "SAU": "oil_gas", "CHL": "mining",
		"MMR": "forestry", "NAM": "livestock",
	}
	for tag_value in nations:
		var tag := String(tag_value)
		var entry: Dictionary = nations[tag]
		var by_sector: Dictionary = entry.get("sectors", {})
		if by_sector.has("fishing"):
			_fail("catalogo.%s: fishing presente" % tag)
		for sector in MODELED_SECTORS:
			if not by_sector.has(sector):
				_fail("catalogo.%s: setor %s ausente" % [tag, sector])
				continue
			var sector_entry: Dictionary = by_sector[sector]
			var share := float(sector_entry.get("state_share", 0.0))
			var companies: Array = sector_entry.get("companies", [])
			if companies.size() != 6:
				_fail("catalogo.%s.%s: %d empresas (esperado 6)"
						% [tag, sector, companies.size()])
			for company_value in companies:
				var company: Dictionary = company_value
				total += 1
				var id := String(company.get("id", ""))
				if seen_ids.has(id):
					_fail("catalogo: id duplicado %s" % id)
				seen_ids[id] = true
				var status := String(company.get("name_status", ""))
				if status != "present":
					_fail("catalogo.%s: name_status=%s" % [id, status])
					continue
				present += 1
				var name := String(company.get("name", ""))
				if name.strip_edges().is_empty():
					_fail("catalogo.%s: nome vazio" % id)
				var key := name.to_lower()
				if seen_names.has(key):
					_fail("catalogo.%s: nome duplicado %s" % [id, name])
				seen_names[key] = true
				var basis := String(company.get("name_basis", ""))
				if not basis.begins_with("ficticio:") and not basis.begins_with("fictício:"):
					_fail("catalogo.%s: name_basis sem ficticio:" % id)
				var role := String(company.get("role", ""))
				var owner_kind := String(company.get("owner_kind", ""))
				if role == "national":
					var expected_owner := "state" if share > 0.0 else "national"
					if owner_kind != expected_owner:
						_fail("catalogo.%s: owner_kind=%s (esperado %s)"
								% [id, owner_kind, expected_owner])
				if sample_sector.has(tag) and sector == String(sample_sector[tag]):
					var tag_prefix := tag + "/"
					var tag_count := 0
					for existing in sample_lines:
						if existing.begins_with(tag_prefix):
							tag_count += 1
					var pick := role == "national" or id.ends_with("-private1")
					if pick and tag_count < 2:
						sample_lines.append("%s/%s/%s: %s (owner=%s)" % [
							tag, sector, role, name, owner_kind,
						])
	if total != 179 * 4 * 6:
		_fail("catalogo: %d empresas (esperado %d)" % [total, 179 * 4 * 6])
	if present != total:
		_fail("catalogo: %d nomes presentes de %d" % [present, total])
	print("[extraction] catalogo: %d nacoes x %d setores x 6 = %d empresas; "
			% [nations.size(), MODELED_SECTORS.size(), total]
			+ "amostra de 10 empresas de 5 paises:")
	for line in sample_lines:
		print("  " + line)


func _check_ownership() -> void:
	var data: Variant = _read_json(OWNERSHIP_PATH)
	if typeof(data) != TYPE_DICTIONARY:
		_fail("ownership ausente/invalido: %s" % OWNERSHIP_PATH)
		return
	var doc: Dictionary = data
	if int(doc.get("version", 0)) != 1:
		_fail("ownership: version %s (esperado 1)" % str(doc.get("version")))
	if float(doc.get("default_state_share", -1.0)) != 0.0:
		_fail("ownership: default_state_share deve ser 0.0")
	var bands: Dictionary = doc.get("bands", {})
	for band_name in ["none", "minority", "mixed", "majority", "monopoly"]:
		if not bands.has(band_name):
			_fail("ownership: banda %s ausente" % band_name)
	var goods_rows: Variant = _read_json(GOODS_PATH)
	var goods_ids: Dictionary = {}
	if typeof(goods_rows) == TYPE_ARRAY:
		for row_value in goods_rows:
			if typeof(row_value) == TYPE_DICTIONARY:
				goods_ids[String((row_value as Dictionary).get("id", ""))] = true
	else:
		_fail("goods.json invalido")
	var sectors: Dictionary = doc.get("sectors", {})
	if sectors.size() != 5:
		_fail("ownership: %d setores (esperado 5)" % sectors.size())
	var fishing: Dictionary = sectors.get("fishing", {})
	if bool(fishing.get("modeled", true)):
		_fail("ownership: fishing deve ser modeled=false")
	if not (fishing.get("goods", []) as Array).is_empty():
		_fail("ownership: fishing deve ter goods vazio")
	var sector_goods: Dictionary = {}
	for sector in ["mining", "oil_gas", "forestry", "livestock"]:
		var block: Dictionary = sectors.get(sector, {})
		if not bool(block.get("modeled", false)):
			_fail("ownership: setor %s deveria ser modeled=true" % sector)
		var goods: Array = block.get("goods", [])
		var good_set: Dictionary = {}
		for good_value in goods:
			var good := String(good_value)
			if not goods_ids.has(good):
				_fail("ownership.%s: bem inexistente %s" % [sector, good])
			good_set[good] = true
		sector_goods[sector] = good_set
	var allowed_basis := {
		"state_control_documented": true,
		"state_monopoly_documented": true,
		"partial_state_documented": true,
		"no_majority_state": true,
		"declared": true,
		"not_modeled": true,
	}
	var nations: Dictionary = doc.get("nations", {})
	var checked := 0
	for tag_value in nations:
		var tag := String(tag_value)
		var by_sector: Dictionary = nations[tag]
		if by_sector.has("fishing"):
			_fail("ownership.%s: fishing nao pode ter fracao" % tag)
		for sector_value in by_sector:
			var sector := String(sector_value)
			if sector == "fishing":
				_fail("ownership.%s: fishing nao pode ter fracao" % tag)
				continue
			if not sector_goods.has(sector):
				_fail("ownership.%s.%s: setor desconhecido" % [tag, sector])
				continue
			var entry: Dictionary = by_sector[sector_value]
			_validate_ownership_entry("ownership.%s.%s" % [tag, sector], entry,
					bands, sector_goods[sector], allowed_basis)
			checked += 1
			var by_good: Dictionary = entry.get("by_good", {})
			for good_value in by_good:
				var good := String(good_value)
				if not (sector_goods[sector] as Dictionary).has(good):
					_fail("ownership.%s.%s.by_good.%s: bem fora do setor"
							% [tag, sector, good])
				_validate_ownership_entry(
						"ownership.%s.%s.by_good.%s" % [tag, sector, good],
						by_good[good_value], bands, sector_goods[sector],
						allowed_basis)
				checked += 1
	print("[extraction] ownership: %d entradas de setor/by_good validadas; "
			% checked + "fishing modeled=false sem fracoes.")


func _validate_ownership_entry(where: String, entry_value: Variant,
		bands: Dictionary, sector_goods: Dictionary, allowed_basis: Dictionary) -> void:
	if typeof(entry_value) != TYPE_DICTIONARY:
		_fail("%s: entrada invalida" % where)
		return
	var entry: Dictionary = entry_value
	var band_name := String(entry.get("band", ""))
	if not bands.has(band_name):
		_fail("%s: band invalida '%s'" % [where, band_name])
	else:
		var band: Array = bands[band_name]
		var lo := float(band[0])
		var hi := float(band[1])
		var share := float(entry.get("state_share", -1.0))
		if share < lo - 0.000001 or share > hi + 0.000001:
			_fail("%s: state_share %.3f fora da banda %s [%.2f, %.2f]"
					% [where, share, band_name, lo, hi])
	var basis := String(entry.get("basis", ""))
	if not allowed_basis.has(basis):
		_fail("%s: basis invalida '%s'" % [where, basis])
	var sources: Array = entry.get("sources", [])
	if basis != "declared":
		if sources.is_empty():
			_fail("%s: sources vazias com basis %s" % [where, basis])
		else:
			for source_value in sources:
				if typeof(source_value) != TYPE_DICTIONARY:
					_fail("%s: source invalida" % where)
					continue
				var source: Dictionary = source_value
				if String(source.get("title", "")).strip_edges().is_empty():
					_fail("%s: source sem title" % where)
				if String(source.get("url", "")).strip_edges().is_empty():
					_fail("%s: source sem url" % where)
				if not source.has("year"):
					_fail("%s: source sem year" % where)
	else:
		if String(entry.get("note", "")).strip_edges().is_empty():
			_fail("%s: basis declared exige note" % where)
	# Sanidade: o bem de by_good ja' e' conferido no chamador.
	if sector_goods.is_empty():
		_fail("%s: setor sem bens" % where)
