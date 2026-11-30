# R3 — Setor Externo: plano de implementação (rev3)

> **Base do mundo:** `main` `e96d7442` (merge do R2: bancos no default).
> **Worktree:** `G:/projetos/opengs-wt-r3`, branch `rework/r3-externo`,
> rev2 escrita sobre `f4748a98` (rev1). **Spec:** `REWORK_spec_mestre.md` §1.3,
> §1.6, §3, §8 e §12 (R3 = "maior fase, sub-faseada"). **Constrói EM CIMA de:**
> `docs/economy/rework/R1.md` (caixa único + sub-saldos, Tesouro + orçamento
> regional, empresas com caixa próprio), `docs/economy/rework/R2.md` e
> `R2_plano.md` (capital, depósitos de funding com claim, saque atômico,
> dividendo, resolução).
> **QA aplicado:** `G:/opengs_tmp/qa_r3plano.md` (t213, 28/11/2026): 3 críticos,
> 5 graves (o veredito do QA diz "4", mas a tabela e o pedido listam também o
> baseline encadeado), 2 moderados, 2 menores; e o re-QA focado (t215,
> `qa_r3plano.md` §rev2): C1/C3 **parciais** pela linha 7 (defesa) e C2 resolvido
> com redação a ajustar. Esta rev3 é **só documento** — nenhuma linha de código
> de jogo, nenhum número de mundo muda nesta entrega.
> **Decisões do dono já fechadas (não rediscutidas):** o fantasma do setor
> externo morre — comércio país↔país real; preço mundial **emergente** (não
> tabela); balanço de pagamentos por país; `transport_cash` morre e o frete vai a
> quem transporta (integra com frota/R8); tarifas são fase política (o R3 deixa
> o gancho); trânsito terrestre/águas internacionais já anotados no spec
> (política); mercados regional → nacional (fricção/arbitragem) → mundo.

### rev2 — o que o QA t213 mudou

| # | rev1 dizia | rev2 passa a dizer |
| --- | --- | --- |
| C1 | `M = ΣS + ΣT + bank.cash + X + transport_cash` | `M` termo a termo = `money_total()` real: famílias (63,2% medido), firmas, Tesouro, grupos, bancos, seguro, obras, energia, transporte, RoW; `government_budget`/`city_gov.cash` são **limite** (R1b), não dinheiro |
| C2 | gate 3: "ΣS conserva" | gate no ledger consolidado: `ΔM = 0` **e** identidade de claim do R2b1 (`Δclaim = ΔD_f = Δbank.cash = −x`); `ΣS` ingênuo é aposentado |
| C3 | BoP sem contraparte | conta **RESTO DO MUNDO** explícita (`X = foreign_cash`, com teto); renda de 12,5 M/dia e residuais têm débito em `X`; `Σ(CA+KA+ΔR) + ΔX = 0` fecha; reservas/ouro descritos como o código faz (dois estoques) |
| G1 | "liquidação idêntica" | um caminho só, 3 bolsos de origem documentados (sub-saldo+claim, limite público/Tesouro, poupança das famílias), `essential` = comida; truncamento gateado |
| G2 | teto `cap/posição` | teto de **fluxo** (share de `M_exX`) + teto de **estoque** (múltiplo de `M_exX`) com corte progressivo; piso das famílias pobres nunca cortado; Tesouro cobre o piso quando o teto prende |
| G3 | frete → `firm_receive`, custo público | frete ao **dono** (serviço), custo e receita no **mesmo lado**; dono provisório = bolso público que já paga a frota; R8 move os dois juntos; rateio só com o custo junto |
| G4 | sem métricas de estabilidade | gates de churn do matching, `min_txns`/CIF sem tarifa/MA30 do preço mundial, ponte do `gross_ema`, amplitude anual do câmbio |
| G5 | só R3.0 com sha | tabela de baselines **encadeada** por sub-fase (10/90/365), sem "R3b adiantado" |
| M1/M2 | inventário incompleto | `transport_cash` em 4 sítios + save/status; fantasma com 6 sítios que pagam e 5 que recebem; 849 cidades (não 819); fontes com `edition`/`year` e mapa HS6→bem no R3.0 |

### rev3 — o que o re-QA t215 fechou (só documento)

| # | rev2 deixava | rev3 passa a dizer |
| --- | --- | --- |
| C1/C3 (linha 7) | BC vende reserva, `ΔR=+r`, `ΔX=0`, `ΔM=−r` e `M` "antes == depois" | linha 7 completa (§3.2 e §3.2.1): o **comprador é o residente** (`KA_priv=−r`, estoque novo `fx_private` fora de `M`); `ΔX=0` **explicado** (a reserva é crédito **sobre** o RoW; vendê-la a residente só troca o detentor e não muda a posição líquida externa); `Σ(CA+KA+ΔR)+ΔX=0` e o gate `ΔM == emission_today` fecham no papel **em dia de intervenção**; o R3e registra `fx_private` e a emissão do `gold_convert` (flag `rework.external.bop`) |
| C2 (redação) | `Δprivate = +x − x = 0` podia ser lido como saque isolado | é o **par saque+pagamento**; o saque isolado é `+x`; `withdraw_group` (`deposit.cpp:147-167`) entra em `Σ claims` com `ΔGru = +x` |
| G5 (baselines) | `<sha 10/90/365>` prometido em **toda** sub-fase e o texto restringindo depois | tabela com **10/90/365 em todo combo** (o encaixe bit a bit exige o mesmo horizonte dos dois lados); o texto aponta a tabela como fonte única e não restringe mais linha nenhuma |
| M (9,6 bi) | "o R3.0 reconcilia" | origem/**edição** do 9,6 bi/ano é **entregável do R3.0**; `specs/REWORK_spec_mestre.md` não existe no worktree nem no repo principal → sem origem localizada, o 9,6 bi é `no_data` e **não** entra em gate |

---

## 0. O que esta fase entrega (e o que não entrega)

Entrega: (1) o fantasma deixa de ser contraparte de comércio; (2) troca real
país↔país para bens e serviços; (3) preço mundial medido das transações
executadas; (4) balança de pagamentos por país, auditável contra o ledger e
fechando contra a conta RESTO DO MUNDO; (5) frete pago ao dono da frota e fim
do `transport_cash`; (6) camada nacional como unidade de apuração e prioridade
de atendimento; (7) instrumentação que separa, por fonte, o vazamento do
fantasma e publica o mapa de bolsos de `M`.

Não entrega (fica para as fases nomeadas): tarifas como política (§11),
arbitragem por preço e piso = custo variável (R4), frota como empresa com caixa
próprio e parâmetros reais por modal (R8), blocos/acordos de passagem e
trânsito terrestre (diplomacia), mercado de câmbio de portfólio, títulos
externos além do que a C6 já tem.

---

## 1. Inventário do que existe hoje (medido)

### 1.1 O fantasma: quem é, onde compra, onde vende, quem liquida

`foreign_cash` é **um único escalar global** (`gdextension/src/sim/world_state.h:718`),
sem orçamento, sem dono e sem limite: pode ficar negativo para sempre
(`sim_core.cpp:1495`, comentário "pode ficar negativo por design"). Ele entra no
`money_total()` (`sim_core.cpp:549-599`, termo `ws_.foreign_cash`) e no balanço
como "Exterior" (`balance.cpp:209-211`; C1 §3 declara `decomposed: false`).

**Onde o fantasma PAGA (debita `foreign_cash`):**

| Fluxo | Código | Regra do dia |
| --- | --- | --- |
| Renda externa de subsistência das famílias | `consumption.cpp:105-109` (soma) → `:736` (`foreign_cash -=`) | `pop × 0,012 × min(índice de PIB PPP, 1)` (`sim_constants.h:529-530`) |
| Exportação de bens com `external_demand` declarada | `production.cpp:505-535`, redução em `:545` | teto = reserva ÷ 25 anos (piso 1 t/d) para minerais; base × aptidão para soja/algodão/madeira; **só bens que não são insumo de nenhum prédio ativo** (`production.cpp:472-508`) |
| Exportação de serviços | `services.cpp:16-53`, `:460-471` | `supply × export_share × external_income_index`, preço × `competitiveness × (1 − tarifa)` (`services.cpp:421-426`) |
| Capital estrangeiro de banco | `bank.cpp:931-936` | papel `foreign` do `banks.json` (C4/R2) |
| Título externo da C6 | `bank_crisis.cpp:138-139` | resgate de dívida com o setor externo |
| Liquidação de crise (o fantasma compra o lote) | `crisis.cpp:1227-1231` | `ws.foreign_cash -= value` **inteiro**, sem truncar (o rev1 omitia este sítio) |

**Onde o fantasma RECEBE (credita `foreign_cash`):**

| Fluxo | Código | Observação |
| --- | --- | --- |
| Dividendo de banco estrangeiro | `bank.cpp:1057-1061`, `:1093-1097` | saída de `bank.cash` |
| Remessa da resolução bancária | `bank_crisis.cpp:1880` | |
| Carteira externa da bolsa | `stock.cpp:626` | |
| Combustível importado do setor elétrico | `power/retail.cpp:209-221` | o rev1 omitia; `fuel_paid × (1 − local_share)` |
| Conversão de ouro (padrão-ouro/Bretton Woods) | `exchange.cpp:947-952` | `state.reserves -= value_anchor` **e** `reserve_gold_tonnes += qty`; `foreign_cash += local` (emissão local contra a reserva gasta) |

São **6 sítios que pagam e 5 que recebem** (o rev1 listava 5 e 4). Quem
liquida: ninguém — o pagamento é um débito no escalar, sem comprador com caixa,
orçamento, país ou pedido. É o "vazamento" do spec §1.6.

### 1.2 `transport_cash` — puro sorvedouro

Dois créditos e **nenhum débito** em todo o núcleo:

- frete implícito da comida da região (`region.cpp:325-334`: `paid_food − firm_share` → `transport_cash`);
- penalidade de acesso do armazém (`storage.cpp:640-660`; sob R1b o débito do `government_budget` é limite e o `treasury::reconcile` debita o Tesouro, então o crédito é **financiado**, não criado).

O saldo só cresce; é lido como caixa de firmas no balanço
(`balance.cpp:193`), como caixa de setor em `bank_crisis.cpp:425` e
`central_bank.cpp:183`, e entra em `money_total` (`sim_core.cpp:550`), no
snapshot (`:680`), no restore (`:1471`), no `check_global` (`:1812`) e no
save/load (`save_state.cpp:415`, `:960`). **Todos** esses sítios entram no
refactor do R3b, com gate `ΔM = 0` no dia da migração.

### 1.3 "Preço mundial" hoje: não existe

1. O preço nasce **na cidade** (`prices.cpp:181-225`): piso =
   `max(custo unitário, preço-base do catálogo)`, markup 8%→220%
   (`sim_constants.h:752-755`), convergência 20%/dia (`kPriceSmoothing`), e —
   quando houve importação no dia — o alvo é limitado pelo **CIF do dia**
   (`prices.cpp:211-214`).
2. A oferta internacional é o preço local do vendedor ajustado por
   `competitiveness(nation) = taxa/base` no float (`fx.cpp:80-98`) mais frete e
   tarifa, convertida pela taxa do comprador (`trade.cpp:1382-1395`).
3. O comprador só olha **12 vizinhos** (`trade_neighbors`) + as **8 ofertas mais
   baratas do globo** (`trade_external`, `world_state.h:636-637`), teto de
   512 embarques/dia (`sim_constants.h:848`).
4. O fantasma paga o preço **local** do exportador, sem deságio, sem frete e sem
   limite de quantidade além do teto `external_demand`.

Existe uma *lista de ofertas* emergente, mas **nenhum índice de preço mundial,
nenhuma agregação por país e nenhuma contraparte com caixa**.

### 1.4 Liquidação hoje: **não** é idêntica entre comida e bens

O rev1 dizia "idêntica"; o código não é:

| Aspecto | Comida (`trade.cpp:921-949`) | Bens (`trade.cpp:1479-1514`) |
| --- | --- | --- |
| Capacidade | `trade_firm_room(abroad, want)` = sub-saldo + claim (`:872`) | `trade_firm_room(abroad)` = sub-saldo + claim (`:1481`) |
| Poupança das famílias | **sim**: `savings_share` → `charge_households` (`:940-942`) | **não**: quantidade limitada por `firm_share + gov_share` |
| Governo | `gov_share` até o orçamento (`:923`, `:937`) | `gov_share` até o orçamento (`:1482-1484`) |
| Truncamento | `charge_households` corta no disponível e rateia por quintil (`strata.cpp:522-558`) | sem poupança, sem truncamento |
| Frete | `buyer.service_receive(freight)` (`:944`) — o comprador paga a si mesmo | idem (`:1500`) |
| Tarifa | `buyer.government_budget +=` (`:948`) — **limite**, não caixa | idem (`:1502`) |

Consequências: (a) o frete não vai para quem transporta; (b) a importação
cross-border **não toca `foreign_cash`** (o dinheiro vai para uma firma real);
(c) a tarifa existe como gancho (`fx.cpp:109-159`, `SetTariff` em
`commands.cpp:30`) mas **não há dado carregado**: todas as tarifas são 0 hoje;
(d) o truncamento de `charge_households` é conservativo (o resíduo sai do maior
estrato, `strata.cpp:547-557`), mas precisa de gate próprio porque a soma dos
quintis tem de ser o escalar **ao centavo**.

### 1.5 Frota e frete (o que existe para ancorar o R8)

- Frota é **por nação** (`ws_.fleets`, `logistics.cpp:202-257`), sem caixa e sem
  dono econômico; reposição e combustível pagos pelo **orçamento público** da
  cidade-sede (`logistics.cpp:380-469`, `:600-651`).
- Capacidade consumida é a do **país vendedor** (`trade.cpp:900-919` e
  `:1456-1477`) — quem carrega é o vendedor.
- Frete unitário = `distância × (tarifa + combustível/t·km × preço do combustível
  + uso da frota/t·km)` (`freight.cpp:130-135`); comida paga só a tarifa
  (`freight.cpp:137-143`). Caminhão 0,10 + 0,00004 t/t·km; navio 0,02 + 0,000003;
  avião 0,80 + 0,0002 (`freight.cpp:47-55`).
- Spec §8 (R8) muda isso: frota no inventário da região, dono privado local,
  frete ao dono, parâmetros reais por modal, migração da frota nacional
  dividida por população.
- **Custo e receita hoje estão em lados opostos:** o custo da frota é público
  (orçamento da cidade-sede) e a receita do frete vai ao `service_cash` do
  **comprador** (`trade.cpp:944`/`:1500`). Qualquer rateio da receita a regiões
  privadas sem mover o custo é **subsídio Estado→privado** (QA G3).

### 1.6 Câmbio e o BoP embrionário

`exchange::tick` calcula, por **moeda**, `exports[index] − imports[index]` a
partir de `city.export_value`/`city.import_value` (`exchange.cpp:582-603`) e usa
uma EMA de 30 dias (`kFxBalanceEmaDays`, `sim_constants.h:719`) como pressão do
flutuante: passo de 0,05%/dia (`kFxDailyStep`), `tanh` normalizado por
`gross_ema × 0,10`, preso a ±10% do base (`kFxBandLow/High`,
`sim_constants.h:716-720`; `floating_step`, `exchange.cpp:38-47`). Fixo/banda
defendem com reservas de verdade (`exchange.cpp:626-693`, `defence_share` 0,5).
As reservas nascem de **regra declarada** (`seed_reserves_from_imports`,
`exchange.cpp:774-804`) — não há série real de reservas no repositório.

**Reservas e ouro são dois estoques, não um:** `FxState.reserves[c]` é um saldo
em unidades da âncora (defesa da banda, `:641-687`); `reserve_gold_tonnes[c]` é
o ouro físico no cofre, valorizado ao preço do dia. `gold_trade`
(`exchange.cpp:842-888`) move ouro entre o cofre e o mercado local pagando/
recebendo pelo `government_budget` (firmas do outro lado); `gold_convert`
(`:891-966`, só padrão-ouro/Bretton Woods) **rebaixa** reservas em âncora e
**lança** o ouro à parte, emitindo moeda local para `foreign_cash`. O rev1 dizia
que `FxState.reserves` incluía ouro — **não inclui**. A defesa cambial usa só
`state.reserves` e **não financia o CA**: ela financia o **buraco** do CA (é conta
financeira), e destrói/cria moeda local (`destroy_local_money`/`create_local_money`,
`:100-210`) debitando/creditando o caixa privado pro rata. Isso é proto-BoP **sem
contrapartida contábil**: não fecha, não separa renda de bens, e mistura
exportação ao fantasma com exportação real na mesma soma. O comprador da reserva
**não é registrado**: não existe `fx_private` (ativo externo de residente) e
`foreign_cash` **não se move** na defesa (`:641-651`), então a conta `KA` não tem
a perna que fecha a identidade e o mundo soma `+r` no dia de intervenção. O
§3.2.1 escreve a linha 7 correta; o R3e registra o comprador com `fx_private`
(fora de `M`, flag `rework.external.bop`).

### 1.7 Números medidos (base `e96d7442`, 28/11/2026)

Sondas (`G:/opengs_tmp/r3/`), lock `G:/opengs_tmp/opengs_godot_test.lock` livre:

| Medida | 10 d | 30 d |
| --- | --- | --- |
| `foreign_cash` (posição do fantasma) | **−193.501.591,38** | **−583.479.972,47** |
| `money_total` | 6.523.821.748,66 | 6.528.328.518,82 |
| Fantasma ÷ dinheiro | **2,96%** | **8,94%** |
| Vazamento médio/dia | **−19,35 M** | **−19,45 M** (linear, nunca volta) |
| Comida abaixo do portão | 113/179 (mediana 0,9249) | 108/179 (mediana 0,9555) |
| `trajectory_sha256` | `362e6135…` (**= baseline 10 d do R2**) | `d87e5256…` |

**Decomposição de `M` medida no dia 10 (probe10, `r1_diag`/`balance`):**

| Bolso | Valor (XGS) | % de `M` | Onde |
| --- | ---: | ---: | --- |
| Famílias (`pop.savings` + rendas pendentes + `region.cash`) | **4.123.823.821,35** | **63,2%** | `balance.cpp:150-157` |
| Firmas (`firm_sub + service_sub`) | 311.606.331,09 | 4,8% | `sim_types.h:2007-2009` |
| Tesouro (`nation_treasury`) | 2.132.184.117,86 | 32,7% | `treasury.cpp:63-69` |
| Bancos (`bank.cash`) | 11.263.118,50 | 0,17% | `balance.cpp:95-112` |
| Seguro de depósito | 958,57 | ~0 | `sim_core.cpp:586-588` |
| RoW (`foreign_cash`) | **−193.501.591,38** | −3,0% | `balance.cpp:209-211` |
| Obras/grupos/energia/transporte (resíduo medido) | ≈ **+138,4 M** | 2,1% | `construction_projects.reserved` + `city_gov` + grupos + `power_cash` |

O resíduo de ≈138,4 M é medido **por diferença** (`money_total` − os bolsos
acima) e separá-lo termo a termo é o **primeiro item do R3.0**; não se inventa
a divisão. `government_budget` (= 2.017.148.328,40 no dia 10) **não entra em
`M`**: sob R1b é limite do mês, e somá-lo inflaria `M` em 31%.

Decomposição do vazamento (sonda de 30 d no pipeline simples, sem
bootstrap/bancos — `G:/opengs_tmp/r3/probe_external.json`):

- `Σ pop.external_income` = **12.527.207,69/dia**, exatamente igual ao Δ do
  `foreign_cash` dia a dia: nesse pipeline a renda de subsistência é **100%** do
  vazamento e a exportação ao fantasma é ~0 (os bens exportáveis são insumos de
  cadeias ativas → `production.cpp:506` os exclui).
- No mundo default a renda é a mesma fórmula; os **~6,9 M/dia restantes**
  (19,45 − 12,53) são a soma líquida de: exportação de bens/serviços ao fantasma,
  dividendos de banco estrangeiro, capital estrangeiro do `banks.json`,
  liquidação de crise (o fantasma compra), **menos** o combustível importado
  (`retail.cpp:221`), dividendos recebidos, remessa da resolução, carteira da
  bolsa e conversão de ouro. **Estimativa por diferença, declarada**; a separação
  exata por fonte é o primeiro item do R3.0.
- O spec §1.6 fala em **−9,6 bi/ano**; o medido nesta base é **7,1 bi/ano**
  (19,45 M × 365). Os dois números **não são reconciliáveis** com o dado
  disponível: 9,6 bi é estimativa do spec em outra base/período e **não** é
  baseline. O R3.0 publica a série por fonte e reconcilia (ou declara a
  diferença) antes de qualquer gate. **Entregável explícito do R3.0:** localizar
  a **origem e a edição** do 9,6 bi (seção e versão do spec, ou a sonda que o
  gerou) e gravá-la em `external_sources.json`/relatório do R3.0. O arquivo
  `specs/REWORK_spec_mestre.md` **não existe** no worktree nem no repo principal
  (re-QA t215): sem origem localizada, o 9,6 bi vira `no_data` declarado e
  **não** entra em gate.
- `transport_cash` = **0,00** nesse pipeline (sem região/armazém). A magnitude
  no mundo default **não está instrumentada hoje** — também entra no R3.0.

Leitura: o fantasma é **a maior torneira de moeda endógena do jogo** (~19,4 M/dia
≈ 7,1 bi/ano em XGS, contra 6,53 bi de estoque total). Matá-lo de uma vez remove
12,5 M/dia de renda das famílias — é exatamente a ferida do R1a que não se
reabre.

### 1.8 Invariantes que o R3 não pode quebrar

| Invariante | Onde | O que o R3 tem de respeitar |
| --- | --- | --- |
| `firm_sub + service_sub == private_cash` por região | R1a (`sim_types.h:1991-2035`) | todo pagamento externo usa `firm_external_pay`/`service_external_pay` (sub-saldo), nunca o pool |
| `money_total` conservado (+ `Ledger` fecha) | C1/R1b (`balance.cpp`) | novos agregados (frota, BoP) entram no ledger **antes** de contar como dinheiro; `M` é somado termo a termo como em §3 |
| Tesouro é caixa, orçamento regional é limite | R1b | tarifa/royalty que forem ao Estado vão ao `nation_treasury`, via `treasury::`; `government_budget`/`city_gov.cash` **nunca** entram em `M` com a flag ON |
| `Σ claims == Σ D_f`; `M0_gross`, `broad` | R2b1 | frete/BoP não podem usar depósito sem `pay_city_liquid`/`withdraw`; saque atômico reflete em claim/D_f/`bank.cash` |
| alocação de moeda por nação fecha sem residual | R1b (`allocate_money`) | qualquer bolso novo entra na atribuição por moeda |
| `Σ fee/freight/tariff` por dia | R1b/C1 | cada receita tem um pagador e um recebedor no mesmo dia; gate em §3 |

---

## 2. Modelo proposto

### 2.1 Camadas: regional → nacional → mundo

- **Regional** (não muda aqui): o preço se forma na cidade (`prices.cpp`); R4
  mexe no piso/arbitragem.
- **Nacional** (R3a): a nação é a **unidade de apuração** e tem prioridade de
  atendimento. Regra: primeiro o país resolve seus déficits/superávits internos
  (frete interno, sem tarifa); só o **resíduo** (superávit exportável, déficit não
  atendido) vai à camada mundial. "Doméstico primeiro" é **reserva de
  atendimento**, não preferência de preço: o comprador doméstico é servido antes
  do estrangeiro na mesma escada; o preço de referência continua o de mercado.
  Publica `national_balance[nation][product]` (informativo; a arbitragem por
  preço é R4).
- **Mundo** (R3c): matching país↔país (§2.2), preço mundial emergente (§2.3).

### 2.2 Matching país↔país determinístico

Uma passada por (produto, dia), sempre com chaves inteiras ordenadas:

1. **Ofertas** por país: `Σ` dos excedentes das cidades acima da própria
   cobertura (`sellable = stock − need`), ao **preço local do dia ×
   `competitiveness`** (mesma expressão de hoje, `trade.cpp:1382-1383`).
2. **Pedidos** por país: déficit até a cobertura-alvo (`inventory_cover_days`),
   limitado pelo **caixa real** do comprador: `firm_sub + service_sub +
   claim_liquid_total()` (`sim_types.h:1991-1999`, `:2043-2064`), com o teto de
   bem essencial do R1a preservado.
3. **Escada de ofertas** do dia: todas as (oferta, comprador) ordenadas por custo
   entregue = `origem + frete + tarifa(0 até a fase política)`, desempate por
   `(produto, nação vendedora, cidade vendedora, nação compradora, cidade
   compradora)`; o fornecedor de ontem ganha um **bônus de permanência**
   declarado (tie-break, não preço) para não trocar fornecedor todo dia.
   Ordem estável, nunca `unordered_map` (lição S16/A2).
4. **Execução gulosa pagando o pedido**: cada comprador pega a oferta mais barata
   que ainda tenha quantidade e que ele possa pagar; a quantidade é limitada por
   `min(excedente, caixa disponível, capacidade de frota)`.
5. **Capacidade**: a frota do **país transportador** consome a capacidade do dia
   (`route_demand` + `fleet_capacity_scale`), como hoje; o refinamento (frota
   regional com dono) é R8 — o R3 só troca **quem recebe o frete** (§2.5).
6. **Ausência declarada**: sem vendedor alcançável (porto/massa de terra),
   `unserved[nation][product]` é publicado; nada é inventado.

Custo: manter a escada por produto (uma ordenação global por dia) é o mesmo
padrão de custo do `trade_food` atual (que já ordena ofertas do globo por
caloria). Teto de embarques deixa de ser `512/dia` arbitrário e passa a ser
`capacidade de frota real` — que é o que o spec §3 manda (R8 fecha os
parâmetros). **Gate de estabilidade do matching** em §2.9.

### 2.3 Preço mundial emergente — de quê exatamente

> **`world_price[p][d]` = média ponderada por volume dos preços unitários CIF das
> transações internacionais de `p` executadas no dia `d`**, com
> **CIF = FOB + frete** e **tarifa de fora** (a tarifa é cunha de política e
> contaminaria o índice que a informa).

- **Mínimo de transações:** `min_txns[p]` (default declarado **3**) e
  `min_volume_share` do comércio do produto; abaixo disso, o dia é `carried`
  (último valor) com `age_days` publicado — **nunca** interpolar. Sem nenhuma
  transação na janela, `no_data` explícito.
- Publica `p10/p90` (dispersão), `volume_t` (cobertura do índice),
  `coverage = volume_t / volume_total_do_produto`, `sources` (ids das transações)
  e `world_price_ma30` (o que as decisões usam).
- **`world_price_ma30`** = média ponderada por volume dos últimos **30 dias com
  transação**; dias `carried` são mantidos na janela e marcados em
  `carried_days_30d`, mas com peso **0** no cálculo (o MA30 só pondera dias com
  transação); se os 30 dias forem `carried`, `ma30` é `no_data`.
- O índice **não** reescreve preço local (a convergência continua pelo CIF cap
  de `prices.cpp:211-214`, que é o custo de importação **com** a tarifa); o
  índice é informativo no R3 e passa a alimentar as tarifas e a política depois.

### 2.4 Liquidação: **um caminho só**, 3 bolsos de origem

Uma primitiva única `settle_trade(buyer, seller, value, freight, tariff, product,
essential)` chamada pela comida e por todos os bens (o rev1 tinha dois caminhos):

```
1) caixa do comprador: room = trade_firm_room(abroad, value, essential)
   = firm_sub|service_sub + claim_liquid(hoje)              [bolso 1: privado]
   trade_firm_pay(...) -> se faltar, withdraw_city saca o claim
   (claim -= x; deposits_funding -= x; bank.cash -= x; private_cash += x)
2) limite público do mês: gov_share = min(resto, government_budget)
   sob R1b o caixa real é o Tesouro (treasury::reconcile/ spend) [bolso 2: público]
3) se essential (= food_calories(product) > 0): savings_share = resto;
   charge_households(pop, savings_share)  [bolso 3: poupança das famílias]
   se não essential: a quantidade é limitada pelo que os bolsos 1+2 pagam
   (o pedido é parcial; nada de dívida implícita)
```

- `essential` é a **mesma classificação do `food_ratio`** (wheat, rice, maize,
  potato, soy — `food_calories > 0`), como no R1a (`R1.md:371-373`). O caminho é
  um só; o que muda por produto é apenas a **elegibilidade** do bolso 3.
- **Moeda e caixa:** unidade de conta e liquidação = âncora XGS, como hoje:
  `competitiveness` aplica o efeito real do câmbio ao preço do vendedor e
  `fx_rate` só converte o preço exibido (`trade.cpp:1382-1395`). O R3 declara
  essa simplificação (não há mercado de divisas por par) e o BoP é apurado em
  XGS.
- **Comprador:** `firm_external_pay` (sub-saldo + claim sacável do R2b1). Nunca o
  pool inteiro, nunca `bank.deposits` direto.
- **Vendedor:** `firm_receive` (bens) / `service_receive` (serviços) na cidade
  vendedora, mantendo `firm_sub + service_sub == private_cash`.
- **Frete:** dono da frota (§2.5).
- **Tarifa:** zero por default; quando a fase política ligar, vai ao
  `nation_treasury` (caixa real) via `treasury::collect`, **não** a
  `government_budget` (limite).
- **Câmbio/defesa de banda:** intocado; o BoP só troca a *fonte* do fluxo que
  alimenta a EMA (§2.6).
- **Truncamento:** `charge_households` não pode criar moeda; gate de que a soma
  dos quintis é o escalar da cidade ao centavo (`strata.cpp:522-558`).

### 2.5 Frete pago ao dono da frota (R3b, ancorado no R8)

Hoje: `buyer.city->service_receive(freight)` (`trade.cpp:944`, `:1500`) — o
comprador paga a si mesmo; o custo da frota (combustível, peças, veículos) é
pago pelo **orçamento público** da cidade-sede (`logistics.cpp:380-469`,
`:600-651`). Receita privada + custo público = **subsídio** (QA G3).

> **Decisão do dono (28/11/2026 ~18:40, §8):** até o R8 o frete vai ao
> **setor privado da região de origem**, com o custo da frota no mesmo bolso
> privado no mesmo commit. O bloco abaixo é a proposta original do QA
> (Tesouro provisório) e fica como referência histórica; a decisão do §8
> prevalece.

Proposta do R3b, **provisória e declarada**, sem preemptar o R8:

```
dono provisório = o bolso público que JÁ paga a frota
                  (Tesouro da nação da frota; sob R1b o caixa é o nation_treasury)
quem paga:  comprador  -> firm_external_pay(frete)      [privado]
quem recebe: Tesouro da nação da frota -> treasury::collect [público]
custo:      combustível/peças/veículos já saem do MESMO bolso público
```

- **Custo e receita no mesmo lado:** o frete é uma **taxa de serviço público**
  enquanto a frota for pública; a diferença `frete_recebido − custo_da_frota`
  é **deficit/superávit de serviço público declarado**, com gate de dreno do
  Tesouro (§3, gate 6). O R1a já ordena comida antes da frota
  (`logistics.cpp:602-607`), então o corte de frota não reabre a fome.
- **R8** move o dono para a empresa privada (frota no inventário da região): o
  frete passa a `service_receive` do **sub-saldo de serviços** do dono (frete é
  serviço, **nunca** `firm_receive`) e o custo (combustível/peças/veículos) é
  cobrado **do mesmo bolso privado no mesmo commit**; o orçamento público para
  de pagar. O rateio por população só existe **junto com o custo**; sozinho, é
  rejeitado.
- **`transport_cash` morre:** os dois créditos (`region.cpp:334`,
  `storage.cpp:659`) passam a usar o mesmo destino (Tesouro provisório; dono
  privado no R8), e o saldo existente é **migrado** pela mesma regra (a soma
  conserva; o agregado sai de `money_total` e de `balance.cpp:193` no mesmo
  commit, com os sítios de §1.2).
- **Escopo:** frete doméstico é serviço doméstico (mesma nação; zera no BoP
  nacional, mas é apurado por região); frete cross-border é **exportação de
  serviços** da nação da frota e **importação** da nação do comprador — linha
  `services` do BoP. A frota que carrega é a do vendedor
  (`trade.cpp:900-919`), então o crédito de serviço é da nação vendedora.

### 2.6 BoP por país (R3e) — com a conta RESTO DO MUNDO explícita

Contas por nação, por dia, em XGS (anel + MA30 no save):

| Conta | Linhas | Fonte no núcleo |
| --- | --- | --- |
| Corrente | bens (FOB exp/imp), serviços, **frete** (recebido/pago), renda (dividendos/juros de banco, safra externa), transferências (renda de subsistência, provisória) | liquidação do dia + `bank::pay_dividends` + `credit_households` |
| Capital/financeira | IDE de grupos (origem estrangeira), carteira, cross-border bancário (papel `foreign`, leilão do R2c), charter, títulos externos da C6, **`fx_private`** (divisa comprada do BC na intervenção — ativo de residente, fora de `M`) | `actions.cpp` (`foreign:`), `bank.cpp`, `bank_crisis.cpp`, `exchange.cpp:641-690` (registro no R3e) |
| Reservas | Δ **reserva de âncora** (`FxState.reserves`) **e** Δ **ouro** (`reserve_gold_tonnes`); dois componentes, um total | `exchange::tick`, `gold_trade`, `gold_convert` |
| **RESTO DO MUNDO** | conta espelho de tudo que toca `X = foreign_cash`: renda provisória, exportação ao fantasma, dividendos, capital, títulos, combustível importado, liquidação, ouro | os 6+5 sítios de §1.1 |

**Convenção de sinais (declarada, para o gate não passar pelo motivo errado):**
todos os saldos são "financiamento recebido" positivos. `CA_n` = corrente
(créditos − débitos); `KA_n` = capital, **incluindo ativos externos de
residentes** (`fx_private`: divisa comprada do BC na intervenção, §3.2.1);
`ΔR_n` = **financiamento** de reserva (positivo = reserva **vendida**, i.e.,
−acumulação); `ΔF_n` = financiamento **mediado pelo fantasma** (positivo =
entrada líquida). Então:

```
por nação:   CA_n + KA_n + ΔR_n + ΔF_n = 0
mundo:       Σ_n (CA_n + KA_n + ΔR_n) + ΔX = 0        (X = foreign_cash)
espelho:     Σ_n ΔF_n = ΔX                            (ΔF é só o que passa por X)
```

A forma curta do rev1 (`CA_n + KA_n + ΔR_n = 0`) só vale com `ΔF_n = 0`; com a
renda provisória de 12,5 M/dia ela é **insatisfazível**. O grant é
`transfers_received` (+G em `CA_n`) com `ΔF_n = −G` (a nação acumula ativo
externo) e `ΔX = −G` (o RoW paga): `+G − G = 0` por nação e `Σ(CA+KA+ΔR) + ΔX =
0` no mundo. O teto de `X` é §2.7.

**Defesa cambial (correção do t215):** a reserva **não** é fluxo do fantasma — é
crédito **sobre** o RoW, fora de `M`. Quando o BC vende `r` de reserva ao
residente (depreciação), `ΔR_n = +r` e `KA_n = −r` (o residente adquiriu o
ativo externo: `fx_private += r`); `ΔF_n = 0` e `ΔX = 0`. Por nação:
`0 − r + r + 0 = 0`. Mundo: `(−r + r) + 0 = 0`. Na compra (apreciação):
`ΔR_n = −r`, `KA_n = +r`. Lançar `foreign_cash ± r` contaria a mesma operação
duas vezes (no estoque de reserva e no bolso `X`); a linha por dentro está no
§3.2.1.

**Moeda compartilhada** (EUR, XOF, XCD, dolarizados): as reservas são por
**moeda**, não por país. A unidade observável é a **moeda**: publica-se
`CA_c`, `KA_c`, `ΔR_c` por moeda; cada nação publica `CA_n`/`KA_n` e uma linha
`settlement_n` **de soma zero** (`Σ_n settlement_n = 0`) com regra de rateio
declarada (participação no comércio medido da moeda), e o gate confere
`Σ_n CA_n = CA_c` e `Σ_n settlement_n = 0`. Nada rateado por palpite; o
`settlement_n` não é plug: é a diferença **explicada** entre a apuração nacional
e a da moeda.

**Reservas/ouro como o código faz:** `FxState.reserves` é saldo em âncora (a
defesa usa só ele, `exchange.cpp:641-687`); `reserve_gold_tonnes` é o ouro
físico no cofre (`gold_trade` compra/vende contra o `government_budget` e o
mercado local; `gold_convert` rebaixa reserva em âncora e lança ouro, emitindo
moeda local para `foreign_cash`). O BoP publica `Δreserves_anchor` e
`Δgold_tonnes` separados e o total; o **swap** reserva↔ouro de `gold_convert`
é memo de reservas (ΔR líquido 0), e a emissão local que ele gera é
**transferência paga** (`−local` no CA, `+local` em `ΔX`/`ΔF`) — **hoje o
código não registra essa emissão** (`:950` credita `foreign_cash` sem
`emission_today`, drift de `local` contra o invariante de
`sim_core.cpp:1503`); o R3e corrige (§3.2.1/7c). A defesa cambial **não financia
o CA**: é conta financeira — vende reserva (`ΔR`), o residente compra a divisa
(`KA`, `fx_private`) e o BC destrói a moeda local que recebe (`:641-651`);
`foreign_cash` **não** se move. O CA continua sendo o fluxo real, e §3.2.1
fecha as duas identidades em dia de intervenção.

**Câmbio:** `exchange.cpp:582-603` passa a ler `CA_c` da moeda (mesma EMA,
mesmos parâmetros) em vez de somar `export_value/import_value` das cidades —
que hoje misturam exportação ao fantasma com exportação real. `import_value` é
**CIF** (inclui frete) e `export_value` é **FOB**; antes do CA, converte-se
`imports_FOB = import_value − freight` e o frete entra em `services`. O
`gross_ema` (tamanho da intervenção) passa a vir **da mesma fonte** (soma de
|créditos| + |débitos| do CA por moeda); na troca de fonte, uma **ponte de um
dia** recomputa a EMA da mesma janela de 30 dias e é publicada (sem salto
silencioso). Gate: com a flag off, byte-idêntico; com a flag on, o mundo muda e
cria baseline novo.

### 2.7 Renda externa de subsistência: provisório declarado, com teto que limita

O spec §1.1 já a classifica como **provisório documentado, removido na fase
política**. O R3 não a mata junto com o fantasma (seria a ferida do R1a: 12,5
M/dia de renda das famílias), mas ela ganha **dois tetos em série**, com o piso
das famílias pobres protegido:

```
M_exX        = M − X                       (referência estável; X não encolhe o teto)
grant_today  = Σ pop × 0,012 × min(índice, 1)          (fórmula atual)
1) fluxo:    grant_today ≤ grant_share_cap × M_exX      (default declarado 0,25%/dia;
              hoje ≈0,19%/dia, então o default não muda o mundo)
2) estoque:  P_RoW = −X ≤ position_cap_multiple × M_exX (default proposto 1,0×;
              decisão do dono, §8)
```

- Quando o teto de estoque prende, o corte é **progressivo**: primeiro o grant
  dos 3 quintis superiores; os **2 quintis inferiores (piso do R1a) nunca são
  cortados**. Se só o piso já estoura o teto, o excedente do piso é pago pelo
  **Tesouro** (`treasury::spend`) como transferência doméstica — o que
  **para de crescer a posição externa** e mantém a renda da família pobre.
  Se o Tesouro não tiver caixa, publica-se `floor_uncovered > 0`,
  `cap_bound_by_floor: true` e o gate de comida alerta (não silencioso).
- Publica `grant_share_of_money`, `position_cap_multiple`, `P_RoW/M_exX`,
  `cap_bound_days`, `floor_covered_by_treasury`, `floor_uncovered`.
- `external.grant_sunset` (default **false**) desliga a renda — é o interruptor
  da fase política, com o mundo do R3 já pronto para viver sem ela; o gate roda
  365 d **com e sem** o sunset e mede a comida por nação.
- O teto de fluxo sozinho já limita a torneira (o grant nunca passa de uma share
  de `M_exX`); o teto de estoque limita a **posição acumulada** sem cortar o
  piso. É a correção do `f = cap/posição` do rev1, que apenas assintotava.

### 2.8 Tarifas: o gancho que já existe

`tariff_rate(buyer, seller, product)` com curingas e `SetTariff` já estão no
núcleo (`fx.cpp:109-159`, `commands.cpp:30`) e são aplicados na oferta
(`trade.cpp:1384-1389`) e nos serviços (`services.cpp:423-426`). O R3 só troca o
destino da receita (Tesouro, §2.4) e **publica a alíquota efetiva por par** no
BoP. Dado real de tarifa (WITS/TRAINS) e a decisão do jogador são fase política.

### 2.9 Gates de estabilidade (matching, preço mundial, câmbio)

| Objeto | Métrica | Gate |
| --- | --- | --- |
| Matching | `supplier_switch_rate_30d` (share de pares comprador-produto que trocaram de fornecedor vs o modal de 30 d), `flip_flop_pairs` (par que volta ao fornecedor anterior em ≤5 d), `unserved_share` | `switch_rate` ≤ baseline R3b + 5 p.p.; `flip_flop_pairs` ≤ limite declarado; `unserved` não pior que R3b; bônus de permanência declarado |
| Preço mundial | `min_txns` (3), `coverage`, `carried_days_30d`, `p90/p10`, `max_yoy_oscillation` (abs(MA30(fim ano)/MA30(início ano) − 1) por produto) | `coverage` ≥ 0,5 do volume; `carried_days_30d` ≤ 20; `max_yoy_oscillation` ≤ banda declarada; `p90/p10` ≤ limite; `no_data` honesto |
| Câmbio | `rate_amplitude_365d`, `max_daily_step` (0,0005), `devaluations`, `gross_ema` da mesma fonte, ponte de 1 dia | amplitude dentro de ±10% do base (`kFxBandLow/High`); `max_daily_step` inalterado; `devaluations` ≤ R3d; correlação `Δrate × ΔCA` com sinal estável e sem ciclo-limite (cruzamentos por ano ≤ limite) |

Os limites numéricos acima são **defaults de balanceamento declarados** (não
dados observados) e a decisão de apertá-los é do dono; o plano não inventa o
valor final.

### 2.10 Serviços no R3d: quem compra, a que preço e com que caixa

O rev1 só tinha matching de bens; o R3d fecha o de serviços:

- **Quem compra:** o setor de serviços (ou firma) da nação importadora, com
  caixa real `service_external_room` = `service_sub + claim_liquid` (R1a/R2b1);
  nunca o fantasma. O vendedor é o negócio de serviços exportador da nação
  vendedora (`services.json`, `exportable` + `export_share`).
- **Preço:** o preço do mercado de serviços do vendedor × `competitiveness` ×
  `(1 − tarifa)`, a mesma expressão de hoje (`services.cpp:421-426`); o
  comprador paga em XGS.
- **Quantidade:** `min(export_share × oferta, service_external_room do
  comprador, capacidade de frota quando o serviço for transporte)`; o serviço
  doméstico não muda (a fatia de exportação é o que entra no matching externo).
- **Liquidação:** `service_external_pay` no comprador → `service_receive` no
  vendedor; frete de serviço segue §2.5; a receita é linha `services` do BoP.
- **Ausência:** sem comprador com caixa, `unserved_services[nation][sector]` é
  publicado (nada de fantasma pagando); o gate do R3d mede a queda vs R3c.

---

## 3. Contrato contábil ponta a ponta (no papel)

Lição do R2: cada agregado citado tem de ser conferível contra o ledger real —
identidade que passa pelo motivo errado não vale. **`M` é `money_total()` termo a
termo** (`sim_core.cpp:549-599`), não uma soma de conveniência.

### 3.1 Os bolsos de `M` (default do jogo: R1a/R1b/R2 ON)

| Símbolo | Definição | Onde | Dia 10 (XGS) |
| --- | --- | --- | ---: |
| `Fam` | `Σ [pop.savings + capital_income_next + rent_income_next + region.cash]` | `balance.cpp:150-157` | 4.123.823.821,35 |
| `Fir` | `Σ private_total()` = `firm_sub + service_sub` (OFF: `firm_cash + service_cash + government_budget`) | `sim_types.h:2007-2009` | 311.606.331,09 |
| `Tes` | `Σ nation_treasury` | `treasury.cpp:63-69` | 2.132.184.117,86 |
| `Gru` | `Σ group.cash` | `sim_core.cpp:575-577` | (no resíduo) |
| `Ban` | `Σ bank.cash` | `sim_core.cpp:580-582` | 11.263.118,50 |
| `Seg` | `Σ deposit_insurance.fund` | `sim_core.cpp:586-588` | 958,57 |
| `Obr` | `construction_cash + Σ construction_projects.reserved + Σ city_gov.projects[*].reserved` (e `city_gov.cash` só no OFF) | `sim_core.cpp:589-597`, `city_gov.cpp:629-643` | ≈138,4 M (com `Gru`, `Ene`, `Tra`) |
| `Ene` | `power_cash` | `sim_core.cpp:550-551` | 0,00 |
| `Tra` | `transport_cash` (morre no R3b) | `sim_core.cpp:550` | 0,00 (pipeline) |
| `X` | `foreign_cash` = conta RESTO DO MUNDO (`X ≤ 0`; `−X` = crédito concedido) | `balance.cpp:209-211` | −193.501.591,38 |

```
M = Fam + Fir + Tes + Gru + Ban + Seg + Obr + Ene + Tra + X
```

**Fora de `M` (e por quê):** `City.government_budget` e `CityGov.cash` são
**limites** do mês sob R1b (`sim_core.cpp:552-571`, `city_gov.cpp:631-637`);
somá-los inflaria `M` em ~31%. Depósitos (`D_l`, `D_f`) são **passivos** do
banco e claims do depositante (`balance.cpp:95-129`); reservas/ouro são **ativos
externos** (`FxState.reserves`, `reserve_gold_tonnes`); `fx_private` (divisa
comprada do BC no dia da intervenção, §3.2.1) também é **ativo externo de
residente** e fica fora de `M` como a reserva — a moeda local que o pagou foi
destruída (linha 7); estoque, capital fixo e imóveis não são dinheiro. Nenhum
deles entra em `M`.

**Saque com claim (R2b1, `deposit.cpp:105-145`):** quando o comprador paga com
claim, o saque move `bank.cash → private_cash` e reduz `claim` e `D_f` no mesmo
ato: `claim −= x; D_f −= x; bank.cash −= x; private_cash += x`. O pool do
comprador **não cai** no saque (ele sobe x e cai x no pagamento); o vendedor
sobe V; `bank.cash` cai x. Por isso o gate **não é `ΣS`**: o evento é M-neutro
(`ΔM = 0`) com a identidade de claim do R2b1 (§3.3, gate 3).

### 3.2 As 9 linhas do ciclo (exportação A→B; `V` FOB, `F` frete, `t` tarifa)

| # | Evento | ΔFam | ΔFir (A / B) | ΔTes | ΔBan | ΔX | ΔM | Memo / checagem |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | Ordem: B reserva caixa (sem dinheiro criado) | 0 | 0 / 0 | 0 | 0 | 0 | **0** | só leitura de `firm_sub + claim_liquid`; claim intacto |
| 2 | Embarque: estoque A → trânsito | 0 | 0 / 0 | 0 | 0 | 0 | **0** | estoque não é dinheiro |
| 3 | B paga FOB: `firm_external_pay` → `firm_receive` em A | 0 | **+V** / **−(V−x)** | 0 | −x | 0 | **0** | `x` = claim sacado; `Δclaim = ΔD_f = −x`; `firm_sub+service_sub == private_cash` |
| 4 | Frete: B paga ao dono (provisório: Tesouro; R8: serviço do dono) | 0 | 0 / **−F** | **+F** | 0 | 0 | **0** | `Σ frete_pago == Σ frete_recebido`; custo da frota no **mesmo** bolso; no R8, `A +F` (serviço) no lugar de `ΔTes` |
| 5 | Tarifa (só com política): B → Tesouro via `treasury::collect` | 0 | 0 / **−t** | **+t** | 0 | 0 | **0** | **não** é `government_budget`; `Σ tarifa == ΔTes` |
| 6 | Fechamento do BoP | — | — | — | — | — | 0 | `CA_n+KA_n+ΔR_n+ΔF_n = 0`; `Σ(CA+KA+ΔR)+ΔX = 0` |
| 7 | **Defesa cambial (BC)** — 7a: o BC **vende** `r` de reserva (`FxState.reserves`, âncora) e os importadores da moeda pagam `L = r·target` local, que o BC recolhe e **destrói** (`destroy_local_money`, só lado firma); 7b: o BC **compra** `r` de reserva e **emite** `L` aos exportadores (`create_local_money`) | 0 | **7a −L / 7b +L** (pro rata por `firm_liquidity` = `firm_sub`+claim, todas as cidades da moeda; nunca `service`) | 0 | **7a −x** na parcela paga com claim (o par do gate 3); 7b 0 | **0** (o comprador/vendedor é residente; o fantasma não é parte) | **7a −L / 7b +L** (nominal = unidade de `money_total`; `emission_today` = −L/+L) | `ΔR = −Δreserves` em âncora: 7a **+r**, 7b **−r**; `KA_priv = −ΔR` com `fx_private ±r` (§3.2.1); `0 + KA + ΔR + 0 = 0` |
| 8 | Renda de subsistência: RoW → **famílias** de B | **+G** (em B) | 0 / 0 | 0 | 0 | **−G** | **0** | **`pop.savings`**, não `private_cash`; `transfers_received` no CA; `ΔF = −G` |
| 9 | Dividendo de banco estrangeiro: banco → RoW | 0 | 0 / 0 | 0 | −D | +D | **0** | renda primária paga no CA; `ΔX = +D` |

A linha 8 do rev1 caía em `ΔS_A` (caixa privado) — **errado**: ela cai em
`pop.savings` (famílias, `consumption.cpp:105-109`/`:736`) e o débito é em `X`.
A linha 7 move `L` do **caixa privado** para fora de `M` (destruição) e a
reserva em âncora é estoque (fora de `M`), mas o **comprador** da reserva é um
residente e vai em `KA` (§3.2.1) — é o que fecha a identidade, e o `ΔX = 0`
agora está explicado, não assumido.

#### 3.2.1 Linha 7 por dentro: o estoque, o comprador e as duas identidades

**O estoque usado é só um.** A defesa de banda desgasta `FxState.reserves[c]`
(saldo em **âncora**): depreciação em `exchange.cpp:635-674`, apreciação em
`:675-693`. O ouro (`reserve_gold_tonnes[c]`) **não** é usado pela defesa; ele só
se move em `gold_trade` (compra/venda **doméstica** contra o `government_budget`
e uma firma local, `:842-889`, M-neutro e fora do BoP) e em `gold_convert`
(`:891-966`, 7c abaixo).

**7a — depreciação (a taxa sombreada fura a banda por cima).**

- O BC **vende** `r` de reserva (âncora). O comprador é o **setor privado
  residente da moeda** (os importadores que precisam da divisa) — é o que o
  código já modela: `destroy_local_money` (`:100-154`) cobra `L = r · target` de
  `firm_liquidity()` das cidades da moeda, pro rata (`firm_sub` + claim; **nunca**
  `service_sub` e **nunca** `pop.savings`). Se o `firm_pay` saca claim, entra o
  par do gate 3 (`claim −= x; D_f −= x; bank.cash −= x`) sem mexer em `M` além
  do que já é destruído.
- A moeda local que pagou a divisa é **recolhida e destruída** (esterilização):
  `ΔM = −L` (nominal) e `emission_today = −L`.
- O residente fica com `r` de **ativo externo privado** — `fx_private` (novo,
  **fora de `M`**; hoje o código não registra esse ativo e é a mudança do R3e).
- BoP: `CA_n = 0`; `KA_n = −r` (saída de capital: residente adquiriu ativo
  externo); `ΔR_n = +r` (reserva vendida = financiamento recebido);
  `ΔF_n = 0`. **Por nação:** `0 − r + r + 0 = 0`. **Mundo:**
  `Σ(CA+KA+ΔR) + ΔX = (−r + r) + 0 = 0`.
- `ΔX = 0` porque **o fantasma não é parte**: a reserva é um crédito do país
  **sobre** o RoW; vendê-la a um residente só troca o detentor (oficial →
  privado) e a posição líquida externa do país **não muda**. Lançar
  `foreign_cash +=/−= r` contaria a mesma operação duas vezes (estoque de
  reserva **e** bolso `X`) e quebraria `M` por `r`.

**7b — apreciação (a taxa sombreada fura a banda por baixo).** Simétrica: o BC
**compra** `r` de reserva do residente que vende divisa; `ΔR_n = −r`,
`KA_n = +r` (`fx_private −= r`), `ΔM = +L = emission_today` (moeda criada
creditada aos exportadores, `create_local_money`, `:156-198`), `ΔX = 0`.

**Unidades (declarado, para o gate não passar pelo motivo errado).** `M` é
**nominal** (soma de `money_total`); `r` é **âncora**. `L = r · target`, onde
`target` é a taxa-alvo do dia (`exchange.cpp:610-645`). O gate de `M` roda em
nominal (`ΔM = ∓L`); o BoP roda em âncora (`ΔR = ±r`); a taxa de conversão é a
do próprio dia e é publicada. Com `target = 1`, `L = r` e as duas leituras
coincidem; com `target ≠ 1`, **nunca** se converte um lado pela taxa do outro.

**7c — `gold_convert` (não é defesa; só padrão-ouro/Bretton Woods).** O país
compra ouro do RoW: `reserve_gold_tonnes += qty` ao preço de conversão do dia e
`state.reserves -= value_anchor` (`:947`); em troca, emite `local` para
`foreign_cash` (`:950`). São **duas** coisas, com tratamentos diferentes:

- o **swap** reserva-âncora ↔ ouro é memo de reservas (`ΔR_anchor = +value`,
  `ΔR_gold = −value`, mesmo preço → **ΔR líquido = 0**); não é CA;
- a emissão `local` que vai para `X` **não tem contrapartida de bens**: é uma
  **transferência paga** pela nação (`CA_n` transferências = `−local`),
  financiada pelo RoW segurando moeda doméstica (`ΔF_n = +local`), com
  `ΔX = +local` e `ΔM = +local`. Por nação: `−local + local = 0`; mundo:
  `−local + ΔX = 0`; espelho: `ΔF = ΔX`. As duas pernas de reserva são
  publicadas separadas.

**Hoje o código não registra `local` em `emission_today`** (`:950` credita
`foreign_cash` sem `ws.emission_today +=`), e o invariante que já existe
(`sim_core.cpp:1503`: `M_depois = M_antes + emission_today + bank_money_today`)
acusa drift de `local`: o R3e registra a emissão na linha de transferência e
publica as duas pernas. (A leitura alternativa — "a reserva é a garantia, não o
pagamento" — exigiria o código **parar** uma das duas saídas; fica como decisão
do dono no R3e, com flag, e até lá a linha de transferência fecha a identidade
sem mudar o comportamento.)

**Mudança de comportamento do R3e (flag `rework.external.bop`):**
(i) novo estoque `fx_private[c]` (ativo externo de residentes, **fora de `M`**),
somando `+r` em 7a e `−r` em 7b, com save aditivo (v45; com a flag off a chave
não é gravada e o mundo fica byte-idêntico) e publicação no status/BoP;
(ii) `gold_convert` entra em `emission_today` (a emissão é real e já está em
`X`/`M`) e é publicada como transferência paga (`CA −local`, `ΔF/ΔX +local`),
com o swap de reserva como memo; (iii) a conversão de `gold_convert`
(`:939`, usa `parity`) e a da defesa (`:644`, usa `target = anchor/parity`)
passam pelo **mesmo helper** "local por âncora" com teste de unidade e de
sinal — hoje as duas expressões não são a mesma conta, e em âncora cruzada elas
se invertem. Sem a flag, nada muda no jogo e a identidade **não** fecha em dia
de defesa/ouro — o relatório publica `bop_unclosed: true` com o valor, em vez
de maquiar.

### 3.3 Gates bloqueantes (todos por dia, no harness)

1. **`ΔM == emission_today`** (nominal), em toda sub-fase **e em dia de
   intervenção** — a mesma identidade que o núcleo já verifica em
   `sim_core.cpp:1503` (`M_depois = M_antes + emission_today + bank_money_today`).
   **Não** se exige `M_antes == M_depois`: a linha 7 e o `gold_convert` criam/
   destroem moeda **de propósito**, e o gate é que o Δ seja **exatamente** o
   registrado. Fecha-se também **`Σ Δbolso` por evento** contra as pernas fora
   de `M` declaradas (reserva, ouro, `fx_private`, títulos) e `financial_sum ==
   0` com os agregados novos declarados (frota/BoP não são dinheiro).
2. **Frete:** `Σ frete_pago == Σ frete_recebido`; `Σ frete == Δ do bolso do
   dono` (Tesouro ou serviço privado); `custo_da_frota` no **mesmo** bolso da
   receita (`|deficit| ≤ limite declarado`).
3. **Claim/conservação (substitui o `ΣS` do rev1):** para cada saque,
   `Δclaim = ΔD_f = Δbank.cash = −x` e, no **par saque+pagamento**,
   `Δprivate_cash = +x − x = 0` (o saque **isolado** é `+x`); o saque de grupo
   (`withdraw_group`, `deposit.cpp:147-167`) segue a mesma identidade com
   `ΔGru = +x` e `Σ claims` inclui `group.bank_deposit`; `Σ deposit_claims ==
   Σ D_f` ao centavo; a identidade do ledger
   `famílias + firmas + governo + exterior + banking + deposit_claims −
   gov_debt − M0_net = 0` (R2 §2.5) vale; **nada** de `ΣS` isolado.
4. **BoP:** por nação `CA_n + KA_n + ΔR_n + ΔF_n = 0`; no mundo
   `Σ_n (CA_n + KA_n + ΔR_n) + ΔX = 0`; `Σ_n CA_n == Σ_c CA_c`; para moeda
   compartilhada, `Σ_n settlement_n = 0` e a regra de rateio publicada. **Em
   dia de intervenção o gate roda também:** `KA_priv = −ΔR_defence` (a perna de
   `fx_private`, §3.2.1) e `ΔX = 0`; `ΔF` é só o financiamento mediado pelo
   fantasma, então `Σ ΔF = ΔX` continua valendo.
5. **Reservas:** `ΔR` (financiamento) do BoP == **−**Δ de `FxState.reserves`
   do `exchange::tick` **mais** o Δ do ledger de ouro com o mesmo sinal de
   financiamento (dois componentes, um total); o swap de `gold_convert` é memo
   de reservas (ΔR líquido 0) **e** a emissão que ele gera entra em
   `emission_today` como transferência paga (`CA −local`, `ΔF/ΔX +local`); a
   defesa usa só `state.reserves` e `|Δfx_private| == |Δreserves_defence|`.
6. **Tarifa:** `Σ tarifa == ΔTes` do dia (nada em `government_budget` sem
   reconcile); o dreno da frota (`custo − frete`) ≤ limite declarado.
7. **Migração do `transport_cash`:** `ΔM == 0` no dia da migração; o saldo sai
   de `money_total`/`balance.cpp:193`/`bank_crisis.cpp:425`/
   `central_bank.cpp:183` no mesmo commit; save/load round-trip.
8. **Sub-saldos:** `firm_sub + service_sub == private_cash` após cada
   liquidação (amostra por cidade, **849** cidades).
9. **Liquidação única:** `Σ debitado == Σ creditado` na primitiva de §2.4;
   `charge_households` com resíduo ≤ 1e-9 e soma dos quintis == escalar.
10. **Estabilidade:** os gates de §2.9 (matching, preço mundial, câmbio).

---

## 4. Sub-fases, flags, baselines encadeados e gates

Bloco único `rework.external` (mesma convenção de `rework.banks`): cada flag
desligada mantém o mundo **byte-a-byte** anterior (save, status e digest).
Baselines **encadeados**: o OFF de cada sub-fase é o ON da anterior, bit a bit
(como no R2). A ordem **R3.0 → R3a → R3b → R3c → R3d → R3e → R3f** é a da
dependência; **não há "R3b adiantado"** (adiantar quebraria o encadeamento: o
OFF de R3c deixaria de ser R3b-ON).

| Combo | `probe` | `national_layer` | `freight_owner` | `world_trade` | `services_grant` | `bop` | 10 d | 90 d | 365 d |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| R3-OFF (pré-R3) | false | false | false | false | false | false | `362e6135…` | `3d0d148d…` | `711c1ff8…` |
| R3.0-ON | true | false | false | false | false | false | `R3.0-10d` | `R3.0-90d` | `R3.0-365d` |
| R3a-ON | true | true | false | false | false | false | `R3a-10d` | `R3a-90d` | `R3a-365d` |
| R3b-ON | true | true | true | false | false | false | `R3b-10d` | `R3b-90d` | `R3b-365d` |
| R3c-ON | true | true | true | true | false | false | `R3c-10d` | `R3c-90d` | `R3c-365d` |
| R3d-ON | true | true | true | true | true | false | `R3d-10d` | `R3d-90d` | `R3d-365d` + `R3d-365d-sunset` |
| R3e-ON | true | true | true | true | true | true | `R3e-10d` | `R3e-90d` | `R3e-365d` |
| R3f (default) | true | true | true | true | true | true | `R3f-10d` | `R3f-90d` | `R3f-365d` |

- **A tabela é a fonte única dos horizontes: 10/90/365 em todo combo** (o texto
  não restringe mais nenhuma linha; `R3d-365d-sunset` é a única rodada extra).
  O encaixe bit a bit exige o **mesmo horizonte** dos dois lados, então um
  horizonte ausente numa sub-fase quebraria a prova — foi por isso que a rev3
  uniformizou (o rev2 prometia 10/90/365 na tabela e restringia no texto).
  Cada `<sha>` é medido no fecho e gravado no `GAME_STATE.md`; o plano **não
  inventa SHA**. `362e6135…`/`711c1ff8…` são os pins do R2
  (`R2.md:14,499-500`) e valem só para o combo tudo-OFF; `3d0d148d…` é o pin
  **novo** de 90 d, medido no fecho do R3.0 (`R3.md` §4) e igual ao 90 d do
  R2c — o default pós-R2 não mudou.
- **Por que os três horizontes:** 10 d prova a neutralidade e o encaixe
  `OFF = ON da anterior` em todo passo; 90 d cobre a janela de estabilidade
  (matching/churn, `world_price` MA30, claim/D_f, dreno da frota) e o ciclo
  mensal do orçamento; 365 d cobre acumulação, comida por nação, falências e
  amplitude do câmbio. R3d roda o 365 d **com e sem** `grant_sunset`.
- **Custo declarado:** 9 rodadas de 365 d (8 combos + o `-sunset`) a ≈725 s
  (debug) ≈ 1,8 h de CPU, mais 8 de 90 d (≈180 s, ≈24 min) e 8 de 10 d (≈20 s)
  — dentro do ritmo de 4–6 semanas do §7.
- `probe` é só leitura; a neutralidade é provada com sha **com e sem** sonda.

| Sub-fase | O que muda | Gate principal |
| --- | --- | --- |
| **R3.0** instrumentação | sonda por fonte do fantasma (6+5 sítios), decomposição de `M` por bolso, `transport_cash`, frete pago/recebido, unit values export/import, capacidade de frota, **mapa HS6→bem**, `external_sources.json` e a **origem/edição do 9,6 bi/ano** (spec ausente → `no_data` declarado); neutralidade provada | **ENTREGUE** (`R3.md`): OFF = `362e6135…`/`3d0d148d…`/`711c1ff8…` bit a bit; sonda fecha `M` ao centavo (resíduo 0,0013 XGS em 365 d); 9,6 bi = `no_data` (spec ausente), medido 7,27 bi/ano |
| **R3a** camada nacional | apuração por país; doméstico antes de exportar; `national_balance`; exportação ao fantasma **depois** do clearing interno | 0 violações; comida ≥ baseline; 10/90/365 d |
| **R3b** frete ao dono + `transport_cash` morre | frete → Tesouro (provisório) ou serviço do dono (R8), custo no mesmo bolso; créditos redirecionados; bucket migrado e removido de `M`/balanço | gates §3.2/3.7; 10/90/365 d |
| **R3c** comércio mundial de bens | matching país↔país com bônus de permanência; fantasma **sem** demanda de bens; `world_price`/`ma30`/`p10/p90`/`cobertura`; teto 512/dia → capacidade real | estabilidade §2.9; comida/falências vs R3b; 10/90/365 d |
| **R3d** serviços e renda externa | exportação de serviços com comprador real; renda de subsistência com os dois tetos (§2.7) e `grant_sunset=false` | 10/90 d; 365 d com e sem `grant_sunset` |
| **R3e** BoP + câmbio | BoP por país/moeda fechando contra `X`; EMA lê `CA_c`; ponte do `gross_ema`; **`fx_private`** e a emissão do `gold_convert` (§3.2.1) | identidade §3.3.4–3.3.5 em dia de defesa; 10/90/365 d; desvalorizações/defesas vs R3d |
| **R3f** fechamento | todas `true`; default do jogo; baselines novos 10/90/365 d; `-Tier pr` e `-Tier nightly` | R2 §10 como modelo |

---

## 5. Riscos e mitigações

| # | Risco | Por que dói | Mitigação |
| --- | --- | --- | --- |
| 1 | **Importador pequeno** (VCT, SAH, TTO, JOR, QAT, SOM) perde o fornecedor fantasma | é a ferida do R1a; comida 0,96→0,00 em 365 d já foi vista | a renda de subsistência **não** morre no R3; piso dos 2 quintis intocado; gate por país a cada sub-fase |
| 2 | **Exportador de commodity sem comprador real** perde receita | hoje o fantasma compra bens que *ninguém usa* (`production.cpp:506`); a receita era moeda criada | declarar a perda no baseline; a receita real vem do déficit real de outro país; medir hibernações e falências |
| 3 | Moeda endógena: a renda é ~0,19%/dia de `M` | sem teto, o R3 "fecha a torneira" só pela metade | teto de fluxo (0,25%/dia) + teto de estoque (1,0× `M_exX`) + `grant_share_of_money` publicado + gate de drift; piso pago pelo Tesouro quando o estoque prende |
| 4 | Preço mundial instável (unit value diário) | G1 já mostrou chips/preços sensíveis a markups | `min_txns`, CIF sem tarifa, MA30 com `carried`, p10/p90, cobertura; R3 **não** realimenta o preço local; gate §2.9 |
| 5 | Interação com o **bootstrap G2** | plantas semeadas por produtores reais perdem a receita fantasma; R1c matou os aportes automáticos | medir aportes/cobertura do bootstrap antes × depois; gate de falências ≤ 3 |
| 6 | Frota como novo sorvedouro / subsídio | `transport_cash` foi exatamente isso; custo público + receita privada é subsídio | custo e receita no **mesmo** bolso; dono provisório = Tesouro; R8 move os dois juntos; gate de dreno |
| 7 | BoP × câmbio duplo-contando | `export_value/import_value` já alimentam a EMA e misturam fantasma | uma fonte só (`CA_c`); `imports_FOB`; ponte do `gross_ema`; gate de equivalência no OFF |
| 8 | Reservas por moeda ≠ por país | euro/zona CFA/dolarizados; XGS torna a identidade por país/moeda inobservável | unidade = **moeda**; `settlement_n` zero-sum com regra; gate `Σ settlement_n = 0`; sem rateio por palpite |
| 9 | Determinismo do matching | ordem de `unordered_map` já causou divergência (A2/S16) | chaves inteiras, `stable_sort`, redução serial em ordem fixa, bônus de permanência declarado |
| 10 | Tesouro × orçamento (tarifa/frete) | R2c mostrou que cortar limite não é despesa | tarifa/frete entram por `treasury::`; `M` não soma `government_budget`; gates 5–6 |
| 11 | Save/migração | novos anéis e caixas | save aditivo (v45), OFF sem chave, load não semeia, round-trip testado |
| 12 | Países sem dado/`no_data` | não inventar | `unserved`/`no_data` explícito no status; fallback declarado |
| 13 | Claim destrói a checagem | `ΣS` ingênuo "passa" ou "falha" pelo motivo errado | gate por `ΔM` + `Δclaim/ΔD_f/Δbank.cash` (R2b1); identidade do ledger |
| 14 | `government_budget` como dinheiro | inflaria `M` em 31% e criaria moeda na tarifa | limite sob R1b; `M` de §3.1; tarifa via Tesouro |

---

## 6. Dados reais necessários (fonte citável + versão/ano + fallback)

Regra do projeto mantida: **sem fonte citável, `no_data` visível** — nunca um
número digitado à mão. Cada fonte carrega `{source, dataset, edition, year, url,
retrieved, license}` em `data/definitions/economy/external_sources.json`; a
**edição/ano é a do arquivo baixado**, não um valor do plano. O R3.0 entrega
também `data/definitions/economy/hs6_to_good.json` (HS6 → bem do jogo, com
`factor` e `source`); HS6 sem mapeamento é `no_data`, nunca adivinhado.

| Dado | Uso | Fonte (edição/ano) | Fallback declarado |
| --- | --- | --- | --- |
| Matriz de comércio bilateral por produto | semear **direção** de fluxo e validar o matching | CEPII **BACI** (HS6; `edition` HS6-2022/2023), UN Comtrade (2024/2025), WITS (2024) | nenhum comércio semeado: matching calculado do déficit/superávit do próprio mundo |
| Unit values / preços de commodity | calibração inicial e conferência do `world_price` | UN Comtrade (unit value), World Bank **Pink Sheet** (edição mensal 2026), UNCTAD | preço-base do `goods.json` (âncora XGS) |
| Frete e logística | custo por t·km, multiplicador de infraestrutura | UNCTAD **Review of Maritime Transport** (2025), World Bank **LPI** (2022/2018/2016/2014, como `state_infrastructure`), IEA (combustível/t·km) | constantes atuais de `freight.cpp:47-55` (calibração declarada; R8 refina) |
| Serviços (transporte, viagens, outros) | export/import de serviços | WTO/IMF BoP (EBOPS; edição 2026), `services.json` atual | `export_share` do `services.json` |
| Renda primária e IDE | linha de renda do BoP | IMF BoP (2026), UNCTAD FDI (2025), BIS locational banking (2025) | 0 declarado (nada de número inventado) |
| Reservas internacionais | validar `seed_reserves_from_imports` | IMF **IFS** (reserve assets, ouro; edição 2026) | regra atual (`exchange.cpp:774-804`), declarada |
| Tarifas | fase política (R3 só o gancho) | WITS/**TRAINS** (2024), WTO Tariff Download (2025) | 0 (hoje) |
| Frota por modal (R8) | capacidade real | UNCTAD fleet by flag (2025), IEA vehicle stock (2025) | `init_fleets` por população (`logistics.cpp:222-231`) |

---

## 7. Esforço por sub-fase (engenheiro-dia, sem QA)

| Sub-fase | Modelo/dados | C++ + testes | Medição | Total |
| --- | --- | --- | --- | --- |
| R3.0 | 1,0 (fontes + HS6→bem) | 1 | 0,5 | **2,5** |
| R3a | 0,5 | 2 | 1 | **3,5** |
| R3b | 0,5 | 2 (custo no mesmo lado) | 0,5 | **3,0** |
| R3c | 1,5 | 4,5 (estabilidade) | 1,5 | **7,5** |
| R3d | 0,5 | 2 | 1 | **3,5** |
| R3e | 1 | 3,5 (`fx_private`, emissão do ouro, RoW/settlement) | 1 | **5,5** |
| R3f | 0,5 | 0,5 | 1,5 | **2,5** |
| **Total** | | | | **≈ 28,0** |

Ritmo esperado: 4–6 semanas com QA independente (tier `pr` por sub-fase,
`nightly` no fechamento), respeitando os 365 d (≈ 725 s por rodada no debug) e a
varredura 10/90/365 de §4 (9 rodadas de 365 d ≈ 1,8 h de CPU).

---

## 8. Decisões do dono (§pendências — FECHADAS em 28/11/2026 ~18:40)

> As quatro decisões abaixo foram **DECIDIDAS pelo dono em 28/11/2026 ~18:40**
> e substituem a recomendação do QA onde houver diferença. Elas não bloqueiam
> o R3.0/R3a; o R3.0 já foi medido com os defaults atuais e sem mudar o mundo.

1. **Teto da posição externa.** Recomendação pós-QA: **dois tetos em série** —
   fluxo (`grant_share_cap` = 0,25%/dia de `M_exX`) e estoque
   (`position_cap_multiple` = 1,0× `M_exX`, default proposto), corte progressivo
   nos 3 quintis superiores, piso dos 2 inferiores pago pelo Tesouro quando o
   estoque prende. Alternativas: (a) posição ilimitada até a fase política
   (rejeitada: a torneira é a maior do jogo); (b) teto duro que corta todos
   (rejeitada: reabre o R1a). **DECIDIDA (28/11/2026 ~18:40):** teto de
   estoque = **1,0× `M_exX`**, com o teto de fluxo de 0,25%/dia e o corte
   progressivo descritos acima; piso dos 2 quintis inferiores pelo Tesouro.
2. **Rateio provisório do frete.** Recomendação pós-QA: **não ratear a receita
   sem o custo**. Dono provisório = Tesouro (o bolso que já paga a frota),
   frete e custo no mesmo lado; R8 move os dois juntos para a empresa privada
   (`service_receive`, nunca `firm_receive`). Alternativas: (a) rateio por
   população com o custo ainda público (rejeitada: subsídio); (b) `fleet_cash`
   agora (só com o custo dentro). **DECIDIDA (28/11/2026 ~18:40):** até o R8 o
   frete vai ao **setor privado da região de origem**; o custo da frota
   (combustível/peças/veículos) acompanha o **mesmo bolso privado no mesmo
   commit** — não se rateia receita privada com custo público. O R8 move dono e
   custo juntos para a empresa de frota. Esta decisão substitui a recomendação
   de "dono provisório = Tesouro" do QA.
3. **Reservas em moeda compartilhada.** Recomendação pós-QA: publicar a
   identidade **por moeda** (unidade observável) e `settlement_n` **zero-sum**
   com regra de rateio medida (comércio da moeda); gate `Σ settlement_n = 0` e
   `Σ CA_n = CA_c`. Alternativas: rateio das reservas por PIB/população
   (inventa número; rejeitada) e `union_settlement` como plug (rejeitada).
   **DECIDIDA (28/11/2026 ~18:40):** reservas = **uma unidade por moeda**
   (zona compartilhada tipo BCE); a apuração publica `CA_c`/`KA_c`/`ΔR_c` por
   moeda e `settlement_n` zero-sum com a regra de rateio medida.
4. **Liquidação em XGS.** Recomendação pós-QA: manter XGS (como hoje), declarar
   a simplificação e corrigir o viés CIF/FOB (`imports_FOB = import_value −
   freight`; frete em `services`). Alternativa: conversão real por moeda do
   vendedor/comprador — exige mercado de divisas por par, fora do R3.
   **DECIDIDA (28/11/2026 ~18:40):** liquidação em **XGS**, com a
    simplificação declarada (não há mercado de divisas por par) e o viés
    CIF/FOB corrigido (`imports_FOB = import_value − freight`).

---

## 9. Referências

`specs/REWORK_spec_mestre.md` §1.3, §1.6, §3, §8, §12 ·
`docs/economy/rework/R1.md` (R1a sub-saldos, R1b Tesouro/orçamento, R1c caixa
próprio) · `docs/economy/rework/R2.md` + `R2_plano.md` (claims, saque atômico,
invariantes, contrato contábil, baselines) · `gdextension/src/sim/deposit.cpp`
(R2b1, saque) · `docs/economy/C1_balance_sheet.md` (Exterior `decomposed:false`)
· `docs/economy/price_formation.md` (D-092) · `docs/economy/port_design.md` ·
`docs/economy/C2c_real_fx.md` (câmbio/EMA) · `docs/economy/F_transport.md`
(frota/frete) · `docs/data/state_infrastructure.md` (convenção de
`edition`/`retrieved` das fontes) · `G:/opengs_tmp/qa_r3plano.md` (QA t213 e
re-QA focado t215, §rev2 — linha 7, gate `ΔM`, baselines, 9,6 bi).
