# Re-âncora do frete por modal (2026-12)

Status: **decisão de jogo declarada**. Mudou só a tabela monetária de frete
(`gdextension/src/sim/blocks/logistics/freight.cpp`, `ModeSpec`); nenhum dado de
`data/definitions/` foi editado. O combustível físico (`fuel_per_ton_km`) e a
geometria/tempo dos modais ficam como estavam.

## 1. O problema medido

Antes desta rodada: caminhão `0,10`, navio `0,02`, avião `0,80` XGS/t·km
(`port_design.md` §3). Na sonda 90 d SÓ-B2B `b2bf_on90` (`G:/opengs_tmp/r6/`),
o atacado casado tinha FOB médio ~15 XGS/t e frete ~112 XGS/t: o frete era
**~88% do preço executado**. O caso extremo é o carvão doméstico (FOB-base 6
XGS/t; frete rodoviário de ~800 km a 0,10 chegava a ~80). Na prática o preço
CIF era frete, e o comprador pobre não pagava (o `blocked_cash` do B2B).

## 2. Dado real (ordem de grandeza)

| modal | referência real | US$/t·km | observação |
|---|---|---:|---|
| navio graneleiro | minério Brasil–China US$ 22–38/t em ~20.000 km (UNCTAD RMT 2025 cap. III; Breakwave/SSE 2024–2026) | 0,0011–0,0019 | granel é o piso do frete marítimo |
| navio conteiner | SCFI ~US$ 2.500/TEU em 2025 (UNCTAD RMT 2025) | ~0,01–0,02 | não é o caso do granel do jogo |
| caminhão | ~US$ 2,30/milha para ~22 t (custo operacional ATRI/BTS 2024) | ~0,065 | rodovia é ~35–60× o granel marítimo |
| avião | yield ~US$ 2,44/kg em 2025 (IATA Air Cargo Market Analysis, dez/2025) | ~0,24 | 8.000 km ≈ US$ 19,5 mil/t |

A IATA também registra a motivação do alvo: **~35% do comércio mundial em
VALOR** viaja de avião. Isso é participação de valor, não um custo por tonelada;
não é um número que se calibre no `ModeSpec`.

## 3. Escala do jogo (por que a tarifa não é o US$/t·km bruto)

O preço do jogo não é dólar. Comparando âncoras publicadas com o `goods.json`:

| bem | preço do jogo (XGS/t) | referência de mundo (2024) | US$ por XGS |
|---|---:|---|---:|
| trigo | 40 | ~US$ 250/t (FAO/World Bank) | ~6,25 |
| carvão | 6 | ~US$ 100–140/t (World Bank Pink Sheet) | ~17–23 |

Adotando a escala conservadora **~US$ 6–10 por XGS**, o dado real vira, em
XGS/t·km: navio graneleiro **0,00012–0,0003**, caminhão **0,0065–0,0104**,
avião **0,024–0,04**. É a faixa de onde a tabela nova parte.

## 4. Escolha de jogo declarada

A tabela nova (`freight.cpp`):

| modal | tarifa | frota | combustível físico | total típico (t·km) |
|---|---:|---:|---:|---:|
| caminhão | 0,0015 | 0,00003 | 0,00004 × diesel | **0,00385** |
| navio | 0,0003 | 0,000006 | 0,000003 × diesel | **0,00048** |
| avião | 0,012 | 0,000225 | 0,0002 × querosene | **0,02795** |

Diesel = 58,00 e querosene = 78,61 XGS/t (base do `goods.json`).

Desvios do dado bruto, todos **declarados**:

1. **Navio** ficou em 0,00048/t·km (≈1,6–4× o real-escalado 0,00012–0,0003),
   para o granel marítimo cair na faixa de 5–15% do valor na rota típica.
2. **Caminhão** ficou em 0,00385/t·km (≈1,7–2,7× **abaixo** do real-escalado
   0,0065–0,0104). É a compressão pedida pelo dono: com a razão real
   caminhão/navio (~35–60×), nenhum trecho doméstico curto seria mais barato
   que importar. O jogo comprime a razão para ~8× (sem combustível) para o
   mercado doméstico existir.
3. **Avião** ficou em 0,02795/t·km (≈0,7–1,2× o real-escalado 0,024–0,04):
   viável para bens de alto valor do jogo, caro para granel.
4. **Combustível físico não foi escalado.** `fuel_per_ton_km` continua o
   coeficiente da F4 (ordem física: caminhão 0,00004, navio 0,000003, avião
   0,0002 t/t·km). Ele é ~50% do frete novo — é o canal que deixa o frete
   subir em guerra/escassez de diesel/querosene sem inflar o mundo calmo.
   O `fleet_cost_per_ton_km` (monetário) foi re-ancorado junto e segue ~2–5%
   da tarifa.

## 5. Alvos funcionais (checagem aritmética)

Rota típica: 8.000 km em linha reta.

| carga | FOB (XGS/t) | frete marítimo (XGS/t) | frete/valor |
|---|---:|---:|---:|
| trigo | 40 | 3,84 (não-comida) / 2,40 (comida, só tarifa) | 9,6% / 6,0% |
| ferro | 60 | 3,84 | 6,4% |
| média B2B (`b2bf_on90`) | ~15 | 3,84 | 25,6% |
| carvão | 6 | 3,84 | 64% |

- **Granel marítimo**: trigo/ferro ficam em 5–15% (o alvo). O carvão, de valor
  quase nulo, continua pesado — é uma limitação do bem, não da tarifa.
- **Doméstico curto × importar**: 500 km de caminhão = 1,93 XGS/t; importar
  8.000 km de navio + 2×200 km de caminhão nos portos = 3,84 + 1,54 = 5,38.
  O doméstico curto é ~2,8× mais barato. Em 1.000 km o caminhão já custa 3,85
  e o import continua 5,38.
- **Aéreo**: 8.000 km = 223,6 XGS/t. Componentes eletrônicos (4.851,56) =
  4,6%; chips (15.234,86) = 1,5%; computador (46.741,32) = 0,5%; remédios
  (135,94) = 164% — no dado do jogo o avião só fecha acima de ~1.500 XGS/t.
- **Teto para guerra/escassez**: com o combustível em ~50% do frete, dobrar o
  diesel sobe o frete marítimo ~1,6× e o rodoviário ~1,6×. Não há multiplicador
  de guerra novo; o canal físico existente é a alavanca.

## 5b. Medido (10 d, 08/12/2026, DLL debug do HEAD desta rodada)

- Sonda **default** (`G:/opengs_tmp/r6/fr_on10.json`, `--days=10 --r5-diag`):
  `trajectory_sha256=626b1331772d9e3237243268be268155a298fde24d2afb92749db9de403fb06b`
  (**novo** vs o pin `8d896ff8`), drift **−0,004241** (máx. diário 0,004366),
  comida v2 **0/179** (média/mediana 1,000), 0 falências, 0 violações,
  0 travados, dinheiro 6.554.542.411 → 6.526.744.150.
- Sonda **10 d com `--b2b=1 --r3-diag`** (`fr_b2b10.json`) para o split
  FOB/frete executado:

| trecho | FOB/t | frete/t | frete/valor |
|---|---:|---:|---:|
| doméstico (`matched_national`, caminhão) | 10,91 | 4,01 | **26,9%** |
| mundial (`matched_world`, navio + caminhão de porta) | 7,75 | 2,01 | **20,6%** |
| total | — | — | **25,8%** (era ~88%) |

O agregado fica acima de 15% porque o volume é dominado por carvão
(129.814 t, 39,6%) e enxofre (18.819 t, 23,3%), bens de valor quase nulo. Nos
bens de granel típicos o alvo aparece: bauxita 12,7%, madeira 10,9%, petróleo
9,9%, algodão 9,3%, gás 4,8%, ferro 2,9%. Bens de alto valor: componentes
eletrônicos 0,1%, remédios 4,4%, diamante 0,1%. **Nenhuma perna aérea** foi
emitida (ver §6).

## 6. Limite honesto: o avião não é emitido hoje

O modo aéreo da F1 (`b51226ee`, `transport.json` + `air_route_allowed`) **não
está no HEAD**: `TransportMode::Plane` não é criado em nenhum caminho de
comércio. O `ModeSpec` do avião é a tarifa que valerá quando o embarque aéreo
voltar; não há perna aérea para medir no digest. A meta de "aviões
transportando" é de gameplay/código (reintroduzir a seleção por valor), não de
tarifa. Não inventar participação aérea: o 35% da IATA é a motivação do alvo.

## 7. Como medir (o que o digest publica)

A sonda `tools/c1_world_ai_365.gd` com `--b2b=1` publica, por produto,
`b2b.matched_fob`, `b2b.matched_freight` e `b2b.freight_share`
(`status_cache.cpp`). `matched_national` é o trecho doméstico (caminhão);
`matched_world` é o marítimo + caminhões de porta. O `trade_orders` do status
traz `legs[]` com `mode`/`distance_km`/`cost` para o último tick, quando houver
ordens. O hash da trajetória do 10 d muda em relação ao pin `8d896ff8` porque
o frete entra no preço CIF e nas decisões.

## 8. Fontes

- UNCTAD, *Review of Maritime Transport 2025*, cap. III — freight rates
  (https://unctad.org/system/files/official-document/rmt2025ch3_en.pdf).
- Breakwave Advisors, *Brazilian iron ore flows to China* (2024): Capesize
  US$ 28/t; SSE freight index: Tubarão–Qingdao US$ 35,42/t.
- IATA, *Air Cargo Market Analysis, December 2025* — yield ~US$ 2,44/kg;
  IATA, *Value of Air Cargo* — ~35% do comércio mundial em valor.
- ATRI/BTS (2024), custo operacional rodoviário ~US$ 2,30/milha para ~22 t
  (ordem de grandeza; não é um dado do jogo).
- World Bank Pink Sheet / FAO (2024) — trigo ~US$ 250/t e carvão
  ~US$ 100–140/t, usados só para a escala US$/XGS.

## 9. Reprodução

```powershell
$godot = "C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe"
& $godot --headless --path . --script res://tools/economy_integration_test.gd
& $godot --headless --path . --script res://tools/economy_ai_test.gd
& $godot --headless --path . --script res://tools/population_demo_test.gd
```

Sondas: `G:/opengs_tmp/r6/fr_on10.json` (default) e o combinado de 90 d
`--b2b=1 --power-fuel=1 --power-building=1` (`pwfinal_on90.json`).
