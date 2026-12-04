# Fase B — investimento endógeno (leva 1: DESENHO)

> **Status:** desenho aprovado; **leva b1 IMPLEMENTADA atrás da flag**
> (`rework.investment_endogenous`, default `false`) em 03/12/2026 — ver §8.
> Núcleo/teste/save: `9d110ea2`/`24f24b6b`/`b4864913`; correção dos dois testes
> (EMA pura e shrink) + harness: `0bbbb2c3`. Sem flip nesta leva.
> Base: `rework/r6-trabalho` @ `06199c22` (R6a ON; R6b/c/d OFF; IA e bancos ON).

## 0. Resumo executivo

1. **O capital já tem um circuito curto, mas ele está estrangulado por gates de
   entrada e pelo solo comercial, não por dinheiro.** Hoje negócios de serviço
   nascem em `services_open_close` (`gdextension/src/sim/services.cpp:902`)
   quando há `unmet`, margem esperada ≥ 8%, caixa/poupança e **zona comercial
   livre** (`service_open` → `zone_has_room`, `services.cpp:200`). Existem dois
   tetos declarados — **4 negócios por setor/cidade**
   (`kServiceMaxPerSector = 4`, `sim_types.h:175`) e **5 aberturas por dia**
   (`kServiceOpensPerDay = 5`) —, mas o run de 90 d mostra que **eles não são a
   restrição agregada**: 269 nascimentos nos EUA em 33 cidades = **8,2/cidade
   em 90 d**, contra um potencial de 450 (5/dia × 90). A restrição ativa é o
   trio (i) `unmet ≥ 0,5 × min_capacity`, (ii) margem esperada ≥ 8% por
   cidade×setor e (iii) `affordable`/solo comercial; `service_open` devolve
   `false` em silêncio e só sinaliza demanda de zona. Plantas industriais
   nascem pelo investidor da IA (`ai_private.cpp`, `ai_group.cpp`) com caixa +
   crédito e previsão de caixa; são poucas (74 no mundo em 90 d).
2. **O envelope não está parado por falta de lucro.** No run de 90 d, a margem
   contábil dos negócios de serviço foi **15,8% (USA), 28,5% (CHN), 35,5%
   (BRA), 36,6% (NGA), 12,5% (SGP)** — acima do limiar de 8%. O capital
   aportado em aberturas foi **US$ 129 mil (USA), 1,21 M (CHN), 913 mil (BRA),
   192 mil (NGA), 27 mil (SGP)** em 90 d. A poupança das famílias terminou em
   **US$ 381,8 M / 1.065,2 M / 286,3 M / 159,5 M / 17,2 M** e o caixa de firmas
   acima do capital de giro em **3,6 M / 98,2 M / 0 / 0 / 0**. O estoque de
   envelope é **centenas de anos** do capex mensal atual; o que falta é projeto
   elegível (gate + solo), não caixa.
3. **Nada deprecia hoje.** Capacidade de planta e `capital_left` de serviço não
   decaem: só mudam por expansão, estágio de mina (D-086), crise (D-126) ou
   fechamento por prejuízo (`kLossDaysBeforeClose = 60`,
   `kServiceLossDays = 60`). Não há manutenção econômica nem baixa contábil de
   capital. A "morte" de planta é só falência/crise; o run mediu **399
   liquidações, 650 hibernações, 330 reaberturas e 2.667 falências de serviço**
   em 90 d.
4. **O circuito fecha, mas não amplifica 60–70×.** Com margem, retenção e
   entrada livre, a capacidade formal de serviço cresce até a margem cair ao
   limiar; com a elasticidade de preço declarada (0,35) e a banda [0,70; 1,40],
   isso significa **+15% (SGP) a +129% (NGA)** de capacidade, não 70×. O laço
   renda→demanda→renda acrescenta só **m ≈ 1,1–1,2** no canal doméstico medido
   (D1 = 18,6% da receita nos EUA) e no máximo **2,1–3,9** se 100% da renda
   voltasse ao setor. O equilíbrio do circuito isolado é, no centro,
   **~1,3–2,5× o emprego formal de negócios** (USA ~67 mil vagas; teto
   generoso 4,6× = 211 mil), não os 56,2 M de 87% da força.
5. **Conclusão honesta:** investimento endógeno é a **alavanca de transmissão**
   (converte lucro em capacidade e remove o gargalo de entrada/legado), mas o **nível** do
   equilíbrio é definido pela demanda externa (B2B, governo, exportação) e pelo
   dado de D1/ICP; sem essas alavancas, o circuito sozinho não chega a 87%. O
   teste decisivo do jogo é o **assert salário ≤ receita + caixa** (ressalva QA
   t16): os livros das empresas formais pagam salário médio de 0,175 XGS/dia
   (USA), enquanto o salário publicado do legado é 2,686 XGS/dia — 15× de
   diferença. Sem reconciliar essa contabilidade, qualquer calibração do
   circuito é arbitrária.

## 1. Diagnóstico do investimento atual

### 1.1 Como plantas e negócios nascem hoje (código exato)

**Serviços — `services_open_close`** (`sim/services.cpp:902`, 2ª passada
serial, cidade→setor):

- Gatilho: `market.unmet >= min_capacity * 0,5` e
  `margin >= kServiceEntryMargin` (8%) e `affordable >= min_capacity`.
- `finance_base = max(0, service_liquidity()) + savings_surplus`
  (`services.cpp:941`), onde `savings_surplus = pop.savings − food_reserve`
  (`services.cpp:185`); a poupança que paga comida é intocável (F3/Q-004).
- `capacity = max(min_capacity, min(unmet × 1,25, affordable))`;
  `capital = capacity × capital_per_unit`; `service_open` debita o caixa do
  setor e/ou a poupança e registra `capital_left`.
- Teto: **`kServiceMaxPerSector = 4`** negócios ativos por setor/cidade
  (`sim_types.h:175`); **`kServiceOpensPerDay = 5`** aberturas por cidade/dia
  (`sim_types.h:176`). Atingido o teto, só abre quando outro fecha.
- `service_close` (`services.cpp:253`) devolve à POP no máximo o aporte dela
  (`business.capital`) e o resto fica no setor; não há baixa contábil.

**Indústria/agro — investidor da IA** (`sim/ai/ai_private.cpp:465` +
`sim/ai/ai_group.cpp` + `sim/ai_brain.cpp`):

- `plan_city` só investe se `firm_cash × kCapitalShare(0,35) ≥
  kCapitalPerCapacity(2.000) × kMinCapacity(2)`; busca lacuna (`shortage`),
  folga alimentar, cadeia de insumo, exposição/anti-manada e previsão mensal
  de caixa (gates a–e, `forecast_monthly`).
- Financiamento: caixa da firma/grupo + `credit_approved` =
  `crisis::city_credit_limit × public_credit_factor` (C3/C4). O crédito
  bancário é M1: `bank->deposits += granted` no desembolso
  (`bank.cpp:719` `lend_city`), contabilizado em `bank_money_delta_total` e
  coberto pela dívida do tomador; não é patrimônio grátis.
- Obra física: `action_invest` (`actions.cpp:50`) reserva o capital no início
  (`project.reserved`), paga conforme a obra avança e credita o setor de
  construção (`construction_revenue_pending`); a capacidade entra ao concluir
  (`tick_construction`, rampa de 90 d, `kRampStart = 0,25`).
- Resultado medido: 90 d com o default do jogo = **74 investimentos** (50
  privados, 24 de grupo), **884 tentativas** de previsão; os gates de caixa
  rejeitaram a maioria e a anti-manada limita 3 plantas/30 d por bem.

### 1.2 Onde o lucro retido e a poupança ficam parados

- **Fluxo de lucro:** `phase_accounting` (`sim_core.cpp:1362`) distribui lucro
  positivo com `kCapitalDistribution = 1,0`; a firma só retém o necessário para
  o capital de giro (`firm_target = 0,10 × pop`; serviço:
  `8 dias × (folha + insumo)`, `kServiceCashBufferDays = 8`). O resto vira
  renda de capital das famílias.
- **Poupança:** `pop.savings` e `pop.stratum_savings` só têm três saídas no
  modelo: abrir negócio de serviço (`service_open`), virar capital de banco
  (seed C3/C4) ou financiar consumo. Não há canal de investimento produtivo
  das famílias. Por isso ela acumula.
- **Medido em 90 d (default):**

| nação | poupança famílias (fim) | caixa firmas ocioso¹ (fim) | caixa serviço ocioso¹ (fim) | capex de abertura 90 d | lucro serviço 90 d |
|---|---:|---:|---:|---:|---:|
| USA | 381,8 M | 3,59 M | 0,41 M | 0,129 M | 0,157 M |
| CHN | 1.065,2 M | 98,16 M | 0,11 M | 1,214 M | 0,887 M |
| BRA | 286,3 M | 0 | 2,91 M | 0,913 M | 0,349 M |
| NGA | 159,5 M | 0 | 6,99 M | 0,192 M | 0,132 M |
| SGP | 17,2 M | 0 | 0 | 0,027 M | 0,005 M |

¹ "ocioso" = acima do capital de giro declarado (0,10 × pop para firmas;
8 dias de folha+insumo para serviço).

- **Fluxo vs estoque:** o capex de abertura por mês é 82% do lucro mensal nos
  EUA, 137% na CHN, 262% no BRA, 145% na NGA e 536% em SGP — ou seja, o fluxo
  de lucro **é** reinvestido (e mais um pouco, puxando poupança). O que sobra é
  o **estoque**: poupança + ociosidade equivale a **~746 anos** de capex
  mensal nos EUA e **~240 anos** na CHN. O gargalo não é o envelope; é o
  número/tamanho de projetos elegíveis — hoje limitado pelo teto de 4/setor.
- **Por setor** o lucro acumulado em 90 d está no artefato
  `G:/opengs_tmp/r6/fb_diag.json` (`nations.<tag>.sectors.<setor>.profit_90d`);
  os setores que mais acumulam são frete (USA 39,3 mil), manutenção (USA 65,0
  mil; CHN 197,2 mil; BRA 36,3 mil), finanças (CHN 48,3 mil) e TI (CHN 104,6
  mil; BRA 69,7 mil).
- **Atenção:** `maintenance_repair` tem participação do trabalho de 9–15% e
  margem de 60–90% — um artefato de salário por vaga baixo. Um gatilho só por
  margem investiria demais ali; ver borda (j) e decisão D-FB-08.

### 1.3 O que deprecia hoje

**Nada de capital produtivo.** As únicas depreciações existentes no núcleo são:

- **moradia urbana:** `kUrbanDepreciationPerYear = 1%/ano` (`housing.cpp:109`);
- **estágio de mina (D-086):** a reserva do estágio decai e o poço pede
  aprofundamento — é depleção de recurso, não depreciação de capital;
- **frota** (`freight.cpp`): desgaste operacional embutido no custo, não baixa
  de capital.

Plantas (`Building.capacity`), negócios de serviço (`ServiceBusiness.capacity`,
`capital_left`) e o estoque de capital não têm taxa de depreciação, nem
manutenção recorrente, nem idade. Uma planta de 30 anos vale o mesmo que uma
nova, desde que pague a folha. Isso enviesa o investimento: o retorno nunca
compete com a depreciação e o capital antigo nunca sai por obsolescência.

### 1.4 Como plantas e negócios morrem

- **Serviço:** prejuízo por `kServiceLossDays = 60` dias consecutivos →
  `service_close` (`services.cpp:977`). Em 90 d: **2.667 falências** no mundo.
- **Planta industrial:** sem crise, `loss_days ≥ 60` e não estratégica →
  `bankrupt` (`sim_core.cpp:1495`). Com crise (default), a D-126 manda para
  hibernação → leilão → liquidação (`crisis.cpp`), com `pending_layoffs`.
  Em 90 d: **399 liquidações, 650 hibernações, 330 reaberturas, 438 demissões**.
- **Banco:** C6/resolução (fora do escopo desta leva).
- **Não existe saída "normal"** para planta lucrativa mas obsoleta, nem
  encolhimento gradual: ou paga tudo, ou entra na escada de prejuízo.

### 1.5 Run 90 d instrumentado (default do jogo)

- **Comando:** `tools/c1_world_ai_365.gd` (cópia instrumentada temporária em
  `G:/opengs_tmp/r6/fb_diag_run.gd`, sob o lock
  `G:/opengs_tmp/opengs_godot_test.lock`), `--days=90`, default do jogo
  (R6a ON; R6b/c/d OFF; IA/bancos ON).
- **Artefato:** `G:/opengs_tmp/r6/fb_diag.json` (pequeno, só o bloco `fb_diag`
  + metadados); o run completo fica em `fb_diag_full.json`.
- **Saúde do run:** 90 d, 0 `bankruptcies` no contador legado (a saída de
  planta foi pela D-126: 399 liquidações, 650 hibernações, 330 reaberturas),
  0 violações, 0 travados, drift de dinheiro **0,000793** (0,0793%), comida v2
  **27/179** abaixo de 0,975, mediana 1,0000, `trajectory=f6feb1ef…`.
- **Tabela por nação (90 d):**

| nação | cidades | emprego formal de negócios (fim) | emprego de mercado² (fim) | lucro serviço | receita serviço | margem | trabalho/receita | nascim. | mortes | capital de abertura | plantas novas | capacidade nova |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| USA | 33 | 45.747 | 61.815.027 | 156.982 | 993.498 | 15,8% | 72,6% | 269 | 140 | 129.253 | 2 | 35.317 |
| CHN | 37 | 472.027 | 168.253.997 | 887.370 | 3.111.720 | 28,5% | 61,6% | 951 | 6 | 1.214.200 | 11 | 326.623 |
| BRA | 25 | 357.475 | 38.967.240 | 348.577 | 981.481 | 35,5% | 55,7% | 600 | 2 | 913.453 | 1 | 32.022 |
| NGA | 13 | 67.970 | 19.068.613 | 132.381 | 361.945 | 36,6% | 52,8% | 122 | 26 | 192.200 | 0 | 27.396 |
| SGP | 1 | 10.565 | 3.126.602 | 5.024 | 40.302 | 12,5% | 74,3% | 22 | 3 | 26.945 | 0 | 187 |

² `market.jobs` inclui o **legado** do serviço (o absorvedor residual), não só
negócio formal; a coluna "emprego formal de negócios" soma
`get_services_detail().businesses[].jobs` e é a base real do circuito.
Números em XGS (dinheiro do modelo) e pessoas.

- **Nascimentos/mortes por setor:** o detalhe está em
  `fb_diag.json → nations.<tag>.sectors.<setor>` (`births`, `deaths`,
  `formal_jobs_end`, `margin_ema30_end`, `unmet_share_60_90`). Exemplos USA:
  frete 28/9, TI 39/24, finanças 29/16, limpeza 26/5; CHN: frete 62/0, TI
  100/0, finanças 100/0, profissional 105/0. O churn alto dos EUA é
  substituição no teto, não crescimento.
- **O teto não é o gargalo agregado:** ao fim de 90 d, os EUA têm 591
  negócios / 33 cidades = **17,9 negócios por cidade em 20 setores** (média
  < 1 por setor/cidade); o BRA tem 985/25 = 39,4. O teto de 4/setor só morde
  onde um setor chega a 4 ativos na mesma cidade — o run não mostra esse
  padrão em escala. Os 269 nascimentos/140 mortes dos EUA são churn de
  substituição, não saturação do teto.

### 1.6 Leitura do diagnóstico

1. **A restrição ativa é o gate de entrada + solo comercial, não o caixa e
   provavelmente não o teto de 4.** Com margem de 15–37% e `unmet` de 14–93%
   em setores-chave, o run produz só **8,2 nascimentos por cidade em 90 d**
   (269/33), contra 450 possíveis (5/dia × 90) e 80 possíveis pelo teto
   (4 × 20 setores). O envelope (poupança + caixa ocioso) é 2–3 ordens de
   grandeza maior que o capex executado. Logo, o desenho precisa primeiro
   **instrumentar os motivos de rejeição** — `unmet`, margem, `affordable`,
   solo comercial, teto diário, teto por setor —; o capex endógeno só cresce
   se esses gates (e a zona comercial) liberarem.
2. **O legado é o absorvedor.** O emprego formal de negócios é 0,07% da força
   nos EUA (45,7 mil) contra 61,8 M publicados no mercado de serviço (legado +
   residual). Sem retirar o legado, qualquer crescimento formal é invisível no
   ILO.
3. **Sem depreciação, o capital não envelhece e o investimento não tem
   concorrência.** A planta antiga nunca sai; a nova só entra por lacuna de
   demanda. O ciclo de capital não fecha: falta a saída por desgaste.
4. **A contabilidade de salário não reconcilia.** O negócio formal paga
   0,175 XGS/vaga/dia (USA) e tem receita 0,241; o salário publicado do legado
   é 2,686. A diferença de 15× é a ressalva do QA t16 e precisa de assert
   próprio antes de calibrar o circuito.

## 2. Proposta da fase (b)

### (a) Margem persistente = EMA por setor × cidade

- **Estado:** `margin_ema[city][sector]` (double), `margin_obs[city][sector]`
  (dias válidos), `margin_last_day[city][sector]`.
- **Entrada diária:** `π_t = (revenue_t − wages_t − input_cost_t −
  service_cost_t) / max(revenue_t, ε)`, calculada do livro do negócio
  (`get_services_detail`) ou, quando o setor não tem negócio formal, do
  mercado (`market.revenue − market.input_cost − payroll`); se
  `revenue_t ≤ ε` ou não finito, **não atualiza** (mantém o último válido).
- **EMA:** `m_{t+1} = m_t + α (π_t − m_t)`, **α = 1/30** (janela de 30 dias,
  mesma cadência do `services_demand`/R6b). Só conta como observação depois de
  **30 dias válidos** (`margin_obs ≥ 30`); antes disso o setor não investe
  (sem prior inventado).
- **Persistência:** o gatilho usa `m_t`, nunca o lucro de um dia. A decisão de
  capex roda **mensalmente** (cadência A6), no fechamento do mês.
- **Por cidade × setor**, não por nação: o capital é local; a margem de uma
  cidade não financia outra. (Agregação nacional só para status.)
- **Custo:** 849 cidades × 20 setores × 3 doubles ≈ **400 KB** em memória;
  atualização diária O(cidades × setores) ≈ 17 mil operações, desprezível.

### (b) Capex por margem + demanda insatisfeita

- **Elegibilidade (as três juntas):**
  1. `margin_ema ≥ kServiceEntryMargin` (8%) — reusa a constante declarada;
  2. `unmet_share = unmet / max(demand, ε) ≥ 0,10` (10%, declarado; não é
     dado observado, é limiar de balanceamento);
  3. `margin_obs ≥ 30` e `revenue_t > 0` e todos os termos finitos.
- **Contadores de gate (diagnóstico obrigatório):** antes de remover o teto de
  4/setor, publicar por cidade×setor o motivo da não-abertura:
  `unmet_low`, `margin_low`, `affordable_low`, `no_land`, `daily_cap`,
  `sector_cap`, `queue_full`. O run de 90 d mostra que `daily_cap` e
  `sector_cap` não são o gargalo agregado (8,2 nascimentos/cidade/90d), então
  o primeiro suspeito é `no_land`/`margin_low`/`affordable_low`; a fila de
  capex usa o mesmo contador para não repetir um projeto inviável todo mês.
- **Tamanho do projeto:**
  `capacity = clamp(unmet × 1,25, min_capacity, affordable)` — a mesma regra
  de hoje (`services.cpp:955`). O teto `kServiceMaxPerSector = 4` só é
  removido com a flag ON **depois** que os contadores mostrarem que ele é o
  gate ativo em algum setor/cidade; se `no_land` dominar, o gargalo é a zona
  comercial (W1/W2), não o teto.
- **Orçamento mensal (teto de projetos, não dinheiro novo):**
  `B_city = r × max(0, profit_month_city)` com `r = 0,50` (recomendado;
  D-FB-03). O projeto só entra se `capital ≤ B_city` **e** houver funding.
  Isso evita que uma margem alta abra 1.000 projetos num dia e transforma o
  lucro retido em um fluxo de capex estável.
- **Fila de projetos:** `capex_queue[city]` com no máximo `K = 8` projetos,
  cada um com `{sector, capacity, capital, created_day, ema_at_decision,
  funding_source, status, reject_reason}`. A fila é determinística: ordena por
  `(margin_ema − 8%) × unmet_share` desc, desempate por `sector id` e
  `city index`. Um projeto por setor/cidade por mês.
- **Construção:** usa o pipeline existente (`ConstructionProject`) para
  indústria; para serviço, usa `service_open` com a capacidade do projeto no
  fim do prazo (o serviço não tem canteiro; prazo declarado de 30 d para
  serviço, o mesmo `kConstructionFoodDays`? **decidir**: 30 d recomendado).
  Nada de sistema de obra novo.
- **Funding (ordem declarada, nenhum dinheiro novo):**
  1. **caixa do setor/firma** acima do capital de giro (já é equity; não move
     dinheiro);
  2. **poupança das famílias** acima da reserva alimentar robusta (F3/Q-004),
     movida `savings → service_cash` (conservada);
  3. **crédito bancário existente (C3/C4)** — só se `bank::capacity` e
     `bank_crisis::credit_factor` permitirem, com `loan_rate` e payback
     ≤ o limite do investidor; é M1 contra dívida, contabilizado em
     `bank_money_delta_total`, e a identidade `money_total` continua fechada.
- **Identidade de conservação:** `Δservice_cash + Δfirm_cash + Δsavings −
  Δbank_loans = 0` no ato do capex; o gasto vira receita do setor de
  construção (`construction_revenue_pending`) e o ativo (capacidade) é criado
  com o custo real. Nenhum caixa é destruído; nenhum ativo nasce sem custo.
- **Orçamento vs envelope:** o caixa retido que não vira projeto continua no
  setor (não é distribuído à força); ele é o funding dos meses seguintes. A
  poupança das famílias não é debitada sem projeto.

### (c) Depreciação

- **Taxa declarada por tipo (defaults de balanceamento, não dado observado):**
  - equipamento/indústria: **δ = 4%/ano** (vida ~25 anos);
  - estrutura/planta: **δ = 2%/ano** (vida ~50 anos);
  - serviço (capital de giro + equipamento leve): **δ = 4%/ano**;
  - infraestrutura regional (B5): **δ = 2%/ano** — já tem manutenção; manter
    fora do bloco de plantas para não duplicar.
- **Dinâmica mensal:** `capacity_{t+1} = capacity_t × (1 − δ/12)` e
  `capital_left_{t+1} = capital_left_t × (1 − δ/12)`; a capacidade nunca cai
  abaixo de `min_capacity` (piso declarado); abaixo dele, o ativo entra na
  regra de saída.
- **Manutenção custa:** `M = δ × replacement_cost × m_share`, com
  `m_share = 0,50` (metade da depreciação é manutenção paga; a outra metade é
  baixa contábil). `M` é pago do caixa operacional; se o caixa não cobre, a
  capacidade decai `δ × 2` no mês e a planta acumula `loss_days`
  (transparência: não é dinheiro criado, é perda de ativo).
- **Contabilidade:** a depreciação é custo (reduz `profit` e o dividendo),
  não transferência de caixa. O capex de reposição é a única saída de caixa.
  Isso fecha o ciclo: lucro → retenção → reposição/expansão → capacidade.
- **Não inventar dado:** as taxas são defaults declarados; o teste de
  sensibilidade roda 2%/4%/6% e a calibração futura escolhe a taxa que
  estabiliza o capital no horizonte de 10 anos, não um número de fonte.

### (d) Saída (encolhe e fecha)

- **Ordem declarada:**
  1. `margin_ema < −5%` por **6 observações mensais consecutivas** (não por
     um dia ruim) → marca `shrinking = true`;
  2. encolhe **10% da capacidade por mês** (e `jobs` proporcionalmente), sem
     novas contratações; os trabalhadores liberados vão para
     `pending_layoffs` (D-126) ou para o matching do `labor_day`;
  3. se `capacity < min_capacity` ou `capital_left ≤ 0` → **fecha**:
     serviço `service_close` (devolve só o aporte da POP, como hoje); planta
     `bankrupt` + D-126 (hibernação/leilão/liquidação);
  4. dívida **não some**: segue a dívida do tomador; C6/C3 fazem provisão,
     renegociação ou baixa com perda do banco (nada de "apagar dívida
     mágica"); o credor tem prioridade sobre o ativo no leilão.
- **Interação com C6:** a saída da fase b só decide *quando* encolher/fechar;
  o *como* (provisão, leilão, recuperação) continua no C6. Nenhum caminho
  novo de dinheiro.
- **Por que 6 meses:** alinhar com a cadência mensal do capex e evitar
  fechamento por sazonalidade (a D-099 já trata entressafra; a fase b não
  pode reintroduzir o churn sazonal).

### (e) O circuito fechado e onde ele equilibra

**O laço.** Seja `E` o emprego formal de negócios, `s_L = folha/receita`
(participação do trabalho), `c_D = gasto doméstico em serviço / renda do
trabalho` e `λ = s_L × c_D`. Cada vaga nova paga `w`, gera demanda
`c_D × w` e essa demanda sustenta `λ` vaga nova. O multiplicador do laço é:

```
m = 1 / (1 − λ)
```

**Valores medidos (90 d, livro dos negócios formais):**

| nação | `s_L` | margem | `c_D` medido (R6d) | `m` central | `m` teto (`c_D=1`) |
|---|---:|---:|---:|---:|---:|
| USA | 0,726 | 15,8% | 0,186 | **1,156** | 3,65 |
| CHN | 0,616 | 28,5% | sem medida | 1,11 (proxy 0,18) | 2,60 |
| BRA | 0,557 | 35,5% | sem medida | 1,11 (proxy 0,18) | 2,26 |
| NGA | 0,528 | 36,6% | sem medida | 1,11 (proxy 0,18) | 2,12 |
| SGP | 0,743 | 12,5% | 0,183 | **1,157** | 3,89 |

`c_D` só está medido para USA/SGP (18,6%/18,3%, R6d §3.2); para as demais,
o `c_D = 0,18` central é proxy declarada (a mesma ordem de grandeza do D1
medido) e o limite `c_D = 1` é a hipótese mais generosa — sensibilidade, não
observação. O teto `c_D = 1` significa que 100% da renda do trabalho volta
para o setor, o que é impossível na prática (comida, moradia, bens duráveis).

**A entrada livre também tem teto.** Com a elasticidade de preço declarada
(0,35) e a banda [0,70; 1,40], adicionar capacidade `g` reduz o preço em
`(1+g)^-0,35`; a margem cai aproximadamente
`Δm ≈ −(1−m) × 0,35 × g`. A entrada para quando `m = 8%`:

```
g* = (m0 − 0,08) / (0,35 × (1 − m0))
```

| nação | margem m0 | `g*` (capacidade extra até 8%) | capacidade formal × (1+g*) |
|---|---:|---:|---:|
| USA | 15,8% | +26,5% | 1,27× |
| CHN | 28,5% | +82% | 1,82× |
| BRA | 35,5% | +122% | 2,22× |
| NGA | 36,6% | +129% | 2,29× |
| SGP | 12,5% | +14,7% | 1,15× |

**Caveat:** `g*` é o teto da **entrada livre**. Se o gate de entrada ou o solo
comercial bloquear antes (o run de 90 d sugere que bloqueia), o crescimento
observado é menor que `g*`; por isso a leva 2 começa instrumentando os gates
(D-FB-16) e tratando a zona comercial (W1/W2) antes de remover o teto.

**Equilíbrio do circuito isolado:** `E* ≈ E0 × (1+g*) × m`. A coluna
"central" usa o `c_D` medido (USA/SGP) ou a proxy declarada 0,18; a coluna
"teto" usa `c_D = 1` (100% da renda volta ao setor, impossível na prática).

| nação | E0 (formal, fim) | E* central | E* teto (`c_D=1`) |
|---|---:|---:|---:|
| USA | 45.747 | **67 mil** (1,46×) | 211 mil (4,6×) |
| CHN | 472.027 | **0,97 M** (2,05×) | 2,23 M (4,7×) |
| BRA | 357.475 | **0,88 M** (2,46×) | 1,79 M (5,0×) |
| NGA | 67.970 | **0,17 M** (2,52×) | 0,33 M (4,9×) |
| SGP | 10.565 | **14 mil** (1,33×) | 47 mil (4,5×) |

**O que isso significa para os 87%/59–73×.** O gap do R6d é de *demanda*
(91,6–106,8 M XGS/dia nos EUA; 70–82× a receita atual), não de capex. O capex
por vaga é ~2,67 XGS (`capital_per_unit / jobs_per_unit` em `services.json`:
12/4,5 = 2,67 no varejo, 48/18 = 2,67 na saúde, 240/90 = 2,67 na construção).
Para 56,2 M vagas nos EUA, o capex one-time é ~**150 M XGS** — ~0,3× a receita
anual de serviço (R6d: 1,3 M/dia × 365). O capital não é o gargalo: com o
lucro por vaga medido (0,038 XGS/dia), capex/vaga 2,67 e retenção de 50%, o
estoque cresce ~**0,7%/dia** de emprego (0,019/2,67), o que levaria ~2,7 anos
de 45,7 mil a 56,2 M *se a margem e a demanda se mantivessem*. Elas não se
mantêm: a entrada livre derruba a margem ao limiar após +15–129% de capacidade
e o laço renda→demanda só recupera `m` (1,1–3,9). A folha recorrente no alvo
é 56,2 M × 0,175 = **9,8 M/dia** e a receita 56,2 M × 0,241 = **13,5 M/dia**
(10,4× a receita total de serviço de 1,3 M/dia do R6d; o livro formal medido
é 11 mil/dia). Se a contabilidade canônica for a do R6d (1,63 XGS de receita
por vaga), a demanda necessária sobe para ~91,6 M/dia (70×). **As duas
leituras são honestas; a diferença é exatamente a reconciliação
salário×receita do assert t16.**

**Conclusão:** o circuito isolado não chega a 87%; ele equilibra, no centro,
em ~1,3–2,5× o emprego formal de negócios (teto generoso 4,5–5×), porque a
multiplicação renda→demanda é limitada por `s_L × c_D < 1` e a entrada livre
esgota a margem com +15% a +129% de capacidade. Para os 87%, o circuito é
**necessário** (sem ele, a capacidade não cresce e o teto de 4/setor
permanece), mas **não suficiente**: precisa de demanda externa (B2B, governo,
exportação), D1/ICP com dado real e, se a contabilidade do R6d for a
canônica, uma reforma de salário/produtividade. O valor da fase b é tornar o
capital endógeno, remover o teto e preparar o terreno para essas alavancas —
não prometer o fechamento do gap sozinho.

### (f) Interação com R6b, R6c, estratos e renda

- **R6b (`services_demand`):** a capacidade nova entra em `market.supply` e
  `market.businesses`; `V_posted` (vagas postadas) passa a refletir a oferta
  nova no mês seguinte, e a folha formal (`service_jobs_formal`) cresce. A
  regra de caixa D6 continua: vaga só é postada se o caixa do setor paga a
  folha; o capex não contorna isso.
- **R6c (`informality_endogenous`):** a formalização mensal deve ler a
  **vaga formal nova** (não só o driver de renda/educação/infra). A ordem:
  primeiro a vaga existe (fase b), depois o trabalhador informal se formaliza;
  `kFormalizationDemand` só é calibrado depois que a fase b estiver ON.
- **Estratos (B2/D-083):** o lucro retido sai do dividendo das famílias
  (dono do capital é o quintil mais alto); o capex paga construção e folha,
  que voltam como renda salarial aos estratos. O efeito distributivo tem de
  ser medido: retenção de 50% reduz o dividendo de curto prazo e aumenta a
  folha no médio prazo. A poupança usada é debitada por quintil
  (`charge_households`), preservando a soma.
- **Renda/maslow:** a folha nova aumenta o gasto Maslow; o circuito usa o
  gasto observado, não uma curva inventada. O `service_spend` do R6b é o
  canal doméstico do laço.
- **Legado (R6b D3):** a fase b **não financia** o legado. Decisão D-FB-11:
  congelar novas contratações de legado sob a flag e aposentar por separação
  (com o `pending_layoffs` da D-126), para o crescimento formal aparecer no
  ILO. Sem isso, o 365 d continua saturando em ~5,46% (R6d §3.1).

### (g) Flag

- `data/definitions/economy/rework.json` → `"investment_endogenous": false`
  (default compilado false), lido por `definitions_loader.cpp` e publicado em
  `get_rework_params`; harness aceita `--investment-endogenous=0/1` e
  `OGS_C1_INVESTMENT_ENDOGENOUS`.
- **OFF = byte-idêntico:** nenhum cálculo novo, nenhuma chave nova de status,
  nenhum bloco novo de save; nascimento/morte/depreciação atuais intactos
  (pins do R6c/R6d valem).
- **ON:** só então os blocos novos existem no save e no status.
- A flag é **configuração de fluxo** (como `basket_split`/`services_demand`),
  não estado de mundo; o save carrega o marcador do bloco, não a flag.

### (h) Estado no save (bloco aditivo + marcador)

Bloco por cidade, só com a flag ON:

```
investment: {
  on: true,
  margin_ema: [20 doubles],       # por setor (0 se sem observação)
  margin_obs: [20 ints],          # dias válidos
  capex_queue: [ {sector, capacity, capital, created_day,
                  ema_at_decision, funding_source, status} ],
  depreciation_acc: [20 doubles], # baixa acumulada
  capital_stock: [20 doubles],    # reposição/idade (opcional b2)
  shrinking: [20 bool]
}
```

- **Tamanho estimado:** 849 cidades × (20×8 + 20×4 + 8×~100 + 20×8 + 20×8 +
  20) ≈ **~1,1 MB em memória**; no JSON do save (chaves + vírgulas) ~
  **4–8 MB**, ~8–16% do save atual de 48,97 MB. Medir no round-trip; se
  passar de 10 MB, serializar arrays como `PackedFloat64Array`/base64 (mesmo
  padrão de outros blocos do save).
- **Marcador:** `investment.on = true` + `last_day`; load antigo (sem o
  bloco) semeia zero/`margin_obs=0` **sem reprojetar** (padrão R5a) e não
  investe até 30 observações. A versão do save continua **46**; o bloco é
  aditivo e só é escrito com a flag.
- **Round-trip:** `N = K + (N−K)` bit-exato com ON; OFF igual ao pin atual.

### (i) O que re-baselina

ON muda: oferta e preço de serviço, margem, emprego formal, folha, caixa
firme/serviço, distribuição de lucro, poupança, comida (via renda), ILO e
informalidade (via R6c), migração (via renda), investimento da IA (via
mercado), e o save/status. Portanto:

- **OFF:** todos os pins atuais (save, status, `trajectory_sha256`) ficam
  iguais; A0/S0/demo OFF byte-idênticos.
- **ON:** novo baseline a caracterizar em 10/90/365 d e **3650 d** (o
  equilíbrio do capital é de anos). Gates: comida, falências, drift, ILO,
  informalidade, emprego formal de negócios, margem média, capacidade e
  poupança.
- **Nenhum número de calibração nesta leva.** As taxas (4%/2%, retenção 50%,
  EMA 30 d, gatilho 8%/10%, saída −5%/6 m) são defaults declarados; a
  calibração escolhe a combinação que estabiliza o capital em 10 anos, não a
  que "fecha" um gate.

### (j) Bordas

1. **Cidade sem banco:** funding = caixa retido + poupança acima da reserva;
   sem nenhum, o projeto fica na fila e tenta de novo no mês seguinte. Não
   cria banco nem crédito.
2. **Margem NaN/inf/receita ≤ 0:** não atualiza a EMA; mantém o último valor
   válido. Sem 30 observações válidas, não investe. Assert de finitude no
   tick (o invariante já reverte o dia se o caixa/estoque corromper).
3. **Setor novo (sem histórico):** espera 30 dias válidos; nenhum prior
   inventado (nem 8%, nem 0%). Se o setor nunca tiver receita, fica
   `no_data` e não investe.
4. **Margem absurda por salário baixo (`maintenance_repair` 60–90%):** exigir
   `s_L ∈ [0,20; 0,95]` para elegibilidade; fora da banda, o setor é
   `no_data` e não recebe capex até o dado/custo ser corrigido. Sem isso, o
   circuito investe 10× ali.
5. **Guerra/destruição de planta (gancho militar futuro):** API
   `destroy_capacity(city, sector, share)` marca impairment, reduz capacidade
   e gera `pending_layoffs`; a dívida permanece com o tomador e o C6 resolve.
   Nenhum dinheiro é criado; a reconstrução é capex normal.
6. **SGP (liquidez zerada):** em 90 d o caixa de firma caiu a 30 e o de
   serviço a 0; a fase b não pode drenar a reserva de comida (regra F3) nem
   abrir projeto sem funding. O projeto espera; o banco C3/C4 pode financiar
   se tiver capacidade. Medir SGP como caso de borda.
7. **Grupo estrangeiro:** capex do caixa do grupo, dividendo/repatriação
   contabilizados; sem dupla contagem com a firma local.
8. **Multi-cidade:** EMA e fila são por cidade; um projeto de uma cidade não
   consome o envelope de outra. Agregação nacional só para status.
9. **Serviço com preço zero / `min_capacity` zero:** pula o setor (divisão
   segura) e publica `no_data`; não abre.
10. **Legado:** não entra na base do circuito; congelado/aposentado pela
    decisão D-FB-11. Se o dono optar por reclassificar como informal, o ILO
    muda por desenho (não por investimento).

### (k) Decisões numeradas (com recomendação)

| id | decisão | opções | recomendação |
|---|---|---|---|
| D-FB-01 | Janela da EMA | 30 / 60 / 90 d | **30 d** (alinha ao R6b; reage em ~1 mês) |
| D-FB-02 | Fonte da margem | livro do negócio / mercado / híbrido | **livro do negócio; mercado só sem negócio formal** |
| D-FB-03 | Retenção do lucro | 30% / 50% / 100% | **50%** (investe e ainda distribui) |
| D-FB-04 | Gatilho | margem só / margem + `unmet` | **margem ≥ 8% e `unmet` ≥ 10%** |
| D-FB-05 | Tamanho do projeto | `min_capacity` / `unmet×1,25` / budget | **`clamp(unmet×1,25, min_capacity, affordable)`** |
| D-FB-06 | Ordem de funding | caixa → poupança → crédito | **caixa retido → poupança acima da comida → crédito C3/C4** |
| D-FB-07 | Depreciação | 2% / 4% / 6% ao ano | **4% equipamento/serviço, 2% estrutura** |
| D-FB-08 | Sanidade de `s_L` | sem banda / [0,20;0,95] | **[0,20; 0,95]** (evita `maintenance_repair`) |
| D-FB-09 | Saída | 3 / 6 / 12 meses | **−5% por 6 meses → encolhe 10%/mês → fecha < `min_capacity`** |
| D-FB-10 | Teto de negócios | manter 4 / subir / remover | **manter 4 até os contadores; remover só se `sector_cap` dominar; se `no_land` dominar, tratar a zona comercial (W1/W2)** |
| D-FB-11 | Escopo da leva b1 | serviço / serviço+indústria | **serviço primeiro; indústria em b2** (obra/rampa já existem) |
| D-FB-12 | Legado | financiar / congelar+aposentar / reclassificar | **congelar + aposentar por separação** |
| D-FB-13 | Assert t16 | opcional / obrigatório antes de calibrar | **obrigatório** (§3) |
| D-FB-14 | Save | bloco aditivo / nova versão | **bloco aditivo, versão 46, marcador `on`** |
| D-FB-15 | Gates | 90 d / 365 d / 3650 d | **10/90/365/3650 ON + OFF pin + round-trip** |
| D-FB-16 | Diagnóstico de entrada | opcional / obrigatório | **obrigatório antes de remover o teto: `unmet_low`, `margin_low`, `affordable_low`, `no_land`, `daily_cap`, `sector_cap` por cidade×setor** |

## 3. Assert salário ≤ receita + caixa (ressalva QA t16)

Antes de qualquer calibração do circuito, a leva de implementação inclui um
teste dedicado (headless + asserção no núcleo, atrás da flag ou sempre que o
modo de teste estiver ligado):

1. Para cada `ServiceBusiness` ativo:
   `wages_paid + input_cost + service_cost ≤ revenue + cash_inflow` no dia,
   com tolerância `1e-9`; e `cash_after ≥ 0`.
2. Para cada `Building` que opera no dia:
   `payroll + opex + input_cost ≤ revenue + cash_inflow`; idem.
3. O teste publica `min(revenue + cash − costs)` por nação/setor e falha se
   negativo persistente (> 30 d) ou se houver NaN/inf.
4. O assert **não muda o mundo**; ele mede e reporta. A correção da
   contabilidade (salário publicado vs livro do negócio, 15× de diferença)
   é decisão separada, mas o assert é o gate que impede calibrar em cima de
   um livro inconsistente.

Motivo: o run de 90 d mostra margem positiva no livro do negócio (15,8% USA)
enquanto a folha publicada do legado é 15× o salário médio do negócio. Sem o
assert, o circuito pode parecer lucrativo e, ao mesmo tempo, pagar folha com
claims/legado — exatamente o defeito que o QA t16 apontou.

## 4. Critério de aceite desta leva (desenho)

- [x] Diagnóstico do código (nascimento, retenção, depreciação, morte) com
  paths e constantes.
- [x] Run 90 d instrumentado, sob lock, com `fb_diag.json` para
  USA/CHN/NGA/SGP/BRA (lucro por setor, envelopes, nascimentos/mortes).
- [x] Proposta (a)–(k) com fórmulas, funding fechado, depreciação, saída,
  circuito estimado e decisões numeradas.
- [x] Assert t16 especificado como item da leva de implementação.
- [x] Nenhuma mudança de jogo, dado, save, cena ou UI nesta leva.
- [x] `git status` limpo exceto `FB_desenho.md` e o status do `R6_plano.md`.

## 5. Reprodução

Artefatos em `G:/opengs_tmp/r6/` (fora do repositório), sob o lock
`G:/opengs_tmp/opengs_godot_test.lock`:

```powershell
# 90 d default do jogo, probe instrumentado (cópia temporária do c1)
& $godot --headless --path . --script G:/opengs_tmp/r6/fb_diag_run.gd -- `
  --days=90 --out=G:/opengs_tmp/r6/fb_diag_full.json

# leitura do bloco pequeno
node -e "const d=require('G:/opengs_tmp/r6/fb_diag.json');console.log(d.run);"
```

O probe só lê `get_status`, `get_services_detail`, `get_city_status` e
`get_crisis_status`; não move dinheiro nem altera o mundo. O run completo tem
`trajectory_sha256=f6feb1ef…`, 0 falências de planta, 0 violações, drift
0,000793.

## 6. Riscos

- **Superestimar o circuito:** o multiplicador `1/(1−λ)` é limitado por
  `s_L·c_D`; prometer 87% só com investimento é falso. O desenho declara isso.
- **Subestimar o legado:** enquanto o legado não for tratado, o ILO de 365 d
  satura e o investimento formal fica invisível (R6d §3.1).
- **Retenção de 50% reduz dividendo de curto prazo:** medir a queda de renda
  do Q5 e a resposta do consumo; pode exigir rampa de 12 meses.
- **Cap removido + margem alta:** surto de aberturas no primeiro mês; o
  orçamento mensal (`B_city = 50% do lucro`) e a fila de 8 projetos são o
  freio. Sem eles, o preço pode cair ao piso da banda em semanas.
- **Depreciação sem manutenção:** se o caixa do setor estiver apertado, a
  capacidade decai 2δ e o setor entra em espiral; a saída (d) e o C6 precisam
  estar prontos antes do flip.
- **Save +8 MB:** medir o round-trip; se passar do orçamento, comprimir
  arrays.
- **Contabilidade t16:** calibrar antes do assert é retrabalho garantido.
- **Performance:** a fase mensal é barata, mas a publicação de status e o
  save crescem; medir o tick p95 e o tempo de save no round-trip.

## 7. Próximos passos (leva 2, após decisões)

1. Fechar as decisões D-FB-01..15 com o dono.
2. Implementar atrás da flag: estado/EMA/persistência; fila/orçamento;
   depreciação; saída; integração R6b/R6c.
3. Assert t16 + testes de conservação (`money_total`, ativos, dívida).
4. Prova OFF byte-idêntica, RT `N = K + (N−K)`, ON 10/90/365, long-run 3650.
5. QA independente antes de qualquer flip. **Sem merge/flip nesta leva.**

## 8. Implementação (leva b1 — 03/12/2026)

**Estado:** núcleo, assert t16 e save aditivo v46 commitados
(`9d110ea2`, `24f24b6b`, `b4864913`); a correção dos dois testes que falharam na
etapa 4 e o harness A/B estão em `0bbbb2c3`. A flag continua **default
`false`**; nada foi calibrado e não houve flip.

### 8.1 Decisões de implementação (as duas falhas da etapa 4)

1. **`ema_step` é função PURA e não semeia.** Ao contrário do primeiro teste,
   a função (`investment_endogenous.h:57`) só faz
   `current + α × (sample − current)`, com `α = 1/30`; o único caso de
   "semeadura" é `current` não finito, que adota a amostra. Quem semeia é o
   chamador: `service_investment_observe` (`services.cpp:1423`) grava a amostra
   inteira quando `service_margin_obs == 0` e só depois passa a usar a EMA. O
   teste foi dividido: `ema_step` pura (passo `0,20/30`, `α=1` salta, `α=0`
   congela, amostra inválida mantém a memória) e um teste próprio da integração
   (primeira observação entra inteira; a segunda aplica `1/30`).
2. **`shrink_business` corta CAPACIDADE, não demite proporcionalmente.** A
   função (`investment_endogenous.h:231`) reduz `capacity` e `jobs` em
   10%/mês e aplica `workers = min(workers, jobs)`; a demissão só acontece
   quando a capacidade de emprego fica abaixo dos trabalhadores. O teste cobre
   a escada `jobs 100 → 90 → 81 → 72,9` com 80 trabalhadores: nas duas
   primeiras rodadas `released = 0`; na terceira, 7,1 são liberados. A
   demissão proporcional foi rejeitada (decisão do orquestrador) e a regra
   está documentada no comentário do teste.

### 8.2 Suíte

`sim_unit_tests` **357/357** (13.701 asserções), incluindo os nove casos novos
desta correção (EMA/semeadura, gate, projeto/orçamento, funding, depreciação,
saída, bordas sem banco/setor vazio, flag OFF inerte e fechamento mensal) e o
round-trip ON já existente. Os artefatos de build/run estão em
`G:/opengs_tmp/r6/` (`fb1_build_unit*.log`, `fb1_unit_tests*.log`).

### 8.3 Gates sob lock (DLL de debug recompilada)

| Gate | Comando | Resultado |
|---|---|---|
| OFF 10 d | `c1 --days=10 --r5-diag` | `trajectory=d5365133…` (byte-igual ao pin), drift −0,003502, comida v2 0/179, 0 falências, 0 violações |
| RT OFF 31 = 30+1 | `economy_save_load_roundtrip_test --days=31 --save-at=30` (people/serviços/underemployment OFF) | save `21574544…`, status `634fabfe…`, `load diff: nenhum` |
| RT ON b+c+d+invest 31 = 30+1 | mesmo + `--investment-endogenous=1` | save `758fbc28…`, status `87423848…`, direto == split (0 diffs, 44,22 MB) |
| 90 d b+c+d SEM invest | probe instrumentado, `--investment-endogenous=0` | `5b2c258d…` (igual ao pin do R6d; diagnostica é neutro), drift +0,002908, comida 26/179 |
| 90 d b+c+d+invest | probe instrumentado, `--investment-endogenous=1` | `c80070c0…`, drift −0,002783, comida 26/179, 0 falências, 0 violações |

Os JSON/logs de 90 d e o probe: `G:/opengs_tmp/r6/fb1_*.json/.log`. O probe
(`fb1_diag_invest.gd`, fora do repositório) é a cópia de diagnóstico do `c1`
que lê `get_services_detail`/`get_city_status`; ele reproduz `5b2c258d` no
braço sem investimento, o que prova que a instrumentação não altera o mundo.

### 8.4 Caracterização 90 d (b+c+d, SEM calibrar)

Com a flag ON, o caminho antigo de entrada/saída semanal
(`services_open_close`) **não roda**: entrada, saída e depreciação passam a ser
decididas no fechamento mensal (`service_investment_monthly`) e na conclusão
diária dos projetos. Por isso o número de nascimentos de negócios de serviço cai
muito e não há mortes por `loss_days` no braço ON. Não é um ajuste de
balanceamento — é o desenho (b) substituindo o gate antigo; a calibração é a
próxima leva.

| nação | nasc OFF | nasc ON | mortes OFF | mortes ON | emprego formal serviço OFF | emprego formal serviço ON | ILO OFF | ILO ON | informalidade OFF | informalidade ON |
|---|---|---|---|---|---|---|---|---|---|---|
| USA | 1.085 | 67 | 87 | 0 | 738.998 | 48.994 | 29,234% | 29,201% | 31,062% | 31,095% |
| CHN | 1.447 | 132 | 8 | 0 | 3.344.839 | 417.523 | 23,665% | 23,495% | 45,403% | 45,636% |
| NGA | 498 | 49 | 1 | 0 | 716.402 | 67.747 | 11,960% | 11,881% | 77,374% | 77,515% |
| SGP | 41 | 8 | 2 | 0 | 43.649 | 12.324 | 32,585% | 32,491% | 31,295% | 31,358% |
| BRA | 933 | 33 | 2 | 0 | 1.547.445 | 222.467 | 23,035% | 22,882% | 46,117% | 46,326% |
| **total 5** | **4.004** | **289** | **100** | **0** | **6.391.333** | **769.055** | — | — | — | — |

- **Investimento ON (5 nações):** capex 3.553.095,42; 563 projetos iniciados e
  289 concluídos. O ILO e a informalidade praticamente não se movem (±0,2 p.p.);
  a comida fica igual (26/179, mediana 1,0) e o drift ON é −0,002783 (máx.
  diário 0,004671) contra +0,002908 no OFF.
- **Contador D-FB-16 dominante (ON, 5 nações, cidade×setor, cumulativo):**
  `no_data=3.307` (elegibilidade: menos de 30 observações, receita zero ou
  `s_l` fora da banda), `budget_low=1.237`, `margin_low=986`,
  `queue_full=336`, `daily_cap=63`, `unmet_low=48`, `affordable_low=0`,
  `no_land=0`, `sector_cap=0`. Excluindo `no_data`, a **restrição dominante é o
  orçamento mensal** (`budget_low`), seguida da margem (`margin_low`); solo e
  teto de setor **não** são gargalo neste braço. O contador é por cidade×setor
  (contrato implementado); ele **não** tem dimensão de grupo de renda, e nenhuma
  foi inventada aqui.
- **Setores (ON, 5 nações, nascimentos):** `maintenance_repair` 49,
  `passenger_transport` 42, `personal_services` 42, `telecom` 42,
  `cleaning_security_waste` 29, `it` 22, `food_service` 20, `retail` 20,
  `leisure_culture` 15, `education` 6, `finance` 1, `health` 1.
- **Empregos formais de serviço** caem de 6,39 M para 0,77 M nos cinco países
  porque o braço OFF acumula aberturas automáticas do caminho antigo; o braço
  ON só tem a semente + os projetos mensais. É o efeito a calibrar, não um
  resultado a esconder.

### 8.5 365 d (resultado)

O 365 d ON b+c+d+invest terminou em 825 s (`fb1_on365.json`, log
`fb1_on365.log`): `trajectory=3c920722…`, comida v2 **56/179** abaixo do portão
(mediana 1,0), drift **0,003406** (máx. diário 0,004671), **14 falências de
planta**, **2.598 falências de serviço**, 0 violações, 0 travados, dinheiro final
**6.577.233.630,75**. O ILO converge para ~5,4% nas duas rotas (USA 5,40% ON
contra 5,39% no R6d; mundo 5,48% contra 5,46%) e a informalidade vai a ~89,6%
em todas as cinco nações.

Contra o b+c+d **sem** invest (`r6d_on365`, `bdcdd746…`): comida 55/179
(praticamente igual, +1), drift 0,002277, 15 falências de planta, 17.986
falências de serviço, dinheiro 6.569.833.038,21. A diferença estrutural é a
saída de serviço: com ON o caminho antigo de `loss_days` não roda e as
falências de serviço caem ~86%; comida, plantas/plantas falidas e a ordem de
grandeza do dinheiro ficam no mesmo patamar. O `c1` não publica o bloco
`investment` no JSON; os contadores D-FB-16 do fecho de 365 d não foram
exportados (só o probe de 90 d os lê — §8.4). **Nada aqui foi commitado no
código**: os artefatos ficam em `G:/opengs_tmp/r6/`.

### 8.6 Calibração da entrada (leva b1, 03/12/2026)

**Pergunta:** com o gate antigo desligado, o braço ON consegue, em 90 d,
sustentar o emprego formal de serviço do braço OFF (6,39 M nas 5 nações) com
tendência de crescimento, sem reabrir `services_open_close` e sem criar
dinheiro?

**Resposta medida: não com as alavancas declaradas.** A calibração adotada
(braço C) leva o emprego formal de 0,77 M para **1,12 M** (+45,5%) e o capex
de 3,55 M para 5,26 M, com fila e crédito funcionando; ainda assim fica em
**17,5% do patamar OFF**. A causa é aritmética, não um portão escondido: o
orçamento mensal é `r × lucro` (D-FB-03) e, com `capital_per_unit /
jobs_per_unit ≈ 2,67` (§1(e)), os 6,39 M exigiriam ~17 M de capex em 90 d.
O teto do orçamento com `r = 100%` (impossível na prática, e reduziria a
demanda) seria ~8,8 M de capex — ainda ~metade do necessário. O próprio
desenho (§1(e)) estima o equilíbrio central em ~2,1 M de vagas para essas
5 nações; o patamar OFF (6,39 M) está acima até do "teto" teórico (~4,6 M)
daquela tabela. O 6,39 M é, portanto, um artefato do caminho antigo, não um
alvo que o circuito fechado consiga reproduzir sem reabrir o gate ou criar
dinheiro. O relatório declara o teto e adota a melhor transição; **não**
força a constante contra o portão.

#### Diagnóstico do orçamento e do crédito (90 d ON-base, `c80070c0…`)

Sonda read-only `fb1_cal_probe.gd` (cópia do probe com `investment.budget`,
`capex_queue` e `from_cash/from_savings/from_credit`); o `trajectory_sha256`
reproduz `c80070c0…`, provando que a instrumentação é neutra.

| nação | capex | caixa | poupança | crédito | crédito/capex | cidades com crédito | budget_low |
|---|---:|---:|---:|---:|---:|---:|---:|
| USA | 426.161 | 284.534 | 0 | 141.627 | 33,2% | 11 | 239 |
| CHN | 1.689.398 | 514.973 | 0 | 1.174.425 | 69,5% | 23 | 470 |
| NGA | 410.421 | 409.853 | 0 | 568 | 0,1% | 1 | 83 |
| SGP | 55.109 | 12.926 | 0 | 42.183 | 76,5% | 1 | 0 |
| BRA | 972.006 | 244.339 | 0 | 727.668 | 74,9% | 7 | 445 |
| **total** | **3.553.097** | **1.466.626** | **0** | **2.086.471** | **58,7%** | **43** | **1.237** |

O crédito C3/C4 **não está inerte**: financiou 58,7% do capex (169 projetos
só-crédito, 51 mistos, 343 só-caixa). Não há bug de integração a consertar.
A poupança é zero porque, com `maslow` ON, `city_food_reserve` exige 6 meses
de cesta completa (R5b/R5-D7) e a poupança das famílias fica abaixo dessa
reserva; o crédito entra como último da ordem declarada (D-FB-06). O campo
`investment.budget` publicado é o **gasto** do mês, não o teto; a evidência
de que o teto é ativo é `budget_low` (1.237) dominar `margin_low` (986) e
`queue_full` (336), com `no_land = affordable_low = sector_cap = 0`.

#### Braços pré-registrados e medidos (90 d, 5 nações)

Base ON `c80070c0…`; OFF `5b2c258d…` (6.391.333 formais, 4.004 nascimentos).

| braço | constantes | nasc | formais | capex | crédito | budget_low | margin_low | queue_full | drift | comida v2 | sha |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| base | 50% / K8 / 8% / 10% / 30 | 289 | 769.055 | 3.553.095 | 2.086.471 | 1.237 | 986 | 336 | −0,002783 | 26/179 | `c80070c0` |
| A | 60% / K16 | 321 | 840.323 | 4.650.170 | 3.041.539 | 1.311 | 985 | 0 | −0,002547 | 25/179 | `cbca1b60` |
| B | 6% / 8% / 15 obs | 409 | 1.027.569 | 4.250.505 | 2.486.323 | 1.364 | 1.386 | 306 | −0,002776 | 25/179 | `a7cad1ab` |
| C | A+B | 452 | **1.118.707** | **5.259.160** | 3.290.460 | 1.390 | 1.387 | 0 | −0,002425 | 26/179 | `d254fe5a` |

Leitura: A sozinho sobe o capex 31%, mas o emprego só 9,3% porque o capex
extra cai no último mês e ainda está em obra no dia 90. B é o vencedor
isolado (+33,6%) porque o warm-up de 15 observações libera um fechamento
mensal extra para as cidades cujo offset de cadência já passou de 15
(capex no mês 0–29: 498.839 contra 0 na base). C combina os dois: 916
projetos iniciados, 452 concluídos, capex/mês `0,50 / 2,35 / 2,41 M`, fila
`queue_full = 0`. O ILO (23,99%) e a informalidade (46,4%) ficam estáveis;
0 falências, 0 violações, 0 travados; comida 26/179 (igual à base).

#### Escolha e constantes (antes → depois)

Adota-se **C** — a menor mudança que usa as duas alavancas vencedoras e
maximiza o emprego sem dinheiro novo. O 70% de retenção não foi testado
(limite de 3 braços): a extrapolação linear daria +~17% de capex sobre C,
ainda ~20% do alvo, e mexe mais na distribuição sem fechar a lacuna.

| constante | antes | depois | causa |
|---|---:|---:|---|
| `kServiceInvestmentRetention` | 0,50 | **0,60** | orçamento = retenção × lucro; é o teto dominante |
| `kServiceInvestmentQueueMax` | 8 | **16** | `queue_full` 336 → 0; a fila era o 2º gargalo |
| `kServiceInvestmentMinObs` | 30 | **15** | libera o 1º fechamento das cidades com offset ≥15 |
| `kServiceInvestmentUnmetShare` | 0,10 | **0,08** | mais setores elegíveis na transição |
| `kServiceInvestmentEntryMargin` | — | **0,06** | gatilho ON; **novo** para não tocar o gate legado |
| `kServiceEntryMargin` | 0,08 | **0,08** | inalterado: o caminho OFF continua byte-idêntico |

O limiar de margem do ON foi separado do `kServiceEntryMargin` legado
(`services.cpp:1085`) justamente para preservar o pin OFF. O load de save
normaliza `service_margin_obs` para a janela declarada; os testes C++ passam
a ler as constantes em vez de fixar 30/8%/10%/50%.

#### Gates da calibração

| gate | resultado |
|---|---|
| 90 d ON final (C) | `d254fe5a…`; 1.118.707 formais; 5.259.160 capex; 0 falências/violações |
| RT ON 31 = 30+1 | `save=7c0a28a2…` / `status=90f0c11b…` (0 diffs, 44,25 MB) |
| OFF 10 d | `d5365133…` byte-igual ao pin; drift −0,003502; comida 0/179 |
| `sim_unit_tests` | **357/357** (13.701 asserções) |
| headless | `economy_integration_test`, `economy_ai_test`, `population_demo_test` OK |

Artefatos: `G:/opengs_tmp/r6/fb1_cal_diag.md`, `fb1_cal_arms.md`,
`fb1_cal_on90_{base,final}.json`, `fb1_cal_{A,B,C}90.json`,
`fb1_cal_probe.gd`, `fb1_cal_off10.json`, `fb1_cal_rt_on31.log`.

#### 365 d ON final (04/12/2026)

`fb1_cal_on365.json` terminou em 365 d: `trajectory=174e81dc…`, comida v2
**52/179** abaixo do portão (base 56/179; b+c+d sem invest 55/179), drift
**0,004371** (máx. diário 0,005443; base 0,003406), **10 falências de planta**
(base 14; b+c+d 15), **2.709 falências de serviço** (base 2.598; b+c+d 17.986),
**0 violações / 0 travados**, dinheiro final **6.583.563.124,28** (base
6.577.233.630,75). O crédito segue ativo no ano: 16.615 empréstimos, dívida
3.506.160, 154 calotes, baixas 7.076.339.

O 365 d do `c1` **não publica** emprego formal por setor (só o probe de 90 d
publica); por isso não se afirma o número de 365 d. O que se pode afirmar:
o mundo não colapsa (0 violações/travados, falências de planta abaixo da
base), a comida melhora 4 nações e as falências de serviço ficam 85% abaixo
do b+c+d sem invest. A tendência de emprego é de alta: o 90 d fechou com
1,12 M e o capex do último mês (2,41 M) ainda estava em obra no dia 90;
com o mesmo `jobs_per_unit/capital_per_unit`, esse capex concluído
acrescentaria **até ~0,9 M** de vagas ao patamar (parte dele pode já ter
concluído no dia 90), sem contar o crescimento do orçamento nos meses
seguintes. O patamar OFF de 6,39 M continua fora de
alcance pelas razões aritméticas acima; o 365 d confirma que o circuito é
estável, não que ele reproduce o gate antigo.
