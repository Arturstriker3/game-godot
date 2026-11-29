extends SceneTree

## M3 — marcador de cidade em latão (disco/hexágono + anel de esmalte).
##
## Cobre o contrato que o M3 introduziu, sem repetir o raio de pick
## (`tools/map_pick_test.gd`) nem a projeção do minimapa
## (`tools/minimap_*_test.gd`):
##
## 1. Tokens puros: curva de tamanho por população (`marker_pop_scale`),
##    status de suprimento (`supply_status`) e cor do esmalte (`marker_enamel`).
## 2. Material compartilhado por (forma, status): no máximo 6 combinações e a
##    mesma combinação devolve o MESMO objeto (sem duplicar material).
## 3. MultiMesh: forma em `INSTANCE_CUSTOM.x` e esmalte em `COLOR`, com as
##    flags `use_custom_data`/`use_colors` ligadas.
## 4. Pick: com o disco de latão no lugar do selo antigo, clicar no centro do
##    marcador continua selecionando a cidade.
##
##   godot --headless --path . --script res://tools/map_marker_test.gd

const MAIN_SCENE := "res://game/main_game.tscn"
const CAMERA_OFFSET := Vector3(0.0, 50.0, 30.0)  # ~58 u: nível PERTO do LOD
const MARKER_PRIORITY := 8
## O glifo é desenhado em `render_priority - 1` (o marcador usa -2), portanto
## desenha DEPOIS do disco: o miolo escuro nunca cobre o símbolo da cidade.
const ICON_PRIORITY := 9

var _failures: Array[String] = []
var _world: Node3D
var _camera: Camera3D


func _init() -> void:
	_run.call_deferred()


func _run() -> void:
	print("=== map_marker_test ===")
	root.size = Vector2i(1920, 1080)
	var game := (load(MAIN_SCENE) as PackedScene).instantiate()
	root.add_child(game)
	for _i in 6:
		await process_frame

	_world = game.city_world
	var player := game.get_node("Player") as Node3D
	player.camera_can_process = false
	player.camera_can_automatic_pan = false
	_camera = player.camera

	_test_pop_curve()
	_test_supply_rules()
	await _test_scene_markers()
	await _test_multimesh_tokens()
	await _test_pick_on_marker()

	game.queue_free()
	await process_frame

	if _failures.is_empty():
		print("PASS: tokens de latão (curva, esmalte, material único, "
				+ "MultiMesh por instância) e pick no marcador")
		quit(0)
		return
	for failure in _failures:
		push_error("[map_marker] " + failure)
	quit(1)


# --- 1. Tokens puros ----------------------------------------------------------

func _test_pop_curve() -> void:
	var min_scale: float = _world.marker_pop_scale(0.0)
	var max_scale: float = _world.marker_pop_scale(1.0e12)
	if absf(min_scale - 0.80) > 0.001:
		_failures.append("vila abaixo do piso: %.3f (esperado 0,80)" % min_scale)
	if absf(max_scale - 1.38) > 0.001:
		_failures.append("megacidade acima do teto: %.3f (esperado 1,38)" % max_scale)

	# Monotônica e estritamente crescente na faixa do cenário.
	var previous: float = _world.marker_pop_scale(2500.0)
	for population in [10000.0, 100000.0, 1000000.0, 10000000.0,
			100000000.0, 250000000.0]:
		var current: float = _world.marker_pop_scale(population)
		if current < previous - 1e-6:
			_failures.append("curva de tamanho não é monotônica em %.0f" % population)
			break
		if current <= previous:
			_failures.append("curva de tamanho achatada em %.0f (%.4f -> %.4f)"
					% [population, previous, current])
			break
		previous = current

	# Faixa de leitura: a menor cidade do cenário (2,4 mil) e a mediana
	# (~1,0 no comentário da curva) nunca colapsam para o piso.
	if _world.marker_pop_scale(2400.0) < 0.79:
		_failures.append("cidade de 2,4 mil caiu abaixo de 0,80")
	print("curva: vila=%.2f  10k=%.2f  1M=%.2f  megacidade=%.2f"
			% [_world.marker_pop_scale(2400.0),
					_world.marker_pop_scale(10000.0),
					_world.marker_pop_scale(1000000.0),
					_world.marker_pop_scale(250000000.0)])


func _test_supply_rules() -> void:
	# (need, stock, deficit, production) -> esperado
	var cases := [
		[100.0, 400.0, 0.0, 50.0, 0],   # abastecida
		[100.0, 50.0, 0.0, 50.0, 1],    # cobertura < 2 dias = aperto
		[100.0, 300.0, 10.0, 50.0, 1],  # déficit com estoque = aperto
		[100.0, 100.0, 10.0, 0.0, 2],   # déficit + cobertura < 2 dias = crise
		[0.0, 0.0, 0.0, 0.0, 1],        # sem produção = aperto (não crise)
		[100.0, 900.0, 0.0, 0.0, 1],    # sem produção, mesmo com estoque
	]
	for case in cases:
		var got: int = _world.supply_status(case[0], case[1], case[2], case[3])
		if got != int(case[4]):
			_failures.append("supply_status%s = %d (esperado %d)"
					% [str(case.slice(0, 4)), got, int(case[4])])

	var ok: Color = _world.marker_enamel(0)
	var tight: Color = _world.marker_enamel(1)
	var crisis: Color = _world.marker_enamel(2)
	if ok.is_equal_approx(tight) or tight.is_equal_approx(crisis) \
			or ok.is_equal_approx(crisis):
		_failures.append("esmalte repete cor entre status diferentes")
	# Verde ok, âmbar aperto, vermelho crise: o canal dominante de cada um.
	if not (ok.g > ok.r and ok.g > ok.b):
		_failures.append("esmalte ok não é esverdeado: %s" % ok)
	if not (tight.r > tight.b and tight.g > tight.b):
		_failures.append("esmalte aperto não é âmbar: %s" % tight)
	if not (crisis.r > crisis.g and crisis.r > crisis.b):
		_failures.append("esmalte crise não é vermelho: %s" % crisis)
	print("esmalte: ok=%s aperto=%s crise=%s"
			% [ok.to_html(false), tight.to_html(false), crisis.to_html(false)])


# --- 2. Material compartilhado por (forma, status) ---------------------------

func _test_scene_markers() -> void:
	var city := await _focus_city_with_marker()
	if city.is_empty():
		_failures.append("nenhuma cidade detalhada com marcador no nível PERTO")
		return

	var record: Dictionary = _city_record(city)
	var ring: MeshInstance3D = record.get("ring")
	if ring == null:
		_failures.append("cidade %s sem marcador de latão" % city)
		return
	var material := ring.material_override as ShaderMaterial
	if material == null:
		_failures.append("marcador de %s sem ShaderMaterial" % city)
		return
	if material.shader == null \
			or not material.shader.resource_path.ends_with("city_marker.gdshader"):
		_failures.append("marcador de %s não usa city_marker.gdshader" % city)
	var capital: bool = bool(record.get("capital", false))
	var supply: int = int(record.get("supply", 0))
	if int(round(float(material.get_shader_parameter("shape")))) != int(capital):
		_failures.append("forma do marcador de %s não segue capital" % city)
	var enamel: Color = material.get_shader_parameter("enamel_color")
	if not enamel.is_equal_approx(_world.marker_enamel(supply)):
		_failures.append("esmalte de %s não segue o status %d" % [city, supply])
	if material.render_priority != MARKER_PRIORITY:
		_failures.append("prioridade do marcador = %d (esperado %d)"
				% [material.render_priority, MARKER_PRIORITY])

	# O glifo é desenhado DEPOIS do disco (senão o miolo cobriria o símbolo).
	var icon: Sprite3D = record.get("icon")
	if icon != null and icon.render_priority <= material.render_priority:
		_failures.append("glifo não desenha sobre o marcador (prio %d <= %d)"
				% [icon.render_priority, material.render_priority])
	if icon != null and icon.render_priority != ICON_PRIORITY:
		_failures.append("prioridade do glifo = %d (esperado %d)"
				% [icon.render_priority, ICON_PRIORITY])

	# Escala do marcador = curva da população do registro.
	var expected_scale: float = _world.marker_pop_scale(
			float(record.get("city", {}).get("population", 0.0)))
	if absf(float(record.get("marker_scale", 0.0)) - expected_scale) > 1e-4:
		_failures.append("marker_scale de %s não é a curva da população" % city)

	# Cache: mesma (forma, status) devolve o MESMO material; combinações
	# diferentes devolvem materiais diferentes — no máximo 6 no mapa.
	var same_a: ShaderMaterial = _world._city_marker_material(capital, supply)
	var same_b: ShaderMaterial = _world._city_marker_material(capital, supply)
	if same_a != same_b:
		_failures.append("material do marcador duplicado para (%s, %d)"
				% [capital, supply])
	if same_a != material:
		_failures.append("cidade %s não usa o material do cache" % city)
	var other: ShaderMaterial = _world._city_marker_material(
			not capital, (supply + 1) % 3)
	if other == same_a:
		_failures.append("material compartilhado entre (forma, status) diferentes")
	if _world._marker_materials.size() > 6:
		_failures.append("cache do marcador passou de 6 materiais: %d"
				% _world._marker_materials.size())
	print("marcador %s: forma=%s status=%d escala=%.2f materiais=%d"
			% [city, "hex" if capital else "disco", supply,
					float(record.get("marker_scale", 0.0)),
					_world._marker_materials.size()])


# --- 3. MultiMesh: forma e esmalte por instância ----------------------------

func _test_multimesh_tokens() -> void:
	var mm_instance: MultiMeshInstance3D = _world.get("_city_ring_mm")
	if mm_instance == null or mm_instance.multimesh == null:
		_failures.append("MultiMesh do marcador não existe")
		return
	var multimesh: MultiMesh = mm_instance.multimesh
	if not multimesh.use_custom_data:
		_failures.append("MultiMesh do marcador sem use_custom_data (forma)")
	if not multimesh.use_colors:
		_failures.append("MultiMesh do marcador sem use_colors (esmalte)")
	if multimesh.instance_count <= 0:
		_failures.append("MultiMesh do marcador sem instâncias")
		return

	var material := mm_instance.material_override as ShaderMaterial
	if material == null or material.shader == null \
			or not material.shader.resource_path.ends_with("city_marker.gdshader"):
		_failures.append("MultiMesh do marcador não usa city_marker.gdshader")
	elif material.get_shader_parameter("use_instance_color") != true:
		_failures.append("MultiMesh do marcador não lê a cor por instância")

	# Escreve uma instância conhecida e relê: forma no custom.x, esmalte no COR.
	# No renderer dummy (`--headless`) o RenderingServer descarta os buffers por
	# instância, então a leitura só vale com renderer real — o CI headless
	# confere as flags e as formas acima.
	if DisplayServer.get_name() == "headless":
		print("multimesh: %d instâncias, custom_data=%s colors=%s "
				% [multimesh.instance_count, multimesh.use_custom_data,
						multimesh.use_colors]
				+ "(headless: readback por instância indisponível)")
		return
	_world._set_mm_marker(mm_instance, 0, Vector3.ZERO, 1.0, true, 2)
	var custom: Color = multimesh.get_instance_custom_data(0)
	if custom.r < 0.5:
		_failures.append("forma hexágono não foi gravada no INSTANCE_CUSTOM.x")
	var color: Color = multimesh.get_instance_color(0)
	if not color.is_equal_approx(_world.marker_enamel(2)):
		_failures.append("esmalte da instância = %s (esperado %s)"
				% [color.to_html(false), _world.marker_enamel(2).to_html(false)])
	_world._set_mm_marker(mm_instance, 0, Vector3.ZERO, 1.0, false, 0)
	custom = multimesh.get_instance_custom_data(0)
	if custom.r > 0.5:
		_failures.append("disco não limpou a forma hexágono do custom data")
	print("multimesh: %d instâncias, custom_data=%s colors=%s"
			% [multimesh.instance_count, multimesh.use_custom_data,
					multimesh.use_colors])


# --- 4. Pick no marcador -----------------------------------------------------

func _test_pick_on_marker() -> void:
	var city := await _focus_city_with_marker()
	if city.is_empty():
		return  # já reportado em _test_scene_markers
	var world_pos: Vector3 = _world.city_world_position(city)
	var center := _camera.unproject_position(world_pos)
	var hit: String = _world.pick_city(center, _camera)
	if hit != city:
		_failures.append("clique no centro do marcador de %s acertou '%s'"
				% [city, hit])
	print("pick no marcador %s -> %s" % [city, hit])


# --- Apoio -------------------------------------------------------------------

## Cidade detalhada (com marcador MeshInstance3D) enquadrada no nível PERTO.
func _focus_city_with_marker() -> String:
	for record in _world._city_nodes:
		if record.get("ring") == null:
			continue
		var id := String(record["id"])
		await _focus(_world.city_world_position(id))
		for _i in 3:
			await process_frame
		return id
	return ""


func _focus(world_pos: Vector3) -> void:
	_camera.global_position = world_pos + CAMERA_OFFSET
	_camera.look_at(world_pos, Vector3.UP)
	await process_frame


func _city_record(place_id: String) -> Dictionary:
	for record in _world._city_nodes:
		if String(record["id"]) == place_id:
			return record
	return {}
