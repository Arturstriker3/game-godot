#pragma once
// B2/F7.1 — declarações internas compartilhadas pelos TUs de
// `sim/blocks/consumption/`. Nada de regra aqui: só o que mais de um
// domínio usa. Os corpos continuam no .cpp dono (income/basket/maslow/
// consume) e viajam verbatim do TU único `consumption.cpp` (que veio de
// `sim_core.cpp`).
//
// `needs_level_elasticity` nasceu no namespace anônimo do TU único; agora
// tem ligação no namespace `consumption_detail` para income e maslow
// lerem a MESMA definição. O corpo é o de hoje, byte a byte — só ganhou
// `inline` para caber no header; valor, tipo e a semântica não mudaram.

#include "../../sim_constants.h"

namespace ogs {
namespace consumption_detail {

// D-092: elasticidade-preço da demanda por classe de necessidade. A ordem dos
// níveis em needs.json é básico → vida → luxo; qualquer nível além do segundo
// é tratado como luxo (declarado, não inferido de id).
inline double needs_level_elasticity(int level_index) {
	if (level_index <= 0) {
		return kPriceElasticityBasic;
	}
	if (level_index == 1) {
		return kPriceElasticityLife;
	}
	return kPriceElasticityLuxury;
}

} // namespace consumption_detail
} // namespace ogs
