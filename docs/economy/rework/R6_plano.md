# R6 — Trabalho real

Objetivo: substituir o resíduo contábil de serviços e dar canais reais a demanda,
informalidade e subemprego (fase (a) do `POS_R5_simulacao.md`). Método R5: cada
sub-fase atrás de flag, OFF byte-idêntico até flip, estado novo em bloco aditivo
do save, round-trip `N = K + (N−K)` bit-exato, suíte completa, QA independente.

## Doutrina: jogo > planilha

O R6 é um jogo, não uma planilha a reproduzir. O realismo que perseguimos é
**âncora do dia 0 + banda de sanidade**: o dia 0 é ancorado em dado/proxy
declarado, e a simulação tem de ficar dentro de uma banda plausível — não
aderir ao número diário de nenhuma fonte. Depois da âncora, **quem manda são os
mecanismos do jogo e o player**: preço, caixa, matching, demanda e decisão
política sustentam o mundo; o dado não vira regra diária nem trava o tick.

O alvo é **aproximação na média**, nunca aderência dia a dia. Toda
"muleta" (constante, proxy, curva declarada) entra com nome, fórmula, dono e
**data para morrer** — quando o dado real ou o mecanismo definitivo chegar, ela
sai. Nenhum número é inventado para fechar um gate; se o dado não existe, o
sistema declara a ausência ou a proxy, e o gate mede o que o mecanismo
produziu.

## Contexto herdado do R5g

O QA do R5g (`docs/economy/rework/qa/qa_r5g.md`) fechou com três pendências que
esta fase cobre:

| pendência | origem | sub-fase |
| --- | --- | --- |
| repartição da cesta (`need × Π(1 − share_i)`) | `consumption.cpp` | R6a |
| comida global ~111 (não atingida; 119 no 365 d) | QA R5g §3.9 | R6a |
| LIC estrutural (ILO 10,07% vs banda 8,22%) | QA R5g §4g | R6b (canal de vagas) |
| SGP com educação alta abaixo do portão de comida | QA R5g §3.8 | R6a |

Números de referência do QA (artefatos em `G:/opengs_tmp/r5/`):

- 10 d ON (`r5g_fixqa_on10.json`): 130/179 nações abaixo do portão de comida
  (0,975), mediana 0,9027, drift −0,003821; SGP `food_avg30 = 0,7859`.
- 10 d OFF (`r5g_fixqa_off10.json`): 113/179, mediana 0,9283; SGP 0,8649.
- protótipo de correção local (`OGS_LEVA2_FIXALLOC`, `leva2_fixalloc10.json`):
  13/179, mediana 1,0000, drift −0,003507, hash `8e0afc70`; SGP 0,9 (o resíduo
  é o dia 1 sem compra: 9 dias ÷ janela de 10).

## R6a — repartição da cesta (flag rework.basket_split)

Corrigir o defeito pré-existente `need×Π(1−share)` documentado no QA do R5g:
com estoque dividido entre produtos, o consumo encolhe multiplicativamente em
vez de repartir. Desenho: consumo reparte a necessidade sobre a soma das shares
disponíveis (alocação proporcional com substituição declarada), sem criar bem
do nada e conservando massa/dinheiro. ON re-baselina o mundo (QA mediu gate 10 d
130→13/179 com protótipo: caracterizar o novo baseline e RECALIBRAR as
constantes de consumo/produção para os alvos: comida global ~111, falências
~9±2, SGP com educação alta sem derrubar comida). Gates 10/90 ON + OFF
byte-igual + round-trip.

### Defeito (código atual)

`gdextension/src/sim/consumption.cpp:397-453` (loop da cesta alimentar em
`phase_income`):

- `avail_ge[slot] = market.stock × food_calories(product)`;
- `want_ge = remaining_need_total × (avail_ge[slot] / total_avail)`, com
  `total_avail` calculado UMA vez, antes do loop;
- `remaining_need_total -= quantity × factor`.

Com `k` produtos e shares `s_i = avail_ge_i / total_avail`, a fração consumida
quando estoque e caixa não prendem é `1 − Π(1 − s_i)`, não `Σ s_i = 1`. Casos
medidos: SGP dia 2 (0,102/0,898) → 90,8%; dia 9 (0,692/0,308) → 78,7%; cinco
produtos com shares iguais (0,2 cada) → 67,2%.

### Desenho

1. Necessidade `N` (t-eq), fator de elasticidade `demand_scale` e orçamento `B`
   como hoje. `N_eff = N × demand_scale`.
2. Disponibilidade calórica por produto `A_i = S_i × f_i`; conjunto ativo
   `Active = {i : A_i > 0, f_i > 0, p_i > 0}` e `A_active = Σ_{Active} A_i`.
3. Alocação proporcional estática: `x_i = N_eff × A_i / A_active` (soma exata
   `N_eff`). Forma sequencial equivalente (water-filling, determinística na
   ordem dos slots): a cada produto, `x_i = min(R, R × A_i / A_active)`; ao
   esgotar um produto, ele sai do conjunto ativo e `A_active` é recalculado. É
   a correção do denominador: `total_avail` inicial → `A_active` corrente.
4. Subordinação física: `t_i = x_i / f_i ≤ S_i` (o estoque limita; a sobra de
   calorias é redistribuída entre os demais ativos).
5. Orçamento: se `Σ t_i p_i > B`, declarar a regra de substituição — comprar
   primeiro o menor custo por caloria (`p_i / f_i`) e escalar o restante; o que
   não couber fica não consumido (satisfação < 1, sem inventar consumo).
6. Bordas: `A_i = 0` → produto fora do conjunto ativo (nunca divide por zero);
   produto único → `x = min(N_eff, A)`; estoque zero → nada comprado; preço ou
   fator inválidos → produto pulado, como hoje; `A_active = 0` → retorno 0 sem
   efeito colateral.
7. Conservação: para cada produto, `quantidade` removida do estoque é
   exatamente a registrada em `consumed_total/consumed_today`; o pagamento é
   `quantidade × preço` e sai do caixa para `firm_receive`/`revenue_by_product`.
   Nenhum bem ou dinheiro é criado; `consumed_ge ≤ N_eff ≤ N` e
   `satisfaction = consumed / need ∈ [0, 1]`.

### Re-baseline e calibração

- O protótipo de QA (só o denominador corrigido) derrubou o portão de 10 d de
  130 para 13/179 e levou a mediana a 1,0000. O baseline ON novo precisa ser
  caracterizado em 10/90/365 d antes de qualquer ajuste de constante.
- Alvos declarados: comida global ~111 em 365 d; falências ~9 ± 2; SGP com
  educação alta sem queda de comida. Constantes candidatas (só depois de
  medir): `kNeedPerCapita`, `kPriceElasticityBasic`, `kExternalIncomePerCapita`,
  `kServiceFoodGuardDays` e o envelope de produção de alimentos. Nenhum número
  será escolhido para "fechar o portão"; cada mudança terá causa medida.
- O resíduo de 0,9 em 13 nações com o protótipo é o dia 1 sem compra (9/10),
  não deficit de repartição — a caracterização deve separar o artefato de
  janela do consumo real.

### Gates

10 d e 90 d ON (com o default do jogo) e OFF byte-igual ao pin R5g; round-trip
`31 = 30 + 1` bit-exato nos dois braços.

### Estado: COMPLETA (03/12/2026)

R6a fechada com o flip do default autorizado pelo dono:

- `data/definitions/economy/rework.json` → `"basket_split": true`. `false`
  explícito (JSON ou `--basket-split=0`) continua respeitado e volta ao
  caminho antigo de `consumption.cpp` bit a bit.
- A flag é **configuração de fluxo diário, não estado**: não entra no save
  (`world_state.h`: "Nao e' chave do save") e **não exige migração** de save.
- Harness `economy_save_load_roundtrip_test.gd` passou a ler o default do JSON
  quando não há override (o `c1_world_ai_365.gd` já fazia); `--basket-split=0/1`
  continua soberano.
- Evidência sob o lock (`G:/opengs_tmp/r6/r6a_flip_*`): default 10 d
  `trajectory=d5365133…` (v2 0/179), round-trip ON 31 = 30+1
  `d7d78696…`/`d1b23430…` (0 diffs), OFF explícito `b2ffb101…` (v2 105/179;
  legado 113/179), boot headless sem `push_error` logando
  `[R6a] cesta alimentar: basket_split=1 (reparticao corrigida)`;
  `sim_unit_tests` **314/314**, 5.903 asserções, exit 0.
- Pendências medidas (alvo de falências 9±2, 55 casos de comida e corte de
  elasticidade) seguem no R6b, como documentado no `R6a_desenho.md` §8.

## R6b — serviços por demanda (flag rework.services_demand)

Vagas de serviço deixam de ser o resíduo `força−plantas` (`sim_core.cpp:1541-1560`)
e respondem ao gasto Maslow das famílias por nível/quintil, com preço,
produtividade e liquidez do setor. OFF mantém o resíduo atual.

### Código atual

`gdextension/src/sim/sim_core.cpp:1541-1560` (`phase_accounting`):

```
residual_labor   = max(0, labor_force − modeled_jobs_total)
service_supply   = residual_labor × (1 − natural_unemployment)
service_jobs    += (service_supply − service_jobs) × kServiceAdjust
```

O alvo `service_supply` não olha demanda, preço nem caixa do setor. O salário do
setor (`service_wage`) e a folha são resolvidos em `labor_day`/`services_day`;
o emprego é o resíduo, não uma decisão econômica.

### Desenho

- Demanda: `pop.maslow_spend[2]` (serviços básicos) e, quando Maslow OFF, o
  gasto de serviço legado (`pop.service_spend`); por quintil,
  `stratum_service_spend[s]`.
- Conversão em vagas: `vagas = gasto / (preço do serviço × produtividade por
  trabalhador)`, com piso zero; preço vem de `city.service_markets` e a
  produtividade do valor adicionado por trabalhador do setor.
- Liquidez: teto pela capacidade de pagar a folha (`service_cash`/`service_sub`
  no R1a); sem caixa, a vaga não abre.
- Suavização declarada (`kServiceAdjust` ou equivalente) para não oscilar dia a
  dia; estado publicado por setor/quintil para o status e a IA.
- OFF: caminho residual de hoje, bit a bit.

### Estado: IMPLEMENTADA atrás de flag (03/12/2026; dado ICP plugado 04/12/2026)

- Flag `rework.services_demand` (default false; flip proibido). ON: D1 envelope
  doméstico **com o share de serviços da nação do ICP 2021** (dado `share_total`
  ou fallback declarado do grupo; §8.8 do `R6b_desenho.md`), D5 demanda total,
  V*/V_ema (30 d)/V_posted (só com caixa, D6), folha única D2 e legado D3.
- Save aditivo por cidade (EMA + legado + marcador); round-trip ON 31 = 30+1
  `85015617…`/`fbbdbf32…` (pré-ICP, 0 diffs) e, com o dado ICP,
  `860167f8…`/`6c0f5296…` (mesmo `load diff: nenhum`); OFF
  `21574544…`/`634fabfe…` (pins). O harness RT recarrega as definições estáticas
  no `_load_chains`, comum ao mundo direto e ao restaurado (`94fef1b4`).
- Gates ON (proxy/leva 2): 10 d 0/179 (traj `59ba136a…`), 90 d 25/179 (traj
  `1ee8a66c…`), 365 d desanexado v2 54/179 (traj `f2520163…`, 15 falências).
  Com o dado ICP, 90 d `06580bd0…` e 365 d `96725787…` (comida 54/179,
  15 falências, ILO 5,490%, informalidade 89,939%, drift +0,003353).
- Caracterização 90 d com ICP: ILO global 18,891% e informalidade 57,76% (ambos
  iguais aos da calibração C `d254fe5a…`); formais de serviço 1.118.707 →
  1.032.386 (−7,7%), capex 5.259.160 → 4.843.670, `budget_low` 1.390 → 1.433,
  comida 26/179, 0 falências/violações, drift −0,002602.
- Achado: subir o share de demanda quase não moveu o formal em 90 d; o gargalo
  segue no orçamento de investimento (leitura para a síntese do flip). A
  separação público/privado das rubricas `actual` fica para o R8. O residual de
  `phase_accounting` está corrigido pelo fix 4 (§8.4 do `R6b_desenho.md`).
- Suíte C++ no HEAD: 357/357 casos, 13.701 asserts.
- Dado ICP 2021 plugado (04/12/2026): `data/definitions/economy/service_consumption_shares.json`
  (builder `tools/data_pipeline/build_service_consumption.py`), **161/179**
  nações; fallback = mediana ICP do grupo (LIC 0,375/LMC 0,508/UMC 0,565/
  HIC 0,604; INX/ausente 0,555556). Guarda `push_error` quando a flag está ON e
  o arquivo falta/está incompleto; OFF inerte. Commits `4d96c411`/`a210cb80`/
  `543b7fbc`/`94fef1b4`. Detalhe em `R6b_desenho.md` §8.8.

## R6c — informalidade endógena (flag rework.informality_endogenous)

Fração informal reage a custo de formalização, demanda e desemprego (canal
esboçado em `informality.cpp`), mantendo a medição ILO do R5d e a semente por
grupo do R5g como dia 0.

### Código atual

- Semente: `seed_informality` (`informality.cpp:166`) + `nation_informal_base`
  (ILOSTAT > default por grupo de renda > âncora de renda).
- Ajuste: `formalize_informality` (`informality.cpp:223-265`), mensal (A6):
  `target = share × (1 − driver)`, com `driver = kFormalizationIncome ×
  income_index + kFormalizationEducation × education_above +
  kFormalizationInfra × infra + kFormalizationEnforcement`, aproximado por
  `kInformalFormalizationRate = 0,02`. O canal de demanda e desemprego não
  existe.

### Desenho

- Manter a semente do R5g como dia 0 (dado/proxy declarado) e a identidade ILO
  de medição do R5d como contrato de status.
- Tornar o alvo mensal função de: custo de formalização (driver atual),
  demanda de serviços (R6b) e desemprego/ociosidade do quintil; declarar o
  sinal e a elasticidade de cada termo, com limites [0, 1].
- Estado novo por quintil (alvo/velocidade/última atualização) em bloco
  aditivo do save; OFF mantém `formalize_informality` exatamente como hoje.

### Status da leva 2 (03/12/2026)

- Implementada atrás de `rework.informality_endogenous` (default `false`; flip
  proibido até R6d): rampa de 12 meses, curva central `d0=3`/`0,04`/`0,40`,
  `kFormalizationDemand=0,10`, estoque por estrato + 4 faixas, dupla leitura
  (R5d e B7), save aditivo. Commits `388434c6` (núcleo), `80158907`
  (testes+CMake), `1a82b804` (harness); detalhe em `R6c_desenho.md` §6.
- Fix do sinal de demanda: o driver de formalização lê só o estado salvo e o
  load deriva os shares; RT ON b+c 31 d bit-exato (save `4bba2721…`), OFF nos
  pins `21574544…`/`634fabfe…`, `load diff: nenhum`.
- ON b+c 90 d (sem calibrar): ILO global 21,80% → **19,03%**; USA 37,14% →
  **29,23%** (projeção central 29,00%), CHN 28,72→23,66, NGA 11,44→11,96, SGP
  41,54→32,61, BRA 27,68→23,03; comida 26/179 (OFF 25), 0 falências, drift
  +0,003036, 0 violações. Sensibilidade 90 d: lenta 19,22% (global), rápida
  18,34%.
- `sim_unit_tests` no HEAD: **333/333 casos, 13.474 asserções**, exit 0.
- 365 d ON b+c desanexado (`3fd3af22…`): ILO global **5,46%** (informalidade
  90,01%; USA 5,38, CHN 5,49, NGA 5,38, SGP 5,29, BRA 5,69 — abaixo da projeção
  central de 10,7–14,8%, saturação de `u(1−inf)/L`), comida 54/179, 16
  falências, drift +0,002415, 0 violações/0 travados. Sem calibrar.
- O 90 d não fecha sozinho e o LIC não é o alvo; o ganho vem de HIC/UMC. Flip
  segue bloqueado até R6d.

## R6d — subemprego D4 (flag rework.underemployment)

Trabalhador aceita vaga abaixo da qualificação; excedente vira subemprego
declarado com métrica publicada (usar a cascata de slots do `labor_day`;
adicionar estado + publicação + bloco de save).

### Código atual

`gdextension/src/sim/labor.cpp:488-522`: `cascade_assign` percorre
`edu` de cima para baixo e preenche `slot <= edu`; o sobrequalificado já ocupa
a vaga de baixo (`assigned[edu][slot]`), mas o excedente não é publicado nem
persistido. Campos existentes: `vacancies_by_level`, `unfilled_by_level`,
`filled_by_slot`; `employment.h` já declara vagas abertas por slot para a
cascata.

### Desenho

- Métrica: `underemployed[level] = Σ_{slot < level} assigned[level][slot]`
  (pessoa qualificada `level` ocupando vaga `slot` inferior); taxa =
  subemprego / emprego do nível, publicada por cidade/nação.
- Estado: matriz/diagonal por nível no `Pop`, atualizada no `labor_day`; com
  `people.employment` ON, o pêndulo passa a considerar a vaga ocupada por
  sobrequalificado como preenchida (não cria vaga).
- Save: bloco aditivo `underemployment` (por nível e agregado), presente só com
  a flag; load antigo cai em zero declarado.
- OFF: cascata e publicação atuais sem o bloco novo.

### Estado: IMPLEMENTADO atrás de flag (leva 2, 03/12/2026)

Leva 2 implementada com `rework.underemployment` **default false** e **sem
flip**. `R6d_desenho.md` §8 registra o contrato executado e as medições. O que
entrou: matriz 3×3 por cidade (origem → slot) como único estado; reserva da vaga
do próprio nível antes do `employment::step` (o resíduo vai ao matching) e
deslocamento medido pelo mesmo passo com a vaga cheia; pausa do `h(d)` do R6c
enquanto subempregado (separação entra em 0–3); `compute_strata_market` com a
média paga por nível quando ON, preservando o total; status por origem/slot,
taxa no emprego, `share_LF`, perda de renda e resíduos; save aditivo (matriz +
`last_day`, load antigo semeia vazio); invariante de pessoas (NaN/negativo/
matriz acima do emprego/identidade fora da tolerância reverte o tick).

**Provas (03/12/2026, worktree `G:/projetos/opengs-wt-r6`).** OFF 10 d
`trajectory_sha256=d5365133…` (byte-igual ao pin). RT OFF 31 = 30+1
`save=21574544…`/`status=634fabfe…` (pins do R6c). RT ON b+c+d 31 = 30+1
`save=47b2a45c…`/`status=fc63c757…` (0 diffs; save 48,97 MB). ON b+c+d 90 d
`5b2c258d…`: drift +0,002908, max diário 0,004671, comida v2 26/179, 0
falências, 0 violações. Subemprego global no d90: **4,032% do emprego** /
**2,218% da força** (22,31 M pessoas). Por nação (taxa no emprego / share da
força): USA 1,617%/0,931%, CHN 2,496%/1,414%, NGA 2,920%/1,332%, SGP
1,940%/1,020%, BRA 11,130%/6,372%. O ILO **não cai**: global 19,032% vs b+c
19,031% (Δ +0,0016 p.p.); por nação Δ ≤ 0,02 p.p. (SGP −0,020, CHN +0,004, NGA
−0,002, BRA +0,001, USA −0,0001). Deslocamento medido em 90 d: **21,55
contratações**; reservado acumulado 291,4 M e promovido 229,4 mil — a reserva é
quase inerte porque a vaga do nível já está ocupada pelos incumbentes. Resíduos
de identidade ~1e-10. `sim_unit_tests` **341/341 casos, 13.559 asserts**.

**365 d b+c+d desanexado:** `trajectory_sha256=bdcdd746…`, drift +0,002277,
max diário 0,005463, comida v2 55/179, 15 falências, 0 violações, 888 s. ILO
global **5,46105%** vs b+c 5,46153%; informalidade **90,0155%** vs 90,0141%; UR
**55,7206%** vs 55,7193%; subemprego global **4,934% do emprego** / **2,242%
da força** (22,82 M). Deslocamento acumulado 13.700 contratações (reservado
2,006 B, promovido 659,4 mil). **O flip continua bloqueado**: D4 é métrica de
status/renda, não alavanca de ILO; o equilíbrio (Parte B, demanda formal
financiada) é o critério. Nada foi calibrado nesta leva.

## Fase B (b) — investimento endógeno: leva 1 de desenho (03/12/2026)

**Status: IMPLEMENTADO atrás da flag (b1, 03/12/2026), default `false`; sem
flip.** O contrato completo e a caracterização estão em
`docs/economy/rework/FB_desenho.md` §8. Núcleo/assert t16/save aditivo v46 em
`9d110ea2`/`24f24b6b`/`b4864913`; correção dos dois testes (EMA pura e shrink
por capacidade) + harness A/B em `0bbbb2c3`.

Gates: `sim_unit_tests` **357/357** (13.701 asserções); OFF 10 d
`trajectory=d5365133…` byte-igual; RT OFF `21574544…`/`634fabfe…`; RT ON
b+c+d+invest 31 = 30+1 `758fbc28…`/`87423848…` (0 diffs); 90 d b+c+d SEM
invest `5b2c258d…` (probe neutro) e ON `c80070c0…`, comida 26/179 nos dois, 0
falências, 0 violações. Com ON o caminho antigo de entrada/saída semanal é
substituído pelo fechamento mensal: nascimentos 4.004 → 289 e emprego formal de
serviço 6,39 M → 0,77 M nas 5 nações do diagnóstico (USA/CHN/NGA/SGP/BRA),
ILO e informalidade praticamente estáveis. Contador D-FB-16 dominante (sem
`no_data`): `budget_low=1.237` > `margin_low=986` > `queue_full=336` >
`daily_cap=63` > `unmet_low=48`; `affordable_low=no_land=sector_cap=0`. O
contador é cidade×setor (sem dimensão de renda). O 365 d ON b+c+d+invest terminou com `3c920722…`: comida v2 56/179 (contra
55/179 no b+c+d sem invest), drift 0,003406 (contra 0,002277), 14 falências de
planta (15), 2.598 falências de serviço (17.986, −86% porque o `loss_days`
antigo não roda com ON), 0 violações/0 travados, dinheiro 6.577,2 M (6.569,8 M).
**Sem merge/flip.**

**Calibração b1 (03/12/2026):** braço C adotado — retenção 60% (era 50%),
fila K=16 (era 8), gatilho ON margem 6%/unmet 8% (eram 8%/10%), warm-up 15
observações (era 30) e limiar de margem do ON separado do gate legado. O 90 d
ON final é `d254fe5a…`: **1.118.707** formais de serviço e 5.259.160 de capex
(base 769.055/3,55 M; OFF 6,39 M). **O alvo de transição de 6,39 M não foi
atingido** (17,5%): com `capital_per_unit/jobs_per_unit ≈ 2,67`, o patamar OFF
exigiria ~17 M de capex em 90 d — acima do teto do orçamento mesmo com
retenção de 100% (~8,8 M) e do "teto" do próprio desenho (~4,6 M). O
diagnóstico mostra crédito C3/C4 ativo (58,7% do capex base; 62,6% em C),
poupança zero pela reserva alimentar de 6 meses e `budget_low` dominante;
nenhum bug de crédito a consertar. Tabela dos braços e diagnóstico em
`FB_desenho.md` §8.6. Gates: RT ON 31 `7c0a28a2…`/`90f0c11b…` (0 diffs),
OFF 10 d `d5365133…`, `sim_unit_tests` 357/357, headless OK. O 365 d ON final
(`fb1_cal_on365.json`) fechou `174e81dc…`: comida v2 **52/179** (base 56),
drift **0,004371** (base 0,003406), **10 falências de planta** (base 14),
**2.709 falências de serviço** (base 2.598; b+c+d 17.986), 0 violações/0
travados, dinheiro 6.583,6 M (base 6.577,2 M) — estável, sem colapso. O
`c1` não publica emprego formal por setor em 365 d; o número exato não é
afirmado. Detalhe no §8.6. **Sem merge/flip.**

Diagnóstico (run 90 d default, `G:/opengs_tmp/r6/fb_diag.json`): o teto
`kServiceMaxPerSector = 4` (e `kServiceOpensPerDay = 5`) existe, mas no run de
90 d **não é a restrição agregada** (8,2 nascimentos/cidade/90d contra 450
possíveis); o gate de entrada + solo comercial é o primeiro gargalo. O caixa
também não é: margens de 12,5–36,6% e `unmet` de 14–93% com envelope de
poupança 240–746 anos do capex mensal. Nada deprecia (só moradia, mina e
frota); planta/serviço só saem por prejuízo de 60 d ou crise D-126 (90 d:
399 liquidações, 650 hibernações, 2.667 falências de serviço). O circuito
isolado equilibra em ~1,3–2,5× o emprego formal de negócios (0,1–0,4% da
força), não em 87%: o gap de 59–73× é de demanda, não de capex (~2,67
XGS/vaga). A reconciliação salário×receita (t16) é gate obrigatório antes de
calibrar. Decisões D-FB-01..16 e o assert t16 estão no `FB_desenho.md` §2(k)
e §3.

### Fase B (b2) — investimento endógeno INDUSTRIAL: leva de implementação (04/12/2026)

**Status (04/12/2026): FASE B COMPLETA (b1 + calibração + ICP + b2).**
Implementado atrás da flag (mestra `investment_endogenous` + sub-chave
`industry`, default false); o gate ON 90 d FECHA. O flip fica pendente da
síntese do dono; sem merge/flip. Contrato completo em
`docs/economy/rework/FB2_desenho.md`. Base `a55e199b`.

- **Implementação:** `cbf9a0db` (EMA/gatilho/fila), `0a38c289`
  (depreciação/saída/D-083), `646fb123` (save aditivo), `9955e7de` (teste
  C++), `49bf4690` (chave industrial só quando verdadeira preserva o pin OFF),
  `870b5663` (fix do leilão, `bank_money_delta`) e `fc8e3da4` (fix da
  distribuição com `private_share` em [0,1] + teste C++ do drift).
- **Gate 90 d:** OFF 10 d `d5365133…` byte-igual; ON 90 d b+c+d+invest+industry
  **verde** (`stalled=0`, `drift=−0,002447`, `trajectory=c2097284…`, comida
  26/179); controle sem indústria `06580bd0…`; RT ON 31 bit-exato
  (`save=05026b40…`, `status=1a41ebf7…`). A causa do drift de 5.053,83 era a
  distribuição com `private_share > 1` quando a depreciação b2 passa do lucro
  estatal (CHN-HAR + CHN-WEI); ver `FB2_desenho.md` §7.3. O 365 d desanexado
  fechou `84bd0f8c…`, `stalled=0`, drift +0,006053, comida 53/179, ILO 5,463%
  (`fb2_on365.json`).

- **Diagnóstico (run 90 d default, `G:/opengs_tmp/r6/fb2_diag.json`, 5 nações,
  `trajectory=f6feb1ef…`):** 74 investimentos (50 privados + 24 de grupo), mas
  a capacidade **industrial** líquida nova foi **47,1 t/dia** contra **580,8
  t/dia primários**; 14 nascimentos de prédio (7 primários + 7 industriais),
  0 mortes (a saída foi pela D-126). O estoque industrial é 283 plantas /
  31.998 t/dia / 245.046 vagas, com livro diário de receita 506.076 e lucro
  394.080 (margem 77,9% — artefato t16). O canal de hoje investe em
  comida/mineração, não em fábrica.
- **Nada deprecia planta** (só moradia/mina/frota; o b1 deprecia serviço). A
  classe **D-083** (mina sem trabalhador: 13–14 falências no 365 d do QA R6a)
  não tem canal de saída; o b2 a trata como **ociosidade → hibernação**.
- **Proposta:** margem EMA **por planta** (`profit/revenue`, α=1/30); gatilho
  mensal margem ≥ 6% + `unmet` ≥ 8%; tamanho
  `clamp(unmet×1,25, min_viável, affordable)` com a escala do bootstrap (não
  `kMinCapacity=2`); funding caixa→poupança→crédito C3/C4 com identidade
  fechada; depreciação 4%/2% com manutenção 50%; saída −5%/6 m → 10%/mês →
  hiberna/fecha (dívida segue no C6); gate de insumo local/importável/
  downstream; **flag mestra `investment_endogenous` + sub-chave `industry`**
  (placeholder já existe: `world_state.h:1677`, `definitions_loader.cpp:1229`);
  save aditivo por prédio (versão 46, ~0,5–1 MB).
- **Projeção honesta:** o canal adiciona ordem de 8–40 mil vagas numa rampa de
  10× (4 M XGS/90 d), +1–5% da base formal de serviço (769 mil) e um
  arredondamento diante do gap de 59–73×. A indústria real é 19–27% do emprego
  (ILOSTAT), mas o nível é **demanda**, não capex; b2 é transmissão/reparo.
- **Decisões pendentes:** D-FB2-01..15 (escopo, janela, gatilho, tamanho,
  funding, depreciação, saída, D-083, flag, save, insumo, projeção, estratégica,
  t16). Recomendações no `FB2_desenho.md` §2(m).

## Ordem e gates

a→b→c→d; cada sub-fase só flipa default após QA. Pendências herdadas do R5g que
este plano cobre: SGP/educação (R6a), comida ~111 (R6a), LIC estrutural (R6b dá
o canal de vagas).

Para cada sub-fase:

1. Flag em `data/definitions/economy/rework.json` (grupo novo `rework`, default
   compilado false) lida em `definitions_loader.cpp` e publicada em
   `get_rework_params`; harness com `--rework-*=0/1`.
2. OFF byte-idêntico: save, status e `trajectory_sha256` iguais ao pin anterior.
3. ON: gates 10/90 d (e 365 d quando o efeito for de longo prazo), com
   caracterização do novo baseline.
4. Round-trip `N = K + (N−K)` bit-exato com ON; OFF igual ao anterior.
5. Suíte C++ completa (`sim_unit_tests`) + testes headless de economia.
6. QA independente antes do flip de default; nenhum merge sem aceite do dono.

## Arquivos e contratos afetados

- C++ núcleo: `consumption.cpp`, `sim_core.cpp`, `informality.cpp`, `labor.cpp`,
  `sim_core.h`, `sim_types.h`, `world_state.h`, `sim_constants.h`,
  `edge/definitions_loader.cpp`, `sim/save_state.cpp` e `sim/save/*`,
  `edge/status_city.cpp`, `economy_sim.cpp` (binds).
- Dados: `data/definitions/economy/rework.json` (grupo `rework`).
- Ferramentas: `tools/c1_world_ai_365.gd` (flags A/B), testes R6 novos em
  `tools/economy_*` e `tools/r6_*`.
- GDScript de economia: `core/economy/economy.gd` já repassa o dicionário do
  `rework.json`; só muda se o contrato de status exigir.
- Save: versão 46 mantida; blocos novos só existem com a flag e são lidos por
  presença (mesmo padrão do R5a/R5g), sem reprojeção no load.

## Dieta de memória M2 (D-MEM, 05/12/2026)

**Objetivo:** cortar a cauda de serviços (2,72 M firmas no seed dia-0) para um
agregado cidade×setor sem mudar o resultado econômico; save v47 e RT em dois
processos. Detalhe em `ESCALA_desenho.md` §12.11. **Flip proibido.**

### Passos e commits

| Passo | Commit | Conteúdo |
|---|---|---|
| 1 | `dcd01cd1` | `ServiceAggregate` cidade×setor + equivalência de somas |
| 2 | `802a35e2` | caminho ON usa os agregados nas equações |
| 3 | `e533d60a` | save v47 (`service_aggregates`/`service_aggregate_layout`, individuais com `owner_kind`/`group_id`, compactação one-time e contagem publicada) |
| 4 | `5c7d70f6` | harness RT em dois processos (`--phase=straight/split/both`, digest SHA-256 do arquivo, transporte binário) |

O fix de build do passo 3 foi o helper `field(value, key)` em
`tests/test_service_aggregate_save.cpp` (`Value::get` exige fallback) e os
pins de versão 46 → 47. `sim_unit_tests` **388/388 (14.069 asserções)**.

### Equivalência OFF (31 = 30+1)

- RT OFF no HEAD: `save=7f53cd2e…`, `status=634fabfe…`, `load diff: nenhum`,
  0 diffs, 41,63 MB.
- O status é o pin `634fabfe…`; o save re-baselinou de `21574544…` (schema
  v46) para `7f53cd2e…` por causa do `"version": 47` — o único campo que muda
  no caminho OFF, como o desenho previu.

### Validação final (passo 5, desanexada)

Driver `G:/opengs_tmp/r6/escala_diet_val.ps1` (run_locked + guarda de 6 GB):
probe de memória por fase, dia 0 × tabela §11.2 e RT ON
(`day0_realistic + b+c+d + invest + industry + service_tail_aggregate`).
Saída: `G:/opengs_tmp/r6/escala_diet_val.json`; status em
`escala_diet_val_status.txt`. Disparado em 05/12/2026 ~11:40 BRT, sem espera.

**Resultado: PASS (pós-fix do harness).** As três fases saíram com `exit=0`;
o FAIL inicial era bug do driver (`String(...)` nas linhas 104–106 e exit
code contaminado pelo output do `run_locked`). O harness corrigido foi
versionado em `tools/escala_diet_val.ps1` (com `-NoRun`) e o veredito foi
regenerado só dos artefatos: `rt_ok=true`, save `5a96f6b5…`/status
`2f49d16b…` idênticos, `load_diff` vazio; picos 0,69/0,66/1,44 GB. Dia 0
USA/NGA ≤0,023% do §11.2 nos campos comparáveis. Achado NGA:
`employed`/`unemployment_rate` são o contador **formal**
(`u_ILO = u_formal×(1−informal)`); semântica, não bug do seed — detalhe em
`ESCALA_desenho.md` §11.8.1.

### Fix pós-QA (05/12/2026)

O QA reprovou o caminho ON em dois pontos; ambos corrigidos com teste próprio,
sem flip e sem merge:

| Fix | Commit | Causa | Correção e prova |
|---|---|---|---|
| 1 (bloqueador) | `af7cebbb` | `labor.cpp` e `seed_services_demand` somavam formal só de `service_businesses`; no dia 1 o formal zerava (ILO ~20%) | `SimCore::service_formal_jobs` soma businesses + aggregates; `test_service_formal_aggregate` prova 80 = 80 em ≤1e-9 no seed e no dia 1 |
| 2 (zona) | `17cacb51` | `zone_usage(ZONE_COM)` ignorava o agregado; o seed e o crescimento não enxergavam a COM ocupada | uso soma agregados; seed limita o formal à capacidade COM e declara o excedente no split informal + `day0_config_note`; `service_open`/`funded` barram com a zona cheia; testes em `test_service_aggregate_zone` e `test_day0_realistic` |

`sim_unit_tests` **393/393 (14.112 asserções)**, exit 0. A DLL Debug foi
refeita (14:08 BRT) e os gates pós-fix rodam desanexados com guarda de 6 GB:
`G:/opengs_tmp/r6/escala_fix_on10.json` / `escala_fix_on90.json`
(status `gates_fix_r6_status.txt`). O 10 d fechou com trajectory `604febe0…`,
drift −0,003497, comida v2 0/179 e 0 violações; o ILO global ficou em
20,9098% — **não caiu** vs o pré-fix (20,9105% no dia 10), porque o formal
publicado não é o total que alimenta o matching (`service_jobs = formal +
legado`); o bloqueador era de publicação, não do emprego total. O 90 d segue
em execução. Detalhe e hipótese em `ESCALA_desenho.md` §12.13.

### Pendências

- Gates 10 d / 90 d do mundo novo pós-dieta (`escala_diet_on10.json` /
  `escala_diet_on90.json`) em disparo desanexado; fecham a caracterização da
  leva 4 para o QA. Os gates **pós-fix** são `escala_fix_on10.json` /
  `escala_fix_on90.json` (§12.13) e substituem a leitura daqueles.
- UI da cauda (D-MEM-05) e flip (só com a validação final + aceite do dono).
- `from_snapshot_file` não restaura `nation_labor`/nomes de banco no v47; o RT
  contorna com `var_to_bytes` e o conserto fica para uma leva própria.
- Dieta do bloco `cities` (segunda ordem).

## Riscos

- Re-baseline do mundo inteiro no R6a (todos os pins OFF/ON anteriores deixam de
  valer como referência de mecânica, não de dado).
- Artefato de janela no dia 1 (0,9) confundido com deficit de consumo.
- Calibrar constante contra o portão em vez da causa medida.
- Estado novo sem round-trip bit-exato (subemprego/informalidade).
- Performance do 365 d (~680 s no R5g) piorar com a publicação nova.
- Migração de save v45/v46 com blocos antigos e flags novas.

## Critério de aceite

Por sub-fase: flag OFF byte-idêntica; ON medida e documentada; round-trip
bit-exato; suíte C++ e headless verdes; QA independente aprovado; `R6.md`,
`GAME_STATE.md` e o QA atualizados antes do flip.

## Conexões futuras registradas

**Informalidade ↔ base fiscal ↔ previdência:** quando o fiscal nacional existir
(R8 ou fase fiscal própria), imposto de renda/folha incide SÓ sobre emprego
formal (alta informalidade = base estreita), alíquota de folha entra no custo de
formalização do R6c (loop de política emergente), e previdência = transferência
aos 65+ das coortes do R5c financiada pela folha formal. Nada hardcoded;
registrado em 03/12/2026 a pedido do dono.

## Sustentação leva A — contrato do seed (05/12/2026)

Diagnóstico em `ESCALA_desenho.md` §14; implementação e série antes/depois em
§14.8. Base `280bca19`; commits `13c4f8cd` (C-EMP-SEED), `d978e987`
(C-WAGE-SEED), `c361da91` (C-H4-DENOM) e `ebeefca9` (C-MATCH). Quatro fixes
de **contrato**; nenhuma constante de comportamento calibrada; o caminho OFF
continua byte-igual.

| contrato | arquivo | prova |
|---|---|---|
| C-EMP-SEED | `labor.cpp` | o 1º tick nasce do E0 (`employed_by_level`), não das vagas; dia 1 == E0 (EUA 61,39 M) |
| C-WAGE-SEED | `day0_realistic.cpp` | `Σ(mix × wage_by_level) == w_s`; folha cheia do dia 1 = `S × power × w_s` (EUA 10,29 M) |
| C-H4-DENOM | `day0_realistic.{h,cpp}` | W/R/H4 na base total `S × w_s`; NGA W 0,0484 → 0,706 M |
| C-MATCH | `labor.cpp` | matching recebe posição total (emprego + V_posted); separação reposta com vaga+caixa |

**Medições (desanexadas, guarda de 6 GB).** Sonda `G:/opengs_tmp/r6/sustA_diag11.*`:
EUA ILO 4,28 → 4,28 (dia 1) → 3,69 (dia 10); NGA 11,02 → 11,02 → 10,42;
folha cheia do dia 1 = P (EUA 10,29 M; NGA 0,60 M), sem salto. Gates
`escala_sustA_on10.json` (`trajectory=d3e6a502`, 0 falências, 0 violações,
drift −0,003497, comida 0/179) e `escala_sustA_on90.json`
(`trajectory=27d5d471`, 0 falências, 0 violações, drift −0,002988, comida
23/179). **OFF 10 d `d5365133`** byte-igual ao pin. **RT ON 31 = 30+1**
`save=41e5d53e…`/`status=36c279ce…`, 0 diffs (46,44 MB). `sim_unit_tests`
**396/396 casos, 14.135 asserções**, exit 0.

## Sustentação leva B — demanda de serviço (05/12/2026)

Fecha o **C-HH-H** do §14.6/`ESCALA_desenho.md` §14.9. Base `5c279422`;
commits `97b57a51` (serviço aditivo como fatia do consumo total),
`e30f56b0` (OFF bit a bit) e `4126e73d` (σ do agregado + water-filling).
Nenhuma constante de comportamento calibrada.

**Causa.** O envelope D1 era aplicado só ao orçamento discricionário dos
degraus Maslow 2..4 (`target` sem comida/aluguel), e o serviço era carvado
de dentro da cesta de bens. O agregado batia `σ` do orçamento, não do
consumo: EUA dia 10, 0,618 M sobre 3,683 M = **16,8%** contra `σ=60,6%`.
Além disso, `S/(S+N)=σ` é da **cidade**, não de cada quintil; por quintil,
o pobre batia no teto e o rico (N pequeno) não puxava o total (53,2%).

**Contrato.** `S = σ/(1−σ)·N`, com `N` = comida + aluguel + bens realizados;
serviço **aditivo** à cesta, pago depois dos bens, capado pelo orçamento do
dia (`needs_budget − bens`). O total é único por cidade e o water-filling
distribui por `N_s`, capando cada quintil e redistribuindo a sobra. Comida,
aluguel e poupança-alvo continuam na frente; sem renda, `S` fica abaixo de
`σ·C`. OFF 10 d `d5365133` byte-igual.

**Resultado (EUA, sonda `sustB_diag11_final.json`).** Gasto de serviço
0,618 M → **4,844 M** no dia 10 (×7,8); `serv/C` 16,8% → **60,6%**;
receita de serviço 7,73 M → 11,96 M; famílias 0,62 M → 4,84 M; B2B+governo
~6,66 M (o circuito deixa de ser sustentado só pelo H4). NGA 0,068 →
0,729 M (×10,7), `serv/C` 52,97% com `σ=53,40%`. ILO EUA 3,69% e NGA
10,33% no dia 10 (mesma trajetória da leva A).

**Resíduo (desenho, não calibrado).** H alvo 8,55 M vs 4,84 M porque
`C` realizado = 7,99 M (não os 11,07 M do ponto fixo): `N` = 3,15 M contra
4,36 M. O envelope entrega `σ×C`; falta tamanho da cesta não-serviço/
piso de poupança — re-âncora com dado é decisão do dono.

**Provas.** `sim_unit_tests` **399/399** (14.152 asserções); OFF 10 d
`d5365133`; RT ON 31 `dbd383d6…`/`5749ee9b…` 0 diffs (46,59 MB); gates
ON `escala_sustB_on10.json` (`c45c74ec`, comida `0/179`, drift
`−0,0034969`) e `escala_sustB_on90.json` (`96c44cd1`, comida `23/179`,
drift `−0,003151`), 0 falências/0 violações. No 90 d o R5.0 global cai de
0,122015 (leva A) para **0,106011** (mais demanda de serviço → mais
emprego), sem falência/violação; comida v2 23/179, igual à leva A.

## H5 — re-âncora da comida (leva H5, 05/12/2026)

Implementa o desenho do `ESCALA_desenho.md` §13 atrás de
`rework.food_price_anchor` (default `false`; só vale com `day0_realistic` ON).
`k_min` fica **0,5**. O dado é o `food_consumption_shares.json` (ICP 2021,
`share_food_hfce` por nação + mediana do grupo); o loader tem guarda
anti-silêncio. No `initialize_world`, `apply_food_price_anchor` roda antes do
seed, mede a solvência das fazendas primárias, resolve
`k = clamp(max(factor, solvency), k_min, 1,0)`, multiplica os preços-base dos 5
primários + cadeia pelo mesmo `k` (preços relativos preservados), re-baseia o
IPC e escala `kExternalIncomePerCapita` por `k`; `kNeedPerCapita` fica
intocado. O load não re-ancora (os preços viajam no save).

**Sonda 10 d (`G:/opengs_tmp/r6/h5_sonda.json`, 179 nações, OFF→ON).** Anchor
efetivo `applied=0,69`, `solvency=0,50` (CHN, não binding), `k_min=0,5`.
USA: comida/C 20,45%→17,27%, +serviço 12,74%→10,76%, `k_n` base
0,2822→0,3475, ILO 3,6947%→3,6947%. NGA: comida/C 43,64%→42,44%, +serviço
28,53%→27,67%, `k_n` base 0,3250→0,3414, ILO 10,3299%→10,3420%. Alvos ICP
6,77%/20,11%: o anchor reduz mas **não fecha** o alvo em 10 d. `k_n` mediano
por grupo (OFF): LIC 0,0926/0,1616, LMC 0,2635/0,4903, UMC 0,2819/0,5276,
HIC 0,3886/0,7066 (base/+serv). Banda com `k=0,5`: 157/179 abaixo do piso, gap
mediano 9,58 p.p. (OFF) → 146/179, 8,73 p.p. (ON).

**Gates 10/90 (desanexados, guarda 6 GB).** ON 10 d `62706222`: food v2 0/179,
mean 0,999833, drift −0,003692, ILO 0,209394, 0 falências/0 violações (OFF
`c45c74ec`: 0/179, 0,999958, −0,003497, 0,208859). ON 90 d `9a9280a9`: food v2
27/179 (OFF `96c44cd1` 23/179), mean 0,942078 (0,949186), drift −0,002872
(−0,003151), ILO 0,106112 (0,106011), 0/0.

**RT 31 = 30+1.** OFF reproduz o pin `dbd383d6…`/`5749ee9b…` (0 diffs). ON
**bit-exato** (`fea2d68d…`/`911b22fc…`, 0 diffs; status igual ao do direto):
a causa era o `base_prices` não gravado — o anchor o multiplica por k no boot
e o load refazia o catálogo sem o k. Fix: bloco aditivo `food_price_anchor`
(só com a flag ON) com `applied` + `base_prices` efetivos, restaurado no load.

**Pergunta aberta (orquestrador).** Baixar `k_min`? `k_n` por nação (já
rejeitado no §13 por arbitragem/PLI)? Denominador/cesta (HFCE×AIC, com/sem
serviço)? A leva mede e declara; não escolhe o alvo.

## Flip do núcleo da ESCALA (06/12/2026)

O dono autorizou o flip do núcleo (QA `qa/qa_escala.md` §36–§42). O JSON do
jogo liga nove flags — `services_demand`, `day0_realistic`,
`informality_endogenous`, `underemployment`, `investment_endogenous`,
`investment_endogenous_industry` (chave de topo do loader; CLI
`--investment-industry`), `service_tail_aggregate`, `basket_reanchor` e
`food_price_anchor.enabled` — e mantém `day0_goods=false`. O detalhe dos pins
(default 10 d `b0d2a9c5`; RT default 2 d `6dc63cd8`/`44722916`; RT default 31
`2a94a28b`/`3a0dc9b4`; legado 10 d `d5365133`; legado RT 31
`7f53cd2e`/`634fabfe`) está no `ESCALA_desenho.md` §18.10.

**Resíduo declarado:** o v0 é **declarativo** — não muda o posting e o 365 d
segue bit-idêntico ao pré-v0 (`a78439e3`). O ILO continua **170→167/172** no
ano (viés LIC +0,442→+1,081 p.p.) e a comida fecha **52/179** (34/52 com
`final30<0,7`; 19 com `gate_day≤90`, 33 >90). Nenhuma melhoria de ILO pode ser
atribuída ao v0; o resíduo fica declarado para o gate de 2 anos.
