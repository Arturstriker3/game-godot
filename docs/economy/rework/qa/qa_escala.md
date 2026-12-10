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

---

# QA independente — Seção 3: pacote da rodada (15.6-A, 15.7, re-âncora e G1)

- Worktree/branch: `G:/projetos/opengs-wt-r6`, `rework/r6-trabalho`, HEAD
  `d05a1fa2`.
- Pacote avaliado: C3 `0f889eeb`+`62574bd3`; `children` `02dd95ce`+`29b5e740`;
  15.7 C-MATCH-TIME `73e90470`+`d535f307`+`d05a1fa2`; re-âncora `957dc041`+
  `1319dd75`; G1 `6aa6cd52`; diagnósticos `fb4e7088`/`5da9aa45`/`977bdf63`.
- Data: 2026-12-06. Autor do QA: qa-docs (DeepSeek Flash).
- Testes rodados por mim, sob o lock; nenhum arquivo de jogo alterado
  (a sonda de comida acrescentou um dump só-leitura a
  `tools/c1_world_ai_365.gd`, revertido ao original depois — SHA
  `2466edf8…` conferido).

## 20. Veredito

**Aprovado com ressalvas.** O que o pacote promete está no código e nos gates:
suíte **420/420**, OFF **bit a bit** (`d5365133`, `7f53cd2e`/`634fabfe`), 90 d
com **170/172** (`a21c3044`), re-âncora fiel ao §13.10 e G1 **idempotente**
(dois builds byte-idênticos ao commitado). As ressalvas são de contrato e de
declaração, não de mecanismo: (1) o decremento de `open_slot` em
`employment.h:522` não acompanhou a troca de base da 15.7 (o `min(m·U,v)` vale
por escolaridade×slot, não por slot/dia); (2) o piso estrutural de **1,96%**
(`match_mês ≤ 1`) não está declarado e é o único motivo da falha do TJK;
(3) CZE (alvo 2,785%, simulado 5,018%) **não é piso** e precisa diagnóstico
próprio; (4) a comida de ESP/GBR/CUB é artefato de financiamento/estoque na
sonda, não fome — falta declarar no §15.7.5.

## 21. O que foi reproduzido (não só lido)

| # | Comando | Saída | Exit |
|---|---|---|---:|
| 1 | `sim_unit_tests.exe` (rebuild `ninja`: no work to do) | **420 casos / 15.014 asserções, 0 falhas** | 0 |
| 2 | gate 10 d OFF sem flags (`c1_world_ai_365.gd --days=10 --r5-diag`) | `trajectory=d5365133`, drift −0,003502, comida 0/179, 0/0/0 | 0 |
| 3 | RT OFF 31 (`economy_save_load_roundtrip_test.gd --days=31 --save-at=30`) | save `7f53cd2e…`, status `634fabfe…`, 0 diffs | 0 |
| 4 | RT ON 2 d (flags do laboratório + `--r5-diag`) | save `a61d4231…`, status `223c3a88…`, 0 diffs | 0 |
| 4b | RT ON 2 d **com `--basket-reanchor=1`** (re-âncora no HEAD) | save `95ecd51a…`, status `fa587fa0…`, 0 diffs (pin novo; o `00252b6e…` do pacote é pré-15.7) | 0 |
| 5 | recomputo do 90 d a partir de `vflow_on90_raw.json` | **170/172**, `a21c3044…`, global 5,4829% vs 5,2009% (+0,282 p.p.), drift −0,002973, 0/0/0, comida 27/179 | — |
| 6 | G1: `build_goods_production.py` 2× para arquivo temporário | `sha256(json)=7d9617db…` nos dois = o do commit | 0 |
| 7 | `validate_data_pipeline.py --dataset=sector_employment_2026` | FALHA: 9 nações em `nations` **e** `no_data` (pré-existente) | 1 |
| 8 | `validate_data_pipeline.py --dataset=goods_production_2026` | ok (179/179) | 0 |

## 22. Código × desenho

| Item | Onde | Veredito |
|---|---|---|
| C-MATCH-TIME `V_eff = v/match_dia` | `employment.h:108-113`; `labor.cpp:725-738` | OK na álgebra por (escolaridade, slot): `match×min(U, v/match)=min(match×U, v)`. Ressalva no decremento (abaixo) |
| C-KNIFE piso `v0 = σ_dia(1−s*)L0` | `labor.cpp:746-764`; seed `day0_realistic.cpp:484-493` | OK — `E0 = (1−s*)L` é fixado em `day0_realistic.h:139-143` e o seed publica `v0 = E0·sep_dia`; `constrained`/`u* implícito` só com `day0_realistic`+`day0_seeded` |
| Re-âncora §13.10 (`C=F/t`, `B` residual, water-filling) | `services_demand.h` (`basket_anchor`, `water_fill`); `consumption.cpp:1373-1460` | OK — guardas do §13.10.3, `B` como valor, quantidade = `G/custo`, carência `basket_shortfall_budget`/`_offer` separadas |
| Conservação (dinheiro não nasce) | `consumption.cpp:251-289` (debita `budget`/crédito ao vendedor, `firm_receive`) | OK — gate ON publica `balanço: financeiro=0,000011` e `invariant_violations=0`; 90 d drift −0,002973 |
| `kNeedPerCapita` intocado | `sim_constants.h:564` | OK — nenhum commit do pacote o toca; a re-âncora só muda alvos de valor |
| Decremento de `open_slot` | `employment.h:522` | **Inconsistência de unidade**: com `open_slot` em fluxo-equivalente (`v/m`), o correto é `-= take`; `-= hired` (=`m·take`) deixa ~29/30 da capacidade do slot e permite cada slot servir até 3 escolaridades (≈3×`v` no dia, capado por `m·U`). Não invalida o OFF nem os gates; o teste `ESCALA 15.7` cobre só um nível |
| Reserva de subemprego | `labor.cpp:765-773` | Observação: `reserved_today` (pessoas) é subtraído de `v/m` (estoque-equivalente); o efeito é limitado por `reservation ≤ vacancy[level]`, mas a base é mista — merece teste próprio |

## 23. Resultado 90 d — 170/172, CZE/TJK e o piso ~2%

| grupo | n | dentro ±2 | ILOsim(pw) | ILOalvo(pw) | viés (p.p.) |
|---|---:|---:|---:|---:|---:|
| LIC | 26 | 26 | 6,23% | 5,78% | +0,44 |
| LMC | 47 | 46 | 5,32% | 4,91% | +0,41 |
| UMC | 45 | 45 | 5,74% | 5,60% | +0,13 |
| HIC | 53 | 52 | 4,92% | 4,81% | +0,12 |
| INX | 1 | 1 | 8,23% | 7,53% | +0,70 |
| **total** | **172** | **170** | **5,48%** | **5,20%** | **+0,28** |

Fora da banda: **CZE** (HIC) 5,018% vs 2,785% (+2,233 p.p.) e **TJK** (LMC)
2,084% vs 0,081% (+2,003 p.p., 0,003 acima do limite). Contra o braço anterior
(`c3fix_on90`, 152/172) a 15.7 recuperou 18 nações; CZE e TJK **não se
moveram** (Δ = 5,7e-7 e 2e-14 em fração) — estão fora do caminho corrigido
(contratação limitada pela oferta `m·U`, não por `v`).

**Piso estrutural.** Com `match_mês ≤ 1` (um match por trabalhador por dia) e
`sep = 0,02/mês`, o menor equilíbrio possível é `sep/(1+sep) = 1,9608%`. A
sonda ON 10 d publica exatamente `u* implícito = 0,019607843` para
TJK/NER/QAT/THA/SLB (`match = 1`); no 90 d eles param em 2,042–2,084%. Logo:

- **TJK**: o alvo (0,081%) está abaixo do piso por construção; não há como
  fechar ±2 p.p. sem violar a física do passo diário. **Resíduo estrutural**,
  não defeito do pacote.
- **CZE**: alvo 2,785% **acima** do piso e o dia 10 já estava no alvo
  (2,765%); a deriva até 5,018% no 90 d é **resíduo próprio**, precisa
  diagnóstico (hipótese: mismatch por escolaridade na cascata
  `open_slot`/`unemployed_by_edu`, possivelmente agravado pelo item 522).
- O piso é risco para o gate de 365 d **apenas** nas nações com alvo baixo
  (o erro é `piso − alvo`, constante); a recomendação é declarar o piso e
  avaliar o gate como `max(±2 p.p., piso)` nessas nações, sem calibrar.

## 24. G1 — pipeline do dia-0 da indústria de bens

| Verificação | Resultado |
|---|---|
| SHA do JSON | `7d9617db09675d…` = `coverage.sha256_json` do próprio arquivo |
| Idempotência | 2 builds em arquivos temporários, **byte-idênticos ao commitado** |
| `--check` | reproduz cobertura e os 6 pins das fontes (WDI `360e41b0`, STAN `9a6ad8d0`, WIOD `8cf5ed3d`, BACI `fbbc0e42`, EXPORTS `de20dcf3`, UNIT `0f3a6b0e`) |
| Cobertura | ok=28, stale=12, **proxy=139**, no_data=0 (179/179); `by_method`: nível WDI 166 + mediana de grupo 13; mix STAN 37/WIOD 11/global 76/grupo 55 |
| Proxies declarados | 3 categorias 100% proxy (`luxury_furniture`, `premium_spirits`, `drone`) + 139 por nação; `status`/`method`/`proxy_reason` por linha |
| Top-5 plausível | carro CHN 1,26T/DEU 436B/JPN 320B; roupa CHN 740B/IND 128B/TUR 82B; celular CHN 709B/USA 199B; joia IND 168B; remédio CHN 316B/USA 220B/IRL 161B |
| Âncora | MVA WDI 1,593e13; VA mapeado 3,637e12 (22,6% do MVA); output/VA 3,838 — declarado como relatório, não sobrescreve |
| Validador | `sector_employment_2026` FALHA por 9 nações em `nations` **e** `no_data` — **pré-existente** (proxy C4 `2d820c6f`; o check já existia no validador pai). `goods_production_2026` ok. Item aberto, fora do pacote |

## 25. Comida — ESP/GBR/CUB (sonda de 90 d)

Sonda: mesmo mundo/args do `vflow_on90` + `--food-detail=ESP,GBR,CUB`, só
leitura; `trajectory=a21c3044` **idêntico** ao gate (o dump não perturbou).
No dia 90: ESP 0,9552, GBR **1,0000**, CUB 0,9441; o gate (média dias 2–90)
registra 0,9683 / 0,9715 / 0,9449.

| Nação | Leitura | Classificação |
|---|---|---|
| ESP | 9 cidades, need 5.230 t-eq, consumed 4.996; **só a batata** comprada abaixo do desejo (1.575,6 t de 2.511,9 t; estoque de fim de dia 138.304 t) — a perda 234 t-eq fecha 100% do déficit | **(iii) financiamento**: orçamento de comida abaixo do plano; a batata (24,15 XGS/t, fator 0,25 → 96,6 XGS/t-eq vs trigo 26,3) é a primeira cortada pela ordem custo/caloria de `basket_split` |
| CUB | 2 cidades; 4 dos 5 produtos com estoque/desejo zero; só soja disponível, 589,2 t de 624,1 t (fator 1,3 → 766 de 811 t-eq); gasto 16,1k vs custo da necessidade ~22,7k | **(i) stock-out** de 4 produtos + **(iii)** no único disponível; oferta/importação, não preço |
| GBR | 11 cidades; dia 90 **fechado** (need = consumed = 10.298 t-eq, estoque alto) | O déficit do gate é de **outros dias** (hipótese (i) stock-out/chegada de importação); não é preço (elasticidade 0,10 e preços abaixo da base) nem fome |

Conclusão: o portão mede **toneladas-equivalentes disponíveis na prateleira e
pagas**, não fome — como o §15.7.5 já previa. O que falta é declarar a
classificação por nação e não tratar o número como fome.

## 26. Doutrina

- **Sem flip:** `rework.json` com `day0_realistic=false`, `basket_reanchor=
  false`, `services_demand=false` e `food_price_anchor.enabled=false`
  (`basket_split=true` é flip anterior, R6a). Nenhum commit toca
  `project.godot`.
- **Sem número calibrado:** os únicos literais novos nos diffs de código são
  guardas (`1e-9`, `1e-12`); `t`/`σ`/`F`/aluguel vêm do dado e do modelo.
- **`decisions.json`:** nenhum dos 13 commits o toca; o worktree o traz
  modificado **antes** desta QA (backup e SHA registrados) — não entrou em
  commit.
- **Trailers:** 13/13 com exatamente 1× `Co-Authored-By: Claude Fable 5
  <noreply@anthropic.com>` e 1× `Claude-Session:
  https://claude.ai/code/session_015K1t1hkbGLS1SJrL54f2Jm`.
- **§§:** §13.10.8, §15.6-A, §15.7 (incl. 15.7.7) e §17 existem e batem com o
  código; `GAME_STATE.md` registra as duas linhas novas.

## 27. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Alta** | `employment.h:522` decrementa `open_slot` (fluxo-equivalente `v/m`) por `hired` (=`m·take`) em vez de `take`: cada slot pode servir até 3 escolaridades no mesmo dia (≈3×`v`, capado por `m·U`); o `min(m·U,v)` do §15.7.4 vale por (escolaridade, slot), não por slot/dia | `employment.h:512-524`; teste 15.7 cobre um nível |
| **Alta** | Piso estrutural 1,96% (`match_mês ≤ 1`) não declarado; TJK falha por 0,003 p.p. e NER/QAT/THA/SLB param nele | `employment.h:82-88`; `u* implícito=1/51` na sonda 10 d |
| **Alta** | CZE (alvo 2,785%, simulado 5,018%, +2,233 p.p.) é resíduo próprio, não piso, e não tem diagnóstico | 90 d `a21c3044`; dia 10 em 2,765% |
| **Média** | Comida ESP/GBR/CUB: artefato de financiamento/estoque (sonda); falta declarar no §15.7.5 e não tratar como fome | §25 acima |
| **Média** | Reserva de subemprego subtrai estoque (pessoas) de `v/m` (fluxo-equivalente) em `labor.cpp:765-773` | código; efeito limitado, sem teste |
| **Baixa** | Validador falha em `sector_employment_2026` (9 nações em `nations`+`no_data`) — pré-existente do C4, fora do pacote | `qa3_validator_sector.out`; `2d820c6f` |
| **Baixa** | `sim_unit_tests.exe` roda com cwd = raiz do projeto; fora dela dá access violation (robustez do runner, não do teste) | reproduzido |
| **Info** | `decisions.json` modificado no worktree (pré-existente; backup/SHA em `G:/opengs_tmp/r6/qa3_decisions_before.json`) | `git status` |

## Anexo D — Comandos e artefatos desta seção

| # | Comando (resumo) | Artefato |
|---|---|---|
| 1 | `ninja -C build-unit-tests sim_unit_tests` + exe | `qa3_unit_tests.log` |
| 2 | `run_locked.ps1` gate 10 d OFF | `qa3_off10.{args,json,out,err}` |
| 3 | `run_locked.ps1` RT OFF 31 / RT ON 2 d | `qa3_rt_off31.*`, `qa3_rt_on2d.*` |
| 4 | `run_locked.ps1` gate 90 d + `--food-detail=ESP,GBR,CUB` | `qa3_food90.{args,out,err}`, `qa3_food90_raw.json` |
| 5 | `build_goods_production.py` 2× (cópias com `OUT_JSON` temporário) | `qa3_goods_build1/2.json`, `qa3_goods_check1.out` |
| 6 | `validate_data_pipeline.py --dataset=…` | `qa3_validator_sector.out` |

> Run sob o lock global; guarda de 6 GB não mordeu (picos < 1,2 GB). Nenhum
> comando destrutivo de Git; nenhum merge/push/stash/reset/checkout --; a única
> alteração em `tools/` foi o dump de QA, revertido ao original.

# QA independente — Seção 4: pacote indústria de bens (G1–G6 do §17)

- Worktree: `G:/projetos/opengs-wt-r6`
- Branch: `rework/r6-trabalho`
- HEAD avaliado: `5549d83c` (commits G1 `6aa6cd52`; G2 `fba17059`+`a6bc9bca`+`089362e9`; G4/G5 `f0b4cdf7`+`45508b46`+`f4414298`; G3/G6 `dc4ab79d`+`5549d83c`)
- Data: 2026-12-06
- Autor do QA: qa-docs (DeepSeek Flash)
- Escopo: pacote indústria de bens (G1–G6 do §17). **Os gates de 10 d OFF, RT OFF 31 e RT ON 2 d foram re-executados**; a sonda de 10 d ON foi reanalisada do artefato do pacote; o 90 d não existe. Runs sob `G:/opengs_tmp/r6/run_locked.ps1` (lock global, guarda 6 GB) e com temporários só em `G:/opengs_tmp/r6/`. Nenhum flip, nenhum commit de código; o único arquivo do repo alterado por este QA é este relatório.

## 28. Veredito

**Aprovado com ressalvas.** Mecanismo, determinismo, testes e conservação passam (438/438; OFF 10 d `d5365133`; RT OFF `7f53cd2e`/`634fabfe`; RT ON 2 d `5adcbfe8`/`7b814a0c`; `money_total`/BoP fechados). **Flip não recomendado** neste HEAD: o seed não é fiel ao “quem produz” do dado (a alocação por nação usa `B_n`, não o share nacional) e usa o mix de produção no lugar do split ICP que o §17.2.1 exige — mesmo com o G5 já entregue. Somam-se o `strategic=true` em todos os prédios semeados, o `cap_16` ausente e o custo de tick/objetos acima do previsto no §17.5. Nada disso é corrigido neste QA.

| Item | Veredito | Resumo |
|---|---|---|
| 1. Suíte + gates de equivalência | Aprovado | 438/438, 21.188 asserções, exit 0; os três gates reproduzem os pins |
| 2. Código × §17 | **Ressalva alta** | seed por valor correto no total; alocação por nação e mix de categoria divergem do §17.1/§17.2.1 |
| 3. Resultados 10 d | Aprovado com ressalva | 16/16 com produção; `clothes` 3.163,5 ≥ 3.088,5; razões usam alvo do dia 10 (34,87 M), não o do seed (15,99 M) |
| 4. 90 d | **Não executado** | `goods_combo_on90` não existe; nenhum processo rodando; fica para o QA do flip |
| 5. Doutrina | Aprovado com ressalva | flags OFF; `decisions.json` intocado; 9/9 trailers; desvios de doc listados no §33 |

## 29. O que foi reproduzido (não só lido)

| # | Comando (resumo) | Resultado | Artefato |
|---|---|---|---|
| 1 | `ninja -C G:/opengs_tmp/r6/build-unit-tests sim_unit_tests` + `sim_unit_tests.exe` (cwd = raiz) | build exit 0; **438/438 casos, 21.188/21.188 asserções, exit 0** | `qa4_build_unit.log`, `qa4_unit_tests.log`, `qa4_unit.status` |
| 2 | `run_locked.ps1` `c1_world_ai_365.gd --days=10 --r5-diag` | `trajectory=d5365133`, drift `-0.003502`, 0 falências/0 violações/0 travados, exit 0, pico 1,13 GB, `wall_s=21,384` | `qa4_off10.{args,json,out,err,out.guard.log}` |
| 3 | `run_locked.ps1` `economy_save_load_roundtrip_test.gd --days=31 --save-at=30` | save `7f53cd2e…`, status `634fabfe…`, `load diff: nenhum`, 0 diffs, 43.651.875 B, exit 0, pico 0,74 GB | `qa4_rt_off31.*` |
| 4 | `run_locked.ps1` RT ON 2 d (combo completo; args no arquivo) | straight e split com save `5adcbfe8…`, status `7b814a0c…`, `load diff: nenhum`, 0 diffs, 101.478.393 B (96,78 MiB), 40.469 plantas, exit 0 | `qa4_rt_on2d.*` |
| 5 | 10 d ON (`goods_chain_on10.json`, já do pacote) reanalisado | cap/alvo 26,97%; out/alvo 11,84%; 16/16; `clothes` 3.163,5/3.088,5 t/d | `qa4_chain_metrics.txt` (script `qa4_analyze.ps1`) |
| 6 | Comparação profunda `qa4_off10.json` × `t45_off10.json` | **única diferença: `wall_s`** (21,384 vs 21,367 s); estado idêntico | `qa4_diff.js` |
| 7 | Conferência de dado/COICOP/commits | shares fecham, SHA confere, 9/9 trailers | `qa4_fidelity.txt`, `qa4_fidelity.ps1` |

Observação de honestidade: o “byte-idêntico” do OFF é **de estado**, não de arquivo — o JSON difere só no campo `wall_s`; o digest `d5365133` é igual.

## 30. Código × §17

### 30.1 G1 — dado

- `goods_production_2026.json`: 16 categorias, 179 nações, `world_output_usd` 13,9586 T; SHA-256 `7d9617db…` confere com `goods_data_coverage.json`; **6 fontes com SHA** no próprio JSON (WDI, OECD STAN 2025, WIOD 2016, BACI HS22 2022/derivado).
- Shares por categoria somam 1 ± 4e−9; nenhum negativo; `luxury_furniture`/`premium_spirits` com `unit_value_p90`/flags; `drone` proxy declarado. `anchor_check` só relata (VA mapeado 3,6367 T = 22,6% da MVA WDI; output/VA implícito 3,84).
- **Cobertura real:** por categoria das 13 com dado, **28 `ok` + 12 `stale` + 139 `proxy`**; as 3 de luxo/`drone` são 179 `proxy`. Ou seja, 78% das nações são mediana de grupo de renda. É declarado, mas não aparece no bloco de status do §17 e enfraquece a leitura de “quem produz”.
- Forma: as fontes estão no JSON; o `_sources.json` do repo não registra `goods_production_2026` (registra outros datasets). Divergência de forma com o §17.1.5, sem perda de pin.

### 30.2 Seed por valor — o ponto que mais pesa

O total mundial está certo, mas **a distribuição por nação não usa o dado**. Em `gdextension/src/sim/goods_seed.cpp:269-277`:

```cpp
target.target_units = value->second * share / price;  // value = B_n; share = share GLOBAL da categoria
target.seed_units   = target.target_units * fraction;
```

`target.share` (o share do país no dado) só entra em ε (`:294-299`), na cobertura (`:375`) e em `tail_share` (`:433`); **nunca multiplica a capacidade**. Resultado: toda nação com `B_n > 0` semeia todas as 16 categorias, inclusive quem não produz. Exemplos da sonda de 10 d:

| Categoria | País | share no dado | capacidade semeada |
|---|---|---:|---:|
| gasoline | BRA | 0,000% | 33,2 t/d |
| gasoline | NGA | 0,090% | 427,8 t/d |
| gasoline | CHN | 33,2% | 7.081,1 t/d |
| clothes | CHN | 55,1% | 2.202,1 t/d |
| clothes | USA | 0,499% | 1.347,3 t/d |

A capacidade segue `B_n` (consumo), não o share de produção: NGA tem 0,09% do dado e recebe 6,0% da capacidade de gasolina da CHN (que tem 33,2% do dado). Isso contradiz o §17.1 (“quem produz o quê”) e a checagem pedida.

### 30.3 Mix de categoria — produção × ICP

O mesmo bloco usa `share = category.world_value_usd / total_world_value` (mix de **produção**) para o alvo do seed. O §17.2.1 manda usar `share_ICP(c)`; o comentário `:253-254` admite “proxy declarado até o G5”, mas o G5 já existe (`goods_consumption_shares.json`) e o seed não o consome. A demanda usa ICP (`consumption.cpp:1564-1604`), então oferta e demanda têm mixes diferentes:

| Categoria | share produção (seed) | share ICP EUA (demanda) | Leitura |
|---|---:|---:|---|
| car | 25,63% | 5,69% | seed superdimensiona ~4,5× |
| gasoline | 19,04% | 7,10% | ~2,7× |
| medicine | 10,80% | 25,04% | ~0,43× |
| jewelry | 2,49% | 23,12% | ~0,11× |
| computer | 7,18% | 14,20% | ~0,51× |

Isso explica parte do desequilíbrio de 10 d: gasolina com 33.756 t/d de capacidade e 4.558 t/d vendidos; joia com 2,5 t/d de capacidade e 393 t/d de desejo. Ou o seed passa a usar ICP, ou o desvio é declarado como regra econômica (produção ≠ consumo) — hoje o doc diz uma coisa e o código faz outra.

### 30.4 Icônicas (54) e cauda

- `X_c = 1 − ε_c` com `kPlantMinCapacity = 300 t/d` (`goods_seed.h:27`), como no desenho. ε é a soma dos shares cujo alvo nacional não paga 300 t/d (`goods_seed.cpp:290-299`). Em 9/16 categorias o topo não paga 300 t/d aos preços correntes, então **não há icônica** (`coverage=0`); as 54 saem das 7 restantes. É fiel à regra; a estimativa “300–1.500” do §17.2.2 supunha 16 categorias × 15–40 países e não se confirma. **Não é corte de memória.**
- Cauda: `Building` com `aggregate_count` (não o `GoodsAggregate` do §17.2.3); `count = ceil(capacity/3000)`. A equivalência de somas é testada (`test_goods_seed.cpp`: “cauda agregada preserva as somas e a contagem”) e passa. Mas o número real de agregados é **39.330** na sonda (39.599 no RT) contra ≤13.584 do §17.5; a tabela de memória subestima objetos e save (ver §32).

### 30.5 Teto ILO, W e cadeia

- **Teto ILO:** o código usa `city.day0_industry_jobs_ilo − jobs existentes` (`goods_seed.cpp:527-529`) e corta capacidade/jobs/count por fator, publicando `shortfall_jobs`. Na sonda de 10 d `shortfall_jobs=0` (não bindou) e o teste cobre o corte. **`cap_16` não existe**: `git grep cap_16` não retorna nada; o §17.2.4 (cadeia I ≥ MFG ≥ 16, `share_manufatura_do_IND`, `labor_productivity_gap`) não está implementado. O gate “jobs ≤ cap_16” não pode ser provado; o que se prova é `jobs ≤ cap_IND`.
- **W = 10 d:** `stock_days = max(kDay0GateDays=10, clamp(inventory_cover_days=3, 1, 30))` (`goods_seed.cpp:566-567`); o teste “W nunca cai abaixo do gate de 10 d” passa. É janela de gate derivada do §17.6, não parâmetro econômico calibrado.
- **BOM/fechadura transitiva:** recursão com profundidade 12, subtrai capacidade existente, registra o pai depois das fontes e cria linhas `Stock` com capacidade 0 para todos os insumos das linhas (finais e intermediárias). Testes de BOM e “produção > 0 no dia 1 nas 16 categorias” passam. Ponto fino: o seed usa `first_recipe` enquanto a produção escolhe a receita mais barata do dia — pode subestimar insumo de uma receita alternativa; sem efeito medido no 10 d.

### 30.6 Comprador COICOP e conservação

- `goods_consumption_shares.json`: 177 nações; soma por nação entre 0,999999996 e 1,000000003 (0 fora de 1±1e−6); loader normaliza e rejeita lixo (`definitions_loader.cpp:1949-2009`); `consume_goods_value` limita por desejo, orçamento e estoque e credita `city.firm_receive(paid)` (`consumption.cpp:2292-2343`). `goods_demand_prev` é persistido (`consumption.cpp:1880-1900`; `save_state.cpp:505-513/1570-1576`), e o comprador família do `trade_goods` só age com demanda financiada de ontem (`trade.cpp:1281-1297`), sem fantasma.
- Fluxo: firma → governo → poupança; vendedor recebe FOB, frota o frete, governo a tarifa (`trade.cpp:1591-1675`). A família **também** paga a importação pela poupança e depois compra no varejo; o dinheiro fecha, mas é transferência de riqueza família→firma sem claim. É o precedente da comida; caracterizar no 90 d (não é criação de dinheiro).
- **Conservação RT ON 2 d:** `money_total` = `balance.money_total` = 6.523.551.982,90; `balance.ok=true`; `cash_residual` 5,7e−6; `financial_sum` 0; `invariant_violations=[]`; `bank_money_delta_total=0`. BoP: `closed_day=2`, `unclosed=false`, `violations=0`, `nation_violations=0`, `identity_residual=−2,4e−8`, `max_abs_residual=3,2e−8`. Reproduz exatamente o bloco G3/G6 do §17.

## 31. Resultados 10 d e a leitura do alvo

Fonte: `G:/opengs_tmp/r6/goods_chain_on10.json` (179 nações), script `qa4_analyze.ps1`.

| Medida | Valor |
|---|---:|
| Capacidade (valor) | 9.406.009 |
| Produção realizada (valor) | 4.127.603 |
| Alvo de bens (`basket_goods_target`, dia 10) | 34.873.819 |
| Realizado da cesta | 3.624.923 |
| capacidade / alvo | **26,97%** |
| produção / alvo | **11,84%** |
| `shortfall` total | 31.248.896 |
| `shortfall_offer` | 9.556.892 |
| `shortfall_budget` | 21.692.004 |
| Seed: alvo / semente | 15.987.059 / 9.595.807 (60,0%) |
| Icônicas / firmas | 54 / 39.330 |
| `icon_capacity` / `aggregate_capacity` | 41.116,6 / 107.191,6 t/d |
| `icon_capped_share` / `shortfall_land` / `shortfall_jobs` | 3,76% / 0 / 0 |
| Categorias com produção > 0 | **16/16** (15/16 ≥ 1 t/d; `drone` 0,028 t/d) |
| `clothes` produção / venda | **3.163,5 / 3.088,5 t/d** (produção ≥ venda) |

**Ressalva de denominador.** O alvo do seed é o `B_n` do dia 0 (15,99 M); o alvo usado nas razões é o `basket_goods_target` do dia 10 (34,87 M), que é **2,18×** o do seed. Contra o alvo do seed, a capacidade é **58,8%** e a produção **25,8%** — não 26,97%/11,84%. A comparação G4→G3 (0,56%→11,84%) é válida porque as duas usam o mesmo alvo do dia 10; já o “capacidade caiu de 38,8% para 26,97%” é, em boa parte, preço/valor e crescimento do alvo, não perda de capacidade. O doc precisa publicar as duas bases.

**Clothes e margem.** `clothes` deixou de ser 1,5e−16: produz 3.163,5 t/d e vende 3.088,5 t/d de verdade (16/16 com produção). A diferença produção/capacidade (4.127.603/9.406.009 = **43,9%**) não é só margem: `kProductionMarginFloor = 0,25` (`sim_constants.h:878-879`) é um piso de produção para prejuízo profundo, e o próprio `goods_chain` mede mistura de margem + trabalho + energia + insumo. **O `kProductionMarginFloor` é pré-existente**: nasceu em `81344d01` (D-092, 2026-11-18) e `6dcb5e0b` (F0, 2026-11-23), ambos ancestrais do HEAD; não foi introduzido por G1–G6. Caracterizar no 90 d; não recalibrar.

## 32. Memória, tick e projeção 90/365 d

| Run (10 d salvo indicação) | Pico (guard) | `wall_s` interno | Observação |
|---|---:|---:|---|
| OFF 10 d | 1,13 GB | 21,4 | caminho OFF |
| ON sem goods (`reancora_control_on10`) | 0,72 GB | 62,1 | controle |
| ON com goods (`goods_chain_on10`) | **0,85 GB** | **111,9** | +0,13 GB e **+80%** de tick vs controle |
| 90 d pré-goods (`vflow_on90_raw`) | 1,92 GB | — | referência de dias |
| RT ON 2 d | 0,67 GB (parent) | — | 101.478.393 B de save; **40.469 plantas**, 39.599 agregados |

- O guard só mede o processo que ele iniciou. No RT, o filho `--phase=split` foi amostrado por `Get-Process` em **~1,83–1,94 GB** durante o load do save de 99 MB, sem o guard ver; a fase straight/split ainda terminou com 0 diffs. Ou seja, os “picos de RT” históricos (0,69/0,77 GB) são do processo pai, não do filho, e subestimam o load.
- **Projeção:** 90 d ≈ **2,0–2,2 GB** (1,92 do 90 d pré-goods + delta fixo de ~0,13 GB do seed); 365 d em regime ≈ **2,7–3,6 GB** (save de 365 d pré-goods ~289 MB em `fb2_on365.json`; com goods ~350 MB; RT do §17 prevê ≤3,5 GB). **O orçamento de 4–6 GB segura o regime estacionário**, mas o load de 365 d é o risco: 1,83–1,94 GB para 101 MB, linear, daria ~6,3–6,7 GB para ~350 MB — acima do guard de 6 GB, e o mundo de 365 d também é maior que o de 2 d. Recomendo teste de load de 365 d e/ou loader em streaming antes do flip.
- O custo de objetos é o ponto fora do §17.5: **39.330–39.599 agregados e 40.469 plantas** (não ≤13.584 + 1.500), save de 101,5 MB no dia 2 vs 43,65 MB do RT OFF 31 (delta ~+58 MB, não +7 MB). O tick de 10 d subiu **+80%** vs controle (111,9 vs 62,1 s), longe do gate “tick +≤5%” do §17.6; nenhum artefato do pacote publica essa medida.

## 33. Doutrina

- **Flags OFF:** `world_state.h:1717` (`day0_goods=false`), `economy.gd:268` lê `rework.day0_goods` default `false`; `project.godot` não tem `day0_goods`/`day0-realistic`/`basket_reanchor` ligados. O seed exige `day0_realistic` + `world_mode`; o comprador família exige também `basket_reanchor`; o G5 exige `day0_goods`. O 10 d OFF reproduz `d5365133` e o estado é idêntico (só `wall_s`).
- **Nada calibrado:** os literais novos são de desenho/guarda — 300/1.500/3.000 t/d, 10 d do gate, 1 d de piso, 12 níveis de recursão, `kMaxPlantCapacityPer100k=10`; o `0,9/0,1` vem do §17.2.1. `kProductionMarginFloor` é pré-existente. Não há constante ajustada para fechar gate.
- **`decisions.json`:** o worktree já o trazia modificado antes deste QA (`git status`: ` M docs/economy_ai/decisions.json`; SHA-256 `339283D4…`); nenhum dos 9 commits o toca e este QA não o alterou.
- **Trailers:** 9/9 commits com exatamente `Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>` e `Claude-Session: https://claude.ai/code/session/015K1t1hkbGLS1SJrL54f2Jm`; nenhum toca `project.godot`.
- **Docs × código (divergências):**
  1. §17.2.1 manda `share_ICP`; o seed usa share de produção (§30.3).
  2. §17.2.1/§17.2.2 mandam distribuir por share do dado; o código usa `B_n` (§30.2).
  3. §17.2.3 descreve `GoodsAggregate`; o código usa `Building` + `aggregate_count` (o status G2 já diz isso; o desenho não foi atualizado).
  4. §17.2.4 exige `cap_16`; o código só usa `cap_IND` (§30.5).
  5. §17.2.6 diz `strategic` só para categoria sem demanda, com data para morrer; `goods_seed_apply.cpp:178` põe `strategic=true` em **todos** os prédios semeados, sem timer; com `firms_own_cash=false`, o governo cobre o prejuízo e a falência é pulada (`sim_core.cpp:1256-1268`, `1534`; `crisis.cpp:1369`). “Falências 0” não é evidência independente para essas plantas.
  6. §17.5 estima ≤13.584 agregados e +7 MB; medido 39.330–39.599 e 101,5 MB (§32).
  7. §17.0 usa alvo 24,86 M; a sonda mede 34,87 M sem reconciliar (§31).
  8. Status G2 fala “13/16 ≥1 t/d”; a sonda mostra 15/16 (só `drone` <1); a diferença é de limiar, mas o doc deve dizer qual.
  9. `_sources.json` não registra o dataset G1 (as fontes estão no JSON).

## 34. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Alta** | Alocação nacional ignora o share do dado: capacidade ∝ `B_n`, não ∝ `share_n,c`; toda nação semeia toda categoria (gasolina BRA 0,000% → 33,2 t/d; NGA 0,090% → 427,8; CHN 33,2% → 7.081) | `goods_seed.cpp:269-277`; `goods_chain_on10.json` |
| **Alta** | Seed usa mix de produção no lugar de ICP (G5 já existe): carro 25,6% vs ICP 5,7%; joia 2,5% vs 23,1%; remédio 10,8% vs 25,0%; gasolina 19,0% vs 7,1% | `goods_seed.cpp:247-254`; `goods_consumption_shares.json`; §17.2.1 |
| **Alta** | `strategic=true` em todos os prédios semeados, contra §17.2.6; com `firms_own_cash=false` há subsídio e a falência é pulada — “0 falências” é por construção | `goods_seed_apply.cpp:178`; `sim_core.cpp:1256-1268/1534`; `crisis.cpp:1369` |
| **Alta** | 39.330–39.599 agregados e 40.469 plantas (vs ≤13.584+1.500 do §17.5); save 101,5 MB; tick +80% (111,9 vs 62,1 s), contra o gate +≤5% | `goods_chain_on10.json`; `qa4_rt_on2d_straight_result.json`; guard logs |
| **Média** | `cap_16` (§17.2.4) inexistente; só `cap_IND`; `labor_productivity_gap`/share manufatura não implementados; “jobs ≤ cap_16” não provado | `git grep cap_16` vazio; `goods_seed.cpp:527-529` |
| **Média** | Razões de 10 d usam alvo do dia 10 (34,87 M), 2,18× o alvo do seed (15,99 M); contra o seed: capacidade 58,8%, produção 25,8%; 26,97%/11,84% não são comparáveis ao G2/§17.0 | `goods_chain_on10.json`; `goods_seed.target_value` |
| **Média** | Cobertura G1: 28 `ok` + 12 `stale` + 139 `proxy` por categoria; 78% do “quem produz” é mediana de grupo; 3 categorias 100% proxy | `qa4_fidelity.txt`; `goods_data_coverage.json` |
| **Média** | Guard de 6 GB só mede o processo pai; o filho `split` do RT foi amostrado em ~1,8–1,9 GB no load de 101 MB; projeção linear para 365 d ~6,3–6,7 GB, acima do guard | `Get-Process` durante `qa4_rt_on2d`; guard 0,67 GB |
| **Baixa** | `_sources.json` não registra `goods_production_2026` (fontes estão no JSON) | `data/definitions/economy/_sources.json` |
| **Baixa** | `owner` sempre `private`, §17.2.6 manda grupo privado nacional quando existir | `goods_seed_apply.cpp:156` |
| **Baixa** | `report.icons` incrementa por linha e de novo por país (campo não publicado; sem efeito visível) | `goods_seed.cpp:357/376` |
| **Info** | `decisions.json` modificado no worktree é pré-existente; não entrou em commit | `git status`; SHA `339283D4…` |
| **Info** | Sonda de 10 d não publica `money_total`/BoP; a conservação vem do RT 2 d (save/status) e dos testes | `qa4_rt_on2d_straight_status.json` |

## 35. Recomendações (54 icônicas, marginFloor e antes do flip)

- **54 icônicas:** manter. É a regra `X_c=1−ε` com planta mínima de 300 t/d; 9/16 categorias não pagam a planta mínima no topo e ficam sem icônica. A estimativa 300–1.500 do desenho estava errada; não inflar o número. Reavaliar depois de corrigir a alocação/mix, que muda ε e a cobertura.
- **`kProductionMarginFloor`:** não mexer nesta leva. É pré-existente (D-092/F0), e a diferença 11,84% vs 26,97% não é só margem (produção/capacidade = 43,9%; há trabalho/energia/insumo). Medir por categoria no 90 d com a cadeia completa; só calibrar com dono e data.
- **Antes do flip:** (i) decidir e implementar a alocação por `share_n,c` do dado (e o mix ICP do §17.2.1 ou declarar o mix de produção como regra); (ii) tornar `strategic` seletivo e com data de morte; (iii) implementar/declarar `cap_16`; (iv) rodar `goods_combo_on90` (ILO ≥170/172, produção/alvo nas duas bases, food/serv, falências/violações, RAM/tick); (v) testar load de save de 365 d; (vi) corrigir §17.5 (39,6k agregados/101,5 MB) e §17.0 (alvo 34,87 M).
- **Não flipar** com base nos 10 d: o 90 d não existe (`goods_combo_on90` ausente; nenhum processo rodando) e os dois achados Altos de alocação/mix ainda estão no código.

## Anexo E — Comandos e artefatos desta seção

| # | Comando (resumo) | Artefato |
|---|---|---|
| 1 | `ninja -C G:/opengs_tmp/r6/build-unit-tests sim_unit_tests` + exe (cwd = raiz) | `qa4_build_unit.log`, `qa4_unit_tests.log`, `qa4_unit.status` |
| 2 | `run_locked.ps1` gate 10 d OFF (`c1_world_ai_365.gd --days=10 --r5-diag`) | `qa4_off10.{args,json,out,err,guard.log}` |
| 3 | `run_locked.ps1` RT OFF 31 (`--days=31 --save-at=30`) | `qa4_rt_off31.*` |
| 4 | `run_locked.ps1` RT ON 2 d (combo completo, args em `qa4_rt_on2d.args`) | `qa4_rt_on2d.*` |
| 5 | Reanálise de `goods_chain_on10.json` (179 nações) | `qa4_chain_metrics.txt` |
| 6 | Diff profundo `qa4_off10.json` × `t45_off10.json` (só `wall_s`) | `qa4_diff.js` |
| 7 | Conferência G1/COICOP/cobertura/trailers | `qa4_fidelity.txt`, `qa4_rt_keys.js`, `qa4_rt_bop.js` |

> Runs sob o lock global; a guarda de 6 GB não abortou nenhum processo (picos do pai < 1,2 GB), mas **não cobre os filhos** do RT (ver §32). Nenhum comando destrutivo de Git; nenhum merge/push/stash/reset/checkout --; nenhum flip; nenhum arquivo de `data/definitions/`, `project.godot` ou `decisions.json` tocado. O RT ON 2 d levou ~5 min de parede (09:31:10–09:36:08) e terminou com 0 diffs.

---

# QA independente — Seção 5: flip dos defaults do núcleo (ESCALA)

- Worktree/branch: `G:/projetos/opengs-wt-r6`, `rework/r6-trabalho`, HEAD `2b58cda9`.
- Pacote avaliado: `ac2f2202..2b58cda9` (15 commits: leva A §17.12
  `80d0d88a`/`e56e9666`/`655d8cb4`, diagnósticos §18 `ec0764f7`, correção
  v0 `dd7eeee1`, séries §18.6 `35c62655`, docs `152b00c0`/`2b58cda9`), **sem**
  `day0_goods`.
- Data: 2026-12-06. Autor do QA: qa-docs. Runs só sob `run_locked.ps1`
  (guarda 6 GB); temporários em `G:/opengs_tmp/r6/`. **Nenhum flip, nenhum
  merge/push/stash/reset/checkout --, nenhum arquivo de `data/definitions/`,
  `project.godot` ou `decisions.json` tocado.**

## 36. Veredito

**APROVA COM RESSALVAS o flip dos defaults do núcleo.** Todos os critérios
declarados do gate de 365 d são cumpridos no HEAD atual: comida **52/179**
(≤97), falências **0** (≤3), drift **−0,001336** (<0,03), **0** violações e
**0** travados, RAM de pico **5,33 GB** (<6). A ressalva não é de regressão: é
que **a correção v0 não muda o mundo** — o 365 d no HEAD é **bit-idêntico** ao
run anterior (`a78439e3`), e o ILO continua **167/172**, não "melhora" como a
expectativa supunha. O flip pode avançar com o resíduo **declarado**, mas os
docs não podem atribuir ao v0 uma melhora de ILO que ele não produz, e o
procedimento de flip precisa ligar as nove flags (duas ainda ausentes do
`rework.json`).

| critério declarado (R1.md §620 / §18.5) | medido no HEAD | veredito |
|---|---:|---|
| comida abaixo do portão (365 d) | 52/179 | **passa** (≤97) |
| falências de núcleo | 0 | **passa** (≤3) |
| drift de conservação | −0,001336 | **passa** (<0,03) |
| violações / travados | 0 / 0 | **passa** |
| RAM de pico (365 d) | 5,33 GB | **passa** (<6) |
| ILO d365 dentro de ±2 p.p. | **167/172** | **passa no piso (≥167), sem melhorar** |

## 37. O que foi reproduzido (não só lido)

| # | comando | saída | exit |
|---|---|---|---:|
| 1 | rebuild `sim_unit_tests` (ninja) + exe | **recompilou `labor.cpp`** (binário estava desatualizado); **450/450 casos, 21.313 asserções, 0 falhas** | 0 |
| 2 | gate 10 d OFF (`c1_world_ai_365.gd --days=10 --r5-diag`) sob lock | `trajectory=d5365133`, drift −0,003502, comida 0/179, 0/0/0; pico 1,15 GB | 0 |
| 3 | RT OFF 31 (30+1) sob lock | save `7f53cd2e…`, status `634fabfe…`, `load diff: nenhum`, 0 diffs, 41,63 MB; pico 0,71 GB | 0 |
| 4 | RT ON 2 d núcleo (sem `day0_goods`) sob lock | save `9f9098ca…`, status `60c2be88…`, 0 diffs, 44,67 MB; pico 0,62 GB | 0 |
| 5 | **365 d do núcleo no HEAD** (`core_on365b`, mesmos args de `core_on365`) sob lock | ver §38; 12 min 41 s; pico 5,33 GB; raw 411,1 MB | 0 |
| 6 | pin 10 d do mundo novo (`r6qa_on10_new`/`r6qa_on10_default`) sob lock | `trajectory=b0d2a9c5…` **com e sem** `--r5-diag/--r3-diag`; drift −0,003692; comida 0/179; pico 1,13 GB | 0 |
| 7 | pós-processamento `ilo_fix_post90.py` + série `r6qa_series.py` | `core_on365b.json` e 65.335 linhas (179×365) com as 7 séries novas | 0 |

> Suíte e binários: o `sim_unit_tests.exe` de `build-unit-tests/` **não**
> refletia o HEAD (o ninja recompilou `labor.cpp`, `test_employment`,
> `test_day0_realistic`). Rodar o exe antigo teria "passado" sem o v0. O pin
> §18.8 (450/450) só vale depois do rebuild.

## 38. 365 d no HEAD atual × anterior (o v0 fix)

O run anterior (`core_on365`, `a78439e3`) foi feito **antes** de `dd7eeee1`.
Reexecutei com **os mesmos args** (`core_on365b.args`) no HEAD atual.

| métrica | antigo `core_on365` | novo `core_on365b` (HEAD) |
|---|---|---:|
| `trajectory_sha256` | `a78439e3…87a5` | **`a78439e3…87a5` (idêntico)** |
| ILO dentro de ±2 p.p. (d365) | 167/172 | **167/172** |
| global `u_ilo` / alvo (pw) | 5,6326% / 5,2048% | **5,6326% / 5,2048%** |
| viés LIC (pw, d90→d365) | +0,442 → +1,081 | **+0,442 → +1,081** |
| fora no d365 | GHA/COD/GNQ/BDI/TJK | **os mesmos 5** (GHA +2,78, COD +2,26, GNQ +2,23, BDI +2,04, TJK +2,01) |
| comida v2 (d90/180/240/300/365) | 28/47/42/46/52 | **28/47/42/46/52** |
| comida (média / mediana, d365) | 0,8747 / 1,0000 | **0,8747 / 1,0000** |
| drift / máx. diário | −0,0013357 / 0,0045736 | **idêntico** |
| falências de núcleo / violações / travados | 0 / 0 / 0 | **0 / 0 / 0** |
| `money_start → money_end` | 6.554.910.216,59 → 6.546.154.758,07 | **idêntico** |
| RAM de pico (guard) | 4,65 GB | **5,33 GB** |
| raw | 367,6 MB | **411,1 MB** |

Diferença máxima de `unemployment_ilo` por nação entre os dois runs: **0,0**;
de alvo: **0,0**. O único delta material é o tamanho do raw/RAM (as séries
novas do §18.6 e a publicação extra), não o mundo.

**A deriva d90→d365 não mudou:** o viés LIC vai de +0,442 a +1,081 p.p. nos
dois runs, e a contagem 170→170→170→170→167 é a mesma do §18.1. A "melhora
esperada" com o v0 por taxa **não ocorreu** — e, pelo código, não podia (§39).

## 39. O achado central: o v0 é **declaração**, não postagem

O commit `dd7eeee1` troca a montagem de `v0_floor` por
`employment::flow_floor(equilibrium_formal, separation_day, pop.labor_force)`.
Esse `v0_floor` alimenta **apenas** `city.service_flow_floor`,
`city.service_flow_constrained` e `city.service_flow_u_implicit`
(`labor.cpp:759-767`) — campos **publicados**. A postagem real continua em
`posted_cap(caixa, V_ema, salário, buffer)`; o piso **não** entra no matching.
Por isso o `trajectory`, o ILO e o FOOD são bit-idênticos.

Prova de que o binário usado **tem** o fix (não é DLL velha): o piso publicado
passou a acompanhar `L_t`, como o contrato manda —

| nação | piso publicado d365 | piso-nível antigo (§18.3.4) |
|---|---:|---:|
| BDI | **364,2** | 350,3 |
| COD | **6.873,4** | 6.582,6 |
| GHA | **3.114,2** | 2.957,8 |
| GNQ | **48,8** | 46,7 |

(BDI/COD, abaixo de 1,9608%, usam o equilíbrio do piso; por isso 364,2 <
`sep·(1−s*)·L` com o alvo nominal.)

**O freio dos 5 fora não é o piso.** Com as séries novas, `service_flow_constrained`
no d365 é **0** em GHA/GNQ/TJK e **1** (BDI) / **3** (COD) cidades — o piso por
taxa não é a restrição nacional. Qual freio morde (caixa, demanda, entrada de
força) segue não atribuído; o que se prova é que **não é o piso** e que trocar
nível por taxa **não move o resultado**.

## 40. Resíduo FOOD com as séries novas (§18.6): onde a renda fica para trás

A cauda do §18.2 se **confirma** com as séries publicadas (n=52 no portão):

| coorte (d365) | n | salário/pessoa med. (d90→d365) | disponível/pessoa med. | preço da comida med. | safra med. (t) | import. med. (t) |
|---|---:|---:|---:|---:|---:|---:|
| **no portão** | 52 | **−73,4%** | **−50,0%** | 0,774 | 165,6 | 293,1 |
| fora do portão | 127 | −30,5% | −17,1% | 0,784 | 308,8 | 0,0 |

Correlação com `food_final30` nas 52: salário **+0,264**, disponível **+0,266**,
safra **+0,283**, importação **+0,375**, preço **+0,042**. A renda realizada
por pessoa é a perna que se separa; o **preço não é a perna** (mediana quase
igual e correlação ~0); a importação sobe no portão (quem importa é quem
precisa). É a mesma leitura do §18.2.5, agora medida na fonte e não por proxy.

Cauda anual (§18.2.1) conferida no run novo: **34/52** fecham com
`final30 < 0,7`; **19** com `gate_day ≤ 90` e **33** com `gate_day > 90`.

## 41. Resíduos declarados × medido

| declaração | fonte | medido no HEAD | confere? |
|---|---|---|---:|
| piso friccional `sep/(1+sep)` | §15.9 | **1,9608%**; 7 alvos abaixo (TJK 0,081; QAT 0,103; NER 0,403; THA 0,604; SLB 0,694; BDI 1,03; COD 1,466) | **sim** |
| BDI/COD no portão por piso, não por deriva | §18.3.5 | BDI +2,04 e COD +2,26; ambos abaixo de 1,9608% | **sim** |
| GHA/GNQ acima do piso = deriva | §18.3.1 | +2,78 / +2,23; alvos 3,23% / 6,51% (> piso) | **sim** |
| ILO 167/172 e viés LIC +1,081 | §18.1 | idêntico | **sim** |
| FOOD 52/179, média 0,8747; cauda 34/52 <0,7 | §18.1/§18.2.1 | idêntico | **sim** |
| "v0 muda o contrato, não a calibração" | §18.8 | contrato do **piso publicado** muda; **mundo não** | **sim, mas sem efeito de resultado** |

## 42. Régua pós-flip

Com os defaults do núcleo em `true` (flip), o mundo default passa a ser o do
ON; o OFF vira caminho legado atrás de `false` explícito. Proposta de régua,
com as medições deste QA:

| gate | pré-flip (hoje) | pós-flip (default) | legado (regressão) |
|---|---|---|---|
| 10 d trajectory | `d5365133` (OFF default) | **`b0d2a9c5`** (ON medido, com/sem diag) | `d5365133` com flags `false` |
| RT 2 d (núcleo) | — | **`9f9098ca` / `60c2be88`** (0 diffs) | — |
| RT 30+1 | `7f53cd2e` / `634fabfe` | **a pinar** (não rodado) | `7f53cd2e` / `634fabfe` com flags `false` |
| 365 d | — | **167/172; 52/179; 0/0; drift −0,001336** | — |

- O pin `d5365133` **continua reproduzível** com os defaults de hoje (e é o pin
  legado pós-flip): a suíte de regressão roda os dois mundos por flags
  explícitas, como já faz com R1–R4.
- Para o flip valer o mundo medido, `rework.json` precisa ligar **nove** flags:
  `services_demand`, `day0_realistic`, `informality_endogenous`,
  `underemployment`, `investment_endogenous`, `basket_reanchor`,
  `food_price_anchor.enabled` (existentes) **e** `investment_industry` e
  `service_tail_aggregate` (hoje **ausentes** do JSON → default `false`). Ligar
  só as sete presentes daria um mundo **diferente** de `b0d2a9c5`.
- O pin `b0d2a9c5` foi medido por CLI (valores iguais aos do JSON flipado), não
  por um `rework.json` já flipado — o ato do flip deve **re-rodar e re-pinar** o
  10 d e o RT para fechar o ciclo.
- Pendências recomendadas antes de release amplo (não bloqueiam o default):
  RT de **365 d** (load/carga não medido; §32 projetou 6,3–6,7 GB **para o mundo
  com bens**, que não é este pacote) e gate de **2 anos** (`--days=730`). O
  guard de 6 GB está com margem de 0,67 GB no 365 d.

## 43. Doutrina

- **Nada calibrado:** `sim_constants.h` não muda em `ac2f2202..HEAD`; nenhum
  limiar do gate alterado. O literal novo `kRootSuitabilityMin = 0.30` (leva A
  §17.12) é guarda de desenho, não número ajustado a gate.
- **`decisions.json`:** modificado no worktree **antes** deste QA
  (`git status`: ` M docs/economy_ai/decisions.json`; SHA-256
  `339283D4…`); nenhum dos 15 commits o toca; este QA não o alterou.
- **`project.godot`:** intocado no range.
- **Trailers:** 15/15 commits com `Co-Authored-By: Claude Fable 5
  <noreply@anthropic.com>` exato; `Claude-Session` presente em 15/15, **mas com
  `session_` (underscore)** em vez de `session/` (barra). O commit deste QA usa
  a forma canônica (barra).

## 44. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Alta** | A correção v0 (`dd7eeee1`) **não muda o mundo**: só publica piso/`constrained`/`u_implicit`. O 365 d no HEAD é bit-idêntico ao pré-v0 (`a78439e3`) e o ILO fica **167/172**. Qualquer doc que prometa melhoria de ILO com o v0 seria falso. | §38/§39; `labor.cpp:759-767`; piso BDI 350,3→364,2 |
| **Média** | RAM do 365 d subiu **4,65 → 5,33 GB** (raw 367,6 → 411,1 MB) com as séries novas; margem de **0,67 GB** até o guard. RT/load de 365 d **não medido**. | guard logs; §38 |
| **Média** | `service_bankruptcies = 2.745.432` no raw é contador legado, **não** falência (núcleo 0, detalhe 0), idêntico ao run antigo; o gate precisa continuar lendo `bankruptcies.core`. | `core_on365b.json`; §benef. |
| **Média** | O flip só reproduz `b0d2a9c5` se ligar `investment_industry` e `service_tail_aggregate` (ausentes do `rework.json`). Ligar só as chaves presentes dá outro mundo/default. | §42; `rework.json`; `definitions_loader.cpp:941,964` |
| **Baixa** | Trailers `Claude-Session` com `session_` (underscore) em 15/15, contra a forma canônica `session/`. | §43 |
| **Info** | `decisions.json` modificado pré-existente; não entra em commit. | `git status`; SHA `339283D4…` |

## Anexo F — Comandos e artefatos desta seção

| # | Comando (resumo) | Artefato |
|---|---|---|
| 1 | `ninja -C G:/opengs_tmp/r6/build-unit-tests sim_unit_tests` + exe (cwd = raiz) | `r6qa_unit.log` |
| 2 | `run_locked.ps1` OFF 10 d (`--days=10 --r5-diag`) | `r6qa_off10.{args,json,out,err,guard.log}` |
| 3 | `run_locked.ps1` RT OFF 31 (`--days=31 --save-at=30`) | `r6qa_rt_off31.*` |
| 4 | `run_locked.ps1` RT ON 2 d núcleo | `r6qa_rt_on2d.*` |
| 5 | `run_locked.ps1` 365 d núcleo (`core_on365b.args`) | `core_on365b_raw.{json,out,err,guard.log}`, `core_on365b.json` |
| 6 | `run_locked.ps1` ON 10 d (com/sem diag) | `r6qa_on10_new.*`, `r6qa_on10_default.*` |
| 7 | `python ilo_fix_post90.py core_on365b_raw.json core_on365b.json` | resumo do gate |
| 8 | `python r6qa_series.py` + `r6qa_metrics.py` | `r6qa_out/new_series.csv` (65.335 linhas) |

> Não executado: bateria headless de 111 casos (proibida nesta tarefa);
> capturas de UI/mapa (sem mudança visual); RT de 365 d e gate de 730 d
> (recomendados no §42); nenhum flip, merge, push, stash, reset ou
> `checkout --`.

---

# QA independente — Seção 6: LEVA B dos portos reais (B1/B2)

- Worktree/branch: `G:/projetos/opengs-wt-r6`, `rework/r6-trabalho`, HEAD
  `20ca123f`.
- Pacote avaliado: `06d2e0e6..20ca123f` (7 commits: B1 `a46dd6d6` /
  `31351a59` / `aa114709` / `752509ec`; B2 `d1744416` / `c56fa108` /
  `20ca123f`), **sem** flip.
- Data: 2026-12-07. Autor do QA: qa-docs. Runs sob `run_locked.ps1`
  (guarda 6 GB); temporários em `G:/opengs_tmp/r6/`. **Nenhum flip, nenhum
  merge/push/stash/reset/checkout --, nenhum arquivo de `data/definitions/`
  (fora o `ports_2026.json` novo da B1), `project.godot` ou `decisions.json`
  tocado.**

## 45. Veredito

**APROVA COM RESSALVAS para MERGE na main.** O código da B2 está atrás de
`rework.external.port_budget` (default compilado **false**); o mundo DEFAULT
continua `b0d2a9c5` byte-igual, o legado continua `d5365133`, os dois
round-trips fecham **0 diffs** e o dado da B1 é reproduzível (SHA,
idempotência, `a_n`, validador). As ressalvas são de **instrumentação e
documentação**, não de regressão: (1) `demand_pressure` conta bloqueio **por
tentativa** e superestima nações "estranguladas"; (2) o runner de RT **não
aceita** `--ports-day0/--port-budget`, então o determinismo com B2 ativo não
está coberto; (3) o §17.13 tem duas afirmações desatualizadas. Nenhuma delas
bloqueia o merge de um caminho OFF.

| critério da leva B | medido no HEAD | veredito |
|---|---|---|
| suíte C++ | 458/458 casos, 21.361 asserções, 0 falhas | **passa** |
| DEFAULT 10 d | `b0d2a9c5…`, drift −0,003692, comida v2 0/179 | **passa** |
| LEGADO 10 d (nove `false`) | `d5365133…`, drift −0,003502 | **passa** |
| RT OFF 31 (30+1) | save `7f53cd2e…` / status `634fabfe…`, **0 diffs** | **passa** |
| RT ON 2 d (combo) | save `f1cc943b…` / status `a79f4939…`, **0 diffs** | **passa** |
| B2 OFF inerte | `port_budget=0`, nenhuma chave de status nova | **passa** |
| dado B1 | SHA, idempotência, `a_n`, validador, top-10 | **passa** |
| determinismo com B2 **ativo** | RT não aceita as flags; não medido | **não coberto** |

## 46. O que foi reproduzido (não só lido)

| # | comando | saída | exit |
|---|---|---|---:|
| 1 | `gdextension/build-unit-tests/sim_unit_tests.exe` | **458/458 casos, 21.361 asserções, 0 falhas** | 0 |
| 2 | `run_locked.ps1` DEFAULT 10 d (`c1_world_ai_365.gd`, `b1_default10.args`) | `trajectory=b0d2a9c5`; drift −0,003692; comida 0/179; `ports_day0=0`; `port_budget=0`; pico 1,09 GB | 0 |
| 3 | `run_locked.ps1` LEGADO 10 d (`portbudget_legacy10.args`) | `trajectory=d5365133`; drift −0,003502; pico 1,11 GB | 0 |
| 4 | `run_locked.ps1` RT OFF 31 (`economy_save_load_roundtrip_test.gd`, `qaB2_rt_off31.args`) | save `7f53cd2e…` / status `634fabfe…`; 41,63 MB; **0 diffs**; pico 0,62 GB¹ | 0 |
| 5 | `run_locked.ps1` RT ON 2 d combo (`qaB2_rt_on2d.args`) | save `f1cc943b…` / status `a79f4939…`; 100,52 MB; **0 diffs**; pico 0,80 GB¹ | 0 |
| 6 | `run_locked.ps1` RT ON 2 d **+** `--ports-day0=1 --port-budget=1` (`qaB3_rt_on2d_ports.args`) | mesmos `f1cc943b…`/`a79f4939…`; **flags ignoradas pelo runner** (ver §52) | 0 |
| 7 | `python tools/data_pipeline/build_ports.py` (via `build()` em memória, sem escrever) + `validate_data_pipeline.py --dataset ports_2026` | rebuild igual ao commitado (menos `retrieved`); validador **ok (138/179)** | 0 |
| 8 | leitura de `goods_combo4_on90{,_raw}.json` + `goods_combo3_on90_raw.json` | métricas de §49/§50 | — |

¹ O guard do `run_locked.ps1` mede **só o processo pai**; o RT abre filhos
(carregar/salvar), então o pico real do RT é maior que o registrado (mesma
limitação do §32). O guard de 6 GB não abortou nada.

> Suíte: o `ninja` **não está no PATH** desta sessão, então usei o
> `sim_unit_tests.exe` já construído em `build-unit-tests` (06/12 23:55:41,
> posterior ao `test_ports_budget.cpp` de 23:55:36). Não recompilei; a
> contagem 458/458 é a do binário que contém o B2.

## 47. Dado da B1 (reproduzido)

| item | medido |
|---|---|
| `sha256` de `ports_2026.json` | `fec7025e5ff152ead97f81f98bff1f5d9f3d8ac532013fad0720292fdfbb3699` |
| fontes (4) | 4/4 SHAs batem com os arquivos em `G:/opengs_tmp/r6/ports`; bytes também |
| rebuild idempotente | `build()` devolve payload **igual** ao commitado, removendo só `retrieved` (timestamp) |
| portos | **2.004** seedados; 1.925 `observed_port` + 79 `unknown`; 67 em `coverage.unmapped` |
| `no_data` | 79, todos com `throughput_t_year=0` e `capacity_t_per_day=0` (0 declarado) |
| `a_n` | recomputado de `cities.json` para as **138** nações: **0 divergências**; global **0,166812073** |
| capacidade | **18.981.302,4 t/dia**; `capacity = round(a_n*R/365, 3)` |
| top-10 | Singapore, Port Hedland, Ningbo, Shanghai, Port Walcott, Dampier, Tianjin, Jebel Ali, Qingdao, Newcastle |
| troca WPI | HTTP 503 declarado em `meta.source_swap` (fonte usada: PortWatch, `used_restricted`) |
| validador | `ports_2026: ok (138/179)`, exit 0 |

## 48. Código × §17.13

- **K_p:** o builder grava `K_p(0)=a_n*R_p/365`; o runtime lê
  `capacity_t_per_day` via `Port.data_capacity` e não recalcula o fator.
- **Lote:** `port_budget_limit` encolhe até `min(resto_vendedor,
  resto_comprador)`; os **dois** cais são consumidos (`port_budget_consume` em
  `settle_shipment`; comida via `port_charge`), conservando `Σ usado = 2 ×
  toneladas`.
- **Reserva por cais:** `ensure_port_food_reserve` calcula F_b + F_s por
  cidade→porto e capa no resto; nacional/mundial usam `resto_p − r_p`
  (`respect_food_reserve`), comida/arbitragem usam o resto inteiro.
- **1024/512:** viram instrumentação; o limite é `fleet_iteration_guard()`.
  Medido no save do RT ON: frota = **178.305** veículos (168.753 caminhões +
  8.604 navios + 948 aviões) contra ~**6.030** lotes/dia no pico do combo4 —
  a guarda **não morde** (≈30× de folga).
- **OFF:** todos os caminhos novos fazem early-return; o pin DEFAULT
  byte-igual e a ausência da chave `port_budget` no status comprovam.
- **Testes C++:** `test_ports_budget.cpp` cobre OFF inerte, lote pelos dois
  cais e reserva por cais; a conservação é implícita (os dois `used` iguais ao
  lote). **Não há teste da guarda de frota.**

## 49. combo4 90 d (conferido)

| métrica | valor |
|---|---|
| ILO dentro de ±2 p.p. | **170/172** |
| comida v2 (janela) | **21/179** (média 0,9532; mediana 1,0000) |
| drift / máx. diário | −0,002783 / 0,004649 |
| falências de núcleo / violações / travados | 0 / 0 / 0 |
| `trajectory_sha256` | `974e8e58…` |
| RAM de pico | **3,28 GB** |
| portos: usado/capacidade no último dia | **0,767%** (média do run 0,479%; p95 0,111; máx. 1,0) |
| portos saturados | **53** portos; **54** nações com algum porto saturado |
| pressão de demanda > 0,90 | **61** nações (`aggregate_saturated_nations`) |

**Realização dos bens (ponderada por unidades, `output/capacity`):**

| janela | combo3 | combo4 |
|---|---:|---:|
| dia 90 | 7,69% | **20,51%** |
| últimos 10 d | 8,68% | **20,79%** |
| últimos 30 d | 10,82% | 21,21% |

O "8,7% → 20,5%" do pedido **mistura as janelas** (8,7% é a média dos 10
últimos dias do combo3; 20,5% é o dia 90 do combo4). O par like-for-like é
**8,7% → 20,8%** (10 d) ou **7,7% → 20,5%** (último dia); a conclusão
"os portos dobram a realização" se mantém.

**Colapso d23–27 — pré-existente da indústria, não regressão da B2.** A
queda aparece nos dois mundos, e o combo3 é **pior**:

| dia | combo3 | combo4 |
|---:|---:|---:|
| 25 | 37,05% | 40,87% |
| 26 | 34,25% | 37,74% |
| 27 | **20,31%** | **32,34%** |
| 28 | **16,89%** | **28,99%** |

É o mesmo colapso já diagnosticado na indústria; a B2 não o cria (o combo3,
sem B2, cai mais fundo). Fica como item da indústria, com o diagnóstico em
paralelo.

## 50. Pressão local — bloqueio honesto ou bug?

| nação | pressão máx. (dia) | portos | capacidade t/d | porto que satura | realizado |
|---|---:|---:|---:|---|---:|
| VEN | **48,00×** (d42) | 17 | 19.326,3 | VEN-LAG 912,7 e VEN-MAR 244,8 | 8,98% |
| PHL | 3,48× (d81) | 25 | 12.902,3 | PHL-MNL 6.523,7 | 50,57% |
| NGA | 1,54× (d20) | 28 | 25.703,2 | NGA-KOK 68,4 | 0,30% |
| THA | 1,51× (d39) | 13 | 41.609,9 | THA-SGK 212,0 | 4,58% |
| IND | 1,02× (d24) | 36 | 109.913,3 | IND-NAV 2,5 e IND-VZJ 568,2 | 2,17% |

**Classificação.** O **bloqueio em si é honesto** (o lote é encolhido, a
conservação vale e o excedente fica como demanda não atendida), mas há dois
componentes que o número agregado esconde:

1. **`demand_pressure` é contada por tentativa, não por tonelada não
   atendida.** Cada oferta bloqueada soma o lote inteiro; o mesmo excedente
   tentado contra vários compradores é contado várias vezes. Exemplos de
   pressão alta **sem nenhum porto saturado**: TLS **586,84×** (`max=0,00`,
   3 portos, 32,5 t/d), MLT 31,85× (`max=0,11`), IRL 11,57× (`max=0,16`),
   BEN 10,58× (`max=0,00`), MDA 7,00× (`max=0,00`), SVN 6,22× (`max=0,00`).
   Logo, "61 nações >90%" **não** significa 61 nações estranguladas: só 54
   têm algum porto saturado, e o bloqueio real é menor que a pressão publicada.
2. **Concentração no porto mais próximo.** NGA, THA e IND saturam um porto
   minúsculo (68, 212 e 2,5 t/d) enquanto o porto grande da nação fica ocioso
   (NGA-LOS 11.213; THA-LCH 22.414; IND-BOM 23.199). É a regra de
   `nearest_port` sem troca por congestionamento — artefato declarado fora de
   escopo (§17.13.9), não bug; o remédio declarado é B3 (construir/expandir).

**VEN** é o caso de dado: 17 portos e 19.326 t/dia, com dois portos pequenos
saturados e **924.660 t** bloqueadas no d42. O cap é honesto, mas a cobertura
do PortWatch para terminais offshore de petróleo provavelmente subestima VEN;
classifico como **limitação de dado/cobertura**, não bug de código. **PHL** é
o caso mais saudável dos cinco (porto principal satura, 50,6% realizado).

**"30 portos mínimos" não reproduzido como número.** Medi **53** portos
saturados e **9** nações que saturam exatamente um porto `<1.000 t/d`
(MDG, KAZ, BGD, ERI, GHA, NGA, THA, PNG, UKR). A leitura qualitativa (portos
mínimos = B3) se sustenta; o "30" não sai dos artefatos.

## 51. Doutrina

- **Nada calibrado:** `gdextension/src/sim/sim_constants.h` **não muda** em
  `06d2e0e6..HEAD`; nenhum limiar de gate alterado.
- **`decisions.json`:** já modificado no worktree **antes** deste QA
  (`git status`: ` M docs/economy_ai/decisions.json`; SHA-256
  `339283D4…`); nenhum dos 7 commits o toca; este QA não o alterou.
- **`project.godot`:** intocado no range.
- **Trailers:** 7/7 com `Co-Authored-By: Claude Fable 5
  <noreply@anthropic.com>` **exato**; `Claude-Session` presente em 7/7, **mas
  com `session_` (underscore)** em vez de `session/` (barra). O commit deste
  QA usa a forma canônica (barra).
- **Docs × código:** o §17.13.12 diz "`rework.json` fixa
  `port_budget=false`", mas a chave **não existe** no `rework.json` — o OFF é
  o default **compilado** (`definitions_loader.cpp`, `get("port_budget",
  false)`). E o cabeçalho do §17.13 (linhas 5622–5624) ainda diz "B2/B3 em
  desenho / só B1 implementado", desatualizado depois de `d1744416`.

## 52. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Média** | `demand_pressure`/`port_blocked_t` somam **por tentativa**, não por tonelada não atendida: 61 nações >0,90, mas só 54 saturam porto; TLS 586,84× com `max=0,00`, MLT 31,85× (`max=0,11`), IRL 11,57×, BEN 10,58×. Não muda a simulação (instrumentação), mas não pode ser lido como "estrangulamento". | §50; `port_budget.nations` |
| **Média** | O runner de RT **não parseia** `--ports-day0/--port-budget`; a rodada com as duas flags devolveu os **mesmos** hashes do combo sem portos (`f1cc943b`/`a79f4939`). O gate de determinismo do §17.13.8 com B2 ativo segue **sem cobertura** (só os testes C++ cobrem a admissão, não save/load). | §46 #6; `qaB3_rt_on2d_ports.out` |
| **Média** | Concentração no porto mais próximo: NGA/THA/IND saturam portos de 68/212/2,5 t/d com o porto grande ocioso. Bloqueio honesto pela regra, artefato de `nearest_port` sem troca por congestionamento (fora de escopo); B3 é o remédio. | §50; `ports_2026.json` |
| **Média** | Docs desatualizados: `rework.json` **não** tem `port_budget`; cabeçalho do §17.13 ainda diz "B2/B3 em desenho". | §51; `rework.json`; linhas 5622–5624 |
| **Baixa** | Trailers `Claude-Session` com `session_` (underscore) em 7/7. | §51 |
| **Baixa** | Save/load com **2.004** portos não medido: o RT ON usa o combo **sem** as flags de porto e salva 157 portos; a estimativa 0,7–0,9 MB do §17.13.7 não foi verificada. | §46 #5/#6; `ports` no save do RT |
| **Info** | "30 portos mínimos" não reproduzido: 53 saturados; 9 nações com um único porto `<1.000 t/d`. | §50 |
| **Info** | Pico do DEFAULT 10 d: 1,09 GB (o §17.13.11 registra 1,18 GB); diferença de medição, sem efeito. | `qaB_default10.out.guard.log` |
| **Info** | `decisions.json` modificado pré-existente; não entra em commit. | `git status`; SHA `339283D4…` |

## Anexo G — Comandos e artefatos desta seção

| # | Comando (resumo) | Artefato |
|---|---|---|
| 1 | `sim_unit_tests.exe` (binário de `build-unit-tests`) | `ports_unit_tests_final.log` (pré-existente) + run desta sessão |
| 2 | `run_locked.ps1` DEFAULT 10 d (`c1_world_ai_365.gd`, `b1_default10.args`) | `qaB_default10.{out,err,guard.log}` |
| 3 | `run_locked.ps1` LEGADO 10 d (`portbudget_legacy10.args`) | `qaB_legacy10.{out,err,guard.log}` |
| 4 | `run_locked.ps1` RT OFF 31 (`economy_save_load_roundtrip_test.gd`, `qaB2_rt_off31.args`) | `qaB2_rt_off31.{out,err,guard.log}`, `qaB2_rt_off31_{straight,split}_{save,status}.json` |
| 5 | `run_locked.ps1` RT ON 2 d combo (`qaB2_rt_on2d.args`) | `qaB2_rt_on2d.*` |
| 6 | `run_locked.ps1` RT ON 2 d + portos (`qaB3_rt_on2d_ports.args`) | `qaB3_rt_on2d_ports.*` |
| 7 | `python tools/data_pipeline/build_ports.py` (via `build()` em memória) + `validate_data_pipeline.py --dataset ports_2026 --ports-report ...` | `qaB_idempotent.py`, `qaB_data_check.py`, `qaB_ports_report.json` |
| 8 | `qaB_combo_metrics.py`, `qaB_daily.py`, `qaB_pressure2.py`, `qaB_an_check.py`, `qaB_trailers.py` | métricas de §47/§49/§50/§51 |

> Não executado: bateria headless de 111 casos (proibida nesta tarefa);
> capturas de UI/mapa (sem mudança visual); RT de 365 d; gate de 730 d;
> determinismo com B2 **ativo** (o runner não aceita as flags — achado acima);
> save/load com 2.004 portos; nenhum flip, merge, push, stash, reset ou
> `checkout --`.

# QA independente — Seção 7: flip da indústria (G1–G6 + §17.14–§17.16)

- Worktree/branch: `G:/projetos/opengs-wt-r6`, `rework/r6-trabalho`, HEAD
  `94f2dd5d` (o único commit depois do gate é o doc do §17.16.6; o código é o
  de `ca01b44e`).
- Pacote avaliado: G1–G6 (`fba17059..089362e9`, `f0b4cdf7..f4414298`,
  `dc4ab79d`/`5549d83c`), escoamento levas A/B (`80d0d88a..20ca123f`) e fixes
  da indústria §17.14–§17.16 (`8a4b68b3`, `b64b3ed3`, `90fef698`, `50cd15e8`,
  `92ff22b1`, `73361740`, `c095b1ef`, `ca01b44e`) + docs/diagnósticos.
- Data: 2026-12-07. Autor do QA: qa-docs. Runs sob
  `G:/opengs_tmp/r6/run_locked.ps1` (lock global, guarda de 6 GB); temporários
  só em `G:/opengs_tmp/r6/`. **Nenhum flip, merge, push, stash, reset ou
  `checkout --`; nenhum arquivo de código, cena, `project.godot`,
  `data/definitions/` ou `decisions.json` alterado por este QA; o único
  arquivo do repo alterado é este relatório.**
- Alvo do veredito: os 3 flags `day0_goods`, `ports_day0` e
  `external.port_budget`.

## 53. Veredito

**APROVA COM RESSALVAS o FLIP dos 3 flags.** O mecanismo, o determinismo, a
suíte, os 4 pins, o save/load dos campos novos e o gate de 90 d do combo10
fecham; o critério re-escrito do §17.16.6 é **defensável, não maquiagem**, mas
é uma redefinição **post-hoc** e a barra substituta (realização do
fertilizante) **não tem limiar numérico**. O flip pode avançar com (a) o dono
ratificando o critério e (b) um bug de save/load do mundo default a 31 d
triado em separado (achado 61.1, fora do pacote).

| item | veredito | resumo |
|---|---|---|
| 1. Suíte + pins 4/4 | Aprovado | **471/471**, 21.475 asserções, exit 0; default `b0d2a9c5`, legado `d5365133`, RT OFF `7f53cd2e`/`634fabfe`, RT ON 2 d `46b06a7a`/`f933cbf5` (0 diffs) |
| 2. Código × docs §17.14–16 | Aprovado | alvo derivado, isenção C-REOPEN, compra diária do fertilizante e teto do depósito (`land_capacity`) conferem com o texto; 2 constantes declaradas |
| 3. Combo10 | Aprovado | **reproduzido** `26dcdb93`: d90/d10 **0,887**, 16 finais ≥46%, ILO **170/172**, comida **27/179**, conservação **0/0/0**, RAM **3,32 GB**, 42 fosfato |
| 4. Critério §17.16.6 | Aprovado com ressalva | clearing de excedente é a leitura correta dos números; falta barra numérica para o fertilizante e ratificação do dono |
| 5. Item t96 (isenção × D-126) | Aprovado com ressalva | o caminho de falência/crise **não passa** pela isenção; resta zumbi de receita zero, sem caso medido |
| 6. RT com os 3 flags (2 d) | Aprovado | 0 diffs; bloco `investment_industry` 8.805.902 B / 42.512 plantas |
| 7. Doutrina | Aprovado com ressalva | nada calibrado; `decisions.json` pré-existente e intocado; 16/16 `Co-Authored-By` exatos, mas `Claude-Session` com `session_` (underscore) |

## 54. O que foi reproduzido (não só lido)

| # | comando (resumo) | saída | exit |
|---|---|---|---:|
| 1 | `cmake --build gdextension/build-debug` + `cmake --build gdextension/build-unit-tests --target sim_unit_tests` | `ninja: no work to do` nas duas — binários correspondem ao HEAD | 0 |
| 2 | `sim_unit_tests.exe` | **471 casos / 21.475 asserções, 0 falhas** (`qa7_unit2.out`) | 0 |
| 3 | `run_locked.ps1` DEFAULT 10 d (`c1_world_ai_365.gd`, `qa7_default10.args`) | `trajectory=b0d2a9c5`, drift −0,003692, comida 0/179 | 0 |
| 4 | `run_locked.ps1` LEGADO 10 d (`qa7_legacy10.args`) | `trajectory=d5365133`, drift −0,003502, pico 1,15 GB | 0 |
| 5 | `run_locked.ps1` RT OFF 31=30+1 (`qa7_rt_off31b.args`) | save `7f53cd2e…`, status `634fabfe…`, 41,63 MB, 0 diffs | 0 |
| 6 | `run_locked.ps1` RT ON 2 d (`qa7_rt_on2d.args`, combo completo + 3 flags) | save `46b06a7a…`, status `f933cbf5…`, 101,08 MB, 0 diffs | 0 |
| 7 | `run_locked.ps1` combo10 90 d (`qa7_combo10_on90.args`) | `trajectory=26dcdb93`, wall 1.559 s, pico **3,32 GB**, 178.419.317 B | 0 |
| 8 | `python qa7_c10_summary90.py` + `ilo_fix_post90.py` sobre o raw novo | `qa7_combo10_on90_summary.json` / `qa7_combo10_on90_ilo.json`; números idênticos ao artefato original | 0 |
| 9 | `python` contagem de `deposits.json` | fosfato: **447** depósitos, **93** nações, **2.611** sites | 0 |
| 10 | RT do mundo default 31 d sem flags (`qa7_rt_off31.args`) e com `--service-tail-aggregate=0` | **FALHA** (achado 61.1); não é das 3 flags | 0/0 (teste reporta falha) |

Os pins 4/4 usaram a mesma forma do §17.16.5: `--days=31 --save-at=30` com as
flags **explícitas** de OFF no RT OFF (`c9pin`); rodar o RT a 31 d sem flags lê
os defaults do `rework.json` (mundo default, não o pin de legado).

## 55. Combo10: confere e reproduz

O raw novo (`qa7_combo10_on90_raw.json`) reproduziu **bit a bit** a
`trajectory_sha256` **`26dcdb93…`** do artefato do pacote. O sumário
recalculado por cópias dos mesmos scripts (só os caminhos mudam) deu os mesmos
números:

| métrica (critério §17.16.3) | gate | medido | veredito |
|---|---|---:|---|
| produção ponderada d90/d10 | ≥0,8 | **58,41% / 65,85% = 0,887** | passa |
| finais profundos no d90 | ≥15% | **16/16**; menor `vaccines` **46,36%** (`medicine` 46,54%, `car` 49,87%) | passa |
| ILO dentro de ±2 p.p. | ~170/172 | **170/172** (global 5,4852% vs alvo 5,2009%) | passa |
| comida (food gate v2) | ≤~28/179 | **27/179** (média 0,9385, mediana 1,000) | passa |
| conservação | 0/0/0 | **0** falências, **0** violações, **0** travados; drift −0,001976, máx. diário 0,004680 | passa |
| RAM de pico | <6 GB | **3,32 GB** | passa |
| raízes COM demanda hibernadas | ≤2/raiz | **fosfato 42**, chumbo 1; urânio 60 fora (sem consumidor) | **reprovava** no critério antigo; coberto pelo §17.16.6 |
| canal do fertilizante | posted/matched >0 | **1.161.548 / 15.728 t/dia** (1,35%) | passa (canal), item aberto na realização |
| fosfato | — | **174.317 / 82.834** nacional (47,5%); **155.300 / 29.704** mundial (19,1%) | oferta > casada |
| `input_unavailable` no d90 | — | **193 plantas** (`containers` 192, `flour` 1); **0** fosfato/fertilizante/carvão | cobre a ausência de shortage |

Contexto do artefato: `crisis_mothballs` 132, `reopens` 5, `mothballed_plants`
24, `root_mothballed_total` **103** (sem urânio **43** = 42 fosfato + 1
chumbo); estágios `{5: 108}`. O doc do §17.16.6 declara que o raw **não**
serializa `buildings[]` e que não é possível nomear as 42 sem uma rodada nova
— o QA confirma o limite: os saves existentes (RT ON 2 d e RT OFF 31 d) não
são esse mundo (`phosphate=0` nos dois).

## 56. Código × docs §17.14–§17.16

- **Alvo derivado (C-DERIVED-DEMAND).** `production.cpp` usa
  `realização = Σ sold_prev(finais) / Σ demanda_financiada(finais)` e
  `need_N[f] = demanda_financiada[f] × realização`; a propagação desce a BOM
  pela primeira receita, para na raiz declarada e respeita
  `kDerivedDemandDepth = 12`. O alvo é
  `need + (need × cover − stock) × recovery` (a mesma
  `goods_demand::target_with_demand`), aplicado como **maior** entre a venda
  local e o alvo nacional derivado. Confere com o §17.14.10.
- **Isenção C-REOPEN.** `refresh_reopen_downstream_signal`
  (`industry_investment.cpp:84-165`) liga o sinal por
  `desired − demand > 0` no mercado da cidade, `input_unavailable` de planta
  ativa e propagação transitiva pela BOM (primeira receita), parando na raiz.
  `industry_investment_observe` exige `!demanded_today` **apenas** no caminho
  `idle → mothball` da mina; `idle_days` continua contando nos dias com sinal.
  Confere com o §17.16.5.
- **Fertilizante.** `agriculture_demand.h` calcula
  `N anual = n_kg_ha × area_ha × area_scale × Σshare`,
  `fertilizante = N / (kAgriFertilizerNContent × 1000)` e a demanda
  **diária = anual / 365**; `agriculture.cpp` compra essa taxa todos os dias
  do ciclo (não o anual no plantio) e publica no mercado;
  `city_input_demand` posta a mesma taxa e `production.cpp` injeta na
  fronteira do `need_N` (fertilizante → fosfato/gás), independente da
  realização dos finais; `goods_seed.cpp` fecha a cadeia no dia 0. Confere com
  o §17.16.4/§17.16.5. **Nuance documentada:** a compra é um saque direto do
  estoque local (`market.stock -= bought; market.demand += bought;
  market.sold += bought`), como no caminho legado — o que o gate lê como
  `matched` inclui essa compra; o posted é o fluxo de `city_input_demand`.
- **Teto do depósito (`land_capacity`).** `production.cpp` usa
  `extraction_ceiling = land_capacity × aptidão × estágio` quando
  `day0_goods` ON; a eficiência da **qualidade** fica no custo/aprofundamento,
  não no teto; sem depósito rastreado ou sem teto declarado vale a capacidade
  efetiva legada. `geography_service.gd` declara `max_rate_kt_day × 1000` no
  canal `land_capacity` só com ON. Confere com o §17.15.7.
- **Binários.** `industry_investment.cpp` mtime 10:12:03, DLL 10:12:20;
  `sim_unit_tests.exe` 10:36:17; ninja respondeu `no work to do` para os dois
  builds — o que rodou é o código do HEAD.

## 57. O critério re-escrito do §17.16.6: clearing ou maquiagem?

**Julgamento independente: é clearing, não maquiagem — com duas ressalvas
metodológicas.**

O que sustenta o clearing:

1. **O sinal é nacional, não da mina.** Qualquer shortage de fosfato ou
   fertilizante em qualquer cidade da nação bloquearia a hibernação (o mesmo
   `reopen_downstream_signal`). As 42 cruzaram o limiar em nações sem esse
   sinal; `input_unavailable` de fosfato/fertilizante é **zero** no d90.
2. **A oferta postada supera a casada.** Fosfato 174.317/82.834 (47,5%
   nacional) e 155.300/29.704 (19,1% mundial); fertilizante 1.161.548/15.728
   (1,35%). Não é falta de produto: é demanda não financiada/casada.
3. **A proporção fecha a história.** 42/245 = 17,1% do c7 e 9,4% dos 447
   depósitos; as outras 7 raízes zeraram porque o mercado/shortage delas
   mantém o sinal vivo. O gargalo que sobra é o **casamento do fertilizante**,
   não a mina — exatamente o item aberto do §17.16.4.
4. **O gate antigo media o sintoma, não o objetivo.** Contar minas hibernadas
   não mede se o mercado foi atendido; medir `matched/posted` do fertilizante
   mede.

As ressalvas (por que "com ressalvas", não "aprovado sem ressalva"):

1. **É post-hoc.** O critério foi re-escrito vendo as 42; a mesma régua
   aplicada ao c8 (331 fosfato) também o absolveria, porque o sinal já era
   zero. Isso não prova o contrário — mas exige ratificação explícita do dono,
   não aprovação tácita do QA.
2. **A barra substituta não tem número.** "O gate do fosfato passa a ser a
   realização do fertilizante" sem um piso (ex.: `matched/posted ≥ X%`) é um
   monitor, não um gate. Sem limiar, o item fica aberto indefinidamente.
3. **O sinal é de um dia, e a reabertura custa 10 dias + caixa.** Um único dia
   de `desired − demand = 0` pode hibernar capacidade que a semana seguinte
   pediria; o critério não olha janela nem histerese. O 90 d medido não sofre
   (0,887, finais ≥46%), mas 365 d do mundo pós-flip não foi medido.
4. **O raw não nomeia as 42** (limite declarado e confirmado): a conclusão é
   agregada, não por mina. É honesto, mas é evidência indireta.

Recomendação: o flip pode avançar com (a) ratificação do critério pelo dono e
(b) uma barra declarada para `matched/posted` do fertilizante (ou status
"monitorado, sem gate" escrito no §17.16.6) + a medição de 365 d/31 d do
default pós-flip.

## 58. Item t96: a isenção pode manter viva planta falida?

**Não pelo caminho D-126; o caminho de falência/crise não passa pela isenção.**
Leitura do código:

- Com `investment_endogenous_industry` ON (o mundo do flip), o laço legado da
  D-126 para **prédios** é **pulado inteiro** (`crisis.cpp`, `b2_buildings` →
  `break` no primeiro prédio). A isenção vive só em
  `industry_investment_observe`, que faz `early-return` sem a sub-chave
  industrial (`industry_investment.cpp:353-357`). Os dois caminhos são
  mutuamente exclusivos: **quando a D-126 roda, a isenção não existe; quando a
  isenção roda, a D-126 de prédios não roda.**
- A saída de falência do b2 é o bloco mensal
  (`industry_investment_monthly`): margem EMA < −5% por 6 meses → encolhe
  10%/mês → abaixo do piso → leilão/`bankrupt` (ou `mothball` se
  estratégica/único fornecedor). Esse bloco **não consulta** `demanded_today`;
  a isenção não o mascara.
- **Mina fisicamente morta (estágio esgotado)** já é tratada como não
  insolvente pela D-086 (`mine_stage_factor <= floor` → `operating=false`,
  `loss_days` não acumula; "o poço parado aguarda aprofundamento; não faliu e
  não pode desaparecer"). A isenção só impede a hibernação; não muda essa
  regra.
- **O buraco real (baixo):** mina com **receita zero** tem
  `margin_sample = NaN` (receita ≤ eps), a EMA não atualiza e ela **nunca
  entra no shrink mensal**; com a isenção, também não hiberna. Ela fica aberta
  como casco: não produz, a folha é zerada por `operating`, mas `jobs`/`workers`
  podem permanecer na alocação. Não há caso medido no combo10 (as 42 são
  excedente com oferta, não cascas) e o ILO fecha 170/172; o risco é de
  zumbi silencioso, não de "planta falida mantida pelo D-126". Guarda
  recomendada: tratar receita zero com custo > 0 como perda no caminho
  mensal, ou exigir estoque/venda para a isenção.

## 59. RT e save/load

| pin | save | status | tamanho | diffs | guarda |
|---|---|---|---|---|---|
| DEFAULT 10 d | `b0d2a9c5…` | — | — | — | pico 1,17 GB, sem aborto |
| LEGADO 10 d | `d5365133…` | — | — | — | pico 1,15 GB |
| RT OFF 31=30+1 | `7f53cd2e…` | `634fabfe…` | 41,63 MB | **0** | pico 0,67 GB, sem aborto |
| RT ON 2 d (3 flags) | `46b06a7a…` | `f933cbf5…` | 101,08 MB | **0** | sem aborto |

O bloco novo `investment_industry` no RT ON 2 d tem **8.805.902 bytes /
42.512 plantas**; o save/load dos campos novos (incluindo `day0_goods`,
`ports_day0` e `port_budget`) fecha 0 diffs. O pin OFF é o de flags
**explícitas** (`--services-demand=0 … --basket-reanchor=0`); o RT sem flags
lê o mundo **default** e não é o pin de legado.

**Achado 61.1 (fora do pacote).** O RT a 31 d do mundo **default** (sem
flags) falha: `load.cities[0].service_business_count: 0.0 != 12.0`; save
direto 31,59 MB vs split 36,03 MB; primeiro diff de save `bop.ca.AFG`;
primeiro diff de status `balance.arrears_service`. Reproduz também com
`--service-tail-aggregate=0` (36,75 MB), então **não é** a cauda agregada nem
as 3 flags (`day0_goods=0` nesse run). O campo é de serviços
(`service_business_count`, derivado no load/compactação); o caminho suspeito é
o default `day0_realistic`/`services_demand`, pré-existente ao pacote da
indústria. O gate de 4 pins não cobre essa combinação (RT OFF é legado; RT ON
é 2 d). **Triagem separada é necessária antes de release**, mas o flip da
indústria não é a causa; a correção não deve ser feita "para o teste passar".

**RESOLVIDO (07/12/2026, `8cdd4e6b`).** A causa é o marcador de presença, não
o campo: `read_services` (`gdextension/src/sim/save/city.cpp:1933-1935` antes
do fix) tratava "listas vazias" como save v9 e chamava `seed_services()` no
load. O mundo default fecha todos os negócios até o dia 30 e o save legítimo
sai com `service_businesses`/`service_aggregates` vazios (`city.cpp:788`
escreve a chave sempre desde o v10), então o split re-semeava 12 negócios por
cidade. O load passa a usar a PRESENÇA do bloco como marcador (save antigo sem
a chave continua semeando); o formato do save **não** muda. Provas sob o lock
(`G:/opengs_tmp/r6/r6fix_*`): RT default 31=30+1 save `6a572cd0…`/status
`a275821f…` (0 diffs, `load diff: nenhum`, 32,40 MB; antes
`dceee95f…`/`2c5f9bca…` com `0.0 != 12.0`); RT default 2 d segue
`46b06a7a…`/`f933cbf5…` (0 diffs); OFF 31 segue `7f53cd2e…`/`634fabfe…`
(0 diffs); gate default 10 d `05038490…`; `sim_unit_tests` 473/473 (21.492
asserções; +2 casos do bloco vazio/save v9). Sem merge/push.


## 60. Doutrina

- **Nada calibrado.** O diff de `gdextension/src/sim/sim_constants.h` no range
  só acrescenta `kInputCoverageUnavailable = 0.5` (limiar do desenho
  §17.14.7, "<0,5") e `kDerivedDemandDepth = 12` (o mesmo teto do seed); os
  dois comentários dizem "não calibrado contra o gate". Nenhum limiar de gate
  foi alterado.
- **`decisions.json`:** já modificado no worktree **antes** deste QA
  (` M docs/economy_ai/decisions.json`; SHA-256
  `339283D46F8C6197CC54A9B1D9F1580E8575B94465E750AC46C0B31B4D83F2DD`, 6.136
  linhas). Nenhum dos 16 commits nomeados o toca; este QA não o alterou e ele
  **não entra no commit**. É artefato de `economy_ai_test.gd` quando
  `OPENGS_TMP` não está setado.
- **`project.godot`:** intocado no range. **`data/definitions/`:** o range
  muda `rework.json`, `_sources.json`, `goods_consumption_shares.json` e
  `ports_2026.json` (flip da ESCALA/G5/B1 já commitados); este QA não tocou
  em nada.
- **Trailers:** 16/16 commits nomeados têm
  `Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>` **exato**; o
  `Claude-Session` aparece em 16/16, mas com **`session_` (underscore)** em vez
  de `session/` (barra) — o mesmo desvio já registrado na Seção 6. O commit
  deste QA usa a forma canônica (barra).
- **Docs × código:** os números do §17.16.5 (c9) e do §17.16.6 (c10) batem com
  os artefatos; a contagem de fosfato (447/93/2.611) bate com
  `deposits.json`; o §17.16.6 declara os limites do raw (não nomear as 42, não
  separar b2 de D-126). Nada inventado.

## 61. Achados por severidade

| Sev. | Achado | Evidência |
|---|---|---|
| **Alta — RESOLVIDA (07/12/2026, `8cdd4e6b`)** | RT do mundo default a 31 d falhava no save/load (`service_business_count` 0 vs 12; 31,59 vs 36,03/36,75 MB; `bop.ca.AFG`, `arrears_service`). Não era das 3 flags (`day0_goods=0`) nem da cauda agregada (`service-tail=0` também falhava). Causa: `read_services` tratava listas vazias como save v9 e re-semeava; fix usa a presença do bloco (sem mudança de formato). Pós-fix: default 31 `6a572cd0…`/`a275821f…` (0 diffs). | `qa7_rt_off31.out`, `qa7_rt_def31_notail.out`; §59; pós-fix `r6fix_rt_default31_after.out` |
| **Média** | Critério do §17.16.6 é post-hoc e a barra substituta (realização do fertilizante, 1,35%) não tem limiar numérico; exige ratificação do dono. | §57; `qa7_combo10_on90_summary.json` |
| **Média** | Sinal de um dia + reabertura de 10 d/caixa pode hibernar capacidade num vale curto; 365 d do default pós-flip não medido. | §57; código `industry_investment.cpp` |
| **Baixa** | Mina de receita zero (`margin_sample` NaN) não entra no shrink mensal e, com a isenção, não hiberna: casco com `jobs`/`workers`, sem produção. Sem caso medido. | §58; `investment_endogenous.h` |
| **Baixa** | `Claude-Session` com `session_` (underscore) em 16/16 commits. | §60 |
| **Info** | 42 fosfato + 60 urânio + 1 chumbo; 60 urânio sem consumidor fica fora do gate por declaração. | §55; `goods_combo10_on90.json` |
| **Info** | `matched` do fertilizante inclui a compra diária direta da lavoura (saque de estoque), não só o matching do comércio. | §56; `agriculture.cpp` |
| **Info** | RT ON 2 d: pico do processo monitorado 0,60 GB; o pico confiável do mundo é o do 90 d (3,32 GB). | `qa7_rt_on2d.out.guard.log` |

## 62. Chaves a flipar e régua pós-flip

Chaves exatas em `data/definitions/economy/rework.json` (nenhuma delas foi
flipada nesta tarefa):

```json
"day0_goods": true,
"ports_day0": true,
"external": { "port_budget": true }
```

As três `*_note` correspondentes precisam ser reescritas (hoje dizem
"permanece false"). Não há outras chaves: `ports_day0` e `port_budget` já
existem; `external.port_budget` é a única sub-chave.

Régua pós-flip:

1. **Novo default com indústria:** rodar 10 d com o `rework.json` já flipado
   (default + as 3) e registrar a nova `trajectory_sha256`. **Não medida nesta
   tarefa** (o flip é proibido); não reutilizar `b0d2a9c5` como default.
2. **Legado explícito:** manter `b0d2a9c5` (default pré-flip, `day0_goods=0`,
   `ports=0`) e `d5365133` (tudo OFF) como pins nomeados, sempre com flags
   explícitas.
3. **RT:** manter `7f53cd2e`/`634fabfe` (OFF explícito) e
   `46b06a7a`/`f933cbf5` (ON 2 d — este **já inclui** as 3 flags, é o RT
   pós-flip). Depois de corrigir o achado 61.1, acrescentar um RT de 31 d do
   default pós-flip.
4. **Gate:** 90 d do combo10 com o default flipado, repetindo §17.16.3/
   §17.16.6, e a barra declarada do fertilizante.

## Anexo H — Comandos e artefatos desta seção

| # | comando (resumo) | artefato |
|---|---|---|
| 1 | `cmake --build gdextension/build-debug` e `.../build-unit-tests --target sim_unit_tests` | `ninja: no work to do`; `qa7_unit2.out` |
| 2 | `run_locked.ps1` DEFAULT 10 d (`qa7_default10.args`) | `qa7_default10.{out,err,guard.log}`, `qa7_default10.json` |
| 3 | `run_locked.ps1` LEGADO 10 d (`qa7_legacy10.args`) | `qa7_legacy10.{out,err,guard.log}`, `qa7_legacy10.json` |
| 4 | `run_locked.ps1` RT OFF 31 (`qa7_rt_off31b.args`) | `qa7_rt_off31b.*`, saves/status `qa7_rt_off31b_*` |
| 5 | `run_locked.ps1` RT ON 2 d (`qa7_rt_on2d.args`) | `qa7_rt_on2d.*`, saves/status `qa7_rt_on2d_*` |
| 6 | `run_locked.ps1` combo10 90 d (`qa7_combo10_on90.args`) | `qa7_combo10_on90.{out,err,guard.log}`, `qa7_combo10_on90_raw.json` |
| 7 | `qa7_c10_summary90.py` + `ilo_fix_post90.py` | `qa7_combo10_on90_summary.json`, `qa7_combo10_on90_ilo.json` |
| 8 | RT default 31 d (`qa7_rt_off31.args`) e `--service-tail-aggregate=0` (`qa7_rt_def31_notail.args`) | `qa7_rt_off31.*`, `qa7_rt_def31_notail.*` (achado 61.1) |
| 9 | contagem de `deposits.json` | fosfato 447/93/2.611 |

> Não executado: bateria headless de 111 casos (proibida nesta tarefa); gate
> de 365 d; default pós-flip de 10 d (o flip não foi feito); capturas de
> UI/mapa (sem mudança visual); nenhum flip, merge, push, stash, reset ou
> `checkout --`.

---

# Fecho da leva R6 — veredito de merge (09/12/2026)

Esta seção fecha a leva. Todos os números abaixo já foram medidos nas
seções 1-7 deste documento e nos relatórios irmãos (`docs/economy/rework/qa/qa_faseb.md`,
`qa_r5g.md`, `qa_r6a.md`, `qa_r6bcd.md`). Para escrevê-la **nada foi
re-executado**: sem Godot, sem lock, sem rodada nova. O que não foi medido
aparece na seção 65 como residual nomeado, não como resultado.

## 63. Veredito em dois níveis

| Nível | Veredito | Resumo |
|---|---|---|
| (a) DEFAULT-OFF | **APTO PRO MERGE** | OFF byte-idêntico, suíte 508/508, trailers completos, conservação limpa; dono autorizou em 09/12 |
| (b) FLAGS ON | **AINDA NÃO default — maturando** | Passa nos gates duros (N, colheita, ILO, energia), mas fert, gás e frete/valor ainda fora do alvo |

### 63.1 DEFAULT-OFF: apto pro merge

- OFF **byte-idêntico**: `trajectory_sha256` `498bd2fd`.
- Suíte headless **508/508**.
- **40 commits** desde 08/12 auditados com trailers (`Co-Authored-By` +
  `Claude-Session`), **0 faltando**.
- Conservação de recursos limpa.
- O dono **AUTORIZOU o merge com as flags OFF em 09/12**.

### 63.2 FLAGS ON: ainda não default — maturando

| Indicador | Medido | Alvo / critério | Situação |
|---|---|---|---|
| Fertilizante casado | **23,5%** | — | 76,4% travado por caixa → leva pós-merge "pagador por ator" |
| Gás residual | **51,4%** | — | residual, não bloqueante |
| Frete/valor | **39,09%** | ~25% | **investigar** |
| N d31-d90 | **11,128 Mt = 36,2%** | 36-49% | **PASSA** |
| Colheita | **434,233 Mt** | barra do §17.16.6 | **PASSA** |
| ILO | **179/179** | 100% | ok |
| Food | **21/179** | — | **melhor que OFF** |
| Conta de energia | **3,141% do PIB** | 2-5% | **PASSA** |
| Gate | `gate_ok` | — | ok |
| Conservação | ok | — | ok |
| Drift | **0,0088** | — | dentro da faixa |
| Diagnósticos | inertes | — | traj `609e0963` idêntica |

Leitura: os gates duros do plano (N, colheita, ILO, energia) passam; o que
segura o flip é qualidade de mercado (fert, gás) e a ratio frete/valor. Por
isso: merge do default-OFF agora, flags ON continuam maturando.

## 64. Pins finais

| Cenário | Hash(es) | Observação |
|---|---|---|
| OFF default 10 d | `498bd2fd` | pin do default-OFF |
| Legado 10 d | `ebbce590` | reproduzível; ver 64.1 |
| RT OFF 31 | `80b5d251` / `c10220ab` | par traj/save, mesma ressalva do 64.1 |
| RT default 2 d | `d0b819e5` / `9c42ee27` | par traj/save |
| RT default 31 d | `0029f7a1` / `5ae5dc74` | load-diff declarado: `cities[166].pop.labor.students` ~1 ulp |

### 64.1 Legado: re-baseline justificado por dado

O legado 10 d passou de `d5365133` para **`ebbce590`** (reproduzível). Causa
provável: a **re-âncora do frete `725814df`** muda tarifas globalmente,
**inclusive no caminho legado** — timeline: `d5365133` foi reproduzido pela
última vez em **07/12 21:19**, antes do frete. A hipótese **D-132** foi
**REFUTADA** como causa (é flag-gated). Fica registrado como re-baseline
justificado por dado, com essa atribuição; os pares RT OFF 31 e RT default 31
carregam a mesma ressalva.

## 65. Residuais nomeados

| Residual | Estado | Nota |
|---|---|---|
| c6 top10 composição | aberto | CHN-XIA/CHN-HAN vêm do dado do seed |
| `private_plants` vazamento | **~1.652/d5** | flag OFF; não afeta o default-OFF |
| `power_grid_v1` | **inexistente no código** | 0 ocorrências; D-133 pendente |
| `0xC0000005` | 1x, **não reproduzido** | sem reprodução, sem artefato |
| Determinismo 2×90 d | **não rodado** | não executado nesta leva |
| Aéreo | sem perna no núcleo | tarifa pronta; R8 |
| S=0,483 / frete / tarifa | ratificados | sob delegação, com latitude do dono |
| Drift +0,9% | crédito **D-126** | comportamento, não vazamento |
| Incidente sonda-365d | **interrompida, sem artefato** | não usar como evidência |
| `ee0b8cf1` | órfão | conteúdo preservado no `ESCALA_desenho` |
| N-IFA-cheio | pendente | confirmação no 365d da fila |

## 66. Doutrina do fecho

- Duas perguntas separadas: "pode mergear o default-OFF?" (sim, autorizado) e
  "as flags ON viram default?" (não, ainda maturando). Não misturar as duas.
- Hash novo sem causa medida vira **re-baseline justificado por dado**, com a
  atribuição escrita (64.1) — nunca "ajuste silencioso".
- Residual nomeado é entregável; residual escondido é dívida.
- Nada desta seção foi re-executado; qualquer número novo exige rodada nova e
  seção própria.

## 67. Fecho da leva flags

**Veredito: PASSA — 8/8.** O gate de 90 d com as três flags default-ON
(`external.b2b_v1`, `power_fuel`, `power_bybuilding`) mede o mesmo mundo que o
`tarifa_on90` (`trajectory_sha256` 609e0963… idêntico): virar default não mudou
comportamento — o flip só troca o fallback compilado de `false` para `true` (um
`false` explícito continua desligando; `rework_defaults_test.gd` OK). Merge na
`main` `d09bcc89`; `sim_unit_tests` 601/601; sonda default 10 d: `trajectory`
81419461 (antes 498bd2fd), drift 0,004766, 0/0/0.

| critério | medido (ON, 90 d) | veredito |
|---|---|---|
| `gate_ok` / `stalled_days` | true / 0 | PASSA |
| violações / falências | 0 / 0 | PASSA |
| `balance.invariant.ok` | true (residual 5,7e-6; soma fin. 1,07e-4) | PASSA |
| N d31–90 | 11,128 Mt = **36,24%** de 30,71 (piso 36%) | PASSA no piso |
| conta de luz (%PIB implícito 11,5147 B) | **3,141%** (banda 2–5) | PASSA |
| ILO | **179/179**, 5,6036% | PASSA |
| comida v2 abaixo de 0,975 | **21/179** (limite 28) | PASSA |
| colheita d1–90 | **434,466 Mt** | PASSA |
| hash × `tarifa_on90` (HEAD `685836da`) | **609e0963…** idêntico | PASSA |

Ressalvas (fora do 8/8): frete/valor **39,09%** vs alvo ~25%; gás **+107,85 Mt** de
saldo em estoque no d31–90 e subemprego **22,21%** da força de trabalho; o bloco
`b2b` do artefato é **snapshot do d90**, sem série. Fonte: `G:/opengs_tmp/r6/flagson_verdict.md`.
