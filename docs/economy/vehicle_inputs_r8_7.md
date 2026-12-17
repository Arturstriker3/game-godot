# R8.7 — Destravar os insumos da produção de veículos (desenho)

**Estado:** DESENHO (zero código, sem commit). **Data:** 17/12/2026.
**Repo:** `G:/projetos/opengs-game`, branch `main`, HEAD `20711733` (merge R8.6).
**Escopo:** documentar o gargalo pós-semente do R8.6 (`docs/economy/vehicle_seed.md`),
propor opções de desenho e critérios de aceite para a leva R8.7.
**Regra de honestidade (10.1-E):** o que foi lido em dado/código está marcado como
*verificado* (arquivo/função/linha ou sonda); o que é proposta está marcado como
*proposta declarada* (`declared:balancing`). Onde o dado não existe, a ausência é declarada.

Fontes principais (temporárias, em `G:/opengs_tmp/r8/`): `vseed_on90.json` (gate R8.6 ON
com `rework.vehicle_seed` + 4 flags de frota), `r85c_on90.json` (gate R8.5 iteração 3 ON
sem `vehicle_seed`, mesmas 4 flags de frota), `vseed_on90_trace.jsonl`,
`vseed_off10.json` (OFF 10 d). Definições: `data/definitions/economy/{recipes,goods,
bootstrap_industry,goods_production_2026,rework}.json` e
`data/definitions/energy/power_intensity_2026.json`.

---

## 1. Diagnóstico

### 1.1 O que cada métrica mede (para não confundir canais)

| Métrica (arquivo → chave) | Definição verificada no código | Consequência para a leitura |
|---|---|---|
| `b2b.demand_t` (sonda, dia 90) | `city_input_demand()`: soma de `building.capacity * building.output_scale * input_qty / yield` por cidade × produto (`gdextension/src/sim/blocks/market/trade.cpp:16-43`). **É demanda de CAPACIDADE NOMINAL, não produção realizada.** | A semente de 20 t/d de `truck` adiciona 20 t/d a **cada** insumo direto (chassis/engine/tires/batteries), mesmo que a planta produza 0. |
| `b2b.posted_t` (d90) | Soma de `room = min(flow, gap)` dos compradores por produto (`b2b.cpp:579-602`): o pedido de contrato efetivamente postado. | Pedido alto não significa oferta. |
| `b2b.matched_national_t` + `matched_world_t` (d90) | Quantidade efetivamente casada no contrato B2B do dia (`b2b.cpp:984` e afins). | É o fluxo **inter-cidade** que passou pelo contrato; consumo local na mesma cidade não aparece aqui. |
| `b2b` no d90 × `r3_diag[i].coverage` | O bloco `b2b` é o retrato do **dia final** do contrato; `r3_diag.coverage` é a camada **spot** anotada durante o dia (`economy_sim.cpp:3902-3923`; `national.cpp`/`world.cpp`). | Não são a mesma grandeza; **não misturar** (ex.: `tires` d90 contrato casado 0,5155 t/d; spot casado 0,2251 t/d). |
| Proxy de produção `power.by_building.products[g] / mwh_per_t[g]` | `power.by_building.products` é o MWh/dia físico realizado por produto (`economy_sim.cpp:7640-7703`); `power_intensity_2026.json` dá `mwh_per_t` por produto. | Proxy de t/dia produzido no d90. Onde `mwh_per_t` é `null/absent` (ex.: `wires`, `naval_hull`, `fuselage`, `electrical_material`, `steel_structure`, `hardware`, `special_alloy`, `carbon_fiber`), **não há proxy** — ausência declarada. |
| `fleet_acquisition_diag` / `vseed_on90_trace.jsonl` | Comprados/baixas acumulados e por janela de 10 d. | Base do cálculo de renovação. |

> **Correção importante sobre "pedido" por planta:** como `demand_t` é por capacidade
> nominal, o pedido das plantas semeadas pode ser calculado exatamente como
> `capacidade_semeada × qtd_da_receita`. O "recebido" não existe por planta no JSON
> do gate (só por modal via `goods_diag` e realizado/baixas). Por isso a tabela 1.4 usa
> `output_avg30` por modal como consumo realizado (receita 1:1, `yield 1.0` ⇒ consumo
> = output) e o proxy de produção da cadeia para explicar a restrição de oferta.

### 1.2 Pedido nominal das plantas semeadas (R8.6) — direto

Capacidades semeadas (D-158, `vehicle_seed.cpp` / `vehicle_seed.md §9`): finais
`truck` 20,0 t/d; `cargo_ship` 4,0; `cargo_plane` 1,0; companheiras
`naval_hull` 4,0; `steel_structure` 4,0; `hardware` 4,0; `fuselage` 1,0;
`special_alloy` 1,0; `carbon_fiber` 1,0; `electrical_material` 5,0 t/d.

Receitas verificadas em `data/definitions/economy/recipes.json` (todas 1:1, yield 1):
`truck ← chassis + engine + tires + batteries`; `cargo_ship ← naval_hull + engine +
electronic_components + electrical_material + sensors`; `cargo_plane ← fuselage +
engine + electronic_components + electrical_material + sensors`. O `engine` usa a
receita `engine_a` por ordem de desempate do `chosen_recipe` (todas as receitas de
`engine` têm soma de qty/yield = 4; `engine_a` vem antes de `engine_b` — usa
`cast_parts`, não `aluminum_ingot`); `wires` usa `wires_a` (`copper_ingot`).

| Insumo (direto das plantas semeadas) | Necessidade nominal da semente (t/d) | Demandada total d90 (`b2b.demand_t`) | Parte da demanda d90 (%) | Postado d90 | Casado d90 (nac + mun) | Casado/demanda (%) |
|---|---:|---:|---:|---:|---:|---:|
| `tires` | 20,00 (truck) | 57,624 | 34,7% | 57,365 | 0,3749 + 0,1405 = **0,5155** | **0,89%** |
| `chassis` | 20,00 (truck) | 57,624 | 34,7% | 13,708 | 6,4188 + 5,5600 = **11,9788** | 20,79% |
| `engine` | 25,00 (20 truck + 4 ship + 1 plane) | 66,015 | 37,9% | 19,075 | 9,9483 + 6,9324 = **16,8808** | 25,57% |
| `batteries` | 20,00 (truck) | 82,128 | 24,4% | 12,975 | 9,8689 + 3,1048 = **12,9736** | 15,80% |
| `naval_hull` | 4,00 (ship) | 5,072 | 78,9% | 0,495 | 0 + 0,4950 = **0,4950** | 9,76% |
| `fuselage` | 1,00 (plane) | 3,319 | 30,1% | 3,319 | **0** | **0%** |
| `electrical_material` | 5,00 (4 ship + 1 plane) | 8,391 | 59,6% | **0** | **0** | **0%** |
| `electronic_components` | 10,00 (5 ship/plane + 5 do elo `electrical_material`) | 123,918 | 8,1% | 119,529 | 7,8453 + 7,4567 = **15,3020** | 12,35% |
| `sensors` | 5,00 (ship + plane) | 8,428 | 59,3% | 8,198 | 1,0862 + 5,2897 = **6,3759** | 75,65% |
| `steel_structure` (companheira) | 4,00 (naval_hull) | 3,935 | ~102% | **0** | **0** | **0%** |
| `hardware` (companheira) | 4,00 (steel_structure) | 3,921 | ~102% | **0** | **0** | **0%** |
| `special_alloy` (companheira) | 1,00 (fuselage) | 0,985 | ~102% | 0,002 | 0,0000 + 0,0020 = **0,0020** | 0,20% |
| `carbon_fiber` (companheira) | 1,00 (fuselage) | 0,985 | ~102% | 0,197 | 0,0000 + 0,1973 = **0,1973** | 20,04% |
| `steel` (companheiras: naval_hull 4 + steel_structure 4 + special_alloy 1) | 9,00 | 161,055 | 5,6% | 63,409 | 39,7199 + 8,2774 = **47,9973** | 29,80% |
| `iron_ingot` (hardware 4) | 4,00 | 263,318 | 1,5% | 40,311 | 39,5229 + 0,3354 = **39,8583** | 15,14% |
| `aluminum_ingot` (fuselage 1) | 1,00 | 5.834,168 | <0,1% | 5.834,039 | 0,0811 + 0,0000 = **0,0811** | **0,00%** |
| `tungsten_ingot` (special_alloy 1) | 1,00 | 15,130 | 6,6% | 4,323 | 2,1356 + 1,1358 = **3,2714** | 21,62% |
| `plastic` (carbon_fiber 1 + electrical_material 5) | 6,00 | 23.918,063 | <0,1% | 10.535,810 | 1.234,77 + 642,51 = **1.877,28** | 7,85% |
| `chemicals` (carbon_fiber 1) | 1,00 | 33.073,587 | <0,1% | 11.151,560 | 2.207,84 + 1.407,17 = **3.615,00** | 10,93% |
| `coal` (carbon_fiber 1) | 1,00 | 1.738.822,251 | <0,1% | 1.484.419,491 | 302.425,33 + 88.604,10 = **391.029,43** | 22,49% |
| `wires` (electrical_material 5) | 5,00 (— ver 1.3: +25 do engine) | 99,126 | 5,0% (30/99 = 30,3%) | 99,068 | 0,6488 + 0,3068 = **0,9557** | **0,96%** |

Fonte: `vseed_on90.json → b2b` (campos `demand_t`, `posted_t`,
`matched_national_t`, `matched_world_t`), calculado por script; demanda total e
casado também conferem com o §10 de `vehicle_seed.md`. Valores "~102%" são
`demanda < capacidade semeada` porque a demanda usa `capacity * output_scale`
(`output_scale` < 1 em parte das plantas no d90).

### 1.3 Demanda derivada da cadeia existente (não semeada) para alimentar o pedido acima

As receitas 1:1 cascateiam. O pedido nominal das plantas semeadas puxa, nas cadeias
já existentes (semeadas pelo fecho de `car` ou bootstrap), pelo menos:

| Cadeia | Insumo derivado (1º nível) | Necessidade derivada (t/d) | Demanda total d90 | Necessidade / demanda d90 | Casado d90 | Casado/demanda |
|---|---|---:|---:|---:|---:|---:|
| `tires` (20) ← `rubber` + `synthetic_fabric` | `rubber` | 20,00 | 31,501 | 63,5% | 3,2516 | 10,32% |
| | `synthetic_fabric` | 20,00 | 202,190 | 9,9% | 35,5619 | 17,59% |
| `chassis` (20) ← `steel_sheet` + `mechanical_parts` | `steel_sheet` | 20,00 | 126,523 | 15,8% | 13,6408 | 10,78% |
| | `mechanical_parts` | 20,00 | 58,476 | 34,2% | 0,9348 | 1,60% |
| `engine` (25) ← `steel` + `mechanical_parts` + `wires` + `cast_parts` | `mechanical_parts` | 25,00 (total **45,00**) | 58,476 | **77,0%** | 0,9348 | 1,60% |
| | `wires` | 25,00 (total **30,00** com electrical_material) | 99,126 | **30,3%** | 0,9557 | 0,96% |
| | `cast_parts` | 25,00 | 30,638 | **81,6%** | 9,3988 | 30,68% |
| | `steel` | 25,00 (total **34,00** com 9 das companheiras) | 161,055 | 21,1% | 47,9973 | 29,80% |
| `batteries` (20) ← `lead_ingot` + `chemicals` | `lead_ingot` | 20,00 | 43,216 | 46,3% | 7,7393 | 17,91% |
| | `chemicals` | 20,00 (+1 carbon_fiber) | 33.073,587 | 0,06% | 3.615,00 | 10,93% |
| `sensors` (5) ← `microchips` + `processed_rare_earths` | `microchips` | 5,00 | 29,843 | 16,8% | 0,1991 | 0,67% |
| | `processed_rare_earths` | 5,00 | 121,211 | 4,1% | 18,3236 | 15,12% |
| `electronic_components` (10) ← `copper_ingot` + `plastic` + `gold_bar` | `copper_ingot` | 10,00 (+5 de wires = **15,00**) | 170,299 | 8,8% | 9,2928 | 5,46% |
| | `gold_bar` | 10,00 | 138,991 | 7,2% | 32,7850 | 23,59% |
| `wires` (30) ← `copper_ingot` | `copper_ingot` | ver acima (15,00) | 170,299 | 8,8% | 9,2928 | 5,46% |

Fonte: `recipes.json` + `vseed_on90.json → b2b`; o proxy de produção abaixo ajuda a
ver o que está fisicamente limitado. Recursão adicional (para referência):
`rubber ← oil 1 + refined_sulfur 1` (20 t/d de rubber = 20 de oil + 20 de
refined_sulfur); `synthetic_fabric ← plastic 1 + chemicals 1` (20 + 20);
`chemicals ← oil 1 + refined_sulfur 1`; `cast_parts ← iron_ingot 1 + coal 1`.

### 1.4 Pedido × recebido por modal no gate 90 d ON

O "recebido" por modal é medido pelo output realizado (`goods_diag`), pois cada
unidade de veículo consome 1 t de cada insumo 1:1. `realized_over_capacity_avg30`
é a métrica do §10 do `vehicle_seed.md` (sobre a capacidade avg30, que inclui
plantas da IA além da semente).

| Modal | Capacidade semeada (t/d) | Capacidade avg30 d90 (inclui IA) | Output avg30 d90 (t/d) | Output avg30 de plantas semeadas (t/d) | `realized_over_capacity_avg30` | Output / semente (%) | Output mensal d1–30 / d31–60 / d61–90 (t) |
|---|---:|---:|---:|---:|---:|---:|---|
| `truck` | 20,00 | 23,1887 | 0,3368 | **0,2662** (BRA 0,0722 + IND 0,0658 + MEX 0,1023 + USA 0,0259; CHN/JPN/DEU/KOR ~0; IA DOM 0,0706 + ZMB 0,00005) | **1,45%** | **1,33%** | 248,0600 / 22,0814 / 10,1051 |
| `cargo_ship` | 4,00 | 5,0833 | 1,2545 (CHN 0,4079 + KOR 0,6097 + JPN 0,2369; todos semeados) | **1,2545** | **24,68%** | **31,36%** | 8,1734 / 14,9704 / 37,6357 |
| `cargo_plane` | 1,00 | 2,8312 | 0,0184 (USA 0,0163 + BRA 0,0021; FRA ~7,6e-14; DEU/CAN 0) | **0,0184** | **0,65%** | **1,84%** | 3,4886 / 0,4128 / 0,5514 |

Fonte: `vseed_on90.json → goods_diag.{truck,cargo_ship,cargo_plane}` (`daily`,
`capacity_avg30_by_nation`, `output_avg30_by_nation`, `realized_over_capacity_avg30`).
Leitura:

- **`truck` recebeu ~1,3% do que pediu nominalmente** (0,2662 t/d de cada um dos
  4 insumos contra 20 t/d de pedido nominal). O burst d1–d9 (output 19,18 t/d no
  d1, ~95–99% da capacidade; soma m1 248,06 t) foi **saque do estoque de abertura**,
  não regime: em d61–90 o output mensal caiu para 10,11 t (0,337 t/d), e o dia 90
  fechou com `output_units = 0`.
- **`cargo_ship` é o melhor modal**, mas ainda em ~25% da capacidade (31,4% da
  semente de 4 t/d); d90 `output_units = 0,5047`.
- **`cargo_plane` está praticamente parado** (0,0184 t/d; 0 no dia 90).
- `cargo_ship` e `cargo_plane` sofreram poucas baixas/entregas de insumo porque a
  maior parte das plantas companheiras (fuselage/special_alloy/carbon_fiber/
  electrical_material) não tem proxy de produção (intensidade ausente) — a
  ausência do dado é declarada; o que existe é o realizado e o casado B2B.

### 1.5 Por que a oferta não cresce — causas verificadas no código e nos dados

#### (1) O pedido B2B é de capacidade nominal e o vendedor reserva `city_demand` de capacidade

O `city_input_demand()` calcula `capacidade nominal × output_scale × insumo da receita`
(`trade.cpp:16-43`). O vendedor do contrato B2B só oferta

```
sellable = max(0, market.stock − max(0, city_demand[offset]))
```

(`b2b.cpp:610-612`, repetido em `b2b.cpp:748-750`). Ou seja: **o estoque da cidade
produtora é reservado contra a demanda nominal de capacidade de TODOS os
consumidores daquela cidade**, e não contra a produção real. Isso cria um
travamento estrutural:

- `tires` no d90: demanda 57,624 t/d (20 da semente de `truck` + 37,624 de
  carro/tractor/spare_parts — `recipes.json` lista `tractor`, `spare_parts`,
  `truck`, `car` como consumidores de `tires`), postado 57,365, **casado 0,5155**
  (0,89%). O ON subiu a demanda de pneus em +7,1609 t/d (+14,2% vs OFF: 50,4628 →
  57,6237) e o postado em +11,8264 (+26,0%: 45,5382 → 57,3646), mas o casado caiu
  de 1,6892 para 0,5155 t/d (−69,5%) e o preço subiu +25,6% (109,06 → 136,97).
  É o padrão de **estoque vendável esgotado**, não de falta de pedido.
- O mesmo se aplica a qualquer insumo intermediário cuja cidade produtora tenha
  demanda nominal alta de outros consumidores: `wires` casado 0,956 para demanda
  99,126 (0,96%); `mechanical_parts` 0,935 para 58,476 (1,60%); `aluminum_ingot`
  0,081 para 5.834,168 (0,00%); `fuselage` 0 para 3,319 (0%); `electrical_material`
  0 para 8,391 (0%). Em vários o casado é um resíduo de estoque, não fluxo de
  oferta, porque `stock` raramente excede `city_demand` (capacidade nominal).

#### (2) Onde está a produção mundial dos insumos e qual o tamanho relativo

Não existe dataset setorial de pneus/borracha/etc. no repositório: `bootstrap_industry.json`
tem 24 bens e **nenhum** é `tires`/`chassis`/`engine`/`batteries`/`rubber`/etc.
(`bootstrap_industry.json` → `goods[]` verificado). O que existe no dia 0 é:

- `seed_goods_day0` semeia `car` (uma das 16 categorias de
  `goods_production_2026.json`, nível **luxo** ⇒ `seed_fraction = 0,10`; `goods_seed.cpp:193`
  e `kLevels` no mesmo arquivo) e, pelo fecho transitivo (`add_need`,
  `goods_seed.cpp:137-195`), semeia na **mesma cidade** os inputs de `car`:
  `chassis`, `engine`, `tires`, `batteries`, `steel_sheet`, `plastic_parts` e a
  cadeia abaixo (`rubber`, `synthetic_fabric`, `lead_ingot`, `chemicals`, `steel`,
  `mechanical_parts`, `wires`, `cast_parts`, ...). Os top produtores de `car` no
  dado (`goods_production_2026.json → car.nations`, share): CHN 35,31%, DEU 12,19%,
  JPN 8,94%, USA 7,29%, KOR 5,80%, MEX 4,06%, IND 2,85%, BRA 1,93% (top 8).
- Portanto, no dia 0, a capacidade de `tires`/`chassis`/`engine`/`batteries` é a
  **capacidade que o seed de `car` (10% do alvo de luxo) puxa**, não a produção
  mundial de 2026 desses bens. A semente de veículos (R8.6) adicionou +20/+4/+1 t/d
  de capacidade de veículos, mas **não** adicionou capacidade de `tires` nem da
  cadeia.

Proxies de produção d90 (MWh / `mwh_per_t`, `power.by_building.products` ON × OFF):

| Insumo | `mwh_per_t` (status) | Produção proxy ON d90 (t/d) | Produção proxy OFF d90 (t/d) | Δ ON×OFF | Produção ON / demanda d90 |
|---|---:|---:|---:|---:|---:|
| `tires` | 0,5 (`inherited`) | **10,79** | 11,34 | −4,9% | 18,7% |
| `rubber` | 0,8 (`inherited`) | **10,67** | 11,29 | −5,5% | 33,9% |
| `synthetic_fabric` | 1,0 (`published`) | 28,81 | 30,43 | −5,3% | 14,2% |
| `chassis` | 0,5 (`published`) | 22,85 | 23,03 | −0,8% | 39,7% |
| `engine` | 0,5 (`published`) | 21,31 | 20,99 | +1,5% | 32,3% |
| `batteries` | 2,0 (`inherited`) | 26,77 | 29,31 | −8,7% | 32,6% |
| `electronic_components` | 2,0 (`inherited`) | 78,86 | 86,57 | −8,9% | 63,6% |
| `sensors` | 2,0 (`inherited`) | **0,50** | 0,20 | +147,7% | **5,9%** |
| `steel` | 0,5 (`published`) | 142,48 | 140,82 | +1,2% | 88,5% |
| `steel_sheet` | 0,6 (`published`) | 87,22 | 85,65 | +1,8% | 68,9% |
| `mechanical_parts` | 0,5 (`inherited`) | 56,18 | 55,05 | +2,1% | 96,1% |
| `cast_parts` | 0,6 (`inherited`) | 22,29 | 22,26 | +0,2% | 72,8% |
| `lead_ingot` | 0,5 (`inherited`) | 34,58 | 36,94 | −6,4% | 80,0% |
| `copper_ingot` | 0,5 (`published`) | 136,81 | 135,58 | +0,9% | 80,3% |
| `aluminum_ingot` | 15 (`published`) | 2.143,92 | 2.179,02 | −1,6% | 36,7% |
| `tungsten_ingot` | 1,0 (`inherited`) | 13,75 | 13,61 | +1,0% | 90,9% |
| `refined_sulfur` | 0,5 (`inherited`) | 5.314,26 | 3.819,91 | +39,1% | 62,9% |
| `processed_rare_earths` | 1,0 (`inherited`) | 63,51 | 62,76 | +1,2% | 52,4% |
| `microchips` | 7830 (`derived`) | 7,31 | 6,99 | +4,5% | 24,5% |
| `wires` | **ausente** | — (n/d) | — (n/d) | — | — |
| `naval_hull` / `steel_structure` / `hardware` / `fuselage` / `special_alloy` / `carbon_fiber` / `electrical_material` | **ausente** | — (n/d) | — (n/d) | — | — |
| `oil` | **ausente** | — (n/d) | — (n/d) | — | — |

Leituras verificadas:

- `tires` produz **10,79 t/d** e `rubber` **10,67 t/d** (receita 1:1) — os dois
  estão praticamente colados; `synthetic_fabric` produz 28,81 t/d. O primeiro
  elo que limita pneus é **`rubber`** (a produção de pneus não consegue passar de
  ~10,7 t/d sem mais borracha), ainda que `oil`/`refined_sulfur` tenham produção
  agregada muito maior (refined_sulfur 5.314 t/d), porque a distribuição/B2B
  local é limitada (e `refined_sulfur` já está em 62,9% da demanda nominal).
- `chassis`/`engine`/`batteries` produzem ~22–27 t/d contra demanda nominal de
  57,6–82,1 t/d (~32–40%): a semente de `truck` (20 t/d) mais que dobrou a pressão
  nominal sobre uma oferta dimensionada para o seed de `car`.
- `sensors` tem proxy de produção **0,50 t/d** contra demanda 8,43 t/d (5,9%) e o
  preço médio de contrato subiu +17,6% (4.062 → 4.778) — limita navio e avião.
- `mechanical_parts` e `cast_parts` (do `engine`/`chassis`) têm demanda derivada
  da semente de 77% e 82% da demanda nominal total; `wires` tem 30,3% da demanda
  nominal e casado de 0,96%.

**Onde a produção está (verificado em `r3_diag_final`):**

| Insumo | Top exportadores 90 d (`export_qty`, t) | Top comércio doméstico 90 d (`national_qty`, t) | Saldo nacional d90 (`national_balance`, t/d) ON |
|---|---|---|---|
| `tires` | JPN 28,0; CHN 16,6; KOR 15,1; USA 12,0; MEX 9,0; ESP 7,3; ITA 6,5; SWE 5,6 | CHN 228,8; USA 120,3; DEU 111,5; JPN 103,3; MEX 66,8; IND 53,2; BRA 39,4; KOR 38,5 | soma **−27,16**; défices USA −15,15, MEX −6,23, BRA −4,42, FRA −0,69, NED −0,23; único superávit relevante VEN +0,19 |
| `chassis` | JPN 149,2; KOR 129,4; SYR 57,6; IND 48,7; MEX 35,0; CHN 32,6 | JPN 253,1; CHN 187,9; MEX 142,5; DEU 120,3; USA 104,7; KOR 97,8; IND 76,5; BRA 39,4 | soma +397,09; positivos CHN +305,12, USA +54,07, IDN +11,16 |
| `engine` | JPN 77,9; KOR 58,9; DEU 48,6; CHN 31,1 | CHN 322,0; JPN 157,3; DEU 141,0; USA 64,1; KOR 52,8; MEX 40,5 | soma +206,95; CHN +107,77, DEU +60,66, USA +25,35 |
| `batteries` | KOR 122,7; JPN 116,8; SYR 66,2; CHN 63,1; IND 40,7 | JPN 254,1; MEX 221,4; KOR 177,0; IND 143,1; DEU 86,2 | soma +890,64; CHN +656,66, USA +130,98 |
| `wires` | KOR 26,2; TUR 14,9; ITA 10,6; CZE 8,9; THA 7,4 | CHN 40,6; DEU 24,7; USA 16,7; JPN 16,4 | soma **−162,73**; CHN −132,96, ITA −6,49, IND −4,77 |
| `rubber` | IND 12,7; MEX 11,6; JPN 9,6; BRA 6,6; CHN 2,6 | MEX 60,6; CHN 60,2; IND 50,6; DEU 36,6; USA 28,1 | soma **−42,83**; CHN −30,65, USA −5,76, MEX −1,32 |
| `electronic_components` | CHN 350,3; JPN 207,2; TWN 126,5; KOR 36,6; THA 35,0 | — | soma **−203,58**; CHN −140,47, DEU −13,96, USA −13,26 |
| `sensors` | CHN 41,4; USA 22,6; JPN 20,2; KOR 15,1; DEU 11,5; FRA 7,1 | — | soma −2,15; IDN −1,96, JPN −1,07, DEU −0,27, CAN −0,10 |

Fonte: `vseed_on90.json → r3_diag_final.{export_qty,national_qty,national_balance}`
(cálculo por script; ausência de chave = 0). Observação honesta: `national_balance`
é saldo do topo do dia por nação (como usado no §10 do `vehicle_seed.md` para
`tires`), não um fluxo de produção; exportações domésticas (90 d) e saldo ajudam a
localizar os polos, mas **não** há no gate lista de capacidade instalada por
cidade/produto.

#### (3) A IA não está expandindo os insumos o suficiente (sinais e gates)

**O sinal de demanda da R8.5 chega ao `potential_demand` dos insumos**, sim.
Verificado em `gdextension/src/sim/potential_demand.cpp`:

- `potential_demand_for_city` faz a âncora final (que inclui o sinal da frota,
  `fleet_replacement_city_anchor`) e propaga para trás até
  `kMaxPotentialDepth = 8` níveis, multiplicando por `input_qty / yield` e pelo
  `discount` (`potential_discount = 0,5` default; `ai_brain.cpp:236-243`;
  `rework.json`/sonda: `potential_demand.enabled=1, discount=0.5, cap=1.0,
  recompute_days=30`). Logo: `tires` recebe 0,5× a âncora de `truck` + 0,5× a de
  `car` (se houver), `rubber` recebe 0,5× isso = 0,25×, e assim por diante.
- `apply_potential_floor` (`ai_view.cpp:42-137`) soma o gap `potential − desired`
  em `desired` e `shortage` de **todos** os produtos na view da IA
  (`ai_view.cpp:80`), mas o `real_gap` do grupo (`ai_group.cpp:1098-1104`) só vê
  como "demanda real" `real_shortage/real_desired`, e o sinal da frota é somado a
  `real_shortage/real_desired` **somente para os 3 bens de veículo**
  (`ai_view.cpp:108-116`).
- A expansão de planta existente (`industry_investment_monthly`,
  `industry_investment.cpp`) lê `fleet_anchor` **somente** para o produto
  (`building.output_product`), com `fleet_anchor_qty = fleet_anchor[product]` e
  `effective_shortage = market.shortage + fleet_anchor_qty` apenas se
  `fleet_anchor_qty > 0` (`industry_investment.cpp:1076-1088`). Para `tires`/
  `chassis`/`engine`/`batteries`/etc., `fleet_anchor_qty == 0` ⇒ a expansão usa
  só `market.shortage`/`desired` reais, **sem** o potencial propagado.
- O planejamento de produção (`production_day.cpp:916-935`) também só usa a
  âncora da frota para `truck`/`cargo_ship`/`cargo_plane`; os insumos seguem
  `sold_prev` (vendas passadas do mercado), não a demanda futura dos veículos.

**Conclusão do item (3):** o sinal R8.5 **alcança o `potential_demand`/piso da
view** dos bens intermediários (existe propagação a 8 níveis com desconto 0,5),
mas **não alcança** as três decisões que mudariam a oferta de insumos no curto
prazo: (i) expansão de plantas existentes (`industry_investment`), (ii) alvo de
produção (`production_day`) e (iii) `real_gap` de novos candidatos do grupo
(valendo só para os 3 veículos). Além disso, os gates econômicos do grupo são
duros: em 90 d, `ai_brain` registra 2.821 tentativas privadas, 906 rejeitadas
(32,1%), 131 investimentos (24 privados + 107 grupos); `group_attempts =
4.814.347`, `group_rejected = 2.417.122`, com reprovações por gate
`b = 1.020.215` (saldo mínimo < −crédito), `c = 667.633` (saldo final < −crédito
ou operação final negativa), `cap_max = 604.390` (capacidade máxima < 0,5),
`d = 124.884` (trough/escada de hibernação), `a/e ≈ 0`; `risk_rejected =
1.606.806`, `exposure_rejected = 1.148.983`, `herd_rejected = 457.823`
(`vseed_on90.json → ai_brain`, `gate_counts` em `economy_sim.cpp:13079-13096`;
ordem dos gates em `ai_brain.cpp:475-493`). `herd.max_new_capacity_share_30d =
0,25` e `herd.max_new_plants_per_good_30d = 3` limitam o crescimento a +25% de
capacidade por bem a cada 30 d, mesmo quando o forecast passa. E a expansão
industrial de planta existente exige margem EMA ≥ 6%, `unmet ≥ 8%`, ≥ 30
observações (`kIndustryInvestmentMinObs = 30`), insumo local OU importável, e
orçamento mensal = 60% do lucro positivo do mês (`sim_constants.h:504-515`;
`investment_industry.h:59-81`; `industry_investment.cpp:1050-1190`).

**Síntese do diagnóstico:** a semente R8.6 entregou capacidade de veículo
(20/4/1 t/d) mas o **pedido nominal** dos veículos caiu sobre uma cadeia
dimensionada para o seed de `car` (10% do luxo). O estoque vendável dos insumos é
reservado contra a demanda nominal da própria cidade (`sellable = stock −
city_demand`), o que trava o contrato inter-cidade (tires 0,52 t/d casado para
57,62 t/d de demanda; wires 0,96; mechanical_parts 0,93; fuselage 0;
electrical_material 0). A produção física de pneus (10,79 t/d) está colada à de
borracha (10,67 t/d); chassis/engine/batteries rodam a ~32–40% da demanda
nominal; sensores a 5,9%. A IA não compensa porque o sinal da frota, embora
propague no `potential_demand`, não entra nas decisões de expansão/produção dos
insumos, e os gates financeiros/risco/rebanho barram a maioria dos candidatos.

### 1.6 Insumos mais limitantes por modal (3–5, ordenados)

Critério: (i) `casado/demanda` d90 do contrato; (ii) proxy de produção ON /
demanda d90; (iii) peso da necessidade nominal da semente sobre a demanda.
Ordem = impacto medido; quando dois critérios divergem, prevalece o menor
`casado/demanda` + `produção/demanda`.

| Modal | # | Insumo | Evidência principal (d90 ON) | Por que limita |
|---|---:|---|---|---|
| `truck` | 1 | **`tires`** | casado **0,5155** / demanda 57,624 (**0,89%**); produção proxy 10,79 / demanda = **18,7%**; preço +25,6%; semente pede 20 t/d = 34,7% da demanda | 1:1 na receita; estoque vendável reservado pela cidade; cadeia `rubber` (produção 10,67 t/d) colado a 1:1 |
| | 2 | **`batteries`** | casado 12,974 / 82,128 (**15,80%**); produção 26,77 / 82,13 = 32,6%; preço −3,1% | 1:1; oferta ~1/3 da demanda nominal; o `lead_ingot` produz 34,58/43,22 (80%) |
| | 3 | **`engine`** | casado 16,881 / 66,015 (**25,57%**); produção 21,31 / 66,01 = 32,3%; `mechanical_parts` derivado 45 t/d = 77% da demanda nominal (casado 0,93), `wires` 30 t/d = 30,3% (casado 0,96), `cast_parts` 25 t/d = 81,6% | 1:1; gargalo duplo: capacidade do motor e dos insumos `mechanical_parts`/`wires`/`cast_parts` |
| | 4 | **`chassis`** | casado 11,979 / 57,624 (**20,79%**); produção 22,85 / 57,62 = 39,7%; `steel_sheet` derivado 20 t/d = 15,8% (casado 13,64), `mechanical_parts` 20 t/d | 1:1; mesma cadeia de `mechanical_parts` e `steel_sheet` |
| | (elo) | `rubber` (insumo de `tires`) | casado 3,252 / 31,501 (10,32%); produção 10,67 / 31,50 = 33,9% | 1:1 no `tires`; produção ≈ produção de pneus |
| `cargo_ship` | 1 | **`electrical_material`** | casado **0** / demanda 8,391 (semente 5 = 59,6% da demanda); postado 0; insumo `wires` casado 0,956/99,126 (0,96%), `copper_ingot` 5,46% casado | 1:1; sem fluxo B2B; elo `wires`/cobre crítico |
| | 2 | **`sensors`** | casado 6,376 / 8,428 (75,65%) mas **produção proxy 0,50 = 5,9%** da demanda; preço +17,6% (4.062 → 4.778) | 1:1; o casado alto é estoque, a produção anualizada é 0,5 t/d; `microchips` casado 0,20/29,84 (0,67%) |
| | 3 | **`naval_hull`** | casado 0,495 / 5,072 (**9,76%**); postado só 0,495; semente pede 4 (78,9% da demanda); sem proxy de produção (ausente) | 1:1; planta local cobre consumo interno (?), mas não há vendável; depende de `steel_structure`/`hardware` (casado 0, postado 0) e `steel` (casado 30%) |
| | 4 | **`electronic_components`** | casado 15,302 / 123,918 (**12,35%**); produção 78,86 = 63,6% da demanda; preço −20,2%; semente pede 10 t/d (8,1% da demanda) | 1:1 em navio e avião; cadeia `copper_ingot`/`gold_bar` (copper casado 5,46%) |
| | 5 | **`engine`** | casado 16,881 / 66,015 (25,57%); produção 21,31 = 32,3% | compartilhado com truck/plane; mesmo gargalo de `mechanical_parts`/`wires`/`cast_parts` |
| `cargo_plane` | 1 | **`fuselage`** | casado **0** / demanda 3,319; postado 3,319; semente semeia capacidade 1,0 (mas demanda já 3,319 por causa da capacidade total de `cargo_plane` 3,32); elos `special_alloy` casado 0,002 (0,20%), `carbon_fiber` 0,197 (20,04%), `aluminum_ingot` casado 0,081/5.834 (0,00%) | 1:1; cadeia ausente no B2B e insumos do `fuselage` muito limitados |
| | 2 | **`special_alloy`** | casado 0,0020 / 0,985 (**0,20%**); postado 0,002; semente 1 t/d (102% da demanda nominal); `tungsten_ingot` casado 3,27/15,13 (21,6%) | 1:1 no `fuselage`; produção local minúscula |
| | 3 | **`aluminum_ingot`** | casado 0,081 / 5.834,17 (**0,00%**); produção proxy 2.143,9 = 36,7% da demanda; preço +36,5% (18,21 → 24,85) | 1:1 no `fuselage`; demanda global 5.834 t/d (containers/engine/wires/fuselage) e oferta 36,7% |
| | 4 | **`electrical_material` / `wires`** | casado 0; wires casado 0,956 / 99,126 (0,96%); copper_ingot 5,46% | 1:1 no avião; mesma restrição de navio |
| | 5 | **`sensors` / `electronic_components` / `engine`** | sensors produção 0,50 = 5,9%; electronic_components casado 12,35%; engine 25,57% | 1:1 no avião; volume do avião é pequeno (0,53% da frota), mas o realizado é 0,65% da capacidade |

---

## 2. Opções de desenho

### 2.1 Matriz de risco nos pins e no contrato

**Pins oficiais OFF (pos-flour):** `trajectory_sha256 = 5e1dde01…` e
`status_sha256 = 8b74135f…`; save OFF v55 `965c0798…` (R8.6 `vehicle_seed.md §10`).
Toda opção abaixo pode preservá-los **se** a lógica nova ficar atrás de flag
default **false**, sem tabela/arquivo novo carregado no caminho OFF, sem chave
nova em save/status quando as flags estão OFF, e sem bump de save (a semente só
roda em mundo novo, como em R8.6). O risco dos pins OFF é, portanto, de
**implementação** (vazar leitura/campo/execução no caminho OFF), não de desenho —
mas ele deve ser provado com a sonda OFF 10 d no mesmo HEAD, como na R8.6.

### Opção (a) — Estender a semente dia-0 aos insumos limitantes nos produtores reais

**O que é:** tabela de capacidade absoluta (mesmo padrão `power_plants`/R8.6)
para os insumos limitantes — no mínimo `tires` + `rubber` (e talvez
`synthetic_fabric`) para o `truck`; e/ou `fuselage`, `electrical_material`,
`sensors`, `special_alloy`, `aluminum_ingot` etc. para navio/avião — semeada nos
produtores reais. Decisão pendente: usar a **mesma** flag `rework.vehicle_seed`
ou uma **flag nova** (ex.: `rework.vehicle_input_seed`, default false).

**Prós:**
- Ataca direto o gargalo medido (pneus/borracha): aumenta `stock` disponível;
  determinístico e independente dos gates da IA.
- Reaproveita o contrato já testado de R8.6 (`seed_vehicle_day0`, tabela
  absoluta, `funding: none`, `owner: private`, antes de D4b; idempotência e
  save/load já cobertos em `vehicle_seed_apply.cpp`/testes).
- Se a semente for colocada na **mesma cidade** das plantas finais semeadas
  (regra D-158: maior cidade), a entrega é local (mesmo mercado) e não depende
  do `sellable` inter-cidade.
- OFF continua bit a bit: flag false não executa nada; se flag nova, a matriz
  OFF×OFF × ON×OFF × OFF×ON × ON×ON é explícita.

**Contras:**
- **Não há dataset de produção de pneus/borracha/etc. no repositório** (nem em
  `bootstrap_industry.json`, que tem 24 bens sem eles, nem em
  `goods_production_2026.json`, só `car` C29). Seriam números
  `declared:balancing` como os veículos — mais um bloco sem fonte pública
  (poderia ser pior em auditoria 10.1-E). Padrão de produtores só pode ser
  inferido do seed de `car` e dos exports/saldo do gate, não é um dado setorial.
- **Cascata:** semear `tires` sem `rubber` deixa pneus limitados a ~10,7 t/d de
  borracha; `rubber` puxa `oil`/`refined_sulfur`; `synthetic_fabric` puxa
  `plastic`/`chemicals`; `fuselage` puxa `aluminum_ingot`/`special_alloy`/
  `carbon_fiber` (e `aluminum_ingot` já tem demanda 5.834 t/d e casado 0,08).
  Para realmente destravar todos os modais, a semente vira dezenas de plantas
  em muitos países — mudança grande de mundo (trabalho, preços, comida, IA) e
  mais risco de sobrecapacidade/ociosidade.
- **Não corrige o `sellable`:** mesmo com capacidade nova, uma planta em cidade
  com `city_demand` nominal grande continua reservando o estoque; se a semente
  cair em cidade diferente da planta final, o contrato inter-cidade pode continuar
  sem vendável (`b2b.cpp:610`). É preciso colocar na mesma cidade ou resolver a
  semântica do `sellable` (mudança de semântica — ver §4).
- **Não afeta os insumos não semeados**: `wires`/`copper`, `mechanical_parts`,
  `steel_sheet`, `aluminum_ingot`, `sensors`, `microchips`, etc. continuam
  limitados; o resultado pode ser "só pneus" e o `truck` seguir abaixo do alvo.
- **Risco de mudar o baseline ON do R8.6**: se usar a mesma flag
  `rework.vehicle_seed`, o gate 90 d ON deixa de ser comparável ao `vseed_on90.json`
  (que é a régua do ON atual); se usar flag nova, mais uma flag e mais regra de
  combinação config (ex.: exigir `day0_goods` e `vehicle_seed` ON, ou permitir
  independente).
- **Sem folha nova?** As plantas novas têm `funding: none`, mas empregam e têm
  opex/insumos; no modelo de D4a/D4b elas entram no grupo privado e podem
  alterar caixa, emprego, comida e preços no gate. Precisa de nota 10.1-E e medir
  falências como em R8.6.
- **Custo de manutenção**: mais tabelas de dados e testes.

### Opção (b) — Deixar a IA responder / propagar o sinal 1 nível na cadeia

**O que é hoje (verificado, §1.5):** o `potential_demand` **já propaga** a âncora
da frota 8 níveis para trás com desconto 0,5 (`potential_demand.cpp:396-445`), e
`apply_potential_floor` põe o gap em `desired`/`shortage` de todos os produtos
(`ai_view.cpp:42-80`). O que **não** existe é o uso desse sinal nas decisões dos
insumos:
1. `industry_investment_monthly` (expansão de planta existente) usa
   `effective_shortage = market.shortage + fleet_anchor_qty` e só tem
   `fleet_anchor_qty > 0` para os 3 produtos de veículo
   (`industry_investment.cpp:1076-1088`).
2. `production_day` (alvo de produção) aplica a âncora da frota só aos 3
   veículos (`production_day.cpp:916-935`); insumos seguem `sold_prev`.
3. `ai_group` `real_gap` só aceita como real `real_shortage/real_desired`, e o
   sinal da frota é somado a eles só para os 3 veículos
   (`ai_view.cpp:108-116`, `ai_group.cpp:1098-1104`).

**"Propagar 1 nível" — proposta declarada:** derivar a âncora de insumos diretos
dos 3 veículos pela **receita existente** (sem dado novo): para cada cidade,
`fleet_input_anchor[c][i] = Σ_veículo fleet_anchor[c][v] × input_qty(v→i)/yield`.
Onde usar esse vetor, atrás de flag ON:
- (b1) somar `fleet_input_anchor` a `effective_shortage`/`effective_demand` na
  expansão industrial **apenas para os insumos diretos** dos 3 veículos
  (`tires`, `chassis`, `engine`, `batteries`, `naval_hull`, `fuselage`,
  `electrical_material`, `electronic_components`, `sensors`), como já feito para
  os 3 veículos;
- (b2) somar ao alvo de produção desses insumos em `production_day`
  (`max(sold_prev, fleet_input_anchor)`), para a planta não ficar parada à espera
  de `sold_prev`;
- (b3) opcional/decisão do dono: considerar esse vetor como "demanda real" no
  `real_gap` de candidatos do grupo **somente para os insumos diretos** — sem
  isso, a cidade-semente/real shortage continua sendo a única porta dos grupos.

**Prós:**
- **Zero dado novo/inventado**: usa receita e âncora já existentes; OFF pode
  ficar bit a bit (tudo atrás de `if (ws_flag && ...)`, como R8.5/R8.6).
- Escala endogenamente com a frota (baixas): não precisa tabela país/insumo
  declarada; se a frota cresce, o sinal cresce.
- Mantém a filosofia do R8.5 ("uma única fonte: a mesma âncora da frota; nunca
  canal paralelo") e a possibilidade de reverter com a flag.
- Menor risco de "whack-a-mole" de capacidade ociosa que a opção (a): quem
  decide construir é o mercado/gates existentes.

**Contras:**
- **Gates econômicos continuam mandando**: expansão exige margem EMA ≥ 6% (30
  obs), `unmet ≥ 8%`, insumo local ou importável, caixa/crédito e orçamento de
  60% do lucro positivo; grupo reprova em massa por b/c/cap_max/d e risco/herd
  (131 investimentos em 90 d). Pode melhorar pouco no horizonte de 90 d.
- **O `sellable` continua travando o inter-cidade**: expandir pneus na cidade X
  não aumenta o vendável de X se `stock` não superar `city_demand` nominal
  (`b2b.cpp:610`); e os pneus já são produzidos perto do limite de `rubber`
  (10,67 t/d). Sem tocar no `sellable` ou sem semente, a oferta pode não chegar
  aonde estão os `truck` (a menos que a expansão ocorra na mesma cidade).
- **Risco de explosão de candidatos** se (b3) abrir `real_gap` para insumos: o
  próprio código documenta que o piso de potencial em 849 cidades × bem explode
  o forecast do grupo (`ai_group.cpp:1090-1097`). Mitigação: limitar aos
  insumos diretos e/ou cidades com âncora > 0; mas isso exige regra e teste.
- **Efeito macro mais amplo** para o mesmo ON: mudar o comportamento de IA de
  todos os produtores de insumos (preços, comida, caixa, comida 10.1-E) é mais
  difícil de prever que uma tabela fixa; o A/B ON×OFF continua limpo, mas o
  risco de regressão de comida/dinheiro é maior e precisa de medição.
- **Não é "só ligar"**: eram necessárias 3 mudanças de decisão (expansão,
  produção, real_gap), cada uma com risco de contrato e testes; e ainda não
  resolve a cadeia de 2º nível (`rubber`, `wires`, `mechanical_parts`) se o
  sinal só for 1 nível.

### Opção (c) — Híbrido: semente mínima + sinal propagado (recomendada)

**O que é:** combinar uma semente dia-0 **mínima** para o gargalo dominante do
`truck` (que concentra 94,6% da frota e 94,6% das baixas) com a fiação do sinal
1 nível para os insumos diretos:

1. **Semente mínima (proposta declarada, `declared:balancing`):**
   - `tires` e `rubber` (1:1) nos **produtores reais** e/ou nas mesmas cidades
     dos `truck` semeados, dimensionadas para a âncora da frota de `truck`
     (baixas ~11,25 t/d no mundo; a semente de 20 t/d de capacidade de `truck`
     já excede a âncora). Proposta de teto inicial: **20 t/d de `tires` +
     20 t/d de `rubber`** (mesmo nomeplate de `truck`), distribuídos por
     `tires`/`rubber` nos países produtores (ex.: CHN, USA, JPN, IND, KOR, MEX,
     BRA, DEU/THA — a confirmar pelo dono; ver ausência de dataset em §4).
     Só incluir `synthetic_fabric` se o gate mostrar que ela limita (proxy atual
     28,81 t/d > 20 t/d de necessidade direta dos pneus; hoje a produção de
     borracha é que está colada em 10,67). **Não** semear toda a cadeia de uma
     vez.
   - Opcional e menor: `fuselage`/`special_alloy`/`aluminum_ingot` e
     `electrical_material`/`sensors` só se o dono quiser navio/avião no mesmo
     gate; para a meta de renovação, o `truck` é o vetor dominante.
   - Mesmo contrato de R8.6: `funding: none`, `owner: private`, `strategic: true`,
     antes de D4b; só em mundo novo; id de planta determinista; tabela com
     `meta.params_source = "declared:balancing"` e shares validados.
2. **Sinal 1 nível (opção b1+b2; b3 sob decisão do dono)** para os insumos
   diretos (`tires`, `chassis`, `engine`, `batteries`, `naval_hull`, `fuselage`,
   `electrical_material`, `electronic_components`, `sensors`) usando apenas a
   âncora da frota e as receitas existentes — para que a IA expanda/produza
   `chassis`/`engine`/`batteries`/etc. (e reaja) sem números novos.
3. **Flags:** recomendação **flag nova** `rework.vehicle_input_seed` (default
   false) para a semente mínima, mantendo `rework.vehicle_seed` (R8.6) intacta;
   e a fiação do sinal dentro da `rework.fleet_replacement_signal` (já ON nos
   gates) ou de uma sub-opção default false — decisão do dono (§4). Assim OFF
   (todas false) continua bit a bit pinado; ON-ON no gate 90 d mede o efeito
   combinado; e R8.6 ON sozinho continua reproduzível.

**Prós:**
- Ataca o gargalo medido imediato (**pneus/rubber**) sem inventar uma cadeia
  inteira; a maior parte dos insumos (chassis/engine/batteries/electronic/
  sensors e cadeia 2º nível) fica com a IA/mercado, guiada pelo sinal.
- Minimiza números novos (só 2 produtos × países; declarado e auditável) e
  mantém o padrão de semente absoluta já implementado.
- OFF preservado por flag; A/B limpo (ON-ON × ON-OFF × OFF-OFF).

**Contras:**
- Duas mudanças concorrentes: se o resultado não atingir o alvo, a atribuição
  (semente vs sinal) exige decomposição por produto/modal; é preciso rodar/medir
  com cuidado.
- Ainda depende dos gates da IA para o resto; o `sellable` do B2B continua
  travando o inter-cidade se a semente não estiver na mesma cidade dos veículos
  (mitigação: semear na mesma cidade ou aceitar consumo local).
- Ainda requer `declared:balancing` para `tires`/`rubber` (sem dataset setorial)
  e aceitação do dono.
- Mais flags/combinatórias e testes (4 combinações se flag nova).

### 2.2 Recomendação

**Recomendo a Opção (c) Híbrido**, com:

- **semente mínima** de `tires` + `rubber` (20 + 20 t/d no total, `declared:balancing`,
  nos produtores reais das cidades hospedeiras dos veículos — proposta inicial,
  sujeita à aprovação do dono) atrás de flag nova default false;
- **fiação do sinal 1 nível** (b1+b2; b3 só se o dono aprovar) para os insumos
  diretos usando a âncora da frota existente;
- **não** mexer no `seed_goods_day0`/`bootstrap` no caminho OFF e **não** mudar a
  semântica do `sellable` nesta leva (registrar como dívida/pergunta aberta).

Justificativa curta: (1) a opção (a) pura exige inventar toda a cadeia de
insumos (inclusive raízes) e ainda esbarra no `sellable`; (2) a opção (b) pura
já tem o sinal no `potential_demand`, mas não nas decisões de expansão/produção,
e os gates financeiros/rebanho são duros; (3) o híbrido resolve o gargalo #1
(`tires`/`rubber`) de forma determinística e deixa o resto escalar de forma
endógena; (4) o OFF continua nos pins `5e1dde01…/8b74135f…` se tudo ficar atrás
de flags default false.

---

## 3. Critérios de aceite da leva R8.7

### 3.1 Determinismo e pins (OFF)

- Sonda 10 d OFF no mesmo HEAD (todas as flags R8.7 false, mundo novo):
  `trajectory_sha256 = 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`,
  `status_sha256 = 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`
  e `save_sha256` v55 `965c0798…` **idênticos ao pin pos-flour**; `gate_ok=true`,
  10/10 d, 0 violações, 0 travados, 0 falências.
- Flag nova OFF (e ausente/false em `rework.json`): **nenhuma chave nova** em
  save/status; não carrega tabela de insumos; não executa o sinal extra; sem bump
  de save.
- Combinações inválidas de config (ex.: `vehicle_input_seed` ON sem
  `day0_goods` ON, ou sem `vehicle_seed` ON se for regra) retornam
  `config_error` visível e tratam como desligado (mesmo padrão de R8.6).

### 3.2 Gate 90 d ON e contrato

- `gate_ok=true`, 90/90 d, `stalled_days=0`, `invariant_violations=0`,
  `invariant_daily_delta_ticks_max_abs=0`, `bankruptcies=0`,
  `service_bankruptcies=0`, `bank_money_reconcile.ok=true` (residual 0),
  `balance.invariant.ok=true`, `money_end` conservado, `drift` ≤ 0,0236224
  (R8.6) ou explicado; `bootstrap.plants=288` + contagem própria das plantas
  novas declarada (sem inventar); `food_gate_v2` ON×OFF com nota **10.1-E**
  (medição e explicação; sem regra de comida nova).
- `sim_unit_tests` verde com casos novos: tabela/shares/capacity_min; idempotência
  do seed; planta nasce antes de D4b; save/load round-trip com semente ON;
  flag OFF inerte; sinal 1 nível só para insumos diretos, ON×OFF; determinismo
  1 vs N threads.
- `economy_integration_test`, `economy_ai_test`, `population_demo_test` verdes.
- Sem folha nova em `money_paths.json` (semente `funding:none`/`private`); o
  sinal é 100% leitura (não move `Money`, não cria caixa).

### 3.3 Renovação de regime (excluindo burst) — alvo com a conta

Base medida (R8.6 ON, `vseed_on90.json` + `vehicle_seed.md §10`):
- Baixas 90 d: **1.069,3481** veículos. Comprados 90 d: 319,4617 = 29,8744%,
  mas o **m1 (d1–30) concentra 74,0%** (236,4091) e é consumo de estoque.
- Regime (m2+m3, d31–90): 41,4858 + 41,5667 = **83,0525 comprados em 60 d**
  (7,77% das baixas de 90 d; projeção para 90 d = 83,0525 × 90/60 = 124,5788 ⇒
  **11,65%**). Média 1,3844 veíc./dia.
- Composição da frota inicial: truck 168.753 (94,64%), ship 8.604 (4,83%),
  plane 948 (0,53%).

**Alvo proposto (declarado):**

| Indicador | Base R8.6 ON | Alvo mínimo R8.7 | Stretch | Conta |
|---|---:|---:|---:|---|
| Renovação de regime m2+m3 projetada a 90 d | 11,65% (124,58 veíc.) | **≥ 20% (≥ 213,87 veíc.)** | 25% (267,34) | 20% × 1.069,3481 = 213,87; ÷90 = 2,3764/dia; m2+m3 = 2,3764×60 = **142,58 comprados em 60 d** (≥71,3/mês) vs 83,05 hoje (+71,7%) |
| Comprados m2 e m3 individualmente | 41,49 / 41,57 | **m3 ≥ m2 ≥ 71,0** (sem cair) | m2,m3 ≥ 89,1 | 25% ⇒ 2,971/dia × 60 = 178,3 em 60 d; 89,1/mês |
| Decomposição por modal implicada (20%) | — | truck 2,25/dia; ship 0,115/dia; plane 0,013/dia | truck 2,81; ship 0,143; plane 0,016 | 2,3764/dia × shares da frota: 94,64% / 4,83% / 0,53% |

O alvo **mínimo** é 20% de renovação de regime (≈214 veíc. em 90 d equivalentes),
porque responde ao gargalo de pneus (20 t/d de semente de truck × realização de
~11,25 t/d de âncora; a meta de compra de 2,38 veíc./dia exige ~2,25 t/d de
pneus, bem abaixo do que a semente já oferece em nomeplate e ~4,4× o casado d90
de 0,52 t/d). O **stretch de 25%** fica condicionado a `tires`/`rubber` e ao
sinal 1 nível; se não atingir, **não ajustar número mágico**: decompor e registrar
a causa como em R8.6.

Critérios correlatos obrigatórios:
- **`tires` casado/dia d90 (contrato B2B, `matched_national_t + matched_world_t`)
  subindo de 0,5155 para ≥ 2,0 t/d** (≈3,9× o d90 atual), **e** `truck`
  `output_avg30 ≥ 2,0 t/d` (o consumo realizado de `tires`/`chassis`/`engine`/
  `batteries` é igual ao output, 1:1) para provar que não é só um pico de 1 dia.
- `realized_over_capacity_avg30` subindo por modal:
  - `truck`: **1,45% → ≥ 9,0%** (ou `output_avg30 ≥ 2,0 t/d`; 2,0/23,19 = 8,6%);
  - `cargo_ship`: **24,68% → ≥ 30,0%** (`output_avg30 ≥ 1,5 t/d`);
  - `cargo_plane`: **0,65% → ≥ 2,0%** (`output_avg30 ≥ 0,05 t/d`; ~0,8× da
    âncora de avião 0,063 t/d).
- Preço de `tires` deixa de subir acima do baseline: `b2b.price_avg.tires` no d90
  ≤ 136,97 (valor ON R8.6) ou explicado por escassez de outra cadeia;
  `b2b` de `mechanical_parts`/`wires`/`rubber` não piora além do observado em
  R8.6.
- Estoque de mercado de `truck`/`cargo_ship`/`cargo_plane` no d90 com oferta
  estável (não só burst d1–9); relógio de saída: 0 dias com output 0 por falta de
  insumo se houver capacidade.

### 3.4 Violações e efeitos colaterais

- `invariant_violations = 0`, `invariant_daily_delta_ticks_max_abs = 0`,
  `bank_money_reconcile.ok = true`, `balance.invariant.ok = true`,
  `bankruptcies = 0`, `service_bankruptcies = 0`, `drift` dentro do limite; 0
  regressões em alimentos (nota 10.1-E ON×OFF registrada, sem mascarar) e em
  `money_paths_complete`.
- Nenhuma mudança em UI/cenas/HUD/assets (fora do escopo desta leva).

---

## 4. Perguntas abertas para o dono

1. **Flag:** a semente de insumos entra na **mesma** `rework.vehicle_seed` (mais
   simples; muda o baseline ON do R8.6) ou em **flag nova** `rework.vehicle_input_seed`
   default false (preserva o ON do R8.6 para A/B; exige combinação de config)?
   Recomendo flag nova para preservar o A/B de R8.6; OFF continua pin em ambas.
2. **Dado de produtores de `tires`/`rubber`:** o repositório não tem dataset
   setorial (só o proxy `car` C29 e os exports/saldos do gate). O dono aprova
   números `declared:balancing` (com a lista de países da tabela proposta) ou
   exige uma leva de dados (OICA/UNCTAD/USGS/etc.) antes? Quais países/ shares
   para `tires` e `rubber` (ex.: CHN, USA, JPN, IND, KOR, MEX, BRA, THA)?
3. **Escopo da semente mínima:** só `tires` + `rubber` (foco em `truck`, 94,6%
   da frota) ou incluir também `synthetic_fabric`/cadeia de navio/avião
   (`fuselage`, `special_alloy`, `aluminum_ingot`, `electrical_material`,
   `sensors`) já nesta leva? (Recomendo só `tires` + `rubber` primeiro.)
4. **Localização da semente de insumos:** na mesma cidade das plantas finais
   semeadas (maior cidade do país; evita `sellable` inter-cidade) ou nos
   "produtores reais" declarados (cidades/países próprios, podendo não coincidir
   com a planta de `truck`)? A regra afeta se o consumo é local ou depende do
   contrato B2B.
5. **Semântica do `sellable` (`stock − city_demand` de capacidade nominal):**
   manter como está nesta leva (e conviver com o travamento inter-cidade), ou
   abrir leva separada para mudar a reserva para demanda operada/real? Mudar o
   `sellable` mexe em toda a economia; se fizer, precisa de flag própria e
   re-pin/medição. (Não incluir na R8.7 sem decisão explícita.)
6. **Fiação do sinal 1 nível:** (b1) só expansão industrial, (b1+b2) também alvo
   de produção dos insumos, ou (b1+b2+b3) também `real_gap` do grupo para
   insumos diretos? (b3) é o que mais expõe a explosão de candidatos/custo de
   forecast (comentário em `ai_group.cpp:1090-1097`). Recomendo b1+b2, com b3
   desligado até medir.
7. **Alvo de renovação:** aceitar o piso de **20% de regime** (≈214 veíc. em
   90 d equivalentes; 142,6 comprados em m2+m3) com stretch de 25%, ou querer
   alvo mais ambicioso/exigir 365 d para o 80% (como já registrado em R8.6)?
8. **Efeitos colaterais de semente de insumos:** as plantas novas `funding:none`
   entram como grupo privado (D4a/D4b) e alteram emprego/preços/food gate; o dono
   aceita esse efeito no ON (com nota 10.1-E) como no R8.6? E confirmar que a
   semente só roda em mundo novo e saves antigos não são re-sembrados.

---

## 5. Evidências e referências

- Sondas: `G:/opengs_tmp/r8/vseed_on90.json` (ON 90 d), `r85c_on90.json` (OFF
  R8.5 it. 3, mesmo HEAD/flags sem `vehicle_seed`), `vseed_off10.json` (OFF 10 d),
  `vseed_on90_trace.jsonl` (compras/baixas a cada 10 d).
- R8.6: `docs/economy/vehicle_seed.md` (§0–§10), `GAME_STATE.md` (D-158),
  `gdextension/src/sim/vehicle_seed.{h,cpp}`, `vehicle_seed_apply.cpp`,
  `gdextension/tests/test_vehicle_seed.cpp`.
- Demanda/produção/comércio: `gdextension/src/sim/blocks/market/trade.cpp:16-43`
  (`city_input_demand`), `b2b.cpp:579-620` e `748-750` (`sellable = stock −
  city_demand`), `economy_sim.cpp:3902-3923` (coverage spot), `economy_sim.cpp:7640-7703`
  (`power.by_building`), `data/definitions/energy/power_intensity_2026.json`.
- Sinal/IA: `gdextension/src/sim/potential_demand.cpp:300-480` (propagação 8
  níveis, `discount=0.5`, `include_fleet_signal=false` em `potential_demand_world`),
  `ai_view.cpp:42-137` (`apply_potential_floor`, `real_shortage/real_desired` só
  nos 3 veículos), `ai_group.cpp:1090-1104` (`real_gap`), `production_day.cpp:916-935`
  (âncora só nos 3 veículos), `industry_investment.cpp:1076-1125` (expansão só
  `market.shortage` + `fleet_anchor_qty`), `sim_constants.h:504-515`,
  `investment_industry.h:59-81`, `ai_brain.cpp:475-493`, `ai_brain.cpp:236-243`.
- Seed: `gdextension/src/sim/goods_seed.cpp:137-195` (fecho transitivo `add_need`),
  `:193` (`seeded_fraction`; `car` é luxo nível 1 ⇒ 0,10), `kLevels` no mesmo
  arquivo; `data/definitions/economy/goods_production_2026.json` (`car`: CHN
  35,31% etc.); `data/definitions/economy/bootstrap_industry.json` (24 bens, sem
  `tires`/etc.).
- Receitas/preços: `data/definitions/economy/recipes.json` (`truck`, `cargo_ship`,
  `cargo_plane`, `car`, `tractor`, `spare_parts`, `tires`, `rubber`,
  `synthetic_fabric`, `chassis`, `engine_a`/`engine_b`, `batteries`, `naval_hull`,
  `steel_structure`, `hardware`, `fuselage`, `special_alloy`, `carbon_fiber`,
  `electrical_material`, `electronic_components`, `sensors`, `wires_a`/`wires_b`,
  `copper_ingot`, `microchips`, `processed_rare_earths`, etc.);
  `data/definitions/economy/goods.json` (`tires` kind intermediate; preço-base
  246,1; usos `truck/tractor/car/spare_parts`).

**Testes rodados nesta entrega:** nenhum — tarefa exclusivamente documental
(zero código, sem commit). O arquivo foi escrito em `docs/economy/vehicle_inputs_r8_7.md`.

---

## 6. Implementacao R8.7 (17/12/2026, branch `feature/vehicle-inputs`, base `20711733`)

### 6.1 Decisoes registradas (D-159 no `GAME_STATE.md`)

- **`rework.vehicle_inputs`** (default **false**): cobre os itens 1 (semente
  minima `tires` + `rubber`) e 2 (sinal 1 nivel aos insumos diretos). Exige
  `rework.day0_goods` ON e mundo novo; ON sem `day0_goods` vira
  `vehicle_inputs_config_error` e a flag fica desligada (padrao R8.6).
- **`rework.vehicle_pop_demand`** (default **false**): cobre o item 3 (consumo
  pequeno de veiculos pelas pops). Independente das demais flags; inerte sem os
  produtos/estrategias.
- Numeros declarados (`declared:balancing`) aceitos pelo dono: tabela de
  `tires`/`rubber` (paises e shares) e coeficientes do consumo das pops.
- Semantica do `sellable` (`b2b.cpp:610`, `stock - city_demand`) **intocada**
  nesta leva; registrada como pendencia declarada (o travamento inter-cidade
  segue como no diagnostico).
- `money_paths.json` intocado (nenhuma folha nova de dinheiro); save sem bump
  (estado da semente sao os predios ja persistidos; flags sao configuracao).

### 6.2 Item 1 - semente minima `tires` + `rubber`

`gdextension/src/sim/vehicle_inputs.{h,cpp}` + `vehicle_inputs_apply.cpp`:

| bem | pais | capacidade t/d | share |
|---|---|---:|---:|
| `tires` | CHN / IND / USA / JPN / THA | 7,0 / 4,0 / 4,0 / 3,0 / 2,0 | 35 / 20 / 20 / 15 / 10% |
| `rubber` | THA / IDN / VNM / MYS | 8,0 / 4,0 / 4,0 / 4,0 | 40 / 20 / 20 / 20% |

Totais 20 + 20 t/d, 9 plantas, `capacity_min` 0,05, shares somam 1. Cidade
anfitria = maior `simulation_population` do pais (capital no empate; id asc),
reaproveitando `vehicle_seed::host_city_index`. Mesmo contrato da R8.6:
`funding: none`, `owner: private` (promovido em D4b), `strategic = true`,
`eff::mature`, id `SEED-<good>-<city>`, idempotente, so em mundo novo.

### 6.3 Item 2 - sinal 1 nivel da R8.5 aos insumos diretos

Lista fechada (`vehicle_inputs::is_signal_input`): `tires`, `batteries`,
`engine`, `chassis`, `electrical_material`, `sensors`, `naval_hull`,
`fuselage`, `special_alloy`, `aluminum_ingot`. A ancora de cada cidade sai da
mesma `fleet_replacement_city_anchor` da R8.5 (3 veiculos), propagada por
`input_qty / yield` da receita do veiculo; `special_alloy` e `aluminum_ingot`
entram pelo elo declarado `fuselagem -> insumo`. Nada fora da lista recebe
sinal (ex.: `rubber`, `electronic_components`, `carbon_fiber`,
`tungsten_ingot` ficam zero); nao ha segundo nivel aberto.

Onde entra (tudo atras de `rework.vehicle_inputs`; OFF nao calcula):
- `ai_view.cpp`: soma a ancora 1 nivel a `real_shortage`/`real_desired` da
  view (porta do `real_gap` do grupo);
- `industry_investment.cpp`: soma a ancora da cidade ao `fleet_anchor` da
  expansao (`effective_shortage`/`effective_demand`/`downstream`) e marca os
  insumos listados em `refresh_reopen_downstream_signal`;
- `production_day.cpp`: ancora nacional 1 nivel rateada por capacidade
  instalada do insumo na nacao (precomputada uma vez por dia) entra no alvo
  `max(sold_prev/contrato, ancora)`.

### 6.4 Item 3 - consumo pequeno de veiculos pelas pops

`gdextension/src/sim/vehicle_pop_demand.{h,cpp}` + `consume_pop_vehicles` em
`blocks/consumption/consume.cpp` chamado em `income.cpp` depois de
`allocate_maslow`, sobre o orcamento discricionario (`needs_budget - spend_s`),
pelo caminho existente `consume_goods_value` (`firm_receive` +
`revenue_by_product`; o mesmo `Money` debitado do quintil via `spend_s`).

Parametros declarados (`declared:balancing`): `truck` = `1,5e-8` un/ano/pessoa
x peso por quintil `{0,05; 0,15; 0,40; 1,00; 2,40}` (soma 4,0); `ship` =
`2,0e-8` un/ano/pessoa e `plane` = `8,0e-9` un/ano/pessoa **somente** quintil
mais rico (s=4) de paises de alta renda (`income_groups == "HIC"` do dado
`labor_market_2026.json`). Diagnostico runtime cumulativo por modal
(`WorldState::vehicle_pop_demand_diag`, nao serializado) publicado no status
SO com a flag ON (`vehicle_pop_demand.{truck,ship,plane}_total`).

### 6.5 Status, loader e harness

- `definitions_loader.cpp`: le as duas flags; `get_rework_params` publica
  `vehicle_inputs`/`vehicle_pop_demand` so ON/erro; `seed_industry` chama
  `seed_vehicle_inputs_day0` depois da semente de veiculos e antes de D4b.
- `status_cache.cpp`: blocos aditivos `vehicle_inputs` (`enabled`,
  `seeded_plants`) e `vehicle_pop_demand` (`enabled`, totais por modal) so ON;
  `vehicle_inputs_config_error` so quando ha erro. OFF sem chave nova.
- `tools/c1_world_ai_365.gd`: `--vehicle-inputs=0/1` /
  `OGS_C1_VEHICLE_INPUTS` e `--vehicle-pop-demand=0/1` /
  `OGS_C1_VEHICLE_POP_DEMAND`; exporta os blocos no JSON quando ON.
- **FIX de conservacao** em `industry_investment.cpp` (`industry_start_project`):
  no credito parcial (`granted < requested`), o valor ja desembolsado ao
  tomador fica no caixa e passa a entrar em `bank_money_today` antes do
  `return`; sem isso o invariante acusava dinheiro criado no fechamento mensal
  (gatilho novo: o sinal passa a disparar essa borda).

### 6.6 Testes

- `gdextension/tests/test_vehicle_inputs.cpp`: 7 casos novos (tabela/shares/
  paises; plano deterministico e cidade-anfitria; flag OFF inerte;
  ON cria 9 plantas private -> grupo; sinal 1 nivel so na lista; parametros
  por quintil/HIC; consumo por quintil, HIC/LIC, conservacao e determinismo).
- `sim_unit_tests`: **823/823 casos, 55.478 assercoes, exit 0** (eram 816).
- `sim_unit_tests -tc="R8.7*"`: 7/7.
- Build release (`gdextension/build-release`, `-j 4`): exit 0; DLL release
  SHA-256 `6BF4EF09A35AAFFDDFB5D9DA8A755923F2D6031B6DE8E41AADBE9FC177138D98`.

### 6.7 Medicoes

**Sonda OFF 10 d** (`G:/opengs_tmp/r8/vinputs_off10.json`, `run_locked`,
`OGS_THREADS=2`, guarda 6 GB, args padrao R8.6 mais `--profile=1`):
`gate_ok=true`, 10/10 d, 0 violacoes, 0 travados, `hash_gate_failed=false`;
`trajectory_sha256 = 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`,
`status_sha256 = 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`,
`save_sha256 = 965c0798b1847b0cfc5849b39c629ec732f58d66d164b8b8fd4ac7ef49525c88`
(os 3 identicos ao pin pos-flour).

**Gate ON 90 d** (`G:/opengs_tmp/r8/vinputs_on90.json`, 4 flags de frota +
`vehicle_seed` + `vehicle_inputs` + `vehicle_pop_demand`):
`gate_ok=true`, 90/90 d, `stalled_days=0`, `invariant_violations=0`,
`invariant_daily_delta_ticks_max_abs=0`, `bankruptcies=0`,
`service_bankruptcies=0`, `bank_money_reconcile.ok=true` (residual -5,96e-8),
`balance.invariant.ok=true`, `money_end=6.687.452.260,68` (base
`6.678.538.628,50`; `money_start=6.524.415.982,90`), drift 0,0249886 (base
0,0236224; acima do limite de 0,0236224 e **nao mascarado**),
`bootstrap.plants=288` (igual base), `vehicle_inputs.seeded_plants=9`.

Consumo das pops atendido por modal (acumulado 90 d, status ON):
`truck=0,0927 t` / `ship=0,01631 t` / `plane=0,00854 t` (total 0,1176 t em
90 d; ordem de centesimo de t/dia, sem roubar comida: food gate abaixo).

Food gate v2 ON x OFF (nota 10.1-E; sem regra de comida nova): ON `below=23`,
media `0,9644947`, mediana 1,0, pior TWN 0,34850; OFF/base `below=28`,
media `0,9640872`, mediana 1,0. A mudanca vem da trajetoria do mundo (sinal
e consumo das pops), nao de regra alimentar; o portao melhora de 28 para 23
nacoes abaixo de 0,975.

| Criterio do doc | Base R8.6 | Alvo | Medido ON | Status |
|---|---:|---:|---:|---|
| `tires` casado d90 (nac+mun, t/d) | 0,3749+0,1405=0,5155 | >=2,0 | **16,1962+17,6947=33,8909** | atende |
| `b2b.price_avg.tires` d90 | 136,97 | <=136,97 | **136,14** | atende |
| `truck` output_avg30 (t/d) | 0,3368 | >=2,0 | **0,1174** | nao atende |
| `truck` realized_over_capacity_avg30 | 1,45% | >=9,0% | **0,428%** | nao atende |
| `cargo_ship` realized_over_capacity_avg30 | 24,68% | >=30,0% | **0,00%** | nao atende |
| `cargo_plane` realized_over_capacity_avg30 | 0,65% | >=2,0% | **0,827%** | nao atende |
| renovacao de regime m2+m3 (90 d equiv.) | 11,65% (83,05 em 60 d) | >=20% >=213,87 | **5,45% (38,86 em 60 d; eq. 58,28)** | nao atende |
| comprados totais 90 d (informativo) | 319,4617 | — | 273,8495 | — |

Leitura honesta do onde empacou (sem iterar): o gargalo de `tires` foi
resolvido com folga (casado 33,89 t/d; preco cedeu de 136,97 para 136,14), e
os proxies de producao de insumos subiram (tires 5,39->6,82 MWh; rubber
8,53->13,30; engine 10,65->12,11; chassis 11,42->14,42; batteries
53,55->70,12). O que nao acompanhou foi o veiculo final: `truck` caiu de
0,3368 para 0,1174 t/d avg30 e `cargo_ship` zerou no ultimo mes apesar de
capacidade avg30 5,84 t/d. Em `b2b` d90, `engine` ficou com demanda 76,84 e
casado 0,717 (base 66,01/16,88), `naval_hull` 0 (base 0,495), `sensors`
casado 1,376 (base 6,376) e `electrical_material` 0; o gargalo migrou para a
cadeia de insumos de navio/aviao e para o contrato B2B (`sellable` intocado,
pendencia declarada). A sonda diag45 mostra `steel_structure` vendido ~334
t/d com producao ~0 e `electrical_material` vendido ~5,9 t/d com producao
~0,09 t/d (consumo de obras/construcao contra estoque de abertura), padrao
tambem presente no controle; os projetos de expansao disparados pelo sinal
(que usam `electrical_material`/`steel_structure` como material de fabrica)
sentam sobre esse gargalo ja apertado e podem ter piorado a recuperacao de
navio/aviao no fim dos 90 d. O numero de compras da frota tambem caiu
(273,85 vs 319,46, 25,61% das baixas 1.069,24), o que explica `truck` baixo
independente da oferta de pneus. Registrado como pendencia de balanceamento:
o mecanismo nao mudou de desenho nesta leva (sem ajuste de numero magico).

### 6.8 Renovacao de regime (trace a cada 10 d)

Trace read-only `G:/opengs_tmp/r8/vinputs_on90_trace.jsonl` (sonda
`vinputs_on90b.json`, mesmo `trajectory_sha256` e mesmos totais da sonda
`vinputs_on90.json`): comprados acumulados d30=234,9930, d60=269,3764,
d90=273,8495. Logo m1=234,9930, m2=34,3835, m3=4,4730, regime m2+m3=38,8565
em 60 d (1,3844/dia); projecao 90 d = 58,2847 / 1.069,2396 baixas = **5,45%**
(base 11,65%; alvo 20%, stretch 25%). Alem de nao bater o alvo, a serie cai
de m2 para m3 (34,38 -> 4,47), consistente com o colapso de producao de
`cargo_ship`/`truck` no fim do horizonte descrito em 6.7.

---

## 7. Iteracao 2 da R8.7 (17/12/2026, branch `feature/vehicle-inputs`; D-160)

### 7.1 Por que a iteracao 1 falhou (citando o diagnostico)

Fontes: `G:/opengs_tmp/r8/vinputs_diagnosis.md` e os artefatos da iteracao 1
(`vinputs_on90.json`, `vinputs_diag45.json`, `vinputs_on90_trace.jsonl`).
A iteracao 1 nao falhou por falta fisica de insumo: a oferta global subiu
(`engine` +13,7%, `chassis` +26,2%, `batteries` +30,9%, `tires` +26,5%) e o
preco de `engine` caiu (131,0 -> 117,2). O colapso veio de dois mecanismos
concentrados (diagnostico secao 2.2, 3 e 3.5):

1. **A fabrica de `car` comeu o `engine` compartilhado.** O destravamento de
   `tires` (casado 33,89 t/d) liberou a `car` (final_good, semeada antes de
   truck/ship/plane na ordem de indice dos predios, `production_day.cpp:601-603`)
   para consumir **todo** o `engine`: no d90 `engine produzido = 24,22 t/d =
   car produzido`. Sobrava ~0 para truck/ship/plane/exportacao; o contrato B2B
   de `engine` fechou o d90 com demanda 76,84, postado 76,40 e casado **0,72**
   (base 16,88), bloqueado por frete/caixa (50,32/26,41). Sem `engine`,
   `cargo_ship` zerou de d30 em diante (d51 e quando a BASE R8.6 retomou) e `naval_hull`/`sensors`/
   `electrical_material`/mesmo `steel_structure` (consumido por obras) ficaram
   sem fluxo.
2. **Bug acoplado do bootstrap:** o consumo das pops no d1 (`truck 0,00458 t`)
   torna `sold_prev > 0` e desliga o ramo `sold_prev <= 0` de
   `production_day.cpp:748`, trocando o alvo ja no d2 (5,83 vs 11,98 no par
   `diag45`). Massa total 0,1176 t em 90 d, mas efeito de codigo nao trivial.

A iteracao 1 fechou com renovacao de regime 5,45% (38,86 comprados em m2+m3),
`truck` output_avg30 0,1174 t/d, `cargo_ship` realized 0% e
`cargo_plane` 0,827%. A iteracao 2 ataca as duas causas **sem tocar no
`sellable`** (pendencia declarada mantida): (i) desacopla o bootstrap
industrial do varejo das pops e (ii) estende a semente dia-0 e confirma o sinal
1 nivel aos gargalos diagnosticados (`engine`, `naval_hull`,
`sensors`, `electrical_material` e `steel_structure`).

### 7.2 Fix do bootstrap industrial com compra das pops (item 1)

- `Market` ganhou dois campos internos (fora dos 8 publicados e do save OFF):
  `sold_pop` (parcela do `sold` que veio do varejo das pops hoje) e
  `sold_pop_prev` (a do dia anterior).
- `consume_pop_vehicles` registra a parcela exata somada a `market.sold`:
  `consume_goods_value` ganhou parametro opcional `sold_quantity` (a mesma
  quantidade pre-quantizacao que o mercado soma em `sold`), sem mudar nenhum
  chamador existente.
- `phase_reset` (`sim_core.cpp:1455`) rotaciona `sold_pop_prev = sold_pop`
  e zera `sold_pop` junto de `sold_prev`, **so com `vehicle_pop_demand` ON**.
- `production_day.cpp:748`: com a flag ON o ramo de bootstrap usa
  `max(0, sold_prev - sold_pop_prev) <= 1e-9` (venda industrial/ancora), nao o
  varejo das pops; com a flag OFF a expressao legada `sold_prev <= 0.0` fica
  intacta, expressao por expressao.
- Save: `cities[*].markets[*].sold_pop`/`sold_pop_prev` gravados **so com
  `vehicle_pop_demand` ON** (aditivo, ausente no caminho OFF; sem bump de save).
- Teste novo `R8.7 vehicle_pop_demand: compra da pop no d1 nao desliga o
  bootstrap`: pop compra truck no d1, `phase_reset` e `phase_production`
  devolvem a capacidade cheia (10 t) da planta semeada; o caso OFF com
  `sold_prev` pequeno continua fora do bootstrap (condicao legada).

### 7.3 Semente dia-0 dos gargalos (item 2) - declared:balancing

Mesmo contrato da iteracao 1/R8.6 (`funding: none`, `owner: private`
promovido em D4b, `strategic = true`, `eff::mature`, cidade-anfitria = maior
`simulation_population` do pais / capital no empate / id asc, id
`SEED-<good>[-<n>]-<city>`, so mundo novo, idempotente). O serial conta as
plantas dia-0 **ja existentes do mesmo bem na cidade** (bootstrap/seed_goods/
R8.6); por isso `sensors` em DEU/CHN/KOR (ja semeados pelo `seed_goods_day0`)
e `naval_hull`/`steel_structure`/`electrical_material` onde a R8.6 tem
companion entram como serial 2, sem colidir.

| bem | novos paises (capacidade t/d) | total novo t/d | existente antes | total apos it.2 | demanda medida / conta |
|---|---:|---:|---:|---:|---|
| `engine` | CHN 24 / DEU 12 / USA 9 / JPN 9 / IND 6 | 60,0 | 0 | **60,0** | frota semeada 25,0 (truck 20 + ship 4 + plane 1) + car d90 it.1 24,22 + folga 10,78 (**21,9%** sobre 49,22) |
| `naval_hull` | CHN 3 / KOR 2 / JPN 1 | 6,0 | 4,0 (R8.6) | **10,0** | demanda d90 it.1 6,44 -> folga 3,56 (+55,3% sobre a demanda) |
| `steel_structure` | CHN 3 / KOR 2 / JPN 1 | 6,0 | 4,0 (R8.6) | **10,0** | 1:1 com o naval_hull total 10,0 (nao e insumo direto do veiculo; demanda B2B d90 it.1 1,99) |
| `sensors` | USA 4 / JPN 3 / DEU 2 / CHN 2 / KOR 1 | 12,0 | 0 (so seed_goods em DEU/CHN/KOR) | **12,0** | demanda d90 it.1 9,87 -> folga 2,13 (+21,6%); frota semeada pede 5,0 |
| `electrical_material` | USA 2 / JPN 1,5 / DEU 1 / CHN 1 / KOR 0,5 | 6,0 | 5,0 (R8.6) | **11,0** | demanda d90 it.1 8,90 -> folga 2,10 (+23,6%); frota semeada pede 5,0 |

Contagem: 9 plantas (iteracao 1: 5 tires + 4 rubber) + 21 novas = **30
plantas** (`vehicle_inputs.seeded_plants = 30` no gate). Shares somam 1 por
bem: tires 35/20/20/15/10; rubber 40/20/20/20; engine 40/20/15/15/10;
naval_hull e steel_structure 50/33,3/16,7; sensors 33,3/25/16,7/16,7/8,3;
electrical_material 33,3/25/16,7/16,7/8,3. `steel_structure` entrou porque o
diagnostico o sustenta: e 1:1 do `naval_hull` e as obras consomem
`steel_structure`/`electrical_material` direto do estoque da cidade
(`construction.cpp:544-548,626`) com producao ~0.

### 7.4 Sinal 1 nivel (item 2, confirmacao)

Confirmado: a lista fechada de 10 insumos diretos (`is_signal_input`
em `vehicle_inputs.cpp`) **ja inclui** `engine`, `naval_hull`,
`electrical_material` e `sensors`; o teste
`R8.7 vehicle_inputs: sinal 1 nivel so nos insumos listados` cobre os quatro
(ancora 1:1 pela receita do veiculo). Nada mudou no sinal; `steel_structure`
nao entra (nao e insumo direto de veiculo; fica so na semente). Fora da lista
(`rubber`, `electronic_components`, `carbon_fiber`, `tungsten_ingot`)
continua zero nesse sinal.

### 7.5 Testes e build

- `gdextension/tests/test_vehicle_inputs.cpp`: 8 casos (tabela agora 30
  plantas/totais/paises; plano/cidade-anfitria/serial sem colisao; flag OFF;
  ON cria 30 private -> grupo e nao pula companion R8.6 por colisao de id;
  sinal 1 nivel; parametros/consumo das pops; bootstrap com pop no d1).
- `sim_unit_tests`: **824/824 casos, 55.819/55.819 assercoes, exit 0** (a
  iteracao 1 fechou 823; entrou 1 caso novo).
- Build release (`gdextension/build-release`, `-j 4`): exit 0; DLL release
  SHA-256 `03A6E4C6E3273AA385856AC1CDAE2A2979C8F5567B6A22682E2548183F09D769`.

### 7.6 Medicoes

**Sonda OFF 10 d** (`G:/opengs_tmp/r8/vinputs2_off10.json`): `gate_ok=true`,
10/10 d, 0 violacoes/travados, `hash_gate_failed=false`;
`trajectory_sha256 = 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`,
`status_sha256 = 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`,
`save_sha256 = 965c0798b1847b0cfc5849b39c629ec732f58d66d164b8b8fd4ac7ef49525c88`
(os 3 identicos ao pin pos-flour; save OFF sem as chaves novas).

**Gate ON 90 d** (`G:/opengs_tmp/r8/vinputs2_on90.json`, mesmas 7 flags da
iteracao 1: `fleet_entities`, `fleet_freight`, `fleet_acquisition`,
`fleet_replacement_signal`, `vehicle_seed`, `vehicle_inputs`,
`vehicle_pop_demand`): `gate_ok=true`, 90/90 d, `stalled_days=0`,
`invariant_violations=0`, `invariant_daily_delta_ticks_max_abs=0`,
`bankruptcies=0`, `service_bankruptcies=0`,
`bank_money_reconcile.ok=true` (residual -2,98e-8), `balance.invariant.ok=true`,
`money_end=6.671.070.218,35`, `drift=0,0224778` (abaixo de 0,0236224),
`bootstrap.plants=288`, `vehicle_inputs.seeded_plants=30`,
`trajectory_sha256=c45aa0ed3a567ab7aca8be22ac7880e6c2c669affdc2c35a13f427089ca7e021`
(wall 792,2 s).

Serie mensal de compras da frota (trace `vinputs2_on90_trace.jsonl`; baixas
90 d = 1.069,5262): m1 = **252,8933**, m2 = **57,1204**, m3 = **51,4113**;
regime m2+m3 = **108,5317** em 60 d (1,8089/dia); projecao 90 d = 162,7976 =
**15,22%** das baixas (iteracao 1 5,45%; base R8.6 11,65%).

Output mensal dos veiculos (`goods_diag.*.daily`, soma de `output_units`):
`truck` 262,1174 / 26,9984 / 28,7196; `cargo_ship` 21,7852 / 20,4033 /
24,0739; `cargo_plane` 4,9155 / 0,2414 / 0,0000.

**Split de `engine` no d90 (car x frota):** `b2b` casado 19,9799 (nacional) +
30,3221 (mundial) = **50,3020 t/d** (alvo >= 10). Proxies do d90
(`power.by_building.products / power_intensity_2026.json`): `engine`
produzido 24,58 t/d; `car` produzido 26,83 t/d (consome engine 1:1 pela
receita); saida realizada da frota no d90 = truck 1,1355 + cargo_ship 0,9515 +
cargo_plane 0 = **2,0870 t/d** de engine. Sobrando do casado apos a proxy da
`car`: 50,3020 - 26,8300 = **23,4720 t/d** para a frota/exportacao (>= 10
com folga). Leitura honesta: as proxies nao tem livro por predio; `car`
(26,83) > `engine` produzido (24,58) implica saque de estoque/importacao no
d90; em consumo realizado, a `car` fica com 92,8% e a frota com 7,2% do engine
(26,83 x 2,09 t/d).

| Criterio do gate | Base/it.1 | Alvo | Medido it.2 | Status |
|---|---:|---:|---:|---|
| `engine` casado d90 (nac+mun, t/d) | 16,88 / 0,72 | >= 10 | **50,3020** | atende |
| `tires` casado d90 (nac+mun, t/d) | 0,5155 / 33,89 | >= 2,0 | **46,6444** | atende |
| `truck` output_avg30 (t/d) | 0,3368 / 0,1174 | >= 2,0 | **0,9573** | nao atende |
| `truck` realized_over_capacity_avg30 | 1,45% / 0,428% | >= 9,0% | **2,75%** | nao atende |
| `cargo_ship` realized_over_capacity_avg30 | 24,68% / 0,00% | >= 30,0% | **15,74%** | nao atende |
| `cargo_plane` realized_over_capacity_avg30 | 0,65% / 0,827% | >= 2,0% | **0,00%** | nao atende |
| renovacao de regime m2+m3 (eq. 90 d) | 11,65% / 5,45% | >= 20% | **15,22%** (108,53 em 60 d) | nao atende |
| comprados totais 90 d (informativo) | 319,4617 / 273,8495 | — | **361,4250** (33,79% das baixas) | — |

**Food gate v2 (nota 10.1-E; sem regra de comida nova):** ON `below=27/179`,
media 0,9539059, mediana 1,0 (iteracao 1: 23/0,9644947; OFF de referencia da
iteracao 1: 28/0,9640872). Piorou de 23 para 27 nacoes abaixo de 0,975 e a
media caiu 0,0106 vs a iteracao 1; a mudanca vem da trajetoria do mundo (mais
plantas semeando insumos e mais compras de veiculos/frota), nao de regra
alimentar, e e registrada sem mascarar.

**Leitura honesta do resultado (sem iterar de novo):** o fix do bootstrap
destravou o regime (m3 51,41 vs 4,47 na it.1; total comprado 361,43 vs 273,85)
e o `engine` deixou de zerar o contrato (casado 50,30 t/d, com 23,47 t/d
sobrando apos a proxy da car); `tires` segue casado 46,64 t/d. Mas o veiculo
final ainda nao fecha os alvos: `truck` output_avg30 0,9573 (<2,0) e roc
2,75% (<9%); `cargo_ship` 15,74% (<30%); `cargo_plane` 0% (<2%); renovacao
15,22% (<20%). Os gargalos seguintes visiveis no d90 continuam fora desta
leva: `naval_hull` casado 0,009, `electrical_material` e `steel_structure`
com postado/casado 0, `sensors` casado 2,74 contra demanda 13,62,
`wires` casado 0,30 contra 161,81, `mechanical_parts` 22,30 contra 119,44,
`hardware` 0; precos de `engine` (154,44) e `tires` (152,17) subiram com a
demanda maior. Pendencia declarada permanente: semantica do `sellable`
(`b2b.cpp:610`, `stock - city_demand`) intocada, como decidido no dono; sem
ajuste de numero magico nesta iteracao.

**Decisao do dono (17/12/2026 ~16:30 BRT):** mergear a R8.7 com o alvo de regime
nao batido (15,22% vs >= 20%) como progresso declarado sobre a base (11,65%), com
**pendencia estrutural aberta**: plantas semeadas de `electrical_material` e
`steel_structure` casando 0 no B2B, e `wires` 0,30 casado vs 161,81 postado,
indicam que a trava e a alocacao/`sellable` do B2B (reserva `stock - city_demand`,
`b2b.cpp:610`, + pedido explosivo quando o estoque zera) - a proxima leva ataca
essa causa estrutural com desenho proprio; novas sementes de 3o nivel foram
descartadas (enxugar gelo).
