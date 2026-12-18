// Bloco produção (F5.2): a fase diária de produção — capacidade por cidade e
// produto, insumos, rampa e publicação de produção/utilização por construção.
// Movido verbatim de blocks/production/production.cpp (linhas 102-1272).
#include "../../sim_core.h"

#include "../../agriculture_demand.h"
#include "../../efficiency.h"
#include "../../goods_demand.h"
#include "../../goods_seed.h"
#include "../../potential_demand.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../vehicle_inputs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ogs {
namespace {
// D-161 (e): nivel topologico de cada produto no DAG de receitas (produtor
// antes de consumidor). Produtos sem receita/insumo ficam no nivel 0; ciclos
// sao limitados por n_products. Deterministico; so' usado com a flag ON.
std::vector<int> production_product_levels(const WorldState& ws) {
	const int n_products = std::max(0, ws.products);
	std::vector<int> level(static_cast<std::size_t>(n_products), 0);
	if (n_products <= 0) {
		return level;
	}
	const int max_iterations = n_products + 1;
	for (int iteration = 0; iteration < max_iterations; ++iteration) {
		bool changed = false;
		for (const Recipe& recipe : ws.recipes) {
			const int out = recipe.output;
			if (out < 0 || out >= n_products) {
				continue;
			}
			int next_level = 0;
			for (int slot = 0; slot < recipe.input_count; ++slot) {
				const int input = recipe.inputs[slot];
				if (input < 0 || input >= n_products) {
					continue;
				}
				next_level = std::max(next_level,
					level[static_cast<std::size_t>(input)] + 1);
			}
			next_level = std::min(next_level, n_products);
			if (next_level > level[static_cast<std::size_t>(out)]) {
				level[static_cast<std::size_t>(out)] = next_level;
				changed = true;
			}
		}
		for (const Building& building : ws.buildings) {
			const int out = building.output_product;
			const int input = building.input_product;
			if (out < 0 || out >= n_products || input < 0
					|| input >= n_products) {
				continue;
			}
			const int next_level = std::min(n_products,
				level[static_cast<std::size_t>(input)] + 1);
			if (next_level > level[static_cast<std::size_t>(out)]) {
				level[static_cast<std::size_t>(out)] = next_level;
				changed = true;
			}
		}
		if (!changed) {
			break;
		}
	}
	return level;
}
}  // namespace

void SimCore::phase_production() {
	OGS_SIM_PHASE_BEGIN();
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

	// R8.5 iteracao 2 (rework.fleet_replacement_signal): capacidade instalada
	// por nacao x bem de veiculo, para ratear a ancora nacional de reposicao
	// entre as plantas do bem proporcionalmente a capacidade. SO os 3 bens de
	// veiculo (`ws_.fleet_product_*`) com a flag ON; OFF ou demais bens nao
	// alocam, nao leem e mantem o caminho identico.
	std::map<std::string, std::vector<double>> fleet_nation_capacity;
	if (ws_.fleet_replacement_signal) {
		for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
			const std::string& nation = ws_.cities[ci].nation;
			std::vector<double>& capacity = fleet_nation_capacity[nation];
			if (capacity.empty()) {
				capacity.assign(n_products, 0.0);
			}
			// R8.7 (rework.vehicle_inputs): com a flag ON o rateio do sinal
			// 1 nivel aos insumos diretos tambem precisa da capacidade
			// nacional do insumo; agrega todos os produtos uma vez so'.
			if (ws_.vehicle_inputs) {
				for (int product = 0; product < ws_.products; ++product) {
					capacity[static_cast<std::size_t>(product)] +=
						capacity_by_city_product[ci][product];
				}
			} else {
				const int fleet_products[3] = {
					ws_.fleet_product_truck, ws_.fleet_product_ship,
					ws_.fleet_product_plane};
				for (const int product : fleet_products) {
					if (product < 0 || product >= ws_.products) {
						continue;
					}
					capacity[static_cast<std::size_t>(product)] +=
						capacity_by_city_product[ci][product];
				}
			}
		}
	}
	// R8.7 (rework.vehicle_inputs): ancora nacional 1 nivel dos insumos
	// diretos (soma das ancoras das cidades), precomputada uma vez por dia.
	// OFF fica vazio e nao aloca/le.
	std::map<std::string, std::vector<double>> fleet_nation_input_anchor;
	if (ws_.vehicle_inputs && ws_.fleet_replacement_signal
			&& ws_.fleet_acquisition && ws_.fleet_entities) {
		std::vector<double> input_grid;
		vehicle_inputs::fleet_input_anchor_grid(ws_, input_grid);
		const std::size_t expected = ws_.cities.size() * n_products;
		if (input_grid.size() == expected) {
			for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
				const std::string& nation = ws_.cities[ci].nation;
				std::vector<double>& anchor =
					fleet_nation_input_anchor[nation];
				if (anchor.empty()) {
					anchor.assign(n_products, 0.0);
				}
				for (std::size_t product = 0; product < n_products;
						++product) {
					anchor[product] +=
						input_grid[ci * n_products + product];
				}
			}
		}
	}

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
	const std::vector<int> product_level = ws_.b2b_allocation
		? production_product_levels(ws_) : std::vector<int>();
	auto process_city = [this, &capacity_by_city_product, &produced_scratch,
			&produced_today_scratch, n_products, &final_good,
			demand_prev_ready, &national_demand, &national_stock,
			&national_capacity, &national_derived, &input_coverage,
			&contract_world, &fleet_nation_capacity,
			&fleet_nation_input_anchor, &product_level, b2b](
			std::size_t begin, std::size_t end) {
		// D-161 (rework.b2b_allocation): plano por predio para o rateio
		// deterministico entre predios da mesma cidade (e). O caminho OFF
		// executa plano + execucao na mesma ordem e com as mesmas expressoes
		// do codigo legado, predio a predio.
		struct ProductionPlan {
			int bi = -1;
			int output_product = -1;
			double efficiency = 0.0;
			bool valid = false;
			int branch = 0;  // 0 = primario/sem insumo, 1 = receita, 2 = legado
			int recipe_index = -1;
			int input_product = -1;
			double out_yield = 0.0;
			double batch = 0.0;
			double desired_output = 0.0;
			double needed_input = 0.0;
			double scale = 1.0;
			int input_count = 0;
			int inputs[kMaxRecipeInputs] = {};
			double needs[kMaxRecipeInputs] = {};
			bool deposit_tracked = false;
		};
		for (std::size_t city_index = begin; city_index < end; ++city_index) {
			City& city = ws_.cities[city_index];
			const std::vector<int>& local_buildings =
				ws_.buildings_by_city[city_index];
			auto plan_building = [&](const int bi, ProductionPlan& plan) {
				plan = ProductionPlan{};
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
					return;
				}
				// D-125: planta em troca de produto/modo nao produz no dia
				// (transicao); a eficiencia corrente multiplica a producao.
				if (building.idle_today || building.mothballed) {
					return;
				}
				const double efficiency = std::clamp(
					building.production_efficiency, 0.0, 1.0);
				// G — lavoura sazonal: a producao diaria e' suprimida.
				if (crop_planned_at(city_index, building.output_product)) {
					return;
				}
				const double city_capacity =
					capacity_by_city_product[city_index][building.output_product];
				const double capacity_share = city_capacity > 0.0
					? building.capacity * building.output_scale / city_capacity : 0.0;
				const double sold_prev = city.markets[building.output_product].sold_prev;
				// R8.7 iteracao 2 (rework.vehicle_pop_demand): bootstrap olha a
				// venda industrial (sold_prev - varejo das pops); OFF usa o cru.
				const double sold_prev_bootstrap = ws_.vehicle_pop_demand
					? std::max(0.0, sold_prev
						- city.markets[building.output_product].sold_pop_prev)
					: sold_prev;
				const bool bootstrap_branch = ws_.vehicle_pop_demand
					? sold_prev_bootstrap <= 1e-9
					: sold_prev <= 0.0;
				const double labor = building.jobs > 0.0
					? building.workers / building.jobs : 1.0;
				const bool primary = building.recipe < 0 && building.input_product < 0;
				// PARTE E (D-116): energia servida limita a industria do dia.
				const bool industrial = !primary;
				const double power_factor = industrial
					? std::clamp(city.power_industry_factor, 0.0, 1.0) : 1.0;
				const bool floor_cost = ws_.prices_rework.floor_cost;
				const double unit_labor_opex = building_unit_labor_opex(
					city, building, floor_cost ? LaborCostSource::Operated
						: LaborCostSource::LegacyNominal);
				const double output_price =
					city.markets[building.output_product].price;
				Deposit& deposit = city.deposits[building.output_product];
				const double city_fit = std::clamp(
					city.suitability[building.output_product], 0.0, 1.0);
				const double stage_factor = mine_stage_factor(city, building);
				const double suitability = primary
					? city_fit * extraction_efficiency(deposit) * stage_factor
					: 1.0;

				// Capacidade e vendas na mesma unidade (toneladas efetivas).
				const double effective_capacity = city_capacity * suitability;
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
				const double stock_before = std::max(0.0,
					city.markets[building.output_product].stock
					- city.markets[building.output_product].supply);
				double target = sold_prev;
				double demand_current = 0.0;
				bool national_demand_applied = false;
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
						if (nation_target >= 0.0 && nation_capacity > 1e-9) {
							target = nation_target;
							national_demand_applied = true;
						}
					}
				}
				if (national_demand_applied) {
					// Alvo nacional rateado por capacidade (ver bloco acima).
				} else if (bootstrap_branch) {
					const double bootstrap_floor = 0.5 * kProductionMarginFloor
						* effective_capacity * capacity_share * labor
						* power_factor;
					if (industrial) {
						target = stock_before < bootstrap_floor
							? effective_capacity : 0.0;
					} else if (ws_.day0_goods) {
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
				if (ws_.fleet_replacement_signal) {
					const int product = building.output_product;
					if (product == ws_.fleet_product_truck
							|| product == ws_.fleet_product_ship
							|| product == ws_.fleet_product_plane) {
						const double nation_anchor =
							fleet_replacement_nation_product(ws_,
								city.nation, product);
						const auto cap_found =
							fleet_nation_capacity.find(city.nation);
						if (nation_anchor > 0.0
								&& cap_found
									!= fleet_nation_capacity.end()
								&& cap_found->second[
									static_cast<std::size_t>(product)]
									> 1e-9) {
							const double anchor_city = nation_anchor
								* city_capacity
								/ cap_found->second[
									static_cast<std::size_t>(product)];
							if (anchor_city > target) {
								target = anchor_city;
							}
						}
					}
					if (ws_.vehicle_inputs
							&& vehicle_inputs::is_signal_input(ws_,
								product)) {
						const auto anchor_found =
							fleet_nation_input_anchor.find(city.nation);
						const auto cap_found =
							fleet_nation_capacity.find(city.nation);
						if (anchor_found
								!= fleet_nation_input_anchor.end()
								&& cap_found
									!= fleet_nation_capacity.end()
								&& static_cast<std::size_t>(product)
									< anchor_found->second.size()
								&& static_cast<std::size_t>(product)
									< cap_found->second.size()) {
							const double nation_anchor =
								anchor_found->second[
									static_cast<std::size_t>(product)];
							const double nation_capacity =
								cap_found->second[
									static_cast<std::size_t>(product)];
							if (nation_anchor > 0.0
									&& nation_capacity > 1e-9) {
								const double anchor_city =
									nation_anchor * city_capacity
									/ nation_capacity;
								if (anchor_city > target) {
									target = anchor_city;
								}
							}
						}
					}
				}
				target = std::clamp(target, 0.0, extraction_ceiling);
				const double building_capacity =
					building.capacity * building.output_scale;
				double desired_output = target * capacity_share * labor
					* power_factor;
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
				const double capped_capacity = deposit_limited
					? extraction_ceiling * capacity_share
					: building_capacity * suitability;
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
				plan.bi = bi;
				plan.output_product = building.output_product;
				plan.efficiency = efficiency;
				plan.desired_output = desired_output;
				plan.deposit_tracked = deposit.tracked;
				plan.valid = true;
				if (building.recipe >= 0) {
					const int chosen = pick_recipe(city, building.output_product);
					if (chosen >= 0) {
						building.recipe = chosen;
					}
					const Recipe& recipe =
						ws_.recipes[static_cast<std::size_t>(building.recipe)];
					const double out_yield = eff::main_yield(ws_, building, recipe);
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
					const double unit_byproduct_revenue =
						building_unit_byproduct_revenue(city, building,
							building.recipe, out_yield,
							floor_cost ? PriceSource::OpenSnapshot
								: PriceSource::Market);
					const double margin = output_price + unit_byproduct_revenue
						- unit_cost;
					double margin_scale = 1.0;
					if (unit_cost > 0.0 && margin < 0.0) {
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
						if (sold_prev > 0.0 || ws_.day0_goods) {
							input_market.effective += needed;
						}
						if (needed > 1e-12) {
							scale = std::min(scale, input_market.stock / needed);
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
					plan.branch = 1;
					plan.recipe_index = building.recipe;
					plan.out_yield = out_yield;
					plan.batch = batch;
					plan.scale = std::clamp(scale, 0.0, 1.0);
					plan.input_count = recipe.input_count;
					for (int slot = 0; slot < recipe.input_count; ++slot) {
						plan.inputs[slot] = recipe.inputs[slot];
						plan.needs[slot] = recipe.input_qty[slot] * batch;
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
					plan.branch = 2;
					plan.input_product = building.input_product;
					plan.needed_input = needed_input;
				} else {
					plan.branch = 0;
				}
			};
			auto execute_building = [&](ProductionPlan& plan) {
				Building& building =
					ws_.buildings[static_cast<std::size_t>(plan.bi)];
				const int bi = plan.bi;
				const int output_product = plan.output_product;
				const double efficiency = plan.efficiency;
				double input_used = 0.0;
				double output = plan.desired_output;
				if (plan.branch == 1) {
					const Recipe& recipe =
						ws_.recipes[static_cast<std::size_t>(plan.recipe_index)];
					const double batch = plan.batch;
					const double out_yield = plan.out_yield;
					const double scale = plan.scale;
					for (int slot = 0; slot < recipe.input_count; ++slot) {
						const int input = recipe.inputs[slot];
						const double used = recipe.input_qty[slot] * batch * scale;
						Market& input_market = city.markets[input];
						input_market.stock = std::max(0.0, input_market.stock - used);
						input_market.demand += used;
						input_market.sold += used;
						const Money input_value =
							port_to_money(used * input_market.price);
						city.revenue_by_product[input] += input_value;
						building.input_value += input_value;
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
				} else if (plan.branch == 2) {
					Market& input_market = city.markets[plan.input_product];
					double used_input = 0.0;
					if (ws_.b2b_allocation) {
						used_input = std::min(plan.needed_input * plan.scale,
							std::max(0.0, input_market.stock));
					} else {
						used_input = std::min(plan.needed_input,
							input_market.stock);
					}
					input_used = used_input;
					output = building.input_per_output > 0.0
						? input_used / building.input_per_output : 0.0;
					if (ws_.b2b_allocation) {
						input_market.stock = std::max(0.0,
							input_market.stock - input_used);
					} else {
						input_market.stock -= input_used;
					}
					input_market.demand += input_used;
					input_market.sold += input_used;
					const Money input_value =
						port_to_money(input_used * input_market.price);
					city.revenue_by_product[plan.input_product] += input_value;
					building.input_value = input_value;
				} else if (plan.deposit_tracked) {
					Deposit& deposit = city.deposits[output_product];
					const double extracted_kt = output / kTonsPerKiloton;
					deposit.remaining_kt = std::max(0.0, deposit.remaining_kt - extracted_kt);
					deposit.extracted_kt += extracted_kt;
					if (building.stage_reserve_kt > 1e-12) {
						building.stage_mined_kt = std::min(building.stage_reserve_kt,
							building.stage_mined_kt + extracted_kt);
					}
				}
				city.markets[output_product].stock += output;
				city.markets[output_product].supply += output;
				building.utilization = building.capacity > 0.0
					? output / building.capacity : 0.0;
				building.last_utilization = building.capacity > 0.0
						&& efficiency > 1e-9
					? std::clamp(output / (building.capacity * efficiency), 0.0, 1.0)
					: building.utilization;
				produced_scratch[static_cast<std::size_t>(bi) * n_products
					+ static_cast<std::size_t>(output_product)] += output;
				produced_today_scratch[static_cast<std::size_t>(bi) * n_products
					+ static_cast<std::size_t>(output_product)] += output;
			};
			if (!ws_.b2b_allocation) {
				for (const int bi : local_buildings) {
					ProductionPlan plan;
					plan_building(bi, plan);
					if (!plan.valid) {
						continue;
					}
					execute_building(plan);
				}
				continue;
			}
			// D-161 (e): ordem estavel por nivel topologico do DAG de receitas
			// (produtor antes de consumidor); mesmo nivel rateia pro-rata.
			auto level_of = [&](const int bi) {
				const Building& building =
					ws_.buildings[static_cast<std::size_t>(bi)];
				if (building.output_product < 0
						|| static_cast<std::size_t>(building.output_product)
							>= product_level.size()) {
					return 0;
				}
				return product_level[static_cast<std::size_t>(
					building.output_product)];
			};
			std::vector<int> ordered = local_buildings;
			std::stable_sort(ordered.begin(), ordered.end(),
				[&](int left, int right) {
					const int left_level = level_of(left);
					const int right_level = level_of(right);
					if (left_level != right_level) {
						return left_level < right_level;
					}
					return left < right;
				});
			std::size_t pos = 0;
			while (pos < ordered.size()) {
				const int level = level_of(ordered[pos]);
				std::size_t level_end = pos;
				while (level_end < ordered.size()
						&& level_of(ordered[level_end]) == level) {
					++level_end;
				}
				std::vector<ProductionPlan> plans;
				plans.reserve(level_end - pos);
				std::map<int, double> total_need;
				for (std::size_t at = pos; at < level_end; ++at) {
					ProductionPlan plan;
					plan_building(ordered[at], plan);
					if (!plan.valid) {
						continue;
					}
					if (plan.branch == 1) {
						for (int slot = 0; slot < plan.input_count; ++slot) {
							const int input = plan.inputs[slot];
							if (input < 0 || input >= ws_.products) {
								continue;
							}
							total_need[input] += plan.needs[slot];
						}
					} else if (plan.branch == 2 && plan.input_product >= 0
							&& plan.input_product < ws_.products) {
						total_need[plan.input_product] += plan.needed_input;
					}
					plans.push_back(plan);
				}
				std::map<int, double> input_factor;
				for (const auto& entry : total_need) {
					const double need = entry.second;
					if (need <= 1e-12) {
						input_factor[entry.first] = 1.0;
						continue;
					}
					const double stock = std::max(0.0,
						city.markets[entry.first].stock);
					input_factor[entry.first] =
						stock < need ? stock / need : 1.0;
				}
				const auto factor_of = [&](int input) {
					const auto found = input_factor.find(input);
					return found == input_factor.end() ? 1.0 : found->second;
				};
				for (ProductionPlan& plan : plans) {
					if (plan.branch == 1) {
						double scale = 1.0;
						for (int slot = 0; slot < plan.input_count; ++slot) {
							if (plan.needs[slot] > 1e-12) {
								scale = std::min(scale,
									factor_of(plan.inputs[slot]));
							}
						}
						plan.scale = std::clamp(scale, 0.0, 1.0);
					} else if (plan.branch == 2) {
						plan.scale = plan.needed_input > 1e-12
							? factor_of(plan.input_product) : 1.0;
					}
					execute_building(plan);
				}
				pos = level_end;
			}
		}
	};

	pool().parallel_for(ws_.cities.size(), process_city, kPhaseProduction);
	if (ws_.b2b_allocation) {
		b2b_alloc_operated_day_ = -1;
		b2b_alloc_operated_products_ = 0;
		b2b_alloc_operated_.clear();
	}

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
} // namespace ogs
