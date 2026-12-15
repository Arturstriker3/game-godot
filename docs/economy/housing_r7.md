# R7 - Moradia: financiamento com rating, construcao recalibrada - desenho

**Estado:** DESENHO. Nada desta pagina esta implementado.

**Data:** 2026-12-14 **Base:** `main` 466601fc **Escopo da leva:** nucleo C++
(`gdextension/src/sim/`), `data/definitions/economy/` quando houver default
novo, status/API e testes. Sem UI, sem telas, sem i18n, sem `decisions.json`.

**Relacao com o resto:** fecha os itens de moradia do roadmap
(`docs/economy/rework/ROADMAP_status.md` secao 6 e fila acordada item 4:
"R7 - moradia. Hipoteca + rating A-CCC, construcao vs depreciacao, moradia
social por orcamento regional, housing_stress -> migracao, deficit/sem-teto").
O rating A-CCC por estrato foi reservado como bloco do R7 em
`docs/economy/rework/R2_plano.md` secao 72; o degrau elastico de moradia e o
despejo ficaram para o R7 por decisao `R5-D6` (`docs/economy/rework/R5_plano.md`);
o credito por perfis e o modulo unico decidido em
`docs/economy/seasonal_credit.md` secao 11.1.

**Convencao deste documento:** todo numero que nao sai de arquivo de dados ou
de medicao registrada e **default de jogo declarado**, com essa marca explicita
e o ponto de calibragem nomeado. Nenhum default aqui e dado observado. O texto
e ASCII por regra de documento deste repositorio. Dinheiro so em `Money`/ticks;
nada de RNG novo no nucleo.

---

## 0. Leitura rapida

1. O aluguel **ja existe e ja e dinheiro de verdade**: a fase de moradia
   transfere a obrigacao reservada (`housing::daily_rent_obligation`) da
   poupanca dos quintis para os donos; a fatia de familias vai para
   `city.rent_income_next` (`Money`) e cai nos estratos no fecho da renda; a de
   empresas vai para `city.firm_receive`; a da prefeitura para `CityGov.cash`;
   a manutencao para o setor de servicos (10% do aluguel). Tudo e soma-zero.
2. O **preco do imovel ja existe derivado do aluguel**
   (`price = rent * 12 / kUrbanCapRate`, cap rate 0.05). O que falta e liga-lo
   ao deficit e a renda de forma explicita, com teto anti-bolha, e usa-lo como
   garantia e gatilho de obra.
3. O **deficit habitacional e implicito**: `housing::popular_shortage`,
   `poor_shortage`, `vacancy`, `housing_stress` (0..1), a posse por estrato e o
   degrau 1 do Maslow (abrigo = aluguel reservado em `stratum_rent_bill`).
   Nao ha campo publicado de deficit nem de sem-teto. O R7.0 transforma esses
   sinais em metricas explicitas sem inventar censo.
4. A **construcao de moradia ja passa pela fila unica do secao 15**
   (`CONSTRUCTION_HOUSING`): materiais 15% do orcamento + mao de obra 85%,
   terra creditada a prefeitura, capacidade diaria do setor de construcao
   (`sector_workers[1] * kConstructionValuePerWorkerDay`, piso de 100
   trabalhadores) compartilhada com fabricas e obras de solo. Hoje a
   incorporadora e o pool de firmas da cidade (`city.firm_liquidity()`), a POP
   autoconstroi POPULAR e a prefeitura faz moradia social. Falta calibrar
   depreciacao x construcao e o gatilho por deficit.
5. O **modulo unico de credito** (decisao do dono, 12/12/2026, registrada em
   `seasonal_credit.md` secao 11.1) tem perfis: capacidade (secao 12 do
   `wholesale_payer.md`) e safra (secao 13 / `seasonal_credit.md`). O
   financiamento imobiliario entra como **perfil hipotecario desse mesmo
   modulo** - mesma tubulacao de `bank.loans`/`claims`, mesma amortizacao por
   fracao de renda, mesmo calote, mesmo capital ratio - nunca um modulo novo.
6. O tomador do modelo e o **estrato de renda (cidade, quintil)**, porque o
   nucleo e agregado por cidade/quintil e ja tem `Pop::stratum_savings`,
   `stratum_debt` (campo existe e esta zerado desde a B2), `stratum_tenure`,
   `stratum_rent_bill`, `stratum_net_income`, `informal_labor_share`. Nao se
   cria agente por domicilio.
7. O **rating A-CCC** e uma funcao pura, simples e determinista de quintil,
   renda relativa, formalidade, historico de pagamento e colchao de poupanca.
   Sem sorteio. O historico comeca declaradamente neutro ("sem historico").
8. A **hipoteca** tem entrada minima por rating (LTV maximo), prazo em dias de
   jogo (default 7300 d = 20 anos), amortizacao por fracao da renda do quintil
   (default 30%, guardado pelo teto de onus de aluguel de 40%) e calote com
   retomada do imovel pelo banco e revenda (REO) pelo preco de mercado, com
   leilao a desconto depois de um prazo.
9. A **construcao recalibrada** repoe parte da depreciacao (`kHousingReplacementShare`
   default 0.5 -> estoque liquido em torno de -0.5%/ano, dentro da faixa da
   spec de -0.5% a -1%/ano) e e puxada por deficit + preco; o setor de
   construcao existente e o limite fisico compartilhado. Incorporadoras seguem
   o pool de firmas; grupos F9 como construtoras ficam para depois (nao ha dado
   de setor "incorporadora" para inventar).
10. **Macro:** construcao civil usa os fluxos que ja existem (paga mao de obra
    ao setor de construcao, compra materiais do mercado local, paga terra a
    prefeitura); a moradia social entra como amortecedor contraciclico quando
    ha aperto e caixa. A hipoteca ocupa o balanco do banco com as MESMAS
    formulas de patrimonio e capital ratio (`equity()`/`capacity()`), disputa
    capital com o credito corporativo e nasce como M1 documentado em
    `bank_money_today`, com destruicao de deposito na amortizacao como nos
    claims existentes.
11. A entrega e em **cinco levas pequenas** (R7.0 a R7.4), cada uma atras de
    flag default OFF quando muda regra, com gate proprio (unit tests, 10 d OFF
    byte-igual, 10/90/365 d ON conforme o caso). Flip de default e decisao do
    dono depois da QA.
12. **Nao entra nesta leva:** bolha especulativa, credito de segunda casa,
    derivativos/securitizacao, mercado de aluguel individualizado, agente por
    domicilio, construtora nomeada, credito de construcao para incorporadora,
    UI/i18n. Fica anotado como futuro.

---

## 1. Inventario do que ja existe (ancoras)

| Pergunta | Onde esta no codigo/dado | O que ja faz | O que falta para o R7 |
| --- | --- | --- | --- |
| Quanto e como o aluguel e cobrado | `gdextension/src/sim/housing.cpp` (`phase_housing`, `daily_rent_obligation`); `housing.h` | Obrigacao diaria reservada em `income.cpp` depois da comida; debitada da poupanca dos quintis inquilinos; repartida por dono (familia/empresa/prefeitura) + 10% de manutencao (`kHousingMaintenanceShare`) para servicos, tudo `Money`/soma-zero | Degrau elastico de moradia (R5-D6) e ligacao com financiamento; sem mudar a prioridade comida > aluguel |
| Aluguel vira renda das familias | `housing.cpp`: `city.rent_income_next += parts[1]`; fecho da renda distribui por `stratum_capital_share` (`blocks/people/strata.cpp`; `sim_types.h` `Pop::stratum_rent`) | `rent_income_next` e `Money`; cai nos quintis pelo fecho (`split_household_savings`) | Quem compra a casa deixa de ser inquilino daquela unidade: fracao RENT -> OWN e owner FIRM -> HOUSEHOLD |
| Preco do imovel | `housing.cpp`: `house.price[tier] = house.rent[tier] * 12.0 / kUrbanCapRate`; `sim_constants.h` `kUrbanCapRate = 0.05` | Preco por cidade/tier derivado do aluguel mensal travado em `kHousingRentBurdenCap = 0.40` e piso de onus 0.15 | Cap rate efetivo por deficit com piso e teto de preco/renda (anti-bolha); usar como garantia |
| Estoque, depreciacao, deficit implicito | `housing.cpp` passos 1-3, 7-8; `sim_constants.h` `kUrbanDepreciationPerYear = 0.01`, `kHousingSlum*`, `kHousingRentBurdenCap = 0.40`, `kHousingFoodReserveDays = 30` | Deprecia 1%/ano do estoque e da condicao; demanda por padrao com filtragem para baixo; `poor_shortage`, `vacancy`, `housing_stress` | Metricas explicitas de deficit e abrigo (sem-teto proxy); estoque liquido calibrado; consumir `housing_stress` na migracao (fio solto registrado no ROADMAP) |
| Maslow abrigo | `gdextension/src/sim/blocks/consumption/maslow.cpp` (`maslow_spend[1]`, `stratum_rent_bill`); `docs/economy/rework/R5.md` (R5b) | Degrau 1 = obrigacao reservada de moradia (`R5-D6`), nao caixa pago; `maslow_level[5]` conta pessoas que alcancam cada degrau | Metrica por regiao de pessoas abaixo do abrigo quando Maslow ON; ausencia declarada quando OFF |
| Estoque e posse por estrato | `urban_types.h` (`CityHousing`: `units[DENSITY][TIER]`, `owner_share[OWNER]`, `tenure[TIER][OWN/RENT/INFORMAL]`, `rent[TIER]`, `price[TIER]`, `vacancy[TIER]`, `households_by_tier`); `sim_types.h` `Pop::stratum_tenure[5][3]` | 3 padroes (popular/medio/alto), 3 densidades, posse por dono e por estrato; dado real em `data/definitions/.../housing_city.json`, `urban_land.json` | Transacao de venda (FIRM -> HOUSEHOLD) e posse coerente nos dois vetores |
| Construcao de moradia | `housing.cpp` `start_project`/`apply_completed_project`, `start_social_housing`; `blocks/production/construction.cpp` `tick_construction`; `sim_types.h` `CONSTRUCTION_HOUSING`; `sim_constants.h` `kHousingBuildCostYears = 6`, `kHousingDeveloperMargin = 0.20`, `kHousingBuildDays = 90`, `kHousingBatchShare = 0.005`, `kHousingSelfBuildShare = 0.002`, `kHousingMaxProjects = 4` | Obra moradia na fila unica secao 15: materiais do mercado local, mao de obra ao setor de construcao, terra creditada a prefeitura, `reserved` em `Money`; incorporadora = pool de firmas; POP autoconstroi POPULAR; prefeitura faz social | Gatilho por deficit + preco com reposicao da depreciacao; escopo do incorporador para POPULAR quando faltar; moradia social contraciclica; calibrar estoque liquido |
| Setor de construcao | `blocks/production/construction.cpp` (`capacity[i] = max(kConstructionWorkerFloor, sector_workers[1]) * kConstructionValuePerWorkerDay`, `kConstructionValuePerWorkerDay = 20`); `blocks/people/labor_day.cpp` mistura educacional `{"construction", {0.65, 0.30, 0.05}}` | Capacidade diaria por cidade compartilhada por TODAS as obras da fila (ordem de inicio, obra sem capacidade pausa) | Publicar a fatia da moradia na capacidade; nao criar setor nem capacidade paralela |
| Prefeitura e orcamento de obras | `city_gov.h`; `urban_types.h` (`CityGov`, `CityGovProject.reserved` em `Money`; `kCityGovMaxProjects = 2`); `city_gov.cpp` fluxo mensal; `s19_integration_report.md` | Caixa `Money`; IPTU + taxas + repasse nacional; manutencao 45% do alvo; obras de solo e social pagas do caixa (`urban_land::start_project`/`housing::start_social_housing`); `CityGov.projects` ficou para ler saves escritos antes da integracao W2->W1/W3 | Moradia social como frente contraciclica dentro do fluxo mensal e do caixa existente (sem caixa novo) |
| Credito por perfis | `bank.h` (`Policy`, `offer_rate`, `capacity`, `lend`, `lend_city`, `credit_limit`); `blocks/money/bank_credit.cpp`; `blocks/money/bank_period.cpp` (juro, atraso, amortizacao, calote); `data/definitions/economy/bank_credit.json` (`enabled=true`, `spread=0.02`, `leverage_cap=1.0`, `default_days=30`, `repay_share=0.5`, `interest_arrears_days=90`); `docs/economy/seasonal_credit.md` secao 11; `docs/economy/wholesale_payer.md` secao 12 | Credito a grupos (`Group.debt`/`debt_claims`) e a cidade (`City::firm_debt`/`firm_debt_claims`); banco com `loans`/`arrears`/`deposits`/`capital`; capital ratio alvo (`capital_ratio_target` / `dividend_target_ratio`); falencia e resolucao C6 | Perfil hipotecario no MESMO modulo: elegibilidade/dimensionamento proprios, mesma contabilidade, mesma amortizacao por fracao, mesmo default/calote, mesmo capital ratio |
| Estratos (quintis) | `sim_types.h` `Pop::stratum_*[kIncomeStrata]`; `docs/economy/B2_strata.md`; `data/definitions/economy/inequality.json`; `strata_baseline.json` | 5 quintis por cidade com renda, poupanca `Money`, `stratum_debt` `Money` (zerado), patrimonio, posse e ciclo de vida; Gini/quintis observados 154/179 | Usar `stratum_debt` como passivo das familias; rating e tomador por quintil; nenhum campo novo de dinheiro fora de `Money` |
| Migracao | `docs/economy/B4_migration.md`; `ROADMAP_status.md` secao 6 | `housing_stress` e publicado por cidade (`housing.cpp`) e NAO tem consumidor na migracao (fio solto declarado) | Consumir `housing_stress` na escolha de destino (deterministico, sem RNG novo) |

---

## 2. Escopo, invariantes e principios

**Entra no R7:** (1) rating deterministico do tomador; (2) mercado imobiliario
minimo (deficit, preco ligado a aluguel e renda, venda de unidade); (3)
hipoteca como perfil do modulo unico de credito, com entrada, prazo, amortizacao
por fracao de renda, calote com retomada e revenda; (4) construcao recalibrada
contra depreciacao, puxada por deficit + preco, com o setor de construcao
existente e os construtores existentes; (5) metricas de deficit e abrigo;
(6) ligacao `housing_stress` -> migracao; (7) efeitos macro medidos no balanco
do banco e no ciclo da construcao.

**Fora:** ver secao 10.

**Invariantes rigidas (todas as levas):**

- **I1 Dinheiro conservado.** Todo fluxo e transferencia entre contas que ja
  entram em `money_total`/`money_total_ticks` (poupanca dos quintis, caixa de
  firmas/servicos, prefeitura, Tesouro, grupos, bancos, fundos reservados de
  obra). Credito cria M1 de forma deliberada e contabilizada (mesma semantica
  do `bank::lend`: `bank.loans`/`bank.deposits` sobem, `bank_money_today`/
  `bank_money_delta_total` registram) e a amortizacao de principal usa a mesma
  porta de pagamento dos claims existentes (`bank_period.cpp`): caixa -> queima
  de deposito ate o limite de `bank.deposits`. Nenhuma folha nova de dinheiro
  fica fora de `audit_money_ticks`/`money_total_ticks`.
- **I2 Dinheiro so em `Money`/ticks.** Campos monetarios novos (principal,
  juros vencidos, atraso, entrada, preco pago em caixa, renda de REO, contadores
  do perfil) sao `Money`; quantiza-se UMA vez por fluxo e move-se o MESMO valor
  para a contraparte (`port_to_money`/`split_largest_remainder`). Preco, aluguel,
  rating e avaliacao de imovel (nao-caixa) continuam `double`, como `price` hoje.
- **I3 Determinismo.** Zero RNG novo no nucleo. Ordem sempre por indice de
  cidade, indice de quintil, indice de tier e id de claim/obra (desempate
  lexicografico). O rating e funcao pura do estado do dia (com historico
  persistido e deterministico), nao sorteio. Teste de 1 e 8 threads identicos
  no que for paralelo; o perfil de moradia roda no laco serial de cidade como
  a fase de moradia de hoje.
- **I4 Modulo unico de credito.** O perfil hipotecario usa `bank.loans`/
  `bank.arrears`, `BankLoan`/claims, `offer_rate`, `capacity`, a mesma
  amortizacao por fracao e o mesmo `policy.default_days` como calote. Proibido
  criar banco, claim, amortizador ou contador de divida paralelo por setor.
- **I5 Balanco do banco inalterado na formula.** `equity(bank)` e `capacity(bank)`
  nao ganham caso especial para moradia. Hipoteca e ativo bancario como
  qualquer credito: consome capital/liquidez na mesma proporcao; calote entra
  em `writeoffs`/`defaults` e a resolucao continua C6.
- **I6 Agregacao honesta.** Tomador = (cidade, quintil). Nao se cria pessoa
  fisica, domicilio ou lista de compradores. Onde o dado nao existe (cidade
  sem dado urbano, Maslow OFF, setor sem dados) o status declara ausencia
  (`null`/0 explicado), nunca um numero inventado.
- **I7 Save aditivo.** O schema atual e v48 (`kSaveVersion`,
  `gdextension/src/sim/sim_constants.h`). Cada leva com estado persistido sobe
  a versao em 1 e migra save anterior com default seguro (sem divida nem
  hipoteca). Campos derivados (rating, metricas, status) nao vao ao save.
- **I8 Flags default OFF.** Toda regra nova nasce atras de flag em
  `rework.json`/`data/definitions/economy/` (nomes na secao 8). OFF reproduz o
  caminho atual bit a bit (hash de trajetoria identico). Flip so depois de
  gate e aceite do dono.
- **I9 Comida e moradia primeiro.** Nenhum pagamento de hipoteca ou
  amortizacao toca a reserva de comida nem a obrigacao de aluguel do inquilino
  atual. Ordem do orcamento da familia: comida > aluguel (se inquilino) >
  parcela da hipoteca (se proprietario financiado) > demais necessidades.

---

## 3. Rating de credito do tomador (R7.1)

**Tomador:** cada par (cidade, quintil s) com `pop.strata_ready` e populacao
positiva. O quintil tem `stratum_people[s]`; domicilios do quintil sao
derivados por proporcao de pessoas: `households_s = households * people_s /
sum(people)`. O rating e o mesmo para todos os domicilios do quintil - modelo
declarado, limite conhecido da agregacao B2.

**Entradas (todas ja existem, exceto o historico que nasce neutro):**

| Componente | Peso default | Fonte no estado | Normalizacao determinista |
| --- | ---: | --- | --- |
| Posicao no quintil | 0.25 | indice s (0..4) do vetor de quintis | `rank_s = s / 4` (0 no Q1, 1 no Q5) |
| Renda relativa | 0.25 | `stratum_net_income[s]` e renda por domicilio da cidade | `r = renda_domicilio_mensal_s / renda_domicilio_mensal_cidade`, `inc = clamp(r / 2, 0, 1)` |
| Formalidade | 0.20 | `informal_labor_share[s]` (B7) | `formal = clamp(1 - informal_labor_share[s], 0, 1)` |
| Historico de pagamento | 0.20 | `Pop::stratum_credit_history[s]` (novo, additive, `double` 0..1, semeado 0.5 = "sem historico") | EMA diaria de dias em dia com aluguel/hipoteca (`H = 90` dias: `h += (on_time - h) / 90`), so atualizada em dias com obrigacao; `history = 0.5` ate o primeiro pagamento |
| Colchao de poupanca | 0.10 | `stratum_savings[s]` contra 6 meses da cesta da familia (o mesmo colchao do R5-D7 quando Maslow ON; senao 6 x reserva de comida de 30 d) | `cushion = clamp(savings / alvo_colchao, 0, 1)` |

`score = 100 * (0.25*rank_s + 0.25*inc + 0.20*formal + 0.20*history + 0.10*cushion)`

**Classes (faixas declaradas):** `A >= 80`, `BBB >= 65`, `BB >= 50`,
`B >= 35`, `CCC < 35`.

- Funcao pura do estado do dia (com o historico persistido); nenhum estado
  adicional alem do historico, nenhum sorteio. A publicacao no status leva
  `rating`, `score` e os componentes.
- O historico e a unica memoria: atualizado no fechamento do dia da cidade a
  partir do que foi efetivamente pago (aluguel `stratum_rent_paid` contra a
  obrigacao reservada; parcela da hipoteca paga contra a devida). Sem
  obrigacao hoje, nao muda. Sem historico, fonte declarada `"none"` e valor
  neutro 0.5 (nao se finge historico de credito).
- Consequencia esperada e aceitavel: Q1/Q2 sao em geral B/CCC; Q5 e A/BBB.
  O gate mede a distribuicao de rating por quintil e a razao de recusa.
- Sem dependencia de UI: os nomes das classes ja sao contrato do spec R2/R7
  (`A` a `CCC`). Texto de jogo/i18n fica para a fase de UI.

---

## 4. Mercado imobiliario minimo (R7.2)

### 4.1 Metricas de deficit e abrigo (R7.0)

Derivadas por cidade, agregadas por nacao e regiao no status (nao vao ao save):

- `housing_deficit_units = max(0, households - stock_total)` (domicilios sem
  unidade; `households` e `stock_total` ja existem em `CityHousing`).
- `housing_deficit_by_tier[t] = max(0, demand[t] - supply[t])` apos a
  filtragem (a soma dos tiers = deficit popular final, como hoje em
  `popular_shortage_units`); `deficit_pct = deficit_units / max(1, households)`.
- `shelter_unmet_people`: quando Maslow ON, pessoas abaixo do degrau 1
  (`soma_s stratum_people[s] * (1 - alcance_abrigo_s)`, onde alcance do abrigo
  e o pagamento da obrigacao de moradia do estrato); quando Maslow OFF,
  ausencia declarada (`null`), sem proxy inventada.
- `housing_shelter_shortfall_units = max(0, demand[POPULAR] - supply[POPULAR])`
  (o mesmo `poor_shortage_units` da favela) e `informal_units` publicado ao
  lado, em campos separados (informal nao e sinonimo de sem-teto).
- `housing_price_to_income = price[tier] / renda_anual_domicilio` por tier.
  Com `rework.housing_market` ON, `price[tier]` aqui e o preco derivado da
  secao 4.2 (leitura), entao este agregado R7.0 muda de valor junto com o
  `price` publicado em `get_urban_city`; com OFF segue o legado.
- `housing_construction_share` = capacidade diaria de construcao usada por
  obras de moradia / capacidade total da cidade.

Ausencia: cidade sem dado urbano (`housing` vazio para o indice) nao publica
metrica (ou publica `null`), como a fase de moradia ja nao roda nesse caso.

### 4.2 Preco ligado ao aluguel, ao deficit e a renda

Ponto de partida: `price[tier] = rent[tier] * 12 / kUrbanCapRate` (0.05). O
aluguel ja reage ao deficit com passo limitado (`kHousingRentStepMax = 0.02`/
mes, elasticidade 0.50) e e ancorado na renda (`kHousingRentBurdenCap = 0.40`,
piso 0.15). O R7 acrescenta um cap rate efetivo que encurta com o deficit,
dentro de piso e teto, e um teto de preco/renda:

```
deficit_pct = clamp(deficit_units / max(1, households), 0, 1)
cap_rate_eff = max(kHousingCapRateFloor,
                   kUrbanCapRate / (1 + kHousingScarcityCapSlope * deficit_pct))
price[tier] = min(rent[tier] * 12 / cap_rate_eff,
                  kHousingPriceIncomeMax * renda_anual_domicilio_cidade)
```

Defaults declarados: `kHousingScarcityCapSlope = 0.5`,
`kHousingCapRateFloor = 0.03`, `kHousingPriceIncomeMax = 8.0` (teto
anti-bolha; com onus de aluguel no teto de 0.40 e cap rate 0.05 o preco/renda
ja seria 8.0; o teto impede que a escassez estique alem disso). Todos sao
ponto de calibragem no gate R7.2/R7.4; nenhum e dado observado. **Correcao
pos-sonda (R7.2):** com a flag ON o preco e' uma funcao DERIVADA DIARIA, nao
estado mensal: `price[tier]` e' calculado pela formula acima (aluguel, deficit
e renda correntes) no ponto unico de leitura/publicacao (`market_metrics` e
status), de modo que o teto 8x preco/renda vale desde o d1 tambem para cidades
que ainda nao fecharam o mes. O estado legado `house.price` (lido por fluxos
como `land_price` e patrimonio) continua em `rent*12/kUrbanCapRate` para nao
mover dinheiro: com ON a trajectory permanece identica ao OFF. O aluguel
segue mensal e OFF fica bit a bit no preco legado.

**Chaves de leitura com a flag ON (declarado):** as chaves novas
`cap_rate_effective` e `price_to_income` (por tier) sao publicadas nos tres
pontos de leitura da R7.0: cidade (`get_urban_city`), regiao
(`get_region_status`, media do polo urbano) e nacao (`nations[]` do
`get_status`, agregado ponderado pelo estoque do tier com o deficit_pct somado
para o cap rate; `aggregate_market_metrics`). OFF nao cria chave alguma; ON sem
dado urbano publica `null`. **ON tambem muda chaves de leitura JA existentes
que derivam de `price`:** o `price` (por tier) de `get_urban_city` e o agregado
R7.0 `housing_price_to_income` (cidade/regiao/nacao) passam a refletir o preco
derivado — e por isso o `status_sha256` ON difere do OFF. O estado legado
`house.price` dos fluxos continua `rent*12/kUrbanCapRate`; money_total,
trajectory e save ficam iguais ao OFF.

Ligacao explicita aluguel <-> preco: o aluguel continua sendo a renda do dono
e o preco e o valor de avaliacao/garantia/transacao; o investidor (incorporador
e comprador) compara `price[tier]` com `cost_unit * (1 + margem)`. Nao existe
expectativa de valorizacao, bolha nem segunda casa.

### 4.3 Venda de unidade e posse (R7.3, junto com a hipoteca)

- **Estoque a venda:** somente unidades com dono FIRM (incorporadora ou banco
  com REO da retomada). Unidades de familias e da prefeitura nao sao postas a
  venda nesta leva (sem despejo de dono pequeno).
- **Comprador:** (cidade, quintil s) com posse ALUGADA (`stratum_tenure[s][RENT]`);
  tier alvo por mapa declarado `kHousingTierOfQuintil = {POPULAR, POPULAR,
  MEDIO, ALTO, ALTO}` para os quintis 0..4 (aproximacao declarada, candidata a
  calibracao; o dado de posse por estrato da fonte e por 3 padroes, nao por
  quintil). Compra quando ha unidade FIRM no tier alvo e o pagamento cabe na
  regra da secao 5 (entrada + parcela <= fracao de renda). Sem compra se:
  estoque a venda zero, rating sem LTV, poupanca abaixo da entrada + colchao,
  ou banco sem capacidade.
- **Fluxo da transacao (soma-zero + M1 documentado):** entrada sai de
  `stratum_savings[s]` e vai para o vendedor (firm pool ou banco); o principal
  financiado e criado pelo banco e pago ao vendedor pela mesma porta do credito
  de grupo/cidade; a unidade sai de `owner_share[FIRM]` para
  `owner_share[HOUSEHOLD]` (em unidades, recomputando a fracao como o
  `apply_completed_project` ja faz); `house.tenure[tier][RENT]` cede a
  `house.tenure[tier][OWN]` na fracao comprada; `pop.stratum_tenure[s][RENT]`
  cede a `[OWN]` na mesma fraco. A renda futura de aluguel daquela unidade
  deixa de ir para firmas e passa a ir para familias (via `rent_income_next`)
  - o dono familia ja e o mecanismo existente.
- **Sem transacao especulativa:** uma unidade por comprador-por-mes? Nao se
  cria "segunda casa"; compra e para moradia (cada familia sai de RENT para
  OWN e nao acumula posse gerando aluguel propria).
- **Preco da transacao:** `price[tier]` da cidade (preco unico por cidade/tier;
  sem leilao individual).

---

## 5. Hipoteca como perfil do modulo unico de credito (R7.3)

### 5.1 Contrato do perfil

O perfil hipotecario vive nas MESMAS TUs do credito (`blocks/money/bank_credit.cpp`
e `blocks/money/bank_period.cpp`), com a mesma `Policy` (`bank_credit.json`) e
os mesmos agregados:

- **Lado tomador:** `Pop::stratum_debt[s]` (`Money`, campo ja existente, hoje
  zerado) soma os saldos de hipoteca daquele quintil (principal + juros
  vencidos). O detalhe do contrato e uma lista aditiva por cidade
  (`CityHousingLoan`: id deterministico `HMG-<city>-<quintil>-<dia>`, banco,
  tier/densidade, unidades dadas em garantia, principal `Money`, juros
  acumulados/atraso `Money`, taxa, prazo em dias, `days_overdue`, estado
  ACTIVE/DELINQUENT/REPOSSESSED). Os contratos sao `Money`/`double` (taxa,
  prazo) e vao ao save aditivo (I7).
- **Lado banco:** principal e atraso de hipoteca entram em `Bank::loans` e
  `Bank::arrears` como qualquer claim. A identidade de claims
  (`sum claims == bank.loans`/`arrears`) inclui o perfil; `equity()`/`capacity()`
  nao mudam (I5). O banco credor e escolhido pela mesma regra de competicao
  do credito (`choose_credit_bank`/`offer_rate`/`capacity`: menor taxa com
  capacidade nova positiva, desempate por capacidade e id).
- **Taxa:** `loan_rate`/`offer_rate` do banco (taxa basica da moeda + spread)
  MAIS premio de rating declarado:

| Rating | LTV maximo (default) | Entrada minima | Premio de taxa (default) |
| --- | ---: | ---: | ---: |
| A | 0.90 | 10% | +0.00 |
| BBB | 0.80 | 20% | +0.01 |
| BB | 0.70 | 30% | +0.02 |
| B | 0.60 | 40% | +0.03 |
| CCC | 0.40 | 60% | +0.05 |

- **Prazo:** `kMortgageTermDays = 7300` dias de jogo (20 anos de 365 dias;
  o `kDaysPerYear` do credito e 365). Declarado; ponto de calibragem.
- **Valor e unidades:** por operacao, `unidades_financiadas = min(unidades a
  venda no tier, ...)`; valor = `unidades_financiadas * price[tier]` (preco da
  secao 4.2); entrada = `valor * (1 - LTV)`; principal = `valor * LTV`.
- **Elegibilidade (todas obrigatorias):**
  E1 flag `rework.housing_credit` ON; E2 credito ligado (`bank::policy.enabled`);
  E3 banco presente nao absorvido com `capacity(bank) > 0`; E4 rating do
  quintil definido na secao 3 (qualquer classe, com o LTV da tabela); E5
  quintil com posse ALUGADA e unidade FIRM a venda no tier alvo; E6 entrada
  disponivel em `stratum_savings[s]` acima do colchao (comida/aluguel/6 meses
  de cesta) sem tocar a reserva; E7 `stratum_debt[s]` e atrasos do quintil
  zerados (sem inadimplencia ativa) e fora do cooldown pos-calote; E8 limites
  anti-explosao do perfil: `housing_credit_max_per_nation_day` (default 8) e
  `housing_credit_max_share_of_loans` (default 0.30 da carteira de
  `bank.loans`, por banco). Recusa contada por motivo (como o
  `reopen_credit_refusal_reason`: rating/entrada/limite/banco/cooldown/estoque).
  Nunca se emite emprestimo "para ver".

### 5.2 Desembolso, servico e amortizacao por fracao de renda

- **Origem:** o banco cria o deposito do principal (M1) e o paga ao vendedor
  como no credito a grupos; `bank.loans += principal`, `bank.deposits +=
  principal`, `stratum_debt[s] += principal`; `bank_money_today` registra a
  criacao. A entrada e transferida da poupanca das familias ao vendedor no
  mesmo ato (soma-zero).
- **Juro:** accrua diariamente sobre o principal (`principal * taxa_anual /
  365`), quantizado em `Money` como o carry dos claims existentes
  (`bank_period.cpp`), creditado ao banco (receita) quando pago; nao pago vira
  `arrears` do claim e `bank.arrears` (mesma regra).
- **Parcela (amortizacao por fracao de renda):** a cada dia, para cada
  contrato ativo, `parcela_max = kMortgageIncomeShare * renda_mensal_domicilio_s
  / 30`, com `kMortgageIncomeShare = 0.30` (default declarado; guardado pelo
  teto de onus de aluguel de 0.40 para que a moradia total nao passe de 40% da
  renda). O pagamento do dia e `min(principal + juros, parcela_max, poupanca
  disponivel acima da reserva de comida)`. A ordem e juros primeiro, depois
  principal; o pagamento sai de `stratum_savings[s]` (Money, rateio por
  maior-resto se houver mais de um contrato no mesmo quintil, ordem por id) e
  usa a mesma porta de pagamento dos claims (queima de deposito do banco ate
  `bank.deposits`, resto em `bank.cash`; o M1 criado na origem e destruido na
  amortizacao de principal, como no credito existente). Juros pagos ficam no
  banco (receita/patrimonio).
- **Dia em atraso:** se a poupanca nao cobre a parcela, o que faltar vira
  `arrears` (juros e principal vencidos), `days_overdue` sobe 1 e o historico
  do quintil registra dia fora do prazo. Se a renda/poupanca voltar a cobrir,
  o atraso e quitado primeiro (mesma ordem juros -> principal) e
  `days_overdue` zera.

### 5.3 Calote, retomada e revenda (REO)

- **Gatilho:** `days_overdue >= policy.default_days` (o MESMO default 30 do
  `bank_credit.json`; ponto de calibragem, sem numero paralelo) ou atraso de
  juros acima de `policy.interest_arrears_days`. `policy.default_days` e
  parametro do modulo; o perfil so o le.
- **Escrituracao do calote (mesma do credito existente):** o saldo em aberto
  (principal + arrears) sai de `stratum_debt[s]`, sai de `bank.loans`/
  `bank.arrears`, entra em `bank.writeoffs` (valor) e `bank.defaults`
  (contador); o contrato passa a REPOSSESSED; `stratum_credit_history[s]`
  cai para 0 e o quintil entra em cooldown `kMortgageDefaultCooldownDays = 730`
  (default declarado; sem novo credito e rating travado em CCC ate o dia
  `default_day + cooldown`). O historico negativo e o proprio cooldown.
- **Retomada do imovel:** as `unidades_financiadas` em garantia passam de
  `owner_share[HOUSEHOLD]` para a posse do banco (registradas em
  `Bank::reo_units[cidade][tier]` + `Bank::reo_book_value` em `Money` para o
  audit; no estoque continuam como unidades FIRM, pois o banco e instituicao
  financeira privada). A posse do quintil caloteiro no tier cede de OWN para
  RENT (ele volta a ser inquilino/demanda; se nao ha unidade, vira deficit
  como os demais). Enquanto estiver em REO, o aluguel da unidade ocupada vai
  ao banco (mesma fatia de dono, trocando so o destinatario no rateio de
  `phase_housing`, soma-zero), nao ao pool de firmas.
- **Revenda:** as unidades REO sao ofertadas no mercado minimo da secao 4.3
  a `price[tier]` para os mesmos compradores elegiveis (com ou sem nova
  hipoteca; a entrada e/ou o credito novo pagam o banco). Depois de
  `kReoHoldingDays = 365` dias sem venda, o banco leiloa com o desconto de
  crise ja existente (`crisis.auction_discount`, 30% - reuso declarado, nao
  um numero novo). O produto da venda entra em `bank.cash` (Money conservado);
  a perda ja foi reconhecida no `writeoff` do calote. A unidade sai do REO e
  vai para posse HOUSEHOLD (comprador) ou permanece FIRM (comprador
  institucional) com a posse coerente; `tenure` acompanha.
- **Sem dacao em pagamento de fabrica**: o calote nao fecha a unidade nem
  some com o estoque; o ativo retoma e e revendido. Nao se cria "banco
  imobiliario" nem fundo de garantia.
- **Resolucao/crise bancaria (QA R7.3 bloqueio 3):** `bank_crisis::apply_loss`
  inclui os contratos hipotecarios do credor no book da perda e os baixa pro
  rata junto com `bank.loans`/`bank.arrears` e `stratum_debt[s]` (mesmo
  `Money` nas duas pontas; a identidade `bank.loans == grupo + cidade +
  quintis` fecha). `bank::reassign_debt_claims` leva o contrato ao banco
  sucessor (leilao de carteira, charter/incorporacao) e
  `bank::transfer_reo` migra `reo_units`/`reo_since_day`/`reo_book_value`
  JUNTO com a carteira; a casca absorvida fica com REO zero. Na liquidacao
  sem comprador o saldo hipotecario remanescente e baixado do contrato e do
  agregado do quintil; o REO vai para o banco sucessor presente da nacao
  (preferindo o publico) e, em deserto sem sucessor, fica no proprio banco
  liquidado e `reo_holder` continua alcancando (REO nao some).
- **Medicao do onus de aluguel (QA R7.3 bloqueio 2):** com
  `rework.housing_credit` ON o `rent_burden` do fechamento mensal e o aluguel
  pago ÷ a renda dos inquilinos ACUMULADA no periodo (`CityHousing::
  rent_income_month`, mesma base diaria de `daily_rent_obligation`:
  `income_per_household_month x tenant_units / 30` por dia). Antes o
  denominador era a renda de um unico dia (o do fechamento); quando a renda
  caia dentro do mes o ratio passava de 0.40 mesmo com o teto diario
  respeitado (medido tambem no OFF 90 d: 238 cidades > 0.40). OFF mantem a
  conta legada bit a bit. O acumulador e persistido no bloco `housing` SO
  com a flag ON (ausente = 0).

### 5.4 Status e contadores do perfil

`housing_credit`: contratos ativos, principal em aberto (`Money`), juros/atraso
(`Money`), entradas por rating, recusas por motivo, defaults, units retomadas
(REO), units revendidas, dias medios em atraso, exposicao por banco e por
quintil, `credit_principal_created`, `credit_principal_paid` e
`credit_interest_paid` (evidencia de amortizacao juros->principal no gate;
tambem no `--housing-check`). Todo o dinheiro em `Money`; as chaves entram no
bloco de status por cidade e no agregado por nacao. Sem i18n nesta leva.

---

## 6. Construcao recalibrada (R7.4)

### 6.1 Diagnostico

O que existe hoje (secao 1): depreciacao de 1%/ano do estoque
(`kUrbanDepreciationPerYear = 0.01`) com domicilios fixos (`households` da
fonte) faz o estoque encolher e o deficit aparecer; a incorporadora so abre
obra para MID/ALTO, uma vez por mes da cidade, se `shortage > 0` E
`price >= cost_unit * (1 + kHousingDeveloperMargin)` E ha caixa no pool de
firmas; lote = `min(shortage, demand * 0.005)` e pago a vista no `reserved`
da fila unica secao 15; a POP autoconstroi POPULAR com 0.2% da demanda quando
a falta popular passa de 2% e a poupanca cobre 4x o custo; a prefeitura faz
moradia social quando tem caixa (obra unica por vez). A capacidade do setor
de construcao (`max(100, sector_workers[1]) * 20` XGS/dia por cidade) e
compartilhada por todas as obras e a obra pausa sem capacidade.

O que a spec R7 pede: recalibrar construcao vs depreciacao com o estoque
liquido em ~-0.5% a -1%/ano; pipeline puxado por deficit + preco; nao deixar
a construcao explodir nem a favela virar regra; manter setor de construcao
como limite fisico.

### 6.2 Regras propostas (flag `rework.housing_supply`, default OFF)

1. **Reposicao da depreciacao no gatilho.** Para cada tier MID/ALTO (e
   POPULAR quando a falta popular persistir e nao houver social/autoconstrucao
   suficiente), a demanda de obra do mes vira:
   `desired_units = max(shortage_units, alpha + stock[tier] * kHousingReplacementShare *
   kUrbanDepreciationPerYear / 12)`, onde `shortage_units = max(0, demand[tier]
   - supply[tier])` e `kHousingReplacementShare = 0.5` (default declarado).
   A obra so abre se `price[tier] >= cost_unit * (1 + kHousingDeveloperMargin)`
   (regra de preco atual) e ha caixa; o lote continua limitado por
   `kHousingBatchShare` (0.005 da demanda do tier por mes) e pelo caixa do
   dono. Efeito alvo: sem choque de demanda, a construcao repoe ~metade da
   depreciacao -> estoque liquido por volta de -0.5%/ano; com deficit, o termo
   `shortage_units` puxa a obra. A faixa de aceite e [-1.0%, -0.5%]/ano
   (roadmap); o gate 365 d mede e calibra `kHousingReplacementShare` entre
   0 e 1 (default 0.5 e o ponto de partida, nao dogma).
2. **POPULAR pelo incorporador quando o buraco e grande.** Hoje o
   incorporador so constroi MID/ALTO. No R7.4 o mesmo laco pode abrir obra
   POPULAR com o lucro normal (`price >= cost*(1+margin)`) quando
   `poor_shortage > kHousingSlumShortage` (0.05) e nao ha obra social nem
   autoconstrucao cobrindo o lote. Autoconstrucao e moradia social continuam
   com prioridade no POPULAR.
3. **Quem constroi (sem entidade nova inventada):**
   - **Incorporadora = pool de firmas da cidade** (`city.firm_liquidity()`),
     pagando a obra a vista no `reserved` da fila secao 15, como hoje. Nao se
     cria grupo "construtora" nem setor novo: nao ha dado de setor
     incorporadora/grupo construtor no repositorio. Os grupos F9 existem e
     podem ser gancho futuro (abrir `CONSTRUCTION_HOUSING` pela mesma fila,
     usando o cerebro de investimento), mas ficam fora destas levas.
   - **POP:** autoconstrucao LOW POPULAR com poupanca acima da reserva
     (regra atual), agora tambem puxada pelo deficit e sem passar por
     `reserved` de terceiros.
   - **Governo:** `housing::start_social_housing` pago do `CityGov.cash`
     (regra atual), com regra contraciclica: quando `housing_stress >=
     kSocialHousingStress` (default declarado 0.50) e nao ha obra social em
     andamento e o caixa do mes permite (`kWorksCashShare = 0.5`), a prefeitura
     abre moradia social POPULAR; o repasse nacional existente do fluxo
     mensal pode alimentar o caixa (R1b ja faz isso), sem criar dinheiro.
     Nao ha credito de construcao nem divida municipal nova nesta leva.
4. **Capacidade do setor de construcao:** inalterada (a mesma de hoje:
   trabalhadores do setor * 20 XGS/dia, piso 100). A fila continua unica e a
   ordem de inicio decide (obra sem capacidade pausa). O R7.4 publica a fatia
   da capacidade consumida por moradia e o gate confere que fabricas e obras
   urbanas nao sao estranguladas (sem regressao de falencia/construcao
   acima do baseline).
5. **Depreciacao:** `kUrbanDepreciationPerYear` continua 0.01/ano como default
   (limite superior da faixa da spec; o gate pode calibrar para 0.005-0.01).
   `condition` continua caindo; nao se cria manutencao de estoque individual.
6. **Sem mudanca na favela:** `kHousingSlum*` ficam como estao (ultimo caso).
   O R7.4 so mede se a favela cai com o pipeline novo; mudar limiar e decisao
   de gate separada.

### 6.3 `housing_stress` -> migracao (fio solto)

Hoje `housing_stress` e publicado (`housing.cpp`) e nenhum codigo de migracao
o consome (ROADMAP secao 6). No R7.4 o destino da migracao B4 passa a ler
`housing_stress` da cidade de destino: renda/emprego/servicos ja pesam; o
custo de moradia entra como penalidade determinista `stress_penalty =
kMigrationHousingStressWeight * housing_stress` (default declarado 0.25,
calibravel) multiplicando o atrativo do destino; destino com `housing_stress`
alto recebe menos fluxo (ou perde para cidade com estoque). Sem RNG novo: o
rateio existente da migracao (ja deterministico) recebe o fator. Teste
sintetico: duas cidades iguais, uma com estresse alto -> fluxo menor para
ela. Nao se promete mudar o total migrado; o gate mede a sensibilidade.

---

## 7. Efeitos macro e financeiros

1. **Construcao civil como amortecedor de ciclo (medido, nao afirmado).**
   A obra de moradia ja paga mao de obra ao setor de construcao
   (`city.service_receive(labor_money)`), compra `construction_material`
   (50%), `steel_structure` (30%) e `electrical_material` (20%) do mercado
   local (contrato no preco-base, `kConstructionMaterialShare = 0.15`) e paga
   a terra a prefeitura (`land_cost`). Portanto o multiplicador existe pelos
   fluxos que ja existem, sem formula nova. O R7 acrescenta:
   (a) gatilho por deficit + preco que sustenta obra quando o deficit aperta;
   (b) moradia social contraciclica quando `housing_stress` sobe e ha caixa
   (secao 6.2.3); (c) publicacao de receita/emprego da construcao e da fatia
   de moradia. Honestidade: o credito imobiliario pode ser pro-ciclico (mais
   credito quando a renda sobe), entao nao se afirma suavizacao de ciclo sem
   a medicao do gate 90/365 d (correlacao entre obra de moradia, emprego da
   construcao e PIB/renda no sweep). Risco de a construcao puxar materiais
   escassos e subir preco entra na tabela de riscos.
2. **Hipoteca no balanco do banco com o MESMO capital ratio.** Principal e
   atraso entram em `bank.loans`/`bank.arrears`; `equity(bank)` e
   `capacity(bank)` usam as mesmas formulas (`equity / target - loans`, folga
   de capital; caixa / min_reserve - depositos totais, folga de liquidez).
   Nao ha peso de risco diferenciado nem linha de capital dedicada nesta leva:
   a hipoteca compete com o credito a grupos/cidade pela mesma capacidade; se
   o banco estiver no alvo de capital, o credito imobiliario recusa ou desloca
   o corporativo (medido no gate). Calote reduz patrimonio via `writeoffs`,
   derruba `capacity()` e segue para a resolucao C6 existente (bail-in/leilao
   de carteira), sem garantia implicita do Tesouro.
3. **Criacao de M1 e conservacao.** Na origem o banco cria deposito (M1) e
   paga o vendedor (documentado em `bank_money_today`/`bank_money_delta_total`,
   como todo credito); a entrada sai de poupanca das familias para o vendedor
   (soma-zero); a amortizacao de principal usa a porta caixa->deposito
   existente, destruindo deposito ate o limite do banco; juros pagos sao
   receita do banco. O gate 90 d ON acompanha a expansao de M1 pelo perfil:
   teto declarado de `housing_credit` em 2.5% do M0 em 90 dias (a mesma ordem
   do gate de capacidade do R6; ponto de calibragem) e zero violacao de
   conservacao.
4. **Riqueza e preco nao sao dinheiro.** Como na B6, variacao de `price`
   nao toca `money_total`; ela mexe apenas no valor de garantia (LTV), no
   gatilho de construcao e no estatuto de patrimonio (`stratum_wealth`, se o
   gate decidir incluir - nao e requisito desta leva). Nada de ganho de
   capital monetizado (sem venda para ganhar valorizacao: so moradia).
5. **Distribuicao.** O rating e o LTV naturalmente barram Q1/Q2 (mais B/CCC)
   e a moradia social/autoconstrucao atende o POPULAR; o gate mede a
   distribuicao de credito por quintil e a inadimplencia por quintil. Nao se
   cria subsidio de taxa nem seguro de credito nesta leva (futuro politico).
6. **Poupanca precaucional.** A referencia qualitativa de
   `docs/economy/referencias/rascunhos_economicos.md` secao 5 (video da China:
   poupanca alta como seguro contra incerteza, consumo privado ~40% do PIB) e
   lente de desenho para o colchao de entrada/poupanca: o modelo exige poupanca
   minima acima do colchao (secao 5.1-E6) e o pagamento nao consome a reserva
   de comida/emergencia; nao se copia nenhum numero do video (os numeros de la
   sao do video, nao dado do jogo).

---

## 8. Fases de implementacao (levas pequenas, cada uma com gate)

Cada leva tem flag propria em `data/definitions/economy/rework.json`
(default OFF) e so muda regra com gate. Ordem e dependencia:

| Leva | Conteudo | Flag | Depende de |
| --- | --- | --- | --- |
| R7.0 | Metricas derivadas de deficit/abrigo/preco-renda/participacao da construcao no status; sem regra nova | nenhuma (so leitura) | - |
| R7.1 | `stratum_credit_history` persistido + rating A-CCC deterministico no status; sem credito nem venda | `rework.housing_rating` (so liga publicacao/historico? ver gate) | R7.0 |
| R7.2 | Cap rate efetivo por deficit, preco com teto preco/renda, metricas ligadas; sem transacao | `rework.housing_market` | R7.0 |
| R7.3 | Perfil hipotecario no modulo unico de credito + venda FIRM->HOUSEHOLD + posse + REO | `rework.housing_credit` | R7.1, R7.2 |
| R7.4 | Construcao recalibrada (reposicao + deficit), POPULAR pelo incorporador, social contraciclico, `housing_stress`->migracao | `rework.housing_supply` | R7.2, R7.3 |

### R7.0 Metricas e diagnostico (zero regra)

- **Escopo:** funcoes derivadas na fase de status/consulta (sem tocar
  `phase_housing`); chaves por cidade/regiao/nacao: `housing_deficit_units`,
  `housing_deficit_by_tier`, `deficit_pct`, `housing_deficit_pct`,
  `shelter_unmet_people` (null quando Maslow OFF), `housing_price_to_income`,
  `housing_construction_share`, `housing_stress` (ja existe), `informal_units`
  ao lado. Com `rework.housing_market` ON (R7.2), `housing_price_to_income`
  passa a refletir o preco derivado (secao 4.2).
- **Testes:** `economy_integration_test.gd`, `population_demo_test.gd`
  (status/schema) e novo caso C++ de derivacao com fixture `housing_1c` (nao
  existe dado => null; cidade com dado => formulas exatas).
- **Gate:** 10 d OFF com `trajectory_sha256` e save **identicos** ao commit
  pai (nenhum estado persistido novo; metricas sao leitura). Sem mudanca de
  comida, falencia ou dinheiro.

### R7.1 Rating deterministico

- **Escopo:** campo persistido `Pop::stratum_credit_history[5]` (`double` 0..1,
  semeado 0.5, additive no save -> v49) e funcao pura `housing_credit_rating`
  (secao 3); atualizacao diaria do historico a partir do pagamento de aluguel
  existente; status com rating, score e componentes por cidade/quintil. Sem
  hipoteca ainda, sem mudar preco/estoque.
- **Testes (C++ unitarios):** monotonicidade (renda/formalidade/historico/
  colchao sobem o score; quintil mais alto >= score do mais baixo com mesmo
  resto); faixas A/BBB/BB/B/CCC nos cortes 80/65/50/35; reinicio de save
  preserva historico; dois dias iguais dao o mesmo rating; ausencia de RNG
  (busca no diff e teste chamando 100x com mesmo estado -> mesmo resultado).
- **Gate:** 10 d OFF `trajectory_sha256` identico ao pai (o historico so e
  atualizado com aluguel ja existente; se a flag estiver OFF, o campo fica no
  default 0.5 e nao altera nenhum fluxo). Status valida rating entre 0 e 100 e
  A..CCC.

### R7.2 Mercado imobiliario minimo (preco/deficit)

- **Escopo:** `cap_rate_eff` e `price[tier]` da secao 4.2 derivados
  diariamente com a flag ON no ponto unico de publicacao (status/metricas; nao
  e' estado mensal persistido - correcao pos-sonda: o teto vale desde o d1 e
  o preco nao alimenta fluxo, trajectory igual ao OFF); metricas R7.0
  alimentando o preco; status `cap_rate_effective` e `price_to_income` por
  cidade (`get_urban_city`), regiao (`get_region_status`) e nacao (`nations[]`
  do `get_status`); com ON, o `price` de `get_urban_city` e o agregado R7.0
  `housing_price_to_income` (cidade/regiao/nacao) tambem passam a refletir o
  preco derivado (declarado na secao 4.2); sem venda, sem credito, sem obra
  nova ainda.
- **Testes:** formula exata (rent*12/cap_rate_eff), piso/teto do cap rate e do
  preco/renda; preco nunca passa de 8x renda anual e nunca fica abaixo do
  custo de construcao no cenario de teste (a secao 4.2 nao poe piso de custo na
  formula: o teste usa o cenario honesto de renda alta em que o teto 8x nao
  morde e a formula natural rent*12/cap_rate_eff >= 240*rent supera o
  `build_cost_unit` de todos os tiers/densidades, que e no maximo 180*rent);
  renda zero respeita o teto (preco 0); cidade sem dado => sem preco; status
  real OFF sem chaves novas e ON com `cap_rate_effective`/`price_to_income` em
  cidade/regiao/nacao e `price`/`housing_price_to_income` derivados
  (`tools/housing_market_status_test.gd`); `price` nao entra em `money_total`.
- **Gate:** 10 d OFF byte-igual; 10 d ON: conservacao 0, comida sem regressao
  (tolerancia do harness), `price_to_income <= 8.0`, `housing_stress <= 1.0`
  e onus de aluguel dentro do teto 0.40; varredura de 90 d registra a faixa
  de preco/renda por faixa de renda (calibragem do teto e do slope).
- **Nota 10.1-E (comida, QA R7.3 bloqueio 1):** no gate 90 d ON o
  `food_gate_v2` fica em 25/179 (media 0.958) contra 24/179 no OFF do mesmo
  HEAD e 23/179 no baseline r6 `money_gate90c`. Contra o baseline entram
  SOM, VCT e USA e sai GRD; no OFF do mesmo HEAD (drift de base, sem as
  flags R7.3) a lista ja traz ERI, VCT e USA e saem GRD/DJI. O efeito
  especifico do ON e SOM e DJI entrarem, ERI sair e TWN aprofundar
  0.353 (baseline) -> 0.299 (OFF) -> 0.189 (ON). A unica mecanica R7.3 que
  muda fluxo e a venda a vista (1485 unidades; `dry_sale_value` 1.383.323,58
  e `rent_redirected` 467.753.356,84 no gate final, publicados no
  `housing-check`): a poupanca das familias
  acima do colchao migra para o pool de firmas e o aluguel passa a familias
  donas. O colchao de E6 nao fura: o teste de ticks prova
  `savings - price >= cushion` exato e o colchao e a mesma reserva protegida
  de `income.cpp` (6 meses de cesta completa, Maslow ON), enquanto as 3
  hipotecas criam M1 desprezivel (~7 mil XGS em ~6,6 bi). A mudanca de
  contagem e' o ruido de demanda/trade da propria venda a vista (banda
  historica 21-28/179 nas levas), sem regressao de conservacao (0 violacoes
  e reconcile ok).

### R7.3 Hipoteca (perfil unico) + venda/posse/REO

- **Escopo:** perfil hipotecario da secao 5 dentro de `bank_credit.cpp`/
  `bank_period.cpp`; contrato `CityHousingLoan` e REO no banco; transacao
  FIRM->HOUSEHOLD e posse/tenure da secao 4.3; `stratum_debt[s]` `Money`;
  saved aditivo (v50); status da secao 5.4. Tudo atras de `rework.housing_credit`
  (exige `rework.housing_market`/ratings para operar; sem eles a flag e recusada
  no load com erro de configuracao, como os checks de `banks.*`).
- **Testes unitarios C++:** LTV/entrada por rating (tabela), limite de
  `parcela_max = 0.30 renda/30`, cronograma de amortizacao (juros primeiro,
  principal depois, `Money` fecha exato em ticks), criacao de M1 registrada e
  destruicao de deposito na amortizacao, atraso -> `days_overdue`, calote em
  `policy.default_days` -> `writeoffs`+`defaults`, `stratum_debt` zera, units
  vao a REO, renda de REO vai ao banco, revenda/leilao conserva dinheiro,
  cooldown bloqueia novo credito, `sum mortgage claims == bank.loans/arrears`,
  `equity`/`capacity` usam a mesma formula (teste de capital ratio igual ao
  credito corporativo), sem RNG e threads 1/8 iguais.
- **Integracao:** 10 d OFF byte-igual; 10 d ON: 0 violacoes de conservacao,
  0 travados; fixture sintetica com 1 cidade/quintil demonstra compra com
  entrada, amortizacao parcial e calote+revenda; alimento/fome sem regressao.
  Status publica os contadores da secao 5.4. `M1` do perfil dentro do teto
  declarado (2.5% do M0 em 90 d no gate seguinte).

### R7.4 Construcao recalibrada + migracao

- **Escopo:** reposicao da depreciacao no gatilho (`kHousingReplacementShare`),
  POPULAR pelo incorporador quando o buraco popular persiste, moradia social
  contraciclica no fluxo mensal do `city_gov`, `housing_stress` consumido na
  migracao B4 com peso declarado, status de capacidade de obra por tipo; flag
  `rework.housing_supply`.
- **Testes:** unitarios do gatilho (sem deficit e sem preco = nenhuma obra; com
  deficit/preco = obra; reposicao <= lote maximo; POPULAR nao abre quando ha
  obra social/autoconstrucao cobrindo); capacidade compartilhada (obra moradia
  e fabrica na mesma fila pausa se faltar capacidade, sem furar a ordem);
  social contraciclica so com `housing_stress >= 0.5`, caixa e slot livre;
  migracao deterministica penaliza destino com estresse (duas cidades iguais);
  save round-trip bit-exato; threads 1/8 identicos.
- **Gates:**
  - OFF 10 d `trajectory_sha256` byte-igual ao pai.
  - ON 10 d: conservacao 0, falencias <= baseline, comida dentro da tolerancia,
    `stalled_days = 0`.
  - ON 90 d (sweep com IA, seed padrao): comida por nacao sem regressao alem
    da tolerancia aceita; falencias de construcao <= limite do baseline;
    `price_to_income <= 8.0`; onus de aluguel <= 0.40; capacidade de obra de
    moradia publicada sem estrangular obras nao-moradia; M1 do perfil <= 2.5%
    do M0; credito imobiliario por quintil reportado.
  - ON 365 d (`economy_long_run_test.gd` + sweep de 365 d): **estoque liquido
    entre -1.0% e -0.5% ao ano** (alvo da spec; calibrar
    `kHousingReplacementShare` dentro de [0, 1]); deficit publicado e
    explicado; sem rodada explosiva de preco (teto 8x respeitado) nem de
    favela (informal_units nao explode vs baseline); migracao responde ao
    estresse.
- **Nota 10.1-E (comida, QA R7.4 bloqueio 2):** no gate 90 d ON
  (`r74b_on90.json`) o `food_gate_v2` fica em **22/179** (media 0,96628,
  mediana 1, pior TTO 0,3333) contra **24/179** no OFF do mesmo HEAD
  (`r73b_off90.json`; media 0,96205, pior TWN 0,2992) e **25/179** no ON da
  R7.3 sem `housing_supply` (`r73b_on90.json`; media 0,95835, pior TWN
  0,1890). A composicao verdadeira dos conjuntos e: ON74\OFF73 = {SOM, PAN};
  OFF73\ON74 = {ERI, VCT, LCA, SSD}; ON74\ON73 = {PAN}; ON73\ON74 = {DJI,
  SSD, LCA, VCT}. Nao existe "sem entrada nova a explicar": ha entradas e
  saidas em ambos os sentidos. Por eliminacao + codigo, a unica regra nova que
  muda fluxo sao as 2364 obras de reposicao (355.433,64 unidades em voo,
  nenhuma entregue em 90 d): elas pagam 85% de mao de obra ao setor de
  construcao pelo fluxo existente `service_receive` (+15% materiais locais e
  terra a prefeitura), com POPULAR=0, social=0 e migracao 4.705,64 pessoas
  (0,00006% da populacao de 8,219 bi, desprezivel); a conservacao fecha exata
  (0 violacoes, reconcile ok). O ganho 25->22 e isolado por ON74 vs ON73
  (mesmas flags, so `housing_supply` difere; OFF e bit-identico ao pin), mas o
  gate nao mede diretamente emprego/renda por nacao: o mecanismo e atribuido
  por eliminacao e leitura do caminho de pagamento.
- **Pendencia do gate 365 d (spec secao 8/9):** gate 365 d NAO executado nesta
  leva (modo leve); antes de recalibrar, rodar 365 d ON e revisar estoque
  liquido, `kHousingReplacementShare`, limiar POPULAR 0,05
  (`kHousingSlumShortage`, secao 6.2.2 — regra nao disparou em 90 d com max
  0,0113) e limiar social 0,50; mudancas de limiar sao decisao de gate separada
  (secao 6.2.6).

**Arquivos esperados (por leva):** `gdextension/src/sim/housing.{h,cpp}`,
`urban_types.h`, `sim_types.h`, `sim_constants.h`, `blocks/money/bank_credit.cpp`,
`blocks/money/bank_period.cpp`, `sim_core.cpp`, `blocks/production/construction.cpp`,
`blocks/people/` (migracao/status), `gdextension/src/edge/save_state.cpp` /
`save_load` (additive), `data/definitions/economy/rework.json` (flags) e um
`data/definitions/economy/housing_credit.json` (defaults declarados,
espelhando `bank_credit.json`), `gdextension/tests/test_housing_credit.cpp`,
`tools/` (testes headless `economy_integration_test.gd`,
`population_demo_test.gd`, `economy_long_run_test.gd` quando o caso pedir).
Nada em `ui/`, HUD, cenas ou assets visuais.

---

## 9. Criterios de aceite mensuraveis (consolidado)

| Criterio | Metrica | Alvo (declarado) | Onde mede |
| --- | --- | --- | --- |
| Conservacao de dinheiro | `invariant_violations`, drift do harness | 0 violacoes; residuo dentro da tolerancia do harness (1e-3 / 1e-12) | 10/90/365 d ON |
| Determinismo | trajetoria 1 thread vs 8; repeticao do rating | iguais byte a byte; sem RNG no diff do nucleo | unit + 10 d |
| OFF = mundo atual | `trajectory_sha256` OFF 10 d | identico ao commit pai em cada leva | 10 d OFF |
| Rating | faixas e monotonicidade | A>=80, BBB>=65, BB>=50, B>=35, CCC<35; monotono; historico neutro 0.5 sem historico | unit |
| Preco/renda | `price_to_income` maximo | <= 8.0 (teto anti-bolha); cap rate efetivo >= 0.03 | 10/90/365 d |
| Entrada/parcela | LTV por rating e fracao de renda | LTV <= tabela; parcela <= 0.30 renda mensal; reserva de comida/aluguel intacta | unit + 10 d |
| Calote/REO | default em `policy.default_days`; units retomadas/revendidas | writeoff+defaults; `stratum_debt` zera; revenda conserva; REO nao some | unit + cenario |
| Balanco do banco | `sum mortgage == bank.loans/arrears`; capital ratio | identidade exata; `capacity()`/`equity()` sem caso especial; exposicao <= 0.30 da carteira | unit + 10 d |
| M1 | expansao do perfil / M0 em 90 d | <= 2.5% (default a calibrar) | 90 d ON |
| Construcao x depreciacao | estoque liquido anual | entre -1.0% e -0.5%/ano no baseline | 365 d ON |
| Deficit/abrigo | `deficit_units`/`deficit_pct`/`shelter_unmet_people` | publicados por cidade/regiao/nacao; null explicito onde falta dado | status + teste |
| `housing_stress` -> migracao | fluxo para destino com estresse alto | menor que destino igual sem estresse (teste sintetico); sem RNG | unit + 90/365 d |
| Sem regressao | comida, falencias, construcao, perf | comida na tolerancia do baseline; falencias <= baseline; sem estouro de perf (p95 do tick dentro do orcamento de release) | 90/365 d |

---

## 10. Riscos e mitigacoes

| Risco | Por que | Mitigacao no desenho |
| --- | --- | --- |
| Dupla contagem de deficit no aluguel e no preco | o aluguel ja sobe com falta (`step` mensal) e o cap rate efetivo tambem encurta | gate 10/90 d com teto de preco/renda 8x e piso de cap rate 0.03; calibrar `kHousingScarcityCapSlope` em [0, 0.5] (0 desliga o termo) |
| Bolha / espiral de preco | credito imobiliario pode alimentar preco se solto | teto preco/renda 8x, sem segunda casa, sem expectativa de valorizacao, LTV por rating, M1 com teto e gate 365 d; derivativos fora da leva |
| Credito imobiliario expulsa o corporativo | `capacity()` e unica por banco e o capital ratio e o mesmo | exposicao por banco <= 30% da carteira; publicar deslocamento; se o gate mostrar queda de credito produtivo, calibrar o teto para baixo (nao criar capital dedicado) |
| Calote vira REO encalhado no banco | unidade retomada sem comprador polui o balanco | revenda a preco de mercado + leilao com desconto existente (30%) apos 365 d; renda de REO vai ao banco; contador de REO no status |
| Tomador agregado por quintil esconde heterogeneidade | quintil tem 20% das pessoas; rating unico | declarado como limite; historico e pagamentos por quintil; gate por quintil; sem agente individual nesta leva |
| Rating pro-ciclico / pobre excluido | rating cai com renda/emprego em recessao | rating simples e transparente; moradia social e autoconstrucao no POPULAR; medir distribuicao de credito e inadimplencia por quintil; politica de subsidio fica para fase politica |
| Construcao puxa insumos e infla `construction_material`/aco | fila secao 15 compra no mercado local | publicar fatia da construcao de moradia na capacidade e nos insumos; gate 90 d de preco/escassez; nao criar capacidade paralela |
| `housing_stress` -> migracao acelera esvaziamento | penalidade mal calibrada | peso default baixo (0.25), teste sintetico, calibrar no 90/365 d; migracao continua deterministica |
| Complexidade de migracao de save | v48 -> v49/v50 aditivo | cada leva sobe 1 versao, default seguro sem hipoteca/historico; round-trip bit-exato no gate |
| Custo de contexto/complexidade de flags | 3 flags novas | cada leva isolada com flag propria, OFF byte-igual; QA independente antes de flip |

---

## 11. O que NAO entra nesta leva (futuro declarado)

- **Bolha especulativa, expectativas de valorizacao, segunda casa/investimento
  imobiliario, compra para alugar, flip, iBuying.** Sem elas nesta leva; o
  teto preco/renda e a ausencia de expectativa sao a trava. Ficam para uma
  fase futura se o dono quiser mercado de ativos.
- **Derivativos, securitizacao/MBS, hipoteca reversa, fundos imobiliarios,
  seguro de credito imobiliario.** Nao existem; anotados como futuro.
- **Credito de construcao para incorporadora** (perfil "construcao" no modulo
  unico). A construtora continua pagando a vista pelo `reserved` da fila
  secao 15; o perfil de credito de construcao e um perfil futuro do mesmo
  modulo, nao um modulo novo.
- **Construtora nomeada/grupo incorporador via IA F9.** Sem dado de setor
  "incorporadora" no repositorio; o gancho (grupos abrindo `CONSTRUCTION_HOUSING`
  pela fila unica) fica documentado, nao implementado aqui.
- **Mercado de terra, leilao de solo, especulacao de terreno, regularizacao
  de favela, urbanizacao de area informal.** O `urban_land` existente segue
  como esta.
- **Credito ao consumidor geral, cartao, credito estudantil, seguro-desemprego
  ou subsidio de taxa.** Fase politica.
- **UI, HUD, telas, i18n, textos de jogo, `decisions.json`.** Fora do escopo
  (documento e nucleo/status/testes).
- **Agente por domicilio ou por pessoa fisica.** O modelo permanece agregado
  por cidade/quintil.

---

## 12. Registro de testes

Nenhum teste executado agora: tarefa exclusivamente documental (um arquivo
novo em `docs/economy/`). Os testes de cada leva estao listados na secao 8 e
devem ser rodados apenas no escopo da leva correspondente quando ela for
implementada.
