extends SceneTree

## R3f -- default do bloco `rework.external` (fechamento do R3) + R4c2
## (flip do `rework.prices`).
##   godot --headless --path . --script res://tools/rework_defaults_test.gd
##
## Duas provas, sem inicializar mundo (milissegundos):
##   1) `data/definitions/economy/rework.json` liga as seis flags do R3
##      (probe, national_layer, freight_owner, world_trade, services_grant, bop)
##      e mantem `grant_sunset=false` (alavanca politica) e os numeros
##      declarados (0,0025 / 1,0 / 0,005) inalterados; desde o R4c2 tambem liga
##      `prices.floor_cost` e `prices.arbitrage`, e grava `prices.arb_sell=false`
##      explicito (a perna de venda NAO e promovida, D17; o default compilado
##      do sub-parametro e' true, entao o JSON precisa desliga-lo);
##   2) o fallback COMPILADO do loader (`set_rework_params({})`, que e' o
##      definitions SEM os blocos `external`/`prices` -- o "loader sem json")
##      responde o mesmo default do R3 e mantem `prices` todo OFF (o mundo
##      legado do CLI), com `arb_sell` no default compilado true, como no
##      R1/R2/R3.
##   R6a (03/12/2026): o JSON do jogo liga `basket_split` (flip do default) e o
##   loader sem json mantem o fallback compilado false (caminho legado).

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
## COMPILADAS OFF. O R4c2 (01/12) liga `floor_cost` e `arbitrage` no JSON do
## jogo e grava `arb_sell=false` (venda nao promovida, D17); o loader sem o
## bloco (fallback compilado) segue tudo OFF, com `arb_sell` no default
## compilado true. O teste cobra os dois caminhos.
func _check_prices(source: String, prices: Dictionary,
		failures: Array[String], expect_floor: bool,
		expect_arbitrage: bool, expect_arb_sell: bool) -> void:
	if bool(prices.get("floor_cost", false)) != expect_floor:
		failures.append("%s: prices.floor_cost deveria ser %s"
				% [source, "true" if expect_floor else "false"])
	if bool(prices.get("arbitrage", false)) != expect_arbitrage:
		failures.append("%s: prices.arbitrage deveria ser %s"
				% [source, "true" if expect_arbitrage else "false"])
	# R4b-2: sub-parametro da venda; default compilado true. O JSON do jogo
	# grava false explicito (D17); o loader sem bloco mantem o default.
	if bool(prices.get("arb_sell", true)) != expect_arb_sell:
		failures.append("%s: prices.arb_sell deveria ser %s"
				% [source, "true" if expect_arb_sell else "false"])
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
	# R4c2: o JSON do jogo liga o piso (floor_cost) e a arbitragem de compra
	# (arbitrage) e desliga a perna de venda (arb_sell=false, D17).
	_check_prices("rework.json",
			(parsed as Dictionary).get("prices", {}), failures,
			true, true, false)
	if not (parsed as Dictionary).has("prices"):
		failures.append("rework.json: bloco prices ausente (R4c2 ligou "
				+ "floor_cost e arbitrage no default)")
	# R6a: o flip do default liga a reparticao corrigida no JSON do jogo.
	if not bool((parsed as Dictionary).get("basket_split", false)):
		failures.append("rework.json: basket_split deveria ser true (flip R6a)")
	# R6c: a flag da informalidade endogena e' default FALSE e nao foi virada.
	if bool((parsed as Dictionary).get("informality_endogenous", true)):
		failures.append("rework.json: informality_endogenous deveria ser false "
				+ "(sem flip ate R6d)")
	# R6d: o subemprego D4 e' default FALSE e nao foi virado (sem flip).
	if bool((parsed as Dictionary).get("underemployment", true)):
		failures.append("rework.json: underemployment deveria ser false "
				+ "(sem flip nesta leva)")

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
	_check_prices("loader sem json", params.get("prices", {}), failures,
			false, false, true)
	# R6a: sem o JSON o loader cai no fallback compilado false (legado).
	if bool(params.get("basket_split", true)):
		failures.append("loader sem json: basket_split deveria ser false "
				+ "(fallback compilado)")
	# R6c: fallback compilado da informalidade endogena tambem e' false.
	if bool(params.get("informality_endogenous", true)):
		failures.append("loader sem json: informality_endogenous deveria ser "
				+ "false (fallback compilado)")
	# R6d: fallback compilado do subemprego tambem e' false.
	if bool(params.get("underemployment", true)):
		failures.append("loader sem json: underemployment deveria ser "
				+ "false (fallback compilado)")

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
				+ "prices floor_cost+arbitrage true e arb_sell false no "
				+ "JSON; loader sem json com prices tudo OFF e arb_sell "
				+ "true (default compilado); basket_split true no JSON e "
				+ "false no loader sem json.")
		quit(0)
	else:
		for failure in failures:
			push_error("[rework_defaults] " + failure)
		quit(1)
