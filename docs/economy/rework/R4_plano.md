# R4 — Preços: plano de implementação (rev2.1, final)

> **Base do mundo:** `main` `931bccb2` (merge do R3 completo, 29/11/2026).
> **Worktree:** `G:/projetos/opengs-wt-r4`, branch `rework/r4-precos`.
> **Rev1:** commit `45c03b93`. A rev2 (`b02e1fae`) incorporou as **decisões do
> dono de 30/11/2026** (§0.1 D1-D12) e **todos** os achados do QA independente
> (`G:/opengs_tmp/qa_r4_plano.md`), com a rastreabilidade em §0.2. A **rev2.1
> (final)** fecha as três decisões que faltavam (**D13-D15**), elimina as
> perguntas abertas do §8 e corrige os 4 médios (N1-N4) + 7 baixos do QA da
> rev2 (`G:/opengs_tmp/qa_r4_plano_rev2.md`), com a rastreabilidade em §0.3.
> **Nenhuma decisão de desenho mudou nesta revisão**: só texto, amostra de gate,
> instrumentação e declarações de ausência.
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
e contratos longos (futuro), **encargo de capital no piso** (condicional, D4),
**recalibração da elasticidade** (D7, pós-R4).

### 0.1 Decisões do dono (30/11/2026)

| # | Decisão (definitiva) | Consequência no plano |
| --- | --- | --- |
| **D1** | Custo variável = **insumos + folha + opex + energia**. | §2.1: `var_unit` soma os quatro termos; a folha/opex entram pela base **incorrida** de `labor.cpp:84-110` (operating-scaled), a energia pelo proxy `power_cost_per_value × base` (`prices.cpp:181-183`), que continua declarado. |
| **D2** | Denominador = **capacidade OPERADA**. | §2.1: numerador e denominador carregam `operating`; a razão é a régua unitária (não o custo do dia ÷ capacidade nominal). Corrige mina em 5% de estágio e entressafra. |
| **D3** | Extração primária = **régua declarada do dado**; observado como fallback. | §2.1/§6: primária usa `jobs_per_ton`/`wage`/`opex_per_ton` de `ai_templates.cpp:42-73`; sem declaração, usa o observado do dia. |
| **D4** | **Encargo de capital: medir primeiro.** R4a sem encargo; R4a2 só se os números pedirem. | §4.2: R4a2 marcado **CONDICIONAL**; §7 orça a sub-fase separadamente; critério numérico **não** é fixado a priori (ver **D15**). |
| **D5** | **Comida FORA da arbitragem** (no algoritmo **e** nas flags) + perna de venda com cobertura mínima **0,5 dia**. | §2.2.2 e §2.2.3: `food_calories(p) > 0 → continue` no laço; flag `arb_food: false` em §4.1; `arb_min_cover_days = 0.5`. |
| **D6** | Guarda anti-bolha **3,0×**; `no_data` **segue sem guarda**, com `reference` publicado. | §2.3: `bubble_multiple = 3.0`; guarda só quando `has_data`; `reference = "local_pair"` no `no_data`. |
| **D7** | Elasticidade **continua ancorada no base**; recalibrar é **pós-R4**. | §2.4/§5-12: efeito declarado (sem freio de demanda abaixo do base) e medido; recalibração fora do R4. |
| **D8** | Fechamento em **DOIS flips**: **R4c1** liga `floor_cost` (re-pina 10/90/365) e **R4c2** liga `arbitrage` sobre o baseline novo; **90 d do combo tudo-false em cada fechamento**. | §4.2: R4c1 e R4c2 separados; cada um verifica o tudo-false em **10/90/365**. |
| **D9** | Arbitragem serve **INSUMO + BEM FINAL**: a passada roda **depois de todo o `phase_trade` e do consumo das famílias**, enxergando a falta real dos dois. | §2.2.1/§2.2.2: posição no fim de `phase_trade` (antes de `finalize_day`); `unmet = max(0, effective − demand)` no ponto novo do dia (insumo + consumo + região + governo). |
| **D10** | Ordem da passada: **depois de `phase_trade`**, consumindo **só a sobra do teto**. | §2.2.1: `trade_arbitrage()` é o último passo de `phase_trade` (`trade.cpp:2645-2658`), depois de `trade_food`/`trade_goods` e antes de `finalize_day`; usa `ws.shipments_today` já avançado. |
| **D11** | Referência do gatilho = **custo ENTREGUE com frete** (origem×competitividade + frete); a âncora sem frete que o código grava (`import_price`/`origin_anchor`) ganha **nome próprio** e **nunca** é chamada de CIF. | §2.3: tabela de nomes; gatilho usa `offer.unit_cost`; a regra de preço continua consumindo a referência de origem **sem frete**, agora declarado. |
| **D12** | Capacidade operada ≈ 0 (entressafra/`mothballed`): **mantém o preço anterior** + publica contador (família do `no_cost_floor`); declarar a interação com o teto de concorrência importada e **não aplicar markup sobre preço congelado**. | §2.1: ramo `congelado` (`operated < ε` ou `var_unit` não finito/≤0) fixa `target = market.price`, sem `×(1+markup)`; o teto de concorrência importada continua valendo e derruba o congelado até a referência de origem quando há importação. |
| **D13** | Teto de preço **continua SEM frete** — o frete é **serviço do setor de transporte** (R3b), não valor do bem — e o status **publica `freight_share`**. | §2.3/§2.4: a regra de preço segue mirando a **referência de origem** (`prices.cpp:102-113,211-214`), sem frete; `freight_share = Σ frete pago ÷ Σ (goods_value + frete)` publicado por produto e agregado (§2.3, §4.4). A alternativa "passar o entregue para o teto" fica **descartada** e registrada como tal (mudaria a regra de preço e exigiria medição própria). |
| **D14** | `arb_min_spread = 5%` do preço local nas **DUAS** pernas (entrada na compra; spread do destino na venda) — **default declarado e paramétrico**, não dado observado. | §2.2.2/§2.2.3: as duas pernas usam `kArbMinSpread × ref` (local na compra, destino na venda); §4.1 mantém `arb_min_spread: 0.05` como flag de `rework.json` (mudar não exige recompilar); o gate C (§4.3-C) mede o spread realizado **com** esse mínimo. |
| **D15** | **R4a2 sem limiar pré-comprometido:** decide-se com `price/var_unit` p50, `arrears` e falências do R4a **em mãos**. | §4.2: R4a2 segue **CONDICIONAL (D4)** e sem número de gatilho; não há critério fixado a priori — a decisão é do dono após o R4a, lendo os três indicadores. |
| **D16** | *(emenda datada de 30/11/2026 — R4b-2 tentativa 3)* A perna de venda usa **reserva local total** e **fila nacional**: `cover_days × max(demanda local realizada + demanda industrial OPERADA, sold_prev)`, com a demanda industrial pela régua do R4a (D2: capacidade × `output_scale` × `operating_of`, piso de 5%); o excedente do vendedor atende primeiro a demanda não atendida da **própria nação** e só depois pode ser exportado (com `world_trade` ligado). | §2.2.3: substitui a **referência** `daily_ref` da D5/N3 (os dias de cobertura `arb_min_cover_days`/`inventory_cover_days` continuam multiplicando), fechando a causa-raiz do §11.4 do `R4.md` — a reserva zero no exportador puro que reprovava o gate D. A rodada nacional roda antes de qualquer prêmio estrangeiro; a 2ª rodada só existe com `world_trade`. |
| **D17** | *(decisão do dono, 30/11/2026 — fechamento do R4b-2)* **O R4 fecha só com a perna de compra**; a venda fica implementada atrás de `arb_sell=false`, **não promovida ao default**, com as três tentativas documentadas; revisitar quando **frota real (R8)** e **política** existirem — candidata a alavanca de governo **"livre exportação × prioridade doméstica"**. | §4.2: **R4b-2 = MEDIDA, NÃO PROMOVIDA (fechada por D17)**. `R4c1` liga só `floor_cost`; `R4c2` (arbitragem, incl. a venda) **sai do fechamento do R4** e volta como reabertura futura. `arb_sell` é inerte enquanto `arbitrage=false`; reaberta a arbitragem, a venda entra desligada (`arb_sell=false`) até nova medição. O status do §8 do `R4.md` passa de "NÃO FECHADO" para **MEDIDA, NÃO PROMOVIDA**. **Atualização (01/12/2026):** o dono autorizou o flip do `R4c2` no default (`arbitrage=true`, `arb_sell=false`); a venda continua não promovida — ver `R4.md` §R4c2. |

> **Emenda datada — 30/11/2026 (D17, decisão do dono).** Depois das três
> tentativas do R4b-2 (base, reserva de insumo, D16) e do diagnóstico do §11,
> o dono decidiu que **o R4 fecha só com a perna de compra**. A venda fica
> implementada atrás de `arb_sell=false`, **não promovida ao default**, com as
> três tentativas documentadas; volta a ser avaliada quando a frota real (R8) e
> a política existirem, como alavanca de governo "livre exportação × prioridade
> doméstica". Não muda D1-D16; o `R4c1` liga só `floor_cost` e o `R4c2` sai do
> escopo do fechamento do R4.

> **Emenda datada — 01/12/2026 (flip do R4c2, decisão do dono).** O dono
> autorizou promover a **perna de compra** (`arbitrage=true`, o ON do R4b-1) ao
> default do jogo, sobre o baseline do R4c1, com a **venda desligada**
> (`arb_sell=false`). Gates e pins no `R4.md` §R4c2. O resto da D17 continua: a
> venda **não** é promovida.

> **Emenda datada — 30/11/2026 (R4b-2, tentativa 3).** D16 foi incorporada
> durante o ciclo de medição do R4b-2, depois de o diagnóstico da tentativa 2
> (`R4.md` §11.4) provar que `daily_ref = max(demand − exported, sold_prev)`
> valia zero no exportador puro (`demand = 0`, `sold_prev = 0`) e que a reserva
> `cover_days × 0` não fechava o gate D. Não muda D5/D14 (dias de cobertura e
> prêmio de 5% continuam) nem o `rework.json`; é uma mitigação declarada do
> gate D e o desenho da fila nacional. Medições em `R4.md` §R4b-2 t3.

### 0.2 Achados do QA incorporados (rastreabilidade)

| ID | Correção na rev2 | Onde |
| --- | --- | --- |
| **C1** | Capacidade operada < ε → ramo congelado, sem `var_unit → +∞`; contador `no_operated_capacity`; teto de concorrência importada continua. | §2.1, §5-3 |
| **C2** | Passada movida para o fim de `phase_trade`, depois da comida/bens; só consome a sobra do teto. | §2.2.1 |
| **C3** | `unmet` redefinido no ponto novo (fim do dia, insumo + bem final), com as variáveis `effective`/`demand` e a subtração do `in_transit`. | §2.2.2 |
| **A1** | Instrumentação do R4a0 especificada: método novo, série diária, matriz de fecho, p90/p10, `arb_tons`/`spread`; harness `--r4-diag`. | §4.4 |
| **A2** | Gates de piso/teto medidos **no fecho**, com banda de tolerância derivada de 20%/dia e passo de 6%, e amostra restrita a custo estável (≤1%/dia). | §4.3 |
| **A3** | Tabela de conservação corrigida: o comprador é **cidade simulada** nas duas pernas (−V/−F e `ΔBan`). | §3 |
| **A4** | Fallback congelado sem markup + interação com o teto de concorrência importada declarada. | §2.1, §5-2/3 |
| **A5** | Nomes separados: âncora de origem × referência de origem × custo entregue (CIF) × MA30; gatilho no entregue. | §2.3 |
| **M1** | A passada **reusa** escada/matching/liquidação de `trade_national`/`trade_world` via helpers extraídos (R4b-0, sha-neutro), não duplica. | §2.2.1, §4.2, §7 |
| **M2** | Extração de `operating_of` de lambda para método, incluindo as duas cópias inline; orçada. | §2.1, §7 |
| **M3** | `production.cpp` preserva a receita de co-produto (`:289-310`); o helper é decomposto (folha/opex × insumo). | §2.1 |
| **M4** | Direção da guarda corrigida: bloqueia **comprar** de origem com entregue > 3× MA30 e **vender** para destino < MA30/3. | §2.3 |
| **M5** | Exclusão de comida no algoritmo e na flag (`arb_food: false`). | §2.2.2, §4.1 |
| **M6** | Pin legado de 90 d ancorado em `R3.md:62,77` (e `R2.md:421`), não no §18. | §4.2 |
| **M7** | Declarada a hipótese da razão agregada (`prices.cpp` Σ/Σ × média por prédio em `production.cpp`). | §1.3, §2.1 |
| **M8** | `fleet_scale` qualificado como capacidade real do R3c (`trade.cpp:2491-2513`), não do R8. | §1.6, §2.2.4 |
| **M9** | `spread` usa **abertura nos dois lados**; ofertas construídas de `open_prices()`, imune a escritor intra-dia futuro. | §2.2.2 |
| **B1** | Tarifa citada nos sítios reais (`:399-405`, `:835-836`, `:944`, `:1046`, `:1445-1453`, `:1555`, `:1626-1627`). | §1.4 |
| **B2** | `ΔM` ancorado em `sim_core.cpp:1551/1642` e `sim_day.cpp:27`. | §1.8, §3 |
| **B3** | `firm_sub + service_sub == private_cash` em `sim_types.h:1882/2142/2173`. | §1.8 |
| **B4** | Save v45 = `R3.md` §17 (`:1245-1312`). | §1.8 |
| **B5** | `trade_world()` termina em `trade.cpp:2642` (`shipments_today` em `:2641`). | §1.6 |
| **B6** | `edge/definitions_loader.cpp`. | §6 |
| **B7** | `imported` entra em `trade.cpp:2087`; `:2089` é só `import_price`. | §1.4 |
| **B8** | R4c1 e R4c2 repetem o 90 d do combo tudo-false. | §4.2 |

### 0.3 Achados do QA da rev2 (N1-N4, baixos) — rastreabilidade

IDs do relatório `qa_r4_plano_rev2.md` (rev2 = `b02e1fae`). Nenhum deles muda
algoritmo, ordem de passada ou decisão de desenho; todos são amostra de gate,
instrumentação ou declaração.

| ID | Correção na rev2.1 | Onde |
| --- | --- | --- |
| **N1** | Amostra dos gates de piso/teto **exclui os pares congelados** (D12: `operated_capacity < ε` ou `var_unit` não finito/≤0) e a exclusão é **declarada**; os excluídos são reportados à parte, por motivo. | §4.3-B |
| **N2** | R4a0 exporta **todos** os gates do §4.3: série diária de preço por produto×cidade e índice de insumo por **cadeia** (gate de espiral), `stock` cidade×produto (gate D), contador de embarques com `spread ≤ 0` e `Σdébito`/`Σcrédito` da passada. | §4.4, §4.2 |
| **N3** | Regra anti-estocagem declarada **também na perna de venda**: destino só recebe com **falta real** ou `stock` abaixo da **própria cobertura** (`inventory_cover_days`); o que entra é consumido, não estocado. | §2.2.3 |
| **N4** | `price_index` do gate de deflação passa a ser **CESTA FIXA** (pesos de `sold` do dia 30, Laspeyres); a cesta **corrente** é publicada como diagnóstico, não gateada. | §4.3-B, §4.4 |
| **R2** (=B1r) | Comida gateada pelo pin do **próprio horizonte**: **113/104/112** de 179 em 10/90/365 d (não o 112 solto). | §4.3-A, §5-6 |
| **R3** (=B2r) | `import_price` da arbitragem = âncora + tarifa; a **divergência declarada** dos layers nacional/mundial (âncora pura, `trade.cpp:2089`/`:2534`) fica registrada com tarifa 0 hoje e dívida explícita para quando a tarifa ligar. | §2.2.4, §1.4 |
| **R4** (=B3r) | API real do preço mundial: `world_price.row(product, day).has_data` / `.ma30` (`world_state.h:771-817`), não `row(p)`/`has_data(p)`. | §2.2.2, §2.3 |
| **R5** (=B4r) | §3 declara que a **linha 1 é a fusão das linhas 3+4** do contrato do R3 (`R3_plano.md:632-633`). | §3 |
| **N5** | `var_unit` usa a **régua** `jobs·wage`; a folha **devida/paga** (`plant_payroll` × escolaridade × `pay_scale` × `crop_liquidity`, `labor.cpp:632-648`, `wage_arrears` `:660-667`) e o `operating` do **dia** (produção já rodou) ficam **declarados**, com `payroll_ratio` publicado. | §2.1 |
| **N6** | Cobertura corrigida: a perna de **compra** usa a reserva do comércio normal (**1 dia**, `trade.cpp:1869-1873`); `kArbMinCoverDays = 0,5` vale só na perna de **venda** (D5). A assimetria é declarada. | §2.2.2, §2.2.3 |
| **N7** | **Tarifa 0 hoje** declarada na tabela de conservação, com a terceira parte (Tesouro) e a divergência de `import_price` explicitadas para `t > 0`. | §3 |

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
| Referência da elasticidade de demanda | `prices.cpp:29-43` (`price_demand_scale`), `consumption.cpp:411-412` | mantido (D7); efeito declarado |
| Proxy do custo de energia da planta | `prices.cpp:181-183` e `production.cpp:287-288` (`city.power_cost_per_value × base`) | mantido, **declarado**: a energia continua indexada ao base |
| Piso do passo diário | `prices.cpp:73-74` e `:259-260` (`max(0,05 × base, 0,06 × open)`) | mantido: é amortecimento, não preço |
| Leque das alavancas de comando | `economy_sim.cpp:1451-1452` (`apply_set_market_price`) e `:3090-3091` (`apply_price_shock`) — `clamp(base×0,1, base×10)` | mantido, **mas declarado**: se o piso no custo levar o equilíbrio abaixo de `0,1×` do base, o leque de teste aperta (não é regra de simulação; alargar no R4a0 se o dado pedir) |
| Fallback de co-produto sem mercado | `production.cpp:304`, `ai_view.cpp:832,872` | mantido |

### 1.2 A regra do dia (cidade × produto **com produtor local**)

`sim/prices.cpp:45-240` (fase 8 do dia, `sim_day.cpp:177-179`), depois de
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
(`sim/sim_constants.h:739,752-755,756-759`). **O markup 8–220% é exatamente o
que o normativo manda manter.**

Cidade **sem produtor local** (`prices.cpp:75-114`): o alvo é a referência de
origem do dia (`city.import_price[p]`, âncora + tarifa, **sem frete**), nos dois
sentidos, com a mesma suavização e o mesmo passo; **sem importação do dia
(`imported ≤ 0`) o preço não se move** — não se inventa cotação.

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
   capacidade. O numerador atual é **parcialmente** operado (`workers` já é
   sazonal; `opex` não), então dividir pela capacidade nominal **subestima** o
   custo por tonelada produzida. A D2 fecha isso com numerador e denominador
   ambos operados (§2.1).
2. **`opex` e folha são por operação, não por tonelada**: `paid_opex = opex ×
   opex_factor × operating` e a folha é paga sobre as vagas × operação
   (`labor.cpp:84-110`, `:640-641`), nunca por tonelada. Hoje, portanto, o
   "custo unitário" já é uma mistura declarada de variável (insumo, energia) e
   quase-variável (folha/opex acompanham a operação, com piso de stand-by de 5%).
3. **Insumo só do primeiro produtor** (`break` em `:172`/`:179`): cidade com
   receitas diferentes no mesmo produto usa o custo de uma delas.
4. **Assimetria intra-dia**: `unit_input_cost` lê `city.markets[input].price`
   **durante** o laço que já reescreveu os produtos de índice menor (`:225`).
   Insumo de índice menor entra com o preço **de hoje**; insumo de índice maior,
   com o de **ontem**. `open_prices()` já tem o snapshot limpo do prólogo
   (`sim_core.cpp:968-978`) e é a fonte do R4a.
5. **Duplicação da fórmula** em `production.cpp:275-288` (margem e corte de
   produção, `:309-322`): a mesma conta, escrita duas vezes. **Hipótese
   declarada (M7):** o `unit_labor_opex` de `production.cpp:183-185` (média
   **por prédio**, dividida por `building.capacity`, sem `output_scale`) só é
   idêntico ao de `prices.cpp:131-145` (razão **agregada** Σ/Σ sobre a
   capacidade nominal de todos os prédios do produto) quando a cidade tem **um**
   prédio por produto; com vários, os dois números divergem. O R4a0 publica
   `multi_building_pairs` para medir o tamanho do caso.

### 1.4 Referência de origem, competitividade, frete e tarifa

- Oferta externa = preço local do vendedor × `competitiveness(nation)`
  (`fx.cpp:80-98`: `rate/base_rate` preso a `[kFxBandLow, kFxBandHigh]`, 1,0 em
  regime fixo) + frete (`freight.cpp:130-143`). Tarifa 0 nesta fase: entra em
  `trade.cpp:399-405`, `:835-836`, `:944`, `:1046`, `:1445-1453`, `:1555`,
  `:1626-1627` (B1).
- **O que o código grava em `city.import_price[p]` não é o custo entregue.**
  É a **referência de origem**:
  `origin_anchor = preço do vendedor × competitiveness` (`trade.cpp:1958-1962`),
  **sem frete**; os layers de comida/bens somam a tarifa
  (`:1046`, `:1626-1627`) e os layers nacional/mundial gravam a âncora pura
  (`:2089`, `:2534`). O frete vive à parte em
  `import_value = goods_value + freight` (`:2088`, `:2533`).
  **R3/B2r — duas convenções no código, declaradas:** com **tarifa 0 hoje**
  (N7, §3) "âncora pura" e "âncora + tarifa" são o mesmo número. Quando a fase
  política ligar `t > 0`, comida/bens (`:1046`, `:1626-1627`) gravam âncora +
  tarifa e nacional/mundial (`:2089`, `:2534`) gravam âncora pura. A **regra do
  R4** é a das camadas de comida/bens (âncora + tarifa, **sem frete**): é a
  grandeza que a regra de preço consome e a que a arbitragem grava (§2.2.4); a
  harmonização dos layers nacional/mundial fica registrada como dívida
  declarada da fase de tarifa, não corrigida no R4 (R4b-0 é sha-neutro).
- **O custo ENTREGUE** (o "CIF" do R4) é
  `origin_anchor + unit_tariff + unit_freight = offer.unit_cost` da escada
  (`:1445-1453`, `:1960-1962`, `:2514`). É essa a grandeza do gatilho da
  arbitragem (§2.3), não `import_price`.
- A regra de preço consome a **referência de origem** (sem frete) como alvo/teto
  (`prices.cpp:102-113,211-214`). Isso é mantido e **declarado** — e é a
  **D13**: o frete é serviço do setor de transporte (R3b), não valor do bem;
  `freight_share` publicado (§2.3).
- O par gravado na liquidação é `buyer.imported[p]` (`:2087`) e
  `import_price[p]` (`:2089`) no nacional; `:2532-2534` no mundial (B7). **Toda
  arbitragem que liquide grava os dois**, senão o piso e o teto importado da
  cidade não veem a importação e o preço não converge.

### 1.5 Estoque como pool do mercado regional e o gatilho físico de 3 dias

`Market` (`sim_types.h:186-208`) é um pool único por cidade×produto:
`stock`, `price`, `supply` (produção do dia), `demand` (compras realizadas),
`effective` (tentativa de compra com caixa/insumo por trás), `desired` (desejo,
sinal da IA), `sold`, `sold_prev`. Não há inventário de comerciante: quem
importa paga e o bem entra no mesmo pool da cidade.

O gatilho físico do comércio é `ws.inventory_cover_days = 3,0`
(`world_state.h:1259`):

- comprador entra na escada se `gap = 3 × daily − (stock + in_transit) > 0`
  (`trade.cpp:1861-1867` nacional; `:2328-2333` mundial);
- vendedor oferece `sellable = stock − daily` (`:1869-1873`, `:2335-2338`),
  i.e., guarda **1 dia** de consumo local;
- a mesma constante alvo aparece em `production.cpp:233`
  (`desired_stock = sold_prev × cover_days`) e em `trade.cpp:146,1301`.

Ou seja: **hoje o fluxo só nasce por falta física**; não existe comprador que
apareça porque o preço entregue está abaixo do preço local.

### 1.6 Camadas nacional (R3a) e mundial (R3c)

- `trade_national()` (`trade.cpp:1722-2180`): no-op sem
  `rework.external.national_layer`; agrupa por nação, escada por custo entregue
  (`unit_cost = origin_anchor + unit_freight`, com
  `origin_anchor = price × competitiveness`, `:1958-1962`), desempate por
  cidade; liquida por `trade_firm_pay` + `firm_receive` + `settle_freight`
  (`:2040-2078`); consome o **teto único** `kMaxShipmentsPerDayShared =
  2·kMaxShipmentsPerDay` (`sim_constants.h:848-856`, `ws.shipments_today`).
- `trade_world()` (`trade.cpp:2186-2642`; B5): no-op sem
  `rework.external.world_trade`; só bens **não alimentares** (comida fica em
  `trade_food`, `:2314-2317`); mesma escada, bônus de permanência de 1% **na
  ordenação** (`WorldPrice::kSupplierBonus`, `world_state.h:479-481`);
  liquidação com **caixa real** (`trade_firm_room(true)`, sem governo, `:2477`)
  e registra `world_price.note(product, goods_value + freight, amount)`
  (`:2537`) e `bop::note_ca` (`:2559-2560`); `shipments_today` em `:2641`.
- A capacidade de frota usada pelos dois é a **real do R3c**
  (`route_demand`/`fleet_capacity_scale`, `trade.cpp:2491-2513`), não a do R8
  (M8).
- `phase_world()` roda depois de `phase_national()` e antes de `phase_raw()`
  (`sim_day.cpp:103-114`).
- **Duplicação existente (M1):** a necessidade diária de insumo
  (`city_demand`) é recalculada em três cópias — `trade_goods` (`:1177`),
  `trade_national` (`:1750`) e `trade_world` (`:2216`). O R4b-0 extrai uma
  função só e prova a neutralidade com os pins.

### 1.7 O que o `world_price`/MA30 é — e o que não é

`WorldPrice` (`world_state.h:469-834`): por produto, anel de 30 dias de
**calendário** com valor/volume **CIF executado** (FOB + frete, **sem tarifa**),
`p10/p90`, `unserved`, `coverage`; dia com `< kMinTxns = 3` transações, sem
volume, ou abaixo de `min_volume_share = 1%` do volume da janela é **`carried`**
(peso 0 no MA30, nunca interpola; `finalize_day` `:731-769`); `ma30` = média
ponderada por volume dos dias válidos (`:771-817`); sem dia válido,
`has_data = false` → **`no_data` honesto**. `row.unit` é o último unit value
executado (com `age_days`). O anel é **runtime puro** (fora do save).

**Não é** um preço de referência de decisão: é índice **informativo** no R3 —
não reescreve preço local (`R3_plano.md:347-349`) — e é **lagging** (30 dias
calendário), **fino** (`min_txns` 3) e **ausente** nos bens de comércio raro.

### 1.8 O que o R4 não pode quebrar

| Invariante | Onde | Regra para o R4 |
| --- | --- | --- |
| `M` conservado (`ΔM == emission_today + bank_money_today`) | `sim_core.cpp:1551` (chamada) e `:1642` (definição); `sim_day.cpp:27` (traço) | arbitragem é pagamento privado↔privado: `ΔM = 0`, nada de caixa novo |
| `firm_sub + service_sub == private_cash` | R1a, `sim_types.h:1882`, `:2142`, `:2173` | `trade_firm_pay`/`firm_receive`/`service_receive`/`settle_freight` |
| Claim/depósito (R2b1) | `deposit.cpp:105-167` | arbitragem usa `trade_firm_room(true/false)` (saque atômico) |
| Preço finito e > 0 | `prices.cpp:21-26`, `check_invariants` | preço inválido nunca é publicado; ramo congelado declarado (D12) |
| Comida (portão M2) | harness `c1_world_ai_365.gd` | R4b não arbitra comida (D5); R4a não pode piorar o portão |
| Determinismo | A2 da D-131 (`R3_plano.md:838`) | `std::map`/chaves inteiras/`stable_sort` com desempate completo |
| Save | v45 (`R3.md` §17, `:1245-1312`; B4) | flags OFF não gravam chave nova; ligadas só publicam |
| OFF bit a bit | pins de `main` (§4.2) | o caminho com flag false tem de sair do mesmo lugar de hoje |

---

## 2. Modelo proposto

### 2.1 R4a — piso = custo variável

**Fórmula (substitui `prices.cpp:184-187`; o markup de `:193-201` não muda):**

```
// operating_b: labor.cpp:39-60 extraído para SimCore::operating_of(city,b)
// (M2). As cópias inline de labor.cpp:549-559 e :619-631 passam a chamar o
// método; o fator de energia fica no chamador, como hoje. `opex_factor`
// (labor.cpp:20-26, fator de profundidade) é extraído junto.

// D1: folha+opex INCORRIDOS no dia — a mesma base de labor.cpp:84-110
labor_opex_b = (jobs_b·wage_b + opex_b·opex_factor_b) · operating_b

// D2: numerador e denominador carregam `operating`; a razão é a régua
// unitária, não o custo do dia dividido pela capacidade nominal
operated_capacity = Σ_b capacity_b · output_scale_b · operating_b

primária (recipe < 0 && input_product < 0):
    // D3: régua DECLARADA (ai_templates.cpp:42-73, jobs_per_ton/wage/opex_per_ton)
    unit_labor_opex_op = jobs_per_ton·wage + opex_per_ton·depth_opex_factor
    // sem declaração: cai no observado (mesma razão de labor_opex_b)
industrial:
    unit_labor_opex_op = Σ_b labor_opex_b / max(operated_capacity, ε)

unit_input_cost = Σ_slot input_qty/yield · open_prices()[city][input]   // :147-180
power_term      = industrial ? city.power_cost_per_value · base : 0    // :181-183
var_unit        = unit_input_cost + unit_labor_opex_op + power_term
```

**Ramos (D12 + A4) — o markup só existe quando há piso:**

```
congelado = !isfinite(var_unit) || var_unit ≤ ε || operated_capacity < ε

if congelado:
    target = market.price          // preço ANTERIOR, sem ×(1+markup)
    prices.no_operated_capacity[p] += 1   // se operated < ε
    prices.no_cost_floor[p] += 1          // se var_unit ≤ 0 / não finito
else:
    cost_floor = var_unit
    target = cost_floor × (1 + markup)    // markup 8..220%, :193-201

// teto de concorrência importada nos DOIS ramos; `import_price` é a
// REFERÊNCIA DE ORIGEM (âncora + tarifa, sem frete) — nunca "CIF"
if import_price[p] > 0 && imported[p] > 0 && import_price[p] < target:
    target = congelado ? import_price[p]
                       : max(import_price[p], var_unit)
```

- **Por que o fallback não deriva +8%/dia (A4):** com `target = market.price`
  e `next = price + (target−price)·0,20`, o preço fica **exatamente** no
  anterior. O único movimento possível é a descida até a referência de origem
  quando há importação mais barata (`imported > 0`), limitada pelo passo de 6%.
  É o "congelado, mas ainda sujeito ao teto de concorrência importada" da D12.
- **`base` sai do piso**; permanece como preço inicial, referência de
  elasticidade, proxy de energia e amortecimento de passo (§1.1).
- **Snapshot de abertura no insumo**: troca `city.markets[input].price` por
  `open_prices()[city][input]`. Remove a assimetria de ordem (§1.3-4), corta a
  realimentação intra-dia e é pré-requisito do gate de deflação: o custo de
  hoje passa a depender só do fecho de ontem.
- **D2 — o que "operado" muda de fato:** como numerador e denominador carregam
  o mesmo `operating`, a razão é a régua unitária da planta; o caso que o
  denominador nominal erra hoje é a **extração** (estágio 5%) e a **entressafra**
  — lá o numerador observado cai com a operação e a capacidade nominal não, e a
  conta antiga subestimava o custo por tonelada. Para indústria com `jobs` fixos
  a razão é a mesma do custo cheio; o ganho é não depender da utilização do dia.
- **N5 — "folha" no `var_unit` é a RÉGUA, não o caixa — declarado.** A fórmula
  acima usa `jobs·wage` (D1/D3). O que a firma **realmente paga** é
  `jobs × plant_payroll × operating × pay_scale × crop_liquidity`, com
  `plant_payroll = Σ_level education_mix[level]·fill[level]·wage_by_level[level]`
  (`labor.cpp:632-648`), e a **folha devida** do dia (já com a redução da D-099)
  é a base de `wage_arrears = due_wages − paid_wages` (`labor.cpp:660-667`).
  Duas diferenças ficam **declaradas**: (a) `pay_scale < 1` (folha atrasada) e
  `crop_liquidity < 1` fazem o pago cair abaixo da régua, então o piso do R4 é
  piso **de régua**, não de caixa; (b) `operating_of` lê `last_utilization` —
  na fase de preços ela **já foi reescrita pela produção do dia**
  (`sim_day.cpp:101` × `:178`), enquanto a folha do dia foi calculada **antes**
  dela (`:98`), i.e., a folha pagou a utilização anterior e o `var_unit` lê a de
  hoje. O R4a0 publica `payroll_ratio = paid_wages / (jobs·wage·operating)`
  (p50/p90) e `wage_arrears` para medir as duas diferenças; **nenhuma das duas é
  corrigida no R4** (mudaria o piso e a conservação da folha).
- **D3 — primária declarada:** `ai_templates.cpp:42-73` é a **fonte única** dos
  21 primários (`kPrimaries`, lida por `primary_template_table()`); os números
  são engenharia declarada, não observação. Sem template (bem sem primário
  declarado), cai no observado e, se o resultado for ≤ 0, no ramo congelado.
- **Helper decomposto (M3):** em vez de um `unit_variable_cost` monolítico,
  dois helpers:
  - `SimCore::unit_labor_opex(city, product, LaborCostSource{LegacyNominal,
    Operated})` — folha+opex por capacidade (nominal ou operada);
  - `SimCore::unit_input_cost(building|city, recipe, PriceSource{OpenSnapshot,
    Market})` — insumo por tonelada da receita.
  `prices.cpp` usa `Operated + OpenSnapshot` (piso) e o caminho
  `LegacyNominal + Market` fica para a flag off (mundo bit a bit).
  `production.cpp` usa `Operated` para folha/opex e a **receita do próprio
  prédio** para insumo, preservando a margem com **receita de co-produto**
  (`production.cpp:289-310`) — o corte não volta a achar prejuízo onde não há.
- **Publicação** (só leitura; §4.4): `prices.var_unit_p50/p90` por produto,
  `prices.price_over_base`, `prices.price_over_var`, `prices.no_cost_floor`,
  `prices.no_operated_capacity`, `prices.cif_bound_days`,
  `prices.operated_ratio`, `prices.multi_building_pairs`, e a série/matriz do
  R4a0.

**Efeito esperado e declarado:** com superabundância o preço cai até
`var_unit × (1 + 0,08)`; hoje ele para em `base` (ou no custo, se maior). Isso
muda o nível de preço de qualquer bem cujo custo variável esteja abaixo do base
— é o objetivo do normativo e **cria baseline novo** quando ligado.

**Por que não derruba a economia (argumento, não medição):** o piso é um sistema
de Leontief `p_i = (Σ_j a_ij · p_j + w_i)(1+m)` com `m ≥ 0,08`. Com folha/opex
positivos existe ponto fixo positivo único; a dinâmica diária (20% de
convergência, 6% de passo) é contrativa dentro do domínio. O risco não é
divergir para zero, é **cair de nível** (§5-1).

### 2.2 R4b — arbitragem por preço

#### 2.2.1 Posição no dia, reuso e teto (D10, C2, M1)

`trade_arbitrage()` é o **último passo de `phase_trade`**, entre
`trade_goods()` (`trade.cpp:2647`) e o `finalize_day` do `world_price`
(`:2651-2656`):

```
phase_trade():          // trade.cpp:2645-2658
    trade_food();       // comida, prioridade de fase
    trade_goods();      // bens não alimentares
    trade_arbitrage();  // R4b — depois de TODO o comércio e do consumo
    finalize_day(); observe();
```

Por que exatamente aí:

- **D10 precisa ser lido com o `finalize_day`:** rodar depois do *retorno* de
  `phase_trade` jogaria o volume no anel do dia seguinte (o `finalize_day` zera
  `day_value`/`day_volume`, `world_state.h:763-767`). A chamada é o último passo
  **antes** dele — depois de todo o comércio, no anel do próprio dia.
- **C2/D10:** `trade_food` e `trade_goods` já consumiram o teto compartilhado
  (`ws.shipments_today`, `:1153`/`:1712`); a arbitragem só usa **a sobra**
  (`kMaxShipmentsPerDayShared`, `sim_constants.h:856`) e nunca passa na frente
  da comida.
- **D9:** nesse ponto o dia inteiro já aconteceu — produção (`sim_day.cpp:101`),
  renda/consumo das famílias (`:117`), região (`:125`), serviços
  (`:147`), `phase_trade` (`:163`) — então `market.effective`/`demand` refletem
  insumo **e** bem final.
- **D9/MA30:** antes de `finalize_day`, o volume do dia entra no anel do
  **próprio dia**; a guarda lê o MA30 do **fecho anterior** (sem
  auto-referência no mesmo dia).
- Antes de `phase_prices` (`sim_day.cpp:178`), então `imported`/`import_price`
  gravados hoje já governam o alvo de preço hoje.

**Reuso (M1) — R4b-0, sha-neutro:** extrair de `trade_national`/`trade_world`
três helpers e usá-los nos dois, em `trade_goods` e na passada nova:
1. `city_input_demand()` — a conta de `trade.cpp:1177/1750/2216` (hoje em três
   cópias; a função passa a ser a única, inclusive para `trade_goods`);
2. `build_offer_ladder(product, buyer, PriceSource)` — `origin_anchor`,
   `unit_freight`, `unit_tariff`, `unit_cost` e `stable_sort` com desempate
   completo (`:1958-1970`, `:2380-2445`);
3. `settle_shipment(pair, amount, policy)` — capacidade por habitante
   (`kTradeCapacityPerCapita`), `fleet_capacity_scale`/`route_demand`,
   `trade_firm_pay`/`firm_receive`/`settle_freight`, estoque→`in_transit`,
   `Shipment`, `TradeOrder`, `imported`/`import_price`/`import_value`,
   `world_price.note`, `bop::note_ca` e os `r3.note_*`
   (`:1990-2095`, `:2464-2560`). `policy` diz se o governo pode pagar
   (`allow_government`): a arbitragem usa **só caixa privado**
   (`trade_firm_room`, sem `government_budget`).
O R4b-0 não muda comportamento: os três chamadores passam a usar o mesmo código
e os pins 10/90/365 têm de sair **idênticos**.

#### 2.2.2 Perna de compra (D9, C3, D5, D6, M9)

```
para cada produto p NÃO ALIMENTAR (food_calories(p) == 0):
  para cada cidade compradora B:
    ref_local = open_prices()[B][p]                    // abertura (M9)
    inbound   = Σ in_transit[to=B][p]                  // :1209-1215
    unmet     = max(0, market.effective − market.demand)  // fim do dia
    unmet_net = max(0, unmet − inbound)                // não pede o que já vem
    day_need  = max(market.demand, market.effective)
    se unmet_net ≤ ε: continua

    para offer na escada de p para B (preço de ABERTURA nos dois lados):
      delivered = offer.origin_anchor + offer.unit_tariff + offer.unit_freight
      spread    = ref_local − delivered
      se spread < kArbMinSpread × ref_local: break    // D14: 5%; escada ordenada
      wp = world_price.row(p, day)                    // world_state.h:771-817
      se wp.has_data
         && (delivered − offer.unit_tariff) > kBubbleMultiple × wp.ma30:
          continue                                   // não paga bolha de origem
      seller_sellable = max(0, stock_seller − daily_seller)  // N6: 1 dia, §abaixo
      amount = min(unmet_net,
                   kArbCoverDays × day_need,          // default 1,0 (defensivo)
                   seller_sellable,                   // N6: reserva normal do vendedor
                   cash_room (trade_firm_room),
                   fleet_room (R3c),
                   kMaxShipmentsPerDayShared − shipments_today)
      se amount > 0: settle_shipment(...); shipments_today += 1
```

- **`unmet` no ponto novo (C3):** `effective` é a tentativa financiada do dia e
  `demand` a compra realizada, nos dois sentidos (`consumption.cpp:414-426`,
  `:1094-1137`, `:1217-1227`; `production.cpp:337-351`). No fim de
  `phase_trade` ele cobre **insumo industrial e bem final**, o que a posição
  antiga (antes de `phase_raw`) não fazia. Limitações **declaradas**: (a) o
  insumo só entra em `effective` quando a usina teve venda ontem
  (`production.cpp:337`), então planta sem venda de ontem subdeclara a
  necessidade; (b) `effective`/`demand` incluem as **vendas de exportação** da
  própria cidade, que entram nos dois lados e **não** afetam o `unmet`; (c)
  `in_transit` é subtraído para não pedir de novo o que o comércio normal já
  mandou (chega dia+1).
- **Por que não há estocagem especulativa:** o volume é limitado pela falta real
  do dia (`unmet_net`) e por `kArbCoverDays × day_need` (1,0 = defensivo,
  não vinculante quando `unmet ≤ day_need`). A cobertura alvo
  (`inventory_cover_days = 3,0`) **não** é ampliada. A mesma regra vale para o
  **destino** na perna de venda (§2.2.3, N3).
- **N6 — a reserva do vendedor na COMPRA é 1 dia, não 0,5.** A perna de compra
  **não** usa `kArbMinCoverDays`: o que ela pode tirar do vendedor é o
  `sellable` do comércio normal, `max(0, stock_seller − daily_seller)`
  (`trade.cpp:1869-1873`; `:2335-2338` no mundial), então a cidade vendedora
  continua guardando **1 dia** da própria necessidade. `kArbMinCoverDays = 0,5`
  (D5) vale **só** quando **a nossa** cidade é a vendedora (§2.2.3). A
  assimetria é deliberada e declarada: a passada não reduz a reserva de trabalho
  de quem não decidiu vender; na perna de venda é a própria cidade que assume o
  risco (perna declarada de risco, gate D).
- **Comida (D5/M5):** o laço começa com `if (food_calories(p) > 0) continue;` e
  a flag `arb_food` (§4.1) existe só para o teste provar a exclusão.
- **M9 — spread sem assimetria:** `ref_local` **e** o preço do vendedor vêm de
  `open_prices()`. Hoje o preço de bens só é escrito em `phase_prices` e
  `phase_clamp` (fim do dia), então a escada já veria a abertura; usar a fonte
  explicitamente imuniza a passada de um escritor intra-dia futuro (serviços
  escrevem só `service_markets`).
- **Efeito de segunda ordem pretendido:** a importação grava `imported` e
  `import_price`; a regra de preço (`prices.cpp:211-214`) puxa o alvo para a
  referência de origem → o preço local desce em passos diários → o spread
  fecha → o fluxo para sozinho. É o mecanismo auto-limitante.

#### 2.2.3 Perna de venda (D5)

Roda **depois** de `trade_food`/`trade_goods`; `stock_now` já está líquido das
vendas normais do dia (não há oferta pendente), então a perna é aditiva sobre o
que **sobrou**, sem subtrair `sellable_normal`.

```
stock_now    = seller.markets[p].stock                    // já líquido do dia
local_demand = max(0, market.demand − city.exported[p])   // compras locais do dia
daily_ref    = max(local_demand, market.sold_prev)        // 1 dia de necessidade
offer_arb    = max(0, stock_now − kArbMinCoverDays·daily_ref)  // D5: 0,5 dia

para cada destino D ≠ origem:
  delivered = origin_anchor + unit_tariff + unit_freight  // custo entregue
  spread    = open_prices()[D][p] − delivered             // espelho da compra
  wp        = world_price.row(p, day)                     // world_state.h:771-817
  elegível se spread ≥ kArbMinSpread × open_prices()[D][p]   // D14: 5%
             e (!wp.has_data OU open_prices()[D][p] ≥ wp.ma30 / kBubbleMultiple)

  // N3: o destino só recebe o que CONSOME — nunca acima da cobertura própria
  daily_D   = max(max(0, demand_D − exported_D), sold_prev_D)
  unmet_D   = max(0, effective_D − demand_D − in_transit[D][p])
  cov_gap_D = max(0, inventory_cover_days·daily_D − (stock_D + in_transit[D][p]))
  cap_D     = unmet_D > ε ? unmet_D : cov_gap_D
  amount    = min(offer_arb, cap_D,
                  cash_room_D, fleet_room, kMaxShipmentsPerDayShared − shipments_today)
```

- `kArbMinCoverDays = 0,5` (D5): a cidade vendedora **nunca** desce abaixo de
  meio dia de necessidade local (`daily_ref`). `local_demand` desconta as
  exportações do próprio dia (`city.exported[p]`); `sold_prev` entra como
  referência conservadora quando não há compra local hoje. Essa reserva de 0,5
  dia vale **só aqui** (a cidade é quem vende); na compra o vendedor mantém
  **1 dia** (§2.2.2, N6).
- **N3 — anti-estocagem também no DESTINO:** o destino só recebe se tiver
  **falta real** (`unmet_D > 0`, o que entra é consumido) **ou** `stock` abaixo
  da **própria** cobertura (`inventory_cover_days = 3,0`), e nesse caso o
  volume para no `cov_gap_D` — nunca sobe acima de 3 dias. Sem isso a perna de
  venda poderia encher um destino sem escassez (só com spread + guarda MA30/3) e
  a arbitragem viraria estocagem especulativa por outro caminho. Com a regra, o
  "pool regional" (`Market`) continua sendo consumo e trânsito, não inventário
  de arbitragem.
- **D14 — spread mínimo nas duas pernas:** `kArbMinSpread = 0,05` do preço do
  destino aqui e do preço local do comprador em §2.2.2; é default **declarado e
  paramétrico** (`arb_min_spread` no `rework.json`, §4.1), não dado observado.
- **Espelho da compra:** "vender caro" usa a mesma variável do gatilho de
  compra — o **preço local do destino** contra o **custo entregue** — com o
  mesmo `kArbMinSpread`. Não existe prêmio sobre a âncora de origem: o vendedor
  recebe `origin_anchor`, o frete vai ao dono (R3b) e o que precisa fechar é o
  spread do destino. Isso vale para **insumo e bem final**; para bem final o
  layer normal pode ter oferecido o estoque todo e não ter vendido, e a perna
  tenta um destino premium com o que restou.
- A perna é declarada de risco (mexe no estoque de trabalho): gate próprio e
  pode ser entregue depois do R4b-1 (§4.2).
- **Não se aplica a comida** (o produto já é filtrado na passada).

#### 2.2.4 Liquidação (A3/M1)

- `settle_shipment` da §2.2.1: comprador paga `amount × unit_cost` pelo caixa
  privado (`trade_firm_pay(abroad, …, flow)`, com `kR1ImportsAbroad` no mundial
  e `kR1TradeDomestic` no nacional), vendedor recebe
  `goods_value = amount × origin_anchor` (`firm_receive`), frete vai ao dono
  (`settle_freight`, R3b), estoque sai do vendedor e entra em `in_transit`
  (chega dia+1), `Shipment`/`TradeOrder` são criados. **Sem
  `government_budget`** e **sem moeda criada**.
- Mesma nação → nacional (`r3.note_national`, sem BoP). Nações diferentes →
  mundial (`world_price.note` e `bop::note_ca` do R3e) — e aí `world_trade`
  tem de estar ligado.
- `imported`, `import_price`, `import_value` são gravados sempre (a regra de
  preço depende disso). A arbitragem grava
  `import_price = origin_anchor + unit_tariff` — a **mesma convenção das camadas
  de comida/bens** (`trade.cpp:1046`, `:1626-1627`), que é a referência de
  origem do R4 (âncora + tarifa, **sem frete**) — e
  `import_value = goods_value + freight`; `settle_shipment` recebe o valor
  pronto, para os layers existentes manterem a fórmula atual (R4b-0 sha-neutro).
- **R3/B2r — divergência declarada dos layers nacional/mundial:** eles gravam a
  **âncora pura** (`:2089`, `:2534`), não a âncora + tarifa. Com tarifa 0 hoje
  (N7, §3) as duas convenções são o mesmo número. Quando a fase política ligar
  `t > 0`, os caminhos divergem em `unit_tariff`: a arbitragem entra na
  convenção **com** tarifa (a que a regra de preço do R4 define) e a
  harmonização de `:2089`/`:2534` fica registrada como **dívida declarada** da
  fase de tarifa — o R4 não altera os layers existentes.

### 2.3 Referência, guarda e nomes (D6, D11, A5, M4)

**Nomes — e o que cada um mede:**

| Nome no plano | No código | Fórmula | Frete? | Tarifa? |
| --- | --- | --- | --- | --- |
| **âncora de origem** | `origin_anchor` | preço do vendedor × `competitiveness` | não | não |
| **referência de origem** | `city.import_price[p]` | âncora + tarifa nos layers de comida/bens (`:1046`, `:1626-1627`); âncora pura em nacional/mundial (`:2089`, `:2534`) | **não** | sim (hoje 0) |
| **custo entregue (CIF do R4)** | `offer.unit_cost` | âncora + tarifa + frete (`:1445-1453`, `:1960-1962`, `:2514`) | **sim** | sim |
| **preço mundial MA30** | `WorldPrice::Row.ma30` | CIF executado (bens + frete), ponderado por volume | sim | **não** |

`import_price` **nunca** é chamado de CIF neste plano. A diferença entre as
duas grandezas é o frete (e a tarifa no MA30), e ela é **declarada**: a regra
de preço continua mirando a referência de origem sem frete; o gatilho da
arbitragem usa o entregue. O frete é serviço pago ao setor de transporte (R3b),
não valor do bem.

**D13 — decisão final do dono (30/11):** o **teto de preço continua SEM frete**
e o status **publica `freight_share`** —
`freight_share = Σ frete pago ÷ Σ (goods_value + frete)` por produto, por
cidade e agregado do dia (publicação de leitura, §4.4). A alternativa "puxar o
entregue para o teto" está **descartada**: mudaria `prices.cpp:102-113,211-214`
e exigiria medição própria. Consequência declarada e mantida: o importador paga
o frete sem repasse automático ao preço local; o `freight_share` mede o tamanho
desse repasse ausente.

**Gatilho e guarda (D6):**

```
gatilho (opção B): spread = ref_local − delivered (custo entregue)
guarda  (opção C): só se world_price.row(p, day).has_data:   // world_state.h:771-817
    compra: rejeita oferta se (delivered − unit_tariff) > kBubbleMultiple × row.ma30
            // NÃO bloqueia importar para cidade com preço local 3× o mundo:
            // isso é o caso em que a arbitragem funciona (derruba a bolha)
    venda:  rejeita destino se ref_dest < row.ma30 / kBubbleMultiple
    no_data: segue SEM guarda; publica reference = "local_pair"
publicação: arb_tons, arb_value, spread realizado (p50/média),
            cif_over_ma30 = delivered_pre_tariff/ma30 − 1,
            freight_share = Σ frete ÷ Σ (goods_value + frete),      // D13
            reference = "local_pair" | "local_pair+ma30_guard"
```

- **API real (R4/B3r):** o preço mundial é consultado por
  `WorldPrice::row(product, day)` — devolve `Row` com `has_data`, `ma30`,
  `unit`, `p10/p90`, `age_days` (`world_state.h:771-817`). Não existe
  `world_price.row(p)` nem `has_data(p)`; o `row` recebe o **dia corrente** e o
  MA30 é o do anel já fechado (a passada roda antes de `finalize_day`, §2.2.1).
- **M4 corrigido:** a guarda é contra **pagar a bolha alheia** (origem cara em
  relação ao mundo) e contra **despejar em mercado colapsado** (destino abaixo
  de MA30/3) — não contra importar para a cidade cara local.
- **Sem auto-referência:** a guarda lê o MA30 do fecho anterior (a passada roda
  antes de `finalize_day`).
- **Mismatch de unidade, declarado:** o MA30 é CIF **sem tarifa**; a guarda
  compara `delivered − unit_tariff` com o MA30. Com tarifa 0 hoje a diferença é
  nula; quando a fase política ligar tarifas, a comparação continua maçã×maçã.
- **`no_data` é estado honesto:** sem MA30 o fluxo funciona no par local e o
  status publica `reference = "local_pair"`; nunca se inventa referência.

### 2.4 O que NÃO muda

Markup `0,08..2,20` e a forma `ln(1+excesso) + prêmio de ocupação`
(`prices.cpp:193-200`); `kPriceSmoothing = 0,20` e o passo diário
(`:73-74,224,259-264`); o teto de concorrência importada nos dois sentidos
(`:211-214`), agora sobre a **referência de origem** (sem frete — **D13**); o
frete **nunca** entra no teto (é serviço do setor de transporte, medido por
`freight_share`); o
estoque como pool regional (`Market`, §1.5); o teto único de embarques
(`kMaxShipmentsPerDayShared`); frete ao dono (R3b); os limites de capacidade
(R8/frota real); a IA (`ai_brain`) — ela lê preço, não regra de preço; a
**elasticidade ancorada no base** (D7): com o preço abaixo do base,
`price_demand_scale` devolve 1,0 e o freio de demanda some — o efeito é
declarado e medido, e a recalibração fica para pós-R4.

---

## 3. Contrato e conservação (A3)

A arbitragem **não** cria nem destrói dinheiro: é o par da linha 3 do contrato
do R3 (`R3_plano.md:632`), **sem** a linha 7 (BC) e sem as linhas 8/9 (RoW), o
que mantém `ΔM = 0`.

**R5/B4r — a linha 1 desta tabela é a FUSÃO das linhas 3 e 4 do R3**
(`R3_plano.md:632-633`): o R3 separa "B paga FOB a A" (linha 3) do "frete ao
dono" (linha 4, hoje Tesouro). Aqui as duas aparecem juntas porque o frete já é
serviço do dono (R3b) e cai no **mesmo bolso privado** da origem (`+F` em A) —
não há terceiro. A soma das duas continua `Σ débito == Σ crédito`.

**N7 — tarifa `t = 0` hoje, declarado.** As citações da tarifa
(`trade.cpp:399-405`, `:835-836`, `:944`, `:1046`, `:1445-1453`, `:1555`,
`:1626-1627`) todas resultam em `unit_tariff = 0` nesta fase, então a tabela
**não** tem linha de tarifa e `ΔTes = 0`. Quando a fase política ligar `t > 0`,
o par ganha uma **terceira parte** — Tesouro: B `−t`, `ΔTes +t` via
`treasury::collect` (`R3_plano.md:634`), `Σ tarifa == ΔTes` — e o registro de
`import_price` passa a divergir entre camadas (§2.2.4); `ΔM = 0` e a identidade
de claim continuam valendo.

**Nas duas pernas o comprador é uma cidade simulada** (não existe "comprador
externo"): o pagamento sai de `buyer_city.trade_firm_pay(...)` com saque
atômico de claim (`trade.cpp:2477`, `:2520`; `deposit.cpp:105`).

| # | Evento | ΔFir (A vendedor / B comprador) | ΔBan | ΔM | Checagem |
| --- | --- | ---: | ---: | ---: | --- |
| 1 | **Compra barato** (B importa de A; nacional se mesma nação, mundial se cruza) | `+V+F` (A, com `+F` no privado da origem/R3b) / `−(V+F)` (B), dos quais `x` do claim: `ΔFir_B = −(V+F−x)` + `ΔBan −x` | `−x` (claim de B) | **0** | `Δclaim = ΔD_f = Δbank.cash = −x`; `Σ débito == Σ crédito`; `Σ frete_pago == Σ frete_recebido` |
| 2 | **Venda caro** (A — cidade simulada — exporta para B — cidade simulada) | mesma forma da linha 1, com A e B trocados: `+V+F` (A) / `−(V+F)` (B) | `−x` (claim de B) | **0** | mesma identidade; **não** existe "comprador externo" |
| 3 | **Estoque** | — | — | 0 | `stock −= amount` (A); `in_transit → stock` (B, dia+1); `Σ stock + Σ in_transit` conservado |
| 4 | **BoP (só mundial)** | — | — | 0 | `bop::note_ca(A, +V)`, `bop::note_ca(B, −V)` (`trade.cpp:2559-2560`); `Σ CA = 0` no par |
| 5 | **Frete** | já em 1/2 | — | 0 | `Σ frete_pago == Σ frete_recebido`; sem `government_budget` |

Gates contábeis (por dia, no harness): `ΔM == emission_today +
bank_money_today` (núcleo já verifica, `sim_core.cpp:1551/1642`;
`sim_day.cpp:27`); `Σ debitado == Σ creditado` na passada;
`firm_sub + service_sub == private_cash` (`sim_types.h:1882/2142/2173`);
`Σ frete_pago == Σ frete_recebido`; preço finito e > 0 em todas as
cidades×produtos.

---

## 4. Flags, sub-fases, baselines e gates

### 4.1 Flags (bloco novo `rework.prices`; **no R4c1 o JSON do jogo liga só `floor_cost`**)

```json
"prices": {
  "floor_cost": false,
  "arbitrage": false,
  "arb_food": false,
  "arb_min_spread": 0.05,
  "arb_cover_days": 1.0,
  "arb_min_cover_days": 0.5,
  "bubble_multiple": 3.0
}
```

- Lido em `edge/definitions_loader.cpp` (bloco `prices`, como `external`),
  guardado em `PricesRework` (`sim/world_state.h`, ao lado de
  `ExternalRework`) e devolvido em `get_rework_params()`.
- **Compilado = OFF** (`PricesRework{}`, todos os bool false), como o
  `ExternalRework` legado: um mundo sem definitions continua com a regra de
  hoje. O loader **não** aplica default `true` como faz no `external` — o flip
  é explícito no `rework.json`. O bloco acima é a **lista de flags e
  sub-parâmetros**; o valor que o jogo usa é o do JSON. **No R4c1
  (30/11/2026) o JSON do jogo tem `"prices": {"floor_cost": true}`**
  (`arbitrage` continua false — D17). **No R4c2 (01/12/2026), autorizado pelo
  dono, o JSON passa a `{"floor_cost": true, "arbitrage": true,
  "arb_sell": false}`**: a perna de compra entra (o ON do R4b-1) e a de venda
  continua não promovida (D17; `arb_sell` tem default compilado `true`, por
  isso o `false` é explícito). O combo tudo-false usa
  `--prices-floor=0 --prices-arbitrage=0` (o fallback compilado) e é ele que
  reproduz o legado.
- `floor_cost` e `arbitrage` são independentes. `arbitrage` **exige**
  `external.national_layer` (é o único caminho que mantém o teto compartilhado
  `ws.shipments_today`); pares entre nações exigem também `world_trade`.
  Combinação inválida → flag tratada como desligada + motivo no status.
- `arb_food` existe para a exclusão da D5 ser **testável**: `false` no R4b e
  `true` é combinação não suportada (tratada como `false` com
  `prices.config_note`).
- `arb_min_spread`, `arb_cover_days`, `arb_min_cover_days` e `bubble_multiple`
  são **defaults declarados de balanceamento** (não dado observado). D5 fixou
  0,5 dia na perna de venda; D6 fixou 3,0×; **D14 fixou `arb_min_spread = 0,05`
  nas DUAS pernas** — paramétrico: mudar o valor no `rework.json` não exige
  recompilar, e o gate C (§4.3-C) mede o spread realizado **com** esse mínimo.

### 4.2 Baselines e sub-fases

**Pins de `main` (`931bccb2`, default do jogo = R3 ON)** — `R3.md` §18:
`de5fd18e…` (10 d) / `81c3a4f6…` (90 d) / `2bb83ef5…` (365 d), em
`:1527-1529`. `money_end` 6.523.825.051,27 / 6.588.809.469,31 /
6.598.865.755,16; falências 0/0/3; comida 113/104/112 de 179; drift
−0,004742/0,005172/0,006706; 0 violações.

**Combo tudo-false (`rework.*` false)** — 10 d e 365 d em `R3.md` §4
(`:1513-1514`); o **90 d é o pin legado** `3d0d148d…`, medido em `R3.md:62,77`
(e `R3_plano.md:785`; o mesmo do R2c, `R2.md:421`), **não** no §18 (M6).

| Combo | 10 d | 90 d | 365 d |
| --- | --- | --- | --- |
| **R4-OFF** (= default de `main`) | `de5fd18e…` | `81c3a4f6…` | `2bb83ef5…` |
| **legado tudo-false** (`rework.*` false) | `362e6135…` | `3d0d148d…` | `711c1ff8…` |

Encadeamento (como o R2/R3): **o OFF de cada sub-fase é o ON da anterior, bit a
bit**, nos três horizontes.

| Sub-fase | O que muda | Referência bit a bit | Gates do ON |
| --- | --- | --- | --- |
| **R4a0 — instrumentação** | helpers (`operating_of` extraído, `unit_labor_opex`, `unit_input_cost`) + `get_price_diagnostics` (§4.4); **nenhuma flag**, nenhuma regra | **OFF = default de `main`**: `de5fd18e…` / `81c3a4f6…` / `2bb83ef5…` | série diária + matriz de fecho exportadas, **cobrindo todos os gates do §4.3**: preço por produto×cidade e índice de insumo por cadeia (espiral), `stock` cidade×produto (gate D), contador `spread ≤ 0`, `Σdébito`/`Σcrédito` da passada, `price_index` de cesta fixa (N2/N4); `var_unit` nominal × operado publicado; `multi_building_pairs`; 0 violações |
| **R4a — piso = custo variável** | §2.1 com `floor_cost = true` | = ON do R4a0 | estabilidade (§4.3-A) + gates de preço no fecho (§4.3-B) |
| **R4a2 — encargo de capital** | **CONDICIONAL (D4/D15)**: só abre se os números do R4a pedirem — decisão com `price/var_unit` p50, `arrears` e falências **em mãos**, sem limiar pré-comprometido; acrescenta depreciação/juro ao piso | = ON do R4a | idem R4a, com `price/var_unit` e `arrears` melhores |
| **R4b-0 — helpers compartilhados** | extrai `city_input_demand`/`build_offer_ladder`/`settle_shipment` (§2.2.1); **sem flag nova** | = ON do R4a (ou R4a2, se executado) | estabilidade (§4.3-A) idêntica ao R4a; os pins têm de sair iguais |
| **R4b-1 — comprar barato** | §2.2.2, `arbitrage = true` | = ON do R4b-0 | os de R4a **+** gates de arbitragem (§4.3-C) |
| **R4b-2 — vender caro** | §2.2.3 | = ON do R4b-1 | os acima **+** gate de insumo essencial (§4.3-D) — **MEDIDA, NÃO PROMOVIDA (D17, 30/11)**: as três tentativas seguiram reprovando C1/C2 e `unserved`; a perna fica atrás de `arb_sell=false` e não entra no default |
| **R4c1 — flip do piso** | `rework.json`: `floor_cost = true` (`arbitrage` ainda false); re-pina o default em **10/90/365**; `GAME_STATE` | = **R4a ON** (mesmas flags: floor true, arb false) | pins novos = R4a-ON; **combo tudo-false em 10/90/365** = `362e6135…`/`3d0d148d…`/`711c1ff8…` |
| **R4c2 - flip da arbitragem** | **AUTORIZADO E FECHADO EM 01/12/2026** (o dono reverteu a exclusão do D17 para a perna de compra; ver `R4.md` §R4c2): `arbitrage = true` sobre o baseline do R4c1, com a venda desligada (`arb_sell=false`); 365 d reproduz o ON do R4b-1 (`4735e47f`), pins novos 10/90 d `21f15054`/`62c18310`, combo tudo-false intacto (B8) | = ON do R4b-1 (floor true, arb true, sale off por `arb_sell=false`) | pins novos = R4b-1-ON em 365 d; default 10/90 d 2×; **combo tudo-false em 10/90/365**; `-Tier pr` verde; `-Tier nightly` pós-merge |

### 4.3 Gates

**A. Estabilidade (toda sub-fase, 10/90/365):** dias = horizonte (sem
travados); **0 violações** de invariante; falências ≤ 3; comida ≤ **113/104/112**
de 179 (o pin de `main` do **próprio horizonte** — 10/90/365 d, `R3.md` §18
`:1527-1529`; o número **não** é o mesmo nos três, R2/B1r) ou baseline novo
declarado; `drift < 0,03`; `price ≤ 0` = 0; save round-trip; determinismo
(2 execuções, mesmo sha).

**B. Preço — medidos no FECHO (A2), com banda derivada de 20%/dia e passo 6%:**

Amostra: pares cidade×produto **com produtor**, `var_unit > 0`, sem teto
importado vinculante no dia, e `|Δvar_unit|/var_unit ≤ 1%/dia` na média dos 30
dias (regime estável).

**N1 — a amostra EXCLUI os pares congelados (D12), e a exclusão é declarada.**
Ficam fora os pares do ramo `congelado` da §2.1: `operated_capacity < ε` ou
`var_unit` não finito/≤0 no dia — exatamente os que alimentam
`prices.no_operated_capacity` e `prices.no_cost_floor`. No congelado o alvo é o
**preço anterior** (`target = market.price`), então nem `price/var_unit` nem
`target/(1,08·var_unit)` medem markup; incluí-los reprovaria o próprio D12 (o
teto "estoura" por construção e o piso cai para `import_price < var_unit` quando
o teto CIF é vinculante). Pares fora da amostra são **reportados à parte, por
motivo** — custo em movimento × congelado (`no_cost_floor`/`no_operated_capacity`)
× teto importado vinculante —, com contagem e distribuição, e **não** gateados.

| Gate | Métrica no fecho | Limite |
| --- | --- | --- |
| **Piso** | distribuição de `price/var_unit` | `p50 ≥ 1,00`; `p10 ≥ 0,90`; mínimo `≥ 0,75` |
| **Teto (alvo)** | `target/(1,08 × var_unit)` | `0` violações (invariante de código: em `imbalance ≤ 1` o markup é exatamente 0,08) |
| **Teto (convergência)** | `price/target` | `p50 ≤ 1,10`; `p90 ≤ 1,25` |
| **Deflação** | `price_index_fixed(t) = Σ_p w_p(30)·p_p(t)`, **cesta FIXA** (Laspeyres: `w_p(30)` = participação de `sold` do dia 30, congelada no fecho do dia 30) | `price_index_fixed(365)/price_index_fixed(30) ∈ [0,75; 1,33]` (banda provisória declarada, confirmada no R4a0; simétrica em log, 1/0,75 ≈ 1,33); sem queda monotônica > 30 dias |
| **Espiral** | correlação `Δp_out/dia × Δp_in/dia` por **cadeia** (definição no §4.4) | sinal estável, sem ciclo-limite (critério do R3 §2.9 para o câmbio) |

**N4 — por que cesta fixa no gate de deflação:** a média ponderada pela cesta
**corrente** (`Σ sold·p / Σ sold`) muda quando o **mix** de `sold` muda entre o
dia 30 e o dia 365 — um produto caro ganhando participação estoura a banda
±33% sem que **nenhum preço** se mova. O gate usa a cesta do dia 30; a cesta
**corrente** continua sendo publicada (`price_index`) como **diagnóstico**, não
como gate. As duas séries saem no mesmo export (§4.4).

Justificativa da banda: um choque de custo de até 6%/dia chega ao preço em
passos de 20% da distância, limitados a 6%/dia. Em regime de custo **estável**
(≤1%/dia), o atraso de convergência de piso e teto é ≤5,3% em regime
permanente — 10% de banda cobre um dia de passo máximo. Em deflação sustentada
de 3–6%/dia o atraso teórico chega a 1,18–1,43× do alvo; por isso esses pares
saem da amostra do gate e aparecem no relatório. Os pares **congelados** saem
por razão estrutural (não há alvo de markup a medir), não por tolerância (N1).
O gate "todo dia ≥1,0" da rev1 era impossível e foi substituído por este.

**C. Arbitragem (R4b-1+):** `arb_tons > 0` no ano; `spread` realizado
(`ref_local − delivered`) com p50 > 0; nenhum embarque de arbitragem em dia com
`spread ≤ 0` (consistência — contador `arb.spread_le0_shipments`, que tem de ser
**0**, exportado pelo R4a0, N2); `unserved` não pior que o R4a; `p90/p10` do preço
do mesmo produto entre cidades **não aumenta** vs R4a; `reference` publicado por
produto; `Σ débito == Σ crédito` (`arb.debit_sum`/`arb.credit_sum`, N2); 0
violação de BoP; churn
(`switch_rate`, `flip_flop_pairs`) ≤ **baseline do R4a0** + 5 p.p. (o baseline
passa a ser medido, não herdado do R3c).

**D. Venda (R4b-2):** nenhum par cidade×**insumo essencial** com `stock = 0`
por **≥ 3 dias consecutivos** num período em que houve venda de arbitragem
daquele par — medido pela série `stock` cidade×produto exportada pelo R4a0
(`arb.stock_zero_runs`, N2). "Insumo essencial" = produto usado como insumo por
receita **em uso** na cidade (`recipes.json`). Comida já está fora da passada; a
regra anti-estocagem do destino (N3, §2.2.3) impede que a perna de venda vire
enchimento especulativo de estoque.

### 4.4 Instrumentação do R4a0 (A1)

Sem isso os gates de preço não são mensuráveis. A publicação é **só leitura** e
não muda trajetória (mesma convenção de `get_world_price_metrics`,
`economy_sim.cpp:2386-2394`, sha-neutra no R3c).

**Núcleo (C++):** método bound `get_price_diagnostics(bool include_matrix)`
devolvendo, por dia:

```
enabled, day, floor_cost, arbitrage
price_index            // Σ sold·p / Σ sold (cesta CORRENTE; diagnóstico — N4)
price_index_fixed      // Laspeyres, pesos de `sold` do dia 30 (GATE de deflação — N4)
floor:   {n, min, p10, p50, p90, below_1, below_090} // price/var_unit, N1
ceiling: {n, p50_ratio, p90_ratio, above_110, target_violations} // price/target, N1
sample:  {n_in, n_out_frozen, n_out_moving_cost, n_out_cif_bound} // exclusões por motivo (N1)
no_cost_floor: {produto: contador do dia}
no_operated_capacity: {produto: contador do dia}
var_unit_p50/p90, price_over_base, price_over_var (por produto)
operated_ratio: {produto: Σoperating/Σcapacity}
payroll_ratio: {p50, p90}   // paid_wages/(jobs·wage·operating) — N5
freight_share: {por_produto, total}  // Σ frete ÷ Σ(goods_value+frete) — D13
chain_input: {produto: índice de custo de insumo do dia}  // espiral — N2
multi_building_pairs
arb: {tons, value, spread_mean, spread_p50, reference, tons_by_product,
      days_active, cif_over_ma30,
      spread_le0_shipments, debit_sum, credit_sum}   // N2
```

**N2 — os campos que faltavam para os gates do §4.3:**

- **Espiral (§4.3-B):** o índice de insumo do dia
  `chain_input[p] = Σ_slot (input_qty/yield)·p_insumo(abertura) / Σ_slot (input_qty/yield)`
  usa o **mesmo** `a_ij` do piso (§2.1), com `p_insumo` da abertura
  (`open_prices()`), e é publicado junto do preço de fecho de cada
  produto×cidade (série `price_series`). **Cadeia** = par (produto de saída,
  produto de insumo) com receita **em uso** (`recipes.json`); a correlação é
  calculada **no harness** sobre `Δln p_out` × `Δln p_in` diários, em janelas
  móveis de 30 d ao longo do ano, e publicada por cadeia (`chain_corr`,
  `chain_corr_p50`, lista das cadeias com `|corr| ≥ 0,9` por ≥ 10 dias).
- **Gate D (§4.3-D):** série diária de `stock` **cidade×produto** para os
  insumos essenciais (receita em uso), agregada no fecho em `stock_zero_runs`
  (pares com ≥ 3 dias consecutivos em `stock = 0` no período de arbitragem
  daquele par).
- **Consistência do spread (§4.3-C):** contador `spread_le0_shipments` — número
  de embarques de arbitragem liquidados em dia/par com `spread ≤ 0`; tem de ser
  **0**.
- **Conservação da passada (§3):** `debit_sum`/`credit_sum` somados **por dia**
  dentro da passada (só liquidações de arbitragem), com a igualdade gateada no
  harness; o gate global `ΔM == emission + bank_money` continua no núcleo
  (`sim_core.cpp:1551/1642`).

Com `include_matrix = true` (só no fecho), acrescenta
`city_matrix`: uma linha por cidade×produto com
`{city, product, price, var_unit, target, markup, imbalance, operated_ratio,
import_price, imported, ratio_open}`.

**Harness (`tools/c1_world_ai_365.gd`):**

- novo argumento `--r4-diag` (default off; env `OGS_C1_R4_DIAG`), como o
  `--r3-diag` (`:381,471`);
- a cada dia, após `tick_day`, chama `get_price_diagnostics(false)` e acumula
  em `r4_diag.series`: `{day, price_index, price_index_fixed, floor_p10,
  floor_p50, ceil_p50, arb_tons, arb_value, spread_mean,
  spread_le0_shipments, arb_debit_sum, arb_credit_sum, freight_share_total,
  payroll_ratio_p50, no_cost_floor_total, no_operated_total}` e, para os gates
  que precisam de trajetória, `price_series` (produto×cidade×dia) e
  `chain_input` (produto×dia) e `stock` (cidade×produto×dia, insumos essenciais);
- no fecho, chama `get_price_diagnostics(true)` e grava:
  - `r4_diag.close.floor` / `r4_diag.close.ceiling` / por produto, e
    `r4_diag.close.sample` (as exclusões do N1 por motivo);
  - `r4_diag.close.chain_corr` (por cadeia), `chain_corr_p50` e a lista das
    cadeias com `|corr| ≥ 0,9` por ≥ 10 d (gate de espiral);
  - `r4_diag.close.stock_zero_runs` (gate D);
  - a matriz em arquivo próprio ao lado do resumo
    (`<out>_r4_matrix.json`, no `OPENGS_TMP`), com hash e caminho no JSON;
- `--r4-diag` desligado ⇒ JSON **exatamente** o de hoje; ligado ⇒ só cresce
  (leitura), então os pins de estabilidade continuam válidos.

O `price_index` diário (corrente) e o `price_index_fixed` (cesta do dia 30)
formam a série que faltava — hoje só existe a do algodão (`_cotton_accumulate`,
`:4078`); a matriz cidade×produto é a que falta para piso e dispersão (o snapshot
`:4012-4060` é por **prédio**, não por produto×cidade). Os dois índices saem
juntos: o gate de deflação lê o **fixo**, o corrente fica como diagnóstico (N4).

### 4.5 Custo das rodadas

365 d ≈ 710–712 s (debug), 90 d ≈ 196 s, 10 d ≈ 56 s → **≈16 min por combo**
nos três horizontes (`R3.md:1529`). Como o OFF de cada sub-fase é o ON da
anterior já medido no mesmo horizonte, cada sub-fase custa ~16 min; os dois
fechamentos (R4c1/R4c2) rodam **default + tudo-false** = ~32 min cada. Total
≈ **3 h de CPU** (debug), mais repetições.

---

## 5. Riscos e mitigações

| # | Risco | Por que dói | Mitigação |
| --- | --- | --- | --- |
| 1 | **Deflação em espiral** | preço no custo + insumo no preço: cadeia inteira em superabundância desce junto; nominal cai contra dívida e salário | folha/opex positivos no piso dão ponto fixo positivo (§2.1); insumo no **preço de abertura** elimina a realimentação intra-dia; gate de nível e de espiral (§4.3-B); passo de 6%/dia limita a velocidade |
| 2 | **Bens com custo variável ~0 (A4)** | `byproduct` (`sawdust` 5,68, `charcoal` 6) e prédio sem folha/opex/insumo: piso 0 → preço ~0 ou congelado | ramo congelado **sem markup** (§2.1) + `no_cost_floor`; teto de concorrência importada continua; co-produto sem produtor já hoje não tem regra de preço (`has_producer == false`, `prices.cpp:75`) — declarado, não consertado no R4 |
| 3 | **Capacidade operada ~0 (C1/D12)** | entressafra (`labor.cpp:56-58`) e `mothballed` (`:40-42`) devolvem 0,0 → `var_unit → +∞` | ramo congelado por `operated_capacity < ε` + `no_operated_capacity`; preço anterior sem markup; o teto de concorrência importada derruba até a referência de origem, sem deriva de +8%/dia |
| 4 | **Margem das firmas × bancos (R2/C3)** | o piso vira **margem de contribuição**; 8% pode não pagar capital, juro e depreciação → mais `arrears`, mais perda no banco | gate `falências ≤ 3`; publicar `price/var_unit` e `arrears`; **R4a2 condicional** (D4) só se os números pedirem |
| 5 | **Corte de produção deixa de cortar (M3)** | `production.cpp:309-322` compara preço a custo unitário; helper errado mataria a margem | helper decomposto: folha/opex operados + insumo da receita do prédio; **receita de co-produto preservada** (`:289-310`); gate de estoque/surplus |
| 6 | **Comida (D5/C2)** | o pin é **113/104/112 de 179** em 10/90/365 d, abaixo do portão; arbitragem antes da comida roubava o teto | comida **fora** do algoritmo e da flag; passada **depois** de `trade_food`/`trade_goods`; gate de comida em toda sub-fase, **pelo número do próprio horizonte** (R2/B1r) |
| 7 | **Importador pequeno** | cai o preço local mas o caixa é curto | arbitragem exige `trade_firm_room`, sem governo; nunca é essencial; `unserved` medido |
| 8 | **MA30 sem dado / auto-referência (D6)** | indexar decisão em índice de transações executadas fecha laço | MA30 só como guarda e benchmark; gatilho no par local; guarda lê o fecho anterior; `no_data` sem guarda com `reference` publicado |
| 9 | **Determinismo** | terceira passada sobre 849 cidades | `std::map`, chaves inteiras, `stable_sort` com desempate completo; a passada consome só a sobra do teto |
| 10 | **Save/migração** | bloco novo de flags e publicação | OFF não grava nada; `PricesRework` não entra no save (flags vêm do `rework.json`); round-trip testado |
| 11 | **Arbitragem vira escoadouro de frota (M8)** | mais embarques no mesmo teto podem roubar capacidade da comida | passada por último em `phase_trade`; teto compartilhado; `fleet_capacity_scale` do R3c; gates de comida e `unserved` |
| 12 | **Elasticidade ancorada no base (D7)** | com preço abaixo do base, `price_demand_scale` devolve 1,0 e o freio de demanda some → risco de deflação em bem final | declarado e medido (`price_over_base`, `price_index_fixed`); recalibrar é **pós-R4**, fora do escopo |
| 13 | **Frete fora do teto de preço (A5)** | gatilho no entregue, teto na referência sem frete: importador paga frete sem repasse | **D13 decidida**: teto continua sem frete (frete é serviço do setor de transporte); `freight_share` publicado (§2.3, §4.4); puxar o entregue para o teto fica **descartado** |
| 14 | **Spread espúrio intra-dia (M9)** | abertura × corrente de 1 dia | os **dois** lados do spread vêm de `open_prices()`; escada construída da abertura |
| 15 | **Gate de preço impossível (A2)** | "todo dia ≥1,0" reprovava o próprio desenho | gates no fecho, banda declarada, amostra de custo estável (§4.3-B) |

---

## 6. Dados

O R4 **não exige dado novo de mundo**: tudo o que entra na fórmula
(`base_price`, `jobs_per_ton`, `wage`, `opex_per_ton`, `input_qty`, `yield`,
`capacity`, `operating`) já está em `goods.json`, `recipes.json`, na tabela
`kPrimaries` (`ai_templates.cpp:42-73`) e no estado do mundo. As fontes citáveis
(Comtrade/Pink Sheet/UNCTAD) continuam sendo as do R3 §6 para o MA30 e a
calibração inicial — e **unidade de valor**: `var_unit` e preço estão em
XGS/tonelada, como o `base_price` (que já tem `base_price_source`/`price_source`
no `goods.json`).

Nada de número inventado: se `recipes.json` não declarar a engenharia, o
`default` do loader (`edge/definitions_loader.cpp:302-307`: 7,5 emprego/t, 2,5
opex/t) é a régua **declarada**, não dado observado. Para a **extração
primária** (D3), a régua declarada é `kPrimaries`
(`ai_templates.cpp:42-73`, exposta por `primary_template_table()`); sem
declaração, usa-se o observado do dia. Se o resultado for ≤ 0 ou a capacidade
operada for ~0, o produto entra em `prices.no_cost_floor` /
`prices.no_operated_capacity` — ausência declarada, não piso inventado.

---

## 7. Esforço (engenheiro-dia, sem QA)

| Sub-fase | C++ | Testes/medição | Total |
| --- | --- | --- | --- |
| R4a0 (helpers + `operating_of` extraído + diagnóstico, sha-neutro) | 1,5 | 0,5 | **2,0** |
| R4a0 (exportação no harness `--r4-diag` + matriz de fecho) | 0,5 | 0,5 | **1,0** |
| R4a (piso no custo) | 1,5 | 1,0 | **2,5** |
| R4a2 (encargo de capital, condicional D4) | 0,5 | 0,5 | **1,0** |
| R4b-0 (helpers compartilhados, sha-neutro) | 1,5 | 0,5 | **2,0** |
| R4b-1 (comprar barato) | 1,5 | 1,0 | **2,5** |
| R4b-2 (vender caro) | 1,0 | 0,5 | **1,5** |
| R4c1 (flip do piso, re-pin, docs) | 0,25 | 1,0 | **1,25** |
| R4c2 (flip da arbitragem, re-pin, docs) | 0,25 | 1,0 | **1,25** |
| Re-trabalho de `tools/price_formation_test.gd` (casos (b), (f), (h)) | — | 0,5 | **0,5** |
| **Total (sem R4a2)** | | | **≈ 14,5** |
| **Total (com R4a2)** | | | **≈ 15,5** |

A rev1 declarava 10,5 e o QA apontou ~2–3 dias de subestimação (extração do
`operating_of`, exportação do harness, teste de formação). Esta tabela
incorpora os três e os dois fechamentos separados. As séries que a rev2.1
acrescenta ao R4a0 (N2: preço produto×cidade, `stock` de insumo, `chain_input` e
a correlação por cadeia) **cabem no 1,0 já orçado**: elas são acumuladas no
mesmo laço diário do `--r4-diag` e a correlação é calculada uma vez no fecho, sem
passada nova.

---

## 8. Perguntas abertas

**Nenhuma pergunta aberta** — as 12 da rev1/rev2 foram respondidas (§0.1 D1-D15).

| Pergunta que estava aberta | Decisão que fechou |
| --- | --- |
| **1.** Frete no teto de preço (resíduo de A5/D11) | **D13** — teto continua **sem frete** (frete é serviço do setor de transporte); `freight_share` publicado. Alternativa descartada. |
| **2.** `arb_min_spread` = 5% é o default, nas duas pernas? | **D14** — sim: 5% nas **duas** pernas, default **declarado e paramétrico**. |
| **3.** Critério numérico de abertura do R4a2 (D4) | **D15** — **sem limiar pré-comprometido**: decide-se com `price/var_unit` p50, `arrears` e falências do R4a em mãos. |

As nove perguntas da rev1 estão respondidas em §0.1 (D1-D12) e os achados do QA
da rev2 estão em §0.3 (N1-N4, R2-R5, N5-N7). Nenhum ponto fica à espera de
decisão para começar o R4a0.

---

## 9. Referências

`docs/economy/price_formation.md` (D-091/D-092: `cost_floor`, markup, CIF,
passo diário) · `docs/economy/rework/R3_plano.md` §2.1-§2.4, §2.9 (camadas,
matching, preço mundial, estabilidade), §3.2 (contrato) e §4 (baselines
encadeados) · `docs/economy/rework/R3.md` §12-§18 (medições e pins
`de5fd18e` / `81c3a4f6` / `2bb83ef5`; tudo-false `362e6135` / `3d0d148d` /
`711c1ff8`) · `docs/economy/rework/R2_plano.md` (bancos, crédito, margem) ·
`gdextension/src/sim/prices.cpp` · `gdextension/src/sim/production.cpp` ·
`gdextension/src/sim/trade.cpp` (`trade_food`, `trade_goods`,
`trade_national`, `trade_world`, `phase_trade`) · `gdextension/src/sim/labor.cpp`
(`operating_of`) · `gdextension/src/sim/world_state.h` (`WorldPrice`, `Market`,
`inventory_cover_days`, `ExternalRework`) · `gdextension/src/sim/sim_constants.h`
(markup, passo, teto de embarques) · `gdextension/src/sim/ai/ai_templates.h/.cpp`
(`kPrimaries`, régua declarada) · `gdextension/src/edge/definitions_loader.cpp`
(defaults de engenharia) · `tools/price_formation_test.gd` (casos (b), (f), (h)
precisam ser revistos com o piso no custo) · `tools/c1_world_ai_365.gd` (harness
dos gates; `--r4-diag` novo) · `tools/trajectory_digest.gd` (digest canônico,
não inclui os campos novos).
