extends SceneTree

## R3f -- default do bloco `rework.external` (fechamento do R3).
##   godot --headless --path . --script res://tools/rework_defaults_test.gd
##
## Duas provas, sem inicializar mundo (milissegundos):
##   1) `data/definitions/economy/rework.json` liga as seis flags do R3
##      (probe, national_layer, freight_owner, world_trade, services_grant, bop)
##      e mantem `grant_sunset=false` (alavanca politica) e os numeros
##      declarados (0,0025 / 1,0 / 0,005) inalterados;
##   2) o fallback COMPILADO do loader (`set_rework_params({})`, que e' o
##      definitions SEM o bloco `external` -- o "loader sem json") responde o
##      mesmo default. O struct `ExternalRework` de `sim/world_state.h`
##      continua OFF de proposito: ele e' o mundo legado sem definitions
##      (o CLI), como no R1/R2.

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
	sim = null

	if failures.is_empty():
		print("[rework_defaults] OK: 6 flags true no JSON e no loader; "
				+ "grant_sunset false; numeros declarados intactos.")
		quit(0)
	else:
		for failure in failures:
			push_error("[rework_defaults] " + failure)
		quit(1)
