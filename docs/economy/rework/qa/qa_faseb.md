# QA Independente — Fase B (b1 + calibração + ICP + b2)

- Worktree: `G:/projetos/opengs-wt-r6`
- Branch: `rework/r6-trabalho`
- **HEAD auditado: `cd90a06a`** (escopo da tarefa)
- Auditor: qa-docs (DeepSeek Flash), independente
- Data da auditoria: 2026-12-04

> **Aviso de ambiente (importante).** Durante a auditoria o worktree foi
> avançado por **outra sessão ativa** de `cd90a06a` para `0eef946d`
> (`R6b ICP: nota no §8.2…`, 08/12 20:26), somando **166 commits** e ~180 mil
> linhas de dados novos (energia/B2B/frete) por cima da fase b. O worktree
> também passou a ter 2 arquivos sujos (`data/definitions/i18n/i18n.csv`,
> `docs/economy_ai/decisions.json`). Por regra da tarefa **não** rodei
> `reset`/`clean`/`checkout --`/`stash`. Consequências:
>
> - A auditoria de **código, commits, diffs, docs e trailers** foi feita sobre
>   os objetos imutáveis de `cd90a06a` (`git show cd90a06a:...`).
> - Os gates que dependem do **mundo** foram verificados nos artefatos
>   gravados em 03–04/12 (produzidos no próprio `cd90a06a`).
> - O único **re-run** feito (OFF 10 d) executou no HEAD avançado e por isso
>   **não** reproduz o pin; a divergência é do mundo novo, não da fase b
>   (detalhe no item 3).

## Ferramentas e comandos

- Godot: `C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe` (4.7.2.stable)
- CMake: `G:/tools/cpp-tools/Lib/site-packages/cmake/data/bin/cmake.exe`
- Lock: `G:\opengs_tmp\opengs_godot_test.lock` (helper `G:\opengs_tmp\r6\run_locked.ps1`)
- Temporários: `G:\opengs_tmp\r6\`

| passo | comando exato | saída / código |
|---|---|---|
| build unit | `cmake --build gdextension/build-unit-tests` | relink só do `opengs_sim_cli`; `EXIT=0`; `qa_faseb_build_unit.log` |
| build debug (DLL) | `cmake --build gdextension/build-debug` | `ninja: no work to do.`; `EXIT=0`; `qa_faseb_build_debug.log` |
| suíte unitária | `& gdextension/build-unit-tests/sim_unit_tests.exe` | **375/375, 13.890 asserções, 0 falhas**; `EXIT=0`; `qa_faseb_unit_tests.log` |
| OFF 10 d (re-run) | `run_locked.ps1 -Script res://tools/c1_world_ai_365.gd … --days=10 --r5-diag` | `[c1] OK: 10 d medidos`; digest **626b1331** (≠ pin, ver ambiente); `qa_off10.out/.json` |

## Vereditos por item

| # | item | veredito |
|---|---|---|
| 1 | commits da fase b (trailers, diffs) | **APROVADO com RESSALVA** (1 trailer com typo) |
| 2 | flags (nenhum flip) | **APROVADO** |
| 3 | OFF intocado (OFF 10 d + RT OFF) | **APROVADO com RESSALVA** (re-run inviável; artefatos confirmam) |
| 4 | implementações × desenhos (D-FB/D-FB2) | **APROVADO com RESSALVA** (notas/comentário desatualizados) |
| 5 | conservação (2 fixes, suíte, t16) | **APROVADO** |
| 6 | round-trips (RT ON 31; bloco por prédio) | **APROVADO com RESSALVA** (não re-rodado; artefato ok) |
| 7 | caracterizações × artefatos / drift | **APROVADO com RESSALVA** (drift oscilante, viés positivo) |
| 8 | D-083 (hibernação de minas) | **RESSALVA** (atribuição a b2 não publicada) |
| 9 | achados declarados nos docs | **APROVADO** |
| 10 | veredito geral | **RESSALVA — pronta para a síntese do flip, com pendências** |

---

## Item 1 — Commits da fase b (trailers, diffs coerentes)

**APROVADO com RESSALVA.**

Os **26 commits** existem, são ancestrais de `cd90a06a` e têm os dois trailers
exigidos como últimas linhas. **Uma exceção:** `4d96c411` gravou
`Claude-Session: https://claude.ai/code/session/015K1…` (**barra** em vez de
**underscore**) — typo de trailer, sem efeito no código. Todos os demais
(25/26) estão exatos.

| grupo | commits | escopo dos diffs (coerente com o título) |
|---|---|---|
| desenho | `47d616ef` | só docs (`FB_desenho.md`, `R6_plano.md`), 681+ |
| b1 | `9d110ea2`, `24f24b6b`, `b4864913`, `0bbbb2c3`, `99273055`, `23b5e6ef`, `c15612e7` | núcleo (9 arquivos), t16/funding, save v46, testes/harness, docs |
| calibração | `ca8b577a`, `23578fdd`, `dfa8d4fa` | constantes C + serviços + testes; docs |
| ICP | `4d96c411`, `a210cb80`, `543b7fbc`, `94fef1b4`, `a55e199b` | dado+pipeline (6.976+), loader, envelope, harness, docs |
| b2 | `9bb994f2`, `cbf9a0db`, `0a38c289`, `646fb123`, `9955e7de`, `49bf4690`, `870b5663`, `fc8e3da4`, `9d1c7a13`, `cd90a06a` | desenho; núcleo b2; depreciação/saída/D-083; save; testes; fix do pin OFF; fix do leilão; fix da distribuição; docs |

Verificação do typo (bytes):

```
git cat-file -p 4d96c411 → Claude-Session: https://claude.ai/code/session/015K1…
                                                     ^ 2F (barra), esperado 5F (_)
```

## Item 2 — Flags (nenhum flip)

**APROVADO.** Lido em `git show cd90a06a:data/definitions/economy/rework.json`
e nos defaults compilados:

| flag | valor em `cd90a06a` | esperado |
|---|---|---|
| `basket_split` | `true` | `true` |
| `investment_endogenous` | `false` | `false` |
| `services_demand` | `false` | `false` |
| `informality_endogenous` | `false` | `false` |
| `underemployment` | `false` | `false` |
| sub-chave industrial | `investment_endogenous_industry = false` (default em `world_state.h`; **sem chave no JSON**) | `false` |

Não há flip; a sub-chave industrial só liga por `--investment-industry=1` /
`OGS_C1_INVESTMENT_INDUSTRY=1`.

## Item 3 — OFF intocado (OFF 10 d + RT OFF)

**APROVADO com RESSALVA.**

- **OFF 10 d no HEAD auditado:** o artefato `fb2_off10_final` (04/12 12:37,
  já no HEAD final) registra `trajectory=d5365133`, `drift=-0,003502`,
  `portão=0/179`, 0 falências/violações — **igual ao pin**. O `fb1_cal_off10`
  (03/12 23:38) registra o mesmo.
- **Re-run independente:** executei OFF 10 d, mas o worktree já estava em
  `0eef946d` (166 commits e ~180 mil linhas de dados a mais). Resultado:
  `trajectory=626b1331`, `drift=-0,004241`, 0/179, 0 falências/violações.
  **Não é regressão da fase b**: o mundo de entrada é outro (bootstrap 41.085
  plantas vs 451; armazenagem 821,7 M t vs 548,2 M t). Registrado, não escondido.
- **RT OFF 31:** o pin de **status** é estável (`634fabfe`) em todos os runs.
  O pin de **save** `21574544…` (doc `FB_desenho §8.3`) foi temporariamente
  alterado para `8ea247e2…` pelo commit `646fb123` (chave `industry_expansion`
  gravada incondicionalmente); o commit `49bf4690` tornou a chave condicional
  justamente para restaurar o pin. **Ressalva:** não há artefato de RT OFF
  posterior a `49bf4690`; o último (`fb2_rt_off31.log`, 10:09) é anterior ao
  fix e mostra `8ea247e2`. O desenho do fix está correto, mas a prova do save
  `21574544` no HEAD final não foi re-executada.

## Item 4 — Implementações × desenhos (D-FB-01..16 e D-FB2-01..15)

**APROVADO com RESSALVA.**

Constantes no código (`git show cd90a06a:gdextension/src/sim/sim_constants.h`)
batem com a calibração C e com D-FB2:

| constante | valor | decisão |
|---|---|---|
| `kServiceInvestmentEmaAlpha` | 1/30 | D-FB-01 |
| `kServiceInvestmentMinObs` | **15** | calibração C (warm-up) |
| `kServiceInvestmentEntryMargin` | **0,06** | calibração C, separado do gate legado |
| `kServiceEntryMargin` (OFF) | 0,08 (inalterado) | “limiar ON 6% separado do gate OFF” |
| `kServiceInvestmentRetention` | **0,60** | calibração C |
| `kServiceInvestmentQueueMax` | **16** | calibração C |
| `kServiceInvestmentUnmetShare` | **0,08** | calibração C |
| `kServiceMaxPerSector` | 4 | D-FB-10 |
| `kIndustryInvestmentMinObs` | 30 | D-FB2-02 |
| `kIndustryInvestmentEntryMargin` | 0,06 | D-FB2-04 |
| `kIndustryInvestmentUnmetShare` | 0,08 | D-FB2-04 |
| `kIndustryInvestmentIdleDays` | 30 | D-FB2-09 / D-083 |
| `kSaveVersion` | 46 | D-FB-14 |

- Gate ON (6%) separado do legado OFF (`kServiceEntryMargin` 8%) — confirmado
  em `sim_constants.h` e no comentário da calibração.
- D-FB-12 (legado): o circuito só investe em negócio formal; o legado decai
  pela separação natural (comentários e `seed_services_demand`).
- D-FB-16: contadores `service_diag_*` existem por cidade × setor.
- Gate de insumo b2 (D-FB2-12): `input_ok = local || importable`, downstream
  separado, publica `no_input`/`no_import`/`no_downstream`; D-083
  (`idle_should_hibernate`) e rota de hibernação implementadas.
- t16 invocado **nos dois setores**: `labor.cpp:950-956`
  (`wage_within_revenue_cash`) e `industry_investment.cpp:285-290`
  (`book_within_revenue_cash`).

**Ressalvas de documentação (funcionalmente inertes):**
- `data/definitions/economy/rework.json` → `investment_endogenous_note` ainda
  diz “retenção 50%, K=8, gatilho 8%/10%” (deveria ser 60%, K=16, 6%/8%,
  warm-up 15).
- `sim_core.cpp` (comentário do FB b1) ainda diz “retenção de 50% do lucro”.

## Item 5 — Conservação (os dois fixes com prova negativa; suíte; t16)

**APROVADO.**

**Binário do HEAD.** `sim_unit_tests.exe` e a DLL foram construídos em
04/12 12:31, depois da última alteração de fonte (12:30:44, commit de código
`fc8e3da4`); `HEAD` `cd90a06a` (13:23) só mexe em docs. No momento em que o
worktree ainda estava em `cd90a06a`, `cmake --build build-debug` respondeu
`ninja: no work to do`, provando que o binário correspondia ao fonte auditado.

**Suíte completa:** `375/375`, `13.890` asserções, 0 falhas
(`qa_faseb_unit_tests.log`).

**Prova negativa 1 — leilão (`870b5663`).**
`test_investment_industry.cpp`, caso “fechamento industrial com leilão
conserva dinheiro bancário”: vendedor deve 1.000, banco tem 1.000 de depósito,
comprador paga o leilão. Com o fix, `bank_money_today == -1000` e
`money_after == money_before + bank_money_today`; sem o delta, o invariante do
dia acusa exatamente **1.000** não conservado e o tick é revertido (ON 90 d
parava no dia 90).

**Prova negativa 2 — distribuição (`fc8e3da4`).**
Caso “depreciação industrial não cria dinheiro na distribuição”: lucro privado
1.000, depreciação 500 ⇒ `positive_total = 500` e `private_share = 2,0`. Sem o
`clamp(…, 0, 1)`, `state_distribution = -500`, `government_budget = -500` e
`money_total +500`; com o fix, `government_budget = 0` e `money_total`
conservado. O doc §7.3 registra o caso real (CHN-HAR/CHN-WEI, resíduo
5.053,831216 no dia 90).

**t16:** helper e teste presentes nos dois setores (ver item 4).

## Item 6 — Round-trips

**APROVADO com RESSALVA.**

- **RT ON 31 = 30+1 bit-exato** (`fb2_rt_on31_final.log`, 04/12 12:40):
  `save=05026b40faeb8aa6…` / `status=1a41ebf79276df1b…`, 44,64 MB,
  `load diff: nenhum`, direto == split.
- **Bloco por prédio:** `174.025 bytes / 861 plantas` ≈ **202 B/planta** —
  razoável para os campos (EMA, obs, capital, loss months, shrinking,
  idle_days, hibernated_by_b2 + id), sem dinheiro no bloco.
- **Não re-rodado**: o worktree avançado mede outro mundo; o artefato do
  HEAD auditado é a evidência.
- RT ON da b1 (`fb1_cal_rt_on31.log`): `save=7c0a28a2…` / `status=90f0c11b…`,
  0 diffs (coerente com `FB_desenho §8.6`).

## Item 7 — Caracterizações × artefatos / drift

**APROVADO com RESSALVA.**

Números conferidos nos JSONs/logs do HEAD auditado:

| métrica | 90 d (`fb2_on90_final`) | 365 d (`fb2_on365`) |
|---|---|---|
| `trajectory` | `c2097284` | `84bd0f8c` |
| ILO | **18,885%** (`unemployment_ilo`) | **5,463%** |
| `unemployment_rate` | 46,211% | 55,574% |
| subemprego | 1,912% | 2,284% |
| comida v2 | **26/179** | **53/179** |
| drift | −0,002447 | **+0,006053** (máx. diário +0,006220) |
| hibernações | 34 | 66 |

Emprego industrial ≈242,5 mil (90 d) e 96 nascimentos (365 d) vêm do **probe**
(`fb2_diag_run.gd`), não do JSON do `c1`; não foram re-verificados por falta do
artefato do probe no HEAD final.

**Série diária do drift (365 d).** O JSON não guarda uma série pronta de
drift, mas guarda `money_total` por dia em `r3_diag`; reconstruí a série com o
`money_start` implícito (`end/(1+drift)`). A reconstrução é validada porque o
valor no dia 90 sai **exatamente −0,002447**, o drift do run de 90 d:

| dia | drift |
|---:|---:|
| 1 | −0,004206 |
| 29 (mín.) | **−0,004655** |
| 60 | −0,000642 |
| 90 | −0,002447 |
| 120 | +0,002594 |
| 180 | +0,003762 |
| 210 | +0,005267 |
| 304 (máx.) | **+0,006220** |
| 360 | +0,004360 |
| 365 | +0,006053 |

- **Não é monotônico:** 182 dias subindo × 182 descendo, **222 mudanças de
  direção**; mínimo em −0,47% (dia 29), máximo em +0,62% (dia 304), final
  +0,61%. O invariante diário fecha (0 violações; `financial_sum ≈ −1e−6`,
  `cash_residual ≈ 1e−5`).
- **Leitura:** é **oscilação/variância** em torno de uma média que fica
  positiva na segunda metade, e não um vazamento de taxa constante do canal
  b2. Ainda assim, o centro da banda na segunda metade é claramente positivo
  (+0,4% a +0,6%); não dá para exonerar 100% um viés residual do canal externo
  R3 sem um A/B de 365 d com b2 OFF. **Veredito:** aceitável como variância,
  **com monitoramento**; não é o padrão “crescente monotônico” que indicaria
  vazamento.

## Item 8 — D-083 (hibernação de minas)

**RESSALVA.**

- Mecanismo implementado: `workers=0`/`utilization=0` por 30 d → `mothball`
  antes do relógio de falência; proteção de planta estratégica/única
  fornecedora; reabertura só com demanda e caixa para o custo do C6.
- Empiricamente: 90 d → **34 hibernações**, 0 liquidações; 365 d →
  **66 hibernações**, 0 liquidações, 0 falências de planta (contra 14–15
  históricas e 10 falências de mina no b1 365 d sem b2). Isso mostra que a
  rota “hibernar em vez de falir” foi exercitada.
- **Por que ressalva:** o contador `industry_diag_idle_hibernate` é incrementado
  mas **não é publicado** no status/save; o save só guarda
  `hibernated_by_b2` por prédio. Logo, os 34/66 são o total do C6 + D-083; a
  **fatia atribuível ao b2 não está isolada** nos artefatos (o próprio
  `FB2_desenho §7.5` admite). Além disso, `reopens=0` em 90 d e 365 d: nenhuma
  mina hibernada voltou — o risco “zumbi eterno” do §7 (l.514) não foi
  descartado no horizonte de 1 ano.

## Item 9 — Achados declarados nos docs

**APROVADO.**

| achado | onde está escrito | coerência |
|---|---|---|
| capex equilibra **1,3–2,5×** o emprego formal (teto 4,5–5×) | `FB_desenho.md` §(e), l.430–431 | ok com o desenho |
| **ICP neutro no longo prazo** | `R6b_desenho.md` §8.8, l.1006–1016 (ILO 5,478→5,490; informalidade 89,961→89,939; custo na margem) | ok |
| **b2 adiciona +1–5%** da base formal de serviço (769 mil) | `FB2_desenho.md` §(l), l.435–440 | ok |
| **gap = escala da massa de demanda** | `FB2_desenho.md` §(l): “o nível é a demanda”; “o canal não fecha o gap”; `FB_desenho.md` §(e): “equilibra em 1,3–2,5×” | ok (a expressão “massa de demanda” não é literal, o conceito está) |

Os números dos três documentos são consistentes entre si (mesmos artefatos
citados) e com os logs desta auditoria.

## Item 10 — Veredito geral

**RESSALVA — a fase b está funcionalmente pronta para a síntese do flip do
dono, com pendências documentais/experimentais a fechar antes do flip.**

O que sustenta “pronta”:
- Flags corretas, nenhum flip.
- OFF preservado no HEAD auditado: `trajectory=d5365133`, `drift=-0,003502`,
  0/179 no OFF 10 d; status de RT OFF `634fabfe` estável.
- Conservação: suíte **375/375**; os dois fixes de dinheiro têm prova negativa
  explícita (leilão 1.000; distribuição `private_share>1`); t16 presente nos
  dois setores.
- RT ON 31 bit-exato; bloco por prédio razoável (~202 B/planta).
- Caracterizações batem com os JSONs (ILO/comida/subemprego/drift).

O que **bloquearia/condiciona** a síntese:
1. **Ambiente:** o worktree mudou para `0eef946d` durante a auditoria; os
   gates de mundo não puderam ser re-rodados no HEAD auditado. Fechar com uma
   rodada limpa em `cd90a06a` (idealmente worktree isolado) é o que falta para
   “re-rodado de verdade”.
2. **RT OFF pós-`49bf4690`:** falta um artefato que prove o save `21574544`
   no HEAD final (o último RT OFF é anterior ao fix).
3. **Notas desatualizadas:** `rework.json` (retenção 50%/K8/8–10%) e o
   comentário de `sim_core.cpp` (retenção 50%).
4. **Trailer `4d96c411`:** typo `session/` → `session_` (cosmético).
5. **D-083:** publicar a fatia `hibernated_by_b2` (ou um probe que a conte) e
   avaliar `reopens=0` em horizonte maior.
6. **Drift 365 d:** oscilante, mas com viés positivo na 2ª metade; incluir no
   plano de monitoramento e, se possível, um A/B 365 d b2 OFF.

## Testes executados

| teste | resultado | artefato |
|---|---|---|
| `sim_unit_tests.exe` (suíte C++ completa) | **375/375**, 13.890 asserções, 0 falhas | `G:/opengs_tmp/r6/qa_faseb_unit_tests.log` |
| `cmake --build build-unit-tests` | ok, `EXIT=0` (só relink do cli) | `qa_faseb_build_unit.log` |
| `cmake --build build-debug` | `ninja: no work to do` (DLL = fonte) | `qa_faseb_build_debug.log` |
| c1 OFF 10 d (re-run no HEAD avançado) | `OK: 10 d`, 0 violações; digest `626b1331` (≠ pin por mudança de árvore) | `qa_off10.out/.json` |
| c1 OFF 10 d (artefato do HEAD auditado) | `trajectory=d5365133` (pin) | `fb2_off10_final.log` |
| RT ON 31 (artefato do HEAD auditado) | bit-exato `05026b40`/`1a41ebf7` | `fb2_rt_on31_final.log` |
| RT OFF 31 (artefato pré-fix) | status `634fabfe`, save `8ea247e2` | `fb2_rt_off31.log` |
