# R6d — subemprego D4 + diagnóstico do equilíbrio (leva 1: desenho)

> **Status:** leva 1 (desenho) concluída em 03/12/2026. **Nenhuma mudança de
> jogo, dado, save ou cena.** Worktree `G:/projetos/opengs-wt-r6`, branch
> `rework/r6-trabalho`, HEAD `622f361e`. Flag futura
> `rework.underemployment` (default **false**, sem implementação nesta leva;
> não adicionada ao `rework.json` para manter o OFF byte-idêntico). Artefatos
> usados: `G:/opengs_tmp/r6/r6c_diag.json`, `r6c_on365.json`,
> `r6b_fix4_svc90_on.json`, `r6b_diag.json` e `r6c_extract.json`.
>
> **Escopo.** (A) desenhar o subemprego D4 — definição, ordem de procura,
> salário, saída, estado/save, conservação, flag, projeção analítica, bordas e
> decisões. (B) diagnosticar por que o equilíbrio de 365 d b+c fecha em
> informalidade 90,01% e ILO 5,46% por saturação, decompondo a demanda formal
> financiada de USA e SGP. **SEM implementar e SEM calibrar nada.**
>
> **Doutrina (R6_plano.md).** Realismo = âncora do dia 0 + banda de sanidade;
> depois quem manda são os mecanismos do jogo e o player. Nenhum número é
> inventado para fechar gate; onde o dado não existe, o sistema declara a
> ausência ou a proxy. O equilíbrio de longo prazo é critério do **FLIP**, não
> desta leva.

## 0. Resumo executivo

1. **A mecânica do subemprego já existe.** `cascade_assign`
   (`labor.cpp:576-587`) percorre `edu` de cima para baixo e preenche
   `slot <= edu`; `assigned[edu][slot<edu]` já é o sobrequalificado na vaga de
   baixo. O salário já é o da **vaga ocupada** (`wage_income_by_level[level] +=
   assigned[level][slot] × wage_by_level[slot]`, `labor.cpp:788-792`). Falta
   **estado + publicação + prioridade de saída**, não a aceitação da vaga.
2. **D4 não reduz o ILO.** O ILO do R5d é `u × (1 − inf) / L`
   (`employment.h:72-80`); o subempregado é `employed`, não entra em `u` nem no
   `informal_stock` do R6c. O efeito direto é **zero**. A prioridade de
   promoção (subempregado na frente do desempregado) pode até **subir** o ILO
   em até ~1,0 p.p. em USA/SGP no 90 d, porque desloca contratações do pool de
   desempregados. D4 é métrica de status/renda, **não alavanca de equilíbrio**.
3. **O equilíbrio de 365 d é saturação de medição + falta de demanda formal.**
   Em 90 d (R6b ON, R6c OFF; artefato `r6b_fix4_svc90_on.json`) a demanda de
   serviço implica **796.822 vagas** nos EUA e **41.554** em SGP (inclui a
   demanda não atendida: 228.411 / 5.788); as vagas formais **existentes** de
   serviço são **683.541 / 43.890**, e com as construções **836.958 / 44.923**.
   A força é **64,61 M / 3,27 M**. A folha paga publicada do serviço é
   101,6 M/dia nos EUA (só **2,11%** é implicada pela demanda total) e
   9.379/dia em SGP (2,35%). O "emprego" de 37,15 M/1,73 M é o **legado** do
   R6b, não vaga financiada. A informalidade de 90,01% é
   `informal_stock/desemprego`, não participação informal da força; a leitura
   real de HIC (~13%) é outra grandeza.
4. **Para 87% de emprego formal (informalidade 13% da força)** seriam
   necessárias 56,21 M vagas nos EUA e 2,84 M em SGP; as vagas formais
   existentes são 0,84 M/44,9 mil (medida pela demanda: 0,95 M/42,6 mil).
   O gap é **~59–73×** em vagas (EUA) e **~63–72×** (SGP), e **~65–82×** em
   dinheiro de demanda. Nenhuma calibração de D1 ou `jobs_per_unit` fecha isso;
   a alavanca de escala é o investimento/demanda endógena da fase b, e as
   demais são de composição/dados.
5. **Recomendação:** implementar D4 primeiro (barato, aditivo, sem dependência
   de calibração) e tratar o equilíbrio (fase b, D1/ICP, `jobs_per_unit`
   datado) antes de qualquer flip. D4 não é o gate do flip; o equilíbrio é.

## 1. O que existe hoje (código exato)

1. **Cascata.** `labor.cpp:556-591`: `vacancy[level]` (serviço + construções),
   depois `cascade_assign(supply_by_level, slots)`. O laço `edu` decrescente e
   `slot = edu..0` implementa "vaga do próprio nível; se não houver, aceita
   abaixo; nunca acima". `assigned[edu][slot]` é a matriz origem×slot;
   `remaining[slot]` é a vaga não preenchida (`unfilled_by_level`).
2. **Emprego persistente (R5d).** Com `people.employment` ON, o pêndulo
   `employment::step` contrata dos `unemployed` para as vagas com
   `kMatchRateMonth = 0,75` e separa `kSeparationRateMonth = 0,02`
   (`employment.h:40-41`, aplicados /30 por dia). Depois do passo, a cascata
   aloca `pop.employed_by_level` (não a força cheia) nos slots. O pêndulo **não
   distingue** o subempregado do empregado no próprio nível: ambos são
   `employed_by_level`.
3. **Salário.** `pop.wage_income_by_level[origin]` soma
   `assigned[origin][slot] × wage_by_level[slot]`; o salário é o do slot. O
   total `pop.wage_income` é a soma dos níveis e é escalado por `paid_ratio`
   (liquidez) em `labor.cpp:920-932`.
4. **Distribuição por estrato.** `compute_strata_market` (`strata.cpp:70-99`)
   distribui `pop.wage_income` pelo peso
   `Σ_e stratum_education_mix[s][e] × wage_by_level[e] × stratum_people[s]`,
   **não** pelo salário efetivamente pago por nível. O subemprego já reduz o
   total (salário do slot), mas a distribuição por estrato não "vê" a perda
   relativa do nível de origem; isso é uma decisão da §2(c).
5. **R6c.** `informal_stock` é cortado de `unemployed` (não de `employed`);
   `informality_rate` publicada é `stock / desemprego`; `h(d)` converte
   desempregado em informal por duração. O subempregado **não está** no pool.
6. **R6b.** O estoque de serviço é `service_jobs_formal + service_jobs_legacy`;
   o legado decai por separação e não é reposto. O legado é um estoque de
   trabalhadores, não vaga. A cascata o aloca nos slots como qualquer
   `employed`; ele pode ser subempregado.
7. **Status.** `service_wage` publicado é `service_wage_bill / service_jobs`
   (`economy_sim.cpp:2219-2220`), isto é, a **folha paga por vaga**, não o
   salário de mercado. Isso importa para a Parte B: a folha publicada pode
   exceder a receita corrente porque `service_liquidity()` inclui caixa +
   claims (`sim_types.h:2094-2097`), não só a receita do dia.

## 2. Parte A — subemprego D4

### (a) Definição e métrica

**Definição.** Trabalhador de qualificação/estrato `X` ocupando vaga formal de
nível `Y < X` é **subempregado**. Para o ILO ele é **empregado** (tem vaga e
renda); a taxa de subemprego é uma **métrica própria**, publicada por cidade e
por nação, separada do ILO e da informalidade.

```
underemployed[level]      = Σ_{slot < level} assigned[level][slot]
own_level_employed[level] = assigned[level][level]
employed[level]           = own_level_employed[level] + underemployed[level]
underemployment_rate      = Σ underemployed / Σ employed          (participação no emprego)
underemployment_share_LF  = Σ underemployed / força de trabalho   (comparável à leitura real)
```

- Publicar por nível de origem (`underemployed[level]`), por slot ocupado
  (`underemployed_by_slot[slot] = Σ_{level>slot} assigned[level][slot]`) e a
  matriz 3×3 quando a flag estiver ON. A taxa principal é
  `underemployed / employed` do nível; a taxa global é
  `Σ underemployed / Σ employed`. A `share_LF` é publicada para o jogador
  comparar com a literatura (HIC ~13% de informalidade **não** é a mesma
  grandeza; ver Parte B).
- **Não** reutilizar `informality_rate`: no R5d/R6c ela é
  `informal_stock / desemprego`; misturar as duas produz a saturação de 90,01%.
  O status ON ganha chaves próprias (`underemployment`, `underemployment_rate`,
  `underemployment_share_labor_force`, `underemployed_by_origin`,
  `underemployed_by_slot`, `underemployed_matrix`).

### (b) Ordem de procura declarada

```
vaga formal do próprio nível
  > vaga formal abaixo do nível (vira SUBEMPREGO)
  > informal (R6c, por duração)
  > desempregado
```

- A cascata já implementa os dois primeiros passos. O terceiro **não é um slot
  do `labor_day`**: o R6c converte `unemployed → informal` pela curva `h(d)` na
  cadência mensal (A6). Não existe vaga informal no mercado de trabalho; criar
  uma seria um mecanismo novo (fora do escopo). A ordem é, portanto, uma
  **preferência declarada**: quem não acha vaga formal abaixo vira
  `unemployed` e só depois pode virar informal pela duração.
- **Interação com `kMatchRateMonth`.** O match de 0,75/mês continua regendo
  `unemployed → vaga`. O subempregado **não** usa o match: ele já está
  empregado; a saída dele é uma **promoção** (realocação de slot), não uma
  contratação. A promoção é diária e imediata quando a vaga do nível abre; o
  match mensal só vê a vaga **residual** depois da reserva dos subempregados
  (§d). Assim os dois relógios ficam declarados: promoção diária (slot) e
  matching mensal (desempregado → vaga).
- **Interação com `h(d)` do R6c.** O relógio de duração **PAUSA** enquanto o
  trabalhador está subempregado: ele não está em `unemployed`, não entra nas
  faixas `{0–3, 3–6, 6–12, 12+}` e não sofre conversão. Se ele separar da vaga
  abaixo, entra na faixa `0–3` como qualquer separação nova. **Recomendação:
  pausar.** A alternativa (acumular duração enquanto subempregado) converteria
  um trabalhador **empregado** em informal, contradizendo a ordem declarada
  (formal abaixo > informal). A pausa é a única consistente com a ordem.
- **Ordem de operações do dia (determinística):**
  1. calcular `vacancy[level]` (serviço + construções);
  2. ler `underemployed_prev[level]` do estado (ontem) e reservar
     `reserved[level] = min(underemployed_prev[level], vacancy[level])`;
  3. rodar `employment::step` com `vacancy[level] − reserved[level]`
     (só o residual vai ao matching de desempregados);
  4. rodar `cascade_assign(pop.employed_by_level, vacancy)` com a vaga cheia;
     a cascata preenche primeiro o próprio nível (os subempregados reservados
     têm prioridade) e depois desce;
  5. gravar a nova matriz `assigned` no estado de subemprego;
  6. separações do dia e R6c depois (a separação de um subempregado entra em
     `0–3`).
  A reserva não cria vaga nem muda o total de empregados; ela só muda **quem**
  ocupa a vaga do nível.

### (c) Salário do subempregado e renda por estrato

- **Salário = salário da vaga ocupada**, não do estrato de origem. Isso já
  acontece: `wage_income_by_level[origem] += assigned[origem][slot] ×
  wage_by_level[slot]` (`labor.cpp:788-792`). Nenhum dinheiro novo; o total
  `pop.wage_income` cai quando um trabalhador de nível alto ocupa slot baixo
  (a diferença é perda de renda, não transferência).
- **O que falta é a distribuição por estrato.** `compute_strata_market`
  (`strata.cpp:70-99`) usa `wage_by_level[e]` da matriz de escolaridade, não a
  média efetivamente paga por nível. Com subemprego, o peso do estrato de
  origem fica alto demais e a perda não aparece. Correção proposta (só ON):
  ```
  avg_paid[level] = wage_income_by_level[level] / employed[level]   (se employed > 0)
  w[s]            = Σ_e stratum_education_mix[s][e] × avg_paid[e]
  w[s]           *= max(stratum_wage_factor[s], 0.02)
  wage_weight[s]  = w[s] × max(stratum_people[s], 0)
  ```
  A soma dos pesos continua reproduzindo `pop.wage_income` (a distribuição
  renormaliza; nada é criado). O `stratum_wage_factor` existente é preservado;
  o OFF mantém a fórmula atual bit a bit.
- **Publicação da perda:** `underemployed_income_gap[level] =
  Σ_{slot<level} assigned[level][slot] × (wage_by_level[level] −
  wage_by_level[slot])` e `underemployed_avg_slot_wage[level]`. É leitura, não
  entra no tick. O efeito real de consumo/comida (renda menor do
  subempregado) já existe via `pop.wage_income`; a correção de estrato só
  torna a distribuição honesta. Medir comida e consumo no ON; não calibrar.
- **Borda:** se `employed[level] = 0`, `avg_paid[level]` não é definido; usar
  `wage_by_level[level]` (fallback declarado) e não dividir por zero.

### (d) Saída do subemprego: prioridade na vaga do nível

- Quando abre vaga do nível `L`, os subempregados de nível `L` têm **prioridade
  sobre os desempregados**. Implementação: reserva antes do `employment::step`
  (§b). O número promovido é `min(underemployed_prev[L], vacancy[L])`; a vaga
  reservada é preenchida pela cascata com `employed[L]` (que inclui os
  subempregados). O desempregado só disputa o residual
  `vacancy[L] − reserved[L]`.
- **O slot abaixo vagado não é uma vaga nova para o match.** Ele volta à
  cascata e pode ser preenchido por um trabalhador de nível inferior (novo
  subemprego) ou ficar `unfilled`. A promoção não aumenta o emprego total; ela
  move uma pessoa para cima e deixa um buraco abaixo. O `assigned` e o
  `wage_income_by_level` são recalculados depois; a folha por slot
  (`fill[level]`) reflete a mudança.
- **Agregação sem identidade individual.** O modelo não guarda o indivíduo; a
  promoção é por nível e por slot, em ordem fixa (nível alto→baixo, slot
  alto→baixo), com alocação proporcional determinística. Não há "fila por
  antiguidade" porque não há antiguidade no estado; declarar isso.
- **Separação:** um subempregado separado vira `unemployed` e entra na faixa
  `0–3` do R6c; o slot abaixo é liberado para a cascata. A promoção não muda
  `kSeparationRateMonth`.
- **Trade-off explícito:** a prioridade do subempregado **desloca** o
  desempregado. É uma escolha de política (proteger quem já tem vaga) e tem
  custo medido no ILO (§h). A decisão D-R6d-9 registra a alternativa de só
  publicar, sem prioridade.

### (e) Estado e save aditivo

- Bloco por cidade, só com `rework.underemployment = true`:
  ```json
  "underemployment": {
    "version": 1,
    "enabled": true,
    "matrix": [[3],[3]],     // assigned[origem][slot] de subemprego (slot<origem)
    "last_day": 0
  }
  ```
  Persistir a matriz 3×3 (9 doubles) permite derivar `by_origin` e `by_slot` e
  dá round-trip bit-exato sem depender da reconstrução do dia. Tamanho:
  ~9 × 8 B × 834 cidades ≈ **60 KB** no save bruto (medir na leva 2). O mínimo
  para a promoção seria só `by_origin[3]` (~20 KB); a matriz é recomendada
  porque a publicação por slot e a auditoria exigem o detalhe.
- **Load antigo / bloco ausente:** matrix zero; o primeiro `labor_day`
  recomputa a partir da cascata; nada de reprojeção de emprego. `version`
  permite migração futura.
- **OFF:** nenhum bloco, nenhuma chave de status, nenhum caminho novo; save,
  status e `trajectory_sha256` byte-idênticos ao pin anterior.
- **Marcador:** `last_day` (ou `enabled`) como os blocos R6b/R6c; cidade com
  bloco nunca é re-semeada.
- **Status só ON:** `underemployment` (total), `underemployment_rate`,
  `underemployment_share_labor_force`, `underemployed_by_origin[3]`,
  `underemployed_by_slot[3]`, `underemployed_matrix[3][3]`,
  `underemployed_income_gap[3]`, `promoted_today[3]`, `reserved_today[3]`,
  `conservation_residual`. O status OFF não ganha chaves.

### (f) Conservação de pessoas

A identidade primária vive na **coorte/estrato**, onde o R6c guarda
`informal_stock`:

```
people[s]        = employed[s] + informal[s] + truly_unemployed[s] + inactive[s]
employed[s]      = own_level[s] + underemployed[s]
unemployed[s]    = informal[s] + truly_unemployed[s]
labor_force[s]   = employed[s] + unemployed[s]
inactive[s]      = people[s] − labor_force[s]
```

Para a leitura por **nível de origem** (publicação), usar a alocação declarada
`stratum_education_mix` para derivar `informal[level]`; não criar um
`informal_stock_by_level` novo no R6c. A visão por nível é:

```
people[level] = own_level_employed[level] + underemployed[level]
              + unemployed[level] + inactive[level]
```

- `informal` é o `informal_stock` do R6c quando ON; quando OFF, é a leitura B7
  `inf × unemployed` (medida, não estado) e `truly_unemployed = (1−inf) ×
  unemployed`. A identidade vale aritmeticamente nos dois casos; declarar que
  no OFF ela é uma **leitura**, não um estado persistido.
- `people[level]` = `pop.education[level]` (pessoas com aquela qualificação;
  inclui dependentes/estudantes da coorte); `inactive` inclui crianças,
  estudantes e aposentados que já estão fora de `labor_force`. Não criar uma
  nova demografia.
- **Legado R6b:** o legado é um `employed` como outro; ele entra em
  `own_level_employed` ou `underemployed` conforme o slot. O split
  `service_jobs_formal` vs `service_jobs_legacy` é um **estoque do setor**, não
  uma identidade individual; não tentar atribuir "este subempregado é legado".
  Publicar o split separado e declarar a limitação.
- **Teste:** `conservation_residual = people − (own + under + informal +
  truly + inactive)` deve ser ~0 (`kEmploymentEps`) na coorte/estrato; a visão
  por nível tem um residual próprio (da alocação declarada) e é publicada. O
  invariante rejeita o tick se NaN/negativo. O residual é publicado, não
  escondido.

### (g) Flag

- `data/definitions/economy/rework.json` (leva 2): `"underemployment": false`
  com nota de escopo; default compilado **false**; `definitions_loader.cpp` lê
  e publica em `get_rework_params`; harness `--underemployment=0/1` /
  `OGS_C1_UNDEREMPLOYMENT`.
- **Flip proibido nesta fase.** A flag não vai ao save (é configuração de
  fluxo, como `basket_split`); o bloco de estado só existe com ela ON.
- **Nesta leva (desenho):** a flag não é adicionada ao JSON; o OFF continua
  byte-idêntico. A leva 2 adiciona a flag e o bloco.

### (h) Projeção analítica: quanto D4 reduz o ILO de 90 d além do R6c

**Resultado: zero direto.** O ILO publicado é
`u_ilo = u × (1 − inf) / L` (`employment.h:72-80`). O subempregado é
`employed`: não está em `u` e não está no `informal_stock` do R6c. A publicação
e a matriz não mudam `u`, `inf` nem `L`. Portanto:

```
ΔILO_direto(D4) = 0
```

Os números de 90 d do R6c (b+c central) permanecem a referência: global
**19,03%**, USA **29,23%**, CHN 23,66%, NGA 11,96%, SGP **32,61%**, BRA 23,03%
(`r6c_extract.json`). D4 não os move.

**Canal indireto (promoção).** A prioridade do subempregado reserva vagas que,
sem ela, seriam disputadas por desempregados. Se todas as vagas reservadas
fossem preenchidas por desempregados no contrafactual, o desemprego sobe pela
mesma quantia e o ILO sobe:

| nação | vagas reserváveis 90 d (posted + construções) | ΔILO máx. (p.p.) |
|---|---:|---:|
| USA | 576.050 + 153.417 = 729.467 | **+0,98** |
| SGP | 37.985 + 1.033 = 39.018 | **+1,04** |

O sinal é **para cima**, não para baixo; o número é um **limite superior**
(supõe que todo desempregado seria contratado e que a reserva é integral). O
efeito real é menor porque o match mensal é 0,75 e a cascata também realoca. A
outra face: ao aceitar a vaga abaixo, o trabalhador **não** entra no
`unemployed` e, portanto, **não** é absorvido pelo informal; isso reduz `inf`
e, pela fórmula, também **aumenta** o ILO (menos desconto informal). Os dois
canais indiretos apontam na mesma direção: D4 não é um redutor de ILO.

**O que D4 entrega:** o estoque de subemprego (que hoje existe implicitamente
em `assigned` mas não é publicado), a taxa por nação, a perda de renda por
nível e a prioridade de realocação. É uma métrica de **status e renda**, não de
equilíbrio. O estoque exato não está nos artefatos atuais (a matriz `assigned`
não é publicada); a leva 2 mede com o estado novo. **Não inventar o número
agora.** A projeção de ILO é a identidade acima, não uma calibração.

### (i) Bordas

| caso | tratamento |
|---|---|
| flag OFF | nenhum campo, chave, save ou caminho novo; cascata e publicação atuais byte a byte. |
| cenário sintético / sem dado de nação | mesma cascata; subemprego calculado do `assigned`; sem nação, publicar só cidade. |
| `labor_force = 0` / nível vazio | `underemployed = 0`; `avg_paid` cai no `wage_by_level`; nada divide por zero. |
| nenhuma vaga | todos os empregados são dos slots existentes; subemprego = spill; desempregado = força − empregado. |
| vaga só acima do nível | a cascata nunca aloca acima; vaga fica `unfilled`; não criar "sobreemprego". |
| `underemployed > employed` | clamp em `employed`; matriz normalizada; invariante rejeita. |
| nível 0 | não tem slot abaixo; subemprego 0 por construção. |
| load antigo / bloco ausente | matriz zero; primeiro dia recomputa; sem reprojeção. |
| R6c ON | subempregado não entra no `informal_stock`; `h(d)` pausa; separação entra em 0–3. |
| R6c OFF | `informal` é leitura B7 (`inf × U`); identidade vale como leitura; nada é persistido. |
| R6b legado | legado é `employed`; pode ser subempregado; split formal/legado é estoque do setor, não atribuição individual. |
| promoção > vaga | promove `min(underemployed, vacancy)`; o resto continua subempregado; determinístico. |
| separação de subempregado | vira `unemployed`, entra em 0–3; slot abaixo volta à cascata. |
| NaN / overflow | `std::isfinite` nos campos novos; invariante rejeita e reverte o tick. |
| determinismo | ordem fixa nível→slot; nenhuma iteração sobre `Dictionary`/hash; nenhuma identidade individual. |
| save | bloco só ON; ~60 KB; load antigo zero; OFF byte-idêntico. |

### (j) Decisões para o orquestrador

1. **D-R6d-1 — definição/métrica.** Subemprego por nível de origem, taxa
   `underemployed/employed` do nível e do total, mais `share_LF` para leitura
   real. **Recomendação: sim; publicar as três.**
2. **D-R6d-2 — ordem e promoção.** Ordem própria > abaixo > informal >
   desempregado; reservar a vaga do nível para o subempregado antes do
   `employment::step`. **Recomendação: sim.**
3. **D-R6d-3 — relógio do R6c.** Pausar `h(d)` enquanto subempregado; na
   separação, entrar em `0–3`. **Recomendação: pausar** (a alternativa
   acumular contradiz a ordem).
4. **D-R6d-4 — salário/distribuição.** Manter o salário do slot (já é o
   comportamento) e corrigir `compute_strata_market` para a média paga por
   nível quando ON, preservando o total. **Recomendação: corrigir.**
5. **D-R6d-5 — estado/save.** Matriz 3×3 + marcador (~60 KB) ou só
   `by_origin[3]` (~20 KB)? **Recomendação: matriz 3×3**, pelo round-trip e
   pela publicação por slot.
6. **D-R6d-6 — conservação.** Identidade
   `own + under + informal + truly + inactive = people`; legado como
   `employed`; residual publicado. **Recomendação: sim.**
7. **D-R6d-7 — flag.** `rework.underemployment` default false, sem flip;
   harness só por CLI/ambiente. **Recomendação: sim.**
8. **D-R6d-8 — ILO.** Aceitar que D4 **não** reduz o ILO (direto 0; indireto
   pode subir ~1 p.p.) e não usá-lo para fechar o gate de 90 d.
   **Recomendação: sim; medir a taxa de subemprego separada.**
9. **D-R6d-9 — prioridade vs desempregado.** Manter a prioridade do
   subempregado (pedido do desenho) e publicar o deslocamento; ou só publicar
   sem prioridade se o gate do flip for ILO. **Recomendação: prioridade +
   medição; o gate do flip usa a banda real, não o ILO saturado.**
10. **D-R6d-10 — ordem de implementação.** D4 primeiro (barato, aditivo, sem
    calibração) e o equilíbrio (Parte B) como critério do flip; não flipar
    R6b/R6c antes das alavancas de demanda. **Recomendação: D4 primeiro,
    equilíbrio antes do flip.**

## 3. Parte B — diagnóstico do equilíbrio de longo prazo

### 3.1 O que o run de 365 d diz

Run 365 d ON b+c desanexado (`r6c_on365.json`,
`trajectory_sha256 = 3fd3af22…`, 0 violações/0 travados, drift +0,002415):

| métrica | valor |
|---|---:|
| informalidade global (R5d, `stock/desemprego`) | **90,01%** |
| ILO global (`u(1−inf)/L`) | **5,46%** |
| UR global | 55,72% |
| ILO HIC / UMC / LMC / LIC / INX | 5,94 / 5,60 / 5,31 / 4,98 / 5,48 |
| ILO USA / CHN / NGA / SGP / BRA | 5,38 / 5,49 / 5,38 / 5,29 / 5,69 |
| comida v2 | 54/179 |
| falências | 16 |

O caminho: R6b ON 90 d ILO 21,80% → R6c ON b+c 90 d **19,03%** → 365 d **5,46%**.
A queda de 365 d **não** é ganho de emprego formal: é a saturação de
`u(1−inf)/L` quando `inf` chega a 0,90. O `informal_stock` do R6c é cortado de
`unemployed`; com UR 55,72%, o estoque absorve 90% dos sem-vaga e a fórmula
publica 5,46%. A informalidade real de HIC (~13%) é uma fração da
**força/emprego**, não do desemprego; são grandezas diferentes. **O equilíbrio
de 365 d é um artefato de medição + ausência de demanda formal, não um alvo
válido de flip.**

### 3.2 Decomposição de USA e SGP (90 d)

Fonte: `r6b_fix4_svc90_on.json` (R6b ON, R6c OFF; sonda de serviço do 90 d,
mesma pipeline do `c1`). É o ponto com a decomposição por setor disponível;
o 365 d não publica `service_jobs`/`service_revenue` no artefato. O R6c 90 d
(`r6c_diag.json`) tem `service_spend` 244.677 (USA) e 10.077 (SGP), ordem
compatível; a diferença é o R6c ON. Números em pessoas/dia ou dinheiro/dia.

| grandeza | USA | SGP |
|---|---:|---:|
| força de trabalho `L` | 64.605.393 | 3.267.539 |
| receita total de serviço (status, todas as fontes) | 1.298.209 | 56.944 |
| envelope doméstico D1 (`service_spend`) | 240.957 | 10.397 |
| D1 / receita | **18,56%** | **18,26%** |
| resíduo não-doméstico (B2B + governo + exportação) | 1.057.252 | 46.547 |
| vagas implicadas pela demanda total (unidades × `jobs_per_unit`) | **796.822** | **41.554** |
| — demanda não atendida (`unmet`) | 228.411 | 5.788 |
| — demanda efetivamente servida (total − `unmet`) | 568.411 | 35.766 |
| vagas implicadas só pelo D1 | 684.714 | 39.793 |
| vagas implicadas pelo resíduo não-doméstico | 112.109 | 1.762 |
| D1 / vagas de serviço implicadas | **85,93%** | **95,76%** |
| serviço formal existente (`business.jobs`) | 683.541 | 43.890 |
| serviço legado (R6b) | 37.151.917 | 1.727.250 |
| construções (jobs) | 153.417 | 1.033 |
| **vagas formais existentes hoje** (serviço + construções) | **836.958** | **44.923** |
| medida pela demanda total (serviço + construções) | 950.239 | 42.587 |
| legado / L | 57,5% | 52,9% |
| folha paga publicada do serviço (`service_jobs × service_wage`) | 101.627.892 | 9.379 |
| folha implicada pela demanda total (proxy no salário pago) | **2.140.329 (2,11%)** | **220 (2,35%)** |
| folha não implicada (legado/claims) | 99.487.563 | 9.159 |

**Leitura 1 — o dinheiro é pequeno e a folha nominal é grande.** Nos EUA a
receita de serviço é 1,30 M/dia, mas a folha paga publicada é 101,6 M/dia
(1,28% de cobertura): a diferença é paga por `service_liquidity()` (caixa +
claims), não pela demanda corrente. A folha **implicada pela demanda total** é
~2,14 M/dia (2,11% da folha publicada); a folha das **vagas formais
existentes** é 683.541 × 2,686 ≈ 1,84 M/dia (1,81%); os outros ~98% são
legado/claims. Em SGP a folha publicada é 9.379/dia e a receita 56.944/dia
(cobertura 607%); o salário publicado é folha paga/vaga e está distorcido pelo
legado — **não comparar salário nominal entre nações**. A métrica robusta é
**vagas implicadas pela demanda** e **vagas formais existentes**, não a folha
nominal.

**Leitura 2 — D1 é o canal rico em vagas, mas é pequeno em dinheiro.** D1 é
18,6% da receita (USA) e 18,3% (SGP), mas responde por 85,9% / 95,8% das vagas
de serviço implicadas. O resíduo não-doméstico é 81% da receita, mas a demanda
não-doméstica em unidades implica só 14,1% / 4,2% das vagas: a receita
não-doméstica está concentrada em fluxos de alto valor por unidade (finanças,
profissionais, exportação) e não se converte 1:1 em vaga. O canal doméstico
(varejo, food service, saúde, educação, imobiliário) é "job-rich": EUA, varejo
75,9 mil, food service 70,8 mil, imobiliário 70,2 mil, saúde 59,8 mil, educação
59,6 mil; SGP, varejo 4,3 mil, imobiliário 4,2 mil, food service 4,1 mil,
educação 3,5 mil, saúde 3,4 mil. **Caveat:** a soma de `sectors.revenue` não
fecha com `service_revenue` porque B2B/governo/exportação são creditados fora
do mercado doméstico; o split de vagas usa `demand` (unidades), não o resíduo
monetário.

**`jobs_per_unit` (produtividade = 1/`jobs_per_unit`).** Os valores declarados
em `services.json` para os setores que dominam as vagas: varejo 4,5; food
service 11; imobiliário 36; saúde 18; educação 14; finanças 23; frete 3,6;
construção 90. O dinheiro vira unidades via preço e as unidades viram vagas via
`jobs_per_unit`: USA, varejo ~16.872 unidades × 4,5 = 75,9 mil; food service
6.432 × 11 = 70,8 mil; imobiliário 1.950 × 36 = 70,2 mil; saúde 3.324 × 18 =
59,8 mil; educação 4.257 × 14 = 59,6 mil. O `jobs_per_unit` é **composição**
(quantas vagas por unidade), não escala: para 70–80× mais vagas com o mesmo
dinheiro, teria de ser 70–80× maior em todos os setores, o que equivale a
baixar a produtividade 70–80×.

**Leitura 3 — o legado é o absorvedor fictício.** 37,15 M (USA) e 1,73 M (SGP)
de "emprego" de serviço são legado do R6b, não vaga financiada; a cascata os
aloca, mas o dinheiro não os paga pela demanda. O legado é 57,5% / 52,9% da
força. Quando ele decai por separação e não é reposto, o desemprego sobe e o
R6c o converte em informal; é exatamente o caminho medido em 90/365 d.

### 3.3 Quantas vagas o dinheiro atual sustenta vs quantas seriam necessárias

Alvo de leitura real: **informalidade ~13% da força** (HIC) ⇒ 87% de emprego
formal; e, se além disso quisermos ILO ~5,2% com `inf = 13%`, a fórmula pede
`u/L ≈ 5,98%` ⇒ **94,02% de emprego formal**. As duas contas:

| grandeza | USA | SGP |
|---|---:|---:|
| vagas formais existentes hoje (serviço + construções) | 836.958 | 44.923 |
| medida pela demanda total (serviço + construções) | 950.239 | 42.587 |
| necessárias para 87% de L (inf. 13%) | 56.206.692 | 2.842.759 |
| **gap 87% (existentes)** | **55.369.734 (67,2×)** | **2.797.836 (63,3×)** |
| gap 87% (medida pela demanda) | 55.256.453 (59,2×) | 2.800.172 (66,8×) |
| necessárias para 94,02% de L (ILO 5,2% + inf. 13%) | 60.741.991 | 3.072.140 |
| **gap 94,02% (existentes)** | **59.905.033 (72,6×)** | **3.027.217 (68,4×)** |
| gap 94,02% (medida pela demanda) | 59.791.751 (63,9×) | 3.029.553 (72,1×) |
| vagas por dinheiro (demanda implicada, inclui `unmet`) | 0,6138 | 0,7297 |
| vagas por dinheiro (serviço formal existente) | 0,5265 | 0,7707 |
| dinheiro de demanda necessário para 87% (faixa) | 91,6–106,8 M/dia | 3,69–3,90 M/dia |
| múltiplo da receita atual | **70–82×** | **65–68×** |
| múltiplo do D1 atual | **380–443×** | **355–375×** |

**Como ler.** O gap não é de "produtividade" nem de "formalização": é de
**dinheiro de demanda**. Para fechar 87% via D1 sozinho, o envelope doméstico
teria de crescer ~380–443× (USA) / ~355–375× (SGP) no salário e no emprego
atuais; via receita total, ~70–82× / ~65–68×. Ajustar `jobs_per_unit` para
70–80× mais vagas por unidade seria baixar a produtividade 70–80× — não é
plausível e destruiria o produto. O caminho tem de ser **demanda + capital +
emprego formal em escala**, não uma constante.

**Caveat de medição.** O "necessário" de 87%/94% usa a leitura real de
informalidade como fração da força. O modelo publica `informality_rate` como
fração do **desemprego**; a comparação é declarada e não substitui a métrica
R5d. O flip precisa decidir qual das duas é o gate (D-R6d-10/Parte B §3.4).

### 3.4 Mapa das alavancas reais (ordem de impacto)

1. **Investimento/demanda endógena da fase b (capital, B2B, governo,
   exportação).** É a única alavanca de **escala**: cresce a receita de
   serviço, a folha financiada e as vagas de construção/indústria ao longo de
   anos. Sem ela, D1 e produtividade não chegam a 70–80×. Custo: é fase b, não
   esta leva; exige modelagem de investimento e um horizonte de vários anos.
2. **D1 com dado real ICP/COICOP (substituir o proxy 0,30–0,60).** É o canal
   **job-rich** (85,9%/95,8% das vagas de serviço), mas hoje é 18,6%/18,3% da
   receita; o dado real muda o nível e a composição, não 70–80×. Prioridade de
   **realismo**, não de fechamento do gap.
3. **`jobs_per_unit`/produtividade datados.** É alavanca de **composição**
   (qual setor gera quantas vagas por unidade de demanda), não de escala; um
   fator 70–80× é implausível. Serve para tirar o "estimated:structure" e medir
   a sensibilidade, não para calibrar contra o ILO.
4. **`kFormalizationDemand` (R6c).** Move a **alocação** informal↔formal; só
   funciona se houver vaga formal. Com 0,84–0,95 M / 42,6–44,9 mil vagas
   existentes/implicadas, não há o que formalizar em escala; é relevante
   **depois** que a demanda criar as vagas. Não é alavanca de equilíbrio
   sozinha.
5. **Tratamento do legado (R6b D3).** Não é alavanca; é o mecanismo que
   **expõe** o gap. O legado de 37,15 M/1,73 M não é financiado; decidir no
   flip se ele se aposenta, se é formalizado com receita nova ou se é
   reclassificado como subemprego/informal. Sem essa decisão, o 365 d sempre
   satura.

**Fora da ordem (mas registrar):** governo (`service_government_share`),
exportação (`export_share`, câmbio) e preço (`(demanda/oferta)^0,35`) são
canais de demanda; podem mover a composição, mas não substituem a escala do
investimento. Nenhum será calibrado nesta leva.

### 3.5 O que isso significa para o flip

- O equilíbrio de 365 d (inf. 90,01%, ILO 5,46%) **não é** um alvo válido: é a
  saturação de `u(1−inf)/L` com o absorvedor informal cobrindo 90% do
  desemprego. O flip deve usar a **banda real** (ILO HIC ~5,2%, informalidade
  ~13% da força/emprego) e o **gap de vagas formais financiadas**, não o número
  saturado.
- **Nada será calibrado nesta leva.** O mapa acima é a entrada para a decisão
  do flip; a ordem recomendada é: decidir o alvo de emprego formal e o
  tratamento do legado → medir a fase b (investimento/demanda) → só então
  escolher D1/ICP e `jobs_per_unit` como dados, não como constantes de gate.
- **D4 não entra no gate do flip** como redutor de ILO; entra como métrica de
  status/renda e como parte da honestidade do emprego (quem está abaixo da
  qualificação). O gate do flip é o equilíbrio, não D4.

## 4. Critério de aceite desta leva (desenho)

- Parte A cobre (a)–(j), com fórmulas, bordas, conservação, save, projeção e
  decisões numeradas com recomendação.
- Parte B decompõe USA e SGP com números dos artefatos e leitura do código;
  lista as alavancas reais em ordem; registra que o equilíbrio é critério do
  flip, não desta leva.
- Nenhuma mudança de jogo, dado, save ou cena; `git status` limpo exceto
  `R6d_desenho.md` e a seção de status do `R6_plano.md`.
- Commit só destes dois arquivos, com os trailers exigidos.
- A leva 2 (implementação) só começa depois das decisões D-R6d-1..10.

## 5. Reprodução

Artefatos em `G:/opengs_tmp/r6/` (fora do repositório), sob o lock
`G:/opengs_tmp/opengs_godot_test.lock`:

```powershell
# decomposição de serviço 90 d (R6b ON, R6c OFF)
node -e "const fs=require('fs');const d=JSON.parse(fs.readFileSync('G:/opengs_tmp/r6/r6b_fix4_svc90_on.json','utf8'));console.log(JSON.stringify(d.dayN.USA));"

# 90 d R6c b+c (ILO/informalidade/serviço)
node G:\opengs_tmp\r6\extract_r6c.js

# 365 d b+c (ILO/informalidade global)
node -e "const fs=require('fs');const d=JSON.parse(fs.readFileSync('G:/opengs_tmp/r6/r6c_on365.json','utf8'));console.log(d.r5_diag.close);"
```

O run de 90 d usa o `c1_world_ai_365.gd` com `--services-demand=1` (R6b) e,
para o R6c, `--informality-endogenous=1`; o 365 d é o artefato
`r6c_on365.json` (`3fd3af22…`). Nenhum número desta leva foi calibrado.

## 6. Riscos

1. **Confundir a métrica.** `informality_rate` (R5d, fração do desemprego) não
   é a informalidade real (fração da força/emprego). O 90,01% é saturação; o
   flip não pode usá-lo como alvo.
2. **D4 não fechar o ILO.** A expectativa de que "publicar subemprego" reduza o
   desemprego é falsa: o subempregado já é `employed`; a prioridade pode até
   subir o ILO. O desenho declara isso.
3. **Prioridade do subempregado vs desempregado.** Proteger quem já tem vaga
   desloca o desempregado; é uma escolha política com custo medido. D-R6d-9.
4. **Distribuição por estrato.** A correção de `compute_strata_market` muda a
   renda por quintil (e a informal); é re-baseline de distribuição, não de
   total. Medir comida/consumo; não calibrar.
5. **Legado sem atribuição individual.** O split formal/legado é do setor, não
   da pessoa; não prometer "subemprego formal" vs "subemprego legado" sem um
   identificador que o modelo não tem.
6. **Save/performance.** 9 doubles/cidade (~60 KB) e a matriz no status; medir
   tick e tamanho na leva 2. O 365 d já roda ~862 s; não piorar sem medição.
7. **Determinismo.** Ordem fixa nível→slot; nenhuma iteração sobre hash;
   nenhuma EMA nova sem hash. Round-trip `N = K + (N−K)` bit-exato obrigatório.
8. **Calibração disfarçada.** Não escolher D1/`jobs_per_unit` para "fechar" o
   ILO; a Parte B é mapa, não calibração. O equilíbrio é critério do flip.

## 7. Decisões em uma linha (para o orquestrador)

| id | decisão | recomendação |
|---|---|---|
| D-R6d-1 | definição/métrica | subemprego por origem; taxa no emprego + share da força |
| D-R6d-2 | ordem/promoção | própria > abaixo > informal > desempregado; reserva antes do match |
| D-R6d-3 | relógio R6c | pausar enquanto subempregado; separação entra em 0–3 |
| D-R6d-4 | salário/distribuição | salário do slot (já) + corrigir `compute_strata_market` |
| D-R6d-5 | estado/save | matriz 3×3 + marcador (~60 KB) |
| D-R6d-6 | conservação | own + under + informal + truly + inactive = people; residual publicado |
| D-R6d-7 | flag | `rework.underemployment` false; sem flip; harness CLI |
| D-R6d-8 | ILO | D4 não reduz o ILO; medir subemprego separado |
| D-R6d-9 | prioridade | manter prioridade + medir deslocamento; gate usa banda real |
| D-R6d-10 | ordem | D4 primeiro; equilíbrio (fase b/D1/ICP) antes do flip |

## 8. Implementação (leva 2, 03/12/2026)

> **Status:** implementado atrás de `rework.underemployment` **default false**,
> **sem flip** e sem calibração. Worktree `G:/projetos/opengs-wt-r6`, branch
> `rework/r6-trabalho`. Commits `93f4c683` (núcleo), `357bd901` (save),
> `aacc054a` (testes), `25cb9a71` (harness RT) e `fc5f6bb3` (close global).
> O flip continua aguardando o equilíbrio da Parte B; D4 não é alavanca de ILO.

### 8.1 O que foi implementado

1. **Estado (D5).** `Pop` ganhou a matriz 3×3 `underemployed_matrix[origem][slot]`
   (somente `slot < origem`) e o marcador `underemployment_ready`/`last_day`.
   `by_origin`, `by_slot`, total, taxas, perda de renda, média paga e resíduos
   são **derivados** da matriz (`underemployment.cpp`/`underemployment.h`).
   Helper puro `build_matrix` garante a ordem fixa origem→slot e nunca cria
   pessoas (`safe_nonneg` + `isfinite`).
2. **Ordem/promoção (D2).** Em `labor_day`, antes do `employment::step`,
   `reserved[level] = min(underemployed_prev[level], vacancy[level])`; só
   `vacancy − reserved` vai ao matching. A cascata de alocação continua com a
   vaga **cheia** e grava a matriz do dia. O deslocamento é o mesmo passo rodado
   numa cópia das células com a vaga cheia (`counter.hires − step.hires`).
3. **Relógio R6c (D3).** Não há caminho novo: o subempregado é `employed`, não
   entra no pool de desemprego nem nas faixas; o `h(d)` pausa por construção.
   A separação dele sobe o desemprego agregado e entra na faixa 0–3 no
   `sync_informality_after_labor` (comentário explícito no código).
4. **Salário/distribuição (D4).** O salário continua o do slot. Quando ON,
   `compute_strata_market` usa `avg_paid[level] = wage_income_by_level /
   employed_by_level` (fallback `wage_by_level` se o nível estiver vazio) e
   renormaliza os pesos, preservando `pop.wage_income`; OFF mantém a fórmula
   antiga bit a bit.
5. **Save/status (D5/D1).** Bloco aditivo por cidade
   `underemployment: {version, enabled, matrix, last_day}` só com a flag ON e a
   matriz pronta; load com bloco lê e nunca re-semeia; load antigo/sem bloco
   zera o marcador e o primeiro `labor_day` recomputa da cascata (dia 0
   honesto). Status cidade/nação publica total, taxa no emprego,
   `share_LF`, `rate_by_level`, `by_origin`, `by_slot`, matriz, `income_gap`,
   `avg_slot_wage`, `promoted_today`, `reserved_today`, `displaced_today` e os
   resíduos. OFF não ganha chave.
6. **Invariante (D6/D8).** `check_invariants` rejeita (e o tick reverte) NaN,
   negativo, matriz acima do emprego e identidade por nível fora da tolerância
   quando a flag está ON; o resíduo é sempre publicado.
7. **Flag/harness (D7).** `data/definitions/economy/rework.json` tem
   `"underemployment": false`; `definitions_loader.cpp` publica o estado
   efetivo em `get_rework_params`. `tools/c1_world_ai_365.gd` e
   `tools/economy_save_load_roundtrip_test.gd` aceitam `--underemployment=0/1`
   e `OGS_C1_UNDEREMPLOYMENT`.

### 8.2 Provas de determinismo e regressão

| prova | resultado |
|---|---|
| OFF 10 d (`c1`) | `trajectory_sha256 = d5365133…` (byte-igual ao pin) |
| RT OFF 31 = 30+1 | `save = 21574544…`, `status = 634fabfe…` (pins R6c) |
| RT ON b+c+d 31 = 30+1 | `save = 47b2a45c…`, `status = fc63c757…`, 0 diffs, save 48,97 MB |
| `sim_unit_tests` | **341/341 casos, 13.559 asserts**, exit 0 |
| ON b+c+d 90 d | `trajectory_sha256 = 5b2c258d…`, drift +0,002908, max diário 0,004671, comida v2 26/179, 0 falências, 0 violações |
| ON b+c+d 365 d | `trajectory_sha256 = bdcdd746…`, drift +0,002277, max diário 0,005463, comida v2 55/179, 15 falências, 0 violações, 888 s |

O save ON 31 d cresceu de 48,85 MB (R6c) para 48,97 MB; a matriz é
~9 × 8 B × 834 cidades (~60 KB brutos) + overhead JSON, dentro do previsto.

### 8.3 Caracterização 90 d (sem calibrar)

Global: 22.314.463 subempregados = **4,032% do emprego** / **2,218% da força**.
ILO global **19,0324%** vs b+c **19,0308%** (Δ **+0,0016 p.p.**). A fórmula do
ILO não olha o subempregado (ele é `employed`), como o desenho previu.

| nação | subemprego (pessoas) | taxa no emprego | share da força | ILO ON | ILO b+c | Δ p.p. |
|---|---:|---:|---:|---:|---:|---:|
| USA | 601.774 | 1,617% | 0,931% | 29,234% | 29,234% | −0,0001 |
| CHN | 2.498.572 | 2,496% | 1,414% | 23,665% | 23,661% | +0,004 |
| NGA | 266.286 | 2,920% | 1,332% | 11,960% | 11,962% | −0,002 |
| SGP | 33.326 | 1,940% | 1,020% | 32,585% | 32,605% | −0,020 |
| BRA | 2.602.826 | 11,130% | 6,372% | 23,035% | 23,034% | +0,001 |

Deslocamento acumulado em 90 d: **21,55 contratações**; reservado 291,4 M e
promovido 229,4 mil. A reserva é quase inerte porque, na maioria dos dias, a
vaga do próprio nível já está ocupada pelos incumbentes (o matching não teria
slot aberto de qualquer forma). Não há ganho de ILO; o estoque é de status e
renda (D-R6d-8/9).

### 8.4 Caracterização 365 d (b+c+d, desanexada)

Global: 22.817.342 subempregados = **4,934% do emprego** / **2,242% da força**.
ILO global **5,46105%** vs b+c **5,46153%** (Δ **−0,0005 p.p.**); informalidade
**90,0155%** vs **90,0141%**; UR **55,7206%** vs **55,7193%**. O equilíbrio
saturado de 365 d não muda: D4 é leitura, não alavanca.

| nação | subemprego (pessoas) | taxa no emprego | share da força | ILO ON | ILO b+c | Δ p.p. |
|---|---:|---:|---:|---:|---:|---:|
| USA | 1.014.751 | 3,273% | 1,568% | 5,3855% | 5,38% | ~0 |
| CHN | 1.504.590 | 1,809% | 0,847% | 5,4829% | 5,49% | ~−0,007 |
| NGA | 395.106 | 5,130% | 1,914% | 5,3680% | 5,38% | ~−0,012 |
| SGP | 37.747 | 2,633% | 1,140% | 5,2896% | 5,29% | ~0 |
| BRA | 2.298.308 | 11,782% | 5,564% | 5,6867% | 5,69% | ~0 |

Deslocamento acumulado em 365 d: **13.700 contratações**; reservado 2,006 B e
promovido 659,4 mil. O estoque cresce de 4,03% para 4,93% do emprego entre 90 e
365 d; o ILO e a informalidade ficam dentro de 0,001 p.p. do b+c. Resíduos de
identidade ~1e-9 ou menores; nenhuma violação.

### 8.5 Leitura e limites

- **A reserva é majoritariamente declarativa.** Ela só desloca contratação
  quando a vaga do nível excede o emprego do nível; como a cascata e o pêndulo
  mantêm os incumbentes nos slots, o deslocamento medido é pequeno (21,55 em
  90 d; 13.700 em 365 d). O número é publicado, não escondido.
- **O estoque de subemprego é baixo no mundo medido** (4,03%/4,93% do emprego),
  concentrado em BRA (11,1%/11,8%) e nos níveis 1–2; não é a informalidade
  (90% do desemprego) nem o ILO (5,5% no 365 d).
- **A correção de estrato** muda a distribuição (média paga), não o total; o
  efeito de comida ficou em 26/179 (90 d) e 55/179 (365 d), praticamente o
  mesmo do b+c (26 e 54).
- **Nada foi calibrado.** O flip segue bloqueado; o critério é o equilíbrio da
  Parte B (demanda formal financiada), não o ILO saturado nem D4.

### 8.6 Reprodução

Artefatos em `G:/opengs_tmp/r6/` (fora do repositório), sob o lock
`G:/opengs_tmp/opengs_godot_test.lock`:

```powershell
# OFF 10 d (pin)
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- `
    --days=10 --r5-diag --out=G:/opengs_tmp/r6/r6d_off10.json

# RT ON b+c+d 31 = 30+1
& $godot --headless --path . --script res://tools/economy_save_load_roundtrip_test.gd -- `
    --days=31 --save-at=30 --people-cohorts=1 --people-maslow=1 --people-tfr=1 `
    --people-employment=1 --people-education=1 --people-migration=1 `
    --r5g-income-groups=1 --basket-split=1 --services-demand=1 `
    --informality-endogenous=1 --underemployment=1

# ON b+c+d 90 d / 365 d
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- `
    --days=90 --r5-diag --r3-diag --services-demand=1 `
    --informality-endogenous=1 --underemployment=1 `
    --out=G:/opengs_tmp/r6/r6d_on90.json
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- `
    --days=365 --r5-diag --r3-diag --services-demand=1 `
    --informality-endogenous=1 --underemployment=1 `
    --out=G:/opengs_tmp/r6/r6d_on365.json
```

O `r6d_on90.json` foi gerado antes do ajuste do close global por pool; a taxa
global de 4,032% acima vem da soma dos pools do dia 90 (mesma fonte diária). O
`r6d_on365.json` já traz o close corrigido.
