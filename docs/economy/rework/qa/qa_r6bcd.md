# QA independente conjunto — R6b + R6c + R6d

- Worktree: `G:/projetos/opengs-wt-r6`
- Branch: `rework/r6-trabalho`
- HEAD auditado: `be5fdc8d92bb2ad1c122d8f55cb387b471d27891`
- Executor: qa-docs (DeepSeek Flash), sessão independente; **não implementou** nenhum destes commits.
- Data: 2026-12-03
- Escopo: re-executar o barato, conferir evidência existente, sem alterar código de jogo, sem merge/flip.
- Temporários: `G:/opengs_tmp/r6/`; runs sob `G:/opengs_tmp/opengs_godot_test.lock`.

---

## 1) Commits R6b / R6c / R6d — trailers e diffs

**Veredito: APROVADO.**

Estado do worktree: limpo (`git status --short` vazio), branch `rework/r6-trabalho`, HEAD `be5fdc8d`.

Todos os 20 commits auditados têm **os dois** trailers nas últimas linhas do corpo (`Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>` e `Claude-Session: https://claude.ai/code/session_015K1t1hkbGLS1SJrL54f2Jm`):

| Grupo | Commits | Trailers | Tema confere com o diff |
|---|---|---|---|
| R6b | `d4800df8`, `bfae23ec`, `758e0d59`, `1d79b135`, `2b04c274`, `dffff915`, `ef5e681c` | 2/2 em todos | sim |
| R6c | `388434c6`, `80158907`, `1a82b804`, `5f2d5e9d`, `622f361e`, `2f86d970` (desenho) | 2/2 em todos | sim |
| R6d | `93f4c683`, `357bd901`, `aacc054a`, `25cb9a71`, `fc5f6bb3`, `be5fdc8d`, `37e43267` (desenho) | 2/2 em todos | sim |

Amostras de coerência:
- `dffff915` (fix 4): `services_demand.h` ganha `published_jobs`/`accounting_jobs`; `sim_core.cpp::phase_accounting` passa a devolver `formal+legado` com ON e mantém o resíduo de 10%/dia com OFF — exatamente o alegado.
- `25cb9a71`: harness de round-trip lê `--underemployment=`/`OGS_C1_UNDEREMPLOYMENT` (diff de 20 linhas).
- `fc5f6bb3`: close global do subemprego soma o retrato por pool do último dia de gate (diff de 17 linhas em `c1_world_ai_365.gd`).

Diffstat geral consistente: núcleo C++ + save aditivo + testes + harness + docs, sem alteração de cena/asset/`project.godot`.

---

## 2) Flags em `rework.json` (defaults)

**Veredito: APROVADO.**

`data/definitions/economy/rework.json` na HEAD:

| Flag | Valor | Observação |
|---|---|---|
| `services_demand` | `false` | sem flip; `services_demand_note` presente |
| `informality_endogenous` | `false` | sem flip; nota presente |
| `underemployment` | `false` | sem flip; `underemployment_note` presente |
| `basket_split` | `true` | R6a, flip autorizado pelo dono (fora do escopo b/c/d) |

Nenhuma das três flags de b/c/d foi flipada. O boot logado pelo harness confirma `services_demand=0`, `informality_endogenous=0`, `underemployment=0`.

---

## 3) Gate OFF 10d byte-igual + RT OFF/ON (re-executados sob lock)

**Veredito: APROVADO.**

Comandos re-executados por `G:/opengs_tmp/r6/qa_run_gates.ps1` (lock `G:/opengs_tmp/opengs_godot_test.lock`, Godot 4.7.2). Antes, `ninja -C build-debug` e `ninja -C build-unit-tests` responderam `no work to do`; `CMakeCache.txt` de ambos aponta `CMAKE_HOME_DIRECTORY=G:/projetos/opengs-wt-r6/gdextension`.

| Run | Comando (resumo) | Resultado re-executado | Esperado | Status |
|---|---|---|---|---|
| Gate OFF 10d | `c1_world_ai_365.gd -- --days=10 --r5-diag` | `trajectory=d5365133`, drift `-0.003502`, v2 `0/179`, 0 falências, 0 violações | `d5365133` | OK |
| RT OFF 31=30+1 | `economy_save_load_roundtrip_test.gd -- --days=31 --save-at=30 --underemployment=0 --informality-endogenous=0 --services-demand=0 ...` | save `215745443c4f9d14…`, status `634fabfe4185176…`, `load diff: nenhum`, 0 diffs (40,81 MB) | `21574544`/`634fabfe` | OK |
| RT ON b+c+d 31=30+1 | idem com `--services-demand=1 --informality-endogenous=1 --underemployment=1` | save `47b2a45cedbde034…`, status `fc63c7571f05721…`, `load diff: nenhum`, 0 diffs (48,97 MB) | `47b2a45c`/`fc63c757` | OK |

Logs: `qa_r6bcd_off10.log`, `qa_r6bcd_rt_off31.log`, `qa_r6bcd_rt_on31.log` (UTF-16 do `Tee-Object`; conteúdo íntegro). Gate OFF é byte-igual ao pin do R6a (`d5365133`), provando que b/c/d OFF não tocam o mundo.

---

## 4) Implementações vs desenhos

**Veredito: APROVADO.**

### R6b vs D1–D9 (`R6b_desenho.md`)
- **D1 envelope proxy:** `services_demand::service_envelope` usa `kServicesShare*` (LIC 0,30 / LMC 0,40 / UMC 0,50 / HIC 0,60), inclinação `kServicesShareSlope=0,10` e offsets `{-1,0,+2}`; o agregado do quintil reproduz a constante do grupo.
- **D2 folha única + fix 4:** `published_jobs(formal, legacy)=formal+legado`; `accounting_jobs(...)` com ON não volta ao alvo residual.
- **D3 legado decai:** `legacy_after_separation` monotônico e não negativo.
- **D5 demanda total / D6 caixa:** `posted_cap = min(V_ema, caixa/(salário×8 d))`; `kServiceCashBufferDays=8`.
- **D7 save:** bloco aditivo por cidade (EMA + legado + marcador), só com ON.
- **Water-filling NÃO aparece no R6b** (é R6a); a alocação do R6b é envelope proporcional com clamp. Correto.

### R6c vs D-R6c-1..9 (`R6c_desenho.md`)
- Curva central `d0=3,0`, `slope=0,04/mês`, `hmax=0,40` (`sim_constants.h`); rampa `kInformalRampMonths=12`; 4 faixas `{0-3,3-6,6-12,12+}` com representante no ponto médio; `kFormalizationDemand=0,10`; `kInformalWagePenalty` mantido (0,75).
- **Dupla leitura declarada:** status publica `informality_rate` (desconto R5d sobre o desemprego) e `informality_force_share` (estoque/força), com `informal_stock`/`truly_unemployed` explícitos.
- Pausa do relógio `h(d)` por subemprego e reserva de vaga confirmadas no código (`informality.cpp`, `labor.cpp`).
- RT ON b+c documentado nos artefatos: `4bba2721…`/`5d3b0257…` (`r6c_leva2_rt_on31e.log`).

### R6d vs D-R6d-1..10 (`R6d_desenho.md`)
- **Matriz 3×3** origem→slot como único estado; **reserva** da vaga do próprio nível antes de `employment::step`; **pausa do h(d)**; separação entra em 0–3.
- **Média paga por nível** (`paid_average`) preserva o total do estrato (teste dedicado).
- **Identidade publicada com residual**: `level_identity_residual` e `stratum_identity_residual`; `underemployment_identity_residual`/`underemployment_conservation_residual` vão ao status.
- Flag default `false`, sem flip; D4 é métrica de status/renda, **não** alavanca de ILO (medido Δ ≤ 0,02 p.p.).

---

## 5) Suíte C++ completa (binário do HEAD)

**Veredito: APROVADO.**

- `build-unit-tests` e `build-debug` configurados para `G:/projetos/opengs-wt-r6/gdextension`.
- `ninja` respondeu `no work to do` nos dois diretórios (binário já no estado da HEAD; último commit que tocou `gdextension` é `aacc054a`; exe `19:24:45`, DLL `19:25:41`).
- Suíte completa re-executada sob lock (`qa_r6bcd_unit_tests.log`): **341/341 casos, 13.559 asserts, 0 falhas, exit 0**.
- Isolados (filtro doctest, `qa_r6bcd_iso_*.log`):

| Filtro | Casos | Asserts | Exit |
|---|---|---|---|
| `R6d: *` | 8/8 | 85 | 0 |
| `R6c: *` | 10/10 | 160 | 0 |
| `R6b services_demand: *` | 9/9 | 7.411 | 0 |

Não há armadilha de binário velho: rebuild aponta para o worktree e não sobra trabalho pendente.

---

## 6) Conservações (pessoas / dinheiro)

**Veredito: APROVADO com RESSALVA.**

**Pessoas — coberto.**
- `test_underemployment.cpp`: `level_identity_residual` (`people = employed + unemployed + inactive`, com `employed = Σ assigned`, i.e. own+under) e `stratum_identity_residual` (`people = employed + informal + truly + inactive`); casos exatos 0 e casos de falha (−1 e +10) validam o detector.
- `test_informality_endogenous.cpp`: conservação `stock + bins + pool = desemprego` em semeadura, avanço mensal e hires; `test_underemployment.cpp` confirma `matrix_total` conservado e flag OFF inerte.
- Residual real publicado no artefato 365 d: `identity_residual`/`conservation_residual` ~1e−10 ou 0 por nação.

**Dinheiro — coberto em parte.**
- `test_informality_endogenous.cpp` "folha renormalizada nao muda o total de dinheiro": soma dos quintis == folha (até arredondamento).
- `test_services_demand.cpp` "folha unica conserva dinheiro (D2/C1)": `paid <= cash`, `paid + atraso == bill`, folha não é puxada de volta ao alvo residual.

**RESSALVA:** o limite conjunto “salários ≤ receita + caixa” não aparece como assert dedicado nesses testes novos; a garantia vem do teto de caixa (`paid<=cash`) e do invariante diário de balanço (`financeiro=0.000011`, `caixa_residual=0.000002` no gate OFF). Não é bloqueante, mas convém um assert explícito num teste de integração se o critério do flip exigir.

---

## 7) Round-trips ON (b+c+d) — bloco aditivo provado

**Veredito: APROVADO.**

Re-executado sob lock: `31 = 30+1` com b+c+d ON → save `47b2a45c…`/status `fc63c757…`, `load diff: nenhum`, **0 diffs** (48,97 MB). O `load diff: nenhum` prova que o bloco aditivo (EMA+legado+marker do R6b; estoque+faixas do R6c; matriz 3×3+`last_day` do R6d) round-tripa sem perda e sem re-semear.

---

## 8) Caracterizações 90d / 365d vs artefatos

**Veredito: APROVADO.**

**90 d b+c+d** — `r6d_on90_extract.json` (fonte `r6d_on90.json`, `trajectory=5b2c258d…`):

| Métrica | Esperado | Artefato |
|---|---|---|
| trajectory | `5b2c258d` | `5b2c258dbf7d…` |
| ILO global | 19,03% | 19,0324% |
| subemprego (emprego / força) | 4,03% / 2,22% | 4,0318% / 2,2185% |
| comida v2 | 26/179 | 26/179 |
| falências / violações | 0 / 0 | 0 / 0 |

**365 d b+c+d** — extração direta de `r6d_on365.json` (`qa_r6bcd_on365_extract.json`), `trajectory=bdcdd746…`:

| Métrica | Esperado | Artefato |
|---|---|---|
| trajectory | `bdcdd746` | `bdcdd746f9e9…` |
| ILO global (close) | 5,461% | 5,46105% |
| informalidade global (pond. população) | 90,02% | 90,01548% |
| subemprego (emprego / força) | 4,93% / 2,24% | 4,9342% / 2,2423% |
| comida v2 | 55/179 | 55/179 |
| falências / violações | 15 / 0 | 15 / 0 |

**Divergência declarada, sem calibragem:** `R6_plano.md` §R6d (365 d) e `R6d_desenho.md` §3.1/§3.5 registram que o ILO de 5,46% é **saturação de `u(1−inf)/L`** com informalidade ~90%, “um artefato de medição + ausência de demanda formal, não um alvo válido de flip”; “nada foi calibrado nesta leva”. Não há constante ajustada para fechar o número.

---

## 9) Diagnóstico do equilíbrio (R6d_desenho Parte B)

**Veredito: APROVADO.**

- §3.2 decompõe USA e SGP a partir de `r6b_fix4_svc90_on.json`: D1/receita 18,56%/18,26%; gap de vagas formais **59,2–72,6×** (USA) e **63,3–72,1×** (SGP) — consistente com o resumo “~59–73×” da Parte B.
- §3.4 lista as alavancas reais em ordem (escala = demanda/investimento da fase b; D1 com ICP/COICOP; `jobs_per_unit` datado; legado como expositor do gap).
- §3.5 fixa o critério do flip: **banda real** (ILO HIC ~5,2%, informalidade ~13% da força/emprego) e gap de vagas financiadas, **não** o ILO saturado; **D4 não entra no gate como redutor de ILO**.
- Nenhuma calibragem atribuída à Parte B (“mapa, não calibração”).

---

## 10) Docs (R6_plano / GAME_STATE)

**Veredito: APROVADO com RESSALVA documental (corrigida parcialmente).**

- `R6_plano.md`: doutrina **jogo > planilha** presente (§Doutrina); status das 4 sub-fases presente — R6a **COMPLETA**, R6b **IMPLEMENTADA atrás de flag**, R6c **Status da leva 2**, R6d **IMPLEMENTADO atrás de flag (leva 2)**; flip bloqueado até o equilíbrio.
- `GAME_STATE.md`: **não** alega flip de b/c/d (linhas R6b/R6c dizem `default FALSE; flip PROIBIDO`).
- **Pendência do R6d (t15):** o `GAME_STATE` não tinha linha de R6d (só R6a/R6b/R6c). Corrigido nesta auditoria com **1 linha** de tabela, no mesmo estilo, sem flip.
- **RESSALVA menor:** a seção R6b do `R6_plano.md` ainda cita o RT ON pré-fix4 (`85015617…`/`fbbdbf32…`); após o fix 4 o b-only ON passou a `b2987fd7…`/`64dba8f9…` (o fix está documentado em `R6b_desenho` §8.4). Não bloqueia, mas o sumário está defasado nesse ponto.

---

## 11) Veredito geral

**Veredito: APROVADO (com ressalvas documentais menores).**

b+c+d estão prontos para **aguardar a fase b (investimento/demanda formal)** como critério de flip:
- OFF byte-igual ao pin (`d5365133`), RT OFF nos pins (`21574544`/`634fabfe`), RT ON b+c+d bit-exato (`47b2a45c`/`fc63c757`) com `load diff` nenhum.
- Suíte C++ 341/341 / 13.559 asserts, binário do HEAD.
- Caracterizações 90/365 batem com os artefatos; a saturação de 365 d está declarada e não calibrada.
- Flags de b/c/d permanecem `false`; nenhum flip, merge ou push.

O que bloquearia / a vigiar:
1. **Equilíbrio de 365 d** (informalidade ~90%, ILO saturado) — é o critério real do flip; depende da fase b/D1/ICP. Não é defeito desta leva.
2. **Conservação “salários ≤ receita + caixa”** sem assert dedicado (item 6) — recomendável cobrir explicitamente antes do flip.
3. **Doc**: atualizar o hash do RT ON b-only na seção R6b do `R6_plano.md` (pré-fix4).

---

## Veredito por item

| Item | Veredito | Evidência principal |
|------|----------|---------------------|
| 1 | APROVADO | 20/20 commits com os 2 trailers; diffs coerentes |
| 2 | APROVADO | `rework.json`: b/c/d false; basket true |
| 3 | APROVADO | gate OFF `d5365133`; RT OFF `21574544`/`634fabfe`; RT ON `47b2a45c`/`fc63c757` re-executados |
| 4 | APROVADO | helpers e constantes conferem D1–D9 / D-R6c / D-R6d |
| 5 | APROVADO | 341/341, 13.559 asserts; rebuild no-op no worktree |
| 6 | APROVADO c/ RESSALVA | identidade e folha cobertas; “salário ≤ receita+caixa” sem assert dedicado |
| 7 | APROVADO | RT ON 31=30+1 0 diffs; `load diff: nenhum` |
| 8 | APROVADO | 90 d `5b2c258d`; 365 d `bdcdd746`; divergência declarada |
| 9 | APROVADO | gap 59–73×; alavancas em ordem; critério do flip escrito |
| 10 | APROVADO c/ RESSALVA | doutrina/status ok; linha R6d adicionada; hash R6b pré-fix4 defasado |
| 11 | APROVADO | b+c+d prontos para aguardar a fase b; sem flip |
