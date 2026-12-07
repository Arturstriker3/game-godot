#include "sim/goods_seed.h"

#include "agriculture_demand.h"
#include "sim/ai/ai_templates.h"
#include "sim/sim_constants.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace ogs::goods_seed {
namespace {

int product_index(const WorldState& ws, const std::string& id) {
	for (std::size_t i = 0; i < ws.product_names.size(); ++i) {
		if (ws.product_names[i] == id) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

}  // namespace

// §17.2.5: coeficiente de dias do estoque de abertura dos insumos. Fonte
// unica — o plano do seed e o bootstrap do fertilizante leem daqui.
double day0_input_stock_days(const WorldState& ws) {
	return std::max(kDay0GateDays,
		std::clamp(ws.inventory_cover_days, kInputStockDaysFloor, 30.0));
}

// §17.14 (C-DERIVED-DEMAND): a primeira receita do produto e' a mesma regra
// que a fechadura transitiva do seed usa (`add_need`). Publicas para a
// producao derivar a necessidade da BOM pela MESMA composicao do dia 0.
int first_recipe(const WorldState& ws, int product) {
	for (std::size_t i = 0; i < ws.recipes.size(); ++i) {
		if (ws.recipes[i].output == product) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

// §17.14 (C-COAL-ROOT): raiz e' o produto DECLARADO `kind=raw` no goods.json,
// nao "produto sem receita". `coal` declara kind=raw e tem a receita
// `charcoal` (wood -> coal); pela regra antiga ele era fechado como
// intermediario e a cadeia perdia a raiz. Sem o catalogo de kind (fixtures e
// saves antigos), mantem a regra anterior — nenhum produto muda sem dado.
bool declared_root(const WorldState& ws, int product) {
	if (product < 0 || product >= ws.products) {
		return false;
	}
	const std::size_t at = static_cast<std::size_t>(product);
	if (at < ws.product_kind.size() && !ws.product_kind[at].empty()) {
		return ws.product_kind[at] == "raw";
	}
	return first_recipe(ws, product) < 0;
}

namespace {

double recipe_jobs_per_ton(const WorldState& ws, int recipe) {
	if (recipe < 0 || recipe >= static_cast<int>(ws.recipes.size())) {
		return 0.0;
	}
	return std::max(0.0, ws.recipes[static_cast<std::size_t>(recipe)].jobs_per_ton);
}

double existing_capacity(const WorldState& ws, const std::string& city,
		int product) {
	double total = 0.0;
	for (const Building& building : ws.buildings) {
		if (building.city == city && building.output_product == product
				&& building.recipe >= 0) {
			total += std::max(0.0, building.capacity);
		}
	}
	return total;
}

double existing_industrial_jobs(const WorldState& ws, const std::string& city) {
	double total = 0.0;
	for (const Building& building : ws.buildings) {
		if (building.city == city && (building.recipe >= 0
				|| building.input_product >= 0)) {
			total += std::max(0.0, building.jobs);
		}
	}
	return total;
}

std::vector<int> nation_cities(const WorldState& ws, const std::string& nation,
		bool require_icon_min) {
	std::vector<int> cities;
	for (int i = 0; i < static_cast<int>(ws.cities.size()); ++i) {
		const City& city = ws.cities[static_cast<std::size_t>(i)];
		if (city.nation != nation) {
			continue;
		}
		if (require_icon_min) {
			const double cap = kMaxPlantCapacityPer100k
				* city.simulation_population / 100000.0;
			if (cap + 1e-9 < kPlantMinCapacity) {
				continue;
			}
		}
		cities.push_back(i);
	}
	std::sort(cities.begin(), cities.end(), [&ws](int left, int right) {
		const City& a = ws.cities[static_cast<std::size_t>(left)];
		const City& b = ws.cities[static_cast<std::size_t>(right)];
		if (a.simulation_population != b.simulation_population) {
			return a.simulation_population > b.simulation_population;
		}
		return a.id < b.id;
	});
	return cities;
}

double city_power(const City& city) {
	return std::max(0.0, city.simulation_population);
}

void add_row(Plan& plan, Row row) {
	plan.rows.push_back(std::move(row));
}

struct ChainNeed {
	// city -> product -> toneladas por dia de insumo necessario.
	std::map<std::string, std::map<int, double>> need;
	std::map<int, int> depth;
	std::set<std::pair<std::string, int>> visiting;
};

int add_need(const WorldState& ws, ChainNeed& chain, const std::string& city,
		int product, double need, int depth) {
	if (need <= 1e-9 || depth > 12) {
		return depth;
	}
	if (product < 0 || product >= ws.products) {
		return depth;
	}
	const double local = existing_capacity(ws, city, product);
	const double remaining = std::max(0.0, need - local);
	if (remaining <= 1e-9) {
		return depth;
	}
	if (declared_root(ws, product)) {
		// §17.14 (C-COAL-ROOT): raiz declarada (kind=raw), mesmo quando existe
		// receita para o produto (coal). A cadeia para aqui e a raiz e'
		// semeada como mina/lavoura; nao desce para o insumo da receita.
		chain.need[city][product] += remaining;
		chain.depth[product] = std::max(chain.depth[product], depth);
		return depth;
	}
	const int recipe = first_recipe(ws, product);
	if (recipe < 0) {
		// Produto sem receita e sem kind declarado: estoque de abertura
		// (nao inventa mina/fazenda).
		chain.need[city][product] += remaining;
		chain.depth[product] = std::max(chain.depth[product], depth);
		return depth;
	}
	const std::pair<std::string, int> key{city, product};
	if (chain.visiting.count(key) != 0) {
		return depth;
	}
	chain.visiting.insert(key);
	const Recipe& chosen = ws.recipes[static_cast<std::size_t>(recipe)];
	int next_depth = depth + 1;
	if (chosen.yield > 1e-12) {
		for (int slot = 0; slot < chosen.input_count; ++slot) {
			const int input = chosen.inputs[slot];
			if (input < 0 || input >= ws.products) {
				continue;
			}
			const double input_need = remaining * chosen.input_qty[slot]
				/ chosen.yield;
			next_depth = std::max(next_depth,
				add_need(ws, chain, city, input, input_need, depth + 1));
		}
	}
	chain.visiting.erase(key);
	// A necessidade e' registrada DEPOIS dos insumos: a criacao das linhas
	// segue `depth` desc, entao o pai fica depois das fontes.
	chain.need[city][product] += remaining;
	chain.depth[product] = std::max(chain.depth[product], depth);
	return next_depth;
}

double seeded_fraction(int level) {
	// §17.2.1: basic/life = 0,90; luxury = 0,10.
	return level > 0 ? 0.10 : 0.90;
}

// §17.12 leva A (candidata 2): o par (cidade, produto) tem plano de safra
// declarado? O `crop_planned` e' o indice derivado do nucleo (agricultura);
// quando ele nao existe (mundo de teste sem `rebuild_crop_indexes`) cai na
// varredura das definicoes carregadas. Dado existente vence proxy: onde ha'
// plano, a raiz ja' nasce pela safra e nao ganha lavoura inventada.
bool crop_plan_at(const WorldState& ws, std::size_t city_index, int product) {
	if (product < 0 || product >= ws.products) {
		return false;
	}
	const std::size_t at = city_index * static_cast<std::size_t>(ws.products)
		+ static_cast<std::size_t>(product);
	if (at < ws.crop_planned.size()) {
		return ws.crop_planned[at] != 0;
	}
	const std::string& city_id =
		ws.cities[city_index].id;
	for (const CropPlan& plan : ws.crop_plans) {
		if (plan.product == product && plan.city == city_id) {
			return true;
		}
	}
	return false;
}

struct CategoryLevel {
	const char* id;
	int level;
};

// Classificacao §17.1.3 x needs.json (basic/life/luxury). `clothes` e'
// basic; `computer`/`car`/`drone` e as tres linhas de status/tech sao luxo.
const CategoryLevel kLevels[] = {
	{"clothes", 0}, {"shoes", 0}, {"medicine", 0}, {"antibiotics", 0},
	{"vaccines", 0}, {"furniture", 0}, {"appliances", 0}, {"phone", 0},
	{"alcohol", 0}, {"gasoline", 0}, {"luxury_furniture", 1},
	{"premium_spirits", 1}, {"jewelry", 1}, {"computer", 1},
	{"drone", 1}, {"car", 1},
};

}  // namespace

int goods_level(const std::string& id) {
	for (const CategoryLevel& entry : kLevels) {
		if (id == entry.id) {
			return entry.level;
		}
	}
	return 0;
}

bool is_luxury(const std::string& id) {
	return goods_level(id) > 0;
}

bool is_final_goods(const std::string& id) {
	for (const CategoryLevel& entry : kLevels) {
		if (id == entry.id) {
			return true;
		}
	}
	return false;
}

Plan plan(const WorldState& ws, const ProductionData& data,
		const std::map<std::string, double>& nation_goods_value,
		const std::map<std::string, double>& land_room_jobs) {
	Plan plan;
	if (!data.loaded || data.categories.empty()) {
		plan.error = "no_data: goods_production_2026 ausente/vazio";
		return plan;
	}
	if (nation_goods_value.empty()) {
		plan.error = "no_data: valor da cesta por nacao ausente";
		return plan;
	}
	double total_world_value = 0.0;
	for (const ProductionCategory& category : data.categories) {
		total_world_value += std::max(0.0, category.world_value_usd);
	}
	if (total_world_value <= 1e-9) {
		plan.error = "no_data: world_value_usd zerado";
		return plan;
	}
	double world_basket = 0.0;
	for (const auto& row : nation_goods_value) {
		world_basket += std::max(0.0, row.second);
	}
	if (world_basket <= 1e-9) {
		plan.error = "no_data: B_n zerado";
		return plan;
	}
	plan.target_value = world_basket;
	// G5 (§17.4.1): o split do alvo por categoria e' o ICP/COICOP carregado
	// em `goods_consumption_shares`. Sem o dado, cai no share de producao
	// mundial do G1 (proxy declarado do G2) — nunca inventa categoria.
	const bool icp_loaded = ws.goods_consumption_loaded
		&& !ws.goods_consumption_shares.empty();
	// §17.2.4: peso das 16 no emprego manufatureiro. O G1 carrega a share da
	// CLASSE ISIC no VA da manufatura (ou mediana do grupo); somamos cada
	// classe UMA vez por nacao (varias categorias compartilham C26/C21/C31).
	// Sem o dado, o cap_16 fica indisponivel e o teto efetivo segue cap_IND.
	std::map<std::string, double> class_share_16_by_nation;
	{
		std::map<std::string, std::set<std::string>> seen_classes;
		for (const ProductionCategory& category : data.categories) {
			if (category.isic_class.empty()) {
				continue;
			}
			for (const auto& row : category.nations) {
				const auto share = category.class_share_of_manufacturing.find(
					row.first);
				if (share == category.class_share_of_manufacturing.end()) {
					continue;
				}
				if (!seen_classes[row.first].insert(
						category.isic_class).second) {
					continue;
				}
				class_share_16_by_nation[row.first] +=
					std::max(0.0, share->second);
			}
		}
		for (auto& row : class_share_16_by_nation) {
			row.second = std::clamp(row.second, 0.0, 1.0);
		}
	}

	std::vector<Row> final_rows;
	std::set<std::string> final_products;
	double icon_count = 0.0;
	double aggregate_count = 0.0;
	double icon_capacity = 0.0;
	double aggregate_capacity = 0.0;

	for (const ProductionCategory& category : data.categories) {
		CategoryReport report;
		report.id = category.id;
		const int product = product_index(ws, category.id);
		const int recipe = product >= 0 ? first_recipe(ws, product) : -1;
		const double price = product >= 0 && product < ws.products
			? ws.base_prices[static_cast<std::size_t>(product)] : 0.0;
		if (product < 0 || recipe < 0 || !(price > 1e-9)) {
			report.x_required = 0.0;
			plan.categories.push_back(report);
			continue;
		}
		const int level = goods_level(category.id);
		const double fraction = seeded_fraction(level);
		const double production_share = std::max(0.0,
			category.world_value_usd) / total_world_value;
		// §17.2.1: alvo_valor_n,c = B_n x share_ICP(n,c). O share de
		// producao mundial so' e' fallback para nacao sem ICP (declarado).
		double value_target = 0.0;
		if (icp_loaded) {
			for (const auto& row : nation_goods_value) {
				const double nation_value = std::max(0.0, row.second);
				if (nation_value <= 1e-9) {
					continue;
				}
				double icp_share = production_share;
				const auto icp =
					ws.goods_consumption_shares.find(row.first);
				if (icp != ws.goods_consumption_shares.end()
						&& product >= 0
						&& product < static_cast<int>(icp->second.size())) {
					icp_share = std::max(0.0,
						icp->second[static_cast<std::size_t>(product)]);
				}
				value_target += nation_value * icp_share;
			}
		} else {
			value_target = world_basket * production_share;
		}
		report.value_target = value_target;
		report.target_units = value_target / price;
		report.x_required = 0.0;

		// §17.2.2: a CAPACIDADE semeada segue quem o DADO diz que produz
		// (share_n,c), nao o tamanho da demanda da nacao. O total mundial da
		// categoria e' a demanda (ICP) x seed_fraction; a distribuicao entre
		// produtores e' o share do G1. Quem nao produz nao ganha planta: a
		// demanda dele fica para o comercio/importacao e aparece no
		// `shortfall_offer` do canal G5 existente.
		struct NationTarget {
			std::string nation;
			double share = 0.0;
			double target_units = 0.0;
			double seed_units = 0.0;
			double icon_units = 0.0;
		};
		std::vector<NationTarget> targets;
		double share_sum = 0.0;
		double producer_share_sum = 0.0;
		for (const auto& row : category.nations) {
			producer_share_sum += std::max(0.0, row.second);
		}
		if (producer_share_sum > 1e-12) {
			const double world_seed_units = report.target_units * fraction;
			for (const auto& row : category.nations) {
				const double nation_share = std::max(0.0, row.second);
				if (nation_share <= 0.0) {
					continue;
				}
				NationTarget target;
				target.nation = row.first;
				target.share = nation_share / producer_share_sum;
				target.target_units = world_seed_units * target.share;
				target.seed_units = target.target_units;
				if (target.seed_units > 1e-9) {
					targets.push_back(target);
					share_sum += target.share;
				}
			}
		}
		std::sort(targets.begin(), targets.end(),
			[](const NationTarget& a, const NationTarget& b) {
				if (a.share != b.share) {
					return a.share > b.share;
				}
				return a.nation < b.nation;
			});
		// X_c = 1 - epsilon_c; epsilon e' a soma dos shares cujo alvo
		// nacional NAO paga uma planta minima (300 t/dia). Nao e' numero
		// escolhido no olho.
		double epsilon = 0.0;
		for (const NationTarget& target : targets) {
			if (target.seed_units < kPlantMinCapacity) {
				epsilon += target.share;
			}
		}
		const double x_required = std::clamp(1.0 - epsilon, 0.0, 1.0);
		report.x_required = x_required;
		double covered_share = 0.0;

		// Iconicas: top produtores ate' X_c (ou o teto de memoria).
		for (NationTarget& target : targets) {
			if (covered_share >= x_required && icon_count > 0) {
				break;
			}
			if (icon_count >= static_cast<double>(kIconTarget)) {
				break;
			}
			std::vector<int> cities = nation_cities(ws, target.nation, true);
			if (cities.empty()) {
				continue;
			}
			double remaining = target.seed_units;
			double seeded = 0.0;
			bool any = false;
			for (const int city_index : cities) {
				if (remaining <= 1e-9
						|| icon_count >= static_cast<double>(kIconTarget)) {
					break;
				}
				const City& city = ws.cities[static_cast<std::size_t>(city_index)];
				double city_cap = std::min(kPlantMaxCapacity,
					kMaxPlantCapacityPer100k * city.simulation_population
						/ 100000.0);
				city_cap = std::min(city_cap, kPlantHardCap);
				if (city_cap + 1e-9 < kPlantMinCapacity) {
					continue;
				}
				double chunk = std::min(remaining, city_cap);
				if (chunk + 1e-9 < kPlantMinCapacity) {
					continue;
				}
				// Varias plantas no mesmo pais/cidade quando o alvo passa do
				// teto da planta; o teto de memoria e' declarado.
				while (chunk > 1e-9
						&& icon_count < static_cast<double>(kIconTarget)) {
					const double capacity = std::min(chunk, city_cap);
					if (capacity + 1e-9 < kPlantMinCapacity) {
						break;
					}
					Row row;
					row.kind = RowKind::Plant;
					row.good = category.id;
					row.nation = target.nation;
					row.city = city.id;
					row.product = product;
					row.recipe = recipe;
					row.capacity = capacity;
					row.jobs = capacity * recipe_jobs_per_ton(ws, recipe);
					row.iconic = true;
					row.luxury = level > 0;
					final_rows.push_back(row);
					final_products.insert(category.id);
					++icon_count;
					++report.icons;
					seeded += capacity;
					target.icon_units += capacity;
					icon_capacity += capacity;
					remaining -= capacity;
					chunk -= capacity;
					any = true;
					// A planta minima e' o piso; abaixo disso a cauda
					// representa a producao residual.
					if (remaining + 1e-9 < kPlantMinCapacity) {
						break;
					}
				}
				if (remaining + 1e-9 < kPlantMinCapacity) {
					break;
				}
			}
			if (any) {
				covered_share += target.share;
				report.icons += 1;
			}
			(void)seeded;
		}
		report.icon_share = std::min(covered_share, share_sum);
		if (covered_share < x_required) {
			plan.icon_capped_share += std::max(0.0, x_required - covered_share);
		}

		// Cauda: tudo o que o pais nao semeou como icônica (inclui os paises
		// abaixo do corte). Uma linha por cidade x categoria, com `count`
		// publicado. O solo/emprego e' cortado no passo seguinte.
		for (NationTarget& target : targets) {
			const double remaining = std::max(0.0,
				target.seed_units - target.icon_units);
			if (remaining <= 1e-9) {
				continue;
			}
			std::vector<int> cities = nation_cities(ws, target.nation, false);
			if (cities.empty()) {
				continue;
			}
			double weight_total = 0.0;
			for (const int city_index : cities) {
				weight_total += city_power(
					ws.cities[static_cast<std::size_t>(city_index)]);
			}
			if (weight_total <= 1e-9) {
				continue;
			}
			bool any = false;
			for (const int city_index : cities) {
				const City& city = ws.cities[static_cast<std::size_t>(city_index)];
				const double weight = city_power(city) / weight_total;
				const double capacity = remaining * weight;
				if (capacity <= 1e-9) {
					continue;
				}
				Row row;
				row.kind = RowKind::Aggregate;
				row.good = category.id;
				row.nation = target.nation;
				row.city = city.id;
				row.product = product;
				row.recipe = recipe;
				row.capacity = capacity;
				row.jobs = capacity * recipe_jobs_per_ton(ws, recipe);
				row.count = std::max(1.0,
					std::ceil(capacity / kPlantHardCap));
				row.luxury = level > 0;
				final_rows.push_back(row);
				final_products.insert(category.id);
				aggregate_capacity += capacity;
				aggregate_count += row.count;
				any = true;
			}
			if (any) {
				report.tail_share += target.share;
				report.aggregates += 1;
			}
		}
		report.seed_units = 0.0;
		report.value_seed = 0.0;
		plan.categories.push_back(report);
	}

	// Fechadura transitiva: cada linha final puxa os insumos da receita na
	// mesma cidade. A necessidade e' acumulada por cidade x produto e as
	// linhas de insumo sao criadas em ordem de profundidade (fontes antes).
	ChainNeed chain;
	for (const Row& row : final_rows) {
		add_need(ws, chain, row.city, row.product, row.capacity, 0);
	}
	// §17.16 religado: esta linha e' SEED-ONLY. A demanda diaria real da
	// lavoura saiu de `city_input_demand`/`need_N` (a compra em
	// `agriculture.cpp` e' a fonte unica); aqui a taxa do plano serve para
	// DIMENSIONAR a fabrica de fertilizante na fechadura transitiva dos finais
	// e descer para fosfato/gas. So' com `day0_goods` ON (o plano do seed nem
	// e' executado no OFF); sem ela, a fabrica nao existia.
	if (ws.day0_goods) {
		const int fert = fertilizer_product_index(ws);
		const std::size_t products = static_cast<std::size_t>(
			std::max(0, ws.products));
		const std::vector<double> agriculture =
			agriculture_fertilizer_demand(ws);
		if (fert >= 0 && products > 0
				&& agriculture.size() == ws.cities.size() * products) {
			for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
				const double need = agriculture[ci * products
					+ static_cast<std::size_t>(fert)];
				if (need > 0.0) {
					add_need(ws, chain, ws.cities[ci].id, fert, need, 0);
				}
			}
		}
	}
	// ---------------------------------------------------------------------
	// §17.12 leva A (candidata 2): FECHAR A RAIZ NO SEED.
	//
	// A fechadura transitiva acima para no primario SEM receita (`add_need`
	// devolve so' `chain.need`), que ate' aqui virava apenas estoque de
	// abertura de 10 d. Passados os 10 d a cadeia perde a raiz (algodao,
	// petroleo, gas, madeira, minerais...) e a producao final cai. Este bloco
	// semeia a PRODUCAO LOCAL da raiz, dimensionada pela MESMA demanda
	// downstream que o G3/G6 (t/dia que a BOM exige da linha semeada) e pela
	// aptidao real da cidade:
	//   * planta de safra JA' declarada para o par (crop plan) -> o DADO cobre;
	//     nenhuma lavoura paralela e' criada (a producao diaria da fazenda com
	//     plano e' suprimida pelo nucleo de qualquer forma).
	//   * aptidao >= kRootSuitabilityMin -> lavoura/mina local com capacidade
	//     `necessidade / aptidao`, limitada pelo teto fisico de solo do produto
	//     (`land_capacity`, quando declarado). Assim a entrega nominal na
	//     aptidao corrente e' exatamente a demanda downstream.
	//   * sem aptidao -> RAIZ IMPORTADA declarada (nenhum numero inventado):
	//     o estoque de abertura continua e a camada mundial (candidata 3) e'
	//     quem move a tonelada.
	// A tabela de engenharia dos primarios (empregos/salario/opex por t) e' a
	// unica copia do projeto (`ai_templates.cpp`, kPrimaries).
	std::map<std::string, AiTemplate> primary_info;
	for (const PrimaryTemplateInfo& entry : primary_template_table()) {
		AiTemplate info;
		info.resource = entry.resource;
		info.jobs_per_ton = entry.jobs_per_ton;
		info.wage = entry.wage;
		info.opex_per_ton = entry.opex_per_ton;
		primary_info[entry.resource] = info;
	}
	std::vector<Row> root_rows;
	for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
		const City& city = ws.cities[ci];
		const auto city_found = chain.need.find(city.id);
		if (city_found == chain.need.end()) {
			continue;
		}
		for (const auto& product_row : city_found->second) {
			const int product = product_row.first;
			const double need = product_row.second;
			if (need <= 1e-9 || product < 0
					|| product >= static_cast<int>(ws.product_names.size())) {
				continue;
			}
			// §17.14 (C-COAL-ROOT): so' a RAIZ, classificada pelo `kind`
			// DECLARADO (coal e' raw mesmo com a receita `charcoal`).
			// Intermediario ja' ganha linha no laco abaixo.
			if (!declared_root(ws, product)) {
				continue;
			}
			const std::string& good = ws.product_names[
				static_cast<std::size_t>(product)];
			if (crop_plan_at(ws, ci, product)) {
				plan.root_data_t += need;
				plan.root_data_by_good[good] += need;
				continue;
			}
			const double suitability = std::clamp(
				city.suitability[product], 0.0, 1.0);
			if (suitability + 1e-9 < kRootSuitabilityMin) {
				plan.root_imported_t += need;
				plan.root_imported_by_good[good] += need;
				continue;
			}
			// Capacidade nominal para entregar `need` na aptidao declarada.
			double capacity = need / suitability;
			const double land_cap = std::max(0.0,
				city.land_capacity[product]);
			if (land_cap > 1e-9) {
				capacity = std::min(capacity, land_cap);
			}
			const double covered = std::min(need, capacity * suitability);
			if (covered <= 1e-9) {
				plan.root_imported_t += need;
				plan.root_imported_by_good[good] += need;
				continue;
			}
			const double uncovered = std::max(0.0, need - covered);
			plan.root_local_t += covered;
			plan.root_local_by_good[good] += covered;
			if (uncovered > 1e-9) {
				plan.root_imported_t += uncovered;
				plan.root_imported_by_good[good] += uncovered;
			}
			Row row;
			row.kind = RowKind::Aggregate;
			row.good = good;
			row.nation = city.nation;
			row.city = city.id;
			row.product = product;
			row.recipe = -1;
			row.capacity = capacity;
			row.count = std::max(1.0,
				std::ceil(capacity / kPlantHardCap));
			const auto info = primary_info.find(good);
			if (info != primary_info.end()) {
				row.jobs = capacity * info->second.jobs_per_ton;
				row.wage = info->second.wage;
				row.opex = capacity * info->second.opex_per_ton;
			}
			row.root = true;
			row.chain = true;
			plan.root_capacity += capacity;
			++plan.root_rows;
			root_rows.push_back(row);
		}
	}
	// Fontes antes dos pais, como o resto do plano (o apply nao depende da
	// ordem, mas o plano fica legivel como a cadeia).
	for (Row& row : root_rows) {
		add_row(plan, row);
	}
	std::vector<std::pair<int, int>> depth_order;  // (depth, product)
	for (const auto& city_row : chain.need) {
		for (const auto& product_row : city_row.second) {
			const int product = product_row.first;
			const int depth = chain.depth.count(product) != 0
				? chain.depth[product] : 0;
			depth_order.push_back({depth, product});
		}
	}
	std::sort(depth_order.begin(), depth_order.end(),
		[](const std::pair<int, int>& a, const std::pair<int, int>& b) {
			if (a.first != b.first) {
				return a.first > b.first;
			}
			return a.second < b.second;
		});
	std::vector<int> order;
	std::set<int> seen;
	for (const auto& entry : depth_order) {
		if (seen.insert(entry.second).second) {
			order.push_back(entry.second);
		}
	}
	for (const int product : order) {
		const int recipe = first_recipe(ws, product);
		if (recipe < 0) {
			continue;
		}
		// §17.14 (C-COAL-ROOT): raiz declarada ja' ganhou linha de mina no
		// laco acima; nao vira planta de receita (coal nao vira `charcoal`).
		if (declared_root(ws, product)) {
			continue;
		}
		if (product >= 0 && product < static_cast<int>(ws.product_names.size())
				&& final_products.count(ws.product_names[
					static_cast<std::size_t>(product)]) != 0) {
			continue;
		}
		for (const auto& city_row : chain.need) {
			const auto found = city_row.second.find(product);
			if (found == city_row.second.end() || found->second <= 1e-9) {
				continue;
			}
			Row row;
			row.kind = RowKind::Aggregate;
			row.good = ws.product_names[static_cast<std::size_t>(product)];
			row.city = city_row.first;
			row.product = product;
			row.recipe = recipe;
			row.capacity = found->second;
			row.jobs = row.capacity * recipe_jobs_per_ton(ws, recipe);
			row.count = std::max(1.0,
				std::ceil(row.capacity / kPlantHardCap));
			row.chain = true;
			add_row(plan, row);
			aggregate_capacity += row.capacity;
			aggregate_count += row.count;
		}
	}
	// Finais depois das fontes (entram no teto ILO/solo junto com a cadeia).
	for (Row& row : final_rows) {
		plan.rows.push_back(std::move(row));
	}

	// Teto de emprego em cadeia (I >= MFG >= 16) e solo IND. O chamador
	// entrega o espaco livre da zona IND; sem entrada, o limite e' o proprio
	// `day0_industry_jobs_ilo` menos as plantas ja' existentes.
	std::map<std::string, double> planned_jobs;
	std::map<std::string, double> planned_capacity;
	std::map<std::string, double> planned_count;
	for (const Row& row : plan.rows) {
		if (row.kind == RowKind::Stock || row.city.empty() || row.root) {
			continue;
		}
		planned_jobs[row.city] += std::max(0.0, row.jobs);
		planned_capacity[row.city] += std::max(0.0, row.capacity);
		planned_count[row.city] += std::max(0.0, row.count);
	}
	// §17.2.4: cap_16 por cidade = cap_IND x share das 16 classes (G1).
	// Sem a share da classe a nacao nao tem cap_16 (publica no_data) e o
	// teto efetivo continua cap_IND — nunca inventa emprego.
	std::map<std::string, double> cap16_by_city;
	std::map<std::string, bool> cap16_available_by_city;
	for (const City& city : ws.cities) {
		const double cap_ind_city = std::max(0.0,
			city.day0_industry_jobs_ilo);
		double share16 = 1.0;
		bool available = false;
		const auto class_share = class_share_16_by_nation.find(city.nation);
		if (class_share != class_share_16_by_nation.end()
				&& class_share->second > 1e-9) {
			share16 = class_share->second;
			available = true;
		}
		const double cap16_city = cap_ind_city * share16;
		cap16_by_city[city.id] = cap16_city;
		cap16_available_by_city[city.id] = available;
		plan.cap_16 += cap16_city;
		plan.cap_16_available = plan.cap_16_available || available;
	}
	plan.cap_16_source = plan.cap_16_available
		? "goods_production_2026:class_share_of_manufacturing (VA) sobre "
			"cap_IND; emprego ISIC 2 digitos ausente"
		: "no_data: share da classe no VA da manufatura ausente; teto "
			"efetivo = cap_IND";

	for (const City& city : ws.cities) {
		const auto jobs_row = planned_jobs.find(city.id);
		if (jobs_row == planned_jobs.end() || jobs_row->second <= 1e-9) {
			continue;
		}
		const double industry_cap = std::max(0.0, city.day0_industry_jobs_ilo);
		const double existing = existing_industrial_jobs(ws, city.id);
		const double cap_room = std::max(0.0, industry_cap - existing);
		double room = cap_room;
		const auto land_row = land_room_jobs.find(city.id);
		const bool land_available = land_row != land_room_jobs.end();
		const double land_room = land_available
			? std::max(0.0, land_row->second) : cap_room;
		room = std::min(room, land_room);
		const double cap16 = cap16_by_city[city.id];
		const bool cap16_available = cap16_available_by_city[city.id];
		const bool cap16_binds = cap16_available
			&& cap16 + 1e-9 < room;
		if (cap16_binds) {
			room = cap16;
		}
		const double planned = jobs_row->second;
		if (planned <= room + 1e-9) {
			continue;
		}
		const double factor = room / planned;
		for (Row& row : plan.rows) {
			if (row.city != city.id || row.kind == RowKind::Stock
					|| row.root) {
				continue;
			}
			row.capacity *= factor;
			row.jobs *= factor;
			row.count *= factor;
		}
		const double capacity_short = planned_capacity[city.id] * (1.0 - factor);
		plan.shortfall_jobs += planned - room;
		if (cap16_binds) {
			plan.shortfall_cap16 += planned - room;
		}
		if (!cap16_binds && land_available
				&& land_room + 1e-9 < cap_room) {
			plan.shortfall_land += capacity_short;
			plan.shortfall_land_by_city[city.id] = capacity_short;
		}
	}

	// §17.2.5/G3: ESTOQUE DE ABERTURA DOS INSUMOS de cada linha que CONSOME
	// (finais e intermediarios da fechadura), nao so' dos primarios. O
	// coeficiente e' o da PROPRIA receita da linha (qty/yield — o mesmo da
	// fechadura transitiva); W cobre a janela do gate do §17.6 (10 d) e nunca
	// fica abaixo do estoque-alvo da industria (`inventory_cover_days`, §17.3.2,
	// balance.json = 3). Sem este estoque o 1o insumo do bem final nasce com
	// estoque 0 e o lote do dia 1 fica em `scale=0`. Nao e' producao
	// inventada: e' o estoque herdado do dia 0, igual ao estoque de abertura
	// dos primarios do G2.
	const double stock_days = day0_input_stock_days(ws);
	plan.stock_days = stock_days;
	std::map<std::string, std::map<int, double>> input_need;
	for (const Row& row : plan.rows) {
		if (row.kind == RowKind::Stock || row.city.empty()
				|| row.recipe < 0
				|| row.recipe >= static_cast<int>(ws.recipes.size())
				|| row.capacity <= 1e-12) {
			continue;
		}
		const Recipe& recipe =
			ws.recipes[static_cast<std::size_t>(row.recipe)];
		if (!(recipe.yield > 1e-12)) {
			continue;
		}
		for (int slot = 0; slot < recipe.input_count; ++slot) {
			const int input = recipe.inputs[slot];
			if (input < 0 || input >= ws.products) {
				continue;
			}
			input_need[row.city][input] += row.capacity
				* recipe.input_qty[slot] / recipe.yield;
		}
	}
	std::vector<Row> stock_rows;
	for (const auto& city_row : input_need) {
		const auto city_it = std::find_if(ws.cities.begin(), ws.cities.end(),
			[&city_row](const City& city) { return city.id == city_row.first; });
		if (city_it == ws.cities.end()) {
			continue;
		}
		for (const auto& product_row : city_row.second) {
			const int product = product_row.first;
			const double needed = product_row.second * stock_days;
			if (needed <= 1e-9) {
				continue;
			}
			const double stock = product >= 0 && product < kMaxProducts
				? std::max(0.0, city_it->markets[product].stock) : 0.0;
			const double missing = needed - stock;
			if (missing <= 1e-9) {
				continue;
			}
			Row row;
			row.kind = RowKind::Stock;
			row.good = ws.product_names[static_cast<std::size_t>(product)];
			row.city = city_row.first;
			row.product = product;
			row.stock = missing;
			row.chain = true;
			plan.input_stock_t += missing;
			stock_rows.push_back(row);
		}
	}
	// Fontes antes dos pais: as linhas de estoque abrem o plano (o apply nao
	// depende da ordem, mas o plano fica legivel como a cadeia).
	plan.rows.insert(plan.rows.begin(), stock_rows.begin(), stock_rows.end());

	// Relatorios por categoria e totais.
	std::map<std::string, double> seed_units;
	std::map<std::string, double> seed_value;
	std::map<std::string, int> aggregates;
	for (const Row& row : plan.rows) {
		if (row.kind == RowKind::Stock || row.chain) {
			continue;
		}
		const int product = row.product;
		const double price = product >= 0 && product < ws.products
			? ws.base_prices[static_cast<std::size_t>(product)] : 0.0;
		seed_units[row.good] += row.capacity;
		seed_value[row.good] += row.capacity * price;
		if (row.kind == RowKind::Aggregate) {
			++aggregates[row.good];
		}
	}
	for (CategoryReport& report : plan.categories) {
		const auto units = seed_units.find(report.id);
		if (units != seed_units.end()) {
			report.seed_units = units->second;
		}
		const auto value = seed_value.find(report.id);
		if (value != seed_value.end()) {
			report.value_seed = value->second;
		}
		const auto agg = aggregates.find(report.id);
		if (agg != aggregates.end()) {
			report.aggregates = agg->second;
		}
		plan.seed_value += report.value_seed;
	}
	plan.icons = icon_count;
	plan.aggregates = aggregate_count;
	plan.icon_capacity = icon_capacity;
	plan.aggregate_capacity = aggregate_capacity;
	plan.aggregate_count = aggregate_count;
	plan.valid = !plan.rows.empty();
	return plan;
}

}  // namespace ogs::goods_seed
