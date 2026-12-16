# RE-PIN pos-fix do flour - sonda 10 d OFF `pin_10d_pos_flour`

**Natureza:** DOCUMENTO / evidencia de medicao. Nenhuma linha de codigo, cena,
`data/definitions/**`, `project.godot` ou UI muda nesta entrega.
**Data:** 16/12/2026. **Repo:** `G:/projetos/opengs-game` (MAIN).
**HEAD:** `2afb9173880c451734ef1c1d90e8513bee5458ee` (merge de
`fix/flour-settle-clamp` sobre a R8.3 da `feature/fleet-r8`; D-154 + D-153).
**PIN substituido:** baseline 10 d OFF anterior - `trajectory 9ec96edd...`,
`status 05962e1b...`, `save dcc08d8b...` (v53, R8.3 pre-fix) / `2682fc1b...`
(v52, main pre-fix).

> **Regra de honestidade.** Os numeros deste documento foram lidos de
> `G:/opengs_tmp/r7/pin_10d_pos_flour.json`, do `.out`/`.profile.jsonl` do run
> e do snapshot canonico `G:/opengs_tmp/r7/pin_10d_pos_flour_snapshot_canon.json`.
> Os artefatos em `G:/opengs_tmp/r7/` sao saida de sonda (temporaria por
> politica do projeto); o que os torna reproduziveis e o comando registrado
> na secao 1.

---

## 1. Identificacao do run

| Item | Valor |
|---|---|
| JSON | `G:/opengs_tmp/r7/pin_10d_pos_flour.json` (1.718.320 B) |
| stdout / stderr | `G:/opengs_tmp/r7/pin_10d_pos_flour.out.log` (171.662 B) / `.err.log` (0 B) |
| guard log | `G:/opengs_tmp/r7/pin_10d_pos_flour.out.log.guard.log` (pico 3,75 GB, PID 19044) |
| args | `G:/opengs_tmp/r7/pin_10d_pos_flour.args` (124 B, ASCII/LF, sem BOM) - **sem `--expect-*`** (e o pin) |
| launcher | `G:/opengs_tmp/r7/run_pin_10d_pos_flour.ps1` -> `run_locked.ps1` (lock global, guarda 6 GB) |
| argumentos | `--days=10 --b2b=1 --power-fuel=1 --power-building=1 --max-stall=3 --profile=1 --out=G:/opengs_tmp/r7/pin_10d_pos_flour.json` |
| worktree / branch / HEAD | `G:/projetos/opengs-game` / `main` / `2afb9173880c451734ef1c1d90e8513bee5458ee` |
| DLL | `gdextension/bin/economy_gdextension.windows.template_release.x86_64.dll`, 6.551.040 B, mtime 2026-12-16 13:00:32, SHA-256 `8A8CF4E64B3CE15CB73AAE080C37926AD5E90AE6C49AA29B6CB72454EF90B3BA` (`profile_jsonl` registrou `dll_sha256=8a8cf4e6...b3ba`) |
| data / threads | 16/12/2026 / `OGS_THREADS=2` (`threads=2` no JSON) |
| wall_s | 115,7 s (wrapper `status.json`; pico 3,75 GB) |
| resultado | `gate_ok=true`, `days=10`, `final_day=10`, `stalled_days=0`, `invariant_violations=0`, `invariant_daily_delta_ticks_max_abs=0`, `bankruptcies=0`, `service_bankruptcies=0` |
| conservacao | `balance.invariant.ok=true`, `cash_residual=0`, `financial_sum=1,645e-4`, `money_total=6.584.072.112,30047`; `money_start=6.524.415.982,90` -> `money_end=6.584.072.112,30` |
| drift | 0,0091435202 (`drift_daily_max` 0,00496119) |
| exit code | 0 (`[c1] OK: 10 d medidos`) |

**Comando exato (reproducao):**

```powershell
& "G:/opengs_tmp/r7/run_pin_10d_pos_flour.ps1"
# encapsula: run_locked.ps1 -Script res://tools/c1_world_ai_365.gd `
#   -Godot <Godot_v4.7.2-stable_win64.exe> -Project G:/projetos/opengs-game `
#   -OutLog G:/opengs_tmp/r7/pin_10d_pos_flour.out.log `
#   -ErrLog G:/opengs_tmp/r7/pin_10d_pos_flour.err.log `
#   -MaxWorkingSetGB 6 -GodotArgsFile G:/opengs_tmp/r7/pin_10d_pos_flour.args
```

`pin_10d_pos_flour.args` segue o padrao `flagson_gate90.args` com `--days=10`
(`--b2b=1 --power-fuel=1 --power-building=1 --max-stall=3 --profile=1`), sem
`--expect-*`. O script de launcher copia a DLL Release para o slot
`template_debug` durante a sonda e restaura o backup ao final
(`G:/opengs_tmp/r7/debug_slot_before_pin_10d.dll`).

**Builds desta validacao (modo leve, `-j 4`, 1 build por vez):**

- `cmake --build gdextension/build-unit-tests --target sim_unit_tests -j 4`: exit 0.
- `gdextension/build-unit-tests/sim_unit_tests.exe --no-version`: **790/790 casos e 53.044/53.044 assercoes, exit 0** (778 da main + 7 da R8.3 + 5 do fix do flour; contagem real do doctest).
- `cmake --build gdextension/build-release -j 4`: exit 0 (DLL release acima, mtime 13:00:32 > HEAD 12:54:34).

---

## 2. OS 3 HASHES NOVOS (referencia oficial para TODAS as sondas futuras)

| Metrica | PIN NOVO (pos-fix do flour, main `2afb9173`) |
|---|---|
| `trajectory_sha256` | `5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52` |
| `save_sha256` | `28dedb8e347499edb97c11b5d521782775146e348dd7ff3c944f2bff20d6ccfe` |
| `status_sha256` | `8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174` |

Estes tres hashes sao a **referencia oficial** para todas as sondas 10 d OFF
seguintes (com `--profile=1`, `OGS_THREADS=2`, args padrao `flagson_gate90`).

### Tabela velho -> novo

| Metrica | PIN antigo (pre-fix) | PIN novo (pos-fix) | Justificativa do desvio (1 linha) |
|---|---|---|---|
| `trajectory_sha256` | `9ec96edd7f0f85ec398e28af3cba130801f24c9c316712c1b6e872ffcb176972` | `5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52` | Fix 1 (D-154) clampa settle/pre-pagos e `consume_government`/`action_storage_trade`/`gold_buy`; 1.082 `stock-clamp` em 10 d mudam a trajetoria. |
| `status_sha256` | `05962e1bffb72082c5d24cdab9474df74b71b5848a3d3b897b20922c7c311e9e` | `8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174` | Delta esperado das chaves de status pelo estado pos-clamp (mesmo mundo, sem chave nova de schema). |
| `save_sha256` | `dcc08d8bd2e783f9321effc3a16be918a68f35d71bdc567bc530163deb230572` (v53, R8.3 pre-fix) / `2682fc1ba2f79f876a06b1fd0a0e5224939929d29637189e41e36b2d1be678f6` (v52, main pre-fix) | `28dedb8e347499edb97c11b5d521782775146e348dd7ff3c944f2bff20d6ccfe` (v53) | Save v53 OFF com estado pos-clamp; sem chaves aditivas de frota. |
| `money_start` -> `money_end` | `6.524.415.982,90` -> `6.584.008.468,57` | `6.524.415.982,90` -> `6.584.072.112,30` | +63.643,73 (**+9,67e-6 rel.**): efeito dos clamps de `consume_government` que antes eram tolerados (estoque negativo residual >1e-6). |
| `drift` | 0,0091338 | 0,00914352 | Crescimento liquido de M (semantica D-144); coerente com o `money_end` maior. |
| Clamps (10 d) | 0 `settle-clamp` / clamps de estoque nao contabilizados | 0 `settle-clamp`, 1.082 `stock-clamp` = 1.078 `consume_government` + 4 `action_storage_trade` (+ 0 `gold_buy`) | Clamps novos do Fix 1 (D-154) entram no contador `[stock-clamp]`; 0 violacoes de invariante e `gate_ok=true`. |

**Por que o RE-PIN e necessario (e por que nao e regressao):** o Fix 1 da
D-154 introduziu os clamps de estoque no `consume_government`
(`sim/blocks/...`/`consume.cpp`), `action_storage_trade` governamental e compra
do cofre/ouro, alem do clamp do `settle` FirmOnly pre-pago. Os clamps diarios
do `consume_government` que antes eram tolerados (arredondamento residual de
estoque negativo em `-1e-6`) agora sao corrigidos e contabilizados: em 10 dias
sao **1.082 `stock-clamp`** (1.078 `consume_government` + 4
`action_storage_trade`), que alteram a trajetoria em **+9,67e-6 relativo** no
dinheiro e mudam os 3 hashes. A rodada continua limpa: `gate_ok=true`,
0 violacoes, 0 travados, 0 falencias, `cash_residual=0`.

---

## 3. Cadeia de prova do save (v53 atual)

Snapshot canonico do pin: `G:/opengs_tmp/r7/pin_10d_pos_flour_snapshot_canon.json`
(140.079.468 B), SHA-256 `28dedb8e347499edb97c11b5d521782775146e348dd7ff3c944f2bff20d6ccfe`
= `save_sha256` do pin.

Prova (`node G:/opengs_tmp/r8/prove_v53.js G:/opengs_tmp/r7/pin_10d_pos_flour_snapshot_canon.json`,
saida em `G:/opengs_tmp/r7/pin_10d_prove_v53.out`):

- `save.version=53`;
- OFF sem chaves aditivas de frota: `save.has_fleet_entities=false`,
  `save.has_fleet_freight=false`, `save.has_fleet=false`,
  `groups.has_fleet_capex_total=false`, `groups.has_fleet_freight=false`
  (5.053 grupos), `fleets.has_capex_total=false`, `fleets.has_freight_total=false`;
- `strip_sha=28dedb8e...` (nada aditivo a remover no OFF);
- trocando SO o cabecalho de versao:
  - **v53 -> v52 reproduz `c43cb583f77a57976f0ceb74b138aa99650d4f6b0e128885e2b94df11e33e35c`**
    = `save_sha256` da sonda 10 d OFF do branch do fix (D-154, v52, pre-merge):
    o merge da R8.3 no caminho OFF mudou **so o cabecalho de versao** (52->53);
  - **v52 -> v51** da `296a9e1049c334f489876ebc08c2a9f5319ebda17147c82fb1f26f3c02a909c8`
    e **v51 -> v50** da `5f9614bbed2a3318f8db0bc1f75b149b75e37bfa2ace9ff0b54a57e77b37f4b1`:
    projecoes estruturais do conteudo **pos-fix** (os pins antigos
    `2682fc1b...`/`fe41ebe1...`/`e2e6349e...` eram do conteudo pre-fix e ficam
    substituidos por este RE-PIN).

---

## 4. Nota de escopo

- Mudanca apenas de documentacao (este arquivo + registro na D-154 do
  `GAME_STATE.md`); nenhum codigo, cena, dado, `project.godot` ou `decisions.json`.
- Os pins antigos (`trajectory 9ec96edd`, `status 05962e1b`, `save dcc08d8b` /
  `2682fc1b`) nao devem mais ser usados como `--expect-*` em sondas futuras.
