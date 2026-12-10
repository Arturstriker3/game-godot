// Módulo de domínio: produção — capacidade, extração, receitas e matérias-primas
// (S10 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../bop.h"
#include "../../efficiency.h"
#include "../../goods_demand.h"
#include "../../goods_seed.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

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
void SimCore::phase_production() {
	// 4. Produção: cada construção declara insumo e produto. A produção segue
	// as vendas do dia anterior (com folga de estoque), limitada pela
	// capacidade, pela aptidão territorial e pelos insumos disponíveis.
	// Capacidade por cidade/produto, calculada uma vez por dia. Antes, cada
	// construção varria TODAS as construções do mundo para achar a capacidade
	// local do seu produto — O(construções²), inviável em escala mundial.
	std::vector<std::array<double, kMaxProducts>> capacity_by_city_product(
		ws_.cities.size());
	for (auto& slots : capacity_by_city_product) {
		slots.fill(0.0);
	}
	for (const Building& building : ws_.buildings) {
		if (building.output_product < 0 || building.output_product >= ws_.products) {
			continue;
		}
		const auto found = ws_.city_lookup.find(building.city);
		if (found == ws_.city_lookup.end()) {
			continue;
		}
		// G — a lavoura com plano sazonal NÃO produz diariamente: a safra entra
		// em `phase_agriculture` dentro da janela de colheita. Somar a
		// capacidade da fazenda aqui contaria a mesma tonelada duas vezes.
		if (crop_planned_at(static_cast<std::size_t>(found->second),
				building.output_product)) {
			continue;
		}
		capacity_by_city_product[static_cast<std::size_t>(found->second)]
			[building.output_product] += building.capacity * building.output_scale;
	}

	// S16: a produção é independente por cidade (cada construção escreve só na
	// própria cidade e em si mesma; lê só dados globais imutáveis no dia). Os
	// acumuladores `produced`/`produced_today` são somas de double por produto:
	// para o resultado ser bit-idêntico ao serial (que soma na ordem do vetor
	// global `ws_.buildings`), cada construção grava a própria contribuição num
	// scratch indexado pelo seu índice global, e uma passada serial reduz em
	// ordem crescente de índice de construção — a MESMA ordem do loop serial.
	const std::size_t n_buildings = ws_.buildings.size();
	const std::size_t n_products = static_cast<std::size_t>(ws_.products);
	std::vector<double> produced_scratch(n_buildings * n_products, 0.0);
	std::vector<double> produced_today_scratch(n_buildings * n_products, 0.0);

	// ESCALA §17/G4 (rework.day0_goods + basket_reanchor): o varejo de bens
	// finais produz contra a DEMANDA CORRENTE financiada no dia anterior, nao
	// so' contra `sold_prev`. Sem venda no dia 1 a planta ficava no piso de
	// bootstrap e a familia nao tinha o que comprar (o loop sem saida que o
	// G2 mediu em 0,55% do alvo). O sinal e' `market.effective` do consumo
	// anterior (demanda COM orcamento), nunca o desejo latente.
	const bool g4_demand = ws_.day0_goods && ws_.day0_realistic
		&& ws_.basket_reanchor;
	std::vector<char> final_good(n_products, 0);
	if (g4_demand) {
		for (std::size_t product = 0; product < n_products; ++product) {
			final_good[product] = goods_seed::is_final_goods(
				ws_.product_names[product]) ? 1 : 0;
		}
	}
	const bool demand_prev_ready = g4_demand
		&& ws_.goods_demand_prev.size()
			== ws_.cities.size() * n_products;
	// ESCALA §17.14 (C-TRADE-COVERAGE): cobertura mundial de 30 d por produto,
	// lida uma vez por dia. So' com `day0_goods` ON — OFF nao le o anel.
	std::vector<double> input_coverage;
	if (ws_.day0_goods) {
		input_coverage.resize(n_products, 1.0);
		for (std::size_t product = 0; product < n_products; ++product) {
			input_coverage[product] = ws_.world_price.row(
				static_cast<int>(product), ws_.day).coverage;
		}
	}
	// G4 (2a correcao): o varejo e' NACIONAL. A cidade sem planta nao tem
	// como sinalizar producao so' pelo estoque local; o comercio move estoque,
	// nao encomenda. Por isso a demanda corrente e a capacidade sao agregadas
	// por nacao x produto e o alvo de cada planta e' a fatia de capacidade
	// dela no total nacional. O estoque nacional define o alvo de reposicao —
	// a mesma formula de `sold_prev`, agora no mercado que a firma atende.
	std::map<std::string, std::vector<double>> national_demand;
	std::map<std::string, std::vector<double>> national_stock;
	std::map<std::string, std::vector<double>> national_capacity;
	// ESCALA §17.14 (C-DERIVED-DEMAND): vendas do dia anterior e necessidade
	// derivada da BOM por nacao x produto. Só com `day0_goods` ON — OFF não
	// aloca, não lê e não muda nenhuma expressão do caminho legado.
	std::map<std::string, std::vector<double>> national_sold_prev;
	std::map<std::string, std::vector<double>> national_derived;
	if (demand_prev_ready) {
		for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
			const City& city = ws_.cities[ci];
			std::vector<double>& demand = national_demand[city.nation];
			std::vector<double>& stock = national_stock[city.nation];
			std::vector<double>& capacity = national_capacity[city.nation];
			if (demand.empty()) {
				demand.assign(n_products, 0.0);
				stock.assign(n_products, 0.0);
				capacity.assign(n_products, 0.0);
			}
			std::vector<double>* sold = nullptr;
			if (ws_.day0_goods) {
				sold = &national_sold_prev[city.nation];
				if (sold->empty()) {
					sold->assign(n_products, 0.0);
				}
			}
			for (std::size_t product = 0; product < n_products; ++product) {
				const std::size_t offset = ci * n_products + product;
				const bool is_final = final_good[product] != 0;
				if (is_final) {
					demand[product] += std::max(0.0,
						ws_.goods_demand_prev[offset]);
				}
				// OFF: só os finais, como sempre. ON: todos os produtos — o
				// alvo derivado usa estoque e capacidade NACIONAIS do
				// intermediário/raiz.
				if (is_final || ws_.day0_goods) {
					stock[product] += std::max(0.0,
						city.markets[product].stock);
					capacity[product] += capacity_by_city_product[ci][product];
				}
				if (sold != nullptr) {
					(*sold)[product] += std::max(0.0,
						city.markets[product].sold_prev);
				}
			}
		}
	}
	// §17.14 (C-DERIVED-DEMAND): necessidade TRANSITIVA da BOM a partir da
	// demanda financiada dos finais, escalada pela realização do downstream.
	//
	//   realização_N = min(1, Σ_f sold_prev_f / Σ_f demanda_financiada_f)
	//   need_N[f]    = demanda_financiada_f × realização_N      (f final)
	//   need_N[p]    = Σ_r [ need_N[output(r)] × qty(p,r) / yield(r) ]
	//
	// A propagação usa a primeira receita do produto e para na raiz declarada
	// (`kind=raw`), a MESMA composição da fechadura do seed (§17, `add_need`).
	// Nenhum coeficiente novo: só `recipes.json`. Sem venda final realizada, a
	// cadeia não recebe demanda derivada (não se produz para o que ninguém
	// absorve).
		if (demand_prev_ready && ws_.day0_goods) {
		// §17.16 (C-DERIVED-DEMAND): a lavoura posta a compra de fertilizante
		// na camada de comércio (`trade.cpp`, `city_input_demand`), mas
		// `fertilizer` nao esta' em `kLevels` (bem final): a propagacao
		// transitiva a partir dos finais nunca o alcanca (`final_good[fert]=0`
		// -> `need_N[fert]=0`) e a fabrica seguia so' `sold_prev`, num
		// equilibrio baixo que so' o bootstrap de 10 dias rompia. A MESMA
		// demanda postada entra aqui como necessidade derivada por nacao —
		// ANTES da caminhada da BOM — para descer para `gas`/`phosphate` com
		// os `input_qty` da receita, como a de qualquer consumidor. Nenhum
		// coeficiente novo e nenhuma tonelada consumida nova (a compra real
		// continua saindo so' de `buy_fertilizer`). E' fluxo realizado, entao
		// NAO recebe o fator de realizacao dos finais.
		std::map<std::string, std::vector<double>> agriculture_need;
		{
			const std::vector<double> agriculture_posted =
				agriculture_fertilizer_demand_posted(ws_);
			const std::size_t posted_expected =
				ws_.cities.size() * n_products;
			if (agriculture_posted.size() == posted_expected) {
				for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
					std::vector<double>& posted_need =
						agriculture_need[ws_.cities[ci].nation];
					if (posted_need.empty()) {
						posted_need.assign(n_products, 0.0);
					}
					for (std::size_t product = 0; product < n_products;
							++product) {
						const double posted =
							agriculture_posted[ci * n_products + product];
						if (posted > 0.0) {
							posted_need[product] += posted;
						}
					}
				}
			}
			// F2: o insumo da lavoura segue o CONSUMIDO do dia (compra real
			// em `agriculture.cpp`), nao o posted dos planos. O posted da
			// lavoura e' a taxa do plantio, nao uma venda realizada; sem este
			// corte a fabrica de fertilizante produz para o plano e o
			// fosfato/gas herdam o dump pela BOM. Gated por B2B: OFF identico.
			//
			// F2/a1: mesma janela `inventory_cover_days` do alvo. O fator e'
			// a razao das somas postado/consumido dos ultimos `cover` dias;
			// janela vazia (d0/load antigo) cai no fator de 1 dia de antes.
			if (b2b_on()) {
				std::map<std::string, double> posted_today;
				std::map<std::string, double> consumed_today;
				std::map<std::string, char> keys;
				for (auto& entry : agriculture_need) {
					double posted_total = 0.0;
					for (const double value : entry.second) {
						posted_total += std::max(0.0, value);
					}
					posted_today[entry.first] = posted_total;
					keys[entry.first] = 1;
					const auto actual =
						ws_.agri_fertilizer_today_by_nation.find(
							entry.first);
					consumed_today[entry.first] = actual
						!= ws_.agri_fertilizer_today_by_nation.end()
						? std::max(0.0, actual->second) : 0.0;
				}
				for (const auto& row : ws_.agri_posted_window) {
					keys[row.first] = 1;
				}
				for (const auto& row : ws_.agri_consumed_window) {
					keys[row.first] = 1;
				}
				const int cover = std::max(1,
					static_cast<int>(std::floor(
						ws_.inventory_cover_days)));
				if (ws_.agri_window_day != ws_.day) {
					const int pos = ws_.agri_window_pos % cover;
					for (const auto& key : keys) {
						std::vector<double>& posted_row =
							ws_.agri_posted_window[key.first];
						if (posted_row.size() != static_cast<std::size_t>(
								cover)) {
							posted_row.assign(
								static_cast<std::size_t>(cover), 0.0);
						}
						std::vector<double>& consumed_row =
							ws_.agri_consumed_window[key.first];
						if (consumed_row.size() != static_cast<std::size_t>(
								cover)) {
							consumed_row.assign(
								static_cast<std::size_t>(cover), 0.0);
						}
						const auto posted_found =
							posted_today.find(key.first);
						posted_row[static_cast<std::size_t>(pos)] =
							posted_found == posted_today.end() ? 0.0
								: std::max(0.0, posted_found->second);
						const auto consumed_found =
							consumed_today.find(key.first);
						consumed_row[static_cast<std::size_t>(pos)] =
							consumed_found == consumed_today.end() ? 0.0
								: std::max(0.0, consumed_found->second);
					}
					ws_.agri_window_pos = (pos + 1) % cover;
					ws_.agri_window_filled = std::min(cover,
						ws_.agri_window_filled + 1);
					ws_.agri_window_day = ws_.day;
				}
				for (auto& entry : agriculture_need) {
					const auto posted_found =
						ws_.agri_posted_window.find(entry.first);
					const auto consumed_found =
						ws_.agri_consumed_window.find(entry.first);
					if (posted_found == ws_.agri_posted_window.end()
							|| consumed_found
								== ws_.agri_consumed_window.end()) {
						continue;
					}
					double posted_sum = 0.0;
					double consumed_sum = 0.0;
					for (const double value : posted_found->second) {
						posted_sum += std::max(0.0, value);
					}
					for (const double value : consumed_found->second) {
						consumed_sum += std::max(0.0, value);
					}
					if (posted_sum <= 1e-9) {
						continue;
					}
					// Mesmo piso do mecanismo existente: a necessidade e' o
					// fluxo realizado. Zero real => zero alvo (nada de
					// numero novo); o risco de espiral e' decisao aberta.
					const double factor = std::clamp(
						consumed_sum / posted_sum, 0.0, 1.0);
					for (double& value : entry.second) {
						value = std::max(0.0, value) * factor;
					}
				}
			}
		}
		auto seed_nation = [&](const std::string& nation,
				const std::vector<double>* final_need) {
			double demand_total = 0.0;
			double sold_total = 0.0;
			const auto sold_found = national_sold_prev.find(nation);
			if (final_need != nullptr && final_need->size() == n_products) {
				for (std::size_t product = 0; product < n_products;
						++product) {
					if (final_good[product] == 0) {
						continue;
					}
					demand_total += (*final_need)[product];
					if (sold_found != national_sold_prev.end()) {
						sold_total += sold_found->second[product];
					}
				}
			}
			const double realization = demand_total > 1e-9
				? std::clamp(sold_total / demand_total, 0.0, 1.0) : 0.0;
			std::vector<double>& need = national_derived[nation];
			need.assign(n_products, 0.0);
			std::vector<double> frontier(n_products, 0.0);
			if (final_need != nullptr && realization > 0.0
					&& final_need->size() == n_products) {
				for (std::size_t product = 0; product < n_products;
						++product) {
					if (final_good[product] == 0) {
						continue;
					}
					const double seeded = (*final_need)[product]
						* realization;
					need[product] += seeded;
					frontier[product] = seeded;
				}
			}
			// A compra da lavoura entra no FRONTEIRA antes da caminhada: o
			// fertilizante e' intermediario para a BOM (gas/fosfato) mesmo
			// nao sendo bem final. Sem o fator de realizacao (fluxo pago).
			const auto agriculture_found = agriculture_need.find(nation);
			if (agriculture_found != agriculture_need.end()) {
				for (std::size_t product = 0; product < n_products;
						++product) {
					const double posted = agriculture_found->second[product];
					if (posted > 0.0) {
						need[product] += posted;
						frontier[product] += posted;
					}
				}
			}
			bool any = false;
			for (std::size_t product = 0; product < n_products; ++product) {
				if (frontier[product] > 1e-9) {
					any = true;
					break;
				}
			}
			if (!any) {
				return;
			}
			for (int depth = 0; depth < kDerivedDemandDepth; ++depth) {
				std::vector<double> next(n_products, 0.0);
				bool changed = false;
				for (std::size_t product = 0; product < n_products;
						++product) {
					const double upstream = frontier[product];
					if (upstream <= 1e-9) {
						continue;
					}
					const int output = static_cast<int>(product);
					// A raiz declarada nǜo desce para a receita
					// (coal/charcoal): a demanda dela jǭ Ǹ o fim da cadeia.
					if (goods_seed::declared_root(ws_, output)) {
						continue;
					}
					const int recipe_index =
						goods_seed::first_recipe(ws_, output);
					if (recipe_index < 0) {
						continue;
					}
					const Recipe& recipe = ws_.recipes[
						static_cast<std::size_t>(recipe_index)];
					if (recipe.yield <= 1e-12) {
						continue;
					}
					for (int slot = 0; slot < recipe.input_count; ++slot) {
						const int input = recipe.inputs[slot];
						if (input < 0 || input >= ws_.products
								|| recipe.input_qty[slot] <= 0.0) {
							continue;
						}
						const double amount = upstream * recipe.input_qty[slot]
							/ recipe.yield;
						next[static_cast<std::size_t>(input)] += amount;
						changed = true;
					}
				}
				if (!changed) {
					break;
				}
				for (std::size_t product = 0; product < n_products; ++product) {
					need[product] += next[product];
					frontier[product] = next[product];
				}
			}
		};
		for (const auto& entry : national_demand) {
			seed_nation(entry.first, &entry.second);
		}
	}
	// ESCALA §19.13 (b2b_v1): termo de FLUXO mundial no alvo do produtor.
	// `contract_world[N][p]` e' o contrato postado pelos compradores FORA de N
	// (o domestico ja' chega pela BOM/agricultura). O alvo usa o piso de fluxo
	// (`target_with_demand_flow`) e o teto do deposito, nunca a capacidade
	// instalada. F2: o piso e' o CASADO do dia anterior (`matched/posted`),
	// nao o posted cru; o `inventory_recovery` existente segue como histerese.
	// Sem posted anterior, o fluxo desejado ainda vale (bootstrap).
	const bool b2b = b2b_on();
	std::map<std::string, std::vector<double>> contract_world;
	if (b2b) {
		reset_b2b_counters_if_new_day();
		// F2: o alvo do produtor B2B e' limitado pelo CASADO do dia anterior,
		// nao pelo posted. A realizacao (`matched / posted`) reusa a histerese
		// `inventory_recovery` no `target_with_demand_flow` abaixo. Sem
		// historico de posted (primeiro dia apos o load/d0), mantem o fluxo
		// desejado para o bootstrap; com posted>0, o fator e' <= 1.
		//
		// F2/a1: o sinal tem a MESMA janela do alvo (`inventory_cover_days`).
		// A razao das somas corta o degrau de 1 dia (fertilizante 542 -> 40);
		// anel vazio = caminho de 1 dia identico ao anterior.
		const double b2b_cover_days = std::max(0.0,
			ws_.inventory_cover_days);
		const int b2b_window_cover = std::max(1,
			static_cast<int>(std::floor(b2b_cover_days)));
		const auto realization_factor = [this, b2b_window_cover](
				std::size_t product) {
			if (b2b_window_cover > 0 && ws_.b2b_window_filled > 0
					&& ws_.b2b_window_cover == b2b_window_cover) {
				const std::size_t n_products = static_cast<std::size_t>(
					std::max(0, ws_.products));
				double posted_sum = 0.0;
				double matched_sum = 0.0;
				for (int slot = 0; slot < b2b_window_cover; ++slot) {
					const std::size_t at =
						static_cast<std::size_t>(slot) * n_products
						+ product;
					if (at < ws_.b2b_posted_window.size()) {
						posted_sum += std::max(0.0,
							ws_.b2b_posted_window[at]);
					}
					if (at < ws_.b2b_matched_window.size()) {
						matched_sum += std::max(0.0,
							ws_.b2b_matched_window[at]);
					}
				}
				if (posted_sum > 1e-9) {
					return std::clamp(matched_sum / posted_sum, 0.0, 1.0);
				}
				return 1.0;
			}
			if (product >= b2b_prev_posted_t_.size()) {
				return 1.0;
			}
			const double posted = std::max(0.0,
				b2b_prev_posted_t_[product]);
			if (posted <= 1e-9) {
				return 1.0;
			}
			const double matched = product < b2b_prev_matched_t_.size()
				? std::max(0.0, b2b_prev_matched_t_[product]) : 0.0;
			return std::clamp(matched / posted, 0.0, 1.0);
		};
		const std::vector<double> contract_flow = b2b_contract_demand();
		const std::size_t expected = ws_.cities.size() * n_products;
		if (contract_flow.size() == expected) {
			std::vector<double> transit(expected, 0.0);
			for (const Shipment& shipment : ws_.in_transit) {
				const auto found = ws_.city_lookup.find(shipment.to_city);
				if (found == ws_.city_lookup.end()) {
					continue;
				}
				const std::size_t offset =
					static_cast<std::size_t>(found->second) * n_products
					+ static_cast<std::size_t>(shipment.product);
				if (offset < transit.size()) {
					transit[offset] += shipment.amount;
				}
			}
			const double cover = std::max(0.0,
				ws_.inventory_cover_days);
			std::vector<double> total(n_products, 0.0);
			std::map<std::string, std::vector<double>> by_nation;
			for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
				const City& city = ws_.cities[ci];
				std::vector<double>& nation_flow = by_nation[city.nation];
				if (nation_flow.empty()) {
					nation_flow.assign(n_products, 0.0);
				}
				for (std::size_t product = 0; product < n_products;
						++product) {
					const std::size_t offset = ci * n_products + product;
					const double flow = std::max(0.0,
						contract_flow[offset]);
					if (flow <= 1e-9) {
						continue;
					}
					const double stock = std::max(0.0,
						city.markets[product].stock);
					const double gap = std::max(0.0,
						flow * cover - (stock + transit[offset]));
					const double room = std::min(flow, gap);
					if (room <= 1e-9) {
						continue;
					}
					total[product] += room;
					nation_flow[product] += room;
				}
			}
			for (const auto& entry : by_nation) {
				std::vector<double> world_flow(n_products, 0.0);
				for (std::size_t product = 0; product < n_products;
						++product) {
					// F2: o fluxo externo desejado so' vale ate' o que o
					// B2B casou ontem; o posted nao e' mais piso do alvo.
					world_flow[product] = std::max(0.0,
						total[product] - entry.second[product])
						* realization_factor(product);
				}
				contract_world[entry.first] = std::move(world_flow);
			}
		}
	}
	auto process_city = [this, &capacity_by_city_product, &produced_scratch,
			&produced_today_scratch, n_products, &final_good,
			demand_prev_ready, &national_demand, &national_stock,
			&national_capacity, &national_derived, &input_coverage,
			&contract_world, b2b](
			std::size_t begin, std::size_t end) {
		for (std::size_t city_index = begin; city_index < end; ++city_index) {
			City& city = ws_.cities[city_index];
			const std::vector<int>& local_buildings =
				ws_.buildings_by_city[city_index];
			for (const int bi : local_buildings) {
				Building& building =
					ws_.buildings[static_cast<std::size_t>(bi)];
				if (ws_.day0_goods) {
					// §17.14 C-TRADE-COVERAGE: diagnostico do dia (runtime).
					building.input_unavailable_product = -1;
					building.input_unavailable_day = ws_.day;
					building.input_unavailable_t = 0.0;
				}
				if (building.output_product < 0
						|| building.output_product >= ws_.products) {
					continue;
				}
				// D-125: planta em troca de produto/modo não produz no dia
				// (transição); a eficiência corrente multiplica a produção.
				if (building.idle_today || building.mothballed) {
					continue;
				}
				const double efficiency = std::clamp(
					building.production_efficiency, 0.0, 1.0);
				// G — lavoura sazonal: a produção diária é suprimida (a safra
				// vem de phase_agriculture na janela de colheita).
				if (crop_planned_at(city_index, building.output_product)) {
					continue;
				}
				const double city_capacity =
					capacity_by_city_product[city_index][building.output_product];
				const double capacity_share = city_capacity > 0.0
					? building.capacity * building.output_scale / city_capacity : 0.0;
				const double sold_prev = city.markets[building.output_product].sold_prev;
				const double labor = building.jobs > 0.0
					? building.workers / building.jobs : 1.0;
				const bool primary = building.recipe < 0 && building.input_product < 0;
				// PARTE E (D-116): energia servida limita a indústria do dia.
				// Sem energia a planta para (piso declarado); a produção cai
				// quase proporcionalmente ao racionamento.
				const bool industrial = !primary;
				const double power_factor = industrial
					? std::clamp(city.power_industry_factor, 0.0, 1.0) : 1.0;
				// D-092: custo unitário de trabalho/opex por unidade de
				// capacidade (mesma proxy de energia/capital da fase de preço) e
				// preço do produto, para a firma cortar produção quando a margem
				// fica negativa.
				// R4a0 (M3): a folha/opex por tonelada do prédio vive no
				// helper; o caminho legado (capacidade nominal, folha
				// observada) é o mesmo de antes, expressão por expressão.
				// R4a (§2.1): com `floor_cost` o corte por margem usa a MESMA
				// régua operada do piso (D2) e o insumo na abertura do dia,
				// para a margem não divergir do piso que forma o preço.
				const bool floor_cost = ws_.prices_rework.floor_cost;
				const double unit_labor_opex = building_unit_labor_opex(
					city, building, floor_cost ? LaborCostSource::Operated
						: LaborCostSource::LegacyNominal);
				const double output_price =
					city.markets[building.output_product].price;
				// Extração: aptidão territorial × eficiência pela qualidade do minério
				// (1.0 quando não há jazida declarada) × produção relativa do
				// ESTÁGIO da mina (D-086: decai com a reserva do estágio, piso 5%).
				Deposit& deposit = city.deposits[building.output_product];
				const double city_fit = std::clamp(
					city.suitability[building.output_product], 0.0, 1.0);
				const double stage_factor = mine_stage_factor(city, building);
				const double suitability = primary
					? city_fit * extraction_efficiency(deposit) * stage_factor
					: 1.0;

				// Capacidade e vendas na mesma unidade (toneladas efetivas).
				const double effective_capacity = city_capacity * suitability;
				// C-COAL-SCALE (§17.15, gated por `day0_goods`): o teto da
				// extração PRIMÁRIA é o teto FÍSICO declarado do depósito
				// (`city.land_capacity`, dado real `max_rate_kt_day`). O seed
				// continua com a capacidade instalada legada ("mina pequena,
				// teto alto"): empregos/opex não incham e o fator de trabalho
				// não estrangula a mina; o alvo segue a demanda derivada
				// (`need_N`) e só a realiza até o teto. `land_capacity` é
				// NOMINAL (como no seed): a aptidão da cidade × o estágio da
				// mina escalam o teto efetivo. A eficiência da QUALIDADE não
				// entra aqui: `max_rate_kt_day` já é o teto FÍSICO declarado
				// do depósito (ela segue no custo e no aprofundamento).
				// Sem depósito rastreado ou sem teto declarado, vale a
				// capacidade efetiva do caminho legado, expressão por
				// expressão.
				bool deposit_limited = false;
				double extraction_ceiling = effective_capacity;
				if (ws_.day0_goods && primary && deposit.tracked) {
					const double declared = std::max(0.0,
						city.land_capacity[building.output_product]);
					if (declared > 1e-9) {
						extraction_ceiling = declared * city_fit * stage_factor;
						deposit_limited = true;
					}
				}
				// Estoque disponível antes da produção de hoje (stock já inclui o que
				// foi produzido nesta passagem; supply é exatamente essa produção).
				const double stock_before = std::max(0.0,
					city.markets[building.output_product].stock
					- city.markets[building.output_product].supply);
				// Repõe metade da distância até o estoque-alvo, para cima ou para baixo.
				// Isso evita tanto a produção infinita (excedente acumulado) quanto a
				// parada brusca quando o estoque está acima do necessário.
				double target = sold_prev;
				double demand_current = 0.0;
				bool national_demand_applied = false;
				// F2/a1: sinal B2B do dia (fluxo do contrato e estoque
				// nacional) guardado para o piso de primeira oferta.
				double b2b_need_rate = 0.0;
				double b2b_stock_level = 0.0;
				if (demand_prev_ready
						&& final_good[static_cast<std::size_t>(
							building.output_product)] != 0) {
					const int product = building.output_product;
					const auto demand_found =
						national_demand.find(city.nation);
					const auto stock_found =
						national_stock.find(city.nation);
					const auto capacity_found =
						national_capacity.find(city.nation);
					if (demand_found != national_demand.end()
							&& stock_found != national_stock.end()
							&& capacity_found != national_capacity.end()) {
						const double nation_daily = std::max(0.0,
							demand_found->second[
								static_cast<std::size_t>(product)]);
						demand_current = nation_daily;
						const double nation_capacity = capacity_found->second[
							static_cast<std::size_t>(product)];
						const double nation_target =
							goods_demand::target_with_demand(0.0,
								nation_daily,
								stock_found->second[
									static_cast<std::size_t>(product)],
								ws_.inventory_cover_days,
								ws_.inventory_recovery);
						// `target` e' NACIONAL aqui: o rateio por capacidade
						// acontece UMA vez, no `desired_output` abaixo
						// (`target * capacity_share`). Multiplicar aqui daria
						// share^2 e afundaria a planta.
						if (nation_target >= 0.0 && nation_capacity > 1e-9) {
							target = nation_target;
							national_demand_applied = true;
						}
					}
				}
				if (national_demand_applied) {
					// Alvo nacional rateado por capacidade (ver bloco acima).
				} else if (sold_prev <= 0.0) {
					// Produtor novo (ou sem vendas) garante a PRIMEIRA oferta
					// observável do produto — e SÓ ela. Industrial
					// (receita/insumo) repõe a capacidade enquanto o estoque
					// estiver abaixo do ALVO de bootstrap: menos que metade do
					// mínimo que um dia de plena capacidade produz (o piso do
					// corte por margem, kProductionMarginFloor, multiplicado
					// pela energia servida). Como o dia de bootstrap produz ao
					// menos esse mínimo, a oferta acontece UMA vez; com estoque
					// acima do alvo e venda zero a produção é zero, como manda
					// o estoque-alvo das demais indústrias. Antes repunha a
					// capacidade cheia TODO dia (mesmo com estoque formado),
					// então a usina sem venda enchia o estoque pagando
					// folha/opex/insumo até fechar (diagnóstico t141).
					const double bootstrap_floor = 0.5 * kProductionMarginFloor
						* effective_capacity * capacity_share * labor
						* power_factor;
					if (industrial) {
						target = stock_before < bootstrap_floor
							? effective_capacity : 0.0;
					} else if (ws_.day0_goods) {
						// §17.14 (C-ROOT-STOCK / C-DERIVED-DEMAND): a raiz
						// primária sem `sold_prev` referencia a DEMANDA do bem
						// na nação — a financiada dos finais
						// (`national_demand`) ou a derivada da BOM
						// (`national_derived`), as MESMAS fontes e a MESMA
						// janela do alvo derivado acima. Antes a taxa diária
						// era a capacidade efetiva: com a âncora de capacidade
						// do gás (23x a demanda mundial) isso despejava
						// 3 x capacidade no d1 (28 dias de venda mundial) e o
						// estoque resultante zerava o alvo por semanas
						// (diagnóstico gas_diag §1.2). O estoque do consumidor
						// e' o NACIONAL, como no alvo derivado.
						double demand_rate = 0.0;
						bool derived_rate_applied = false;
						const std::size_t product_at =
							static_cast<std::size_t>(building.output_product);
						if (demand_prev_ready) {
							const auto demand_found =
								national_demand.find(city.nation);
							if (demand_found != national_demand.end()
									&& product_at
										< demand_found->second.size()) {
								demand_rate = std::max(demand_rate,
									std::max(0.0,
										demand_found->second[product_at]));
							}
							const auto derived_found =
								national_derived.find(city.nation);
							if (derived_found != national_derived.end()
									&& product_at
										< derived_found->second.size()) {
								const double derived_need = std::max(0.0,
									derived_found->second[product_at]);
								if (derived_need > demand_rate) {
									demand_rate = derived_need;
									derived_rate_applied = true;
								}
							}
						}
						// B2B: o contrato de fluxo mundial tambem e' um sinal
						// de demanda para o produtor sem venda (poço/mina).
						if (b2b) {
							const auto contract_found =
								contract_world.find(city.nation);
							if (contract_found != contract_world.end()
									&& product_at
										< contract_found->second.size()) {
								const double contract_need = std::max(0.0,
									contract_found->second[product_at]);
								if (contract_need > demand_rate) {
									demand_rate = contract_need;
									derived_rate_applied = true;
								}
							}
						}
						if (demand_rate > 1e-9) {
							double national_stock_before = stock_before;
							const auto stock_found =
								national_stock.find(city.nation);
							if (stock_found != national_stock.end()
									&& product_at
										< stock_found->second.size()) {
								national_stock_before =
									stock_found->second[product_at];
							}
							target =
								goods_demand::target_with_demand_flow(
									demand_rate, national_stock_before,
									ws_.inventory_cover_days,
									ws_.inventory_recovery);
							if (!(target > 0.0)) {
								target = 0.0;
							}
							if (derived_rate_applied) {
								++city.industry_diag_derived_demand;
							}
						} else {
							// Sem demanda ainda (d1 antes do primeiro
							// consumo, ou nação sem sinal): zero — o mesmo
							// princípio do C-DERIVED-DEMAND, "não se produz
							// para o que ninguém absorve". O estoque de
							// abertura e' a oferta observável; o alvo com
							// demanda assume no dia seguinte. Um piso de
							// capacidade (mesmo o de primeira oferta do ramo
							// industrial) voltaria a despejar 3 x capacidade
							// no d1 com a âncora do gás. Nenhum número
							// calibrado novo.
							target = 0.0;
						}
					} else {
						target = effective_capacity;
					}
				} else {
					const double desired_stock = sold_prev * ws_.inventory_cover_days;
					target = sold_prev
						+ (desired_stock - stock_before) * ws_.inventory_recovery;
				}
				// §17.14 (C-DERIVED-DEMAND): o intermediário/raiz usa o MAIOR
				// entre o alvo da venda local e o alvo da necessidade derivada
				// da BOM (demanda financiada dos finais × realização). A
				// reposição é a mesma fórmula de estoque-alvo, agora com o
				// estoque NACIONAL que a firma atende (varejo nacional, G4).
				if (ws_.day0_goods && demand_prev_ready
						&& !national_demand_applied) {
					const int product = building.output_product;
					const auto derived_found = national_derived.find(city.nation);
					const auto derived_stock = national_stock.find(city.nation);
					const auto derived_capacity =
						national_capacity.find(city.nation);
					if (derived_found != national_derived.end()
							&& derived_stock != national_stock.end()
							&& derived_capacity != national_capacity.end()
							&& static_cast<std::size_t>(product)
								< derived_found->second.size()) {
						const std::size_t at =
							static_cast<std::size_t>(product);
						const double need = derived_found->second[at];
						if (need > 1e-9 && derived_capacity->second[at] > 1e-9) {
							// §17.16 (C-DERIVED-DEMAND): o estoque nacional
							// e' do CONSUMIDOR (bootstrap de 10 dias) e nao
							// pode zerar o fluxo que a BOM exige. A variante
							// so' acelera a reposicao abaixo da cobertura e
							// nunca desce da propria necessidade.
							const double derived_target =
								goods_demand::target_with_demand_flow(need,
									derived_stock->second[at],
									ws_.inventory_cover_days,
									ws_.inventory_recovery);
							if (derived_target > target) {
								target = derived_target;
								++city.industry_diag_derived_demand;
							}
						}
					}
				}
				// C-COAL-SCALE: o alvo derivado da BOM pode passar da
				// capacidade SEMEADA, mas nunca do teto do depósito. O
				// bootstrap (sold_prev <= 0) segue a demanda do bem na nação
				// (bloco acima) e a planta rateia por capacidade — o teto só
				// libera a demanda, não inventa produção.
				// ESCALA §19.13 (b2b_v1): o contrato de fluxo e' um piso no
				// alvo do produtor, acima do sinal legado/derivado. Usa o
				// estoque NACIONAL quando ele existe (mesma janela do
				// C-DERIVED-DEMAND) e o estoque local como fallback honesto.
				if (b2b) {
					const int contract_product = building.output_product;
					const auto contract_found =
						contract_world.find(city.nation);
					if (contract_found != contract_world.end()
							&& static_cast<std::size_t>(contract_product)
								< contract_found->second.size()) {
						const double contract_need = std::max(0.0,
							contract_found->second[
								static_cast<std::size_t>(contract_product)]);
						if (contract_need > 1e-9) {
							double contract_stock = stock_before;
							const auto stock_found =
								national_stock.find(city.nation);
							if (stock_found != national_stock.end()
									&& static_cast<std::size_t>(
										contract_product)
										< stock_found->second.size()) {
								contract_stock = stock_found->second[
									static_cast<std::size_t>(
										contract_product)];
							}
							b2b_need_rate = contract_need;
							b2b_stock_level = std::max(0.0,
								contract_stock);
							const double contract_target =
								goods_demand::target_with_demand_flow(
									contract_need, contract_stock,
									ws_.inventory_cover_days,
									ws_.inventory_recovery);
							if (contract_target > target) {
								target = contract_target;
							}
						}
					}
				}
				target = std::clamp(target, 0.0, extraction_ceiling);
				// D-125 (correção): a eficiência limita a CAPACIDADE da planta,
				// não o alvo de vendas. O alvo já vem em toneladas de mercado
				// (`sold_prev` + reposição do estoque-alvo); multiplicá-lo pela
				// eficiência encolhia a produção a cada dia (venda < alvo ×
				// eficiência), levando fazenda/mineira nova a zero antes de
				// repor a primeira venda — e à falência com folha cheia. O teto
				// por construção aplica a eficiência UMA vez (junto da aptidão/
				// estágio da extração), como a curva manda.
				const double building_capacity =
					building.capacity * building.output_scale;
				double desired_output = target * capacity_share * labor
					* power_factor;
				// F2/a1: piso de "primeira oferta" JA existente
				// (`0,5 x kProductionMarginFloor` = 12,5% da capacidade),
				// aplicado ao alvo B2B. So' incide quando ha plano postado
				// ontem E o estoque do consumidor esta abaixo da cobertura
				// (`need x inventory_cover_days`): isso cura o fertilizante
				// (gargalo no comprador) e deixa o gas inerte (estoque alto).
				const double first_offer_floor = 0.5 * kProductionMarginFloor
					* effective_capacity * capacity_share * labor
					* power_factor;
				if (b2b && b2b_need_rate > 1e-9
						&& static_cast<std::size_t>(
							building.output_product)
							< b2b_prev_posted_t_.size()
						&& b2b_prev_posted_t_[static_cast<std::size_t>(
							building.output_product)] > 1e-9
						&& b2b_stock_level < b2b_need_rate
							* std::max(0.0,
								ws_.inventory_cover_days)
						&& desired_output < first_offer_floor) {
					desired_output = first_offer_floor;
				}
				// C-COAL-SCALE: com o teto do depósito declarado, o limite da
				// extração é o teto rateado por capacidade (a mina pequena
				// produz até o teto quando `need_N` pede), não a capacidade
				// instalada semeada. Fora dele, expressão legada intacta.
				const double capped_capacity = deposit_limited
					? extraction_ceiling * capacity_share
					: building_capacity * suitability;
				// §2.3 (R6): a infra da regiao (B5/D-089) vira alavanca REAL da
				// planta INDUSTRIAL pelo MESMO helper do primario. O primario ja'
				// recebe o multiplicador no salario (`region.cpp`), entao expor
				// aqui so' a industria evita dupla contagem. 1,0-1,30, sem numero
				// novo; OFF = 1,0 byte a byte.
				// §2.1 (R6): a manutencao impaga degrada o teto antes de hibernar;
				// o fator reusa a curva da D-126 e age UMA vez, junto da eficiencia.
				double plant_factor = 1.0;
				if (ws_.maintenance_efficiency) {
					plant_factor *= std::clamp(
						building.maintenance_factor, 0.0, 1.0);
				}
				if (ws_.infra_production && building.recipe >= 0
						&& city.region.ready) {
					plant_factor *= infra_productivity_multiplier(city.region);
				}
				desired_output = std::min(desired_output,
					capped_capacity * labor * power_factor * efficiency
						* plant_factor);
				double input_used = 0.0;
				double output = desired_output;
				if (building.recipe >= 0) {
					// Receita industrial (1..6 insumos, yield e subprodutos). A
					// alternativa de menor custo corrente entre as disponíveis na
					// cidade é escolhida a cada dia (determinístico; empate = primeira).
					const int chosen = pick_recipe(city, building.output_product);
					if (chosen >= 0) {
						building.recipe = chosen;
					}
					const Recipe& recipe =
						ws_.recipes[static_cast<std::size_t>(building.recipe)];
					// D-125: rendimentos EFETIVOS da receita (a refinaria no
					// modo diesel/querosene troca as frações do lote). Fora
					// do refino são os próprios valores do dado.
					const double out_yield = eff::main_yield(ws_, building, recipe);
					// D-092 — DEMANDA DA FIRMA POR MARGEM. Custo unitário
					// corrente (insumos + trabalho/opex); com o preço do
					// produto abaixo dele a produção cai proporcionalmente
					// (piso de 25%), e com ela o pedido de insumo. É o canal
					// que impede a demanda industrial de puxar ferro/carvão/
					// petróleo/gás sem fim quando o produto já não paga.
					// R4a0 (M3): receita do PRÓPRIO prédio para o insumo (a
					// receita de co-produto fica na margem, abaixo). O helper
					// mantém a ordem e as expressões do legado.
					const double unit_input_cost = building_unit_input_cost(
						city, building, building.recipe, out_yield,
						floor_cost ? PriceSource::OpenSnapshot
							: PriceSource::Market);
					const double unit_cost = unit_input_cost + unit_labor_opex
						+ (industrial
							? (ws_.power_bybuilding
								? building.power_unit_cost
								: city.power_cost_per_value
									* base_price(
										building.output_product))
							: 0.0);
					// F0 (co-produção): a margem da firma soma o valor das
					// saídas extras. Sem isso a refinaria pareceria deficitária
					// (o custo do petróleo é dividido só pela gasolina) e
					// cortaria produção mesmo com diesel/querosene vendáveis.
					// F0/M3: a receita de co-produto (com o mesmo fallback do
					// preço-base) é preservada no helper; sem isso a refinaria
					// voltaria a parecer deficitária.
					const double unit_byproduct_revenue =
						building_unit_byproduct_revenue(city, building,
							building.recipe, out_yield,
							floor_cost ? PriceSource::OpenSnapshot
								: PriceSource::Market);
					const double margin = output_price + unit_byproduct_revenue
						- unit_cost;
					double margin_scale = 1.0;
					if (unit_cost > 0.0 && margin < 0.0) {
						// Só corta com prejuízo PROFUNDO (> 25% do custo); em
						// -100% chega ao piso. Prejuízo raso não derruba
						// insumo essencial (combustível/material) de imediato.
						const double severity = std::clamp(
							(-margin / unit_cost - kProductionMarginCutStart)
								/ (1.0 - kProductionMarginCutStart),
							0.0, 1.0);
						margin_scale = 1.0
							- (1.0 - kProductionMarginFloor) * severity;
					}
					const double batch = out_yield > 0.0
						? desired_output * margin_scale / out_yield : 0.0;
					double scale = 1.0;
					double worst_coverage = 1.0;
					bool input_unavailable = false;
					for (int slot = 0; slot < recipe.input_count; ++slot) {
						const int input = recipe.inputs[slot];
						const double needed = recipe.input_qty[slot] * batch;
						Market& input_market = city.markets[input];
						input_market.desired += needed;
						// D-091: a usina só pressiona o preço do insumo quando tem
						// venda real no produto (sold_prev > 0). §17.14
						// (C-INPUT-EFFECTIVE): com o combo `day0_goods` ON a
						// planta sem venda TAMBEM publica a demanda efetiva —
						// esconder a demanda deixava o fornecedor e o preço
						// cegos para a planta parada.
						if (sold_prev > 0.0 || ws_.day0_goods) {
							input_market.effective += needed;
						}
						if (needed > 1e-12) {
							scale = std::min(scale, input_market.stock / needed);
							// §17.14 (C-TRADE-COVERAGE): insumo curto e com
							// cobertura mundial < limiar e' ausencia
							// DECLARADA (não zero silencioso).
							if (ws_.day0_goods && input >= 0
									&& input < static_cast<int>(
										input_coverage.size())
									&& std::max(0.0, input_market.stock)
										+ 1e-12 < needed) {
								const double coverage =
									input_coverage[static_cast<std::size_t>(input)];
								if (coverage < kInputCoverageUnavailable
										&& coverage < worst_coverage) {
									worst_coverage = coverage;
									building.input_unavailable_product = input;
									building.input_unavailable_day = ws_.day;
									building.input_unavailable_t = needed
										- std::max(0.0, input_market.stock);
									input_unavailable = true;
								}
							}
						}
					}
					if (input_unavailable) {
						++city.industry_diag_input_unavailable;
					}
					scale = std::clamp(scale, 0.0, 1.0);
					for (int slot = 0; slot < recipe.input_count; ++slot) {
						const int input = recipe.inputs[slot];
						const double used = recipe.input_qty[slot] * batch * scale;
						Market& input_market = city.markets[input];
						input_market.stock = std::max(0.0, input_market.stock - used);
						input_market.demand += used;
						input_market.sold += used;
						city.revenue_by_product[input] += used * input_market.price;
						building.input_value += used * input_market.price;
						input_used += used;
					}
					output = batch * scale * out_yield;
					for (int slot = 0; slot < recipe.byproduct_count; ++slot) {
						const int product = recipe.byproducts[slot];
						const double amount = eff::byproduct_yield(ws_, building,
							recipe, slot) * batch * scale;
						if (amount <= 0.0) {
							continue;
						}
						city.markets[product].stock += amount;
						city.markets[product].supply += amount;
						produced_scratch[static_cast<std::size_t>(bi) * n_products
							+ static_cast<std::size_t>(product)] += amount;
						produced_today_scratch[static_cast<std::size_t>(bi) * n_products
							+ static_cast<std::size_t>(product)] += amount;
					}
				} else if (building.input_product >= 0) {
					const double unit_input_cost = floor_cost
						? building_unit_input_cost(city, building, -1, 1.0,
							PriceSource::OpenSnapshot)
						: city.markets[building.input_product].price
							* building.input_per_output;
					const double unit_cost = unit_input_cost
						+ unit_labor_opex;
					const double margin = output_price - unit_cost;
					double margin_scale = 1.0;
					if (unit_cost > 0.0 && margin < 0.0) {
						// Só corta com prejuízo PROFUNDO (> 25% do custo); em
						// -100% chega ao piso. Prejuízo raso não derruba
						// insumo essencial (combustível/material) de imediato.
						const double severity = std::clamp(
							(-margin / unit_cost - kProductionMarginCutStart)
								/ (1.0 - kProductionMarginCutStart),
							0.0, 1.0);
						margin_scale = 1.0
							- (1.0 - kProductionMarginFloor) * severity;
					}
					const double needed_input = desired_output * margin_scale
						* building.input_per_output;
					Market& input_market = city.markets[building.input_product];
					input_market.desired += needed_input;
					// D-091: mesma regra da receita — pressão de preço só com venda
					// real (sold_prev > 0); a usina ociosa não infla o insumo.
					// §17.14 (C-INPUT-EFFECTIVE): com `day0_goods` ON a planta
					// sem venda publica a demanda efetiva (não esconde D-091).
					if (sold_prev > 0.0 || ws_.day0_goods) {
						input_market.effective += needed_input;
					}
					if (ws_.day0_goods && needed_input > 1e-12
							&& std::max(0.0, input_market.stock) + 1e-12
								< needed_input) {
						const int input = building.input_product;
						const double coverage = input >= 0
							&& input < static_cast<int>(input_coverage.size())
							? input_coverage[static_cast<std::size_t>(input)]
							: 1.0;
						if (coverage < kInputCoverageUnavailable) {
							building.input_unavailable_product = input;
							building.input_unavailable_day = ws_.day;
							building.input_unavailable_t = needed_input
								- std::max(0.0, input_market.stock);
							++city.industry_diag_input_unavailable;
						}
					}
					input_used = std::min(needed_input, input_market.stock);
					output = building.input_per_output > 0.0
						? input_used / building.input_per_output : 0.0;

					input_market.stock -= input_used;
					input_market.demand += input_used;
					input_market.sold += input_used;
					// A receita do setor fornecedor inclui a transferência interna entre
					// construções (quando houver cadeia de refino), senão o valor
					// adicionado do fornecedor ficaria negativo.
					city.revenue_by_product[building.input_product] += input_used
						* input_market.price;
					building.input_value = input_used * input_market.price;
				} else if (deposit.tracked) {
					// D-086 (decisão do dono): o recurso NUNCA acaba. A extração NÃO
					// é limitada pelo saldo restante da jazida — a reserva é só
					// REFERÊNCIA de profundidade (escala da curva de custo do
					// aprofundamento). Continuamos debitando `remaining_kt`
					// (contabilidade: cai a 0 e fica lá) e somando `extracted_kt`
					// (o que passou da referência encarece o aprofundamento).
					const double extracted_kt = output / kTonsPerKiloton;
					deposit.remaining_kt = std::max(0.0, deposit.remaining_kt - extracted_kt);
					deposit.extracted_kt += extracted_kt;
					// D-086: a extração também consome o ESTÁGIO corrente. Quando
					// ele fecha, a produção fica no piso até alguém pagar o
					// aprofundamento (o estágio, não a jazida, controla o ritmo).
					if (building.stage_reserve_kt > 1e-12) {
						building.stage_mined_kt = std::min(building.stage_reserve_kt,
							building.stage_mined_kt + extracted_kt);
					}
				}

				city.markets[building.output_product].stock += output;
				city.markets[building.output_product].supply += output;
				// D-125: `utilization` publicado é produção ÷ capacidade
				// (inclui a eficiência); `last_utilization` (base da folha/opex
				// e do AI view) é a OPERAÇÃO sem eficiência — a planta emprega a
				// equipe mesmo aprendendo.
				building.utilization = building.capacity > 0.0
					? output / building.capacity : 0.0;
				building.last_utilization = building.capacity > 0.0
						&& efficiency > 1e-9
					? std::clamp(output / (building.capacity * efficiency), 0.0, 1.0)
					: building.utilization;
				produced_scratch[static_cast<std::size_t>(bi) * n_products
					+ static_cast<std::size_t>(building.output_product)] += output;
				produced_today_scratch[static_cast<std::size_t>(bi) * n_products
					+ static_cast<std::size_t>(building.output_product)] += output;
			}
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city);

	// Redução serial em ordem crescente de índice de construção (a ordem do
	// loop serial original): soma as contribuições de hoje aos totais.
	for (std::size_t bi = 0; bi < n_buildings; ++bi) {
		for (int product = 0; product < ws_.products; ++product) {
			ws_.produced[product] += produced_scratch[bi * n_products
				+ static_cast<std::size_t>(product)];
			ws_.produced_today[product] += produced_today_scratch[bi * n_products
				+ static_cast<std::size_t>(product)];
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseProduction);
}
void SimCore::phase_raw() {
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
	std::vector<double> foreign_scratch(n_cities * n_products, 0.0);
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
				city.firm_receive(revenue);
				city.revenue_by_product[product] += revenue;
				city.exported[product] += sold;
				city.export_value[product] += revenue;
				foreign_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += revenue;
				consumed_total_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += sold;
				consumed_today_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)] += sold;
			}
		}
	};
	pool().parallel_for(ws_.cities.size(), process_city);

	// Redução serial em ordem crescente de cidade e de produto (a ordem do
	// loop serial original).
	for (std::size_t city_index = 0; city_index < n_cities; ++city_index) {
		for (int product = 0; product < ws_.products; ++product) {
			// R3.0 (sonda): exportacao de bens ao fantasma (sem comprador
			// real). Valor e quantidade do mesmo slot do scratch.
			if (ws_.r3.enabled) {
				const std::size_t slot = city_index * n_products
					+ static_cast<std::size_t>(product);
				ws_.r3.note_export_phantom(ws_.cities[city_index].nation,
					ws_.product_names[static_cast<std::size_t>(product)],
					foreign_scratch[slot], consumed_today_scratch[slot]);
			}
			ws_.foreign_cash -= foreign_scratch[city_index * n_products
				+ static_cast<std::size_t>(product)];
			// R3e: a exportacao ao fantasma e' credito de bens no CA,
			// financiada por X (dF = -valor). Com `world_trade` o bloco acima
			// nao roda e o valor e' 0.
			bop::note_x(ws_, ws_.cities[city_index].nation,
				"goods_export_phantom",
				-foreign_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)],
				foreign_scratch[city_index * n_products
					+ static_cast<std::size_t>(product)], 0.0);
			ws_.consumed_total[product] += consumed_total_scratch[city_index * n_products
				+ static_cast<std::size_t>(product)];
			ws_.consumed_today[product] += consumed_today_scratch[city_index * n_products
				+ static_cast<std::size_t>(product)];
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseRaw);
}

// Multiplicador do opex pela profundidade da jazida (1.0 sem reserva).
double SimCore::depth_opex_factor(const Deposit& deposit) {
	if (!deposit.tracked) {
		return 1.0;
	}
	return std::min(kDepthOpexMaxFactor,
		1.0 + std::max(0.0, deposit.depth_m) / kDepthOpexScaleM);
}

// ---------------------------------------------------------------------------
// D-086 — ESTÁGIO DE MINA. A mina tem profundidades de operação; cada estágio
// trabalha uma fatia da reserva restante da jazida e a produção cai com ela.
// As três primeiras funções são estáticas (leem só a cidade/construção) para
// a fase de produção paralela usá-las sem estado.
// ---------------------------------------------------------------------------
bool SimCore::is_mine_building(const City& city, const Building& building) {
	if (building.recipe >= 0 || building.input_product >= 0) {
		return false;  // indústria: não é extração primária
	}
	if (building.output_product < 0 || building.output_product >= kMaxProducts) {
		return false;
	}
	// Só existe estágio onde existe jazida declarada (o mapa de recursos é a
	// fonte: produto sem depósito rastreado mantém a extração ilimitada legada).
	return city.deposits[building.output_product].tracked;
}
double SimCore::mine_stage_factor(const City& city, const Building& building) {
	if (!is_mine_building(city, building)) {
		return 1.0;
	}
	if (building.stage_reserve_kt <= 1e-12) {
		return kMineStageFloor;  // estágio esgotado: "quase nada"
	}
	const double remaining = std::max(0.0, building.stage_reserve_kt
		- building.stage_mined_kt);
	return std::clamp(remaining / building.stage_reserve_kt,
		kMineStageFloor, 1.0);
}
double SimCore::mine_deepen_capacity(const Building& building) {
	return std::max(0.0, building.capacity) * (kMineDeepenCapacityFactor - 1.0);
}
double SimCore::mine_deepen_cost(const City& city,
		const Building& building) const {
	if (!is_mine_building(city, building)) {
		return 0.0;
	}
	const Deposit& deposit = city.deposits[building.output_product];
	const int next_stage = building.stage + 1;
	// Referência de profundidade da jazida (decisão do dono): a reserva NUNCA
	// zera a produção nem bloqueia o aprofundamento — ela só escala o custo da
	// obra. `max(initial, remaining)` é defensivo contra reserva zerada.
	const double reference = std::max(deposit.initial_kt, deposit.remaining_kt);
	// Qualidade: minério pobre exige mover mais rocha por tonelada útil — o
	// MESMO fator da produção (0,5..1) entra invertido no custo (1..2).
	const double quality = std::max(1e-9, extraction_efficiency(deposit));
	// Quanto a extração já passou da referência, até o teto declarado: a mina
	// que já trabalhou muito além da referência fica mais cara, nunca infinita.
	const double extracted_ratio = std::clamp(
		deposit.extracted_kt / std::max(1e-9, reference),
		0.0, kMineDeepenExtractionCostCap);
	return mine_deepen_capacity(building) * kCapitalPerCapacity
		* depth_opex_factor(deposit) / quality
		* std::pow(kMineDeepenStageCostFactor, static_cast<double>(next_stage))
		* (1.0 + kMineDeepenExtractionCostFactor * extracted_ratio);
}
int SimCore::mine_deepen_days(const Building& building) {
	return kMineDeepenBaseDays
		+ kMineDeepenDaysPerStage * std::max(0, building.stage + 1);
}
void SimCore::set_mine_stage(City& city, Building& building, int stage) {
	building.stage = std::max(0, stage);
	const Deposit& deposit = city.deposits[building.output_product];
	// D-086 (decisão do dono): o estágio reivindica uma fatia da reserva de
	// REFERÊNCIA da jazida (não do saldo restante) — o recurso nunca acaba e a
	// extração não encerra a mina.
	const double reference = std::max(deposit.initial_kt, deposit.remaining_kt);
	building.stage_reserve_kt = std::max(1e-9,
		reference * kMineStageReserveShare);
	building.stage_mined_kt = 0.0;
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
