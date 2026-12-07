extends SceneTree

## ESCALA §17.13/B1: seed dos portos reais (`ports_day0`).
##
## Prova, sem rodar o mundo inteiro:
##   1) o JSON `ports_2026.json` tem os hubs de amostra (Xangai, Roterdã,
##      Santos) com throughput/capacidade do dado e portos `no_data` com
##      capacidade 0 declarada;
##   2) a seleção de arquivo do autoload: flag ON -> 2004 portos reais com
##      `capacity_t_per_day`; flag OFF -> os 157 portos sintéticos, sem o campo;
##   3) o núcleo semeia a capacidade do arquivo com `ports_day0` ON e mantém a
##      fórmula por população (OFF) intocada.
##
## Uso: godot --headless --path . --script res://tools/ports_day0_test.gd

const EconomyScript := preload("res://core/economy/economy.gd")
const PORTS_2026_PATH := "res://data/definitions/economy/ports_2026.json"
const PORTS_PATH := "res://data/definitions/scenario/ports.json"
const CITIES_PATH := "res://data/definitions/scenario/cities.json"

const EPSILON := 0.01

var _failures: Array[String] = []


func _init() -> void:
	var payload := _load_dict(PORTS_2026_PATH)
	var ports: Array = payload.get("ports", [])
	if ports.is_empty():
		_fail("não carregou ports_2026.json/ports")
		_finish()
		return
	_test_json(ports)
	_test_load_selection(ports)
	_test_world_seed(ports)
	_test_port_budget_flag()
	_finish()


func _test_json(payload: Array) -> void:
	var by_name := {}
	for port in payload:
		by_name[String(port.get("name", ""))] = port
	var rotterdam: Dictionary = by_name.get("Rotterdam", {})
	var shanghai: Dictionary = by_name.get("Shanghai", {})
	var santos: Dictionary = by_name.get("Santos", {})
	if rotterdam.is_empty():
		_fail("Rotterdam ausente do JSON")
	else:
		_check_port("Rotterdam", rotterdam, 353603608, 207732.382, "NED")
		if String(rotterdam.get("port_of", "")) != "NED-RTM":
			_fail("Rotterdam sem host NED-RTM (%s)" % rotterdam.get("port_of"))
	if shanghai.is_empty():
		_fail("Shanghai ausente do JSON")
	else:
		_check_port("Shanghai", shanghai, 597545271, 349413.489, "CHN")
	if santos.is_empty():
		_fail("Santos ausente do JSON")
	else:
		_check_port("Santos", santos, 153297312, 93692.16, "BRA")
	var no_data_found := false
	for port in payload:
		if String(port.get("status", "")) == "no_data" \
				and String(port.get("port_of", "")) != "":
			if absf(float(port.get("capacity_t_per_day", -1.0))) > EPSILON:
				_fail("no_data %s com capacidade %.3f" % [
					port.get("id"), float(port.get("capacity_t_per_day", 0.0))])
			if int(port.get("throughput_t_year", -1)) != 0:
				_fail("no_data %s com throughput != 0" % port.get("id"))
			no_data_found = true
			break
	if not no_data_found:
		_fail("nenhum porto no_data com host para testar capacidade 0")


func _test_load_selection(payload: Array) -> void:
	var economy = EconomyScript.new()
	economy.set("ports_day0_on", true)
	var real: Array = economy.call("_load_ports")
	if real.size() != payload.size():
		_fail("flag ON devolveu %d portos (esperado %d)" % [
			real.size(), payload.size()])
	if real.is_empty() or not real[0].has("capacity_t_per_day"):
		_fail("flag ON: portos reais sem capacity_t_per_day")
	economy.set("ports_day0_on", false)
	var synthetic: Array = economy.call("_load_ports")
	if synthetic.size() != 157:
		_fail("flag OFF devolveu %d portos sinteticos (esperado 157)" % [
			synthetic.size()])
	if not synthetic.is_empty() and synthetic[0].has("capacity_t_per_day"):
		_fail("flag OFF: porto sintetico ganhou capacity_t_per_day")
	economy.free()


func _test_world_seed(payload: Array) -> void:
	var samples := []
	for wanted in ["Rotterdam", "Shanghai", "Santos"]:
		for port in payload:
			if String(port.get("name", "")) == wanted:
				samples.append(port)
				break
	var no_data: Dictionary = {}
	for port in payload:
		if String(port.get("status", "")) == "no_data" \
				and String(port.get("port_of", "")) != "":
			no_data = port
			samples.append(port)
			break
	if no_data.is_empty():
		_fail("sem porto no_data para o teste de mundo")
		return
	var host_ids := {}
	for port in samples:
		var host := String(port.get("port_of", ""))
		if host != "":
			host_ids[host] = true
	var all_cities := _load_array(CITIES_PATH)
	var cities := []
	for city in all_cities:
		if host_ids.has(String(city.get("id", ""))):
			cities.append(city)
	if cities.size() != host_ids.size():
		_fail("cidades-sede nao resolvidas (%d/%d)" % [
			cities.size(), host_ids.size()])

	var on_sim = _make_sim(true)
	on_sim.initialize_world(cities, samples, [])
	var on_status: Dictionary = on_sim.get_status()
	for port in samples:
		var found := _find_port(on_status, String(port.get("id", "")))
		if found.is_empty():
			_fail("ON: porto %s ausente do status" % port.get("id"))
			continue
		var want := float(port.get("capacity_t_per_day", 0.0))
		var got := float(found.get("capacity_t_per_day", -1.0))
		if absf(got - want) > EPSILON:
			_fail("ON: %s capacidade %.3f != dado %.3f" % [
				port.get("id"), got, want])

	# OFF: os mesmos portos com `capacity_t_per_day` no dicionário, mas a flag
	# desligada, caem na fórmula antiga da população da sede.
	var off_sim = _make_sim(false)
	off_sim.initialize_world(cities, samples, [])
	var off_status: Dictionary = off_sim.get_status()
	for port in samples:
		if String(port.get("status", "")) != "ok" and String(port.get("status", "")) != "stale":
			continue
		var host_id := String(port.get("port_of", ""))
		var sim_pop := 0.0
		for city in cities:
			if String(city.get("id", "")) == host_id:
				sim_pop = float(city.get("sim_population", 0.0))
				break
		var expected := clampf(1000.0 + 0.002 * sim_pop, 1000.0, 50000.0)
		var found := _find_port(off_status, String(port.get("id", "")))
		if found.is_empty():
			_fail("OFF: porto %s ausente do status" % port.get("id"))
			continue
		var got := float(found.get("capacity_t_per_day", -1.0))
		if absf(got - expected) > EPSILON:
			_fail("OFF: %s capacidade %.3f != formula %.3f" % [
				port.get("id"), got, expected])


## ESCALA §17.13/B2: a flag do teto por cais exige `ports_day0` +
## `day0_realistic`. Sem os portos reais o loader a trata como desligada.
func _test_port_budget_flag() -> void:
	var base := {
		"services_demand": true,
		"informality_endogenous": true,
		"investment_endogenous": true,
		"day0_realistic": true,
	}
	var without_ports := base.duplicate(true)
	without_ports["ports_day0"] = false
	without_ports["external"] = {"port_budget": true}
	var invalid = EconomySim.new()
	invalid.set_rework_params(without_ports)
	var invalid_external: Dictionary = invalid.get_rework_params().get(
		"external", {})
	if bool(invalid_external.get("port_budget", true)):
		_fail("port_budget ON sem ports_day0 nao foi desligado")
	var with_ports := base.duplicate(true)
	with_ports["ports_day0"] = true
	with_ports["external"] = {"port_budget": true}
	var valid = EconomySim.new()
	valid.set_rework_params(with_ports)
	var valid_external: Dictionary = valid.get_rework_params().get(
		"external", {})
	if not bool(valid_external.get("port_budget", false)):
		_fail("port_budget ON com ports_day0+day0_realistic foi desligado")


func _make_sim(ports_day0: bool):
	var sim = EconomySim.new()
	var params := {
		"services_demand": true,
		"informality_endogenous": true,
		"investment_endogenous": true,
		"day0_realistic": true,
		"ports_day0": ports_day0,
	}
	sim.set_rework_params(params)
	return sim


func _check_port(label: String, port: Dictionary, throughput: int,
		capacity: float, nation: String) -> void:
	if String(port.get("nation", "")) != nation:
		_fail("%s: nacao %s != %s" % [label, port.get("nation"), nation])
	if int(port.get("throughput_t_year", 0)) != throughput:
		_fail("%s: throughput %s != %d" % [
			label, port.get("throughput_t_year"), throughput])
	if absf(float(port.get("capacity_t_per_day", 0.0)) - capacity) > EPSILON:
		_fail("%s: capacidade %s != %.3f" % [
			label, port.get("capacity_t_per_day"), capacity])
	if String(port.get("data_status", "")) != "observed_port":
		_fail("%s: data_status %s != observed_port" % [
			label, port.get("data_status")])


func _find_port(status: Dictionary, id: String) -> Dictionary:
	for port in status.get("ports", []):
		if String(port.get("id", "")) == id:
			return port
	return {}


func _load_array(path: String) -> Array:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("não abriu %s" % path)
		return []
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_ARRAY else []


func _load_dict(path: String) -> Dictionary:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("não abriu %s" % path)
		return {}
	var data: Variant = JSON.parse_string(file.get_as_text())
	file.close()
	return data if typeof(data) == TYPE_DICTIONARY else {}


func _fail(message: String) -> void:
	_failures.append(message)


func _finish() -> void:
	if _failures.is_empty():
		print("[ports_day0] OK: JSON, selecao ON/OFF e capacidade do dado validados.")
		quit(0)
		return
	print("[ports_day0] FALHAS (%d):" % _failures.size())
	for failure in _failures:
		print(" - " + failure)
	quit(1)
