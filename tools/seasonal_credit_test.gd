extends SceneTree

const SaveSchema := preload("res://core/economy/save_schema.gd")

## §13 (R6) - CREDITO DE SAFRA (custeio) no fixture AGRIA/PORTUS.
##
## Cobre em GDScript o contrato que o teste C++ (test_seasonal_credit.cpp) nao
## toca pelas portas do jogo:
##   - banco/credito: policy do banco publica os campos seasonal_credit_*,
##     set_bank_seasonal_credit(_policy) e o mesmo bank::lend do credito geral;
##   - status: bloco aditivo `seasonal_credit` (presente so' com estado/flag,
##     I6) com granted/outstanding/stamp_room/refused;
##   - save/round-trip: campos novos de Group (credit_season_*) e o carimbo de
##     City (agri_seasonal_credit_room) viajam no save v48; load no meio da
##     janela nao muda dividendo nem carimbo;
##   - agricultura: o carimbo nasce preso ao plano (crop_product/season) e e'
##     consumido/estornado ate' zerar no fechamento da janela.
##
## Roda pelo runner: powershell -File tools/run_tests.ps1 -List seasonal_credit_test

const GOODS_PATH := "res://data/definitions/economy/goods.json"
const RECIPES_PATH := "res://data/definitions/economy/recipes.json"
const NEEDS_PATH := "res://data/definitions/economy/needs.json"
const SERVICES_PATH := "res://data/definitions/economy/services.json"
const SECTOR_EMPLOYMENT_PATH := "res://data/definitions/economy/sector_employment.json"
const AGE_STRUCTURE_PATH := "res://data/definitions/population/age_structure_2026.json"
const BANK_CREDIT_PATH := "res://data/definitions/economy/bank_credit.json"
const MONEY_PATHS_PATH := "res://data/definitions/economy/money_paths.json"

const EPS := 1e-4
const LEVERAGE_CAP := 10.0
const PLAN_AREA_HA := 100000.0
const PLAN_YIELD_T_HA := 2.0
const PLAN_PLANT_START := 12
const PLAN_PLANT_END := 40
const DAYS_TO_CLOSE := 45

var _failures: Array[String] = []


func _init() -> void:
	_test_data_default()
	_test_default_off_is_absent()
	_test_policy_and_status()
	_test_grant_and_save_roundtrip()
	if _failures.is_empty():
		print("[safra] OK: credito de safra - policy, status, save round-trip "
			+ "e carimbo da agricultura no fixture AGRIA/PORTUS.")
		quit(0)
	else:
		print("[safra] FALHAS (%d):" % _failures.size())
		for failure: String in _failures:
			print(" - " + failure)
		quit(1)


func _fail(message: String) -> void:
	_failures.append(message)


func _check(name: String, ok: bool, detail: String = "") -> void:
	if not ok:
		_fail(name + ("" if detail.is_empty() else " (" + detail + ")"))


# --- dados -----------------------------------------------------------------
func _test_data_default() -> void:
	var data: Variant = _json(BANK_CREDIT_PATH)
	_check("dado bank_credit.json carrega", data is Dictionary, str(typeof(data)))
	if not (data is Dictionary):
		return
	var bank: Dictionary = data
	_check("flag seasonal_credit_enabled nasce FALSE no dado",
		bank.has("seasonal_credit_enabled")
			and not bool(bank.get("seasonal_credit_enabled", true)),
		"valor=" + str(bank.get("seasonal_credit_enabled")))
	_check("lead_days=10 no dado",
		int(bank.get("seasonal_credit_lead_days", -1)) == 10,
		str(bank.get("seasonal_credit_lead_days")))
	_check("revenue_share=0.5 no dado",
		absf(float(bank.get("seasonal_credit_revenue_share", -1.0)) - 0.5) <= 1e-12,
		str(bank.get("seasonal_credit_revenue_share")))
	_check("max_per_nation_day=24 no dado",
		int(bank.get("seasonal_credit_max_per_nation_day", -1)) == 24,
		str(bank.get("seasonal_credit_max_per_nation_day")))
	var manifest: Variant = _json(MONEY_PATHS_PATH)
	var paths: Array = []
	if manifest is Dictionary:
		if (manifest as Dictionary).get("paths", null) is Array:
			paths = (manifest as Dictionary).get("paths", [])
		elif (manifest as Dictionary).get("money_paths", null) is Array:
			paths = (manifest as Dictionary).get("money_paths", [])
	var serialized := JSON.stringify(manifest)
	for leaf: String in ["crisis.seasonal_credit_granted",
			"crisis.seasonal_credit_refunded",
			"crisis.seasonal_credit_repaid",
			"groups[*].credit_season_total",
			"groups[*].credit_season_outstanding",
			"groups[*].credit_season_today",
			"cities[*].agri_seasonal_credit_room[*].room"]:
		_check("manifesto money_paths tem " + leaf, serialized.contains(leaf),
			"paths=%d" % paths.size())


# --- status OFF (I6) -------------------------------------------------------
func _test_default_off_is_absent() -> void:
	var sim = _world()
	var status: Dictionary = sim.get_status()
	_check("OFF: status nao publica seasonal_credit",
		not status.has("seasonal_credit"),
		"keys=" + str(status.get("seasonal_credit", null)))
	var policy: Dictionary = sim.get_bank_status().get("policy", {})
	_check("OFF: policy nao publica seasonal_credit_enabled",
		not policy.has("seasonal_credit_enabled"),
		str(policy.get("seasonal_credit_enabled", null)))
	var save: Dictionary = sim.to_dict()
	var banks: Dictionary = save.get("banks", {})
	_check("OFF: save nao grava seasonal_credit_enabled",
		not banks.has("seasonal_credit_enabled"),
		str(banks.keys()))
	var crisis: Dictionary = save.get("crisis", {})
	for key: String in crisis.keys():
		_check("OFF: crisis sem contador " + key,
			not key.begins_with("seasonal_credit_"), key)
	for group: Dictionary in save.get("groups", []):
		for key: String in group.keys():
			_check("OFF: grupo sem campo " + key,
				not key.begins_with("credit_season_"), key)
	for city: Dictionary in save.get("cities", []):
		_check("OFF: cidade sem carimbo de safra",
			not city.has("agri_seasonal_credit_room"),
			String(city.get("id", "")))


# --- banco/credito + status ON --------------------------------------------
func _test_policy_and_status() -> void:
	var sim = _world()
	sim.set_bank_seasonal_credit(true)
	var policy: Dictionary = sim.get_bank_status().get("policy", {})
	_check("ON: policy publica seasonal_credit_enabled",
		bool(policy.get("seasonal_credit_enabled", false)))
	_check("ON: policy publica lead/share/max defaults",
		int(policy.get("seasonal_credit_lead_days", -1)) == 10
			and absf(float(policy.get("seasonal_credit_revenue_share", -1.0))
				- 0.5) <= 1e-12
			and int(policy.get("seasonal_credit_max_per_nation_day", -1)) == 24,
		"%s/%s/%s" % [policy.get("seasonal_credit_lead_days"),
			policy.get("seasonal_credit_revenue_share"),
			policy.get("seasonal_credit_max_per_nation_day")])
	sim.set_bank_seasonal_credit_policy(7, 0.25, 3)
	policy = sim.get_bank_status().get("policy", {})
	_check("set_bank_seasonal_credit_policy reflete no status",
		int(policy.get("seasonal_credit_lead_days", -1)) == 7
			and absf(float(policy.get("seasonal_credit_revenue_share", -1.0))
				- 0.25) <= 1e-12
			and int(policy.get("seasonal_credit_max_per_nation_day", -1)) == 3,
		"%s/%s/%s" % [policy.get("seasonal_credit_lead_days"),
			policy.get("seasonal_credit_revenue_share"),
			policy.get("seasonal_credit_max_per_nation_day")])
	var seasonal: Dictionary = sim.get_status().get("seasonal_credit", {})
	for key: String in ["enabled", "granted", "count", "refunded", "repaid",
			"defaults", "outstanding", "stamp_room", "refused"]:
		_check("status ON tem chave seasonal_credit." + key,
			seasonal.has(key), str(seasonal.keys()))
	_check("status ON habilitado e zerado",
		bool(seasonal.get("enabled", false))
			and int(seasonal.get("count", -1)) == 0
			and absf(float(seasonal.get("granted", -1.0))) <= EPS
			and absf(float(seasonal.get("stamp_room", -1.0))) <= EPS,
		str(seasonal))
	sim.set_bank_seasonal_credit(false)
	policy = sim.get_bank_status().get("policy", {})
	_check("OFF apos ON: policy omite bloco de safra",
		not policy.has("seasonal_credit_enabled"),
		str(policy.get("seasonal_credit_enabled", null)))


# --- concessao, save, round-trip, agricultura ------------------------------
func _test_grant_and_save_roundtrip() -> void:
	var sim = _world()
	sim.set_bank_credit(true)
	sim.set_bank_policy(0.02, LEVERAGE_CAP, 2.0, 30, 0.5)
	sim.set_bank_capital("DEMO", 1000000.0)
	sim.set_bank_seasonal_credit(true)
	sim.set_bank_seasonal_credit_policy(10, 0.5, 24)
	# Fixture: no primeiro tick o calendario ve' doy 2; plant_start=12 =>
	# plant_delta=10 == lead (a cadencia e' o proprio CropPlan).
	sim.set_crop_plan("AGRIA", "wheat", PLAN_AREA_HA, PLAN_YIELD_T_HA, [{
		"plant_start": PLAN_PLANT_START,
		"plant_end": PLAN_PLANT_END,
		"harvest_start": 100,
		"harvest_end": 140,
		"share": 1.0,
	}])
	sim.set_fertilizer_n("AGRIA", "wheat", 30.0)
	var money_before := float(sim.get_status().get("money_total", 0.0))
	var status: Dictionary = sim.tick_day()
	_check("tick 1 sem violacao de invariante",
		Array(status.get("invariant_violations", [])).is_empty(),
		str(status.get("invariant_violations", [])))
	var seasonal: Dictionary = sim.get_status().get("seasonal_credit", {})
	var granted := float(seasonal.get("granted", 0.0))
	_check("concessao no dia da cadencia (count=1)",
		int(seasonal.get("count", 0)) == 1, str(seasonal))
	_check("granted > 0", granted > 0.0, "%.4f" % granted)
	_check("outstanding == granted",
		absf(float(seasonal.get("outstanding", 0.0)) - granted) <= EPS,
		"outstanding=%s granted=%.4f" % [seasonal.get("outstanding"), granted])
	_check("stamp_room == granted",
		absf(float(seasonal.get("stamp_room", 0.0)) - granted) <= EPS,
		"stamp=%s granted=%.4f" % [seasonal.get("stamp_room"), granted])
	_check("sem defaults na concessao",
		int(seasonal.get("defaults", -1)) == 0, str(seasonal.get("defaults")))
	var banks_total: Dictionary = sim.get_bank_status().get("totals", {})
	# O servicing do mesmo dia ja' amortiza um pouco o principal; o claim nasce
	# pelo concedido e fica no patamar de granted (tolera a fracao amortizada).
	_check("loans do banco sobem com a concessao",
		float(banks_total.get("loans", 0.0)) >= granted * 0.99,
		"loans=%s granted=%.4f" % [banks_total.get("loans"), granted])
	_check("divida dos grupos sobem com a concessao",
		float(banks_total.get("group_debt", 0.0)) >= granted * 0.99,
		"debt=%s granted=%.4f" % [banks_total.get("group_debt"), granted])
	var invariant: Dictionary = sim.get_balance_status().get("invariant", {})
	_check("identidade financeira fecha com a concessao",
		bool(invariant.get("ok", false)),
		"financial_sum=" + str(invariant.get("financial_sum")))
	_check("money_total cresce com o credito bancario (M1)",
		float(sim.get_status().get("money_total", 0.0)) >= money_before,
		"antes=%.4f depois=%.4f" % [money_before,
			float(sim.get_status().get("money_total", 0.0))])

	var save: Dictionary = sim.to_dict()
	_check("save v atual", int(save.get("version", 0)) == SaveSchema.current(),
		str(save.get("version")))
	var banks_save: Dictionary = save.get("banks", {})
	_check("save grava banks.seasonal_credit_enabled=true",
		bool(banks_save.get("seasonal_credit_enabled", false)),
		str(banks_save.keys()))
	var crisis_save: Dictionary = save.get("crisis", {})
	for key: String in ["seasonal_credit_granted", "seasonal_credit_refunded",
			"seasonal_credit_repaid", "seasonal_credit_count",
			"seasonal_credit_defaults", "seasonal_credit_day",
			"seasonal_credit_per_nation", "seasonal_credit_refused"]:
		_check("save crisis grava " + key, crisis_save.has(key),
			str(crisis_save.keys()))
	var group_saved := false
	for entry: Dictionary in save.get("groups", []):
		if not entry.has("credit_season_total"):
			continue
		group_saved = true
		for key: String in ["credit_season_total", "credit_season_outstanding",
				"credit_season_today", "credit_season_count",
				"credit_season_day"]:
			_check("grupo grava " + key, entry.has(key), str(entry.keys()))
		_check("credit_season_* sao ticks inteiros (save v48)",
			typeof(entry.get("credit_season_total")) == TYPE_INT
				and typeof(entry.get("credit_season_outstanding")) == TYPE_INT,
			"total=%s out=%s" % [typeof(entry.get("credit_season_total")),
				typeof(entry.get("credit_season_outstanding"))])
		_check("credit_season_outstanding == granted em ticks",
			absi(int(entry.get("credit_season_outstanding", 0))
				- int(round(granted * 10000.0))) <= 1,
			"out=%s granted=%.4f" % [entry.get("credit_season_outstanding"),
				granted])
	var stamp_saved := false
	for city: Dictionary in save.get("cities", []):
		if String(city.get("id", "")) != "AGRIA":
			continue
		var stamps: Array = city.get("agri_seasonal_credit_room", [])
		_check("AGRIA grava carimbo de safra", not stamps.is_empty(),
			"stamps=%d" % stamps.size())
		for stamp: Dictionary in stamps:
			stamp_saved = true
			_check("carimbo fertilizer -> crop_product wheat",
				String(stamp.get("product", "")) == "fertilizer"
					and String(stamp.get("crop_product", "")) == "wheat",
				str(stamp))
			_check("carimbo guarda safra/grupo/banco/fechamento",
				int(stamp.get("season", -1)) == 0
					and not String(stamp.get("group_id", "")).is_empty()
					and not String(stamp.get("bank_id", "")).is_empty()
					and int(stamp.get("close_day", -1)) > 0,
				str(stamp))
			_check("carimbo room e' ticks inteiros",
				typeof(stamp.get("room")) == TYPE_INT
					and int(stamp.get("room", 0)) > 0,
				"room=%s" % [typeof(stamp.get("room"))])
	_check("grupo com credit_season no save", group_saved)
	_check("cidade com carimbo no save", stamp_saved)

	# Round-trip bit-exato do save + status.
	var loaded = _restore(save)
	_check("round-trip: save bit-exato",
		JSON.stringify(loaded.to_dict()) == JSON.stringify(save), "difere")
	_check("round-trip: status seasonal_credit identico",
		JSON.stringify(loaded.get_status().get("seasonal_credit", {}))
			== JSON.stringify(sim.get_status().get("seasonal_credit", {})),
		"recarga=" + str(loaded.get_status().get("seasonal_credit", {})))

	# Load no meio da janela: continua o dia a dia e o estado publicado
	# (inclusive dividendo do banco em get_bank_status) tem de bater com a
	# linha direta; o carimbo da agricultura zera ao fechar a janela.
	var diverged := ""
	for day in DAYS_TO_CLOSE:
		sim.tick_day()
		loaded.tick_day()
		var left := _credit_snapshot(sim)
		var right := _credit_snapshot(loaded)
		if JSON.stringify(left) != JSON.stringify(right):
			diverged = "dia %d: %s != %s" % [day + 2,
				JSON.stringify(left).left(400),
				JSON.stringify(right).left(400)]
			break
	_check("load no meio da janela nao muda carimbo nem banco/dividendo",
		diverged.is_empty(), diverged)
	var final_seasonal: Dictionary = sim.get_status().get("seasonal_credit", {})
	_check("janela fechada: carimbo zerado (consumido/estornado)",
		absf(float(final_seasonal.get("stamp_room", -1.0))) <= EPS,
		str(final_seasonal))
	_check("sem defaults no fechamento da janela",
		int(final_seasonal.get("defaults", -1)) == 0, str(final_seasonal))
	var final_status: Dictionary = sim.get_status()
	_check("mundo continua sem violacao de invariante no fechamento",
		Array(final_status.get("invariant_violations", [])).is_empty(),
		str(final_status.get("invariant_violations", [])))


# --- helpers ---------------------------------------------------------------
## Fatia do save/status que o credito de safra controla: contadores do bloco
## crisis, campos por grupo, carimbo por cidade, bloco seasonal_credit e o que
## o banco paga de dividendo/calote. Isola o round-trip da feature do ruido
## nao persistido do resto do fixture (ex.: caixa do grupo no dia seguinte).
func _credit_snapshot(sim) -> Dictionary:
	var save: Dictionary = sim.to_dict()
	var crisis: Dictionary = {}
	var crisis_save: Dictionary = save.get("crisis", {})
	for key: String in crisis_save.keys():
		if key.begins_with("seasonal_credit_"):
			crisis[key] = crisis_save[key]
	var groups: Array = []
	for entry: Dictionary in save.get("groups", []):
		var row: Dictionary = {"id": String(entry.get("id", ""))}
		for key: String in entry.keys():
			if key.begins_with("credit_season_"):
				row[key] = entry[key]
		groups.append(row)
	var cities: Array = []
	for entry: Dictionary in save.get("cities", []):
		var row: Dictionary = {"id": String(entry.get("id", ""))}
		if entry.has("agri_seasonal_credit_room"):
			row["agri_seasonal_credit_room"] = entry["agri_seasonal_credit_room"]
		cities.append(row)
	var totals: Dictionary = sim.get_bank_status().get("totals", {})
	var banks: Array = []
	for row: Dictionary in sim.get_bank_status().get("banks", []):
		banks.append({
			"id": String(row.get("id", "")),
			"dividends": float(row.get("dividends", 0.0)),
			"defaults": int(row.get("defaults", 0)),
			"loans": float(row.get("loans", 0.0)),
		})
	return {
		"seasonal": sim.get_status().get("seasonal_credit", {}),
		"crisis": crisis,
		"groups": groups,
		"cities": cities,
		"dividends": float(totals.get("dividends", 0.0)),
		"defaults": int(totals.get("defaults", 0)),
		"banks": banks,
	}


func _demo_currencies() -> Dictionary:
	return {
		"regime": "peg",
		"currencies": [{
			"code": "DEM", "name": "Demo", "symbol": "D",
			"nations": ["DEMO"], "rate_per_anchor": 1.0, "rate": 1.0,
			"base_rate": 1.0,
		}],
	}


func _world(days: int = 0):
	var sim = EconomySim.new()
	_load_chains(sim)
	sim.set_currencies(_demo_currencies())
	sim.initialize_scenario()
	for day in days:
		sim.tick_day()
	return sim


func _restore(data: Dictionary):
	var sim = EconomySim.new()
	_load_chains(sim)
	sim.set_currencies(_demo_currencies())
	sim.from_dict(data)
	# Definicoes de safra viajam no bloco `definitions` (fora do to_dict), como
	# no caminho do autoload; reaplicadas antes de continuar o dia.
	sim.set_crop_plan("AGRIA", "wheat", PLAN_AREA_HA, PLAN_YIELD_T_HA, [{
		"plant_start": PLAN_PLANT_START,
		"plant_end": PLAN_PLANT_END,
		"harvest_start": 100,
		"harvest_end": 140,
		"share": 1.0,
	}])
	sim.set_fertilizer_n("AGRIA", "wheat", 30.0)
	# Parametros de regra nao sao estado salvo: reaplicados como no c3/c4.
	sim.set_bank_policy(0.02, LEVERAGE_CAP, 2.0, 30, 0.5)
	sim.set_bank_seasonal_credit_policy(10, 0.5, 24)
	return sim


func _load_chains(sim) -> void:
	sim.set_goods(_json(GOODS_PATH))
	sim.set_recipes(_json(RECIPES_PATH))
	sim.set_needs(_json(NEEDS_PATH))
	sim.set_services(_json(SERVICES_PATH))
	sim.set_sector_employment(_json(SECTOR_EMPLOYMENT_PATH))
	sim.set_age_structure(_json(AGE_STRUCTURE_PATH))


func _json(path: String) -> Variant:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("nao abriu " + path)
		return {}
	return JSON.parse_string(file.get_as_text())
