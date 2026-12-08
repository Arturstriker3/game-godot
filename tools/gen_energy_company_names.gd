extends SceneTree

## Gera o catálogo FICTÍCIO de empresas de ENERGIA por nação (setor `energy`).
##
## Mesmo desenho de `tools/gen_bank_names.gd` (C4): o dado real/estrutural fica
## no jogo; o NOME sai do sistema de nomes (`BusinessNameGenerator`, setor
## `energy`, cultura da nação + capital) com semente determinística por
## nação + papel (`absi(hash("<ISO3>:<slot>")) % 100000`). Nenhum nome real é
## gerado nem lido de lista paralela.
##
## Papéis (default de design, ajustável pelo consumidor):
##   national  — 1 campeã nacional (dono estatal), `{place}` = capital;
##   regional1..3 — 3 regionais (dono nacional), sem `{place}`;
##   private1..2  — 2 privadas (dono nacional), sem `{place}`.
## A contagem é parâmetro de jogo, não afirmação sobre o mundo real.
##
## Saída: `data/definitions/energy/companies.json` (catálogo de runtime do
## pagador/usinas privadas). Rode depois de regenerar os JSONs de língua.
##
## Uso:
##   godot --headless --path . --script res://tools/gen_energy_company_names.gd

const CultureDb := preload("res://core/culture/culture_db.gd")
const BusinessNameGenerator := preload("res://core/culture/business_name_generator.gd")

const NATIONS_CSV := "res://data/definitions/world/out/nations.csv"
const OUT_DIR := "res://data/definitions/energy"
const OUT_PATH := OUT_DIR + "/companies.json"

const SECTOR := "energy"

## Ordem fixa: a semente e o registro de unicidade dependem dela.
const SLOTS: Array[Dictionary] = [
	{"slot": "national", "role": "national", "owner_kind": "state"},
	{"slot": "regional1", "role": "regional", "owner_kind": "national"},
	{"slot": "regional2", "role": "regional", "owner_kind": "national"},
	{"slot": "regional3", "role": "regional", "owner_kind": "national"},
	{"slot": "private1", "role": "private", "owner_kind": "national"},
	{"slot": "private2", "role": "private", "owner_kind": "national"},
]


func _initialize() -> void:
	var ok := true
	if not CultureDb.load_data():
		push_error("CultureDb não carregou")
		ok = false
	if not BusinessNameGenerator.load_data():
		push_error("BusinessNameGenerator não carregou")
		ok = false
	if not BusinessNameGenerator.has_sector("pt", SECTOR):
		push_error("setor '%s' ausente: regenere os JSONs de língua (builder)" % SECTOR)
		ok = false
	if not ok:
		quit(1)
		return

	var rows := _read_csv(NATIONS_CSV)
	var by_iso3 := _rows_by_iso3(rows)
	var generator := BusinessNameGenerator.new()
	var markers_by_code: Dictionary = {}
	var missing_culture: Array = []
	var no_name: Array = []
	var nations: Dictionary = {}

	var iso3_list: Array = by_iso3.keys()
	iso3_list.sort()
	for iso3: String in iso3_list:
		var row: Dictionary = by_iso3[iso3]
		var capital := String(row.get("capital", "")).strip_edges()
		var culture := CultureDb.national_culture(iso3)
		if culture.is_empty() and not missing_culture.has(iso3):
			missing_culture.append(iso3)
		var markers := _markers_for(BusinessNameGenerator.language_for(culture), markers_by_code)
		var companies: Array = []
		for spec: Dictionary in SLOTS:
			var slot := String(spec["slot"])
			var role := String(spec["role"])
			# A campeã nacional usa a capital; regionais/privadas não, para
			# variar o nome sem repetir a mesma cidade seis vezes.
			var place := capital if role == "national" else ""
			var company := _company(generator, iso3, slot, role, String(spec["owner_kind"]),
					culture, place, markers, missing_culture, no_name)
			companies.append(company)
		nations[iso3] = {"culture": culture, "companies": companies}

	var payload := {
		"version": 1,
		"note": ("Nomes FICTÍCIOS de empresa de energia gerados por "
				+ "BusinessNameGenerator (setor energy) a partir da cultura da nação "
				+ "e da capital. Não contém nome real; catálogo de runtime do "
				+ "pagador/usinas privadas."),
		"generated_at": Time.get_date_string_from_system(true),
		"generator": "tools/gen_energy_company_names.gd",
		"names_source": "core/culture/business_name_generator.gd (setor energy)",
		"sector": SECTOR,
		"seed_formula": "absi(hash(\"<ISO3>:<slot>\")) % 100000 (mesmo formato dos bancos)",
		"slots": SLOTS,
		"nations": nations,
		"coverage": {
			"nations": nations.size(),
			"companies": nations.size() * SLOTS.size(),
			"national": nations.size(),
			"regional": nations.size() * 3,
			"private": nations.size() * 2,
			"no_data": no_name.size(),
		},
		"missing_culture": missing_culture,
		"no_name": no_name,
	}

	DirAccess.make_dir_recursive_absolute(OUT_DIR)
	var file := FileAccess.open(OUT_PATH, FileAccess.WRITE)
	if file == null:
		push_error("não consegui escrever %s" % OUT_PATH)
		quit(1)
		return
	file.store_string(JSON.stringify(payload, "  ") + "\n")
	file.close()

	print("nations=%d companies=%d missing_culture=%s no_name=%s used=%d" % [
		nations.size(), nations.size() * SLOTS.size(), str(missing_culture),
		str(no_name), generator.used_count(),
	])
	quit(0)


## Gera uma empresa. Sem cultura ou sem nome, a ausência é declarada
## (`name_status = "no_data"`), nunca preenchida por chute.
func _company(generator: BusinessNameGenerator, iso3: String, slot: String,
		role: String, owner_kind: String, culture: String, place: String,
		markers: Array, missing_culture: Array, no_name: Array) -> Dictionary:
	var seed_value := int(absi(hash(iso3 + ":" + slot)) % 100000)
	var company := {
		"id": "%s-%s" % [iso3, slot],
		"role": role,
		"owner_kind": owner_kind,
		"name": "",
		"name_status": "no_data",
		"name_basis": "",
	}
	if culture.is_empty():
		if not missing_culture.has(iso3):
			missing_culture.append(iso3)
		no_name.append("%s:%s" % [iso3, slot])
		company["note"] = "cultura da nação ausente em culture_language.json"
		return company
	var name := _utility_name(generator, culture, place, seed_value, markers)
	if name.is_empty():
		no_name.append("%s:%s" % [iso3, slot])
		company["note"] = "gerador não produziu nome (setor/língua ausente)"
		return company
	company["name"] = name
	company["name_status"] = "present"
	company["name_basis"] = (
		"fictício: BusinessNameGenerator/%s; semente absi(hash(\"%s:%s\")) %% 100000"
		% [SECTOR, iso3, slot]
	)
	return company


## Prefere um nome que contenha um tipo/palavra do setor `energy` (ex.:
## "Companhia de Energia", "Central Elétrica", "Energia Solar"), para a empresa
## não sair só como "Silva & Souza". Tenta sementes vizinhas (determinístico);
## se nenhuma servir, devolve o primeiro nome gerado (não inventa nada).
func _utility_name(generator: BusinessNameGenerator, culture: String, place: String,
		seed_value: int, markers: Array) -> String:
	var first := ""
	for attempt in 12:
		var name := generator.generate(culture, SECTOR, place, seed_value + attempt)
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


## Marcadores romanizados do setor `energy` para a língua (tipos + palavra),
## lidos do MESMO JSON que o gerador usa. Cache por código de língua.
func _markers_for(code: String, cache: Dictionary) -> Array:
	if code.is_empty():
		return []
	if cache.has(code):
		return cache[code]
	var path := "res://data/definitions/culture/business_names/%s.json" % code
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	var markers: Array = []
	if typeof(data) == TYPE_DICTIONARY:
		var dictionary: Dictionary = data
		var word := String((dictionary.get("sector_words", {}) as Dictionary).get("energy", ""))
		if not word.is_empty():
			markers.append(word)
		for item: Variant in (dictionary.get("types", {}) as Dictionary).get("energy", []):
			markers.append(String(item))
	cache[code] = markers
	return markers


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
