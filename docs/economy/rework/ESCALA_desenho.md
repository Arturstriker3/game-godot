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
