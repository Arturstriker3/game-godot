# Dinheiro em inteiro de 64 bits (`Money`) — desenho da migração

**Leva:** Money int64 (autorizada). **Natureza:** DESENHO. Nenhuma linha de código,
save, `data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Base:** HEAD `162b8a87`. Em divergência com o código, o código vence.

> **Regra de honestidade.** Todo número deste documento é medido ou aritmética
> declarada. Quando é exemplo didático, está marcado como exemplo. Nenhuma
> fixture ou valor de sonda vira dado de jogo.

---

## 0. O que este documento decide (e o que não decide)

Decide: o tipo, a escala, a política de estouro, as regras de arredondamento nas
fronteiras, a ordem de migração por bloco, a migração do save e o critério de
aceite da leva.

Não decide: formatação de HUD (dono: `ui-ux-designer`), preço/taxa (continuam
`double`), e o calendário de execução (dono: `gerente-simulacao`).

---

## 1. Motivo

### 1.1 Conservação exata — residual `== 0`, não `1e-14`

Hoje todo valor monetário é `double`. O livro fecha "dentro da tolerância", não
exatamente. Medições no próprio repositório
(`docs/economy/perf/c2b1fix_world_ai_365.json`, 365 d):

| Medida | Valor medido | Campo |
|---|---|---|
| `money_total` | `6523551982.90166` | `balance.invariant.money_total` |
| `cash_residual` (balanço × `money_total`) | `-0.00000286102294921875` | `balance.invariant.cash_residual` |
| `financial_sum` (posições financeiras − base) | `0.0000162124633789063` | `balance.invariant.financial_sum` |
| `max_daily_drift` | `4.17516999143379e-13` | `max_daily_drift` |

O invariante **aceita** esse erro por construção: a tolerância é
`book_tolerance = max(1e-3, |money_total| * 1e-12)` (`sim_core.cpp:1944`) e a da
alocação por moeda é a mesma (`sim_core.cpp:2180`). Com M0 de 6,5 bi, a
tolerância vale **0,0065 unidade** — o residual de −2,86e-6 passa com folga de
2.300×. Ou seja: hoje o portão não prova conservação, prova "quase conservação".
Em `int64` cada conta é um inteiro e a identidade fecha **exatamente**; a
tolerância vira `0` e qualquer tick perdido reprova o dia.

O mesmo vale para as identidades por ator que já existem e são a rede do bloco
Dinheiro: `Σ bank.loans == Σ debt == Σ claim.principal` (varredura de simetria,
`gdextension/tests/test_bank_rework.cpp:2090`, hoje com `gap < 1e-9`, 48
asserções) e a alocação por moeda (`central_bank::allocate_money`,
`sim_core.cpp:2176`). Todas passam a `gap == 0`.

### 1.2 Determinismo cross-CPU

Soma de `double` **não é associativa**: o resultado depende da ordem de redução,
que o compilador escolhe (vetorização em `-O2`, contratação de FMA, x87 vs SSE2).
Por isso o gate precisa rodar em build específico e a baseline só vale naquele
build. Soma de `int64` é associativa e exata em qualquer ordem — o vetorizador
pode reordenar que o total é o mesmo, bit a bit, em qualquer CPU.

Isso destrava o **gate rápido em build Release com baseline própria**: o hash de
trajetória deixa de depender de flags de FP. O que continua em `double` são as
grandezas que não são dinheiro (preço, taxa, quantidade, razão); a migração
impõe que as **somas de dinheiro** nunca mais passem por `double`.

### 1.3 Bugs de comparação e arredondamento somem

Exemplos reais de comparação sobre dinheiro hoje:

- `bank_credit.cpp:69-71`: `rate < best_rate - 1e-12` / `fabs(rate - best_rate) <= 1e-12`
  para ordenar oferta de crédito. A taxa é razão (continua `double`, a tolerância
  fica), mas o **valor** comparado nos demais sítios (limite, capacidade, caixa)
  vira inteiro e sai a tolerância.
- `bank_period.cpp:361`: `if (interest <= 1e-12)` — juro "zero" hoje é um limiar
  arbitrário; em ticks é `interest_ticks == 0` (ou `> 0`).
- `bank_period.cpp:954`: `if (interest - paid_interest > 1e-12)` cria atraso por
  resíduo de arredondamento.
- `std::max(0.0, x)` em toda a árvore: piso de caixa que hoje mascara negativo
  de `double`. Em inteiro, caixa negativo é bug de verdade e tem de ser
  impossível (ou acusado), não "clampado".

### 1.4 O que **não** muda

Preço unitário, preço de importação, `ma30`, `world_price`, tarifa por MWh,
paridade/taxa de câmbio, taxa de juros, `wage` por trabalhador-dia,
`capital_per_capacity`, cotas e participações, quantidades (t, MWh, pessoas,
cabeças) e **todo índice/razão** (PIB, drift, câmbio real). Todos continuam
`double`. `Money` é só para *valor* — estoque ou fluxo de moeda.

> Consequência prática: `Building.wage` (0,0168/dia/trabalhador medido) continua
> `double`; a **folha paga** (`jobs × wage × operating`) é que é `Money`.

---

## 2. O tipo `Money`

### 2.1 Definição

```cpp
// gdextension/src/sim/money.h  (novo; não confundir com central_bank::MoneyAllocation)
namespace ogs {
constexpr std::int64_t kMoneyScale = 10000;            // 1 unidade = 10.000 ticks
constexpr std::int64_t kMoneyMax   = INT64_MAX;        // 9.223.372.036.854.775.807

struct Money {
    std::int64_t ticks = 0;

    static constexpr Money from_ticks(std::int64_t t) { return Money{t}; }
    // Porta de borda: nome longo e explícito. NÃO é construtor implícito.
    static Money from_units_double(double units);      // llround(units * kMoneyScale)
    double to_units_double() const;                    // só display/status/diagnóstico

    // Sem operator double(). Sem construtor implícito de double/int.
};
} // namespace ogs
```

Invariantes: (i) todo campo monetário de `WorldState` é `Money`; (ii) nenhum
`double` entra num campo `Money` sem passar por `from_units_double`; (iii)
nenhuma soma de dinheiro é feita em `double`; (iv) `to_units_double()` só é
chamado em status, status de diagnóstico, log e formatação.

**Unidade de migração é o fechamento do ledger, não o bloco.** Qualquer campo
que entra em `SimCore::money_total()` (`sim_core.cpp:675`), em
`balance::ledger` ou em `central_bank::allocate_money` tem de virar `Money` no
**mesmo** passo, senão a identidade que se quer exata continua misturando
`double`. Depois disso, cada bloco migra o que é local (receita, custo, lucro)
convertendo na porta de pagamento — o pagamento é o único ponto que toca o
ledger.

### 2.2 Escala — medição e decisão

O que precisa caber (medido nesta leva):

| Grandeza | Menor medido | Fonte |
|---|---:|---|
| `money_total` do mundo | 6.523.551.982,90 | `docs/economy/perf/c2b1fix_world_ai_365.json` |
| salário por trabalhador-dia | 0,01675 | save de sonda `b2_sb.json` (v17, 846 prédios, dia 20) |
| folha diária de um prédio | 0,05956 | idem (`jobs × wage`, mínimo dos 846) |
| `opex` diário de um prédio | 0,75 | idem |
| caixa de um grupo | 0,08616 | idem (198 grupos) |
| juro diário de empréstimo médio | 0,1183 | sonda 10 d: `loans/loans_count` = 57.995.108,51 / 6.228 = 9.312,00, × taxa mediana 0,004637 / 365 |
| juro de safra acumulado (10 d, 179 nações) | 21,27 | sonda 10 d (`harvest_interest`), `G:/opengs_tmp/r6/atorfirst2_on10.json` |

Taxa de juros de referência: mediana anual **0,4637%** (`monetary.rate_pct.median`
do JSON de 365 d), p90 6,25%.

Candidatos (`S` = ticks por unidade; M0 de hoje = 6,52e9 unidades):

| S | tick | M0 em ticks | margem até 2^53 | margem até int64 | menor folha (0,0596) |
|---:|---:|---:|---:|---:|---:|
| 10^2 | 0,01 | 6,52e11 | 13.812× | 14.146.000× | 5,96 ticks — **inaceitável** |
| **10^4** | **0,0001** | **6,52e13** | **138×** | **141.460×** | **595,6 ticks — ok** |
| 10^5 | 0,00001 | 6,52e14 | 13,8× | 14.146× | 5.956 ticks |
| 10^6 | 0,000001 | 6,52e15 | 1,38× | 1.415× | 59.557 ticks |

**Decisão: `kMoneyScale = 10^4` (tick = 0,0001 da unidade base).**

1. É o **maior** múltiplo de 10 que mantém margem ≥ 100× até `2^53`. Isso
   importa porque `2^53` é o teto em que o tick ainda é **exato dentro de
   `double`** — e a borda GDScript/JSON hoje converte tudo para `float`
   (`tools/c1_world_ai_365.gd:2434`, `tools/trajectory_digest.gd:207`). Com
   `10^5` a margem cai para 13,8×, com `10^6` para 1,38×: qualquer inflação de
   campanha longa quebraria a borda antes de quebrar o `int64`.
2. Resolve com folga o menor fluxo real (folha de 0,0596 → 596 ticks,
   quantização ≤ 0,08%) e o salário por trabalhador-dia (167,5 ticks).
3. O que a escala **não** resolve — juro diário abaixo de 1 tick (exemplo
   aritmético: claim de 22,5 unidades a 0,46% → 0,000286/dia → 2,86 ticks) — é
   resolvido pelo **resto sub-tick** (§3), não por mais casas. Escala é para
   caber; resto é para fechar.
4. Alternativa rejeitada: `10^2` (centavo). Uma folha de 0,0596 viraria 6
   ticks (erro até 8% no dia) e o salário por trabalhador-dia não seria
   representável — exatamente os dois menores valores reais do jogo.

### 2.3 Faixa segura e política de estouro

- Faixa útil hoje: M0 = 6,52e13 ticks, **1/141.460** de `int64`.
- Guarda de diagnóstico: publicar alerta quando `money_total > kMoneyTicksSanity`
  (`= 2^53 / 2`, metade da faixa float-exata). Acima disso o save continua exato
  (inteiro cru), mas a sonda/gate tem de parar de converter para `float`.
- **Soma de ledger: aritmética checada** (`__builtin_add_overflow` /
  `__builtin_sub_overflow` no `operator+`/`operator-`). Em debug: `assert`. Em
  release: a operação é **recusada**, registra violação `money_overflow` e o dia
  é revertido como qualquer outro invariante (`phase_invariants`,
  `sim_core.cpp:1758`). **Nunca saturar valor de ledger**: saturar cria ou
  destrói dinheiro e quebra a conservação — é pior que abortar o dia.
- Acumuladores que **não** são ledger (totais de vida, contadores de
  diagnóstico, séries de 365 d) podem saturar, declarado no campo e no status.
  Não entram em `money_total`, no save nem no contrato de bloco.

### 2.4 Conversão explícita — proibida a implícita

| Contexto | API | Onde |
|---|---|---|
| entrada de dado/definição (`data/definitions`, fixture, comando) | `Money::from_units_double` | loader, `block_world`, `commands` |
| leitura de save v47 | `Money::from_units_double` + arredondamento documentado (§5) | `save_state.cpp` |
| saída para status/UI/log | `to_units_double()` | `economy_sim.cpp`, HUD |
| pagamento entre blocos | `Money` puro (sem conversão) | portas de `City`, `bank`, `treasury` |

Regras de build/lint (Etapa A): `-Wconversion -Wsign-conversion` no alvo
`opengs_sim`; `grep` de CI reprova `from_units_double` fora de
`loader|save|status|tools`; `operator double()` inexistente.

---

## 3. Arredondamento nas fronteiras

**Princípio:** o núcleo é exato (inteiros). Arredonda-se **só** onde uma
quantidade inteira é multiplicada por uma fração (taxa, alíquota, participação,
paridade). Cada regra abaixo declara: quem arredonda, para que lado, **quem fica
com o resto** e como o resto é carregado. O resto sub-tick (`carry`, `double` em
`[0,1)`) é sempre estado local do agente, **nunca** entra em `money_total` nem
no save de dinheiro; ele é determinístico porque só há uma multiplicação e uma
divisão por operação, com `/fp:precise` e sem FMA (build documentado em §4.7).

### 3.1 Juros (cobrados e pagos)

`juro_ticks = floor(P_ticks × r / 365 + carry)`; `carry' = P_ticks × r / 365 + carry − juro_ticks`.

- **Quem fica com o resto:** o **devedor** — o juro não cobrado continua no
  caixa dele e é cobrado no dia em que o `carry` completa 1 tick. O banco
  recebe o inteiro; a transferência debita e credita o **mesmo** valor, então
  `money_total` não se move (juro é transferência; a destruição de depósito da
  `phase_credit` é a outra perna, já existente).
- **Exemplo (medido):** P = 9.312,00 = 93.120.000 ticks; r = 0,004637;
  `93.120.000 × 0,004637 / 365 = 1.183,00668` → cobra **1.183 ticks** (0,1183),
  `carry = 0,00668`. Em 365 d o total cobrado fecha em ≤ 1 tick do exato
  (431.797 ticks), sem acumular erro de `double`.
- **Teste:** simetria do crédito (`test_bank_rework.cpp:2090`) com principal
  "feio" — depois de cada operação, `Σ loans == Σ debt == Σ principal` com
  `gap == 0` (hoje `< 1e-9`) e `money_total` idêntico.

### 3.2 Impostos e alíquotas

`imposto_ticks = ceil(base_ticks × alíquota)`.

- **Quem fica com o resto:** o **Tesouro** (a fração de tick é arredondada para
  cima a favor do Tesouro). O pagador perde no máximo 1 tick (0,0001 unidade)
  por evento; a transferência é única, então a conservação continua exata.
- **Exemplo:** base 1.000,0005 = 10.000.005 ticks, alíquota 10% →
  `1.000.000,5` → **1.000.001 ticks** ao Tesouro (0,5 tick de resto fica com o
  Tesouro); o pagador debita exatamente os 1.000.001.
- **Por que `ceil` e não `floor`:** com `floor`, o resíduo fica com o
  contribuinte e o Tesouro perde sistematicamente < 1 tick por evento; com
  `ceil`, o viés é declarado e do lado do Estado — é a regra que já se espera de
  uma autoridade fiscal e não muda a conservação.
- **Teste:** `test_money_block.cpp` (fase fiscal) e `phase_fiscal` no contrato
  `money.writes.json`; soma dos tributos do dia = Σ transferências.

### 3.3 Amortização por fração de receita

`amortização_ticks = floor(receita_ticks × participação)`.

- **Quem fica com o resto:** o **pagador**. O que não foi pago continua no
  caixa dele e a dívida cai **só** pelo valor pago — não existe "amortização
  fantasma".
- **Exemplo:** receita 1.234,5678 = 12.345.678 ticks, participação 35% →
  `4.320.987,3` → paga **4.320.987 ticks** (432,0987); 0,3 tick permanece com o
  pagador. `claim.principal` e `group.debt` caem os mesmos 4.320.987.
- **Teste:** crédito de giro da crise (`test_crisis_block.cpp`) e `phase_credit`;
  assert `Δprincipal == Δcaixa_credor == −Δcaixa_devedor`.

### 3.4 Câmbio entre moedas (par de taxas)

`saída_ticks = floor(entrada_ticks × taxa_entrada / taxa_saída + carry_fx)`,
`carry` no **par** de moedas.

- **Quem fica com o resto:** o **par** (`fx_residual[par]`), reconciliado no
  fechamento mensal por transferência de ≤ 1 tick entre as reservas das duas
  moedas e registrado no BoP. Nunca vai para o caixa de um agente.
- **Exigência de desenho:** cada moeda tem livro próprio (`money_total` por
  moeda, `central_bank::allocate_money`). A conversão é uma **troca de
  inventário**: os ticks da moeda A saem do pagador e entram no inventário do
  par; os ticks da moeda B saem do inventário e entram no recebedor. Sem esse
  inventário explícito (hoje `fx.reserves`/`funded` são `double` sem contraparte
  por par), a migração criaria moeda B do nada.
- **Exemplo:** 10.000,00 AAA_CR = 100.000.000 ticks; taxas 2,001 AAA_CR por
  XGS e 1,0 XGS por âncora → `100.000.000 / 2,001 = 49.975.012,49` → **49.975.012
  ticks XGS** (4.997,5012), `carry_fx = 0,49`. Com 2,0 exato, 50.000.000 ticks,
  `carry = 0`.
- **Teste:** `test_money_block.cpp` (caso de câmbio e BoP) — identidade do BoP
  fecha e `Σ ticks por moeda` antes = depois, para cada moeda.

### 3.5 Rateio / split — maior-resto

`split(total_ticks, pesos)`: `floor(total × peso_i / Σpesos)` para cada parte;
`R = total − Σfloor` distribuído às `R` maiores partes fracionárias; empate →
menor `id` (determinismo).

- **Quem fica com o resto:** ninguém — **a soma é exata por construção**.
- **Exemplo:** 101 ticks com pesos 0,5 / 0,25 / 0,25 → cotas exatas 50,5 / 25,25
  / 25,25 → floors 50 / 25 / 25 (Σ 100); `R = 1`; maior fração é 0,5 (A) →
  **51 / 25 / 25 = 101**, exato.
- **Onde se aplica hoje:** orçamento regional (750/250 por população com piso,
  `city_gov`), divisão de receita/produto entre donos e grupos, alocação de
  custo de energia/porto entre cidades e o rateio de cota de combustível.
- **Teste:** `test_money_block.cpp` (orçamento regional) e contrato
  `money.writes.json` — Σ das partes == total em todo dia.

### 3.6 Resumo

| Fronteira | Regra | Resto fica com | Estado do resto | Teste |
|---|---|---|---|---|
| juros cobrados | `floor` + carry | devedor | `carry` por claim | simetria do crédito |
| juros pagos a depositante | `floor` + carry | banco | `carry` por conta | `phase_credit` |
| tributos | `ceil` | Tesouro | nenhum (imediato) | `phase_fiscal` |
| amortização por receita | `floor` | pagador | nenhum | crédito de giro |
| câmbio | `floor` + carry | par (BC/BoP) | `fx_residual` por par | câmbio + BoP |
| rateio | maior-resto | ninguém (soma exata) | nenhum | orçamento regional |

---

## 4. Plano bloco a bloco

### 4.1 Ordem e por quê

1. **Etapa A — andaime (sem mudança de comportamento):** `money.h`,
   `kMoneyScale`, `operator+/-` checados, `Money::from_units_double`, flags de
   compilador, `money_paths.json` (manifesto de caminhos monetários do save,
   §5.3), helper de teste `assert_money_exact`.
2. **Etapa B — bloco Dinheiro/Bancos/Tesouro (B5) + fechamento do ledger.**
   É o primeiro porque (i) `money_total()` e `check_invariants` vivem nele, (ii)
   ele tem a **varredura de simetria** (`test_bank_rework.cpp:2090`) e a fixture
   `money_1n.json` (14 casos) como rede de segurança, e (iii) é o único corte
   que não pode ser fatiado: todo campo que entra em `money_total()` vira
   `Money` de uma vez.
3. **Etapa C — blocos locais**, um por PR, na ordem em que o pagamento cruza o
   ledger com mais frequência e na qual o teste de bloco é mais barato:
   B4 mercado → B3 produção → B2 consumo → B1 pessoas → B7 agricultura → B8
   logística → B6 energia → B9 crise.
4. **Etapa D — borda:** status, save, IA (`AiView`), `tools/*.gd`, HUD
   (handoff).
5. **Etapa E — re-pinagem única** das baselines.

### 4.2 Etapa B — B5: Dinheiro, Bancos & Tesouro (o ledger inteiro)

Campos que viram `Money` neste passo (todos entram em `money_total` ou em
`balance::ledger`):

- `Bank`: `loans`, `arrears`, `deposits`, `deposits_funding`, `cash`, `capital`,
  `bc_borrowing`, `interest_income`, `interest_expense`, `writeoffs`,
  `dividends`, `remittance`/`remittance_origin`, `harvest_interest`,
  `run_cash`/`run_withdrawn`/`run_public`, `lolr_borrowed`/`lolr_interest`,
  `insured_payout`, `bailin_cut`, `treasury_rescue`, `capital_flight`,
  `gov_bonds`, `capital_target` — e os demais saldos do banco; a lista fechada
  é o manifesto (§5.3).
- `Group`: `cash`, `distributable`, `debt`, `credit_arrears`, `credit_total`,
  `credit_repaid`, `credit_reopen_*` (a parte monetária), `bank_deposit`,
  `debt_claims[].principal`, `b2b_spend_day`.
- `City`: `firm_cash`, `service_cash`, `private_cash`, `firm_sub`, `service_sub`,
  `protected_cash`, `firm_debt`, `firm_credit_arrears`, `service_wage_arrears`,
  `rural_wage_arrears`, `government_budget`, `regional_budget_*`,
  `bank_accounts[].{firm,service}`.
- `MonetaryState`: `emission`, `securities` (as reservas/paridades ficam
  `double`).
- `FxState`: `reserves`, `funded` (+ novo `fx_residual` por par).
- Tesouro: `nation_treasury`, `gov_bonds`, `gov_cash_open`.
- Mundo: `foreign_cash`, `transport_cash`, `construction_cash`, fundo de crise.
- **Obrigações** (não são caixa, mas são valor): `Pop.arrears_receivable`,
  `City.{firm_credit_arrears,service_wage_arrears,rural_wage_arrears}` e o
  passivo espelho na firma. Elas não entram em `money_total`, mas entram em
  `balance::Ledger.receivables/payables` — a identidade de crédito
  (`loans_gap`/`arrears_gap`, `sim_core.cpp:2086`) e a não-negatividade
  (`sim_core.cpp:1968`) também têm de fechar exatas. Ficam no manifesto.

Contrato: os **caminhos** de `money.writes.json` (5 fases, 45 folhas) não
mudam; muda o **tipo** do valor. O `block_contract` ganha uma checagem de tipo:
folha listada em `money_paths.json` que sair como `FLOAT` reprova.

Testes: `test_money_block.cpp` (14 casos) e `test_bank_rework.cpp` (varredura de
simetria) com `gap == 0`; `money_1n.json` com valores inteiros; assert de
`money_total` idêntico em toda transferência e `+concedido` exato no `lend`.

### 4.3 Etapa C — blocos locais

| Bloco | Vira `Money` | Continua `double` | O que muda no contrato/teste |
|---|---|---|---|
| **B4 Mercado** | `import_value[]`, `export_value[]`, `import_freight`, `tariff_revenue`, `revenue_by_product[]`, `freight_revenue` | `price`, `import_price`, `ma30`, `world_price`, `tariff.rate`, `stock/sold/demand` (quantidades) | `market.writes.json` idem em caminho; fixture `market_3c.json` com ticks; caso de frete soma-zero passa a `== 0` |
| **B3 Produção** | `Building.{revenue,costs,profit,opex,paid_wages,paid_opex,input_value,capital_stock,royalty_paid}`, `ConstructionProject` pago/restante | `capacity`, `efficiency`, `utilization`, `capital_per_capacity`, `wage` (taxa), `output_scale` | `production.writes.json`; `prod_1c.json` com ticks; "sem caixa" e `industry_investment_monthly` com igualdade exata |
| **B2 Consumo** | `Pop.{savings,taxes,service_spend,disposable,food_spend,external_income,rent_income,needs_spend,maslow_spend}`, `service_markets[].revenue` | `price`, `coverage`, `satisfaction`, coeficientes de cesta, quantidades | `consumption.writes.json`; `consume_1c.json`; "caixa fecha" vira `== 0` |
| **B1 Pessoas** | `Pop.{wage_income_by_level,stratum_wage,stratum_savings,stratum_debt,savings,informal_service_revenue}`, atrasos de salário | `wage_by_level` (taxa/dia), `minimum_wages` (taxa), `wage_rigidity`, população; avaliações `stratum_capital/wealth/equity` (não são caixa) | `people.writes.json`; `people_1c.json`; conservação de pessoas **e** de dinheiro |
| **B7 Agricultura** | crédito da safra (`claim.principal`), receita da colheita, custo de armazenagem, perdas monetizadas | `shelf_life`, `yield_scale`, `loss_share`, `quality`, `capacity_t` | `agri.writes.json`; `agri_1c.json`; 365 mini-dias com dinheiro exato |
| **B8 Logística** | frete pago, `port_charge`/demurrage, orçamento de porto, compra de combustível | `diesel`/`jet_fuel` (quantidade), `health`, `fleet_reserve` (fração), tarifa por modal | `logistics.writes.json`; `freight_2c.json`; frete soma-zero `== 0` |
| **B6 Energia** | `power_cash`, `plant_cash`, conta da cidade, subsídio | `tariff` (por MWh), `served_ratio`, `demand_mwh`, `generation_mwh` | `power.writes.json`; `power_1n.json`; `phase_power_settle` soma-zero `== 0` |
| **B9 Crise** | rescisão, liquidação de estoque, leilão, crédito de giro, `mothball_opex` | `crisis_stage`, `loss_days`, `utilization`, `mothball_efficiency_retention` (fração) | `crisis.writes.json`; `crisis_1c.json`; leilão com conservação exata |

Regra comum a todos: **um campo é `Money` ou `double`, nunca os dois.** Se o
bloco ainda não migrou, ele mantém `double` e converte **na porta de pagamento**
com `from_units_double` (uma vez por pagamento, não por linha da tabela). O
ledger, esse, só recebe `Money` desde a Etapa B.

### 4.4 Etapa D — borda

- **Status:** `money_total` e demais valores monetários saem como `int` (ticks)
  + `"money_scale": 10000` no dicionário de status. `EconomySim::get_status` não
  devolve mais `double` para dinheiro; a chave `mode == "demo"` e as demais
  chaves **não** mudam (A1b preservado).
- **Save:** §5.
- **IA:** `AiView` lê ticks e converte para `double` **só** em razões e
  comparações de política (ex.: `credit_limit`), nunca para pagar.
- **GDScript:** `int` do Variant é 64-bit; ticks de hoje (6,52e13) são exatos
  até 2^53. `tools/c1_world_ai_365.gd:2434` e `trajectory_digest.gd:207` hoje
  fazem `float(...)`; a Etapa D troca por `int(...)` e a formatação do digest
  passa a `%d`. Novo teste de borda `tools/money_json_boundary_test.gd` prova
  `int64 → JSON.stringify → JSON.parse_string → int64` sem perda; se o parser do
  Godot devolver `float`, o fallback declarado é serializar ticks como string
  decimal no save da borda Godot — **a decisão é do teste, não da suposição**.
- **HUD:** formatação de ticks e i18n ficam com `ui-ux-designer`; esta leva não
  toca `ui/` nem `docs/ui/`.

### 4.5 Conviver com `double` durante a transição

- `Money` não converte implicitamente; o compilador pega o erro.
- Proibido `Money + double`, `Money * double` (multiplicar dinheiro por razão é
  fronteira: `Money::scaled(double)` explícito, com a regra de §3).
- Proibido `Money` em serialização sem `.ticks()`.
- Proibido `to_units_double()` fora de `loader|save|status|tools|log`.
- Cada PR de bloco declara no `writes.json` que os caminhos monetários mudaram
  de tipo, e o teste de contrato reprova folha monetária `FLOAT`.

### 4.6 Re-pinagem das baselines — UMA vez, no fim

Durante a leva as comparações com baseline usam tolerância declarada
(`|Δmoney_total| ≤ nº de eventos do dia × 1 tick`, na prática `≤ M0 × 1e-9`) e
**não** re-pinam nada. No fim:

- `trajectory_sha256` 10 d OFF (`498bd2fd…`), 10 d ON e 90 d (`capcred2_gate90`);
- `docs/economy_ai/decisions.json` e os `run_*.json` de gate que carregam
  dinheiro;
- baseline `flagson` (drift bruto 0,8828%) e `off10`;
- `FIELDS` do `trajectory_digest.gd` (campo monetário passa a `..._ticks`).

**Regra da re-pinagem:** cada baseline re-pinada leva uma linha de
justificativa no PR — *o que mudou* (arredondamento único por evento ≤ 1 tick em
vez de erro acumulado de `double`), *o delta medido* e *o que não pode mudar*
(sinal/direção das métricas, falências, violações, travados, portão de comida).
Re-pinar sem justificativa reprova a revisão.

### 4.7 Build determinístico

`/fp:precise` (MSVC, default) e sem `/fp:fast`; no GCC/Clang, `-ffp-contract=off`
e sem `-ffast-math`. Isso garante que as poucas fronteiras `double → ticks`
(§3) sejam determinísticas. As somas de dinheiro não dependem disso: `int64` é
exato em qualquer ordem, vetorização ou CPU.

---

## 5. Save

### 5.1 Versão

`kSaveVersion` vai de **47** (`sim_constants.h:180`) para **48**. O save v48
grava, no topo, `"money_scale": 10000`; o load **recusa** save cujo
`money_scale` não seja `kMoneyScale`. Versão maior que a conhecida continua
recusada (`save_state.cpp:1252`).

### 5.2 Migração de leitura (v47 → v48)

Na carga de `version < 48`, cada folha do manifesto `money_paths.json` é
convertida **uma vez**:

```
ticks = llround(double_antigo * kMoneyScale)      // half-away-from-zero
```

com guarda: se `|valor| > kMoneyMax / kMoneyScale` antes da multiplicação, o
save é recusado (não se inventa valor saturado). A conversão é aplicada na
mesma passada do load, e o número de folhas convertidas vai para o log de
diagnóstico (não para o save).

Escrita: sempre inteiro cru (`Value::INT`), sem separador decimal — o
serializador do save já trata inteiro e inteiro fora do `int64` é erro declarado
(`save_value.cpp:365-386`, `save_value.h:98,188`). Nada de campo `money_scale`
por folha.

### 5.3 Manifesto `money_paths.json`

Lista **fechada** dos caminhos monetários do save (mesmo vocabulário do
`block_contract`), versionada junto com o código:

```json
{
  "scale": 10000,
  "paths": [
    "banks.banks.*.cash", "banks.banks.*.deposits", "banks.banks.*.loans",
    "banks.banks.*.capital", "banks.banks.*.arrears",
    "groups[*].cash", "groups[*].bank_deposit", "groups[*].debt",
    "groups[*].credit_arrears", "groups[*].distributable",
    "cities[*].firm_cash", "cities[*].service_cash", "cities[*].private_cash",
    "cities[*].firm_debt", "cities[*].firm_credit_arrears",
    "treasury.*", "fx.currencies.*.reserves", "fx.currencies.*.funded",
    "buildings[*].revenue", "buildings[*].profit", "buildings[*].opex",
    "cities[*].pop.savings", "..."
  ]
}
```

O manifesto é a **fonte única** de três coisas: migração de save, checagem de
tipo no contrato de bloco e auditoria de completa (grep de campo monetário fora
do manifesto reprova).

### 5.4 Testes de save

- `save_roundtrip` (C++): grava v48, lê, grava de novo → **bytes idênticos** e
  todos os ticks iguais.
- `save_v47_migration`: fixture `tests/fixtures/save/money_v47_sample.json`
  (save real de 10 d, recortado, gerado a partir do HEAD antes da migração):
  carregar → todos os ticks iguais a `round(valor × 10000)`; `money_total`
  difere do v47 em ≤ (nº de contas) × 1 tick; carregar de novo o v48 resultante
  é idempotente.
- `tools/economy_integration_test.gd` e `population_demo_test.gd`: chaves
  monetárias passam a inteiro; **nenhuma chave nova** além de `money_scale`.

---

## 6. Riscos e armadilhas

1. **Frações minúsculas hoje.** `1e-12` em `bank_credit.cpp:69-71` (ordenação
   de taxa) é razão — fica. Os limiares de **valor** (`interest <= 1e-12`,
   `unpaid > 1e-12`, `money.residual()`) desaparecem. Onde o limiar mascarava
   erro de `double`, o inteiro expõe o bug — é o objetivo, mas esperar falhas no
   primeiro dia.
2. **Caixa negativo.** Hoje `std::max(0.0, x)` esconde. Em `Money`, negativo é
   violação: piso explícito + assert + log; nunca clamp silencioso.
3. **Tolerâncias que viram zero.** `book_tolerance` e `bc_tolerance` param de
   existir (ou viram `0` ticks). Dias que hoje "passam raspando" (residual
   1e-6 hoje, teto 0,0065) passam a reprovar. Prever uma rodada de saneamento
   antes da Etapa E.
4. **`double` escondido em razão.** `drift`, `drift_pct`, `cash_residual` como
   *métrica*, `net_worth_per_capita`, PIB: continuam `double` (razão/índice).
   Só o **numerador monetário** vira `int`. Não converter a métrica.
5. **Câmbio sem inventário.** Converter entre moedas sem conta de inventário por
   par cria moeda. A Etapa B tem de criar `fx_residual` e o inventário por par
   **antes** de qualquer conversão inteira.
6. **`2^53` na borda.** Ticks acima de 2^53 perdem exatidão em qualquer ponte
   `float` (Godot `float()`, JSON mal tipado, planilha). A guarda de §2.3 e o
   teste de borda de §4.4 cobrem; o save em si (inteiro cru) não perde.
7. **Godot Variant.** `int` é 64-bit (ok). O risco é o parser JSON devolver
   `float` para token inteiro — por isso o teste de borda é **critério**, não
   nota de rodapé.
8. **Fixture antiga.** `block_world` lê JSON; fixture com `"cash": 1000.0`
   continua válida se o loader converter com `from_units_double` — mas o teste
   de tipo deve exigir inteiro na fixture para não esconder regressão. Decisão:
   fixture **em ticks** (inteiro) a partir da Etapa A; o loader aceita `double`
   só para compatibilidade, com aviso.
9. **GDScript `float` no digest.** `trajectory_digest.gd` formata `%.6f`; com
   ticks, `%d`. O hash muda **uma vez** — se mudar duas, alguém está re-pinando
   por bloco.
10. **Save do usuário.** Save v47 do jogador é lido e migrado; o v48 não abre em
    binário antigo (recusa declarada, como hoje para versão futura). Avisar no
    changelog da leva.

---

## 7. Critério de aceite da leva

1. **Suíte C++ verde** (`sim_unit_tests`, contagem do dia), com
   `-tc="dinheiro:*"` e `-tc="contrato: money*"`; a varredura de simetria do
   crédito com **`gap == 0` exato** (não `< 1e-9`).
2. **Sonda 10 d com conservação exata:** `cash_residual == 0`,
   `financial_sum == 0`, `bank_money_delta_total == Σ bank_money_today`, e
   `money_after − money_before − emission − Σ bank_money_today == 0` em todo
   dia (tolerância deixa de ser `max(1e-3, |M|*1e-12)`). Rodar OFF e ON.
3. **Gate 90 d com a emenda §10.1-E** (`docs/economy/wholesale_payer.md:558`):
   `drift_resid ≤ 0,015`, `expansao_M1 ≤ 0,025`, `expansao_cap ≤ 0,010`,
   0 violações, 0 dias travados, portão de comida e falências não pioram.
4. **Re-pinagem única** de `trajectory_sha256` (10 d e 90 d), `flagson` e
   `off10`, com justificativa por baseline (§4.6) e delta medido.
5. **Save:** round-trip v48 byte-idêntico; migração v47 documentada e testada;
   `money_scale` presente e validado; nenhuma chave de save nova além dele e de
   `fx_residual`.
6. **Documentação:** `GAME_STATE.md` atualizado (seção de economia + decisão da
   leva) e `docs/economy/blocks/README.md` §7 com o aceite medido.
7. **Revisão:** `qa-docs` revisa contrato e dados; `gerente-qualidade` veta
   commit de núcleo/perf se (2) ou (3) não fecharem.

---

## 8. Anexo — comandos de verificação (execução futura)

```powershell
$godot = "C:\Users\artur\OneDrive\Área de Trabalho\Godot_v4.7.2-stable_win64.exe"

# bloco Dinheiro e contrato (C++)
& gdextension/build-unit-tests/sim_unit_tests.exe -tc="dinheiro:*"
& gdextension/build-unit-tests/sim_unit_tests.exe -tc="contrato: money*"

# sonda 10 d (OFF e ON), com conservação exata
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- --days=10

# contrapartes GDScript
& $godot --headless --path . --script res://tools/economy_integration_test.gd
& $godot --headless --path . --script res://tools/economy_ai_test.gd
& $godot --headless --path . --script res://tools/population_demo_test.gd

# longo prazo (só no fecho da leva)
& $godot --headless --path . --script res://tools/economy_long_run_test.gd
```

`economy_long_run_test.gd` é lento: só no fecho da leva (§7.3).
`economy_panel_test.gd` continua falhando por BOM pré-existente em
`core/ui/city_economy_panel.gd` — não entra no aceite desta leva.
