#pragma once
// F3.2 — declarações internas compartilhadas pelos TUs de `sim/blocks/logistics/`.
// Nada de regra aqui: só o que mais de um domínio usa. Os corpos continuam no
// .cpp dono (ports/fleets/arrival) e viajam verbatim do TU único
// `logistics.cpp` (que veio de `sim_core.cpp`).
//
// `safe_nonneg` nasceu no namespace anônimo do TU único; agora tem ligação no
// namespace `logistics_detail` para ports, fleets e arrival lerem a MESMA
// definição. O corpo é o de hoje, byte a byte — só ganhou `inline` para caber
// no header; valor, tipo e a semântica de NaN/Inf não mudaram.

#include <algorithm>
#include <cmath>

namespace ogs {
namespace logistics_detail {

// Segurança numérica: nada de NaN/Inf no estado nem nos outputs.
inline double safe_nonneg(double v) {
	return std::isfinite(v) ? std::max(0.0, v) : 0.0;
}

} // namespace logistics_detail
} // namespace ogs
