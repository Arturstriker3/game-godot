extends RefCounted
class_name GroupNamer

## Nomeia os grupos econômicos pela cultura de origem.
##
## Porte fiel de `AiGroupInvestor::name_groups` (`gdextension/src/sim/ai/`)
## para uso depois que a IA passou a viver no C++: o núcleo não sabe cultura nem
## idioma, então só o NOME continua em GDScript. Nada aqui decide economia — a
## função lê o ranking de grupos do núcleo e devolve os nomes por
## `set_group_names`.
##
## O `place_by_nation` (opcional) dá o nome da cidade-sede usado nos padrões com
## `{place}`. Garante unicidade dentro do lote; o núcleo só armazena.

const CultureDb := preload("res://core/culture/culture_db.gd")
const BusinessNameGenerator := preload("res://core/culture/business_name_generator.gd")

## Setor do bem (goods.json) -> setor de nome de empresa (business_names).
## Extracao tem setor proprio (mining/oil_gas/forestry/livestock) conforme
## docs/economy/extraction_companies.md; `mining` e `wood` deixam de cair em
## "construction" ("Construtora"). `energy` continua neutro quando o bem
## dominante nao e' conhecido.
const SECTOR_TO_BUSINESS := {
	"agro": "wholesale", "food": "food_service", "mining": "mining",
	"energy": "energy", "metal": "construction",
	"machinery": "construction", "chemical": "construction",
	"wood": "forestry", "textile": "retail", "luxury": "retail",
	"packaging": "retail", "electronics": "it",
	"transport": "freight_logistics", "military": "professional_services",
	"construction": "construction", "primary": "wholesale",
	"industry": "construction", "state": "finance",
	"oil_gas": "oil_gas", "forestry": "forestry", "fishing": "fishing",
	"livestock": "livestock",
}

## Bem dominante do grupo -> setor de nome (spec 2.3.2). So' vale quando o
## grupo expoe o bem dominante (campo so' leitura `dominant_good` ou mapa
## opcional no chamador); sem ele, cai em SECTOR_TO_BUSINESS.
const GOOD_TO_BUSINESS := {
	"iron": "mining", "copper": "mining", "bauxite": "mining",
	"lead": "mining", "gold": "mining", "phosphate": "mining",
	"tungsten": "mining", "rare_earths": "mining", "sulfur": "mining",
	"diamond": "mining", "coal": "mining", "uranium": "mining",
	"oil": "oil_gas", "gas": "oil_gas", "wood": "forestry",
	"meat": "livestock",
}


## Resolve o setor de nome do grupo pelo setor do bem e, quando informado, pelo
## bem dominante. Regras da spec: mining -> mining; oil/gas -> oil_gas;
## wood -> forestry; food com meat dominante -> livestock; energy com oil/gas
## dominante -> oil_gas e com coal/uranium dominante -> mining. Fora disso o
## setor do bem decide.
static func business_sector_for(sector: String, dominant_good: String = "") -> String:
	var mapped := String(SECTOR_TO_BUSINESS.get(sector, "wholesale"))
	if dominant_good.is_empty():
		return mapped
	var good := dominant_good.to_lower()
	var good_sector := String(GOOD_TO_BUSINESS.get(good, ""))
	if good_sector.is_empty():
		return mapped
	if sector == "energy":
		if good == "oil" or good == "gas":
			return "oil_gas"
		if good == "coal" or good == "uranium":
			return "mining"
		return mapped
	if sector == "food" and good == "meat":
		return "livestock"
	if sector == "mining" and good_sector == "mining":
		return "mining"
	if sector == "wood" and good_sector == "forestry":
		return "forestry"
	return mapped


## Devolve quantos nomes o nucleo aplicou (0 = sem grupo, sem cultura ou sem
## dados de nome). `sim` e' a fachada `EconomySim`. `dominant_good_by_group`
## (opcional) mapeia group_id -> bem dominante quando o dicionario do grupo
## ainda nao traz o campo.
static func name_groups(sim: Object, place_by_nation: Dictionary = {},
		dominant_good_by_group: Dictionary = {}) -> int:
	if sim == null:
		return 0
	var groups: Array = []
	if sim.has_method("get_group_ranking"):
		groups = sim.get_group_ranking()
	elif sim.has_method("get_groups"):
		groups = sim.get_groups()
	if groups.is_empty():
		return 0
	if not BusinessNameGenerator.load_data() or not CultureDb.load_data():
		return 0
	var generator := BusinessNameGenerator.new()
	var names: Dictionary = {}
	var used: Dictionary = {}
	for group: Dictionary in groups:
		var id := String(group.get("id", ""))
		if id.is_empty():
			continue
		var origin := String(group.get("origin_nation", ""))
		var sector := String(group.get("sector", ""))
		var dominant_good := String(group.get("dominant_good", ""))
		if dominant_good.is_empty():
			dominant_good = String(dominant_good_by_group.get(id, ""))
		var culture := CultureDb.national_culture(origin)
		var business_sector := business_sector_for(sector, dominant_good)
		var place := String(place_by_nation.get(origin, ""))
		var seed_value := absi(hash(id)) % 100000
		var name := ""
		if culture != "" and BusinessNameGenerator.has_sector(
				BusinessNameGenerator.language_for(culture), business_sector):
			name = generator.generate(culture, business_sector, place, seed_value)
		if name.is_empty():
			# Fallback declarado: rótulo do setor + nação. Nunca inventa cultura.
			name = "%s %s" % [business_sector.capitalize(), origin]
		var key := name.to_lower()
		if used.has(key):
			var suffix := 2
			while used.has("%s %d" % [key, suffix]):
				suffix += 1
			name = "%s %d" % [name, suffix]
			key = name.to_lower()
		used[key] = true
		names[id] = name
	if names.is_empty():
		return 0
	return int(sim.set_group_names(names))
