# Dinheiro em inteiro de 64 bits (`Money`) — desenho da migração

**Leva:** Money int64 (autorizada). **Natureza:** DESENHO. Nenhuma linha de código,
save, `data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Base:** desenho em `639e64c2` (HEAD de então `162b8a87`); andaime da Etapa A
commitado em `6093e806` (`gdextension/src/sim/money.h`). Em divergência com o
código, o código vence.

**Emenda E1 (R6, 2026-12-12).** Resolve C1–C5 e os achados C6–C12 da revisão
adversarial `qa-docs` (`G:/opengs_tmp/r6/money_int64_review.md`, sobre
`639e64c2`). Cada correção está aplicada **no corpo**, onde a regra vive, e
indexada na tabela de decisões de §9 com a evidência medida e o arquivo:linha.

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

**Correção E1 — residual do gate vigente.** O gate 90 d
(`G:/opengs_tmp/r6/capcred2_gate90.json`, `balance.invariant`) mede
`cash_residual = -5,05447387695313e-05` unidade = **−0,505 tick** (não 0,1 tick,
que é o que a leitura rápida do `1e-5` em unidades sugere);
`financial_sum = 3,27825546264648e-07` = 0,0033 tick; e
`receivables − payables = −1e-10` = 1e-6 tick. É ruído de soma em `double`
(somar ~6,7e9 com eps 2,2e-16), **não** fluxo sub-tick: em `int64` os três viram
`0` por construção. Esse residual não serve como prova de fluxo sub-tick — quem
prova isso são os casos medidos de §2.2 (juro por claim e câmbio de valor
pequeno).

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
| `money_total` do mundo (365 d) | 6.523.551.982,90 | `docs/economy/perf/c2b1fix_world_ai_365.json` |
| `money_total` do gate 90 d (fim) | 6.684.895.109,64 | `G:/opengs_tmp/r6/capcred2_gate90.json` (`balance.invariant.money_total`) |
| salário por trabalhador-dia (taxa, continua `double`) | 0,0109873 | save v47 de 30 d (`G:/opengs_tmp/r6/rt_split_save.json.day30`, 861 prédios) |
| folha diária de um prédio | 0,092047 | idem (`jobs × wage`, mínimo dos 861) |
| `opex` diário de um prédio | 0,75 | idem |
| menor `group.cash` não-zero | 3,5527e-15 | idem (9 de 27 contas abaixo de 1 tick) |
| menor `group.distributable` não-zero | 2,8091e-10 | idem (29 de 197 abaixo de 1 tick) |
| juro diário de empréstimo médio | 0,2662 | claim médio 5.520 un (148.462.671 / 26.897) × 1,7601% a.a. / 365 |
| juro de safra acumulado (10 d, 179 nações) | 21,27 | `G:/opengs_tmp/r6/atorfirst2_on10.json` |

Os valores 0,01675 / 0,05956 / 0,08616 citados em versões anteriores vinham de
`b2_sb.json`, que **não existe** no repositório nem em `G:/opengs_tmp` (a única
ocorrência do nome era esta doc). A tabela acima é medida no save v47 de 30 d
citado e é reproduzível: a menor conta real não é o caixa de um grupo
(0,08616), é `3,55e-15` — e é isso que a migração zera (§5.2).

Taxa de juros de referência: mediana **1,7601%** a.a. no gate 90 d vigente
(`monetary.rate_pct.median`, p90 3,2147%) e **0,4637%** na sonda de 365 d
(p90 6,25%). As duas aparecem nos exemplos porque o limiar de 1 tick por claim
depende da taxa vigente.

Candidatos (`S` = ticks por unidade; M0 de hoje = 6,52e9 unidades):

| S | tick | M0 em ticks | margem até 2^53 | margem até int64 | menor folha (0,0920) |
|---:|---:|---:|---:|---:|---:|
| 10^2 | 0,01 | 6,52e11 | 13.812× | 14.146.000× | 9,2 ticks — **inaceitável** |
| **10^4** | **0,0001** | **6,52e13** | **138×** | **141.460×** | **920,5 ticks — ok** |
| 10^5 | 0,00001 | 6,52e14 | 13,8× | 14.146× | 9.204,7 ticks |
| 10^6 | 0,000001 | 6,52e15 | 1,38× | 1.415× | 92.047 ticks |

**Decisão: `kMoneyScale = 10^4` (tick = 0,0001 da unidade base).**

1. É o **maior** múltiplo de 10 que mantém margem ≥ 100× até `2^53`. Isso
   importa porque `2^53` é o teto em que o tick ainda é **exato dentro de
   `double`** — e a borda GDScript/JSON hoje converte tudo para `float`
   (`tools/c1_world_ai_365.gd:2434`, `tools/trajectory_digest.gd:207`). Com
   `10^5` a margem cai para 13,8×, com `10^6` para 1,38×: qualquer inflação de
   campanha longa quebraria a borda antes de quebrar o `int64`.
2. Resolve com folga o menor fluxo real (folha de 0,0920 → 920 ticks;
   quantização de meio tick ≤ 0,06%) e o salário por trabalhador-dia
   (0,0109873 → 109,9 ticks — a taxa continua `double`; se um dia for paga por
   unidade, cabe).
3. O que a escala **não** resolve é juro diário abaixo de 1 tick — e isso é
   **mais frequente do que parece**: com a taxa mediana do gate (1,7601% a.a.)
   o juro diário cai abaixo de 1 tick para claim abaixo de
   `365 / 0,017601 = 20.737 ticks = 2,07 unidades`; com a mediana de 365 d
   (0,4637%) o limiar é 7,87 unidades. Exemplo aritmético: claim de 1,5 un a
   1,7601% → `0,0000723/dia` = 0,723 tick → **0 tick hoje** (o fluxo se perde);
   com `carry` (§3.1) vira 1 tick no segundo dia. O claim médio (5.520 un) rende
   2.662 ticks/dia e não precisa disso; os claims pequenos (reabertura de
   capacidade) precisam. Escala é para caber; carry é para fechar.
4. Alternativa rejeitada: `10^2` (centavo). Uma folha de 0,0920 viraria 9
   ticks (erro até 10% no dia) e o salário por trabalhador-dia não seria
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
  `sim_core.cpp:1760`; as checagens estão em ~1944–2278). **Nunca saturar valor
  de ledger**: saturar cria ou destrói dinheiro e quebra a conservação — é pior
  que abortar o dia.
- Acumuladores que **não** são ledger (totais de vida, contadores de
  diagnóstico) podem saturar, declarado no campo e no status. Não entram em
  `money_total` nem na identidade de conservação. **Correção E1 (C5): eles
  *são* serializados** — `groups[*].{revenue,profit,dividends,taxes,capex,
  credit_*}`, `banks.*.{interest_income,interest_expense,writeoffs,dividends}`,
  `cities[*].{service,opex,freight,construction}_revenue`,
  `cities[*].pop.{wage_income,capital_income,taxes,external_income}`,
  `region.{income,taxes,wage_income}`, `companies[*].revenue_total` e
  `group_flows[*].*` estão no save (`save_state.cpp:790-871`,
  `save/finance.cpp:288`, `save/city.cpp:235-239`, `save/region.cpp:38-40`,
  `save/power.cpp:52`). Logo viram `Money` no bloco dono e entram no manifesto
  (§5.3) como `role: "accumulator"` — o critério de grep passa a valer. A
  saturação é inalcançável na prática: o maior (`group.revenue_total`, 4,09e7
  un no dia 30 de um save v47) levaria ~660 mil dias (~1.800 anos) de simulação
  para chegar a 9,2e18 ticks.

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

**Regra de transição (E1).** O valor convertido pelo **pagador** é o
autoritativo: o recebedor credita exatamente os ticks recebidos e **não**
recalcula o próprio `double`. Sem essa regra, com o pagador em ticks (B5) e o
recebedor ainda em `double` (B4/B3), cada pagamento sofre **duas** conversões —
até 1 tick de diferença por evento e arbitrariamente distribuída entre as
partes. É a mesma regra que §3.1/§3.2 já fixavam para juro e tributo, agora
como regra geral da convivência.

**Proibido roundtrip (E1).** `from_units_double(to_units_double(x))` é proibido
como caminho de cálculo. Ticks são a verdade; unidades existem só para display
(`status`, HUD, log). O roundtrip é exato apenas abaixo de ~4,5e15 ticks —
medido por `qa-docs` em 200 mil amostras por faixa: **7,5%** de falhas em
[4e15, 5e15] e **20,6%** em [8e15, 9e15]. Ou seja, a margem real da ponte de
unidades é 69× (não 138×): `kMoneyTicksSanity` (§2.3) protege a **ponte de
display**, não a faixa de ticks. A proibição não é "confie no limite": o
`grep` de CI que restringe `to_units_double()` aos arquivos de display e
`from_units_double()` aos de borda impede a composição; e o único ponto de
leitura de dinheiro no load é `money_from_save` (§5.2), que **não** passa por
unidades.

---

## 3. Arredondamento nas fronteiras

**Princípio:** o núcleo é exato (inteiros). Arredonda-se **só** onde uma
quantidade inteira é multiplicada por uma fração (taxa, alíquota, participação,
paridade). Cada regra abaixo declara: quem arredonda, para que lado, **quem fica
com o resto** e como o resto é carregado. O resto sub-tick (`carry`) é sempre
estado local do agente: **nunca** entra em `money_total` nem na identidade de
conservação, mas **entra no save** no campo do agente que o acumula (§3.1) —
sem isso um save/load no meio do dia zera o carry e o juro do run contínuo
diverge do run salvo (quebra `world_equivalence`). Ele é determinístico porque é
**inteiro em sub-ticks**, não `double` (§3.1): nenhuma aritmética de dinheiro
passa mais por ponto flutuante, nem para carregar o resto.

### 3.1 Juros (cobrados e pagos)

`juro_ticks = floor(P_ticks × r / 365 + carry)`; `carry' = P_ticks × r / 365 + carry − juro_ticks`.

- **Quem fica com o resto:** o **devedor** — o juro não cobrado continua no
  caixa dele e é cobrado no dia em que o `carry` completa 1 tick. O banco
  recebe o inteiro; a transferência debita e credita o **mesmo** valor, então
  `money_total` não se move (juro é transferência; a destruição de depósito da
  `phase_credit` é a outra perna, já existente).
- **Campo e save (C2, decisão E1).** O carry é `BankLoan.interest_carry`
  (`sim_types.h:1328`), isto é, **por claim** — a chave natural é
  (devedor, credor), porque o juro é calculado por claim
  (`bank_period.cpp:349-361` e `620-628`). Não existe carry "por banco": o banco
  não governa o dia em que o devedor paga, e um claim de outro devedor não pode
  herdar o resíduo. Serialização: `write_bank_claims`
  (`save_state.cpp:44-62`) grava `"interest_carry"` e `load_bank_claims`
  (64-101) lê com `std::clamp(valor, 0, kCarryLimit-1)`; o valor é **inteiro em
  sub-ticks**, não FLOAT — todas as folhas de dinheiro do save continuam
  inteiras. `money_total` não soma o carry (ele não é dinheiro).
- **Representação inteira.** O carry é `std::int64_t` em **sub-ticks de 1e-9
  tick**. O `MoneyCarry` de `money.h:301-325` (versão `double`, ainda não usada
  por nenhum bloco) é **substituído** no B5 por:
  `daily_milli = P_ticks × r_nano / 365` em `__int128`, com
  `r_nano = llround(r × 1e9)`; `juro_ticks = (daily_milli + carry) / 1e9`;
  `carry' = (daily_milli + carry) % 1e9`. Faixa: `P_ticks ≤ 4,5e15` e
  `r_nano ≤ 1e9` dão produto `≤ 4,5e24`, folgado dentro de `__int128`; o carry
  fica em `[0, 1e9)` e cabe em `int64`. Quantizar a taxa a 1e-9 a.a. muda o
  juro em menos de 1 tick para qualquer claim abaixo de **7,3e7 unidades**
  (`0,5e-9 / 365 = 1,37e-12` por dia; o claim médio é 5.520 un); no livro inteiro
  (1,48e8 un = 1,485e12 ticks) o desvio máximo é **~2 ticks/dia**
  (1,4e-12 relativo). A taxa continua `double` para preço/política e status — só
  o caminho de dinheiro usa `r_nano`.
- **Teto do carry (< 1 tick, prova).** Por construção o carry é o **resto** de
  uma divisão inteira por `1e9`, logo `0 ≤ carry < 1e9` sub-ticks em todo tick
  — não há como alcançar 1 tick. A identidade que importa é telescópica: depois
  de N dias, `juro_exato_acumulado − juro_cobrado_acumulado = carry_N < 1 tick`.
  Ou seja o carry **não acumula erro**: o atraso entre o exato e o cobrado é
  sempre menor que um tick, em qualquer dia, para sempre. Teste de propriedade:
  N = 1e5 dias com taxa "feia", `0 ≤ carry < 1e9` e `|Σ cobrado − Σ exato| < 1`
  tick em todo prefixo.
- **Fechamento e merge do claim (C2).** Quando `principal + arrears == 0`, o
  carry é **descartado** (vira 0): é juro que nunca foi cobrado, não é dinheiro
  e não está em `money_total`, então descartá-lo não cria nem destrói valor — o
  devedor deixa de pagar < 1 tick, declarado. No *merge* de claims do mesmo
  credor (`loan_claim`, `money_internal.h:130-141`, usado em
  `bank_capital.cpp:567-584`), `carry = (carry_a + carry_b) % 1e9`, com a parte
  inteira descartada pela mesma razão (≤ 1 tick por merge; declarado, nunca
  vira cobrança surpresa).
- **Juro que o banco paga ao BC (`interest_expense`).** É um **limite**
  (`min(cash, bc_borrowing × base_rate / 365, paid)`, `bank_period.cpp:653-656`):
  não precisa de carry — arredondar para baixo é conservador (o banco paga ≤ o
  exato) e o resíduo nunca sai do banco.
- **Juro pago a depositante.** **Não existe no código:** nenhum sítio credita
  juro ao depositante (a busca por taxa de depósito no núcleo não acha nenhum
  caminho; o que existe é a destruição de depósito quando ele paga juro do
  próprio empréstimo, `bank_period.cpp:620-648`). Quando existir, o carry é
  `City::BankAccount.interest_carry` (chave (cidade, banco)), criado no **mesmo
  PR** que criar o call site, com o mesmo teste de propriedade — não se cria
  campo morto antes.
- **Exemplo (medido):** P = 9.312,00 = 93.120.000 ticks; r = 0,004637
  (`r_nano = 4.637.000`); `daily_milli = 93.120.000 × 4.637.000 / 365 =
  1.183.006.680.000` (unidades de 1e-9 tick) →
  `93.120.000 × 0,004637 / 365 = 1.183,00668` → cobra **1.183 ticks** (0,1183),
  `carry ≈ 6,68e6` sub-ticks (0,00668 tick). Em 365 d o total cobrado fecha em
  ≤ 1 tick do exato (431.797 ticks), por telescopia, sem acumular erro.
- **Teste:** simetria do crédito (`test_bank_rework.cpp:2090`) com principal
  "feio" — depois de cada operação, `Σ loans == Σ debt == Σ principal` com
  `gap == 0` (hoje `< 1e-9`) e `money_total` idêntico; `save_roundtrip` com
  `interest_carry ≠ 0` (ler/gravar/ler → bytes e ticks idênticos); e o teste de
  equivalência save/load no meio do dia (o juro do dia seguinte é o mesmo do run
  contínuo).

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

### 3.4 Câmbio entre moedas (par de taxas) — **fora do B5 (C6/E1)**

**Hoje não existe fluxo de dinheiro entre moedas.** `exchange.cpp:655-730` só faz
intervenção do BC (`create_local_money` / `destroy_local_money` contra reservas)
e `rate_of_code` / `conversion_price` alimentam preço e status
(`central_bank.cpp:436`, `exchange.cpp:965`); no save v47 as 135 moedas estão com
`reserves = 0` e `funded = false`. Portanto a regra abaixo é **mecânica nova**,
com PR próprio **depois** da leva: não é critério de aceite do B5 nem do v48, e
`fx_residual`/`fx_carry` não entram no save enquanto não houver call site.

Regra proposta (quando o call site existir):

- **Quem fica com o resto:** o **par**, na **mesma** moeda de saída —
  `fx_carry[par][moeda_saída]`, inteiro em sub-ticks do output. A redação
  anterior ("reconciliar por transferência de ≤ 1 tick entre as reservas das
  duas moedas") estava errada: uma perna em A e outra em B muda a soma de **cada**
  moeda, e cada moeda tem livro próprio (`money_total` por moeda,
  `central_bank::allocate_money`). A reconciliação é sempre dentro da mesma
  moeda; o desvio entre moedas é matéria do **BoP** (valor de entrada × valor de
  saída nas taxas declaradas), não de conservação de `money_total`.
- **Conservação por perna:** os ticks de A debitados do pagador vão para as
  reservas do BC em A (ou são destruídos, conforme o regime); os ticks de B
  creditados ao recebedor saem das reservas do BC em B (ou são criados contra
  elas, como o `create_local_money` já faz). Cada perna é exata na sua moeda.
- **Guarda de faixa (C8/E1).** O pior par medido no save v47 é SGD/BIF =
  `1,814537 / 0,013894 = 130,599` → `6,524e9 un × 130,599 = 8,521e11 un =
  8,521e15 ticks = 94,6% de 2^53`. O `int64` tem folga de 1.080×, mas
  `floor(x × taxa_entrada / taxa_saída)` em `double` **deixa de ser exato** perto
  de 2^53. Decisão: **toda conversão usa o caminho de 128 bits** — as taxas do
  save têm 6 casas (1,814537 / 0,013894), então `taxa_micro = llround(taxa ×
  1e6)` e `saída = (entrada_ticks × taxa_entrada_micro) / (1e6 ×
  taxa_saida_micro)` em `__int128` (exato por construção). O caminho `double`
  só é aceito enquanto `M0 × razão_teto ≤ 0,5 × 2^53` (guarda de 50%); acima
  disso, taxa que não caiba em micro (`|taxa × 1e6 − round| > 0`) é **rejeitada**
  com `money_fx_range` e registrada — nunca arredondada em silêncio. Vale para
  qualquer conversão, não só para pagamento de câmbio.
- **Exemplo (unidade corrigida).** 10.000,00 AAA_CR = 100.000.000 ticks; taxas
  2,001 AAA_CR por XGS e 1,0 XGS por âncora → `100.000.000 / 2,001 =
  49.975.012,4937` → **49.975.012 ticks XGS** (4.997,5012) e
  `carry_fx = 0,4937` **tick** (não 0,49 unidade) na moeda XGS. Com 2,0 exato,
  50.000.000 ticks e `carry = 0`.
- **Teste:** `test_money_block.cpp` (caso de câmbio e BoP) — identidade do BoP
  fecha, `Σ ticks por moeda` antes = depois para cada moeda, e o teste de faixa
  com o par de razão máxima (SGD/BIF) provando `__int128` × `double` no limite.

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
| juros cobrados | `floor` + carry | devedor | `BankLoan.interest_carry` (sub-ticks, **no save**) | simetria + propriedade do carry |
| juro pago pelo banco ao BC | `min` (limite) + `floor` | banco | nenhum | `phase_credit` |
| juro pago a depositante | `floor` + carry | banco | **não existe hoje**; campo quando houver call site | `phase_credit` |
| tributos | `ceil` | Tesouro | nenhum (imediato) | `phase_fiscal` |
| amortização por receita | `floor` | pagador | nenhum | crédito de giro |
| câmbio (**fora do B5**) | `floor` + carry em 128 bits | par, na moeda de saída | `fx_carry[par][moeda]` | câmbio + BoP |
| rateio | maior-resto | ninguém (soma exata) | nenhum | orçamento regional |

---

## 4. Plano bloco a bloco

### 4.1 Ordem e por quê

1. **Etapa A — andaime (sem mudança de comportamento), commitada em `6093e806`:**
   `money.h`, `kMoneyScale`, `operator+/-` checados,
   `Money::from_units_double`, flags de compilador, helper de teste
   `assert_money_exact`. Falta desta etapa: `money_paths.json` (manifesto com
   `role`, §5.3), o `MoneyCarry` inteiro (§3.1) e o helper
   `money_from_save` (§5.2).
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
5. **Etapa E — re-pinagem única** das baselines **e bump do save** (§5.1: o
   número de versão muda **uma vez**, no último PR da leva, quando todos os
   blocos já são ticks).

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
  `rural_wage_arrears`, `bank_accounts[].{firm,service}`; e `government_budget`,
  `regional_budget_*` **também viram ticks**, mas como `limit` no ON e `cash` no
  OFF (tabela de C4 abaixo) — nos dois casos a aritmética é inteira.
- `MonetaryState`: `emission`, `securities` (as reservas/paridades ficam
  `double`).
- `FxState`: `reserves`, `funded` — **sem** `fx_residual`: o câmbio de pagamento
  não tem call site e é mecânica nova, **fora do B5** (§3.4). `funded` é booleano
  e não vira `Money`.
- Tesouro: `nation_treasury` (conta **assinada**, §4.2.1), `gov_bonds`,
  `gov_cash_open` (limite).
- Mundo: `foreign_cash`, `transport_cash`, `construction_cash`, fundo de crise.
- **Obrigações** (não são caixa, mas são valor): `Pop.arrears_receivable`,
  `City.{firm_credit_arrears,service_wage_arrears,rural_wage_arrears}` e o
  passivo espelho na firma. Elas não entram em `money_total`, mas entram em
  `balance::Ledger.receivables/payables` — a identidade de crédito
  (`loans_gap`/`arrears_gap`, `sim_core.cpp:2086`) e a não-negatividade
  (`sim_core.cpp:1968`) também têm de fechar exatas. Ficam no manifesto.

Contrato: os **caminhos** de `money.writes.json` (5 fases, **47 entradas no
`allow`**) não mudam; muda o **tipo** do valor. O `block_contract` ganha uma
checagem de tipo: folha listada em `money_paths.json` que sair como `FLOAT`
reprova.

**Contagem corrigida (E1/C9).** O `allow` tem 47 entradas, das quais **22 são
valores monetários**: 2 de banco (`cash`, `deposits_funding`), 14 de cidade
(7 por cidade: `firm`/`service` das `bank_accounts` + `firm_cash`, `firm_sub`,
`private_cash`, `service_cash`, `service_sub`), 2 de `fx.currencies.*.reserves`,
2 de `groups[*].b2b_spend_day`, `monetary.policies.XGS.emission` e
`…XGS.securities`. As outras 25 são ids, razões, preços (`conversion_price`,
`parity`), bandeiras (`funded`) e contadores (`*_day`, `devaluations`) — não
viram `Money` e não entram no manifesto. Medido em
`gdextension/tests/fixtures/blocks/contracts/money.writes.json`.

### 4.2.1 Classificação por papel (C1, C4, C5) — a tabela do manifesto

O mesmo campo muda de papel com a flag. O manifesto `money_paths.json` (§5.3)
leva `role` por caminho, e é ele que decide se a conta entra em `money_total`,
se tem carry e se pode negativar.

**Limites não são caixa (C4).** Com `national_treasury` ON,
`City.government_budget` e `CityGov.cash` são **limite do mês** e ficam fora de
`money_total` (`sim_core.cpp:683-686`); com a flag OFF são **caixa** e entram
(`sim_core.cpp:696`, `city_gov::money_total`, `blocks/money/city_gov.cpp:629-643`).

| Campo | `national_treasury` OFF | ON | `role` | Negativo? | Resíduo |
|---|---|---|---|---|---|
| `cities[*].government_budget` | **caixa** (em `money_total`) | **limite** de serviços do mês | `cash` / `limit` | não (nos dois) | caixa: nenhum; limite: nenhum |
| `city_gov[*].cash` | **caixa** (em `money_total`) | **limite** de obras do mês | `cash` / `limit` | não | nenhum |
| `cities[*].regional_budget_limit_month` | — | limite derivado (serviços + obras) | `limit` | não | nenhum |
| `cities[*].regional_budget_open_{services,works}` | — | restante da dotação | `limit` | não | nenhum |
| `ws.gov_cash_open[*]` | — | restante das obras por nação | `limit` | não | nenhum |
| `city_gov[*].projects[*].reserved` | **caixa** | **caixa** | `cash` | não | nenhum |

Regra dos limites: **não carregam resíduo e não têm carry.** São recalculados do
zero todo mês a partir de `max(0, saldo do Tesouro) × share` por peso de
população, com a **última região levando o resto exato** — a soma das dotações é
igual ao disponível, sem sobra (`treasury.cpp:118-171`). Em ticks:
`disponível = floor(max(0, saldo) × share)`, as cotas por maior-resto (§3.5) e a
última leva o resto; `works = floor(disponível × works_share)` e
`services = disponível − works` (fecha exato). O gasto debita o Tesouro pelo
**mesmo** valor (`treasury.cpp:246-250`) e o saldo pode ir a negativo (dívida do
Estado, D-138) — o limite do mês seguinte nasce de `max(0, saldo)` e pode ser 0.

**Contas assinadas (C1).** "Caixa negativo = violação" vale para o ledger, com
duas exceções que **já são semântica do jogo** e estão declaradas no código:

| Conta | Pode negativar? | Por quê | Evidência |
|---|---|---|---|
| `ws.foreign_cash` | **sim** | posição do exterior: o resto do mundo financia importação; é dívida implícita do país com o exterior | `balance.cpp:219-221` ("pode ser negativo por desenho"), `sim_core.cpp:1914` |
| `nation_treasury[nação]` | **sim** | dívida do Estado (D-138); a dotação seguinte nasce de `max(0, saldo)` | `treasury.cpp:246-247`, `327-329` |
| todo o resto: cidades (`firm_cash`, `service_cash`, `private_cash`, `firm_sub`, `service_sub`, `government_budget`, `pop.savings`, `stratum_savings`), grupos, bancos (`cash`, `deposits`, `deposits_funding`, `loans`, `arrears`, `bc_borrowing`), usinas, obras, fundo de seguro | **não** | caixa/obrigação de agente | `check_nonneg`, `sim_core.cpp:2202-2278`; posição de crédito, `2096-2110` |

Medido no gate 90 d: `foreign_cash = -928.122.843,62` unidades
(`balance.world.external_cash`) = `-9,2812284362e12` ticks, 0,1% de `int64`. Com
a regra antiga ("negativo = violação") o **dia 1** do gate abortaria. Onde hoje
não há checagem explícita (`plant.cash`, `company.cash`,
`deposit_insurance.fund`, `construction_projects[].reserved`,
`city_gov.projects[].reserved`), o B5 adiciona `check_nonneg`; o invariante de
sinal passa a ser **por conta**, com estas duas exceções e nenhuma outra.

**Acumuladores de vida (C5).** Entram no manifesto como `role: "accumulator"` e
viram `Money` no bloco dono — eles são soma de pagamentos, então o próprio
`Money += double` do compilador obriga a conversão: `groups[*].{revenue_total,
profit_total,dividends_total,taxes_total,capex_total,credit_total,credit_repaid}`,
`group_flows[*].{repatriated_in,repatriated_out,dividends,taxes,subsidy}`,
`banks.banks.*.{interest_income,interest_expense,writeoffs,dividends}`,
`cities[*].{service_revenue,opex_revenue,freight_revenue,construction_revenue}`,
`cities[*].pop.{wage_income,capital_income,taxes,external_income}`,
`region.{income,taxes,wage_income}`, `companies[*].revenue_total`. Não entram em
`money_total`; a saturação é declarada por campo (§2.3) e inalcançável no
horizonte do jogo. Com isso o critério "grep de campo monetário fora do
manifesto reprova" deixa de reprovar o próprio save.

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
e sem `-ffast-math`. Isso garante que as **poucas** fronteiras `double → ticks`
sejam determinísticas: conversão de definição/save (`from_units_double`) e
multiplicação por razão (`Money::scaled`). O carry não está mais entre elas —
passou a inteiro em sub-ticks (§3.1), e por isso o juro deixou de ser o único
estado monetário dependente de FP. As somas de dinheiro não dependem de nada
disso: `int64` é exato em qualquer ordem, vetorização ou CPU.

---

## 5. Save

### 5.1 Versão — **um único bump, no fim da leva (C3, decisão E1)**

Decisão: **save com blocos mistos é proibido**, e a leva inteira (B5 → B9) entra
num **único** `kSaveVersion = 48`, no último PR (Etapa E). Justificativa:

1. A leva é curta e toca só a economia. Versionar por bloco (48.1, 48.2…) cria
   uma tabela de compatibilidade por bloco que ninguém apaga depois.
2. O consumidor do save é o **jogador**, que não tem "v48 do bloco B4". Um número
   de versão que significa coisas diferentes em builds diferentes é exatamente o
   buraco de C3: um build que já migrou B4 lê um v48 gerado antes e não tem como
   saber se `buildings[*].revenue` é tick ou unidade.
3. O bump único casa com a "re-pinagem única" (§4.6): uma data, um commit, um
   conjunto de baselines.

Durante a leva:

- `kSaveVersion` **continua 47** até a Etapa E. Saves escritos por builds
  intermediários são **dev-only**: levam `version = kSaveVersion + 1000` (1047) e
  `"money_dev_mixed": [<caminhos já em ticks>]`. Um build de release (que conhece
  só 47) **recusa** 1047 pela regra que já existe (`save_state.cpp:1252`:
  `version > kSaveVersion` → `ws.active = false`); um build dev lê 1047 só com a
  flag de dev ligada. Save intermediário não é formato de produto: não há
  promessa de leitura entre builds, só de round-trip no **mesmo** build — que é o
  teste que o PR de cada bloco roda.
- Na Etapa E: `kSaveVersion = 48`, o caminho 1047 é **removido** (saves de dev
  viram lixo declarado) e o v48 só passa a ser escrito quando **todos** os blocos
  já são ticks.
- O save v48 grava, no topo, `"money_scale": 10000` e `"money_paths_version": 1`;
  o load **recusa** save cujo `money_scale` não seja `kMoneyScale`. As duas
  chaves só são **exigidas** em `version >= 48` (o v47 não as tem).

### 5.2 Leitura — **um único ponto e type-aware**

Toda folha monetária passa por um helper único, em vez de `double(data.get(...))`
e `long long(data.get(...))` espalhados (`save_state.cpp:207-233`,
`save_value.cpp:205-233`): ler um FLOAT de unidades como inteiro **trunca**, e um
INT de ticks como `double` divide por 1e4 — erro de 10.000×, não de 1 tick.

```cpp
// save/money_io.h (novo): ÚNICO ponto de leitura/escrita de dinheiro no save.
Money money_from_save(const Value& v, int version);
void  money_to_save(Value& out, Money amount);   // sempre Value::INT
```

- `version >= 48` → `Money::from_ticks(Value::INT)`; FLOAT numa folha listada no
  manifesto é **erro** (`money_type_mismatch`), nunca conversão silenciosa.
- `version < 48` → `Money::from_units_double(Value::FLOAT)`.
- `version == 1047` (dev) → INT para os caminhos em `money_dev_mixed` e
  `from_units_double` para o resto; fora do build dev, recusa.

**Migração (v47 → v48).** Na carga de `version < 48`, cada folha do manifesto é
convertida **uma vez**:

```
ticks = llround(unidades * kMoneyScale)      // half-away-from-zero
```

com guarda: se `|valor| > kMoneyMax / kMoneyScale` antes da multiplicação, o save
é recusado (não se inventa valor saturado). A conversão roda na mesma passada do
load e o número de folhas convertidas vai para o log de diagnóstico (não para o
save).

**Resíduo da migração (extra a).** A conversão é por conta, e contas abaixo de 1
tick existem: no save v47 de 30 d há **9 de 27** `group.cash` não-zero abaixo de
1 tick (mínimo `3,5527e-15`) e **29 de 197** `distributable` idem (mínimo
`2,8091e-10`). Política:

1. Cada conta é arredondada isoladamente (`llround`); conta < 0,5 tick vira 0.
2. **Uma** entrada de ajuste declarada na migração credita/debita o Tesouro pela
   diferença entre `llround(money_total_v47 × 1e4)` e a soma dos ticks migrados,
   de modo que `money_total_v48 == llround(money_total_v47 × 1e4)` **exatamente**
   (não "≤ N ticks"). O Tesouro aceita negativo (conta assinada, §4.2.1) e há
   precedente do mesmo caminho: o `absorb_public_cash` da migração v43
   (`sim_core.cpp:498-513`).
3. O ajuste é registrado no log de migração e no `status`
   (`migration_residual_ticks`), nunca no save como evento de jogo. Teto formal:
   0,5 tick × nº de contas de `money_total`; medido nesse save, os 9 `group.cash`
   sub-tick implicam `|ajuste| < 9 ticks` (0,0009 unidade) só nesse campo.
4. As folhas que **não** entram em `money_total` (`distributable`,
   `credit_reopen_*`, `b2b_spend_day`, obrigações) não têm identidade global a
   preservar: cada uma perde < 0,5 tick, declarado por conta (são pagamentos
   futuros, não dinheiro de hoje). Nelas nada é compensado.

Escrita: sempre inteiro cru (`Value::INT`), sem separador decimal — o
serializador do save já trata inteiro e inteiro fora de `int64` é erro declarado
(`save_value.cpp:365-386`, `save_value.h:98,188`). Nada de `money_scale` por
folha.

### 5.3 Manifesto `money_paths.json`

Lista **fechada** dos caminhos monetários do save (mesmo vocabulário do
`block_contract`), versionada junto com o código. Cada caminho leva `role` —
`cash` (entra em `money_total`), `signed` (caixa assinado, entra), `limit`
(contador de dotação), `obligation`, `accumulator`, `carry` (sub-ticks, **não**
escalado por `kMoneyScale`), `memo` (dinheiro sem identidade global) e `bool` —
ver §4.2.1:

```json
{
  "scale": 10000,
  "version": 1,
  "paths": [
    {"path": "banks.banks.*.cash", "role": "cash"},
    {"path": "banks.banks.*.deposits", "role": "cash"},
    {"path": "banks.banks.*.loans", "role": "cash"},
    {"path": "banks.banks.*.capital", "role": "cash"},
    {"path": "banks.banks.*.arrears", "role": "cash"},
    {"path": "groups[*].cash", "role": "cash"},
    {"path": "groups[*].bank_deposit", "role": "cash"},
    {"path": "groups[*].debt", "role": "obligation"},
    {"path": "groups[*].credit_arrears", "role": "obligation"},
    {"path": "groups[*].distributable", "role": "memo"},
    {"path": "groups[*].revenue_total", "role": "accumulator"},
    {"path": "groups[*].debt_claims[*].principal", "role": "obligation"},
    {"path": "groups[*].debt_claims[*].interest_carry", "role": "carry"},
    {"path": "cities[*].firm_cash", "role": "cash"},
    {"path": "cities[*].service_cash", "role": "cash"},
    {"path": "cities[*].private_cash", "role": "cash"},
    {"path": "cities[*].firm_debt", "role": "obligation"},
    {"path": "cities[*].firm_credit_arrears", "role": "obligation"},
    {"path": "cities[*].government_budget", "role": "cash|limit"},
    {"path": "city_gov[*].cash", "role": "cash|limit"},
    {"path": "treasury.nation_treasury.*", "role": "signed"},
    {"path": "world.foreign_cash", "role": "signed"},
    {"path": "fx.currencies.*.reserves", "role": "cash"},
    {"path": "fx.currencies.*.funded", "role": "bool"},
    {"path": "buildings[*].revenue", "role": "accumulator"},
    {"path": "buildings[*].profit", "role": "accumulator"},
    {"path": "buildings[*].opex", "role": "accumulator"},
    {"path": "cities[*].pop.savings", "role": "cash"},
    "..."
  ]
}
```

O manifesto é a **fonte única** de três coisas: migração de save, checagem de
tipo no contrato de bloco e auditoria de completa (grep de campo monetário fora
do manifesto reprova). `role` também decide as regras de §4.2.1: só `signed` e
`cash` entram em `money_total` (e só `signed` pode negativar), só `carry` guarda
sub-tick, `limit` não tem resíduo, `accumulator` pode saturar e `memo`/`bool`
não são dinheiro de ledger. `carry` é lido/gravado como inteiro **em sub-ticks
1e-9** — a migração **não** multiplica por `kMoneyScale` (não existe carry no
v47; a primeira versão nasce em 0).

### 5.4 Testes de save

- `save_roundtrip` (C++): grava v48, lê, grava de novo → **bytes idênticos** e
  todos os ticks iguais — incluindo `debt_claims[*].interest_carry ≠ 0`.
- `save_v47_migration`: fixture `tests/fixtures/save/money_v47_sample.json`
  (save real recortado, gerado a partir do HEAD antes da migração): carregar →
  todos os ticks iguais a `llround(valor × 10000)`; `money_total` **igual** a
  `llround(money_total_v47 × 1e4)` (o ajuste do Tesouro fecha a identidade);
  carregar de novo o v48 resultante é idempotente.
- `save_mixed_refused` (novo, C3): (i) um save `version = 1047` é recusado por
  build de release; (ii) um save `version = 48` com FLOAT numa folha do
  manifesto é recusado com `money_type_mismatch` — nunca convertido.
- `tools/economy_integration_test.gd` e `population_demo_test.gd`: chaves
  monetárias passam a inteiro; **nenhuma chave nova** além de `money_scale`,
  `money_paths_version` e `migration_residual_ticks` (status).

---

## 6. Riscos e armadilhas

1. **Frações minúsculas hoje.** `1e-12` em `bank_credit.cpp:69-71` (ordenação
   de taxa) é razão — fica. Os limiares de **valor** (`interest <= 1e-12`,
   `unpaid > 1e-12`, `money.residual()`) desaparecem. Onde o limiar mascarava
   erro de `double`, o inteiro expõe o bug — é o objetivo, mas esperar falhas no
   primeiro dia.
2. **Caixa negativo.** Hoje `std::max(0.0, x)` esconde. Em `Money`, negativo é
   violação **para as contas de caixa**: piso explícito + assert + log; nunca
   clamp silencioso. Duas contas são **assinadas por desenho** — `ws.foreign_cash`
   (posição do exterior, hoje `-928.122.843,62` no gate 90 d) e
   `nation_treasury[nação]` (dívida do Estado, D-138). Lista fechada em §4.2.1;
   qualquer outra negativação é bug, não "dívida".
3. **Tolerâncias que viram zero.** `book_tolerance` e `bc_tolerance` param de
   existir (ou viram `0` ticks). Dias que hoje "passam raspando" passam a
   reprovar — a folga atual é pequena: no gate 90 d o residual é −0,505 tick
   (0,0065 unidade de tolerância) e o 365 d fecha em −0,029 tick. Prever uma
   rodada de saneamento antes da Etapa E.
4. **`double` escondido em razão.** `drift`, `drift_pct`, `cash_residual` como
   *métrica*, `net_worth_per_capita`, PIB: continuam `double` (razão/índice).
   Só o **numerador monetário** vira `int`. Não converter a métrica.
5. **Câmbio sem inventário.** Converter entre moedas sem reserva por par cria
   moeda. **Correção E1 (C6):** não há call site hoje (`fx.reserves` e `funded`
   são 0/false nas 135 moedas do save v47), então a mecânica é **nova** e tem PR
   próprio **depois** do B5 (§3.4). Até lá nenhum caminho converte moeda, e
   `fx_residual`/`fx_carry` não entram no save nem no aceite do B5.
6. **`2^53` na borda.** Ticks acima de 2^53 perdem exatidão em qualquer ponte
   `float` (Godot `float()`, JSON mal tipado, planilha), e o **roundtrip** por
   unidades perde exatidão já acima de ~4,5e15 (medido: 7,5% de falhas em
   [4e15,5e15] e 20,6% em [8e15,9e15]). A guarda de §2.3, a proibição de
   roundtrip de §2.4 e o teste de borda de §4.4 cobrem; o save em si (inteiro
   cru) não perde. Na multiplicação de câmbio, 2^53 é atingido com folga pequena
   (94,6% para SGD/BIF) — daí o caminho de 128 bits obrigatório (§3.4).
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
5. **Save:** round-trip v48 byte-idêntico (com `interest_carry ≠ 0`); migração
   v47 documentada e testada com `money_total_v48 == llround(money_total_v47 ×
   1e4)` **exato**; `money_scale` e `money_paths_version` presentes e validados;
   `save_mixed_refused` (1047 recusado por release; FLOAT em folha do manifesto
   recusado); nenhuma chave de save nova além de `money_scale` e
   `money_paths_version`. `fx_residual` **não** entra (é mecânica nova, fora do
   B5 — §3.4).
6. **Dia 1 do gate com `foreign_cash` assinado:** o gate 90 d roda do dia 1 ao 90
   sem violação de "caixa negativo", com as duas contas assinadas de §4.2.1 e
   `check_nonneg` por conta nas demais.
7. **Documentação:** `GAME_STATE.md` atualizado (seção de economia + decisão da
   leva) e `docs/economy/blocks/README.md` §7 com o aceite medido.
8. **Revisão:** `qa-docs` revisa contrato e dados; `gerente-qualidade` veta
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

`economy_long_run_test.gd` é lento: só no fecho da leva (§7).
`economy_panel_test.gd` continua falhando por BOM pré-existente em
`core/ui/city_economy_panel.gd` — não entra no aceite desta leva.

---

## 9. Emenda E1 — decisões da revisão R6 (C1–C12 + extras)

Revisão de origem: `qa-docs`, `G:/opengs_tmp/r6/money_int64_review.md` (veredito:
B5 não liberado antes de C1–C5). Cada linha tem **uma** decisão, onde ela vive no
corpo e a evidência medida. Os arquivos em `G:/opengs_tmp/r6/` são saída de sonda
(temporária por política do projeto): o que os torna auditáveis é a sonda que os
gera, não o arquivo.

| # | Achado | Decisão E1 | Onde | Evidência |
|---|---|---|---|---|
| **C1** | `foreign_cash` negativo (`-928.122.843,62`) contradiz "negativo = violação" | "Caixa negativo é violação" vale **só para contas de caixa**. Lista fechada de **contas assinadas**: `ws.foreign_cash` e `nation_treasury[nação]`. Todas as outras ganham `check_nonneg` por conta no B5 (inclusive `plant.cash`, `company.cash`, `deposit_insurance.fund`, `construction_projects[].reserved`, `city_gov.projects[].reserved`) | §4.2.1, §6.2, §7.6 | `capcred2_gate90.json` → `balance.world.external_cash`; `balance.cpp:219-221`; `treasury.cpp:246-247,327-329` |
| **C2** | carry de juros sem campo e sem save | Campo **`BankLoan.interest_carry`** por claim (devedor, credor), **inteiro em sub-ticks 1e-9**, gravado como INT em `write_bank_claims`/`load_bank_claims`. `MoneyCarry` (`double`) de `money.h` é substituído. Teto: `0 ≤ carry < 1e9` sub-ticks por ser resto de divisão (prova telescópica: `exato − cobrado = carry < 1 tick` sempre). Fechamento/merge descartam a fração (declarado, não é dinheiro). Juro de depósito não existe hoje → campo só no PR que criar o call site | §3.1, §3.6, §5.4 | `bank_period.cpp:349-361,653-656`; `save_state.cpp:44-101`; `money.h:301-325` |
| **C3** | save v48 "misto" (blocos trocam de tipo na mesma versão) | **Um único bump v48 no fim da leva**. Durante a leva `kSaveVersion` fica 47 e saves de build intermediário são **dev-only** com `version = 1047` + `money_dev_mixed` (recusados por release pela regra de `version > kSaveVersion`). Leitura por **um** helper `money_from_save(v, version)`; FLOAT em folha do manifesto no v48+ é erro `money_type_mismatch` | §5.1, §5.2, §5.4, §7.5 | `sim_constants.h:180`; `save_state.cpp:1252`; `save_value.cpp:205-233` |
| **C4** | `government_budget`/`CityGov.cash` são **limite**, não caixa (flag ON) | Tabela por flag e por papel: **caixa** no OFF (entra em `money_total`), **limite** no ON (fora). Limite **não carrega resíduo e não tem carry**: recalculado do zero todo mês de `max(0, saldo do Tesouro) × share`, rateio por peso com a **última região levando o resto exato**; gasto debita o Tesouro pelo mesmo valor. `role` no manifesto decide | §4.2, §4.2.1, §5.3 | `sim_core.cpp:683-686` (ON), `696` (OFF); `blocks/money/city_gov.cpp:629-643`; `treasury.cpp:118-171,246-250` |
| **C5** | acumuladores de vida **são** serializados; a doc dizia que não | Viram `Money` no bloco dono e entram no manifesto como `role: "accumulator"`; saturação declarada e inalcançável (~1.800 anos para o maior). O grep de CI deixa de reprovar o próprio save | §2.3, §4.2.1, §5.3 | `save_state.cpp:790-871`; `save/finance.cpp:288`; `save/city.cpp:235-239`; `save/region.cpp:38-40`; `save/power.cpp:52` |
| **C6** | câmbio S.3.4 sem call site e com unidade trocada | Mecânica **nova, fora do B5** (PR próprio depois da leva). Conservação **por moeda**; `fx_carry[par][moeda_saída]` inteiro; reconciliação nunca entre moedas. `fx_residual` sai do aceite do B5 | §3.4, §3.6, §7.5, §6.5 | `exchange.cpp:655-730,965`; `central_bank.cpp:436`; save v47: 135 moedas com `reserves = 0`, `funded = false` |
| **C7** | margem real do roundtrip é ~4,5e15, não 2^53 | **Proibido roundtrip** como caminho de cálculo: ticks são a verdade, unidades só display. `kMoneyTicksSanity` protege a ponte de display | §2.4, §6.6 | medido por `qa-docs`: 7,5% de falhas em [4e15,5e15], 20,6% em [8e15,9e15] |
| **C8** | multiplicação de câmbio pode chegar a 94,6% de 2^53 | **Caminho de 128 bits obrigatório**: taxa em micro inteiros (`llround(taxa × 1e6)`), produto em `__int128`; `double` só enquanto `M0 × razão ≤ 0,5 × 2^53`; taxa não quantizável é **rejeitada** com `money_fx_range` | §3.4, §6.6 | save v47: SGD/BIF = 1,814537/0,013894 = 130,599 → `8,521e15` ticks = 94,6% de 2^53 (int64: folga 1.080×) |
| **C9** | `money.writes.json` tem 47 entradas, não "45 folhas" | Corrigido: **47 entradas no `allow`**, 5 fases, das quais **22 são valores monetários** | §4.2 | `gdextension/tests/fixtures/blocks/contracts/money.writes.json` |
| **C10** | menores valores medidos não são os citados | Tabela de §2.2 refeita com o save v47 de 30 d: `wage` 0,0109873, folha 0,092047, `group.cash` mínimo 3,5527e-15, `distributable` 2,8091e-10 | §2.2 | `G:/opengs_tmp/r6/rt_split_save.json.day30` (861 prédios, 199 grupos) |
| **C11** | `b2_sb.json` não existe | Removido do documento; toda referência aponta para arquivo reproduzível (probe de 365 d, gate 90 d, save v47) | §2.2 | busca no repo e em `G:/opengs_tmp`: nenhum `b2_sb.json` |
| **C12** | `phase_invariants` não está em `sim_core.cpp:1758` | Referência corrigida para a função em `1760` e as checagens em ~1944–2278 | §2.3 | `sim_core.cpp:1760`, `1944`, `2202-2278` |
| **extra a** | 9 estoques < 1 tick na migração | Cada conta arredonda isolada; **uma** entrada de ajuste no Tesouro faz `money_total_v48 == llround(money_total_v47 × 1e4)` **exato**; ajuste vai para log/status, não para o save; folhas fora de `money_total` só perdem < 0,5 tick declarado | §5.2 | save v47: 9 de 27 `group.cash` e 29 de 197 `distributable` abaixo de 1 tick |
| **extra b** | guarda de câmbio | Ver C8 (§3.4) | §3.4 | idem C8 |
| **extra c** | roundtrip exato só < 4,5e15 | Regra = **nunca** roundtrip; ticks são a verdade, unidades só para display | §2.4 | idem C7 |
| **extra d** | referências erradas | `b2_sb.json` inexistente e "45 folhas" corrigidos; contagem nova com a decomposição dos 47 caminhos | §2.2, §4.2 | idem C9/C11 |
| **extra e** | residual do gate é −0,505 tick, não 0,1 | Corrigido em §1.1 e §6.3, com `financial_sum` e `receivables − payables` medidos e a ressalva de que ruído de `double` não prova fluxo sub-tick | §1.1, §6.3 | `capcred2_gate90.json` → `balance.invariant` |

### 9.1 Estado do veredito depois da emenda

- **C1–C5: fechados nesta doc** (decisão escrita, com arquivo:linha e medida). O
  B5 continua condicionado a três coisas de **código/teste**, não de desenho:
  1. dia 1 do gate com `foreign_cash` assinado (§7.6);
  2. save/load com `interest_carry ≠ 0` provando o mesmo juro do run contínuo
     (§3.1, §5.4);
  3. `save_mixed_refused`: 1047 recusado por release e FLOAT em folha do
     manifesto recusado (§5.4).
- **C6–C8: decididos**, mas a implementação de câmbio fica **fora do B5**
  (§3.4). Se o dono quiser câmbio de pagamento antes do fecho da leva, é PR
  separado com inventário/reserva por moeda — não entra no v48.
- **C9–C12 e extras (a)–(e): fechados** na doc.

### 9.2 Decisões que mudam o andaime já commitado (`6093e806`)

1. **`MoneyCarry` passa a inteiro** (§3.1). O `double` atual em `money.h:301-325`
   fica sem uso e é substituído no B5. Sem essa troca, o carry é o único estado
   monetário dependente de FP e a promessa de determinismo de §1.2 não se
   cumpre.
2. **`money_paths.json` ganha `role` e `version`** (§5.3) e nasce com as listas
   de §4.2.1 — é o artefato que destrava a Etapa B.
3. **`money_from_save` / `money_to_save`** (§5.2) são pré-requisito do B5, não
   da Etapa D: sem o ponto único de leitura, a migração de bloco a bloco
   reintroduz o erro de 10.000× que C3 descreve.

### 9.3 O que esta emenda **não** decide

- Formatação de ticks no HUD e i18n (dono: `ui-ux-designer`).
- Preço, taxa, paridade e `conversion_price` continuam `double` (§1.4).
- Calendário de execução da leva (dono: `gerente-simulacao`).
- Se o *carry* deve virar pagamento no fechamento do claim em vez de ser
  descartado: hoje **descartar** é a decisão (é juro nunca cobrado, não é
  dinheiro); mudar isso exige evento novo e teste de conservação.
