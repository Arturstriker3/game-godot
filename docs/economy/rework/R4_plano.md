# R4 — Preços: plano de implementação (rev1)

> **Base do mundo:** `main` `931bccb2` (merge do R3 completo, 29/11/2026).
> **Worktree:** `G:/projetos/opengs-wt-r4`, branch `rework/r4-precos`.
> **Spec:** `REWORK_spec_mestre.md` §3 e §12 — **o arquivo não existe no
> repositório** (ver `R3_plano.md:45,257-259`), então o normativo desta fase é a
> transcrição do dono (abaixo), não uma citação de seção.
> **Constrói EM CIMA de:** `docs/economy/price_formation.md` (D-091/D-092, a
> regra de preço vigente), `docs/economy/rework/R3_plano.md` §2.1-§2.4 (camadas
> nacional e mundial, preço mundial emergente MA30) e `R3.md` (§12-§18, medições
> e pins), `docs/economy/rework/R2_plano.md` (bancos, crédito e margem das
> firmas), `docs/economy/F_transport.md` (frete).
> **Esta entrega é SÓ DOCUMENTO.** Nenhuma linha de simulação, nenhum número de
> mundo e nenhuma flag muda nesta entrega.

## 0. Normativo do R4 (transcrição do dono)

1. **PISO DO PREÇO = CUSTO VARIÁVEL da produção**, não mais o preço-base:
   superabundância derruba o preço de verdade; o **preço-base vira apenas valor
   inicial/referência**. Markup dinâmico **8%–220% com ajuste gradual**:
   **mantido**. **Estoque como pool do mercado regional**: **mantido**.
2. **ARBITRAGEM POR PREÇO**: comprar barato / vender caro entra pelas camadas
   **nacional** (R3a) e **mundial** (R3c) — que já existem — **além** do gatilho
   físico de 3 dias atual. Fluxo motivado por **diferencial de preço**, não só
   por falta.

**Fora do R4** (declarado, para não vazar escopo): frete ao dono (feito no
R3b), fim dos tetos de capacidade (é R8/frota real), **estocagem especulativa**
e contratos longos (futuro).

---

## 1. Arquitetura atual de preços (medida no código, `931bccb2`)

### 1.1 Onde o preço-base vive (e para que serve hoje)

`ws.base_prices[p]` é carregado de `goods.json` (`base_price` +
`base_price_source`, 125 bens, de `sawdust` 5,68 a `robots` 93.269,74).
`SimCore::base_price()` devolve o valor com fallback **40,0**
(`sim/production.cpp:26-31`; o loader também usa 40 como default,
`edge/definitions_loader.cpp:203-230`).

| Uso do base | Onde | O que acontece no R4 |
| --- | --- | --- |
| **Piso de preço** (o alvo do R4) | `sim/prices.cpp:187` — `cost_floor = max(unit_cost, base)` | **deixa de ser piso** (R4a) |
| Preço inicial do mercado | `edge/definitions_loader.cpp:249`, `economy_sim.cpp:1143` (`Market{0, base_price(p), 0, 0}`) | mantido: "valor inicial" |
| Referência da elasticidade de demanda | `prices.cpp:29-43` (`price_demand_scale`), `consumption.cpp:411-412` | mantido: "referência" |
| Proxy do custo de energia da planta | `prices.cpp:183` e `production.cpp:287-288` (`city.power_cost_per_value × base`) | mantido, **declarado**: a energia continua indexada ao base |
| Piso do passo diário | `prices.cpp:73-74` e `:259-260` (`max(0,05 × base, 0,06 × open)`) | mantido: é amortecimento, não preço |
| Leque das alavancas de comando | `economy_sim.cpp:1439-1453` (`apply_set_market_price`) e `:3082-3092` (`apply_price_shock`) — `clamp(base×0,1, base×10)` | mantido, **mas declarado**: se o piso no custo levar o equilíbrio abaixo de `0,1×` do base, o leque de teste aperta (não é regra de simulação; alargar no R4a0 se o dado pedir) |
| Fallback de co-produto sem mercado | `production.cpp:304`, `ai_view.cpp:832,872` | mantido |

### 1.2 A regra do dia (cidade × produto **com produtor local**)

`sim/prices.cpp:50-240` (fase 8 do dia, `sim_day.cpp:177-179`), depois de
comércio e contabilidade:

```
avail    = max(stock + supply, 0.001)
imbalance= max(0, effective) / avail                      // :120-126
markup   = clamp(0.08 + 0.55·ln(1+max(0,imb−1))
                 + 0.25·ocupação·min(1, excess), 0, 2.20) // :193-200
cost_floor = max(unit_cost, base)                         // :184-187  ← R4a
target     = cost_floor × (1 + markup)                    // :201
if cif > 0 && imported > 0 && cif < target:               // :211-214
    target = max(cif, unit_cost)                          // concorrência importada
next  = price + (target − price) × 0.20                   // :221-224
open  = open_prices()[city][p]  (fixado no prólogo)       // sim_core.cpp:968-978
step  = max(0.05 × base, 0.06 × open)                     // :73-74
price = clamp(next, open − step, open + step)             // :224; phase_clamp :241-268
price = price_guard(price)                                // :21-26, finito e > 0
```

Constantes: `kPriceSmoothing = 0,20`, `kPriceMarkupBase = 0,08`,
`kPriceMarkupGain = 0,55`, `kPriceMarkupOccupancyGain = 0,25`,
`kPriceMarkupMax = 2,20`, `kPriceMaxDailyMove = 0,06`
(`sim/sim_constants.h:739,752-755,759`). **O markup 8–220% é exatamente o que o
normativo manda manter.**

Cidade **sem produtor local** (`prices.cpp:75-114`): o alvo é o **CIF do dia**
(`city.import_price[p]`), nos dois sentidos, com a mesma suavização e o mesmo
passo; **sem importação do dia (`imported ≤ 0`) o preço não se move** — não se
inventa cotação.

### 1.3 "Custo variável por planta" — como é calculado hoje

Três termos, agregados por produto na cidade (`prices.cpp:128-183`):

```
unit_labor_opex = Σ_b (workers_b·wage_b + opex_b) / Σ_b capacity_b           // :131-145
unit_input_cost = (só o PRIMEIRO prédio do produto)
                  Σ_slot input_qty/yield × market[input].price               // :147-173
                  ou input_per_output × market[input].price                  // :174-179
power_term      = kind_industrial ? city.power_cost_per_value × base : 0     // :181-183
unit_cost = unit_labor_opex + unit_input_cost + power_term
```

Cinco propriedades que o R4a **tem de enfrentar** (nenhuma é bug novo; todas são
invisíveis hoje porque o `base` cobre o buraco):

1. **Denominador = capacidade nominal, não produção**: extração com
   `mine_stage_factor` 5% ou fazenda entressafra produzem muito menos que a
   capacidade, mas o numerador já é escalado por `operating`
   (`labor.cpp:39-60,80-110`); dividir o numerador operado pela capacidade
   nominal **subestima** o custo por tonelada produzida em até ~20×.
2. **`opex` e folha são por operação, não por tonelada**: `paid_opex = opex ×
   opex_factor × operating` e a folha é paga por trabalhador empregado
   (`labor.cpp:84-110`). Hoje, portanto, o "custo unitário" já é uma mistura
   declarada de variável (insumo, energia) e quase-variável (folha/opex
   acompanham a operação, com piso de stand-by de 5%).
3. **Insumo só do primeiro produtor** (`break` em `:172`/`:179`): cidade com
   receitas diferentes no mesmo produto usa o custo de uma delas.
4. **Assimetria intra-dia**: `unit_input_cost` lê `city.markets[input].price`
   **durante** o laço que já reescreveu os produtos de índice menor (`:225`).
   Ou seja: insumo de índice menor entra com o preço **de hoje**, insumo de
   índice maior entra com o de **ontem**. Não altera o total do dia (o CIF e o
   clamp são por cidade×produto), mas amarra a ordem de iteração ao preço.
   `open_prices()` já tem o snapshot limpo do prólogo (`sim_core.cpp:968-978`).
5. **Duplicação da fórmula** em `production.cpp:275-288` (margem e corte de
   produção, `:309-322`): a mesma conta, escrita duas vezes; o `unit_labor_opex`
   de `production.cpp:183-185` é idêntico ao de `prices.cpp:144-145`.

### 1.4 CIF, competitividade e o teto importado

- Oferta externa = preço local do vendedor × `competitiveness(nation)`
  (`fx.cpp:80-98`: `rate/base_rate` preso a `[kFxBandLow, kFxBandHigh]`, 1,0 em
  regime fixo) + frete (`freight.cpp:130-143`); tarifa 0 nesta fase
  (gancho em `fx.cpp:109-159`, aplicado em `trade.cpp:1384-1389`).
- O CIF executado grava `buyer.import_price[p]` e `buyer.imported[p]`
  (`trade.cpp:2089-2091` nacional; `:2534` mundial) — é o que a regra de preço
  consome (`prices.cpp:102-113,211-214`). **Consequência do R4b:** toda
  arbitragem que liquide precisa gravar os dois campos, senão o piso/CIF da
  cidade não enxerga a importação e o preço não converge.

### 1.5 Estoque como pool do mercado regional e o gatilho físico de 3 dias

`Market` (`sim_types.h`) é um pool único por cidade×produto:
`stock`, `supply` (produção do dia), `demand` (compras realizadas),
`effective` (tentativa de compra com caixa/insumo por trás), `desired` (desejo,
sinal da IA), `sold`, `sold_prev`. Não há inventário de comerciante: quem
importa paga e o bem entra no mesmo pool da cidade.

O gatilho físico do comércio é `ws.inventory_cover_days = 3,0`
(`world_state.h:1259`):

- comprador entra na escada se `gap = 3 × daily − (stock + in_transit) > 0`
  (`trade.cpp:1861-1867` nacional; `:2328-2334` mundial);
- vendedor oferece `sellable = stock − daily` (`:1869-1873`, `:2335-2338`),
  i.e., guarda **1 dia** de consumo local;
- a mesma constante alvo aparece em `production.cpp:233`
  (`desired_stock = sold_prev × cover_days`) e em `trade.cpp:146,1301`.

Ou seja: **hoje o fluxo só nasce por falta física**; não existe comprador que
apareça porque o preço entregue está abaixo do preço local.

### 1.6 Camadas nacional (R3a) e mundial (R3c)

- `trade_national()` (`trade.cpp:1722-2180`): no-op sem
  `rework.external.national_layer`; agrupa por nação, escada por custo entregue
  (`origin_anchor = price × competitiveness + frete`, `:1958-1962`), desempate
  por cidade; liquida por `trade_firm_pay` + `firm_receive` + `settle_freight`;
  consome o **teto único** `kMaxShipmentsPerDayShared = 2·kMaxShipmentsPerDay`
  (`sim_constants.h:856`, `ws.shipments_today`).
- `trade_world()` (`trade.cpp:2186-2600`): no-op sem
  `rework.external.world_trade`; só bens **não alimentares** (comida fica em
  `trade_food`, `:2314-2317`); mesma escada, bônus de permanência de 1% **na
  ordenação** (`WorldPrice::kSupplierBonus`, `world_state.h:479-481`);
  liquidação com **caixa real** (`trade_firm_room(true)`, sem governo) e
  registra `world_price.note(product, goods_value + freight, amount)`
  (`:2537`) e `bop::note_ca` (`:2559-2560`).
- `phase_world()` roda depois de `phase_national()` e antes de `phase_raw()`
  (`sim_day.cpp:103-114`).

### 1.7 O que o `world_price`/MA30 é — e o que não é

`WorldPrice` (`world_state.h:469-834`): por produto, anel de 30 dias de
**calendário** com valor/volume **CIF executado** (FOB + frete, **sem tarifa**),
`p10/p90`, `unserved`, `coverage`; dia com `< kMinTxns = 3` transações, sem
volume, ou abaixo de `min_volume_share = 1%` do volume da janela é **`carried`**
(peso 0 no MA30, nunca interpola); `ma30` = média ponderada por volume dos dias
válidos (`:771-817`); sem dia válido, `has_data = false` → **`no_data` honesto**.
`row.unit` é o último unit value executado (com `age_days`).

**Não é** um preço de referência de decisão: é índice **informativo** no R3 —
não reescreve preço local (`R3_plano.md:347-349`) — e é **lagging** (30 dias
calendário), **fino** (`min_txns` 3) e **ausente** nos bens de comércio raro.

### 1.8 O que o R4 não pode quebrar

| Invariante | Onde | Regra para o R4 |
| --- | --- | --- |
| `M` conservado (`ΔM == emission_today + bank_money_today`) | `sim_core.cpp:1503`, `balance.cpp` | arbitragem é pagamento privado↔privado: `ΔM = 0`, nada de caixa novo |
| `firm_sub + service_sub == private_cash` | R1a (`sim_types.h:1991-2035`) | `trade_firm_pay`/`firm_receive`/`service_receive`/`settle_freight` |
| Claim/depósito (R2b1) | `deposit.cpp:105-167` | arbitragem usa `trade_firm_room(true)` (saque atômico) |
| Preço finito e > 0 | `prices.cpp:16-26`, `check_invariants` | piso 0 é proibido: guarda numérica + fallback declarado |
| Comida (portão M2) | harness `c1_world_ai_365.gd` | R4b não toca comida; R4a não pode piorar o portão |
| Determinismo | A2/S16 (`R3_plano.md:838`) | `std::map`/chaves inteiras/`stable_sort` com desempate completo |
| Save | v45 (`R3.md:1535`) | flags OFF não gravam chave nova; ligadas só publicam |
| OFF bit a bit | pins de `main` (§4) | o caminho com flag false tem de sair do mesmo lugar de hoje |

---

## 2. Modelo proposto

### 2.1 R4a — piso = custo variável

**Fórmula (substitui `prices.cpp:184-187`; o markup de `:193-201` não muda):**

```
var_unit = unit_input_cost + unit_labor_opex_op + power_term
  unit_input_cost     = Σ insumos por tonelada, preço de ABERTURA do dia
                        (open_prices()[city][input], não o market mutado)
  unit_labor_opex_op  = Σ_b (workers_b·wage_b + opex_b)
                        / max(Σ_b capacity_b · operating_b, ε)
  operating_b         = operating_of(city, b)   // labor.cpp:39-60
  power_term          = industrial ? city.power_cost_per_value × base : 0
cost_floor = var_unit > 0 ? var_unit : fallback
target     = cost_floor × (1 + markup)                       // markup 8..220%
CIF        = max(cif, var_unit)                              // :211-214 atualizado
```

- **`base` sai do piso**; permanece como preço inicial, referência de
  elasticidade, proxy de energia e amortecimento de passo (§1.1).
- **`fallback` quando `var_unit ≤ 0`** (bem com custo variável nulo por dado,
  ex.: prédio sem folha, sem opex e sem insumo): **mantém o preço anterior** e
  publica `prices.no_cost_floor[produto] += 1`. Nada de piso inventado —
  regra do projeto: onde o dado não existe, o sistema declara a ausência.
- **Snapshot de abertura no insumo**: troca `city.markets[input].price` por
  `open_prices()[city_index][input]`. Remove a assimetria de ordem (§1.3-4),
  corta a realimentação intra-dia e é pré-requisito do gate de deflação: o custo
  de hoje passa a depender só do fecho de ontem.
- **Denominador operado, não nominal** (§1.3-1): é o que faz "custo variável da
  produção" significar custo por tonelada **produzida**. O `production.cpp`
  (margem e corte) passa a chamar o **mesmo helper** para o corte não divergir
  do piso.
- **Helper único**: `SimCore::unit_variable_cost(city, product, price_source)`
  (`price_source = {OpenSnapshot, Market}`), usado por `prices.cpp` e
  `production.cpp`; o comportamento legado fica no caminho `Market` + `/capacity`
  enquanto a flag estiver off (mundo bit a bit).
- **Publicação** (status, só leitura): `prices.floor_cost` (flag),
  `prices.var_unit_p50/p90` por produto, `prices.price_over_base` por produto
  (razão ponderada por venda), `prices.price_over_var` (margem de contribuição
  realizada), `prices.no_cost_floor`, `prices.cif_bound_days`,
  `prices.operated_ratio` (Σoperating/Σcapacity por produto).

**Efeito esperado e declarado:** com superabundância o preço cai até
`var_unit × (1 + 0,08)`; hoje ele para em `base` (ou no custo, se maior). Isso
muda o nível de preço de qualquer bem cujo custo variável esteja abaixo do base
— é o objetivo do normativo e **cria baseline novo** quando ligado.

**Por que não derruba a economia (argumento, não medição):** o piso é um sistema
de Leontief `p_i = (Σ_j a_ij · p_j + w_i)(1+m)` com `m ≥ 0,08`. Com folha/opex
positivos existe ponto fixo positivo único; a dinâmica diária (20% de
convergência, 6% de passo) é contrativa dentro do domínio. O risco não é
divergir para zero, é **cair de nível** (§5).

### 2.2 R4b — arbitragem por preço

Duas pernas, ambas **aditivas**: uma passada nova
`trade_arbitrage()` chamada em `sim_day.cpp` **depois** de `phase_world()` e
**antes** de `phase_raw()`, com guarda de flag no topo (OFF = bit a bit). Ela
consome **o que sobra** de `ws.shipments_today` e de capacidade de frota — quem
tem falta física continua na frente.

#### R4b-1 — comprar barato (importar para o pool da cidade compradora)

```
ref_local  = open_prices()[buyer][p]                    // preço de abertura
best_offer = min_sellers( origin_price·competitiveness + unit_freight )   // CIF
spread     = ref_local − best_offer
entra se:  spread ≥ kArbMinSpread × ref_local           // default 0,05 (declarado)
quantidade ≤ min( unmet,                             // effective − demand do dia
                  kArbCoverDays × daily,             // default 1,0 dia
                  sellable_arb, cash_room, fleet_room, teto de embarques )
unmet      = max(0, market.effective − market.demand)    // falta real do dia
```

- **Sem estocagem especulativa:** o volume é limitado pela demanda **não
  atendida do próprio dia** (`effective − demand`, `consumption.cpp:418-426` e
  `production.cpp:338-350`) e por **um dia** de necessidade. O que entra é
  consumido; se não houver falta real, não entra nada, por maior que seja o
  spread. A cobertura alvo (`inventory_cover_days`) não é ampliada.
- **Liquidação idêntica à R3c**: `trade_firm_pay(true, total, kR1ImportsAbroad)`
  → `firm_receive(goods)` no vendedor → `settle_freight(buyer, seller, freight)`
  (`trade.cpp:2520-2523`); grava `imported`, `import_price`, `import_value`,
  `exported`, `export_value`, `world_price.note` e (na camada mundial)
  `bop::note_ca`. **Nada de `government_budget`** e nada de moeda criada.
- **Camada**: se vendedor e comprador estão na mesma nação, o fluxo é nacional
  (registro `r3.note_national`); se cruzam fronteira, é mundial (BoP).
- **Efeito de segunda ordem pretendido:** a importação gravada faz a regra de
  preço puxar o alvo para o CIF (`prices.cpp:211-214`) → o preço local desce até
  o CIF em passos diários → o spread fecha e o fluxo **para sozinho**. É o
  mecanismo auto-limitante da arbitragem.

#### R4b-2 — vender caro (exportar acima da própria necessidade)

```
sellable_arb = max(0, stock − kArbMinCoverDays × daily) − sellable_normal
               // default kArbMinCoverDays = 0,5 dia; sellable_normal guarda 1 dia
destino elegível se: delivered ≥ origin_anchor × (1 + kArbMinMargin)  // default 0,05
```

- Sobra de estoque **acima do piso de cobertura** da cidade vendedora é oferecida
  **só** a destinos que paguem o prêmio mínimo depois do frete. Hoje a sobra é
  oferecida a qualquer comprador com falta — a diferença é o **preço** no filtro.
- **Perna declarada de risco** (mexe no estoque de trabalho): por isso tem gate
  próprio e pode ser entregue depois do R4b-1 (§4).

### 2.3 Qual referência a arbitragem usa (decisão)

| Opção | Prós | Contras | Veredito |
| --- | --- | --- | --- |
| **A. MA30 como gatilho** | é "preço mundial" de verdade, suavizado | lagging de 30 d; `no_data` na maior parte dos bens finos e nos primeiros 30 dias; faria a arbitragem morrer exatamente quando é necessária; índice de transações executadas — realimentaria a si mesmo | rejeitada como gatilho |
| **B. par local (preço da cidade × CIF do dia)** | sempre existe (sem `no_data`), é a mesma variável que a regra de preço já usa para o teto importado, converge sozinho | não tem noção de "caro no mundo" | **adotada como gatilho** |
| **C. B + MA30 como guarda e publicação** | gatilho honesto e guarda contra bolha/crash | exige tratar `no_data` | **adotada** |

**Proposta concreta:**

```
gatilho    = spread = ref_local − best_offer  (opção B)
guarda     = se world_price.row(p).has_data:
                 arbitragem de compra só até kBubbleMultiple × ma30 (default 3,0)
                 (ref_local acima disso = bolha local: não alimentar com carga)
                 arbitragem de venda bloqueada se ref_local < ma30 / kBubbleMultiple
publicação = arb_tons, arb_value, cif_over_ma30 = best_offer/ma30 − 1
             reference = "local_pair"            (ma30 no_data)
                       | "local_pair+ma30_guard" (ma30 com dado)
```

- O MA30 **não decide** o fluxo: ele **cerca** o fluxo e dá o benchmark de
  avaliação (`cif_over_ma30` mostra se a arbitragem compra abaixo ou acima do
  mundo).
- **Mismatch de unidade, declarado:** o MA30 é CIF **sem tarifa**; o CIF local
  inclui tarifa (hoje 0). Quando a fase política ligar tarifas, a guarda compara
  `best_offer_pre_tarifa` com o MA30 — não se compara CIF com tarifa contra
  índice sem tarifa.
- **`no_data` é estado honesto:** sem MA30 o fluxo funciona no par local e o
  status publica `reference = "local_pair"`; nunca se inventa referência.

### 2.4 O que NÃO muda

Markup `0,08..2,20` e a forma `ln(1+excesso) + prêmio de ocupação`
(`prices.cpp:193-200`); `kPriceSmoothing = 0,20` e o passo diário
(`:73-74,224,259-264`); o CIF como teto de concorrência nos dois sentidos
(`:211-214`); o estoque como pool regional (`Market`, §1.5); o teto único de
embarques (`kMaxShipmentsPerDayShared`); frete ao dono (R3b); os limites de
capacidade (R8); a IA (`ai_brain`) — ela lê preço, não regra de preço.

---

## 3. Contrato e conservação

A arbitragem **não** cria nem destrói dinheiro: é o par da linha 3 do contrato
do R3 (`R3_plano.md:632`).

| Evento | ΔFir (vendedor / comprador) | ΔBan | ΔM | Checagem |
| --- | ---: | ---: | ---: | --- |
| Compra barato (importação) | `+V` / `−(V+F)` | `−x` (claim sacado) | **0** | `Δclaim = ΔD_f = Δbank.cash = −x`; `Σ débito == Σ crédito`; `frete` ao dono (R3b) |
| Venda caro (exportação) | `+V` / — (comprador externo) | `−x` no comprador | **0** | mesma identidade no comprador |
| Estoque | `stock −= amount` no vendedor; `in_transit` → `stock` no comprador (dia+1) | — | 0 | massa: `Σ stock + Σ in_transit` conservado |

Gates contábeis (por dia, no harness): `ΔM == emission_today + bank_money_today`
(núcleo já verifica, `sim_core.cpp:1503`); `Σ debitado == Σ creditado` na
passada; `firm_sub + service_sub == private_cash`; `Σ frete_pago ==
Σ frete_recebido`; preço finito e > 0 em todas as cidades×produtos.

---

## 4. Flags, sub-fases, baselines e gates

### 4.1 Flags (bloco novo `rework.prices`, **default OFF na branch**)

```json
"prices": {
  "floor_cost": false,
  "arbitrage": false,
  "arb_min_spread": 0.05,
  "arb_cover_days": 1.0,
  "arb_min_cover_days": 0.5,
  "bubble_multiple": 3.0
}
```

- Lido em `edge/definitions_loader.cpp` (bloco `prices`, como `external`),
  guardado em `PricesRework` (`sim/world_state.h`, ao lado de
  `ExternalRework`) e devolvido em `get_rework_params()`.
- **Compilado = OFF** (`PricesRework{}`), como o `ExternalRework` legado: um
  mundo sem definitions continua com a regra de hoje.
- `floor_cost` e `arbitrage` são independentes, mas `arbitrage` **exige**
  `external.national_layer` ou `world_trade` ligado (sem camada não há escada);
  combinação inválida → flag tratada como desligada + motivo no status.
- Os três parâmetros acima são **defaults declarados de balanceamento** (não
  dado observado) e a decisão de apertá-los é do dono (§8).
- **Nenhuma flag liga no `rework.json` nesta fase.** O flip para o default do
  jogo é a sub-fase de fechamento (§4.3), depois dos gates — mesma convenção do
  R3f (`R3.md:1536`).

### 4.2 Baselines e gates por sub-fase

Pins de `main` (`931bccb2`, default do jogo = R3 ON), confirmados em `R3.md`
§18 (`:1527-1529`) e `R3_plano.md` §4:

| Combo | 10 d | 90 d | 365 d |
| --- | --- | --- | --- |
| **R4-OFF** (= default de `main`) | `de5fd18e…` | `81c3a4f6…` | `2bb83ef5…` |
| **legado tudo-false** (`rework.*` false) | `362e6135…` | `3d0d148d…` | `711c1ff8…` |

`money_end` de referência do default: 6.523.825.051,27 (10 d) /
6.588.809.469,31 (90 d) / 6.598.865.755,16 (365 d); falências 0/0/3;
comida (nações **abaixo** do portão) 113/104/112 de 179; drift
−0,004742 / 0,005172 / 0,006706; 0 violações (`R3.md:1527-1529`).

Encadeamento (como o R2/R3): **o OFF do R4b é o ON do R4a, bit a bit.**

| Sub-fase | O que muda | OFF deve reproduzir | Gates do ON |
| --- | --- | --- | --- |
| **R4a0 — instrumentação** | helper `unit_variable_cost` + publicação (§2.1) nos dois caminhos, sem mudar regra; nenhuma flag | `de5fd18e…` / `81c3a4f6…` / `2bb83ef5…` **bit a bit** | `price_over_base` e `var_unit/base` por produto publicados; contagem de `no_cost_floor`; `operated_ratio`; 0 violações |
| **R4a — piso = custo variável** | §2.1 com `floor_cost = true` | = ON do R4a0 | **365/365 dias; falências ≤ 3; comida ≤ 112/179** (igual ao pin de `main`, sem piora) **ou baseline declarado**; **drift < 0,03**; **0 violações**; `price ≤ 0` = 0; `no_cost_floor` publicado e justificado; margem realizada `price/var_unit ≥ 1,0` em ≥ 95% das cidades×produtos com produtor; nenhum bem com preço acima de `1,08×` do custo em dia sem falta (`imbalance ≤ 1`) |
| **R4b-1 — comprar barato** | §2.2 perna de compra, `arbitrage = true` | = ON do R4a (bit a bit) | os quatro acima **+** `arb_tons > 0` no ano; `unserved` não pior que R4a; `p90/p10` do preço do mesmo produto entre cidades **não aumenta**; `spread` médio realizado publicado; `Σ débito == Σ crédito`; 0 violação do BoP |
| **R4b-2 — vender caro** | §2.2 perna de venda | = ON do R4b-1 | os acima **+** nenhum insumo essencial com `stock` zerado em ≥ N dias por causa da venda (N declarado); comida intocada; falências ≤ 3 |
| **R4c — fechamento** | flip do default (`rework.json`), pins novos 10/90/365, `GAME_STATE` | combo tudo-false: `362e6135…` / `711c1ff8…` | `-Tier pr` verde; `-Tier nightly` no pós-merge |

**Custo declarado:** 3 rodadas de 365 d (≈710 s cada, debug) + 3 de 90 d
(≈196 s) + 3 de 10 d (≈56 s) por combinação medida — a varredura OFF/a/b×3
horizontes ≈ 40 min de CPU por sub-fase, dentro do ritmo do R3.

### 4.3 Gates novos (preço), além dos de estabilidade do R3

| Métrica | Como | Limite |
| --- | --- | --- |
| Deflação | `price_index(t) = Σ_sold p·q / Σ_sold q` normalizado no dia 30 | `price_index(365)/price_index(30)` dentro de banda declarada (evitar colapso de nível); **sem queda monotônica** de mais de N dias seguidos |
| Espiral | correlação `Δp_out/dia × Δp_in/dia` por cadeia | sinal estável, sem ciclo-limite (mesmo critério do R3 §2.9 para o câmbio) |
| Piso | `min(price/var_unit)` por cidade×produto com produtor | `≥ 1,0` (margem ≥ 0); abaixo = violação, não "ruído" |
| CIF | `price ≤ max(var_unit, cif) × (1+markup+ε)` onde houve importação | sem preço acima do CIF + markup para sempre |
| Arbitragem | `arb_tons`, `arb_value`, `cif_over_ma30`, `spread` realizado | fluxo > 0 e auto-limitado (para quando o spread fecha); `reference` publicado |
| Churn do matching | `supplier_switch_rate_30d`, `flip_flop_pairs` | ≤ R3c + 5 p.p. (mesmo gate do R3 §2.9) |

---

## 5. Riscos e mitigações

| # | Risco | Por que dói | Mitigação |
| --- | --- | --- | --- |
| 1 | **Deflação em espiral** | preço no custo + insumo no preço: cadeia inteira em superabundância desce junto; nominal cai contra dívida e salário | folha/opex positivos no piso dão ponto fixo positivo (§2.1); insumo no **preço de abertura** elimina a realimentação intra-dia; gate de nível (§4.3); passo diário de 6% limita a velocidade |
| 2 | **Bens com custo variável ~0** | `byproduct` (`sawdust` 5,68, `charcoal` 6) e prédio sem folha/opex/insumo: piso 0 → preço ~0 ou congelado | `no_cost_floor` mantém o preço anterior e publica; co-produto sem produtor já hoje não tem regra de preço (`has_producer == false`, `prices.cpp:75`) — declarar, não consertar no R4 |
| 3 | **Margem das firmas × bancos (R2/C3)** | o piso vira **margem de contribuição**; 8% pode não pagar capital, juro e depreciação → mais `arrears`, mais perda no banco | gate `falências ≤ 3`; publicar `price/var_unit` e `arrears`; pergunta ao dono sobre encargo de capital no piso (§8-4) |
| 4 | **Corte de produção deixa de cortar** | `production.cpp:309-322` compara preço a custo unitário; com piso no custo+8% a margem nunca fica negativa e o excesso acumula | helper único (§2.1) mantém a margem do corte coerente; gate de estoque/surplus |
| 5 | **Comida** | 112/179 abaixo do portão é o pin; preço de comida caindo **ajuda**, subindo quebra | R4b não toca comida; gate de comida em toda sub-fase |
| 6 | **Importador pequeno** | cai o preço local mas o caixa é curto; arbitragem exige `trade_firm_room(true)`, sem governo | arbitragem nunca é essencial; `unserved` medido; piso dos quintis do R1a intocado |
| 7 | **MA30 sem dado / auto-referência** | indexar decisão em índice de transações executadas fecha laço (arbitragem paga CIF → CIF entra no MA30 → guarda reage) | MA30 só como guarda e benchmark (§2.3); gatilho no par local; `no_data` publicado |
| 8 | **Determinismo** | terceira passada nova sobre 849 cidades | chaves inteiras, `std::map`, `stable_sort` com desempate completo; passada só consome o que sobra do teto de embarques |
| 9 | **Save/migração** | bloco novo de flags e de publicação | OFF não grava nada; `PricesRework` não entra no save (as flags vêm do `rework.json`, como as do R3); round-trip testado |
| 10 | **Arbitragem vira escoadouro de frota** | mais embarques no mesmo teto podem roubar capacidade da comida | passada por último no dia `sim_day.cpp` e teto compartilhado; gate de comida e de `unserved` |
| 11 | **Tarifa futura** | comparação CIF×MA30 desalinhada quando a política ligar tarifa | §2.3 declara a regra `best_offer_pre_tarifa` |
| 12 | **Elasticidade ancorada no base** | com preço abaixo do base, `price_demand_scale` devolve 1,0 e o freio de demanda some | declarado: o base continua referência de demanda; recalibrar é fora do R4 (§8-8) |

---

## 6. Dados

O R4 **não exige dado novo de mundo**: tudo o que entra na fórmula
(`base_price`, `jobs_per_ton`, `wage`, `opex_per_ton`, `input_qty`, `yield`,
`capacity`, `operating`) já está em `goods.json`, `recipes.json` e no estado do
mundo. As fontes citáveis (Comtrade/Pink Sheet/UNCTAD) continuam sendo as do
R3 §6 para o MA30 e a calibração inicial — e **unidade de valor**: `var_unit` e
preço estão em XGS/tonelada, como o `base_price` (que já tem
`base_price_source`/`price_source` no `goods.json`).

Nada de número inventado: se `recipes.json` não declarar a engenharia, o
`default` do loader (`definition_loader.cpp:302-307`: 7,5 emprego/t, 2,5
opex/t) é a régua **declarada**, não dado observado — e o produto entra em
`prices.no_cost_floor` quando o resultado for ≤ 0.

---

## 7. Esforço (engenheiro-dia, sem QA)

| Sub-fase | C++ | Testes/medição | Total |
| --- | --- | --- | --- |
| R4a0 (helper + publicação, sha-neutro) | 1,0 | 0,5 | **1,5** |
| R4a (piso no custo) | 1,5 | 1,0 | **2,5** |
| R4b-1 (comprar barato) | 2,0 | 1,0 | **3,0** |
| R4b-2 (vender caro) | 1,5 | 0,5 | **2,0** |
| R4c (fechamento, default, docs) | 0,5 | 1,0 | **1,5** |
| **Total** | | | **≈ 10,5** |

---

## 8. Perguntas abertas para o dono

1. **O que é "variável" no piso?** Recomendação: insumos + folha + opex +
   energia (o `opex` comum já acompanha a operação, `labor.cpp:80-110`;
   o piso de stand-by de 5% entra no custo). Alternativa: só insumos comprados
   + energia, deixando folha/opex como custo fixo (piso mais baixo e mais
   volátil). **Decide o dono.**
2. **Denominador do custo unitário:** capacidade nominal (como hoje) ou
   capacidade **operada** (corrige mina em 5% de estágio e entressafra)?
   Recomendação: operada. As duas são publicadas no R4a0 para o dono ver o
   tamanho da diferença antes do flip.
3. **Extração primária**: usar a régua **declarada** (`jobs_per_ton`/`wage`/
   `opex_per_ton` do dado) em vez do observado (folha/opex realizados do dia)?
   Recomendação: declarada quando existir, observada como fallback.
4. **Margem normal de 8%** passa a ser margem de contribuição. Ela deve pagar
   o capital (R2/C3) ou o R4a acrescenta um **encargo de capital**
   (depreciação/juro) ao piso, criando R4a2? Recomendação: medir primeiro
   (`price/var_unit`, `arrears`, falências) e decidir com número.
5. **Comida na arbitragem?** Recomendação: **não** no R4b (comida tem camada
   própria, prioridade de fase e portão); reavaliar depois.
6. **Vender caro (R4b-2) desce o estoque de trabalho até quanto?** Default
   proposto: `0,5 dia` de cobertura mínima para **não-comida**; comida fora.
7. **Guarda anti-bolha:** múltiplo `3,0×` do MA30 é o valor? E quando o MA30 é
   `no_data` (a maior parte dos bens finos): arbitragem segue **sem guarda**
   (recomendado, com `reference = "local_pair"` publicado) ou não arbitra?
8. **Base continua referência de elasticidade** com o piso no custo? Isso deixa
   de frear a demanda quando o preço cai abaixo do base. Recalibrar a
   elasticidade para o custo é calibração e pode ficar para depois do R4 —
   confirmar que aceita.
9. **Flip do default:** R4a e R4b ligam **juntas** no `rework.json` (combo
   único, como o R3f) ou em dois fechamentos separados (R4a primeiro)?

---

## 9. Referências

`docs/economy/price_formation.md` (D-091/D-092: `cost_floor`, markup, CIF,
passo diário) · `docs/economy/rework/R3_plano.md` §2.1-§2.4, §2.9 (camadas,
matching, preço mundial, estabilidade) e §4 (baselines encadeados) ·
`docs/economy/rework/R3.md` §12-§18 (medições e pins `de5fd18e` / `81c3a4f6` /
`2bb83ef5`) · `docs/economy/rework/R2_plano.md` (bancos, crédito, margem) ·
`gdextension/src/sim/prices.cpp` · `gdextension/src/sim/production.cpp` ·
`gdextension/src/sim/trade.cpp` (`trade_national`, `trade_world`) ·
`gdextension/src/sim/labor.cpp` (`operating_of`) ·
`gdextension/src/sim/world_state.h` (`WorldPrice`, `Market`,
`inventory_cover_days`) · `gdextension/src/sim/sim_constants.h` (markup, passo,
elasticidade) · `tools/price_formation_test.gd` (casos (b), (f), (h) precisam
ser revistos com o piso no custo) · `tools/c1_world_ai_365.gd` (harness dos
gates).
