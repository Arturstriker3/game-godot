#pragma once
// R3e - Balanco de Pagamentos por nacao/moeda (flag `rework.external.bop`).
//
// O invariante verificado todo dia e' o do MUNDO:
//     Sigma_n (CA_n + KA_n + dR_n) + dX = 0
// com o espelho `Sigma_n dF_n = dX` (dF e' so o financiamento mediado pelo
// fantasma `X = foreign_cash`). `note_x` registra, no MESMO ponto em que o
// nucleo move `foreign_cash`, a contrapartida CA/KA e o dF; com a flag off
// nenhuma escrita acontece.
//
// A defesa cambial nao toca X: `note_defence` grava `KA = -dR` na moeda (ou na
// nacao, quando a moeda e' de um pais so) e move `fx_private[c]` (ativo externo
// de residente, fora de `M`). `gold_convert` entra como transferencia paga
// (`CA -local`, `dF +local`) e o swap reserva<->ouro e' memo (`dR` liquido 0).

#include "world_state.h"

#include <string>

namespace ogs {
namespace bop {

// Zera o dia corrente e guarda `foreign_cash` como ponto de partida. Chamado
// em `phase_reset`, depois do avanco do dia e antes de qualquer fluxo.
void reset_day(WorldState& ws);

// Fecha o dia: agrega as contas por moeda, acumula os totais do run e verifica
// as duas identidades. Idempotente no mesmo dia (guarda `closed_day`); um dia
// revertido pelos invariantes (sem `reset_day` para o dia corrente) e' pulado.
void close_day(WorldState& ws);

// Fluxo que move `foreign_cash`: `x_delta` e' a variacao de X (sinal do
// `foreign_cash`), `ca_value`/`ka_value` as contrapartidas do pais.
void note_x(WorldState& ws, const std::string& nation,
		const std::string& category, double x_delta, double ca_value,
		double ka_value);

// Comercio/servico/frete entre residentes de paises diferentes: par de CA de
// soma zero, sem tocar X (a liquidacao ja e' entre caixas reais).
void note_ca(WorldState& ws, const std::string& nation, double value);

// Defesa cambial da banda. `anchor_units` em unidades da ancora; `reserve_sold`
// = true na depreciacao (BC vende reserva, residente compra divisa:
// `dR=+r`, `KA=-r`, `fx_private += r`), false na apreciacao (simetrico).
void note_defence(WorldState& ws, const Currency& currency,
		double anchor_units, bool reserve_sold);

// Swap reserva-ancora <-> ouro do `gold_convert` (memo de reservas, liquido 0).
void note_gold_swap(WorldState& ws, double anchor_value);

} // namespace bop
} // namespace ogs
