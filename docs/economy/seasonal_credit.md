# Credito de safra (custeio) para fazendas - desenho (R6, 12/12/2026)

**Estado:** IMPLEMENTADO (14-15/12/2026, worktree `G:/projetos/opengs-wt-safra`, branch
`feature/crop-credit`), **atras da flag** `seasonal_credit_enabled` (default `false` em
`data/definitions/economy/bank_credit.json`). Nucleo em
`gdextension/src/sim/seasonal_credit.h` + `sim/blocks/agri/seasonal_credit.cpp`
(chamado por `phase_seasonal_credit`), mesmo `bank::lend`/claim/servicing/calote do
modulo unico de credito, carimbo no B2B do fertilizante, estorno no fecho da janela,
status/save aditivos (save v48 sem bump) e testes C++/GDScript (`test_seasonal_credit.cpp`,
`tools/seasonal_credit_test.gd`). Medicao e correcao pos-QA em `GAME_STATE.md` D-145.
O restante deste documento e' o desenho acordado; notas de implementacao abaixo foram
ajustadas onde a medicao/QA mostrou divergencia.

**Relacao com o resto:** complementa
`docs/economy/wholesale_payer.md` §12. Aquele e' credito de **capacidade**
(capex: reabrir planta hibernada, pago a vista hoje) e pode deixar o grupo
devedor sem ativo se a aposta falhar. Este e' **giro sazonal**: dinheiro de
insumo no inicio do ciclo, pago pela receita da propria safra.

**Escopo da leva:** nucleo C++ + `data/definitions/economy/bank_credit.json` +
medicao. Sem i18n, sem UI, sem `decisions.json`, sem texto de jogo.

**Convencao deste documento:** todo numero que nao sai de um arquivo de dados
ou de uma medicao registrada e' **default de jogo declarado**, com essa marca
explicita e o ponto de calibragem nomeado. Nenhum default aqui e' dado
observado.

## 0. Leitura rapida

1. A fazenda compra insumo **dentro da janela de plantio** e recebe **so' na
   colheita**; hoje quem paga o contrato de fertilizante e' o pool de firmas
   da cidade (`trade_firm_room`) com o credito de crise D-126 como reserva.
   Nao existe linha de credito **da lavoura**.
2. O calendario de plantio por (cidade, cultura) **ja' existe no nucleo**
   (`CropPlan`/`CropSeasonPlan`); a elegibilidade e o dimensionamento sao
   leituras dele, nao um sistema novo.
3. O emprestimo usa a infra de credito que ja' existe (`bank::lend`,
   servicing, calote cfa67681). Acrescenta: uma linha por safra, carimbo do
   caixa (nao capturavel pela reserva nem por dividendo) e devolucao do nao
   usado.

---

## 1. Diagnostico

O descompasso e' temporal e nao e' de preco. A lavoura com plano sazonal
compra fertilizante **dia a dia dentro da janela de plantio**
(`agriculture_demand.h:192-236` posta o lote diario; `agriculture.cpp:737-800`
compra no mercado real da cidade) e so' paga folha/opex **dentro das janelas de
plantio ou colheita** (`crop_working`, `agriculture.cpp:560-586`); a receita,
porem, chega **concentrada na janela de colheita** (`agriculture.cpp:856-953`
entrega a safra em parcelas iguais so' ali, zero fora) e so' vira caixa do dono
quando o produto e' **vendido** e o lucro da construcao e' roteado ao grupo
(`sim_core.cpp:1307-1347`, `route_group_profit`
`blocks/crisis/investment.cpp:149-213`), com dividendo de
`kGroupDividendShare` no mesmo dia (`blocks/money/fiscal.cpp:128`). A reserva
de capital de giro do grupo (`working_capital_reserve`,
`sim_types.h:1435-1477`) nao cobre esse pico por construcao: ela e'
`kGroupWorkingCapitalDays` (2,0) vezes a **media movel de 30 dias** da demanda
B2B diaria do grupo (`sim_constants.h:726-742`) - uma media de fluxo continuo,
que por definicao nao antecipa um gasto que existe em uma janela e e' zero no
resto do ano. O resultado medido esta no §1 do `wholesale_payer.md`: no d90 o
fertilizante posta 647.775 t/d, casa 152.221 (23,5%) e 495.124 t ficam em
`blocked_cash` (76,4% do postado, com a ressalva de base que aquele §1 faz);
o bloqueio e' **caixa do comprador**, nao preco, cais ou frota. Hoje o unico
alivio e' de crise e de cidade: quando `trade_firm_room(true)` nao cobre o dia,
`b2b.cpp:415-452` toma `crisis::borrow_city` (reserva D-126, teto
`credit_asset_share` = 0,5 dos ativos privados da cidade,
`blocks/crisis/crisis.cpp:209-227`), com premio `credit_rate_add` (2 p.p.) -
ou seja, a lavoura paga **taxa de emergencia** por um giro que e' **previsivel
pelo calendario**. E do lado da folha, a D-099/C4 limita o pagamento ao ativo
da safra e cobra o juro do envelope (`agriculture.cpp:476-531`,
`labor_day.cpp:113-172`): e' carencia de **solvencia**, nao de **caixa**. Falta
uma linha de credito dimensionada pela propria safra, desembolsada antes da
janela e paga pela colheita.

---

## 2. Ancoragem no calendario existente

### 2.1 Onde o codigo sabe a janela de plantio

| pergunta | resposta no codigo |
|---|---|
| janela de plantio/colheita por (cidade, cultura) | `CropSeasonPlan{plant_start_doy, plant_end_doy, harvest_start_doy, harvest_end_doy, share}` - `sim_types.h:233-242` |
| area, rendimento e N aplicado (dado, nao estado) | `CropPlan{area_ha, yield_t_ha, n_kg_ha, seasons[], area_scale}` - `sim_types.h:270-289`; rendimento e' FAOSTAT QCL (`docs/economy/agriculture_seasonal.md:23`) |
| ingestao/save do calendario | `save_definitions.cpp:898-945` (definicao), `save_state.cpp:2511` (save) |
| primitivas de janela (inclusive janela que vira o ano) | `agriculture.h:34-45`: `doy_in_window`, `window_length`, `window_position`, `window_start_year` |
| **quantos dias faltam para o proximo plantio do par (cidade, cultura)** | `next_plant_delta` - `blocks/production/efficiency.cpp:33-62` (hoje `static` no anonimato; unico uso em `efficiency.cpp:279`) |
| insumo da safra (t de fertilizante) | `crop_season_fertilizer_t_annual` - `agriculture_demand.h:61-76` |
| demanda postada por dia de janela | `agriculture_fertilizer_demand_posted` - `agriculture_demand.h:192-236` |
| safra em pe' (ativo da lavoura) | `crop_standing_value` - `agriculture.cpp:433-474`; `balance::marketable_assets` - `balance.cpp:567` |
| quem paga o contrato de fertilizante hoje | `b2b.cpp:415-452` (room da cidade + reserva D-126) |

**Regra dura:** nao se cria calendario paralelo nem tabela nova de safras. Se
o par (cidade, cultura) nao tem `CropSeasonPlan` com `plant_start_doy > 0`, o
credito de safra **nao existe** para ele - ausencia declarada, como ja'
acontece com `next_plant_delta` devolvendo -1 (`efficiency.cpp:34`).

### 2.2 Elegibilidade (todas obrigatorias)

- **S1 - janela proxima.** Existe safra `i` do plano com
  `0 <= plant_delta(i) <= seasonal_credit_lead_days`, onde
  `plant_delta(i) = plant_start_doy - doy` (somando `game_year_days` quando
  negativo, a expressao de `efficiency.cpp:52-55`). Antes do inicio da janela,
  nunca depois: o credito nao financia plantio retroativo - a regra do lote
  retroativo ja' existe (`agriculture.cpp:731-736`).
- **S2 - fazenda com plano naquela cidade.** Existe construcao primaria com
  `output_product == plan.product`, `recipe < 0`, `input_product < 0` (o
  mesmo filtro de `buy_fertilizer`, `agriculture.cpp:697-720`).
- **S3 - insumo maior que o caixa disponivel.**
  `shortfall_in = max(0, input_cost - room_city) > 0` (3.2), com
  `room_city = city.trade_firm_room(true)` - o portao real do contrato
  (`b2b.cpp:439`). A base e' compartilhada entre produtos; usar o room cheio
  **subestima** o pedido (conservador) e esta declarado em 3.2.
- **S4 - dono com credito.** Dono de grupo (`owner_group_id`,
  `balance.cpp:55-67`) -> `bank::lend` no grupo. Fazenda `owner == "private"`
  fica FORA desta leva (o pagador e' o pool municipal; o caminho e' o que ja'
  existe em `b2b.cpp:445`).
- **S5 - sem contrato repetido.** Uma linha por (plano, safra `i`, ano da
  janela): `window_start_year` e' a chave, a mesma de `planted_year`
  (`sim_types.h:245-246`).
- **S6 - sem inadimplencia.** `group.credit_arrears <= 0` e
  `group.credit_defaults == 0` desde a ultima safra; safra inadimplente **nao
  e' elegivel na safra seguinte ate sanear** (a consequencia pedida, sem
  script novo - ver 3.6 e 6).
- **S7 - teto do tomador.** `credit_limit_for_capacity(ws, group,
  projected_annual_flow) > 0` (3.2).

Recusa explicita e contada por motivo (`seasonal_credit_refused.<motivo>`:
`janela`, `caixa`, `limite`, `cap`, `banco`, `sem_dono`, `inadimplente`).
Nunca se emite emprestimo "para ver".

---

## 3. Contrato do emprestimo

### 3.1 O que e' o dinheiro

`bank::lend` no grupo dono (`blocks/money/bank_credit.cpp:248-330`). O valor
entra em `group.cash`, e' **imediatamente transferido** ao pool de firmas da
cidade do plano (`group.pay_cash(v); city.firm_receive(v)`, soma-zero) como
**carimbo** `city.agri_seasonal_credit_room[product]`. O dinheiro nunca fica
parado no grupo: ele vai para o mesmo lugar de onde sai o pagamento do
contrato de fertilizante hoje (`b2b.cpp:439-447`). O devedor e' o grupo; o
pagador operacional continua o pool municipal. E' a opcao (a) do §2 do
`wholesale_payer.md` (ator adianta, pool recebe), aplicada ao insumo.

### 3.2 Dimensionamento

```
// grupo dono da fazenda (S4) e room real do contrato hoje
owner    = industry_owner_group(ws, farm_building)          // industry_investment.cpp:52
room_city = city.trade_firm_room(true)                      // b2b.cpp:439

// t de fertilizante da safra i (dado: n_kg_ha, area, area_scale, share)
fert_t   = crop_season_fertilizer_t_annual(plan, i)          // agriculture_demand.h:61-76
price    = city.markets[fertilizer].price > 0 ? .price : base_price(fertilizer)
fert_v   = fert_t * price

// folha/opex DENTRO da janela: mesma expressao do envelope D-099
daily    = building.opex * opex_factor(city, building) * operating
           + building.jobs * building.wage * operating        // labor_day.cpp:150-152
window_v = daily * window_length(plant_start_doy, plant_end_doy)

input_cost = fert_v + window_v
shortfall_in = max(0, input_cost - room_city)

// receita esperada: rendimento HISTORICO do municipio, preco de HOJE
expected_rev = plan.area_ha * plan.area_scale * plan.yield_t_ha
               * season.share * price(plan.product)            // sim_types.h:275

// margem projetada anualizada -> mesmo limite do §12
projected_margin = max(0, expected_rev - input_cost)
limit  = credit_limit_for_capacity(ws, *owner, projected_margin) // bank_credit.cpp:170-187
cap    = seasonal_credit_revenue_share * expected_rev

requested = min(shortfall_in + window_v, cap, limit)
min_ok    = shortfall_in        // parte nao negociavel: o insumo
```

Regras duras:

1. **Rendimento historico, nao otimista.** `yield_t_ha` vem do dado FAOSTAT
   do proprio municipio, como ja' entra pelo `AgricultureService`
   (`agriculture_seasonal.md:23`). Nao se aplica `yield_scale` projetado nem
   preco futuro: o teto usa o que a lavoura ja' entregou e o preco de hoje.
2. **Nada de sementes/combustivel inventados.** O modelo **nao** tem compra
   por cultura de semente nem de diesel: semente nao e' um bem modelado por
   safra, e diesel entra como equipamento (trator ligado/desligado,
   `efficiency.cpp:111-121`, `sim_types.h:451-456`), nao como insumo da
   lavoura. O dimensionamento usa **fertilizante + folha/opex da janela** e
   declara a ausencia do resto. Coeficiente inventado aqui seria pior que a
   lacuna.
3. **Tudo ou nada para o insumo.** `bank::lend` ja' aceita
   `min_amount` (`bank_credit.cpp:248-250`; uso no §12 em
   `industry_investment.cpp:336-338`). Se o concedido nao cobre
   `shortfall_in`, o emprestimo inteiro e' recusado: divida sem o insumo que
   a justifica e' o pior dos mundos.
4. **Area plantavel.** Ja' esta dentro de `fert_t` (`area_ha * area_scale`);
   nao se multiplica de novo. `area_scale` e' a area efetiva do plano
   (`sim_types.h:284-288`), reduzida pela crise D-126.

### 3.3 Taxa

`loan_rate(ws, nation)` - base efetiva da moeda + `spread` de
`bank_credit.json` (`bank_credit.cpp:29`, `bank.h:81-82`), pelo mesmo
`choose_credit_bank`/`lender` do credito existente. **Nao** se aplica
`credit_rate_add` da D-126: aquele premio e' do capital de giro de **crise**
(`crisis.json`, 2 p.p.), e este giro e' previsivel pelo calendario. O juro do
claim e' do banco credor; nao ha subsidio nesta leva (5 lista os que viriam
depois).

### 3.4 Desembolso, carimbo e estorno do nao usado

- **Desembolso:** no dia em que `plant_delta == seasonal_credit_lead_days`,
  numa sub-fase imediatamente antes de `phase_agriculture`
  (`sim_day.cpp:99-104`), para o lote diario do plantio do mesmo dia poder
  consumir o room. O juro do dia da concessao conta no mesmo dia, como no §12
  (fase 9e roda depois da contabilidade, `sim_day.cpp:260-265`).
- **Carimbo:** `City::agri_seasonal_credit_room[product]` (aditivo no save).
  O laco `b2b.cpp:421-452` le `room = trade_firm_room(true)` e **decrementa** o
  carimbo pela parte da necessidade do dia que excedeu o room proprio da cidade
  (o que ele efetivamente cobriu). **Correcao pos-QA:** o dinheiro do carimbo
  ja' foi creditado no pool da cidade por `phase_seasonal_credit`
  (`city.firm_receive`), entao `trade_firm_room(true)` JA' o inclui; somar o
  carimbo de novo ao `room` (como o desenho original escrevia) contava o mesmo
  caixa duas vezes, fazia a cidade pedir menos ao `crisis::borrow_city` e
  deixava o contrato de fertilizante curto pelo valor do carimbo. Outros
  produtos nao veem o carimbo: o credito nao pode pagar container nem minerio.
- **Nao usado:** no ultimo dia da janela de plantio, o carimbo restante e'
  devolvido ao grupo (`city.firm_pay` -> `group.cash`) e o principal do claim
  e' reduzido pelo mesmo valor (mesmo caminho do servicing,
  `bank_period.cpp:735-780`), sem juro sobre o estornado. Soma-zero nos dois
  lados; nunca "emprestimo orfao" nem cidade com dinheiro de graca.

### 3.5 Servico e amortizacao (carencia natural, sem parcela fixa)

Reusa o servicing existente (`bank_period.cpp:541-783`): juro diario sobre o
principal; juro nao pago vira `arrears` dos dois lados; amortizacao =
`repay_share` (0,5) do excedente sobre `kWorkingCapitalDays` (30) x custo
diario (`bank_period.cpp:735-780`).

- **Antes da colheita nao ha parcela.** Fora da janela a lavoura nao tem folha
  (`crop_working`, `agriculture.cpp:560-586`) e nao tem receita; o excedente
  e' ~0 e a amortizacao e' ~0. So' o juro acumula em atraso. Isso e' o
  desenho, nao um bug: e' a carencia ate a colheita que a safra paga.
- **Na colheita**, a receita entra no caixa do grupo (`route_group_profit`) e
  o excedente amortiza automaticamente. Nao se cria cronograma de parcelas,
  nem "dia de vencimento": o calendario de pagamento e' o calendario de
  entrega, que ja' existe.
- **Rolagem parcial** e' o principal que sobra depois do ciclo; ele continua
  no claim e entra em `debt`. A safra seguinte pode ser financiada desde que
  o limite (3.2) e os requisitos (S6) ainda fechem.

### 3.6 Default e consequencia na safra seguinte

Semantica INALTERADA (cfa67681): insolvencia = `net_worth < 0` por
`default_days` (30, `bank_credit.json`); a execucao usa principal e atraso
CORRENTES (`bank_period.cpp:784-860`), toma o caixa disponivel e da' baixa no
resto no banco (`bank.writeoffs`, `bank.defaults`, `group.credit_defaults`).
O credito de safra e' mais um claim do grupo no mesmo banco; nao ha garantia
real nova nem prioridade.

Consequencia **natural**, sem regra adicional: `S6` le
`credit_arrears`/`credit_defaults` e recusa a safra seguinte ate sanear. A
fazenda inadimplente nao compra insumo financiado, colhe menos
(`yield_scale` cai com o fertilizante nao aplicado,
`agriculture.cpp:795-798`), vende menos e continua sem giro - o ciclo de
credito e' o proprio sinal, sem script novo.

### 3.7 Save, status e dados (aditivo; sem i18n)

- `Group`: `credit_season_total`, `credit_season_outstanding`,
  `credit_season_today`, `credit_season_day`, `credit_season_count` e
  `credit_season_repay` (desconta do outstanding) - mesmo molde de
  `credit_reopen_*` (`sim_types.h:1379-1403`).
- `City`: `agri_seasonal_credit_room` (mapa produto -> valor) e o dia do
  fecho da janela; serializado para o load no meio da janela nao devolver o
  carimbo.
- `WorldState`: `seasonal_credit_granted`, `seasonal_credit_refunded`,
  `seasonal_credit_refused` e o contador por nacao/dia com carimbo de dia -
  mesmo molde de `reopen_credit_*` (`world_state.h:1745-1753`,
  `industry_investment.cpp:326-354`).
- Dados: `data/definitions/economy/bank_credit.json` ganha
  `seasonal_credit_enabled`, `seasonal_credit_lead_days`,
  `seasonal_credit_revenue_share`, `seasonal_credit_max_per_nation_day`,
  todos com `"source": "default de jogo"` e nota. O credito nao "nasce
  ligado" por heranca do D-111: a linha e' nova e comeca atras de flag, para
  isolar o efeito (a D-111 ligou o que ja' tinha medicao de 365 d).

---

## 4. Interacao com a reserva de giro e com o credito de capacidade (§12)

Ordem do dia (`sim_day.cpp`):

| passo | fase | o que importa aqui |
|---|---|---|
| 2 | `phase_reset` (83) | zera `seasonal_credit_today` |
| 2a-§2.1 | `phase_plant_maintenance` (94) | inalterada |
| D-125 | `phase_efficiency` (99) | inalterada |
| **novo** | **desembolso do custeio** (antes de 104) | concede, carimba e transfere ao pool |
| 2b-G | `phase_agriculture` (104) | compra o lote de fertilizante do dia |
| 6 | `phase_trade` (215) | fecha o contrato B2B: o carimbo entra no `room` |
| 7 | `phase_accounting` (219) | §12 (reabertura) pede credito no dia de cadencia |
| 9b | `phase_fiscal` (244) | dividendo ve' `spendable_cash` **menos** os carimbos |
| 9e | `phase_credit` (264) | juro/amortizacao/calote do claim do custeio |

Contrato:

- **(a) A reserva nao dimensiona nem e' movida.** O credito entra em
  `group.cash` mas **nao** em `b2b_spend_note`; `working_capital_reserve()` e
  `b2b_spend_today` ficam identicos antes/depois da concessao (invariante
  I4, igual ao §12.3.6a).
- **(b) O carimbo nao volta como dividendo.** `phase_fiscal` calcula
  `available = spendable_cash()` e subtrai os carimbos do dia - a mesma linha
  ja' existe para o §12 (`fiscal.cpp:120-127`); o custeio acrescenta
  `credit_season_today` na mesma subtracao. Como aqui o dinheiro tambem sai
  do grupo no mesmo dia (3.1), o duplo cuidado e' barato e fecha o caso de
  desembolso parcial ou de estorno no mesmo dia.
- **(c) Nada de desvio para capex nem para dividendo.** Reabertura,
  manutencao e expansao continuam vendo so' `spendable_cash`
  (`industry_investment.cpp:64-82, 182-207`); o carimbo vive na cidade e so'
  o laco do fertilizante o enxerga (`b2b.cpp:421-452`).
- **(d) Custeio e capacidade nao se somam no mesmo ativo.** Elegibilidades
  disjuntas: o custeio exige safra na janela e fazenda primaria ativa; o §12
  exige planta hibernada e sem caixa. O mesmo grupo pode ter as duas em
  cidades diferentes; as duas concessoes entram em `bank_money_today` e cada
  uma respeita `capacity()` do banco e o seu cap por nacao/dia. Nao ha
  prioridade entre elas alem da ordem do dia (custeio antes da agricultura;
  capacidade na contabilidade).
- **(e) Com o envelope D-099/C4.** O envelope mede o **shortfall de folha**
  contra o ativo da safra e cobra o juro da D-111
  (`agriculture.cpp:476-531`, `labor_day.cpp:113-172`). Com o custeio, a
  folha da janela e' paga primeiro com o caixa carimbado, entao o shortfall
  encurta e **o mesmo tonel de folha nao paga juro duas vezes**. O envelope
  continua existindo para o residuo (emprestimo menor que a necessidade) e
  para a entressafra; o teto dele nao se expande por causa do credito.
- **(f) Conservacao.** `granted` entra em `ws_.bank_money_today` (mesmo
  padrao de `industry_investment.cpp:349-352`); grupo -> cidade e cidade ->
  vendedor sao duas pernas soma-zero; o estorno do carimbo (3.4) e' grupo <-
  cidade + reducao de principal, tambem soma-zero.

---

## 5. Alavancas de jogador (futuro - so' listar)

1. **Subsidio de juros rural** - o tesouro paga a diferenca de taxa do claim
   ao banco; nao muda a divida do grupo nem cria dinheiro (mesmo formato do
   `sector_subsidy`, `blocks/crisis/investment.cpp:185-200`). Depois vira
   policy por nacao.
2. **Garantia estatal de safra** - o Estado cobre uma fracao do `writeoff` no
   calote (`bank_period.cpp:840-860`), reduzindo o custo de capital do banco
   e permitindo limite maior no mesmo `interest_cover`.
3. **Teto nacional de credito rural** - limite agregado por nacao/safra
   dentro de `bank_credit.json`; e' a versao "politica" do cap declarado de
   7.

Nenhuma delas entra nesta leva: sem UI, sem `decisions.json`, sem i18n.

---

## 6. Mecanica emergente esperada

Safra ruim (fertilizante nao chegou, `yield_scale` no piso 0,35 -
`sim_constants.h:1368` - ou area cortada pela D-126) -> receita abaixo do
historico -> o excedente da colheita nao amortiza -> `arrears` sobem ->
`net_worth < 0` por 30 d -> **calote existente** (principal corrente,
cfa67681) -> `bank.writeoffs` e `bank.defaults` -> patrimonio e `capacity()`
do banco caem -> `bank_crisis::credit_factor` corta credito novo
(`bank_credit.cpp:311/425`) -> aperto de credito no ano seguinte.

**Nao precisa de script novo:** o caminho e' o de `bank_period.cpp:784-860` e
o `S6` e' uma leitura de campos que ja' existem. O que a medicao de gate ja'
captura: `banks[]` com `loans`, `defaults`, `writeoffs`, `last_default_day`,
`harvest_interest` (`C4_banks.md:230-233`), `group.credit_defaults` e
`credit_arrears`, `crisis_loans`, e o `blocked_cash` do B2B
(`c1_world_ai_365.gd:7307`).

**Ressalva honesta:** os bancos sao por **nacao** e papel
(`bank.h:87-95`), nao por regiao; o "aperto regional" aparece como aperto do
banco da nacao onde a lavoura quebrou, nao como um mercado de credito
regional que existe no modelo. Nao se afirma o que nao esta no codigo.

---

## 7. Anti-explosao e invariantes

- **Teto do tomador:** `leverage_cap` 1,0 x patrimonio e `interest_cover` 2,0
  x juro anual (`bank_credit.json`, `bank_credit.cpp:137-196`), com a margem
  da **safra** no lugar do lucro do ultimo dia - o mesmo
  `credit_limit_for_capacity` do §12. Nenhuma formula nova.
- **Teto do banco:** `capacity()` (patrimonio/liquidez, `bank_credit.cpp:118-135`)
  ja' trunca cada concessao; `credit_factor` corta na crise bancaria.
- **Teto do banco/nacao por dia:** `seasonal_credit_max_per_nation_day`,
  **default declarado 24** (`source: default de jogo`), com ordem
  deterministica quando aperta: `plant_delta` asc, `shortfall_in` desc, indice
  do plano. Ancoragem honesta: e' o numero de contratos por nacao/dia que o
  calendario pode abrir em cluster; nao e' dado observado - e' o ponto de
  calibragem do gate 90 d, como o cap 4 do §12.3.7.
- **Teto por safra:** `seasonal_credit_revenue_share`,
  **default declarado 0,5** da receita esperada (3.2) e uma linha por
  (plano, safra, ano).
- **Cadencia:** a concessao so' acontece no dia em que
  `plant_delta == seasonal_credit_lead_days` para alguma safra do plano - o
  calendario e' a propria cadencia, e ela e' do dado, nao da IA.
- **Invariantes a assertar (mesma numeracao do §12.3.8):**
  - **I1** `money_after == money_before + emission_today + bank_money_today`,
    com o `granted` do custeio dentro de `bank_money_today`.
  - **I2** `Soma group.debt == Soma bank.loans` por claim depois da concessao.
  - **I3** grupo -> cidade e cidade -> vendedor soma-zero;
    `Soma debitos == Soma creditos` no dia.
  - **I4** `working_capital_reserve()` e `b2b_spend_today` inalterados pela
    concessao (comparar antes/depois no mesmo dia).
  - **I5** "sem insumo, sem credito": `granted > 0` implica carimbo na cidade
    do plano >= parte do insumo e consumo dentro da janela; nao existe
    emprestimo sem janela.
  - **I6** sem-financiamento bit a bit: com `shortfall_in <= 0`, ou com a
    flag desligada, o caminho antigo roda sem contador e sem credito (hash
    igual).

---

## 8. Plano de teste

**1. Unitario C++ (`sim_unit_tests`, prefixo `SeasonalCredit:`).**

- elegibilidade por janela: `plant_delta == lead` pede; `lead + 1` nao;
  depois do inicio da janela nao; plano sem safra (`season_count == 0`) nao;
- dimensionamento pelo rendimento historico: com `yield_t_ha` do dado e preco
  baixo, `requested` e' capado por `seasonal_credit_revenue_share x
  expected_rev`; com preco normal, o cap e' `input_cost`; o limite do tomador
  morde quando `projected_margin` cai;
- tudo ou nada: `capacity` do banco < `shortfall_in` -> nenhum credito,
  nenhum carimbo, caixa/divida/reserva inalterados;
- ciclo conservado: apos a concessao, `group.cash += granted - transfer`,
  `city.firm pool += transfer`, `carimbo = transfer`,
  `bank.loans/deposits += granted`, `money_total` igual; o consumo do carimbo
  no contrato nao cria nem destroi; o estorno final devolve cidade -> grupo e
  reduz principal pelos dois lados;
- servico: dia seguinte cobra juro sobre o principal; antes da colheita o
  `debt` nao cai (sem parcela); com a receita da colheita a amortizacao
  reduz `debt` e `bank.loans` juntos;
- calote: safra ruim -> `arrears` -> calote em 30 d de `net_worth < 0` usando
  principal corrente, e a safra seguinte e' recusada por `S6`;
- interacao com o envelope: no mesmo dia, o juro cobrado pelo envelope D-111
  com custeio e' <= o sem custeio (sem cobranca dupla);
- bit a bit: flag off e/ou `shortfall_in == 0` produz a trajetoria antiga.

**2. GDScript.** `tools/economy_integration_test.gd` (chaves aditivas de
status), `tools/economy_save_load_roundtrip_test.gd` (campos novos de `Group`
e o carimbo de `City`; load no meio da janela nao muda dividendo nem
carimbo) e `tools/economy_ai_test.gd` so' se a IA passar a enxergar a linha.

**3. Mundo 10 d sob lock** (`--days=10 --b2b=1 --r5-diag --agri-diag`): 0
violacoes, 0 travados, 0 falencias, `[bank-trace] resid` ~1e-5,
`bank_money_today` igual a soma dos emprestimos do dia e
`seasonal_credit_granted == 0` quando nenhuma janela abre em d1-10. **Nota
medida:** em d1-d30 a saida de fosfato e' ZERO nos dois runs do baseline
(`wholesale_payer.md` §12.4); 10 d provam conservacao, nao eficacia.

**4. Gate 90 d (§10.1),** mesmos args do baseline, sob `opengs-runs` (lock,
guarda de 6 GB, `--out` em `G:/opengs_tmp`): conservacao/67 + B2B >= baseline
(`phosphate >= 50,74%`, `fertilizer >= 23,50%`), N importado d31-90 >= 36%,
reaberturas >= 262, oferta de fosfato >= 252.327 t/d, `drift` na ordem do
baseline, food gate <= 21/179, ILO 179/179, conta de luz 2-5%. Escada
10 d -> 30 d -> 90 d; nunca saltar para 90.

**Pre-requisito de medicao (lacuna declarada).** O bloco `b2b` do gate e' um
retrato do d90; nao ha serie diaria de matched/blocked hoje
(`wholesale_payer.md` §12.5). O criterio do pico usa **`--agri-diag`**, que
**ja' existe**: `get_agriculture_status().fertilizer_today_t` por dia
(`c1_world_ai_365.gd:5582-5590, 5872-5884`) mede a compra real da lavoura,
que e' exatamente o que este credito quer mover. A serie diaria de B2B
(`--b2b-diag`, §12.5) entra como prova secundaria quando existir.

---

## 9. Criterio de sucesso (§10.1-safra)

Este bloco e' o **§10.1-safra**: o §10.1 do `wholesale_payer.md` aprova a linha
do pagador; este acrescenta o criterio do giro sazonal. Nenhum item daqui
substitui o §10.1 - ele se soma a ele.

**Definicao do pico (deterministica, congelada antes de rodar).** No JSON do
**baseline** 90 d, achar os 30 dias consecutivos de d1-d90 com a maior soma de
`agri_diag.days[].fertilizer_today_t`; gravar os indices dos dias no script da
sonda. O mesmo trecho e' lido no run novo. Sem essa definicao previa, "pico"
vira leitura de olho.

| # | criterio | campo do JSON | limite |
|---|---|---|---|
| K1 | compra de insumo no pico nao cai | soma de `agri_diag.days[].fertilizer_today_t` no trecho congelado | **>= baseline** (mesmos dias) |
| K2 | nenhum dia do pico despenca | minimo diario do trecho / baseline do mesmo dia | **>= 0,99** |
| K3 | casamento do fertilizante no d90 | `b2b` (matched/posted do fertilizante) | **ref. D-144 `money_gate90c`: 24,69%**; medido ON 23,33% (-1,36 p.p.) - ver nota 9.1 |
| K4 | bloqueio de caixa do fertilizante | `b2b.blocked_cash` por produto no d90; serie no pico quando `--b2b-diag` existir | **<= baseline** no trecho |
| K5 | credito saiu e voltou | `seasonal_credit_granted`, `seasonal_credit_refunded`, `banks[].loans`, `group.credit_season_outstanding` | `granted > 0`; `outstanding` cai depois da colheita |
| K6 | sem calote precoce | `banks[].defaults`, `banks[].writeoffs`, `group.credit_defaults` | **0 defaults** antes de `inicio_da_janela + duracao_da_colheita + 30 d` |
| K7 | conservacao | `invariant_violations`, `gate_ok`, identidade r3e | `0` violacoes, `gate_ok true`, residuo ~1e-7 |
| K8 | drift dentro da ordem | `drift` | ordem do baseline (credito aumenta M1; nao e' vazamento) |
| K9 | comida e emprego nao pioram | portao de comida, ILO, conta de luz | **ref. D-144: 23/179**, `179/179`, 2-5%; medido ON 24/179 (media 0,96471 vs 0,96251) - ver nota 9.1 |
| K10 | sem regressao de fosfato | oferta de fosfato d90, reaberturas | `>= 252.327 t/d`, `>= 262` |

**Leitura.** K1/K2 provam o que a feature promete (insumo na janela); K3/K4
provam que o efeito chega ao contrato; K5/K6 provam que o credito e' pago
pela safra e nao vira calote; K7-K10 provam que o mundo nao piorou. Se K1
passar e K3 nao, o gargalo do casamento esta em outro canal (preco, cais,
frota) - e o documento nao autoriza mexer nisso.

**Nota 9.1 (decisao declarada, padrao 10.1-E, 15/12/2026).** Os limites
originais K3 `>= 23,50%` e K9 `<= 21/179` foram escritos contra o baseline
`flagson_gate90` e ficaram superados pelo RE-PIN da D-144 (`money_gate90c`:
fertilizante casado/postado 24,69%, food gate v2 23/179). Alem disso, o gate
90 d termina antes do efeito da leva: 91% do credito concedido (33,85 M de
37,19 M) sai no dia 80, e no d90 **60,4% do carimbo (22,49 M) ainda nao foi
consumido**; a colheita que paga o claim cai depois do horizonte de 90 d.
A sonda valida com a DLL final (`G:/opengs_tmp/safra/final_on90.json`,
`OGS_THREADS=4`) mediu K3 **23,33%** (166.278,68/712.767,89) e K9 **24/179**
(media 0,96471 vs 0,96251 da base; pior TWN 0,2793) - melhora em relacao a
sonda pre-correcao (23,01% e 26/179) mas ainda **nao fecha** os criterios
literais antigos. **Decisao:** o gate 90 d nao aprova nem reprova a eficacia
de K3/K9 desta leva; a verificacao de eficacia exige sonda pos-colheita
(>= 120 d, cobrindo o fecho das janelas do d80 e a colheita) ou 365 d,
comparada ao baseline D-144. A flag continua **false** por padrao. A
amortizacao foi conferida: o servicing e' o generico (`repay_share=0,5` do
excedente sobre 30 dias de custo, `bank_period.cpp`), sem parcela antes da
colheita; na sonda final `repaid=37.040,28` (0,10% do concedido) e
`refunded=578,26`, entao o custo de 90 d nao e' amortizacao antecipada.

---

## 10. O que NAO se afirma

- Nao se afirma que isso leva o fertilizante a casar 100%. O §1 do
  `wholesale_payer.md` mede `blocked_cash` como um dos canais; capacidade
  ociosa (561 kt/d para um alvo de ~512) e realizacao de 0,223 mostram que
  caixa nao e' o unico.
- Nao se afirma que a compra local da fazenda deixa de ser limitada por
  estoque: `bought = min(need_t, market.stock)` (`agriculture.cpp:684-685`)
  nao muda. O credito compra **room de importacao** na cidade; a tonelada
  local continua saindo do estoque do mercado.
- Nao se afirma que semente e combustivel entram na conta: nao ha compra por
  cultura modelada; o dimensionamento usa fertilizante + folha/opex e declara
  o resto como ausencia.
- Nao se afirma aperto de credito **regional**: bancos sao por nacao/papel.
- Nao se afirma que o gate 90 d passa: `seasonal_credit_max_per_nation_day`
  (24), `seasonal_credit_lead_days` (10) e `seasonal_credit_revenue_share`
  (0,5) sao **defaults de jogo**, nao dados observados; o gate e' o ponto de
  calibragem.
- Fora de escopo desta leva: `state`/tesouro como tomador, i18n, UI,
  `decisions.json`, renegociacao nova (a D-126 continua valendo para o claim
  inteiro).

---

## 11. Arquitetura: modulo unico de credito

Decisao do dono, 12/12. Duas notas; valem para o desenho desta pagina e para
as levas seguintes.

**11.1 Creditos por perfil, nunca por caminho paralelo.**
Capacidade (§12 do `wholesale_payer.md`), safra (§13 / este documento) e os
perfis futuros (construcao/moradia na R7, frota na R8) sao **PERFIS de um
modulo unico de credito**, nao sistemas de credito separados. Todos usam a
mesma tubulacao - `bank.loans`/`bank.claims` e `group.debt` -, a mesma
amortizacao por fracao de receita (§3.5; `bank_period.cpp:735-780`), o mesmo
default (cfa67681; `bank_period.cpp:784-860`) e as mesmas invariantes I1-I6
(§7). O que varia entre perfis e' apenas elegibilidade e dimensionamento
(quem pede, quando, quanto), declarados no proprio perfil. **Proibido** criar
caminho de credito paralelo por setor: nada de banco/claim/amortizacao/
contador proprios por atividade. Em particular, commodities e agro **nunca
divergem** na semantica de divida - mesmo claim, mesmo servicing, mesmo
calote.

**11.2 Valvula plano B para o pico de plantio (registrada, nao acionada).**
Se, depois do credito ligado, o pico de plantio seguir patologico (§9, K1/K2
e o `--agri-diag`), a alavanca e' reduzir a **amplitude** sazonal por cultura
nas `definitions` - suavizar a janela/curva rumo a mediana. E' knob de
**DADOS**, nunca de engine: nenhuma regra de credito, limite ou invariante
muda por causa disso. A sazonalidade em si **fica** - o baseline convive com
ela (50,74% de casamento de fosfato).
