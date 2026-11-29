extends Node3D
class_name TradeFlowLayer

## Rotas de comércio MARÍTIMAS agregadas por par de cidades.
##
## O núcleo C++ já publica os pedidos do dia (`trade_orders_ready`); o mapa
## guarda os últimos 7 dias deste processo e desenha os maiores fluxos do mar.
## Não há economia paralela: volume = soma de `amount` dos pedidos do par
## dividida pelo número de dias guardados; produto principal = bem de maior
## volume no agregado.
##
## SÓ MARÍTIMO (decisão do dono, 2026-11): o modo rotas não desenha mais o arco
## terrestre de latão. O movimento em terra fica com os comboios 3D; aqui só
## entra o pedido que tem perna `ship` (o mesmo critério do núcleo). Os pares
## puramente terrestres continuam no agregado do núcleo, mas esta camada não os
## guarda nem conta.
##
## Desenho: PESPONTO fino de tabuleiro (traço curto + vão, medidos em pixels de
## tela), num teal um tom acima do feltro do mar, SEM cabeça e SEM animação de
## fluxo. O pesponto aparece/esmaece por zoom como os nomes de oceano: some no
## zoom mundo e no mais próximo, e fica cheio da faixa regional para dentro.
##
## Modo: a camada só RENDERIZA no modo rotas. `set_active` é o único dono da
## visibilidade e do flag `_active`; fora dele `_process` retorna antes de
## qualquer trabalho e o buffer do pesponto fica zerado — nenhuma instância
## sobrevive à troca de modo.
##
## Render: uma `MultiMeshInstance3D` (faixa do pesponto) com a geometria
## unitária de um quad. Cada instância carrega comprimento, largura, direção e a
## fase do picote no próprio transform/dado por instância, então a malha só é
## reescrita quando muda o CONJUNTO de fluxos (pedidos novos), a FAIXA de zoom
## (largura em px muda com a altura da câmera) ou o wrap do mundo. O pesponto é
## resolvido no FRAGMENTO (shader de traço em px), então ele custa os mesmos 24
## segmentos do arco, qualquer que seja o zoom. Pan puro não toca na geometria:
## o custo por frame é uma comparação de faixa. Desligada, `_process` retorna
## antes de qualquer trabalho.

const HISTORY_DAYS := 7
## Top-N por nível de zoom (LONGE/MÉDIO/PERTO) do marítimo: até N pespontos no
## mundo (~60 no PERTO). É o mesmo número que a legenda exibe.
const TOP_FAR := 24
const TOP_MID := 40
const TOP_NEAR := 60
const ARC_SEGMENTS := 24
const ARC_LIFT := 0.32
const ARC_CONTROL_LIFT := 0.9
const PICK_RADIUS_PX := 7.0
## Mesma largura do plano do mapa (`CityWorld.PLANE_SIZE.x`), usada no wrap.
const PLANE_WIDTH := 1000.0
## Folga da caixa da MultiMesh: evita recálculo de AABB a cada rebuild.
const FLOW_AABB := AABB(Vector3(-700.0, -120.0, -700.0), Vector3(1400.0, 240.0, 1400.0))
## Marítimo (M4): a cor é AUTORADA no mesmo espaço do uniforme do mar
## (`encode(1,64 · decode(v))` no pipeline deste projeto): na tela sai ~#2E7280
## contra o #17505A do feltro — delta medido de (18,33,39)/255 por canal, ainda
## discreto. O tom anterior (#194B54 autorado, ~#22606A na tela) desenhava, mas
## com delta de só (7,17,18)/255: o pesponto existia e era imperceptível nas
## capturas.
const SEA_COLOR := Color(0.141, 0.345, 0.400)
const SEA_ALPHA := 0.92
## Traço e vão do pesponto em PIXELS DE TELA: o picote mantém o mesmo tamanho em
## qualquer zoom, como a costura de um tabuleiro. Espessura fina por natureza,
## mas precisa sobreviver à escala do PNG (1600 px): com 2 px de teto o picote
## virava textura de 1,5 px e desaparecia. Faixa medida nas capturas: 1,5 px
## (fluxo pequeno) a 3 px (topo).
const SEA_DASH_PX := 3.0
const SEA_GAP_PX := 5.0
const SEA_MIN_THICKNESS_PX := 1.5
const SEA_MAX_THICKNESS_PX := 3.0
const SEA_STITCH_SHADER: Shader = preload("res://map/map_shaders/sea_route_stitch.gdshader")
## Aparecer/esmaecer por zoom, como os nomes de oceano: some no zoom mundo (o
## mundo inteiro coberto de picote vira ruído) e no zoom mais próximo, e fica
## cheio da faixa regional para dentro. Valores em distância da câmera ao chão
## (u). A janela do perto começa em 26 u — o enquadramento "zoom" das capturas
## do mapa (d026) —, então ele mostra o pesponto cheio; abaixo de 16 u some.
const SEA_WORLD_FADE_START := 300.0
const SEA_WORLD_FADE_END := 380.0
const SEA_NEAR_FADE_START := 26.0
const SEA_NEAR_FADE_END := 16.0

var _world: Node3D
var _history: Array[Dictionary] = []
var _flows: Array[Dictionary] = []
var _drawn: Array[Dictionary] = []
var _city_positions: Dictionary = {}
var _city_nations: Dictionary = {}
var _dirty := true
var _band := -2
## X local da câmera no último rebuild: só o salto do wrap (meia largura do
## plano) invalida a geometria durante o pan.
var _camera_x_at_build := 0.0
var _sea_ribbon: MultiMeshInstance3D
var _sea_material: ShaderMaterial
## Alfa efetivo do pesponto neste frame (fade por zoom) e se ele está desenhado.
var _sea_alpha := -1.0
var _sea_on := true
## Modo rotas ligado (único estado que autoriza desenhar). Ver `set_active`.
var _active := false


func _ready() -> void:
	_sea_material = _stitch_material()
	var quad := _unit_quad()
	var capacity := TOP_NEAR * ARC_SEGMENTS
	# Pesponto: uma instância por segmento + dado por instância (px inicial e
	# comprimento do segmento) para o shader costurar em espaço de tela.
	_sea_ribbon = _make_multimesh(quad, _sea_material, capacity, true)
	_sea_ribbon.name = "SeaStitch"
	add_child(_sea_ribbon)
	visible = false


## Quad unitário no plano XY (normal +Z): o transform da instância leva o eixo X
## ao comprimento do segmento e o Y à largura na tela.
static func _unit_quad() -> ArrayMesh:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([
		Vector3(-0.5, 0.5, 0.0), Vector3(0.5, 0.5, 0.0),
		Vector3(0.5, -0.5, 0.0), Vector3(-0.5, -0.5, 0.0)])
	arrays[Mesh.ARRAY_NORMAL] = PackedVector3Array([
		Vector3.BACK, Vector3.BACK, Vector3.BACK, Vector3.BACK])
	arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 0, 2, 3])
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


func _make_multimesh(mesh: Mesh, material: Material, capacity: int,
		use_custom_data: bool) -> MultiMeshInstance3D:
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = false
	multimesh.use_custom_data = use_custom_data
	multimesh.mesh = mesh
	multimesh.custom_aabb = FLOW_AABB
	multimesh.instance_count = maxi(capacity, 1)
	multimesh.visible_instance_count = 0
	var node := MultiMeshInstance3D.new()
	node.multimesh = multimesh
	node.material_override = material
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	node.visible = false
	return node


## Material do pesponto: traço em px no fragmento (o custo não cresce com o
## arco) e alfa controlado pelo fade por zoom.
func _stitch_material() -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = SEA_STITCH_SHADER
	material.set_shader_parameter("ink", SEA_COLOR)
	material.set_shader_parameter("dash_px", SEA_DASH_PX)
	material.set_shader_parameter("gap_px", SEA_GAP_PX)
	material.set_shader_parameter("alpha", SEA_ALPHA)
	material.render_priority = 6
	return material


## Liga a camada ao mapa: guarda a posição local de cada cidade do roster.
func setup(world: Node3D) -> void:
	_world = world
	_city_positions.clear()
	_city_nations.clear()
	if _world == null:
		return
	for record in _world.get("_city_nodes"):
		if not (record is Dictionary):
			continue
		var id := String(record.get("id", ""))
		if id.is_empty():
			continue
		_city_positions[id] = record.get("position", Vector3.ZERO)
		_city_nations[id] = String(record.get("nation", ""))
	_dirty = true


## Recebe os pedidos de um dia. O mesmo dia substitui a entrada anterior; a
## janela rolante fica com os `HISTORY_DAYS` mais recentes.
func record_orders(orders: Array, day: int) -> void:
	for index in range(_history.size() - 1, -1, -1):
		if int(_history[index].get("day", 0)) == day:
			_history.remove_at(index)
	_history.append({"day": day, "orders": orders.duplicate()})
	while _history.size() > HISTORY_DAYS:
		_history.pop_front()
	_aggregate()
	_dirty = true


## Liga/desliga o desenho (modo rotas). Único dono da visibilidade: fora do
## modo rotas o nó fica invisível E sem instâncias, mesmo que o agregado de 7
## dias continue sendo alimentado. O agregado é mantido para o modo voltar sem
## esperar um dia novo.
func set_active(active: bool) -> void:
	if _active == active:
		if active:
			_dirty = true
		return
	_active = active
	visible = active
	_drawn.clear()
	# Zera o buffer do pesponto nas duas direções: sair do modo não deixa
	# instância pendente, e voltar força reconstrução com a câmera atual.
	_write_stitches(_sea_ribbon, [])
	if active:
		_dirty = true


func is_active() -> bool:
	return _active


## Limite top-N do nível de zoom atual (é o número que a legenda exibe).
func flow_limit() -> int:
	return _flow_limit()


## Total de pares marítimos agregados na janela, antes do corte de top-N.
func flow_total() -> int:
	return _flows.size()


## Tamanho da janela rolante em dias (a legenda mostra "últimos N dias").
func history_days() -> int:
	return HISTORY_DAYS


## Fluxo sob o cursor, ou -1. Considera as polilinhas desenhadas no último
## rebuild; a distância é medida em pixels de tela (7 px de tolerância).
func pick_flow(screen_position: Vector2, camera: Camera3D) -> int:
	if not _active or camera == null:
		return -1
	var best := PICK_RADIUS_PX
	var best_index := -1
	for index in _drawn.size():
		var points: PackedVector3Array = _drawn[index].get("points", PackedVector3Array())
		if points.size() < 2:
			continue
		for point_index in range(1, points.size()):
			var a := points[point_index - 1]
			var b := points[point_index]
			var a_world := to_global(a)
			var b_world := to_global(b)
			if camera.is_position_behind(a_world) or camera.is_position_behind(b_world):
				continue
			var distance := _segment_distance(screen_position,
					camera.unproject_position(a_world),
					camera.unproject_position(b_world))
			if distance < best:
				best = distance
				best_index = index
	return best_index


func flow_info(index: int) -> Dictionary:
	if index < 0 or index >= _drawn.size():
		return {}
	return _drawn[index].duplicate(true)


func flow_count() -> int:
	return _drawn.size()


## Só dois gatilhos reescrevem o buffer: o conjunto de fluxos mudou (`_dirty`)
## ou a faixa de zoom mudou (a largura em px depende da altura da câmera). O pan
## não entra aqui — os pespontos vivem no mundo e não mudam de forma ao deslizar.
## Fora do modo rotas nada acontece.
func _process(_delta: float) -> void:
	if not _active or _world == null:
		return
	var camera := get_viewport().get_camera_3d()
	if camera == null:
		return
	_update_sea_fade(camera)
	var band := -1
	if _world.has_method("zoom_level"):
		band = int(_world.call("zoom_level"))
	if band != _band:
		_band = band
		_dirty = true
	# Mudança de cópia lateral (wrap): a cada meia largura do plano os arcos
	# têm de ser refeitos para a cópia mais próxima da câmera.
	if absf(_world.to_local(camera.global_position).x - _camera_x_at_build) \
			> PLANE_WIDTH * 0.5:
		_dirty = true
	if not _dirty:
		return
	_dirty = false
	_rebuild(camera)


## Alfa do pesponto pela distância da câmera ao chão. `zoom_distance()` vem do
## CityWorld (a mesma medida do LOD); sem ele, fica o afastamento da câmera à
## origem do mundo. Mudar de ligado para desligado invalida a geometria: no zoom
## mundo/local o pesponto nem é construído.
func _update_sea_fade(camera: Camera3D) -> void:
	var zoom := camera.global_position.distance_to(to_global(Vector3.ZERO))
	if _world.has_method("zoom_distance"):
		zoom = float(_world.call("zoom_distance"))
	var target := SEA_ALPHA * _sea_visibility(zoom)
	if absf(target - _sea_alpha) < 0.002:
		return
	_sea_alpha = target
	if _sea_material != null:
		_sea_material.set_shader_parameter("alpha", target)
	var on := target > 0.001
	if on != _sea_on:
		_sea_on = on
		_dirty = true


## Fator 0..1 do pesponto na distância ao chão: some no zoom mundo e no local.
static func _sea_visibility(zoom: float) -> float:
	var world := smoothstep(SEA_WORLD_FADE_START, SEA_WORLD_FADE_END, zoom)
	var near := smoothstep(SEA_NEAR_FADE_END, SEA_NEAR_FADE_START, zoom)
	return (1.0 - world) * near


## Agrega os pedidos da janela por par marítimo. Volume é t/dia e cada par tem
## um produto principal (maior soma entre os bens do par). Pedido sem perna
## `ship` é ignorado: o terrestre não entra no desenho nem na contagem.
func _aggregate() -> void:
	var aggregate: Dictionary = {}
	var days := maxi(1, _history.size())
	for entry in _history:
		var orders: Array = entry.get("orders", [])
		for order in orders:
			if not (order is Dictionary):
				continue
			if not _is_sea_order(order):
				continue
			var from_id := String(order.get("from_city", ""))
			var to_id := String(order.get("to_city", ""))
			if from_id.is_empty() or to_id.is_empty():
				continue
			if not _city_positions.has(from_id) or not _city_positions.has(to_id):
				continue
			var amount := float(order.get("amount", 0.0))
			if amount <= 0.0:
				continue
			var key := "%s|%s" % [from_id, to_id]
			var flow: Dictionary = aggregate.get(key, {})
			if flow.is_empty():
				flow = {
					"from_city": from_id,
					"to_city": to_id,
					"from_nation": String(order.get("from_nation",
							_city_nations.get(from_id, ""))),
					"to_nation": String(order.get("to_nation",
							_city_nations.get(to_id, ""))),
					"mode": "sea",
					"amount": 0.0,
					"goods": {},
				}
			flow["amount"] = float(flow["amount"]) + amount
			var good := String(order.get("good", "wheat"))
			var goods: Dictionary = flow["goods"]
			goods[good] = float(goods.get(good, 0.0)) + amount
			aggregate[key] = flow

	_flows.clear()
	for key in aggregate:
		var flow: Dictionary = aggregate[key]
		var goods: Dictionary = flow["goods"]
		var main_good := ""
		var main_amount := -1.0
		for good in goods:
			var value := float(goods[good])
			if value > main_amount:
				main_amount = value
				main_good = String(good)
		flow["good"] = main_good
		flow["tons_per_day"] = float(flow["amount"]) / float(days)
		flow.erase("amount")
		flow.erase("goods")
		_flows.append(flow)
	_flows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a.get("tons_per_day", 0.0)) \
				> float(b.get("tons_per_day", 0.0))
	)


## Modal do pedido é marítimo quando alguma perna é `ship` (mesmo critério do
## núcleo). O caminho terrestre não é desenhado no mapa.
static func _is_sea_order(order: Dictionary) -> bool:
	for leg in order.get("legs", []):
		if String(leg.get("mode", "")) == "ship":
			return true
	return false


func _flow_limit() -> int:
	if _world == null:
		return TOP_NEAR
	match int(_world.call("zoom_level")):
		0:
			return TOP_FAR
		1:
			return TOP_MID
		_:
			return TOP_NEAR


## Seleção do frame: os `limit` maiores pares marítimos. Fora da faixa de zoom
## do pesponto nada é selecionado — a janela de 7 dias continua intacta.
func _select_flows(limit: int) -> Array:
	if not _sea_on:
		return []
	var count := mini(limit, _flows.size())
	var selection: Array = []
	for index in count:
		selection.append(_flows[index])
	return selection


func _rebuild(camera: Camera3D) -> void:
	_drawn.clear()
	if not _active:
		_write_stitches(_sea_ribbon, [])
		return
	_camera_x_at_build = _world.to_local(camera.global_position).x
	if _flows.is_empty() or _city_positions.is_empty():
		_write_stitches(_sea_ribbon, [])
		return
	var limit := _flow_limit()
	var selection := _select_flows(limit)
	var max_volume := maxf(float(_flows[0].get("tons_per_day", 1.0)), 0.0001)
	var log_max := log(1.0 + max_volume)
	var stitches: Array = []
	for flow: Dictionary in selection:
		var from_id := String(flow["from_city"])
		var to_id := String(flow["to_city"])
		var from_local: Vector3 = _city_positions[from_id]
		var to_local: Vector3 = _city_positions[to_id]
		var wrap := 0.0
		if _world.has_method("_wrap_offset"):
			wrap = float(_world.call("_wrap_offset", from_local.x))
		from_local += Vector3(wrap, 0.0, 0.0)
		to_local += Vector3(wrap, 0.0, 0.0)
		# Cópia lateral mais curta: um fluxo que cruza a emenda do mundo não
		# atravessa o mapa inteiro.
		var dx := to_local.x - from_local.x
		if absf(dx) > PLANE_WIDTH * 0.5:
			to_local.x -= signf(dx) * PLANE_WIDTH
		var distance := from_local.distance_to(to_local)
		if distance < 0.8:
			continue
		var volume := float(flow.get("tons_per_day", 0.0))
		var ratio := log(1.0 + volume) / log_max if log_max > 0.0 else 0.0
		var thickness_px := _thickness_px(ratio)
		var points := _arc_points(from_local, to_local)
		var drawn := flow.duplicate(true)
		drawn["points"] = points
		drawn["color"] = SEA_COLOR
		drawn["thickness_px"] = thickness_px
		_drawn.append(drawn)
		# SEM cabeça de seta e sem animação: só o pesponto estático.
		_build_stitch_arc(camera, points, thickness_px, stitches)
	_write_stitches(_sea_ribbon, stitches)


## Espessura do pesponto em px: fino por definição (1,5..3 px) — largura é
## ruído sobre o feltro; o volume aparece no comprimento e no tom.
static func _thickness_px(ratio: float) -> float:
	var t := clampf(ratio, 0.0, 1.0)
	return lerpf(SEA_MIN_THICKNESS_PX, SEA_MAX_THICKNESS_PX, t)


## PESPONTO do arco marítimo: um quad POR SEGMENTO com a coordenada de arco em
## pixels (início e comprimento do segmento) no dado por instância; o fragmento
## do shader recorta o traço/vão em pixels de tela. A fase acumula de um segmento
## para o outro, então o espaçamento não "reinicia" nas junções. Nenhuma cabeça
## e nenhuma animação: o pesponto é estático.
func _build_stitch_arc(camera: Camera3D, points: PackedVector3Array,
		thickness_px: float, stitches: Array) -> void:
	if points.size() < 2:
		return
	var start_px := 0.0
	for index in range(1, points.size()):
		var a := points[index - 1]
		var b := points[index]
		var tangent := b - a
		var length := tangent.length()
		if length <= 0.000001:
			continue
		tangent = tangent / length
		var side := Vector3(tangent.z, 0.0, -tangent.x)
		if side.length_squared() <= 0.000001:
			continue
		var mid := (a + b) * 0.5
		var px_per_world := _px_per_world(camera, to_global(mid), side)
		if px_per_world <= 0.0001:
			continue
		var segment_px := length * px_per_world
		# Atrás da câmera a projeção não vale (unproject devolve pontos
		# espelhados). O avanço da fase continua para o padrão seguir contínuo.
		if camera.is_position_behind(to_global(a)) \
				and camera.is_position_behind(to_global(b)):
			start_px += segment_px
			continue
		var width := thickness_px / px_per_world
		stitches.append([
			_instance_transform(mid, tangent * length, side * width,
					tangent.cross(side)),
			Vector2(start_px, segment_px),
		])
		start_px += segment_px


static func _instance_transform(origin: Vector3, x_axis: Vector3,
		y_axis: Vector3, z_axis: Vector3) -> Transform3D:
	return Transform3D(Basis(x_axis, y_axis, z_axis), origin)


## Pesponto: transform + dado por instância (px inicial e comprimento do
## segmento), lido pelo shader para costurar em espaço de tela. Escrever uma
## lista vazia zera o buffer e esconde o nó.
func _write_stitches(node: MultiMeshInstance3D, stitches: Array) -> void:
	if node == null or node.multimesh == null:
		return
	var multimesh := node.multimesh
	var count := mini(stitches.size(), multimesh.instance_count)
	for index in count:
		var entry: Array = stitches[index]
		multimesh.set_instance_transform(index, entry[0])
		var span: Vector2 = entry[1]
		multimesh.set_instance_custom_data(index,
				Color(span.x, span.y, 0.0, 0.0))
	multimesh.visible_instance_count = count
	node.visible = count > 0


func _arc_points(from_local: Vector3, to_local: Vector3) -> PackedVector3Array:
	var points := PackedVector3Array()
	var mid := (from_local + to_local) * 0.5
	var direction := (to_local - from_local).normalized()
	var side := Vector3(-direction.z, 0.0, direction.x)
	var bow := clampf(from_local.distance_to(to_local) * 0.14, 1.5, 42.0)
	var control := mid + side * bow + Vector3(0.0, ARC_CONTROL_LIFT, 0.0)
	var start := from_local + Vector3(0.0, ARC_LIFT, 0.0)
	var end := to_local + Vector3(0.0, ARC_LIFT, 0.0)
	for index in ARC_SEGMENTS + 1:
		var t := float(index) / float(ARC_SEGMENTS)
		var one := 1.0 - t
		var point := start * (one * one) + control * (2.0 * one * t) \
				+ end * (t * t)
		points.append(point)
	return points


## Pixels de tela por unidade de mundo numa direção, na profundidade do ponto.
func _px_per_world(camera: Camera3D, point: Vector3, axis: Vector3) -> float:
	if axis.length_squared() <= 0.000001:
		return 0.0
	var a := camera.unproject_position(point)
	var b := camera.unproject_position(point + axis)
	return a.distance_to(b)


static func _segment_distance(point: Vector2, a: Vector2, b: Vector2) -> float:
	var ab := b - a
	var length_squared := ab.length_squared()
	if length_squared <= 0.0001:
		return point.distance_to(a)
	var t := clampf((point - a).dot(ab) / length_squared, 0.0, 1.0)
	return point.distance_to(a + ab * t)
