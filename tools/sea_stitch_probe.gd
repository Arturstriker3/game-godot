extends Node3D

## Sonda isolada do pesponto marítimo (M4, `sea_route_stitch.gdshader`).
##
## Desenha quatro linhas de pesponto hardcoded (3 segmentos cada) sobre o mesmo
## feltro do mar, usando o MESMO caminho de código da camada de rotas
## (`TradeFlowLayer._build_stitch_arc`/`_write_stitches`) e o mesmo material
## (shader + uniformes) — só a cor e a espessura variam por linha. Não toca em
## economia, cidades nem na cena do jogo: serve para medir, no PNG, quanto o
## traço difere do fundo (hipótese "desenha mas é imperceptível").
##
## Uso:
##   godot --path . res://tools/sea_stitch_probe.tscn -- --out=G:/opengs_tmp/mapa/sea_probe
##
## Imprime o retângulo de TELA de cada linha (para a leitura de pixels em
## Python) e grava `sea_stitch_probe.png` no diretório pedido.

const PITCH_DEG := -56.0
const CAMERA_FOV := 75.0
const CAMERA_DISTANCE := 52.0
## Mesmo alfa do pesponto no mapa (fade cheio).
const ALPHA := 0.92
const DASH_PX := 3.0
const GAP_PX := 5.0
## Feltro do mar: mesmo valor autorado de `sea_deep` no atlas político.
const SEA_FELT := Color(0.070, 0.246, 0.274)

## Uma linha por variante. `z` separa as linhas na tela (o eixo X é horizontal).
## `kind` escolhe o caminho: "standard" (material sem shader, sanidade da
## geometria) ou "stitch" (o shader do pesponto, pelo caminho real da camada).
const VARIANTS := [
	{
		"label": "standard-vermelho",
		"kind": "standard",
		"ink": Color(1.0, 0.0, 0.0),
		"thickness_px": 3.0,
		"alpha": 1.0,
		"z": -22.0,
	},
	{
		"label": "antigo-2px",
		"kind": "stitch",
		"ink": Color(0.098, 0.296, 0.328),
		"thickness_px": 1.86,
		"alpha": ALPHA,
		"z": -14.0,
	},
	{
		"label": "novo-2px",
		"kind": "stitch",
		"ink": Color(0.141, 0.345, 0.400),
		"thickness_px": 1.86,
		"alpha": ALPHA,
		"z": -6.0,
	},
	{
		"label": "novo-3px",
		"kind": "stitch",
		"ink": Color(0.141, 0.345, 0.400),
		"thickness_px": 3.0,
		"alpha": ALPHA,
		"z": 2.0,
	},
	{
		"label": "novo-alfa1",
		"kind": "stitch",
		"ink": Color(0.141, 0.345, 0.400),
		"thickness_px": 1.86,
		"alpha": 1.0,
		"z": 10.0,
	},
]
const LINE_HALF_WIDTH := 16.0
const LINE_SEGMENTS := 3

var _out := "G:/opengs_tmp/mapa/sea_probe"
var _camera: Camera3D


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			_out = arg.get_slice("=", 1)

	get_window().size = Vector2i(1600, 900)
	await get_tree().process_frame

	_build_environment()
	_build_ground()
	_build_camera()
	await get_tree().process_frame

	var layer := TradeFlowLayer.new()
	layer.name = "ProbeLayer"
	add_child(layer)
	await get_tree().process_frame

	var report: Array = []
	for variant: Dictionary in VARIANTS:
		report.append(_build_line(layer, variant))
	await get_tree().process_frame

	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	DirAccess.make_dir_recursive_absolute(_out)
	var path := "%s/sea_stitch_probe.png" % _out
	var error := image.save_png(path)
	print("[sea_probe] %s %dx%d erro=%d" % [
			path, image.get_width(), image.get_height(), error])
	for entry: Dictionary in report:
		print("[sea_probe] linha %s a=%s b=%s tela=%s→%s esp=%.2f" % [
			entry["label"], str(entry["a_screen"]), str(entry["b_screen"]),
			str(entry["a_screen"]), str(entry["b_screen"]),
			float(entry["thickness_px"])])
	_validate_colors(layer)
	get_tree().quit(0 if error == OK else 1)


## Mesmo ambiente da captura do mapa (fundo petróleo e tonemap FILMIC).
func _build_environment() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = SEA_FELT
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.619608, 0.658824, 0.580392)
	environment.ambient_light_energy = 0.45
	environment.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	var holder := WorldEnvironment.new()
	holder.environment = environment
	add_child(holder)


## Feltro: plano unshaded com o MESMO valor autorado do mar do atlas (passa pelo
## mesmo caminho sRGB→linear→tonemap→sRGB, então a cor de tela é a do mapa).
func _build_ground() -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(400.0, 400.0)
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = SEA_FELT
	var ground := MeshInstance3D.new()
	ground.mesh = plane
	ground.material_override = material
	ground.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(ground)


## Mesmo enquadramento da captura (pivô inclinado e câmera em +Z).
func _build_camera() -> void:
	var pivot := Node3D.new()
	pivot.rotation_degrees.x = PITCH_DEG
	add_child(pivot)
	_camera = Camera3D.new()
	_camera.fov = CAMERA_FOV
	_camera.near = 0.1
	_camera.far = 4000.0
	_camera.position = Vector3(0.0, 0.0, CAMERA_DISTANCE)
	pivot.add_child(_camera)
	_camera.current = true


## Desenha uma linha de pesponto com a variante pedida, pelo caminho real da
## camada (multi-render com dado por instância) e devolve o retângulo de tela.
func _build_line(layer: TradeFlowLayer, variant: Dictionary) -> Dictionary:
	var kind := String(variant["kind"])
	var material: Material
	if kind == "standard":
		var standard := StandardMaterial3D.new()
		standard.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		standard.albedo_color = variant["ink"]
		standard.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		standard.cull_mode = BaseMaterial3D.CULL_DISABLED
		standard.no_depth_test = true
		standard.render_priority = 6
		material = standard
	else:
		var shader_material := ShaderMaterial.new()
		shader_material.shader = TradeFlowLayer.SEA_STITCH_SHADER
		shader_material.set_shader_parameter("ink", variant["ink"])
		shader_material.set_shader_parameter("dash_px", DASH_PX)
		shader_material.set_shader_parameter("gap_px", GAP_PX)
		shader_material.set_shader_parameter("alpha", variant["alpha"])
		shader_material.render_priority = 6
		material = shader_material
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = false
	multimesh.use_custom_data = true
	multimesh.mesh = TradeFlowLayer._unit_quad()
	multimesh.instance_count = LINE_SEGMENTS
	var node := MultiMeshInstance3D.new()
	node.multimesh = multimesh
	node.material_override = material
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(node)

	var z := float(variant["z"])
	var points := PackedVector3Array()
	for index in LINE_SEGMENTS + 1:
		var t := float(index) / float(LINE_SEGMENTS)
		points.append(Vector3(lerpf(-LINE_HALF_WIDTH, LINE_HALF_WIDTH, t), 0.05, z))
	var stitches: Array = []
	layer._build_stitch_arc(_camera, points, float(variant["thickness_px"]),
			stitches)
	layer._write_stitches(node, stitches)

	return {
		"label": String(variant["label"]),
		"thickness_px": float(variant["thickness_px"]),
		"instances": node.multimesh.visible_instance_count,
		"a_screen": _camera.unproject_position(to_global(points[0])),
		"b_screen": _camera.unproject_position(to_global(points[points.size() - 1])),
		"mid_screen": _camera.unproject_position(
				to_global(points[int(points.size() / 2)])),
	}


## Confere que o caminho de material da camada (o do jogo) usa o mesmo shader e
## os mesmos uniformes desta sonda: se divergirem, a medição não vale.
func _validate_colors(layer: TradeFlowLayer) -> void:
	var built: ShaderMaterial = layer._stitch_material()
	var shader_ok := built.shader == TradeFlowLayer.SEA_STITCH_SHADER
	print("[sea_probe] material da camada: shader=%s ink=%s dash=%.1f gap=%.1f alfa=%.2f" % [
		str(shader_ok), str(built.get_shader_parameter("ink")),
		float(built.get_shader_parameter("dash_px")),
		float(built.get_shader_parameter("gap_px")),
		float(built.get_shader_parameter("alpha"))])
