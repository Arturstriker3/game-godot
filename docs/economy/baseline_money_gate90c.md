# Baseline pos-Money — gate 90 d `money_gate90c` (RE-PIN)

**Natureza:** DOCUMENTO / evidencia de medicao. Nenhuma linha de codigo, cena,
`data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Data:** 14/12/2026. **Worktree:** `G:/projetos/opengs-wt-r6`.
**Branch:** `money/int64`. **HEAD:** `c855f6ae64cfc4a9568b6eb8c388671665fe5ba6`
(D-143 — porta floor com ulp relativo a magnitude e fecho dos quintis pela soma crua).
**Baseline substituida:** `flagson_gate90` (`G:/opengs_tmp/r6/flagson_gate90.json`,
`trajectory_sha256 609e0963828b7b17c12f7ff370626dce15c70c96dc91618fe581b31cb01249c9`,
wall 1799,895 s).

> **Regra de honestidade.** Os numeros deste documento foram lidos de
> `G:/opengs_tmp/r6/money_gate90c.json` (163.691.269 bytes) e do `.out` do run.
> Os artefatos em `G:/opengs_tmp/r6/` sao saida de sonda (temporaria por politica
> do projeto); o que os torna reproduziveis e o comando registrado na secao 1.

---

## 1. Identificacao do run

| Item | Valor |
|---|---|
| JSON | `G:/opengs_tmp/r6/money_gate90c.json` (163.691.269 B) |
| stdout / stderr | `G:/opengs_tmp/r6/money_gate90c.out` (37.371 B) / `money_gate90c.err` (0 B) |
| guard log | `G:/opengs_tmp/r6/money_gate90c.out.guard.log` (pico 3,45 GB, PID 22428) |
| args | `G:/opengs_tmp/r6/money_gate90c.args` (185 B, ASCII/LF, sem BOM) |
| launcher | `G:/opengs_tmp/r6/money_gate90c_run.ps1` -> `run_locked.ps1` (lock global, guarda 6 GB) |
| argumentos | `--days=90 --b2b=1 --power-fuel=1 --power-building=1 --r5-diag --r3-diag --agri-diag --goods-diag=fertilizer,phosphate,gas --gate --max-stall=3 --out=G:/opengs_tmp/r6/money_gate90c.json` |
| worktree / branch / HEAD | `G:/projetos/opengs-wt-r6` / `money/int64` / `c855f6ae64cfc4a9568b6eb8c388671665fe5ba6` |
| DLL | `gdextension/bin/economy_gdextension.windows.template_debug.x86_64.dll`, 161.471.488 B, mtime 2026-12-14 09:03:55, SHA-256 `BB684BAF403D4800292A457D1B94593A4A5665126583CED04A49CFD2108B9D1C` |
| data / threads | 14/12/2026 / `threads=1` |
| wall_s | 5023,009 s (~83,7 min) |
| `trajectory_sha256` | `a365e4c8b64f46a25ee9314402aaaf21d64ef74551c6f7e3d88a3255178a93b9` |
| resultado | `gate_ok=true`, `days=90`, `final_day=90`, `stalled_days=0`, `invariant_violations=0`, `bankruptcies=0`, `service_bankruptcies=0` |
| conservacao | `balance.invariant.ok=true`, `cash_residual=0`, `money_total=6.684.260.657,32336`; `money_start=6.524.415.982,90` -> `money_end=6.684.260.657,32` |
| banco | `bank_money_reconcile.ok=true` (residual 0; serie 154.256.742,4581 + posttick 16.849.932,814 = 171.106.675,2721) |
| exit code | 0 (derivado de `[c1] OK: 90 d medidos` + `[c1] credito (C3)`; quirk conhecido: o guard log grava `godot exit=` vazio) |

**Comando exato (reproducao):**

```powershell
& "G:/opengs_tmp/r6/money_gate90c_run.ps1"
# encapsula: run_locked.ps1 -Script res://tools/c1_world_ai_365.gd `
#   -Godot <Godot_v4.7.2-stable_win64.exe> -Project G:/projetos/opengs-wt-r6 `
#   -OutLog G:/opengs_tmp/r6/money_gate90c.out -ErrLog G:/opengs_tmp/r6/money_gate90c.err `
#   -MaxWorkingSetGB 6 -GodotArgsFile G:/opengs_tmp/r6/money_gate90c.args
```

`money_gate90c.args` e copia exata de `flagson_gate90.args`; a unica diferenca e
`--out=G:/opengs_tmp/r6/money_gate90c.json`.

**Baseline antiga (para comparacao):** `flagson_gate90.json` — `trajectory_sha256
609e0963…`, wall 1799,895 s, `gate_ok=true`, 0 violacoes, 0 travados, 0 falencias.

---

## 2. PIN NOVO vs antigo

| Metrica | PIN antigo (`flagson_gate90`) | PIN novo (`money_gate90c`) | Justificativa do desvio (1 linha) |
|---|---|---|---|
| `trajectory_sha256` | `609e0963828b7b17c12f7ff370626dce15c70c96dc91618fe581b31cb01249c9` | `a365e4c8b64f46a25ee9314402aaaf21d64ef74551c6f7e3d88a3255178a93b9` | Hash novo confirma que o gate mediu a leva Money int64 + D-142/D-143 (nao e DLL velha). |
| N importado d31-90 | 11,128 Mt = 36,24% da base (30,71 Mt) | 12,519 Mt = 40,76% da base (30,71 Mt) | +4,52 p.p.; fert casado subiu +17,4% (152.221 -> 178.748 t) e o N acompanha o fertilizante entregue — item de observacao (a). |
| Fosfato casado/postado | 194.335 / 383.021 = 50,74% | 184.382,74 / 293.743,88 = 62,77% | Esperado pos-pagador (~63,76% apontado na nota de lancamento); +12,03 p.p. e efeito do pagador B2B, nao regressao. |
| Fertilizante casado/postado | 152.221 / 647.775 = 23,50% | 178.747,83 / 723.999,94 = 24,69% | +1,19 p.p.; casado +17,4% com postado +11,8% (demanda maior), mantem o patamar de ~24-25%. |
| Gas residual (`import_residual_t.gas`) | 349.193,270 t = 51,37% da demanda (casado 29,55% do postado) | 339.431,835 t = 49,50% da demanda (casado 26,77% do postado) | -1,87 p.p. na demanda (339,4 vs 349,2 kt) e casado/ postado -2,78 p.p.; desvio pequeno, sem regressao. |
| Conta de energia (% do PIB) | 3,1414% (ger. 1,873% + margem 1,268% + premio 0,119%) | 3,0923% (ger. 1,8439% + margem 1,2484% + premio 0,1197%) | -0,0491 p.p. pela queda de geracao e margem (servico de energia estavel). |
| Energia servida (`served_ratio`) | 0,9956 (import 0,70%; conectado 93,53%; min 0,9949; racionamento 90 d) | 0,9956 (0,995624; import 0,70%; conectado 93,53%; min 0,9949; racionamento 90 d) | Estavel (diferenca < 0,0001); sem desvio. |
| ILO | 179/179 nacoes; `unemployment_ilo` 0,05604 | 179/179 nacoes; `unemployment_ilo` 0,05604 (0,0560376) | Identico (179/179 medidas; variacao 0,000002). |
| Food gate v2 | 21/179 abaixo de 0,975; mediana 1,0000; media 0,98507; pior SDN 0,6403 | 23/179 abaixo de 0,975; mediana 1,0000; media 0,96251; pior TTO 0,2667 | +2 paises no gate e pior caso mais duro (SDN -> TTO); ver itens de observacao (b). |
| Colheita d1-90 | 434,233 Mt | 434,233 Mt (434,2333) | Identica; sem desvio. |
| Reaberturas (D-126) | 262 (hibernacoes 541, 19 demissoes) | 277 (hibernacoes 541, 19 demissoes) | +15 (+5,7%) com creditos de reabertura `reopen_credit` de 3,64 M; segue o credito de capacidade, sem falencia. |
| Frete/valor d90 | 39,09% (dom 37,24% / mundial 41,29%) | 37,00% (dom 35,55% / mundial 38,76%) | -2,09 p.p. (mix de bens e valor CIF menor); dentro da ancora de frete. |
| Drift (harness) | 0,008828 (max diario 0,010016) | 0,024499 (max diario 0,024517 = soma de emissao; `drift_daily_max` 0,004960) | **Redefinido:** agora e crescimento liquido legitimo de M (+159,84 M de `money_start` a `money_end`); erro de conservacao e ZERO por invariante. |
| `wall_s` | 1799,895 s | 5023,009 s | Rodada mais lenta nesta maquina/leva (nao e criterio de aceite do gate). |

**Resumo dos itens que mudaram:** `trajectory_sha256`, N (40,76%), fosfato
(62,77%), fertilizante (24,69%), gas residual (49,50%), conta de energia
(3,0923%), food gate v2 (23/179, pior TTO 0,2667), reaberturas (277),
frete/valor (37,00%) e drift (0,0245, semantica nova). Itens estaveis: colheita
(434,233 Mt), ILO (179/179, 0,05604), `served_ratio` (0,9956), import/conectado
de energia, hibernacoes (541) e falencias (0).

---

## 3. ITENS DE OBSERVACAO para a proxima leva

- **a) N acima do teto informal 36,24%.** O N importado d31-90 foi a **12,519 Mt
  = 40,76%** da base (antigo 11,128 Mt = 36,24%). Esta correlacionado com o
  fertilizante casado **+17,4%** (152.221 -> 178.748 t) e com fertilizante
  casado/postado 24,69% (23,50%). Investigar se o aumento e efeito do **credito
  exato** (estorno/credito em ticks da leva Money int64 + D-142/D-143) ou de
  mudanca real de demanda/oferta; ate nao fechar a causa, manter 36,24% como teto
  informal de referencia e nao declarar o novo N como aceite fechado.
- **b) Food gate v2: 23/179 com pior caso TTO 0,2667.** A media caiu de 0,98507
  para 0,96251 (mediana 1,0000) e o pior caso passou de SDN 0,6403 para
  **TTO 0,2667** (sequencia: TTO 0,2667; CUB 0,3033; JAM 0,3223; TWN 0,3535;
  BHS 0,3610; SDN 0,3748). Lista dos 23 abaixo de 0,975: `TTO, CUB, JAM, TWN,
  BHS, SDN, PNG, SLB, SGP, VEN, IRL, AUS, IDN, EGY, CYP, FJI, GRD, CAN, DJI, FIN,
  SSD, LCA, UGA`. **Saíram** do gate (21 -> fora): `BWA, LSO, SWZ, USA`.
  **Entraram:** `IRL, GRD, DJI, SSD, LCA, UGA`. Investigar a piora do pior caso e
  os seis entrantes.
- **c) Drift redefinido (documentar a semantica nova).** O campo `drift` do
  harness e `(money_end - money_start) / money_start` e agora mede o
  **crescimento liquido legitimo de M** (emissao monetaria/bancaria), nao erro de
  conservacao: novo 0,024499 contra 0,008828 do baseline antigo. O erro de
  conservacao deixou de ser medido por `drift` e passou a ser o invariante exato
  de ticks (secao 4); comparar `drift` novo com antigo como se fosse erro e
  leitura errada. A serie diaria de emissao maxima e `drift_daily_max` 0,004960.

---

## 4. Nota sobre o invariante e o fim do drift como metrica de erro

- **O invariante do engine agora REPROVA 1 tick (tolerancia zero).** Desde a
  D-140 (`SimCore::money_total_ticks()`, `balance::Ledger::cash_ticks`), o
  prologo captura `money_before_ticks_` e `check_invariants` compara
  `depois == antes + ticks(emissao) + ticks(bancario)` com **tolerancia zero**
  (antes `max(1e-3, |M|*1e-12)`, ~10-67 ticks de folga). Um unico tick divergente
  reprova o tick; o teste `dinheiro: conservacao em ticks tem tolerancia ZERO`
  injeta `delta_ticks=1` e exige a reprovacao. No `money_gate90c`:
  `invariant_violations=0`, `balance.invariant.ok=true`, `cash_residual=0`.
- **O drift antigo como metrica de erro morreu.** O drift de 0,0088 do baseline
  antigo nao e mais criterio de conservacao; a conservacao exata e verificada em
  ticks pelo invariante (zero), e o `drift` atual (0,0245) e apenas o crescimento
  liquido de M publicado pelo harness. Nao registrar nem comparar `drift` como
  erro de conservacao nas proximas levas.
