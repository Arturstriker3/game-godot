// §13 (R6) - CRÉDITO DE SAFRA (custeio). Helpers do carimbo do caixa usados
// pelo contrato B2B (`blocks/market/b2b.cpp`) e pelo estorno do não usado
// (`blocks/agri/seasonal_credit.cpp`).
//
// O crédito de safra é um PERFIL do módulo único de crédito: usa o mesmo
// `bank::lend`, o mesmo claim (`Group::debt_claims`/`debt`), o mesmo servicing
// (`bank_period`) e o mesmo calote (cfa67681) do crédito de capacidade (§12) e
// do crédito de giro. Aqui ficam apenas o carimbo (tag do caixa já transferido
// ao pool municipal) e a regra de dimensionamento/elegibilidade do perfil.
#pragma once

#include "world_state.h"

namespace ogs {
namespace seasonal_credit {

// Total do carimbo de um produto na cidade (soma das safras ativas). `Money`
// é a verdade; `_units` é só a leitura para o portão B2B em `double`.
Money stamp_total(const City& city, int product);
double stamp_total_units(const City& city, int product);

// Consome o carimbo pelo valor que ele cobriu no contrato de fertilizante do
// dia. Quantiza UMA vez (floor) e devolve o `Money` efetivamente consumido; a
// fração sub-tick fica no carimbo. NÃO move caixa: o dinheiro já está no pool
// municipal e sai pelo `settle` do contrato (soma-zero).
Money consume_stamp(City& city, int product, double covered_units);

// Estorno do carimbo não usado: no último dia da janela de plantio (ou depois,
// se um load/save cair no meio), o carimbo restante volta do pool municipal ao
// grupo (`city.firm_pay` -> `group.cash`) e o MESMO `Money` reduz o principal
// do claim no banco (mesmo caminho do servicing), sem juro sobre o estornado.
// Conservação: cidade -X, grupo líquido 0, depósito/empréstimo do banco -X,
// `ws.bank_money_today -= X` (o dinheiro bancário destruído). Devolve o total
// devolvido na chamada.
Money refund_due(WorldState& ws, City& city);

// `true` se a cidade tem algum carimbo (para a poda/teste rápido de fase).
bool has_stamp(const City& city);

}  // namespace seasonal_credit
}  // namespace ogs
