// Bloco produção (F5.2): utilidades compartilhadas — eficiência de extração,
// preço-base, produtos alimentares, escolha de receita e produtividade nacional.
// Movido verbatim de blocks/production/production.cpp (linhas 23-101 e 1472-1488).
#include "../../sim_core.h"

#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>

namespace ogs {
// Eficiência da extração (0.5..1). Sem reserva declarada não há qualidade
// conhecida: eficiência 1 (comportamento legado).
double SimCore::extraction_efficiency(const Deposit& deposit) {
	if (!deposit.tracked) {
		return 1.0;
	}
	return kQualityEfficiencyFloor
		+ (1.0 - kQualityEfficiencyFloor) * std::clamp(deposit.quality, 0.0, 1.0);
}
double SimCore::base_price(int product) const {
	if (product >= 0 && product < ws_.products) {
		return ws_.base_prices[product];
	}
	return 40.0;
}
int SimCore::food_product(int slot) const {
	return (slot >= 0 && slot < static_cast<int>(ws_.food_products.size()))
		? ws_.food_products[static_cast<std::size_t>(slot)] : -1;
}
double SimCore::food_calories(int product) const {
	for (std::size_t slot = 0; slot < ws_.food_products.size(); ++slot) {
		if (ws_.food_products[slot] == product) {
			return ws_.food_factors[slot];
		}
	}
	return 0.0;
}
int SimCore::pick_recipe(const City& city, int output_product) const {
	int best = -1;
	double best_cost = 0.0;
	for (std::size_t index = 0; index < ws_.recipes.size(); ++index) {
		const Recipe& recipe = ws_.recipes[index];
		if (recipe.output != output_product || recipe.input_count <= 0
				|| recipe.yield <= 0.0) {
			continue;
		}
		bool available = true;
		double cost = 0.0;
		for (int slot = 0; slot < recipe.input_count; ++slot) {
			const int input = recipe.inputs[slot];
			const double qty = recipe.input_qty[slot];
			if (input < 0 || input >= ws_.products || qty <= 0.0) {
				available = false;
				break;
			}
			const Market& market = city.markets[input];
			// Insumo só conta como disponível quando há estoque físico: uma
			// receita sem insumo produziria zero e venceria a comparação de custo.
			if (market.stock <= 1e-9) {
				available = false;
				break;
			}
			const double unit_price = market.price > 0.0
				? market.price : base_price(input);
			cost += qty * unit_price / recipe.yield;
		}
		if (!available) {
			continue;
		}
		// F0 (co-produção): o custo por tonelada do produto principal é
		// abatido pelo valor das saídas extras, na mesma base por lote.
		for (int slot = 0; slot < recipe.byproduct_count; ++slot) {
			const int product = recipe.byproducts[slot];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			const Market& market = city.markets[product];
			const double price = market.price > 0.0
				? market.price : base_price(product);
			cost -= recipe.byproduct_qty[slot] * price / recipe.yield;
		}
		cost = std::max(0.0, cost);
		if (best < 0 || cost < best_cost) {
			best = static_cast<int>(index);
			best_cost = cost;
		}
	}
	return best;
}

double SimCore::effective_productivity(const City& city) const {
	// F7 calibração — TFP nacional. O cenário não traz valor adicionado por
	// trabalhador; o índice de renda real (PIB PPP per capita / média mundial,
	// `derived:gdp_ppp`) é a única medida de nível de produtividade já carregada
	// e entra como FATOR COMPLETO, normalizado para a média mundial = 1,0:
	// EUA ~3,5, DEU ~2,9, BRA ~0,9, IND ~0,46, NGA ~0,37. Aplicar só um prêmio
	// `max(1, índice)` deixava a Nigéria produzindo como a média mundial e
	// invertia a distribuição (menos gente no basic do que a renda real
	// permite). O limite [0,25, 4,0] contém os extremos reais (QAT ~5,0) sem
	// inverter a ordem entre as nações jogáveis; o piso de subsistência da
	// âncora salarial (ver update_wages) impede que o fator < 1 derrube o
	// trabalhador abaixo da cesta alimentar.
	if (city.productivity_index > 0.0) {
		return std::clamp(city.productivity_index, 0.25, 4.0);
	}
	return std::clamp(city.external_income_index, 0.25, 4.0);
}
} // namespace ogs
