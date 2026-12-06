# QA independente — Investigação de escala (rework r6)

- Worktree: `G:/projetos/opengs-wt-r6`
- Branch: `rework/r6-trabalho`
- HEAD avaliado: `8670f8d2`
- Data: 2026-12-05
- Autor do QA: qa-docs (DeepSeek Flash)
- Escopo: **fecho do relatório**. A evidência de execução foi coletada pelo t13 nos
  artefatos `G:/opengs_tmp/r6/qa2_*` (05/12, 16:57–17:00) e nos artefatos
  `escala_*`, `sustA_*`, `sustB_*` e `svcprobe_*` do mesmo diretório.
  **Nenhum teste, gate ou run de mundo foi re-executado neste QA.** As únicas
  execuções foram leituras (`git log`, `git rev-list`) e duas derivações em Node
  sobre JSONs já existentes (Anexo A).

## Status por item

| Item | Veredito | Resumo |
|---|---|---|
| 1. Commits 6a0bcb22→8670f8d2 | Aprovado com ressalva | 34 commits; `Co-Authored-By` 34/34; `Claude-Session` 34/34 presente, mas 32 com `session_` (underscore); BOM em b7555afc |
| 2. Diagnóstico/fatoração do 70× | Aprovado com ressalva | produto real dos elos ≈48,6–49,5×, não ~51×; ressalva anotada no doc |
| 3. Dia-0 realista | Aprovado | campos comparáveis ≤0,023% do desenho |
| 4. Dieta (memória/RT/equivalência) | Aprovado | picos 0,69/0,66/1,44 GB vs 4–6 GB; digests iguais; v47 |
| 5. Solo comercial (fix 17cacb51) | Aprovado | uso COM soma agregados; testes e build verdes |
| 6. Sustentação A (13c4f8cd..5c279422) | Aprovado | ILO EUA 4,28→3,69; gates e RT estáveis |
| 7. Sustentação B (97b57a51..8670f8d2) | Aprovado | serv/C 60,6% (=σ ICP); H ×7,8; resíduo declarado |
| 8. Gates finais (on10 c45c74ec / on90 96c44cd1) | Aprovado com ressalva | 0 falências/0 violações; ILO global 2,70% abaixo da banda; distribuição por nação reprova 122/172 |
| 9. NGA + H5 §13 + pendências | Pendente | H5 desenhado, não implementado; comida 23/179; from_snapshot; UI D-MEM-05 |
| 10. Veredito geral | Aprovado com ressalvas | **flip não recomendado** neste HEAD |

## 1. Commits 6a0bcb22→8670f8d2

- Intervalo: `git rev-list --count 6a0bcb22..8670f8d2` = **34**; o pai de
  `a5dee4db` é `6a0bcb22` (confirmado com `git rev-parse a5dee4db^`).
- `Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>`: **34/34** exatos.
- `Claude-Session: https://claude.ai/code/session/015K1t1hkbGLS1SJrL54f2Jm`:
  **2/34** exatos (`115af1b9`, `a972d06c`); os outros **32** trazem
  `.../session_015K1t1hkbGLS1SJrL54f2Jm` (underscore no lugar de `/`). Trailer
  presente em todos, URL diferente em 32 — defeito cosmético de mensagem, sem
  efeito em código, save ou autoria. Não reescrever histórico por isso.
- `b7555afc`: o subject começa com **U+FEFF (BOM)** — cosmético; visível em
  `G:/opengs_tmp/r6/qa2_b7555.raw`. Corpo e 13 arquivos do commit conferem com a
  lista em `qa2_commit_files.txt`.
- Nenhum commit do intervalo altera `project.godot`. Os commits de código
  (`af7cebbb`, `17cacb51`, `13c4f8cd`…`e30f56b0`) vêm com teste próprio; os de
  documentação tocam só `.md`/`GAME_STATE.md`.

## 2. Diagnóstico — fatoração do 70×

- O doc (`ESCALA_desenho.md` §0 e §4) diz que o produto dos três elos de demanda
  `5,0 × 5,4 × 1,8 ≈ 51×`. O produto real é **48,6×**; com os valores precisos
  (0,87/0,173 = 5,03; 0,65/0,12 = 5,42; 2,0/1,10 = 1,82) dá **≈49,5×**.
- O arredondamento aparece em quatro pontos do doc: linha 32 (§0), linha 255
  (tabela do §4), linha 261 (texto do §4) e linha 1411 (§11.9).
- **Ação:** ressalva curta adicionada no §0 do `ESCALA_desenho.md` (mesmo commit
  deste QA), apontando o produto exato e que tabela/texto do §4 compartilham o
  arredondamento. Não muda o diagnóstico: o 70× observado é o elo de demanda
  (~73×) e a oferta é gargalo separado (~9–12×).

## 3. Dia-0 realista — dumps vs §11.2

Fonte: `G:/opengs_tmp/r6/escala_diet_val_day0.json` (probe
`tools/day0_probe_test.gd --days=1`), tabela do `ESCALA_desenho.md` §11.8.1.

| Variável | USA desenho | USA medido | NGA desenho | NGA medido |
|---|---:|---:|---:|---:|
| L | 64,57 M | 64.565.922 (−0,006%) | 19,78 M | 19.775.490 (−0,023%) |
| u_ILO | 4,282% | 4,282% | 3,886% | 3,886% |
| S (serviço) | 49,13 M | 49.120.405 (−0,020%) | 9,47 M | 9.471.290 (+0,014%) |
| w_s | 0,2095 | 0,209523 | 0,09356 | 0,0935638 |

- Desvio máximo nos campos comparáveis: **0,023%** (L do NGA). Validação
  registrada como **PASS** no §12.12.
- Divergência **declarada e não é bug**: `pop.employed`/`unemployment_rate` são
  o contador **formal**; `u_ILO = u_formal × (1 − informal)`. NGA:
  0,567299 × (1 − 0,93150) = 3,886%. Ver §11.8.1, achado NGA.

## 4. Dieta de memória e equivalência

- Memória medida (`ESCALA_desenho.md` §11.8.1, fase P3 do seed): working set
  680,1 MB; picos do guard **0,69 GB (mem), 0,66 GB (dia 0), 1,44 GB (RT)** —
  abaixo do teto de 6 GB e do orçamento de 4–6 GB do §12.0. A re-prova do OFF
  10 d no HEAD registrou pico de **1,06 GB** (`qa2_off10.out.guard.log`).
- Save **v47** com `service_aggregates` (cidade × setor) e marcador de layout;
  arquivo de 49.633.114 B (49,63 MB) no RT da dieta.
- Round-trip 31 = 30+1 em dois processos: `straight` == `split`, save
  **`5a96f6b5…`** e status **`2f49d16b…`**, `load_diff` vazio, 0 diffs.
- Equivalência OFF×ON das somas: testes C++ comparam todas as somas com
  tolerância 1e-9 relativo (`test_service_aggregate*`).
- OFF 10 d re-provado no HEAD: `trajectory=d5365133`, comida v2 0/179, drift
  −0,003502, exit 0 (`qa2_off10.out`).

## 5. Solo comercial no agregado — fix 17cacb51

- `urban_land::zone_usage(ZONE_COM)` passou a somar `Σ aggregate.jobs`; o seed
  do dia 0 mede a folga da COM e manda o excedente formal para o split
  informal (com `day0_config_note`), e `service_open`/`service_open_funded`
  passam a enxergar o agregado.
- Testes: `gdextension/tests/test_service_aggregate_zone.cpp` (uso COM,
  cidade lotada barrando abertura, folga atualizando count/jobs/capacity) e o
  caso de COM limitada em `test_day0_realistic.cpp`.
- Verificação: build Debug da DLL em 05/12 14:08 BRT; `sim_unit_tests`
  **393/393** depois dos dois fixes (af7cebbb + 17cacb51) e **399/399**
  (14.152 asserções) no HEAD atual.
- Achado honesto do gate 10 d pós-fix: `trajectory=604febe0`, ILO global
  20,91% — o fix era de **publicação** do formal, não do total; não derruba o
  ILO sozinho (§12.13).

## 6. Sustentação A — 13c4f8cd..5c279422

Quatro contratos de seed, sem constante calibrada: C-EMP-SEED, C-WAGE-SEED,
C-H4-DENOM e C-MATCH (`ESCALA_desenho.md` §14.8).

| Prova | Resultado |
|---|---|
| Série EUA | ILO 4,28% (dia 0) → **3,69%** (dia 10); E 61,39 → 61,71 M |
| Série NGA | ILO 11,02% → **10,42%** (dia 10); folha cheia 0,60 → 0,84 M |
| Gate on10 | `trajectory=d3e6a502`, comida 0/179, drift −0,003497, 0 fal./0 viol. |
| Gate on90 | `trajectory=27d5d471`, comida 23/179, drift −0,002988, 0 fal./0 viol. |
| RT ON 31 | save `41e5d53e…`/status `36c279ce…`, 0 diffs (46,44 MB) |
| OFF 10 d | `trajectory=d5365133` byte-igual ao pin |
| Suíte | 396/396 casos, 14.135 asserções |

- Pendência da leva A (resolvida na B): o gasto de serviço das famílias (H)
  não subia com a renda (EUA 0,827 M no dia 1 → 0,618 M no dia 10, alvo
  6,71–8,02 M).

## 7. Sustentação B — 97b57a51..8670f8d2

- Contrato C-HH-H: `S = σ/(1−σ)·N`, com `σ` = `share_total` do ICP 2021 (sem
  constante nova); serviço aditivo à cesta, water-filling por quintil; caminho
  OFF bit a bit.
- Medição EUA (`sustB_diag11_final.json`): gasto de serviço 0,618 → **4,844 M**
  (dia 10, **×7,8**); participação no consumo 16,8% → **60,6%** (= σ ICP);
  receita total de serviço 7,73 → 11,96 M.
- NGA: 0,068 → 0,729 M (**×10,7**), `serv/C` 52,97% com σ = 53,40% (o teto de
  orçamento morde um pouco).
- ILO: EUA **4,28 → 3,69%**, NGA **11,02 → 10,33%** no dia 10 — mesma
  trajetória estável da leva A.
- Resíduo declarado (não calibrado): H alvo 8,55 M vs realizado 4,84 M porque
  o C realizado é 7,99 M (não os 11,07 M do ponto fixo); falta é do tamanho da
  cesta não-serviço e/ou do piso de poupança — fica como desenho.
- Provas: `sim_unit_tests` **399/399** (14.152 asserções); OFF 10 d
  `d5365133`; RT ON 31 save `dbd383d6…`/status `5749ee9b…`, 0 diffs
  (46,59 MB).

## 8. Gates finais — escala_sustB_on10/on90

| Gate | trajectory | Comida v2 | Drift | Falências | Violações |
|---|---|---:|---:|---:|---:|
| 10 d (`escala_sustB_on10.json`) | `c45c74ec` | 0/179 | −0,003497 | 0 | 0 |
| 90 d (`escala_sustB_on90.json`) | `96c44cd1` | 23/179 | −0,003151 | 0 | 0 |

- D-117 no 90 d: 23 extras (CAF, SLB, COD, VCT, GNQ, SAH, SDN, COG, AGO, GRD,
  LCA, GAB, NER, CMR, MNG, PNG, BDI, VEN, SOM, BWA, SSD, CUB, GBR).
- **ILO — leitura correta.** O R5.0 publica `desemprego=0,106011` no 90 d, mas
  esse é o contador **formal** (u_formal). O ILO ponderado por população
  (`unemployment_ilo`, derivado em Node dos dois JSONs) é:

| Dia | u_formal (R5.0) | ILO real (ponderado) | Banda global §11.6 [3,27; 8,22]% |
|---:|---:|---:|---|
| 10 | 20,8859% | **6,3204%** | dentro |
| 90 | 10,6011% | **2,6981%** | **abaixo** |

- **Distribuição por nação (±2 p.p. vs `labor_market_2026.json`, §11.6):**
  reprova **36 de 172** nações com alvo no dia 10 e **122 de 172** no dia 90
  (179 nações no mundo; 7 sem alvo no arquivo de ILO). Piores no 90 d: ZAF
  25,4 p.p. (alvo 29,59%, sim 4,17%), NAM 17,9, PSX 16,5, JOR 14,2, DJI 13,5.
  A deriva é do canal de emprego/formalidade, não de um erro do seed.
- **Achado a declarar (não calibrar):** o ILO global afunda abaixo da banda ao
  longo dos 90 dias (6,32% → 2,70%) enquanto o formal cai de 20,9% para 10,6%;
  o gate por nação já reprova a maioria no dia 90. Tratar como **pendência de
  distribuição por nação**, não como ajuste de constante.

## 9. NGA, H5 §13 e pendências declaradas

| Pendência | Estado | Evidência |
|---|---|---|
| H5 — re-âncora da comida | Desenho aprovado (`§13`), **não implementado** | comida v2 23/179 no 90 d, igual à leva A |
| Resíduo cesta `C < ponto fixo` | Desenho (`§14.9`), não calibrado | H 4,84 M vs alvo 8,55 M; C 7,99 vs 11,07 M |
| ILO global abaixo da banda + 122/172 | Declarado neste QA | tabela do item 8 |
| `nation_labor` no `from_snapshot_file` (v47) | Fora da leva (`§12.11/12.12`) | o load nunca re-semeia; snapshot não restaura o bloco |
| UI do agregado (D-MEM-05) | Fora da leva | `§12.12`, contagem publicada sem painel |
| Fatoração ~51× e tabela P/R/H do `§11.8.1` | Anotado (este commit) | produto real 48,6–49,5×; tabela é anterior ao C-H4-DENOM |
| NGA — leitura de emprego | Declarado (`§11.8.1`) | 93,15% informal; formal = 6,9% do teto; usar `u_ILO` |

- **Tabela P/R/H do `§11.8.1` (achado c):** foi medida **antes** do
  C-H4-DENOM (`c361da91`, leva A). Depois dele, W/R/H4 do seed usam a base
  total da folha — W 8,95 → **10,29 M** (EUA) e 0,061 → 0,886 M (NGA), H4
  7,135 → 8,21 M (`§14.8`). A tabela não deve ser lida como estado atual;
  ressalva adicionada no doc.

## 10. Veredito geral

**Aprovado com ressalvas. Flip NÃO recomendado neste HEAD (`8670f8d2`).**

O que está provado: o dia 0 realista bate o desenho (≤0,023%); a dieta cabe no
orçamento (0,69/0,66/1,44 GB vs 4–6 GB) e o RT é bit-exato; o OFF não foi
tocado (`d5365133` em três levas); a suíte está em 399/399; as sustentações A e
B estabilizam o ILO e levam o serviço a 60,6% do consumo (= σ ICP); os gates
de 10 e 90 dias não têm falência nem violação.

O que impede o flip hoje:

1. **H5 (comida)** está desenhado e não implementado; a comida v2 segue em
   23/179 no 90 d.
2. **ILO**: global em 2,70% no dia 90 (abaixo de [3,27; 8,22]%) e o gate por
   nação reprova **122/172**; é distribuição, não um bug do seed, mas precisa
   ser avaliado antes de virar default.
3. **Re-caracterização de 365 d** do combo completo não foi executada neste
   QA (nem há artefato dela no HEAD).
4. Pendências de produto: `from_snapshot_file`/`nation_labor`, UI D-MEM-05 e o
   resíduo da cesta (`C < ponto fixo`).
5. Higiene de commits: 32/34 com `Claude-Session` grafado `session_` e BOM em
   `b7555afc` — cosmético, mas convém padronizar daqui para frente.

## Anexo A — Comandos executados neste QA

Somente leitura + derivações; nenhum run de mundo, teste ou gate.

| # | Comando | Saída |
|---|---|---|
| 1 | `git rev-list --count 6a0bcb22..8670f8d2` | `34` |
| 2 | `git rev-parse --short a5dee4db^` | `6a0bcb22` |
| 3 | `git log -1 --format=%B <hash>` para os 34 | `Co-Authored-By` 34/34; `Claude-Session` exato 2/34 |
| 4 | Node: `unemployment_ilo` ponderado em `escala_sustB_on10/on90.json` | 6,3204% (10 d) / 2,6981% (90 d) |
| 5 | Node: `u_formal` ponderado nos mesmos JSONs | 20,8859% / 10,6011% |
| 6 | Node: gate ±2 p.p. vs `labor_market_2026.json` | 36/172 (10 d) / 122/172 (90 d) |
| 7 | Node: alvo ILO ponderado (`labor_market_2026.json`) | 5,201% (172 nações) |

## Anexo B — Artefatos consultados

| Artefato | Uso |
|---|---|
| `G:/opengs_tmp/r6/qa2_commit_files.txt` | 34 commits + arquivos por commit |
| `G:/opengs_tmp/r6/qa2_log_bodies.txt` | corpos e trailers dos 34 commits |
| `G:/opengs_tmp/r6/qa2_b7555.raw` | commit cru de `b7555afc` (BOM visível) |
| `G:/opengs_tmp/r6/qa2_suite_head.out` | doctest: 399/399, 14.152 asserções |
| `G:/opengs_tmp/r6/qa2_off10.out` / `.json` | OFF 10 d no HEAD (`d5365133`) |
| `G:/opengs_tmp/r6/escala_sustA_on10/on90.*` | gates da leva A |
| `G:/opengs_tmp/r6/escala_sustB_on10/on90.*` | gates finais (leva B) |
| `G:/opengs_tmp/r6/sustB_diag11_final.*` | série diária EUA/NGA da leva B |
| `G:/opengs_tmp/r6/svcprobe_agg.out` | `svc/C` = 0,6063 (EUA, dias 1–10) |
| `G:/opengs_tmp/r6/escala_diet_val_day0.json` | dia 0 medido (item 3) |
| `docs/economy/rework/ESCALA_desenho.md` | §0, §4, §11.6, §11.8.1, §12.13, §14.8, §14.9 |

> Capturas de UI e de mapa: **não executadas** — a tarefa é de relatório e não
> houve mudança visual nesta rodada. Re-caracterização de 365 d: **não
> executada** (sem artefato no HEAD).

---

# QA independente — Seção 2: distribuição ILO por nação (C1–C4, condição 2)

- Worktree/branch: `G:/projetos/opengs-wt-r6`, `rework/r6-trabalho`.
- Pacote avaliado: `a6d147b2` (§15, diagnóstico) → `2d820c6f` (código, dados e
  testes) → `9625e65f` (§16 e `GAME_STATE.md`).
- Data: 2026-12-05. Autor do QA: qa-docs (DeepSeek Flash).
- Escopo: **condição 2 do flip** — §11.6: `unemployment_ilo` a ±2 p.p. do alvo
  por nação e global em [3,27; 8,22]%. Sonda/gates só na mão do lock; nenhum
  arquivo de jogo foi alterado por este QA.

## 11. Veredito

**Aprovado com ressalvas.** O mecanismo do pacote está implementado como o
desenho descreve, o OFF não foi tocado, a suíte está verde e a sonda de 10 d
reproduz **172/172** bit a bit. A ressalva é de resultado, não de
implementação: no **90 d** a condição 2 **não fecha** — 13/172 nações ficam
fora de ±2 p.p., **todas para cima**, num viés sistemático que cresce de forma
quase linear. Isso não é declarado no §16 (que não rodou o 90 d); precisa ser
declarado com tolerância e tratado antes do flip.

## 12. O que foi reproduzido (não só lido)

| # | Comando | Saída | Exit |
|---|---|---|---:|
| 1 | rebuild `sim_unit_tests` (ninja) + `gdextension/build-unit-tests/sim_unit_tests.exe` | `ninja: no work to do` (binário = HEAD); **408 casos / 14.340 asserções, 0 falhas** | 0 |
| 2 | gate 10 d OFF, sem flags (`c1_world_ai_365.gd --days=10 --r5-diag`), sob `run_locked.ps1` | `trajectory=d5365133`, drift −0,0035024, comida 0/179, 0 falências/0 violações/0 travados; pico 1,13 GB | 0 |
| 3 | RT OFF 31 = 30+1 (`economy_save_load_roundtrip_test.gd`), sob lock | save `7f53cd2e…`, status `634fabfe…`, `load diff: nenhum`, 0 diffs; pico 0,72 GB | 0 |
| 4 | sonda ON 10 d (`day0_probe_test.gd --days=10 --nations=all`), sob lock | **172/172**, global 5,4223% (alvo pw 5,3044%); **idêntica** ao artefato do pacote (Δu máx = 0); pico 0,82 GB | 0 |
| 5 | recomputo do 90 d a partir de `ilo_fix_on90_raw.json` | **159/172**, global 5,5725% (alvo 5,2009%, +0,372 p.p.); drift −0,003865; 0/0/0; `trajectory=e466bca7` | — |
| 6 | baseline com **os mesmos flags** (`escala_h5_on90.json`, `9a9280a9`) | 51/172, global 2,6531%; `escala_sustB_on90.json` (`96c44cd1`): 50/172, 2,6544% | — |
| 7 | conferência dos dados: 170 observados × 9 proxies | 0 linhas observadas alteradas; os 9 proxies = mediana declarada do grupo/global (reproduzida à mão), soma 1,000000 | — |

Números do 90 d do pacote conferem com o material: drift −0,0039, 0
falências/violações, `e466bca7`. O 90 d **não foi reexecutado** (custo/tempo);
o resumo foi recalculado do bruto determinístico e confere com o
`ilo_fix_on90.json`.

## 13. Código × desenho (C1–C4) e referências

| Item | Onde | Veredito |
|---|---|---|
| C1 seed `u_formal = u_alvo` | `gdextension/src/sim/day0_realistic.cpp:313-316` | OK — sem `/ (1−inf)`; `desempregado = alvo×L`, `empregado = L−desempregado`; `service+agri+ind = employed` preservado |
| C1 métrica ON `u_ilo = desempregado/L` | `employment.h:127-136` (`published_ilo_rate`) | OK — os 3 pontos de publicação (`status_city.cpp:132`, `status_nation.cpp:531`, `economy_sim.cpp:4499`) usam o helper; OFF delega a `unemployment_ilo_rate` |
| C2 `s* = u_alvo`; `match = sep(1−s*)/s*` | `employment.h:60-96`; aplicado em `labor.cpp:697-708` | OK — `sep = 0,02` global, `match ∈ [1e-9, 1]`, override explícito vence, nação sem alvo no default |
| C2 coerência com C1-A | `employment.h:60-71` (comentário e fórmula) | Coerente: com `s* = u_alvo`, `sep/(match+sep) = u_alvo`; a métrica ON é a taxa formal. Ver §16 abaixo o limite estrutural |
| C3 EMA/V_posted do seed | `day0_realistic.cpp:478-500, 540-547` | OK — `EMA = jobs_ilo/jpu`, `V_posted = jobs_ilo`, marcador `service_demand_day`; `seed_services_demand` respeita o marcador (`services.cpp:775`) |
| C4 pipeline (9 `no_data`) | `tools/data_pipeline/build_sector_employment.py:426-479` | OK — mesma regra de mediana (`PROXY_MIN_GROUP_N=5`; INX → global), `status=proxy`, `proxy=true`, `coverage.proxy_fill` |
| C4 loader | `definitions_loader.cpp:1340, 1366-1382` | OK — lê `proxy`, publica `proxy_flag`; a linha proxy passa `valid` (soma = 1) e o seed não cai no `continue` |

- **Referências do §15 conferem** com o commit `a6d147b2`: fórmula em
  `day0_realistic.cpp:309-311` e clamp em `:312` (o texto diz "~309/~312");
  `continue` do setor em `:155` ("~150"); `services.cpp:785` do
  `seed_services_demand` é exato.
- O §16 **não cita arquivo:linha**, só identificadores — todos existem e batem
  (conferidos acima). O §16 também não tem números do 90 d.
- O acoplamento C3 × `services_demand` é seguro: `day0_realistic` só é válido
  com `services_demand + informality_endogenous + investment_endogenous`
  (`definitions_loader.cpp:923-935`; combinação inválida desliga a flag e
  emite `push_error`).

## 14. Gating e determinismo

- **OFF intacto.** O gate 10 d OFF reproduzido agora dá `d5365133` (mesmo hash,
  mesmo drift −0,0035024, mesmo pico de comida 0/179). O caminho OFF de
  `published_ilo_rate` é a própria `unemployment_ilo_rate`, bit a bit.
- **RT OFF 31** reexecutado: `7f53cd2e…`/`634fabfe…`, 0 diffs — iguais aos pins
  do §16. **RT ON 31** não foi reexecutado (artefato do pacote já mostra
  `18bf2487…`/`4d12f59f…`, 0 diffs, 46,69 MB, rodado depois do commit).
- **Determinismo da sonda:** a sonda ON 10 d reproduzida é **bit-idêntica** ao
  `ilo_fix_on10.json` do pacote (172/172, global 5,4223%, Δu = 0 por nação).

## 15. Testes — 408/408 e o que os novos casos cobrem

`sim_unit_tests` **408/408** (14.340 asserções), rebuild = no work to do.

| Caso | Cobre o que diz? | Lacuna |
|---|---|---|
| `ESCALA C1` (8 nações) | Sim no nível da fórmula: empregado > 0, `u_formal = alvo`, métrica ON = alvo, OFF = alvo×(1−inf). | Usa a nação de bolso `AAA` (não as linhas de dado); não checa postos de serviço/agro/indústria nem o estoque informal |
| `ESCALA C2` | Só as funções puras: `sep/(match+sep) = s*` e saturação em 0,999. | **Não testa o fio em `labor.cpp`**: aplicação por nação, precedência do override e ramo "sem alvo → default" |
| `ESCALA C3` | Sim para o seed: `ΣEMA×jpu = ΣV_posted = day0_service_jobs_ilo` e marcador = dia. | Não testa o consumo no 1º tick nem que `seed_services_demand` pula de fato |
| C4 | **Não há teste unitário.** | Falta o óbvio: loader aceita `proxy` como `valid`, `proxy_flag` no info, e o seed semeia DMA/KNA/LBY |

Não há teste de regressão dos 13 fora de ±2 p.p. no 90 d — o próprio gate é o
teste; um caso determinístico de 90 d é caro e não é o papel da suíte.

## 16. Resultado 90 d — os 13 fora de ±2 p.p.

| grupo | n | dentro ±2 | ILOsim(pw) | ILOalvo(pw) | viés (p.p.) |
|---|---:|---:|---:|---:|---:|
| LIC | 26 | 19 | 7,01% | 5,78% | +1,22 |
| LMC | 47 | 43 | 5,35% | 4,91% | +0,44 |
| UMC | 45 | 44 | 5,74% | 5,60% | +0,13 |
| HIC | 53 | 52 | 4,92% | 4,81% | +0,12 |
| INX | 1 | 1 | 8,25% | 7,53% | +0,73 |
| **total** | **172** | **159** | **5,57%** | **5,20%** | **+0,37** |

| tag | grupo | erro (p.p.) | sim | alvo |
|---|---|---:|---:|---:|
| LSO | LMC | +4,17 | 22,87% | 18,70% |
| MWI | LIC | +3,74 | 19,15% | 15,41% |
| MOZ | LIC | +3,39 | 10,18% | 6,79% |
| SWZ | LMC | +2,99 | 31,71% | 28,71% |
| SSD | LIC | +2,89 | 15,19% | 12,30% |
| NER | LIC | +2,86 | 3,26% | 0,40% |
| NAM | UMC | +2,85 | 38,04% | 35,19% |
| DJI | LMC | +2,84 | 40,02% | 37,17% |
| UGA | LIC | +2,77 | 10,28% | 7,51% |
| YEM | LIC | +2,57 | 16,04% | 13,47% |
| CZE | HIC | +2,23 | 5,02% | 2,79% |
| BDI | LIC | +2,22 | 3,25% | 1,03% |
| TJK | LMC | +2,00 | 2,08% | 0,08% |

Classificação: **resíduo sistemático de transição, não ruído e não a causa do
§15.** Evidência:

1. **Todas as 13 são "sobre"** (0 sub); no baseline eram 105 sub. O colapso
   uniforme do §15(c) sumiu (`match` por nação funcionou no dia 1: as 13
   partem exatamente do alvo).
2. O viés é **geral e crescente**: 159/172 nações sobem do dia 1 ao 90
   (mediana +0,36 p.p., média +0,59, p90 +1,51); a inclinação é ~constante
   nas janelas 31→61→90 (ex.: LSO +1,32 e +1,33 p.p./30 d) — não é um degrau
   de seed nem ruído.
3. Corr(drift, alvo) = 0,42; corr(drift, crescimento populacional) = 0,36;
   corr(drift, informalidade) = 0,11; corr(drift, subemprego) = −0,32. O
   mecanismo é o pêndulo de matching (a âncora é de **estoque**, como o
   §15.4-C2 já ressalvava), não a informalidade.
4. **Limite estrutural derivável do dado:** com `match ∈ (0,1]` e
   `sep = 0,02`, o menor equilíbrio possível é `sep/(1+sep) = 1,96%`. Três
   dos 13 (NER 0,40%, BDI 1,03%, TJK 0,08%) têm alvo abaixo disso e nunca
   podem fechar ±2 p.p. se o drift positivo continuar. O §15.4-C2 não declara
   esse piso.
5. **LSO e MWI são do conjunto §15(e)** (seed inviável): o C1 curou o seed (10
   d dentro), mas são justamente os dois piores do 90 d — a causa "estoque
   inicial" foi tratada; a de "sustentação" não.
6. A inclinação linear projeta piora além de 90 d; o gate de **365 d** (§11.6,
   mesma banda) provavelmente reprova mais nações e precisa ser rodado antes
   do flip.

Conclusão da classificação: **não é resíduo "aceitável declarado"** (nada foi
declarado no §16, que não rodou o 90 d) e **não é a causa do §15 não
tratada** (o colapso e o seed inviável foram corrigidos). É um resíduo novo,
de transição, com piso estrutural; a condição 2 fica **aberta** até (a)
declaração com tolerância e (b) sonda de fluxo (`posted`, hires/sep) que
explique o drift por nação.

## 17. Comida v2 — 28/179 vs 27/179: a contagem esconde a cauda

Contra o baseline **de mesmos flags** (`escala_h5_on90`, 27/179):

| indicador | h5 (9a9280a9) | pós C1–C4 | Δ |
|---|---:|---:|---:|
| abaixo de 0,975 | 27 | 28 | +1 |
| abaixo de 0,950 | 24 | 25 | +1 |
| abaixo de 0,900 | 20 | 23 | +3 |
| abaixo de 0,800 | 17 | 19 | +2 |
| p10 | 0,806 | 0,678 | −0,128 |
| média | 0,9421 | 0,9346 | −0,0075 |

- **ESP/GBR não "entraram"**: já estavam abaixo no baseline (0,968 / 0,972) e
  praticamente não mudaram (Δ +0,0000 / −0,0004). Quem entrou foi **CIV**
  (1,0000 → 0,9391). A premissa do brief está invertida.
- A contagem é o indicador mais fraco: a cauda esquerda piorou muito em
  magnitude — **TCD 0,901 → 0,438**, **SOM 0,791 → 0,551**, GNQ 0,409 → 0,243,
  HTI 0,954 → 0,842, MNG 0,565 → 0,454; e melhorou em VCT (0,281 → 0,365) e
  SDN (0,375 → 0,407). É redistribuição entre nações, com média pior; a
  divergência aparece tarde (médias dos dias 1/5/10 idênticas, dia 30 difere
  0,0002, e a cauda separa entre 61 e 90 d).
- A comida já é pendência declarada (QA §9: 27/179 vs gate 0/179). O pacote
  **não** a piora por construção, mas o mascaramento da cauda precisa ser
  declarado e o TCD investigado pelo dono da comida.

## 18. Doutrina

- **Sem flip de default:** `rework.json` mantém `day0_realistic=false` e
  `services_demand=false`; nenhum commit toca `project.godot` nem
  `rework.json`. Flags off não mudam o OFF (gate `d5365133`).
- **Sem número calibrado:** C1 usa o alvo ILOSTAT; C2 usa `sep` global e o
  alvo; C3 usa `jobs_per_unit`/pesos do setor; C4 usa a mediana declarada
  (conferi os 9 valores contra a regra: batem exatamente, inclusive SAH no
  global). As únicas constantes novas são guardas de borda (`0,999` e `1e-9`).
- **`docs/economy_ai/decisions.json`:** os commits não o tocam. O worktree o
  traz **modificado desde 15:24** (antes do pacote; efeito de run de gate) —
  não pertence ao pacote e não pode entrar em commit (`git add -A` é
  armadilha).
- **Trailers:** os dois commits têm exatamente `Co-Authored-By: Claude Fable 5
  <noreply@anthropic.com>` e `Claude-Session:
  https://claude.ai/code/session_015K1t1hkbGLS1SJrL54f2Jm`. Cosmético: o
  subject de `2d820c6f` traz **BOM (U+FEFF)**, padrão que já vinha de
  `b7555afc`.
- **Metadado de cobertura:** `sector_employment_2026.json` agora tem
  `nations_with_data=179`/`nations_no_data=0` (com `nations_observed=170`) e
  `_sources.json` `coverage: 179`. O validador
  (`validate_data_pipeline.py:330`) só checa a identidade — proxy passou a
  contar como dado. `coverage.proxy_fill` preserva a verdade; o rótulo devia
  dizer "179 (170 observados + 9 proxy)".

## 19. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Alta** | 90 d não fecha a condição 2: 13/172 fora de ±2 p.p., todas positivas, drift sistemático e linear; não declarado no §16 | §16 aqui; `ilo_fix_on90_raw.json` d1/31/61/90 |
| **Alta** | Piso estrutural `match ≤ 1` → mínimo 1,96%: alvos abaixo disso (NER/TJK/BDI) não têm como fechar ±2 p.p. com drift; o §15.4-C2 não declara | `employment.h:82-88`; tabela §16 |
| **Média** | Comida: contagem 28/27 esconde a cauda (p10 0,806→0,678; TCD 0,901→0,438; SOM 0,791→0,551) | `food_gate_v2` dos dois brutos |
| **Média** | Lacunas de teste: C4 sem teste; C2 sem teste do fio em `labor.cpp`/override/default; C3 só o seed | §15 acima |
| **Baixa** | Baseline do artefato do 90 d hardcoded em 50/172 e 2,597% (teórico) vs medido com os mesmos flags 51/172 e 2,653% | `ilo_fix_post90.py:105-111` e recomputo §12 |
| **Baixa** | Cobertura de dados passou a contar 9 proxies como "com dado" (`179/0`; `_sources coverage: 179`) | arquivos e validador |
| **Baixa (cosmético)** | BOM no subject de `2d820c6f` | `git show` |
| **Info** | `decisions.json` modificado no worktree (15:24, pré-existente) | `git status` |

## Anexo C — Comandos e artefatos desta seção

| # | Comando (resumo) | Artefato |
|---|---|---|
| 1 | `cmake --build gdextension/build-unit-tests --target sim_unit_tests` + exe | `gdextension/build-unit-tests/sim_unit_tests.exe` |
| 2 | `run_locked.ps1 -Script res://tools/c1_world_ai_365.gd` (args `--days=10 --r5-diag`) | `G:/opengs_tmp/r6/qa_ilo_off10.{args,json,out,err}` |
| 3 | `run_locked.ps1 -Script res://tools/economy_save_load_roundtrip_test.gd` (args `--days=31 --save-at=30 --tag=qa_ilo_rt_off31`) | `G:/opengs_tmp/r6/qa_ilo_rt_off31.*` |
| 4 | `run_locked.ps1 -Script res://tools/day0_probe_test.gd` (args `--days=10 --nations=all`) | `G:/opengs_tmp/r6/qa_ilo_on10.{args,json,out,err}` |
| 5 | `python ilo_fix_post.py qa_ilo_on10_raw.json qa_ilo_on10.json` | `G:/opengs_tmp/r6/qa_ilo_on10.json` |
| 6 | `python qa_ilo_compare.py` (baselines + food diff, só leitura) | `G:/opengs_tmp/r6/qa_ilo_compare.py` |

> Nenhum comando destrutivo de Git; nenhum merge/push/stash/reset. Run sob o
> lock global `G:/opengs_tmp/opengs_godot_test.lock`; guarda de 6 GB nunca
> mordeu (picos 0,72 / 0,82 / 1,13 GB).
