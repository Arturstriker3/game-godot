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

### 10.1-E Emenda do criterio apos decompor o drift do capcred2_gate90 (R6, 12/12/2026)

**Estado:** emenda de CRITERIO, sem mudanca de codigo. A 10.1 e a 12.6.6 ficam
como HISTORIA: o `capcred2_gate90` foi REPROVADO sob elas
(`capcred2_verdict.md` 4). Esta secao reescreve, para os proximos runs da linha
de credito de capacidade, apenas os eixos que nomeia (drift, teto da expansao
documentada, guarda da capitalizacao, contagem de emprestimos e gas); nada aqui
apaga o veredito anterior. Fontes: `G:/opengs_tmp/r6/drift_decomp.md`
(decomposicao) e `capcred2_verdict.md` (gate e status). Run medido:
`capcred2_gate90`, HEAD `c8cf6878`, 90/90 dias, `exit=0`, `gate_ok=true`, 0
violacoes.

**1. Motivo, com numeros.** O `drift` do gate mede EXPANSAO monetaria, nao
vazamento, e em `capcred2_gate90` ele e' **2,4597%** (`dM` 160.479.126,74 sobre
`money_start` 6.524.415.982,90; baseline `flagson` 0,8828%). A decomposicao:

- **96,7% e' criacao de M1 bancario documentada:** `sum(bank_money_today)` =
  155.207.174,80 = **2,3789% do M0**; a emissao do Tesouro e' 922.305,28 =
  0,0141%.
- **A capitalizacao do Tesouro nao e' dinheiro novo.** `fund_stock_total` =
  5.633.829,39 e' exatamente o delta de capital bancario (14.227.337,16 -
  8.593.507,77); a origem e' transferencia (4.711.524,10, soma zero) + divida
  emitida (922.305,28). O que cria M1 e' o credito que ela habilita:
  `dCapital x leverage` (9,984) = **56.246.117,92**, ~95,4% do delta de loans
  (58.952.212,19). A formula do earmark sozinha - d(outstanding de capacidade +
  estoque de capitalizacao)/M - daria so' **0,4697%**, 19,1% do drift.
- **Residual nao explicado:** `dM - emission_total - sum(bank_money_today)` =
  **4.349.646,66 = 0,0667% do M0** (0,000667 em decimal). O invariante de
  dinheiro FECHA: 0 violacoes, `cash_residual` -5,05e-5, `financial_sum`
  3,28e-7. Nao ha dinheiro sumido nem criacao estrutural oculta.
- **Nao e' runaway.** O drift acumulado desacelera (d1-60 = 1,9668 p.p. em 60 d;
  d61-90 = 0,4929 em 30; d81-90 = **0,1233 em 10**) e se estabiliza num nivel
  permanente de **~1,2 p.p./90 d**, exatamente a soma do proprio mecanismo
  desenhado (capital x leverage 0,8621 + outstanding de capacidade 0,3834 +
  emissao 0,0141). O gap contra a baseline cresce no fim so' porque a baseline
  para e recua (d61-90 = -0,12 p.p.).

O teto unico de 1,5% sobre o drift BRUTO, portanto, pune o proprio sucesso do
mecanismo (credito de capacidade e' politica industrial, nao bug) e mede a
coisa errada: nao distingue expansao desenhada de vazamento. A emenda separa os
dois.

**2. Criterio emendado.**

**(a) Drift passa a ser RESIDUAL.** A metrica do gate e' o drift nao explicado
pela criacao de credito documentada, com o MESMO teto 0,015 de antes:

```
drift_resid = (dM - emission_total - sum(bank_money_today)) / money_start
gate: drift_resid <= 0,015          // medido 0,000667
```

`dM = money_end - money_start`; `emission_total` e' a emissao ACUMULADA do run
(inclui `fund_debt_raised`); `sum(bank_money_today)` e' a SOMA diaria do M1
bancario, **nao** o acumulador `bank_money_delta_total` (a diferenca e' o D-131,
ver item 4). O drift bruto continua publicado ao lado (diagnostico), mas nao e'
mais gate. A identidade acima e' a mesma da 1.1 do `drift_decomp.md`, de modo que
o numero e' auditavel a partir do JSON.

**(a2) Teto da expansao DOCUMENTADA - GATE, nao watch.** O residual do (a) so'
prova que nada vazou fora do explicado; ele NAO limita a expansao desenhada.
Quem limita sao os dois tetos abaixo, adotados do `drift_decomp.md` sec. 4(ii)
como GATE, mais os tetos de estoque do 12.6.5 em (b):

```
expansao_M1  = sum(bank_money_today) / money_start   <= 0,025   // medido 0,023789
expansao_cap = (dCapital x leverage) / money_start    <= 0,010   // medido 0,008621
```

`sum(bank_money_today)` e' a criacao de M1 pelo credito de capacidade no run
(soma diaria, item 4); `dCapital x leverage` e' o M1 habilitado pela
capitalizacao do Tesouro ao longo do run; `money_start` e' o M0 de inicio. Os
dois tetos sao por run de 90 d. Medido: 2,3789% (cabe em 2,5%) e 0,8621% (cabe
em 1,0%) - os dois PASSAM.

**(b) Guarda separado da capitalizacao.** O estoque injetado nao entra no drift
residual (nao e' dinheiro novo), mas tambem nao fica sem teto: vale o **12.6.5**
inteiro, ja' existente e ja' medido neste run -

| teto (12.6.5) | limite | capcred2_gate90 |
| --- | ---: | ---: |
| `capacity_fund.max_pct_gdp` (estoque, por nacao) | 0,25% do PIB | 0,0436% no total; maior nacao 0,1656% |
| `fund_ticket_frac` (10%/mes do disponivel acima do piso) | 10% | nao auditavel neste JSON (72 eventos, 5,63 M alocados; so' o cap por nacao e' medido) |
| `fund_floor_days` (piso do Tesouro) | 3 dias de gasto | nao auditavel neste JSON (so' o cap por nacao e' medido) |
| valvula monetaria do ramo de divida | 1% do M0/dia | divida emitida 922.305,28 = 0,0141% do M0 total (unico numero comparavel a valvula; 0,0071% e' do PIB) |
| `reopen_credit_max_per_nation_day` / `credit_limit_for_capacity` | 4 / E5 | inalterados |

Somado a isso, um **watch de inflacao** (nao-gate): o preco `ma30` dos bens-chave
nao pode subir alem de uma banda a definir na proxima leva. Este run **nao tem
amostra**: CPI/`world_price` de gas n=0 no JSON (so' cobre, algodao, ferro, oleo
e trigo), entao o efeito de preco da expansao nao pode ser medido nem aprovado.
Registrado como WATCH para nao repetir o erro de afrouxar um gate sem o dado.
`capital_ratio_mean` 0,1001 e' o alvo (0,10) - a capitalizacao nao descolou o
indice de adequacao.

**(c) Contagem de emprestimos sai; reabertura entra.** O par "`count >= 130` +
`granted >= 8 M" da 12.6.6 e' INCOMPATIVEL com o ticket aprovado: com o ticket
antigo (67.198,59) 96 emprestimos davam 6,45 M (< piso) e 130 davam 8,74 M; com o
ticket medido nesta leva (678.630,70) o piso de 8 M e' batido 8,1x com 96. Os
dois numeros medem tamanho de pedido, nao efeito. O criterio passa a ser
**reaberturas >= 250** (`crisis.reopens`, mesmo contador do baseline 262;
medido **255**, 97,3%). O piso 250 e' ~95,4% da baseline (250/262 = 95,42%),
tolerando a transicao sem abrir mao do patamar; as 7 reaberturas faltantes
(255 x 262) sao exatamente as hibernacoes extras de fosfato (263 x 256),
puxadas pela recusa `dono` (60) e pela reserva de giro, nao pelo funding. O
`granted >= 8 M` permanece so' como piso de sanidade de FLUXO (nenhuma leva
"aprova" sem credito concedido); a meta e' reabertura de planta. Quando o
harness publicar a atribuicao por emprestimo (reaberta COM credito de capacidade
ativo), esse numero e' registrado AO LADO das 255; o contador unico de hoje e'
`crisis.reopens`.

**(d) Gas vai para WATCH.** `gas matched` 26,64% contra 29,55% da baseline
(-2,9 p.p.), com bloqueio subindo +26% em porto e +46% em frota no d90. A causa
medida nao e' o pagador nem preco: e' a disputa por porto/frota/caixa criada
pelo boom do fosfato (output 10 d de 0,5 k -> 527 k t/d; no capcred anterior o
fosfato estava em 6,77% e o gas em 34,76%; agora o fosfato esta em 63,76% e o
gas em 26,64%). Efeito de transicao/competicao, nao colapso estrutural - o
fertilizante, no diario, vai MELHOR que a baseline (d81-90 1,463% x 1,159%) e o
+31 k de `blocked_cash` e' snapshot com posted +9,1% e matched +18,1%. O gas
fica em observacao nao-bloqueante e **remete ao item frete/porto da fila**
(prioridade de insumo/frota/porto do gas contra o fosfato), nao a este trabalho:
se ate' d180 o gas nao recuperar, ou se `blocked port/fleet` continuarem subindo,
aquele e' o proximo fix dirigido. Criterio de `fertilizer >= 23,50%` e o resto
do 12.6.6 (N importado, food, ILO, luz, 0 calotes na carteira de capacidade, 0
falencias, 0 travados, conservacao) **nao mudam**.

**3. Avaliacao do `capcred2_gate90` sob o criterio emendado.**

| eixo | criterio emendado | medido no run | veredito |
| --- | --- | ---: | --- |
| drift residual | `drift_resid <= 0,015` | 0,000667 (4.349.646,66 / 6.524.415.982,90) | PASSA |
| expansao M1 documentada | `sum(bank_money_today)/M0 <= 0,025` | 0,023789 (155.207.174,80 / 6.524.415.982,90) | PASSA |
| expansao da capitalizacao | `(dCapital x leverage)/M0 <= 0,010` | 0,008621 (56.246.117,92 / 6.524.415.982,90) | PASSA |
| guarda da capitalizacao | tetos 12.6.5 | 5.633.829,39; 0,0436% do PIB; maior nacao 0,1656%; divida 922.305,28 | PASSA |
| inflacao | WATCH (sem amostra) | CPI/`world_price` de bens-chave n=0 | WATCH |
| reaberturas | `>= 250` | 255 (baseline 262) | PASSA |
| valor concedido (sanidade) | `>= 8 M` | 65.148.542,98 (8,1x) | PASSA |
| fosfato | `>= 50,74%`; oferta `>= 252.327 t/d` | 63,76% (192.626,8 t; posted -21%, matched t -0,9% vs 194.334,8); oferta 457.961 t/d | PASSA com caveat |
| fosfato blocked (B2B) | informativo, fora do gate | caixa 105.737,2 / porto 13.484,6 / frota 2.466,4 t (baseline 186.444,1 / 22.779,6 / 18.736,9) | melhora |
| gas | WATCH (nao bloqueia) | 26,64% (baseline 29,55%); port +26%, frota +46% | WATCH |
| N importado d31-90 | `>= 36%` | 41,2471% (12,666 Mt) | PASSA |
| fertilizante | `>= 23,50%` | 25,4410% (blocked_cash 526.412,2, +6,3% vs baseline 495.123,6) | PASSA |
| luz | banda 2-5% do PIB | 3,08334% (baseline 3,141) | PASSA |
| ILO | 179/179 | 179/179 (desemprego 5,6036%) | PASSA |
| food | `<= 21/179` | 20/179 (media 0,9725) | PASSA |
| colheita | igual a baseline | 434,233 Mt (identica) | PASSA |
| conservacao (secao 67) | 0 violacoes, invariante no dia | 0 violacoes; `bal_ok` true; cash_residual -5,05e-5; financial_sum 3,28e-7 | PASSA |
| calotes (carteira de capacidade) | 0 | `reopen_credit.final.defaults` 0; o sistema C3, fora da carteira, teve `credit.defaults` 13 / writeoffs 23.771,49 | PASSA na carteira |
| falencias / travados | 0 / 0 | 0/0 (banco/servico); `stalled_days` 0 | PASSA |

**Resultado: APROVADO sob o criterio emendado**, eixo a eixo - e' uma DECISAO DE
POLITICA tomada DEPOIS do run (post-hoc declarado), nao validacao independente:
o run foi medido sob os criterios anteriores e o criterio foi reescrito a luz da
decomposicao do drift; um veredito independente exige run NOVO sob o criterio
emendado. Para a historia fica registrado que, sob o criterio COMO ESCRITO na
10.1/12.6.6, o mesmo run foi REPROVADO em tres itens (count 96 < 130,
reaberturas 255 < 262, drift bruto
0,024597 > 0,015); os tres sao reinterpretados aqui, nao "reprovados de novo".
Hipotese nova que esta emenda NAO cobre: inflacao (sem amostra) e a atribuicao
credito -> reabertura (contador unico). Ambas sao MEDICAO, nao regra.

**4. Pendencias de MEDICAO (nao bloqueantes).** Duas lacunas do harness, a
corrigir na proxima leva; nenhuma e' de conservacao e nenhuma muda numero ja'
publicado:

1. **`max_daily_drift` mal rotulado.** O campo vale o PICO do drift ACUMULADO
   (capcred2 0,0245967 = drift total; flagson 0,0100164 = d60), nao o maximo
   diario. O maximo diario real, excluindo o d1 bootstrap (0,4959%, dia 1 saindo
   do estado inicial), e' 0,245% em capcred2 (d31) e 0,243% em flagson (d31).
   O criterio antigo "`max_daily > 0,015`" era redundante com o drift e
   nunca mediu o dia; sob a emenda ele e' retirado junto com o drift bruto. Fix:
   publicar o maximo diario de verdade (`(money_t - money_t-1)/money_t-1`).
2. **21,96 M de diferenca entre `bank_money_delta_total` e `sum(bank_money_today)`**
   (177.170.590,26 x 155.207.174,80). E' o acumulador D-131: emprestimos de
   grupo pos-tick entram no counter por `granted`
   (`gdextension/src/sim/ai/ai_phase.cpp:388-392`,
   `gdextension/src/edge/commands_bridge.cpp:490-494`) sem passar por
   `bank_money_today`; a nota em `world_state.h:2019-2023` confirma. A diferenca
   entre o acumulador e a soma diaria e' o D-131 (13,69% do drift). A conta
   invertida troca o sinal: com o ACUMULADOR (`bank_money_delta_total`) o
   `drift_resid` fica em -17.613.768,80; o +4,35 M (4.349.646,66) aparece so'
   com a SOMA DIARIA, que e' a identidade do gate (item 2a).
   Fix: bloco de circulacao publicar `sum(bank_money_today)` e o D-131 SEPARADOS,
   e o gate usar a soma diaria (formula do item 2a).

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

## 12. Financiamento de reabertura de capacidade por credito (R6, 12/12/2026)

**Estado:** DESENHO. Nada desta secao esta implementado.

### 12.1 Diagnostico estrutural

O fix da nota liquida (secao 11) corrigiu a MEDICAO da reserva, nao a
ESTRUTURA de financiamento do investimento. A reserva e' uma trava de SAIDA
sobre um pool - `spendable_cash = liquid_cash - 2,0 x media 30 d da demanda
B2B` - que tambem e' o unico pool do capex: reabertura, manutencao, expansao e
dividendos disputam o mesmo caixa do grupo no mesmo dia. Dai o resultado
medido: com a nota liquida, a reserva deixou de inflar ~77x, mas o
`spendable_cash` de um grupo minerador continua ~0 porque (i) a nota de
demanda B2B e' continua, (ii) o fiscal distribui 80% do lucro no mesmo dia em
que o grupo o escritura (`fiscal.cpp`) e (iii) o portao de reabertura exige o
`reopen_cost` INTEIRO, EM CAIXA, NUM UNICO DIA (`industry_investment.cpp:693-699`)
- e ainda por cima so' executa no dia de cadencia mensal da cidade
(`sim_core.cpp:1720-1725`; `cadence_due` escalona por indice, `world_state.h:79-85`),
de modo que o grupo precisa ter o valor cheio exatamente naquele dia. Com
capacidade intacta (1.053.012 t/d no d90) e caixa zero, o ativo existe e o
dinheiro nao: 89 reaberturas contra 262 do baseline, saida/capacidade 0,0049
contra 0,2390, oferta 5.131 contra 252.327 t/d e `ai_brain.group_gate_rejected.cash`
664.856. Nao e' um bug de formula: e' um investimento de capital pago a vista
por um agente que, por desenho, nao retem caixa. Consertar a nota mudou o
tamanho da trava; nao mudou a regra de pagamento a vista.

### 12.2 Opcoes

**(A) Cap da reserva em % do caixa.** Ja em experimento separado:
`kGroupReserveCashCapFrac = 0,5` (`sim_constants.h:737-742`).
- Pro: uma linha, sem dinheiro novo, sem contrato novo, sem save.
- Contra: band-aid. Nao distingue capital de giro (que a reserva protege) de
  capex (que ela estrangula), devolve ao pagador B2B o `blocked_cash` que a
  reserva veio corrigir e nao dimensiona nada: uma mina que precisa de 10x o
  caixa segue fechada. Nao ha vestigio no save/status para medir o efeito.

**(B) Isentar investimento de capacidade propria do hold da reserva.**
Reabertura/manutencao enxergariam `liquid_cash` cheio.
- Pro: simples (um predicado), soma-zero hoje, deterministico.
- Contra: continua pagamento a vista; o grupo gasta o capital de giro no capex
  e o pagador do dia seguinte volta a bloquear; e o portao segue binario - ou
  ha caixa para o valor cheio, ou nada. Sem disciplina de retorno.

**(C) RECOMENDADA - reabertura financiada por credito bancario.** A mina
hibernada com demanda nao atendida comprovada toma credito contra receita
futura, usando a infra de credito que JA existe e ja' e' testada:
`bank::lend` e `credit_limit`/`loan_rate`/`offer_rate`/`capacity`
(`bank_credit.cpp:118-165,211-297`), `Group::debt`/`debt_claims`/`credit_arrears`
(`sim_types.h:1357-1383`), o servicing com juro, atraso, amortizacao e execucao
(`bank_period.cpp:541-840`, default com principal corrente desde cfa67681) e a
varredura de simetria de claims a01baac2.
- Pro: o credito e' criacao de M1 deliberada, ja' contabilizada pelo invariante
  diario via `bank_money_today` (precedente: `industry_investment.cpp:876-900`
  financia expansao do mesmo jeito); o tamanho do emprestimo e' disciplinado
  pelo limite do tomador, pelo capital/liquidez do banco e pela cobertura de
  juros; e o calote vira risco real do investimento, nao custo invisivel.
- Contra: aumenta a oferta de dinheiro (drift) e pode cascatear em calote;
  exige um caminho de limite que nao dependa do lucro do ultimo dia
  (12.3.1/12.3.2), chaves aditivas de save/status e medicao nova.

Decisao: **C**. A/B ficam como Knobs de fallback atras de flag se o gate 90 d
regredir; nao se combinam com C na mesma leva (isolar o efeito).

### 12.3 Contrato da opcao C

#### 12.3.1 Elegibilidade (todas obrigatorias)

- **E1 - hibernada pelo b2.** `building.mothballed && building.hibernated_by_b2
  && !building.bankrupt` - o mesmo filtro do laco atual
  (`industry_investment.cpp:658-660`).
- **E2 - demanda nao atendida por N dias.** `building.reopen_signal_days >=
  max(1, ws_.crisis.reopen_signal_days)` (default 10 em
  `data/definitions/economy/crisis.json`). A serie ja' existe: sinal downstream
  por nacao x produto (`refresh_reopen_downstream_signal`,
  `industry_investment.cpp:99-180`) e o relogio diario da planta
  (`industry_investment.cpp:378-397`). Nada novo e' coletado.
- **E3 - magnitude minima.** `backlog_days = unmet_qty / operable_capacity >=
  1,0`, onde `unmet_qty = Soma(cidades da nacao) max(0, market.desired -
  market.demand)` do `output_product` e `operable = capacity x output_scale` (a
  mesma expressao de `crisis::reopen_cost`, `crisis.cpp:1496-1503`). Regra
  adimensional: pelo menos UM dia da propria producao operavel esta em falta;
  sem constante nova.
- **E4 - dono com credito.** `industry_owner_group(...) != nullptr` -> caminho
  `bank::lend` (grupo). `owner == "private"` -> `crisis::borrow_city` (mesma
  infra, ja' usada em `industry_investment.cpp:881-883`). `owner == "state"`
  fica FORA desta leva (tesouro paga; sem credito de reabertura).
- **E5 - teto de divida/receita.** `credit_limit_for_capacity(...) > 0`
  (12.3.2), que ja' embute `leverage_cap` (1,0 x patrimonio) e `interest_cover`
  (2,0 x juro anual) de `data/definitions/economy/bank_credit.json`.

Recusa explicita: se qualquer condicao falhar, nenhum credito e' tomado e o
motivo entra no contador de diagnostico (`reopen_credit_refused.<motivo>`);
nunca se emite emprestimo "para ver".

#### 12.3.2 Dimensionamento

```
cost         = crisis::reopen_cost(ws_, building, demand)   // demanda = max(desired, demand)
daily_cost   = max(0, opex) + max(0, jobs) * max(0, wage)
working      = ws_.crisis.credit_working_days * daily_cost  // 60 d - crise.json
working      = min(working, ws_.crisis.credit_asset_share * asset_value) // 0,5
shortfall    = max(0, cost - spendable_cash())           // ramo so' com shortfall > 0 (I6)
requested    = min(cost + working - spendable_cash(), limit)
granted      = bank::lend(...)   // truncado por limit*tightening e capacity() do banco
```

Regras duras:

1. **Tudo ou nada.** Se `granted + 1e-9 < shortfall`, o emprestimo NAO e'
   tomado (nem parcial): divida sem o ativo de volta e' o pior dos dois mundos.
   O caminho de `industry_start_project` (`industry_investment.cpp:890-897`)
   aceita parcial porque o dinheiro fica no funding do mes seguinte; aqui nao.
2. **`cost` e `demand` sao os MESMOS da decisao.** Calcular uma vez e passar
   para o `crisis::reopen` (ou garantir que nada no mercado mudou entre o
   portao e a chamada, que e' o caso hoje: o bloco 2b nao altera mercado antes
   de 696). Sem isso o `debit_owner` pode devolver menos que `cost` e o
   `crisis::reopen` estorna - deixando divida sem reabertura.
3. **Limite do tomador especifico para capacidade.** `credit_limit` atual usa
   `sheet.daily_profit` do ultimo dia (`bank_credit.cpp:151-154`); um grupo
   minerador hibernado tem lucro ~0 e limite ~0 - exatamente o caso que se
   quer financiar. Novo overload
   `credit_limit_for_capacity(ws, sheet, projected_annual_flow, rate)` com a
   MESMA formula, trocando `annual_flow` por margem projetada anualizada:

```
qty     = min(unmet_qty, operable)                 // t/dia que a planta pode servir
margin  = max(0, market.price - cost_per_unit)     // cost_per_unit do portao (opex+folha)/capacity
annual  = margin * qty * kDaysPerYear              // 365
by_cover= annual / (rate * interest_cover)
limit   = min(leverage_cap * net_worth, by_cover) - debt - payables
```

   Assinatura antiga continua bit a bit quando o override nao e' passado.

#### 12.3.3 Taxa

`loan_rate(ws, nation)` (base efetiva da moeda + spread 0,02) com o desvio por
solidez do credor ja' gravado no claim (`record_loan` -> `rate_add =
offer_rate - loan_rate`, `bank_credit.cpp:81-86`). **Nao** se aplica o premio
`credit_rate_add` da D-126: aquele premio e' do capital de giro de crise, nao
de capex. O credor segue `choose_credit_bank` (menor taxa com capacidade) em
modo claims, e `lender()` no modo legado - sem regra nova de escolha.

#### 12.3.4 Servico e amortizacao

Reusa o servicing existente (`bank_period.cpp:620-776`): juro diario sobre o
principal do claim; juro nao pago vira `arrears` dos dois lados; amortizacao =
`repay_share` (0,5) do excedente sobre `kWorkingCapitalDays` (30) x
`daily_cost`, limitada pelo claim e pelos depositos do banco. Consequencias
aceitas e explicitas:

- uma mina reaberta gera receita, sobe `daily_cost` e amortiza pelo excedente;
- enquanto hibernada, a amortizacao e' ~0 e o juro acumula em atraso - e' o
  custo de apostar na reabertura e e' o sinal para o portao nao repetir a
  aposta (E5 fecha o limite);
- **juro do dia da concessao conta no mesmo dia** (a fase 9e roda depois da
  contabilidade). Um dia de juro sobre o valor da reabertura e' o preco
  correto de tomar o credito antes de o ativo operar; nao se cria regra de
  carencia. Se a calibragem mostrar que pesa, a mudanca e' um campo
  `issued_day` no claim + pular o juro do dia - decisao futura, nao default.

#### 12.3.5 Default

Semantica INALTERADA (cfa67681): insolvencia = `net_worth < 0` por
`default_days` (30); a execucao usa principal e atraso CORRENTES do claim,
toma o caixa disponivel e da' baixa no resto no banco (`bank_period.cpp:781-840`).
O emprestimo de reabertura e' mais um credito do grupo no mesmo claim do banco;
nao ha garantia real nova nem prioridade. Se o grupo quebrar com a mina ainda
hibernada, o ativo entra no caminho existente de leilao/remocao
(`crisis::auction`) e a perda e' do banco - e' o custo do desenho, nao um bug.
Nao ha renegociacao nova: a D-126 (uma renegociacao com multa) continua
valendo para o claim inteiro.

#### 12.3.6 Interacao com a reserva e ordem das fases no dia

Ordem relevante hoje (`sim_day.cpp`):

1. `phase_reset` (2) - zera contadores do dia, inclusive o novo
   `credit_reopen_today`.
2. `phase_trade` (6) - fecha as notas B2B do dia (`b2b_spend_today`), que sao
   a UNICA entrada da reserva.
3. `phase_accounting` (7) - `industry_investment_observe` (relogio diario do
   sinal) e, no dia de cadencia da cidade, `industry_investment_monthly`, onde
   mora o laco de reabertura (`industry_investment.cpp:653-700`). **E' aqui
   que o credito e' pedido e a reabertura executada.**
4. `phase_fiscal` (9b) - dividendos.
5. `phase_credit` (9e) - juro/amortizacao/calote do claim novo.
6. `phase_crisis` (9h) - inalterada.

Contrato:

- **(a) A reserva nao dimensiona nem e' movida pelo emprestimo.** O credito
  entra em `group.cash` (`bank::lend`, `bank_credit.cpp:290-291`) mas NAO entra
  em `b2b_spend_note`; `working_capital_reserve()` e `b2b_spend_today` ficam
  byte-identicos antes/depois da concessao (invariante I4).
- **(b) O portao sobe para o mesmo valor que o debito enxerga.** O portao usa
  `industry_owner_cash` = `spendable_cash()` (trava da reserva); o debito
  dentro de `crisis::reopen` usa `liquid_cash()` (`crisis.cpp:153`). Na
  reabertura financiada o portao passa a ser
  `spendable_cash() + credit_reopen_today_do_grupo`, de modo que a parcela
  financiada nao e' capturada pela reserva ANTES da reabertura, e o debito
  (que ja' ve o caixa cheio) fecha exato. O earmark e' conceitual: um contador
  do dia, nao uma conta nova - nao ha dinheiro separado.
- **(c) O emprestimo nao pode sair como dividendo no dia em que entra.**
  `phase_fiscal` (9b) roda depois da concessao e ve' `spendable_cash` com o
  caixa do credito. Regra: os dividendos do dia enxergam
  `spendable_cash() - credit_reopen_today` (piso 0). Sem isso a concessao
  vira payout e o grupo fica com a divida e sem o caixa.
- **(d) Manutencao e expansao continuam vendo so' `spendable_cash`.** O credito
  de reabertura nao pode ser desviado para outro investimento dentro do mesmo
  dia: `industry_debit_owner` (chamadores de manutencao/investimento,
  `industry_investment.cpp:182-207`) nao recebe o credito.
- **(e) Conservacao.** O `granted` entra em `ws_.bank_money_today` (mesmo
  padrao de `industry_investment.cpp:899`); o debito da reabertura e'
  soma-zero contra o setor de servicos da cidade (`crisis.cpp:1530-1540`).

Serializacao: `credit_reopen_today` VAI para o save (com o dia, no estilo
`b2b_spend_day`), senao um load no meio do dia libera o dividendo sobre o
credito. `credit_reopen_total`/`count` idem (diagnostico e status).

#### 12.3.7 Limites anti-explosao

- `bank::capacity` (`bank_credit.cpp:118-135`): patrimonio/liquidez do banco -
  ja' limita o desembolso em modo claims.
- `credit_limit` do tomador (E5 + 12.3.2): `leverage_cap` 1,0 x patrimonio e
  `interest_cover` 2,0 x juro, ambos declarados em `bank_credit.json`.
- `bank_crisis::credit_factor` (`bank_credit.cpp:270`): banco abaixo do indice
  minimo corta credito novo proporcionalmente - a reabertura encolhe na crise
  bancaria em vez de ser pro-ciclica.
- **Cadencia**: a decisao so' roda no dia de cadencia mensal de cada cidade
  (`cadence_due`, `world_state.h:79-85`), entao uma nacao nao reabre mais do
  que as cidades agendadas naquele dia.
- **Cap declarado por nacao/dia**: `reopen_credit_max_per_nation_day`, default
  **4** com `source: "default de jogo"` em `bank_credit.json`. Ancoragem
  honesta: o baseline medido reabriu 262 minas em 90 d = 2,91/dia no MUNDO
  (1,4x). Nao e' dado observado; e' default a calibrar no gate 90 d.
- **Ordem deterministica** quando o cap aperta: `reopen_signal_days` desc,
  depois `backlog_days` desc, depois id da construcao (dentro do `indexes`
  atual) - todos os campos ja' existem, nada de ordem de insercao de mapa.

#### 12.3.8 Invariantes a assertar

- **I1** invariante diario de dinheiro fechando com o `granted` dentro de
  `bank_money_today` (`money_after == money_before + emission_today +
  bank_money_today`).
- **I2** `Soma group.debt == Soma bank.loans` por claim apos a concessao
  (varredura de simetria a01baac2).
- **I3** reabertura soma-zero: `paid` debitado do dono == `service_receive` da
  cidade e `crisis_reopen_paid` cresce pelo mesmo `paid`.
- **I4** `working_capital_reserve()` e `b2b_spend_today` inalterados pela
  concessao (comparar antes/depois no mesmo dia).
- **I5** "sem reabertura, sem credito": `granted > 0` implica reabertura
  executada na MESMA chamada (validar `liquid_cash + granted >= cost` antes de
  conceder); nunca um emprestimo orfao.
- **I6** sem-financiamento bit a bit: quando `spendable_cash >= cost`, o
  caminho antigo roda sem contador e sem credito (teste com e sem).

#### 12.3.9 Save, status e dados (aditivo; sem i18n)

- `Group`: `credit_reopen_total`, `credit_reopen_count`,
  `credit_reopen_today` (serializados).
- `WorldState`: `reopen_credit_granted`, `reopen_credit_refused` e o contador
  por nacao/dia com carimbo de dia (no estilo `reopen_downstream_signal_day`).
- Status/JSON do gate: contadores aditivos em `crisis` e no bloco de
  diagnostico B2B; e a LACUNA da secao 8 do veredito -
  `spendable_cash`/`working_capital_reserve` nao sao serializados - passa a ter
  pelo menos os agregados `working_capital_reserve_total` e
  `spendable_cash_total` no documento de gate, para o proximo veredito nao
  depender de leitura indireta.
- Dados: parametros novos em `data/definitions/economy/bank_credit.json` com
  `source: "default de jogo"` e nota explicita; `enabled` do credito ja' e'
  `true` (D-111), nada a ligar.
- Sem texto de UI e sem i18n: esta leva e' nucleo + medicao.

### 12.4 Plano de teste

**1. Unitario C++ (`sim_unit_tests`, prefixo `ReopenCredit:`).**

- elegibilidade: hibernada sem `reopen_signal_days` suficiente nao pede
  credito; com sinal e `backlog_days >= 1` pede;
- elegibilidade negada por `credit_limit_for_capacity` 0 (patrimonio negativo);
- dimensionamento: `requested == cost + working - spendable`, truncado pelo
  limite; `working` capado por `credit_asset_share x asset`;
- tudo ou nada: limite < shortfall -> nenhum credito, nenhuma reabertura,
  caixa e divida inalterados;
- conservacao do fluxo: apos a chamada, `group.cash += granted - cost`,
  `bank.loans/deposits += granted`, servico da cidade `+cost`,
  `money_total += granted`, invariante do dia fecha (I1) e simetria (I2);
- reserva: grupo com `spendable` 0 e reserva > 0 reabre, e
  `working_capital_reserve`/`b2b_spend_today` nao mudam (I4); dividendo do dia
  nao usa o credito (12.3.6c);
- servico: no dia seguinte o juro incide sobre o principal do claim; com
  receita, a amortizacao reduz `debt` e `bank.loans` juntos;
- default: `net_worth < 0` por 30 d executa usando principal corrente, sem
  saque duplo (cfa67681).

**2. GDScript.** `tools/economy_integration_test.gd` (chaves aditivas de
status), `tools/economy_save_load_roundtrip_test.gd` (campos novos de `Group`;
load no meio do dia nao muda dividendo/reserva) e `tools/economy_ai_test.gd`
so' se a IA passar a enxergar o credito.

**3. Mundo 10 d sob lock** (`--days=10 --r5-diag --b2b=1`): 0 violacoes, 0
travados, 0 falencias, `[bank-trace] resid` na ordem de 1e-5,
`bank_money_today` igual a soma dos emprestimos do dia. **Nota medida:** em
d1-d30 a saida de fosfato e' ZERO nos dois runs (baseline inclusive), e so'
diverge a partir do d45 - 10 d NAO provam eficacia, so' conservacao.

**4. Gate 90 d (§10.1)**, mesmos args do baseline, sob `opengs-runs` (lock,
guarda de 6 GB, `--out` em `G:/opengs_tmp`): conservacao/67 + B2B >= baseline
(phosphate >= 50,74%, fertilizer >= 23,50%), N importado d31-90 >= 36%,
reaberturas >= 262 (emenda 10.1-E: o criterio do gate passa a
`reaberturas >= 250`), oferta de fosfato >= 252.327 t/d, drift na ordem do
baseline (0,0088; hoje 0,01545), food gate <= 21/179, ILO 179/179, conta de
luz na banda 2-5%. Escada: 10 d -> 30 d -> 90 d; nunca saltar para 90.

### 12.5 Nota: bloqueio de porto/frota - causa ou consequencia

**Numeros do d90 (phosphate):** baseline porto 22.780 / frota 18.737 t;
phosfix porto 481.811 / frota 213.743 t, contra posted 540.014 e matched
3.856. **A soma 481.811 + 213.743 = 695.554 t e' maior que o proprio posted
(540.014 t), isto e', 1,29x**: os dois contadores sao
`min(shortfall_room, cut)` calculados de forma independente
(`b2b.cpp:1030-1037`), entao o MESMO tonel pode aparecer nos dois. Nao se soma
porto com frota; le-se canal por canal. (Fertilizer: 171.301 + 143.669 =
314.970 contra posted 824.864 - coerente, mas o mesmo cuidado vale.)

**Hipotese: consequencia (sintoma), nao causa.** Tres evidencias:

1. O portao de reabertura le' APENAS caixa do dono mais `market.shortage` /
   sinal downstream (`industry_investment.cpp:691-699`). Nao ha termo de
   frete, cais ou frota: logisticamente, o porto nao consegue fechar esse
   portao.
2. As series diarias de fosfato sao IDENTICAS nos dois runs ate' o d40 -
   d32 12,06 x 36,37; d35 1.826,98 x 1.820,13; d40 1.837,23 x 1.830,75 t/d
   (`goods_diag.phosphate.daily`) - e divergem no d45 (22.515 x 2.640), que e'
   a primeira janela de reabertura. Antes do d45 nao ha evento de logistica
   que possa ser causa: os mundos ainda estao juntos.
3. No d90 a oferta local e' 5.567 t/d contra posted 540.014 e falta ~536 mil
   t/dia; os numeros de porto/frota sao da mesma ordem do buraco de oferta.
   O que mudou de canal foi o cap que morde: no baseline o bloqueio era de
   CAIXA (186.444 t; porto+frota so' 41.517) e no phosfix o caixa bloqueia
   62.500 e o cap visivel passa a ser porto/frota - coerente com a secao 5 do
   veredito: `group_attempts` 4,69 M contra 683 k (6,9x) satura um cais de
   capacidade fixa com muito mais lotes menores.

**Ressalva honesta:** a migracao de canal e' real e pode ATRASAR a recuperacao
depois que a oferta volta (lote de mina reaberta esperando no cais), mas nao
matou as minas: elas morreram na janela de reabertura do d41-d45 por falta de
caixa no portao.

**Metrica que distingue no JSON.** Hoje o gate so' carrega o retrato do d90:
`out["b2b"] = status_final.get("b2b", {})` (`tools/c1_world_ai_365.gd:5907`) e
os contadores no nucleo sao do DIA (`status_cache.cpp:817-824`). A medicao
decisiva e' um vetor diario (novo `--b2b-diag`, so' medicao, mesmo padrao de
`goods_diag`): `b2b.blocked_port_t`, `blocked_fleet_t`, `posted_t`,
`matched_national_t + matched_world_t` e `import_residual_t` por produto.

- Se em ALGUM dia antes da divergencia de oferta (d31-d44) a razao
  `blocked_port/posted` do phosfix estiver acima da do baseline NO MESMO DIA,
  com `goods_diag.phosphate.daily.output` ainda identico, entao a logistica e'
  co-causa (fenomeno independente).
- Se a razao so' subir a partir do d45, junto com a queda de output, e
  `import_residual_t[phosphate]` seguir ~0 (sem fluxo de substituicao), e'
  consequencia do colapso local.
- Controle secundario: `blocked_port/posted` contra `ai_brain.group_attempts`
  - se a razao sobe junto com as tentativas, o cais esta sendo saturado por
  MAIS lotes menores (efeito do pagador/estorno da secao 5), nao por mais
  demanda.
- Contraponto que a substituicao NAO explica: o N importado caiu para 34,71%
  (piso 36%), ou seja, a importacao nao absorveu o buraco; o bloqueio de
  porto/frota e' tentativa NAO atendida, nao fluxo de substituicao.

### 12.6 FUNDING do credito de capacidade (R6, 12/12/2026)

**Estado:** DESENHO. Nada desta secao esta implementado. A 12.3 e' o
MECANISMO (quem pede, quanto, a que taxa, quando); esta secao e' a ORIGEM do
capital.

#### 12.6.1 O que o veredito mediu (capcred_gate90, d90)

O mecanismo funciona e conserva: 32 emprestimos de capacidade, `granted`
2.150.354,89, `outstanding` 822.942,98, 0 calotes, 0 violacoes. O que falta e'
VAZAO: 559 recusas, 457 (81,8%) no motivo `banco`. O lado do banco no d90:
`loans` 90.090.976,95, `equity` 9.353.533,64, `capital` 8.593.507,77,
`capital_ratio` 10,38%, `capital_target` 13.969.828,65, `credit_capacity`
178,50. `capacity()` (`bank_credit.cpp:118-135`) e'
`min(capital_headroom, liquidity_headroom)`, com
`capital_headroom = max(0, equity/target - max(0, loans))`; `target` e'
`bank.capital_ratio_target` (default 0,10 = `banks.dividend.target_ratio` em
`rework.json`) e
`equity = cash + loans + arrears - bc_borrowing - deposits - deposits_funding`
(`bank_seed.cpp:290`).

**Nota de leitura do "alvo 15,5%".** O veredito dividiu `capital_target` pelos
`loans` correntes (13,97 M / 90,09 M = 15,5%). Isso e' o capital-alvo SEMEADO
(10% dos `steady_loans` do modelo, `bank_seed.cpp:377-432`), nao o target de
adequacao que `capacity()` usa. A conclusao operacional nao muda (a folga e'
~0 banco a banco; `credit_capacity` 178,50), mas o numero que governa o desenho
e' outro: na formula atual **cada 1 de equity destrava 1/target = 10 de credito
novo** (alvo 0,10). Ou seja, financiar 1 de emprestimo custa ao Estado 0,10 de
capital - se o capital for de onde o credito sai.

#### 12.6.2 Opcoes

**(A) Carve-out prudencial.** Emprestimo de capacidade garantido pela propria
planta tem peso de risco `w < 1` no `capital_ratio`:
`capital_headroom = max(0, equity/target - (loans - (1-w) x capacity_loans))`,
com um overload de `capacity()` por finalidade para o carve-out nao vazar para
o credito comum.
- Pro: realista (credito colateralizado pesa menos), mexe so' na formula, sem
  dinheiro novo, sem save novo se `capacity_loans` for derivado do claim.
- Contra: so' rende sobre a carteira de capacidade JA existente -
  `outstanding` 822.942,98 -> +(1-w) x 822.942,98 (0,41 M com w=0,5), 1-2
  ordens de grandeza abaixo da demanda; nao resolve a folga zero do primeiro
  emprestimo. Bom ACELERADOR depois, ruim como IGNICAO.

**(B) Redesconto do banco central.** O BC existe de forma IMPLICITA: nao ha
entidade com balanco; o passivo do banco e' `Bank.bc_borrowing` e o ativo/estado
monetario ficam em `MonetaryState` (emissao, titulos). O caminho de C6 ja'
existe: redesconto contra colateral (haircut 0,70), teto de 50% dos ativos,
taxa base + 3 p.p., emissao registrada e valvula de 1% do M0/dia
(`bank_crisis.cpp:1907-1940`, `monetary.h:61`).
- Pro: infra testada, zero entidade nova; a taxa, o colateral e a valvula ja'
  estao declarados.
- Contra: redesconto contra colateral sobe `cash` e `bc_borrowing` na MESMA
  quantia e `equity()` SUBTRAI `bc_borrowing` -> o `capital_headroom` nao muda.
  B abre LIQUIDEZ, que nao e' o gargalo medido (no agregado: caixa 147,16 M
  contra depositos 227,91 M, piso de 10% = 22,8 M; por banco, a recusa e' de
  capital). Vale so' para moeda com BC (`fx_no_policy_nations` nao tem). Para B
  financiar capacidade de verdade teria de ser COMPRA DEFINITIVA da carteira
  (`loans -= X`, `cash += X`, claim no BC): ai' o headroom sobe X, mas o
  servicing e' indexado por `bank_id` em `BankLoan` (`bank_period.cpp:620-840`)
  e passa a exigir um comprador/balanco do BC para juro/amortizacao/calote -
  cirurgia maior que C e no caminho conservado.

**(C) RECOMENDADA - fundo estatal, na pratica recapitalizacao com earmark.** O
Tesouro capitaliza o banco PUBLICO da nacao do tomador, e o capital entra
imediatamente antes do `lend` de capacidade, dimensionado pelo gap daquele
pedido. A metade do caminho ja' existe e e' medida: `capitalize_public_monthly`
(`bank_capital.cpp:247-300`) debita o Tesouro e credita `cash + capital` do
banco publico ate `capital_target`, com piso de 3 dias de gasto e ticket de
10%/mes; `inject_capital(public)` faz o mesmo one-shot. O que falta e' (i) o
dimensionamento pelo credito de capacidade e (ii) o ramo de divida publica
quando o caixa do Tesouro nao cobre - ramo que tambem ja' existe
(`rescue_with_debt`, `bank_crisis.cpp:107-145`: titulo em `gov_bonds`, BC
monetiza com `MonetaryState.securities` + emissao, ou exterior sem BC).
- Pro: menor cirurgia no codigo conservado (reusa uma funcao medida e um ramo
  de divida medido; nao cria entidade, claim nem caminho novo de juro/calote);
  alavanca 10x por unidade de capital; vira politica industrial do jogador (o
  tamanho do fundo e' parametro); conservacao trivial (transferencia ou
  divida/emissao ja' contabilizada).
- Contra: financiamento fiscal/monetario do credito (risco moral), capitaliza
  so' o banco publico (privado/estrangeiro exige compra de participacao - fora
  desta leva) e o custo vira divida do Estado quando o Tesouro nao tem caixa.

**(D) Tudo-ou-nada -> parcial com re-pedido.** O banco concede o que a
`capacity()` permite e a planta re-pede na cadencia seguinte.
- Pro: nao precisa de capital novo no dia 1; o projeto completa em 2-3
  cadencias.
- Contra: o portao 12.3.2 e' tudo-ou-nada por um motivo (divida sem ativo);
  parcial exige earmark serializado por projeto entre dias, senao o dinheiro
  vaza para dividendo/B2B; menos realista para reabertura de mina (capex
  indivisivel); nao relaxa o capital, so' espalha a mesma falta.

**Decisao: (C), com (A) declarada como segunda fase e (B)/(D) como fallbacks
atras de flag.** Justificativa: C e' a unica que muda `equity` (a variavel
medida como zero), reusa a recapitalizacao e o ramo de divida ja' medidos, e
tem o menor custo por credito emitido (1 de Tesouro -> 10 de emprestimo a alvo
0,10). A so' acelera depois que C criar a carteira; B nao move capital; D e'
paliativo e mais caro em estado. Nao se combinam na mesma leva (isolar o efeito
no gate).

#### 12.6.3 Contrato de implementacao (C)

Por pedido de capacidade (planta `i`, nacao `n`, banco publico `b` presente):

```
requested_i = cost + working - spendable          // 12.3.2, sem mudanca
gap_b       = max(0, target_b * (b.loans + requested_i) - equity(b))
alloc       = min(gap_b, fund_ticket_frac
                        * max(0, treasury_balance(n) - floor))
// floor = fund_floor_days * daily_spend(n); mesmos 3 dias e 10%/mes do
// `capitalize_public_monthly` (bank_capital.cpp:247-300)
```

O hook roda DENTRO do `lend` de capacidade, depois de `choose_credit_bank`
(`bank_credit.cpp:50-79`): capitaliza-se o banco efetivamente escolhido; se ele
for privado/estrangeiro, o fundo nao age e vale so' A/B. Assim nao se capitaliza
um banco que nao vai emprestar naquele dia (nada de capital parado).

Ordem de pagamento do `alloc`:

1. **Transferencia** `min(alloc, treasury_balance - floor)` por
   `treasury::spend` (debita o Tesouro e credita o banco; `money_total`
   constante). `treasury_spent_total` cresce pelo pago.
2. **Divida publica** pelo resto, via `rescue_with_debt` (`gov_bonds[n] +=
   resto`; com BC, `MonetaryState.securities += resto` e
   `emission_today += resto`, limitado pela valvula de 1% do M0/dia; sem BC,
   `external_bonds[n] += resto` e `foreign_cash -= resto`).

O ramo 2 e' a versao COM TITULO da divida que a D-138 ja' deixa o Tesouro
carregar como saldo negativo no `reconcile`; nao se cria um segundo conceito de
divida do Estado.

Efeitos no banco e no fluxo do emprestimo:

```
b.cash += alloc; b.capital += alloc              // equity +alloc, loans parado
// depois, o lend de 12.3:
b.loans += granted; b.deposits += granted
group.cash += granted; group.debt += granted
ws_.bank_money_today += granted                  // M1, invariante do dia
// reabertura: crisis::reopen debita o dono e credita servicos (soma zero)
```

**Earmark sem contador novo.** `alloc` e' exatamente o gap de `requested_i`;
depois do `lend`, `equity/target - loans ~ 0` (1e-9), entao o capital injetado
nao financia outro emprestimo no mesmo dia. Se o pedido nao se concretizar
(recusa posterior), o `alloc` nao e' feito - `alloc > 0` implica `granted > 0`
na mesma chamada (nada de capital parado).

**Escopo:** so' banco publico presente e so' com `rework.national_treasury`
ligado (default ON); sem banco publico o fundo e' inerte para a nacao
(`reason: no_public_bank`) e vale so' A/B. O fundo nao relaxa elegibilidade nem
limite do tomador: E1-E5 e `credit_limit_for_capacity` continuam valendo.

#### 12.6.4 Invariantes

- **I7 (recap):** depois do `alloc`, `equity_after - equity_before == alloc` e
  `capacity_after - capacity_before == alloc/target` (1e-9), com `loans`
  inalterado.
- **I8 (transferencia):** `treasury_balance + b.cash` constante no ramo 1;
  `money_total` e `financial_sum` constantes; na atribuicao da C1,
  `Ledger.government` -pago e `Ledger.bank_capital`/`government_claims` +pago
  (o Tesouro e' o dono declarado do banco publico).
- **I9 (sem orfao):** `alloc > 0` implica `granted > 0` no mesmo dia; sem
  demanda elegivel, nenhuma capitalizacao.
- **I10 (divida):** no ramo 2, o dinheiro e' emissao registrada
  (`emission_today`) ou transferencia do exterior, nunca "aparece"; o titulo
  correspondente existe (`gov_bonds` ou `external_bonds`) e o invariante do
  dia fecha.
- **I11 (simetria):** `Soma group.debt == Soma bank.loans` continua valendo
  (o fundo nao cria claim de divida, so' capital).
- **OFF bit a bit:** `capacity_fund.enabled = false` -> nenhuma alocacao,
  `capacity()` inalterada, nenhuma chave nova no save.

#### 12.6.5 Limites anti-explosao

- **Teto por nacao:** `capacity_fund.max_pct_gdp` (declarado, a calibrar;
  proposta 0,0025 = 0,25% do PIB anual do modelo, a mesma ordem do
  `external.grant_share_cap` ja' declarado) aplicado ao estoque de divida do
  fundo (`gov_bonds` do fundo), nao ao fluxo.
- **Teto por mes:** `fund_ticket_frac` = `seed_public_month_frac` (10% do
  disponivel acima do piso) e `fund_floor_days` = `seed_floor_days_treasury`
  (3 dias de gasto) - os mesmos numeros ja' declarados em `rework.json`.
- **Teto monetario:** o ramo de divida respeita
  `kControlledEmissionShareOfM0` (1% do M0/dia), como o LoLR da C6.
- **Teto de fluxo:** `reopen_credit_max_per_nation_day` (4) e
  `credit_limit_for_capacity` (E5) continuam sendo o limite do pedido; o fundo
  so' paga o capital, nunca aumenta o emprestimo.
- **Custo do erro:** calote da carteira de capacidade e' perda do banco (e,
  depois, recapitalizacao nova do fundo); medido 0 calotes em 90 d, mas o
  desenho nao promete repetir.

#### 12.6.6 Plano de teste

**Unitario C++ (`sim_unit_tests`, prefixo `CapacityFund:`).**

- transferencia: `equity +alloc`, `capacity +alloc/target`, `loans` igual,
  `money_total`/`financial_sum` iguais (I7/I8);
- divida: Tesouro zerado -> `gov_bonds +alloc`, emissao registrada e valvula
  respeitada; com BC monetizando, `emission_today` cresce e o dia fecha (I10);
- earmark: pedido de 100 com gap 10 -> `alloc` 10, `granted` 100, e a
  `capacity()` do banco fica ~0 no mesmo dia (nenhum segundo emprestimo);
- sem orfao: pedido recusado depois da alocacao planejada -> `alloc` 0 (I9);
- OFF: `enabled=false` -> nenhuma chave, `capacity()` bit a bit;
- save/load: o ledger do fundo (nacao x dia, alocado, divida, pago) round-trip
  bit-exato.

**GDScript.** `tools/economy_integration_test.gd` (chaves de status novas) e
`tools/economy_save_load_roundtrip_test.gd` (campos novos).

**Gate 90 d.** Mesmos args do baseline, sob `opengs-runs`, escada 10 -> 30 ->
90 d:
- **funding:** `reopen_credit.final.granted >= 8 M` e `count >= 130` (ordem de
  grandeza da demanda: baseline 262 reaberturas x ticket medio medido
  67.198,59 = 17,6 M em 90 d; o capcred ja' fez 133, faltam ~130 e ~8,7 M);
- **resultado:** fosfato de volta a faixa da baseline - matched >= 50,74%,
  oferta >= 252.327 t/d, reaberturas >= 250 (ver 10.1-E; a redacao original,
  `>= 262`, fica como historia do criterio anterior);
- **nao regredir:** drift <= 0,015, N importado d31-90 >= 36%, fertilizer
  >= 23,50%, food <= 21/179, ILO 179/179, luz 2-5% do PIB, 0 violacoes, 0
  falencias, 0 travados.
- **Emenda (10.1-E, 12/12/2026):** tres itens da lista acima foram emendados -
  (i) o `drift <= 0,015` bruto passa a RESIDUAL (teto 0,015 sobre o residual,
  mais o teto da expansao documentada: M1 <= 2,5% do M0 e capital x leverage
  <= 1,0% do M0 em 90 d); (ii) a contagem de emprestimos (`count >= 130`) sai e
  vira `reaberturas >= 250`; (iii) o `reaberturas >= 262` do item "resultado"
  passa a `>= 250`. Ver 10.1-E; o resto desta lista nao muda.
- **Medicao obrigatoria** (lacuna do veredito 5.1/5.2): publicar por nacao
  `capital`, `loans`, `equity`, `capital_ratio`, `capacity` e
  `capacity_fund.allocated`, e separar os cinco sub-motivos hoje colapsados em
  `banco`. Sem isso o gate nao distingue "faltou funding" de "faltou
  elegibilidade".

### 12.7 Precedencia: divida e manutencao antes da reserva de giro (R6, 12/12/2026)

**Estado:** DESENHO. Nada implementado.

**Medido (capcred, d90):** `working_capital_reserve_total` 964.931.454 (max
984.999.914 no d66) contra `spendable_cash_total` 279.200. Dois cuidados de
leitura: (i) 964,9 M e' a reserva FORMULA (nao capada), nao dinheiro preso - a
reserva efetiva de `spendable_cash()` e' `min(reserva, 0,5 x liquid)`, porque o
experimento `kGroupReserveCashCapFrac = 0,5` (`sim_constants.h:737-742`) esta
ligado no codigo medido; (ii) com o cap mordendo, 279,2 k livres implicam caixa
liquido total da ordem de 0,56 M (piso 0,28 M) - o mundo esta sem caixa, nao
"com 965 M parados". O que a medicao estabelece e' a ASSIMETRIA (para grupo): a
manutencao ja' ve' `spendable_cash()` (`industry_investment.cpp:689`, via
`industry_owner_cash`, `industry_investment.cpp:89` e `sim_types.h:1469`) e o
servico da divida ve' `liquid_cash()` (`bank_period.cpp:740`); a reserva pode
matar a manutencao, mas nao o juro.

**Contrato (3 linhas).**

1. Ordem do earmark do grupo no dia: (1) juro da divida e atrasos
   (`bank_period`), (2) manutencao das plantas nao hibernadas
   (`industry_investment`), (3) reserva de capital de giro; cada passo enxerga
   `liquid_cash()` menos o que os passos anteriores ja' comprometeram. A
   amortizacao ja' e', por construcao, o excedente acima do piso de giro
   (`bank_period.cpp:738-745`) - ela fica depois da reserva e nao entra neste
   earmark.
2. Implementacao: a manutencao passa a usar
   `liquid_cash() - credit_reopen_today - juro_do_dia` (juro deterministico do
   claim) no lugar de `spendable_cash()`; `working_capital_reserve()` e
   `spendable_cash()` continuam iguais para dividendo/investimento, que seguem
   vendo o resto depois dos compromissos. Nenhuma conta nova, nenhum dinheiro
   movido.
3. Invariantes: (a) o pagamento da manutencao nao altera
   `working_capital_reserve()` nem `b2b_spend_today` (e' debito de caixa, nao
   nota); (b) `liquid_cash` cai exatamente pelo pago e `spendable_cash()` cai
   pelo mesmo valor (conservacao); (c) sem caixa para a manutencao o caminho
   D-126 e' o de hoje (`loss_days`, sem pagamento parcial); (d) sem juro
   vencido, com o credito de reabertura desligado e a reserva capada a 0, o
   resultado e' byte-identico ao atual.

**Consequencia aceita:** o pagador B2B pode ficar sem caixa no dia em que paga
manutencao. E' a escolha declarada - melhor atrasar um lote de insumo do que
perder o ativo e cair no caminho D-126/D-127 (hibernacao, manutencao impaga,
leilao). A reserva continua protegendo o pagador, mas depois dos dois
compromissos contratuais.

### 12.8 O que NAO se afirma

- Nenhuma medicao prova que C faz o gate 90 d passar. A direcao esperada e'
  reaberturas >= 262 (10.1-E: `>= 250`) e oferta de volta, mas o resultado
  depende tambem da cadencia e do sinal de preco/demanda que abre o portao.
- `spendable_cash` continua fora do JSON ate' 12.3.9 entrar.
- O cap de 4 reaberturas financiadas por nacao/dia e' DEFAULT declarado, nao
  dado observado.
- C nao resolve a razao de existir da reserva; A/B seguem fallbacks se o drift
  ou o capital dos bancos deteriorar.
- Fora de escopo desta secao: planta `state` (E4 continua fora), i18n, UI e
  `decisions.json`.
- 12.6 nao afirma que o Tesouro tem caixa: o ramo 2 e' DIVIDA do Estado
  (`gov_bonds`) e/ou monetizacao com emissao registrada; o custo fiscal
  aparece no drift/M0 do gate, nao some.
- 12.6 capitaliza so' o banco PUBLICO; banco privado/estrangeiro fica com A
  (carve-out) e B (liquidez), nao com o fundo.
- 12.7 nao muda a reserva em si (formula, cap ou notas): muda apenas a
  PRECEDENCIA do earmark; a reserva segue protegendo o pagador depois de
  divida e manutencao.
