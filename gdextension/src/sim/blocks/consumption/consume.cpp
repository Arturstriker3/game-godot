// B2/F7.1 (blocos) — sim/blocks/consumption/consume.cpp: consumo de
// categoria, valor consumido por produto e gasto do governo. Movido
// VERBATIM de `consumption.cpp`; nenhuma regra, ordem ou número mudou.
#include "../../sim_core.h"

#include "../../sim_constants.h"
#include "../../treasury.h"
#include "../../vehicle_pop_demand.h"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstdio>

namespace ogs {

double SimCore::consume_category(City& city,
		const NeedsCategory& category, double want_ge, double& budget,
		double& spend, CityAccumScratch& scratch, std::size_t city_index,
		double elasticity) {
	if (want_ge <= 0.0 || category.substitutes.empty()) {
		return 0.0;
	}
	// Demanda DESEJADA da categoria: registrada pelo tamanho do desejo no
	// substituto preferido, não pelo estoque. É o sinal de escassez que a IA
	// lê; a compra abaixo é que respeita caixa e estoque. A parcela que o
	// orçamento do dia não cobre entra em `latent` e não pressiona o preço.
	// D-092: a quantidade COMPRADA ao preço corrente cai com a elasticidade da
	// classe (básico pouco, luxo muito); o desejo físico continua integral em
	// `desired` para o investimento ver a falta.
	double demand_scale = 1.0;
	{
		Market* signal_market = nullptr;
		double signal_factor = 0.0;
		double signal_scale = 1.0;
		if (category_top_market(city, category, signal_market,
				signal_factor, signal_scale) && signal_scale > 0.0) {
			double signal_base = 0.0;
			for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
				const int product = category.substitutes[slot];
				if (product < 0 || product >= ws_.products) {
					continue;
				}
				if (&city.markets[product] == signal_market) {
					signal_base = base_price(product);
					break;
				}
			}
			demand_scale = price_demand_scale(
				signal_market->price, signal_base, elasticity);
			const double full_tons = want_ge / signal_factor * signal_scale;
			const double elastic_tons = full_tons * demand_scale;
			const double backed_tons = std::min(elastic_tons,
				signal_market->price > 0.0
					? std::max(0.0, budget) / signal_market->price : 0.0);
			signal_market->desired += full_tons;
			signal_market->latent += std::max(0.0, full_tons - backed_tons);
			// D-091: só a parcela financiada (backed_tons) pressiona o preço;
			// o desejo acima do orçamento do dia fica em `latent` (sinal da IA).
			signal_market->effective += backed_tons;
		}
	}
	double remaining = want_ge * demand_scale;
	double consumed_ge = 0.0;
	for (std::size_t slot = 0;
			slot < category.substitutes.size() && remaining > 1e-12; ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double factor = category.equivalence[slot];
		if (factor <= 0.0) {
			continue;
		}
		Market& market = city.markets[product];
		const double price = market.price;
		if (price <= 0.0) {
			continue;
		}
		// Durável: a posse declarada custa um fluxo de REPOSIÇÃO anual, não uma
		// compra por mês (um telefone por pessoa/mês drenava toda a renda).
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		const double durable_scale = durable
			? std::clamp(ws_.durable_decay * 365.0 / 12.0, 0.0, 1.0) : 1.0;
		double desired_tons = durable_scale > 0.0
			? remaining / factor * durable_scale : 0.0;
		// Compra efetiva: o desejo limitado pelo estoque e pelo orçamento do dia.
		double quantity = std::min(desired_tons, std::max(0.0, market.stock));
		if (quantity * price > budget) {
			quantity = std::max(0.0, budget) / price;
		}
		if (quantity <= 1e-12) {
			continue;
		}
		const double paid = quantity * price;
		// B1 (vazamento residual): quantiza a compra UMA vez; o vendedor
		// recebe o MESMO `Money` que o quintil debita em `spend`.
		const Money paid_money = port_to_money(paid);
		const double paid_units = port_to_double(paid_money);
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		budget -= paid_units;
		spend += paid_units;
		city.revenue_by_product[product] += paid_money;
		city.firm_receive(paid_units);
		scratch.consumed_total[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		scratch.consumed_today[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		const double got_ge = durable_scale > 0.0
			? quantity * factor / durable_scale : 0.0;
		consumed_ge += got_ge;
		remaining = std::max(0.0, remaining - got_ge);
		if (durable) {
			if (product < static_cast<int>(city.pop.durable_stock.size())) {
				city.pop.durable_stock[static_cast<std::size_t>(product)] += quantity;
			}
			city.pop.durable_spend += paid_units;
		}
	}
	return consumed_ge;
}

double SimCore::consume_goods_value(City& city, int product,
		double want_value, double budget_value,
		CityAccumScratch& scratch, std::size_t city_index,
		double* sold_quantity) {
	if (sold_quantity != nullptr) {
		*sold_quantity = 0.0;
	}
	if (product < 0 || product >= ws_.products) {
		return 0.0;
	}
	Market& market = city.markets[static_cast<std::size_t>(product)];
	const double price = market.price;
	if (!(price > 0.0) || !std::isfinite(price)) {
		return 0.0;
	}
	const double want_value_sane = std::max(0.0,
		std::isfinite(want_value) ? want_value : 0.0);
	const double budget_sane = std::max(0.0,
		std::isfinite(budget_value) ? budget_value : 0.0);
	if (!(want_value_sane > 0.0) && !(budget_sane > 0.0)) {
		return 0.0;
	}
	const double want_tons = want_value_sane / price;
	const double budget_tons = budget_sane / price;
	// Sinal de mercado: desejo integral e parcela FINANCIADA (D-091).
	market.desired += want_tons;
	const double backed_tons = std::min(want_tons, budget_tons);
	market.effective += std::max(0.0, backed_tons);
	market.latent += std::max(0.0, want_tons - backed_tons);
	double quantity = std::min(want_tons,
		std::min(std::max(0.0, market.stock), budget_tons));
	if (!(quantity > 1e-12)) {
		return 0.0;
	}
	const double paid = quantity * price;
	// B1 (vazamento residual): mesmo contrato de `consume_category` — a firma
	// recebe o MESMO `Money` que o quintil debita.
	const Money paid_money = port_to_money(paid);
	const double paid_units = port_to_double(paid_money);
	market.stock = std::max(0.0, market.stock - quantity);
	market.demand += quantity;
	market.sold += quantity;
	if (sold_quantity != nullptr) {
		*sold_quantity = quantity;
	}
	city.revenue_by_product[static_cast<std::size_t>(product)] += paid_money;
	city.firm_receive(paid_units);
	scratch.consumed_total[city_index * scratch.n_products
		+ static_cast<std::size_t>(product)] += quantity;
	scratch.consumed_today[city_index * scratch.n_products
		+ static_cast<std::size_t>(product)] += quantity;
	const bool durable =
		product < static_cast<int>(ws_.product_durable.size())
		&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
	if (durable) {
		if (product < static_cast<int>(city.pop.durable_stock.size())) {
			city.pop.durable_stock[static_cast<std::size_t>(product)]
				+= quantity;
		}
		city.pop.durable_spend += paid_units;
	}
	return paid_units;
}

void SimCore::set_vehicle_pop_demand(bool on) {
	ws_.vehicle_pop_demand = on;
}

double SimCore::consume_pop_vehicles(City& city, std::size_t city_index,
		CityAccumScratch& scratch, const double* people_s,
		const double* needs_budget, double* spend_s) {
	if (!ws_.vehicle_pop_demand || !ws_.needs_loaded
			|| people_s == nullptr || needs_budget == nullptr
			|| spend_s == nullptr || city_index >= ws_.cities.size()) {
		return 0.0;
	}
	const char* const names[vehicle_pop_demand::kModalCount] = {
		"truck", "cargo_ship", "cargo_plane"};
	int products[vehicle_pop_demand::kModalCount] = {-1, -1, -1};
	for (int modal = 0; modal < vehicle_pop_demand::kModalCount; ++modal) {
		for (int index = 0; index < ws_.products; ++index) {
			if (ws_.product_names[static_cast<std::size_t>(index)]
					== names[modal]) {
				products[modal] = index;
				break;
			}
		}
	}
	const bool high_income = vehicle_pop_demand::is_high_income(ws_,
		city.nation);
	double total_units = 0.0;
	const std::size_t base = city_index
		* static_cast<std::size_t>(vehicle_pop_demand::kModalCount);
	for (int s = 0; s < kIncomeStrata; ++s) {
		double room = std::max(0.0, needs_budget[s] - spend_s[s]);
		if (!(room > 1e-12) || !(people_s[s] > 0.0)) {
			continue;
		}
		for (int modal = 0; modal < vehicle_pop_demand::kModalCount;
				++modal) {
			const int product = products[modal];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			const double want_tons = vehicle_pop_demand::daily_want_tons(
				modal, s, people_s[s], high_income);
			if (!(want_tons > 1e-15)) {
				continue;
			}
			Market& market = city.markets[static_cast<std::size_t>(
				product)];
			const double price = market.price;
			if (!(price > 0.0) || !std::isfinite(price)) {
				continue;
			}
			const double want_value = want_tons * price;
			const double room_grid = port_to_double(
				port_to_money_floor(room));
			if (!(room_grid > 0.0)) {
				continue;
			}
			double sold_quantity = 0.0;
			const double paid = consume_goods_value(city, product,
				want_value, room_grid, scratch, city_index,
				&sold_quantity);
			if (!(paid > 0.0)) {
				continue;
			}
			spend_s[s] += paid;
			room = std::max(0.0, room - paid);
			const double quantity = paid / price;
			// R8.7 iteracao 2: marca a parcela de varejo das pops no mercado
			// (descontada do bootstrap industrial; OFF nao passa por aqui).
			// `sold_quantity` e' exatamente o que `market.sold` somou.
			market.sold_pop += sold_quantity;
			total_units += quantity;
			const std::size_t slot = base + static_cast<std::size_t>(
				modal);
			if (slot < scratch.vehicle_pop_units.size()) {
				scratch.vehicle_pop_units[slot] += quantity;
			}
		}
	}
	return total_units;
}

void SimCore::consume_government(City& city,
		CityAccumScratch& scratch, std::size_t city_index) {
	if (!ws_.needs_loaded || ws_.government_products.empty()) {
		return;
	}
	// Teto prudencial: a compra institucional não pode consumir mais que uma
	// fração do valor da cesta alimentar diária da cidade. Sem o teto, o
	// computer (preço alto) drenava o orçamento que importa comida em nações
	// sem terra (EGY 1,000 → 0,708 em 365 d).
	double cheapest_food = 0.0;
	for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
		const int product = food_product(slot);
		const double factor = food_calories(product);
		if (factor <= 0.0) {
			continue;
		}
		const double per_calorie = city.markets[product].price / factor;
		if (per_calorie > 0.0
				&& (cheapest_food <= 0.0 || per_calorie < cheapest_food)) {
			cheapest_food = per_calorie;
		}
	}
	double budget = std::max(0.0, port_to_double(city.government_budget));
	if (cheapest_food > 0.0) {
		const double food_value = city.simulation_population
			* kNeedPerCapita * cheapest_food;
		budget = std::min(budget,
			food_value * kGovernmentGoodsFoodShare);
	} else {
		budget = std::min(budget, budget * 0.01);
	}
	// Divisão igual entre os bens institucionais: o computer (caro) não pode
	// consumir a cota inteira e deixar o paper sem compra.
	const double per_product_budget = budget / std::max<std::size_t>(
		1, ws_.government_products.size());
	for (std::size_t index = 0; index < ws_.government_products.size(); ++index) {
		const int product = ws_.government_products[index];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double want = ws_.government_per_capita_day[index]
			* city.simulation_population;
		if (want <= 1e-12) {
			continue;
		}
		Market& market = city.markets[product];
		const double price = market.price;
		if (price <= 0.0) {
			continue;
		}
		double desired_tons = want;
		if (desired_tons * price > per_product_budget) {
			desired_tons = std::max(0.0, per_product_budget) / price;
		}
		if (desired_tons <= 1e-12) {
			continue;
		}
		market.desired += desired_tons;
		// D-091: compra institucional financiada pelo orçamento público.
		market.effective += desired_tons;
		double quantity = std::min(desired_tons,
			std::max(0.0, market.stock));
		if (quantity <= 0.0) {
			continue;
		}
		// B4: debita o contador pela porta unica (ticks) e credita a firma com
		// o MESMO valor - o fecho do Tesouro cai em ticks exatos. Bounded: o
		// pagamento parcial sai dele; a quantidade acompanha o efetivo para
		// conservar bens == dinheiro.
		const double paid = treasury::take_budget(city, quantity * price);
		// D-154: o pagamento em ticks pode arredondar para cima e pedir mais
		// quantidade que o estoque vivo; o clamp fecha o residuo negativo
		// (familia do `flour` no settle / `FRA-PAR paper`).
		const double reconciled = paid / price;
		quantity = std::min(std::max(0.0, market.stock), reconciled);
		if (reconciled > quantity + 1e-12) {
			std::fprintf(stdout,
				"[stock-clamp] site=consume_government day=%d city=%s"
				" product=%d stock=%.12g reconciled=%.12g excess_t=%.12g\n",
				ws_.day, city.id.c_str(), product, market.stock, reconciled,
				reconciled - quantity);
		}
		if (quantity <= 0.0) {
			continue;
		}
		market.stock -= quantity;
		market.demand += quantity;
		market.sold += quantity;
		city.government_goods_spend += paid;
		city.firm_receive(paid);
		city.revenue_by_product[product] += port_to_money(paid);
		scratch.consumed_total[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
		scratch.consumed_today[city_index * scratch.n_products
			+ static_cast<std::size_t>(product)] += quantity;
	}
}
} // namespace ogs
