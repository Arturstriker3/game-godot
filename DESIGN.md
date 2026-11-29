# Design system — Open Grand Strategy (HUD)

Interface de comando sobre o mapa, na direção **Industrial Strategy — Premium
Dark**: grafite, carvão e verde-escuro com acentos discretos de latão e cobre.
Implementada em nós `Control` do Godot; tokens, tema e componentes em
`core/ui/ui_kit.gd`.

## Modo

Operate: o jogador lê o estado da economia e abre a tela certa. Densidade
alta, hierarquia tipográfica clara, nenhum número inventado. A interface é
estado puro — os componentes recebem texto e valores já formatados e nunca
executam lógica econômica.

## Tokens

Cores (`UiKit`):

| Token | Valor | Uso |
|---|---|---|
| `BG_DEEP` | `#0A1112` | fundo de controles ativos, poços |
| `PANEL` | `#101A18` | painéis e janelas |
| `PANEL_RAISED` | `#16221F` | botões e linhas em repouso |
| `PANEL_HOVER` | `#1E2E29` | hover de botões e linhas |
| `EDGE` | `#2C3B35` | borda de 1 px de painéis |
| `EDGE_SOFT` | `#22302B` | réguas e trilhos |
| `OVERLAY` | `rgba(5,8,10,0.62)` | véu escuro (legado; as telas usam `PAPER_VEU`) |
| `TEXT` | `#E2DFD2` | texto principal |
| `TEXT_DIM` | `#9AA69B` | texto secundário |
| `TEXT_MUTED` | `#7F8C82` | legendas e notas |
| `TEXT_INVERSE` | `#0E1715` | texto sobre latão |
| `BRASS` | `#C9A24A` | estado ativo, valor-chave, frete |
| `BRASS_DEEP` | `#8E7134` | pressionado |
| `COPPER` | `#B0764A` | acento secundário |
| `STEEL` | `#6F8F8C` | mercado, trânsito, modo de transporte |
| `POSITIVE` | `#7FA86B` | sem déficit |
| `NEGATIVE` | `#D26A5F` | déficit |
| `WARNING` | `#D08A3E` | cobertura entre 2 e 7 dias, pausa |

Tipografia:

- Títulos e nome do jogo: **Cinzel** (peso 600 via `FontVariation`), 19–26 px.
- Corpo, dados e botões: **Barlow Condensed**, 11–15 px.
- Cabeçalho de coluna e legenda: Barlow Condensed SemiBold, 11 px, caixa alta.
- Escala fixa: 26 / 19 / 15 / 15 / 13 / 11 px (`FS_DISPLAY`…`FS_CAPTION`).
- Números com separador de milhar do idioma ativo (`UiKit.number`).
- Fontes self-hosted em `assets/fonts/` (licença OFL ao lado de cada arquivo).

Forma e ritmo:

- Borda sempre 1 px; raio 2 px em painéis e 6–12 px em botões.
- Sem sombras projetadas, sem gradientes, sem vidro, sem glow.
- Réguas de 1 px (`UiKit.rule`) separam cabeçalho, colunas e tabela.
- Espaçamento em escala fixa: 4 / 8 / 12 / 16 / 24 px (`SPACE_XS`…`SPACE_XL`).
- Controle padrão de 30 px de altura; barra lateral de 208 px de largura por
  48 px de altura de botão.
- Movimento só em hover/foco: 0,12 s (`DURATION_FAST`) e 0,20 s (`DURATION`).


## Mapa base branco

O fundo dos modos geográfico/densidade/recurso é uma **carta branca** desenhada
por `map/map_shaders/paper_map.gdshader` a partir dos mesmos campos de distância
do Natural Earth (`map/map_data/atlas/region_sdf.png` e `world_sdf.png`):

- terra em marfim (`#F2EDE0`) e mar branco;
- relevo suave (hillshade da normal); hoje o `normal.png` é plano, então o
  efeito é discreto;
- apenas o **contorno dos continentes** em tinta `#3C372F`, 1,25 px — sem
  fronteiras de país ou província (estas ficam no modo político e no overlay
  sutil dos modos de calor);
- grão de papel fino e vinheta polar fundindo com o fundo do ambiente;
- a base existe para receber os futuros **mapas de densidade populacional e de
  recursos naturais** por cima.

O satélite `satellite.jpg` e o `tools/fetch_satellite_background.ps1` foram
removidos.

## Mapa político (atlas)

O modo político é uma carta desenhada por `map/map_shaders/atlas_political.gdshader`
em uma passada opaca, a partir de campos de distância com sinal gerados dos
vetores do Natural Earth 10m por `tools/build_atlas_layers.py`
(`map/map_data/atlas/`):

- **Fronteiras de país:** traço **claro** `#CCC6B0`, mínimo 1,3 px e ~2 km de
  largura no mundo (engrossam ao aproximar), nítidas sobre o feltro escuro; as
  disputadas continuam em tinta escura tracejada. Faixa 24% mais escura junto à
  fronteira, por dentro de cada país.
- **Províncias:** divisas admin-1 reais no mundo todo — alta resolução na
  região europeia e camada mundial (4,9 km/texel) fora dela, com transição
  suave na borda da caixa; 0,85 px a 40% (halo mais largo fora da região, para
  esconder a quantização do texel). Só entre províncias do mesmo dono (a
  fronteira nacional é a linha grossa) e somem no zoom continental/longe.
- **Costa:** linha de 1,15 px em tinta ardósia; **mar = feltro ardósia fosco**
  (`#1B2227` profundo, `#212A2E` raso) com trama de feltro procedural barata
  (mottle largo + fibra que só aparece no zoom próximo), faixa rasa sutil e
  linhas de nível quase invisíveis — o tabuleiro da referência aprovada, não a
  carta náutica teal. Dither de 1 LSB evita degraus de 8-bit no gradiente.
- **Rios e lagos (Natural Earth 10m):** `rivers_lake_centerlines` (scalerank
  ≤ 4: Nilo, Danúbio, Reno, Volga, Amazonas, Mississipi, Yangtzé, Ganges,
  Mekong, Congo, Níger, Paraná, Eufrates/Tigre, Indo, Ob, Ienissei, Lena, Amur,
  Huang He, São Lourenço…) e `lakes` (scalerank ≤ 4: Grandes Lagos, Vitória,
  Tanganica, Malawi, Baikal, Ladoga, Titicaca) entram no **canal A** de
  `region_sdf/world_sdf` como campo de distância assinado (`LAKE_BIAS` de 4
  texels separa lago de rio). Rio = lâmina fina azul-acinzentada (`#3C5A66`,
  ~1 px; engrossa ao aproximar e some no zoom continental, os rios de scalerank
  0–1 duram ~2× mais). Lago = cor da água com margem em tinta de costa, como o
  mar; a fronteira entre nações não atravessa lago. `nav_mask`/pathfinding não
  mudam (a água é só desenho).
- **Fronteiras disputadas:** tracejado de **espaço de tela** (6 px de traço,
  4 px de vão, mesma tinta e espessura) nos pares de
  `tools/world_nation_curation.py::DISPUTED_BORDERS`: frente Rússia/Ucrânia
  (províncias de `OCCUPIED_REGIONS`), Caxemira (IND/PAK/CHN), Saara Ocidental
  (SAH/MAR), Kosovo/Sérvia, linha verde de Chipre, DMZ das Coreias,
  Israel/Palestina e Somalilândia/Somália. A linha sai pré-rasterizada no
  **canal B** de `region_province/world_province`; nenhum outro par muda.
- **Destaque de nação:** `TerritoryMap.set_highlight_nation(tag)` /
  `clear_highlight()` clareiam 8% todo o território do dono e desenham contorno
  de latão `#C9A24A` de 2 px na divisa com os vizinhos (e na costa).
  `apply_nation_highlight(material)` escreve os uniformes e registra o material
  (referência fraca); `set_highlight_nation`/`clear_highlight` reescrevem todos
  os materiais registrados, então sem destaque o shader volta a
  `highlight_nation = -1` e o latão é zero (`highlight_on`) — nenhum contorno
  dourado residual. Usado pelo hover do nome/bandeira da nação.
- **Terra:** cor da nação × tom do papel (`paper_flat.png`) × grão procedural,
  com **croma reforçado** (saturação 1,15 e valor 0,94 no shader) para os
  vizinhos se separarem à primeira vista sem virar neon. Nações jogáveis em
  tons sóbrios (GBR `#A04844`, FRA `#506C9C`, DEU `#70757C`, NED `#C07840`,
  BEL `#B69C4A`); as demais em pergaminho com variação por `MAPCOLOR9`.
  Terra **sem província** no raster vira feltro cinza neutro (`#414443`), nunca
  preto (ilha removida do atlas continua mar).
- **Nomes de nação:** Cinzel 600 em caixa alta, tinta a 68%, gravados no chão,
  no máximo 85% da largura do país; aparecem a partir de 34 u (Benelux só a
  partir de 95 u, quando os nomes de cidade saem).
- **Borda do mundo:** a vinheta polar termina exatamente na cor de fundo do
  ambiente, então o horizonte não mostra a quina da prancha.
- **Território dinâmico:** no mundo inteiro (Europa em alta resolução, resto na
  camada mundial) a cor e a fronteira de país vêm do
  dono atual de cada província (nação da cidade que a controla, lida do status
  do Economy). Fronteira grossa onde os donos de províncias vizinhas diferem,
  divisa fina onde são iguais; a faixa escura junto à fronteira tem 0,3 u (cabe
  dentro de uma província). O nome da nação se reposiciona sobre o território
  possuído e some se a nação perde tudo.
- **Regenerar:** `python tools/build_atlas_layers.py` (pyshp + scipy). Precisa
  dos quatro conjuntos Natural Earth 10m em `NE_DIR` (padrão
  `G:\tools\ne_extract`): `admin_0_countries`, `admin_1_states_provinces`,
  `rivers_lake_centerlines` e `lakes`. Depois, `godot --headless --import` para
  o cache de texturas receber os PNGs novos.

## Camada geopolítica (modos sobre o satélite)

Nos modos de calor, as fronteiras vêm das fronteiras reais do Natural Earth 10m,
rasterizadas na mesma projeção do terreno por `tools/build_political_layer.py`:

- `map/map_data/country_borders.png` (L8, 5000×2500): linha de 1 px onde o país
  do vizinho muda, com mipmaps para não tremer no zoom distante;
- `map/map_data/nation_fill.png` (RGBA, 2500×1250): preenchimento apenas das
  cinco nações jogáveis, com as cores do HUD;
- `map/map_shaders/political_overlay.gdshader` compõe fronteira (tinta escura a
  45%) e preenchimento (11%) em um único quad transparente — nenhuma geometria
  é reconstruída para trocar de camada.

Sobre o mapa ficam o marcador de cidade em três discos (halo escuro, disco na
cor da nação, ponto central claro), o nome em Barlow Condensed caixa alta e o
ícone de lugar (cidade/porto) logo acima do nome, com altura proporcional ao
texto e a mesma tinta do rótulo; ícone e nome somem juntos no zoom distante.
Portos ficam no ponto de costa, não no centro da cidade, e um porto que divide
o nome com a cidade dispensa rótulo próprio (o ícone/modelo marca o cais). O
modelo 3D da cidade mede 2,8 unidades e os veículos de comércio 0,6875 unidade no
maior eixo (caminhão e navio; o avião, 0,55). O medalhão origem→destino fica
0,56 unidade acima do veículo — alto o bastante para não encobri-lo — e só
aparece quando há veículo no comboio. Cada trecho de comércio mostra um único
veículo (caminhão, navio ou avião) seguindo do ponto de origem ao destino.

## Crescimento urbano modular

A cidade cresce em lotes de 0,5 unidade (~25 m) a partir de uma biblioteca de
12 módulos GLB semi-realistas gerada no Blender (`tools/blender/city_kit.py` →
`build_city_library_v2.py` → `assets/models/city_modules/`, com `library.json`).

- **Direção artística:** semi-realista e sóbria. Pedra, concreto, tijolo,
  reboco, ardósia, telha cerâmica e vidro escuro; nenhum branco puro, azul-claro
  ou cor vibrante. Cada módulo tem plinto, bandas de pavimento, cornija, janelas
  rebaixadas, telhado inclinado ou platibanda e equipamento de cobertura.
- **Biblioteca:** 3 residenciais baixos (sobrado geminado, casa isolada, quadra
  de 4 pavimentos), 3 médios (7, 10 e 11 pavimentos), 2 comerciais (misto com
  loja, escritório de 9 pavimentos), 2 industriais (galpão com docas, fábrica
  com chaminés), 1 torre de escritórios de 22 pavimentos e 1 marco cívico com
  cúpula.
- **Camadas:** `core/urban/` separa indicadores (`UrbanGrowthManager`), plano de
  bairros (`DistrictPlanner`), estado persistente (`CityLayout`), renderização
  (`UrbanRenderer`) e save/load (`UrbanPersistence`).
- **Tecido urbano:** estágios de raio 2, 4 e 6 lotes. Núcleo comercial e denso,
  anéis residenciais que perdem densidade para fora e indústria afastada no setor
  leste. Torres só no núcleo — nada de torre isolada no subúrbio.
- **Quarteirões:** ruas a cada quatro células (quarteirões de ~75 m com vias de
  ~25 m); lotes preenchem quase toda a frente da quadra, com jitter de 2 cm,
  rotação em quartos de volta e inclinação de ±2° para evitar alinhamento rígido.
- **Crescimento:** horizontal (novos lotes), adensamento e verticalização
  (casa → prédio → torre). Lotes existentes nunca são removidos, preservando a
  identidade dos bairros.
- **Determinismo:** seed por cidade + `RandomNumberGenerator` por célula e tint
  por instância entre 0,94 e 1,04.
- **Dados:** população e industrialização decidem o estágio; renda puxa torres,
  empregos sustentam escritórios e a industrialização libera a zona industrial
  (campos `jobs`, `income` e `industrialization` vêm do núcleo C++).
- **Espaço construível:** `buildable_filter` recebe a posição do lote e devolve
  se pode construir — no mapa principal consultará a máscara de água.
- **Render:** um `MultiMeshInstance3D` por arquétipo (+1 para ruas processuais)
  e um LOD de caixas por categoria entre 140 e 900 unidades.
- **Persistência:** `user://` JSON com os lotes e um hash do layout.
- **Protótipo isolado:** `game/city_prototype.tscn` (não altera o mapa
  principal), com a mesma inclinação de câmera do mapa (−56°) e a iluminação de
  `main_game.tscn`, sliders de população/industrialização, atalhos de estágio,
  salvar/carregar e leitura de FPS/draw calls.
- **Referência visual:** `tools/blender/render_reference_city.py` monta uma
  cidade média europeia com os 12 módulos e renderiza
  `docs/urban_art/reference_city.png`.

## Cidades industriais dinâmicas

O crescimento industrial é independente do tecido urbano: a cidade pode ser uma
metrópole comercial com pouco parque produtivo ou uma cidade pequena dominada
por siderurgia e manufatura.

- **Leitura da economia:** `core/urban/industry_profile.gd` deriva cinco setores
  (aço, manufatura, refino, energia e armazenagem) dos indicadores que já vêm do
  `EconomySim` — produção, industrialização, renda e estoque. Não há economia
  paralela: o viés por cidade só redistribui o peso relativo entre setores.
- **Módulos:** `tools/blender/city_kit.py` gera complexos de siderurgia (alto-forno
  e chaminés), manufatura (galpões serrilhados), refino (colunas e tanques),
  energia (torres de arrefecimento e turbinas), armazenagem (galpão e silos) e
  estruturas auxiliares (chaminés, tanques, galpões e pátios).
- **Distrito:** `core/urban/industrial_planner.gd` reserva uma grade fixa a leste
  da cidade, com uma faixa por setor (3 complexos principais + 3 auxiliares). As
  posições dependem só do setor e do índice, então o crescimento nunca desloca o
  que já foi construído.
- **Expansão e modernização:** o número de complexos cresce com a intensidade
  industrial; estruturas auxiliares aparecem nos estágios seguintes e os módulos
  antigos dão lugar às variantes modernas (galpão → armazém, fábrica → parque de
  manufatura).
- **Persistência:** `CityLayout` guarda `industry_stage` e `industrial_lots` com
  chave própria, incluídos no hash de determinismo e no save/load.
- **Protótipo:** `game/city_prototype.tscn` mostra a mesma cidade em três
  composições econômicas — residencial, industrial e polo avançado — com o mesmo
  id, seed e tecido urbano. Capturas em `docs/industry_prototype/`.

## População e economia (cenário de validação)

O núcleo C++ ganhou um cenário mínimo de duas cidades para validar o ciclo
econômico antes de generalizar o modo europeu. Ele vive no mesmo `EconomySim`
(`initialize_demo`, `tick_demo`, `get_demo_status`, `demo_price_shock`), sem
substituir as cinco cidades atuais.

- **POPs agregados:** uma população por cidade, com força de trabalho, empregados,
  desempregados, dependentes, renda salarial, renda de capital, transferências,
  impostos, renda disponível, consumo, satisfação, poupança e patrimônio.
- **Setor de serviços agregado:** 30% da população empregada em serviços, com
  salário próprio; evita um desemprego artificial de 98% e mantém a renda
  circulando.
- **Cidades:** `AGRIA` (100 mil, fazendas de trigo) e `PORTUS` (200 mil),
  ligadas por uma rota de trigo com frete pago.
- **Cadeia:** trigo consumido **direto** (farinha/pão foram removidos — subprodutos
  ficam para depois); ferro é extração primária.
- **Dinheiro:** contas de famílias, empresas, serviços, governo, transporte e
  exterior; toda transferência debita uma conta e credita outra. O total é
  conservado e verificado a cada dia.
- **Preços:** reagem a estoque, oferta, demanda e custo de produção (piso de
  custo), com suavização e limites para não explodir nem ficar negativo.
- **PIB:** valor adicionado das construções (receita − insumos) + serviços;
  PIB per capita é resultado, não entrada.
- **Investimento:** 60% do lucro positivo é distribuído às famílias como renda
  de capital; o restante fica no caixa da empresa. A decisão de investir ainda
  não existe neste cenário.
- **Painel:** `game/population_prototype.tscn` mostra população, força de
  trabalho, emprego, salário médio, renda, PIB, PIB per capita, consumo,
  satisfação, poupança e lucro privado, além dos preços e estoques.
- **Teste:** `tools/population_demo_test.gd` roda 30 dias, confere conservação de
  dinheiro/população/estoque, lucro privado positivo, satisfação e resposta a um
  choque de preço no trigo (gasto alimentar sobe e poupança cai).

## Câmera e navegação (estilo HOI3)

- **Inclinação:** inicial de −56° e distância 52, enquadrando o centro das cinco
  cidades na origem. Pitch limitado a −65° a −45° (range de 20°).
- **Rotação:** desabilitada por padrão. O mapa fica fixo com norte para cima,
  como em Hearts of Iron III. Jogadores de grand strategy esperam orientação
  estável; rotação livre desorienta.
- **Edge scroll:** habilitado com margem de 16 px. Move a câmera quando o mouse
  encosta nas bordas da tela; inativo com o mouse sobre qualquer controle da
  interface (barra, doca, telas, minimapa) ou fora da janela.
- **Drag pan:** arrastar com o botão do meio move a câmera (em vez de rotacionar).
  Threshold de 4 px antes de ativar para não conflitar com clique.
- **Zoom:** mínimo 10 u, máximo 500 u (cobre o mundo inteiro).
- **Wrap:** a posição da câmera dá a volta no eixo X a cada 1000 unidades,
  reaparecendo no lado oposto do mapa — o mundo continua porque há cópias
  laterais da carta.
- **Limite da folha (Z):** o centro da câmera fica entre 78°N e 60°S. Além
  disso há uma folga elástica de 24 u: empurrar (tecla, borda, arrasto) encontra
  resistência e, ao soltar, uma mola de 0,18 s devolve a câmera. Destinos de
  `move_to` (cidade, minimapa) já saem presos à folha. Implementado em
  `game/main_game.gd` (`_apply_camera_limit`, roda depois de todos os
  movimentos); teste em `tools/camera_limit_test.gd`.
- **Vinheta de tela:** `core/ui/screen_vignette.gdshader` num `CanvasLayer` 40
  (abaixo do HUD, que é 50): escurece só cantos e bordas em ~30% na cor de
  fundo do ambiente. Desligável por `VIGNETTE_ENABLED` em `main_game.gd`.
- **Vinheta de latitude:** `atlas_political` e `satellite_map` escurecem as
  latitudes extremas para esconder a borda do mundo.

## Composição

> **Estado atual (2026-11):** as telas de dados — barra lateral, ficha de
> cidade, dossiê, estatísticas, alertas e lista de cidades — estão **ocultas no
> jogo** por decisão do dono (`game/main_game.gd::SHOW_DATA_SCREENS = false`),
> à espera do redesenho. O mapa, a barra superior, o minimapa e o menu Esc
> seguem ativos. Esta seção descreve o desenho completo, que volta inteiro ao
> ligar a flag; ver `docs/ui/README.md` § *Interface mínima*.

- Barra superior fixa de **64 px** (estilo HOI3): nação (nome +
  "Sua nação"), data e progresso do dia, quatro indicadores (população, estoque,
  déficit, trânsito), velocidade, idioma e menu. Os indicadores têm tooltip
  explicando a origem do número; ao pausar, o rótulo do dia troca para "Pausado"
  em `WARNING`. Tooltips em papel (fundo `PAPEL_CLARO`, borda `TINTA` 1 px e
  tipografia Special Elite em `TINTA`).
- **Minimapa** no canto inferior direito (`core/ui/minimap.gd`), folha de papel
  "Papelaria de guerra" (ver seção abaixo): mapa político global
  (`map/map_data/atlas/minimap.png`, mesmo pipeline do atlas, dinâmico por dono
  de província) em tom sépia, moldura `TINTA` e retângulo `CARIMBO` com a área
  vista pela câmera; clicar ou arrastar leva a câmera ao ponto.
- **Barra lateral de painéis** à esquerda (T7, opção A), 208 px, colada à
  topbar: fundo `BARRA_FUNDO`, filete duplo de latão na borda direita e **seis
  botões** de 48 px — Economia, Comércio, Produção, População, Política e
  Estatísticas. Cada botão traz o ícone num **selo redondo de 28 px** (inativo:
  papel `efe4c6`, glifo `2d2a24` e anel latão; ativo: fundo `2d2a24`, glifo
  latão e anel papel), o rótulo em caixa alta Barlow Condensed e o número do
  atalho à direita; tooltip “1 · Economia” … “6 · Estatísticas”, ligados às
  teclas `1`–`6` e cursor de mão. O botão ativo é preenchido de latão `#b9a77a`
  com texto `#2d2a24` — o mesmo tratamento dos botões de velocidade. As telas
  de papel começam à direita da barra, então a navegação nunca fica por baixo
  de uma folha.
- **Telas em folha de papel** (templates T1–T5): cada tela ocupa a viewport
  inteira sobre o mapa e desenha a própria moldura — véu de papel abaixo da
  barra superior, crumb, título, fechar e rodapé de atalhos. O HUD apenas as
  empilha numa camada própria (`_window_layer`); **não existe painel modal
  escuro**. Os valores de cada tela vêm do resumo da economia ou de
  `WorldFacts`, nunca de números fixos.
- A ficha de cidade (`city_panel.gd`, T3) mora em camada própria, ancorada à
  direita, sobre o mapa, em cinco abas de pasta (Visão geral, População,
  Produção, Mercado, Recursos); o crumb mostra a trilha e o voltar retorna ao
  contexto anterior. Enquanto ela está aberta, minimapa e lista de cidades
  recolhem; a barra lateral de painéis continua visível.
- Modos de mapa no minimapa (político, recursos e rotas); trocar de modo só
  altera uniformes da camada, sem reconstruir a geometria.
- **Lista de cidades da nação** (ficha manila recolhível, `nation_city_list.gd`)
  colada à borda direita logo abaixo da topbar, com a largura do minimapa
  (288 px) — o lugar que era da doca. Topo fixo; a ficha cresce para baixo ao
  expandir e some inteira quando uma tela, ficha ou menu abre, como o minimapa.
  Ordem por população, clique centraliza a câmera, duplo clique abre a ficha T3
  e o “!” de carimbo marca déficit do dia.
- **Modo rotas** sobre a carta branca (a mesma base do mapa de recursos), com as
  setas de comércio dos últimos 7 dias por volume. A legenda é a “Etiqueta de
  inventário” manila à esquerda: título “Rotas comerciais”, período + top-N do
  zoom (números publicados pelo mapa), filtro por modal (terrestre em latão,
  marítimo em aço), escala de espessura em 100 / 1.000 / 10.000 t/dia e estado
  vazio honesto quando não há rotas.
- Mapa sempre visível atrás; o véu é o da própria folha de papel (ou o do menu).
- Menu de pausa (Esc, T6): ficha de papel com retomar, salvar/carregar
  (desabilitados, "em breve"), configurações, atalhos, créditos e sair; as
  sub-fichas de configurações/atalhos/créditos dividem o mesmo envelope.

## Resolução e escala

- Projeto em 1920×1080 com `display/window/stretch/mode="canvas_items"` e
  `aspect="expand"`: o layout lógico é sempre 1920×1080 e escala para o
  tamanho da janela, sem cortes.
- Validado por captura automática em 1920×1080, 1600×900, 1366×768 e
  2560×1440 — os quatro resultam em viewport lógica 1920×1080 e retângulos
  idênticos.
- Layout feito só com `Control` + `Container` + anchors; nenhum elemento é
  posicionado por pixel fora de painéis ancorados.
- Tabelas longas e o detalhe da cidade têm rolagem vertical; o rodapé e o
  cabeçalho ficam fixos.

## Navegação

> Com `SHOW_DATA_SCREENS = false` (2026-11) só o item do `Esc` vale: o mapa
> desseleciona no primeiro Esc e o menu de pausa abre no seguinte. Atalhos
> `1`–`9`, alertas e barra lateral não respondem.

- `1`–`6` abrem as seis telas; `Esc` fecha o menu, depois a tela (ou a ficha de
  cidade), depois abre o menu. Clicar de novo no botão ativo da barra lateral
  fecha a tela.
- Pilha de contexto (`_stack`): uma tela é a raiz; abrir uma cidade empilha um
  nível e a ficha mostra a trilha (`Economia › Londres`). O mesmo vale para os
  atalhos dos alertas e das tabelas de mercado, que abrem a cidade já na aba
  correspondente. O voltar aparece na própria ficha quando há pilha.
- O botão `!N` na barra superior abre a lista de alertas econômicos
  priorizados; cada linha leva à cidade responsável.
- As telas se fecham pelo `×` da moldura, pelo `Esc` ou pelo botão ativo da
  barra lateral; não há mais clique no fundo escuro para fechar (o fundo é o
  mapa).
- Todo controle interativo tem `focus_mode = FOCUS_ALL`; ao abrir uma tela o
  HUD foca o primeiro controle útil (`UiKit.focus_first`): busca, aba ativa ou
  primeira linha da tabela. O botão de fechar (lacre) nunca é o foco inicial —
  sem controle acionável (por exemplo, lista de alertas vazia), o foco fica
  livre em vez de cair no `×`.
- Abas, filtros, cabeçalhos ordenáveis e linhas de tabela também recebem foco;
  o anel de foco é latão de 1 px, sem glow — e só aparece na navegação por
  teclado (Tab/setas). Abrir por clique ou atalho foca sem acender anel; o
  lacre não tem anel em volta em nenhum caso: o realce de foco dele é o próprio
  anel interno, que acende #e0605a.

## Componentes

Duas camadas, ambas nativas de `Control`: o **cromo do HUD**
(`core/ui/ui_kit.gd`) desenha barra, barra lateral de painéis, minimapa,
legenda, lista de cidades, menu e a ficha de
cidade; as **folhas de papel** (`core/ui/templates/ui_template_builder.gd`)
desenham as seis telas, o menu (T6) e as sub-fichas. Cada tela é uma spec JSON
mais um script fino (`core/ui/screens/*.gd`) que injeta os dados e liga os
sinais — nenhum script calcula regra de jogo.

Construtores de `ui_kit.gd`:

- Botões: `primary_button` (latão sólido, uma por tela), `secondary_button`,
  `ghost_button`, `icon_button` (glifo + tooltip obrigatório).
- Navegação: `tab_bar` / `tab_button` / `set_tab_active`, `filter_chip` /
  `set_chip_active`, `toolbar`, `search_field`.
- Conteúdo: `card`, `surface`, `status_pill` (neutral/accent/positive/
  negative/warning/steel), `metric`, `paragraph`, `label`, `caption`, `title`,
  `rule`, `spacer`.
- Dados: `table_header` / `table_row` (peso relativo por coluna, números à
  direita, reticências quando falta largura), `sort_header` (cabeçalho
  ordenável com seta e coluna ativa em latão), `row_button` (hover + seleção +
  foco), `meter`.
- Estados: `empty_state`, `error_state`, `loading_state`, `toast`.
- Tema: `build_theme()` aplica a paleta a Button, LineEdit, OptionButton,
  PopupMenu, ProgressBar, HSlider, Label, CheckBox, Tooltip, separadores e
  barras de rolagem — herdado de um único nó raiz.
- Toda a API antiga (`flat`, `label`, `metric`, `table_*`) foi preservada para
  o painel econômico de validação (`game/economy_panel_demo.tscn`).

Telas nos templates (todas declaram `uses_window_shell() == true` e são
montadas por `UiTemplateBuilder`):

| Tela | Atalho | Template | Spec / origem | Conteúdo |
|---|---|---|---|---|
| Economia | `1` | T2 | `registro.json` | registro de nações/cidades, busca, filtros, ficha selecionada |
| Comércio | `2` | T2 | `comercio.json` | abas Pedidos/Rotas/Mercado, tabelas e detalhe |
| Produção | `3` | T2 | `producao.json` | abas Cadeia/Cidades, busca, ficha da cidade produtora |
| População | `4` | T2 | `populacao.json` | abas Nações/Cidades, nação→cidades |
| Política | `5` | T1 | `dossie.json` | dossiê da nação, lista lateral, ações “Abrir economia” / “Ver no mapa” |
| Estatísticas | `6` | T5 | `quadro.json` | ranking por indicador, grupos mundo/região, sua posição, tendência vazia |
| Alertas | `!N` | T2 compacto | montado em `alerts_screen.gd` | alertas priorizados → cidade na aba do dado |
| Ficha de cidade | clique | T3 | `ficha.json` | abas de pasta sobre o mapa |
| Menu e sub-fichas | `Esc` | T6 | `menu.json` | pausa; configurações, atalhos e créditos no mesmo envelope |

Nenhuma tela usa o antigo painel modal escuro (removido em `hud.gd` junto com
`_window`, `_backdrop`, `_window_body`, cabeçalho/rodapé próprios,
`_apply_window_size`, `_render_crumb`, `_screen_subtitle` e `SCREEN_HINTS`).

### Ícones de bem — um conjunto ativo, um fallback, um tratamento

- **Conjunto ativo:** todo bem resolve primeiro para o PNG **ilustrado**
  aprovado em `assets/icons/illustrated/` (128 px) e `illustrated/64/` (64 px),
  arte gerada para o projeto por `tools/icon_gen` (backend OpenAI). É colorido:
  desenha-se com `modulate` **branco**, nunca tingido de `TINTA`.
- **Variante por tamanho:** ícone exibido com **até 32 px** usa o PNG de 64 px
  (`ProductIcons.illustrated_path` / `texture(id, size)`); acima disso, o de
  128 px. As telas passam o tamanho real para `ProductIcons` (`seal(id, setor,
  size)`, `make(id, size)`), e é ele que escolhe a variante.
- **Fallback:** o SVG branco do Icon Forge (`assets/icons/resources/`, 24×24,
  gerado por `tools/icon_forge`) continua respondendo enquanto um id não tiver
  PNG. Nesse caso vale o tratamento antigo: glifo em `TINTA` (16 px) dentro do
  selo quadrado de 20 px com a cor do **setor** a 35%.
  `assets/icons/products/` (game-icons herdado) fica só para glifos de
  **navegação** — caixa, moeda, fábrica, espada, navio, avião; um id de bem
  nunca resolve para lá, mesmo quando o nome coincide (`truck`).
- **Tratamento do ilustrado — selo discreto de papel:** o PNG já tem contorno e
  sombra próprios, então **não** recebe o tint do setor nem glifo de tinta. O
  selo vira uma placa de papel discreta (`ProductIcons.COLORED_PLATE` = 0,55 de
  `PAPEL_CLARO`, borda `TINTA` a 25%, raio 3) atrás da arte, que ocupa o quadro
  inteiro. Sobre papel a placa é quase invisível; sobre carvão garante a
  leitura. A decisão foi feita comparando 16/24/32 px com e sem placa e com o
  selo tintado antigo (ver `docs/ui/icons_illustrated/`).
- **Legenda do mapa:** `LegendResourceIcon` mantém o quadrado na cor do
  **recurso** (é o swatch da cor no mapa) e desenha o PNG colorido em cores
  naturais; só o fallback SVG continua tingido de `TINTA`.
- **Construções e finanças:** 58 ids em `illustrated/places/` (+ `places/64/`),
  expostos por `ProductIcons.place_path/place_texture/place()` para as telas.
- **Cor por setor, não por bem:** `ProductIcons.SECTOR_TINTS` tem as 15 tintas
  dessaturadas de `goods.json`; setor desconhecido cai na tinta suave. O
  `icon_color` de `goods.json` continua sendo a cor do **recurso no mapa**, não
  a do ícone.
- **Leitura:** no fallback, o glifo de tinta sobre o fundo do selo mantém ≥ 3:1
  (WCAG) sobre `PAPEL_CLARO`. O ilustrado dispensa o teste de contraste do
  glifo, mas precisa continuar reconhecível em 16 px (conferido em
  `tools/icon_scale_preview`). `market_template_test` verifica textura, que
  nenhum bem ficou no fallback SVG e o conjunto de ids.


## Movimento

- Sem animação de entrada. O progresso do dia se move continuamente na barra
  superior e pausa junto com a simulação.
- Hover e foco trocam de `StyleBox` imediatamente na leitura; apenas `toast`
  usa fade (0,12 s de entrada, 0,20 s de saída).

## Validação

- `tools/ui_capture.tscn` instancia o HUD sobre o mapa e percorre 27 estados
  (HUD, seis telas — incluindo o quadro comparativo no Mundo e por região —,
  busca sem resultado, ficha de cidade nas cinco abas, alertas, menu e as três
  sub-fichas) nas quatro resoluções, gravando PNGs e `layout_report.json`.
  `--locale=pt_BR|en|es` fixa o idioma da captura (não grava em
  `user://settings.cfg`).
- O relatório é objetivo: retângulos dos `Control`, foco atual, transbordo
  para fora da viewport, texto cortado/elidido, chave de i18n vazando e
  rolagem necessária. Não é inspeção visual e não substitui revisão humana.
- `tools/vision_review.py` mede brilho, contraste, saturação, nitidez e bordas
  das capturas, e compara antes/depois (MAE, RMSE, SSIM).
- Saídas em `docs/ui/` (`captures/antes`, `captures/templates_live/<run>`).
  Última execução (2026-11-13, pt-BR, 1920×1080, 1600×900, 1366×768 e
  2560×1440): 108 capturas, **0 `offscreen`, 0 `text_overflow`, 0
  `text_elided`, 0 `focus_hidden` e 0 `scroll_needed`** — as abas da ficha de
  cidade agora usam duas colunas e cabem em 1920×1080; en e es conferidos em
  1920×1080 com o mesmo resultado.


## Conteúdo e i18n

- Todo texto vem de `core/i18n/i18n.gd` (pt-BR, en, es), trocável em tempo de
  execução; as telas se reconstroem ao trocar o idioma.
- Pedidos de comércio são guardados em um histórico rolante de 240 entradas no
  HUD, para a tela de Comércio não ficar vazia nos dias sem pedido novo. A
  aba de mercado usa apenas os pedidos do dia atual; o histórico serve às abas
  de pedidos e rotas.
- Onde a simulação não tem dado (produção/construção, diplomacia, preços,
  desemprego, salários, poupança, migração), a tela declara a ausência em vez
  de inventar números.

## Auditoria (Fase 1) — o que foi corrigido

- **Barra superior**: 52 px sem tooltips, sem indicação de pausa e sem menu.
  Agora 56 px com quatro indicadores explicados por tooltip, selo de pausa e
  botão `≡`; a altura continua abaixo de 6% da tela.
- **Doca**: 96 px sem atalhos visíveis. Agora 108 px, botões de 52 px e tooltip
  com o número do atalho.
- **Janela**: tamanho fixo de 1240×700 (não acompanhava a resolução). Agora
  proporcional, com mínimo e máximo, e retângulos idênticos em 16:9.
- **Economia**: sem busca nem filtros; o resumo repetia o subtítulo da janela.
  Removido o resumo duplicado; adicionados busca, três filtros, contador de
  resultados e estado vazio com ação “Limpar filtros”.
- **Comércio**: na aba de rotas a coluna de detalhe ficava vazia, gastando 40%
  da largura. A coluna agora só aparece na aba de pedidos, onde tem conteúdo.
- **Produção**: o hint do rodapé repetia o texto do estado vazio e o do
  cabeçalho. O texto do cabeçalho foi reescrito e a repetição removida.
- **Política**: tabelas flutuavam sobre o painel; o dossiê usava fonte 12 e a
  matriz tamanhos fixos fora da escala. Agora tudo dentro de `card`, com
  escala tipográfica e `paragraph` para textos longos.
- **Detalhe da cidade**: título e botão “Voltar” duplicavam o cabeçalho da
  janela. O título passou a ser o nome da cidade no cabeçalho; a sub-tela mostra
  nação, população e pills de déficit/trânsito.
- **Global**: nenhum controle recebia foco de teclado, e os tamanhos de fonte
  e espaçamento eram ad hoc. Agora há foco inicial por tela, anel de foco e
  escala fixa de tipografia/espaçamento.

## Papelaria de guerra (variante C)

Fase 1 do estilo alternativo da barra superior — "ficha datilografada" sobre
fundo escuro, em contraste com o tema Industrial principal. Implementada apenas
na barra superior do HUD; os tokens vivem em `UiKit` com o prefixo da paleta C.

Tokens (em `core/ui/ui_kit.gd`):

| Token | Valor | Uso |
|---|---|---|
| `PAPEL` | `#e6dbbd` | papel (fundo de ficha) |
| `PAPEL_CLARO` | `#efe6cc` | papel claro (aba ativa) |
| `ABA_INATIVA` | `#d5c7a1` | aba inativa |
| `TINTA` | `#2b2418` | tinta (texto principal) |
| `TINTA_SUAVE` | `#5a4a2c` | tinta suave (rótulos) |
| `CARIMBO` | `#a3241a` | carimbo (déficit, alerta) |
| `CARIMBO_BARRA` | `#e0605a` | carimbo sobre a barra escura (déficit/badge) |
| `POSITIVO` | `#3c5a22` | positivo (verde-papel) |
| `ALERTA` | `#7a5410` | alerta (âmbar-papel) |
| `BARRA_FUNDO` | `#2d2a24` | fundo da barra superior |
| `BARRA_FILETE` | `#b9a77a` | filete/borda da barra superior |
| `BARRA_TEXTO` | `#efe4c6` | valor na barra superior |
| `BARRA_ROTULO` | `#b3a47e` | rótulo na barra superior |
| `MANILA` | `#c9a96a` | papel pardo da etiqueta de inventário |
| `MANILA_LIGHT` | `#d8bd84` | manila claro (botão "Todos") |
| `MANILA_DARK` | `#8a6a34` | manila escuro (anel do furo) |
| `MANILA_VIGNETTE` | `#7a5a2a` | vinheta interna da etiqueta |
| `HOLE` | `#5f625e` | furo da etiqueta (vaza para o mapa) |
| `STAGE_START` | `#c43c30` | estágio inicial do depósito (vermelho) |
| `STAGE_PRODUCING` | `#5f9a3f` | estágio produtor (verde) |

Fontes:

- **Black Ops One** (`assets/fonts/BlackOpsOne-Regular.ttf`) — nome da nação e
  títulos, licença OFL (`OFL-BlackOpsOne.txt`).
- **Special Elite** (`assets/fonts/SpecialElite-Regular.ttf`) — data, rótulos e
  valores datilografados, licença Apache 2.0 (`Apache-SpecialElite.txt`).

Textura:

- `assets/ui/paper.png` (512×512) gerada proceduralmente por
  `tools/generate_paper_texture.gd` (FastNoiseLite → Image): tom `PAPEL`, grão
  fino, manchas sutis e vinheta escura nas bordas. Usada em `UiKit.paper_stylebox()`
  (StyleBoxTexture com 9-patch) para fundos de ficha.

Barra superior (64 px de altura):

- Fundo `BARRA_FUNDO` com borda inferior dupla `BARRA_FILETE` (duas linhas de
  1 px com vão de 2 px).
- Nação: bandeira + nome em Black Ops One (`BARRA_TEXTO`), sem o rótulo
  "Sua nação".
- Relógio e data em Special Elite: data + hora derivada da fração do dia
  (`HH:00`, em `BARRA_FILETE`), dia em `BARRA_ROTULO` e barra de progresso do
  dia em `BARRA_FILETE`.
- Quatro indicadores com ícone tingido (`BARRA_ROTULO`) + rótulo pequeno
  (`BARRA_ROTULO`) + valor (`BARRA_TEXTO`); déficit > 0 em `CARIMBO_BARRA`.
- Botões de velocidade com borda fina `BARRA_FILETE`; o ativo preenchido em
  `BARRA_FILETE` com texto `BARRA_FUNDO`.
- Sino de notificações (`bell.svg`, tingível `BARRA_ROTULO`) com badge numérico
  em `CARIMBO_BARRA` quando há alertas; abre o painel de Alertas.
- Botão de menu (≡) abre o menu Esc.
- Ícones: `population.svg`, `deficit.svg` e `bell.svg` são próprios (24×24);
  `wheat.svg` e `truck.svg` são reaproveitados de `assets/icons/products/` e
  rasterizados com `svg/scale=0.09375` (≈48 px) para ficarem nítidos a 24 px
  (ver `assets/icons/CREDITS.md`). Esses são glifos de **barra/atalho**; o
  ícone de um **bem** dentro das telas vem do PNG ilustrado (ver “Ícones de
  bem”).

Painel Configurações (sobre o menu Esc):

- Ficha de papel `UiKit.paper_stylebox()` com título "Configurações" em tinta
  (`TINTA`) e filete `CARIMBO`.
- Três botões de idioma (Português / English / Español), rótulo localizado via
  `lang.*`; o ativo em tinta sólida (`TINTA`) com texto `PAPEL_CLARO`, os demais
  em papel claro (`PAPEL_CLARO`) com texto `TINTA`.
- Trocar o idioma persiste em `user://settings.cfg` (`[general] locale`) e
  re-renderiza todo o HUD; Esc fecha o painel e volta ao menu.

Minimapa (canto inferior direito, `core/ui/minimap.gd`):

- Ficha de papel `UiKit.paper_stylebox()` com cabeçalho "MUNDO"
  (`I18n.t("map.minimap.title")`, Black Ops One, `TINTA`) e filete de 2 px
  `TINTA` embaixo; nada à direita do título.
- Área do mapa com moldura fina `TINTA` (1 px) e margem interna de papel; a
  textura (minimap.png, 512×256) ganha tom sépia via `modulate` quente.
- O minimapa **recorta** a textura-fonte à faixa visível da câmera (78°N..60°S,
  a mesma de `main_game.gd`) por `AtlasTexture` — o PNG não é editado — e a
  folha acompanha a proporção da faixa (360°×138°, ~2,6:1), sem esticar a
  geografia. O retângulo da área vista e o clique/arraste usam o UV da faixa;
  `main_game.gd` devolve o UV ao mapa inteiro antes de converter em mundo.
- Retângulo da área vista pela câmera em `CARIMBO` (#a3241a), 2 px.
- Abas verticais de tipo de mapa (político = bandeira, recursos = picareta)
  coladas ao lado esquerdo da folha, empilhadas a partir do terço superior;
  sem borda à direita e cantos arredondados só à esquerda. Inativa: fundo
  `ABA_INATIVA`, ícone `TINTA_SUAVE`, borda `TINTA`; ativa: fundo `TINTA`,
  ícone `BARRA_TEXTO`. Tooltips e troca de modo preservados; clique/arraste
  continua levando a câmera ao ponto (UV 0..1), restrito à área do mapa.
- Sem zoom; os botões Economia/Comércio/Produção/População/Política da barra
  lateral não são alterados.

Legenda — "Etiqueta de inventário" (canto inferior esquerdo, modo recursos):

- Papel manila (`MANILA`) com canto chanfrado e furo à esquerda (anel em
  `MANILA_DARK`, furo `HOLE` vazando para o mapa), sombra projetada e grão de
  papel com vinheta (`MANILA_VIGNETTE`); desenhado em `LegendLabel` no
  `core/ui/hud.gd`.
- Cabeçalho datilografado: linha 1 com bandeira (opcional) + título em Black Ops
  One (`TINTA`) à esquerda e **botão de ação (Voltar/Todos) à direita**, os dois
  centralizados verticalmente na mesma linha — "Todos" vira botão quadrado
  (mesma altura do "Voltar") com caixa+check (✓) em `TINTA` sobre papel claro
  (`assets/icons/check_all.svg`), tooltip "Mostrar todos". Linha 2 (opcional, só
  se houver texto): rótulo + subtítulo unidos por " · " em Special Elite
  (`TINTA_SUAVE`), abaixo do título — Depósito → "Depósito · Subterrâneo",
  Cidade → "Cidade", Trigo → código do território (ex. "TRT000477"); "Mapa de
  recursos" fica sem linha 2. Nada acima do título: topo do título, centro-y do
  botão e margem direita do botão iguais nos quatro estados.
- Corpo em folha de papel claro (`PAPEL_CLARO`) "colada" à etiqueta, com
  padding reduzido. Linhas de dados com amostra de cor (quadrado, ou losango
  para o trigo), líder pontilhado (`DottedLeader`) e valor à direita.
- Quatro estados reutilizam o mesmo nó: **filtros** (checklist por recurso com
  carimbo redondo `LegendStamp` + contagem + botão "Todos"), **cidade**,
  **área agrícola** (trigo: aptidão/fertilidade/cultivável) e **depósito**
  (reserva/qualidade/profundidade).
- Estágio do depósito em barra segmentada de 3 (M=3): **Occurrence→Prospect→
  Producer = N/3**, com "N/M" colorido interpolando vermelho (`STAGE_START`) →
  verde (`STAGE_PRODUCING`); "Exaurido" enche a barra em tons apagados e
  "Desconhecido" fica vazio (estados terminais fora do ciclo).
- Rodapé informativo **justificado** (`_legend_footer`, `HORIZONTAL_ALIGNMENT_FILL`)
  ocupando toda a largura da folha, com quebra de linha.


## Gerador de interface e templates

Gerador de telas da paleta C: uma spec JSON descreve o envelope e a lista de
blocos, e `core/ui/templates/ui_template_builder.gd` (`class_name
UiTemplateBuilder`) devolve uma árvore de `Control` pronta para entrar no HUD.
O gerador **não conhece economia**: todo valor chega já formatado (literal,
`$caminho` em `spec.data` ou `@chave` de i18n) e nenhum bloco calcula regra de
jogo. Os mockups HTML de referência ficam em `docs/ui/templates/T1_dossie.html`
… `T6_menu.html`.

### Formato da spec

| Campo | Tipo | Uso |
|---|---|---|
| `id` | string | nome da raiz (`Template_<id>`) |
| `title` | string | título da tela (informativo) |
| `shell` | objeto | envelope (tabela abaixo) |
| `data` | objeto | valores prontos, acessíveis por `$caminho` |
| `blocks` | array | corpo: dentro do `window_frame`, coluna do `side_panel` ou lista do `bare` |

Referências de texto (iguais em qualquer bloco):

| Sintaxe | Resolução |
|---|---|
| `"@tpl.dossie.title"` | `I18n.t("tpl.dossie.title")` |
| `"@tpl.quadro.position.note"` + `"params"` | `I18n.t(chave, params)`; `params` são resolvidos antes da tradução |
| `"$nation"` | `data.nation` — caminho com pontos (`"$selected.population"`) |
| `"$capital"` cujo valor é `"@city.name.GBR-LDN"` | a i18n é resolvida em seguida (nome de cidade/nação vindo de `data`) |
| `"★ @city.name.GBR-LDN"` | tokens embutidos (depois de espaço) resolvidos parte a parte |
| `"$ 4,1 tri"` | literal: dinheiro já formatado não é token (o caminho precisa ser um identificador) |

Layout comum aos blocos: `width`/`height` (mínimos), `w` (peso num `row` ou
`column`), `grow` (expande nos dois eixos) e `mh` (mínimo vertical).

### Envelopes (`shell.kind`)

| `kind` | Props | Comportamento |
|---|---|---|
| `window` | `ratio` (0,86 × 0,84), `min` (960 × 560), `max` (1800 × 1000), `pauses_game` | véu escuro + moldura centralizada abaixo da barra superior (`TOP_BAR_CLEARANCE` = 68 px); usa o primeiro bloco `window_frame` da spec |
| `side_panel` | `width` (820), `top` (68), `pauses_game` | coluna ancorada à direita, sem véu; `blocks` são empilhados |
| `telegram` | `size` (720 × 800), `angle`, `pauses_game` | véu + folha de papel centralizada; `blocks` empilhados |
| `bare` | — | só a coluna de `blocks`, sem moldura (para embutir em painel existente) |

`UiTemplateBuilder.pauses_game(spec)` expõe `shell.pauses_game` para o host
saber que deve pausar a simulação (hoje só o T4).

### Blocos

| Bloco | Props principais |
|---|---|
| `row` / `column` | `gap`, `blocks`, `w`, `grow` |
| `grid` | `columns` (2), `gap`, `blocks` |
| `scroll` | `height`, `gap`, `blocks` (rolagem vertical; SFX de rolagem) |
| `spacer` | `width`, `height`, `w`, `grow` (empurra o resto) |
| `rule` | `color`, `thickness`, `dashed`, `double` (filete duplo) |
| `window_frame` | `crumb`, `title`, `seal`, `params`, `footer` (`{text}` / `{seal}` / `{spacer}`), `body` |
| `paper_card` | `title`, `title_size`, `fill`, `border` (`solid`/`dashed`), `border_color`, `pad`, `gap`, `edges`, `blocks` |
| `note_card` | `title`, `body`, `width`, `fill`, `border`, `pad` (aba ainda sem dados) |
| `kpi_card` | `label`, `value`, `delta`, `tone`, `value_tone`, `size`, `delta_size`, `fill` |
| `meter_row` | `label`, `value` (0–1 ou 0–100), `text`, `tone`, `height`, `label_width`, `value_width`, `label_size`, `value_size` |
| `kv_row` | `key`, `value`, `tone`, `size`, `value_width` (líder pontilhado entre as colunas) |
| `ruled_heading` | `text`, `size` (título + filete de 2 px) |
| `stamp` | `text`, `size`, `angle`, `align` (`start`/`center`/`end`) — selo girado sem afetar o layout |
| `tag` / `tag_row` | `text`, `tone` (`neutral`/`carimbo`/`suave`); `tag_row.tags` |
| `chip_filter` | `text`, `active`, `params` |
| `search_field` | `placeholder`, `width` |
| `button` | `text`, `variant` (`paper`/`primary`/`ghost`), `params` |
| `data_table` | `columns` (`label`, `weight`, `align`), `rows` (string ou `{text, tone, strong, size, chip}`), `selected`, `page_size` (9), `page`, `sort_col`, `descending`, `footer_left` |
| `folder_tabs` | `tabs` (`label`, `blocks`), `active`, `gap`, `close` |
| `bar_chart` | `values`, `tones`, `height`, `bar_gap`, `scale_max` — placa de papel claro e moldura fina; com menos de 2 amostras desenha só a base (sem bloco escuro) |
| `line_chart` | `values`, `tone`, `height`, `autoscale` (faixa mín..máx da própria série; sem ele os valores são índice 0..1) |
| `choice_button` | `id`, `title`, `consequence`, `note_width`, `height` |
| `telegram_card` | `title`, `meta`, `fields` (`key`, `value`), `body`, `body_width`, `choice_label`, `choices`, `footer`, `footer_width`, `stamp` |
| `ranking_row` | `rank`, `name`, `ratio`, `value`, `highlight` (★ + carimbo) |
| `flag` | `code` (arquivo `assets/flags/<code>.png`), `width` (160), `height` (96) |
| `label` | `text`, `font` (`body`/`display`/`typed`), `size`, `tone`, `uppercase`, `wrap`, `wrap_width`, `align` |
| `heading_row` | `text`, `trailing`, `size` (título com complemento à direita) |

Tipografia e tons dos blocos:

- `font: "display"` → Black Ops One; `font: "typed"` → Special Elite;
  `font: "body"` (padrão) → Barlow Condensed.
- `tone`: `tinta`, `positive`/`positivo`, `negative`/`carimbo`, `warning`/`alerta`,
  `suave`/`tinta_suave`, `filete`, `barra_texto`, `barra_rotulo`, `carimbo_barra`, `none`.
- `fill`: `papel`, `claro`, `inativa`, `barra`, `none`/`transparent`.
- Tokens novos no `UiKit` para esta família: `PAPER_VEU` (véu das janelas) e a
  escala `FS_PAPER_HERO/TITLE/HEADING/VALUE/LABEL` (30/24/20/17/12).

### Como criar uma tela nova

```gdscript
var spec := UiTemplateBuilder.load_spec("ficha")   # lê data/ui/templates/ficha.json
var screen := UiTemplateBuilder.build(spec, {
	"city": "Paris",
	"population": "11,2 M",
})
screen.close_requested.connect(func() -> void: screen.queue_free())
screen.choice_selected.connect(func(id: String) -> void: print(id))
add_child(screen)
```

`UiTemplateBuilder.build(spec, overrides)` copia a spec (`duplicate(true)`), aplica `overrides`
sobre `spec.data` (sem tocar nos blocos) e devolve um
`UiTemplateBuilder.TemplateRoot` já em `PRESET_FULL_RECT`, com os sinais
`close_requested` e `choice_selected(id)`. Atalhos: `dossie()`, `registro()`,
`ficha()`, `telegrama()`, `quadro()` e `menu()` — cada um carrega a spec e
chama `build`.
Spec ausente ou inválida: `load_spec` faz `push_error` e devolve `{}`; `build({})`
produz uma moldura `window` vazia.

### Os seis templates

| # | Spec | Envelope | Blocos-chave | Quando usar |
|---|---|---|---|---|
| T1 | `data/ui/templates/dossie.json` | `window` | perfil (bandeira + `kv_row`), 4 `kpi_card`, dois `paper_card` (recursos em `meter_row` e relações) | visão geral de nação: identidade + números + relações, leitura única |
| T2 | `data/ui/templates/registro.json` | `window` | `search_field` + `chip_filter`, `data_table` paginada/ordenável, painel de seleção | listas longas (cidades, províncias) com busca, filtro e detalhe à direita |
| T3 | `data/ui/templates/ficha.json` | `side_panel` | `folder_tabs` (5 abas, `close`), `kpi_card` sem moldura, `bar_chart`, `note_card` nas abas sem dado | ficha lateral de uma entidade (cidade) com abas de pasta, sobre o mapa |
| T4 | `data/ui/templates/telegrama.json` | `telegram` (`pauses_game: true`) | `telegram_card` com DE/PARA/ASSUNTO, corpo datilografado e 3 `choice_button` | evento que interrompe o jogo e exige decisão (importar, racionar, esperar) |
| T5 | `data/ui/templates/quadro.json` | `window` | `chip_filter` de indicador/grupo, `ranking_row` com destaque, posição + `line_chart` | comparação entre nações e posição relativa; leitura de ranking |
| T6 | `data/ui/templates/menu.json` | `window` | ficha de pausa com `menu_button` (retomar, salvar/carregar desabilitados, configurações, atalhos, créditos, sair) | menu de pausa do `Esc` e sub-fichas (configurações, atalhos, créditos) |

Cada tela tem mockup estático correspondente (`T1`…`T6` em
`docs/ui/templates/`, usado como referência visual na revisão). O T2 tem quatro
specs: `registro.json` (Economia), `comercio.json` (Comércio, com
`folder_tabs` de Pedidos/Rotas/Mercado), `producao.json` (Produção) e
`populacao.json` (População); a tela de Alertas monta a spec T2 compacta em
código.

### Culturas (leitura de dado)

O dado cultural (`data/definitions/culture/`, revisado fora da UI) é lido por
`core/culture/culture_db.gd` (`class_name CultureDb`, só leitura): catálogo
(`cultures.json`, com `cultures.csv` de alternativa), composição nacional e
mistura por cidade. As colunas são lidas **pelo nome do cabeçalho** — o serviço
não presume ids — e a composição é devolvida na ordem da fonte, com `outras`
traduzido e sempre no fim. `national_fallback` e `estimate_post2022` são
declarados como estimativa (`estimate: true`), nunca exibidos como token cru.

A lista aparece no papel com `core/ui/culture_mix_view.gd`
(`class_name CultureMixView`): nome em Barlow Condensed, barra fina de 6 px na
cor da cultura e participação à direita; na composição nacional, `★` marca a
principal e `✓` as aceitas (a mistura de cidade não tem papéis). Células de
`data_table` aceitam `chip: "#rrggbb"` para o quadrado de cor ao lado do nome.

Onde: T2 População (coluna + ficha da nação e da cidade), T3 População (cartão
Culturas) e T1 Dossiê (`Cultura principal · aceitas`). Nada disso alimenta a
simulação: a UI só mostra o que a fonte publicou, e o vazio honesto
(`pop.culture.empty`) aparece quando a fonte não tem o recorte.

### Galeria e evidência

```powershell
$godot = "C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe"
& $godot --path . res://tools/ui_template_gallery.tscn -- --sizes=1920x1080,1600x900
```

`tools/ui_template_gallery.tscn` instancia o HUD real e o mapa de fundo, monta
cada template por cima e grava PNG em `docs/ui/templates/captures/<id>.png`
(+ `_<WxH>.png` fora de 1920×1080) e `layout_report.json`. A auditoria percorre
a árvore e reporta `offscreen`, `i18n_key` (rótulo com prefixo de chave em vez
de texto), `text_overflow`/`text_elided`, `scroll_needed` e `focus_hidden`.

Última execução (Godot 4.7.2-stable, 2026-11-13T01:03:57): 5 templates ×
2 resoluções × 3 idiomas = **30 auditorias, 0 problemas**, 10 PNGs gravados sem
erro. 1366×768 e 2560×1440 não foram capturados (o `stretch` do projeto é
`canvas_items`/`expand` sobre 1920×1080; a janela é proporcional).

### Ressalva

Os valores das specs de galeria (população, PIB, séries, nomes de cidade) são
**demonstração** — servem para validar layout, não são lidos da economia. As
specs usadas em jogo (Economia, Comércio, Produção, População, Política,
Estatísticas, Alertas, ficha e menu) recebem valores do resumo da economia ou
de `WorldFacts`; só os mockups da galeria são demonstrativos. `data_table` e
`folder_tabs` guardam estado de exibição (ordem, página, aba ativa), nunca
estado de jogo.

## Arquivos

- `core/ui/ui_kit.gd` — tokens, tema e biblioteca de componentes do cromo.
- `core/ui/hud.gd` — barra, barra lateral de painéis (6 telas), camada das
  folhas de papel, pilha de contexto, ficha de cidade, menu, sub-fichas e
  histórico de pedidos.
- `core/ui/city_panel.gd` — ficha de cidade (T3) com cinco abas.
- `core/ui/alerts.gd` — derivação dos alertas econômicos priorizados.
- `core/ui/world_facts.gd` — dados de cenário (nações, território, portos,
  jazidas) lidos dos JSON; usado por Política e Estatísticas.
- `core/ui/screens/*.gd` — Economia, Comércio (pedidos, rotas, mercado),
  Produção, População, Política, Estatísticas e Alertas.
- `core/ui/city_detail.gd` — painel anterior da cidade, mantido como legado e
  não usado pelo HUD.
- `core/i18n/i18n.gd` — textos em pt-BR, en e es.
- `core/ui/templates/ui_template_builder.gd` — gerador de telas a partir de
  spec JSON (envelopes, blocos de papel, `$dado` e `@chave`).
- `data/ui/templates/*.json` — specs dos seis templates (`dossie`, `registro`,
  `ficha`, `telegrama`, `quadro`, `menu`) e as variantes T2 `comercio`,
  `producao` e `populacao`.
- `tools/ui_capture.gd` / `.tscn` — captura e auditoria de layout.
- `tools/ui_template_gallery.gd` / `.tscn` — galeria dos templates
  (PNG + `layout_report.json`).
- `docs/ui/` — capturas antes/depois e métricas objetivas.
- `docs/ui/templates/` — mockups HTML `T1`…`T6` e capturas do gerador.
