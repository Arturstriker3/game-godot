// B2/F7.1 (blocos) — sim/blocks/consumption/basket.cpp: needs iniciais,
// repartição da cesta alimentar, custo por nível/categoria, cesta do dia,
// demanda de categoria e mercado de topo. Movido VERBATIM de
// `consumption.cpp`; nenhuma regra, ordem ou número mudou. A renda vive em
// income.cpp, Maslow em maslow.cpp e o consumo em consume.cpp.
#include "../../sim_core.h"

#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>
#include <cmath>

namespace ogs {

void SimCore::init_pop_needs(Pop& pop) const {
	if (pop.level_want.size() != kMaxNeedsLevels) {
		pop.level_want.assign(kMaxNeedsLevels, 0.0);
	}
	if (pop.level_consumed.size() != kMaxNeedsLevels) {
		pop.level_consumed.assign(kMaxNeedsLevels, 0.0);
	}
	if (pop.level_satisfaction.size() != kMaxNeedsLevels) {
		pop.level_satisfaction.assign(kMaxNeedsLevels, 0.0);
	}
	// F7: gasto por nível (custo unitário da cesta para o teto de renda).
	if (pop.level_spend.size() != kMaxNeedsLevels) {
		pop.level_spend.assign(kMaxNeedsLevels, 0.0);
	}
	// `resize` preserva o prefixo: um bem novo não zera o estoque durável.
	if (pop.durable_stock.size() != static_cast<std::size_t>(std::max(0, ws_.products))) {
		pop.durable_stock.resize(static_cast<std::size_t>(std::max(0, ws_.products)), 0.0);
	}
}

// ------------------------------------------------------------------
// R6a — repartição CORRIGIDA da cesta alimentar (rework.basket_split).
// Diagnóstico: docs/economy/rework/R6a_desenho.md. O caminho antigo (loop
// de `phase_income`) reparte a necessidade por shares e a reduz
// multiplicativamente a cada produto; aqui a alocação é proporcional com
// water-filling determinístico, a elasticidade é POR PRODUTO e o orçamento
// corta na ordem de custo/caloria (substituição declarada). Nenhum bem é
// criado: só se compra até o estoque. Somas sempre em ordem fixa de slot.
// ------------------------------------------------------------------
void SimCore::consume_food_basket_split(City& city, std::size_t city_index,
		double need_total, double& budget, double& consumed, double& spend,
		Money& spend_money, CityAccumScratch& scratch) {
	const int product_count = ws_.products;
	const int slot_count = static_cast<int>(ws_.food_products.size());
	if (product_count <= 0 || slot_count <= 0) {
		return;
	}
	if (!std::isfinite(need_total) || !(need_total > 1e-12)) {
		return;
	}
	if (!std::isfinite(budget)) {
		budget = 0.0;
	}
	// Linha da cesta: um único registro por PRODUTO (a lista pode repetir um
	// id; o primeiro slot vence — tratar como conjunto, declarado no doc).
	struct BasketRow {
		int slot = -1;
		int product = -1;
		double factor = 0.0;
		double price = 0.0;
		double stock = 0.0;
		double avail_ge = 0.0;   // A_i = S_i * f_i
		double desire_ge = 0.0;  // passo 1: x_i = N * A_i / A
		double buy_tons = 0.0;   // passo 3: x_i * scale_i / f_i
		double cost_per_cal = 0.0;
		double quantity = 0.0;   // financiado (pós-orçamento)
	};
	std::vector<BasketRow> rows;
	rows.reserve(static_cast<std::size_t>(slot_count));
	std::vector<char> seen(static_cast<std::size_t>(product_count), 0);
	double avail_total = 0.0;
	for (int slot = 0; slot < slot_count; ++slot) {
		const int product = food_product(slot);
		if (product < 0 || product >= product_count) {
			continue;
		}
		if (seen[static_cast<std::size_t>(product)] != 0) {
			continue;  // produto duplicado: conjunto (primeiro slot manda)
		}
		seen[static_cast<std::size_t>(product)] = 1;
		BasketRow row;
		row.slot = slot;
		row.product = product;
		row.factor = food_calories(product);
		const Market& market = city.markets[product];
		row.price = market.price;
		row.stock = std::max(0.0, market.stock);
		// Passo 1: produto inválido (fator/preço) ou sem estoque sai do ativo.
		if (!(row.factor > 0.0) || !(row.price > 0.0)
				|| !(row.stock > 0.0)) {
			continue;
		}
		row.avail_ge = row.stock * row.factor;
		if (!std::isfinite(row.avail_ge) || !(row.avail_ge > 0.0)) {
			continue;
		}
		avail_total += row.avail_ge;  // ordem fixa de slot
		rows.push_back(row);
	}
	if (rows.empty() || !std::isfinite(avail_total)
			|| !(avail_total > 0.0)) {
		// A = 0: não há alocação física. A compra é zero e nada é criado; o
		// desejo físico continua publicado no primeiro produto válido (mesmo
		// fallback do caminho legado) para a IA enxergar a falta.
		for (int slot = 0; slot < slot_count; ++slot) {
			const int product = food_product(slot);
			if (product < 0 || product >= product_count) {
				continue;
			}
			const double factor = food_calories(product);
			Market& market = city.markets[product];
			if (!(factor > 0.0) || !(market.price > 0.0)) {
				continue;
			}
			const double desire_tons = need_total / factor;
			market.desired += desire_tons;
			market.latent += desire_tons;
			if (slot < static_cast<int>(city.pop.desired_by_category.size())) {
				city.pop.desired_by_category[static_cast<std::size_t>(slot)]
					+= desire_tons;
			}
			break;
		}
		return;
	}
	// Passo 1: alvo físico proporcional à disponibilidade.
	for (BasketRow& row : rows) {
		row.desire_ge = need_total * (row.avail_ge / avail_total);
	}
	// Passo 2: water-filling determinístico. Cada passada usa o R do INÍCIO
	// (não o decrementa dentro do laço — isso reproduziria o defeito), limita
	// cada produto pelo estoque e redistribui a sobra entre os não saturados.
	std::vector<double> capacity(rows.size());
	std::vector<double> alloc(rows.size(), 0.0);
	for (std::size_t i = 0; i < rows.size(); ++i) {
		capacity[i] = rows[i].avail_ge;
	}
	double remaining = need_total;
	for (std::size_t pass = 0; pass <= rows.size()
			&& remaining > 1e-12; ++pass) {
		double active_total = 0.0;
		for (std::size_t i = 0; i < rows.size(); ++i) {
			if (capacity[i] > 1e-12) {
				active_total += rows[i].avail_ge;
			}
		}
		if (!(active_total > 0.0)) {
			break;
		}
		double assigned = 0.0;
		for (std::size_t i = 0; i < rows.size(); ++i) {
			if (capacity[i] <= 1e-12) {
				continue;
			}
			const double share = remaining * (rows[i].avail_ge / active_total);
			double take = std::min(share, capacity[i]);
			if (!std::isfinite(take) || take < 0.0) {
				take = 0.0;
			}
			alloc[i] += take;
			capacity[i] = std::max(0.0, capacity[i] - take);
			assigned += take;
		}
		if (!(assigned > 0.0)) {
			break;
		}
		remaining = std::max(0.0, remaining - assigned);
	}
	// Passo 3: elasticidade POR PRODUTO (scale_i, como hoje) e orçamento.
	const double available_budget = std::max(0.0, budget);
	double planned = 0.0;
	for (std::size_t i = 0; i < rows.size(); ++i) {
		BasketRow& row = rows[i];
		const double scale = price_demand_scale(
			row.price, base_price(row.product), kPriceElasticityBasic);
		row.buy_tons = (alloc[i] * scale) / row.factor;
		if (!std::isfinite(row.buy_tons) || row.buy_tons < 0.0) {
			row.buy_tons = 0.0;
		}
		row.buy_tons = std::min(row.buy_tons, row.stock);
		row.cost_per_cal = row.price / row.factor;
		planned += row.buy_tons * row.price;
	}
	double money = available_budget;
	std::vector<std::size_t> order(rows.size());
	for (std::size_t i = 0; i < rows.size(); ++i) {
		order[i] = i;
	}
	if (!(planned <= available_budget)) {
		// Substituição por preço DECLARADA: menor custo por caloria primeiro,
		// desempate por slot. O que não couber fica NÃO consumido.
		std::stable_sort(order.begin(), order.end(),
			[&rows](std::size_t a, std::size_t b) {
				const double ca = rows[a].cost_per_cal;
				const double cb = rows[b].cost_per_cal;
				if (ca < cb) {
					return true;
				}
				if (ca > cb) {
					return false;
				}
				return rows[a].slot < rows[b].slot;
			});
		for (const std::size_t index : order) {
			BasketRow& row = rows[index];
			if (row.buy_tons <= 0.0 || !(row.price > 0.0)) {
				continue;
			}
			const double affordable = money / row.price;
			row.quantity = std::max(0.0,
				std::min(row.buy_tons, affordable));
			row.quantity = std::min(row.quantity, row.stock);
			money = std::max(0.0, money - row.quantity * row.price);
		}
	} else {
		// Orçamento cobre o plano: compra o alvo elástico, em ordem de slot.
		for (BasketRow& row : rows) {
			if (!(row.price > 0.0)) {
				continue;
			}
			row.quantity = std::min(row.buy_tons, row.stock);
			row.quantity = std::min(row.quantity, money / row.price);
			row.quantity = std::max(0.0, row.quantity);
			money = std::max(0.0, money - row.quantity * row.price);
		}
	}
	// Publicação e compra em ordem fixa de slot. `desired`/`latent` são o
	// desejo FÍSICO (D-091/D-092); `effective` é só a quantidade financiada.
	// D-143: o orcamento de compra e' a grade de ticks do caixa
	// (`port_to_money_floor`). O plano acima usa `money` cru; se cada linha
	// arredondasse por conta propria para o tick mais proximo, a soma paga
	// podia exceder o caixa em 1+ tick (cidade cujo orcamento de comida
	// encosta no caixa) e o clamp dos quintis criava dinheiro. O saldo
	// remanescente em ticks limita cada pagamento em sequencia.
	const Money available_money = port_to_money_floor(std::max(0.0, budget));
	Money remaining_money = available_money;
	const std::size_t n_products = static_cast<std::size_t>(product_count);
	for (BasketRow& row : rows) {
		Market& market = city.markets[row.product];
		Money paid_money{};
		if (row.quantity > 0.0 && row.price > 0.0) {
			paid_money = port_to_money(row.quantity * row.price);
			if (paid_money > remaining_money) {
				paid_money = remaining_money;
				row.quantity = paid_money.ticks > 0
					? std::min(row.stock,
						port_to_double(paid_money) / row.price) : 0.0;
				if (row.quantity <= 1e-12) {
					row.quantity = 0.0;
					paid_money = Money{};
				}
			}
		}
		const double paid_units = port_to_double(paid_money);
		const double quantity = row.quantity;
		const double desire_tons = row.desire_ge / row.factor;
		market.desired += desire_tons;
		market.effective += quantity;
		market.latent += std::max(0.0, desire_tons - quantity);
		if (row.slot >= 0 && row.slot
				< static_cast<int>(city.pop.desired_by_category.size())) {
			city.pop.desired_by_category[static_cast<std::size_t>(row.slot)]
				+= desire_tons;
		}
		if (quantity <= 0.0 || paid_units <= 0.0) {
			continue;
		}
		remaining_money -= paid_money;
		budget = port_to_double(remaining_money);
		market.stock = std::max(0.0, market.stock - quantity);
		market.demand += quantity;
		market.sold += quantity;
		spend += paid_units;
		spend_money += paid_money;
		consumed += quantity * row.factor;
		if (row.slot >= 0 && row.slot
				< static_cast<int>(city.pop.consumed_by_category.size())) {
			city.pop.consumed_by_category[static_cast<std::size_t>(row.slot)]
				+= quantity;
		}
		city.revenue_by_product[row.product] += paid_money;
		city.firm_receive(paid_units);
		const std::size_t index = city_index * n_products
			+ static_cast<std::size_t>(row.product);
		if (index < scratch.consumed_total.size()) {
			scratch.consumed_total[index] += quantity;
		}
		if (index < scratch.consumed_today.size()) {
			scratch.consumed_today[index] += quantity;
		}
	}
}

void SimCore::consume_food_basket_split(City& city, std::size_t city_index,
		double need_total, double& budget, double& consumed, double& spend,
		CityAccumScratch& scratch) {
	Money ignored = Money{};
	consume_food_basket_split(city, city_index, need_total, budget, consumed,
		spend, ignored, scratch);
}

double SimCore::level_basket_cost(const City& city,
		int level_index) const {
	if (level_index < 0
			|| level_index >= static_cast<int>(ws_.needs_levels.size())) {
		return 0.0;
	}
	const NeedsLevel& level =
		ws_.needs_levels[static_cast<std::size_t>(level_index)];
	const double population = std::max(0.0, city.simulation_population);
	double cost = 0.0;
	for (const NeedsCategory& category : level.categories) {
		double want = category.per_capita_day * population;
		if (want <= 0.0) {
			continue;
		}
		// Duráveis comprados com poupança: a quantidade declarada é a posse e o
		// fluxo diário de renda precisa cobrir apenas a REPOSIÇÃO anual
		// (`durable_replacement_per_year`), não uma compra por mês. Sem isso o
		// telefone (0,000225 t/mês) custava ~1/3 de toda a renda diária e
		// travava life/luxury em qualquer nação.
		const double replacement = std::clamp(ws_.durable_decay * 365.0, 0.0, 0.99);
		double cheapest = 0.0;  // preço por tonelada-equivalente
		bool has_durable = false;
		double cheapest_durable = 0.0;
		for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
			const int product = category.substitutes[slot];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			const double factor = category.equivalence[slot];
			if (factor <= 0.0) {
				continue;
			}
			const double price = city.markets[product].price;
			if (price <= 0.0) {
				continue;
			}
			const double per_ge = price / factor;
			const bool durable =
				product < static_cast<int>(ws_.product_durable.size())
				&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
			if (durable) {
				if (!has_durable || per_ge < cheapest_durable) {
					has_durable = true;
					cheapest_durable = per_ge;
				}
				continue;
			}
			if (cheapest <= 0.0 || per_ge < cheapest) {
				cheapest = per_ge;
			}
		}
		if (cheapest > 0.0) {
			cost += want * cheapest;
		} else if (has_durable) {
			// Só há substituto durável: cobra a reposição, não a posse inteira.
			cost += want * (replacement / 12.0) * cheapest_durable;
		}
	}
	return cost;
}

double SimCore::category_basket_cost_per_capita(const City& city,
		const NeedsCategory& category) const {
	// Mesma escolha de `level_basket_cost` (menor preço por unidade de
	// equivalência; durável cobra a reposição anual), mas devolvendo o custo
	// por unidade de `per_capita_day` — usado SÓ no colchão do R5b.
	const double replacement = std::clamp(ws_.durable_decay * 365.0, 0.0, 0.99);
	double cheapest = 0.0;
	double cheapest_durable = 0.0;
	bool has_durable = false;
	for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double factor = category.equivalence[slot];
		if (factor <= 0.0) {
			continue;
		}
		const double price = city.markets[product].price;
		if (price <= 0.0) {
			continue;
		}
		const double per_ge = price / factor;
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		if (durable) {
			if (!has_durable || per_ge < cheapest_durable) {
				has_durable = true;
				cheapest_durable = per_ge;
			}
			continue;
		}
		if (cheapest <= 0.0 || per_ge < cheapest) {
			cheapest = per_ge;
		}
	}
	if (cheapest > 0.0) {
		return cheapest;
	}
	if (has_durable) {
		return (replacement / 12.0) * cheapest_durable;
	}
	return 0.0;
}

double SimCore::full_basket_daily_pc(const City& city,
		double food_unit_cost) const {
	// Composição declarada (R5-D7/§2.2): comida do degrau 0 aos preços do dia
	// MAIS as categorias não-alimentares dos níveis 0..2 (serviços básicos,
	// conforto e luxo). O aluguel (degrau 1) NÃO entra: é reserva, não cesta.
	double cost = std::max(0.0, kNeedPerCapita) * std::max(0.0, food_unit_cost);
	const int levels = std::min(static_cast<int>(ws_.needs_levels.size()),
		kMaxNeedsLevels);
	for (int level_index = 0; level_index < levels; ++level_index) {
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		for (const NeedsCategory& category : level.categories) {
			if (level_index == ws_.needs_food_level
					&& category.id == std::string("food")) {
				continue;
			}
			cost += std::max(0.0, category.per_capita_day)
				* category_basket_cost_per_capita(city, category);
		}
	}
	return cost;
}

void SimCore::food_basket_cost(const City& city, double need,
		double& local_cost, double& import_cost, double& per_ge) const {
	local_cost = 0.0;
	import_cost = 0.0;
	per_ge = 0.0;
	const int slots = std::min(
		static_cast<int>(ws_.food_products.size()), kMaxFoodProducts);
	if (slots <= 0) {
		return;
	}
	// Uma passada: guarda a disponibilidade e o preço por tonelada-equivalente
	// de cada slot (evita repetir a busca de fator calórico, que é O(slots)).
	double stock_ge[kMaxFoodProducts];
	double unit_price[kMaxFoodProducts];
	double total_avail = 0.0;
	double cheapest = 0.0;
	double cheapest_import = 0.0;
	for (int slot = 0; slot < slots; ++slot) {
		const int product = food_product(slot);
		const double factor = food_calories(product);
		stock_ge[slot] = 0.0;
		unit_price[slot] = 0.0;
		if (factor <= 0.0) {
			continue;
		}
		stock_ge[slot] = std::max(0.0, city.markets[product].stock) * factor;
		total_avail += stock_ge[slot];
		const double price = city.markets[product].price;
		if (price > 0.0) {
			unit_price[slot] = price / factor;
			if (cheapest <= 0.0 || unit_price[slot] < cheapest) {
				cheapest = unit_price[slot];
			}
		}
		// CIF conhecido: origem efetiva + tarifa (sem o frete, que é serviço
		// doméstico do comprador). É o preço que o importador realmente paga.
		const double cif = city.import_price[product];
		if (cif > 0.0) {
			const double unit = cif / factor;
			if (cheapest_import <= 0.0 || unit < cheapest_import) {
				cheapest_import = unit;
			}
		}
	}
	if (cheapest_import <= 0.0) {
		cheapest_import = cheapest;
	}
	if (cheapest <= 0.0) {
		cheapest = cheapest_import;
	}
	if (cheapest <= 0.0) {
		return;
	}
	if (total_avail <= 0.0 || need <= 0.0) {
		import_cost = std::max(0.0, need) * cheapest_import;
		per_ge = cheapest_import;
		return;
	}
	// Mesma proporção de disponibilidade usada na compra (B3). O custo é o da
	// cesta que a cidade consegue montar hoje; o que faltar para a necessidade
	// é importado ao CIF conhecido.
	double covered = 0.0;
	for (int slot = 0; slot < slots; ++slot) {
		if (stock_ge[slot] <= 0.0 || unit_price[slot] <= 0.0) {
			continue;
		}
		const double want = std::min(need, need * (stock_ge[slot] / total_avail));
		local_cost += want * unit_price[slot];
		covered += want;
	}
	const double residual = std::max(0.0, need - covered);
	import_cost = residual * cheapest_import;
	per_ge = (local_cost + import_cost) / need;
}

bool SimCore::category_top_market(City& city,
		const NeedsCategory& category, Market*& market, double& factor,
		double& durable_scale) {
	// Substituto PREFERIDO da categoria: o primeiro com preço de mercado e
	// equivalência válidas. É nele que o desejo da categoria é registrado como
	// sinal de mercado (a cesta tenta os substitutos nesta ordem).
	for (std::size_t slot = 0; slot < category.substitutes.size(); ++slot) {
		const int product = category.substitutes[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		const double slot_factor = category.equivalence[slot];
		if (slot_factor <= 0.0 || city.markets[product].price <= 0.0) {
			continue;
		}
		const bool durable =
			product < static_cast<int>(ws_.product_durable.size())
			&& ws_.product_durable[static_cast<std::size_t>(product)] != 0;
		market = &city.markets[product];
		factor = slot_factor;
		durable_scale = durable
			? std::clamp(ws_.durable_decay * 365.0 / 12.0, 0.0, 1.0) : 1.0;
		return true;
	}
	return false;
}

void SimCore::register_category_demand(City& city,
		const NeedsCategory& category, double want_ge) {
	if (want_ge <= 0.0) {
		return;
	}
	Market* market = nullptr;
	double factor = 0.0;
	double durable_scale = 1.0;
	if (!category_top_market(city, category, market, factor, durable_scale)) {
		return;
	}
	if (durable_scale <= 0.0) {
		return;
	}
	// Desejo declarado do tamanho da NECESSIDADE, independentemente de renda
	// ou estoque: é o sinal que a IA lê (`market.shortage`) para abrir a
	// cadeia do bem final. A compra efetiva fica na consume_category e
	// respeita orçamento e estoque; nada é comprado aqui. Como não há renda
	// por trás, o valor entra também em `latent`: a IA vê a escassez, mas o
	// preço não sobe por desejo sem poder de compra.
	const double desired_tons = want_ge / factor * durable_scale;
	market->desired += desired_tons;
	market->latent += desired_tons;
}
} // namespace ogs
