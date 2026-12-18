# Alocação do B2B ("sellable") — desenho da leva estrutural

Data: 17/12/2026. Base: `main` `5a88c267` (merge da R8.7, iteração 2; D-160).
Tipo: **desenho, só documento — nenhum código foi alterado, nenhum teste
rodado** (`Testes rodados: nenhum (tarefa de desenho)`).
Pendência de origem: R8.7, decisão do dono (17/12/2026, ~16:30 BRT) registrada no
fim de `docs/economy/vehicle_inputs_r8_7.md` §7 — renovação de regime 15,22%
(alvo ≥ 20%) e candidatos estruturais: `sellable = stock − city_demand`
(`b2b.cpp:610`, repetido em `:748`), pedido explosivo quando o estoque zera
(`b2b.cpp:582-584`) e ordem arbitrária de consumo local
(`production_day.cpp:601-603`).

Artefatos usados (todos em `G:/opengs_tmp/r8/`, nenhum alterado):
`vinputs2_on90.json` (gate ON 90 d da it.2, 7 flags; `trajectory_sha256 =
c45aa0ed3a567ab7aca8be22ac7880e6c2c669affdc2c35a13f427089ca7e021`, `gate_ok=true`,
90/90 d, `stalled_days=0`, `invariant_violations=0`, `bank_money_reconcile.ok=true`,
`drift=0,0224778`), `vinputs2_dbg1.json` (gate ON 1 d, mesmo build),
`vinputs2_off10.json` (sonda OFF 10 d: `trajectory=5e1dde01…`, `status=8b74135f…`,
`save=965c0798…`), `vinputs2_on90_trace.jsonl`, `vseed_on90.json` (base R8.6 ON),
`vinputs_on90.json` (R8.7 it.1), `vinputs_diagnosis.md`. Scripts de leitura
temporários: `G:/opengs_tmp/r8/analyze_alloc.js`, `check_goods.js`.

> **Honestidade (10.1-E) — o que o gate NÃO tem.** O JSON do gate não carrega
> estoque nem `city_demand` por cidade×produto (só os agregados do bloco `b2b`
> do dia final, o retrato de 1 dia em `vinputs2_dbg1.json`, séries do
> `r3_diag.coverage`, `power.by_building.products` e `r3_diag_final.export_qty`).
> Portanto **não é mensurável nos artefatos existentes** o total exato de
> toneladas presas em reserva local por cidade. O que se pode afirmar com
> precisão é (i) o teto da reserva por produto (= uma diária da demanda nominal,
> `demand_t`), (ii) a forma algébrica do travamento a partir do código e
> (iii) casos em que o gate *prova* o travamento (abaixo). Onde há estimativa,
> está marcado como tal. `wires`, `electrical_material`, `steel_structure`,
> `naval_hull` e `hardware` são `data_status: "absent"` em
> `data/definitions/energy/power_intensity_2026.json` — **não têm proxy de
> produção** pelo consumo elétrico; para esses, só há o bloco `b2b` e
> exportação/importação.

---

## 1. Diagnóstico

### 1.1 Ordem do dia e onde o estoque é alocado (lido no código)

`gdextension/src/sim/sim_day.cpp:225-299`: produção (`phase_production`, 4) →
camada nacional (`phase_national`, 4c-bis) → camada mundial (`phase_world`,
4c-ter) → income/pops (5) → `phase_trade` (6: `trade_food`, `trade_goods`,
`trade_arbitrage`; `phase.cpp:13-20`).

O contrato B2B (`trade_b2b_contracts`) roda **dentro** de `trade_national`
(`national.cpp:321`, camada nacional) e de `trade_world` (`world.cpp:145`,
camada mundial) — **depois** da produção do dia e **antes** do comércio spot
(`trade_goods`) e da arbitragem. Nessa hora o estoque de cada cidade já é o
estoque de abertura + produção de hoje − consumo de produção de hoje
(`production_day.cpp:1205-1235`).

A regra de reserva (`sellable = max(0, stock − max(0, city_demand[offset]))`)
existe em **cinco lugares** (todos com `city_demand` = capacidade **nominal** ×
insumo da receita, `trade.cpp:16-84`):

| sítio | regra | comentário |
|---|---|---|
| `b2b.cpp:610-611` | lista de vendedores do contrato | `b2b.cpp:748-750` repete no fechamento de cada lote |
| `arbitrage.cpp:78-79` | escada de ofertas (`build_offer_ladder`) | filtra vendedores usados pelo contrato nacional e mundial |
| `national.cpp:335-350` / `:413-414` | spot da camada nacional | comprador: `gap = daily·cover − (stock+in_transit)`; vendedor: `stock − daily` |
| `world.cpp:159-172` / `:250-251` | spot da camada mundial | idem |
| `goods_trade.cpp:171-172`, `:241-244`, `:281`, `:340-341` | spot doméstico | idem |
| `arbitrage.cpp:839-845` | perna de compra da arbitragem | `sellable = stock − daily` (`daily = city_demand[offset]`) |

O comprador B2B (`b2b.cpp:579-584`) usa o **mesmo** `city_demand` nominal:
`gap = max(0, flow·cover − (stock + in_transit))`; `room = min(flow, gap)`;
`cover = inventory_cover_days = 3` (`world_state.h:1708-1709`).
`flow = city_demand = capacidade nominal × receita` **mais** duas parcelas não
nominais: fertilizante da lavoura postado (`trade.cpp:63-71`) e combustível de
usina despachado (`trade.cpp:77-82`).

Estado de abertura: `goods_seed` semeia estoque de abertura dos insumos com
`W = max(kDay0GateDays=10, clamp(inventory_cover_days=3, 1, 30)) = 10 dias`
(`goods_seed.h:36,40`, `goods_seed.cpp:29-32`) da capacidade nominal dos
consumidores da cidade (`goods_seed.cpp:876-928`). Ou seja, no dia 0 a maior
parte dos insumos da cadeia nasce com **10 dias nominais** em estoque — contra
um alvo de compra de 3 dias (`b2b.cpp:582-583`).

### 1.2 Causa (a) — a reserva é `stock − city_demand` nominal

`city_demand` (`trade.cpp:16-84`) é capacidade nominal × insumo da receita;
não usa `operating_of` (`cost.cpp:55-80`, `last_utilization` com piso 5%) nem
venda/consumo realizado. Assim:

- uma cidade com capacidade nominal grande mas **parada** (sem caixa, sem
  insumo, sem obra) reserva 1 dia inteiro dessa capacidade imaginária;
- enquanto `stock ≤ city_demand`, `sellable = 0`: **todo** o estoque fica
  preso, mesmo que a indústria local não vá consumir nada;
- combinado a (b): o comprador só aparece com `stock < 3·city_demand`; entre
  `1·city_demand` e `3·city_demand` o vendedor vende só o excedente de 1 dia e
  o comprador posta a demanda nominal inteira. Acima de `3·city_demand` não há
  comprador nenhum (zona morta).

### 1.3 Causa (b) — pedido explosivo (e a zona morta) em `b2b.cpp:582-584`

`gap = max(0, flow·3 − (stock + in_transit))`, `room = min(flow, gap)`, com
`flow = city_demand` nominal. A álgebra é binária:

- `stock + trânsito ≤ 2·flow` → `room = flow` (a **capacidade nominal inteira**,
  não o déficit);
- `stock + trânsito ≥ 3·flow` → `room = 0` (nem quando o insumo falta na
  cidade vizinha).

Logo não é "só quando zera": com qualquer estoque abaixo de 2 dias nominais o
pedido já é o nominal pleno. Com `stock≈0` (wires, chassis, sensores, `engine`
it.1) o pedido postado é a capacidade nominal de todos os consumidores —
inclusive os parados — e o lote fecha em `blocked_cash`/`blocked_fleet`/
`blocked_port` (`arbitrage.cpp:262,274,301-317`; fecho em `b2b.cpp:991-1093`).
O pedido gigante bloqueado polui o sinal (`posted_t`) e não devolve nada ao
estoque: trava auto-sustentada.

### 1.4 Causa (c) — ordem dos prédios em `production_day.cpp:601-603`

`for (const int bi : local_buildings)` percorre `ws_.buildings_by_city[ci]`
**em ordem de índice** e cada prédio consome insumo na hora, de forma gulosa:
`scale = min(1, stock/needed)` e `stock -= used`
(`production_day.cpp:1163-1220`). A ordem de índice é ordem de criação:
bootstrap/seed → `seed_goods_day0` (cadeia do `car`, inclui
engine/chassis/tires/batteries; `definitions_loader.cpp:695`) →
`seed_vehicle_day0` (truck/ship/plane; `:703-705`) → `seed_vehicle_inputs_day0`
(`:709-711`). Quem chega antes come inteiro; quem chega depois cobra a sobra.
O resultado é determinístico, mas arbitrário: não olha valor, preço, margem
nem prioridade declarada. Foi o que permitiu à `car` (semeada antes) absorver
o `engine` todo na it.1 (`engine` produzido 24,22 t/d = `car` 24,22 t/d,
`vinputs_diagnosis.md` §2.2).

### 1.5 Dados dos gates (dia final, bloco `b2b`, t/d)

`base` = `vseed_on90.json` (R8.6 ON); `it1` = `vinputs_on90.json`;
`it2` = `vinputs2_on90.json` (R8.7 it.2, HEAD `5a88c267`).

| produto | base dem/post/mat | it1 dem/post/mat | it2 dem/post/mat | it2 bloqueios (caixa/frota/cais) | preço base→it2 |
|---|---|---|---|---|---:|
| `wires` | 99,13 / 99,07 / 0,956 | 100,73 / 100,63 / 0,798 | **161,81 / 161,77 / 0,296** | **107,11 / 25,29 / 12,20** | 30,0 → 33,1 |
| `electrical_material` | 8,39 / 0 / 0 | 8,90 / 0 / 0 | 13,07 / **0 / 0** | 0 / 0 / 0 | 0 (sem negócio) |
| `steel_structure` | 3,94 / 0 / 0 | 1,99 / 0 / 0 | 7,37 / **0 / 0** | 0 / 0 / 0 | 0 (sem negócio) |
| `naval_hull` | 5,07 / 0,50 / 0,495 | 6,44 / 0 / 0 | **10,58 / 5,69 / 0,009** | **0 / 0 / 0** | 109,7 → 139,9 |
| `engine` | 66,01 / 19,07 / 16,88 | **76,84 / 76,40 / 0,717** | 84,79 / 59,11 / **50,302** | it2: 5,78 / 0,25 / 0,36; it1: **26,41 / 50,32** | 131,0 → 117,2 (it1) → 154,4 (it2) |
| `sensors` | 8,43 / 8,20 / 6,376 | 9,87 / 1,38 / 1,376 | **13,62 / 9,62 / 2,741** | 6,88 / 1,16 / 0 | 4778 → 4511 |
| `chassis` | 57,62 / 13,71 / 11,979 | 67,94 / 29,21 / 29,147 | **71,72 / 65,08 / 4,646** | **27,90 / 39,01 / 52,29** | 74,2 → 69,0 |
| `batteries` | 82,13 / 12,97 / 12,97 | 96,64 / 29,46 / 28,389 | 96,07 / 35,30 / 34,998 | 0,04 / 0,04 / 0,26 | 57,7 → 62,9 |
| `tires` | 57,62 / 57,36 / 0,5155 | 67,94 / 34,01 / 33,891 | 71,72 / 55,56 / **46,644** | 2,22 / 4,94 / 4,27 | 137,0 → 152,2 |
| `rubber` | 31,50 / 30,86 / 3,252 | 46,43 / 43,38 / 10,684 | 51,40 / 48,06 / 12,000 | 22,03 / 5,40 / 11,95 | 34,1 → 47,6 |
| `mechanical_parts` | 58,48 / 0,97 / 0,935 | 65,14 / 2,62 / 2,292 | 119,44 / 23,27 / 22,301 | 0,70 / 0,01 / 0,28 | 20,6 → 22,0 |
| `hardware` | 3,92 / 0 / 0 | 3,92 / 0 / 0 | 9,80 / 9,80 / **0** | 0 / 0 / 0 | 0 (sem negócio) |

`vinputs2_dbg1.json` (d1, mesmo build): `electrical_material` demand 5,00 /
posted **0**; `steel_structure` demand 10,00 / posted **0**; `hardware` 10,00 /
10,00 / mat 0; `naval_hull` 4,00 / 2,42 / mat 2,272; `wires` 153,03 / 45,01 /
mat 45,006; `engine` 57,08 / 18,61 / mat 18,606. (O d1 é exceção: o estoque de
abertura de 10 dias de `goods_seed` ainda não foi drenado.)

Resumo global do d90 (todos os 61 produtos não-alimentos com `demand_t > 0`):
59 com `posted_t > 0`; 57 com casado > 0; **54 com algum bloqueio**; 26 dos 57
com casado/postado < 50%; 2 com postado > 0 e casado = 0 (`fuselage`,
`hardware`); 2 com demanda > 0 e **postado = 0** (`electrical_material`,
`steel_structure`). Exportações 90 d (`r3_diag_final.export_qty`): `wires`
262,58 t; `electrical_material` 22,12; `steel_structure` 0,00; `naval_hull`
15,57; `engine` 1376,23; `sensors` 75,25.

### 1.6 Quem perde o quê

**Teto da reserva local por produto** (= uma diária da demanda nominal; a
reserva real é `min(stock, city_demand)` e não pode passar disso): `wires`
161,81; `mechanical_parts` 119,44; `batteries` 96,07; `engine` 84,79; `tires`
71,72; `chassis` 71,72; `rubber` 51,40; `sensors` 13,62; `electrical_material`
13,07; `naval_hull` 10,58; `hardware` 9,80; `steel_structure` 7,37 (t/d).
Onde o estoque da cidade produtora é menor que `city_demand`, **100% dele**
está preso.

- **`naval_hull` — travamento (a) provado pelo gate.** Postado 5,69, casado
  0,009, bloqueios **zero**. Como o bloqueio é zero, o que sobrou do postado
  não fechou por ausência de vendedor: pela `b2b.cpp:610`, "nenhum vendedor"
  significa `stock ≤ city_demand` em todas as cidades com estoque (a
  `arbitrage.cpp:78` também filtra pelo mesmo `sellable`). Logo ~100% do
  estoque mundial de `naval_hull` estava dentro da reserva local no d90 —
  o valor absoluto do estoque não está no gate. Quem perde: os estaleiros que
  postam 5,69 t/d (o `cargo_ship` it.2 realizou 15,74% da capacidade; base
  24,68%).
- **`engine` na it.1 — (a) + (b) + (c).** Demanda 76,84, postado 76,40, casado
  0,717; bloqueio caixa 26,41 + frota 50,32 ≈ 100% do postado. Produção proxy
  24,22 t/d = `car` 24,22 t/d (captura local, causa (c)); a reserva nominal da
  cidade produtora (consumo nominal de `car`+veículos) zerava o `sellable`
  inter-cidade; o comprador de fora postou a demanda nominal inteira e não
  tinha caixa/frota para um lote desse tamanho. Na it.2 o preço subiu de 117,2
  para 154,4, casado 50,30 (85% do postado), com a `car` ainda consumindo
  26,83 t/d contra 24,58 t/d produzidos (proxy; sobra 23,47 t/d do casado após
  a proxy da `car`, fora o proxy de estoque).
- **`wires` — (b) domina, (a) na margem.** Postado 161,77 = demanda 161,81
  (pedido nominal pleno). Bloqueios: caixa 107,11 (66,2% do postado), frota
  25,29 (15,6%), cais 12,20 (7,5%) = **89,4%**; casado 0,296 (0,18%). Sobram
  17,18 t postadas sem classificação de bloqueio (esgotamento de `sellable` ou
  teto de embarques — não separável sem dado por cidade). A reserva de 1 dia
  nominal por cidade produtora é o teto de 161,81 t/d de estoque preso; a
  oferta de `wires` é 1:1 com `copper_ingot` numa única receita
  (`recipes.json`, `wires_a`) e não tem proxy elétrico (`absent`).
- **`sensors` / `chassis` — mistura.** `sensors`: 9,62 postado, 2,741 casado
  (28,5%), bloqueio 6,88 caixa + 1,16 frota (83,6% do postado); produção proxy
  0,688 t/d contra demanda nominal 13,62 (oferta física é o gargalo principal
  — a reserva soma ao pedido nominal). `chassis`: 65,08 postado, 4,646 casado
  (7,1%), bloqueios 27,90/39,01/52,29; proxy de produção 28,43 t/d.
- **`electrical_material` e `steel_structure` — ver 1.7: não é a reserva.**
- **Cadeia de comida (fertilizante/fosfato/gás/carvão):** volume enorme e
  reserva nominal aplicada igual (ver §3.2): fertilizante no d90 postado
  710.274, casado 155.719 (**21,92%**; base 21,12%, it.1 23,30%); fosfato
  285.101 / 170.394 (59,77%); gás 611.360 / 156.090 (25,53%); carvão 1.494.405
  / 415.996 (27,84%). É a maior fatia de `posted_t`/`matched_t` do mundo e o
  maior risco de regressão alimentar da leva.

### 1.7 Achado que corrige a premissa: `electrical_material` e `steel_structure` têm `posted_t = 0`

Para os dois bens que a pendência cita como "casando 0", o gate mostra algo
mais forte que reserva travada: **não há comprador postando**.

- `electrical_material`: demanda nominal 13,07, **postado 0**, casado 0 no d90
  e no d1 (`dbg1`: 5,00 / 0); o retrato diário do `r3_diag.coverage` não tem
  dia com postado/casado > 0 em 90/90 dias.
- `steel_structure`: demanda 7,37, **postado 0**, casado 0; idem no d1
  (10,00 / 0) e 0/90 dias no `coverage`.

Pelo código (`b2b.cpp:582-584`), `posted > 0` exige `stock + trânsito <
3·city_demand` na cidade compradora. Com o estoque de abertura de **10 dias
nominais** do `goods_seed` (`goods_seed.cpp:29-32,876-928`) e consumo real de
estaleiros/aviões muito abaixo da capacidade nominal, esses bens ficam acima
de 3 dias nominais em todas as cidades que os demandam — ninguém posta. A
produção dos estaleiros/aviões que consome `electrical_material` e o canteiro
que consome `steel_structure` direto do estoque (`construction.cpp:544-548,
619-631`, fora de `city_demand`) não bastam para drenar o estoque até
`3·city_demand`.

Consequência de desenho, dita sem rodeio: **mudar só a regra de venda/reserva
não faz `electrical_material` nem `steel_structure` casarem > 0 no B2B** — não
há pedido. Para eles, "casar > 0" exige ou (i) redefinir o critério (ex.: venda
local realizada da planta semeada, ou estoque vendável > 0), ou (ii) uma
segunda alavanca no lado comprador que reduza a cobertura de abertura/alvo
(ex.: `cover` de 3 d ou o `W=10 d` do seed), o que sai do escopo desta leva e
mexe no estoque de abertura do mundo (risco de pin e de inflação de insumos).
Ver §4 e §5.

---

## 2. Opções de desenho

Todas afetam **todos os 61 produtos não-alimentos** que hoje passam pelo
contrato/spot (a comida calórica fica fora do B2B, `b2b.cpp:574`, mas os
insumos da comida — fertilizante, fosfato, gás, carvão, diesel, óleo,
químicos — não). Todas ficam atrás de flag nova **`rework.b2b_allocation`**
(default **false** em `data/definitions/economy/rework.json` e no loader, como
`vehicle_inputs`/`vehicle_pop_demand`); OFF = caminho atual expressão por
expressão (pin `5e1dde01/8b74135f` preservado).

### (a) Reserva proporcional à demanda local REALIZADA (média móvel)

- **Mecanismo:** trocar `city_demand[offset]` na reserva do vendedor
  (`b2b.cpp:610,748`; `arbitrage.cpp:78`) por `r_i = α · média_móvel_N(uso
  local realizado)`, com piso pela régua operada `city_operated_input_demand()`
  (`trade.cpp:86-139`, piso 5% de `operating_of`) e teto em `city_demand`.
  "Uso local realizado" = `market.sold` da cidade (consumo industrial + pops
  já contabilizado em `production_day.cpp:1210` e `consume.cpp`), excluindo
  exportação. Variante sem estado novo (mais barata): usar a fórmula D16 já
  escrita em `arbitrage.cpp:1293-1316` (`daily_ref = max(local_demand +
  operated_input, sold_prev)`, sem janela), que hoje só roda na perna de
  venda da arbitragem (`arb_sell=false` por D17, `rework.json`).
- **Prós:** ataca a causa conceitual (reserva p/ capacidade parada); é
  auto-focalizada — cadeias ativas (fertilizante, energia) têm uso local real
  alto e mantêm reserva; cadeias paradas (naval_hull na cidade do estaleiro,
  engine na cidade da `car` ociosa) liberam estoque; com `α` e janela
  declarados não há número mágico escondido.
- **Contras:** a demanda realizada é **endógena ao estoque** — quando a planta
  local é estrangulada, o realizado cai, a reserva cai, o B2B leva o estoque e
  a planta volta a ficar sem insumo (retroalimentação negativa); o piso
  operado (5%) só amortece. Exige estado novo por cidade×produto (anel de N
  dias) se for média móvel → chaves aditivas de save **só com a flag ON**
  (sem bump de versão) e custo de memória (cidades×produtos×N). Oscilação de
  estoque/preço entre dias.
- **Risco de pin:** médio-alto com ON (a reserva muda em todas as cidades);
  **zero com OFF**.
- **Escopo:** todos os 61 bens não-alimentos; se aplicado só ao contrato B2B
  (sites `b2b.cpp` + escada `arbitrage.cpp:78`), o spot nacional/mundial e a
  arbitragem seguem a regra antiga — assimetria declarada a medir.

### (b) Leilão / pró-rata sem reserva (determinístico)

- **Mecanismo:** eliminar a reserva; quando o B2B pede estoque de uma cidade,
  dividir o estoque disponível entre demanda local (alvo operado) e pedidos
  B2B pro-rata aos pedidos (`stock · pedido_B2B / (pedido_B2B + alvo_local)`),
  desempate por índice de cidade/produto. Liquidação pelo mesmo `settle_shipment`.
- **Prós:** elimina o privilégio estático da reserva; não usa média móvel nem
  estado novo; determinístico; alinhado a "quem pede mais leva mais".
- **Contras:** o "pedido local" **não existe como pedido** — a produção local
  consome antes do B2B (`sim_day.cpp:225` vs `:232`); o que se chama de demanda
  local é a necessidade de amanhã, sem preço nem lote hoje. Pró-rata com alvo
  nominal herda o problema de (a) ao contrário (capacidade parada "compra" na
  partilha); com alvo operado exige a mesma régua. Pode deixar a indústria
  local sem insumo amanhã (o B2B embarca hoje). Interage com os cinco sítios de
  reserva (se só o contrato muda, spot e arbitragem seguem outro critério e
  compram o que sobrou). Complexidade de explicação e de teste maior.
- **Risco de pin:** alto com ON; zero com OFF.
- **Escopo:** 61 bens; mexe também na regra de oferta da escada
  (`arbitrage.cpp:78`) e no fechamento (`b2b.cpp:748`).

### (c) Reserva com teto: `min(city_demand, X% · stock)`

- **Mecanismo:** `reserve_i = min(city_demand_i, X · stock_i)` (ex.: X = 0,5),
  um `min` a mais em `b2b.cpp:610,748` e na escada. Sem estado novo.
- **Prós:** mudança mínima, determinística, trivial de reverter; resolve o
  caso "estoque ≤ reserva" imediatamente (naval_hull: libera (1−X) do estoque
  de cada cidade baixa).
- **Contras:** libera uma fatia fixa de **todo** o estoque de **todo** bem em
  toda cidade com estoque < `city_demand` — choque global no dia 1 (preços e
  disponibilidade); X é um número novo de calibração (`declared:balancing`);
  pode esvaziar a proteção local de cadeias ativas; não resolve (b) (o pedido
  continua nominal pleno) nem (c).
- **Risco de pin:** médio-alto com ON (liberação maciça); zero com OFF.
- **Escopo:** 61 bens; se restrito ao contrato B2B, não toca spot/arbitragem.

### (d) Corrigir só o pedido explosivo (b) e manter a reserva

- **Mecanismo:** manter `sellable = stock − city_demand`; mudar o lado
  comprador (`b2b.cpp:579-584`) para usar um `flow` **operado/realizado** em
  vez da capacidade nominal: `flow_ref = min(city_demand, operated_capacity +
  parcela_lavoura + parcela_usina)`, onde `operated_capacity` é a soma da
  régua operada `city_operated_input_demand()` reduzida das duas parcelas não
  nominais (`trade.cpp:63-82`) — **não** substituir `city_demand` inteiro por
  `operated_input`, senão a demanda de fertilizante (lavoura) e de combustível
  de usina (energia) some e a cadeia de comida quebra. `gap = max(0,
  flow_ref·cover − (stock + trânsito))`, `room = min(flow_ref, gap)`.
  Alternativa equivalente: manter `flow` nominal no `gap` e limitar
  `room = min(flow_ref, gap)` (o teto do pedido diário vira o operado).
- **Prós:** mata os bloqueios por pedido nominal gigante (wires 89,4%
  bloqueado; chassis; sensors; `engine` it.1 ~100%); faz `posted_t` voltar a
  ser sinal de falta real; sem estado novo; poucas linhas; determinístico;
  preserva a proteção local da reserva (cadeia de comida e energia ficam com
  a mesma reserva).
- **Contras:** não libera o `sellable` (naval_hull continua 0,009; o teto de
  reserva continua o mesmo); **não cria postado para `electrical_material`/
  `steel_structure`** (com flow operado o gap fica ainda mais negativo);
  reduz o pedido de bens cuja capacidade nominal é muito acima da utilizada
  (é o objetivo, mas muda o volume contratado de todos os bens); interage com
  `b2b_contract_demand`/`production_day` que usam o casado como sinal (F2:
  `production_day.cpp:470-491`, `b2b.cpp:296+`).
- **Risco de pin:** médio com ON; zero com OFF.
- **Escopo:** 61 bens (lado comprador).

### (e) Rateio determinista de insumo escasso entre prédios da MESMA cidade

- **Mecanismo:** atacar (c) isoladamente. Em `production_day.cpp:601-603`, em
  vez de consumo guloso por ordem de índice, fazer duas passadas por cidade:
  (1) calcular a necessidade de cada prédio para cada insumo (`batch ×
  input_qty`, já com `margin_scale`, eficiência e energia); (2) para cada
  insumo, se `stock < soma_das_necessidades`, fator comum `stock/soma` aplicado
  a todos os prédios; (3) produzir e creditar saídas. Para preservar a
  corrente do mesmo dia (insumo produzido na cidade e consumido por outra
  planta no mesmo dia, `production_day.cpp:1229`), ordenar os prédios por
  **nível topológico** do DAG de receitas (produtor antes de consumidor) e
  ratear apenas entre prédios do mesmo nível (ex.: `car` × `truck` dividem o
  `engine` pro-rata em vez de a `car` comer tudo). Determinismo garantido por
  ordenação estável (nível, id do prédio).
- **Prós:** elimina a arbitrariedade da ordem de semeadura; determinístico;
  endereça diretamente a captura do `engine` pela `car` (it.1: 24,22 = 24,22;
  it.2: 26,83 de `car` contra 24,58 produzidos); não toca dinheiro/preço;
  isolável em flag própria ou dentro da mesma flag.
- **Contras:** código médio-grande; muda a produção de **toda** cidade com
  ≥ 2 consumidores do mesmo insumo (toda a economia); exige sort topológico
  estável e testes de conservação por cidade; pode reduzir bens finais de
  maior valor em favor de intermediários (muda preços, renda, PIB); interage
  com o ramo de bootstrap/sold_prev e com a semeadura; não resolve (a) nem (b)
  sozinho.
- **Risco de pin:** alto com ON (produção global muda); zero com OFF.
- **Escopo:** todos os insumos compartilhados por ≥ 2 prédios na mesma cidade
  (não é só 61 bens: é o mapa cidade×insumo inteiro).

### Recomendação: combinação mínima **(d) + (a)**, atrás de `rework.b2b_allocation` default OFF

1. **`rework.b2b_allocation`** (default **false**, `rework.json` + loader,
   config de mundo novo; OFF sem nenhuma chave nova em save/status, sem fase
   nova, expressão por expressão igual ao HEAD; OFF 10 d deve reproduzir
   `5e1dde01…`/`8b74135f…`).
2. **Escopo mínimo da flag nesta leva:** só o **contrato B2B** — `b2b.cpp`
   (comprador `:579-584`, vendedor `:610-611` e fechamento `:748-750`) e a
   escada `arbitrage.cpp:78-79` (senão a escada continua filtrando vendedores
   pelo `sellable` antigo). Spot nacional/mundial (`national.cpp`, `world.cpp`),
   spot doméstico (`goods_trade.cpp`) e perna de compra da arbitragem
   (`arbitrage.cpp:839-845`) **ficam com a regra atual** nesta leva,
   declaradamente; medir a assimetria no mesmo gate antes de decidir expandir.
3. **Componente (d):** no comprador, `room` usa `flow_ref` operado (régua
   operada + parcelas de lavoura/usina preservadas). Sem estado novo.
4. **Componente (a):** no vendedor, reserva `r_i = α · daily_ref` com
   `daily_ref` da fórmula D16 já existente (`max(local_demand +
   city_operated_input_demand, sold_prev)`, `arbitrage.cpp:1309-1310`),
   **sem** anel de média móvel na primeira medição (estado zero); `α`
   declarado (proposta inicial: 1,0 dia, igual ao `city_demand` de hoje, para
   comparar só a troca de régua; se o dono quiser média móvel N = 10 d, o anel
   entra aditivo só com a flag ON). Teto: `r_i ≤ city_demand_i`.
5. **Por que essa combinação é a mínima com chance real:**
   - (d) é o único item que remove os 89,4% de bloqueio de `wires` (161,77
     postado → pedido operado) e o excesso de `chassis`/`sensors`/`engine` —
     sem ele, `wires` casado > 10 t/d não é crível (hoje 0,296, com 66% do
     postado bloqueado por caixa);
   - (a) é o único item que libera `naval_hull` (postado 5,69, casado 0,009,
     bloqueio 0 → falta vendedor) sem soltar uma fração arbitrária de todo o
     estoque (o que (c) faria) e sem desmontar a proteção das cadeias ativas
     (fertilizante/energia têm uso local real e mantêm reserva; estaleiro
     parado e `car` ociosa têm uso realizado baixo e liberam);
   - (e) endereça a ordem (c), mas não é necessário para os dois sintomas
     medidos (`wires` bloqueio e `naval_hull` vendedor) e tem o maior raio de
     explosão (produção global). **Fica fora desta leva**, em flag própria
     (`rework.city_input_rationing`, sugestão de nome), disparada só se após
     (d)+(a) o gate mostrar `truck` output_avg30 < 2,0 t/d ou a proxy de
     `car` ainda consumindo > 90% do `engine` produzido no d90;
   - (b) e (c) ficam rejeitadas: (b) é redesenho grande com demanda local sem
     pedido real; (c) é choque global de estoque por um parâmetro mágico.
6. **O que a combinação NÃO resolve (10.1-E):** `electrical_material` e
   `steel_structure` continuam com postado 0 (problema do comprador/estoque de
   abertura, §1.7). O critério "semeadas casando > 0" precisa ser redefinido
   ou ganhar uma sonda do lado comprador própria (ver §4 e §5).

---

## 3. Impacto

### 3.1 Escopo e conservação

- A flag mexe em **61 bens** não-alimentos; `posted_t` total do d90 = 3,40 Mt/d
  e casado 0,93 Mt/d, dominados por insumos da comida/energia. Qualquer
  mudança em (d)/(a) muda `posted_t` de quase todos os bens e, por
  consequência, o casado, o frete (`shipments_by_layer`), o caixa dos grupos
  (`b2b_spend_note`), preços e o sinal de produção (`b2b_contract_demand` /
  F2, `production_day.cpp:470-491`).
- Conservação: nenhum sítio proposto cria/destrói estoque, dinheiro ou
  obrigação; (a)/(d) só mudam o **limite** de quanto o vendedor libera e
  quanto o comprador pede antes do mesmo `settle_shipment`.
- Save: com (d) sozinho, **nenhuma chave nova**. Com (a) sem anel, nenhuma
  chave nova. Com anel de média móvel, chaves aditivas por cidade×produto
  gravadas **só com a flag ON** (contrato de `vehicle_pop_demand`, sem bump).
  i18n: nada de texto de UI nesta leva.

### 3.2 Food gate e cadeia de comida/energia

O B2B não aloca comida calórica (`b2b.cpp:574`), mas aloca os insumos que a
produzem e com volumes 3-4 ordens de grandeza acima dos insumos de veículo.
Medido nos gates (d90, `b2b`):

| insumo da comida/energia | base post/mat (%) | it1 post/mat (%) | it2 post/mat (%) | preço base→it2 |
|---|---|---|---|---|
| `fertilizer` | 696.614 / 147.124 (21,12%) | 709.546 / 165.353 (23,30%) | 710.274 / 155.719 (**21,92%**) | 15,08 → 15,35 |
| `phosphate` | 281.265 / 158.084 (56,20%) | 281.407 / 165.928 (58,96%) | 285.101 / 170.394 (59,77%) | 8,68 → 7,91 |
| `gas` | 611.157 / 156.328 (25,58%) | 613.137 / 160.575 (26,19%) | 611.360 / 156.090 (25,53%) | 17,41 → 17,79 |
| `coal` | 1.484.420 / 391.029 (26,34%) | 1.458.748 / 433.971 (29,75%) | 1.494.405 / 415.996 (27,84%) | 9,11 → 9,17 |

Food gate v2 (`food_gate.below_gate/mean/median`): base **28/179**, média
0,9640872; it.1 **23/179**, 0,9644947; it.2 **27/179**, 0,9539059, mediana
1,0. Entre base e it.2 trocaram 5 nações para baixo (UGA, SWZ, SOM, BWA, LSO)
e 6 saíram (LCA, DMA, VCT, HTI, PAN, USA). A it.2 já está pior que a base na
média (−0,0102) — este é o patamar de ruído de trajetória a respeitar.

Critérios K3/K9 da `seasonal_credit.md` §9 (referência D-144 `money_gate90c`:
K3 fertilizante casado/postado 24,69%, K9 food gate 23/179; a nota 9.1 já
declara os limites literais superados e não aprovadores): nos snapshots desta
leva o fertilizante está em 21,92% (it.2) e o food gate em 27/179; a leva deve
**não piorar** esses valores além do ruído (proposta concreta em §4).

Cuidado de desenho (d): `city_demand` inclui `agriculture_fertilizer_demand_posted`
e `power_fuel_demand` (`trade.cpp:63-82`, `agriculture_demand.h:136` usa o
mesmo `stock_days`). Trocar `city_demand` inteiro pela régua operada
**apagaria** esses pedidos (fertilizante da lavoura e combustível da usina) —
a proposta (d) os preserva somando-os à parte operada; isso precisa de teste
unitário (fertilizante postado > 0 com a flag ON).

### 3.3 Cadeias que hoje dependem da reserva local

A reserva protege a produção de **amanhã**: o consumo local acontece antes do
B2B no dia seguinte (`sim_day.cpp:225` vs `:232`), então o B2B de hoje pode
levar o estoque que a industria local iria comer amanhã. Ficam expostas, mais
que as outras, as cidades com grande consumo nominal local e pouco realizado:
cadeia automotiva (`engine`/`chassis`/`tires`/`batteries` na cidade da
`car` e de truck/ship/plane), estaleiros (`naval_hull`, `electrical_material`,
`sensors`), eletroeletrônica (`wires`) e qualquer insumo cujo `city_demand` é
grande por capacidade instalada ociosa. (a) com piso operado + teto nominal +
`α = 1 dia` deve conter a perda para cadeias ativas; o gate precisa olhar
`truck`/`cargo_ship`/`cargo_plane` e `car` (proxy), não só os insumos.

### 3.4 Preços

`phase_prices` reage a estoque, oferta, demanda e custo depois do comércio
(`sim_day.cpp:317-319`). No it.2 os preços já divergiram da base: `engine`
131,0 → 154,44; `tires` 137,0 → 152,17; `fertilizer` 15,08 → 15,35; `sulfur`
8,84 → 7,38; `chemicals` 30,68 → 28,56. Os 10 bens mais comercializados do
d90 por casado (t/d) — `coal` 415.996, `phosphate` 170.394, `gas` 156.090,
`fertilizer` 155.719, `oil` 20.045, `chemicals` 3.593, `plastic` 2.277,
`cotton` 2.205, `diesel` 2.196, `sulfur` 1.792 — são o alvo da sonda de
estabilidade de preços (§4). Mudança de oferta de `wires`/`engine`/`chassis`
pode repercutir nesses preços via custo de insumo (ex.: `wires` é insumo de
`engine`/`micromotor`/`electrical_material`; `engine`/`chassis` entram em
veículos e portanto em fretes).

### 3.5 Renovação de frota

`vinputs2_on90_trace.jsonl`: compras m1 252,8933, m2 57,1204, m3 51,4113;
regime m2+m3 = 108,5317 em 60 d → projeção 162,7976 / baixas 1.069,5262 =
**15,22%** (base 11,65%, it.1 5,45%). Compras totais 90 d 361,4250 (33,79% das
baixas, inclui o burst de abertura). O alvo ≥ 20% exige regime ≥ ~213,9
comprados em m2+m3 (60 d). O que sustenta o regime são `truck`/`cargo_ship`/
`cargo_plane` vendendo (output avg30 d90: `truck` 0,9573 t/d; `cargo_ship`
realizado 15,74% da capacidade; `cargo_plane` 0%) e a aquisição de frota
depende dos veículos vendáveis no mercado local/exportação — a alocação
corrigida de insumos (sem bloqueio de caixa/frete no pedido nominal e sem
`car` comendo todo o `engine`) é o que pode mover esse número.

### 3.6 Como o gate 90 d mede cada risco

| risco / meta | campo do gate | onde |
|---|---|---|
| conservação / determinismo | `gate_ok`, `invariant_violations`, `stalled_days`, `bankruptcies`, `bank_money_reconcile.ok`, `balance.invariant.ok`, `drift`, `trajectory_sha256`, `status_sha256`, `save_sha256` | `vinputs2_on90.json` (e sonda OFF 10 d) |
| OFF = pin | hashes OFF 10 d = `5e1dde01…` / `8b74135f…` | `vinputs2_off10.json` |
| `wires` casado | `b2b.matched_national_t.wires + matched_world_t.wires` (d90; hoje 0,296) | `vinputs2_on90.json` |
| `electrical_material` / `steel_structure` | `b2b.posted_t`, `matched_*` (hoje 0) | idem |
| `naval_hull`/`sensors`/`chassis`/`engine` | `b2b.{demand,posted,matched_national,matched_world,blocked_cash,blocked_fleet,blocked_port}_t`, `price_avg` | idem |
| renovação de frota | `fleet_acquisition_diag.vehicles_bought_end`, `vehicles_retired_implied`, `vehicles_bought_domestic_delta`, `vehicles_bought_abroad_delta`; série diária em `vinputs2_on90_trace.jsonl` (`bought_total`) | ambos |
| veículos finais | `goods_diag.{truck,cargo_ship,cargo_plane}.daily[].output_units`, `output_avg30_by_nation`, `capacity_avg30_by_nation`, `realized_over_capacity_avg30` | `vinputs2_on90.json` |
| `engine` car × frota | proxy `power.by_building.products` × `power_intensity_2026.json` (`/0,5` para `engine`; `/0,8` para `car`/`truck`) | idem (nota: `wires`, `electrical_material`, `steel_structure`, `naval_hull`, `hardware` sem proxy) |
| food gate | `food_gate.below_gate`, `.mean`, `.median`, `.nations`, `.below` | idem |
| fertilizante/fosfato/gás/carvão (K3/K10) | `b2b` desses produtos; `food_chain`, `agri_diag.days[].fertilizer_today_t` (K1/K2); `r3_diag_final.export_qty/import_qty` | idem |
| preços | `b2b.price_avg`, `price_avg_national`, `price_avg_world` | idem + sonda 20 d |

---

## 4. Critérios de aceite

1. **OFF = pin.** Sonda OFF 10 d (`vinputs2_off10.args`, mesmo build):
   `gate_ok=true`, 10/10 d, 0 violações/travados; `trajectory_sha256 =
   5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`,
   `status_sha256 = 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`
   (e `save_sha256 = 965c0798…`) idênticos ao HEAD. Teste unitário novo
   provando OFF inerte (nenhuma chave nova em save/status; mesmo resultado do
   caminho atual em fixture B2B).
2. **Gate ON 90 d** (`vinputs2_on90.args` + `rework.b2b_allocation=true`,
   mesmas 7 flags), todas obrigatórias:
   - `gate_ok=true`, 90/90 d, `stalled_days=0`, `invariant_violations=0`,
     `invariant_daily_delta_ticks_max_abs=0`, `bankruptcies=0`,
     `service_bankruptcies=0`, `bank_money_reconcile.ok=true`,
     `balance.invariant.ok=true`, `drift` abaixo do limite vigente
     (0,0236224);
   - **renovação de frota** de regime (m2+m3, eq. 90 d) **≥ 20%** (≥ 213,9
     comprados em m2+m3 com as baixas do run; hoje 15,22%);
   - **`wires` casado d90 > 10 t/d** (`matched_national_t + matched_world_t`;
     hoje 0,296);
   - **`electrical_material` e `steel_structure` semeadas casando > 0** — ver
     §1.7 e §5: com o critério literal vigente (B2B, d90) os dois têm
     `posted_t = 0` e **nenhuma mudança só no `sellable` (a)/(c) o cumpre**;
     condição de aceite precisa ser redefinida pelo dono (opções em §5-Q1).
     Para a combinação (d)+(a) proposta, o esperado é `posted_t` continuar 0
     nesses dois bens (declarado, não é regressão);
   - **food gate dentro do ruído:** contra o par ON/OFF 90 d do mesmo build
     (ou, na falta dele, contra it.2 27/179 e média 0,9539): `below_gate ≤
     29/179` e `|Δmean| ≤ 0,005`; fertilizante casado/postado d90 **não
     abaixo de 21,92% − 1 p.p. (= 20,9%)** e fosfato/gás/carvão dentro dos
     mesmos limites de ruído relativo (K3/K9/K10 da `seasonal_credit.md` como
     referência complementar, com a ressalva da nota 9.1); `agri_diag`
     fertilizante do dia (K1/K2) sem queda > 1%.
3. **Sonda adicional de 20 d (estabilidade de preços).** Par ON × OFF do mesmo
   build, 20 d, medindo `b2b.price_avg` (e `price_avg_national`/`_world`) dia
   a dia dos **10 bens mais comercializados do d90** (`coal`, `phosphate`,
   `gas`, `fertilizer`, `oil`, `chemicals`, `plastic`, `cotton`, `diesel`,
   `sulfur`): reportar média/mediana/p10/p90 da janela e o Δ ON−OFF. Critério
   proposto (a confirmar pelo dono): nenhum bem com `|Δmédia| > 10%`, nenhum
   com `|Δp90| > 15%`, e `gate_ok`/0 violações na sonda; registrar também o
   mesmo para `engine`, `tires`, `wires`, `aluminum_ingot` como leitura.
4. **Testes unitários** (`sim_unit_tests`, `gdextension/tests/`): caso OFF
   inerte; caso ON (d) com estoque zero não posta mais que `flow_ref`; caso
   ON (d) preserva pedido de fertilizante da lavoura e combustível de usina;
   caso ON (a) libera reserva com uso local realizado baixo e mantém reserva
   com uso local alto; conservação (estoque/dinheiro) nos dois caminhos.
   Gate: `sim_unit_tests` exit 0 e `tools/economy_integration_test.gd` /
   `economy_ai_test.gd` / `population_demo_test.gd` verdes por afetarem
   contrato/núcleo.
5. **Revisão:** mudança de contrato/dados → pedir revisão ao `qa-docs` antes
   do commit.

---

## 5. Perguntas abertas ao dono

- **Q1 — critério de `electrical_material`/`steel_structure`.** O gate prova
  `posted_t = 0` (d90 e d1; 0/90 dias no `r3_diag.coverage`) porque o estoque
  de abertura é 10 dias nominais (`goods_seed`) e o alvo de compra é 3 dias.
  Nenhuma regra de `sellable` cria pedido. A aceitação deve virar (a) "venda
  local/estoque vendável da planta semeada > 0", (b) "casado em qualquer dia
  do horizonte" (improvável sem mudar o lado comprador), ou (c) incluir uma
  alavanca de lado comprador (ex.: reduzir `cover` ou `W` para bens sem
  consumo realizado)? Recomendo (a) nesta leva, com (c) como leva separada.
- **Q2 — `α` e janela da reserva (a).** Fica `α = 1,0 dia` com a fórmula D16
  sem estado (recomendado para esta leva) ou o dono quer média móvel de N
  dias (implica chaves aditivas de save só com a flag ON e o risco de
  retroalimentação "realizado cai → reserva cai → estoque sai")?
- **Q3 — escopo da flag.** Só o contrato B2B + escada (recomendado), ou
  também spot nacional/mundial, spot doméstico e perna de compra da arbitragem
  no mesmo flip? A assimetria deixa o spot comprando com a reserva velha no
  mesmo dia; aceitar e medir, ou unificar já?
- **Q4 — `flow_ref` do comprador (d).** A régua operada usa
  `last_utilization` com piso 5% (`cost.cpp:63-64`) e pode manter pedido
  pequeno para planta parada; o dono aceita esse piso como "falta real", ou
  prefere `flow_ref = min(city_demand, max(operated, realizado_prev))` (exige
  ler a venda/consumo do dia anterior, ainda sem estado novo)?
- **Q5 — ordem de prédios (e).** Se após (d)+(a) o `engine` continuar sendo
  consumido > 90% pela `car` ou `truck` output_avg30 < 2,0 t/d, autoriza a
  leva seguinte `rework.city_input_rationing` (rateio pro-rata por nível
  topológico na cidade)? Ou prefere já incluir (e) atrás da mesma
  `rework.b2b_allocation` nesta leva (maior risco de pin)?
- **Q6 — limiares da sonda de 20 d e do food gate.** Aceita os números
  propostos em §4 (`≤ 29/179`, `|Δmean| ≤ 0,005`, fertilizante ≥ 20,9%,
  preços `|Δmédia| ≤ 10%` / `|Δp90| ≤ 15%`), ou fixa outros antes do gate?
- **Q7 — baseline do gate ON.** O pareamento OFF 90 d do mesmo build (mais
  caro, 1 gate extra) ou comparar com it.2 `vinputs2_on90.json` como foi feito
  até aqui? Recomendo o par OFF 90 d para isolar a flag do ruído de trajetória
  (o food gate já oscilou 23↔27 entre it.1 e it.2 sem regra nova).

---

## 6. Referências

- Código (HEAD `5a88c267`): `gdextension/src/sim/blocks/market/b2b.cpp`
  (`:287-294`, `:402-415`, `:544-622`, `:679-757`, `:991-1093`),
  `trade.cpp` (`:16-84`, `:86-139`), `arbitrage.cpp` (`:78-82`,
  `:839-845`, `:1285-1318`), `national.cpp` (`:321`, `:335-350`, `:413-414`),
  `world.cpp` (`:145-146`, `:159-172`, `:250-251`),
  `goods_trade.cpp` (`:157-177`, `:240-244`, `:281`, `:340-341`),
  `phase.cpp` (`:13-20`), `gdextension/src/sim/sim_day.cpp` (`:225-299`),
  `blocks/production/production_day.cpp` (`:470-491`, `:601-603`,
  `:710-712`, `:1163-1235`), `blocks/production/construction.cpp`
  (`:544-548`, `:619-631`), `blocks/market/cost.cpp` (`:55-80`),
  `sim/goods_seed.cpp` (`:29-32`, `:876-928`), `sim/goods_seed.h` (`:36,40`),
  `sim/vehicle_inputs.cpp` (`:24-94`), `sim/vehicle_inputs_apply.cpp` (`:26-110`),
  `edge/definitions_loader.cpp` (`:695-711`), `sim/goods_seed_apply.cpp`
  (`:51-217`), `sim/blocks/crisis/investment.cpp` (`:228-253`),
  `sim/world_state.h` (`:621-627`, `:1708-1709`).
- Dados: `data/definitions/economy/rework.json` (`prices.arb_sell=false`,
  D17), `data/definitions/economy/recipes.json` (`truck`, `car`, `cargo_ship`,
  `cargo_plane`, `naval_hull`, `electrical_material`, `steel_structure`,
  `engine_a/b`, `wires_a`), `data/definitions/energy/power_intensity_2026.json`.
- Docs: `docs/economy/vehicle_inputs_r8_7.md` (§7, D-160),
  `docs/economy/seasonal_credit.md` (§9, K1-K10, nota 9.1),
  `G:/opengs_tmp/r8/vinputs_diagnosis.md`, `G:/opengs_tmp/r8/vinputs_qa_verdict.md`.
- Sondas: `G:/opengs_tmp/r8/vinputs2_on90.json`, `vinputs2_dbg1.json`,
  `vinputs2_off10.json`, `vinputs2_on90_trace.jsonl`, `vseed_on90.json`,
  `vinputs_on90.json`; leitura: `analyze_alloc.js`, `check_goods.js`.

**Testes rodados:** nenhum (tarefa só de desenho; nenhum arquivo de código ou
dado do jogo foi alterado).

---

## 7. Medição final (gate 90 d) e recalibragem das réguas

Data: 17/12/2026 (fechamento documental antes da QA; **só documento, nenhum
código alterado**). Branch `feature/b2b-allocation`, worktree
`G:/projetos/opengs-wt-r8`, commits `4e071df8` (feat) + `84b2a04d` (desenho
acima). **Decisão do dono (17/12 ~19:50 BRT): mergear com vigilância declarada**
— os 4 critérios formais não foram batidos literalmente e a leitura do
diagnóstico é de critério desatualizado, churn confirmado, trânsito compensado
e trava real de financiamento/logística; nada abaixo é declarado "resolvido"
onde é "vigiado".

Artefatos (todos em `G:/opengs_tmp/r8/`, nenhum alterado):
`b2balloc_on90.json` (gate ON 90 d, `trajectory a6fa1b67…`, `gate_ok=true`,
90/90 d, `stalled_days=0`, `invariant_violations=0`, 0 falências,
`bank_money_reconcile.ok=true` residual `-6,0e-8`, `balance.invariant.ok=true`,
delta de ticks 0, `drift=0,02535549`, `wall_s=693,41`), `b2balloc_off10.json`
(sonda OFF 10 d = pin), `b2balloc_on90_check.json`, `b2balloc_on90_trace.jsonl`,
`close_b2balloc_extract.out.txt`, `close_sim_unit_tests.log` (829/829) e o
diagnóstico read-only `b2balloc_diagnosis.md` (vereditos do senior-architect).

**Manifestação do pacote:** o flip implementou o pacote completo **(d)+(a)+(e)**
atrás de `rework.b2b_allocation` (default **false**): (d) comprador posta pela
régua operada (`city_operated_input_demand` + parcelas de lavoura/usina, teto
`city_demand`); (a) vendedor reserva pela fórmula D16 realizada
`min(city_demand, max(local_demand+operated, sold_prev))` nos sítios do
contrato, escada, spot nacional/mundial, spot doméstico e arbitragem; (e)
rateio determinista pro-rata entre prédios da mesma cidade por nível
topológico do DAG de receitas (`production_day.cpp`). OFF = expressão por
expressão igual ao HEAD.

### 7.1 Resultados medidos

| item | resultado | referência |
|---|---|---|
| Gate ON 90 d | `gate_ok=true`, 90/90, 0 violações/travados/falências, reconcile ok, balanço ok, `drift 0,02535549` | `b2balloc_on90.json` |
| OFF 10 d | `trajectory 5e1dde01…`, `status 8b74135f…`, `save 965c0798…` = pin, 0 violações | `b2balloc_off10.json` |
| Suíte C++ | `sim_unit_tests` **829/829 casos, 55.888 asserções, exit 0** (+5 casos `test_b2b_allocation.cpp`) | `close_sim_unit_tests.log` |
| Renovação de frota | **68,48%** eq. 90 d (regime m2+m3 488,94 / baixas 1.070,96) | meta ≥ 20% |
| `truck` | output avg30 **7,036 t/d** (base 0,957; 7,35×); ROC avg30 **27,44%** (base 2,75%; d90 36,6%) | |
| Food gate v2 | **22/179**, média **0,97623**, mediana 1 | base it.2: 27/179, média 0,95391 |
| K3 fertilizante | casado/postado d90 **30,22%** (224.656/743.419) | base 21,92% (155.719/710.274) |
| `coal` / `gas` casados | **573.469** vs 415.996 (**+38%**) / **217.272** vs 156.090 (**+39%**) | base it.2 d90 |
| `engine` / `tires` | engine postado **20,96 = consumo real 20,96** (1:1); tires casado 10,28 = **95,4%** do postado | base: engine 50,30 / tires 46,64 |

### 7.2 Os 4 critérios formais não batidos e os vereditos do diagnóstico

1. **Drift 0,0253555 > teto 0,0236224 — crédito legítimo; critério
   desatualizado.** `drift = (money_end − money_start)/money_start` inclui,
   por definição, todo M1 bancário criado por crédito (`bank->loans +=
   disbursed; bank->deposits += disbursed`). `0,0236224` era exatamente o drift
   medido de `vseed_on90.json` (R8.6), não um limite estrutural. O excesso
   (+18,78M XGS) é **99,3% depósitos bancários** (crédito: `loans` +16,03M,
   `group_debt` +9,80M, `reopen_credit.outstanding` +9,82M, F4 lavoura em
   `b2b.cpp:449-507`) + 0,7% M0 (fundo público de capacidade); conservação fecha
   (0 violações, reconcile `-6,0e-8`, balanço ok) e não há vazamento. O
   diagnóstico sugeriu (fora do escopo) separar `drift` de crédito de M0
   (`Δdepósitos/money_start` = 0,02524 vs 0,02239) ou re-pinar o teto por par.
2. **K2 fertilizante (mín diário 0,6128 em d44; 22 dias <0,99; d90 −3,28%)
   — trânsito compensado com causa real vigiada.** O total d31–90 sobe +0,79%
   (+94,7k t): déficit d38–46 (−279k t) compensado em d47–90 (+374k t);
   colheitas e entregas idênticas em 90/90 d; food gate melhor (22 vs 27);
   K3 sobe 21,92% → 30,22%. A causa real é **(e)** em
   `production_day.cpp:1272-1357`: o rateio pro-rata por nível topológico
   divide o gás da mesma cidade/nível entre fertilizante (0,24 gás/t) e
   `chemicals_b`/`plastic_b`/`diesel_a` (2,0–3,33 gás/t); o gás escoa para
   químicos (proxy +38%), a produção de fertilizante cai 23,7% e o preço sobe
   8,9%. Safras plantadas em d38–46 podem colher com `yield_scale` <1 depois
   de d90 (o lote diário não recupera o mesmo dia, `agriculture.cpp:786-788`);
   estoque mundial inferido ~2,8 Mt menor que o base.
3. **`engine` 50,30→6,44 e `tires` 46,64→10,28 — churn confirmado; critério
   desatualizado.** No base, o casado era 1,7–2,2× o consumo real das plantas
   e a produção proxy (reposição de estoque-alvo nominal 3 dias + circulação).
   Com a régua operada, `engine` postado 20,96 = consumo real 20,96 (1:1) e
   `tires` casado 10,28 = 95,4% do postado (o resto é suprido localmente);
   `truck` 7,35× e renovação 68,5%; bloqueio de caixa/frota/cais de tires
   caiu para ~0,03/0,50/0,45 t/d; commodity trade spot de engine/tires caiu
   (fim do churn) e preço de engine −39,9%. Não há `input_unavailable` de
   engine/tires no d90.
4. **`wires` casado 2,045 (meta >10) — meta nominal desatualizada + trava real
   de caixa/frota/cais.** A demanda real operada é ~60–64 t/d (`posted_t`
   59,50; proxy micromotor 44,7 + engine 15,9–19,1), não o nominal 151,2/161,8
   de capacidade instalada; 10 t/d = 16,8% do operado. O casamento subiu 6,9×
   (0,296 → 2,045) e 19× em proporção (0,18% → 3,44% do postado); os ~100% do
   postado restante estão classificados em **caixa 45,5% (27,06 t/d) + frota
   40,3% (23,96) + cais 12,6% (7,50)**, sem falta de vendedor. O que falta não
   é outra regra de `sellable`/posting: é liquidez do comprador e orçamento de
   cais/frota (que ainda prioriza granéis por volume, `b2b.cpp:662-677`).

### 7.3 WATCH-ITEMS declarados

- **(w1) Rateio (e) desvia gás do fertilizante para químicos/plástico**
  (`production_day.cpp:1272-1357`; receitas no mesmo nível topológico). Efeito
  medido: químicos proxy +38%, fertilizante produzido −23,7% (−2,91 Mt em
  90 d), preço +8,9%; d38–46 −279k t de compra compensados depois, mas safras
  daquele plantio podem colher com `yield_scale` <1 após d90. **Monitorar no
  gate 365 d** (colheita pós-d90 e estoque mundial de fertilizante).
- **(w2) Prioridade de cais/frota por volume** (`b2b.cpp:662-677`,
  `product_order` ordena por `total_room` decrescente): os granéis (coal,
  fertilizer, gas) consomem o orçamento antes dos itens de baixo volume;
  bloqueia **68,6% do `engine` postado** (14,37 t/d de 20,96; frota 6,37 t/d)
  e atinge `wires` (frota 40,3% + cais 12,6%). Não há parada comprovada de
  montadora nos artefatos (truck com output > 0 em 30/30 dias), mas é
  gargalo real de logística para itens de baixo volume — **candidata a leva
  futura**, não resolvida aqui.

### 7.4 Recalibragem das réguas (justificativa 10.1-E)

A medição final mudou o **significado** de três réguas herdadas de runs
anteriores; documentamos a recalibragem sem esconder que é decisão de régua,
não de código:

- **Teto de drift:** `0,0236224` era o drift medido de `vseed_on90` (R8.6), um
  pin histórico, não um limite de conservação. O teto passa a ser
  **recalculado por gate** (idealmente contra o par OFF/ON do mesmo build, ou
  separando `Δdepósitos/money_start` de `ΔM0/money_start` e checando a
  identidade financeira). **Valor novo documentado como referência do mundo
  `b2b_allocation` ON: `0,02536`** (`0,02535549`), excedendo o pin antigo em
  7,3% porque o mundo tem mais crédito legítimo circulante; não usar
  `0,0236224` como teto absoluto para mundos com mais crédito.
- **Meta de `wires`:** redefinida em **% da demanda OPERADA** (`posted_t` /
  régua operada), não contra a demanda nominal de capacidade instalada. A meta
  absoluta `> 10 t/d` foi escrita contra 161,8 t/d nominais (6,2%) e com a
  régua operada equivale a 16,8% de ~60 t/d; o alvo útil é
  `matched / postado ≥ X%` (hoje 3,44%, 19× o base) **e** o absoluto
  condicionado à disponibilidade de caixa/frota/cais dos compradores (45,5% +
  40,3% + 12,6% bloqueiam ~100% do postado). `X` fica para decisão do dono;
  o diagnóstico sugere explicitar a separação financeira/logística.
- **Food gate `|Δmédia|`:** a nota 10.1-E de it.2 considerava a média pior que
  a base (−0,0102). Nesta leva o `|Δmédia|` mudou na **direção BOA**: base
  0,95391 → ON **0,97623** (**+0,0223**; abaixo do gate 27 → **22/179**,
  saíram 6 e entrou só RUS a 0,970 marginal). A régua de ruído
  `|Δmean| ≤ 0,005` lia a piora como sinal, mas não pune melhora; registrar
  que a direção agora é mais alimentado (mediana 1) e manter a leitura
  contra o par ON/OFF do mesmo build quando houver.

**Honestidade (10.1-E):** "crédito legítimo", "churn confirmado" e "trânsito
compensado" são leituras do diagnóstico sobre os artefatos, não provas de que
os watch-items (w1)/(w2) são inofensivos — (w1) depende da colheita pós-d90
(gate 365 d) e (w2) é um gargalo real de cais/frota. Nada aqui é "resolvido"
onde é "vigiado"; os números não publicados pelo gate (estoque por
cidade×produto, `city_demand`/`operated_input` por cidade, histórico de
`input_unavailable`, `agri_fertilizer_today_by_nation`) continuam não
mensuráveis nestes artefatos.

**Testes rodados nesta tarefa documental:** nenhum (só `GAME_STATE.md` e este
documento foram editados; os testes do fecho são os de `4e071df8` —
`sim_unit_tests` 829/829 e o gate `b2balloc_on90.json` citados acima).
