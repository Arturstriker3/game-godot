# R6a — diagnóstico da repartição da cesta (leva 1)

- **Worktree:** `G:/projetos/opengs-wt-r6` (branch `rework/r6-trabalho`, base `e330521a`)
- **Data:** 03/12/2026
- **Escopo:** diagnóstico e desenho fino. **Nenhuma linha de código de jogo foi alterada.**
- **Proveniência dos números:** artefatos do QA R5g em `G:/opengs_tmp/r5/`
  (`r5g_fixqa_on10.json`, `r5g_fixqa_off10.json`, `leva2_fixalloc10.json`),
  produzidos sob o lock do worktree `opengs-wt-r5`. Este worktree é novo e não
  tem DLL compilada, então as rodadas **não foram re-executadas** aqui; os
  artefatos foram reusados conforme autorizado. As massas e os gates abaixo são
  os medidos nesses arquivos.

## 1. Código exato

`gdextension/src/sim/consumption.cpp:397-453`, dentro de `phase_income`
(consumo alimentar da cidade):

```cpp
double total_avail = 0.0;
std::vector<double> avail_ge(ws_.food_products.size(), 0.0);
for (slot...) {
    avail_ge[slot] = city.markets[product].stock * food_calories(product);
    total_avail += avail_ge[slot];
}
double remaining_need_total = 0.0;
for (s...) remaining_need_total += need_s[s];

for (slot...; remaining_need_total > 1e-12; ++slot) {
    const double want_ge = total_avail > 0.0
        ? remaining_need_total * (avail_ge[slot] / total_avail)
        : (slot == 0 ? remaining_need_total : 0.0);
    ...
    desired_tons = want_ge / factor;          // limitado por food_budget
    buy_tons     = desired_tons * demand_scale;
    quantity     = min(buy_tons, market.stock);
    ...
    remaining_need_total -= quantity * factor;
}
```

`ws_.food_products` tem 5 produtos
(`kFoodProductIds = {0, 2, 3, 16, 17}` em `sim_types.h:183`: trigo, arroz,
milho, batata, soja). O loop usa `total_avail` calculado **uma vez** (estoque
inicial) e uma necessidade **decrescente**.

### Mecanismo do defeito

Sejam `A_i = stock_i × f_i` e `s_i = A_i / A`, com `A = Σ A_i`. No passo `i`:

```
R_0 = N
want_i = R_i × s_i
R_{i+1} = R_i − want_i = R_i (1 − s_i)
```

Logo, ao fim de `k` passos (estoque e orçamento não prenderem):

```
consumido = N × (1 − Π_{i=1..k} (1 − s_i))  ≤  N × (1 − 0) = N
```

Como `Σ s_i = 1`, o consumo só chega a `N` no caso degenerado de um único
produto com `s = 1`. Para `k ≥ 2`, `1 − Π(1 − s_i) < 1`: o consumo encolhe
multiplicativamente. Não é falta de comida nem de dinheiro — é repartição.

Casos fechados:

| shares `s_i` | fração atual `1 − Π(1−s_i)` | fração correta `Σ s_i` |
| --- | --- | --- |
| um produto `1,0` | 1,0000 | 1,0000 |
| dois produtos `0,5 / 0,5` | 0,7500 | 1,0000 |
| cinco produtos `0,2` cada | 0,6723 | 1,0000 |
| SGP dia 2 ON `0,102 / 0,898` | 0,9084 | 1,0000 |
| SGP dia 2 OFF `0,043 / 0,957` | 0,9589 | 1,0000 |
| SGP dia 9 ON `0,692 / 0,308` | 0,7869 | 1,0000 |

As shares do SGP são as registradas no diagnóstico do QA/R5
(`docs/economy/rework/R5.md` §3.1.1); os demais valores são a fórmula acima.

### Números do run 10 d (A/B do QA R5g + protótipo)

| braço | gate comida (10 d) | mediana | drift | SGP `food_avg30` | USA | DEU | `trajectory_sha256` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| ON (`r5g_fixqa_on10`) | **130/179** | 0,9027 | −0,003821 | 0,7859 | 0,7297 | 0,7851 | `05516aa6…` |
| OFF (`r5g_fixqa_off10`) | **113/179** | 0,9283 | −0,003771 | 0,8649 | 0,7323 | 0,7878 | `b2ffb101…` |
| protótipo FIXALLOC (`leva2_fixalloc10`) | **13/179** | 1,0000 | −0,003507 | 0,9000 | 1,0000 | 1,0000 | `8e0afc70…` |

- O protótipo trocou apenas o denominador por `remaining_avail_total` (correção
  local de teste, não adotada). Ele confirma a causa: com a repartição
  corrigida, 117 nações saem do portão e o SGP/USA/DEU passam a 1,0.
- O resíduo de exatamente **0,9** nas 13 nações restantes é o **dia 1 sem
  compra** (9 dias consumidos ÷ janela de 10), não deficit de repartição. A
  caracterização do novo baseline deve separar esse artefato de janela.
- `drift` e `money_start/end` são conservados nos três braços
  (`money_start = 6.554.910.216,587`); o defeito muda quantidade consumida por
  produto, não cria nem destrói dinheiro.

### Medição direta de consumo (R5.md §3.1.1, dia 10, SGP)

| grandeza | educação ON | educação OFF |
| --- | --- | --- |
| necessidade (`need`) | 1.833,35 | 1.833,35 |
| comida consumida | 1.458,03 | 1.392,05 |
| fração consumida | **0,7953** | **0,7593** |

A necessidade e o caixa são os mesmos; o que muda é o mix de importação do
city-state — e o defeito transforma mix em perda de consumo.

## 2. Proposta de alocação proporcional

Entradas: `N` (necessidade t-eq), `S_i` (estoque t), `f_i` (calorias por t),
`p_i` (preço por t), `B` (orçamento), `scale_i = price_demand_scale(p_i,
base_i, kPriceElasticityBasic)`.

### Passo 1 — conjunto ativo e alvo físico

```
Active = { i : S_i > 0, f_i > 0, p_i > 0 }
A_i    = S_i × f_i
A      = Σ_{Active} A_i
se A ≤ 0: não compra nada (retorna 0)
x_i    = N × A_i / A          // t-eq; Σ x_i = N
t_i    = x_i / f_i            // t
```

`Σ t_i f_i = N` por construção. Nenhum bem é criado: `t_i` só será comprado
até `S_i`.

### Passo 2 — substituição por estoque (water-filling determinístico)

Se `t_i > S_i`, compra `S_i` e a caloria que sobra (`(t_i − S_i) f_i`) é
redistribuída entre os demais ativos na proporção de `A_j`:

```
R = N
Active = todos os válidos
enquanto R > ε e Active não vazio:
    A = Σ_{j∈Active} A_j
    para i ∈ Active (ordem de slot):
        x_i = min(R × A_i / A, A_i)   // cap no estoque
        R  -= x_i
    remover de Active os i com x_i == A_i (estoque esgotado)
```

Equivale à alocação proporcional estática quando nada prende; com estoque
limitado, a sobra é redistribuída e não desaparece. O número de iterações é
≤ número de produtos.

### Passo 3 — elasticidade e orçamento

```
x_i^buy = x_i × scale_i                    // resposta de demanda declarada
t_i^buy = x_i^buy / f_i
se Σ t_i^buy × p_i > B:
    ordenar Active por (p_i / f_i) crescente, desempate por slot
    comprar em ordem, cada i limitado por t_i^buy e por B_restante
    o que não couber fica NÃO consumido (não se inventa consumo)
```

A substituição por preço é declarada (menor custo por caloria primeiro), não
implícita. O `market.effective` deve receber a quantidade **financiada** por
produto (pós-orçamento), enquanto `market.desired`/`latent` continuam com o
desejo físico (D-091/D-092).

### Fechamento

```
consumido = Σ quantidade_i × f_i            // ≤ N × max(scale) e ≤ N
remaining = max(0, N − consumido)
satisfaction = N > 0 ? clamp(consumido / N, 0, 1) : 1
```

### Casos de borda

| caso | tratamento |
| --- | --- |
| `A_i = 0` (share zero) | produto fora do conjunto ativo; nunca divide por zero |
| `A = 0` (cidade sem estoque) | retorna 0; necessidade fica não atendida; nada é criado |
| produto único | `x = min(N × scale, A)`; fração = min(1, disponibilidade/N) |
| estoque zero em um produto | sai do ativo; os demais recebem a share renormalizada |
| orçamento zero | nenhuma compra; `effective`/`desired` publicados sem pressão de preço |
| preço/fator inválido (≤ 0) | produto pulado, como hoje |
| produto duplicado na lista | tratar uma vez (conjunto) ou preservar ordem declarada — decisão a declarar na implementação |
| `N = 0` | retorna 0 sem efeitos |
| NaN/inf | guarda de invariantes existente; soma em ordem fixa de slot |

### Diferença mínima vs. protótipo

O protótipo de QA só renormalizou o denominador (`A_active`) e manteve a
ordem/elasticidade atuais. A proposta acima mantém o mesmo resultado no caso
sem orçamento e adiciona a regra explícita de estoque/orçamento; a implementação
pode começar pela forma mínima (`A_active`) atrás da flag e evoluir para a
forma completa, com o mesmo gate.

## 3. Prova de conservação

Seja `q_i` a quantidade efetivamente comprada (t) do produto `i`.

1. **Massa (estoque):** `q_i = min(t_i^buy, S_i, B_restante / p_i)` e
   `q_i ≥ 0`. O código faz `market.stock -= q_i` e registra exatamente `q_i` em
   `consumed_total/consumed_today`; logo
   `estoque_antes − estoque_depois = Σ q_i` (por produto) e nenhum estoque
   negativo é possível. O autoconsumo em espécie (linhas 500-529) já usa
   `take = min(left, available)` por produto e não sofre do mesmo defeito; ele
   é contabilizado à parte e também não cria bem.
2. **Calorias:** `consumido = Σ q_i f_i`. Como `q_i ≤ x_i^buy / f_i` e
   `Σ x_i^buy = N × Σ scale_i × share_i`, tem-se `consumido ≤ N` quando
   `scale_i ≤ 1`; `remaining = N − consumido ≥ 0` e
   `satisfaction ∈ [0, 1]`. Com estoque e orçamento suficientes e
   `scale_i = 1`, `q_i = t_i` e `consumido = N` exatamente (a soma das shares
   renormalizadas é 1).
3. **Dinheiro:** cada compra paga `q_i p_i`; o total `food_spend = Σ q_i p_i`
   sai de `food_budget`/`cash` e entra em `city.firm_receive` e
   `revenue_by_product`; não há criação nem destruição. O top-up local não
   gasto volta ao governo pelo caminho existente (linhas 569-593) e o top-up de
   importação fica com as famílias até a fase 6 — ambos preservados.
4. **Determinismo:** somas em ordem fixa de slot, sem redução paralela dentro
   da cidade; `std::sort` com desempate por slot (se usado) é estável e
   determinístico. O resultado não depende de hash de contêiner.

## 4. O que muda no ON e o que precisa ser re-baselinado

- Com estoque abundante, o consumo diário de comida sobe (SGP 0,9084 → 1,0 no
  dia 2; 0,7869 → 1,0 no dia 9). O portão de 10 d cai de 130 para 13/179 no
  protótipo; o baseline ON novo precisa ser medido em 10/90/365 d.
- A caloria comprada muda o mix por produto, o `market.effective`, o preço e a
  produção de alimentos; portanto os alvos de 365 d (comida ~111, falências
  ~9±2, SGP com educação alta) só podem ser calibrados **depois** da medição
  do novo baseline, com causa registrada por constante.
- O dia 1 sem compra (0,9 na janela de 10) não é deficit: a caracterização deve
  publicar a série diária e a média separadamente.
- OFF permanece byte-idêntico: o caminho antigo fica atrás da flag
  `rework.basket_split=false` e nenhum estado novo é gravado.

## 5. Riscos e pendências

- O ON re-baselina todos os pins de mecânica do R5; hashes antigos continuam
  válidos só como OFF.
- A regra de orçamento (ordem por custo/caloria) muda a substituição e o sinal
  de escassez; precisa de teste próprio (`test_mass_balance`, `test_prices_cost`
  e um teste novo de repartição).
- O protótipo é evidência, não implementação: o código dele não está neste
  worktree e não deve ser copiado sem revisão.
- Sem DLL neste worktree, a leva 1 não executou simulação; a próxima leva
  (implementação) precisa compilar e rodar sob o lock
  `G:/opengs_tmp/opengs_godot_test.lock`.

## 6. Volta para revisão

Este desenho volta ao orquestrador antes de qualquer implementação. Decisões
que precisam de aceite explícito:

1. alocação estática + redistribuição de estoque (passo 2) vs. forma mínima do
   protótipo;
2. ordem de orçamento por custo/caloria (substituição declarada) vs. escala
   proporcional simples;
3. publicação de `market.effective` como quantidade financiada (muda preço);
4. constante/limiar de elasticidade por produto vs. escala agregada da cesta.

## 7. Implementação (Leva 2, 03/12/2026)

Implementado no worktree `G:/projetos/opengs-wt-r6` (branch `rework/r6-trabalho`,
base `6c2d21c5`), em GDScript/C++ conforme o desenho acima. As decisões 1–4 do
orquestrador foram **aceitas** e são as que estão no código:

1. **Passo 2 completo**: water-filling determinístico (proporção por
   disponibilidade `A_i = S_i f_i`, cap no estoque, sobra redistribuída entre os
   não saturados; cada passada usa o `R` do início, nunca o decrementa dentro do
   laço — isso reproduziria o defeito). Resultado algébrico:
   `Σ x_i = min(N, A)`; produto com `S_i = 0` sai do ativo e os demais recebem a
   share renormalizada.
2. **Orçamento por custo/caloria crescente** (`p_i / f_i`), com desempate por
   slot (ordem estável). A substituição por preço é DECLARADA: o que não couber
   fica não consumido.
3. **`market.effective` = quantidade financiada** (pós-orçamento);
   **`desired`/`latent` = desejo físico** (D-091/D-092). O desejo físico é o
   alvo do passo 1; `latent = max(0, desejo − financiado)`.
4. **Elasticidade POR PRODUTO** (`scale_i = price_demand_scale(p_i, base_i,
   kPriceElasticityBasic)`), como hoje. **LIMITAÇÃO DECLARADA:** o corte por
   elasticidade de preço NÃO é redistribuído entre produtos nesta leva; a
   substituição por preço acontece só pela ordem de orçamento. Refinamento para
   o R6b.

Flag: `rework.basket_split` em `data/definitions/economy/rework.json`, default
**false**, lida em `definitions_loader.cpp` (`set_rework_params`) e publicada em
`get_rework_params`; harness `--basket-split=0/1` /
`OGS_C1_BASKET_SPLIT` (`c1_world_ai_365.gd` e
`economy_save_load_roundtrip_test.gd`). **OFF** mantém o laço antigo de
`consumption.cpp:397-453` intacto atrás do `if`; **nenhum estado novo vai ao
save** — a flag é configuração de fluxo diário, não chave serializada.

**Produto duplicado:** a lista da cesta é tratada como CONJUNTO; o primeiro slot
vence, o duplicado não recebe desejo nem compra (declarado no código e no teste).

Bordas cobertas (teste `gdextension/tests/test_basket_split.cpp`): `A = 0`,
produto único, orçamento zero, `N = 0`, preço/fator inválido, estoque zero e
duplicado. `A = 0` não compra e mantém o desejo físico no primeiro produto válido
(mesmo fallback do caminho legado, para a IA ver a falta).

### Provas

OFF (comando idêntico ao pin do R5g):

| prova | valor |
| --- | --- |
| OFF 10 d | `trajectory_sha256 = b2ffb101243ae2da0547365ec85c9eb7b18bcae9173cbb6da5e7fa99e4665bdc` (igual ao pin b2ffb101), portão 113/179, mediana 0,9283, drift −0,003771 |
| round-trip OFF 31 = 30+1 | save `215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911`, status `634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c` (os dois hashes do pin R5g), 0 diffs |

Suíte C++: **314/314 casos, 5903 asserções**, incluindo os 12 casos novos
(`r6a_leva2_unit_tests.log`).

ON (`rework.basket_split=1`, default do jogo para os demais blocos):

| gate | portão (<0,975) | mediana | drift | SGP | USA | DEU | `trajectory_sha256` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| ON 10 d | **13/179** | 1,0000 | −0,003502 | 0,9000 | 1,0000 | 1,0000 | `d5365133642d7bc4bb944a06312ee4e92cc9447df4ded0a1b427615e2141abe2` |
| ON 90 d | **27/179** | 1,0000 | +0,000793 | 1,0000 | 1,0000 | 1,0000 | `f6feb1ef81dc6065a25a6d5ed09c7a6fa8e355718d2919829f4cfabb2d394c31` |

Round-trip ON 31 = 30+1 bit-exato: save
`d7d786964d4199288e7948ce3f445a76e424b6d48247e6584cb1967de483d299`, status
`d1b23430166e92f478653d23d4015326140d25e0ad698d4e72311b595d58d7fa` (direto e
split iguais, 0 diffs).

**Artefato do dia 1 sem compra (separado da média):** no ON 10 d o dia 1 tem
média diária 0,9303; a média dos dias 2–10 é **0,99996** e a mediana é 1,0000.
Os 12 países exatamente em ~0,900 (GNQ, SAH, TWN, ISL, SOL, XKX, NZL, SGP, KNA,
BRB, BHR, DJI) são 9 dias consumidos ÷ janela de 10 — não deficit de repartição;
ATG (0,9533) é o 13º. No ON 90 d a média diária geral é 0,97568 e a dos dias
2–90 é 0,97619 (mediana 1,0): o dia 1 já não explica o resíduo; SGP/USA/DEU
fecham em 1,0 e os 27 abaixo do portão são estruturais.

**365 d ON (desanexado, `run_locked.ps1`):** `trajectory_sha256 =
6b0c8db075a0f72ef138e54c1e3eaf38a38d650ba2648feb0b86528b54528df7`,
portão **55/179**, mediana 1,0000, média do portão 0,8854, drift +0,000383,
**13 falências** (minas AUS/GIN/BRA/COD, dias 111–346), SGP/USA/DEU = 1,0000,
parede 743 s. Série diária: média 0,92248 e mediana 1,0000; excluindo o dia 1,
0,92246 (o artefato de janela já não explica o resíduo). JSON em
`G:/opengs_tmp/r6/r6a_on365.json`; log em `G:/opengs_tmp/r6/r6a_on365.log`
(codepage do console corrompe acentos, os números/hashes estão no JSON).
**Nada foi calibrado:** comida e falências ficam para a Leva 3 com este baseline
medido.

## 8. Calibração e gate re-derivado (Leva 3, 03/12/2026)

Baseline: ON com `rework.basket_split=1`, worktree `G:/projetos/opengs-wt-r6`
(HEAD da Leva 2 `e8fd332f`). Diagnóstico completo e a banda proposta **antes**
de aplicar: `G:/opengs_tmp/r6/r6a_gate_diag.md`. Nenhuma constante de mundo,
preço, custo ou produção foi alterada nesta leva.

### 8.1 Primeiro: o número do portão é contagem de FALHAS

O harness imprime `portão=N/179` a partir de `food_gate.below_gate`
(`tools/c1_world_ai_365.gd`, `_food_gate`): são as nações com
`food_avg30 < 0,975`, ou seja, **falhas**. A taxa de aprovação é `179-N`.
Os números do baseline da Leva 2 (13/27/55) são falhas; a aprovação
**subiu** contra o mundo com o defeito de repartição:

| horizonte | falhas no mundo velho | falhas no mundo corrigido | aprovação velha → nova |
| --- | --- | --- | --- |
| 10 d | 130/179 | **13/179** | 49 → 166 |
| 90 d | 110/179 | **27/179** | 69 → 152 |
| 365 d | 118/179 | **55/179** | 61 → 124 |

No mundo velho **40 das 54 nações HIC falhavam**; no corrigido, 9. As falhas
do mundo novo se concentram em LIC/LMC (30 de 55 em 365 d) — o oposto da
assinatura universal do defeito de repartição.

### 8.2 Distribuição e separação dos casos

`food_avg30` no 365 d é bimodal: **119 nações exatamente em 1,0** (comem a
necessidade) e 60 com déficit. Histograma (faixas de 0,05):
`0,05-0,10: 3; 0,10-0,15: 1; 0,15-0,20: 2; 0,20-0,25: 1; 0,25-0,30: 1;
0,30-0,35: 2; 0,35-0,40: 2; 0,40-0,45: 1; 0,45-0,50: 5; 0,55-0,60: 4;
0,60-0,65: 4; 0,65-0,70: 3; 0,70-0,75: 6; 0,75-0,80: 3; 0,80-0,85: 3;
0,85-0,90: 4; 0,90-0,95: 5; 0,95-1,00: 10; 1,000: 119`.

- **(a) Artefato de janela no dia 1 — 13 casos, só no 10 d.** O dia 1 não
  tem compra de mercado em nenhum run (14 nações fecham o dia 1 em razão 0:
  SOL, SGP, ISL, SAH, TWN, GNQ, NZL, XKX, KNA, BRB, BHR, DJI, ATG, LCA).
  No 10 d um zero vale 10% da média: 12 nações fecham em 0,9000 (9 dias em
  1,0) e ATG em 0,9533 (dia 1 em 0,533 + 9 dias em 1,0). Nos dias 2-10 a
  série diária tem **0 nações abaixo de 0,975**. Elas comem 1,0; falhavam
  pela inicialização, não por fome.
- **(b) Déficit REAL — 27 no 90 d e 55 no 365 d.** São **retratos distintos**:
  16 nações falham nos dois; 11 do 90 d recuperaram até o 365 d (ESP, GBR,
  GNQ, GRD, KOR, LCA, MNG, NER, SDN, SSD, TCD) e 39 entram depois (deterioração
  ao longo do ano, ex.: JPN, ARE, SAU, IDN, MYS, MEX, COL, ECU, NGA). O portão
  mede a janela de 30 d no horizonte, não o acumulado do ano; por isso as duas
  listas são diferentes. No fecho do 365 d, 44 das 55 fecham o dia com
  satisfação <1,0 e 11 já recuperaram para 1,0 mas passaram fome dentro da
  janela de 30 d.
  Bloqueio dominante: **infra 25** (energia/racionamento ou cidades
  isoladas), **renda 9** (PIB per capita <0,003), **preço 1** (JPN 1,12;
  JOR 1,06 é renda), **importação/distribuição sem bloqueio único 20**
  (ARE, SAU, IDN, MYS, MEX, COL, ECU, VEN, YEM, HND, CUB, PAN, ISR, RWA,
  SYR, GHA, SUR, KNA, BHR, OMN). **Todas as 55 importam comida no fecho**
  (soma dos 5 produtos alimentares); a falha não é ausência de comércio, é
  energia, last-mile, renda ou preço. **Nada é calibrado agora**; a lista
  fica declarada para o R6b (serviços/demanda).
- **(c) Dia 1 no 365 d.** A janela é dos dias 336-365; o dia 1 não está
  nela. Um zero no dia 1 não explica nenhuma das 55 falhas.

### 8.3 Banda re-derivada (aplicada)

**Definição:** passa quem tem média diária de satisfação alimentar
(`consumed/need`) **≥ 0,975** sobre a janela, **começando no dia 2**
(`GATE = 0,975`, `GATE_V2_MIN_DAY = 2`). Para N≥31 a janela de 30 d já não
contém o dia 1; a mudança só age em horizontes <30 d.

**Justificativa física**

1. 0,975 = no máximo **2,5% da necessidade calórica mensal não atendida**
   (~0,75 dia/mês). É piso de segurança alimentar, não teto; não foi tirado
   do defeito e continua reprovando o mundo OFF quebrado (105/179 no 10 d).
2. O dia 1 é inicialização (sem compra), não fome; incluí-lo media o motor,
   não o mundo. É correção de medição, aplicada igualmente a 10/90/365.
3. **Sem exceção por renda**: o critério mede calorias, não caixa; renda
   entra no diagnóstico. Banda mais frouxa para LIC transformaria fome em
   regra e não tem fonte física.
4. **0,99/0,985 rejeitados**: em 365 d acrescentariam LCA (0,9765), ESP
   (0,9799), GRD (0,9832) e BFA (0,9875), que fecham o dia em 1,0 e não têm
   sinal de déficit crônico. Apertar sem causa seria número inventado.

Implementação no harness: `--food-gate=v2|legacy` (default **v2**); a banda
velha (dias 1..N) fica em `legacy` para comparabilidade. O JSON publica os
dois blocos (`food_gate` legado e `food_gate_v2` novo) e o log imprime os
dois lado a lado. A manchete `portão=`/`food_chain` segue o modo.

| horizonte | banda velha (falhas) | banda nova (falhas) | aprovação nova |
| --- | --- | --- | --- |
| 10 d ON | 13 | **0** | 179/179 |
| 90 d ON | 27 | **27** | 152/179 (84,9%) |
| 365 d ON | 55 | **55** | 124/179 (69,3%) |

Medido no 10 d (`r6a_on10_v2`): `portão=0/179`, mediana 1,0000,
`trajectory=d5365133…` (idêntico ao ON 10 da Leva 2); o bloco legado no
mesmo JSON dá 13/179. No OFF 10 (`r6a_off10_v2`), a banda nova dá
105/179 (o legado 113/179): o mundo com o defeito continua reprovado, e o
`trajectory=b2ffb101…` é o pin do R5g. No 90 d (`r6a_on90_v2`) a banda nova
dá 27/179, igual ao legado, `trajectory=f6feb1ef…`. No 365 d
(`r6a_on365_cal`) dá 55/179, igual ao legado, `trajectory=6b0c8db0…`,
13 falências e drift +0,000383 — o mesmo mundo da Leva 2.

A banda nova remove o artefato de 10 d e **mantém** as 55 falhas reais do
ano; não foi calibrada para produzir aprovação.

### 8.4 Constantes de simulação: nenhuma mudou

Esta leva não alterou `data/definitions/economy/*`, o núcleo C++ nem o
comportamento do mundo. A única mudança é a janela de medição do portão.
O braço OFF continua byte-igual: `trajectory_sha256 = b2ffb101…` no 10 d
(round-trip OFF com os hashes do pin R5g).

### 8.5 Falências: 13 (alvo 9±2) — causa documentada, sem constante

As 13 são **13 leilões sem comprador** (`crisis.auctions_unsold = 13`),
todas minas: 7 de ferro, 4 de bauxita e 2 de cobre (AUS, GIN, BRA, COD). Em
todas: `market_sold = 0`, `market_demand = 0`, `workers = 0`,
`utilization = 0` e estoque na casa dos milhares de toneladas. O mecanismo
é o já declarado D-083 (estágio de mina/labor): mina fora do piso de estágio
conta como operante, mas sem trabalhador não produz nem vende; paga opex e
energia, acumula prejuízo, hiberna aos 50 d e vai a leilão sem comprador aos
~110 d. A classe é a mesma do mundo velho: 10 no ON antigo (`r5g_leva3`),
14 no OFF antigo (`r5g_fixqa_off365`, pessoas OFF). O 13 está dentro da
dispersão 10-14 da mesma classe; **nenhuma falência de comida, indústria ou
serviço** aparece. Não há constante de custo/liquidez datada do mundo velho
para recalibrar; mexer em `crisis.bankrupt_days`/`mothball_grace_days`
atingiria OFF e todos os setores sem causa do `basket_split`. Fica
**declarado para o R6b** (trabalho/demanda de mina); alvo 9±2 não fechado por
2 unidades, com causa e classe documentadas.

### 8.6 Provas da leva

- Gates ON 10/90, 365 d desanexado e round-trips ON/OFF 31 sob o lock
  `G:/opengs_tmp/opengs_godot_test.lock`; artefatos em
  `G:/opengs_tmp/r6/r6a_*_v2.json`, `r6a_on365_cal.json` e logs
  `r6a_*_v2.log`/`r6a_on365_cal.log`.
- OFF 10: `trajectory_sha256 = b2ffb101…` (pin R5g), 0 diffs.
- ON 10: `trajectory = d5365133…` (igual à Leva 2); ON 90:
  `f6feb1ef…` (igual à Leva 2); ON 365: `6b0c8db0…` (igual à Leva 2),
  55/179, 13 falências, drift +0,000383.
- Round-trip ON 31 = 30+1: save `d7d78696…`, status `d1b23430…`, 0 diffs
  (os mesmos da Leva 2). Round-trip OFF 31: save `21574544…`, status
  `634fabfe…`, 0 diffs (os mesmos do pin R5g).
- Suíte C++: 314/314 casos, 5903 asserções (`r6a_leva3_unit_tests.log`).
  GDScript de economia: `economy_integration_test`, `economy_ai_test` e
  `population_demo_test` com exit 0 e "OK" (`r6a_leva3_gd_tests.log`).


