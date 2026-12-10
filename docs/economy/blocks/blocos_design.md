# Blocos econômicos — desenho de modularização

**Data:** 2026-12-09 · **Repo:** `G:/projetos/opengs-game` (MAIN, HEAD `350c411e`, R6 recém-mergeado) · **Natureza:** SÓ DESENHO. Nenhum arquivo do repo foi alterado; nenhum teste foi rodado.
**Fontes:** `G:/projetos/opengs-icons-private/specs/REWORK_spec_mestre.md`; `GAME_STATE.md` (D-132…D-136, H1a); `docs/economy/rework/ROADMAP_status.md`; código em `gdextension/src/**`; `docs/testing/{cpp_unit_tests,tiers,test_inventory}.md`; sonda `G:/opengs_tmp/r6/postmerge2_off10.*`.

> **Regra de honestidade deste documento.** Todo número abaixo é **medido** ou **declarado no código/doc** e vem com a origem. O que é estimativa está marcado como estimativa. O que o código ainda não tem está dito como ausente.

---

## 0. Resumo executivo

A economia já é **faseada por arquivo** (`sim_day.cpp` chama ~35 `core.phase_*` em ordem fixa), mas não é **modular**: todas as fases leem e escrevem o mesmo `WorldState` (326 linhas de campos) e o mesmo `City` (~300 campos), e o `SimCore` concentra 367 ocorrências de `SimCore::` e ~1.350 linhas de scratch. O que falta é **fronteira declarada, dono por campo e teste isolado**.

Proposta:

1. **Kernel** (ordem do dia, invariantes, save, status, definições) + **9 blocos econômicos** em `gdextension/src/sim/blocks/<bloco>/`, cada um dono de fases, arquivos, estado e um **conjunto de escrita congelado**.
2. **Contrato v1 (obrigatório):** pasta + dono + fases + `writes.json` congelado + fixture de bloco. As fases continuam métodos públicos de `SimCore` (sem abrir membros privados), e o contrato é provado por um **teste de contrato por diff de save**.
3. **Contrato v2 (opcional, só onde paga):** `io.h` com views (`std::span`) e entrada livre por bloco. Não é pré-requisito para o objetivo do dono.
4. **Pirâmide de testes:** unit C++ (s) → bloco C++ (ms–2 s) → mundo 10 d (~2 min) → gate 90/365 d (só release/nightly).
5. **~33 passos** curtos (+folga para imprevistos → ~43), cada um com build + `sim_unit_tests` + **10 d default (flags R6 OFF) byte-idêntico ao pai** (`498bd2fd` no HEAD). Nenhum passo muda lógica, dado, save, `project.godot` ou UI.

O ganho que o dono pediu — *validar uma mudança de mercado em segundos* — vem do **passo F0.2** (fixture de 3 cidades), não da extração de arquivos. Por isso a ordem coloca **teste antes de mover**.

---

## 1. Diagnóstico: onde está o custo e onde está o emaranhado

### 1.1 Tamanho real (medido em 2026-12-09, `(Get-Content).Count`)

| Item | Arquivos | Linhas |
|---|---:|---:|
| `gdextension/src/sim/**` (núcleo C++) | 139 | **83.095** |
| `gdextension/src/sim/save/**` | 6 | 6.293 |
| `gdextension/src/edge/**` (fachada/status) | 14 | 6.443 |
| `gdextension/src/economy_sim.cpp` (fachada Godot) | 1 | **12.924** |
| `gdextension/tests/**` (doctest) | 59 | 22.449 |
| TUs de `opengs_sim` no `CMakeLists.txt` | — | **72** |

Maiores arquivos do núcleo: `trade.cpp` **4.375**; `sim_types.h` **3.579**; `bank.cpp` **2.813**; `save_state.cpp` **2.624**; `sim_core.cpp` **2.468**; `consumption.cpp` **2.423**; `services.cpp` **2.387**; `world_state.h` **2.215**; `power/grid.cpp` **2.044**; `crisis.cpp` **1.841**.

Estado compartilhado:

- `City` (`sim_types.h:2166-3089`): **~300 linhas de campos** + métodos de caixa (2299-2730). `Pop` tem 343 linhas (727-1070); `Building`, 190 (338-528); `Market`, 9 campos contíguos (196-218).
- `WorldState` (`world_state.h:1324-3430`): **~326 linhas de campos** + `Snapshot` (3430+). O `Snapshot` é o mecanismo de reversão do tick e precisa listar **todo** estado persistente.
- `SimCore` (`sim_core.h`, 1.584 linhas): **367 ocorrências de `SimCore::`** nos `.cpp` (definições e qualificações); scratch em `sim_core.h:1378` (`open_prices_`), `1437` (`food_plans_`), `1498-1524` (arrays B2B), `1561` (`arb_stats_`).

### 1.2 O gate de mundo é dominado pelo boot, não pelos dias

Medições existentes:

| Rodada | Build/flags | Tempo | Origem |
|---|---|---:|---|
| c1 **10 d** default (flags R6 OFF) | DLL **debug**, `--r5-diag` | **99,9 s** | `G:/opengs_tmp/r6/postmerge2_off10.out` |
| c1 **365 d** ON (IA) | medição D-131 | **137,35 s** | `GAME_STATE.md` D-131 |
| c1 **90 d** (sentinela `pr`) | build de sentinela | **39 s** | `docs/testing/tiers.md` |

As três não são comparáveis entre si (build, flags e threads diferentes), mas o par **10 d ≈ 100 s** e **365 d ≈ 137 s** mostra a ordem de grandeza: **semear 849 cidades / 179 nações / 41.085 plantas custa ~90 s; cada dia custa ~0,1 s**. O gate de 20 min que o dono sente é quase todo **boot + debug**, não simulação. Consequência de desenho: **teste de bloco não pode inicializar o mundo real**; tem de montar um mundo mínimo.

### 1.3 O emaranhado, medido por uso de campo (contagem de ocorrências no `.cpp`)

Contagem textual (não prova de linha, mas mostra o centro de gravidade). Colunas: mercado, pop, região, dinheiro, banco, Tesouro, energia, frota, grupos.

| Arquivo | mercado | pop | região | dinheiro | banco | Tesouro | energia | frota | grupos |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `sim_core.cpp` (kernel) | 23 | 61 | 53 | 28 | 28 | 40 | 29 | 16 | 58 |
| `trade.cpp` | 73 | 9 | 0 | 18 | 0 | 0 | 27 | **93** | 0 |
| `grid.cpp` (energia) | 7 | 0 | 1 | 0 | 0 | 0 | **241** | 0 | 12 |
| `banks/crisis/central_bank` | 1–2 | 2–4 | 0–2 | 5 | **55–95** | 5–9 | 0–3 | 0 | 30–56 |
| `services.cpp` | **114** | 23 | 0 | 27 | 1 | 0 | 4 | 0 | 0 |
| `consumption.cpp` | 62 | **268** | 9 | 9 | 0 | 3 | 0 | 0 | 0 |
| `labor_day.cpp` + `wages.cpp` | 1 | **200** | 0 | 14 | 1 | 0 | 5 | 0 | 0 |
| `logistics.cpp` | 15 | 1 | 0 | 1 | 0 | 0 | 0 | **108** | 0 |
| `production.cpp` | 52 | 0 | 3 | 1 | 0 | 0 | 9 | 0 | 0 |
| `informal.cpp` + `dissatisfaction.cpp` + `mortality.cpp` | 1 | **164** | **94** | 4 | 0 | 0 | 7 | 0 | 2 |
| `property/region` | 0–1 | 0–1 | **89–195** | 0–3 | 0 | 0 | 0 | 0 | 0 |

As duas linhas de Pessoas foram medidas no arquivo ÚNICO do pai (2026-12-09). Hoje o conteúdo está em `blocks/people/labor_day.cpp` + `wages.cpp` (F6.2) e `informal.cpp` + `dissatisfaction.cpp` + `mortality.cpp` (F6.3); o corte não muda a soma das ocorrências por família de campo.

Interpretação: os blocos já existem **de fato** (poucos arquivos tocam cada família de campos), mas não **de direito** (nenhum header declara o contrato, e vários arquivos tocam tudo um pouco).

### 1.4 Cinco problemas estruturais (por que "modularizar" não é só mover arquivo)

1. **Estruturas monolíticas.** `City` e `WorldState` são structs únicas. Não dá para "dividir por bloco" sem sub-structs — o que mudaria **todos** os call sites e o save. Nesta fase: **não dividir structs**.
2. **Kernel e blocos no mesmo objeto.** `SimCore` é orquestrador (`tick_day`), dono de scratch e implementação de fases. Sem separar scratch por bloco, extrair um bloco leva junto 1.350 linhas de estado.
3. **Estado depende de bloco.** `City::claim_liquid()` chama `deposit::liquid_city` (`sim_types.h:2320`), `City::firm_pay` chama `deposit::withdraw_city` (`:2596`). O struct de estado conhece o bloco de bancos — layering invertido. Não se conserta movendo arquivo; registre e conviva.
4. **Fechamento transversal.** `prologue`, `phase_reset`, `phase_accounting`, `phase_invariants`, `Snapshot`, save e status tocam **todos** os blocos. Eles não pertencem a bloco: pertencem ao **kernel/contrato**.
5. **Efeitos globais e ordem de iteração.** `std::getenv("OGS_BANK_TRACE")` em caminho quente (`sim_day.cpp:23`, `City::firm_pay`), somas em ponto flutuante que dependem da ordem (comentário em `world_state.h:23-28`), e save que depende da **ordem de inserção** de chaves (`save/save_internal.h:1-12`: "não reordene nada").

---

## 2. Mapa de módulos

### 2.1 Convenções (valem para todos os blocos)

1. **Um dono por campo.** Cada campo persistente tem **um bloco escritor** (ou o kernel). Leitores são livres. Quando dois blocos precisam escrever o mesmo campo (ex.: `market.stock`), o bloco dono expõe **funções de movimento** (`market::add_stock`, `market::take_stock`) e o write-set congela a direção e a conservação.
2. **Porta = fase.** O ponto de entrada é a fase já existente (`SimCore::phase_x`), que passa a viver no TU do bloco. Sem mudar assinatura, sem abrir membro privado.
3. **Scratch não persistido.** Estado de trabalho do bloco sai de `SimCore` para `blocks/<b>/scratch` (membro de `SimCore`), **fora** do save e do `Snapshot`.
4. **Contrato congelado.** `writes.json` por bloco lista os caminhos de save que a fase pode alterar. Teste de contrato reprova qualquer escrita fora da lista.
5. **Sem chamada cruzada nova.** Bloco pode chamar o kernel (ledger, invariantes, save) e as funções públicas do próprio bloco. Chamada a outro bloco só pela porta declarada na tabela §2.6.
6. **Ordem do dia intocada.** `sim_day.cpp` continua a única fonte da ordem.

### 2.2 Kernel (não é bloco)

Arquivos: `sim_day.cpp`, `sim_core.cpp` (prologue/reset/accounting/invariants/snapshot/índices/money_total), `save*`, `edge/*`, `definitions_loader`, `commands.cpp`, `actions.cpp`, `ai/*` (orquestração), `balance.cpp` (leitura de balanço), `profiling.*`.

Responsabilidades: ordem do dia, retrato/reversão, invariantes, ledger (`money_total`, `check_invariants`), save/load, status, definições e o **fechamento** (`phase_accounting`), que é transversal por natureza. O kernel **não é extraído** nesta fase; ele é o contrato que os blocos usam.

### 2.3 Tabela geral dos 9 blocos

| # | Bloco | Fases (arquivo:linha) | Estado dono | Publica (status) |
|---|---|---|---|---|
| B1 | **Pessoas & Trabalho** | `phase_demography` (blocks/people/demography.cpp:122), `phase_labor` (blocks/people/labor_day.cpp:23), `phase_strata` (blocks/people/strata.cpp:681), `phase_migration` (blocks/people/migration.cpp:747), `phase_social` (blocks/people/dissatisfaction.cpp:171) | `City.pop` (Pop), `City.region` (Region), `CohortCell` | `cities[].population`, `pop`, `labor`, `informal`, `dissatisfaction`, `mortality` |
| B2 | **Consumo & Cesta** | `phase_income` (blocks/consumption/income.cpp:32), `allocate_maslow` (blocks/consumption/maslow.cpp:27), `consume_*` (blocks/consumption/consume.cpp) | `Pop` spend/consumption/satisfaction; `service_markets[].pop_demand` | `pop` (spend/needs), `service_sectors` |
| B3 | **Produção & Plantas** | `phase_production` (production.cpp:102), `phase_raw` (:1273), `phase_efficiency` (efficiency.cpp:370), `phase_plant_maintenance` (industry_investment.cpp:357), `tick_construction` (construction.cpp:487) | `Building`, `ConstructionProject`, `Deposit` | `buildings`, `production`, `industry` |
| B4 | **Mercado & Comércio** | `phase_trade` (trade.cpp:4356), `trade_food` (:829), `trade_goods` (:1972), `phase_national` (:2559), `trade_national` (:2713), `phase_world` (:2964), `trade_world` (:2968), `trade_b2b_contracts` (:315), `trade_arbitrage` (:3692), `phase_prices` (prices.cpp:45), `phase_clamp` (:218) | `City.markets[125]`, `City.imported/exported/import_price/tariff_revenue`, `WorldState.in_transit`, `world_price`, `last_orders` | `products`, `light`, `trade_log`/`trade_orders`, `tariffs` |
| B5 | **Dinheiro, Bancos & Tesouro** | `phase_credit` (monetary.cpp:389), `phase_monetary` (:381), `phase_fiscal` (fiscal.cpp:18), `phase_fx` (fx.cpp:18), `phase_bank_deposits` (sim_core.cpp:486), `bank_crisis::phase` (sim_day.cpp:291), `stock::phase` (:279), `bop::close_day` (:316) | `Bank`, `Group.cash`, `DepositInsurance`, `MonetaryState`, `FxState`, `StockExchange`, `nation_treasury`, `City` cash | `banks`, `treasury`, `central_bank`, `stock`, `balance`, `currencies` |
| B6 | **Energia** | `phase_power` (power/grid.cpp:455), `phase_power_settle` (power/retail.cpp:48), `phase_power_settle_plant_cash` (:336), `post_power_fuel_demand` (grid.cpp:1987) | `power_cities`, `power_plants`, `power_grids`, `interconnects`, `power_cash`, `energy_companies` | `power` (`get_power_status`) |
| B7 | **Agricultura & Armazenagem** | `phase_agriculture` (agriculture.cpp:533), `phase_storage` (storage.cpp:435) | `CropPlan`/índices, `StorageSite`, `City.agri_*` | `agriculture`, `storage` |
| B8 | **Frete & Logística** | `phase_arrival` (logistics.cpp:775), `phase_fleet` (:823), portos/frotas (`init_fleets` :445), `settle_freight` (sim_core.cpp:186), `settle_transport_fee` (:214) | `WorldState.fleets`, `ports`, `in_transit` (ciclo de vida), `Fleet` | `ports`, `nations[].fleet`, `trade_log` |
| B9 | **Crise & Investimento** | `phase_crisis` (crisis.cpp:1835), rota de lucro/dividendos (`investment.cpp:149`), `industry_investment_monthly` (industry_investment.cpp:544) | `Building.crisis_*`/`mothball`, `Group` distribuição, contadores de crise | `crisis`, `investment`, alerts |

> **IA** (`sim/ai/*`, `ai_brain.cpp`) não é bloco econômico: é **cliente de leitura** (monta `AiView` e emite comandos). Ela lê os blocos e escreve `commands`/`actions`; não entra na ordem de extração, mas os blocos precisam publicar views estáveis antes de a IA mudar.

### 2.4 Cartões de bloco (contrato por tick)

Legenda: **Lê** = campos que consome; **Escreve** = campos que pode alterar no tick; **Não escreve** = o que o teste de contrato deve proibir.

**B1 Pessoas & Trabalho.** Lê: `Building.jobs/wage/workers`, `City.markets[food].price`, `City.service_markets[]`, `City.housing/land`, `City.power_industry_factor`, `power_service_factor`. Escreve: `Pop` (employment, labor force, wages, income, strata, satisfaction, dissatisfaction, mortalidade), `Pop.cohorts`, `Region.*`, fluxos de migração, `informal_*`. Não escreve: `markets[].stock/price`, caixa, `buildings[].revenue`.

**B2 Consumo & Cesta.** Lê: `Pop` renda/estratos/poupança, `markets[].price/stock`, `service_markets[].price/coverage`, impostos. Escreve: `markets[].demand/sold/stock` (consumo), `Pop` (gastos, consumo, satisfação, duráveis), `service_markets[].pop_demand`, poupança das famílias. Não escreve: preço, produção, caixa do governo.

**B3 Produção & Plantas.** Lê: `markets[]` (insumo e preço), `Building.workers/wage`, `City.power_*`, `infra`, `efficiency`. Escreve: `markets[].supply/stock`, `Building.revenue/costs/profit/workers/utilization/efficiency/maintenance`, `ConstructionProject`, capacidade, `bankrupt/depleted`. Não escreve: `markets[].price`, `Pop`, caixa (a não ser via porta de dinheiro).

**B4 Mercado & Comércio.** Lê: `markets[]`, caixa (porta), `ports/fleets`, `tariffs/fx`, `world_price`. Escreve: `markets[].stock/price/demand/sold/shortage/surplus/import_price`, `imported/exported/import_value/export_value/import_freight`, `in_transit`, `last_orders`, `world_price`, stats de arbitragem (scratch). Não escreve: `Pop` (exceto via helper de consumo? não — consumo é B2), `Building`.

**B5 Dinheiro, Bancos & Tesouro.** Lê: todo fluxo que move dinheiro; `money_total`. Escreve: `Bank*`, `Group.cash/deposit`, `DepositInsurance`, `MonetaryState`, `FxState`, `StockExchange`, `nation_treasury`, `treasury_*`, `gov_bonds`, `emission_today`, `bank_money_today`, `City` cash (via métodos), impostos. Não escreve: `markets[].stock`, `Building.production_efficiency`, `Pop.cohorts`.

**B6 Energia.** Lê: `Building.power_plan_mwh`, `markets[fuel].price/stock`, população, `treasury` budget. Escreve: `City.power_price/served_ratio/industry_factor/service_factor/stress/cost_*`, `power_cities/grids/plants`, `power_cash`, combustível consumido, caixa das usinas. Não escreve: `Pop`, `Building.revenue` (a conta entra em `power_cost_*`).

**B7 Agricultura & Armazenagem.** Lê: `Building` (fazendas), `markets[].price`, `Pop` necessidade, `land_capacity`, fertilizante. Escreve: `markets[].stock` (colheita), `CropPlan`/índices, `StorageSite`, `City.agri_*`, perdas. Não escreve: preço, caixa (só via portas de compra/venda).

**B8 Frete & Logística.** Lê: `in_transit`, `ports`, `fleets`, `markets[fuel]`, distância/infra. Escreve: `in_transit` (chegada/avanço), `markets[].stock` (chegada), `Fleet` (fuel/health/queue), `ports` (uso/orçamento), frete pago (porta de dinheiro). Não escreve: preço, produção.

**B9 Crise & Investimento.** Lê: `Building` (margem/caixa), `Bank` (crédito), `markets[]` (preço). Escreve: `Building.crisis_*`, `mothball`, layoffs/hires, liquidação (estoque), leilão (dono), fila de construção, distribuição de lucro dos grupos. Não escreve: `markets[].price` (a liquidação move estoque, não preço).

### 2.5 Ordem do dia (fonte: `sim_day.cpp:16-317`) e bloco

```
prologue (K) → strata (B1) → land_month (K) → arrival (B8) → reset (K)
→ freight_return (B8) → plant_maintenance (B3) → efficiency (B3)
→ agriculture (B7) → storage (B7) → power (B6) → demography (B1)
→ fleet (B8) → labor (B1) → production (B3) → national (B4) → world (B4)
→ raw (B3) → income (B2) → region (B1/B5) → housing (K/B1) → migration (B1)
→ property (B1/K) → services (B2/B1) → services_external (B5) → social (B1)
→ trade (B4) → accounting (K) → power_settle (B6) → prices (B4)
→ clamp (B4) → fiscal (B5) → fx (B5) → budget_reconcile (K) → monetary (B5)
→ credit (B5) → bank_deposits (B5) → stock (B5) → bank_crisis (B5)
→ crisis (B9) → reconcile (K) → invariants (K) → bop (B5)
```

A ordem **não muda** na modularização. Ela é o contrato temporal: o teste de bloco precisa respeitar as dependências dessa sequência (ex.: `labor` antes de `production`; `income` depois de `production`; `power` antes de `labor`).

### 2.6 Campos compartilhados (quem escreve hoje e quem passa a ser dono)

| Campo | Escritores hoje (exemplos) | Dono proposto | Regra |
|---|---|---|---|
| `City.markets[p].stock` | produção `production.cpp:1152/1239` (+), agricultura `agriculture.cpp:203`, armazém `storage.cpp:515/552`, chegada `logistics.cpp:801`, consumo `consumption.cpp:694/2268/2410` (−), comércio `trade.cpp:1788/2411/3560` (−) | **B4** | B3/B7/B8/B2 movem via `market::add/take`; contrato congela direção e conservação |
| `City.markets[p].price` | `prices.cpp:116/202/240-241`; leitura de abertura no prólogo `sim_core.cpp:1111` | **B4** | só B4 escreve; ninguém mais |
| `City.markets[p].supply` | `production.cpp:1153/1240` | **B3 escreve, B4 lê** | B3 declara; B4 consome |
| `demand/sold/desired/shortage/surplus` | reset (K), consumo (B2), comércio (B4), logística (B8) | **B4** (ciclo de vida) | B2/B8 movem via helper; write-set congela |
| `City.power_price/served_ratio/*_factor/*_stress` | `power/grid.cpp:696-700` e durante o despacho | **B6** | ninguém mais escreve |
| `Pop.stratum_*`, `Pop.level_*` | reset (K), B1 (trabalho/estratos), B2 (consumo) | **B1** (identidade/emprego/renda) + **B2** (gasto/consumo/satisfação) | split explícito no write-set; teste distingue os dois |
| `City.firm_cash/service_cash/private_cash` | métodos de `City` (`sim_types.h:2299-2730`) | **B5** | só B5 escreve; B3/B4/B6/B8 pagam via métodos |
| `WorldState.in_transit` | comércio cria (B4), chegada remove (B8) | **B8** (ciclo de vida), B4 cria via `shipment::schedule` | contrato de chegada |
| `Building.revenue/profit` | produção (B3) e fechamento (K) | **K/B3** | `phase_accounting` fica no kernel; B3 só acumula operação |
| `WorldState.foreign_cash/transport_cash` | legado; B4/B5 | **B5** | só drenagem/medição |

### 2.7 Contrato v1 vs v2

**v1 (esta fase):** pasta + namespace + fases movidas + `writes.json` + fixture. `SimCore::phase_x` continua o ponto de entrada; o teste chama o **método público** em um `WorldState` mínimo (exatamente como `tests/test_b2b.cpp` e `tests/test_power_fuel.cpp` já fazem com `PocketWorld`). Zero mudança de assinatura, zero risco de acesso privado.

**v2 (opcional, bloco a bloco):** `blocks/<b>/io.h` com views baratas:

```cpp
// exemplo (não implementado nesta fase)
struct MarketIn {
    std::span<City> cities;     // 849 elementos, sem cópia
    int products;
    const std::vector<Recipe>* recipes;
    const WorldPrice* world_price;
    const std::vector<Port>* ports;
    const std::unordered_map<std::string, Fleet>* fleets;
};
void market::day(MarketIn in, MarketScratch& scratch, MoneyPort& money);
```

Por que **não** fazer interface por valor: copiar `City` (~300 campos × 849) por fase custaria mais que o gate e mudaria a semântica de leitura/escrita (cópias obsoletas). A fronteira é **view + write-set testado**, não cópia. `power.h` já é o modelo: `PowerParams`, `seed()`, `power_price_anchor()`, `power_day_factor()` são funções/estruturas puras usadas sem `SimCore`.

---

## 3. Testes por bloco

### 3.1 Pirâmide

| Nível | O que é | Onde | Tempo alvo | Quando roda |
|---|---|---|---:|---|
| 0 — unit | regra pura (`eff::step`, `bank::`, `freight::`, `prices`) | `gdextension/tests/test_*.cpp` (508 casos, 22.062 asserções) | **0,5 s** (medido: doc `cpp_unit_tests.md`) | todo `quick`/`pr` |
| 1 — bloco | 1 mundo mínimo por bloco, 2–3 cidades, só as fases do bloco, 1–365 "mini-dias" | `tests/test_<bloco>_block.cpp` + `tests/fixtures/blocks/*.json` | **< 2 s por bloco; suíte < 30 s** (estimativa) | todo `quick` |
| 2 — integração de blocos | `PocketWorld` 2 cidades, **tick completo** 60–90 d, sem dado real | `tests/test_block_integration.cpp` | **< 1 s** (estimativa) | `quick` |
| 3 — mundo 10 d | `c1_world_ai_365.gd --days=10` (849 cidades), digest + portões | `tools/c1_world_ai_365.gd` | **~100 s debug / ~40 s release** (medido, §1.2) | cada passo |
| 4 — gate longo | 90 d (`pr`) e 365 d (`nightly`) | `run_tests.ps1 -Tier pr/nightly` | 39 s–20 min / ~3 min+ | só fecho de bloco/release |

### 3.2 Formato: C++ doctest (decisão)

**Bloco = C++ doctest**, no mesmo alvo `sim_unit_tests`, porque:

- o núcleo é STL puro (`docs/testing/cpp_unit_tests.md:1-6`), sem godot-cpp;
- a fixture "mundo de bolso" já existe (`gdextension/tests/fixtures/pocket_world.json`, 3.657 B; 2 cidades, 1 nação, 12 bens);
- já há testes de bloco feitos assim: `tests/test_b2b.cpp` (497 linhas, mercado/B2B), `tests/test_power_fuel.cpp` (277), `tests/test_bank_rework.cpp` (~1,8 mil), `tests/test_arbitrage.cpp` (606);
- o build incremental de 1 TU é ~2,6 s e a execução completa é 0,48 s (doc).

**GDScript continua** para: c1 10 d, round-trip save/load, `status_query_test`, goldens e **telas** (que já recebem `summary` como `Dictionary` e podem ser testadas com fixture, sem simulação). Nada de teste de regra econômica em GDScript.

### 3.3 Fixtures por bloco (proposta concreta)

Base: estender `PocketWorld` com um `BlockWorld` (novo `tests/block_world.h`) que aceita `tests/fixtures/blocks/<bloco>.json` e constrói só o necessário, chamando os setters públicos existentes (`set_crop_plan`, `set_power_definitions`, `set_storage_capacity`, `set_banks_rework`…).

| Bloco | Fixture | Conteúdo mínimo | Casos (exemplos) | Tempo |
|---|---|---|---|---:|
| B4 Mercado | `market_3c.json` | 1 nação, 3 cidades, 2 bens (trigo, tábua), 10 caminhões, 1 porto, preços fixos | preço reage e respeita clamp; estoque conservado; frete/caixa soma zero; camada nacional; B2B bloqueia por cais/caixa; arbitragem compra barato | < 0,5 s |
| B6 Energia | `power_1n.json` | 1 nação, 2 cidades (1 conectada, 1 isolada), 2 usinas (gás 100 MW, hidro 50 MW), demanda fixa | mérito (usina mais cara na margem); preço = última ligada; racionamento; servida = geração − perdas; isolada não recebe; soma zero; OFF/ON anchor | < 0,2 s |
| B1 Pessoas | `people_1c.json` | 1 cidade, 2 prédios, coortes 8×5, 3 estratos | emprego com memória; salário; migração; informalidade; insatisfação; conservação de pessoas | < 1 s |
| B2 Consumo | `consume_1c.json` | 1 cidade, comida + durável + 2 serviços, renda fixa por estrato | ordem de Maslow; teto de orçamento; cesta (split/reanchor); satisfação; caixa fecha | < 0,5 s |
| B3 Produção | `prod_1c.json` | 1 cidade, fazenda + fábrica + mina, 2 receitas | pick_recipe; falta de insumo; rampa D-125; manutenção; falência | < 1 s |
| B7 Agricultura | `agri_1c.json` | 1 cidade, 1 plano de safra, 1 silo | janela de plantio/colheita; perda; liberação do silo; **365 mini-dias** | < 0,1 s |
| B8 Frete | `freight_2c.json` | 1 nação, 2 cidades, 1 frota, 1 porto | dia de chegada; diesel por modal; capacidade do porto; frete ao dono; fila | < 0,3 s |
| B5 Dinheiro | `money_1n.json` | 1 nação, 3 bancos, Tesouro, 2 cidades | crédito; sweep de depósito; resolução/bail-in; orçamento regional; câmbio; soma zero | < 1 s |
| B9 Crise | `crisis_1c.json` | 1 cidade, 2 prédios, 1 banco | demissão; crédito de giro; hibernação; leilão com conservação | < 0,5 s |

**Não é dado de jogo.** Os números das fixtures são de teste (como já declara `pocket_world.h:10-13`); nenhuma fixture fica em `data/definitions/` e nenhum código de jogo as lê.

### 3.4 Teste de contrato por diff de save

Mecanismo (novo `tests/block_contract.h`):

1. Serializa o mundo com `ogs::save::to_value(ws, core)` (o mesmo do save, `save_state.h`) em um `json` ordenado.
2. "Achata" as folhas em caminhos (`cities[0].markets[3].stock`, `banks[AAA/public].loans`…).
3. Roda **uma fase** do bloco.
4. Serializa de novo e calcula o diff de folhas.
5. Compara o diff com `tests/fixtures/blocks/contracts/<bloco>.writes.json`.
6. Falha se houver **chave alterada fora da lista** ou **chave da lista que não mudou** (a segunda é aviso, não erro, para não quebrar com casos degenerados).

Custo: fixture de 2–3 cidades; save em memória (não 43 MB); alvo **< 50 ms por bloco**. Depois do primeiro congelamento, guardar também um **digest FNV-1a por sub-documento** (padrão já usado em `tests/pocket_world.h:63`) para a checagem rápida de CI.

Cuidados honestos:

- O save inclui **medição/derivados** (ex.: `r1_*`, contadores `crisis_*`); a lista precisa ser revisada por humano no primeiro congelamento.
- O teste **não** prova que o bloco não lê fora do contrato; prova que **não escreve**. Leitura é livre por desenho.
- Campos de runtime (scratch) não entram no save; por isso a regra "scratch não persistido" é o que mantém o teste útil.

### 3.5 Como fica o fluxo "mudar o mercado" (o objetivo do dono)

```powershell
# 1) compila só o alvo de testes (incremental, 1 TU) ~3 s
& $cmake --build gdextension/build-unit-tests --target sim_unit_tests -j 4
# 2) só o bloco de mercado + contrato: segundos
& gdextension/build-unit-tests/sim_unit_tests.exe -tc="mercado:*"
# 3) opcional: tick completo no mundo de bolso, 90 d: < 1 s
& gdextension/build-unit-tests/sim_unit_tests.exe -tc="pocket:*"
# 4) antes do merge (não a cada ajuste): 10 d no mundo real, ~100 s debug
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- --days=10 --out=G:/opengs_tmp/r6/blocos_step.json
```

O passo 4 é o **único** que precisa das 849 cidades. É o inverso do fluxo atual, em que qualquer mudança de mercado exige o passo 4 para começar a validar.

**Rotina de "poucos minutos" (ciclo de desenvolvimento):** passos 1+2+3 = **< 10 s**; passo 4 = **~100 s debug**; total **~2 min** por iteração (sem o lock do runner). O gate de 90 d (~20 min) sai do ciclo e fica só no fecho do bloco/release.

### 3.6 O que continua em GDScript (e por quê)

- `c1_world_ai_365.gd`: mundo real, boot, digest, portões de comida/falência/drift. Não dá para reproduzir em C++ sem duplicar a carga de dados.
- `economy_save_load_roundtrip_test.gd` e `status_query_test.gd`: contrato save/status com a fachada Godot.
- Testes de tela (`*_template_test.gd`, `city_panel`, `market_template`): recebem `summary` e podem usar fixture JSON; nada de simulação.
- `economy_panel_test.gd`: continua com o BOM pré-existente; não é gate desta fase.

---

## 4. Ordem de extração segura

### 4.1 Regras de ouro

1. **Mover, não reescrever.** Só se move **função inteira** (corpo byte-idêntico, inclusive comentários/mojibake). **Nunca** dividir o corpo de uma função nesta fase (`phase_production`, 1.171 linhas, e `phase_income`, 862, ficam inteiras).
2. **Um passo = um commit.** `git diff --numstat` de um movimento puro deve ser `0 inserções / N remoções` no arquivo antigo e `N inserções / 0 remoções` no novo (padrão H1a/H1b, `docs/economy/refactor/H1_log.md`).
3. **Nada de mudança de ordem.** Campos, chaves de save, ordem de cidade/produto, ordem de inserção do dicionário (`save/save_internal.h:1-12`) e ordem das fases (`sim_day.cpp`) são intocáveis.
4. **Nada de novo estado persistente.** Scratch vai para `SimCore`, não para `WorldState`; se um campo novo for inevitável, entra no `Snapshot` e no save com bump declarado — o que **não** é o caso desta fase.
5. **Sem flags novas.** `data/definitions/economy/rework.json` e `project.godot` intocados. O comportamento é o mesmo.
6. **Sem paralelismo novo.** O `ThreadPool` (A7) é delicado; blocos rodam na mesma thread/fase de hoje.
7. **Critério de aceite de cada passo:**
   - build `sim_unit_tests` verde (508 + novos);
   - `c1 --days=10` **default (flags R6 OFF)** com `trajectory` **igual ao commit pai** (no HEAD `350c411e`, `498bd2fd`), `falências 0`, `violações 0`, `travados 0`, `drift -0,004241`, portão de comida v2 `0/179`;
   - `economy_save_load_roundtrip_test` verde quando o passo toca save/snapshot (nenhum passo desta fase deve tocar);
   - `status_query_test` + `status_sha256` dos goldens A0/S0 idênticos quando o passo toca status (só na fase de telas).
8. **90 d só no fecho do bloco**, nunca por passo.

### 4.2 Passo padrão (checklist de agente)

```text
[ ] git status limpo no worktree; base = commit pai
[ ] mover funções inteiras (mesmo texto; só includes/namespace)
[ ] CMakeLists: trocar o caminho do TU (nenhum alvo novo)
[ ] build incremental (~3 s) + sim_unit_tests (508/508)
[ ] c1 10 d default: hash == pai; 0 falências/violações/travados
[ ] git diff --numstat confere o movimento (só remoção/inserção)
[ ] registrar no log do bloco: passo, arquivos, hash, tempo
```

### 4.3 Lista de passos (~33; com folga, ~43)

Classes de esforço: **S** = mover caminho/arquivo (1–2 h), **M** = mover funções + fixture/contrato (2–4 h), **L** = split de arquivo grande + contrato (4–6 h). Tempo é estimativa, não medida.

| # | Passo | Classe | Entrega |
|---|---|---|---|
| **F0.1** | Mapa de blocos em `docs/economy/blocks/README.md` + donos/fases/campos; nenhum código | S | doc |
| **F0.2** | `tests/block_world.h` + `tests/fixtures/blocks/market_3c.json` + `tests/test_market_block.cpp` (fumaça: 3 cidades, 2 bens, frota/porto mínimo, `phase_prices` + `trade_goods`) | M | **ganho do dono já aqui** |
| **F0.3** | `tests/block_contract.h` + `tests/test_block_contract.cpp` + `contracts/market.writes.json` (primeiro congelamento) + auto-teste do diff | M | contrato v1 |
| **F1.1** | Energia: mover `power/{grid,plants,retail}.cpp`, `power_bybuilding.cpp`, `power.h` para `blocks/power/` (paths/includes/CMake) | S | pasta |
| **F1.2** | Energia: separar `grid.cpp` em `dispatch.cpp` (`phase_power`) e `interconnect.cpp` (defs/obras) — funções inteiras | M | 2 TUs |
| **F1.3** | Energia: `power_1n.json` + casos (mérito, preço, racionamento, ilhas, soma zero) + contrato congelado | M | bloco testável |
| **F2.1** | Agricultura: mover `agriculture.cpp`, `storage.cpp` para `blocks/agri/` | S | pasta |
| **F2.2** | Agricultura: `agri_1c.json` + 365 mini-dias (janela, perda, silo) + contrato | M | 365 d em ms |
| **F3.1** | Frete: mover `logistics.cpp`, `freight.cpp` para `blocks/logistics/` | S | pasta |
| **F3.2** | Frete: separar `logistics.cpp` em `ports.cpp`, `fleets.cpp`, `arrival.cpp` — funções inteiras | L | 3 TUs |
| **F3.3** | Frete: mover `settle_freight`/`settle_transport_fee` de `sim_core.cpp:186/214` para o bloco | S | pagamento no dono |
| **F3.4** | Frete: `freight_2c.json` (chegada, diesel, porto, fila) + contrato | M | bloco testável |
| **F4.1** | Crise: mover `crisis.cpp`, `investment.cpp` para `blocks/crisis/` (`phase_plant_maintenance` fica para o F5) | S | pasta |
| **F4.2** | Crise: `crisis_1c.json` + casos D-126 já portados (`test_crisis.cpp`) + contrato | M | bloco testável |
| **F5.1** | Produção: mover `production.cpp`, `efficiency.cpp`, `construction.cpp`, `industry_investment.cpp` (manutenção/investimento) para `blocks/production/`; `bootstrap.cpp`/`goods_seed*.cpp` ficam no kernel (semente/definição) — **entregue** (`b19eebe0`; ver `README.md` §7.15) | S | pasta |
| **F5.2** | Produção: separar `production.cpp` em `production_day.cpp` (`phase_production` inteira), `raw.cpp` (`phase_raw`), `mines.cpp` (helpers), `recipe.cpp` (`pick_recipe`) — **entregue** (ver `README.md` §7.16) | L | 4 TUs |
| **F5.3** | Produção: `prod_1c.json` (fazenda/fábrica/mina) + rampa/insumo/falência + contrato — **entregue** (ver `README.md` §7.17) | M | bloco testável |
| **F6.1** | Pessoas: mover `demography.cpp`, `cohorts.cpp`, `strata.cpp`, `migration.cpp`, `underemployment.cpp` para `blocks/people/` — **entregue** (ver `README.md` §7.18) | S | pasta |
| **F6.2** | Pessoas: separar `labor.cpp` em `labor_day.cpp` (fase + `labor_day`) e `wages.cpp` (`update_wages`/`apply_labor_profile`) — **entregue** (ver `README.md` §7.19) | M | 2 TUs |
| **F6.3** | Pessoas: separar `informality.cpp` em `informal.cpp`, `dissatisfaction.cpp` (`phase_social`), `mortality.cpp` — **entregue** (ver `README.md` §7.20) | L | 3 TUs |
| **F6.4** | Pessoas: `people_1c.json` 240 mini-dias (emprego, salário, migração, insatisfação) + contrato — **entregue** (ver `README.md` §7.21) | M | bloco testável |
| **F7.1** | Consumo: mover `consumption.cpp` para `blocks/consumption/`; separar `income.cpp`, `basket.cpp`, `maslow.cpp`, `consume.cpp` (funções inteiras) — **entregue** (ver `README.md` §7.22) | L | 4 TUs |
| **F7.2** | Consumo: `consume_1c.json` (Maslow, orçamento, cesta, satisfação) + contrato — **entregue** (ver `README.md` §7.23) | M | bloco testável |
| **F8.1** | Mercado: mover `trade.cpp`, `prices.cpp`, `prices_cost.cpp` para `blocks/market/` — **entregue** (`79bc448f`; ver `README.md` §7.24) | S | pasta |
| **F8.2** | Mercado: separar `trade.cpp` em `food_trade.cpp`, `goods_trade.cpp`, `national.cpp`, `world.cpp` (funções inteiras) — **entregue** (`64e83052`; ver `README.md` §7.26) | L | 4 TUs |
| **F8.3** | Mercado: separar `b2b.cpp`, `arbitrage.cpp`, `phase.cpp` (`phase_trade`) — funções inteiras; mover scratch (`open_prices_`, `arb_stats_`, `food_*`, `b2b_*`) para `MarketScratch` — **entregue nos 3 TUs** (`2b348ed9`; ver `README.md` §7.27); o scratch **ficou adiado** (só com mudança em `sim_core.h` e/ou layout do save) | L | 3 TUs + scratch |
| **F8.4** | Mercado: separar `prices.cpp` em `price_day.cpp` (`phase_prices` + `price_demand_scale`) e `clamp.cpp` (`phase_clamp`); `cost.cpp` (`prices_cost`) — **entregue** (`9ec60e6a`; ver `README.md` §7.28) | M | 3 TUs |
| **F8.5** | Mercado: fixture e contrato de cobertura (nacional, mundial, B2B, arbitragem, clamp) — **entregue** (ver `README.md` §7.25; fixture nova `market_full.json`, 12 casos + contrato de 5 fases) | L | bloco testável |
| **F9.1** | Dinheiro: mover `bank.cpp`, `bank_crisis.cpp`, `central_bank.cpp`, `monetary.cpp`, `deposit.cpp`, `treasury.cpp`, `fiscal.cpp`, `fx.cpp`, `exchange.cpp`, `bop.cpp`, `stock.cpp`, `city_gov.cpp`, `state_levers.cpp` para `blocks/money/` — **entregue** (`git mv` verbatim das 13 TUs; ver `README.md` §7.29) | M | pasta (13 TUs) |
| **F9.2** | Dinheiro: separar `bank.cpp` (2.813) em `bank_credit.cpp`, `bank_capital.cpp`, `bank_seed.cpp`, `bank_period.cpp` (funções inteiras) - **entregue** (`63371794`; ver `README.md` §7.30) | L | 4 TUs |
| **F9.3** | Dinheiro: `money_1n.json` (crédito, sweep, resolução, orçamento, câmbio) + contrato — **entregue** (ver `README.md` §7.31; 14 casos + contrato de 5 fases/45 folhas) | L | bloco testável |
| **K1** | Contrato de status por bloco: `docs/economy/blocks/status_contract.md` + fixtures UI (`tools/ui_fixtures/*.json`) — **pendente** (contrato de status, não feito; ver `README.md` §7.32 "Nota de rótulo") | M | telas preparadas |
| **K2** | Auditoria final: include graph reduzido ao uso real — **entregue** (ver `README.md` §7.32, 4 commits); resta `blocks/README` fechado + `-Tier pr` (90 d) | M | fecho da fase |

**Total: 3 (fundação) + 28 (blocos F1–F9) + 2 (kernel/telas) = 33 passos.** Com folga para imprevistos (fixtures que revelam acoplamento), **~43**. Os maiores (F3.2, F5.2, F6.3, F7.1, F8.2/F8.3, F9.2) são os candidatos a "L"; o resto é S/M.

> Nota de rótulo (10/12/2026): a rodada documentada em `README.md` §7.25 executou a **cobertura** (linha **F8.5**). O pedido chegou rotulado "F8.2", mas a linha **F8.2** literal (separar `trade.cpp` em `food_trade.cpp`, `goods_trade.cpp`, `national.cpp` e `world.cpp`) **não** foi feita naquela rodada; foi entregue depois em `64e83052` (§7.26) e a separação do que sobrou veio em `2b348ed9` (§7.27), com o scratch ainda adiado (ver §7.27).

### 4.4 Por que essa ordem (e não começar pelo mercado)

1. **Energia primeiro** porque já é o único bloco com pasta própria (`power/`), estado próprio (`PowerCityState/PowerPlant/PowerGridState`) e parâmetros próprios (`PowerParams`, `power.h`). É o menor risco para validar o **método** (pasta + contrato + fixture + hash).
2. **Agricultura e frete** têm estado pequeno e fases curtas; provam o teste de bloco com 365 mini-dias em milissegundos.
3. **Pessoas/consumo/produção** são grandes, mas o estado é local (`Pop`/`Region`, `Building`); vêm depois de o contrato estar maduro.
4. **Mercado por último** porque `trade.cpp` (4.375 linhas) toca caixa, porto, frota, preço e mundo. Extrair cedo significaria 7 TUs mudando sob um contrato ainda instável. **Mas o teste de mercado vem em F0.2**, então o objetivo do dono é atendido no primeiro dia, sem esperar a extração.
5. **Dinheiro por último** porque é o mais transversal (todo bloco paga via `City`) e porque `City` já encapsula o caixa em métodos; não há ganho de teste em extrair antes.

### 4.5 Exemplo de passo (F1.1 — energia, movimento puro)

Antes: `gdextension/CMakeLists.txt` lista `src/sim/power/grid.cpp`, `src/sim/power/plants.cpp`, `src/sim/power/retail.cpp`, `src/sim/power_bybuilding.cpp`.
Depois: lista `src/sim/blocks/power/grid.cpp`… e `src/sim/blocks/power/power_bybuilding.cpp`.
Includes relativos: `#include "power.h"` → `#include "sim/blocks/power/power.h"` (ou manter include path e mover só o `.cpp`; preferir a segunda para não tocar os consumidores).

Aceite: `git diff --numstat` só mostra renomeações; `sim_unit_tests` 508/508; c1 10 d `498bd2fd`; nenhum include de consumidor alterado.

---

## 5. O que NÃO fazer

- **Não redesenhar mecânica.** Nada de mudar formação de preço, Maslow, piso de custo, frete, energia, crise ou imposto. É arquitetura.
- **Não tocar `project.godot` nem `data/definitions/**`** (inclui `economy/rework.json`, `goods.json`, `recipes.json`, `needs.json`, energia, agricultura). Nem i18n.
- **Não dividir `City`/`WorldState` em sub-structs** nesta fase. Isso muda todos os call sites, o save e o status; é um projeto separado (Fase 2, ver §6).
- **Não dividir corpo de função.** Só mover funções inteiras. `phase_production` e `phase_income` continuam grandes por decisão.
- **Não reordenar campos, chaves, cidades, produtos ou fases.** A soma em ponto flutuante e o save dependem da ordem (`world_state.h:23-28`, `save/save_internal.h:1-12`).
- **Não trocar `std::map` por `unordered_map`, nem introduzir thread/paralelismo** em bloco.
- **Não mover `money_total`, `check_invariants`, `Snapshot`, `restore_state`, `phase_accounting`** para bloco. Eles são o contrato.
- **Não mexer em `ui/`, `core/ui/` ou `docs/ui/`.** Telas só mudam depois, lendo status.
- **Não remover os diagnósticos** (`OGS_BANK_TRACE`, `--r5-diag`, `--r1-diag`); QA depende deles. No máximo isolá-los em `blocks/<b>/diag.h`.
- **Não misturar limpeza/renomeação estética** no mesmo commit de movimento.
- **Não rodar 90 d/365 d por passo.** 10 d é o gate de passo; 90 d é fecho de bloco.

---

## 6. Riscos e mitigação

| Risco | Prob. | Impacto | Mitigação |
|---|---|---|---|
| **Headers gigantes** (`sim_types.h` 3.579; `world_state.h` 2.215) | alta | médio | não dividir struct nesta fase; blocos ganham headers próprios (`blocks/<b>/api.h`); orçamento de include no CI; sub-structs só na Fase 2 com plano de migração |
| **Estado global** (`WorldState` 326 campos; `SimCore` scratch 1.350 linhas; `ws_link` back-pointer) | alta | alto | scratch por bloco fora do save; contrato de escrita; proibir novo estático mutável; `Snapshot` revisado a cada campo persistente novo |
| **Save/load** (v47, `save_state.cpp` + `save/` = 8.917 linhas; ordem de chave importa) | média | alto | passo que toca save é proibido nesta fase; roundtrip + `save_sha256`; nunca reordenar |
| **Determinismo** (soma float depende da ordem; iteração de `unordered_map`) | média | alto | hash c1 10 d por passo; contrato por save-diff; proibir `unordered_map` em novo caminho quente |
| **Acesso privado do `SimCore`** ao extrair fase | média | médio | v1 mantém `SimCore::phase_x` (método); v2 só onde o teste exige, com `friend` ou helper público `const` sem lógica |
| **Multi-escritor real de `market.stock`** (6 arquivos) | alta | médio | o contrato **revela** o fato; não corrigir na refatoração; declarar a direção e a conservação; bug real vira item separado |
| **Fixture divergir do dado real** | média | médio | fixture só em `tests/`; doc "não é dado de jogo"; teste de bloco nunca calibra |
| **Tempo de link/build** ao criar TUs | baixa | baixo | mesmo alvo `opengs_sim`; sem header novo no caminho quente |
| **Agente "melhorar" o código durante o movimento** | média | alto | diff numstat; revisão `qa-docs`/verificador; reverter qualquer passo com hash diferente |
| **Duplicação de helper ao mover** (precedente H1a: `safe_nonneg`) | média | baixo | duplicar inline idêntico ou promover para `kernel/util.h` **em passo próprio** |
| **Comentário/documentação desatualizada** (ex.: `market_screen.gd:4` fala "114 bens"; o dado tem 125 — `goods_data_test.gd:30`) | alta | baixo | tela lê `products` do status; corrigir comentário só em passo de doc |

### 6.1 O risco que não dá para eliminar agora

`City` e `WorldState` continuam monolíticos. A modularização **não** vai deixar `City` pequeno; vai deixar **declarado** quem escreve o quê e **testável** cada fase isolada. Para encolher os structs seria preciso uma Fase 2 (sub-structs + aliases + migração de save), com custo e risco muito maiores. Recomendação: só depois de as telas e os blocos estarem estáveis.

---

## 7. Onde as telas vão plugar depois

### 7.1 Pipeline atual (e o que não muda)

```
tick (C++) → WorldState → status sob demanda (edge/status_*.cpp)
           → EconomySim.get_day_summary()/get_city_columns()/get_city_status(id)
           → HUD (core/ui/hud.gd) → screens[].refresh(summary)
```

- `get_status()` (`economy_sim.h:157`) é para tools/goldens; **não** é montado no tick (A4).
- `get_day_summary()` (`:188`) é o resumo leve do dia.
- `get_city_columns()` (`:196`) alimenta mapa/HUD/histórico.
- `get_city_status(id)` (`:170`) é a ficha pesada por cidade.
- Consultas por bloco já existem: `get_power_status` (`:496`), `get_bank_status` (`:648`), `get_agriculture_status` (`:392`), `get_storage_status` (`:426`), `get_investment_status` (`:1569`), `get_crisis_status` (`:1345`), `get_balance_status` (`:507`), `get_central_bank_status` (`:524`), `get_stock_status` (`:684`), `get_region_status` (`:2399`).

### 7.2 Tela → dados → bloco (hoje)

| Tela | Arquivo | O que lê | Bloco dono proposto |
|---|---|---|---|
| HUD / barra do topo | `core/ui/hud.gd` (`city_columns` :2144; `get_city_status` :3022; `get_trade_orders` :3545) | `city_columns`, `summary`, `trade_orders` | K + B4 |
| Economia | `core/ui/screens/economy_screen.gd` (`cities` :231; `nations` :259) | `cities`, `nations`, deficit/produção/população | B3/B4/B5 |
| Mercado | `market_screen.gd` (`products` :330; `light` :331/:401; `cities` :274) | `products`, `light`, `cities`, `trade_log` | B4 |
| Comércio | `trade_screen.gd` (`trade_log` :361; `cities` :346) | `cities`, `trade_log` | B4/B8 |
| Produção | `production_screen.gd` (`light` :298; `cities` :299) | `light`, `cities`, `stock` | B3 |
| População | `population_screen.gd` (`light` :518; `cities` :539) | `light`, `cities`, `nations` | B1 |
| Serviços | `services_screen.gd` (`service_sectors` :466; `cities` :308) | `service_sectors`, `cities` | B2 |
| Logística | `logistics_screen.gd` (`ports` :107; `nations` :321; `fleet` :372; `currencies` :453; `tariffs` :726) | `ports`, `nations[].fleet`, `currencies`, `tariffs`, `trade_log` | B8/B5 |
| Estatísticas | `statistics_screen.gd` (`cities` :458) | `cities` | K/B1 |
| Política | `politics_screen.gd` (`cities` :374) | `cities` + `WorldFacts` | B1/B5 |
| Alertas | `alerts_screen.gd` (`cities` :254) | `cities` (ALERTS_MODEL) | B9/B1 |
| Ficha da cidade (T3) | `core/ui/city_panel.gd` (`get_city_status` :728; `pop` :739) | `pop`, `markets`, `services`, `buildings`, `deposits` | B1/B2/B3/B4/B6 |

### 7.3 Fatias de status propostas (contrato de tela)

Depois da extração, cada bloco passa a **construir a própria fatia** (em `blocks/<b>/status.cpp`, movendo o corpo correspondente de `edge/status_*`), com chaves estáveis:

| Bloco | Chaves publicadas | Tela que consome |
|---|---|---|
| B4 Mercado | `products`, `light`, `trade_log`/`trade_orders`, `tariffs` | mercado, comércio, logística |
| B1 Pessoas | `cities[].population`, `pop`, `labor`, `informal`, `dissatisfaction`, `mortality` | população, ficha, política, alertas |
| B2 Consumo | `pop` (gastos/necessidades), `service_sectors` | serviços, ficha |
| B3 Produção | `buildings`, `production`, `industry` | produção, ficha |
| B6 Energia | `power` (`get_power_status`) | futura tela de energia + mapa de energia |
| B7 Agricultura | `agriculture`, `storage` | futura tela de agricultura/armazém |
| B8 Frete | `ports`, `nations[].fleet`, `trade_log` | logística |
| B5 Dinheiro | `banks`, `treasury`, `central_bank`, `stock`, `balance`, `currencies` | economia / futura tela financeira |
| B9 Crise | `crisis`, `investment` | alertas / futura tela de crise |

**Regras para não quebrar tela:**

1. Nenhuma chave existente é renomeada/removida; só adicionada.
2. A **ordem de inserção** das chaves é preservada (`status_sha256` dos goldens A0/S0 é o gate).
3. Tela continua lendo `summary`/`get_city_status`; nunca `ws`/`SimCore`.
4. Toda fatia nova ganha um **fixture JSON** em `tools/ui_fixtures/` para o teste de tela rodar sem simulação.

### 7.4 Telas futuras (spec §11) e o bloco de onde vão beber

- **Energia** (potencial, rede, tarifa): `get_power_status` + mapa E6 (dado `renewable_potential.json`/`hydro_potential.json`, já fora do núcleo).
- **Bancos/Finanças** (crédito, depósitos, resolução, bolsa): `get_bank_status`/`get_balance_status`/`get_central_bank_status`/`get_stock_status`.
- **Agricultura/Armazém** (safra, silo, perdas): `get_agriculture_status`/`get_storage_status`.
- **Blocos econômicos/diplomacia** (§1.3/§11): futuro; o dado de comércio já está em `trade_log`/`ports`.
- **Militar** (§11): fora; a cesta `army` está inerte (D-130b).

---

## 8. Estimativa

### 8.1 Passos e esforço

| Grupo | Passos | Classes |
|---|---:|---|
| Fundação (doc + fixture de mercado + contrato) | 3 | 1 S, 2 M |
| Energia | 3 | 1 S, 2 M |
| Agricultura | 2 | 1 S, 1 M |
| Frete | 4 | 2 S, 1 L, 1 M |
| Crise | 2 | 1 S, 1 M |
| Produção | 3 | 1 S, 1 L, 1 M |
| Pessoas | 4 | 1 S, 2 M, 1 L |
| Consumo | 2 | 1 M, 1 L |
| Mercado | 5 | 1 S, 1 M, 3 L |
| Dinheiro | 3 | 1 M, 2 L |
| Kernel/telas (status + auditoria + 90 d) | 2 | 2 M |
| **Total** | **~33** (+folga → **~43**) | 9 S, 15 M, 9 L |

Tempo de máquina por passo: build incremental ~3 s + `sim_unit_tests` ~0,5 s + c1 10 d ~100 s ≈ **2 min** (sem contar o lock global do runner). Em 43 passos, ~1,5 h só de gate; o custo real é o trabalho de mover/revisar.

### 8.2 Metas de tempo (declaradas; a medir na implementação)

| Alvo | Antes | Depois |
|---|---:|---:|
| Testar uma mudança de mercado (bloco + contrato) | 10 d mundo (~100 s) + revisão | **< 2 s** (build incremental + `-tc="mercado:*"`) |
| Suíte de blocos completa | não existe | **< 30 s** |
| Tick completo no mundo de bolso (90 d) | não existe | **< 1 s** |
| Gate de passo (10 d, 849 cidades) | ~100 s | ~100 s (inalterado) |
| Gate de release (90 d/365 d) | 39 s (release) a ~20 min (debug) | inalterado (só no fecho) |

### 8.3 Definição de "pronto" (fase Blocos)

1. 9 pastas `blocks/<b>/` com fases e estado dono; `blocks/README.md` fecha o mapa.
2. 9 fixtures de bloco + 9 `writes.json`; `sim_unit_tests` com os 508 + ~60–80 casos novos, ainda **< 5 s**.
3. `c1 --days=10` default **`498bd2fd`** ao fim de cada passo (ou hash do pai, se o mundo mudar por decisão posterior — nunca por refatoração).
4. `-Tier pr` (90 d) verde no fecho; `-Tier nightly` (365 d) no release.
5. Telas: fatias de status estáveis + fixtures UI; `status_sha256` dos goldens idêntico.
6. Nenhuma mudança em `project.godot`, `data/definitions/**`, `ui/`, `core/ui/`.

### 8.4 Decisões que dependem do dono (não bloqueiam o desenho)

- **Contrato v2:** vale o custo de estreitar portas (views/funções livres) em mercado/energia/pessoas, ou basta v1 (pasta + contrato + fixture)?
- **Fase 2 (sub-structs):** quando (depois das telas?) e com qual apetite de migração de save.
- **Gate de release:** manter 90 d no `pr` ou mover para `nightly` quando a suíte de blocos cobrir mercado/pessoas/dinheiro.

---

## Anexos

### A. Inventário medido (2026-12-09)

| Arquivo | Linhas |
|---|---:|
| `gdextension/src/sim/trade.cpp` | 4.375 |
| `gdextension/src/sim/sim_types.h` | 3.579 |
| `gdextension/src/sim/bank.cpp` | 2.813 |
| `gdextension/src/sim/save_state.cpp` | 2.624 |
| `gdextension/src/sim/sim_core.cpp` | 2.468 |
| `gdextension/src/sim/consumption.cpp` | 2.423 |
| `gdextension/src/sim/services.cpp` | 2.387 |
| `gdextension/src/sim/save/city.cpp` | 2.265 |
| `gdextension/src/sim/world_state.h` | 2.215 |
| `gdextension/src/sim/bank_crisis.cpp` | 2.187 |
| `gdextension/src/sim/power/grid.cpp` | 2.044 |
| `gdextension/src/sim/crisis.cpp` | 1.841 |
| `gdextension/src/economy_sim.cpp` | 12.924 |

Contagens do mundo: **849 cidades**, **179 nações**, **125 bens** (`goods_data_test.gd:30`). Save: **v47** (`sim_constants.h:180`); amostra real de 43,6 MB (`G:/opengs_tmp/r6/qafech_rt_off31_split_save.json`).

### B. Fases por arquivo (para o mapa de extração)

- `sim_core.cpp`: prologue 958, reset 1118, accounting 1288, invariants 1771, restore 1801, check_invariants 1919, money_total 692, rebuild_indexes 578, snapshot 836.
- `production.cpp`: phase_production 102, phase_raw 1273, pick_recipe 50, mine helpers 1392-1472.
- `consumption.cpp`: phase_income 301, allocate_maslow 1291, consume_food_basket_split 67, consume_* 2063-2344.
- `blocks/people/labor_day.cpp`: phase_labor 23, labor_day 373; `blocks/people/wages.cpp`: record_plant_layoffs 23, refresh_income_classes 52, update_wages 109, apply_labor_profile 246 (linhas **medidas nos TUs** do F6.2, não no antigo `labor.cpp`).
- `trade.cpp`: trade_b2b_contracts 315, trade_food 829, trade_goods 1972, phase_national 2559, trade_national 2713, phase_world 2964, trade_world 2968, build_offer_ladder 3231, trade_arbitrage 3692, phase_trade 4356.
- `prices.cpp`: phase_prices 45, phase_clamp 218.
- `logistics.cpp`: arrival 775, fleet 823, init_fleets 445, ports 91-289.
- `power/grid.cpp`: phase_power 455; `power/retail.cpp`: phase_power_settle 48, plant_cash 336.
- `agriculture.cpp`: phase_agriculture 533; `storage.cpp`: phase_storage 435.
- `crisis.cpp`: phase_crisis 1835; `industry_investment.cpp`: maintenance 357, monthly 544.
- `bank.cpp`, `bank_crisis.cpp`, `central_bank.cpp`, `monetary.cpp`, `deposit.cpp`, `treasury.cpp`, `fiscal.cpp`, `fx.cpp`, `exchange.cpp`, `bop.cpp`, `stock.cpp`, `city_gov.cpp`, `state_levers.cpp` (bloco dinheiro).

### C. Comandos de verificação (para cada passo)

```powershell
# build de testes (incremental)
& $cmake --build gdextension/build-unit-tests --target sim_unit_tests -j 4
# 508 + novos
& gdextension/build-unit-tests/sim_unit_tests.exe
# gate de passo: 10 d default (flags R6 OFF), hash do pai
& $godot --headless --path . --script res://tools/c1_world_ai_365.gd -- --days=10 --out=G:/opengs_tmp/r6/blocos_step.json
# fecho de bloco (não a cada passo)
powershell -NoProfile -ExecutionPolicy Bypass -File tools/run_tests.ps1 -Tier pr
```

Critério do gate de passo (HEAD `350c411e`): `trajectory=498bd2fd`, `falências 0`, `violações 0`, `travados 0`, `drift -0,004241`, portão de comida v2 `0/179`. Qualquer diferença = passo revertido, sem tolerância (regra H1, `docs/economy/refactor/H1_log.md:3-5`).

### D. Glossário rápido

- **Kernel:** ordem do dia, invariantes, save, status, definições. Não é bloco.
- **Contrato v1:** pasta + fase + write-set congelado + fixture + teste de contrato.
- **Contrato v2:** views (`std::span`) + entrada livre por bloco (opcional).
- **Write-set:** lista de caminhos de save que a fase do bloco pode alterar.
- **Mini-dia:** uma chamada da fase do bloco sobre uma fixture, sem boot do mundo real.

---

**Fim do desenho.** Nenhum arquivo do repo foi alterado; nenhum teste foi executado. O próximo passo (se aprovado) é **F0.1+F0.2** — doc do mapa e a fixture de mercado de 3 cidades —, que já entrega o "validar mercado em segundos" sem tocar no núcleo.
