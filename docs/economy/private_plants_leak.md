# Vazamento de dinheiro da flag `private_plants` (D-138)

Data: 11/12/2026. Worktree `G:/projetos/opengs-wt-pp`, branch `fix/private-plants`,
HEAD `453ac117`. Sonda: `tools/c1_world_ai_365.gd` headless com
`--days=10 --b2b=1 --power-fuel=1 --private-plants=1` e `OGS_BANK_TRACE=1`.

## Sintoma

O invariante de conservação do dia estourava no dia 6 e o harness travava
(3 tentativas e aborto, sem JSON):

```
ERROR: economia.invariante: dinheiro nao conservado: dia=6
  antes=6524715568.596524 depois=6524812761.449462 emissao=0.000000
  drift=53.877439
```

Com `--private-plants=0` a mesma corrida de 10 d fechava **limpa** (0 violações,
10/10 dias): o vazamento depende da flag.

## Bucket culpado (medido, não deduzido)

`[bank-trace]` por tick mostra que o drift sobrevive ao fecho do dia e morre em
`budget_reconcile` só parcialmente: `drift+pend` no `clamp` = 20.016.337,377 ->
`fiscal` = 1.375.257,377 -> `budget_reconcile` = **53,877**. Os outros tick já
zeram (dias 1..5 fecham em 0). A instrumentação do `treasury::reconcile`
(`demand`/`paid`/`short`) apontou o par exato:

```
day=6 reconcile collected=8451247.243524 paid=28467530.675366
  demand=28467584.552786 short=53.877420 short_id=GRD-SAI@GRD
  spent=53.877420 paid=0.000000 now=6203.360558 open=6257.237978
  lim=7500.000000 bal=0.000000 plants=6 comp=6 estate=1 privflag=1
```

- Natureza **GRD** com Tesouro zerado; a cidade `GRD-SAI` gastou 53,877 do
  contador de serviços (dinheiro já creditado à contraparte) e o `reconcile`
  não tinha saldo para honrar.
- O `clamp` do "adiado" (`deferred = min(spent - paid, saldo)`) devolve **0**
  quando o saldo é 0: a despesa executada ficava **sem débito nenhum** e o
  dinheiro creditado virava M0.
- Por que o Tesouro da nação zerou: com `private_plants`, o dono **estatal**
  da usina (campeão, `estate=1` das 6 usinas) paga combustível/O&M/déficit por
  `treasury::spend` (`crisis::debit_plant_owner` e `retail.cpp`), que **não
  consome os contadores regionais**. Medição por dia em GRD:

```
d1 owner=435,5+7,2+212,4+257,5  retail=766,4
d2 owner=10,0+20,9+570,6+311,1  retail=469,9
d3 owner=913,0                  retail=468,0
d4 owner=912,0                  retail=456,2
d5 owner=519,2 (pago 361,2)     retail=618,7 (pago 0)  <- caixa acaba
d6 tudo não pago -> reconcile sem lastro
```

Sem a flag não existe dono-empresa pagando pelo Tesouro: os 10 d fecham sem
violação. A hipótese (b) do briefing (adiantamento `plant_fuel_prepaid_day_`)
ficou **descartada**: o adiantamento usa `debit_plant_owner`, que para a
campeã estatal já vai ao Tesouro (`treasury::spend`), e o reembolso
(`city.firm_pay` -> `plant.cash`) é conservado.

## Correção

`treasury::reconcile` passa a debitar o Tesouro pelo gasto **integral** do
intervalo (o gasto já foi executado: a contraparte recebeu no ato). Se o saldo
não cobre, o saldo fica **negativo** (dívida do Estado) e a dotação do mês
seguinte continua nascendo de `max(0, saldo)`. O "adiado" deixou de existir:
ele anulava uma despesa real.

Junto (mesmo commit, mesma causa):

- `SimCore::apply_national_treasury_after_load`: o saldo salvo mantém o sinal
  (zerar um negativo no load criaria dinheiro).
- `treasury::drain_to_regions`: o saldo negativo atravessa para o orçamento da
  região ao desligar a flag (no mundo OFF o orçamento é caixa contado; descartar
  o negativo criaria dinheiro).

Flag OFF: `reconcile` é `return 0.0` imediato (`!enabled(ws)`), então nada muda.

## Verificação

| item | antes | depois |
|---|---|---|
| sonda 10 d, `private_plants` ON | trava no d6, drift **53,877** (3 tentativas) | **10/10 dias, 0 violações, 0 travados** |
| drift por dia (fim do dia) | 0 nos d1-d5, +53,877 no d6 | ±1,9e-5 (ruído de ponto flutuante; tol. 1e-3) |
| `balance.invariant` (JSON) | não gerado (aborto) | `ok=true`, `cash_residual=-1,4e-5`, `financial_sum=4,7e-8` |
| sonda 10 d, `private_plants` OFF | limpa | limpa (não tocado) |
| `sim_unit_tests` Release | 601/601 | **602/602** (24.563 asserções) — 1 caso novo + 1 contrato atualizado |

O caso t173 ("despesa adiada nunca excede o saldo") virou "despesa executada
sem lastro vira dívida no Tesouro": `paid == spent`, saldo `-360` no fixture,
contador não volta e `money_total` conservado. O caso novo
("Tesouro drenado fora dos contadores não cria dinheiro") reproduz o mecanismo
sem depender do bloco de energia.

## Artefatos

`G:/opengs_tmp/pp/`: `probe10_before.{out,err}` (antes),
`probe6_short.out` (traço do bucket), `probe6_drain.out` (drenagem por dia),
`probe10_after.{out,err,json}` (depois), `ab10_nopriv.{out,err}` (A/B OFF).
