# QA independente — R6a (repartição da cesta)

- **Worktree:** `G:/projetos/opengs-wt-r6`
- **Branch:** `rework/r6-trabalho` (HEAD `6f7a7ec0`, base `e330521a`)
- **Data:** 03/12/2026
- **Auditor:** qa-docs — **não** implementou a R6a. Este relatório **re-executou de
  verdade** tudo o que é barato; o que é caro (90 d e 365 d) foi conferido campo a
  campo nos JSONs da Leva 3, sem re-rodar.
- **Nenhum código de jogo, cena, asset ou `project.godot` foi alterado por este QA.**
- Temporários em `G:/opengs_tmp/r6/`; runs Godot sob
  `G:/opengs_tmp/opengs_godot_test.lock` via `run_locked.ps1` (lock liberado ao fim:
  `Test-Path` = `False`).

| Item | Veredito | Resumo |
|------|----------|--------|
| 1. Commits e trailers | **APROVADO** | 8 commits existem; trailers exatos nas 2 últimas linhas; diffs batem com o alegado |
| 2. Implementação vs desenho | **APROVADO** | 4 decisões no código; bordas cobertas; OFF no `else` |
| 3. Conservação / suíte C++ | **APROVADO** | Recompilado e re-rodado: 314/314, 5903 asserções, exit 0 |
| 4. OFF intocado | **APROVADO** | OFF 10 d re-rodado: `b2ffb101`; RT OFF `21574544`/`634fabfe` bit-exato |
| 5. Banda re-derivada (não-circular) | **APROVADO com ressalva** | Diag criado antes do harness e dos runs; limiar 0,975 mantido; OFF segue reprovando (105/179) |
| 6. Gates e artefatos ON | **APROVADO** | 0/27/55, mediana 1,0, digests `d5365133`/`f6feb1ef`/`6b0c8db0`; RT ON `d7d78696`/`d1b23430` |
| 7. Falências (ON 13 vs OFF 14) | **APROVADO** | Mesma classe D-083 (minas, 0 trabalhador); alvo 9±2 declarado como pendência com causa |
| 8. Pendências (R6b) | **APROVADO** | 55 reais decompostos (25/9/1/20) e corte de elasticidade → R6b, em docs |
| 9. Veredito geral (flip não feito) | **APROVADO com ressalva** | `rework.json` segue `false`; GAME_STATE não alega flip; pronta para o dono decidir |

## Método e evidência

| tipo | comando | resultado / artefato |
| --- | --- | --- |
| histórico | `git log -1 --format=...` dos 8 commits | trailers exatos nas 2 últimas linhas |
| build C++ | `G:/tools/cpp-tools/.../cmake.exe --build G:\opengs_tmp\r6\build-unit-tests` | `exit=0` (`qa_r6a_build.log`) |
| suíte C++ | `G:\opengs_tmp\r6\build-unit-tests\sim_unit_tests.exe` | **314/314, 5903 asserções, `exit=0`** (`qa_r6a_unit_tests.log`) |
| casos R6a | `sim_unit_tests.exe --test-case="R6a basket_split*"` | **12/12, 112 asserções, `exit=0`** (`qa_r6a_basket_cases.log`) |
| OFF 10 d | `c1_world_ai_365.gd -- --days=10 --r5-diag ...` (pessoas OFF) | `exit=0`, `trajectory=b2ffb101`, v2 **105/179**, legado 113/179 (`qa_r6a_off10_v2.log/.json`) |
| ON 10 d | `c1_world_ai_365.gd -- --days=10 --r5-diag --r3-diag --basket-split=1` | `exit=0`, `trajectory=d5365133`, v2 **0/179**, legado 13/179 (`qa_r6a_on10_v2.log/.json`) |
| RT OFF 31 | `economy_save_load_roundtrip_test.gd -- --days=31 --save-at=30` (OFF) | `exit=0`, save `21574544…`, status `634fabfe…`, 0 diffs (`qa_r6a_rt_off31_v2.log`) |
| RT ON 31 | idem com pessoas ON + `--basket-split=1` | `exit=0`, save `d7d78696…`, status `d1b23430…`, 0 diffs (`qa_r6a_rt_on31_v2.log`) |
| 90/365 d | **não re-executados** (custo); JSONs da Leva 3 lidos | `r6a_on90_v2.json`, `r6a_on365_cal.json` |

## 1. Commits e trailers — APROVADO

Os 8 commits existem, na ordem esperada, e o corpo termina com as duas linhas
exatas exigidas (checado nas 2 últimas linhas **não vazias**):

| commit | assunto | arquivos | veredito |
| --- | --- | --- | --- |
| `25eb0fc7` | R6: plano da fase Trabalho real (a-d) e R6a atrás de flag | `R6_plano.md` (+235) | OK |
| `6c2d21c5` | R6a: diagnóstico da repartição (leva 1, sem código) | `R6a_desenho.md` (+258) | OK |
| `8370d9bb` | flag `rework.basket_split` + repartição corrigida | `rework.json` (+2), `definitions_loader.cpp` (+7), `consumption.cpp` (+247), `prices_cost.cpp` (+6), `sim_core.h` (+13), `world_state.h` (+5) | OK |
| `f81a6d8d` | teste C++ da repartição e harness A/B | `CMakeLists.txt` (+1), `test_basket_split.cpp` (+398), `c1_world_ai_365.gd` (+21), `economy_save_load_roundtrip_test.gd` (+20/−1) | OK |
| `93c4c261` | documenta implementação, baseline ON e conexões | `R6_plano.md` (+10), `R6a_desenho.md` (+77) | OK |
| `e8fd332f` | fecha o baseline ON de 365 dias | `R6a_desenho.md` (+10/−3) | OK |
| `5764033a` | banda do portão re-derivada (dias 2..N; legado atrás de flag) | `c1_world_ai_365.gd` (+53/−5) | OK |
| `6f7a7ec0` | calibração e gate re-derivado documentados | `R6a_desenho.md` (+147) | OK |

Trailers (2 últimas linhas) em todos:

```text
Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_015K1t1hkbGLS1SJrL54f2Jm
```

Os tamanhos de diff batem com o alegado (leva 1 = só doc; leva 2 = flag+impl+teste+docs;
leva 3 = só harness e docs, **sem constante de simulação**).

## 2. Implementação vs desenho — APROVADO

`consume_food_basket_split` (`consumption.cpp:63-290`) foi lido contra
`R6a_desenho.md` §7 e as 4 decisões do orquestrador:

| decisão | no código | veredito |
| --- | --- | --- |
| 1. Water-filling completo com cap e redistribuição | passadas com `R` do início (nunca decrementado dentro do laço), `take=min(share,capacity)`, capacidade subtraída e sobra redistribuída (`consumption.cpp:150-190`) | OK |
| 2. Orçamento por custo/caloria crescente, desempate por slot | `stable_sort` por `price/factor` com desempate `slot` (`:209-224`) | OK |
| 3. `market.effective`=financiado; `desired`/`latent`=físico | `effective += quantity`; `desired += desire_ge/factor`; `latent += max(0, desire−quantity)` (`:242-249`) | OK |
| 4. Elasticidade por produto | `price_demand_scale(price, base_price, kPriceElasticityBasic)` por linha (`:196-199`) | OK |
| limitação declarada (corte de elasticidade não redistribuído) | §7.4 do `R6a_desenho.md` e comentário no teste (`test_basket_split.cpp:395`) | OK |

Bordas conferidas (com teste verde): `A=0`, produto único, orçamento zero, `N=0`,
preço/fator inválido, estoque zero e **duplicado = conjunto** (`seen[product]`, primeiro
slot vence). O caminho OFF continua **dentro do `if (!ws_.basket_split)`** e o ON no
`else` (`consumption.cpp:635-700`); o laço antigo não foi reescrito (só envolto).

**Observação (não bloqueante):** como a capacidade de cada produto é `A_i = S_i·f_i`,
a fase de "saturação parcial + redistribuição" é matematicamente inalcançável: se
`N ≤ A` nenhum produto satura (`x_i = N·A_i/A ≤ A_i`) e se `N > A` todos saturam.
O resultado pretendido `Σx = min(N, A)` vale e é o que o teste "cap de estoque"
verifica; a redistribuição é correta, apenas redundante nesse formato de capacidade.
Não é defeito.

## 3. Conservação / suíte C++ — APROVADO (recompilado e re-rodado)

`test_basket_split.cpp` cobre: proporcional soma `N`, cap de estoque (`Σx=min(N,A)`),
ordem de orçamento por custo/caloria, desempate por slot, conservação de massa e
dinheiro (`estoque_antes−depois=Σq`, `gasto=Σq_i·p_i ≤ B`), `A=0`, produto único,
orçamento zero, `N=0`, preço inválido, duplicado e a limitação da elasticidade.

Recompilação incremental (cmake aponta para este worktree) + execução:

```text
[doctest] test cases:  314 |  314 passed | 0 failed | 0 skipped
[doctest] assertions: 5903 | 5903 passed | 0 failed |
[doctest] Status: SUCCESS!          exit=0
```

Filtro só da R6a: **12 casos, 112 asserções, exit 0**. O QA R5g registrava
**302 casos / 5791 asserções**; o delta (12/112) fecha exatamente com os casos novos.

## 4. OFF intocado — APROVADO (re-executado)

- OFF 10 d re-rodado sob o lock: `trajectory=b2ffb101…665bdc` (pin do R5g),
  `drift=-0,003771`, banda nova **105/179**, legado **113/179**, `exit=0`.
- Round-trip OFF 31 = 30+1 re-rodado: save
  `215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911`, status
  `634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c`, **0 diffs**,
  `exit=0`.
- A flag é configuração (não serializada): `world_state.h` default `false`,
  `definitions_loader.cpp` `values.get("basket_split", false)`, `rework.json` `false`.

## 5. Banda re-derivada (não-circular) — APROVADO com ressalva

- **Ordenação temporal:** `r6a_gate_diag.md` com **CreationTime 13:03:49**, antes do
  commit do harness `5764033a` (**13:05:53**) e dos runs ON/OFF (JSONs criados
  **13:07–13:27**). O documento separa §3 "Números esperados (a confirmar pelos runs)"
  de §4 "Confirmação pós-run" — a banda foi definida antes de medir.
- **Ressalva:** o `LastWriteTime` do diag é **13:30:32** (seção 4 anexada depois) e o
  arquivo vive em `G:/opengs_tmp` (fora do git), então não há hash pré-run no repo;
  a prova é a criação + a ordem dos commits + a estrutura "a confirmar → confirmação".
- **Limiar inalterado:** `const GATE := 0.975` continua igual; só a janela mudou
  (`GATE_V2_MIN_DAY := 2`, `gate_history`). Nenhuma constante de mundo/preço/custo mudou.
- **Banda velha preservada:** `--food-gate=v2|legacy` (default v2); o JSON publica
  **os dois** blocos (`food_gate` legado e `food_gate_v2`) e `_control_below` escolhe a
  banda do modo.
- **Semântica falhas × aprovações:** §8.1 documenta explicitamente que `N/179` é
  **contagem de falhas** (`below_gate`), aprovação = `179−N`.
- **Não afrouxada:** o mundo OFF quebrado continua reprovando na banda nova —
  **105/179 falhas** no OFF 10 d re-rodado (74 aprovações), coerente com o diag.

## 6. Gates e artefatos ON — APROVADO

JSONs da Leva 3 (lidos campo a campo; ON 10 d também re-rodado):

| run | `trajectory_sha256` | banda v2 (falhas) | legado | mediana | drift | origem |
| --- | --- | --- | --- | --- | --- | --- |
| ON 10 d | `d5365133…41abe2` | **0/179** | 13/179 | 1,0000 | −0,003502 | re-rodado + JSON |
| ON 90 d | `f6feb1ef…394c31` | **27/179** | 27/179 | 1,0000 | +0,000793 | JSON |
| ON 365 d | `6b0c8db0…28df7` | **55/179** | 55/179 | 1,0000 | +0,000383 | JSON |

- ON 10 d: média v2 `0,999958`, `food_chain` vazio; o legado dá 13 (12 em ~0,900 +
  ATG) e o dia 1 tem 14 nações em 0 (inclui LCA) — bate com §8.2(a).
- ON 365 d: `bankruptcies=13`, `crisis.auctions_unsold=13`, `food_chain` com 55 linhas.
- Round-trip ON 31 **re-rodado**: save `d7d78696…`, status `d1b23430…`, direto e
  split iguais, **0 diffs**, `exit=0`.
- OFF 10 d: pin `b2ffb101…` (ver item 4).

## 7. Falências (ON 13 vs OFF 14) — APROVADO

| braço | total | classe | trabalhadores | lojas |
| --- | --- | --- | --- | --- |
| ON 365 (`r6a_on365_cal`) | **13** | 7 ferro, 4 bauxita, 2 cobre (AUS/GIN/BRA/COD) | `workers=0`, `utilization=0`, `market_sold=0` em todas | dias 111–346 |
| OFF 365 (`r5g_fixqa_off365`) | **14** | 9 ferro, 3 bauxita, 2 cobre | `workers=0` em todas | idem |

Mesma classe D-083 (mina sem trabalhador conta como operante, paga opex, hiberna e
vai a leilão sem comprador). **Zero calibração:** os commits da Leva 3 só tocam
`tools/` e `docs/`; nenhuma constante de custo/liquidez mudou. O alvo **9±2 não
fechado por 2 unidades** está **declarado com causa e classe** (§8.5) e remetido ao R6b.

## 8. Pendências (R6b) — APROVADO

- **55 casos reais** decompostos em `R6a_desenho.md` §8.2(b): **infra 25, renda 9,
  preço 1, importação/distribuição 20** (soma 55), todos importando comida no fecho;
  "nada é calibrado agora; a lista fica declarada para o R6b".
- **Corte por elasticidade não redistribuído** → R6b (§7.4).
- O `r6a_gate_diag.md` traz a visão multi-rótulo dos sinais (energia 24, isoladas 15,
  pobreza 23, preço 2), que não é partição; a partição oficial é a de §8.2(b). Sem
  contradição: são recortes diferentes.

## 9. Veredito geral (flip não feito) — APROVADO com ressalva

- `data/definitions/economy/rework.json` segue **`"basket_split": false`**.
- `world_state.h` default compilado `false`; loader default `false`.
- `GAME_STATE.md` **não menciona** `basket_split`/`R6a` e **não alega flip**.
- **R6a está pronta para o dono decidir** o flip do default e/ou o merge: implementação
  aderente, OFF byte-idêntico, ON estável nos 3 horizontes, suíte verde, banda
  não-circular e pendências declaradas.
- **Ressalvas não bloqueantes:** (a) alvo de falências 9±2 não atingido (13, causa
  D-083); (b) 55 falhas reais de comida ficam para o R6b; (c) corte de elasticidade
  não redistribuído (R6b); (d) `GAME_STATE.md` ainda não registra a fase R6a
  (coerente com não-flip, mas é lacuna documental menor a fechar no flip).
