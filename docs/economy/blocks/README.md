# Blocos econômicos — mapa, donos e contrato

**Fase:** Blocos (F0.1-F0.3 + F1.1-F1.3 + F2.1-F2.2 + F3.1-F3.3, incluindo a separação de `logistics.cpp`). **Natureza:** mapa de arquitetura, fixture e contrato de teste; nenhuma mudança de lógica, dado de jogo, save, `project.godot` ou UI.

Este documento é o mapa que os passos de extração usam. Ele não substitui o código: em divergência, o código vence. O desenho completo da fase está no documento de trabalho `blocos_design.md` (fora do repositório); aqui ficam o contrato e a referência operacional.

> **Regra de honestidade.** Os números das fixtures são **dados de teste**, não dados de simulação. Nenhuma fixture fica em `data/definitions/` e nenhum código de jogo a lê.

---

## 1. Regras do contrato v1

1. **Um dono por campo.** Cada campo persistente tem um bloco escritor (ou o kernel). Leitores são livres.
2. **Porta = fase.** O ponto de entrada é a fase já existente (`SimCore::phase_x`), que passa a viver no TU do bloco. Sem mudar assinatura e sem abrir membro privado.
3. **Scratch não persistido.** Estado de trabalho do bloco sai de `SimCore` para `blocks/<b>/scratch` (membro de `SimCore`), **fora** do save e do `Snapshot`.
4. **Contrato congelado.** Cada bloco terá um `writes.json` com os caminhos de save que a fase pode alterar. O teste de contrato reprova escrita fora da lista (passo F0.3).
5. **Sem chamada cruzada nova.** Bloco chama o kernel (ledger, invariantes, save) e as funções públicas do próprio bloco. Chamada a outro bloco só pela porta declarada na tabela abaixo.
6. **Ordem do dia intocada.** `sim_day.cpp` continua a única fonte da ordem.
7. **Mover, não reescrever.** Só se move função inteira (corpo byte-idêntico). Não se divide corpo de função nesta fase.
8. **Nada de novo estado persistente, flag nova ou paralelismo novo.** `data/definitions/**` e `project.godot` ficam intocados.

---

## 2. Kernel (não é bloco)

Arquivos: `sim_day.cpp`, `sim_core.cpp` (prologue/reset/accounting/invariants/snapshot/índices/money_total), `save*`, `edge/*`, `definitions_loader`, `commands.cpp`, `actions.cpp`, `ai/*` (orquestração), `balance.cpp` (leitura de balanço), `profiling.*`.

Responsabilidades: ordem do dia, retrato/reversão, invariantes, ledger (`money_total`, `check_invariants`), save/load, status, definições e o **fechamento** (`phase_accounting`), que é transversal por natureza. O kernel não é extraído nesta fase; ele é o contrato que os blocos usam.

Não pertencem a bloco: `prologue`, `phase_reset`, `phase_accounting`, `phase_invariants`, `Snapshot`, save e status — todos tocam todos os blocos.

---

## 3. Os 9 blocos

| # | Bloco | Pasta futura | Fases (arquivo:linha) | Estado dono | Publica (status) |
|---|---|---|---|---|---|
| B1 | **Pessoas & Trabalho** | `blocks/people/` | `phase_demography` (demography.cpp:122), `phase_labor` (labor.cpp:23), `phase_strata` (strata.cpp:681), `phase_migration` (migration.cpp:747), `phase_social` (informality.cpp:1122) | `City.pop` (Pop), `City.region` (Region), `CohortCell` | `cities[].population`, `pop`, `labor`, `informal`, `dissatisfaction`, `mortality` |
| B2 | **Consumo & Cesta** | `blocks/consumption/` | `phase_income` (consumption.cpp:301), `allocate_maslow` (:1291), `consume_*` | `Pop` spend/consumption/satisfaction; `service_markets[].pop_demand` | `pop` (spend/needs), `service_sectors` |
| B3 | **Produção & Plantas** | `blocks/production/` | `phase_production` (blocks/production/production_day.cpp:19), `phase_raw` (blocks/production/raw.cpp:12), `phase_efficiency` (blocks/production/efficiency.cpp:370), `phase_plant_maintenance` (blocks/production/plant_maintenance.cpp:27), `tick_construction` (blocks/production/construction.cpp:487) | `Building`, `ConstructionProject`, `Deposit` | `buildings`, `production`, `industry` |
| B4 | **Mercado & Comércio** | `blocks/market/` | `phase_trade` (trade.cpp:4356), `trade_food` (:829), `trade_goods` (:1972), `phase_national` (:2559), `trade_national` (:2713), `phase_world` (:2964), `trade_world` (:2968), `trade_b2b_contracts` (:315), `trade_arbitrage` (:3692), `phase_prices` (prices.cpp:45), `phase_clamp` (:218) | `City.markets[125]`, `City.imported/exported/import_price/tariff_revenue`, `WorldState.in_transit`, `world_price`, `last_orders` | `products`, `light`, `trade_log`/`trade_orders`, `tariffs` |
| B5 | **Dinheiro, Bancos & Tesouro** | `blocks/money/` | `phase_credit` (monetary.cpp:389), `phase_monetary` (:381), `phase_fiscal` (fiscal.cpp:18), `phase_fx` (fx.cpp:18), `phase_bank_deposits` (sim_core.cpp:486), `bank_crisis::phase` (sim_day.cpp:291), `stock::phase` (:279), `bop::close_day` (:316) | `Bank`, `Group.cash`, `DepositInsurance`, `MonetaryState`, `FxState`, `StockExchange`, `nation_treasury`, `City` cash | `banks`, `treasury`, `central_bank`, `stock`, `balance`, `currencies` |
| B6 | **Energia** | `blocks/power/` | `phase_power` (blocks/power/dispatch.cpp), `phase_power_settle` (blocks/power/retail.cpp:48), `phase_power_settle_plant_cash` (:336), `post_power_fuel_demand` (dispatch.cpp) | `power_cities`, `power_plants`, `power_grids`, `interconnects`, `power_cash`, `energy_companies` | `power` (`get_power_status`) |
| B7 | **Agricultura & Armazenagem** | `blocks/agri/` | `phase_agriculture` (agriculture.cpp:533), `phase_storage` (storage.cpp:435) | `CropPlan`/índices, `StorageSite`, `City.agri_*` | `agriculture`, `storage` |
| B8 | **Frete & Logística** | `blocks/logistics/` | `phase_arrival` (logistics.cpp:775), `phase_fleet` (:823), portos/frotas (`init_fleets` :445), `settle_freight` (sim_core.cpp:186), `settle_transport_fee` (:214) | `WorldState.fleets`, `ports`, `in_transit` (ciclo de vida), `Fleet` | `ports`, `nations[].fleet`, `trade_log` |
| B9 | **Crise & Investimento** | `blocks/crisis/` | `phase_crisis` (crisis.cpp:1835), rota de lucro/dividendos (`investment.cpp:149`), `industry_investment_monthly` (blocks/production/industry_investment.cpp:544) | `Building.crisis_*`/`mothball`, `Group` distribuição, contadores de crise | `crisis`, `investment`, alerts |

> **IA** (`sim/ai/*`, `ai_brain.cpp`) não é bloco econômico: é **cliente de leitura** (monta `AiView` e emite comandos). Ela lê os blocos e escreve `commands`/`actions`; não entra na ordem de extração.

---

## 4. Contrato por tick (resumo)

**B1 Pessoas & Trabalho.** Lê: `Building.jobs/wage/workers`, `City.markets[food].price`, `City.service_markets[]`, `City.housing/land`, `City.power_industry_factor`, `power_service_factor`. Escreve: `Pop` (employment, labor force, wages, income, strata, satisfaction, dissatisfaction, mortalidade), `Pop.cohorts`, `Region.*`, fluxos de migração, `informal_*`. Não escreve: `markets[].stock/price`, caixa, `buildings[].revenue`.

**B2 Consumo & Cesta.** Lê: `Pop` renda/estratos/poupança, `markets[].price/stock`, `service_markets[].price/coverage`, impostos. Escreve: `markets[].demand/sold/stock` (consumo), `Pop` (gastos, consumo, satisfação, duráveis), `service_markets[].pop_demand`, poupança das famílias. Não escreve: preço, produção, caixa do governo.

**B3 Produção & Plantas.** Lê: `markets[]` (insumo e preço), `Building.workers/wage`, `City.power_*`, `infra`, `efficiency`. Escreve: `markets[].supply/stock`, `Building.revenue/costs/profit/workers/utilization/efficiency/maintenance`, `ConstructionProject`, capacidade, `bankrupt/depleted`. Não escreve: `markets[].price`, `Pop`, caixa (a não ser via porta de dinheiro).

**B4 Mercado & Comércio.** Lê: `markets[]`, caixa (porta), `ports/fleets`, `tariffs/fx`, `world_price`. Escreve: `markets[].stock/price/demand/sold/shortage/surplus/import_price`, `imported/exported/import_value/export_value/import_freight`, `in_transit`, `last_orders`, `world_price`, stats de arbitragem (scratch). Não escreve: `Pop`, `Building`.

**B5 Dinheiro, Bancos & Tesouro.** Lê: todo fluxo que move dinheiro; `money_total`. Escreve: `Bank*`, `Group.cash/deposit`, `DepositInsurance`, `MonetaryState`, `FxState`, `StockExchange`, `nation_treasury`, `treasury_*`, `gov_bonds`, `emission_today`, `bank_money_today`, `City` cash (via métodos), impostos. Não escreve: `markets[].stock`, `Building.production_efficiency`, `Pop.cohorts`.

**B6 Energia.** Lê: `Building.power_plan_mwh`, `markets[fuel].price/stock`, população, `treasury` budget. Escreve: `City.power_price/served_ratio/industry_factor/service_factor/stress/cost_*`, `power_cities/grids/plants`, `power_cash`, combustível consumido, caixa das usinas. Não escreve: `Pop`, `Building.revenue` (a conta entra em `power_cost_*`).

**B7 Agricultura & Armazenagem.** Lê: `Building` (fazendas), `markets[].price`, `Pop` necessidade, `land_capacity`, fertilizante. Escreve: `markets[].stock` (colheita), `CropPlan`/índices, `StorageSite`, `City.agri_*`, perdas. Não escreve: preço, caixa (só via portas de compra/venda).

**B8 Frete & Logística.** Lê: `in_transit`, `ports`, `fleets`, `markets[fuel]`, distância/infra. Escreve: `in_transit` (chegada/avanço), `markets[].stock` (chegada), `Fleet` (fuel/health/queue), `ports` (uso/orçamento), frete pago (porta de dinheiro). Não escreve: preço, produção.

**B9 Crise & Investimento.** Lê: `Building` (margem/caixa), `Bank` (crédito), `markets[]` (preço). Escreve: `Building.crisis_*`, `mothball`, layoffs/hires, liquidação (estoque), leilão (dono), fila de construção, distribuição de lucro dos grupos. Não escreve: `markets[].price` (a liquidação move estoque, não preço).

---

## 5. Campos compartilhados

| Campo | Escritores hoje (exemplos) | Dono proposto | Regra |
|---|---|---|---|
| `City.markets[p].stock` | produção, agricultura, armazém, chegada, consumo, comércio | **B4** | B3/B7/B8/B2 movem via `market::add/take`; o contrato congela direção e conservação |
| `City.markets[p].price` | `prices.cpp`; leitura de abertura no prólogo | **B4** | só B4 escreve |
| `City.markets[p].supply` | produção | **B3 escreve, B4 lê** | B3 declara; B4 consome |
| `demand/sold/desired/shortage/surplus` | reset (K), consumo (B2), comércio (B4), logística (B8) | **B4** (ciclo de vida) | B2/B8 movem via helper; write-set congela |
| `City.power_price/served_ratio/*_factor/*_stress` | `blocks/power/dispatch.cpp` | **B6** | ninguém mais escreve |
| `Pop.stratum_*`, `Pop.level_*` | reset (K), B1, B2 | **B1** (identidade/emprego/renda) + **B2** (gasto/consumo/satisfação) | split explícito no write-set |
| `City.firm_cash/service_cash/private_cash` | métodos de `City` | **B5** | só B5 escreve; B3/B4/B6/B8 pagam via métodos |
| `WorldState.in_transit` | comércio cria (B4), chegada remove (B8) | **B8** (ciclo de vida); B4 cria via `shipment::schedule` | contrato de chegada |
| `Building.revenue/profit` | produção (B3) e fechamento (K) | **K/B3** | `phase_accounting` fica no kernel; B3 só acumula operação |
| `WorldState.foreign_cash/transport_cash` | legado; B4/B5 | **B5** | só drenagem/medição |

---

## 6. Pirâmide de testes

| Nível | O que é | Onde | Tempo alvo | Quando roda |
|---|---|---|---|---|
| 0 — unit | regra pura (`eff::step`, `bank::`, `freight::`, `prices`) | `gdextension/tests/test_*.cpp` | ~0,5 s (doc) | todo `quick`/`pr` |
| 1 — bloco | 1 mundo mínimo por bloco, 2–3 cidades, só as fases do bloco, 1–365 mini-dias | `tests/test_<bloco>_block.cpp` + `tests/fixtures/blocks/*.json` | **< 2 s por bloco; suíte < 30 s** (estimativa) | todo `quick` |
| 2 — integração de blocos | `PocketWorld` 2 cidades, tick completo 60–90 d, sem dado real | `tests/test_block_integration.cpp` (futuro) | < 1 s (estimativa) | `quick` |
| 3 — mundo 10 d | `c1_world_ai_365.gd --days=10` (849 cidades), digest + portões | `tools/c1_world_ai_365.gd` | ~100 s debug | cada passo |
| 4 — gate longo | 90 d (`pr`) e 365 d (`nightly`) | `run_tests.ps1 -Tier pr/nightly` | 39 s–20 min / ~3 min+ | só fecho de bloco/release |

**Bloco = C++ doctest** no mesmo alvo `sim_unit_tests`, porque o núcleo é STL puro (sem godot-cpp), a fixture de bolso já existe e o build incremental de 1 TU é rápido. GDScript continua para o mundo real (c1 10 d), round-trip save/load, `status_query_test`, goldens e telas.

---

## 7. Fixtures de bloco

| Bloco | Fixture | Conteúdo mínimo | Casos (exemplos) | Tempo |
|---|---|---|---|---:|
| B4 Mercado | `market_3c.json` | 1 nação, 3 cidades, 2 bens (trigo, tábua), 10 caminhões, 1 porto, preços fixos | preço reage e respeita clamp; estoque conservado; frete/caixa soma zero; camada nacional; B2B bloqueia por cais/caixa; arbitragem compra barato | < 0,5 s |
| B6 Energia | `power_1n.json` | 1 nação, 2 cidades (1 conectada, 1 isolada), 2 usinas (gás 100 MW, hidro 50 MW), demanda fixa | mérito; preço = última ligada; racionamento; servida = geração − perdas; isolada não recebe; soma zero | < 0,2 s |
| B1 Pessoas | `people_1c.json` | 1 cidade, 2 prédios, coortes 8×5, 3 estratos | emprego com memória; salário; migração; informalidade; insatisfação; conservação de pessoas | < 1 s |
| B2 Consumo | `consume_1c.json` | 1 cidade, comida + durável + 2 serviços, renda fixa por estrato | ordem de Maslow; teto de orçamento; cesta; satisfação; caixa fecha | < 0,5 s |
| B3 Produção | `prod_1c.json` | 1 cidade, fazenda + fábrica + mina, 2 receitas | pick_recipe; falta de insumo; rampa D-125; manutenção; falência | < 1 s |
| B7 Agricultura | `agri_1c.json` | 1 cidade, 1 plano de safra, 1 silo | janela de plantio/colheita; perda; liberação do silo; 365 mini-dias | < 0,1 s |
| B8 Frete | `freight_2c.json` | 1 nação, 2 cidades, 1 frota, 1 porto | dia de chegada; diesel por modal; capacidade do porto; frete ao dono; fila | < 0,3 s |
| B5 Dinheiro | `money_1n.json` | 1 nação, 3 bancos, Tesouro, 2 cidades | crédito; sweep; resolução/bail-in; orçamento regional; câmbio; soma zero | < 1 s |
| B9 Crise | `crisis_1c.json` | 1 cidade, 2 prédios, 1 banco | demissão; crédito de giro; hibernação; leilão com conservação | < 0,5 s |

### 7.1 F0.2 — fixture de mercado entregue

- Loader: `gdextension/tests/block_world.h` + `block_world.cpp`. Monta um `WorldState` mínimo a partir de `gdextension/tests/fixtures/blocks/<bloco>.json`, reconstrói índices, semeia a frota derivada e substitui pela frota declarada.
- Fixture: `gdextension/tests/fixtures/blocks/market_3c.json` (1 nação, 3 cidades, 2 bens, 1 porto, 10 caminhões).
- Teste: `gdextension/tests/test_market_block.cpp` — carrega a fixture, roda `phase_prices` (reação + passo diário) e `phase_trade` (estoque conservado, embarque agendado, dinheiro conservado).
- A fixture não usa a cesta alimentar: os dois bens seguem o caminho `trade_goods`. O caixa declarado existe só para a liquidação fechar; não é dado de jogo.

Como rodar o bloco isolado (incremental, sem o mundo real):

```powershell
& $cmake --build gdextension/build-unit-tests --target sim_unit_tests -j 4
& gdextension/build-unit-tests/sim_unit_tests.exe -tc="mercado:*"
```

O objetivo do dono — validar uma mudança de mercado em segundos — é atendido por esse caminho. O gate de 10 d no mundo real continua sendo o passo de aceite (`498bd2fd` no HEAD `350c411e`).

### 7.2 F0.3 — contrato por diff de save entregue

- Mecanismo: `gdextension/tests/block_contract.{h,cpp}`. Serializa com `save::to_value`, achata as folhas em caminhos (`cities[0].markets[1].stock`), roda as fases do bloco, serializa de novo e compara o diff. Padrões aceitam `*` como coringa de trecho.
- Auto-teste: `test_block_contract.cpp` cobre achatamento, alteração/inserção/remoção, coringa e a carga da lista.
- Primeiro congelamento: `gdextension/tests/fixtures/blocks/contracts/market.writes.json` (B4 com `phase_prices` + `phase_trade` sobre `market_3c`). Escrita fora da lista reprova; entrada da lista sem efeito é aviso (`WARN`).
- `prologue` roda antes do retrato: é kernel (setup), não entra no diff do bloco.
- O contrato prova que o bloco **não escreve** fora da lista; leitura é livre por desenho. A caixa de cidade aparece no write-set porque o pagamento passa pela porta de `City` (dono B5, §5).
- Rodar só o contrato: `sim_unit_tests.exe -tc="contrato:*"`.

### 7.3 F1.1 — energia na pasta do bloco (movimento puro)

- `gdextension/src/sim/blocks/power/` passa a conter `grid.cpp`, `plants.cpp`, `retail.cpp`, `power_internal.h`, `power.h` e `power_bybuilding.{h,cpp}`; a pasta `sim/power/` e os arquivos soltos de energia saíram de `sim/`.
- Corpos movidos **verbatim**; mudaram só includes relativos e os quatro caminhos do `CMakeLists.txt` (mesmo alvo, sem TU nova). Nos consumidores (`world_state.h`, `construction.cpp`, `crisis.cpp`, `trade.cpp`, `save/power.cpp`, `economy_sim.cpp` e quatro testes) mudou apenas a linha de include.
- Aceite medido: `sim_unit_tests` **516/516** (22.116 asserções), sonda OFF 10 d com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,94 GB sob a guarda de 6 GB.

### 7.4 F1.2 — energia: dispatch e interconnect (movimento puro)

- `grid.cpp` saiu: `dispatch.cpp` fica com `power_day_factor`, `power_capacity_credit`, os helpers de fase (`is_industrial`, hash, `power_detail`) e `phase_power`/`post_power_fuel_demand`; `interconnect.cpp` fica com `after_load`, `seed_interconnects` e a API `SimCore` de declaração/obra (`set_power_city`, `build_power_line`, `set_power_interconnects`, `build_interconnect`).
- Corpos movidos **verbatim**; `CMakeLists.txt` troca um TU por dois no mesmo alvo.
- Aceite medido: `sim_unit_tests` **516/516** (22.116 asserções); sonda OFF 10 d com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,94 GB sob a guarda de 6 GB.

### 7.5 F1.3 — fixture e contrato de energia entregues

- Fixture: `gdextension/tests/fixtures/blocks/power_1n.json` — 1 nação (`AAA`), 2 cidades (`GRID` conectada e `ISLE` isolada), 2 usinas (gás 100 MW e hidro 50 MW) e demanda fixa pela âncora declarada (`demand_base_mwh`/`demand_income0`/`demand_loss0`), sem depender da população.
- Loader: `block_world.{h,cpp}` ganhou o bloco opcional `power` (parâmetros, estado por cidade e usinas). O `after_load` reconstrói a contagem das redes como no load do save; `pop_savings` das cidades vem da fixture para a liquidação. Nenhuma fixture é lida pelo jogo.
- Casos: `gdextension/tests/test_power_block.cpp` cobre mérito (hidro antes do gás), preço = custo da última usina ligada, hidro sozinha, racionamento acima da capacidade (teto, `ration_days`, falta), ilha isolada que não recebe a sobra da rede e soma zero na `phase_power_settle`.
- Contrato: `contracts/power.writes.json` congela `phase_power` + `phase_power_settle`; `run_block_phase` ganhou as duas fases e `prologue` continua sendo kernel (fora do diff).
- Aceite medido: `sim_unit_tests` **524/524** (22.174 asserções); sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,26 GB.

### 7.6 F2.1 — agricultura e armazenagem na pasta do bloco (movimento puro)

- `agriculture.cpp` e `storage.cpp` vão para `gdextension/src/sim/blocks/agri/`; os headers `agriculture.h`, `agriculture_demand.h` e `storage.h` continuam em `sim/` porque o kernel e outros blocos os incluem.
- Corpos movidos **verbatim** (99% de similaridade no diff); mudaram só os includes relativos dentro dos dois TUs e os dois caminhos do `CMakeLists.txt` (mesmo alvo, sem TU nova).
- Aceite medido: `sim_unit_tests` **524/524** (22.174 asserções); sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,94 GB sob a guarda de 6 GB.

### 7.7 F2.2 — fixture e contrato de agricultura entregues

- Fixture: `gdextension/tests/fixtures/blocks/agri_1c.json` — 1 nação (`AAA`), 1 cidade (`AGRO`), 1 bem (`wheat`), 1 plano de safra (plantio doy 60–90, colheita doy 150–159, 1000 ha × 3 t/ha) e 1 silo regional privado de 500 t. Declara prateleira (120 d), perda total (8%, 5% de armazenagem) e qualidade do armazém 1,0; a fixture abre no dia 149 (primeiro dia da colheita).
- Loader: `block_world.{h,cpp}` ganhou o bloco opcional `agri` (planos, prateleira/perda, qualidade e armazéns por nome) e o campo opcional `day`; usa só as portas públicas de `SimCore` (`set_crop_plan`, `set_shelf_life`, `set_crop_loss`, `set_storage_*`).
- Casos: `gdextension/tests/test_agri_block.cpp` cobre carga, plantio só na janela, colheita com perda de entrada, desvio/liberação do silo, perda mensal só na virada do mês e 365 mini-dias com conservação de massa e dinheiro.
- Contrato: `contracts/agri.writes.json` congela `phase_agriculture` + `phase_storage`; `run_block_phase` ganhou as duas fases. O caso de contrato não roda `prologue` (que avança o relógio em um dia) porque B7 não depende do preço de abertura.
- Aceite medido: `sim_unit_tests` **532/532** (22.257 asserções); sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179).

### 7.8 F3.1 — frete e logística na pasta do bloco (movimento puro)

- `freight.cpp` e `logistics.cpp` vão para `gdextension/src/sim/blocks/logistics/`. Os dois TUs **não têm header próprio**: a API é toda `SimCore::`, declarada em `sim_core.h`, que fica em `sim/` (kernel) e não se move.
- Corpos movidos **verbatim** (98% e 99% de similaridade no diff); mudaram só os quatro includes relativos dentro dos dois TUs (`"../../sim_core.h"`, `"../../profiling.h"`, `"../../sim_constants.h"`, `"../../sim_labor.h"`) e os dois caminhos do `CMakeLists.txt` (mesmo alvo, sem TU nova).
- Aceite medido: `sim_unit_tests` **532/532** (22.257 asserções); sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,94 GB sob a guarda de 6 GB.

### 7.9 F3.2 — fixture e contrato de frete/logística entregues

- Fixture: `gdextension/tests/fixtures/blocks/freight_2c.json` — 1 nação (`AAA`), 2 cidades em massas diferentes (`ORIG` em `L1`, `DEST` em `L2`, rota caminhão → navio → caminhão), 3 produtos (`wheat`, `diesel`, `jet_fuel` com preços 40/40/80), 1 frota declarada (10 caminhões, 2 navios, 1 avião, 500 de diesel, 100 de querosene, 5 de peças), 1 porto com capacidade declarada (`ORIG_PORT`, 1000 t/dia, `data_capacity`) e 2 cargas em trânsito com dia de chegada fixo (120 t de trigo para `DEST` no dia 2; 40 t de diesel para `ORIG` no dia 4). Abre no dia 0, com `external_rework.freight_owner` ligado; nada ali é dado de jogo.
- Casos em `gdextension/tests/test_logistics_block.cpp` (7): a fixture carrega 2 cidades, 1 frota, 1 porto e 2 cargas (e a capacidade declarada não é sobrescrita pela fórmula de população); o embarque chega no dia agendado (dia 1 nada, dia 2 trigo em `DEST` e libera 2 caminhões + 1 navio, dia 4 diesel em `ORIG`, repetir o dia não entrega de novo); o diesel por modal segue a `ModeSpec` na rota da fixture (`route_demand`, `fleet_reserve`, teto por combustível curto e a decomposição tarifa × combustível por modal); o porto acima da capacidade entra em fila e paga demurrage (1500 t num cais de 1000 t/dia = 500 t de fila, 12 h, depois 200 t levam a fila a 700 t); o frete pago sai do pagador e chega ao dono da frota (soma zero no `money_total`, `freight_owner_activity`, e a flag desligada credita o caminho histórico); o contrato `logistics.writes.json` carrega (`block`, `fixture`, 2 fases); e `freight_2c` só escreve os caminhos congelados (dia 2, nenhum leaf fora da lista).
- Contrato: `contracts/logistics.writes.json` congela `phase_arrival` + `phase_fleet`, com `allow` em `cities[*].markets[*].stock` e nas dez chaves de `in_transit[*]` (`to_city`, `product`, `amount`, `arrival_day`, `fleet_nation`, `fleet_trucks`, `fleet_ships`, `fleet_planes`, `diesel`, `jet_fuel`). O caso não roda `prologue` (B8 não depende dele) e abre no dia 2, o da chegada do primeiro embarque.
- Aceite medido: `sim_unit_tests` **539/539** (22.373 asserções); sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179) e pico de 1,94 GB sob a guarda de 6 GB.
- Limites honestos do F3.2: (i) a fixture declara **só o cais de origem** (`ORIG_PORT`); o cais de destino do caso de diesel é scaffolding do teste (`DEST_PIER`, criado no próprio `TEST_CASE` e comentado como andaime); (ii) o **frete aéreo é provado apenas por `ModeSpec`** — `route_demand` só emite caminhão (mesma massa) ou caminhão+navio+caminhão, e o avião aparece na tarifa unitária/`make_leg`, nunca como perna real; (iii) `phase_fleet` **não tem chave de save congelada** — num dia comum ela só zera medidores de runtime, que não vão ao save, e o contrato cobre apenas `in_transit` e estoque de mercado.

### 7.10 F3.2 — logistics.cpp em ports/fleets/arrival (movimento puro)

- `gdextension/src/sim/blocks/logistics/logistics.cpp` (954 linhas) saiu; a pasta fica com três TUs, na ordem relativa original de cada um:
  - `ports.cpp` (353 linhas, 332 de lógica) — `tick_port_expansion`, `nearest_port`, `find_port`, `city_index_near`, `init_port_capacities`, `reset_port_usage`, `port_charge`, `port_budget_on`, `ensure_port_budget_day`, `port_remaining_tons`, `port_budget_limit`, `port_budget_consume`, `port_food_reserve_today_t` e `ensure_port_food_reserve`;
  - `fleets.cpp` (442 linhas, 416 de lógica) — `fleet_release`, `fleet_iteration_guard`, `init_fleets`, `route_demand`, `fleet_capacity_scale`, `fleet_reserve`, `fleet_fuel_price`, `fleet_buy_core`, `nation_sim_population`, `nation_income_index` e `nation_food_secure`;
  - `arrival.cpp` (197 linhas, 179 de lógica) — `phase_arrival` e `phase_fleet`.
- Corpos movidos **verbatim**: as 927 linhas movidas são byte a byte as do TU antigo — a região 23–953 do TU antigo tem 931 linhas / 35.048 bytes (as 4 linhas em branco entre funções entram na conta) — e os três TUs somam 992 linhas / 36.608 bytes, já com o cabeçalho de cada arquivo (47 linhas), os separadores (15) e o fecho de namespace (3). O diff só realoca. Similaridade no diff (`git diff -C --find-copies-harder`, sobre `7a91bec5`): `ports.cpp` 34%, `fleets.cpp` 44%, `arrival.cpp` 21%. Um `fleet_iteration_guard` que morava entre funções de porto foi para `fleets.cpp` pelo uso real (lê `ws_.fleets`).
- O único código novo é `gdextension/src/sim/blocks/logistics/logistics_internal.h` (24 linhas): `safe_nonneg` nasceu no namespace anônimo do TU único e agora é `inline` em `ogs::logistics_detail`, **mesmo corpo** (só ganhou `inline` para caber no header); cada TU inclui o header e faz `using ogs::logistics_detail::safe_nonneg;` em escopo de arquivo, então as chamadas ficam textualmente iguais.
- Includes por TU reduzidos ao uso real: `sim_labor.h` e `<array>` eram mortos no TU antigo e não foram replicados; `profiling.h` só em `arrival.cpp` (`OGS_SIM_ZONE`/`OGS_SIM_PHASE_LAP`), `sim_constants.h` nos três, `<unordered_map>` em `ports`/`fleets`, `<cmath>` em `fleets`.
- `CMakeLists.txt`: no alvo `opengs_sim` (STATIC) um TU virou três (`arrival.cpp`, `fleets.cpp`, `ports.cpp`); nenhum alvo novo e nenhum header de kernel tocado — a API continua toda `SimCore::` em `sim/sim_core.h`.
- Aceite medido: `sim_unit_tests` **539/539** (22.373 asserções), exit 0; sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179, mediana 1,0000) e pico de 1,94 GB sob a guarda de 6 GB.
- Nota de rótulo: esta é a linha **F3.2** da tabela F3.x (separação em 3 TUs). A entrega de §7.9 também foi rotulada "F3.2" na ocasião, mas refere-se à linha F3.4 da tabela (fixture + contrato).

### 7.11 F3.3 — settlement do frete no bloco (movimento puro)

- `SimCore::settle_freight` e `SimCore::settle_transport_fee` saíram de `sim_core.cpp` (linhas 186–228) e foram para `gdextension/src/sim/blocks/logistics/freight.cpp`, dentro do `namespace ogs` já existente, antes de `} // namespace ogs`. É o mesmo TU da B8 (S8); **nenhuma TU nova** e o `CMakeLists.txt` fica intocado (o alvo continua `opengs_sim`).
- Corpos movidos **verbatim**: as 43 linhas extraídas de `sim_core.cpp` (186–228, incluindo a linha em branco entre as duas funções) batem byte a byte com o bloco colado em `freight.cpp` — SHA256 idêntico (`C1F3058B…`) e `Compare-Object` vazio. `sim_core.h` não muda (as declarações continuam em `SimCore`); `phase_freight_return` fica onde está (fora do escopo).
- Includes: `freight.cpp` ganhou `#include "../../bop.h"` (de `blocks/logistics/` para `sim/`), por causa de `bop::note_ca` em `settle_freight`; `ws_.r3.note_freight_owner` já vinha de `sim_core.h → world_state.h`. Os includes de `sim_core.cpp` ficam (`bop.h` continua usado em `bop::reset_day`).
- Aceite medido: `sim_unit_tests` **539/539** (22.373 asserções), exit 0; sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179, mediana 1,0000) e pico de 1,94 GB sob a guarda de 6 GB.

### 7.12 F4.1 — crise e investimento na pasta do bloco (movimento puro)

- Origem → destino: `gdextension/src/sim/crisis.cpp` (1.841 linhas) → `gdextension/src/sim/blocks/crisis/crisis.cpp`; `gdextension/src/sim/investment.cpp` (286 linhas) → `gdextension/src/sim/blocks/crisis/investment.cpp`. Os dois TUs, um `namespace ogs::crisis` e outro `namespace ogs`, ficam **exatamente** como estavam (mesmo namespace, nenhuma função renomeada, nenhuma reordenada).
- O que mudou: **só os includes relativos dentro dos dois TUs** e **2 caminhos do `CMakeLists.txt`** (`src/sim/crisis.cpp` → `src/sim/blocks/crisis/crisis.cpp`; `src/sim/investment.cpp` → `src/sim/blocks/crisis/investment.cpp`), no mesmo alvo `opengs_sim` (STATIC) — **nenhum alvo novo, nenhuma TU nova**. Em `crisis.cpp`: 8 includes ganharam `../../` (`crisis.h`, `balance.h`, `bank.h`, `bank_crisis.h`, `bop.h`, `efficiency.h`, `sim_core.h`, `treasury.h`) e o include do setor de energia virou `#include "../power/power_internal.h"` (era `"blocks/power/power_internal.h"`). Em `investment.cpp`: 4 includes ganharam `../../` (`sim_core.h`, `profiling.h`, `sim_constants.h`, `sim_labor.h`). Nenhum consumidor inclui `crisis.cpp`/`investment.cpp`, então não houve include a corrigir fora dos dois TUs.
- Headers que ficaram em `sim/`: `crisis.h` (é a API do bloco e tem 26 sítios consumidores — `actions.cpp`, `ai/ai_phase.cpp`, `ai/ai_private.cpp`, `services.cpp`, `trade.cpp`, `industry_investment.cpp`, `save_state.cpp`, `blocks/power/retail.cpp` com `"../../crisis.h"`, `edge/commands_bridge.cpp`, `economy_sim.cpp` e 4 testes), `bank_crisis.h` e todo o resto do kernel. `investment.cpp` **não tem header próprio** e não inclui nenhum header exclusivo do bloco (`investment_endogenous.h`/`investment_industry.h` não estão entre seus includes), logo nada precisou sair de `sim/`. `phase_plant_maintenance` e `industry_investment.cpp` **não se movem** — ficam para o F5.
- Prova de verbatim: removendo as linhas `#include`, o corpo dos dois arquivos é byte a byte o do HEAD — SHA-256 do corpo `36644f33d74afa8d9e4c93205d0e59d02db80023ba795d23fbdbf2c4c6136a12` (crisis) e `1c84de743d966c65f4855106d134e9b416e32e9f580b873efbdce6e03e36885c` (investment), idênticos antes e depois; a contagem de linhas não muda (1.841 → 1.841, 286 → 286), o que mostra que cada include continua ocupando uma linha. O diff (`git diff HEAD -M30% -C`) reconhece realocação pura: `crisis.cpp` 99% e `investment.cpp` 98% de similaridade.
- Aceite medido: `sim_unit_tests` **539/539** (22.373 asserções), exit 0; sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179, mediana 1,0000) e pico de 1,94 GB sob a guarda de 6 GB. O build recompilou só os 2 TUs movidos e relinkou.

### 7.13 F4.2 — fixture e contrato de crise entregues

- Fixture: `gdextension/tests/fixtures/blocks/crisis_1c.json` — 1 nação (`AAA`), 1 cidade (`CRIS`), 1 bem (`planks`, preço 60) e **2 prédios**: `CRIS_SAWMILL` (privado, 20 vagas, salário 4, com `loss_days` 20 — a demissão) e `CRIS_HANGAR` (grupo `national:AAA_MILL`, 10 vagas, opex 200, **hibernado desde o dia 0** — a manutenção da hibernação). Declara 2 grupos (`AAA_MILL` vendedor com 5.000 de caixa; `AAA_BUYER` comprador com 50.000) e **1 banco público** (`AAA Public Bank`) pela porta de papel declarado. Abre no dia 0, sem `prologue`: o contrato lê o retrato tal como um save em curso.
- Loader: `block_world.{h,cpp}` ganhou o bloco opcional `crisis` — parâmetros pela mesma porta do jogo (`crisis::apply_params`, o `set_crisis_params` da fachada), bancos por `(nação, papel)` via `bank::ensure` (nunca inventa banco; ausente mantém o default do loader) e estado da escada por prédio (`loss_days`, `workers`, `utilization`, `last_utilization`, `crisis_stage`, `last_layoff_day`, `last_credit_day`, `last_liquidation_day`, hibernação). `block_contract.cpp` passou a aceitar `phase_crisis` em `run_block_phase`, que chama `SimCore::phase_crisis` (a fase do B9 mais o delta bancário em `bank_money_today`).
- Casos: `gdextension/tests/test_crisis_block.cpp` — **5 casos `crise:`** (a fixture carrega 1 cidade/2 prédios/1 banco; demissão paga a rescisão e conserva o dinheiro; crédito de giro cria depósito/dívida e respeita o teto; hibernação paga manutenção e reabertura com custo; leilão transfere o prédio com conservação, em 2 subcasos — com comprador e sem comprador) e **2 casos `contrato:`** (`crisis.writes.json` carrega; `crisis_1c` só escreve os caminhos congelados).
- Contrato: `contracts/crisis.writes.json` congela `phase_crisis` com **11 folhas** de `allow`: `buildings[0].crisis_stage`, `buildings[0].jobs`, `buildings[0].last_layoff_day`, `cities[0].firm_cash`, `cities[0].pop.savings`, `cities[0].pop.strata.savings[0]`, `cities[0].service_cash`, `crisis.jobs_cut`, `crisis.layoffs`, `crisis.severance_paid` e `groups[0].cash`. A fase reage ao `loss_days` dos prédios: demissão com rescisão no privado (família recebe, dono paga) e manutenção mínima do hibernado do grupo (dono paga, serviços recebem), mais os contadores da D-126.
- Conservação por leitura do teste (`SimCore::money_total`): demissão (`money_total` inalterado; `firm_cash` − paid = `pop.savings` + paid), crédito de giro (o único fluxo que **aumenta** o total, em +concedido, com o mesmo valor em `bank_money_delta_total`), hibernação (hibernar não move dinheiro; reabrir transfere `firm_cash` → `service_cash` com total fixo) e leilão (compra transfere comprador → vendedor; sem comprador, nenhum dinheiro se move e o prédio é marcado falido).
- Aceite medido: `sim_unit_tests` **546/546** (22.484 asserções), exit 0; subconjuntos `-tc="crise:*"` **5 casos / 100 asserções** e `-tc="contrato:*"` **13 casos / 79 asserções**; sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift -0,004241, portão 0/179, mediana 1,0000) e pico de 1,96 GB sob a guarda de 6 GB. Nenhum TU de `gdextension/src/**` mudou.
- Limites honestos do F4.2: (i) a fixture é **andaime puro** — nenhum número dela é dado de simulação; (ii) os parâmetros da D-126 são os **defaults compilados** (`data/definitions/economy/crisis.json`) e `crisis.params` na fixture só liga `enabled=1`; o teste lê o estado, não repete o número; (iii) o contrato de `phase_crisis` exercita **demissão + manutenção da hibernação**, enquanto **liquidação (degrau 4), crédito pela escada e leilão** são provados pelas ações públicas (`crisis::liquidate_stock`, `borrow_*`, `auction`), não pelo diff de fase.

### 7.14 F5.1 (parcial) — manutenção/investimento industrial em `blocks/production/`

- Origem → destino, em **dois commits**: `23388b90` faz o split verbatim dentro de `gdextension/src/sim/` (`industry_investment.cpp` → `industry_investment.cpp` + `plant_maintenance.cpp` + `production_internal.h`) e `99aab251` faz o `git mv` dos dois arquivos novos para `gdextension/src/sim/blocks/production/`.
- O que mudou de pasta: `gdextension/src/sim/blocks/production/plant_maintenance.cpp` (67 linhas — `SimCore::set_investment_industry` e `SimCore::phase_plant_maintenance`) e `gdextension/src/sim/blocks/production/production_internal.h` (37 linhas — header interno do bloco).
- O que **fica** no kernel, em `gdextension/src/sim/industry_investment.cpp` (932 linhas): os helpers do namespace anônimo (`industry_owner_cash`, `refresh_reopen_downstream_signal`, `industry_debit_owner`, `industry_has_local_input`, `industry_has_import`, `industry_unmet_share`, `industry_has_downstream`, `industry_note`), a observação do livro (`industry_investment_observe`), o fechamento mensal (`industry_investment_monthly`) e a obra (`industry_start_project`). O TU **não** foi dividido ao meio por bloco: só as duas funções que a manutenção usa saíram.
- Helper compartilhado: `industry_capital_per_capacity` nasceu no namespace anônimo do TU único e agora é `inline` em `ogs::production_detail` (`production_internal.h`); as duas TUs fazem `using ogs::production_detail::industry_capital_per_capacity;` em escopo de arquivo, então as chamadas ficam textualmente iguais e existe **uma** definição só (verificado por `git grep`).
- Prova de verbatim do helper: o corpo (15 linhas, da linha `if (investment_industry::valid_capital_per_capacity(` ao `}` final) tem SHA-256 `7523740286dd6d533df94ed07e9c532692731de6e9708d8799af20b9426a2b0e` **idêntico** ao do HEAD base `8666d27c`; a assinatura só ganhou `inline` e o namespace mudou. Os corpos de `set_investment_industry` e `phase_plant_maintenance` viajaram byte a byte (o commit `23388b90` escreve os dois como cópia do TU antigo; o `99aab251` só reescreve `#include` e caminhos do CMake).
- `CMakeLists.txt`: no alvo `opengs_sim` (STATIC) **um caminho** trocou (`src/sim/plant_maintenance.cpp` → `src/sim/blocks/production/plant_maintenance.cpp`); o `production_internal.h` é header, não entra no alvo. Nenhum alvo novo, nenhuma outra TU tocada.
- Includes: `plant_maintenance.cpp` aponta `../../sim_core.h`, `../../investment_industry.h` e `../../world_state.h` (de `blocks/production/` para `sim/`); `industry_investment.cpp`, que fica no kernel, inclui `blocks/production/production_internal.h`.
- Aceite medido (independente, nesta rodada de QA): `git diff --stat 8666d27c..HEAD -- gdextension` = **4 arquivos** (`CMakeLists.txt`, `plant_maintenance.cpp`, `production_internal.h`, `industry_investment.cpp`), com `sim_core.{h,cpp}` e `sim_day.cpp` **fora** do diff; `cmake --build G:/opengs_tmp/r6/build-unit-tests` exit 0; `sim_unit_tests` **546/546** (22.484 asserções), exit 0; sonda OFF 10 d sob lock com `trajectory_sha256 498bd2fd433820ae2b17a6070293760286bb527550b5d596eab3dc0e61a78a56` — o hash do pai.
- **Limite honesto — F5.1 está PARCIAL:** a linha F5.1 da tabela de §4.3 pede `production.cpp`, `efficiency.cpp`, `construction.cpp` **e** `industry_investment.cpp` (manutenção/investimento) em `blocks/production/`. Entregue só a parte de manutenção/investimento. Continuam no kernel, em `gdextension/src/sim/`: `production.cpp`, `efficiency.cpp` e `construction.cpp` (e `bootstrap.cpp`/`goods_seed*.cpp`, que a própria tabela mantém no kernel). Também não houve, nesta etapa, fixture nem contrato de save para o bloco Produção — só movimento puro. **Superado por §7.15 (F5.1 fechado).**

### 7.15 F5.1 (fechado) — `production`/`efficiency`/`construction`/`industry_investment` em `blocks/production/`

- Origem → destino, em **um commit** (`b19eebe0`, pai `e439a87f`), por `git mv` dentro de `gdextension/src/sim/`: `production.cpp` (1.489 linhas) → `blocks/production/production.cpp`; `efficiency.cpp` (434) → `blocks/production/efficiency.cpp`; `construction.cpp` (613) → `blocks/production/construction.cpp`; `industry_investment.cpp` (932) → `blocks/production/industry_investment.cpp`. Nenhuma função renomeada ou reordenada; os TUs ficam no mesmo `namespace ogs`.
- O que mudou: **só os includes relativos dentro dos 4 TUs** (29 linhas `#include`, 29 saídas e 29 entradas: `../../` para `sim/`, `"../power/power.h"` para o bloco de energia e `"blocks/production/production_internal.h"` → `"production_internal.h"`, já que o header interno está na mesma pasta) **e 4 caminhos** do `CMakeLists.txt` no alvo `opengs_sim` (STATIC) — `src/sim/<x>.cpp` → `src/sim/blocks/production/<x>.cpp`, um por TU. Nenhum alvo novo, nenhuma TU nova, nenhum consumidor precisou mudar include.
- Headers ficam no kernel: `construction.h`, `efficiency.h`, `industry_investment.h`/`investment_industry.h` e a API toda em `sim_core.h` continuam em `gdextension/src/sim/` (os TUs apontam `../../`). `bootstrap.cpp` e `goods_seed*.cpp` ficam no kernel **por definição** (semente/definição de dado) — a linha F5.1 da tabela de §4.3 já os excluía.
- Prova de verbatim: removendo as linhas `#include`, o corpo dos 4 arquivos é byte a byte o do pai. SHA-256 idêntico antes e depois: `construction` `6e5dbe9cddbed9f63854df7072c4cf5c91abf9e6481b18b9c07c3dc57b1ca225`, `efficiency` `f901a475d81c01d0d016f49a2a9f2a6886acd54116768cac879476735ef91dee`, `industry_investment` `57ce072eedfb0ac4d7dc2cffad138568afc5bd75b2bffdb55f3eb29017111a4a`, `production` `5aaae41513bd84838a4998abd9c9ac910003cf8f63b7a9de3a21f67cc6e14f91`. A contagem de linhas não muda (1.489/434/613/932) e o `git diff -M` reconhece realocação pura (98%/99%/99%/99%). A prova por arquivo inteiro cobre todas as 24 definições `SimCore::` dos 4 TUs (5/1/3/15, na ordem construction/efficiency/industry_investment/production, contadas por `^…SimCore::…(`) — é mais forte que uma contagem por função.
- Aceite medido (QA independente, 10/12/2026): `git diff --stat e439a87f..HEAD -- gdextension/src/sim/sim_core.h gdextension/src/sim/sim_core.cpp gdextension/src/sim/sim_day.cpp project.godot data/definitions i18n.csv` = **vazio** (0 linhas); `git diff e439a87f..HEAD -U0 -- gdextension/CMakeLists.txt` = **4 pares +/− de caminho**; `sim_unit_tests` do build `G:/opengs_tmp/r6/build-unit-tests` — binário de 03:13:23, posterior à cópia dos TUs (03:12:12), executado **sem rebuild** nesta auditoria — **546/546** casos e **22.484** asserções, exit 0; sonda OFF 10 d sob lock com `trajectory_sha256 498bd2fd433820ae2b17a6070293760286bb527550b5d596eab3dc0e61a78a56` (falências 0, violações 0, travados 0, drift −0,004241, portão 0/179, mediana 1,0000) e pico de 1,94 GB sob a guarda de 6 GB; re-execução completa da sonda sob lock nesta auditoria (`f51_off10_qa.json`, 10/12/2026 03:19, `threads=1`) gerou JSON de **71.879.020 bytes** (o mesmo tamanho) e o **mesmo** `trajectory_sha256`, com falências 0, violações 0, travados 0 e drift −0,004241 — determinismo confirmado.
- O que **NÃO** entrou: o split de `production.cpp` (linha F5.2 da tabela) e a **fixture + contrato por diff de save do bloco Produção** (linha F5.3). A tabela de §4.3 do `blocos_design.md` numera o split como F5.2 e a fixture/contrato como F5.3.

### 7.16 F5.2 — `production.cpp` em 4 TUs (`recipe`/`production_day`/`raw`/`mines`)

- Origem → destino, em **um commit**, `production.cpp` (1.489 linhas) → `gdextension/src/sim/blocks/production/` com **4 TUs**: `recipe.cpp` (108 linhas — `extraction_efficiency`, `base_price`, `food_product`, `food_calories`, `pick_recipe`, `effective_productivity`), `production_day.cpp` (1.190 — `phase_production`), `raw.cpp` (129 — `phase_raw`) e `mines.cpp` (92 — `depth_opex_factor`, `is_mine_building`, `mine_stage_factor`, `mine_deepen_capacity`, `mine_deepen_cost`, `mine_deepen_days` e `set_mine_stage`, levando os comentários de cada função, inclusive o bloco D-086). Nenhuma função renomeada, alterada, dividida ou reordenada — as 15 definições `SimCore::` continuam as mesmas e todas as declarações seguem em `sim_core.h` (nenhuma linha nova lá).
- `effective_productivity` vai para `recipe.cpp`, **não** para `production_day.cpp`: nenhuma TU de fase a chama (só `labor.cpp` e `informality.cpp`, que a alcançam pela declaração em `sim_core.h`). Assim `production_day.cpp`/`raw.cpp`/`mines.cpp` ficam só com as funções da fase e `recipe.cpp` com as utilidades compartilhadas do bloco.
- O que mudou: **só** os `#include` de cada TU — reduzidos ao uso real, nunca acrescentando um include que não existia no TU antigo (`recipe.cpp`: `sim_core.h`, `sim_constants.h`, `<algorithm>`; `production_day.cpp`: `sim_core.h`, `agriculture_demand.h`, `efficiency.h`, `goods_demand.h`, `goods_seed.h`, `profiling.h`, `sim_constants.h`, `<algorithm>`, `<array>`, `<cmath>`, `<map>`; `raw.cpp`: `sim_core.h`, `bop.h`, `profiling.h`, `<algorithm>`; `mines.cpp`: `sim_core.h`, `sim_constants.h`, `<algorithm>`, `<cmath>`) — e **1 caminho → 4** no alvo `opengs_sim` (STATIC), na ordem textual original (`recipe.cpp`, `production_day.cpp`, `raw.cpp`, `mines.cpp`). `sim_labor.h` (não usado por nenhuma das 4 TUs), `<cstdio>` e `<cstdlib>` saíram. Nenhum alvo novo, nenhum header novo, nenhum consumidor mudou include.
- `production_internal.h` **não** mudou: `production.cpp` não tinha namespace anônimo nem helper livre compartilhado entre as futuras TUs (o único helper do bloco continua `industry_capital_per_capacity`), então nada foi promovido a `inline`.
- Prova de verbatim por função (SHA-256 do corpo, da linha da assinatura ao `}` de fechamento, comentários internos inclusos; antes = `git show HEAD:gdextension/src/sim/blocks/production/production.cpp`, depois = os 4 TUs) — as 15 batem: `extraction_efficiency` `0827394f…`, `base_price` `8d4409e7…`, `food_product` `16a83594…`, `food_calories` `de639b20…`, `pick_recipe` `6d3afe67…`, `phase_production` `1f0f177f…`, `phase_raw` `cac38bd5…`, `depth_opex_factor` `f8b0f9bc…`, `is_mine_building` `6c446e95…`, `mine_stage_factor` `c2569499…`, `mine_deepen_capacity` `4a056e2f…`, `mine_deepen_cost` `e03b3359…`, `mine_deepen_days` `470bc835…`, `set_mine_stage` `dfa91dfd…`, `effective_productivity` `3daf9ed3…`.
- Prova global: (a) o número que vale é o de cima — **15/15** funções com SHA-256 do corpo idêntico antes/depois; (b) na remontagem dos 4 TUs **na ordem original**, as **1.452 linhas não vazias** são idênticas, e o SHA-256 calculado **ignorando as linhas vazias** é `988ccd41fe5ed9380a6d9aa3f1fc7698f093e447d44d0cc36c54b274a61bed77` dos dois lados; (c) a diferença literal, na concatenação crua dos 4 arquivos, fica restrita a **3 linhas em branco de fronteira de arquivo** (1 inserida, 2 removidas) — nenhuma linha de código; normalizando essas fronteiras, as duas strings coincidem e o SHA-256 do corpo (linhas 23-1488 do TU antigo, **63.367 bytes**, sem newline final) é `a8b16880a731703dfc0a5906d6e6d58107c31447f13c87d1ed819cd84d0e6c33` nos dois lados. `blocks/production/` passa a ter **8 TUs**.
- Aceite medido: `git diff --stat 4238fb7a..HEAD -- gdextension/src/sim/sim_core.h gdextension/src/sim/sim_core.cpp gdextension/src/sim/sim_day.cpp project.godot data i18n.csv decisions.json` = **vazio**; `cmake --build …/build-unit-tests` exit 0; `sim_unit_tests` **546/546** (22.484 asserções), exit 0; a DLL **debug** foi reconstruída a partir dos 4 TUs (`build-debug`) antes da sonda, para a sonda exercitar o split de fato; sonda OFF 10 d sob lock `trajectory_sha256 498bd2fd433820ae2b17a6070293760286bb527550b5d596eab3dc0e61a78a56` (falências 0, violações 0, travados 0, drift −0,004241, portão 0/179, mediana 1,0000), JSON de **71.879.020 bytes** — o mesmo tamanho do pai.

### 7.17 F5.3 — fixture e contrato do bloco Produção

- Fixture: `gdextension/tests/fixtures/blocks/prod_1c.json` — 1 nação (`AAA`), 1 cidade (`PROD`), 4 bens (`wheat` 40, `ore` 40, `steel` 80, `coal` 40) e **3 prédios**: `PROD_FARM` (fazenda primária, 100 t/d, eficiência declarada 0,20), `PROD_MINE` (mina primária, 50 t/d, eficiência 0,25, jazida de 400 kt com o estágio aberto e **60 kt já extraídos** — fator de estágio 0,7) e `PROD_MILL` (fábrica madura, 100 t/d, receita `steel_from_ore` de 1:1). O mercado abre com 1.000 t de `ore`, 100 t de `sold_prev` no `steel` (sinal de venda para a fase industrial), 30 t de `coal` e teto externo de 60 t/d no carvão; `wheat` é a cesta alimentar. `seed_public_bank` desligado e caixa da cidade **0** (o caso de sem-caixa). Abre no dia 0, sem `prologue`. Todo número é andaime de teste, não dado de jogo.
- Loader (`block_world.{h,cpp}`): `sold_prev` no leitor de mercado (chave nova; default = struct) e o bloco opcional `production`, **aditivo** — `cities` (`suitability`/`external_demand` por NOME do bem), `deposits` (`reserve_kt`/`remaining_kt`/`quality`/`depth_m`) e `buildings` (`workers`, `production_efficiency`, `efficiency_days`, `transition_days`, `equipment`, `refinery_mode`, `ramp_days`, `capital_stock`, `stage` via `SimCore::set_mine_stage` e `stage_mined_kt`). A cesta alimentar declarada passou a dimensionar `pop.desired_by_category`/`consumed_by_category` como no load (`save/pop.cpp`); sem cesta os vetores continuam vazios e nenhuma fixture anterior muda. O `stage` usa só porta pública (`set_mine_stage`) e a jazida entra pelo `WorldState`, como nos blocos anteriores.
- Casos em `gdextension/tests/test_production_block.cpp` (9): a fixture carrega fazenda/mina/fábrica (classificação D-125, jazida e estágio, cesta, `sold_prev`); **rampa** — `phase_efficiency` soma exatamente `eff::step` da curva e a produção do dia é `capacidade × eficiência`, subindo por 4 dias até o teto sem equipamento; **insumo disponível** — a fábrica entrega `capacidade × eficiência`, consome `ore` 1:1, publica `input_value`/`revenue_by_product` e não move caixa; **sem insumo** — `ore` zerado (mina hibernada no próprio caso, como andaime) dá saída 0, estoque 0 e demanda publicada; **sem caixa** — `industry_investment_monthly` (flags do investimento endógeno ligadas no teste) sobe `loss_days`, decai o ativo 2× (capacidade, vagas e equipe), não move dinheiro e a produção do dia seguinte cai com o teto; **mina** — extração debita `stage_mined_kt` e o saldo contábil da jazida (`remaining_kt`/`extracted_kt`); **raw** — `phase_raw` exporta o carvão (`coal`), credita o caixa da firma contra `foreign_cash` e conserva massa e dinheiro; e 2 de contrato.
- Contrato: `contracts/production.writes.json` congela `phase_production` + `phase_raw` com **16 folhas** de `allow`: `buildings[1].last_utilization`, `buildings[1].stage_mined_kt`, `cities[0].deposits.ore.{remaining,extracted}_kt`, `cities[0].exported[*]`, `cities[0].export_value[*]`, `cities[0].firm_cash`, `cities[0].markets[*].{stock,demand,sold,desired,supply}`, `cities[0].revenue_by_product[*]`, `consumed_total[*]`, `foreign_cash` e `produced_total[*]`. A mina muda `last_utilization` de 1,0 para 0,7 (estágio já operado), então a folha não é decorativa. `run_block_phase` ganhou as duas fases. `phase_plant_maintenance` fica **fora**: com as flags R6 desligadas na fixture ela só escreve medidores de runtime que não vão ao save.
- Aceite medido: `cmake --build …/build-unit-tests` exit 0; `sim_unit_tests` **555/555** casos e **22.599** asserções, exit 0; subconjuntos `-tc="producao:*"` **7 casos / 102 asserções** e `-tc="contrato:*"` **15 casos / 92 asserções**; sonda OFF 10 d sob lock com `trajectory=498bd2fd` (falências 0, violações 0, travados 0, drift −0,004241, portão 0/179, mediana 1,0000), JSON de **71.879.020 bytes** e pico de **1,94 GB** sob a guarda de 6 GB. Nenhum arquivo de `gdextension/src/**` mudou (diff só em `tests/` + o registro no `CMakeLists.txt`).
- Limites honestos do F5.3: (i) a fixture é **andaime puro**; (ii) o caso de **sem insumo** hiberna a mina no próprio `TEST_CASE` para o `ore` ficar zerado de fato no mesmo dia (a mina repõe o insumo antes da fábrica) e o caso de **sem caixa** liga `set_investment_endogenous`/`set_investment_industry` pelas portas públicas para o fechamento mensal rodar; (iii) a **falência** é provada pelo fechamento mensal industrial (`industry_investment_monthly`), não por `phase_production` — a fase de produção não paga manutenção; (iv) `phase_efficiency` **não** está no contrato: a rampa é provada pela chamada direta da fase, e congelá-la exigiria mais folhas de `buildings[*]`; (v) `workers` é declarado na fixture — o mercado de trabalho é da B1.

### 7.18 F6.1 — Pessoas na pasta do bloco (movimento puro)

- Origem → destino, em **um commit** por `git mv` dentro de `gdextension/src/sim/`: `demography.cpp` (229 linhas, 9.329 B) → `blocks/people/demography.cpp`; `cohorts.cpp` (526, 18.397 B) → `blocks/people/cohorts.cpp`; `strata.cpp` (798, 31.096 B) → `blocks/people/strata.cpp`; `migration.cpp` (829, 30.211 B) → `blocks/people/migration.cpp`; `underemployment.cpp` (129, 5.326 B) → `blocks/people/underemployment.cpp`. Nenhuma função renomeada, alterada, dividida ou reordenada; os 5 TUs continuam no `namespace ogs`.
- O que mudou: **só** os `#include` de cada TU — **21 linhas**, todas entre aspas ganhando `../../` (`../../sim_core.h`, `../../cohorts.h`, `../../profiling.h`, `../../sim_constants.h`, `../../education.h`, `../../informality_endogenous.h`, `../../sim_labor.h`, `../../underemployment.h`, `../../urban_types.h`, `../../housing.h`) — e **5 caminhos** do `CMakeLists.txt` no alvo `opengs_sim` (STATIC), na **ordem textual original** das linhas 90–100: `src/sim/demography.cpp`, `src/sim/cohorts.cpp`, `src/sim/strata.cpp` (bloco contíguo) e, isolados entre TUs que ficam no kernel (`region.cpp`, `property.cpp`…), `src/sim/migration.cpp` e `src/sim/underemployment.cpp` — cada um virou `src/sim/blocks/people/<x>.cpp`, 1 caminho → 1 caminho. Nenhum alvo novo, **nenhuma TU nova**, nenhum include acrescentado ou removido.
- Headers ficam no kernel, em `gdextension/src/sim/`: `cohorts.h`, `underemployment.h`, `education.h`, `sim_labor.h`, `urban_types.h`, `housing.h`, `informality_endogenous.h` e a API em `sim_core.h`. Nenhum header novo foi criado (`people_metrics.h` e os demais seguem onde estão) e nenhum consumidor precisou mudar include: quem inclui esses headers continua apontando para `sim/`.
- Prova de verbatim: removendo as linhas `#include`, o corpo dos 5 arquivos é **byte a byte** o do HEAD (comparação em bytes do blob `HEAD:gdextension/src/sim/<x>.cpp` contra o arquivo novo, sem passar por re-encode). SHA-256 do corpo idêntico nos 5: `demography` `d3d714c5244f875a420b136d9e9f0ada4503cb58058d1d943aa33be1db46999a`, `cohorts` `7d10cb643094bda20094a55319b5b92dedcb4924eb5e2a748eed9be2d530fcc1`, `strata` `31f50a33597b4dd93668794b225a826d10b39eec2f68cb915570d81b74236fa9`, `migration` `cae1e599391a42013f0c5aa6000a65ff66b667e7ec4a937cb8077be5c1fd4a4f`, `underemployment` `559de9683ae648cc949e0c934d52c7e744b316471c7e169fbcfddbb78b49e33f`. A contagem de linhas não muda (229/526/798/829/129) e a única diferença em bytes é **6 por include** (`../../`): +24/+24/+42/+24/+12 B, exatamente o número de includes de cada arquivo (4/4/7/4/2).
- Aceite medido: `cmake --build …/build-unit-tests` **exit 0**, recompilando só os 5 TUs movidos e religando (nenhum outro objeto); `sim_unit_tests` **555/555** casos e **22.599** asserções, exit 0 (nenhum caso novo — movimento puro); a DLL **debug** foi reconstruída em `build-debug` a partir dos 5 TUs (ninja sob lock, exit 0) antes da sonda; sonda OFF 10 d sob lock `trajectory_sha256 498bd2fd433820ae2b17a6070293760286bb527550b5d596eab3dc0e61a78a56` — o hash do pai —, com falências 0, violações 0, travados 0, drift −0,004241, portão 0/179, mediana 1,0000; JSON de **71.879.020 bytes** (o mesmo tamanho do pai) e pico de **1,94 GB** sob a guarda de 6 GB.
- `git diff --stat HEAD -- gdextension/src/sim/sim_core.h sim_core.cpp sim_day.cpp` **vazio**; `project.godot`, `data/definitions/**`, `i18n.csv`, `decisions.json`, `ui/`, `core/ui/` e `docs/ui/` intocados.
- Limites honestos do F6.1: (i) é **movimento puro** — `labor.cpp` e `informality.cpp` continuam no kernel até o F6.2/F6.3, então o bloco Pessoas ainda não tem fixture nem contrato (F6.4); (ii) a prova de verbatim é **por arquivo inteiro** (corpo sem `#include`), não por função — o que cobre todas as definições `SimCore::` dos 5 TUs de uma vez; (iii) a edição dos includes foi feita byte a byte para **não** reencodar os arquivos (os 5 são UTF-8 e o corpo tem acentos): o δ de bytes acima é a soma dos `../../`, nada mais; (iv) `blocks/` passa a ter **26 das 80 TUs** do alvo.

### 7.19 F6.2 — `labor.cpp` em 2 TUs (`labor_day.cpp` + `wages.cpp`)

- Origem → destino, em **um commit**: `gdextension/src/sim/labor.cpp` (1.524 linhas, 68.256 B, **10** definições `SimCore::`) → `git mv` para `blocks/people/labor_day.cpp` (1.196 linhas, 52.962 B) e o corte do segundo TU, `blocks/people/wages.cpp` (347 linhas, 15.826 B), feito em **bytes** (leitura/escrita binária dos blocos originais, sem re-encode). **Um único corte contíguo**, na fronteira imediatamente anterior a `record_plant_layoffs`: `labor_day.cpp` fica com `phase_labor`, `refresh_strata`, `education_mix_for_sector`, `sector_anchor_values`, `update_sector_employment` e `labor_day` (linhas 23–1.195 do pai); `wages.cpp` com `record_plant_layoffs`, `refresh_income_classes`, `update_wages` e `apply_labor_profile` (linhas 1.197–1.523). Nenhuma função dividida, renomeada, alterada ou reordenada.
- Por que o corte ali: `record_plant_layoffs` e `refresh_income_classes` são utilidades de **folha de pagamento/estrato** chamadas por `phase_labor`/`labor_day` (e por outras TUs) pela declaração em `sim_core.h` — não precisam estar na mesma TU nem geram include novo — e são o começo natural do bloco de salários/classes, que continua com `update_wages` e `apply_labor_profile`. O corte mantém `labor_day` (a rotina mais longa do bloco) **inteira** dentro de `labor_day.cpp`, sem folha dividida.
- `sim_core.h` **intocado** (as 10 declarações já existiam), nenhum header novo e nenhum `people_internal.h`: `labor.cpp` não tinha helper `static`, lambda nomeada, namespace anônimo nem constante de escopo de arquivo — só métodos de `SimCore`.
- O que mudou além do corte: o bloco de includes do pai (15 linhas: 12 entre aspas + 3 `<...>`) é **copiado igual nos dois TUs**, só com `../../` nos 12 paths entre aspas (`../../sim_core.h`, `../../bank.h`, …, `../../underemployment.h`), nenhum include acrescentado/removido/reordenado; `labor_day.cpp` mantém o comentário de cabeçalho de 3 linhas, `wages.cpp` não inventa comentário novo, e os dois fecham com o mesmo `} // namespace ogs` do pai. No `CMakeLists.txt` **só a linha 78** mudou, 1 caminho → 2 na mesma posição, no mesmo alvo `opengs_sim` (STATIC), sem alvo novo.
- **D-137 preservado byte a byte**: o comentário + `const int sectors_loaded = static_cast<int>(ws_.service_sectors.size());` (linhas 524–529 do pai) estão em `labor_day.cpp` **524–529**, dentro de `labor_day` (mesma posição relativa), e o corpo da função bate o hash (abaixo).
- Prova de verbatim **por função** (SHA-256 do corpo, da linha da assinatura ao `}` de fechamento, comentários internos inclusos; antes = `git show HEAD:gdextension/src/sim/labor.cpp`): **10/10** idênticos — `phase_labor` `f3938c14…`, `refresh_strata` `17ec057c…`, `education_mix_for_sector` `9338687e…`, `sector_anchor_values` `850cc34d…`, `update_sector_employment` `2d4f1054…`, `labor_day` `11fd99da…`, `record_plant_layoffs` `4afcef2f…`, `refresh_income_classes` `35f5c16c…`, `update_wages` `ad5382e0…`, `apply_labor_profile` `2f57488f…`. Valores completos, antes e depois, em `G:/opengs_tmp/r6/f62_hashes.txt`.
- Prova de **remontagem**: ignorando linhas vazias, as linhas de `#include`, o comentário de cabeçalho e o `namespace ogs {`/`} // namespace ogs` duplicados, `labor_day.cpp` + `wages.cpp` (na ordem) dão as **mesmas 1.494 linhas não vazias** do pai, com SHA-256 `bd6a15baafad7a347fb9b8d77f7231c57973e08ecca717ff37ad32892c90bf04` dos dois lados. Na concatenação crua a diferença é: 12 linhas de `#include` reescritas com `../../` + o bloco de includes reaberto em `wages.cpp` (15 `#include`, 2 linhas em branco e `namespace ogs {`) + 1 `} // namespace ogs` de fronteira — **nenhuma linha de corpo removida ou alterada**.
- Aceite medido: `cmake --build …/build-unit-tests` **exit 0**, recompilando só `wages.cpp` e `labor_day.cpp` e religando (nenhum outro objeto); `sim_unit_tests` **555/555** casos e **22.599** asserções, exit 0 (nenhum caso novo — corte puro); DLL **debug** reconstruída em `build-debug` a partir dos 2 TUs antes da sonda; sonda OFF 10 d sob lock `trajectory_sha256 498bd2fd433820ae2b17a6070293760286bb527550b5d596eab3dc0e61a78a56` — o hash do pai —, falências 0, violações 0, travados 0, drift −0,004241, portão 0/179, mediana 1,0000, JSON de **71.879.020 bytes** e pico de **1,91 GB** sob a guarda de 6 GB. `git diff --stat HEAD -- gdextension/src/sim/sim_core.h sim_core.cpp sim_day.cpp` **vazio**.
- Limites honestos do F6.2: (i) a contagem de TUs — o split **troca 1 TU do kernel por 2 no bloco**, então `blocks/` passa a **28 das 81 TUs** do alvo (o total estimado do alvo sobe de 80 para 81 porque a TU nova é criada pelo corte, não planejada antes); (ii) os includes **não** foram reduzidos ao uso real (ao contrário do F5.2): o bloco do pai foi copiado inteiro nos 2 TUs, por exigência do passo, então cada TU carrega includes que talvez não use; (iii) a prova é por **função** e por **remontagem**, não por arquivo inteiro — `labor.cpp` deixa de existir, logo não há mais hash "do arquivo" a comparar; (iv) `informality.cpp` fica para o **F6.3** e a fixture/contrato do bloco Pessoas, para o **F6.4**.

---

## 8. O que não fazer

- Não redesenhar mecânica (preço, Maslow, piso de custo, frete, energia, crise, imposto). É arquitetura.
- Não tocar `project.godot` nem `data/definitions/**` (inclui `economy/rework.json`, `goods.json`, `recipes.json`, `needs.json`, energia, agricultura). Nem i18n.
- Não dividir `City`/`WorldState` em sub-structs nesta fase.
- Não dividir corpo de função. Só mover funções inteiras.
- Não reordenar campos, chaves de save, cidades, produtos ou fases.
- Não trocar `std::map` por `unordered_map` nem introduzir thread/paralelismo em bloco.
- Não mover `money_total`, `check_invariants`, `Snapshot`, `restore_state`, `phase_accounting` para bloco: eles são o contrato.
- Não mexer em `ui/`, `core/ui/` ou `docs/ui/` nesta fase.
- Não remover os diagnósticos (`OGS_BANK_TRACE`, `--r5-diag`, `--r1-diag`); no máximo isolá-los em `blocks/<b>/diag.h`.
- Não rodar 90 d/365 d por passo. 10 d é o gate de passo; 90 d é fecho de bloco.

---

## 9. Próximo passo

**F0.3 entregue** (ver §7.2): `block_contract.{h,cpp}`, `test_block_contract.cpp` e `contracts/market.writes.json`, com auto-teste do diff. Chave alterada fora da lista reprova; chave da lista que não mudou é aviso.

O teste de contrato prova que o bloco **não escreve** fora do contrato; leitura é livre por desenho. Campos de runtime (scratch) não entram no save — por isso a regra "scratch não persistido" é o que mantém o teste útil.

**F1.1 entregue** (ver §7.3): energia em `sim/blocks/power/`, com movimento verbatim e o mesmo hash do pai.

**F1.2 entregue** (ver §7.4): `grid.cpp` separado em `dispatch.cpp` e `interconnect.cpp`, com movimento verbatim e o mesmo hash do pai.

**F1.3 entregue** (ver §7.5): `power_1n.json`, `test_power_block.cpp` e `contracts/power.writes.json`; o bloco de energia agora roda mérito, preço marginal, racionamento, ilha e soma zero em milissegundos, com o mesmo hash do pai.

**F2.1 entregue** (ver §7.6): `agriculture.cpp` e `storage.cpp` em `blocks/agri/`, corpos verbatim e mesmo hash do pai.

**F2.2 entregue** (ver §7.7): `agri_1c.json`, `test_agri_block.cpp` e `contracts/agri.writes.json`; o bloco de agricultura agora roda plantio/colheita, perda, silo e 365 mini-dias em milissegundos, com o mesmo hash do pai.

**F3.1 entregue** (ver §7.8): `freight.cpp` e `logistics.cpp` em `blocks/logistics/`, corpos verbatim e mesmo hash do pai.

**F3.2 entregue** (ver §7.9): `freight_2c.json`, `test_logistics_block.cpp` e `contracts/logistics.writes.json`; o bloco de frete/logística agora roda chegada, diesel por modal, fila do cais e frete ao dono em milissegundos, com o mesmo hash do pai.

**F3.2 (separação) entregue** (ver §7.10): `logistics.cpp` separado em `ports.cpp`, `fleets.cpp` e `arrival.cpp` (funções inteiras, 3 TUs no mesmo alvo), corpos verbatim, `safe_nonneg` ligado em `logistics_internal.h` e o mesmo hash do pai (539/539, 22.373 asserções).

**F3.3 entregue** (ver §7.11): `settle_freight`/`settle_transport_fee` movidos verbatim de `sim_core.cpp` para `blocks/logistics/freight.cpp` (mesmo alvo, `CMakeLists.txt` intocado, `#include "../../bop.h"` adicionado), com o mesmo hash do pai (539/539, 22.373 asserções).

**F4.1 entregue** (ver §7.12): `crisis.cpp` e `investment.cpp` em `blocks/crisis/`, corpos verbatim (SHA-256 do corpo idêntico, 99% e 98% de similaridade), só includes relativos e 2 caminhos do `CMakeLists.txt` mudaram; `crisis.h` fica no kernel. Mesmo hash do pai (539/539, 22.373 asserções).

**F4.2 entregue** (ver §7.13): `crisis_1c.json`, `test_crisis_block.cpp` e `contracts/crisis.writes.json`; o bloco B9 agora roda demissão com rescisão, crédito de giro (com teto), hibernação com reabertura e leilão (com e sem comprador) em milissegundos, com conservação de dinheiro em cada transferência e o contrato de `phase_crisis` congelado em 11 folhas. Mesmo hash do pai (546/546, 22.484 asserções; sonda OFF 10 d `trajectory=498bd2fd`).

**F5 (parte 1) entregue** (ver §7.14): `SimCore::set_investment_industry` e `SimCore::phase_plant_maintenance` saíram de `industry_investment.cpp` para `blocks/production/plant_maintenance.cpp`, com `industry_capital_per_capacity` ligado em `production_internal.h` (mesmo corpo, só `inline`). Mesmo hash do pai (546/546, 22.484 asserções; sonda OFF 10 d `trajectory=498bd2fd`), 4 arquivos no diff e nenhum arquivo do kernel tocado.

**F5.1 PARCIAL** (ver §7.14): entrou a manutenção/investimento industrial no bloco. **Faltam** `production.cpp`, `efficiency.cpp` e `construction.cpp` para completar a linha F5.1 da tabela de §4.3 — eles continuam em `gdextension/src/sim/`. Também falta fixture + contrato do bloco Produção (não pedidos nesta etapa).

**F5.1 fechado** (ver §7.15): os 4 TUs da linha F5.1 — `production.cpp`, `efficiency.cpp`, `construction.cpp` e `industry_investment.cpp` — estão em `gdextension/src/sim/blocks/production/` desde `b19eebe0` (`git mv`, 1 commit), com corpo verbatim (SHA-256 do arquivo sem `#include` idêntico ao pai), só includes relativos e 4 caminhos do `CMakeLists.txt` alterados. `blocks/production/` fica com **5 TUs** (as 4 + `plant_maintenance.cpp`). Mesmo hash do pai (546/546, 22.484 asserções; sonda OFF 10 d `trajectory=498bd2fd`).

**F5.2 entregue** (ver §7.16): `production.cpp` (1.489 linhas) separado em **4 TUs** no mesmo alvo — `recipe.cpp` (utilidades + `pick_recipe` + `effective_productivity`), `production_day.cpp` (`phase_production`), `raw.cpp` (`phase_raw`) e `mines.cpp` (os 7 helpers de mina). Só `#include` e 1 caminho → 4 do `CMakeLists.txt` mudaram; `sim_core.h` intocado (nenhuma declaração nova) e `production_internal.h` intocado (não havia helper a compartilhar). As 15 funções têm SHA-256 de corpo idêntico ao pai, função a função; a remontagem dos 4 TUs na ordem original mantém as 1.452 linhas não vazias idênticas (SHA-256 ignorando linhas vazias `988ccd41…` igual dos dois lados, com a diferença literal restrita a 3 linhas em branco de fronteira de arquivo). Mesmo hash do pai (546/546, 22.484 asserções; sonda OFF 10 d `trajectory=498bd2fd`).

**F5.3 entregue** (ver §7.17): `prod_1c.json`, `test_production_block.cpp` e `contracts/production.writes.json`; o bloco B3 agora roda a rampa D-125, o insumo disponível/faltando, a mina debitando estágio/jazida e o sem-caixa (decaimento do ativo) em milissegundos, com o contrato de `phase_production` + `phase_raw` congelado em 16 folhas. Mesmo hash do pai (555/555, 22.599 asserções; sonda OFF 10 d `trajectory=498bd2fd`).

**F6.1 entregue** (ver §7.18): `demography.cpp`, `cohorts.cpp`, `strata.cpp`, `migration.cpp` e `underemployment.cpp` estão em `gdextension/src/sim/blocks/people/` por `git mv` em **1 commit**, com corpo verbatim (SHA-256 do arquivo sem `#include` idêntico ao pai nos 5), só os 21 `#include` ganhando `../../` e **5 caminhos** do `CMakeLists.txt` alterados na ordem textual original. Nenhum alvo novo, nenhuma TU nova; headers (`cohorts.h`, `underemployment.h`…) ficam no kernel. Mesmo hash do pai (555/555, 22.599 asserções; sonda OFF 10 d `trajectory=498bd2fd`, 71.879.020 bytes).

**F6.2 entregue** (ver §7.19): `labor.cpp` (1.524 linhas) separado em **2 TUs** no mesmo alvo — `labor_day.cpp` (`phase_labor`, `refresh_strata`, `education_mix_for_sector`, `sector_anchor_values`, `update_sector_employment`, `labor_day`, com o fix D-137 byte a byte) e `wages.cpp` (`record_plant_layoffs`, `refresh_income_classes`, `update_wages`, `apply_labor_profile`) —, um único corte contíguo antes de `record_plant_layoffs`, sem função dividida. Só os `#include` (bloco do pai copiado inteiro com `../../` nos 12 entre aspas) e 1 caminho → 2 do `CMakeLists.txt` mudaram; `sim_core.h` intocado e nenhum header novo. As 10 funções têm SHA-256 de corpo idêntico ao pai, função a função, e a remontagem dos 2 TUs mantém as 1.494 linhas não vazias idênticas (`bd6a15ba…` dos dois lados). Mesmo hash do pai (555/555, 22.599 asserções; sonda OFF 10 d `trajectory=498bd2fd`, 71.879.020 bytes). `blocks/` passa a **28 das 81 TUs** do alvo (o split cria 1 TU: 80 → 81).

**Próximo passo — F6.3:** separar `informality.cpp` em `informal.cpp`, `dissatisfaction.cpp` e `mortality.cpp` (`phase_social`) — funções inteiras, mesmo alvo `opengs_sim` —, conforme a tabela de §4.3 do `blocos_design.md`. Depois dele, a fixture/contrato do bloco Pessoas (`people_1c.json`, F6.4).

Nota: o item **F3.4** da tabela (fixture `freight_2c` + contrato) já foi entregue na forma de §7.9, então não há F3.4 pendente.
