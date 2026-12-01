# R5 — Pessoas: plano de implementação (rev2)

> Branch `rework/r5-pessoas`, worktree `G:/projetos/opengs-wt-r5`, base **`5de25c15b2a7e242e9a528cc47b4576467c8a744`**
> (`rework/r4-precos`, R4c2). `main` na abertura = **`931bccb26a203ff57a80a8650ee2a0857052279a`** (R3, sem R4).
> `rev1` = `68f8f69a`; `rev2` corrige os 39 achados do QA (`G:/opengs_tmp/qa_r5_plano.md`:
> 1 CRÍTICO, 8 ALTO, 22 MÉDIO, 8 BAIXO) — mapa achado→correção em §0.3.
> Spec: `REWORK_spec_mestre.md` §12 (R5), §1.1, §4 e §7. **Nenhuma linha de código de sim neste documento.**
> Regra de ouro: nada de número inventado — onde o dado não existe, o sistema declara a ausência.

## 0. Normativo do R5 (transcrição do dono)

> "R5 — pessoas: coortes 8×5×2; demografia TFR/calibração/modificadores; Maslow; emprego
> persistente; escolaridade real; migração recalibrada."

Detalhamento normativo recebido, item por item (é o texto que vale; o resto deste plano
implementa, não reinterpreta):

| # | Item | Norma |
| --- | --- | --- |
| **1** | **Coortes** | 8 faixas etárias × 5 estratos de renda × gênero, **por região**. Estratos nomeados **Vulneráveis / Classe baixa / Classe média / Classe média alta / Elite** (pt/en/es). Escolaridade vira **atributo da coorte**. A renda **EMERGE** (unifica as duas classificações atuais). Cultura/religião/política = **distribuições da população regional** (semeadas de censos/Pew), **não** dimensões de coorte. **Sem "famílias".** Escala **16,7%** mantida. |
| **2** | **Consumo** | Hierarquia de **Maslow**: comida → moradia → serviços básicos → conforto → luxo, fatias **elásticas à renda**. **Morre o rateio compulsório de 45% para serviços.** Reserva de segurança da poupança = **6 MESES de cesta** (era 10 anos). Dívida de família (campo morto) **apagar**. Provisórios documentados **mantidos** (renda externa de subsistência; imposto flat) até a política. |
| **3** | **Demografia** | Nascimentos por **TFR × mulheres em idade fértil** (dado existe). Mortes CDR com **pesos etários + excesso por fome** (mantidos). Projeção ONU = **cenário NEUTRO** com **modificadores vivos** (renda/educação/urbanização → fecundidade; segurança alimentar/saúde → mortalidade). **Expectativa de vida por país** como métrica derivada. |
| **4** | **Trabalho** | Emprego **PERSISTENTE** nas coortes (pêndulo com memória: contratações/demissões; hibernação/fechamento demite; recolocação por taxa mensal; desemprego com história). Fazenda fora de safra / planta hibernada **não empregam** (desemprego sazonal real). Escolaridade inicial semeada de **UNESCO/Barro-Lee**. Matrícula por **prêmio salarial** mantida. **CORRIGIR** o bug do prêmio salarial invertido em país pobre. Taxa de **desemprego agregada por região/nação** no status. Migração interna **RECALIBRADA** com âncora real de urbanização (hoje 0,0003%/não se muda ninguém). Migração internacional **fica para a política**. |

> **Nota de fonte (rev2).** O `REWORK_spec_mestre.md` **não existe em nenhum dos dois worktrees**
> (`opengs-wt-r5` e `opengs-game`): a transcrição acima não pode ser conferida verbatim contra o
> arquivo. O que se pode conferir é a cobertura item a item e a coerência com o código — é o que
> este plano faz. Se o dono tiver o texto, vale o dele.

### 0.1 Fora do R5 (anotado, não perdido)

| Item | Situação | Encaminhamento |
| --- | --- | --- |
| **Fuga para o subemprego endógeno** | Aprovado 26/11 no spec §4, **não listado** no §12-R5 | **Proposta: sub-fase opcional R5x** (ou fase própria). **Pergunta ao dono** (§8-Q4). |
| **Fusão `firm_cash` + `service_cash`** e **Empresas nomeadas** | Outro item do spec, não é R5 | Fica para a fase do item de empresas. R1a já criou o `private_cash` com sub-saldos; a fusão é decisão separada. |
| **Pensão / seguro-desemprego / ações** | Política | Não entra: R5 só cria o **estado** de desemprego com história (que a política vai ler). |
| **Migração internacional** | Política | `phase_migration` continua só interna (região↔polo, cidade↔cidade). |

### 0.2 Decisões de desenho deste plano (pré-aprovação do dono)

São as escolhas que **não** estão fechadas pelo normativo; ficam explícitas para o dono
vetar antes do código (§8 tem a lista curta).

| ID | Decisão | Por quê |
| --- | --- | --- |
| **P1** | As 8 faixas são **0-14, 15-24, 25-34, 35-44, 45-54, 55-64, 65-74, 75+**, derivadas do WPP (`WPP2024_PopulationByAge5GroupSex_Medium.csv.gz`, pinado por SHA-256 no `age_structure_2026.json.files`). | Mapeamento **exato** dos grupos de 5 anos. O CSV cru é **gitignored** (`tools/build_age_structure.py:11`); o que está versionado é o JSON de 5 faixas. O R5a precisa **estender o builder** e versionar `age_structure_8bands_2026.json` (mesma fonte, mesmo SHA). Sem esse arquivo, `cohorts_ready = false` em todo mundo (caminho legado). |
| **P2** | O estado é **40 células** por pool = 8 faixas × 5 estratos; o gênero é **split dentro da célula** (`people`, `female`), não uma terceira dimensão do array. | Consumo é a fase cara (`income` 0,767 ms/dia contra `labor` 0,103 ms/dia em A0) e **não há mecanismo de gênero** em cesta/salário. 40 células × 64 B = **2.560 B/pool** (§3.1). |
| **P3** | `kMaxNeedsLevels` **não** cresce de 3 para 5 na primeira rodada: os 5 degraus de Maslow são um **eixo novo** (`maslow_spend[5]`, `maslow_level[5]`) e os 3 níveis antigos (`level_spend/level_cap/needs_level`) continuam com o sentido atual. O mapeamento degrau→máquina existente está na tabela do §2.2. | A UI lê `needs_level` (`core/ui/screens/population_screen.gd:508`) e o status publica `income_level_share[4]`. Crescer o array muda contrato de tela fora do escopo do R5. |
| **P4** | As chaves de status existentes (`income_strata`, `stratum_population`, `income_level_share`, `age_bands`, `labor.*`) passam a ser **projeções derivadas** das coortes, com o **mesmo tipo e tamanho**. | Testes e telas leem essas chaves; o R5 não pode quebrá-las (`strata_test`, `labor_market_test`, `economy_world_test`, `population_age_test`, `services_test`). |
| **P5** | O flag de cada sub-fase é **independente** e o compilado é **OFF** (`PeopleRework{}`), como `ExternalRework`/`PricesRework`. | Um mundo sem `definitions` mantém a regra de hoje, bit a bit. |
| **P6** | A **âncora de migração** é um **horizonte declarado de convergência** para a trajetória de urbanização, **não** um número de fluxo. | O `urban_share` já vem do dado no dia 0 (`Region::urban_share`, carga em `economy_sim.cpp:136-142`) — ancorar "no mesmo dado" daria fluxo zero por construção. |
| **P7** | O **TFR usa `k` por nação** (dado derivado do próprio arquivo), não uma constante mundial. | Medido: com a mediana mundial, o CBR do dia 0 erra **p50 6,49% / p95 17,54% / máx 44,32%** (QAT). Com `k` por nação a igualdade é **identidade por construção**. Ver §2.3 e o anexo aritmético. |
| **P8** | A migração é **duas camadas**: alvo **nacional** (trajetória, dado) e fluxo **regional** (mecanismo, rateio declarado). | `urban_share` é nacional e o fluxo é entre pools regionais; misturar os dois níveis (como a rev1 fazia) não tem coordenador nacional. Ver §2.6. |
| **P9** | Os **modificadores** de fecundidade são desvios em torno do **próprio dia 0** do modelo, não em torno da trajetória WPP (que não traz renda/educação). Default **desligado** (`expoentes = null` ⇒ TFR = WPP puro). | O WPP Medium **já embute** tendências de renda/educação/urbanização; aplicar modificadores "por cima" conta a transição duas vezes. Ligados, os expoentes são ajustados no laboratório para fechar o alvo de 2100, e o gate roda **OFF** (réplica pura do WPP) e **ON** (banda declarada). |

### 0.3 Correções da rev2 — achado do QA → resolução

**CRÍTICO**

| ID | Achado | Correção na rev2 |
| --- | --- | --- |
| **K1** | Gate D inatingível: `k` global mediano erra p50 6,49% / p95 17,54% contra meta 1%/5%. | Adotado **`k` POR NAÇÃO** (P7): `k_tfr` é derivado do próprio arquivo no builder e gravado no dado (fonte declarada). O gate D vira **identidade por construção** (erro ≤ 1e-9), e a dispersão de `k` + o erro que a constante mundial produziria são **publicados como diagnóstico**. A fórmula da rev1 também estava errada por um fator 12 (anual × mensal) — corrigida em §2.3. |

**ALTO**

| ID | Achado | Correção na rev2 |
| --- | --- | --- |
| **A1** | Gate A reprova por construção (falências ≤3 × 12 no R4c1; comida 112 × 113). | Gate A usa **o pin vigente do mesmo horizonte, para todos os números** (sha, falências, comida, drift): R4c1 = 0/0/12 falências e **113/98/113** comida; `main` = 0/0/3 e 113/104/112; base = 365 d herdado `4735e47f` (12 falências, 113) e 10/90 medidos. §4.2/§4.3-A. |
| **A2** | Layout de coorte indefinido (40×80 células; 60×64 B; save 240×320/480; `bands:[5,5]`). | **Uma única variante** (P2): 40 células × 64 B; save `bands:[8,5]`, 9 números/célula = **360/pool**; tabela de memória e de save refeitas; as alternativas (gênero pleno, tudo-`double`) ficam listadas como **descartadas com o motivo**. §2.1, §3.1, §3.2. |
| **A3** | R5d-3 é no-op: a folha da fazenda fora de safra **já é 0** (`prices_cost.cpp:75-78`). | Item **removido**. A folha da fazenda com plano na entressafra já é 0 desde o R4a0 (D-096); o que falta é a **taxa agregada** refletir a sazonalidade. Fica só a hibernação (folha paga com `workers = 0`) e um gate de **regressão** para a fazenda. §1.5, §2.4. |
| **A4** | `demissões_extra` planta→célula não é computável (não há mapeamento planta→célula). | Mecanismo especificado com dado que **existe**: `building.workers` × `building.education_mix[3]` dá a demissão **por nível**; o nível é rateado entre as células do mesmo nível por `cell.employed / Σ employed(nível)`. Nada de número novo. §2.4. |
| **A5** | Migração nacional × regional misturada; "urbanização atual" indefinida. | **Duas camadas explícitas** (P8): alvo nacional medido como `Σ sim_pop / Σ population` por nação, fluxo nacional `(alvo − atual) × P_n / horizonte`, rateio regional **pro rata do estoque rural** e limitado por vaga. §2.6. |
| **A6** | `urban_share = -1` (169 nações) com expoente `c<0` ⇒ NaN; `renda_rel`/`ref` sem guarda. | Tratamento **`no_data` explícito**: `urban_share < 0` ⇒ fator 1,0 e `tfr_modifier.urban = "no_data"`; guardas `renda_rel ≥ 1e-6`, `ref > 0`; gate D inclui **"0 NaN"** em todos os números publicados. §2.3, §4.3-D. |
| **A7** | Maslow 5 × `kMaxNeedsLevels = 3` sem mapeamento. | Tabela **degrau → o que existe no código → o que muda** (§2.2), e a identidade contábil `Σ maslow_spend` fechada contra as linhas existentes. `level_*` continuam com 3. |
| **A8** | Fix do prêmio circular (1,30 por construção) e preso ao R5e. | O fix fica no **R5d** (não depende de D1); o piso passa a ser **por nível**, escalado pela razão que o modelo já calcula (`ratio[level]`), e o gate deixa de ser "prêmio > 1,15" (circular) e passa a ser **comportamental**: a escola abre e conclui, com **A/B contra a regra antiga** (que dá matrícula 0). §2.4, §4.3-E. |

**MÉDIO**

| ID | Achado | Correção na rev2 |
| --- | --- | --- |
| **M1** | `status_nation` **publica** desemprego (contagem + taxa por nível). | Texto corrigido: falta só a **taxa agregada** e a agregação por **região** — não "publica nada". §1.5, §3.3. |
| **M2** | Snapshot 81,4 MB atribuído ao v45; é D-101/**v25**. | O número vira "referência do v25 (D-101)"; a base de comparação é **o snapshot medido no R5.0** e o gate de save é **absoluto em MB**. §1.7, §3.2, §4.3-C. |
| **M3** | WPP "já no repo" — os 3 CSV são gitignored. | Dito "baixado cru em `tools/data/` (gitignored) **+ SHA-256 pinado** em `age_structure_2026.json.files`"; os 3 SHA estão transcritos no §6. §0.2-P1, §6. |
| **M4** | `simulation_population` 1,33 bi × 2,105 bi; Q1 calcula 16,2% errado. | Três populações nomeadas (D-064): `sim_population` ~1,33 bi, `urban_population` 2.105.914.306, `population` 8.203.501.062; a razão urbana é **25,7%** (2.105.914.306 / 8.203.501.062). Q1 refeita. §1, §8-Q1. |
| **M5** | "R4c2 sem pin" — há `4735e47f` em 365 d. | Base declarada: **365 d = `4735e47f`** (`--prices-floor --prices-arbitrage --prices-arb-sell=0 --r4-diag`, mesmo mundo do controle `arb_sell=0` do R4b-2: 12 falências, 113/179); **10/90 d a medir no R5.0**, junto com a confirmação de que `--r4-diag` é sha-neutro nesse pin. §4.2. |
| **M6** | Gate de perf não mede o risco (`wall_s 1,10×` = +209 ms/dia) e não declara o modo. | Gate **primário por fase** (`income + labor` p50 ≤ 1,30 ms/dia e ≤ 1,10× do R5.0 no mesmo harness), `tick_wall p95 ≤ 50 ms` e `wall_s ≤ 1,10×` como **teto secundário**, com **modo e baseline nomeados** por gate. §4.3-P. |
| **M7** | Gate de tamanho de save sem limite. | Limite fixado: **Δ ≤ +12 MB** (JSON) / **≤ +7 MB** (base64), medido no R5a e no R5g. §4.3-C. |
| **M8** | R5.0 sem flag muda status/export; golden de status quebra; custo do export não declarado. | "Bit a bit" vale só para `trajectory_sha256`; o **golden de status é regenerado e revisado** no R5.0. Export: **agregado por nação todo dia** + **por pool só nos dias de gate** (0/10/90/365), com o custo declarado. §4.3-R5.0, §4.4. |
| **M9** | Gate G sem piso ("se aproxima" passa com 0). | Piso declarado: **≥ 4% do gap inicial fechado em 365 d** (esperado ≈ 6,5% com vaga livre) e **sem ultrapassar** o alvo em +0,5 p.p. §4.3-G. |
| **M10** | Bandas de D/E não declaradas; D3 sem classificação de renda. | Bandas **declaradas antes da medição**: desemprego 15+ ambos os sexos, ILO modelled 2024, faixa [p25, p75] do **grupo de renda do World Bank** (4 grupos, classificação FY2026); população mundial ±1,0% do WPP Medium 2027. §4.3-D/E, §6-D3. |
| **M11** | Pesos de morte em 8 faixas precisam de mortes por idade; `e0` sem método. | Os 8 pesos são obtidos por **duplicação de taxa** (preserva a massa da faixa antiga, mesma regra do `kAgeAgingAnnual`) — **sem dado novo**; a melhoria do gradiente 65-74/75+ fica opcional em **D6**. `e0` ganha método declarado (tábua abreviada com `mx = mortes/população` por faixa). §2.3. |
| **M12** | TFR por célula × nascimentos somados por faixa. | **TFR por pool**: modificadores agregados por população; nascimentos alocados às células **pro rata das mulheres 15-49**. Coerente com 40 células. §2.3. |
| **M13** | "faixas 1..3" para 15-49. | Faixas **1..4** (15-24, 25-34, 35-44, 45-54) com a fração 45-49 da faixa 4 vinda da idade simples (builder). §2.3. |
| **M14** | Política vazia não é perguntada. | **§8-Q12** (nova): distribuição política vazia declarada (aceite) ou fonte Pew nesta fase. |
| **M15** | `education[3]` muda de sentido sem gate; seed por célula; "year 2015". | Gate de contrato (tipo/tamanho/soma) + agregação **por faixa** (não por célula) + `year = 2010` (último observado do Barro-Lee v2.2; 2015 não existe na fonte). §2.5, §4.3-F, §6-D1. |
| **M16** | `kFoodReserveDays` também em `services.cpp:145`. | O 2º uso (`city_food_reserve`, abertura de negócio) entra na superfície e no gate B: uma **dona só** da constante e efeito medido (`service_businesses` abertos e comida). §2.2, §4.3-B. |
| **M17** | Fórmula Maslow não testável; sem gate comportamental. | Forma fechada com **orçamento finito e shares que somam ≤ 1**; gate de **Engel**: a fração de comida cai do estrato 0 ao 4 em ≥ 90% das nações. §2.2, §4.3-B. |
| **M18** | Dupla contagem do cenário neutro. | **P9**: modificadores = desvios em torno do dia 0, **default desligado**; gate roda OFF (réplica WPP) e ON (banda). §2.3. |
| **M19** | `vagas_abertas` não definido. | `vagas_abertas = max(0, vagas − empregados)` por nível; gate `employed ≤ vagas` (1e-6). §2.4, §4.3-E. |
| **M20** | R5f precisa de D2 **também para as 10**; 8 faixas exigem 3 pesos novos. | R5f fica **bloqueado** até a série de projeção existir (ao menos para as 10). Pesos de migração: derivados por rateio da população das faixas (nada inventado). §2.6, §4.3-R5f. |
| **M21** | "Combo tudo-false" ambíguo. | Dois combos **nomeados**: (a) `people.* = false` com o resto no default = **base R4c2** (`4735e47f` em 365 d); (b) **legado tudo-false** = todos os `rework.*` false (`362e6135`/`3d0d148d`/`711c1ff8`). §4.2, §4.3-R5g. |
| **M22** | "Baseline do R5" atribuído ao dono sem registro. | Dito: é **proposta deste plano** até o dono confirmar; os pins citados são os publicados. §4.2. |

**BAIXO**

| ID | Achado | Correção na rev2 |
| --- | --- | --- |
| **B1** | `strata.cpp:45` citado para a técnica de resíduo. | A citação passa a ser `demography.cpp:45` e `strata.cpp:591-601`. §2.1. |
| **B2** | `save/city.cpp:27` para o hash. | O comentário `c78191571b2711b3` está na **linha 23**. §1.7. |
| **B3** | `sim_types.h:1496-1499` como origem do dado. | É a **declaração**; a carga é `economy_sim.cpp:136-142`. §1.6. |
| **B4** | "risco #6" / "§5-R6". | Colchão é **R4** do §5, dupla contagem é **R5**, TFR é **R6**. Corrigido em todas as ocorrências. §1.4, §2.2, §5. |
| **B5** | `service_revenue` duas vezes no R5b. | Uma vez no R5b; a segunda virou "serviços básicos" (degrau 2). §4.3. |
| **B6** | "unifica as duas" × "funde as três". | Nota de reconciliação: o normativo fala de 2 (quintil + classe F3); o código tem **3** (escolaridade + quintil + classe F3); escolaridade vira **atributo**, sobram 2 fundidas. §1.1. |
| **B7** | R5g sem lista exata de flags. | Lista explícita dos dois combos. §4.3-R5g. |
| **B8** | R4c2 "WIP" × "decisão do dono". | Rotulado **"R4c2 (flip autorizado pelo dono, D17)"**; `arb_sell = false` declarado no JSON. §4.2. |

## 1. Arquitetura atual (medida no código, base `5de25c15`)

Escala do mundo: **849 cidades, 179 nações** no cenário (`data/definitions/scenario/cities.json`,
`GAME_STATE.md:146`), **8.203.501.062** pessoas somadas no dia 0 (D-085). Três populações,
contrato do D-064 (`GAME_STATE.md:27`):

| Nome | Dia 0 | Uso |
| --- | ---: | --- |
| `sim_population` (cidade própria) | ~1,33 bi | unidade do núcleo urbano |
| `urban_population` (aglomeração capada) | **2.105.914.306** (D-085) | camada urbana (moradia/área) |
| `population` (regional) | **8.203.501.062** | total; interior = 6.097.586.756 |

Cada cidade tem **dois pools** de população: o **urbano** (`Pop`, aglomeração) e o **interior**
(`Region`, estados admin-1 de `state_regions.json`, 4.226 estados → 849 cidades, D-085).
**20 cidades** têm `region_pop = 0`. Razão urbana nacional do dia 0 = 2.105.914.306 / 8.203.501.062
= **25,7%** (a rev1 usava 1,33 bi e chegava a 16,2%, que é outra população).

### 1.1 Onde as pessoas vivem hoje

| Estrutura | Arquivo:linha | Conteúdo |
| --- | --- | --- |
| `Pop` | `gdextension/src/sim/sim_types.h:635` | pool **urbano** da cidade; `population`, `labor_force`, `employed`, `unemployed`, `savings`, mercado de trabalho por **3 níveis de escolaridade** e por **5 quintis** |
| `Pop::age_band[5]` | `sim_types.h:708` | 5 faixas **0-14, 15-24, 25-44, 45-64, 65+** |
| `Pop` estratos | `sim_types.h:796-837` | `strata_ready`, `strata_income_share[5]`, `stratum_people[5]`, `stratum_wage/capital/rent/transfer/net_income[5]`, `stratum_savings[5]`, `stratum_wealth[5]`, `stratum_tenure[5][3]`, `stratum_education_mix[5][3]`, `stratum_level[5]` |
| `Pop` escolaridade | `sim_types.h:715-745` | `education[3]`, `participation[3]`, `labor_force_by_level[3]`, `employed_by_level[3]`, `unemployed_by_level[3]`, `vacancies_by_level[3]`, `unfilled_by_level[3]`, `wage_by_level[3]`, `studying[2]` |
| `Pop` classes F7 | `sim_types.h:775-779` | `class_population[3]`, `class_income_level[3]`, `income_level_share[4]` — **terceira classificação**, ancorada no Gini |
| `Region` | `sim_types.h:1485` | pool **interior**: `region_pop`, `age_band[5]` (`:1505`), `stratum_people[5]` (`:1510`), `stratum_savings[5]`, `cash`, `employment`, `income`; `urban_share` (`:1496-1499`, **declaração**; carga em `economy_sim.cpp:136-142`) |
| Contagem | `sim_types.h:150` `kIncomeStrata = 5`; `sim_types.h:143` `kEducationLevels = 3`; `sim_constants.h:182` `kAgeBands = 5`; `sim_types.h:136` `kMaxNeedsLevels = 3` | — |

**Três classificações paralelas de pessoas** convivem hoje: escolaridade (3), quintil de
renda (5) e classe de consumo derivada do Gini (3). O normativo fala em **unificar as duas**
(renda: quintil × classe F3) e o código tem **três**: a reconciliação é que **escolaridade
deixa de ser uma classificação de população e vira atributo da coorte**; sobram duas, e elas
se fundem no estrato (quintil) com o nível de consumo derivado da renda.

### 1.2 Demografia hoje: CBR, sem TFR

`gdextension/src/sim/demography.cpp`:

- `seed_demography` (`:25`): reparte `simulation_population` pelas 5 faixas do
  `age_structure_2026.json`; sem estrutura nacional **não inventa coorte** (`:28-33`).
  O resíduo de arredondamento volta para a faixa 25-44 (`:45`) — é a técnica citada adiante.
- `apply_demography` (`:61`): a população **é** a soma das coortes (`:73-74`); idade ativa
  = faixas 1+2+3 (`:77`); `reconcile_city_population` (`:182`) reconcilia urbano+interior.
- `phase_demography` (`:101`): cadência **mensal** escalonada (A6, `:105-108`), laço **serial**
  (determinismo, `:102-104`).
- **Nascimentos** (`:136`): `births = total × CBR/1000 / 12`. **Não há TFR no caminho**: o campo
  `AgeStructure::tfr` existe e é carregado (`world_state.h:163-170`, `economy_sim.cpp:4975`),
  mas **nenhuma linha o consome** (`grep '\.tfr\b'` em `gdextension/src` devolve só
  `save_definitions.cpp:1051/1088` — grava/lê — e `economy_sim.cpp:4975` — carrega).
- **Mortes** (`:138` → `informality.cpp:438-492`): base CDR × (1 + severidade fome/saúde),
  repartida por faixa com `kAgeDeathWeight[5] = {0,25; 0,10; 0,30; 0,85; 3,40}`
  (`sim_constants.h:196`), `kAgeMortalityVulnerability[5]` (`:1125`), excesso de fome
  `kFamineMortalityWeight` (`:1122`). **Isto é mantido** (normativo item 3).
- **Envelhecimento** (`:141-152`): `kAgeAgingAnnual[4] = {1/15, 1/10, 1/20, 1/20}`
  (`sim_constants.h:189`) ÷ 12; a última faixa não sai.

**Consequência medida:** com 5 faixas grossas o envelhecimento é um salto grande por faixa
(25-44 → 45-64 num mês de 20 anos de largura) e não existe nenhuma dependência da fecundidade
da renda/escolaridade/urbanização. A "projeção ONU" de hoje é **constante**: o
`age_structure_2026.json` traz **um ano** (2026) — não há série projetada no save.

### 1.3 Estratos e escolaridade hoje

`gdextension/src/sim/strata.cpp`:

- Semeadura por **quintis observados** (World Bank SI.DST via `inequality.json`) ou proxy
  lognormal do Gini (`:157-186`); **população de cada quintil = 20%** (`:190-191`, `:340`).
  O dado entra na **renda**, não no tamanho do grupo — premissa que o R5 mantém (coorte é
  população, não quintil por construção).
- Composição educacional por quintil: `kStrataEducation[5][3]` (`:47-53`) — **modelo
  declarado**, não dado.
- Dispersão salarial por quintil calibrada nos quintis observados (`:194-241`), capital
  concentrado por `income_share^1,6` (`:243-251`), posse de moradia por padrão do §19
  (`:268-304`).
- **`stratum_debt[s]`** (`sim_types.h:805`, zerado em `strata.cpp:306`, gravado em
  `save/pop.cpp:177`, lido em `:479`, publicado em `edge/status_city.cpp:579`) — **nunca
  recebe valor**: é o "campo morto" que o normativo manda apagar.
- Mobilidade mensal (`phase_strata`, `:646-722`): puxa cada quintil em direção à média por
  `kStrataMobilityRate = 0,003` (`sim_constants.h:611`); move **pessoas e poupança** juntas.
- `rescale_strata_population` (`:332`) mantém a soma dos quintis = `pop.population` — o
  invariante que o R5 herda como "Σ coortes = população do pool".

### 1.4 Consumo hoje: F3 + o rateio de 45% + o colchão de 10 anos

`gdextension/src/sim/consumption.cpp` (`phase_income`, `:59`):

- **Cesta alimentar** primeiro (`:192-197`), custo efetivo pelos preços em estoque.
- **Rateio compulsório de serviços — 45%** (`:217-223`):
  `pop.service_spend = service_base × kServiceSpendShare`, com
  `kServiceSpendShare = 0,45` (`sim_constants.h:567`). O `service_base` é a **renda
  doméstica** menos a cesta, quando a cidade não consegue cobrir a cesta nem com poupança
  (freio de fome F8, `:218-221`). **Isto morre no R5** (normativo item 2).
  O mesmo 0,45 é reaproveitado como pool de serviços informais do interior
  (`informality.cpp:370-373`, `pool = region.income * kServiceSpendShare`) — precisa de
  destino explícito no R5 (§2.2).
- **Hierarquia F3** (`needs.json`): 3 níveis `basic`(1) / `life`(2) / `luxury`(3)
  (`kMaxNeedsLevels = 3`), gasto **sequencial** por nível com **teto de renda**
  `level_cap[s]` (`:612-628`) e elasticidade por nível (`needs_level_elasticity`, `:23`).
- **Reserva de segurança — 10 anos de cesta** (`:648-651`):
  `food_reserve = need_s[s] × kFoodReserveDays × food_unit_cost` com
  **`kFoodReserveDays = 3650,0`** (`sim_constants.h:492`). O comentário do próprio
  arquivo (`:485-491`) declara que ela existe porque **sem colchão o conforto drenava a
  poupança que importa comida** (EGY/SAH em 365 d). **Baixar para 6 meses reabre esse
  risco** — é o risco **R4** do §5 (a rev1 chamava de R6).
  **Segundo uso da mesma constante:** `SimCore::city_food_reserve` (`services.cpp:134-146`)
  usa `kFoodReserveDays` para decidir quanto da poupança fica intocada antes de abrir
  negócio de serviço. Mudar o colchão muda **os dois** — o R5 tem de declarar isso e
  gatear (§4.3-B, M16).
- **Aluguel** entra como obrigação reservada, não como nível (`:634-647`,
  `housing::daily_rent_obligation`).
- Renda de subsistência externa e imposto flat: **provisórios mantidos** (`:158-182`,
  `kTaxRate = 0,15` em `sim_constants.h:568`).

### 1.5 Trabalho hoje: emprego do DIA, sem memória

`gdextension/src/sim/labor.cpp` (`labor_day`, `:339`):

- **Formação** (`:345-358`): coorte exponencial, 3 anos (intermediário) / 4 anos (superior)
  (`kLaborStudyDurationDays = {1095; 1460}`, `sim_labor.h:60`).
- **Matrícula por prêmio** (`:359-389`): `premium = wage_by_level[dst] / wage_by_level[src]`;
  só matriculiza se `premium > kLaborStudyPremiumThreshold = 1,15` (`:367`) — o fluxo é
  `(premium − 1,15) × 0,12`/ano limitado por escassez, desemprego de origem e teto diário.
- **Vagas** (`:403-436`): serviços urbanos (mistura 62/30/8) + cada construção × sua
  `education_mix` × energia. **Fazenda sazonal fora da janela não abre vaga** (`:420-426`,
  D-096) — **já funciona**.
- **Alocação em cascata** (`:447-465`): o trabalhador ocupa a vaga do seu nível e, se não
  houver, aceita uma **abaixo**; nada é persistido: **o emprego é recalculado do zero todo
  dia**. Não há contratação, demissão, nem desemprego com história.
- **Hibernação — o furo medido, e o que NÃO é furo:**
  - planta **`mothballed`**: `workers` é zerado (`:502-504`), mas a **vaga continua existindo**
    no cálculo de `vacancy` (`:413-435` não consulta `mothballed`) e a **folha continua sendo
    paga**: `paid_wages = jobs × plant_payroll × operating × pay_scale` com
    `operating_of(city, building, false)` (`:506-509`, `:569-571`), e `false` significa
    "não zera a hibernada". Ou seja: planta hibernada **emprega (vaga) e paga**. O normativo
    item 4 manda corrigir — **é o único item de folha a corrigir**.
  - **fazenda com plano fora de safra**: `operating_of(city, building, mothballed_stops)`
    devolve **0,0** já em `prices_cost.cpp:75-78` (D-096: "fazenda COM plano parada na
    entressafra opera 0%"), e `workers` também é zerado (`:497-503`, `seasonal = 0`). **A
    folha da fazenda fora de safra já é 0** — a rev1 afirmava o contrário e o item 3 do
    R5d era um no-op.
- **Salário** (`update_wages`, `:729-840`): folha-alvo = `labor_share(index do país) × VA`
  (`:735-744`), prêmio relativo `kLaborWageRatio = {1,00; 1,15; 1,30}` (`sim_labor.h:48`)
  × aperto × margem (`:790-818`), passo diário pela rigidez (`:833-836`).
- **BUG do prêmio achatado (país pobre)** — mecanismo localizado: o **piso de subsistência**
  (`:761-775`) é `floor = max(salário_mínimo, comida_mais_barata × kNeedPerCapita ×
  população ÷ vagas_preenchidas)` e é aplicado **igual aos três níveis**, tanto no alvo
  (`target = max(floor, ...)`, `:828-830`) quanto no `clamp(next, floor, 100.0)`
  (`:837`). Em país pobre (índice de renda ~0,37, muitos dependentes por vaga) o `floor`
  **domina os três alvos** → `wage_by_level` = floor nos três → `premium = 1,00 < 1,15` →
  **matrícula zero para sempre**. O prêmio não fica "invertido numericamente": ele fica
  **achatado em 1,00** e a escola nunca abre, que é o efeito observado.
  Nota: fora do piso, a razão entre níveis é `ratio[level] = kLaborWageRatio[level] ×
  (1 + 1,2·aperto) × margem` normalizada por `Σ(vagas × ratio)` (`:790-818`) — ou seja, o
  nível médio emerge do aperto, mas a **razão** tem alvo declarado 1,00/1,15/1,30.
- **Agregação publicada:** `pop.employed`, `pop.unemployed` (contagens) e
  `unemployment_by_level[3]` como **taxa por nível** (`edge/status_nation.cpp:44`, `:60`,
  `:287`, `:317`, `:371`; `edge/status_city.cpp:266`, `:310-311`, `:375`). O
  `status_nation` **publica desemprego** — o que **não existe** é a **taxa agregada**
  (`unemployed / labor_force`) e a agregação por **região** (interior + urbano). É o que o
  normativo item 4 pede.

### 1.6 Migração hoje: 0,0003% do estoque

`gdextension/src/sim/migration.cpp`:

- **Êxodo rural** (`migrate_region_to_urban`, `:200`): só dispara se
  `gap = (utilidade_urbana − renda_rural)/renda_rural > kMigrationGapThreshold = 0,10`
  (`:219-223`, `sim_constants.h:265`); fluxo = `rural_pop × kMigrationMonthlyMax(0,005) ×
  drive` (`:226`, `sim_constants.h:260`), limitado por **vaga de moradia** (`:238-244`).
  Origem da vaga: `urban_vacancy_people` + anel periurbano.
- **Cidade → cidade** (`:290-387`): mesma mecânica, utilidade = salário esperado − aluguel
  + peso de serviços (`city_utility`, `:180-196`), perfil etário e de estrato declarados
  (`kMigrationAgeWeight`, `kMigrationStrataWeight`).
- **Medido (M2_marco §"5", `docs/economy/M2_marco.md:320`):** 18.983,7 pessoas
  interior→polo em 365 d (interior +56,0 M no ano), urbanização **−0,05 p.p.**,
  cidade→cidade 37.479,5 in/out. Fluxo realizado ≈ **0,0003% do estoque do interior**,
  contra o teto de 0,5%/mês. Causa declarada na própria linha: o gatilho de 10% e a vaga
  de moradia — e a decisão registrada foi "recalibrar depois de resolver a comida do
  interior".
- **O dado de âncora existe mas é estreito:** `data/definitions/population/urban_share_reference.json`
  traz **10 nações** (BGD, BRA, CHN, ETH, IDN, IND, NGA, PAK, RUS, USA), valor 2025, e é
  o que alimenta `Region::urban_share` (declaração em `sim_types.h:1496-1499`; carga em
  `economy_sim.cpp:136-142`; status publica `region.urban_share` em `:4404` e a razão
  **de cidade** `simulation_population / population` em `:4457-4459` com
  `urban_share_ref = region.urban_share`). Para as outras **169** nações o campo é `-1`
  (ausência declarada, `economy_sim.cpp:139-142`).
- **Dois níveis que a rev1 misturava:** `Region::urban_share` é **nacional** (mesmo valor
  para todas as cidades da nação) e o status publica `migration.urban_share` como fração
  **de cidade**. Não existe hoje uma medida **nacional viva** de urbanização — é ela que o
  §2.6 define.

### 1.7 Save v45: o que é estado e o que é derivado

- `kSaveVersion = 45` (`sim_constants.h:173`). Bloco de população por cidade em
  `gdextension/src/sim/save/pop.cpp`: escalares (`:30-54`), necessidades F3 (`:65-93`),
  coortes `age_bands[5]` (`:97-106`), bloco `labor` com os 3 níveis (`:109-149`), bloco
  `strata` com os 5 quintis (`:155-180`). O bloco do interior é `save/region.cpp:30-234`.
- **Derivado, não gravado:** `strata_from_data` (`sim_types.h:833`), multiplicadores de
  infra, `employment_mix`, `satisfaction` de região, `sys` de diagnóstico.
- **Ordem de escrita importa:** o comentário `c78191571b2711b3` está em `save/city.cpp:23`
  e avisa "qualquer reordenação muda os bytes do save" (a linha 27 é `make_object()`).
- **Snapshot do CLI:** o único número publicado é **81.447.236 B**, e ele é do **save v25**
  (D-101, `GAME_STATE.md:1455`: "o snapshot agora carrega o bloco `storage` do v25, por isso
  cresceu ante os 78.223.424 B"). **Não há snapshot do v45 publicado** — a rev1 atribuía o
  número ao v45. A base de comparação do R5 é o snapshot **medido no R5.0** (§3.2/§4.3-C).

### 1.8 O que o R5 NÃO pode quebrar

1. **Determinismo**: laço serial por índice de cidade nas fases mensais
   (`demography.cpp:102-104`, `migration.cpp:392-394`), cadência A6 escalonada
   (`tick_scheduler`/`cadence_due`).
2. **Conservação**: `charge_households`/`credit_households` repartem pelo saldo dos
   estratos e o escalar `pop.savings` anda junto (`strata.cpp:566-641`); migração move
   **pessoas + poupança** (`migration.cpp:64-150`). O R5 move pessoas entre coortes — a
   conservação é o invariante mais exposto.
3. **Contrato de status** em uso: `income_strata` (5×14+7 flat, `status_city.cpp:570-604`),
   `age_bands[5]`, `labor.*`, `unemployment_by_level`, `needs_level`.
4. **Save/load bit-exato** (`economy_save_load_roundtrip_test`) e as migrações v11→v45.
5. **Fixtures** AGRIA/PORTUS (`scenario_fixture.cpp`) — cenário **sem** estrutura nacional:
   o R5 tem de funcionar com **ausência de dado** (perfil paramétrico legado).
6. **Comida e falências**: os limites são **os do pin vigente no mesmo horizonte**
   (§4.3-A), não números fixos do R4_plano.

## 2. Modelo proposto

### 2.1 R5a — Coortes 8×5×2 (estrutura)

**Estado (uma única variante, P2).** Um pool (urbano `Pop` ou interior `Region`) ganha uma
tabela de coortes:

```cpp
struct CohortCell {          // 64 B, alinhamento 8
    double people;           //  0  pessoas na célula (Σ sobre gênero)
    double female;           //  8  mulheres na célula (15-49 = faixas 1..4, §2.3)
    double employed;         // 16  emprego PERSISTENTE (§2.4)
    double unemployed;       // 24  força − emprego, com memória
    double wage_income;      // 32  salário do dia da célula (derivado de wage_by_level)
    double savings;          // 40  poupança da célula (dinheiro conservado)
    float  edu_years;        // 48  escolaridade média (anos) — ATRIBUTO (§2.5)
    float  hires_ema;        // 52  memória do pêndulo: contratações (EMA)
    float  layoffs_ema;      // 56  memória do pêndulo: demissões (EMA)
    float  u_rate_ema;       // 60  desemprego com história
};
CohortCell cohorts[8][5];    // 40 células × 64 B = 2.560 B por pool
```

`people` e `female` guardam o split de gênero; **nenhum outro campo é por gênero**, porque
não existe mecanismo de gênero em salário/cesta e criar um seria número inventado. As
alternativas estão na tabela de memória (§3.1) com o motivo de descarte.

**Regras de coerência (invariantes de código, com asserção no teste):**

- `Σ células.people == pool.population` (substitui `rescale_strata_population`, `strata.cpp:332`).
- `Σ_{estrato} células.people == stratum_people[s]` e `Σ_s stratum_people[s] == pool.population`
  (o quintil continua **bucket de 20% da população**, como hoje: `strata.cpp:190-191`, `:340`).
- `Σ_{faixa} células.people == age_band[5]` projetado nas 5 faixas antigas (P4):
  `0-14`, `15-24`, `25-34+35-44`, `45-54+55-64`, `65-74+75+`.
- `Σ células.savings == pool.savings` (a poupança só muda de dono).
- `Σ células.female == female do pool` (derivado do split de gênero da 8-bandas).
- Nenhuma célula negativa; a correção de resíduo de arredondamento vai para a célula
  mais populosa (mesma técnica de `demography.cpp:45` e `strata.cpp:591-601`, não
  `strata.cpp:45`).

**Faixas etárias.** A estrutura interna de demografia passa a ser **8 faixas** quando
`cohorts = true` (com `age_band[5]` como **projeção** recalculada após cada passagem
mensal). Os pesos por faixa são derivados dos 5 atuais **sem número novo**, por
**duplicação de taxa** (§2.3): `kAgeAgingAnnual8 = {1/15, 1/10, 1/10, 1/10, 1/10, 1/10,
1/10}` (a faixa aberta não sai), `kAgeDeathWeight8`, `kAgeHealthWeight8`,
`kAgeEducationWeight8`, `kAgeMortalityVulnerability8` = cada peso antigo repetido nas duas
metades que ele cobria (a massa `Σ w·pop` da faixa antiga fica idêntica). **Com
`cohorts = false` nada disso existe** e o mundo é o de hoje, bit a bit.

**Renda EMERGE (unifica as classificações).** O estrato deixa de ser atribuído por renda:
cada célula recebe (a) o salário do **seu** nível de escolaridade × dispersão do estrato
(`wage_factor`, herdado de `strata.cpp:194-241`), (b) capital/aluguel pelos **donos**
(`stratum_capital_share`, hoje em `strata.cpp:110-123`) e (c) transferência per capita.
A **posição na distribuição** é medida, não atribuída — o mesmo princípio de
`strata_gini` (`strata.cpp:540-564`): "o Gini do dia 365 não é ancorado; ele é medido".
O que o R5 muda é **a unidade de medida**: quintil de pessoas → célula (faixa × estrato), e
o quintil publicado vira a soma das células (P4).

**Mobilidade:** a mobilidade mensal de `phase_strata` (`strata.cpp:646-722`) passa a mover
**células inteiras** (mesma faixa etária, estrato ±1), preservando `people` e `savings`.
A poupança acompanha (como hoje) — é o que mantém a conservação.

**Cultura/religião/política:** **fora** da coorte (normativo). Viram distribuições do pool,
lidas de `data/definitions/culture/city_cultures.csv` (o arquivo já traz
`city_id,nation,city,cultures` por cidade, ex.: `ABW-ORA → neerlandes:88;outras:12`) e de
`cultures.csv` (religião por cultura). **Política não tem fonte no repo** — entra como
distribuição vazia declarada (§6-D4) e é **pergunta ao dono** (Q12).

### 2.2 R5b — Maslow: 5 degraus, fatias elásticas, fim dos 45%

**Mapeamento degrau → o que existe no código → o que muda (A7/I2).** Os 5 degraus **não**
criam 5 `needs_level`: eles são um eixo novo de **gasto** (`maslow_spend[5]`), e os 3
níveis antigos continuam com o sentido atual (P3).

| Degrau | Nome | O que existe hoje (arquivo:linha) | O que muda no R5 |
| ---: | --- | --- | --- |
| 0 | **comida** | cesta alimentar por estrato (`consumption.cpp:192-197`, `needs_food_level`) | **mantido**; `maslow_spend[0] = food_spend` |
| 1 | **moradia** | `housing::daily_rent_obligation` **reservado** (`consumption.cpp:634-647`, `stratum_rent_bill[s]`) | vira **degrau explícito** na ordem de prioridade (depois da comida, antes dos básicos); continua obrigação reservada até a Q6 |
| 2 | **serviços básicos** | `service_spend = 45% da renda doméstica` (`:217-223`) **+** a linha `clothing` do nível `basic` (`needs.json`) | o 45% **morre**: `maslow_spend[2]` = demanda efetiva do degrau 2 (serviços + vestuário), calculada com orçamento finito |
| 3 | **conforto** | nível `life` do `needs.json` (`level_index = 1`) | **mantido**; `maslow_spend[3] = level_spend[1]` |
| 4 | **luxo** | nível `luxury` do `needs.json` (`level_index = 2`) | **mantido**; `maslow_spend[4] = level_spend[2]` |

**Identidade contábil (gate B):**

```
Σ maslow_spend = food_spend
               + Σ_s stratum_rent_bill[s]
               + service_spend
               + (level_spend[0] − food_spend)      // vestuário do nível basic
               + level_spend[1] + level_spend[2]
```

Nada de gasto novo: a mesma despesa é só **reclassificada** em 5 degraus. `needs_level`
(0..3) continua = "maior nível de cesta com ≥ metade coberto" e `level_spend[3]` continua
{basic, life, luxury}.

**Fatia elástica à renda — forma fechada e testável (M17).** Para cada célula:

```
renda_pc   = renda_propria_da_célula / pessoas_da_célula
cesta      = custo da comida da célula (preços do dia)      // degrau 0, prioritário
aluguel    = stratum_rent_bill rateado à célula             // degrau 1, prioritário
R          = max(0, renda_pc·pessoas − cesta − aluguel)     // orçamento discricionário
share[k]   = clamp(e[k] · (renda_pc / ref_pool)^g[k], 0, 1)  para k = 2,3,4
Σ_k share[k] ≤ 1                                             // normaliza se passar
maslow_spend[k] = share[k] · R                                // k = 2,3,4
```

- `e[k]` e `g[k]` são **modelo declarado** (calibrados no laboratório, como
  `kStrataSavingRate` em `sim_constants.h:586`), **não** dado observado; ficam `null` no
  `rework.json` até a fase e são promovidos com o valor medido. `g[4] > g[3] > g[2] ≥ 0`
  é exigência da forma (bem superior cresce mais rápido).
- `ref_pool` = renda per capita média do pool (diagnóstico), `renda_pc` protegida por
  `max(renda_pc, 1e-6)`; nenhum `pow` de base negativa.
- O que **não** é gasto em degrau elástico **fica na poupança** (não é consumo inventado).

**Gate comportamental (Engel):** a fração de comida no gasto total
(`maslow_spend[0] / Σ maslow_spend`) cai do estrato 0 ao estrato 4 em **≥ 90% das 179
nações** no dia 90 (e não sobe em nenhuma). É o que o dado sustenta (a ordem), sem fixar
os números.

**O que morre:** `kServiceSpendShare = 0,45` deixa de ser rateio compulsório de renda. O
**pool** de serviços informais do interior (`informality.cpp:370-373`) passa a ler a
**demanda efetiva** do degrau 2 das células do interior (o pool não desaparece: muda de
base — e a conservação é verificada: o que é debitado dos quintis é creditado a eles mesmos,
como hoje).

**Reserva de segurança: 6 meses.** `kFoodReserveDays` 3650 → **6 meses ≈ 182,5 dias**,
com **dona única** da constante nos **dois** usos: `consumption.cpp:648-651` e
`city_food_reserve` (`services.cpp:134-146`). Alinha com
`banks.liquidity.protected_food_months = 6.0` (`data/definitions/economy/rework.json`), que
já existe. **Risco declarado:** o colchão de 10 anos foi criado para o conforto não drenar a
poupança que importa comida (EGY/SAH; `sim_constants.h:485-491`). O gate B reprova se a
comida piorar vs o pin e mede a abertura de negócios de serviço (2º uso).

**Dívida de família:** `stratum_debt` deixa de existir como campo do núcleo e **sai do
save** (v46 não grava a chave `debt`; o load de v45 ignora). No **status** a chave continua
publicada com `0,0` para não quebrar consumidor (a remoção de chave de status é mudança de
contrato e será feita junto da tela, fora do escopo do R5).

**Provisórios mantidos** (normativo): renda externa de subsistência
(`consumption.cpp:158-182`, `kStrataExternalEqualShare`) e imposto flat
(`kTaxRate = 0,15`, `sim_constants.h:568`) — nenhum dos dois é tocado.

### 2.3 R5c — Demografia: TFR × mulheres férteis, com modificadores vivos

**Nascimentos — e o erro de unidade da rev1.** Sai `births = total × CBR/1000/12`
(`demography.cpp:136`); entra, **por pool** (M12):

```
births_mês = k_tfr × TFR_efetivo × W15-49 / 12
k_tfr      = (CBR/1000 × P) / (TFR × W15-49)          [adimensional, por nação]
```

A rev1 escrevia `k = (CBR/1000 × 12 × P) / (TFR × W15-49)`: o fator 12 **não cancela** e
produziria **12× os nascimentos mensais** (anual em vez de mensal). A forma correta é a
acima — e com ela `births_mês = CBR/1000 × P / 12`, exatamente o caminho de hoje no dia 0.

**`W15-49` e as faixas (M13).** Mulheres férteis = `female` das células com idade em
**15-49** = faixas **1..4** (15-24, 25-34, 35-44, **45-54**), com a fração de **45-49**
dentro da faixa 4:

```
W15-49 = female[1] + female[2] + female[3] + female[4] · φ_45_49
φ_45_49 = mulheres 45-49 / mulheres 45-54   (arquivo de idade simples, por nação)
```

`φ_45_49` e `w15_49_frac` são calculados no **builder** (mesma fonte pinada) e gravados no
`age_structure_8bands_2026.json`; o núcleo lê o dado, não recalcula. Faixa 4 = 45-54 (não
"faixas 1..3", que era o índice antigo das 5 faixas).

**`k` POR NAÇÃO (K1/A6) — fonte declarada.** O `k_tfr` **não é número inventado**: é a
razão entre as duas medidas que o próprio arquivo traz (CBR e TFR) e a fração de mulheres
férteis da mesma fonte. O builder grava `k_tfr` por nação em
`data/definitions/population/age_structure_8bands_2026.json`, junto com `w15_49_frac`,
`φ_45_49` e `source`/`sha256` do CSV de origem. Consequências declaradas:

- **No dia 0 o motor TFR é idêntico ao CBR por construção** (erro ≤ 1e-9): a diferença
  futura vem só de `TFR_neutro(y)` e dos modificadores.
- **A dispersão de `k` é publicada** como diagnóstico: n=179, `k` ∈ [0,00826; 0,01800]
  (p50 0,01484, spread 2,18×). Se fosse usada uma **constante mundial** (mediana), o CBR do
  dia 0 erraria **p50 6,49% / p95 17,54% / máx 44,32%** (piores QAT −44,3%, OMN −29,0%,
  KWT −27,8%, BHR −27,6%, NPL +21,3%, CAF +19,7%) — por isso a constante mundial foi
  **descartada** (a aritmética está no anexo).
- Nações **sem** `k_tfr` (fixtures AGRIA/PORTUS, ou arquivo ausente): caminho CBR legado e
  `tfr_k_source = "none"` no status. Nunca `k` interpolado.

**Cenário NEUTRO (projeção ONU).** O `WPP2024_Demographic_Indicators_Medium.csv.gz`
(gitignored; SHA-256 `286ac36b…` no `age_structure_2026.json.files`) contém TFR, CBR, CDR e
**LEx** para 1950-2100; o builder (`tools/build_age_structure.py:145-155`) hoje lê **só
2026**. O R5c estende o builder para extrair a **série 2026-2100** de TFR e CDR por nação
(`tfr_by_year`, `cdr_by_year`) — **dado, não modelo**. Cenário neutro = seguir essa série.

**Modificadores VIVOS (P9, M18).**

```
TFR_efetivo = TFR_neutro(y) · (renda_pc/renda_pc_0)^a · (edu_years/edu_years_0)^b
                             · (urban)^c            [degrau urban com fallback, abaixo]
CDR_efetivo = CDR_neutro(y) · (1 + severidade_fome) · (1 − saúde_normalizada)
```

- `a < 0`, `b < 0`, `c < 0`; **default `null` ⇒ 0 ⇒ TFR = WPP puro** (réplica exata da
  série, que é o gate OFF). Ligados, os expoentes são ajustados no laboratório para fechar
  o TFR de 2100 do WPP (alvo de ordem de grandeza, não verdade por país).
- **Desvio em torno do dia 0**, não da trajetória WPP (que não traz renda/educação): o
  default desligado é o que impede a dupla contagem; ligado, a dupla contagem residual é
  absorvida pelo ajuste e o gate compara 2100 com a banda declarada.
- **`urban` com ausência declarada (A6):** `Region::urban_share < 0` (169 nações) ⇒
  fator = **1,0** e `tfr_modifier.urban = "no_data"`; guardas `renda_pc_0 ≥ 1e-6`,
  `edu_years_0 ≥ 1e-6`, `renda_pc ≥ 0`. **Nenhum `pow` de base negativa** e o gate D exige
  **0 NaN** em todo número publicado (status, save, digest).
- O CDR **já** tem o excesso por fome e o fator de saúde em `mortality_month`
  (`informality.cpp:438-492`); o R5 só acrescenta o multiplicador de cenário neutro por ano.

**Expectativa de vida (métrica derivada, M11).** Tábua **abreviada** a partir das mortes do
modelo: `mx_i = mortes_i / pop_i` por faixa (mortes já repartidas por
`kAgeDeathWeight8`), `qx_i = 1 − exp(−mx_i · largura_i)` (mortes uniformes na faixa),
`e0 = Σ_i L_i / l_0` com `L_i` da tábua abreviada. É **derivada**, não semeada. `LEx` do
WPP entra **só como validação** no teste (publica `e0_modelo − LEx_WPP` por nação e a
mediana do erro) — a divergência fica declarada, não "corrigida" no dado.

**Mortes por faixa (M11).** Mantidas (normativo), com os **8 pesos por duplicação de
taxa** dos 5 atuais (`sim_constants.h:196`), mantendo a massa da faixa antiga:

```
faixa    0-14  15-24  25-34  35-44  45-54  55-64  65-74   75+
peso     0,25  0,10   0,30   0,30   0,85   0,85   3,40    3,40
```

A massa `Σ w·pop` é idêntica à de 5 faixas, então a morte total não muda. **Sem dado
novo.** O gradiente dentro de 65+ (e de 25-44) é melhoria opcional em **D6**
(`WPP2024_DeathsByAge5GroupSex_Medium.csv.gz`), que também melhora `e0`; sem D6 não se
inventa a razão.

### 2.4 R5d — Emprego persistente (pêndulo) + fix do prêmio achatado

**Pêndulo com memória.** Por célula, no dia:

```
vagas_nivel          = serviço × mistura + Σ plantas (jobs × education_mix × energia)
empregados_nivel     = Σ células do nível
vagas_abertas_nivel  = max(0, vagas_nivel − empregados_nivel)          // M19
vagas_célula         = vagas_abertas_nivel × peso da célula na força do nível
contratações         = kMatchRate × min(desempregados_célula, vagas_célula)
demissões            = kSeparationRate × empregados_célula + demissões_extra_célula
empregados(t+1)      = empregados + contratações − demissões      (0 ≤ · ≤ força)
desempregados        = força_célula − empregados                   (≥ 0)
```

- `força_célula = people(célula) · participation[nível(célula)]` com `nível(célula)`
  derivado de `edu_years` (§2.5) — `participation[3]` existe (`sim_types.h:716`), o gênero
  não entra (inventá-la por gênero seria número sem fonte).
- `kMatchRate` e `kSeparationRate` são **modelo declarado**, calibrados para a **taxa de
  desemprego de equilíbrio** cair na faixa observada do ILOSTAT por grupo de renda (§6-D3);
  o status publica a taxa realizada para que a calibração seja auditável.
- `kSeparationRate` **não** é aplicado no mesmo dia da recolocação para não virar churn (o
  teste de estabilidade mede `switch_rate`).
- **A memória é o estado:** `hires_ema`/`layoffs_ema`/`u_rate_ema` guardam a história do
  desemprego (normativo: "desemprego com história") e vão para o save.

**`demissões_extra` planta→célula (A4) — mecanismo com dado que existe.** Não existe
mapeamento planta→célula; existe `building.workers` (escalar) e `building.education_mix[3]`
(`sim_types.h:397`). A regra é uma **alocação proporcional declarada**, em dois passos:

```
1. por nível:  layoffs_nivel[L] = Σ_{plantas em evento} workers_planta · education_mix[L]
2. por célula: extra(célula)   = layoffs_nivel[L(célula)] · employed_célula
                                 / Σ_{células do nível L} employed     (se Σ > 0, senão 0)
```

com `extra` limitado a `employed_célula` e a soma global ≤ `Σ employed` do pool. O evento
de planta é **hibernação ou fechamento** — **não** a entressafra (a fazenda fora de safra
já tem `workers = 0` e folha 0, §1.5/A3).

**Hibernação (correção do §1.5).** **Duas** linhas mudam de contrato, atrás de flag:

1. `labor.cpp:413-435` — construção **`mothballed` não gera vaga** (hoje gera).
2. `labor.cpp:506-519` e `:569-581` — `operating_of(..., false)` vira `operating_of(...)`
   **sem** o `false` para a planta hibernada, ou seja, folha = 0 como o `workers` já é.
   O comentário do arquivo (`:506-509`) declara que o `false` existe **para preservar o
   comportamento bit a bit** — exatamente o que o R5 remove, atrás de flag.

3. **Fazenda fora de safra: NADA muda** (A3). A vaga já não abre (`:420-426`) e a folha já
   é 0 (`prices_cost.cpp:75-78`, `workers = 0` em `:497-503`). O item 3 da rev1 era no-op e
   sai do plano; fica um **gate de regressão** (folha 0 e emprego 0 fora da janela) e o
   **desemprego sazonal** passa a ser visível porque a taxa agregada passa a existir.

**Fix do prêmio achatado (A8) — no R5d, sem depender de D1.**

1. O piso de subsistência **deixa de achatar os três níveis**: `floor` passa a ser **por
   nível**, escalado pela razão que o próprio modelo já calcula no dia
   (`ratio[level] = kLaborWageRatio[level] × aperto × margem`):

   ```
   floor[level] = floor_base · ratio[level] / ratio[0]
   target[level] = max(floor[level], average_target·filled_total·ratio[level]/ratio_weighted)
   wage[level]  = clamp(next, floor[level], 100.0)
   ```

   Nada de constante nova; a folha continua limitada por `pay_scale` (`labor.cpp:556-565`)
   — não cria dinheiro.
2. **O fix #2 da rev1 ("medido contra o piso do destino") sai**: não é operacional e não
   muda nada (o prêmio continua `wage[dst]/wage[src]`, como hoje).
3. **Circularidade resolvida por gate comportamental, não por constante.** Com o piso por
   razão, o prêmio em país pobre volta a ~1,30 **por construção** — então "prêmio > 1,15"
   não é evidência de nada. O gate passa a ser: **a escola abre e conclui** (matrícula >
   0, `studying` e `education[1..2]` sobem em 30 anos nos países pobres), com **A/B contra
   a regra antiga** (piso escalar) no mesmo mundo/dia, que reproduz matrícula 0. O prêmio
   continua **publicado** como diagnóstico por nação.
4. **Separação das sub-fases (I3):** o fix do prêmio é do **R5d** (não precisa de dado); o
   **R5e** é só a semente de escolaridade (D1). O título/escopo de cada sub-fase reflete isso.

**Nível de agregação do emprego:** 8×5 = 40 células (P2).

**Status novo:** `unemployment_rate` por **cidade**, **região** e **nação** (agregado
ponderado por população; o da região soma `Region` + `Pop`), `unemployment_history` (EMA) e
`seasonal_layoffs` (contagem do dia) para o item 4 ser auditável.

### 2.5 R5e — Escolaridade real (Barro-Lee/UNESCO) + matrícula

**Hoje:** o perfil de escolaridade é **paramétrico** por índice de renda
(`kLaborBasicEduLow/High`, `kLaborHigherEduLow/High`, `sim_labor.h:20-23`;
`apply_labor_profile`, `labor.cpp:841+`). Não há dado de escolaridade no repo.

**Proposta:** `edu_years` por célula, semeado de:

- **Barro-Lee 2013 v2.2** (`BL2013_MF1599_v2.2`), colunas `WBcode, year, agegrp, yr_sch,
  yr_sch_pri, yr_sch_sec, yr_sch_ter, lu, lp, ls` — `yr_sch` por grupo de idade (grupos de
  5 anos: 15-19…65+), que mapeiam nas faixas 1..7. **A v2.2 cobre 1950-2010 em passos de
  5 anos**: o ano semeado é **2010** (observado), não 2015 (M15). 2015 exigiria estimativa
  da UNESCO e seria declarado `estimated:true` — não entra agora.
- **UNESCO UIS** (attainment por faixa, `GEOUNIT, YEAR, AGE_GROUP, LEVEL, OBS_VALUE`) como
  segunda fonte e para os anos que o Barro-Lee não cobre.

Pipeline novo `tools/build_education_attainment.py` (mesmo formato dos builders
existentes: `_sources.json` + `validate_*`), saída
`data/definitions/population/education_attainment.json` com
`{iso: {band: {"yr_sch": x, "share_level": [p0,p1,p2]}, "year": 2010, "source": "barro_lee"}}`
e `estimated:false` só quando o país existe na fonte. **Sem fonte → ausência declarada**
(`null`), nunca interpolação silenciosa; o núcleo cai no perfil paramétrico legado.

**Seed por faixa, não por célula (M15).** O arquivo é por **faixa de idade**: a célula
(faixa × estrato) herda o `yr_sch` da faixa, com o gradiente por estrato declarado por
`kStrataEducation` (a mesma matriz de hoje, `strata.cpp:47-53`). Ou seja: `edu_years` da
célula = `yr_sch(faixa) × fator(estrato)`, com `fator` calibrado para que a média
populacional da faixa reproduza o arquivo **exatamente** (gate F na agregação por faixa).

**Matrícula:** mecanismo mantido (`labor.cpp:359-389`), com o prêmio corrigido (§2.4). O
`edu_years` da célula sobe quando a coorte em formação conclui (`studying[2]`, `:345-358`)
— o núcleo passa a mover **anos de estudo**, não só o "nível" discreto.

**`education[3]` muda de sentido (M15) — declarado e gateado.** Passa a ser classificação
**derivada** de `edu_years` com bandas declaradas **< 8 / 8-12 / > 12** anos. Contrato:
mesmo tipo e tamanho (`Array` de 3), soma = população em idade ativa, e as três frações
reproduzem o `share_level` do arquivo **na agregação por faixa** (≤ 1e-9). Consumidores
conhecidos: `labor_market_test.gd:215-223`, `services_test.gd:335-339`,
`economy_world_test.gd:700/1019` (nenhum lê o significado, só a existência/soma). A tela
não lê `education` hoje (`population_screen.gd:508` lê `needs_level`).

### 2.6 R5f — Migração recalibrada: alvo nacional × fluxo regional (A5/P8)

**Camada 1 — alvo NACIONAL (trajetória, dado).** Por nação `n`:

```
U_n(t) = Σ_{i∈n} sim_population_i / Σ_{i∈n} population_i      // medida viva, nível nação
alvo_n(t) = urban_share_proj_n(t)                              // WUP, dado (D2)
F_n(t) = max(0, alvo_n(t) − U_n(t)) · P_n / horizonte_meses     // pessoas/mês
F_n(t) = min(F_n(t), kMigrationMonthlyMax · Σ_{i∈n} rural_pop_i)
F_n(t) = min(F_n(t), Σ_{i∈n} rural_pop_i)                       // não move mais que o estoque rural
```

`P_n` = Σ `population_i` da nação; `rural_pop_i = region_pop_i − ring_population_i`
(como hoje). O alvo é a **trajetória** (P6), não o nível: o nível do dia 0 já vem do dado e
daria fluxo zero. A medida `U_n` é **nacional** e **viva** — não é a média das frações de
cidade nem o `urban_share` estático do `Region`.

**Camada 2 — fluxo REGIONAL (mecanismo, rateio declarado).** O fluxo nacional é rateado
entre as cidades da nação:

```
F_i = F_n · rural_pop_i / Σ_{i∈n} rural_pop_i
F_i = min(F_i, vaga de moradia do destino_i)          // urban_room + ring_room, como hoje
```

Sem série regional (não existe alvo por cidade), o rateio é **pro rata do estoque rural** —
é uma alocação declarada, não um número inventado. O que não couber na vaga fica
**não alocado** e é publicado (`migration_unallocated`), em vez de forçar fluxo.

**Estrutura de fase (determinismo).** `phase_migration` ganha uma **primeira passada serial
por nação** (soma de `P_n`, `sim_population`, `rural_pop` → `U_n`, `F_n`), seguida do laço
serial por cidade na ordem de índice, como hoje (`migration.cpp:392-394`). Nenhum
`unordered_map`, nenhum paralelismo novo.

**Cobertura e bloqueio (M20).** `urban_share_reference.json` tem **10 nações** com nível
2025; **não há projeção** no arquivo. O R5f exige **D2** (WUP 2024, `ISO3, year
2026..2050, urban_share`) **inclusive para as 10** — sem a série, **R5f fica bloqueado**
(o nível sozinho dá fluxo zero, e uma trajetória extrapolada seria número inventado). As
169 nações sem dado continuam no mecanismo de gap de utilidade e o status marca
`migration_anchor: "none"`.

**Perfis etário e de estrato** (`kMigrationAgeWeight[5]`, `kMigrationStrataWeight[5]`)
passam a operar sobre **8 faixas**: o peso das faixas novas é **rateado pela população das
faixas** que a antiga cobria (nada inventado; a soma ponderada da faixa antiga é
preservada).

Migração internacional: **fora** (política).

**Por que isso resolve o 0,0003%:** o fluxo deixa de depender do gatilho de 10% de
diferencial de renda (que quase nunca fecha no modelo) e passa a depender de um **gap
mensurável entre a urbanização viva do modelo e a trajetória projetada**, com teto, vaga e
coordenador nacional. O gate mede o fechamento do gap com piso e teto (§4.3-G).

### 2.7 R5x — Fuga para o subemprego (proposta, fora do R5)

Aprovado no spec §4 (26/11) e **ausente** do §12-R5. Desenho mínimo para o dono decidir:
quem fica desempregado além de `kSubemployMaxMonths` (declarado) entra em
**subemprego** (ocupação informal de baixa produtividade, renda < salário mínimo, sem
vaga formal); a taxa de subemprego entra no status e alimenta o degrau 0/2 do Maslow. É a
**saída endógena** que hoje não existe: o desemprego só sai por recolocação ou morte.
**Pergunta §8-Q4.**

## 3. Contrato, conservação e memória

### 3.1 Memória (uma variante; as outras são alternativas descartadas)

Contagem de pools: **849** urbanos + **849** interiores = **1.698**; **20** cidades têm
`region_pop = 0` (D-085) → **~1.678** pools com população. Células: **40 por pool** →
**67.120** células.

| Variante | Células/pool | Bytes/célula | Por pool | Total (1.678) | Δ sobre `mem_static_mb` 314,49 (A0) |
| --- | ---: | ---: | ---: | ---: | ---: |
| **A — ESCOLHIDA (P2)**: 6 `double` + 4 `float`, gênero como split | 40 | 64 | **2.560 B** | **4,10 MiB** | **+1,30%** |
| B — gênero como dimensão plena (descartada) | 80 | 64 | 5.120 B | 8,19 MiB | +2,61% |
| C — todos `double`, 10 campos (limite superior, descartada) | 40 | 80 | 3.200 B | 5,12 MiB | +1,63% |

**Por que B e C foram descartadas:** B dobra memória, save e laço por um gênero **sem
mecanismo** (cesta/salário iguais no modelo); C não paga o custo de `double` em campos que
são frações (`edu_years` em anos, EMAs em pessoas/dia) e serve só como teto de segurança.
A variante **A** cabe em cache e o laço de 67.120 células (~4 MB) é dominado por banda de
memória, não por página.

### 3.2 Save v45 → v46 (e quando o bump pode ser 2)

`kSaveVersion` 45 → **46** na primeira sub-fase que gravar coorte (R5a). Bloco novo,
**aditivo**, por cidade e por região — **um único formato** (A2):

```
pop.cohorts = { "bands": [8, 5],
                "fields": 9,                      // people, female, employed, unemployed,
                                                  // savings, edu_years, hires_ema,
                                                  // layoffs_ema, u_rate_ema
                "cells": PackedFloat64Array }     // 40 × 9 = 360 números, ordem
                                                  // faixa-major, estrato, campo
```

- **Derivado, não gravado:** `wage_income` (de `wage_by_level × employed` no nível da
  célula); `age_band[5]`, `stratum_people[5]`, `stratum_savings[5]` (projeções, P4);
  `unemployment_rate` (publicado).
- **Tamanho** (1.678 pools × 360 números): JSON ~19 B/número → **11,5 MB**; base64 de
  `PackedFloat64Array` ~10,7 B/número → **6,5 MB**. Gate: **Δ ≤ +12 MB** (JSON) e
  **≤ +7 MB** (base64) sobre o snapshot **medido no R5.0** — não sobre o 81,4 MB do v25
  (M2/M7).

Regras de migração (mesmo padrão do v19/v24/v25):

1. **v45 → v46**: cidade com `demography_ready` ganha coortes **derivadas** de
   `age_band[5]` × `stratum_people[5]`, com o split 5→8 faixas pelas razões do
   `age_structure_8bands_2026.json` (preserva o total de cada faixa antiga), gênero pelas
   razões do mesmo arquivo, `employed` rateado por nível (proporcional às pessoas em idade
   ativa da célula), `savings` por estrato × fração de pessoas da célula, `edu_years =
   null` (sem dado → perfil paramétrico), EMAs = 0 (nada inventado para trás). **Resíduo na
   célula mais populosa** para a soma bater exata. Cidade sem demografia: coortes vazias,
   `cohorts_ready = false` (perfil paramétrico legado, igual a hoje).
2. **v46 → v47** (só se R5c/R5d entrarem em rodadas separadas): `tfr_by_year`/`cdr_by_year`
   são **definições** (não estado) e viajam em `definitions`, como `crop_plans` (D-098);
   `edu_years` por célula entra como campo aditivo com default `null` = perfil paramétrico.
3. `stratum_debt` **não é lido nem gravado** a partir do v46; o load de v45 descarta.
4. **Round-trip bit-exato obrigatório** (`economy_save_load_roundtrip_test`) e o
   `test_save_v45.cpp` mantido (o v45 continua carregando).

### 3.3 Status (chaves novas × preservadas)

| Chave | Estado | Nota |
| --- | --- | --- |
| `age_bands[5]`, `income_strata[5×14+7]`, `stratum_population[3]`, `income_level_share[4]` | **preservadas** (derivadas, P4) | projeções das coortes; **mesmo tamanho** |
| `needs_level`, `needs_satisfaction` | **preservadas** | `population_screen.gd:508` lê |
| `unemployment_rate` (city/region/nation) | **nova** | agregado; `labor.unemployed` e `unemployment_by_level` **já existem** (`status_nation.cpp:44/60/287/317/371`) |
| `unemployment_history`, `seasonal_layoffs` | **nova** | memória e sazonalidade |
| `maslow_spend[5]`, `maslow_level[5]` | **nova** | P3 — eixo próprio, sem mexer no `needs_level` |
| `cohorts` (por faixa × estrato) | **nova**, sob demanda | payload grande; só no `get_city_status` detalhado e nos dias de gate |
| `life_expectancy` (city/region/nation) | **nova** | métrica derivada (§2.3) |
| `migration_anchor` (`"wup"` / `"none"`), `migration_unallocated` | **nova** | honestidade da cobertura (10/179) |
| `nation_urban_share` | **nova** | a medida nacional viva (§2.6); `migration.urban_share` (fração de cidade) **não muda** |
| `stratum_debt` | mantida com `0,0` | campo morto, remoção junto da tela |

Custo de status: `status` já é 16,38 ms/dia em A0 (`baseline_A0.json`), com
`status_cities` 11,74 ms. As chaves novas por cidade **não** entram no caminho quente: o
bloco `cohorts` só sai sob demanda e `unemployment_rate` é um escalar por cidade.

### 3.4 Determinismo

- Fases mensais continuam **seriais com cadência A6** (`cadence_due`), sem paralelismo novo.
- Toda soma sobre coortes é feita em **ordem fixa** (faixa crescente, estrato crescente).
- Nenhum `rand`; nenhum `unordered_map` no caminho de cálculo.
- Gate: 2 execuções com o mesmo `trajectory_sha256` em 10/90/365 d e um mundo com IA 60 d
  byte-idêntico entre `threads=1` e `threads=8`.

## 4. Flags, sub-fases, baselines e gates

### 4.1 Flags — bloco novo `rework.people` (**default OFF na branch**)

```json
"people": {
  "cohorts": false,
  "maslow": false,
  "tfr": false,
  "employment": false,
  "education": false,
  "migration": false,
  "cushion_months": 6.0,
  "maslow_elasticity": null,
  "maslow_income_exponent": null,
  "match_rate_month": null,
  "separation_rate_month": null,
  "tfr_exponents": { "income": null, "education": null, "urban": null },
  "migration_horizon_months": 180,
  "education_seed": "none"
}
```

- Lido em `edge/definitions_loader.cpp` (bloco `people`, como `prices`/`external`),
  guardado em `PeopleRework` (`sim/world_state.h`) e devolvido em `get_rework_params()`.
- **Compilado = OFF** (`PeopleRework{}`, todos os bool false), como `PricesRework`. Um
  mundo sem definitions continua com a regra de hoje, **bit a bit**.
- Os campos numéricos `null` são **calibrados na fase e promovidos para o `rework.json`
  com o valor medido** — não recebem default inventado no plano. `cushion_months = 6.0` e
  `migration_horizon_months = 180` são **declarados aqui** (normativo item 2 e P6).
- `education_seed`: `"none"` (perfil paramétrico legado) | `"barro_lee"` (dado). Só
  `"barro_lee"` liga o R5e; a ausência do arquivo com `"barro_lee"` é **erro de config**
  declarado no status, e o núcleo cai no legado.
- Combinações inválidas: `maslow = true` exige `cohorts = true` (o orçamento é por
  célula); `tfr = true` exige `cohorts = true` (precisa de `female`). Inválida → flag
  tratada como desligada + motivo em `people.config_note`, como no R4
  (`R4_plano.md:797-800`).

### 4.2 Baselines e pins (todos os números vêm do pin do próprio horizonte)

**Pins de `main` medidos (R3, `931bccb2`, default do jogo = R3 ON)** —
`R4_plano.md:812-816` / `R3.md` §18:

| Horizonte | `trajectory_sha256` | `money_end` | Falências | Comida (< gate) | Drift |
| --- | --- | ---: | ---: | ---: | ---: |
| 10 d | `de5fd18e…` | 6.523.825.051,27 | 0 | 113/179 | −0,004742 |
| 90 d | `81c3a4f6…` | 6.588.809.469,31 | 0 | 104/179 | 0,005172 |
| 365 d | `2bb83ef5…` | 6.598.865.755,16 | 3 | 112/179 | 0,006706 |

**Pins do R4c1 (default com `floor_cost = true`, `arbitrage = false`)** —
`R4.md:2123` / `GAME_STATE.md:1537`:

| Horizonte | `trajectory_sha256` | `money_end` | Falências | Comida (< gate) | Drift |
| --- | --- | ---: | ---: | ---: | ---: |
| 10 d | `36ff6ce2…` | 6.530.192.933,31 | 0 | 113/179 | −0,003771 |
| 90 d | `fa85296a…` | 6.579.849.878,45 | 0 | **98/179** | 0,003805 |
| 365 d | `b154f7a3…` | 6.578.634.329,65 | **12** | 113/179 (mediana 0,9341) | 0,003619 |

**Base deste worktree — `5de25c15`, "R4c2 (flip autorizado pelo dono, D17)"**:
`prices.floor_cost = true`, `prices.arbitrage = true`, `prices.arb_sell = false`
(`data/definitions/economy/rework.json`). **365 d publicado:** `4735e47f…`
(`R4.md:1288`, corrida `--prices-floor --prices-arbitrage --prices-arb-sell=0 --r4-diag`,
mesmo mundo do controle `arb_sell=0` do R4b-2: **12 falências, 113/179**). **10/90 d: a
medir no R5.0.** O `--r4-diag` foi provado sha-neutro no rerun do R4b-2 (`R4.md` §3), mas
**esse pin específico ainda não teve o A/B** — o R5.0 confirma antes de usá-lo.

| Combo | 10 d | 90 d | 365 d |
| --- | --- | --- | --- |
| `main` (R3) | `de5fd18e…` | `81c3a4f6…` | `2bb83ef5…` |
| R4c1 (pós-merge esperado) | `36ff6ce2…` | `fa85296a…` | `b154f7a3…` |
| **base do R5 (`5de25c15`)** | **a medir no R5.0** | **a medir** | **`4735e47f…`** |
| **legado tudo-false** (todos os `rework.*` false) | `362e6135…` | `3d0d148d…` | `711c1ff8…` |

> **Regra de medição do R5 (obrigatória).** *Os gates do R5 são medidos contra os **pins
> vigentes de `main` no momento da medição**, e **todos os números do gate** (sha,
> falências, comida, drift) vêm do **mesmo pin do mesmo horizonte**.* Se o R4 já estiver em
> `main`, são os pins do R4 (e o R4c2, se promovido, re-pina antes). Se **não** estiver, o
> R5.0 roda com a `rework.json` da base herdada e **publica o pin da própria base**
> (10/90/365 d) como baseline — nunca se compara com um pin que não existe e nunca se
> mistura comida de um pin com falências de outro.

**"Baseline do R5" é proposta deste plano** (M22), não decisão registrada: o `R4.md`
publicou os pins do R4c1; o `GAME_STATE.md:1537` registra o fechamento do R4c1. O dono
confirma ou corrige.

**Base herdada:** o mundo do R5.0 é o de `5de25c15`; **R5.0 publica o pin de 10/90 d** (o de
365 d é `4735e47f`) e só então as flags entram.

### 4.3 Sub-fases e gates

Encadeamento igual ao R2/R3/R4: **o OFF de cada sub-fase é o ON da anterior, bit a bit**,
nos três horizontes. Nenhuma sub-fase promove para o default sem **QA independente**
(`verificador-flash`/`qa-docs`) lendo o diff contra o critério de aceite; o parecer e o
`trajectory_sha256` de cada rodada entram no `R5.md`, não neste plano.

| Sub-fase | O que muda | Referência bit a bit | Gates |
| --- | --- | --- | --- |
| **R5.0 — instrumentação** | sem flag: status (`unemployment_rate` agregada city/region/nation, `maslow_*` vazios, `life_expectancy`, `cohorts` sob demanda) + export (por nação todo dia; por pool nos dias 0/10/90/365) + **pin da base publicado em 10/90/365** | **= default da base herdada** (bit a bit **no `trajectory_sha256`**; o **golden de status é regenerado e revisado** — ele muda por construção, M8) | pins publicados; `-Tier pr` verde; nenhuma trajetória alterada |
| **R5a — coortes 8×5×2** | §2.1, `cohorts = true` | = ON do R5.0 | **A** + **C** |
| **R5b — Maslow + colchão 6 m + dívida morta** | §2.2, `maslow = true` | = ON do R5a | A + **B** |
| **R5c — TFR + modificadores + e0 derivada** | §2.3, `tfr = true` | = ON do R5b | A + **D** |
| **R5d — emprego persistente + hibernação + prêmio** | §2.4, `employment = true` | = ON do R5c | A + **E** |
| **R5e — escolaridade Barro-Lee** | §2.5, `education = true`, `education_seed = "barro_lee"` | = ON do R5d | A + **F** (**bloqueado** sem D1) |
| **R5f — migração por urbanização** | §2.6, `migration = true` | = ON do R5e | A + **G** (**bloqueado** sem D2, inclusive para as 10) |
| **R5g — flip do default** | `rework.json`: `people.cohorts/maslow/tfr/employment/education/migration = true`; re-pina **10/90/365**; `GAME_STATE.md` | = ON do R5f | pins novos = R5f-ON; **combo (a)** `people.* = false` = base R4c2 (`4735e47f` em 365 d); **combo (b)** legado tudo-false = `362e6135…`/`3d0d148d…`/`711c1ff8…`; `-Tier pr` verde; **revisão do `qa-docs`/verificador independente** (contrato de save/status e dados) **antes do merge**; `-Tier nightly` pós-merge |
| **R5x (opcional, §2.7)** | subemprego endógeno | = ON do R5g | A + taxa de subemprego publicada; **decisão do dono** |

**A. Estabilidade (toda sub-fase, 10/90/365 d).** Cada limite vem **do pin do próprio
horizonte**, e o relatório declara a linha inteira do pin usado:

- dias = horizonte (sem travados); **0 violações** de invariante; `drift < 0,03`;
  save round-trip bit-exato; determinismo (2 execuções, mesmo sha); `price ≤ 0` = 0;
  **0 NaN** em qualquer número publicado.
- **Falências ≤ falências do pin do horizonte**: `main` 0/0/3; R4c1 0/0/**12**; base
  365 d **12**; 10/90 da base a medir.
- **Comida ≤ comida do pin do horizonte**: `main` 113/104/112; R4c1 **113/98/113**; base
  365 d **113**. (A rev1 usava `≤ 3` e `≤ 113/104/112` com baseline R4 — reprovava por
  construção.)

**B. Comida e serviços (R5b).** `Σ maslow_spend == Σ consumo` (identidade do §2.2, ≤ 1e-6
relativo); nenhuma célula com gasto negativo; **Engel**: a fração de comida cai do estrato
0 ao 4 em ≥ 90% das nações no dia 90; satisfação alimentar por nação **não pior** que o pin
do horizonte (é o risco do colchão de 6 meses, §5-R4); `service_revenue` agregada **não cai
mais de 10%** vs o pin; **2º uso do colchão**: `city_food_reserve` cai para 6 meses nos dois
caminhos e o número de negócios abertos por demanda **não aumenta** vs o pin (se aumentar,
o motivo é medido e declarado).

**C. Coortes e memória (R5a).** `Σ células.people == população do pool` (≤ 1e-6 relativo);
`Σ células.savings == pool.savings`; projeções P4 idênticas às chaves antigas de status no
dia 0; `Σ células.female == female do pool`; nenhuma célula negativa em 365 d;
**`mem_static_mb ≤ 320,0`** (base 314,49; estimativa 318,58 = +4,10 MiB; margem ~1,4 MB
acima do ruído de 0,03 MB medido nas 3 rodadas de A0 — **não 400**, M7); **tamanho do save
≤ +12 MB (JSON) / ≤ +7 MB (base64)** sobre o snapshot do R5.0.

**D. Demografia (R5c).**

- **`k` por nação, por construção:** nascimentos do motor TFR do dia 0 == CBR do arquivo
  (erro relativo ≤ 1e-9) nas 179 nações com `k_tfr`; nações sem `k_tfr` seguem o caminho
  CBR legado e publicam `tfr_k_source: "none"`.
- **Diagnóstico publicado** (não gateado): dispersão de `k` (min/p50/p95/max) **e** o erro
  que a constante mundial mediana produziria — **p50 6,49% / p95 17,54% / máx 44,32%**,
  com os piores casos nomeados (QAT, OMN, KWT, BHR, NPL, CAF). É a justificativa medida da
  escolha de `k` por nação.
- **`e0_modelo`** publicado por nação com a **diferença** para `LEx` do WPP (métrica, não
  gateada) — método declarado no §2.3.
- **População do mundo em 365 d** dentro de **±1,0%** do WPP Medium 2027 (banda declarada
  antes da medição, M10).
- **Modificadores:** OFF reproduz a série WPP por construção (≤ 1e-9); ON mantém o TFR de
  2100 dentro da banda declarada (±10% relativo ao WPP 2100) e `urban` ausente = fator 1,0
  com `no_data`.
- Nenhuma coorte negativa; **0 NaN**.

**E. Trabalho (R5d).**

- `unemployment_rate` por nação dentro da **faixa observada do grupo de renda** (banda
  **[p25, p75]** do ILOSTAT 15+ ambos os sexos, 2024, por grupo do World Bank — declarada no
  §6-D3 **antes** da medição).
- **`employed ≤ vagas` por nível** (≤ 1e-6) com `vagas_abertas = max(0, vagas − empregados)`.
- **Planta hibernada:** nenhuma `mothballed` com `paid_wages > 0` nem `workers > 0`.
- **Fazenda fora de safra: regressão** — `workers == 0` e `paid_wages == 0` (já verdadeiro
  hoje; o gate impede que o R5a–d reintroduza folha).
- **Sazonalidade visível:** `seasonal_layoffs > 0` em pelo menos um mês de colheita nas
  nações com calendário e a taxa agregada varia entre meses (min < max).
- **A escola abre (A8):** em BDI/NGA/ETH, `studying[0]+studying[1] > 0` e
  `education[1]+education[2]` sobe em 30 anos; **A/B** com o piso escalar antigo no mesmo
  mundo/dia dá matrícula **0** (prova de que o fix mudou o comportamento). O prêmio
  (1,15/1,30 por construção) é **publicado como diagnóstico**, não como gate.
- Falências não piores que o pin do horizonte.

**F. Escolaridade (R5e).** `edu_years` semeado reproduz o arquivo **por faixa** (≤ 1e-9) e
as três frações de `education[3]` reproduzem `share_level` **por faixa** (≤ 1e-9);
`education[3]` mantém tipo/tamanho e soma = população em idade ativa; em 30 anos o
`edu_years` médio **sobe** em todos os grupos de renda; `education_seed = "none"` devolve
exatamente o perfil paramétrico de hoje (bit a bit); nenhum país com `premium ≤ 1,15` em
todos os níveis.

**G. Migração (R5f).** Para as **10 nações-âncora**: a urbanização nacional **fecha
≥ 4% do gap inicial em 365 d** (esperado ≈ 6,5% com vaga livre: `1 − (1 − 1/180)^12 =
0,0646`; o piso de 4% tolera a restrição de moradia) e **não ultrapassa** o alvo em
+0,5 p.p.; `Σ pessoas` conservada entre pools (≤ 1e-6); nenhum pool com população < 0;
nenhuma cidade "esvaziada" (perda > 50% em 365 d) sem `migration_anchor` explícito;
`migration_month_rate` e `migration_unallocated` publicados; **as 169 nações sem âncora
ficam bit-exact** contra o R5e-ON.

**P. Perf (declarada por modo, M6).**

| Gate | Modo / harness | Baseline | Limite |
| --- | --- | --- | --- |
| **P1 (primário)** | A0: release, 60 d, 3 rodadas | `income` 0,7672 + `labor` 0,1031 = **0,870 ms/dia**; e o mesmo par medido no **R5.0** | **≤ 1,30 ms/dia** e **≤ 1,10× o R5.0** no mesmo harness |
| **P2** | A0 release | `tick_wall` p95 rodada 1 **41,75 ms** (p50 agregado 36,58) | `p95 ≤ 50 ms` |
| **P3 (teto)** | debug com IA, 365 d | `wall_s` do **R5.0 no mesmo modo** (referência: 765,0 s do R4c1) | **≤ 1,10×** (≈ +209 ms/dia) |

Por que assim: o `wall_s` de 365 d inclui `ai_pump` (~114 ms/dia), I/O e status; um
`+10%` ali permite **35–60×** o orçamento real das coortes, então **P1** é o gate que mede
o risco (o custo entra em `income`+`labor`, 0,87 ms/dia) e P3 é só um teto de regressão
grosseira. Cada linha declara **modo**, **baseline** e **host**.

### 4.4 Custo das rodadas (declarado)

- 10 d ≈ 58–65 s; 90 d ≈ 213–230 s; 365 d ≈ 765–830 s no build debug com IA
  (`R4.md:1290-1291`; `R0.md:79-80` com 683,9 s). Cada sub-fase pede **2 execuções** por
  horizonte (determinismo) → **~30 min por horizonte de 365 d, por sub-fase**.
- O R5 tem 7 sub-fases + R5x: **~8 rodadas de 365 d** ≈ **10–12 h de máquina**.
- **Export do R5.0 (M8):** por célula e por dia seriam 67.120 números/dia × 365 =
  24,5 M números (~470 MB a 19 B). Por isso: **agregado por nação todo dia** (179 linhas) e
  **por pool só nos dias 0/10/90/365** (4 × 67.120 = 268 mil números). Custo de disco
  declarado e fora do caminho quente.

## 5. Riscos e mitigações

| # | Risco | Medida | Mitigação |
| --- | --- | --- | --- |
| **R1** | **Perf das coortes** | `income` 0,767 + `labor` 0,103 ms/dia em A0; 40 células × 1.678 pools = **67.120** atualizações/dia | P2 (40 células); demografia **mensal** (amortiza 1/30); laço com skip de célula vazia; **gate P1 por fase** (≤ 1,30 ms/dia) + P2/P3 |
| **R2** | **Save/hash maiores** | +6,5–11,5 MB no snapshot (360 números/pool) | `PackedFloat64Array` (base64) se passar de +7 MB; gate de round-trip e de **tamanho absoluto** |
| **R3** | **Maslow muda a demanda** → preço e comida | a demanda de serviços sai do 45% fixo para demanda elástica; interação direta com o **piso de custo do R4** | gate B (Engel + comida + `service_revenue`); baseline **proposto** no R5b; medir comida por nação |
| **R4** | **Colchão de 6 meses reabre o bug F3** (conforto drenando a poupança que importa comida; EGY/SAH) | `kFoodReserveDays = 3650` foi criado exatamente para isso (`sim_constants.h:485-491`) | o Maslow compra comida **antes** de conforto (ordem) + `kServiceFoodGuardDays` mantido; gate B reprova se a comida piorar; se reprovar, o dono decide entre 6/12/24 meses (**§8-Q7**) |
| **R5** | **Dupla contagem do colchão** | bancos já protegem `protected_food_months = 6.0` (`rework.json`, R2) | teste de conservação: a soma dos dois colchões não excede a poupança; documentar no R5b |
| **R6** | **TFR sem número novo** | `k_tfr` derivado do CBR/TFR do próprio arquivo, **por nação** | gate D por **construção** (≤ 1e-9) + dispersão publicada; constante mundial descartada com o erro medido |
| **R7** | **Escolaridade sem dado** | não há Barro-Lee/UNESCO no repo (§6-D1) | `education_seed = "none"` mantém o legado; R5e **bloqueado** até o pipeline — não se inventa anos de estudo |
| **R8** | **Âncora de migração circular** | `urban_share` já vem do dado no dia 0 | ancorar na **trajetória** (WUP), não no nível (P6); R5f **bloqueado** sem D2; piso de fechamento no gate G |
| **R9** | **Contrato de status** | arrays de tamanho fixo em `economy_sim.h:1690` (nomes) e flat `5×14+7` | P3/P4: nada existente muda de tamanho; chaves novas separadas; golden de status regenerado no R5.0 |
| **R10** | **Base herdada com pin parcial** | R4c2 tem 365 d (`4735e47f`) e não tem 10/90 | R5.0 mede 10/90 e confirma o `--r4-diag` sha-neutro antes de qualquer flag |
| **R11** | **Fixtures sem demografia** (AGRIA/PORTUS) | `scenario_fixture.cpp` não tem estrutura nacional | `cohorts_ready = false` → caminho paramétrico legado preservado e testado |

## 6. Dados (fontes citáveis, cobertura e lacunas)

**Já versionados no repo (e usados hoje):**

| Dado | Arquivo | Origem | Colunas/uso |
| --- | --- | --- | --- |
| Estrutura etária 2026, CBR, CDR, TFR, `frac_18_49` | `data/definitions/population/age_structure_2026.json` (179 nações, 5 faixas) | **UN WPP 2024**, Medium, 2026 (`retrieved 2026-11-17`) | `bands.age_0_14…age_65_plus`, `cbr_per_1000`, `cdr_per_1000`, `tfr_2026`, `frac_18_49` |
| **Pins dos CSV crus** | `age_structure_2026.json.files` | — | `WPP2024_PopulationByAge5GroupSex_Medium.csv.gz` 29.948.947 B `a04d7d14…`; `…SingleAgeSex…` 66.954.143 B `31804a29…`; `…Demographic_Indicators…` 16.557.272 B `286ac36b…` — **os CSV não estão versionados**: `tools/build_age_structure.py:11` diz "baixados crus em `tools/data/`, gitignored" |
| Urbanização de referência | `data/definitions/population/urban_share_reference.json` | World Bank **SP.URB.TOTL.IN.ZS**, 2025 | **10 nações**; `urban_share` 0..1; **sem projeção** |
| Estados admin-1 (interior) | `data/definitions/population/state_regions.json` (4.226 estados) | geoBoundaries/equivalente do repo | `population_2026`, `city_id`, `provinces` |
| Desigualdade (quintis/Gini) | `data/definitions/economy/inequality.json` (154/179 observadas) | World Bank **SI.DST** / **SI.POV.GINI** | quintis por nação |
| Emprego por setor + informalidade | `data/definitions/economy/sector_employment.json` | **ILOSTAT 2023** (modeled) | `agriculture`, `industry`, `informal` por âncora |
| Cultura e religião | `data/definitions/culture/cultures.csv`, `city_cultures.csv` | censos/estimativas citadas no próprio CSV | distribuição por cidade |
| Escolaridade (perfil atual) | `sim_labor.h:20-23` | **parâmetro declarado** (ordem de grandeza Barro-Lee/UNDP, `GAME_STATE.md:406`) | **não é dado** |

**Lacunas que o R5 precisa fechar (tarefa de dados, com dono):**

| ID | Dado | Fonte proposta | Colunas exatas | Sem ela |
| --- | --- | --- | --- | --- |
| **D1** | Escolaridade real por faixa etária | **Barro-Lee 2013 v2.2** + **UNESCO UIS**; **ano 2010** (v2.2 cobre 1950-2010) | Barro-Lee: `WBcode, year, agegrp, yr_sch, yr_sch_pri, yr_sch_sec, yr_sch_ter, lu, lp, ls`; UIS: `GEOUNIT, YEAR, AGE_GROUP, LEVEL, OBS_VALUE` | **R5e bloqueado**; `education_seed = "none"` |
| **D2** | Urbanização projetada (trajetória) | **UN WUP 2024** (ou World Bank SP.URB com série) para as **179** nações, **inclusive as 10** | `ISO3, year (2026..2050), urban_share` | **R5f bloqueado** (o nível sozinho dá fluxo zero) |
| **D3** | Desemprego observado por país + **classificação de renda** | **ILOSTAT** `SDG_0852_SEX_AGE_RT_A` / `UNE_DEAP_SEX_AGE_RT_A` + **World Bank country classification FY2026** | ILOSTAT: `ref_area, time, classif1 (sex/age), obs_value`; WB: `Economy, Code, Income group` | a faixa do gate E fica sem âncora (banda escolhida *a posteriori* = circular) |
| **D4** | Distribuição política | **não há fonte no repo** | — | **ausência declarada** (distribuição vazia), nunca inventada; **§8-Q12** |
| **D5** | Expectativa de vida (validação) | WPP 2024 `LEx` (já no arquivo de indicadores) | `ISO3_code, Time, LEx` | `e0` sai só do modelo, sem comparação |
| **D6** | Mortes por faixa (opcional) | `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz` | `ISO3_code, Time, AgeGrp, Deaths` | os 8 pesos ficam na **duplicação de taxa** (§2.3) e o `e0` fica só com o modelo |
| **D7** | Estrutura 8 faixas + sexo + `k_tfr` | derivado dos **mesmos** CSV pinados (P1) | `bands8.age_0_14…age_75_plus`, `female_frac`, `w15_49_frac`, `φ_45_49`, `k_tfr` | `cohorts_ready = false` em todo mundo (legado) |

## 7. Esforço (engenheiro-dia, sem QA)

| Sub-fase | Esforço | Observação |
| --- | --- | --- |
| R5.0 instrumentação + pin da base (10/90/365) | 2 | status + export + 3 medições |
| R5a coortes + builder 8 faixas (D7) | 4 + **1 de dados** | estrutura, invariantes, migração v45→v46 |
| R5b Maslow + colchão + dívida | 3 | eixo de 5 degraus + orçamento elástico |
| R5c TFR + modificadores + e0 | 3 | + 1 dia de builder (série WPP) |
| R5d emprego persistente + hibernação + prêmio + `unemployment_rate` | 3 | pêndulo, alocação nível→célula, fix do piso |
| R5e escolaridade | 3 + **2 de dados** | bloqueado por D1 |
| R5f migração (2 camadas) | 3 + **1 de dados** | bloqueado por D2 |
| R5g flip + GAME_STATE | 1 | re-pin |
| **Total** | **~22 + 5 de dados** | sem contar as ~10–12 h de máquina (§4.4) |

## 8. Perguntas abertas ao dono

As **8 originais seguem numeradas**; cada uma foi atualizada pelo que a rev2 corrigiu, e a
coluna "mudou?" diz o que mudou. **Q9–Q12 são novas**: são as decisões que o QA mostrou
estarem escondidas como default (§8 do relatório).

| ID | Pergunta | Por que é decisão dele | Mudou na rev2? |
| --- | --- | --- | --- |
| **Q1** | **"Escala 16,7%" e escopo da norma** — a que a escala se prende: à razão `urban_population ÷ population` do cenário (**2.105.914.306 ÷ 8.203.501.062 = 25,7%**, D-085/D-064), à `sim_population ÷ population` (**~1,33 bi ÷ 8,20 bi = 16,2%**), à escala da cesta ou a outra coisa? **E**: a norma pede cultura/religião/**política** semeadas; o plano declara **política vazia** (sem fonte no repo). Aceita vazio declarado ou quer a fonte Pew nesta fase? | Nomear o que fica mantido é o que o teste trava; e política vazia é decisão de produto (rev1 escondia como default). | **SIM** — os dois números passam a ser citados corretamente (25,7% e 16,2%, populações diferentes) e absorve a decisão de política (antes M14). |
| **Q2** | **Consumo por coorte (8×5 = 40 células) ou agregado no estrato (5)?** A proposta é 8×5 para trabalho e consumo, com 4,10 MiB (+1,30%) e save +360 números/pool. | É o trade-off fidelidade × custo do R5 inteiro; agora com o layout fechado. | **SIM** — números de memória/save refeitos para o layout único (40 células × 64 B). |
| **Q3** | **Gênero como dimensão plena** do estado (2× memória/save) ou só split demográfico (`people`/`female`)? | Muda memória (**4,10 → 8,19 MiB**) e save (**360 → 720 números/pool**). Sem mecanismo de gênero em salário/cesta, a dimensão plena só serve à demografia. | **SIM** — números corrigidos (eram 4,1→8,1 MB e +11→+19%). |
| **Q4** | **Subemprego (spec §4, aprovado 26/11)**: sai como **R5x** (sub-fase opcional do R5) ou **fase própria**? E: **autoriza D3/ILOSTAT + classificação de renda** agora (para a faixa do gate E ser uma medida, não uma banda escolhida depois)? | O subemprego está fora da lista do §12-R5; sem D3 a calibração do desemprego é circular. | **SIM** — absorve a pergunta de D3 (antes M10). |
| **Q5** | **Escolaridade**: autoriza o pipeline **Barro-Lee/UNESCO** (D1) agora, ou o R5e fica para depois com `education_seed = "none"`? **E**: aceita `education[3]` redefinido como `<8 / 8-12 / >12` anos derivados de `edu_years`, com o ano semeado **2010** (último observado da v2.2)? | Sem o dado, "escolaridade real" não existe; a redefinição de `education[3]` muda o sentido de uma chave usada por testes. | **SIM** — absorve o contrato de `education[3]` e o ano 2010 (antes M15). |
| **Q6** | **Moradia como degrau de Maslow**: o aluguel continua **obrigação reservada** (como hoje, `consumption.cpp:634-647`) ou vira degrau **elástico** (quem não paga é despejado)? | Muda o mercado de moradia (R4/city_gov) e o significado de "não pagar aluguel". | Não. |
| **Q7** | **Colchão de 6 meses** = 6 meses de **cesta alimentar** ou de **cesta completa**? **E**: a mesma constante governa a **abertura de negócio** (`services.cpp:145`); aceita que os dois caiam juntos para 6 meses (o gate B mede comida e negócios)? | Se for cesta completa, o colchão efetivo é maior e o risco do bug F3 diminui; o 2º uso não estava declarado. | **SIM** — absorve o 2º uso do `kFoodReserveDays` (antes M16). |
| **Q8** | **Migração**: a âncora é a **trajetória WUP** (P6) e vale investir na série para as **179** nações (D2) — inclusive as 10, sem a qual o R5f fica bloqueado? O rateio regional pro rata do estoque rural é aceitável (não existe alvo por cidade)? | Muda o alcance do item "migração recalibrada" e o custo de dados; o rateio é uma escolha de mecanismo. | **SIM** — absorve o bloqueio por D2 e o rateio declarado (antes A5/M20). |
| **Q9** | **`k` do TFR**: a rev2 **já decidiu** `k` **por nação** (dado) e descartou a constante mundial com o erro medido (p50 6,49% / p95 17,54%). Confirma a decisão — ou quer a constante mundial aceitando que o CBR do dia 0 não seja reproduzido por nação? | Muda a fidelidade do dia 0 e o gate D; a decisão da rev2 é de desenho, não de dado. | **NOVA** (era a decisão escondida de K1). |
| **Q10** | **Mortes por idade**: os 8 pesos saem por **duplicação de taxa** (sem dado novo, massa preservada) e o `e0` por tábua abreviada do modelo. Autoriza buscar **D6** (WPP mortes por idade) para o gradiente 65-74/75+ e um `e0` melhor, ou fica a duplicação? | Sem D6 não há gradiente dentro de 65+; buscar ou não é custo de dados. | **NOVA** (era a decisão escondida de M11). |
| **Q11** | **Prêmio salarial**: o fix passa a ser **piso por nível** escalado pela razão do próprio modelo, o que **restaura o 1,30 por construção** em país pobre; o gate vira "a escola abre" com A/B contra a regra antiga. Aceita o prêmio como **política declarada** nesses países, ou quer que ele **emerja** do mercado (e aí o piso não pode ser aplicado aos níveis superiores — com o risco de a escola continuar fechada)? | É uma escolha de política salarial: o gate atual não distingue "prêmio construído" de "prêmio emergente". | **NOVA** (era a decisão escondida de A8). |
| **Q12** | **Política como distribuição**: vazio declarado nesta fase (aceite) ou fonte **Pew** agora? Se Pew, qual recorte (religião × política por país) e quem é o dono do pipeline? | A norma pede distribuição semeada; vazio é decisão de produto, não ausência técnica. | **NOVA** (era a decisão escondida de M14; a Q1 também toca nela — se o dono responder aqui, a Q1 fica só com a escala). |

**Decisões que deixaram de ser pergunta (resolvidas por dado ou por desenho):**

| Antes | Resolução |
| --- | --- |
| `k` global × por nação | **Resolvido**: `k` por nação (P7) + diagnóstico do erro da mediana. Confirmar em Q9. |
| Estrutura de 40 × 80 células | **Resolvido**: 40 células (P2); alternativas descartadas em §3.1. |
| Gate A com `≤ 3` falências | **Resolvido**: pin do horizonte (§4.2/§4.3-A). |
| Item 3 do R5d (folha da fazenda) | **Resolvido**: no-op removido (A3). |
| Prêmio medido "contra o piso do destino" | **Resolvido**: removido (não operacional). |

## 9. Referências

- Normativo: `REWORK_spec_mestre.md` §12 (R5), §1.1, §4, §7 — **não anexado ao repo**;
  transcrito no §0 (sem fonte verificável, declarado).
- QA da rev1: `G:/opengs_tmp/qa_r5_plano.md` (01/12/2026) — 1 CRÍTICO, 8 ALTO, 22 MÉDIO,
  8 BAIXO; mapa achado→correção no §0.3.
- Código medido: `gdextension/src/sim/strata.cpp`, `consumption.cpp`, `demography.cpp`,
  `labor.cpp`, `migration.cpp`, `informality.cpp`, `services.cpp`, `prices_cost.cpp`,
  `region.cpp`, `sim_types.h`, `sim_constants.h`, `sim_labor.h`, `save/pop.cpp`,
  `save/region.cpp`, `save/city.cpp`, `edge/status_city.cpp`, `edge/status_nation.cpp`,
  `economy_sim.cpp`.
- Docs de fase anteriores: `docs/economy/B1_demography.md`, `B2_strata.md`, `B3_region.md`,
  `B4_migration.md`, `M2_marco.md:320` (migração 0,0003%), `GAME_STATE.md:27` (três
  populações), `:146` (849 cidades), `:406` (F7), `:407` (F8), `:411` (F9), `:1455`
  (D-101/v25), `:1537` (fechamento do R4c1).
- Rework: `docs/economy/rework/R0.md` (formato do portão e dos pins, 683,9 s),
  `R4_plano.md:812-848` (pins e gates A/C do R4), `R4.md:895/931` (baseline de 12
  falências), `R4.md:1282-1291` (pins do R4c, `4735e47f`, `wall_s` 765,0 s),
  `R4.md:2123` (pins do R4c1).
- Perf: `docs/economy/perf/baseline_A0.json` (rodada 1: `tick_wall` p50 34,864 / p95
  41,751 ms; agregado p50 36,576; `income` 0,7672; `labor` 0,1031; `status` 16,3807;
  `status_cities` 11,7403; `mem_static_mb` 314,486),
  `docs/economy/perf/turbo.md:85-106` (debug: ~227–240 ms/dia com IA, host Ryzen 7 5700X3D).
- Dados: `data/definitions/population/{age_structure_2026,urban_share_reference,state_regions}.json`,
  `data/definitions/economy/{inequality,sector_employment,rework}.json`,
  `data/definitions/culture/{cultures,city_cultures}.csv`, `tools/build_age_structure.py`.
- Testes que o R5 vai tocar/rodar: `tools/strata_test.gd`, `population_age_test.gd`,
  `population_demo_test.gd`, `labor_market_test.gd`, `b4_migration_test.gd`,
  `b3_region_test.gd`, `services_test.gd`, `economy_save_load_roundtrip_test.gd`,
  `economy_save_load_v11_compat_test.gd`, `economy_integration_test.gd`,
  `economy_ai_test.gd`, `economy_world_test.gd`, `sim_unit_tests` (C++,
  `test_save_v45.cpp`).

## Anexo — aritmética reproduzível (rev2)

**TFR: dispersão de `k` e erro da constante mundial** (sobre
`data/definitions/population/age_structure_2026.json`, 179 nações; `W15-49` aproximado por
`b(15-24) + b(25-44) + 0,25·b(45-64)` porque a idade simples não está versionada — a
aproximação muda `k` em ~1%, não a dispersão):

```
k_n = (cbr/1000) / (tfr · w15_49)        w15_49 = W15-49 / P
n=179; k min 0,00826 | p50 0,01484 | max 0,01800        (spread 2,18×)
erro |k_n/k_med − 1|: p50 6,49% | p95 17,54% | max 44,32%
piores: QAT −44,3% | OMN −29,0% | KWT −27,8% | BHR −27,6% | NPL +21,3% | CAF +19,7%
```

**Nascimentos (unidade):** `births_mês = k_n · TFR · W15-49 / 12` com
`k_n = CBR/1000 · P / (TFR · W15-49)` ⇒ `births_mês = CBR/1000 · P / 12` — igual ao
caminho de hoje no dia 0.

**Memória:** 40 células × 64 B = 2.560 B/pool; × 1.678 pools = 4.295.680 B = 4,097 MiB;
4,097 / 314,486 = **+1,30%**.

**Save:** 40 × 9 = 360 números/pool; 360 × 19 B = 6.840 B → × 1.678 = **11,5 MB** (JSON);
360 × 10,7 B = 3.852 B → × 1.678 = **6,5 MB** (base64).

**Migração (fechamento do gap):** `1 − (1 − 1/180)^12 = 0,0646` ⇒ **6,5%** do gap em
365 d com vaga livre; piso do gate = **4%**.

**Razão urbana do dia 0:** 2.105.914.306 / 8.203.501.062 = **25,67%**.
