# Pagador por ator no atacado (B2B) — desenho

**Status:** proposta, não implementada. Nenhuma constante calibrada. Onde o código
atual não permite afirmar, está escrito **a confirmar**.
**Base do código:** `main` `d09bcc89` (flags default-ON). Evidência de medição:
`G:/opengs_tmp/r6/flagson_verdict.md`, `fert2_diag.md`, `fert3_verdict.md`,
`fert4_verdict.md`, `fert5_verdict.md`, `fert6_verdict.md`.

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
