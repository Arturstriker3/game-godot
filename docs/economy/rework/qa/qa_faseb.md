# QA Independente — Fase B (b1 + calibração + ICP + b2)

- Worktree: `G:/projetos/opengs-wt-r6`
- Branch: `rework/r6-trabalho`
- HEAD auditado: `cd90a06a792c0240c49458e2dcf22703204e98bd` (2026-12-04 13:23:27 -0300)
- Auditor: qa-docs (DeepSeek Flash), independente
- Data: 2026-12-04
- Escopo: fecho da Fase B. Evidência do t8 reutilizada; **um único re-run** (RT OFF 31 d) executado nesta sessão.

## Ferramentas e comandos

- Godot: `C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe`
- Lock de execução: `G:\opengs_tmp\opengs_godot_test.lock`
- Temporários: `G:\opengs_tmp\r6\`
- Runner com lock: `G:\opengs_tmp\r6\run_locked.ps1` (adquire o lock, roda o Godot, libera no `finally`)
- DLL carregada: `gdextension/bin/economy_gdextension.windows.template_debug.x86_64.dll` (build 04/12/2026 12:31; HEAD é só documentação desde então)

## Vereditos

| # | Item | Veredito |
| --- | --- | --- |
| 1 | Commits da fase b (trailers, diffs coerentes) | **APROVADO COM RESSALVA** (cosmética) |
| 2 | Flags (nenhum flip) | **APROVADO** |
| 3 | OFF intocado (OFF 10 d + RT OFF nos pins) | **APROVADO** |
| 4 | Implementações vs desenhos (D-FB-01..16 e D-FB2-01..15) | **APROVADO COM RESSALVA** (cosmética) |
| 5 | Conservação (dois fixes com prova negativa; suíte 375/375; assert t16) | **APROVADO** |
| 6 | Round-trips (RT ON 31 bit-exato; bloco por prédio) | **APROVADO** |
| 7 | Caracterizações vs artefatos (90 d; 365 d; drift) | **APROVADO** |
| 8 | D-083 (hibernação de minas; mothballs/falências) | **APROVADO** |
| 9 | Achados declarados nos docs (capex, ICP neutro, b2, gap) | **APROVADO** |
| 10 | Veredito geral (pronto para síntese do flip?) | **APROVADO COM RESSALVAS** |

---

## Item 1 — Commits da fase b (trailers, diffs coerentes)

**Status: APROVADO COM RESSALVA (cosmética)**

- 26 commits no intervalo `47d616ef^..cd90a06a` (desenho b1 até o fecho b2). Amostragem de diffs do t8: commits separados por assunto (núcleo, testes, save, docs), sem mistura de flip/merge.
- `cd90a06a` é só documentação (`docs/economy/rework/FB2_desenho.md`, `R6_plano.md`), coerente com o fecho.
- Conferência de trailers refeita aqui: **todos os 26** contêm as duas linhas exatas (`Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>` e `Claude-Session: https://claude.ai/code/session/015K1t1hkbGLS1SJrL54f2Jm`).
- **Ressalva:** 4 commits b2 têm uma linha em branco **entre** os dois trailers (`cbf9a0db`, `0a38c289`, `646fb123`, `9955e7de`). As linhas estão presentes e são as últimas não vazias, mas o bloco não é parseável por `git interpret-trailers` (o `%(trailers:key=...)` não os reconhece nesses 4). Efeito cosmético; nenhum conteúdo de commit errado.

Evidência:

```
git rev-list 47d616ef^..cd90a06a          -> 26 commits
git log -1 --format='%B' <hash>          -> trailers presentes nos 26
```

## Item 2 — Flags (nenhum flip)

**Status: APROVADO**

- `data/definitions/economy/rework.json` no HEAD: `investment_endogenous=false`, `services_demand=false`, `informality_endogenous=false`, `underemployment=false`.
- `basket_split=true` é o flip do R6a (03/12), **anterior** à fase b; não foi tocado.
- No intervalo da fase b o único commit que altera `rework.json` é `9d110ea2`, e o diff é **aditivo** (`investment_endogenous` + nota), sem mudar flags existentes.
- Nenhum commit com "flip" no intervalo (`git log --grep=flip 47d616ef^..cd90a06a`).

## Item 3 — OFF intocado (OFF 10 d + RT OFF nos pins)

**Status: APROVADO**

- **OFF 10 d** (t8, re-rodado no HEAD): `G:\opengs_tmp\r6\qa_off10.log` e `qa_off10_probe.json`; `trajectory=d5365133…`, `final_day=10`, `stalled=0`, `invariant_violations=0`, `drift=-0,003502`, comida v2 `0/179`.
- **RT OFF 31 = 30+1** (**único re-run desta sessão**, no HEAD e sob o lock): comando exato e saída abaixo.

```
powershell -NoProfile -File G:\opengs_tmp\r6\run_locked.ps1 `
  -Exe "<Godot_v4.7.2-stable_win64.exe>" `
  -Args @("--headless","--disable-crash-handler",
          "--path","G:/projetos/opengs-wt-r6",
          "--script","res://tools/economy_save_load_roundtrip_test.gd","--",
          "--days=31","--save-at=30",
          "--people-cohorts=0","--people-maslow=0","--people-tfr=0",
          "--people-employment=0","--people-education=0","--people-migration=0",
          "--underemployment=0","--informality-endogenous=0","--services-demand=0") `
  -Log "G:\opengs_tmp\r6\qa_faseb_rt_off31.log"
```

```
[lock] adquirido: G:\opengs_tmp\opengs_godot_test.lock (PID 2988)
[roundtrip] load diff: nenhum
[roundtrip] direto 31d  save=215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911 (40.81 MB)
                         status=634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c
[roundtrip] split 30+1d save=215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911 (40.81 MB)
                         status=634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c
[roundtrip] bloco investment_industry: 0 bytes, 0 plantas
[roundtrip] OK: save no dia 30 + continuar até 31 == rodar 31 dias direto (0 diffs).
[lock] liberado.
EXIT=0
```

- Pins **byte-iguais** ao esperado: save `21574544…`, status `634fabfe…`, 0 diffs, tamanho 40,81 MB. O fix `49bf4690` (chave industrial aditiva só quando verdadeira) preservou o pin OFF, como projetado.
- Artefatos: `G:\opengs_tmp\r6\qa_faseb_rt_off31.log`, `qa_faseb_rt_off31.wrapper.log`.

## Item 4 — Implementações vs desenhos (D-FB-01..16 e D-FB2-01..15)

**Status: APROVADO COM RESSALVA (cosmética)**

- Desenhos: `docs/economy/rework/FB_desenho.md` (16 decisões `D-FB-01..16`) e `FB2_desenho.md` (15 decisões `D-FB2-01..15`).
- Código: `gdextension/src/sim/investment_endogenous.h`, `investment_industry.h`, `industry_investment.cpp`, `investment.cpp`, `sim_constants.h`. As decisões aparecem citadas no código (`D-FB-01..09,13,16`; `D-FB2-01..05,07..09,12,15`).
- Constantes do núcleo conferem com a calibração C adotada (`ca8b577a`, §8.6 de `FB_desenho.md`):

| parâmetro | valor no código (`sim_constants.h`) |
| --- | --- |
| EMA | `kServiceInvestmentEmaAlpha = 1.0/30` |
| min. observações | 15 (serviço) / 30 (indústria) |
| gatilho | margem `0.06` E unmet `0.08` |
| retenção | `0.60` |
| fila | 8 (serviço) / 16 (indústria) |
| depreciação | 4%/ano equipamento, 2%/ano estrutura |
| manutenção | `0.50` |
| saída | margem `-0.05` por 6 meses → encolhe `0.10`/mês |

- **Ressalva (a mesma do t8):** a tabela original de decisões de `FB_desenho.md` (D-FB-03/04/07) ainda mostra os valores **pré-calibração** (retenção 50%, gatilho 8%/10%) e não tem anotação inline apontando para a calibração C (60%, 6%/8%, K=16). A §8.6 documenta o adotado, então é cosmético.

## Item 5 — Conservação (dois fixes com prova negativa; suíte 375/375; assert t16)

**Status: APROVADO**

- Dois fixes de conservação na fase b, cada um com prova negativa no teste C++:
  - `870b5663` — leilão do fechamento industrial registra `bank_money_delta`. Teste "fechamento industrial com leilao conserva dinheiro bancario"; sem o fix falha exatamente pelo valor do claim.
  - `fc8e3da4` — distribuição não cria dinheiro quando a depreciação passa do lucro. Teste "depreciacao industrial nao cria dinheiro na distribuicao": sem fix `government_budget=-500` e `money_total=+500`; com fix `0` e `0` (`FB2_desenho.md` §7.3).
- Suíte C++ completa no HEAD: `G:\opengs_tmp\r6\qa_suite_head.log`

```
[doctest] test cases:   375 |   375 passed | 0 failed | 0 skipped
[doctest] assertions: 13890 | 13890 passed | 0 failed |
[doctest] Status: SUCCESS!
```

- Assert t16 industrial presente e exercitado: `gdextension/tests/test_investment_industry.cpp:391` ("t16 industrial acusa livro acima de receita + caixa"), com `city.industry_t16_violations == before + 1`.

## Item 6 — Round-trips (RT ON 31 bit-exato; bloco por prédio)

**Status: APROVADO**

- RT ON 31 = 30+1 (`G:\opengs_tmp\r6\fb2_rt_on31_final.log`), exit 0:

```
[roundtrip] load diff: nenhum
direto 31d  save=05026b40faeb8aa605ab92623048f3917e0d56a3aec7a6cb49df3b1742b6a4b6 (44.64 MB)
            status=1a41ebf79276df1b3a74cab62d517f7b12e23d537344a617f4e004f58ab70a77
split 30+1d save=05026b40… (44.64 MB) status=1a41ebf7… (0 diffs)
[roundtrip] bloco investment_industry: 174025 bytes, 861 plantas
```

- Bloco por prédio presente e não vazio no ON (174.025 bytes / 861 plantas); OFF grava **0 bytes / 0 plantas** (ver Item 3), coerente com o save aditivo.
- Coerente com o desenho (bloco aditivo, load antigo semeia do estado atual).

## Item 7 — Caracterizações vs artefatos (90 d; 365 d; drift)

**Status: APROVADO**

- Artefatos reabertos com `qa_90.js` / `qa_drift.js` (`G:\opengs_tmp\r6\`):

| run | artefato | trajetória | drift fim | violações | travados |
| --- | --- | --- | --- | --- | --- |
| OFF 10 d | `qa_off10_probe.json` | `d5365133…` | -0,003502 | 0 | 0 |
| ON 90 d (C) | `fb2_on90_final.json` | `c2097284…` | -0,002447 | 0 | 0 |
| ON 365 d | `fb2_on365.json` | `84bd0f8c…` | +0,006053 | 0 | 0 |

- Drift 365 d **oscilante (mean-reverting), não monotônico**: 182 dias ↑ / 182 ↓ / 0 iguais; maior sequência de alta 7 dias; drawdown máximo 0,4118% de `money_start`; pico +0,006220. Série amostrada a cada 15 d sobe e desce em torno de zero (ex.: dia 31 `-0,004227`, dia 211 `+0,005061`, dia 365 `+0,006053`).
- `money_start=6.554.910.216,59`; `money_end` 90 d `6.538.873.440,10` e 365 d `6.594.584.790,70`.

## Item 8 — D-083 (hibernação de minas; mothballs/falências)

**Status: APROVADO**

- Empírico nos artefatos ON (via `qa_90.js`):

| run | mothballs | reopens | auctions | auctions_unsold | liquidations | layoffs | plantas hibernadas | produtos |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 90 d | 34 | 0 | 0 | 0 | 0 | 23 | 24 | 6 |
| 365 d | 66 | 0 | 0 | 0 | 0 | 29 | 39 | 8 |

- Rota exercitada e testada: `TEST_CASE("FB2: D-083 mina ociosa hiberna sem apagar divida")` (`test_investment_industry.cpp:250`) e `kIndustryInvestmentIdleDays=30` no núcleo.
- Sem reabertura/leilão/liquidação nos dois horizontes; falências de plantação dentro do esperado do canal.

## Item 9 — Achados declarados nos docs (capex, ICP neutro, b2, gap)

**Status: APROVADO**

Leitura rápida de coerência entre documentos (sem re-derivar):

| achado | onde está | conteúdo |
| --- | --- | --- |
| capex equilibra **1,3–2,5×** o emprego formal de negócios | `FB_desenho.md:47-49, 431` | teto generoso 4,5–5×; o gargalo é o orçamento de investimento, não o capital |
| **ICP neutro no longo prazo** | `R6b_desenho.md:1000-1011` | 365 d: ILO global 5,478% → 5,490% (+0,012 p.p.); informalidade 89,961% → 89,939% (-0,022 p.p.); diferença de composição/margem, não de alavanca de emprego |
| **b2 = +1–5%** da base formal de serviço | `FB2_desenho.md:435-439` | 8–40 mil vagas sobre 769 mil formais; arredondamento diante do gap |
| **gap 59–73× = escala da massa de demanda** | `FB_desenho.md:412`; `FB2_desenho.md:52, 439` | gap de demanda (B2B, governo, exportação, consumo final), não de capex; o canal não fecha o gap |

- Os quatro achados são consistentes entre si e com os números dos artefatos (itens 7 e 8).

## Item 10 — Veredito geral

**Status: APROVADO COM RESSALVAS — pronto para a síntese do flip (sem executar flip/merge)**

- Núcleo: conservação fechada, suíte 375/375 (13.890 asserts), t16 ativo, dois fixes com prova negativa.
- Compatibilidade: OFF byte-igual nos dois caminhos (10 d `d5365133`, RT `21574544/634fabfe`); ON bit-exato (`05026b40/1a41ebf7`) e drift oscilante sem violações em 90/365 d.
- Nenhum flip, merge, reset, clean, stash ou push nesta auditoria.

**Ressalvas registradas (não bloqueiam o fecho):**

1. `FB_desenho.md` mantém a tabela original de decisões sem anotação inline das constantes da calibração C (cosmético; §8.6 documenta o adotado).
2. 4 commits b2 (`cbf9a0db`, `0a38c289`, `646fb123`, `9955e7de`) têm linha em branco entre os dois trailers (cosmético; ambos presentes).
3. **Observação contábil:** em 365 d, `delta_end - sumEmission - sumBankMoney = -16.732.258,88` (resíduo de −16,7 M) não é reconciliado apenas com `r3_diag`; porém `invariant_violations=0` e `stalled_days=0` em 90 d e 365 d. Registrado como observação para leva futura, não como violação.

## Testes executados nesta sessão

| o quê | comando | resultado |
| --- | --- | --- |
| RT OFF 31 = 30+1 no HEAD, sob lock | `run_locked.ps1` (Item 3) | **EXIT=0**, pins `21574544/634fabfe`, 0 diffs |
| Extração/leitura de artefatos | `node qa_90.js`, `node qa_drift.js`, `node qa_inspect.js`, `Get-FileHash` | leitura apenas |

Não re-executados (evidência do t8, conforme briefing): suíte 375/375, OFF 10 d, ON 90/365 d, RT ON, drift, D-083.
