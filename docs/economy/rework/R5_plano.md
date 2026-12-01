# R5 — Pessoas: plano de implementação (rev1)

> Branch `rework/r5-pessoas`, worktree `G:/projetos/opengs-wt-r5`, base **`5de25c15b2a7e242e9a528cc47b4576467c8a744`**
> (`rework/r4-precos`, R4c2 WIP). `main` na abertura = **`931bccb26a203ff57a80a8650ee2a0857052279a`** (R3, sem R4).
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
| **P1** | As 8 faixas são **0-14, 15-24, 25-34, 35-44, 45-54, 55-64, 65-74, 75+**. | Mapeamento **exato** dos grupos de 5 anos do arquivo WPP que já está no repo (`age_structure_2026.json` → `WPP2024_PopulationByAge5GroupSex_Medium.csv.gz`). Nenhum dado novo. |
| **P2** | O **estado** é 8×5×2 = 80 células por pool; o **consumo** agrega em 8×5 = 40 (gênero entra só na demografia/trabalho). | Perf: consumo é a fase cara (`income` 0,767 ms/dia contra `labor` 0,103 ms/dia, `baseline_A0.json`). Consumo por gênero não tem mecanismo (não há diferença de cesta modelada) — seria custo sem física. |
| **P3** | `kMaxNeedsLevels` **não** cresce de 3 para 5 na primeira rodada: os 5 degraus de Maslow são um **eixo novo** (`maslow_level`, 0..4) e `income_level_share[4]` continua publicado com o sentido antigo. | A UI lê `needs_level` (`core/ui/screens/population_screen.gd:508`) e o status publica `income_level_share[4]`. Crescer o array muda contrato de tela fora do escopo do R5. |
| **P4** | As chaves de status existentes (`income_strata`, `stratum_population`, `income_level_share`, `age_bands`) passam a ser **projeções derivadas** das coortes. | Testes e telas leem essas chaves; o R5 não pode quebrá-las (`strata_test`, `economy_world_test`, `population_age_test`). |
| **P5** | O flag de cada sub-fase é **independente** e o compilado é **OFF** (`PeopleRework{}`), como `ExternalRework`/`PricesRework`. | Um mundo sem `definitions` mantém a regra de hoje, bit a bit. |
| **P6** | A **âncora de migração** é um **horizonte declarado de convergência** para a urbanização de referência, **não** um número de fluxo. | O `urban_share` já vem do dado no dia 0 (`sim_types.h:1496-1499`) — ancorar "no mesmo dado" daria fluxo zero por construção (§2.6). |

## 1. Arquitetura atual (medida no código, base `5de25c15`)

Escala do mundo: **849 cidades, 179 nações** no cenário (`data/definitions/scenario/cities.json`,
`GAME_STATE.md:146`), **8.203.501.062** pessoas somadas no dia 0 (D-085), população exibida
**8,20 bi** com `simulation_population` ≈ **1,33 bi** (`GAME_STATE.md:27`). Cada cidade tem
**dois pools** de população: o **urbano** (`Pop`, aglomeração) e o **interior** (`Region`,
estados admin-1 de `state_regions.json`, 4.226 estados → 849 cidades, D-085).

### 1.1 Onde as pessoas vivem hoje

| Estrutura | Arquivo:linha | Conteúdo |
| --- | --- | --- |
| `Pop` | `gdextension/src/sim/sim_types.h:635` | pool **urbano** da cidade; `population`, `labor_force`, `employed`, `unemployed`, `savings`, mercado de trabalho por **3 níveis de escolaridade** e por **5 quintis** |
| `Pop::age_band[5]` | `sim_types.h:708` | 5 faixas **0-14, 15-24, 25-44, 45-64, 65+** (B1) |
| `Pop` estratos | `sim_types.h:796-837` | `strata_ready`, `strata_income_share[5]`, `stratum_people[5]`, `stratum_wage/capital/rent/transfer/net_income[5]`, `stratum_savings[5]`, `stratum_wealth[5]`, `stratum_tenure[5][3]`, `stratum_education_mix[5][3]`, `stratum_level[5]` |
| `Pop` escolaridade | `sim_types.h:715-745` | `education[3]`, `participation[3]`, `labor_force_by_level[3]`, `employed_by_level[3]`, `unemployed_by_level[3]`, `vacancies_by_level[3]`, `unfilled_by_level[3]`, `wage_by_level[3]`, `studying[2]` |
| `Pop` classes F7 | `sim_types.h:775-779` | `class_population[3]`, `class_income_level[3]`, `income_level_share[4]` — **terceira classificação**, ancorada no Gini |
| `Region` | `sim_types.h:1485` | pool **interior**: `region_pop`, `age_band[5]` (`:1505`), `stratum_people[5]` (`:1510`), `stratum_savings[5]`, `cash`, `employment`, `income` |
| Contagem | `sim_types.h:150` | `kIncomeStrata = 5`; `sim_types.h:143` `kEducationLevels = 3`; `sim_constants.h:182` `kAgeBands = 5`; `sim_types.h:136` `kMaxNeedsLevels = 3` |

**Três classificações paralelas de pessoas** convivem hoje: escolaridade (3), quintil de
renda (5) e classe de consumo derivada do Gini (3). O R5 funde as três (normativo item 1):
escolaridade vira atributo da coorte, a renda **emerge** do pagamento das coortes, o nível
de consumo é derivado da renda.

### 1.2 Demografia hoje: CBR, sem TFR

`gdextension/src/sim/demography.cpp`:

- `seed_demography` (`:25`): reparte `simulation_population` pelas 5 faixas do
  `age_structure_2026.json`; sem estrutura nacional **não inventa coorte** (`:33`).
- `apply_demography` (`:61`): a população **é** a soma das coortes (`:73-74`); idade ativa
  = faixas 1+2+3 (`:77`); `reconcile_city_population` (`:182`) reconcilia urbano+interior.
- `phase_demography` (`:101`): cadência **mensal** escalonada por cidade (A6, `:105-108`),
  laço **serial** (determinismo, `:102-104`).
- **Nascimentos** (`:136`): `births = total × CBR/1000 / 12`. **Não há TFR no caminho**: o
  campo `AgeStructure::tfr` existe e é carregado (`world_state.h:163-170`,
  `economy_sim.cpp:4975`), mas **nenhuma linha o consome**.
- **Mortes** (`:138` → `informality.cpp:438-492`): base CDR × (1 + severidade
  fome/saúde), repartida por faixa com `kAgeDeathWeight[5] = {0,25; 0,10; 0,30; 0,85; 3,40}`
  (`sim_constants.h:196`) e `kAgeMortalityVulnerability` (`:1125`), excesso de fome
  `kFamineMortalityWeight` (`:1122`). **Isto é mantido** (normativo item 3).
- **Envelhecimento** (`:141-152`): fração anual por faixa ÷ 12 (`kAgeAgingAnnual`), última
  faixa não sai — é o que dá a **resolução de 5 faixas** ao fluxo.

**Consequência medida:** com 5 faixas grossas o envelhecimento é um salto grande por faixa
(25-44 → 45-64 em um mês de 20 anos de largura), e não existe nenhuma dependência da
fecundidade da renda/escolaridade/urbanização. A "projeção ONU" de hoje é **constante**:
o `age_structure_2026.json` traz **um ano** (2026) — não há série projetada no save.

### 1.3 Estratos e escolaridade hoje

`gdextension/src/sim/strata.cpp`:

- Semeadura por **quintis observados** (World Bank SI.DST via `inequality.json`) ou proxy
  lognormal do Gini (`:157-186`); **população de cada quintil = 20%** (`:190-191`, `:340`).
  O dado entra na **renda**, não no tamanho do grupo — premissa que o R5 mantém (coorte
  é população, não quintil por construção).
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
  (`informality.cpp:370-373`) — precisa de destino explícito no R5 (§2.2).
- **Hierarquia F3** (`needs.json`): 3 níveis `basic`(1) / `life`(2) / `luxury`(3)
  (`kMaxNeedsLevels = 3`), gasto **sequencial** por nível com **teto de renda**
  `level_cap[s]` (`:612-628`) e elasticidade por nível (`needs_level_elasticity`, `:23`).
  Os 5 degraus do Maslow **cabem nesta máquina** — o que falta é o degrau de moradia e o
  de serviços básicos como níveis próprios, e a fatia elástica.
- **Reserva de segurança — 10 anos de cesta** (`:648-651`):
  `food_reserve = need_s[s] × kFoodReserveDays × food_unit_cost` com
  **`kFoodReserveDays = 3650,0`** (`sim_constants.h:492`). O comentário do próprio
  arquivo (`:485-491`) declara que ela existe porque **sem colchão o conforto drenava a
  poupança que importa comida** (EGY/SAH em 365 d). **Baixar para 6 meses reabre esse
  risco** — é o risco #6 do §5 e tem gate próprio.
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
- **Hibernação — o furo medido:** `building.workers` é zerado quando `mothballed`
  (`:502-504`), mas (a) a **vaga continua existindo** no cálculo de `vacancy` (`:413-435`
  não consulta `mothballed`) e (b) a **folha continua sendo paga**: `operating_of(city,
  building, false)` é chamado com `false` de propósito (`:506-509`, `:569-571`) — o
  comentário diz literalmente "a folha historicamente NÃO zera a planta hibernada".
  Ou seja: planta hibernada **emprega e paga**. O normativo item 4 manda corrigir.
- **Salário** (`update_wages`, `:729-840`): folha-alvo = `labor_share(index do país) × VA`
  (`:735-744`), prêmio relativo `kLaborWageRatio = {1,00; 1,15; 1,30}` (`sim_labor.h:48`)
  × aperto × margem (`:797-818`), passo diário pela rigidez (`:833-836`).
- **BUG do prêmio invertido (país pobre)** — mecanismo localizado: o **piso de
  subsistência** (`:749-775`) é `floor = max(salário_mínimo, comida_mais_barata ×
  kNeedPerCapita × população ÷ vagas_preenchidas)` e é aplicado **igual aos três níveis**
  por `std::clamp(next, floor, 100.0)` (`:837`). Em país pobre (índice de renda ~0,37,
  muitos dependentes por vaga) o `floor` **domina os três alvos** → `wage_by_level` = floor
  nos três → `premium = 1,00 < 1,15` → **matrícula zero para sempre**. O prêmio não fica
  "invertido numericamente": ele fica **achatado em 1,00** e a escola nunca abre, que é o
  efeito observado. Correção proposta no §2.4.
- **Agregação publicada:** `pop.employed`, `pop.unemployed` (contagens) e
  `unemployment_by_level[3]` (`edge/status_city.cpp:266`, `:310-311`, `:375`). **Não existe
  taxa de desemprego agregada por região/nação** — o `edge/status_nation.cpp` não publica
  desemprego. É o que o normativo item 4 pede.

### 1.6 Migração hoje: 0,0003% do estoque

`gdextension/src/sim/migration.cpp`:

- **Êxodo rural** (`migrate_region_to_urban`, `:200`): só dispara se
  `gap = (utilidade_urbana − renda_rural)/renda_rural > kMigrationGapThreshold = 0,10`
  (`:219-223`, `sim_constants.h:265`); fluxo = `rural_pop × kMigrationMonthlyMax(0,005) ×
  drive` (`:226`, `sim_constants.h:260`), limitado por **vaga de moradia** (`:238-244`).
  Origem da vaga: `urban_vacancy_people` — o interior só migra se houver **moradia vazia**.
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
  o que alimenta `Region::urban_share` (`sim_types.h:1496-1499`; status publica
  `urban_share` e `urban_share_ref`, `economy_sim.cpp:4457-4459`). Para as outras **169**
  nações o campo é `-1` (ausência declarada).

### 1.7 Save v45: o que é estado e o que é derivado

- `kSaveVersion = 45` (`sim_constants.h:173`). Bloco de população por cidade em
  `gdextension/src/sim/save/pop.cpp`: escalares (`:30-54`), necessidades F3 (`:65-93`),
  coortes `age_bands[5]` (`:97-106`), bloco `labor` com os 3 níveis (`:109-149`), bloco
  `strata` com os 5 quintis (`:155-180`). O bloco do interior é `save/region.cpp:30-234`.
- **Derivado, não gravado:** `strata_from_data` (`sim_types.h:833`), multiplicadores de
  infra, `employment_mix`, `satisfaction` de região, `sys` de diagnóstico.
- **Ordem de escrita importa:** `save/city.cpp:27` registra o hash do bloco
  (`c78191571b2711b3`) e avisa "qualquer reordenação muda os bytes do save".
- **Snapshot do CLI ≈ 81.447.236 B** no v45 (D-101, `GAME_STATE.md:1455`) — é a base para
  estimar o crescimento do save no §3.2.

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
6. **Comida**: o portão M2 no horizonte do pin (113/104/112 de 179, `R4_plano.md:121`) e
   as falências ≤ 3 (R4, `R4_plano.md:844`).

## 2. Modelo proposto

### 2.1 R5a — Coortes 8×5×2 (estrutura)

**Estado.** Um pool (urbano `Pop` ou interior `Region`) ganha uma tabela de coortes:

```
CohortCell[8][5]            // faixa etária × estrato de renda
  double people             // pessoas na célula (Σ sobre gênero)
  double female            // mulheres na célula (fértil = idades 1..3 ∩ 12-49, ver §2.3)
  double employed          // emprego PERSISTENTE (§2.4), não recalculado do zero
  double unemployed        // força − emprego, com memória
  double wage_income       // salário do dia da célula
  double savings           // poupança da célula (dinheiro conservado)
  float  edu_years         // escolaridade média (anos) — ATRIBUTO da coorte (§2.5)
  float  hires_ema         // memória do pêndulo: contratações (EMA)
  float  layoffs_ema       // memória do pêndulo: demissões (EMA)
  float  u_rate_ema        // desemprego com história
```

80 células × 1 pool. **Dimensão de gênero:** `people` e `female` guardam o split; tudo o
mais (emprego, poupança, renda) é da célula, porque **não existe mecanismo de gênero** em
salário/cesta no modelo e criar um seria número inventado. Se o dono quiser gênero como
dimensão plena de estado (2× memória e 2× save), é a pergunta §8-Q3.

**Regras de coerência (invariantes de código, com asserção no teste):**

- `Σ células.people == pool.population` (substitui `rescale_strata_population`, `strata.cpp:332`).
- `Σ_{estrato} células.people == age_band[f]` para as 5 faixas antigas (projeção, P4).
- `Σ_{faixa} células.people == stratum_people[q]` (projeção, P4).
- `Σ células.savings == pool.savings` (a poupança só muda de dono).
- Nenhuma célula negativa; a correção de resíduo de arredondamento vai para a célula
  mais populosa (mesma técnica de `strata.cpp:45` e `:591-601`).

**Renda EMERGE (unifica as classificações).** O estrato deixa de ser atribuído: cada
célula recebe (a) o salário do **seu** nível de escolaridade × dispersão do estrato
(`wage_factor`, herdado de `strata.cpp:194-241`), (b) capital/aluguel pelos **donos**
(`stratum_capital_share`, hoje em `strata.cpp:110-123`) e (c) transferência
per capita. A **posição na distribuição** é medida, não atribuída — o mesmo princípio de
`strata_gini` (`strata.cpp:540-564`): "o Gini do dia 365 não é ancorado; ele é medido".
O que o R5 muda é **a unidade de medida**: quintil de pessoas → célula (faixa × estrato),
e o quintil publicado vira a soma das células (P4).

**Mobilidade:** a mobilidade mensal de `phase_strata` (`strata.cpp:646-722`) passa a mover
**células inteiras** (mesma faixa etária, estrato ±1), preservando `people` e `savings`.
A poupança acompanha (como hoje) — é o que mantém a conservação.

**Cultura/religião/política:** **fora** da coorte (normativo). Viram distribuições do pool,
lidas de `data/definitions/culture/city_cultures.csv` (o arquivo já traz
`city_id,nation,city,cultures` por cidade, ex.: `ABW-ORA → neerlandes:88;outras:12`) e de
`cultures.csv` (religião por cultura). **Política não tem fonte no repo** — entra como
distribuição vazia declarada (§6).

### 2.2 R5b — Maslow: 5 degraus, fatias elásticas, fim dos 45%

**Degraus** (eixo novo `maslow_level` 0..4, P3):

| Nível | Nome | O que consome hoje | Como entra |
| --- | --- | --- | --- |
| 0 | **comida** | cesta alimentar (`consumption.cpp:192-197`) | **mantido** (é o `needs_food_level`) |
| 1 | **moradia** | `housing::daily_rent_obligation` reservado (`consumption.cpp:634-647`) | passa a ser **degrau explícito**: aluguel/condomínio/energia de casa |
| 2 | **serviços básicos** | `service_spend` 45% (`:217-223`) | **substitui o rateio**: saúde/educação/transporte/água pagos por demanda, não por fatia fixa |
| 3 | **conforto** | níveis `life` do `needs.json` | herda a cesta `life` |
| 4 | **luxo** | nível `luxury` do `needs.json` | herda a cesta `luxury` |

**Fatia elástica à renda.** Para cada célula e cada degrau, o orçamento disponível é
reservado em **ordem de prioridade** (comida → moradia → básicos → conforto → luxo) e a
fatia de cada degrau acima do básico cresce com a renda per capita **relativa** da célula:

```
gasto_max[k] = clamp( w_k(renda_rel) , 0, 1 ) × orçamento_após_comida_e_moradia[k-1]
w_k = kMaslowElasticity_k × (renda_per_capita_célula / média_do_pool)^kMaslowIncomeExponent
```

`kMaslowElasticity_k` e `kMaslowIncomeExponent` são **modelo declarado** (calibrados no
laboratório, como `kStrataSavingRate` em `sim_constants.h:586`), **não** dado observado.
O que o dado sustenta é a **ordem** (Lei de Engel: a fração de comida cai com a renda) e a
existência de patamares — não os números.

**O que morre:** `kServiceSpendShare = 0,45` deixa de ser rateio compulsório de renda. O
**pool** de serviços informais do interior (`informality.cpp:370-373`) passa a ler a
**demanda efetiva** do degrau 2 das células do interior (o pool não desaparece: muda de
base — e a conservação é verificada).

**Reserva de segurança: 6 meses.** `kFoodReserveDays` 3650 → **`kFoodReserveMonths = 6`**
(≈ 182,5 dias). Alinha com `banks.liquidity.protected_food_months = 6,0`
(`data/definitions/economy/rework.json`), que já existe — a checagem de dupla contagem
fica no §5-R6. **Risco declarado:** o colchão de 10 anos foi criado para o conforto não
drenar a poupança que importa comida (EGY/SAH; `sim_constants.h:485-491`). O gate B
(§4.3) reprova se a comida piorar vs o pin.

**Dívida de família:** `stratum_debt` deixa de existir como campo do núcleo e **sai do
save** (v46 não grava a chave `debt`; o load de v45 ignora). No **status** a chave continua
publicada com `0,0` para não quebrar consumidor (a remoção de chave de status é mudança de
contrato e será feita junto da tela, fora do escopo do R5).

**Provisórios mantidos** (normativo): renda externa de subsistência
(`consumption.cpp:158-182`, `kStrataExternalEqualShare`) e imposto flat
(`kTaxRate = 0,15`, `sim_constants.h:568`) — nenhum dos dois é tocado.

### 2.3 R5c — Demografia: TFR × mulheres férteis, com modificadores vivos

**Nascimentos.** Sai `births = total × CBR/1000/12` (`demography.cpp:136`); entra

```
births_mês = kBirthsPerWomanYear × TFR_efetivo × Σ_f mulheres_férteis[f] / 12
```

mulheres férteis = `female` das células com idade em **15-49** (faixas 1..3, com 45-49
dentro da faixa 45-54 — a fração 45-49 vem do **arquivo de idade simples** que já está no
repo: `WPP2024_PopulationBySingleAgeSex_Medium_2024-2100.csv.gz`, usado hoje só para
`frac_18_49`).

**`kBirthsPerWomanYear` não é inventado: é calibrado por construção.** No dia 0 o modelo
tem **duas** medidas da mesma coisa — o TFR do arquivo e o CBR do arquivo. Resolvemos

```
k = (CBR/1000 × 12 × P) / (TFR × W15-49)
```

por nação e usamos a **mediana mundial** como a constante do modelo. O teste publica a
dispersão de `k` entre as 179 nações (diagnóstico declarado): se a mediana reproduzir o
CBR de cada nação dentro de uma banda, o motor TFR é **equivalente ao CBR no dia 0**, e a
diferença futura vem só dos modificadores. É a forma de ter TFR sem número novo.

**Cenário NEUTRO (projeção ONU).** O arquivo WPP já no repo
(`WPP2024_Demographic_Indicators_Medium.csv.gz`) contém TFR, CBR, CDR e **LEx** para
**1950-2100**; o builder (`tools/build_age_structure.py:145-155`) hoje lê **só 2026**.
O R5c estende o builder para extrair a **série projetada 2026-2100** de TFR e CDR por
nação (`tfr_by_year`, `cdr_by_year`). Cenário neutro = seguir essa série, sem modificador.
**Isso é dado, não modelo** — e é o que torna "projeção ONU = cenário neutro" literal.

**Modificadores VIVOS** (modelo declarado, calibrado no laboratório):

```
TFR_efetivo = TFR_neutro(y) × (renda_rel)^a × (edu_years/ref)^b × (urban_share)^c
CDR_efetivo = CDR_neutro(y) × (1 + severidade_fome) × (1 − saúde_normalizada)
```

com `a < 0` (transição demográfica: renda ↓ fecundidade), `b < 0` (escolaridade feminina
↓ fecundidade), `c < 0` (urbanização ↓ fecundidade); e o CDR **já** tem o excesso por
fome e o fator de saúde em `mortality_month` (`informality.cpp:438-492`) — o R5 só
acrescenta o **multiplicador de cenário neutro** por ano. A forma funcional é a declarada;
os expoentes são calibrados para reproduzir a transição observada (o teste compara
`TFR_efetivo` com o TFR de 2100 do próprio WPP como **alvo de ordem de grandeza**, não como
verdade por país).

**Expectativa de vida (métrica derivada).** Sai da **tabela de vida do modelo**: com
`kAgeDeathWeight` e as coortes do dia, calcula-se `e0` por pool e agrega-se por nação
(ponderação populacional). É **derivada**, não semeada. `LEx` do WPP entra **só como
validação** no teste (o relatório mostra `e0_modelo − LEx_WPP` por nação e a mediana do
erro) — e a divergência fica declarada, não "corrigida" no dado.

**Mortes por faixa:** mantidas (normativo), com os **8 pesos** obtidos por interpolação
dos 5 pesos atuais (`sim_constants.h:196`) — procedimento declarado, sem número novo: os
pesos de 65-74 e 75+ saem do próprio perfil (3,40 para 65+ é dividido pela razão WPP de
mortes 65-74 : 75+ por nação). Se a razão não existir, o peso é o de 65+ (ausência
explícita).

### 2.4 R5d — Emprego persistente (pêndulo) + fix do prêmio invertido

**Pêndulo com memória.** Por célula, no dia:

```
vagas_célula        = vagas do nível de escolaridade × peso da célula na força do nível
contratações        = kMatchRate × min(desempregados, vagas_abertas)          (por dia)
demissões           = kSeparationRate × empregados + demissões_extra
  demissões_extra   = Σ plantas HIBERNANDAS/fechadas que empregavam a célula
                    + Σ fazendas FORA DE SAFRA que empregavam a célula
empregados(t+1)     = empregados + contratações − demissões      (≥ 0, ≤ força)
desempregados       = força − empregados                          (≥ 0)
```

- `kMatchRate` (recolocação) e `kSeparationRate` são **modelo declarado**, calibrados para
  a **taxa de desemprego de equilíbrio** cair na faixa observada do ILOSTAT por grupo de
  renda (§6); o status publica a taxa realizada para que a calibração seja auditável.
- `kSeparationRate` **não** é aplicado no mesmo dia da recolocação para não virar churn
  (o teste de estabilidade mede `switch_rate`).
- **A memória é o estado:** `hires_ema`/`layoffs_ema`/`u_rate_ema` guardam a história do
  desemprego (normativo: "desemprego com história") e vão para o save.

**Hibernação e fechamento demitem (correção do §1.5).** Duas linhas mudam de contrato:

1. `labor.cpp:413-435` — construção **`mothballed` não gera vaga** (hoje gera).
2. `labor.cpp:506-519` e `:569-581` — `operating_of(..., false)` vira `operating_of(...)`
   **sem** o `false` de compatibilidade para a planta hibernada, ou seja, folha = 0 como o
   `workers` já é. O comentário do arquivo (`:506-509`) declara que o `false` existe **para
   preservar o comportamento bit a bit** — exatamente o que o R5 remove, atrás de flag.

3. Fazenda fora de safra: a **vaga** já não abre (`:420-426`); o R5 estende o mesmo
   tratamento à **folha**, hoje multiplicada por `operating` (que não conhece a janela) e
   por `crop_liquidity_factor` (parcial). O desemprego sazonal passa a ser **visível** na
   taxa agregada — é o teste do item 4.

**Nível de agregação do emprego:** 8×5 = 40 células (P2). O gênero não entra no emprego
porque a participação hoje é por nível de escolaridade (`participation[3]`,
`sim_types.h:716`), não por gênero — inventá-la por gênero seria número sem fonte.

**Fix do prêmio invertido.** Duas mudanças, ambas mínimas:

1. O piso de subsistência **deixa de achatar os três níveis**: aplica-se o piso ao nível
   **básico** e os outros dois herdam a razão relativa —
   `floor[level] = floor_base × kLaborWageRatio[level] / kLaborWageRatio[0]` (razão
   existente, `sim_labor.h:48`). Nada de constante nova.
2. O **prêmio de matrícula** passa a ser medido contra o piso **do destino**, e o teste
   publica `premium` por nação: em país pobre o prêmio tem de ser **> 1,15** pelo menos
   para o nível superior, senão a escola continua fechada e o gate do R5e reprova.

Nenhuma das duas cria dinheiro: a folha continua limitada por `pay_scale`
(`labor.cpp:556-565`).

**Status novo:** `unemployment_rate` por **cidade**, **região** e **nação**
(`edge/status_nation.cpp` ganha o agregado ponderado por população; o da região usa
`Region` + `Pop`). Também `unemployment_history` (EMA) e `seasonal_layoffs` (contagem do
dia) para o item 4 ser auditável.

### 2.5 R5e — Escolaridade real (Barro-Lee/UNESCO) + matrícula

**Hoje:** o perfil de escolaridade é **paramétrico** por índice de renda
(`kLaborBasicEduLow/High`, `kLaborHigherEduLow/High`, `sim_labor.h:20-23`;
`apply_labor_profile`, `labor.cpp:841+`). Não há dado de escolaridade no repo.

**Proposta:** `edu_years` por célula, semeado de:

- **Barro-Lee 2013 v2.2** (`BL2013_MF1599_v2.2`), colunas `WBcode, year, agegrp,
  yr_sch, yr_sch_pri, yr_sch_sec, yr_sch_ter, lu, lp, ls` — `yr_sch` por grupo de idade
  (o arquivo usa grupos de 5 anos: 15-19…65+), que **mapeiam direto** nas faixas 1..7.
- **UNESCO UIS** (attainment mais alto concluído por faixa) como segunda fonte e para os
  anos que o Barro-Lee não cobre.

Pipeline novo `tools/build_education_attainment.py` (mesmo formato dos builders
existentes: `_sources.json` + `validate_*`), saída
`data/definitions/population/education_attainment.json` com
`{iso: {band: {"yr_sch": x, "share_level": [p0,p1,p2]}, "year": 2015, "source": "barro_lee"}}`
e `estimated:false` só quando o país existe na fonte. **Sem fonte → ausência declarada**
(`null`), nunca interpolação silenciosa; o núcleo cai no perfil paramétrico legado.

**Matrícula:** mecanismo mantido (`labor.cpp:359-389`), com o prêmio corrigido (§2.4). O
`edu_years` da célula sobe quando a coorte em formação conclui (`studying[2]`,
`:345-358`) — o núcleo passa a mover **anos de estudo**, não só o "nível" discreto, e o
`education[3]` publicado vira a **classificação derivada** de `edu_years`
(< 8 anos / 8-12 / > 12, bandas declaradas).

### 2.6 R5f — Migração recalibrada por urbanização

**O problema real (não é só o gatilho):** o `urban_share` do pool **já é semeado do dado**
(`sim_types.h:1496-1499`) no dia 0. Uma âncora "na urbanização observada" daria **fluxo
zero por construção** — o modelo já está no dado. Portanto a âncora tem de ser a
**trajetória**, não o nível:

```
alvo_urbanização(y) = urban_share_ref + (urban_share_proj(y) − urban_share_ref)
fluxo_mês = (alvo − urbanização_atual) × region_pop / horizonte_meses   (P6)
fluxo_mês = clamp(fluxo, 0, kMigrationMonthlyMax × rural_pop)            (teto existente)
fluxo_mês = min(fluxo, vagas de moradia no destino)                      (regra existente)
```

- `urban_share_proj(y)` = **World Urbanization Prospects (ONU)** por ano (novo campo no
  `urban_share_reference.json`: `urban_share_projection: {2026: .., 2030: ..}`), com
  `urban_share_ref` = 2025 (o que já existe).
- `horizonte_meses` = **declarado** (proposta: 180 meses = 15 anos), calibrado no
  laboratório — não é dado.
- **Cobertura:** o arquivo tem **10 nações**. O R5f só recalibra essas 10 com âncora real;
  as 169 restantes ficam com o mecanismo atual (gap de utilidade) e o status as marca
  `migration_anchor: "none"`. **Ampliar a série para as ~200 nações** (World Bank
  SP.URB.TOTL.IN.ZS + WUP) é tarefa de dados (§6-D1) e o dono decide se entra no R5f ou
  depois (§8-Q8).
- **Perfis etário e de estrato** (`kMigrationAgeWeight`, `kMigrationStrataWeight`) passam
  a operar sobre **células** (8×5) em vez de 5×5 — é o que "coortes por região" exige.
- Migração internacional: **fora** (política).

**Por que isso resolve o 0,0003%:** o fluxo deixa de depender do gatilho de 10% de
diferencial de renda (que quase nunca fecha no modelo) e passa a depender de um **gap
mensurável entre a urbanização do modelo e a trajetória projetada**, com teto e vaga. O
gate mede a urbanização resultante contra a projeção, com tolerância declarada.

### 2.7 R5x — Fuga para o subemprego (proposta, fora do R5)

Aprovado no spec §4 (26/11) e **ausente** do §12-R5. Desenho mínimo para o dono decidir:
quem fica desempregado além de `kSubemployMaxMonths` (declarado) entra em
**subemprego** (ocupação informal de baixa produtividade, renda < salário mínimo, sem
vaga formal); a taxa de subemprego entra no status e alimenta o degrau 0/2 do Maslow. É a
**saída endógena** que hoje não existe: o desemprego só sai por recolocação ou morte.
**Pergunta §8-Q4.**

## 3. Contrato, conservação e memória

### 3.1 Memória (estimativa)

Contagem de pools: **849** urbanos + **849** interiores = **1.698**; 20 cidades têm
`region_pop = 0` (D-085) → **~1.678** pools com população. Células: 80 por pool →
**134.240** registros.

| Variante | Bytes/célula | Por pool | Total RAM | Δ sobre `mem_static_mb` 314,5 (A0) |
| --- | ---: | ---: | ---: | ---: |
| **A (proposta, P2)** — 5 dbl + 5 f32 por célula + split de gênero por faixa (8 f32) | 60 | 2.432 B | **4,1 MB** | **+1,3%** |
| B — gênero como dimensão plena (80 células com `female` própria) | 60 | 4.800 B | 8,1 MB | +2,6% |
| C — tudo `double`, 12 campos, 80 células | 96 | 7.680 B | 13,0 MB | +4,1% |

A variante **A** é a recomendada: cabe em cache, o custo de um laço de 134.240 células
(≈ 8 MB) é dominado por banda de memória, não por página.

### 3.2 Save v45 → v47 (e por que o bump pode ser de 2)

`kSaveVersion` 45 → **46** na primeira sub-fase que gravar coorte (R5a). Blocos novos,
**aditivos**, por cidade e por região:

```
pop.cohorts = { "bands": [5,5], "cells": PackedFloat64Array }   // 8*5*6 = 240 números
pop.cohorts_meta = { "edu": ..., "hires_ema": ..., "layoffs_ema": ... }
```

| Cenário | Números/pool | JSON (~19 B/número) | Total (1.678 pools) | Δ no snapshot (81,4 MB) |
| --- | ---: | ---: | ---: | ---: |
| mínimo (people, employed, savings, edu) | 320 | 6,1 KB | 10,2 MB | **+13%** |
| completo (+unemployed, wage_income, EMAs) | 480 | 9,1 KB | 15,3 MB | **+19%** |
| completo em base64 (`PackedFloat64Array`, 10,7 B/número) | 480 | 5,1 KB | 8,6 MB | **+11%** |

Regras de migração (mesmo padrão do v19/v24/v25):

1. **v45 → v46**: cidade com `demography_ready` ganha coortes **derivadas** de
   `age_band[5]` × `stratum_people[5]` (repartição por `kStrataEducation` e proporção
   histórica de gênero do WPP), com **resíduo na célula mais populosa** para a soma bater
   exata. Cidade sem demografia: coortes vazias, `cohorts_ready = false` (perfil
   paramétrico legado, igual a hoje).
2. **v46 → v47** (se o R5c/R5d entrarem em rodadas separadas): `tfr_by_year`/`cdr_by_year`
   são **definições** (não estado) e viajam em `definitions`, como `crop_plans` (D-098);
   `edu_years` por célula entra como campo aditivo com default `null` = perfil paramétrico.
3. `stratum_debt` **não é lido nem gravado** a partir do v46; o load de v45 descarta.
4. **Round-trip bit-exato obrigatório** (`economy_save_load_roundtrip_test`) e o
   `test_save_v45.cpp` mantido (o v45 continua carregando).

### 3.3 Status (chaves novas × preservadas)

| Chave | Estado | Nota |
| --- | --- | --- |
| `age_bands[5]`, `income_strata[5×14+7]`, `stratum_population[3]`, `income_level_share[4]` | **preservadas** (derivadas, P4) | projeções das coortes |
| `needs_level`, `needs_satisfaction` | **preservadas** | `population_screen.gd:508` lê |
| `unemployment_rate` (city/region/nation) | **nova** | normativo item 4 |
| `unemployment_history`, `seasonal_layoffs` | **nova** | memória e sazonalidade |
| `maslow_level[5]`, `maslow_spend[5]` | **nova** | P3 — array próprio, sem mexer no `needs_level` |
| `cohorts` (por faixa × estrato: pessoas, emprego, renda, anos de estudo) | **nova**, sob demanda | payload grande; só por `get_city_status` detalhado |
| `life_expectancy` (city/region/nation) | **nova** | métrica derivada (§2.3) |
| `migration_anchor` (`"wup"` / `"none"`) | **nova** | honestidade da cobertura (10/179) |
| `stratum_debt` | mantida com `0,0` | campo morto, remoção junto da tela |

Custo de status: `status` já é 16,4 ms/dia em A0 (`baseline_A0.json`), com
`status_cities` 11,7 ms. As chaves novas por cidade **não** entram no caminho quente: o
bloco `cohorts` só sai sob demanda (`get_city_status` detalhado), e `unemployment_rate` é
um escalar por cidade (custo desprezível).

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
  "maslow_income_exponent": null,
  "maslow_elasticity": null,
  "match_rate_month": null,
  "separation_rate_month": null,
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

### 4.2 Baselines e pins

**Pins de `main` medidos (R3, `931bccb2`, default do jogo = R3 ON):**
`de5fd18e…` (10 d) / `81c3a4f6…` (90 d) / `2bb83ef5…` (365 d) —
`docs/economy/rework/R4_plano.md:812-816`; falências 0/0/3; comida **113/104/112 de 179**;
drift −0,004742/0,005172/0,006706; 0 violações.

**Pins esperados do R4 pós-merge** (declarados pelo dono como o baseline do R5,
`R4.md:1282-1288` e `GAME_STATE.md:1537`): `36ff6ce2…` (10 d) / `fa85296a…` (90 d) /
`b154f7a3…` (365 d) com `floor_cost = true`; R4c2 (`arbitrage = true`, base deste
worktree) **não tem pin publicado**.

> **Regra de medição do R5 (obrigatória):** *os gates do R5 são medidos contra os **pins
> vigentes de `main` no momento da medição**.* Se o R4 já estiver em `main`, são os pins
> do R4 (e o R4c2, se promovido, re-pina antes). Se **não** estiver, o R5.0 roda com a
> `rework.json` da base herdada e **publica o pin da própria base** como baseline —
> nunca se compara com um pin que não existe. O relatório de cada sub-fase declara
> literalmente a frase "pins vigentes na medição: `<sha10>` (10 d), `<sha10>` (90 d),
> `<sha10>` (365 d), origem `<main|branch>/<commit>`".

**Base herdada deste worktree:** `5de25c15` traz `prices.arbitrage = true` e
`prices.arb_sell = false` (`data/definitions/economy/rework.json`) — um mundo **sem pin
publicado**. Consequência prática: **R5.0 tem de rodar e publicar o pin da base antes de
qualquer flag**, senão não existe referência bit a bit.

| Combo | 10 d | 90 d | 365 d |
| --- | --- | --- | --- |
| `main` (R3) | `de5fd18e…` | `81c3a4f6…` | `2bb83ef5…` |
| R4c1 (pós-merge esperado) | `36ff6ce2…` | `fa85296a…` | `b154f7a3…` |
| base do R5 (`5de25c15`, R4c2 WIP) | **a medir no R5.0** | **a medir** | **a medir** |
| legado tudo-false (`rework.*` false) | `362e6135…` | `3d0d148d…` | `711c1ff8…` |

### 4.3 Sub-fases e gates

Encadeamento igual ao R2/R3/R4: **o OFF de cada sub-fase é o ON da anterior, bit a bit**,
nos três horizontes. Nenhuma sub-fase promove para o default sem **QA independente**
(`verificador-flash`/`qa-docs`) lendo o diff contra o critério de aceite; o parecer e o
`trajectory_sha256` de cada rodada entram no `R5.md`, não neste plano.

| Sub-fase | O que muda | Referência bit a bit | Gates |
| --- | --- | --- | --- |
| **R5.0 — instrumentação** | sem flag: status (`unemployment_rate`, `maslow_*` vazios, `life_expectancy`, `cohorts` sob demanda) + export diário (coortes por pool, contratações/demissões, fluxo migratório por origem/destino, `premium` por nação) + **pin da base publicado** | **= default da base herdada** (bit a bit, nos 3 horizontes) | pins publicados; `-Tier pr` verde; nenhuma trajetória alterada |
| **R5a — coortes 8×5×2** | §2.1, `cohorts = true` | = ON do R5.0 | **A** + **C** (§4.3) |
| **R5b — Maslow + colchão 6 m + dívida morta** | §2.2, `maslow = true` | = ON do R5a | A + **B** + `service_revenue` não cai > 10% |
| **R5c — TFR + modificadores + e0 derivada** | §2.3, `tfr = true` | = ON do R5b | A + **D** |
| **R5d — emprego persistente + hibernação/safra** | §2.4, `employment = true` | = ON do R5c | A + **E** |
| **R5e — escolaridade Barro-Lee + prêmio corrigido** | §2.5, `education = true`, `education_seed = "barro_lee"` | = ON do R5d | A + **F** (bloqueado se o dado não existir — §6-D1) |
| **R5f — migração por urbanização** | §2.6, `migration = true` | = ON do R5e | A + **G** |
| **R5g — flip do default** | `rework.json`: `cohorts/maslow/tfr/employment/education/migration = true`; re-pina **10/90/365**; `GAME_STATE.md` | = ON do R5f | pins novos = R5f-ON; **combo tudo-false** de novo = `362e6135…`/`3d0d148d…`/`711c1ff8…`; `-Tier pr` verde; **revisão do `qa-docs`/verificador independente** (contrato de save/status e dados) **antes do merge**; `-Tier nightly` pós-merge |
| **R5x (opcional, §2.7)** | subemprego endógeno | = ON do R5g | A + taxa de subemprego publicada; **decisão do dono** |

**A. Estabilidade (toda sub-fase, 10/90/365 d):** dias = horizonte (sem travados);
**0 violações** de invariante; **falências ≤ 3** (limite do R4, `R4_plano.md:844`);
**comida ≤ 113/104/112** de 179 **ou baseline novo declarado** no mesmo horizonte;
`drift < 0,03`; save round-trip bit-exato; determinismo (2 execuções, mesmo sha);
`price ≤ 0` = 0.

**B. Comida e serviços (R5b):** satisfação alimentar por nação **não pior** que o pin do
horizonte (é o risco do colchão de 6 meses, §5-R6); `service_revenue` agregada **não cai
mais de 10%** vs o pin; `Σ maslow_spend == Σ consumo` (conservação do orçamento);
nenhuma célula com gasto negativo.

**C. Coortes (R5a):** `Σ células == população do pool` (erro ≤ 1e-6 relativo);
`Σ células.savings == pool.savings`; projeções P4 idênticas às chaves antigas de status no
dia 0; nenhuma célula negativa em 365 d; memória `mem_static_mb ≤ 400` (A0 = 314,5).

**D. Demografia (R5c):** no dia 0, nascimentos do motor TFR **reproduzem o CBR** do
arquivo dentro de **1%** por nação (mediana; p95 ≤ 5%); dispersão de `kBirthsPerWomanYear`
publicada; `e0_modelo` publicado por nação com a **diferença** para `LEx` do WPP (não
gateada — métrica); população do mundo em 365 d dentro da banda declarada do cenário
neutro; nenhuma coorte negativa.

**E. Trabalho (R5d):** `unemployment_rate` por nação dentro da **faixa observada do grupo
de renda** (banda declarada a partir do ILOSTAT, §6-D3); **planta hibernada com folha = 0**
(asserção direta: nenhuma `mothballed` com `paid_wages > 0`); **fazenda fora de safra com
emprego = 0** (asserção: `Σ employed` da fazenda fora da janela = 0); `premium` do nível
superior **> 1,15** em país pobre (BDI/NGA/ETH), provando o fim do achatamento; falências
não piores que o pin.

**F. Escolaridade (R5e):** `edu_years` semeado **igual** ao arquivo por nação (tolerância
1e-9); em 30 anos o `edu_years` médio **sobe** (não cai) em todos os grupos de renda;
nenhum país com `premium ≤ 1,15` em todos os níveis; `education_seed = "none"` devolve
exatamente o perfil paramétrico de hoje (bit a bit).

**G. Migração (R5f):** urbanização resultante das 10 nações-âncora **se aproxima** da
projeção sem ultrapassar +0,5 p.p.; `Σ pessoas` conservada entre pools (erro ≤ 1e-6);
nenhum pool com população < 0; nenhuma cidade "esvaziada" (perda > 50% em 365 d) sem
`migration_anchor` explícito; `migration_month_rate` publicado.

### 4.4 Custo das rodadas (declarado)

- 10 d ≈ 58–65 s; 90 d ≈ 213–230 s; 365 d ≈ 765–830 s no build debug com IA
  (`R4.md:1290-1291`; `R0.md:79-80` com 683,9 s). Cada sub-fase pede **2 execuções** por
  horizonte (determinismo) → **~30 min por horizonte de 365 d, por sub-fase**.
- O R5 tem 7 sub-fases + R5x: **~8 rodadas de 365 d** ≈ **10–12 h de máquina**. É o maior
  custo do R5 depois do save.

## 5. Riscos e mitigações

| # | Risco | Medida | Mitigação |
| --- | --- | --- | --- |
| **R1** | **Perf das coortes** | `income` 0,767 ms + `labor` 0,103 ms/dia em A0 (`baseline_A0.json`); 40–80 células por pool × 1.678 pools = 67 mil–134 mil atualizações/dia | P2 (consumo em 8×5, gênero só na demografia); demografia **mensal** (amortiza 1/30); laço com skip de célula vazia; gate `wall_s ≤ 1,10 × baseline` e `tick_wall p95 ≤ 50 ms` |
| **R2** | **Save/hash maiores** | +10–15 MB no snapshot de 81,4 MB | bloco em `PackedFloat64Array` (base64) se passar de +15%; quantização declarada; gate de round-trip e tamanho |
| **R3** | **Maslow muda a demanda** → preço e comida | a demanda de serviços sai do 45% fixo para demanda elástica; interação direta com o **piso de custo do R4** | gate B; baseline **novo declarado** no R5b; medir `service_revenue` e comida por nação |
| **R4** | **Colchão de 6 meses reabre o bug F3** (conforto drenando a poupança que importa comida; EGY/SAH) | `kFoodReserveDays = 3650` foi criado exatamente para isso (`sim_constants.h:485-491`) | o Maslow compra comida **antes** de conforto (ordem) + `kServiceFoodGuardDays` mantido; gate B reprova se a comida piorar; se reprovar, o dono decide entre 6/12/24 meses (**§8-Q7**) |
| **R5** | **Dupla contagem do colchão** | bancos já protegem `protected_food_months = 6.0` (`rework.json`, R2) | teste de conservação: a soma dos dois colchões não excede a poupança; documentar no R5b |
| **R6** | **TFR sem número novo** | `kBirthsPerWomanYear` calibrado pelo CBR do próprio arquivo | gate D (1% no dia 0); dispersão publicada |
| **R7** | **Escolaridade sem dado** | não há Barro-Lee/UNESCO no repo (§6-D1) | `education_seed = "none"` mantém o legado; R5e **bloqueado** até o pipeline — não se inventa anos de estudo |
| **R8** | **Âncora de migração circular** | `urban_share` já vem do dado no dia 0 | ancorar na **trajetória** (WUP), não no nível (P6); `horizonte_meses` declarado |
| **R9** | **Contrato de status** | arrays de tamanho fixo em `economy_sim.h:1690` (nomes) e flat `5×14+7` | P3/P4: nada existente muda de tamanho; chaves novas separadas |
| **R10** | **Base herdada sem pin** | R4c2 WIP (`5de25c15`) não tem medição publicada | R5.0 publica o pin da base antes de qualquer flag (§4.2) |
| **R11** | **Fixtures sem demografia** (AGRIA/PORTUS) | `scenario_fixture.cpp` não tem estrutura nacional | `cohorts_ready = false` → caminho paramétrico legado preservado e testado |

## 6. Dados (fontes citáveis, cobertura e lacunas)

**Já no repo e usados hoje:**

| Dado | Arquivo | Origem | Colunas/uso |
| --- | --- | --- | --- |
| Estrutura etária 2026, CBR, CDR, TFR, `frac_18_49` | `data/definitions/population/age_structure_2026.json` (102 KB, 179 nações) | **UN WPP 2024**, Medium, 2026 (`url`, `retrieved 2026-11-17`) | `bands.age_0_14…age_65_plus`, `cbr_per_1000`, `cdr_per_1000`, `tfr_2026`, `frac_18_49` |
| Grupos de 5 anos por sexo | `WPP2024_PopulationByAge5GroupSex_Medium.csv.gz` (29,9 MB, `sha256 a04d7d14…`) | idem | `ISO3_code, Time, AgeGrp, PopMale, PopFemale, PopTotal` |
| Idade simples por sexo | `WPP2024_PopulationBySingleAgeSex_Medium_2024-2100.csv.gz` (67 MB, `sha256 31804a29…`) | idem | usado hoje só para `frac_18_49`; **passa a alimentar `frac_fem_15_49`** |
| Indicadores demográficos 2026-2100 | `WPP2024_Demographic_Indicators_Medium.csv.gz` | idem | `TFR, CBR, CDR, LEx, PopTotal` — **hoje só 2026**; R5c extrai a série |
| Urbanização de referência | `data/definitions/population/urban_share_reference.json` | World Bank **SP.URB.TOTL.IN.ZS**, 2025 | **10 nações** (BGD BRA CHN ETH IDN IND NGA PAK RUS USA); `urban_share` 0..1 |
| Estados admin-1 (interior) | `data/definitions/population/state_regions.json` (4.226 estados) | geoBoundaries/equivalente do repo | `population_2026`, `city_id`, `provinces` |
| Desigualdade (quintis/Gini) | `data/definitions/economy/inequality.json` (154/179 observadas) | World Bank **SI.DST** / **SI.POV.GINI** | quintis por nação |
| Emprego por setor + informalidade | `data/definitions/economy/sector_employment.json` | **ILOSTAT 2023** (modeled) | `agriculture`, `industry`, `informal` por âncora |
| Cultura e religião | `data/definitions/culture/cultures.csv` (`id,name_*,family,language,religion,nation`), `city_cultures.csv` (`city_id,nation,city,cultures`) | censos/estimativas citadas no próprio CSV (`source` por linha) | distribuição por cidade (`neerlandes:88;outras:12`) |
| Escolaridade (perfil atual) | `sim_labor.h:20-23` (`kLaborBasicEduLow/High`, `kLaborHigherEduLow/High`) | **parâmetro declarado** (ordem de grandeza Barro-Lee/UNDP, `GAME_STATE.md:406`) | **não é dado** |

**Lacunas que o R5 precisa fechar (tarefa de dados, com dono):**

| ID | Dado | Fonte proposta | Colunas exatas | Sem ela |
| --- | --- | --- | --- | --- |
| **D1** | Escolaridade real por faixa etária | **Barro-Lee 2013 v2.2** (`BL2013_MF1599_v2.2`, csv/dta) + **UNESCO UIS** (attainment por idade) | Barro-Lee: `WBcode, year, agegrp, yr_sch, yr_sch_pri, yr_sch_sec, yr_sch_ter, lu, lp, ls`; UIS: `GEOUNIT, YEAR, AGE_GROUP, LEVEL, OBS_VALUE` | **R5e fica bloqueado**; `education_seed = "none"` |
| **D2** | Urbanização projetada (trajetória) | **UN World Urbanization Prospects 2024** (ou World Bank SP.URB com série) para as **179** nações | `ISO3, year (2026..2050), urban_share` | R5f só nas 10 nações-âncora; o resto fica no gap de utilidade |
| **D3** | Desemprego observado por país (calibração da faixa) | **ILOSTAT** `SDG_0852_SEX_AGE_RT_A` / `UNE_DEAP_SEX_AGE_RT_A` | `ref_area, time, classif1 (sex/age), obs_value` | a faixa do gate E vira banda declarada de grupo de renda, sem âncora por país |
| **D4** | Distribuição política | **não há fonte no repo** | — | **ausência declarada** (distribuição vazia), nunca inventada |
| **D5** | Expectativa de vida (validação) | WPP 2024 `LEx` (já no arquivo de indicadores) | `ISO3_code, Time, LEx` | `e0` sai só do modelo, sem comparação |

## 7. Esforço (engenheiro-dia, sem QA)

| Sub-fase | Esforço | Observação |
| --- | --- | --- |
| R5.0 instrumentação + pin da base | 2 | status + export + 3 medições |
| R5a coortes | 4 | estrutura, invariantes, migração v45→v46 |
| R5b Maslow + colchão + dívida | 3 | 2 níveis novos no `needs.json` + orçamento elástico |
| R5c TFR + modificadores + e0 | 3 | + 1 dia de builder (série WPP) |
| R5d emprego persistente | 3 | pêndulo + hibernação/safra + fix do prêmio + `unemployment_rate` |
| R5e escolaridade | 3 + **2 de dados** | bloqueado por D1 |
| R5f migração | 3 + **1 de dados** | D2 amplia a cobertura |
| R5g flip + GAME_STATE | 1 | re-pin |
| **Total** | **~22 + 3 de dados** | sem contar as ~10–12 h de máquina (§4.4) |

## 8. Perguntas abertas ao dono

| ID | Pergunta | Por que é decisão dele |
| --- | --- | --- |
| **Q1** | **"Escala 16,7%"** — a que exatamente ela se prende: à razão `simulation_population ÷ population` do cenário (**1,33 bi ÷ 8,20 bi = 16,2%** no dia 0, `GAME_STATE.md:27`), à escala econômica da cesta, ou a outra coisa? | O plano não move nenhum número de escala (P: mantém), mas precisa **nomear** o que fica mantido para o teste travar. Se for outra coisa, o R5 pode estar violando sem saber. |
| **Q2** | **Consumo por coorte (8×5) ou agregado no estrato (5)?** A proposta é 8×5 para trabalho e **5 para consumo** (perf, §5-R1). | É o trade-off fidelidade × custo do R5 inteiro. |
| **Q3** | **Gênero como dimensão plena** do estado (2× memória/save) ou só split demográfico (`people`/`female`)? | Muda memória (4,1 → 8,1 MB) e save (+11% → +19%). Sem mecanismo de gênero em salário/cesta, a dimensão plena só serve à demografia. |
| **Q4** | **Subemprego (spec §4, aprovado 26/11)**: sai como **R5x** (sub-fase opcional do R5) ou **fase própria**? | Está fora da lista do §12-R5; não foi decidido. |
| **Q5** | **Escolaridade**: autoriza o pipeline **Barro-Lee/UNESCO** (D1) agora, ou o R5e fica para depois com `education_seed = "none"`? | Sem o dado, "escolaridade real" não existe; o resto do R5 anda sem ele. |
| **Q6** | **Moradia como degrau de Maslow**: o aluguel continua **obrigação reservada** (como hoje, `consumption.cpp:634-647`) ou vira degrau **elástico** (quem não paga é despejado)? | Muda o mercado de moradia (R4/city_gov) e o significado de "não pagar aluguel". |
| **Q7** | **Colchão de 6 meses** = 6 meses de **cesta alimentar** ou de **cesta completa** (comida + moradia + básicos)? | Se for completa, o colchão efetivo fica **maior** que 6 meses de comida e o risco do bug F3 diminui; se for só comida, o gate B é mais apertado. |
| **Q8** | **Migração**: a âncora é a **trajetória WUP** (recomendado, P6) e vale investir na série para as **179** nações (D2), ou o R5f fica nas 10 nações com dado e o resto mantém o gap de utilidade? | Muda o alcance do item "migração recalibrada" e o custo de dados. |

## 9. Referências

- Normativo: `REWORK_spec_mestre.md` §12 (R5), §1.1, §4, §7 (não anexado ao repo — transcrito no §0).
- Código medido: `gdextension/src/sim/strata.cpp`, `consumption.cpp`, `demography.cpp`,
  `labor.cpp`, `migration.cpp`, `informality.cpp`, `region.cpp`, `sim_types.h`,
  `sim_constants.h`, `sim_labor.h`, `save/pop.cpp`, `save/region.cpp`, `save/city.cpp`,
  `edge/status_city.cpp`, `edge/status_cache.cpp`, `economy_sim.cpp`.
- Docs de fase anteriores: `docs/economy/B1_demography.md`, `B2_strata.md`, `B3_region.md`,
  `B4_migration.md`, `M2_marco.md:320` (migração 0,0003%), `GAME_STATE.md:27` (escala),
  `:146` (849 cidades), `:406` (F7), `:407` (F8), `:411` (F9).
- Rework: `docs/economy/rework/R0.md` (formato do portão e dos pins),
  `R4_plano.md:812-848` (pins, gates A e limites), `R4.md:1282-1291` (pins do R4c e wall_s).
- Perf: `docs/economy/perf/baseline_A0.json` (`tick_wall` p50 34,864 ms, p95 41,751 ms;
  `income` 0,767 ms; `labor` 0,103 ms; `status` 16,381 ms; `mem_static_mb` 314,49),
  `docs/economy/perf/turbo.md:95-106` (~227–240 ms/dia no debug com IA).
- Dados: `data/definitions/population/{age_structure_2026,urban_share_reference,state_regions}.json`,
  `data/definitions/economy/{inequality,sector_employment,rework}.json`,
  `data/definitions/culture/{cultures,city_cultures}.csv`, `tools/build_age_structure.py`.
- Testes que o R5 vai tocar/rodar: `tools/strata_test.gd`, `population_age_test.gd`,
  `population_demo_test.gd`, `labor_market_test.gd`, `b4_migration_test.gd`,
  `b3_region_test.gd`, `economy_save_load_roundtrip_test.gd`,
  `economy_save_load_v11_compat_test.gd`, `economy_integration_test.gd`,
  `economy_ai_test.gd`, `economy_world_test.gd`, `sim_unit_tests` (C++).
