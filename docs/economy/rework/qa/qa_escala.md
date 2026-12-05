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
