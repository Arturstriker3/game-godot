# Paralelização do tick diário (MT) — desenho

**Leva:** MT (multithread) — autorizada pelo dono como prioridade depois do
**Money int64**. **Natureza:** DESENHO. Nenhuma linha de código, save,
`data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Base:** `main` em `928de894` (2026-12-13). Em divergência com o código, o
código vence.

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
| 25 | `phase_services_external` (:202) | nação | S/PN | paga com caixa de serviços de **outra** nação (escrita cruzada) | — |
| 26 | `phase_social` (:210) | cidade | P | medição 0..1; só leitura + campos da própria cidade | — |
| 27 | `phase_trade` (:215) | comprador (cálculo) | H | a ordem do matching importa; só o **cálculo** de candidatos/ofertas é paralelo, a liquidação é serial (A7) | **parcial** |
| 28 | `phase_accounting` (:219) | cidade + grupos | H | receita/lucro por construção (cidade) → distribuição de grupo/nacional é **serial** | — |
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
- o `scratch` é **pré-dimensionado** no build do mundo (nada de `new` no laço).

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
| `services_external` | receita paga ao caixa de serviços de outra nação | fila por nação |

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
   - `trajectory_sha256` do probe de **10 d** igual a `N=1` em `N=2, 4, 8`;
   - `save` (`to_snapshot`) e `status` (`get_status`) com **SHA-256 iguais**
     aos de `N=1` (é o que torna "byte-idêntico" verificável: 17 campos por dia
     em `tools/trajectory_digest.gd:68-86`, hash em `:226-232`);
   - o teste C++ do bloco (`gdextension/tests/test_*`) continua verde;
   - uma vez por leva, `determinism_cross_process_test` (dois processos).
4. **Perf A/B** em Release, 3 rodadas, mediana: a fase precisa cair de forma
   mensurável e o dia inteiro **não pode piorar**. Regra de reversão: se o dia
   não ganhar, reverte-se a fase (a S15 já usa esse critério,
   `core_refactor_plan.md:302`).
5. Registrar aqui o número medido (antes/depois) e a evidência.

**Qualquer divergência = reverte a fase.** Não existe "pequena diferença em
double" aceitável nessa leva.

### 5.3 Ordem das fases

Não se fixa aqui: a ordem é **por custo medido × fração paralelizável**
(Amdahl, §6). O que já se sabe estruturalmente:

- **primeiro** as P com scratch trivial (`demography`, `efficiency`,
  `plant_maintenance`, `agriculture`, `storage`, `social`, `region`,
  `urban_land::phase_month`, `reset`): baixo risco, mesmo padrão de
  `income`/`raw`;
- **depois** as PN (`strata`, `fleet`, `power`, `property`, `power_settle`,
  `bank_deposits`, `arrival`, `freight_return`): exigem barreira por nação e
  fila de mensagens;
- **por último** as H com parte serial (`accounting`, `fiscal`,
  `services_external`) — só a metade paralela;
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
| caches do dia da IA (`build_supply_cache`/`build_exposure_cache`) | `sim/ai/ai_risk.h:69-78` | fase da IA continua **serial** (um escritor) |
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
5. **IA** (`ai_phase_.run`): um escritor; já é cara e pode ser otimizada, mas
   não paralelizada por dentro sem um desenho próprio.
6. **`fx`, `monetary`, `credit`, `stock`, `bank_crisis`, `crisis`, `bop`**:
   agregados globais e ordem de crédito/resolução que mudam dinheiro.
7. **`national`/`world`** (matching): a ordem do ranking é a regra.

---

## 9. Verificação da leva (quando implementada) e pendências

Testes a rodar em **cada** passo do rollout (§5.2), e só eles:

| Mudança | Verificação |
|---|---|
| fase P/PN nova | probe 10 d com hash em `N=1,2,4,8` + teste C++ do bloco |
| contrato C++↔GDScript (flag nova) | `economy_integration_test`, `economy_ai_test` |
| regra de longo prazo tocada | `economy_long_run_test` (só se mexer em acumulação) |
| fecho da leva | `determinism_cross_process_test` + perf Release 3× |

`economy_panel_test.gd` **não** entra (falha por BOM pré-existente em
`core/ui/city_economy_panel.gd`, fora do escopo).

### Pendências declaradas

1. **Medição por fase (§6)** — bloqueia a ordem do rollout e a meta.
2. **Default**: o código hoje usa `hw-2` (teto 8), o plano da S16 pedia default
   1. A leva MT decide explicitamente qual vale depois do fecho.
3. **`OGS_THREADS`**: não existe; é pré-requisito do rollout.
4. **Fases 10, 20, 21, 23, 25, 29**: classificação estrutural; confirmar no
   código antes de paralelizar (passo 0 de cada fase).
