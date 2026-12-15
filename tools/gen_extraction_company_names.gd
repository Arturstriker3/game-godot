extends SceneTree

## Gera o catalogo FICTICIO de empresas de EXTRACAO por nacao e setor modelado.
##
## Mesmo desenho de `tools/gen_energy_company_names.gd` (eletricas): o dado
## real/estrutural fica no jogo; o NOME sai do sistema de nomes
## (`BusinessNameGenerator`, setores `mining`, `oil_gas`, `forestry`,
## `livestock`, cultura da nacao + capital) com semente deterministica
## `absi(hash("<ISO3>:<sector>:<slot>")) % 100000`. Nenhum nome real e' gerado
## nem lido de lista paralela.
##
## `fishing` fica FORA do catalogo: a espec
## (`docs/economy/extraction_companies.md`) declara `modeled: false` (sem
## bem/ativo/deposito); o bloco `fishing` do JSON apenas registra a ausencia.
##
## Papeis por nacao x setor modelado (6 slots, igual as eletricas):
##   national    - 1 campea nacional, `{place}` = capital; `owner_kind` =
##                 "state" quando o mix declarado em extraction_ownership.json
##                 tem `state_share > 0`, senao "national";
##   regional1..3 - 3 regionais (dono nacional), sem `{place}`;
##   private1..2  - 2 privadas (dono nacional), sem `{place}`.
##
## Saida: `data/definitions/economy/extraction_companies.json`.
## Uso:
##   godot --headless --path . --script res://tools/gen_extraction_company_names.gd

const CultureDb := preload("res://core/culture/culture_db.gd")
const BusinessNameGenerator := preload("res://core/culture/business_name_generator.gd")

const NATIONS_CSV := "res://data/definitions/world/out/nations.csv"
const OWNERSHIP_PATH := "res://data/definitions/economy/extraction_ownership.json"
const OUT_DIR := "res://data/definitions/economy"
const OUT_PATH := OUT_DIR + "/extraction_companies.json"

## Ordem fixa: a semente e o registro de unicidade dependem dela.
const MODELED_SECTORS: Array[String] = ["mining", "oil_gas", "forestry", "livestock"]

const SLOTS: Array[Dictionary] = [
	{"slot": "national", "role": "national"},
	{"slot": "regional1", "role": "regional"},
	{"slot": "regional2", "role": "regional"},
	{"slot": "regional3", "role": "regional"},
	{"slot": "private1", "role": "private"},
	{"slot": "private2", "role": "private"},
]


func _initialize() -> void:
	var ok := true
	if not CultureDb.load_data():
		push_error("CultureDb nao carregou")
		ok = false
	if not BusinessNameGenerator.load_data():
		push_error("BusinessNameGenerator nao carregou")
		ok = false
	for sector in MODELED_SECTORS:
		if not BusinessNameGenerator.has_sector("pt", sector):
			push_error("setor '%s' ausente: regenere os JSONs de lingua (builder)" % sector)
			ok = false
	if not ok:
		quit(1)
		return

	var ownership := _load_ownership()
	if ownership.is_empty():
		push_error("extraction_ownership.json ausente/invalido")
		quit(1)
		return
	for sector in MODELED_SECTORS:
		var block: Dictionary = (ownership.get("sectors", {}) as Dictionary).get(sector, {})
		if not bool(block.get("modeled", false)):
			push_error("setor '%s' nao modelado no ownership" % sector)
			ok = false
	if not ok:
		quit(1)
		return

	var rows := _read_csv(NATIONS_CSV)
	var by_iso3 := _rows_by_iso3(rows)
	var generator := BusinessNameGenerator.new()
	var markers_by_key: Dictionary = {}
	var missing_culture: Array = []
	var no_name: Array = []
	var nations: Dictionary = {}
	var default_share := float(ownership.get("default_state_share", 0.0))

	var iso3_list: Array = by_iso3.keys()
	iso3_list.sort()
	for iso3: String in iso3_list:
		var row: Dictionary = by_iso3[iso3]
		var capital := String(row.get("capital", "")).strip_edges()
		var culture := CultureDb.national_culture(iso3)
		if culture.is_empty() and not missing_culture.has(iso3):
			missing_culture.append(iso3)
		var nation_ownership: Dictionary = (ownership.get("nations", {}) as Dictionary).get(iso3, {})
		var sectors_out: Dictionary = {}
		for sector: String in MODELED_SECTORS:
			var state_share := default_share
			var sector_own: Variant = nation_ownership.get(sector, null)
			if typeof(sector_own) == TYPE_DICTIONARY:
				state_share = float((sector_own as Dictionary).get("state_share", default_share))
			var markers := _markers_for(BusinessNameGenerator.language_for(culture),
					sector, markers_by_key)
			var companies: Array = []
			for spec: Dictionary in SLOTS:
				var slot := String(spec["slot"])
				var role := String(spec["role"])
				var owner_kind := "national"
				if role == "national" and state_share > 0.0:
					owner_kind = "state"
				var place := capital if role == "national" else ""
				companies.append(_company(generator, iso3, sector, slot, role,
						owner_kind, culture, place, markers, missing_culture, no_name))
			sectors_out[sector] = {
				"state_share": state_share,
				"companies": companies,
			}
		nations[iso3] = {"culture": culture, "sectors": sectors_out}

	var companies_total := nations.size() * MODELED_SECTORS.size() * SLOTS.size()
	var payload := {
		"version": 1,
		"note": ("Nomes FICTICIOS de empresa de extracao gerados por "
				+ "BusinessNameGenerator (setores mining/oil_gas/forestry/livestock) "
				+ "a partir da cultura da nacao e da capital. Nao contem nome real; "
				+ "fishing e' modeled=false e fica fora do catalogo."),
		"generated_at": Time.get_date_string_from_system(true),
		"generator": "tools/gen_extraction_company_names.gd",
		"names_source": ("core/culture/business_name_generator.gd "
				+ "(setores mining, oil_gas, forestry, livestock)"),
		"ownership_source": "data/definitions/economy/extraction_ownership.json",
		"sectors": MODELED_SECTORS,
		"fishing": {
			"modeled": false,
			"note": "sem bem/ativo de pesca; fora do catalogo",
		},
		"seed_formula": ("absi(hash(\"<ISO3>:<sector>:<slot>\")) % 100000 "
				+ "(mesmo formato das eletricas e dos bancos)"),
		"slots": SLOTS,
		"nations": nations,
		"coverage": {
			"nations": nations.size(),
			"sectors": MODELED_SECTORS.size(),
			"companies": companies_total,
			"national": nations.size() * MODELED_SECTORS.size(),
			"regional": nations.size() * MODELED_SECTORS.size() * 3,
			"private": nations.size() * MODELED_SECTORS.size() * 2,
			"no_data": no_name.size(),
		},
		"missing_culture": missing_culture,
		"no_name": no_name,
	}

	DirAccess.make_dir_recursive_absolute(OUT_DIR)
	var file := FileAccess.open(OUT_PATH, FileAccess.WRITE)
	if file == null:
		push_error("nao consegui escrever %s" % OUT_PATH)
		quit(1)
		return
	file.store_string(JSON.stringify(payload, "  ") + "\n")
	file.close()

	print("nations=%d sectors=%d companies=%d missing_culture=%s no_name=%s used=%d" % [
		nations.size(), MODELED_SECTORS.size(), companies_total,
		str(missing_culture), str(no_name), generator.used_count(),
	])
	quit(0)


func _company(generator: BusinessNameGenerator, iso3: String, sector: String,
		slot: String, role: String, owner_kind: String, culture: String,
		place: String, markers: Array, missing_culture: Array,
		no_name: Array) -> Dictionary:
	var seed_value := int(absi(hash(iso3 + ":" + sector + ":" + slot)) % 100000)
	var company := {
		"id": "%s-%s-%s" % [iso3, sector, slot],
		"role": role,
		"owner_kind": owner_kind,
		"name": "",
		"name_status": "no_data",
		"name_basis": "",
	}
	if culture.is_empty():
		if not missing_culture.has(iso3):
			missing_culture.append(iso3)
		no_name.append("%s:%s:%s" % [iso3, sector, slot])
		company["note"] = "cultura da nacao ausente em culture_language.json"
		return company
	var name := _utility_name(generator, culture, sector, place, seed_value, markers)
	if name.is_empty():
		no_name.append("%s:%s:%s" % [iso3, sector, slot])
		company["note"] = "gerador nao produziu nome (setor/lingua ausente)"
		return company
	company["name"] = name
	company["name_status"] = "present"
	company["name_basis"] = (
		"ficticio: BusinessNameGenerator/%s; semente absi(hash(\"%s:%s:%s\")) %% 100000"
		% [sector, iso3, sector, slot]
	)
	return company


## Prefere um nome que contenha um tipo/palavra do setor (ex.: "Mineradora",
## "Petroleira", "Companhia de Mineracao"), para a empresa nao sair so' como
## "Silva & Souza". Tenta sementes vizinhas (deterministico); se nenhuma
## servir, devolve o primeiro nome gerado (nao inventa nada).
func _utility_name(generator: BusinessNameGenerator, culture: String,
		sector: String, place: String, seed_value: int, markers: Array) -> String:
	var first := ""
	for attempt in 12:
		var name := generator.generate(culture, sector, place, seed_value + attempt)
		if name.is_empty():
			return first
		if first.is_empty():
			first = name
		if _has_marker(name, markers):
			return name
	return first


func _has_marker(name: String, markers: Array) -> bool:
	var low := name.to_lower()
	for marker: Variant in markers:
		var text := String(marker).to_lower()
		if not text.is_empty() and low.contains(text):
			return true
	return false


func _markers_for(code: String, sector: String, cache: Dictionary) -> Array:
	if code.is_empty():
		return []
	var key := code + ":" + sector
	if cache.has(key):
		return cache[key]
	var path := "res://data/definitions/culture/business_names/%s.json" % code
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	var markers: Array = []
	if typeof(data) == TYPE_DICTIONARY:
		var dictionary: Dictionary = data
		var word := String(((dictionary.get("sector_words", {}) as Dictionary)
				.get(sector, "")))
		if not word.is_empty():
			markers.append(word)
		for item: Variant in ((dictionary.get("types", {}) as Dictionary)
				.get(sector, [])):
			markers.append(String(item))
	cache[key] = markers
	return markers


func _load_ownership() -> Dictionary:
	var data: Variant = JSON.parse_string(
			FileAccess.get_file_as_string(OWNERSHIP_PATH))
	if typeof(data) != TYPE_DICTIONARY:
		return {}
	return data


func _rows_by_iso3(rows: Array) -> Dictionary:
	var out: Dictionary = {}
	for row: Dictionary in rows:
		var iso3 := String(row.get("id", "")).strip_edges()
		if not iso3.is_empty():
			out[iso3] = row
	return out


func _read_csv(path: String) -> Array:
	var text := FileAccess.get_file_as_string(path)
	var lines := text.split("\n", false)
	if lines.is_empty():
		return []
	var header := _split_csv(lines[0])
	var rows: Array = []
	for index in range(1, lines.size()):
		var line := lines[index].strip_edges()
		if line.is_empty():
			continue
		var values := _split_csv(line)
		var row: Dictionary = {}
		for col in header.size():
			row[header[col]] = values[col] if col < values.size() else ""
		rows.append(row)
	return rows


func _split_csv(line: String) -> Array:
	var out: Array = []
	var current := ""
	var in_quotes := false
	for index in line.length():
		var ch := line[index]
		if ch == "\"":
			in_quotes = not in_quotes
			continue
		if ch == "," and not in_quotes:
			out.append(current)
			current = ""
			continue
		current += ch
	out.append(current)
	return out
