extends SceneTree

## R3f -- default do bloco `rework.external` (fechamento do R3) + R4c1
## (flip do `rework.prices`).
##   godot --headless --path . --script res://tools/rework_defaults_test.gd
##
## Duas provas, sem inicializar mundo (milissegundos):
##   1) `data/definitions/economy/rework.json` liga as seis flags do R3
##      (probe, national_layer, freight_owner, world_trade, services_grant, bop)
##      e mantem `grant_sunset=false` (alavanca politica) e os numeros
##      declarados (0,0025 / 1,0 / 0,005) inalterados; desde o R4c1 tambem liga
##      `prices.floor_cost` e mantem `prices.arbitrage=false` (D17);
##   2) o fallback COMPILADO do loader (`set_rework_params({})`, que e' o
##      definitions SEM os blocos `external`/`prices` -- o "loader sem json")
##      responde o mesmo default do R3 e mantem `prices` todo OFF (o mundo
##      legado do CLI), como no R1/R2/R3.

const REWORK_PATH := "res://data/definitions/economy/rework.json"
const DEFAULT_TRUE_FLAGS := [
	"probe",
	"national_layer",
	"freight_owner",
	"world_trade",
	"services_grant",
	"bop",
]


func _init() -> void:
	_run.call_deferred()


func _check_flags(source: String, external: Dictionary,
		failures: Array[String]) -> void:
	for flag in DEFAULT_TRUE_FLAGS:
		if not bool(external.get(flag, false)):
			failures.append("%s: external.%s deveria ser true" % [source, flag])
	if bool(external.get("grant_sunset", true)):
		failures.append("%s: grant_sunset deveria continuar false" % source)
	if not is_equal_approx(float(external.get("grant_share_cap", 0.0)), 0.0025):
		failures.append("%s: grant_share_cap fora do default declarado"
				% source)
	if not is_equal_approx(
			float(external.get("position_cap_multiple", 0.0)), 1.0):
		failures.append("%s: position_cap_multiple fora do default declarado"
				% source)
	if not is_equal_approx(
			float(external.get("transport_cash_return_daily_frac", 0.0)),
			0.005):
		failures.append("%s: transport_cash_return_daily_frac fora do default"
				% source)


## R4a0 (rework.prices): a sub-fase entrou sha-neutra, com as flags
## COMPILADAS OFF. O R4c1 (30/11) liga `floor_cost` no JSON do jogo; o
## `arbitrage` segue false e o loader sem o bloco (fallback compilado) segue
## tudo OFF. O teste cobra os dois caminhos: JSON com floor ON / loader OFF.
func _check_prices(source: String, prices: Dictionary,
		failures: Array[String], expect_floor: bool) -> void:
	if bool(prices.get("floor_cost", false)) != expect_floor:
		failures.append("%s: prices.floor_cost deveria ser %s"
				% [source, "true" if expect_floor else "false"])
	if bool(prices.get("arbitrage", false)):
		failures.append("%s: prices.arbitrage deveria ser false" % source)
	# R4b-2: sub-parametro da venda; default true (so' age com arbitrage on).
	if not bool(prices.get("arb_sell", true)):
		failures.append("%s: prices.arb_sell deveria ser true" % source)
	if bool(prices.get("arb_food", false)):
		failures.append("%s: prices.arb_food deveria ser false" % source)
	if not is_equal_approx(float(prices.get("arb_min_spread", 0.05)), 0.05):
		failures.append("%s: prices.arb_min_spread fora do default" % source)
	if not is_equal_approx(float(prices.get("arb_cover_days", 1.0)), 1.0):
		failures.append("%s: prices.arb_cover_days fora do default" % source)
	if not is_equal_approx(float(prices.get("arb_min_cover_days", 0.5)), 0.5):
		failures.append("%s: prices.arb_min_cover_days fora do default" % source)
	if not is_equal_approx(float(prices.get("bubble_multiple", 3.0)), 3.0):
		failures.append("%s: prices.bubble_multiple fora do default" % source)


func _run() -> void:
	var failures: Array[String] = []

	# 1) O JSON do jogo.
	var file := FileAccess.open(REWORK_PATH, FileAccess.READ)
	if file == null:
		push_error("[rework_defaults] nao abriu " + REWORK_PATH)
		quit(1)
		return
	var parsed: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	if parsed is not Dictionary:
		push_error("[rework_defaults] JSON ilegivel: " + REWORK_PATH)
		quit(1)
		return
	_check_flags("rework.json",
			(parsed as Dictionary).get("external", {}), failures)
	# R4c1: o JSON do jogo liga o piso do preco (floor_cost) e mantem a
	# arbitragem desligada (D17).
	_check_prices("rework.json",
			(parsed as Dictionary).get("prices", {}), failures, true)
	if not (parsed as Dictionary).has("prices"):
		failures.append("rework.json: bloco prices ausente (R4c1 ligou "
				+ "floor_cost no default)")

	# 2) O loader compilado sem o bloco `external`.
	if not ClassDB.class_exists("EconomySim"):
		push_error("[rework_defaults] EconomySim ausente (GDExtension nao "
				+ "carregada)")
		quit(1)
		return
	var sim: Object = ClassDB.instantiate("EconomySim")
	if sim == null or not sim.has_method("set_rework_params"):
		push_error("[rework_defaults] EconomySim sem set_rework_params")
		quit(1)
		return
	sim.call("set_rework_params", {})
	var params: Dictionary = sim.call("get_rework_params")
	_check_flags("loader sem json", params.get("external", {}), failures)
	_check_prices("loader sem json", params.get("prices", {}), failures, false)

	# R4b-1: combinacoes invalidas sao desligadas com motivo publicado, como
	# o contrato do plano §4.1 exige.
	sim.call("set_rework_params", {
		"external": {"national_layer": false},
		"prices": {"arbitrage": true},
	})
	var invalid: Dictionary = sim.call("get_rework_params")
	var invalid_prices: Dictionary = invalid.get("prices", {})
	if bool(invalid_prices.get("arbitrage", true)):
		failures.append("loader: arbitrage sem national_layer deveria ser false")
	if String(invalid_prices.get("config_note", "")) == "":
		failures.append("loader: arbitrage invalida sem config_note")
	sim.call("set_rework_params", {"prices": {"arb_food": true}})
	var no_food: Dictionary = sim.call("get_rework_params")
	var no_food_prices: Dictionary = no_food.get("prices", {})
	if bool(no_food_prices.get("arb_food", true)):
		failures.append("loader: arb_food=true deveria ser sanitizado para false")
	if String(no_food_prices.get("config_note", "")) == "":
		failures.append("loader: arb_food invalido sem config_note")
	sim = null

	if failures.is_empty():
		print("[rework_defaults] OK: 6 flags true no JSON e no loader; "
				+ "grant_sunset false; numeros declarados intactos; "
				+ "prices.floor_cost true no JSON / false no loader; "
				+ "prices.arbitrage false nos dois (D17).")
		quit(0)
	else:
		for failure in failures:
			push_error("[rework_defaults] " + failure)
		quit(1)
