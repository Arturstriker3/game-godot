extends Node3D

## Captura automatizada do mapa em níveis de zoom fixos.
##
## Não altera economia, cidades nem cenas do jogo: apenas instancia o mapa
## atual (CityWorld) ou um baseline plano com os mesmos assets e fotografa a
## viewport. Cada execução grava PNGs + manifest.json com os parâmetros exatos
## de câmera, resolução e versão da engine.
##
## Uso:
##   godot --path . res://tools/map_capture.tscn -- --set=map3d --tag=before
##   godot --path . res://tools/map_capture.tscn -- --set=flat --tag=before
##   godot --path . res://tools/map_capture.tscn -- --set=all --tag=before
##
## Argumentos: --set=map3d|flat|legacy2d|all  --mode=political|geographic
##             --tag=<rótulo>  --out=<dir>  --width=1600  --height=900
##             --run=<nome da pasta da execução>
##             --distances=260,120,52  (níveis de zoom LOD; padrão 120,52,26,13)

const CityWorldScript: Script = preload("res://map/city_world.gd")
const RELIEF: Texture2D = preload("res://map/map_data/normal.png")
const ATLAS_REGION_SDF: Texture2D = preload("res://map/map_data/atlas/region_sdf.png")
const ATLAS_REGION_COLOR: Texture2D = preload("res://map/map_data/atlas/region_color.png")
const ATLAS_WORLD_SDF: Texture2D = preload("res://map/map_data/atlas/world_sdf.png")
const ATLAS_WORLD_COLOR: Texture2D = preload("res://map/map_data/atlas/world_color.png")
const PAPER_SHADER: Shader = preload("res://map/map_shaders/paper_map.gdshader")
const POLITICAL_SHADER: Shader = preload("res://map/map_shaders/political_overlay.gdshader")

## Mesmo enquadramento do jogo (game/main_game.gd).
const PITCH_DEG := -56.0
const CAMERA_FOV := 75.0
const DISTANCES := [120.0, 52.0, 26.0, 13.0]
const ORTHO_SIZES := [500.0, 250.0, 125.0, 62.5]
const LEGACY_WAIT_FRAMES := 900

var _set := "map3d"
var _mode := "political"
var _tag := "before"
var _out_root := "res://docs/map_visual"
var _run := ""
var _width := 1600
var _height := 900
var _bench := false
## Opcional: id da cidade a destacar (ex.: FRA-PAR) para conferir a seleção.
var _select := ""
## Opcional: tag de nação a destacar no mapa político via API
## (`TerritoryMap.set_highlight_nation`, ex.: FRA) — evidência do item 4.
var _highlight := ""
## Opcional: id da cidade a enquadrar no centro (ex.: FRA-CAY).
var _focus := ""
## Overrides de território: pares [city_id, tag] via --territory.
var _territory_pairs: Array[Array] = []
## Recursos escondidos no mapa de recursos via --hide=coal,oil.
var _hide_resources: Array[String] = []
## Dias de economia a rodar antes da foto para alimentar o modo rotas.
var _route_days := 0

const BENCH_WARMUP := 45
const BENCH_FRAMES := 180

var _pivot: Node3D
var _camera: Camera3D
var _manifest := {"shots": {}, "warnings": []}
## Distâncias de câmera capturadas (perspectiva). Sobrescreve `DISTANCES`.
var _distances: Array[float] = []


func _ready() -> void:
	_parse_args()
	if _run.is_empty():
		_run = Time.get_datetime_string_from_system().replace(":", "-")
	DirAccess.make_dir_recursive_absolute(
			ProjectSettings.globalize_path("%s/%s" % [_out_root, _run]))

	get_window().size = Vector2i(_width, _height)
	await get_tree().process_frame

	_manifest["engine"] = Engine.get_version_info().get("string", "")
	_manifest["renderer"] = ProjectSettings.get_setting(
			"rendering/renderer/rendering_method", "")
	_manifest["set"] = _set
	_manifest["mode"] = _mode
	_manifest["tag"] = _tag
	_manifest["resolution"] = [_width, _height]
	_manifest["timestamp"] = Time.get_datetime_string_from_system()
	_manifest["bench"] = {}

	if _bench:
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)

	match _set:
		"map3d":
			await _capture_map3d()
		"flat":
			await _capture_flat()
		"legacy2d":
			await _capture_legacy2d()
		"all":
			await _capture_map3d()
			await _clear_capture_nodes()
			await _capture_flat()
		_:
			push_error("conjunto desconhecido: %s" % _set)

	_write_manifest()
	get_tree().quit()


func _parse_args() -> void:
	for arg in OS.get_cmdline_user_args():
		var key := arg.get_slice("=", 0)
		var value := arg.get_slice("=", 1)
		match key:
			"--set":
				_set = value
			"--mode":
				_mode = value
			"--tag":
				_tag = value
			"--out":
				_out_root = value
			"--run":
				_run = value
			"--distances":
				_distances.clear()
				for chunk in value.split(","):
					if not chunk.is_empty():
						_distances.append(float(chunk))
			"--width":
				_width = int(value)
			"--height":
				_height = int(value)
			"--bench":
				_bench = value != "0" and value != "false"
			"--select":
				_select = value
			"--highlight":
				_highlight = value
			"--focus":
				_focus = value
			"--territory":
				_territory_pairs.clear()
				for chunk in value.split(","):
					if chunk.is_empty():
						continue
					var parts := chunk.split(":")
					if parts.size() == 2 and not parts[0].is_empty():
						_territory_pairs.append([parts[0], parts[1]])
			"--hide":
				_hide_resources.clear()
				for chunk in value.split(","):
					if not chunk.is_empty():
						_hide_resources.append(chunk)
			"--routes":
				_route_days = maxi(int(value), 0)


# --- Mapa 3D atual ----------------------------------------------------------

func _capture_map3d() -> void:
	var route_history: Array = []
	if _route_days > 0:
		# Ferramenta de captura: roda dias reais do núcleo (sem inventar fluxo)
		# e guarda o resumo leve + pedidos do dia para a janela de 7 dias do
		# CityWorld. A4: o mundo inteiro não é mais publicado por dia.
		Economy.set_speed(0)
		for _day in _route_days:
			Economy._run_day()
			if not Economy.last_summary.is_empty():
				var entry: Dictionary = Economy.last_summary.duplicate(true)
				entry["trade_orders"] = Economy.sim.get_trade_orders()
				route_history.append(entry)
	var status: Dictionary = Economy.ui_snapshot() \
			if not Economy.last_summary.is_empty() else Economy.sim.get_status()
	var cities: Array = status.get("cities", [])
	var ports: Array = status.get("ports", [])
	if cities.is_empty():
		_manifest["warnings"].append("nenhuma cidade no status da economia")
		return

	_build_environment()
	_build_camera_rig(PITCH_DEG)

	var world: Node3D = CityWorldScript.new()
	add_child(world)
	world.build(cities, ports)
	for summary in route_history:
		world.record_trade_orders(summary.get("trade_orders", []),
				int(summary.get("day", 0)))
	_apply_territory_overrides(world)
	_center_world(world, cities)
	if not _focus.is_empty():
		# `city_world_position()` devolve a posição GLOBAL (inclui o
		# world.position atual). Zera antes de medir para não somar o centro.
		world.position = Vector3.ZERO
		world.position = -world.city_world_position(_focus)
		_manifest["focus"] = _focus
	_manifest["city_count"] = cities.size()
	_manifest["distances"] = _distances if not _distances.is_empty() else DISTANCES
	_manifest["routes_days"] = _route_days
	world.set_mode(_mode)
	if not _highlight.is_empty():
		_apply_nation_highlight(world)
	if not _hide_resources.is_empty():
		var filter := {}
		for key in ["coal", "copper", "gas", "iron", "oil", "wheat"]:
			filter[key] = not _hide_resources.has(key)
		world.set_resource_filter(filter)
		_manifest["hide_resources"] = _hide_resources

	var shots: Array = _distances if not _distances.is_empty() else DISTANCES
	for distance: float in shots:
		_camera.position = Vector3(0.0, 0.0, distance)
		await get_tree().process_frame
		# Tecido urbano e modelos de porto entram pela fila com orçamento: deixa
		# a fila drenar (até um teto) antes da foto, senão o PNG mostraria só
		# parte das cidades visíveis no zoom próximo.
		await _settle_lod(world)
		if not _select.is_empty():
			world.select_city(_select)
		var urban := world.find_children("Urban_*", "", true, false)
		# Diagnóstico do modo rotas: quantos fluxos a camada recebeu/desenhou por
		# modal e a faixa de zoom do pesponto marítimo no frame fotografado.
		var routes := _route_diagnostics(world)
		await _shot("map3d_%s_d%03d.png" % [_mode, int(distance)], {
			"kind": "perspective",
			"pitch_deg": PITCH_DEG,
			"fov": CAMERA_FOV,
			"distance": distance,
			"routes": routes,
			"mode": _mode,
			"urban_cities": urban.size(),
		})
		if _bench:
			await _benchmark("d%03d" % int(distance))


## Drena as filas de construção do LOD (1 modelo/frame) até esvaziar, com teto
## de 120 frames. Só para a captura: a cena de jogo continua sem espera.
func _settle_lod(world: Node3D) -> void:
	# Dois frames primeiro: o sinal `process_frame` chega antes do `_process`
	# do CityWorld que enfileira os modelos deste zoom. Sem isso a fila parecia
	# vazia e a foto saía com só o primeiro tecido construído.
	await get_tree().process_frame
	await get_tree().process_frame
	var idle := 0
	for _frame in 180:
		var urban_queue: Array = world.get("_urban_queue")
		var port_queue: Array = world.get("_port_model_queue")
		if urban_queue.is_empty() and port_queue.is_empty():
			idle += 1
			if idle >= 2:
				return
		else:
			idle = 0
		await get_tree().process_frame
	await get_tree().process_frame


## Mesmo procedimento de game/main_game.gd: centraliza as cidades na origem.
func _center_world(world: Node3D, cities: Array) -> void:
	var center: Vector3 = world.pixel_to_world(CityWorldScript.framing_center_px(cities))
	world.position = -center


## Aplica overrides de território (--territory=CITY:TAG,...) após o build.
func _apply_territory_overrides(world: Node3D) -> void:
	for pair in _territory_pairs:
		world.debug_set_city_nation(String(pair[0]), String(pair[1]))


## Destaque de nação (--highlight=TAG) pela API do TerritoryMap: só lê os
## membros privados do CityWorld (mesmo acesso de leitura que a captura já usa
## para as filas de LOD) — nenhuma lógica de jogo é duplicada aqui.
func _apply_nation_highlight(world: Node3D) -> void:
	var territory: Variant = world.get("_territory")
	if territory == null:
		_manifest["warnings"].append("território indisponível para --highlight")
		return
	var index: int = territory.set_highlight_nation(_highlight)
	_manifest["highlight"] = {"tag": _highlight, "owner_index": index}
	for key in ["_atlas_material", "_political_material"]:
		var material: Variant = world.get(key)
		if material != null:
			territory.apply_nation_highlight(material)


# --- Diagnóstico do modo rotas (M4) -----------------------------------------

## Conta o que a camada de fluxos recebeu e desenhou no frame fotografado:
## agregado por modal, fluxos desenhados por modal, instâncias realmente
## visíveis nas duas MultiMesh (terrestre e pesponto) e o alfa/faixa de zoom
## efetivos do marítimo. Só leitura de estado privado da camada (mesmo acesso
## que a captura já usa para as filas de LOD).
func _route_diagnostics(world: Node3D) -> Dictionary:
	var flows: Variant = world.get("_trade_flows")
	if flows == null:
		return {}
	var aggregated: Array = flows.get("_flows")
	var sea_flows := 0
	for entry: Dictionary in aggregated:
		if String(entry.get("mode", "")) == "sea":
			sea_flows += 1
	var drawn: Array = flows.get("_drawn")
	var drawn_land := 0
	var drawn_sea := 0
	for entry: Dictionary in drawn:
		if String(entry.get("mode", "")) == "sea":
			drawn_sea += 1
		else:
			drawn_land += 1
	var report := {
		"aggregated_flows": aggregated.size(),
		"aggregated_sea": sea_flows,
		"drawn_land": drawn_land,
		"drawn_sea": drawn_sea,
		"land_instances": _visible_instances(flows.get("_land_ribbon")),
		"sea_instances": _visible_instances(flows.get("_sea_ribbon")),
		"sea_alpha": snappedf(float(flows.get("_sea_alpha")), 0.001),
		"sea_on": bool(flows.get("_sea_on")),
		"zoom_distance": snappedf(float(world.call("zoom_distance")), 0.01),
		"zoom_level": int(world.call("zoom_level")),
		"flow_limit": int(world.call("trade_flow_limit")),
		"sea_drawn": _sea_screen_paths(world, drawn),
		"sea_top": _sea_top_flows(aggregated, 8),
		"sea_in_view": _sea_in_view(world, flows, aggregated),
	}
	print(("[routes] agregados=%d (sea=%d) desenhados=%d (land=%d sea=%d) "
			+ "instâncias land=%d sea=%d alfa_sea=%.3f sea_on=%s zoom=%.1f "
			+ "nível=%d limite=%d") % [
				int(report["aggregated_flows"]), int(report["aggregated_sea"]),
				drawn_land + drawn_sea, drawn_land, drawn_sea,
				int(report["land_instances"]), int(report["sea_instances"]),
				float(report["sea_alpha"]), str(report["sea_on"]),
				float(report["zoom_distance"]), int(report["zoom_level"]),
				int(report["flow_limit"])])
	for path: Dictionary in report["sea_drawn"]:
		print("[routes] sea desenhada %s→%s %.1f t/d %.2f px" % [
				path["from"], path["to"], float(path["tons_per_day"]),
				float(path["thickness_px"])])
	for entry: Dictionary in report["sea_top"]:
		print("[routes] sea top %s→%s %.1f t/d" % [
				entry["from"], entry["to"], float(entry["tons_per_day"])])
	for entry: Dictionary in report["sea_in_view"]:
		print("[routes] sea na tela #%d %s→%s %.1f t/d" % [
				int(entry["rank"]), entry["from"], entry["to"],
				float(entry["tons_per_day"])])
	return report


func _visible_instances(node: Variant) -> int:
	var instance := node as MultiMeshInstance3D
	if instance == null or instance.multimesh == null:
		return 0
	return instance.multimesh.visible_instance_count


## Rotas marítimas desenhadas, com o caminho em PIXELS de tela: é sobre esses
## pontos que a leitura de contraste do PNG é feita depois da captura.
func _sea_screen_paths(world: Node3D, drawn: Array) -> Array:
	var paths: Array = []
	for entry: Dictionary in drawn:
		if String(entry.get("mode", "")) != "sea":
			continue
		var points: PackedVector3Array = entry.get("points", PackedVector3Array())
		var screen: Array = []
		for index in range(0, points.size(), 3):
			var world_point := world.to_global(points[index])
			if _camera.is_position_behind(world_point):
				continue
			var projected := _camera.unproject_position(world_point)
			screen.append([snappedf(projected.x, 0.1), snappedf(projected.y, 0.1)])
		paths.append({
			"from": String(entry.get("from_city", "")),
			"to": String(entry.get("to_city", "")),
			"tons_per_day": snappedf(float(entry.get("tons_per_day", 0.0)), 0.1),
			"thickness_px": snappedf(float(entry.get("thickness_px", 0.0)), 0.01),
			"screen": screen,
		})
	return paths


## Rotas marítimas cujas DUAS pontas caem na área da câmera, com a posição de
## cada uma no ranking marítimo global. É a medição que separa "não há fluxo no
## mundo" de "há fluxo, mas o corte de top-N o deixa de fora".
func _sea_in_view(world: Node3D, flows: Node, aggregated: Array) -> Array:
	var positions: Dictionary = flows.get("_city_positions")
	var view := Rect2(Vector2.ZERO, get_viewport().get_visible_rect().size)
	var out: Array = []
	var rank := 0
	for entry: Dictionary in aggregated:
		if String(entry.get("mode", "")) != "sea":
			continue
		rank += 1
		var from_id := String(entry.get("from_city", ""))
		var to_id := String(entry.get("to_city", ""))
		if not positions.has(from_id) or not positions.has(to_id):
			continue
		var a: Vector3 = world.to_global(positions[from_id])
		var b: Vector3 = world.to_global(positions[to_id])
		if _camera.is_position_behind(a) or _camera.is_position_behind(b):
			continue
		var pa := _camera.unproject_position(a)
		var pb := _camera.unproject_position(b)
		if not view.has_point(pa) or not view.has_point(pb):
			continue
		out.append({
			"rank": rank,
			"from": from_id,
			"to": to_id,
			"tons_per_day": snappedf(float(entry.get("tons_per_day", 0.0)), 0.1),
		})
		if out.size() >= 12:
			break
	return out


## Maiores fluxos marítimos agregados (independente do corte de top-N): mostra o
## que fica de fora quando o orçamento é compartilhado com o terrestre.
func _sea_top_flows(aggregated: Array, count: int) -> Array:
	var top: Array = []
	for entry: Dictionary in aggregated:
		if String(entry.get("mode", "")) != "sea":
			continue
		top.append(entry)
	top.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a.get("tons_per_day", 0.0)) > float(b.get("tons_per_day", 0.0)))
	var out: Array = []
	for index in mini(count, top.size()):
		var entry: Dictionary = top[index]
		out.append({
			"from": String(entry.get("from_city", "")),
			"to": String(entry.get("to_city", "")),
			"tons_per_day": snappedf(float(entry.get("tons_per_day", 0.0)), 0.1),
		})
	return out


# --- Baseline plano (mesmos assets, sem perspectiva nem cidades) ------------

func _capture_flat() -> void:
	_build_environment()
	_build_flat_map(_mode)
	_build_ortho_camera()

	for size in ORTHO_SIZES:
		_camera.size = size
		await _shot("flat_%s_s%03d.png" % [_mode, int(size)], {
			"kind": "orthographic",
			"ortho_size": size,
			"mode": _mode,
		})


func _build_flat_map(mode: String) -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(1000.0, 500.0)

	var paper := ShaderMaterial.new()
	paper.shader = PAPER_SHADER
	paper.set_shader_parameter("region_sdf", ATLAS_REGION_SDF)
	paper.set_shader_parameter("world_sdf", ATLAS_WORLD_SDF)
	paper.set_shader_parameter("relief_texture", RELIEF)

	var ground := MeshInstance3D.new()
	ground.name = "FlatGround"
	ground.mesh = plane
	ground.material_override = paper
	add_child(ground)

	if mode != "political":
		return

	var political := ShaderMaterial.new()
	political.shader = POLITICAL_SHADER
	political.set_shader_parameter("region_sdf", ATLAS_REGION_SDF)
	political.set_shader_parameter("region_color", ATLAS_REGION_COLOR)
	political.set_shader_parameter("world_sdf", ATLAS_WORLD_SDF)
	political.set_shader_parameter("world_color", ATLAS_WORLD_COLOR)

	var overlay := MeshInstance3D.new()
	overlay.name = "FlatPolitical"
	overlay.mesh = plane
	overlay.material_override = political
	overlay.position = Vector3(0.0, 0.13, 0.0)
	overlay.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(overlay)


# --- Mapa 2D histórico (editor/map.tscn) — melhor esforço -------------------

func _capture_legacy2d() -> void:
	var scene: PackedScene = load("res://editor/editor.tscn")
	if scene == null:
		_manifest["warnings"].append("editor.tscn indisponível")
		return

	var editor := scene.instantiate()
	add_child(editor)

	var map: Node = editor.get("map")
	for _frame in LEGACY_WAIT_FRAMES:
		await get_tree().process_frame
		if map != null and map.get("province_image") != null:
			break
	if map == null or map.get("province_image") == null:
		_manifest["warnings"].append("mapa 2D histórico: banco não carregou a tempo")
		editor.queue_free()
		return

	for child in editor.get_children():
		if child is CanvasLayer:
			child.visible = false

	_build_camera_rig(PITCH_DEG)
	for distance in DISTANCES:
		_camera.position = Vector3(0.0, 0.0, distance)
		await _shot("legacy2d_%s_d%03d.png" % [_mode, int(distance)], {
			"kind": "perspective",
			"pitch_deg": PITCH_DEG,
			"fov": CAMERA_FOV,
			"distance": distance,
			"mode": _mode,
			"source": "res://editor/editor.tscn",
		})


# --- Infraestrutura ---------------------------------------------------------

func _build_environment() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	# Mesmo petróleo do mar: a borda da prancha não pode virar faixa "noite".
	environment.background_color = Color(0.070, 0.246, 0.274)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.619608, 0.658824, 0.580392)
	environment.ambient_light_energy = 0.45
	environment.tonemap_mode = Environment.TONE_MAPPER_FILMIC

	var holder := WorldEnvironment.new()
	holder.environment = environment
	add_child(holder)

	var light := DirectionalLight3D.new()
	light.transform = Transform3D(
		Vector3(-0.8660254, -0.43301278, 0.25),
		Vector3(0.0, 0.49999997, 0.86602545),
		Vector3(-0.50000006, 0.75, -0.43301266),
		Vector3.ZERO)
	light.shadow_enabled = true
	add_child(light)


func _build_camera_rig(pitch_deg: float) -> void:
	_pivot = Node3D.new()
	_pivot.rotation_degrees.x = pitch_deg
	add_child(_pivot)

	_camera = Camera3D.new()
	_camera.fov = CAMERA_FOV
	_camera.near = 0.1
	_camera.far = 4000.0
	_pivot.add_child(_camera)
	_camera.current = true


func _build_ortho_camera() -> void:
	_camera = Camera3D.new()
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	_camera.transform = Transform3D(
		Basis(Vector3.RIGHT, -PI * 0.5), Vector3(0.0, 200.0, 0.001))
	_camera.near = 0.1
	_camera.far = 1000.0
	add_child(_camera)
	_camera.current = true


func _clear_capture_nodes() -> void:
	for child in get_children():
		remove_child(child)
		child.queue_free()
	await get_tree().process_frame


## Mede tempo por frame, FPS, draw calls e memória com a câmera parada.
func _benchmark(label: String) -> void:
	for _frame in BENCH_WARMUP:
		await get_tree().process_frame

	var last := Time.get_ticks_usec()
	var total := 0.0
	var worst := 0.0
	for _frame in BENCH_FRAMES:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		var delta_ms := float(now - last) / 1000.0
		last = now
		total += delta_ms
		worst = maxf(worst, delta_ms)

	var average := total / float(BENCH_FRAMES)
	var vram := Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0
	_manifest["bench"][label] = {
		"avg_ms": snappedf(average, 0.001),
		"worst_ms": snappedf(worst, 0.001),
		"fps": snappedf(1000.0 / maxf(average, 0.001), 0.1),
		"draw_calls": Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
		"primitives": Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME),
		"video_mem_mb": snappedf(vram, 0.1),
		"texture_mem_mb": snappedf(
				Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED) / 1048576.0, 0.1),
	}
	print("[bench] %s avg=%.2f ms (%.1f fps) worst=%.2f ms draw=%d vram=%.1f MB" % [
		label, average, 1000.0 / maxf(average, 0.001), worst,
		_manifest["bench"][label]["draw_calls"], vram])


func _shot(file_name: String, params: Dictionary) -> void:
	await get_tree().process_frame
	await get_tree().process_frame
	await RenderingServer.frame_post_draw

	var image := get_viewport().get_texture().get_image()
	var path := "%s/%s/%s" % [_out_root, _run, file_name]
	var error: Error = image.save_png(path)

	var entry := params.duplicate()
	entry["path"] = path
	entry["resolution"] = [image.get_width(), image.get_height()]
	entry["saved"] = error == OK
	_manifest["shots"][file_name] = entry
	print("[capture] %s %dx%d %s" % [
		"ok" if error == OK else "erro", image.get_width(), image.get_height(), path])


func _write_manifest() -> void:
	var path := "%s/%s/manifest_%s_%s.json" % [_out_root, _run, _set, _mode]
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		push_error("manifest não gravado: %s" % path)
		return
	file.store_string(JSON.stringify(_manifest, "  "))
	file.close()
	print("[capture] manifest %s" % path)
