# Re-âncora da energia elétrica no caminho ON (2026-12)

Status: **decisão de jogo declarada**. Mudou só o caminho `power_fuel` ON
(`gdextension/src/sim/power.h`, `power/plants.cpp`, `power/grid.cpp`,
`save/power.cpp`, `economy_sim.cpp` e `core/economy/power_service.gd`) e os
parâmetros novos em `data/definitions/energy/power_params.json`. O caminho OFF
continua byte-idêntico: nenhum dado de `data/definitions/` fora de
`power_params.json` foi editado e o preço de escassez, VOLL, fatores de
produção, insatisfação, perdas e racionamento não mudaram (D-116/D-132).

## 1. O problema medido

Na sonda de 90 d com o combo `--b2b=1 --power-fuel=1 --power-building=1`
(`G:/opengs_tmp/r6/final3diag_on90.json`, registrada em
`docs/economy/rework/ESCALA_desenho.md` §19.13.3), a **conta de energia era
16,12% do PIB simulado** — muito acima da faixa de referência de 1,5–4%
(IEA WEO/WEI, Eurostat, Banco Mundial; `E2E3_power_grid.md` §7.4). A causa
medida era dupla:

1. **Escala 2×.** O caminho ON usava a fração urbana por nação (~26,6% da
   população exibida) para escalar parque, demanda e interconexões, enquanto o
   resto da economia simula só `sim_population` — **16,68%** da população
   exibida. O denominador do jogo (PIB/renda) é o simulado; a energia estava
   cobrando sobre uma população quase 1,6× maior.
2. **Nível do preço.** Mesmo na escala certa, o custo marginal físico
   (combustível × âncora + O&M) e o piso/teto de escassez entravam integrais,
   sem o desconto de rede/tributos que separa a conta final do custo de
   geração no caminho OFF.

## 2. Dado real (ordem de grandeza)

| referência | valor | fonte |
|---|---:|---|
| Conta de eletricidade final / PIB | **1,5–4%** (p10–p90 dos países) | IEA WEO/WEI, Eurostat, Banco Mundial — já citada em `E2E3_power_grid.md` §7.4 |
| Demanda elétrica mundial (ano-base) | ~82 TWh/dia | Ember *Yearly Electricity Data* (CC BY 4.0; `E1_energy_data.md`) |
| Fração simulada do mundo (R5-D1/R5-D8) | **16,68%** | `data/definitions/scenario/cities.json`: Σ `sim_population` = 1.368.443.017 / Σ `population` = 8.203.501.062 |
| Demanda esperada no modelo (16,68%) | **~13,7 TWh/dia** | 82 TWh/dia × 0,1668 (ordem de grandeza, não calibração fina) |
| Fatia de rede/tributos na conta final | 30–50% | faixa de trabalho declarada nesta rodada; não há número único internacional comparável |

## 3. Escolha de jogo declarada

| parâmetro | ON (`power_fuel` ligado) | OFF (legado) |
|---|---:|---:|
| `demand_scale` (fração do mundo) | **Σ `sim_population` / Σ `population` do cenário** (16,68%), calculada em runtime por `power_service.gd` | fração urbana por nação (inalterada) |
| `price_anchor` (nível do custo marginal, piso e teto) | **0,45** | 1,0 |
| `retail_network_share_on` (rede/tributos da tarifa) | **0,40** | `retail_network_share` = 0,55 |

- `price_anchor` multiplica o custo marginal do mérito, o piso e o teto de
  escassez **juntos**. A ordem de mérito e as diferenças regionais (hidro
  barata, ilha-diesel cara) ficam intactas; o fator só ancora o nível do dia 0.
  **Não é teto, tabela nem preço fixo**: combustível, escassez e racionamento
  continuam movendo o preço livremente.
- `demand_scale` vale para a âncora Ember, o parque e as interconexões. O
  caminho OFF mantém a fração simulada/exibida legada.
- Com a flag OFF os helpers devolvem exatamente o caminho anterior
  (`power_price_anchor=1,0`, `power_retail_network_share=retail_network_share`
  e `power_scale_fraction=legacy`); por isso o mundo OFF segue byte-idêntico.
- Os três parâmetros só entram no save/status com `power_fuel` ON; save antigo
  sem as chaves mantém os defaults.

## 4. Alvos funcionais (checagem aritmética)

Sonda 10 d, `--b2b=1 --power-fuel=1 --power-building=1`
(`G:/opengs_tmp/r6/tarifa_on10.json`), com `power_params.json` real
(`price_anchor=0,45`):

| métrica | OFF 10 d | ON 10 d | alvo |
|---|---:|---:|---|
| Conta de energia / PIB (agregado) | — | **2,360%** | 2–5% (aceite desta rodada) |
| Conta / PIB por nação p10 / p50 / p90 | — | 0,231% / **2,017%** / 10,152% | p50 dentro de 1,5–4% |
| Demanda do mundo | 28,098 TWh/dia | **14,192 TWh/dia** | ~14 TWh/dia |
| Servida | 27,990 TWh/dia | 14,131 TWh/dia (99,55%) | ≥ 99,5% |
| Parque instalado (status) | 3.304.423 MW | 1.694.583 MW | escala do mundo |
| Preço médio | 0,328 XGS/MWh | 1,142 XGS/MWh | — |
| Tarifa média | 0,0576 XGS/MWh | 0,2553 XGS/MWh | — |
| Gate (`gate_ok`, violações, travados, falências) | — | **true / 0 / 0 / 0** | limpo |
| Conservação da demanda (erro máx.) | — | **3,0e-9 MWh** | ≤ 1e-6 |
| Trajetória (`trajectory_sha256` 16) | **498bd2fd** | 81419461 | OFF = pin |

Decomposição da conta ON (`energy_economy.bill_decomposition`, XGS):
geração 21.448.278 (1,414% do PIB), margem de rede 14.358.084 (0,947%),
prêmio de importação de combustível 8.249.598 (0,544%); conta total
35.806.362 sobre um PIB implícito de 1.516.934.181.

## 5. Desvios e limites declarados (sem maquiar)

1. **Sem A/B isolado dos dois fatores.** A escala (2×) e o nível do preço
   entraram na mesma leva; mediu-se só o resultado combinado (2,36%). Não se
   atribui a queda a um fator separado sem uma rodada própria.
2. **`price_anchor=0,45` é um nível de partida, não calibração por país.** A
   dispersão p10–p90 (0,23–10,15%) reproduz a estrutura real (rede pequena e
   isolada cara); nações no teto de escassez continuam no teto. Não se ajustou
   país a país.
3. **A faixa de aceite desta rodada (2–5%) é mais larga que a referência real
   (1,5–4%).** O resultado caiu dentro das duas (2,36%), mas o alvo declarado
   pelo dono foi 2–5% do PIB simulado.
4. **O caminho ON segue laboratório**: `rework.power_fuel` continua **default
   OFF**; nenhum flip nesta leva. O jogo em default (OFF) não muda.
5. **Fatia de rede 40% é escolha declarada** dentro da faixa 30–50%; não há
   série internacional única comparável para "rede + tributos" na conta final.
6. **Limite honesto do modelo:** o prêmio de importação de combustível
   (1,5×) pesa 0,54% do PIB só na sonda de 10 d; se o comércio local de
   combustível amadurecer, a conta deve cair sem tocar `price_anchor`.

## 6. O que mudou no código

- `sim/power.h`: campos `price_anchor`, `retail_network_share_on` e
  `demand_scale`; helpers `power_price_anchor`, `power_retail_network_share` e
  `power_scale_fraction` — a porta única da regra, com OFF = caminho anterior.
- `sim/power/plants.cpp`: leitura e clamp dos parâmetros; seed do parque usa a
  fração simulada oficial no ON.
- `sim/power/grid.cpp`: custo marginal, piso, teto e tarifa de varejo usam os
  helpers; interconexões escalam pela mesma fração.
- `sim/save/power.cpp`: as três chaves só entram no save com `power_fuel` ON.
- `economy_sim.cpp`: status ON publica `sim_scale`, `price_anchor`,
  `retail_network_share_on` e piso/teto efetivos; OFF sem chave nova.
- `core/economy/power_service.gd`: calcula `demand_scale` do cenário
  (Σ `sim_population` / Σ `population`) e repassa ao núcleo; o relatório de
  aplicação expõe `sim_scale`.
- `tests/test_power_fuel.cpp`: caso novo cobre a porta ON/OFF (escala, âncora e
  fatia de rede) e o seed com a fração simulada.

## 7. Fontes

- `data/definitions/scenario/cities.json` — `sim_population` e `population`
  (Σ = 1.368.443.017 / 8.203.501.062 = 16,68%).
- Ember *Yearly Electricity Data* (CC BY 4.0) — capacidade, matriz e demanda do
  ano-base; registro em `data/definitions/energy/_sources.json` e
  `docs/economy/E1_energy_data.md`.
- IEA WEO/WEI, Eurostat e Banco Mundial — faixa de conta de eletricidade/PIB
  (1,5–4%), como já registrada em `docs/economy/E2E3_power_grid.md` §7.4.
- `docs/economy/rework/ESCALA_desenho.md` §19.13.3 — medição anterior
  (16,12% do PIB) e a lista de guardas.
- Evidências desta rodada em `G:/opengs_tmp/r6/`: `t10b_off10.json`,
  `tarifa_on10.json`, `t10_criteria.json` e os `.out`/`.guard.log` sob
  `run_locked.ps1` (guarda de 6 GB).
