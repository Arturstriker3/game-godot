#pragma once
// F5 - declaracoes internas compartilhadas pelos TUs do bloco Producao.
// Nada de regra aqui: so' o que mais de um TU le.
// `industry_capital_per_capacity` nasceu no namespace anonimo do TU unico
// `industry_investment.cpp`; agora tem ligacao no namespace
// `production_detail` para `industry_investment.cpp` e
// `plant_maintenance.cpp` lerem a MESMA definicao. O corpo e' o de hoje,
// byte a byte: so' ganhou `inline` para caber no header (valor, tipo e
// semantica de 0.0/NaN nao mudaram).

#include "../../investment_industry.h"
#include "../../world_state.h"

#include <cstddef>

namespace ogs {
namespace production_detail {

inline double industry_capital_per_capacity(const WorldState& ws,
		const Building& building) {
	if (investment_industry::valid_capital_per_capacity(
			building.capital_per_capacity)) {
		return building.capital_per_capacity;
	}
	if (building.recipe >= 0
			&& building.recipe < static_cast<int>(ws.recipes.size())) {
		const double recipe_cpc = ws.recipes[
			static_cast<std::size_t>(building.recipe)].capital_per_capacity;
		if (investment_industry::valid_capital_per_capacity(recipe_cpc)) {
			return recipe_cpc;
		}
	}
	return 0.0;
}

} // namespace production_detail
} // namespace ogs
