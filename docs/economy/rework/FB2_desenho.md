# Fase B — investimento endógeno (b2: DESENHO da indústria)

> **Status:** desenho da leva b2 (indústria). **Nada implementado nesta leva.**
> Base: `rework/r6-trabalho` @ `a55e199b` (b1 de serviços já implementado atrás
> de `rework.investment_endogenous`, default `false`). D-FB-11 definiu indústria
> como b2; obra/rampa de construção **já existem** (o canal de investimento não
> é um sistema novo, é a regra que decide quando e quanto). Sem merge/flip.
>
> Artefato do diagnóstico: `G:/opengs_tmp/r6/fb2_diag.json` (run 90 d default,
> 5 nações, sob o lock `G:/opengs_tmp/opengs_godot_test.lock`), extraído de
> `fb2_full.json` (`trajectory=f6feb1ef…`, o mesmo pin do `fb_diag` original).

## 0. Resumo executivo

1. **O canal industrial de hoje existe, mas está praticamente congelado.** Em
   90 d com o default do jogo, o investidor da IA fez **74 investimentos**
   (50 privados + 24 de grupo), mas a capacidade industrial **líquida** nova nas
   5 nações foi de **47,1 t/dia** contra **580,8 t/dia primários** (soja 178,
   arroz 143, algodão 100, trigo 86, carvão 36, milho 25, petróleo 12). O
   estoque industrial de 31.998 t/dia (283 plantas, 245.046 vagas) **não
   expandiu**: o investimento foi para comida e mineração, não para fábrica.
2. **Os 7 nascimentos industriais são minúsculos.** As 7 fábricas novas
   (plástico 3, calçado 1, álcool 1, remédio 1, terras raras processadas 1)
   somam **47 t/dia** e **400.657 XGS** de capex; as 7 primárias novas
   (algodão 3, carvão 3, petróleo 1) somam 296.006 XGS. O `kMaxCapacity = 40`
   e o tamanho `clamp(shortage, 2, 40)` do investidor explicam a escala: a
   planta nova nasce no tamanho da *lacuna local*, não na escala de referência
   do bootstrap (439 plantas) nem na escala das fábricas já instaladas.
3. **O livro industrial é positivo (margem 77,9% em 90 d), mas isso não puxa
   investimento** porque o gate do investidor é a **escassez** (`shortage`), não
   a margem. Com a planta existente cobrindo a demanda, não há lacuna e não há
   projeto. O canal b2 precisa separar *margem* (livro da planta) de *demanda
   insatisfeita* (lacuna) e dar orçamento mensal ao lucro retido.
4. **Nada deprecia planta.** Só moradia (1%/ano, `housing.cpp`), estágio de mina
   (D-086, depleção de recurso, não capital) e desgaste de frota. A capacidade
   da fábrica de 30 anos vale o mesmo que a nova; não há manutenção nem baixa.
   O b1 implementou depreciação **só para serviço** (`investment_endogenous.h`
   `depreciate`/`maintenance_cost`; `services.cpp:1612-1625`).
5. **A classe D-083 (mina sem trabalhador) não tem canal de saída próprio.**
   No 365 d do QA R6a, 13–14 falências foram todas minas com `workers = 0`,
   `utilization = 0`, `market_sold = 0`; a mina "opera" (`operating = true`),
   paga opex, acumula `loss_days`, hiberna e vai a leilão sem comprador. O run
   de 90 d mostra a mesma classe em primárias (EUA soja 11.277 t/dia, CHN
   batata 66.706, NGA soja 19.101 com 0 trabalhador). A saída de b2 deve tratar
   `workers = 0` como **ociosidade**, não como falência.
6. **A projeção honesta é modesta.** O canal industrial é a **transmissão**
   (lucro → capacidade) e o **reparo** (depreciação/saída), não a alavanca de
   nível. A indústria real é ~19–27% do emprego (ILOSTAT, `sector_employment.json`),
   mas as plantas formais do jogo somam 245 mil vagas industriais (5 nações),
   ~0,04% da população simulada; o grosso do emprego é o residual de serviço.
   O canal sozinho adiciona ordem de **milhares a dezenas de milhares de vagas**
   no horizonte, não os 59–73× do gap. O gap é de **demanda** (B2B, governo,
   exportação, consumo final), não de capex.

## 1. Diagnóstico (código + run 90 d)

### 1.1 Como planta industrial nasce, cresce e morre hoje

**Nascimento — `AiPrivateInvestor::plan_city`/`try_template`**
(`gdextension/src/sim/ai/ai_private.cpp:473-1080`; grupo em `ai_group.cpp`):

- Pré-condição de caixa: `firm_cash × kCapitalShare(0,35) ≥
  kCapitalPerCapacity(2.000) × kMinCapacity(2)` (`ai_private.cpp:479-484`).
- Ordem: (1) comida se `food_deficit ≥ kMinShortageTons`; (2) matérias-primas e
  bens industriais na ordem estável de `templates.non_food` (`:513-558`).
- Gates industriais: `shortage = ai_market(..., kAiShortage) ≥ 0,5`;
  cadeia final só com `food_secure` (`kFoodSlackForChains = 1,10`); insumo
  local/produzível (`input_available`/`chain_inputs_producible`, `:549-551`);
  `reference_price − unit_cost > kMinMarginPerTon(0,5)` (`:730-733`);
  payback ≤ 150 d (primária), 730 d (bulk/indústria) (`:37-43`);
  `forecast_monthly` fecha o caixa (`:866-922`); anti-manada 3 plantas/30 d
  por bem e exposição (`:929-961`).
- **Tamanho:** `capacity = clamp(effective_shortage, kMinCapacity=2,
  kMaxCapacity=40)` (`:736`); para mineral, teto pela demanda externa × 1,2
  (`:737-746`); limitado por `available / unit_capital` (`:758-760`).
- **Obra:** `action_invest`/`action_build` reserva o custo, paga conforme a
  obra avança e credita `construction_revenue_pending`; a capacidade entra na
  conclusão (`construction.cpp:422-465`); `ramp_days = kRampDays` (90 d) de
  carência de falência. Prazo por tipo (D-062): comida 15 d, mina 45 d,
  fábrica 60 d, primária 30 d, escalado por `log2(capacidade/10)` em
  [0,5; 2,5].

**Crescimento — expansão e aprofundamento:**

- `action_invest` (sem `instant_construction`) vira `ConstructionProject` de
  expansão (`expand_existing = true`), sem duplicar obra em andamento
  (`actions.cpp:98-115`).
- Mina: `action_deepen_mine` (D-086) abre o estágio seguinte e soma +50% de
  capacidade (obra `90 + 30 × estágio` dias).

**Morte — prejuízo persistente ou crise (`sim_core.cpp:1425-1525`):**

- `building.profit < 0` e operando → `++loss_days`; senão zera (`:1500-1505`).
- Sem crise: `loss_days ≥ kLossDaysBeforeClose` (60) e não estratégica →
  `bankrupt = true` (`:1513-1517`). Com crise D-126 (default): hibernação →
  leilão → liquidação (`crisis.cpp`), com `pending_layoffs`.
- **Não há saída "normal"** para planta lucrativa mas obsoleta, nem
  encolhimento gradual.
- Serviço tem caminho paralelo: `kServiceLossDays = 60` (`services.cpp:1099`).

### 1.2 De onde vieram os 74 investimentos do `fb_diag`

- Log de 90 d (`fb_diag_90.log`): `tentativas=884 rejeitadas=90 (10,2%)
  investimentos=74 (privado=50 grupo=24)`; anti-manada máx. 30 d = 3.
- O run de b2 (`fb2_diag.json`) mostra **onde** a capacidade foi adicionada:
  **primário 580,8 t/dia** (soja, arroz, algodão, trigo, carvão, milho,
  petróleo) contra **industrial 47,1 t/dia** (plástico, calçado, álcool,
  remédio, terras raras). Os 74 investimentos são, na prática, **comida e
  mineração**, não fábrica. O investidor industrial não expandiu as fábricas
  existentes porque não viu `shortage` — a oferta existente cobre a demanda
  corrente.
- Nascimentos totais de prédio no run: **14** (7 primários + 7 industriais),
  **0 mortes de prédio** (a saída foi pela D-126: 399 liquidações, 650
  hibernações, 330 reaberturas).
- Capex das plantas novas: **industrial 400.657 XGS** (7 plantas) +
  **primário 296.006 XGS** (7 plantas) = **696.663 XGS** em 90 d. Para
  comparação, o b1 de serviços mediu **5.259.160 XGS** de capex em 90 d
  (calibração C). O canal industrial é ~7,6% do capex de serviço.

### 1.3 O que deprecia hoje

| ativo | depreciação | fonte |
|---|---|---|
| moradia urbana | 1%/ano | `sim/housing.cpp:109` (`kUrbanDepreciationPerYear`) |
| estágio de mina | depleção de reserva (não é capital) | D-086, `production.cpp` |
| frota | desgaste operacional no custo (não é baixa) | `freight.cpp` |
| **planta industrial / prédio** | **nada** | — |
| serviço (b1) | 4%/ano equipamento, 2%/ano estrutura, manutenção 50% | `investment_endogenous.h:163-199`, `services.cpp:1612-1625` |

`Building` (`sim_types.h:332-398`) tem `capital_per_capacity`, `capacity`,
`jobs`, `wage`, `opex`, `utilization`, `output_scale`, `loss_days`,
`ramp_days`, `revenue`, `input_value`, `costs`, `profit`, `paid_wages`,
`paid_opex`, mas **não tem idade, baixa nem manutenção**. O livro do dia é
`building.costs = paid_wages + paid_opex + input_value; building.profit =
revenue − costs` (`sim_core.cpp:1240-1242`).

### 1.4 A classe D-083 (mina sem trabalhador) e a saída

- QA R6a §7: 365 d com **13–14 falências**, todas **minas** com
  `workers = 0`, `utilization = 0`, `market_sold = 0`.
- Causa: em `production.cpp:170-171`, a produção usa
  `labor = workers / jobs` (0 sem trabalhador), mas em `sim_core.cpp:1445-1450`
  a primária com estágio não esgotado tem `operating = true`; ela paga opex,
  acumula `loss_days` e entra na escada D-126.
- O run de b2 mostra a mesma classe em primárias no dia 90: **EUA soja 11.277
  t/dia, CHN batata 66.706, NGA soja 19.101** com `workers ≈ 0`.
- **Conclusão:** a saída de b2 deve ter uma porta específica para
  `workers = 0` / `utilization = 0` (ociosidade), que **hiberna** o ativo em
  vez de matá-lo por prejuízo. Isso resolve a classe sem apagar capital nem
  dívida.

### 1.5 Saúde do run de b2

`G:/opengs_tmp/r6/fb2_diag.json` (90 d, default do jogo, `threads=1`, sob lock):

- `trajectory_sha256 = f6feb1ef…` (o mesmo pin do `fb_diag` original; a
  instrumentação é neutra).
- 0 falências de planta no contador legado; **2.667 falências de serviço**
  (caminho antigo); 399 liquidações / 650 hibernações / 330 reaberturas;
  0 violações, 0 travados, drift **0,000793**, comida v2 **27/179**.
- O recorte por produto foi feito em `get_crisis_status` (nascimento/morte/
  capacidade) e `get_city_status` no fecho (livro/capex). `capacity_added` é o
  delta diário **positivo após o dia 0** (incremental); `capex_new_survivors` é
  a capacidade × `capital_per_capacity` das plantas **nascidas após o dia 0**
  que sobreviveram (piso: nasce-e-morre antes do dia 90 não entra).

## 2. Proposta b2 (a)–(m)

### (a) Margem EMA por PLANTA (livro da planta)

- **Livro:** `π_t = (revenue_t − input_value_t − paid_wages_t − paid_opex_t) /
  max(revenue_t, ε)`. É exatamente `building.profit / building.revenue` do
  livro do dia (`sim_core.cpp:1240-1242`), com os **valores pagos**
  (`paid_wages`/`paid_opex`), não os contratados. Receita ≤ ε, NaN/inf ou
  ausência de operação → **não atualiza** (mantém a última válida).
- **Estado por planta:** `margin_ema[building]`, `margin_obs[building]`,
  `margin_last_day[building]`. EMA `m ← m + α(π − m)`, **α = 1/30** (mesma
  janela do b1). Antes de `kMinObs` observações válidas, a planta **não
  investe** (`no_data`, sem prior inventado).
- **Por planta, não por cidade×setor:** o capital industrial é da planta; a
  margem de uma fábrica não financia outra. O status agrega por cidade×produto
  só para leitura.
- **Recorte industrial:** `industrial = recipe ≥ 0 ou input_product ≥ 0`;
  `primária = caso contrário`. O **investimento** (b) é industrial; a
  **depreciação (e) e a saída (f)** cobrem todos os `Building` (inclusive minas,
  por causa da D-083). Fazenda de cesta fica fora do gatilho de investimento
  (já tem regra sazonal/subsistência), mas entra na depreciação/saída.
- **t16 (gate obrigatório):** a margem só é usada para calibrar depois do
  assert `paid_wages + paid_opex + input_value ≤ revenue + caixa` no dia
  (D-FB-13 do b1). O run de b2 mede margem industrial de **77,9%** (5 nações:
  receita 506.076, lucro 394.080, insumo 92.391), o que é o mesmo artefato de
  folha baixa do t16 — não calibrar em cima dele.

### (b) Gatilho e tamanho (obra/rampa existentes)

- **Cadência:** decisão **mensal** no fechamento (A6), como o b1; a obra usa o
  `ConstructionProject` e a rampa de 90 d já existentes. Nada de sistema de
  obra novo.
- **Elegibilidade (três juntas):**
  1. `margin_ema ≥ kIndustryEntryMargin` (recomendado **6%**, separado do
     `kServiceEntryMargin` legado de 8% para preservar o OFF);
  2. `unmet_share = unmet / max(demand, ε) ≥ kIndustryUnmetShare`
     (recomendado **8%**, espelhando a calibração C do b1);
  3. `margin_obs ≥ kIndustryMinObs` (recomendado **30**; ver D-FB2-02) e todos
     os termos finitos.
- **Tamanho:** `capacity = clamp(unmet × 1,25, min_viable, affordable)`, com
  `min_viable` = **escala de referência do bootstrap** (`capacity_min`/
  `capacity_max` = 0,05/20 na média ponderada, 439 plantas) ou um piso
  declarado por classe; **não** `kMinCapacity = 2`. O `kMaxCapacity = 40` do
  investidor atual é um teto de lacuna local, não de projeto; o b2 usa o
  orçamento mensal como teto (`affordable = B_city / unit_capital`).
- **Orçamento mensal:** `B_city = r × max(0, profit_month_city)` com `r`
  (recomendado **0,50–0,60**, o mesmo D-FB-03 do b1); a fila `K` (recomendado
  8–16) é determinística por `(margin_ema − limiar) × unmet_share`, desempate
  por produto e cidade. Um projeto por cidade×produto por mês.
- **RELAÇÃO COM O INVESTIDOR ATUAL:** com a flag ON, a **elegibilidade,
  tamanho, orçamento e funding** passam a ser do canal b2; o `forecast_monthly`,
  a anti-manada e a exposição do `ai_brain` continuam como **filtros de
  risco** (não decidem sozinhos o capex). Com a flag OFF, `ai_private`/
  `ai_group` atuais ficam byte a byte.

### (c) Capex por TIPO de planta (dado existente)

- **Dado de custo de capital existe e está declarado:**
  - receitas: `data/definitions/economy/recipes.json` (124 receitas),
    `capital_per_capacity` de **3.000** (vestuário/tecido/calçado/
    processamento de comida), 4.000 (farinha/pão/arroz/ração), 5.000–15.000
    (química/plástico/eletrônicos/chips), **180.000** (microchips); lido em
    `ai_templates.cpp:221` (`recipe.capital_per_capacity`);
  - primárias: default `Building::capital_per_capacity = 2.000`
    (`sim_types.h:348`; `kCapitalPerCapacity` em `ai_private.cpp:36`);
  - obra: `ConstructionProject.total_cost` (`construction.cpp:1332-1340`,
    `p.total_cost / p.capacity`).
- **Sem dado para um tipo novo:** derivar do `capital_per_capacity` da receita
  mais próxima (mesma classe `plant_class`) ou do custo de construção já
  existente; **declarar a derivação** no dado, nunca inventar um número "de
  fonte".
- **Medido no run:** 7 plantas industriais novas, 400.657 XGS, 47 t/dia. O
  capex por vaga industrial varia de ~500 XGS (tecido: 3.000/6) a dezenas de
  milhares (microchips 180.000); a projeção (l) usa essa faixa.

### (d) Funding: caixa → poupança → crédito C3/C4 (identidade fechada)

Mesma ordem declarada do b1 (D-FB-06):

1. **caixa da firma/grupo** acima do capital de giro (já é equity; não move
   dinheiro);
2. **poupança das famílias** acima da reserva alimentar robusta (F3/Q-004),
   debitada por quintil (`charge_households`), movida `savings → firm/construção`;
3. **crédito bancário C3/C4** só se `bank::capacity` e `bank_crisis::credit_factor`
   permitirem, com `loan_rate` e payback ≤ o limite; é M1 contra dívida
   (`bank.cpp::lend_city`), contabilizado em `bank_money_delta_total`.

- **Identidade no ato:** `Δfirm_cash + Δsavings − Δbank_loans = 0`; o gasto
  vira receita do setor de construção (`construction_revenue_pending`) e o
  ativo (capacidade) nasce com o custo real. Nenhum dinheiro é criado;
  nenhum ativo nasce sem custo.
- **Sem caixa:** o projeto fica na fila e tenta no mês seguinte; não cria
  banco nem crédito.
- **(d.1) A dívida nunca some:** na saída (f), o passivo segue o tomador; o C6
  faz provisão, renegociação ou baixa com perda do banco.

### (e) Depreciação: estrutura 2%/ano, equipamento 4%/ano, com manutenção

- **Reuso do b1:** `investment_endogenous::depreciate()` e `maintenance_cost()`
  (`investment_endogenous.h:163-199`). Para um `Building`:
  - valor de reposição `V = capacity × capital_per_capacity`;
  - taxa mensal `δ/12` com `δ = 4%/ano` (equipamento/indústria) ou `2%/ano`
    (estrutura/fábrica), conforme a classe (D-FB2-07);
  - `capacity ← capacity × (1 − δ/12)`; a capacidade **nunca cai abaixo de
    `min_capacity` por depreciação** (abaixo dele só a regra de saída);
  - manutenção `M = δ/12 × V × m_share`, `m_share = 0,50`, paga do caixa
    operacional; **sem caixa**, a capacidade decai `2δ` no mês e acumula
    `loss_days` (transparência: é perda de ativo, não dinheiro criado).
- **Contabilidade:** a depreciação é **custo** (reduz `profit` e dividendo),
  não transferência de caixa. O capex de reposição é a única saída.
- **Exceção declarada:** ativos semeados com `capital_per_capacity` degenerado
  (refinarias `SEED-REFINERY-*` medem `cpc ≈ 1` no run) **não** usam
  `capacity × cpc` para depreciação; usam a referência da classe ou ficam
  fora do bloco até o dado ser corrigido (borda k.9).
- **Não inventar dado:** 2%/4% são defaults declarados (D-FB-07), não fonte; a
  sensibilidade 2/4/6% escolhe a taxa que estabiliza o capital em 10 anos.

### (f) Saída: margem negativa → turnos → hiberna → fecha (C6 + D-083)

- **Ordem declarada:**
  1. `margin_ema < −5%` por **6 observações mensais** consecutivas →
     `shrinking = true` (não por um dia ruim);
  2. encolhe **10% da capacidade por mês**; `jobs` caem na mesma proporção e
     `workers = min(workers, jobs)`; liberados vão a `pending_layoffs` (D-126)
     ou ao matching do `labor_day`;
  3. `capacity < min_capacity` ou capital de reposição `≤ 0` → **hiberna**
     (D-126) ou **fecha** (`bankrupt` + leilão/liquidação);
  4. **dívida não some**: C6/C3 fazem provisão/renegociação/baixa; o credor
     tem prioridade no leilão.
- **Interação com C6:** b2 só decide **quando** encolher/hibernar/fechar; o
  **como** (provisão, leilão, recuperação) continua no C6. Nenhum caminho novo
  de dinheiro.
- **D-083 (mina/planta sem trabalhador):** `workers = 0` ou `utilization = 0`
  por `kIdleHibernateDays` (recomendado **30–60 d**) → **ociosidade**: a planta
  entra na hibernação **antes** do relógio de falência, com o capital e a
  dívida preservados; reabre quando houver trabalhador/demanda. Isso resolve a
  classe de falência (as 13–14 minas do 365 d) **por este canal**, sem
  apagar capital. A regra `strategic` (bootstrap) continua protegida de
  fechamento; a ociosidade pode hibernar, mas não liquidar.
- **Por que 6 meses:** alinhar à cadência mensal e não reintroduzir churn
  sazonal (D-099 já trata entressafra).

### (g) Interação com cadeias de insumos (nascer e morrer)

- O gatilho **precisa olhar o insumo** antes de criar a planta, senão ela nasce
  e morre:
  1. **insumo local:** capacidade existente do bem-insumo na cidade
     (`ai_existing_capacity`) ou produção possível (`chain_inputs_producible`);
  2. **insumo importável:** cotação de importação da cidade (`import_price`/
     CIF do D-109) > 0 e **preço que fecha a margem** no `forecast_monthly`;
  3. **demanda a jusante:** para um intermediário novo, a capacidade/demanda
     da fábrica final já instalada (`ai_derived_input_demand`) — sem isso o
     intermediário nasce sem comprador.
- O canal publica contadores por cidade×produto: `no_input`, `no_import`,
  `no_downstream`, `margin_low`, `unmet_low`, `budget_low`, `queue_full`,
  `idle_hibernate`. Sem isso não se sabe se o gargalo é insumo, demanda ou
  caixa.
- **Reuso:** `input_available`, `chain_inputs_producible`,
  `ai_derived_input_demand` já existem (`ai_private.cpp:526-552, 686-691`);
  o b2 acrescenta a perna **importável** e o contador.

### (h) Escopo da flag: mesma `rework.investment_endogenous` + sub-flag

- **Recomendação: manter a flag-mestra `rework.investment_endogenous` e ligar
  a indústria por uma sub-chave `industry` (default `false`), no mesmo bloco
  e no mesmo save.** O estado já tem o placeholder
  `WorldState::investment_endogenous_industry` (`world_state.h:1677`) e o
  loader já publica `investment_endogenous_industry = false`
  (`definitions_loader.cpp:1229`); é a menor mudança e evita dois blocos de
  save.
- **Por quê:** b1 (serviço) já está calibrado e pode flipar sem arrastar a
  indústria; a indústria flipa depois do QA de b2. A flag-mestra liga o bloco
  de estado; a sub-chave liga o caminho industrial. OFF em qualquer uma =
  byte-idêntico.
- **Alternativa (flag própria `rework.investment_industry`):** só se o dono
  quiser flips totalmente independentes e aceitar dois blocos/marcadores. Não
  é a recomendação.
- A flag é **configuração de fluxo**, não estado; o save carrega o marcador
  `industry.on`, não a flag.

### (i) Save aditivo (EMA por planta — tamanho)

- **Bloco por prédio (chave `building.id`), só com a flag ON:**
  ```
  investment_industry: {
    on: true, last_day: N,
    plants: {
      "<building_id>": {
        margin_ema, margin_obs, margin_last_day,
        capital_stock, consecutive_loss_months,
        shrinking, idle_days, hibernated_by_b2
      }
    }
  }
  ```
- **Tamanho:** ~30–40 B por planta em memória (2 doubles + 3 ints + 2 bools +
  overhead). O mundo tem ~**2,4–3 mil prédios** no dia 0 (849 fazendas de
  `scenario/buildings.json`, ~1.020 minas D-087, 439 plantas do bootstrap,
  112 refinarias, usinas) e ~2,5–3 mil após 90 d; o bloco fica em
  **~100–120 KB de memória** e **~0,5–1 MB no JSON** do save (o b1 é 4–8 MB
  por cidade×setor). Medir no round-trip; se passar de 1 MB, serializar como
  arrays/`PackedFloat64Array`.
- **Load antigo:** sem o bloco, semeia `margin_obs = 0` (sem reprojetar) e não
  investe até `kMinObs`. A versão do save continua **46**; o bloco é aditivo e
  só existe com a flag. **Round-trip `N = K + (N − K)` bit-exato com ON; OFF
  igual ao pin atual.**

### (j) O que re-baselina

ON muda: capacidade industrial/primária, produção, preço, demanda de insumo,
receita de construção, caixa firme/grupo, crédito, poupança, emprego e folha,
comida (via preço de insumo), ILO/informalidade (via R6c), migração (via renda)
e o save/status. Portanto:

- **OFF:** todos os pins atuais (save, status, `trajectory_sha256`) ficam
  iguais; A0/S0/demo OFF byte-idênticos.
- **ON:** novo baseline a caracterizar em 10/90/365 d e **3650 d** (o equilíbrio
  do capital é de anos). Gates: comida, falências, drift, ILO, informalidade,
  emprego formal, margem média, capacidade, poupança, caixa e capex.
- **Nenhum número de calibração nesta leva.** As taxas (6%/8%, 30 obs,
  retenção 50–60%, 2%/4%, −5%/6 m, 10%/mês, 30–60 d de ociosidade) são
  defaults declarados; a calibração escolhe a combinação que estabiliza o
  capital em 10 anos, não a que "fecha" um gate.

### (k) Bordas

1. **Cidade com uma única planta do produto:** sem competição, o livro é o da
   planta; a saída **não pode** matar o único fornecedor de um bem essencial
   sem substituto — nesse caso, hiberna com proteção (como `strategic`) e
   reabre; fechar só com leilão comprador.
2. **Insumo importado:** usa a cotação CIF/`import_price` (D-109); se o preço
   importado não fecha a margem, não nasce (ou nasce declarando o prêmio).
3. **Guerra/destruição futura:** API `destroy_capacity(city, product, share)`
   marca impairment, reduz capacidade e gera `pending_layoffs`; a dívida
   permanece; a reconstrução é capex normal. Nenhum dinheiro criado.
4. **Planta sem trabalhador (D-083):** `workers = 0`/`utilization = 0` por
   30–60 d → hiberna (f), não falir.
5. **Margem NaN/inf/receita ≤ 0:** não atualiza a EMA; sem `kMinObs`, não
   investe; assert de finitude no tick.
6. **Produto novo sem histórico:** espera `kMinObs`; `no_data`; nenhum prior.
7. **Planta estratégica/bootstrap:** mantém a carência de fechamento; pode
   hibernar por ociosidade, mas não é liquidada enquanto a demanda final não
   existe (F3).
8. **Multi-cidade:** EMA e fila são por planta/cidade; um projeto não consome o
   envelope de outra cidade. Agregação nacional só para status.
9. **`capital_per_capacity` degenerado (`≈ 1`, refinarias semeadas):** não usar
   `capacity × cpc` para depreciação/exit; usar a referência da classe ou
   excluir do bloco até corrigir o dado.
10. **Dono grupo/estrangeiro:** capex do caixa do grupo, dividendo/repatriação
    contabilizados; sem dupla contagem com a firma local.
11. **Setor sem preço/min_capacity zero:** pula e publica `no_data`; divisão
    segura.

### (l) Projeção honesta (formal × gap)

- **Medido (5 nações, 90 d, `fb2_diag.json`):** 283 plantas industriais,
  **31.998 t/dia**, **245.046 vagas** (`jobs`), 229.840 trabalhadores,
  receita diária 506.076, lucro 394.080, insumo 92.391 (margem 77,9% — t16).
  A capacidade industrial nova foi **47,1 t/dia**; o capex das 7 plantas novas
  foi **400.657 XGS**.
- **Denominador:** as 5 nações somam 625,4 M de população simulada; 245 mil
  vagas industriais formais são ~**0,04%**. O emprego total é dominado pelo
  residual de serviço (o `market.jobs` dos EUA sozinho é 61,8 M) e pela
  agricultura; a âncora ILO de indústria (19–27% do emprego) é uma **métrica
  publicada separada** (`sector_workers[1]`), não as vagas das plantas. Dentro
  das **plantas modeladas**, a indústria é **17,8%** das vagas (245.046 /
  1.374.732) — perto da âncora, mas as plantas modeladas são uma fração do
  emprego total.
- **O que o canal adiciona:** o capex industrial medido é ~0,4 M XGS/90 d. A
  razão capex/vaga industrial varia de ~500 XGS (tecido: 3.000/6) a dezenas de
  milhares (microchips 180.000). Uma rampa de 10× (4 M/90 d) adiciona ordem de
  **8–40 mil vagas**, isto é **+1–5% da base formal de serviço (769 mil)** e
  um arredondamento diante do gap de 59–73×. O canal **não fecha o gap**; ele
  converte lucro em capacidade e repara o capital.
- **Teto realista:** a indústria real é ~19–27% do emprego (ILOSTAT, 2023:
  NGA 12%, IND 25%, BRA 20%, DEU 27%, USA 19%; 174 nações por interpolação de
  renda, `sector_employment.json`). Chegar ao topo da banda exigiria dezenas de
  milhões de vagas industriais formais, o que a **demanda por bens industriais**
  (insumo + consumo + governo + exportação) não sustenta aos preços atuais. O
  b2 é necessário (sem ele a capacidade não cresce e não há depreciação/saída),
  mas **não suficiente**; o nível é a demanda e a reconciliação t16.

### (m) Decisões numeradas (com recomendação)

| id | decisão | opções | recomendação |
|---|---|---|---|
| D-FB2-01 | Escopo do canal | só indústria / indústria+minas / todos os prédios | **indústria (investimento) + minas (deepen/exit); fazenda fora do gatilho, dentro da depreciação/saída** |
| D-FB2-02 | Janela da EMA | 15 / 30 / 60 obs | **30 obs** (capital é lumpy; o b1 usa 15 após calibrar) |
| D-FB2-03 | Fonte da margem | livro da planta / mercado / híbrido | **livro da planta (`profit/revenue`), mercado só sem planta** |
| D-FB2-04 | Gatilho | margem só / margem+unmet | **margem ≥ 6% e unmet ≥ 8%** (espelha a calibração C do b1) |
| D-FB2-05 | Tamanho | `clamp(shortage,2,40)` / `unmet×1,25` / orçamento | **`clamp(unmet×1,25, min_viável, affordable)`**; `min_viável` = escala do bootstrap, não 2 t/dia |
| D-FB2-06 | Funding | caixa / caixa+poupança / +crédito | **caixa → poupança acima da comida → crédito C3/C4** |
| D-FB2-07 | Depreciação | 2% / 4% / 6% | **4% equipamento/indústria, 2% estrutura**, manutenção 50% |
| D-FB2-08 | Saída | 3 / 6 / 12 meses | **−5% por 6 meses → encolhe 10%/mês → hiberna/fecha < min_capacity** |
| D-FB2-09 | D-083 (sem trabalhador) | falir hoje / hibernar | **`workers=0`/`utilization=0` por 30–60 d → hiberna (capital e dívida preservados)** |
| D-FB2-10 | Flag | própria / mestra+sub | **mestra `investment_endogenous` + sub-chave `industry` (default false)** |
| D-FB2-11 | Save | novo bloco / aditivo | **bloco aditivo por prédio, versão 46, marcador**, ~0,5–1 MB |
| D-FB2-12 | Cadeia de insumo | só local / local+importável+downstream | **exigir local OU importável (CIF) e demanda a jusante; publicar `no_input`/`no_import`/`no_downstream`** |
| D-FB2-13 | Projeção | prometer gap / transmitir | **não prometer o gap; b2 é transmissão/reparo; medir 10/90/365/3650** |
| D-FB2-14 | Planta estratégica | fechar / proteger | **proteger de liquidação; hibernar por ociosidade** |
| D-FB2-15 | Assert t16 | opcional / obrigatório | **obrigatório antes de calibrar** |

## 3. Critério de aceite desta leva (desenho)

- [x] Diagnóstico do código (nascimento/crescimento/morte/depreciação) com
  paths e constantes.
- [x] Run 90 d instrumentado, sob lock, com `fb2_diag.json` para
  USA/CHN/NGA/SGP/BRA (nascimentos/mortes/capacidade/capex/livro por produto).
- [x] Proposta (a)–(m) com fórmulas, funding fechado, depreciação, saída,
  D-083, cadeia de insumo, flag, save, re-baseline, bordas e projeção.
- [x] Decisões D-FB2-01..15 com recomendação.
- [x] Nenhuma mudança de jogo, dado, save, cena ou UI nesta leva.
- [x] `git status` limpo exceto `FB2_desenho.md` e o status do `R6_plano.md`.

## 4. Reprodução

Artefatos em `G:/opengs_tmp/r6/` (fora do repositório), sob o lock
`G:/opengs_tmp/opengs_godot_test.lock`:

```powershell
# 90 d default do jogo, probe instrumentado (cópia temporária do c1)
& $godot --headless --path . --script G:/opengs_tmp/r6/fb2_diag_run.gd -- `
  --days=90 --out=G:/opengs_tmp/r6/fb2_full.json

# leitura do bloco pequeno (recorte por produto)
node -e "const d=require('G:/opengs_tmp/r6/fb2_diag.json');console.log(d.nations.USA.industrial_totals);"
```

O probe só lê `get_status`, `get_services_detail`, `get_city_status` e
`get_crisis_status`; não move dinheiro nem altera o mundo. O run reproduz
`trajectory=f6feb1ef…` (o pin do `fb_diag` original), 0 falências de planta,
0 violações, drift 0,000793.

## 5. Riscos

- **Superestimar o canal:** margem alta não é demanda; o run mostra margem
  industrial 77,9% com capacidade nova de apenas 47 t/dia. O b2 não deve
  prometer o gap.
- **t16:** a folha do livro é baixa (o lucro industrial é 78% da receita);
  calibrar antes do assert é retrabalho garantido.
- **Semear planta sem insumo:** nasce e morre; o gate (g) é obrigatório.
- **Depreciação sem manutenção:** se o caixa apertar, a capacidade decai 2δ e
  entra em espiral; a saída (f) e o C6 precisam estar prontos antes do flip.
- **Save:** medir o round-trip; o bloco é pequeno, mas o número de prédios
  pode crescer.
- **Refinarias com `cpc ≈ 1`:** não usar a fórmula de depreciação cegamente
  (borda k.9).
- **D-083:** a hibernação por ociosidade não pode virar "zumbi" eterno; o
  contador `idle_days` e o leilão com comprador fecham o ciclo.

## 6. Próximos passos (leva 3, após decisões)

1. Fechar D-FB2-01..15 com o dono.
2. Implementar atrás da flag: estado/EMA por planta; orçamento/fila; gate de
   insumo (local/importável/downstream); depreciação; saída e ociosidade
   (D-083).
3. Assert t16 + testes de conservação (`money_total`, ativos, dívida).
4. Prova OFF byte-idêntica, RT `N = K + (N−K)`, ON 10/90/365, long-run 3650.
5. QA independente antes de qualquer flip. **Sem merge/flip nesta leva.**

## 7. Implementação (04/12/2026, branch `rework/r6-trabalho`)

**Status: implementado atrás da flag (mestra + sub-chave `industry`), sem
flip. O gate ON 90 d FECHA** (sem aborto; `stalled=0`, `drift −0,002447`).
A causa do drift de 5.053,83 era a fatia privada da distribuição passando de
1 quando a depreciação b2 consumia o lucro estatal — ver §7.3.

### 7.1 Commits

| commit | conteúdo |
| --- | --- |
| `cbf9a0db` | flag industrial, EMA por planta, gatilho com gate de insumo e fila/orçamento |
| `0a38c289` | depreciação/manutenção, saída turnos→hibernação→fechamento e rota D-083 |
| `646fb123` | save aditivo por prédio + marcador; load antigo semeia do estado atual |
| `9955e7de` | `test_investment_industry.cpp` (EMA, gatilho, funding, depreciação, D-083, bordas, OFF e t16) |
| `49bf4690` | chave `industry_expansion` gravada só quando verdadeira (pin OFF) |
| `870b5663` | fix de conservação do leilão + teste C++ de reprodução |
| `fc8e3da4` | fix da distribuição (fatia privada em [0,1]) + teste C++ do drift |

### 7.2 Fix do leilão (necessário, mas não era a causa)

`crisis::auction` chamava `auction_building(..., nullptr, ...)` e descartava o
`bank_money_delta`. Quando o vendedor tinha dívida, o produto do leilão pagava
os credores com os depósitos do banco (dinheiro bancário fora do
`money_total`); o delta não entrava em `bank_money_today`, e o invariante do
dia acusava dinheiro não conservado. O caller industrial do fechamento b2 roda
fora do `crisis::phase`, então precisava somar o delta como os outros callers.

- A assinatura de `crisis::auction` aceita `double* bank_money_delta` opcional
  (default `nullptr`, preserva a API de debug `crisis_auction`), e
  `industry_investment.cpp` soma o delta em `bank_money_today`.
- `test_investment_industry.cpp` reproduz o fechamento com leilão + claim
  quitado e fecha a conservação global. Prova negativa: sem o acúmulo, o teste
  falha por exatamente o valor do claim (1.000, não 5.053,83).
- **O fix é correto e necessário, mas não era o causador do abort do ON 90 d
  herdado**: o run tem `crisis.auctions=0` e `power_auctions=0` (nenhum leilão
  no mundo) e o drift de 5.053,83 continua idêntico. O t3 levantou a hipótese
  do leilão; ela não se sustenta para este cenário.

### 7.3 Fix da distribuição (causa do drift do dia 90)

O drift não vinha da manutenção nem do leilão. `industry_depreciation_due`
(a depreciação NÃO monetária do b2) entra em
`positive_total = max(0, private_profit) + max(0, state_profit) −
depreciação`. Quando a depreciação consome o lucro estatal inteiro e ainda
encosta no privado, `positive_total < private_profit`; a fatia privada
`max(0, private_profit) / positive_total` passava de 1 e
`state_distribution = distributable − modeled` ficava **negativa**. O crédito
de `capital_income_next` (modeled) excedia o débito de `firm_pay`, e a parcela
negativa jogava `government_budget` abaixo de zero — onde o `max(0, ...)` do
reconcile não a vê. Resultado: dinheiro criado.

No dia 90 do gate ON havia exatamente dois ofensores:

| cidade | `state_distribution` | settled no accounting |
| --- | --- | --- |
| CHN-HAR | −7.448,18 | +4.340,466925 |
| CHN-WEI | −7.713,14 | +3.165,436432 |
| **soma** | | **+7.505,903356** |

A sonda por fase inline (`OGS_BANK_TRACE`, medida temporária) mostrava o
salto do `settled` (dinheiro − pendência de contadores) entre `trade`
(≈0) e `accounting` (+7.505,903356); o fiscal reduzia parte e o invariante
do dia acusava o resíduo de **5.053,831216**.

- **Fix:** `private_share` limitada a [0,1] (`sim_core.cpp`). A parcela
  estatal nunca fica negativa e o crédito nunca excede o débito.
- **Prova negativa:** `test_investment_industry.cpp`, caso "depreciacao
  industrial nao cria dinheiro na distribuicao" (lucro privado 1.000,
  depreciação 500). Sem o fix: `government_budget = −500` e `money_total
  +500`; com o fix: 0 e 0. A suíte completa (375 casos) fica verde.
- O fix do leilão (§7.2) continua necessário e independente.

### 7.4 Gates (sob o lock `G:/opengs_tmp/opengs_godot_test.lock`)

| braço | comando | resultado |
| --- | --- | --- |
| OFF 10 d | `c1 --days=10 --r5-diag` | `trajectory=d5365133…` **byte-igual ao pin**; drift −0,003502; comida v2 0/179; 0 violações |
| ON 90 d b+c+d+invest+industry | probe `fb2_diag_run.gd`, `--days=90`, env `OGS_C1_INVESTMENT_ENDOGENOUS=1`/`OGS_C1_INVESTMENT_INDUSTRY=1` | **verde**: `final_day=90`, `stalled_days=0`, 0 violações, `drift=−0,002447`; `trajectory=c2097284…`; comida v2 26/179 |
| controle ON 90 d sem indústria | mesmo probe, `OGS_C1_INVESTMENT_INDUSTRY=0` | **verde** na medição anterior: `trajectory=06580bd0…`, drift −0,002602. O clamp é identidade quando `industry_depreciation_due=0` (só existe com a indústria b2 ligada) |
| RT ON 31 d | `economy_save_load_roundtrip_test.gd --days=31 --save-at=30` | **bit-exato** (0 diffs): `save=05026b40…`, `status=1a41ebf7…`, 44,64 MB; bloco `investment_industry` 174.025 bytes / 861 plantas |
| ON 365 d | probe `fb2_diag_run.gd`, `--days=365` | ver §7.6 |

O drift do dia 90 não era manutenção nem leilão: era a distribuição com
`private_share > 1` (§7.3). Desligar a manutenção reduzia o drift porque
mudava a liquidez que disparava a distribuição negativa, não porque a
manutenção fosse o vazamento.

### 7.5 Caracterização medida no ON 90 d (dia 90 fechado)

- **Nascimentos/capacidade industrial nova (amostra de 5 nações do probe):**
  CHN 8 nascimentos, +57,13 t/dia de capacidade; USA/BRA/NGA/SGP 0. O total
  fica pouco acima dos **47,1 t/dia** do canal antigo no diagnóstico §1.1, mas
  concentrado só na CHN: o b2 ainda não escalou em 90 d.
- **D-083 / D-126:** `mothballs=34`, `reopens=0`, `auctions=0`,
  `auctions_unsold=0`, `layoffs=23`, `jobs_cut=195,09`,
  `liquidations=0`. O contador de hibernação é compartilhado com o C6; o
  probe não publica a fatia `hibernated_by_b2`.
- **Emprego industrial (5 nações):** USA 17.827,94; CHN 209.265,32;
  BRA 15.304,15; NGA 44,06; SGP 57,80 (≈242,5 mil no recorte).
- **ILO:** `unemployment_ilo=18,885%`; `unemployment_rate=46,211%`;
  `underemployment_share_labor_force=1,912%`.
- **Comida v2:** 26/179 nações abaixo de 0,975; mediana 1,0000; média 0,9488.
- **Crédito/IA (C3/D-131):** 78 investimentos (49 privados + 29 de grupo);
  empréstimos 96,59 M; 120 renegociações; multa 35.295,56; rescisão
  234.102,76.
- **Dinheiro:** `money_end=6.538.873.440,10`;
  `bank_money_delta_total=13.038.691,05`.
- **Save:** 44,64 MB no dia 31; 861 plantas; bloco industrial 174.025 bytes.

### 7.6 365 d (desanexado, fechado)

- **Gate:** `final_day=365`, `stalled=0`, 0 violações, `drift=+0,006053`
  (máximo diário +0,006220); `trajectory=84bd0f8c…`. Sem aborto.
- **Indústria (amostra de 5 nações):** 96 nascimentos (CHN 80, +2.017,83 t/dia
  de capacidade; USA 12, +198,96; BRA 4, +59,99; NGA/SGP 0). A CHN termina com
  27.730 t/dia e 207.902 vagas industriais; a capacidade cresce devagar, mas
  agora de forma contínua.
- **D-126 / D-083:** `mothballs=66`, `reopens=0`, `auctions=0`,
  `auctions_unsold=0`, `layoffs=29`, `jobs_cut=214,80`, `liquidations=0`,
  `renegotiations=296`, rescisão 257.758,17.
- **ILO:** `unemployment_ilo=5,463%`; `unemployment_rate=55,574%`;
  `underemployment_share_labor_force=2,284%`.
- **Comida v2:** 53/179 nações abaixo de 0,975; mediana 1,0000; média 0,8813
  (pior PNG 0,0802). No patamar do 365 d do R6b ICP (54/179).
- **Dinheiro:** `money_end=6.594.584.790,70`;
  `bank_money_delta_total=62.936.738,44`.
- **IA/crédito:** 272 investimentos (216 privados + 56 de grupo); 16.389
  empréstimos; 125 calotes; baixas 6.148.732,73.

Artefatos: `G:/opengs_tmp/r6/fb2_on90_final.json` e `.log`,
`fb2_off10_final.json` e `.log`, `fb2_rt_on31_final.log`,
`fb2_on365.json` e `.log`; reprodução do drift sem o fix em
`fb2_trace_nofix.log`/`.json`.
