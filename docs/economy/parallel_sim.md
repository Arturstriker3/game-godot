# Paralelização do tick diário (MT) — desenho

**Leva:** MT (multithread) — autorizada pelo dono como prioridade depois do
**Money int64**. **Natureza:** DESENHO. Nenhuma linha de código, save,
`data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Base:** `main` em `928de894` (2026-12-13). Em divergência com o código, o
código vence.

**Adendo (fase 0):** perfil medido em `perf/mt` (`816b0044`, 2026-12-14) revê a
prioridade em §10: o dia Release sem diag custa 7,28 s/dia e é dominado por
`ai_groups`, `services_external` e arbitragem — o padrão THINK/ACT (§10.2)
substitui a ordem de §5.3 para esses três alvos.

> **Regra de honestidade.** Todo número aqui é medido ou é aritmética declarada.
> Onde a medição não existe, o documento diz **"não medido"** e especifica o
> campo que falta (§6). Nenhum ganho é prometido antes da medição por fase.

**Pré-requisito declarado pelo dono:** a leva entra **depois** do Money int64
(`docs/economy/money_int64.md`, save v47). O motivo está em §3.1: com
`Money = int64` a soma de dinheiro é exata e independente da ordem — é o que
permite provar equivalência byte a byte a cada fase paralelizada.

---

## 0. O que este documento decide

| Decide | Não decide |
|---|---|
| mapa fase × paralelizável × dependência (§2) | calendário/ordem de execução (dono: `gerente-simulacao`) |
| regra de determinismo e de redução (§3) | preço, câmbio, juros — continuam `double` e **não** viram MT por si |
| pool de threads, granularidade, barreira, escrita cruzada (§4) | UI, HUD, painel (§6 só define os campos que o painel consome) |
| rollout incremental e critério de prova por fase (§5) | refatoração de módulos (S/Letras já fechadas) |
| campos de medição que faltam no harness (§6) | a meta final de tempo (dono; §7 registra a meta e a fórmula) |
| riscos de corrida e lista do que nunca paralelizar (§8) | |

Resumo em uma frase: **o dia é uma cadeia de fases acopladas; paraleliza-se
cada fase por dentro (cidade ou nação), com partição fixa e redução ordenada,
uma fase por vez, provando mundo idêntico antes da próxima.**

---

## 1. Estado real hoje (verificado no código)

Não se parte do zero: a infraestrutura da S16 existe e já roda em 8 pontos.

| Peça | Onde | Estado |
|---|---|---|
| Pool próprio (STL puro, partição contígua, `join` no destrutor) | `gdextension/src/sim/thread_pool.h:1-142` | **existe** |
| `parallel_for(begin,end)` com blocos **contíguos e estáticos** (nada de work-stealing) | `thread_pool.h:55-82`, divisão em `105-113` | **existe** |
| Mundo pequeno fica serial (`< 256` cidades) | `thread_pool.h:25` (`kThreadPoolMinCities`) | **existe** |
| Pool criado sob demanda no `SimCore` | `sim_core.cpp:41-47`; membros em `sim_core.h:1361-1370` | **existe** |
| Default do núcleo = **automático** (`hw-2`, teto 8) | `sim_core.cpp:33-39` (`effective_threads`) | **existe** — e diverge do plano, que pedia default 1 até a S16 fechar (`core_refactor_plan.md:303,360`) |
| Binding `set_sim_threads` para GDScript | `economy_sim.cpp:260-261`, `1829-1832` | **existe** |
| Flag de ambiente `OGS_THREADS` / `OGS_SIM_THREADS` | — | **NÃO existe** (nenhum `getenv` de threads no repositório) |
| Fases já paralelas | `labor_day.cpp:111`, `production_day.cpp:1179`, `raw.cpp:96`, `income.cpp:825`, `services.cpp:62`, `price_day.cpp:207`, `clamp.cpp:46`, e o laço de compradores de `food_trade.cpp:549-550` | **8 pontos** |
| Redução ordenada depois do paralelo | `services.cpp:64+`, `income.cpp:827-831`, `raw.cpp:98-100`; padrão documentado em `sim_core.h:42-52` | **existe** |
| Profiler por fase (slots) | `sim_types.h:3200-3277` (`kPhase*`), `economy_sim.cpp:1834-1880` | **existe**, só com `OGS_PROFILING` |
| Perfil compilado por padrão | `gdextension/CMakeLists.txt:171-185`: `OGS_PROFILING` só em Debug; Release exige `-DOGS_PROFILE_RELEASE=ON` | **existe** |
| O dia roda numa tarefa do `WorkerThreadPool` do engine | `core/economy/tick_scheduler.gd:53-54`, `cancel()`/join em `78-103` | **existe** |

**Correção de premissa (importante).** "A sim é single-thread, CPU == wall, 1
core" mede **a sonda**, não (necessariamente) o jogo:

- `tools/c1_world_ai_365.gd:2259` chama `sim.set_sim_threads(1)` e grava
  `"threads": 1` (`:5809`). A sonda de 10 d publicada
  (`docs/economy/perf/c1_world_ai_365.json`) declara `days=10, threads=1`.
- O jogo **não** chama `set_sim_threads` em lugar nenhum (`core/economy/`), logo
  roda no **automático** (`hw-2`, teto 8) — mas apenas nas 8 fases da tabela
  acima, que **não são as mais caras**.
- Consequência prática: ligar MT hoje já acelera parte do dia; o ganho
  grande está nas fases ainda seriais (`national`/`world`, `fiscal`, `ai`,
  `accounting`, `power`/`power_settle`, `trade_goods`). Onde o tempo está de
  fato **não está medido** — é o item §6.

**Evidência de que o determinismo não é teoria.** `docs/economy/perf/b2_threads1.json`
e `b2_threads16.json` são o mesmo mundo com 1 e 16 threads: **mesmo SHA-256**
(`2FB348F9816E71083693B76DEB5D3835ACD85623C1E72D17C01F370C05E9C753`). A S16 já
provou o padrão em escala de mundo; a leva MT é **estender o padrão**, não
inventá-lo.

---

## 2. Mapa de fases do dia

Ordem real do dia em `gdextension/src/sim/sim_day.cpp` (`tick_day`). "Hoje" diz
se a fase já usa `pool().parallel_for`.

Legenda de classificação:
**P** = paralelizável por unidade independente; **PN** = paralelizável por
nação (acoplamento intra-nação); **H** = híbrida (parte paralela + passada
serial obrigatória); **S** = serial por desenho.

| # | Fase (`sim_day.cpp`) | Unidade natural | Cl. | Dependência / acoplamento | Hoje |
|---|---|---|---|---|---|
| 1 | `prologue` (:19) | — | S | retrato, índices, preços de abertura, remoção de falidos/esgotados | — |
| 2 | `phase_strata` (:68) | nação | PN | mobilidade entre quintis lê `stratum_net_income` do dia anterior; mensal | — |
| 3 | `urban_land::phase_month` (:76) | cidade | P | preço da terra e sinal de demanda de zona; não move dinheiro | — |
| 4 | `phase_arrival` (:80) | cidade-destino | H | chegada de carga; libera frota/porto **por nação** → redução por nação | — |
| 5 | `phase_reset` (:83) | cidade | H | zera fluxos; `produced_today`/`consumed_today` são globais → scratch cidade×produto + redução ordenada | — |
| 6 | `phase_freight_return` (:89) | nação | PN | rata do `transport_cash` legado; escrita no vaso global → scratch por nação | — |
| 7 | `phase_plant_maintenance` (:94) | cidade/construção | P | accrual do custo da planta; escreve só a própria construção | — |
| 8 | `phase_efficiency` (:99) | cidade/construção | P | eficiência do dia (combustível, maturação) | — |
| 9 | `phase_agriculture` (:104) | cidade | P | safra entra no mercado da **própria** cidade | — |
| 10 | `phase_storage` (:109) | cidade | P | silo regional desvia/libera para a cidade-polo; confirmar se há escrita entre cidades | — |
| 11 | `phase_power` (:116) | nação | PN | demanda, mérito, preço da **rede nacional**, racionamento (`blocks/power/dispatch.cpp:137`); combustível sai do mercado da usina | — |
| 12 | `phase_demography` (:124) | cidade | P | fluxo mensal por cidade; cadência A6 | — |
| 13 | `phase_fleet` (:132) | nação | PN | manutenção/compra mensal da frota; caixa por nação | — |
| 14 | `phase_labor` (:137) | cidade | P | escreve só a própria cidade; lê política nacional | **sim** |
| 15 | `phase_production` (:141) | cidade | P | escrita só na cidade dona; `produced_today` em scratch construção×produto (`production_day.cpp:1172-1175`) | **sim** |
| 16 | `phase_national` (:148) | — | S | matching intra-nação consome oferta **global** de porto/frota no ranking | — |
| 17 | `phase_world` (:153) | — | S | matching mundial + preço mundial (B2B mundial) | — |
| 18 | `phase_raw` (:157) | cidade×produto | H | totais globais (`foreign_cash`, `consumed_*`) → scratch + redução (`raw.cpp:45-100`) | **sim** |
| 19 | `phase_income` (:161) | cidade | H | renda/impostos/consumo e `CityAccumScratch` + redução (`income.cpp:825-831`) | **sim** |
| 20 | `phase_region` (:170) | cidade | P | região compra o que sobra da prateleira **da própria** cidade; confirmar caixa regional | — |
| 21 | `phase_housing` (:175) | cidade | P/H | aluguel e obra por cidade; **se** o dono do aluguel for de outra cidade, vira fila (§4.4) | — |
| 22 | `phase_migration` (:183) | nação | H | move pessoas **entre cidades da mesma nação**: calcular (leitura) + aplicar (fila por destino) | — |
| 23 | `phase_property` (:192) | nação | PN | mensal: valoriza terra, fecha anel, cobra aluguel (conservado) | — |
| 24 | `phase_services` (:196) | cidade | H | exportação de divisas em scratch + redução (`services.cpp:43-83`) | **sim** |
| 25 | `phase_services_external` (:202) | setor × comprador | S | matching global por setor; caixa de serviços do comprador mutado a cada venda → THINK/ACT (§10.4) | — |
| 26 | `phase_social` (:210) | cidade | P | medição 0..1; só leitura + campos da própria cidade | — |
| 27 | `phase_trade` (:215) | comprador (cálculo) | H | a ordem do matching importa; só o **cálculo** de candidatos/ofertas é paralelo, a liquidação é serial (A7); arbitragem → THINK/ACT da perna de compra (§10.5) | **parcial** |
| 28 | `phase_accounting` (:219) | cidade + grupos | H | receita/lucro por construção (cidade) → distribuição de grupo/nacional é **serial**; custo medido 79 ms/dia (§10.1) | — |
| 29 | `phase_power_settle` (:227) | nação | PN | consumidor paga gerador dentro da rede; caixa/fuel globais → redução | — |
| 30 | `phase_prices` (:234) | cidade×produto | P | totalmente independente (`price_day.cpp:207`) | **sim** |
| 31 | `phase_clamp` (:239) | cidade×produto | P | limite diário por mercado (`clamp.cpp:46`) | **sim** |
| 32 | `phase_fiscal` (:244) | nação + grupos | H | equalização é intra-nação (`blocks/money/fiscal.cpp`); dividendos/repatriação cruzam nações → serial | — |
| 33 | `phase_fx` (:248) | moeda | S | balança comercial global por moeda | — |
| 34 | `reconcile_regional_budget` (:255, :310) | — | S | tesouro/orçamento regional global | — |
| 35 | `phase_monetary` (:257) | moeda | S | BC por moeda, emissão do déficit medido | — |
| 36 | `phase_credit` (:264) | banco/grupo | S | ordem de crédito importa; caixa/`bank_money_today` globais | — |
| 37 | `phase_bank_deposits` (:269) | banco | H | sweep por banco; contadores globais → redução | — |
| 38 | `stock::phase` (:279) | — | S | bolsa: preço único, confiança, dividendos | — |
| 39 | `bank_crisis::phase` (:291) | — | S | corrida, redesconto, resolução (estado global) | — |
| 40 | `phase_crisis` (:301) | — | S | corte/demissão/leilão/hibernação (leilão é ordem global) | — |
| 41 | `phase_invariants` (:312) | — | S | somas globais de dinheiro/caixa/estoque — **o portão** | — |
| 42 | `bop::close_day` (:316) | nação | S | balanço de pagamentos do dia | — |

**Leitura da tabela.** 7 fases já são P/H e estão paralelas (14, 15, 18, 19, 24,
30, 31) mais o laço de compradores de `trade` (27, parcial). Outras **14** são
P/PN e ainda seriais (2, 3, 6, 7, 8, 9, 10, 11, 12, 13, 20, 23, 26) mais a 37
(bank_deposits, H). Há
ainda 5 H com uma parte serial a extrair (4, 5, 22, 28, 32) e 2 que dependem de
confirmar escrita cruzada antes de qualquer decisão (21, 25). As fases 16-17,
27 (liquidação), 28 (2ª metade), 32 (2ª metade), 33-36, 38-42 são acopladas
globalmente e **não** viram paralelas por dentro — no máximo, a parte pura de
cálculo (padrão A7) com liquidação serial.

> A classificação de 10, 20, 21, 23, 25, 29 é **estrutural** (pelo que a fase
> escreve). A confirmação caso a caso é o **passo 0** de cada fase no rollout
> (§5): quem paraleliza lê a fase inteira antes de tocar em uma linha.

---

## 3. Estratégia de determinismo (pedra angular)

### 3.1 Regra do dinheiro: int64, soma exata, ordem irrelevante

Com `Money` (`gdextension/src/sim/money.h:36`, escala **1 unidade = 10.000
ticks** = 1e-4), toda soma de dinheiro é `int64`: associativa e exata em
qualquer ordem, em qualquer CPU (`money_int64.md` §1.2). Portanto:

1. **Todo agregado monetário paralelo é `int64`** e a soma pode ser feita por
   qualquer partição: `Σ` de inteiros é o mesmo bit a bit.
2. **Ainda assim a redução é ordenada** (ordem crescente de cidade e de
   produto). Não por causa da aritmética, mas porque a ordem também determina
   **efeitos colaterais** (quem recebe primeiro, quantas vezes um `note()` é
   chamado) e porque o mesmo laço soma campos `double` não monetários (§3.3).
   Ordem fixa é barata e elimina a classe inteira de bug.
3. **Proibido** em caminho de dinheiro: `std::atomic<double>`,
   `std::execution::par`, `#pragma omp reduction` sobre `double`, soma em
   acumulador compartilhado sem partição.

### 3.2 Regra da partição: FIXA, derivada de índice estável

- **Unidade por cidade:** bloco **contíguo** de `ws_.cities` (posição no vetor,
  que é a ordem do save) dividido em `min(threads, n)` blocos
  (`thread_pool.h:105-113`). É o que a S16 já faz e o que produziu o mundo
  idêntico de `b2_threads1.json` × `b2_threads16.json`.
- **Unidade por nação:** índice **lexicográfico** de `NameTable`
  (`world_state.h:26-29`; `nation_table` em `:1735`), que é estável e
  independente da ordem de carga. A nação `i` vai para a thread
  `i % threads` (ou para o bloco contíguo do índice de nação — a divisão é
  declarada uma vez, no início do dia, e **não muda durante o dia**).
- **Nunca work-stealing** em fase que **agrega** ou tem efeito colateral. Uma
  thread que rouba trabalho muda a ordem dos efeitos colaterais; o resultado
  pode até ficar igual hoje e divergir amanhã (soma de `double`, ordem de
  `note()`, ordem de crédito).
- **Work-stealing é permitido** só em fase de **cálculo puro** cujo produto é
  gravado em slot por unidade (índice estável) e reduzido depois em ordem fixa
  — exatamente o desenho da A7 (`A7_trade_parallel.md` §2).

### 3.3 Nada de `double` compartilhado em redução paralela

Preço, quantidade (t, MWh, pessoas), tons, `M0`-adjacentes em razão e índices
**continuam `double`**. Para esses campos a regra é a da S16, sem exceção:

- cada worker escreve **apenas** nos seus slots (`scratch[cidade × produto]`,
  `scratch[construção × produto]`, `scratch[nação]`);
- a soma acontece numa **passada serial única**, em ordem crescente de índice
  (`services.cpp:64`, `income.cpp:827`, `raw.cpp:100`);
- o `scratch` é **pré-dimensionado** no build do mundo (nada de `new` no laço);
- **estado de ponto flutuante**: as workers herdam o control word x87 e o
  MXCSR da thread que criou o `ThreadPool` (`threading_detail`). No
  MinGW/Windows as threads novas nascem com precisão x87 de 53 bits (0x027F)
  contra 64 bits (0x037F) da principal; `long double` (usado por
  `split_largest_remainder`) arredondava diferente no worker e quebrava
  save/status entre N=1 e N>1 mesmo com pesos idênticos;
- fases que pagam/consultam **banco** (`labor`, `services`) agrupam cidades por
  nação (`cities_by_nation` em ordem de índice dentro da nação): o `Bank` é
  compartilhado só dentro da nação e a ordem do loop serial é preservada;
- diag global de Maslow (`ws_.maslow_diag`) e coleta ao Tesouro na renda são
  acumulados por cidade em `CityAccumScratch` e reduzidos na passada serial.

Isso mantém o resultado independente de `N` mesmo onde a aritmética é `double`.

### 3.4 RNG por partição (se e quando existir)

Hoje o núcleo **não tem RNG**: não há `rand`, `mt19937`, `random_device` nem
`std::shuffle` em `gdextension/src/` (varredura feita). Não se inventa um. Se
uma regra futura precisar (leilão com desempate aleatório, ruído de safra), a
regra é:

- **seed derivada estável**: `seed = h(run_seed, day, partition_index)`, com `h`
  fixo (ex.: SplitMix64 declarado) e `partition_index` = índice **estável** da
  partição (§3.2) — nunca o índice da thread;
- **um gerador por partição**, nunca um gerador compartilhado;
- o desempate aleatório entra só onde a ordem não altera dinheiro; se altera,
  **não é RNG**, é regra determinística.

---

## 4. Mecânica

### 4.1 Pool: próprio (`ogs::ThreadPool`), não o `WorkerThreadPool`

**Recomendação: manter o pool próprio** — ele já existe, já provou equivalência
e é o único que dá controle explícito de partição. Justificativa (a mesma do
plano, `core_refactor_plan.md:342-360`, confirmada no código):

1. `sim/` é STL puro — `WorkerThreadPool` exigiria `godot_cpp` dentro do núcleo.
2. **O dia já roda dentro de uma tarefa do engine**
   (`tick_scheduler.gd:53-54`). Aninhar tarefas do engine dentro dela faz o
   paralelismo depender do **tamanho do pool do engine** (que muda por host e
   por `--threads` do engine) e disputa CPU com a main thread (mapa, comboios).
3. Precisamos de partição estática, `N` explícito, desligar por flag e um
   `join` determinístico no encerramento (`thread_pool.h:35-46`; histórico de
   `0xC0000005` em `GAME_STATE.md` §13.4).

`WorkerThreadPool` continua sendo **o executor do dia** (1 tarefa). O pool
próprio é o executor **dentro** do dia.

### 4.2 Granularidade e tamanho

- `N = OGS_THREADS` (novo, §5 do rollout); ausente = 1 (**default proposto**,
  alinhado a `core_refactor_plan.md:303`) até a leva fechar; depois automático
  `clamp(hw-2, 1, 8)` como hoje. **Teto 8** é deliberado: acima disso o ganho
  por fase é marginal e a disputa com a main thread cresce.
- Bloco = `ceil(n / min(N, n))`, contíguo. `n < 256` cidades → serial
  (`thread_pool.h:25`), mantendo AGRIA/PORTUS e mundos de teste byte-idênticos
  com qualquer `N`.
- Sem pipelining entre fases na v1: uma fase termina (barreira) antes da
  seguinte começar. O grafo de estado é uma cadeia; sobrepor fases exigiria
  provar ausência de dependência **e** dobrar o custo de auditoria.

### 4.3 Sincronização: barreira por fase

`parallel_for` **é** a barreira: a chamadora trabalha e espera `remaining_ == 0`
(`thread_pool.h:76-82`). Regras:

- Nenhuma fase lê campo que outra fase **deste dia** ainda vai escrever — a
  ordem de `sim_day.cpp` já garante isso hoje e é contrato.
- Dentro da fase, worker lê de outro dono **somente** campo imutável na fase
  (aptidão, jazida, população, receita) — lista branca documentada no header da
  fase (padrão de `sim/blocks/production/production_internal.h`).
- Nenhum `Variant`/`Dictionary` cruza thread. `get_status`/`get_day_summary`
  continuam na main thread, depois do join (`tick_scheduler.gd:85-103`).

### 4.4 Escrita cruzada: fila de mensagens por partição

A regra geral para fase PN/H: **cada worker só escreve na sua partição**; o que
precisa ir para outra partição vira **mensagem** numa fila por destino,
aplicada numa **fase serial curta** logo depois. Ordem de aplicação
determinística: `(destino, origem, índice)`.

Casos concretos do mapa:

| Fase | Mensagem | Aplicação |
|---|---|---|
| `migration` | pessoa/poupança/célula de coorte de A→B | 2 passadas: calcular (leitura de todas as utilidades/vagas) → aplicar por nação em ordem de destino |
| `power_settle` | pagamento consumidor→gerador, fuel retirado | por nação; contadores globais por redução |
| `arrival` | liberação de frota/cais da nação | por nação |
| `freight_return` | crédito da parcela do `transport_cash` | por nação, depois do rateio |
| `housing` (se o dono for de fora) | aluguel para dono externo | fila por cidade-dono |
| `services_external` | **não** é fila por nação: o matching é global por setor (§10.4); vira THINK/ACT por setor | ACT serial por setor/comprador |

`trade` **não** entra aqui na v1: a liquidação continua serial (A7) porque cada
embarque muda `sellable_ge`, `sellers_left` e o cais que o próximo comprador lê
(`A7_trade_parallel.md` §2.1).

### 4.5 `scratch` e false sharing

- `scratch` por cidade × produto e por construção × produto: um vetor por fase,
  pré-dimensionado no build do mundo, reutilizado todo dia.
- Colunas lidas/escritas por threads diferentes na mesma linha de cache ganham
  `padding` de 64 B (`core_refactor_plan.md` §4.4). Medir antes de pagar memória.
- Nenhuma alocação, `std::string` novo ou `map` dentro do laço paralelo.

---

## 5. Rollout incremental com prova

### 5.1 Flag

`OGS_THREADS=N` (ambiente, lido **uma vez** na criação do pool; `N=1` = serial).
Efeito idêntico ao do binding `set_sim_threads` (`economy_sim.cpp:1829`), que
continua existindo para harness/teste. O valor efetivo vai para o JSON do run
(`"threads"`, como o c1 já faz em `:5809`). Sem a variável: default 1 até a
leva fechar; depois `hw-2` (teto 8).

### 5.2 Uma fase por vez, com prova antes da próxima

Passo 0 (**medir**) — §6. Sem o dado por fase, a ordem é chute.

Para cada fase, nesta ordem, em um commit próprio:

1. **Ler a fase inteira** e declarar: unidade, campos escritos, campos lidos de
   outros donos, agregados globais, se há RNG/`unordered_map` na regra.
2. Introduzir `scratch` por unidade + redução ordenada + a passada paralela,
   mantendo o **caminho serial idêntico com `N=1`**.
3. **Prova de mundo idêntico** (a mesma condição das levas anteriores):
   - **os TRÊS hashes** do probe de **10 d** iguais a `N=1` em `N=2, 4, 8`:
     `trajectory_sha256`, `save_sha256` (`to_snapshot`) e `status_sha256`
     (`get_status`) — 17 campos por dia em `tools/trajectory_digest.gd:68-86`,
     hash em `:226-232`; **qualquer um divergente reprova a fase**;
   - o harness c1 reporta os três no stdout (`[c1] hashes: ...`) e no JSONL de
     resumo, e reprova (exit != 0) quando recebe a referência por
     `--expect-trajectory-sha=`, `--expect-save-sha=` e
     `--expect-status-sha=` (ou `OGS_C1_EXPECT_*_SHA`);
   - o teste C++ do bloco (`gdextension/tests/test_*`) continua verde;
   - uma vez por leva, `determinism_cross_process_test` (dois processos);
   - **build padrão das provas: Release** (§10.6) — a fase 0 provou trajetória
     idêntica em Debug+diag, Release+diag e Release diag off (`301eab7b`);
     Debug fica reservado a diagnóstico.
4. **Perf A/B** em Release, 3 rodadas, mediana: a fase precisa cair de forma
   mensurável e o dia inteiro **não pode piorar**. Regra de reversão: se o dia
   não ganhar, reverte-se a fase (a S15 já usa esse critério,
   `core_refactor_plan.md:302`).
5. Registrar aqui o número medido (antes/depois) e a evidência.

**Qualquer divergência = reverte a fase.** Não existe "pequena diferença em
double" aceitável nessa leva.

### 5.3 Ordem das fases (revista pela fase 0 — §10.6)

A ordem antiga (por cidade primeiro, depois PN, depois H) está **superada**: a
fase 0 mostrou que as fases por cidade já estão paralelas ou são minúsculas
(`accounting` 79 ms/dia) e que o dia é dominado por três fases globais de
escrita acoplada. A ordem passa a ser:

- **FASE 1** — `ai_groups` em THINK/ACT (§10.3): 3,56 s/dia (48,9%), maior ganho;
- **FASE 2** — `services_external` em THINK/ACT por setor (§10.4): 1,36 s/dia (18,7%);
- **FASE 3** — arbitragem (`trade`) em THINK/ACT da perna de compra (§10.5): 0,46 s/dia (6,3%);
- **fora da fila** — as P/PN por cidade/nação (já paralelas ou irrelevantes no perfil);
- **nunca** (§8) mexer em `national`/`world`, `fx`, `monetary`, `credit`,
  `stock`, `bank_crisis`, `crisis`, `invariants`, save e status.

As acopladas ficam seriais até o fim — e continuam seriais depois.

---

## 6. Medição por fase (pré-requisito, hoje incompleto)

### 6.1 O que existe e o que falta

| Item | Estado |
|---|---|
| Slots por fase (`kPhase*`) em µs | existe (`sim_types.h:3200-3277`) |
| `get_profile()` devolve **o último tick** | existe (`economy_sim.cpp:1834-1880`) |
| Perfil em Debug | existe (`CMakeLists.txt:171-185`) |
| Perfil em Release | só com `-DOGS_PROFILE_RELEASE=ON` (`:182-185`) |
| **Série por dia por fase** no JSON | **falta** — o c1 soma os dias e publica só a média (`c1_world_ai_365.gd:5501-5504`, `2389-2405`) |
| **Tempo de CPU** do dia (para CPU/wall) | **falta** |
| **Espera no pool** (idle/barreira) | **falta** |
| **Tempo ocupado dos workers** por fase | **falta** — o `SinkScope` só existe na thread chamadora; worker não tem sink (`A7_trade_parallel.md` §1, notas 1-2) |
| Colisão pai/filho nos slots | **existe** — `trade` contém `trade_food`; `ai` contém `ai_view`; somar tudo **dobra** a conta |
| `status_*` | **não é tick** — é custo do `get_status` que o harness chama |

Sem os campos abaixo não há Amdahl com dado real; qualquer estimativa seria
inventada.

### 6.2 Campos que o harness deve emitir (JSONL, uma linha por dia + resumo)

```
day                 int     dia fechado
wall_us             int     parede do dia (tick + IA + status, como o jogo)
cpu_us              int     CPU do processo no dia (clock/GetProcessTimes)
tick_us_total       int     contador já existente (economy_sim.cpp:1796)
tick_us_core        int     contador existente (core do dia)
tick_us_ai          int     contador existente (fase da IA)
tick_us_status      int     contador existente (captura semanal)
phases_us           obj     {nome_kPhase: us} do dia (sem somar pai+filho)
worker_us           obj     {nome_kPhase: us} ocupados dos workers (só medição)
pool                obj     {threads, chunks, idle_us, imbalance_us}
build               obj     {kind: debug|release, profiling: bool, dll_sha256}
env                 obj     {OGS_* definidas nesta rodada}
world               obj     {cities, nations, buildings, day0}
hash                obj     {trajectory_sha256, save_sha256, status_sha256}
```

Regras de uso:

- **duas rodadas por configuração**: (a) Release com `OGS_PROFILE_RELEASE=ON`
  para as fases; (b) Release sem perfil para o `wall_us` verdadeiro. Perfil
  cobra relógio (`steady_clock::now()` por zona) e não é o tempo do jogo.
- `cpu_us/wall_us` é o **grau de paralelismo efetivo** do dia; `pool.idle_us`
  diz quanto o ganho está preso na barreira (fase desbalanceada).
- **nunca comparar** número entre builds (Debug × Release, com/sem
  `OGS_PROFILE_RELEASE`) nem entre hosts carregados. 3 rodadas, mediana.
- `diag` (env `OGS_*` de sonda) **infla** o dia: a linha do dono (36-49 s/dia)
  é debug+diag e não é comparável ao release de tick da f9.
- Amdahl, com `p` = fração medida do dia na fase e `N` threads:
  `speedup = 1 / ((1 - p) + p/N)`. A tabela de prioridade sai **disso**, não de
  opinião.

### 6.3 Onde implementar (quando a leva começar)

- Contador de CPU e de espera do pool: `sim/profiling.{h,cpp}` +
  `thread_pool.h` (só quando `OGS_PROFILING`).
- Série por dia: o harness que já chama `get_profile()` todo dia
  (`c1_world_ai_365.gd:5501`); gravar a linha crua além do acumulado.

---

## 7. Meta e estimativa honesta

**Meta do dono (verbatim): 1 s/dia em Release com diag off (painel v26).**

Referências medidas hoje (não são o alvo, mas ancoram a ordem de grandeza):

| Medição | Valor | Fonte |
|---|---|---|
| tick C++ p95, 834 cidades, Release, IA + urbano | 55,19-58,22 ms | `perf/f9_invest_perf_release.txt` |
| `status` p95 | 25,58-27,11 ms | idem |
| sonda debug+diag (confirm365) | **36-49 s/dia** | dono |
| soma das fases instrumentadas, 60 d, **1 thread** | 7.899 µs/dia | `perf/g2_profile.json` (condições no próprio JSON; não é o release da f9 — inclui `status_*` do `get_status`) |

Leitura honesta: 1 s/dia é **alvo do caminho diag/painel** (o mesmo que mede
36-49 s/dia), não do tick puro de ~55 ms. A distância entre os dois números
mostra que a maior parte do tempo no caminho de diagnóstico **não é tick** —
antes de acelerar a simulação é preciso saber **onde** o segundo se gasta
(§6). Por isso: **nenhum ganho é estimado aqui**; a estimativa por fase entra
nesta seção depois do passo 0, com `p` medido e a fórmula de §6.2.

**Medição da fase 0 (perf/mt, `816b0044`, 2026-12-14):** o caminho de produção
(Release, diag off) mediu **7,28 s/dia** (mediana 7,16; Debug+diag 33,04;
Release+diag 7,39) e a trajetória de 10 d foi idêntica nos três builds
(`301eab7b`). Top fases: `ai` 3,56 s (48,9%), `services_external` 1,36 s
(18,7%), `trade` 0,46 s (6,3%), `accounting` 78,7 ms, `stock` 44,6 ms. A
meta de 1 s/dia exige atacar os três primeiros: §10 revê prioridades e desenho.

O que se pode afirmar sem inventar: se `p` for a fração do dia em fases P/PN,
o teto do ganho é `1/(1-p)` e o ganho com 8 threads é `1/((1-p)+p/8)`. Com
`p = 0,5`, 1,78×; com `p = 0,8`, 3,33×. **Exemplos aritméticos**, não medições.

---

## 8. Riscos de corrida e o que NUNCA paralelizar

### 8.1 Corridas típicas do código atual

| Risco | Onde | Mitigação |
|---|---|---|
| acumulador global somado por várias threads | `produced_today`/`consumed_*`, `foreign_cash`, `transport_cash` | scratch por partição + redução ordenada (§3.3); dinheiro em `int64` |
| caches diários do B2B / mundo | vetores `b2b_*_today` (`sim_core.h:416-457`), `WorldPrice` (`world_state.h:1966`), `in_transit` | construir **antes** do paralelo e tratar como imutável na fase; escrita só na fase serial |
| `status_cache` (fachada) | `edge/status_cache.{h,cpp}` | **nunca** acessar de worker: status nasce na main thread, depois do join |
| cache mensal do piso de demanda | `potential_demand_cache` (recálculo mensal, lido pela IA) | recalcular na fase serial; worker só lê `const` |
| caches do dia da IA (`build_supply_cache`/`build_exposure_cache`) | `sim/ai/ai_risk.h:69-78` | fase da IA continua com **um escritor**; o THINK lê `const` e só o ACT serial escreve (§10.3) |
| iteração de `unordered_map` decidindo ordem | `cities_by_nation` (`world_state.h:1743`), `city_lookup`, `tariff_by_index` | regra iterage ordem **explícita** (`nation_table`, vetor de índice), nunca o mapa |
| cidade lendo campo que outra thread escreve | produção × comércio, renda × serviços | só listas brancas de campo imutável; fase com escrita cruzada fica serial ou usa fila (§4.4) |
| false sharing em colunas | `scratch` cidade×produto | padding 64 B; medir memória |
| pool preso no encerramento | `thread_pool` × `tick_scheduler` (`0xC0000005` histórico) | `join` no destrutor do pool **antes** de soltar o `EconomySim`; `cancel()` no `_exit_tree` |
| oversubscription | pool próprio dentro da tarefa do engine | teto 8; host de 2 núcleos fica serial por `hw-2` |

### 8.2 O que não se paraleliza **nunca**

1. **save/load** (`edge/save_load`, `sim/save*`): ordem de chaves e de migração
   é contrato do arquivo.
2. **Conservação/invariantes** (`phase_invariants`): é o portão; soma global
   numa ordem única, sempre serial.
3. **Status/Dictionary** (`get_status`, `get_day_summary`, `status_cache`):
   nenhum `Variant` cruza thread.
4. **Fila de comandos (A3)**: aplicação de lote é serial e é barreira de
   invalidação de status.
5. **IA** (`AiPhase::run`) como bloco `national`/`world`: continua **um
   escritor** (ACT serial). O desenho próprio para a IA de grupos é o
   THINK/ACT do §10.3: THINK paralelo sem escrita, ACT serial ordenado.
6. **`fx`, `monetary`, `credit`, `stock`, `bank_crisis`, `crisis`, `bop`**:
   agregados globais e ordem de crédito/resolução que mudam dinheiro.
7. **`national`/`world`** (matching): a ordem do ranking é a regra.

---

## 9. Verificação da leva (quando implementada) e pendências

Testes a rodar em **cada** passo do rollout (§5.2), e só eles:

| Mudança | Verificação |
|---|---|
| fase P/PN nova | probe 10 d com **trajectory + save + status** iguais em `N=1,2,4,8` (c1 `--expect-*-sha` reprova se qualquer um divergir) + teste C++ do bloco |
| contrato C++↔GDScript (flag nova) | `economy_integration_test`, `economy_ai_test` |
| regra de longo prazo tocada | `economy_long_run_test` (só se mexer em acumulação) |
| fecho da leva | `determinism_cross_process_test` + perf Release 3× |

`economy_panel_test.gd` **não** entra (falha por BOM pré-existente em
`core/ui/city_economy_panel.gd`, fora do escopo).

Build padrão de todas as provas e sondas: **Release** (§10.6); Debug fica
reservado a diagnóstico.

### Pendências declaradas

1. **Medição por fase (§6)** — bloqueia a ordem do rollout e a meta.
2. **Default**: o código hoje usa `hw-2` (teto 8), o plano da S16 pedia default
   1. A leva MT decide explicitamente qual vale depois do fecho.
3. **`OGS_THREADS`**: não existe; é pré-requisito do rollout.
4. **Fases 10, 20, 21, 23, 25, 29**: classificação estrutural; confirmar no
   código antes de paralelizar (passo 0 de cada fase).

---

## 10. Adendo (fase 0) — THINK/ACT para IA de grupos, serviços externos e arbitragem

**Origem:** perfil medido na fase 0 (`perf/mt`, `816b0044`, 2026-12-14) e
código da mesma branch. **Natureza:** desenho; nenhuma linha de código muda
aqui. Onde o número não foi medido, diz "não medido". Substitui a ordem de
§5.3 para os três alvos e a premissa de §2/§4.4 para `services_external`.

### 10.1 O que a fase 0 mediu

Rodada de 10 d, sonda flagson, threads=1 (as três com `gate_ok=true`, 0
violações, trajectory `301eab7b`):

| Build | Parede/dia | Mediana |
|---|---|---|
| Debug + diag | 33,04 s | 32,38 s |
| Release + diag | 7,39 s | 7,14 s |
| **Release, diag off** | **7,28 s** | **7,16 s** |

Fases mais caras no perfil (Release, 1 thread; fração = valor / 7,28 s,
aritmética declarada):

| Fase | Custo/dia | Fração | Por que importa |
|---|---|---|---|
| `ai` (quase toda em `ai_groups` — ~97%, medição informada) | 3,56 s | 48,9% | decisões dos ~5.053 grupos (`view.groups`), hoje serial |
| `services_external` | 1,36 s | 18,7% | matching global entre cidades/nações |
| `trade` (dominada por `trade_arbitrage`) | 0,46 s | 6,3% | arbitragem global (perna de compra + venda) |
| `accounting` | 78,7 ms | 1,1% | por cidade/grupo — já pequena |
| `stock` | 44,6 ms | 0,6% | serial por desenho (§8.2) |
| `production` | 39,5 ms | 0,5% | já paralela (§2, #15) |
| `labor` | 23,9 ms | 0,3% | já paralela (§2, #14) |
| `prologue_snapshot` | 23,6 ms | — | serial |
| `power_settle` | 23,0 ms | — | PN, pequena |
| `income` | 18,9 ms | — | já paralela (§2, #19) |

Leitura: as fases por cidade já estão paralelas ou são irrelevantes no dia
(`accounting` 79 ms/dia). Os três primeiros somam **73,9%** do dia e são
justamente as que §2/§8.2 classificaram como escritas globais/acopladas. A
meta de 1 s/dia não sai de partição por cidade; sai de um contrato diferente
para leitura e escrita: **THINK/ACT**.

### 10.2 O padrão THINK/ACT (regras gerais)

Cada uma das três fases vira três passos, com **uma barreira** entre eles:

1. **Prefixo serial (preparo)**: construir os insumos congelados da fase —
   retrato, listas ordenadas, caches que hoje são preguiçosos dentro do laço
   (`food_secure`, `load_signals`, `base_for`, `incumbents`, `pending_global`,
   `city_demand`, `in_transit` etc.). Nada disso depende de thread.
2. **THINK (paralelo, somente leitura)**: `pool().parallel_for` sobre a
   unidade da fase. Cada worker lê **somente** estado congelado no prefixo e
   escreve **somente** no seu slot de scratch (índice estável da unidade).
   Não escreve em `ws`, `core`, `queue`, `AiState`, contadores, mapas
   compartilhados, `r3`/`bop`/`arb_stats_`, nem empilha comando. Proibido
   `unordered_map` compartilhado; cache de leitura por slot ou pré-computado.
3. **ACT (serial, ordem fixa)**: uma thread aplica as intenções na ordem fixa
   declarada para a fase (chave estável, nunca índice de thread). Só o ACT
   muta o mundo, contadores, filas e estatísticas; contadores reduzidos em
   ordem determinística.

**Regra de conflito (vale para as três fases):**

- **A ordem fixa decide.** Quem vem antes no ACT consome o ativo (estoque,
  caixa, cota, vaga de obra, crédito, teto de exposição). Quem vem depois
  enxerga o estado já mutado.
- **O segundo re-avalia barato ou perde a vez.** A re-avaliação barata só
  pode usar alternativas já ranqueadas pelo THINK (lista pequena no próprio
  slot) e checagens O(1) sobre o estado vivo (caixa, cotas, `const`); **nunca**
  refaz previsão/forecast no ACT.
- **Teto de realocação `R = 1`**: cada unidade pode tentar **no máximo uma**
  alternativa de fallback por dia, vinda do próprio THINK. Se o fallback
  também conflitar (ou não existir), a unidade **perde a vez** (não escreve
  nada). O ACT tem no máximo `2 × |unidades|` tentativas — custo limitado e
  independente de `N`.

**Prova de determinismo (o argumento é local):**

- **T1** THINK não escreve em estado compartilhado — só no slot da unidade.
- **T2** o slot `i` é função pura dos insumos congelados e de `i`; não depende
  de qual thread, de qual bloco contíguo ou de quantas threads.
- **T3** ACT é uma única thread, em ordem fixa; a ordem não depende de `N`.
- **T4** com `N = 1`, `parallel_for` roda inline na chamadora
  (`thread_pool.h:66-93`), executa o mesmo THINK e o mesmo ACT; com `N > 1`,
  T1–T3 garantem slots idênticos e ACT idêntico. Por indução nos dias, a
  trajetória é idêntica para todo `N`.
- **Cuidado declarado (sem esconder):** THINK/ACT muda a **semântica** de
  fases que hoje têm acoplamento entre unidades pela ordem serial (cada
  grupo/comprador vê o que o anterior já escreveu). Ver §10.3.4: a prova
  acima é de invariância em `N`; a identidade byte a byte com a trajetória
  serial antiga precisa ser medida e aprovada, não presumida.

### 10.3 FASE 1 — `ai_groups` (THINK/ACT)

#### 10.3.1 Por que hoje é serial (âncoras)

- `AiPhase::run` (`ai_phase.cpp:511-623`): retrato em `snapshot_ai_view`
  (:519-521), cópia do caixa dos grupos em `state_.group_cash` (:532-538),
  crédito por grupo (:541-549), `private_investor_.prepare` (:568-571) e
  então `group_investor_.run(ctx)` sob `kPhaseAiGroups` (:575-578).
- `GroupDay::run` (`ai_group.cpp:222-293`): fila dos grupos da vez na ordem
  de `view.groups` — o ranking `get_group_ranking` (receita desc, caixa desc,
  id asc; `ai_view.h:200-201`) — com cadência `ai_scan_due` (:233-237;
  `scan_interval_days` ou `monthly_period`, :230-232); `food_secure` (:240);
  `load_signals` (:242) e `seed_city`/`nation_capacity` (:244-279); laço
  `queue` (:281-292) chamando `decide_group` (:333-359) e `execute`
  (:973-1030).
- Custo dominante é a decisão: `base_for` varre todas as cidades por recurso
  (`ai_group.cpp:422-437`), `append_candidate` filtra/soma escopo
  (:439-645, inclusive `supply_effective`/`demand_future`: :497-509) e
  `score_candidate` (:661-971) chama o forecast mensal dentro de
  `kPhaseAiForecast` (:828-832) — o mesmo `forecast_monthly` de
  `ai_brain.cpp:342-343`, que recebe `const WorldState&` e é puro.
- `execute` (:973-1030): id da obra = `"GRP-<grupo>-<dia>"` (:978-987);
  se falta caixa, pede crédito via `ai_emit_group_borrow` (:1001-1012;
  `ai_phase.cpp:370-399`, `bank::lend` em :387); emite `group_invest` via
  `ai_emit_group_invest` (:1013-1015; `ai_phase.cpp:427-470`) e debita a
  cópia local `group_cash` (:1020-1029). A criação chama `action_group_invest`
  (`actions.cpp:420` em diante): paga caixa do grupo/parceiro (:553-575, :641-663),
  recusa obra em andamento do mesmo produto na cidade (:632-640) e obra
  existente com mesmo id.
- Acoplamentos entre grupos hoje (o motivo de ser um escritor):
  1. `ai_emit_group_invest` grava `ai_risk::pending_add`, `herd_record` e
     `exposure_add` (`ai_phase.cpp:462-468`) quando `ai_brain.enabled`
     (default ligado, `data/definitions/economy/ai_brain.json:9`), e os grupos
     seguintes leem isso em `score_candidate` (:925-955) e em `append_candidate`
     (:497-509);
  2. `state.group_cash` debitado (:1020-1029) é lido por `partner_for`
     (:1130-1152) de outros grupos (JV, política de IDE modo 2);
  3. contadores/amostras de diagnóstico compartilhados (:828-876, :940-953)
     e caches mutáveis do cérebro em `brain_expected_price`
     (`ai_private.cpp:167-196`: `brain_price_history`, `brain_price_day`,
     `brain_price_expected`);
  4. caixa/limite de banco compartilhado no `bank::lend`.

#### 10.3.2 THINK (paralelo, sem escrita)

- **Prefixo serial** (já existe ou é barato): retrato (`AiView`), templates,
  caixa/crédito iniciais, `food_secure`, `load_signals` (`pending_global`,
  incumbentes), `seed_city`, `nation_capacity` e — atenção — os caches hoje
  preguiçosos dentro do `GroupDay`: `base_for` de cada recurso pedido pela
  fila, `policy_cache`, `tariff_cache`, `incumbents`, `ramp_cache`. Todos são
  função pura do retrato; constroem-se antes da barreira (ou por slot) e
  ficam **const** no THINK. `brain_expected_price` ganha cache por slot no
  THINK (o mapa compartilhado só é atualizado no ACT/privado, uma vez).
- **THINK**: `pool().parallel_for` sobre os índices da fila (índice estável =
  posição em `view.groups`). Cada grupo produz no próprio slot:
  - `Intention`: grupo (id), melhor `Opportunity` (cidade, recurso, produto,
    receita, capacidade, custo, parceiro, quota local, score), com as mesmas
    regras de `decide_group`/`score_candidate` de hoje;
  - **segunda melhor** oportunidade (runner-up) do mesmo `decide_group` — o
    laço já percorre todos os candidatos e guarda o maior score estritamente
    maior (`ai_group.cpp:344-357`); guardar o segundo não adiciona forecast;
  - contadores/amostras locais (`brain_group_attempts`, rejeições por gate,
    amostras) para redução ordenada no ACT.
- **Leitura permitida no THINK** (lista branca): `view`, `templates`,
  `AiState` congelado no início da fase (caixa/crédito dos grupos, caches de
  oferta/exposição/manada), `ws.fdi_policies`, `ws.confidence`, `ws.groups`,
  `ws.recipes`, `ws.buildings*` (só `loss_blocked`), `ws.ai_brain` e os
  `const` de `SimCore` (`recipe_index`, `tariff_rate_text`). Nenhuma escrita
  em `ws`, `state`, `queue`, `arb_stats_` etc.; nenhum `OGS_SIM_COUNTER`
  compartilhado no laço (contadores por slot).

#### 10.3.3 ACT (serial, ordem fixa) — conflito e teto

- **Ordem fixa do ACT: id lexicográfico do grupo.** A fila do THINK é
  indexada por posição; o ACT ordena as intenções por `group.id` crescente
  (não há empate: o id é único) — independente do ranking, do `N` e do
  bloco de thread.
  - *Nota de honestidade:* hoje a ordem serial é o ranking (`view.groups`,
    `ai_group.cpp:224-237`). A ordem por id é a escolha canônica deste
    adendo; se a porteira da FASE 1 exigir identidade com a trajetória
    antiga, a chave do ACT pode ser a posição em `view.groups` (também fixa)
    sem mudar mais nada — decisão registrada em §10.3.4.
- Para cada intenção, em ordem:
  1. **Re-checagem barata contra o estado vivo** (O(1), sem forecast):
     `has_capital` vivo (caixa do grupo + crédito restante); caixa do parceiro
     e caixa/limite do banco (`actions.cpp:553-575, :641-663`); obra em
     andamento do mesmo produto na cidade (`actions.cpp:632-640`); tetos de
     exposição/manada vivos (`ai_risk::exposure_allows`/`herd_allows`,
     `ai_risk.h:102-112`, e a lacuna via `supply_effective`/`pending_add`,
     `:84-89`).
  2. **Aplica** com as mesmas funções de hoje, nesta ordem: empréstimo
     (`ai_emit_group_borrow`) e `group_invest` (`ai_emit_group_invest`),
     atualizando `group_cash` (:1020-1029), `brain_group_executed/created` e
     `ai_risk::pending_add`/`herd_record`/`exposure_add`
     (`ai_phase.cpp:462-468`). A ordem de aplicação é a ordem do ACT; os
     efeitos no cérebro passam a ser vistos pelos grupos seguintes, como
     deve ser.
  3. **Conflito** (o passo 1 ou o próprio `action_group_invest` recusar,
     ex.: "obra em andamento" `actions.cpp:637`, "capital insuficiente"
     `:643`): **re-avalia barato** uma única vez (`R = 1`) usando o runner-up
     do THINK — mesmas checagens do passo 1; nunca refaz forecast. Se o
     fallback passar, aplica; se não houver fallback ou ele também conflitar,
     **perde a vez** (nenhuma escrita, nenhum contador de executado). Teto
     global: no máximo uma realocação por grupo por dia; `2 × |fila|`
     tentativas no ACT.
  4. Reduz os contadores e amostras do slot na ordem do ACT (mesmo que o
     serial faria, em ordem determinística).

#### 10.3.4 Determinismo e a questão da baseline

- **Invariância em `N` (obrigatória):** T1–T4 de §10.2. O THINK não escreve;
  cada slot é função pura de `(estado congelado, índice do grupo)`; o ACT é
  serial ordenado por id (ou pelo ranking congelado, §10.3.3). `N = 1` e
  `N = 2, 4, 8` produzem o mesmo `trajectory_sha256`.
- **Identidade com a trajetória serial antiga (declarar, não presumir):**
  hoje um grupo enxerga mutações dos grupos anteriores (exposição/manada/
  pendência, caixa de parceiro, caches). O THINK lê o estado **do início da
  fase**; portanto a decisão de um grupo pode diferir da decisão serial
  antiga nos dias em que houve conflito/interação. O adendo não promete
  identidade byte a byte com a baseline pré-MT: a porteira da FASE 1 é
  (a) hash igual em `N=1..8`; (b) sonda de 10 d em Release contra a baseline
  com o delta registrado; (c) decisão explícita do dono entre: aceitar a
  re-pinagem da baseline (mudança de desenho declarada), ou rodar o ACT na
  ordem do ranking congelado com as re-checagens do passo 1 (reduz o delta,
  não o elimina sem refazer decisão). Nada de "diferença pequena" escondida.

#### 10.3.5 Ganho estimado (aritmética declarada)

Hipóteses declaradas, a confirmar com o perfil instrumentado: `ai` = 3,56
s/dia; `ai_groups` ≈ 97% de `ai` (≈ 3,45 s); decisão/forecast (o THINK) ≈ 97%
de `ai_groups` (≈ 3,35 s); o resto é `ai_view` + `prepare` + ACT serial.
Com `N = 8`, Amdahl: `1 / (0,03 + 0,97/8) = 6,6×` sobre a parte paralela;
3,35 s / 8 ≈ 0,42 s de THINK + 0,1–0,4 s de prefixo/ACT ≈ **0,2–0,5 s/dia**
para `ai` (de 3,56 s). O dia cairia de 7,28 s para cerca de 3,9–4,2 s (não
é a meta de 1 s ainda: `services_external` e `trade` são as FASE 2/3).
Medir antes/depois no mesmo host, Release, 3 rodadas (regra de §6.2).

### 10.4 FASE 2 — `services_external`: por que não é partição por nação; THINK/ACT

#### 10.4.1 Como o matching funciona hoje (âncoras)

- `phase_services_external` (`services.cpp:1609-1620`) chama
  `trade_services_external` (:1622-1784); depois roda
  `service_investment_observe` por cidade (:1615-1619 — escrita só na
  própria cidade; candidato trivial a paralelizar em P, à parte).
- `trade_services_external`: laço externo por **setor exportável**
  (:1648-1655); monta `offers`/`buyers` por cidade em ordem de índice
  (:1656-1670); ordena ofertas por preço e cidade (`stable_sort`
  :1689-1695); percorre `buyers` em ordem de índice de cidade (:1697-1766):
  para cada comprador, percorre a escada de ofertas, pula mesma nação
  (:1709), consulta caixa `buyer.service_external_room(false)` (:1712;
  `sim_types.h:2607-2623`), paga `service_external_pay` (:1724;
  `sim_types.h:2949-2958`, incrementa `service_external_paid_today`),
  credita o vendedor e reparte a receita entre os negócios do setor do
  vendedor (:1730-1750), consome `unmet` e `offer.units` (:1751-1754),
  lança `bop::note_ca` (:1758-1759) e notas `r3` (:1760-1764); publica
  `exports`/não atendido (:1769-1782).

#### 10.4.2 É decomponível por nação-destino? Não.

- **Oferta é compartilhada globalmente no setor.** Há uma única escada
  ordenada por preço (:1689-1695); `offer.units` é uma quantidade da cidade
  vendedora que encolhe a cada comprador (:1752), inclusive de nações
  diferentes. Particionar por nação-destino daria a mesma oferta a várias
  partições; para não duplicar unidades seria preciso um árbitro global
  (exatamente o laço de hoje), e a fila de mensagens só adicionaria overhead
  e uma segunda regra de desempate. Mudaria quem fica com a oferta mais
  barata (mudança de regra, não paralelização).
- **A ordem dos compradores é por índice de cidade e intercala nações**
  (:1656-1669, :1697): não é um corte por nação.
- **Setores também não são independentes:** o caixa do comprador
  (`service_external_room` lê `service_sub`/claim e
  `service_external_paid_today`, `sim_types.h:2607-2623`) é um só por cidade
  e é debitado a cada compra; o laço de setores é sequencial em cima desse
  caixa (:1648). Paralelizar setores mudaria a ordem de gasto do caixa.

Conclusão: a escrita é por cidade/setor, mas a **alocação** depende de uma
ordem global (setor → comprador → oferta). Não há partição por nação que
preserve a regra.

#### 10.4.3 O que é defensável: THINK/ACT por setor (compradores paralelos)

- **Mantém o laço de setores serial** (preserva a ordem do caixa do comprador).
- Dentro de cada setor: **THINK** em paralelo sobre os compradores (ou sobre
  comprador × oferta) montando, no slot do comprador, a lista ordenada das
  ofertas estrangeiras elegíveis (mesma escada `stable_sort` de :1689-1695,
  excluindo a própria nação :1709 e preço inválido). Leitura pura de
  `service_offer_units_`/`service_offer_price_` e do `unmet` do início do
  setor.
- **ACT** serial percorre compradores na ordem de índice de cidade e repete o
  corpo atual (:1697-1766) com os valores **vivos** (`offer.units`, `unmet`,
  caixa `room` de :1712, pagamento :1724). Conflito: o comprador anterior
  consome `offer.units`/caixa; o seguinte usa os valores vivos — é o mesmo
  clamp que o serial já faz (:1700-1720). A lista do THINK só remove o que o
  serial sempre pula (mesma nação, preço inválido), então a ordem e o
  resultado são os mesmos: **bit-idêntico** ao caminho serial.
- Opcional (só se a medição mostrar que a varredura domina): o THINK também
  pré-calcula um plano guloso de compra contra a oferta congelada; o ACT
  reaplica com clamp no estado vivo e, se sobrar `remaining`/caixa além do
  plano, continua na lista completa de ofertas elegíveis (que precisa ser
  guardada por slot — medir memória: compradores × ofertas por setor).
- **Ganho honesto:** só paraleliza a parte de seleção/varredura; a liquidação
  (`service_external_pay`/`service_receive`/`bop::note_ca`/`r3`, :1724-1764)
  continua serial por depender do caixa e das ofertas vivas. Se o perfil
  interno da fase mostrar que o custo está na liquidação, o ganho do THINK/ACT
  será pequeno e a conclusão honesta é "fase acoplada por escrita; otimizar
  estruturas, não esperar MT" — medir sub-blocos antes de prometer número.

### 10.5 FASE 3 — `trade` / arbitragem (mesmo exame)

#### 10.5.1 Estrutura e acoplamentos (âncoras)

- `phase_trade` (`blocks/market/phase.cpp:12-19`): `trade_food`, `trade_goods`
  e, por último, `trade_arbitrage`.
- `trade_arbitrage` (`blocks/market/arbitrage.cpp:554-1216`): flags
  (:559-566); `city_demand` (:609), `in_transit` inicial (:612-624), portos
  (:626-656), teto de embarques (`shipments_today`, :663-668); laço por
  produto (:745-1199) com **perna de compra** (:745-922) e **perna de venda**
  (:927-1198).
- `build_offer_ladder` (`arbitrage.cpp:31-157`) é `const`: lê só estoque
  congelado/`city_demand`, preços de abertura `open_prices_` (:74-89),
  portos/distância/tarifa e ordena por custo entregue, nação, cidade
  (:143-156). É a peça pura paralelizável.
- `settle_shipment` (:173-552) é quem escreve: caixa/estoque das cidades,
  `ws_.in_transit.push_back` (:513), `ws_.last_orders` (:543); o teto global
  `ws_.shipments_today` é gravado no fim (:1201) e as estatísticas
  `arb_stats_` são somadas no laço (:885-919, :1137-1194).
- Acoplamentos: estoque do vendedor (:852-856 compra, :1104-1109 venda),
  caixa do comprador (`trade_firm_room`, :860/:1111), teto global de
  embarques (:752-754, :807, :828, :867, :1085, :1116) e, na perna de venda,
  `in_transit` recalculado depois da compra (:931-943) e entre produtos.

#### 10.5.2 Perna de compra: THINK/ACT é defensável e bit-idêntico

- **Prefixo serial:** `city_demand`, `in_transit` do início da fase, portos,
  listas de vendedores/compradores e a ordenação dos compradores
  (razão desc, cidade asc; :795-805).
- **THINK paralelo por (produto, comprador)**: constrói a escada de ofertas
  com `build_offer_ladder` contra o estado congelado do início da fase
  (`const` :31-157). Nada é escrito no mundo; cada slot guarda a escada e os
  índices. É a parte O(cidades) por comprador × produto.
- **ACT serial na ordem de hoje**: produto crescente (:745), comprador na
  ordem ordenada (:806), oferta na ordem da escada (:827). Aplica
  `settle_shipment` com os valores **vivos** — o código já re-checa estoque
  do vendedor (:852-856), caixa (:860) e teto (:866-867) e recalcula
  `amount` (:861-867). Conflito: quem vem antes consome estoque/caixa/teto;
  o seguinte é clampado pelos valores vivos — mesma regra do serial, sem
  re-avaliação nova. A escada do THINK é um superconjunto (estoque congelado
  ≥ vivo): vendedores esgotados são pulados pelo mesmo teste de :852-856, na
  mesma ordem. Estatísticas e `arb_stats_.reference` (:820-824) só são
  tocados no ACT (com a checagem de oferta viva equivalente).
- **Resultado:** bit-idêntico ao serial; o ganho é a fração do custo da
  arbitragem que é montar escadas (medir a divisão compra × venda antes).

#### 10.5.3 Perna de venda: fica serial nesta fase

A perna de venda depende de `in_transit` recalculado **depois** da compra
(:931-943), de `operated_input`/`sell_reserve` (:952-978), de destinos
ordenados (:985-1032) e das duas rodadas nacionais (:1046-1197), com estoque
vivo relido (:1104-1109). Como cada produto escreve `in_transit` e consome o
teto global (:1116), THINK pela venda a partir do início da fase não
reproduz o serial. v1: a venda permanece serial no ACT do produto. Se a
medição mostrar que a venda domina a arbitragem, uma fase futura terá de
tratar o acoplamento explicitamente (não prometido aqui).

Determinismo: T1–T4; ACT continua na ordem exata de hoje (produto → comprador
→ oferta). Ganho estimado: `trade` = 0,46 s/dia; parcela da arbitragem e da
perna de compra **não medida** — medir com sub-blocos (`kPhaseTradeArb` já
existe; separar compra/venda).

### 10.6 Prioridade revista e build padrão das provas

| Ordem | Alvo | Custo fase 0 | Fração do dia | Padrão | Ganho esperado |
|---|---|---|---|---|---|
| **FASE 1** | `ai_groups` | 3,56 s/dia | 48,9% | THINK/ACT (§10.3) | ~0,2–0,5 s/dia com 8 threads (est.) |
| **FASE 2** | `services_external` | 1,36 s/dia | 18,7% | THINK/ACT por setor (§10.4) | fração da varredura (medir) |
| **FASE 3** | `trade` / arbitragem | 0,46 s/dia | 6,3% | THINK/ACT da perna de compra (§10.5) | fração da montagem de escadas (medir) |
| fora da fila | fases P/PN por cidade/nação | `accounting` 79 ms, `stock` 45 ms... | ~2% medido (1,1% + 0,6%) | já paralelas ou minúsculas | — |

A tabela substitui a ordem de §5.3. As provas de §5.2 valem sem mudança.

**Build padrão das provas: RELEASE.** A fase 0 provou a trajetória idêntica
(`301eab7b`) em Debug+diag, Release+diag e Release diag off; o smoke de 1 d
com 4 threads também foi idêntico a 1 thread. Portanto: gates, sondas e
rodadas A/B passam a rodar **em Release por padrão** — diag off para medir
`wall_us` e o dia real, `OGS_PROFILE_RELEASE=ON` quando o objetivo for o
recorte por fase (§6.2). **Debug fica reservado a diagnóstico** (e ao teste
unitário C++ que já roda nele). Continua proibido comparar número entre
builds (§6.2).

### 10.7 Verificação e pendências do adendo

- **FASE 1 (`ai_groups`):** sonda 10 d em Release, `N=1,2,4,8`, mesmo hash
  entre si; delta contra a baseline pré-MT registrado (§10.3.4); teste C++
  do bloco (`gdextension/tests/test_*`) e `sim_unit_tests` verdes;
  `economy_integration_test`, `population_demo_test`; `economy_ai_test`
  tem falha pré-existente de fixture (`money_type_mismatch` em
  `to_dict`/`from_dict`, commit `816b0044`), não confundir com regressão;
  `determinism_cross_process_test` uma vez no fecho da leva.
- **FASE 2 (`services_external`):** sonda 10 d `N=1..8` igual e comparada à
  baseline (o THINK/ACT é bit-idêntico por construção); medir antes o split
  seleção × liquidação.
- **FASE 3 (arbitragem):** sonda 10 d `N=1..8` igual e comparada à baseline;
  medir split compra × venda.
- **Pendências declaradas deste adendo:**
  1. medir a fração real do THINK em `ai_groups` (`kPhaseAiForecast` dentro
     de `kPhaseAiGroups`) e do split de `services_external` e da arbitragem
     antes de fixar qualquer ganho;
  2. decidir (§10.3.4) entre re-pinar a baseline após a FASE 1 ou rodar o ACT
     na ordem do ranking congelado;
  3. `services_external`: se a liquidação dominar, declarar a fase como
     acoplada por escrita e não prometer MT nela;
  4. arbitragem: perna de venda segue serial na FASE 3.
