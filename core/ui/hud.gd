extends CanvasLayer

## HUD principal do WarEconomy — "Industrial Strategy, Premium Dark".
##
## Estrutura: barra superior com nação, calendário, indicadores e velocidade;
## barra lateral esquerda com as telas (T7, opção A); telas de papel
## (templates T1–T5) sobre o mapa;
## ficha de cidade (T3) na lateral; menu de pausa (T6) no Esc.
## O HUD não simula nada: lê `Economy` e desenha. Todo texto vem do `I18n`.

const ECONOMY_SCREEN: Script = preload("res://core/ui/screens/economy_screen.gd")
const MARKET_SCREEN: Script = preload("res://core/ui/screens/market_screen.gd")
const LOGISTICS_SCREEN: Script = preload("res://core/ui/screens/logistics_screen.gd")
const TRADE_SCREEN: Script = preload("res://core/ui/screens/trade_screen.gd")
const PRODUCTION_SCREEN: Script = preload("res://core/ui/screens/production_screen.gd")
const POPULATION_SCREEN: Script = preload("res://core/ui/screens/population_screen.gd")
const POLITICS_SCREEN: Script = preload("res://core/ui/screens/politics_screen.gd")
const STATISTICS_SCREEN: Script = preload("res://core/ui/screens/statistics_screen.gd")
const ALERTS_SCREEN: Script = preload("res://core/ui/screens/alerts_screen.gd")
const SERVICES_SCREEN: Script = preload("res://core/ui/screens/services_screen.gd")
const ALERTS_MODEL: Script = preload("res://core/ui/alerts.gd")
const CITY_PANEL: Script = preload("res://core/ui/city_panel.gd")
const CITY_TOOLTIP: Script = preload("res://core/ui/city_tooltip.gd")
const NATION_CITY_LIST: Script = preload("res://core/ui/nation_city_list.gd")
const HISTORY_SERVICE: Script = preload("res://core/stats/history_service.gd")

## Contexto pedido pelo HUD para o mapa (câmera e camada de dados).
signal city_focused(city_id: String)
signal map_mode_requested(mode: String)
## Filtro da legenda de recursos: chave -> visível. Vazio = todos.
signal resource_filter_changed(enabled: Dictionary)
## Filtro da legenda de energia: fonte -> ligada/desligada (vazio = todas).
signal energy_filter_changed(enabled: Dictionary)
## Toggles das camadas opcionais de energia (redes e potencial renovável).
signal energy_overlay_changed(overlays: Dictionary)
## Filtro por modal da legenda de rotas: terrestre / marítimo.
signal trade_filter_changed(land: bool, sea: bool)
## Clique no minimapa: ponto do mapa em UV (0..1).
signal map_point_requested(map_uv: Vector2)
## Pedido de limpeza de TODA a seleção ativa no mapa (anel de depósito/trigo,
## cidade/porto e realce de território) ao voltar para a lista. Tratado em
## main_game.gd — o HUD não conhece o mapa.
signal legend_reset_requested
## A janela/cartão do HUD fechou: o mapa deve remover o anel de seleção.
signal window_closed

const PLAYER_NATION := "GBR"

## Largura da ficha de cidades da nação (a mesma folha do minimapa).
const CITY_LIST_WIDTH := 288.0

## Barra lateral de painéis (esquerda, T7 opção A): colada à topbar, fundo
## BARRA_FUNDO e filete duplo de latão na borda direita. Cada painel é um botão
## de 48 px no estilo dos de velocidade, com o ícone num selo redondo de 28 px.
## Os modos de mapa NÃO ficam aqui: continuam nas abas do minimapa.
const RAIL_WIDTH := 208.0
const RAIL_PAD := 10.0
const RAIL_BUTTON_HEIGHT := 48.0
## Respiro entre a barra e as folhas de papel (telas/janelas).
const RAIL_PANEL_GAP := 12.0

## Atraso do tooltip de cidade: a ficha só aparece depois que o mouse fica
## parado sobre a cidade por este tempo (~250 ms). Mover para outra cidade
## reinicia a contagem; sair do mapa esconde na hora.
const HOVER_DELAY_MS := 250

## Altura da barra superior (fase 1b: 48 → 64 px, +1/3, para legibilidade).
const TOP_BAR_HEIGHT := 64.0
## Tipografia da barra escalada proporcionalmente à altura (×4/3).
const BAR_NAME_SIZE := 24
const BAR_DATE_SIZE := 17
const BAR_CAPTION_SIZE := 16
const BAR_VALUE_SIZE := 23

const SCREEN_ORDER := ["economy", "market", "trade", "production", "population",
		"politics", "statistics", "logistics", "services"]
const MAX_ORDER_LOG := 240
## Mesmo limiar de `CityWorld.INDUSTRY_ICON_THRESHOLD` (tooltip coerente com o
## glifo de fábrica desenhado no mapa).
const INDUSTRY_ICON_THRESHOLD := 0.35
const SCREEN_LABELS := {
	"economy": "dock.economy",
	"market": "dock.market",
	"trade": "dock.trade",
	"production": "dock.production",
	"population": "dock.population",
	"politics": "dock.politics",
	"statistics": "dock.statistics",
	"logistics": "dock.logistics",
	"services": "dock.services",
	"alerts": "hud.alerts",
}
## Ícones da barra lateral esquerda (silhueta branca, tingível). Reaproveita a
## arte existente de ícones de produto/indicador; só o de estatísticas é novo
## (`assets/icons/stats.svg`, mesmo traço de population/deficit/bell).
const SCREEN_ICONS := {
	"economy": preload("res://assets/icons/products/coin.svg"),
	"market": preload("res://assets/icons/products/crate.svg"),
	"trade": preload("res://assets/icons/products/truck.svg"),
	"production": preload("res://assets/icons/products/factory.svg"),
	"population": preload("res://assets/icons/population.svg"),
	"politics": preload("res://assets/icons/products/sword.svg"),
	"statistics": preload("res://assets/icons/stats.svg"),
	"logistics": preload("res://assets/icons/products/ship.svg"),
	"services": preload("res://assets/icons/services/retail.svg"),
}
## Modos de camada do mapa. As abas ficam junto ao minimapa (canto inferior
## direito); população/economia/indústria continuam no mapa, mas sem botão por
## enquanto.
const MAP_MODES := ["political", "resources", "energy", "routes"]
const MODE_ICONS := {
	"political": preload("res://assets/ui/map_mode_political.png"),
	"resources": preload("res://assets/ui/map_mode_resources.png"),
	"energy": preload("res://assets/icons/illustrated/places/power_solar.png"),
	"routes": preload("res://assets/icons/products/truck.svg"),
}
## Ícones dos quatro indicadores da barra superior (paleta C). wheat/truck são
## reaproveitados de assets/icons/products/; population/deficit são próprios.
const METRIC_ICONS := {
	"population": preload("res://assets/icons/population.svg"),
	"stock": preload("res://assets/icons/products/wheat.svg"),
	"deficit": preload("res://assets/icons/deficit.svg"),
	"transit": preload("res://assets/icons/products/truck.svg"),
}
## Sino de notificações (branco, tingível) — o badge numérico é desenhado por cima.
const BELL_TEXTURE: Texture2D = preload("res://assets/icons/bell.svg")
## Legenda do mapa de recursos; as cores são as mesmas de
## tools/build_resource_map.py (map/map_data/atlas/resource_points.json).
const RESOURCE_KEYS := ["coal", "copper", "gas", "iron", "oil",
		"bauxite", "lead", "gold", "phosphate", "tungsten",
		"rare_earths", "sulfur", "diamond", "uranium"]## Renováveis na MESMA ordem do CROP_KEYS do map_mode_layer.gd (índice no ponto).
const RENEWABLE_KEYS := ["wheat", "rice", "maize", "potato", "soy", "cotton", "wood"]
const RESOURCE_LEGEND := [
	{"key": "coal", "color": Color("#3E3B38")},
	{"key": "copper", "color": Color("#C06A3C")},
	{"key": "gas", "color": Color("#4E9FB0")},
	{"key": "iron", "color": Color("#7C8894")},
	{"key": "oil", "color": Color("#5B4A2E")},
	{"key": "bauxite", "color": Color("#B5553A")},
	{"key": "lead", "color": Color("#6E7B8B")},
	{"key": "gold", "color": Color("#D4A017")},
	{"key": "phosphate", "color": Color("#C7B8E6")},
	{"key": "tungsten", "color": Color("#33526B")},
	{"key": "rare_earths", "color": Color("#3FA57C")},
	{"key": "sulfur", "color": Color("#F0E14A")},
	{"key": "diamond", "color": Color("#A8D5E2")},
	{"key": "uranium", "color": Color("#A6C23C")},
	{"key": "wheat", "color": Color("#D9B45A")},
	{"key": "rice", "color": Color("#6FA8DC")},
	{"key": "maize", "color": Color("#E8B028")},
	{"key": "potato", "color": Color("#A98B5F")},
	{"key": "soy", "color": Color("#7FA86B")},
	{"key": "cotton", "color": Color("#E8E0D0")},
	{"key": "wood", "color": Color("#5B8C5A")},
]
## Fontes de POTENCIAL renovável (ícones power_* ilustrados). A legenda filtra
## por fonte; a camada de calor opcional usa as mesmas cores.
const ENERGY_SOURCES := ["solar", "wind", "hydro"]
const ENERGY_LEGEND := [
	{"key": "solar", "color": Color("#E8B028")},
	{"key": "wind", "color": Color("#6F8F8C")},
	{"key": "hydro", "color": Color("#6FA8DC")},
]
## Classes do potencial (limiares p25/p50/p75 declarados em map_mode_layer.gd).
const ENERGY_CLASSES := ["excellent", "good", "medium", "weak"]
## Cor e piso de px de TELA por classe: a MESMA tabela de
## map/map_mode_layer.gd (ENERGY_CLASS_COLORS / ENERGY_CLASS_MIN_PX). A legenda
## desenha a amostra com esta cor e esta proporção de tamanho.
const ENERGY_CLASS_COLORS := {
	"excellent": Color("#3F8F43"), "good": Color("#A9C24B"),
	"medium": Color("#D99A2B"), "weak": Color("#8C8C8C"),
}
const ENERGY_CLASS_MIN_PX := {
	"excellent": 36, "good": 31, "medium": 26, "weak": 22,
}
const ENERGY_SWATCH_COLORS := {
	"solar": Color("#E8B028"), "wind": Color("#6F8F8C"),
	"hydro": Color("#6FA8DC"),
}
const ENERGY_RENEWABLE_PATH := \
		"res://data/definitions/energy/renewable_potential.json"
const ENERGY_HYDRO_PATH := "res://data/definitions/energy/hydro_potential.json"
const CONNECTION_SWATCH_COLOR := Color("#6F8F5F")
const HEAT_SWATCH_COLORS := {
	"solar": Color("#E8B028"), "wind": Color("#6F8F8C"),
	"hydro": Color("#6FA8DC"),
}
## Cores das setas de comércio no modo rotas (mesmas de map/trade_flow_layer.gd).
const ROUTE_LAND_COLOR := Color("#C9A24A")
## Marítimo (M4): pesponto de baixo contraste sobre o feltro. HEX de TELA (a
## legenda é UI, não passa pelo pipeline 3D): o mapa autora ~#2E7280 no mesmo
## espaço do uniforme do mar, que na tela dá exatamente este tom.
const ROUTE_SEA_COLOR := Color("#2E7280")
## Escala da amostra de espessura na legenda (t/dia): três degraus do arco.
const ROUTE_THICKNESS_STEPS := [100.0, 1000.0, 10000.0]

const RESOURCE_POINTS_PATH := "res://map/map_data/atlas/resource_points.json"
const NATURE_PATH := "res://data/definitions/natural/nature.json"
## Nomes de país/nação (adm0_a3 -> pt/en/es) gerados do Natural Earth admin-0,
## à parte de nature.json (que já não carrega `country_names`).
const COUNTRY_NAMES_PATH := "res://data/definitions/natural/country_names.json"

## Dimensões da "Etiqueta de inventário" (legenda do mapa de recursos).
const LEGEND_WIDTH := 236.0
## Largura máxima da etiqueta quando o título precisa crescer para caber em uma
## linha (título + botão "Todos"/"Voltar"); acima disso, reduz-se a fonte.
const LEGEND_MAX_WIDTH := 270.0
const LEGEND_MIN_HEIGHT := 120.0
const LEGEND_LEFT_PAD := 22.0
const LEGEND_TOP_PAD := 10.0
const LEGEND_RIGHT_PAD := 12.0
const LEGEND_BOTTOM_PAD := 12.0
## Estágios do depósito no ciclo de vida (do mais inicial ao produtor), com base
## nos códigos reais de `resource_points.json` (ver tools/build_resource_map.py
## STATUS_CODES: Occurrence=3, Prospect=2, Producer=0, Past Producer=1,
## Unknown=4). A barra segmentada tem M=3 segmentos; "Exaurido" e "Desconhecido"
## são estados terminais fora do ciclo e são tratados à parte.
const DEPOSIT_STAGE_COUNT := 3
## Sufixos de tipo no nome do depósito (dados USGS MRDS), traduzidos via i18n.
const DEPOSIT_TYPE_SUFFIXES := [
	["underground", "map.legend.type.underground"],
	["surface", "map.legend.type.surface"],
	["offshore", "map.legend.type.offshore"],
]

## Telas de dados ligadas/desligadas (decisão do dono do jogo, 2026-11).
##
## Desligadas, o HUD monta só o que serve ao mapa: barra superior, legenda de
## modos de mapa, minimapa, cursor e menu Esc. A barra lateral, as telas de
## papel (T1–T5), a ficha de cidade (T3), os alertas, a lista de cidades e o
## tooltip de cidade NÃO são instanciados, e os atalhos 1–9 ficam mudos. O
## código e as specs continuam aqui para o redesenho.
##
## O ponto único de configuração no jogo é `game/main_game.gd` →
## `SHOW_DATA_SCREENS`; os testes de template instanciam o HUD direto e
## mantêm o padrão `true`, então continuam abrindo as telas isoladamente.
var data_screens_enabled := true

var _summary: Dictionary = {}
var _order_log: Array = []
var _last_logged_day := -1
var _active := ""
var _screens := {}
var _stack: Array[Dictionary] = []

var _root: Control
var _top_holder: PanelContainer
## Barra lateral esquerda de painéis (antes "doca" à direita).
var _dock_holder: Control
var _rail_box: VBoxContainer
## Camada das telas de papel (T1–T5): cada tela desenha a própria moldura.
var _window_layer: Control
## Camada dos alertas (T2 compacto): janela sobre o minimapa, como o menu.
var _alerts_layer: Control
## Camada própria da ficha de cidade: painel lateral direito, sobre o mapa.
var _city_layer: Control
var _city_screen: CITY_PANEL
var _alerts_button: Button
var _legend: Control
var _legend_box: VBoxContainer
var _legend_title: Label
var _legend_subtitle: Label
var _legend_hint: Control
var _legend_all: Button
var _legend_all_glyph: Control
var _legend_back: Button
var _legend_flag: Control
var _legend_labels := {}
var _legend_state := "filters"
## Um ajuste de altura por frame basta: o mínimo do Control só existe depois do
## layout, então `_fit_legend` repete no frame seguinte.
var _legend_fit_pending := false
var _legend_data: Dictionary = {}
var _legend_city_entries: Array = []
var _resource_enabled := {}
var _resource_counts := {}
var _resource_checks := {}
var _resource_rows := {}
## Estado da legenda de energia: filtro por fonte, contagens do parque e os
## toggles das camadas opcionais (redes/potencial), desligados por padrão.
var _energy_enabled := {}
var _energy_counts := {}
var _energy_checks := {}
var _energy_rows := {}
var _energy_overlay_checks := {}
var _energy_overlay := {"grid": false, "solar": false, "wind": false, "hydro": false}
## Fonte cujo calor foi ligado AUTOMATICAMENTE pelo filtro de fonte única. Não
## sobrevive à troca do filtro nem por cima de uma escolha manual do jogador.
var _energy_auto_heat := ""
var _mode := "political"

## Legenda do modo rotas: filtro por modal, amostras e números reais do mapa
## (`set_routes_stats`); sem fluxos, mostra o estado vazio honesto.
var _route_filter := {"land": true, "sea": true}
var _route_checks := {}
var _route_rows := {}
var _route_stats := {"limit": 0, "total": 0, "shown": 0, "days": 0}
var _routes_meta: Label
var _routes_count: Label
var _routes_empty: Label

var _menu_layer: Control
var _menu_screen: Control
var _minimap: Minimap
## Ficha manila com as cidades da nação do jogador, acima do minimapa.
var _city_list
## Ficha de papel que acompanha a cidade sob o mouse (camada mais alta do HUD).
var _tooltip_layer: Control
var _city_tooltip: PanelContainer
## Alvo ativo da ficha única: "city" ou "flow". Sem ele, `clear_city_tooltip`
## e `clear_flow_tooltip` apagavam a ficha um do outro (o mapa chamava os dois
## no mesmo frame). Só o `clear_*` do tipo ativo mexe na ficha.
var _tooltip_kind := ""
var _tooltip_city := ""
var _tooltip_mode := ""
var _tooltip_since := 0
var _tooltip_point := Vector2.ZERO
var _tooltip_flow := ""

var _metric_values := {}
var _date_label: Label
var _day_label: Label
var _day_fill: ColorRect
var _speed_buttons: Array[Button] = []
var _dock_buttons := {}

var _date_base := ""
var _last_clock_hour := -1
var _alerts_badge: PanelContainer
var _alerts_badge_label: Label
var _settings_layer: Control
var _settings_view := ""
## Histórico de 12 meses amostrado no fechamento do dia (T3 e T5).
var _history: RefCounted


func _ready() -> void:
	layer = 50
	UiKit.set_locale(I18n.locale)
	# Antes de qualquer amostragem: `_on_status` (chamado no fim do _ready) já
	# registra o primeiro dia, e a ficha T3/estatísticas recebem o serviço.
	_history = HISTORY_SERVICE.new()

	# Ordem das camadas, de trás para frente: barra/doca, telas de papel (T1–T5),
	# legenda, minimapa, alertas, ficha lateral (T3), menu Esc (T6) e sub-fichas.
	# As telas ficam atrás do minimapa; toda janela (ficha, alertas, menu) fica
	# por cima dele e, enquanto está aberta, o minimapa recolhe (ver
	# `_sync_map_overlays`).
	_build_root()
	_build_top_bar()
	# Com as telas de dados desligadas nada de tela/painel é instanciado: só o
	# que o mapa precisa (legenda, minimapa, menu Esc, ajustes). A camada do
	# tooltip nasce sempre porque hospeda também a ficha das setas de comércio.
	if data_screens_enabled:
		_build_screen_layer()
	_build_legend()
	_build_minimap()
	if data_screens_enabled:
		_build_city_list()
		_build_alerts_layer()
		_build_city_layer()
		# A barra lateral nasce depois das camadas de tela/ficha para ficar POR
		# CIMA delas: nenhuma folha de papel cobre a navegação. O menu (T6) e as
		# sub-fichas continuam acima, como modais.
		_build_dock()
	_build_menu()
	_build_settings()
	_build_city_tooltip()

	Economy.status_updated.connect(_on_status)
	Economy.speed_changed.connect(func(_index: int) -> void: _update_top_bar())
	I18n.locale_changed.connect(_on_locale_changed)

	_on_status(_initial_summary())
	# Barra, doca, minimapa e menus nascem fora do gerador de telas: a regra do
	# cursor de mão é aplicada de uma vez na camada inteira.
	UiKit.pointer_cursor(_root)


func _process(_delta: float) -> void:
	if _day_fill != null and is_instance_valid(_day_fill):
		_day_fill.anchor_right = Economy.day_progress()
	_update_clock()


## Esc de janela antes do GUI: o motor consome `ui_cancel` para fechar um
## tooltip visível (e um controle focado pode engolir o evento na fase GUI),
## então a ficha/painel/menu/ajustes fecham aqui, na fase `_input`, mesmo com
## tooltip ou foco. Sem sobreposição o evento segue para o mapa (desseleção) e
## depois para `_unhandled_input` (menu de pausa).
func _input(event: InputEvent) -> void:
	if not event.is_action_pressed("ui_cancel") or event.is_echo():
		return
	if _settings_layer != null and _settings_layer.visible:
		_close_settings()
	elif _menu_layer.visible:
		_close_menu()
	elif _window_layer_visible() or _city_layer_visible():
		_close_screen()
	else:
		return
	get_viewport().set_input_as_handled()


## As camadas de tela só existem com as telas de dados ligadas: os guardas
## abaixo valem para o Esc e para o menu, que continuam ativos.
func _window_layer_visible() -> bool:
	return _window_layer != null and _window_layer.visible


func _city_layer_visible() -> bool:
	return _city_layer != null and _city_layer.visible


func _unhandled_input(event: InputEvent) -> void:
	if event.is_action_pressed("ui_cancel"):
		if _settings_layer != null and _settings_layer.visible:
			_close_settings()
		elif _menu_layer.visible:
			_close_menu()
		elif _window_layer_visible() or _city_layer_visible():
			_close_screen()
		else:
			_open_menu()
		get_viewport().set_input_as_handled()
		return

	if event is InputEventKey and event.pressed and not event.echo \
			and event.physical_keycode == KEY_F11:
		_toggle_fullscreen()
		get_viewport().set_input_as_handled()
		return

	if is_window_open() or _menu_layer.visible:
		return
	if not data_screens_enabled:
		return
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).keycode
		var index := key - KEY_1
		if index >= 0 and index < SCREEN_ORDER.size():
			_open_screen(SCREEN_ORDER[index])
			get_viewport().set_input_as_handled()


# --- API pública (também usada pelos testes de UI) ---------------------------

func open_screen(screen_id: String) -> void:
	if not data_screens_enabled:
		return
	_open_screen(screen_id)


func open_city(city_id: String, tab: String = "overview") -> void:
	if not data_screens_enabled:
		return
	_on_city_navigate(city_id, tab)


func open_port(port_name: String) -> void:
	if not data_screens_enabled or _root == null or port_name.is_empty():
		return
	_open_screen("logistics")
	var screen: Node = _screens.get("logistics")
	if screen != null and screen.has_method("select_port_by_name"):
		screen.call("select_port_by_name", port_name)
	else:
		UiKit.toast(_root, "Porto: " + port_name, "neutral")


func toggle_menu() -> void:
	if _menu_layer.visible:
		_close_menu()
	else:
		_open_menu()


func is_window_open() -> bool:
	return (_window_layer != null and _window_layer.visible) \
			or (_alerts_layer != null and _alerts_layer.visible) \
			or (_city_layer != null and _city_layer.visible)


## Qualquer sobreposição do HUD (painel, ficha de cidade, menu ou ajustes) está
## aberta? O mapa usa isso para não roubar o Esc de quem está fechando uma
## sobreposição.
func is_overlay_open() -> bool:
	return is_window_open() or _menu_layer.visible \
			or (_settings_layer != null and _settings_layer.visible)


func close_window() -> void:
	_close_screen()


# --- Estrutura ---------------------------------------------------------------

func _build_root() -> void:
	_root = Control.new()
	_root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_root.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_root.theme = UiKit.build_theme()
	add_child(_root)


func _initial_summary() -> Dictionary:
	if not Economy.last_summary.is_empty():
		return Economy.last_summary
	if Economy.sim != null:
		return Economy.sim.get_day_summary()
	return {}


## Configura o minimapa (título localizado + abas de tipo de mapa) e aplica o
## modo ativo. Rechamado ao trocar idioma para atualizar rótulos e tooltips.
func _configure_minimap() -> void:
	if _minimap == null:
		return
	_minimap.set_title(I18n.t("map.minimap.title"))
	var tooltips := {}
	for mode in MAP_MODES:
		tooltips[mode] = I18n.t("map." + mode)
	_minimap.set_map_modes(MAP_MODES, MODE_ICONS, tooltips, _mode)


## Minimapa recolhido enquanto houver qualquer sobreposição aberta (tela de
## papel, ficha T3, alertas, menu Esc ou sub-ficha): a folha e as abas de tipo
## de mapa voltam assim que a sobreposição fecha. A ordem dos nós já garante
## que as telas ficam atrás do minimapa e as janelas ficam por cima.
func _sync_map_overlays() -> void:
	if is_overlay_open():
		clear_tooltip()
	var overlay := is_overlay_open()
	if _minimap != null:
		_minimap.visible = not overlay
	if _city_list != null:
		# Mesma regra do minimapa: a ficha de cidades recolhe inteira quando
		# qualquer tela/janela do HUD está aberta.
		_city_list.visible = not overlay


## Sincroniza o estado visual do minimapa e da legenda com o modo ativo. A
## legenda só recebe mouse nos modos recursos e rotas: fora deles ela fica
## invisível E ignorando input (nenhum Control oculto captura clique do mapa).
func _refresh_mode_bar() -> void:
	if _minimap != null:
		_minimap.set_active_mode(_mode)
	if _legend != null:
		var show_legend := _mode in ["resources", "energy", "routes"]
		_legend.visible = show_legend
		_legend.mouse_filter = Control.MOUSE_FILTER_STOP if show_legend \
				else Control.MOUSE_FILTER_IGNORE


## Legenda/filtro do mapa de recursos (canto inferior esquerdo) — "Etiqueta de
## inventário": papel manila com canto chanfrado e furo à esquerda, cabeçalho
## datilografado e corpo de papel claro colado. Os quatro estados (filtros,
## cidade, área agrícola e depósito) reutilizam o mesmo nó.
func _build_legend() -> void:
	_legend = LegendLabel.new()
	_legend.anchor_left = 0.0
	_legend.anchor_top = 1.0
	_legend.anchor_right = 0.0
	_legend.anchor_bottom = 1.0
	_legend.offset_left = _legend_left()
	_legend.offset_right = _legend_left() + LEGEND_WIDTH
	_legend.offset_bottom = -UiKit.SPACE_LG
	_legend.offset_top = _legend.offset_bottom
	_legend.mouse_filter = Control.MOUSE_FILTER_STOP
	_root.add_child(_legend)

	var margin := MarginContainer.new()
	margin.add_theme_constant_override("margin_left", int(LEGEND_LEFT_PAD))
	margin.add_theme_constant_override("margin_top", int(LEGEND_TOP_PAD))
	margin.add_theme_constant_override("margin_right", int(LEGEND_RIGHT_PAD))
	margin.add_theme_constant_override("margin_bottom", int(LEGEND_BOTTOM_PAD))
	_legend.add_child(margin)

	_legend_box = VBoxContainer.new()
	_legend_box.add_theme_constant_override("separation", 7)
	margin.add_child(_legend_box)

	_render_legend_filters()
	_legend.visible = _mode in ["resources", "energy", "routes"]
	if not _legend.visible:
		_legend.mouse_filter = Control.MOUSE_FILTER_IGNORE


## Ajusta a largura e a altura da etiqueta ao conteúdo (cresce para a direita e
## para cima; ancorada embaixo à esquerda). A largura/altura mínima de um
## Control só é recalculada depois do layout, então o ajuste é refeito no frame
## seguinte: sem isso a etiqueta herdava a altura da lista de recursos anterior.
func _fit_legend() -> void:
	if _legend == null:
		return
	_fit_legend_now()
	if not _legend_fit_pending:
		_legend_fit_pending = true
		_fit_legend_next_frame()


func _fit_legend_next_frame() -> void:
	await get_tree().process_frame
	_legend_fit_pending = false
	_fit_legend_now()


func _fit_legend_now() -> void:
	if _legend == null:
		return
	_fit_legend_width()
	var min_size := _legend.get_combined_minimum_size()
	_legend.offset_top = _legend.offset_bottom - maxf(min_size.y, LEGEND_MIN_HEIGHT)


## Margem esquerda da etiqueta: sempre à direita da barra lateral de painéis,
## para a legenda e os modos de mapa não se sobreporem. Sem a barra (telas de
## dados desligadas) a etiqueta encosta na margem normal da tela.
func _legend_left() -> float:
	var rail := RAIL_WIDTH if data_screens_enabled else 0.0
	return rail + UiKit.SPACE_LG


## Ajusta a largura da etiqueta para que o título caiba inteiro em uma linha,
## junto do botão (Todos/Voltar), crescendo até LEGEND_MAX_WIDTH. Se ainda não
## couber, reduz a fonte do título em até 2 px. O título nunca quebra em linha.
func _fit_legend_width() -> void:
	if _legend == null or _legend_title == null:
		return

	var reduced := 0
	while true:
		var content := _legend_title_width()
		content += LEGEND_LEFT_PAD + LEGEND_RIGHT_PAD
		content += _legend_action_width()
		if _legend_flag != null:
			content += _legend_flag.custom_minimum_size.x + UiKit.SPACE_SM
		if content <= LEGEND_MAX_WIDTH or reduced >= 2:
			_legend.offset_left = _legend_left()
			_legend.offset_right = _legend_left() \
					+ clampf(content, LEGEND_WIDTH, LEGEND_MAX_WIDTH)
			return
		_shrink_legend_title()
		reduced += 1


## Largura do botão de ação do cabeçalho (Todos/Voltar) + separação da linha.
## O botão agora divide a linha do título, então entra no cálculo de largura.
func _legend_action_width() -> float:
	var button: Control = _legend_back if _legend_back != null else _legend_all
	if button == null:
		return 0.0
	return button.get_combined_minimum_size().x + UiKit.SPACE_SM


## Largura natural do texto do título na fonte de exibição atual.
func _legend_title_width() -> float:
	var fs := int(_legend_title.get_theme_font_size("font_size"))
	return UiKit.PAPER_DISPLAY_FONT.get_string_size(
			_legend_title.text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x


## Reduz a fonte do título em 1 px (piso de 11 px para nunca sumir).
func _shrink_legend_title() -> void:
	var fs := int(_legend_title.get_theme_font_size("font_size"))
	_legend_title.add_theme_font_size_override("font_size", maxi(fs - 1, 11))


## Conteúdo padrão da legenda: filtros por recurso + contagem + "Todos".
func _render_legend_filters() -> void:
	if _legend_box == null:
		return
	_legend_state = "filters"
	_clear_legend_content()

	_legend_header("", I18n.t("map.legend.kind.resources"), "", null, "all")
	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 2)
	body.add_child(body_box)
	_legend_box.add_child(body)

	if _resource_counts.is_empty():
		_resource_counts = _resource_counts_from_file()
	if _resource_enabled.is_empty():
		for entry in RESOURCE_LEGEND:
			_resource_enabled[String(entry["key"])] = true
	for entry in RESOURCE_LEGEND:
		var key := String(entry["key"])
		var row := _make_resource_row(key, entry["color"])
		body_box.add_child(row)
		_resource_rows[key] = row

	_legend_hint = _legend_footer(I18n.t("map.legend.hint"))
	body_box.add_child(_legend_hint)

	_refresh_resource_rows()
	_fit_legend()


# --- Mapa de energia: legenda, ficha e filtros (E6) -------------------------

## Etiqueta do mapa de energia: a MESMA "Etiqueta de inventário" do mapa de
## recursos, mas o dado é o POTENCIAL renovável por cidade (solar/eólica/
## hídrica), com filtro por fonte, a régua de classes (p25/p50/p75) e os
## toggles das camadas opcionais (redes e calor por fonte).
func _render_energy_legend() -> void:
	if _legend_box == null:
		return
	_legend_state = "energy"
	_clear_legend_content()

	# O subtítulo soma os sítios: carregar as contagens ANTES do cabeçalho.
	if _energy_counts.is_empty():
		_energy_counts = _energy_counts_from_file()
	_legend_header("", I18n.t("map.legend.kind.energy"), _energy_subtitle(),
			null, "all")
	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 2)
	body.add_child(body_box)
	_legend_box.add_child(body)

	if _energy_enabled.is_empty():
		for entry in ENERGY_LEGEND:
			_energy_enabled[String(entry["key"])] = true
	for entry in ENERGY_LEGEND:
		var key := String(entry["key"])
		var row := _make_energy_row(key, entry["color"])
		body_box.add_child(row)
		_energy_rows[key] = row

	body_box.add_child(_legend_section_title(I18n.t("map.legend.energy.classes")))
	for class_key in ENERGY_CLASSES:
		body_box.add_child(_energy_class_row(class_key))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.energy.thresholds"), "", false))

	body_box.add_child(_legend_section_title(I18n.t("map.legend.energy.layers")))
	for kind in ["grid", "solar", "wind", "hydro"]:
		body_box.add_child(_make_energy_overlay_row(kind))

	_legend_hint = _legend_footer(I18n.t("map.legend.energy.hint"))
	body_box.add_child(_legend_hint)
	_refresh_energy_rows()
	_fit_legend()


func _energy_subtitle() -> String:
	var sites := 0
	for key: Variant in _energy_counts:
		sites += int((_energy_counts[key] as Dictionary).get("sites", 0))
	if sites <= 0:
		return I18n.t("map.legend.energy.empty")
	return I18n.t("map.legend.energy.potential_subtitle", {
		"sites": sites,
		"sources": ENERGY_LEGEND.size(),
	})


## Linha de CLASSE com amostra do mapa: disco na cor da classe e diâmetro
## proporcional ao piso em px de tela; o valor à direita repete o piso.
func _energy_class_row(class_key: String) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 6.0)
	var min_px := int(ENERGY_CLASS_MIN_PX.get(class_key, 22))
	row.add_child(EnergyClassSample.new(
			ENERGY_CLASS_COLORS.get(class_key, Color("#8C8C8C")),
			float(min_px)))
	var label := UiKit.label(I18n.t("energy.class." + class_key),
			UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(label)
	row.add_child(DottedLeader.new())
	var value := UiKit.label(I18n.t("map.legend.energy.class_min_px",
			{"px": min_px}), UiKit.FS_SMALL, UiKit.TINTA_SUAVE)
	value.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	value.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	value.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(value)
	return row


## Textura power_* da fonte (arte própria do projeto).
static func _energy_texture(source: String) -> Texture2D:
	return ProductIcons.place_texture("power_" + source, 32.0)


## Cidades com dado por fonte (fallback da legenda na captura; no jogo o mapa
## publica a contagem real via `set_energy_counts`).
func _energy_counts_from_file() -> Dictionary:
	var counts := {}
	for key in ENERGY_SOURCES:
		counts[key] = {"sites": 0}
	var renewable: Variant = JSON.parse_string(
			FileAccess.get_file_as_string(ENERGY_RENEWABLE_PATH))
	if typeof(renewable) == TYPE_DICTIONARY:
		var rows: Dictionary = (renewable as Dictionary).get("by_city", {})
		for row: Variant in rows.values():
			var solar: Dictionary = (row as Dictionary).get("solar", {})
			var wind: Dictionary = (row as Dictionary).get("wind", {})
			if _json_number(solar.get("pvout_kwh_kwp_year")) > 0.0:
				_bump_energy_count(counts, "solar")
			if _json_number(wind.get("power_density_w_m2")) > 0.0:
				_bump_energy_count(counts, "wind")
	var hydro: Variant = JSON.parse_string(
			FileAccess.get_file_as_string(ENERGY_HYDRO_PATH))
	if typeof(hydro) == TYPE_DICTIONARY:
		var rows: Dictionary = (hydro as Dictionary).get("by_city", {})
		for row: Variant in rows.values():
			if _json_number((row as Dictionary).get("potential_mw")) > 0.0:
				_bump_energy_count(counts, "hydro")
	return counts


## JSON traz `null` onde o dado falta; `float(null)` estoura no GDScript.
static func _json_number(value: Variant) -> float:
	if typeof(value) == TYPE_FLOAT or typeof(value) == TYPE_INT:
		return float(value)
	return 0.0


static func _bump_energy_count(counts: Dictionary, source: String) -> void:
	var row: Dictionary = counts.get(source, {"sites": 0})
	row["sites"] = int(row["sites"]) + 1
	counts[source] = row


## Contagens reais do mapa (chamado pelo jogo; a captura usa o arquivo).
func set_energy_counts(counts: Dictionary) -> void:
	if counts.is_empty():
		return
	var converted := {}
	for source in ENERGY_SOURCES:
		converted[source] = {"sites": int(counts.get(source, 0))}
	_energy_counts = converted
	if _legend_state == "energy":
		_render_energy_legend()


func _make_energy_row(key: String, color: Color) -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_NONE
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(180.0, 24.0)
	button.add_theme_stylebox_override("normal",
			UiKit.flat(Color(0, 0, 0, 0), Color(0, 0, 0, 0), 0.0))
	button.add_theme_stylebox_override("hover",
			UiKit.surface(Color(UiKit.MANILA, 0.22), 2.0))
	button.add_theme_stylebox_override("pressed",
			UiKit.surface(Color(UiKit.MANILA, 0.38), 2.0))
	button.pressed.connect(func() -> void: _toggle_energy(key))

	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	row.offset_left = 2.0
	row.offset_right = -2.0
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 6)
	button.add_child(row)

	var stamp := LegendStamp.new()
	row.add_child(stamp)
	_energy_checks[key] = stamp
	row.add_child(LegendResourceIcon.new(color, _energy_texture(key)))

	var label := UiKit.label(I18n.t("energy." + key), UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(label)
	row.add_child(DottedLeader.new())

	var row_data: Dictionary = _energy_counts.get(key, {"sites": 0})
	var count := UiKit.label(str(int(row_data.get("sites", 0))),
			UiKit.FS_SMALL, UiKit.TINTA_SUAVE)
	count.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	count.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(count)
	return button


## Toggle de camada opcional (redes / potencial). Desligado por padrão; o
## mapa só paga a camada quando ela está ligada.
func _make_energy_overlay_row(kind: String) -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_NONE
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(180.0, 22.0)
	button.add_theme_stylebox_override("normal",
			UiKit.flat(Color(0, 0, 0, 0), Color(0, 0, 0, 0), 0.0))
	button.add_theme_stylebox_override("hover",
			UiKit.surface(Color(UiKit.MANILA, 0.22), 2.0))
	button.add_theme_stylebox_override("pressed",
			UiKit.surface(Color(UiKit.MANILA, 0.38), 2.0))
	button.pressed.connect(func() -> void: _toggle_energy_overlay(kind))
	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	row.offset_left = 2.0
	row.offset_right = -2.0
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 6)
	button.add_child(row)
	var stamp := LegendStamp.new()
	row.add_child(stamp)
	_energy_overlay_checks[kind] = stamp
	if kind == "grid":
		row.add_child(LegendSwatch.new(CONNECTION_SWATCH_COLOR, false))
	else:
		row.add_child(LegendSwatch.new(HEAT_SWATCH_COLORS.get(kind, UiKit.TINTA),
				false))
	var label := UiKit.label(I18n.t("map.legend.energy.layer." + kind),
			UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(label)
	return button


func _toggle_energy(key: String) -> void:
	_energy_enabled[key] = not bool(_energy_enabled.get(key, true))
	_sync_energy_auto_heat()
	_refresh_energy_rows()
	energy_filter_changed.emit(_energy_enabled.duplicate())


func _toggle_energy_overlay(kind: String) -> void:
	_energy_overlay[kind] = not bool(_energy_overlay.get(kind, false))
	# Escolha manual do jogador manda: o automático não religa depois.
	if kind == _energy_auto_heat:
		_energy_auto_heat = ""
	_refresh_energy_rows()
	_emit_energy_overlay()


## Com UMA fonte filtrada o calor dela entra sozinho (opacidade baixa, pedida
## na camada). Ao voltar a duas ou mais fontes, desliga só o que foi automático.
func _sync_energy_auto_heat() -> void:
	var only := ""
	var count := 0
	for key: String in ENERGY_SOURCES:
		if bool(_energy_enabled.get(key, true)):
			count += 1
			only = key
	if count != 1:
		only = ""
	if not _energy_auto_heat.is_empty() and _energy_auto_heat != only:
		if _energy_auto_heat != "" \
				and bool(_energy_overlay.get(_energy_auto_heat, false)):
			_energy_overlay[_energy_auto_heat] = false
		_energy_auto_heat = ""
	if only.is_empty() or bool(_energy_overlay.get(only, false)):
		return
	_energy_overlay[only] = true
	_energy_auto_heat = only
	_emit_energy_overlay()


## Estado enviado ao mapa: os toggles + a fonte cujo calor é automático
## (`auto`), para a camada desenhar esse calor em opacidade baixa.
func _emit_energy_overlay() -> void:
	var state := _energy_overlay.duplicate()
	state["auto"] = _energy_auto_heat
	energy_overlay_changed.emit(state)


func _select_all_energy() -> void:
	var all_on := true
	for key in _energy_enabled:
		if not bool(_energy_enabled[key]):
			all_on = false
			break
	for key in _energy_enabled:
		_energy_enabled[key] = not all_on
	_sync_energy_auto_heat()
	_refresh_energy_rows()
	energy_filter_changed.emit(_energy_enabled.duplicate())
	legend_reset_requested.emit()


func _refresh_energy_rows() -> void:
	for key: Variant in _energy_rows:
		var enabled := bool(_energy_enabled.get(key, true))
		var row: Button = _energy_rows[key]
		var stamp: LegendStamp = _energy_checks.get(key)
		if stamp != null:
			stamp.set_on(enabled)
		row.modulate = Color(1, 1, 1, 1.0 if enabled else 0.42)
	for kind: Variant in _energy_overlay_checks:
		var stamp: LegendStamp = _energy_overlay_checks[kind]
		if stamp != null:
			stamp.set_on(bool(_energy_overlay.get(kind, false)))
	_refresh_all_button()


## Ficha do sítio/agregado clicado: valor do recurso e classe, quanto do parque
## atual já está construído e, no hídrico, o disponível (potencial - construído).
func show_energy_info(info: Dictionary) -> void:
	if _legend_box == null or info.is_empty():
		return
	_legend_state = "energy_info"
	_legend_data = info
	_clear_legend_content()

	var source_key := String(info.get("source", "solar"))
	var source := I18n.t("energy." + source_key)
	var aggregate := bool(info.get("aggregate", false))
	var city_id := String(info.get("city_id", ""))
	var city := I18n.city_name(city_id, String(info.get("city", "")))
	var nation := String(info.get("nation", ""))
	var nation_name := I18n.nation_name(nation) if not nation.is_empty() else ""
	var class_label := I18n.t("energy.class." + String(info.get("class", "weak")))
	var title := I18n.t("map.legend.energy.site_name",
			{"source": source, "city": city})
	if aggregate:
		title = I18n.t("map.legend.energy.aggregate_name", {
			"n": int(info.get("count", 0)),
			"source": source,
			"nation": nation_name,
		})
	_legend_header("", title, source, null, "back")

	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 3)
	body.add_child(body_box)
	_legend_box.add_child(body)

	body_box.add_child(_energy_legend_row(source_key,
			I18n.t("map.legend.energy.potential"),
			_format_potential(float(info.get("value", 0.0)),
					String(info.get("unit", "")))))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.energy.class"), class_label, false))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.energy.built"),
			_format_power(float(info.get("built_mw", 0.0))), false))
	var available := float(info.get("available_mw", -1.0))
	if source_key == "hydro" and available >= 0.0:
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.energy.available"),
				_format_power(available), false))
	else:
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.energy.available"),
				I18n.t("map.legend.energy.available_resource",
						{"class": class_label}), false))
	if aggregate:
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.energy.sites"),
				str(int(info.get("count", 0))), false))
	if not city.is_empty():
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.energy.city"), city, false))
	if not nation_name.is_empty():
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.energy.nation"), nation_name, false))
	_legend_hint = _legend_footer(I18n.t("map.legend.energy.detail_hint"))
	body_box.add_child(_legend_hint)
	_legend.visible = true
	_fit_legend()


## Linha de dados com o ícone power_* da fonte no lugar do swatch de cor.
func _energy_legend_row(source: String, text: String,
		detail: String) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 6.0)
	row.add_child(LegendResourceIcon.new(
			ENERGY_SWATCH_COLORS.get(source, UiKit.TINTA),
			_energy_texture(source)))
	var label := UiKit.label(text, UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(label)
	row.add_child(DottedLeader.new())
	var value := UiKit.label(detail, UiKit.FS_SMALL, UiKit.TINTA)
	value.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	value.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	value.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(value)
	return row


## Valor do recurso com a unidade declarada (kWh/kWp/ano, W/m² ou MW).
func _format_potential(value: float, unit: String) -> String:
	var text := ""
	if unit == "MW":
		text = _format_power(value)
	else:
		var decimals := 1 if unit == "W/m²" else 0
		text = UiKit.number(value, decimals) + " " + unit
	return text


## Potência legível: GW acima de 1.000 MW, senão MW (1 decimal abaixo de 10).
func _format_power(mw: float) -> String:
	if mw >= 1000.0:
		return "%.1f GW" % (mw / 1000.0)
	if mw >= 10.0:
		return "%d MW" % int(round(mw))
	return "%.1f MW" % mw


## Limpa o conteúdo da etiqueta e zera as referências dos widgets.
func _clear_legend_content() -> void:
	UiKit.clear(_legend_box)
	_legend_labels.clear()
	_resource_checks.clear()
	_resource_rows.clear()
	_energy_checks.clear()
	_energy_rows.clear()
	_energy_overlay_checks.clear()
	_route_checks.clear()
	_route_rows.clear()
	_legend_title = null
	_legend_subtitle = null
	_legend_hint = null
	_legend_all = null
	_legend_all_glyph = null
	_legend_back = null
	_legend_flag = null
	_routes_meta = null
	_routes_count = null
	_routes_empty = null


## Restaura a legenda geral do modo ativo — filtros de recursos ou a etiqueta de
## rotas — usado quando a seleção de depósito é limpa (clique no vazio).
func show_general_legend() -> void:
	if _legend_box != null:
		if _mode == "routes":
			_render_routes_legend()
		elif _mode == "energy":
			_render_energy_legend()
		else:
			_render_legend_filters()
		_legend.visible = _mode in ["resources", "energy", "routes"]
		_legend.mouse_filter = Control.MOUSE_FILTER_STOP if _legend.visible \
				else Control.MOUSE_FILTER_IGNORE


## Folha de papel claro (corpo) "colada" na etiqueta, com padding reduzido.
func _legend_paper_sheet() -> PanelContainer:
	var body := PanelContainer.new()
	var style := UiKit.paper_stylebox()
	style.content_margin_left = 10
	style.content_margin_right = 10
	style.content_margin_top = 8
	style.content_margin_bottom = 8
	body.add_theme_stylebox_override("panel", style)
	body.mouse_filter = Control.MOUSE_FILTER_STOP
	return body


## Cabeçalho na etiqueta. Linha 1: bandeira (opcional) + título em Black Ops One
## à esquerda e botão de ação (`right`: "all" = Todos, "back" = Voltar) à direita,
## os dois centralizados verticalmente na mesma linha. Linha 2 (opcional): rótulo
## + subtítulo unidos por " · " em Special Elite TINTA_SUAVE, abaixo do título.
## Nada acima do título — ele começa sempre na mesma altura nos quatro estados.
func _legend_header(kind: String, title: String, subtitle: String,
		flag: Texture2D, right: String, subtitle_tip: String = "",
		force_subtitle: bool = false) -> void:
	var header := VBoxContainer.new()
	header.add_theme_constant_override("separation", 1)
	_legend_box.add_child(header)

	var title_row := HBoxContainer.new()
	title_row.add_theme_constant_override("separation", UiKit.SPACE_SM)
	header.add_child(title_row)

	if flag != null:
		# Bandeira em 640 px, proporção do país preservada (sem cortar) e
		# moldura de tinta de 1 px.
		_legend_flag = UiKit.flag_view(flag, Vector2(24.0, 16.0))
		title_row.add_child(_legend_flag)

	_legend_title = UiKit.label(title, UiKit.FS_SUBTITLE, UiKit.TINTA)
	_legend_title.add_theme_font_override("font", UiKit.PAPER_DISPLAY_FONT)
	# Texto do mapa: não captura o mouse (nem vira cursor de texto por cima).
	_legend_title.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_legend_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_legend_title.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	title_row.add_child(_legend_title)

	match right:
		"all":
			_legend_all = _legend_check_all_button()
			_legend_all.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			_legend_all.pressed.connect(_on_legend_all_pressed)
			title_row.add_child(_legend_all)
		"back":
			_legend_back = _legend_back_button()
			_legend_back.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			title_row.add_child(_legend_back)

	var line2 := _legend_line2(kind, subtitle)
	if not line2.is_empty() or force_subtitle:
		_legend_subtitle = UiKit.label(line2, UiKit.FS_CAPTION + 1, UiKit.TINTA_SUAVE)
		_legend_subtitle.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
		if not subtitle_tip.is_empty():
			_legend_subtitle.tooltip_text = subtitle_tip
			_legend_subtitle.mouse_filter = Control.MOUSE_FILTER_STOP
		header.add_child(_legend_subtitle)


## Linha 2 do cabeçalho: rótulo + subtítulo unidos por " · " (vazio quando
## nenhum dos dois existe — "Mapa de recursos" e "Trigo" não têm rótulo, e o
## trigo entra só com o código do território como subtítulo).
func _legend_line2(kind: String, subtitle: String) -> String:
	var parts := PackedStringArray()
	if not kind.is_empty():
		parts.append(kind)
	if not subtitle.is_empty():
		parts.append(subtitle)
	return " · ".join(parts)


## Rodapé informativo: filete fino de 1 px + texto alinhado à esquerda com
## quebra por palavra — nada de justificado, que abre buracos na folha estreita.
func _legend_footer(text: String) -> Control:
	var width := LEGEND_WIDTH - LEGEND_LEFT_PAD - LEGEND_RIGHT_PAD - 20.0

	var block := VBoxContainer.new()
	block.add_theme_constant_override("separation", 4)
	# Rótulo de instrução: só texto, então não segura o mouse do mapa.
	block.mouse_filter = Control.MOUSE_FILTER_IGNORE

	var rule := UiKit.rule(Color(UiKit.TINTA, 0.4))
	rule.custom_minimum_size.x = width
	block.add_child(rule)

	var node := UiKit.label(text, UiKit.FS_SMALL - 1, UiKit.TINTA_SUAVE)
	node.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	node.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	node.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	node.add_theme_constant_override("line_spacing", 0)
	node.custom_minimum_size.x = width
	node.mouse_filter = Control.MOUSE_FILTER_IGNORE
	block.add_child(node)
	return block


## StyleBox de botão de papel: borda de tinta 1 px, cantos suaves.
func _paper_button_style(fill: Color) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = UiKit.TINTA
	style.set_border_width_all(1)
	style.set_corner_radius_all(3)
	style.content_margin_left = 8
	style.content_margin_right = 8
	style.content_margin_top = 3
	style.content_margin_bottom = 3
	return style


## Botão "Todos": quadrado (mesma altura do "Voltar") com caixa que reflete o
## estado dos filtros (✓ todos ligados, vazio nenhum, – parcial). Tooltip troca
## entre "Desmarcar todos" / "Marcar todos".
func _legend_check_all_button() -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_NONE
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(22.0, 22.0)
	button.tooltip_text = I18n.t("map.legend.all_tip")
	button.add_theme_stylebox_override("normal", _legend_action_style(UiKit.MANILA_LIGHT))
	button.add_theme_stylebox_override("hover", _legend_action_style(UiKit.PAPEL_CLARO))
	button.add_theme_stylebox_override("pressed", _legend_action_style(UiKit.ABA_INATIVA))

	_legend_all_glyph = LegendToggleGlyph.new()
	_legend_all_glyph.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_legend_all_glyph.offset_left = 3.0
	_legend_all_glyph.offset_top = 3.0
	_legend_all_glyph.offset_right = -3.0
	_legend_all_glyph.offset_bottom = -3.0
	button.add_child(_legend_all_glyph)
	return button


## StyleBox do botão de ação do cabeçalho sem margem de conteúdo: o glifo
## (ancorado) preenche o quadrado; o fundo papel e a borda de tinta vêm daqui.
func _legend_action_style(fill: Color) -> StyleBoxFlat:
	var style := _paper_button_style(fill)
	style.content_margin_left = 0
	style.content_margin_right = 0
	style.content_margin_top = 0
	style.content_margin_bottom = 0
	return style


## Botão "Voltar": aba de papel claro com borda de tinta e cantos inferiores
## arredondados, na mesma linha do título.
func _legend_back_button() -> Button:
	var button := Button.new()
	button.text = I18n.t("map.legend.back")
	button.focus_mode = Control.FOCUS_NONE
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size.y = 22.0
	button.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	button.add_theme_font_size_override("font_size", UiKit.FS_CAPTION + 1)
	button.tooltip_text = I18n.t("map.legend.back")
	var normal := _paper_button_style(UiKit.PAPEL_CLARO)
	normal.corner_radius_bottom_left = 5
	normal.corner_radius_bottom_right = 5
	button.add_theme_stylebox_override("normal", normal)
	var hover := _paper_button_style(UiKit.PAPEL)
	hover.corner_radius_bottom_left = 5
	hover.corner_radius_bottom_right = 5
	button.add_theme_stylebox_override("hover", hover)
	button.add_theme_stylebox_override("pressed", _paper_button_style(UiKit.ABA_INATIVA))
	button.add_theme_color_override("font_color", UiKit.TINTA)
	button.add_theme_color_override("font_hover_color", UiKit.TINTA)
	button.add_theme_color_override("font_pressed_color", UiKit.TINTA)
	button.pressed.connect(_on_legend_back)
	return button


## Linha de dados: [swatch/ícone] nome ······ valor (líder pontilhado, valor à
## direita). Quando `key` é um recurso conhecido, o swatch de cor vira o SÍMBOLO
## do recurso (ícone tingido dentro de um quadrado arredondado na cor dele);
## senão, mantém o swatch de cor (círculo/losango) — usado nas fichas de cidade,
## trigo/agricultura e depósito.
func _legend_row(color: Color, text: String, detail: String,
		swatch: bool = true, tip: String = "", diamond: bool = false,
		key: String = "") -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 6.0)
	if swatch:
		if not key.is_empty():
			row.add_child(LegendResourceIcon.new(color,
					ProductIcons.texture(key, LegendResourceIcon.ICON_SIZE)))
		else:
			row.add_child(LegendSwatch.new(color, diamond))
	var label := UiKit.label(text, UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	if not tip.is_empty():
		label.tooltip_text = tip
		label.mouse_filter = Control.MOUSE_FILTER_STOP
	else:
		label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(label)
	if not detail.is_empty():
		row.add_child(DottedLeader.new())
		var value := UiKit.label(detail, UiKit.FS_SMALL, UiKit.TINTA)
		value.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
		value.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		value.mouse_filter = Control.MOUSE_FILTER_IGNORE
		row.add_child(value)
	return row


## Substitui a legenda pelos dados do depósito clicado.
func show_deposit_info(info: Dictionary) -> void:
	if _legend_box == null or info.is_empty():
		return
	if String(info.get("kind", "mineral")) == "wheat":
		_show_agriculture_info(info)
		return
	_legend_state = "deposit"
	_legend_data = info
	_clear_legend_content()

	# Um recurso por marcador (os iguais já fundidos na geração). O subtítulo
	# mostra o tipo de lavra (se o nome do território traz o sufixo), como nas
	# demais fichas.
	var display := _territory_display_name(info)
	var split := _split_deposit_name(display)
	var subtitle := _region_subtitle(info)
	var subtitle_tip := _region_subtitle_tip(info)
	if subtitle.is_empty() and not String(split["type"]).is_empty():
		subtitle = I18n.t(String(split["type"]))
	_legend_header("", String(split["name"]), subtitle, null, "back", subtitle_tip)

	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 3)
	body.add_child(body_box)
	_legend_box.add_child(body)

	var resource := String(info.get("resource", ""))
	var reserve := float(info.get("reserve_kt", 0.0))
	body_box.add_child(_legend_row(_resource_color(resource),
			I18n.t("resource." + resource), _format_mass(reserve), true, "", false,
			resource))
	var situation := String(info.get("situation", ""))
	var sit_level := _situation_level(situation)
	if sit_level > 0:
		body_box.add_child(_legend_situation_block(sit_level, situation))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.quality"),
			"%d%%" % int(round(float(info.get("quality", 0.0)) * 100.0)),
			false))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.depth"), "%d m" % int(info.get("depth_m", 0)),
			false))
	var owners: Array = info.get("owners", [])
	if not owners.is_empty():
		body_box.add_child(_legend_row(Color.TRANSPARENT,
				I18n.t("map.legend.deposit_owner" if owners.size() == 1
						else "map.legend.deposit_owners"),
				_deposit_owner_text(owners), false))

	_legend_hint = _legend_footer(I18n.t("map.legend.deposit_hint"))
	body_box.add_child(_legend_hint)
	_legend.visible = true
	_fit_legend()


## Ficha de recurso agrícola (renovável): aptidão, fertilidade e cultivável.
## Mesmo layout da ficha de mina, mas sem reserva — a produção é um fluxo.
func _show_agriculture_info(info: Dictionary) -> void:
	_legend_state = "agriculture"
	_legend_data = info
	_clear_legend_content()

	_legend_header("", _territory_display_name(info), _region_subtitle(info),
			null, "back", _region_subtitle_tip(info))

	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 3)
	body.add_child(body_box)
	_legend_box.add_child(body)

	var resource := String(info.get("resource", "wheat"))
	var suitability := float(info.get("suitability", 0.0))
	body_box.add_child(_legend_row(_resource_color(resource),
			I18n.t("resource." + resource), "%d%%" % int(round(suitability * 100.0)),
			true, "", true, resource))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.fertility"),
			"%d%%" % int(round(float(info.get("fertility", 0.0)) * 100.0)),
			false, I18n.t("map.legend.fertility_tip")))
	body_box.add_child(_legend_row(Color.TRANSPARENT,
			I18n.t("map.legend.cultivable"),
			"%d%%" % int(round(float(info.get("cultivable", 0.0)) * 100.0)),
			false, I18n.t("map.legend.cultivable_tip")))

	body_box.add_child(_legend_footer(_friendly_terrain(info)))
	_legend.visible = true
	_fit_legend()


## Compõe "Clima: X", "Solo: Y" e "Relevo: Z" (um por linha) em termos
## amigáveis a partir dos campos crus (climate = "zona_aridez", soil_type, relief).
func _friendly_terrain(info: Dictionary) -> String:
	var climate := String(info.get("climate", ""))
	var aridity := "humid"
	var zone := climate
	if climate.ends_with("_desert"):
		aridity = "desert"
		zone = climate.trim_suffix("_desert")
	elif climate.ends_with("_steppe"):
		aridity = "steppe"
		zone = climate.trim_suffix("_steppe")
	elif climate.ends_with("_humid"):
		aridity = "humid"
		zone = climate.trim_suffix("_humid")
	var parts := PackedStringArray()
	parts.append(I18n.t("map.legend.climate") + ": " + I18n.t("climate.zone." + zone)
			+ " " + I18n.t("climate.aridity." + aridity))
	var soil := String(info.get("soil_type", ""))
	if not soil.is_empty():
		parts.append(I18n.t("map.legend.soil") + ": " + I18n.t("climate.soil." + soil))
	var relief := String(info.get("relief", ""))
	if not relief.is_empty():
		parts.append(I18n.t("map.legend.relief") + ": " + I18n.t("climate.relief." + relief))
	return "\n".join(parts)


## Nomes localizados das cidades donas de uma jazida (até 3 + contagem). O
## marcador pode agregar várias jazidas; cada uma tem seu dono (regra A1).
func _deposit_owner_text(owners: Array) -> String:
	var labels: Array = []
	for owner in owners.slice(0, 3):
		labels.append(I18n.city_name(String(owner), String(owner)))
	if owners.size() > 3:
		labels.append("+%d" % (owners.size() - 3))
	return ", ".join(labels)


## Nome localizado da região (pt/en/es) para o título da ficha.
func _territory_display_name(info: Dictionary) -> String:
	var locale := I18n.locale
	if locale.begins_with("pt"):
		return String(info.get("name_pt", ""))
	if locale.begins_with("es"):
		return String(info.get("name_es", ""))
	return String(info.get("name_en", ""))


## Substitui a legenda pelos recursos que a cidade acessa.
func show_city_resources(city_id: String, entries: Array) -> void:
	if _legend_box == null:
		return
	_legend_state = "city"
	_legend_city_entries = entries
	_legend_data = {"city_id": city_id}
	_clear_legend_content()

	var city := _find_city(city_id)
	var title := ""
	var flag: Texture2D = null
	if not city.is_empty():
		title = I18n.city_name(String(city["id"]), String(city["name"]))
		flag = UiKit.nation_flag(String(city["nation"]))
	_legend_header("", title, "", flag, "back")

	var body := _legend_paper_sheet()
	var body_box := VBoxContainer.new()
	body_box.add_theme_constant_override("separation", 3)
	body.add_child(body_box)
	_legend_box.add_child(body)

	if entries.is_empty():
		body_box.add_child(_legend_footer(I18n.t("map.legend.city_empty")))
	else:
		for entry in entries:
			var key := String(entry["kind"])
			var detail := ""
			if RENEWABLE_KEYS.has(key):
				detail = "%d%%" % int(round(float(entry.get("value", 0.0)) * 100.0))
			else:
				detail = "×%d · %s" % [
					int(entry.get("count", 1)),
					_format_mass(float(entry.get("reserve_kt", 0.0))),
				]
			body_box.add_child(_legend_row(_resource_color(key),
					I18n.t("resource." + key), detail, true, "", RENEWABLE_KEYS.has(key),
					key))

	_legend_hint = _legend_footer(I18n.t("map.legend.city_hint"))
	body_box.add_child(_legend_hint)
	_legend.visible = true
	_fit_legend()


func _resource_color(key: String) -> Color:
	for entry in RESOURCE_LEGEND:
		if String(entry["key"]) == key:
			return entry["color"]
	return UiKit.TEXT_DIM


func _status_key(code: int) -> String:
	match code:
		0:
			return "producer"
		1:
			return "past"
		2:
			return "prospect"
		3:
			return "occurrence"
		_:
			return "unknown"


## Formata uma reserva em kt (kilotoneladas) na unidade mais legível:
## kg < t < kt < Mt < Gt, com 2–3 algarismos significativos — nunca "0,0".
## Minerais têm ordens de grandeza muito diferentes (ouro em kg/t, ferro em Gt),
## então a unidade acompanha a magnitude.
func _format_mass(kt: float) -> String:
	if kt >= 1000000.0:
		return _mass_sig(kt / 1000000.0) + " Gt"
	if kt >= 1000.0:
		return _mass_sig(kt / 1000.0) + " Mt"
	if kt >= 1.0:
		return _mass_sig(kt) + " kt"
	if kt >= 0.001:
		return _mass_sig(kt * 1000.0) + " t"
	var kg := kt * 1000000.0
	if kg < 0.5:
		return "< 0,5 kg"
	return _mass_sig(kg) + " kg"


## Número com 2–3 algarismos significativos (1 casa decimal abaixo de 100,
## inteiro acima). O chamador garante valor >= 0,5 na unidade, então nunca
## produz "0,0".
func _mass_sig(value: float) -> String:
	if absf(value) < 100.0:
		return UiKit.number(value, 1)
	return UiKit.number(value, 0)


## Nome de exibição do país da região (código ISO-3 do Natural Earth). Nação
## jogável usa o nome localizado curado (`I18n.nation_name`); nação não jogável
## usa o nome localizado do Natural Earth admin-0 (gerado por
## `name_territories.py`), com fallback para o código ISO-3 quando não há nome.
## Só a Holanda diverge entre o jogo (NED) e o Natural Earth (NLD).
func _region_country_name(code: String) -> String:
	if code.is_empty():
		return ""
	var tag := "NED" if code == "NLD" else code
	var name := I18n.nation_name(tag)
	if not name.begins_with("nation."):
		return name
	var localized := _country_localized_name(tag)
	return tag if localized.is_empty() else localized


## Nome localizado de um país não jogável (adm0_a3 -> nome), lido de
## `country_names.json` (gerado do Natural Earth admin-0, campos NAME_PT/EN/ES).
## Vazio quando não há nome — o chamador cai no código ISO-3.
func _country_localized_name(code: String) -> String:
	if _country_names.is_empty():
		_country_names = _load_country_names()
	return String(_country_names.get(code, {}).get(I18n.locale, ""))


static var _country_names: Dictionary = {}


func _load_country_names() -> Dictionary:
	var parsed: Variant = JSON.parse_string(
			FileAccess.get_file_as_string(COUNTRY_NAMES_PATH))
	if typeof(parsed) != TYPE_DICTIONARY:
		return {}
	return parsed


## Subtítulo da ficha quando o marcador agrega uma região: "{País} · reúne {N}
## jazidas" (minerais) ou "{País} · {N} regiões produtoras" (culturas), com
## N = region_count. Sem área — a antiga "1,8 M km²" confundia. Quando N = 1,
## só o nome do país. Vazio quando o marcador não é agregado.
func _region_subtitle(info: Dictionary) -> String:
	if not bool(info.get("aggregate", false)):
		return ""
	var name := _region_country_name(String(info.get("country", "")))
	var count := int(info.get("region_count", 1))
	if count <= 1:
		return name
	if String(info.get("kind", "mineral")) == "wheat":
		return I18n.t("map.legend.crop_regions", {"pais": name, "n": count})
	return I18n.t("map.legend.deposits_in", {"pais": name, "n": count})


## Tooltip do subtítulo agregado: explica que o marcador representa N jazidas
## (minerais, com a reserva somada) ou N regiões produtoras (culturas) próximas.
## Vazio quando não há contagem a explicar (não agregado ou N = 1).
func _region_subtitle_tip(info: Dictionary) -> String:
	if not bool(info.get("aggregate", false)):
		return ""
	var count := int(info.get("region_count", 1))
	if count <= 1:
		return ""
	if String(info.get("kind", "mineral")) == "wheat":
		return I18n.t("map.legend.crop_regions_tip", {"n": count})
	return I18n.t("map.legend.deposits_tip", {"n": count})


## Separa o tipo de lavra do nome do depósito ("Khouribga Underground" →
## {"name": "Khouribga", "type": "map.legend.type.underground"}). Sem sufixo
## conhecido, devolve o nome íntegro e tipo vazio.
func _split_deposit_name(name: String) -> Dictionary:
	var lower := name.to_lower()
	for entry in DEPOSIT_TYPE_SUFFIXES:
		var suffix: String = entry[0]
		if lower.ends_with(suffix):
			var clean := name.substr(0, name.length() - suffix.length()).strip_edges()
			if not clean.is_empty():
				return {"name": clean, "type": entry[1]}
	return {"name": name, "type": ""}


## Posição do estágio no ciclo ocorrência→prospecção→produtor (1..3); 0 para
## "Exaurido"/"Desconhecido", estados terminais fora do ciclo.
func _deposit_stage_n(status: int) -> int:
	match _status_key(status):
		"occurrence":
			return 1
		"prospect":
			return 2
		"producer":
			return 3
		_:
			return 0


## Cor do estágio: interpola vermelho (início) → verde (produtor) por N/M.
func _stage_color(n: int) -> Color:
	var ratio := clampf(float(n) / float(DEPOSIT_STAGE_COUNT), 0.0, 1.0)
	return UiKit.STAGE_START.lerp(UiKit.STAGE_PRODUCING, ratio)


## Bloco do estágio do depósito: barra segmentada sem rótulo numérico.
## Substitui a antiga linha "Estágio: <nome>"; o nome do estágio vira tooltip.
## "Exaurido" enche a barra em tons apagados; "Desconhecido" fica vazio.
func _legend_stage_block(status: int) -> Control:
	var key := _status_key(status)
	var tooltip := I18n.t("resource.status." + key)
	var n := _deposit_stage_n(status)
	var depleted := key == "past"
	var fill_n := DEPOSIT_STAGE_COUNT if depleted else n

	var block := MarginContainer.new()
	block.add_theme_constant_override("margin_top", 4)
	block.add_theme_constant_override("margin_bottom", 4)
	block.tooltip_text = tooltip

	var track := HBoxContainer.new()
	track.add_theme_constant_override("separation", 2)
	track.mouse_filter = Control.MOUSE_FILTER_IGNORE
	block.add_child(track)

	for i in DEPOSIT_STAGE_COUNT:
		var filled := i < fill_n
		var fill := Color(UiKit.TINTA, 0.10)
		if filled:
			fill = Color(UiKit.TINTA_SUAVE, 0.55) if depleted else _stage_color(fill_n)
		var seg := Panel.new()
		var style := UiKit.flat(fill, Color(UiKit.TINTA, 0.35), 0.0)
		style.set_corner_radius_all(2)
		seg.add_theme_stylebox_override("panel", style)
		seg.custom_minimum_size = Vector2(0.0, 9.0)
		seg.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		seg.mouse_filter = Control.MOUSE_FILTER_IGNORE
		track.add_child(seg)

	return block


## Nível da situação do depósito na escala 1..5 (intacta=5 … residual=1); 0 para
## desconhecida — nesse caso a barra não é desenhada.
func _situation_level(situation: String) -> int:
	match situation:
		"intact":
			return 5
		"abundant":
			return 4
		"moderate":
			return 3
		"scarce":
			return 2
		"residual":
			return 1
		_:
			return 0


## Bloco da situação do depósito: barra de 5 segmentos sem rótulo numérico,
## no mesmo formato da barra de estágio e sem rótulo "Situação" — o nome
## traduzido da situação vira tooltip.
func _legend_situation_block(level: int, situation: String) -> Control:
	var tooltip := I18n.t("map.legend.situation." + situation)

	var block := MarginContainer.new()
	block.add_theme_constant_override("margin_top", 4)
	block.add_theme_constant_override("margin_bottom", 4)
	block.tooltip_text = tooltip

	block.add_child(SituationBar.new(level))
	return block


func _make_resource_row(key: String, color: Color) -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_NONE
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(180.0, 24.0)
	button.add_theme_stylebox_override("normal",
			UiKit.flat(Color(0, 0, 0, 0), Color(0, 0, 0, 0), 0.0))
	button.add_theme_stylebox_override("hover",
			UiKit.surface(Color(UiKit.MANILA, 0.22), 2.0))
	button.add_theme_stylebox_override("pressed",
			UiKit.surface(Color(UiKit.MANILA, 0.38), 2.0))
	button.pressed.connect(func() -> void: _toggle_resource(key))

	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	row.offset_left = 2.0
	row.offset_right = -2.0
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 6)
	button.add_child(row)

	var stamp := LegendStamp.new()
	row.add_child(stamp)
	_resource_checks[key] = stamp

	row.add_child(LegendSwatch.new(color, RENEWABLE_KEYS.has(key)))

	# Ícone do recurso (15 px, tingido de tinta) ao lado do swatch de cor.
	var icon := ProductIcons.make(key, 15.0)
	row.add_child(icon)

	var label := UiKit.label(I18n.t("resource." + key), UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(label)
	_legend_labels[key] = label

	row.add_child(DottedLeader.new())

	var count := UiKit.label(str(int(_resource_counts.get(key, 0))),
			UiKit.FS_SMALL, UiKit.TINTA_SUAVE)
	count.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	count.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(count)
	return button


func _resource_counts_from_file() -> Dictionary:
	var counts := {}
	for key in RESOURCE_KEYS:
		counts[key] = 0
	for key in RENEWABLE_KEYS:
		counts[key] = 0
	var data: Variant = JSON.parse_string(
			FileAccess.get_file_as_string(RESOURCE_POINTS_PATH))
	if typeof(data) != TYPE_DICTIONARY:
		return counts
	for point in data.get("minerals", []):
		var index := clampi(int(point[2]), 0, RESOURCE_KEYS.size() - 1)
		var key := String(RESOURCE_KEYS[index])
		counts[key] = int(counts.get(key, 0)) + 1
	for point in data.get("renewables", []):
		var index := clampi(int(point[2]), 0, RENEWABLE_KEYS.size() - 1)
		var key := String(RENEWABLE_KEYS[index])
		counts[key] = int(counts.get(key, 0)) + 1
	return counts


func _toggle_resource(key: String) -> void:
	_resource_enabled[key] = not bool(_resource_enabled.get(key, true))
	_refresh_resource_rows()
	resource_filter_changed.emit(_resource_enabled.duplicate())


func _select_all_resources() -> void:
	# Toggle: se TODOS estão ligados, desliga todos; caso contrário, liga todos.
	var all_on := true
	for key in _resource_enabled:
		if not bool(_resource_enabled[key]):
			all_on = false
			break
	for key in _resource_enabled:
		_resource_enabled[key] = not all_on
	_refresh_resource_rows()
	resource_filter_changed.emit(_resource_enabled.duplicate())
	legend_reset_requested.emit()


## "Todos" do cabeçalho despacha para o filtro do modo ativo (recursos/energia).
func _on_legend_all_pressed() -> void:
	if _mode == "energy":
		_select_all_energy()
	else:
		_select_all_resources()


## "Voltar" para a lista: limpa a seleção no mapa e restaura os filtros.
func _on_legend_back() -> void:
	legend_reset_requested.emit()
	_render_legend_filters()


func _refresh_resource_rows() -> void:
	for key in _resource_rows:
		var enabled := bool(_resource_enabled.get(key, true))
		var stamp: LegendStamp = _resource_checks[key]
		stamp.set_on(enabled)
		var label: Label = _legend_labels[key]
		label.add_theme_color_override("font_color",
				UiKit.TINTA if enabled else Color(UiKit.TINTA, 0.45))
		(_resource_rows[key] as Button).modulate = Color(1, 1, 1, 1.0 if enabled else 0.42)
	_refresh_all_button()


## Atualiza o glifo (✓ / – / vazio) e a tooltip do botão "Todos" conforme o
## estado dos filtros: todos ligados = "Desmarcar todos"; senão = "Marcar todos".
func _refresh_all_button() -> void:
	if _legend_all == null or _legend_all_glyph == null:
		return
	var filters := _energy_enabled if _mode == "energy" else _resource_enabled
	var all_on := true
	var any_on := false
	for key in filters:
		if bool(filters[key]):
			any_on = true
		else:
			all_on = false
	var state := "partial"
	if all_on:
		state = "all"
	elif not any_on:
		state = "none"
	_legend_all_glyph.set_state(state)
	_legend_all.tooltip_text = I18n.t(
			"map.legend.uncheck_all_tip" if all_on else "map.legend.all_tip")


## Etiqueta do modo rotas — a MESMA "Etiqueta de inventário" manila do mapa de
## recursos: título, período + top-N, filtro por modal, amostras de cor/espessura
## e rodapé. Os números vêm do mapa por `set_routes_stats`; sem dado, a etiqueta
## mostra o estado vazio honesto, nunca um volume inventado.
func _render_routes_legend() -> void:
	if _legend_box == null:
		return
	_legend_state = "routes"
	_clear_legend_content()

	_legend_header("", I18n.t("map.legend.routes.title"), _routes_meta_text(),
			null, "", "", true)
	_routes_meta = _legend_subtitle

	var body := _legend_paper_sheet()
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 3)
	body.add_child(box)
	_legend_box.add_child(body)

	for modal in ["land", "sea"]:
		box.add_child(_make_routes_filter_row(modal))

	box.add_child(_legend_section_title(
			I18n.t("map.legend.routes.thickness") + " · " \
			+ I18n.t("map.routes.unit")))
	for step in ROUTE_THICKNESS_STEPS:
		box.add_child(_routes_thickness_row(float(step)))

	_routes_count = UiKit.label("", UiKit.FS_SMALL - 1, UiKit.TINTA_SUAVE)
	_routes_count.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	_routes_count.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(_routes_count)

	_routes_empty = UiKit.label(I18n.t("map.legend.routes.empty"),
			UiKit.FS_SMALL, UiKit.TINTA_SUAVE)
	_routes_empty.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	_routes_empty.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_routes_empty.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(_routes_empty)

	_legend_hint = _legend_footer(I18n.t("map.legend.routes.hint"))
	box.add_child(_legend_hint)

	_refresh_routes_rows()
	_refresh_routes_meta()
	_fit_legend()


## Filete curto de seção na folha de papel (sem rótulo; o título vem depois).
func _legend_section_title(text: String) -> Control:
	var block := VBoxContainer.new()
	block.add_theme_constant_override("separation", 3)
	block.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var rule := UiKit.rule(Color(UiKit.TINTA, 0.35))
	rule.custom_minimum_size.x = LEGEND_WIDTH - LEGEND_LEFT_PAD - LEGEND_RIGHT_PAD - 20.0
	block.add_child(rule)
	var label := UiKit.label(text.to_upper(), UiKit.FS_CAPTION, UiKit.TINTA_SUAVE)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	block.add_child(label)
	return block


## Linha de filtro do modal: carimbo redondo + amostra da seta + nome. Desligar
## só esconde aquele modal no mapa (o agregado de 7 dias continua intacto).
func _make_routes_filter_row(modal: String) -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_ALL
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(180.0, 26.0)
	button.add_theme_stylebox_override("normal",
			UiKit.flat(Color(0, 0, 0, 0), Color(0, 0, 0, 0), 0.0))
	button.add_theme_stylebox_override("hover",
			UiKit.surface(Color(UiKit.MANILA, 0.22), 2.0))
	button.add_theme_stylebox_override("pressed",
			UiKit.surface(Color(UiKit.MANILA, 0.38), 2.0))
	button.add_theme_stylebox_override("focus", UiKit.outline(UiKit.CARIMBO))
	button.pressed.connect(func() -> void: _toggle_route_modal(modal))

	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	row.offset_left = 2.0
	row.offset_right = -2.0
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 6)
	button.add_child(row)

	var stamp := LegendStamp.new()
	row.add_child(stamp)
	_route_checks[modal] = stamp

	var color := ROUTE_LAND_COLOR if modal == "land" else ROUTE_SEA_COLOR
	var is_sea := modal == "sea"
	# O marítimo é pesponto fino sem cabeça no mapa; a amostra segue o mesmo
	# desenho para a legenda não prometer uma seta que o mapa não tem. A
	# espessura fica no meio da faixa do mapa (1,5..3 px): nem 1 px (some).
	row.add_child(LegendFlowSample.new(color, 2.4 if is_sea else 3.0, is_sea))

	var label := UiKit.label(I18n.t("map.routes." + modal), UiKit.FS_SMALL,
			UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(label)

	_route_rows[modal] = button
	return button


## Linha da escala de espessura: amostra da seta com o mesmo traço do mapa e o
## volume correspondente (t/dia) à direita.
func _routes_thickness_row(volume: float) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 6)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var thickness := lerpf(2.0, 8.0, clampf(log(1.0 + volume) / log(10001.0),
			0.0, 1.0))
	row.add_child(LegendFlowSample.new(UiKit.TINTA, thickness))
	var label := UiKit.label(UiKit.number(volume), UiKit.FS_SMALL, UiKit.TINTA)
	label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(label)
	row.add_child(DottedLeader.new())
	var value := UiKit.label(I18n.t("map.routes.unit"), UiKit.FS_CAPTION + 1,
			UiKit.TINTA_SUAVE)
	value.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	value.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(value)
	return row


func _toggle_route_modal(modal: String) -> void:
	_route_filter[modal] = not bool(_route_filter.get(modal, true))
	_refresh_routes_rows()
	trade_filter_changed.emit(bool(_route_filter.get("land", true)),
			bool(_route_filter.get("sea", true)))


func _refresh_routes_rows() -> void:
	for modal in _route_checks:
		var on := bool(_route_filter.get(modal, true))
		(_route_checks[modal] as LegendStamp).set_on(on)
		var row: Button = _route_rows.get(modal)
		if row != null:
			row.modulate = Color(1, 1, 1, 1.0 if on else 0.42)


## Texto da linha 2: "Últimos 7 dias · Top 24" com os valores reais do mapa.
func _routes_meta_text() -> String:
	var days := int(_route_stats.get("days", 0))
	var top := int(_route_stats.get("limit", 0))
	var parts := PackedStringArray()
	if days > 0:
		parts.append(I18n.t("map.legend.routes.days",
				{"days": UiKit.number(days)}))
	if top > 0:
		parts.append(I18n.t("map.legend.routes.top",
				{"n": UiKit.number(top)}))
	return " · ".join(parts)


## Números vivos da legenda: limite top-N do zoom, total agregado e quantos
## arcos estão desenhados depois do filtro. Chamado por main_game.gd.
func set_routes_stats(limit: int, total: int, shown: int, days: int) -> void:
	var next := {"limit": limit, "total": total, "shown": shown, "days": days}
	if next == _route_stats:
		return
	_route_stats = next
	_refresh_routes_meta()


func _refresh_routes_meta() -> void:
	if _legend_state != "routes":
		return
	if _routes_meta != null:
		_routes_meta.text = _routes_meta_text()
	if _routes_count != null:
		var total := int(_route_stats.get("total", 0))
		var shown := int(_route_stats.get("shown", 0))
		_routes_count.text = "" if total <= 0 else I18n.t(
				"map.legend.routes.showing",
				{"shown": UiKit.number(shown), "total": UiKit.number(total)})
	if _routes_empty != null:
		_routes_empty.visible = int(_route_stats.get("total", 0)) <= 0
	if _legend != null:
		_fit_legend()


## Reconstrói a legenda ao trocar de idioma, preservando o estado atual.
func _refresh_legend() -> void:
	if _legend == null or not _legend.visible:
		return
	match _legend_state:
		"deposit":
			show_deposit_info(_legend_data)
		"agriculture":
			show_deposit_info(_legend_data)
		"energy_info":
			show_energy_info(_legend_data)
		"city":
			show_city_resources(String(_legend_data.get("city_id", "")),
					_legend_city_entries)
		"routes":
			_render_routes_legend()
		"energy":
			_render_energy_legend()
		_:
			_render_legend_filters()


func _set_map_mode(mode: String) -> void:
	if not MAP_MODES.has(mode):
		return
	_mode = mode
	_refresh_mode_bar()
	if _legend_box != null:
		if mode == "resources":
			_render_legend_filters()
		elif mode == "energy":
			_render_energy_legend()
		elif mode == "routes":
			_render_routes_legend()
	map_mode_requested.emit(mode)


func set_map_mode(mode: String) -> void:
	_set_map_mode(mode)


func map_mode() -> String:
	return _mode


# --- Minimapa ----------------------------------------------------------------

func _build_minimap() -> void:
	_minimap = Minimap.new()
	_minimap.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_RIGHT)
	_root.add_child(_minimap)
	var full := Minimap.total_size()
	_minimap.offset_right = -UiKit.SPACE_LG
	_minimap.offset_bottom = -UiKit.SPACE_XL
	_minimap.offset_left = _minimap.offset_right - full.x
	_minimap.offset_top = _minimap.offset_bottom - full.y
	_minimap.point_requested.connect(func(uv: Vector2) -> void: map_point_requested.emit(uv))
	_minimap.mode_requested.connect(_set_map_mode)
	_configure_minimap()


## Área vista pela câmera, em UV do mapa (chamado por main_game.gd).
func set_minimap_view(center_uv: Vector2, size_uv: Vector2) -> void:
	if _minimap != null:
		_minimap.set_view(center_uv, size_uv)


## Textura do território do minimapa (dono por província; main_game.gd).
func set_minimap_territory(texture: Texture2D) -> void:
	if _minimap != null:
		_minimap.set_territory_texture(texture)


## Ficha manila das cidades da nação do jogador, colada à borda direita abaixo da
## topbar (o antigo espaço da doca), recolhível e ACIMA do minimapa. Um clique
## centraliza a câmera (mesmo `city_focused` do minimapa) e o duplo clique abre a
## ficha T3.
func _build_city_list() -> void:
	_city_list = NATION_CITY_LIST.new()
	_city_list.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	_root.add_child(_city_list)
	_city_list.offset_right = -UiKit.SPACE_LG
	_city_list.offset_left = _city_list.offset_right - CITY_LIST_WIDTH
	_city_list.offset_top = TOP_BAR_HEIGHT + UiKit.SPACE_SM
	_city_list.offset_bottom = _city_list.offset_top
	_city_list.city_clicked.connect(func(city_id: String) -> void:
		city_focused.emit(city_id))
	_city_list.city_activated.connect(func(city_id: String) -> void:
		open_city(city_id))


## Cidades da nação do jogador, da mais populosa para a menos. O texto é
## formatado aqui; a lista só desenha (mesma divisão de trabalho do UiKit).
func _refresh_city_list() -> void:
	if _city_list == null:
		return
	# A4: colunas por cidade (Packed arrays), sem Dictionary por cidade.
	var columns := Economy.city_columns()
	var ids: PackedStringArray = columns.get("id", PackedStringArray())
	var names: PackedStringArray = columns.get("name", PackedStringArray())
	var nations: PackedStringArray = columns.get("nation", PackedStringArray())
	var population: PackedFloat64Array = columns.get("population",
			PackedFloat64Array())
	var deficit: PackedFloat64Array = columns.get("deficit", PackedFloat64Array())
	var picked: Array = []
	for index in ids.size():
		if nations[index] != PLAYER_NATION:
			continue
		picked.append({
			"id": ids[index],
			"name": I18n.city_name(ids[index], names[index]),
			"population": _compact_population(population[index]),
			"alert": deficit[index] > 0.0,
			"population_raw": population[index],
		})
	picked.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a.get("population_raw", 0.0)) \
				> float(b.get("population_raw", 0.0)))

	var rows: Array = []
	for city in picked:
		city.erase("population_raw")
		rows.append(city)
	_city_list.set_rows(I18n.t("hud.city_list.title", {
		"nation": I18n.nation_name(PLAYER_NATION),
		"n": UiKit.number(rows.size()),
	}), rows)


# --- Barra superior ----------------------------------------------------------

func _build_top_bar() -> void:
	_top_holder = PanelContainer.new()
	_top_holder.set_anchors_and_offsets_preset(Control.PRESET_TOP_WIDE)
	_top_holder.offset_top = 0.0
	_top_holder.offset_bottom = TOP_BAR_HEIGHT
	_top_holder.mouse_filter = Control.MOUSE_FILTER_STOP

	# Sem borda nem arredondamento: a barra encosta em y=0 sem fresta do mapa.
	var style := StyleBoxFlat.new()
	style.bg_color = UiKit.BARRA_FUNDO
	style.set_border_width_all(0)
	style.set_corner_radius_all(0)
	style.content_margin_left = UiKit.SPACE_MD
	style.content_margin_right = UiKit.SPACE_MD
	style.content_margin_top = 0.0
	style.content_margin_bottom = 0.0
	_top_holder.add_theme_stylebox_override("panel", style)
	_root.add_child(_top_holder)

	# Borda inferior dupla (filete): duas linhas de 1 px com vão de 2 px.
	var filete_top := ColorRect.new()
	filete_top.color = UiKit.BARRA_FILETE
	filete_top.mouse_filter = Control.MOUSE_FILTER_IGNORE
	filete_top.set_anchors_and_offsets_preset(Control.PRESET_TOP_WIDE)
	filete_top.offset_top = TOP_BAR_HEIGHT - 4.0
	filete_top.offset_bottom = TOP_BAR_HEIGHT - 3.0
	_root.add_child(filete_top)

	var filete_bottom := ColorRect.new()
	filete_bottom.color = UiKit.BARRA_FILETE
	filete_bottom.mouse_filter = Control.MOUSE_FILTER_IGNORE
	filete_bottom.set_anchors_and_offsets_preset(Control.PRESET_TOP_WIDE)
	filete_bottom.offset_top = TOP_BAR_HEIGHT - 1.0
	filete_bottom.offset_bottom = TOP_BAR_HEIGHT
	_root.add_child(filete_bottom)

	_render_top_bar()


func _render_top_bar() -> void:
	UiKit.clear(_top_holder)
	_metric_values.clear()
	_speed_buttons.clear()

	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", UiKit.SPACE_LG)
	_top_holder.add_child(row)

	row.add_child(_nation_block())
	row.add_child(_vertical_rule())
	row.add_child(_clock_block())
	row.add_child(UiKit.spacer())

	_metric_values["population"] = _metric_block(row, "hud.population", "hud.tip.population", METRIC_ICONS["population"])
	row.add_child(_vertical_rule())
	_metric_values["stock"] = _metric_block(row, "hud.stock", "hud.tip.stock", METRIC_ICONS["stock"])
	row.add_child(_vertical_rule())
	_metric_values["deficit"] = _metric_block(row, "hud.deficit", "hud.tip.deficit", METRIC_ICONS["deficit"])
	row.add_child(_vertical_rule())
	_metric_values["transit"] = _metric_block(row, "hud.transit", "hud.tip.transit", METRIC_ICONS["transit"])
	row.add_child(_vertical_rule())

	row.add_child(_speed_block())

	# O sino abre a janela de alertas (tela de dados): sem ela, o botão não nasce
	# e `_update_top_bar` nem deriva a lista de alertas.
	if data_screens_enabled:
		_alerts_button = _bell_button()
		_alerts_button.pressed.connect(func() -> void: _open_screen("alerts"))
		row.add_child(_alerts_button)

	var menu := _bar_button("≡", I18n.t("hud.menu"))
	menu.pressed.connect(_open_menu)
	row.add_child(menu)

	_update_top_bar()


func _nation_block() -> Control:
	var box := HBoxContainer.new()
	box.add_theme_constant_override("separation", UiKit.SPACE_SM + 2)
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	var swatch := ColorRect.new()
	swatch.color = UiKit.nation_color(PLAYER_NATION)
	swatch.custom_minimum_size = Vector2(4.0, 40.0)
	swatch.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	swatch.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(swatch)

	# Bandeira em 640 px dentro de 40×27, proporção do país preservada.
	box.add_child(UiKit.flag_view(UiKit.nation_flag(PLAYER_NATION),
			Vector2(40.0, 27.0)))

	var text := VBoxContainer.new()
	text.add_theme_constant_override("separation", 0)
	text.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	var name_label := UiKit.label(I18n.nation_name(PLAYER_NATION), BAR_NAME_SIZE, UiKit.BARRA_TEXTO)
	name_label.add_theme_font_override("font", UiKit.PAPER_DISPLAY_FONT)
	name_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	text.add_child(name_label)

	box.add_child(text)
	return box


func _clock_block() -> Control:
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 1)
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	_date_label = UiKit.label("", BAR_DATE_SIZE, UiKit.BARRA_FILETE)
	_date_label.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	_date_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	box.add_child(_date_label)

	var bottom := HBoxContainer.new()
	bottom.add_theme_constant_override("separation", UiKit.SPACE_SM + 2)

	_day_label = _metric_caption("")
	bottom.add_child(_day_label)
	bottom.add_child(_day_progress_bar())
	box.add_child(bottom)

	return box


func _day_progress_bar() -> Control:
	var track := Control.new()
	track.custom_minimum_size = Vector2(128.0, 4.0)
	track.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	track.mouse_filter = Control.MOUSE_FILTER_IGNORE

	var background := ColorRect.new()
	background.color = Color(UiKit.BARRA_FILETE, 0.25)
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	track.add_child(background)

	_day_fill = ColorRect.new()
	_day_fill.color = UiKit.BARRA_FILETE
	_day_fill.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_day_fill.anchor_right = 0.0
	_day_fill.anchor_bottom = 1.0
	_day_fill.offset_right = 0.0
	_day_fill.offset_bottom = 0.0
	track.add_child(_day_fill)

	return track


## Indicador da barra: ícone tingido, rótulo pequeno e valor em destaque.
func _metric_block(row: HBoxContainer, key: String, tip_key: String,
		icon: Texture2D) -> Label:
	var box := HBoxContainer.new()
	box.add_theme_constant_override("separation", UiKit.SPACE_SM)
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	box.tooltip_text = I18n.t(tip_key)

	var glyph := TextureRect.new()
	glyph.texture = icon
	glyph.custom_minimum_size = Vector2(24.0, 24.0)
	glyph.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	glyph.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	glyph.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	glyph.mouse_filter = Control.MOUSE_FILTER_IGNORE
	glyph.modulate = UiKit.BARRA_ROTULO
	box.add_child(glyph)

	var text := VBoxContainer.new()
	text.add_theme_constant_override("separation", 0)
	text.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	text.add_child(_metric_caption(I18n.t(key)))
	var value := UiKit.label("0", BAR_VALUE_SIZE, UiKit.BARRA_TEXTO)
	value.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	value.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	text.add_child(value)
	box.add_child(text)

	row.add_child(box)
	return value


## Rótulo pequeno da barra superior: Special Elite, sem caixa alta.
func _metric_caption(text: String) -> Label:
	var node := UiKit.label(text, BAR_CAPTION_SIZE, UiKit.BARRA_ROTULO)
	node.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	return node


func _vertical_rule() -> ColorRect:
	var node := ColorRect.new()
	node.color = Color(UiKit.BARRA_FILETE, 0.35)
	node.custom_minimum_size = Vector2(1.0, 35.0)
	node.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	node.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return node


func _speed_block() -> Control:
	var box := HBoxContainer.new()
	box.add_theme_constant_override("separation", 2)
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	box.tooltip_text = I18n.t("hud.speed")

	for index in Economy.SPEED_COUNT:
		var button := Button.new()
		# Sem foco: senão o espaço (ui_accept) reativa o botão em vez de pausar.
		button.focus_mode = Control.FOCUS_NONE
		button.custom_minimum_size = Vector2(45.0, 37.0)
		button.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		button.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
		button.add_theme_font_size_override("font_size", BAR_CAPTION_SIZE)
		button.tooltip_text = I18n.t("hud.paused") if index == 0 else "%dx" % index
		button.pressed.connect(_on_speed_pressed.bind(index))
		box.add_child(button)
		_speed_buttons.append(button)

	return box


## Estilo dos botões de velocidade: borda fina barra_filete; ativo preenchido
## barra_filete com texto barra_fundo.
func _speed_button_style(button: Button, active: bool) -> void:
	if active:
		button.add_theme_stylebox_override("normal",
				UiKit.flat(UiKit.BARRA_FILETE, UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("hover",
				UiKit.flat(UiKit.BARRA_FILETE, UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("pressed",
				UiKit.flat(UiKit.BARRA_FILETE, UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("focus", UiKit.outline(UiKit.BARRA_FUNDO))
		button.add_theme_color_override("font_color", UiKit.BARRA_FUNDO)
		button.add_theme_color_override("font_hover_color", UiKit.BARRA_FUNDO)
		button.add_theme_color_override("font_pressed_color", UiKit.BARRA_FUNDO)
	else:
		button.add_theme_stylebox_override("normal",
				UiKit.flat(Color(0, 0, 0, 0), UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("hover",
				UiKit.flat(Color(UiKit.BARRA_FILETE, 0.16), UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("pressed",
				UiKit.flat(Color(UiKit.BARRA_FILETE, 0.30), UiKit.BARRA_FILETE, 4.0))
		button.add_theme_stylebox_override("focus", UiKit.outline(UiKit.BARRA_FILETE))
		button.add_theme_color_override("font_color", UiKit.BARRA_ROTULO)
		button.add_theme_color_override("font_hover_color", UiKit.BARRA_TEXTO)


## Botão da barra no mesmo estilo dos botões de velocidade (borda BARRA_FILETE).
func _bar_button(glyph: String, tooltip_text: String) -> Button:
	var button := Button.new()
	button.text = glyph
	button.focus_mode = Control.FOCUS_NONE
	button.custom_minimum_size = Vector2(43.0, 40.0)
	button.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	button.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	button.add_theme_font_size_override("font_size", BAR_CAPTION_SIZE)
	button.tooltip_text = tooltip_text
	_speed_button_style(button, false)
	return button


## Sino de notificações: ícone SVG branco tingido + badge numérico vermelho.
func _bell_button() -> Button:
	var button := _bar_button("", I18n.t("hud.alerts"))

	var glyph := TextureRect.new()
	glyph.texture = BELL_TEXTURE
	glyph.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	glyph.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	glyph.mouse_filter = Control.MOUSE_FILTER_IGNORE
	glyph.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	glyph.offset_left = 10.0
	glyph.offset_top = 9.0
	glyph.offset_right = -10.0
	glyph.offset_bottom = -9.0
	glyph.modulate = UiKit.BARRA_ROTULO
	button.add_child(glyph)

	_alerts_badge = PanelContainer.new()
	var badge_style := UiKit.flat(UiKit.CARIMBO_BARRA, UiKit.CARIMBO_BARRA, 0.0)
	badge_style.set_corner_radius_all(9)
	_alerts_badge.add_theme_stylebox_override("panel", badge_style)
	_alerts_badge.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	_alerts_badge.offset_left = -18.0
	_alerts_badge.offset_top = -6.0
	_alerts_badge.offset_right = 0.0
	_alerts_badge.offset_bottom = 12.0
	_alerts_badge.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_alerts_badge.visible = false
	button.add_child(_alerts_badge)

	_alerts_badge_label = UiKit.label("0", 12, Color.WHITE)
	_alerts_badge_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_alerts_badge_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	_alerts_badge_label.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_alerts_badge.add_child(_alerts_badge_label)

	return button


func _update_top_bar() -> void:
	if _date_label == null:
		return

	var date := Economy.game_date()
	_date_base = "%d %s %d" % [
		int(date["day"]), I18n.t("month.%d" % int(date["month"])), int(date["year"]),
	]
	_last_clock_hour = -1
	_update_clock()
	_day_label.text = I18n.t("hud.day", {"day": UiKit.number(float(_summary.get("day", 0)))})
	var paused := Economy.speed == 0
	if paused:
		_day_label.text = I18n.t("hud.paused")
	_day_label.add_theme_color_override("font_color",
			UiKit.WARNING if paused else UiKit.BARRA_ROTULO)
	# A4: totais do mundo vêm do resumo leve do dia (soma feita no núcleo, na
	# ordem das cidades), sem varrer as cidades na UI.
	var population := float(_summary.get("population", 0.0))
	var stock := float(_summary.get("stockpile", 0.0))
	var deficit := float(_summary.get("deficit", 0.0))
	var transit := float(_summary.get("in_transit", 0.0))

	_set_metric("population", UiKit.number(population / 1_000_000.0, 1) + " M")
	_set_metric("stock", UiKit.number(stock) + " t")
	_set_metric("deficit", UiKit.number(deficit) + " t",
			UiKit.CARIMBO_BARRA if deficit > 0.0 else UiKit.POSITIVO)
	_set_metric("transit", UiKit.number(transit) + " t", UiKit.BARRA_TEXTO)

	for index in _speed_buttons.size():
		_speed_buttons[index].text = _speed_label(index)
		_speed_button_style(_speed_buttons[index], index == Economy.speed)

	if _alerts_button != null:
		var alerts := _alerts()
		var count := alerts.size()
		if _alerts_badge != null:
			_alerts_badge.visible = count > 0
		if _alerts_badge_label != null:
			_alerts_badge_label.text = str(count)
		_alerts_button.tooltip_text = I18n.t("hud.alerts") if count == 0 \
				else I18n.t("alerts.count", {"count": count})


func _speed_label(index: int) -> String:
	return "II" if index == 0 else "%dx" % index


## Hora derivada da fração do dia da barra de progresso (0..1): HH:00.
func _update_clock() -> void:
	if _date_label == null or _date_base.is_empty():
		return
	var hour := int(floor(Economy.day_progress() * 24.0)) % 24
	if hour == _last_clock_hour:
		return
	_last_clock_hour = hour
	_date_label.text = "%s · %02d:00" % [_date_base, hour]


func _set_metric(key: String, text: String, color: Color = UiKit.TEXT) -> void:
	if not _metric_values.has(key):
		return
	var label: Label = _metric_values[key]
	label.text = text
	label.add_theme_color_override("font_color", color)


# --- Barra lateral de painéis (esquerda) -------------------------------------

## Barra vertical colada à topbar (T7 opção A): fundo BARRA_FUNDO, filete duplo
## de latão na borda direita e os painéis — selo redondo com o ícone,
## rótulo em caixa alta e o número do atalho à direita.
func _build_dock() -> void:
	_dock_holder = Control.new()
	_dock_holder.name = "PanelRail"
	_dock_holder.set_anchors_and_offsets_preset(Control.PRESET_LEFT_WIDE)
	_dock_holder.offset_left = 0.0
	_dock_holder.offset_right = RAIL_WIDTH
	_dock_holder.offset_top = TOP_BAR_HEIGHT
	_dock_holder.offset_bottom = 0.0
	_dock_holder.mouse_filter = Control.MOUSE_FILTER_STOP
	_root.add_child(_dock_holder)

	var background := Panel.new()
	background.name = "RailBackground"
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var style := StyleBoxFlat.new()
	style.bg_color = UiKit.BARRA_FUNDO
	style.set_border_width_all(0)
	style.set_corner_radius_all(0)
	background.add_theme_stylebox_override("panel", style)
	_dock_holder.add_child(background)

	# Filete duplo na borda direita: duas linhas de 1 px com 2 px de vão.
	for offset in [4.0, 1.0]:
		var line := ColorRect.new()
		line.color = UiKit.BARRA_FILETE
		line.mouse_filter = Control.MOUSE_FILTER_IGNORE
		line.set_anchors_and_offsets_preset(Control.PRESET_RIGHT_WIDE)
		line.offset_left = -offset
		line.offset_right = -offset + 1.0
		_dock_holder.add_child(line)

	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	margin.add_theme_constant_override("margin_left", int(RAIL_PAD))
	margin.add_theme_constant_override("margin_right", int(RAIL_PAD + 4))
	margin.add_theme_constant_override("margin_top", int(RAIL_PAD))
	margin.add_theme_constant_override("margin_bottom", int(RAIL_PAD))
	margin.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_dock_holder.add_child(margin)

	_rail_box = VBoxContainer.new()
	_rail_box.add_theme_constant_override("separation", 6)
	_rail_box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	margin.add_child(_rail_box)

	_render_dock()


func _render_dock() -> void:
	if _rail_box == null:
		return
	UiKit.clear(_rail_box)
	_dock_buttons.clear()

	for index in SCREEN_ORDER.size():
		var id := String(SCREEN_ORDER[index])
		var button := _rail_button(id, index + 1)
		button.pressed.connect(_toggle_screen.bind(id))
		_rail_box.add_child(button)
		_dock_buttons[id] = button

	_rail_box.add_child(UiKit.spacer())
	_refresh_dock_state()


## Botão de painel: selo redondo com o ícone + rótulo curto em caixa alta
## (Barlow Condensed) + número do atalho à direita.
func _rail_button(id: String, shortcut: int) -> Button:
	var button := Button.new()
	button.focus_mode = Control.FOCUS_ALL
	button.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	button.custom_minimum_size = Vector2(0.0, RAIL_BUTTON_HEIGHT)
	button.tooltip_text = "%d · %s" % [shortcut, I18n.t(SCREEN_LABELS[id])]

	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	row.offset_left = 7.0
	row.offset_right = -8.0
	row.add_theme_constant_override("separation", 7)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	button.add_child(row)

	var seal := RailSeal.new(SCREEN_ICONS[id])
	row.add_child(seal)

	var label := UiKit.label(I18n.t(SCREEN_LABELS[id]).to_upper(), UiKit.FS_SMALL,
			UiKit.BARRA_TEXTO)
	label.add_theme_font_override("font", UiKit.CAPTION_FONT)
	label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(label)

	var key := UiKit.label(str(shortcut), UiKit.FS_CAPTION + 1, UiKit.BARRA_ROTULO)
	key.add_theme_font_override("font", UiKit.PAPER_BODY_FONT)
	key.custom_minimum_size.x = 16.0
	key.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	key.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	key.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(key)

	button.set_meta("seal", seal)
	button.set_meta("label", label)
	button.set_meta("key", key)
	button.mouse_entered.connect(func() -> void: _paint_rail_hover(button, true))
	button.mouse_exited.connect(func() -> void: _paint_rail_hover(button, false))
	_rail_style(button, false)
	return button


## Ativo = latão sólido com texto/glifo na cor do BARRA_FUNDO (igual aos botões
## de velocidade); inativo = contorno de latão com hover que clareia o fundo.
func _rail_style(button: Button, active: bool) -> void:
	if active:
		button.add_theme_stylebox_override("normal",
				UiKit.flat(UiKit.BARRA_FILETE, UiKit.BARRA_FILETE, 0.0))
		button.add_theme_stylebox_override("hover",
				UiKit.flat(UiKit.BARRA_FILETE.lightened(0.08), UiKit.BARRA_FILETE,
				0.0))
		button.add_theme_stylebox_override("pressed",
				UiKit.flat(UiKit.BARRA_FILETE.darkened(0.08), UiKit.BARRA_FILETE,
				0.0))
		button.add_theme_stylebox_override("focus",
				UiKit.outline(UiKit.BARRA_FUNDO))
		button.add_theme_color_override("font_color", UiKit.BARRA_FUNDO)
		button.add_theme_color_override("font_hover_color", UiKit.BARRA_FUNDO)
		button.add_theme_color_override("font_pressed_color", UiKit.BARRA_FUNDO)
	else:
		button.add_theme_stylebox_override("normal",
				UiKit.flat(Color(0, 0, 0, 0), UiKit.BARRA_FILETE, 0.0))
		button.add_theme_stylebox_override("hover",
				UiKit.flat(Color(UiKit.BARRA_FILETE, 0.16), UiKit.BARRA_FILETE,
				0.0))
		button.add_theme_stylebox_override("pressed",
				UiKit.flat(Color(UiKit.BARRA_FILETE, 0.28), UiKit.BARRA_FILETE,
				0.0))
		button.add_theme_stylebox_override("focus",
				UiKit.outline(UiKit.BARRA_FILETE))
		button.add_theme_color_override("font_color", UiKit.BARRA_ROTULO)
		button.add_theme_color_override("font_hover_color", UiKit.BARRA_TEXTO)
		button.add_theme_color_override("font_pressed_color", UiKit.BARRA_TEXTO)
	_paint_rail_button(button)


func _paint_rail_button(button: Button, hover: bool = false) -> void:
	var active := _rail_is_active(button)
	var color := UiKit.BARRA_FUNDO if active \
			else (UiKit.BARRA_TEXTO if hover else UiKit.BARRA_ROTULO)
	if button.has_meta("seal"):
		(button.get_meta("seal") as RailSeal).set_state(active, hover)
	for meta in ["label", "key"]:
		if button.has_meta(meta):
			var label: Label = button.get_meta(meta)
			label.add_theme_color_override("font_color", color)


func _paint_rail_hover(button: Button, hover: bool) -> void:
	_paint_rail_button(button, hover)


func _rail_is_active(button: Button) -> bool:
	for id in _dock_buttons:
		if _dock_buttons[id] == button:
			return id == _root_screen()
	return false


func _root_screen() -> String:
	for entry in _stack:
		if String(entry["kind"]) == "screen":
			return String(entry["id"])
	return ""


func _refresh_dock_state() -> void:
	var root_screen := _root_screen()
	for id in _dock_buttons:
		_rail_style(_dock_buttons[id], id == root_screen)


# --- Camada das telas ---------------------------------------------------------

## As telas de papel (T1–T5) desenham a própria moldura sobre o mapa; a camada
## só as empilha e fica invisível quando não há tela aberta.
func _build_screen_layer() -> void:
	_window_layer = Control.new()
	_window_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	# As folhas de papel começam à direita da barra lateral: a navegação nunca
	# fica por baixo de uma tela.
	_window_layer.offset_left = RAIL_WIDTH + RAIL_PANEL_GAP
	_window_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_window_layer.visible = false
	_root.add_child(_window_layer)
	_instantiate_screens()


func _instantiate_screens() -> void:
	for id in SCREEN_ORDER:
		var screen: Node = _new_screen(id)
		screen.visible = false
		screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_window_layer.add_child(screen)
		_screens[id] = screen

	_screens["economy"].city_requested.connect(_on_city_requested)
	_screens["economy"].close_requested.connect(_close_screen)
	_screens["market"].city_requested.connect(_on_city_market)
	_screens["market"].close_requested.connect(_close_screen)
	_screens["trade"].city_requested.connect(_on_city_market)
	_screens["trade"].close_requested.connect(_close_screen)
	_screens["production"].city_requested.connect(_on_city_production)
	_screens["production"].close_requested.connect(_close_screen)
	_screens["population"].city_requested.connect(_on_city_population)
	_screens["population"].close_requested.connect(_close_screen)
	_screens["politics"].close_requested.connect(_close_screen)
	_screens["politics"].economy_requested.connect(_on_politics_economy)
	_screens["politics"].map_requested.connect(_on_politics_map)
	_screens["statistics"].close_requested.connect(_close_screen)
	_screens["logistics"].close_requested.connect(_close_screen)
	# Serviços abre a ficha da cidade na visão geral (onde mora o bloco curto de
	# serviços); a tela não tem aba própria na ficha.
	_screens["services"].city_requested.connect(_on_city_requested)
	_screens["services"].close_requested.connect(_close_screen)
	if _screens["statistics"].has_method("set_history_service"):
		_screens["statistics"].set_history_service(_history)


## Alertas é uma janela (T2 compacto), não uma tela de fundo: mora numa camada
## própria acima do minimapa e abaixo da ficha/menu, como os demais diálogos.
func _build_alerts_layer() -> void:
	_alerts_layer = Control.new()
	_alerts_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_alerts_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_alerts_layer.visible = false
	_root.add_child(_alerts_layer)

	var alerts_screen: Node = ALERTS_SCREEN.new()
	alerts_screen.visible = false
	alerts_screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_alerts_layer.add_child(alerts_screen)
	_screens["alerts"] = alerts_screen
	alerts_screen.alert_requested.connect(_on_city_navigate)
	alerts_screen.close_requested.connect(_close_screen)


## A ficha de cidade não é um modal: ela mora numa camada própria, ancorada à
## direita e por cima do mapa (template T3). A camada só capta o mouse na
## coluna do painel; o resto do mapa continua visível.
func _build_city_layer() -> void:
	_city_layer = Control.new()
	_city_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_city_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_city_layer.visible = false
	_root.add_child(_city_layer)

	_city_screen = CITY_PANEL.new()
	_city_screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_city_screen.visible = false
	_city_screen.set_history_service(_history)
	_city_screen.navigate_city.connect(_on_city_navigate)
	_city_screen.back_requested.connect(_go_back)
	_city_screen.close_requested.connect(_close_screen)
	_city_layer.add_child(_city_screen)


## Camada do tooltip de cidade: a mais alta do HUD (nada a cobre) e invisível
## para o mouse. A ficha só entra na tela quando o hover passa de
## `HOVER_DELAY_MS` e nenhuma sobreposição está aberta.
func _build_city_tooltip() -> void:
	_tooltip_layer = Control.new()
	_tooltip_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_tooltip_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_root.add_child(_tooltip_layer)

	_city_tooltip = CITY_TOOLTIP.new()
	_city_tooltip.name = "CityTooltip"
	_tooltip_layer.add_child(_city_tooltip)


## Hover de cidade vindo do mapa: registra o ponto, reinicia o relógio ao trocar
## de cidade e mostra a ficha depois do atraso. Chamado a cada frame enquanto o
## mouse está sobre uma cidade; trocar de modo (político ↔ recursos) reconstrói
## o conteúdo na hora.
func hover_city_tooltip(city_id: String, screen_point: Vector2,
		mode: String = "") -> void:
	if not data_screens_enabled or _city_tooltip == null or city_id.is_empty() \
			or is_overlay_open():
		clear_city_tooltip()
		return
	_tooltip_point = screen_point
	if _tooltip_kind != "city" or city_id != _tooltip_city:
		# Alvo novo: some com o conteúdo anterior e reinicia o relógio. Limpar o
		# alvo de fluxo aqui não pode esconder a ficha dele (só `_show_*` desenha).
		_tooltip_kind = "city"
		_tooltip_city = city_id
		_tooltip_flow = ""
		_tooltip_mode = mode
		_tooltip_since = Time.get_ticks_msec()
		_city_tooltip.hide_tooltip()
		return
	if not _city_tooltip.visible:
		if mode != _tooltip_mode:
			_tooltip_mode = mode
		if Time.get_ticks_msec() - _tooltip_since >= HOVER_DELAY_MS:
			_show_city_tooltip(city_id, mode)
	elif mode != _tooltip_mode:
		_tooltip_mode = mode
		_show_city_tooltip(city_id, mode)
	if _city_tooltip.visible:
		_city_tooltip.set_anchor_point(_tooltip_point)


## Mostra a ficha agora, sem esperar o atraso (capturas de UI e pré-visualização).
func preview_city_tooltip(city_id: String, screen_point: Vector2,
		mode: String = "") -> void:
	if _city_tooltip == null:
		return
	_tooltip_kind = "city"
	_tooltip_city = city_id
	_tooltip_flow = ""
	_tooltip_mode = mode
	_tooltip_since = Time.get_ticks_msec() - HOVER_DELAY_MS
	_tooltip_point = screen_point
	_show_city_tooltip(city_id, mode)
	if _city_tooltip.visible:
		_city_tooltip.set_anchor_point(screen_point)


## Sai do hover de cidade. No mapa o mapa chama isto todo frame em que não há
## cidade sob o mouse (modo rotas); se a ficha ativa é de fluxo, não mexe nela.
func clear_city_tooltip() -> void:
	_tooltip_city = ""
	if _city_tooltip == null or _tooltip_kind != "city":
		return
	_tooltip_kind = ""
	_city_tooltip.hide_tooltip()


## Hover de um fluxo comercial no modo rotas. O atraso é o mesmo da ficha de
## cidade para o mapa não piscar ao atravessar uma seta; o conteúdo é montado
## aqui, a partir do agregado que o mapa entrega (ids, modal, produto, t/dia).
func hover_flow_tooltip(flow: Dictionary, screen_point: Vector2) -> void:
	if _city_tooltip == null or flow.is_empty() or is_overlay_open():
		clear_flow_tooltip()
		return
	var key := "%s|%s|%s" % [String(flow.get("from_city", "")),
			String(flow.get("to_city", "")), String(flow.get("mode", ""))]
	_tooltip_point = screen_point
	if _tooltip_kind != "flow" or key != _tooltip_flow:
		_tooltip_kind = "flow"
		_tooltip_flow = key
		_tooltip_city = ""
		_tooltip_since = Time.get_ticks_msec()
		_city_tooltip.hide_tooltip()
		return
	if not _city_tooltip.visible \
			and Time.get_ticks_msec() - _tooltip_since >= HOVER_DELAY_MS:
		_show_flow_tooltip(flow)
	if _city_tooltip.visible:
		_city_tooltip.set_anchor_point(_tooltip_point)


## Sai do hover de fluxo. Chamado todo frame fora de uma seta; se a ficha ativa
## é de cidade, não mexe nela.
func clear_flow_tooltip() -> void:
	_tooltip_flow = ""
	if _city_tooltip == null or _tooltip_kind != "flow":
		return
	_tooltip_kind = ""
	_city_tooltip.hide_tooltip()


## Esconde a ficha ativa (qualquer tipo): tela aberta, troca de modo ou perda do
## mouse. Nunca deixa estado pendente de um tipo só.
func clear_tooltip() -> void:
	_tooltip_kind = ""
	_tooltip_city = ""
	_tooltip_flow = ""
	if _city_tooltip != null:
		_city_tooltip.hide_tooltip()


func city_tooltip_visible() -> bool:
	return _city_tooltip != null and _city_tooltip.visible


## Monta a ficha do fluxo: origem → destino, modal, produto principal e volume
## em t/dia. Ids vêm do agregado do mapa; nomes/bandeiras são resolvidos aqui.
func _show_flow_tooltip(flow: Dictionary) -> void:
	if _city_tooltip == null:
		return
	var from_id := String(flow.get("from_city", ""))
	var to_id := String(flow.get("to_city", ""))
	var from_nation := String(flow.get("from_nation", ""))
	var sea := String(flow.get("mode", "land")) == "sea"
	var mode_key := "map.routes.sea" if sea else "map.routes.land"
	var good := String(flow.get("good", ""))
	var rows: Array = [
		{
			"label": I18n.t("map.routes.product"),
			"value": I18n.t("product." + good) if not good.is_empty() else "",
		},
		{
			"label": I18n.t("map.routes.volume"),
			"value": UiKit.number(float(flow.get("tons_per_day", 0.0)), 1) \
					+ " " + I18n.t("map.routes.unit"),
			"color": UiKit.TINTA,
		},
	]
	_city_tooltip.show_content(
			"%s → %s" % [I18n.city_name(from_id, from_id),
					I18n.city_name(to_id, to_id)],
			UiKit.nation_flag(from_nation),
			I18n.t(mode_key), rows)


func _show_city_tooltip(city_id: String, mode: String) -> void:
	var city := _find_city(city_id)
	if city.is_empty() or _city_tooltip == null:
		clear_city_tooltip()
		return
	var content := _city_tooltip_content(city, mode)
	_city_tooltip.show_content(String(content["title"]), content["flag"],
			String(content["subtitle"]), content["rows"])


## Ficha da cidade em texto já formatado. Nenhum número é inventado: campo
## ausente vira "—" e o porto só aparece quando o cenário declara um.
func _city_tooltip_content(city: Dictionary, mode: String) -> Dictionary:
	var id := String(city.get("id", ""))
	var nation := String(city.get("nation", ""))
	var population := float(city.get("population", 0.0))
	var need := float(city.get("need", 0.0))
	var consumed := float(city.get("consumed", 0.0))
	var deficit := float(city.get("deficit", 0.0))

	var rows: Array = []
	rows.append({
		"label": I18n.t("tooltip.city.population"),
		"value": _compact_population(population),
	})

	var coverage := -1.0
	if need > 0.0:
		coverage = clampf(consumed / need, 0.0, 1.0)
	rows.append({
		"label": I18n.t("tooltip.city.food"),
		"value": I18n.t("common.na") if coverage < 0.0 \
				else "%d%%" % int(round(coverage * 100.0)),
		"color": _paper_coverage_color(coverage),
	})

	rows.append({
		"label": I18n.t("tooltip.city.deficit"),
		"value": UiKit.number(deficit) + " t",
		"color": UiKit.CARIMBO if deficit > 0.0 else UiKit.TINTA,
	})

	var total := 0
	var main_resource := ""
	var main_remaining := -1.0
	# O status diário publica só o bloco leve: as jazidas vêm sob demanda em
	# get_city_status(id). Cidade montada à mão (teste/fallback) traz "deposits"
	# e continua sendo lida daqui.
	var deposits: Dictionary = {}
	if city.has("deposits"):
		deposits = city["deposits"]
	elif not id.is_empty() and Economy.sim != null \
			and Economy.sim.has_method("get_city_status"):
		var heavy: Dictionary = Economy.sim.get_city_status(id)
		deposits = heavy.get("deposits", {})
	for resource in deposits:
		var entry: Dictionary = deposits[resource]
		total += 1
		var remaining := float(entry.get("remaining_kt", 0.0))
		if remaining > main_remaining:
			main_remaining = remaining
			main_resource = String(resource)
	var deposits_text := UiKit.number(total)
	if mode == "resources" and not main_resource.is_empty():
		deposits_text += " · " + I18n.t("resource." + main_resource)
	rows.append({
		"label": I18n.t("tooltip.city.deposits"),
		"value": deposits_text,
	})

	var ports := WorldFacts.ports_for_city(id)
	if not ports.is_empty():
		var port_text := String(ports[0])
		if ports.size() > 1:
			port_text += " +%d" % (ports.size() - 1)
		rows.append({
			"label": I18n.t("tooltip.city.port"),
			"value": port_text,
		})

	var subtitle := I18n.nation_name(nation)
	if not bool(city.get("capital", false)) \
			and float(city.get("industrialization", 0.0)) >= INDUSTRY_ICON_THRESHOLD:
		subtitle += " · " + I18n.t("map.icon.industry")
	return {
		"title": I18n.city_name(id, String(city.get("name", ""))),
		"flag": UiKit.nation_flag(nation),
		"subtitle": subtitle,
		"rows": rows,
	}


## Cobertura de comida em % sobre papel: abaixo de 70% é carimbo, entre 70% e
## 85% é alerta, acima disso fica tinta. Sem demanda registrada, tinta neutra.
func _paper_coverage_color(ratio: float) -> Color:
	if ratio < 0.0:
		return UiKit.TINTA
	if ratio < 0.70:
		return UiKit.CARIMBO
	if ratio < 0.85:
		return UiKit.ALERTA
	return UiKit.TINTA


func _compact_population(value: float) -> String:
	if value >= 1_000_000_000.0:
		return UiKit.number(value / 1_000_000_000.0, 1) + " " \
				+ I18n.t("common.billion")
	if value >= 1_000_000.0:
		return UiKit.number(value / 1_000_000.0, 1) + " M"
	if value >= 1_000.0:
		return UiKit.number(value / 1_000.0, 1) + " k"
	return UiKit.number(value)


func _new_screen(id: String) -> Node:
	match id:
		"economy":
			return ECONOMY_SCREEN.new()
		"market":
			return MARKET_SCREEN.new()
		"logistics":
			return LOGISTICS_SCREEN.new()
		"trade":
			return TRADE_SCREEN.new()
		"production":
			return PRODUCTION_SCREEN.new()
		"population":
			return POPULATION_SCREEN.new()
		"statistics":
			return STATISTICS_SCREEN.new()
		"services":
			return SERVICES_SCREEN.new()
		"alerts":
			return ALERTS_SCREEN.new()
		_:
			return POLITICS_SCREEN.new()


func _toggle_screen(id: String) -> void:
	if _active == id and _window_layer.visible and _stack.size() <= 1:
		_close_screen()
		return
	_open_screen(id)


## Pilha de contexto: raiz = painel; cidades e cadeias são empilhadas por cima.
func _open_screen(id: String) -> void:
	if not data_screens_enabled:
		return
	_stack.clear()
	_stack.append({"kind": "screen", "id": id})
	_show_top()


func _open_city(city_id: String, tab: String) -> void:
	if not data_screens_enabled:
		return
	if not _stack.is_empty() and String(_stack.back()["kind"]) == "city" \
			and String(_stack.back()["id"]) == city_id:
		_stack.back()["tab"] = tab
		_show_top()
		return
	_stack.append({"kind": "city", "id": city_id, "tab": tab})
	_show_top()


func _show_top() -> void:
	if not data_screens_enabled:
		return
	if _stack.is_empty():
		_close_screen()
		return

	var was_open := is_window_open()
	var entry: Dictionary = _stack.back()
	var kind := String(entry["kind"])
	var id := String(entry["id"])
	_active = id if kind == "screen" else "city"

	_city_screen.visible = false
	for screen_id in _screens:
		_screens[screen_id].visible = false

	if kind == "screen":
		_screens[id].visible = true
		_screens[id].refresh(_ui_snapshot())
	else:
		var city := _find_city(id)
		_city_screen.visible = true
		_city_screen.open_city(id, _city_summary())
		if not entry.has("tab") or String(entry["tab"]).is_empty():
			entry["tab"] = _city_screen.current_tab()
		_city_screen.set_tab(String(entry["tab"]))
		# Trilha honesta: nação › cidade. O "voltar" só aparece com pilha.
		_city_screen.set_crumb(_city_crumb(city), _stack.size() > 1)
		city_focused.emit(id)

	_window_layer.visible = kind == "screen"
	_city_layer.visible = kind == "city"
	# A janela de alertas vive na camada própria, acima do minimapa. A camada
	# das telas continua marcada como aberta para manter o contrato de
	# `is_window_open()` (usado pelo mapa e pelos testes de UI).
	if _alerts_layer != null:
		_alerts_layer.visible = kind == "screen" and id == "alerts"
	# A barra lateral de painéis permanece visível SOBRE as telas: continua sendo
	# a navegação entre painéis. Minimapa e lista de cidades recolhem.
	_sync_map_overlays()
	_refresh_dock_state()
	var focus_root: Control = _city_screen if kind == "city" else _screens[id]
	UiKit.focus_first(focus_root)
	UiSfx.play(UiSfx.Sound.OPEN if was_open else UiSfx.Sound.MAXIMIZE)


## Trilha da ficha: nação da cidade › nome localizado; quando a ficha foi
## aberta de uma tela (tabela do registro, alertas), inclui a tela de origem.
## Sem nação conhecida, só o nome — nada de inventar hierarquia administrativa.
func _city_crumb(city: Dictionary) -> String:
	if city.is_empty():
		return ""
	var name := I18n.city_name(String(city["id"]), String(city["name"]))
	var nation := I18n.nation_name(String(city.get("nation", "")))
	var trail := name
	if not nation.is_empty() and not nation.begins_with("nation."):
		trail = "%s › %s" % [nation, name]
	if _stack.size() > 1:
		var origin: Dictionary = _stack[_stack.size() - 2]
		if String(origin.get("kind", "")) == "screen":
			trail = "%s › %s" % [
					I18n.t(SCREEN_LABELS[String(origin["id"])]), trail]
	return trail


## Volta um nível; se já está na raiz, fecha a janela.
func _go_back() -> void:
	if _stack.size() <= 1:
		_close_screen()
		return
	UiSfx.play(UiSfx.Sound.BACK)
	_stack.pop_back()
	_show_top()


func back() -> void:
	_go_back()


func current_context() -> Array:
	return _stack.duplicate(true)


func _alerts() -> Array:
	# A4: os alertas leem as colunas por cidade (id/need/stockpile/deficit/
	# production), sem varrer linhas de Dictionary.
	return ALERTS_MODEL.derive(Economy.city_columns())


func _close_screen() -> void:
	var was_visible := is_window_open()
	if was_visible:
		UiSfx.play(UiSfx.Sound.MINIMIZE)
	_active = ""
	_stack.clear()
	if _window_layer != null:
		_window_layer.visible = false
	if _city_layer != null:
		_city_layer.visible = false
	if _alerts_layer != null:
		_alerts_layer.visible = false
	if _city_screen != null:
		_city_screen.visible = false
	_refresh_dock_state()
	_sync_map_overlays()
	if was_visible:
		window_closed.emit()


# --- Detalhe da cidade --------------------------------------------------------

func _on_city_requested(city_id: String) -> void:
	_on_city_navigate(city_id, "overview")


func _on_city_navigate(city_id: String, tab: String) -> void:
	# Se a janela já está aberta em outra tela/cidade, empilha o novo contexto.
	_open_city(city_id, tab)


func _on_city_production(city_id: String) -> void:
	_on_city_navigate(city_id, "production")


func _on_city_market(city_id: String) -> void:
	_on_city_navigate(city_id, "market")


func _on_city_population(city_id: String) -> void:
	_on_city_navigate(city_id, "population")


## "Abrir economia" no dossiê T1 troca a tela raiz pela Economia (T2).
func _on_politics_economy() -> void:
	_open_screen("economy")


## "Ver no mapa" fecha o dossiê e centra a câmera na primeira cidade da nação.
func _on_politics_map(tag: String) -> void:
	_close_screen()
	var columns := Economy.city_columns()
	var ids: PackedStringArray = columns.get("id", PackedStringArray())
	var nations: PackedStringArray = columns.get("nation", PackedStringArray())
	for index in ids.size():
		if nations[index] == tag:
			city_focused.emit(ids[index])
			return


func _find_city(city_id: String) -> Dictionary:
	# A4: ficha leve de UMA cidade, direto do estado (sem montar o mundo).
	if Economy.sim == null or city_id.is_empty():
		return {}
	return Economy.sim.get_city_info(city_id)


# --- Menu (Esc) ---------------------------------------------------------------

func _build_menu() -> void:
	_menu_layer = Control.new()
	_menu_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_menu_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_menu_layer.visible = false
	_root.add_child(_menu_layer)

	_render_menu_card()


## Conteúdo do menu: ficha T6 (Papelaria) do gerador de telas. A camada
## `_menu_layer` é reaproveitada; o conteúdo é recriado na troca de idioma.
func _render_menu_card() -> void:
	UiKit.clear(_menu_layer)
	_menu_screen = UiTemplateBuilder.menu({
		"title": _app_name(),
		"last_save": "—",
		"version": _build_version(),
	})
	_menu_screen.close_requested.connect(_close_menu)
	_menu_screen.choice_selected.connect(_on_menu_choice)
	_menu_layer.add_child(_menu_screen)


## Nome do projeto (a ficha não inventa marca própria).
func _app_name() -> String:
	return String(ProjectSettings.get_setting("application/config/name",
			"Open Grand Strategy"))


## Versão declarada no projeto; sem ela, o estado honesto "pré-alpha".
func _build_version() -> String:
	var version := String(ProjectSettings.get_setting(
			"application/config/version", ""))
	return version if not version.is_empty() else I18n.t("tpl.menu.version")


## Ações da ficha de pausa. Salvar/Carregar não existem: os botões nascem
## desabilitados na spec com tooltip "em breve".
func _on_menu_choice(id: String) -> void:
	match id:
		"resume":
			_close_menu()
		"settings":
			_open_settings()
		"shortcuts":
			_open_settings("shortcuts")
		"credits":
			_open_settings("credits")
		"quit":
			get_tree().quit()



func _open_menu() -> void:
	# Recria a ficha: dia e idioma podem ter mudado desde a última abertura.
	_render_menu_card()
	_menu_layer.visible = true
	_sync_map_overlays()
	UiKit.focus_first(_menu_layer)
	UiSfx.play(UiSfx.Sound.OPEN)


func _close_menu() -> void:
	if _menu_layer.visible:
		UiSfx.play(UiSfx.Sound.CLOSE)
	_menu_layer.visible = false
	_sync_map_overlays()


func _is_fullscreen() -> bool:
	return DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_FULLSCREEN


func _toggle_fullscreen() -> void:
	if _is_fullscreen():
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
	else:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)
		# Garante que a janela fique em primeiro plano e com foco, para a
		# barra de tarefas do Windows não ficar por cima.
		DisplayServer.window_move_to_foreground()
		get_window().grab_focus()
	UiSfx.play(UiSfx.Sound.TOGGLE)
	if _settings_layer != null and _settings_layer.visible:
		_render_settings_texts()


# --- Configurações (painel de papel sobre o menu) ------------------------------

func _build_settings() -> void:
	_settings_layer = Control.new()
	_settings_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_settings_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_settings_layer.visible = false
	_root.add_child(_settings_layer)
	_render_settings_card()


## Sub-ficha do menu (T6): configurações, atalhos e créditos no mesmo estilo
## da ficha de pausa. `view` vazio mantém a sub-ficha atual.
func _render_settings_card(view: String = "") -> void:
	if not view.is_empty():
		_settings_view = view
	if _settings_view.is_empty():
		return
	UiKit.clear(_settings_layer)
	var screen := UiTemplateBuilder.build(_sheet_spec(_settings_view))
	screen.close_requested.connect(_close_settings)
	screen.choice_selected.connect(_on_sheet_choice)
	_settings_layer.add_child(screen)


## Specs das sub-fichas: só descrevem estado; nenhuma regra de jogo aqui.
func _sheet_spec(view: String) -> Dictionary:
	var blocks: Array = []
	match view:
		"settings":
			blocks = [
				{"type": "label", "text": "@hud.menu.settings", "font": "display",
						"size": 28, "align": "center"},
				{"type": "rule", "double": true},
			]
			for code in I18n.SUPPORTED_LOCALES:
				var active := code == I18n.locale
				blocks.append({
					"type": "menu_button",
					"id": "lang:" + code,
					"text": "@lang." + code,
					"hint": "@tpl.menu.active" if active else "",
					"variant": "primary" if active else "paper",
				})
			blocks.append({"type": "spacer", "grow": true})
			blocks.append({
				"type": "menu_button",
				"id": "fullscreen",
				"text": "@tpl.menu.fullscreen",
				"hint": "@tpl.menu.fullscreen.on" if _is_fullscreen() \
						else "@tpl.menu.fullscreen.off",
			})
			blocks.append({"type": "menu_button", "id": "back",
					"text": "@tpl.menu.back", "hint": "ESC"})
		"shortcuts":
			blocks = [
				{"type": "label", "text": "@tpl.menu.shortcuts", "font": "display",
						"size": 28, "align": "center"},
				{"type": "rule", "double": true},
			]
			for pair in [
					["esc", "tpl.menu.shortcut.esc"],
					["panels", "tpl.menu.shortcut.panels"],
					["fullscreen", "tpl.menu.shortcut.fullscreen"],
					["focus", "tpl.menu.shortcut.focus"]]:
				blocks.append({
					"type": "kv_row",
					"key": "@" + String(pair[1]),
					"value": "@tpl.menu.key." + String(pair[0]),
					"size": 15,
					"value_width": 52,
					"tone": "suave",
				})
			blocks.append({"type": "spacer", "grow": true})
			blocks.append({"type": "menu_button", "id": "back",
					"text": "@tpl.menu.back", "hint": "ESC"})
		"credits":
			blocks = [
				{"type": "label", "text": "@hud.menu.credits", "font": "display",
						"size": 28, "align": "center"},
				{"type": "rule", "double": true},
				{"type": "note_card", "title": "@hud.subtitle",
						"body": "@hud.credits.body", "width": 400,
						"fill": "claro", "border": "solid"},
				{"type": "spacer", "grow": true},
				{"type": "label", "text": "$version", "font": "typed", "size": 12,
						"tone": "suave", "align": "center"},
				{"type": "menu_button", "id": "back", "text": "@tpl.menu.back",
						"hint": "ESC"},
			]
	return {
		"id": "menu_sheet",
		"shell": {
			"kind": "dossier_menu",
			"width": 480,
			"height": 620,
			"pauses_game": true,
		},
		"data": {"version": _build_version()},
		"blocks": blocks,
	}


## Reconstrói a sub-ficha preservando se está aberta.
func _render_settings_texts() -> void:
	if _settings_view.is_empty():
		return
	var was_visible := _settings_layer.visible
	_render_settings_card()
	_settings_layer.visible = was_visible
	if was_visible:
		UiKit.focus_first(_settings_layer)


## Nome localizado de um idioma na língua ativa.
func _language_name(code: String) -> String:
	return I18n.t("lang." + code)


func _on_settings_language(code: String) -> void:
	I18n.save_locale(code)
	I18n.set_locale(code)


func _open_settings(view: String = "settings") -> void:
	_render_settings_card(view)
	_settings_layer.visible = true
	_menu_layer.visible = false
	_sync_map_overlays()
	UiKit.focus_first(_settings_layer)
	UiSfx.play(UiSfx.Sound.OPEN)


func _close_settings() -> void:
	if _settings_layer != null and _settings_layer.visible:
		UiSfx.play(UiSfx.Sound.CLOSE)
	_settings_layer.visible = false
	_menu_layer.visible = true
	_sync_map_overlays()
	UiKit.focus_first(_menu_layer)


## Ações da sub-ficha: idioma, tela cheia e voltar.
func _on_sheet_choice(id: String) -> void:
	if id == "back":
		_close_settings()
	elif id == "fullscreen":
		_toggle_fullscreen()
	elif id.begins_with("lang:"):
		_on_settings_language(id.trim_prefix("lang:"))


# --- Eventos ------------------------------------------------------------------

## Guarda os pedidos de cada dia para a janela de Comércio não ficar vazia.
## A4: os pedidos vêm da consulta sob demanda do núcleo (o resumo do dia não
## carrega mais o Array inteiro).
func _log_orders(summary: Dictionary) -> void:
	var day := int(summary.get("day", 0))
	if day > _last_logged_day:
		var orders: Array = []
		if Economy.sim != null:
			orders = Economy.sim.get_trade_orders()
		for order in orders:
			var entry: Dictionary = order.duplicate()
			entry["day"] = day
			_order_log.push_front(entry)
		_last_logged_day = day
		while _order_log.size() > MAX_ORDER_LOG:
			_order_log.pop_back()


## Amostra o dia no histórico de 12 meses, direto das colunas por cidade (A4).
## O balde mensal vem do calendário do jogo; roda uma vez por dia, sem varrer
## entidades por frame.
func _sample_history(summary: Dictionary) -> void:
	if _history == null:
		return
	var date: Dictionary = Economy.game_date()
	var month_key := "%04d-%02d" % [int(date.get("year", 0)),
			int(date.get("month", 1))]
	_history.sample(int(summary.get("day", 0)), Economy.city_columns(), month_key)


## Retrato das telas de dados, montado sob demanda (A4) e anotado com o log de
## pedidos de 7 dias que a própria HUD mantém. Uma vez por dia, só com tela aberta.
func _ui_snapshot() -> Dictionary:
	var snapshot := Economy.ui_snapshot()
	if snapshot.is_empty():
		return {}
	if not _order_log.is_empty():
		snapshot["trade_log"] = _order_log
	return snapshot


## Retrato da ficha de cidade: resumo leve + o log de pedidos de 7 dias da HUD
## (a ficha lê a própria cidade e os pedidos por consulta — A4).
func _city_summary() -> Dictionary:
	var summary := _summary.duplicate()
	if not _order_log.is_empty():
		summary["trade_log"] = _order_log
	return summary


## Serviço de histórico (T3/T5 e testes).
func history_service() -> RefCounted:
	return _history


func _on_status(summary: Dictionary) -> void:
	_summary = summary
	# Com as telas de dados desligadas nada consome histórico nem log de pedidos:
	# o HUD não mantém dado para UI que não existe.
	if data_screens_enabled:
		_sample_history(summary)
		_log_orders(summary)
	_update_top_bar()
	_refresh_city_list()

	# A4: o retrato pesado das telas só é montado quando alguma está ABERTA.
	# Tela oculta não paga — o caminho diário do HUD é só colunas + resumo.
	var window_open := _window_layer_visible() and not _stack.is_empty()
	if window_open:
		var entry: Dictionary = _stack.back()
		if String(entry["kind"]) == "screen":
			_screens[String(entry["id"])].refresh(_ui_snapshot())
	elif _city_layer_visible():
		# A ficha consulta a própria cidade e os pedidos sob demanda (A4);
		# o resumo leve + o log de 7 dias da HUD bastam para o dia.
		_city_screen.refresh(_city_summary())


func _on_locale_changed(_locale: String) -> void:
	UiKit.set_locale(I18n.locale)
	clear_tooltip()
	_render_top_bar()
	_render_dock()
	_configure_minimap()
	_refresh_mode_bar()
	_refresh_legend()
	_refresh_city_list()
	_render_menu_texts()
	_render_settings_texts()
	# Barra, doca e minimapa foram reconstruídos: reaplica o cursor de mão.
	UiKit.pointer_cursor(_root)

	if is_window_open() and not _stack.is_empty():
		_show_top()


## Reconstrói apenas os textos do menu, reaproveitando a mesma camada.
func _render_menu_texts() -> void:
	var was_visible := _menu_layer.visible
	_menu_layer.visible = false
	UiKit.clear(_menu_layer)
	_render_menu_card()
	_menu_layer.visible = was_visible


func _on_speed_pressed(index: int) -> void:
	Economy.set_speed(index)
	_update_top_bar()


# --- Etiqueta de inventário: componentes de desenho ---------------------------

## Etiqueta de papel manila com cantos chanfrados à esquerda e furo redondo na
## borda esquerda. VBoxContainer que desenha o fundo atrás dos filhos.
class LegendLabel extends VBoxContainer:
	const CHAMFER := 14.0
	const HOLE_X := 6.0
	const HOLE_R := 5.0

	func _notification(what: int) -> void:
		if what == NOTIFICATION_RESIZED:
			queue_redraw()

	func _draw() -> void:
		var s := size
		if s.x <= 8.0 or s.y <= 8.0:
			return
		var pts := _polygon(s)

		# Sombra suave projetada para baixo.
		var shadow := PackedVector2Array()
		for p in pts:
			shadow.append(p + Vector2(0.0, 5.0))
		draw_colored_polygon(shadow, Color(0.0, 0.0, 0.0, 0.30))

		# Papel manila base + grão quente (textura de papel com vinheta).
		draw_colored_polygon(pts, UiKit.MANILA)
		var uvs := PackedVector2Array()
		for p in pts:
			uvs.append(Vector2(p.x / s.x, p.y / s.y))
		draw_polygon(pts, PackedColorArray([Color(0.45, 0.35, 0.18, 0.30)]),
				uvs, UiKit.PAPER_TEXTURE)

		# Furo redondo na borda esquerda, com anel de manila escuro.
		var center := Vector2(HOLE_X, s.y * 0.5)
		draw_circle(center, HOLE_R, UiKit.HOLE)
		draw_arc(center, HOLE_R, 0.0, TAU, 48, UiKit.MANILA_DARK, 2.0, true)

	func _polygon(s: Vector2) -> PackedVector2Array:
		return PackedVector2Array([
			Vector2(CHAMFER, 0.0),
			Vector2(s.x, 0.0),
			Vector2(s.x, s.y),
			Vector2(CHAMFER, s.y),
			Vector2(0.0, s.y - CHAMFER),
			Vector2(0.0, CHAMFER),
		])


## Líder pontilhado que liga o nome ao valor na linha de dados.
class DottedLeader extends Control:
	func _init() -> void:
		size_flags_horizontal = Control.SIZE_EXPAND_FILL
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE
		custom_minimum_size.y = 12.0

	func _draw() -> void:
		var y := size.y * 0.5
		draw_dashed_line(Vector2(0.0, y), Vector2(size.x, y),
				Color(UiKit.TINTA, 0.45), 1.4, 1.2)


## Símbolo do recurso nas fichas (cidade/trigo/depósito): ícone de produto
## dentro de um quadrado arredondado de 20 px preenchido com a cor do recurso a
## ~35% de opacidade e borda de 1 px TINTA a 50%. O quadrado aqui é o SWATCH de
## cor do recurso no mapa (não o selo do setor): por isso ele fica também nos
## ícones ilustrados. O PNG colorido entra em cores naturais e ocupa o quadro
## inteiro (a arte já tem margem própria); o SVG branco do Icon Forge continua
## com 16 px tingidos de TINTA. Sem ícone para a chave (fallback), desenha só o
## quadrado na cor cheia do recurso.
class LegendResourceIcon extends Control:
	const SIZE := 20.0
	const ICON_SIZE := 16.0
	var _color: Color
	var _tex: Texture2D
	var _style: StyleBoxFlat

	func _init(color: Color, tex: Texture2D) -> void:
		_color = color
		_tex = tex
		_style = StyleBoxFlat.new()
		_style.bg_color = Color(color, 0.35)
		_style.border_color = Color(UiKit.TINTA, 0.5)
		_style.set_border_width_all(1)
		_style.set_corner_radius_all(3)
		custom_minimum_size = Vector2(SIZE, SIZE)
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		draw_style_box(_style, Rect2(Vector2.ZERO, size))
		if _tex != null:
			var colored := ProductIcons.is_colored_texture(_tex)
			var glyph := size.x if colored else ICON_SIZE
			var at := (size - Vector2(glyph, glyph)) * 0.5
			draw_texture_rect(_tex, Rect2(at,
					Vector2(glyph, glyph)), false,
					Color.WHITE if colored else UiKit.TINTA)
		else:
			var inset := 4.0
			draw_rect(Rect2(Vector2(inset, inset), size - Vector2(inset, inset) * 2.0),
					_color, true)


## Barra da situação do depósito: 5 segmentos lado a lado (gap 2 px, altura
## ~9 px) com borda de 1 px TINTA a 35% e vazios TINTA a 10%. Pinta os `level`
## primeiros segmentos na cor da escala (residual→intacta), igual à barra de
## estágio (sem rótulo próprio).
class SituationBar extends Control:
	const COLORS := [
		UiKit.SITUATION_1, UiKit.SITUATION_2, UiKit.SITUATION_3,
		UiKit.SITUATION_4, UiKit.SITUATION_5,
	]

	var _level := 0

	static func color_for(level: int) -> Color:
		if level < 1 or level > COLORS.size():
			return UiKit.TINTA_SUAVE
		return COLORS[level - 1]

	func _init(level: int) -> void:
		_level = clampi(level, 0, COLORS.size())
		custom_minimum_size = Vector2(0.0, 9.0)
		size_flags_horizontal = Control.SIZE_EXPAND_FILL
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var count := COLORS.size()
		var gap := 2.0
		var seg_w := (size.x - gap * float(count - 1)) / float(count)
		for i in count:
			var rect := Rect2(Vector2(float(i) * (seg_w + gap), 0.0),
					Vector2(seg_w, size.y))
			var style := StyleBoxFlat.new()
			style.set_corner_radius_all(2)
			style.set_border_width_all(1)
			style.border_color = Color(UiKit.TINTA, 0.35)
			style.bg_color = Color(UiKit.TINTA, 0.10)
			if i < _level:
				style.bg_color = COLORS[_level - 1]
			draw_style_box(style, rect)


## Selo redondo do botão da barra lateral (T7 opção A): círculo de 28 px, anel
## de 1 px e o glifo do painel dentro. Inativo: papel com glifo de tinta e anel
## de latão. Ativo (botão preenchido de latão): fundo de tinta, glifo latão e
## anel de papel — o selo lê como botão de cera sobre a faixa clara.
class RailSeal extends Control:
	const SIZE := 28.0
	const RING := 1.0
	const GLYPH := 15.0

	var _texture: Texture2D
	var _active := false
	var _hover := false

	func _init(texture: Texture2D) -> void:
		_texture = texture
		custom_minimum_size = Vector2(SIZE, SIZE)
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func set_state(active: bool, hover: bool) -> void:
		if active == _active and hover == _hover:
			return
		_active = active
		_hover = hover
		queue_redraw()

	func _draw() -> void:
		var center := size * 0.5
		var radius := minf(size.x, size.y) * 0.5 - RING * 0.5
		var fill := UiKit.BARRA_FUNDO if _active else UiKit.BARRA_TEXTO
		var ring := UiKit.BARRA_TEXTO if _active else UiKit.BARRA_FILETE
		var glyph := UiKit.BARRA_FILETE if _active else UiKit.BARRA_FUNDO
		if _hover and not _active:
			fill = UiKit.PAPEL_CLARO
		draw_circle(center, radius, fill, true, -1.0, true)
		draw_arc(center, radius, 0.0, TAU, 32, ring, RING, true)
		var side := Vector2(GLYPH, GLYPH)
		draw_texture_rect(_texture, Rect2(center - side * 0.5, side), false, glyph)


## Amostra de cor/espessura da rota de comércio: traço horizontal na cor do
## modal (latão/aço) com uma ponta de seta, do mesmo jeito que o mapa desenha o
## terrestre. Com `dotted` (marítimo, M4) é só o pesponto: traços curtos com
## vão e nenhuma cabeça.
class LegendFlowSample extends Control:
	var _color: Color
	var _thickness: float
	var _dotted: bool

	func _init(color: Color, thickness: float, dotted: bool = false) -> void:
		_color = color
		_thickness = maxf(thickness, 1.0)
		_dotted = dotted
		custom_minimum_size = Vector2(52.0, maxf(12.0, _thickness + 4.0))
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var y := size.y * 0.5
		var tip_x := size.x - 2.0
		if _dotted:
			var x := 0.0
			while x < tip_x:
				draw_line(Vector2(x, y), Vector2(minf(x + 3.0, tip_x), y),
						_color, _thickness, true)
				x += 8.0
			return
		draw_line(Vector2(0.0, y), Vector2(tip_x - 1.0, y), _color, _thickness,
				true)
		var head := PackedVector2Array([
			Vector2(tip_x, y),
			Vector2(tip_x - 5.0, y - 3.5),
			Vector2(tip_x - 5.0, y + 3.5),
		])
		draw_colored_polygon(head, _color)


## Amostra de CLASSE do mapa de energia: disco na cor da classe com aro de
## tinta e um miolo claro (o mesmo desenho do disco aceso sob o power_* no mapa).
## O diâmetro é proporcional ao piso de tela da classe, reduzido para caber na
## caixa da legenda (22 px -> 14, 36 px -> ~23): lê-se a diferença de tamanho e
## a cor sem abrir a ficha.
class EnergyClassSample extends Control:
	const BOX := 24.0
	var _color: Color
	var _diameter: float

	func _init(color: Color, min_px: float) -> void:
		_color = color
		_diameter = clampf(min_px * 0.64, 12.0, BOX - 1.0)
		custom_minimum_size = Vector2(BOX, BOX)
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var center := size * 0.5
		var radius := _diameter * 0.5
		draw_circle(center, radius, _color)
		draw_arc(center, radius, 0.0, TAU, 32, UiKit.TINTA, 1.0, true)
		draw_arc(center, radius * 0.5, 0.0, TAU, 24,
				Color(UiKit.PAPEL, 0.9), 1.1, true)


## Amostra de cor (círculo para mineral, losango para renovável) — espelha o
## mapa (resource_dot.png = círculo, resource_wheat.png = losango).
class LegendSwatch extends Control:
	var _color: Color
	var _diamond: bool

	func _init(color: Color, diamond: bool) -> void:
		_color = color
		_diamond = diamond
		custom_minimum_size = Vector2(13.0, 13.0)
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		if _diamond:
			var c := size * 0.5
			var pts := PackedVector2Array([
				Vector2(c.x, 0.0), Vector2(size.x, c.y),
				Vector2(c.x, size.y), Vector2(0.0, c.y),
			])
			draw_colored_polygon(pts, _color)
			var closed := pts.duplicate()
			closed.append(pts[0])
			draw_polyline(closed, UiKit.TINTA, 1.0, true)
		else:
			var center := size * 0.5
			var radius := minf(size.x, size.y) * 0.5 - 1.0
			draw_circle(center, radius, _color)
			draw_arc(center, radius, 0.0, TAU, 32, UiKit.TINTA, 1.0, true)


## Carimbo redondo do filtro: contorno vermelho com ✓ quando ligado; vazio
## quando desligado (a linha esmaece pelo modulate da própria linha).
class LegendStamp extends Control:
	var _on := false

	func _init() -> void:
		custom_minimum_size = Vector2(16.0, 16.0)
		size_flags_vertical = Control.SIZE_SHRINK_CENTER
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func set_on(value: bool) -> void:
		_on = value
		queue_redraw()

	func _draw() -> void:
		var c := size * 0.5
		var r := size.x * 0.5 - 1.0
		draw_arc(c, r, 0.0, TAU, 40, UiKit.CARIMBO, 1.5, true)
		if _on:
			var s := size.x * 0.34
			var p1 := c + Vector2(-s, 0.06 * s)
			var p2 := c + Vector2(-0.26 * s, 0.5 * s)
			var p3 := c + Vector2(s, -0.42 * s)
			draw_polyline(PackedVector2Array([p1, p2, p3]), UiKit.CARIMBO, 1.5, true)


## Caixa do botão "Todos": contorno de tinta com ✓ (todos ligados), – (parcial)
## ou vazio (nenhum). Desenhada em tinta para tingir como os demais glifos.
class LegendToggleGlyph extends Control:
	var _state := "all"  # "all" | "none" | "partial"

	func _init() -> void:
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func set_state(state: String) -> void:
		if _state == state:
			return
		_state = state
		queue_redraw()

	func _draw() -> void:
		var box := Rect2(Vector2(1.0, 1.0), size - Vector2(2.0, 2.0))
		draw_rect(box, UiKit.TINTA, false, 1.5)
		match _state:
			"all":
				var p1 := box.position + Vector2(box.size.x * 0.22, box.size.y * 0.52)
				var p2 := box.position + Vector2(box.size.x * 0.42, box.size.y * 0.70)
				var p3 := box.position + Vector2(box.size.x * 0.80, box.size.y * 0.28)
				draw_polyline(PackedVector2Array([p1, p2, p3]), UiKit.TINTA, 1.8, true)
			"partial":
				var y := box.position.y + box.size.y * 0.5
				draw_line(Vector2(box.position.x + box.size.x * 0.26, y),
						Vector2(box.position.x + box.size.x * 0.74, y),
						UiKit.TINTA, 1.8, true)
