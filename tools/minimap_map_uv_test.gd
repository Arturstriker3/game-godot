extends SceneTree

## Teste headless do RECORTE do minimapa (M1): a faixa vertical mostrada vai de
## 78°N a −60°S (a mesma de game/main_game.gd) e o clique no minimapa cai na
## LATITUDE exata do mundo.
##   godot --headless --path . --script res://tools/minimap_map_uv_test.gd

var _failures: Array[String] = []


func _init() -> void:
	_run.call_deferred()


func _run() -> void:
	var minimap_script: GDScript = load("res://core/ui/minimap.gd")
	if minimap_script == null:
		_fail("minimap.gd não carregou")
		_finish()
		return
	var game_consts: Dictionary = \
			(load("res://game/main_game.gd") as GDScript).get_script_constant_map()
	var lat_north := float(game_consts["CAMERA_LAT_NORTH"])
	var lat_south := float(game_consts["CAMERA_LAT_SOUTH"])
	var band: Rect2 = minimap_script.map_uv_band()

	# 1) A faixa do widget é a faixa da câmera.
	_expect_close("faixa_norte", band.position.y, (90.0 - lat_north) / 180.0)
	_expect_close("faixa_sul", band.end.y, (90.0 - lat_south) / 180.0)
	_expect_close("faixa_x", band.position.x, 0.0)
	_expect_close("faixa_largura", band.size.x, 1.0)

	# 2) Proporção da textura recortada = proporção da faixa (não estica).
	var map_size: Vector2 = minimap_script.MAP_SIZE
	_expect_close("proporcao", map_size.x / map_size.y, 360.0 / (lat_north - lat_south))

	# 3) Topo e base do minimapa caem nas latitudes-limite do mundo.
	_expect_world("topo_78N", minimap_script, 0.0, lat_north)
	_expect_world("base_60S", minimap_script, 1.0, lat_south)

	# 4) Ida e volta em latitudes do meio (inclusive o Equador).
	for lat in [60.0, 45.0, 0.0, -30.0]:
		var map_uv := Vector2(0.37, (90.0 - lat) / 180.0)
		var mini: Vector2 = minimap_script.map_uv_to_minimap_uv(map_uv)
		var back: Vector2 = minimap_script.minimap_uv_to_map_uv(mini)
		_expect_close("roundtrip_%s_y" % lat, back.y, map_uv.y)
		_expect_close("roundtrip_%s_x" % lat, back.x, map_uv.x)
		_expect_world("lint_%s" % lat, minimap_script, mini.y, lat)

	# 5) O Y da faixa é sempre 0..1 dentro do mundo visível.
	_expect_close("faixa_y0", \
			minimap_script.map_uv_to_minimap_uv(Vector2(0.0, band.position.y)).y, 0.0)
	_expect_close("faixa_y1", \
			minimap_script.map_uv_to_minimap_uv(Vector2(0.0, band.end.y)).y, 1.0)

	_finish()


func _expect_world(case_name: String, minimap_script: GDScript, mini_y: float,
		lat: float) -> void:
	var map_uv: Vector2 = minimap_script.minimap_uv_to_map_uv(Vector2(0.5, mini_y))
	# Mesma conta de _on_map_point_requested (plano 5000×2500 px → 1000×500 u).
	var plane := Vector2(1000.0, 500.0)
	var z := (map_uv.y - 0.5) * plane.y
	var lat_from_z := 90.0 - map_uv.y * 180.0
	_expect_close("%s_lat" % case_name, lat_from_z, lat)
	_expect_close("%s_z" % case_name, z, (90.0 - lat) / 180.0 * plane.y - plane.y * 0.5)


func _expect_close(case_name: String, got: float, want: float) -> void:
	if absf(got - want) > 0.0001:
		_fail("%s: got %.6f want %.6f" % [case_name, got, want])
	else:
		print("[minimap_uv] %s ok (%.6f)" % [case_name, got])


func _fail(text: String) -> void:
	_failures.append(text)


func _finish() -> void:
	if _failures.is_empty():
		print("[minimap_uv] OK: faixa 78N..60S e cliques exatos.")
		quit(0)
	else:
		for failure in _failures:
			push_error("[minimap_uv] " + failure)
		quit(1)
