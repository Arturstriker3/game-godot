# Pagador por ator no atacado (B2B) — desenho

**Status:** implementado na forma MINIMA (a) (padrao F3) - ver §6 e §7.
Nenhuma constante calibrada. Onde o codigo atual nao permite afirmar, continua
**a confirmar**.
**Base do codigo:** `main` `d09bcc89` (flags default-ON) + esta leva
(`atacado/pagador`). Evidencia de medicao:
`G:/opengs_tmp/r6/flagson_verdict.md`, `fert2_diag.md`, `fert3_verdict.md`,
`fert4_verdict.md`, `fert5_verdict.md`, `fert6_verdict.md` e a sonda de 10 d
`G:/opengs_tmp/r6/pagador_on10.json`.

---

## 1. Problema

No snapshot do **d90** (não há série de `b2b`; `--r4-diag` não rodou), com o
mundo default-ON:

| bem | postado (t/d) | casado (t/d) | casado/postado | `blocked_cash` (t) | % do postado |
|---|---:|---:|---:|---:|---:|
| fertilizante | 647.775 | 152.221 | **23,5%** | 495.124 | **76,4%** |
| fosfato | 383.021 | 194.335 | 50,7% | 186.444 | 48,7% |
| gás | 605.337 | 178.905 | 29,6% | 413.581 | 68,3% |

Bloqueio por caixa agregado: **30,09 M XGS em 456 cidades**. O fertilizante é o
pior caso e é o insumo do N — 76,4% do que ele posta é recusado **pelo caixa do
comprador**, não por preço, cais ou frota (esses têm contadores próprios).

Ressalva de base, para não ler o número errado: `blocked_cash` é fechado sobre o
`room` do comprador — `shortfall = min(room, room − delivered)`, valorizado ao
preço executado da célula (`b2b.cpp:582-599`), enquanto o postado sai de
`b2b_posted_t` (`b2b.cpp:101-102`). A razão "76,4% do postado" **compara** duas
bases diferentes; ela não diz que 76,4% da demanda postada é bloqueio de caixa
puro.

**O que já foi medido e descartado** na cadeia (fert2–fert6):

- **Sazonalidade e reserva:** fosfato não tem janela de plantio (fev–mar é o pico,
  83,5% da média IFA) e a reserva nunca acaba (D-086) — não explicam a hibernação
  (`fert2_diag.md` §2.1).
- **Falta declarada de insumo na cadeia:** o `input_unavailable` do run era
  `containers`/`flour`, não fosfato/fertilizante (`fert2_diag.md` §1).
- **Alvo de produção:** somar a demanda postada da lavoura ao alvo derivado não
  moveu o N (6,26 → 6,278 Mt, 20,4%) — o gargalo medido passou ao **casamento**
  (`fert3_verdict.md`).
- **Gás como gargalo direto do N:** atribuição ≈ 0% (`fert6_verdict.md` §6).
- **Capacidade:** sobra (561 kt/d para um alvo de ~512) — o que falta é
  realização (0,223) e, no último mês, a produção já **supera** as vendas
  (125,6 vs 106,7 kt/d), ou seja, o gargalo migrou de oferta para **demanda
  realizada/casamento** (`fert6_verdict.md` §2).

O que sobra medido e não explicado: **o caixa do comprador no match**. Este
documento propõe mudar **quem paga** esse contrato.

## 2. Proposta mínima

**Hoje (fato no código):** o comprador do contrato B2B é a **cidade**
(`b2b.cpp:263-268`, `270/296`), e o teto de pagamento é
`buyer.trade_firm_room(abroad)` (`arbitrage.cpp:229/243`), que devolve o
**sub-saldo de firmas da cidade + claim sacável** (`firm_internal_room()`,
`sim_types.h:2414-2427`, com `firm_liquidity()` em `sim_types.h:2325-2328`).
Quem paga é o **pool municipal** — nunca um ator nomeado.

**Proposta:** cada contrato B2B passa a ser pago pelo **caixa do ator comprador**
(planta/distribuidor), com o pool da cidade como fallback declarado.

1. **Resolver o ator.** Hoje a demanda é anônima por cidade×produto (`city_demand`)
   e `Building` não tem caixa próprio (`sim_types.h:338-382`). O único leitor de
   "caixa do dono" existente é `industry_owner_cash()`
   (`industry_investment.cpp:64-82`): `owner=state` → governo da cidade;
   `owner=private` → `city.firm_liquidity()` (**o mesmo pool**); dono nomeado →
   `group.liquid_cash()`. Ou seja, para comprador `private` a proposta é
   **neutra**; ela só muda o resultado onde o comprador é grupo/empresa/estado
   identificado. O mapeamento cidade×produto → dono é **a confirmar** (não existe
   hoje).
2. **Precedente em produção.** O combustível da usina (F3) já é adiantado do dono:
   `crisis::debit_plant_owner` (`crisis.cpp:775-812`; empresa > grupo > estado)
   debita o ator e o valor entra no pool da cidade por `buyer_city.firm_receive`
   (`b2b.cpp:474-482`), com teto do dia e acumulador anti-dupla contagem
   (`plant_fuel_prepaid_day_`, `b2b.cpp:206-210, 481-482`).
3. **Ordem de pagamento.** (1) caixa do ator; (2) crédito/limite — D-126
   `crisis::borrow_city` (`b2b.cpp:187-191`) ou `crisis::borrow_group`
   (`crisis.cpp:269-286`), ambos registrando M1 em `bank_money_today`/`crisis_loans`;
   (3) não fecha → o shortfall vai para `blocked_cash` (`b2b.cpp:582-599`).
4. **Conservação soma-zero.** Débito do comprador = crédito do vendedor. Duas
   formas:
   - **(a) mínimo, padrão F3:** o ator debita e o pool recebe; `settle_shipment`
     segue debitando o pool (`trade_firm_pay`, `arbitrage.cpp:316-322`) e
     creditando o vendedor (`seller.firm_receive(goods_value)`,
     `arbitrage.cpp:345`). Duas pernas de transferência, `money_total` inalterado.
   - **(b) direto:** `settle_shipment` debita o ator. Exige estender
     `ShipmentParams`/`settle_shipment`, que hoje só conhecem cidades — custo e
     superfície de regressão **a confirmar**.

## 3. Invariantes

- **`money_total` conservado dia a dia:** débito do comprador = crédito do
  vendedor. A perna de crédito continua em `paid`/`goods_value`/`freight`
  (`arbitrage.cpp:321-345`, frete em `346-359`). Se o fallback for **crédito**,
  não é conservação no mesmo dia: é criação de M1 que o invariante registra em
  `bank_money_today` (`b2b.cpp:187-191`) e `crisis_loans` (`crisis.cpp:262`).
- **Nenhum pagador duplo:** o mesmo contrato não pode sair do pool **e** do ator.
  Molde: acumulador por ator×produto×dia (`b2b.cpp:206-210, 481-482`), e o
  `blocked_cash` só fecha depois do adiantamento (`b2b.cpp:508-510, 549-606`).
- **`blocked_cash` reflete o caixa do ator:** `room` deixa de ser
  `trade_firm_room` e passa a ser a room do ator. O contador muda de significado
  no mesmo commit — `b2b_blocked_cash_t`/`_value` e `blocked_cash_city`
  (`status_cache.cpp:820-844`) e o bloco de save (`save_state.cpp:1166-1167`,
  `1555-1556`) herdam a mudança.
- **Sem dívida nova invisível:** todo caminho de crédito publica M1 no invariante
  (ver acima); nenhum ator pode ficar devedor sem registro.

## 4. Plano de teste

- **Caso novo no bloco mercado/b2b:** `gdextension/tests/test_b2b.cpp`, ao lado do
  caso existente "B2B: blocked_cash mede o shortfall unico por comprador"
  (`test_b2b.cpp:399`). Se a opção (b) for escolhida, `gdextension/tests/test_market_block.cpp`.
  Asserções: (i) ator com caixa e comprador sem pool → lote fecha e
  `blocked_cash = 0`; (ii) ator sem caixa → `blocked_cash` = shortfall e pool
  intacto; (iii) Σ débitos (ator + pool) = Σ créditos (vendedor + frete) e
  `money_total` igual antes/depois; (iv) adiantamento parcial **não** debita duas
  vezes.
- **Sonda de 10 d:** `--b2b=1 --r3-diag` (mesmo caminho do gate; a sonda default
  de 10 d é a régua de drift da leva flags).
- **Mini-gate de 31 d:** comparar `blocked_cash` / `matched` / `posted` por bem
  antes×depois, mesmo HEAD e mesma semente; exigir 0 dias travados e 0 violações.
- **Critério de aceite:** matched/posted do fertilizante **sobe** acima de 23,5%
  com `money_total` fechando e `blocked_cash ≤ room` (nunca acima do postado);
  nenhum outro bem piorar além do ruído da sonda.
- **O que NÃO se afirma:** que isso resolve o N (o último mês tem produção >
  vendas — `fert6_verdict.md` §2); que o número de cidades com bloqueio cai (o
  comprador `private` usa o mesmo pool); nenhum valor previsto de matched; nenhuma
  constante calibrada.

## 5. Riscos

- **Comprador sem caixa próprio (planta nova) trava mais:** o adiantamento do F3
  tem teto (custo local esperado do dia, `b2b.cpp:195-243`); um comprador novo sem
  grupo cai no estado, e o estado é a nação.
- **Interação com D-126/crédito:** hoje o empréstimo municipal é tomado **antes**
  do match do fertilizante (`b2b.cpp:163-193`). Pagar por ator obriga a decidir se
  o crédito é da cidade ou do grupo (`borrow_group` existe) e cria racionamento
  entre atores.
- **Hierarquia de compradores:** a fila ordena por `coverage_gap`
  (`b2b.cpp:376-382`); com room por ator, quem tem caixa entra na frente — a
  ordem deixa de ser só de necessidade.
- **Dupla contagem:** se a cidade continuar pagando **parte** do contrato, é
  preciso regra explícita por perna (ator → pool → vendedor) ou o mesmo valor sai
  duas vezes.
- **Exige decisão do dono:** (i) a fonte de identidade do ator por célula
  cidade×produto; (ii) se o crédito do fallback é municipal (D-126) ou do grupo;
  (iii) se o caixa do ator pode furar a fila por `coverage_gap`.
- **a confirmar:** mapeamento cidade×produto → dono; viabilidade de debitar o ator
  dentro de `settle_shipment` sem alterar a assinatura pública.

## 6. Decisoes adotadas (implementado)

As tres decisoes do dono foram fechadas e implementadas na forma MINIMA (a)
(padrao F3). O codigo vive em `gdextension/src/sim/blocks/market/b2b.cpp`.

- **D1 - identidade do ator = o que JA' existe na celula cidade x produto.**
  Nao ha ator novo nem tabela nova. O pagador e' o dono do(s) predio(s)
  consumidor(es) daquela celula em `city_input_demand` (receita/insumo do
  predio): `national:<g>`/`foreign:<g>@<n>` -> `Group::liquid_cash()` (mesmo
  leitor de `industry_owner_cash`, `industry_investment.cpp:64-82`);
  `state` -> `government_budget`. `private` NAO e' ator: o caixa dele E' o pool
  da cidade, entao a celula cai no comportamento atual (sem transferencia
  inutil). A usina continua no F3 (`power_fuel_plants`, `b2b.cpp:195-243`); a
  celula de combustivel NAO recebe o adiantamento generico (sem pagador duplo).
  Celula sem ator identificado -> nenhum pagador por ator (comportamento atual).
- **D2 - fallback = pool municipal, registrado.** O ator adianta so' o que
  falta para ESTE lote (`amount * delivered - room`), credita o pool
  (`firm_receive`) e o `settle` segue debitando o pool (duas pernas,
  soma-zero). Ator sem caixa -> nenhum debito, o pool paga como hoje.
  Diagnostico: `[b2b-payer] day=... layer=... actor_prepaid=... pool_fallback=...`
  no stdout (sem UI, sem save); o recusado continua publicado em
  `blocked_cash_t/_value` (`status_cache.cpp:819-844`), que e' o numero do
  `--r5-diag`. Nenhum `borrow_*` novo: o credito do fallback continua sendo o
  municipal/F3 que ja' publica `bank_money_today`/`crisis_loans`.
- **D3 - fila e ordem de pagamento inalteradas.** O comparador de compradores
  (`coverage_gap`, `b2b.cpp:376-382`) nao foi tocado; o ator adianta DEPOIS da
  admissao por cais/frota e antes do `settle`, apenas para cobrir o caixa. O
  estado `blocked_cash` continua fechado sobre o `room` do comprador.

**Desvio declarado (menor caminho):** o acumulador por ator x produto x dia e'
LOCAL da chamada `trade_b2b_contracts` (nao ha membro novo em
`sim_core.h`/`world_state.h`, fora do escopo). Nao ha dupla contagem entre as
camadas nacional e mundial porque o credito fica no proprio pool: a camada
seguinte le `trade_firm_room` ja' com o valor adiantado e so' debita o que
ainda falta. O teto por lote (`room * preco`) ja' limita o total do dia.

**Nao implementado nesta leva (honesto):** a demanda de fertilizante da lavoura
(`agriculture_fertilizer_demand_posted`) nao e' um insumo de `Building`; a
celula de fertilizante nao encontra ator e cai no pool (D2). O mesmo vale para
qualquer demanda sintetica sem predio consumidor. O elo `private` continua
neutral por construcao (o caixa do dono e' o pool).

## 7. Medicao (sonda 10 d sob lock)

Artefatos: antes `G:/opengs_tmp/r6/b2b_on10.json` (mesmo `money_start`;
o artefato de antes tinha `stalled_days=3`, entao ele e' usado so' como leitura
de contadores, nao como gate); depois `G:/opengs_tmp/r6/pagador_on10.json`
(`--days=10 --r5-diag --b2b=1 --power-fuel=1`, a mesma combinacao do artefato
de antes). O pipeline `tools/c1_world_ai_365.gd` roda com os defaults do HEAD;
nesta sonda `day0_goods` esta OFF, entao fertilizante/fosfato NAO sao postados
(0/0 antes e depois) - a leitura deles fica **a confirmar** com a flag ligada.

| bem (t) | postado antes -> depois | casado nac. antes -> depois | casado mund. antes -> depois | blocked_cash antes -> depois |
|---|---:|---:|---:|---:|
| gas | 1.262.454,7 -> 554.907,5 | 310.811,5 -> 202.005,9 | 71.840,7 -> 89.370,4 | 659.459,6 -> 150.647,0 |
| carvao | 2.545.677,6 -> 1.613.054,8 | 1.163.086,9 -> 1.113.860,4 | 261.631,0 -> 283.285,5 | 1.039.015,0 -> 199.519,0 |
| algodao | 18.765,7 -> 18.964,1 | 1.004,5 -> 944,9 | 160,7 -> 45,8 | 4.618,1 -> 494,8 |
| quimicos | 72,2 -> 989,8 | 32,2 -> 71,8 | 39,5 -> 651,3 | 0,4 -> 266,7 |
| enxofre | 0 -> 21.072,9 | 0 -> 3.205,2 | 0 -> 17.670,5 | 0 -> 190,8 |
| petroleo | 1.207,9 -> 2.001,7 | 531,4 -> 1.392,4 | 592,6 -> 564,6 | 83,9 -> 44,7 |
| diesel | 178.382,6 -> 76.018,0 | 574,7 -> 834,2 | 221,7 -> 134,9 | 28.083,8 -> 13.432,3 |
| madeira | 327.588,3 -> 145.460,9 | 1.590,5 -> 829,7 | 45,4 -> 6,9 | 22.211,4 -> 5.938,9 |
| fertilizante | 0 -> 0 | 0 -> 0 | 0 -> 0 | 0 -> 0 |
| fosfato | 0 -> 0 | 0 -> 0 | 0 -> 0 | 0 -> 0 |

- **Gate da sonda nova:** falencias **0**, violacoes de invariante **0**, dias
  travados **0**; `money_start` **6.554.542.411,14514** (identico ao de antes),
  `money_end` 6.585.857.659,24602 (antes 6.592.479.527,3314); drift negativo
  como no artefato de antes.
- **Hash medido (`trajectory_sha256`):**
  `71262009dfd759fb8815b619ecc1f89a571ba6a4446e2d10e12b456b12ae3f2f`
  (antes `b46df899a12466c42c2b128080c991591c0bd195e031336e1b10c7bbed1a13a3`;
  muda por construcao). Nao ha hash de save publicado por esta sonda.
- **Adiantamento do ator no diagnostico:** ~31 k (dia 1) a ~88 k (dia 10) na
  camada mundial; o pool ainda recusa ~5,8 M a ~28,8 M por dia (o fallback D2 e'
  o canal dominante). O numero e' a soma das linhas `[b2b-payer]`, nao uma
  constante de calibracao.
- **Testes C++:** `sim_unit_tests` **604/604 casos**, **24.584 assercoes**,
  exit 0; `-tc="B2B:*"` **11/11** (8 antigos + 3 novos). Casos novos em
  `test_b2b.cpp`: ator com caixa -> `blocked_cash=0`; ator sem caixa ->
  `blocked_cash` = shortfall e pool intacto; adiantamento parcial nao debita
  duas vezes (`money_total` conservado).
- **O que NAO se afirma:** que o N melhora; que o numero de cidades bloqueadas
  cai; que o fertilizante/fosfato melhoram nesta sonda (flag OFF); nenhuma
  constante ou direcao de calibracao. A queda/realocacao de postado entre bens
  (gas, carvao, enxofre) e' efeito medido da mudanca no mundo de 10 d, nao
  previsao.

## 8. Correcao adotada: reserva de capital de giro do grupo

**Problema:** o grupo B2B paga do `Group::liquid_cash()` e, no MESMO dia, o
fiscal distribui 80% do lucro acumulado e o investimento consome caixa. O
pagador do dia seguinte chegava sem caixa e o lote caia no `blocked_cash`.

**Regra (implementada):**

- **Reserva alvo** = `kGroupWorkingCapitalDays` (2,0) x media movel simples
  das compras B2B diarias do grupo, janela de 30 dias
  (`kGroupWorkingCapitalWindowDays`), crescendo de 1 ate 30 amostras. A
  primeira amostra ja' define a media; cada virada de dia fecha uma amostra
  (inclusive 0 nos dias sem compra). Constantes em
  `gdextension/src/sim/sim_constants.h`; o estado vive em `Group`.
- **Dividendos** (`fiscal.cpp`) e **investimento/manutencao**
  (`industry_investment.cpp`, os dois chamadores de `industry_debit_owner`)
  enxergam `spendable_cash() = max(0, liquid_cash - reserva)`. A saida e'
  limitada a esse valor; nada e' zerado alem do retido e o caixa nunca fica
  negativo.
- **Pagador B2B** continua enxergando `liquid_cash` CHEIO (`b2b.cpp`). A
  reserva existe exatamente para ele; o **cap de caixa** do pagamento nao
  mudou (o pago segue `min(demanda, liquid_cash)`).
- **Conservacao:** a reserva e' uma trava de SAIDA, nao um fluxo. Nao ha
  transferencia, credito ou debito novo; o dividendo continua sendo
  `money_total` constante (caixa do grupo -> familias). A media movel e'
  serializada no save (chaves aditivas do bloco de grupos) para o load no meio
  do dia nao divergir; save anterior carrega com a janela vazia e reconstroi.

**Sensibilidade:** k = 1 cobre medio dia de compras B2B; k = 2 cobre um dia
tipico com folga de um dia; k = 3 (ou mais) acumula caixa ocioso e reduz
dividendo sem necessidade. A escolha k = 2 parte da escala medida: bloqueio
diario por caixa no B2B ~16,8-17,7M XGS/dia, a mesma ordem do lucro dos grupos
~16,3M/dia.

### 8.1 Correcao R6-RISCO 1: a janela e' alimentada pela DEMANDA

**Problema (espiral):** a media movel era alimentada pelo valor **PAGO**
(`paid`, ja' capado por `Group::liquid_cash()`). Um grupo descapitalizado
pagava ~0, registrava ~0, a reserva alvo ficava ~0 e dividendos/investimento
(`spendable_cash = liquid_cash - reserva`, com reserva ~0) drenavam qualquer
caixa que entrasse. O grupo nunca reconstruia capital de giro: o pagador do dia
seguinte continuava sem caixa, e o ciclo se repetia.

**Regra nova (implementada em `b2b_debit_owner`, `b2b.cpp`):**

- A janela da reserva recebe a **DEMANDA** pedida ao grupo no lote
  (o `amount` residual do lote, **antes** do cap de caixa), nao o pago. O
  **pago continua identico**: `paid = min(demanda, max(0, liquid_cash))` e' o
  valor debitado e o retorno do helper.
- **Dedupe por (grupo, lote):** um grupo com N predios consumidores na mesma
  celula recebe N chamadas no mesmo lote (a demanda, depois os residuos depois
  de cada predio anterior pagar). Um `std::set<std::string>` criado no inicio
  de cada lote (dentro do laco de ofertas) guarda o id do grupo que ja' foi
  anotado, e a anotacao ocorre uma unica vez: e' a demanda realmente pedida ao
  grupo naquele lote, sem contar o residuo duas vezes.
- **Sem mudanca:** `b2b_spend_note`/`b2b_spend_advance_day`/
  `working_capital_reserve`/`spendable_cash` nao mudaram de logica; as chaves
  do save (`groups[*].b2b_spend_*`) e o contrato `money.writes.json` nao
  mudaram; a estrada `state`/`private`/dono ausente nao tem janela e continua
  devolvendo 0.

**Nota honesta sobre o numero 1,35B/dia:** esse valor era ARTEFATO de um
contador ACUMULADO (somatorio do recusado ao longo dos dias lido como fluxo
diario). O fluxo diario real de bloqueio por caixa e' ~16,8-17,7M XGS/dia. A
reserva foi dimensionada por esse fluxo, nao pelo artefato.

**Sonda 10 d sob lock** (`G:/opengs_tmp/r6/reserva_on10.json`, args
`--days=10 --r5-diag --b2b=1`; antes `pagador_on10.json`):

- `trajectory_sha256` **inalterado**: `71262009dfd759fb8815b619ecc1f89a571ba6a4446e2d10e12b456b12ae3f2f`
  antes e depois. O hash de trajetoria nao carrega caixa de grupo nem credito
  pendente das familias, entao uma mudanca de reparticao DENTRO de
  `money_total` nao o move. A prova de que o codigo novo rodou nao e' "bytes do
  save": e' a DLL debug do GDExtension reconstruida do codigo novo + a sonda
  nova executada com ela (o documento de save muda de bytes pelas chaves
  aditivas da reserva, mas isso nao e' evidencia de execucao).
- Nesta sonda de 10 d a reserva **nao trava nada**: o caixa dos grupos fica
  acima de k x media e a distribuicao de 80% nao encosta na reserva. Os
  contadores B2B (postado/casado/bloqueado) sao identicos aos de antes; a
  prova do mecanismo e' o caso unitario, nao a sonda.
- Conservacao: `invariant_violations` 0, `stalled_days` 0, falencias 0;
  `r5_diag.maslow.violations` 0, `max_identity_error` 2,1316282072803e-14 e
  `max_double_entry_error` 4,436555276921e-16 (efetivamente zero). O drift de
  dinheiro de 0,0047776406 e' o mesmo de antes da mudanca (nao introduzido
  aqui).
- `money_start` 6.554.542.411,14514 e `money_end` 6.585.857.659,24602, os
  mesmos de `pagador_on10.json`.
- **Testes C++:** `sim_unit_tests` 605/605 casos, 24.602 assercoes, exit 0;
  caso novo em `test_b2b.cpp` (reserva k x media; dividendo reduzido em
  ~reserva; caixa >= 0; soma-zero no dia; pagador B2B paga o lote no dia
  seguinte com `spendable` 0).

### 8.2 Medicao 10 d sob lock (correcao R6-RISCO 1)

Sonda `G:/opengs_tmp/r6/reserva2_on10.json` (args `--days=10 --r5-diag
--b2b=1`), executada com a MALHA NOVA: a DLL debug do GDExtension foi
reconstruida de `gdextension/build-debug` para `gdextension/bin` antes da
sonda, sob o lock global (guarda de 6 GB). A prova de que o codigo novo rodou
e' a DLL recompilada + esta sonda, nao "bytes do save".

- `trajectory_sha256` = `71262009dfd759fb8815b619ecc1f89a571ba6a4446e2d10e12b456b12ae3f2f`,
  **identico** a `reserva_on10.json`; `money_start` 6.554.542.411,14514 e
  `money_end` 6.585.857.659,24602, os mesmos de antes.
- Comparacao chave-a-chave com `reserva_on10.json` (mesmo tamanho, 73.261.245
  bytes): a **unica** diferenca e' `wall_s` (123,931 -> 111,088 s). Todo o
  resto do documento e' identico. Ou seja, em 10 d a troca da fonte da amostra
  nao move nenhum estado publicado da trajetoria - esperado, porque o hash e
  `money_total` nao carregam caixa de grupo e o dividendo e' transferencia.
  Isso NAO prova execucao nem "melhora no N": a prova do mecanismo e' o caso
  unitario.
- Hash do arquivo: `275a4506d11fc326c91f7a8b325e60d51944e1a49e558df0b368627401b72b9c`
  (`reserva_on10.json`: `da2740ff94bef2c0f0d22dfb97660bf033220ce02079075571cfa8754044bcfd`;
  a diferenca e' so' `wall_s`).
- Conservacao: `invariant_violations` 0, `stalled_days` 0, falencias 0
  (`bankruptcies` 0, `service_bankruptcies` 0), `r5_diag.maslow.violations` 0,
  `max_identity_error` 2,1316282072803e-14, `max_double_entry_error`
  4,43655527692067e-16 e drift 0,0047776406 - os mesmos de antes.
- **Testes C++:** `sim_unit_tests` **605/605** casos, **24.623** assercoes,
  exit 0; `-tc="B2B:*"` **12/12** (o arquivo tem 12 casos com o prefixo
  `B2B:`; o "11/11" de §7 era anterior ao caso da reserva). O caso da reserva
  foi ESTENDIDO (nao somou caso): grupo com caixa zero nao paga o lote, mas a
  janela acumula pela demanda; na virada de dia a media/reserva nascem da
  demanda; com caixa 3 x demanda o `spendable` e' positivo e o dividendo nao
  drena abaixo da reserva.
- **O que NAO se afirma:** que o N melhora, que o bloqueio por caixa cai ou
  qualquer direcao de calibracao nesta sonda de 10 d.

## 9. Ordem ator-primeiro, identidade e anti-dupla por lote (R6)

**Ordem (`b2b.cpp`):** o dono do predio consumidor paga PRIMEIRO o valor CHEIO
do lote via `b2b_debit_owner`; o pago entra no pool (`firm_receive`) e o
`settle_shipment` cobre so' o RESIDUO (demanda anotada = valor PEDIDO).

**Identidade:** `b2b_consumer_group_index` resolve `building.owner` ou o
`partner_group` do JV; estatal genuino segue `state`, `private` sem grupo no pool.

**Anti-dupla (FirmOnly POR LOTE):** se ESTE lote recebeu adiantamento do
TESOURO (`payer_group < 0`), `lot_params.payment = FirmOnly`: o settle paga
so' do caixa de firmas ja' creditado e `government_budget` nao e' debitado de
novo; o estorno devolve o nao consumido ao MESMO tesouro. Lote de grupo mantem
o modo. `cap_by_payable` **nao** e' efeito deste desvio: ja' vale `true` para
TODO settle B2B (`b2b.cpp:594`, `shipment_params`, antes do laco de lotes).

**Sonda 10 d** (`atorfirst2_on10.json`): hash
`a5ae93753b0093471e89111a217cd7d4c091efa3ebcef84cf713628712d96037`; 0
violacoes/travados/falencias/maslow; `money_end` 6.584.403.611,12 (antes
6.585.768.761,18; dia 0 mudou por D4/perf, secao 10); `actor_prepaid` 10 dias
unicos (dia 1 repetido com 0) = 27.043.699,39 (sem dedupe: idem).
## 10. D4a/D4b/D5: grupo paga e estorno do adiantamento (R6, 11/12/2026)

**D4a - propriedade da industria semeada (`definitions_loader.cpp`, bloco do
bootstrap):** as plantas industriais do catalogo nascem `owner="private"` com
`funding: none` (ativo herdado do dia 0: sem debito no orcamento municipal e sem
credito de obra no setor de construcao; o custo continua como valor de livro).
Sao empresas reais, nao estatais. Usinas de energia seguem o mix declarado de
`state_ownership` (`power/plants.cpp`, inalterado) e as utilidades publicas
continuam `state`. Nenhum arquivo de `data/definitions/**` mudou: a mudanca e' no
codigo que le o dado. A industria de bens do `goods_seed_apply` ja' nascia
`private` e nao foi tocada.

**D4b - segunda passada de promocao a grupos (`investment.cpp` +
`economy_sim`/`definitions_loader`):** o `seed_groups` do dia 0 roda em
`initialize_world` ANTES de `seed_industry`/`seed_goods_day0`; por isso a
industria recem-semeada ficava sem grupo dono e o pagador B2B caia no tesouro
municipal. A regra de promocao foi extraida para
`SimCore::promote_private_buildings_to_groups()` (o `seed_groups` continua com o
guard de `groups_seeded`/`groups.empty()` e passa a chama-la) e o fim de
`seed_industry()` chama a segunda passada. Idempotencia: a passada so' agrupa
predios ainda `private` (os promovidos carregam `national:<grupo>`), o serial do
id vem de `ws_.groups.size()` (a primeira passada continua numerando de 0, como
antes) e `ws_.group_lookup` acompanha. Sem predio `private`, e' no-op: repetir
nao cria grupo nem colide id. Fica em `seed_industry` (e nao no tick) porque o
`industry_seeded` faz a semeadura rodar uma unica vez, inclusive quando o
harness de medicao chama `seed_industry` antes do primeiro tick - um guard por
tick deixaria o mundo da sonda sem a promocao. Consistencia: o predio promovido
e' elegivel ao pagador B2B (`actor_consumers`) desde o primeiro contrato, e o
dinheiro do grupo (nao o tesouro) paga as compras.

**D5 - estorno do adiantamento (`b2b.cpp`):** a ordem continua ator-primeiro
(o dono credita o valor CHEIO no pool) e o `settle_shipment` consome o pool pelo
que liquidou (`settled.paid`). A diferenca `adiantado - settled.paid` - que
antes ficava no pool municipal, isto e', dinheiro do comprador em outro caixa -
volta ao MESMO pagador no mesmo dia simulado:

- `b2b_debit_owner` ganhou `payer_group` (vazio = tesouro municipal); cada
  debito bem-sucedido entra em `prepayers` com o grupo/tesouro que pagou;
- `b2b_refund_prepay` saca do pool (`City::trade_firm_pay`, mesmo `abroad` do
  contrato) e credita os pagadores na ordem do debito, cada um no maximo pelo
  que adiantou: sem dupla contagem (so' a diferenca paga) e sem creditar quem
  nao pagou; grupo ausente no mundo (save editado) devolve ao tesouro - o
  dinheiro nunca se cria nem desaparece;
- recusa/cancelamento no mesmo dia (`settled.settled=false`, `settled.paid=0`)
  cai no mesmo caminho: a devolucao e' integral.

O diagnostico `[b2b-payer]` (stdout, sem save/UI) ganhou `by_group`,
`by_treasury` e `refunded` - `actor_prepaid` continua sendo o adiantado bruto.

**Testes (C++ `sim_unit_tests`, 4 casos novos):** D4b - a segunda passada
promove a industria privada nova, nao duplica grupo nem recomeca a numeracao;
D4 - o consumidor privado promovido paga do caixa do grupo com o tesouro
intocado; D5 - recusa devolve tudo ao caixa do grupo e recusa com comprador
`state` devolve ao tesouro sem creditar grupo nenhum (soma-zero em ambos).
Suite completa: **612/612** casos, 24.702 assercoes, exit 0.

**Sonda 10 d sob lock** (`G:/opengs_tmp/r6/grupos_on10.json`, args `--days=10
--r5-diag --b2b=1`, exit 0; log `grupos_on10.log`): `final_day` 10, `wall_s`
550,032; `money_start` 6.524.415.982,90 -> `money_end` 6.584.403.611,12; drift
0,009194 (max diario 0,009434); violacoes 0, falencias 0, travados 0;
`trajectory_sha256`
`a5ae93753b0093471e89111a217cd7d4c091efa3ebcef84cf713628712d96037`.
`actor_prepaid` (soma d1-10, primeira serie de cada dia): nacional
**1.266.253,48** (100% grupo) + mundial **25.777.445,91** (99,84% grupo,
42.275,41 de tesouro) = **27,04M** - antes da D4a/D4b o nacional era **0** e o
mundo quase todo `state`, isto e', o adiantamento vinha so' do tesouro
municipal. `refunded` 1.001.706,42 (nacional) + 25.537.280,10 (mundial).

**Nota honesta:** o estorno e' grande (98,1% do adiantado - 26.538.986,51
devolvidos sobre 27.043.699,39; 98,13% exatos) porque o
`settle_shipment` da camada mundial quase nao consome o credito do pool - o
`trade_firm_pay(abroad=true)` e' limitado pelo sub-teto externo do R1a, nao pelo
caixa cheio - e o lote aprovado pelo cais/frota costuma ser menor que o pedido.
D5 garante que essa parcela NAO fica no caixa errado; reduzir o atrito (o ator
pagar so' o que o settle vai consumir) e' decisao de desenho fora desta leva.

**Limitacao medida (D5).** O pool NAO e' earmarked: dos **27.043.699,39**
adiantados em 10 d, **26.538.986,51 (98,1%)** voltaram no mesmo dia e so'
**504.712,88 (1,9%)** foram consumidos pelo proprio lote (`blocked_cash` do dia
10 = **6.775.127,18**: nao e' falta de liquidez no settle). O prepay e'
dimensionado pre-cap (cais/frota cortam a quantidade depois) e o credito e'
absorvido pelos outros lotes da mesma cidade - sem earmark, a identidade do
pagador nao controla QUAL lote o dinheiro paga.

**Consolidacao:** o codigo desta secao (`economy_sim.cpp`,
`edge/definitions_loader.cpp` e `sim/blocks/market/b2b.cpp`) entrou no commit
`887b24ea`, que consolida o D4b em `seed_industry` e o diagnostico
`by_group`/`by_treasury`/`refunded` do `[b2b-payer]`; a evidencia acima foi
medida com esse estado.

### 10.1 Decisao do orquestrador: gate estrutural, nao "maioria grupo" (R6, 11/12/2026)

**Criterio de gate.** A aprovacao da linha do pagador NAO exige "a maioria do
`actor_prepaid` vir dos grupos". O criterio e' estrutural e NAO se apoia em
comparar `pool_fallback` com lucro de grupo: `pool_fallback` e'
`full_value - paid_by_actor`, somado no laco de lotes **ANTES** dos caps de
cais/frota/caixa do `settle_shipment` - isto e', o pedido que o pool nao
atendeu, nao o dinheiro que saiu do caixa. O fluxo realmente liquidado e'
`matched_value`: **21,36 M em 10 d (~2,1 M/dia)** na sonda `atorfirst2_on10`
(contra `pool_fallback` de 890,9 M no mesmo periodo), de modo que os
`~117 M/dia` de `pool_fallback` no `pagfull_gate31` e os `~16 M/dia` de lucro
de grupo sao grandezas diferentes e nao se comparam. O pool NAO e' dinheiro sem
dono: e' o caixa das trade firms de cada cidade somado ao orcamento municipal -
atores legitimos do atacado, como os grupos. O gate e': **(1) secao 67** (as
bandas/fechos do dia continuam fechando); **(2) B2B matched/blocked melhor que o
baseline** (o pagador por ator nao piora o casado nem o bloqueio de caixa);
**(3) conservacao** (o invariante de dinheiro do dia fecha:
`invariant_violations=0` e a identidade r3e com residuo ~1e-7). A reforma do
fluxo de lucro (predios criados no tick / caixa do grupo) fica como
**aprofundamento FUTURO, nao bloqueador**.

**Sonda de boot - consumidores B2B por dono.** Contador descartavel no laco de
`actor_consumers` (`b2b.cpp`; descartado, nao commitado), com `--days=4` e de
novo na sonda de 10 d. A contagem e' **identica em todo dia de 1 a 10**:

| classe | predios | participacao |
| --- | ---: | ---: |
| `state` | 12 | 0,03% |
| `private` COM grupo (`owner`/`partner_group`) | 40.982 | 99,69% |
| `private` SEM grupo (excluidos; `owner=="private"`) | 114 | 0,28% |
| total consumidores | 41.108 | 100% |

A contagem nao aumenta dia a dia: a IA **nao** cria consumidor `private` sem
grupo no tick, os 114 sao estruturais (dia 0). Por construcao eles pertencem ao
pool (fonte e destino sao o mesmo caixa privado agregado), entao **nao houve
mudanca em `b2b.cpp`** por essa hipotese.

**Sonda 10 d (`grupos2_on10.json`).** `--days=10 --r5-diag --b2b=1`, exit 0,
`wall_s` 769,264; `final_day` 10; `money_start` 6.524.415.982,90 ->
`money_end` 6.584.403.611,12; `drift` 0,009194 (max diario 0,009434);
`invariant_violations` 0, falencias 0, travados 0, `gate_ok` true;
`trajectory_sha256`
`a5ae93753b0093471e89111a217cd7d4c091efa3ebcef84cf713628712d96037`.
`actor_prepaid` (soma d1-10): nacional **1.266.253,48** (100% grupo) + mundial
**25.777.445,91** (99,84% grupo; 42.275,41 de tesouro) = **27,04M**. `refunded`
1.001.706,42 (nacional) + 25.537.280,10 (mundial) = 26.538.986,51 (98,13%;
a soma dos dois valores ja' arredondados da 26.538.986,52 - o total exato do
log e' 26.538.986,512283).
Esses numeros reproduzem ao centavo a sonda da secao 10 (mesmo sha), o que confirma
determinismo sob o HEAD `99fd8494`.

**Drift - veredicto.** O campo `drift` do JSON e'
`(money_end - money_start)/money_start`, isto e', CRESCIMENTO da oferta de
dinheiro - nao um residuo de conservacao. Nos dois runs de 31 d:
`pagfull_gate31` `drift` 0,012043 (78.573.181,4 sobre 6.524.415.982,9) e
`pagador_gate31` 0,007724 (50.629.424,5 sobre 6.554.542.411,1). Item a item
(serie `r3_diag` diaria) a variacao de `money_total` acompanha o
`bank_money_today` (credito bancario do dia, de -87.947 a +16.772.377 no
pagfull) com `emission_today` = 0 todo dia: credito bancario legitimo, ja'
contabilizado pelo invariante. **Nao ha criacao estrutural de dinheiro**:
`invariant_violations=0` nos dois runs (a checagem de `sim_core.cpp:1887-1899`
compara `money_after` a `money_before + emission_today + bank_money_today` a
cada dia) e a identidade `[r3e]` fecha com residuo ~2,3e-7 (pagfull) / ~1,3e-7
(pagador), 0 violacoes. Os fluxos do B2B sao transferencia soma-zero:
`b2b_debit_owner` debita grupo/tesouro e `firm_receive` credita o pool
(`b2b.cpp:104-148`); `b2b_refund_prepay` saca do pool e credita o mesmo pagador
(`b2b.cpp:163-199`); o F3 da usina debita o dono e credita o pool
(`b2b.cpp:676-724`). Retencao, reserva de capital de giro e estorno NAO criam
nem destroem dinheiro. A diferenca entre o acumulado `bank_money_delta_total` e
a variacao liquida de `money_total` (pagfull -3,69 M; pagador -35,11 M) e'
criacao de comando/IA e reconciliacao de prologo que entra no acumulador antes
do `money_before` do tick (`commands_bridge.cpp:493`, `ai_phase.cpp:391`,
`crisis.cpp:1120`/`1317`, `sim_core.cpp:918-927`) - nao e' dinheiro sumido; a
fonte de verdade da conservacao e' o invariante diario, que fecha. Nenhum
`arquivo:linha` de criacao estrutural foi encontrado; sem correcao.

## 11. Correcao D5 na reserva: a nota do lote e' o LIQUIDO (R6, 12/12/2026)

**Problema:** `83d93776` trocou `b2b_spend_note(paid)` por
`b2b_spend_note(amount)` em `b2b.cpp`. Como o ator adianta o valor CHEIO e o
D5 devolve no mesmo lote o que a liquidacao nao consumiu, a nota contava o
preparo BRUTO. Na camada mundial (98,7% estornado) a nota ficava ~77x o gasto
real; `working_capital_reserve()` subia junto e `spendable_cash()` ia a zero,
fechando o portao de reabertura de minas
(`industry_investment.cpp:693-699`) e derrubando a oferta de fosfato (d40-54,
-98%; diagnostico em `G:/opengs_tmp/r6/phosdiag_report.md`).

**Correcao (implementada):**

- `B2bLotNote` (grupo x lote) guarda `asked` (a primeira demanda pedida ao
  grupo no lote) e `refunded` (o D5 por pagador, de
  `b2b_refund_prepay(..., refunded_out)`); o fecho do lote anota
  `max(0, asked - refunded)`.
- `asked - refunded` = valor LIQUIDO consumido + demanda que o caixa do grupo
  nao conseguiu pagar. O caso descapitalizado de 8.1 continua protegido
  (pago 0 -> estorno 0 -> nota = demanda inteira); o preparo bruto que volta
  no mesmo dia nao infla mais a reserva.
- O dedupe grupo x lote continua no mesmo ponto (uma entrada por grupo no
  lote); a nota e' emitida no fecho, depois do settle/estorno.
- Sem mudanca: pagamento (`paid`), `b2b_spend_note`/`b2b_spend_advance_day`,
  `working_capital_reserve`, `spendable_cash`, chaves do save e
  `money.writes.json`.

**Testes:** `sim_unit_tests` **617/617**, **24.800** assercoes, exit 0;
`-tc="B2B:*"` **17/17**. Caso novo em `test_b2b.cpp`: N predios do MESMO
grupo na mesma celula com cais de 2 t/dia (estorno grande) -> a nota do dia e'
o valor casado liquido, uma vez; com o preparo bruto a assercao falharia.

**Pendencia declarada:** o gate 90 d NAO foi re-medido nesta tarefa (lock
ocupado); re-medir `phosphate supplyAvg30`, reaberturas e matched% depois.
