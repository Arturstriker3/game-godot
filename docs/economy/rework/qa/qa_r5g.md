# QA R5g — default de informalidade por grupo de renda (relatório final)

- **Worktree:** `G:/projetos/opengs-wt-r5`
- **Branch:** `rework/r5-pessoas` (HEAD `43282e78`)
- **Data:** 03/12/2026
- **Escopo:** consolidação do QA do R5g (levas 1–3 + correções pós-QA). A verificação
  dos 11 itens foi feita pelo **t66** sob lock do worktree; o **t67** corrigiu as duas
  ressalvas (teto flag-dependente e hash fantasma). Este relatório **não re-executou**
  gates nem suíte: lê `git log/show` e os artefatos em `G:/opengs_tmp/r5/`.
- **Nada foi alterado em código, cenas ou `project.godot` por este QA.**

## 1. Método e evidência

| tipo | comando/registro | resultado |
| --- | --- | --- |
| histórico | `git log/show` dos 11 commits | trailers exatos nas 2 últimas linhas |
| gates | `c1_world_ai_365.gd` (`--r5-diag`) sob `run_locked.ps1` | `exit=0` em todas as janelas |
| round-trip | `economy_save_load_roundtrip_test.gd --days=31 --save-at=30` | `exit=0`, 0 diffs |
| suíte C++ | `build-unit-tests/sim_unit_tests.exe` | 302/302 casos, 5.791 asserções, `exit=0` |
| integração | `tools/economy_integration_test.gd` | `exit=0` |
| migração | `tools/r5g_legacy_save_migration_test.gd` | `exit=0` |

Log de orquestração: `G:/opengs_tmp/r5/r5g_fixqa_gates_run.log` (UTF-16LE): `off10`,
`off90`, `on10`, `on90`, `rt_on31`, `rt_off31` — todos `exit=0`.

## 2. Commits da entrega

| commit | assunto | veredito |
| --- | --- | --- |
| `fefa6ab7` | semente de informalidade por grupo de renda (C++, binds, guarda, harness, teste, CMake) | OK |
| `c76e2f64` | teste do default acerta o limite de saturação do quintil | OK |
| `df7da001` | docs: baseline OFF, semente por grupo e pendência do proxy | OK |
| `b4755be1` | teto de migração 0,005 → 0,0075 | OK |
| `e19b8f59` | docs: causa do SGP, decisão do teto, LIC estrutural | OK |
| `9af0f707` | `GAME_STATE.md`: teto e diagnóstico SGP | OK |
| `e0316302` | flip dos defaults `people.*` (novo jogo nasce ON) | OK |
| `9623b326` | migração de save legado (v45/v46) + fix `region.cpp` (interior) | OK |
| `fec9f302` | docs: flip e migração | OK |
| `02fb54ce` | pós-QA: teto flag-dependente (OFF 0,005 / ON 0,0075) | OK |
| `43282e78` | pós-QA docs: teto flag-dependente e hashes OFF restaurados | OK |

Todos os 11 têm `Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>` e
`Claude-Session: https://claude.ai/code/session_015K1t1hkbGLS1SJrL54f2Jm` como as duas
últimas linhas da mensagem (conferido com `git log -1 --format='%(trailers)'`).
Diffs coerentes com o assunto; sem `-A`, sem merge, sem push.

## 3. Vereditos por item

### 3.1 Semente de informalidade — APROVADO (com ressalvas declaradas)

- `kInformalDefaultHic = 0,13`, `Umc = 0,35`, `Lmc = 0,55`, `Lic = 0,82` em
  `gdextension/src/sim/sim_constants.h`; `nation_informal_base` faz
  **dado ILOSTAT > default do grupo > âncora legada** (`informality.cpp:127-148`),
  com grupo ausente/`INX` caindo na âncora (ausência explícita).
- Só nações **sem** dado recebem o default; nações com dado não mudam de base
  (`test_informality_default.cpp` fixa o dado contra o grupo).
- Teste cobre a **saturação do quintil** (`kInformalQuintileGradient`) e passa a
  declarar o caso em vez de exigir reprodução exata.
- **Ressalvas declaradas:** os quatro valores são proxy ILO World por grupo (84 nações
  seguem sem dado próprio); base > **0,6516** satura o Q1 e o agregado semeado fica
  abaixo da base (`R5.md` §4).

### 3.2 Flip `people.*` ON — APROVADO

- `data/definitions/economy/rework.json`: bloco `people` com `cohorts`, `maslow`,
  `tfr`, `employment`, `education` (`education_seed = "barro_lee"`) e `migration`
  **true**.
- `false` explícito (JSON ou `--people-*=0`) continua reproduzindo o caminho legado;
  nenhum caminho OFF foi removido.
- Boot: `core/economy/economy.gd` carrega o grupo de renda **antes** de
  `set_informality`; `_verify_income_groups_load` faz `push_error` se o arquivo faltar
  ou vier incompleto (**guarda anti-silêncio**). D1/D2/D6 idem — agora rodam de fato.
- Evidência: `r5g_leva3_boot_smoke.log`, `qa_r5g_integration_test.log` (179 nações,
  HIC=54/UMC=47/LMC=47/LIC=29/INX=2).

### 3.3 Migração de save legado — APROVADO

- `9623b326` cobre save **v45** e save **v46 escrito com flags OFF** (sem blocos
  `people.*` e sem marcador do interior). O load com ON semeia cidade e interior pelas
  **margens gravadas**; o marcador presente manda (nada é re-semeado) e o OFF explícito
  não semeia.
- Fix em `gdextension/src/sim/save/region.cpp`: qualquer save **sem** marcador usa as
  margens gravadas (mesma regra de `sim/save/pop.cpp`); antes o v46 sem marcador
  semeava pelo dado de 8 faixas e o load seguinte rejeitava o bloco.
- Prova: `tools/r5g_legacy_save_migration_test.gd`, `exit=0`
  (`qa_r5g_mig_test.log`, `.err.log` 0 B): cidade+interior, 10 d sem violação,
  round-trip **bit-exato** do save novo.

### 3.4 Gates ON — APROVADO

| janela | portão | falências | mediana | drift | `trajectory` | wall |
| --- | --- | --- | --- | --- | --- | --- |
| 10 d | 130/179 | 0 | 0,9027 | −0,003821 | `05516aa6` | 61,7 s |
| 90 d | 110/179 | 0 | 0,9527 | 0,000697 | `acb4a9e8` | 205,8 s |
| 365 d | 118/179 | 10 | 0,9376 | 0,001087 | `aa2a36d3` | 679,1 s |

O 365 d é o default do jogo (sem flag explícita), `capped_months` cai de **279 → 91**
nação-meses contra o ON a 0,005. O 10 d/90 d batem com a Leva 2 mesmo sem flags
(o `rework.json` liga). Evidência: `r5g_fixqa_on10.log`, `r5g_fixqa_on90.log`,
`r5g_leva3_on365.log`.

### 3.5 Round-trips — APROVADO (ressalva 1 do t66 corrigida)

| braço | save | status | diffs |
| --- | --- | --- | --- |
| ON 31 = 30 + 1 | `6cc4a67a49c6cd3b1775eacd0585d59f665c2cb6f6bf188cabb43d5f1316580f` | `c78f60fbc243795aafdef9e97ced27d079340923139ba863222eec3de648b552` | 0 (pin Leva 2) |
| OFF R5f 31 (migração 0) | `8f7445327a2998e1aa8c0371dd31fd5db5728b6bdb6e21784004b4c334962aeb` | `16cf0917674ec9b0f9a7626ede498b6fb2feecc40493d0bf0480ed81acad2f49` | 0 (= pin R5f) |
| OFF total 31 (todas false) | `215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911` | `634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c` | 0 |

O OFF R5f voltou a ser **byte-igual** ao pin após o teto flag-dependente
(`kMigrationMonthlyMaxLegacy = 0,005`). Logs: `r5g_fixqa_rt_on31.log`,
`r5g_fixqa_rt_off31_r5f.log`, `r5g_fixqa_rt_off31.log`; todos com
`load diff: nenhum`.

### 3.6 Hash fantasma — APROVADO (ressalva 2 do t66 corrigida)

`9d83f9c7` era citação errada na primeira versão do doc; `43282e78` trocou pelo hash
real `df7da001`. Conferência no HEAD: `9d83f9c7` ocorre **0** vezes em `R5.md`;
`df7da001` ocorre 1 vez (commit de docs da semente).

### 3.7 Gates OFF e re-baseline — RE-BASELINE DECLARADO E ACEITO

Os pins OFF antigos **não reproduzem no HEAD mesmo com o teto restaurado em 0,005**:

| janela OFF | pin antigo | HEAD (teto 0,005) | diferença |
| --- | --- | --- | --- |
| 10 d | `21f15054` — 113/179 | `b2ffb101` — 113/179, drift −0,003771, mediana 0,9283 | contagem igual; hash/drift deslocados |
| 90 d | drift 0,005360 | `e7cdb8a1` — 97/179, drift 0,005096, mediana 0,9571 | drift menor, portão igual |
| 365 d | `4735e47f` — 12 fal, 113/179, drift 0,004409 | `7c3d5d10` — 14 fal, 110/179, drift 0,004094, mediana 0,9398 | 2 falências a mais |

**Causa:** a semente de informalidade entra no **dia 0** para as **84 nações sem dado**,
incondicional às flags `people.*` (`seed_informality` consulta `nation_informal_base`
mesmo sem a flag da semente). O efeito do teto é visto isolado no 90 d all-OFF:
drift 0,005802 (0,0075) → 0,005096 (0,005), portão 97/179 e mediana 0,9571 nos dois.

**Veredito do QA:** é **correção de DADO do dia 0**, não mudança de mecânica — a
filosofia do projeto é "dado real = dia 0". A mecânica OFF permanece intacta:
métricas equivalentes, round-trip `8f744532`/`16cf0917` byte-igual ao R5f. A semente
**não deve** ser gateada por flag `people.*`. Os hashes
`b2ffb101` (10 d), `e7cdb8a1` (90 d) e `7c3d5d10` (365 d) passam a ser os
**pins OFF oficiais do R5g**.

### 3.8 SGP — RESSALVA declarada

Causa do consumo abaixo do orçamento: **defeito pré-existente de repartição da cesta**,
que distribui `remaining_need_total × (avail_ge/total_avail)` com denominador inicial e
necessidade decrescente, encolhendo geometricamente como `need × Π(1 − share_i)`
(`consumption.cpp`). O `stratum_wage_factor` está exonerado (bit a bit igual ON × OFF).
Corrigir a repartição é **mudança de modelo** com re-baseline do mundo inteiro → fica
para a fase **Trabalho real** (`POS_R5_simulacao.md`). Prova por correção local
(`OGS_LEVA2_FIXALLOC`) derruba o portão 130 → 13/179, confirmando a causa e o escopo.

### 3.9 Comida ~111 e falências — RESSALVA declarada

- Alvo de comida `117 → ~111` **não atingido** (ficou 119); depende da repartição da
  cesta (§3.8), não de constante. Nenhum parâmetro de comida foi mexido.
- Falências: **11** no 365 d da cadeia R5e, dentro da tolerância **9 ± 2**; no default
  do jogo (365 d) são 10. Seguem sendo as minas de receita 0 já conhecidas.

### 3.10 Suíte e integração — APROVADO

- `sim_unit_tests`: **302/302 casos, 5.791/5.791 asserções**, `exit=0`
  (`r5g_fixqa_unit_tests.log`), recompilada do zero pelo QA e re-verificada no t67.
- `tools/economy_integration_test.gd`: `exit=0` (`qa_r5g_integration_test.log`,
  `.err.log` 0 B): geografia, cadeia, investimento, save/load e boot com 179 grupos.
- Builds: `r5g_fixqa_build_unit.log` (Release) e `r5g_fixqa_build_debug.log` (Debug),
  clang `G:/tools/llvm-mingw-20261104-ucrt-x86_64`.

## 4. Pendências consolidadas

| # | pendência | estado |
| --- | --- | --- |
| a | repartição da cesta (SGP/comida) | fase **Trabalho real** |
| b | comida ~111 | não atingida; depende de (a) |
| c | braço R5e coortes ON `54aa8792` (pendência b do R5f) | sem re-medição em 365 d |
| d | dado próprio de informalidade para as 84 nações | proxy ILO World por grupo |
| e | saturação do quintil para base > 0,6516 | corrigir com re-baseline do ON |
| f | performance do 365 d (~680 s) | sem ganho barato identificado |
| g | LIC estrutural (ILO 10,07% vs banda 8,22%) | fase **Trabalho real** |

Nenhuma pendência bloqueia a decisão de merge do dono; todas estão declaradas em
`R5.md` §R5g e no `GAME_STATE.md`.

## 5. Veredito geral

**APROVADO COM RESSALVAS.** Os 11 itens verificados pelo t66 estão corretos; as duas
ressalvas apontadas foram corrigidas pelo t67 (`02fb54ce`/`43282e78`) e re-verificadas.
O re-baseline OFF é aceito como correção de dado do dia 0, com pins oficiais novos
`b2ffb101`/`e7cdb8a1`/`7c3d5d10`. As ressalvas restantes (SGP/repartição, comida ~111,
coortes ON `54aa8792`, dado proxy, saturação do quintil, performance e LIC) estão
declaradas em documentação e pertencem a fases posteriores.

## 6. Reprodução (comandos exatos)

```powershell
$godot = "C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe"

# Gate OFF 90 d (teto legado 0,005)
& $godot --headless --disable-crash-handler --path G:/projetos/opengs-wt-r5 \
  --script res://tools/c1_world_ai_365.gd -- --days=90 --r5-diag \
  --out=G:/opengs_tmp/r5/r5g_fixqa_off90.json \
  --people-cohorts=0 --people-maslow=0 --people-tfr=0 --people-employment=0 \
  --people-education=0 --people-migration=0

# Gate ON 365 d (default do jogo: sem flags)
& $godot --headless --disable-crash-handler --path G:/projetos/opengs-wt-r5 \
  --script res://tools/c1_world_ai_365.gd -- --days=365 --r5-diag \
  --out=G:/opengs_tmp/r5/r5g_leva3_on365.json

# Round-trip OFF R5f 31 = 30 + 1
& $godot --headless --disable-crash-handler --path G:/projetos/opengs-wt-r5 \
  --script res://tools/economy_save_load_roundtrip_test.gd -- --days=31 --save-at=30 \
  --people-cohorts=1 --people-maslow=1 --people-tfr=1 --people-employment=1 \
  --people-education=1 --people-migration=0 --r5g-income-groups=0

# Suíte C++
& G:/opengs_tmp/r5/build-unit-tests/sim_unit_tests.exe
```

As rodadas foram feitas sob `G:/opengs_tmp/r5/run_locked.ps1` (lock do worktree).
Wall times variam com a máquina; contagens, medianas, drifts e hashes são os
registrados nas tabelas acima.
