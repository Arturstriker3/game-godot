# R6b - serviços por demanda (leva 1: desenho; leva 2: implementação)

> **Status:** leva 1 (desenho) concluída; leva 2 (implementação)
> **atrás de flag, não flipada** (03/12/2026). Worktree
> `G:/projetos/opengs-wt-r6`, branch `rework/r6-trabalho`. Flag
> `rework.services_demand`, default **false**, OFF byte-idêntico ao mundo
> atual. Provas e pendências da leva 2 na §8.
>
> Objetivo (fase (a) do `POS_R5_simulacao.md`): as vagas de serviço deixam de
> ser o resíduo contábil
> `service_jobs ≈ (1 − natural_unemployment) × (força − plantas)` de
> `sim_core.cpp:1541-1560` e passam a responder ao gasto das famílias (cestas
> Maslow por nível/quintil), com preço, produtividade e liquidez do setor.
>
> Este documento entrega o diagnóstico do mecanismo atual, a proposta com os
> nove itens pedidos (a–i), as decisões que precisam do orquestrador e as provas
> exigidas para a leva 2. A §8 registra a implementação e a caracterização
> 10/90 da leva 2.

## 0. Escopo e não-objetivos

**Dentro do R6b (leva 1):** entender e documentar o canal de vagas de serviço;
propor a substituição do resíduo por demanda; definir transição, save, bordas,
conservação e riscos.

**Fora do R6b:** informalidade endógena (R6c), subemprego D4 (R6d), os 55 casos
de comida do R6a §8, as falências de mina do R6a §8.5, energia/infra, renda
mínima e comércio exterior. O R6b **não é um canal de comida**; qualquer efeito
no portão de comida é indireto (renda/salários) e precisa ser medido, não
prometido.

## 1. Diagnóstico do mecanismo atual

### 1.1 Fluxo de hoje (código exato)

1. **Semeadura.** `economy_sim.cpp:1196`:
   `city.service_jobs = city.simulation_population * kServiceShare`
   (`kServiceShare = 0.30`, `sim_constants.h:577`). O cenário sintético faz o
   mesmo em `scenario_fixture.cpp:45/66`.
2. **Mercado de trabalho (`labor_day`, `labor.cpp`).**
   - As vagas de serviço entram no mercado por nível:
     `vacancy[level] += city.service_jobs * service_power * kLaborServiceMix[level]`
     (`labor.cpp:459`), com `kLaborServiceMix = {0.62, 0.30, 0.08}`
     (`sim_labor.h:56`) e `service_power = city.power_service_factor`.
   - As plantas entram por `building.jobs × education_mix` (`labor.cpp:464-487`).
   - A cascata aloca a força/emprego; com R5d ON o pêndulo usa
     `kMatchRateMonth = 0.75` e `kSeparationRateMonth = 0.02`
     (`employment.h:40-41`).
   - `service_jobs_filled = service_jobs × service_fraction × power`
     (`labor.cpp:673`); `service_workers` é **sobrescrito** logo depois por
     `update_sector_employment` como o emprego estrutural
     `serviços = employed − agro − indústria` (`labor.cpp:328-340`).
   - A folha cheia do setor é
     `full_service_bill = service_jobs × power × service_payroll_per_job`
     (`labor.cpp:760`); o pagamento é
     `paid_service_bill = min(full_service_bill, service_liquidity())`
     (`labor.cpp:762`); o não pago vira `service_wage_arrears`
     (`labor.cpp:768`) e `paid_ratio` reescala **toda** a renda do trabalho
     (`labor.cpp:800-806`). O salário do setor converge para a média do mercado
     (`labor.cpp:789-794`).
3. **Consumo (`phase_income`, `consumption.cpp`).**
   - Com Maslow OFF, `pop.service_spend = base × kServiceSpendShare` (45%),
     com o freio de comida (`consumption.cpp:464-474`).
   - Com Maslow ON, o rateio de 45% morre (`consumption.cpp:459-462`) e o
     dinheiro de serviço é o **degrau 2**:
     `pop.maslow_spend[2] = total_basic; pop.service_spend = total_basic;
     city.service_receive(total_basic)` (`consumption.cpp:1366-1377`).
     O degrau 2 é o resíduo `cost0 − cesta_pc − aluguel_pc` por célula
     (`consumption.cpp:1335-1346`), não uma cesta de serviço própria.
4. **Serviços (`phase_services`, `services.cpp`).**
   - O pool doméstico é `pop.service_spend` (`services.cpp:398`); a fatia
     informal sai antes (`services.cpp:404-406`, canal B7).
   - Entram também B2B (`city.opex_revenue`, `services.cpp:417`), governo
     (`services.cpp:449-453`) e exportação (`services.cpp:504-523`).
   - Demanda em unidades: `money / market.price` (`services.cpp:561`);
     oferta: `business.capacity × utilization × power` (`services.cpp:486-488`).
   - `market.unmet = max(0, demand − served)` (`services.cpp:582`).
   - Preço: razão demanda/oferta elevada a `0.35`, banda
     `[0.70, 1.40]` da âncora, suavização `0.12`/dia
     (`services.cpp:770-779`, constantes em `sim_constants.h:435-437`).
   - Os negócios abrem só com demanda não atendida, margem esperada ≥ 0.08 e
     capital financiável (`services.cpp:810-861`; `kServiceEntryMargin = 0.08`,
     `kServiceOpensPerDay = 5`, `kServiceMaxPerSector = 4` em `sim_types.h:175-176`).
   - **Duas folhas paralelas:** o negócio calcula
     `business.wages = business.workers × wage` (`services.cpp:677`) apenas
     como custo contábil do lucro; as famílias recebem a folha agregada de
     `labor_day`. `business.workers` é `jobs × utilization` (`services.cpp:629`),
     não o trabalhador casado pelo mercado de trabalho.
   - **As “vagas por setor” publicadas são uma alocação do resíduo:**
     `market.jobs = city.service_jobs × jobs_weight / jobs_total`
     (`services.cpp:747-750`), não os postos dos negócios.
5. **Fechamento (`phase_accounting`, `sim_core.cpp`).**
   - Resíduo atual:
     `residual_labor = max(0, labor_force − Σ building.jobs)`;
     `service_supply = residual_labor × (1 − natural_unemployment)`;
     `service_jobs += (service_supply − service_jobs) × kServiceAdjust`
     (`sim_core.cpp:1541-1560`; `kServiceAdjust = 0.10`,
     `natural_unemployment` default 0.04 em `world_state.h:1375`).
   - `service_revenue` e `service_profit` são fechados em
     `sim_core.cpp:1296-1300`; o lucro é distribuído só até o excedente de
     caixa (`sim_core.cpp:1374-1393`).
6. **Save/status.** `service_jobs`, `service_jobs_filled`, `service_workers`,
   `service_cash`, `service_revenue` e `service_wage` vão ao save/colunas
   (`economy_sim.cpp:1990-2002, 2207-2220, 3870-3923`); o status publica
   `service_jobs`/`service_jobs_filled` (`status_city.cpp:97-99`) e o detalhe
   por setor (`get_services_detail`, `economy_sim.cpp:6043-6133`).

### 1.2 Números do run 10 d (cinco nações contrastantes)

Run instrumentado, só leitura, com o pipeline do `c1_world_ai_365.gd` e as
flags do default do jogo (`rework.json`: cohorts, Maslow, TFR, emprego,
escolaridade, migração, `basket_split`). 10 dias, `set_ai_enabled(true)`,
sem `property` (o `c1` só liga por flag) e sem overrides de A/B. Artefato:
`G:/opengs_tmp/r6/r6b_diag.json`; receita do run e do script em §1.4.

**Dia 10 (fim do run):**

| nação | força de trabalho | `service_jobs` (resíduo) | % da força | `service_jobs_filled` | `service_workers` (estrutural) | negócios: jobs | negócios: workers | demanda → empregos | não atendida → empregos | gasto doméstico em serviço | receita de serviços | caixa do setor | desemprego formal | resíduo ÷ demanda |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| USA | 64.559.077 | 54.024.753 | 83,68% | 41.464.758 | 33.044.770 | 34.867 | 26.265 | 43.123 | 25.397 | 0 | 282.130 | 409.533 | 35,74% | **1.252,8×** |
| CHN | 177.598.201 | 147.840.911 | 83,24% | 113.305.133 | 81.216.830 | 120.600 | 77.761 | 151.288 | 82.681 | 0 | 251.054 | 140.279 | 36,10% | **977,2×** |
| NGA | 19.825.908 | 17.295.947 | 87,24% | 9.907.526 | 5.279.393 | 59.604 | 54.863 | 73.171 | 36.943 | 0 | 41.170 | 2.737.938 | 49,87% | **236,4×** |
| SGP | 3.239.065 | 2.663.470 | 82,23% | 2.014.280 | 1.604.937 | 9.512 | 1.093 | 1.425 | 726 | 0 | 554 | 351 | 37,79% | **1.869,1×** |
| BRA | 40.601.577 | 33.905.203 | 83,51% | 26.462.878 | 19.066.963 | 127.049 | 115.720 | 226.681 | 120.904 | 0 | 97.300 | 291.910 | 34,66% | **149,6×** |

Leitura: “demanda → empregos” é
`Σ_setor demand_unidades × jobs_per_unit` (o trabalho necessário para atender a
demanda **financiada** do dia, com a produtividade declarada em `services.json`);
“não atendida → empregos” é o mesmo cálculo sobre `unmet`. “Gasto doméstico em
serviço” é `pop.service_spend` agregado; “receita” e “caixa” são
`city.service_revenue` e `city.service_cash` agregados.

**Gasto Maslow no dia 10** (`pop.maslow_spend[0..4]`, agregado por nação; ordem
comida, aluguel, serviços básicos, vida, luxo):

| nação | comida | aluguel | serviços básicos (degrau 2) | vida | luxo |
|---|---:|---:|---:|---:|---:|
| USA | 1.635.514 | 340.273 | **0** | 3.878 | 0 |
| CHN | 4.775.724 | 736.199 | **0** | 92.550 | 77 |
| NGA | 600.488 | 35.559 | **0** | 1.460 | 0 |
| SGP | 58.434 | 12.284 | **0** | 330 | 0 |
| BRA | 902.669 | 158.988 | **0** | 23.163 | 0 |

**Dia 0 → dia 10 do resíduo** (`service_jobs`; a semente do dia 0 é
`simulation_population × 0.30`, não a força):

| nação | dia 0 | dia 10 | variação |
|---|---:|---:|---:|
| USA | 39.437.792 (61,1% da força) | 54.024.753 | +37,0% |
| CHN | 107.291.297 (60,4%) | 147.840.911 | +37,8% |
| NGA | 14.266.500 (72,1%) | 17.295.947 | +21,2% |
| SGP | 1.833.352 (56,6%) | 2.663.470 | +45,3% |
| BRA | 24.717.315 (60,9%) | 33.905.203 | +37,2% |

O resíduo não é um número parado: `kServiceAdjust = 0.10`/dia o empurra para
`(1 − 0,04) × (força − plantas)` em ~1 mês. Em 10 dias ele já cresceu 21–45%
sem que nenhuma demanda, preço ou caixa de serviço tenha mudado na mesma
direção.

### 1.3 O que os números dizem

1. **Quatro “empregos de serviço” incompatíveis.** No dia 10, USA tem
   54,0 M de vagas residuais, 41,5 M de vagas preenchidas, 33,0 M de emprego
   estrutural de serviços e 26,3 mil trabalhadores nos negócios formais de
   serviço. A demanda financiada do setor implica **43,1 mil** empregos. O
   resíduo é ~1.253× a demanda no USA, ~977× na CHN, ~1.869× em SGP, ~236× na
   NGA e ~150× no BRA.
2. **O canal doméstico está zerado no Maslow atual.** `pop.service_spend = 0`
   nas cinco nações em todos os 10 dias; o degrau 2 (serviços básicos) é
   **0** em todas as cidades dessas nações. O setor formal de serviço é
   financiado por B2B (frete/logística), governo e exportação, **não** por
   gasto de família. O plano do R6b (“responder ao gasto Maslow”) hoje
   responderia a zero.
3. **O resíduo domina o mercado de trabalho.** `service_jobs_filled` chega a
   ~100% do emprego total (`employed`) porque as vagas de serviço são maiores
   que a força ocupável; a cascata enche quase tudo com “serviço”. O emprego
   estrutural de serviços é uma segunda contagem, e os negócios formais são
   uma terceira, 3–4 ordens de grandeza menor.
4. **A folha de serviço é ficcional.** `full_service_bill` é
   `service_jobs × power × service_payroll_per_job` (ordem de centenas de
   milhões de XGS/dia no USA, pela aritmética do código), mas o pagamento é
   `min(folha, service_liquidity())`; o caixa do setor é ~0,4 M no USA e
   ~0,35 M em SGP. O código paga o que o caixa permite e reescala
   `wage_income` por `paid_ratio`; não há salário sem receita, mas também não
   há vaga sem receita: as vagas existem no papel e quase não são pagas.
5. **Duas contabilidades de folha e de trabalhador.** `business.wages`
   (`services.cpp:677`) é custo do negócio, mas não paga famílias;
   `business.workers` (`services.cpp:629`) é `jobs × utilization`, mas o
   trabalhador casado é o de `labor_day`; `market.jobs`
   (`services.cpp:747-750`) é só a divisão do resíduo. Nenhum dos três é o
   mesmo número.
6. **O preço já reage à escassez, mas não governa as vagas.** A regra
   `(demanda/oferta)^0.35` com banda e suavização existe e funciona; o que
   falta é a vaga nascer da quantidade demandada e da capacidade de pagar, não
   do resíduo de força.

### 1.4 Como reproduzir

Script temporário (não versionado):
`G:/opengs_tmp/r6/r6b_diag.gd`; saída `G:/opengs_tmp/r6/r6b_diag.json`; log
`G:/opengs_tmp/r6/r6b_diag.log`. Execução sob o lock global:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass `
  -File G:\opengs_tmp\r6\run_locked.ps1 `
  -Extra "--headless --path G:/projetos/opengs-wt-r6 `
  --script G:/opengs_tmp/r6/r6b_diag.gd -- `
  --out=G:/opengs_tmp/r6/r6b_diag.json"
```

O run usou o `gdextension/bin/economy_gdextension...dll` já construído do
worktree (12:26 de 03/12/2026, posterior ao fonte de 11:45) e o pipeline do
`c1_world_ai_365.gd` copiado para o script (mesma ordem de load: goods,
recipes, efficiency, crisis, ai_brain, needs, rework, bootstrap, services, fx
regimes, currencies, sector employment, age structure, mortality, education,
urban trajectory, income groups, informality, health access, geo, storage,
power, refining, AI). Não houve override de A/B. Conservação do run:
`money_start = 6.554.910.216,587`, `money_end = 6.531.951.977,054`,
drift `−0,003502`, **0** violações de invariante.

> **Ressalva de escopo do diagnóstico.** O run é um laboratório de 10 dias com
> a pipeline do `c1`, não um save do jogo nem um run de 365 d. Os números
> servem para ordem de grandeza e para provar que o resíduo não olha demanda;
> não são um gate de calibração.

## 2. Proposta (a–i)

### (a) Demanda de serviços = gasto das famílias nas categorias Maslow que são serviços

**O que existe hoje.** `needs.json` tem 3 níveis (basic, life, luxury) e 12
categorias, todas compradas como **bens** (com substitutos em produto):
`food, clothing` (basic); `protein, footwear, health, home, communication,
leisure, transport` (life); `status, tech, transport` (luxury). Serviço não é
uma categoria de `needs.json`; é um pool separado em `services.json`, com 20
setores e `pop_share[basic/life/luxury]` (pesos de demanda por nível).

**Mapeamento proposto.** O denominador comum já está em `services.json`:
`pop_share[level]` diz quanto cada setor pesa na demanda daquele nível. O que
falta é o **dinheiro do nível**:

- **Serviços básicos (degrau 2):** `pop.maslow_spend[2]` é o envelope
  doméstico de serviços básicos; distribuir entre setores por
  `pop_share[basic]` normalizado. É o único canal que o código atual já
  reconhece.
- **Serviços de vida/luxo:** os degraus 3 e 4 hoje compram bens
  (`needs.json`); não há envelope de serviço. Proposta: um parâmetro declarado
  `service_share[level] ∈ [0,1]` (vida/luxo, e opcionalmente básico) que
  separa o orçamento do nível entre bens e serviços. A parte de serviço é
  distribuída por `pop_share[level]` normalizado. **Os valores de
  `service_share` são calibração declarada, não dado observado** — precisam
  de aprovação do dono (decisão D1).
- **Por quintil:** usar o orçamento do nível por quintil
  (`target[level][s]` já calculado em `allocate_maslow`,
  `consumption.cpp:1303-1355`), não `class_population × pop_share` como hoje
  (`services.cpp:386-397`). O peso do setor passa a ser
  `Σ_s target[level][s] × service_share[level] × pop_share_norm[sector][level]`.
- **Demanda total do setor** = doméstica (acima) + B2B (`opex_revenue`) +
  governo + exportação. Sem B2B/governo/exportação, frete, atacado,
  profissionais, finanças e limpeza perdem a demanda que hoje os sustenta e o
  setor formal cai a quase nada (ver §1.2). A decisão D5 fixa se o R6b liga a
  demanda total ou só a doméstica; a recomendação é **total**, com a doméstica
  publicada separadamente para auditoria.

**Unidades.** `demanda_unidades[sector] = dinheiro_doméstico_setor /
preço[sector] + demanda_B2B/governo/exportação` (estas já em unidades no
código). O preço é o `market.price` do dia (âncora × escala salarial × banda),
não um preço inventado.

### (b) Vagas = demanda / (produtividade × salário), com suavização

**Identidade dimensional.** Com `jobs_per_unit` = trabalhadores por unidade/dia
(produtividade = `1 / jobs_per_unit`), o trabalho necessário para a demanda
financiada é:

```
V*[sector] = demanda_unidades[sector] × jobs_per_unit[sector]
           = demanda_monetária[sector] / (preço[sector] × produtividade[sector])
```

A forma com salário é a mesma identidade pela folha:

```
λ[sector] = jobs_per_unit[sector] × w[sector] / preço[sector]   (labor share)
V*[sector] = demanda_monetária[sector] × λ[sector] / w[sector]
w[sector] = Σ_level education_mix[sector][level] × wage_by_level[level]
```

`V*` é o alvo **econômico** de postos. O salário não muda `V*` quando λ e w se
movem juntos; ele importa para (i) a margem de entrada
(`kServiceEntryMargin = 0.08`), (ii) a liquidez e (iii) a folha paga.

**Por nível de escolaridade.** `V*[level] = Σ_sector V*[sector] ×
education_mix[sector][level]`, a mesma matriz que o mercado de trabalho já usa.
A cascata e o pêndulo do R5d continuam os mesmos.

**Suavização declarada.** O alvo bruto `V*` oscila com preço e demanda do dia.
Publicar `V*` (bruto) e `V_ema` (suavizado); a vaga que entra no mercado é
`V_ema`, com EMA de 30 dias:
`V_ema += (V* − V_ema) × (1/30)` (o mesmo `kEmaAlpha` do R5d,
`employment.h:44`). Não usar `kServiceAdjust = 0.10` para a demanda: 10%/dia
é velocidade de convergência do resíduo, não de um alvo econômico. O valor
1/30 é declarado e calibrável (D2/D7); o importante é que a oscilação diária
não vire vaga.

**Teto pela liquidez e pela entrada.** Uma vaga só é postada se o setor
consegue pagá-la no buffer declarado:

```
V_posted = min(V_ema, service_cash_disponível / (w[sector] × kServiceCashBufferDays))
```

com `kServiceCashBufferDays = 8` (`sim_constants.h:850`). `service_cash_disponível`
inclui o pool doméstico creditado no dia, B2B, governo, exportação e o caixa
carregado; não inclui crédito novo. Sem caixa, a vaga não abre (não há vaga
fantasma); com caixa, a vaga pode ser preenchida e paga. A abertura de novos
negócios continua em `services_open_close` (`services.cpp:810-861`), com
demanda não atendida, margem ≥ 0.08 e capital financiável; `V_posted` é o teto
do que os negócios podem ofertar, não uma segunda abertura.

**Separação das duas folhas.** Proposta: uma única fonte de verdade para o
trabalhador — `labor_day` casa `V_posted` com a força, gera
`service_jobs_filled` (formal + legado) e **distribui** os preenchidos
formais entre os negócios por `jobs_weight`; `business.workers` passa a ser
essa distribuição (não `jobs × utilization`); `business.wages =
business.workers × w[sector]` passa a ser a folha real e a única debitada do
`service_cash`. O legado (opção A de (d)) é um estoque de trabalhadores já
empregados, não uma vaga nova: ele ocupa slots mas não é reposto quando
separa. `business.profit` deixa de subtrair uma folha que não foi paga. Isso
elimina a dupla contabilidade do §1.3(5). É mudança de contrato
(save/status) e exige migração/teste (D2/D7).

### (c) Preço, liquidez e conservação de dinheiro

**Escassez → preço.** Manter a regra existente:
`target = base_price × clamp((demanda/oferta)^0.35, 0.70, 1.40)`,
`price += (target − price) × 0.12` (`services.cpp:770-779`). A escassez
também é publicada como `unmet/demand` por setor. O preço não é uma segunda
fonte de vaga: ele afeta a margem de entrada e a receita, não a quantidade
física de trabalho (que vem de `demanda_unidades × jobs_per_unit`).

**Receita paga salário (identidade fechada).** Todos os fluxos são
transferências, nunca emissão:

```
service_cash_fim = service_cash_início
                 + pool_doméstico + B2B + governo + exportação
                 − insumos_bens − folha_paga − distribuição_de_lucro
0 ≤ folha_paga ≤ service_cash_disponível
0 ≤ folha_devida − folha_paga = service_wage_arrears   (passivo, não dinheiro)
```

O pool doméstico já foi debitado das famílias em `phase_income`
(`service_receive`); B2B/governo/exportação já saem de seus caixas; a folha
sai de `service_cash` para as famílias; insumos saem para `firm_cash`; o lucro
distribuído só sai do excedente acima do buffer (`sim_core.cpp:1374-1393`).
Nenhum salário é pago sem receita ou caixa prévio; o que não couber vira
atraso (C1), não moeda nova. A identidade `ΔM = 0` por transferência e o
invariante de `money_total` continuam valendo (`phase_invariants`).

**Custo de insumo.** O negócio compra bens ao preço do mercado da cidade
(`services.cpp:636-656`); sem estoque, não compra; o estoque não fica negativo.
O serviço intermediário entre setores é transferência interna
(`services.cpp:658-671`), sem criar dinheiro.

### (d) Transição OFF → ON: dia 0 = estado atual, sem salto

O RUN prova que o alvo de demanda é 2–3 ordens de grandeza menor que o resíduo
(150× a 1.869×). Trocar `service_jobs` pelo alvo bruto no primeiro dia seria um
salto descontínuo e uma demissão em massa. Proposta de transição, em ordem de
preferência:

**A (recomendada) — estoque legado com decadência natural.**
No primeiro tick ON, separar:

```
service_jobs_legacy = service_jobs_atual − Σ business.jobs_ativos
service_jobs_formal = Σ business.jobs_ativos
service_jobs = service_jobs_formal + service_jobs_legacy
```

`service_jobs_legacy` decai pela separação natural do R5d
(`kSeparationRateMonth/30 = 0.02/30` por dia) e **não é reposto**. Precisa
ficar explícito o contrato: o legado é um **estoque de trabalhadores já
empregados**, não uma vaga nova. Ele ocupa slots do mercado (entra em
`employed` e no total de serviço), mas não entra em `vacancy[level]`; quando
separa, o trabalhador vira desempregado/informal e **não** é substituído por
uma vaga de demanda. As vagas novas (postas no mercado) vêm só de
`V_posted`. Não há demissão em massa: o estoque legado se aposenta por
atrito. O legado é publicado como `service_jobs_legacy` e a diferença é
classificada como informalidade/subemprego (R6c/R6d) ou como emprego legado
declarado — decisão D3. Nenhum salário é prometido para o legado se não
houver receita; se houver, é pago pelo caixa existente, como hoje.
**B — EMA única.** `service_jobs` converge para `V_posted` com EMA de 1/30
(ou outra velocidade declarada). Simples, mas o resíduo leva décadas para
sumir e a vaga fantasma continua no mercado de trabalho enquanto isso.
**C — corte seco.** Não recomendado: viola a filosofia “dia 0 = estado atual”
e produz desemprego medido artificial.

Em qualquer opção, o primeiro tick ON **não muda** `service_jobs`, `save` nem
status além do marcador; a diferença aparece como estado novo
(`V*`, `V_ema`, `legacy`) e como convergência declarada. O dia 0 é o estado
atual; a simulação sustenta daí em diante.

### (e) Interação com R5d, informalidade e os 55 casos do R6a §8

**R5d (emprego persistente / ILO).** As vagas novas entram em
`vacancy[level]` do `labor_day`, como hoje; o pêndulo
`kMatchRateMonth = 0.75` / `kSeparationRateMonth = 0.02` não muda. O que muda é
o **número de vagas**: se `V_posted` for menor que o resíduo, o desemprego
formal medido sobe; a métrica ILO do R5d
(`u_ilo = u_formal × (1 − informal_share)`, `employment.h:72-80`) continua
válida, mas passa a refletir a nova realidade. O `unemployment_history`/EMA
das células continua. Nada de recalcular emprego do zero: o pêndulo carrega a
memória.

**Informalidade (serviço informal).** O canal B7 já existe:
`compute_informal_services` usa `pop.service_spend × share`, com
`share` função de preço relativo e desemprego (`informality.cpp:309-323`), e
credita os trabalhadores informais (`informality.cpp:337-356`). Com o Maslow
atual `service_spend = 0`, esse canal também está zerado. O R6b deve:
(i) usar o **mesmo envelope doméstico** para formal e informal (o informal sai
antes do pool formal, como hoje, `services.cpp:404-406`), sem dupla contagem;
(ii) não criar demanda informal separada; (iii) manter a identidade ILO do
R5d como medição. A informalidade endógena (reagir a custo de formalização,
demanda e desemprego) é R6c, não R6b.

**Os 55 casos de comida do R6a §8.** O R6b **não endereça diretamente nenhum**
deles:

| grupo do R6a §8 | nº | o R6b endereça? | por quê |
|---|---:|---|---|
| infra (energia/racionamento/cidades isoladas) | 25 | **NÃO** | `power_service_factor` limita oferta e vagas de serviço; o gargalo é energia/ligação, não vaga. O R6b pode até reduzir serviço onde falta energia. |
| renda (PIB pc < 0,003) | 9 | **NÃO (no máximo indireto)** | a demanda doméstica por serviço é baixa nesses países; `V_posted` será menor que o resíduo, não maior. Não há canal de renda mínima no R6b. |
| importação/distribuição sem bloqueio único | 20 | **NÃO** | o gargalo é financiamento/importação/last-mile; frete/logística é demanda derivada de tonelagem, não de vaga de serviço. O R6b não mexe em câmbio, tarifa ou frota. |
| preço (JPN 1,12) | 1 | **NÃO** | preço de comida é R4/R6a, não serviço. |
| falências de mina (R6a §8.5) | 13 | **NÃO** | o R6b só olha o setor de serviços; mina é D-083. |

Portanto, o portão de comida **não é critério de aceite do R6b**. Ele pode
mudar por efeito indireto (renda de serviço/informal, custo de serviço no
comércio), e essa mudança precisa ser medida e declarada; não pode ser
“consertada” por calibração de serviço. A honestidade de escopo é parte do
desenho: o R6b é trabalho/contabilidade, não comida.

### (f) Estado novo no save

Bloco **aditivo**, só presente com `rework.services_demand = true`, sem
reprojeção no load e sem mudar o save OFF:

```json
"services_demand": {
  "version": 1,
  "enabled": true,
  "demand_units_ema": [20 doubles],      // por setor, EMA de 30 d
  "demand_money_ema": [20 doubles],      // por setor, opcional para auditoria
  "service_jobs_legacy": 0.0,            // estoque de transição (opção A)
  "service_jobs_formal": 0.0,            // Σ business.jobs ativos
  "last_day": 0                          // marcador de dia do último update
}
```

- **Persistir** `demand_units_ema` (ou `demand_money_ema`) por setor é
  necessário para o load não dar um salto de demanda; `V_ema` pode ser
  derivado de `demand_units_ema × jobs_per_unit`, mas persistir
  `service_jobs_legacy` é necessário para a transição A.
- **Não persistir** `vacancies_by_level` (derivado de `education_mix` e
  `V_ema`), `service_jobs_filled` (derivado do mercado de trabalho) nem
  `service_markets.jobs` (alocação publicada). Persistir derivado é convite a
  divergência.
- **Tamanho:** 20 setores × 2 arrays × 834 cidades ≈ 33 mil doubles
  (≈ 267 KB no save bruto; o save já é grande, mas a medição de tempo/tamanho
  é obrigatória na leva 2). Se o custo incomodar, persistir só
  `service_jobs_legacy` e re-semear a EMA no load a partir da demanda do dia
  (sem reprojeção de emprego); decisão D7.
- **Load antigo:** sem o bloco, a flag é OFF e o caminho é o de hoje. Com o
  bloco presente, `enabled=true`; ausência de um campo cai no default
  declarado (EMA = demanda do dia, legacy = 0) e o marcador `version` permite
  migração futura. Nada de `service_jobs` reprojetado no load.
- **Contrato de status:** publicar `service_demand` (por setor: demanda
  doméstica, B2B, governo, exportação, total, `V*`, `V_ema`, `V_posted`,
  `unmet`), `service_jobs_formal`, `service_jobs_legacy`,
  `service_jobs_funded`, `service_jobs_unfunded`, `service_wage_bill_paid`,
  `service_wage_arrears`. O status OFF não ganha chaves novas (contrato do
  R5a/R6a).

### (g) Casos de borda

| caso | tratamento proposto |
|---|---|
| cidade sem negócio de serviço | `demand` existe, `supply = 0`, `unmet = demand`, preço sobe até a banda; `V_posted = 0` (não há empregador). Entrada tenta abrir com margem/capital; nenhum emprego é criado sem negócio. |
| demanda zero | `V* = 0`; `service_jobs_legacy` decai por separação; negócios com `loss_days >= 60` fecham (`kServiceLossDays`, `sim_constants.h:434`); nada de vaga negativa. |
| produtividade zero / `jobs_per_unit <= 0` | setor inválido: `V* = 0` e log de dado; nunca divide por zero. O loader deve recusar `services.json` com `jobs_per_unit <= 0` (validação de dado). |
| estrato/quintil vazio | peso zero; se todos vazios, demanda doméstica = 0; `V*` só B2B/governo/exportação; nenhuma divisão por população zero. |
| preço inválido (`<= 0`) | usa a âncora do setor; se ainda inválido, setor pulado no dia (como hoje em `services.cpp:557-560`). |
| caixa do setor zero/negativo | `V_posted = 0`; folha não paga vira `service_wage_arrears`; entrada não abre; sem salário sem receita. |
| força de trabalho < vagas | cascata capa em `labor_force`; `unfilled_by_level` publicado; emprego nunca passa da força. |
| cidade isolada / `power_service_factor < 1` | oferta e vagas multiplicadas pelo fator (como hoje, `labor.cpp:457-460`); sem exceção. |
| flag OFF | nenhum campo novo, nenhuma chave de status nova, nenhum caminho novo; save/status/trajectory idênticos ao pin. |
| save antigo com flag ON e sem bloco | `enabled` ausente = OFF (default false); nada é reinterpretado. |
| overflow/NaN | `std::isfinite` nos novos campos; invariante rejeita e reverte o tick (`phase_invariants`). |

### (h) Conservação

- **Empregos:** `employed ≤ labor_force` por construção da cascata;
  `service_jobs_filled = formal_filled + legacy_employed ≤ service_jobs`;
  `Σ business.workers = formal_filled` (nova fonte única); nenhuma vaga
  criada sem capacidade de negócio e sem financiamento. `V*` pode ser maior
  que a força (demanda reprimida), mas `V_posted`/preenchimento não passam da
  força; o legado é capado em `força − formal_employed`.
- **Dinheiro:** cada fluxo é transferência; `ΔM = 0` por operação;
  `folha_paga ≤ service_cash_disponível`; atraso é passivo, não moeda;
  distribuição de lucro só do excedente; `money_total` fechado no invariante.
- **Bens:** insumos comprados só do estoque disponível; estoque não fica
  negativo; serviço intermediário é transferência interna.
- **Prova exigida na leva 2:** `N = K + (N−K)` bit-exato no round-trip com ON;
  save OFF igual ao anterior; `money_total` idêntico; `Σ business.workers =
  formal_filled` com tolerância declarada; `Σ empregos ≤ força`.

### (i) Riscos e o que re-baselina

1. **Re-baseline massivo.** O resíduo é 83–87% da força; a demanda é
   0,04–0,56% dela. Qualquer versão “pura” do R6b derruba o emprego formal de
   serviço em 2–3 ordens de grandeza e sobe o desemprego medido. Todos os pins
   (trajectory, status, food gate, ILO, PIB) deixam de valer como referência
   de mecânica.
2. **Fome/renda.** A renda de serviço é parte da renda das famílias; cortar a
   folha sem R6c/R6d pode piorar comida (55 casos) e aumentar falências de
   serviço. O R6b não pode ser flipado sozinho antes de R6c/R6d.
3. **Dupla contabilidade.** Unificar `business.workers/wages` com
   `service_jobs_filled` mexe em produção, lucro, distribuição e status;
   exige migração de save e testes de conservação.
4. **Dados inventados.** `service_share[level]` e a velocidade de transição
   são calibração declarada, não observação. Sem aprovação do dono, não
   entram.
5. **Performance.** 20 setores × 834 cidades × arrays de demanda/EMA no save e
   no status; medir tick e tamanho do save. O R5g já roda ~680 s/365 d; não
   piorar sem medição.
6. **Determinismo.** Ordem fixa de cidade → setor → nível; EMA sem hash;
   nenhuma iteração sobre `Dictionary`/`HashMap`.
7. **UI/contrato.** `service_jobs` é publicado e usado por painéis; mudar o
   significado sem versionar o status quebra a UI. O caminho OFF precisa
   continuar publicando o resíduo; o ON publica os campos novos e mantém
   `service_jobs` como o total (formal + legado) para compatibilidade, com
   `service_jobs_formal` separado.
8. **SGP/educação e 55 casos** não são resolvidos por este canal; não usar o
   R6b para “fechar” portões de comida.

## 3. Plano de implementação (leva 2, para depois do aceite do desenho)

1. **Flag e contrato:** `rework.json` ganha `services_demand` (default false);
   `definitions_loader.cpp` lê; `get_rework_params` publica; harness
   `--services-demand=0/1`.
2. **Núcleo:** novo bloco em `sim_core.cpp`/`services.cpp` para
   `V*`, `V_ema`, `V_posted`; `labor_day` consome `V_posted` (não o resíduo);
   `services_day` distribui workers/wages; `phase_accounting` fecha a
   identidade; `sim_types.h`/`world_state.h` ganham os campos; save aditivo.
3. **Dados:** `services.json` pode ganhar `service_share` por nível (ou
   `needs.json` ganha o campo por categoria) — decisão D1; nenhum número sem
   aprovação.
4. **Testes:** C++ unitário de conservação/identidade/pêndulo; headless
   `economy_integration_test`, `economy_ai_test`, `population_demo_test`;
   `economy_long_run_test` só para o longo prazo; round-trip ON/OFF;
   `economy_panel_test` só se o painel for tocado (hoje falha por BOM
   pré-existente).
5. **Provas:** 10/90/365 d ON com caracterização; OFF byte-idêntico;
   round-trip `N = K + (N−K)`; suíte C++ completa; QA independente; nenhum
   merge sem aceite do dono.

## 4. Decisões que precisam do orquestrador

1. **D1 — envelope doméstico.** O R6b conta só o degrau 2
   (`pop.maslow_spend[2]`, hoje 0 nas 5 nações) ou cria um `service_share` por
   nível para vida/luxo? Quais valores? Sem essa decisão, a demanda doméstica
   é zero e o setor fica só com B2B/governo/exportação.
2. **D2 — identidade da vaga.** `service_jobs_formal = Σ business.jobs` e
   `service_jobs` publicado = formal + legado (recomendado: elimina a dupla
   folha) ou `service_jobs` como alvo independente de demanda (texto literal
   do plano)? O primeiro muda o contrato de `service_jobs` e a UI; o segundo
   mantém a vaga fantasma.
3. **D3 — transição.** Opção A (legado com decadência por separação), B (EMA
   única) ou C (corte seco)? O legado é formal (pago) ou vira
   informal/subemprego (R6c/R6d)? O dia 0 fica intocado em todas, mas o custo
   fiscal/contábil muda.
4. **D4 — dependência de flip.** O R6b só pode ir a default ON depois de R6c
   (informalidade) e R6d (subemprego) absorverem a diferença? Se sim, o flip
   do R6b fica bloqueado até as duas; se não, aceitamos um salto de desemprego
   formal medido na primeira medição.
5. **D5 — agregação da demanda.** Só famílias, ou famílias + B2B + governo +
   exportação? A recomendação é total; sem B2B, frete/atacado/profissionais
   caem e o setor formal deixa de existir.
6. **D6 — liquidez.** Vaga só com caixa (buffer de 8 dias) ou vaga com atraso
   (C1) como hoje? A recomendação é só com caixa; o atraso fica para choque.
7. **D7 — save.** Persistir EMA por setor + legado (≈ 267 KB) ou só o legado e
   re-semear a EMA no load? Qual o custo aceitável e o versionamento (46
   mantido, bloco por presença)?
8. **D8 — critério de aceite.** Quais números re-baselinam: desemprego formal
   e ILO, comida (55 casos), falências de serviço, PIB? O R6b não é canal de
   comida; o portão de comida entra como “medir e declarar”, não como meta.
9. **D9 — ordem das sub-fases.** O texto do R6 diz a→b→c→d; a leitura deste
   diagnóstico é que b (R6b) **depende** de c/d para não gerar desemprego
   artificial. Confirmar se a ordem vira a→(b desenho)→c→d→b implementação, ou
   se b implementa atrás de flag e só flipa depois.

## 5. Critério de aceite desta leva (desenho)

- Diagnóstico com código e números reproduzíveis (§1; artefato em
  `G:/opengs_tmp/r6/r6b_diag.json`).
- Proposta cobre (a)–(i), com fórmulas, bordas, conservação, save e riscos.
- Nenhuma mudança de jogo, dado, save ou cena nesta leva. `git status` limpo
  exceto este documento.
- Commit só do `R6b_desenho.md`, com os trailers exigidos.
- A leva 2 só começa depois das decisões D1–D9.

## 6. Anexo — mapeamento Maslow → setores de serviço

`needs.json` (bens) e `services.json` (serviços) são catálogos separados. O
mapeamento já declarado é `services.json.sectors[].pop_share[basic/life/luxury]`
(estimativa de estrutura, `"source": "estimated:structure"`). O R6b usa esse
peso normalizado dentro do envelope do nível; não cria categoria nova.

| nível Maslow | categorias de bem (`needs.json`) | setores de serviço com peso no nível (`pop_share > 0`) |
|---|---|---|
| basic | food, clothing | os 17 setores domésticos com `pop_share[basic] > 0` (todos exceto `wholesale`, `freight_logistics`, `construction`) |
| life | protein, footwear, health, home, communication, leisure, transport | os 17 setores domésticos com `pop_share[life] > 0` (mesma exclusão) |
| luxury | status, tech, transport | os 17 setores domésticos com `pop_share[luxury] > 0` (mesma exclusão) |

O que o R6b acrescenta é o **dinheiro do nível** (`service_share`) e a
**quantidade** (`dinheiro / preço`), não um novo catálogo. Os setores
`wholesale`, `freight_logistics` e `construction` têm `pop_share = 0` em
todos os níveis; vivem de B2B/frete/obras e continuam fora do envelope
doméstico (entram na demanda total, D5).

## 7. Volta para revisão

Pontos que o orquestrador/QA devem atacar primeiro:

1. O degrau 2 ser zero nas 5 nações é um defeito do Maslow ou o desenho
   correto? Se for defeito, o R6b não pode depender dele sem corrigir o
   alocador (ou criar `service_share`).
2. A unificação `business.workers = service_jobs_filled` é obrigatória para
   conservação ou pode ficar para depois? Sem ela, o R6b repete a dupla folha.
3. A transição A (legado) é aceitável como “estado atual sustentado” ou o dono
   quer convergência mais rápida?
4. O R6b pode ser medido isolado (com desemprego formal subindo) ou só depois
   de R6c/R6d?
5. O portão de comida deve aparecer no aceite do R6b como “sem regressão
   medida” ou fica fora? A recomendação é fora, com medição declarada.

## 8. Implementação (leva 2, 03/12/2026)

Estado: **implementada atrás de flag, NÃO flipada**. `rework.services_demand`
tem default compilado e JSON `false`; o flip continua proibido nesta leva
(decisão D4), e o harness liga só por `--services-demand=1` /
`OGS_C1_SERVICES_DEMAND=1`.

### 8.1 Contrato e arquivos

- `data/definitions/economy/rework.json`: `"services_demand": false` + nota.
- `edge/definitions_loader.cpp`: lê a flag (default `false`) e publica em
  `get_rework_params`.
- Núcleo: `services_demand.h` (funções puras), `consumption.cpp` (envelope D1,
  `maslow_service_money`), `services.cpp` (`seed_services_demand`, V*/EMA),
  `labor.cpp` (D2/D3/D6 e as três correções do dia 0), `sim_types.h` /
  `world_state.h` / `sim_constants.h` (estado e constantes), `economy_sim.cpp`
  (contrato de leitura só no caminho ON).
- Save: `save/city.cpp` e `save_state.cpp` (bloco aditivo, §8.5).
- Teste C++: `tests/test_services_demand.cpp` + `CMakeLists.txt`.
- Harness: `tools/c1_world_ai_365.gd` e
  `tools/economy_save_load_roundtrip_test.gd` (`--services-demand=0/1`).

### 8.2 Matriz proxy D1 (declarada, não observada)

> **Substituída pelo dado ICP quando ON (04/12/2026):** ver §8.8. A matriz
> abaixo é o fallback declarado por grupo; com `services_demand` ON e o dado
> presente, a nação usa o `share_total` do ICP 2021.

O envelope doméstico usa a fração de serviço no orçamento discricionário
(degraus 2..4 do Maslow; comida e aluguel ficam fora porque o modelo não os
compra como serviço). Os cinco quintis de `allocate_maslow` são mapeados nos
quatro grupos ICP/COICOP; o topo repete HIC — nenhum quinto valor é inventado.

| quintil | grupo | fração agregada `T` |
| --- | --- | --- |
| Q1 (0–20%) | LIC | 0,30 |
| Q2 (20–40%) | LMC | 0,40 |
| Q3 (40–60%) | UMC | 0,50 |
| Q4 (60–80%) | HIC | 0,60 |
| Q5 (80–100%) | HIC (repete) | 0,60 |

Dentro do quintil, a matriz por degrau (`l = 2,3,4`) usa inclinação declarada
`kServicesShareSlope = 0,10` e offsets fixos `{-1, 0, +2}` em torno da média
ponderada do próprio dia:

```
mean      = Σ_l target_l / total * offset_l
share_l   = clamp(T + 0,10 * (offset_l - mean), 0, 1)
money_l   = share_l * target_l
```

Antes do clamp, `Σ_l money_l = T * Σ_l target_l`: o serviço compete com os bens
no MESMO orçamento (nada de renda nova) e o agregado do quintil reproduz a
constante do grupo. Os valores são **PROXY declarado** (mesmo padrão dos
`kInformalDefault*`); a pendência de dado real (ICP/COICOP por grupo de renda)
está registrada em §8.6. Nenhuma nação é tratada como observação.

Em 04/12/2026 a matriz proxy acima foi substituída pelo dado ICP 2021 (§8.8);
os valores ficam como histórico da leva 2.

### 8.3 As três correções do dia 0

1. **Semeadura pelo estoque de serviço.** No primeiro tick ON, a cascata de
   emprego recebe `vacancy_seed = V_posted + max(0, service_jobs − posted) ×
   power × mix`; o legado (já empregado no mundo de hoje) ocupa o slot. Sem
   isso, só os postos financiados seriam preenchidos e quase toda a força de
   trabalho cairia em desemprego no dia 0.
2. **Folha não entra 2× no dia 0.** No dia da semeadura, `assigned[][]` é
   zerado antes de `cascade_assign(pop.employed_by_level, vacancy)`, porque a
   renda de serviço é creditada explicitamente pela folha única (D2). Sem isso,
   a mesma folha entrava na cascata e no crédito explícito.
3. **`filled_by_slot` soma o estoque de serviço.** `max(0, service_jobs −
   posted) × power × mix × fill` entra nos preenchidos do slot; sem isso,
   `update_wages` via só as construções preenchidas, o salário-alvo explodia e
   a dívida de serviço dobrava ao dia (medido nos runs ON anteriores).

As três mudam o caminho ON; com a flag OFF nenhum desses ramos é executado.

### 8.4 Caracterização 10/90 (sem calibrar)

Baseline (R6a ON, `basket_split=1`, pessoas ON) e ON do R6b, mesmo comando
`c1_world_ai_365.gd`, banda de comida v2 (dias 2..N):

| métrica | R6a ON 10 d | R6b ON 10 d | R6a ON 90 d | R6b ON 90 d |
| --- | --- | --- | --- | --- |
| portão de comida v2 | 0/179 (legado 13) | **0/179 (legado 13)** | 27/179 | **25/179** |
| média do portão | 0,99996 | 0,99996 | 0,947085 | 0,948466 |
| mediana | 1,0000 | 1,0000 | 1,0000 | 1,0000 |
| falências | 0 | 0 | 0 | 0 |
| drift | −0,003502 | −0,003506 | +0,000793 | +0,003122 |
| violações | 0 | 0 | 0 | 0 |
| `trajectory_sha256` | `d5365133…` | `59ba136a…` | `f6feb1ef…` | `1ee8a66c…` |
| ILO global | 18,09% | 19,85% | 7,71% | **21,80%** |
| desemprego (UR) | 39,89% | 43,23% | 19,76% | **46,32%** |

ILO por grupo de renda no 90 d (ponderado por população; R6a ON → R6b ON):

| grupo | ILO antes | ILO depois | Δ |
| --- | --- | --- | --- |
| HIC | 7,84% | 37,15% | +29,31 p.p. |
| UMC | 7,49% | 27,61% | +20,12 p.p. |
| LMC | 7,22% | 14,28% | +7,06 p.p. |
| LIC | 10,52% | 13,32% | +2,80 p.p. |
| INX | 6,60% | 21,23% | +14,63 p.p. |
| **global** | **7,71%** | **21,80%** | **+14,09 p.p.** |

A informalidade global não muda (51,23% nos dois): o R6b não é o canal do R6c.

`service_jobs` por nação no 90 d (probe de serviço com a pipeline do c1;
OFF = mundo de hoje, ON = `services_demand=1`). O dia 0 é o mesmo nos dois
braços: USA 39.437.792; CHN 107.291.297; NGA 14.266.500; SGP 1.833.353;
BRA 24.717.315.

| nação | OFF 90 d | ON 90 d (publicado, fix 4) | formal | legado | V_posted |
| --- | --- | --- | --- | --- | --- |
| USA | 61.814.921 | 37.835.012 | 683.095 | 37.151.917 | 576.050 |
| CHN | 168.252.213 | 104.436.165 | 3.344.181 | 101.091.984 | 3.084.021 |
| NGA | 19.069.688 | 14.175.647 | 737.165 | 13.438.481 | 319.717 |
| SGP | 3.126.945 | 1.771.140 | 43.890 | 1.727.250 | 37.985 |
| BRA | 38.969.297 | 24.861.190 | 1.579.183 | 23.282.007 | 2.753.686 |

Leitura: o resíduo sai (o legado decai pela separação natural e não é
reposto), mas o setor formal (Σ `business.jobs`) é ~1–2 ordens de grandeza
menor que o estoque legado, e `V_posted` também é pequeno. O ON, sozinho,
transforma o absorvedor residual em desemprego; é exatamente a dependência
D4/D9 de R6c/R6d. Nada foi calibrado.

**Fix 4 (03/12/2026) — corrigido.** O ajuste residual de
`phase_accounting` (`sim_core.cpp:1559`) rodava com `services_demand` ON,
DEPOIS do `labor_day`, e puxava `city.service_jobs` de volta para
`service_supply`: a coluna “publicado” acima, o status e o campo do save eram o
valor pós-ajuste, não `formal + legado` (diferença pré-fix: USA +2.403.921;
CHN +6.420.902; NGA +492.708; SGP +136.471; BRA +1.420.804). O ajuste agora é
gateado por `services_demand::accounting_jobs`: com ON o publicado é
exatamente `formal + legado`; com OFF o ajuste residual de 10%/dia fica
intocado. Prova no ON 90 d (`r6b_fix4_svc90_on.json`): `publicado −
(formal+legado) = 0,000000` nas cinco nações; `formal`, `legado` e `V_posted`
são idênticos aos de antes (o fix só toca o publicado). Digests: OFF 10 d
segue `d5365133…`; ON 10 d segue `59ba136a…`; ON 90 d segue `1ee8a66c…` — o
hash canônico não inclui `service_jobs`, então a trajetória não muda. O
round-trip ON 31 mudou onde o campo é publicado/salvo: save `85015617…` →
`b2987fd7…` e status `fbbdbf32…` → `64dba8f9…`, com `load diff: nenhum`.
Suíte C++: **323/323 casos, 13.314 asserções, exit 0**
(`r6b_fix4_unit_tests.log`).

### 8.4b 365 d ON (desanexado, sem calibrar)

`trajectory_sha256 = f252016310aa41ea7edc9f9cf576fa3b81f07e9fd1968814255477b707787584`,
gate v2 **54/179** (média 0,882194, mediana 1,0000), **15 falências**
(baseline R6a: 13), drift +0,002141, 0 violações/0 travados, wall 732,0 s.
Artefato `G:/opengs_tmp/r6/r6b_on365.json`; log `.../r6b_on365.log` (a codepage
do console corrompe acentos; os números/hashes estão no JSON).

ILO no 365 d (R6a ON → R6b ON): global 7,72% → **28,54%**; HIC 5,32 → 46,73;
UMC 7,46 → 35,87; LMC 7,91 → 19,70; LIC 11,29 → 17,21; INX 6,06 → 35,74.
UR 18,73 → 55,73%; informalidade 47,54% nos dois. O horizonte longo confirma a
leitura do 90 d: o legado decai e o setor formal não o repõe; R6c/R6d são
necessários antes do flip. Nada foi calibrado.

Este run 365 é **PRÉ-fix 4** (fechou antes do gate do residual de
`phase_accounting`); os números acima não mudam com o fix porque o hash
canônico não inclui `service_jobs`, mas o campo publicado dele não é
`formal + legado`. Re-rodar 365 com o fix fica para a próxima leva.

### 8.5 Save e round-trip

Bloco aditivo por cidade, gravado só com ON e marcador `last_day >= 0`:
`version=1`, `demand_units_ema[20]`, `service_jobs_legacy`, `last_day`.
Derivados (V*, V_posted, formal) não vão ao save. Load antigo/ON novo semeia
pelo estado corrente; load com bloco nunca re-semeia.

| prova (31 = 30+1) | save | status |
| --- | --- | --- |
| ON (pessoas ON + `--services-demand=1`) | `b2987fd70209ac2784ebee82ea278d006819a6ee9a193960192f03e9f0d3a2b5` | `64dba8f94727ba9e54083120432eb4191f3151b6001d6490c5833a778069c059` |
| OFF (pessoas OFF) | `215745443c4f9d14974748b391cd1a9d4606b3742157c093169d337fe6cfa911` | `634fabfe418517661d38530e8177a4f8e03d4660d21600110d686dedfb375d8c` |

Os dois braços fecham `load diff: nenhum` e 0 diffs direto × split. No ON,
`load diff: nenhum` prova que o bloco aditivo viaja: o `to_dict()` do snapshot
antes do load é idêntico ao do mundo recarregado (se o bloco faltasse, o load
re-semearia a EMA e o legado e o diff apareceria). O save OFF é byte-igual aos
pins do R5g/R6a (`21574544…`/`634fabfe…`). Os digests ON acima são do fix 4
(publicado = `formal + legado`); antes do fix eram `85015617…`/`fbbdbf32…`.

Suíte C++ no HEAD commitado: **323/323 casos, 13.314 asserções, exit 0**
(`sim_unit_tests.exe` reconstruído; o binário das 15:31 era ANTERIOR ao último
fix de `labor.cpp` das 15:34, então foi recompilado antes da prova; o fix 4
acrescentou 1 caso e 10 asserções).

### 8.6 Pendências

- **365 d ON:** concluído; ver §8.4b (54/179, 15 falências, `f2520163…`,
  drift +0,002141). Sem calibrar.
- **Residual de `phase_accounting`:** corrigido no fix 4 (03/12/2026); ver
  §8.4 (publicado = formal + legado; OFF 10 d segue `d5365133…`).
- **Dado real do D1:** resolvido em §8.8 (ICP 2021 `share_total`, 161/179
  nações; fallback = mediana do grupo). A matriz §8.2 fica como histórico; a
  separação público/privado das rubricas `actual` segue pendente → R8.
- **Flip:** proibido até R6c (informalidade endógena) e R6d (subemprego D4)
  absorverem a diferença; o ON 90 d mede ILO global 21,80% vs 7,71% do
  baseline.
- **Comida:** 25/179 no ON 90 d (27/179 no R6a); o R6b não é canal de comida —
  medir e declarar, não calibrar.

### 8.7 Reprodução

Artefatos em `G:/opengs_tmp/r6/` (`r6b_on10_v3.json`, `r6b_on90.json`,
`r6b_svc90_on.json`, `r6b_svc90_off.json`, `r6b_rt_on31.log`,
`r6b_rt_off31b.log`, `r6b_head_unit_tests.log`; fix 4: `r6b_fix4_off10.json`,
`r6b_fix4_on10.json`, `r6b_fix4_on90.json`, `r6b_fix4_svc90_on.json`,
`r6b_fix4_rt_on31.log`, `r6b_fix4_unit_tests.log`), sempre sob
`G:/opengs_tmp/opengs_godot_test.lock` via `run_locked.ps1`:

```powershell
# OFF 10 d (fix 4: compara o digest d5365133)
powershell -NoProfile -File G:\opengs_tmp\r6\run_locked.ps1 -Extra `
  "--headless --path G:/projetos/opengs-wt-r6 --script res://tools/c1_world_ai_365.gd -- --days=10 --r5-diag --out=G:/opengs_tmp/r6/r6b_fix4_off10.json"
# ON 90 d
powershell -NoProfile -File G:\opengs_tmp\r6\run_locked.ps1 -Extra `
  "--headless --path G:/projetos/opengs-wt-r6 --script res://tools/c1_world_ai_365.gd -- --days=90 --r5-diag --r3-diag --services-demand=1 --out=G:/opengs_tmp/r6/r6b_fix4_on90.json"

# round-trip ON 31 = 30+1
powershell -NoProfile -File G:\opengs_tmp\r6\run_locked.ps1 -Extra `
  "--headless --path G:/projetos/opengs-wt-r6 --script res://tools/economy_save_load_roundtrip_test.gd -- --days=31 --save-at=30 --people-cohorts=1 --people-maslow=1 --people-tfr=1 --people-employment=1 --people-education=1 --people-migration=1 --r5g-income-groups=1 --services-demand=1"

# suíte C++ (sem lock de Godot)
G:\opengs_tmp\r6\build-unit-tests\sim_unit_tests.exe
```

### 8.8 Dado ICP plugado (04/12/2026)

Estado: **plugado atrás de `rework.services_demand`; sem flip.** O envelope D1
deixou o proxy por quintil e passou a usar a participação de serviços no consumo
da **nação**, do ICP 2021 (World Bank DataBank). Commits: `4d96c411` (dado),
`a210cb80` (loader + fallback + guarda), `543b7fbc` (envelope por nação com
alpha) e `94fef1b4` (harness RT recarrega definições estáticas). O caminho OFF
continua idêntico; a leitura só acontece no ON.

**Dado e loader.** `data/definitions/economy/service_consumption_shares.json`
(builder `tools/data_pipeline/build_service_consumption.py`) traz sete rubricas
COICOP de serviço — transporte, comunicação, recreação/cultura, educação,
restaurantes/hotéis, saúde e serviços diversos — com `share_total` por nação no
consumo (`actual individual consumption`, AIC). **161/179** nações têm linha; 18
ficam sem dado (AFG, BHS, BRB, CUB, ERI, HTI, IRN, LBY, MMR, PNG, PRK, SAH, SLB,
TKM, TLS, VEN, XKX, YEM). `EconomySim::set_service_consumption_shares` +
`get_service_consumption_shares_info` (`economy_sim.cpp`/`.h` e
`edge/definitions_loader.cpp`) leem `nations.<tag>.share_total` (aceitam `share`
e número direto por compatibilidade), só valor finito em [0, 1]; entrada
inválida é ignorada e dicionário vazio/malformado é no-op. O mapa vira
**definição estática** no `WorldState` (não entra no save) e
`SimCore::nation_service_share` é o único leitor, no caminho ON.

**Fallback declarado (mediana ICP do grupo).** Nação sem linha cai no fallback
do grupo de renda; INX/desconhecido/sem grupo cai na mediana geral. Os valores
são a mediana ICP 2021 (precisão do JSON entre parênteses):

| grupo | fallback | mediana ICP 2021 | proxy anterior |
| --- | --- | --- | --- |
| LIC | 0,375 | 0,374544 | 0,30 |
| LMC | 0,508 | 0,507903 | 0,40 |
| UMC | 0,565 | 0,564649 | 0,50 |
| HIC | 0,604 | 0,603624 | 0,60 |
| INX/ausente | 0,555556 | mediana geral (n=161) | — |

`kServicesShareSlope = 0,10` permanece (básico < conforto < luxo); os
`kServicesShare*` deixam de ser proxy de quintil e passam a ser fallback por
grupo.

**Guarda anti-silêncio.** `core/economy/economy.gd`
(`_verify_service_consumption_shares_load`): com `rework.services_demand` ON,
arquivo ausente/vazio ou contagem carregada diferente da esperada dispara
`push_error` explícito ("o envelope D1 usaria o fallback do grupo em silêncio");
com a flag OFF a carga é inerte (nenhum erro). O harness `c1_world_ai_365.gd` e
o teste round-trip carregam o dado antes do mundo e imprimem
`[c1]/[rt] R6b ICP 2021: 161 nacoes com share_total`.

**Envelope por nação com alpha.** Para cada quintil, `target[3]` é o orçamento
dos degraus 2..4 e `aggregate` é o share da nação (dado ou fallback). A
inclinação Maslow vira desvio em torno da média do dia e é comprimida por
`alpha ∈ [0, 1]` quando o clamp apertaria:

```
dev_l   = 0,10 × (offset_l − mean),  offset = {−1, 0, +2}
alpha   = min(1, min_l {(1−aggregate)/dev_l se dev_l>0; aggregate/−dev_l se dev_l<0})
share_l = aggregate + alpha × dev_l   (por construção em [0, 1])
money_l = share_l × target_l
```

Como `Σ_l dev_l × target_l = 0`, a soma continua exatamente
`aggregate × Σ_l target_l` mesmo com compressão: o serviço compete com os bens
no MESMO orçamento (nada de renda nova) e o agregado da nação reproduz o
`share_total`. Comida e aluguel ficam fora (não são comprados como serviço).
Detalhe em `services_demand.h`.

**Fix do harness RT (`94fef1b4`).** `set_income_groups` e
`set_service_consumption_shares` saíram de `_make_world` e entraram em
`_load_chains`, chamado tanto pelo mundo direto quanto pelo restaurado, **antes**
do `from_dict` (o load não traz definições estáticas do save; o envelope D1 lê o
share todos os dias). Sem isso, a cadeia restaurada rodava o dia seguinte sem o
mapa ICP e a comparação direto × split não media o mesmo mundo. Prova: RT ON
31 = 30+1 (com o dado ICP) `save=860167f8…`/`status=6c0f5296…`, `load diff: nenhum`
(`r6b_icp_rt_on31b.log`; o log mostra as três cargas — direto, split e
restaurado). OFF segue nos pins `21574544…`/`634fabfe…` (o dado é inerte com a
flag OFF).

**90 d: calibração C sem ICP (`d254fe5a`) × com ICP (`06580bd0`).** Mesmo
comando do `c1` (`--days=90 --r5-diag --r3-diag`, pessoas ON, b+c+d+invest),
banda de comida v2, sob o lock. O braço C é a calibração publicada em
`FB_desenho.md` §8.6; o braço ICP é o mesmo caminho com `--services-demand=1` e
o arquivo de shares.

| métrica | C90 `d254fe5a…` | ICP 90 `06580bd0…` | Δ |
| --- | --- | --- | --- |
| formais de serviço (5 nações) | 1.118.707 | 1.032.386 | −86.321 (−7,7%) |
| ILO global (ponderado por população) | 18,891% | 18,891% | 0,000 p.p. |
| informalidade global | 57,76% | 57,76% | 0,00 p.p. |
| `budget_low` (D-FB-16, 5 nações) | 1.390 | 1.433 | +43 |
| capex (5 nações) | 5.259.160 | 4.843.670 | −415.490 (−7,9%) |
| comida v2 | 26/179 | 26/179 | 0 |
| falências / violações | 0 / 0 | 0 / 0 | — |
| drift (max diário) | −0,002425 (0,004655) | −0,002602 (0,004655) | −0,000177 |
| `trajectory_sha256` | `d254fe5a…` | `06580bd0…` | — |

Shares do dado por nação (o proxy anterior do grupo entre parênteses): USA
0,606318 (0,60), CHN 0,593292 (0,50), NGA 0,534020 (0,40), SGP 0,764734 (0,60),
BRA 0,523337 (0,50). No formal por nação o sinal é misto: USA 61.056 → 57.097;
CHN 632.199 → 619.462; NGA 90.961 → 91.416; SGP 20.231 → 25.011; BRA 314.261 →
239.399. Nascimentos 452 → 441; `money_end` 6.539,01 M → 6.537,85 M
(−1,16 M). A média simples de ILO das cinco nações é 23,991% nos dois braços
(BRA 22,887% → 22,886% no arredondamento).

**Achado declarado.** Subir o share de demanda quase não moveu o formal em
90 d: nas cinco nações o líquido é **−86.321 formais (−7,7%)**, com sinais
mistos, e ILO/informalidade globais ficaram idênticos (18,891%/57,76%). O
`capex` caiu 7,9% e `budget_low` subiu 1.390 → 1.433: **o gargalo segue no
orçamento de investimento**, não no share de demanda. É leitura para a síntese
do flip (junto de R6c/R6d e FB b1), não calibração. A separação público/privado
das rubricas `actual` (saúde, educação, recreação/cultura e serviços diversos)
não existe no ICP público e **não foi inventada**: fica para o R8
(fiscal/público-privado).

**365 d: ICP (`96725787`) × calibração C (`174e81dc`).** Mesmas flags e
defaults do braço C (`fb1_cal_run365.ps1` e `r6b_icp_run365.ps1` diferem só no
`--out`), sob o lock; artefato `G:/opengs_tmp/r6/r6b_icp_on365.json`, wall
724,7 s. O run fechou completo (`days=365`, `final_day=365`; o primeiro disparo
morreu com a máquina dormindo e foi descartado).

| métrica | C365 `174e81dc…` | ICP 365 `96725787…` | Δ |
| --- | --- | --- | --- |
| comida v2 | 52/179 (média 0,881653) | 54/179 (média 0,879255) | +2 |
| falências de planta | 10 | 15 | +5 |
| falências de serviço | 2.709 | 2.738 | +29 |
| drift (max diário) | +0,004371 (0,005443) | +0,003353 (0,005652) | −0,001018 |
| ILO global (ponderado por população) | 5,478% | 5,490% | +0,012 p.p. |
| informalidade global | 89,961% | 89,939% | −0,022 p.p. |
| `money_end` | 6.583.563.124,28 | 6.576.890.083,48 | −6.673.040,80 |
| violações / travados | 0 / 0 | 0 / 0 | — |
| `trajectory_sha256` | `174e81dc…` | `96725787…` | — |

Leitura: no horizonte longo o share de demanda também quase não move o
ILO/informalidade (5,478% → 5,490% e 89,961% → 89,939%); o sistema satura no
equilíbrio de R6c/R6d (`u(1−inf)/L`), como já registrado no 365 b+c. O custo
aparece na margem: comida 52 → 54, falências de planta 10 → 15 e de serviço
2.709 → 2.738, com drift menor. Por grupo, a maior variação é HIC (ILO
5,963% → 6,138%; informalidade 88,342% → 88,038%); UMC/LMC/LIC/INX ficam dentro
de ±0,06 p.p. de ILO. Por nação: USA 5,400% (igual), CHN 5,442 → 5,449, NGA
5,359 → 5,372, SGP 5,389 → 5,394, BRA 5,655 → 5,624. O achado do 90 d se
sustenta: **o gargalo segue no orçamento de investimento**, não no share de
demanda; a diferença de longo prazo é de composição/margem, não de alavanca de
emprego formal.
