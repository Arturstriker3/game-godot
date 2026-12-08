# ESCALA — por que a demanda formal financiável sustenta ~70× menos empregos de serviço

> **Status:** diagnóstico puro. Nenhuma regra, constante ou dado de jogo foi alterado.
> Branch `rework/r6-trabalho`, worktree `G:/projetos/opengs-wt-r6`, HEAD `e6cd49f6`.
> Run de referência: 90 d ON (pessoas + R1/R2/R3/R4 + R6a + `services_demand` +
> `informality_endogenous` + `underemployment` + `investment_endogenous` + indústria),
> sonda `G:/opengs_tmp/r6/escala_probe.gd`, saída `G:/opengs_tmp/r6/escala_diag.json`
> (`wall_s` ≈ 250 s, `--sim-threads=1`).
> Documento irmão do `FB_desenho.md`/`FB2_desenho.md`; não substitui os gates.

---

## 0. Resumo executivo

**A pergunta:** por que a demanda formal financiável sustenta ~70× menos empregos de
serviço do que o mundo real?

**A resposta curta:** o 70× **não** está na propensão a consumir (razão c) nem na
folha como fração da receita (razão b) — as duas estão dentro da faixa real. O 70×
está na **escala absoluta do envelope formal de serviço**, e se decompõe em três
elos independentes mais o resíduo de oferta:

| Elo | Jogo (USA, dia 90) | Mundo real (ordem) | Fator |
|---|---|---|---|
| Renda por trabalhador ÷ receita por vaga de serviço | 0,0523 / 0,302 = **0,173** | ≈130 / 150 = **0,87** | **~5,0×** |
| Serviço ÷ consumo das famílias | **12,0%** | ≈65% (PCE serviços EUA) | **~5,4×** |
| (1 + B2B/governo/exportação) | **1,10** | ≈2,0 | **~1,8×** |
| Consumo ÷ renda disponível (razão c) | **66,5%** | 60–90% | **1,0×** (não é o problema) |
| Folha contratada ÷ receita (razão b) | **48–69%** (por cidade) | 40–60% | **≈1×** (não é o problema) |
| Demanda atendida ÷ demanda | **10,6%** | ≈100% | **~9,4×** (oferta) |

O produto dos três elos de demanda (5,0 × 5,4 × 1,8) ≈ **51×**; a razão observada
entre postos implicados pela demanda e o mundo real é **~73×** (a diferença é
benchmark/arredondamento). A **oferta** é um gargalo separado: apenas 10,6% da
demanda é atendida, o que adiciona **~9,4×** e leva o total aparente a ~690–900×.

> **Nota de aritmética (QA, 05/12/2026):** o produto exato dos três elos é **48,6×**
> (5,0 × 5,4 × 1,8) e **≈49,5×** com os valores precisos; o "≈51×" deste parágrafo e
> da tabela do §4 é arredondamento para cima e não muda a leitura do 70×.

A razão (a) — quantos salários-mês o gasto anual de serviço compra — é o **sintoma**
desse conjunto: 1 trabalhador de serviço por ~40 famílias no salário contratado,
~59 pela receita por vaga, e ~955 nos postos efetivamente formais (55 mil), contra
~1 por 2–3 no mundo real.

**Raiz comum dos dois primeiros elos: a diluição do salário pelo estoque legado de
serviço.** O jogo paga ao setor de serviço 900 mil XGS/dia de folha efetiva, mas
espalha essa folha por **37,2 milhões de postos** (dos quais **55 mil formais** e
**37,15 milhões de legado**). O salário efetivo por posto cai para **0,024 XGS/dia**,
enquanto o salário contratado/âncora de preço é **0,21–0,25 XGS/dia** (≈8,7× acima).
Com isso: (i) a renda das famílias fica ~1/9 da contratada, então a receita por vaga
parece caríssima em relação à renda; (ii) a comida (69% do consumo) esmaga a fatia
de serviço (12%); (iii) o B2B/governo quase não existe (9,5% do gasto doméstico).
São esses três elos que produzem o 70×, não o preço da folha nem a propensão a
consumir.

**Camada extra (oferta):** mesmo os ~680 mil postos implicados pela demanda não viram
emprego formal porque o **estoque de negócios de serviço é de 553 firmas** para os
EUA; elas atendem 10,6% da demanda e empregam 55 mil. Ou seja, há **dois gargalos**:
o de **demanda** (70×, objeto deste doc) e o de **oferta/criação de negócio** (~12×
adicional, aponta para o canal `investment_endogenous`, ainda não flipado).

---

## 1. Método e caveats

- **Unidade:** XGS/dia (o numerário interno). Nada aqui é convertido para US$; as
  comparações com o mundo real são de **razão** e **ordem de grandeza**, não de nível.
- **População:** a população de simulação dos EUA no cenário é **131,5 M** (não os
  ~335 M reais). Por isso todas as comparações usam **participação na força de
  trabalho** e **razões**, nunca totais absolutos.
- **Flags:** as flags ON foram aplicadas no dicionário `rework` antes de
  `initialize_world` (mesmo caminho do harness `c1_world_ai_365.gd`). A sonda lê
  `get_status()` (status leve) + `get_city_status()` (bloco `pop`/`informal`) +
  `get_services_detail()` (setores, formal/legado/posted, t16).
- **`service_revenue` é receita BRUTA de serviço, não valor adicionado.** O núcleo
  calcula `city.service_revenue = pop.service_spend + opex_revenue + freight_revenue
  + construction_revenue + service_export_revenue + service_government_revenue`
  (`sim_core.cpp`), ou seja, inclui **frete e construção** além do mercado dos 20
  setores. O envelope de demanda (`demand_money` = Σ preço×demanda dos 20 setores)
  e o gasto doméstico (`pop.service_spend`) são as medidas limpas; `service_revenue`
  serve só como teto de ordem de grandeza e superestima a participação de serviço
  no PIB (que também é `value_added + service_revenue`).
- **`service_jobs` publicado = formal + legado.** `service_jobs_formal` =
  `Σ business.jobs`; `service_jobs_legacy` = estoque residual semeado no dia 0 e
  decaído pela separação natural (D3 do R6b). O status leve não publica
  formal/legado; a sonda os lê de `get_services_detail`.
- **t16** (assert folha ≤ receita de ontem + caixa) acumulou **2.587 violações** nos
  EUA e **152** na NGA no run de 90 d: o próprio núcleo já sinaliza que a folha de
  serviço não cabe no livro do setor.

---

## 2. Medições (dia 90, XGS)

### 2.0 Valores mensais (×30), para leitura direta

| Métrica mensal (XGS/mês) | EUA | NGA |
|---|---:|---:|
| Massa salarial total (formal+informal, `wage_income`) | **27.553.878** | **8.882.691** |
| — parcela informal (`informal_wage_bill`) | 6.471.851 | 5.107.360 |
| Gasto total das famílias | **67.324.861** | **19.965.096** |
| — gasto em serviço (`pop.service_spend`) | **8.095.295** | **458.521** |
| Receita bruta de serviço (inclui frete/construção) | 42.806.822 | 40.628.776 |
| Envelope de demanda dos 20 setores | **6.153.046** | **312.102** |
| — B2B (`opex_revenue`) | 754.298 | 18.573 |
| — governo | 11.732 | 819 |
| — exportação | 5.131 | 70 |
| Salário formal contratado (média por vaga) | **6,29** | **2,81** |
| Salário efetivamente pago (por posto) | **0,73** | **0,66** |
| Receita necessária por vaga (demanda ÷ implicados) | **9,05** | **3,31** |
| Postos implicados pela demanda | 679.773 | 94.400 |
| Postos formais efetivos | 55.086 | 84.237 |
| Postos de legado | 37.151.917 | 13.438.481 |

### 2.1 EUA

| Métrica | Valor |
|---|---:|
| População / força de trabalho | 131.509.649 / 64.574.252 |
| Emprego / desemprego | 37.209.323 / 27.364.929 (taxa 42,4%) |
| Massa salarial paga (`wage_income`) | **918.463** |
| Renda informal dentro da massa (`informal_wage_bill`) | 215.728 (23,5%) |
| Renda de capital / externa / transferências | 639.467 / 1.578.116 / 226.712 |
| Renda disponível (`disposable`) | **3.376.861** |
| Consumo total das famílias | **2.244.162** |
| — comida (`food_spend`) | **1.556.659 (69,4%)** |
| — aluguel (`maslow_spend[1]`) | 407.096 |
| — serviço (`pop.service_spend`) | **269.843 (12,0%)** |
| — bens vida/luxo (`needs_spend`) | 277.650 |
| PIB diário (VA + receita de serviço) | 2.814.350 |
| Receita bruta de serviço (inclui frete/construção) | 1.426.894 (50,7% do PIB) |
| Envelope de demanda (`demand_money` = Σ preço×demanda) | **205.102** |
| — doméstico formal (`service_spend − informal`) | ≈180.192 |
| — B2B (`opex_revenue`) | **25.143 (9,3% do doméstico)** |
| — governo (`service_government_revenue`) | **391 (0,14%)** |
| — exportação (`service_export_revenue`) | **171 (0,06%)** |
| Postos de serviço publicados (`service_jobs`) | **37.207.003** |
| — formal (`Σ business.jobs`) | **55.086 (0,085% da força)** |
| — legado (residual) | **37.151.917** |
| — postados (`V_posted`) | 470.388 |
| Negócios de serviço ativos | **553** |
| Postos implicados pela demanda (`demand/jpu`) | **679.773 (1,05% da força)** |
| Pessoas implicadas só pela demanda doméstica | 593.145 |
| Receita por vaga (demanda ÷ postos implicados) | **0,302** |
| Salário contratado por vaga (média `kLaborServiceMix`) | **0,2095** |
| Folha efetivamente paga ÷ postos publicados | **0,0242** |
| Folha efetivamente paga ÷ trabalhadores preenchidos | **0,0304** |
| Folha paga total (`Σ service_wage × service_jobs`) | 900.111 |
| Demanda atendida ÷ demanda (unidades) | **10,6%** |
| Preço médio do serviço (ponderado pela demanda) | 2,71 |
| Constante de preço por vaga (âncora) | ≈0,22 × escala(salário/0,15), teto 4× |

### 2.2 Nigéria

| Métrica | Valor |
|---|---:|
| População / força de trabalho | 47.797.535 / 19.977.919 |
| Emprego / desemprego | 9.118.360 / 10.859.559 (taxa 54,4%) |
| Massa salarial paga | **296.090** |
| Renda informal dentro da massa | 170.245 (57,5%) |
| Renda disponível | **541.717** |
| Consumo total das famílias | **665.503** |
| — comida | **624.370 (93,8%)** |
| — serviço | **15.284 (2,3%)** |
| PIB diário | 1.501.797 |
| Envelope de demanda | **10.403** |
| — B2B / governo / exportação | 619 / 27 / 2 |
| Postos publicados / formal / legado | 13.522.719 / **84.237 (0,42% da força)** / 13.438.481 |
| Postos implicados pela demanda | **94.400 (0,47% da força)** |
| Receita por vaga (demanda ÷ implicados) | **0,110** |
| Salário contratado por vaga | **0,0936** |
| Folha paga ÷ posto publicado | **0,0219** |
| Negócios ativos | 269 |

NGA confirma o mesmo padrão, com os dois primeiros elos ainda mais extremos:
comida em 94% do consumo e serviço em 2,3%; nenhum B2B (4% do doméstico). A leitura
de "% do PIB em serviço" (90%) é artefato de `service_revenue` incluir frete e
construção sobre uma base de valor adicionado muito pequena; **não** deve ser usada
como valor adicionado.

---

## 3. As quatro razões pedidas

### (a) Quantos salários-mês de serviço o gasto anual de serviço das famílias compra

- **Jogo (EUA):** gasto anual de serviço = 269.843 × 365 = **98,5 M XGS**.
  Salário contratado mensal = 0,2095 × 30 = **6,29 XGS**. Logo **15,67 M salários-mês**
  → **1,31 M trabalhadores** equivalentes em tempo integral.
  Com 52,6 M famílias (população/2,5): **1 trabalhador por ~40 famílias**.
- **Mundo real (ordem):** ~1 trabalhador de serviço por 2–3 famílias em economias de
  alta renda; o setor de serviços absorve ~70–80% do emprego (ILOSTAT/World Bank
  WDI, emprego por setor).
- **Fator:** **~13–20×** (por família). Pela **receita por vaga** (0,302) em vez do
  salário, o jogo compra 98,5 M / (0,302×365) ≈ 0,89 M vagas → 1 por ~59 famílias,
  ~20–30×.
- **Diagnóstico:** a razão (a) é o **sintoma agregado**. Ela já embute a baixa
  participação de serviço no consumo (12%) e a renda por trabalhador baixa frente
  ao preço de uma vaga.

### (b) Receita necessária por vaga vs salário da vaga

- **Jogo (EUA):** receita por vaga (demanda÷implicados) = **0,302**; salário
  contratado por vaga = **0,2095** → **folha contratada ≈ 69% da receita**.
  Por cidade, a folha contratada fica em **48–58%** nas cidades de salário mais alto
  (tabela de setores) e sobe para ~80% nas de salário baixo (âncora de preço no piso).
- **Mundo real:** folha ≈ **40–60%** da receita de serviço (setor intensivo em
  trabalho; UN SNA/OECD STAN).
- **Fator:** **≈1×** (o jogo está no limite alto, não abaixo). **Este elo NÃO explica
  o 70×.**
- **Ressalva decisiva:** o que está fora da faixa é a **folha efetivamente paga**:
  0,024–0,030 por posto/trabalhador, ou **7–11% da receita por vaga**, contra os
  40–60% reais. O livro do negócio (folha contratada) está saudável; o **pagamento**
  é que é diluído pelo estoque legado (ver §4.4).

### (c) Gasto total das famílias vs massa salarial / renda

- **Jogo (EUA):** consumo total ÷ renda disponível = **66,5%** (faixa real 60–90%;
  BEA: PCE/renda disponível ≈ 0,68). **Fator ≈1×; não é o problema.**
- Consumo ÷ **massa salarial** = 244%. Isso **não** é propensão a consumir: é o
  salário que é só **27% da renda disponível** (o resto é renda externa 47% e
  capital 19%). A anomalia é a **massa salarial pequena**, não o consumo alto.
- **NGA:** consumo ÷ disponível = **122,9%** (despoupança), comida 94% do consumo.

### (d) Participação de serviço no PIB

- **Jogo (EUA):** receita bruta de serviço ÷ PIB diário = **50,7%**, mas a receita
  bruta inclui frete e construção e o PIB do núcleo é `value_added + service_revenue`,
  então a razão não é valor adicionado. O envelope de demanda ÷ PIB é **7,3%** — o
  piso. O valor adicionado real de serviço fica entre os dois e não é publicado hoje.
- **Mundo real:** serviço ≈ **65–80%** do valor adicionado em economias de alta
  renda (World Bank WDI `NV.SRV.TOTL.ZS`; BEA: indústrias produtoras de serviço
  ~77% do valor adicionado privado).
- **Fator:** **~1,3×** (serviço subdimensionado), mas a medida é frágil. **Não é o
  elo dominante.**

---

## 4. Onde a magnitude diverge: a fatoração do 70×

A identidade usada (tudo por trabalhador/dia, em XGS) é:

```
postos_formais / força =
    [renda_disponível_por_trabalhador / receita_por_vaga]
  × [consumo / renda_disponível]          (razão c)
  × [gasto_em_serviço / consumo]          (composição)
  × [1 + B2B + governo + exportação]      (envelope)
  × [demanda_atendida / demanda]          (oferta)
```

| Elo | Jogo | Real (ordem) | Fator jogo/real |
|---|---:|---:|---:|
| Renda disponível por trabalhador ÷ receita por vaga | 0,173 | 0,87 | **5,0×** |
| Consumo ÷ renda disponível | 0,665 | 0,68 | 1,0× |
| Serviço ÷ consumo | 0,120 | 0,65 | **5,4×** |
| 1 + B2B/governo/exportação | 1,10 | 2,0 | **1,8×** |
| Demanda atendida ÷ demanda | 0,106 | 1,0 | **9,4×** |
| **Produto dos três elos de demanda** | | | **51×** |
| **Demanda observada (implícita ÷ real)** | 1,05% ÷ 77% | | **~73×** |
| **Total aparente (demanda × oferta)** | | | **~690–900×** |

O 70× do enunciado é o **elo de demanda**: postos **implicados** pela demanda
(680 mil = 1,05% da força) contra o serviço real (~48 M = 77%). O produto dos três
elos independentes é ~51×; a razão observada é ~73×. A **oferta** (demanda atendida
= 10,6%) é um **segundo gargalo**, de ~9–12×, que explica por que os 680 mil
implicados viram só **55 mil formais**. As razões (b) e (c) entram como **≈1×** e
não movem o resultado.

### 4.1 Elo 1 — renda por trabalhador vs preço de uma vaga (5,0×)

A renda disponível por trabalhador é **0,0523/dia**; a receita necessária por vaga
é **0,302/dia** → uma vaga “custa” **5,8×** a renda diária de um trabalhador. No
mundo real a vaga custa ~**1,1–2×** a renda diária (razão renda/receita 0,5–0,87).
O fator jogo/real é ~**5×**. A causa: o preço do serviço é ancorado ao **salário
contratado** (`city.service_wage` ≈ 0,21–0,25), mas a renda efetiva é ~1/9 disso
(folha diluída). O serviço fica caro em relação à renda que o financia.

Código: `services.cpp` passo 8 (`base_price = definition.price × clamp(wage/0,15,
0,10..4,0) × 0,85`) e passo 9 (`V* = demanda × jobs_per_unit`). O `wage` do passo 8 é
o `city.service_wage` **âncora**, não o salário pago.

### 4.2 Elo 2 — serviço ÷ consumo (5,4×)

O consumo é dominado por **comida (69,4%)**; sobra 12% para serviço. No mundo real
a comida é ~10–15% do consumo e o serviço ~60–65% (BEA PCE). O culpado imediato é a
calibração da cesta alimentar / âncora de renda: `kNeedPerCapita`, preços de comida,
`kIncomeAnchorWorldMean = 2,0`. O culpado de fundo é de novo a renda: com renda
baixa, a comida (necessidade rígida) ocupa quase todo o orçamento.

### 4.3 Elo 3 — B2B/governo/exportação (1,8×)

- B2B = `opex_revenue` = **25.143** (9,3% do gasto doméstico).
- Governo = `daily_flow × service_government_share` com
  `service_government_share = 0,002` → **391** (0,14%).
- Exportação = **171** (0,06%).
No mundo real, serviços intermediários (B2B) + governo + exportação somam ordem de
**50–100%** do consumo doméstico de serviço. O jogo tem ~10%. O `opex_revenue` é um
proxy estreito; `business_share` por setor e a fração de governo (0,2% da
arrecadação) são estimativas de estrutura, não dado observado.

### 4.4 A raiz comum: o estoque legado dilui o salário (≈8,7×)

- No dia 0 o núcleo semeia `service_jobs = simulation_population × kServiceShare =
  0,30` → **39,4 M** nos EUA (61% da força), **sem** demanda que os financie.
- O R6b os trata como **legado** e os deixa decair pela separação natural
  (`kSeparationRateMonth/30`); em 90 d caem só de 39,4 M para 37,2 M (~6%).
- A folha cheia do setor é `service_jobs × payroll_por_posto` =
  37,2 M × 0,21 ≈ **7,8 M/dia**; a liquidez/receita do setor só paga **0,90 M/dia**
  (`payroll_paid = min(bill, caixa)`). A folha é então espalhada por 37,2 M postos:
  **0,024/posto**.
- Consequência circular: renda baixa → consumo e serviço baixos → demanda formal
  baixa (680 mil postos) → poucas firmas → folha ainda mais diluída.
- **O estoque legado (37,15 M) é 674× o formal (55 mil).** É o número que mais se
  aproxima do 70× e o principal candidato a re-baseline.

### 4.5 Oferta: o estoque de negócios (12×)

553 negócios para 131,5 M de pessoas; 10,6% da demanda atendida; 55 mil empregos
formais contra 680 mil postos implicados. O canal de entrada de negócio é o
`investment_endogenous` (`rework.investment_endogenous`, **default false**, ainda
não flipado): EMA de margem, gatilho 8%/10%, capex/retenção, fila mensal. Sem esse
canal, a demanda não vira capacidade.

---

## 5. O que NÃO é o problema (para não gastar leva no lugar errado)

1. **Folha como fração da receita (razão b):** 48–69%, dentro/alto da faixa real.
2. **Propensão a consumir (razão c):** 66,5% do disponível, dentro da faixa real.
3. **Preço do serviço em si:** a âncora `price/jobs_per_unit ≈ 0,22` é coerente com
   a nota do `services.json`; o problema é a **escala da renda que a paga**.
4. **A mecânica do R6b (V*, EMA, posted, folha única):** o run mostra 470 mil
   postados e 680 mil implicados; a mecânica funciona. O problema é o **tamanho do
   envelope** e o **estoque legado**.

---

## 6. Hipóteses candidatas (SEM implementar)

> Efeitos estimados são **ordens de grandeza** a partir da fatoração acima; cada
> uma exige rodada de laboratório com o gate 90 d e, quando tocar dado, revisão do
> `qa-docs`.

### H1 — Re-baselinar a semente/legado de serviço (maior alavanca)

- **Mecanismo:** trocar `service_jobs = pop × kServiceShare (0,30)` por uma semente
  **demand-based** (ou derivada do emprego de serviço real por nação/ILOSTAT) e/ou
  acelerar o decaimento do legado; com R6c/R6d absorvendo o excedente.
- **Toca:** `sim_constants.h` (`kServiceShare`), `sim_day`/`services_demand`
  (separação), save (estoque). **Dado:** emprego de serviço por nação (ILOSTAT).
- **Efeito estimado no equilíbrio formal:** a folha deixa de ser dividida por 37 M;
  o salário pago sobe na direção do contratado (~4–8×), a renda das famílias sobe,
  o envelope doméstico cresce e a demanda formal sobe ~3–6×. É o elo que destrava
  os elos 1 e 2.
- **Risco:** desemprego aberto sobe se a demanda formal não absorver; precisa de
  R6c (informal) e R6d (subemprego) medidos juntos; o gate de comida (D-101) é
  sensível a mudança de renda.

### H2 — Re-ancorar o preço do serviço ao salário efetivamente pago

- **Mecanismo:** no passo 8, usar o salário **pago** (ou `service_payroll_por_posto`
  realizado) em vez do `city.service_wage` âncora; ou definir
  `base_price = salário_alvo / folha_share_alvo` com `folha_share_alvo ∈ [0,40;0,60]`.
- **Toca:** `services.cpp` passo 8; `kServiceAnchorScale*`,
  `kServiceMarginCalibration`.
- **Efeito:** com a mesma demanda, a receita por vaga cai de 0,30 para ~0,06–0,12 →
  **3–5× mais postos formais** por unidade de dinheiro.
- **Risco:** margem do negócio some / preço abaixo do custo; pode exigir H3 junto.

### H3 — Folha-alvo como fração da receita (pagar só o que a receita financia)

- **Mecanismo:** em vez de espalhar a folha cheia por todos os postos publicados,
  empregar apenas os postos que a receita cobre na fração-alvo:
  `postos_pagos = receita × folha_share_alvo / salário`. O legado fica explicitamente
  não-pago (ou some), em vez de diluir a folha de todos.
- **Toca:** `labor.cpp` (`full_service_bill`, `payroll_paid`), `accounting_jobs`.
- **Efeito:** formal = receita×0,5/salário → com receita 1,43 M e salário 0,21,
  ~3,4 M postos formais (**5×** o implicado hoje). O salário por trabalhador sobe.
- **Risco:** idêntico ao H1 (desemprego/absorção) e conservação de moeda/arrears.

### H4 — Envelope além do ICP: B2B/governo reais

- **Mecanismo:** dimensionar o pool B2B por uma fração real de serviços
  intermediários no `opex_revenue`/receita das firmas; subir
  `service_government_share` de 0,002 para uma fração COFOG de serviço; exportação
  por competitividade real.
- **Toca:** `services.json` (`business_share`, `government_share`,
  `government_spend_share`), dados COFOG/OCDE de insumo-serviço.
- **Efeito:** B2B/governo de ~10% para ~50–100% do doméstico → **1,5–2×** postos.
- **Risco:** o insumo de serviço já é transferência entre setores; ampliar o B2B
  exige separar receita de valor adicionado, custo fiscal e o opex que hoje financia
  outras coisas.

### H5 — Composição do consumo (comida 69% vs real 10–15%)

- **Mecanismo:** revisar a cesta/âncora (`kNeedPerCapita`, preços de comida,
  `kIncomeAnchorWorldMean`) para a comida não esmagar o serviço; ou aplicar o
  envelope ICP com o `share_total` real (já existe `service_consumption_shares.json`).
- **Toca:** `needs.json`, `sim_constants.h` (comida), `consumption.cpp`.
- **Efeito:** serviço 12% → ~55% do consumo daria **~4,6×** postos.
- **Risco:** alto — mexe no gate de comida (D-101), na fome e na mortalidade; só
  depois de H1/H3, com o gate re-medido.

### H6 — Estoque de negócios / investimento endógeno (oferta)

- **Mecanismo:** destravar a criação de negócio (`investment_endogenous`): margem
  mínima, orçamento mensal, capital por unidade, terra urbana.
- **Toca:** `rework.investment_endogenous`, `investment_endogenous_implied`
  (FB b1/b2), `services.json` (`capital_per_unit`, `min_capacity`).
- **Efeito:** se o estoque de negócios escalar com a demanda, 680 mil implicados →
  até ~680 mil formais (**12×** os 55 mil). Sem isso, nenhuma correção de demanda
  vira emprego.
- **Risco:** o canal não está flipado; ligá-lo muda o mundo. Medir em laboratório
  antes.

---

## 7. Recomendação de leva (ordem das correções)

1. **Instrumentar o livro (sem mudar regra):** publicar no diag/status
   `service_wage_anchor`, `service_payroll_full`, `service_payroll_paid`,
   `service_jobs_funded`, e o detalhamento de `service_revenue` (doméstico, B2B,
   frete, construção, exportação, governo). Sem isso, toda calibração fica sobre um
   livro de receita bruta com dois conceitos de salário.
2. **H1 (semente/legado) primeiro, em laboratório**, com R6c/R6d ON e o gate 90 d
   + comida. É a maior alavanca e a mais defensável: `kServiceShare = 0,30` é um
   seed de modelo, não um dado observado. Medir: postos formais, salário pago,
   desemprego, comida 26/179, drift, t16.
3. **H3 + H2 juntos** (folha-alvo + preço ancorado no salário pago): um único
   contrato “receita por vaga = salário / folha_share_alvo”. Medir margem, falências,
   posted vs formal.
4. **H4 (B2B/governo)** como alavanca independente de envelope; medir dupla
   contagem antes/depois.
5. **H5 (comida/consumo)** só depois de 2–4, porque o gate de comida é o mais
   sensível; a mudança de renda de H1 já move a composição.
6. **H6 (investimento/oferta)** para converter demanda em capacidade; sem ele, o
   teto de formal fica no estoque de negócios (553 firmas).

**Não flipar `services_demand` antes de H1.** No run atual, ligar a flag sem
re-baselinar o legado produz 55 mil formais e 37 M de legado pagos a 1/9 do salário
— um equilíbrio de pobreza que o flip congelaria.

---

## 8. Evidências e reprodutibilidade

- Sonda: `G:/opengs_tmp/r6/escala_probe.gd` (somente leitura; monta o mundo pelo
  caminho do autoload, aplica as flags ON, roda `tick_day` e lê o status).
- Saída: `G:/opengs_tmp/r6/escala_diag.json` (dia 0 e dia 90, por nação e por setor).
- Log: `G:/opengs_tmp/r6/escala_run90b.log`.
- Comando (sob o lock `G:/opengs_tmp/opengs_godot_test.lock`):

```powershell
$godot = "C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe"
$a = @('--headless','--path','G:/projetos/opengs-wt-r6',
       '--script','G:/opengs_tmp/r6/escala_probe.gd',
       '--','--days=90','--out=G:/opengs_tmp/r6/escala_diag.json')
& G:/opengs_tmp/r6/run_locked.ps1 -Exe $godot -Args $a `
    -Log "G:/opengs_tmp/r6/escala_run90b.log" -LockWaitSec 1800
```

- Artefatos de apoio reutilizados (mesmo HEAD): `G:/opengs_tmp/r6/r6b_fix4_svc90_on.json`
  (`services_demand=1`, dia 90, por setor) e `G:/opengs_tmp/r6/fb2_on90_final.json`
  (b+c+d+invest+indústria, trajetória). O run novo é a fonte dos números deste doc.

---

## 9. Pendências e perguntas ao dono

1. **Qual é o alvo?** (i) manter ~70% da força em serviço, mas **formal e pago**; ou
   (ii) aceitar o legado como “serviço informal” e corrigir só o salário/consumo?
   A escolha muda a ordem de H1 vs H3.
2. **Semente do legado:** substituir por dado ILOSTAT de emprego de serviço por nação
   (existe em `sector_employment.json`?) ou por uma fração da força derivada do PIB?
   Confirmar a fonte antes de mexer.
3. **Governo:** subir `service_government_share` de 0,002 é decisão fiscal; precisa
   de um alvo de gasto público em serviço (COFOG) aprovado.
4. **Oferta:** o `investment_endogenous` pode ser flipado nesta fase ou fica para a
   leva seguinte? Sem ele, H1–H4 não viram emprego formal.
5. **Revisão:** este doc é diagnóstico e não altera contrato; ainda assim, pedir
   leitura do `qa-docs` antes de qualquer implementação de H1/H3.

---

## 10. Correção do legado — desenho da leva 2 (NÃO implementado)

> **Status:** desenho. Nenhuma regra, constante ou dado foi alterado nesta seção.
> Números de base: `G:/opengs_tmp/r6/escala_diag.json` (dia 90, USA) e a
> instrumentação da leva 1 (`get_services_detail`, caminho ON:
> `service_wage_anchor`, `service_payroll_full`, `service_payroll_paid`,
> `service_jobs_implied`, receita decomposta). A implementação é da leva 2.

### 10.1 Semântica nova da transição

Hoje o setor publica `service_jobs = formal + legado` e paga
`paid = min(folha_cheia, caixa+receita)` **espalhado por todos os postos**:
`service_wage = paid / service_jobs = 0,0242` (o salário contratado é 0,2095).
A correção troca a diluição por **concentração**:

1. A folha devida do setor é `formal_due + legado_devido`, com
   `formal_due = Σ business.jobs × w_contratado` e
   `legado_devido = postos_legado × w_contratado`. `w_contratado` é o
   `service_payroll_per_job` já usado em `labor_day` (mistura × preenchimento ×
   salário por nível), não um número novo.
2. A folha **financiada** é `funded = min(folha_devida, receita_ontem + caixa)`
   (a mesma janela C1 do `full_service_bill`). O setor paga salário **cheio** a
   `funded / w_contratado` postos; o excedente de legado
   (`postos_legado − (funded − formal_due)/w_contratado`) **não é posto pago** —
   sai do livro e vai ao pool de desempregados, onde o R6c o absorve ao próprio
   ritmo (rampa/curva), em vez de todos receberem 1/9.
3. `service_jobs` publicado passa a ser **formal + legado financiado**. O legado
   não financiado é publicado como `service_jobs_unfunded` (ON) e não entra na
   renda, no salário médio nem em `market.jobs`.
4. A renda creditada às famílias é a folha financiada, distribuída pela mistura
   de escolaridade/preenchimento **dos postos financiados**. O `paid_ratio`
   global não pode diluir de novo a folha de serviço; ele continua valendo só
   para a folha das plantas.
5. C1 (atraso): `service_wage_arrears = max(0, folha_financiada − pago)`. O
   excedente não financiado **não é dívida** (não foi devido); o atraso de
   serviço deixa de acumular o passivo fictício de 37 M de postos.
6. O legado financiado continua decaindo pela separação natural
   (`legacy_after_separation`, D3/R6b). O legado não financiado é separado de
   uma vez (ou pela rampa declarada, D-ESC-1) e entra no pool. Nenhuma pessoa é
   criada/apagada: muda de classificação, como no R6c.

O `kServiceShare = 0,30` **morre** como semente; o dia 0 passa a vir do emprego
por setor da ILO (§10.3). O cenário sintético AGRIA/PORTUS (`world_mode=false`)
mantém o comportamento atual (sem dado de nação; ausência explícita).

### 10.2 Conservação e o salto do dia 0

O flip é **neutro em dinheiro**: a folha paga é a mesma (900.111 XGS/dia no USA
dia 90); o que muda é quantas pessoas a recebem. Com o salário contratado de
0,2095, a mesma folha paga **4,296 M postos**, não 37,207 M:

| Métrica (USA, dia 90 → dia 0 do flip) | Hoje | Correção |
|---|---:|---:|
| Folha paga de serviço (XGS/dia) | 900.111 | **900.111** (mesma) |
| Salário por posto pago (XGS/dia) | 0,0242 | **0,2095** (8,66×) |
| Postos pagos ao salário cheio | 37,207 M (a 1/9) | **4,296 M** |
| — formal (negócios) | 55.086 | 55.086 |
| — legado financiado | 37,152 M (a 1/9) | **4,241 M** |
| Legado não financiado → pool | 0 | **32,911 M** |
| Desempregados (`unemployed`) | 27,365 M | **60,278 M** (UR 93,3%) |
| Estoque informal R6c | 8,525 M | 8,525 M + absorção do pool |
| ILO `u(1−inf)/L` | 29,2% | **~80,1% no dia 0**; volta a ~29% quando o pool é absorvido |
| Informalidade `stock/u` | 31,1% | 14,1% no dia 0 → **~68,7%** após absorção |
| Informalidade de força `stock/L` | 13,2% | **~64,1%** após absorção |

> A tabela usa o **estado atual** (semente `kServiceShare=0,30`, 37,2 M de legado).
> Com a semente ILO de §10.3 (`S0 ≈ 29,6 M` no USA), o excedente cai para
> ~25,3 M e o ponto de partida do UR sobe (o emprego inicial seria 29,6 M, não
> 37,2 M); o **UR final do dia 0 é o mesmo** (o funding paga 4,3 M de qualquer
> forma), mas o **salto** é menor (35,0 M → 60,3 M em vez de 27,4 M → 60,3 M).
> A escolha do nível da semente muda o tamanho do choque, não o funding.

Leituras obrigatórias:

- **O ILO de longo prazo é invariante.** Hoje há 18,84 M verdadeiramente
  desempregados (`u − stock = 27,365 − 8,525`). Depois do flip, quando o pool
  de 32,911 M for absorvido pelo R6c, `u = 60,278 M` e `stock = 41,436 M` →
  `truly_unemployed = 18,84 M`. A fórmula `u(1−inf)/L` dá o mesmo ~29%; o que
  muda é a **classificação** (32,9 M deixam de ser “empregados a 1/9” e viram
  informais) e a **distribuição da renda**.
- **O ILO do dia 0 salta para ~80%** porque as separações entram nas faixas de
  duração do R6c, não no estoque: a curva central converte ~6% na faixa 3–6,
  ~24% na 6–12 e ~40% na 12+, então o grosso do pool é absorvido em ~4–6 meses
  e o ILO cai de ~80% para ~37% em 90 d e ~29% em 12–18 meses (estimativa
  analítica; medir na leva 2). O **UR** salta para 93,3% no dia 0 e cai junto.
- **Comparação com a rampa do R6c:** sem a correção, o R6c 365 d satura o ILO
  global em 5,4% (USA 5,38%) porque o pool é 27 M. Com a correção, o pool é
  60 M; a absorção do R6c leva o estoque a ~41 M e o ILO de 365 d fica ~29%
  (USA), não 5%. O R6c não fecha o ILO quando o excedente é contabilizado; a
  saturação de 5% era artefato de manter 37 M de “empregados” a 1/9. Medir na
  leva 2.
- **A informalidade de força (~64%) não é o ILO informal (13% proxy).** O
  estoque do R6c é um **pool de transição** (fração do desemprego absorvido),
  não o emprego informal total da ILOSTAT. O `informality_force_share` atual
  (13,2%) coincide com o proxy HIC por acidente; depois da correção ele não pode
  ser lido como a taxa ILO. Ver D-ESC-8.
- **A transição imediata é um choque de 93% de UR no dia 0.** Se o dono quiser
  a transição honesta sem o degrau, a rampa declarada (D-ESC-1) distribui o
  excedente em 12 meses, alinhada à rampa do R6c; a escolha muda o gate de
  comida (D-101), o UR e o ILO do primeiro ano.

### 10.3 Semente do dia 0 com dado ILO setorial

**Fonte exata (já citada no repo):** `data/definitions/economy/sector_employment.json`
usa ILOSTAT — *share of total employment by sector (modelled estimates, 2023)*.
O arquivo hoje guarda **agricultura e indústria** para 5 nações-âncora
(NGA, IND, BRA, DEU, USA) e **interpolação linear no log do índice de renda**
para as demais. Serviços = `1 − agricultura − indústria` (USA 0,795; NGA 0,53;
IND 0,32; BRA 0,71; DEU 0,717). O pipeline da leva 2/3 deve:

1. acrescentar `services_share` por nação (setor `ECO_SECTOR_SER` / resíduo) e
   gravar `status` (`ok`/`partial`/`missing`), `year` e `source` por linha;
2. manter a interpolação por índice de renda como **proxy declarado** para
   nação sem dado; nunca inventar um valor por país;
3. para a informalidade, usar `informality.json` (ILOSTAT `EMP_NIFL_SEX_RT`,
   95/179 nações com dado). **USA, CHN e SGP estão missing** e caem no proxy de
   grupo: HIC 0,13, UMC 0,35, LMC 0,55, LIC 0,82. O “formal” de USA (0,87) é
   proxy HIC, não observação; declarar isso no status (`no_data`).

**Fórmula recomendada (composição ILO, nível consistente com a simulação):**

```
E_sim  = labor_force − building_jobs − u_sim      # emprego que a simulação já comporta
S0     = E_sim × services_share                   # semente de serviço (ILO)
formal = Σ business.jobs                          # livro formal existente (não fabricar)
legacy = max(0, S0 − formal)                      # residual; o funding do §10.1 o corta
alvo_formal_ILO = S0 × (1 − informal_rate)        # alvo de H6, não semente de posto
```

Por que **não** usar `E0 = labor_force × (1 − u_ILO)` como nível: para o USA,
`u_ILO ≈ 4,1%`, `E0 ≈ 61,9 M` e `S0 ≈ 49,2 M` — 25% acima da semente atual
(39,4 M). Com o funding de 4,3 M, o excedente iria a ~44,9 M (vs 32,9 M) e o
choque do dia 0 pioraria. A **composição** vem da ILO; o **nível** fica no
emprego que a simulação comporta. O alvo formal da ILO (43,2 M no USA) é a
meta de H6, não um posto que se possa semear sem negócio.

**Cobertura esperada:** o pipeline deve publicar `sector_nations_ok`,
`sector_nations_proxy`, `informality_nations_ok` e `informality_nations_proxy`.
Hoje o repo tem 5 âncoras setoriais e 95/179 nações de informalidade; não há
dado setorial completo para flipar a semente. A leva 2/3 fecha o pipeline; a
leva 2 pode rodar com o proxy declarado e o gate mede a diferença.

### 10.4 Interação com os elos (5,0× / 5,4× / 1,8× / oferta)

A correção é **neutra em folha**: a renda disponível total não muda, a força de
trabalho não muda, a demanda agregada do dia 0 não muda. Logo:

| Elo | Hoje | Correção (payroll-neutra) | Recuperação |
|---|---:|---:|---:|
| Renda disponível por trabalhador (disposable/L) | 0,0523 | 0,0523 | **0×** |
| Receita por vaga (demanda/postos implicados) | 0,302 | 0,302 | **0×** |
| Razão do elo 1 | 0,173 | 0,173 | **0×** (não fecha o 5,0×) |
| Serviço ÷ consumo | 12,0% | 12,6–19,8% (se a propensão de serviço dos 4,3 M for 20–30%) | **1,05–1,65×** |
| 1 + B2B/governo/exportação | 1,10 | 1,10 | **0×** |
| Demanda atendida ÷ demanda | 10,6% | 10,6% | **0×** |

- **Elo 1 (5,0×): não é fechado.** O salário do posto financiado sobe 8,66×
  (0,024 → 0,2095), mas a renda **média** por trabalhador da força não muda: a
  mesma folha agora paga 4,3 M em vez de 37,2 M. Redefinir o denominador para
  “trabalhadores pagos” faria a razão parecer 0,87, mas seria troca de medida,
  não ganho econômico. O 5,0× é um problema de **nível de demanda/preço**; só
  H2 (preço ancorado no salário pago) ou renda/produtividade (H1/H4/H6) o move.
- **Elo 2 (5,4×): melhora limitada pela concentração.** Os 4,3 M pagos a 0,2095
  têm propensão a serviço maior que a média; se gastarem 20–30% da renda em
  serviço (contra 12% da média), o gasto de serviço sobe ~85–175 mil/dia
  (+31–65%) e a fatia vai a 15,8–19,8% do consumo, fechando 1,3–1,65× do 5,4×.
  Se a propensão for a mesma 12%, fecha só 1,05×; 40% daria 2,0×, mas não está
  medido. O cálculo já desconta o gasto de serviço que os 32,9 M separados
  deixam de fazer. **Medir a propensão por estrato na leva 2**; não assumir o
  teto.
- **Elo 3 (1,8×) e oferta (9,4×): inalterados.** B2B/governo/exportação e o
  estoque de 553 negócios não mudam com a folha; H4/H6 continuam necessários.

### 10.5 O que re-baselina

1. **`service_jobs` publicado** deixa de ser formal + legado + não financiado e
   passa a ser formal + legado financiado. UI, histórico, `sector_workers`,
   `sector_share`, migração e `market.jobs` mudam de nível (coordenar com a UI,
   fora do escopo deste agente). Publicar `service_jobs_unfunded` (ON) para a
   leitura da transição.
2. **`service_wage` do status** deixa de ser a folha diluída (0,024) e passa a
   ser o salário contratado (0,2095). O rótulo da UI e os números do 70× mudam;
   não comparar séries antigas com novas sem a nota de quebra.
3. **`service_payroll_full`** passa a ser a folha **financiada** (900 mil), não
   a folha cheia de 7,8 M (que era a soma dos postos não financiados); o
   `t16` passa a comparar a folha financiada com receita+caixa e as 2.587
   violações do USA desaparecem por construção (se sobrar violação, o funding
   está errado).
4. **Atraso de serviço (C1).** O passivo fictício acumulado (`atrasado=9,86 B`
   no log OFF de 10 d) é zerado na migração; o balanço (`arrears_service`,
   `arrears_receivable`) re-baselina. Publicar `service_arrears_cleared` no
   relatório de migração; não pagar o passivo antigo.
5. **Informalidade/ILO/UR.** O ILO de longo prazo é invariante (~29% no USA),
   mas `informality_rate`, `informality_force_share`, `truly_unemployed` e o UR
   do primeiro ano mudam; o gate de comida (D-101) pode ser sensível à renda
   dos 32,9 M separados (mesmo com a folha total conservada, a distribuição
   muda).
6. **Save/contrato.** Novos campos (`service_jobs_legacy_funded`,
   `service_jobs_unfunded`, `service_payroll_funded`, marcador da rampa),
   versão nova e migração; save antigo aplica o corte no primeiro tick ON, com
   a mesma fórmula. Round-trip ON deve comparar o dia seguinte ao load.
7. **Dados/constantes.** `sector_employment.json` ganha `services_share`;
   `rework.json` ganha a flag e a janela de transição; `kServiceShare = 0,30`
   sai do caminho do mundo (o fixture AGRIA/PORTUS mantém o comportamento
   atual, `world_mode=false`).
8. **Gates.** OFF byte-igual (flag nova false); ON 10/90/365 re-baselinam
   comida, ILO, UR, drift, falências e t16; o doc do 70× e as séries de
   `service_jobs`/`service_wage` são re-escritos com a nota de quebra.

### 10.6 Bordas

- **Nação/cidade sem dado ILO:** proxy de grupo/índice de renda, `no_data`
  explícito; nenhum valor por país inventado.
- **`S0 < Σ business.jobs`:** legado = 0, o livro formal vence; nunca negativo.
- **`w_contratado <= 0` ou `power = 0`:** `funded = 0`, sem divisão; o legado
  vai ao pool; só o livro formal pode ter atraso C1.
- **Caixa/receita negativos ou choque:** `funded = 0`, todo o legado ao pool;
  não criar posto negativo nem dívida do não financiado.
- **Dia 0 antes do primeiro tick:** não há split; o primeiro tick ON aplica o
  corte com a mesma fórmula; o status antes do tick mantém o valor salvo.
- **Save/load:** determinismo; o corte roda no primeiro tick após o load, não
  no load; comparar o dia seguinte no round-trip.
- **`informality_endogenous` OFF:** o pool separado não tem absorvedor; o UR
  salta e fica. A correção deve exigir R6c ON (ou declarar o choque); não
  rodar a correção com o absorvedor desligado por padrão.
- **`underemployment` ON:** a ordem é separação → pool → matriz R6d; o
  subempregado não entra duas vezes (D-R6d-3).
- **`services_demand` OFF:** sem semente/legado; a correção é ON-only e o pin
  OFF continua byte-igual.
- **Migração de save antigo:** limpar o atraso fictício; não pagar o passivo
  de 37 M; publicar o valor limpo.
- **Negativos/NaN:** todos os campos novos com `max(0, ...)` e guarda de
  divisão; `std::clamp` nos shares.

### 10.7 Decisões restantes (com recomendação)

1. **D-ESC-1 — velocidade da transição.** Imediata (o texto do pedido) vs rampa
   declarada de 12 meses alinhada ao R6c. **Recomendo a rampa de 12 meses**:
   a imediata produz UR 93% e ILO ~80% no dia 0; a rampa distribui o mesmo
   excedente e mantém o ILO/UR dentro de uma trajetória mensurável. Se o dono
   quiser o choque honesto, a imediata fica registrada como variante.
2. **D-ESC-2 — nível da semente.** `E0 = L × (1 − u_ILO)` (49,2 M no USA) vs
   `E_sim` consistente com a simulação (29,6 M). **Recomendo `E_sim` × share
   ILO**: a composição é dado, o nível não inventa um choque de 25%; o alvo
   formal da ILO vira meta de H6.
3. **D-ESC-3 — split formal/legado.** Não fabricar `service_jobs_formal` a
   partir do share formal da ILO; o formal é `Σ business.jobs`. **Recomendo
   manter o livro como a única fonte de formal** e usar o share ILO como alvo
   de criação de negócio (H6).
4. **D-ESC-4 — crédito da renda.** Pagar a folha financiada pela mistura dos
   postos financiados; não aplicar o `paid_ratio` global à folha de serviço.
   **Recomendo sim**; sem isso a diluição volta pela porta dos fundos.
5. **D-ESC-5 — atraso antigo.** Zerar o atraso fictício na migração vs manter
   com sunset. **Recomendo zerar** e publicar o valor; o passivo não tem lastro
   (não foi devido), e mantê-lo infla as famílias sem dinheiro.
6. **D-ESC-6 — contrato de status/UI.** `service_jobs` = formal + financiado;
   `service_jobs_unfunded`/`service_jobs_seed` como diagnóstico. **Recomendo**
   a mudança com nota de quebra e atualização da UI na mesma leva.
7. **D-ESC-7 — flag.** Nova `rework.services_legacy_funding` default **false**,
   sob `services_demand`, mantendo os pins ON atuais (55 k/37 M) reproduzíveis
   até o gate de 90 d; flipar só depois do gate.
8. **D-ESC-8 — medição da informalidade.** O estoque R6c é pool de transição,
   não emprego informal ILO. **Recomendo** publicar
   `informal_employment_share = stock/(formal+stock)` separado de
   `informality_force_share` e comparar com o ILO (13% proxy HIC); não usar o
   pool como a taxa ILO.
9. **D-ESC-9 — gate de comida.** Medir com a rampa e o R6c; se o gate falhar,
   a velocidade da transição ou o teto de funding é a alavanca, não calibrar
   contra o ILO.
10. **D-ESC-10 — sequência.** H1 (legado) → H2/H3 (preço/folha-alvo) → H4
    (envelope) → H6 (oferta) → H5 (comida/composição). A correção do legado
    sozinha não cria emprego formal; ela só para de esconder o desemprego.

### 10.8 Resposta curta: quanto a correção fecha do 70×

- **Diluição do salário:** 8,66× → 1× para o posto financiado. **Fecha 100%**
  desse sintoma (é o que a leva 1 passa a medir).
- **70× da demanda (680 mil implicados vs 49,7 M reais):** a correção é
  payroll-neutra, então **fecha 0× diretamente**. O único canal indireto é o
  elo 2 (serviço/consumo): 1,0–1,65×; na faixa central 1,3–1,5×, 73× vai para
  **49–56×**; no teto 1,65×, ~44×. Isso fecha **~25–40% do 70×** no melhor
  caso medido (e 0% se a propensão de serviço dos 4,3 M for a mesma média).
- **Gap de emprego formal de negócio (55 mil vs 49,7 M):** **0×**; o estoque de
  553 negócios não muda. Se o legado financiado (4,3 M) for contado como
  emprego pago, o gap ao alvo formal ILO do USA (43,2 M) cai de ~900× para
  ~10×, mas isso é **reclassificação** de legado pago, não criação de negócio
  formal. H6 é o único canal que fecha o gap de negócio.
- **Conclusão:** a correção é **necessária para a honestidade do livro** e para
  destravar a leitura do 5,0×/5,4×, mas **não é suficiente** para o 70×. O 70×
  é demanda + oferta; a correção do legado remove o sintoma (salário diluído),
  não a causa (envelope formal pequeno). A ordem recomendada continua a do §7,
  com a correção do legado como pré-requisito de H1/H3, não como substituto.

---

## 11. Dia 0 realista — desenho da leva 2 (decisão do dono; NÃO implementado)

> **Status:** desenho. Nenhuma regra, constante ou dado de jogo foi alterado.
> Base numérica: `escala_diag.json` (dia 90), sonda `escala_probe.gd --days=1`
> (`G:/opengs_tmp/r6/r6_day1.json`, 04/12/2026), ILOSTAT
> `EMP_TEMP_SEX_ECO_NB_A` (baixado em 04/12/2026: 44.676.830 bytes, SHA-256
> `7ee93c023443e913100bb1b766859c9c3ae7f0bab0149f3e78b50c69f993d1ea`),
> `labor_market_2026.json`, `informality.json`,
> `service_consumption_shares.json` e `services.json`. Todos os números de
> USA/NGA abaixo são **derivados** dessas fontes; as escolhas de calibração
> estão marcadas como escolha, não como dado.

### 11.0 A decisão e a relação com o §10

O §10 corrige o **legado**: mantém a folha, concentra o pagamento nos postos
financiados e manda o excedente ao pool. É a transição de um **save antigo**.

A decisão do dono para o mundo novo é outra: **o dia 0 nasce realista pelo
dado**. Emprego e salário de serviço vêm do ILO setorial; o circuito
monetário (folha → renda → gasto → receita) é re-baselinado para sustentar
esse emprego desde o tick 1. Não é uma correção de sintoma; é a **condição
inicial** do mundo ON.

As duas coisas coexistem:

| Caminho | Estado inicial | Regra |
|---|---|---|
| Jogo novo (`day0_realistic=true`) | emprego/salário/firmas do ILO; §11 | seed §11; investimento mantém daqui em diante |
| Save legado (`day0_realistic=false`) | 37,2 M de legado diluído | §10 (corte/rampa), sem re-seed |

**Não re-semear save antigo.** O save legado tem história, contratos e
estoques; re-semear seria retcon e quebraria a série de 365 d. A migração
legado → realista, se o dono quiser, é comando explícito com dry-run e
relatório, nunca o default. É a D-ESC-17.

### 11.1 DADO — pipeline ILO de emprego por setor

#### 11.1.1 Fonte, janela e seleção

- **Indicador:** ILOSTAT `EMP_TEMP_SEX_ECO_NB_A` — *Employment by sex and
  economic activity — ILO modelled estimates* (milhares de pessoas).
  API pública: `https://rplumber.ilo.org/data/indicator/?id=EMP_TEMP_SEX_ECO_NB_A&type=code&format=.csv&lang=en`.
- **Arquivo de controle (04/12/2026):** 44.676.830 bytes, SHA-256
  `7ee93c023443e913100bb1b766859c9c3ae7f0bab0149f3e78b50c69f993d1ea`.
  O builder fixa o SHA; um vintage novo é decisão explícita, não atualização
  silenciosa.
- **Seleção:** `sex = SEX_T`; `classif1` em `ECO_SECTOR_AGR`,
  `ECO_SECTOR_IND`, `ECO_SECTOR_SER` (e `ECO_SECTOR_TOTAL`,
  `ECO_SECTOR_NAG` para diagnóstico). **Ano mais recente por nação** em que
  os três setores existem; publicar `year`. Janela aceita: 2015–2025;
  `ok` para ano ≥ 2022, `stale` para 2015–2021, `proxy` para < 2015 ou
  ausência. Não interpolar a série no tempo.
- **Shares:** `share_s = sector_s / (agr + ind + ser)` para os três setores
  (fecham em 1 por construção). Publicar também `share_of_total = ser/total`
  e `not_classified = nag/total`; o seed usa o share fechado nos três setores.

#### 11.1.2 Cobertura observada (não estimada)

Rodando a seleção acima contra os 179 ids do jogo:

| Recorte | Nações | Leitura |
|---|---:|---|
| Série completa em qualquer ano | **170/179** | cobertura bruta do indicador |
| `year >= 2015` (usável no seed) | **156/179** | 135 com `year >= 2022`; 21 `stale` |
| Proxy declarado | **23/179** | inclui CHN (último ano completo = 2000) |
| `no_data` | **9/179** | CAF, DMA, ERI, KNA, LBY, PRK, SAH, TKM, XKX |

O número "~170+/179" do pedido é a **cobertura bruta**. O seed não usa 14
séries anteriores a 2015 como se fossem 2026: elas entram em `stale`/`proxy`.
O caso CHN é o mais grave — a ILOSTAT só publica agricultura + "não
classificado" para a China depois de 2000; usar 63,7% de agricultura como
2026 seria inventar. CHN vai para o proxy UMC, declarado.

#### 11.1.3 Proxy por grupo de renda — derivado do próprio dado

Nação `proxy` (ou `stale` < 2015) recebe a **mediana das shares observadas do
mesmo grupo de renda**, calculada da própria amostra `ok` do indicador:

- grupo de renda: `income_group_by_nation` do `labor_market_2026.json`
  (mesma classificação do Banco Mundial já usada em D3; não criar segunda
  tabela);
- `proxy.method = "group_median"`, `group_n`, `group_years`;
- grupo com menos de 5 observações: mediana global, `method="global_median"`;
- `proxy_parent` (SOL) usa o país-mãe (SOM), declarado;
- `INX`/sem grupo: mediana geral do ICP/ILO, declarada;
- **nunca** um valor por país inventado, nem média regional no lugar de dado.

#### 11.1.4 Builder e contrato do arquivo

- **Script:** `tools/data_pipeline/build_sector_employment.py`
  (mesmo padrão de `build_labor_market.py`: `common.py`,
  `nation_codes.py`, `--check`, `--cache`, `_sources.json`, SHA pin).
- **Saída:** `data/definitions/economy/sector_employment_2026.json`
  (arquivo **novo**; o `sector_employment.json` v1 continua intocado no OFF).
- **Cache:** `G:/opengs_tmp/r6/ilo_sector` (respeita `OPENGS_TMP`).
- **Schema mínimo por nação:**
  `{agri, industry, services, share_of_total, not_classified, year, status,
  method, group, group_n, source, confidence}` e, no topo, `coverage`,
  `income_group_by_nation`, `proxy`, `sources[]`, `anchor_check`.
- **`anchor_check`:** comparar USA/NGA/IND/BRA/DEU com as âncoras v1
  (0,015/0,19/0,795 etc.); **só relatar**, nunca sobrescrever. Já se sabe que
  NGA muda de 0,53 para 0,4983 de serviço e 0,12 para 0,1618 de indústria.
- **Validador:** `validate_data_pipeline.py` ganha `sector_employment_2026`:
  shares somam 1 ±1e-6; nenhum negativo; `ok` com `year >= 2022`; `stale`
  2015–2021; `proxy` com `group_n`; SHA 64 hex; cobertura declarada.
- **Falha explícita:** se o arquivo não existir no caminho ON, o seed recusa
  com `status=no_data`; **não** volta silenciosamente para `kServiceShare =
  0,30`.

### 11.2 PONTO FIXO — a álgebra do dia 0

#### 11.2.1 Variáveis e a escolha do nível

Para cada nação/cidade, no seed:

```
L        = força de trabalho (R5d)
u_ILO    = taxa ILO (labor_market_2026.json)
E0       = L × (1 − u_ILO)                    # emprego ILO
s,i,a    = shares ILO (serviços/indústria/agricultura)
S        = s × E0                              # emprego de serviço (total)
I,A      = i × E0, a × E0                     # contas de emprego dos outros setores
w_s      = salário do estrato por posto preenchido
P        = S × w_s                             # folha de serviço
P_ind    = I × w_ind                           # seed: w_ind = w_s (teto)
P_agro   = A × w_agro                          # seed: w_agro = w_s (teto)
P_informal = informal_employment × w_informal  # split declarada (D-ESC-18)
h        = folha / receita de serviço           # 0,48–0,69; seed usa 0,69
R        = P / h                               # receita de serviço necessária
φ        = fração das famílias na receita       # 0,45–0,55; seed usa 0,45
H        = φ × R                               # gasto das famílias em serviço
σ        = serviço / consumo (ICP)
C        = max(H / σ, H + comida + aluguel + bens)
           # o piso com a comida evita um consumo "consistente" que não
           # paga a cesta; o H/σ é o alvo do envelope
Y        = P + P_ind + P_agro + P_informal + capital + externo
```

> **Leitura das tabelas:** `P_ind`, `P_agro` e `Y` usam o salário formal em
> todo o emprego (teto). A split formal/informal (D-ESC-18) reduz a folha
> total em 5–30% (NGA ~27%) e **não** muda a conclusão `C ≤ Y`; a
> implementação usa a split. A diferença para o §10.3 (`S0 ≈ 29,6 M`) é
> deliberada: o §10.3 mantinha o nível da simulação para não criar choque no
> **save legado**; o §11 usa o nível ILO no **mundo novo**.

**Decisão de nível (D-ESC-11):** usar `E0 = L × (1 − u_ILO)`, não `L`
literal. A leitura literal "share × força" faria os três setores somarem a
força inteira e o desemprego do dia 0 ser zero, falhando o gate R5d. As
shares da ILOSTAT são shares **do emprego**; aplicá-las ao emprego é a única
leitura que preserva `u_ILO`. O texto do dono ("share_ILO × força") fica
atendido na composição; o nível é o emprego.

**Decisão de salário (D-ESC-12):** `w_s` é o salário do estrato que o jogo
já mede (`service_wage_market_per_job`), não um número novo. No dia 1 ele é
transiente (USA 0,4075); no dia 90 converge para 0,2095 (USA) e 0,0936
(NGA). O seed usa o valor **convergido** e o declara; o transiente não vira
dado. A ILOSTAT setorial usada aqui é **emprego**; ela não traz uma série de
salário setorial no mesmo arquivo. Um pipeline de *earnings* da ILOSTAT
(`EAR_...`, cobertura/ano diferentes) seria um dado novo, fora desta leva;
o "salário do estrato" do pedido é o que o jogo já paga, não uma inferência
do emprego.

#### 11.2.2 USA — o ponto fixo fecha com o preço atual

| Variável | Valor | Origem |
|---|---:|---|
| L / u_ILO / E0 | 64,57 M / 4,282% / **61,81 M** | R5d + `labor_market_2026` |
| s / i / a | 79,48% / 19,00% / 1,52% | ILO 2025 |
| S (serviço) / I / A | **49,13 M** / 11,74 M / 0,94 M | s×E0 etc. |
| w_s | **0,2095** | dia 90 convergido |
| P (folha) | **10,29 M/dia** | S×w_s |
| h / R | 0,69 / **14,92 M/dia** | h medido no jogo |
| φ / H | 0,45 / **6,71 M/dia** | φ na banda real |
| σ / C | 0,6063 / **11,07 M/dia** | ICP `share_total` |
| P_ind+P_agro / informal | 2,66 M / 0,216 M | ILO × w_s + R6c |
| capital / externo / **Y** | 0,639 M / 1,578 M / **15,38 M** | dia 90 |
| C/Y | **72,0%** |  |
| receita por posto / w_s | **0,3037 / 0,2095** | h = 69,0% |
| não-famílias (55% R) | **8,21 M/dia** | (1−φ)R |
| não-famílias hoje | 0,026 M/dia | B2B+gov+export dia 90 |
| gap do pool não-famílias | **319×** | o resíduo principal |
| comida / C | **14,1%** | dentro de 10–15% |
| serviço / C | **60,6%** | no topo da banda ICP |
| S vs serviço atual | 39,44 M → **49,13 M (+24,6%)** | seed kServiceShare |
| firmas (28,5 postos/firma) | **1,72 M** vs 467 | ver §11.3 |
| W (um dia de folha) | **10,29 M**; caixa atual 0,90 M | transferência 9,40 M = 12,4% da poupança |

O elo 1 do §4.1 fica:

```
renda por trabalhador = Y/E0 = 15,38/61,81 = 0,2489
receita por posto    = 0,3037
razão                = 0,819   (real ≈ 0,87)  → fator 1,06×, não 5,0×
```

**O preço do serviço não precisa mudar para o USA.** A receita por posto que
o jogo já mede (0,302–0,304) financia o salário contratado a h = 0,69, que é
exatamente o topo da faixa medida (48–69%). O que faltava era o **nível do
emprego e da renda**, não o preço relativo.

#### 11.2.3 NGA — fecha o serviço, mas a comida e a informalidade mandam

| Variável | Valor | Origem |
|---|---:|---|
| L / u_ILO / E0 | 19,78 M / 3,886% / **19,01 M** | R5d + `labor_market_2026` |
| s / i / a | 49,83% / 16,18% / 33,99% | ILO 2025 |
| S / I / A | **9,47 M** / 3,08 M / 6,46 M | s×E0 etc. |
| w_s | **0,09356** | dia 90 convergido |
| P / h / R | **0,886 M** / 0,69 / **1,284 M** | S×w_s / h |
| φ / H | 0,45 / **0,578 M** |  |
| σ / C | 0,5340 / **1,20 M** | C mínimo com a comida atual; o C só-serviço é 1,08 M |
| P_ind+P_agro / informal | 0,892 M / 0,170 M | teto (salário formal em todo o emprego) |
| não-trabalho / **Y** | 0,246 M / **2,195 M** | dia 90; teto pelo salário formal |
| C/Y | **54,7%** | 1,20/2,195 |
| receita por posto / w_s | 0,1356 / 0,0936 | h = 69,0% |
| não-famílias (55% R) | **0,706 M** | (1−φ)R |
| não-famílias hoje | 0,00065 M (dia 90; 0,013 M no dia 1) | gap **1.088×** (53× no dia 1) |
| comida / Y | **28,4%** (se a comida atual fica) | ICP 17,7% |
| comida / C | **51,9%** | 0,624/1,20 |
| serviço / C | **48,1%** | o envelope pede 53,4%; a comida sobe o C |
| S vs atual | 14,27 M posted → **9,47 M (−33,6%)**; filled 9,58 M → 9,47 M (−1,1%) | o seed 0,30 é alto demais |
| firmas | **332 mil** vs 269 | formal-only: ~23 mil |
| W / caixa atual | 0,886 M / 2,322 M | **sem transferência** |

O NGA é o caso difícil, por três razões:

1. **Informalidade 93,15%.** A tabela acima usa o salário formal em todo o
   `S`; isso é o **teto**. Com a split formal/informal (D-ESC-18), a folha
   formal de serviço cai para ~0,65 M e a firma formal para ~23 mil; o
   serviço informal (own-account) é a maior parte. O gate de informalidade é
   a taxa total, não a divisão setorial (que não existe no dado).
2. **Comida.** Mesmo com Y 4× maior, a comida atual (0,624 M/dia) é 28,4% da
   renda e 51,9% do consumo mínimo de 1,20 M/dia (que já inclui a comida; o
   C só-serviço seria 1,08 M). O ICP (17,7%) não fecha sem re-ancorar
   preço/necessidade de comida (H5) em ~1,4–2,3×. O "94% comida" cai por
   construção, mas não chega a 17,7% sem H5.
3. **Governo.** O `share_total` do ICP inclui provisão pública de saúde e
   educação (27,9 p.p. no NGA). O jogo não modela esse gasto no
   `pop.service_spend`; o gate doméstico deve usar o **piso**
   `share_total_household_hfce` (21,1%), e o gate total só fecha com a
   compra pública real.

O elo 1 do NGA: `Y/E0 = 2,195/19,01 = 0,1155`; `receita/posto = 0,1356`;
razão **0,852** (real 0,87) → **1,02×** no **teto formal**. Com a split
informal (93% do emprego a um salário informal declarado, ex. 0,7× o formal),
`Y/E0` cai ~27% e a razão vai a ~0,61 → **~1,43×**. O NGA é o caso sensível
ao salário informal; o USA (13% proxy) fica em 1,06–1,14×.

#### 11.2.4 Onde o ponto fixo não fecha — e o que re-ancora

Em ordem de **menor violência**:

1. **Pool não-famílias (B2B + governo + exportação).** É o resíduo
   dominante: 8,21 M/dia no USA e 0,706 M/dia no NGA, contra 0,026 M/dia
   (USA, dia 90) e 0,00065 M/dia (NGA, dia 90; 0,013 M no dia 1) hoje —
   **319×/1.088×** (NGA 53× no dia 1). O caminho menos violento é **H4**:
   re-ancorar a compra
   intermediária de serviços no `opex`/receita das firmas à share real de
   insumo-serviço (e o governo a um alvo COFOG). É transferência, não moeda
   nova; o gate tem de provar que o caixa/receita das firmas sustenta o
   pool. Se não sustentar, a alternativa é φ → 0,90 (famílias pagam quase
   tudo), o que exige renda 6× e **não fecha** a identidade — rejeitada.
2. **Estoque de firmas.** 1,72 M (USA) / 332 mil (NGA) contra 467/269. É o
   que mata o gargalo de oferta 9,4×. O capital é **real** (capacidade), não
   dinheiro; o `capital_left` sai do `service_cash` existente (soma
   conservada). O risco é de performance (ver §11.7); a alternativa é um
   número representativo de firmas com `jobs` agregados, mantendo a
   receita/firma plausível.
3. **Capital de giro (W).** Um dia de folha. USA precisa de 9,40 M tirados
   da poupança (12,4% dela) para o `service_cash`; o total de dinheiro não
   muda. O NGA já tem caixa (2,32 M > 0,886 M). Sem essa transferência, o
   primeiro tick paga só o caixa e o resto vira atraso C1 — o circuito
   começa atrasado, não diluído. A transferência é a recomendação; o atraso
   é a variante declarada.
4. **Comida (NGA).** 28,4% da renda / 51,9% do consumo mínimo (1,20 M)
   contra 17,7% real. Re-ancorar `kNeedPerCapita`/preço da comida (H5) em
   1,4–2,3×, ou aceitar uma banda LMC/LIC maior. É o gate D-101; não
   calibrar o serviço contra a comida.
5. **Informalidade/firmeza do split.** O dado dá a taxa total (USA proxy
   HIC 13%, NGA 93,15%), não a divisão por setor. O seed precisa de uma
   alocação declarada (informal_service = share_serviço × emprego informal)
   e de uma contabilidade única (`service_jobs` total; `formal` e
   `informal_service` separados). Sem isso, o `service_jobs` de 14,27 M do
   NGA continua contando informal e formal ao mesmo tempo.
6. **Escala nominal / velocidade.** Y = 15,38 M (USA) é 4,6× o disponível
   atual; R = 14,92 M é 2,1× o PIB diário bruto. O estoque de dinheiro não
   muda; o fluxo sobe por **velocidade** (poupança ociosa de 76 M ≈ 5× a
   renda diária nova). O PIB bruto do jogo inclui receita de serviço e não é
   valor adicionado; não usá-lo como teto. O limite real é a oferta física
   de comida/bens, não o numerário.
7. **Preço do serviço.** Não re-ancorar no seed. h = 0,69 com o preço atual.
   Se o dono quiser h = 0,55, o preço por posto tem de subir ~25% (ou o
   salário cair ~20%) — mais violento que manter h = 0,69.

### 11.3 NEGÓCIOS — o estoque de firmas do dia 0

- `jobs_per_firm = min_capacity × jobs_per_unit` (de `services.json`): a
  faixa dos 20 setores é 18–45 postos; a média ponderada é **28,5**.
- `firms = S_filled / jobs_per_firm`: USA **1,72 M** (49,13/28,5), NGA
  **332 mil** (9,47/28,5); no NGA formal-only (após a split de
  informalidade) ~23 mil.
- Receita/firma: USA 14,92/1,72 = **8,65 XGS/dia**; NGA 1,284/0,332 =
  **3,87 XGS/dia**; receita/posto 0,3037/0,1356; h = 69%. É uma receita por
  firma plausível para o porte (28,5 postos), não os 13 mil/firma que o
  livro atual implica ao dividir a receita bruta por 467 firmas.
- **Seed:** por cidade, alocar as firmas por peso de população/demanda;
  `capacity = min_capacity`; `jobs = capacity × jobs_per_unit`;
  `capital_left = service_cash existente rateado` (soma **igual**, nada
  impresso); `seeded_historical = true`. O `service_cash` é o caixa
  agregado; os sub-saldos das firmas somam o mesmo total.
- **Investimento:** `investment_endogenous` mantém o estoque do dia 1 em
  diante (entrada/saída, depreciação, margem). O seed é condição inicial,
  não subsídio permanente. Gate: `served/demand ≥ 0,95` no dia 0 e ≥ 0,90
  em 365 d; `service_businesses` não colapsa.
- **Performance:** 1,72 M de `ServiceBusiness` é 3.700× o livro atual e
  pode estourar memória/save/tick. A implementação pode usar um número
  representativo (ex.: 100 mil firmas com `jobs` agregados) desde que
  `receita/firma`, `jobs/firma` e a capacidade total sejam preservados. A
  decisão de contagem é de engenharia (D-ESC-16); o gate é a razão, não o
  número bruto.

### 11.4 CONSERVAÇÃO — estoques de dinheiro e identidade dia 0/dia 1

**Estoques totais:** `money_total` do dia 0 **inalterado**. A única mudança
de **composição** é a transferência de capital de giro:

```
service_cash += W
pop.savings  -= W        (USA: 9,40 M; NGA: 0)
Σ = 0                    (transferência, não emissão)
```

Com o R1a ligado, a transferência entra no sub-saldo **`service_sub`** e sai
da poupança; o invariante `firm_sub + service_sub == private_cash` continua
valendo. O total de dinheiro não muda; muda a composição. Se o dono exigir
**cada saldo individualmente** inalterado (leitura estrita de "estoques
inalterados"), a variante é não transferir e começar com um dia de atraso
C1; o circuito começa atrasado, não diluído. A recomendação é a
transferência, declarada.

Se `W > poupança acima da reserva de comida`, `W` é capado e o restante vira
atraso C1; nunca se imprime.

**Identidade do dia 1:**

```
P        = S_filled × w_s
R_day1   = H + B2B + gov + export
W_end    = W − P + R_day1 − insumos − impostos
arrears  = max(0, P − (W + receita_ontem)) = 0   (com W = P)
Y        = P + P_ind + P_agro + P_informal + capital + externo
C        = max(H / σ, H + comida + aluguel + bens)  ≤  Y
poupança = Y − C
```

- O pagamento é integral a `P − arrears` postos; o não financiado é
  **atraso** (C1), não diluição. Com W = P e o pool não-famílias real,
  `arrears = 0` no dia 1.
- Todo fluxo é transferência entre famílias, firmas, serviço, tesouro e
  exterior; a soma `money_total` no início e no fim do tick é igual. O
  invariante existente (`phase_invariants`) é o teste.
- **Dia 0 antes do primeiro tick:** o status mostra emprego/firmas/caixa
  semeados; não há folha paga. O primeiro tick paga de W. O save grava
  `day0_seeded=true`; o load **não** re-semeia.
- **Prova exigida:** dia 0 e dia 1 com `money_total` igual, `t16 = 0`,
  `arrears = 0`, `service_cash ≥ 0`; dia 90/365 com o mesmo invariante e a
  trajetória de 365 d.

### 11.5 OFF, flag e save

- **Flag nova:** `rework.day0_realistic` (bool, default **false**), sob
  `services_demand`. Só vale com `services_demand=true`,
  `informality_endogenous=true` e `investment_endogenous=true`; qualquer
  outra combinação é config inválida (flag tratada como false e motivo no
  log/status). **Recomendo a flag explícita**, não amarrar só ao combo
  b+c+d+invest: o flip é conjunto, mas o seed precisa de pin próprio para
  reproduzir o dia 0 e para o save saber se o mundo é realista.
- **OFF byte-igual:** o arquivo `sector_employment_2026.json` não é lido;
  `kServiceShare = 0,30` e `kServiceWage = 0,15` continuam no caminho OFF;
  nenhum campo novo no status/save; o pin de 10 d (trajetória/digest) não
  muda.
- **Save:** o `day0_realistic` é **só para jogo novo**. O save novo ganha
  `day0_realistic: true`, `day0_seed: {ilo_file, ilo_sha, year_by_nation,
  coverage, w_s, h, phi, firms, working_capital}` e `day0_seeded_day: 0`.
  O save legado fica `false` e segue o §10 (corte/rampa), sem re-seed. Uma
  migração legado → realista é comando explícito com dry-run e relatório;
  não é default. Justificativa: re-semear um save com 37 M de legado,
  contratos e 365 d de série é retcon; o dia 0 realista é a condição inicial
  do mundo novo, não uma edição do passado.
- **Contrato/status (quebra declarada):** novos campos
  `service_jobs_seed`, `service_jobs_ilo_target`, `service_jobs_formal`,
  `service_jobs_informal`, `service_firms_seed`, `service_working_capital`,
  `service_revenue_mix` (famílias/B2B/governo/exportação),
  `day0_realistic`; `service_wage` passa a ser o salário contratado `w_s`,
  com `service_wage_paid` separado. A UI e as séries antigas mudam; coordenar
  com `qa-docs`/UI fora deste agente.

### 11.6 GATES do flip

| Gate | Dia 0 | 90/365 d | Fonte |
|---|---|---|---|
| `unemployment_ilo` na banda R5d | ±2 p.p. do ILO por nação; global em [3,27; 8,22]% | mesma banda | `labor_market_2026` + R5d |
| Informalidade total | ±5 p.p. de `informality.json` (USA proxy HIC 13%; NGA 93,15%) | ±5 p.p. | `informality.json` |
| Serviço / consumo | dentro de [`share_total_household_hfce`, `share_total`] | ±5 p.p. da banda | ICP 2021 |
| Emprego em serviço | ±3 p.p. do share ILO | ±5 p.p. | ILO setorial |
| h (folha/receita) | 0,48–0,69 (seed 0,69) | 0,48–0,69 | livro do setor |
| φ (famílias/receita) | 0,45–0,55 (seed 0,45) | 0,45–0,55 | mix do setor |
| Pool não-famílias | financiado, sem arrears | idem | B2B/gov/export |
| `served/demand` | ≥ 0,95 | ≥ 0,90 | oferta |
| `service_businesses` | ±10% do seed em 30 d | não colapsa em 365 d | seed/invest |
| `t16` | 0 | 0 | livro |
| `money_total` | invariante | invariante | `phase_invariants` |
| Comida (D-101) | 0/179 | 0/179 | gate de comida |
| Drift | — | gate existente | harness |
| Save round-trip | dia+1 igual | dia+1 igual | save/load |
| OFF 10 d | byte-igual | — | pin |

O gate de emprego em serviço mede
`(service_jobs_formal + informal_service) / employed_total`, não
`service_jobs / E0`; o `service_jobs` publicado passa a ser o total. O gate
de serviço/consumo usa **duas** leituras: a doméstica
(`pop.service_spend / household_total_spend`) contra o piso
`share_total_household_hfce` e a total (serviço privado + governo) contra
`share_total`. O USA fica no topo da banda (60,6%); o NGA fica em 48,1%,
dentro de [21,1; 53,4] — o topo 53,4% só fecha com a compra pública real,
declarado, não escondido.

### 11.7 O que re-baselina, bordas e riscos

**Re-baselina:**

1. `service_jobs` = total ILO; `service_jobs_formal` = total − informal;
   `service_jobs_legacy = 0` no mundo novo; `service_jobs_unfunded = 0` (ou
   o resíduo se W < P).
2. `service_wage` = `w_s`; `service_wage_paid` separado;
   `service_payroll_full`/`service_wage_bill` = P.
3. `service_businesses` = 1,72 M/332 mil; `service_revenue`, `demand_money`,
   mix de receita; `opex_revenue` (B2B), `service_government_revenue`,
   `service_export_revenue`.
4. `wage_income`, `disposable`, `household_total_spend`, `food_spend`,
   `service_spend`, `savings`; a poupança cai W no USA; a distribuição por
   estrato muda.
5. `unemployed`, `unemployment_ilo`, `informality`, `truly_unemployed`; o UR
   do dia 0 é o ILO (4,28%/3,89%), não 38,9%/51,3%.
6. `gdp_daily`/`service_share_gdp` (bruto, não valor adicionado); as séries
   de UI/status quebram.
7. `service_cash` (composição) e a transferência de W; `money_total` igual.
8. `sector_employment_2026.json`, flag no `rework.json`, schema/versão do
   save, gates e este doc.

**Bordas:**

- **NGA 93,15% informal:** o serviço formal é pequeno; a tabela agregada é
  teto. Semear o pool informal pela taxa total; firmas formais =
  `S_formal/28,5` (~23 mil), não `S_total/28,5`.
- **CHN:** último ano completo = 2000 → proxy UMC; não usar 63,7% de
  agricultura como 2026.
- **SAH/XKX:** `proxy_parent`/`no_data`; nenhum valor por país inventado.
- **City-states / nações de uma cidade (SGP, HKG, e cidades-âncora):** o
  share é o nacional; a cidade não ganha uma estrutura setorial própria sem
  dado. Se a nação tem várias cidades, o share é rateado pela população de
  simulação; se tem uma, ela recebe o total. Não inventar uma "cidade
  financeira" com 90% de serviço.
- **USA informal missing:** proxy HIC 13%; a âncora v1 0,06 não é dado; o
  gate usa o proxy.
- **`S0 < Σ business.jobs`:** o formal vence; legado 0; nunca negativo.
- **`w_s ≤ 0`, `h ≤ 0`, `φ ≤ 0`, `σ ≤ 0`:** guarda; seed recusa com status
  claro; nenhuma divisão.
- **`W > poupança acima da comida`:** capa W; o resto é atraso C1; não
  imprime.
- **`service_cash` negativo/NaN:** clamp e invariante.
- **Save/load:** não re-semeia; round-trip dia+1.
- **Save legado:** §10; sem re-seed; migração explícita.
- **`investment_endogenous` OFF:** o seed ainda nasce, mas não se mantém;
  o gate avisa; não flipar sem invest.
- **`informality_endogenous` OFF:** sem pool informal; o gate falha; não
  flipar o combo.
- **Comida:** NGA/USA; H5; não calibrar o serviço contra a comida.
- **Vintage ILO:** SHA pinado; um arquivo novo é decisão, não update
  silencioso.

**Riscos:**

- O re-âncora B2B é o maior: se não for real, o ponto fixo é ficção
  contábil (receita sem comprador). O gate tem de provar caixa/receita das
  firmas.
- O estoque de 1,72 M de firmas é um choque de performance/save; usar
  contagem representativa se necessário, preservando receita/firma e
  capacidade.
- O seed de 365 d pode voltar ao equilíbrio diluído se o investimento não
  mantiver as firmas e o B2B não pagar; o gate de 365 d é a prova.
- A comida do NGA é o gate mais sensível; H5 pode mexer em fome/mortalidade
  e no D-101.
- A mudança de contrato (`service_jobs` total, `service_wage` contratado)
  quebra séries e UI; exige nota de quebra e revisão do `qa-docs`.

### 11.8 Decisões numeradas (com recomendação)

1. **D-ESC-11 — nível do emprego.** `E0 = L × (1 − u_ILO)`; shares ILO
   aplicadas ao emprego. **Recomendo**; a leitura literal `share × L` zera o
   desemprego e falha o R5d.
2. **D-ESC-12 — dado setorial.** Arquivo novo
   `sector_employment_2026.json` com `EMP_TEMP_SEX_ECO_NB_A`; 170/179
   brutos, 156 usáveis, 23 proxy; CHN proxy UMC. **Recomendo**; o v1 fica
   intocado no OFF.
3. **D-ESC-13 — calibração do ponto fixo.** h = 0,69, φ = 0,45, σ = ICP
   `share_total`; preço do serviço **não** muda. **Recomendo**; h = 0,55
   exigiria +25% de preço ou −20% de salário.
4. **D-ESC-14 — capital de giro.** W = um dia de folha, transferido da
   poupança para `service_cash`; `money_total` igual. USA 9,40 M (12,4% da
   poupança); NGA 0. **Recomendo**; a variante é o primeiro dia em C1.
5. **D-ESC-15 — pool não-famílias.** Re-ancorar B2B/governo/exportação para
   55% da receita via insumo-serviço real/COFOG (H4); é o resíduo
   319×/1.088× (NGA 53× no dia 1). **Recomendo antes do flip**; sem H4,
   φ = 0,9 e renda 6× (rejeitado).
6. **D-ESC-16 — estoque de firmas.** Semear `S/28,5` (1,72 M/332 mil) ou
   uma contagem representativa com jobs agregados; capacidade = min; capital
   do caixa existente (soma igual); investimento mantém. **Recomendo** o
   número plausível com teto de performance declarado; o gate é
   receita/firma.
7. **D-ESC-17 — flag e save.** `rework.day0_realistic` default false, ON só
   com o combo b+c+d+invest; mundo novo apenas; save legado no §10; sem
   re-seed. **Recomendo**.
8. **D-ESC-18 — informalidade.** Semear o pool total por `informality.json`
   (USA proxy HIC 13%, NGA 93,15%); serviço formal = total − informal
   (alocação declarada); gate é a taxa total, não a divisão setorial.
   **Recomendo**; a divisão por setor é escolha de modelo, não dado.
9. **D-ESC-19 — contabilidade do emprego.** `service_jobs` passa a ser
   total (formal + informal); `service_jobs_formal` e `informal_service`
   separados; `legacy = 0` no mundo novo; save/UI com nota de quebra.
   **Recomendo** com versão nova; o save legado mantém a semântica antiga.
10. **D-ESC-20 — gate e rollback.** Flip só depois dos gates dia 0/dia
    1/90/365; se B2B ou comida falharem, desligar a flag (não re-calibrar o
    dado); OFF pin preservado. **Recomendo**.

#### 11.8.1 Fecho da leva 4 — dia 0 medido, memória e RT (05/12/2026)

**Status: IMPLEMENTADO atrás de `rework.day0_realistic` (default false); sem
flip e sem merge** (HEAD `de2fd9b0`; commits `b7555afc`, `0485846c`,
`881555ab`). A validação final roda com o combo
`day0_realistic + b+c+d + invest(serviços+indústria) + service_tail_aggregate`.
Fonte medida: `G:/opengs_tmp/r6/escala_diet_val_day0.json` (probe
`tools/day0_probe_test.gd --days=1`); fonte do desenho: §11.2.2 (USA) e
§11.2.3 (NGA).

##### Dia 0 medido × desenho

| Variável | USA desenho | USA medido | NGA desenho | NGA medido |
|---|---:|---:|---:|---:|
| L | 64,57 M | **64.565.922** (−0,006%) | 19,78 M | **19.775.490** (−0,023%) |
| u_ILO | 4,282% | **4,282%** (via `u_formal×(1−inf)`) | 3,886% | **3,886%** (idem) |
| E0 = L(1−u_ILO) | 61,81 M | **61.801.209** | 19,01 M | **19.007.014** |
| S (serviço) | 49,13 M | **49.120.405** (−0,020%) | 9,47 M | **9.471.290** (+0,014%) |
| S formal / informal | (split) | **42.734.752 / 6.385.653** (13,000%) | (split) | **648.783 / 8.822.507** (93,150%) |
| w_s | 0,2095 | **0,209523** | 0,09356 | **0,0935638** |
| P (folha formal) | 10,29 M (teto) | **8,954 M** | 0,886 M (teto) | **0,0607 M** |
| R = P/h | 14,92 M | **12,977 M** | 1,284 M | **0,0880 M** |
| H = φR | 6,71 M | **5,840 M** | 0,578 M | **0,0396 M** |
| pool 0,55R | 8,21 M | **7,137 M** | 0,706 M | **0,0484 M** |
| firmas (S_formal/28,5) | 1,72 M | **1.499.465** | 332 mil | **22.764** |
| `pop.employed` (formal) | — | **61.388.091** | — | **8.556.869** |

- Os campos comparáveis (L, S, w_s) ficam dentro do arredondamento do desenho
  (≤0,023%); a validação registra **PASS** (§12.12).
- A folha implementada é **formal × w_s** (D-ESC-18), não S × w_s (teto da
  tabela). USA fica em 87% do teto; NGA em 6,9%, porque 93,15% do serviço é
  informal.
- A receita do dia 0 é o **pool H4** (0,55R): USA 7,137 M; NGA 0,0484 M. A
  parte das famílias (H) não é receita semeada; vem do gasto.
- Com `service_tail_aggregate=1` o teto de 6.000 firmas/cidade do OFF é
  levantado: as firmas publicadas são a contagem estatística `S_formal/28,5`
  (USA 1.499.465; NGA 22.764), sem um objeto por firma.

> **Nota (QA, 05/12/2026):** esta tabela foi medida **antes** do C-H4-DENOM
> (`c361da91`, leva A); depois dele W/R/H4 usam a base total da folha — W
> 8,95 → **10,29 M** (EUA) e 0,061 → 0,886 M (NGA), H4 7,135 → 8,21 M (§14.8).
> Os valores de P/R/H acima não são o estado atual do seed.

##### Memória (guarda de 6 GB)

| Fase | Working set | Firmas (contagem estatística) |
|---|---:|---:|
| P0 definições | 409,0 MB | 0 |
| P1 prédios resolvidos | 569,9 MB | 0 |
| P2 `initialize_world` | 640,2 MB | 12.608 |
| **P3 `apply_day0_realistic`** | **680,1 MB** | **12.156.875** |
| P4 mundo completo | 728,4 MB | 12.156.875 |

- Pico do guard por fase: **mem 0,69 GB; dia 0 0,66 GB; RT 1,44 GB** — todos
  muito abaixo do teto de 6 GB e do orçamento de 4–6 GB do §12.0.
- O pico do alocador Godot no P4 é 602,3 MB; o working set de 728,4 MB inclui
  código/estruturas do processo.
- 12.156.875 é `Σ aggregate.count` (contagem estatística cidade×setor), não
  objetos por firma; a dieta substituiu a cauda por agregados.

##### Round-trip (31 = 30+1, dois processos)

- `straight` e `split` com **os mesmos digests**: save `5a96f6b5…` e status
  `2f49d16b…`; `load_diff` vazio; `failures` vazio.
- Save de **49.633.114 B (49,63 MB)**; indústria de investimento **861**
  plantas / **173.995** B no arquivo.
- O RT não segura dois mundos: o `split` libera o primeiro `EconomySim` antes
  de restaurar o segundo (transporte binário, §12.11).

##### Achado NGA — `employed`/`unemployment_rate` são o contador FORMAL

No dia 0 o probe publica NGA `employed = 8,56 M` e
`unemployment_rate = 56,73%`, contra o desenho E0 = 19,01 M e u_ILO = 3,886%.
**Não é bug do seed; é semântica de campo.** O seed
(`sim/day0_realistic.cpp:253-260`, D-ESC-18/19) grava
`pop.unemployed = (u_ILO × L)/(1 − informal)` e
`pop.employed = L − pop.unemployed`; a métrica ILO é derivada por
`unemployment_ilo_rate` (`sim/employment.h:60-80`):
`u_ILO = u_formal × (1 − informal_share)`.

- NGA: `0,567299 × (1 − 0,93150) = 0,03886` = u_ILO 3,886%.
- USA: `0,049218 × (1 − 0,13000) = 0,04282` = u_ILO 4,282%.
- E0 ILO = `pop.employed + pop.unemployed × informal` = 19.007.014 (NGA) /
  61.801.209 (USA); ele é semeado em S/I/A, não em `pop.employed`.

Os absorvidos pela informalidade ficam de propósito no contador formal
(`pop.unemployed`) e são representados em `service_jobs_informal`. O probe
agrega só `pop.unemployed/labor_force` como `unemployment_rate` e **não
publica** `unemployment_ilo`; por isso o campo cru parece 56,7% contra os
3,886% do desenho. Para comparar com o §11.2, use S/E0/w_s ou derive
`u_ILO = u_formal × (1 − informal)`. **Nada a consertar no seed nesta leva**;
fica como item de QA/leitura publicar `unemployment_ilo` e `informal_share` no
probe do dia 0 (não muda regra).

### 11.9 Resposta curta: quanto o dia 0 realista fecha do 70×

- **Os quatro elos, com o seed realista (USA/NGA):**

| Elo | Jogo hoje | Seed §11 | Real | Fator residual |
|---|---:|---:|---:|---:|
| Renda por trabalhador ÷ receita por posto | 0,173 | **0,819 / 0,852 (teto)** | 0,87 | **1,06× / 1,02× (NGA split ~1,43×)** |
| Serviço ÷ consumo | 0,120 | **0,606 / 0,534 (alvo); 0,481 (NGA realizado)** | 0,65 | **1,07× / 1,22–1,35×** |
| 1 + B2B/gov/exportação | 1,10 | **2,22** | 2,0 | **1,11×** |
| Demanda atendida ÷ demanda | 0,106 | **1,0** | 1,0 | **1,0×** |
| **Produto dos elos de demanda** | 51× | **1,26× USA; 1,38–2,14× NGA** |  | **~1,3–2,1×** |

- **O 70× fecha ~97–98% por construção do seed**, não por comportamento: o
  emprego de serviço do dia 0 é o ILO (49,13 M USA; 9,47 M NGA) e o estoque
  de firmas é dimensionado para servi-lo. O resíduo de ~1,3–2,1× é
  B2B/governo/exportação (319×/1.088× o pool atual; NGA 53× no dia 1), a
  split informal do NGA e a comida do NGA (28,4% da renda vs 17,7% ICP),
  não o 70×.
- **A prova não é o dia 0; é o 365 d.** Se o investimento não mantiver as
  firmas e o B2B não pagar, o equilíbrio diluído volta. O gate de 365 d
  (R5d, informalidade, serviço/consumo, comida, t16, firmas) é o que
  transforma o seed em mundo.
- **O que não fecha sem decisão do dono:** (i) H4 — o pool B2B/governo/
  exportação de 55% da receita; (ii) H5 — a comida do NGA; (iii) a contagem
  de firmas vs performance; (iv) a migração de save legado. Sem (i), o
  ponto fixo é contábil, não financiado; sem (ii), o NGA não chega ao ICP;
  sem (iii), o seed pode não rodar; sem (iv), o save antigo fica no §10.

---

## 12. DIETA DE MEMÓRIA — medição e desenho (M1; **NÃO implementado**)

Status: **medição feita** no worktree `G:/projetos/opengs-wt-r6` (branch
`rework/r6-trabalho`, HEAD `881555ab`), Godot 4.7.2, mundo novo com
`day0_realistic` ON, parando no dia 1. Este §12 **não muda** regra, dado nem
save: é o desenho da dieta e o orçamento de memória do gate do flip.
Decisão do dono já confirmada: grupos/empresas icônicas continuam
**individuais** no bloco dos grupos privados (C3); a cauda longa de firmas de
serviço vira **agregado representativo por setor×cidade**, com a contagem
estatística publicada. O §11.3 (D-ESC-16) já antecipava a necessidade; aqui ela
é medida e fechada.

### 12.0 Orçamento do dono (gate oficial do flip)

| Cenário | Alvo | Teto |
|---|---:|---:|
| Simulação normal (jogo) | **4–6 GB** | 8 GB (com militar futuro) |
| Mundo novo hoje (RT com 2 mundos) | — | **12–15 GB — inaceitável** |

### 12.1 Medição real (dia 0→1, `day0_realistic` ON)

Sonda `G:/opengs_tmp/r6/mem_diag_probe.gd` (só leitura) + amostrador de
working set do próprio PID (`ws.ps1`, `WorkingSet64`). Fases:

| Fase | Working set | Alocador Godot | Firmas (ativas) |
|---|---:|---:|---:|
| P0 definições carregadas | 409 MB | 186 MB | 0 |
| P1 prédios resolvidos (3.210) | 572 MB | 297 MB | 0 |
| P2 `initialize_world` | 640 MB | 328 MB | 12.608 |
| **P3 `apply_day0_realistic`** | **1.098 MB** | 360 MB | **2.718.307** |
| P4 mundo completo | 1.144 MB | 360 MB | 2.718.307 |
| P5 antes do tick (após trim) | 999 MB | 241 MB | 2.718.307 |
| **P6 após o dia 1** | **1.473 MB** | 249 MB | 2.718.307 |
| P7 `to_dict()` | **não terminou em 300 s** (morto) | — | — |

- **Custo por firma no mundo:** P2→P3 delta = 458 MB para +2.705.699 firmas =
  **~177 B/firma** (struct `ServiceBusiness` ~152–160 B + folga de capacidade
  do vetor + os dois índices `service_by_city`/`service_by_sector`, ~8 B/firma).
- **Custo por firma no save (Dicionário Godot):** microbench de 100.000
  dicionários com as 19 chaves do save de firma → **1.932 B/dict** no alocador
  do engine e **2.624 B/dict** de working set; **524 B** serializados em JSON.
  (O save real das 12.608 firmas deu 519,4 B/firma serializado — confere.)
- **O que estourou:** `to_dict()` de 2,72 M firmas não terminou em 5 min. Não é
  lentidão de tick: é a construção de 2,72 M `Dictionary` de 19 chaves
  (≈5,2 GB) mais a serialização.
- **Salto do tick:** P6−P5 = **+474 MB**. É o `snapshot_buffer` persistente
  (`snapshot_state` copia `ws_.service_businesses` inteiro todo dia, para
  reverter tick) — ~460 MB com 2,72 M firmas.

### 12.2 Onde vão os GB (decomposição medida + estimada)

Medição de controle com `day0_realistic` **OFF** (12.608 firmas, mesmo mundo):
`to_dict()` cabe em memória e permite separar os blocos.

| Bloco (mundo ON, dia 1) | Serializado | Em memória (estimado) | Origem |
|---|---:|---:|---|
| Objetos `ServiceBusiness` (2,718 M) + índices | 1.412 MB | **~480 MB** | medido P2→P3 |
| `snapshot_buffer` (cópia diária) | — | **~460 MB** | medido P6−P5 |
| `buildings` (3.773) | 5,1 MB | ~10–20 MB | medido (OFF) |
| Coortes R5 (`CohortCell` 40×64 B × 849) | ~3–6 MB | **2,2 MB** | cálculo exato |
| Mercados/setores (20 por cidade) | < 2 MB | < 5 MB | medido (OFF) |
| `cities` (resto: bens, pop, preços, coortes dentro do bloco) | 53,9 MB | ~400 MB | medido (OFF) |
| Demais top keys (power/urban/banks/groups…) | ~18 MB | ~50 MB | medido (OFF) |
| **Save completo `to_dict`** | **~1.482 MB** | **~5,6 GB** | 401 MB base + 2,718 M × 1.932 B |

**Por que o RT chega a 12–15 GB:** o teste segura dois mundos e materializa o
save em `Dictionary` dos dois lados (snapshot e restaurado), mais as strings
JSON. Pico aproximado do braço `split`:
`world B (≈1,5) + snapshot dict (≈5,6) + restored dict (≈5,6) + 2 JSON (≈3,0)`
≈ **15,7 GB** — a faixa medida pelo dono. O que domina não é o tick: é o
**save em Variants** (≈5,6 GB por cópia) e a **cópia diária do snapshot**.

### 12.3 (a) Agregado representativo por setor×cidade

**Estrutura proposta** (substitui as firmas genéricas da cauda; o vetor
`service_businesses` fica só com as individuais):

```cpp
struct ServiceAggregate {
    std::string city;
    int sector = -1;
    int count = 0;              // nº de firmas representadas (publicado)
    double capacity = 0.0;      // Σ capacity
    double jobs = 0.0;          // Σ jobs
    double workers = 0.0;       // Σ workers
    double capital = 0.0;       // Σ capital
    double capital_left = 0.0;  // Σ capital_left
    double utilization = 0.0;   // fração comum (por construção)
    double revenue = 0.0;       // Σ revenue
    double wages = 0.0;         // Σ wages
    double input_cost = 0.0;    // Σ input_cost
    double service_cost = 0.0;  // Σ service_cost
    double profit = 0.0;        // Σ profit
    int loss_days = 0;          // representante (só caminho OFF legado)
    int opened_day = 0;
    unsigned long long name_seed = 0;  // semente do nome representativo
};
```

Não se persiste `capacity_per_firm`/`jobs_per_firm`: são derivados
(`Σ/count`) e recomputados.

**Prova de equivalência das somas (o que o R6b/fase b já faz):**

1. O seed do dia 0 cria as firmas de um setor×cidade **homogêneas**:
   `capacity = jobs_each / jobs_per_unit`, `jobs = jobs_each`, mesmo
   `capital_left` rateado (`services.cpp`, seed §6 do `day0_realistic`).
2. No dia, todas as fórmulas por firma são **lineares em capacity/jobs** e
   usam quantidades de mercado que já são por cidade×setor:
   - utilização `u = min(1, demand/supply)` é a mesma para todas as firmas do
     setor (`services_day` passo 6);
   - `units_i = capacity_i·u`; `revenue_i = market.revenue·capacity_i/supply`;
   - `workers_i = jobs_i·clamp(u,0,05,1)`; `wages_i = workers_i·wage`;
   - `service_cost_i = Σ qty_s·units_i·price_s`;
   - `input_cost_i = Σ_p min(qty_p·units_i, stock_p)`.
   Logo `Σ_i f_i = f(Σ_i capacity_i, Σ_i jobs_i)` para todas as parcelas,
   exceto o `min` de estoque.
3. As decisões do caminho **ON** já operam sobre somas:
   `sector_book()` soma `revenue/wages/input_cost/service_cost`; `jobs_weight`
   soma `jobs`; `service_margin_ema`/`service_demand_ema`/`V_posted` são por
   cidade×setor; depreciação, encolhimento e fechamento usam `margin_ema`,
   `capacity` e `capital_left` do setor. O agregado entrega exatamente esses
   números, sem laço por firma.
4. **Bordas não lineares declaradas:**
   - *Estoque de insumo escasso:* o original aplica `min(needed, stock)` firma a
     firma (depende da ordem); o total `Σ input` e o `stock` final são iguais,
     mas a atribuição por firma não. O agregado rateia **pró-rata por capacity**
     e preserva 100% dos totais. Só afeta o caminho legado de `loss_days` (ver
     abaixo), não os resultados publicados.
   - *Manutenção paga:* o original compara a manutenção **de uma firma** com o
     caixa; o agregado compara `maintenance_total/count` com o caixa (não o
     total), para não pagar menos que o original.
   - *Fechamento por `min_capacity`:* o agregado fecha quando
     `capacity_total/count < min_capacity`.
   - *`loss_days` por firma:* **não é usado** com `investment_endogenous` ON
     (a saída é mensal por `margin_ema` do setor + encolhimento de 10%). O
     agregado só precisa do contador representante para o caminho OFF, que
     **não é agregado** nesta leva.
5. **Ordem de soma / ponto flutuante:** a soma agregada muda a associação
   (`Σ` por setor em vez de por firma). O resultado econômico é o mesmo; os
   últimos bits podem mudar. Tolerância declarada: **≤ 1e-9 relativo** nos
   campos; hashes de save/status **re-baselinam uma vez** (ver §12.9).

### 12.4 (b) O que fica individual e o contrato entre os dois níveis

**Ficam individuais (objetos):**
- os **grupos privados C3** (`ws_.groups`, 260 hoje) — nome, caixa, dívida,
  `profit_by_host`, crédito; já são individuais e **não mudam**;
- **estatais** (`state_owned`) e as **empresas do jogador** (futuras);
- uma **lista curada de empresas icônicas/nomeadas** (dado declarado, por
  cidade/setor), que nasce como `ServiceBusiness` individual com
  `owner_kind = iconic` e `group_id` opcional;
- plantas industriais (`buildings`), que já são individuais e têm `group_id`.

**Contrato entre níveis:**
- `ServiceBusiness` ganha `owner_kind` (0 = tail agregada — nunca vira linha;
  1 = icônica individual; 2 = estatal; 3 = jogador) e `group_id` (vazio =
  sem grupo). O agregado é o *default* das firmas genéricas.
- **Entrantes genéricos** (capex/`service_open`) são absorvidos pelo agregado
  (`count += 1`, somas += ativo), em vez de criar linha. Só um `spawn` explícito
  de icônica/estatal/jogador cria linha individual.
- **Fluxos financeiros:** o lucro do agregado continua indo para
  `city.service_profit` e a distribuição por estrato como hoje. Lucro de
  individual com `group_id` vai para o grupo (C3); estatal para o Tesouro;
  jogador para o caixa do jogador. Nenhuma moeda nova.
- **Invariante de migração:** após qualquer fase,
  `Σ agregado + Σ individuais == Σ campos das firmas antigas` (para os campos
  somados) e `money_total` inalterado. Teste de migração compara os dois lados
  no dia do save.

### 12.5 (c) Contagem estatística publicada

- **Memória vê** no máximo `cidades × setores` objetos (849 × 20 = **16.980**;
  não vazios hoje ~poucos milhares). O mundo não cria 2,72 M objetos.
- **O jogador vê** a contagem estatística: `get_service_business_count()` passa
  a devolver `Σ aggregate.count + individuais ativos`. A chave pública
  `status.service_businesses` (já existente, `economy_sim.cpp:3787`) publica
  esse número — **sem mudar o contrato**.
- `get_services_detail(city)` mantém `businesses` (agora só individuais) e
  ganha `aggregates` (uma linha por setor: `count`, `jobs`, `capacity`,
  `revenue`, `profit`, `avg_size`). `service_businesses` continua o total.
- O **teto por cidade** `kDay0MaxFirmsPerCity = 6.000` (`day0_realistic.cpp`)
  foi a dieta provisória; ele **distorce a contagem** (o USA tem 33 cidades →
  no máximo 198 mil objetos, não os 1,72 M do §11.3). Com o agregado, o teto
  pode ser **levantado** e a contagem publicada volta a `S_formal/28,5`.
- UI (`services_screen.gd`, fora do escopo desta leva): passa a listar
  individuais + uma linha agregada por setor; a tabela não pode tentar montar
  2,72 M linhas. i18n: o rótulo da contagem deve dizer que é o total
  estatístico de empresas, não a lista de objetos.

### 12.6 (d) Save: bloco agregado substitui a cauda por firma

**Formato (save v47, próxima versão após a v46):**
- top-level `service_aggregates`: `Array` de objetos com as chaves do struct
  acima;
- `service_businesses`: só as **individuais** (icônicas/estatais/jogador),
  com `owner_kind`/`group_id` aditivos;
- `city.service_business_count` continua o total publicado.

**Tamanho estimado (mundo ON):**

| Bloco | Hoje | Pós-dieta |
|---|---:|---:|
| `service_businesses` (firmas) | 1.412 MB | icônicas (~0,5 MB) |
| `service_aggregates` (~17 mil) | — | **~6 MB** |
| Resto do save (OFF medido) | 70,3 MB | 70,3 MB |
| **Save serializado total** | **~1.482 MB** | **~77 MB** |
| Save em Dicionários Godot | ~5,6 GB | **~0,44 GB** |

- **Load:** se `service_aggregates` existe, usa o caminho agregado; se não,
  usa o caminho por firma (compatibilidade). Com a flag ON e save antigo, o
  loader **compacta** a cauda em agregados uma vez (soma os campos; preserva
  `money_total`), declarando no relatório quantas firmas foram agregadas.
- **Save v11/compat:** o teste de compatibilidade ganha o braço "save antigo
  por firma → compactado" e cobra a igualdade de somas.

### 12.7 (e) Harness RT: comparar por hash/streaming sem segurar 2 mundos

O `to_snapshot_file` atual **não resolve**: `dump_json` monta o DOM
`Value → Json` inteiro e depois uma `std::string` (`save_value.cpp:487`), ou
seja, pico de vários GB com 1,48 GB serializados. Proposta:

1. **Escritor streaming no C++** (`save_stream`): percorre `WorldState` e
   escreve o JSON campo a campo num `JsonStreamWriter` (arquivo + SHA-256),
   sem DOM e sem string única. A ordem das chaves é a mesma do `dump_json`
   (para o hash ser comparável). Pico de memória: buffers de ~64 KB.
2. **Hash de estado no C++** (`state_digest`): alternativa mais barata para o
   RT — visita os mesmos campos e alimenta um SHA-256, sem produzir JSON.
   O status continua sendo comparado por campos selecionados (não pelo JSON
   gigante).
3. **RT em dois processos, não dois mundos:** `--phase=straight` e
   `--phase=split` rodam em processos separados (`OS.execute`), cada um grava
   `save_stream` em `G:\opengs_tmp\r6\`; o segundo processo compara os
   SHA-256. Sem `snapshot` em Variant e sem segundo mundo no heap.
   - Alternativa dentro de um processo: liberar `sim` **antes** do load e usar
     snapshot em **arquivo** (nunca `Dictionary`), como o teste já tenta fazer
     com `sim = null`, mas sem manter `snapshot`/`snapshot_json`.
4. **Critério:** `save_stream` do straight e do split com o mesmo SHA-256;
   status comparado campo a campo; pico de RT ≤ 3,5 GB.

> **Implementado no passo 4 (§12.11):** o digest é o SHA-256 do arquivo que
> contém o mesmo `JSON.stringify(to_dict())` do jogo, e o transporte dia-save
> → load é binário (`var_to_bytes`). Não foi preciso `save_stream`/
> `state_digest` no C++: o parser JSON do Godot perde 1 ulp e o
> `from_snapshot_file` não restaura `nation_labor` no v47. O porte do escritor
> streaming no C++ fica como otimização opcional (não bloqueia o gate).

### 12.8 (f) Memória pós-dieta vs orçamento

| Item | Hoje (ON, dia 1) | Pós-dieta |
|---|---:|---:|
| Firmas no mundo C++ | 480 MB | ~3 MB (agregados) |
| `snapshot_buffer` diário | ~460 MB | ~3 MB |
| Mundo residente (P4–P6) | 1,14–1,47 GB | **~0,65–1,0 GB** |
| Save em Dicionários (uma cópia) | ~5,6 GB | **~0,44 GB** |
| Save JSON | ~1,48 GB | **~0,077 GB** |
| **Pico RT (2 mundos ou streaming)** | **12–15 GB** | **~2,5–3,5 GB** |
| Jogo normal (1 mundo + status/UI) | ~2–3 GB | **~1,0–1,5 GB** |

- **Gate 4–6 GB:** passa com folga (~3,5 GB no pior caso do RT).
- **Teto 8 GB com militar futuro:** passa; a folga de ~4,5 GB cobre o
  recrutamento/exército e o crescimento de longo prazo.
- **Segunda ordem (não nesta leva):** o bloco `cities` do save (53,9 MB
  serializados / ~400 MB em Dicionários) domina depois da dieta. Se o gate
  ainda apertar, o mesmo tratamento (streaming + colunar) vale para ele.

### 12.9 (g) O que re-baselina (e a tolerância)

- **OFF:** nada muda. A flag nova fica **desligada** por padrão; o caminho por
  firma continua idêntico. Todos os pins/goldens OFF ficam intocados.
- **ON:** os resultados (V_posted, folha, EMA, investimento, saída, mercados)
  **não mudam** por construção (§12.3). Mudam:
  1. a **forma do save** (v47: `service_aggregates` + individuais) — hash de
     save re-baselina uma vez;
  2. a **associação de ponto flutuante** nas somas — tolerância **≤1e-9
     relativo** nos campos; não se exige hash byte-a-byte do status.
- **Gates 10/90/365:** comparam métricas econômicas com a tolerância acima,
  não o hash bruto. Se algum gate comparar JSON exato, ele passa a comparar
  `state_digest`/campos.
- **Goldens ON:** re-baselinar **somente** os do caminho ON (10 d/90 d/365 d),
  com o relatório de equivalência (somas antigas × agregadas) anexado.

### 12.10 (h) Decisões numeradas (com recomendação)

1. **D-MEM-01 — granularidade do agregado.** Agregado por **cidade×setor**
   (≤16.980 objetos), campos somados + `count`. **Recomendo.**
2. **D-MEM-02 — o que fica individual.** Grupos privados C3 (260), estatais,
   jogador e lista curada de icônicas; entrantes genéricos entram no agregado.
   **Recomendo.**
3. **D-MEM-03 — flag.** `rework.service_tail_aggregate`, default **false**;
   ON só com `day0_realistic` (a cauda só existe lá); OFF/legado intocados.
   **Recomendo.**
4. **D-MEM-04 — save v47.** `service_aggregates` + `service_businesses`
   individuais; loader antigo por firma; compactação one-time com relatório.
   **Recomendo.**
5. **D-MEM-05 — contagem publicada.** `get_service_business_count()` = Σ
   `count` + individuais; `status.service_businesses` já publica; UI ganha
   `aggregates` e para de montar a cauda. **Recomendo** (UI em leva separada).
6. **D-MEM-06 — teto por cidade.** Levantar `kDay0MaxFirmsPerCity=6.000` com
   o agregado, restaurando `S/28,5` (USA 1,72 M; NGA 332 mil). **Recomendo**;
   o teto atual distorce a contagem e a receita/firma.
7. **D-MEM-07 — harness RT.** `save_stream` + `state_digest` no C++; RT em dois
   processos por SHA-256; nunca dois mundos/save-Dictionary no mesmo heap.
   **Recomendo.**
8. **D-MEM-08 — borda de insumo escasso.** Agregado rateia pró-rata; totais e
   estoque exatos; `loss_days` por firma só no caminho OFF (não agregado).
   **Recomendo**, com teste de escassez declarado.
9. **D-MEM-09 — gate de memória.** Medir com a mesma sonda pós-dieta: RT
   ≤3,5 GB e jogo ≤1,5 GB; senão, segunda ordem no bloco `cities`.
   **Recomendo.**
10. **D-MEM-10 — ordem de implementação.** (1) struct + load/save + sonda;
    (2) substituir o laço por firma por acumulação por setor; (3) migração de
    save; (4) harness RT; (5) UI. **Recomendo** nesta ordem; cada passo com
    teste de equivalência de somas antes do próximo.

### 12.11 Implementação (leva M2, 05/12/2026)

**Status: passos 1–4 commitados; passo 5 (validação final) disparado
desanexado com guarda de 6 GB.** O flip continua proibido.

| Passo | Commit | O que entrou |
|---|---|---|
| 1 | `dcd01cd1` | `ServiceAggregate` cidade×setor, `set_service_tail_aggregate`, equivalência de somas |
| 2 | `802a35e2` | caminho ON usa os agregados nas equações (não só no save) |
| 3 | `e533d60a` | **save v47**: `service_aggregates` + `service_aggregate_layout`; individuais com `owner_kind`/`group_id`; compactação ONE-TIME de save antigo com a flag ON e contagem publicada; `get_day_summary` publica layout/contagem |
| 4 | `5c7d70f6` | harness RT em **dois processos** por arquivo/digest (`--phase=straight/split/both/inproc`) |

**Fix de build do passo 3.** `tests/test_service_aggregate_save.cpp` usava
`save::Value::get(chave)` sem fallback; entrou o helper `field(value, key)`
(mesmo do `pocket_world.cpp`) e os pins de versão dos testes foram de 46 para
47 (`test_save_v45`, `test_ai_brain`). `sim_unit_tests` **388/388 casos,
14.069/14.069 asserções**, exit 0.

**Passo 4 — desvio consciente do §12.7.** O RT por digest não precisou de
`save_stream`/`state_digest` no C++: cada fase grava o MESMO
`JSON.stringify(to_dict(), "", true, true)` (o que produz o `save_sha256` do
jogo) em `G:/opengs_tmp/r6` e o digest é o SHA-256 do ARQUIVO
(`FileAccess.get_sha256`). O transporte dia-save → load é **binário**
(`var_to_bytes`/`bytes_to_var`), porque:
- o parser JSON do Godot perde **1 ulp** em alguns doubles (`pop.savings`
  medido: `...148 != ...147`) — o round-trip bit-exato não sobrevive a texto;
- `from_snapshot_file` (v47) não restaura o bloco `nation_labor` (nem os nomes
  de banco de `bank_defs_`), então ele não substitui o `from_dict` no RT.

O binário preserva os doubles bit a bit e roda o `from_dict` completo; o JSON
em arquivo continua sendo a evidência e o digest. Nenhum processo segura dois
mundos: no `split`, o primeiro `EconomySim` é liberado antes de criar o
restaurado.

**Equivalência OFF (31 = 30+1).** RT com o harness novo, dois processos,
cenário OFF leve:

- `save = 7f53cd2e…`, `status = 634fabfe…`, `load diff: nenhum`, 0 diffs,
  41,63 MB.
- O `status` é o pin `634fabfe…` (mundo/status não mudaram).
- O pin de save `21574544…` era do schema **v46**; o v47 grava
  `"version": 47` em todo save, então o hash de save re-baselina uma vez para
  `7f53cd2e…` — exatamente o que o §12.9 previu ("hash de save re-baselina
  uma vez; não se exige hash byte-a-byte do status"). O `load diff: nenhum`
  prova que a mudança é só o campo de versão.

**Passo 5 — validação final (desanexada).** Driver
`G:/opengs_tmp/r6/escala_diet_val.ps1`, três fases sob
`run_locked.ps1` com guarda que aborta acima de **6 GB** de working set:

1. `escala_diet_val_probe.gd` (`--day0=1 --skip-save=1 --skip-tick=1`) —
   working set por fase P0–P4 com `service_tail_aggregate=1`;
2. `tools/day0_probe_test.gd --days=1` — dia 0 medido para a tabela §11.2;
3. `tools/economy_save_load_roundtrip_test.gd` ON
   (`day0_realistic + b+c+d + invest + industry + service_tail_aggregate`,
   31 = 30+1) em dois processos por digest.

Saídas: `G:/opengs_tmp/r6/escala_diet_val.json` (working set por fase, dia 0 ×
§11.2, hashes e digest do RT), `escala_diet_val_status.txt`,
`escala_diet_val_mem.json`, `escala_diet_val_day0.json`,
`escala_diet_val_{straight,split}_result.json` e os logs `*.out`/`*.err`.
O driver foi disparado em 05/12/2026 ~11:40 BRT (PID anotado no status) e
**não é aguardado em foreground**; o resultado é lido no `escala_diet_val.json`.

**Evidências antigas (M1, mantidas para o antes/depois):**
`G:/opengs_tmp/r6/mem_diag_probe.gd` e
`mem_diag_off.json`/`mem_counts_on.json`/`mem_diag.log` (ON sem `to_dict`; o
`to_dict` de 2,72 M firmas estourava e era a própria evidência). Não commitar
`mem_diag*.json`/logs nem `escala_diet_val*` — ficam em `G:\opengs_tmp\r6\`.

**Reprodução (OFF leve):**

```powershell
& $godot --headless --path G:/projetos/opengs-wt-r6 `
  --script res://tools/economy_save_load_roundtrip_test.gd -- `
  --days=31 --save-at=30 --tag=rt_off31
```

**Pendências:** UI param de montar a cauda e passa a ler o agregado
(D-MEM-05, leva separada); flip proibido até a medição final do passo 5; a
migração de cidades (segunda ordem) e o `from_snapshot_file` continuam fora
deste escopo.

### 12.12 O que **não** entra nesta leva

- **Flip** da `rework.service_tail_aggregate` (default `false`; só depois da
  validação final e do aceite do dono).
- UI do agregado (D-MEM-05) — a leva M2 entrega núcleo/save/harness.
- Dieta do bloco `cities` (segunda ordem) e dos grupos C3 (já pequenos).
- Correção do `from_snapshot_file` (restaurar `nation_labor`/bancos) — o RT
  contorna pelo transporte binário; fica registrado para uma leva própria.
- Mudança de resultado econômico: se a equivalência de somas não fechar no
  teste, **não** se ajusta o número; investiga-se a borda.

#### Validação final (PASS pós-fix do harness, 05/12/2026)

O passo 5 rodou em 05/12/2026 (~11:40 BRT) e as três fases saíram com
`exit=0`; o status gravou **FAIL** apenas por um bug do driver. O
`escala_diet_val.ps1` original chamava `String(...)` (inexistente no
PowerShell) nas linhas 104–106, o que deixava `saveEqual`/`statusEqual`
nulos, e o output do `run_locked` contaminava o retorno de `Invoke-Phase`
(o exit code virava array). O harness corrigido está versionado em
`tools/escala_diet_val.ps1` (comparação com `[string]`, `Out-Host` e
`-NoRun`).

O veredito foi **regenerado só a partir dos artefatos** (`-NoRun`, sem
reexecutar fase):

- `rt_ok = true`; save `5a96f6b5…` e status `2f49d16b…` idênticos entre
  `straight` e `split`; `load_diff` vazio; `failures` vazio.
- `exit_codes = {mem: 0, day0: 0, rt: 0}`; picos do guard **0,69 / 0,66 /
  1,44 GB**.
- Dia 0 USA/NGA dentro do arredondamento do §11.2 nos campos comparáveis
  (≤0,023%); o achado do campo NGA é semântica de `employed`/`unemployment_rate`
  (contador formal), documentado em §11.8.1.
- **Status: PASS.** A leva 4 fica caracterizada para o QA; o flip continua
  proibido (default `false`, sem merge) até o aceite do dono.
- Os gates 10 d / 90 d do mundo novo pós-dieta ficam para o disparo
  desanexado na sequência (`escala_diet_on10.json` / `escala_diet_on90.json`),
  com a mesma guarda de 6 GB.

### 12.13 Fix pós-QA da dieta (05/12/2026)

O QA da leva M2 encontrou **1 bloqueador e 1 contrato de zona quebrado** no
caminho ON. Os dois foram corrigidos nesta leva, cada um com commit e teste
próprios, sem flip e sem merge.

#### (1) Bloqueador — emprego formal zerava no dia 1

**Causa.** `sim/labor.cpp` e `seed_services_demand` somavam o formal apenas de
`service_businesses`. Com a compactação ON, a cauda inteira vive em
`service_aggregates`; no primeiro `labor_day` o formal virava 0 (o dump
`escala_diet_val` media USA/NGA formal = 0 contra 42,73 M sem agregado) e o
ILO subia para ~20%.

**Fix.** `SimCore::service_formal_jobs(city_index)` (`sim/services.cpp`) soma
**as duas representações** do livro (Σ `business.jobs` + Σ `aggregate.jobs`,
com `count > 0` e setor válido). `seed_services_demand` (transição D3/D7) e
`labor_day` usam essa mesma fonte; o legado continua `service_jobs − formal`.
Nenhum número de simulação muda: é a contagem de um livro que já existia.

**Teste.** `gdextension/tests/test_service_formal_aggregate.cpp` monta o mesmo
livro de 80 jobs em 4 firmas individuais × 1 agregado (`count = 4`) e roda
`seed_services_demand` + `labor_day` (dia 1). Formal, legado, `service_jobs`,
`V_posted`, preenchidos, `service_workers` e folha paga/devida fecham em
≤1e-9 relativo; o formal do dia 1 é 80 nas duas representações (não 0).

**Commit:** `af7cebbb`.

#### (2) Contrato de zona — COM ignorava o agregado

**Causas e fixes.**

- **(a) uso da zona.** `urban_land::zone_usage(ZONE_COM)` contava só as firmas
  individuais; o agregado ocupava solo e não aparecia. Agora soma
  `Σ aggregate.jobs` (índice por cidade + fallback por id), na mesma unidade
  das firmas. `phase_month` usa a mesma fonte para o sinal mensal.
- **(b) seed do dia 0.** `day0_realistic.cpp` cria o estoque formal sem olhar
  a zona. Agora, com o agregado ON e solo carregado, o seed mede
  `zone_capacity_for − zone_usage` na COM: o que não cabe **sai do formal,
  entra no split informal** (o total `service_jobs` não muda) e o motivo fica
  em `day0_config_note` (`<cidade>: com cheio: N postos formais -> informal`).
  A decisão barrada também sinaliza `zone_demand` para a prefeitura. Nunca é
  silencioso; o caminho OFF (firma por firma) fica intocado.
- **(c) crescimento.** `service_open` e `service_open_funded` já chamavam
  `zone_has_room` antes de criar/absorver o entrante. Com (a), a checagem passa
  a enxergar o agregado e o crescimento é barrado quando a COM está cheia —
  sem código novo de gate, a fonte de uso é que estava errada.
- **(d) teste de ocupação.** `gdextension/tests/test_service_aggregate_zone.cpp`
  prova o uso COM com agregado, a cidade lotada barrando
  `service_open`/`service_open_funded` (com `zone_demand` sinalizado) e o caso
  com folga atualizando `count`/`jobs`/`capacity`. O caso do seed com COM
  limitada e excedente declarado entrou em `test_day0_realistic.cpp`.

**Commit:** `17cacb51`.

#### Verificação

- Build da DLL do Godot (`economy_gdextension`, Debug) refeito em 05/12/2026
  14:08 BRT.
- `sim_unit_tests` **393/393 casos, 14.112/14.112 asserções**, exit 0 (depois
  dos dois fixes; os 2 arquivos novos entram na lista do CMake).
- Gates 10 d / 90 d pós-fix disparados **desanexados** sob `run_locked.ps1`
  com guarda de 6 GB: saídas `G:/opengs_tmp/r6/escala_fix_on10.json` e
  `escala_fix_on90.json` (status em `gates_fix_r6_status.txt`).
- **Gate 10 d fechado (`escala_fix_on10.json`, 05/12 14:10 BRT):**
  `trajectory_sha256 = 604febe0…`, `drift = −0,003497`, comida v2 **0/179**
  (mediana 1,0000), 0 violações, 0 falências, 0 travados; pico do guard
  **1,17 GB**. ILO global **20,9098%** (USA 20,34%, NGA 13,00%; formal
  `unemployment_rate` global 53,26%).
- **Achado do gate 10 d (não maquiar):** o ILO **não caiu** — o pré-fix
  `escala_diet_on90.json` no dia 10 marcava 20,9105% (Δ −6,8e−6, ruído de
  float). Isso é esperado *depois* da causa: o bug do formal era de
  **publicação** (`service_jobs_formal = 0`), não do total. O matching e a
  renda usam `service_jobs = formal + legado`; como o legado absorvia o
  formal zerado, o total era o mesmo e o `pop.unemployed` não mudava. O ILO
  de ~20% é o nível estrutural do R6b neste mundo, não o efeito direto do
  campo publicado. A avaliação contra a banda R5d fica de pé, mas **sem**
  esperar que este fix, sozinho, derrube o ILO. O gate 90 d
  (`escala_fix_on90.json`) segue em execução para confirmar o nível/tendência
  e o equilíbrio; os caminhos ficam anotados para leitura posterior.

---

## 13. H5 — RE-ÂNCORA DA COMIDA (implementado atrás de flag; leva H5, 05/12/2026)

> Pedido do coordenador: decidir o que re-ancora a comida do dia 0 realista
> (`kNeedPerCapita` × preço), com **dado próprio da comida**, sem calibrar o
> serviço contra a comida nem a comida contra o serviço. Gate: portão de comida
> do M2/D-101 (banda v2 0,975). Esta leva entrega **desenho**; nenhuma regra,
> constante, definição ou save muda. Sem flip e sem merge.

### 13.0 O problema — e o denominador certo

O §11.2.3 mede a comida do NGA em **28,4% da renda** (0,624/2,195 M) e **51,9%
do consumo mínimo** (0,624/1,20 M). São dois denominadores diferentes:

| Denominador do §11.2.3 | NGA | USA | O que ele é |
|---|---:|---:|---|
| Renda `Y` | **28,4%** | **10,1%** | P + capital + externo (≠ consumo) |
| Consumo `C` do ponto fixo | **51,9%** | **14,1%** | **bases diferentes**: NGA = piso H+comida (sem aluguel/bens); USA = H/σ com σ do AIC (inclui provisão pública) |
| ICP `food/HFCE` (§13.1) | **20,1%** | **6,8%** | consumo final das famílias, a régua do jogo |
| ICP `food/AIC` | 17,7% | 6,2% | inclui saúde/educação **pública** — o jogo não tem esse gasto no consumo das famílias |

O `C` do ponto fixo **não é uma base única**: no NGA ele é o piso `H + comida`
(0,578 + 0,624 = 1,20, sem aluguel e sem bens); no USA ele é `H/σ` com o
σ do **AIC** (portanto inclui provisão pública). Comparar 51,9% ou 14,1% com o
ICP é comparar bases diferentes — e é isso que faz o fator parecer 2,6×. A
régua certa para o jogo é **HFCE** (consumo final das famílias), porque o jogo
contabiliza renda e gasto das famílias, não provisão pública. Consequências:

1. O alvo do NGA é **20,1%, não 17,7%**; o 17,7% é AIC. Usar AIC no gate infla
   a correção necessária em ~14% (1,60× em vez de 1,41×).
2. O fator de correção na base **renda** é **1,41× (NGA)** e **1,49× (USA)** —
   dentro da ponta baixa do "1,4–2,3×" do §11.2.4. O 2,07×/2,58× (base `C`)
   é artefato de bases misturadas (AIC no USA, piso no NGA), não um alvo.
3. Um fator perto de **1,45×** (k ≈ **0,69**, corte de ~31% no preço relativo)
   fecha NGA e USA **na base renda** — ou seja, se o consumo das famílias for
   próximo da renda (poupança ~0). Com a taxa de poupança do jogo hoje
   (USA `C/Y` = 72%), o `k_n` do USA na base **HCE** é ≈ **0,48**; o global
   fica entre ~0,48 e ~0,71 e a dispersão é a **poupança**, não a comida. Esse
   é o número de partida do desenho; ele é **derivado** (razão entre o share
   ICP e o share medido), não digitado.

O "2,6×" do NGA é, portanto, o fator sobre uma base que **não é consumo das
famílias**. Corrigir a taxa de poupança do jogo (`C/Y` = 72,0% USA e 54,7% NGA
no ponto fixo, sem fonte) move o denominador e o fator do USA de ~2,07× (base
`C`) para ~1,5× (base renda). **Por isso a primeira decisão é o denominador
(D-ESC-21), não o preço.**

### 13.1 (a) DADO — a participação da comida já existe no ICP baixado

O arquivo que o jogo já carrega
(`data/definitions/economy/service_consumption_shares.json`, builder
`tools/data_pipeline/build_service_consumption.py`) **já lê a rubrica 1101000**
("Alimentos e bebidas não alcoólicas") e grava `food_ppp_usd_bn` por nação —
ela foi excluída das *categorias de serviço*, mas o valor está no arquivo. O
share é uma divisão que ninguém faz hoje:

- `share_food_aic = food_ppp_usd_bn / aic_ppp_usd_bn`
- `share_food_hfce = food_ppp_usd_bn / hfce_ppp_usd_bn`
- `food_ppp_usd_per_capita_year = food_ppp_usd_bn × 1e9 / population`
  (população de `data/definitions/scenario/nations.csv`; é **nível**, só para
  plausibilidade — ver abaixo por que não entra na regra).

**Extração:** extensão do `build_service_consumption.py` (3 campos por nação),
sem download novo e sem tocar nas categorias de serviço já publicadas. O
carregador C++ atual (`set_service_consumption_shares`) lê **só**
`nations.<tag>.share_total`; os campos novos são aditivos e não mudam o
contrato do serviço.

**Cobertura e alvo por grupo** (161/179 com dado; 18 sem dado; mediana do grupo
de renda, a mesma regra do serviço):

| Grupo | n | `food/HFCE` mediana (p10–p90) | `food/AIC` mediana | Fallback declarado |
|---|---:|---:|---:|---:|
| LIC | 25 | **21,5%** (17,7–29,2) | 18,6% | `kFoodShareLic = 0,215` |
| LMC | 41 | **20,0%** (14,8–25,1) | 15,9% | `kFoodShareLmc = 0,200` |
| UMC | 43 | **14,7%** (10,5–19,6) | 11,9% | `kFoodShareUmc = 0,147` |
| HIC | 52 | **11,0%** (7,7–13,3) | 7,7% | `kFoodShareHic = 0,110` |
| Mundo (peso HFCE) | 161 | **12,0%** | 9,9% (peso AIC) | — |

Âncoras do desenho, por nação: **USA 6,8% / 6,2%** (HFCE/AIC), **NGA 20,1% /
17,7%**, IND 16,3/14,7, BRA 13,2/10,9, ETH 23,0/20,3, BGD 24,2/22,1,
SGP 5,9/4,9, SAU 10,5/8,0. O 17,7% do §11.2.3 é o AIC do NGA — confere com o
dado, mas é a régua errada.

**Sem dado (18):** AFG, BHS, BRB, CUB, ERI, HTI, IRN, LBY, MMR, PNG, PRK, SAH,
SLB, TKM, TLS, VEN, XKX, YEM. Recebem a **mediana do grupo de renda declarada**
(`labor_market_2026.income_group_by_nation`: AFG/ERI/PRK/YEM → LIC
21,5%; HTI/IRN/MMR/PNG/SLB/TLS → LMC 20,0%; CUB/LBY/TKM/XKX → UMC 14,7%;
BHS/BRB → HIC 11,0%), com `method = "group_median"` publicado. **SAH e VEN são
`INX`** (sem grupo de renda): ficam `no_data` (sem alvo), como no serviço —
nenhum valor por país é inventado.

**O nível (PPP) fica declarado e fora da regra.** `food_ppp_usd_per_capita_year`
pode ser derivado (≈ 1,6 US$ PPP/pessoa/dia no NGA e ≈ 8,7 no USA, a preços
de 2021 PPP com a população 2026), mas o XGS do jogo não tem
numerário em dólar nem nível de preços (o `price_local` da UI é só exibição,
F5); comparar o gasto per capita do jogo com o PPP exigiria um fator de
conversão que **não existe no repositório**. O dado de nível entra no arquivo
para auditoria e fica fora da fórmula.

### 13.2 (b) MECANISMO — o que re-ancora, pela causa

**A necessidade física (kcal) não é o instrumento.** `kNeedPerCapita = 0,0003
t-eq/dia` = 0,3 kg-eq/dia ≈ **1.000 kcal** (trigo 3.400 kcal/kg); uma dieta de
2.100 kcal exige ≈ 0,62 kg-eq/dia. O valor é, portanto, um **piso de
subsistência** — já 2,1× abaixo de uma dieta real. Reduzi-lo "resolve" o share
criando fome escondida e esvazia o significado do portão de comida. **A
necessidade kcal é universal e não muda por país; fica intocada.**

**O share sozinho não identifica o lado.** `comida/consumo = (need × preço) /
renda`. O ICP dá a razão, não diz se o preço está alto ou a renda baixa. O
desempate tem de vir de um dado *independente* da razão: o nível de preço dos
alimentos (ICP PLI/FAO CPI) ou a quantidade real da dieta (FAO FBS). **Nenhum
dos dois está no repositório** — ausência declarada, não se inventa.

**O que o repositório mostra sobre o lado que está solto:**

- os cinco preços-base de alimento do jogo (`wheat` 40, `rice` 55, `maize` 42,
  `potato` 35, `soy` 45) têm `base_price_source = "calibrated:legacy"` — **não
  são dado observado**; é o único lado da razão sem âncora de dado;
- a renda/salário está ancorada em ILO/ILOSTAT (`sector_employment_2026`,
  `labor_market_2026`) e no PIB PPP por nação (`nations.csv`), que são dado;
- a composição (qual cultura, fator calórico) é dado físico (`kCaloricFactor`
  1,0/1,0/1,0/0,25/1,3, USDA/FAO), mas **por cultura, não por país** — a dieta
  por país (FAO FBS) não está no repo.

Logo, o número **não observado** é o **preço relativo** da comida; é ele que o
dado da comida (o share ICP) deve ancorar. A necessidade fica; a composição
fica para uma leva própria (H5b, quando houver FAO FBS).

**Por que não uma cunha no preço pago pela família (wedge fiscal).** Um fator
`m < 1` no caixa da família exigiria alguém pagando a diferença. Ordem de
grandeza no dia 0: a cunha do NGA a 31% é **≈ 0,19 M/dia**; a receita de
governo medida do NGA no dia 0 é **≈ 21,6 mil/dia** (`service_government_revenue`
do `day0_probe.json`) — **~9× maior que o orçamento**, e o orçamento é
exatamente mais apertado onde a correção é maior. Cunha do Estado **rejeitada**
por aritmética, não por gosto. A alternativa "margem do varejo" não existe: o
jogo paga o preço cheio ao vendedor (`city.firm_receive(paid)`) e não modela
margem de varejo separada.

**Por que não um preço de mercado por nação.** (i) o preço local é único e o
arbitraje de comida (`rework.prices.arb_food`) fecharia a diferença; (ii) o
dado para o nível de preço por nação (PLI) não existe no repo. Preço de mercado
**global** é o instrumento; a dispersão por nação é **residual declarada**, não
calibrada.

**Composição (segunda alavanca, fora desta leva).** O jogo compra o alimento
na proporção do estoque disponível e na ordem dos substitutos; a dieta por país
(qual grão/raiz) não existe no repo. FAO FBS (kcal/pessoa/dia e quantidade por
produto) é o dado que falta para que a *quantidade* suba com a renda em vez de
ficar no piso. Sem ele, a re-âncora de preço dá o share certo com a dieta de
subsistência — uma limitação declarada (D-ESC-29).

**Instrumento escolhido:** um fator **global `k`** aplicado ao **preço de
mercado** da cesta de comida (os 5 primários + os processados da cadeia,
mesmo `k`), resolvido pelo share mundial e **limitado pela solvência da
fazenda**. Sem cunha, sem preço por nação, sem mexer na necessidade.

### 13.3 (c) Fórmula da re-âncora

```
HCE_n   = maslow_spend_n + durable_spend_n + service_spend_n + rent_bill_n
          # consumo final das famílias (HFCE-like); o `household_total_spend`
          # do probe hoje = maslow + durable, SEM aluguel e SEM serviço —
          # o gate precisa do denominador completo (D-ESC-21)
F_n     = food_spend_n          # Σ quintil, média de 30 d, dias 2..N (regra v2)
O_n     = HCE_n − F_n
t_n     = ICP food/HFCE_n       # ou mediana do grupo se no_data
k_n     = t_n × O_n / ((1 − t_n) × F_n)        # fator exato por nação (diagnóstico)
k_share = t_w × O_w / ((1 − t_w) × F_w)        # fator global pelo agregado
          # t_w = 12,0% (ICP food/HFCE com peso HFCE); O_w = HCE_w − F_w
k       = clamp( max(k_share, k_solvency), k_min, 1.0 )
```

- **`k_n`** é o fator que faria a nação bater o ICP com o denominador medido.
  Ele é **publicado por nação** mesmo que o instrumento seja global: é o
  diagnóstico do resíduo (a dispersão que o fator global não fecha).
- **`k_share`** é o fator global resolvido no **agregado mundial** (peso HFCE,
  §13.1), não a média dos `k_n`: a identidade do share é não linear. As nações
  pobres dominam o gasto alimentar mundial, então o agregado pende para elas.
- **`k_solvency`** é o piso de solvência da fazenda: o menor `k` em que o
  portão de falências/loss-days da G/D-099 continua dentro do limite. É
  **medido**, não escolhido; se `k_solvency > k_share`, o alvo de share **não
  é atingido** e a banda residual é declarada (mesma postura da banda
  LMC/LIC).
- **`k ≤ 1,0` sempre**: a âncora só barateia comida; subir o preço ao consumidor
  para bater um share nunca se justifica (machucaria o portão 0,975). Nação
  cujo `k_n > 1` é declarada acima do alvo e **não é tocada**.
- **Piso de segurança alimentar:** a quantidade não muda (need fixo) e o fator
  só reduz o preço; a compra continua limitada pelo orçamento e o portão 0,975
  continua medindo a satisfação. Ninguém semeia abaixo da necessidade física —
  o `k_min` (proposto 0,50) só limita o quanto o preço pode cair.
- **Aplicação:** `k` multiplica o preço de mercado dos 5 primários e dos
  processados da cadeia (mesmo fator, preços relativos preservados), no
  `initialize_world` do mundo novo. É definição estática (`rework.json`,
  `food_price_anchor.factor`, default 1,0), **não vai ao save**; save antigo
  mantém os preços salvos (nenhuma migração silenciosa).

**Constantes que precisam acompanhar `k` (senão a âncora vaza):**

| Constante | Por quê | Regra |
|---|---|---|
| `kExternalIncomePerCapita = 0,012` | é `0,0003 × 40` (necessidade × preço do trigo) — piso de renda externa das cidades sem terra | escalar por `k` (0,012 × k) |
| `subsistence_wage` (sim_core) | é `need × comida mais barata/caloria`; piso da folha | escala sozinho (preço) — **declarar** que o piso da folha cai 1/k |
| `kIncomeAnchorWorldMean = 2` cestas | limiar de classe em cestas de comida; comida mais barata = cestas mais baratas | escala sozinho — **declarar** o shift de classe (mais life/luxury) |
| CPI (D-103) | índice é **só de comida** (`food_weights`), `preço/base` | re-basear `base_prices` junto; sem isso o BC vê deflação de 31% |
| `kGovernmentGoodsFoodShare = 0,05` | fração da cesta — não é preço | automático |

### 13.4 (d) Interações

1. **Portão de comida v2 (0,975).** Continua sendo a régua de **satisfação**
   (`consumed/need`, dias 2..N, janela de 30 d). O share é **gasto**
   (`F/HCE`); são réguas diferentes e **não se substituem**: um share bonito
   com satisfação < 0,975 é fome; uma satisfação 1,0 com share alto é
   composição errada. O gate novo publica os dois, nunca um só.
2. **Agricultura/produção local.** O preço de mercado cai 1/k também para o
   produtor: receita por tonelada, valor do ativo da lavoura (D-099), valor da
   terra (B6) e payback da IA caem. A proteção é o `k_solvency` (o limite de
   corte que o portão de falências permite). A demanda física não cai (need) e
   pode até subir onde havia fome; o que cai é o valor por tonelada — os
   importadores de comida (que compram ao CIF) ganham mais que os exportadores.
3. **LIC estrutural.** O piso de renda externa (`kExternalIncomePerCapita`) e o
   piso da folha (`subsistence_wage`) são derivados do preço da comida. Sem o
   ajuste da tabela do §13.3, o piso externo pagaria 1/k a mais e viraria
   transferência silenciosa exatamente nas nações sem terra (EGY/SAH/SGP...).
4. **Banco central/CPI.** O IPC do jogo é um índice **de comida** (pesos
   calóricos); um `k` aplicado só ao preço de mercado apareceria como deflação
   de 31% e a regra de Taylor reagiria. Re-basear o índice no `initialize_world`
   (`base_prices` × k) mantém o IPC neutro; **nunca** re-ancorar um save antigo
   (a série mensal de 12 meses quebraria).
5. **Serviço.** Nada muda: o envelope de serviço (σ ICP), o salário de serviço
   (F8) e a folha continuam como estão. A regra do dono é respeitada nos dois
   sentidos: o share de comida **não** é usado para mexer no serviço, e o
   serviço **não** é usado para mexer na comida.
6. **Classes de consumo.** Com comida mais barata, `2 cestas` compram menos
   valor e mais gente sobe para life/luxury. É efeito real da correção de preço
   relativo, mas muda a demanda de bens de conforto — medir no 90 d, não
   "consertar" no seed.

### 13.5 (e) O que re-baselina

1. Preços de mercado dos 5 primários e da cadeia processada (novo mundo).
2. `living_standard` (renda/baskets) e `income` do status (satura em 1,0).
3. Piso da folha (`subsistence_wage`) e o piso de renda externa.
4. Limiares de classe (`kIncomeAnchorWorldMean` em cestas) e a fração
   basic/life/luxury do dia 0.
5. Receita da fazenda, valor do ativo da lavoura, valor da terra, payback da IA
   agrícola e o portão de falências (G/D-099).
6. IPC (nível re-baseado) e a política monetária (C2b1) por um dia.
7. O share `comida/HCE` do dia 0 e o share `comida/AIC` publicado.
8. Os pins do mundo novo (save/status/trajectory) e o portão de comida v2 —
   **re-medir**, não comparar com o pin antigo.
9. **Não** re-baselina: `kNeedPerCapita`, a composição dos 5 substitutos, o
   serviço, o save schema (definições estáticas), os goldens OFF/legado.

### 13.6 (f) Bordas

- **NGA (93,15% informal).** É o caso extremo: o share é medido sobre a renda
  que inclui a folha informal; se a informalidade for subcontada, o share sobe
  artificialmente. O gate usa **HCE** (gasto), não a folha formal. Na base
  renda (poupança baixa, `HCE ≈ Y`) k ≈ 0,69 leva o NGA de 28,4% para ~19,6%
  (alvo 20,1%) — fecha; o "94% comida" do mundo antigo cai por construção +
  H1/H3, não por esta âncora sozinha.
- **Exportadores de comida (USA, BRA, ARG, UKR, AUS, THA).** Receita de
  exportação, valor da terra e do ativo caem com k; o próprio share deles já é
  baixo (USA 6,8%), então o resíduo global pode ficar acima do alvo — banda
  declarada, não se aperta o k para "fechar" um exportador.
- **City-states (SGP e cidades-âncora).** SGP tem um dos menores shares do
  arquivo (5,9% HFCE) e não tem fazenda doméstica: o k barateia a importação
  (CIF) sem ferir produtor local. O share é nacional; a cidade única recebe o
  total, sem estrutura própria inventada.
- **Sem dado (18).** Mediana do grupo, `method` publicado. Se o `k_n` da nação
  sem dado divergir muito da mediana, isso aparece no gate como resíduo — não
  se inventa um preço.
- **Aluguel imputado ausente.** O `HCE` soma aluguel pago (`rent_bill`), não o
  aluguel imputado do proprietário; em países de alta propriedade (ROM, etc.)
  o denominador fica subestimado e o share superestimado. Declarado.
- **Nações com `k_n > 1`** (share do jogo abaixo do ICP): declaradas, não
  tocadas (a âncora não encarece comida).
- **Save antigo.** Os preços de mercado estão no save; o k é definição, então
  um save antigo mantém os preços antigos (mundo novo apenas). Nenhuma
  migração, nenhum re-âncora no load.
- **Guardas.** `F ≤ 0`, `HCE ≤ F`, `t ≤ 0` ou `t ≥ 1`, `k` NaN → nação fora
  do mapa (`no_data`), sem divisão; `k_min`/`k_solvency` publicados.

### 13.7 (g) Decisões numeradas (com recomendação)

1. **D-ESC-21 — régua do share.** `food/HFCE` como alvo primário (o jogo mede
   consumo das famílias); `food/AIC` publicado como secundário; o `C` do
   §11.2.3 **não** é denominador ICP. **Recomendo**; corrige o alvo do NGA de
   17,7% para 20,1% e evita uma correção 14% maior que a necessária.
2. **D-ESC-22 — dado.** Estender `build_service_consumption.py` com
   `share_food_aic`, `share_food_hfce` e `food_ppp_usd_per_capita_year`; sem
   download novo; no_data = mediana do grupo declarada. **Recomendo**; é a
   única extração desta leva e não muda o contrato do serviço.
3. **D-ESC-23 — necessidade.** `kNeedPerCapita` **não muda** (0,3 kg-eq/dia é
   piso de subsistência, não dieta). O alvo de quantidade (FAO FBS) fica para
   H5b. **Recomendo**; cortar a necessidade é fome escondida.
4. **D-ESC-24 — instrumento.** Preço de mercado **global** `k` sobre a cesta
   (5 primários + processados), com resíduo por nação publicado; rejeitar cunha
   fiscal (NGA: 0,19 M/dia contra 21,6 mil/dia de receita de governo) e preço
   por nação (arbitraje + PLI ausente). **Recomendo.**
5. **D-ESC-25 — fórmula e limites.** `k = clamp(max(k_share, k_solvency),
   0,50, 1,0)`; `k ≤ 1`; `k_solvency` medido no portão de falências da G.
   **Recomendo**; o alvo de share cede à solvência da fazenda, e o resíduo é
   declarado em banda (como LMC/LIC).
6. **D-ESC-26 — gate.** Publicar `food/HCE` (30 d, dias 2..N) **junto** com o
   portão de satisfação 0,975; nenhum dos dois decide o outro. **Recomendo**;
   são réguas de gasto e de fome.
7. **D-ESC-27 — companheiros de k.** Escalar `kExternalIncomePerCapita` por k e
   re-basear o IPC no `initialize_world`; declarar o shift de classes e do piso
   da folha. **Recomendo**; sem isso a âncora vaza pelo piso externo e pelo BC.
8. **D-ESC-28 — flag e mundo.** `rework.food_price_anchor` default `false`,
   só com `day0_realistic`; definição estática, fora do save; save antigo
   mantém preços; pins do mundo novo re-baselinados. **Recomendo.**
9. **D-ESC-29 — limite declarado.** A âncora dá o share certo com a dieta de
   subsistência; **não** aumenta a quantidade (kcal). FAO FBS (kcal/pessoa/dia
   e quantidade por produto) não está no repo — H5b só com o dado. **Recomendo**
   declarar a ausência e não preencher com estimativa.
10. **D-ESC-30 — ordem.** H1/H2/H4 (renda/envelope) primeiro; medir `HCE`;
    resolver `k_share`; medir `k_solvency`; só então aplicar k; composição
    (H5b) depois. **Recomendo**; o share do dia 0 é razão, e a razão não
    identifica o lado — a ordem evita calibrar comida contra serviço.

### 13.8 Resposta curta

- **Alvo por grupo (`food/HFCE`, a régua do jogo):** LIC **21,5%**, LMC
  **20,0%**, UMC **14,7%**, HIC **11,0%** (medianas ICP 2021; p10–p90 na
  §13.1); nação com dado usa o próprio valor (NGA 20,1%, USA 6,8%), sem dado
  usa a mediana do grupo, declarada. O 17,7% do §11.2.3 é AIC e não é a régua.
- **Mecanismo:** **preço relativo** (não `kNeedPerCapita`), num fator global
  `k` no preço de mercado da cesta; na base renda `k ≈ 0,69` (corte de ~31%)
  fecha NGA e USA; na base **HCE** com a poupança atual do jogo (USA 28%) o
  `k_n` do USA é ≈ 0,48, então o global fica entre ~0,48 e ~0,71 e
  `k_solvency` pode forçá-lo para cima — nos dois casos a banda residual é
  declarada.
- **Números do dia 0 que sustentam a decisão:** fator **1,41× (NGA)** e
  **1,49× (USA)** na base renda; **2,07×/2,58×** no `C` truncado; na base HCE
  o USA pede ≈2,07× (k≈0,48) por causa da poupança de 28% — a dispersão é a
  poupança, não a comida; cunha fiscal impossível (0,19 M/dia contra 21,6
  mil/dia no NGA); preços-base de comida `calibrated:legacy` (o lado sem
  dado); renda ancorada em ILO/PIB PPP (o lado com dado).
- **O que fica aberto:** o nível de preço da comida por nação (ICP PLI) e a
  dieta real (FAO FBS) não estão no repositório; sem eles, a dispersão por
  nação fica em banda declarada e a quantidade continua no piso de
  subsistência. A implementação atrás de flag está no §13.9; a pergunta de
  desenho continua aberta.

### 13.9 Implementação (leva H5, 05/12/2026)

**Escopo.** O mecanismo entrou atrás de `rework.food_price_anchor` (default
`false`) e só vale com `day0_realistic` ON (mundo novo). O load de save antigo
**não** re-ancora: os preços viajam no save. `k_min` fica **0,5** nesta leva; a
decisão do alvo fica em aberto para o orquestrador (ver a última subseção).
Nenhum dado de mundo foi inventado.

**Dado e loader.** `data/definitions/economy/food_consumption_shares.json`
(ICP 2021; `share_food_hfce` por nação como alvo, `share_food_aic` secundário,
mediana do grupo declarada) é carregado por `set_food_consumption_shares` antes
do mundo **e** no mundo restaurado (o `from_dict` não traz a definição). Com a
flag ON, ausência/vazio/incompleto é `push_error` visível (nunca mediana do
grupo em silêncio). Cobertura: 161/179 nações com dado; 18 no_data recebem a
mediana do grupo; SAH/VEN (INX) ficam no_data. O harness
`economy_save_load_roundtrip_test.gd` ganhou `--food-price-anchor=F` e a carga
do arquivo; a sonda é o `day0_probe_test.gd --nations=all`.

**Mecanismo.** No `initialize_world` do mundo novo, `apply_food_price_anchor`
roda **antes** do seed: mede a solvência das fazendas primárias
(custo/receita; a pior nação fixa o piso), resolve
`k = clamp(max(factor, solvency), k_min, 1,0)`, multiplica `base_prices` e
mercados dos 5 primários **e** da cadeia processada pelo mesmo `k` (preços
relativos preservados), re-baseia o IPC junto e escala
`kExternalIncomePerCapita` por `k`. `kNeedPerCapita` fica **intocado** (piso de
subsistência, D-ESC-23). O load não re-ancora; o estado que importa no tick
(`applied`) é reconstruído de `factor`/`k_min` e coincide nos dois caminhos.

**Fator efetivo medido (sonda 10 d, `h5_sonda.json`).** `factor=0,69`,
`applied=0,69`, `k_min=0,50`, `solvency=0,50` (pior relação custo/receita na
fazenda primária: **CHN**; `solvency_bound=false` — 0,50 < 0,69, então a
solvência **não** eleva o fator). O piso e a solvência coincidem em 0,50; o
fator aplicado é o configurado.

**Sonda 10 d USA/NGA, antes (OFF) → depois (ON).** Denominadores explícitos:
`C_base` = maslow + duráveis; `C_serv` = `C_base` + serviço das famílias.
`comida/C` e `comida/HCE` usam o **mesmo** denominador em cada coluna (o HCE
do jogo não inclui serviço no caminho base; a coluna +serv inclui).

| Nação | comida/C base | comida/C +serv | serviço/C base | k_n base | k_n +serv | ILO |
|---|---:|---:|---:|---:|---:|---:|
| USA OFF | 20,45% | 12,74% | 60,57% | 0,2822 | 0,4972 | 3,6947% |
| USA ON | 17,27% | 10,76% | 60,62% | 0,3475 | 0,6021 | 3,6947% |
| NGA OFF | 43,64% | 28,53% | 52,97% | 0,3250 | 0,6305 | 10,3299% |
| NGA ON | 42,44% | 27,67% | 53,40% | 0,3414 | 0,6580 | 10,3420% |

Alvos ICP `food/HFCE`: USA **6,77%**, NGA **20,11%**. O anchor barateia a
comida e reduz o share, mas **não fecha** o alvo na janela de 10 d: USA
20,45 → 17,27% (−3,18 p.p.) e NGA 43,64 → 42,44% (−1,20 p.p.). O `k_n`
remanescente **sobe** (é o fator que ainda faltaria): USA 0,2822 → 0,3475 e
NGA 0,3250 → 0,3414 — o anchor já entregou parte do corte. O `serviço/C` fica
praticamente parado (+0,04 p.p. USA, +0,43 p.p. NGA) e o ILO também
(Δ ≤ 0,012 p.p.). A comida/HCE do jogo no dia 10 (20,45% USA) é maior que a
estimativa do ponto fixo do §13.0 (14,1%): o `C` simulado é menor que o `C` do
ponto fixo, então o `k_n` medido é **menor** que o 0,48 do desenho — a
dispersão é o `C`, não a comida.

**k_n por grupo (mediana do k_n calculado, dia 10, OFF).**

| Grupo | n | k_n base | k_n +serv |
|---|---:|---:|---:|
| LIC | 26 | 0,0926 | 0,1616 |
| LMC | 47 | 0,2635 | 0,4903 |
| UMC | 45 | 0,2819 | 0,5276 |
| HIC | 53 | 0,3886 | 0,7066 |
| INX | 1 | no_data | no_data |

O `k_n` é o fator que **fecharia** o alvo ICP com a comida e o resto medidos no
dia. Na base `C_base`, todos os grupos pedem `k_n < 0,5` (LIC 0,09; HIC 0,39);
na base `+serv`, LMC/UMC/HIC ficam em 0,49/0,53/0,71. A escolha do denominador
muda a leitura do grupo — por isso os dois são publicados.

**Banda residual com `k = 0,5` (piso atual).** Com o piso, a nação ainda fica
**acima** do alvo quando `k_n < 0,5` (o piso impede o corte maior). No dia 10
OFF: **157/179** nações abaixo do piso, gap mediano **9,58 p.p.** e médio
18,22 p.p. (LIC é a ponta: BDI `k_n` 0,002, gap 78 p.p.); **1/179** com
`k_n > 1` (ATG 1,42; a âncora só barateia, então não sobe o share) e 2 no_data
(SAH/VEN). No ON o residual cai para **146/179** e **8,73 p.p.** mediano. Por
nação, no piso: USA sairia de 20,45% para **11,39%** (gap +4,62 p.p. vs
6,77%); NGA de 43,64% para **27,91%** (gap +7,80 p.p. vs 20,11%). **A banda
declara o que falta com k=0,5; não é calibração.**

**Provas.** Sonda `G:/opengs_tmp/r6/h5_sonda.json` (10 d, 179 nações, OFF/ON);
gates desanexados `escala_h5_on10.json` / `escala_h5_on90.json` (guarda 6 GB):
10 d trajectory **`62706222`**, food v2 **0/179**, mean 0,999833, drift
**−0,003692**, ILO global 0,209394, 0 falências/0 violações (OFF `c45c74ec`,
0/179, 0,999958, −0,003497, 0,208859); 90 d trajectory **`9a9280a9`**, food v2
**27/179** (OFF 23/179), mean 0,942078 (OFF 0,949186), drift **−0,002872**
(OFF −0,003151), ILO 0,106112 (OFF 0,106011), 0 falências/0 violações. RT OFF
31 = 30+1 reproduz o pin `dbd383d6…`/`5749ee9b…` (0 diffs, 46,59 MB); RT ON 31
**bit-exato** (`fea2d68d…`/`911b22fc…`, 0 diffs, 46,73 MB; o status é o do
direto, então o mundo novo não mudou). **Causa-raiz do 1 ulp:** o `to_dict`
não gravava `base_prices` — `apply_food_price_anchor` muta essa definição no
boot (× k) e o snapshot as grava, mas o save não; o load refazia os preços do
`goods.json` sem o k e o `base` do `phase_prices` (piso de custo e passo
diário) divergia no dia seguinte (`bop.ca`/`arrears_rural` eram sintoma).
**Fix:** bloco aditivo `food_price_anchor` só com a flag ON (`applied`,
diagnóstico e `base_prices` efetivos), restaurado no `from_dict`; OFF
byte-idêntico.

**Pergunta de desenho (ABERTA — não respondida nesta leva).** O alvo continua
sendo decisão do orquestrador: (1) **baixar `k_min`** de 0,5 (a banda residual
mostra o que sobra acima do alvo com o piso atual); (2) **`k_n` por nação** —
já **rejeitado no §13** por arbitragem de preço e ausência de PLI por país;
(3) **denominador/cesta** — HFCE × AIC, com ou sem serviço no denominador, e o
tamanho da cesta não-serviço. Esta leva **mede e declara**; não escolhe o alvo.

### 13.10 Re-âncora da cesta não-serviço — proposta (05/12/2026)

> **Escopo:** desenho apenas. Nenhum código, dado, save, gate ou flag foi
> alterado; **nenhum run de Godot** nesta tarefa. Fonte dos números:
> `G:/opengs_tmp/r6/h5_sonda_{off,on}.json` (10 d, 179 nações, dia 10) e os
> dois arquivos ICP já no repositório (`service_consumption_shares.json`,
> `food_consumption_shares.json`). Por serem do dia 10 e não da janela de 30 d
> do gate, os shares abaixo são **leitura de diagnóstico**, não gate.
>
> **Hipótese testada:** o `C` das famílias fica abaixo do ponto fixo do
> §11.2 e, por isso, a comida pesa demais no consumo mesmo com o anchor de
> preço. A conclusão é **parcialmente** confirmada: o `C` está 3,07 M abaixo
> do §11.2.2 no USA, mas o defeito dominante **não é o tamanho do
> não-serviço** — é a **composição** dentro dele (comida ocupa 52% do
> não-serviço no USA e 93% no NGA, contra 17% e 43% do ICP). A alavanca é a
> **cesta de bens/duráveis fora de comida e aluguel**, que no jogo vale
> 0,30% / 0,12% do consumo contra 17,28% / 9,57% do ICP.

#### 13.10.1 Correção de denominador — o "+serv" do §13.9 conta o serviço duas vezes

O §13.9 publicou `comida/C base` e `comida/C +serv` como duas convenções de
denominador. A medição da sonda mostra que **a coluna `base` já inclui o
serviço**; a coluna `+serv` soma o serviço de novo. Provas, todas no mesmo
arquivo:

1. `household_total_spend = Σ maslow_spend + durable_spend` e
   `maslow_spend[2..4] = needs_spend`, que é
   `basic_service + life_committed + lux_committed` (`consumption.cpp:1569-1581`).
   No USA dia 10: `needs_spend` = **4,861 M** e `household_service_spend` =
   **4,844 M** — o serviço está **dentro** de `C_base`.
2. Com o serviço dentro, `serviço/C` = **60,57% (USA)** e **52,97% (NGA)**,
   contra o `share_total` do ICP de **60,63%** e **53,40%**. É a própria prova
   de que a coluna `base` é o consumo total.
3. Se `C_base` excluísse serviço, `serviço/C_base` seria `S/N` = 60,57% e o
   water-filling implementado (`S = σ/(1−σ)·N`, `services_demand.h:175-193`)
   pediria 12,3 M, não os 4,844 M medidos — e a sonda não separa "pediu menos"
   de "capou no orçamento". Essa prova sozinha é ambígua; as duas primeiras
   (estrutura do código e soma) decidem.

**Consequência:** valem as colunas `base` e `k_n base`; as colunas `+serv` e
`k_n +serv` do §13.9 (USA 12,74%/0,6021; NGA 27,67%/0,6580) **não são share
de HFCE** e não entram em nenhuma decisão. Os números corretos são:

| Nação | comida/C OFF | comida/C ON (k=0,69) | k_n OFF | k_n ON |
|---|---:|---:|---:|---:|
| USA | **20,45%** | **17,27%** | 0,2822 | 0,3475 |
| NGA | **43,64%** | **42,44%** | 0,3250 | 0,3414 |

Ou seja: o gap de comida **aumenta**, não diminui, quando se usa o
denominador certo — o anchor entrega 3,18 p.p. (USA) e 1,20 p.p. (NGA) de um
gap de 13,7 e 23,5 p.p. contra o alvo. Nada do §13.9 (pins, gates, provas)
muda: muda só a leitura do denominador.

#### 13.10.2 O gap USA/NGA, componente a componente

`F` = comida; `A` = aluguel (`maslow_spend[1]`); `G` = bens + duráveis
(`Σ maslow[2..4] − household_service_spend + durable_spend`); `H` = serviço
das famílias. Tudo em M XGS/dia, dia 10.

**USA — atual (anchor OFF) × ponto fixo §11.2.2 × ICP na mesma `C`:**

| Componente | Atual (OFF) | §11.2.2 (C=11,07) | ICP em C=11,07 |
|---|---:|---:|---:|
| comida `F` | 1,6355 | 1,5609 (14,1%) | **0,7489** (6,77%) |
| aluguel `A` | 1,4931 | não separado | 1,6964 (15,32%) |
| bens/duráveis `G` | **0,0244** | não separado | 1,9128 (17,28%) |
| aluguel+bens | 1,5175 | 2,7991 | **3,6092** (32,60%) |
| serviço `H` | 4,8443 (60,57%) | 6,7100 (60,63%) | 6,7119 (60,63%) |
| **`C`** | **7,9972** | **11,0700** | **11,0700** |

Conta do buraco de **3,0728 M** (ponto fixo − atual):

```
ΔF = 1,5609 − 1,6355 = −0,0746     (a comida já está no nível do desenho)
ΔA+ΔG = 2,7991 − 1,5175 = +1,2816  (cesta não-serviço subdimensionada)
ΔH = 6,7100 − 4,8443 = +1,8657     (serviço abaixo do H do desenho)
ΔC = −0,0746 + 1,2816 + 1,8657 = +3,0727
```

**Onde foram os 3,1 M:** 61% no **serviço** (+1,87 M) e 42% na **cesta
não-serviço** (+1,28 M), com a comida 0,07 M acima do desenho. Mas há uma
segunda inconsistência, mais grave: **o próprio ponto fixo do §11.2.2 não é
ICP-consistente**. Na mesma `C` = 11,07, o ICP exige `F` = 0,749 e
`A+G` = 3,609; o desenho carrega `F` = 1,561 (+0,812) e `A+G` = 2,799
(−0,810). O desenho já embutia o mesmo viés que tenta corrigir, só menor. A
cesta real do jogo está pior: `F` +0,887 M acima do ICP e `A+G` **−2,09 M**
abaixo. A comida não é o problema de **nível**; é o problema de **razão**.

**NGA — atual × §11.2.3 (C=1,20) × ICP na mesma `C`:**

| Componente | Atual (OFF) | §11.2.3 (C=1,20) | ICP em C=1,20 |
|---|---:|---:|---:|
| comida `F` | 0,6005 (43,64%) | 0,6240 (52,0%) | **0,2413** (20,11%) |
| aluguel `A` | 0,0450 (3,27%) | — | 0,2031 (16,92%)* |
| bens/duráveis `G` | **0,0016** (0,12%) | — | 0,1149* |
| aluguel+bens | 0,0466 (3,39%) | **−0,0020** (0%) | **0,3179** (26,49%) |
| serviço `H` | 0,7289 (52,97%) | 0,5780 (48,17%) | 0,6408 (53,40%) |
| **`C`** | **1,3760** | **1,2000** | **1,2000** |

\* divisão ilustrativa pela share de moradia do ICP; ver o alerta da §13.10.3.

O NGA **não tem** buraco de 3,1 M: a `C` atual (1,376) está **acima** do piso
do §11.2.3 (1,200). O defeito é de composição: a comida ocupa 43,6% (alvo
20,1%) e a cesta não-serviço vale 0,047 M contra 0,318 M que o ICP pede na
mesma `C`. O §11.2.3 já declarava isso ("C mínimo com a comida atual, sem
aluguel e sem bens"); o que se acrescenta aqui é a conta do resíduo e a
fórmula que o fecha.

**Em uma frase:** `serviço/C` já está no ICP nos dois países (60,57%/52,97%).
O que sobra é o **split de `N`**: comida demais e bens de menos.

#### 13.10.3 Fórmula fechada da re-âncora (dado, sem constante)

Sejam, por nação `n`, dois shares do **mesmo** arquivo ICP/HFCE e a comida
física já medida:

```
t_n  = share_food_hfce      (food_consumption_shares.json; 161/179 com dado)
σ_n  = share_total          (service_consumption_shares.json; AIC/HFCE, o σ do §14.2)
F_n  = food_spend           (need × preço; o anchor k já aplicado, se houver)
```

A re-âncora é a **segunda identidade de share** (a primeira, do serviço, já
está implementada):

```
C_n = F_n / t_n                              # consumo total implícito
H_n = σ_n · C_n = σ_n/(1−σ_n) · N_n          # serviço (water-filling existente)
N_n = (1 − σ_n) · C_n = (1 − σ_n)/t_n · F_n  # não-serviço (comida + aluguel + bens)
B_n = N_n − F_n = (1 − t_n − σ_n)/t_n · F_n  # cesta não-serviço FORA da comida
```

`B_n` é o alvo de **valor** de aluguel + bens + duráveis. `H_n` é idêntico ao
`S = σ/(1−σ)·N` do C-HH-H — a fórmula do serviço **não muda**; muda o que se
passa como `N`: hoje é o realizado (`food + rent + goods` comprados), com a
re-âncora passa a ser `(1−σ)/t · F`. Não há constante nova: `t` e `σ` são
dado, `F` é necessidade física × preço. `kNeedPerCapita` fica **intocado**.

**Aluguel × bens.** `B_n` é um bloco; o aluguel continua sendo o que o modelo
de moradia produz e os bens são `max(0, B_n − aluguel)`. **Não** se usa a
share de moradia do ICP na fórmula: `h = (hfce − household_without_housing)/
hfce` (USA 15,32%, NGA 16,92%) está em base mista (moradia do AIC × HFCE) e
em **31/161** nações `1 − t − σ − h < 0` — usá-la geraria cesta negativa. Ela
fica publicada como plausibilidade, não como regra. O aluguel que o modelo
não produzir é **dívida declarada do modelo de moradia**, nunca inventada
na cesta.

**Guardas.** `t ≤ 0`, `t ≥ 1`, `F ≤ 0`, `t + σ ≥ 1` ou `NaN` → nação fora da
re-âncora (`no_data`), sem divisão. Cobertura verificada: **161/161** nações
com `t` e `σ` têm `t + σ < 1` (nenhuma degenerada); 16 no_data + SAH/VEN
(INX) ficam fora, como no serviço e na comida.

#### 13.10.4 O que muda na identidade do jogo (decisão do dono)

**Muda a quantidade da cesta, não o preço.** A re-âncora substitui o alvo de
bens/duráveis (hoje frações declaradas da âncora de comida em `needs.json`,
`per_capita_t_month` "estimated") por um alvo de **valor** derivado do
resíduo ICP; a quantidade comprada passa a ser `B_n / custo unitário`, a
preços correntes. O orçamento discricionário (`needs_budget`) continua sendo
o teto: se a renda ou a oferta não cobrirem, a realização fica abaixo do
alvo e o resíduo é publicado. **Nada de dinheiro novo, nada de preço de bens
mexido, nada de `kNeedPerCapita`.**

Consequências que o dono precisa aprovar:

1. **Orçamento.** No USA, `C` = 12,09 M é **88,8%** do disposable medido no
   braço ON (k=0,69; limite superior) — cabe se a poupança-alvo cair de ~52%
   para ≤11% do disposable. No NGA, `C` = 1,49 M é **116,6%** do disposable
   medido: **não cabe**; faltam ~0,21 M (+16,6%) de renda. Sem isso, o NGA
   realiza `C` ≤ disposable e a comida para em ~23,4% (não 20,1%).
2. **Ordem do orçamento.** O código compra bens **antes** do serviço e capa o
   serviço pelo que sobra (`consumption.cpp:1466-1568`). Com a cesta maior,
   essa ordem pode espremer `H` e quebrar `σ`. A implementação tem de
   resolver `B` e `H` **juntos** sob o orçamento (water-filling de dois
   shares) ou financiar `H` = σC antes dos bens. Sem isso a re-âncora troca
   um share quebrado por outro.
3. **Oferta.** `B` é valor; se a produção/importação de bens não entregar a
   quantidade, a realização cai e a comida volta a subir — resíduo de
   **oferta**, declarado, não calibrado.
4. **Preço da comida.** O `k` deixa de ser instrumento do share e passa a ser
   só o **nível**: qualquer `k` fecha o share por construção (`C = F/t`), mas
   `k` escolhe `C`. A 0,69 a `C` do USA vira 16,68 M (123% do disposable);
   a **0,50** (piso de solvência medido) vira 12,09 M. Recomendação: levar o
   fator ao `k_solvency` medido (0,50), não manter 0,69.
5. **Serviço.** `H` sobe por identidade: USA 4,84 → **7,33 M** (+51%), NGA
   0,729 → **0,797 M** (+9%). `R = H/φ` vai a 16,29 / 1,77 M e a folha
   (10,29 / 0,886 M) fica em `h` = **63,2% / 50,0%** — dentro da faixa
   medida 48–69%. O pool não-famílias (`0,55R`) sobe para 8,96 / 0,97 M: o
   gap do H4 aumenta 9% (USA) e 38% (NGA). É o preço de manter σ.
6. **O que NÃO muda:** comida física (need × preço), portão 0,975, regra do
   serviço (`S = σ/(1−σ)N`), IPC/CPI, save (nada é estado; `t`/`σ` vêm da
   definição), e o caminho OFF bit a bit.

Em resumo para decisão: **preço relativo de bens não é a alavanca; a
quantidade/orçamento da cesta é.** A re-âncora dá o alvo certo e o fecha por
identidade; quem decide se ele é realizável é a renda (H1/H3/H4) e a oferta
de bens.

#### 13.10.5 Consistência — qual `k_n` o anchor precisa depois

Por construção `C = F/t`, logo

```
k_n = t·(C − F) / ((1 − t)·F) = t·(F/t − F)/((1−t)F) = 1,000
```

Ou seja, **com a cesta re-ancorada o anchor não precisa cortar preço para
fechar o share**: `k_n = 1` em qualquer `k`. O anchor vira **complementar**
(escolhe o nível `C`; o `k_solvency` = 0,50 é o limite), não o instrumento do
share. O caminho alternativo — **congelar `C` no ponto fixo** e só re-ancorar
a composição — exigiria `k` = **0,458 (USA)** e **0,402 (NGA)**, ambos
**abaixo do piso 0,50/solvência**: rejeitado. É por isso que a re-âncora
**move o ponto fixo** (+9,2% USA, +24,4% NGA a k=0,50), em vez de manter
11,07/1,20.

**Projeção (dia 10; `k`=0,50; aluguel projetado no valor medido do braço ON):**

| Nação | estado | F | aluguel | bens/dur | serviço | C | comida/C | serv/C | C/disp | k_n |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| USA | OFF | 1,636 | 1,493 | 0,024 | 4,844 | 7,997 | 20,45% | 60,57% | 0,509 | 0,2822 |
| USA | ON 0,69 | 1,129 | 1,432 | 0,013 | 3,960 | 6,533 | 17,27% | 60,62% | 0,480 | 0,3475 |
| USA | **re-âncora 0,50** | **0,818** | **1,432** | **2,509** | **7,329** | **12,088** | **6,77%** | **60,63%** | **0,888** | **1,000** |
| NGA | OFF | 0,600 | 0,045 | 0,002 | 0,729 | 1,376 | 43,64% | 52,97% | 0,869 | 0,3250 |
| NGA | ON 0,69 | 0,418 | 0,039 | 0,002 | 0,526 | 0,986 | 42,44% | 53,40% | 0,769 | 0,3414 |
| NGA | **re-âncora 0,50** | **0,300** | **0,039** | **0,356** | **0,797** | **1,493** | **20,11%** | **53,40%** | **1,166** | **1,000** |

Leituras:

- **USA fecha** comida e serviço exatamente (`F/C` = 6,765%, `H/C` =
  60,632%) e sobra 20,76% de bens (ICP 17,28%) porque o aluguel medido
  (11,84% de `C`) está abaixo dos 15,32% do ICP — resíduo do modelo de
  moradia, não da fórmula.
- **NGA fecha as duas shares por construção**, mas `C/disp` = 116,6%: o
  alvo não é realizável sem +16,6% de renda. Com o orçamento capando em
  `disposable`, a projeção realizada é `F/C` ≈ **23,4%** (gap 3,3 p.p.)
  — ainda assim, muito melhor que os 42,4% de hoje.
- **Grupos** (medianas do §13.1/§13.9; multiplicador aproximado
  `C'/C = 0,5/(t + k_n(1−t))`, não linear — o gate mede por nação):

| Grupo | t (mediana) | k_n OFF | `C` × a k=0,50 | `C` × sem anchor (k=1) |
|---|---:|---:|---:|---:|
| LIC | 21,5% | 0,0926 | **1,74×** | 3,48× |
| LMC | 20,0% | 0,2635 | **1,22×** | 2,43× |
| UMC | 14,7% | 0,2819 | **1,29×** | 2,58× |
| HIC | 11,0% | 0,3886 | **1,10×** | 2,19× |
| INX | no_data | — | — | — |

O `k_n` de grupo **colapsa para 1,000** por construção (com alvo); deixa de
ser o diagnóstico. O diagnóstico novo é **`C`/disposable** e
**realizado/alvo da cesta**: LIC/LMC são exatamente onde o orçamento morde
(o NGA é o caso medido). Sem o anchor (k=1), a cesta multiplicaria o consumo
por 2,2–3,5× e não caberia em nenhum grupo — por isso o anchor **fica**, como
controle de nível.

#### 13.10.6 Bordas, o que re-baselina e decisões

**Bordas.** (i) no_data/INX: fora da re-âncora, como no serviço e na comida;
(ii) `1 − t − σ < 0`: não ocorre (0/161), mas a guarda fica; (iii) aluguel >
`B`: bens = 0 e o excedente é declarado; (iv) oferta de bens capa a
realização: share realizado publicado; (v) orçamento capa: idem; (vi) save
antigo: nada muda (nada é estado); (vii) o `aluguel imputado` ausente (§13.6)
continua subestimando o denominador — declarado.

**O que re-baselina (mundo novo).** `C`, `H`, `R`, `h`, a demanda de bens e
de serviço, o pool não-famílias, `C/Y` (USA 72,0% → **78,6%**; NGA 54,7% →
**68,0%**) e a poupança implícita. Comida física, CPI, portão 0,975, save e o
caminho OFF **não** mudam.

**Decisões (com recomendação).**

1. **D-ESC-31 — cesta.** Alvo `B_n = (1 − t_n − σ_n)/t_n · F_n`, derivado dos
   dois shares ICP; nada de constante calibrada. **Recomendo.**
2. **D-ESC-32 — preço de bens.** Não ancorar preço de bens (não há PLI nem
   dado); a quantidade é que sobe. O `k` da comida fica só como nível, no
   `k_solvency` medido (0,50). **Recomendo.**
3. **D-ESC-33 — orçamento.** Realizar `B` e `H` **juntos** sob o orçamento
   (water-filling de dois shares), publicando realizado/alvo; não comprar
   bens antes e capar serviço. **Recomendo.**
4. **D-ESC-34 — aluguel.** Fica com o modelo de moradia; a diferença para a
   share ICP é dívida declarada daquele modelo, não da cesta. **Recomendo.**
5. **D-ESC-35 — ordem e gate.** H1/H3/H4 (renda/envelope) primeiro ou junto:
   sem a renda, o NGA não realiza o alvo. Gate publica `food/HFCE`,
   `service/HFCE`, realizado/alvo e `C`/disposable por nação, além do portão
   0,975. **Recomendo.**

#### 13.10.7 Resposta curta

- **O gap do USA** é 3,07 M: serviço +1,87, cesta não-serviço +1,28, comida
  −0,07. O `C` está abaixo do ponto fixo, mas o defeito dominante é a
  **composição de `N`**: comida 20,45% (alvo 6,77%) e bens/duráveis 0,30%
  (ICP 17,28%). No NGA não há `C` faltando (1,376 > 1,200); falta cesta
  (0,047 vs 0,318) e sobra comida (43,6% vs 20,1%).
- **A fórmula** é `C = F/t`, `N = (1−σ)C`, `H = σC = σ/(1−σ)N`,
  `B = N − F`. Só `t`, `σ` e `F`; nenhuma constante; `kNeedPerCapita`
  intocado.
- **O que muda:** a quantidade/orçamento da cesta de bens (valor derivado,
  preço intacto). Não muda preço de bens, comida física, serviço, CPI, save
  nem o caminho OFF.
- **O `k_n` depois** é 1,000 por identidade: o anchor deixa de ser o
  instrumento do share e fica como controle de nível (k=0,50). Congelar
  `C` no desenho exigiria k=0,458/0,402 — abaixo do piso, rejeitado.
- **Realizabilidade:** USA cabe (88,8% do disposable); NGA **não** (116,6%),
  faltam +16,6% de renda. É a pendência que a re-âncora expõe, não resolve.

#### 13.10.8 Implementação (leva H6, 06/12/2026) — status: implementado atrás de flag

**Escopo.** O mecanismo entrou atrás de `rework.basket_reanchor` (bool, default
`false`) e só age com `day0_realistic` ON (mundo novo). A âncora da comida fica
como está (`0,69`/`k_min` `0,5`, controle de nível) e `kNeedPerCapita` fica
**intocado** (piso físico). Nada é estado: a flag não vai ao save; o realizado e
a carência são derivados todo dia. Nenhuma constante nova e nenhum dado novo —
`t`/`sigma` são os dois arquivos ICP já carregados.

**Fórmula e mecanismo (código).** `services_demand::basket_anchor` (helper puro
em `gdextension/src/sim/services_demand.h`) fecha
`C=F/t`, `N=(1−sigma)C`, `H=sigma*C`, `B=N−F`, `G=max(0,B−aluguel)` com as
guardas do §13.10.3 (`t<=0`, `t>=1`, `F<=0`, `sigma` fora de `[0,1)`,
`t+sigma>=1`, NaN/Inf/budget negativo → `no_data`, sem divisão). Em
`SimCore::allocate_maslow` (`consumption.cpp`), com a flag ON:
`B` é um **valor**; o alvo de bens `G` é distribuído por estrato pelo
`services_demand::water_fill` (mesma regra do serviço: capa no orçamento do
quintil e manda a sobra a quem tem folga) e a **quantidade desejada** é
`G/custo da cesta` aos preços do dia (`level_basket_cost`). O desejo integral
vai ao mercado (`desired`/`latent` = sinal R6b); o orçamento factível limita só
a compra. Onde o orçamento não cobre, `C` é capado em `F+aluguel+budget` e
`B`/`H` caem **juntos** (realização proporcional). O serviço continua
`S=sigma/(1−sigma)*N` sobre o `N` **realizado** (C-HH-H), então `serv/C` não
quebra. Sem dinheiro novo: comprador paga só o realizado, vendedor recebe.

> **Nota (06/12/2026 — §17.11).** A cascata de orçamento já paga a comida
> primeiro (F antes de B/H); o corte de renda só cai em B e H. O colapso de
> comida medido no 90 d do combo G4 **não vinha do orçamento**: vinha do teto
> compartilhado de embarques em `trade.cpp` (nacional/mundial rodam antes de
> `trade_food`). Regra nova: com o combo ON, as duas camadas param em 512,
> reservando o resto para a comida (ver §17.11).

**Publicação.** `Pop.basket_*` (derivado, fora do save) + método
`EconomySim::get_basket_reanchor_info()` e o bloco `basket_reanchor` do status
nacional (só com a flag ON): `basket_target`, `basket_realized`,
`basket_shortfall`, `shortfall_budget` (renda) × `shortfall_offer`
(oferta/estoque), `goods_target/goods_feasible/goods_realized`,
`consumption_target/realized`, `service_target/realized`, `food_over_c`,
`service_over_c`. O caminho OFF é byte a byte o de antes (nenhum campo novo).

**Provas (worktree `G:/projetos/opengs-wt-r6`, HEAD `29b5e740`; commit
`957dc041`).**
- `sim_unit_tests`: **419/419 casos, 14.997 asserções**, exit 0 (6 novos:
  ponto fixo USA 6,77%/NGA 20,11%, guardas, carência LIC/HIC, water-filling,
  integração+conservação, OFF).
- **OFF 10 d:** `trajectory=d5365133` byte-igual (gate
  `G:/opengs_tmp/r6/reancora_gate_off10.json`).
- **RT OFF 31=30+1:** save `7f53cd2e…`/status `634fabfe…`, 0 diffs.
- **RT ON 2 d (basket_reanchor ON):** save `00252b6e…`/status `0549debd…`,
  0 diffs (o RT ON 31 tem o resíduo de 1 ulp pré-existente do §15.6-A(f);
  não é desta leva e não piorou a classe).
- **Sonda ON 10 d** (`G:/opengs_tmp/r6/reancora_on10.json`, 179 nações,
  anchor 0,69 + basket_reanchor ON):
  - **Alvo** `t` = **6,77% (USA)** / **20,11% (NGA)** — o alvo é exato por
    construção (`C=F/t`). `serv/C` **60,62%/53,37%** contra `sigma`
    60,63%/53,40% (ICP intacto; controle anchor-ON sem re-âncora dá o mesmo
    `serv/C`, deltas por grupo ≤0,2 p.p.). `disposable` 13,63 M/1,204 M
    (não caiu).
  - **Realizado** `food/C` 17,22%/42,47%: a cesta `B` (5,44 M/0,55 M) não é
    realizável porque **a oferta de bens não entrega** (`b_desired`
    4,44 M/0,62 M vs `b_sold` 18,5 k/1,6 k = 0,4%/0,25%) e o alvo `C`
    (16,68 M/2,08 M) excede o orçamento/salário-alvo (`C_real`
    6,55 M/0,99 M). A carência é **publicada**: `shortfall_share`
    73,3%/92,6%, `shortfall_budget` 1,66 M/0,44 M (renda) e
    `shortfall_offer` 2,33 M/0,07 M (oferta). É a leitura do §13.11, não
    calibração: o alvo agora está certo; realizá-lo é H1/H3/H4 + oferta.
  - Grupos (mediana, alvo × realizado): LIC 21,5%×73,4%, LMC 20,0%×45,4%,
    UMC 14,8%×33,8%, HIC 11,0%×18,8%; `serv/C` 21,0/48,4/52,6/60,4%.

**Commits.** Código `957dc041` (flag/helper/consumo/status/harness/testes);
docs em commit separado. Sem merge/push.

---

### 13.11 Viabilidade da re-âncora — medição (05/12/2026)

> **Escopo:** medição pré-implementação da pendência declarada no §13.10 ("medir
> o disposable a k=0,50 e a oferta de bens"). **Nenhuma regra, dado, save, flag
> ou gate foi alterado.** Uma sonda de 10 d (`tools/day0_probe_test.gd`,
> `--nations=all`, anchor ON 0,69 = `--food-price-anchor=1`) rodou sob
> `G:/opengs_tmp/r6/run_locked.ps1` no HEAD `9de67955`. O probe ganhou um bloco
> de **leitura** (`b_*`) que soma, por nação, o desejo/oferta/venda do mercado de
> bens finais, a capacidade instalada e a fila de obras. Artefatos em
> `G:/opengs_tmp/r6/`: `reancora_probe.json` (bruto), `reancora_viabilidade.py`
> e `reancora_viabilidade.json` (pós-processado). **Único arquivo de jogo
> tocado:** `tools/day0_probe_test.gd` (leitura) e este documento. `t`/`σ` vêm
> de `food_consumption_shares.json` / `service_consumption_shares.json`
> (161/179 com dado; 0/161 degeneradas em `t+σ≥1`).

**Fórmula (idêntica ao §13.10.3, sem constante).** `C(k)=F(k)/t`,
`F(k)=F(0,69)·k/0,69`, `N=(1−σ)C`, `H=σC`, `B=N−F`, alvo de bens
`= max(0, B − aluguel)`. A projeção a `k=0,50` escala `F` (e `C`) por
`0,50/0,69`; o `disposable` (renda) é o da sonda e não depende de `k`. O cálculo
**reproduz o §13.10** no build pré-C1-C4 (`h5_sonda_on`): USA **88,8%**, NGA
**117,7%** (o §13.10 publicou 116,6% com `F` 0,02% menor) — a fórmula está fechada.

**Confundidor declarado.** O HEAD inclui os fixes ILO C1-C4 (`2d820c6f`), que
**derrubaram a folha de serviços** e, com ela, o `disposable`, sobretudo em
LIC/LMC (NGA: emprego 8,86 M → 19,04 M e folha de serviço paga 684 k → 38 k;
`disposable` −34,5%). Para não atribuir à re-âncora um efeito que é do C1-C4, as
tabelas trazem **duas colunas**: HEAD (mundo atual) e pré-C1-C4 (mesmo `C`-alvo,
`disposable` do `h5_sonda_on`).

**Custo/disposable por grupo (k=0,50; razão `C/disposable`):**

| Grupo | nações c/ dado | cabem | razão mediana (HEAD) | razão mediana (pré-C1-C4) | alvo de bens / capacidade instalada |
|---|---:|---:|---:|---:|---:|
| LIC | 25 | 1 | **3,847** | 1,485 | 1,44 M / **0** |
| LMC | 41 | 8 | **1,691** | 1,246 | 6,79 M / 2,58 M = **0,38** |
| UMC | 43 | 6 | **1,440** | 1,197 | 9,51 M / 5,05 M = **0,53** |
| HIC | 52 | 41 | **0,721** | 0,680 | 7,12 M / 0,65 M = **0,09** |
| INX | 0 | — | — | — | — |
| **Mundo** | **161** | **56** | **1,325** | **1,104** | **24,86 M / 8,28 M = 0,33** |

Razão agregada (ΣC / Σdisposable): HEAD **1,189**; pré-C1-C4 **1,048**. Veredito
estrutural: **só HIC cabe** (41/52 agora, 42/52 no build pré-fix); **LIC/LMC/UMC
não cabem nem no build pré-C1-C4** (medianas 1,49 / 1,25 / 1,20) — o C1-C4 só
aumenta o tamanho do buraco, não muda o sinal.

**USA e NGA (os dois casos medidos do §13.10):**

| Nação | disposable HEAD | C(0,50) | razão HEAD | razão pré-C1-C4 | §13.10 |
|---|---:|---:|---:|---:|---:|
| USA | 12,817 M | 12,088 M | **0,943 (cabe)** | 0,888 | 0,888 |
| NGA | 0,839 M | 1,508 M | **1,798** | 1,177 | 1,166 |

**Onde não cabe, o que domina o excesso.** `C(0,50)` decompõe em
`F + aluguel + bens + H`; `H=σC` (σ≈0,5–0,6) é o **maior termo em todos os
casos** — no NGA, `H/disp = 0,96`, bens 0,45, comida 0,36, aluguel 0,03. O
excesso é, portanto, **dominado pelo serviço** (a identidade `H=σC` já
implementada), e o **bloco novo** que a re-âncora acrescenta é o de **bens**: no
NGA ele sai de ~0,002 M realizados para **0,376 M** de alvo (`B − aluguel`).
No topo dos piores, o driver é `service` em 7 de 10 e `goods` em TCD/SDN/GMB.

**10 piores casos (HEAD, k=0,50; `C`/disposable; XGS/dia):**

| # | Nação | Grupo | razão | C(0,50) | disposable | déficit | driver |
|---:|---|---|---:|---:|---:|---:|---|
| 1 | BDI | LIC | 18,46 | 70,8 k | 3,8 k | 67,0 k | service |
| 2 | TZA | LMC | 10,40 | 629,4 k | 60,5 k | 568,9 k | service |
| 3 | MOZ | LIC | 7,12 | 159,8 k | 22,4 k | 137,4 k | service |
| 4 | ZWE | LMC | 5,70 | 125,2 k | 22,0 k | 103,2 k | service |
| 5 | TCD | LIC | 5,52 | 63,3 k | 11,5 k | 51,8 k | goods |
| 6 | RWA | LIC | 5,42 | 95,2 k | 17,6 k | 77,7 k | service |
| 7 | SDN | LIC | 5,35 | 303,8 k | 56,8 k | 247,1 k | goods |
| 8 | TGO | LIC | 5,35 | 125,9 k | 23,5 k | 102,4 k | service |
| 9 | UGA | LIC | 5,02 | 223,1 k | 44,4 k | 178,7 k | service |
| 10 | GMB | LIC | 4,43 | 46,2 k | 10,4 k | 35,8 k | goods |

(deficit = `C − disposable`. Os 10 piores são LIC/LMC: é onde o C1-C4 pesa mais.)

**Oferta de bens — a produção atual cobre a demanda `B` re-ancorada? NÃO.**

Mundo, dia 10 (mesmo mundo das tabelas): alvo de bens re-ancorado **24,86 M**;
capacidade instalada das firmas de bens **8,28 M** (razão **0,33**); capacidade
**em obra** (fila R6b) **36,8 k**; **produção realizada** (utilização ×
capacidade, ao preço do mercado) **0,31 M** — razão realizada/alvo **0,011**.
Ou seja, **antes da re-âncora** a demanda corrente já está **1,1%** atendida
(oferta 0,31 M contra desejo 27,66 M). A indústria de bens finais está
**ociosa** (capacidade > 0, produção ≈ 0: falta insumo/trabalhador/rampa) — não
é só falta de fábrica.

Por categoria (16 bens finais, `b_goods_set` do probe): **só 5 têm produtor
semeado no mundo** — `clothes` (16 nações), `shoes` (11), `phone` (6),
`computer` (6), `gasoline` (66). **11 não têm produtor em nação nenhuma**, e 5
delas já carregam desejo corrente (6,46 M): `medicine`, `jewelry`, `alcohol`,
`car`, `furniture`; as outras 6 (`antibiotics`, `vaccines`, `appliances`,
`drone`, `luxury_furniture`, `premium_spirits`) têm desejo e oferta ≈ 0.

Por grupo (capacidade instalada / alvo re-ancorado, agregado): LIC **0,00**
(0 de capacidade), LMC **0,38**, UMC **0,53**, HIC **0,09**; mediana por nação
**0** em LIC/LMC/UMC e **0,012** em HIC. Nenhum grupo cobre. HIC surpreende para
baixo porque é produtor de poucas categorias (clothes/computer) e a demanda `B`
é larga — a cobertura agregada mundial (0,33) é puxada por CHN/IND/BRA.

**O canal existe e não cria dinheiro novo.** A lacuna vira fila de obras/vagas,
não moeda:

1. **R6b — `investment_endogenous_industry`**
   (`gdextension/src/sim/industry_investment.cpp`): orça a partir de **retenção
   de lucro industrial** (`monthly_budget(city.industry_profit_month, …)`),
   escolhe candidatos pela **escassez/desejo do mercado** (`market.shortage`,
   `share_unmet`) e financia com **caixa do dono + sobra de poupança + crédito
   bancário** (`plan_funding`; `bank::lend`/`crisis::borrow_city` = **empréstimo**,
   não emissão), debita `industry_debit_owner`, cobra `charge_households(savings)`
   e cria `ConstructionProject` (`industry_expansion=true`) com **vagas de
   construção** e rampa de capacidade (`kServiceInvestmentBuildDays`/`kRampDays`).
2. **Produto sem fábrica** (os 11 acima): planta nova é **ação de construção**
   (`actions.cpp`) emitida pela IA de governo/grupos (`ai_government.cpp`
   `ai_emit_build`, com `build_gate` de cooldown e teto por tipo). O próprio
   status declara o desenho: *"publicar `desired` permite a fábrica nascer onde há
   demanda real"* (`status_cache.cpp`, F3).

Portanto a re-âncora **não exige dinheiro novo**; exige **tempo, insumo e mão de
obra** para a fila andar. No dia 10 a fila é de só **36,8 k** (≈0,15% do alvo): o
gargalo é a **velocidade do investimento** e a **utilização** das plantas já
semeadas, não a ausência de canal.

**Sumário para a decisão do dono (5 linhas).**

1. **Cabe em HIC** (41/52; mediana 0,72; USA 0,94), com o serviço dominando o custo.
2. **Não cabe em LIC/LMC/UMC** nem no build pré-C1-C4 (medianas 1,49 / 1,25 /
   1,20; mundo 1,05); no HEAD atual piorou para 3,85 / 1,69 / 1,44 (mundo 1,19).
3. **Onde não cabe, o serviço (`σC`) é o maior termo**; o bloco **novo** é o de
   **bens**, que hoje vale ~0 e a re-âncora pede `B − aluguel`.
4. **A oferta de bens não cobre**: 11/16 categorias não têm produtor em lugar
   nenhum; capacidade instalada cobre 33% do alvo e a produção realizada 1,1%.
5. **O canal R6b/IA existe e não imprime dinheiro** (retenção + poupança +
   crédito, obra com vagas e rampa); a re-âncora exige fila/tempo/insumo, não
   dinheiro novo — e o `disposable` do HEAD está deprimido pelo C1-C4, a
   corrigir à parte.

---

## 14. SUSTENTAÇÃO — por que o circuito do ponto fixo não fecha no dia a dia

### 14.0 Método, escopo e o que não foi tocado

- **Worktree:** `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`,
  HEAD `8cae28e2` (gate 10 d pós-fix). Nenhuma regra, dado ou cena foi
  alterada nesta leva: o diagnóstico é uma sonda de leitura.
- **Sonda:** `G:/opengs_tmp/r6/escala_sust_diag.gd` (cópia do boot do
  `tools/day0_probe_test.gd`, sem alterar o boot), rodada headless com as
  flags do gate realista: `people.*` + R1/R2/R3/R4 + R6a +
  `services_demand` + `informality_endogenous` + `underemployment` +
  `investment_endogenous` + `investment_endogenous_industry` +
  `day0_realistic` + `service_tail_aggregate`; 11 estados (dia 0 a 10),
  10 ticks, **70–84 s** de parede, 5,5 MB de JSON.
- **Dump:** `G:/opengs_tmp/r6/escala_sust_diag.json`; séries por cidade
  agregadas por nação (EUA/NGA) e mundo. O log fica em
  `escala_sust_diag.log`; a sonda de 3 dias que fecha a aritmética do
  salário (`gdp`, `service_jobs_filled`, salário por posto) é
  `escala_sust_diag2.json`.
- **Campos medidos:** `pop.*` (emprego/desemprego/renda/gasto/poupança),
  `service_jobs*` (formal/legado/postado/preenchido), a folha cheia e paga,
  o atraso C1, a receita decomposta (famílias/B2B/governo/exportação/
  frete/construção), `service_cash`, preço/atendimento e o salário-âncora.
  `get_services_detail` já publica o livro completo (§ESCALA leva 1);
  nenhum campo novo de contrato foi necessário.
- **Duas ressalvas de leitura, declaradas:**
  1. o **3,886% do dia 0** é o alvo do seed do NGA, **não** o ILO
     publicado. O seed calcula o desemprego formal com
     `nation_informal_base` 93,15% (`day0_realistic.cpp:285-302`), mas a
     métrica lê o `informal_share` B7 vigente (80,58%). O NGA publica
     **11,02%** no dia 0; o mundo publica **6,54%**. O alvo de 3,886% só
     apareceria com a absorção de 93,15%.
  2. o gate 10 d publica ILO global **20,9098%** com peso por **nação**;
     a tabela abaixo pondera por **população da cidade** e fecha em
     **22,09%**. A diferença é de peso (cidade × nação), não de sinal;
     a forma da curva é a mesma.
- **O que é estimado:** o status não publica contratações/demissões
  diárias. A coluna “contr./sep” usa `Δemprego + 0,02/30 × emprego` como
  contratação implícita e `0,02/30 × emprego` como separação natural
  (taxa mensal declarada em `employment.h:40-42`); o dia 1 é marcado como
  “semente” porque o Δ inclui a re-semeadura, não um fluxo.

### 14.1 A tabela diária

#### EUA (milhões de XGS/dia; % = taxa)

| dia | ILO% | E | U | vagas postas | folha full | paga | atraso C1 | pago% | receita | famílias | B2B | gov | export | caixa | gasto serv | H | gasto/H | comida | comida% | Δpoup | contr./sep (k/dia) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 4,28 | 61,39 | 3,18 | 0,00 | 0,00 | 0,00 | 0,00 | — | 7,14 | 0,00 | 3,95 | 3,19 | 0,00 | 19,32 | 0,00 | 0,00 | — | 0,00 | — | — | — |
| 1 | 20,77 | 49,15 | 15,41 | 0,00 | 4,21 | 4,21 | 0,00 | 100 | 13,27¹ | 0,48 | 3,95 | 3,19 | 0,03 | 22,72 | 0,48 | 2,74 | 0,17 | 1,64 | 77,3 | +2,84 | semente / 0,04 |
| 2 | 20,82 | 49,12 | 15,45 | 5,95 | 32,43 | 22,76 | 9,67 | 70,2 | 7,69 | 0,84 | 3,59 | 3,19 | 0,06 | 7,50 | 0,84 | 21,15 | 0,04 | 1,64 | 51,1 | +21,62 | 0,0 / 32,8 |
| 3 | 20,77 | 49,09 | 15,48 | 5,18 | 32,20 | 7,54 | 24,66 | 23,4 | 7,61 | 0,76 | 3,39 | 3,19 | 0,25 | 7,50 | 0,76 | 21,00 | 0,04 | 1,64 | 52,3 | +6,52 | 0,4 / 32,7 |
| 5 | 20,62 | 49,02 | 15,54 | 6,59 | 31,70 | 7,56 | 24,14 | 23,9 | 7,52 | 0,74 | 3,31 | 3,19 | 0,22 | 7,63 | 0,74 | 20,68 | 0,04 | 1,64 | 52,5 | +6,54 | 0,9 / 32,7 |
| 10 | 20,34 | 48,86 | 15,70 | 8,33 | 30,42 | 7,66 | 22,76 | 25,2 | 7,07 | 0,72 | 2,79 | 3,19 | 0,25 | 7,13 | 0,72 | 19,84 | 0,04 | 1,64 | 52,9 | +6,68 | 0,4 / 32,6 |

¹ O dia 1 inclui **5,61 M** de receita de construção (one-off). A receita
recorrente do dia 1 é ~7,66 M; o dia 2 já é a régua limpa.

#### NGA (milhões de XGS/dia; % = taxa)

| dia | ILO% | E | U | vagas postas | folha full | paga | atraso C1 | pago% | receita | famílias | B2B | gov | export | caixa | gasto serv | H | gasto/H | comida | comida% | Δpoup | contr./sep (k/dia) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 11,02 | 8,56 | 11,22 | 0,00 | 0,00 | 0,00 | 0,00 | — | 0,05 | 0,00 | 0,03 | 0,02 | 0,00 | 2,43 | 0,00 | 0,00 | — | 0,00 | — | — | — |
| 1 | 13,13 | 6,40 | 13,38 | 0,00 | 0,28 | 0,28 | 0,00 | 100 | 0,06 | 0,005 | 0,035 | 0,022 | 0,00 | 2,69 | 0,005 | 0,18 | 0,03 | 0,72 | 99,3 | -0,29 | semente / 0,006 |
| 2 | 13,15 | 6,40 | 13,38 | 0,05 | 0,71 | 0,71 | 0,00 | 100 | 0,18 | 0,113 | 0,034 | 0,022 | 0,00 | 2,58 | 0,113 | 0,46 | 0,24 | 0,72 | 83,7 | +0,66 | 0,6 / 4,3 |
| 3 | 13,14 | 6,40 | 13,39 | 0,08 | 0,71 | 0,71 | 0,00 | 100 | 0,18 | 0,112 | 0,034 | 0,022 | 0,00 | 2,49 | 0,112 | 0,46 | 0,24 | 0,71 | 83,6 | +0,64 | 1,0 / 4,3 |
| 5 | 13,18 | 6,39 | 13,40 | 0,15 | 0,70 | 0,63 | 0,07 | 90,0 | 0,18 | 0,108 | 0,034 | 0,022 | 0,00 | 2,41 | 0,108 | 0,46 | 0,23 | 0,70 | 83,7 | +0,60 | 0,2 / 4,3 |
| 10 | 13,00 | 6,37 | 13,46 | 0,26 | 0,70 | 0,41 | 0,28 | 59,3 | 0,14 | 0,068 | 0,022 | 0,022 | 0,00 | 3,51 | 0,068 | 0,45 | 0,15 | 0,60 | 85,9 | +0,29 | 0,2 / 4,3 |

#### Mundo (soma das 179 nações; milhões)

| dia | ILO% | E | U | folha full | paga | receita | famílias | B2B | gov | export | caixa | gasto serv | comida |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 6,54 | 834,68 | 167,25 | 0,00 | 0,00 | 41,07 | 0,00 | 22,73 | 18,33 | 0,00 | 177,72 | 0,00 | 0,00 |
| 1 | 22,09 | 546,18 | 455,83 | 34,93 | 34,93 | 78,12 | 4,91 | 22,83 | 18,33 | 0,13 | 194,03 | 4,91 | 29,32 |
| 2 | 22,10 | 545,82 | 456,30 | 118,69 | 104,63 | 48,12 | 7,93 | 20,72 | 18,33 | 0,46 | 143,33 | 7,93 | 29,36 |
| 3 | 22,11 | 545,47 | 456,80 | 118,35 | 72,24 | 48,86 | 7,76 | 20,85 | 18,33 | 1,05 | 124,96 | 7,76 | 29,13 |
| 5 | 22,05 | 544,77 | 457,71 | 117,24 | 56,60 | 48,63 | 7,14 | 19,81 | 18,33 | 0,88 | 114,07 | 7,14 | 28,66 |
| 10 | 22,00 | 543,00 | 460,09 | 113,63 | 48,11 | 48,57 | 6,33 | 18,55 | 18,33 | 0,86 | 119,04 | 6,33 | 27,66 |

**Leitura de uma linha:** o ILO do mundo salta **6,54% → 22,09% no dia
0→1** e depois fica **plano** (22,09 → 22,00 no dia 10). O EUA salta
4,28 → 20,77 (+16,49 p.p.); o NGA 11,02 → 13,13 (+2,11 p.p.). A folha
cheia do mundo salta **34,93 → 118,69 M no dia 1→2** (3,4×) e a receita
**cai** de 78,12 → 48,12 M. O “derretimento” não é gradual: são **dois
degraus** (dia 1 e dia 2) e um platô. O resto da tabela é a conta dessa
fratura.

**Implementação (05/12/2026):** os quatro contratos do §14.6
(C-EMP-SEED, C-WAGE-SEED, C-H4-DENOM, C-MATCH) foram implementados e
medidos. A série diária antes/depois, os gates e a pendência da Leva B
estão no **§14.8**.

### 14.2 A cadeia do vazamento, elo por elo

#### Elo 0 — dia 0→1: o E0 do seed não é estoque de vagas

O seed grava `pop.employed = L × (1 − u_ILO)` e distribui os postos
ILO por setor (`day0_realistic.cpp:277-302`), mas o primeiro
`labor_day` **re-semeia as células de emprego a partir das vagas**
(`labor.cpp:636-649`): `vacancy_seed = vagas de serviço × service_power
+ vagas das construções`. A restauração só devolve o **estoque de
serviço** (`(service_jobs − postado) × power`), não os postos
indústria/agricultura do ILO. O que não tem vaga vira desemprego **em
um dia**:

- **EUA:** E 61,39 → **49,15 M** (−12,24 M); o ILO 4,28 → **20,77%**.
  A perda é ≈ os postos ILO de indústria (11,74 M) + agricultura
  (0,94 M) = **12,68 M** — o que não virou vaga de construção. O
  `service_jobs` de serviço (49,12 M) é o que sobra; as construções
  contribuem **0,03 M**.
- **NGA:** E 8,56 → **6,40 M** (−2,15 M); o ILO 11,02 → **13,13%**.
  Aqui a perda é o **`service_power` 0,672** aplicado ao estoque de
  serviço (9,47 M × 0,672 = 6,37 M), não a indústria/agricultura. O E0
  formal (8,56 M) e o estoque de serviço total (9,47 M) já eram contas
  diferentes no dia 0.
- **Mundo:** E 834,68 → **546,18 M** (−288,5 M, −34,6%); U +288,6 M. O
  ILO sobe **+15,55 p.p. em um tick**. Depois, o mesmo estoque só decai
  pela separação natural (0,02/mês): −0,09 p.p. em 9 dias.

**Este é o primeiro elo que quebra e o maior.** O ponto fixo §11.2 nunca
é testado: no primeiro tick o mundo já não está no E0 que o desenho
publicou. O conserto pós-dieta do formal (`af7cebbb`/`17cacb51`) corrigiu
a **publicação** (`service_jobs_formal`), mas não esta re-semeadura — por
isso o ILO não caiu.

#### Elo 1 — dia 1→2: o w_s do seed não é o salário que o tick paga

O seed grava `city.service_wage = w_s` (`day0_realistic.cpp:281`), mas a
folha usa `pop.wage_by_level` (`labor.cpp:845-847`), que é semeado por
`apply_labor_profile` (`labor.cpp:1400`) e **reancorado no fechamento do
primeiro dia** por `update_wages` (`sim_core.cpp:1559`; regra em
`labor.cpp:1189-1324`): `wage_bill_target = labor_share × city.gdp ×
produtividade`, dividido por `filled_by_slot`. O `w_s` do seed **nunca
entra na folha**. Resultado:

- **EUA:** folha cheia **4,21 → 32,43 M** (+671%); por posto
  **0,0856 → 0,6603** (7,7×); o `w_s` do desenho era **0,2095**. O dia 1
  paga com o palpite inicial (`kLaborWageInitial`); o dia 2 paga com a
  âncora de TFP. A folha cheia é **3,15× o P do §11.2** (32,43 vs
  10,29 M).
- **NGA:** folha cheia **0,28 → 0,71 M** (+155%); por posto
  **0,0313 → 0,0748**. O P do tick (0,71 M) fica perto do desenho
  (0,886 M), mas **11,6×** o capital de giro que o seed reservou
  (0,061 M, ver elo 2).

**Este é o primeiro elo financeiro.** A partir do dia 2, a receita
(7,69 M EUA / 0,18 M NGA) não paga a folha cheia (32,43 / 0,71 M); o
caixa paga o que dá e o resto vira C1.

#### Elo 2 — o seed financia W/H4 na base **formal**; o tick paga na base **total**

O seed calcula o capital de giro e o alvo H4 sobre `formal_jobs`
(`day0_realistic.cpp:306-382`): `working_capital = formal_jobs × w_s`;
`R = working_capital / 0,69`; `H4 = 0,55 × R`. O tick paga a folha sobre
`city.service_jobs` **total** (`labor.cpp:955-956`), que inclui o split
informal. A base é a mesma só quando a informalidade é pequena:

- **EUA:** formal 42,73 M / total 49,12 M = **87,0%**. W = **8,95 M**
  (vs P do desenho 10,29 M); H4 = **7,135 M** (vs desenho 8,21 M).
  O dia 0 paga exatamente **7,136 M** de B2B+governo — o alvo formal,
  não o do §11.2. O caixa do dia 0 (19,32 M) é maior que W, então a
  **transferência de capital de giro é 0** (o desenho previa 9,40 M a
  partir de um caixa de 0,90 M; o caixa real é 19,32 M).
- **NGA:** formal 0,649 M / total 9,47 M = **6,8%**. W = **0,061 M**;
  H4 = **0,0484 M** (vs desenho 0,706 M). O dia 0 paga exatamente
  **0,0484 M** de B2B+governo. O tick paga **0,70 M** de folha: o seed
  financia **8,6%** de um dia de folha. O caixa de 2,43 M (herdado do
  mundo anterior) mascara o buraco por ~4 dias; depois o C1 aparece
  (dia 6: 62,7% pago; dia 10: 59,3%).

**Este é o elo que explica o NGA.** O 14,6× entre o desenho (0,706 M) e
o alvo semeado (0,0484 M) não é um pool que “não flui”: é um alvo
**re-baselizado** pelo split formal/informal, enquanto a folha do tick
continua na base total. O H4 efetivo do NGA é **116% do alvo semeado**
(0,056 / 0,0484) — flui; o alvo é que é 6,8% do desenho. No EUA o H4
flui **100% → 84%** do alvo semeado (7,14 → 6,0 M no dia 10), capado
pela liquidez das firmas; não é o ladrão principal.

#### Elo 3 — as famílias não gastam H

O seed financia só os 55% não-famílias; os 45% (H) ficam por conta da
regra de consumo. Ela não os produz:

- **EUA:** H semeado = 0,45 × 12,973 = **5,84 M/dia**. O gasto de
  serviço medido é **0,48 M (dia 1) → 0,84 M (dia 2) → 0,72 M (dia 10)**
  — **8–12% do H semeado**. Contra o H implícito na folha do tick
  (0,45 × P/0,69 = 21,15 M no dia 2), é **4%**. O gasto total das
  famílias é 3,09 M; comida 1,64 M (53%); a poupança **cresce 6,5 M/dia**
  com um `disposable` de 9,7 M. O consumo não gasta H porque
  `needs_budget = caixa − reserva de comida − aluguel − poupança-alvo`
  (`consumption.cpp:900-938`) e o envelope Maslow só converte uma fração
  do que sobra em serviço (`consumption.cpp:1276-1421`). **φ não é um
  parâmetro do consumo; é um resultado.** O §11.2 tratou φ como escolha;
  o consumo não lê φ.
- **NGA:** H semeado = 0,45 × 0,088 = **0,0396 M/dia** (o desenho usa
  0,578 M na base total). O gasto de serviço medido é **0,0049 → 0,113
  → 0,068 M** — **12% do H semeado** no dia 1, 24% no dia 2; comida é
  **84–99%** do gasto total. O H do desenho (0,578 M) é 14,6× o H
  semeado; o gasto real é 0,7–20% dele.

**Este é o maior vazamento de receita do EUA:** −5,1 M/dia (H 5,84 →
0,72); no NGA, −0,035 M/dia contra o H semeado (ou −0,46 M contra o
desenho). A comida e a poupança são os dois canais que absorvem o
orçamento; o timing do pagamento é secundário (elo 4).

**Causa exata (fechada na leva B, 05/12/2026).** O envelope D1 existia e
rodava, mas era aplicado ao **orçamento discricionário** (`target` dos
degraus 2..4), não ao consumo total. O serviço era carvado de dentro da
cesta de bens: `service_money = share_l × target_l`, com `Σ target_l`
excluindo comida e aluguel. O agregado batia `σ` do *orçamento*, nunca
`σ` do consumo — EUA dia 10, `pop.service_spend` 0,618 M sobre um consumo
de 3,683 M = **16,8%**, contra o `share_total` ICP de **60,6%**. A segunda
metade do erro é a agregação: `S/(S+N)=σ` é da **cidade**, não de cada
quintil. Aplicada por quintil, o pobre bate no teto de renda e o rico
(com N pequeno) não puxa o total; a soma ficava em **53,2%** no dia 10.
O conserto (C-HH-H, §14.9) deriva o total do consumo agregado,
`S = σ/(1−σ)·N`, com o serviço **aditivo** aos bens, e distribui por
water-filling com teto de orçamento por estrato. Comida, aluguel e
poupança-alvo continuam pagos primeiro; nenhuma constante nova.

#### Elo 4 — C1: a receita chega, mas depois e menor que a folha

A folha é paga no **início** do dia, do caixa de ontem; a receita chega
**depois** (consumo/serviços/comércio). O capital de giro precisa cobrir
um dia de folha:

- **EUA:** caixa 19,32 M (dia 0, > W 8,95; sem transferência) → 22,72 M
  (dia 1) → **7,50 M** (dia 2) e fica em 7,1–7,6 M. Isso é **0,23 dia**
  da folha cheia (32,4 M). O pago cai de 100% (dia 1) para **70,2%**
  (dia 2) e **23–25%** (dia 3–10); o atraso C1 fica em **22,8–24,7 M/dia**
  (76–77% da folha).
- **NGA:** caixa 2,43 M → 3,51 M; como a folha é 0,70 M, isso é **3,4–5
  dias**. O setor paga 100% até o dia 4; depois **90% (dia 5), 63% (dia
  6), 59% (dia 10)**; o C1 fica em 0,07–0,28 M/dia.

**O C1 não é um choque de caixa inicial; é estrutural.** O caixa do EUA
cobre menos de um dia da folha reancorada; o do NGA cobre quatro dias
porque herdou 2,43 M do mundo anterior. A receita chega a tempo no
sentido contábil (o dia fecha), mas **não chega a tempo de pagar a folha
do mesmo dia**: o buffer é menor que um dia de P. Não há demissão por
falta de caixa no modelo — o C1 é passivo (`service_wage_arrears`), não
layoff. A falta de caixa reduz `V_posted` (D6), não aumenta separação.

#### Elo 5 — matching: as separações naturais não são repostas

`V_posted` cresce (EUA 5,95 → 8,33 M; NGA 0,045 → 0,258 M), mas as
contratações medidas são **≈0**: EUA 0,0–1,1 mil/dia contra
**32,6 mil/dia** de separação natural; NGA 0,2–4,6 mil/dia contra
**4,25 mil/dia**. O emprego cai exatamente à taxa de separação
(EUA −32 mil/dia; NGA −4 mil/dia). A causa é semântica: `V_posted` é um
fluxo de **vagas novas**, mas `employment::step` o trata como **estoque
total de vagas** e subtrai o emprego existente (`labor.cpp:678-709`;
`employment.h:394-429`). Com 49 M empregados e 6–8 M de `V_posted`,
`open_slot = 0`; não há contratação. O canal de matching está **morto
por construção**, não por falta de caixa.

O efeito em 10 dias é pequeno (EUA −0,5% da força; NGA −0,7%), mas é o
gotejamento que, em 90 dias, leva o ILO de ~20% para ~29% no R6b. Não é
a fratura principal; é a ausência de reposição.

#### Elo 6 — preço, demanda e o que mais o dia a dia revelou

- **Atendimento sobe, preço não explode:** `served_share` EUA 36,9% →
  89,0%; NGA 45,5% → 61,4%. O `demand_money` fica em ~7,2 M (EUA) e
  ~0,086 M (NGA). A demanda de serviço é **limitada por caixa**, não por
  preço; não há espiral de preço em 10 dias.
- **NGA tem `service_power` 0,672:** só 67,2% dos postos de serviço são
  energizados; o `service_jobs_filled` é 6,37 M de 9,47 M. O EUA tem
  power 1,0. Isso explica a perda do dia 1 no NGA e parte do P menor.
- **O dia 1 do EUA tem um one-off de construção de 5,61 M**; a receita
  recorrente é ~7,66 M. Não ler o dia 1 como run-rate.
- **A transferência de capital de giro é 0** nos dois países (caixa >
  W formal). O desenho previa 9,40 M no EUA a partir de um caixa de
  0,90 M; o caixa real é 19,32 M. O “W de um dia” do §11.2.4 não é o
  buffer que o mundo tem.
- **O ILO do NGA no dia 0 é 11,02%, não 3,886%** (ver §14.0). O alvo do
  seed não é o publicado; a diferença é a base de informalidade usada no
  desemprego formal (93,15%) contra a que a métrica lê (80,58%).

### 14.3 O elo que quebra primeiro

Em ordem de **causalidade**, não de tamanho:

1. **Dia 0→1 — re-semeadura do emprego (elo 0).** É a primeira fratura e
   a maior: o E0 do seed não é o estoque de vagas do tick; 12,24 M de
   postos ILO do EUA (indústria+agricultura) e 2,15 M do NGA (serviço ×
   power) viram desemprego em um tick. O ILO do mundo salta 15,55 p.p. e
   fica plano depois. **Sem esse elo, o mundo começaria em 4,28% (EUA) /
   11,02% (NGA) e não em 20,8% / 13,1%.**
2. **Dia 1→2 — re-âncora do salário (elo 1).** É a primeira fratura
   **financeira**: o `w_s` do seed não é o salário que a folha usa; o
   `update_wages` reancora em ~0,46 (âncora) / 0,66 (folha por posto) e
   a folha cheia do EUA salta 4,21 → 32,43 M (3,15× o P do desenho). A
   partir daí o C1 é permanente.
3. **Dia 1+ — H das famílias (elo 3).** Não é um “break” de um dia; é
   um vazamento contínuo: o consumo produz 8–12% do H semeado. É a maior
   perda de **receita** (EUA −5,1 M/dia; NGA −0,035 M/dia contra o H
   semeado).
4. **Dia 0+ — base formal × total (elo 2).** No EUA é 13%; no NGA é
   14,6× e transforma o H4 em alvo nominal. É o elo que faz o NGA nunca
   ter o circuito financiado.
5. **Dia 2+ — C1 (elo 4).** É o **sintoma** dos elos 1–3, não a causa.
6. **Dia 2+ — matching (elo 5).** É o gotejamento de longo prazo; não
   explica o platô de 20%, mas explica a deriva de 90/365 d.

**Resposta curta:** o circuito do §11.2 fecha no papel porque usa
`E0`, `w_s`, `P`, `H` e `H4` como se fossem o mesmo objeto do tick. Na
prática, o tick re-semeia `E0` pelas vagas (elo 0), paga `P` com
`wage_by_level` e não com `w_s` (elo 1), financia `W/H4` na base formal
e paga na base total (elo 2), e o consumo não lê `φ` (elo 3). O primeiro
elo que quebra é o **emprego no dia 0→1**; o primeiro que quebra o
**caixa** é o **salário no dia 1→2**.

### 14.4 Respostas diretas às hipóteses (a)–(e)

**(a) As famílias gastam H de verdade?** **Não.** O gasto de serviço é
0,72–0,84 M/dia no EUA (8–12% do H semeado; 4% do H implícito na folha
do tick) e 0,068–0,113 M no NGA (12–24% do H semeado). A comida e a
poupança absorvem o orçamento: no EUA a comida é 51–53% do gasto total e
a poupança cresce 6,5 M/dia; no NGA a comida é 84–86%. O timing do
pagamento não é a causa primária; o tamanho do gasto é.

**(b) A receita chega às firmas a tempo de pagar a folha?** **Chega
depois e é menor.** A folha é paga no início do dia; a receita chega no
consumo/serviços/comércio. O caixa do EUA cobre 0,23 dia da folha cheia
a partir do dia 2; o C1 fica em 76–77% da folha. O do NGA cobre 3,4–5
dias (caixa herdado) e o C1 aparece no dia 5–6 (10–40%). **Não há
separação por falta de caixa** no modelo: o C1 é passivo; a falta de
caixa reduz `V_posted` (D6), não demite.

**(c) O pool não-famílias (H4) flui ou só foi semeado como alvo?**
**Flui, mas sobre uma base re-baselizada.** EUA: alvo semeado 7,135 M
(100% no dia 0), 6,77 M no dia 2 (95%), 5,97 M no dia 10 (84%); o
desenho 8,21 M é 15% maior porque usa o total de postos, não o formal.
NGA: alvo semeado **0,0484 M** (não 0,706 M), efetivo 0,056 M (116% do
alvo semeado) — o H4 flui; o alvo é **6,8% do desenho** por causa do
split formal/total. **O H4 não é o ladrão principal do EUA; no NGA ele é
um alvo nominal, não um fluxo de 0,706 M.** O cap de liquidez das firmas
morde no EUA (B2B 3,95 → 2,79 M) e o governo fica constante (3,19 M).

**(d) As separações naturais são repostas?** **Não.** `V_posted` cresce
(5,95 → 8,33 M EUA; 0,045 → 0,258 M NGA), mas as contratações medidas são
≈0 (0,0–1,1 mil/dia EUA; 0,2–4,6 mil/dia NGA) contra 32,6 mil / 4,25 mil
de separação. O `employment::step` usa `V_posted` como estoque total e
subtrai os 49 M empregados → `open_slot = 0`. O emprego cai à taxa de
separação (0,02/mês). O canal D6 (caixa) limita o **tamanho** de
`V_posted`, mas o problema é a **semântica** (fluxo × estoque), não o
caixa.

**(e) Algo mais que o dia a dia revele?** (i) o NGA tem `service_power`
0,672 (só 2/3 dos postos energizados); o EUA tem 1,0. (ii) O ILO do NGA
no dia 0 é 11,02%, não 3,886%, pela base de informalidade divergente.
(iii) A transferência de capital de giro é 0 (caixa > W formal), não os
9,40 M do desenho. (iv) O dia 1 do EUA tem 5,61 M de construção one-off;
não é run-rate. (v) A poupança das famílias do EUA cresce 6,5 M/dia — é
o espelho do H que não é gasto.

### 14.5 Relação com H5 (comida) e H4 (pool não-famílias)

**H5 — comida.** No EUA, a comida **não** é o ladrão absoluto: o gasto
(1,64 M/dia) está próximo do desenho (1,56 M) e a participação alta
(51–53%) vem do gasto total pequeno + poupança, não de um preço
explosivo. Num corte de 30% do preço, H5 liberaria ~0,5 M/dia no EUA,
mas a poupança continuaria absorvendo o resto; **H5 não resolve o EUA**. No
NGA, a comida é **84–86%** do gasto total; o gasto (0,60–0,72 M) está
próximo do desenho (0,624 M), mas a renda disponível é 1,0–1,55 M. H5
(LIC) libera ~0,2–0,5 M/dia e pode dobrar o gasto de serviço (0,07 →
0,15–0,25 M), mas ainda fica abaixo do H do desenho (0,578 M). **H5 é
um ladrão real no NGA/LIC, não no EUA/HIC.** A comida também entra no
piso de subsistência de `update_wages` (`labor.cpp:1215-1234`), mas no
EUA a âncora medida (0,46–0,66) é o termo dominante; o piso de comida não
foi isolado nesta sonda. No NGA o piso precisa ser medido com o preço da
cesta antes de atribuir a ele o P.

**H4 — pool não-famílias.** O H4 do §11.2 (8,21 M EUA; 0,706 M NGA) é
calculado sobre o **total** de postos de serviço (49,13 M / 9,47 M). O
seed calcula sobre o **formal** (42,73 M / 0,649 M): 7,135 M / 0,0484 M.
A diferença é 15% no EUA e **14,6×** no NGA. O H4 **flui** (84–116% do
alvo semeado), mas o alvo do NGA é 6,8% do desenho; e o tick paga a
folha sobre o total. **Antes de calibrar H4, é preciso decidir a base:
formal ou total, nos dois lados (W/H4 e P).** Sem isso, o NGA não tem
circuito, e o EUA tem um H4 15% menor do que o desenho supõe.

### 14.6 Correções candidatas pela causa (SEM implementar)

| id | causa | mudança | efeito estimado | o que re-baselina | risco / teste |
|---|---|---|---|---|---|
| **C-EMP-SEED** | E0 do seed não é estoque de vagas (elo 0) | (i) semear as células a partir do E0 (não das vagas); ou (ii) criar um estoque `legacy` explícito para indústria/agricultura ILO (como o legado de serviço) e usá-lo no `vacancy_seed`; ou (iii) declarar o E0 não modelado e publicar o ILO maior desde o dia 0 | remove o salto de 15,55 p.p. do dia 1; o ILO do EUA fica ~4,3% e o do NGA ~11,0% no dia 0, com deriva de 0,7% em 10 d (sem C-MATCH) | dia 1 E/ILO, status, save (bloco `legacy`), gate R5d, expectativa do 20,9% | alto: muda a banda do gate; o dono tem de decidir se indústria/agricultura ILO são “legado declarado” ou construção real |
| **C-WAGE-SEED** | `city.service_wage` não é o `pop.wage_by_level` da folha (elo 1) | (i) semear `pop.wage_by_level`/`wage_anchored` a partir do `w_s` (ou fazer a folha ler `city.service_wage`); ou (ii) declarar uma carência (ex. 30–90 d) antes do `update_wages` reancorar | EUA: folha cheia 32,43 → 10,29 M (P do desenho); NGA: 0,71 → 0,886 M (ou 0,061 M se a base for formal); o C1 do EUA cai de 76% para ~25% (a receita 7,7 M ainda não paga 10,3 M) | P, C1, caixa, renda do trabalho, consumo, H4 | alto: se a âncora de TFP (0,66) for o “verdadeiro” salário do modelo, o `w_s` 0,2095 está errado e o §11.2 (P/R/H) tem de ser refeito; medir os dois braços antes de escolher |
| **C-H4-DENOM** | W/H4 na base formal, P na base total (elo 2) | calcular W/H4 sobre a mesma base de `city.service_jobs` que a folha paga (ou aplicar o split formal ao P do tick) | EUA: W 8,95 → 10,29 M; H4 7,135 → 8,21 M (+15%); NGA: W 0,061 → 0,886 M; H4 0,0484 → 0,706 M (14,6×) | W, transferência, H4, receita, C1; o caixa (19,32/2,43 M) ainda é maior que W, então a transferência continua 0 | médio: o H4 do NGA 14,6× maior só é real se firmas/governo pagarem; o cap de liquidez/COFOG é o gate; testar o caixa das fontes |
| **C-MATCH** | `V_posted` é fluxo novo usado como estoque total (elo 5) | `open_slot = min(V_posted, desempregados)` ou `vacancies = employed_by_level + V_posted` no `employment::step` | EUA: contrata até 2,5%/dia dos 15,7 M desempregados, capado por V_posted 6–8 M; repõe as 32,6 mil separações/dia e pode estabilizar ou subir E; ILO cai para o equilíbrio de caixa | E, ILO, folha, caixa, `V_posted`; save do emprego | médio: mais contratação = mais folha; rodar depois de C-WAGE/C-H4-DENOM ou com o caixa gate; teste de determinismo |
| **C-HH-H** | o consumo não gasta φR (elo 3) | reconciliar o envelope Maslow com H: (i) elevar a fatia de serviço do envelope; (ii) reduzir a poupança-alvo/reserva; (iii) permitir dissaving; ou (iv) aceitar φ menor e re-baselinar R com H4 maior | EUA: +5,1 M/dia de receita de serviço (0,72 → 5,84 M), levando a receita total a ~12,2 M contra R 14,9 M; NGA: +0,035 M/dia (até H semeado) ou +0,46 M (até o desenho) | consumo, poupança, receita de serviço, H4, PIB, preço de serviço | alto: mexe no comportamento das famílias; H5 antes/depois muda a composição; testar fome/mortalidade e o gate HCE |
| **C-H5** | comida cara/participação alta no NGA (H5) | reancorar preço/necessidade da comida só no LIC (fator 1,4–2,3×, §13) | NGA: comida 0,72 → ~0,50 M, libera 0,2–0,5 M/dia; serviço pode ir de 0,07 para 0,15–0,25 M, ainda abaixo de 0,578 M; EUA: efeito pequeno (~0,5 M) e absorvido pela poupança | comida, consumo, mortalidade, HCE, preço | alto no NGA (fome/mortalidade); só depois de C-HH-H; gate D-101 |
| **C-CASH-BUFFER** | buffer de W de 1 dia (elo 4) | aumentar W para 8 dias (como o buffer de `V_posted`), ou 30 d | **não fecha**: EUA 8 × 32,4 = 259 M > poupança 76 M; no P do desenho 8 × 10,3 = 82 M, ainda > 76 M. Só atrasa a insolvência | caixa, C1 | rejeitada como causa; o problema é P > R, não o buffer |

**Ordem recomendada (por causa, não por sintoma):**

1. **Leva A — contrato do seed (sem calibrar h/φ):** C-EMP-SEED,
   C-WAGE-SEED, C-H4-DENOM, C-MATCH. São correções de consistência:
   o E0 vira o estoque de vagas, o `w_s` vira o salário pago, W/H4 usam
   a mesma base de P, e `V_posted` vira vaga nova. Não escolhem h, φ nem
   preço; só fazem o mundo começar no ponto que o desenho descreve.
   **Efeito esperado:** o ILO do dia 10 sai de 20,9% e fica perto do dia
   0 (4,3% EUA / 11,0% NGA) com deriva de 0,7% em 10 d; a folha cheia
   fica no P do desenho; o C1 do EUA cai para ~25% (a receita 7,7 M
   ainda não paga 10,3 M) e o do NGA fica ~0 se H4 for financiado.
2. **Leva B — demanda (com dado):** C-HH-H + medir HCE/H4. Só depois de
   A, porque antes de A o H é medido num mundo que não começou no ponto
   fixo. Aqui se decide φ/σ com o consumo real, não com a álgebra.
3. **Leva C — composição (H5):** só no LIC, depois de B; o EUA não
   precisa de H5 para o serviço.

**O que não fazer:** calibrar h, φ ou H4 contra o mundo atual; flipar;
mergear; aumentar o buffer de caixa. O mundo atual nunca chega ao ponto
fixo, então qualquer calibração feita nele assa os bugs do seed.

### 14.7 Testes e riscos da leva (quando implementar)

- **Testes:** `economy_integration_test.gd` (contrato/regras),
  `economy_ai_test.gd`, `population_demo_test.gd`, `economy_long_run_test.gd`
  (90 d e 365 d; o ILO de 10 d é curto para a deriva de matching),
  `sim_unit_tests` (C++); se o save ganhar bloco `legacy`, rodar o
  `economy_save_load_roundtrip_test.gd` (31 = 30+1) e o
  `turbo_equivalence_test.gd` se o tick mudar. Nenhum teste de UI.
- **Riscos:** (i) C-EMP-SEED muda o ILO do dia 1 de 20,9% para ~4,3%
  (EUA) / ~11,0% (NGA), mundo ~6,5%, e a banda do gate R5d; é uma decisão
  do dono, não um ajuste silencioso.
  (ii) C-WAGE-SEED pode mascarar a âncora de TFP: se o modelo “quer”
  0,66, o `w_s` 0,2095 do §11.2 é que está errado; medir o braço
  “segurar o seed” × “deixar convergir” antes de escolher. (iii)
  C-H4-DENOM aumenta o H4 do NGA 14,6×; o cap de liquidez/COFOG tem de
  ser provado com o caixa das fontes, senão o H4 vira alvo nominal de
  novo. (iv) C-MATCH pode aumentar a folha e piorar o C1; rodar depois
  de C-WAGE ou com o gate de caixa. (v) C-HH-H mexe em consumo/poupança
  e pode afetar fome/mortalidade; C-H5 é o gate mais sensível do NGA.
- **Pendências abertas:** (a) decidir se indústria/agricultura ILO são
  legado declarado ou construção real; (b) decidir a base formal × total
  do W/H4/P (o NGA não fecha sem isso); (c) medir o piso de subsistência
  do NGA com o preço da cesta antes de atribuir a H5 o P; (d) o ILO do
  dia 0 do NGA (11,02% vs 3,886%) é uma divergência de base de
  informalidade a declarar no gate, não um número a “corrigir” sem
  decisão.

**Resumo do diagnóstico:** o ponto fixo §11.2 não vaza por um único
canal; ele é **desmontado no seed** em três pontos (E0 × vagas, w_s ×
`wage_by_level`, formal × total) e **subfinanciado na demanda** em um
(consumo não gasta φR). O primeiro elo que quebra é o **emprego no dia
0→1** (ILO 6,54 → 22,09% no mundo); o primeiro elo financeiro é o
**salário no dia 1→2** (folha cheia 34,93 → 118,69 M). O C1 e o matching
são consequências. A leva certa é **A (contrato do seed)**, depois
**B (demanda/H4)** e só então **C (H5/LIC)**; sem A, qualquer calibração
de h/φ/H4 mede um mundo que não começou no ponto fixo.

### 14.8 Implementação da leva A — os 4 contratos (05/12/2026)

Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`, base
`280bca19` (diagnóstico; HEAD da medição `ebeefca9`). Quatro fixes de
**CONTRATO**, nenhuma constante de comportamento calibrada: o objetivo é o
dia 1 == dia 0 em emprego/folha (± separações naturais) por construção.
Sonda de leitura `G:/opengs_tmp/r6/sustA_diag11.*` (11 estados, 10 ticks,
~71 s); gates `escala_sustA_on10/on90.json` sob o lock e guarda de 6 GB.

**Os contratos e onde estão.**

- **C-EMP-SEED** (`labor.cpp`, `SimCore::labor_day`): no primeiro tick com
  `rework.day0_realistic`, as células de emprego nascem do **E0**
  (`pop.employed_by_level`), não da releitura das vagas de serviço. O E0
  inclui indústria/agricultura ILO, que não têm vaga modelada; passar pelas
  vagas jogava **288,5 M** de empregos no mundo para o desemprego em um
  tick. Sem o seed, a restauração do estoque de serviço continua bit a bit.
- **C-WAGE-SEED** (`day0_realistic.cpp`): o seed distribui `w_s` por
  `pop.wage_by_level` (razão de escolaridade declarada) de modo que
  `Σ(mix × salário) == w_s`, e marca `wage_anchored`. A folha do dia 1 paga
  o **P do desenho**; o `update_wages` usa a rigidez em vez de entrar
  direto na âncora de TFP.
- **C-H4-DENOM** (`day0_realistic.{h,cpp}`): W, R e H4 usam a **mesma
  base da folha que sustentam** (`S_total × w_s`), não o formal. EUA +15%
  (W 8,95 → 10,29 M; H4 7,135 → 8,21 M); NGA 14,6× (W 0,061 → 0,886 M;
  H4 0,0484 → 0,706 M). A transferência continua limitada à poupança acima
  da reserva de comida e nunca imprime dinheiro.
- **C-MATCH** (`labor.cpp`): `V_posted` é um **fluxo de vagas NOVAS**; o
  matching recebe a posição total (emprego atual + `V_posted`) e o
  `employment::step` subtrai o emprego, sobrando o fluxo. As separações
  naturais são repostas quando há vaga + caixa. Sem `services_demand` o
  caminho continua o de hoje.

**Série diária — EUA** (milhões de XGS/dia; ILO em %; sonda realista).

| dia | ILO antes | ILO depois | E antes | E depois | folha cheia antes | folha cheia depois | C1 depois |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 4,28 | 4,28 | 61,39 | 61,39 | 0,00 | 0,00 | 0,00 |
| 1 | 20,77 | **4,28** | 49,15 | **61,39** | 4,21 | **10,29** | 0,00 |
| 2 | 20,82 | 4,23 | 49,12 | 61,43 | 32,43 | 10,65 | 0,00 |
| 5 | 20,62 | 4,01 | 49,02 | 61,54 | 31,70 | 11,28 | 1,22 |
| 10 | 20,34 | **3,69** | 48,86 | **61,71** | 30,42 | 12,30 (8,51 pago) | 3,79 |

**Série diária — NGA** (milhões).

| dia | ILO antes | ILO depois | E antes | E depois | folha cheia antes | folha cheia depois |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 11,02 | 11,02 | 8,56 | 8,56 | 0,00 | 0,00 |
| 1 | 13,13 | **11,02** | 6,40 | **8,56** | 0,28 | **0,60** |
| 2 | 13,15 | 10,99 | 6,40 | 8,57 | 0,71 | 0,87 |
| 10 | 13,00 | **10,42** | 6,37 | **8,80** | 0,70 | 0,84 (100% pago) |

**Leitura.** O ILO do dia 0→1 deixa de saltar: EUA 4,28 → 4,28 (antes
20,77), NGA 11,02 → 11,02 (antes 13,13). Em 10 dias os dois ficam **perto
do semeado** (EUA 3,69%, NGA 10,42%), com a deriva de matching para baixo
(EUA +0,32 M de empregos; NGA +0,24 M). A folha cheia do EUA do dia 1 é o
**P do desenho** (10,29 M) e não salta no dia 2 (10,65 M); o C1 do dia 10
cai de 22,76 M (antes) para 3,79 M. As contratações implícitas
(`ΔE + sep·E`, sep = 0,02/30) são **≈73–80 mil/dia** no EUA e **≈17–42
mil/dia** no NGA, contra **32,6 mil / 4,25 mil** de separação — as
separações são repostas, não zeradas.

**Gates (sob o lock).**

- `escala_sustA_on10.json`: `trajectory=d3e6a502`, 0 falências, 0
  violações, drift −0,003497, comida v2 0/179; R5.0 `desemprego=0,211389`
  (antes 0,532571).
- `escala_sustA_on90.json`: `trajectory=27d5d471`, 0 falências, 0
  violações, drift −0,002988, comida 23/179; R5.0 `desemprego=0,122015`
  (antes 0,557911).
- **OFF 10 d:** `trajectory=d5365133` byte-igual ao pin (nada disto toca
  OFF).
- **RT ON 31 = 30+1:** save `41e5d53e…`/status `36c279ce…` idênticos,
  0 diffs (46,44 MB).
- **`sim_unit_tests`:** 396/396 casos, 14.135 asserções, exit 0.

**Pendência da Leva A (resolvida na leva B).** O gasto de serviço das
famílias (H) **não subia** com a renda em dia: EUA 0,827 M (dia 1) → 0,618 M
(dia 10) contra um H alvo de 6,71–8,02 M. A causa e o conserto estão no
§14.9.

### 14.9 Implementação da leva B — C-HH-H (05/12/2026)

Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`, base
`5c279422`; commits `97b57a51` (contrato aditivo), `e30f56b0` (OFF bit a
bit) e `4126e73d` (share agregado + water-filling). **Nenhuma constante
nova**: `σ` é o `share_total` do ICP 2021 (`service_consumption_shares.json`)
e `σ/(1−σ)` é a definição de participação.

**Contrato.** O envelope D1 guarda a **forma** por degrau (básico <
conforto < luxo) e o **total** do serviço é `S = σ/(1−σ)·N`, onde `N` é o
consumo não-serviço realizado (comida + aluguel + bens). O serviço é
**aditivo** à cesta (não reduz `target`), pago **depois** dos bens. O teto
é o orçamento do dia (`needs_budget − bens`), então comida, aluguel e
poupança-alvo continuam na frente; sem renda, `S` fica abaixo de `σ·C` e
não inventa gasto. `S` é **único por cidade**: o water-filling distribui
por `N_s`, capa cada quintil pelo seu orçamento e manda a sobra aos que têm
folga. `services_demand=false` continua no caminho legado, na mesma ordem
de operações (OFF 10 d `d5365133` byte-igual).

**Arquivos.** `gdextension/src/sim/services_demand.h` (helper
`service_total_for_consumption`), `gdextension/src/sim/consumption.cpp`
(`allocate_maslow`) e `gdextension/tests/test_maslow.cpp` (3 casos C-HH-H,
um deles com 2 quintis sem orçamento e 3 com folga).

**Medição (sonda `G:/opengs_tmp/r6/sustB_diag11_final.json`, EUA; XGS/dia).**

| dia | gasto serv antes | gasto serv depois | C depois | serv/C | rev. famílias | B2B | governo | H alvo (φR) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0,827 M | **2,534 M** | 4,180 M | 0,6063 | 2,534 M | 4,541 M | 3,662 M | 6,712 M |
| 2 | 0,751 M | **4,834 M** | 7,972 M | 0,6063 | 4,834 M | 4,117 M | 3,662 M | 6,969 M |
| 5 | 0,707 M | **4,834 M** | 7,973 M | 0,6063 | 4,834 M | 3,479 M | 3,662 M | 7,567 M |
| 10 | 0,618 M | **4,844 M** | 7,990 M | 0,6063 | 4,844 M | 2,995 M | 3,662 M | 8,545 M |

EUA: serviço **×7,8** no dia 10 e a participação no consumo vai de
**16,8% para 60,6%** (exatamente o `σ` ICP). A receita total de serviço
sobe de 7,73 M para 11,96 M; as famílias passam a pagar 4,84 M (antes
0,62 M) e o H4 (B2B+governo) fica em ~6,66 M — o circuito deixa de ser
sustentado só pelo H4. NGA: 0,068 → 0,729 M (×10,7), `serv/C` 52,97% com
`σ=53,40%` (o teto de orçamento morde um pouco). ILO EUA 4,28 → 3,69% e
NGA 11,02 → 10,33% no dia 10: a mesma trajetória estável da leva A.

**Resíduo declarado (não calibrado).** O H alvo de φR é 8,55 M e o gasto
realizado é 4,84 M porque o **C** realizado é 7,99 M, não os 11,07 M do
ponto fixo: o consumo não-serviço `N` é 3,15 M contra 4,36 M. O envelope
entrega `σ×C` exato; o que falta é o tamanho da cesta não-serviço
(bens/aluguel) e/ou o piso de poupança. Re-ancorar `needs.json`/cesta ou o
piso de poupança exige dado e decisão do dono — fica como **desenho**, não
como constante silenciosa.

**Provas.**
- `sim_unit_tests`: **399/399**, 14.152 asserções, exit 0.
- **OFF 10 d:** `trajectory=d5365133` byte-igual ao pin.
- **RT ON 31 = 30+1:** save `dbd383d6…`/status `5749ee9b…`, 0 diffs
  (46,59 MB); straight == split.
- **Gates ON (desanexados, guarda de 6 GB):** `escala_sustB_on10.json`
  `trajectory=c45c74ec`, 0 falências/0 violações, drift `−0,0034969`, comida
  `0/179`; `escala_sustB_on90.json` `trajectory=96c44cd1`, 0
  falências/0 violações, drift `−0,003151`, comida `23/179`. No 90 d o
  R5.0 global cai de **0,122015** (leva A) para **0,106011** (mais demanda
  de serviço → mais emprego), sem falência/violação; a comida v2 fica em
  23/179, igual à leva A. Não é desestabilização do ILO: é o canal de
  emprego respondendo ao gasto que passou a fluir.

## 15. DISTRIBUIÇÃO ILO POR NAÇÃO — DIAGNÓSTICO (05/12/2026)

**Escopo: diagnóstico, sem implementar correção.** Esta seção responde à
pendência do QA final (`docs/economy/rework/qa/qa_escala.md`, §8): o ILO
global cai a 2,70% no dia 90 (banda [3,27; 8,22]) e o gate ±2 p.p. reprova
122/172 nações no 90 d (36/172 no 10 d). Nada aqui vira default, flag ou
constante; as correções do §15.4 são **desenho derivado de dado**.

### 15.0 Método, artefatos e o que não foi rodado

- **Fonte do alvo.** `data/definitions/economy/labor_market_2026.json`
  (`nations[TAG].unemployment_rate`, ILOSTAT `UNE_DEAP_SEX_AGE_RT_A`, 172
  nações com dado; 7 `no_data`: CAF, ERI, OMN, PRK, SAH, TKM, XKX). Grupo de
  renda em `income_group_by_nation` (World Bank `CLASS.xlsx`; INX = VEN/SAH).
- **Simulado.** `r5_diag.series[].nations[].unemployment_ilo` nos gates
  `escala_sustB_on10.json` (`trajectory=c45c74ec`) e `escala_sustB_on90.json`
  (`trajectory=96c44cd1`). A métrica é a identidade do `employment.h`:
  `u_ilo = u_formal × (1 − informal_share)`.
- **Fluxos por nação (10 d).** `sustB_diag11_final.json` é o **mesmo run** do
  gate on10 (`u_ilo` EUA idêntico: 0,036947) e já traz, por nação,
  `hires_est = Δemp + sep_natural_est`, `posted` (`V_posted`),
  `jobs`, `legacy`, `cash_days`, `informality_force_share`. **Nenhuma sonda
  nova foi rodada** — não foi preciso pagar lock/guarda de 6 GB; os artefatos
  existentes bastaram. Temporários só em `G:/opengs_tmp/r6/diag_ilo_*.js`.
- **Erro** = `u_ilo_sim × 100 − alvo × 100` (p.p.). Sinal: **sub** (erro
  < −2), **sobre** (erro > +2), **dentro** (|erro| ≤ 2). Ponderado por
  população onde indicado (`pw`).

### 15.1 Tabela por nação (agregada por grupo e por sinal do erro)

**Dia 10** — 136/172 dentro; o erro é quase todo **sobre** (35 sobre, 1 sub).

| grupo | n | ILOsim(pw) | ILOalvo(pw) | bias med (pp) | MAE (pp) | sub | sobre | dentro ±2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| LIC | 26 | 9,71% | 5,79% | **+2,72** | 4,33 | 0 | **19** | 7/26 |
| LMC | 47 | 7,14% | 4,91% | −0,25 | 1,41 | 0 | 10 | 37/47 |
| UMC | 45 | 4,96% | 5,60% | −0,60 | 1,44 | 1 | 5 | 39/45 |
| HIC | 53 | 4,20% | 4,81% | −0,57 | 1,14 | 0 | 1 | 52/53 |
| INX | 1 | 6,95% | 7,53% | −0,58 | 0,58 | 0 | 0 | 1/1 |
| **total** | 172 | 6,26% | 5,20% | −0,37 | 1,77 | 1 | 35 | 136/172 |

**Dia 90** — 50/172 dentro; o erro é quase todo **sub** (105 sub, 17 sobre).

| grupo | n | ILOsim(pw) | ILOalvo(pw) | bias med (pp) | MAE (pp) | sub | sobre | dentro ±2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| LIC | 26 | 7,81% | 5,78% | +0,54 | 3,10 | 5 | 9 | 12/26 |
| LMC | 47 | 2,31% | 4,91% | **−2,56** | 4,12 | **30** | 5 | 12/47 |
| UMC | 45 | 1,83% | 5,60% | **−3,92** | 5,40 | **33** | 1 | 11/45 |
| HIC | 53 | 2,05% | 4,81% | **−2,90** | 3,32 | **36** | 2 | 15/53 |
| INX | 1 | 2,08% | 7,53% | −5,44 | 5,44 | 1 | 0 | 0/1 |
| **total** | 172 | 2,65% | 5,20% | −2,63 | 4,06 | 105 | 17 | 50/172 |

- O global ponderado (172 com alvo) é **6,26% (10 d) / 2,65% (90 d)**; o QA
  (§8) reporta 6,32/2,70 no conjunto de 179 — mesma leitura.
- O erro tem **dois regimes temporais**: no 10 d o problema é LIC
  **sobre** (agri/baixo serviço/seed inviável); no 90 d é LMC/UMC/HIC
  **sub** (dreno a um piso comum). A troca de sinal em LIC (de +2,72 para
  +0,54) mostra que os dois regimes não são o mesmo fenômeno.
- Piores no 90 d: ZAF −25,4 (alvo 29,6/sim 4,2), NAM −17,9, PSX −16,5,
  JOR −14,2, DJI −13,5, IRQ −13,4, TUN −12,8, VCT −12,1 — todos de alvo
  alto e sim baixo. Os piores **sobre** no 90 d são TCD +11,6, SDN +8,1,
  BFA +6,8 (o regime do §15.2-e).

### 15.2 Teste das hipóteses (a)–(e)

#### (a) Composição setorial do seed vs demanda de vagas do tick — CONFIRMADA (10 d)

O seed usa `services_share × employed_ilo` (`day0_realistic.h`, `plan()`) e
distribui `agriculture_jobs`/`industry_jobs` como legado; o tick abre vagas
novas a partir de `service_demand_ema × jobs_per_unit` capado por caixa
(`services.cpp`, `seed_services_demand`; `labor.cpp`, `C-MATCH`). Quando o
estoque semeado de serviço excede o que o tick financia, `posted/lf` fica
baixo e o desemprego formal não drena na velocidade do resto do mundo.

| variável (10 d, n=172) | corr com o erro | leitura |
|---|---:|---|
| share de agricultura do seed | **+0,592** | mais agricultura → mais sobre |
| share de serviço do seed | **−0,555** | mais serviço → menos sobre |
| `posted/lf` (vagas novas do tick) | **−0,543** | menos vagas → mais sobre |
| `legacy/emp` | +0,270 | mais legado → mais sobre |
| `u_formal` | +0,612 | sobre carrega o u_formal do seed |

- Quartil mais baixo de `posted/lf` (< 9,4% da força): erro mediano **+3,10**,
  MAE 4,66, **13/43** dentro. Os dois quartis de cima: **42/42 e 44/44**
  dentro. O fracasso do 10 d concentra-se nas nações de baixa vaga nova.
- Quartil mais alto de `legacy/emp` (> 46,6%): erro mediano **+2,71**, MAE
  4,42, **17/44** dentro, `posted/lf` 8,1%.
- Exemplos: NGA +6,4 (posted/lf 12,7%), BEN +6,5 (8,6%), GNB +5,5 (7,7%),
  TGO +5,0 (7,6%), ZWE +4,7 (7,6%), SEN +4,3 (8,0%). Todos LIC/LMC de baixo
  serviço.

#### (b) Informalidade semeada por grupo vs taxa país-específica — REFUTADA como fonte; CONFIRMADA como **semântica**

- **Cobertura da fonte.** `informality.json` (`EMP_NIFL_SEX_RT`, *informal
  employment rate = informal employment / total employment*) tem **95/179**
  nações; **77 das 172** com alvo usam o default de grupo
  (HIC 0,13 / UMC 0,35 / LMC 0,55 / LIC 0,82). Por grupo: LIC 12 D/14 G,
  LMC 22/25, UMC 30/15, HIC 31/22, INX 0/1.
- **A fonte não concentra o erro.** 10 d: MAE `dado` 2,02 vs `grupo` 1,46;
  90 d: 4,27 vs 3,81. As nações em default de grupo erram **menos**, não mais.
  A hipótese “o default de grupo é a causa” **não se sustenta**.
- **Mas a semântica sim.** O seed usa a *share de emprego informal* como se
  fosse a *fração de desempregados absorvida*:
  `u_formal = u_alvo / (1 − informal)` (`day0_realistic.cpp` ~309). A
  amplificação mediana `u_formal/u_alvo` no dia 1 é **LIC 5,57×** (máx 65×),
  **LMC 2,22×**, **UMC 1,60×**, **HIC 1,15×**. Para NGA (inf 93,15%) o
  `u_formal` semeado vira 55–57% — é o que o artefato publica.

#### (c) C-MATCH uniforme global (não respeita fricção local) — CONFIRMADA (dominante no 90 d)

As taxas são **globais** (`employment.h`): `kMatchRateMonth = 0,75`,
`kSeparationRateMonth = 0,02` → equilíbrio formal
`s* = sep/(match+sep) = 0,02/0,77 = 2,597%`, **igual para toda nação**.

| evidência (90 d) | valor |
|---|---|
| `u_formal` a ≤ 1 p.p. do piso `s*` | **77/172** |
| corr(`u_ilo`, `u_formal`) | **+0,901** |
| corr(erro, alvo) | **−0,668** (alvo alto → subsimula mais) |
| corr(`u_ilo`, alvo) | +0,651 |
| `u_formal` mediano por grupo | LIC 35,3 / LMC 4,66 / UMC 3,80 / HIC **2,98%** |

- A trajetória global (ponderada, 172) é um dreno monotônico rumo ao piso:
  `u_formal` 21,71 → 20,75 (10 d) → 17,12 (31 d) → 12,75 (61 d) → **10,45%
  (90 d)**; `u_ilo` 6,77 → 6,26 → 4,87 → 3,37 → **2,65%**. O global só não
  zera porque LIC (população grande, alto `u_formal`) fica preso por falta de
  vaga.
- Fora de LIC, `u_formal` converge para ~3–5% independentemente do alvo
  (ZAF 41,3%→8,3%; ESP 3,6%; JOR 7,1%). O ILO resultante é
  `u_formal_global × (1−informal)`, ou seja, **a dispersão entre nações passa
  a vir da informalidade, não do alvo**. É exatamente o que o gate reprova.

#### (d) Proxy/stale/no_data do pipeline — LOCAL, não dominante

O `21 stale / 14 proxy / 9 no_data` é do **pipeline setorial**
(`sector_employment_2026.json`), não do alvo ILO. Erro por status setorial:

| status | n (10 d) | MAE 10 d | dentro 10 d | MAE 90 d | dentro 90 d |
|---|---:|---:|---:|---:|---:|
| ok | 135 | 1,62 | 106/135 | 4,12 | 36/135 |
| stale | 21 | **0,88** | 20/21 | 3,78 | 8/21 |
| proxy | 13 | 1,38 | 10/13 | 3,01 | 6/13 |
| no_data | 3 | **16,59** | 0/3 | 7,93 | 0/3 |

- `stale` e `proxy` erram **menos** que `ok`; não concentram o erro. A
  hipótese “proxy/stale são a causa” **não se sustenta** para a maioria.
- **Exceção real: `no_data` setorial.** O seed faz `continue` quando não há
  linha (`day0_realistic.cpp` ~150), então essas nações **nunca são semeadas**.
  Das 9, três têm alvo ILO: KNA +24,9, DMA +16,3, LBY +8,5 p.p. (10 d). É um
  defeito local de 3 nações, grande em magnitude.
- A idade do alvo ILO (não do setor) pesa em poucos: alvos de 2001/2012
  (KNA 2001, LBY 2012, VCT 2001) aparecem entre os piores, mas são < 5 casos.

#### (e) Achado novo dos dados — seed **inviável** zera o emprego de 8 nações

A fórmula `u_formal = u_alvo/(1 − inf)` só tem domínio válido quando
`u_alvo < 1 − inf`. Em **8 nações** o quociente passa de 1 e o `std::clamp`
(`day0_realistic.cpp` ~312) joga o desempregado formal para 100% da força,
**zerando o emprego já no dia 0** (não é deriva; é seed):

| tag | grupo | inf (EMP_NIFL) | alvo | alvo/(1−inf) | ILO 10 d | erro 10 d | erro 90 d |
|---|---|---:|---:|---:|---:|---:|---:|
| AGO | LMC | 95,3% | 10,4% | 2,20 | 17,5% | +7,1 | +4,6 |
| MWI | LIC | 92,5% | 15,4% | 2,07 | 18,5% | +3,1 | +0,6 |
| LSO | LMC | 89,1% | 18,7% | 1,72 | 19,7% | +1,0 | −2,4 |
| SDN | LIC | 94,2% | 7,5% | 1,30 | 18,9% | +11,4 | +8,1 |
| TCD | LIC | 97,6% | 3,1% | 1,28 | 16,9% | +13,8 | +11,6 |
| GAB | UMC | 86,1% | 17,4% | 1,25 | 21,9% | +4,5 | −1,0 |
| BFA | LIC | 93,8% | 7,1% | 1,13 | 18,8% | +11,8 | +6,8 |
| BWA | UMC | 75,6% | 24,4% | 1,00 | 27,2% | +2,7 | −3,3 |

- Prova: `sustB_diag11_final.json` mostra `emp = 0,000 M` no **dia 0** para
  TCD/BFA/AGO/SDN, com `u_formal = 100%`; o ILO publicado é
  `100% × (1−inf_efetiva)` = 15–27%, e não o alvo.
- Efeito colateral: `legacy/emp > 1` em 15 nações (SDN 209×, MWI 188×, LSO
  67×, AGO/BFA/TCD/GAB 18–24×). Essas 15 têm |erro| médio **6,11 p.p.** e só
  **3/15** dentro de ±2. O `legacy ≫ emp` é a assinatura do `emp` zerado, não
  uma causa independente.
- Os 8 explicam os **maiores** erros LIC (§15.1): 4 dos 19 LIC “sobre” do
  10 d são deste conjunto (TCD/BFA/SDN/MWI), mas carregam TCD/BFA/SDN no
  topo. Os outros LIC “sobre” são o canal (a) de baixa vaga.

#### Resumo numérico do 10 d (por regime)

| regime | n | erro med | MAE | dentro |
|---|---:|---:|---:|---:|
| seed inviável (`alvo/(1−inf) ≥ 1`) | 8 | +5,82 | 6,94 | 1/8 |
| `posted/lf` < 9,4% (sem os 8) | 35 | +2,72 | 4,14 | 12/35 |
| demais | 129 | −0,58 | 0,81 | 123/129 |

### 15.3 Causas dominantes (ranking)

1. **(c) C-MATCH uniforme global — dominante no 90 d e no nível global.**
   Equilíbrio formal único `s* = 2,597%`; 77/172 a ≤ 1 p.p. dele; o ILO vira
   `u_formal_global × (1−informal)`. Explica o global 2,65% e as 105 subsims.
2. **(b)/(e) semântica da informalidade + seed inviável — dominante no 10 d
   LIC.** `EMP_NIFL` (share de emprego informal) usado como absorção dos
   desempregados; em 8 nações o quociente estoura e zera o emprego; nos
   demais amplifica o `u_formal` (5,57× em LIC).
3. **(a) composição setorial / vaga do tick — secundária, 10 d.** Baixo
   `posted/lf` e alto `legacy` empurram o erro para +2 a +3 p.p. (corr 0,54–0,59).
4. **(d) `no_data` setorial — local.** 3 nações com alvo (+8,5 a +24,9 p.p.);
   `stale`/`proxy` não concentram erro.
5. **Cobertura de informalidade — higiene.** 77/172 em default de grupo;
   empiricamente não pior, mas é proxy declarado, não dado.

### 15.4 Correções candidatas (derivadas do dado, **sem implementar**)

Ranking por alcance × risco. Nenhuma constante nova: cada uma usa um dado já
baixado (ILOSTAT `UNE_DEAP`, `EMP_NIFL`, `EMP_TEMP`/World Bank) ou o próprio
alvo.

**C1 — Consertar o domínio do split formal/informal (resolve (b)/(e)).**
- *Problema:* `u_formal = u_alvo/(1−inf)` é inviável quando `inf ≥ 1−u_alvo`.
- *Candidata A (preferida, coerente com o dado):* parar de usar `EMP_NIFL`
  como denominador de absorção. Semear `desempregado = u_alvo × lf`
  (ILOSTAT `UNE_DEAP`) e manter o estoque informal como
  `inf × empregado` (bloco B7/`informality_endogenous` já existente); publicar
  `u_ilo = desempregado/lf` (= alvo no dia 0 por construção), sem o fator
  `(1−inf)`.
- *Candidata B (mínima, limitada):* manter a fórmula com
  `u_formal = min(u_alvo/(1−inf), 1−ε)` e, onde `inf ≥ 1−u_alvo`, declarar
  `clamped`/`no_data` e publicar `u_ilo = u_alvo` direto — remove o emprego
  zero, mas deixa a semântica torta.
- *Dado:* `UNE_DEAP_SEX_AGE_RT_A` (alvo) e `EMP_NIFL_SEX_RT` (inf, com a
  ressalva de que é *share de emprego*, não absorção).
- *Efeito:* elimina os 8 empregos zerados e a amplificação 5,57×; re-baselina
  E0, folha formal e W/H4 (§11.8.1).

**C2 — Fricção de matching por nação derivada do alvo (resolve (c)).**
- *Âncora:* `s*_n = u_alvo_n/(1−inf_n)` (ou `u_alvo_n` se C1-A entrar).
- *Opção i (separa a fricção, recomendada):* manter `sep = 0,02` (o medido
  global) e derivar `match_n = sep × (1−s*_n)/s*_n`, com `match_n ∈ (0, 1]`.
  Nações de `s*` alto recebem `match` pequeno — a “fricção local” que o
  C-MATCH uniforme hoje ignora.
- *Opção ii:* manter `match = 0,75` e derivar
  `sep_n = match × s*_n/(1−s*_n)`, com clamp e declaração para `s* > 0,99`.
- *Viabilidade medida* (172, `inf` efetiva): `s*` mediano **10,2%**, p10
  3,5%, p90 39,7%, máx 94,3%; `sep` implícito (opção ii) mediano 0,085,
  p90 0,494, máx 12,3 (clamp). A opção i mantém `match` sempre finito.
- *Ressalva honesta:* o alvo é **estoque** (foto), não fluxo; isto ancora o
  equilíbrio, não calibra transições. A versão rica usaria taxas de
  transição ILOSTAT/OCDE onde houver (não baixadas). Nação sem alvo mantém o
  default global e declara `no_data`.

**C3 — Alinhar o seed setorial à vaga do tick (resolve (a)).**
- *Problema:* o seed fixa `service_jobs = services_share × employed`, mas a
  `service_demand_ema` nasce da demanda publicada (`services.cpp` ~785), que
  pode ser muito menor → `posted/lf` baixo e sobre.
- *Candidata:* semear `service_demand_ema[setor]` e `service_v_posted` a
  partir de `day0_service_jobs_ilo / jobs_per_unit` por setor, de modo que a
  vaga do **primeiro tick** seja o emprego de serviço semeado (dado:
  `EMP_TEMP`/`sector_employment_2026`). Tratar `agriculture_jobs`/
  `industry_jobs` como estoque legado **declarado** com taxa de separação
  explícita (ou constante), em vez de `legacy = service_jobs − formal`
  absorver a diferença.
- *Efeito:* remove o `legacy/emp ≫ 1` e o sobre de baixa vaga.

**C4 — Proxy declarado para `no_data` setorial (resolve (d)).**
- O `sector_employment_2026.proxy` já define a regra (mediana do grupo,
  renormalizada, `< 5 obs` ou INX → mediana global). Carregar essa linha como
  `valid` (`status=proxy`/`no_data`) em vez de `continue` no seed. Corrige
  KNA/DMA/LBY (+8,5 a +24,9 p.p.) sem número inventado.

**C5 — Estender a cobertura de informalidade (higiene de (b)).**
- Coletar `EMP_NIFL` em anos anteriores a 2022 com flag `stale` (a nota do
  arquivo já lista PAK 2021, ETH 2021, UGA 2021, KEN 2019, TUN 2019, etc.)
  em vez de default de grupo. Prioridade baixa (o default não piora o erro),
  mas troca proxy por dado.

### 15.5 Riscos, o que re-baselina e testes (quando implementar)

- **OFF bit a bit.** Tudo é caminho ON (`rework.day0_realistic`,
  `services_demand`, `employment`); o OFF 10 d tem de continuar
  `trajectory=d5365133`.
- **Re-baseline.** C1/C2 mudam E0, folha formal, W/H4 e o ILO; a tabela
  P/R/H do §11.8.1 e os gates on10/on90 têm de ser re-medidos. C2 pode
  **subir a folha** (mais contratação); rodar depois do gate de caixa (C1).
- **Determinismo/RT.** C2 é por nação: provar 31 = 30+1 (straight == split,
  save/status idênticos) e `sim_unit_tests`.
- **Testes da leva:** `sim_unit_tests`; `economy_integration_test`,
  `economy_ai_test`, `population_demo_test`; `economy_long_run_test` (90 e
  365 d); RT ON 31; OFF 10 d; gates on10/on90 sob lock.
- **Declaração.** Onde não há alvo (`no_data`), manter o default global e
  publicar `no_data` — não inventar taxa por nação.

### 15.6 Veredito

- O gate global (2,70%) e a reprovação 122/172 **não são um bug do seed**:
  são a assinatura de **dois mecanismos**: (1) o C-MATCH global com
  `s* = 2,597%` drenando todas as nações para um piso comum no 90 d; (2) a
  semântica de `EMP_NIFL` no split `u_formal = u_alvo/(1−inf)`, que
  **zera o emprego de 8 nações já no dia 0** e amplifica o `u_formal` em
  LIC/LMC. A composição setorial (baixa vaga) e o `no_data` setorial são
  causas secundárias/locais; `stale`/`proxy` e a fonte de informalidade
  (dado vs grupo) **não** concentram erro.
- Correção candidata dominante: **C1** (domínio do split) + **C2** (fricção
  por nação derivada do alvo); **C3** e **C4** fecham o resíduo; **C5** é
  higiene. Nada implementado nesta seção.
- Reprodução: `G:/opengs_tmp/r6/diag_ilo_dist.js`, `diag_ilo_hyp.js`,
  `diag_ilo_flow.js`, `diag_ilo_fix.js`, `diag_ilo_tables.js` (só leitura
  dos artefatos; nenhuma sonda nova, nenhum lock).

### 15.6-A (apêndice) — efeito renda do C1–C4 (diagnóstico, 06/12/2026)

> Apêndice pedido como §15.6; recebe o sufixo `-A` para não colidir com o
> Veredito 15.6 já publicado. **Nada implementado**: só leitura dos artefatos
> `G:/opengs_tmp/r6/h5_sonda_on.json` (pré-C1-C4, HEAD 9a9280a9, 10 d) e
> `reancora_probe.json` (pós-C1-C4, HEAD 9de67955/977bdf63, 10 d), ambos
> `day0_probe --nations=all --food-price-anchor=1`, mesmo mundo
> `day0_realistic` ON + serviços por demanda ON. Nenhuma sonda nova; nenhum
> lock; nenhum arquivo de jogo tocado. Decomposição bruta em
> `G:/opengs_tmp/r6/diag_c1c4_income.json` (script `diag_c1c4_income.py`).

> **Atualização t29 (06/12/2026): corrigido** (código em `0f889eeb`).
> A correção proposta em (e) foi implementada e medida em
> `G:/opengs_tmp/r6/c3fix_on10_raw.json` (10 d ON, consolidado em
> `c3fix_on10.json`): folha (`wage_income`) do NGA 41,2k → **558,8k**,
> disposable 0,839M → **1,204M** e food/C (serv) 0,369 → **0,277**
> (pré 0,2767). ILO 171/172 dentro de ±2 p.p., global +0,16 p.p.; o único
> fora é o PAK (+2,31 p.p., resíduo estrutural — nota em (f)).

**Pergunta.** A medição do §13.11 viu o `disposable` cair no build pós-C1-C4,
sobretudo em LIC/LMC (NGA −34,5%). Qual componente caiu — emprego, salário-médio
ou folha — e é efeito correto do dado ou bug?

#### (a) O que caiu: a folha, não o emprego nem o salário-médio

Os campos abaixo já existem no `dayN` do `day0_probe`; a comparação é nação a
nação, pre → pós.

| Nação | grupo | disposable | wage_income | informal_wage_bill | service_jobs | legacy | posted | employed |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| NGA | LMC | 1,281M → 0,839M (−34,5%) | 687,0k → 41,2k (−94,0%) | 525,3k → 30,4k (−94,2%) | 9,417M → 0,647M (−93,1%) | 8,770M → 0 | 2,329M → 9,144M | 8,862M → 19,036M (+114,8%) |
| TCD | LIC | 58,2k → 11,5k (−80,3%) | 55,8k → 3,2k (−94,3%) | 43,8k → 2,3k (−94,8%) | 0,220M → 39,3k (−82,1%) | 0,215M → 34,8k (−83,8%) | 22,1k → 177k | 10,4k → 895k |
| SDN | LIC | 320,4k → 56,8k (−82,3%) | 311,0k → 4,6k (−98,5%) | 42,5k → 0,7k (−98,3%) | 1,686M → 98,5k (−94,2%) | 1,596M → 0 | 70,2k → 1,481M | 9,8k → 3,667M |
| TZA | LMC | 117k → 60,5k (−48,4%) | 83,2k → 8,5k (−89,8%) | 62,7k → 6,0k (−90,4%) | 1,329M → 0,123M (−90,8%) | 1,235M → 0 | 0,272M → 1,210M | 3,038M → 4,206M (+38,5%) |
| MOZ | LIC | 28,7k → 22,4k (−21,9%) | 14,3k → 4,2k (−70,7%) | 10,1k → 2,9k (−71,7%) | 0,320M → 82,1k (−74,3%) | 0,286M → 29,8k (−89,6%) | 47,4k → 263k | 1,065M → 1,598M (+50,0%) |
| ZWE | LMC | 37,0k → 22,0k (−40,7%) | 22,3k → 3,4k (−84,9%) | 15,9k → 2,4k (−85,1%) | 0,379M → 57,1k (−84,9%) | 0,333M → 0 | 101k → 377k | 0,555M → 1,267M (+128,2%) |
| USA | HIC | 13,609M → 12,817M (−5,8%) | 11,591M → 10,897M (−6,0%) | 1,508M → 1,413M (−6,3%) | 49,014M → 42,667M (−12,9%) | 6,354M → 5,7k (−99,9%) | 16,199M → 52,121M | 61,706M → 61,806M (+0,2%) |

- O **emprego sobe** em todas (C1: `u_formal = u_alvo`, sem `/(1−inf)`); o
  **salário pago por posto** quase não muda (NGA 0,0726 → 0,0585, −19%).
- O que cai é a **base paga da folha** (`service_jobs`, formal + legado) — e
  com ela `wage_income` e `informal_wage_bill`. A queda do disposable é
  **folha**: no NGA a folha cai 645,8k e o disposable 442,4k (o capital sobe
  213,7k e compensa 48% da queda); a folha responde por 112,7% (TCD), 116,3%
  (SDN), 131,4% (TZA), 161,4% (MOZ) e 125,6% (ZWE) da queda de disposable
  (o excedente é capital, que sobe).
- Por grupo (agregado): mundo disposable −11,8% / folha −26,5% / emprego
  +11,6% / `service_jobs` −38,0%; LIC −29,3% / −82,0% / +71,1% / −69,8%; LMC
  −20,6% / −74,1% / +30,3% / −73,1%; UMC −11,6% / −38,6% / +3,2% / −37,7%;
  HIC −7,5% / −8,2% / +0,1% / −11,6%. **Quanto mais informal o grupo, maior a
  queda** — a assinatura de um estoque informal sem folha.

#### (b) Onde a renda informal nasce (e onde ela deixou de nascer)

`pop.wage_income` é a soma de `wage_income_by_level` (`labor.cpp:1068-1069`).
No caminho `services_demand` ela tem dois componentes:

1. a cascata `assigned[level][slot] × wage_by_level[slot]`
   (`labor.cpp:906-910`), alimentada por `vacancy`, que inclui
   `service_posted_by_level` (`labor.cpp:536-540`);
2. o crédito explícito de serviço
   `service_income_jobs × mix × fill × wage` (`labor.cpp:921-928`), com
   `service_income_jobs = max(0, service_jobs − service_posted_total)`
   (`labor.cpp:922-923`).

Depois, `paid_ratio = paid_total / full_level_total` (`labor.cpp:1057-1069`)
escala a folha **cheia** pela fração efetivamente paga (liquidez); `paid_total`
inclui `paid_service_bill = min(full_service_bill, service_liquidity)` e
`full_service_bill = service_jobs × power × payroll_per_job`
(`labor.cpp:1002-1024`).

O estoque informal é semeado em `service_jobs_informal`
(`day0_realistic.cpp:280`) e **não entra em `service_jobs` no tick**:
`service_jobs = service_jobs_formal + service_jobs_legacy`
(`labor.cpp:503,513`). A `informal_income[s]` (`strata.cpp:105-108`) é
**distributiva**: renormaliza `pop.wage_income` entre os quintis (com
`kInformalWagePenalty = 0,75`, `sim_constants.h:1247`), **não cria renda**.
Logo o informal só recebe se estiver dentro de `service_jobs` (via legado) ou
do crédito explícito.

- **Pré-C1-C4:** `seed_services_demand` (`services.cpp:775-791`) roda no
  primeiro tick e faz `service_jobs_legacy = service_jobs − formal ≈ estoque
  informal` (NGA 8,77M). Assim `service_jobs` = 9,42M, `posted` = 2,33M (EMA
  da demanda publicada), `service_income_jobs` = 7,09M > 0 e a folha de
  serviço = 683,6k. O informal recebia ~525k (76,5% da folha).
- **Pós-C1-C4:** C3 semeia `service_v_posted = day0_service_jobs_ilo`
  (`day0_realistic.cpp:499`) — o **estoque inteiro** de serviço — e marca
  `service_jobs_posted = day0_service_jobs_ilo; service_demand_day = ws_.day`
  (`day0_realistic.cpp:546-547`). O marcador faz `seed_services_demand`
  **pular a cidade** (`services.cpp:775`), então `service_jobs_legacy` fica 0
  (`day0_realistic.cpp:281`). No tick: `service_jobs = formal + 0 = 646,9k`;
  `posted` = 9,14M; `service_income_jobs = max(0, 646,9k − 9,14M) = 0`;
  `full_service_bill = 646,9k × wage ≈ 37,8k`; `paid_ratio` desaba e
  `pop.wage_income` cai a 41,2k. **O informal (8,82M) fica sem folha.**

A hipótese do brief ("o informal virou estoque separado e ficou sem renda")
está **certa no efeito e errada na atribuição**: o estoque já era separado
antes (`service_jobs_informal` existe no seed pré-C1-C4); quem cortou a renda
foi o **C3**, ao (i) zerar o legado e (ii) semear `V_posted` como o estoque
inteiro. O C1 só tornou o estoque sem folha **visível** (19,0M empregados
contra 41k de folha); o que estava errado no pré-C1-C4 era o contador
`employed`/`u_ilo`, não a folha.

#### (c) Canais C1 / C2 / C3: quem puxa o quê

- **C3 é o canal dominante e suficiente.** Ele mexe exatamente nas duas
  variáveis da identidade da folha: `legacy` (8,77M → 0 no NGA) e `posted`
  (2,33M → 9,14M, +292,7%). O crédito `service_jobs − posted` vira negativo e
  clampa em 0; `full_service_bill` passa a contar só o formal. Sem o C3, o
  `seed_services_demand` restauraria `legacy ≈ informal` e a folha voltaria ao
  nível pré (argumento de código; não há flag que isole C3, então não rodei
  braço novo).
- **C1 não é causa.** Ele sobe o emprego (8,86M → 19,04M no NGA) mas não toca
  `service_jobs`, `legacy`, `posted` nem a fórmula do crédito. Sozinho, com o
  C3 off, a folha ficaria no nível pré.
- **C2 não é causa no 10 d.** Ele re-ancora o `match` ao alvo
  (`employment.h:72-88`, `labor.cpp:697-708`); o `u_ilo` pós já fecha o alvo
  (NGA 0,0401 vs 0,0389; 172/172 dentro de ±2 p.p. no §16.5). O emprego sobe,
  não cai.
- **C4 não toca renda** (só as 9 nações `no_data`; proxy declarado).

#### (d) Elo com a cauda do food gate

O QA (§17 de `qa_escala.md`, linhas 397-421) mediu, no gate v2 de 90 d,
TCD 0,901 → 0,438 e SOM 0,791 → 0,551, com a média 0,9421 → 0,9346 e a
divergência aparecendo no dia 30 (0,0002) e separando entre 61 e 90 d.

No 10 d o `food_spend` **não muda** (TCD 24,9k, SOM 26,3k: comida é piso,
paga antes das outras necessidades), mas o disposable cai 80,3% (TCD) e 46,3%
(SOM), `needs_spend` cai 99,1% / 68,1% e `consumption_over_disposable` sobe
0,639 → 2,189 (TCD) e 0,607 → 0,971 (SOM). Em TCD o déficit diário
(`household_total_spend − disposable`) é 25,1k − 11,5k = 13,6k/dia; em 90
dias ≈ 1,22M, contra 1,07M de poupança → o buffer acaba por volta do dia 79,
**exatamente na janela em que a cauda separa**. Para SOM o retrato de 10 d
ainda não tem déficit (28,6k de gasto vs 29,4k de disposable), mas a razão
consumo/disposable já foi a 0,971; o elo ali é plausível, **não provado** pelo
artefato de 10 d (o QA já classifica o movimento como "redistribuição entre
nações, com média pior"). Conclusão: a queda do disposable **explica a cauda
TCD/SDN e o timing (61-90 d)**; em SOM é consistente, mas exige o bruto de
90 d para fechar.

#### (e) Veredito e correção proposta

**É bug do C3, não consequência correta do dado.** O nível de folha
pré-C1-C4 (estoque formal + informal × salário de mercado, com a penalidade
`kInformalWagePenalty` só na distribuição por estrato) é o fiel ao §15.4-C1 e
ao bloco B7; o pós-C1-C4 paga o informal **zero**. O dado ILO
(`EMP_NIFL` = share do emprego) não autoriza informal sem renda.

Correção fiel ao dado (implementada no t29 — ver (f)):

1. **Estoque pago = formal + informal + legado.** No tick,
   `city.service_jobs` (e `full_service_bill`, `labor.cpp:1002-1003`) devem
   cobrir `service_jobs_informal` já semeado — ou restaurar, no primeiro tick,
   `service_jobs_legacy = service_jobs − service_jobs_formal` antes de marcar
   `service_demand_day` (`services.cpp:782-783`).
2. **`V_posted` é fluxo, não estoque.** Se o C3 mantiver "a vaga do primeiro
   tick = emprego semeado", o crédito **não pode** subtrair
   `service_posted_total` (`labor.cpp:922-923`) da mesma base; ou o C3 semeia
   `service_demand_ema` (demanda) e deixa `service_v_posted` como vaga **nova**
   (0 no dia 0 se o estoque já está empregado).
3. **Sem constante nova.** Usa `service_jobs_informal` e `jobs_per_unit` do
   seed; a penalidade informal continua em `kInformalWagePenalty` na
   distribuição.
4. **Testes da correção:** `sim_unit_tests` (C++), `economy_integration_test`,
   `economy_ai_test`, `population_demo_test`; OFF 10 d tem de continuar
   `trajectory=d5365133`; ON 10 d re-baselina (folha e food gate); RT ON 31 =
   30+1. Re-medir o §16.5 e o gate de comida depois.

**Regressões a vigiar:** (i) se `posted` voltar a ser fluxo, a vaga do
primeiro tick pode cair e reabrir o bug do §16.3 (sobre de baixa vaga);
(ii) pagar o informal no salário de mercado sem a penalidade agregada é o
nível pré, que o §15 já aceitava; (iii) `paid_ratio` é um corte **global** —
enquanto a folha de serviço estiver subcontada, ele derruba também a folha
industrial/agrícola, então o conserto precisa acertar `full_service_bill`, não
só o crédito.

#### (f) Correção implementada — status: corrigido (t29, 06/12/2026)

- **Código** (commit `0f889eeb`): estoque pago = formal + informal + legado
  (`labor.cpp:518`); o legado passa a ser o resíduo **além** do pool informal
  (`services.cpp:787`); o fecho ON publica `formal + informal + legado`
  (`services_demand.h:197-205`, `sim_core.cpp:1609`); e `V_posted` é **fluxo**
  (`E0 × separação_dia`, `day0_realistic.cpp:473-546`), não estoque. Suíte
  C++ 412/412.
- **Números** (10 d ON; pré → bug → corrigido; consolidado em
  `G:/opengs_tmp/r6/c3fix_on10.json`):

| Nação | folha (`wage_income`) | disposable | food/C (serv) |
|---|---:|---:|---:|
| NGA | 687,0k → 41,2k → **558,8k** | 1,281M → 0,839M → **1,204M** | 0,277 → 0,369 → **0,277** |
| TCD | 55,8k → 3,2k → 17,9k | 58,2k → 11,5k → 20,7k | 0,670 → 0,992 → 0,986 |
| SDN | 311,0k → 4,6k → 79,0k | 320,4k → 56,8k → 106,9k | 0,767 → 0,973 → 0,947 |
| TZA | 83,2k → 8,5k → 83,6k | 117,4k → 60,5k → 118,8k | 0,789 → 0,995 → 0,769 |
| USA | 11,591M → 10,897M → 11,621M | 13,609M → 12,817M → 13,640M | 0,173 → 0,185 → 0,173 |

- **ILO**: 171/172 dentro de ±2 p.p.; global 5,467% contra alvo 5,304%
  (+0,16 p.p.). Único fora: **PAK** (+2,31 p.p.).
- **PAK (resíduo aceito)**: `--underemployment=0` reproduz o PAK bit a bit
  (`G:/opengs_tmp/r6/c3fix_pak_under0.json`); o desvio **não** vem da
  reserva/fluxo de vagas do subemprego, e sim de feedback de renda/estrutura.
  Aceito como resíduo (171/172), sem calibrar.
- **TCD/SDN**: folha e food/C continuam abaixo do pré mesmo corrigidos, mas
  **não** pelo clamp do C3 — `service_wage_market_per_job` desabou no
  pós-C1-C4 (TCD 0,534 → 0,085; SDN 12,99 → 0,090). É salário por posto
  pós-C1-C4; caracterizar no bruto de 90 d.
- **Caminho OFF intacto**: gate 10 d `trajectory=d5365133`; RT OFF 31 save
  `7f53cd2e`/status `634fabfe`, 0 diffs.
- **RT ON 2 d fechado (t30, 06/12/2026; commit `02dd95ce`)**: a migração diária
  subtrai `age_band[0]` sem re-derivar `pop.children` (só o mês demográfico o
  faz). O save gravava `students` (derivado do `children` **stale**), mas não o
  `children`; o load o refazia do `age_band` já migrado e o `students` do dia
  seguinte divergia (3e-5 absoluto, 5,5e-9 relativo). Bloco aditivo
  `labor.children` **só** com a flag de migração (OFF byte-idêntico); suíte C++
  413/413. RT ON 2 d `6da0ee3e`/`84c1870d` (0 diffs).
- **Pendência do RT ON 31 (não fechada por este fix)**: com `children`/`students`
  exatos o RT ON 31 (30+1) **ainda** diverge: 1º diff no save
  `bop.ca.BIH` (1 ulp — `19180.2184641969` nos dois, bits diferentes) e no
  status `cities[12].service_profit` (1 ulp). `students` saiu da lista de
  divergências. É a mesma classe (derivado de fluxo recomputado no load), mas
  fica para leva própria — nada foi calibrado para mascará-la.

### 15.7 Diagnóstico do C3 — por que `V_posted` como fluxo piora o 90 d (06/12/2026)

> **Escopo original: diagnóstico; a correção do §15.7.4 foi IMPLEMENTADA em
> 06/12/2026 (commit `73e90470`, status e medições em §15.7.7).** O texto
> abaixo é o diagnóstico que fechou a álgebra, mantido como registro. Nenhum
> run novo do Godot naquele momento; só
> leitura dos artefatos já publicados. Comparados:
> `G:/opengs_tmp/r6/ilo_fix_on90.json` + `_raw` (C1+C2+C4 + **C3-v1**,
> `V_posted` = estoque, §16.3) e `c3fix_on90.json` + `_raw` (C3-v2, `0f889eeb`,
> t29). Para o fluxo de vagas, os probes de 10 d que publicam
> `service_jobs_posted`: `reancora_probe.json` (v1) e `c3fix_on10_raw.json`
> (v2). Decomposição bruta em `G:/opengs_tmp/r6/diag_157_flows.js` (só leitura;
> temporário fora do repo). HEAD `29b5e740`.

**Resposta curta.** O C3 corrigido trocou a **base de tempo de `V`** (estoque →
fluxo) sem trocar a **fórmula que consome `V`** — e ela é de estoque. O
`employment::step` faz `hires = match_dia × min(U, V)`; com `V` em vagas *por
dia*, o produto tem unidade de vagas/dia² e o ponto fixo deixa de ser
`sep/(match+sep)` e passa a ser `1 − (match/sep)(V/L)`. Onde o fluxo postado
do tick fica **abaixo do estoque de desempregados** (`V < U`) o vínculo morde;
onde `V ≫ U` (HIC) nada muda. Os 7 novos fora são exatamente as nações cujo
`V/U` cruzou de ≥1 para <1 entre o C3-v1 e o C3-v2.

#### 15.7.1 O que mudou (números)

| métrica | pré (C3-v1, estoque) | pós (C3-v2, fluxo) |
|---|---:|---:|
| dentro de ±2 p.p. | **159/172** | **152/172** |
| ILO global (pw, 172) | **5,5725%** | **5,6888%** |
| alvo pw | 5,2009% | 5,2009% |
| bias global (p.p.) | +0,372 | +0,488 |
| bias LIC (pw, p.p.) | +1,222 | **+2,000** |
| bias LMC (pw, p.p.) | +0,437 | +0,519 |
| bias UMC (pw, p.p.) | +0,133 | +0,149 |
| bias HIC (pw, p.p.) | +0,118 | +0,118 |
| fora do gate | 13 | **20** |

- O erro **não é uniforme**: HIC fica 52/53 e UMC 44→43/45; quem muda é LMC
  (43→38) e LIC (19→18, bias +1,22 → +2,00). A piora está onde o estoque formal
  de serviço é pequeno perto da força (alta informalidade), não no mundo rico.
- **Todos os 20 fora do pós-fix (e os 13 do pré) são positivos** — o viés é
  sempre desemprego alto demais, nunca baixo. Os **7 novos** fora são todos de
  informalidade medida alta no dia 0: SDN 0,810 · AGO 0,815 · HTI 0,550 ·
  COG 0,550 · MRT 0,550 · PSX 0,485 · VCT 0,350 (5 LMC, 1 LIC, 1 UMC).
- (b) do brief, medido: CZE **+0,0026 p.p.**, LSO **+0,00017**, MWI **−0,0081**,
  TJK **−0,00009** — na prática intocados, mas não literalmente bit-idênticos.
  A razão está no §15.7.3.

#### 15.7.2 A conta do equilíbrio real vs alvo

##### (a) O que o código faz (não o ideal)

- `employment.h:450-485` — `open_slot = max(0, vacancies[level]) −
  emprego_no_slot`; `hires = match_dia × min(U_edu, open_slot)`;
  `layoffs = sep_dia × E`. A função lê `vacancies` como **estoque de posições**
  (subtrai o emprego para achar a vaga aberta).
- `labor.cpp:727-733` — com `services_demand`,
  `vacancies = employed_by_level + service_posted_by_level`; logo
  `open_slot = service_posted` — um **fluxo diário** entrando no lugar do
  estoque.
- `employment.h:82-88` (C2) — `match_n = sep × (1 − s*)/s*`.

##### (b) O ponto fixo que o código implementa

Seja `m` o match mensal e `σ = 0,02` a separação mensal (diários `m/30`,
`σ/30`). Com `V` **estoque**:

```
σ·E = m·min(U, V)   →   V ≥ u·L :  u* = σ/(m+σ) = s*      (o alvo do C2)
                        V < u·L :  u* = 1 − (m/σ)·(V/L)
```

O vínculo começa em `V < s*·L` (Beveridge: `V = U`). Com `V` **fluxo** `v`:

```
hires = (m/30)·v   [unidade errada]  →  E* = (m/σ)·v
sob esta fórmula, o fluxo que sustentaria o alvo seria  v = s*·L
sob o contrato de fluxo correto (§15.7.4),            v* = σ_dia·(1−s*)·L
```

E o seed do C3-v2 é `v0 = σ_dia·E0 = σ_dia·(1−s*)·L`. Logo

```
v0 / v* = σ_dia·(1−s*) / s* = m_dia = m/30
```

ou seja, **o seed está curto por `1/m_dia`** — de 67× (EUA) a 227× (HTI).
Isso não invalida o seed: ele é exatamente a *reposição diária* do alvo. O que
está errado é multiplicá-lo por `m_dia` no matching.

##### (c) Conta para SDN/HTI (ruins) e USA (bom)

`σ_dia = 0,000667`; `v0 = E0·σ_dia`; `V* = s*·L`; `hires_0` do seed no contrato
de estoque (`m_dia·v0`) contra a reposição `σ_dia·E0`:

| nação | L (M) | E0 (M) | s* | m_mês | m_dia | v0 = E0·σ_dia | V* = s*·L | v0/V* = m_dia | hires_0 × reposição |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| SDN | 3,966 | 3,667 | 7,53% | 0,2457 | 0,00819 | **2.445** | **298.600** | 0,00819 | 20 × 2.445 (×122) |
| HTI | 1,581 | 1,373 | 13,12% | 0,1324 | 0,00441 | **915** | **207.400** | 0,00441 | 4 × 915 (×227) |
| USA | 64,566 | 61,801 | 4,28% | 0,4471 | 0,01490 | **41.200** | **2.765.000** | 0,01490 | 614 × 41.200 (×67) |

O seed sozinho já ficaria abaixo da reposição em **todas** as nações; o que
separa SDN/HTI de USA é o **tick**: o fluxo postado do dia 10
(`c3fix_on10_raw.json`, `service_jobs_posted`) é `0,76×U` no SDN e `0,66×U` no
HTI, mas `5,9×U` nos EUA. Esses `V` produzem:

| nação | s* | V_posted d10 | U d10 | V/U | `u* = 1 − (1−s*)/s*·(V/L)` | u90 observado |
|---|---:|---:|---:|---:|---:|---:|
| SDN | 7,53% | 240,0k | 314,7k | **0,76** | **25,7%** | 11,41% |
| HTI | 13,12% | 141,3k | 214,1k | **0,66** | **40,8%** | 16,71% |
| AGO | 10,39% | 422,0k | 568,6k | 0,74 | 30,3% | 13,73% |
| COG | 10,00% | 151,9k | 171,2k | 0,89 | 17,3% | 12,19% |
| MRT | 12,08% | 74,3k | 87,5k | 0,85 | 22,4% | 14,34% |
| PSX | 28,71% | 93,9k | 264,2k | 0,36 | 74,3% | 31,37% |
| VCT | 21,15% | 1,4k | 2,5k | 0,57 | 54,3% | 24,24% |
| USA | 4,28% | 16.260k | 2.762k | **5,89** | não vincula (→ s*) | 4,317% |

- O `u*` implícito **não** é o valor de 90 d: o sistema está a caminho dele, e
  o `V` anda junto (caixa/demanda). O que importa é o sinal e a ordem: quanto
  menor `V/U`, maior o alvo implícito e mais rápida a deriva.
- A deriva medida (`u90 − u10`, p.p.) é maior exatamente nos 7:
  SDN +3,48 (pré +1,43) · HTI +3,18 (+1,94) · AGO +2,84 (+1,49) ·
  VCT +2,70 (+1,45) · PSX +2,28 (+1,71) · COG +1,84 (+0,93) · MRT +1,79 (+1,11).
  Note que o pré-fix **também** derivava — mais devagar (ver §15.7.3).
- O teste que fecha a hipótese: **27 nações** cruzaram `V/U` de ≥1 para <1
  entre v1 e v2. Todos os 7 novos fora estão nessas 27; as outras 20 seguem
  dentro no 90 d mas todas derivam (DJI +2,96, MOZ +4,26, SSD +3,92, UGA +3,38,
  YEM +3,87 p.p.). `corr(log V/U, erro 10 d) = −0,455`; quem está com `V/U<1`
  erra +0,47 p.p. contra +0,13 de quem não está.

##### (d) O segundo vínculo — escolaridade e energia (declarar, não calibrar)

SDN e HTI têm **100% da força no nível 0**, e o mix de serviço é
`{0,62; 0,30; 0,08}` (`sim_labor.h:56`). A vaga efetiva do nível 0 é
`0,62 × V_posted × service_power` — em SDN, dia 10, ≈149k × `service_power`
contra `U = 315k`, que morde antes do agregado. O `hires_ema` medido em SDN no
dia 10 (**200/dia**) só fecha com `service_power ≈ 0,16`. O contrato precisa
declarar que o `V` do matching é `V_posted × power × mix[level]`, não o
`V_posted` bruto.

##### (e) O dado que falta

O `_raw` de 90 d **não publica** `service_jobs_posted` por nação (só o probe de
10 d publica). Os snapshots `r5_diag.pools` (dias 0/10/90) trazem
`hires_ema`/`layoffs_ema` por célula, mas não `V_posted`. Sem esse campo não é
possível medir `V/U` **no dia 90** — só no dia 10. Não rodei sonda por isso: a
série diária de `u` + os fluxos de contratação/separação já separam o canal.

#### 15.7.3 Veredito: artefato × inconsistência nova

**As duas medições são artefatos de naturezas diferentes.**

- **Pré-fix (C3-v1) — 159/172 é artefato de contabilidade dupla.** `V` era o
  estoque inteiro de serviço (`V ≫ U` → `min(U,V)=U` → `u* = s*`), então o
  equilíbrio estava no alvo *por construção*. Mas o estoque de serviço contava
  duas vezes com significados incompatíveis: **vaga aberta** para o matching
  (`posted` = estoque inteiro) e **emprego a pagar** para a folha (só a parte
  formal, `service_jobs = formal`). O ILO estava certo sobre um `V` que a folha
  não pagava. Daí ILO bom + folha zerada (§15.6-A). A deriva de 90 d já
  aparecia em versão lenta (+0,9 a +1,9 p.p. nos 7) porque o estoque semeado
  decai/é capeado.
- **Pós-fix (C3-v2) — 152/172 é inconsistência nova, de unidade.** O C3
  acertou a folha (formal+informal+legado pago; `E0` como reposição), mas o
  `V_posted` — um fluxo — continua entrando na fórmula de **estoque** do
  `employment::step`. Não é consequência do dado: a separação é idêntica nos
  dois runs; só a contratação mudou, e só onde `V` caiu abaixo de `U`.

Prova numérica do "só a contratação mudou" (EMA por célula, `pools`, em
milhões/dia):

| nação | posted d10 v1→v2 | hires d10 v1→v2 | layoffs d10 v1→v2 | hires d90 v1→v2 | layoffs d90 v1→v2 |
|---|---:|---:|---:|---:|---:|
| SDN | 1.481,2k → 240,0k | 0,600 → **0,200** | 0,600 → 0,600 | 1,400 → **0,600** | 2,300 → 2,300 |
| HTI | 632,4k → 141,3k | 0,200 → **0,100** | 0,200 → 0,200 | 0,400 → **0,300** | 0,900 → 0,800 |
| AGO | 1.834,4k → 422,0k | 0,800 → **0,300** | 0,800 → 0,800 | 1,900 → **1,100** | 3,000 → 2,900 |
| USA | 52.120k → 16.260k | 10,8 → **10,8** | 10,8 → 10,8 | 39,5 → **39,5** | 39,2 → 39,2 |

- **CZE/LSO/MWI/TJK (b) têm explicação:** LSO/MWI já estavam com
  `V/U = 0,42/0,43` **nos dois** runs — o `posted_cap` de caixa já limitava o
  "estoque" do v1, então o v2 não muda nada; CZE (25,2 → 9,0) e TJK (51,0 →
  18,0) continuam acima de 1. Por isso o C3 não os toca: o erro deles é resíduo
  pré-C3, não C3.
- **Nota de método:** o gate ON 10 d (171/172, +0,16 p.p.) **era verde e
  continua verde** — essa classe de erro é uma deriva lenta e só aparece no
  90 d. O gate de 10 d está cego para o C3-v2.

#### 15.7.4 Correção fechada em álgebra (sem calibrar)

Contratos no mesmo espírito dos C-*:

- **C-MATCH-TIME.** `hires = m_n·min(U, V)` é contrato de **estoque**
  (`V` = posições). Para **fluxo** `v` (vagas novas/dia) o contrato é
  `hires = min(m_n·U, v)`.
- **C-KNIFE.** `u* = s*` exige `V ≥ s*·L` (estoque) **ou**
  `v ≥ σ_dia·(1−s*)·L` (fluxo) — no estoque, `V = U` (Beveridge).
- **C-SEED.** `v0 = σ_dia·E0 = σ_dia·(1−s*)·L0` — é o seed do C3-v2 e é o
  **piso** do fluxo de reposição. Está certo *para o contrato de fluxo*.

Fecho recomendado (fluxo; mantém o seed e a folha):

```
hires = min( m_n · U ,  v_posted · power · mix[level] )
```

Equivalente algébrico **sem tocar `employment.h`**: passar ao passo a vaga em
"estoque-equivalente" `V_eff = v / m_dia`, porque
`m_dia·min(U, v/m_dia) = min(m_dia·U, v)`. Uma divisão no `labor.cpp`, sem
constante nova.

Por que **não** re-derivar `match_n` com o `V` de fluxo: exigir `u*=s*` com
`hires = m·v0` e `sep = σ·E0` dá `m = σ(1−s*)L/v0 = 1` — 100% ao dia, toda
vaga preenchida no mesmo dia. Não é calibração pequena; é outro modelo.

Por que **não** semear `V = s*·L` (opção estoque, C3-v1 sem o duplo uso): a
álgebra fecha, mas exige postar `s*·L` por dia (298,6k no SDN, 2,77M nos EUA),
que o caixa e a demanda não financiam (D6) — voltaria a morder pelo
`posted_cap`. O fluxo só exige `σ(1−s*)L` (2,4k no SDN), que a demanda financia.

**Declaração obrigatória.** Quando `v < σ_dia(1−s*)L` (caixa/demanda abaixo da
reposição), publicar `constrained` (como `no_data`) em vez de derivar em
silêncio; aí `u* = 1 − v/(σ_dia·L)`. O teste
`ESCALA 15.6-A C3` (`test_day0_realistic.cpp`) codificava a base
de estoque (`posted < 0,01 × day0_service_jobs_ilo`) e não testava o ponto
fixo; foi reescrito para a base de fluxo e ganhou o teste de ponto fixo em
§15.7.7, senão a suíte passaria com o contrato incompatível.

#### 15.7.5 Food gate v2 — ESP/GBR/CUB (2 parágrafos; vira item de QA)

**Não é razão de preço.** O portão (`TrajectoryDigest.food_ratios` →
`status.light.p_need/p_consumed` → `pop.need`/`pop.consumed`,
`consumption.cpp:708-800`) compara **toneladas-equivalentes de grão**:
`need` é físico (`simulation_population × kNeedPerCapita`, depois `Σ need_s`) e
`consumed` é `quantidade × food_calories`. ESP 0,9683, GBR 0,9715 e CUB 0,9449
contra o limiar 0,975 significam 0,7–3,5% da necessidade diária não comprada —
não fome (a média mundial é 0,940 e a mediana 1,000), e o C3 não toca nisso
(ESP idêntico a 4 casas pré/pós; GBR/CUB ±0,002).

**O que pode ser artefato é a composição, não o preço.** A compra é
`min(buy_tons, market.stock)` e a cesta split financia `effective`; um mix de
produtos com baixo `food_calories`/tonelada, um stock-out de item ou
`effective < desired` derrubam o numerador sem fome. Item de QA: para
ESP/GBR/CUB, publicar `pop.need`, `pop.consumed`, `consumed_by_category` e
`market.stock`/`price` por produto no dia do portão e classificar (i) stock-out,
(ii) mix calórico, (iii) financiamento (`basket_split`). Se for (i)/(ii), o
portão mede "tonelada-equivalente disponível na prateleira", não fome.

#### 15.7.6 Riscos, o que re-baselina e testes (quando implementar)

- **Contrato.** C-MATCH-TIME é mudança de contrato C++ (mesmo que via
  `V_eff`): exige teste novo do ponto fixo e revisão do `qa-docs` antes de
  entrar. O `ESCALA 15.6-A C3` atual precisa ser reescrito para a base de fluxo.
- **Re-baseline.** Implementar o fluxo sobe a contratação nas 27 → folha e
  caixa sobem; re-medir o gate de caixa (§14), o §16.5 (10 d) e o 90 d.
- **OFF intocado.** O fluxo só existe em `services_demand` + `day0_realistic`;
  o gate OFF 10 d tem de continuar `trajectory=d5365133` e o RT OFF 31 nos pins
  `7f53cd2e`/`634fabfe`. RT ON 31 = 30+1 continua pendente da classe
  `bop.ca.BIH`/`service_profit` (1 ulp) já registrada em §15.6-A(f).
- **Regressões a vigiar:** (i) subir `hires` sem caixa aumenta a dívida do
  serviço; (ii) o vínculo por escolaridade/energia (`power × mix`) pode manter
  o SDN preso mesmo com o fluxo corrigido — daí a declaração `constrained`;
  (iii) `posted` como fluxo não pode voltar a ser usado como base da folha (a
  folha usa `service_jobs`, correto desde `0f889eeb`).

#### 15.7.7 Implementação (06/12/2026) — C-MATCH-TIME e C-KNIFE

**Forma escolhida:** o fecho primário do §15.7.4,
`hires = min(m_n·U, v_posted·power·mix[level])`, realizado pelo equivalente
algébrico que o próprio §15.7.4 autoriza: a vaga entregue ao
`employment::step` é `V_eff = v/match_day` somada ao emprego do nível (o
passo subtrai o emprego para achar a vaga aberta). Não houve mudança de
constante; a assinatura só ganhou o parâmetro com default
`vacancy_in_flow_equivalent` no fix do QA de 06/12 (§15.7.8), sem tocar o
caminho OFF.

- `gdextension/src/sim/employment.h` — helpers do contrato:
  `flow_vacancy_equivalent(v, match_day)` (C-MATCH-TIME),
  `flow_floor(s*, sep_dia, L)` e `flow_equilibrium(v, sep_dia, L)`
  (C-KNIFE).
- `gdextension/src/sim/labor.cpp` — no caminho `services_demand`, a vaga do
  matching é `employed_by_level + v_posted_by_level/match_day`; o piso
  `v0 = sep_dia × E0` é publicado por cidade e, abaixo dele, a cidade sai
  `constrained` com `u* = 1 − v/(sep_dia·L)`; acima, `u* = s*`.
- `gdextension/src/sim/day0_realistic.cpp` — o seed publica o piso `v0`
  (`E0 × sep_dia = σ_dia(1−s*)L0`), `constrained = false` e `u* = alvo`.
- `gdextension/src/sim/sim_types.h` e `gdextension/src/economy_sim.cpp` —
  campos derivados `service_flow_floor`/`service_flow_constrained`/
  `service_flow_u_implicit`, somente no status ON (`services_detail`);
  `tools/day0_probe_test.gd` agrega os três por nação.

**Testes.** `ESCALA 15.6-A C3` deixou de codificar a base de estoque: agora
exige `posted = v0 = σ_dia(1−s*)L0`, `service_flow_floor = v0`,
`constrained = false` e `u* implícito = alvo` no seed. Novo
`ESCALA 15.7 C-MATCH-TIME` roda o `employment::step` com `{sep, match_n, v0}`
do seed e prova que `u` converge para o alvo partindo dos dois lados, em
SDN-like (7,53%) e HIC (4,28%); abaixo de `0,5·v0` o ponto fixo é
`1 − v/(sep_dia·L)` (o ramo `constrained`), e a álgebra
`match_day·min(U, v/match_day) = min(match_day·U, v)` fecha em `1e-12`.
Suíte C++ **420/420** (15.014 asserções).

**Medições (06/12/2026, sob o lock; artefatos em `G:/opengs_tmp/r6/vflow_*`).**

- **OFF intocado:** gate 10 d `trajectory=d5365133`; RT OFF 31 save
  `7f53cd2e…`/status `634fabfe…` (0 diffs).
- **RT ON 2 d:** save `a61d4231…`/status `223c3a88…` (0 diffs). O resíduo de
  1 ulp do ON 31 é o pré-existente de §15.6-A(f), não piorou.
- **Sonda ON 10 d** (`vflow_on10.json`; mesmos args do `c3fix_on10`, sem
  `basket_reanchor`): **172/172** dentro de ±2 p.p. (c3fix 171/172; PAK
  +2,31 → +1,92 p.p.) e ILO global **5,4217%** vs alvo 5,3044%
  (+0,117 p.p.; c3fix +0,163). NGA folha 558,8k e disposable 1,204M
  (diferença < 0,003% vs c3fix: sem regressão).
- **Piso no dado real:** `service_flow_floor` por nação reproduz a tabela do
  §15.7.2(c) — SDN 2.444,7 · HTI 915,5 · USA 41.200,8 vagas/dia. No dia 10
  nenhuma cidade está abaixo do piso (`constrained = 0`): o fluxo postado
  ainda é ≫ v0; a declaração existe para o caso de caixa/demanda baixos.
- **90 d:** re-gate lançado desanexado com os mesmos args do `c3fix_on90`
  (`vflow_on90_raw.json` + `vflow_on90.json`), ainda em execução na entrega.

#### 15.7.8 Fix do decremento de `open_slot` (QA 06/12, §22/§27)

O QA mediu que o decremento da vaga aberta usava `hired` (= `match_dia ×
take`) mesmo quando a vaga chega em fluxo-equivalente (`v/match_dia`,
pessoas). Nessa base, contratar `hired` pessoas consome `take` unidades da
vaga; com `-= hired` sobravam ~97% do slot e o MESMO slot podia servir 2–3
escolaridades no dia (até ~3×`v`, capado por `m·U`), quebrando o
`min(m·U, v)` do §15.7.4 por (escolaridade, slot) — o teste 15.7 cobria só
um nível.

**Correção.** `employment::step` ganhou o parâmetro
`vacancy_in_flow_equivalent` (default `false`). No caminho
`services_demand` (`labor.cpp`) o decremento é `-= take`; no caminho de
ESTOQUE (OFF) continua `-= hired` (ali a vaga é posição em pessoas e cada
contratado ocupa uma posição) — por isso o OFF segue bit a bit. Não há
constante nova. Novo teste **`ESCALA 15.7 vaga aberta não serve 2
escolaridades no mesmo dia`**: duas escolaridades sem vaga própria
disputam o slot 0 com fluxo `v = 30`; a contratação total é exatamente `v`
(com `-= hired` passaria de ~2`v`).

**Medições (06/12/2026, sob o lock; `G:/opengs_tmp/r6/r6fix_*`).** Suíte
C++ **428/428** (15.080 asserções; 427 do HEAD + o teste novo). Gate 10 d
OFF `trajectory=d5365133`; RT OFF 31 save `7f53cd2e…`/status `634fabfe…`
(0 diffs). 90 d ON re-medido com o fix: **170/172**, ILO global 5,4829%,
`trajectory=94cc0ee2…`; CZE e TJK seguem os dois únicos fora — o fix não
toca o caso CZE (§15.8; a vaga postada de CZE é ≫ `m·U`).

### 15.8 CZE no 90 d — a taxa oscila por COMPOSIÇÃO da força (escolaridade/idade), não por separação × contratação (06/12/2026)

**Observação.** CZE fechou o 90 d em **5,018%** (alvo 2,785%; +2,233 p.p.)
e o dia 10 em 2,765%. Não é deriva monótona: a série diária do `r5_diag`
oscila **2,18% ↔ 5,54%** a cada fechamento mensal e o dia 90 caiu na fase
alta (média dos dias 2–90 = 3,55%, mediana 2,81%). Os dois braços dão o
mesmo valor no dia 90 (`vflow_on90_raw.json` e `c3fix_on90_raw.json`,
Δ = 5,7e-7) e a sonda nova com o fix do `open_slot` (§15.7.8) também
(`r6fix_on90_raw.json`, 5,018%) — não é o C3/15.7 nem o item 522.

**Qual fluxo descola: a FORÇA, não o emprego.** Sonda somente-leitura
`G:/opengs_tmp/r6/cze_probe_raw.json` (cópia do harness do c1 com
`--r5-diag`; `trajectory=a21c3044…`, idêntico ao gate) — cidade PRA:

| dia | `labor_force` | `employed` | `unemployed` | `education[0]` | `hires_ema` / `layoffs_ema` |
|---:|---:|---:|---:|---:|---:|
| 33 | 781.221 | 759.197 | 22.023 | 0 | 336 / 335 |
| 34 | 754.955 | 738.511 | 16.444 | 33.556 | 337 / 340 |
| 36 | 754.997 | 738.296 | 16.700 | 33.556 | 341 / 350 |
| 37 | 780.688 | 738.790 | 41.898 | 0 | 362 / 355 |

O fechamento mensal da demografia (`cadence_due`, período 30) reimpõe em
`education::set_band_years` o gradiente DECLARADO de anos por quintil
(`kStrataEducation`). Na faixa jovem a média fica logo abaixo de
`kBandLowYears = 8` num quintil: **33.556 pessoas de PRA** (8.694 de BRN)
passam de nível 1 para nível 0 (`level_for_years`), e como a participação
do nível 0 é 0, elas saem da força. O `add_completed_years` diário
(+3 anos / 1.095 d sobre a coorte que estuda) empurra os anos de volta
acima de 8 em 3–17 dias; o retorno entra na força **sem contratação
correspondente** (no mergulho `m·U` era baixo) e aparece como desemprego
instantâneo: +25,2 mil em PRA (dia 36→37) e +6,5 mil em BRN (35→36). BRN
repete em 33–36 e PRA em 64–81; o dia 90 cai na cauda desse retorno.

O `split_employment` mantém o emprego da célula no nível 1 pela folga do
nível 0 (o resíduo vai aos níveis com espaço) — o mergulho reduz o
desemprego, não o emprego: é a mesma massa de emprego vista por outra
composição. O fechamento mensal ainda reescala o emprego das células pela
variação de pessoas da faixa (`fill_cells_from_bands`): −20,7 mil em PRA e
−5,4 mil em BRN no dia do fechamento, sem demissão de planta (o
`crisis.jobs_cut` do mundo inteiro no 90 d é 121,8).

**O que NÃO é.** Não é separação > contratação em setor algum: no dia do
salto de PRA, `hires_ema` (362) > `layoffs_ema` (355), e no dia 90, 663 vs
471; o emprego até sobe. Também não é a informalidade (o C1-A publica
`u = U/L` sem o fator `1−inf`; o `informality_rate` sobe/desce junto
porque o estoque informal é derivado do desemprego, não o contrário), nem
o item 522: a vaga postada de PRA é ~200 mil/dia e `v/match_dia` ≫ `U` —
o slot nunca morde nessa cidade.

**Resíduo estrutural (declarado, sem calibrar).** Fora da oscilação, o
nível 1 de CZE fica em ~5,7–7,6% enquanto o nível 2 fica em ~3,07%: a
força é 57% nível 2 (Barro-Lee: anos > 12) e a mistura fixa das vagas de
serviço é 62/30/8 (`kLaborServiceMix`); ~184 mil pessoas de nível 2 ficam
subempregadas nos slots 0/1 e ocupam a vaga que o nível 1 disputaria. É a
mesma composição que o §23 viu em CZE/EST/CHE; não se calibra contra o
alvo.

**Correção candidata (derivada do dado, não implementada).** (1) Preservar
o NÍVEL das células no fechamento mensal: `set_band_years` não pode fazer
uma célula cruzar as fronteiras de 8/12 anos só por reimpor o gradiente
declarado — só a conclusão/envelhecimento real move o nível (evita a
saída/volta de 33,6 mil pessoas da força). (2) Reescalar o emprego das
células pelo fator do POOL no fechamento (`fill_cells_from_bands`), não por
faixa, para o fechamento não destruir emprego fora do pêndulo. A (1) é a
que ataca o salto de +2,5 p.p. que derruba o dia 90; a (2) remove o
vazamento de emprego de −2,7% no mesmo dia. Nenhuma constante nova.

### 15.9 Piso friccional estrutural ≈ 1,9608% (`match_mês ≤ 1`) — declaração (06/12/2026)

O contrato do §15.7.4 aplica acima do piso uma taxa de match derivada do
alvo (`match_n = sep(1−s*)/s*`). O passo diário aceita no máximo **1
match por trabalhador por mês**: `rates_from_month` prende `match_month` em
[0, 1] (`employment.h:52-58`) e `c2_match_rate_month` também
(`employment.h:82-88`). Com `sep = 0,02/mês`, o menor equilíbrio
alcançável é

    s*_piso = sep / (1 + sep) = 0,02 / 1,02 = 1,9608%.

País com alvo abaixo disso exigiria `match_mês > 1` e cai no piso: `TJK`
0,081% (match exigido 24,67), `QAT` 0,103% (19,40), `NER` 0,403% (4,94),
`THA` 0,604% (3,29) e `SLB` 0,694% (2,86) — os cinco alvos <2% do dado.
No 90 d eles param em 2,042–2,084% (piso + composição), não no alvo.

**Lista declarada do piso (06/12/2026).** Com o alvo ILO lido no §18.3.5,
**BDI** (1,03%) e **COD** (1,47%) também ficam abaixo de 1,9608% e entram na
lista declarada do piso — o resíduo `piso − alvo` deles é estrutural, não
deriva nova. Para os dois, o critério de leitura também é
`max(±2 p.p., piso)`.

**Declaração:** o piso é propriedade do passo diário, não defeito do dado;
o resíduo `piso − alvo` é **estrutural e declarado** e NÃO se calibra (nem
se mexe em `sep`, no clamp do match ou no alvo observado). Para o gate de
90/365 d a leitura correta nesses países é `max(±2 p.p., piso)`: o TJK
falha hoje por 0,003 p.p. acima do limite justamente porque o piso está
dentro da banda (erro 2,003 p.p.); NER (1,66), QAT (1,94), THA (1,45) e
SLB (1,35) ficam dentro porque o erro `piso − alvo` cabe em ±2 p.p. Fica
registrado para o gate de 365 d do §16.5.

## 16. DISTRIBUIÇÃO ILO — IMPLEMENTAÇÃO C1–C4 (05/12/2026)

**Escopo: implementação das correções do §15.4, todas gated por
`rework.day0_realistic` ON.** O mundo default OFF (flag false) não muda: o
gate 10 d continua `trajectory=d5365133` e o RT OFF 31 mantém os pins
`21574544`/`634fabfe`. C5 (cobertura EMP_NIFL) fica fora desta leva.

### 16.1 C1 — domínio do split formal/informal (C1-A do §15.4)

- **Seed** (`gdextension/src/sim/day0_realistic.cpp`):
  `u_formal = u_alvo` (sem `/ (1 - informal)`), `desempregado = u_alvo × L` e
  `empregado = L − desempregado`. O quociente antigo estourava ≥ 1 em AGO,
  MWI, LSO, SDN, TCD, GAB, BFA e BWA e o clamp zerava o emprego no dia 0.
- **Métrica publicada** (`gdextension/src/sim/employment.h`,
  `published_ilo_rate`): com `day0_realistic` ON, `u_ilo = desempregado / L`
  (sem o fator `1 − informal`); foi a variante C1-A, coerente com EMP_NIFL =
  share do emprego. OFF mantém `u_formal × (1 − informal)` bit a bit. Os três
  pontos de publicação (`status_city`, `status_nation`, `get_region_status`)
  usam o helper.
- **Teste** `ESCALA C1` em `gdextension/tests/test_day0_realistic.cpp` cobre
  as 8 nações: emprego > 0, `u_formal = alvo` e a métrica ON = alvo.

### 16.2 C2 — fricção por nação derivada do alvo

- Áncoras no `employment.h`: `s* = u_alvo` (o “ou `u_alvo_n` se C1-A entrar”
  do §15.4-C2), `match_n = sep × (1 − s*) / s*`, com `sep = 0,02` global,
  `match_n ∈ (0, 1]` e piso positivo para alvo no teto.
- `gdextension/src/sim/labor.cpp` aplica `match_n` por `city.nation` quando
  `day0_realistic` ON e não há override explícito de
  `people.match_rate_month` (o override de laboratório vence). Nação sem alvo
  fica no default global; o seed já marca `no_data`.
- **Teste** `ESCALA C2`: `sep / (match + sep) = s* = alvo`, saturação em 0,999
  sem match negativo/divisão por zero.

### 16.3 C3 — seed da demanda de serviço alinhado à vaga do tick

- `gdextension/src/sim/day0_realistic.cpp`: para cada setor,
  `service_demand_ema[setor] = (day0_service_jobs_ilo × peso_setor) /
  jobs_per_unit` e `service_v_posted[setor] = day0_service_jobs_ilo ×
  peso_setor` (mesmos pesos das firmas). O marcador `service_demand_day` evita
  que o `seed_services_demand` do primeiro tick reescreva a EMA. Agricultura e
  indústria continuam estoque legado declarado fora do serviço (`legacy = 0`).
- **Teste** `ESCALA C3`: `Σ EMA × jobs_per_unit = Σ V_posted =
  day0_service_jobs_ilo` e o marcador igual ao dia.

### 16.4 C4 — proxy declarado para os 9 `no_data` setoriais

- `tools/data_pipeline/build_sector_employment.py`: as 9 nações sem nenhum ano
  completo (CAF, DMA, ERI, KNA, LBY, PRK, SAH, TKM, XKX) recebem a MESMA regra
  de proxy do arquivo (mediana do grupo renormalizada; grupo com < 5
  observações ou INX → mediana global), `status=proxy`, `proxy=true` e a flag
  no diagnóstico (`coverage.proxy_fill`). `data/definitions/economy/
  sector_employment_2026.json` foi regenerado; os 170 registros observados não
  mudaram.
- `gdextension/src/edge/definitions_loader.cpp` lê `proxy` e o info publica
  `proxy_flag`; o seed aceita a linha como `valid` (não cai no `continue`).
- **Teste** de dados: a suíte C++ continua 408/408; os 3 `no_data` com alvo
  ILO (DMA, KNA, LBY) ficam dentro de ±2 p.p. na sonda de 10 d.

### 16.5 Medição da sonda ON 10 d (`day0_probe --nations=all`)

Artefato: `G:/opengs_tmp/r6/ilo_fix_on10.json` (bruto
`ilo_fix_on10_raw.json`; lock `G:/opengs_tmp/opengs_godot_test.lock`, guarda
6 GB). Baseline do §15.1: **136/172 dentro, ILO global 6,26%**.

| grupo | n | dentro ±2 | ILOsim(pw) | ILOalvo(pw) | bias (pp) |
|---|---:|---:|---:|---:|---:|
| LIC | 26 | 26 | 5,77% | 5,60% | +0,17 |
| LMC | 47 | 47 | 5,39% | 5,15% | +0,24 |
| UMC | 45 | 45 | 5,97% | 5,90% | +0,07 |
| HIC | 53 | 53 | 4,54% | 4,53% | +0,02 |
| INX | 1 | 1 | 7,60% | 7,53% | +0,08 |
| **total** | **172** | **172** | **5,42%** | **5,30%** | **+0,12** |

- As 8 nações do §15.1 (e) ficam em `u_ilo = alvo` (erro +0,04 a +0,54 p.p.).
- Nenhuma nação fora de ±2 p.p.; o ILO global vai de 6,26% para 5,42% (alvo
  ponderado 5,30%).
- **Round-trip 31 = 30+1:** OFF save `7f53cd2e`/status `634fabfe` (pin v47;
  `21574544` era v46); ON save `18bf2487`/status `4d12f59f` (0 diffs nos dois).
  O ON re-baselina por construção (C1–C4 mudam o mundo `day0_realistic`); o
  OFF não muda.
- O gate ON 90 d fica para o gate seguinte (não foi rodado nesta tarefa).

---

## 17. DIA 0 REALISTA DA INDÚSTRIA DE BENS — desenho (06/12/2026; **G2/G3/G4/G5/G6 implementados**)

> **Escopo do desenho original:** nenhum código, dado, save, flag ou gate
> alterado. **Status:** o **G2 (seed por valor + icônicas + cauda + cadeia)**,
> o **G4/G5 (demanda financiada + split COICOP)** e o **G3/G6 (estoque de
> abertura por BOM, W = 10 d do gate §17.6)** foram implementados em
> 06/12/2026 atrás de `rework.day0_goods` (OFF por default); medição e
> pendências nos blocos "Status de implementação" ao fim desta seção. Fonte
> dos números: o próprio
> repositório (`data/definitions/economy/*.json`,
> `data/definitions/scenario/cities.json`) e as medições já publicadas do
> §13.11 (`reancora_probe.json`/`reancora_viabilidade.json`, dia 10). Tudo o
> que depende de fonte externa ainda não baixada está marcado **`[VERIFICAR]`**.
> A doutrina é a do `R6_plano.md` §"jogo > planilha": o dia 0 é ancorado no
> dado, e depois dele quem manda são os mecanismos do jogo (preço, caixa,
> matching, demanda, investimento); o dado não vira regra diária.

### 17.0 A decisão e o problema em cinco números

O dono autorizou duas coisas acopladas: **dia 0 realista da indústria de bens**
e **re-âncora da cesta (§13.10)**. Elas são a mesma tarefa vista de dois lados:
a re-âncora define o **alvo de valor** da cesta; a indústria de bens é quem
**entrega** esse valor. Sem a segunda, a primeira publica uma carência; sem a
primeira, a indústria semeia uma massa que ninguém compra.

O §13.11 mediu o abismo (dia 10, 179 nações, `day0_realistic` ON + âncora de
comida ON):

| Medida | Valor | Leitura |
|---|---:|---|
| Alvo de bens re-ancorado (`B − aluguel`) | **24,86 M XGS/dia** | o que a cesta pede |
| Capacidade instalada das 16 categorias | **8,28 M** | **0,33×** do alvo |
| Produção realizada (utilização × capacidade) | **0,31 M** | **0,011×** do alvo |
| Categorias com produtor semeado | **5/16** | `clothes`, `shoes`, `phone`, `computer`, `gasoline` |
| Categorias com desejo corrente e oferta ≈ 0 | **5** | `medicine`, `jewelry`, `alcohol`, `car`, `furniture` (6,46 M de desejo) |

A produção **não é 1,1% só por falta de fábrica**: a capacidade instalada já
cobre 33% do alvo, mas está **ociosa**. Duas causas distintas, que o desenho
separa:

1. **Cobertura** — 11/16 categorias não têm produtor em nenhuma cidade; sem
   produtor não há de onde importar (o "fantasma" não vende bens com
   `world_trade` ON: `production.cpp:508`).
2. **Operação** — a planta semeada não roda porque falta **insumo** (a cadeia
   a montante não existe), **trabalhador** (a semente usa `jobs` da receita,
   não do dado) ou porque nasceu **`strategic`** com prejuízo coberto.

E há uma terceira, que este desenho trata como causa-raiz da escala: **a âncora
de massa do `needs.json` não é a âncora de valor da cesta**. Exemplo aritmético
com o dado do repo: `communication` pede 0,000225 t/mês por pessoa; com a
população simulada de **1,37 B** (`cities.json`, 849 cidades) isso dá
**10.134 t/dia** de `phone`; ao preço do jogo (`46.896,01 XGS/t`) são
**475 M XGS/dia** — **19×** o `B` mundial inteiro (24,86 M). O orçamento capa
o desejo e o resultado publicado é "desejo ≈ 0" para as categorias caras. Não
é um bug de consumo: é o sintoma de que **massa não é valor**.

### 17.1 DADO — quem produz o quê e quanto, por país × categoria

#### 17.1.1 Fontes candidatas, licença e papel

| Fonte | Conteúdo | Janela | Licença | Papel proposto |
|---|---|---|---|---|
| **World Bank WDI** `NV.IND.MANF.CD` | valor adicionado manufatureiro (US$ correntes) por país | até 2024 | aberta (CC BY 4.0) | **nível** do país (tamanho da manufatura) |
| **OECD STAN** (e TiVA) | valor adicionado/produção por ISIC Rev.4 | até 2022/2023 | aberta (termos OECD) | **mix** ISIC do país (OECD + parceiros) |
| **WIOD 2016 release** | output e comércio por ISIC Rev.4, 43 países + RoW, 2000–2014 | 2014 | aberta p/ pesquisa | **prior global** do mix e razão output/exportação |
| **UN Comtrade** | exportações/importações HS6 (país × país) | 2023–2025 | aberta (API; **chave obrigatória p/ volume — `[VERIFICAR]`**) | split intra-classe, mix quando STAN falta, validação; `stale` se ≥ 2 anos |
| **UNIDO INDSTAT4** | valor da produção e emprego por ISIC 4 dígitos | ~2019–2024 | **NÃO aberta** (assinatura) `[VERIFICAR]` | **canônica**, se o dono licenciar; senão só verificação (não redistribuir) |
| **ILOSTAT ISIC 2 dígitos** | emprego por classe ISIC | 2015–2025 | aberta (CC BY 4.0) `[VERIFICAR indicador]` | distribuição/validação do emprego por classe |
| **ICP 2021** (já no repo) | despesa por rubrica COICOP | 2021 | aberta | split da **demanda** (não da produção) |

**Regra de escolha.** 2024–2026 é preferido; observação < 2015 é `stale`;
ausência é `proxy` = **mediana do grupo de renda** (`labor_market_2026.json`,
mesma classificação do §11.1.3; nunca uma segunda tabela), e `no_data` quando
nem o grupo existe. **A UNIDO INDSTAT é a fonte canônica do pedido, mas a
licença não é aberta**: se o dono não a licenciar, o caminho aberto
(WDI + STAN + WIOD + Comtrade) entrega o mesmo contrato, com o custo declarado
de uma mistura de vintage (nível 2023/24, mix 2014/2022).

#### 17.1.2 O que o dado entrega — e o que ele não entrega

| O pedido | O que existe | O que o desenho faz |
|---|---|---|
| valor da produção por país × categoria | MVA por país + mix ISIC (ou INDSTAT) | `share_valor(c,n)` = MVA·mix·split / Σ |
| tonelagem por categoria | **não existe** | converte `valor / preço` do jogo (§17.2.1), não inventa tonelada |
| "quem produz" no nível da firma | **não existe** | icônicas = **plantas dos países produtores top**; não são empresas reais |
| `luxury_furniture` e `premium_spirits` separados | **não existe** (subset de HS 9403/2208) | split por **valor unitário** (p90 da linha), `status=proxy` |
| emprego por classe | ILOSTAT/INDSTAT | teto do seed (§17.2.4) |

**Assunção declarada (A-17-1).** Dentro de uma categoria o bem do jogo é
homogêneo (um `product`, um `base_price`): **share de valor = share de
quantidade**. O erro que isso introduz é o diferencial de preço entre países,
que o jogo não modela hoje; fica publicado, não escondido.

**Assunção declarada (A-17-2).** "Icônica" é a planta de um país produtor
top — **não** é uma empresa real, nem usa nome/marca real. O dado público
usado não tem firma; inventar firma seria violar a doutrina.

#### 17.1.3 Mapeamento ISIC Rev.4 → 16 categorias

| Categoria do jogo | ISIC Rev.4 | Split intra-classe (fonte) |
|---|---|---|
| `clothes` | C14 (vestuário) | direto |
| `shoes` | C15 (couro/calçado) | direto |
| `phone` | C26 (eletrônicos) | Comtrade HS 8517.1x / C26 exportado |
| `computer` | C26 | Comtrade HS 8471 / C26 |
| `gasoline` | C19 (coque/refino) | Comtrade HS 2710.12 / C19 |
| `medicine` | C21 (farmacêutico) | Comtrade HS 3004 / C21 |
| `antibiotics` | C21 | Comtrade HS 2941 / C21 |
| `vaccines` | C21 | Comtrade HS 3002.4x / C21 |
| `furniture` | C31 (móveis) | 9403 abaixo do p90 de valor unitário |
| `luxury_furniture` | C31 | 9403 **acima** do p90 (proxy) |
| `appliances` | C27 (elétricos domésticos) | Comtrade 8418/8422/8450/8508-8510/8516 |
| `alcohol` | C11 (bebidas) | 2203–2206 + 2208 abaixo do p90 |
| `premium_spirits` | C11 | 2208 acima do p90 (proxy) |
| `jewelry` | C32.1 (joalheria) | direto |
| `car` | C29 (veículos) | HS 8703 / C29 |
| `drone` | C30.30 (aeronaves) | HS 8806 / C30 (proxy declarado) |

As classes **não mapeadas** (C10, C12, C13, C16–C18, C20, C22–C25, C28, C33)
formam a "outra manufatura": elas entram no **teto de emprego** e na
**subtração** do valor, mas **não** viram planta desta leva (viram agregado da
cauda só na forma de "outra manufatura", §17.2.3, ou ficam fora — decisão
D-IND-05).

#### 17.1.4 Mapeamento HS6 → 16 categorias (Comtrade)

`clothes` 61+62 · `shoes` 64 · `phone` 8517.12/13/14/18 · `computer` 8471.30/
41/49/50 · `gasoline` 2710.12 · `medicine` 3004 · `furniture` 9401–9403 (menos
9405/9406) · `appliances` 8418, 8422, 8450, 8508–8510, 8516 · `alcohol`
2203–2206, 2208 · `jewelry` 7113, 7114, 7116 · `car` 8703 · `antibiotics`
2941 · `vaccines` 3002.41–3002.49 · `drone` 8806. `luxury_furniture` e
`premium_spirits` **não têm linha HS**: saem do **valor unitário** da linha-mãe
(≥ p90), publicados como `proxy`.

#### 17.1.5 Builder, contrato e status

- Script: `tools/data_pipeline/build_goods_production.py`, no padrão do
  `build_sector_employment.py` (`common.py`, `--check`, `--cache`,
  `_sources.json`, **SHA-256 pinado** por vintage; um vintage novo é decisão
  explícita, não update silencioso).
- Saída: `data/definitions/economy/goods_production_2026.json` (**arquivo
  novo**). O `bootstrap_industry.json` v2 continua válido no caminho OFF.
- Cache: `G:/opengs_tmp/r6/goods` (respeita `OPENGS_TMP`).
- Schema mínimo:
  `{version, dataset, retrieved, sources[], selection, income_group_by_nation,
  coverage{ok,stale,proxy,no_data}, goods{<categoria>:{isic, hs[], year,
  status, world_value_usd, within_class, nations{<ISO3>:{value_usd, share,
  status, method, group_n}}}}}`.
- `status`: `ok` (ano ≥ 2023), `stale` (2015–2022), `proxy` (mediana do
  grupo), `no_data` (fora do seed, declarado — nunca interpolar).
- **Split intra-classe** por Comtrade (exportações por HS da classe); quando
  não há Comtrade, o split da classe cai para a mediana do grupo e o registro
  vira `proxy` (não `ok`).
- **Validador** (`validate_data_pipeline.py`, entrada nova): shares somam
  1 ± 1e-6 por categoria; nenhum negativo; `stale` com `year`; `proxy` com
  `group_n`; SHA 64 hex; cobertura declarada; `luxury_*`/`premium_*` com
  `method=unit_value_p90`; nenhum país fora de `nations.json`.
- **Falha explícita:** arquivo ausente no caminho ON → o seed recusa com
  `status=no_data` e motivo no log/status; **não** volta em silêncio para o
  `bootstrap_industry.json` antigo.
- `anchor_check`: comparar a soma das 16 com a MVA mundial do WDI e com o
  `world_value_usd` do arquivo; **só relatar**, nunca sobrescrever.

#### 17.1.6 Cobertura esperada e itens a verificar

Cobertura: o WDI publica MVA para ~200 economias (≈ 175/179 do jogo); o mix
ISIC cobre OECD+parceiros (~60) e o WIOD cobre 43; o resto vira `proxy` de
grupo. Comtrade cobre ~150 reportantes. **`[VERIFICAR]`:** (i) termos/chave da
API do Comtrade em 2026; (ii) nome exato do indicador ILOSTAT de emprego ISIC
2 dígitos; (iii) licença UNIDO (se o dono licenciar, ela substitui
nível+mix); (iv) vintage do STAN (2022/2023) e do WIOD (2014). Nenhum número
do arquivo é preenchido à mão: onde a fonte não responde, o registro sai
`proxy`/`no_data`.

### 17.2 SEED — como as firmas nascem no dia 0

#### 17.2.1 O alvo é valor, não massa (a correção que destrava o resto)

Com o §13.10, o alvo da cesta é **`B_n = (1 − t_n − σ_n)/t_n · F_n`**, um
**valor**. O seed não usa o `potential_demand_world` (massa do `needs.json`)
para as 16 categorias; ele usa:

```
alvo_valor_n,c = B_n × share_ICP(c)          # split COICOP (§17.4.1)
alvo_t_n,c     = alvo_valor_n,c / preço_c    # preço corrente da categoria
seed_t_n,c     = alvo_t_n,c × seed_fraction(c)
```

`seed_fraction(c)` segue o princípio do G3 já implementado ("bem de necessidade
básica maduro nasce ~abastecido"): `basic` e `life` = **0,90** (o mundo real
nasce construído); `luxury` = **0,10** (escasso por desenho, a fila de
investimento cresce). O que não é semeado vira **carência publicada** — não é
arredondado nem escondido.

Isso mata três anomalias de uma vez: o `phone` de 475 M XGS/dia, as 6
categorias com desejo ≈ 0 (caras demais para a massa) e a capacidade de 33% do
alvo (que comparava valor com massa).

#### 17.2.2 Icônicas — critério derivado do dado

Para cada categoria `c`:

1. Ordenar países por `share_valor(c)` desc.
2. **`X_c` = 1 − ε_c**, onde `ε_c` é a soma dos shares dos países cujo alvo
   nacional **não paga uma planta mínima** (alvo_t < `capacity_min` naquele
   país). Ou seja, **`X` é a cobertura que as icônicas
   precisam ter porque a cauda não consegue representar planta antieconômica**
   — não é um número escolhido no olho.
3. Plantas por país = `ceil(seed_t_n,c / teto_da_planta)`, com
   `teto_da_planta = max_plant_capacity_per_100k × pop_cidade/100k` (mecanismo
   G3 correção 2, já no núcleo) — limitado pela **zona IND** (§17.2.3) e por
   `capacity_max` quando a categoria não declara teto proporcional.
4. Praça: a mesma regra do G2/G3 (1ª cidade ≥ 5 M; sem ela, a maior ≥ 1 M;
   ordem por `city_score` — insumo local, escolaridade, orçamento). Plantas
   do mesmo país podem se distribuir entre cidades ≥ 5 M até a zona IND
   encher.
5. **Teto de memória (declarado):** se o número de icônicas passar de
   **3.000**, sobe-se o corte para o próximo país do ranking e publica-se o
   que ficou de fora (`icons_capped_share`). O builder publica
   `plant_count_estimate` por categoria; o gate G1 confere contra o teto.

Contagem esperada (ordem de grandeza, a confirmar no G1): 16 categorias ×
~15–40 países × 1–4 plantas ≈ **300 a 1.500 icônicas** — "centenas a poucos
milhares", como o dono pediu. A propriedade é do grupo privado nacional (C3)
quando existe; senão `private`; `strategic=true` **só** enquanto a categoria
não tiver demanda realizada (com data para morrer, D-IND-09).

#### 17.2.3 Cauda agregada cidade×categoria (a restrição de solo que o dono exige)

O resto da produção nacional **não vira objeto por firma**: vira um
`GoodsAggregate` por **cidade×produto**, espelhando o `ServiceAggregate` do
§12.3 (mesma prova de linearidade, com `Building` no lugar de
`ServiceBusiness`):

```cpp
struct GoodsAggregate {
    std::string city;
    int product = -1;
    int count = 0;              // firmas representadas (publicado)
    double capacity = 0.0;      // Σ t/dia
    double jobs = 0.0;          // Σ postos
    double workers = 0.0;       // Σ ocupados
    double capital = 0.0;
    double capital_left = 0.0;
    double utilization = 0.0;   // fração comum (por construção)
    double revenue = 0.0;
    double wages = 0.0;
    double input_cost = 0.0;
    double opex = 0.0;
    double profit = 0.0;
    int opened_day = 0;
    unsigned long long name_seed = 0;
};
```

Regras de solo (a restrição explícita do dono):

- **A cauda ocupa a zona IND.** `urban_land::zone_usage(ZONE_IND)` passa a somar
  `aggregate.jobs` (hoje soma `building.jobs` + obras,
  `urban_land.cpp:287-311`). Sem isso o agregado é solo grátis e a expansão
  urbana é aprovada sem área — exatamente o bug que o §12.13 corrigiu no COM.
- **Se a zona IND não comporta**, o excedente **não é inventado**: vira
  `seed_shortfall_land` da cidade, chama `signal_zone_demand(ZONE_IND)` e a
  prefeitura expande a zona pelo canal existente (`city_gov.cpp`
  `URBAN_PROJECT_EXPAND`). A produção daquele país fica abaixo do alvo até a
  obra concluir — declarado, com prazo.
- **Nada de planta em zona RES/COM**; `is_urban_factory` continua a régua.
- O agregado entra no laço de produção como bloco (capacity/jobs somados),
  credita o mercado da cidade, paga folha/insumo e distribui lucro como hoje
  (`city.goods_profit`); mesma tolerância de `≤ 1e-9` relativo nas somas do
  §12.3.

#### 17.2.4 Consistência com o emprego já semeado — o teto em cadeia

O §11 semeia `E0 = L(1−u_ILO)` e o parte em `S/I/A`; `city.day0_industry_jobs_ilo
= i × E0` já existe (`day0_realistic.cpp:305`) mas **não limita nada**. A regra
nova é uma cadeia de tetos, cada elo vindo do dado:

```
cap_IND  = i × E0                                   # ILO 1 dígito (já existe)
cap_MFG  = cap_IND × share_manufatura_do_IND        # ILOSTAT 2 dígitos
cap_16   = cap_MFG × share_das_16_no_emprego_mfg    # dado de emprego por ISIC
jobs_seed(c,n) = min( capacity × jobs_per_ton(receita),
                      cap_16(c,n) alocado por peso de cidade )
```

- **Se a receita pede mais gente que o dado**: corta-se **capacidade** (não
  emprego), publica-se `labor_productivity_gap` por categoria e a produção fica
  abaixo do alvo. O dado de emprego nunca é violado para "fechar" o valor.
- **Se a receita pede menos**: o excedente do `cap_16` **não** é semeado como
  planta (não há output para ele); ele fica no bloco de trabalho (`employed`)
  e é pago pela cascata existente (`labor.cpp:1002-1069`). O gate cobra que a
  folha de planta + folha de serviço + folha residual **não pague o mesmo posto
  duas vezes** e que a soma fique ≤ `P` do §11.2.
- O `jobs_per_ton` das receitas (3–8) é **parâmetro de balanceamento**, não
  dado (`params_source: declared:balancing`); o desenho o trata como tal e
  publica a razão `dado/receita`. A correção dele é calibração, com dono e data
  para morrer — não entra nesta leva.

#### 17.2.5 A cadeia de insumos e a prova de que a planta roda

Capacidade semeada sem insumo é o caso medido (produção 1,1% com capacidade
33%). O seed, portanto, semeia **um nível de cadeia** para as 16 categorias,
reusando o `capacity_from` já implementado no G3 L2 (hoje estacionado):

```
need_insumo(c, i) = Σ_plantas(c) capacity × qty_i / yield_i
seed_insumo(i)    = need_insumo(c,i) × seed_fraction(c)   # mesma fração do pai
```

Os insumos **diretos** das 16, lidos das receitas do repo, são: `fabric`/
`synthetic_fabric` (C13), `plastic`/`plastic_parts`/`chemicals` (C20),
`steel_sheet` (C24), `planks` (C16), `containers` (C17/C22),
`circuit_board`/`microchips`/`electronic_components`/`sensors`/`batteries`
(C26), `micromotor` (C27), `chassis`/`engine`/`tires` (C29/C22),
`gold_bar`/`diamond`, `oil`/`ethanol`, e os primários `wheat`/`rice`/`maize`/
`potato`. Desses, **já existem** no `bootstrap_industry.json` v2: `fabric`,
`plastic`, `plastic_parts`, `chemicals`, `chips`, `microchips`,
`circuit_board`, `electronic_components`, `sensors`, `batteries`, `gold_bar`.
Faltam ~10 intermediários (`synthetic_fabric`, `planks`, `steel_sheet`,
`containers`, `micromotor`, `chassis`, `engine`, `tires`) — o seed calcula a
**fechadura transitiva** dos insumos que faltam e semeia cada um com
`capacity_from` do seu consumidor, **em ordem de dependência** (regra G3:
o bem-fonte é declarado antes). As participações por país vêm do mesmo arquivo
(classe ISIC do insumo), normalizadas **sem** o residual "outros" (o insumo do
lote precisa ser coberto — regra G3 já implementada).

**Gate de operação (o que faltou no G2):** no dia 1, `produzido(c) > 0` em
pelo menos X% das categorias semeadas, com `utilization > 0` e sem
`no_input`. Se uma categoria semear e não produzir, o seed é decorativo e o
gate reprova.

#### 17.2.6 Propriedade, financiamento e o "strategic"

- **Funding `none`** (ativo herdado do dia 0) para todas as icônicas e para a
  cauda: nada é debitado do orçamento municipal, nada vira receita de obra
  (regra G3 correção 2). O custo fica como valor de livro.
- **Proprietário**: grupo privado nacional (C3) quando existir; senão
  `private`. O lucro vai ao grupo/cidade como hoje; nenhuma moeda nova.
- **`strategic`**: só nas categorias que ainda não têm demanda realizada
  (hoje, as 6 com desejo ≈ 0). Com a re-âncora ligada, o `strategic` cai
  para as que continuarem sem demanda no gate de 90 d, com **data para morrer**
  (D-IND-09). `strategic` é muleta declarada, não estado permanente.

### 17.3 COMÉRCIO — da produção à oferta local + importação/exportação

#### 17.3.1 O que já existe (mapa de código, verificado)

| Peça | Onde | Estado |
|---|---|---|
| Comércio nacional e mundial de bens **não alimentares** | `trade.cpp:1256` `trade_goods`, `2018` `trade_world`, `2383` `settle_shipment`, `3308` `phase_trade` | funciona, **só para demanda de INSUMO** |
| Comprador e pagamento do comércio de bens | `trade.cpp:1611-1669` (`trade_firm_room` + `government_budget`) | firma + governo pagam; **famílias não compram** |
| Comércio de comida (com famílias) | `trade.cpp:955-1105` (firma → governo → poupança; `charge_households`) | **precedente** do canal que falta |
| Frete, portos, frota | `freight.cpp` (leg/frete por modo), `logistics.cpp` (`port_charge`, `fleet_capacity_scale`), `phase_arrival` | completo, sem dado novo |
| Preço CIF e tarifa | `trade.cpp:1691-1695` (`import_price` = origem + tarifa), tarifa 0 default | completo |
| BOP (CA/KA/dR/dF, identidade) | `bop.cpp:65` `close_day`, `174` `measure_trade`, `208` `note_ca` | completo |
| Exportação ao "fantasma" | `production.cpp:508` (com `world_trade` ON o fantasma **não compra bens**) | fechado por desenho |
| Compra de bens finais pelas famílias | `consumption.cpp:269` `min(quantity, market.stock)` | **só do estoque local** |
| Zona IND e obras | `urban_land.cpp:287-311`, `city_gov.cpp` `URBAN_PROJECT_EXPAND` | completo |
| Fila de investimento industrial (R6b) | `industry_investment.cpp`, `investment_industry.h` | completo, atrás de flag |

**Conclusão do mapa:** o comércio de bens existe e é sólido; o que **não
existe** é o comprador **família** para bens finais. Hoje, país sem produtor
não importa: a família compra `min(desejo, estoque)` e o resto vira carência
muda. O "fantasma" poderia importar, mas foi desligado de propósito (R3c).

#### 17.3.2 O que nasce: o canal de bens finais para as famílias

Mínimo necessário, copiando o desenho do `trade_food` (que já paga com
poupança e chega ao mercado):

1. **Comprador novo no laço de bens**: `gap_retail(city, c) =
   max(0, alvo_estoque − (estoque + em trânsito))`, com
   `alvo_estoque = desejo_diário × inventory_cover_days`. Entra no mesmo
   `trade_goods`, sem criar mercado agregado artificial.
2. **Pagamento**: ordem **firma → governo → poupança das famílias**
   (`household_payable`, `trade.cpp:985-988`); o vendedor recebe
   `firm_receive(goods_value)`; o frete vai ao dono da frota; a tarifa (0
   default) ao governo do comprador. **É o mesmo dinheiro**, não transferência
   nova — idêntico ao precedente da comida.
3. **Chegada**: o bem entra em `city.markets[product]` pelo `phase_arrival`
   existente (com atraso de trânsito **declarado**: a compra do dia 1 chega no
   dia 1+viagem; por isso o alvo é buffer, não spot).
4. **Só importa se houver produtor real em outra cidade.** Não há "fornecedor
   do além": o mundo do jogo é fechado (849 cidades). Categoria sem produtor
   nenhum continua com **carência publicada** — e é exatamente o que o seed do
   §17.2 resolve.
5. **Preço**: FOB (âncora de origem do vendedor) + frete (modelo de
   transporte, não dado) + tarifa. **Nenhum "margem de importação" inventada**;
   o varejo não tem margem própria nesta leva (o lucro é o do pool privado que
   pagou e revendeu).

#### 17.3.3 Sem criar dinheiro — as identidades que o gate cobra

```
comprador:  Σ débitos (firma + governo + famílias) = CIF × toneladas
vendedor:   recebe FOB; frota recebe frete; governo do comprador recebe tarifa
BOP:        CA_vendedor += FOB;  CA_comprador −= FOB;  Σ CA = 0 no par
mundo:      money_total(antes) == money_total(depois); foreign_cash = −Σ CA
```

Testes: a invariante `phase_invariants`/`money_total` que já existe; a
identidade BOP por nação do `bop::close_day`; e a prova de que a importação
**não** aparece quando há oferta local suficiente (senão o comércio vira
dinheiro por arbitragem).

### 17.4 DEMANDA — re-âncora §13.10 e o circuito fechado

#### 17.4.1 Split do `B_n` por categoria (dado de consumo)

O §13.10 dá `B_n` (valor total de bens fora comida/serviço). O split por
categoria usa o **mesmo ICP 2021 já no repo** (que deu `t` e `σ`), por rubrica
COICOP, num pipeline irmão: `build_goods_consumption.py` →
`goods_consumption_shares.json` (nação × categoria, cobertura ~161/179,
`stale` por 2021, declarado). O mapeamento COICOP → 10 categorias de
necessidade é direto para vestuário/calçado (03), mobiliário (05), saúde (06),
comunicação (08), transporte (09); **status/luxo** (12) e o split
`medicine/antibiotics/vaccines`, `furniture/luxury_furniture`,
`alcohol/premium_spirits` são **declarados** (proxy), porque o COICOP não
desce ao produto.

Ordem do orçamento (herdada de D-ESC-33): `B` e `H` são resolvidos **juntos**
sob o orçamento (water-filling de dois shares), publicando
`realizado/alvo` por categoria. Comprar bens antes e capar serviço quebra `σ`
— a re-âncora trocaria um share quebrado por outro.

#### 17.4.2 Onde a demanda encontra oferta — e onde não encontra

| Situação | O que acontece | O que é publicado | Sinal |
|---|---|---|---|
| oferta local ≥ desejo | compra local, preço de mercado | `served/demand` | — |
| oferta local < desejo e **há produtor** em outra cidade | importa (§17.3.2) | `import_value`, `import_price` (CIF) | preço sobe onde falta |
| **não há produtor nenhum** | carência | `market.shortage`, `desired`, `unmet_share` | **fila R6b** + `ai_emit_build` |
| há produtor, mas a planta está ociosa | carência de **insumo/trabalho** | `utilization`, `no_input`, `workers/jobs` | fila de **insumo** (cadeia), não de fábrica |
| renda não cobre `B` (NGA 116,6%) | realiza abaixo do alvo | `C/disposable`, `realizado/alvo` | é problema de **renda** (H1/H3/H4), não de oferta |

O circuito, fechado:

```
§13.10 B_n (valor)
   └─ ICP COICOP → alvo_valor_n,c → alvo_t_n,c = valor/preço        [G5]
        ├─ seed (dia 0): icônicas + cauda + cadeia                   [G2/G3]
        ├─ produção: capacity × utilização × energia × insumo        [existe]
        ├─ comércio: local → nacional → internacional (§17.3)        [G4]
        ├─ compra das famílias (B×H juntos)                          [existe + G5]
        └─ carência publicada → fila R6b / IA                        [existe]
                 └─ nova capacidade (retenção+poupança+crédito, sem moeda)
```

Nada aqui imprime dinheiro: a demanda paga, o vendedor recebe, o BOP registra,
o investimento usa retenção/poupança/crédito (R6b), e a obra paga material e
mão de obra existentes.

### 17.5 MEMÓRIA — a conta e a prova contra o orçamento de 4–6 GB

Base: 849 cidades (×16 = **13.584** agregados no máximo), pós-dieta M2
(§12.8: mundo 0,65–1,0 GB; RT ≤ 3,5 GB; save 77 MB; `buildings` 3.773 =
5,1 MB serializados ≈ 1,35 KB cada; `ServiceAggregate` ≈ 353 B serializado).

| Bloco novo | Quantidade | Serializado | Em memória |
|---|---:|---:|---:|
| `GoodsAggregate` (cidade×produto) | ≤ 13.584 (não vazios: menos) | 13.584 × 350 B ≈ **4,8 MB** | **2,4 MB** + índice |
| Icônicas (`Building`) | 300–1.500 (teto 3.000) | 1.500 × 1,35 KB ≈ **2,0 MB** | **5–8 MB** |
| Save/status aditivo (`day0_goods_seed`, cobertura) | 1 bloco | < 0,2 MB | < 0,1 MB |
| **Δ total** | | **+7 MB (77 → ~84 MB)** | **+10 MB** |

Prova: o pior caso (3.000 icônicas + 13.584 agregados) fica em **~+13 MB de
save e ~+20 MB de mundo** — **duas ordens de grandeza abaixo** dos 4–6 GB
(save em `Dictionary` pós-dieta ~0,44 GB; RT ~2,5–3,5 GB). O custo que **não**
é memória é **tick**: +1.500 prédios é +40% dos 3.773 atuais no laço de
produção; o gate do G3 mede o dia e, se passar de **+5%**, mais produção migra
para o agregado (é para isso que ele existe). O agregado **não** guarda
`capacity_per_firm`/`jobs_per_firm`: são derivados.

### 17.6 FASEAMENTO — fases curtas, gate por fase

| Fase | Entrega | Gate (prova) | Toca |
|---|---|---|---|
| **G1 DADO** | `build_goods_production.py` + `goods_production_2026.json` + validador + `_sources.json` | shares fecham; `stale`/`proxy` corretos; SHA; cobertura; **nenhuma mudança de jogo**; pin OFF | dados/tools |
| **G2a CATÁLOGO** | as 11 categorias que faltam + fechadura transitiva dos insumos no `bootstrap_industry.json` (mecanismo existente, `capacity_from`) | **16/16 com produtor**; produção realizada dia 1 > 0; 10 d; OFF byte-igual | dados |
| **G2b ÂNCORA+EMPREGO** | alvo valor→tonelada; `jobs_seed` com o teto ILO; `labor_productivity_gap`; `seed_shortfall_land` | `jobs ≤ cap_16`; t16; dia 1 == desenho; 10 d | núcleo + dados |
| **G3 CAUDA** | `GoodsAggregate` + zona IND + save **v48** + status + índice | somas = firmas antigas (≤1e-9); zona IND fechada; RT 31=30+1; memória ≤3,5 GB; tick +≤5% | núcleo |
| **G4 COMÉRCIO** | comprador família no `trade_goods`; pagamento firma→governo→poupança; chegada | `money_total` invariante; BOP por nação; importa só com produtor real; 10/90 d | núcleo |
| **G5 DEMANDA** | split COICOP do `B_n` + water-filling `B×H` **junto** com o §13.10 | shares `food/HFCE`, `service/HFCE`, `realizado/alvo`; sem compra dupla; 10/90 d | núcleo + dados |
| **G6 LONGO PRAZO** | fila R6b alimentada pela carência; IA para categoria sem produtor | 365 d: cobertura sobe, sem colapso, `stalled=0`, drift no gate; proposta de flip ao dono | núcleo |

Regras de todas as fases: flag própria (`rework.day0_goods`), default
**false**, ON só com `day0_realistic`; OFF byte-idêntico (o arquivo novo não é
lido); save aditivo; round-trip `N = K + (N−K)`; QA independente antes de
qualquer flip. **G5 não anda sem o §13.10**: são a mesma decisão.

### 17.7 O que re-baselina, bordas e riscos

**Re-baselina (mundo ON):** contagem de plantas e de empresas; capacidade,
produção, preço e importação das 16 categorias; `goods_profit`; folha industrial
e `wage_income`; `B` realizado e `C`; BOP de bens; `status` (campos novos);
save v48. O caminho OFF e os pins atuais **não** mudam.

**Bordas:** (i) país sem cidade ≥ 1 M → `no_city`, sem planta (declarado);
(ii) cidade sem zona IND → `seed_shortfall_land` + obra (nunca solo grátis);
(iii) `cap_16` = 0 (dado sem emprego da classe) → `no_data`, sem planta;
(iv) categoria sem dado de produção → `proxy` de grupo; sem grupo → `no_data`;
(v) `luxury_*`/`premium_*` sem linha HS → `proxy` de valor unitário;
(vi) preço de categoria zero/NaN → seed recusa a categoria (guarda);
(vii) importação com poupança abaixo da reserva de comida → não importa
(regra prudencial existente); (viii) planta semeada que não produz no dia 1 →
gate reprova, não "conserta" com subsídio.

**Riscos:** (1) o `jobs_per_ton` da receita é o parâmetro que decide a
viabilidade — se o teto ILO cortar muita capacidade, a produção fica abaixo do
alvo e a carência é de **produtividade**, publicada; (2) o canal de importação
das famílias pode virar arbitragem se o preço interno divergir muito do CIF —
o teste "não importa com oferta local" é obrigatório; (3) a cadeia de insumos
pode reprovar o gate de operação por insumo faltante — aí o problema é a
cadeia, não a semente; (4) a re-âncora + indústria juntas mexem em `C`, `H`,
folha e preços ao mesmo tempo: **uma fase por vez, com gate**, nunca as duas
no mesmo commit.

### 17.8 Decisões numeradas (com recomendação)

1. **D-IND-01 — fonte.** Nível pelo WDI MVA, mix por STAN/WIOD, split por
   Comtrade; UNIDO INDSTAT só se licenciada (senão verificação, sem
   redistribuir). **Recomendo**; é o único caminho com licença aberta.
2. **D-IND-02 — alvo.** O seed usa **valor** (`B_n × share ICP / preço`), não
   a massa do `needs.json`. **Recomendo**; sem isso o `phone` pede 475 M/dia.
3. **D-IND-03 — icônicas.** `X_c` derivado da planta mínima viável; teto de
   3.000 com corte publicado; planta por país = alvo/teto da cidade.
   **Recomendo.**
4. **D-IND-04 — cauda.** `GoodsAggregate` por cidade×produto, ocupando a zona
   IND e expandindo por obra; excedente declarado. **Recomendo**; é a
   restrição de solo que o dono exigiu.
5. **D-IND-05 — escopo do agregado.** A cauda cobre **só as 16 categorias**;
   a "outra manufatura" (C10, C12, C16–C18, C20, C22–C25, C28, C33) fica fora
   do seed desta leva, mas entra no teto de emprego. **Recomendo** (mínimo
   necessário primeiro).
6. **D-IND-06 — emprego.** Teto em cadeia (`I ≥ MFG ≥ 16`), corte por
   **capacidade** quando a receita pede mais gente, `labor_productivity_gap`
   publicado; sem posto pago duas vezes. **Recomendo.**
7. **D-IND-07 — cadeia.** Semear a **fechadura transitiva** dos insumos que
   faltam (~10 intermediários, ordem de dependência), cada um com
   `capacity_from` do consumidor e `seed_fraction` do pai; gate de produção
   realizada > 0 no dia 1. **Recomendo**; sem isso a planta nasce ociosa.
8. **D-IND-08 — comércio.** Comprador família no `trade_goods` com pagamento
   firma→governo→poupança e chegada no mercado; sem fantasma, sem margem
   inventada. **Recomendo.**
9. **D-IND-09 — propriedade.** Grupo privado quando existe; `strategic` só
   para categoria sem demanda, com data para morrer e prazo no gate de 90 d.
   **Recomendo.**
10. **D-IND-10 — save.** v48 com `goods_aggregates` + `day0_goods_seed`
    (arquivo, SHA, cobertura, ano por nação, `cap_16`, `jobs_seed`, gap);
    loader antigo por prédio; compactação one-time com relatório.
    **Recomendo.**
11. **D-IND-11 — faseamento.** G1→G2a→G2b→G3→G4→G5→G6, cada uma com gate;
    G5 só junto com o §13.10. **Recomendo.**
12. **D-IND-12 — gate e rollback.** Flip só depois do 365 d; se o gate de
    operação (produção > 0) ou o de memória/tick falharem, desliga a flag;
    nunca re-calibrar o dado para fechar o gate. **Recomendo.**

### 17.9 Resposta curta

- **Dado:** WDI (nível) + STAN/WIOD (mix ISIC) + Comtrade (split HS), com
  UNIDO INDSTAT como canônica **se licenciada** — mesmo contrato do §11.1
  (`ok`/`stale`/`proxy`/`no_data`, SHA pinado, proxy = mediana de grupo).
- **Seed:** alvo em **valor** (`B_n`), não massa; icônicas = plantas dos países
  produtores com `X_c` derivado da planta mínima; cauda agregada
  cidade×categoria **dentro da zona IND**, expandindo por obra; teto de
  emprego em cadeia (`I ≥ MFG ≥ 16`), corte por capacidade e gap publicado.
- **Cadeia:** a fechadura transitiva dos insumos com `capacity_from` (≈10
  intermediários; ~11 já existem no G2/G3); sem ela a planta nasce ociosa — é
  a causa medida dos 1,1%.
- **Comércio:** o de bens já existe (frete, porto, CIF, BOP), mas só compra
  **insumo**; nasce o comprador **família** para bens finais, pago
  firma→governo→poupança, com chegada no mercado — mesmo padrão da comida,
  **sem dinheiro novo** e sem "fantasma".
- **Demanda:** `B_n` do §13.10 → split COICOP → tonelada a preço corrente →
  produção/importação → compra com `B×H` juntos → carência publicada →
  fila R6b/IA. Circuito fechado, com `realizado/alvo` e `C/disposable`
  publicados.
- **Memória:** +7 MB de save e +10 MB de mundo no caso base (+13/+20 MB no
  pior) — cabe folgado nos 4–6 GB; o custo real é **tick** (+1.500 prédios), e
  o agregado é a válvula.
- **Fases:** G1 dado → G2a catálogo (11 categorias que faltam) → G2b valor+
  emprego → G3 cauda/save v48 → G4 comércio → G5 demanda (junto com o §13.10)
  → G6 365 d. Nenhuma flipa sem gate; OFF byte-idêntico em todas.

#### Status de implementação — G2 (06/12/2026)

**Escopo entregue.** `gdextension/src/sim/goods_seed.{h,cpp}` (planejador puro:
alvo de valor `B_n` × share do G1 → tonelada; `X_c = 1 − ε_c` com a planta
mínima de 300 t/dia; icônicas top-N + cauda agregada cidade×categoria com
`aggregate_count`; fechadura transitiva dos insumos com estoque de abertura dos
primários; teto de emprego ILO e solo IND publicando os cortes),
`goods_seed_apply.cpp` (`SimCore::seed_goods_day0`), o loader do
`goods_production_2026.json` (G1), os campos aditivos de save
(`Building::aggregate_count`, `City::day0_household_income`,
`City::day0_food_spend_value`, bloco `day0_goods_seed`) e
`rework.day0_goods` (default **OFF**; exige `day0_realistic` + mundo novo).
Arquivos: `CMakeLists.txt`, `economy_sim.{h,cpp}`, `edge/definitions_loader.cpp`,
`sim/{day0_realistic,save/city,save_state,sim_core,sim_types,world_state}`,
`core/economy/economy.gd`, `tools/day0_probe_test.gd` e
`tests/test_goods_seed.cpp` (7 casos). Nada em `data/definitions/economy/`,
`project.godot` ou `docs/economy_ai/decisions.json`.

**Commits:** código+testes `fba17059`; fix de round-trip + suporte do harness
`a6bc9bca` (o bloco de auditoria passou a gravar só estado persistido —
`workers`/`utilization`/`revenue` são derivados e quebravam o RT); docs em
commit separado.

**Provas.**
- `sim_unit_tests` **427/427 casos, 15.077/15.077 asserções**, exit 0 (420 +
  7 novos).
- **OFF 10 d:** `trajectory=d5365133…` byte-igual ao pin; pico 1,13 GB.
- **RT OFF 31 = 30+1:** save `7f53cd2e…` / status `634fabfe…`, `load diff:
  nenhum`, 0 diffs, 41,63 MB; pico 0,69 GB.
- **RT ON 2 d** (combo completo: `day0_realistic` + `food_price_anchor` +
  `basket_reanchor` + `day0_goods`): save `38cf0a0a…` / status `e157c7ff…`,
  `load diff: nenhum`, 0 diffs, 96,47 MB; pico 0,74 GB.
- **Sonda ON 10 d** (`goods_on10.json`, 179 nações, combo completo): pico
  **0,84 GB** (< 6 GB).

**Medição ON 10 d** (contra a mesma sonda sem G2, `reancora_on10_raw.json`, e
contra o §17.0):

| Medida | §17.0 (baseline) | Sonda sem G2 | Sonda com G2 |
|---|---:|---:|---:|
| Categorias com oferta > 0 | 5/16 | 4/16 | **16/16** (15/16 com oferta real; `clothes` = 1,5e-16) |
| Capacidade instalada / alvo | 0,33× | 22,6% | **38,8%** (13,55 M / 34,93 M) |
| Produção realizada / alvo | 0,011× | 0,91% | **0,55%** (0,19 M / 34,93 M) |
| `shortfall_offer` (XGS/dia) | — | 11,60 M | **11,25 M** (−3,0%) |
| Icônicas / firmas publicadas | 300–1.500 (estimativa) | — | **54 / 39.330** |

- **Seed publicado:** alvo 15.987.059 XGS/dia; semente 9.595.807 (60,0%);
  `icon_capacity` 41.116,6 t/dia; `aggregate_capacity` 107.191,6 t/dia;
  `icon_capped_share` 3,76%; `shortfall_land`/`shortfall_jobs` = 0.
- **Cobertura das icônicas (`icon_share`):** `antibiotics` 90,3%,
  `gasoline` 87,5%, `clothes` 70,6%, `shoes` 51,2%, `alcohol` 44,7%,
  `medicine` 44,0%, `furniture` 24,8%; `appliances`, `vaccines`, `phone`,
  `luxury_furniture`, `premium_spirits`, `jewelry`, `computer`, `drone` e
  `car` = 0 (todo o share cai em ε porque o alvo nacional não paga a planta
  mínima no preço corrente — a cauda os representa).
- **Produção/alvo por grupo de renda** (`goods_realized/goods_target`):
  HIC 0,67%, UMC 0,52%, LMC 0,47%, LIC 0,13%.
- **`shortfall` total:** 36,05 M → 34,75 M (−3,6%); `shortfall_budget`
  24,45 M → 23,50 M (−3,9%).

**Leitura honesta / pendências.**
1. **A produção caiu** (0,91% → 0,55% nesta sonda; §17.0 mede 1,1%). A
   capacidade subiu, mas a operação não acompanhou. A hipótese medida é
   **demanda/caixa**: a produção industrial segue `sold_prev` (sem venda, cai
   ao piso de bootstrap) e `clothes` já vendia **0** na sonda sem G2 — herda a
   falta de comprador do §13.11, não é criada pela semente. Atacar em
   **G4 (comprador família)** e no capital de giro da semente, não recalibrando
   o dado.
2. **`clothes` = 1,5e-16 t/dia** no dia 10: oferta numericamente > 0, mas
   efetivamente zero. O gate §17.2.5 (produzido > 0 / utilização > 0) passa
   em 15/16 com oferta real; `clothes` fica declarado como falha de demanda.
3. **54 icônicas** contra os 300–1.500 estimados no desenho: com
   `X_c = 1 − ε_c` derivado da planta mínima e os preços correntes, a maior
   parte dos alvos nacionais fica abaixo de 300 t/dia. É consequência da regra,
   não do corte de memória; revisar junto com G5 (demanda) antes de flipar.
4. **39.330 firmas representadas** na cauda: memória/tick ficam nos gates
   (pico 0,84 GB na sonda); re-medir em 90/365 d antes do flip.
5. **G3** (cauda ocupa a zona IND e expande por obra), **G4** (comprador
   família) e **G5** (demanda/split COICOP) seguem fora desta leva.

#### Status de implementação — G4/G5 (06/12/2026)

**Escopo entregue.** G5: `sim/goods_demand.h` (normalização de shares e
`target_with_demand` puros), `goods_consumption_shares.json` (ICP 2021 COICOP,
nação × produto; 177 nações; fontes em `_sources.json`), loader
`set_goods_consumption_shares` e `SimCore::consume_goods_value` (compra por
produto com alvo e orçamento em VALOR; desejo em `desired`, parcela financiada
em `effective`, carência em `latent`). G4: `WorldState::goods_demand_prev`
(demanda financiada de bens finais do dia anterior), regra nacional em
`production.cpp` (o alvo repõe estoque só quando a demanda supera `sold_prev`,
sem inventar demanda) e comprador **família** no `trade_goods`
(firma→governo→poupança; o bem chega pelo `phase_arrival`). Tudo atrás de
`rework.day0_goods` + `day0_realistic` + `basket_reanchor`. Pipeline
`tools/data_pipeline/build_goods_consumption.py` e testes
`tests/test_goods_g4_g5.cpp` (split soma 1; normalização rejeita lixo; alvo só
com sinal; conservação do dinheiro na compra; catálogo das 16). Commits
`f0b4cdf7` (G4+G5) e `45508b46` (o buffer entra no save; sem ele o RT ON 2 d
divergia em `save.bop.ca`/`balance.arrears_rural` — sintoma, como no 1 ulp do
H5).

**Provas.**
- `sim_unit_tests` **434/434 casos, 21.138/21.138 asserções**, exit 0.
- **OFF 10 d:** `trajectory=d5365133` byte-igual ao pin.
- **RT OFF 31 = 30+1:** save `7f53cd2e…` / status `634fabfe…`, 0 diffs.
- **RT ON 2 d combo completo** (`day0_realistic` + `food_price_anchor` +
  `basket_reanchor` + `day0_goods`): save `e9499ebf…` / status `7648da85…`,
  `load diff: nenhum`, 0 diffs, 96,99 MB.
- **Sonda ON 10 d** (`G:/opengs_tmp/r6/goods_g4_on10.json`, 179 nações, sob o
  lock e < 6 GB): **16/16** categorias com oferta > 0; capacidade/alvo
  **39,32%**, produção/alvo **0,56%**; `shortfall_offer` **11,20 M**,
  `shortfall_budget` **23,48 M**.
- **Shares intactos (USA):** `basket_food_share` **6,7652%** (alvo ICP 6,77%)
  e `basket_service_share` **60,6318%** — a re-âncora §13.10 não foi quebrada.
- **Conservação (RT ON, dia 2):** `money_total` = `balance.money_total`,
  `balance.ok=true`, `cash_residual` −1,9e−6, `financial_sum` 6,7e−6,
  `invariant_violations=[]`, `bank_money_delta_total=0`. **BoP fechado** no
  save: `closed_day=2`, `unclosed=false`, `violations=0`,
  `nation_violations=0`, `identity_residual` 2,4e−8, `max_abs_residual` 3,5e−8
  e `Σ dF = −Σ CA` (mirror). Os testes de conservação do `consume_goods_value`
  (money_total constante) também estão na suíte.

**ACHADO DECLARADO — o gargalo real é a CADEIA DE INSUMOS.** A categoria
`clothes` vende **251,6 t/dia** do estoque semeado, mas a produção realizada
fica em **26,5 t/dia** (0,56% do alvo) porque o primeiro insumo da receita
(`clothes_a`: `fabric`, qtd 1) está com **estoque 0** nas cidades amostradas e
o `scale` do lote fica **≈ 0** (`stock_in0=0,00`, `scale=0,00000` no
diagnóstico de 10 d, medido antes da remoção dos prints). O G4 está correto
como mecanismo — a planta recebe o sinal nacional da demanda financiada e
dimensiona o alvo — mas **não destrava sozinho**: sem o intermediário `fabric`
(e a fechadura transitiva completa), a produção continua presa. A causa raiz é
a cadeia (G3/G6), não a demanda nem o share; não se recalibra o dado para
fechar o gate.

#### Status de implementação — G3/G6 (06/12/2026)

**Escopo entregue.** `sim/goods_seed.{h,cpp}` passa a abrir o estoque do dia 0
dos **INSUMOS de toda linha que CONSOME** — finais e intermediários da
fechadura transitiva (G6), não só os primários do G2. O coeficiente é o da
**própria receita da linha** (`qty/yield`, o mesmo da fechadura), aplicado à
capacidade publicada da linha, por cidade; a linha de estoque nasce como
`RowKind::Stock` com capacidade 0 — **não é produção inventada**: é o estoque
herdado do dia 0, como o estoque de abertura dos primários do §17.2.5/G2.
Campos publicados no plano: `stock_days` e `input_stock_t` (toneladas abertas,
soma das linhas). O bloco antigo que abria só primários foi removido
(substituído pela cobertura BOM geral).

**W = 10 d — derivado do gate §17.6 e validado.** `W = max(kDay0GateDays,
clamp(inventory_cover_days, kInputStockDaysFloor, 30))`; `kDay0GateDays =
10` vem da janela do §17.6 ("produzido dia 1 > 0; 10 d") e
`inventory_cover_days` (§17.3.2; `balance.json` = 3) entra como piso de
segurança, nunca abaixo de 1 d (`kInputStockDaysFloor`). A abertura cobre a
janela inteira para o gate observar a **cadeia operando**, não o estoque
acabando no meio da medição. O valor 10 d foi derivado pelo desenho e
**validado pelo orquestrador**; sem isso o 1º insumo do bem final nasce com
estoque 0 e o lote do dia 1 fica em `scale=0` (o achado do G4/G5).

**Provas.**
- `sim_unit_tests` **438/438 casos, 21.188/21.188 asserções**, exit 0 (4 novos
  em `test_goods_seed.cpp`: W cobre W dias de cada consumidor pelo BOM; W
  nunca cai abaixo do gate de 10 d; produção > 0 no dia 1 nas 16 categorias;
  o estoque aberto não é produção — linhas de estoque têm capacidade 0).
  OFF também não toca o mercado (2 asserções novas no teste OFF).
- **OFF 10 d:** `trajectory=d5365133` byte-igual ao pin; drift −0,003502,
  comida 0/179, 0 falências/0 violações/0 travados; pico 1,13 GB
  (`G:/opengs_tmp/r6/t45_off10.*`).
- **RT OFF 31 = 30+1:** save `7f53cd2e…` / status `634fabfe…`, 0 diffs,
  41,63 MB; pico 0,72 GB.
- **RT ON 2 d combo completo** (`day0_realistic` + `food_price_anchor` +
  `basket_reanchor` + `day0_goods`): save `5adcbfe8…` / status `7b814a0c…`,
  `load diff: nenhum`, 0 diffs, 96,78 MB; pico 0,77 GB.
- **Sonda ON 10 d** (`G:/opengs_tmp/r6/goods_chain_on10.json`, 179 nações, sob
  o lock e < 6 GB): produção/alvo **11,84%** (era **0,56%** no G4/G5 —
  **21×**), capacidade/alvo **26,97%**; **16/16** categorias com oferta e
  produção > 0 (13/16 ≥ 1 t/dia; `drone` = 0,028 t/dia, numericamente > 0 e
  efetivamente ~0); `clothes` **produção 3.163,5 ≥ venda 3.088,5 t/dia** — a
  produção deixou de depender do estoque semeado para vender; `shortfall`
  31,25 M, `shortfall_offer` **9,56 M**, `shortfall_budget` **21,69 M**.
- **Shares intactos (USA, dia 10 da sonda):** `basket_food_share` **6,7652%**
  (alvo ICP 6,77%) e `basket_service_share` **60,6318%** — a re-âncora
  §13.10/§13.11 não foi quebrada.
- **Conservação (RT ON, dia 2):** `money_total` = `balance.money_total` =
  6.523.551.982,90, `balance.ok=true`, `cash_residual` 5,7e−6,
  `financial_sum` 0,0, `invariant_violations=[]`,
  `bank_money_delta_total=0`. **BoP fechado** no save: `closed_day=2`,
  `unclosed=false`, `violations=0`, `nation_violations=0`,
  `identity_residual` −2,4e−8, `max_abs_residual` 3,2e−8 e `Σ dF = −Σ CA`
  (resíduo 1,9e−9).

**ACHADO DECLARADO — o teto prático agora é o CORTE DE MARGEM do
intermediário.** Com o insumo disponível, quem limita a cadeia é o
`kProductionMarginFloor = 0,25` (`sim_constants.h:879`; o corte começa em
prejuízo de 25% do custo, `kProductionMarginCutStart`, e chega ao piso em
−100% — `production.cpp:409-415/478-483`): o intermediário em prejuízo
profundo produz no máximo **25% do lote desejado** — `fabric` roda ~25% da
capacidade. O G3/G6 está correto como mecanismo (o estoque de abertura
destrava o dia 1) e a produção subiu 21×, mas o teto seguinte é de **margem**,
não de insumo nem de demanda. **Caracterizar no 90 d, não forçar** (nenhuma
constante calibrada nesta leva). O `drone` segue numericamente ~0 e a
produção realizada fica abaixo do alvo — ambos a caracterizar no 90 d com a
mesma disciplina: medir, declarar, não recalibrar o dado.

### 17.10 Fixes do QA de escala (2026-12-06)

Pacote fechado no worktree r6 (HEAD `ac2f2202`), gated por `day0_goods`;
OFF byte-idêntico. O que mudou e a prova:

- **Alocação pelo DADO (§17.2.2):** a capacidade semeada por nação×categoria
  é o total mundial da categoria (demanda ICP × `seed_fraction`) distribuído
  pelo `share` do `goods_production_2026.json`, não por `B_n`. BRA gasolina
  0% não recebe planta; CHN 33,2% recebe 33,2% da gasolina semeada. A
  demanda de quem não produz fica no `shortfall_offer` do canal G5; nenhum
  canal novo. Evidência: `goods_fix_on10.json` (top-5 semeado = G1 em
  gasolina/vacinas/roupas/carro/joia; BRA gasolina ausente).
- **Split ICP no seed (§17.2.1):** o alvo por categoria do seed usa o
  `share_ICP` de `goods_consumption_shares.json` (COICOP), com fallback
  declarado ao share de produção só para nação sem ICP. Teste novo
  `G5 17.2.1`.
- **`strategic` (§17.2.6):** só a icônica nasce estratégica; cauda agregada
  e cadeia de insumos não. Teste novo `strategic`.
- **`cap_16` (§17.2.4):** publicado em `get_goods_seed_info`
  (`cap_16`, `cap_16_available`, `cap_16_source`, `shortfall_cap16`) a partir
  da share da classe ISIC no VA da manufatura (G1) sobre `cap_IND`; emprego
  ISIC 2 dígitos não está carregado, então a fonte é proxy DECLARADO. Não
  bindou no 10 d (75,1 M de postos, `shortfall_cap16=0`). Teste novo
  `cap_16`.
- **Harness:** `c1_world_ai_365.gd` ganha `--basket-reanchor=` e
  `--day0-goods=` (e `--profile` só-leitura). `--profile` mede o tick:
  produção **190,8 ms/dia** (4% de 4,48 s), AI view/private/forecast
  dominam; o +80% do QA era o agregado `get_city_status` da sonda, não o
  tick do jogo: `c1 ON 10 d` = **59,9 s** vs controle 62,1 s (QA), enquanto
  a sonda diag = 116,6 s.
- **Provas:** `sim_unit_tests` **442/442 (21.216 asserções)**; OFF 10 d
  `d5365133`; RT OFF 31 `7f53cd2e`/`634fabfe`; RT ON 2 d combo
  `6d78c3b4`/`2441ea0e` 0 diffs (98,66 MB, 41.854 plantas); sonda ON 10 d
  `goods_fix_on10.json` (pico 0,88 GB) — produção/alvo **12,09%** (dia 10)
  e **26,40%** (alvo do seed), capacidade/alvo **24,52%** e **53,53%**,
  `shortfall_offer` 9,47 M, `clothes` dia 10 **1.089,0/1.253,7** t/d
  (janela 10 d 1.994,7 ≥ 1.217,8), shares USA intactos (food 6,7652%,
  serv 60,6318%).
- **Pendências declaradas:** a alocação por dado concentra a roupa em CHN
  (55%); no dia 10 o snapshot fica abaixo da venda porque a cadeia de
  `fabric`/`cotton` drena o estoque de abertura (o gate de janela passa);
  `drone` ~0 no dia 10 (capacidade > 0, teste do dia 1 passa); 46 icônicas
  (era 54) e 40.606 agregados (era 39.330) — reavaliar no 90 d.

### 17.11 Comida primeiro no teto de embarques (2026-12-06) — status: implementado

**Sintoma.** Com o combo G4 ligado (`day0_goods` + `day0_realistic` +
`basket_reanchor`), a comida caía de **75,5k para 50,7k t/dia** no 90 d e o
portão v2 fechava em **110/179** abaixo de 0,975 (mediana 0,7789, média
0,6424). No 10 d o mesmo combo já mostrava 28–32 nações abaixo (média 0,889).

**Causa real — não era orçamento.** A cascata de orçamento (§13.10/§13.11) já
pagava a comida **antes** da re-âncora; o corte era **logístico**. As camadas
`trade_national` e `trade_world` de bens não-alimentares rodam antes de
`trade_food` em `phase_trade` e **saturavam o teto compartilhado de 1024
embarques/dia** (`kMaxShipmentsPerDayShared`) antes da comida rodar. Com a
cesta G5 pedindo importação de bem final, a comida ficava sem orçamento de
embarque e a importação ia a zero.

**Regra (Maslow é lei, na logística também).** Com o combo ligado
(`ws_.day0_goods && ws_.day0_realistic && ws_.basket_reanchor`), `trade.cpp`
usa `shipment_cap = kMaxShipmentsPerDay` (512) nas camadas nacional e mundial —
metade do teto por camada, reservando o resto para o `trade_food`, que roda
depois. Sem o combo a regra é **bit a bit a de antes** (`kMaxShipmentsPerDayShared`,
teto cheio). Nenhuma fração nova, nenhuma constante calibrada: é a ordem
comida-primeiro aplicada ao recurso escasso (embarque), simétrica à ordem de
Maslow no orçamento.

**Se a comida não voltasse**, o próximo passo autorizado era mover `trade_food`
para antes de `phase_national`/`phase_world` sob o combo (mais invasivo que o
piso de 512). **Não foi necessário**: a comida voltou com o piso.

**Instrumentação (só medição).** O harness `c1_world_ai_365.gd` publica, com a
re-âncora ON, o bloco `basket` por nação/dia na série R5
(`get_basket_reanchor_info` → `basket_target/realized`, `goods_*`,
`food_share`, `service_share`, `shortfall_budget/offer`, `budget_capped_cities`)
e liga `GOODS_FINAL_DIAG` (as 16 categorias COICOP) por padrão quando o combo
está ON e o operador não pediu lista explícita. Nada do tick muda.

**Provas (worktree `G:/projetos/opengs-wt-r6`, commit `7c494ff9`).**
- `sim_unit_tests` **442/442** (21.216 asserções), exit 0.
- **OFF 10 d:** `trajectory=d5365133` (drift −0,003502, comida 0/179) —
  byte-igual ao pin.
- **RT OFF 31=30+1:** save `7f53cd2e…`/status `634fabfe…`, 0 diffs.
- **RT ON 2 d combo:** save `3bc0964b…`/status `e2ec0858…`, 0 diffs. Os hashes
  ON mudam em relação a `6d78c3b4…`/`2441ea0e…` (§17.10) porque o combo agora
  reserva o teto — mudança pretendida; o caminho OFF não muda.
- **Sonda ON 10 d combo** (`goods_combo_fix_on10_raw.json`): portão v2
  **0/179** abaixo de 0,975 (mediana 1,0000, média 0,99985; era 30/179 e
  média 0,9065 no mesmo combo antes do fix). Shares USA intactos:
  `food_share` **6,7652%**, `service_share` **60,6318%** (`serv/C` =
  `sigma`); `food_over_c` 13,99%. Produção/alvo (bens, realizado/alvo da
  cesta): **9,79%** dia 10 / **9,50%** na janela 2..10; cesta
  **29,37%** / **28,81%**; consumo **49,77%** e serviço **49,84%**.
  `shortfall_offer` e `shortfall_budget` agora separados por nação no `basket`.
- **90 d combo:** relançado em `goods_combo2_on90` (mesmos args + a
  instrumentação), resultado pendente na hora do commit.

**Commits.** Código `7c494ff9`; docs em commit separado. Sem flip/merge/push.

### 17.12 Onde o escoamento de bens morre - 1024/1024 em todos os dias (2026-12-06) - status: leva A IMPLEMENTADA (`80d0d88a`; fix da reserva `83d709e7`); candidatas 1, 5 e 6 seguem fora

**Escopo e artefatos.** `goods_combo2_on90_raw.json` (158,9 MB; `trajectory_sha256` `c9f6e625…`; 90 d; combo `day0_goods` + `day0_realistic` + `basket_reanchor`), `goods_fix_on10.json` (seed do dia 10) e o código do worktree r6 (HEAD `8ec80d72`; código do combo em `7c494ff9`). **Nenhuma rodada nova.** O raw tem série diária de `basket` por nação, `food_series`, `r3_diag` e `food_chain` amostrado; **não** tem série diária por categoria/produto (ver §17.12.9).

#### 17.12.1 O teto fecha em 1024 todos os dias

| dia | nacional | comida | bens | total |
|---:|---:|---:|---:|---:|
| 1 | 512 | 48 | 464 | 1024 |
| 10 | 512 | 98 | 414 | 1024 |
| 30 | 512 | 178 | 334 | 1024 |
| 45 | 512 | 252 | 260 | 1024 |
| 60 | 512 | 368 | 144 | 1024 |
| 90 | 512 | 496 | 16 | 1024 |

O total é **exatamente 1024 em 90/90 dias (mín = máx = 1024)**: o teto não é folga, é a restrição ativa do dia. A camada **nacional (insumo) fica cravada em 512 desde o d1**; a **comida sobe 48→496**; o **canal de bens (insumo restante + varejo de bens finais) cai 464→16**. O `national_demand` desaba de 354.682 (d1) para 11.573 (d90) e o `national_matched` de 33.656 para 501 — ou seja, os 512 embarques passam a carregar cada vez menos, porque a própria demanda de insumo encolhe junto com a produção. Não há dia sem saturação.

#### 17.12.2 Onde morre: na produção, não no embarque final nem na venda

Cesta agregada (soma das 179 nações), em M/dia:

| dia | G alvo | G factível | G realizado | carência oferta | carência renda | orçamento |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 47,98 | 14,79 | 3,99 | 10,81 | 33,18 | 60,8 |
| 10 | 36,34 | 13,65 | 3,56 | 10,09 | 22,69 | 74,3 |
| 30 | 36,24 | 15,46 | 2,09 | 13,36 | 20,78 | 138,7 |
| 45 | 37,73 | 18,76 | 1,35 | 17,41 | 18,97 | 236,5 |
| 60 | 37,26 | 19,18 | 1,02 | 18,16 | 18,09 | 347,5 |
| 90 | 35,22 | 21,06 | 0,60 | 20,47 | 14,16 | 661,5 |

- Realizado/alvo **9,79% → 1,69%**; **carência de oferta > carência de renda já no d90** (20,47 vs 14,16 M): o orçamento cresce 60,8→661,5 M, mas o consumo realizado **cai** de 77,8 (d10) para 59,4 M (d90). O limite é oferta, não renda.
- **CHN (roupas):** alvo 7,71→7,67 M, realizado 0,82→0,28 M (**10,69% → 3,68%**); factível/alvo chega a **100% no d60 e no d90** — a renda não limita, a oferta sim.
- **USA:** alvo 4,00→4,36 M, realizado 0,61→0,08 M (**15,31% → 1,93%**), factível/alvo 70,5%.
- **Não é "produz e não vende" (estoque acumulando):** no último 30 d, vendido/oferta é **> 1** nas categorias que colapsam — medicine 2,82, vaccines 4,02, shoes 2,02, furniture 1,69, gasoline 1,54, clothes 1,23. O estoque está sendo **drenado**, não empilhado. E o preço médio (ma30/base) está **acima** da base: medicine 2,28×, vaccines 2,87×, antibiotics 2,60×, gasoline 1,14×, shoes 1,12×, clothes 1,09×. Preço subindo + venda > oferta = **produção é o gargalo**, não demanda nem margem.
- **Escala do colapso:** a oferta de bens finais no último 30 d vale **0,29 M/dia** a preço-base, contra **9,84 M/dia** de capacidade semeada (`seed_value` do `goods_fix_on10`) = **2,9% de utilização** — a mesma ordem do 2,8% do gate.

#### 17.12.3 A raiz que não nasce: 10 dias de estoque e a cadeia multiplica

O seed fecha a cadeia **na mesma cidade** (`goods_seed.cpp`: "cada linha final puxa os insumos da receita na mesma cidade"), mas só cria planta para produto **com receita**. Produto sem receita — `cotton`, `oil`, `gas`, `coal`, `maize`, `wood` — **não ganha planta**: recebe apenas **estoque de abertura de 10 dias** (`kDay0GateDays = 10`; `goods_seed.cpp` 660–726, o §17.2.5 do desenho). Confirmado no seed do d10: CHN tem `clothes 3.174 t/d`, `fabric 2.227 t/d`, `chemicals 13.457 t/d`, `plastic 6.667 t/d` e **`cotton`, `oil`, `gas`, `maize`, `wood` ausentes**; `coal` só 3,7 t/d.

Depois do d10 o buffer acaba e a raiz tem de ser **produzida localmente ou embarcada**. A produção multiplica o insumo disponível: `scale = min(stock/needed)` por insumo (`production.cpp` 418–449) e `output = batch × scale × yield`. Uma cobertura `r` na raiz vira `r^k` em `k` estágios. A utilização medida (oferta média d61–90 ÷ capacidade semeada do d10) ordena exatamente por profundidade da cadeia:

| categoria | raiz (estágios) | utilização medida |
|---|---|---|
| alcohol | grão (wheat/rice/maize/potato), 1, movido pelo `trade_food` | IND **73,3%**, TUR **66,0%**, BRA **93,3%**, IDN **73,0%** |
| clothes | fabric←cotton, 2 | CHN **7,6%**, IND 4,2%, TUR 8,8%, BRA 11,9%, USA 14,8% |
| shoes | fabric←cotton + plastic←oil, 2–3 | IND 11,1%, USA 8,7%, BRA 7,2%, PAK 47,5% |
| medicine | chemicals←oil/gas/coal + plastic, 2–3 | CHN **0,0%**, USA 0,5%, IND 6,1%, BRA 23,0% |
| vaccines | medicine←chemicals, 3–4 | CHN 0%, USA 0%, IND 2,1%, BRA 10,4% |
| gasoline | oil/ethanol, 1 | CHN **1,4%**, USA 6,7%, IND 0,8% |
| furniture | planks←wood, 2 | 0–4,7% |

O **controle natural** é o alcohol: sua raiz é um **grão alimentar**, movido pelo `trade_food` (que tem prioridade e 512 embarques reservados), e ele sobrevive a 66–93% em IND/TUR/BRA/IDN. Quem tem raiz **não alimentar** (cotton, oil, gas, wood) morre a 0–15%. A assinatura temporal (produção cheia até ~d10, queda contínua até ~d45) é o buffer de 10 dias acabando; não é rampa, não é falência, não é energia (servida 99,6%, racionamento 0,4%) nem trabalho (desemprego/underemployment ~21%).

#### 17.12.4 Intermediários: a cadeia é puxada pela demanda, mas a camada mundial está em zero

- **A cadeia se auto-alimenta?** Em desenho, sim: os finais produzem contra a **demanda financiada de ontem** (`production.cpp` 276–311) e os intermediários contra `sold_prev` (venda de ontem, 337–341) — ninguém produz para estoque. Na prática, ela **drena o estoque de abertura e para na raiz**: o intermediário existe na cidade, mas o `cotton`/`oil`/`gas` que ele precisa não é garantido ali pelo seed. O problema não é sobreprodução; é raiz ausente.
- **Os intermediários competem pelo teto com os finais?** Competem, mas o problema é o **tamanho do bolo**, não a fila. Todos os canais dividem o mesmo contador `shipments_today` (`trade.cpp` 3361–3363): nacional (insumo, 512) → mundial (insumo, 512) → comida (1024) → bens (1024, insumo restante + varejo). Com o combo, a camada nacional enche o contador em **512 todo dia**; a camada mundial começa em 512 e tem teto 512, então **`trade_world()` executa zero iterações desde o d1** (`trade.cpp` 2057 e 2176–2178). O comércio internacional de insumo da R3c está morto por construção; o que ainda importa é o canal legado `trade_goods` (fantasma), que roda depois da comida e fica com 16–464 embarques.
- Isso explica o padrão por nação: **BRA** (petróleo/agro/wood locais) tem medicine 23,0% e clothes 11,9%; **CHN** (sem oil/gas/cotton no seed) tem gasoline 1,4% e medicine 0,0%. É endowment local, não margem.

#### 17.12.5 Comida depois do d45: mesma contenção, lista de base

A comida não degrada por uma causa nova; ela bate no **próprio teto reservado de 512** conforme o volume cresce:

| dia | embarques de comida | nações abaixo (dia) | nações abaixo (janela 30 d) |
|---:|---:|---:|---:|
| 30 | 178 | 1 | 10 |
| 45 | 252 | 7 | 7 |
| 60 | 368 | 17 | 14 |
| 75 | 420 | 24 | 21 |
| 90 | 496 | 26 | **28** |

O conjunto do d90 **contém os 7 do d45 sem nenhuma saída** (7/7) e é a lista de base do vflow — isolados/pequenos: CAF, SAH, TCD, SDN, VCT, GRD, LCA, SLB, PNG, CMR, COD, AGO, BDI, HTI, COG, SOM, GAB, MNG, GBR, NER, FJI, SSD, BWA, CUB, ESP, VEN. O **28/179** da janela do d90 é o baseline (27 do vflow + IDN), não um colapso novo. A diferença em relação ao d30 é o volume de comida (178→496) encostando nos 512: o mesmo mecanismo do item 17.12.1, só que do lado da comida.

#### 17.12.6 Margem não é o freio

- Nas categorias que colapsam, o preço está **acima** da base (medicine 2,28×, vaccines 2,87×, antibiotics 2,60×, clothes 1,09×, gasoline 1,14×): não há prejuízo profundo que justifique o corte.
- Mesmo no pior caso, o corte por margem tem **piso de 25%** (`kProductionMarginFloor = 0.25`, `production.cpp` 402–415). Um piso de 25% não produz utilização de 0–6%; é preciso um fator **multiplicativo adicional** — o `scale` de insumo. A margem pode agravar um subconjunto, mas não é a causa primeira.
- As categorias com preço **abaixo** da base (appliances 0,62×, furniture 0,82×, phone 0,72×, jewelry 0,73×, luxury_furniture 0,62×, drone 0,51×) têm **cobertura 0 no seed** e produção ~0: o preço é artefato de mercado fino, não sinal de corte. Não mexer em `kProductionMarginFloor` sem série de custo unitário (não existe no raw).

#### 17.12.7 O que a série 37,6%→59,8% realmente mede

A série que sobe de **37,56% para 59,80%** no raw é `goods_feasible / goods_target`: **orçamento factível**, não capacidade instalada (`services_demand.h` 261–262 e 299–307; `consumption.cpp` 1834–1858). Ela sobe porque o orçamento cresce 60,8→661,5 M, não porque R6b construiu capacidade. A capacidade instalada que o raw permite medir é o **seed do d10**: `seed_value = 9,84 M/dia` a preço-base contra `target_value = 15,99 M/dia` no dia 0 (**61,5%**) e contra o alvo de runtime de **35–48 M/dia** (**20–28%**). R6b investiu (37 investimentos de grupo; 654.658 tentativas; 47.317 rejeições por `cap_max` no `ai_brain`), mas o raw **não publica a capacidade resultante** — então "capacidade/alvo 59,8%" não é evidência de investimento; é evidência de renda. A conclusão do gate continua válida (limite é oferta), mas o numerador certo é `supply` (~0,29 M/dia), não `goods_feasible`.

#### 17.12.8 Correções candidatas (ranqueadas; sem calibrar)

**Leva A implementada (06/12/2026, `80d0d88a`):** candidatas **2** (raiz no seed), **3** (camada mundial) e **4** (reserva de comida dinâmica), ver §17.12.10. A candidata **1** (orçamento de embarques derivado da logística) e as **5/6** (gate e dimensionamento do R6b) seguem fora desta leva; a **7** permanece intocada (piso de margem não é a causa).

1. **Trocar o teto fixo de contagem por orçamento derivado da logística existente.** O 1024 é declarado no código como "a capacidade das duas camadas pré-R3a" (`world_state.h` 1281–1286), não como capacidade modelada. O jogo **já tem** capacidade de porto (`kPortBaseTons = 1.000 t` + 2 kg/hab/dia, teto 50.000 t/dia; fila/demurrage em `logistics.cpp` 108–141), frota (`fleet_capacity_scale`) e links. **Existe:** porto, frota, frete, comboios. **Nasce:** `shipment_budget(dia)` = f(Σ capacidade de porto / lote médio, frota), ou remover o teto de contagem e deixar `port_charge` + frota limitarem, mantendo só uma guarda de performance. Sem calibração: a entrada é o estado de infraestrutura que já existe. É a correção que resolve insumo, varejo e comida **ao mesmo tempo**, porque aumenta o bolo em vez de reparti-lo.
2. **Fechar a cadeia na raiz dentro do seed.** Hoje o seed fecha fabric→clothes na mesma cidade, mas não fecha cotton→fabric (`goods_seed.cpp` 506–566 e 537–540). **Existe:** agricultura/`cotton_seed`, jazidas/extração, aptidão de solo. **Nasce:** checagem de fechamento (cada final semeada precisa de raiz local, ou de raiz a uma rota logística declarada) e semeadura/relocação da raiz; ou declarar explicitamente "raiz importada" e reservar rota. É o que faz a cadeia se auto-alimentar como o alcohol.
3. **Corrigir a fome da camada mundial.** Com o combo, nacional enche 512 e `trade_world` começa em 512 com teto 512 → **zero**. **Existe:** camada R3c testada. **Nasce:** alocação por necessidade (ou piso para a camada mundial) dentro do bolo **já escalado** pelo item 1. Sem o item 1, qualquer repartição é soma zero.
4. **Prioridade da comida como piso dinâmico, não 512 fixo.** Manter Maslow é lei, mas expressar a reserva como "toneladas de comida do dia ÷ lote médio", que cresce com a demanda, em vez de metade fixa. **Existe:** a ordem §13.10/§17.11. **Nasce:** reserva dinâmica.
5. **Gate do R6b com factibilidade de insumo.** O gate usa preço, custo corrente, margem, `shortage` e payback (`ai_group.cpp` 597–644 e 757–768), mas **não** verifica se a raiz da receita tem estoque/rota. Com oferta escassa o preço sobe, o payback passa e a capacidade cresce para um gargalo que não alimenta — exatamente "capacidade sobe, utilização cai". **Existe:** o gate. **Nasce:** termo de factibilidade de insumo (cobertura local/nacional da raiz) como guarda, não como número calibrado.
6. **Dimensionar o seed pelo alvo de runtime (ou declarar a cobertura).** `seed_value` 9,84 M/dia cobre 61,5% do alvo do dia 0 (15,99 M) e 20–28% do alvo de runtime (35–48 M). R6b deveria fechar a diferença, mas os itens 1–2 precisam vir antes; senão a capacidade nova nasce morta. É decisão declarada (§17.2), não bug — mas precisa aparecer no gate.
7. **Não mexer em `kProductionMarginFloor`.** A evidência (preço > base nas categorias que colapsam; piso 25%) não sustenta o corte como causa primeira.

#### 17.12.9 Séries ausentes e hipóteses em aberto

- **Não há série diária por categoria/produto.** `goods_diag` guarda só `ma30_first/last`, `ratio_last_base`, `producing_nations_30d` e `supply/sold_avg30_by_nation` (`c1_world_ai_365.gd` 6458–6466 e 6495–6502). Logo **cotton/fabric/chemicals não são observáveis dia a dia**; a prova da raiz é indireta (d10 + ordenação por profundidade + controle do alcohol). O prompt pedia "GOODS_FINAL_DIAG dia a dia": essa série **não existe no raw**.
- **Não há capacidade instalada pós-R6b** no raw de 90 d (`goods_seed` só no `goods_fix_on10`, dia 10). Por isso 37,6→59,8% foi lido como orçamento.
- **Não há conteúdo/tonelagem por embarque nem contador separado da camada mundial.** `world = 0` é derivado do código (contador compartilhado), não medido; falta a série para confirmar.
- **Não há `workers/jobs`** — trabalho não está 100% excluído, embora underemployment ~21% e energia 99,6% tornem a hipótese fraca.
- **Não há custo unitário por categoria** — margem não está 100% excluída, mas o piso de 25% a rebaixa a co-fator.
- **Hipóteses em aberto:** (a) o estoque de cotton/oil chega a zero na cidade da fábrica (precisa de sonda por produto); (b) dentro dos 512, o limitante exato é contagem, caixa do comprador ou capacidade de porto (precisa de conteúdo por embarque). Nenhuma das duas muda o fato de que o total é 1024/1024 em 90/90 dias.

**Atualização da leva A (`e56e9666`, sem rodada):** as séries faltantes acima passam a ser publicadas pela sonda. `day0_probe_test.gd` grava `goods_flow` (por dia: `shipments_by_layer` e, por bem de `B_GOODS`, `capacity_units`/`output_units`/`supply_units`/`sold_units`, no global e por nação); `c1_world_ai_365.gd` ganha `capacity/output_avg30_by_nation`, `daily` no `goods_diag` e `shipments_by_layer` derivado do `r3_diag`. A rodada que preenche o `goods_flow_on10.json` fica para a fase com lock.

#### 17.12.10 Leva A implementada (2026-12-06)

**Commits.** Núcleo + testes `80d0d88a` (sobre `c068ad78`); sonda `e56e9666`. Sem flip, sem merge/push; `project.godot`, `data/definitions/` e `docs/economy_ai/decisions.json` intocados.

**Candidata 2 — raiz no seed (`goods_seed.{h,cpp}`, `goods_seed_apply.cpp`).** A fechadura transitiva parava no primário sem receita; ele só ganhava estoque de abertura de 10 d e a cadeia morria na raiz. Para cada raiz exigida pela BOM das linhas semeadas:
- par cidade×produto com **plano de safra declarado**: o DADO cobre (`root_data_t`); nenhuma lavoura paralela é criada;
- aptidão `>= kRootSuitabilityMin` (**0,30**, o mesmo limiar do fechamento de cadeia já existente em `definitions_loader`; não é número calibrado): lavoura/mina local com capacidade `necessidade / aptidão`, limitada por `land_capacity` quando declarado — entrega nominal igual à demanda downstream; engenharia (empregos/salário/opex) vem da tabela única dos primários (`ai_templates`);
- aptidão abaixo do limiar: **raiz IMPORTADA declarada** (`root_imported_t`), sem planta inventada; o estoque de abertura e a camada mundial movem a tonelada.
Publicação: `get_goods_seed_info` (`root_capacity`, `roots`, `root_local_t`, `root_data_t`, `root_imported_t` e os mapas `root_*_by_good`) e bloco aditivo do save (`day0_goods_seed`).

**Candidatas 3/4 — reserva dinâmica e partilha nacional×mundial (`ensure_shipment_plan` em `trade.cpp`/`sim_core.h`).** Com o combo G4 (`day0_goods && day0_realistic && basket_reanchor`):
- reserva de comida = `min(1024, ceil(min(necessidade_ge, ofertável_ge) / kPortBaseTons) + kFoodPlanSlack)` — lote médio do porto e folga já declarados;
- teto nacional = `reserva + floor((1024 − reserva) × share_nacional)`, com `share_nacional = demanda_nacional / (demanda_nacional + demanda_mundial)`; teto mundial = `1024 − reserva`;
- o teto global de **1024 não muda** (candidata 1 fica para a leva B); sem o combo o plano não é usado e as camadas voltam ao caminho de antes (OFF/OFF-combo bit-idênticos).
Notes: `shipment_food_reserve`, `shipment_national_cap`, `shipment_world_budget`, `food_need_ge`, `food_sellable_ge`, `layer_demand_national`, `layer_demand_world`.

**Contador `shipments_world`.** `trade_world` publica o delta da própria camada no dia (mesma convenção de `shipments_food`/`shipments_goods`); `world_matched` já publicava a tonelagem liquidada. A pendência do t57 era só o contador.

**Testes.** +3 em `test_goods_seed.cpp` (raiz dimensionada pela BOM; sem aptidão = importada; plano de safra vence) e +3 no novo `test_goods_flow.cpp` (camada mundial viva sob o combo; reserva acompanha a demanda; sem combo o plano não existe). `sim_unit_tests` **448/448 casos, 21.272 asserções, 0 falhas**. A primeira execução crashou em `food_calories`: o teste novo setava `food_products` sem o vetor paralelo `food_factors` (leitura fora dos limites); corrigido setando os dois juntos, como em `test_arbitrage.cpp`.

**Sonda (sem rodada).** `day0_probe_test.gd` publica `goods_flow` (§17.12.9); `c1_world_ai_365.gd` publica capacidade/realizado e `shipments_by_layer`. Só checagem de parse (`--check-only`, exit 0).

**Pendente (fase com lock).** Pins OFF 10 d `d5365133`, RT OFF 31 save `7f53cd2e…`/status `634fabfe…`, RT ON 2 d do combo e a sonda 10 d `goods_flow_on10.json` — esta última para medir `shipments_world`, a cobertura `root_*` e o realizado/capacidade. Candidatas 1, 5 e 6 seguem fora.

**Verificação da leva A.** `sim_unit_tests` **448/448** (21.272 asserções); a checagem de mundo (OFF byte-idêntico, RT e sonda 10 d) fica para a fase com lock, conforme a pendência acima.

#### 17.12.11 Fix do bootstrap da reserva de comida (2026-12-06)

**Commit.** `83d709e7` (3 arquivos: `trade.cpp`, `sim_core.h`, `test_goods_flow.cpp`; docs separadas). Sem flip/merge/push; `project.godot`, `data/definitions/` e `docs/economy_ai/decisions.json` intocados.

**Achado do gate `goods_flow_on10`.** A reserva de `ensure_shipment_plan` lia `city.pop.need`, mas o `phase_reset` zera esse campo ANTES de `phase_national`/`phase_world`; a conta dava `food_need_ge = 0` em todos os dias e a reserva nascia só com `kFoodPlanSlack` (8). A comida (que roda depois, em `phase_trade`) ficava com as sobras do teto: **8 embarques no d10**; TWN/XKX/LCA zeradas; food v2 **28/179** (era 0/179 antes da leva A).

**Fix.** A necessidade do dia vem da POPULAÇÃO, a mesma conta do portão de comida (`population × kNeedPerCapita`, conhecida desde o d0): `food_need_ge = Σ max(0, need×cover − (estoque − need))`. A ponta de OFERTA (`food_sellable_ge`) fica só como diagnóstico e não entra mais na reserva. O resto do plano (partilha nacional×mundial, teto de 1024, nacional = reserva + share, mundial = 1024 − reserva) não muda; sem o combo o plano não roda (OFF byte-idêntico por construção).

**Teste.** +1 caso (`d1` com `pop.need` zerado): a reserva ≥ necessidade importável (`ceil(need/port)`), passa do valor do bug (8) e o importador TWN-like recebe embarque de comida no d1; o caso "reserva acompanha a demanda" passou a provar que a necessidade é a da população (não a de `pop.need`). `sim_unit_tests` **451/451, 21.317 asserções, 0 falhas**.

**Sonda ON 10 d do combo (`foodres_on10.json`, c1; `foodres_on10_day0probe.json`, day0_probe).** Mesmos args do `t59_c1on10b`/`goods_combo2_on90`, HEAD `83d709e7`:
- food v2 (janela) **28 → 8/179** (média **0,9325 → 0,9963**): SAH, LCA, SGP, SDN, PSX, XKX, COG, TWN. Nos dias 4, 8 e 9 o retrato do dia fica em **0** abaixo do portão; TWN **0,957**, XKX **0,951**, LCA **0,889** (`food_final30`, antes 0/0/0).
- comida: **8 → 37..81 embarques/dia** (d10: 81) e **452,7 → 86.993,7 t** importadas no d10; reserva **37 (d1) … 93 (d10)** lotes.
- camada mundial continua viva (**806 no d10**, 825..956 na janela; antes 972) e comida/nacional não a zeram.
- realizado/capacidade (d10): valor **49,41% → 44,25%**, unidades **37,86% → 35,89%**; a média dos 10 dias fica plana (**57,88% → 57,74%**, −0,15 p.p.) — o d10 isolado é ruído do rodízio comida/nacional, não colapso; o custo real é o deslocamento de ~13% de toneladas mundiais para comida/nacional no d10.
- USA (shares): comida **6,77%**, serviço **60,63%**, comida/HCE **13,70%**, serviço/C_base **59,10%** — sem mudança material.

**Variante rejeitada.** Reserva pela refeição do dia (sem `cover_days`): food v2 **21/179**, TWN 0,278, XKX 0,085, LCA 0 — o alvo de cobertura é a medida correta de "necessidade importável"; a variante foi revertida antes do commit.

**90 d.** Gate ON `goods_combo3_on90` (args do `combo2`, `--day0-goods=1`) lançado DESANEXADO sob `run_locked.ps1` (guarda de 6 GB), wrapper PID **24208**; terminou em ~10 min (exit 0, pico 2,62 GB). `food_gate_v2` **47/179** (média 0,9318; 170/172 ILO, 0 travados, 0 violações; `trajectory_sha256 5e506bc9…`). O baseline `goods_combo2_on90` (28/179) foi rodado em `7c494ff9`, **anterior à leva A** (sem camada mundial): os 47 medem leva A + este fix, não o fix isolado — a comparação que isola o fix é o 10 d acima. No d90 a reserva chega a **509** (metade do teto) e a camada mundial fica em 0 no último dia (460 no d89); a reserva dos 3 dias de cobertura crescendo com a fome é o ponto a monitorar na leva B (candidata 1).

### 17.13 Leva B do escoamento — portos reais, teto derivado da infraestrutura e construção em lote (B1 e B2 implementados em 2026-12-07; B3 em desenho)

**Nota de escopo (atualizada em 2026-12-07, no fechamento das ressalvas do QA da leva B).** O desenho de três fases (B1 dado+seed, B2 teto derivado, B3 construção jogador/IA) segue como registrado em §17.13.0; **B1 e B2 estão implementados** — dado, seed e leitura da capacidade no núcleo, atrás de `rework.ports_day0`, e o teto de embarques por cais atrás de `rework.external.port_budget` (ambas default OFF, sem flip). B3 continua desenho, sem código. Onde um número não existe, esta seção diz que não existe; nenhum número foi inventado para fechar conta. A evidência de B1 está em §17.13.11; a de B2 em §17.13.12.

#### 17.13.0 Requisito do dono (R-B) — vinculante, registrado sem reinterpretação

- **R-B1 (estilo Geopolitical Simulator).** Porto, aeroporto e ferrovia são **CONSTRUÇÕES no mapa**, levantadas pelo jogador e pela IA (R6b) nos lotes. A **capacidade de comércio nasce da infraestrutura real** — não de um teto de contagem.
- **R-B2 (dia 0).** Os portos são semeados pelo **dado real**: grandes hubs (Xangai, Singapura, Roterdã…) grandes; **país pobre com porto pequeno, porto pequeno**. Nenhum porto é inventado e nenhuma capacidade é chutada.
- **R-B3 (fase posterior, declarada agora).** Rotas com **pathfind físico** (mar→porto→estrada) pertencem ao trabalho de **mapa** e ficam **fora** da leva B; não podem ser pré-requisito dela. Até lá a rota continua a de 3 pernas por distância (haversine), como hoje.
- **R-B4 (doutrina).** Comida-prioridade (Maslow) continua; determinismo e conservação de recursos antes de qualquer efeito visual; **nada de constante calibrada** contra o alvo do gate.

**Aeroporto e ferrovia nesta leva: não.** O modo aéreo já existe como **frota** (`cargo_plane`, `kFleetPlanesPerCapita`, lote 20 t) e não tem "porto"; ferrovia não existe no núcleo. A moldura `CONSTRUCTION_*` (§17.13.5) é a mesma, mas cada um exige dado e modelo de modo próprios — ficam para depois, declarados, sem bloquear B1/B2/B3.

#### 17.13.1 Inventário do que já existe (arquivo:linha)

| peça | onde | o que é hoje |
|---|---|---|
| entidade porto | `sim_types.h:74-94` | `Port{id,name,nation,center,landmass,host_city,base_capacity_t_per_day,capacity_t_per_day,used_today_t,queue_t,delay_hours,demurrage,pending_*}` |
| seed | `data/definitions/scenario/ports.json` (157), `ports.csv`, `tools/build_world_cities.py:1-35` | id/nome/nação/x/y/landmass/`port_of`; **sem tonelagem** |
| capacidade | `logistics.cpp:90-119`, `sim_constants.h:830-832` | `clamp(1.000 + 0,002 × pop_sim(cidade-sede), 1.000, 50.000)` t/dia |
| nível/estágio | `status_cache.cpp:272-274`; `port_design.md:44-45` | **derivado na publicação** (`ceil(cap/base)`), **não armazenado**; o único `stage` persistido no código é o de mina (`sim_types.h:415-422`) |
| uso/fila | `logistics.cpp:128-142`; `trade.cpp:1205-1222` e `1791-1800` | soft: `overflow → delay_dias → demurrage 0,5/t/dia`; **nunca rejeita tonelagem** |
| seleção de porto | `logistics.cpp:47-64`; `trade.cpp:305-335`, `1350-1357`, `2070-2082` | porto mais próximo da mesma nação+massa; sem troca por congestionamento |
| rota | `logistics.cpp:258-308` | mesma massa = caminhão; senão cidade→porto (caminhão) + porto→porto (navio) + porto→cidade (caminhão) |
| frota | `logistics.cpp:309-367`; `freight.cpp:47-56` | `fleet_capacity_scale` (veículos×saúde−ocupados, combustível); lotes 25 / 2.000 / 20 t |
| frete/CIF | `freight.cpp:130-143`; `trade.cpp:1056-1062`, `1121-1160`; `prices.cpp:76-103` | frete por t·km + combustível + uso da frota; CIF = origem + frete; CIF é alvo de preço |
| tetos | `sim_constants.h:949,957`; `trade.cpp:203-210, 1378, 2031, 2271, 2990` | `kMaxShipmentsPerDay = 512`, compartilhado `1024`; contador `shipments_today` |
| plano §17.12 | `trade.cpp:1847-1930`; `sim_core.h:1314-1329` | reserva de comida em **lotes** (`necessidade / kPortBaseTons`), partilha nacional×mundial |
| expansão | `economy_sim.cpp:1614-1660`, `11436-11442`; `sim_constants.h:834-835` | `expand_port`: `500 × t/dia`, **30 dias**, pago pelo orçamento da cidade-sede ao `construction_cash`; **não é projeto de obra**, não tem material/mão de obra/lote |
| lote/obra | `urban_land.h:42-67`; `construction.cpp:53-237`; `sim_types.h:552-570` | zonas RES/COM/IND com `zone_capacity`/`zone_has_room` e custo de terra; 8 tipos de obra (0..7), **nenhum é porto** |
| IA | `ai_group.cpp:661-768` (gate), `1013` (executa); `ai_government.cpp:431-457` | grupo investe em **bens** por margem/payback; governo constrói **infra regional** (estrada/energia/água). **Nenhum caminho de porto.** |
| save | `save_state.cpp:863-879`, `1915-1940` | 11 campos por porto; sem dono/lote/obra/nível |

**Fatos medidos no repositório (não em rodada).**
- **157 portos, 69 nações; 110 nações sem porto nenhum.** Exemplos: **NLD sem porto** (Roterdã ausente), **PAN sem porto**, **EGY sem porto** (Alexandria existe como cidade, `cities.json`), **NGA, PAK, VNM, IRN, COL, TZA, KEN, DZA** sem porto. A regra estratégica "sem porto, sem mar" (`port_design.md:83-91`) hoje é efeito do **seed**, não da geografia.
- `ports_source.csv` tem **137 linhas / 114 com `coast_km ≤ 15` / 54 nações**; o `ports.json` chega a 157/69 por `LEGACY_PORTS` + `FORCED_PORTS` (`world_city_curation.py`). Ou seja: o seed atual é **cidade encostada na costa**, não hub real.
- Capacidade somada do dia 0 com a fórmula atual: **908.764,1 t/dia** (nenhum porto no piso de 1.000; máx. 50.000). O teto de 50.000 t/dia (≈18 Mt/ano) fica **ordem(es) de grandeza abaixo** do throughput de um hub global — é a "âncora de ordem de grandeza" declarada em `port_design.md:41-43`, não dado.
- Escala do mundo: **1.368.443.017** de população simulada contra **8.203.501.062** real (razão global **0,1668**; por nação mediana **0,186**, faixa **0,012–0,923**). A necessidade alimentar acompanha a mesma escala: `1,368e9 × 0,3 kg = 410.533 t/dia` simuladas contra `2,461 M t/dia` reais — mesma razão 0,167.

#### 17.13.2 O buraco (o que não existe)

1. A capacidade **não vem de nenhum throughput**: é proxy de população com teto fixo; o teto foi escolhido "por ordem de grandeza" e a comparação com o dado nunca foi feita.
2. **110 nações sem porto** por artefato de seed; o comércio marítimo dessas nações é zero por construção, não por geografia.
3. A capacidade **não restringe nada**: `port_charge` só cobra fila. O que restringe é a **contagem** de embarques (1024), que não tem relação com tonelagem, lote, porto ou frota.
4. O porto **não é ativo**: não tem dono, lote, obra, material, mão de obra, nível persistido nem receita. Expandir é um sumidouro de orçamento público com 30 dias de espera.
5. A IA **não tem caminho** para porto: o gate do grupo (`ai_group.cpp:661-768`) pontua bens; a infra do governo (`ai_government.cpp:431-457`) é regional (estrada/energia/água).
6. Não há **série de tonelagem por porto** publicada; a sonda publica capacidade/fila, não throughput realizado por porto/dia.

#### 17.13.3 Fórmula do teto derivada da infraestrutura (B2)

**Princípio.** O recurso escasso deixa de ser "1024 embarques" e passa a ser **tonelada/dia de cais**, por porto. Cada tonelada que cruza o mar ocupa **dois** cais (origem e destino). O teto não é escolhido: é lido da infraestrutura.

**Capacidade do porto no dia 0 (B1 grava; B2 só lê).**

```
K_p(0) = a_n(p) × R_p / 365          [t/dia]
  R_p   = throughput anual medido do porto p (t/ano, dado)
  a_n   = Σ pop_sim(cidades da nação) / Σ pop_real(cidades da nação)   (dado do cenário)
```

`a_n` não é calibração: é o **mesmo fator de agregação** que já escala a população e, com ela, o consumo e a tonelagem do jogo (a razão global medida é 0,1668 e a necessidade alimentar simulada é exatamente 0,167 da real). Ele é aplicado **uma vez na semeadura** e gravado no arquivo; o runtime nunca recalcula o fator.

**Capacidade em operação (B3).**

```
K_p(t) = K_p(0) + Σ obras concluídas no porto p
```

**Admissão de um lote (B2).** Para uma rota entre a cidade vendedora `s` e a compradora `b`, com `π(c)` = porto mais próximo da nação+massa de `c` (regra que já existe, `logistics.cpp:47-64`):

```
x ≤ min( resto_{π(s)}, resto_{π(b)} ),   resto_p = max(0, K_p(t) − usado_p)
```

- O lote é **encolhido** até esse mínimo (mesma mecânica do `fleet_capacity_scale`, `logistics.cpp:309-348`), não rejeitado em bloco: a quantidade que não cabe fica como demanda não atendida e aparece em `port_blocked_t`.
- **Mesma massa de terra** continua caminhão puro, **sem porto** (`route_demand`, `logistics.cpp:290-292`). Avião é frota, não porto.
- **Conservação diária (asserção de teste):** para todo porto `usado_p ≤ K_p` e, no agregado marítimo, `Σ_p usado_p = 2 × toneladas movidas por mar` ao centavo. Sem isso, o gate reprova.

**O 1024 morre.** `kMaxShipmentsPerDay` e `kMaxShipmentsPerDayShared` deixam de ser orçamento: `shipments_today` continua existindo **só como instrumentação** (é o que a sonda publica em `shipments_by_layer`). O único limite global que sobra é a **guarda de iteração derivada da frota**: cada lote ocupa pelo menos um veículo (`vehicles = ceil(tons/batch)` em `route_demand`), logo `lotes/dia ≤ Σ_nações (trucks+ships+planes)` — número que já existe (`init_fleets`, `logistics.cpp:202-257`) e não é calibrado. A guarda é rede de segurança de laço, **não** política de comércio; o gate mede o máximo de iterações e exige que ela **não morda** nas rodadas de referência.

**Comida-prioridade (continua, e fica mais forte).** A reserva deixa de ser "necessidade ÷ lote médio" e passa a ser **tonelada reservada por porto**:

```
F_b = max(0, need_b × cover_days − estoque_após_refeição_b)     (importador; a conta do §17.12.11)
F_s = sobra vendável da cidade exportadora                       (exportador; já calculada em food_sellable_ge)
r_p = min( resto_p, quinhão de F_b ou F_s que passa por p )       (reserva do cais p)
camadas nacional/mundial só podem usar resto_p − r_p; a comida usa r_p + sobras
```

- O quinhão por porto é a necessidade (ou sobra) da cidade mapeada por `π(c)`, rateada entre cidades que compartilham o mesmo cais — regra declarada, sem constante.
- Isso é **mais forte** que o desenho atual: hoje `national_cap = reserva + share × (1024 − reserva)` **deixa a camada nacional comer a reserva**; em B2 a reserva é subtraída antes.
- A ordem das camadas no dia **não muda** (`phase_national` → `phase_world` → `phase_trade`, `sim_day.cpp:105-163`). Se o gate mostrar fome por starvation, o fallback declarado é mover `trade_food` para antes das outras (mais invasivo) — não calibrar.

**Fila/demurrage: destino declarado.** Com teto duro, `overflow` só existiria para um lote maior que o resto — e o lote é encolhido, então `demurrage` **não dispara** em B2. O campo, a função (`port_charge`) e o teste continuam no código; o **re-base da fila** (carga que espera o dia seguinte, com atraso real) fica para a fase de pathfinding físico, onde o cais vira gargalo de agenda. B2 publica `port_blocked_t` (toneladas que não couberam) para medir quem é limitado por porto.

**Regra de compatibilidade.** Tudo atrás de uma flag nova (`rework.external.port_budget`, padrão **off**), que exige o combo G4 (`day0_goods && day0_realistic && basket_reanchor`). Sem a flag, o caminho é **bit a bit o de hoje** — mesma disciplina do §17.11/§17.12.

#### 17.13.4 Fonte de dado real para o seed (B1) e mapeamento para as 849 cidades

**Fontes candidatas (ordem de preferência; licença verificada antes de usar).**

| fonte | o que dá | licença/termos | uso no seed |
|---|---|---|---|
| **IMF PortWatch** — `Daily_Ports_Data` (AIS do UN Global Platform) | tonelagem **por porto e por dia** (import/export, t, por 5 categorias de navio), `portcalls_*`, ~2.065 portos | termos IMF (`imf.org/external/terms.htm`); citação obrigatória "Sources: UN Global Platform; IMF PortWatch (portwatch.imf.org)" | **fonte primária de `R_p`**; entrar como `used_restricted` no `_sources.json` (precedente EI) e só valores derivados no jogo |
| **NGA World Port Index (Pub 150)** | identidade, coordenadas, UN/LOCODE, *harbor size*, calado/vessel size, instalações | **domínio público** (obra do governo dos EUA) | identidade canônica + coordenadas + classe de porte do lote |
| **UNCTADstat** — mercadorias carregadas/descarregadas | tonelagem **por país e ano** | licença aberta UNCTAD (CC BY 3.0 IGO; verificar termo) | cross-check e fallback quando o porto não está no PortWatch |
| **World Bank WDI** `IS.SHP.GOOD.TU` | TEU por país/ano | CC BY 4.0 | **só cross-check**; não converte TEU→t (evita fator inventado) |

**Regras de uso.**
- Snapshot **fixado** (arquivo baixado, `sha256` + `accessed_at` + edição) em `data/definitions/transport/_sources.json`, no formato que já existe (`data/definitions/transport/_sources.json`, com `license.commercial_ok`, `quote`, `status`, `blocker`). **Nada de fetch em runtime.**
- Cada porto carrega `data_status`: `observed_port` (PortWatch), `observed_country` (UNCTAD rateado), `unknown`. `unknown` = **capacidade 0 declarada**, porto existe mas fechado ao comércio até uma obra (B3) — estado vazio honesto, não número inventado.
- **Fallback declarado se a licença IMF não permitir derivados:** UNCTAD (país, t/ano) rateado entre os portos do país pela classe *harbor size* do WPI (domínio público) — regra de rateio explícita, sem constante. B1 não trava por licença: troca a fonte e registra o `blocker`.
- **Coordenadas:** WPI/PortWatch vêm em lon/lat; converter com a projeção que já existe (`freight.cpp:15-21`: `x = (lon+180)/360 × kMapWidth`, `y = (90−lat)/180 × kMapHeight`).
- **Massa de terra:** herdada da cidade mais próxima da **mesma nação**; conflito vira linha do relatório (o porto não pode ficar numa massa onde a nação não tem cidade).

**Mapeamento para as 849 cidades (determinístico).**
1. Para cada hub, achar a cidade da **mesma nação e mesma massa** mais próxima; tolerância declarada de **150 km** para `host_city`. Fora disso, `host_city` vazio e o fallback que já existe (`city_index_near`, `logistics.cpp:73-89`) resolve na carga.
2. Vários hubs → mesma cidade (Xangai + Yangshan): portos **separados**, mesma sede.
3. Cidade costeira sem hub real: **sem porto no dia 0** (honesto); o jogador/IA pode construir (B3).
4. Nações sem litoral: continuam sem porto (esperado). O relatório de seed lista **nações ainda sem porto** e prova que são interiores, não artefato.
5. **Contrato de dados:** `ports.json` ganha `throughput_t_year`, `capacity_t_per_day` (já derivada), `data_status`, `source_id`; `_load_ports` (`core/economy/economy.gd:580`) e `init_port_capacities` (`logistics.cpp:90-119`) passam a **ler a capacidade do arquivo** quando ela existe; a fórmula por população fica só como fallback de saves antigos, marcada.
6. **Reprodutibilidade:** `tools/build_port_seed.py` (novo) gera `ports.json` + `_sources.json` + `seed_report.json` (contagens, top-10 hubs, órfãos, nações sem porto, soma t/dia). Um teste compara a capacidade carregada no dia 0 ao arquivo (sem fórmula no runtime).

**O que o seed deve provar no relatório (gate B1):** Roterdã, Xangai, Singapura, Busan, Los Angeles e Houston presentes e grandes; Alexandria, Lagos, Karachi, Mombaça, Dar es Salaam, Ho Chi Minh e Bandar Abbas presentes e **pequenos na medida do dado**; nações interiores sem porto; 100% dos portos com `source_id` e `data_status`; soma t/dia publicada (hoje 908.764 t/dia — o número novo é o que o dado der, não um alvo).

#### 17.13.5 Construção e expansão: porto como building no lote (B3)

**O que "lote" significa no núcleo hoje.** Não existe colocação por talhão no mapa: `Building` é registro econômico ligado a uma cidade (`sim_types.h:332-338`), e o "lote" é a zona urbana com `zone_capacity`/`zone_has_room` e custo de terra (`urban_land.h:42-67`; `construction.cpp:53-123`). A colocação **visual** no mapa é do trabalho de mapa; a economia não depende dela. B3 usa o mecanismo existente de **obra** e declara a colocação no mapa como dependência do time de mapa, não como bloqueio.

**Desenho.**
- Novo `CONSTRUCTION_PORT` (ao lado de `CONSTRUCTION_REGION_INFRA`/`POWER_PLANT`, `sim_types.h:552-570`), com `building_id` ligado ao porto (`Port.building_id`, aditivo).
- **Sítio:** cidade costeira; ocupação de lote em `ZONE_IND` com área declarada por classe de porte (WPI *harbor size*) em template de dados; `zone_has_room` + `project_land_cost`.
- **Custo:** receita de materiais (mesma estrutura de `construction.cpp:152-177`: materiais a preço-base + parcela de mão de obra) vinda de um **template de dados** por t/dia (`data/definitions/transport/port_templates.json`, com fonte). `kPortCapitalPerTonCapacity` deixa de ser o caminho: fica só como mapeamento legado da API antiga até B3 fechar.
- **Tempo:** dias-base do template × a **mesma** escala logarítmica de tamanho das outras obras (`construction.cpp:230-236`) — nenhuma constante nova.
- **Dono:** público (prefeitura) ou grupo de infra privado. Receita: tarifa de manuseio por tonelada vinda do dado (se não houver fonte, **porto público** e tarifa 0, declarado; a receita do frete continua com o dono da frota, como hoje).
- **IA (R6b):** caminho novo de infra no grupo/governo com gate por **demanda não atendida no porto** (`port_blocked_t`, fila, déficit de acesso) e payback da tarifa — **não** o gate de margem de bens (`ai_group.cpp:661-768`). O gate exato é decisão de B3, com o dado de `port_blocked_t` de B2.
- **Migração da API:** `expand_port` (`economy_sim.cpp:1614-1660`) vira casca que cria um `CONSTRUCTION_PORT` e devolve os mesmos campos (`expanded,cost,days,capacity,error`); `set_port_capacity` continua hook de teste. Save aditivo: `owner`, `building_id`, `level` só se materializado.
- **Proibido em B3:** mexer em `data/definitions/economy/`, `project.godot` ou `docs/economy_ai/decisions.json`; a definição do template de porto é arquivo novo em `data/definitions/transport/`.

#### 17.13.6 Integração (comida, camadas, frete)

- **Comida-prioridade:** inalterada como ordem (Maslow é lei) e **reforçada** pela reserva por cais (§17.13.3). `kNeedPerCapita` e a conta do §17.12.11 não mudam.
- **Camadas nacional/mundial:** usam a capacidade local dos **dois lados** da rota; o lote é limitado pelo menor `resto` dos dois cais, exatamente como hoje é limitado pela frota.
- **Arbitragem/canal legado (`trade.cpp:2990-2992`):** recebe o mesmo limite; senão o porto vira porta dos fundos do teto.
- **Frota:** continua sendo a segunda restrição física (`fleet_capacity_scale`) e, com o teto de contagem removido, passa a ser provavelmente a **próxima** restrição ativa — o que é o comportamento desejado (o bolo cresce). Medir no gate.
- **Frete/CIF/tarifa:** sem mudança de contrato. A capacidade não altera preço por si; o demurrage fica dormente (§17.13.3).
- **Instrumentação (só medição):** `port_capacity_t_per_day` (já existe), `port_used_today_t`, `port_blocked_t`, `port_food_reserve_t`, `layer_tons_moved` por camada, `trade_capacity_today_t`. Status aditivo; UI fora do escopo.
- **OFF:** flag `port_budget` desligada = caminho de hoje, byte-idêntico.

#### 17.13.7 Memória, save e CPU (custo estimado — estimativa, não medição)

| item | hoje | B1 (~2.000 portos) | B3 |
|---|---|---|---|
| `Port` em memória | ~200 B × 157 ≈ **31 KB** | ~0,4–0,6 MB | +50 B/porto (dono/obra) |
| bloco `ports` do save | 157 × 11 campos ≈ **30–45 KB** JSON | ~2.000 × ~14 campos ≈ **0,7–0,9 MB** | +campos de obra |
| status por consulta | 157 portos × ~10 campos | ~20 mil valores por refresh | idem |
| `nearest_port` por dia | 849 × 157 ≈ **133 mil** distâncias × 3 camadas | 849 × 2.000 ≈ **1,7 M** × 3 ≈ **5 M/dia** | idem |

Mitigação de CPU declarada: escolher o porto de cada cidade **uma vez por dia** (já é feito por camada; unificar em `ensure_*`) e medir o wall time; se necessário, índice espacial por célula (a célula de `kTradeCellMapUnits` já existe para busca de vendedores). Os números acima são ordens de grandeza; o gate B1/B2 mede o real.

#### 17.13.8 Fases e gates

**B1 — dado + seed (sem tocar a simulação).**
- Entregas: `tools/build_port_seed.py`; `ports.json` com throughput/capacidade/fonte; `_sources.json`; `seed_report.json`; leitura da capacidade no `init_port_capacities` (fallback por população só para save antigo, marcado).
- Gate: 100% dos portos com fonte e `data_status`; reprodutibilidade por `sha256`; teste de paridade arquivo×dia 0; relatório de mapeamento (849 cidades, órfãos, nações sem porto, top-10, soma t/dia); save/load preserva; **mundo idêntico** (B1 não muda tick; OFF byte-idêntico).

**B2 — teto derivado (atrás de flag).**
- Entregas: limite por cais nos dois lados; reserva de comida por cais; remoção dos tetos de contagem do orçamento (constantes viram instrumentação); guarda de iteração derivada da frota; status aditivo; testes novos de conservação/admissão/reserva.
- Gate: unit tests (conservação `Σ usado = 2 × toneladas`, `usado ≤ K`, reserva protege comida, sem lote negativo); 10 d ON/OFF; 90 d ON; `food_gate_v2` comparado ao **47/179** do §17.12.11 e à lista de 8 nações; `shipments_by_layer` (mundo não pode voltar a zero por starvation); `port_blocked_t` por nação (quem é limitado por porto); máximo de iterações × guarda; wall time; sem NaN; determinismo (mesmo save/status hash em rodada repetida); **sem flip**.

**B3 — construção jogador/IA.**
- Entregas: `CONSTRUCTION_PORT` + template de dados; API `expand_port` migrada; caminho de infra no R6b; save/status aditivos; lote/zona e custo de terra.
- Gate: obra do jogador cria projeto, custa material+mão de obra a preço-base, dura o prazo do template; dinheiro conservado; lote ocupado/reservado; IA constrói sob o gate declarado; save roundtrip; `expand_port` antigo devolve o mesmo contrato; comida/comércio não pioram; OFF byte-idêntico.

#### 17.13.9 Fora de escopo declarado (não é esquecimento)

Pathfinding físico mar→porto→estrada (trabalho de mapa); aeroportos e ferrovias; modelo de fila por chegada (demurrage re-base); tarifa portuária real; trabalho/sindicato portuário; troca de porto por congestionamento (v2 do `port_design.md`); UI/i18n de porto; efeito visual no mapa. Nenhum deles pode ser pré-requisito de B1/B2.

#### 17.13.10 Riscos, hipóteses e perguntas abertas

**Riscos de regressão.**
1. **Comida**: portos pequenos passam a limitar importação de países pobres — é o requisito (R-B2), mas o gate v2 pode piorar para uma lista específica. Medir e declarar; não calibrar.
2. **Unidade**: tonelagem real × fator de agregação é a única ponte; se o fator estiver errado, todo o teto erra junto. Ele é medido e gravado, não ajustado.
3. **Caminho OFF**: a flag precisa cobrir todos os pontos de leitura (as 5 camadas) — teste de byte-identidade OFF é obrigatório.
4. **Save antigo**: portos de save sem throughput caem no fallback por população (declarado); não pode virar capacidade 0 silenciosa.
5. **CPU/status**: 2.000 portos × 3 camadas; medir antes de aceitar.
6. **Licença**: PortWatch é `used_restricted`; se os termos não permitirem derivados, o fallback UNCTAD+WPI entra sem travar B1.
7. **Demurrage dormente** em B2: teste de saturação muda de significado (rejeita/encolhe em vez de atrasar). Declarar no teste.

**Hipóteses registradas (a medir, não assumidas).**
- H1: a capacidade real agregada é da mesma ordem do fluxo simulado e não colapsa o comércio (medir soma e `port_blocked_t` em B1/B2).
- H2: com o teto de contagem removido, o gargalo passa a ser frota+produção, exceto em países de porto pequeno (medir `port_blocked_t` por nação).
- H3: a reserva por cais protege a comida melhor que o 512/1024 (medir food v2 e a lista de 8).
- H4: 2.000 portos cabem no orçamento de CPU com cache diário (medir wall time e iterações).

**Perguntas para o dono (decisão antes de B1/B2).**
1. Aceitar `a_n` (fator de população por nação) como a ponte de unidade entre tonelagem real e tonelagem simulada? (Alternativa: capacidade real 1:1 — os portos deixam de restringir quase sempre.)
2. Porto sem dado de tonelagem: **capacidade 0 declarada** (honesto, fechado até obra) ou fora do seed?
3. Porto privado com tarifa, ou **público até haver fonte de tarifa**?
4. Meta do gate de 90 d: manter o critério atual do §17.12 (não piorar o food v2 além do declarado) ou aceitar lista de nações limitadas por porto como resultado esperado?

#### 17.13.11 B1 executado — dado, seed e capacidade lida do arquivo (2026-12-07)

**O que entrou (commits `a46dd6d6`, `31351a59`, `aa114709`).**
- `tools/data_pipeline/build_ports.py` gera `data/definitions/economy/ports_2026.json`
  a partir do IMF PortWatch (`PortWatch_ports_database` + `Daily_Ports_Data`),
  com `sha256` e bytes dos arquivos-fonte no cabeçalho; a NGA World Port Index
  respondeu **HTTP 503** na coleta e a troca está declarada em `meta.source_swap`
  (mesmo protocolo do BACI). **2.004 portos**; `K_p(0) = a_n * R_p / 365` é
  gravado no arquivo (o runtime não recalcula o fator); `no_data` fica com
  capacidade 0 declarada; o mapeamento para as 849 cidades usa `port_of` até
  150 km e o fallback de sede até 800 km, com o resto em `coverage.unmapped`.
- `tools/data_pipeline/validate_data_pipeline.py` cobra o dataset (cobertura
  por status, `a_n` em faixa, `no_data` com throughput/capacidade zero e
  capacidade = `a_n*R/365`); `_sources.json` registra fontes, licença e
  atribuição.
- Núcleo: `Port.data_capacity` marca a capacidade vinda do arquivo;
  `initialize_world` lê `capacity_t_per_day` com `ws_.ports_day0` ON e
  `init_port_capacities` não sobrescreve pela fórmula de população (a sede
  vazia ainda resolve pelo fallback). O loader liga a flag só com
  `day0_realistic` válido e publica o estado em `get_rework_params`.
- Autoload e `c1`: `--ports-day0=0/1` / `OGS_C1_PORTS_DAY0`. OFF lê
  exatamente `ports.json` (caminho sintético de 157 portos); ON lê
  `ports_2026.json` com fallback sintético declarado se o arquivo faltar.
  `rework.json` fixa `ports_day0=false` — **sem flip** nesta leva.
- Testes: `gdextension/tests/test_ports_day0.cpp` (capacidade do arquivo vence,
  `no_data=0`, OFF byte a byte, sede vazia) e `tools/ports_day0_test.gd`
  (JSON, seleção ON/OFF e `get_status().ports`).

**Provas (2026-12-07, worktree `G:/projetos/opengs-wt-r6`, lock com guarda de 6 GB).**

| prova | resultado |
|---|---|
| `tools/ports_day0_test.gd` | OK; ON devolve 2.004 portos com `capacity_t_per_day`; OFF devolve os 157 sintéticos sem o campo; `get_status()` de Shanghai/Rotterdam/Santos bate o dado |
| gate 10 d **DEFAULT** (sem flags) | `trajectory=b0d2a9c5…` **byte-igual** ao pin do flip; drift −0,003692; comida v2 0/179; `ports_day0=0`; pico 1,18 GB |
| sonda ON 2 d (`--ports-day0=1`) | exit 0; log `ports_day0=1`; pico 0,86 GB |
| status ON dia 2 (probe, 2.004 portos) | Shanghai `CHN-SGH` **349.413,489 t/dia**; Rotterdam `NLD-RTM` **207.732,382**; Santos `BRA-SSZ` **93.692,160** |

**Resíduo declarado.** B1 não muda o tick: o teto/consumo por cais é B2. A
flag OFF é o caminho sintético byte a byte. As nações sem porto no PortWatch e
os portos fora do mapeamento estão em `coverage` no JSON; nenhum porto foi
inventado. `project.godot` e `docs/economy_ai/decisions.json` intocados.

#### 17.13.12 B2 executado — teto de embarques por cais atrás da flag (2026-12-07)

**O que entrou (commit `d1744416`; sonda `c56fa108`).**
- `rework.external.port_budget` (default OFF; só é efetiva com `ports_day0` +
  `day0_realistic`); loader publica o estado efetivo em `get_rework_params`.
- Lote marítimo limitado por `min(resto do vendedor, resto do comprador)`; os
  dois cais são consumidos por embarque e a diferença vira `port_blocked_t`
  (por nação, zerado a cada dia).
- Reserva de comida **por cais**, subtraída antes das camadas nacional e
  mundial; `1024`/`512` viram instrumentação e a guarda de iteração é derivada
  da frota.
- Status aditivo `port_budget` (`food_reserve_t` + `blocked_by_nation`); `c1`
  publica utilização por nação/porto, porto crítico e pressão de demanda
  agregada (`demand_pressure_max`/`demand_pressure_worst`).
- Testes C++ novos (`test_ports_budget.cpp`: OFF inerte, lote pelos 2 cais,
  reserva por cais, conservação) e gating da flag em `tools/ports_day0_test.gd`.

**Provas (2026-12-07, worktree `G:/projetos/opengs-wt-r6`, lock com guarda de 6 GB).**

| prova | resultado |
|---|---|
| suíte C++ | `sim_unit_tests` **458/458 casos, 21.361 asserções, 0 falhas** (binário `gdextension/build-unit-tests`, com o B2) |
| pin **DEFAULT** 10 d | `trajectory=b0d2a9c5…` **byte-igual** ao pin do flip; drift −0,003692; comida v2 0/179; `port_budget=0`; pico 1,18 GB |
| pin **LEGADO** 10 d (nove `false`) | `d5365133…`; drift −0,003502; pico 1,15 GB |
| round-trip **OFF** 31=30+1 | save `7f53cd2e…` / status `634fabfe…`; **0 diffs**; pico 0,73 GB |
| round-trip **ON** 2 d | save `f1cc943b…` / status `a79f4939…`; **0 diffs**; pico 0,79 GB |
| sonda **ON 10 d** (combo completo + `--ports-day0=1 --port-budget=1`) | exit 0; comida v2 **0/179**; B_GOODS realizado/capacidade **66,3%** no d10 (ponderado por unidades; média simples dos 16 bens 74,6%); 1.925 portos com capacidade >0; usado 29.823,6 t/dia = **0,157%** da capacidade (18.981.302,4 t/dia); p95 da utilização 0,89%; pico 1,84 GB; wall 93,7 s |

**Saturação e pressão (sonda ON 10 d).** Seis portos chegam a 100% em algum dia
(`BGD-DAC`, `HTI-POR`, `MYS-KCH`, `PNG-KIE`, `VEN-MAR`, `CUW-WIL`); onze nações
têm pico de utilização > 0,90 (`NED, BGD, CHN, CUB, USA, HTI, IDN, MYS, PNG,
VEN, YEM`) — todas por causa de **um** porto mínimo, com o resto da nação
ocioso. A pressão de demanda agregada por nação, `(usado + bloqueado)/capacidade`,
tem mediana 0,14×; 14 das 138 nações passam de 1× e só 4 passam de 2,3×
(`HTI` 5,04×, `MLT` 4,30×, `KAZ` 3,63×, `TLS` 2,97×) — quatro países de porto
mínimo. No agregado mundial o pior dia medido fecha em 4,2%
(768.646 t bloqueadas + 29.824 t usadas sobre 18,98 M t/dia).

**`demand_pressure` é contada por TENTATIVA, não por tonelada não atendida
(QA da leva B, §50).** Cada oferta bloqueada soma o lote inteiro e o mesmo
excedente tentado contra vários compradores é contado várias vezes — logo a
métrica **superestima** o estrangulamento e **não** pode ser lida como "nação
bloqueada". O indicador de saturação real é o **máximo por porto** (a
utilização do porto mais carregado da nação), não a pressão agregada: TLS
aparece com **586,84×** e `max=0,00` (3 portos, 32,5 t/d), MLT 31,85×
(`max=0,11`), IRL 11,57× (`max=0,16`), BEN 10,58× (`max=0,00`), MDA 7,00× e
SVN 6,22× (`max=0,00`) — nenhum porto saturado. Das 61 nações com pressão
> 0,90, só **54** têm algum porto saturado. A métrica é instrumentação (não
muda a simulação); quem "estrangula" é o porto no `max`, não a nação na
pressão.

**Critério do dono — "nenhuma nação estrangulada": ATENDIDO.** Comida v2
**0/179** (nenhuma nação abaixo do portão); os embarques da camada mundial
sobem de 881 para 3.927 no período (o mundo não volta a zero por starvation);
nenhuma nação fica sem importar. As 11 nações com pico > 90% são **portos
mínimos** — caso de construção/expansão de porto (B3), não de ajuste de
capacidade ou calibração.

**Resíduo declarado.** O gate de **90 d ON** foi lançado como
`goods_combo4_on90` (args do `goods_combo3_on90` + `--ports-day0=1` +
`--port-budget=1`) sob o mesmo lock; o resultado fica para a próxima leva.
Sem flip: `rework.json` fixa `external.port_budget=false` explicitamente.
`project.godot` e `docs/economy_ai/decisions.json` intocados.

**Ressalvas do QA da leva B (§52) — fechadas em 2026-12-07.**

- **Runner de RT (antes "não parseia as flags").** Commit `c45234c7`:
  `tools/economy_save_load_roundtrip_test.gd` aceita `--ports-day0` e
  `--port-budget` (e `OGS_C1_PORTS_DAY0`/`OGS_C1_PORT_BUDGET`), escolhe
  `ports_2026.json` pelo mesmo predicado do `c1` e do autoload (exige
  `day0_realistic` + combo, com fallback sintético declarado) e entrega
  `external.port_budget` ao núcleo; o log imprime as flags efetivas.
- **`rework.json` (antes a chave "citada" não existia).** O mesmo commit grava
  `external.port_budget=false` explícito + nota; o OFF deixa de depender só do
  default compilado (`definitions_loader.cpp`).
- **Determinismo com B2 ativo (antes "não coberto").** RT **ON 2 d** com o
  combo completo + `--ports-day0=1 --port-budget=1`: **2.004 portos** no seed
  e no save (com `capacity_t_per_day` do dado), `ports_day0=1`/`port_budget=1`
  efetivos (status com `port_budget.blocked_by_nation`), save
  `91f40ebf…`, status `be41b04c…`, **0 diffs** (`load diff: nenhum`),
  101,32 MB, pico 0,57 GB medido no pai (a guarda do lock não vê os filhos do
  RT — mesma limitação do QA §32). O save com 2.004 portos cresce ~0,8 MB
  sobre o combo sem portos (100,52 MB), o que confirma a estimativa de
  0,7–0,9 MB do §17.13.7.
- **Build da prova.** A rodada fechou às 02:16:15, antes de a extensão ser
  reconstruída às 02:16:32 (commit `8a4b68b3`, §17.14 leva 1); os processos
  do RT usaram o mesmo binário anterior. O par straight/split continua sendo
  o que fecha o determinismo; se o núcleo mudar, o RT deve ser re-rodado.

### 17.14 Colapso da indústria entre d23-27 — cadeia causal, critério de hibernação e insumo faltante (diagnóstico, 2026-12-07; **leva 1 implementada em §17.14.9**)

**Escopo e artefato.** Worktree `G:/projetos/opengs-wt-r6`, branch
`rework/r6-trabalho`, HEAD `20ca123f`. Artefato lido:
`G:/opengs_tmp/r6/goods_combo4_on90_raw.json` (177.673.574 bytes; 90 d;
`trajectory_sha256=974e8e58…`; args do combo completo + `--day0-goods=1`,
`--investment-industry=1`, `--ports-day0=1`, `--port-budget=1`). **Nenhuma
rodada nova** (proibido): tudo abaixo sai do raw + leitura de código. Scripts
de extração em `G:/opengs_tmp/r6/diag1714/*.py`. Este §17.14 fecha o resíduo
declarado no fim do §17.13.

**O que o raw NÃO publica (declarado antes das conclusões).** O `goods_diag`
cobre **só os 16 bens finais**, por dia e por nação. Não há série diária de
insumos/minérios, **dia de hibernação por prédio**, causa por prédio
(`workers=0` × `utilization=0` × `stock`), nem denominador de quantas minas
existiam. Onde a conclusão depende de uma dessas séries, o texto marca
**inferido** e não inventa o número.

#### 17.14.1 O número que reproduz o relato

Soma dos 16 bens finais, **Σ output / Σ capacity** (não média simples) e
**Σ vendido / Σ oferta** do dia:

| dia | ΣO/ΣC | vendido/oferta |
|---:|---:|---:|
| 1 | 74,8% | 0,90 |
| 5 | 60,3% | 1,47 |
| 10 | 66,3% | 1,45 |
| 15 | 57,7% | 1,65 |
| 20 | 66,4% | 1,51 |
| 22 | 58,4% | 1,69 |
| 23 | 51,0% | 1,84 |
| 25 | **40,9%** | 1,99 |
| 27 | **32,3%** | 1,84 |
| 30 | 28,1% | 1,70 |
| 40 | 26,3% | 1,52 |
| 60 | 21,5% | 1,46 |
| 90 | **20,5%** | 1,49 |

A média de ΣO/ΣC em d1-22 é **62,8%**; o valor de 66% do relato é o dia 20
(66,4%) e o patamar d1-22 fica entre 58% e 66%. Os 41% (d25), 32% (d27) e
20-28% (d28-90) do relato **reproduzem exatamente** com esta conta. A razão
vendido/oferta > 1 desde d5 (e 1,7-2,0 em d23-30) é a assinatura de **queima
de estoque**: a demanda não cai; a oferta é que não repõe.

#### 17.14.2 Por bem: duas ondas, não uma

| bem | O/C d1-22 | O/C d23-27 | O/C d28-90 | mín. | 1º dia <50% | <30% | <20% |
|---|---:|---:|---:|---:|---:|---:|---:|
| clothes | 51,6% | 63,4% | **78,1%** | 27,1% | 2 | 3 | — |
| furniture | 64,4% | 68,2% | 65,7% | 39,2% | 3 | — | — |
| luxury_furniture | 90,4% | 94,8% | 59,9% | 45,9% | 74 | — | — |
| premium_spirits | 96,2% | 93,9% | 65,9% | 40,1% | 70 | — | — |
| car | 97,9% | 86,0% | 16,6% | 8,0% | 28 | 39 | 40 |
| computer | 98,6% | 98,8% | 14,1% | 3,0% | 34 | 36 | 36 |
| phone | 92,8% | 92,9% | 16,6% | 6,3% | 34 | 36 | 36 |
| medicine | 63,9% | 43,7% | 13,4% | 8,4% | 1 | 26 | 31 |
| jewelry | 76,9% | **6,9%** | 7,3% | 5,0% | 2 | 21 | 22 |
| drone | 96,0% | 88,4% | 9,7% | 4,0% | 29 | 30 | 30 |
| gasoline | 65,2% | 23,1% | 13,3% | 11,6% | 18 | 23 | 27 |
| alcohol | 84,3% | 73,5% | 41,4% | 33,0% | 27 | — | — |
| vaccines | 59,2% | 48,8% | 25,4% | 22,0% | 26 | 37 | — |
| shoes | 53,2% | 47,7% | 30,6% | 18,7% | 2 | 3 | 30 |
| antibiotics | 38,4% | 25,5% | 3,1% | 1,4% | 3 | 3 | 3 |
| appliances | 85,3% | 83,2% | 43,6% | 25,1% | 3 | 64 | — |

**O que este quadro diz.** As cadeias **curtas e fechadas** não morrem:
`furniture` (planks ← wood) fica estável em 64-66% e `clothes`
(fabric ← cotton, synthetic_fabric ← plastic+chemicals) **melhora** de 51,6%
para 78,1%. As cadeias **profundas** caem em duas ondas: a primeira entre
**d22-31** (`jewelry` em d22, `gasoline` em d27, `drone` em d30, `medicine`
em d31) e a segunda entre **d34-40** (`computer`/`phone` em d36, `car` em
d40). `antibiotics` (cadeia química curta) já nasce em 38% e morre em d3 —
ela é o caso de borda que mostra que o problema não é só profundidade, é
**insumo químico** (ver §17.14.4).

#### 17.14.3 A hibernação: qual critério, com que números

Com `--investment-industry=1`, o laço legado da D-126 (`loss_days`) é
**desligado** para prédios (`crisis.cpp:1363-1368`, `break`). A hibernação
que aparece no run é a da **ociosidade D-083/B2**:

- `industry_investment_observe` roda **todo dia**, por cidade
  (`sim_core.cpp:1616`); a condição é
  `idle = workers <= 1e-9 || utilization <= 1e-9`
  (`industry_investment.cpp:313-329`).
- O contador `idle_days` só avança com `ramp_days <= 0` e
  `transition_days <= 0`; a mina (não industrial, `is_mine_building`)
  hiberna em `idle_days >= kIndustryInvestmentIdleDays = 30`
  (`investment_industry.h:87-89`; `sim_constants.h:487`).
- A hibernação é `crisis::mothball` (estágio 5, `crisis.cpp:1245-1277`);
  reabre por preço > custo unitário × 1,05 por 10 d **e** caixa do dono
  (`crisis.cpp:1421-1438`) ou, no caminho B2, por `market.shortage > 0` +
  caixa, no fechamento mensal (`industry_investment.cpp:478-505`).
- O caminho de **margem** (`margin_ema < -0,05` por 6 meses,
  `sim_constants.h:484-486`) **não pode** explicar 90 d: 6 meses > 90 dias.
  Logo, **todas as 1.209 hibernações de prédio são o caminho de ociosidade**;
  a margem e a D-126 não são o critério neste run.

**Contagem no raw.** `crisis.mothballs = 1.233`; `crisis_entities.mothballed_plants
= 1.209`; `buildings_by_stage = {"5": 1209}`; **`reopens = 0`**,
**`auctions = 0`**, **`bankruptcies = 0`**. Os 24 restantes são usinas
(`usinas=24` no log). Os 1.209 prédios são **todos minerais**:

| produto | hibernados |
|---|---:|
| copper | 433 |
| iron | 257 |
| lead | 178 |
| tungsten | 165 |
| rare_earths | 54 |
| gold | 46 |
| bauxite | 40 |
| sulfur | 22 |
| diamond | 10 |
| gas | 4 |
| **total** | **1.209** |

**O limite temporal é decisivo.** A primeira hibernação possível é o
**dia 31** (30 dias de ociosidade; no dia 1 o alvo primário com
`sold_prev=0` é capacidade cheia, então a ociosidade, se existir, começa
no máximo no dia 1 e a hibernação não ocorre antes do dia 31 — ver
§17.14.5). O colapso agregado começa em **d23** e o primeiro bem profundo
(`jewelry`) cai em **d22**. Portanto a hibernação **não pode ser a causa**
da primeira onda; ela chega depois.

#### 17.14.4 A cadeia causal, com números

1. **Dia 1 — o seed fecha a cadeia com estoque, não com fluxo.** O seed
   abre `stock_days = max(10, inventory_cover_days)` de **cada insumo** de
   cada linha (`goods_seed.cpp:798-809`). No dia 1 as fábricas produzem
   com esse estoque; as raízes produzem capacidade cheia porque
   `sold_prev=0` (`production.cpp:314-336`).
2. **Dia 2 em diante — a raiz que vendeu passa a produzir zero.** Com
   `sold_prev > 0`, o alvo da mina é
   `sold_prev + (sold_prev × inventory_cover_days − stock_before) ×
   inventory_recovery` e é **clampado em 0** (`production.cpp:338-342`).
   Com os defaults `inventory_cover_days=3` e `inventory_recovery=0,5`,
   basta `stock_before > 5 × sold_prev` para o alvo virar **zero**. A mina
   continua **vendendo do estoque** (é por isso que a cobertura de comércio
   dos minérios na janela de 30 d até d90 fica em 92-100%, §17.14.6), mas `utilization=0`.
3. **d22-31 — primeira onda.** O estoque de abertura de 10 d por camada
   acaba; a razão vendido/oferta sobe a 1,7-2,0. Caem os bens cuja cadeia
   é curta e cujo insumo específico não tem oferta: `jewelry` (diamante),
   `gasoline` (petróleo), `medicine`/`antibiotics` (química), `drone`.
4. **d31 — a ociosidade completa 30 dias.** As 1.209 minas que estavam em
   `utilization=0` desde d2 hibernam em bloco (estágio 5). `reopens=0`:
   nenhuma volta. A partir daí, a produção da raiz não pode ser religada
   pelo preço nem pela escassez.
5. **d34-40 — segunda onda.** Os bens mais profundos (`computer`, `phone`,
   `car`) caem quando o estoque dos **intermediários fabricados**
   (chips/microchips, pneus/borracha) acaba. A cobertura de comércio
   desses intermediários é 0,007%-13,8% (§17.14.6): o produtor foi
   semeado, mas o bem não chega à planta.
6. **d40-90 — platô de 20-28%.** As cadeias curtas sobrevivem
   (`clothes` 78%, `furniture` 66%); as profundas ficam no piso. Sem
   reabertura, o sistema não se recupera sozinho.

**Resposta à pergunta 1 do briefing.** *As hibernações precedem o colapso
dos bens profundos?* **Parcialmente, e não como causa da primeira onda.**
`jewelry` (d22), `gasoline` (d27), `drone` (d30) e o agregado (d23-27)
caem **antes** do dia 31; a hibernação não pode tê-los causado. Para
`computer`/`phone` (d36) e `car` (d40) o dia 31 vem antes, mas a cobertura
de minério em d90 ainda é 92-100%, então a explicação mais aderente é a
**falta do intermediário fabricado**, não a falta do minério. A
hibernação é um **segundo golpe** que impede a recuperação — não o
gatilho da primeira queda.

#### 17.14.5 Por que a mina hiberna com demanda downstream existente

O sinal que a mina recebe **não é** a demanda downstream; é o
`sold_prev` do **mercado local dela**. E o critério de hibernação não
distingue três situações diferentes:

1. **Sem venda e produzindo capacidade cheia.** `sold_prev=0` →
   `target = effective_capacity` para toda mina primária
   (`production.cpp:334-336`). Ela enche o estoque mesmo sem comprador.
2. **Com venda e estoque alto → produção zero.** O alvo
   `sold_prev + (3×sold_prev − stock)×0,5` fica negativo e é clampado em 0
   (`production.cpp:338-342`). A mina vende do estoque, mas `utilization=0`.
3. **Ociosidade = morte.** `utilization=0` por 30 d → `mothball`
   (estágio 5). **É a armadilha**: a mina é hibernada exatamente enquanto
   está atendendo o mercado com o próprio estoque, e o critério lê
   "produção zero" como "atividade econômica zero".

**Inferido do código, não medido por mina:** o raw não publica `sold_prev`,
`stock` nem `utilization` por prédio; o elo 2→3 é a leitura de
`production.cpp:338-342` + `industry_investment.cpp:313-329`, coerente com
`reopens=0` e com a cobertura de minério em 92-100% (§17.14.6).

Nenhuma das alternativas do briefing explica as minas:

- **Margem (`kProductionMarginFloor=0,25`)?** Não. O corte por margem só
  existe para `recipe >= 0` ou `input_product >= 0`
  (`production.cpp:360-504`); mina primária tem `recipe < 0` e
  `input_product < 0` e **não passa por esse bloco**.
- **Preço do minério?** Não. O preço entra na receita e no sinal de
  reabertura (`crisis.cpp:1417-1438`), mas **não** no alvo de produção da
  mina. Produção zero com preço alto é possível e é o que o raw mostra.
- **D-126 (`loss_days`)?** Não. Com B2 ligado o laço legado é pulado
  (`crisis.cpp:1363-1368`); o estágio 5 veio do `mothball` da ociosidade.
- **Energia?** Não. `power.served_ratio = 0,9960`; racionamento
  `116.255 MWh` em 90 d (`0,41%`). A eletricidade não explica a queda.

**O detalhe D-091 fecha o circuito.** A planta que não vendeu posta
`input_market.desired += needed`, mas **não** posta `effective`
(`production.cpp:423-432`). O fornecedor vê `desired` cheio e `effective`
zero; a pressão de preço e a leitura de escassez ficam subestimadas. A
demanda existe no papel, mas não vira sinal efetivo para a raiz.

#### 17.14.6 Insumo faltante por bem (BOM + cobertura de comércio)

Cobertura de 30 d do `r3_diag_final.world_price_metrics`
(`coverage = volume / (volume + unserved)`; `world_state.h:1035-1036`).
"Produtor semeado?" cruza `bootstrap_industry.json`, `recipes.json`,
`kPrimaries` (`ai_templates.cpp:42-73`) e o fechamento do seed
(`goods_seed.cpp:531-703`).

| insumo | volume 30 d (t) | não atendido 30 d (t) | cobertura | produtor semeado? |
|---|---:|---:|---:|---|
| **coal** | 677,8 | **707.745,6** | **0,096%** | bootstrap lista; **não** é raiz da leva A (charcoal; ver abaixo) |
| **chips** | 0,0033 | 51,04 | **0,0066%** | sim (8 nações: CHN 29%, TWN 19%, KOR 17%, JPN 16%, USA 10%, DEU 5%, SGP 2%, MYS 2%) |
| **tires** | 0,0019 | 3,35 | **0,057%** | cadeia local da leva A (rubber + synthetic_fabric) |
| **rubber** | 0,0536 | 3,48 | **1,52%** | receita (oil + refined_sulfur) |
| containers | 19,5 | 1.940,7 | 1,00% | mapeado, sem produtor dedicado no BOM dos 16 |
| **microchips** | 6,97 | 43,49 | **13,8%** | sim (7: TWN 68%, KOR 12%, CHN 8%, USA 5%, JPN 4%, SGP 2%, ISR 1%) |
| aluminum_ingot | 41,1 | 85,5 | 32,4% | receita (bauxite) |
| wood | 1.523,8 | 2.965,6 | 33,9% | raiz (não hibernou) |
| **diamond** | 63,9 | 106,5 | **37,5%** | mina (10 hibernadas) |
| electronic_components | 4,26 | 3,46 | 55,2% | sim (7) |
| oil | 20.798,7 | 12.413,4 | 62,6% | raiz primária |
| precision_tools | 20,6 | 8,63 | 70,5% | sim (8) |
| chemicals | 9.729,2 | 1.945,5 | 83,3% | sim (7) |
| gold | 328,2 | 21,8 | 93,8% | mina (46 hibernadas) |
| bauxite | 16.272,3 | 1.418,2 | 92,0% | mina (40 hibernadas) |
| gold_bar | 107,7 | 1,92 | 98,2% | sim (7) |
| plastic | 64.183,8 | 3,79 | 100,0% | sim (7) |
| steel | 758,7 | 0,0007 | 100,0% | sim (7) |
| copper | 541,0 | 0,28 | 99,95% | mina (433 hibernadas) |
| iron | 103,1 | 0,0 | 100,0% | mina (257 hibernadas) |
| lead | 68,0 | 0,18 | 99,7% | mina (178 hibernadas) |
| sulfur | 55.103,9 | 66,8 | 99,9% | mina (22 hibernadas) |
| rare_earths | 281,8 | 0,43 | 99,8% | mina (54 hibernadas) |
| tungsten | 11,9 | 0,0 | 100,0% | mina (165 hibernadas) |

**Leitura por bem (o que falta, de fato):**

- **car** — o elo quebrado é **coal → steel/engine/chassis/cast_parts**
  (carvão 0,096%) e **rubber → tires** (borracha 1,5%; pneus 0,057%).
  `steel` em si tem 100% de cobertura, mas a usina local de aço morre de
  fome de carvão; o carro não chega a montar.
- **computer / phone** — o elo é **chips → microchips**
  (0,0066% e 13,8%), com `electronic_components` 55,2% e
  `precision_tools` 70,5% a montante. O produtor de chips existe (8
  nações), mas o bem **não viaja** (0,0066%) e a fábrica local não recebe
  `electronic_components` (55,2%)/`precision_tools` (70,5%).
- **medicine / antibiotics** — o elo é **oil/coal → chemicals**
  (petróleo 62,6%; carvão 0,096%; chemicals 83,3%). `plastic` está em
  100%; o problema é a rota química, não o plástico.
- **jewelry** — **diamond** (37,5%; 10 minas hibernadas) e `gold`
  (93,8%; 46 minas). É a cadeia mais curta a morrer (d22).
- **drone** — **chips** (0,0066%) e `sensors` (0,064 t negociadas em
  30 d — praticamente inexistente).
- **appliances** — `electronic_components` (55,2%) e o aço/carvão.
- **clothes / furniture** — **não há insumo crítico**: `fabric` 99,9%,
  `synthetic_fabric` 99,6%, `planks` 97,9%. Por isso sobrevivem e
  `clothes` até melhora.

**A contradição de fonte de verdade no carvão.** `goods.json:184-195`
declara `coal` com `kind: "raw"` e `tier: "raw"`; `kPrimaries`
(`ai_templates.cpp:54`) lista `coal` como primário; mas `recipes.json`
tem a receita `charcoal` (índice 36, `wood → coal`, yield 1,0) e o
fechamento do seed decide "é raiz?" por `first_recipe(product) >= 0`
(`goods_seed.cpp:583-587`). Resultado: **coal nunca entra na tabela de
raízes da leva A**; ele é fechado como `charcoal` (planta que consome
madeira), e `wood` tem 33,9% de cobertura. O carvão é o insumo comum que
liga carro, aço, ferramentas e a rota química — e é o de pior cobertura
do run (0,096%). Isso não é calibração: é uma **divergência entre
`goods.json` e `recipes.json`** resolvida silenciosamente pelo seed.

#### 17.14.7 Correções candidatas derivadas (sem calibrar), rankeadas

Nenhuma foi implementada. "Sem número novo" = usa campo/constante que já
existe; "sem calibrar" = não ajusta contra o alvo do gate.

| # | correção | princípio derivado | ponto de código | efeito | teste que prova |
|---:|---|---|---|---|---|
| 1 | **C-IDLE-STOCK** | ociosidade só quando **não há venda** e o estoque está no/alvo, não quando a planta vende do estoque | `industry_investment.cpp:313-329`; `investment_industry.h:87-89` | impede a hibernação falsa das minas que estão destocando; mantém a raiz viva para religar | `test_investment_industry.cpp`: mina com `sold_prev>0`, `stock>5×sold_prev`, `utilization=0` por 30 d → `idle_days` fica 0 (sem `mothball`) |
| 2 | **C-DERIVED-DEMAND** | contrato de fluxo (princípio do C-MATCH): a raiz vê a demanda **downstream** da BOM, não só o `sold_prev` local | `production.cpp:273-342`; `goods_demand.h`; `recipes` | o alvo do intermediário/raiz soma a necessidade transitiva de `goods_demand_prev`; para de produzir zero com demanda final positiva | teste de cadeia de 3 níveis: final com demanda >0, intermediário com `sold_prev=0` → raiz produz >0 |
| 3 | **C-COAL-ROOT** | classificar raiz por **`kind/tier` declarado**, não por "não tem receita" | `goods_seed.cpp:583-587`; `goods.json:184-195`; `recipes.json` (charcoal) | carvão volta a ser raiz (mina) **ou** `charcoal` deixa de esconder a raiz; aço/química recebem carvão local | teste de seed: `coal` (`kind=raw`) gera linha de raiz/mina ou planta `charcoal` com raiz `wood` declarada; sem isso, `root_imported_t` de carvão não pode ser 100% |
| 4 | **C-TRADE-COVERAGE** | intermediário fabricado com cobertura <0,5 é **ausência declarada**, não zero silencioso; ou se co-localiza, ou se torna comerciável | `world_state.h:1035-1036`; `trade.cpp:3179-3199`; seed §17.2 | chips/pneus/microchips/borracha/containers deixam de sumir sem diagnóstico; a planta declara `input_unavailable` em vez de produzir 0 | teste de cidade sem insumo local e cobertura 0 → `input_unavailable` publicado; `goods_diag` mostra o motivo |
| 5 | **C-ROOT-STOCK** | a raiz primária não deve produzir capacidade cheia quando o estoque de abertura já cobre o alvo | `production.cpp:314-336` (ramo primário) | elimina o pico artificial de estoque que depois zera a produção por 30 d; sem número novo (usa `bootstrap_floor`/`inventory_cover_days`) | teste: mina com 10 d de estoque e `sold_prev=0` produz o alvo, não `effective_capacity` |
| 6 | **C-REOPEN** | hibernação reversível: raiz que é ancestral de produto com `shortage>0` reabre pelo sinal **downstream**, não só pelo preço próprio | `crisis.cpp:1421-1438`; `industry_investment.cpp:478-505` | `reopens=0` deixa de ser permanente; a cadeia pode voltar quando o insumo reaparece | teste: raiz hibernada + `market.shortage>0` a jusante → reabre em `reopen_signal_days` |
| 7 | **C-INPUT-EFFECTIVE** | planta sem venda não deve **esconder** a demanda de insumo (`desired` cheio, `effective` zero — D-091) | `production.cpp:423-432`, `489-493` | o fornecedor e o preço passam a ver a demanda real da planta parada; evita o "desired fantasma" e o preço morto | teste: planta com `sold_prev=0` e insumo necessário → `effective > 0` (ou `effective` marcado como "não vendável", não zero) |

**Ranking, em uma linha.** 1 e 2 atacam a **hibernação falsa e o sinal da
raiz** (menor mudança, maior reversibilidade); 3 e 4 atacam o **insumo que
realmente falta** (carvão e intermediários fabricados), que é a causa da
primeira onda; 5 e 6 são defesa em profundidade (não criar o estoque e
não tornar a parada permanente); 7 é a correção de medição do D-091, que
hoje mascara a demanda.

**O que NÃO fazer (porque é sintoma, não causa).** Não subir
`kProductionMarginFloor` (não se aplica à mina); não baixar
`kIndustryInvestmentIdleDays` (só adia a morte); não mexer no preço do
minério (não entra no alvo); não aumentar `mothball_days` da D-126 (o
caminho nem é usado com B2).

#### 17.14.8 O que re-baselina e o que falta para fechar

**Re-baselina.** Qualquer uma das correções 1-7 muda o pin de 90 d; o
artefato de comparação é este `goods_combo4_on90`
(`trajectory_sha256=974e8e58…`). A ordem de implementação recomendada é
1 → 2 → 3 → 4 (menor risco primeiro; 3 é o de maior alcance por ser
fonte de verdade).

**Séries ausentes que decidiriam o resto (não foram coletadas porque o
briefing proíbe rodada):**

- `--goods-diag=coal,chips,microchips,tires,rubber,steel,chemicals,oil`
  por dia — hoje o raw só tem os 16 finais.
- dia/produto/cidade de cada `mothball` e o `idle_days` no dia anterior.
- por prédio: `workers`, `jobs`, `utilization`, `stock_before`,
  `sold_prev`, `target` em d22-27.
- denominador de minas por produto (o raw não diz quantas existiam).
- decomposição do `unserved` de carvão (construção/usinas vs bens) — o
  valor de 707.745,6 t/30 d é real, mas o raw não o abre por comprador.

**Veredito.** O colapso d23-27 **não** é "as minas hibernaram e a cadeia
morreu de fome": é **estoque de abertura de 10 d por camada + intermediário
fabricado sem comércio (carvão 0,096%, chips 0,007%, pneus 0,057%)**; a
hibernação das minas vem depois (d31+), é **causada** pelo alvo de estoque
que zera a produção enquanto a mina vende, e é **permanente** porque
`reopens=0`. A cadeia causal do briefing está invertida na primeira onda
e confirmada como **segundo golpe** na segunda.

#### 17.14.9 Leva 1 implementada (5 candidatas): hibernação 0 no d10 e o carvão que o dado não cobre

**Escopo.** Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`,
HEAD `8a4b68b3` + `b64b3ed3` (núcleo + sonda). Tudo atrás de `day0_goods`
(OFF byte-idêntico). As candidatas mecânicas **1, 3, 5, 4 e 7** do §17.14.7
foram implementadas; 2 e 6 seguem em desenho.

| # | candidata | o que mudou |
|---:|---|---|
| 1 | C-IDLE-STOCK | mina que vende do estoque (`sold_prev>0` e estoque acima do alvo) não acumula `idle_days` nem hiberna |
| 3 | C-COAL-ROOT | raiz é o `kind=raw` do `goods.json`, não "produto sem receita"; `coal` volta a ser raiz e não vira planta de `charcoal` |
| 5 | C-ROOT-STOCK | raiz primária sem venda repõe o estoque-alvo (`inventory_cover_days`/`inventory_recovery`), não a capacidade cheia |
| 4 | C-TRADE-COVERAGE | insumo curto com cobertura mundial de 30 d < 0,5 publica `input_unavailable` (produto, dia e tonelada) em vez de zero silencioso |
| 7 | C-INPUT-EFFECTIVE | planta sem venda publica o `effective` do insumo (o D-091 deixa de esconder a demanda com o combo ON) |

**Testes.** `test_goods_indfix.cpp` (5 casos, 43 asserções) + `sim_unit_tests`
**463/463 casos, 21.404 asserções, exit 0**.

**Pins byte a byte (`G:/opengs_tmp/r6/indfix_*`, guarda 6 GB).** OFF 10 d
`trajectory=b0d2a9c5…` **idêntico** ao pin do flip (drift −0,003692, comida
v2 0/179); legado 10 d `d5365133…` (drift −0,003502); RT OFF 31=30+1 save
`7f53cd2e…`/status `634fabfe…` (0 diffs, 41,63 MB); RT ON 2 d save
`b2dc3efe…`/status `b6557a24…` (0 diffs, 100,45 MB, bloco
`investment_industry` 8.777.848 bytes / 42.723 plantas).

**Sonda ON 10 d** (`indfix_on10.*`; combo + `--day0-goods=1
--investment-industry=1 --ports-day0=1 --port-budget=1`, `threads=1`,
trajectory `bf8e46cb…`, wall 89,9 s, pico 1,86 GB): soma dos 16 finais
**ΣO/ΣC = 71,25%** (baseline B2 no mesmo combo 66,31%; média simples 80,63%),
**hibernações 0**, comida v2 **0/179** (média 0,9999998), `input_unavailable`
= **coal em 80 plantas** (único insumo), drift −0,004223 (máx. diário
0,004355), 0 falências, 0 violações, 0 dias travados.

**Achado do carvão (lacuna de DADO declarada para a leva futura).** O dado do
mundo tem **849 cidades** e **58 depósitos de carvão em 15 nações**; a
atribuição A1 leva cada jazida à cidade mais próxima da nação, mas o seed
pós-fix ainda entrega só ~2.255 t/dia de carvão nacional contra a demanda
(cobertura mundial 0,006%; `coal` aberto na lista de cobertura <0,50 como
0,000). 80 plantas declaram o insumo faltando. **Não se inventou depósito nem
constante**: a cobertura de carvão por cidade/importação é desenho de dado e
vai para a leva futura; o fix desta leva só faz a falta ser **declarada**, não
silenciosa.

**Gate ON 90 d (fechado em 07/12/2026, `goods_combo5_on90`; trajetória
`2bb4685d…`; raw de 177,6 MB, pico 3,28 GB, gate exit 0 e pós-resumo exit 1
porque o veredito é não desbloqueado — o JSON do resumo foi gravado).** ΣO/ΣC **d10 =
71,25% → d90 = 20,89%** (razão **0,293**); **539 raízes hibernadas** de 563
no total (fosfato 255, ferro 110, urânio 60, tungstênio 35, chumbo 33, cobre
25, enxofre 14, ouro 4, carvão 1, bauxita 1, terras raras 1). O critério do
flip (d90 ≥ 50% **ou** d90/d10 ≥ 0,8; raízes ≤ 2) **NÃO foi atendido**. Os
quatro finais vigiados continuam vivos, mas abaixo de 15% no d90: **car
4,74%, computer 4,52%, phone 8,42%, medicine 11,43%**. Comida v2 **20/179**
(≤ 21, ok; média 0,9544, mediana 1,0), conservação ok (drift −0,002313, máx.
diário 0,004661, 0 falências, 0 violações, 0 travados), ILO **169/172**
dentro de ±2 p.p. (CZE +2,23, KNA +2,04 e TJK +2,00 na linha). O
`input_unavailable` do d90 abre **12.517 plantas** (chemicals 2.348,
microchips 1.524, steel_sheet 1.397, steel 1.354, oil 1.721, chips 1.002,
coal 945, aluminium_ingot 431, containers 461, diamond 642, engine 340,
rubber 352). **Veredito: o flip da indústria continua BLOQUEADO.** A leva 1
resolveu o d10 (71,25%, hibernação 0) mas não o horizonte — a segunda onda
d23-90 continua, agora com a falta **declarada** (`input_unavailable`) em vez
de silenciosa. Nenhum flip/merge/push; a próxima leva ataca as raízes
hibernadas e a cobertura de insumo no horizonte.

#### 17.14.10 Leva 2 implementada (candidatas 2 e 6): demanda derivada da BOM e reabertura downstream

**Escopo.** Worktree `G:/opengs-wt-r6`, branch `rework/r6-trabalho`, HEAD
`6da4728f` (árvore idêntica ao `4b2c936d` do log do gate 90 d; o amend foi só de mensagem). As candidatas **2 (C-DERIVED-DEMAND)** e **6
(C-REOPEN)** do §17.14.7, todas atrás de `day0_goods` (OFF byte-idêntico).
Nenhum número calibrado: só campos e constantes já existentes, mais o teto de
profundidade declarado `kDerivedDemandDepth = 12` (o mesmo do seed).

**Fórmula final (C-DERIVED-DEMAND).** Por nação `N`, com os finais `f` e a
composição da BOM da primeira receita de cada produto (a mesma de
`goods_seed::first_recipe`, que a fechadura do dia 0 usa):

```text
realização_N = min(1, Σ_f sold_prev_f / Σ_f demanda_financiada_f)
need_N[f]    = demanda_financiada_f × realização_N        (goods_demand_prev)
need_N[p]    = Σ_arestas [ need_N[output] × qty(p) / yield ]   (até 12 níveis)
alvo_N[p]    = need_N[p] + (need_N[p] × cover − stock_N[p]) × recovery
alvo_planta  = min(alvo_N[p] × share_capacidade, capacidade_efetiva)
alvo         = max(alvo da venda local, alvo_planta)
```

- `demanda_financiada` é o `goods_demand_prev` do G4 (o `effective` do consumo
  do dia anterior), nunca o desejo latente.
- `realização` é a fração da demanda financiada dos finais que o mercado
  **realizou** ontem (vendas do dia anterior ÷ demanda financiada). Sem venda
  final não há necessidade derivada: não se produz para o que ninguém absorve.
- A propagação **para na raiz declarada** (`kind=raw`, o mesmo
  `goods_seed::declared_root`): `coal` não desce para `charcoal`; a demanda da
  raiz é o fim da cadeia.
- O estoque/capacidade usados são NACIONAIS (o varejo é nacional, G4); o alvo
  derivado só substitui o local quando é **maior** (o caminho com venda não
  regride). Diagnóstico runtime: `industry_diag_derived_demand` (plant-days).

**Fórmula final (C-REOPEN).** Sinal downstream do dia, por nação × produto,
reconstruído uma vez por dia na contabilidade (depois de preços e produção):

```text
sinal[q] = (desired[q] − demand[q] > 0)              (shortage do dia)
         | (planta ativa publicou input_unavailable = q)
sinal[p] = sinal[q] para toda aresta p→q da BOM      (transitivo, até fixpoint)
```

- `desired − demand` é a MESMA conta de `prices.cpp`; `market.shortage` é
  zerado no início do dia e não serve na contabilidade.
- A hibernada pelo b2 acumula `reopen_signal_days` a cada dia com sinal do seu
  produto; no fechamento mensal reabre se o relógio ≥ `crisis.reopen_signal_days`
  (10 d) e o dono paga o C6. `reopens=0` deixa de ser permanente.
- O caminho de preço próprio do `crisis.cpp` fica intocado (é pulado com a
  sub-chave industrial ON); o sinal downstream usa o mesmo relógio.

**Testes.** `test_goods_indfix2.cpp` (3 casos, 26 asserções): cadeia de 3
níveis com venda local zero e demanda final financiada (iron 80 → steel 80 →
car 80; mina com estoque acima do alvo produz); 31 d de downstream parado sem
hibernar a raiz (e o controle sem demanda final hibernando em 30 d); hibernada
reabrindo pelo shortage de `chip` a jusante (propagado pela BOM até `oil`) e
OFF mantendo a hibernação. Suíte `sim_unit_tests` **466/466 casos, 21.430
asserções, exit 0**.

**Pins byte a byte (`G:/opengs_tmp/r6`, guarda 6 GB).**
- OFF 10 d `r6b_pin_default10.out`: `trajectory=b0d2a9c5…` **idêntico**
  (drift −0,003692, comida v2 0/179).
- Legado 10 d `r6b_pin_legacy10.out`: `trajectory=d5365133…` **idêntico**
  (drift −0,003502).
- RT OFF 31=30+1 `r6b_rt_off31.out`: save `7f53cd2e…`/status
  `634fabfe…` **idênticos** (0 diffs, 41,63 MB).
- RT ON 2 d `r6b_rt_on2.out`: **0 diffs** (save `b7724054…`/status
  `8869608c…`, 101,08 MB; bloco `investment_industry` 8.805.902 bytes /
  42.512 plantas). O mundo ON muda por desenho; o que se exige é o roundtrip.

**Sonda ON 10 d** (`combo6_on10.*`; combo completo + `--day0-goods=1`,
`threads=1`, trajectory `6d642758…`, exit 0). Soma dos 16 finais **ΣO/ΣC =
72,78%** (leva 1 71,25%; baseline B2 66,31%; média simples 81,56%),
**hibernações 0**, comida v2 **0/179**, drift −0,004224, 0 falências, 0
violações, 0 dias travados. `input_unavailable` = **coal em 834 plantas**
(leva 1: 80): a demanda derivada eleva o `desired_output` e, com ela, a falta
DECLARADA do carvão — a lacuna de DADO do §17.14.9 permanece (o carvão continua
sem cobertura; nada foi inventado). `clothes` 53,63% (leva 1 51,52%), sem
regressão.

**Gate ON 90 d.** Lançado DESANEXADO sob `run_locked.ps1` (guarda de 6 GB),
wrapper PID **24116**, `goods_combo6_on90` (raw `177,5 MB`, args do combo5);
resultado fechado no §17.14.11.

#### 17.14.11 Gate ON 90 d da leva 2: **reabertura acontece, horizonte NÃO melhora**

**Artefato.** `G:/opengs_tmp/r6/goods_combo6_on90_raw.json` (177.552.211 bytes;
90 d; `trajectory_sha256=0099cd79c6d059af…`; mesmos args do combo5 + leva 2;
`threads=1`), gate exit 0, pós-resumo exit 1 porque o veredito é não
desbloqueado (o JSON foi gravado). Wrapper PID **24116**, wall 20 min 55 s,
pico **3,19 GB** (guarda 6 GB).

| métrica | leva 1 (`2bb4685d`) | leva 2 (`0099cd79`) | critério |
|---|---:|---:|---|
| ΣO/ΣC d10 | 71,25% | 72,78% | — |
| ΣO/ΣC d90 | **20,89%** | **20,02%** | ≥50% ou razão ≥0,8 |
| razão d90/d10 | 0,293 | **0,275** | ≥0,8 |
| hibernações (`crisis.mothballs`) | 1.233 | **510** | — |
| reaberturas (`crisis.reopens`) | **0** | **47** | — |
| raízes hibernadas (tabela) | 539 | **439** | ≤2 |
| `input_unavailable` d90 (plantas) | 12.517 | **14.082** | declarado |
| comida v2 abaixo do portão | 20/179 | 21/179 | ≤21 |
| ILO 169/172 / conservação | ok | ok (drift −0,002269, máx. 0,004655, 0 falências, 0 violações, 0 travados) | — |

**Finais vigiados no d90 (todos vivos, todos no piso):** car **8,29%**
(leva 1 4,74%), computer **7,60%** (4,52%), phone **13,86%** (8,42%), medicine
**9,24%** (11,43%). `clothes` **80,43%** e `furniture` **54,11%** seguem as
cadeias curtas vivas; `jewelry` 3,34%, `gasoline` 11,60%, `antibiotics` no
piso.

**Leitura honesta.** A **C-REOPEN funciona**: 47 reaberturas contra 0, e as
raízes hibernadas caem de 539 para 439 (fosfato 252, urânio 60, ferro 59,
chumbo 32, cobre 17, tungstênio 11, enxofre 6, ouro 1, gás 1). A
**C-DERIVED-DEMAND não move o horizonte**: o d90 fica em 20,02% (leva 1
20,89%), a razão cai de 0,293 para 0,275, e o `input_unavailable` **cresce**
para 14.082 plantas (chemicals 2.437, oil 1.988, steel 1.866, steel_sheet
1.747, microchips 1.438, coal 1.256, chips 1.082, diamond 884, aluminium_ingot
485, rubber 458, containers 441). O critério do flip **NÃO foi atendido**.
O critério de hibernação foi re-escrito no §17.16.3: conta só raízes **com
demanda downstream alcançável** (urânio sem consumidor fica fora, declarado).

**Hipótese (o que o número sugere, não calibrado).** A necessidade derivada
eleva o alvo da raiz/intermediário e, com ele, o `desired` de insumo — mas o
gargalo do d90 continua sendo o **intermediário fabricado sem comércio**
(cobertura de 30 d ~0,007%-13,8%, §17.14.6): a planta a jusante não consegue
comprar chips/microchips/steel_sheet mesmo com o alvo correto, então o
`input_unavailable` declarado aumenta em vez de cair. Além disso a `realização`
do downstream cai junto com as vendas finais (sold/oferta > 1 é queima de
estoque), então a necessidade derivada encolhe exatamente quando o colapso
aperta. A leva seguinte é a **cobertura de comércio dos intermediários
(candidata 4 no nível de dado) e a cobertura de carvão (§17.14.9)** — não o
alvo de produção, que agora está correto e mensurável. Nenhum flip/merge/push;
`project.godot`, `decisions.json` e `data/definitions/` intocados.

### 17.15 Leva 3a — por que os INTERMEDIÁRIOS não circulam no comércio (diagnóstico, 2026-12-07) — status: DIAGNÓSTICO, nada implementado

**Escopo e artefatos.** Worktree `G:/projetos/opengs-wt-r6`, branch
`rework/r6-trabalho`, HEAD `748e9eb4`. **Nenhuma rodada nova.** Lido:
`G:/opengs_tmp/r6/goods_combo6_on90_raw.json` (177.552.211 B; 90 d;
`trajectory_sha256=0099cd79…`; args do combo6 = combo + `--day0-goods=1
--ports-day0=1 --port-budget=1` + leva 1/2) e `combo6_on10_raw.json`. Para
separar o efeito das levas, os raws anteriores **já gravados**:
`goods_combo5_on90_raw.json` (leva 1, `2bb4685d…`) e
`goods_combo4_on90_raw.json` (baseline pré-leva 1, `974e8e58…`). Código lido:
`trade.cpp`, `logistics.cpp`, `production.cpp`, `goods_seed.cpp`,
`sim_day.cpp`, `world_state.h`. O dado de depósitos lido:
`data/definitions/natural/deposits.json`. Nada foi inventado: onde o raw não
publica, esta seção diz que não publica.

**Correção de premissa (importante).** A faixa "0,007%–13,8%" do §17.14.6 é a
do **combo4**, anterior à leva 1. No combo6 (leva 2) a cobertura de 30 d já é
outra: `tires` **99,98%**, `iron` 100%, `fabric` 99,91%,
`electronic_components` 99,25%, `precision_tools` 99,25% — as cadeias curtas
voltaram. O grupo que continua no chão é **chips, microchips, steel,
steel_sheet, chemicals, rubber, containers, oil e coal**. O diagnóstico abaixo
usa os números do combo6; os do combo4/5 aparecem só como antes/depois.

#### 17.15.1 Pergunta 1 — os intermediários ENTRAM nas camadas? **Sim. Não há exclusão estrutural por produto.**

As três camadas iteram **todos** os produtos e pulam **só a cesta alimentar**
(`food_calories(product) > 0`). Não existe lista de "finais + comida + raízes"
em lugar nenhum do caminho:

| camada | laço de produtos | filtro |
|---|---|---|
| nacional | `trade.cpp:2174-2177` | só `food_calories > 0` |
| mundial | `trade.cpp:2421-2424` | só `food_calories > 0` |
| bens (legado/varejo) | `trade.cpp:1421-1425` | só `food_calories > 0` |
| arbitragem (R4b-1) | `trade.cpp:3156-3162` | só `food_calories > 0` |

A demanda de insumo também é de produto: `city_input_demand()` (`trade.cpp:69-107`)
soma `capacidade × input_qty / yield` de **toda** receita ativa — chips, steel,
chemicals, tires e coal incluídos. O vendedor é `stock − daily > 0` com
`market.price > 0` (`trade.cpp:2197-2201` nacional; `2442-2445` mundial;
`1451-1454` bens). Ou seja: **o intermediário entra como comprador e como
vendedor**. O que mede "cobertura" é outra coisa:

- `world_state.h:1035-1036`: `coverage = volume / (volume + unserved)`, e
  `volume` só é escrito quando um embarque **internacional executa**
  (`world_price.note(...)` em `trade.cpp:2853`);
- `unserved` só é escrito quando o comprador tem **vendedor estrangeiro**
  mas a escada de ofertas sai vazia (`trade.cpp:2501-2507`).

Logo "cobertura 0,006%" **não é** "produto fora da camada"; é "quase nada
executou **internacionalmente** na janela". A prova de que o produto circula
está nos **totais de 90 d** (tabela do §17.15.2): chips movimentaram **145,8 t**
(77,6 nacionais + 68,2 importadas), steel **1.807 t**, steel_sheet **1.298 t**.
O problema não é a lista de produtos; é **quanto** e **quando**.

#### 17.15.2 Pergunta 2 — se entram, por que não casam? (demanda postada × casada)

**Camada, dia a dia (d30/d60/d90; toneladas, todos os não-alimentos).** As
notas `national_demand`/`world_demand` são o que a camada **postou**; `*_matched`
o que **liquidou**; `world_unserved` só o caso "vendedor estrangeiro existe,
rota não fecha":

| dia | nacional postou | casou | % | mundial postou | casou | % | mundial não atendido |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 353.289 | 32.665,5 | 9,25% | 410.785 | 5.397,06 | 1,31% | 248.048 |
| 30 | 460.520 | 30.228,1 | 6,56% | 557.999 | 23.438,0 | 4,20% | 112.790 |
| 60 | 491.405 | 17.961,2 | 3,66% | 715.333 | 10.851,4 | 1,52% | 17.428,3 |
| 90 | 581.503 | 11.472,7 | 1,97% | 494.236 | 13.091,7 | 2,65% | 331.148 |

**A demanda É postada** (581,5 kt nacional + 494,2 kt mundial no d90) e o
casamento é **2–4%**. Não é "o comprador não aparece": a camada monta o pedido
a partir da capacidade das plantas (`city_input_demand`) e a arbitragem usa
`market.effective − market.demand` (`trade.cpp:3179-3184`), que com o combo
`day0_goods` deixou de esconder a planta parada (`production.cpp:609-611` e
`695-697`, C-INPUT-EFFECTIVE). **É a oferta que é minúscula**: o vendedor só
oferece `stock − daily` e o matching é `min(pedido, vendável)` — não há lote
fixo, não há preço como filtro (as duas camadas só exigem `price > 0`; nas
categorias que colapsam o preço está **acima** da base, §17.12.6).

**Por intermediário (janela de 30 d que o raw publica = d61–d90; totais de 90 d;
saldo nacional no topo do d90):**

| intermediário | cobertura 30 d | casado 30 d (t) | não atendido 30 d (t) | nacional 90 d (t) | importado 90 d (t) | saldo nac. d90 (t) |
|---|---:|---:|---:|---:|---:|---:|
| **chips** | 0,000071% | 3,84e-5 | 53,86 | 77,59 | 68,19 | −0,84 |
| **microchips** | 0,0099% | 0,0053 | 53,97 | 89,61 | 54,65 | −0,20 |
| **steel** | 0,00054% | 0,0026 | 481,72 | 1.188,48 | 618,76 | −298,33 |
| **steel_sheet** | 1,80% | 4,72 | 257,57 | 912,25 | 386,16 | −240,83 |
| **chemicals** | 4,87% | 9.727,69 | 190.100 | 182.176 | 116.657 | −60.882,3 |
| **rubber** | 1,05% | 0,742 | 69,80 | 134,63 | 73,60 | −38,91 |
| **containers** | 4,57% | 103,69 | 2.165,92 | 8.404,46 | 9.192,40 | −11.087,9 |
| **coal** | 0,0066% | 450,64 | 6.812.750 | 9.245,56 | 4.959,69 | −249.258 |
| **oil** | 9,33% | 29.893,2 | 290.413 | 347.964 | 251.352 | −114.073 |
| fabric | 99,91% | 17.827 | 15,88 | 79.507,8 | 36.304,2 | −3.993,53 |
| electronic_components | 99,25% | 208,63 | 1,575 | 1.553,77 | 827,51 | −281,44 |
| precision_tools | 99,25% | 18,23 | 0,138 | 277,99 | 105,76 | −52,22 |
| tires | 99,98% | 299,09 | 0,051 | 692,47 | 483,13 | −0,17 |
| iron | 100% | 81,67 | 0 | 486,68 | 240,85 | +13.298,7 |

**Leitura.** (a) os intermediários **circulam** — os totais de 90 d mostram
38–52% do volume indo por importação (chips 47%, steel 34%, containers 52%);
(b) o que colapsa é o **fim do horizonte**, e o grupo que sobra tem
`saldo nacional` negativo **grande** (coal −249 kt, oil −114 kt, chemicals
−61 kt, containers −11 kt) — a demanda existe e a oferta doméstica não cobre;
(c) `input_unavailable` por produto no d90 (14.082 plantas) é dominado por
**chemicals 2.437, oil 1.988, steel 1.866, steel_sheet 1.747, microchips 1.438,
coal 1.256, chips 1.082**, diamond 884, aluminium_ingot 485, rubber 458,
containers 441. São **os próprios produtores de intermediário** que estão
parados por insumo — o intermediário não sobra para vender.

**Os cinco mecanismos que reduzem o casamento (código):**

1. **Oferta = excedente, não produção** (`trade.cpp:2197`/`2442`/`1453`): o
   vendedor oferece `stock − daily`; se o produtor está sem insumo, não há
   `stock` e não há oferta. É a causa dominante do grupo chips/steel/chemicals.
2. **Caixa do comprador** (`cap_by_payable = true`, `trade.cpp:2161`/`2409`;
   corte em `2728-2737`): a planta paga do caixa privado da cidade; não é o
   caso agregado (firmas 46.640/46.731 líquidas no d90), mas morde nas cidades
   pobres.
3. **Teto por habitante** (`check_capacity`, `trade.cpp:2702-2714`;
   `kTradeCapacityPerCapita = 0,001`, `sim_constants.h:974`): 1 kg/hab/dia de
   **importação total** (comida + bens + insumo). É físico e pequeno para
   chips, mas comida e varejo o consomem antes.
4. **Teto de embarques = frota** (`fleet_iteration_guard`,
   `logistics.cpp:264-279`), consumido em **ordem de fase** (nacional → mundial
   → comida → bens → arbitragem; `sim_day.cpp:107-114` e `162`;
   `trade.cpp:2088-2090`, `2334-2336`, `1411-1412`, `3078-3079`). O total de
   lotes/dia **platô** em ~29 k desde o d30 (tabela abaixo) e a **arbitragem —
   a única camada que enxerga a demanda financiada da planta — roda por
   último** e come as sobras. O raw **não publica a frota**, então o número do
   teto não é medível aqui; o platô é o indício.

5. **Reserva de comida no cais** (`ensure_port_food_reserve`,
   `logistics.cpp:289-379`): reserva `import_ge + sellable_ge` por porto — a
   **necessidade e a sobra** de comida — e, com `respect_food_reserve`
   (`trade.cpp:2168`/`2416`), as camadas nacional/mundial só veem
   `resto − reserva`. No d90: **4.271.955,77 t/dia reservadas**, 43 portos a
   ≥90%, **62 nações** agregadas saturadas e **1.951.184 t bloqueadas** no run
   (`port_budget.blocked_by_nation`; VEN 476.180, USA 180.108, CUB 159.805,
   BRA 147.976). O porto **global** não é o gargalo (capacidade 18,98 Mt/dia,
   uso 128.069 t/dia = 0,675%; `run_realized_over_capacity` 0,47%), mas em
   portos individuais a reserva de comida zera a janela do insumo.

| dia | nacional | mundial | comida | bens | soma | arbitragem | total |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 30 | 12.666 | 9.412 | 202 | 4.093 | 26.373 | 3.083 | 29.456 |
| 60 | 11.818 | 9.378 | 386 | 3.481 | 25.063 | 3.177 | 28.240 |
| 90 | 11.746 | 10.292 | 515 | 3.578 | 26.131 | 2.803 | 28.934 |

**Resposta curta à pergunta 2.** Não é preço, não é lote e a planta **posta**
demanda. É **oferta**: o intermediário não sobra porque o produtor dele também
está sem insumo; e o que sobra perde a corrida para comida/bens/arbitragem no
teto de frota e, em 43 portos, para a reserva de comida no cais.

#### 17.15.3 Pergunta 3 — o carvão à parte: o comércio funciona? Precisa de depósito novo?

**O carvão entra nas camadas** (é `kind=raw` desde a leva 1, C-COAL-ROOT:
`goods_seed.cpp:38-51` e `615-620`; `recipes.json` tem `chemicals_c` e `steel`
consumindo coal). E ele **anda**, mas como fio, não como solução:

- totais de 90 d: **9.245,56 t** nacionais + **4.959,69 t** importadas;
- janela de 30 d (d61–90): **450,64 t casadas** contra **6.812.750 t não
  atendidas** (cobertura **0,0066%**);
- saldo nacional no topo do d90: **−249.258 t**;
- demanda implícita ≈ **227 kt/dia**; oferta que o mundo casa ≈ **15 t/dia** —
  ~15 mil vezes (quatro ordens de grandeza) de diferença.

**O dado de depósito NÃO falta — mas o teto de EXTRAÇÃO não vem do depósito.**
`data/definitions/natural/deposits.json` tem **58 depósitos de carvão em 15
nações** (USA 27, CHN 12, MEX 4, RUS/IND/AUS 2, mais 9 países com 1), com
`max_rate_kt_day` somando **64.788,6 kt/dia** (64,8 Mt/dia) e `recoverable_kt`
**591,2 Gt**. Só que a capacidade da mina **não lê esse teto**:
`resolve_initial_mines` (`geography_service.gd:931-992`) cria uma mina por
(cidade, mineral) da atribuição A1 e usa:

- a produção real de 2024 **como participação por país**, quando o par está em
  `extraction_2025.json` (`capacity = seed / eficiência`);
- sem o par, `clamp(reserve_kt×1000/(25×365)×1,2, 2, 10)` — **teto duro de
  10 t/dia por mina** (`geography_service.gd:980-982`).

E o próprio `extraction_2025.json` declara
`world_targets_t_day.coal = 258,5 t/dia`; o `_meta.method`/`scale_basis` diz
que o alvo é o **sold/dia do baseline `090dbd1` no dia 365**, não a BOM do G4.
As 24 cidades com carvão somam **236,8 t/dia** (CHN 133,5; IND 25,7; IDN 24,3;
AUS 16,8; USA 15,2; RUS 13,1; …). A produção real de 2024 (9,03 Gt/ano) entra
só como **share**, não como tonelada; o `max_rate_kt_day` do depósito
(64,8 Mt/dia) **não é lido**.

**Quanto do `input_unavailable` de carvão se resolve por comércio?** Praticamente
nada. As plantas com carvão faltando foram **834 no d10**, **945 no d90 da
leva 1** e **1.256 no d90 da leva 2**. Com o casamento em ~15 t/dia contra
~227 kt/dia de demanda, **o comércio não fecha a lacuna** — ele move o pouco
que já foi extraído. E o teto de extração do jogo (**258,5 t/dia** no
`extraction_2025.json`; a sonda da leva 1 mediu ~2,25 kt/dia de carvão nacional
somando as linhas de raiz do `goods_seed`) é ~0,1–1% da demanda da BOM; nem o
depósito nem o comércio resolvem enquanto esse alvo não for reconciliado. A correção é de **dado** (o `world_targets_t_day` do carvão,
e por tabela do óleo — 2.616,5 t/dia contra déficit de 114 kt/dia), lendo o
`max_rate_kt_day` do depósito como teto físico — **não é depósito novo** e
**não é trade**. Ressalva honesta: as linhas de `deposits.json` trazem
`territory`/`owner`, **não cidade**; a ponte é a atribuição A1. Se a A1 erra o
par, aí sim há trabalho de **atribuição**, não de inventar jazida. O raw **não
publica extração por cidade**, então não é possível separar "atribuição
errada" de "alvo de extração baixo" só com ele.

#### 17.15.4 Correções candidatas, rankeadas (sem calibrar)

Nenhuma implementada. "Existe" = reusa campo/constante/rota que já está no
código; "nasce" = peça nova. Nenhuma usa número calibrado contra o gate.

| # | candidata | princípio derivado | ponto de código | existe × nasce | efeito esperado | teste que prova |
|---:|---|---|---|---|---|---|
| **1** | **C-COAL-SCALE** — reconciliar o **alvo de extração** (`world_targets_t_day`) com a **BOM do G4** e ler `max_rate_kt_day`/`recoverable_kt` do depósito como teto físico (hoje o alvo do carvão é o sold/dia do baseline `090dbd1` = **258,5 t/dia**; a BOM pede ~227 kt/dia) | o teto de uma mina é o depósito declarado, e a produção do jogo deve cobrir a BOM, não o mercado de um baseline antigo | `geography_service.gd:931-992` (capacidade e clamp 2..10 t/dia); `extraction_2025.json` (`_meta.world_targets_t_day`); `deposits.json` | **existe**: mina-por-depósito, seed de extração e o campo `max_rate_kt_day`; **nasce**: o alvo derivado da BOM e o teto lido do depósito | carvão sai de **0,26 kt/dia** para a demanda da BOM; destrava steel/steel_sheet/chemicals; número derivado da BOM + depósito, não calibrado | seed: mina de carvão com depósito conhecido tem capacidade ≥ necessidade da BOM (limitada por `max_rate`); `world_targets_t_day.coal` deixa de ser o sold do baseline |
| **2** | **C-INPUT-PORT-RESERVE** — reservar no cais só a **necessidade** de comida (`import_ge`), não `import_ge + sellable_ge` | a reserva existe para não deixar a cidade sem comida; a **sobra** exportável não precisa ser reservada | `logistics.cpp:353-372`; `respect_food_reserve` `trade.cpp:2168/2416` | **existe**: é a fórmula atual com **um termo** trocado | libera ~4,27 Mt/dia e ~1,95 Mt bloqueadas/run; desafoga os 43 portos e os intermediários que passam por eles | porto com sobra de comida e insumo esperando: `port_remaining_tons(reserve=true) > 0`; comida v2 não regride |
| **3** | **C-B2B-CHANNEL** — a planta compra insumo **como a família compra final no G4**: `goods_demand_prev` do insumo entra no comprador de varejo (ou fatia reservada do teto de frota para a arbitragem/insumo) | contrato de fluxo: comprador-planta com demanda financiada é comprador de primeira classe, não sobra de fase | `trade.cpp:1334-1347` (retail G4) + `trade.cpp:3179-3184` (arbitragem já lê `effective`); reserva à la `ensure_shipment_plan` | **existe**: o comprador de varejo e a reserva de comida são as duas peças; falta ligar | a planta entra na fila antes do teto acabar; arbitragem deixa de ser a última da fila | planta com `sold_prev=0`, demanda financiada e vendedor externo recebe embarque mesmo com comida/bens no dia |
| **4** | **C-DERIVED-PRIORITY** — ordenar o laço de produtos pela **necessidade derivada** (`need_N[p]` do §17.14.10), não pelo índice do catálogo | o teto escasso deve ir para o elo que trava a cadeia, não para o produto de menor índice | `trade.cpp:2174`/`2421`/`1421`; `production.cpp` C-DERIVED-DEMAND | **existe**: `need_N[p]` já é calculado; só vira chave de ordenação | o pouco teto que sobra vai para chips/steel/chemicals em vez de raws já abastecidos | dois produtos, um com `need` downstream e outro sem: o primeiro consome o embarque primeiro |
| **5** | **C-COVERAGE-POSTED** — publicar a demanda **postada** por produto/dia (não só o volume executado) | a métrica atual (`volume/(volume+unserved)`) esconde a demanda que não achou oferta; o gate precisa ver oferta × demanda | `world_state.h:1035-1036`; `trade.cpp:2501-2507`; sonda `c1_world_ai_365.gd` | **existe**: é a mesma série com o numerador/denominador certos | o gate passa a distinguir "não produziu" de "produziu e não achei rota"; nenhum efeito de mundo | sonda publica `posted_t` e `matched_t` por produto; `coverage` deixa de ser 0 quando há demanda e nenhum vendedor |

**Ranking, em uma linha.** **1** é a única que ataca a **causa de oferta** do
carvão (e, por tabela, de steel/chemicals) sem inventar número — mas mexe no
dado de extração e re-baselina o pin; **2** é a menor mudança com efeito mecânico imediato
(um termo) e devolve a janela do cais; **3** dá ao insumo o mesmo canal de
compra que a família já tem; **4** só distribui melhor o teto que existe; **5**
é medição e deve vir junto de qualquer uma para o gate não mentir. A ordem de
menor risco é **2 → 3 → 4 → 1**, com a **5** instrumentando todas.

#### 17.15.5 O que o raw NÃO publica (ausência declarada)

- **Por produto em d30/d60**: `r3_diag_final.world_price_metrics` é a **janela
  de 30 d** (d61–90) e `r3_diag[].flows` é **agregado** da camada; não há série
  diária por produto para intermediário. Por isso a tabela do §17.15.2 tem
  janela + totais de 90 d, e não d30/d60/d90 por produto.
- **Frota / `fleet_iteration_guard`**: o raw não publica `fleets`. O platô de
  ~29 k lotes/dia é indício, não prova do teto.
- **`input_unavailable_t` por produto**: `crisis_entities` publica **contagem de
  plantas**, não a tonelada; a tonelada existe em `get_status().buildings`
  (`economy_sim.cpp:11867`), que o raw de 90 d não abre.
- **Extração de carvão por cidade**: não há série; não se separa atribuição A1
  de capacidade semeada.
- **Caixa por cidade / por planta**: o `balance` é agregado; não se mede
  `trade_firm_room` por comprador.

#### 17.15.6 Veredito

A hipótese "os intermediários são excluídos das camadas" está **refutada pelo
código**: elas iteram todos os produtos e pulam só comida (`trade.cpp:2174`,
`2421`, `1421`, `3156`). O diagnóstico correto é **oferta + fiação + fila**:

1. o intermediário **não sobra** porque o produtor dele está sem insumo
   (chemicals/oil/steel/steel_sheet/microchips/chips dominam o
   `input_unavailable`), e a camada só vende excedente (`stock − daily`);
2. o **carvão tem dado real** (58 depósitos/15 nações, 64,8 Mt/dia de teto), a
   mina-por-depósito existe, mas a **capacidade vem do `extraction_2025.json`**
   (alvo de **258,5 t/dia**, sold/dia do baseline antigo) ou de um clamp de
   **2–10 t/dia**; o `max_rate_kt_day` não é lido — é lacuna de **dado/escala**,
   não de depósito novo nem de trade;
3. a **reserva de comida no cais** (`import_ge + sellable_ge`) e o **teto de
   frota em ordem de fase** reduzem a janela do insumo, e a arbitragem — a única
   camada que enxerga a demanda financiada da planta — roda por último.

Nenhum flip/merge/push. `project.godot`, `decisions.json` e
`data/definitions/` intocados. Nenhuma rodada nova; todos os números acima saem
dos raws já gravados em `G:/opengs_tmp/r6`.

### 17.15.7 Leva 3 (07/12/2026) — C-COAL-SCALE refinado: mina pequena, teto no depósito

**Status:** implementado atrás de `day0_goods`; OFF byte-idêntico. Commits
`bd00ef51` (primeira tentativa), `90fef698` (refinamento) e `50cd15e8`
(qualidade fora do teto + harness c1). Sem flip/merge/push; `project.godot`,
`decisions.json` e `data/definitions/` intocados.

**Contrato final.**

- `geography_service.gd:resolve_initial_mines` volta ao contrato legado: a
  capacidade instalada da mina é a produção real de 2024/2025 dividida pela
  eficiência da qualidade, ou o clamp histórico 2–10 t/dia sem dado. A flag
  não infla mais a capacidade semeada (fim dos empregos/opex em escala de
  depósito).
- `geography_service.gd:apply_to_sim(..., day0_goods)`: com ON declara o
  **teto físico** `max_rate_kt_day × 1000` no canal `city.land_capacity`
  (dado real do `deposits.json`), depois do mundo. OFF não declara mineral.
- `production.cpp`: na extração primária com depósito rastreado e ON, o teto
  efetivo é `land_capacity × aptidão da cidade × estágio da mina`; a
  eficiência da **qualidade** não entra no teto (ela já é o teto físico
  declarado e continua no custo/aprofundamento). O alvo do dia continua vindo
  da demanda derivada (`need_N`, §17.14); o **bootstrap** (`sold_prev <= 0`)
  segue dimensionado pela capacidade semeada — o teto só libera a demanda, não
  inventa produção. Sem depósito rastreado ou sem teto declarado, a expressão
  legada fica intacta, termo a termo.

**Achado de medição (importante).** O harness `c1_world_ai_365.gd` chamava
`apply_to_sim(sim, centers)` **sem** o `day0_goods` efetivo. A sonda de
`bd00ef51` (trajetória `6645733a`) rodou o seed legado e sem teto de depósito:
o caminho ON nunca foi exercitado, e a hipótese de "empregos inflados
estrangulam a mina" não foi testada naquele número. `50cd15e8` faz o harness
passar o valor efetivo de `get_rework_params()` — a sonda ON agora espelha o
`Economy` do jogo.

**Testes.** `sim_unit_tests` **468/468 casos, 21.445 asserções, 0 falhas**
(`test_goods_indfix2.cpp` C-COAL-SCALE: mina de 10 t/dia realiza 150 e para no
teto de 5.000 declarado em `land_capacity`); `tools/extraction_scale_test.gd`
OK (seed legado; OFF não declara mineral; ON declara o teto real).

**Pins (binário final, 50cd15e8).** OFF 10 d `b0d2a9c5…` (0 falhas/0
violações/0 travados, drift −0,003692); RT OFF 31 save `7f53cd2e…`/status
`634fabfe…` (0 diffs); RT ON 2 d com o combo ON **0 diffs** (save `6dc63cd8…`
/status `44722916…`).

**Sonda ON 10 d** (`goods_combo7_on10c.*`, trajetória `e4cae6e3…`, pico
1,84 GB): `coal input_unavailable` **137** plantas (leva 2: 834) — o teto do
depósito virou oferta. A produção ponderada dos 16 finais no **d10** ficou em
**60,57%** (meta 72%; leva 2: 72,78%). O d10 é dominado pela volatilidade de
`antibiotics` (12% do peso; oscila 0,6–7,2 k t/dia em todas as rodadas): a
média da janela d5–d10 é **60,24%** contra 62,16% da leva 2, ou seja, o d10
isolado não é gate estável. 0 falências/violações/travados, comida v2 0/179,
drift −0,004258.

**Gate ON 90 d** (`goods_combo7_on90.*`, wrapper PID **17856**, trajetória
`16d64c34…`, wall **1.025,6 s**, pico **3,38 GB**, exit 0):
produção ponderada **d10 60,57% → d90 58,86%** (razão **0,972**; leva 2:
72,78% → 20,02%, razão 0,275) — **não colapsa**. `coal input_unavailable` no
**d90 = 0** (leva 2: 1.256; leva 1: 945); `input_unavailable` total **452**
plantas (`containers` 242, `wires` 208, `flour` 2), contra **14.082** na leva
2. Finais vigiados vivos e altos: car **61,50%**, computer **72,00%**, phone
**70,07%**, medicine **47,73%**. Raízes hibernadas **351** (fosfato 245,
urânio 60, enxofre 16, cobre 10, ferro 7, gás 5, ouro 3, tungstênio 2, chumbo
2, terras raras 1), contra 439 da leva 2; **58 reaberturas**. Comida v2
**28/179** abaixo do limiar (média 0,930; leva 2: 21/179). Conservação:
drift −0,002096, máx. diário 0,004690, **0 falências, 0 violações, 0 dias
travados**.

**Veredito.** O refinamento cumpre o alvo do C-COAL-SCALE: o teto do depósito
alimenta a extração sem inflar a capacidade instalada, o carvão sai da lista
de `input_unavailable` no d90 e o horizonte não colapsa (razão 0,972). O flip
da indústria **continua bloqueado** pela hibernação de raízes **com demanda
downstream alcançável** — fosfato 245 é o único defeito mensurável (urânio 60
não tem consumidor e enxofre 16 é cauda sob vigilância) — e pela comida v2
28/179, que o §18 já declarou resíduo de **renda** anual, não de oferta. O
§17.16.3 re-escreve o critério nesses termos. A meta de "produção ≥72% no d10"
não é um gate confiável — o d90 e a janela d5–d10 são as leituras estáveis.

### 17.16 Os dois bloqueios restantes do flip da indústria — consumidores das raízes e a comida 21→28 (diagnóstico, 07/12/2026) — status: DEMANDA IMPLEMENTADA (§17.16.4) e gate 90 d REPROVADO (fosfato 331, comida 30/179), sem flip

**Escopo e artefatos.** Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`, HEAD `92ff22b1`. Lidos: `goods_combo6_on90_raw.json` (traj `0099cd79…`, 90 d), `goods_combo7_on90_raw.json` (traj `16d64c34…`, 90 d), `recipes.json`, `goods.json`, `deposits.json` e o núcleo (`agriculture.cpp`, `production.cpp`, `consumption.cpp`, `goods_seed.cpp`, `logistics.cpp`, `trade.cpp`). **Nenhuma rodada nova**; código, dados, flags e `decisions.json` intocados. Scripts de extração em `G:/opengs_tmp/r6/probe_*.js`.

#### 17.16.1 Consumidores de fosfato, urânio e enxofre (BOM + canal de demanda)

| raiz | consumidor na BOM | canal até a demanda | posted/matched d90 (c7) | hibernadas | veredito |
|---|---|---|---|---|---|
| **fosfato** | receita `fertilizer` (`factory`; 1 t gás + 1 t fosfato → 1 t fertilizante, `yield 1.0`) | fertilizante → agricultura compra no mercado da cidade no plantio (`agriculture.cpp:673-723`), mas **não posta demanda**; `need_N` só é semeado por `is_final_goods` (`goods_seed.cpp:244`: 16 bens de POP) e fertilizante não está nessa lista; nenhuma receita consome fertilizante | **0 / 0** (ausente nas 4 listas de `coverage`) | **245** (de 447 ocorrências de depósito) | **fix implementado no §17.16.4** — a cadeia existia, o `need_N` é que não chegava |
| **enxofre** | receita `refined_sulfur` (1 t → 1 t) → `chemicals`, `rubber`, `gunpowder`, `aramid` | real e circulando | posted **51.561 t/dia**, matched **2.928 t/dia** (nacional); 52.111/8.172 (mundial) | **16** (de 203) | **nenhum fix derivado agora** — é a cauda; observar a regressão 6→16 |
| **urânio** | **nenhum**: nenhuma receita, `use=[]`, nenhum bem nuclear no BOM; a capacidade nuclear da energia é exógena (`energy/national_capacity.json`) e não consome bem | não existe | **0 / 0** | **60** (de 235) | **reescrever o critério** — hibernação correta |

- O campo `goods.json.use` é declaração, **não** canal: `phosphate`/`sulfur`/`uranium` = `[]`; `fertilizer`/`organic_fertilizer` = `[farm]`; `refined_sulfur` = `[chemicals, rubber, gunpowder]`. Nenhuma linha do núcleo (`core/economy`, `gdextension/src`) lê `use` para gerar demanda.
- O critério vigente (`leva3b_summary90.py`: "hibernacoes de raiz ~0 (<=2)") conta **toda** raiz `kind=raw`. Das 351, **30** estão em cadeias comprovadamente vivas (cobre 10, ferro 7, gás 5, ouro 3, tungstênio 2, chumbo 2, terras raras 1) e **60 são urânio**, sem consumidor. Só **fosfato 245** e **enxofre 16** são candidatos a defeito.
- Fosfato é estrutural, não da leva 3: hibernadas 252 (c6) e 245 (c7); `need_N[fosfato] ≡ 0` por construção (não há consumidor de fertilizante no grafo e fertilizante não é bem final de POP).
- **Texto FINAL do critério (§17.16.3):** "para cada raiz com ao menos um consumidor na BOM **e** canal de demanda alcançável, hibernações ~0 (≤2 por raiz); raízes sem consumidor declarado (urânio e futuras) são contadas à parte e não entram no gate."
- **Fix derivado para fosfato (implementado no §17.16.4):** (a) a compra de fertilizante da agricultura vira demanda postada no mercado da cidade e entra no `need_N` (mesma disciplina do C-DERIVED-DEMAND, §17.14.10), e a fechadura do seed cria a planta que faltava. Gate: fosfato hibernado ~0 **e** `fertilizer` com posted/matched > 0 no d90.

#### 17.16.2 Comida 28/179 contra 21/179 — **não** é a reserva do cais

1. **A reserva mudou muito:** `port_budget.food_reserve_t` no d90 **4.271.956 t → 191.878 t** (−95,5%); é o C-INPUT-PORT-RESERVE ON (`logistics.cpp:367-376`).
2. **Mas a comida roda antes:** `trade_food()` → `trade_goods()` (`trade.cpp:3634-3635`) e `ensure_port_food_reserve()` só é chamada em `trade_national`/`trade_world` (`trade.cpp:2086`/`2334`), depois. Durante a camada de comida a reserva do dia ainda não existe (o reset zera em `logistics.cpp:193`). **A reserva só pode bloquear INSUMO; nunca comida.**
3. **Empírico, os 7 novos** (GRD, JAM, VCT, DMA, PNG, IRL, CUB — nenhum estava abaixo em c6): GRD/VCT/DMA/JAM com `blocked_today_t = 0` e utilização do cais no dia ≤0,027 (p95); **IRL 58.114 → 0** (destravou); PNG 45,8; CUB 146.831 (já era o gargalo antes). Nenhum perdeu cais de comida.
4. **Importação de comida (mundo):** d60 276,0 vs 276,2 kt; d70 328,4 vs 325,5; **d90 400,1 vs 377,3 kt (−5,7%)**; lotes d61-90 13.510 → 12.424 (−8,0%). O volume cai tarde e pouco.
5. **O portão diverge antes do volume:** abaixo de 0,975 na janela de 30 d vai 1→3 (d40), 4→8 (d50), 11→16 (d60), 15→21 (d70), 19→27 (d80), 21→28 (d90) — quando a comida ainda era a mesma.
6. **O que cai junto é o dinheiro deles:** `basket.budget`/hab/dia IRL 0,295 → **0,002**; JAM 0,031 → 0,006; VCT 0,003 → 0,002; `disposable`/hab IRL 0,0211 → 0,0045; VCT 0,0048 → 0,0025; `goods_import_fob` GRD 13.746 → 6.443; DMA 29.981 → 14.164; PNG 620.401 → 499.622. O preço da comida **cai** (GRD 23,3 → 21,8; JAM 27,1 → 21,7): não é escassez de oferta, é orçamento.
7. **Fertilizante não explica 21→28:** o canal fosfato→fertilizante→safra está morto **igualmente** nos dois runs (0 posted/matched; sem estoque de fertilizante no mercado em nenhum dos dois), então a safra cai no mesmo piso natural (`kAgriNoFertilizerYieldFloor`) nos dois. Contribuição atribuível = 0. **Corrigido no §17.16.4** para a próxima rodada; o 28 não era efeito deste canal.

**Veredito.** **Não derivar fix na reserva.** A hipótese "o C-INPUT-PORT-RESERVE tirou cais da comida" é refutada por estrutura (comida roda primeiro e não desconta a reserva) e por dado (os 7 têm cais ociosos; IRL destravou). O 28/179 é a perna de **renda** de micro-importadores, aberta pela leva 3 (C-COAL-SCALE) e **não** pela reserva — hipótese declarada, não provada por um diff de duas rodadas (faltam os controles que só uma rodada daria). Resíduo observado e não explicado: −8% de lotes de comida importada em d61-90 e −5,7% de toneladas no d90. Fica como item de vigilância (candidata: voltar a proteger a **sobra exportável** de comida no cais do **vendedor**, que o C-INPUT-PORT-RESERVE deixou de reservar), sem ligar isso ao 28.

#### 17.16.3 Critério FINAL do flip (re-escrito, 07/12/2026)

1. **Raízes:** para cada raiz **com demanda downstream alcançável**, hibernações ~0 (≤2 por raiz). Urânio **não tem consumidor declarado** e hiberna corretamente: fica fora do gate e é contado à parte. Enxofre **16** fica sob vigilância (cauda; não é defeito provado).
2. **Fertilizante/fosfato:** `fertilizer` com posted/matched > 0 no d90 **e** fosfato hibernado ~0 (o defeito de 245 era o canal de demanda, não a mina).
3. **Comida:** o food gate v2 **28/179** é baseline declarado do **resíduo de renda anual** (§18), não de oferta; fica ≤~28/179 e sob vigilância o resíduo de −8% de lotes importados em d61-90 (−5,7% t no d90). Não derivar fix de reserva de cais.
4. **Horizonte:** produção ponderada **d90/d10 ≥ 0,8**; finais profundos **≥15%** no d90; ILO **~170/172**; conservação (0 falências/violações/travados); RAM < 6 GB.

#### 17.16.4 Implementação da demanda do fertilizante (07/12/2026)

**Commit** `73361740` (sobre `aa39153a`), branch `rework/r6-trabalho`. Sem
flip/merge/push; `project.godot`, `decisions.json` e `data/definitions/`
intocados.

- `gdextension/src/sim/agriculture_demand.h` (novo): demanda diária derivada
  do plano de safra — `n_kg_ha × area_ha × area_scale × Σshare / (N do bem ×
  1000) / 365` — cidade × produto. Só com `day0_goods` ON.
- `city_input_demand()` (trade.cpp) soma a demanda da agricultura: a lavoura
  posta `fertilizer` no mercado da cidade como qualquer consumidor.
- `production.cpp` (`need_N`): a mesma demanda entra na fronteira da
  propagação derivada da BOM, então `need_N[fertilizer]` desce para
  `phosphate`/`gas`. A injeção não depende da realização dos finais (a lavoura
  compra independentemente da venda final).
- `goods_seed.cpp`: a demanda entra na fechadura transitiva do seed do dia 0;
  sem ela o mundo tinha **0 fábricas de fertilizante** (confirmado por sonda:
  46.713 prédios, `fertilizer=0`, `phosphate=255`) e o fosfato não tinha
  consumidor. A fechadura agora cria a planta de fertilizante e desce para os
  insumos, com o mesmo `add_need` dos finais.

**Testes.** `sim_unit_tests` **469/469 casos, 21.455 asserções, 0 falhas**. O
caso novo (§17.16) prova: demanda postada de fertilizante = 1 t/dia; a mina de
fosfato sem venda local produz 1 t/dia pela necessidade derivada da safra; OFF
não cria demanda e mantém o bootstrap legado (10 t/dia).

**Sonda ON 10 d** (`goods_combo8_on10_raw.json`, trajetória
`fcfeb3e9…`, wrapper PID **14704**, wall **90,9 s**, pico **1,93 GB**, exit 0):
`fertilizer` posted/matched **143.655 t** (1 txns, coverage 0,906) e
`phosphate` **1.347 t** (9 txns, coverage 0,619) — o canal saiu de 0/0. Sem
hibernações no d10 (0 produtos), comida v2 **0/179**, drift −0,004242, 0
falências/violações/travados.

**Gate ON 90 d** (`goods_combo8_on90_raw.json`, trajetória `5f7a928f…`,
wrapper PID **15624**, wall **1.131,9 s**, pico **3,69 GB**, exit 0). A régua é
a mesma do §17.15 (`c8_summary90.py`, derivado do `leva3b_summary90.py`), com o
ILO pelo `ilo_fix_post90.py`:

| critério (§17.16.3) | c7 (`16d64c34…`) | **c8 (`5f7a928f…`)** | veredito |
|---|---|---|---|
| produção ponderada d90/d10 ≥ 0,8 | 60,57% → 58,86% (0,972) | **64,59% → 58,81% (0,910)** | **passa** |
| finais profundos ≥ 15% no d90 | sim | **sim** (menor `vaccines` 38,67%; car 60,96%, computer 66,78%, phone 64,50%, medicine 50,23%) | **passa** |
| raízes COM demanda hibernadas ≤ 2 | fosfato **245** (enxofre 16) | fosfato **331**, enxofre **20** (cobre 9, ferro 5, tungstênio 3, chumbo 3, terras raras 1; urânio 60 fora do gate) | **REPROVA** |
| `fertilizer` posted/matched > 0 no d90 | 0 / 0 | **89.584 / 1.242 t/dia** (coverage 0,014); `phosphate` **208.212 / 92.744** (0,445) | **passa (canal vivo)** |
| comida ≤ ~28/179 | 28 (média 0,930) | **30** (média 0,9362, mediana 1,000) | **REPROVA (30 > 28)** |
| ILO ~170/172 | 170/172 | **170/172** (global 5,4948% vs alvo 5,2009%, +0,29 p.p.) | **passa** |
| conservação (0 falências/violações/travados) | 0/0/0, drift −0,002096 | **0/0/0**, drift −0,001987, máx. diário 0,004674 | **passa** |
| RAM < 6 GB | 3,38 GB | **3,69 GB** | **passa** |

**O que o 90 d derrubou.** O veredito do §17.16.1 — "o defeito de 245 era o
canal de demanda, não a mina" — **não se confirma**. O `need_N` do fertilizante
agora chega (o fosfato sai de **0 posted** para 208.212 t/dia; 92.744 t/dia
casam, 0,445) e as minas de fosfato hibernadas **sobem** de 245 para **331**
(+86). O `fertilizer` posta 89.584 t/dia e casa **1.242** (coverage 0,014), com
a cobertura oscilando ao longo do horizonte (d10 0,023; d30 0,004; d45 0,001;
d60 0,227; d75 0,008; d90 0,014) — a demanda postada pela lavoura **existe,
mas não fecha em compra** com regularidade, e o fosfato que sobra na cidade
segue sem saída local o bastante para manter a mina aberta no fechamento
mensal. **Hipótese declarada, não provada:** o mercado do fertilizante não
realiza (a lavoura posta, o comprador não casa no preço/na praça), então a
minha repõe o alvo sem venda e hiberna; candidata para a próxima leva é medir
o casamento dia a dia do fertilizante antes de mexer no seed ou no preço.
Nada foi calibrado aqui.

**Comida 30/179 (c7 28).** Entraram **AUS, CAN e HTI**; saiu **CUB**. A leitura
não é escassez global: o mundo importou **377,0 kt/dia** (c7 377,3; −0,1%),
consumiu **613,5 kt/dia** (c7 615,0; −0,24%) e o preço ficou plano. AUS perdeu
**66%** da comida importada (3.467 → 1.169 t/dia, `food_ratio` 1,000 → 0,954) e
CAN **18%** (6.308 → 5.174, 1,000 → 0,826), com `disposable` caindo 7,6% e
15,6%. **Hipótese declarada:** a demanda nova disputa capacidade de embarque/
cais (o combo roda com `port_budget` ON) e desloca importação de comida de
quem importa muito; a redistribuição (CUB fora, HTI dentro) é compatível com
isso, mas não prova — fica registrada para o próximo gate.

`input_unavailable` no d90: **305** plantas (containers 303, flour 2), contra
452 do c7 (containers 242, wires 208, flour 2); `coal` **0** nos dois.
Hibernações do run: 521 `mothballs`/65 `reopens`/24 plantas.

**Pins 4/4 sob `run_locked.ps1` (binário do `73361740`, guarda 6 GB):** DEFAULT
10 d `trajectory=b0d2a9c5…` (drift −0,003692, comida 0/179); legado 10 d
`d5365133…` (drift −0,003502); RT OFF 31=30+1 save `7f53cd2e…`/status
`634fabfe…` (`load diff: nenhum`, 0 diffs, 41,63 MB); RT ON 2 d combo completo
**0 diffs** (save `46b06a7a…`/status `f933cbf5…`, 101,08 MB).

**Veredito do §17.16.** O fix faz o que prometia no canal (demanda postada,
planta de fertilizante, `need_N` até a raiz) e **não** entrega o gate: fosfato
hibernado **331** contra a meta ~0 e comida **30/179** contra ≤~28. Os quatro
critérios de horizonte/conservação/ILO/RAM fecham. **Flip da indústria
continua BLOQUEADO.** Sem flip/merge/push.

#### 17.16.5 Gate 90 d do combo9 (compra diária) e a isenção de hibernação (07/12/2026)

**Gate ON 90 d do combo9** (`goods_combo9_on90_raw.json`, traj `178354c5…`,
wall **1.273,1 s**, pico **3,33 GB**). Mesma régua do c8 (`c9_summary90.py` +
`ilo_fix_post90.py`, derivados dos scripts do §17.15/§17.16.4):

| critério (§17.16.3) | c8 (`5f7a928f…`) | **c9 (`178354c5…`)** | veredito |
|---|---|---|---|
| produção ponderada d90/d10 ≥0,8 | 64,59% → 58,81% (0,910) | **65,85% → 53,14% (0,807)** | passa (no limite) |
| finais profundos ≥15% no d90 | sim (menor 38,67%) | **sim** (menor `shoes` 29,82%; `vaccines` 31,87%; `medicine` 43,48%) | passa |
| raízes COM demanda hibernadas ≤2/raiz | fosfato **331** | **fosfato 54**, enxofre **40**, cobre 9, ferro 4, ouro 4 (bauxita 2, chumbo 2, tungstênio 2, terras raras 1; urânio 60 fora do gate) | **REPROVA** |
| `fertilizer` posted/matched >0 | 89.584/1.242 | **1.149.995/13.636 t/dia** | passa (canal) |
| comida ≤~28/31 | 30 | **29** (média 0,9394, mediana 1,000) | passa |
| ILO ~170/172 | 170/172 | **170/172** (global 5,486% vs alvo 5,2009%) | passa |
| conservação 0/0/0 | sim | **sim** (drift −0,002077, máx. diário 0,004680) | passa |
| RAM <6 GB | 3,69 | **3,33** | passa |

**Leitura.** O combo9 (compra diária, `c095b1ef`) fecha **sete dos oito**
critérios; o único vermelho é a hibernação: o fosfato cai de 331 para **54**
(melhor, mas longe de ~0) e o enxofre **sobe** de 20 para 40; cobre 9, ferro 4
e ouro 4 também passam de 2. `input_unavailable` no d90: 164 plantas
(`containers` 162, `flour` 2; `coal` 0), contra 305 do c8. O canal do
fertilizante está vivo (posted 1,15 M/dia) mas realiza só 1,2% (matched
13,6 k) — a realização do mercado continua aberta. **Flip da indústria segue
BLOQUEADO.**

**Commit `ca01b44e`** (sobre `c095b1ef`), branch `rework/r6-trabalho`; sem
flip/merge/push. A isenção ataca exatamente as **118** raízes hibernadas sem o
urânio (fosfato 54, enxofre 40, cobre 9, ferro 4, ouro 4, bauxita 2, chumbo 2,
tungstênio 2, terras raras 1): a mina hibernava porque `idle_days` acumulava
sem venda local, mesmo com demanda derivada pendente na nação.

**Código.** Em `industry_investment.cpp` (`industry_investment_observe`), a
hibernação da mina (caminho D-083/B2) passou a exigir `!demanded_today`.
`demanded_today` lê o **mesmo** sinal do C-REOPEN
(`reopen_downstream_signal[nação][produto]`), reconstruído uma vez por dia no
início da observação: `desired − demand > 0` do dia (a conta de `prices.cpp`),
`input_unavailable` de planta ativa e a propagação transitiva pela BOM (primeira
receita do seed, parando na raiz). Sem downstream o sinal é zero e a mina
hiberna como antes. Nenhuma lista de produtos, constante nova ou dado novo; só
com `day0_goods` ON (OFF byte-idêntico).

**Teste.** Caso novo em `test_goods_indfix2.cpp` (§17.16): mina ociosa por
`kIndustryInvestmentIdleDays + 1` dias com demanda insatisfeita do bem final
(`car → steel → iron`, o mesmo sinal do C-REOPEN) fica com `idle_days ≥ 30`
**sem** hibernar; o controle sem o sinal hiberna em 30 d. `sim_unit_tests`
**471/471 casos, 21.475 asserções, 0 falhas**.

**Sonda ON 31 d** (`fix2_probe31b_raw.json`, traj `1efb30c8…`, wall **348,7 s**,
pico **2,33 GB**, mesma carga do combo9): **0 hibernações** (nenhuma raiz; nem
o urânio, sem demanda), `fertilizer` posted/matched **591.688/35.021 t/dia**,
`phosphate` **183.109/106.946**, comida **1/179** (média 0,999745), drift
−0,003942, máx. diário 0,004680, **0 falências/violações/travados**. **Ressalva
honesta:** o d31 é o primeiro dia possível de hibernação e o urânio (que não tem
demanda e não é isentado) também zerou — a sonda **não prova** que a isenção foi
exercitada; a regra é provada pelo caso unitário acima. O gate 90 d **com** a
isenção **não** foi medido.

**Pins 4/4 sob `run_locked.ps1` (binário do `ca01b44e`, guarda 6 GB):** DEFAULT
10 d `trajectory=b0d2a9c5…` (drift −0,003692, comida 0/179); legado 10 d
`d5365133…` (drift −0,003502); RT OFF 31=30+1 save `7f53cd2e…`/status
`634fabfe…` (`load diff: nenhum`, 0 diffs, 41,63 MB); RT ON 2 d combo completo
**0 diffs** (save `46b06a7a…`/status `f933cbf5…`, 101,08 MB).

**Resíduo declarado / próximo passo.** (a) A isenção mantém a mina aberta; não
faz o mercado do fertilizante fechar (coverage ~1,2% no d90 do combo9). (b)
Mina fisicamente morta (sem reserva/equipe) com demanda downstream fica sem
hibernar; o outro caminho de saída (falência D-126) não foi medido com a
isenção. (c) O gate 90 d com a isenção (fosfato ≤2, enxofre, cobre, ferro,
ouro) é a próxima rodada antes de qualquer flip. **Veredito:** isenção derivada
e coerente com o §17.16.3 e o espírito do C-IDLE-STOCK; flip **continua
bloqueado** até o gate 90 d com ela.

#### 17.16.6 Por que restam 42 minas de fosfato — capacidade excedente, não sinal que não cruza fronteira (diagnóstico final, 07/12/2026)

**Escopo.** Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`,
HEAD `c8074821`. Lidos `goods_combo10_on90_raw.json` (traj `26dcdb93…`, 90 d,
wall 1.345 s), `goods_combo10_on90.json`, `goods_combo10_on90_ilo.json`,
`data/definitions/natural/deposits.json` e o núcleo
(`industry_investment.cpp:84-165/353-498`, `prices.cpp:208`,
`goods_seed.cpp:130-184/577-593`, `goods_demand.h`,
`c1_world_ai_365.gd:5860-5914`). **Nenhuma rodada nova**; código, dados, flags
e `decisions.json` intocados.

**Limite do artefato (declarado).** O raw não serializa `buildings[]`:
`_crisis_entities` lê `get_crisis_status()["buildings"]`, mas grava só
`mothballed_by_product`/`buildings_by_stage` (`c1_world_ai_365.gd:5868-5914`).
Não há save do combo10; os saves RT ON 2 d e RT OFF 31 d já gravados não são
esse mundo (42.740 e 861 prédios, ambos `phosphate=0`). Portanto **não é
possível nomear as 42 nações/cidades sem uma rodada nova** — proibida; qualquer
lista nominal seria invenção. O dado permite só o conjunto-candidato por nação
(depósitos × fluxo), e ele não fecha 42 nos grupos sem planta/sem exportação.
O que o dado permite afirmar com número:

- **42** é `mothballed_by_product.phosphate`; **245** era o c7; há **447**
  depósitos de fosfato no total (`deposits.json`, 93 nações, 2.611 sites) →
  **17,1% do c7** e **9,4% do total**.
- **88 das 93** nações com depósito têm fluxo de fosfato no d90
  (`export_qty` + `import_qty` + `national_qty` > 0); só **5** (TKM, KOS, IOA,
  NLD, CLP) têm fluxo zero, e juntas somam **5 depósitos/13 sites**. As nações
  **sem exportação** de fosfato somam **10 nações/18 depósitos/37 sites**; as
  sem nenhum fluxo de fertilizante, **4 depósitos/12 sites**. Não há espaço
  para 42 minas só nesses grupos: não é um bloco "sem planta/sem porto".
- `input_unavailable_by_product` no d90 = `{containers: 192, flour: 1}`;
  **nenhuma planta declara fosfato, fertilizante ou gás em falta**. O caminho
  direto do sinal (`input_unavailable`) é zero para fosfato.

**O que o sinal lê.** `refresh_reopen_downstream_signal`
(`industry_investment.cpp:84-165`) liga `signal[nação][produto]` por (i)
`desired - demand > 0` no mercado da cidade — a mesma conta de `shortage` em
`prices.cpp:208` —, (ii) `input_unavailable` de planta ativa e (iii) propagação
transitiva pela BOM (primeira receita), parando em raiz declarada. Fosfato é
raiz; fertilizante não é, e sua primeira receita usa fosfato+gás, então o
caminho fertilizante→fosfato existe e funciona. `industry_investment_observe`
só bloqueia a hibernação quando `demanded_today` é verdadeiro (`:468-493`);
`idle_days` continua contando nos dias com sinal (`:482`). Logo, uma mina
hiberna no primeiro dia em que o relógio de 30 d está cheio **e** o sinal está
zerado.

**Por que o sinal está zerado.** Não é fronteira: é ausência de demanda **não
atendida**. No d90 o fosfato posta **174.317 t/dia** e casa **82.834** (47,5%
nacional; 155.300/29.704 = 19,1% mundial); o fertilizante posta **1.161.548**
e casa **15.728** (1,35%; mundial 1.397.689/15.182 = 1,09%). A oferta excede a
demanda casada em 2,1× (fosfato nacional) e 5,2× (mundial), e o fertilizante
realiza 1,35% do que posta. O raw **não expõe `desired - demand` por cidade**;
a evidência direta é `input_unavailable` vazio para fosfato/fertilizante e a
oferta postada acima da casada. Leitura: o sinal é zero nas nações onde as 42
cruzaram o limiar. As 42 são a **cauda de capacidade excedente** que não
vendeu, não minas cujo sinal não chegou. Leitura (não medida por raiz nesta
rodada): o fosfato é o único que sobra porque seu downstream (fertilizante) é
o que menos realiza; as outras 7 raízes zeraram porque o mercado/`shortage`
delas mantém o sinal vivo.

**Veredito: declarar resíduo, não acrescentar sinal mundial.** Um sinal de
"demanda mundial" leria a oferta postada no mundo (155.300 postados contra
29.704 casados) como demanda e manteria ainda mais capacidade excedente
aberta; não cria comprador nem corrige a não-realização do fertilizante. O
fix pequeno e coerente com o C-REOPEN não é no fosfato: é medir/fechar o
**casamento do fertilizante** (1,35%), já aberto no §17.16.4. O resíduo é
saudável: 42/245 = 17,1%, fertilizante 15.728 t/dia, comida 27/179,
conservação 0/0/0 (drift −0,001976, máx. diário 0,004680), ILO 170/172
(5,485% vs 5,2009%), produção d90/d10 0,887.

**Critério re-escrito (causa nomeada).** Para cada raiz, a hibernação só é
defeito se, no dia, houver `shortage > 0` para a raiz ou um descendente (o
`reopen_downstream_signal`) **ou** uma planta ativa com `input_unavailable` da
raiz. Hibernação de capacidade excedente numa raiz cuja oferta postada supera
a casada (`coverage < 1`) é clearing de mercado e não entra no gate; urânio
continua fora (sem consumidor). O gate do fosfato passa a ser a realização do
fertilizante (`matched/posted`), não "hibernação ≤2". Sob este critério, o c10
não tem defeito de hibernação de fosfato: as 42 são excedente, e o item aberto
é a realização do fertilizante.

**Pendência.** (a) Medir o casamento do fertilizante dia a dia (a hipótese
declarada do §17.16.4) antes de mexer em seed/preço. (b) O count de 42 não
separa B2 (`hibernated_by_b2`) de D-126; `hibernated_by_b2` é por prédio e não
vai ao raw — nomear as 42 exigiria uma sonda/save, fora do escopo desta
rodada. (c) Nenhum código/dado alterado; só este §.

#### 17.16.7 Flip da indústria executado (07/12/2026)

As 3 flags (`day0_goods`, `ports_day0`, `external.port_budget`) foram ligadas
em `data/definitions/economy/rework.json` (notas "LIGADO POR DEFAULT desde
07/12/2026"); `false` explícito mantém o caminho anterior byte a byte. QA:
`docs/economy/rework/qa/qa_escala.md` §53–§62 (aprova com ressalvas).
**Régua pós-flip medida sob o lock (`G:/opengs_tmp/r6/flipind_*`, guarda
6 GB):** 10 d DEFAULT (sem flags) `05038490…` (drift −0,004247, comida v2
0/179, legado 13/179, 0/0/0); pré-flip default (`day0_goods=0`,
`ports_day0=0`, `port_budget=0`) `b0d2a9c5…`; legado tudo-false
`d5365133…`; RT OFF 31=30+1 `7f53cd2e…`/`634fabfe…` (0 diffs); RT default
2=1+1 `46b06a7a…`/`f933cbf5…` (0 diffs; os flags `day0_goods`/`ports_day0`
vêm do JSON e `--port-budget=1` é necessário só porque o harness de RT não
lê `external.port_budget` do JSON sem a flag). Suíte 471/471 (21.475
asserções).

**Ratificação e itens abertos.** A ressalva do QA sobre o critério
re-escrito do §17.16.6 foi **ratificada pelo orquestrador sob delegação**: o
clearing de capacidade excedente é a leitura correta dos números, mas
continua sendo uma redefinição **post-hoc**; a **barra numérica do
fertilizante** (`matched/posted`, 1,35% no c10) permanece **item aberto** —
monitorada, sem limiar de gate até nova decisão. O 365 d do default
pós-flip não foi medido.

**ACHADO ALTO do QA (§61.1), registrado e fora deste pacote.** O RT do mundo
**default** a 31 d **sem flags** falha no save/load:
`load.cities[0].service_business_count: 0.0 != 12.0` (save direto 31,59 MB vs
split 36,03/36,75 MB; primeiro diff `bop.ca.AFG` / `balance.arrears_service`).
Reproduz também com `--service-tail-aggregate=0` e com `day0_goods=0`, então
**não é das 3 flags** nem da cauda agregada: é **pré-existente ao flip** e
aponta para o default `day0_realistic`/`services_demand`. **Triagem separada
ANTES do release, item prioritário da cauda**; não foi corrigido nesta tarefa
(não se corrige "para o teste passar").

**RESOLVIDO (07/12/2026, `8cdd4e6b`).** A causa era o load
(`read_services`) tratar listas vazias como save antigo e re-semear: o mundo
default fecha todos os negócios e o save legítimo do dia 30 tem as listas
vazias com a chave `service_businesses` presente (escrita sempre desde o v10).
O marcador passou a ser a presença do bloco (save antigo sem a chave continua
semeando; nenhuma mudança de formato). RT default 31=30+1 save
`6a572cd0…`/status `a275821f…` (0 diffs, `load diff: nenhum`, 32,40 MB);
default 2 d segue `46b06a7a…`/`f933cbf5…` e OFF 31 segue
`7f53cd2e…`/`634fabfe…` (0 diffs); gate default 10 d `05038490…`; suíte
473/473 (21.492 asserções). Detalhe no QA §59/§61.

#### 17.16.8 Parte E religada - a lavoura compra o lote IFA no plantio e o rendimento acompanha (07/12/2026)

**Commit** `9d3ff25d` (sobre `05d50bf5`), branch `rework/r6-trabalho`. Sem
flip/merge/push; `project.godot`, `decisions.json` e `data/definitions/`
intocados.

- `sim/agriculture.cpp` (`phase_agriculture`): a compra do plantio é a fonte
  da demanda. `buy_fertilizer` posta `market.desired`/`effective` e a tonelada
  que casa vira `demand`/`sold`; o lote diário é
  `necessário_IFA / duração_da_janela`; o rendimento é
  `piso + (1 - piso) × fertilizer_t / need` (piso `0,35`); uma janela já em
  curso no primeiro dia visto não compra retroativo (rendimento cheio).
  `ws_.agri_fertilizer_today` mede o consumo do dia.
- `sim/agriculture_demand.h`: o helper fica só com os usos de **seed** —
  dimensionar a fábrica na fechadura transitiva e o **bootstrap** da primeira
  janela (`crop_plan_bootstrap_fertilizer_t`,
  `agriculture_fertilizer_bootstrap`).
- `sim/goods_seed_apply.cpp`: o mercado de cada cidade abre com o lote IFA da
  primeira janela (análogo do estoque de abertura dos insumos, §17.2.5) e
  publica `fertilizer_bootstrap_t`.
- `sim/trade.cpp` / `sim/production.cpp`: a demanda sintética do §17.16.4 saiu
  de `city_input_demand` e do `need_N` (nada de dupla contagem).
- Status: `fertilizer_today_t` e `fertilizer_bootstrap_t` só com
  `day0_goods` ON; o caminho OFF segue byte a byte.
- `tests/test_goods_indfix2.cpp` reescrito: compra real posta/casa, rendimento
  proporcional e cheio, bootstrap da primeira janela e OFF com o lote único
  legado (reset de `sold`/`demand` corrigido).

**Testes.** `sim_unit_tests` **473/473 casos, 21.506 asserções, 0 falhas**
(binário `gdextension/build-unit-tests`).

**Conta IFA do mundo (dado, sem rodada).** Somando os 649 pares
nação×cultura com área e taxa observados (`crop_yields.area_harvested_ha` ×
`fertilizer_n.n_kg_ha`, 173 nações): **67,169 Mt N/ano** → ÷ 0,30 (N do bem)
= **223,90 Mt de fertilizante/ano** → média **613.415 t/dia**. O lote da
primeira janela de cada plano soma **173,78 Mt** (77,6% do anual): nas
culturas de uma safra o "primeiro lote" é o ano inteiro.

**Sonda 10 d default** (`G:/opengs_tmp/r6/fert_on10.json`, `--r5-diag
--r3-diag --agri-diag`, trajetória `10df1e01…`, wall 91,7 s, pico 1,90 GB,
exit 0): **consumo medido 0 t nos dias 1-10** (`fertilizer_today_t = 0` em
todos). A conta do dado diz que as 33 janelas de janeiro (30 nações, com BRA
milho 41 kt/dia e THA arroz 14,3 kt/dia) comprariam **660.357 t** nos dias
1-10 se o dia 1 fosse visto (≈1,08× a média anual diária). **Causa medida:**
o mundo começa a tickar no dia 1 = 2 de janeiro; todas as janelas de plantio
de janeiro são declaradas com início no dia 1 do mês, então no primeiro dia
visto a posição é > 0 e a regra de "janela em curso no primeiro dia visto"
marca rendimento cheio sem compra. Não é falha do canal: é o recorte da
sonda (janeiro) encontrando a regra de bootstrap do dia 0. **Comida v2:
0/179** (média 0,99999596, mediana 1,0) — **idêntica** ao default pré-Parte E
(`05038490…`): o bootstrap cobre a primeira janela sem piorar a comida.
Fosfato: sem `posted`/`matched` no d10 (sem demanda de comércio; o insumo é
local). Drift −0,004256, 0 falências/violações/travados.

**Gate 90 d default** (`G:/opengs_tmp/r6/fert_on90.json`, trajetória
`b94770e9…`, wall 1.043,0 s, pico 3,14 GB, exit 0; ILO
`fert_on90_ilo.json`):

| critério (§17.16.3) | c9 | **Parte E** | veredito |
|---|---|---|---|
| raízes COM demanda hibernadas ≤2 | fosfato **54**, enxofre 40 | **fosfato 500**, gás 4, chumbo 1 (urânio 60 fora) | **REPROVA (pior)** |
| `fertilizer` posted/matched >0 no d90 | 1.149.995/13.636 | **0/0** (ausente da cobertura) | **REPROVA** |
| comida ≤~28/31 | 29 (0,9394) | **28** (0,9381) | passa |
| ILO ~170/172 | 170/172 (5,486%) | **170/172** (5,5025%) | passa |
| conservação 0/0/0 | sim | **sim** (drift −0,002120, máx. 0,004688) | passa |
| RAM <6 GB | 3,33 | **3,14** | passa |

**Consumo real no 90 d:** 30,71 Mt comprados (primeira compra no **dia 31**,
1º de fevereiro); fevereiro 8,55 Mt (285 kt/dia) e março 22,16 Mt
(739 kt/dia) — na ordem da conta IFA (613 kt/dia médio anual). O canal
**físico** funciona; o que não existe é o canal **de comércio**: compra local
do estoque de bootstrap não posta oferta nacional/mundial, então
`coverage` não vê `fertilizer`/`phosphate` e as minas de fosfato perdem o
comprador e hibernam (54 → **500**). A hipótese declarada é o bootstrap:
173,78 Mt pré-posicionados na própria cidade do consumidor (77,6% do anual)
substituem meses de compra de comercio; com a demanda sintética removida, a
fábrica não tem alvo de venda e a raiz não tem demanda. **Nada foi
calibrado; flip da indústria continua BLOQUEADO.** Candidatas para a próxima
leva: (a) bootstrap de insumo como **fluxo de N dias** (o análogo §17.2.5 usa
10 dias), não o lote inteiro; (b) fazer a compra real entrar na camada de
comércio (ex.: `city_input_demand` lendo a demanda postada da lavoura) — hoje
o comentário do código afirma que a arbitragem lê o sinal, mas
`city_input_demand` só lê receitas de prédio.

**Pins 5/5 sob `run_locked.ps1` (binário do `9d3ff25d`, guarda 6 GB,
`G:/opengs_tmp/r6/fert_pin_*`):** gate default 10 d `10df1e01…` (**novo**;
era `05038490…`; drift −0,004256, comida 0/179); legado tudo-false 10 d
`d5365133…` (**intacto**); RT default 2=1+1 `46b06a7a…`/`f933cbf5…`
(**intacto**); RT default 31=30+1 `6a572cd0…`/`a275821f…` (**intacto**,
33,98 MB); RT OFF 31=30+1 `7f53cd2e…`/`634fabfe…` (**intacto**, 43,65 MB);
0 diffs e `load diff: nenhum` nos quatro braços de RT. Os pins de RT **não
mudam** porque o harness de RT não declara `AgricultureService`/planos de
safra: sem plano, o bootstrap do fertilizante é 0 e o save nem vê a Parte E.
A mudança de default aparece no gate c1, que roda a agricultura. Sonda
`--agri-diag` (aditiva, só leitura) adicionada ao `tools/c1_world_ai_365.gd`:
com a flag desligada o JSON é o de antes.

**Verificação de fecho (07/12/2026, só leitura dos raws).** Conferido direto em
`fert_on10.json`/`fert_on90.json`, nos `*_result.json` dos RT e no log da
guarda, sem rodada nova: consumo **30.713.739 t** em 60 d (d31-d90) =
**511.896 t/dia** = **83,5%** da média anual IFA (613.415 t/dia); bootstrap
**173,78 Mt** = 77,6% do anual; primeira compra 252.972 t no d31. Comida v2:
média do dia **1,0000** (d10) → 0,9947 (d30) → 0,9535 (d60) → **0,9161**
(d90), com a média da janela de 30 d fechando em **0,9381** e **28/179**
na janela; a contagem do dia sai de **0/179** (d10) para **29/179** (d90).
Não é um nível estável — é o **platô do §18**,
e o d90 fica no mesmo patamar do c9 (29/0,9394), sem piora atribuível à Parte
E. **Primeira safra:** a primeira colheita aparece no **d2** (904 colheitas,
2,589 Mt/dia entregues) com **rendimento cheio e 0 t de adubo** (regra de
janela em curso) — a safra está viva, mas o d2 **não** prova o acoplamento
rendimento↔adubo; a compra só começa no d31 e as janelas seguintes contam 950
(d35) e 1.102 (d60) colheitas, com a entrega chegando a 8,41 Mt/dia no d90.
**Fosfato:** 500 hibernados e **0 reaberturas** (c9: 54 e 82 reaberturas no
total) — não reabre; `fertilizer`/`phosphate` seguem ausentes das 4 listas de
`coverage`. ILO **170/172** dentro de ±2 p.p. (global 5,5025% contra alvo
5,2009%, +0,30 p.p.); conservação 0 falências (indústria e serviço), 0
violações, 0 travados, drift −0,002120 (máx. diário 0,004688); RAM de pico
**3,14 GB** contra a guarda de 6 GB. Observação **não atribuída**:
`input_unavailable` fecha o d90 em **458** plantas (containers 262, wires 191,
flour 5) contra 164 no c9 (containers 162); sem A/B no mesmo binário não se
atribui esta diferença à Parte E.

#### 17.16.9 Fecho do sinal de compra: a cobertura volta, o fosfato ainda fica em 433 (07/12/2026)

**Commit** `38cead7d` (sobre `140233b6`; ferramenta `611b85e8` e docs
`1f893e2c`/`140233b6` na mesma leva), branch `rework/r6-trabalho`. Sem
flip/merge/push; `project.godot`, `decisions.json` e `data/definitions/`
intocados.

**Achado do gate 90 d do §17.16.8.** A compra real da lavoura
(`buy_fertilizer`) já postava `desired`/`effective` no mercado da cidade, mas
`city_input_demand` — a lista que a camada de comércio usa como alvo de
estoque de QUALQUER consumidor — só lia receitas de prédio. Sem isso,
`fertilizer`/`phosphate` ficavam ausentes de `coverage` (0/0 no 90 d), a
fábrica não tinha alvo de venda e a mina de fosfato hibernava (500).

**Código.**
- `sim/trade.cpp` (`city_input_demand`): a lavoura posta a MESMA taxa da
  compra real (lote da janela em curso / duração) para as camadas nacional e
  mundial; fora da janela, zero. É demanda de estoque-alvo, não dupla
  contagem: a tonelada consumida continua saindo só de `buy_fertilizer`.
- `sim/agriculture_demand.h`: `agriculture_fertilizer_demand_posted` (taxa da
  janela) e o bootstrap vira FLUXO de N dias (`day0_input_stock_days`, o
  MESMO coeficiente do estoque de abertura dos insumos do §17.2.5) — nunca o
  lote inteiro da primeira janela (173,78 Mt).
- `sim/goods_seed.{h,cpp}`: `day0_input_stock_days` é a fonte única do
  coeficiente; `sim/goods_seed_apply.cpp` publica `fertilizer_bootstrap_t`
  com o fluxo.
- `tests/test_goods_indfix2.cpp`: a demanda postada é a taxa da janela
  (36,5 t/dia no fixture), bootstrap = fluxo de 10 d (não o lote da janela) e
  caso NOVO do elo rendimento↔adubo (365 ha × 1 t/ha × piso 0,35 = 127,75 t
  sem adubo; com o lote da janela, 1,0).

**Testes.** `sim_unit_tests` **474/474 casos, 21.520 asserções, 0 falhas**.

**Sonda 10 d default** (`G:/opengs_tmp/r6/fe_on10.json`, traj `10df1e01…`,
wall 92,3 s, pico 1,90 GB, exit 0): consumo **0 t** e `fertilizer`/`phosphate`
**0/0** em `coverage`, como na sonda pré-fix — em janeiro todas as janelas
começam no dia 1 do mês e a regra "janela em curso no primeiro dia visto" dá
rendimento cheio sem compra; **a cobertura não volta no d10**, ela volta
quando a compra começa (d31). Bootstrap **6,11 Mt** (fluxo de 10 d; era
173,78 Mt). Comida v2 **0/179** (média 0,99999596). Drift −0,004256,
0/0/0.

**Gate 90 d default** (`G:/opengs_tmp/r6/fe_on90.json`, traj `8424f270…`,
wall 1.115,6 s, pico **3,10 GB**, exit 0; ILO em `fe_on90_ilo.json`):

| critério | pré-fix (`b94770e9…`) | **38cead7d** | veredito |
|---|---|---|---|
| fosfato hibernado ≤~50 | 500 | **433** | **REPROVA** |
| reaberturas >0 | 0 | **62** | passa |
| `fertilizer` posted/matched no d90 | 0/0 | **14,56 M/0,46 M** | cobertura de volta |
| `phosphate` posted/matched no d90 | 0/0 | **8,42 M/4,29 M** | cobertura de volta |
| comida ≤~28/179 | 28 (0,9381) | **29** (0,9425) | 1 acima |
| ILO ~170/172 | 170/172 (5,5025%) | **170/172** (5,5022%) | passa |
| conservação 0/0/0 | sim | **sim** (drift −0,002230, máx. 0,004688) | passa |
| RAM <6 GB | 3,14 | **3,10** | passa |

**Leitura.** O canal de comércio voltou: primeira postagem de `fertilizer` no
**d31** e de `phosphate` no **d39** (nacional) / **d40** (mundial); cobertura
nacional do fosfato **0,51** (4,29/8,42 M). A hibernação do fosfato cai de
500 para **433 no estado atual**; o acumulado é 584 eventos − 62 reaberturas
= 522 ainda hibernadas, das quais fosfato 433, urânio 60, gás 4, chumbo 1 e
24 usinas (a aritmética fecha). As reaberturas saem de 0 para **62** (o raw
não abre reaberturas por produto), mas o critério pede ≤~50 e **não fecha**.
Comida fica em **29/179**, 1 acima do teto de ~28 (pré-fix 28; c9 29). O
consumo medido é **6,26 Mt** em d31-d90 = **104,3 kt/dia** (17,0% da média
IFA 613,4 kt/dia; pré-fix 30,71 Mt/511,9 kt/dia = 83,5%): a queda é o desenho
(bootstrap de 10 d, 6,11 Mt, em vez de 173,78 Mt pré-posicionados), e a
colheita entregue **não muda** no que foi medido (`agri_diag.delivered_today_t`:
d31 **3.223.494 t** nos dois runs; d90 **8.416.832 t** pós contra 8.416.948 t
pré, −0,001%). `input_unavailable` fecha em **238**
(containers 235, flour 3). O raw não traz `goods_diag` (args sem a flag),
então a razão de produção d10/d90 e os finais profundos do §17.16.3 **não
foram medidos neste run**. **Nada foi calibrado; flip da indústria continua
BLOQUEADO** até a hibernação do fosfato fechar.

**Pins sob `run_locked.ps1` (DLL reconstruída do HEAD `38cead7d`, guarda
6 GB, `G:/opengs_tmp/r6/fe2_pin_*`):** gate default 10 d `10df1e01…`
(medido na sonda `fe_on10`); legado tudo-false 10 d `d5365133…` (drift
−0,003502, comida 0/179); RT default 2=1+1 `46b06a7a…`/`f933cbf5…`
(101,08 MB); RT default 31=30+1 `6a572cd0…`/`a275821f…` (32,40 MB); RT OFF
31=30+1 `7f53cd2e…`/`634fabfe…` (41,63 MB); `load diff: nenhum` e 0 diffs
nos três RT; pico 0,61–0,71 GB. **5/5 pins intactos.**

## 18. DERIVAS LENTAS DE 1 ANO — FOOD e ILO (diagnóstico, 06/12/2026; correção 1 implementada em §18.8)

**Escopo e artefato.** Worktree `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`, HEAD `655d8cb4`. Artefato lido: `G:/opengs_tmp/r6/core_on365_raw.json` (367,6 MB; `trajectory_sha256` `a78439e3…`; 365 d; combo `--r5-diag --r3-diag --people-*=1 --basket-reanchor=1 --day0-realistic=1 --food-price-anchor=1 --basket-split=1`). **Nenhuma rodada nova** (proibido): tudo abaixo sai do raw + leitura de código. Scripts de extração em `G:/opengs_tmp/r6/p18_*.py`. Runs de 365 d anteriores usados como controle: `r6a_on365` (`6b0c8db0…`), `r6b_on365` (`f2520163…`), `r6b_icp_on365` (`96725787…`), `r6c_on365` (`3fd3af22…`), `r6d_on365` (`bdcdd746…`) — todos já gravados, nenhum re-executado.

### 18.1 O número que precisa fechar e o primeiro achado: **não é regressão**

| métrica | d90 | d180 | d240 | d300 | d365 | fonte |
|---|---:|---:|---:|---:|---:|---|
| FOOD abaixo do portão (janela 30 d, `<0,975`) | **28**/179 | 47 | 42 | 46 | **52**/179 | `food_series[].below_gate_window` |
| FOOD média (janela 30 d) | 0,9253 | 0,8877 | 0,9076 | 0,8899 | **0,8738** | `food_series[].mean` |
| FOOD mediana (janela 30 d) | 1,0000 | 1,0000 | 1,0000 | 1,0000 | 1,0000 | idem |
| ILO dentro de ±2 p.p. | **170**/172 | 170 | 170 | 170 | **167**/172 | `core_on365.json` + série R5 |
| viés LIC (ponderado por população, p.p.) | +0,442 | +0,539 | +0,575 | +0,759 | **+1,081** | idem |
| u_ilo global | 5,483% | 5,594% | — | 5,495% | 5,633% | idem |

**O mesmo par (28→52) existe em todos os cinco runs de 365 d anteriores:** 27→**55** (r6a), 25→**54** (r6b), 26→**54** (r6b_icp), 26→**54** (r6c), 26→**55** (r6d). O run do núcleo (`a78439e3`) fecha em **52**, o **menor** dos seis, com a **menor** média (0,8738 vs 0,8854 / 0,8822 / 0,8793 / 0,8778 / 0,8803). Ou seja: a leva A **melhorou** o portão de comida; a "deriva" é propriedade estável do modelo desde o R6a, não efeito da leva A e não regressão de nada desta semana.

Segundo achado: o FOOD **platôa** — 47 (d180), 42 (d240), 46 (d300), 52 (d365) e a média oscilando em 0,87–0,91 desde o d180. Não é queda livre: é um **patamar** com ~1 nação nova a cada 10–12 dias no fim do ano (46→52 nos últimos 65 d). O ILO é ainda mais estável: **170/172 de d90 a d300** e a perda dos 3 acontece nos últimos 2 meses.

### 18.2 FOOD — qual perna fica para trás

#### 18.2.1 Quem entra e onde está a cauda

`food_chain[].gate_day` (dia em que a janela de 30 d cruza o portão pela primeira vez) distribui as 52 nações assim: **19 com `gate_day ≤ 90`** e **33 com `gate_day > 90`** (uma a cada ~8 dias: 96, 104, 112, 114, 114, 120, 124, 125, 126, 132, 134, 146, 165, 175, 175, 189, 191, 193, 203, 240, 253, 254, 267, 270, 271, 284, 284, 297, 323, 334, 355, 359, 364). Das 52, **34 fecham com `food_final30 < 0,7`** — a cauda não é marginal: ela cai para 6–70% da necessidade.

#### 18.2.2 A conta, nação por nação (d90 → d365)

Todas as colunas são **por habitante** e as variações são nominais **relativas ao deflator mundial** (o gasto total por pessoa caiu 22,5% no mundo no mesmo período — sem descontar isso, qualquer queda pareceria colapso). `comida real` = `food_spend`/hab ÷ `food_price_ratio` (preço do fechamento ÷ preço do dia 1, medido no próprio raw); `despesa total` = comida + aluguel + bens realizados + serviços realizados.

| nação | grupo | gate_day | final30 | pop | preço (P365/P1) | comida real (rel.) | despesa total (rel.) | gdp/pc | cidades isoladas | casas de comida |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| PSX | LMC | 175 | **0,179** | +1,57% | 1,129 | **−59,9%** | **−64,7%** | 0,00226 | 0 | 2 |
| LBR | LIC | 175 | **0,196** | +1,28% | 0,475 | **−56,0%** | **−85,1%** | 0,00272 | 2 | 2 |
| NAM | UMC | 114 | **0,313** | +1,13% | 1,077 | **−62,2%** | **−63,0%** | 0,00243 | 3 | 3 |
| ERI | n/d¹ | 112 | **0,364** | +1,37% | 0,832 | **−77,7%** | **−76,8%** | 0,00162 | 2 | 2 |
| JOR | UMC | 297 | **0,413** | +1,16% | 0,811 | **−42,4%** | **−60,1%** | 0,00320 | 0 | 2 |
| MOZ | LIC | 240 | **0,414** | +2,07% | 0,933 | **−60,2%** | **−63,1%** | 0,00434 | 4 | 4 |
| QAT | HIC | 271 | **0,423** | +0,64% | 0,995 | **−42,7%** | **+31,0%** | 0,00745 | 0 | 2 |
| OMN | n/d¹ | 254 | **0,498** | +1,02% | 0,750 | **−23,7%** | **−41,1%** | 0,00980 | 0 | 3 |
| _(controle)_ UGA | LIC | 104 | 0,653 | +2,02% | 0,659 | −44,4% | −56,6% | 0,00424 | 4 | 4 |
| _(controle)_ COL | LMC | 125 | 0,642 | +0,30% | 0,708 | +4,0% | −42,4% | 0,01179 | 0 | 7 |

¹ `ERI`/`OMN` estão entre as 7 nações sem alvo ILO (`CAF, ERI, OMN, PRK, SAH, TKM, XKX`) e por isso não entram no `by_group`.

**Leitura da tabela.** A necessidade (população) **cresce** em todas (+0,6% a +2,1%). O preço da comida **cai** em 46 das 52 nações (0,475–1,129; **mediana 0,775**, média 0,796). A comida real por habitante **desaba** (−24% a −78%) e a despesa total real desaba **mais** (−41% a −85%) — exceto QAT, onde a renda real subiu e a comida ainda caiu 43% (aí a perna é **oferta**, não renda). Quem tem dinheiro (QAT) e mesmo assim corta comida em 43% está limitado pela **mercadoria disponível**, não pelo bolso; quem perdeu a renda (PSX, LBR, NAM, ERI, MOZ) cai nas duas pontas.

#### 18.2.3 O agregado do portão contra o resto do mundo

| coorte | n | comida real p10 | mediana | despesa real mediana | pop mediana |
|---|---:|---:|---:|---:|---:|
| **no portão** (`food_gate_v2.ratios < 0,975`) | 50 | −60,2% | **−14,6%** | **−41,8%** | +1,08% |
| **fora do portão** | 127 | −32,0% | **+6,3%** | **+10,4%** | +0,25% |

A comida real cai 21 p.p. a mais no portão do que fora dele; a despesa real cai **52 p.p.** a mais. A **perna da renda é a que mais se separa** — e ela é a hipótese (ii) do §15 ligada ao ILO.

#### 18.2.4 Correlações no fecho (52 nações do portão, `food_final30` como alvo; as duas pernas de renda/comida têm n=50)

| métrica de fecho | corr | leitura |
|---|---:|---|
| `satisfaction` | +0,857 | **consequência** da mesma fome; não é causa |
| `gdp_per_capita` | **+0,668** | renda/desenvolvimento é o eixo mais forte |
| `isolated_cities` (sem porto/rede) | **−0,453** | acesso a mercado é o segundo eixo |
| crescimento populacional d90→d365 | −0,275 | necessidade crescendo corrói a margem |
| comida real relativa (d90→d365) | +0,232 | confirma o sentido, mas mede mal o nível |
| despesa total relativa | +0,264 | idem |
| `food_buildings`/hab | −0,153 | capacidade local **não** explica a cauda |
| `food_price_ratio` | **+0,042** | **preço não é a perna** |
| `power_served` | +0,084 | energia não explica |

#### 18.2.5 O que a tabela **elimina** e o que **sobra**

- **(iv) preço — eliminado.** A comida fica mais barata em **46 das 52** (mediana 0,775 do preço do dia 1) e a correlação com o portão é +0,04. Deflação com necessidade não atendida é sinal de **preço que não limpa o mercado**, não de preço alto. O `wheat` mundial (`r3_diag.world_price.wheat.ma30`) fica em 55–66 o ano inteiro (62,7 → 55,2 → 65,7 → 52,4 → 61,9).
- **(iii) logística — confirmado para quem importa.** A tonelagem de comida importada no mundo (`flows.food_import_tons`, média de 30 d) sobe a **337.599 t/dia no d90** e cai para **190.685 t/dia no d365 (−43,5%)**; `world_matched` cai 3.339 → 2.551 t/dia (−24%); o número de embarques de comida (`shipments_food`) sobe 428 → 554/dia (mais embarques, menos tonelada). O isolamento (cidades sem rede/porto) correlaciona −0,45 com o portão. A tonelagem **importada por nação não existe no raw** (§18.6), então essa perna é global, não atribuída.
- **(ii) renda — é a perna que fica para trás.** É a maior separação medida (despesa real −42% no portão vs +10% fora) e o maior correlato estrutural (`gdp/pc`, +0,668). Não é "renda LIC" apenas: QAT (HIC) e ARE (HIC) também entram no portão — a renda que conta é a **renda realizada por habitante**, e ela cai também nos ricos isolados.
- **(i) capacidade agrícola estática — não medível neste raw, e o canal existe.** O `food_chain.agro_output_t` e `food_output_t` saem **0,000 nas 52 nações** enquanto `food_revenue` é positiva em quase todas (LBR 2.802; SAH 10,29; QAT 0,145) e `food_buildings` vai de 2 a 19: o campo da sonda é `capacity × utilization × output_scale` (`c1_world_ai_365.gd:6206-6208`), mas a safra roda pelo **plano de safra** (`agriculture.cpp`, `crop_plan`/`agri_harvests_today`), não por `building.utilization` — **o 0,000 é ausência de série, não produção zero**. E o canal de expansão **existe**: a IA constrói fazenda de comida (`kFood = wheat/rice/maize/potato/soy`, `ai_templates.cpp:76`), com teto de terra (`ai_private.cpp:748`) e decisão por preço/payback. O que falta não é o canal — é o **sinal**: comida deflacionando (mediana 0,775) não paga expansão. Isso conversa com a candidata 5 do §17.12.8 (o gate do R6b não checa insumo/rota) e com o `food_price_anchor` (o fator sai da solvência da fazenda, `food_price_anchor.cpp:22-55`).

**Resposta à pergunta 1:** a produção/importação **não acompanha** a população — mas a decomposição não aponta o preço (cai) nem a capacidade instalada (fraca e não medida). A perna que fica para trás é a **renda/entitlement realizado por habitante** (−42% mediano no portão vs +10% fora; `gdp/pc` corr +0,67), com a **logística mundial** (−44% de tonelada importada a partir do d90) como segunda perna para os importadores, e o **isolamento** como condicionante.

### 18.3 ILO — a assinatura dos quatro que saem

#### 18.3.1 Quem sai e quando

Fora no d365 (`|u_ilo − alvo| > 2 p.p.`, 167/172 dentro): **GHA +2,78**, **COD +2,26**, **GNQ +2,23**, **BDI +2,04**, **TJK +2,01**. `TJK` já estava fora no d90 (**+2,00**) — não é saída nova. `CZE` **volta** (+2,23 → **+0,12**), como o §15.8 previu. BDI/COD entram no último trimestre (d330 → d365: BDI +1,45 → +2,04; COD +1,76 → +3,73); GHA salta **no d364** (+1,56 p.p. em um dia) e GNQ em **d312 e d342** (+1,17 cada).

#### 18.3.2 A conta: força de trabalho × emprego (snapshots de pool: d0, d10, d90, d365)

`u_ilo = 1 − E/L` é **identidade exata** nos quatro snapshots (conferida célula a célula; `status_nation.cpp:587-589` publica `desempregado/força`, sem o fator `(1−inf)` quando `day0_realistic`).

| nação | E0 | L90 | E90 | L365 | E365 | ΔL | ΔE | Δpop | E0/L365 | `u_impl` = 1−E0/L365 | alvo |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| BDI | 525.379 | 537.708 | 526.284 | 557.193 | 540.102 | **+3,62%** | **+2,63%** | +1,63% | 94,29% | **5,71%** | 1,03% |
| COD | 9.873.864 | 10.157.117 | 9.945.681 | 10.516.242 | 10.124.008 | **+3,54%** | **+1,79%** | +1,96% | 93,89% | **6,11%** | 1,47% |
| GHA | 4.436.626 | 4.677.428 | 4.493.634 | 4.827.223 | 4.537.126 | **+3,20%** | **+0,97%** | +1,41% | 91,91% | **8,09%** | 3,23% |
| GNQ | 70.045 | 75.857 | 70.589 | 78.376 | 71.520 | **+3,32%** | **+1,32%** | +1,16% | 89,37% | **10,63%** | 6,51% |
| CZE (contraste) | 956.202 | 983.562 | 934.208 | 953.020 | 925.338 | **−3,11%** | −0,95% | −1,00% | 100,33% | −0,33% | 2,79% |
| UGA (fica dentro) | 2.096.683 | 2.306.936 | 2.119.043 | 2.417.713 | 2.199.006 | +4,80% | **+3,77%** | +2,02% | 86,72% | 13,28% | 7,51% |

**Leitura.** Nos quatro, a força cresce **+3,2% a +3,6%** e o emprego **+1,0% a +2,6%** — o emprego anda com a **população** (+1,2% a +2,0%), não com a força. UGA, que fica dentro do portão, é o caso em que o emprego cresceu quase tanto quanto a força (+3,77% vs +4,80%). A deriva é, portanto, **força crescendo mais rápido que emprego**, e não um choque de separação.

#### 18.3.3 É a assinatura do §15.8? **Não — é outra dinâmica.**

O §15.8 mostrou CZE **oscilando** 2,18%↔5,54% a cada fechamento mensal, sem deriva: o `set_band_years` reimpõe o gradiente, ~33,6 mil pessoas cruzam a fronteira de 8 anos, saem da força e voltam 3–17 d depois. Nos quatro:

- **A força não oscila, cresce.** Não há retorno ao patamar: o d365 é o máximo da série nos quatro.
- **O `u` tem serrilhado de fechamento, mas a deriva é o resíduo dele**, não o pêndulo: BDI cai ~0,004 p.p./dia entre fechamentos e salta em d321/d335/d351; a inclinação média vence os saltos-limpeza.
- **Os saltos grandes coincidem com a recomposição do ESTOQUE INFORMAL, não com a escolaridade.** Em GHA, `informality_rate` cai **79,20% → 50,07% em dois dias (d363→d365)** exatamente quando `u` salta +1,56 e +0,71 p.p.; em GNQ os saltos de d312/d342 vêm com a informalidade mudando 84,88% → 87,57% (d311) e depois 69,39% (d360). O `informality_endogenous` (R6c) move um estoque separado e a métrica ILO **não desconta** informalidade (`published_ilo_rate`, `employment.h:167-176`), então a co-movimentação é esperada — **mas o fluxo informal→emprego/força não é publicado**, logo a atribuição causal desses dois saltos fica pendente da sonda.
- **A composição por escolaridade muda pouco e no sentido contrário:** GHA vai de 56,0/44,0 (nível 0/1) para 58,8/41,2 na força — o nível 0 tem participação *menor* (12,5% vs 14,2%), então o deslocamento de escolaridade **reduziria** `L/pop`, não aumentaria. `L/pop` subiu (13,28% → 13,51%). O canal de escolaridade não é o motor aqui.

#### 18.3.4 O contrato C-MATCH: o **piso** é nível, não taxa

O que o código diz (sem inferência):

- `v0` é o **piso** do contrato de fluxo, publicado pelo seed como `v0 = s_dia × E0 = s_dia × (1−s*) × L0` (`day0_realistic.cpp:577-581`, `employment.h:116-135`).
- O `labor.cpp` **recalcula `v0` a cada tick a partir de constantes do dia 0**: `v0_floor = max(0, day0_service_jobs_ilo + day0_industry_jobs_ilo + day0_agri_jobs_ilo) × separation_day` (`labor.cpp:751-755`). `day0_*_jobs_ilo` é escrito **uma vez** (`day0_realistic.cpp:304-306`) e nunca reescrito (grep em `gdextension/src`: só semeadura e leitura).
- O **match** é taxa (`kMatchRateMonth/kDaysPerMonth`, `c2_match_rate_month`); o **piso** é **nível**. Com L crescente, `v0/L` cai exatamente na proporção do crescimento da força.
- O helper **taxa** já existe e **não tem chamador**: `employment::flow_floor(equilibrio, sep_dia, labor_force)` devolve `sep_dia × (1−s*) × L` (`employment.h:121-126`). O `labor.cpp` usa a versão nível, montada à mão a partir de `day0_*_jobs_ilo`.

A conta para os quatro no d365 (`sep_dia = 0,02/30 = 6,667e-4`):

| nação | `v0` (vagas/dia) | `sep×E365` (separações/dia) | `v0 / sep×E365` | `v_req` para sustentar o alvo | `v0` vs `v_req` | `match×U` no d365 |
|---|---:|---:|---:|---:|---:|---:|
| BDI | 350,3 | 360,1 | 97,3% | 364,2 | **−3,8%** | 427/dia |
| COD | 6.582,6 | 6.749,3 | 97,5% | 6.873,4 | **−4,2%** | 9.806/dia |
| GHA | 2.957,8 | 3.024,8 | 97,8% | 3.114,2 | **−5,0%** | 7.252/dia |
| GNQ | 46,7 | 47,7 | 97,9% | 48,9 | **−4,4%** | 171/dia |

O piso foi dimensionado para o **estoque do dia 0**: em um ano ele cobre **97–98% das separações correntes** e fica **3,8%–5,0% abaixo** do fluxo que sustentaria o alvo. Se a postagem fosse `v0`, `u` convergiria para `1 − E0/L_t` = **5,7% / 6,1% / 8,1% / 10,6%** (BDI/COD/GHA/GNQ) — e o `u` observado (3,07 / 3,73 / 6,01 / 8,75) fica **entre** o alvo e esse valor, como se a postagem estivesse apenas um pouco acima do piso.

**O que NÃO se pode concluir do raw (dito sem maquiar):** `v0` **não é aplicado** como mínimo — `service_flow_floor` só alimenta a declaração `constrained`/`u_implicit` (`labor.cpp:756-764`; `employment::flow_floor` não tem chamador). A postagem real é `posted_cap(caixa, V_ema, salário, buffer)` (`labor.cpp:535-538`). E `service_jobs_posted`, `service_flow_floor` e `service_flow_constrained` são publicados **só** por `get_city_status` (`economy_sim.cpp:6263-6269`) — a sonda de 365 d **não os agrega por nação**. Logo: a deriva é compatível com o piso-nível, mas **qual freio morde (caixa, demanda ou piso) não está medido**. Isso é uma série ausente, não uma hipótese vencedora.

#### 18.3.5 BDI/COD: parte do erro é piso declarado, não deriva

Alvos de BDI (1,03%) e COD (1,47%) estão **abaixo** do equilíbrio mínimo de match (§15.9: `sep/(1+sep) = 1,9608%`). Pelo critério `max(±2 p.p., piso)`, BDI falha por **0,04 p.p.** e COD por 0,26 p.p. — parte do "desvio" é o **piso declarado** que já estava no §15.9, não a deriva nova. TJK (+2,01) é o mesmo caso, inalterado desde o d90.

**Lista declarada do piso (06/12/2026).** A lista do §15.9 — TJK, QAT, NER,
THA e SLB — passa a incluir **BDI** e **COD**: os dois têm alvo ILO abaixo de
`sep/(1+sep) = 1,9608%` e o resíduo `piso − alvo` é estrutural e declarado,
não erro de calibração. O critério de leitura neles é `max(±2 p.p., piso)`,
como nos outros cinco.

### 18.4 Correções candidatas (derivadas do dado; **ranqueadas**, nada implementado)

Critério de ranking: fidelidade à doutrina (dado real no dia 0; a simulação **sustenta** a estrutura, não calibra contra o alvo) e custo/risco.

1. **C-MATCH-FLOOR-RATE — o piso como taxa, não nível.** `v0_t = sep_dia × (1 − s*) × L_t` (ou declarar `constrained` contra esse fluxo, em vez de E0). O helper **já existe e está sem chamador**: `employment::flow_floor` (`employment.h:121-126`) — é trocar a montagem à mão do `labor.cpp:751-755` pela chamada com `pop.labor_force`. É correção de **contrato** (mesma natureza do C-MATCH-TIME): não usa constante nova, não mexe no caminho OFF, e o teste `ESCALA 15.7 C-MATCH-TIME` cobre o ramo. *Fidelidade alta; risco baixo; 1 arquivo (`labor.cpp`) + teste.* **Status (06/12/2026): implementada em `dd7eeee1` — ver §18.8.**
2. **Publicar as séries ausentes (§18.6) — só medição.** Sem `service_jobs_posted`/`constrained` por nação, comida consumida/necessidade por nação/dia, safra por nação e importação por nação, **qualquer** correção do FOOD/ILO é calibração às cegas. *Fidelidade máxima (não inventa número); risco zero de trajetória; custo: 1 sonda.*
3. **§15.8 candidata (1) — preservar o nível da célula no fechamento mensal.** Já declarada no §15.8 para CZE; remove a saída/volta da força e, com ela, parte da injeção de `L` que hoje vira desemprego. *Fidelidade alta (dado = anos de estudo reais); risco médio (toca `cohorts`); precisa do 90 d antes/depois.*
4. **Demanda formal (R6b Parte B).** É o canal "natural" já prometido para a perna da renda: emprego formal respondendo à demanda. É o bloqueador declarado dos flips do R6b/c/d — e é a mesma perna que o FOOD aponta (`gdp/pc` corr +0,67). *Fidelidade alta; risco alto; fora desta leva.*
5. **Acesso a mercado (candidata 1 do §17.12.8) + factibilidade no gate do R6b (candidata 5).** Orçamento de embarques derivado de porto/frota e checagem de insumo/rota no build. Explica a perna de logística (−44% de tonelada importada) e o isolamento (−0,45). *Fidelidade alta; risco médio; já mapeada.*
6. **NÃO mexer** em `kNeedPerCapita`, `kProductionMarginFloor`, no limiar 0,975 do portão nem no `share_food_hfce`. Nada nos dados sustenta calibrar contra o alvo: o preço cai, a capacidade local não explica a cauda e o piso de margem não é a causa (§17.12.6).

### 18.5 Veredito: **não bloqueia o flip; obriga a declarar o resíduo e a corrigir o contrato**

**Não bloqueia** pelos critérios que o gate de 365 d cobra hoje (R1.md:620: comida **≤97/179**, falências **≤3**, drift **<0,03**, **0** violações). O run do núcleo fecha **52/179**, **0** falências, drift **−0,001336**, **0** violações — passa com folga em todos. Além disso, o FOOD **melhorou** em relação aos cinco 365 d anteriores (52 vs 54–55) — não há regressão a bloquear.

**É resíduo estrutural de longo prazo, com três condições declaradas:**

1. **A deriva é estável e reprodutível** (seis runs, mesmas faixas), **lenta no ano 1** (FOOD em patamar 0,87–0,91 desde o d180; ILO 170/172 até o d300) e **não composta por um choque**. Mas ela **não é desprezível em regime**: o viés do grupo LIC cresce **+0,64 p.p. em um ano** (0,44 → 1,08) e a cauda do FOOD adensa ~1 nação/11 dias no fim. **Projeção declarada (não medida):** mantida a inclinação, o viés LIC chega a ~1,7 p.p. no ano 2 e mais nações cruzam a banda por nação. O flip do núcleo pode passar, mas **nenhuma alegação de estabilidade plurianual está provada**; isso tem de ir escrito no gate.
2. **O canal de correção natural existe e está agendado**: FOOD → leva B da logística (§17.12.8 candidata 1) + factibilidade do R6b (candidata 5) + o sinal de preço hoje invertido; ILO → demanda formal do R6b (Parte B) + §15.8 candidata (1) + o contrato do piso (correção 1). Nenhum deles exige calibrar contra o alvo.
3. **A correção 1 (piso como taxa) e a 2 (séries) devem ir junto do flip**, porque são baratas, de doutrina e sem elas o ano 2 é medido às cegas. A correção 1, em particular, é a única em que o contrato atual está **errado por construção** (piso nível vs alvo taxa) e não apenas "a calibrar".

**Recomendação honesta:** liberar o flip do núcleo com o resíduo declarado (FOOD ≤ 52/179 no ano 1, ILO 167/172 com 2 dos 5 abaixo do piso §15.9), **desde que** (a) o gate passe a publicar contagem ILO de 365 d explicitamente, (b) a correção 1 entre no mesmo pacote, (c) a sonda publique as séries do §18.6, e (d) o próximo gate seja de **2 anos** (`--days=730`) — é o único que decide se o resíduo é estacionário ou acumulativo. Se o dono exigir 170/172 no d365 **antes** do flip, então **bloqueia** para GHA/GNQ/COD/BDI e a correção 1 vira pré-requisito.

### 18.6 Séries ausentes (o que o raw **não** publica — e que decide as perguntas)

1. **Rácio de comida por nação e por dia** (`p_consumed/p_need`, `trajectory_digest.gd:92-114`). `food_series` publica só a lista de `below`, os 5 piores, média e mediana (`c1_world_ai_365.gd:4325-4374`) — a matriz 179×365 (≈65 mil floats, 1,6 MB) não existe. Sem ela, a trajetória por nação da cauda não é observável.
2. **Safra/produção de comida por nação** (t/dia). `food_chain.agro_output_t`/`food_output_t` leem `capacity×utilization×output_scale` e saem 0,000 nas 52; a safra real passa por `crop_plan`/`agri_harvests_today`.
3. **Importação de comida por nação** (t/dia). Só existe a tonelagem **mundial** (`flows.food_import_tons`) e o contador de embarques.
4. **Força de trabalho / emprego / desemprego por nação e por dia.** `status_nation.cpp:37-69` publica os três, mas `_r5_nation_row` (`c1_world_ai_365.gd:2653-2720`) **não os copia** — só os 4 snapshots de pool (d0/d10/d90/d365) têm `labor_force/employed/unemployed` (`:2794-2805`). Foi com eles que a §18.3.2 foi feita; a série diária permitiria separar o serrilhado da deriva dia a dia.
5. **`service_jobs_posted` / `service_flow_floor` / `service_flow_constrained` por nação.** Publicados só em `get_city_status` (`economy_sim.cpp:6263-6269`); a sonda não agrega. É a série que decide se o freio é caixa, demanda ou piso.
6. **Preço da comida por nação ao longo do ano.** Só existe `food_price_ratio` no fecho (P365/P1) e o `wheat.ma30` mundial.
7. **Desemprego por escolaridade** (só `underemployment_by_level` é publicado).

**Status (06/12/2026, PARTE 2).** As sete séries e a massa salarial/renda
passaram a ser publicadas em `r5_diag.series[].nations[]` (`--r5-diag`), por
nação/dia — nomes e fontes no §18.9. A correção do `agro_output_t` (safra
real via `crop_plan`/`agri_harvests_today`, não
`capacity × utilization × output_scale`) entrou junto. Publicação apenas:
`sim_unit_tests` 450/450 e o gate OFF 10 d `trajectory=d5365133…` não mudam
(§18.9).

### 18.7 Reprodutibilidade

Sem Godot. Só leitura do raw (367,6 MB) com streaming por seção (o `r5_diag` tem 364 MB e não cabe em `json.loads` inteiro). Nesta máquina `python` = `C:\Users\artur\AppData\Local\Python\bin\python.exe` (o alias do WindowsApps não resolve):

```
python G:/opengs_tmp/r6/p18_extract.py      # food_series/food_chain/r3_diag + r5.csv (65.335 linhas)
python G:/opengs_tmp/r6/p18_pools.py        # pools_nation.csv (d0/d10/d90/d365, 179 nações)
python G:/opengs_tmp/r6/p18_food6.py        # pernas por nação, deflator mundial, portão vs resto
python G:/opengs_tmp/r6/p18_ilo3.py         # contagem ±2 p.p. por dia
python G:/opengs_tmp/r6/p18_v0.py           # E0/L, u_impl, v0/sep·E
python G:/opengs_tmp/r6/p18_prev.py         # os cinco 365 d anteriores (food_gate)
```

Saídas em `G:/opengs_tmp/r6/p18_out/`. Este diagnóstico **não alterou nenhum outro arquivo do repo**: `data/definitions/`, `project.godot`, `docs/economy_ai/decisions.json` e o núcleo C++/GDScript **intocados**; nenhum flip, nenhuma rodada. A alteração pendente que já existia em `docs/economy_ai/decisions.json` no worktree **não** foi incluída no commit.

### 18.8 Status da correção 1 — C-MATCH-FLOOR-RATE (implementada 06/12/2026, commit `dd7eeee1`)

**O que mudou.** O único ponto de código é o chamador em `labor.cpp` (fluxo `day0_realistic`): no lugar de montar `v0 = sep_dia × (day0_service_jobs_ilo + day0_industry_jobs_ilo + day0_agri_jobs_ilo)` — o estoque congelado do dia 0 —, usa o helper que já existia e estava sem chamador, `employment::flow_floor(equilibrium_formal, separation_day, pop.labor_force)` = `sep_dia × (1 − s*) × L_t`. No dia 0 a taxa reproduz o nível do seed (`sep × E0`); depois o piso acompanha a força do dia e `u* = 1 − v/(sep × L_t)` continua em `s*`. Sem constante nova, `employment.h` intocado, caminho OFF byte a byte.

**Testes.** Dois casos novos: `ESCALA 18.4 C-MATCH-FLOOR-RATE: piso por taxa acompanha L e u nao deriva` (`test_employment.cpp`; proporcionalidade a `L_t` nos anos 1–3, `u* = s*`, contraprova do piso-nível derivando) e `ESCALA 18.4 C-MATCH-FLOOR-RATE: piso do dia acompanha L_t` (`test_day0_realistic.cpp`; o `labor_day` publica piso proporcional a `pop.labor_force`, `service_flow_u_implicit = alvo`, sem `constrained`). Suíte `sim_unit_tests` **450/450 casos, 21.313 asserções, 0 falhas** (`G:/opengs_tmp/r6/`).

**Provas de mundo sob o lock:**

| prova | resultado |
|---|---|
| OFF 10 d (`c1_world_ai_365`) | `trajectory=d5365133…` (pin, byte-igual) |
| RT OFF 31 = 30+1 | save `7f53cd2e…`/status `634fabfe…` (pins v47, 0 diffs) |
| RT ON 2 d núcleo (sem `day0_goods`) | straight × split 0 diffs; save `9f9098ca…`/status `60c2be88…` |
| sonda ON 10 d núcleo (`day0_probe --nations=all`) | `G:/opengs_tmp/r6/v0fix_on10.json`: **172/172** dentro de ±2 p.p.; ILO global **5,4217%** vs alvo **5,3044%** (+0,117 p.p., o mesmo valor do §15.7) |

**Resíduo declarado.** Esta leva mede só o 10 d: o efeito da correção na deriva lenta do ILO (contagem 170/172 em d90–d300 e os 5 fora no d365, §18.3) **não está medido** e fica para o gate de 90/365 d — a correção 1 muda o contrato do piso, não a calibração, e a alegação plurianual do §18.5 segue valendo até a medição. Sem flip/merge/push.

### 18.9 Séries publicadas na PARTE 2 (06/12/2026) — nomes no raw

Com `--r5-diag`, cada linha `r5_diag.series[].nations[]` de `c1_world_ai_365`
passa a levar as sete séries do §18.6 e a massa salarial/renda, por nação/dia.
A publicação é só de leitura: nenhum campo entra no tick, no save ou no
`trajectory_sha256`.

| # | campo no raw | fonte | sentinela |
|---|---|---|---|
| 1 | `food_ratio` (+ `food_need_t`, `food_consumed_t`) | `light.p_consumed/p_need` (a mesma conta de `TrajectoryDigest.food_ratios`) | -1 se a nação não está no status leve; necessidade 0 vale 1,0, como no portão |
| 2 | `harvest_today_t`, `production_year_t` | `get_agriculture_status` → `crops[].delivered_today_t` / `production_year_t` (safra real por `crop_plan`) | -1 sem `get_agriculture_status`; 0 sem safra local |
| 3 | `food_import_t` | `get_city_columns().food_import_t` = Σ `city.imported` dos produtos alimentares | -1 sem colunas |
| 4 | `labor_force_day`, `employed_day`, `unemployed_day` | `light.p_labor_force`/`p_unemployed` (`employed_day = max(0, L−U)`) | -1 sem status leve |
| 5 | `service_jobs_posted`, `service_flow_floor`, `service_flow_constrained` | `get_city_columns()` (só com `rework.services_demand` ON); `constrained` = nº de cidades com a flag | -1 com `services_demand` OFF |
| 6 | `food_price` | `light.m_price/m_stock` ponderado por `max(1, estoque)`, a mesma conta de `_food_price_by_nation` | -1 sem preço |
| 7 | `unemployment_by_level`, `labor_force_by_level` | `get_city_columns().unemployed_l0..l2` / `labor_force_l0..l2` | 0 quando a força do nível é 0 |
| — | `wage_income`, `disposable` | `get_city_columns()` = Σ `pop.wage_income` / `pop.disposable` | -1 sem colunas |

O `food_chain.agro_output_t` (fecho) também passou a sair da safra real
(`delivered_today_t` somado nos produtos alimentares), não de
`capacity × utilization × output_scale`; `food_output_t` continua a saída
industrial de comida processada. A lista declarada do piso (§15.9/§18.3.5)
passa a incluir BDI e COD.

### 18.10 Flip do núcleo (06/12/2026) — nove flags no default, `day0_goods` fora

O dono autorizou o flip do núcleo da ESCALA (QA `docs/economy/rework/qa/qa_escala.md` §36–§42, HEAD `6bcadacb`). `rework.json` passa a `true` em `services_demand`, `day0_realistic`, `informality_endogenous`, `underemployment`, `investment_endogenous`, `investment_endogenous_industry`, `service_tail_aggregate`, `basket_reanchor` e `food_price_anchor.enabled`; `day0_goods` fica **`false` explícito**. A chave do investimento industrial é a de topo que o loader lê quando `investment_endogenous` é booleano (`definitions_loader.cpp:927-941`; o CLI a chama `--investment-industry`); ela e `service_tail_aggregate` estavam ausentes do JSON. `false` explícito em qualquer flag volta ao caminho OFF byte a byte.

**Pins medidos sob o lock (`G:/opengs_tmp/r6/flip_*`, guarda 6 GB):**

| prova | resultado |
|---|---|
| 10 d DEFAULT (`--days=10 --r5-diag`, sem flags) | `trajectory=b0d2a9c5…`; drift −0,003692; comida v2 0/179; 0 falências/0 violações/0 travados; pico 1,18 GB |
| 10 d LEGADO (nove flags `false` explícitas) | `trajectory=d5365133…`; drift −0,003502; pico 1,15 GB |
| RT DEFAULT 2 d straight × split | save `6dc63cd8…`/status `44722916…`; 0 diffs; 44,74 MB; H5 `applied=0,69`, `solvency=0,4375` (NED) |
| RT DEFAULT 31 = 30+1 | save `2a94a28b…`/status `3a0dc9b4…`; 0 diffs; 46,88 MB |
| RT LEGADO 31 = 30+1 (nove flags `false`) | save `7f53cd2e…`/status `634fabfe…`; 0 diffs; 41,63 MB |

**O `9f9098ca`/`60c2be88` do §42 é outro mundo.** Aquele pin foi medido no QA sem `food_price_anchor` e sem `basket_reanchor` (o log do RT mostra `H5 ancora enabled=0`). Ele continua reproduzível com `--food-price-anchor=0 --basket-reanchor=0`, mas **não** é o default das nove flags: o default pós-flip é `6dc63cd8…`/`44722916…` no 2 d e `2a94a28b…`/`3a0dc9b4…` no 30+1. Os dois hashes vivem lado a lado na régua; esta nota corrige a leitura do §42.

**Resíduos declarados.** O v0 (`dd7eeee1`) é **declarativo**: alimenta só `service_flow_floor`, `service_flow_constrained` e `service_flow_u_implicit`; o posting segue em `posted_cap` e o mundo de 365 d é **bit-idêntico** ao pré-v0 (`a78439e3`). Portanto o flip **não** melhora o ILO: a contagem 170/172 de d90 a d300 cai a **167/172** no d365, com viés LIC de +0,442→+1,081 p.p. (§18.1/§18.3), e a comida fecha **52/179** no ano (34/52 com `final30<0,7`; 19 com `gate_day≤90`, 33 com `gate_day>90`; §18.2/§40). Nada calibrado: `sim_constants.h` intocado; `project.godot` e `decisions.json` não entram no commit.


## 19. USINAS DE ENERGIA — dado real, insumo no mercado e o balanceio do gás (desenho, 08/12/2026)

**Nota de escopo.** Só desenho; nenhum código, dado, cena ou commit de código foi alterado. Worktree `G:/projetos/opengs-wt-r6`, HEAD `ecc60e93` (P2 da extração de gás/fosfato). A direção do dono (08/12/2026) é “precisa criar as usinas de energia né para balancear e usar o gás”. O desenho completo, com as contas e as fontes, está em `G:\opengs_tmp\r6\power_design.md`; esta seção é o registro no padrão do rework. Onde um número não existe, esta seção diz que não existe; nenhum número foi calibrado contra o alvo do gate.

### 19.0 Resposta curta

1. **Dado real:** Ember 2024 (já em `national_demand.json`): mundo **31.519,1 TWh**; carvão **10.449,6**, gás **6.712,7**, hidro **4.436,7**, nuclear **2.812,2**, solar **2.817,3**, eólico **2.690,0**, óleo **865,6**, biomassa **644,8**, outros **90,2** TWh. Com heat rates reais: gás **1.141,2 Mt/ano = 1.585 bcm** (faixa pedida 1.400–1.700 fecha com 0,15–0,18 t/MWh); carvão **4.702,3 Mt/ano = 12,88 Mt/dia**; urânio **70,3 kt/ano** (fecha ~67 kt com 2,4–2,6 × 10⁻⁵ t/MWh).
2. **Modelo:** a usina **já existe** como `PowerPlant` (E2/E3), semeada por cidade×fonte, com obra, dono, capex, despacho, preço e racionamento. Falta a **massa real de combustível** e o insumo no `posted/matched` do rework. `electricity` **não** vira bem: é fluxo local (`served_mwh`), já consumido pela cidade. Hidro/solar/eólico ficam como capacidade sem insumo (já estão no modelo); deixá-las fora erraria o mix e o combustível.
3. **Empregos:** 0,4 emprego/MW dá **1.321.769 empregos** para 3.286.921 MW e **129 empregos/TWh** — sanidade mundial ok para O&M. Por fonte, a faixa real é **100–150/TWh carvão, 50–90 gás, 60–120 nuclear, 40–100 hidro, 20–50 solar/eólico O&M**; o valor uniforme superestima solar/eólico e subestima carvão/nuclear. O `plant.wage = 20,0` atual é **362× o salário do mundo** (0,0553 XGS/dia) e precisa ser ancorado antes de contar emprego.
4. **Integração:** o combustível é comprado no `phase_power_settle`, **depois** de production/national/world/trade; o comércio nunca vê a demanda e a usina “importa” com prêmio 1,5×. O desenho move a **demanda para antes do production/trade** (posto nacional/mundial), deixa o despacho onde está e a liquidação depois. Com gás real, a demanda postada sobe de **278.745 t/dia para ~1,56 Mt/dia** (5,6×; 24,5% de 6,36 Mt/dia; faixa 1,41–1,64 Mt/dia). O risco de gate é alto: o combustível a gás custa ~2,1 XGS/MWh (nível de bens) contra tarifa de 0,0316 XGS/MWh (nível de salário); sem contrato de unidade, a conservação não fecha.
5. **Plano:** **P0** auditoria/unidade (10 d, OFF byte-idêntico); **P1** demanda de combustível no dia (10 d); **P1b** rede nacional v1 (contrato do pool + status + teste, 10 d); **P2** seed de urânio (10 d); **P3** contrato de liquidação (10 d); **P4** emprego/salário (10 d); **P5** carvão/óleo/biomassa re-ancorados (v1 completa, 10 d + 90 d); **P6** prédio no mapa/construção (10 d). O flip só depois do 90 d.
6. **Rede nacional (direção do dono, 08/12/2026):** a mecânica já existe no núcleo desde o E3/D-116 — cidade **conectada** compartilha o pool nacional, **parcial** troca até `line_mw`, **isolada** roda só com geração local. A v1-básica (§19.4.1) fecha o contrato, o agregado no status, o teste de invariante e o dado real de “conectada” (WDI em `access_losses.json`, CC BY 4.0); **sem** transmissão nova, perda por distância ou interconexão internacional nova.

**Recomendação de escopo:** v1 mínima = **gás + urânio reais** (o pedido do dono), carvão/óleo/biomassa no caminho legado, `electricity` como fluxo, sem novo tipo de prédio na economia. v1 completa = todos os combustíveis reais + re-âncora de carvão/óleo/biomassa + liquidação/tarifa + emprego no mercado + prédio no mapa. **O carvão não pode entrar na v1:** o seed é 258,5 t/dia e a demanda postada já é 106,9 kt/dia (413× o seed); com a usina seriam 3,64 Mt/dia (14.000× o seed).

### 19.1 O que já existe e o que falta

| peça | onde | o que é hoje |
|---|---|---|
| entidade usina | `sim/power.h`; `sim_types.h` (`PowerPlant`) | `id, city_index, fuel, mw, owner_nation, capex, opex_per_mwh, jobs, wage, built_day, initial, generated_mwh, day_avail_mw, day_cost, cf_base` |
| fontes | `sim/power/plants.cpp:21-23` | `hydro, solar, wind, coal, gas, oil, nuclear, biomass, other` |
| seed | `power_plants_2026_scaled.json`; `core/economy/power_service.gd` | 36.031 usinas / 10.349.013 MW / 825 cidades / 176 nações (GPPD ~2021 escalonado à Ember 2024–2025; escala pela fração simulada) |
| ancoragem | `national_demand.json` | demanda/geração Ember por nação (175 com dado; 31.512,8 TWh de demanda) |
| despacho | `sim/power/grid.cpp` (`phase_power`) | mérito por custo marginal; rede nacional/parcial/isolada; interconexões; racionamento; preço |
| combustível | `sim/power/retail.cpp:147-170`; `power_params.json` | `tons = generated_mwh × fuel_t_per_mwh`; estoque local; resto “importado” com prêmio 1,5×; `market.effective += tons` |
| preço | `sim/power/grid.cpp:599-623`, `:1416-1424` | `day.cost = anchor × fuel_cost + opex`; tarifa = custo médio ÷ (1 − 0,55) + escassez |
| emprego | `sim/power/plants.cpp:124-125`, `:600-601` | `jobs = mw × 0,4`; `wage = 20,0`; folha creditada direto às famílias (`retail.cpp:184`) |
| obra | `sim/power/plants.cpp:650-734` | `CONSTRUCTION_POWER_PLANT`, 180 dias, capex por MW |
| save/status | `sim/save/power.cpp`; `power` | bloco `power` aditivo; geração por fonte, servido, tarifa, racionamento, importação, conta/PIB |

**Medido no default de 10 d (`postmerge_r6_default10.json`):** 28.001.320,5 MWh/dia; 27.989.815,9 servidos (99,61%); tarifa 0,0316 XGS/MWh; conta 2,08% do PIB (p50 1,36%, p90 7,57%); 3.286.921 MW; `power_cash = 0`.

**O que não existe:** (1) massa real de combustível (`fuel_t_per_mwh` está em t/kWh); (2) combustível no comércio (compra depois de trade); (3) seed de urânio (235 jazidas, 0 minas; consumo ~18,9 t/ano); (4) carvão com escala (seed 258,5 t/dia vs 106,9 kt/dia postados); (5) salário da usina no nível do mundo (`20,0` vs `0,0553`).

### 19.2 Dado real: geração 2024 e massa de combustível

Fonte: **Ember, Yearly Electricity Data** (CC BY 4.0), já versionado em `national_demand.json`. O `meta.checks` fecha: demanda 31.512,783 TWh, geração 31.519,118 TWh, delta −6,335 TWh (importação/exportação e arredondamento); 175 nações com dado; 1 sem (TLS). Nada inventado.

| fonte | TWh/ano | part. | heat rate (t/MWh) | massa (Mt/ano) | massa (kt/dia) |
|---|---:|---:|---:|---:|---:|
| carvão | 10.449,6 | 33,15% | **0,45** (0,35–0,50) | 4.702,3 | 12.883,1 |
| gás | 6.712,7 | 21,30% | **0,17** (0,15–0,18) | 1.141,2 | 3.126,5 |
| hidro | 4.436,7 | 14,08% | 0 | 0 | 0 |
| nuclear | 2.812,2 | 8,92% | **2,5 × 10⁻⁵** (2,4–2,6) | 0,0703 | 0,193 |
| solar | 2.817,3 | 8,94% | 0 | 0 | 0 |
| eólico | 2.690,0 | 8,53% | 0 | 0 | 0 |
| óleo | 865,6 | 2,75% | **0,23** (0,21–0,24) | 199,1 | 545,4 |
| biomassa | 644,8 | 2,05% | **0,60** (0,6–0,8) | 386,9 | 1.059,9 |
| outros | 90,2 | 0,29% | 0,40 | 36,1 | 98,8 |
| **total** | **31.519,1** | 100% | — | — | — |

**Conferência de ordem de grandeza (o teste do pedido).** Gás: 6.712,7 TWh × 0,17 t/MWh = **1.141,2 Mt/ano**; a 0,72 t/bcm, **1.585 bcm/ano** (0,15 → 1.398; 0,18 → 1.678) — a faixa **1.400–1.700 bcm** é exatamente 0,15–0,18 t/MWh. Carvão: **4.702,3 Mt/ano = 12,88 Mt/dia** (faixa 0,35–0,50 → 3,66–5,22 Gt/ano); o 0,35 do código atual é ~51% de eficiência com carvão de 20 GJ/t, fora da faixa real (28–42%). Urânio: **70,3 kt/ano** (2,4–2,6 × 10⁻⁵ → 67,5–73,1 kt) — fecha ~67 kt. Óleo 199,1 Mt/ano; biomassa 386,9 Mt/ano. **Todas as ordens de grandeza fecham.**

**O que a simulação gera hoje (medido).** 28.001.321 MWh/dia = **10,22 PWh/ano = 32,4%** dos 31,52 PWh da Ember. Massa com o heat rate de dado: **gás 1.282.274 t/dia** (468,0 Mt/ano = 650 bcm/ano); **carvão 3.641.521 t/dia** (1,329 Gt/ano); **urânio 64,7 t/dia** (23,6 kt/ano); óleo 195.454 t/dia; biomassa 384.094 t/dia. A massa de gás da simulação é 41% da real (a participação do gás na geração da simulação é maior: 27% contra 21%); a de carvão é 28%; a de urânio é 34%. É a mesma família da fração populacional, não um número novo.

**Urânio — o dado que falta.** O bem `uranium` existe (`goods.json:304`), 235 jazidas em `deposits.json` e a reserva em `reserve_calibration.json:243` (5,9 Mt U; OECD-NEA/IAEA Red Book). **Não há produção semeada:** `extraction_production_2024.json` não tem urânio e `build_extraction_seed.py` não o semeia; o consumo atual é ~18,9 t/ano. Fonte para a produção 2024: **World Nuclear Association — World Uranium Mining Production** (página pública) e **OECD-NEA/IAEA Red Book** (o mesmo já citado na reserva). Top produtores 2024: KAZ ~43%, CAN ~15%, NAM ~9%, AUS ~7%, UZB ~6%, RUS ~5%, NER ~4%, CHN ~3%, USA ~1%, UKR ~1%, IND ~1%, ZAF ~1%. A distribuição interna usa as **shares de reserva** já versionadas (regra declarada, sem constante nova), como gás/fosfato fazem com a participação de produção. Se a licença do Red Book não permitir derivados, o seed usa só os países com produção publicada na WNA e declara a lacuna; nenhum país é inventado.

**Empregos por TWh.** Faixas de O&M direto: carvão 100–150; gás 50–90; nuclear 60–120; hidro 40–100; solar/eólico 20–50; óleo 50–100; biomassa 100–200 (US DOE USEER 2024; Eurostat; ILO; IEA WEE só como citação). O `0,4/MW` atual dá 1.321.769 empregos e **129/TWh** — sanidade mundial ok, mas a distribuição por fonte está errada (solar 207, eólico 130, nuclear 54). A tabela por fonte (0,15–1,2 emprego/MW) dá 1.520.298 empregos e **149/TWh**, também na faixa. O `wage = 20,0` é **362×** o `salary_day_xgs` (0,0553): a folha de 1,32 M empregos × 20 = 26,4 M XGS/dia contra ~0,88 M XGS/dia de receita; o `pay_ratio` paga uma fração e o resto vira “perda do setor”. **Recomendação:** `wage = salary_day_xgs` na v1; fatores por fonte na v1 completa.

### 19.3 O defeito de unidade e o contrato bens/salário

**`fuel_t_per_mwh` está em t/kWh.** `0,00018` t/kWh = 0,18 kg/kWh = **0,18 t/MWh**; o real é 0,15–0,18 t/MWh. Carvão `0,00035` t/kWh = **0,35 t/MWh** (real 0,35–0,50); nuclear `2 × 10⁻⁸` t/kWh = **20 g/MWh** (real 24–26 g/MWh). O erro é **×1.000**. Consequência medida: a geração a gás (7,54 M MWh/dia) consome hoje **1.358 t/dia**; com o fator correto, **1,28 Mt/dia** (×944). O urânio consome **18,9 t/ano**; correto, **23,6 kt/ano** (×1.250). O carvão consome **2,83 kt/dia**; correto, **3,64 Mt/dia** (×1.286). **O “gás sem uso energético” e o “urânio sem consumidor” são o mesmo defeito de unidade**, não ausência de modelo.

**O segundo contrato: combustível em XGS de bens, tarifa em XGS de salário.** O D-118 pôs a energia na unidade salário-dia (`price_floor`, `opex`, `capex`, `salary_day_xgs`), mas o combustível continua comprado no mercado de bens e pago em `tons × price` (`retail.cpp:150-169`). Os dois XGS não são iguais: 1 XGS de bens ≈ US$ 6 (trigo 40 XGS/t × US$ 250/t); 1 XGS de salário ≈ US$ 4.900 (0,05 XGS/dia × US$ 247/dia); razão ~1/817 (~0,0012). O `grid.cpp:621-623` usa `anchor × fuel_cost`, com `anchor = salary_day_xgs = 0,0553` — isso não é a razão bens→salário; é o salário diário. Com o fator de massa atual (1.000× menor), o termo é ~0,0003 XGS/MWh e o erro fica escondido. Com o fator correto, o gás a 12,45 XGS/t custa **2,12 XGS/MWh** (a 30, **5,1**) contra tarifa de **0,0316**; o `pay_ratio` pagaria 1–2% do combustível, o estoque sairia do mercado do mesmo jeito e a conservação não fecharia.

**Recomendação de contrato (P3):** **U1** (recomendada) manter a tarifa no nível salário e converter o pagamento do combustível pela **razão de nível de preços bens/salário derivada do mundo** (não pelo `salary_day_xgs`), com o fator no save/status; a usina paga o combustível no mesmo nível da tarifa e o produtor recebe o valor convertido; a soma zero fecha. **U2** manter o combustível em bens e separar a tarifa em componente de combustível (XGS de bens) + O&M/salário (XGS de salário). **Não recomendado:** multiplicar o combustível por `salary_day_xgs` e chamar isso de conversão (o que o código faz hoje).

**v1 mínima pode ser “demanda só”:** corrigir a massa e postar a demanda, mas manter a liquidação legada (com `pay_ratio` e perda declarada) até o P3; o gate mede massa, produção, preço e cobertura, e a conta do setor é resíduo declarado, não alvo. A v1 completa só liga a liquidação depois do P3.

### 19.4 Modelo: usina como prédio, eletricidade como fluxo, v1 mínima × completa

**A usina já é um prédio econômico.** `PowerPlant` tem cidade, dono, capex, O&M, empregos, salário, obra (`CONSTRUCTION_POWER_PLANT`, 180 d) e um registro por cidade×fonte. A colocação **visual** no mapa é uma **vista** desse registro (o mapa lê `power_plants_2026_scaled.json` + coordenadas da cidade, como os ícones de recurso). **Não criar um segundo `Building` para usina na v1**: duplicaria capacidade, dono, obra e combustível, e quebraria o save. O prédio no mapa, no estilo Geopolitical Simulator, entra no P6 como marcador/lote da mesma entidade; a construção do jogador/IA já existe (`build_power_plant`).

**`electricity` não deve ser um bem.** A eletricidade é fluxo não estocável, com rede nacional, despacho por mérito, preço por rede e racionamento; o E2/E3 já modela isso. Transformá-la em `product` em `goods.json` traria estoque, preço de mercado, frete, BOM e comércio — e quebraria a distinção entre geração e consumo. A cidade já “consome” via `served_mwh` (`power_service_factor` na indústria/serviços/emprego, `stress` etc.). **Recomendação:** manter `electricity` fora de `goods.json`; se o dono quiser um número na cidade, publicar `electricity_served_mwh` no status. **Não há sumidouro exógeno na v1:** a demanda da cidade é endógena (renda, acesso, perdas, indústria/serviços); o `demand_base_mwh` da Ember é âncora de dado, não sumidouro.

**Hidro/solar/eólico.** Já estão no modelo como capacidade sem insumo (CF por fonte, PVOUT mensal, vento GWA). **Ficam na v1**; deixá-las fora mudaria o mix e faria a massa de combustível ser calculada sobre uma geração errada. O que não entra na v1 é o combustível real delas (não têm) e a obra nova com CF de sítio (D-122, já implementada para a capacidade nova; o parque do ano-base é calibrado pela Ember).

| item | v1 mínima (recomendada) | v1 completa |
|---|---|---|
| combustível com massa real | **gás e urânio** | gás, urânio, carvão, óleo, biomassa |
| carvão/óleo/biomassa | caminho legado (declarado) | re-ancorados à produção real 2024 |
| `electricity` | fluxo (`served_mwh`), sem bem | idem |
| hidro/solar/eólico | capacidade sem insumo | idem + obra nova D-122 |
| demanda de combustível | posta antes de production/trade, no nível nacional/mundial | idem + contrato de suprimento/estoque estratégico |
| liquidação | legada, com resíduo declarado | U1/U2 (combustível e tarifa no mesmo nível) |
| emprego | 0,4/MW; `wage = salary_day_xgs` | fatores por fonte; integração ao mercado de trabalho |
| prédio no mapa | não (a entidade já existe) | marcador/lote + construção jogador/IA |
| IA | não constrói usina nova (já existe o caminho de crise) | gate de infra por déficit de energia |

**Por que o carvão não entra na v1.** O seed é **258,5 t/dia** (`extraction_2025.json` → `world_targets_t_day.coal`); a demanda postada no d90 já é **106.924 t/dia** e o `matched` 5.489 t/dia — o mercado já opera 413× o seed. A usina a carvão com massa real pediria **3,64 Mt/dia** (14.100× o seed). Sem re-ancorar o carvão à produção real (24,7 Mt/dia) e sem medir aço/cimento, ligar a massa real de carvão **quebra** o mercado. O gás é o pedido do dono e o único com capacidade já re-ancorada (6,36 Mt/dia); o urânio é pequeno e global (65 t/dia) e pode ser semeado com a WNA. Essa é a v1 honesta.

#### 19.4.1 Rede elétrica nacional v1-básica (direção do dono, 08/12/2026)

**Mecânica v1.** A eletricidade gerada entra no **pool da rede nacional** do país. Cidade/região **conectada** compartilha: a sobra de uma cobre a falta de outra (mérito sobre o pool, rateio **pro rata pela demanda**, preço único da rede). **Parcial** troca até `line_mw`; **isolada** roda só com a geração local e o excedente não é exportado. Nação com acesso total < 60% não declara operador: todas ficam isoladas. **Sem capacidade de transmissão nova, sem perda por distância e sem interconexão nova entre países na v1**; a perda é a T&D do país já no dado (WDI `EG.ELC.LOSS.ZS`: 146 das 176 nações jogáveis com perda no dado, média **12,45%**, mediana **9,84%**, faixa **0,22–60,87%**), com piso de 4% e redução B5. O fluxo internacional que o E5/D-117 já semeia do dado continua e é medido, fora desta mecânica; desligar ou expandir é decisão separada.

**Isto já existe no núcleo (E3/D-116) — não duplicar.** `PowerCityState.connection` (`connected/partial/isolated`), `line_mw`, o pool em `phase_power` (`grid.cpp:873-961`) e o status por cidade (`connection`, `line_mw`, `access_pct`, `loss_pct`). A v1-básica fecha o **contrato** e a **exposição**: agregado por nação (pool/ilhas/déficit/energia compartilhada) para o gate medir “sobra cobre falta”, teste de invariante e a regra escrita. **O despacho não muda.**

**Dado real de “conectada” (dia 0).** `access_losses.json` (World Bank WDI via Data360, **CC BY 4.0**, acesso 2026-11-17): 217 países, **176 jogáveis com acesso**; ano mais recente por indicador (2024 em 175 de 176), sem interpolação, ausente = `null`. Regra declarada (`power_params.json:85-92`): operador se acesso ≥60%; score = 0,65 × urbano + 0,35 × rural; conectada ≥80, parcial ≥50 (linha = máx 10 MW, 25% do parque), isolada abaixo. **Os limiares são MODELO, não dado.** Distribuição real (176): **100 nações com acesso ≥99,5%**, 119 ≥95%, 40 <75%, **15 <50%** (SSD 5,4; TCD 13,4; CAF 18,2; BDI 20,1; NER 21,3; MWI 15,6; COD 22,5…); rural (174): **37 <50%**, 66 <95%, 96 ≥99,5%. Sem acesso declarado, a cidade fica `has_data=false` e **fora do agregado** — não é “conectada por default”.

**Sem dado subnacional.** As 4.226 regiões do jogo herdam o valor nacional (`state_infrastructure_2026.json`: todas `observed_national`; 175 nações com eletricidade; 57 regiões `no_data`; 712 regiões no nível 0 de infra de energia = 655 com rural <50% + 57 sem dado). Não há acesso por estado/cidade na fonte; a região entra só pela infra B5 na **perda efetiva**. Não se inventa conexão por cidade.

**Consumo da cidade (ordem declarada).** (1) geração local → (2) pool nacional, só se conectada (parcial: local + importação até `line_mw`) → (3) déficit/racionamento. No pool o mérito escolhe a usina, não a proximidade: a geração local de uma conectada é parte do pool; “local → pool → déficit” é **literal para parcial/isolada** e **agregado para conectada**.

**Crescimento depois (nomear, não desenhar).** Capacidade de transmissão entre regiões (o `line_mw` atual só existe na cidade parcial); perdas por distância; interconexões internacionais jogáveis (o seed E5 é o ano-base); **linhas como construções no mapa**, no estilo dos portos do §17.13; blackout/prioridade de corte.

**Plano e gate.** Etapa própria **P1b** depois de P1 e antes de P3 (a liquidação mede tarifa/atacado por rede), flag `rework.power_grid_v1` default OFF; o seed das usinas já é pré-existente (E2). Gate 10 d: conectada compartilha, isolada não recebe, pool não cria energia (servida ≤ geração − perdas), a soma das cidades bate com o agregado da nação, nenhuma cidade sem dado entra no agregado, OFF byte-idêntico. **Mede-se, não se calibra.**

### 19.5 Seed: país → cidade, urânio e o pipeline de dados

**O seed de usinas já é o “portos/minas”.** `power_plants_2026_scaled.json` já faz GPPD ~2021 (nome, fonte, coordenada, cidade) → Ember 2024–2025 (MW por nação×fonte) → fator declarado → alocação por cidade (solar por GHI, eólico por GWA, hídrico por potencial, demais por população) → 36.031 usinas em 825 cidades/176 nações; `power_service.gd` escala pela fração simulada. **Não há um novo seed de usina a criar**; falta o **combustível** por país e a **mina de urânio**.

**`build_power_fuel.py` (novo, só dado/validação).** Entrada: `national_demand.json` (geração TWh por nação×fonte), `power_params.json` (heat rates de dado), `extraction_production_2024.json` (cross-check), WNA/OECD-NEA (urânio). Saída: `data/definitions/energy/power_fuel_2024.json` com `by_nation[].generation_twh`, `fuel_t_year`, `data_status`, `source_id` e um bloco `world`. Validador: gás 1.000–1.300 Mt/ano; carvão 3.500–5.300 Mt/ano; urânio 60–75 kt/ano; por nação `fuel_t_year = generation_twh × 10⁶ × heat_rate` (≤0,5%); `data_status`/`source_id` em 100%; sem `null` inventado; 2× com SHA-256 idêntico. **O arquivo é de validação/status, não é lido no tick** (o runtime calcula `tons = generated_mwh × fuel_t_per_mwh`).

**Urânio no seed.** Adicionar `uranium` a `extraction_production_2024.json` (world_total_kt_year da WNA/Red Book; países com produção publicada) e a `REAL_TARGET_COMMODITIES` em `build_extraction_seed.py`. Alocação interna pelas shares de **reserva** de `reserve_calibration.json` (já é a regra do jogo para reserva); a participação de produção entra só no total mundial. As 235 jazidas já existem em `deposits.json`; o builder passa a atribuí-las a cidades (regra A1) e a gerar minas; `extraction_2025.json` ganha o bloco `uranium`. Gate: 10 d com urânio postado ~65 t/dia, `matched > 0`, nuclear estável, sem estoque negativo.

**Carvão/óleo/biomassa (v1 completa).** O mesmo builder re-ancora `coal`, `oil` e `biomass` à produção real 2024 (carvão 9,03 Gt/ano = 24,7 Mt/dia; óleo 4,56 Gt/ano = 12,5 Mt/dia; biomassa com fonte). É uma leva de dados separada, com gate próprio: o carvão alimenta aço/cimento e a usina; o preço e a receita dos produtores mudam de ordem de grandeza. **Não misturar com a v1 de gás/urânio.**

### 19.6 Integração: fase, `posted/matched`, produção e conservação

**A ordem do dia é o problema.** Hoje (`sim_day.cpp`): `phase_power` (despacho) → `phase_production` → `phase_national` → `phase_world` → `phase_trade` → `phase_accounting` → `phase_power_settle` (compra o combustível). A usina **gera** antes do comércio, mas **compra** depois; o `market.effective += tons` do combustível é no `phase_power_settle`, quando as camadas já passaram. O comércio nunca vê a demanda; a usina compra o estoque local e “importa” o resto com prêmio 1,5×. **É por isso que a demanda de gás de 280 kt/dia não inclui a energia.**

**A correção de fase (P1).** Separar em três: (1) **`phase_power_demand`** antes de `phase_production`: para cada usina, calcular o combustível do dia a partir da geração planejada (demanda × disponibilidade, o mesmo cálculo do despacho) e **postar** no mercado da cidade/nação (`market.effective += tons`, `posted`), com prioridade de insumo; (2) **`phase_power`** onde está: despachar com a disponibilidade de combustível **realmente disponível** (estoque local + o que o comércio casou/entregou), não com o “importado” exógeno; a usina sem combustível reduz a geração (`fuel_shortfall`), em vez de gerar e pagar depois; (3) **`phase_power_settle`** depois do trade: pagar o combustível, O&M, salários e a tarifa, **sem criar demanda nova**. A flag `rework.power_fuel` (default OFF) cobre a mudança; OFF byte-idêntico é obrigatório.

**O combustível no `posted/matched`.** **Gás:** postar no **nível nacional** (gasoduto/LNG) e no **municipal** (estoque local); a camada nacional primeiro, a mundial depois. O gás é concentrado em 14 nações produtoras; 176 consomem. Sem o pool nacional/mundial, o importador paga o prêmio 1,5× e o produtor não vê a demanda. O `posted_world` de gás deve subir de 278.745 t/dia para **~1,56 Mt/dia**; o `matched_world` é medido, não calibrado. **Urânio:** mercado mundial; massa pequena (65 t/dia), sem estoque por cidade. **Carvão/biomassa:** estoque local + camada nacional/mundial (v1 completa). **Fallback:** o prêmio 1,5× continua **só depois** do comércio, com teto declarado e `fuel_import_t` no status; se o comércio casar, o fallback não dispara.

**O sinal de produção do gás (pré-requisito).** O produtor de gás de hoje mira `sold_prev` (`production.cpp:494-578`). O `gas_diag` §1.2/§1.3 mostra que, sem venda, o dia 1 despeja `capacidade × 3` (19 Mt) e depois o alvo fica 0 por dezenas de dias. Com a usina postando 1,28 Mt/dia, o `sold_prev` do gás sobe **desde que a demanda chegue ao produtor**. Duas correções já diagnosticadas são pré-requisitos: **B2 (bootstrap)** — no dia 1, o estoque-alvo não pode ser `capacidade × cover`; usar escala de demanda (`sold_prev`/`extraction_ceiling` limitado), para não despejar 19 Mt; **B3 (escopo do alvo)** — dar aos bens não-finais (gás, carvão, urânio) um **piso de demanda mundial postada** no alvo, não só o `sold_prev` nacional. **Sem B2/B3, a usina vai importar 80%+ com prêmio e a capacidade de 6,36 Mt/dia continua ociosa.** O desenho trata B2/B3 como pré-requisitos da v1 (P1), não como “depois”.

**Conservação.** **Massa:** para cada combustível, `Σ comprado_local + Σ importado + Σ estoque_inicial = Σ consumido + Σ estoque_final`; nenhum estoque negativo; `tons = generated_mwh × fuel_t_per_mwh` com o fator em t/MWh. **Dinheiro:** `Σ tarifa paga = Σ combustível pago + Σ O&M + Σ salários + resultado do setor`; o `power_cash` fecha; nenhuma despesa sem pagamento (o `pay_ratio` não pode deixar combustível não pago na v1 completa). **Determinismo:** a mudança de fase não pode mudar a ordem das cidades/produtos; OFF byte-idêntico; ON determinístico (mesmo save/status hash em duas rodadas).

**Coverage e o gate.** O `posted_world`/`matched_world` de `r3_diag` precisa incluir **gás, carvão, urânio, óleo e biomassa**; hoje o gás postado é 278.745 t/dia e o carvão 106.924 t/dia (d90), sem a usina. Com a usina, o gás postado sobe para ~1,56 Mt/dia; o `coverage` do gás é a fração casada. O gate de 10 d mede gás/urânio postado/casado/importado, `fuel_shortfall`, geração, preço, tarifa/conta, conservação e determinismo; o de 90 d mede food/ILO/falências/drift. **Risco de food/ILO:** a conta de energia sobe (o combustível real entra no custo) e a renda dos produtores de gás sobe; os dois canais movem comida e emprego. O controle atual é food v2 **0/179**, ILO **179/179**, 0 violações, conta/PIB 2,08%. O desenho **não** promete que o gate passa; promete medir e declarar. Se o food piorar, a causa é o preço/renda da energia, não uma calibração permitida.

### 19.7 O balanceio esperado do gás

| métrica | hoje (d90, `fe7`) | com usina a gás (v1) | leitura |
|---|---:|---:|---|
| capacidade nominal | 6.363.728 t/dia | 6.363.728 t/dia | âncora real P2; não muda |
| demanda postada (química) | 278.745 t/dia | 278.745 t/dia | fertilizante/plástico/químicos/diesel |
| demanda da usina (0,17 t/MWh) | 0 | **1.282.274 t/dia** | 7.542.789 MWh/dia × 0,17 |
| **demanda total postada** | **278.745 t/dia** | **1.561.019 t/dia** | **5,60×** |
| utilização da capacidade | 4,4% | **24,5%** | 1,56/6,36 |
| faixa (0,15–0,18 t/MWh) | — | 1,41–1,64 Mt/dia | 22,2–25,7% |
| produção média (d31–90) | 25.773 t/dia | medida | o alvo `sold_prev` sobe com a demanda |
| vendida média | 106.186 t/dia | medida | estoque/importação |
| preço | 12,45 XGS/t (0,415× base) | medido | oferta 4× a demanda; o preço pode cair ou subir com o custo |
| nações com capacidade | 14 | 14 | RUS/USA/IRN/CAN/QAT... |

**O que isso significa.** (1) A demanda sobe de 280 kt/dia para **~1,56 Mt/dia (5,6×)**; a capacidade de 6,36 Mt/dia deixa de ser 96% ociosa e passa a ~75% ociosa. Ainda é muita capacidade, mas o gás passa a ser insumo real, com preço, produção, emprego e comércio. (2) **O preço e a receita são medidos, não calibrados.** A 30 XGS/t, 1,56 Mt/dia = **46,8 M XGS/dia**; a 12,45 (preço medido), **19,4 M XGS/dia**. O `money_end` do mundo é ~6,6 B; isso é 0,3–0,7%/dia (100–250%/ano) de transferência para os 14 produtores. É material: o gate de 90 d e a conservação de dinheiro vão sentir; o valor realizado é o que o gate mede, **não um alvo**. (3) **A distribuição é o gargalo.** 14 nações produzem; 176 consomem; sem o pool nacional/mundial (P1), a usina compra local e “importa” com prêmio, o produtor não vê a demanda e a capacidade fica ociosa. O `gas_diag` §1.3 já mostrou que o gargalo de regime é a demanda nacional vs mundial; a usina é a primeira demanda mundial real de gás. (4) **O carvão não entra na v1:** se entrasse, a demanda de carvão subiria de 106,9 kt/dia para ~3,75 Mt/dia (usina 3,64 + indústria 0,11), 35× a atual e 14.500× o seed; o mercado não absorve sem a re-âncora de carvão (P5).

### 19.8 Gate (o que mede e o que reprova)

**10 dias (cada etapa).** **OFF:** `trajectory_sha256` byte-idêntico ao pin do default; nenhuma chave nova no save; nenhum campo novo no status. **ON:** 0 violações de invariante; 0 dias travados; sem NaN; determinismo (duas rodadas → mesmo save/status). **Gás:** `posted_world` sobe de 278.745 para ~1,56 Mt/dia; `matched_world > 0`; `fuel_import_t` publicado; usinas com `fuel_shortfall` listadas; produção de gás sobe (não fica em 25 kt/dia). **Urânio:** `posted_world` ~65 t/dia; `matched > 0`; nuclear estável; sem estoque negativo. **Conservação:** massa e dinheiro fecham; `pay_ratio` e `unpaid` publicados; nenhum combustível consumido sem pagamento na v1 completa. **Preço/tarifa:** gás, carvão, urânio e tarifa antes/depois; conta/PIB; nenhum ajuste de `price_scale` para “fechar” o número.

**90 dias (v1).** Food gate v2 (controle 0/179), ILO (179/179), falências, drift, `money_total`, `power_cash`, `power_unpaid`, RAM. Comparar com o controle sem a usina (mesmo commit, `--power=0` ou `--power-fuel=0`): a diferença é a usina, não o ruído. **Critério de aceite:** não piorar o food/ILO além do declarado; 0 violações; 0 travados; determinismo; a demanda de gás e a produção medidas; o dono aceita ou pede outra leva. **Não amolecer** preço de escassez, racionamento, VOLL ou fatores para passar.

**Testes.** Novo `tools/power_fuel_test.gd`: unidade (t/MWh), massa mundial (gás/carvão/urânio), posting antes do trade, conservação, `fuel_shortfall`. `economy_integration_test.gd`, `economy_ai_test.gd`, `population_demo_test.gd` (os rápidos do escopo). `economy_save_load_roundtrip_test.gd` se houver campo novo no save. C++ `sim_unit_tests` se a fase/liquidação mudar (compilar e rodar a integração). 90 d: `economy_long_run_test.gd` ou o `c1_world_ai_365` (o run de 90/365 é o gate real).

### 19.9 Plano de implementação (etapas curtas, cada uma testável em 10 d)

| etapa | entrega | gate de 10 d |
|---|---|---|
| **P0** auditoria, unidade e dado (só dado/validação) | `build_power_fuel.py` + `power_fuel_2024.json` + `validate_power_data.py`; teste de unidade (t/MWh; gás 1.000–1.300 Mt/ano, carvão 3.500–5.300 Mt/ano, urânio 60–75 kt/ano; por nação ≤0,5%); flag `rework.power_fuel_real` default OFF | pin OFF byte-idêntico; ON sem invariante; a tabela de massa bate com a Ember; **não muda o tick** |
| **P1** demanda de combustível no dia (C++) | `phase_power_demand` antes de production; `phase_power` com disponibilidade real; `phase_power_settle` sem demanda nova; posting nacional/mundial de gás; urânio mundial; fallback com teto/status; B2/B3 do `gas_diag` | gás postado ~1,56 Mt/dia; `matched > 0`; `fuel_shortfall`; conservação; determinismo; OFF byte-idêntico |
| **P1b** rede nacional v1 (contrato do pool) | agregado por nação no status (pool/ilhas/déficit/energia compartilhada) atrás de `rework.power_grid_v1` default OFF; contrato escrito (§19.4.1); teste de invariante; **o despacho e `power_fuel` não mudam** | conectada compartilha; isolada não recebe; pool não cria energia (servida ≤ geração − perdas); soma das cidades = agregado da nação; nenhuma cidade sem dado no agregado; OFF byte-idêntico |
| **P2** seed de urânio (dado) | `uranium` em `extraction_production_2024.json`; `REAL_TARGET_COMMODITIES`; minas por reserva; `extraction_2025.json` com o bloco | urânio postado ~65 t/dia; `matched`; nuclear estável; sem estoque negativo; sem preço inventado |
| **P3** contrato de liquidação (C++/XGS) | U1 (recomendado) ou U2; fator no save/status; `power_unpaid`; teste de soma zero | combustível pago; tarifa/conta; `money_total`; food/ILO; 90 d se o 10 d fechar |
| **P4** emprego e salário | `plant.wage = salary_day_xgs`; fatores por fonte (tabela §19.2); jobs/TWh no status; integração ao mercado de trabalho (ou crédito direto declarado) | folha, emprego, renda, sem dupla contagem; 90 d |
| **P5** carvão/óleo/biomassa re-ancorados (v1 completa) | re-âncora de produção real 2024 (carvão 24,7 Mt/dia; óleo 12,5 Mt/dia; biomassa com fonte) | aço/cimento, preço, receita, food/ILO; alto risco; leva separada |
| **P6** prédio no mapa e construção | marcador/lote da `PowerPlant` no mapa (do seed); construção do jogador/IA (já existe `build_power_plant`); sem nova entidade econômica | o mapa lê a usina; a obra aparece; o save continua; OFF byte-idêntico |

**Ordem recomendada:** P0 → P1 → P1b → P2 → P3 → P4 → P6 (v1); P5 é a v1 completa. O flip (`rework.power_fuel=true`) só depois do 90 d e do aceite do dono.

### 19.10 Decisões numeradas (com recomendação)

| # | decisão | recomendação |
|---|---|---|
| **P-D1** | `fuel_t_per_mwh` é t/kWh; corrigir para t/MWh? | **Sim**, atrás de `rework.power_fuel_real`, com teste de unidade e a tabela Ember. v1: gás + urânio; v1 completa: todos. |
| **P-D2** | `electricity` é bem? | **Não.** Fluxo `served_mwh`; sem `goods.json`; status `electricity_served_mwh` se precisar. |
| **P-D3** | Escopo da v1 | **Gás + urânio reais; carvão/óleo/biomassa legados; hidro/solar/eólico como capacidade sem insumo.** Carvão só na v1 completa. |
| **P-D4** | Onde o combustível é postado | **Gás no nível nacional + mundial; urânio mundial; carvão/biomassa local + nacional (v1 completa).** Sem o pool nacional/mundial, o importador paga prêmio e o produtor não vê a demanda. |
| **P-D5** | Fallback de importação | **Só depois do comércio, com teto e `fuel_import_t`.** Não é o caminho principal; o gate mede a fração. |
| **P-D6** | Liquidação do combustível | **U1** (tarifa no nível salário, combustível convertido pela razão de nível de preços bens/salário derivada do mundo) ou **U2** (tarifa separada). **Não** usar `salary_day_xgs` como razão bens→salário. |
| **P-D7** | Emprego/salário | **0,4/MW na v1; fatores por fonte na v1 completa; `wage = salary_day_xgs`** (o 20,0 atual é 362× o salário). |
| **P-D8** | Prédio no mapa | **Vista da `PowerPlant`**, sem novo `Building` na v1; construção/lote no P6. |
| **P-D9** | Carvão na v1 | **Não.** O seed é 258,5 t/dia; a demanda postada já é 106,9 kt/dia; a usina pediria 3,64 Mt/dia. Re-âncora separada (P5). |
| **P-D10** | Capacidade de gás | **Manter a âncora real (6,36 Mt/dia); não encolher para a fração simulada.** A utilização de 24,5% é o estado honesto; medir preço/receita. |
| **P-D11** | B2/B3 do `gas_diag` | **Pré-requisitos da v1.** Sem o bootstrap e o piso mundial, a usina importa e a capacidade fica ociosa. |
| **P-D12** | Flag/default | **Default OFF** até o 90 d; `false` explícito no `rework.json`; OFF byte-idêntico; sem flip por decreto. |
| **P-D13** | Dado de “conectada” no dia 0 | **WDI `EG.ELC.ACCS.ZS/UR/RU` já versionado em `access_losses.json` (CC BY 4.0)**, conexão por cidade com o valor nacional e os limiares declarados (60/80/50); sem dado → `has_data=false`, nunca “conectada por default”; não há acesso subnacional na fonte. |
| **P-D14** | Transmissão e perdas na v1 | **Sem capacidade de transmissão nova nem perda por distância**; fica a T&D do país já no dado (WDI `EG.ELC.LOSS.ZS`; média 12,45% em 146 das 176 nações jogáveis), piso 4% e redução B5; `line_mw` só na cidade parcial. A interconexão internacional da v1 é a que o E5/D-117 já semeia do dado — a mecânica nova não cria link. |

### 19.11 Riscos, hipóteses e perguntas ao dono

**Riscos de regressão.** (1) **Food/ILO:** o combustível real e a tarifa movem renda/preço; o controle é 0/179 e 179/179; o 90 d pode piorar — medir e declarar, não calibrar. (2) **Dinheiro:** a receita do gás a 1,56 Mt/dia é material (0,3–0,7%/dia do `money_end`); a conservação e o `power_cash` precisam fechar; o `pay_ratio` não pode esconder combustível não pago. (3) **Comércio:** 14 produtores × 176 consumidores; sem o pool nacional/mundial, o prêmio de importação domina e a capacidade fica ociosa. (4) **Carvão:** qualquer massa real de carvão sem a re-âncora quebra o mercado (413× o seed hoje); fica fora da v1. (5) **Urânio:** sem seed, o nuclear “importa” 65 t/dia do nada; o seed é pré-requisito. (6) **Determinismo:** a mudança de fase pode alterar a ordem; OFF byte-idêntico e duas rodadas iguais são obrigatórios. (7) **Save:** campos novos (flag, fator, `fuel_shortfall`, `power_unpaid`) devem ser aditivos; save antigo sem o bloco cai no legado declarado. (8) **CPU:** 36 mil usinas × cálculo por dia; o custo é O(usinas), não O(cidades×produtos); medir o wall time.

**Hipóteses (a medir, não assumir).** H1: com a massa real, o gás postado sobe para ~1,56 Mt/dia e a produção de gás sai de 25 kt/dia. H2: o pool nacional/mundial casa mais que o fallback de 1,5× na maioria das nações; medir `matched` e `fuel_import_t`. H3: o food/ILO de 90 d não piora além do declarado; se piorar, o canal é preço/renda, não uma constante. H4: o urânio semeado (65 t/dia) mantém o nuclear e não cria estoque negativo. H5: a conservação de massa/dinheiro fecha com o fator em t/MWh e a liquidação U1/U2.

**Perguntas ao dono (decisão antes da v1).** (1) **Escopo:** v1 = gás + urânio (recomendado) ou todos os combustíveis (carvão incluso)? (2) **Capacidade de gás:** manter a âncora real de 6,36 Mt/dia (utilização 24,5%) ou encolher para a fração simulada (~2,6 Mt/dia)? A doutrina “dado real = dia 0” recomenda manter; a jogabilidade pode preferir a fração. (3) **Liquidação:** U1 (converter o combustível pela razão de nível de preços) ou U2 (tarifa separada em bens + salário)? (4) **Eletricidade:** fluxo (recomendado) ou bem `electricity` no `goods.json`? (5) **Prédio no mapa:** agora (P6) ou depois do gate de 90 d? (6) **Portão de food/ILO:** manter o critério atual (0/179, 179/179) ou aceitar uma lista declarada de nações afetadas pela energia, como no §17.13.11?

### 19.12 Fontes e licenças

| fonte | uso | licença/situação |
|---|---|---|
| **Ember, Yearly Electricity Data** | geração e demanda por país×fonte, 2024–2025 | **CC BY 4.0**; já versionado em `national_demand.json` (E1/D-115) |
| **Energy Institute Statistical Review 2025** (via OWID) | cross-check de gás/carvão/óleo | **CC BY 4.0**; já usado em `extraction_production_2024.json` |
| **EIA Electric Power Annual / Form EIA-923** | heat rates dos EUA (Btu/kWh → t/MWh) | **domínio público** (governo dos EUA) |
| **IEA World Energy Outlook / Energy Prices and Taxes** | faixa de conta/PIB e preço de referência | **citação** (não redistribuir); já citado no E2/E3 |
| **World Nuclear Association — World Uranium Mining Production** | produção 2024 por país | página pública; citação; verificar termos antes de derivar |
| **OECD-NEA/IAEA Uranium Red Book** | reservas e consumo de urânio | **restrito**; o jogo já cita a reserva em `reserve_calibration.json`; se não permitir derivados, usar só a WNA e declarar a lacuna |
| **US DOE USEER 2024; Eurostat; ILO** | empregos por tecnologia/TWh | **domínio público / CC BY**; a IEA WEE entra só como citação |
| **GPPD v1.3.0 (WRI)** | usinas individuais | **CC BY 4.0**; já usado no E1 |
| **Global Solar Atlas / Global Wind Atlas** | potencial solar/eólico | **CC BY 4.0**; já usado no E1 |
| **World Bank WDI — `EG.ELC.ACCS.ZS/.UR/.RU` e `EG.ELC.LOSS.ZS`** | acesso à eletricidade e perdas T&D por país (dia 0 da conexão) | **CC BY 4.0**; já versionado em `data/definitions/energy/access_losses.json` (acesso 2026-11-17; 176 países jogáveis com acesso) |

**Créditos de tela:** as chaves `credits.energy.*` já existem no E2/E3; adicionar WNA/OECD-NEA e DOE/Eurostat se o seed de urânio/emprego entrar. Nenhum arquivo restrito é redistribuído; só valores derivados e a citação.

**O que este desenho NÃO faz:** não altera código, `data/`, cenas, UI, mapa, `project.godot` ou `decisions.json`; não calibra preço, tarifa, heat rate ou capacidade contra o gate; não transforma `electricity` em bem; não re-ancora carvão/óleo/biomassa na v1; não duplica a `PowerPlant` em um segundo `Building`; não promete que o food/ILO passa — promete medir e declarar.

### 19.13 Canal B2B/atacado (C-B2B-CHANNEL v1) — desenho (08/12/2026)

**Nota de escopo.** Só desenho; nenhum código/dado/cena/commit de código foi tocado. Worktree `G:/projetos/opengs-wt-r6`, HEAD `9df9018c` (leva P etapa 1). O desenho completo, com as linhas de código e a tabela ANTES/DEPOIS, está em `G:\opengs_tmp\r6\b2b_design.md`; esta subseção é o registro no padrão do rework. Onde um número não existe, esta seção diz que não existe; nenhum número foi calibrado contra o alvo do gate.

#### 19.13.0 Resposta curta

1. **Uma causa, duas frentes: o atacado casa ESTOQUE, não FLUXO.** Comprador só entra se `daily × cover(3) − (stock + in_transit) > 0` e vendedor só oferece `stock − daily` (`trade.cpp:1475-1488/2220-2232/2468-2478`, re-checado em `2628-2632`). O produtor mira `sold_prev`/derivado da própria nação; quando o estoque de abertura (10 d) some, `sellable → 0` e o casamento do gás desaba de **256,6 kt/dia (d1) para 5,95 kt/dia (d10)**. Fosfato e fertilizante entre nações seguem o mesmo mecanismo.
2. **O sinal derivado não cruza a fronteira.** `national_derived`/`need_N` são por nação (`production.cpp:252-377`, `295-297`; alvo em `642-673`). A usina/fábrica de outra nação nunca vira alvo do poço/mina exportador; o único canal cruzado é o `trade` spot, que o item 1 mata.
3. **A métrica engana.** `posted` é gap de **3 dias** de estoque-alvo, não fluxo (`balance.json` cover=3). d10 gás: casado mundo 5.954 t/dia = **0,13%** do posted (4,44 Mt) mas **0,44%** do fluxo consumido (1.351.242 t/dia). O gate tem de separar gap de fluxo.
4. **O fallback com prêmio virou o canal.** A usina compra só o estoque da própria cidade (`retail.cpp:162-174`) e "importa" o resto a `fuel_import_premium = 1,5` (`power.h:80`). d10: gás **99,4%** importado (1.343.013/1.351.242 t/dia); carvão 97,3%; conta de energia **16,12% do PIB** (faixa 1,5–4%).
5. **B2B v1** = contrato de **fluxo** comprador-grande → produtor, com volume = demanda diária já modelada (usina: `power_fuel_demand`; fábrica: `city_input_demand`; lavoura: `agriculture_fertilizer_demand_posted`), casado nacional → mundial sob o cais da leva B2, e alimentando o alvo do produtor com um termo de fluxo mundial (extensão do C-DERIVED-DEMAND). O fallback passa a **residual medido**.

#### 19.13.1 Pegada de código (o que existe e o que nasce)

| peça | onde | existe × nasce |
|---|---|---|
| gap de estoque e `sellable` | `trade.cpp:1475-1488`, `2220-2232`, `2468-2478`, `2628-2632` | **existe**: é a regra atual (a mudar para fluxo no contrato) |
| alvo derivado por nação | `production.cpp:252-377`, `642-673` | **existe**; **nasce** o termo `contract_world[N][p]` |
| piso de fluxo no alvo | `goods_demand.h` (`target_with_demand_flow`), usado em `production.cpp:605-612,663-667` | **existe**: é o mecanismo a reusar |
| teto do depósito | `production.cpp:680` | **existe**: clamp obrigatório |
| demanda da usina postada antes do trade | `grid.cpp:1677-1739`; ordem em `sim_day.cpp:80/107/111/163/174` | **existe** (leva P etapa 1) |
| compra local + prêmio | `retail.cpp:162-184`; `power.h:80` | **existe**: vira residual medido |
| cais (B2) e reserva de comida | `logistics.cpp:213-250`, `289-383` | **existe**: o contrato mundial usa o mesmo teto |
| flag externa + status + save | `world_state.h:585-607`; `sim_core.cpp:156`; `economy_sim.cpp:3818-3829` | **nasce**: `b2b_v1` e os contadores `b2b_*` |
| cap por habitante (proxy) | `sim_constants.h:974`; `trade.cpp:2737-2748` | **existe**: fica no spot, **não** no contrato (capacidade = infraestrutura, §17.13) |

#### 19.13.2 Desenho do canal

- **Contrato de fluxo (sem preço):** `contract[city][p] = fluxo diário já modelado`, excluindo a parcela de bem final do varejo (o bloco G4 em `trade.cpp:1358-1379`). Não há limiar de "grande": o próprio fluxo é a medida; "grande" emerge do dado.
- **Sinal ao produtor:** `alvo = max(alvo atual, target_with_demand_flow(contract_world[N][p], stock_N[p], cover, recovery))`, limitado por `extraction_ceiling` (`production.cpp:680`). O teto é o fluxo contratado (consumo real), não a capacidade — não repete o *dump* do d1.
- **Casamento:** nacional primeiro (`trade_national`), mundial depois (`trade_world`) com `port_budget_limit` e a reserva de comida; o resíduo (cais/frota/caixa) é o que sobra. Processar por `need_N[p]` decrescente (C-DERIVED-PRIORITY, §17.15.4 #4).
- **Sem dupla compra:** o lote do contrato entra no `in_transit` que o gap spot desconta.
- **Não muda:** varejo (G4), comida (`trade_food`, Maslow), preço (mercado/CIF), determinismo (`std::map` + `stable_sort`).
- **Conservação:** o contrato não cria tonelada nem moeda; produção, `settle_shipment` e pagamento continuam os mesmos.

#### 19.13.3 Flag, gate de 10 d e critérios ANTES/DEPOIS

**Flag:** `rework.external.b2b_v1`, default **OFF**, exige `national_layer && world_trade`; alias `--b2b=1`/`OGS_C1_B2B=1`. OFF byte-idêntico; ON determinístico; campos aditivos no status/save.

**ANTES (medido — `pw1_on10_r3.json`, d10):**

| métrica | antes |
|---|---:|
| gás usina importado / consumido | 1.343.013 / 1.351.242 = **99,4%** |
| gás casado mundo / posted (gap 3 d) | 5.954 / 4.442.944 = **0,13%** |
| gás casado mundo / fluxo consumido | 5.954 / 1.351.242 = **0,44%** |
| carvão usina importado / consumido | 2.752.362 / 2.829.676 = **97,3%** |
| fertilizante matched/posted (nat/mund) | **3,20% / 0,90%** (fe8) |
| fertilizante realização | **0,223** (fe8) |
| fosfato produção d31–90 | **245,4 kt/dia** (fe7 442,4); hibernadas 162 |
| fe-gate N | **24,5%** (fe7 29,7%) |
| conta de energia | **16,12% do PIB** |

**DEPOIS (critérios, mensuráveis, sem calibrar):** gás import residual **< 50%** do consumido (ideal maioria local+contrato); gás casado / fluxo **≥ 50%**; fertilizante matched/posted (fluxo) **≥ 50%** e realização **≥ 0,5**; fosfato **≥ fe7 (442 kt/dia)** e hibernadas ≪ 162; **fe-gate N ≥ 29,7%** (ideal > fe8); conta de energia **cai** de 16,12%; guardas (food v2 ~25–28/179, ILO 179/179, 0/0/0, RAM < 6 GB, colheita ≥ 434,2 Mt); determinismo. **Reprovação explícita:** se o residual continuar maioria, o gargalo é cais/frota/caixa — o gate diz qual (`b2b_blocked_*_t`), não se ajusta constante.

#### 19.13.4 Plano (2 tarefas curtas)

| tarefa | entrega | gate |
|---|---|---|
| **1 — núcleo** | flag + `b2b_contract_demand` + termo `contract_world` no alvo + contrato nas duas camadas + status `b2b_*` + testes (C++ `sim_unit_tests`, integração, IA) | OFF byte-idêntico; ON sem invariante; sem dupla compra; cais reservado → bloqueado e medido |
| **2 — medição** | rodada 10 d OFF/ON do combo `pw1`; tabela §19.13.3; guardas | critérios acima; **sem flip** |

**Ordem:** 1 → 2; o flip (`rework.external.b2b_v1=true`) só depois do 90 d e do aceite do dono. Pré-requisitos já presentes: `power_fuel` (posto antes do trade) e `target_with_demand_flow`; o que falta é o **fluxo cruzar a fronteira** e o produtor enxergá-lo.
