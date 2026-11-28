# R3 — Setor Externo: plano de implementação (rev1)

> **Base:** `main` `e96d7442` (merge do R2: bancos no default). Worktree
> `G:/projetos/opengs-wt-r3`, branch `rework/r3-externo`.
> **Spec:** `REWORK_spec_mestre.md` §1.3, §1.6, §3, §8 e §12 (R3 = "maior fase,
> sub-faseada"). **Constrói EM CIMA de:** `docs/economy/rework/R1.md` (caixa único
> + sub-saldos, Tesouro + orçamento regional, empresas com caixa próprio) e
> `docs/economy/rework/R2.md` (capital, depósitos de funding com claim,
> dividendo, resolução).
> **Decisões do dono já fechadas (não rediscutidas aqui):** o fantasma do setor
> externo morre — comércio país↔país real; preço mundial **emergente** (não
> tabela); balanço de pagamentos por país; `transport_cash` morre e o frete vai a
> quem transporta (integra com frota/R8); tarifas são fase política (o R3 deixa
> o gancho); trânsito terrestre/águas internacionais já anotados no spec
> (política); mercados regional → nacional (fricção/arbitragem) → mundo.
> **Status:** plano. Nenhuma linha de código de jogo nesta entrega.

---

## 0. O que esta fase entrega (e o que não entrega)

Entrega: (1) o fantasma deixa de ser contraparte de comércio; (2) troca real
país↔país para bens e serviços; (3) preço mundial medido das transações
executadas; (4) balança de pagamentos por país, auditável contra o ledger;
(5) frete pago ao dono da frota e fim do `transport_cash`; (6) camada nacional
como unidade de apuração e prioridade de atendimento.

Não entrega (fica para as fases nomeadas): tarifas como política (§11),
arbitragem por preço e piso = custo variável (R4), frota como empresa com caixa
próprio e parâmetros reais por modal (R8), blocos/acordos de passagem e
trânsito terrestre (diplomacia), mercado de câmbio de portfólio, títulos
externos além do que a C6 já tem.

---

## 1. Inventário do que existe hoje (medido)

### 1.1 O fantasma: quem é, onde compra, onde vende, quem liquida

`foreign_cash` é **um único escalar global** (`gdextension/src/sim/world_state.h:719`),
sem orçamento, sem dono e sem limite: pode ficar negativo para sempre
(`sim_core.cpp:1495`, comentário "pode ficar negativo por design"). Ele entra no
`money_total()` (`sim_core.cpp:550`) e no balanço como "Exterior"
(`balance.cpp:209-211`, `balance.cpp:392`; C1 §3 declara `decomposed: false`).

**Onde o fantasma PAGA (cria dinheiro contra a própria posição negativa):**

| Fluxo | Código | Regra do dia |
| --- | --- | --- |
| Renda externa de subsistência das famílias | `consumption.cpp:109` (soma) → `consumption.cpp:736` (`foreign_cash -=`) | `pop × 0,012 × min(índice de PIB PPP, 1)` (`sim_constants.h:529-530`) |
| Exportação de bens com `external_demand` declarada | `production.cpp:505-535`, redução em `:545` | teto = reserva ÷ 25 anos (piso 1 t/d) para minerais; base × aptidão para soja/algodão/madeira (`core/economy/geography_service.gd:980-981` e `:1700-1721`); **só bens que não são insumo de nenhum prédio ativo** (`production.cpp:472-508`) |
| Exportação de serviços | `services.cpp:16-53` (scratch + `foreign_cash -=`) | `supply × export_share × external_income_index`, preço × `competitiveness × (1 − tarifa)` (`services.cpp:421-426, 460-469`) |
| Capital estrangeiro de banco | `bank.cpp:931-936` | papel `foreign` do `banks.json` (C4/R2) |
| Título externo da C6 | `bank_crisis.cpp:139` | resgate de dívida com o setor externo |

**Onde o fantasma RECEBE (pouco):** dividendo de banco estrangeiro
(`bank.cpp:1057-1061`, `:1093-1097`), conversão de ouro contra reserva
(`exchange.cpp:947-952`), carteira externa da bolsa (`stock.cpp:626`), remessa da
resolução bancária (`bank_crisis.cpp:1880`).

**Quem liquida:** ninguém. O pagamento da renda externa e da exportação é um
débito no escalar — não há comprador com caixa, orçamento, país ou pedido. É
exatamente o "vazamento de −9,6 bi/ano" do spec §1.6.

### 1.2 `transport_cash` — puro sorvedouro

Dois créditos e **nenhum débito** em todo o núcleo:

- frete implícito da comida da região (`region.cpp:325-334`: `paid_food − firm_share` → `transport_cash`);
- penalidade de acesso do armazém (`storage.cpp:640-660`).

O saldo só cresce; é lido como caixa de firmas no balanço
(`balance.cpp:193`) e publicado no status (`status_cache.cpp:447`). Não tem dono,
não paga ninguém, não escolhe modal.

### 1.3 "Preço mundial" hoje: não existe

1. O preço nasce **na cidade** (`prices.cpp:181-225`): piso =
   `max(custo unitário, preço-base do catálogo)`, markup 8%→220%
   (`sim_constants.h:752-755`), convergência 5–6%/dia, e — quando houve
   importação no dia — o alvo é limitado pelo **CIF do dia** (`prices.cpp:211-214`).
2. A oferta internacional é o preço local do vendedor ajustado por
   `competitiveness(nation) = taxa/base` no float (`fx.cpp:80-98`) mais frete e
   tarifa, convertida pela taxa do comprador (`trade.cpp:1382-1395`).
3. O comprador só olha **12 vizinhos** (`trade_neighbors`) + as **8 ofertas mais
   baratas do globo** (`trade_external`, `world_state.h:636-637`), teto de 512
   embarques/dia (`sim_constants.h:848`).
4. O fantasma paga o preço **local** do exportador, sem deságio, sem frete e sem
   limite de quantidade além do teto `external_demand`.

Ou seja: existe uma *lista de ofertas* emergente, mas **nenhum índice de preço
mundial, nenhuma agregação por país e nenhuma contraparte com caixa**.

### 1.4 Liquidação hoje (comércio real entre cidades)

`trade.cpp:871` define `abroad = seller.nation != buyer.nation`; a liquidação da
comida (`:930-949`) e dos demais bens (`:1488-1514`) é idêntica:

```
comprador: firm_share (até o sub-saldo de firmas), gov_share (até o orçamento), savings_share
vendedor : firm_receive(valor de origem)            -> sub-saldo de firmas do vendedor
frete    : buyer.service_receive(frete)             <- o COMPRADOR paga a SI MESMO
tarifa   : buyer.government_budget += tarifa        <- limite regional (R1b), não caixa
```

Consequências relevantes: (a) **o frete não vai para quem transporta** — vai para
o setor de serviços do próprio comprador; (b) a importação cross-border **não
toca o `foreign_cash`** (o dinheiro vai para uma firma real); (c) a tarifa existe
como gancho (`fx.cpp:109-159`, com curingas `(compra, venda, produto)`, comando
`SetTariff` em `commands.cpp:30`) mas **não há dado carregado**: todas as tarifas
são 0 hoje.

### 1.5 Frota e frete (o que existe para ancorar o R8)

- Frota é **por nação** (`ws_.fleets`, `logistics.cpp:202-257`), sem caixa e sem
  dono econômico; reposição e combustível pagos pelo **orçamento público**
  (`logistics.cpp:600-651`).
- Capacidade consumida é a do **país vendedor** (`trade.cpp:900-919` e
  `:1456-1477`) — quem carrega é o vendedor.
- Frete unitário = `distância × (tarifa + combustível/t·km × preço do combustível
  + uso da frota/t·km)` (`freight.cpp:130-135`); comida paga só a tarifa
  (`freight.cpp:137-143`). Caminhão 0,10 + 0,00004 t/t·km; navio 0,02 + 0,000003;
  avião 0,80 + 0,0002 (`freight.cpp:47-55`).
- Spec §8 (R8) muda isso: frota no inventário da região, dono privado local,
  frete ao dono, parâmetros reais por modal, migração da frota nacional
  dividida por população.

### 1.6 Câmbio e o BoP embrionário

`exchange::tick` já calcula, por **moeda**, `exports[index] − imports[index]` a
partir de `city.export_value`/`city.import_value` (`exchange.cpp:582-603`) e usa
uma EMA (`kFxBalanceEmaDays`) como pressão do flutuante; fixo/banda defendem com
reservas de verdade (`exchange.cpp:626-693`). As reservas nascem de **regra
declarada** (`seed_reserves_from_imports`, `exchange.cpp:774-799`) — não há série
real de reservas no repositório. Isso é um proto-BoP **sem contrapartida
contábil**: não fecha, não separa renda de bens, e mistura exportação ao fantasma
com exportação real na mesma soma.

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

Decomposição (sonda de 30 d no pipeline simples, sem bootstrap/bancos —
`G:/opengs_tmp/r3/probe_external.json`):

- `Σ pop.external_income` = **12.527.207,69/dia**, exatamente igual ao Δ do
  `foreign_cash` dia a dia: nesse pipeline a renda de subsistência é **100%** do
  vazamento e a exportação ao fantasma é ~0 (os bens exportáveis são insumos de
  cadeias ativas → `production.cpp:506` os exclui).
- No mundo default a renda é a mesma fórmula, então os **~6,9 M/dia** restantes
  (19,45 − 12,53) são exportação de bens/serviços ao fantasma, dividendos de
  banco estrangeiro e capital estrangeiro do `banks.json`. **Estimativa por
  diferença, declarada** — a separação exata por fonte é o primeiro item do R3.0.
- `transport_cash` = **0,00** nesse pipeline (sem região/armazém). A magnitude no
  mundo default **não está instrumentada hoje** — também entra no R3.0.

Leitura: o fantasma é **a maior torneira de moeda endógena do jogo** (~19,4 M/dia
≈ 7,1 bi/ano em XGS, contra 6,53 bi de estoque total). Matá-lo de uma vez remove
12,5 M/dia de renda das famílias — é exatamente a ferida do R1a que não se
reabre.

### 1.8 Invariantes que o R3 não pode quebrar

| Invariante | Onde | O que o R3 tem de respeitar |
| --- | --- | --- |
| `firm_sub + service_sub == private_cash` por região | R1a (`sim_types.h:1991-2035`) | todo pagamento externo usa `firm_external_pay` (sub-saldo), nunca o pool |
| `money_total` conservado (+ `Ledger` fecha) | C1/R1b (`balance.cpp`) | novos agregados (frota, BoP) entram no ledger antes de contar como dinheiro |
| Tesouro é caixa, orçamento regional é limite | R1b | tarifa/royalty que forem ao Estado vão ao `nation_treasury`, via `treasury::` |
| `Σ claims == Σ D_f`; `M0_gross`, `broad` | R2 | frete/BoP não podem usar depósito sem `pay_city_liquid`/`withdraw` |
| alocação de moeda por nação fecha sem residual | R1b fix (`allocate_money`) | qualquer bolso novo entra na atribuição por moeda |

---

## 2. Modelo proposto

### 2.1 Camadas: regional → nacional → mundo

- **Regional** (não muda aqui): o preço se forma na cidade (`prices.cpp`); R4
  mexe no piso/arbitragem.
- **Nacional** (nova, R3a): a nação é a **unidade de apuração** e tem prioridade
  de atendimento. Regra: primeiro o país resolve seus déficits/superávits
  internos (frete interno, sem tarifa); só o **resíduo** (superávit exportável,
  déficit não atendido) vai à camada mundial. Hoje um comprador estrangeiro
  remoto pode ganhar de um comprador doméstico por CIF; a partir do R3a, não.
  Publica `national_balance[nation][product]` (informativo; a arbitragem por
  preço é R4).
- **Mundo** (R3c): matching país↔país (§2.2), preço mundial emergente (§2.3).

### 2.2 Matching país↔país determinístico

Uma passada por (produto, dia), sempre com chaves inteiras ordenadas:

1. **Ofertas** por país: `Σ` dos excedentes das cidades acima da própria
   cobertura (`sellable = stock − need`), ao **preço local do dia ×
   `competitiveness`** (mesma expressão de hoje, `trade.cpp:1382-1383`).
2. **Pedidos** por país: déficit até a cobertura-alvo (`inventory_cover_days`),
   limitado pelo **caixa real** do comprador: `firm_sub + claim_liquid`
   (`sim_types.h:2043-2064`), com o teto de bem essencial do R1a preservado.
3. **Escada de ofertas** do dia: todas as (oferta, comprador) ordenadas por custo
   entregue = `origem + frete + tarifa(0 até a fase política)`, desempate por
   `(produto, nação vendedora, cidade vendedora, nação compradora, cidade
   compradora)`. Ordem estável, nunca `unordered_map` (lição S16/A2).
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
parâmetros).

### 2.3 Preço mundial emergente — de quê exatamente

> **`world_price[p][d]` = média ponderada por volume dos preços unitários CIF das
> transações internacionais de `p` executadas no dia `d`** (valor FOB + frete +
> tarifa, na âncora XGS). Sem transação no dia: o índice carrega o último valor
> com `carried:true` e a **idade em dias** publicada — nunca interpolar na
> ausência. Publica também `p10/p90` (dispersão), `volume_t` (cobertura do
> índice) e `world_price_ma30` (o que as decisões usam).

Isso é a medida de *unit value* do comércio real: emerge do matching, não de
tabela, e é auditável — cada parcela do índice é uma transação do ledger.
O índice **não** reescreve preço local (a convergência continua pelo CIF cap de
`prices.cpp:211-214`); ele é informativo no R3 e passa a alimentar as tarifas e a
política depois.

### 2.4 Liquidação: moeda e caixa

- **Unidade de conta e liquidação = âncora XGS**, como hoje: `competitiveness`
  aplica o efeito real do câmbio ao preço do vendedor e `fx_rate` só converte o
  preço exibido (`trade.cpp:1382-1395`). O R3 **declara** essa simplificação (não
  há mercado de divisas por par) e o BoP é apurado em XGS.
- **Caixa do comprador**: `firm_external_pay` (sub-saldo de firmas + claim
  sacável do R2). Nunca o pool inteiro, nunca `bank.deposits` direto.
- **Caixa do vendedor**: `firm_receive` na cidade vendedora (mantém
  `firm_sub + service_sub == private_cash`).
- **Frete**: dono da frota (§2.5).
- **Tarifa**: zero por default; quando a fase política ligar, vai ao
  `nation_treasury` (caixa real), **não** a `government_budget` (limite) — é a
  correção de contrato que o R1b já ensinou.
- **Câmbio/defesa de banda**: intocado; o BoP só troca a *fonte* do fluxo que
  alimenta a EMA (§2.6).

### 2.5 Frete pago ao dono da frota (R3b, ancorado no R8)

Hoje: `buyer.city->service_receive(freight)` (`trade.cpp:944`, `:1500`) — o
comprador paga a si mesmo. Proposta do R3b, **provisória e declarada**, sem
preemptar o R8:

```
frete = distância × (tarifa + combustível + uso)         (freight.cpp:130-135)
quem paga:  comprador  -> firm_external_pay(frete)
quem recebe: nação da frota que transportou (hoje: o vendedor, trade.cpp:900-919)
             rateado entre as REGIÕES dessa nação por população simulada
             (regra declarada, determinística) -> firm_receive
```

Por que rateio por população e não um bolso novo: o R8 vai dar à frota um dono
(frota no inventário da região, empresa de logística), e a migração declarada do
spec §8 já divide a frota nacional por população. Criar agora um `fleet_cash`
nacional seria um sorvedouro novo (o problema do `transport_cash` de novo); o
rateio mantém o dinheiro no setor privado das regiões e morre no R8, quando o
dono da frota passa a receber direto. `transport_cash` morre: os dois créditos
(`region.cpp:334`, `storage.cpp:659`) passam a usar o mesmo destino, e o saldo
existente é **migrado** pela mesma regra (a soma conserva; o agregado sai de
`money_total` e do `balance.cpp:193` no mesmo commit).

### 2.6 BoP por país (R3e)

Contas por nação, por dia, em XGS (anel + MA30 no save):

| Conta | Linhas | Fonte no núcleo |
| --- | --- | --- |
| Corrente | bens (FOB exp/imp), serviços, **frete** (recebido/pago), renda (dividendos/juros de banco, safra externa), transferências (renda de subsistência, provisória) | liquidação do dia + `bank::pay_dividends` + `credit_households` |
| Capital/financeira | IDE de grupos (origem estrangeira), carteira, cross-border bancário (papel `foreign`, leilão do R2c), charter | `actions.cpp` (`foreign:`), `bank.cpp`, `bank_crisis.cpp` |
| Reservas | Δ reservas **por moeda** (`FxState.reserves`, inclui ouro) | `exchange::tick` |

Identidade publicada: `CA_n + KA_n + ΔR_n = 0`, onde `ΔR_n` é a variação de
reservas atribuída. **Moeda compartilhada** (EUR, XOF, XCD, dólarizados): as
reservas são por **moeda**, não por país — a nação publica sua conta corrente e
de capital e a linha de fechamento `union_settlement_n` (residual explicado); a
união fecha contra `ΔR_c`. Nada rateado por palpite (mesma regra da C1 §3).

**Câmbio**: `exchange.cpp:582-603` passa a ler `CA_c = Σ_n CA_n` da moeda (mesma
EMA, mesmos parâmetros) em vez de somar `export_value/import_value` das cidades —
que hoje misturam exportação ao fantasma com exportação real. Gate: com a flag
off, byte-idêntico; com a flag on, o mundo muda e cria baseline novo.

### 2.7 Renda externa de subsistência: provisório declarado, com teto

O spec §1.1 já a classifica como **provisório documentado, removido na fase
política**. O R3 não a mata junto com o fantasma (seria a ferida do R1a: 12,5
M/dia de renda das famílias), mas:

1. vira linha explícita do BoP (`transfers_received`, `unrequited: true`);
2. publica `grant_share_of_money` (renda ÷ `money_total`) no status;
3. ganha teto **declarado**: se a posição externa acumulada (`−foreign_cash`)
   passar de `external.position_cap_multiple × money_total`, a renda é
   escalonada proporcionalmente (regra de balanceamento, não dado observado);
4. `external.grant_sunset` (default **false**) desliga a renda — é o interruptor
   da fase política, com o mundo do R3 já pronto para viver sem ela.

### 2.8 Tarifas: o gancho que já existe

`tariff_rate(buyer, seller, product)` com curingas e `SetTariff` já estão no
núcleo (`fx.cpp:109-159`, `commands.cpp:30`) e são aplicados na oferta
(`trade.cpp:1384-1389`) e nos serviços (`services.cpp:423-426`). O R3 só troca o
destino da receita (Tesouro, §2.4) e **publica a alíquota efetiva por par** no
BoP. Dado real de tarifa (WITS/TRAINS) e a decisão do jogador são fase política.

---

## 3. Contrato contábil ponta a ponta (no papel)

Lição do R2: cada agregado citado tem de ser conferível contra o ledger real —
identidade que passa pelo motivo errado não vale. Símbolos:

| Símbolo | Definição | Onde |
| --- | --- | --- |
| `S_n` | caixa privado da região: `Σ City.private_cash` (com `firm_sub`/`service_sub`) | R1a |
| `T_n` | `nation_treasury[nation]` — caixa real | R1b |
| `B_n` | `Σ bank.cash` + `Σ D_l` + `Σ D_f` (claims) | R2 |
| `X` | `foreign_cash` (posição do resto do mundo; `X ≤ 0`, `−X` = crédito concedido) | hoje |
| `R_c` | `FxState.reserves[c]` (unidades da âncora) + ouro | C2b2 |
| `M` | `money_total()` | C1 |

`M = Σ S_n + Σ T_n + Σ bank.cash + X + (transport_cash, enquanto existir)`.

Ciclo de uma exportação (A vende 100 t a B; `V` = valor FOB, `F` = frete,
`t` = tarifa):

| # | Evento | ΔS_A | ΔS_B | ΔT | ΔX | ΔR | ΔM | Checagem |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | Ordem: B reserva caixa (sem dinheiro criado) | 0 | 0 | 0 | 0 | 0 | 0 | só leitura de `firm_sub + claim` |
| 2 | Embarque: estoque A → trânsito | 0 | 0 | 0 | 0 | 0 | 0 | estoque não é dinheiro |
| 3 | B paga FOB: `firm_external_pay` → `firm_receive` em A | +V | −V | 0 | 0 | 0 | **0** | `Σ S` conserva; sub-saldos fecham |
| 4 | Frete: B paga ao dono da frota (regiões de A, §2.5) | +F | −F | 0 | 0 | 0 | **0** | `frete_pago == frete_recebido` ao centavo |
| 5 | Tarifa (só com política ligada): B → Tesouro | 0 | −t | +t | 0 | 0 | **0** | via `treasury::`; **não** é despesa |
| 6 | Fechamento do BoP | — | — | — | — | — | 0 | `CA + KA + ΔR = 0` por nação/moeda |
| 7 | Defesa cambial (se houver): BC vende reserva e destrói moeda local | 0 | 0 | 0 | 0 | −r | **−r** | `emission_today` registra −r; identidade C1 já confere |
| 8 | Renda de subsistência (provisório): fantasma → famílias de B | +12,5 M/dia | | | −12,5 M/dia | 0 | **0** | `X` fica mais negativo; linha do BoP |
| 9 | Dividendos de banco estrangeiro: banco → `X` | 0 | 0 | 0 | +D | 0 | **0** | `X` melhora |

Gates bloqueantes (todos por dia, no harness):

1. `money_total` antes == depois em **toda** sub-fase; `financial_sum == 0` com
   os agregados novos declarados (frota/BoP não são dinheiro);
2. `Σ frete_pago == Σ frete_recebido` e `Σ frete == Σ (Δ caixa privado dos donos)`;
3. `Σ S_n` conservado em cada transferência país↔país (linhas 3–4);
4. BoP: `CA_n + KA_n + ΔR_n == 0` e `Σ_n CA_n == Σ_c CA_c` (a soma por país é a
   soma por moeda — nenhum resíduo escondido);
5. `ΔR_c` do BoP == `Δ reserves` do `exchange::tick` (fonte única);
6. tarifa: `Σ tarifa == ΔT` do dia (nada em `government_budget` sem reconcile);
7. migração do `transport_cash`: `ΔM == 0` no dia da migração;
8. `firm_sub + service_sub == private_cash` após cada liquidação (amostra por
   cidade, 819 cidades);
9. `Σ claims == Σ D_f` intacto nos pagamentos que sacam depósito.

---

## 4. Sub-fases, flags e gates

Bloco único `rework.external` (mesma convenção de `rework.banks`): cada flag
desligada mantém o mundo **byte-a-byte** anterior (save, status e digest).
Baselines **encadeados**: o OFF de cada sub-fase é o ON da anterior.

| Sub-fase | Flag (`external.*`) | O que muda | Baseline/gate |
| --- | --- | --- | --- |
| **R3.0** instrumentação | `probe` (só leitura) | sonda por fonte do fantasma, `transport_cash`, frete pago/recebido, unit values export/import, capacidade de frota usada, por país/dia; neutralidade provada (sha com e sem sonda) | OFF = `362e6135…` (10 d) e `711c1ff8…` (365 d) **bit a bit** |
| **R3a** camada nacional | `national_layer` | apuração por país; doméstico antes de exportar; `national_balance` publicado; exportação ao fantasma fica **depois** do clearing interno | OFF = sonda ON; ON: 0 violações, comida ≥ baseline, 365 d |
| **R3b** frete ao dono + `transport_cash` morre | `freight_owner` | frete → regiões da nação da frota (rateio por população, declarado); créditos do `transport_cash` redirecionados; bucket migrado e removido de `M`/balanço | gates §3 linhas 2, 4, 7; 365 d; **R8 substitui o rateio** |
| **R3c** comércio mundial de bens | `world_trade` | matching país↔país; fantasma **sem** demanda de bens (`external_demand` deixa de vender); `world_price`/`ma30`/`p10/p90`/`cobertura` publicados; teto 512/dia → capacidade real | gate de comida e de falências/hibernações vs R3b; moeda conservada; 90/365 d |
| **R3d** serviços e renda externa | `services` + `grant` | exportação de serviços com comprador real; renda de subsistência vira linha do BoP com teto (`position_cap_multiple`) e `grant_sunset=false` | 365 d com e sem `grant_sunset` (o mundo tem de sobreviver aos dois) |
| **R3e** BoP + câmbio | `bop` | BoP por país/moeda fechando (§2.6); EMA do câmbio lê `CA_c` | identidade §3.4–3.5; 90/365 d; comparar desvalorizações/defesas |
| **R3f** fechamento | todas `true` | default do jogo; baselines novos 10/90/365; `-Tier pr` e `-Tier nightly` | R2 §10 como modelo |

Ordem de dependência: R3.0 → R3a → R3b → R3c → R3d → R3e → R3f. R3b pode ser
adiantado (é independente de R3c e já fecha o `transport_cash`).

---

## 5. Riscos e mitigações

| # | Risco | Por que dói | Mitigação |
| --- | --- | --- | --- |
| 1 | **Importador pequeno** (VCT, SAH, TTO, JOR, QAT, SOM) perde o fornecedor fantasma | é a ferida do R1a; comida 0,96→0,00 em 365 d já foi vista | a renda de subsistência **não** morre no R3; gate por país (nenhuma nação abaixo do baseline do R3b), medido a cada sub-fase |
| 2 | **Exportador de commodity sem comprador real** perde receita | hoje o fantasma compra bens que *ninguém usa* (`production.cpp:506`); a receita era moeda criada | declarar a perda no baseline; a receita real vem do déficit real de outro país; medir hibernações e falências |
| 3 | Moeda endógena: a renda de subsistência é 0,19%/dia de `M` | sem teto, o R3 "fecha a torneira" só pela metade | `position_cap_multiple` + `grant_share_of_money` publicado + gate de drift |
| 4 | Preço mundial instável (unit value diário) | G1 já mostrou chips/preços sensíveis a markups | publicar MA30 + p10/p90 + cobertura; R3 **não** realimenta o preço local |
| 5 | Interação com o **bootstrap G2** | plantas semeadas por produtores reais perdem a receita fantasma; R1c matou os aportes automáticos | medir aportes/cobertura do bootstrap antes × depois; gate de falências ≤ 3 |
| 6 | Frota como novo sorvedouro | `transport_cash` foi exatamente isso | frete vai a caixa existente (regiões), nunca a bolso sem gasto; R8 troca o rateio por dono real |
| 7 | BoP × câmbio duplo-contando | `export_value/import_value` já alimentam a EMA | uma fonte só: BoP substitui a EMA, nunca soma; gate de equivalência no OFF |
| 8 | Reservas por moeda ≠ por país | euro/zona CFA/dolarizados | linha `union_settlement` declarada, sem rateio por palpite |
| 9 | Determinismo do matching | ordem de `unordered_map` já causou divergência (A2/S16) | chaves inteiras, `stable_sort`, redução serial em ordem fixa |
| 10 | Tesouro × orçamento (tarifa) | R2c mostrou que cortar limite não é despesa | tarifa entra por `treasury::`, com abertura de contadores acompanhando |
| 11 | Save/migração | novos anéis e caixas | save aditivo (v45), OFF sem chave, load não semeia, round-trip testado |
| 12 | Países sem dado/`no_data` | não inventar | `unserved`/`no_data` explícito no status; fallback declarado |

---

## 6. Dados reais necessários (fonte citável + fallback)

| Dado | Uso | Fonte | Fallback declarado |
| --- | --- | --- | --- |
| Matriz de comércio bilateral por produto | semear **direção** de fluxo e validar o matching | CEPII **BACI** (HS6), UN Comtrade, WITS | nenhum comércio semeado: matching calculado do déficit/superávit do próprio mundo |
| Unit values / preços de commodity | calibração inicial e conferência do `world_price` | UN Comtrade (unit value), World Bank **Pink Sheet**, UNCTAD | preço-base do `goods.json` (âncora XGS) |
| Frete e logística | custo por t·km, multiplicador de infraestrutura | UNCTAD **Review of Maritime Transport**, World Bank **LPI**, IEA (combustível/t·km) | constantes atuais de `freight.cpp:47-55` (calibração declarada; R8 refina) |
| Serviços (transporte, viagens, outros) | export/import de serviços | WTO/IMF BoP (EBOPS), `services.json` atual | `export_share` do `services.json` |
| Renda primária e IDE | linha de renda do BoP | IMF BoP, UNCTAD FDI, BIS locational banking | 0 declarado (nada de número inventado) |
| Reservas internacionais | validar `seed_reserves_from_imports` | IMF **IFS** (reserve assets, ouro) | regra atual (`exchange.cpp:774-799`), declarada |
| Tarifas | fase política (R3 só o gancho) | WITS/**TRAINS**, WTO Tariff Download | 0 (hoje) |
| Frota por modal (R8) | capacidade real | UNCTAD fleet by flag, IEA vehicle stock | `init_fleets` por população (`logistics.cpp:222-231`) |

Regra do projeto mantida: **sem fonte citável, `no_data` visível** — nunca um
número digitado à mão. Todo default acima é "default de balanceamento declarado"
no `rework.json`.

---

## 7. Esforço por sub-fase (engenheiro-dia, sem QA)

| Sub-fase | Modelo/dados | C++ + testes | Medição | Total |
| --- | --- | --- | --- | --- |
| R3.0 | 0,5 | 1 | 0,5 | **2** |
| R3a | 0,5 | 2 | 1 | **3,5** |
| R3b | 0,5 | 1,5 | 0,5 | **2,5** |
| R3c | 1,5 | 4 | 1,5 | **7** |
| R3d | 0,5 | 2 | 1 | **3,5** |
| R3e | 1 | 2,5 | 1 | **4,5** |
| R3f | 0,5 | 0,5 | 1,5 | **2,5** |
| **Total** | | | | **≈ 25,5** |

Ritmo esperado: 4–6 semanas com QA independente (tier `pr` por sub-fase,
`nightly` no fechamento), respeitando os 365 d (≈ 725 s por rodada no debug).

---

## 8. Decisões pendentes do dono (não bloqueiam o R3.0/R3a)

1. **Teto da posição externa**: `position_cap_multiple` (recomendo teto em
   múltiplo de `money_total`, com escalonamento da renda) — ou posição ilimitada
   até a fase política?
2. **Rateio provisório do frete** por população da nação da frota até o R8
   (recomendado) — ou criar já um `fleet_cash` por nação?
3. **Reservas em moeda compartilhada**: linha `union_settlement` por país
   (recomendado) — ou rateio das reservas por PIB/população (inventa número)?
4. **Liquidação em XGS** (recomendado, como hoje) — ou conversão real por moeda
   do vendedor/comprador (exige mercado de divisas por par, fora do R3)?

---

## 9. Referências

`specs/REWORK_spec_mestre.md` §1.3, §1.6, §3, §8, §12 ·
`docs/economy/rework/R1.md` (R1a sub-saldos, R1b Tesouro/orçamento, R1c caixa
próprio) · `docs/economy/rework/R2.md` + `R2_plano.md` (claims, invariantes,
contrato contábil, baselines) · `docs/economy/C1_balance_sheet.md` (Exterior
`decomposed:false`) · `docs/economy/price_formation.md` (D-092) ·
`docs/economy/port_design.md` · `docs/economy/C2c_real_fx.md` (câmbio/EMA) ·
`docs/economy/F_transport.md` (frota/frete).
