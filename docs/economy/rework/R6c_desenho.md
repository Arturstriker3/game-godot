# R6c — informalidade endógena (leva 1: desenho)

> **Status:** leva 1 (desenho) concluída em 03/12/2026. **Nenhuma mudança de
> jogo, dado, save ou cena.** Worktree `G:/projetos/opengs-wt-r6`, branch
> `rework/r6-trabalho`, HEAD `ef5e681c`. Flag futura
> `rework.informality_endogenous` (default **false**, sem implementação nesta
> leva). Artefato do diagnóstico: `G:/opengs_tmp/r6/r6c_diag.json`.
>
> Objetivo: o absorvedor que falta ao R6b. A caracterização do R6b (§8.4/§8.4b)
> mostrou que, com `services_demand` ON, o ILO sobe a 21,80% em 90 d e 28,54%
> em 365 d (HIC 37,15% / 46,73%) porque o excedente do legado em decadência vira
> **desemprego aberto**. No mundo real esse excedente vira **trabalho informal
> com renda menor**, não desemprego. O R6c é esse canal.
>
> Doutrina aplicada (registrada no `R6_plano.md`): realismo = âncora do dia 0 +
> banda de sanidade; depois quem manda são os mecanismos do jogo e o player. É
> um jogo, não uma planilha a reproduzir — aproximação na média é o alvo, nunca
> aderência diária a dado.

## 0. Escopo e não-objetivos

**Dentro:** tornar `informal_share` endógena (transição desempregado→informal
com duração, informal→formal pela formalização existente), declarar a renda
informal e sua fonte conservada, o custo de formalização, a medição ILO, o save
aditivo, as bordas e as decisões.

**Fora:** implementar o canal (leva 2), subemprego D4 (R6d), o flip do R6b
(continua proibido), comida (o R6c não é canal de comida), fiscal nacional /
alíquota de folha (gancho futuro, R8), comércio exterior, energia.

## 1. Diagnóstico

### 1.1 O que existe hoje (código exato)

1. **Semente (R5g).** `nation_informal_base` (`informality.cpp:127-156`):
   dado ILOSTAT de `informality.json` por nação; se ausente, proxy declarado
   por grupo de renda do Banco Mundial — `kInformalDefaultHic = 0,13`,
   `Umc = 0,35`, `Lmc = 0,55`, `Lic = 0,82` (`sim_constants.h:1140-1143`); se
   o grupo também falta, a âncora de renda legada. `seed_informality`
   (`informality.cpp:166-193`) reparte a base entre os quintis pelo gradiente
   `kInformalQuintileGradient = {1,55; 1,30; 1,00; 0,75; 0,45}` — a média
   ponderada reproduz exatamente a base. O interior usa
   `kRegionInformalRuralFactor = 1,15`.
2. **Formalização mensal.** `formalize_informality` (`informality.cpp:223-265`),
   chamada na cadência A6 (`strata.cpp:742-747`, mensal):
   `target = share × (1 − driver)`, com
   `driver = 0,35·income_index + 0,25·education_above + 0,20·infra +
   kFormalizationEnforcement (hoje 0)` e
   `share += (target − share) × kInformalFormalizationRate` (0,02/mês). O canal
   **não olha desemprego nem demanda**; ele só reduz a informalidade.
3. **Medição ILO (R5d).** `unemployment_ilo_rate`
   (`employment.h:72-80`): `u_ilo = u × (1 − inf) / L`. O comentário do R5d é
   explícito: dos trabalhadores sem vaga formal (`unemployed`), a fração
   `informal_share` é absorvida pelo setor informal; o resto é desemprego ILO.
   Informal **não** é desempregado.
4. **Matching (R5d).** `kMatchRateMonth = 0,75`, `kSeparationRateMonth = 0,02`
   (`employment.h:40-41`), aplicados linearmente em 30 dias. O pêndulo contrata
   dos `unemployed` para as vagas abertas e separa `sep_day × employed` por dia.
5. **Legado do R6b.** `services_demand` ON separa o estoque de serviço em
   `service_jobs_formal = Σ business.jobs` e `service_jobs_legacy`
   (`services.cpp:395-396`); o legado decai por
   `legacy_after_separation` (`services_demand.h:154-160`) a
   `kSeparationRateMonth/30` por dia e **não é reposto**. O separado do legado
   vira `unemployed` e só pode ser re-contratado por `V_posted` (a vaga
   financiada) ou pelas vagas de construção. O legado é um **estoque de
   trabalhadores**, não uma vaga (`labor.cpp:466-523`).
6. **Serviço informal (B7).** `compute_informal_services`
   (`informality.cpp:271-358`): trabalhadores = Σ (força × peso do quintil ×
   `informal_labor_share`) × `kInformalServiceEmploymentShare` (0,60); demanda =
   `pop.service_spend × share`, com `share` função do preço relativo e do
   desemprego (`informality.cpp:309-323`); preço = formal ×
   `kInformalPriceDiscount` (0,60); receita creditada aos informal pela renda
   informal, limitada por `service_liquidity()` (sem criar dinheiro).
7. **Renda informal (B7).** `compute_strata_market` (`strata.cpp:65-98`):
   `informal_factor = (1 − inf) + inf × kInformalWagePenalty (0,75)`; a folha
   total **não muda** — o peso do quintil é renormalizado e
   `informal_income[s] = stratum_wage[s] × inf × 0,75 / informal_factor`. Ou
   seja: a renda informal já é uma **redistribuição declarada da folha**, não
   dinheiro novo.

### 1.2 Run 90 d ON instrumentado

Run só leitura, pipeline do `c1_world_ai_365.gd` (flags de pessoas ON do
`rework.json`), `services_demand=true` forçado no harness, 91 ticks (1 dia de
semeadura + 90 dias de dinâmica; janela **dia 1 → dia 91**). 109 cidades-alvo
(USA/CHN/NGA/SGP/BRA). Sob o lock global, script
`G:/opengs_tmp/r6/r6c_diag.gd`, artefato `G:/opengs_tmp/r6/r6c_diag.json`,
log `G:/opengs_tmp/r6/r6c_diag.log`. Conservação:
`money_start = 6.554.910.216,587`, `money_end = 6.578.828.633,933`,
drift `+0,003649`, **0** violações de invariante. O ILO calculado por pool
bate com o `unemployment_ilo` do status nacional (mesma fonte, `employment.h`).

### 1.3 Números

**Estoque e fluxo (dia 1 → dia 91; pessoas):**

| nação | L | E d1 | E d91 | ΔE | U d1 | U d91 | ΔU | UR d1 | UR d91 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| USA | 64.606.755 | 39.470.219 | 37.184.079 | **−2.286.139** | 25.096.638 | 27.422.676 | **+2.326.038** | 38,87% | 42,45% |
| CHN | 176.652.990 | 106.319.097 | 100.022.400 | **−6.296.697** | 71.249.974 | 76.630.591 | **+5.380.617** | 40,13% | 43,38% |
| NGA | 20.000.649 | 9.627.676 | 9.113.067 | **−514.609** | 10.151.845 | 10.887.582 | **+735.737** | 51,33% | 54,44% |
| SGP | 3.267.805 | 1.821.338 | 1.716.665 | **−104.673** | 1.416.062 | 1.551.139 | **+135.077** | 43,74% | 47,47% |
| BRA | 40.850.273 | 24.807.335 | 23.369.854 | **−1.437.482** | 15.774.822 | 17.480.419 | **+1.705.598** | 38,87% | 42,79% |

**Legado, matching e o que sobra:**

| nação | legado d1 | legado d91 | separações do legado (90 d) | separações totais (90 d) | contratações formais implícitas | `sep − hires` | `V_posted` d91 | formal d91 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| USA | 39.423.752 | 37.127.149 | 2.296.603 | 2.299.714 | **13.574** | 2.286.139 | 583.440 | 683.541 |
| CHN | 107.273.747 | 101.024.589 | 6.249.158 | 6.190.326 | **−106.371** | 6.296.697 | 3.172.409 | 3.352.572 |
| NGA | 14.260.243 | 13.429.522 | 830.721 | 562.483 | **47.874** | 514.609 | 314.560 | 737.165 |
| SGP | 1.832.871 | 1.726.099 | 106.773 | 106.134 | **1.461** | 104.673 | 38.104 | 43.890 |
| BRA | 24.705.699 | 23.266.486 | 1.439.213 | 1.445.467 | **7.985** | 1.437.482 | 2.768.461 | 1.579.183 |

`contratações formais implícitas = ΔE + separações naturais do dia`
(`sep_day × employed`, `sep_day = 0,02/30`); é o que o pêndulo consegue
re-contratar (inclui reposição de vagas de construção). Valores negativos
(CHN) indicam demissões extras (crise/fechamento) acima da separação natural:
o matching **não** repõe o legado. O NGA tem `separações do legado > separações
totais` porque o estoque de vagas legadas (14,26 M) é maior que o emprego
efetivamente preenchido (9,63 M): o rótulo do legado superestima os
trabalhadores. Está declarado aqui e é uma borda do R6b, não do R6c.

**ILO e informalidade (R5d; `informal` é o desconto, não desemprego):**

| nação | inf d1 | inf d91 | ILO d1 | ILO d91 | sem R6c, 365 d (R6b global) |
|---|---:|---:|---:|---:|---:|
| USA | 13,00% | 12,41% | 33,82% | **37,18%** | 28,54% (global) |
| CHN | 35,00% | 33,73% | 26,08% | **28,75%** | 28,54% (global) |
| NGA | 80,58% | 78,98% | 9,99% | **11,47%** | 28,54% (global) |
| SGP | 13,00% | 12,41% | 38,05% | **41,58%** | 28,54% (global) |
| BRA | 36,50% | 35,26% | 24,69% | **27,71%** | 28,54% (global) |

### 1.4 O que os números dizem

1. **O desemprego do ON não é um fluxo novo: é o resíduo exposto.** No dia 1
   (pós-semeadura) o ON já está em 38,9% (USA), 40,1% (CHN), 51,3% (NGA),
   43,7% (SGP) e 38,9% (BRA). O mundo OFF parte do mesmo ponto e *cresce* o
   resíduo até 91% de emprego em 90 d (USA `E = 58,7 M`); o ON congela o legado
   e o deixa decair. O ON não "cria" 25 M de desempregados: ele **revela** que
   o resíduo contábil do mundo antigo era o absorvedor fictício.
2. **O matching formal absorve quase nada.** Em 90 d, as contratações
   implícitas são 13,6 mil (USA), −106 mil (CHN), 47,9 mil (NGA), 1,5 mil (SGP)
   e 8,0 mil (BRA) contra 2,30 / 6,25 / 0,83 / 0,11 / 1,44 milhões de
   separações. O legado não é vaga (R6b D3), então a separação do legado não
   abre vaga; o pêndulo só repõe as vagas de construção (153 mil no USA) e o
   `V_posted` financiado (0,58 M no USA). **O matching não é o absorvedor.**
3. **A informalidade hoje *cai*, não sobe.** `formalize_informality` reduz
   `inf` (USA 13,00→12,41; CHN 35,00→33,73; BRA 36,50→35,26), o que **aumenta**
   o ILO. O R6c não pode ser só "manter a semente": ele precisa gerar fluxo
   informal **maior** que o arrasto da formalização para o ILO cair.
4. **O estoque a absorver tem dois componentes.** (i) O **estoque inicial**
   exposto no dia 1 (U d1: 25,1 M USA; 71,2 M CHN; 10,2 M NGA; 1,42 M SGP;
   15,8 M BRA) — o resíduo que o mundo antigo chamava de emprego. (ii) O
   **fluxo novo** de separações do legado (2,30 / 6,25 / 0,83 / 0,11 / 1,44 M em
   90 d, mais em 365 d). O R6c precisa tratar os dois: o estoque inicial é um
   artefato de transição (aposentadoria declarada); o fluxo segue a curva de
   duração.
5. **O ILO do R5d satura.** `u(1−inf)/L` com `u/L ≈ 0,42` e `inf = 1` dá 0; mas
   para o USA voltar à banda ILOSTAT (~8%) é preciso `inf ≈ 0,81`, o que exige
   ~19 M de absorvidos (~78% dos verdadeiramente desempregados). A fórmula é
   uma **medição** calibrada para `u` baixo; em `u` alto ela precisa do estoque
   explícito para auditoria (decisão D-R6c-5). O R6c mantém a fórmula, mas
   publica o estoque.

## 2. Proposta (a–k)

### (a) Transição desempregado → informal e informal → formal

**Estoque inicial (transição declarada).** No primeiro mês com a flag ON, o
estoque de `unemployed` do dia 1 é dividido em `informal_stock` (já absorvido,
`inf0 × U`) e `truly_unemployed` (`(1 − inf0) × U`). A parte
verdadeiramente desempregada é **aposentada em 12 meses**: 1/12 por mês vira
informal. Não é uma duração inventada: é a **rampa declarada de transição** do
resíduo que o mundo antigo mantinha como "emprego". O dia 0 continua intocado
(o mundo não muda; só a classificação do resíduo muda ao longo de 12 meses).

**Fluxo novo (curva de duração).** Cada separação nova entra na faixa de
duração `0–3 meses` e sofre uma taxa mensal de conversão crescente com a
duração:

```
h(d) = 0                         se d < 3 meses
h(d) = min(0,40; 0,04 × (d − 3)) se d ≥ 3 meses     (por mês)
```

com `d` = meses sem vaga formal. Valores: `d=4: 0,04`; `d=6: 0,12`;
`d=9: 0,24`; `d=12: 0,36`; `d≥13: 0,40`. Faixas de duração no estado:
`{0–3, 3–6, 6–12, 12+}` meses; a conversão é aplicada por faixa, na cadência
mensal (A6), antes da formalização. A curva é **declarada e calibrável**
(não é dado observado); a justificativa é qualitativa: no começo o trabalhador
procura vaga formal; com a duração, a renda some e a informalidade vira a saída.

**Informal → formal.** Dois canais, ambos já existentes:
1. `formalize_informality` continua rodando todo mês (drivers de renda,
   escolaridade, infra). O R6c **acrescenta** ao driver um termo de demanda
   formal (`demand_signal`, §d) e um termo de custo (§c).
2. O pêndulo do R5d contrata dos `unemployed` quando `V_posted`/vagas de
   construção abrem. O R6c reduz o `informal_stock` proporcionalmente aos
   `hires` (mesma fração do pool), de modo que quem entra no formal sai do
   informal. A ordem é determinística: conversão → formalização → contratação
   do dia (ou a ordem que o tick já usa; declarar e testar).

**Por que não converter tudo no dia 0.** O dia 0 = estado atual (doutrina do
R6b): o estoque não salta. A rampa de 12 meses e a curva de duração são
declaradas e dão ao jogador/observador um caminho, não um corte seco.

### (b) Renda informal: fração do salário e de onde sai o dinheiro

**A renda já existe e é conservada.** `kInformalWagePenalty = 0,75`
(`sim_constants.h:1175-1177`) é a fração da renda formal do mesmo quintil que o
informal recebe; a folha total **não muda** — o peso do quintil é renormalizado
(`strata.cpp:81-98`). O R6c **mantém 0,75**: está dentro da faixa da literatura
(0,5–0,8) e é um número já declarado no projeto; trocar por 0,5–0,6 seria um
número novo sem fonte. A decisão D-R6c-3 registra a alternativa.

**A demanda que paga o serviço informal é o envelope doméstico D1.** O B7 já
faz: as famílias desviam uma fatia de `pop.service_spend` para o serviço
informal mais barato (`kInformalPriceDiscount = 0,60`), e a receita realizada
vai aos trabalhadores informais, limitada por `service_liquidity()`
(`informality.cpp:304-357`). É transferência, não emissão: o dinheiro sai do
gasto das famílias (já debitado em `phase_income`) e chega aos informais;
`money_total` fecha.

**A cobertura do D1 é pequena — declarado, não escondido.** No run, o envelope
doméstico é `service_spend` de 244.677/dia (USA), 277.853 (CHN), 24.626 (NGA),
10.077 (SGP) e 122.547 (BRA), contra uma folha formal de serviço de
`service_jobs_formal × service_wage` (683.541 × 2,686 ≈ 1,84 M/dia no USA). A
fatia informal do D1 (base 0,20, até o teto 0,75 com desemprego alto) paga uma
fração pequena do serviço; ela **não** sustenta uma renda de 0,75 do formal
para dezenas de milhões de informais. A renda da massa informal vem, portanto, da
**renormalização da folha** (§ acima), não do D1. O D1 é a demanda do **serviço
informal** (mercado dual), não a folha de toda a informalidade. Isso está
declarado para não prometer o que o caixa não paga: nenhum número novo é
inventado e nenhum dinheiro é criado.

Se o dono quiser que o D1 pague mais, o caminho é aumentar o envelope de
serviço (matriz `service_share` do R6b, hoje proxy 0,30–0,60) — o que desloca
consumo de bens para serviços e exige re-baseline próprio. Fica como opção
futura (D-R6c-4).

### (c) Custo de formalização: o que é hoje e como vira alavanca

Hoje o driver é `0,35·renda + 0,25·escolaridade + 0,20·infra + enforcement
(0)` e a velocidade é `kInformalFormalizationRate = 0,02/mês`. O "custo" não é
explícito; ele está embutido no alvo `share × (1 − driver)`. O R6c propõe:

```
driver = 0,35·renda + 0,25·escolaridade + 0,20·infra + enforcement
       + kFormalizationDemand × demand_signal
       − kFormalizationCost × formalization_cost
```

- `demand_signal = clamp(V_posted / max(V*, ε), 0, 1)` (ou o gap de emprego
  formal; declarar a forma). Quando a demanda formal reabre, formalizar rende
  mais e o alvo sobe.
- `formalization_cost` é **0 hoje** (não há fiscal nacional). Quando o imposto
  de folha existir (R8 / fase fiscal), ele entra aqui: alíquota de folha +
  custo administrativo reduzem o alvo. O gancho já está registrado no
  `R6_plano.md` ("Informalidade ↔ base fiscal ↔ previdência").
- `kFormalizationDemand` e `kFormalizationCost` são **declarados** (defaults a
  aprovar; começar em 0,10 e 1,0 é uma proposta, não um dado).

Assim o custo de formalização vira uma **alavanca de política** (fiscal,
fiscalização, infra) e não uma constante escondida.

### (d) Resposta ao desemprego e à demanda (canal `informality.cpp`)

O canal esboçado (`compute_informal_services`) já reage a preço relativo e
desemprego na **demanda** (`share`, `informality.cpp:309-323`), mas não muda a
**oferta** de trabalho informal. O R6c estende o módulo com:

```
informal_stock[s]      += conversões do mês (curva) + rampa do estoque inicial
informal_stock[s]      -= formalizações e contratações do mês (proporcional)
informal_labor_share[s] = informal_stock[s] / unemployed[s]   (medição ILO)
informal_service_workers = Σ_s informal_stock[s] × kInformalServiceEmploymentShare
```

- **Desemprego:** quanto maior `u` e a duração, maior a conversão; o estoque
  informal cresce e o ILO cai (via `1 − inf`).
- **Demanda:** `demand_signal` (V_posted/V*) aumenta a formalização; o
  `compute_informal_services` continua respondendo ao `service_spend` e ao
  desemprego na demanda de serviço informal.
- **Preço:** o preço informal continua `formal × 0,60`; a renda por trabalhador
  é a renormalização (0,75) e a receita D1 realizada.

O canal é mensal para a transição (evita ruído diário) e diário para o serviço
informal (como hoje). Determinismo: ordem fixa estrato → faixa; nenhuma
iteração sobre hash.

### (e) Medição: ILO continua `u × (1 − inf) / L`

Informal **não** é desempregado. A métrica do R5d é mantida:
`u_ilo = u × (1 − inf) / L`, com `inf` agora endógeno. O status publica, no
caminho ON, além do ILO: `informal_stock` (por estrato), `truly_unemployed`
(`u − informal_stock`), as faixas de duração e a rampa restante. Nada disso
alimenta o tick (medição pura), como no R5d.

**Projeção analítica com os números do diagnóstico.** Cenário central:
rampa de 12 meses do estoque inicial + curva `h(d)` acima; formalização
existente descontada pelo arrasto medido (`inf` d1→d91 / 3 por mês); fluxo novo
= 2%/mês do legado remanescente. `L` constante; sem contratação formal (o run
mostrou que ela é ~0). Resultado por nação:

| nação | ILO d91 sem R6c | ILO 90 d com R6c (central) | ILO 365 d com R6c (central) |
|---|---:|---:|---:|
| USA | 37,18% | **29,00%** | **10,72%** |
| CHN | 28,75% | **23,47%** | **11,56%** |
| NGA | 11,47% | **12,26%** | **14,81%** |
| SGP | 41,58% | **31,64%** | **9,96%** |
| BRA | 27,71% | **22,17%** | **11,44%** |

Sensibilidades (mesma rampa, outra curva/semente): com a semente "tudo novo"
(sem rampa; o estoque inicial entra na faixa 0–3 e só converte depois da
carência de 3 meses), o 90 d fica praticamente igual ao sem R6c (37,41%) e o
365 d cai a 13,05% (USA); com a semente "tudo 12+ meses" (limite superior), o
90 d já cai a 7,10% (USA) e o 365 d a 6,12%. A faixa é larga de propósito: a
semente da duração é uma **decisão** (D-R6c-1), não um dado.

Leitura: o R6c **não fecha o ILO de 90 d** sozinho (USA 37,2→29,0; SGP
41,6→31,6) porque a rampa e a carência de 3 meses seguram a conversão; ele
**fecha boa parte em 365 d** (USA →10,7; SGP →10,0; CHN →11,6; BRA →11,4). O
NGA (LIC, `inf` já 0,79) **não melhora**: o 365 d com R6c fica em 14,8%, acima
do 90 d sem R6c (11,5%), porque o fluxo novo do legado entra mais rápido do que
a curva converte. São dois achados para o orquestrador:
(i) 90 d provavelmente exige R6d (subemprego) ou uma rampa/curva mais rápida;
(ii) LIC não é o alvo do R6c — o ILO dele já é baixo e a informalidade já é
alta; o ganho global vem de HIC/UMC.

### (f) Dia 0 = semente do R5g intacta

No primeiro tick ON, `informal_stock = inf0 × U` e `informal_labor_share` =
semente do R5g (dado ILOSTAT > proxy de grupo > âncora). Nada muda no dia 0; a
rampa e a curva só começam no mês seguinte. O cenário sintético
(`world_mode = false`) continua sem dado de nação e com informalidade 0
(ausência explícita), como hoje (`informality.cpp:170-172`).

### (g) Flag, save aditivo e marcador

- `data/definitions/economy/rework.json`: `"informality_endogenous": false`
  (default compilado false; flip proibido nesta fase).
- Bloco aditivo por cidade, só gravado com ON:
  ```json
  "informality_endogenous": {
    "version": 1,
    "enabled": true,
    "informal_stock": [5],        // pessoas por estrato (carved de unemployed)
    "duration_bins": [5][4],      // {0-3, 3-6, 6-12, 12+} meses
    "ramp_months_left": 12,       // aposentadoria do estoque pre-existente
    "last_month": 0
  }
  ```
- **Persistir** o estoque e as faixas (é estado); **não** persistir
  `informal_share`/`informal_labor_share` derivados (recomputar do estoque no
  load, ou manter o bloco B7 como fonte e só publicar; decisão D-R6c-7). O
  `informality.json`, o save OFF e o status OFF ficam byte-idênticos.
- **Load antigo com flag ON e sem bloco:** semeia do `informal_share` vigente
  (estoque = `inf × unemployed`, faixas no 0–3; rampa = 12). Nada é reprojetado
  no load; `version` permite migração futura.
- **Contrato de status (só ON):** `informality_endogenous` com
  `informal_stock`, `truly_unemployed`, `duration_bins`, `ramp_months_left`,
  `converted_month`, `formalized_month`. O status OFF não ganha chaves.
- Tamanho: 5 estratos × (1 stock + 4 bins) = 25 doubles/cidade ≈ 834 × 25 × 8
  ≈ 167 KB no save bruto (medir na leva 2).

### (h) Conservação

- **Pessoas:** `employed_formal + unemployed_total = labor_force` (inativos
  fora); `unemployed_total = informal_stock + truly_unemployed`. O
  `informal_stock` é **cortado** de `unemployed`, nunca somado; a conversão não
  muda `U`, só move entre `informal` e `truly_unemployed`. As contratações
  formais reduzem `informal_stock` e `U` na mesma quantia. Nenhuma pessoa é
  criada ou apagada; a rampa só reclassifica.
- **Dinheiro:** a renda informal é a renormalização da folha (Δ folha = 0); a
  receita do serviço informal é transferência do D1 (famílias → informais),
  limitada por `service_liquidity()`; nenhuma emissão. `money_total` fechado no
  invariante.
- **Bens:** o serviço informal continua sem firma individual; insumos e
  estoque não mudam.

### (i) Bordas

| caso | tratamento |
|---|---|
| flag OFF | nenhum campo, chave, save ou caminho novo; `formalize_informality` exatamente como hoje. |
| cenário sintético / sem dado de nação | `inf = 0`, estoque 0, nenhuma conversão (ausência explícita). |
| `labor_force = 0` / estrato vazio | conversão 0; nada divide por zero. |
| `inf = 1` (todos absorvidos) | nenhuma conversão adicional; ILO 0; `truly_unemployed = 0`. |
| faixas de duração vazias | fluxo novo entra em `0–3`; conversão 0 até `d ≥ 3`. |
| rampa já terminada (`ramp_months_left = 0`) | só a curva do fluxo novo. |
| load antigo / bloco ausente | semeia do `inf` vigente, faixas em `0–3`, rampa 12; sem reprojeção. |
| região (interior) | mesma mecânica com `kRegionInformalRuralFactor` na semente; faixas próprias. |
| contratação formal > informal disponível | reduz só o que existe; o resto vem de `truly_unemployed`. |
| NaN/overflow | `std::isfinite` nos campos novos; o invariante rejeita e reverte o tick. |
| ordem | conversão → formalização → contratação (ou a ordem do tick), fixa e testada. |

### (j) O que re-baselina

1. **ILO 90/365** (o alvo desta fase) e a série de `unemployment_ilo` por
   nação/grupo. O 90 d cai parcialmente; o 365 d cai forte em HIC/UMC.
2. **`informal_share` / `informality_rate`** deixam de ser quase estáticos: a
   formalização mensal e a conversão competem. O R6b media 51,23% de
   informalidade global nos dois braços; com R6c ela sobe.
3. **Serviço informal B7:** mais `informal_stock` → mais trabalhadores
   informais → mais receita D1 desviada e mais renda informal renormalizada. A
   receita formal de serviço pode cair (mercado dual), o que afeta o caixa do
   setor e o `business.profit`.
4. **Insatisfação:** `kDissatisfactionInformality × inf` sobe com a
   informalidade; o ILO cai, mas a insatisfação por informalidade sobe. É um
   trade-off real (informal é melhor que desempregado, pior que formal) e
   precisa ser medido, não "consertado".
5. **PIB/renda:** a folha formal não muda de total (renormalização), mas a
   distribuição por quintil muda (peso informal 0,75) e a renda informal
   realizada muda. Re-baseline de renda por quintil e de informal_income.
6. **Save/status:** bloco novo só ON; OFF byte-idêntico. Round-trip
   `N = K + (N−K)` bit-exato obrigatório na leva 2.
7. **Nada de comida:** o R6c não é canal de comida; medir e declarar, não
   calibrar.

### (k) Decisões explícitas para o orquestrador

1. **D-R6c-1 — semente da duração/rampa.** Rampa de 12 meses para o estoque
   inicial + curva para o fluxo novo (recomendado; central: USA 90 d 29,0%,
   365 d 10,7%), semente "tudo novo" (conservador; 365 d 13,1%) ou "tudo
   12+" (limite superior; 90 d 7,1%)? **Recomendação: rampa de 12 meses.**
2. **D-R6c-2 — curva.** `d0 = 3`, `slope = 0,04`, `hmax = 0,40` (recomendado)
   ou mais lenta (`d0 = 6`, `0,03`, `0,30`) / mais rápida (`d0 = 0`, `0,06`,
   `0,50`)? **Recomendação: a central**, calibrável na leva 2.
3. **D-R6c-3 — penalidade da renda informal.** Manter
   `kInformalWagePenalty = 0,75` (já declarado; recomendado) ou trocar por
   0,5–0,6 (número novo, exige fonte)? **Recomendação: manter 0,75.**
4. **D-R6c-4 — funding da renda.** Renormalização da folha (existente) + D1
   como demanda do serviço informal (recomendado; sem dinheiro novo) ou
   expandir o envelope D1 (re-baseline de consumo)? **Recomendação: o
   existente.** Registrar que o D1 sozinho não paga a massa informal.
5. **D-R6c-5 — fórmula do ILO.** Manter `u(1−inf)/L` (instrução) e publicar o
   estoque explícito para auditoria, aceitando a saturação em `u` alto? Ou
   migrar para `truly_unemployed/L` com `informal` fora de `u` (medição
   alternativa)? **Recomendação: manter a fórmula e publicar o estoque; a
   migração fica para depois do R6d, com QA.**
6. **D-R6c-6 — informal → formal.** Só `formalize_informality` + pêndulo
   (recomendado) ou termo explícito de demanda no driver? **Recomendação:
   acrescentar o termo de demanda (`kFormalizationDemand`) e manter o pêndulo.**
7. **D-R6c-7 — save.** Persistir estoque + 4 faixas por estrato (~167 KB;
   recomendado) ou só o agregado? **Recomendação: estoque + faixas**, derivar
   `informal_share` no load.
8. **D-R6c-8 — gate de 90 d.** O R6c não fecha o ILO de 90 d sozinho (USA
   37→29%). O flip do R6b pode esperar o R6d (subemprego) ou o 90 d é aceito
   como "medir e declarar"? **Recomendação: manter o flip bloqueado até
   R6c+R6d e medir os dois juntos.**
9. **D-R6c-9 — flag/leva.** `rework.informality_endogenous` default false, sem
   flip nesta leva; implementação só depois do aceite deste desenho.
   **Recomendação: sim.**

## 3. Critério de aceite desta leva (desenho)

- Diagnóstico com código e números reproduzíveis (§1; artefato
  `G:/opengs_tmp/r6/r6c_diag.json`, 0 violações, drift +0,003649).
- Proposta cobre (a)–(k), com fórmulas, bordas, conservação, save, riscos e
  decisões numeradas com recomendação.
- Nenhuma mudança de jogo, dado, save ou cena; `git status` limpo exceto este
  documento e a seção de doutrina do `R6_plano.md`.
- Commit só destes dois arquivos, com os trailers exigidos.
- A leva 2 só começa depois das decisões D-R6c-1..9.

## 4. Reprodução

Artefatos em `G:/opengs_tmp/r6/` (`r6c_diag.gd`, `r6c_diag.json`,
`r6c_diag.log`, `r6c_proj.js`, `r6c_proj.json`), sempre sob
`G:/opengs_tmp/opengs_godot_test.lock` via `run_locked.ps1`:

```powershell
powershell -NoProfile -File G:\opengs_tmp\r6\run_locked.ps1 -Extra `
  "--headless --path G:/projetos/opengs-wt-r6 --script G:/opengs_tmp/r6/r6c_diag.gd -- --days=91 --out=G:/opengs_tmp/r6/r6c_diag.json"
node G:\opengs_tmp\r6\r6c_proj.js
```

O run usou o `gdextension/bin/economy_gdextension...dll` do worktree (03/12/2026
16:35, posterior ao fonte do fix 4) e o pipeline do `c1_world_ai_365.gd`
copiado para o script. 109 cidades-alvo; sem override de A/B além de
`services_demand=true`.

## 5. Riscos

1. **Semente da duração é uma escolha, não um dado.** A faixa 90 d/365 d é
   larga; o dono precisa escolher (D-R6c-1) e a leva 2 deve medir a
   sensibilidade, não calibrar contra o ILO.
2. **ILO de 90 d não fecha sozinho.** Se o gate de 90 d for obrigatório, o R6c
   precisará de rampa/curva mais rápida ou do R6d; calibrar a curva para "fechar
   o gate" seria violar a doutrina.
3. **D1 não paga a massa informal.** Prometer renda de 0,75 do formal paga pelo
   D1 criaria dinheiro ou quebraria a conservação; a proposta separa serviço
   (D1) de renda (renormalização).
4. **Dupla leitura de `informal_share`.** O R5d usa como fração do desemprego;
   o B7 usa como fração da força. O R6c não muda o B7; declara a dupla leitura
   e publica o estoque para auditoria.
5. **Re-baseline de insatisfação, renda por quintil e serviço informal.** Medir
   e declarar; não "consertar" por calibração.
6. **Performance.** 5 estratos × 4 faixas × 834 cidades no save/status; medir
   tick e tamanho na leva 2 (o R5g já roda ~680 s/365 d).
7. **Determinismo.** Ordem fixa; nenhuma iteração sobre `Dictionary`/`HashMap`;
   nenhuma EMA nova sem hash.
