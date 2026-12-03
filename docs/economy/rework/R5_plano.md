# R5 — Pessoas: plano de implementação (rev4, final)

> Branch `rework/r5-pessoas`, worktree `G:/projetos/opengs-wt-r5`, base **`5de25c15b2a7e242e9a528cc47b4576467c8a744`**
> (`rework/r4-precos`, R4c2). `main` na abertura = **`931bccb26a203ff57a80a8650ee2a0857052279a`** (R3, sem R4).
> `rev1` = `68f8f69a`; `rev2` = `b68c74ba` (fechou o CRÍTICO e 8 ALTO do 1º QA); `rev3` = `48ff9da4`
> (fechou os **ALTO parciais do re-QA da rev2** — A5, A6, A7, A8 —, o **A4**, o **contrato do save
> v46** e as regressões **N1-N16** do ADENDO). **`rev4` registra as 15 decisões do dono de 01/12 em
> §0.1, zera o §8, corrige os 3 nits do re-QA da rev3 e ajusta o §4** (R5x fora do escopo;
> D1/D2/D3/D6 autorizados como pré-requisitos de dados). Mapa achado→correção em §0.4.
> **Estado:** as sub-fases **não começaram**; nenhuma linha de código de sim foi escrita.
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

### 0.1 Decisões do dono (01/12/2026) — R5-D1 a R5-D15

Registro das respostas do dono às 15 perguntas da rev3. **Cada decisão fecha a pergunta
indicada e vale sobre o texto anterior**: onde o corpo do plano dizia "proposta", "opcional" ou
"confirmar em §8-Qn", a regra é esta tabela. §8 não tem mais pergunta em aberto.

| ID | Decisão do dono (01/12/2026) | Fecha | Onde entra no plano |
| --- | --- | --- | --- |
| **R5-D1** | **Escala oficial = `sim_population ÷ population` = 16,68%** (1.368.443.017 ÷ 8.203.501.062, soma do `cities.json`). As outras medidas — `urban_population ÷ population` = 26,57% e o bloco `simulation_population` = 2.105.914.306 (D-085, 25,67%) — passam a ser **métricas rotuladas**, nunca a escala do jogo. | Q1 | §1, §2.6 (`U_n`, `P_n`), §3.3 (`nation_urban_share`), anexo A5 |
| **R5-D2** | **Consumo e trabalho por coorte CHEIA**: 8 faixas × 5 estratos = **40 células**, layout **P2 (64 B)** com gênero como split. Nada de agregar no estrato. | Q2 | §2.1, §3.1, §4.3-C |
| **R5-D3** | **Gênero = SÓ o split demográfico** (`people`, `female`): a contagem feminina serve ao TFR agora e ao recorte militar quando ele existir. **Dimensão plena descartada**, com justificativa registrada: não há mecânica de gênero em salário/cesta (é o padrão da indústria); se a mecânica surgir, a promoção é por **migração de save**, não por dimensão preventiva. | Q3 | §2.1, §3.1 (variante B descartada), §3.2 |
| **R5-D4** | **Subemprego = FASE PRÓPRIA pós-R5**, fora do R5 — a **sub-fase R5x sai do escopo** (sem rodada, flag ou gate). **D3 (ILOSTAT + classificação de renda) AUTORIZADO já**: o R5d calibra a taxa de desemprego contra a faixa observada **sem circularidade**. | Q4 | §0.2, §2.7, §2.4, §4.3-E, §6-D3, §7 |
| **R5-D5** | **Pipeline D1 (Barro-Lee/UNESCO) AUTORIZADO**: semente **2010** (último observado da v2.2) e `education[3]` redefinido como **<8 / 8-12 / >12** anos derivados de `edu_years`. | Q5 | §2.5, §4.3-F, §6-D1, §7 |
| **R5-D6** | **Moradia = obrigação reservada como hoje** (`stratum_rent_bill`, `consumption.cpp:634-647`). Degrau **elástico / despejo fica para o R7** — o R5 não mexe no significado de "não pagar aluguel". | Q6 | §2.2 (degrau 1), §4.3-B |
| **R5-D7** | **Colchão = 6 meses de cesta COMPLETA** (não só alimentar), com **queda conjunta** da constante de abertura de negócio (`city_food_reserve`): os dois usos caem juntos e o **gate B mede ambos** (comida e negócios abertos). | Q7 | §2.2, §4.1 (`cushion_months`), §4.3-B |
| **R5-D8** | **Migração = âncora pela VARIAÇÃO** da trajetória WUP sobre `U_n(0)` (o nível do WUP nunca é perseguido), **numerador `sim_population`**, **D2 AUTORIZADO para as 179 nações** com **2026 como base** e **rateio pro rata do estoque rural aceito**. | Q8 | §2.6, §4.3-G, §6-D2 |
| **R5-D9** | **`k` do TFR POR NAÇÃO confirmado** (dado derivado do próprio arquivo; constante mundial descartada com o erro medido). | Q9 | §2.3, §4.3-D, anexo A1 |
| **R5-D10** | **D6 (WPP mortes por idade) AUTORIZADO**: os pesos de morte ganham o gradiente real **65-74 / 75+** e o `e0` sai da **tábua** por nação. | Q10 | §2.3, §4.3-C2/D, §6-D6 |
| **R5-D11** | **Prêmio salarial = POLÍTICA DECLARADA** com **piso por nível** — provisório, e **vira alavanca na fase política** (não tenta emergir do mercado). | Q11 | §2.4, §4.3-E, §5 |
| **R5-D12** | **Cultura / religião / política = VAZIO DECLARADO** nesta fase; **Pew entra na fase política**, com o recorte e o dono do pipeline definidos lá. Aceite explícito da ausência — não é lacuna técnica escondida. | Q12 | §2.1, §3.3, §6-D4 |
| **R5-D13** | **Modificadores de fecundidade DEFAULT OFF** no fechamento: o **R5g entrega TFR = WPP declarado**; o **ON calibrado fica para laboratório posterior** (com o custo de dupla contagem medido lá, não no fechamento). | Q13 | §0.3-P9, §2.3, §4.1, §4.3-D |
| **R5-D14** | **Limiar do prêmio = `1,10`**, comparação **ESTRITA** (`premium > 1,10`). A igualdade exata (`1,15`) não abre escola e não é aceita por tolerância. | Q14 | §0.3-P10, §2.4, §4.1 (`study_premium_threshold`), §4.3-E |
| **R5-D15** | **Envelhecimento = regra `1/largura`**, com o **gate C2 (±1,0% por faixa antiga)** decidindo: se o legado desviar, **o refinamento é adotado** e o desvio é publicado — não se volta ao `1/20` para "bater o número". | Q15 | §2.1 (H1), §4.3-C2 |

> **Pré-requisitos de dados** (D1, D2, D3, D6) passam a estar **autorizados**, com dono =
> **pipeline de dados** (§6/§7). Autorização de fonte **não** é autorização de número: sem o
> arquivo, o caminho continua o legado declarado (`education_seed = "none"`, `cohorts_ready =
> false`, `migration_anchor = "none"`).

### 0.2 Fora do R5 (anotado, não perdido)

| Item | Situação | Encaminhamento |
| --- | --- | --- |
| **Fuga para o subemprego endógeno** | Aprovado 26/11 no spec §4, **não listado** no §12-R5 | **Decidido (01/12): fase própria pós-R5**; a sub-fase opcional **R5x sai do escopo** (`R5-D4`). Desenho mínimo preservado em §2.7. |
| **Fusão `firm_cash` + `service_cash`** e **Empresas nomeadas** | Outro item do spec, não é R5 | Fica para a fase do item de empresas. R1a já criou o `private_cash` com sub-saldos; a fusão é decisão separada. |
| **Pensão / seguro-desemprego / ações** | Política | Não entra: R5 só cria o **estado** de desemprego com história (que a política vai ler). |
| **Migração internacional** | Política | `phase_migration` continua só interna (região↔polo, cidade↔cidade). |
| **Degrau elástico de moradia / despejo** | Fora do R5 | **R7**, pela decisão `R5-D6` (hoje a moradia continua reservada). |
| **Pew (religião × política)** | Fase política | Vazio declarado nesta fase (`R5-D12`); o pipeline e o recorte são da fase política. |

### 0.3 Decisões de desenho deste plano (ratificadas em 01/12)

São as escolhas que **não** estão fechadas pelo normativo. O dono ratificou o bloco em 01/12:
**P2 → R5-D2, P6/P8 → R5-D8, P7 → R5-D9, P9 → R5-D13, P10 → R5-D14**; P1, P3, P4, P5 e P11
seguem como desenho desta proposta (não eram pergunta ao dono).

| ID | Decisão | Por quê |
| --- | --- | --- |
| **P1** | As 8 faixas são **0-14, 15-24, 25-34, 35-44, 45-54, 55-64, 65-74, 75+**, derivadas do WPP (`WPP2024_PopulationByAge5GroupSex_Medium.csv.gz`, pinado por SHA-256 no `age_structure_2026.json.files`). | Mapeamento **exato** dos grupos de 5 anos. O CSV cru é **gitignored** (`tools/build_age_structure.py:11`); o que está versionado é o JSON de 5 faixas. O R5a precisa **estender o builder** e versionar `age_structure_8bands_2026.json` (mesma fonte, mesmo SHA). Sem esse arquivo, `cohorts_ready = false` em todo mundo (caminho legado). |
| **P2** | O estado é **40 células** por pool = 8 faixas × 5 estratos; o gênero é **split dentro da célula** (`people`, `female`), não uma terceira dimensão do array. | Consumo é a fase cara (`income` 0,767 ms/dia contra `labor` 0,103 ms/dia em A0) e **não há mecanismo de gênero** em cesta/salário. 40 células × 64 B = **2.560 B/pool** (§3.1). **Ratificada: `R5-D2`.** |
| **P3** | `kMaxNeedsLevels` **não** cresce de 3 para 5 na primeira rodada: os 5 degraus de Maslow são um **eixo novo** (`maslow_spend[5]`, `maslow_level[5]`) e os 3 níveis antigos (`level_spend/level_cap/needs_level`) continuam com o sentido atual. O mapeamento degrau→máquina existente está na tabela do §2.2. | A UI lê `needs_level` (`core/ui/screens/population_screen.gd:508`) e o status publica `income_level_share[4]`. Crescer o array muda contrato de tela fora do escopo do R5. |
| **P4** | As chaves de status existentes (`income_strata`, `stratum_population`, `income_level_share`, `age_bands`, `labor.*`) passam a ser **projeções derivadas** das coortes, com o **mesmo tipo e tamanho**. | Testes e telas leem essas chaves; o R5 não pode quebrá-las (`strata_test`, `labor_market_test`, `economy_world_test`, `population_age_test`, `services_test`). |
| **P5** | O flag de cada sub-fase é **independente** e o compilado é **OFF** (`PeopleRework{}`), como `ExternalRework`/`PricesRework`. | Um mundo sem `definitions` mantém a regra de hoje, bit a bit. |
| **P6** | A **âncora de migração** é a **variação** da trajetória de urbanização aplicada ao **nível do próprio mundo**: `alvo_n(t) = U_n(0) + (WUP_n(t) − WUP_n(2026))`. O **nível** do WUP **não** é alvo (o mundo mede outra definição de "urbano"; medido: gap de 19-66 p.p. nas 10 âncoras). | Ancorar no nível **daria teleporte**: o fluxo do primeiro mês seria `gap × P / horizonte` = centenas de milhares a milhões de pessoas/mês (§2.6). Ancorar na variação faz `F_n` ser `≈ ΔU do ano / 12`, e o fluxo do mês 1 é o passo da série. **Ratificada: `R5-D8`.** |
| **P7** | O **TFR usa `k` por nação** (dado derivado do próprio arquivo), não uma constante mundial. | Medido: com a mediana mundial, o CBR do dia 0 erra **p50 6,49% / p95 17,54% / máx 44,32%** (QAT). Com `k` por nação a igualdade é **identidade por construção**. `k_tfr` tem dimensão **[1/ano]** (não é adimensional — correção de N13). Ver §2.3 e o anexo aritmético. **Ratificada: `R5-D9`.** |
| **P8** | A migração é **duas camadas**: alvo **nacional** (variação da trajetória, dado) e fluxo **regional** (mecanismo, rateio declarado), com **teto de fluxo** e sem acelerar além da série. | `urban_share` é nacional e o fluxo é entre pools regionais; misturar os dois níveis (como a rev1 fazia) não tem coordenador nacional. Ver §2.6. **Ratificada: `R5-D8`** (rateio pro rata aceito). |
| **P9** | Os **modificadores** de fecundidade são desvios em torno do **próprio dia 0** do modelo, não em torno da trajetória WPP (que não traz renda/educação). Default **desligado** (`expoentes = null` ⇒ TFR = WPP puro). | O WPP Medium **já embute** tendências de renda/educação/urbanização; aplicar modificadores "por cima" conta a transição duas vezes. Ligados, os expoentes são ajustados no laboratório para fechar o alvo de 2100, e o gate roda **OFF** (réplica pura do WPP) e **ON** (banda declarada). **Decidido (`R5-D13`):** default **OFF** no fechamento — o normativo item 3 pede "modificadores vivos", e a resposta do dono é entregá-los **desligados e declarados** no R5g, com o ON calibrado em laboratório posterior. |
| **P10** | O prêmio de matrícula usa o **prêmio consecutivo** `wage[dst]/wage[src]` que o código já lê (`labor.cpp:365-367`) contra um **limiar declarado `T = 1,10`**, comparação **estrita `>`**, e o limiar fica no `rework.json` para auditoria. | Com `T = 1,15` (= `kLaborWageRatio[1]`) o caso de **piso dominante** produz `premium(0→1) = 1,15` **exato** (não `>` 1,15) e `premium(1→2) = 1,30/1,15 = 1,1304 < 1,15`: a escola não abre justamente no caso que o fix deve resolver. `T = 1,10 < 1,1304` (o menor passo) abre os dois degraus por margem. §2.4/§4.3-E; **decidido: `R5-D14`** (1,10 estrito). |
| **P11** | O **R5d não depende de D1**: o nível/escolaridade da célula vem de `pop.stratum_education_mix[5][3]`, que **já existe no estado** (`strata.cpp:198-207`), não de `edu_years` (R5e). | `edu_years` por célula só nasce com o Barro-Lee (D1). Amarrar o emprego a ele bloquearia o R5d "sem D1" — e o fix do prêmio, que é do R5d, ficaria preso. O R5e **troca a fonte** da mesma matriz quando entrar (gate F). §2.4/§2.5. |

### 0.4 Correções — achado do QA → resolução

#### rev4 (esta) — os 3 nits do re-QA da rev3

| ID | Nit (por que a rev3 não bastou) | Resolução na rev4 |
| --- | --- | --- |
| **n1** | A **sentinela `-1,0`** de `edu_years` (N12) não estava na **tabela de guardas do §2.3**: `max(-1,0, ε)` devolveria `ε` e o fator sairia diferente de 1,0 — `no_data` viraria "escolaridade quase zero". | Linha própria na tabela de guardas: `edu_years = -1,0` ⇒ **fator 1,0** + `tfr_modifier.education = "no_data"`; `max(·, ε)` vale só para `edu_years ≥ 0`. O caso entra no teste de borda (**5 casos**). §2.3, §4.3-D. |
| **n2** | A linha **M9** (bloco rev2) ainda descrevia o gate G **antigo** ("≥ 4% do gap inicial / +0,5 p.p."), que a âncora na variação (N1) tornou inaplicável — parecia gate vigente. | M9 passa a declarar que **foi substituída na rev3**: mês 1 ≤ 1,05× o passo e 365 d ∈ [0,5×; 1,25×] o passo anual. §2.6, §4.3-G. |
| **n3** | A tabela do save (§3.2) rotulava como "**chave nova**" uma classe de números que **não é chave do save** (só status/payload, nunca gravada). | Rótulo corrigido para "não é chave do save". §3.2. |

#### rev3 (re-QA da rev2, ADENDO de 01/12/2026) — os ALTO parciais e as regressões N1-N16

| ID | Achado no re-QA (por que a rev2 não bastou) | Resolução na rev3 |
| --- | --- | --- |
| **A5 / N1** | A `U_n` do mundo (`Σ sim_population / Σ population`) não é o nível do WUP (gap de **19-66 p.p.** nas 10 âncoras). Com `alvo = WUP(t)`, o fluxo do dia 0 é `gap × P / horizonte` = **~143 mil/mês (ETH) a ~3,5 M/mês (CHN)** — teleporte. | O alvo passa a ser a **trajetória**: `alvo_n(t) = U_n(0) + ΔWUP_n(t)` com `ΔWUP_n(t) = WUP_n(t) − WUP_n(2026)`, `U_n(0)` medido no mundo e **congelado no 1º tick com a flag**; fluxo = passo mensal da série, **teto** `kMigrationMonthlyMax × rural_pop` e vaga de moradia; `migration_capped` publicado. O **gap de definição** vira diagnóstico (`nation_urban_gap_definition`), nunca gate. Gate G refeito (mês 1 ≤ passo, 365 d ≥ 0,5× e ≤ 1,25× o passo anual). §0.3-P6/P8, §2.6, §4.3-G, anexo. |
| **A5 (efeito)** | `migration_horizon_months = 180` era default não perguntado e o "≈ 6,5% do gap em 365 d" vinha dele. | O **horizonte sai do schema**: o passo é o da série (anual/12). A linha `1 − (1 − 1/180)^12 = 0,0646` sai do gate G e do anexo. |
| **A7 / N2** | Três definições incompatíveis de `maslow_spend` (tabela "= level_spend", identidade que inclui o 45%, fórmula elástica com resíduo em poupança) → o gate B `Σ maslow_spend == Σ consumo` é impossível. | **Uma** definição: `maslow_spend[k]` é **dinheiro efetivamente gasto** no degrau `k`, registrado **no mesmo ato de compra** que escreve `level_spend` (uma saída de caixa, duas visões). O orçamento discricionário é o `needs_budget[s]` que **já existe** (`consumption.cpp:643-657`), rateado às células. `level_spend`, `level_cap` e `needs_level` **mantêm o sentido** (P3). Gate B reescrito: igualdades que são identidade por construção (comida e aluguel = o mesmo número; `maslow_spend[k]` = `level_spend[j]` com a comida do nível 0 subtraída; orçamento e partida dobrada). §2.2, §4.3-B. |
| **A7 (schema)** | N9: `maslow_elasticity`/`maslow_income_exponent` escalares, mas a forma precisa de `e[k]`/`g[k]`. | Viram **arrays de 3** (degraus 2, 3, 4) no `rework.json`, com `g[4] > g[3] > g[2] ≥ 0` validado no load. §4.1. |
| **A8 / N3** | O prêmio consecutivo no caso "piso domina" dá `1,15` **exato** (o código compara `> 1,15`) e `1,1304 < 1,15`: a escola continua fechada. O `1,30 por construção` vale para `wage[2]/wage[0]`, não para o prêmio consecutivo. E o branch "sem VA" (`labor.cpp:785-788`) tem uma **terceira** ocorrência do piso escalar. | Limiar `T = 1,10` **declarado** (P10), comparação **estrita `>`** decidida explicitamente, `T < 1,1304` (menor passo) ⇒ os dois degraus passam por margem de **0,0304**. O fix toca **as três** ocorrências do piso (alvo, clamp e branch sem VA). O gate "a escola abre" provado no **dia 0** (aritmética) + comportamental em 30 anos, com A/B que muda **só** o piso. §2.4, §4.3-E, §8-Q14. |
| **A6 / N4** | Faltavam guardas de **base zero** com expoente negativo: `renda_pc = 0` ⇒ `0^a = +∞`; `edu_years = 0` (0-14) idem; `urban_share = 0` idem. | Clamps declarados: `ε = 1e-6` em **todas** as bases (`renda_pc`, `renda_pc_0`, `edu_years`, `edu_years_0`, `urban_share`, `ref_pool`) e regra **`no_data`** quando a *referência* é 0 (fator 1,0 + motivo), nunca `0^negativo`. Tabela de borda no teste unitário C++ e gate "0 NaN/0 inf" por caso. §2.3. |
| **A4 / N5** | O nível da célula vinha de `edu_years` (R5e, bloqueado por D1) — o "R5d sem D1" valia só para o fix. | **Desacoplado (P11):** o nível vem de `pop.stratum_education_mix[5][3]`, **estado existente** (`strata.cpp:198-207`); o emprego por célula é escalar e se reparte nos níveis por essa matriz (alocação declarada). O R5e **troca a fonte** da mesma matriz quando entrar. §2.4, §2.5. |
| **A4 / N15** | Captura de `workers` no dia do evento e no fechamento não declarada. | `workers_planta` é lido **no handler do evento** (`phase_crisis`, `sim_day.cpp:241`), que roda **depois** de `labor` (`:98`) — no dia do evento o prédio ainda está aberto e `workers` é o do dia; fechamento usa o mesmo valor antes da remoção. O teste assere `workers > 0` na captura (falha alto se a ordem mudar). §2.4. |
| **Contrato v46 / N6** | "Aditivo" com `age_band`/`stratum_people`/`stratum_savings` "derivados, não gravados" — chaves que o save **já grava**; derivar não garante round-trip bit a bit. | **Aditivo de verdade:** a única chave nova é `cohorts`; **tudo o que o v45 grava continua sendo gravado**. As projeções são escritas como **função determinística das células** (mesma ordem) e o load **verifica** a coerência (≥ 1e-9) e, com `cohorts_ready = true`, **restaura o valor gravado (não recomputa**; correção do R5a). Round-trip bit-exato vem da determinização da escrita, não da remoção de chaves. §3.2. |
| **N7** | `cohorts_ready` sem casa no save nem no status. | Vira **campo do bloco** (`"ready": bool`, gravado) **e** chave de status por cidade; semântica declarada (verdadeiro ⇔ `Σ people == population`). §3.2, §3.3. |
| **N12** | `edu_years = null` é impossível em `PackedFloat64Array`. | Sentinela **`-1,0` = no_data**, declarada, com regra de leitura (`< 0` ⇒ perfil paramétrico legado + `status.edu_years_source = "none"`). §3.2. |
| **N13** | `k_tfr` rotulado "adimensional"; `k_n` no anexo com outro nome. | `k_tfr` é **[1/ano]**, com a análise dimensional escrita; um só nome (`k_tfr`) no texto e no anexo. §2.3, anexo. |
| **N14** | Q1 com 1,33 bi / 16,2% contra a soma do JSON (1,368 bi / 16,68%). | Q1 passa a citar a **soma medida do `cities.json`** (1.368.443.017 = 16,68% e `urban_population` 2.179.717.167 = 26,57%), com o 2.105.914.306 do D-085 rotulado como **outra medida** (`simulation_population` no estado). §8-Q1. |
| **N10** | Só `maslow`/`tfr` exigiam `cohorts`; `employment` e `education` também dependem das células. | Lista de combinações inválidas ampliada: `maslow`, `tfr`, `employment` e `education` exigem `cohorts = true`. §4.1. |
| **N8** | Gate F comparava `education[3]` com um `share_level` não definido a 1e-9 (não é identidade). | `share_level` passa a ser **definido no builder pelas mesmas bandas** (<8/8-12/>12) ⇒ a reprodução é identidade; a comparação com o `lu/lp/ls` do Barro-Lee vira **diagnóstico** com banda declarada. §2.5, §4.3-F. |
| **N16** | "~8 rodadas ~ 10-12 h" não segue dos custos declarados. | Refeito: `8 × 2 × (765-830 s)` ≈ **3,4-3,7 h** para os 365 d + `8 × 2 × (271-295 s)` ≈ **1,2-1,3 h** dos 10/90 d ⇒ **~5 h** (não 10-12 h). §4.4. |

#### rev2 (histórico) — achado do 1º QA → resolução

> Esta tabela descreve o que a **rev2** fez. O que a rev3 mudou depois está no bloco acima;
> onde os dois divergem (M9/gate G, M11/"duplicação de taxa", A5/nível do WUP), **vale a rev3**.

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
| **M3** | WPP "já no repo" — os 3 CSV são gitignored. | Dito "baixado cru em `tools/data/` (gitignored) **+ SHA-256 pinado** em `age_structure_2026.json.files`"; os 3 SHA estão transcritos no §6. §0.3-P1, §6. |
| **M4** | `simulation_population` 1,33 bi × 2,105 bi; Q1 calcula 16,2% errado. | Três populações nomeadas (D-064): `sim_population` ~1,33 bi, `urban_population` 2.105.914.306, `population` 8.203.501.062; a razão urbana é **25,7%** (2.105.914.306 / 8.203.501.062). Q1 refeita. §1, §8-Q1. |
| **M5** | "R4c2 sem pin" — há `4735e47f` em 365 d. | Base declarada: **365 d = `4735e47f`** (`--prices-floor --prices-arbitrage --prices-arb-sell=0 --r4-diag`, mesmo mundo do controle `arb_sell=0` do R4b-2: 12 falências, 113/179); **10/90 d a medir no R5.0**, junto com a confirmação de que `--r4-diag` é sha-neutro nesse pin. §4.2. |
| **M6** | Gate de perf não mede o risco (`wall_s 1,10×` = +209 ms/dia) e não declara o modo. | Gate **primário por fase** (`income + labor` p50 ≤ 1,30 ms/dia e ≤ 1,10× do R5.0 no mesmo harness), `tick_wall p95 ≤ 50 ms` e `wall_s ≤ 1,10×` como **teto secundário**, com **modo e baseline nomeados** por gate. §4.3-P. |
| **M7** | Gate de tamanho de save sem limite. | Limite fixado: **Δ ≤ +12 MB** (JSON) / **≤ +7 MB** (base64), medido no R5a e no R5g. §4.3-C. |
| **M8** | R5.0 sem flag muda status/export; golden de status quebra; custo do export não declarado. | "Bit a bit" vale só para `trajectory_sha256`; o **golden de status é regenerado e revisado** no R5.0. Export: **agregado por nação todo dia** + **por pool só nos dias de gate** (0/10/90/365), com o custo declarado. §4.3-R5.0, §4.4. |
| **M9** | Gate G sem piso ("se aproxima" passa com 0). | **Substituído na rev3** — o gate da rev2 media o fechamento do **gap de nível**, que deixou de ser alvo (A5/N1). Vigente: **mês 1 ≤ 1,05× o passo da série** e **365 d ∈ [0,5×; 1,25×] o passo anual**, com `migration_capped` observável; o "≥ 4% do gap / +0,5 p.p." **sai**. §2.6, §4.3-G. |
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
| `sim_population` (cidade própria) | **1.368.443.017** (soma do `cities.json`, medido na rev3) | unidade do núcleo urbano |
| `urban_population` (aglomeração capada) | **2.179.717.167** (soma do `cities.json`, rev3); **2.105.914.306** é o bloco `simulation_population` do estado (D-085) — **outra medida** | camada urbana (moradia/área) |
| `population` (regional) | **8.203.501.062** | total; interior = 6.097.586.756 |

Cada cidade tem **dois pools** de população: o **urbano** (`Pop`, aglomeração) e o **interior**
(`Region`, estados admin-1 de `state_regions.json`, 4.226 estados → 849 cidades, D-085).
**20 cidades** têm `region_pop = 0`. Razões do dia 0, medidas na rev3: `Σ sim_population ÷
Σ population` = **16,68%**; `Σ urban_population ÷ Σ population` = **26,57%**; o bloco do
D-085 (2.105.914.306) dá **25,67%** e **não** se soma ao `cities.json` (medidas diferentes —
é o N14; a escala oficial é a **primeira** — decisão `R5-D1`, e as outras duas viram métricas
rotuladas).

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
mensal). Duas afirmações **diferentes**, que a rev2 juntava numa só:

1. **Pesos de morte/saúde/escolaridade/vulnerabilidade — duplicação, massa exata.** Cada
   peso antigo é repetido nas duas metades que ele cobria: `kAgeDeathWeight8 =
   {0,25; 0,10; 0,30; 0,30; 0,85; 0,85; 3,40; 3,40}`, e o mesmo para `kAgeHealthWeight8`,
   `kAgeEducationWeight8`, `kAgeMortalityVulnerability8`. A massa `Σ w·pop` de cada faixa
   antiga fica **idêntica** — e isso é **demonstrável**, não uma afirmação: a demonstração
   algébrica está no **anexo A2** (depende só de `p_{j,1}+p_{j,2} = p_j`, que é a projeção
   P4). A rev2 chamava isso de "fato"; passa a citar a demonstração.
2. **Envelhecimento — regra 1/largura, não duplicação (H1).** O array legado é
   `kAgeAgingAnnual[4] = {1/15, 1/10, 1/20, 1/20}` (`sim_constants.h:189`): a taxa é
   `1/largura` da faixa de origem. O array de 8 faixas segue **a mesma regra**:
   `kAgeAgingAnnual8 = {1/15, 1/10, 1/10, 1/10, 1/10, 1/10, 1/10}` (7 taxas; 75+ é aberta).
   **Não é "duplicação"**, e a rev2 errou ao dizer que era: o par 65-74→75+ **não tem
   contraparte** no legado (65+ era aberta) e as metades de 25-44/45-64 trocam taxa
   `1/20` por `1/10`, o que só dá o mesmo fluxo de grupo se as duas metades forem iguais —
   e o dado real não é uniforme dentro da faixa. Consequência: a projeção de 5 faixas deixa
   de ser bit-idêntica à do legado (o legado **superestima** a saída de 45-64 e de 25-44
   quando a densidade cai com a idade). Por isso isso vira **hipótese declarada H1**, com
   **gate próprio** no R5a:

   - **H1 (declarada):** a projeção `age_band[5]` do mundo com 8 faixas fica dentro de
     **±1,0% relativo por faixa antiga** da trajetória do mesmo mundo em 5 faixas, em
     10/90/365 d — e a **massa é conservada exatamente** (`Σ people` antes = depois,
     ≤ 1e-12, por construção do envelhecimento).
   - Se o desvio passar de 1,0%, o número medido é **publicado** e a decisão **já está tomada**
     (`R5-D15`): **adota-se o refinamento `1/largura`** e o desvio fica como diagnóstico; não se
     volta ao `1/20` legado para "bater" a projeção, e o plano **não** esconde o desvio.
   - A composição interna de 65+ (65-74 vs 75+) é **publicada como diagnóstico**; com **D6
     autorizado** (`R5-D10`) ela vem do dado (mortes por idade do WPP), e a duplicação de peso
     fica só como fallback de nação ausente. O `e0` sai da tábua (§2.3).

**Com `cohorts = false` nada disso existe** e o mundo é o de hoje, bit a bit.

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
distribuição vazia declarada (§6-D4) e é **vazio aceito pelo dono** (`R5-D12`: Pew só na fase
política).

### 2.2 R5b — Maslow: 5 degraus, fatias elásticas, fim dos 45%

**Mapeamento degrau → o que existe no código → o que muda (A7/I2).** Os 5 degraus **não**
criam 5 `needs_level`: eles são um eixo novo de **gasto** (`maslow_spend[5]`), e os 3
níveis antigos continuam com o sentido atual (P3). **`maslow_spend[k]` tem UMA definição:**

> **`maslow_spend[k]` = o valor efetivamente comprometido no degrau `k`**, numa **única**
> fonte por degrau: nos degraus **0** e **2..4**, dinheiro **gasto**, registrado no **mesmo
> ato de compra** que escreve `level_spend`; no degrau **1**, a **obrigação reservada** para
> moradia (`stratum_rent_bill`, que hoje é reserva, não pagamento — `R5-D6` mantém a reserva
> no R5; o degrau elástico é do R7).
> É **uma** leitura de caixa, não três definições que se somam.

| Degrau | Nome | O que existe hoje (arquivo:linha) | O que muda no R5 |
| ---: | --- | --- | --- |
| 0 | **comida** | cesta alimentar por estrato (`consumption.cpp:192-197`, `needs_food_level`) | **mantido**; `maslow_spend[0] = food_spend` (o mesmo número, não uma cópia) |
| 1 | **moradia** | `housing::daily_rent_obligation` **reservado** (`consumption.cpp:634-647`, `stratum_rent_bill[s]`) | vira **degrau explícito** na ordem de prioridade; continua obrigação **reservada** (não é caixa gasto — `stratum_rent_bill` só é escrito e zerado, `consumption.cpp:647`, `sim_core.cpp:1041`) — **`R5-D6`: o degrau elástico/despejo fica para o R7** |
| 2 | **serviços básicos** | `service_spend = 45% da renda doméstica` (`:217-223`) **+** a linha `clothing` do nível `basic` (`needs.json`) | o 45% **morre**: `maslow_spend[2]` é a compra efetiva do degrau 2, limitada por `demanda[2]` e pelo orçamento; `service_base` passa a ler esse valor (não a fração) |
| 3 | **conforto** | nível `life` do `needs.json` (`level_index = 1`) | **mantido**, mas a alocação deixa de ser "o que sobra do laço" e passa a ser `share[3]` (abaixo) |
| 4 | **luxo** | nível `luxury` do `needs.json` (`level_index = 2`) | **mantido**, com `share[4]` |

**A alocação (substitui o laço de `level_spend` quando `maslow = true`).** O orçamento
discricionário **já existe** no código — é o `needs_budget[s]` de `consumption.cpp:643-657`
(o que sobra do caixa depois de comida, aluguel reservado e poupança-alvo). O R5 só muda
**como ele é repartido** (o laço linear `661-...` vira o alocador abaixo) e rateia o
orçamento do estrato às células por população (rateio declarado, soma preservada):

```
R_cel      = needs_budget[s(cel)] · people_cel / people_s          // Σ_cel R_cel = needs_budget[s]
cesta_cel  = food_spend_s[s(cel)] · people_cel / people_s           // comida do estrato, rateada
aluguel_cel= stratum_rent_bill[s(cel)] · people_cel / people_s      // reserva, não pagamento (R5-D6)
ref_pool   = Σ_s needs_budget[s] / Σ_s people_s                    // referência: orçamento médio pc do pool
renda_pc   = R_cel / people_cel
ratio      = clamp(renda_pc / max(ref_pool, ε), ε, 1e4)            // ε = 1e-6 (A6/N4)
share[k]   = clamp(e[k] · ratio^g[k], 0, 1)                        // k = 2,3,4
demanda[2] = max(0, cumulative_cost[0] − cesta_cel − aluguel_cel)   // o que falta p/ a cesta básica
gasto[2]   = min(demanda[2], share[2] · R_cel)
R_resto    = R_cel − gasto[2]
gasto[3]   = min(demanda[3], share[3] · R_resto)
gasto[4]   = min(demanda[4], share[4] · (R_resto − gasto[3]))
sobra      = R_resto − gasto[3] − gasto[4]     → fica na poupança (não é consumo inventado)
```

- `cumulative_cost[j]` é o custo per capita acumulado das cestas **do código**
  (`consumption.cpp:605-611`); `demanda[3]`/`demanda[4]` são os incrementos de `life` e
  `luxury` — o teto por demanda evita "comprar luxo que não existe".
- `e[k]` e `g[k]` são **modelo declarado** (calibrados no laboratório, como
  `kStrataSavingRate` em `sim_constants.h:586`), **não** dado observado; ficam `null` no
  `rework.json` até a fase e são promovidos com o valor medido. `g[4] > g[3] > g[2] ≥ 0`
  é exigência da forma e é **validada no load** (config inválida = flag off + motivo).
- O que sai do caixa é **um** fluxo: `level_spend[j]` e `maslow_spend[k]` são escritos pela
  mesma compra; `pop.service_spend = Σ_cel maslow_spend[2]` e `city.service_receive(...)`
  recebe esse valor (a ordem do §2.2 antigo, `:222-223`, muda: a compra de comida e o
  aluguel vêm antes — o **freio de fome F8** vira a **prioridade** degrau 0/1 antes do 2).
- `maslow_spend[0] = Σ_cel cesta_cel` e `maslow_spend[1] = Σ_cel aluguel_cel` fecham, por
  construção, com `food_spend` e `Σ_s stratum_rent_bill[s]`.

**Gate B — as igualdades que são identidade por construção (A7/N2).** A rev2 pedia
`Σ maslow_spend == Σ consumo`, que não existe como agregado no código e é falso com a
fórmula elástica (a sobra vai para a poupança). O gate passa a ser:

1. **No agregado do pool/cidade** (`level_spend` e `food_spend` são acumuladores do pool, não
   da célula): `maslow_spend[0] == food_spend` e
   `maslow_spend[1] == Σ_s stratum_rent_bill[s]` (≤ 1e-6 rel) — **o mesmo número**, não uma
   reclassificação.
2. **Mapeamento das duas visões** (≤ 1e-6, no agregado, e é assim que o código escreve os
   dois no mesmo ato de compra): `maslow_spend[2] == level_spend[0] − food_spend`,
   `maslow_spend[3] == level_spend[1]`, `maslow_spend[4] == level_spend[2]`.
   (`level_spend[0]` **inclui** a comida — `consumption.cpp:673-674` — por isso a subtração;
   sem ela a igualdade seria falsa, que era o erro de N2.)
3. `Σ_k maslow_spend[k] ≤ food + aluguel + R_cel` por célula (0 violações) e nenhuma
   célula com gasto negativo.
4. **Partida dobrada:** `Σ débitos(células) == Σ créditos(serviços + locadores + poupança)`
   (≤ 1e-9) — nada de dinheiro criado.
5. **O 45% morreu:** `service_base == Σ_cel maslow_spend[2]` (≤ 1e-6) **e** busca por
   `kServiceSpendShare` no caminho de `consumption`/`informality` = **0 leituras** com
   `maslow = true` (gate de código, não de número).

**Gate comportamental (Engel):** a fração de comida no gasto total
(`maslow_spend[0] / Σ maslow_spend`) cai do estrato 0 ao estrato 4 em **≥ 90% das 179
nações** no dia 90 (e não sobe em nenhuma). É o que o dado sustenta (a ordem), sem fixar
os números.

**O que morre:** `kServiceSpendShare = 0,45` deixa de ser rateio compulsório de renda. O
**pool** de serviços informais do interior (`informality.cpp:370-373`) passa a ler a
**demanda efetiva** do degrau 2 das células do interior (o pool não desaparece: muda de
base — e a conservação é verificada: o que é debitado dos quintis é creditado a eles mesmos,
como hoje).

**Reserva de segurança: 6 meses de cesta COMPLETA (`R5-D7`).** `kFoodReserveDays` 3650 →
**`cushion_months = 6.0` × o custo mensal da cesta completa** do pool:

```
cesta_completa_mensal = 30 · Σ_{k ∈ {0,2,3,4}} cesta_diária_pc[k]   // aos preços do dia
colchão               = (cushion_months / 12) · cesta_completa_mensal · people_pool
```

> **Errata 02/12/2026 (R5c) — unidade do colchão.** A fórmula acima **divide
> duas vezes**: `cesta_completa_mensal` já é mensal, então o colchão sairia com
> **½ mês (15 d)**, não 6 meses. A unidade implementada — e a que vale —
> é `cushion_days = cushion_months × 30` sobre a cesta **diária** por pessoa
> (`consumption.cpp:632` na poupança-alvo, `services.cpp:152` na abertura de
> negócio, a **mesma** constante): 6 × 30 = **180 dias** de cesta completa
> (degraus 0 e 2..4, aluguel fora), como `R5-D7`. O texto acima fica como
> registro da rev3; quem lê o plano deve usar a forma de 180 d.

A cesta completa é a do §2.2, no **padrão de compra corrente** do pool: degraus **0 (comida)**
e **2..4 (serviços básicos, conforto, luxo)** aos preços do dia; o **aluguel (degrau 1) não
entra**: é obrigação reservada, não cesta (`R5-D6`). Sai da unidade "dias de comida" para
"meses de cesta" — a conversão é **medida e publicada** no gate B, nunca presumida.

**Dona única da constante, nos DOIS usos.** `consumption.cpp:648-651` (poupança-alvo) e
`city_food_reserve` (`services.cpp:134-146`, abertura de negócio) leem a **mesma**
`cushion_months`; os dois caem juntos (`R5-D7`) — não se mantém o 2º uso em "dias de comida"
enquanto o 1º vira meses de cesta. Alinha com `banks.liquidity.protected_food_months = 6.0`
(`data/definitions/economy/rework.json`), que já existe. **Risco declarado:** o colchão de 10
anos foi criado para o conforto não drenar a poupança que importa comida (EGY/SAH;
`sim_constants.h:485-491`). O gate B reprova se a comida piorar vs o pin **e** mede a abertura
de negócios de serviço (2º uso) — **os dois** entram no gate, como o dono pediu.

**Dívida de família:** `stratum_debt` **continua morto** (hoje só recebe `= 0,0`,
`strata.cpp:306`): o R5 não passa a usá-lo e **não inventa dívida**. A chave **permanece no
save v46 e no status** com `0,0` — removê-la não seria aditivo (N6). A remoção da chave é
mudança de contrato e vai **junto da tela**, fora do R5, com bump próprio. (O normativo
diz "apagar": o R5 apaga o **uso** agora e a **chave** junto da tela — é a única leitura
compatível com um save estritamente aditivo.)

**Provisórios mantidos** (normativo): renda externa de subsistência
(`consumption.cpp:158-182`, `kStrataExternalEqualShare`) e imposto flat
(`kTaxRate = 0,15`, `sim_constants.h:568`) — nenhum dos dois é tocado.

### 2.3 R5c — Demografia: TFR × mulheres férteis, com modificadores vivos

**Nascimentos — e o erro de unidade da rev1.** Sai `births = total × CBR/1000/12`
(`demography.cpp:136`); entra, **por pool** (M12):

```
births_mês = k_tfr × TFR_efetivo × W15-49 / 12
k_tfr      = (CBR/1000 × P) / (TFR × W15-49)          [1/ano, por nação]
```

**Unidade (N13).** `k_tfr` **não é adimensional**: `CBR/1000` é [1/ano], `P` e `W15-49`
são pessoas ⇒ `k_tfr` é **[1/ano]**. Verificação: `births_mês = [1/ano] ×
[nascimentos/mulher] × [mulheres] / 12 = nascimentos/mês` ✔. O anexo usa o mesmo símbolo
(`k_tfr`, antes `k_n`); o rótulo "adimensional" da rev2 estava errado. `k_tfr` é
**congelado em 2026** (a série de TFR/CDR é que evolui) — logo o CBR futuro é **saída do
modelo**, não réplica do dado; só o dia 0 é identidade.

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

> **Errata 02/12/2026 (R5c) — `k` e o erro da constante, re-medidos com as
> shares femininas.** Os números do item "dispersão de `k`" acima são do
> **anexo A1**, que usa **ambos os sexos** sobre as 5 faixas de
> `age_structure_2026.json`. Com a forma implementada — `k` derivado das
> **shares femininas** das 8 faixas (`W15-49 = f[1] + f[2] + f[3] + φ·f[4]`,
> `derive_tfr_k` em `world_state.h`, replicando a semeadura) sobre o mesmo dado
> versionado (`age_structure_8bands_2026.json`) — a re-medição dá:
>
> - **dispersão:** n=179, `k` ∈ **[0,02706; 0,03709]**, p50 **0,031819**,
>   spread **1,37×** (não `[0,00826; 0,01800]`, que é a escala de ambos os sexos);
> - **erro da constante mundial** (o `k` mediano aplicado a todas as nações):
>   **p50 3,55% / p95 11,59% / máx 16,57%** (piores ARE +16,6%, BLR −15,0%,
>   RUS −14,2%, MDA −13,6%, BGR −13,2%, SGP +13,0%) — diferente de
>   **6,49/17,54/44,32%** do anexo A1, que não é comparável por usar ambos os
>   sexos. A decisão `R5-D9` (k **por nação**, constante mundial descartada)
>   **não muda**: só encolhe o erro que a constante produziria.
> - **onde `k` nasce:** o plano manda o **builder** gravar `k_tfr`/`w15_49_frac`/
>   `φ_45_49` no JSON; a implementação **deriva `k` no load** das mesmas shares
>   do arquivo (`derive_tfr_k`), valor idêntico e sem campo novo no dado. O
>   `φ_45_49 = 0,25` é **declarado** (5 dos 10 anos da faixa 45-54, como no
>   anexo A1), porque o JSON versionado não traz idade simples: `k` e `W15-49`
>   usam o **mesmo** φ, então a identidade do dia 0 não depende dele.
>   (Pendência de dado para o fechamento: builder gravar `φ` por nação.)

**Cenário NEUTRO (projeção ONU).** O `WPP2024_Demographic_Indicators_Medium.csv.gz`
(gitignored; SHA-256 `286ac36b…` no `age_structure_2026.json.files`) contém TFR, CBR, CDR e
**LEx** para 1950-2100; o builder (`tools/build_age_structure.py:145-155`) hoje lê **só
2026**. O R5c estende o builder para extrair a **série 2026-2100** de TFR e CDR por nação
(`tfr_by_year`, `cdr_by_year`) — **dado, não modelo**. Cenário neutro = seguir essa série.

**Modificadores VIVOS (P9, M18) — com guardas de base (A6/N4).**

```
f_renda = (max(renda_pc, ε) / max(renda_pc_0, ε))^a
f_edu   = (max(edu_years, ε) / max(edu_years_0, ε))^b   // edu_years = -1,0 ⇒ fator 1,0 (no_data)
f_urban = (clamp(urban_share, ε, 1))^c
TFR_efetivo = TFR_neutro(y) · f_renda · f_edu · f_urban        com a,b,c ≤ 0
CDR_efetivo = CDR_neutro(y) · (1 + severidade_fome) · (1 − saúde_normalizada)
```

**Tabela de guardas (a base é clampada ANTES do `pow`; nenhum `0^negativo`).** `ε = 1e-6`.

| Base | Entrada | Regra | Motivo publicado |
| --- | --- | --- | --- |
| `renda_pc` | qualquer | `max(renda_pc, ε)` | célula sem renda (desempregada, sem VA) existe; `0^a` com `a<0` = +∞ |
| `renda_pc_0` | `0` | `≥ ε` senão **fator 1,0** + `tfr_modifier.income = "no_data"` | país sem renda per capita no dia 0 |
| `edu_years` | `0` | `max(edu_years, ε)` | a faixa 0-14 tem 0 anos por construção |
| `edu_years` | **`-1,0` (sentinela `no_data`, N12)** | **fator 1,0** + `tfr_modifier.education = "no_data"` | `-1,0` não é idade nem escolaridade: é ausência (§3.2). **`max(·, ε)` vale só para `edu_years ≥ 0`** — a sentinela nunca vira `ε` |
| `edu_years_0` | `≤ 0` ou `-1,0` | `≥ ε` senão **fator 1,0** + `tfr_modifier.education = "no_data"` | nação sem escolaridade no dia 0 (`no_data`) |
| `urban_share` | `-1` (169 nações) | **fator 1,0** + `tfr_modifier.urban = "no_data"` | ausência declarada (dado não existe) |
| `urban_share` | `0` | `max(urban_share, ε)` | `0^c` com `c<0` = +∞ |
| `ref_pool` (Maslow, §2.2) | `0` | `max(ref_pool, ε)`; `ratio` clampado em `[ε, 1e4]` | pool sem orçamento discricionário |
| resultado | qualquer | `TFR_efetivo = max(0, ·)`; gate **0 NaN / 0 inf** | — |

- **Teste de borda obrigatório** (C++ `sim_unit_tests`, tabela com **5 casos**: renda 0,
  `edu_years` 0, `edu_years` **−1,0** (sentinela), `urban_share` 0, `urban_share` −1): o fator
  é **finito**, o motivo aparece no status e nada vira NaN. O gate D repete o "0 NaN / 0 inf"
  sobre status, save e digest.

- `a < 0`, `b < 0`, `c < 0`; **default `null` ⇒ 0 ⇒ TFR = WPP puro** (réplica exata da
  série, que é o gate OFF). Ligados, os expoentes são ajustados no laboratório para fechar
  o TFR de 2100 do WPP (alvo de ordem de grandeza, não verdade por país).
- **Desvio em torno do dia 0**, não da trajetória WPP (que não traz renda/educação): o
  default desligado é o que impede a dupla contagem; ligado, a dupla contagem residual é
  absorvida pelo ajuste e o gate compara 2100 com a banda declarada.
- **`urban` com ausência declarada (A6):** `Region::urban_share < 0` (169 nações) ⇒
  fator = **1,0** e `tfr_modifier.urban = "no_data"`. **A regra completa (base zero
  inclusive) está na tabela de guardas acima** — a rev2 só tinha `renda_pc ≥ 0`, que não
  impede `0^a`; agora `max(·, ε)` vale para **todas** as bases e o gate D exige
  **0 NaN / 0 inf** em todo número publicado (status, save, digest).
- O CDR **já** tem o excesso por fome e o fator de saúde em `mortality_month`
  (`informality.cpp:438-492`); o R5 só acrescenta o multiplicador de cenário neutro por ano.

**Expectativa de vida (métrica derivada, M11).** Tábua **abreviada** a partir das mortes do
modelo: `mx_i = mortes_i / pop_i` por faixa (mortes já repartidas por
`kAgeDeathWeight8`), `qx_i = 1 − exp(−mx_i · largura_i)` (mortes uniformes na faixa),
`e0 = Σ_i L_i / l_0` com `L_i` da tábua abreviada. É **derivada**, não semeada. `LEx` do
WPP entra **só como validação** no teste (publica `e0_modelo − LEx_WPP` por nação e a
mediana do erro) — a divergência fica declarada, não "corrigida" no dado.

**Mortes por faixa (M11).** Mantidas (normativo), com os **8 pesos por duplicação do
peso** de cada faixa antiga (`sim_constants.h:196`), mantendo a massa da faixa antiga:

```
faixa    0-14  15-24  25-34  35-44  45-54  55-64  65-74   75+
peso     0,25  0,10   0,30   0,30   0,85   0,85   3,40    3,40
```

A massa `Σ w·pop` é idêntica à de 5 faixas, então a morte **total** não muda. Isso é
**demonstrado**, não afirmado (anexo **A2**): vale sob a condição `p_{j,1} + p_{j,2} = p_j`
em toda passagem, que é consequência de a projeção de 5 faixas ser **calculada a partir**
das 8 (P4) e não mantida em paralelo. Some-se que `mortality_month` normaliza `shape` por
`shape_total` (`informality.cpp:464-475`): o total de mortes **nunca** depende dos pesos —
os pesos só repartem. **Com D6 autorizado (`R5-D10`).** O gradiente dentro de 65+ (e de 25-44)
e o `e0` passam a usar `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz` por nação; a duplicação
acima fica como **fallback declarado** para nação ausente em D6 — e, sem D6 para uma nação, a
razão **não** é inventada: fica **publicada como diagnóstico** (H1, §2.1).

### 2.4 R5d — Emprego persistente (pêndulo) + fix do prêmio achatado

**Pêndulo com memória.** Por célula, no dia (o nível vem do **estado existente**, não de
`edu_years` — P11/A4):

```
mix_célula[L]         = stratum_education_mix[stratum(célula)][L]      // strata.cpp:198-207
força_célula          = people(célula) · Σ_L mix_célula[L] · participation[L]
employed_nivel[L]     = Σ_cél employ_cél · mix_célula[L]
vagas_abertas_nivel   = max(0, vagas_nivel − employed_nivel)          // M19
vagas_célula[L]       = vagas_abertas_nivel[L] · (desempregados_cél·mix_célula[L])
                        / Σ_cél (desempregados_cél·mix_célula[L])      (0 se Σ = 0)
contratações_cél      = Σ_L kMatchRate · min(desempregados_cél·mix_célula[L], vagas_célula[L])
demissões_cél         = kSeparationRate · employed_cél + demissões_extra_cél
employed_cél(t+1)     = employed_cél + contratações_cél − demissões_cél   (0 ≤ · ≤ força_célula)
desempregados_cél     = força_célula − employed_cél                       (≥ 0)
```

- **O nível é a matriz que já existe.** `pop.stratum_education_mix[5][3]` é estado
  (`strata.cpp:198-207`, normalizado em `:204`), não um número novo: a célula herda a
  mistura do seu estrato e o emprego (escalar, P2) se reparte nos níveis por ela. Quando o
  **R5e** entrar, a **mesma** matriz passa a ser derivada de `edu_years` (gate F) — a
  fonte troca, o mecanismo não. **Por isso o R5d não espera D1** (P11/N5).
- O gênero não entra na participação (inventá-la por gênero seria número sem fonte).
- `kMatchRate` e `kSeparationRate` são **modelo declarado**, calibrados para a **taxa de
  desemprego de equilíbrio** cair na faixa observada do ILOSTAT por grupo de renda (§6-D3);
  o status publica a taxa realizada para que a calibração seja auditável. `kSeparationRate`
  **não** é aplicado no mesmo dia da recolocação para não virar churn (o teste de
  estabilidade mede `switch_rate`).
- **A memória é o estado:** `hires_ema`/`layoffs_ema`/`u_rate_ema` guardam a história do
  desemprego (normativo: "desemprego com história") e vão para o save.

**`demissões_extra` planta→célula (A4).** Não existe mapeamento planta→célula; existem
`building.workers` (escalar) e `building.education_mix[3]` (`sim_types.h:397`). A regra é
uma **alocação proporcional declarada**, em dois passos:

```
1. por nível:  layoffs_nivel[L] = Σ_{plantas em evento} workers_planta · building.education_mix[L]
2. por célula: extra(célula)   = Σ_L layoffs_nivel[L] · employed_cél · mix_célula[L]
                                 / Σ_cél (employed_cél · mix_célula[L])    (0 se Σ = 0)
```

com `extra` limitado a `employed_cél` e a soma global ≤ `Σ employed` do pool. O evento de
planta é **hibernação ou fechamento** — **não** a entressafra (a fazenda fora de safra já
tem `workers = 0` e folha 0, §1.5/A3).

**De onde vem `workers_planta` (N15).** A leitura é feita **no handler do evento**
(`phase_crisis`, `sim_day.cpp:241`), que roda **depois** de `labor` (`:98`) no mesmo dia:
no dia da hibernação o prédio ainda estava aberto na passagem de trabalho, então
`building.workers` é o **do dia** — sem campo novo e sem valor "de ontem". No
**fechamento**, o handler usa o mesmo valor **antes** de remover o prédio. O teste assere
`workers_planta > 0` no momento da captura: se a ordem das fases mudar, o teste reprova
alto em vez de silenciosamente demitir 0.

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

O piso por nível é **política declarada** (`R5-D11`): provisória, parametrizada no `rework.json`
e auditável no status — **não** tenta emergir do mercado. Na fase política ela vira alavanca
(salário mínimo, negociação, transferências), e o número muda lá, não aqui.

1. O piso de subsistência **deixa de achatar os três níveis**: `floor` passa a ser **por
   nível**, escalado pela razão que o próprio modelo já calcula no dia
   (`ratio[level] = kLaborWageRatio[level] × aperto × margem`, `labor.cpp:797-818`):

   ```
   floor_lvl[level] = floor_base · ratio[level] / ratio[0]      // floor_base = o `floor` de hoje (labor.cpp:732-775)
   target[level]    = max(floor_lvl[level], average_target·filled_total·ratio[level]/ratio_weighted)
   wage[level]      = clamp(next, floor_lvl[level], max(floor_lvl[level], 100.0))
   ```

   `floor_lvl ≤ 100` é garantido na própria expressão (o clamp nunca recebe `lo > hi`).
   Nada de constante nova; a folha continua limitada por `pay_scale` (`labor.cpp:556-565`)
   — não cria dinheiro.
2. **As TRÊS ocorrências do piso escalar são trocadas** (a rev2 citava uma): o alvo
   (`:829-830`), o clamp (`:837`) **e o branch "sem valor adicionado"** (`labor.cpp:782-789`),
   que sem isso continua devolvendo os três salários ao mesmo piso — `wage[level] =
   max(floor_base·kLaborWageRatio[level]/kLaborWageRatio[0], wage[level])` (aqui não há
   `ratio` de aperto; usa-se a razão fixa). **Cidades sem VA são 100% do caso "prêmio 1,00"
   que sobrou na rev2.**
3. **A aritmética do caso "piso domina" (o erro de N3).** Com piso dominante e
   **aperto/margem iguais**, `wage[level] = floor_base·ratio[level]/ratio[0]` ⇒

   | Prêmio consecutivo | Conta | Valor | `> 1,15` (rev2) | `> 1,10` (rev3) |
   | --- | --- | ---: | --- | --- |
   | `0→1` | `ratio[1]/ratio[0] = 1,15/1,00` | **1,15** | **não** (é igual, e a comparação é estrita) | **sim** |
   | `1→2` | `ratio[2]/ratio[1] = 1,30/1,15` | **1,1304** | **não** (abaixo) | **sim** |

   O "~1,30 por construção" da rev2 valia para `wage[2]/wage[0]`, **não** para o prêmio
   consecutivo que `labor.cpp:365-367` lê — era circularidade deslocada.
4. **Limiar `T = 1,10` e comparação estrita `>` (decisão explícita).** `T` fica no
   `rework.json` (`people.study_premium_threshold`) para auditoria; o código continua com
   `if (premium <= T) continue;` (`labor.cpp:367`) — logo o critério é **`premium > T`**,
   nunca `≥`. Com `T = 1,10 < 1,1304` (o menor passo), a igualdade `premium == T` **não
   existe** por construção e o caso piso-dominante passa por margem de **0,0304**.
   Justificativa do valor: `T` só precisa estar em `(1,00; 1,1304)` para admitir os dois
   degraus; `1,10` mantém a exigência de um prêmio **real** (≥ 10% sobre o nível anterior) e
   deixa folga de 2,7% relativo para o aperto variar. **Limiar decidido: `1,10` estrito
   (`R5-D14`)** — não há tolerância: `premium == T` **não** abre. Com o limiar antigo (1,15)
   nada disso abre; é o que o A/B mede.
5. **Circularidade resolvida por prova no dia 0 + gate comportamental.** O gate deixa de
   ser "prêmio > 1,15" (circular) e passa a ter **duas partes**:
   - **(a) dia 0, determinístico:** nos países do gate (BDI/NGA/ETH), no caso **piso-dominante**
     com aperto/margem iguais, o prêmio consecutivo do dia 0 é `1,15` e `1,1304` (**> 1,10**
     por margem), e o braço A/B com o **piso escalar** dá `1,00` nos dois degraus —
     aritmética, não medição.
   - **(b) 30 anos, comportamental:** a escola **abre e conclui** (`studying[0]+studying[1]
     > 0` e `education[1]+education[2]` sobem), com A/B que muda **só o piso** (o limiar é
     `1,10` nos dois braços) — assim a diferença isola o fix.
   O prêmio continua **publicado** como diagnóstico por nação.
6. **Separação das sub-fases (I3):** o fix do prêmio é do **R5d** (não precisa de dado); o
   **R5e** é só a semente de escolaridade (D1). O título/escopo de cada sub-fase reflete isso.

**Nível de agregação do emprego:** 8×5 = 40 células (P2).

**Status novo:** `unemployment_rate` por **cidade**, **região** e **nação** (agregado
ponderado por população; o da região soma `Region` + `Pop`), `unemployment_history` (EMA) e
`seasonal_layoffs` (contagem do dia) para o item 4 ser auditável.

### 2.5 R5e — Escolaridade real (Barro-Lee/UNESCO) + matrícula

**Hoje:** o perfil de escolaridade é **paramétrico** por índice de renda
(`kLaborBasicEduLow/High`, `kLaborHigherEduLow/High`, `sim_labor.h:20-23`;
`apply_labor_profile`, `labor.cpp:841+`). Não há dado de escolaridade no repo.

**Pipeline autorizado (01/12, `R5-D5`).** `edu_years` por célula, semeado de:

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
**Bloqueio resolvido:** D1 está **autorizado** (dono = pipeline de dados, §6/§7) e o **R5e não
está mais bloqueado**; o que falta é o arquivo — sem ele, `education_seed = "none"` e o legado
bit a bit (§4.1).

**Seed por faixa, não por célula (M15).** O arquivo é por **faixa de idade**: a célula
(faixa × estrato) herda o `yr_sch` da faixa, com o gradiente por estrato declarado por
`kStrataEducation` (a mesma matriz de hoje, `strata.cpp:47-53`). Ou seja: `edu_years` da
célula = `yr_sch(faixa) × fator(estrato)`, com `fator` calibrado para que a média
populacional da faixa reproduza o arquivo **exatamente** (gate F na agregação por faixa).

**A matriz de nível é a mesma do R5d (P11).** `stratum_education_mix[5][3]` existe hoje
(`strata.cpp:198-207`); o R5d a usa como fonte do nível (§2.4). Quando o R5e entrar, a
**mesma** matriz passa a ser derivada de `edu_years`/`share_level` do arquivo — **não** se
cria uma segunda classificação. É o que desacopla o R5d de D1.

**Matrícula:** mecanismo mantido (`labor.cpp:359-389`), com o prêmio corrigido (§2.4). O
`edu_years` da célula sobe quando a coorte em formação conclui (`studying[2]`, `:345-358`)
— o núcleo passa a mover **anos de estudo**, não só o "nível" discreto.

**`education[3]` muda de sentido (M15/N8) — declarado e gateado.** Passa a ser
classificação **derivada** de `edu_years` com bandas declaradas **< 8 / 8-12 / > 12** anos.
Contrato: mesmo tipo e tamanho (`Array` de 3), soma = população em idade ativa.
**`share_level` é definido pela mesma regra** (as três bandas de `edu_years`) e gravado
pelo builder: a reprodução vira **identidade** (≤ 1e-9), e não uma comparação com um
`share_level` que ninguém definia. O `lu/lp/ls` do Barro-Lee (attainment, não anos) entra
como **diagnóstico com banda declarada**, nunca como gate de 1e-9 — são medidas diferentes.
Consumidores conhecidos: `labor_market_test.gd:215-223`, `services_test.gd:335-339`,
`economy_world_test.gd:700/1019` (nenhum lê o significado, só a existência/soma). A tela
não lê `education` hoje (`population_screen.gd:508` lê `needs_level`).

### 2.6 R5f — Migração recalibrada: variação da trajetória × fluxo regional (A5/P8)

**Camada 1 — alvo NACIONAL: a VARIAÇÃO, não o nível.** A rev2 mirava `WUP_n(t)` (nível) e
o mundo mede outra definição de "urbano" — o fluxo do dia 0 virava `gap × P / horizonte`,
com gap de **19-66 p.p.** e centenas de milhares a milhões de pessoas/mês (N1). A rev3
usa a **trajetória**:

```
U_n(t)      = Σ_{i∈n} sim_population_i / Σ_{i∈n} population_i     // medida viva, nível nação
U_n(0)      = U_n no 1º tick com `migration = true` (congelado no estado)   // sem teleporte
ΔWUP_n(t)   = WUP_n(t) − WUP_n(2026)                              // variação, mesma fonte (D2)
alvo_n(t)   = U_n(0) + ΔWUP_n(t)
F_n(t)      = max(0, alvo_n(t+1 mês) − U_n(t)) · P_n / 1 mês       // passo da série, 1/12 do anual
F_n(t)      = min(F_n(t), kMigrationMonthlyMax · Σ_{i∈n} rural_pop_i)   // teto (existente)
F_n(t)      = min(F_n(t), Σ_{i∈n} rural_pop_i)                    // não move mais que o estoque rural
```

`P_n` = Σ `population_i` da nação; `rural_pop_i = region_pop_i − ring_population_i`
(como hoje). Propriedades declaradas:

- **Sem teleporte:** `ΔWUP_n(2026) = 0` por definição ⇒ o alvo do 1º mês é o próprio nível
  do mundo; o fluxo é o **passo mensal** da série, não o gap acumulado. Se
  `ΔWUP_n < 0` (urbanização estagnada), `F_n = 0` — **não há migração de volta** no modelo.
- **Rampa** = o próprio passo da série; **não** se inventa curva de aceleração.
- **Teto:** `kMigrationMonthlyMax = 0,005` (`sim_constants.h:260`) sobre o estoque rural.
  Se morder, o mês é marcado (`migration_capped`) e o gate G conta os meses travados — o
  teto fica **observável**, não silencioso.
- **O horizonte sai do schema** (`migration_horizon_months`): com a variação, o horizonte
  de convergência deixa de existir; era um default de 180 meses que nunca foi perguntado.

**O gap de definição é diagnóstico, não alvo (N1).** Medido nesta rev3 a partir de
`cities.json` + `state_regions.json` + `urban_share_reference.json`:

| Nação | ref (World Bank 2025) | `U_n(0)` = `Σ sim_population/Σ population` | gap de definição |
| --- | ---: | ---: | ---: |
| BGD | 33,2% | 10,4% | 22,8 p.p. |
| BRA | 88,2% | 22,3% | 65,9 p.p. |
| CHN | 66,3% | 21,3% | 45,0 p.p. |
| ETH | 24,1% | 5,1% | 19,0 p.p. |
| IDN | 59,4% | 10,7% | 48,7 p.p. |
| IND | 35,7% | 5,9% | 29,8 p.p. |
| NGA | 63,8% | 16,6% | 47,2 p.p. |
| PAK | 39,5% | 17,3% | 22,2 p.p. |
| RUS | 75,3% | 27,3% | 48,0 p.p. |
| USA | 80,2% | 14,3% | 65,9 p.p. |

O mundo **nunca** persegue o nível absoluto do WUP: ele adiciona a **variação** do WUP ao
seu próprio nível. O gap acima é **publicado** (`nation_urban_gap_definition`, nunca gate) e
**não** é corrigido por teleporte. A definição alternativa (usar `urban_population`, que dá
**26,57%** global contra 16,68%) não fecha o gap e misturaria duas medidas no mesmo fluxo —
**decidido (`R5-D8`): o numerador é `sim_population`**, e 26,57% fica como métrica rotulada
(`R5-D1`).

**Ordem de grandeza do fluxo (aritmética, não dado).** Com um passo de **0,2 p.p./ano**
(apenas para mostrar que o número é plausível; o passo real vem de D2):

| Nação | `P_n` | `F = 0,002·P_n/12` | `F` a 0,5 p.p./ano |
| --- | ---: | ---: | ---: |
| IND | 1.463.865.525 | 243.978/mês | 609.944/mês |
| CHN | 1.406.585.000 | 234.431/mês | 586.077/mês |
| USA | 341.784.857 | 56.964/mês | 142.410/mês |
| BRA | 212.812.405 | 35.469/mês | 88.672/mês |
| ETH | 135.472.051 | 22.579/mês | 56.447/mês |

Contra os **~52 pessoas/mês** (18.983,7 em 365 d, `M2_marco.md:320`) do modelo atual, o
fluxo sai da inércia **sem** o teleporte de milhões/mês da rev2.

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

**Cobertura e pré-requisito (M20).** `urban_share_reference.json` tem **10 nações** com nível
2025 e **nenhuma projeção**. O R5f exige **D2** (WUP 2024, `ISO3, year 2026..2050,
urban_share`) **inclusive para as 10**, e a série tem de trazer **2026 como ano-base** —
o `ΔWUP` é `WUP(t) − WUP(2026)` e **não pode** misturar fontes (usar o nível 2025 do World
Bank como base e a série do WUP como variação criaria um degrau artificial). O nível do
World Bank fica **só** no diagnóstico `nation_urban_gap_definition`. **D2 está autorizado
(01/12, `R5-D8`) para as 179 nações, com 2026 como base** — o bloqueio de fonte cai e o que
resta é o arquivo. Sem ele, **R5f não roda** (uma variação extrapolada seria número
inventado); as nações sem linha em D2 (ou com a flag off) continuam no mecanismo de gap de
utilidade e o status marca `migration_anchor: "none"`.

**Perfis etário e de estrato** (`kMigrationAgeWeight[5]`, `kMigrationStrataWeight[5]`)
passam a operar sobre **8 faixas**: o peso das faixas novas é **rateado pela população das
faixas** que a antiga cobria (nada inventado; a soma ponderada da faixa antiga é
preservada).

Migração internacional: **fora** (política).

**Por que isso resolve o 0,0003%:** o fluxo deixa de depender do gatilho de 10% de
diferencial de renda (que quase nunca fecha no modelo) e passa a depender de um **passo
mensurável da trajetória**, com teto, vaga e coordenador nacional — e **sem** o teleporte
de mirar o nível. O gate G mede o **acompanhamento da trajetória** (mês 1 ≤ passo; 365 d
entre 0,5× e 1,25× o passo anual), não o fechamento de um gap de nível.

### 2.7 Subemprego — fase própria pós-R5 (fora do escopo; `R5-D4`)

Aprovado no spec §4 (26/11) e **ausente** do §12-R5. **Decisão do dono (01/12): não entra no
R5.** É **fase própria depois do R5**, e a sub-fase opcional **R5x sai do escopo** — não existe
rodada, flag, gate nem entrada na tabela do §4.3.

O desenho mínimo fica registrado para a fase futura: quem fica desempregado além de
`kSubemployMaxMonths` (declarado) entra em **subemprego** (ocupação informal de baixa
produtividade, renda < salário mínimo, sem vaga formal); a taxa de subemprego entra no status e
alimenta os degraus 0/2 do Maslow. É a **saída endógena** que hoje não existe: o desemprego só
sai por recolocação ou morte.

O que **entra agora** é o insumo que a calibração exige: **D3 (ILOSTAT + classificação de
renda) autorizado** (`R5-D4`), usado pelo R5d na faixa observada do gate E — sem ele, a banda
seria escolhida depois da medição (circular).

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
memória, não por página. **Promoção futura de B, se a mecânica de gênero surgir, é migração de
save** (campo novo + bump), nunca dimensão preventiva (`R5-D3`).

### 3.2 Save v45 → v46 — contrato sem ambiguidade (N6/N7/N12)

`kSaveVersion` 45 → **46** na primeira sub-fase que gravar coorte (R5a). **Um único
formato**, por cidade e por região (A2):

```
pop.cohorts = { "ready": true,                 // cohorts_ready: ver §3.2.1
                "bands": [8, 5],
                "fields": 9,                   // people, female, employed, unemployed,
                                               // savings, edu_years, hires_ema,
                                               // layoffs_ema, u_rate_ema
                "cells": PackedFloat64Array }  // 40 × 9 = 360 números
                                               // idx = (faixa*5 + estrato)*9 + campo
```

**O que é aditivo (N6).** **A única chave nova é `cohorts`.** Tudo o que o v45 grava
**continua sendo gravado** — inclusive `age_band[5]`, `stratum_people[5]`,
`stratum_savings[5]`, `savings`, `population`, `wage_by_level`, `education[3]`. A rev2
dizia "derivado, não gravado" para três chaves que o save **já grava** (`save/pop.cpp:97-106`,
`:155-180`); remover chave **não é aditivo** e derivar não garante round-trip. A regra passa
a ser:

| Classe | O que é | Exemplos |
| --- | --- | --- |
| **Aditivo (gravado)** | a chave nova `cohorts` **e** todas as chaves do v45, sem exceção | `cohorts`, `age_band`, `stratum_people`, `stratum_savings`, `savings` |
| **Derivado na escrita (gravado como sempre)** | projeção **recomputada das células** na hora de salvar, em ordem fixa | `age_band[5]`, `stratum_people[5]`, `stratum_savings[5]` |
| **Derivado e NÃO gravado (não é chave do save)** | número que só existe no status/payload, nunca no save | `wage_income` (de `wage_by_level × employed`), `unemployment_rate`, `maslow_spend[5]`, `life_expectancy`, `nation_urban_share`, `migration_unallocated` |

- **Round-trip bit-exato:** `save → load → save` dá o mesmo arquivo porque a escrita é
  **função determinística** das células (mesma ordem `faixa × estrato × campo`, mesma
  fórmula). O load, com `ready = true`, **verifica** o valor gravado (≤ 1e-9) mas
  **não recomputa**: restaura as projeções gravadas (`project_from_cells = false`, correção do
  R5a — recomputar produzia a diferença de 1 ulp que quebrava o round-trip bit-exato).
  Divergência = erro de load, não correção silenciosa. `ready = false`: nada é restaurado e as
  chaves antigas são a verdade (caminho legado).
- **As duas primeiras linhas da tabela se sobrepõem de propósito:** `age_band` e as outras
  são **chaves do v45** (logo aditivas, continuam gravadas) **e** têm o valor recomputado
  das células na escrita. "Derivado" descreve **como o valor é produzido**, não uma remoção.
- **Layout é verificado, não presumido:** o loader exige `bands == [8,5]`,
  `fields == 9` e `cells.size() == 360`; qualquer outro valor é **erro de migração**
  (nunca interpretação parcial).

**§3.2.1 `cohorts_ready` — semântica (N7).** Campo **gravado** no bloco **e** chave de
status por cidade (`status.cohorts_ready`):

- `true` ⇔ o pool tem coortes consistentes: `Σ people == population` (≤ 1e-9 relativo) e
  `Σ savings == pool.savings`; todas as fases `people.*` operam sobre as células.
- `false` ⇔ **não há fonte demográfica** para o pool: fixture AGRIA/PORTUS, cidade com
  `region_pop = 0` (20 cidades, D-085), save antigo carregado sem
  `age_structure_8bands_2026.json`, ou `cohorts = false` no `rework.json`.
  Nesse caso as células são **todas zero** e **todas** as fases caem no caminho legado
  (`apply_labor_profile`, `rescale_strata_population`, etc.).
- `false` **não** é "população 0": o status publica `cohorts_ready` justamente para
  distinguir os dois. É o que faltava na rev2.

**`edu_years` ausente = `no_data`, com sentinela (N12).** `null` não existe em
`PackedFloat64Array`. O campo usa **`-1,0` = no_data**, declarado:

- gravado quando `education_seed = "barro_lee"` e o país **está** na fonte; caso contrário
  `-1,0`;
- leitura: `edu_years < 0` ⇒ perfil paramétrico legado para a célula e
  `status.edu_years_source = "none"`; `≥ 0` ⇒ anos de estudo;
- **nenhum** valor negativo é usado em conta (o consumidor testa a sentinela antes);
- o mesmo vale no v46→v47 (§3.2, regra 2) e na migração v45→v46.

**Tamanho** (1.678 pools × 360 números + o `ready` booleano, desprezível): JSON ~19 B/número
→ **11,5 MB**; base64 de `PackedFloat64Array` ~10,7 B/número → **6,5 MB**. Gate: **Δ ≤ +12 MB**
(JSON) e **≤ +7 MB** (base64) sobre o snapshot **medido no R5.0** — não sobre o 81,4 MB do
v25 (M2/M7).

Regras de migração (mesmo padrão do v19/v24/v25):

1. **v45 → v46**: cidade com `demography_ready` ganha coortes **derivadas** de
   `age_band[5]` × `stratum_people[5]`, com o split 5→8 faixas pelas razões do
   `age_structure_8bands_2026.json` (preserva o total de cada faixa antiga), gênero pelas
   razões do mesmo arquivo, `employed` rateado por nível (proporcional às pessoas em idade
   ativa da célula), `savings` por estrato × fração de pessoas da célula, `edu_years =
   -1,0` (**no_data**, §acima), EMAs = 0 (nada inventado para trás). **Resíduo na célula
   mais populosa** para a soma bater exata. Cidade sem demografia: coortes vazias,
   `ready = false` (perfil paramétrico legado, igual a hoje).
2. **v46 → v47** (só se R5c/R5d entrarem em rodadas separadas): `tfr_by_year`/`cdr_by_year`
   são **definições** (não estado) e viajam em `definitions`, como `crop_plans` (D-098);
   `edu_years` por célula entra como **campo aditivo** com default `-1,0` = no_data.
3. `stratum_debt` **continua gravado como `0,0`** no v46 (é chave do v45 — removê-la não
   seria aditivo, N6); o campo morto é **lido e descartado** pelo núcleo. A remoção da chave
   do save e do status acontece **junto da tela**, fora do R5, com bump próprio.
4. **Round-trip bit-exato obrigatório** (`economy_save_load_roundtrip_test`) e o
   `test_save_v45.cpp` mantido (o v45 continua carregando); teste dedicado para
   `ready = false`, para `edu_years = -1,0` e para layout inválido (erro esperado).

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
| `cohorts_ready` (por cidade) | **nova** | §3.2.1 — distingue "sem demografia" de "população 0" |
| `edu_years_source` (`"barro_lee"` / `"none"`) | **nova** | espelha a sentinela `-1,0` (§3.2) |
| `nation_urban_gap_definition` (p.p.) | **nova** | `U_n(0) − urban_share_WUP(2026)`; diagnóstico, nunca gate (§2.6) |
| `migration_capped` (contagem de meses) | **nova** | o teto fica observável (§2.6) |
| `tfr_modifier.{income,education,urban}` (número ou `"no_data"`) | **nova** | A6/N4 — o motivo da ausência é público (§2.3) |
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
  "maslow_elasticity": [null, null, null],
  "maslow_income_exponent": [null, null, null],
  "match_rate_month": null,
  "separation_rate_month": null,
  "study_premium_threshold": 1.10,
  "tfr_exponents": { "income": null, "education": null, "urban": null },
  "education_seed": "none"
}
```

- `maslow_elasticity` / `maslow_income_exponent` são **arrays de 3** (degraus 2, 3, 4) —
  a rev2 tinha escalares, que não expressam `e[k]`/`g[k]` (N9). O load valida
  `g[4] > g[3] > g[2] ≥ 0`; violação = `maslow` tratado como desligado + motivo.
- `study_premium_threshold = 1.10` é o limiar do prêmio consecutivo (P10/§2.4). Com
  `employment = false` o código mantém `kLaborStudyPremiumThreshold = 1,15` da base.
- `migration_horizon_months` **saiu**: o alvo é a variação da série, não um horizonte (§2.6).
- Lido em `edge/definitions_loader.cpp` (bloco `people`, como `prices`/`external`),
  guardado em `PeopleRework` (`sim/world_state.h`) e devolvido em `get_rework_params()`.
- **Compilado = OFF** (`PeopleRework{}`, todos os bool false), como `PricesRework`. Um
  mundo sem definitions continua com a regra de hoje, **bit a bit**.
- Os campos numéricos `null` são **calibrados na fase e promovidos para o `rework.json`
  com o valor medido** — não recebem default inventado no plano. `cushion_months = 6.0` é
  **declarado** (normativo item 2, **`R5-D7`**) e vale para a **cesta completa** nos **dois**
  usos do colchão (§2.2); o horizonte de migração **não existe mais** (§2.6). Pela **`R5-D13`**,
  `tfr_exponents` continua `null` no fechamento (R5g entrega TFR = WPP).
- `education_seed`: `"none"` (perfil paramétrico legado) | `"barro_lee"` (dado). Só
  `"barro_lee"` liga o R5e; a ausência do arquivo com `"barro_lee"` é **erro de config**
  declarado no status, e o núcleo cai no legado. **D1 autorizado (`R5-D5`)**: a flag passa a
  `"barro_lee"` quando o arquivo do pipeline existir.
- Combinações inválidas (**N10**): `maslow`, `tfr`, `employment` e `education` exigem
  `cohorts = true` (orçamento, `female`, emprego e escolaridade são por célula). Inválida →
  flag tratada como desligada + motivo em `people.config_note`, como no R4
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
| **R5a — coortes 8×5×2** | §2.1, `cohorts = true` | = ON do R5.0 | **A** + **C** + **C2** (H1) |
| **R5b — Maslow + colchão 6 meses (cesta completa) + dívida morta** | §2.2, `maslow = true` | = ON do R5a | A + **B** (comida **e** negócios do 2º uso do colchão, `R5-D7`) |
| **R5c — TFR + modificadores + e0 derivada** | §2.3, `tfr = true` | = ON do R5b | A + **D** |
| **R5d — emprego persistente + hibernação + prêmio** | §2.4, `employment = true` | = ON do R5c | A + **E** (D3 autorizado: a faixa do gate é medida, não escolhida depois) |
| **R5e — escolaridade Barro-Lee** | §2.5, `education = true`, `education_seed = "barro_lee"` | = ON do R5d | A + **F** (pré-requisito **D1** — autorizado 01/12, dono = pipeline de dados) |
| **R5f — migração por urbanização** | §2.6, `migration = true` | = ON do R5e | A + **G** (pré-requisito **D2** — autorizado para as 179, base 2026) |
| **R5g — flip do default** | `rework.json`: `people.cohorts/maslow/tfr/employment/education/migration = true`; re-pina **10/90/365**; `GAME_STATE.md` | = ON do R5f | pins novos = R5f-ON; **combo (a)** `people.* = false` = base R4c2 (`4735e47f` em 365 d); **combo (b)** legado tudo-false = `362e6135…`/`3d0d148d…`/`711c1ff8…`; `-Tier pr` verde; **revisão do `qa-docs`/verificador independente** (contrato de save/status e dados) **antes do merge**; `-Tier nightly` pós-merge |

> **R5x (subemprego) saiu do escopo** (`R5-D4`): virou **fase própria pós-R5** (§2.7), sem
> rodada, flag ou gate. O R5 tem **7 rodadas** — R5.0 e R5a…R5g —, e o custo do §4.4 já
> reflete isso.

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

**B. Comida e serviços (R5b) — identidades que existem (A7/N2).**

- **No agregado do pool** (os dois são acumuladores do pool, não da célula):
  `maslow_spend[0] == food_spend` e `maslow_spend[1] == Σ_s stratum_rent_bill[s]` (≤ 1e-6
  rel): **o mesmo número**, não uma reclassificação.
- **Mapeamento das duas visões** (≤ 1e-6, no agregado): `maslow_spend[2] == level_spend[0] −
  food_spend`, `maslow_spend[3] == level_spend[1]`, `maslow_spend[4] == level_spend[2]` —
  `level_spend[0]` inclui a comida (`consumption.cpp:673-674`), por isso a subtração.
  **A rev2 pedia `Σ maslow_spend == Σ consumo` — impossível** (não existe esse agregado, e a
  sobra vai para a poupança); esse gate sai.
- **Orçamento:** `Σ_k maslow_spend[k] ≤ food + aluguel + R_cel` por célula (0 violações);
  nenhuma célula com gasto negativo; **partida dobrada** `Σ débitos == Σ créditos` (≤ 1e-9).
- **Engel**: a fração de comida cai do estrato 0 ao 4 em ≥ 90% das nações no dia 90 (e não
  sobe em nenhuma).
- Satisfação alimentar por nação **não pior** que o pin do horizonte (risco do colchão de
  6 meses, §5-R4); `service_revenue` agregada **não cai mais de 10%** vs o pin;
  **2º uso do colchão (`R5-D7`)**: `city_food_reserve` lê a **mesma** `cushion_months` sobre a
  **cesta completa** (não "dias de comida") e o gate publica **os dois efeitos** — comida e
  número de negócios abertos por demanda vs o pin (se aumentar, o motivo é medido e
  declarado; se a comida piorar, reprova).
- **O 45% morreu:** `service_base == Σ_cel maslow_spend[2]` (≤ 1e-6) **e** 0 leituras de
  `kServiceSpendShare` no caminho de `consumption`/`informality` com `maslow = true`.

**C. Coortes e memória (R5a).** `Σ células.people == população do pool` (≤ 1e-6 relativo);
`Σ células.savings == pool.savings`; projeções P4 idênticas às chaves antigas de status no
dia 0; `Σ células.female == female do pool`; nenhuma célula negativa em 365 d;
**`mem_static_mb ≤ 320,0`** (base 314,49; estimativa 318,58 = +4,10 MiB; margem ~1,4 MB
acima do ruído de 0,03 MB medido nas 3 rodadas de A0 — **não 400**, M7); **tamanho do save
≤ +12 MB (JSON) / ≤ +7 MB (base64)** sobre o snapshot do R5.0.

**C2. Envelhecimento de 8 faixas (H1, §2.1) — gate próprio.** A projeção `age_band[5]` do
mundo com 8 faixas fica a **≤ 1,0% relativo por faixa antiga** da trajetória do mesmo mundo
em 5 faixas, em 10/90/365 d; a **massa** de cada passagem de envelhecimento é conservada
**exatamente** (≤ 1e-12); a composição interna de 65+ (65-74/75+) é **publicada** como
diagnóstico. Se o desvio passar de 1,0%, o número é publicado e **a decisão já está tomada
(`R5-D15`): adota-se o refinamento `1/largura`** — não se "ajusta" o dado para bater nem se
volta ao `1/20`.

**D. Demografia (R5c).**

- **`k` por nação, por construção:** nascimentos do motor TFR do dia 0 == CBR do arquivo
  (erro relativo ≤ 1e-9) nas 179 nações com `k_tfr`; nações sem `k_tfr` seguem o caminho
  CBR legado e publicam `tfr_k_source: "none"`. `k_tfr` é **[1/ano]** (§2.3, N13) e é
  **congelado em 2026** — o CBR **futuro** é saída do modelo, não réplica (declarado).
- **Diagnóstico publicado** (não gateado): dispersão de `k` (min/p50/p95/max) **e** o erro
  que a constante mundial mediana produziria — **p50 6,49% / p95 17,54% / máx 44,32%**,
  com os piores casos nomeados (QAT, OMN, KWT, BHR, NPL, CAF). É a justificativa medida da
  escolha de `k` por nação.
  - **Errata datada (02/12/2026, QA do R5c):** esses três números são do **anexo A1 com
    ambos os sexos** e **não são comparáveis** ao `k` versionado (que usa o TFR de ambos os
    sexos sobre `W15-49`). A medição correta com a entrada do arquivo é **p50 3,55% /
    p95 11,59% / máx 16,57%** (piores ARE +16,6%, BLR −15,0%, RUS −14,2%). O número
    corrigido, a população usada e os piores casos estão em **`R5.md` §R5c-4**; o valor
    acima fica como registro histórico, não como gate.
- **`e0_modelo`** publicado por nação com a **diferença** para `LEx` do WPP (métrica, não
  gateada) — método declarado no §2.3.
- **População do mundo em 365 d** dentro de **±1,0%** do WPP Medium 2027 (banda declarada
  antes da medição, M10).
- **Modificadores:** OFF reproduz a série WPP por construção (≤ 1e-9); ON mantém o TFR de
  2100 dentro da banda declarada (±10% relativo ao WPP 2100).
- **Guardas de base (A6/N4 + n1):** a tabela de borda do §2.3 roda como teste unitário
  (**5 casos**: renda 0, `edu_years` 0, `edu_years` **−1,0** (sentinela `no_data`),
  `urban_share` 0, `urban_share` −1): todo fator **finito**, motivo `no_data` publicado e
  **0 NaN / 0 inf**. `edu_years = -1,0` devolve **fator 1,0** (nunca `ε`); `urban` ausente =
  fator 1,0.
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
- **A escola abre (A8/N3) — duas partes, com a aritmética explícita:**
  - **(a) dia 0, aritmética:** nos países do gate (BDI/NGA/ETH), o prêmio **consecutivo** do
    dia 0 é `1,15` (0→1) e `1,1304` (1→2) — ambos `> 1,10` por margem de **0,0304** —,
    enquanto o braço **A/B com o piso escalar** dá `1,00` nos dois degraus (o `1,15`
    **exato** de antes não passava em `> 1,15`, e `1,1304 < 1,15`; era o erro de N3).
  - **(b) 30 anos, comportamental:** `studying[0]+studying[1] > 0` e
    `education[1]+education[2]` sobem; o **A/B muda só o piso** (`T = 1,10` nos dois braços,
    mundo e dia iguais), então a diferença isola o fix.
  - O prêmio (`1,15`/`1,1304`/`1,30` no total) é **publicado como diagnóstico**, não gate.
  - As **três** ocorrências do piso são cobertas (alvo, clamp e branch "sem VA");
    gate de regressão: nenhuma cidade com `wage[level] < floor_lvl[level]`.
- Falências não piores que o pin do horizonte.

**F. Escolaridade (R5e).** `edu_years` semeado reproduz o arquivo **por faixa** (≤ 1e-9) e
as três frações de `education[3]` reproduzem o `share_level` **definido pela mesma regra**
(as bandas <8/8-12/>12, calculado e gravado pelo builder) **por faixa** (≤ 1e-9) — a rev2
comparava com um `share_level` que o builder não definia (N8); a comparação com o
`lu/lp/ls` do Barro-Lee vira **diagnóstico com banda declarada**, porque é outra medida.
`education[3]` mantém tipo/tamanho e soma = população em idade ativa; em 30 anos o
`edu_years` médio **sobe** em todos os grupos de renda; `education_seed = "none"` devolve
exatamente o perfil paramétrico de hoje (bit a bit); `education[3]` derivado bate com a
matriz de nível que o R5d usa (`stratum_education_mix`, P11) na agregação por faixa.

**G. Migração (R5f) — acompanhar a trajetória, sem teleporte (A5/N1).** Para as **10
nações-âncora**, com `D_n = WUP_n(2027) − WUP_n(2026)` (variação anual da série, D2):

- **mês 1 sem teleporte:** `F_n(1) ≤ 1,05 · D_n · P_n / 12` (o passo da série +5% de folga);
  um fluxo de "gap acumulado" reprova aqui — é o gate que pega o erro da rev2.
- **365 d acompanha:** `0,5 · D_n ≤ U_n(365) − U_n(0) ≤ 1,25 · D_n` (o piso de 50% tolera a
  restrição de vaga de moradia; o teto de 125% pega ultrapassagem).
- **teto observável:** `migration_capped = 0` em ≥ 90% dos meses nas 10 âncoras (se o
  `kMigrationMonthlyMax` morder, o mês é publicado e conta); `F_n ≤ kMigrationMonthlyMax ·
  rural_pop_n` sempre.
- **sem volta:** `F_n = 0` quando `D_n ≤ 0` (não há migração de volta no modelo).
- `Σ pessoas` conservada entre pools (≤ 1e-6); nenhum pool com população < 0; nenhuma
  cidade "esvaziada" (perda > 50% em 365 d) sem `migration_anchor` explícito;
  `migration_month_rate`, `migration_unallocated` e `migration_capped` publicados;
  `nation_urban_gap_definition` publicado (diagnóstico); **as 169 nações sem âncora ficam
  bit-exact** contra o R5e-ON.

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
  horizonte (determinismo) → **0,42–0,46 h por sub-fase** no horizonte de 365 d.
- O R5 tem **7 rodadas** — R5.0 e R5a…R5g; **R5x saiu do escopo** (`R5-D4`):
  `7 × 2 × (765–830 s)` ≈ **3,0–3,2 h** nos 365 d, mais `7 × 2 × (271–295 s)` ≈ **1,1–1,2 h**
  nos 10/90 d ⇒ **~4,2 h de máquina** (a rev3 dizia ~5 h porque ainda contava o R5x; a rev2
  dizia "10–12 h", que não segue da própria tabela — N16).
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
| **R4** | **Colchão de 6 meses reabre o bug F3** (conforto drenando a poupança que importa comida; EGY/SAH) | `kFoodReserveDays = 3650` foi criado exatamente para isso (`sim_constants.h:485-491`) | o Maslow compra comida **antes** de conforto (ordem) + `kServiceFoodGuardDays` mantido; gate B reprova se a comida piorar **e** mede os negócios (2º uso); **decisão `R5-D7`: 6 meses de cesta completa** — se o gate reprovar, é **bloqueio de promoção com o número publicado**, não ajuste da constante |
| **R5** | **Dupla contagem do colchão** | bancos já protegem `protected_food_months = 6.0` (`rework.json`, R2) | teste de conservação: a soma dos dois colchões não excede a poupança; documentar no R5b |
| **R6** | **TFR sem número novo** | `k_tfr` derivado do CBR/TFR do próprio arquivo, **por nação** | gate D por **construção** (≤ 1e-9) + dispersão publicada; constante mundial descartada com o erro medido |
| **R7** | **Escolaridade sem dado** | não há Barro-Lee/UNESCO no repo (§6-D1) | `education_seed = "none"` mantém o legado; **D1 autorizado** (`R5-D5`, dono = pipeline de dados); sem o arquivo, legado bit a bit — não se inventa anos de estudo |
| **R8** | **Âncora de migração circular** | `urban_share` já vem do dado no dia 0 | ancorar na **variação** (WUP), não no nível (P6); **fluxo do mês 1 = passo da série** (gate G); **D2 autorizado** (`R5-D8`, 179 nações, base 2026) — sem o arquivo, R5f não roda |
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

**Lacunas que o R5 precisa fechar — pré-requisitos de dados (dono = pipeline de dados).**
D1, D2, D3 e D6 estão **autorizados** desde 01/12 (§0.1); autorização de fonte ≠ número pronto:
a coluna "Sem ela" descreve o caminho legado que vale até o arquivo existir.

| ID | Dado | Fonte proposta | Colunas exatas | Sem ela |
| --- | --- | --- | --- | --- |
| **D1** | Escolaridade real por faixa etária | **Barro-Lee 2013 v2.2** + **UNESCO UIS**; **ano 2010** (v2.2 cobre 1950-2010) | Barro-Lee: `WBcode, year, agegrp, yr_sch, yr_sch_pri, yr_sch_sec, yr_sch_ter, lu, lp, ls`; UIS: `GEOUNIT, YEAR, AGE_GROUP, LEVEL, OBS_VALUE` | **AUTORIZADO 01/12 (`R5-D5`)** — pré-requisito do R5e; sem o arquivo, `education_seed = "none"` (legado) |
| **D2** | Urbanização projetada (trajetória) | **UN WUP 2024** para as **179** nações, **inclusive as 10**, **com 2026 como ano-base** do `ΔWUP` | `ISO3, year (2026..2050), urban_share` | **AUTORIZADO 01/12 (`R5-D8`)** — 179 nações, base 2026; sem o arquivo, R5f não roda (extrapolar seria número inventado) |
| **D3** | Desemprego observado por país + **classificação de renda** | **ILOSTAT** `SDG_0852_SEX_AGE_RT_A` / `UNE_DEAP_SEX_AGE_RT_A` + **World Bank country classification FY2026** | ILOSTAT: `ref_area, time, classif1 (sex/age), obs_value`; WB: `Economy, Code, Income group` | **AUTORIZADO 01/12 (`R5-D4`)** — a faixa do gate E é medida, não escolhida depois da medição (sem circularidade) |
| **D4** | Distribuição política | **não há fonte no repo** | — | **ausência declarada** (distribuição vazia), nunca inventada; **aceite do dono (`R5-D12`)** — Pew na fase política |
| **D5** | Expectativa de vida (validação) | WPP 2024 `LEx` (já no arquivo de indicadores) | `ISO3_code, Time, LEx` | `e0` sai só do modelo, sem comparação |
| **D6** | Mortes por faixa (opcional no plano, **autorizado em 01/12**) | `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz` | `ISO3_code, Time, AgeGrp, Deaths` | **AUTORIZADO (`R5-D10`)** — gradiente 65-74/75+ e `e0` por tábua; a duplicação de peso fica como fallback de nação ausente (H1) |
| **D7** | Estrutura 8 faixas + sexo + `k_tfr` | derivado dos **mesmos** CSV pinados (P1) | `bands8.age_0_14…age_75_plus`, `female_frac`, `w15_49_frac`, `φ_45_49`, `k_tfr` | `cohorts_ready = false` em todo mundo (legado) |

## 7. Esforço (engenheiro-dia, sem QA)

| Sub-fase | Esforço | Observação |
| --- | --- | --- |
| R5.0 instrumentação + pin da base (10/90/365) | 2 | status + export + 3 medições |
| R5a coortes + builder 8 faixas (D7) | 4 + **1 de dados** | estrutura, invariantes, migração v45→v46 |
| R5b Maslow + colchão + dívida | 3 | eixo de 5 degraus + orçamento elástico |
| R5c TFR + modificadores + e0 | 3 | + 1 dia de builder (série WPP) |
| R5d emprego persistente + hibernação + prêmio + `unemployment_rate` | 3 | pêndulo, alocação nível→célula, fix do piso |
| R5e escolaridade | 3 + **2 de dados** | pré-requisito D1 (autorizado, dono = pipeline) |
| R5f migração (2 camadas) | 3 + **1 de dados** | pré-requisito D2 (autorizado, 179 nações) |
| R5g flip + GAME_STATE | 1 | re-pin |
| **Total** | **~22 + 5 de dados** | sem contar as **~4,2 h** de máquina (§4.4; R5x fora do escopo) |

**Pré-requisitos de dados autorizados em 01/12** (`R5-D4/D5/D8/D10`): **D3** (ILOSTAT +
classificação de renda) entra no **R5d**; **D1** no **R5e**; **D2** no **R5f**; **D6** no
**R5c**. Dono de todos: **pipeline de dados** (§6). Os dias de **D3 e D6 não são estimados
aqui** — ficam **declarados como ausência** (regra de ouro) e são medidos no arranque de cada
fase; D1 (2 d) e D2 (1 d) já estão na coluna de dados.

## 8. Perguntas ao dono — **nenhuma aberta**

**Nenhuma pergunta aberta — Q1-Q15 respondidas (§0.1).** O dono respondeu as 15 em 01/12/2026;
cada resposta virou `R5-D1`…`R5-D15`, com o efeito registrado no plano. Nada aqui depende de
decisão: o que resta é **execução** (§4.3) e **medição** (gates). Achado novo de execução volta
ao dono como **achado**, não como pergunta em aberto.

| Pergunta | Resposta (01/12) | Decisão |
| --- | --- | --- |
| **Q1** — escala 16,7% (a parte de política da Q1 é a Q12) | Escala = `sim_population ÷ population` = **16,68%**; as outras medidas viram **métricas rotuladas** | R5-D1 |
| **Q2** — 40 células ou agregado no estrato | **40 células** (8×5), coorte cheia para consumo e trabalho, layout **P2 64 B** | R5-D2 |
| **Q3** — gênero como dimensão plena | **Não**: só o split demográfico; dimensão plena descartada (promoção futura por migração de save) | R5-D3 |
| **Q4** — subemprego (R5x) e D3 | **Fase própria pós-R5** (R5x removida do escopo); **D3 autorizado já** | R5-D4 |
| **Q5** — escolaridade / D1 | **D1 autorizado**; semente **2010**; `education[3]` = **<8 / 8-12 / >12** | R5-D5 |
| **Q6** — moradia elástica | **Não**: obrigação reservada como hoje; degrau elástico/despejo no **R7** | R5-D6 |
| **Q7** — colchão | **6 meses de cesta completa**, com **queda conjunta** da constante de abertura de negócio; gate B mede ambos | R5-D7 |
| **Q8** — migração | Âncora na **variação** do WUP sobre `U_n(0)`; numerador `sim_population`; **D2 autorizado** (179, base 2026); **pro rata aceito** | R5-D8 |
| **Q9** — `k` do TFR | **Por nação** confirmado | R5-D9 |
| **Q10** — mortes por idade | **D6 autorizado** (gradiente 65-74/75+ e `e0` por tábua) | R5-D10 |
| **Q11** — prêmio salarial | **Política declarada** com piso por nível (provisório; alavanca na fase política) | R5-D11 |
| **Q12** — cultura/religião/política | **Vazio declarado** nesta fase; Pew na fase política | R5-D12 |
| **Q13** — modificadores de fecundidade | **DEFAULT OFF** no fechamento: R5g entrega **TFR = WPP**; ON calibrado fica para laboratório | R5-D13 |
| **Q14** — limiar do prêmio | **1,10**, comparação **estrita** | R5-D14 |
| **Q15** — envelhecimento 8 faixas | **1/largura**, com o **gate C2 (±1%)** decidindo: refinamento adotado se o legado desviar | R5-D15 |

**Histórico — as perguntas como foram feitas na rev3** (registro do que foi perguntado; não é
texto normativo — o que vale é o §0.1). As **8 originais** seguem numeradas; cada uma foi
atualizada pelo que as revs corrigiram, e a coluna "mudou?" diz o que mudou. **Q9–Q12** fecharam
as decisões que o 1º QA mostrou escondidas como default; **Q13–Q15** são da rev3 (P9, o limiar
do prêmio e a hipótese H1).

| ID | Pergunta | Por que é decisão dele | Mudou na rev3? |
| --- | --- | --- | --- |
| **Q1** | **"Escala 16,7%" e escopo da norma** — a que a escala se prende: à soma do `cities.json` de `sim_population ÷ population` (**1.368.443.017 ÷ 8.203.501.062 = 16,68%**), à de `urban_population ÷ population` (**2.179.717.167 ÷ 8.203.501.062 = 26,57%**), ao bloco `simulation_population` do estado (**2.105.914.306**, D-085 — **outra medida**), à escala da cesta ou a outra coisa? **E**: a norma pede cultura/religião/**política** semeadas; o plano declara **política vazia** (sem fonte no repo). Aceita vazio declarado ou quer a fonte Pew nesta fase? | Nomear o que fica mantido é o que o teste trava; e política vazia é decisão de produto. | **SIM** — os números passam a ser os **medidos no JSON nesta rev3** (16,68% / 26,57%), com o 2,105 bi rotulado como outra medida (N14). |
| **Q2** | **Consumo por coorte (8×5 = 40 células) ou agregado no estrato (5)?** A proposta é 8×5 para trabalho e consumo, com 4,10 MiB (+1,30%) e save +360 números/pool. | É o trade-off fidelidade × custo do R5 inteiro; agora com o layout fechado. | Não. |
| **Q3** | **Gênero como dimensão plena** do estado (2× memória/save) ou só split demográfico (`people`/`female`)? | Muda memória (**4,10 → 8,19 MiB**) e save (**360 → 720 números/pool**). Sem mecanismo de gênero em salário/cesta, a dimensão plena só serve à demografia. | Não. |
| **Q4** | **Subemprego (spec §4, aprovado 26/11)**: sai como **R5x** (sub-fase opcional do R5) ou **fase própria**? E: **autoriza D3/ILOSTAT + classificação de renda** agora (para a faixa do gate E ser uma medida, não uma banda escolhida depois)? | O subemprego está fora da lista do §12-R5; sem D3 a calibração do desemprego é circular. | Não. |
| **Q5** | **Escolaridade**: autoriza o pipeline **Barro-Lee/UNESCO** (D1) agora, ou o R5e fica para depois com `education_seed = "none"`? **E**: aceita `education[3]` redefinido como `<8 / 8-12 / >12` anos derivados de `edu_years`, com o ano semeado **2010** (último observado da v2.2)? | Sem o dado, "escolaridade real" não existe; a redefinição de `education[3]` muda o sentido de uma chave usada por testes. | **SIM** — deixou de ser bloqueio do R5d: o emprego usa a matriz que já existe (P11/N5); só a **semente** depende de D1. |
| **Q6** | **Moradia como degrau de Maslow**: o aluguel continua **obrigação reservada** (como hoje, `consumption.cpp:634-647`) ou vira degrau **elástico** (quem não paga é despejado)? | Muda o mercado de moradia (R4/city_gov) e o significado de "não pagar aluguel". | Não. |
| **Q7** | **Colchão de 6 meses** = 6 meses de **cesta alimentar** ou de **cesta completa**? **E**: a mesma constante governa a **abertura de negócio** (`services.cpp:145`); aceita que os dois caiam juntos para 6 meses (o gate B mede comida e negócios)? | Se for cesta completa, o colchão efetivo é maior e o risco do bug F3 diminui; o 2º uso não estava declarado. | Não. |
| **Q8** | **Migração**: a âncora é a **variação** da trajetória WUP aplicada ao nível do próprio mundo (P6) — o modelo **nunca** persegue o nível do WUP, e o gap de definição (19-66 p.p.) fica só como diagnóstico. Aceita? **E**: o numerador de "urbano" continua `sim_population` (16,68%) ou passa a `urban_population` (26,57%)? **E**: vale investir na série para as **179** nações (D2, com **2026 como base**), sem a qual o R5f fica bloqueado? O rateio regional pro rata do estoque rural é aceitável? | Muda o alcance do item e o custo de dados; a escolha do numerador muda a medida (e o gap), e a decisão da rev3 é de desenho. | **SIM** — a âncora virou **variação** (o nível dava teleporte, N1); o horizonte de 180 meses saiu; entram as duas opções de numerador. |
| **Q9** | **`k` do TFR**: a rev2 **já decidiu** `k` **por nação** (dado) e descartou a constante mundial com o erro medido (p50 6,49% / p95 17,54%). Confirma — ou quer a constante mundial aceitando que o CBR do dia 0 não seja reproduzido por nação? | Muda a fidelidade do dia 0 e o gate D; a decisão é de desenho, não de dado. | Não (só a unidade: `k_tfr` é [1/ano], N13). |
| **Q10** | **Mortes por idade**: os 8 pesos saem por **duplicação do peso** (sem dado novo, massa preservada — anexo A2) e o `e0` por tábua abreviada do modelo. Autoriza buscar **D6** (WPP mortes por idade) para o gradiente 65-74/75+ e um `e0` melhor, ou fica a duplicação? | Sem D6 não há gradiente dentro de 65+; buscar ou não é custo de dados. | **SIM** — "duplicação de peso", não "de taxa"; a massa agora é demonstrada (A2). |
| **Q11** | **Prêmio salarial**: o fix é **piso por nível** (escalado pela razão do próprio modelo) e o limiar do prêmio consecutivo cai para **1,10** (§Q14). Aceita o prêmio como **política declarada** nesses países, ou quer que ele **emerja** do mercado (e aí o piso não vale para os níveis superiores — com o risco de a escola continuar fechada)? | É escolha de política salarial; o gate atual não distingue "prêmio construído" de "prêmio emergente". | **SIM** — a aritmética (`1,15` exato e `1,1304`) mostrou que a rev2 não abria a escola (N3); o limiar virou pergunta própria (Q14). |
| **Q12** | **Política como distribuição**: vazio declarado nesta fase (aceite) ou fonte **Pew** agora? Se Pew, qual recorte (religião × política por país) e quem é o dono do pipeline? | A norma pede distribuição semeada; vazio é decisão de produto, não ausência técnica. | **NOVA** (era a decisão escondida de M14; a Q1 também toca nela — se o dono responder aqui, a Q1 fica só com a escala). |
| **Q13** | **Modificadores de fecundidade vivos ou OFF (P9)?** A rev2/rev3 entregam o cenário neutro com `tfr_exponents = null` ⇒ **TFR = WPP puro**, para não contar a transição duas vezes (o WPP já embute renda/educação/urbanização). O **normativo item 3** pede "cenário NEUTRO com **modificadores vivos**". Qual vale: (a) default **OFF** e o R5g entrega TFR = WPP (declarado), ou (b) default **ON** com expoentes calibrados no laboratório e o custo de dupla contagem residual absorvido no ajuste? | Muda o que o R5g **entrega** e o gate D (OFF = réplica; ON = banda de 2100). A decisão estava escondida em §0.3. | **NOVA** (regressão N11). |
| **Q14** | **Limiar do prêmio salarial: `1,15` → `1,10`, com comparação estrita `>`?** O código lê o prêmio **consecutivo** (`labor.cpp:365-367`) e o limiar atual `1,15` é **exatamente** o passo `ratio[1]/ratio[0]`, então com piso dominante o prêmio é `1,15` **e não passa** (`premium <= T` ⇒ `continue`); o segundo degrau dá `1,1304`, também abaixo. `1,10` admite os dois (margem 0,0304) e mantém a exigência de um prêmio real; a igualdade `premium == T` deixa de existir por construção. Aceita `1,10` estrito, ou prefere mudar `kLaborWageRatio` (p. ex. degraus de 1,16) e manter o limiar em 1,15? | O limiar é uma escolha econômica (quanta diferença salarial "paga" estudar) e muda a matrícula em todos os países, não só nos pobres. | **NOVA** (a aritmética de N3). |
| **Q15** | **Envelhecimento de 8 faixas (H1):** o array `kAgeAgingAnnual8` segue a regra `1/largura`, que **não** é a duplicação do legado (`1/15, 1/10, 1/20, 1/20`): o par 65-74→75+ é novo e as metades de 25-44/45-64 trocam `1/20` por `1/10`. O gate C2 mede a projeção de 5 faixas contra o mesmo mundo em 5 faixas com banda de **±1,0%**. Se o desvio passar disso, adotar o refinamento (o legado superestima a saída quando a densidade cai com a idade) ou manter o `1/20` legado? | A escolha muda a trajetória etária de longo prazo (e o `e0`) e não há dado de mortes por idade sem D6 para fechar o gradiente interno. | **NOVA** (regressão do A.5/K1 do re-QA). |

**Decisões que deixaram de ser pergunta (resolvidas por dado ou por desenho):**

| Antes | Resolução |
| --- | --- |
| `k` global × por nação | **Resolvido**: `k` por nação (P7) + diagnóstico do erro da mediana. **Confirmado: `R5-D9`.** |
| Estrutura de 40 × 80 células | **Resolvido**: 40 células (P2); alternativas descartadas em §3.1. |
| Gate A com `≤ 3` falências | **Resolvido**: pin do horizonte (§4.2/§4.3-A). |
| Item 3 do R5d (folha da fazenda) | **Resolvido**: no-op removido (A3). |
| Prêmio medido "contra o piso do destino" | **Resolvido**: removido (não operacional). |
| Migração com alvo no **nível** do WUP | **Resolvido**: alvo é a **variação** sobre `U_n(0)`; o nível daria teleporte (A5/N1). **Confirmado: `R5-D8`.** |
| Horizonte de migração de 180 meses | **Resolvido**: sai do schema; o passo é o da série (§2.6). |
| Três definições de `maslow_spend` | **Resolvido**: uma — dinheiro gasto, registrado na mesma compra (A7/N2). |
| `maslow_elasticity`/`income_exponent` escalares | **Resolvido**: arrays de 3 (N9). |
| R5d dependente de `edu_years`/D1 | **Resolvido**: usa `stratum_education_mix`, que já é estado (P11/N5). |
| `edu_years = null` no save | **Resolvido**: sentinela `-1,0` = no_data (N12). |
| v46 "aditivo" removendo chaves gravadas | **Resolvido**: só `cohorts` é nova; nada do v45 deixa de ser gravado (N6). |
| `cohorts_ready` sem casa | **Resolvido**: campo do bloco + status (N7). |
| **Q1-Q15 (todas as perguntas)** | **Fechadas pelo dono em 01/12** — `R5-D1`…`R5-D15` (§0.1). Não há pergunta em aberto. |

## 9. Referências

- Normativo: `REWORK_spec_mestre.md` §12 (R5), §1.1, §4, §7 — **não anexado ao repo**;
  transcrito no §0 (sem fonte verificável, declarado).
- QA da rev1: `G:/opengs_tmp/qa_r5_plano.md` (01/12/2026) — 1 CRÍTICO, 8 ALTO, 22 MÉDIO,
  8 BAIXO; mapa achado→correção no §0.4 (bloco "rev2").
- **Re-QA da rev2 (ADENDO, mesma data, rev2 = `b68c74ba`):** A4/A5/A6/A7/A8 parciais +
  N1-N16, com os artefatos de apoio `G:/opengs_tmp/qa_urban_gap.ps1`,
  `qa_urban_flow.ps1` e `qa_k_tfr_check.ps1`; mapa achado→correção no §0.4 (bloco "rev3").
- **Decisões do dono (01/12/2026):** §0.1 (`R5-D1`…`R5-D15`) — fecha Q1-Q15; §8 sem pergunta
  aberta. Fonte: mensagem do dono de 01/12, transcrita por decisão (sem artefato de arquivo).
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

## Anexo — aritmética reproduzível (rev3; números preservados na rev4)

### A1. TFR: unidade, dispersão de `k_tfr` e erro da constante mundial

```
k_tfr = (cbr/1000) / (tfr · w15_49)      w15_49 = W15-49 / P
dimensão: [1/ano] = [1/ano]/([nasc/mulher]·[mulheres/pessoa]) · 1  ✔
```

Sobre `data/definitions/population/age_structure_2026.json`, 179 nações; `W15-49` aproximado
por `b(15-24) + b(25-44) + 0,25·b(45-64)` (a idade simples não está versionada; a
aproximação muda `k` em ~1%, não a dispersão):

```
n=179; k_tfr min 0,00826 | p50 0,01484 | max 0,01800        (spread 2,18×)
erro |k_tfr/k_med − 1|: p50 6,49% | p95 17,54% | max 44,32%
piores: QAT −44,3% | OMN −29,0% | KWT −27,8% | BHR −27,6% | NPL +21,3% | CAF +19,7%
```

**Nascimentos (unidade):** `births_mês = k_tfr · TFR · W15-49 / 12` com
`k_tfr = CBR/1000 · P / (TFR · W15-49)` ⇒ `births_mês = CBR/1000 · P / 12` — igual ao
caminho de hoje **no dia 0**. `k_tfr` é congelado em 2026; o CBR futuro é saída do modelo.

### A2. Massa `Σ w·pop` preservada — demonstração (não afirmação)

Seja a faixa antiga `j` com população `p_j`, peso `w_j` e as duas metades `j1`, `j2` com
pesos `w_{j1} = w_{j2} = w_j`. Por **P4**, a população de 5 faixas é *calculada a partir* das
8, logo `p_{j1} + p_{j2} = p_j` em toda passagem (não há dois estados em paralelo). Então:

```
Σ_i w_i·p_i = Σ_j ( w_{j1}·p_{j1} + w_{j2}·p_{j2} )
            = Σ_j w_j·( p_{j1} + p_{j2} ) = Σ_j w_j·p_j
```

E a fração por faixa antiga: `w_j·p_j / Σ_i w_i·p_i` é a mesma dos pesos de 5 faixas ⇒
`shape_total` e a repartição por faixa antiga são **idênticas**. Como `mortality_month`
normaliza por `shape_total` (`informality.cpp:464-475`), a morte **total** não depende dos
pesos: eles só repartem. **Conclusão:** a morte total (e o CDR) não muda por causa da
duplicação; a repartição **por faixa antiga** é idêntica e a repartição **dentro** do par é
proporcional à população de cada metade (os dois pesos são iguais) — por isso o dia 0 não
se move. O que muda é só a **resolução** interna, que fica mais fina.

### A3. Envelhecimento de 8 faixas — por que não é identidade (H1)

Com a regra `1/largura`, o fluxo de saída de cada faixa é `N/width`. Para o grupo antigo
25-44 (largura 20) o legado usa `r = 1/20` sobre o grupo inteiro; em 8 faixas, só a metade
35-44 sai para 45-54, a `1/10`:

```
legado:  out(25-44 → 45-64) = N(25-44)/20
8 faixas: out(35-44 → 45-54) = N(35-44)/10
iguais ⇔ N(35-44) = N(25-44)/2      (densidade uniforme na faixa)
```

Idem para 45-64 → 65+ (`N(55-64)` vs `N(45-64)/2`). Como a densidade real **cai** com a
idade, o legado **superestima** a saída e o modelo de 8 faixas envelhece um pouco mais
devagar no transiente. É refinamento, não duplicação — logo vira **H1** com gate próprio
(C2: ±1,0% por faixa antiga em 10/90/365 d; massa exata ≤ 1e-12) e a decisão **já está
tomada** (`R5-D15`): adota-se o refinamento se o gate estourar, com o desvio publicado. O par
65-74→75+ é **novo** (65+ era aberta) e só afeta a composição interna, publicada como
diagnóstico (e, com D6, vinda do dado).

### A4. Migração: por que a variação não dá teleporte

```
alvo_n(t) = U_n(0) + (WUP_n(t) − WUP_n(2026))
F_n(t)    = max(0, alvo_n(t+1m) − U_n(t)) · P_n / 1 mês
```

- No mês 1, `alvo − U_n(0) = ΔWUP(1 mês) = ΔU_anual/12` ⇒ `F_n = ΔU·P_n/12` — **o passo da
  série**, não o gap acumulado.
- Na rev2, `F_n = (WUP_n − U_n(0))·P_n/180` com gap de **19-66 p.p.** dava, medido:
  ETH ~143 mil/mês, BRA ~652 mil/mês, IND ~2,4 M/mês, CHN ~3,5 M/mês (com o teto de 0,5%
  do rural já aplicado) — **teleporte**.
- Aritmética de referência (não é dado): para `ΔU = 0,2 p.p./ano`, IND = 0,002 ·
  1.463.865.525 / 12 = **243.978/mês**; o modelo atual move **~52/mês** (18.983,7 em 365 d).
- O piso/teto do gate G (0,5× e 1,25× do passo anual em 365 d) vem de: com vaga livre, o
  acompanhamento é integral (1,0×); a restrição de moradia pode cortar até metade; nada
  justifica passar de 1,25×, e passar disso é sinal de erro de medida.

### A5. Memória, save e razões urbanas

**Memória:** 40 células × 64 B = 2.560 B/pool; × 1.678 pools = 4.295.680 B = 4,097 MiB;
4,097 / 314,486 = **+1,30%**.

**Save:** 40 × 9 = 360 números/pool; 360 × 19 B = 6.840 B → × 1.678 = **11,5 MB** (JSON);
360 × 10,7 B = 3.852 B → × 1.678 = **6,5 MB** (base64); + 1 booleano (`ready`) por pool.

**Razões urbanas do dia 0** (medidas no `cities.json` nesta rev3):

```
Σ sim_population   = 1.368.443.017  / 8.203.501.062 = 16,68%
Σ urban_population = 2.179.717.167  / 8.203.501.062 = 26,57%
bloco simulation_population (D-085) = 2.105.914.306 → 25,67% (outra medida, não somável)
```

**Massa do Maslow (rateio preservado):** `Σ_cel R_cel = Σ_s needs_budget[s]` por construção,
porque `Σ_cel people_cel/people_s = 1` dentro de cada estrato — o orçamento do estrato é só
repartido, não criado nem perdido.

**Tamanho bruto (referência):** 360 × 8 B = 2.880 B/pool × 1.678 = **4,83 MB** em binário
puro — é o piso do custo; o save atual é JSON (19 B/número) e a alternativa base64
(10,7 B/número) é o que o gate permite para caber em +7 MB.

