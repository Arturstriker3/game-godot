// Bloco produção (F5.2): a fase diária de recursos brutos — teto de demanda
// externa, exportação e a contabilidade do comércio fantasma.
// Movido verbatim de blocks/production/production.cpp (linhas 1273-1389).
#include "../../sim_core.h"

#include "../../bop.h"
#include "../../profiling.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace ogs {
void SimCore::phase_raw() {
	OGS_SIM_PHASE_BEGIN();
	// 4c. Recursos brutos (minerais, soja, algodão e madeira): o resto do mundo
	// compra ao preço do mercado até um TETO de demanda externa por cidade
	// (external_demand), declarado pelo GeographyService como a participação da
	// nação no mercado mundial (reserva esgotada em ~25 anos — o mesmo horizonte
	// de max_rate_kt_day do deposits.json). Com o teto, a produção acima dele
	// vira estoque e a fase 8 derruba o preço. §5.4: só é exportado o bem com
	// `external_demand > 0` que NÃO é insumo de nenhuma construção ativa no
	// mundo (regra explícita, no lugar do antigo filtro "não é comida").
	std::vector<char> product_is_input(static_cast<std::size_t>(ws_.products), 0);
	for (const Building& building : ws_.buildings) {
		if (building.recipe >= 0
				&& building.recipe < static_cast<int>(ws_.recipes.size())) {
			const Recipe& recipe = ws_.recipes[static_cast<std::size_t>(building.recipe)];
			for (int slot = 0; slot < recipe.input_count; ++slot) {
				if (recipe.inputs[slot] >= 0 && recipe.inputs[slot] < ws_.products) {
					product_is_input[static_cast<std::size_t>(recipe.inputs[slot])] = 1;
				}
			}
		} else if (building.input_product >= 0 && building.input_product < ws_.products) {
			product_is_input[static_cast<std::size_t>(building.input_product)] = 1;
		}
	}

	// S16: a exportação bruta é independente por cidade. Os acumuladores
	// (`foreign_cash` = subtração; `consumed_total`/`consumed_today` = somas) são
	// reduzidos em ordem crescente de cidade E produto — a MESMA ordem do loop
	// serial original (que já percorria as cidades em ordem).
	const std::size_t n_cities = ws_.cities.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);
	// B5a: a exportacao acumula em `Money` (ticks), nao em `double`. O valor
	// quantizado no lote e' o MESMO que a firma recebe, que a receita registra
	// e que o exterior debita no fecho - nenhuma ponta fica com fracao de tick.
	std::vector<Money> foreign_scratch(n_cities * n_products, Money{});
	std::vector<double> consumed_total_scratch(n_cities * n_products, 0.0);
	std::vector<double> consumed_today_scratch(n_cities * n_products, 0.0);

	auto process_city = [this, &product_is_input, &foreign_scratch,
			&consumed_total_scratch, &consumed_today_scratch, n_products](
			std::size_t begin, std::size_t end) {
		for (std::size_t city_index = begin; city_index < end; ++city_index) {
			City& city = ws_.cities[city_index];
			for (int product = kFirstRawProduct; product < ws_.products; ++product) {
				if (food_calories(product) > 0.0) {
					continue;
				}
				if (product_is_input[static_cast<std::size_t>(product)] != 0) {
					continue;  // insumo de cadeia ativa: fica no mercado interno
				}
				// R3c: com `world_trade` o fantasma deixa de comprar bens. A
				// exportacao passa a existir so contra demanda real de outro
				// pais (`trade_world`); o residuo fica em estoque.
				if (ws_.external_rework.world_trade) {
					continue;
				}
				const double ceiling = city.external_demand[product];
				if (ceiling <= 0.0) {
					continue;  // sem demanda externa declarada (sem depósito/aptidão)
				}
				Market& market = city.markets[product];
				market.desired += ceiling;
				// D-091: a demanda externa é financiada (o resto do mundo paga o
				// preço de mercado), então entra integral na pressão de preço.
				market.effective += ceiling;
				const double sold = std::min(market.stock, ceiling);
				if (sold <= 0.0) {
					continue;
				}
				const double revenue = sold * market.price;
				market.stock -= sold;
				market.demand += sold;
				market.sold += sold;
				// B4: quantiza o lote UMA vez (caixa, receita e exportacao).
				const Money revenue_money = port_to_money(revenue);
				city.firm_receive(port_to_double(revenue_money));
				city.revenue_by_product[product] += revenue_money;
				city.exported[product] += sold;
				city.export_value[product] += revenue_money;
				foreign_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += revenue_money;
				consumed_total_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += sold;
				consumed_today_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += sold;
			}
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city, kPhaseRaw);

	// Redução serial em ordem crescente de cidade e de produto (a ordem do
	// loop serial original).
	for (std::size_t city_index = 0; city_index < n_cities; ++city_index) {
		for (int product = 0; product < ws_.products; ++product) {
			const std::size_t slot = city_index * n_products
				+ static_cast<std::size_t>(product);
			// B5a: o `Money` ja' quantizado no lote e' o que o exterior debita.
			const Money export_money = foreign_scratch[slot];
			const double export_units = port_to_double(export_money);
			// R3.0 (sonda): exportacao de bens ao fantasma (sem comprador
			// real). Valor e quantidade do mesmo slot do scratch.
			if (ws_.r3.enabled) {
				ws_.r3.note_export_phantom(ws_.cities[city_index].nation,
					ws_.product_names[static_cast<std::size_t>(product)],
					export_units, consumed_today_scratch[slot]);
			}
			ws_.foreign_cash -= export_money;
			// R3e: a exportacao ao fantasma e' credito de bens no CA,
			// financiada por X (dF = -valor). Com `world_trade` o bloco acima
			// nao roda e o valor e' 0.
			bop::note_x(ws_, ws_.cities[city_index].nation,
				"goods_export_phantom", -export_units, export_units, 0.0);
			ws_.consumed_total[product] += consumed_total_scratch[city_index * n_products
				+ static_cast<std::size_t>(product)];
			ws_.consumed_today[product] += consumed_today_scratch[city_index * n_products
				+ static_cast<std::size_t>(product)];
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseRaw);
}
} // namespace ogs
