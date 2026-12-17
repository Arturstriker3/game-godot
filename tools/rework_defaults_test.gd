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
##   ESCALA (06/12/2026): o flip do nucleo liga as nove flags no JSON do jogo
##   (services_demand, day0_realistic, informality_endogenous, underemployment,
##   investment_endogenous, investment_endogenous_industry (b2),
##   service_tail_aggregate, basket_reanchor e food_price_anchor.enabled).
##   FLIP DA INDUSTRIA (07/12/2026, QA §53-§62): o JSON tambem liga
##   `day0_goods`, `ports_day0` e `external.port_budget`; o loader sem json
##   segue com TODAS as flags em false (caminho legado do CLI).

const REWORK_PATH := "res://data/definitions/economy/rework.json"
const DEFAULT_TRUE_FLAGS := [
	"probe",
	"national_layer",
	"freight_owner",
	"world_trade",
	"services_grant",
	"bop",
]
const DEFAULT_TRUE_ESCALA_FLAGS := [
	"services_demand",
	"day0_realistic",
	"informality_endogenous",
	"underemployment",
	"investment_endogenous",
	"investment_endogenous_industry",
	"service_tail_aggregate",
	"basket_reanchor",
]


func _init() -> void:
	_run.call_deferred()


func _check_flags(source: String, external: Dictionary,
		expected_port_budget: bool, failures: Array[String]) -> void:
	for flag in DEFAULT_TRUE_FLAGS:
		if not bool(external.get(flag, false)):
			failures.append("%s: external.%s deveria ser true" % [source, flag])
	# FLIP DA INDUSTRIA (07/12/2026): `port_budget` e' true no JSON do jogo e
	# false no loader sem json (o fallback compilado segue no caminho legado).
	if bool(external.get("port_budget", false)) != expected_port_budget:
		failures.append("%s: external.port_budget deveria ser %s" % [
				source, "true" if expected_port_budget else "false"])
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


## ESCALA (06/12/2026) + FLIP DA INDUSTRIA (07/12/2026): as nove flags do
## nucleo e as tres da industria. O JSON do jogo grava todas true; o loader
## sem json mantem o fallback compilado false em todas, preservando o caminho
## legado bit a bit.
func _check_escala(source: String, params: Dictionary, expected: bool,
		failures: Array[String]) -> void:
	for flag in DEFAULT_TRUE_ESCALA_FLAGS:
		if bool(params.get(flag, false)) != expected:
			failures.append("%s: %s deveria ser %s" % [source, flag,
					"true" if expected else "false"])
	var food: Dictionary = params.get("food_price_anchor", {})
	if bool(food.get("enabled", false)) != expected:
		failures.append("%s: food_price_anchor.enabled deveria ser %s" % [
				source, "true" if expected else "false"])
	# FLIP DA INDUSTRIA: seed de bens e portos reais no default do jogo.
	if bool(params.get("day0_goods", false)) != expected:
		failures.append("%s: day0_goods deveria ser %s" % [
				source, "true" if expected else "false"])
	if bool(params.get("ports_day0", false)) != expected:
		failures.append("%s: ports_day0 deveria ser %s" % [
				source, "true" if expected else "false"])
	# O JSON declara 0,69; o loader sem json cai no fator compilado 1,0.
	var expected_factor := 0.69 if expected else 1.0
	if not is_equal_approx(float(food.get("factor", 0.0)), expected_factor):
		failures.append("%s: food_price_anchor.factor fora do default %s"
				% [source, str(expected_factor)])
	if not is_equal_approx(float(food.get("k_min", 0.0)), 0.5):
		failures.append("%s: food_price_anchor.k_min fora do default 0,5"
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
			(parsed as Dictionary).get("external", {}), true, failures)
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
	# ESCALA: as nove flags do flip do nucleo no JSON do jogo (day0_goods
	# continua false; o seed de bens nao entra neste pacote).
	_check_escala("rework.json", parsed as Dictionary, true, failures)
	# T2 da energia por predio: o JSON nao grava `power_bybuilding`; com o
	# flip do default compilado, a chave ausente vale ON tambem no jogo.
	# Apenas um `false` explicito no JSON continua sendo falha.
	if not bool((parsed as Dictionary).get("power_bybuilding", true)):
		failures.append("rework.json: power_bybuilding OFF explicito "
				+ "(default compilado agora ON)")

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
	_check_flags("loader sem json", params.get("external", {}), false, failures)
	_check_prices("loader sem json", params.get("prices", {}), failures,
			false, false, true)
	# R6a: sem o JSON o loader cai no fallback compilado false (legado).
	if bool(params.get("basket_split", true)):
		failures.append("loader sem json: basket_split deveria ser false "
				+ "(fallback compilado)")
	# ESCALA: o fallback compilado sem o JSON mantem as nove flags OFF (o
	# caminho legado do CLI/definitions).
	_check_escala("loader sem json", params, false, failures)
	# T2 da energia por predio: o fallback compilado passou a ON (flip do
	# default 10/12/2026). `get_rework_params` nao publica a flag (o efeito
	# aparece no status `power.by_building`), entao o contrato aqui e' nao
	# devolver um OFF explicito; a prova direta vive em test_power_bybuilding.
	if params.has("power_bybuilding") \
			and not bool(params["power_bybuilding"]):
		failures.append("loader sem json: power_bybuilding OFF explicito "
				+ "(default compilado agora ON)")
	# ESCALA §19.13: `b2b_v1` acompanha o flip (fallback compilado ON; o
	# loader ainda desliga se `national_layer`/`world_trade` faltarem).
	if not bool((params.get("external", {}) as Dictionary).get("b2b_v1",
			false)):
		failures.append("loader sem json: external.b2b_v1 deveria ser true "
				+ "(fallback compilado ON)")
	# `power_fuel` tambem passou a ON no fallback compilado; como a flag nao
	# e' publicada por `get_rework_params`, a prova direta fica em
	# sim_unit_tests (test_power_fuel) e na sonda default (`--r5-diag`).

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
	# R8.2 (QA, observacao): `fleet_freight` exige `fleet_entities` ON; sem
	# ela a config e' recusada com erro visivel e a flag fica desligada.
	sim.call("set_rework_params", {
		"fleet_freight": true,
		"fleet_entities": false,
	})
	var refused: Dictionary = sim.call("get_rework_params")
	var refused_ff: Dictionary = refused.get("fleet_freight", {})
	if bool(refused_ff.get("enabled", true)):
		failures.append("loader: fleet_freight sem fleet_entities deveria ficar OFF")
	if String(refused_ff.get("config_error", "")) == "":
		failures.append("loader: fleet_freight sem fleet_entities sem config_error")
	if bool(refused.get("fleet_entities", false)):
		failures.append("loader: fleet_entities=false deveria seguir OFF (sem chave)")
	sim.call("set_rework_params", {
		"fleet_freight": true,
		"fleet_entities": true,
	})
	var accepted: Dictionary = sim.call("get_rework_params")
	var accepted_ff: Dictionary = accepted.get("fleet_freight", {})
	if not bool(accepted_ff.get("enabled", false)):
		failures.append("loader: fleet_freight+fleet_entities deveria ficar ON")
	if String(accepted_ff.get("config_error", "")) != "":
		failures.append("loader: fleet_freight valido nao deveria ter config_error")
	# R8.3 etapa 1 (instrucao): `fleet_acquisition` exige fleet_entities E
	# fleet_freight ON; sem as duas a config e' recusada com erro visivel.
	sim.call("set_rework_params", {
		"fleet_acquisition": true,
		"fleet_entities": true,
		"fleet_freight": false,
	})
	var refused_acq: Dictionary = sim.call("get_rework_params")
	var refused_acq_block: Dictionary = refused_acq.get("fleet_acquisition", {})
	if bool(refused_acq_block.get("enabled", true)):
		failures.append("loader: fleet_acquisition sem fleet_freight deveria ficar OFF")
	if String(refused_acq_block.get("config_error", "")) == "":
		failures.append("loader: fleet_acquisition sem fleet_freight sem config_error")
	sim.call("set_rework_params", {
		"fleet_acquisition": true,
		"fleet_entities": false,
		"fleet_freight": true,
	})
	var refused_acq2: Dictionary = sim.call("get_rework_params")
	var refused_acq2_block: Dictionary = refused_acq2.get("fleet_acquisition", {})
	if bool(refused_acq2_block.get("enabled", true)):
		failures.append("loader: fleet_acquisition sem fleet_entities deveria ficar OFF")
	if String(refused_acq2_block.get("config_error", "")) == "":
		failures.append("loader: fleet_acquisition sem fleet_entities sem config_error")
	sim.call("set_rework_params", {
		"fleet_acquisition": true,
		"fleet_entities": true,
		"fleet_freight": true,
	})
	var accepted_acq: Dictionary = sim.call("get_rework_params")
	var accepted_acq_block: Dictionary = accepted_acq.get("fleet_acquisition", {})
	if not bool(accepted_acq_block.get("enabled", false)):
		failures.append("loader: fleet_acquisition+fleet_entities+fleet_freight deveria ficar ON")
	if String(accepted_acq_block.get("config_error", "")) != "":
		failures.append("loader: fleet_acquisition valido nao deveria ter config_error")
	# R8.5 etapa 1 (instrucao): `fleet_replacement_signal` exige
	# fleet_acquisition ON; sem ela a config e' recusada com erro visivel.
	sim.call("set_rework_params", {
		"fleet_replacement_signal": true,
		"fleet_acquisition": true,
		"fleet_entities": false,
		"fleet_freight": false,
	})
	var refused_rs: Dictionary = sim.call("get_rework_params")
	var refused_rs_block: Dictionary = refused_rs.get("fleet_replacement_signal", {})
	if bool(refused_rs_block.get("enabled", true)):
		failures.append("loader: fleet_replacement_signal sem fleet_acquisition deveria ficar OFF")
	if String(refused_rs_block.get("config_error", "")) == "":
		failures.append("loader: fleet_replacement_signal sem fleet_acquisition sem config_error")
	sim.call("set_rework_params", {
		"fleet_replacement_signal": true,
		"fleet_acquisition": true,
		"fleet_entities": true,
		"fleet_freight": true,
	})
	var accepted_rs: Dictionary = sim.call("get_rework_params")
	var accepted_rs_block: Dictionary = accepted_rs.get("fleet_replacement_signal", {})
	if not bool(accepted_rs_block.get("enabled", false)):
		failures.append("loader: fleet_replacement_signal+fleet_acquisition deveria ficar ON")
	if String(accepted_rs_block.get("config_error", "")) != "":
		failures.append("loader: fleet_replacement_signal valido nao deveria ter config_error")
	sim.call("set_rework_params", {})
	sim = null

	if failures.is_empty():
		print("[rework_defaults] OK: 6 flags external true no JSON e no "
				+ "loader; grant_sunset false; numeros declarados intactos; "
				+ "prices floor_cost+arbitrage true e arb_sell false no "
				+ "JSON; loader sem json com prices tudo OFF e arb_sell "
				+ "true (default compilado); basket_split true no JSON e "
				+ "false no loader sem json; ESCALA: 9 flags true no JSON "
				+ "(inclui investment_endogenous_industry e "
				+ "service_tail_aggregate) e false no loader sem json; "
				+ "INDUSTRIA (flip 07/12/2026): day0_goods, ports_day0 e "
				+ "external.port_budget true no JSON e false no loader sem "
				+ "json.")
		quit(0)
	else:
		for failure in failures:
			push_error("[rework_defaults] " + failure)
		quit(1)
