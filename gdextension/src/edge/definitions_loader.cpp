#include "definitions_loader.h"

#include "economy_sim.h"
#include "sim/bootstrap.h"
#include "sim/central_bank.h"
#include "sim/exchange.h"
#include "sim/goods_demand.h"
#include "sim/potential_demand.h"
#include "sim/vehicle_inputs.h"
#include "sim/vehicle_seed.h"

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace godot {

namespace {

// Copia exata do helper de economy_sim.cpp (mesma semantica, mesmo efeito):
// seguranca numerica, nada de NaN/Inf no estado nem nos outputs.
inline double safe_nonneg(double v) {
	return std::isfinite(v) ? std::max(0.0, v) : 0.0;
}

} // namespace

using namespace ogs;

void EconomySim::set_currencies(const Variant& currencies) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Array list;
	// Sem `regime` declarado no dado a taxa fica FIXA (`peg`). O dado Ã© do F1 e
	// nÃ£o traz a fonte do regime cambial (currencies.json: `regime: null`), entÃ£o
	// inventar flutuaÃ§Ã£o violaria a regra "nÃ£o invente dados" â€” e o drift diÃ¡rio
	// move preÃ§os/competitividade sem fonte. `regime: "float"` no JSON ativa o
	// drift por balanÃ§a.
	std::string default_regime = "peg";
	if (currencies.get_type() == Variant::DICTIONARY) {
		const Dictionary data = currencies;
		const Variant entries = data.get("currencies", Array());
		if (entries.get_type() == Variant::ARRAY) {
			list = entries;
		}
		// `regime: null` no dado (currencies.json nÃ£o tem fonte de regime) NÃƒO
		// Ã© flutuaÃ§Ã£o: sÃ³ o valor explÃ­cito "float" ativa o drift e o fator de
		// competitividade. Qualquer outro valor mantÃ©m a taxa FIXA.
		const Variant regime_var = data.get("regime", Variant());
		if (regime_var.get_type() == Variant::STRING) {
			const String regime = regime_var;
			if (!regime.is_empty()) {
				default_regime = std::string(regime.utf8().get_data());
			}
		}
	} else if (currencies.get_type() == Variant::ARRAY) {
		list = currencies;
	}
	if (list.is_empty()) {
		return;
	}

	// Fallback documentado para moedas sem PIB PPP (currencies.json:
	// `rate_per_anchor: null`, `source: unknown:no_gdp`): usa a mediana das
	// taxas conhecidas e marca source `fallback:median`. A taxa 1,0 fica como
	// Ãºltimo recurso (nunca inventa um PIB).
	std::vector<double> known_rates;
	known_rates.reserve(static_cast<std::size_t>(list.size()));
	for (int index = 0; index < list.size(); ++index) {
		const Dictionary entry = list[index];
		if (!entry.has("rate_per_anchor")) {
			continue;
		}
		const Variant raw = entry.get("rate_per_anchor", Variant());
		if (raw.get_type() == Variant::NIL) {
			continue;
		}
		const double rate = static_cast<double>(raw);
		if (std::isfinite(rate) && rate > 0.0) {
			known_rates.push_back(rate);
		}
	}
	double fallback_rate = 1.0;
	if (!known_rates.empty()) {
		std::sort(known_rates.begin(), known_rates.end());
		fallback_rate = known_rates[known_rates.size() / 2];
	}

	std::vector<Currency> next;
	next.reserve(static_cast<std::size_t>(list.size()));
	for (int index = 0; index < list.size(); ++index) {
		const Dictionary entry = list[index];
		const String code = String(entry.get("code", ""));
		if (code.is_empty()) {
			continue;
		}
		Currency currency;
		currency.code = std::string(code.utf8().get_data());
		currency.source = std::string(String(entry.get("source", "default")).utf8().get_data());
		const String regime = String(entry.get("regime", String(default_regime.c_str())));
		currency.floating = regime == "float";
		// C2a (D-103): o regime da polÃ­tica nasce do regime jÃ¡ aceito pelo
		// F5 â€” nenhuma mecÃ¢nica nova. "band" (banda administrada) usa o mesmo
		// drift dentro da banda do fx.cpp; a intervenÃ§Ã£o Ã© C2b.
		currency.exchange_regime = central_bank::kRegimePeg;
		if (regime == "float") {
			currency.exchange_regime = central_bank::kRegimeFloating;
		} else if (regime == "band") {
			currency.exchange_regime = central_bank::kRegimeBand;
			currency.floating = true;
		}
		currency.bank_independence = central_bank::kIndependenceNoData;
		bool valid = false;
		if (entry.has("rate_per_anchor")) {
			const Variant raw = entry.get("rate_per_anchor", Variant());
			if (raw.get_type() != Variant::NIL) {
				const double rate = static_cast<double>(raw);
				if (std::isfinite(rate) && rate > 0.0) {
					currency.rate = rate;
					valid = true;
				}
			}
		}
		if (!valid) {
			currency.rate = fallback_rate;
			currency.fallback = true;
			currency.source = "fallback:median";
		}
		currency.base_rate = currency.rate;
		const Variant nations_variant = entry.get("nations", Array());
		if (nations_variant.get_type() == Variant::ARRAY) {
			const Array nations = nations_variant;
			for (int n = 0; n < nations.size(); ++n) {
				const std::string nation(nations[n].operator String().utf8().get_data());
				if (!nation.empty()) {
					currency.nations.push_back(nation);
				}
			}
		}
		next.push_back(std::move(currency));
	}
	if (next.empty()) {
		return;
	}
	// C2c (D-108): o regime inicial vem do IMF AREAER (fx_regimes_2026.json),
	// nÃ£o mais do "peg administrativo" Ãºnico. Moeda sem entrada no arquivo
	// mantÃ©m o que o dado declarou (nada Ã© inventado).
	for (Currency& currency : next) {
		const auto found = ws_.fx_regime.find(currency.code);
		if (found == ws_.fx_regime.end()) {
			continue;
		}
		currency.exchange_regime = found->second.regime;
		currency.floating = found->second.regime
			!= ogs::central_bank::kRegimePeg;
	}
	ws_.currencies = std::move(next);
	rebuild_currency_indexes();
	// Paridade CRUZADA inicial: a taxa com que o mundo nasce vira o ponto de
	// partida do peg (nenhuma paridade nominal Ã© publicada pelo FMI).
	ogs::exchange::initialize_anchors(ws_);

	// O preÃ§o interno estÃ¡ na Ã¢ncora: carregar moedas NÃƒO reescala preÃ§os. A
	// taxa sÃ³ entra na exibiÃ§Ã£o local e na competitividade float.
	if (ws_.active && !ws_.cities.empty()) {
		++status_static_version_;
		status_invalidate();
	}
}
void EconomySim::set_goods(const Array& goods) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	// Tabela de produtos: 21 primÃ¡rios nas posiÃ§Ãµes 0..20 (ordem do goods.json
	// legado) e os bens novos em `order` (21..112). O nÃºcleo nÃ£o lÃª arquivos:
	// todo o conteÃºdo entra por aqui, no padrÃ£o do set_goods antigo.
	const int previous_products = ws_.products;
	std::vector<std::string> names = ws_.product_names;
	std::vector<double> prices(kMaxProducts, 0.0);
	std::vector<char> durable(kMaxProducts, 0);
	std::vector<std::string> sectors = ws_.product_sectors;
	sectors.resize(kMaxProducts);
	std::vector<std::string> kinds = ws_.product_kind;
	kinds.resize(kMaxProducts);
	for (int index = 0; index < previous_products; ++index) {
		if (index < static_cast<int>(names.size())) {
			prices[static_cast<std::size_t>(index)] = ws_.base_prices[index];
		}
	}
	for (int index = 0; index < static_cast<int>(ws_.product_durable.size()); ++index) {
		durable[static_cast<std::size_t>(index)] = ws_.product_durable[static_cast<std::size_t>(index)];
	}
	for (int index = 0; index < goods.size(); ++index) {
		const Dictionary entry = goods[index];
		const String id = String(entry.get("id", ""));
		if (id.is_empty()) {
			continue;
		}
		int order = entry.has("order") ? int(entry.get("order", index)) : index;
		order = std::clamp(order, 0, kMaxProducts - 1);
		if (static_cast<int>(names.size()) <= order) {
			names.resize(static_cast<std::size_t>(order) + 1);
		}
		names[static_cast<std::size_t>(order)] = std::string(id.utf8().get_data());
		const double price = safe_nonneg(static_cast<double>(entry.get("base_price", 0.0)));
		if (price > 0.0) {
			prices[static_cast<std::size_t>(order)] = price;
		}
		durable[static_cast<std::size_t>(order)] =
			bool(entry.get("durable", false)) ? 1 : 0;
		const String sector = String(entry.get("sector", ""));
		sectors[static_cast<std::size_t>(order)] =
			sector.is_empty() ? std::string() : std::string(sector.utf8().get_data());
		// §17.14 C-COAL-ROOT: o `kind` DECLARADO classifica a raiz do seed.
		const String kind = String(entry.get("kind", ""));
		kinds[static_cast<std::size_t>(order)] =
			kind.is_empty() ? std::string() : std::string(kind.utf8().get_data());
	}
	int product_count = 21;
	for (int index = 0; index < static_cast<int>(names.size()); ++index) {
		if (!names[static_cast<std::size_t>(index)].empty()) {
			product_count = std::max(product_count, index + 1);
		}
	}
	product_count = std::min(product_count, kMaxProducts);
	names.resize(static_cast<std::size_t>(product_count));
	ws_.product_names = std::move(names);
	ws_.product_lookup.clear();
	ws_.product_lookup.reserve(static_cast<std::size_t>(product_count) * 2);
	for (int index = 0; index < product_count; ++index) {
		const std::string& name = ws_.product_names[static_cast<std::size_t>(index)];
		if (!name.empty()) {
			ws_.product_lookup[name] = index;
		}
		const double price = prices[static_cast<std::size_t>(index)];
		ws_.base_prices[index] = price > 0.0 ? price : 40.0;
	}
	ws_.products = product_count;
	ws_.product_durable = std::move(durable);
	ws_.product_sectors = std::move(sectors);
	ws_.product_sectors.resize(static_cast<std::size_t>(product_count));
	ws_.product_kind = std::move(kinds);
	ws_.product_kind.resize(static_cast<std::size_t>(product_count));
	// D-125: índices dos bens do equipamento e dos três graus do refino. A
	// resolução é aqui (o catálogo é a fonte); produto ausente = -1 e a regra
	// fica inerte (ausência explícita).
	ws_.efficiency.equipment_fuel_product = product_index(String("diesel"));
	ws_.efficiency.refinery_gasoline = product_index(String("gasoline"));
	ws_.efficiency.refinery_diesel = product_index(String("diesel"));
	ws_.efficiency.refinery_jet = product_index(String("jet_fuel"));

	// Mundo jÃ¡ inicializado: os produtos novos entram com o preÃ§o-base e sem
	// estoque. Os Ã­ndices existentes (0..previous_products-1) nÃ£o mudam.
	if (ws_.active && product_count > previous_products) {
		for (City& city : ws_.cities) {
			for (int product = previous_products; product < product_count; ++product) {
				city.markets[product].price = base_price(product);
			}
		}
		++status_static_version_;
		++status_deposit_version_;
		status_invalidate();
	}
	// F4: os Ã­ndices dos bens da frota dependem dos ids carregados. Se o mundo
	// jÃ¡ existe e ainda nÃ£o tem frota (set_goods chamado depois da
	// inicializaÃ§Ã£o, como no autoload), deriva agora.
	ws_.fleet_product_diesel = product_index(String("diesel"));
	ws_.fleet_product_jet = product_index(String("jet_fuel"));
	ws_.fleet_product_truck = product_index(String("truck"));
	ws_.fleet_product_ship = product_index(String("cargo_ship"));
	ws_.fleet_product_plane = product_index(String("cargo_plane"));
	ws_.fleet_product_parts = product_index(String("spare_parts"));
	if (ws_.active && ws_.fleets.empty()) {
		init_fleets();
	}
}
void EconomySim::set_recipes(const Array& recipes) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	ws_.recipes.clear();
	ws_.recipe_lookup.clear();
	ws_.recipes.reserve(static_cast<std::size_t>(recipes.size()));
	for (int index = 0; index < recipes.size(); ++index) {
		const Dictionary entry = recipes[index];
		// Co-produção (F0): `outputs[]` declara todas as saídas do lote, com a
		// quantidade de cada uma. A primeira é o produto principal (capacity,
		// demanda e preço de referência); as demais viram byproducts com a
		// quantidade do próprio dado — o motor já produzia múltiplas saídas,
		// isso só preserva a fração declarada em vez do coeficiente unitário.
		const Array outputs = entry.get("outputs", Array());
		const bool has_outputs = outputs.size() > 0;
		Dictionary first_output;
		if (has_outputs) {
			first_output = outputs[0];
		}
		const int output = has_outputs
			? product_index(String(first_output.get("good", "")))
			: product_index(String(entry.get("output", "")));
		if (output < 0) {
			continue;  // receita de bem que nÃ£o existe no goods.json carregado
		}
		Recipe recipe;
		recipe.id = std::string(String(entry.get("id", "")).utf8().get_data());
		recipe.output = output;
		const double declared_yield = has_outputs
			? static_cast<double>(first_output.get("qty", 1.0))
			: static_cast<double>(entry.get("yield", 1.0));
		recipe.yield = std::max(1e-9, safe_nonneg(declared_yield));
		recipe.capital_per_capacity = std::max(1.0, safe_nonneg(
			static_cast<double>(entry.get("capital_per_capacity", 2000.0))));
		recipe.jobs_per_ton = safe_nonneg(
			static_cast<double>(entry.get("jobs_per_ton", 7.5)));
		recipe.wage = safe_nonneg(static_cast<double>(entry.get("wage", 2.0)));
		recipe.opex_per_ton = safe_nonneg(
			static_cast<double>(entry.get("opex_per_ton", 2.5)));
		// G1: prazo de obra e classe da planta (opcionais). 0 = tabela atual;
		// `plant_class` é só metadado de status/i18n, não altera a simulação.
		const double construction_days =
			static_cast<double>(entry.get("construction_days", 0));
		recipe.construction_days = std::isfinite(construction_days)
			&& construction_days > 0.0
			? static_cast<int>(std::min(construction_days, 3650.0)) : 0;
		recipe.plant_class = std::string(
			String(entry.get("plant_class", "")).utf8().get_data());
		// F7: escolaridade das vagas. `education_mix` explÃ­cito vence a tabela
		// por setor (dado do Game Systems Designer); sem ele, o setor decide.
		const std::string sector(
			String(entry.get("sector", "")).utf8().get_data());
		education_mix_for_sector(sector, recipe.education_mix);
		if (entry.has("education_mix")) {
			double mix[3] = {-1.0, -1.0, -1.0};
			const Variant mix_value = entry["education_mix"];
			if (mix_value.get_type() == Variant::ARRAY) {
				const Array values = mix_value;
				for (int level = 0;
						level < kEducationLevels && level < values.size();
						++level) {
					mix[level] = std::max(0.0, double(values[level]));
				}
			} else if (mix_value.get_type() == Variant::DICTIONARY) {
				const Dictionary values = mix_value;
				static const char* kNames[3] = {
					"basic", "intermediate", "higher"};
				for (int level = 0; level < kEducationLevels; ++level) {
					if (values.has(kNames[level])) {
						mix[level] = std::max(0.0,
							double(values[kNames[level]]));
					}
				}
			}
			const double total = std::max(0.0, mix[0]) + std::max(0.0, mix[1])
				+ std::max(0.0, mix[2]);
			if (total > 1e-9) {
				for (int level = 0; level < kEducationLevels; ++level) {
					recipe.education_mix[level] = std::max(0.0, mix[level]) / total;
				}
			}
		}
		Array inputs = entry.get("inputs", Array());
		for (int slot = 0; slot < inputs.size() && slot < kMaxRecipeInputs; ++slot) {
			const Dictionary input = inputs[slot];
			const int product = product_index(String(input.get("good", "")));
			const double qty = safe_nonneg(static_cast<double>(input.get("qty", 1.0)));
			if (product < 0 || qty <= 0.0) {
				continue;
			}
			recipe.inputs[recipe.input_count] = product;
			recipe.input_qty[recipe.input_count] = qty;
			++recipe.input_count;
		}
		if (recipe.input_count <= 0) {
			continue;
		}
		// Com `outputs[]`, as saídas extras vêm da própria lista (qty do dado);
		// sem ele, o caminho legado lê `byproducts` (coeficiente unitário).
		Array byproducts = has_outputs
			? outputs : Array(entry.get("byproducts", Array()));
		const int first_byproduct = has_outputs ? 1 : 0;
		for (int slot = first_byproduct;
				slot < byproducts.size() && slot < kMaxRecipeInputs; ++slot) {
			const Dictionary item = byproducts[slot];
			const int product = product_index(String(item.get("good", "")));
			const double qty = safe_nonneg(static_cast<double>(item.get("qty", 1.0)));
			if (product < 0 || product == recipe.output || qty <= 0.0) {
				continue;
			}
			recipe.byproducts[recipe.byproduct_count] = product;
			recipe.byproduct_qty[recipe.byproduct_count] = qty;
			++recipe.byproduct_count;
		}
		ws_.recipe_lookup[recipe.id] = static_cast<int>(ws_.recipes.size());
		ws_.recipes.push_back(recipe);
	}
}
void EconomySim::seed_industry() {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	if (!ws_.world_mode || ws_.industry_seeded || ws_.recipes.empty()
			|| ws_.cities.empty()) {
		return;
	}
	for (const Building& building : ws_.buildings) {
		if (building.recipe >= 0 || building.input_product >= 0) {
			ws_.industry_seeded = true;  // o mundo jÃ¡ tem indÃºstria
			return;
		}
	}
	const int flour_product = product_index(String("flour"));
	const int bread_product = product_index(String("bread"));
	int flour_recipe = -1;
	int bread_recipe = -1;
	for (std::size_t index = 0; index < ws_.recipes.size(); ++index) {
		if (ws_.recipes[index].output == flour_product && flour_recipe < 0) {
			flour_recipe = static_cast<int>(index);
		}
		if (ws_.recipes[index].output == bread_product && bread_recipe < 0) {
			bread_recipe = static_cast<int>(index);
		}
	}
	if (flour_recipe < 0) {
		return;  // recipes.json ainda nÃ£o carregou
	}
	// Maiores cidades (capitais/megacidades) por populaÃ§Ã£o de simulaÃ§Ã£o.
	std::vector<int> order(ws_.cities.size());
	for (std::size_t index = 0; index < order.size(); ++index) {
		order[index] = static_cast<int>(index);
	}
	std::stable_sort(order.begin(), order.end(), [this](int left, int right) {
		return ws_.cities[static_cast<std::size_t>(left)].simulation_population
			> ws_.cities[static_cast<std::size_t>(right)].simulation_population;
	});
	const int seed_cities = std::min<int>(6, static_cast<int>(order.size()));
	int created = 0;
	// R1/Q-014: as plantas de referÃªncia abaixo sÃ£o o estoque industrial
	// PRÃ‰-EXISTENTE do cenÃ¡rio (nÃ£o obra nova): nascem concluÃ­das. A obra fÃ­sica
	// (Â§15) segue valendo para tudo o que a IA/o jogador investe depois.
	const bool previous_bootstrap = bootstrap_construction_;
	bootstrap_construction_ = true;
	for (int slot = 0; slot < seed_cities; ++slot) {
		City& city = ws_.cities[static_cast<std::size_t>(order[slot])];
		// Capacidade de referÃªncia = 5% da necessidade alimentar diÃ¡ria da
		// cidade, em toneladas de farinha/pÃ£o. Ã‰ uma ESTIMATIVA de transiÃ§Ã£o
		// (Â§12.3), nÃ£o um dado observado; calibrada no laboratÃ³rio em F3.
		const double capacity = std::clamp(
			city.simulation_population * kNeedPerCapita * 0.05, 2.0, 20.0);
		const Recipe& flour = ws_.recipes[static_cast<std::size_t>(flour_recipe)];
		const double cost = capacity * flour.capital_per_capacity;
		if (city.private_total() + port_to_double(city.government_budget) < cost * 2.0) {
			continue;
		}
		const String city_id(city.id.c_str());
		const String mill_id(("SEED-FLOUR-" + city.id).c_str());
		Dictionary mill = build(city_id, mill_id, "flour", -1, flour_product,
			capacity, 0.0, 0.0, 0.0, 1.0, "state", cost, String(flour.id.c_str()));
		if (!bool(mill.get("created", false))) {
			continue;
		}
		if (Building* built = find_building(city.id,
				std::string(mill_id.utf8().get_data()))) {
			built->strategic = true;
		}
		sim_core_.mark_project_strategic(
			std::string(mill_id.utf8().get_data()));
		++created;
		if (bread_recipe >= 0) {
			const Recipe& bread =
				ws_.recipes[static_cast<std::size_t>(bread_recipe)];
			const double bread_capacity = capacity * 0.8;
			const double bread_cost = bread_capacity * bread.capital_per_capacity;
			const String bakery_id(("SEED-BREAD-" + city.id).c_str());
			Dictionary bakery = build(city_id, bakery_id, "bread", -1,
				bread_product, bread_capacity, 0.0, 0.0, 0.0, 1.0, "state",
				bread_cost, String(bread.id.c_str()));
			if (bool(bakery.get("created", false))) {
				if (Building* built = find_building(city.id,
						std::string(bakery_id.utf8().get_data()))) {
					built->strategic = true;
				}
				sim_core_.mark_project_strategic(
					std::string(bakery_id.utf8().get_data()));
				++created;
			}
		}
	}
	// F3: corrente final representativa (bem de POP) para a demanda final nÃ£o
	// ficar sÃ³ no papel. A IA ainda nÃ£o atravessa a cadeia inteira quando o
	// insumo nÃ£o existe (gate de `_input_available` + uma construÃ§Ã£o por
	// visita), entÃ£o as 3 maiores cidades com aptidÃ£o para a matÃ©ria-prima
	// recebem uma cadeia de referÃªncia cottonâ†’fabricâ†’clothes e woodâ†’celluloseâ†’
	// paper. Ã‰ ESTIMATIVA de transiÃ§Ã£o (Â§12.3), marcada `strategic`, nÃ£o dado
	// observado; as capacidades derivam da necessidade per capita do nÃ­vel.
	auto recipe_for = [this](const char* output_id) {
		const int product = product_index(String(output_id));
		for (std::size_t index = 0; index < ws_.recipes.size(); ++index) {
			if (ws_.recipes[index].output == product) {
				return static_cast<int>(index);
			}
		}
		return -1;
	};
	auto seed_final_chain = [this, &recipe_for](City& city, const char* raw_id,
			const char* mid_id, const char* final_id, double per_capita_day,
			double max_capacity) -> int {
		const int raw_product = product_index(String(raw_id));
		const int mid_recipe = recipe_for(mid_id);
		const int final_recipe = recipe_for(final_id);
		if (raw_product < 0 || mid_recipe < 0 || final_recipe < 0) {
			return 0;
		}
		// Sem aptidÃ£o para a matÃ©ria-prima nÃ£o hÃ¡ cadeia local (nada inventado).
		if (city.suitability[raw_product] < 0.30) {
			return 0;
		}
		const double final_capacity = std::clamp(
			city.simulation_population * per_capita_day, 2.0, max_capacity);
		for (const auto& existing : ws_.buildings) {
			if (existing.city == city.id
					&& existing.id.find("SEED-" + std::string(final_id)) != std::string::npos) {
				return 0;  // jÃ¡ semeada
			}
		}
		const Recipe& mid = ws_.recipes[static_cast<std::size_t>(mid_recipe)];
		const Recipe& final = ws_.recipes[static_cast<std::size_t>(final_recipe)];
		// R2/Q-014: a lavoura bruta (algodÃ£o/madeira) nasce JUNTO da fÃ¡brica que
		// a consome â€” sem ela a matÃ©ria-prima nÃ£o existe no mundo (a IA excluÃ­a
		// essas lavouras, entÃ£o fabric/cellulose/paper ficavam sem oferta desde o
		// dia 0). Capacidade = o insumo que a transformaÃ§Ã£o consome; custo pelo
		// capital padrÃ£o por capacidade das primÃ¡rias (ESTIMATIVA Â§12.3).
		double raw_capacity = 0.0;
		for (int input = 0; input < mid.input_count; ++input) {
			if (mid.inputs[input] == raw_product) {
				raw_capacity += final_capacity * mid.input_qty[input] / mid.yield;
			}
		}
		if (raw_capacity <= 0.0) {
			return 0;
		}
		raw_capacity = std::max(2.0, raw_capacity);
		const double raw_cost = raw_capacity * kCapitalPerCapacity;
		const double total_cost =
			raw_cost
			+ final_capacity * mid.capital_per_capacity
			+ final_capacity * final.capital_per_capacity;
		if (port_to_double(city.government_budget) < total_cost) {
			return 0;
		}
		const String city_id(city.id.c_str());
		int built = 0;
		const String raw_building_id(("SEED-" + std::string(raw_id) + "-" + city.id).c_str());
		Dictionary raw_build = build(city_id, raw_building_id, String(raw_id),
			-1, raw_product, raw_capacity, 0.0, 0.0, 0.0, 1.0, "state",
			raw_cost, String(""));
		if (bool(raw_build.get("created", false))) {
			if (Building* node = find_building(city.id,
					std::string(raw_building_id.utf8().get_data()))) {
				node->strategic = true;
			}
			++built;
		}
		const String mid_building_id(("SEED-" + std::string(mid_id) + "-" + city.id).c_str());
		Dictionary mid_build = build(city_id, mid_building_id, String(mid_id),
			-1, ws_.recipes[static_cast<std::size_t>(mid_recipe)].output,
			final_capacity, 0.0, 0.0, 0.0, 1.0, "state",
			final_capacity * mid.capital_per_capacity,
			String(mid.id.c_str()));
		if (bool(mid_build.get("created", false))) {
			if (Building* node = find_building(city.id,
					std::string(mid_building_id.utf8().get_data()))) {
				node->strategic = true;
			}
			sim_core_.mark_project_strategic(
				std::string(mid_building_id.utf8().get_data()));
			++built;
		}
		const String final_building_id(("SEED-" + std::string(final_id) + "-" + city.id).c_str());
		Dictionary final_build = build(city_id, final_building_id, String(final_id),
			-1, ws_.recipes[static_cast<std::size_t>(final_recipe)].output,
			final_capacity, 0.0, 0.0, 0.0, 1.0, "state",
			final_capacity * final.capital_per_capacity,
			String(final.id.c_str()));
		if (bool(final_build.get("created", false))) {
			if (Building* node = find_building(city.id,
					std::string(final_building_id.utf8().get_data()))) {
				node->strategic = true;
			}
			sim_core_.mark_project_strategic(
				std::string(final_building_id.utf8().get_data()));
			++built;
		}
		return built;
	};
	if (ws_.needs_loaded) {
		// SÃ³ capital com folga alimentar: a fÃ¡brica de referÃªncia nÃ£o pode
		// competir com a comida de uma naÃ§Ã£o importadora (EGY/SAH). A folga Ã©
		// medida pela capacidade primÃ¡ria de alimento jÃ¡ instalada Ã— aptidÃ£o.
		int chains_seeded = 0;
		const int scan = std::min<int>(24, static_cast<int>(order.size()));
		for (int slot = 0; slot < scan && chains_seeded < 3; ++slot) {
			const int city_index = order[static_cast<std::size_t>(slot)];
			City& city = ws_.cities[static_cast<std::size_t>(city_index)];
			double food_capacity = 0.0;
			for (const int bi : ws_.buildings_by_city[static_cast<std::size_t>(city_index)]) {
				const Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
				if (food_calories(building.output_product) > 0.0) {
					food_capacity += building.capacity
						* city.suitability[building.output_product];
				}
			}
			const double food_need = city.simulation_population * kNeedPerCapita;
			if (food_capacity < food_need * 1.10) {
				continue;
			}
			int built = 0;
			// basic/clothing: 0,0004 t/mÃªs por habitante.
			built += seed_final_chain(city, "cotton", "fabric", "clothes",
				0.0004 / 30.0, 20.0);
			// institutional/government paper: 0,005 Ã— Ã¢ncora alimentar/dia.
			built += seed_final_chain(city, "wood", "cellulose", "paper",
				kNeedPerCapita * 0.005, 10.0);
			if (built > 0) {
				++chains_seeded;
				created += built;
			}
		}
	}
	// G2 §2.6 — SEMENTE INDUSTRIAL POR PRODUTORES REAIS. Bloco aditivo no fim:
	// o plano vem de `sim/bootstrap.cpp` (dado estático + âncora potencial);
	// aqui só se executa `build()`. Desligado/ausente = zero build.
	if (ws_.bootstrap.enabled && !ws_.bootstrap.goods.empty()) {
		const ogs::bootstrap::Plan plan = ogs::bootstrap::plan(ws_);
		ws_.bootstrap_rows = plan.rows;
		ws_.bootstrap_shortfall = plan.shortfall;
		ws_.bootstrap_unseeded_share = plan.unseeded_share;
		// G2 §17: com `day0_goods` ON as 16 categorias finais vem do seed por
		// VALOR (goods_seed), nao da ancora de massa do bootstrap. Os insumos
		// do bootstrap (fabric, plastic, chips...) continuam entrando.
		const auto is_goods_category = [](const std::string& id) {
			return id == "clothes" || id == "shoes" || id == "phone"
				|| id == "computer" || id == "gasoline" || id == "medicine"
				|| id == "antibiotics" || id == "vaccines"
				|| id == "furniture" || id == "luxury_furniture"
				|| id == "appliances" || id == "alcohol"
				|| id == "premium_spirits" || id == "jewelry"
				|| id == "car" || id == "drone";
		};
		int seeded_plants = 0;
		for (const BootstrapPlanRow& row : plan.rows) {
			if (!row.seeded || row.city.empty() || row.recipe < 0
					|| row.recipe >= static_cast<int>(ws_.recipes.size())) {
				continue;
			}
			if (ws_.day0_goods && is_goods_category(row.good)) {
				continue;  // seed §17 substitui a ancora de massa
			}
			const int product = product_index(String(row.good.c_str()));
			if (product < 0) {
				continue;
			}
			const Recipe& recipe =
				ws_.recipes[static_cast<std::size_t>(row.recipe)];
			const String city_id(row.city.c_str());
			const String building_id(
				("SEED-" + row.good + "-" + row.city).c_str());
			// `funding: "none"` (G3 L2, correção 2): a planta nasce como ativo
			// herdado do dia 0 — sem débito no orçamento municipal e sem
			// crédito de obra no setor de construção. O custo continua na
			// planta como valor de livro.
			// D4a: planta industrial do catalogo e' EMPRESA PRIVADA (owner
			// `private`), nao estatal com caixa do tesouro. As usinas seguem o
			// mix declarado de `state_ownership` (power/plants.cpp) e as
			// utilidades publicas continuam `state`.
			Dictionary result = build_internal(city_id, building_id,
				String(row.good.c_str()), -1, product, row.capacity,
				0.0, 0.0, 0.0, 1.0, "private", row.cost,
				String(recipe.id.c_str()), !row.funded);
			if (!bool(result.get("created", false))) {
				continue;
			}
			if (Building* built = find_building(row.city, std::string(
					building_id.utf8().get_data()))) {
				built->strategic = true;
			}
			sim_core_.mark_project_strategic(
				std::string(building_id.utf8().get_data()));
			++seeded_plants;
		}
		ws_.bootstrap_plants = seeded_plants;
		created += seeded_plants;
	}
	// ESCALA §17 (G2): seed da industria de bens por valor. So' com a flag
	// propria ON (e day0_realistic, garantido pelo loader de params).
	sim_core_.seed_goods_day0();
	if (ws_.day0_goods_report.seeded) {
		created += static_cast<int>(ws_.day0_goods_report.icons
			+ ws_.day0_goods_report.aggregates);
	}
	// R8.6 (rework.vehicle_seed, default false): semente dia-0 de veiculos e
	// da cadeia companheira ausente. Roda antes de D4b (promocao a grupos) e
	// depois de bootstrap/seed_goods; OFF = zero build.
	if (ws_.vehicle_seed) {
		created += sim_core_.seed_vehicle_day0();
	}
	// R8.7 (rework.vehicle_inputs, default false): semente dia-0 minima de
	// tires + rubber (20+20 t/d, declarado) nos produtores reais. Mesmo
	// contrato de R8.6, antes de D4b; OFF = zero build.
	if (ws_.vehicle_inputs) {
		created += sim_core_.seed_vehicle_inputs_day0();
	}
	bootstrap_construction_ = previous_bootstrap;
	ws_.industry_seeded = true;
	// D4b: a industria acima nasceu DEPOIS do `seed_groups` do dia 0 (que roda
	// em `initialize_world`), entao os predios `private` (D4a) ainda estao sem
	// grupo dono e o pagador B2B cairia no tesouro municipal. A segunda passada
	// os promove aos grupos. Fica aqui (e nao no tick) porque quem semeia a
	// industria - o tick ou o harness de medicao - passa por esta funcao uma
	// unica vez; a funcao e' idempotente (sem predio `private`, no-op).
	sim_core_.promote_private_buildings_to_groups();
	// R8.1 (QA R8.1 bloqueio 1): os pools nasceram em `initialize_world`
	// ANTES de a industria/D4b criar os grupos `sector == "transport"`.
	// Reatribui os donos deterministicamente com a mesma regra de
	// `init_fleet_entities` (transport privado primeiro, ordem por id), sem
	// tocar veiculos/estoques. No-op com a flag OFF ou sem pools.
	sim_core_.reassign_fleet_entity_owners();
	if (created > 0) {
		UtilityFunctions::print(String(("economia: bootstrap industrial (estimativa) â€” "
			+ std::to_string(created) + " plantas de referÃªncia semeadas").c_str()));
	}
}

void EconomySim::set_rework_params(const Dictionary& values) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	// R1a: `regional_cash.enabled` liga o caixa unico do setor privado. A
	// ausencia do bloco/chave mantem o default (desligado), como os demais
	// JSON de economia. Aplicar em cidade ja existente preserva o total
	// (private_cash nasce de firm_cash + service_cash).
	const Dictionary block = values.get("regional_cash", Dictionary());
	const bool enabled = bool(block.get("enabled", false));
	// R1a (medicao): calibracao do sub-teto externo. Ausente = "off" (quem
	// limita o pagamento externo e o sub-saldo do setor; o modo por fatia
	// t160-t163 esta superado); "all" = fatia da receita; "nonessential" = a
	// cesta alimentar (food_calories > 0) ignora a fatia, o resto segue nela.
	const String mode = block.get("external_subceiling", String("off"));
	int subceiling = 0;
	if (mode == "all") {
		subceiling = 1;
	} else if (mode == "nonessential") {
		subceiling = 2;
	}
	sim_core_.set_regional_cash(enabled, subceiling);
	// R1b: `national_treasury` (Tesouro Nacional + orçamento regional). Só vale
	// com `regional_cash` ligada; a violação é registrada e impressa como erro
	// claro no log (a flag é tratada como desligada).
	const Dictionary treasury_block =
		values.get("national_treasury", Dictionary());
	const bool treasury_enabled = bool(treasury_block.get("enabled", false));
	const Dictionary regional_budget =
		treasury_block.get("regional_budget", Dictionary());
	const double budget_share = double(regional_budget.get("share", 1.0));
	const double floor_fraction =
		double(regional_budget.get("population_floor_fraction", 0.5));
	const double works_share = double(regional_budget.get("works_share", 0.35));
	const double maintenance_share =
		double(regional_budget.get("maintenance_share", 0.5));
	sim_core_.set_national_treasury(treasury_enabled, budget_share,
		floor_fraction, works_share, maintenance_share);
	if (treasury_enabled && !enabled) {
		UtilityFunctions::push_error(
			"rework.national_treasury requer rework.regional_cash: flag "
			"national_treasury tratada como desligada");
	}
	// R1c: `firms_own_cash` (empresas operam 100% do caixa proprio). Só vale
	// com `regional_cash` ligada; a violação é registrada e impressa como erro
	// claro no log (a flag é tratada como desligada).
	const Dictionary firms_block = values.get("firms_own_cash", Dictionary());
	const bool firms_enabled = bool(firms_block.get("enabled", false));
	sim_core_.set_firms_own_cash(firms_enabled);
	if (firms_enabled && !enabled) {
		UtilityFunctions::push_error(
			"rework.firms_own_cash requer rework.regional_cash: flag "
			"firms_own_cash tratada como desligada");
	}
	// Leva P (etapa 1): `power_fuel` - combustivel da usina DENTRO do mercado
	// (demanda postada antes das camadas de comercio), massa em t/MWh e folha
	// da usina no salario-dia do mundo. Default DESLIGADO: sem o bloco/chave o
	// mundo, o save e o status ficam como antes.
	const Dictionary power_fuel_block = values.get("power_fuel", Dictionary());
	sim_core_.set_power_fuel(bool(power_fuel_block.get("enabled", true)));
	// Usinas privadas (flag `rework.private_plants`, default DESLIGADO e
	// dependente de `power_fuel`). Sem o bloco/chave o mundo, o save e o
	// status ficam como antes. Inválida: erro visível e flag tratada como
	// desligada (mesma convenção de firms_own_cash/national_treasury).
	const Dictionary private_plants_block =
		values.get("private_plants", Dictionary());
	const bool private_plants_enabled =
		bool(private_plants_block.get("enabled", false));
	sim_core_.set_private_plants(private_plants_enabled);
	if (private_plants_enabled && !ws_.power_fuel) {
		UtilityFunctions::push_error(
			"rework.private_plants requer rework.power_fuel: flag "
			"private_plants tratada como desligada");
	}
	// T1 da energia por predio: `power_bybuilding` (desenho §7.1) e' um bloco
	// com `enabled` (o CLI pode passar o booleano direto). Default DESLIGADO:
	// sem a chave o tick/status ficam como antes; ON so' publica a medicao
	// `by_building`, nenhum comportamento muda.
	const Variant power_bybuilding_value =
		values.get("power_bybuilding", true);
	bool power_bybuilding_enabled = false;
	if (power_bybuilding_value.get_type() == Variant::DICTIONARY) {
		power_bybuilding_enabled = bool(
			Dictionary(power_bybuilding_value).get("enabled", true));
	} else {
		power_bybuilding_enabled = bool(power_bybuilding_value);
	}
	sim_core_.set_power_bybuilding(power_bybuilding_enabled);
	// R2a: `banks` (capital/depositos). Defaults DESLIGADOS: sem o bloco o
	// mundo e o atual. As sub-flags dependem de `enabled` e `regional_cash`
	// (validado no core, que registra `banks_rework.config_error`).
	const Dictionary banks_block = values.get("banks", Dictionary());
	BanksRework banks;
	banks.enabled = bool(banks_block.get("enabled", false));
	banks.capital = bool(banks_block.get("capital", false));
	// R2b1: `deposits` ausente segue `capital` (o laboratorio que liga o
	// capital liga o funding junto); `deposits=false` explicito continua
	// reproduzindo o braco so-capital (gate 9746eb05).
	banks.deposits = bool(banks_block.get("deposits", banks.capital));
	// R2c: `resolution` ausente segue `deposits` (o combo ON do laboratorio
	// liga o resolvedor novo junto); explicito `false` mantem o C6 legado.
	banks.resolution = bool(banks_block.get("resolution", banks.deposits));
	const Dictionary dividend = banks_block.get("dividend", Dictionary());
	banks.dividend_target_ratio = double(
		dividend.get("target_ratio", 0.10));
	banks.dividend_cash_floor_ratio = double(
		dividend.get("cash_floor_ratio", 0.10));
	const Dictionary seed = banks_block.get("seed", Dictionary());
	banks.seed_enabled = bool(seed.get("enabled", true));
	banks.seed_floor_days_treasury = double(
		seed.get("floor_days_treasury", 3.0));
	banks.seed_public_month_frac = double(
		seed.get("public_month_frac", 0.10));
	banks.seed_public_min_ticket_frac = double(
		seed.get("public_min_ticket_frac", 0.25));
	const Dictionary alloc = banks_block.get("deposits_alloc", Dictionary());
	banks.alloc_min_capital_ratio = double(
		alloc.get("min_capital_ratio", 0.08));
	banks.alloc_pendulum_month = double(
		alloc.get("pendulum_month", 0.10));
	const Dictionary weights = alloc.get("weights", Dictionary());
	banks.alloc_w_rel = double(weights.get("rel", 0.50));
	banks.alloc_w_sol = double(weights.get("sol", 0.35));
	banks.alloc_w_pend = double(weights.get("pend", 0.15));
	const Dictionary liquidity = banks_block.get("liquidity", Dictionary());
	banks.liquidity_min_reserve_ratio = double(
		liquidity.get("min_reserve_ratio", 0.10));
	banks.protected_food_months = double(
		liquidity.get("protected_food_months", 6.0));
	// R2c: leilao (desagio) e teto do charter publico emergencial.
	const Dictionary auction = banks_block.get("auction", Dictionary());
	banks.auction_discount_private = double(
		auction.get("discount_private", 0.30));
	banks.auction_discount_public = double(
		auction.get("discount_public", 0.45));
	const Dictionary charter = banks_block.get("charter", Dictionary());
	banks.charter_max_pct_gdp = double(
		charter.get("max_pct_gdp", 0.005));
	banks.charter_max_treasury_months = double(
		charter.get("max_treasury_months", 3.0));
	// §12.6.3-C (R6): fundo de capitalizacao do banco publico para o credito
	// de capacidade. Default COMPILADO ligado? Nao: o default de jogo e' o
	// `rework.json`; um definitions sem o bloco mantem o fundo desligado e o
	// mundo de antes bit a bit.
	const Dictionary capacity_fund =
		banks_block.get("capacity_fund", Dictionary());
	banks.capacity_fund = bool(capacity_fund.get("enabled", false));
	banks.capacity_fund_max_pct_gdp = double(
		capacity_fund.get("max_pct_gdp", 0.0025));
	banks.capacity_fund_ticket_frac = double(
		capacity_fund.get("ticket_frac", 0.10));
	banks.capacity_fund_floor_days = double(
		capacity_fund.get("floor_days", 3.0));
	sim_core_.set_banks_rework(banks);
	if (banks.enabled && !enabled) {
		UtilityFunctions::push_error(
			"rework.banks requer rework.regional_cash: flag banks tratada "
			"como desligada");
	}
	// R3 (rework.external): bloco do setor externo. R3.0 = `probe` (sonda de
	// leitura, sha-neutra); R3a = `national_layer`; R3b = `freight_owner`
	// (alias `freight`) + `transport_cash_return_daily_frac`; R3c =
	// `world_trade` (matching entre paises + preco mundial MA30).
	// `services_grant` (R3d) e `bop` (R3e) implementadas.
	//
	// R3f (fechamento): o DEFAULT DO JOGO e' o `rework.json` (todas as flags
	// do R3 ligadas, `grant_sunset` fora: alavanca politica). Os fallbacks
	// deste loader acompanham o JSON para um definitions sem o bloco/chave -
	// e' o "loader sem json" do teste de fechamento. O `ExternalRework` de
	// `sim/world_state.h` continua OFF: esse struct e' o caminho LEGADO de um
	// mundo sem definitions (o CLI, que nao aplica rework params), mesma
	// convencao do R1/R2.
	const Dictionary external_block = values.get("external", Dictionary());
	ExternalRework external;
	external.probe = bool(external_block.get("probe", true));
	external.national_layer =
		bool(external_block.get("national_layer",
			external_block.get("national", true)));
	// R3b: `freight_owner` (alias `freight`); o alias continua aceito.
	external.freight_owner = bool(external_block.get("freight_owner",
		external_block.get("freight", true)));
	external.world_trade = bool(external_block.get("world_trade", true));
	external.services_grant =
		bool(external_block.get("services_grant", true));
	external.bop = bool(external_block.get("bop", true));
	// ESCALA §17.13/B2 (rework.external.port_budget): teto de embarques
	// derivado dos portos. Default COMPILADO false; a sanitizacao abaixo
	// exige o combo do dia 0 + portos reais (dado de capacidade).
	external.port_budget = bool(external_block.get("port_budget", false));
	// ESCALA §19.13 (rework.external.b2b_v1): canal de fluxo B2B. Default
	// COMPILADO false; por ser composicao das camadas, exige national_layer e
	// world_trade (sem uma delas o loader desliga e avisa).
	external.b2b_v1 = bool(external_block.get("b2b_v1",
		external_block.get("b2b", true)));
	external.transport_cash_return_daily_frac = double(external_block.get(
		"transport_cash_return_daily_frac", 0.005));
	// R3d (§2.7): tetos em serie da renda de subsistencia (defaults declarados
	// 0,25%/dia de `M_exX` e 1,0x `M_exX`) e o interruptor da fase politica.
	external.grant_share_cap = std::clamp(double(external_block.get(
		"grant_share_cap", 0.0025)), 0.0, 1.0);
	external.position_cap_multiple = std::max(0.0, double(external_block.get(
		"position_cap_multiple", 1.0)));
	external.grant_sunset = bool(external_block.get("grant_sunset", false));
	// R3e: o BoP pode ser ligado independentemente das fases anteriores; ele
	// so' registra as linhas dos fluxos que EXISTEM e publica a identidade.
	// (O combo R3e do plano liga todas as flags juntas.)
	// R3d: o encadeamento do plano (R3c-ON = OFF do R3d) exige a camada
	// mundial ligada; sem ela a flag e tratada como desligada.
	if (external.services_grant && !external.world_trade) {
		UtilityFunctions::push_error(
			"rework.external.services_grant requer world_trade: flag tratada "
			"como desligada");
		external.services_grant = false;
	}
	// ESCALA §19.13: o B2B e' composicao nacional + mundial. Com qualquer uma
	// OFF a flag e' tratada como desligada (mundo identico ao sem ela).
	if (external.b2b_v1
			&& !(external.national_layer && external.world_trade)) {
		UtilityFunctions::push_error(
			"rework.external.b2b_v1 requer national_layer + world_trade: "
			"flag tratada como desligada");
		external.b2b_v1 = false;
	}
	sim_core_.set_external_rework(external);
	// R4 (rework.prices): flags do pilar de precos. Defaults COMPILADOS OFF:
	// o loader NAO aplica default true (diferente do `external`); o flip e'
	// explicito no rework.json (R4c1/R4c2). No R4a `floor_cost` e' lida por
	// `prices.cpp`/`production.cpp`; as demais seguem reservadas.
	const Dictionary prices_block = values.get("prices", Dictionary());
	PricesRework prices;
	prices.floor_cost = bool(prices_block.get("floor_cost", false));
	prices.arbitrage = bool(prices_block.get("arbitrage", false));
	// R4b-2: sub-parametro da perna de venda (default true; o OFF/controle da
	// sub-fase e' `arb_sell=false`, que reproduz o ON do R4b-1 bit a bit).
	prices.arb_sell = bool(prices_block.get("arb_sell", true));
	prices.arb_food = bool(prices_block.get("arb_food", false));
	prices.arb_min_spread = std::clamp(double(
		prices_block.get("arb_min_spread", 0.05)), 0.0, 1.0);
	prices.arb_cover_days = std::max(0.0, double(
		prices_block.get("arb_cover_days", 1.0)));
	prices.arb_min_cover_days = std::max(0.0, double(
		prices_block.get("arb_min_cover_days", 0.5)));
	prices.bubble_multiple = std::max(0.0, double(
		prices_block.get("bubble_multiple", 3.0)));
	// §4.1: combinacao invalida e' tratada como desligada, com motivo no
	// status. `arbitrage` exige a camada nacional; `arb_food` nao e' suportado.
	if (prices.arbitrage && !external.national_layer) {
		prices.arbitrage = false;
		prices.config_note = "arbitrage requer external.national_layer";
	}
	if (prices.arb_food) {
		prices.arb_food = false;
		if (!prices.config_note.empty()) {
			prices.config_note += "; ";
		}
		prices.config_note += "arb_food nao suportado";
	}
	sim_core_.set_prices_rework(prices);
	// R6a (rework.basket_split): reparticao corrigida da cesta alimentar.
	// Default COMPILADO false: sem a chave o caminho antigo de
	// `consumption.cpp` continua byte a byte o de hoje. A flag e' configuracao
	// de fluxo diario e nao vai ao save.
	sim_core_.set_basket_split(bool(values.get("basket_split", false)));
	// R6b (rework.services_demand): servicos por DEMANDA. Default COMPILADO
	// false: sem a chave, o residuo de `phase_accounting`, o save e o status
	// continuam byte a byte os de hoje. O flip e' PROIBIDO nesta leva (so'
	// depois de R6c/R6d); o harness liga por `--services-demand=1`.
	sim_core_.set_services_demand(bool(values.get("services_demand", false)));
	// R6c (rework.informality_endogenous): informalidade endogena. Default
	// COMPILADO false e flip PROIBIDO nesta fase (so' depois de R6d). A curva
	// e a rampa sao configuracao DECLARADA (laboratorio de sensibilidade); nao
	// vao ao save e nunca sao calibradas contra o ILO. `informality_endogenous`
	// liga o canal; os `informality_hazard_*`/`informality_ramp_months` so'
	// mudam a curva (defaults = D2/D1).
	sim_core_.set_informality_endogenous(
		bool(values.get("informality_endogenous", false)));
	ws_.informality_hazard_delay = std::clamp(double(
		values.get("informality_hazard_delay", kInformalHazardDelayMonths)),
		0.0, 60.0);
	ws_.informality_hazard_slope = std::clamp(double(
		values.get("informality_hazard_slope", kInformalHazardSlope)),
		0.0, 1.0);
	ws_.informality_hazard_max = std::clamp(double(
		values.get("informality_hazard_max", kInformalHazardMax)),
		0.0, 1.0);
	ws_.informality_ramp_months = std::clamp(int(
		values.get("informality_ramp_months", kInformalRampMonths)), 0, 120);
	ws_.informality_formalization_demand = std::clamp(double(
		values.get("informality_formalization_demand", kFormalizationDemand)),
		0.0, 1.0);
	// R6d (rework.underemployment): subemprego D4. Default COMPILADO false e
	// flip PROIBIDO nesta leva. A flag e' configuracao de fluxo (nao vai ao
	// save); o estado novo (matriz 3x3) so' existe com ela ON.
	sim_core_.set_underemployment(
		bool(values.get("underemployment", false)));
	// FB b1 (rework.investment_endogenous): investimento endogeno em SERVICOS.
	// Default COMPILADO false e SEM flip nesta leva; o harness liga por
	// `--investment-endogenous=1`. OFF = nenhum calculo/campo/save/status novo.
	// FB b2: a sub-chave `industry` (default false) liga SÓ o caminho
	// industrial; a mestra continua dona do bloco de estado. Aceita tanto o
	// formato atual (booleano + chave separada) quanto o bloco aninhado.
	const Variant investment_value =
		values.get("investment_endogenous", false);
	bool investment_on = false;
	bool industry_on = false;
	if (investment_value.get_type() == Variant::DICTIONARY) {
		const Dictionary block = investment_value;
		investment_on = bool(block.get("on", false));
		industry_on = bool(block.get("industry", false));
	} else {
		investment_on = bool(investment_value);
		industry_on = bool(values.get(
			"investment_endogenous_industry", false));
	}
	sim_core_.set_investment_endogenous(investment_on);
	sim_core_.set_investment_industry(industry_on);
	// §2.1/§2.2/§2.3 (R6): manutencao declarada, demolicao com sucata e as
	// duas alavancas de infra. Default COMPILADO false e nenhuma chave no
	// rework.json antes desta leva: OFF mantem o mundo byte a byte.
	ws_.plant_maintenance = bool(values.get("plant_maintenance", false));
	ws_.maintenance_efficiency =
		bool(values.get("maintenance_efficiency", false));
	ws_.demolition_scrap = bool(values.get("demolition_scrap", false));
	ws_.infra_production = bool(values.get("infra_production", false));
	ws_.infra_freight = bool(values.get("infra_freight", false));
	// R7.1 (rework.housing_rating, default false): historico de credito do
	// tomador (EMA diaria H=90 do aluguel pago contra a obrigacao). OFF =
	// campo constante 0.5 no save e mundo byte a byte.
	ws_.housing_rating = bool(values.get("housing_rating", false));
	// R7.2 (rework.housing_market, default false): preco por cap rate efetivo
	// e teto preco/renda. OFF = preco legado byte a byte e status sem chaves.
	ws_.housing_market = bool(values.get("housing_market", false));
	// R7.3 etapa 1 (rework.housing_credit, default false): venda a vista
	// FIRM -> HOUSEHOLD, posse por unidade/tier e save v50. Exige
	// housing_rating E housing_market ligadas; sem elas a config e' recusada
	// com erro visivel e a flag fica desligada (mesmo padrao de banks.*).
	{
		const bool housing_credit_flag =
			bool(values.get("housing_credit", false));
		ws_.housing_credit_config_error.clear();
		if (housing_credit_flag
				&& !(ws_.housing_rating && ws_.housing_market)) {
			ws_.housing_credit_config_error =
				"rework.housing_credit requer rework.housing_rating e "
				"rework.housing_market";
			UtilityFunctions::push_error(
				"rework.housing_credit requer rework.housing_rating e "
				"rework.housing_market: flag tratada como desligada");
		}
		ws_.housing_credit = housing_credit_flag
			&& ws_.housing_rating && ws_.housing_market;
	}
	// R7.4 (rework.housing_supply, default false): construcao recalibrada,
	// POPULAR pelo incorporador, social contraciclico e housing_stress na
	// migracao. Depende de R7.2 (market) e R7.3 (credit); sem as duas a config
	// e' recusada com erro visivel e a flag fica desligada (mesmo padrao de
	// housing_credit/banks.*).
	{
		const bool housing_supply_flag =
			bool(values.get("housing_supply", false));
		std::string supply_error;
		ws_.housing_supply = ogs::housing::resolve_supply_flag(
			housing_supply_flag, ws_.housing_market, ws_.housing_credit,
			&supply_error);
		ws_.housing_supply_config_error = supply_error;
		if (!supply_error.empty()) {
			UtilityFunctions::push_error(
				"rework.housing_supply requer rework.housing_market e "
				"rework.housing_credit: flag tratada como desligada");
		}
	}
	// R8.0 (rework.fleet_diag, default false): diagnostico de leitura da frota
	// real x derivada no status (docs/economy/fleet_r8.md secao 5). Nao escreve
	// estado, save nem dinheiro; OFF nao cria chave nova no status.
	ws_.fleet_diag = bool(values.get("fleet_diag", false));
	// R8.1 (rework.fleet_entities, default false): pool de frota por
	// (dono, modal, classe), migracao em sombra da frota nacional derivada
	// (docs/economy/fleet_r8.md secao 5). OFF nao cria estado, bloco de save
	// nem chave de status. ON monta os pools a partir dos grupos existentes
	// (tudo privado nos grupos existentes; recorte estatal fica para sub-leva
	// futura). Estrela do portao: `init_fleet_entities` e' deterministico e
	// sem dinheiro; chamar aqui cobre mundo novo e load com a flag ligada.
	ws_.fleet_entities = bool(values.get("fleet_entities", false));
	if (ws_.fleet_entities) {
		sim_core_.init_fleet_entities();
	} else {
		ws_.fleet_pools.clear();
	}
	// R8.2 etapa 1 (rework.fleet_freight, default false): frete pago ao dono
	// do pool FleetEntity (docs/economy/fleet_r8.md secao 5, frete ao dono da
	// frota). Exige `fleet_entities` ON; sem ela a config e' recusada com
	// erro visivel e a flag fica desligada (padrao de housing_credit/banks.*).
	{
		const bool fleet_freight_flag =
			bool(values.get("fleet_freight", false));
		ws_.fleet_freight_config_error.clear();
		if (fleet_freight_flag && !ws_.fleet_entities) {
			ws_.fleet_freight_config_error =
				"rework.fleet_freight requer rework.fleet_entities";
			UtilityFunctions::push_error(
				"rework.fleet_freight requer rework.fleet_entities: flag "
				"tratada como desligada");
		}
		ws_.fleet_freight = fleet_freight_flag && ws_.fleet_entities;
		if (!ws_.fleet_freight) {
			ws_.fleet_freight_paid_total = ogs::Money{};
		}
	}
	// R8.3 etapa 1 (rework.fleet_acquisition, default false): aquisicao a vista
	// e baixa de veiculos pelo grupo dono do pool (docs/economy/fleet_r8.md;
	// numeracao da instrucao, escopo R8.2 do doc). Exige `fleet_entities` E
	// `fleet_freight` ON; sem as duas a config e' recusada com erro visivel e
	// a flag fica desligada (mesmo padrao de fleet_freight/housing_credit).
	{
		const bool fleet_acquisition_flag =
			bool(values.get("fleet_acquisition", false));
		ws_.fleet_acquisition_config_error.clear();
		if (fleet_acquisition_flag
				&& !(ws_.fleet_entities && ws_.fleet_freight)) {
			ws_.fleet_acquisition_config_error =
				"rework.fleet_acquisition requer rework.fleet_entities e "
				"rework.fleet_freight";
			UtilityFunctions::push_error(
				"rework.fleet_acquisition requer rework.fleet_entities e "
				"rework.fleet_freight: flag tratada como desligada");
		}
		ws_.fleet_acquisition = fleet_acquisition_flag
			&& ws_.fleet_entities && ws_.fleet_freight;
		if (!ws_.fleet_acquisition) {
			for (auto& group : ws_.groups) {
				group.fleet_capex_total = ogs::Money{};
			}
			for (auto& row : ws_.fleets) {
				row.second.capex_total = ogs::Money{};
			}
		}
	}
	// R8.5 etapa 1 (rework.fleet_replacement_signal, default false): sinal de
	// demanda de reposicao da frota a industria como ancora exogena do
	// potential_demand (docs/economy/fleet_r8.md secao R8.5). Exige
	// `fleet_acquisition` ON (que ja' exige fleet_entities + fleet_freight);
	// sem ela a config e' recusada com erro visivel e a flag fica desligada
	// (mesmo padrao de fleet_freight/fleet_acquisition). OFF bit a bit: sem
	// ancora, sem chave nova no status e sem bump de save.
	{
		const bool fleet_replacement_signal_flag =
			bool(values.get("fleet_replacement_signal", false));
		std::string error;
		ws_.fleet_replacement_signal = ogs::fleet_replacement_signal_resolve(
			fleet_replacement_signal_flag, ws_.fleet_acquisition, &error);
		ws_.fleet_replacement_signal_config_error = error;
		if (!error.empty()) {
			UtilityFunctions::push_error(String(
				(error + ": flag tratada como desligada").c_str()));
		}
	}
	// ESCALA leva 4 (D-ESC-17): `day0_realistic` default FALSE, sem flip.
	// So' vale com o combo completo (services_demand + informality_endogenous +
	// investment_endogenous); qualquer outra combinacao e' invalida: a flag e'
	// tratada como desligada e o motivo vai para o log/status. O seed so' roda
	// em mundo novo (initialize_world); load nunca re-semeia.
	bool day0_valid = false;
	{
		const bool day0_flag = bool(values.get("day0_realistic", false));
		day0_valid = day0_flag && ws_.services_demand
			&& ws_.informality_endogenous && investment_on;
		if (day0_flag && !day0_valid) {
			UtilityFunctions::push_error(
				"rework.day0_realistic exige services_demand + "
				"informality_endogenous + investment_endogenous: flag tratada "
				"como desligada");
		}
		sim_core_.set_day0_realistic(day0_valid);
	}
	// ESCALA §17.13/B1 (rework.ports_day0): seed dos portos reais. Default
	// FALSE; so' vale com `day0_realistic` ON (mundo novo). O GDScript so'
	// troca o arquivo de portos quando o mesmo predicado vale; aqui o nucleo
	// marca que `capacity_t_per_day` do arquivo pode ser lido. OFF mantem a
	// formula por populacao byte a byte.
	{
		const bool ports_flag = bool(values.get("ports_day0", false));
		if (ports_flag && !day0_valid) {
			UtilityFunctions::push_error(
				"rework.ports_day0 exige rework.day0_realistic ON: flag "
				"tratada como desligada");
		}
		ws_.ports_day0 = ports_flag && day0_valid;
	}
	// ESCALA §17.13/B2 (rework.external.port_budget): o teto por cais so'
	// existe sobre o dado real de portos. Sem `ports_day0` (seed sintetico)
	// ou sem o combo do dia 0, a flag e' tratada como desligada e o motivo vai
	// para o log. OFF mantem o caminho de hoje byte a byte.
	{
		const bool budget_flag = ws_.external_rework.port_budget;
		if (budget_flag && !(ws_.ports_day0 && day0_valid)) {
			UtilityFunctions::push_error(
				"rework.external.port_budget exige rework.ports_day0 + "
				"rework.day0_realistic ON: flag tratada como desligada");
		}
		ws_.external_rework.port_budget =
			budget_flag && ws_.ports_day0 && day0_valid;
	}
	// D-MEM-03 (rework.service_tail_aggregate): cauda agregada por
	// cidade x setor. Default COMPILADO false; so' vale com `day0_realistic`
	// ON (a cauda so' existe la). OFF mantem o caminho por firma byte a byte.
	const bool tail_flag = bool(
		values.get("service_tail_aggregate", false));
	if (tail_flag && !day0_valid) {
		UtilityFunctions::push_error(
			"rework.service_tail_aggregate exige rework.day0_realistic ON: "
			"flag tratada como desligada");
	}
	sim_core_.set_service_tail_aggregate(tail_flag && day0_valid);
	// H5 (D-ESC-24/28): re-ancora da comida pelo PRECO RELATIVO. Default FALSE;
	// so' vale com `day0_realistic` ON (mundo novo realista). A definicao
	// estatica e' `factor` (default 1,0) e `k_min` (default 0,5); `factor > 1`
	// e' tratado como 1,0 (a ancora so' barateia comida — D-ESC-25). Nenhum
	// destes valores vai ao save.
	bool food_anchor_flag = false;
	double food_anchor_factor = 1.0;
	double food_anchor_k_min = 0.5;
	{
		const Variant anchor_value = values.get("food_price_anchor", Variant());
		if (anchor_value.get_type() == Variant::DICTIONARY) {
			const Dictionary block = anchor_value;
			food_anchor_flag = bool(block.get("enabled", false));
			food_anchor_factor = std::clamp(
				double(block.get("factor", 1.0)), 0.0, 1.0);
			food_anchor_k_min = std::clamp(
				double(block.get("k_min", 0.5)), 0.0, 1.0);
		} else if (anchor_value.get_type() == Variant::BOOL) {
			food_anchor_flag = bool(anchor_value);
		}
		if (food_anchor_flag && !day0_valid) {
			UtilityFunctions::push_error(
				"rework.food_price_anchor exige rework.day0_realistic ON: "
				"flag tratada como desligada");
		}
		sim_core_.set_food_price_anchor(food_anchor_flag && day0_valid,
			food_anchor_factor, food_anchor_k_min);
	}
	// ESCALA §13.10/§13.11: re-ancora da cesta NAO-SERVICO (t/sigma do ICP,
	// aluguel do modelo). Default FALSE; so' vale com `day0_realistic` ON
	// (mundo novo realista). Nada e' estado: a flag e' configuracao de fluxo e
	// nao vai ao save; OFF mantem `allocate_maslow` byte a byte.
	const bool basket_reanchor_flag = bool(
		values.get("basket_reanchor", false));
	if (basket_reanchor_flag && !day0_valid) {
		UtilityFunctions::push_error(
			"rework.basket_reanchor exige rework.day0_realistic ON: "
			"flag tratada como desligada");
	}
	sim_core_.set_basket_reanchor(basket_reanchor_flag && day0_valid);
	// ESCALA §17 (G2): seed da industria de bens por valor. Default FALSE;
	// so' vale com `day0_realistic` ON (mundo novo). OFF = caminho atual
	// byte a byte (o arquivo novo nao e' lido).
	const bool goods_seed_flag = bool(values.get("day0_goods", false));
	if (goods_seed_flag && !day0_valid) {
		UtilityFunctions::push_error(
			"rework.day0_goods exige rework.day0_realistic ON: flag tratada "
			"como desligada");
	}
	sim_core_.set_day0_goods(goods_seed_flag && day0_valid);
	// R8.6 (rework.vehicle_seed, default false): semente dia-0 de veiculos +
	// cadeia companheira (docs/economy/vehicle_seed.md; D-158). Exige
	// day0_goods ON e mundo novo; sem isso a config e' recusada com
	// config_error e a flag fica desligada (OFF nao cria chave nova).
	{
		const bool vehicle_seed_flag =
			bool(values.get("vehicle_seed", false));
		std::string error;
		ws_.vehicle_seed = ogs::vehicle_seed::resolve_flag(
			vehicle_seed_flag, ws_.day0_goods, &error);
		ws_.vehicle_seed_config_error = error;
		if (!error.empty()) {
			UtilityFunctions::push_error(String(
				(error + ": flag tratada como desligada").c_str()));
		}
		if (!ws_.vehicle_seed) {
			ws_.vehicle_seed_seeded = false;
		}
	}
	// R8.7 (rework.vehicle_inputs, default false): semente dia-0 minima de
	// tires + rubber e sinal 1 nivel aos insumos diretos. Exige day0_goods
	// ON (mundo novo); sem isso config_error e flag desligada (padrao R8.6).
	{
		const bool vehicle_inputs_flag =
			bool(values.get("vehicle_inputs", false));
		std::string error;
		ws_.vehicle_inputs = ogs::vehicle_inputs::resolve_flag(
			vehicle_inputs_flag, ws_.day0_goods, &error);
		ws_.vehicle_inputs_config_error = error;
		if (!error.empty()) {
			UtilityFunctions::push_error(String(
				(error + ": flag tratada como desligada").c_str()));
		}
		if (!ws_.vehicle_inputs) {
			ws_.vehicle_inputs_seeded = false;
		}
	}
	// R8.7 (rework.vehicle_pop_demand, default false): consumo pequeno de
	// veiculos pelas familias; independente das demais flags (inert sem os
	// produtos/estratos). OFF sem chave nova no status/save.
	{
		ws_.vehicle_pop_demand =
			bool(values.get("vehicle_pop_demand", false));
		sim_core_.set_vehicle_pop_demand(ws_.vehicle_pop_demand);
	}
	// D-161 (rework.b2b_allocation, default false): leva estrutural de
	// alocacao do B2B. ON: (d) pedido pela regua operada, (a) reserva pelo
	// realizado D16, (e) rateio deterministico entre predios da mesma cidade.
	// Configuracao de fluxo: nao vai ao save; OFF nao cria chave no status.
	{
		const bool b2b_allocation_flag =
			bool(values.get("b2b_allocation", false));
		sim_core_.set_b2b_allocation(b2b_allocation_flag);
		ws_.b2b_allocation = b2b_allocation_flag;
	}
	// R5 (rework.people): flags de pessoas. Defaults COMPILADOS OFF
	// (`PeopleRework{}`): um definitions sem o bloco mantem o mundo de hoje bit
	// a bit. O bloco existe para o laboratorio das sub-fases; nenhum numero e'
	// inventado aqui — os campos numericos `null` ficam sem valor (o R5a so'
	// le `cohorts`). Combinacoes invalidas (N10) desligam a flag dependente com
	// o motivo em `config_note`, como no R4.
	const Dictionary people_block = values.get("people", Dictionary());
	PeopleRework people;
	people.cohorts = bool(people_block.get("cohorts", false));
	people.maslow = bool(people_block.get("maslow", false));
	people.tfr = bool(people_block.get("tfr", false));
	people.employment = bool(people_block.get("employment", false));
	people.education = bool(people_block.get("education", false));
	people.migration = bool(people_block.get("migration", false));
	// R5e-QA (DIAGNOSTICO): bits de laboratorio, ausentes no rework.json. So
	// chegam pelo harness (`--edu-floor-off`/`--edu-parametric-mix`); default
	// false mantem o mundo e os gates bit a bit.
	people.education_floor_off =
		bool(people_block.get("education_floor_off", false));
	people.education_parametric_mix =
		bool(people_block.get("education_parametric_mix", false));
	people.cushion_months = std::clamp(
		double(people_block.get("cushion_months", 6.0)), 0.0, 120.0);
	people.study_premium_threshold = std::clamp(
		double(people_block.get("study_premium_threshold", 1.10)),
		1.0, 10.0);
	const auto add_people_note = [&people](const char* text) {
		if (!people.config_note.empty()) {
			people.config_note += "; ";
		}
		people.config_note += text;
	};
	const String education_seed =
		people_block.get("education_seed", String("none"));
	if (education_seed == "none" || education_seed == "barro_lee") {
		people.education_seed =
			std::string(education_seed.utf8().get_data());
	} else {
		add_people_note("education_seed desconhecido: tratado como none");
		people.education_seed = "none";
		people.education = false;
	}
	// Arrays de 3 (degraus 2, 3, 4). `null`/ausente = a calibrar na fase; o
	// array so' e' valido com os TRES numeros. A ordem `g[4] > g[3] > g[2] >= 0`
	// e' validada no load (violacao = maslow desligado + motivo).
	const auto read_people_triplet = [](const Dictionary& block,
			const char* key, double out[3], bool& valid) {
		valid = false;
		const Variant value = block.get(key, Variant());
		if (value.get_type() != Variant::ARRAY) {
			return;
		}
		const Array array = value;
		if (array.size() != 3) {
			return;
		}
		for (int i = 0; i < 3; ++i) {
			if (array[i].get_type() == Variant::NIL) {
				return;
			}
			out[i] = double(array[i]);
		}
		valid = true;
	};
	read_people_triplet(people_block, "maslow_elasticity",
		people.maslow_elasticity, people.maslow_elasticity_valid);
	read_people_triplet(people_block, "maslow_income_exponent",
		people.maslow_income_exponent, people.maslow_income_exponent_valid);
	if (people.maslow_income_exponent_valid) {
		const double* g = people.maslow_income_exponent;
		if (g[0] < 0.0 || !(g[1] > g[0]) || !(g[2] > g[1])) {
			people.maslow_income_exponent_valid = false;
			people.maslow = false;
			add_people_note(
				"maslow_income_exponent fora da ordem g[4] > g[3] > g[2] >= 0");
		}
	}
	// R5b: `maslow` sem as DUAS curvas declaradas é config inválida (o plano
	// manda o load desligar com motivo, não inventar e/g). `null` no
	// rework.json = a calibrar; o laboratório passa os arrays pelo override.
	if (people.maslow && (!people.maslow_elasticity_valid
			|| !people.maslow_income_exponent_valid)) {
		people.maslow = false;
		add_people_note(
			"maslow exige maslow_elasticity e maslow_income_exponent validos");
	}
	// `tfr_exponents` (R5c) e as taxas do pendulo (R5d): opcionais.
	const Dictionary tfr_block =
		people_block.get("tfr_exponents", Dictionary());
	const auto read_optional_number = [](const Dictionary& block,
			const char* key, double& out) -> bool {
		const Variant value = block.get(key, Variant());
		if (value.get_type() == Variant::NIL) {
			return false;
		}
		out = double(value);
		return true;
	};
	const bool tfr_income = read_optional_number(tfr_block, "income",
		people.tfr_exponent_income);
	const bool tfr_education = read_optional_number(tfr_block, "education",
		people.tfr_exponent_education);
	const bool tfr_urban = read_optional_number(tfr_block, "urban",
		people.tfr_exponent_urban);
	people.tfr_exponents_valid = tfr_income && tfr_education && tfr_urban;
	const bool match_rate = read_optional_number(people_block,
		"match_rate_month", people.match_rate_month);
	const bool separation_rate = read_optional_number(people_block,
		"separation_rate_month", people.separation_rate_month);
	people.employment_rates_valid = match_rate && separation_rate;
	// N10: maslow/tfr/employment/education exigem cohorts (orcamento,
	// `female`, emprego e escolaridade sao por celula). R5f: a migracao por
	// trajetoria tambem move PESSOAS nas coortes; sem celulas nao ha fluxo por
	// coorte, entao a flag cai no caminho legado e o motivo fica registrado.
	if (!people.cohorts && (people.maslow || people.tfr
			|| people.employment || people.education
			|| people.migration)) {
		add_people_note("maslow/tfr/employment/education/migration exigem "
			"people.cohorts");
		people.maslow = false;
		people.tfr = false;
		people.employment = false;
		people.education = false;
		people.migration = false;
	}
	sim_core_.set_people_rework(people);
	status_invalidate();
}

// ---------------------------------------------------------------------------
// R6b (rework.services_demand) - DADO ICP 2021 DO ENVELOPE D1
// (data/definitions/economy/service_consumption_shares.json ->
// `nations.<tag>.share_total`). DEFINICAO estatica, nao entra no save e so' e'
// lida no caminho ON (`SimCore::nation_service_share`). Nacao sem linha usa o
// fallback declarado do grupo de renda (mediana ICP do grupo). O arquivo e'
// opcional no binario, mas a guarda do GDScript torna ausencia visivel quando
// `services_demand` esta ON (push_error); com a flag OFF a carga e' inerte.
// ---------------------------------------------------------------------------

void EconomySim::set_service_consumption_shares(const Variant& data) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	if (data.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary root = data;
	Dictionary nations = root.get("nations", Dictionary());
	if (nations.is_empty()) {
		return;
	}
	const Array tags = nations.keys();
	std::map<std::string, double> parsed;
	for (int index = 0; index < tags.size(); ++index) {
		const String tag = String(tags[index]);
		if (tag.is_empty()) {
			continue;
		}
		const Variant entry = nations.get(tag, Variant());
		double value = -1.0;
		if (entry.get_type() == Variant::DICTIONARY) {
			const Dictionary d = entry;
			value = static_cast<double>(d.get("share_total", -1.0));
			if (value < 0.0) {
				value = static_cast<double>(d.get("share", -1.0));
			}
		} else if (entry.get_type() == Variant::FLOAT
				|| entry.get_type() == Variant::INT) {
			value = static_cast<double>(entry);
		}
		if (!std::isfinite(value) || value < 0.0 || value > 1.0) {
			continue;
		}
		parsed[std::string(tag.utf8().get_data())] = value;
	}
	if (parsed.empty()) {
		return;
	}
	ws_.service_consumption_shares = std::move(parsed);
	status_invalidate();
}

Dictionary EconomySim::get_service_consumption_shares_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["nations"] = static_cast<int>(ws_.service_consumption_shares.size());
	Dictionary fallbacks;
	fallbacks["LIC"] = kServicesShareLic;
	fallbacks["LMC"] = kServicesShareLmc;
	fallbacks["UMC"] = kServicesShareUmc;
	fallbacks["HIC"] = kServicesShareHic;
	fallbacks["INX"] = kServicesShareInx;
	out["fallback"] = fallbacks;
	out["source"] =
		String("service_consumption_shares.json:nations.share_total");
	return out;
}

// ---------------------------------------------------------------------------
// H5 (D-ESC-21/22) - DADO ICP 2021 DA COMIDA
// (data/definitions/economy/food_consumption_shares.json ->
// `nations.<tag>.share_food_hfce`). DEFINICAO estatica, nao entra no save.
// `share_food_aic` e' o denominador secundario (publicado, fora da regra).
// Nacao sem linha fica AUSENTE; o alvo efetivo usa a mediana do grupo de
// renda (`group_medians`, declarada) e SAH/VEN (sem grupo) ficam no_data.
// A guarda anti-silencio do GDScript torna ausencia visivel com a flag ON.
// ---------------------------------------------------------------------------

void EconomySim::set_food_consumption_shares(const Variant& data) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	if (data.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary root = data;
	const Dictionary nations = root.get("nations", Dictionary());
	if (nations.is_empty()) {
		return;
	}
	std::map<std::string, double> shares;
	std::map<std::string, double> shares_aic;
	const Array tags = nations.keys();
	for (int index = 0; index < tags.size(); ++index) {
		const String tag = String(tags[index]);
		if (tag.is_empty()) {
			continue;
		}
		const Variant entry = nations.get(tag, Variant());
		if (entry.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary d = entry;
		const double hfce = static_cast<double>(
			d.get("share_food_hfce", -1.0));
		if (!std::isfinite(hfce) || hfce <= 0.0 || hfce >= 1.0) {
			continue;
		}
		shares[std::string(tag.utf8().get_data())] = hfce;
		const double aic = static_cast<double>(
			d.get("share_food_aic", -1.0));
		if (std::isfinite(aic) && aic > 0.0 && aic < 1.0) {
			shares_aic[std::string(tag.utf8().get_data())] = aic;
		}
	}
	if (shares.empty()) {
		return;
	}
	ws_.food_consumption_shares = std::move(shares);
	ws_.food_consumption_share_aic = std::move(shares_aic);
	ws_.food_consumption_group_median.clear();
	const Dictionary groups = root.get("group_medians", Dictionary());
	const Array group_keys = groups.keys();
	for (int index = 0; index < group_keys.size(); ++index) {
		const String group = String(group_keys[index]);
		const Variant entry = groups.get(group, Variant());
		if (entry.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const double median = static_cast<double>(
			(Dictionary(entry)).get("median_share_food_hfce", -1.0));
		if (std::isfinite(median) && median > 0.0 && median < 1.0) {
			ws_.food_consumption_group_median[
				std::string(group.utf8().get_data())] = median;
		}
	}
	ws_.food_consumption_loaded = true;
	status_invalidate();
}

Dictionary EconomySim::get_food_consumption_shares_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["nations"] = static_cast<int>(ws_.food_consumption_shares.size());
	out["loaded"] = ws_.food_consumption_loaded;
	Dictionary medians;
	for (const auto& entry : ws_.food_consumption_group_median) {
		medians[String(entry.first.c_str())] = entry.second;
	}
	out["group_medians"] = medians;
	out["source"] =
		String("food_consumption_shares.json:nations.share_food_hfce");
	return out;
}

double EconomySim::get_food_consumption_share(const String& nation) const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	const std::string tag(nation.utf8().get_data());
	const auto own = ws_.food_consumption_shares.find(tag);
	if (own != ws_.food_consumption_shares.end()) {
		return own->second;
	}
	// Fallback declarado: mediana do grupo de renda. Nacao sem grupo (INX,
	// SAH/VEN) e' no_data (-1): nenhum valor por pais e' inventado.
	const auto group = ws_.income_groups.find(tag);
	if (group == ws_.income_groups.end()) {
		return -1.0;
	}
	const auto median = ws_.food_consumption_group_median.find(group->second);
	if (median == ws_.food_consumption_group_median.end()) {
		return -1.0;
	}
	return median->second;
}

Dictionary EconomySim::get_food_price_anchor_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["enabled"] = ws_.food_price_anchor;
	out["factor"] = ws_.food_price_anchor_factor;
	out["k_min"] = ws_.food_price_anchor_k_min;
	out["applied"] = ws_.food_price_anchor_applied;
	out["solvency"] = ws_.food_price_anchor_solvency;
	out["binding_nation"] =
		String(ws_.food_price_anchor_binding_nation.c_str());
	out["solvency_bound"] = ws_.food_price_anchor_solvency_bound;
	out["solvency_above_one"] = ws_.food_price_anchor_solvency_above_one;
	out["applied_done"] = ws_.food_price_anchor_applied_done;
	out["source"] = String("rework.food_price_anchor");
	Array products;
	for (const int product : ws_.food_products) {
		products.append(product);
	}
	out["food_products"] = products;
	return out;
}

Dictionary EconomySim::get_goods_seed_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	const GoodsSeedReport& report = ws_.day0_goods_report;
	out["enabled"] = ws_.day0_goods;
	out["seeded"] = ws_.day0_goods_seeded;
	out["source"] = String(report.source.c_str());
	out["target_value"] = report.target_value;
	out["seed_value"] = report.seed_value;
	out["icons"] = report.icons;
	out["aggregates"] = report.aggregates;
	out["icon_capacity"] = report.icon_capacity;
	out["aggregate_capacity"] = report.aggregate_capacity;
	out["firm_count"] = report.firm_count;
	out["shortfall_land"] = report.shortfall_land;
	out["shortfall_jobs"] = report.shortfall_jobs;
	// §17.2.4: teto em cadeia, publicado com a fonte/proxy declarado.
	out["cap_16"] = report.cap_16;
	out["cap_16_available"] = report.cap_16_available;
	out["cap_16_source"] = String(report.cap_16_source.c_str());
	out["shortfall_cap16"] = report.shortfall_cap16;
	out["icon_capped_share"] = report.icon_capped_share;
	out["root_capacity"] = report.root_capacity;
	out["roots"] = report.roots;
	out["root_local_t"] = report.root_local_t;
	out["root_data_t"] = report.root_data_t;
	out["root_imported_t"] = report.root_imported_t;
	auto root_map = [](const std::map<std::string, double>& rows) {
		Dictionary out_map;
		for (const auto& row : rows) {
			out_map[String(row.first.c_str())] = row.second;
		}
		return out_map;
	};
	out["root_local_by_good"] = root_map(report.root_local_by_good);
	out["root_data_by_good"] = root_map(report.root_data_by_good);
	out["root_imported_by_good"] = root_map(report.root_imported_by_good);
	// §17.16 religado: estoque de abertura do fertilizante (primeira janela).
	out["fertilizer_bootstrap_t"] = report.fertilizer_bootstrap_t;
	Dictionary coverage;
	for (const auto& row : report.coverage) {
		coverage[String(row.first.c_str())] = row.second;
	}
	out["coverage"] = coverage;
	// Alocacao publicada (nao e' save): capacidade semeada por nacao x
	// categoria, so' das linhas `SEED-GOODS-*`. Permite comparar com o share
	// do dado G1 sem confundir com a industria pre-existente do bootstrap.
	Dictionary nations;
	for (const Building& building : ws_.buildings) {
		if (building.id.rfind("SEED-GOODS-", 0) != 0
				|| building.resource.empty() || building.city.empty()) {
			continue;
		}
		std::string nation;
		const auto lookup = ws_.city_lookup.find(building.city);
		if (lookup != ws_.city_lookup.end()
				&& lookup->second >= 0
				&& lookup->second < static_cast<int>(ws_.cities.size())) {
			nation = ws_.cities[static_cast<std::size_t>(
				lookup->second)].nation;
		} else {
			for (const City& city : ws_.cities) {
				if (city.id == building.city) {
					nation = city.nation;
					break;
				}
			}
		}
		if (nation.empty()) {
			continue;
		}
		const String tag(nation.c_str());
		Dictionary row = nations.get(tag, Dictionary());
		const String good(building.resource.c_str());
		row[good] = double(row.get(good, 0.0))
			+ std::max(0.0, building.capacity);
		nations[tag] = row;
	}
	out["nations"] = nations;
	return out;
}

Dictionary EconomySim::get_basket_reanchor_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["enabled"] = ws_.basket_reanchor;
	out["source"] = String("rework.basket_reanchor");
	out["food_shares_loaded"] = ws_.food_consumption_loaded;
	out["food_share_nations"] =
		static_cast<int>(ws_.food_consumption_shares.size());
	out["service_share_nations"] =
		static_cast<int>(ws_.service_consumption_shares.size());
	Dictionary nations;
	if (!ws_.basket_reanchor) {
		out["nations"] = nations;
		return out;
	}
	struct BasketRow {
		int cities = 0;
		int valid_cities = 0;
		int no_data_cities = 0;
		int capped_cities = 0;
		double food_share = -1.0;
		double service_share = -1.0;
		double food_spend = 0.0;
		double rent = 0.0;
		double budget = 0.0;
		double consumption_target = 0.0;
		double consumption_realized = 0.0;
		double basket_target = 0.0;
		double basket_realized = 0.0;
		double shortfall = 0.0;
		double goods_target = 0.0;
		double goods_feasible = 0.0;
		double goods_realized = 0.0;
		double shortfall_budget = 0.0;
		double shortfall_offer = 0.0;
		double service_target = 0.0;
		double service_realized = 0.0;
	};
	std::map<std::string, BasketRow> rows;
	for (const City& city : ws_.cities) {
		BasketRow& row = rows[city.nation];
		++row.cities;
		const Pop& pop = city.pop;
		if (!pop.basket_reanchor_valid) {
			++row.no_data_cities;
			continue;
		}
		++row.valid_cities;
		if (pop.basket_food_share > 0.0) {
			row.food_share = pop.basket_food_share;
		}
		if (pop.basket_service_share >= 0.0) {
			row.service_share = pop.basket_service_share;
		}
		if (pop.basket_budget_capped) {
			++row.capped_cities;
		}
		row.food_spend += std::max(0.0, port_to_double(pop.food_spend));
		row.rent += std::max(0.0, pop.basket_realized
			- pop.basket_goods_realized);
		row.budget += std::max(0.0, pop.basket_budget);
		row.consumption_target += std::max(0.0,
			pop.basket_consumption_target);
		row.consumption_realized += std::max(0.0,
			pop.basket_consumption_realized);
		row.basket_target += std::max(0.0, pop.basket_target);
		row.basket_realized += std::max(0.0, pop.basket_realized);
		row.shortfall += std::max(0.0, pop.basket_shortfall);
		row.goods_target += std::max(0.0, pop.basket_goods_target);
		row.goods_feasible += std::max(0.0, pop.basket_goods_feasible);
		row.goods_realized += std::max(0.0, pop.basket_goods_realized);
		row.shortfall_budget += std::max(0.0,
			pop.basket_shortfall_budget);
		row.shortfall_offer += std::max(0.0,
			pop.basket_shortfall_offer);
		row.service_target += std::max(0.0, pop.basket_service_target);
		row.service_realized += std::max(0.0, pop.basket_service_realized);
	}
	for (const auto& entry : rows) {
		const BasketRow& row = entry.second;
		Dictionary data;
		data["cities"] = row.cities;
		data["valid"] = row.valid_cities > 0;
		data["valid_cities"] = row.valid_cities;
		data["no_data_cities"] = row.no_data_cities;
		data["budget_capped_cities"] = row.capped_cities;
		data["food_share"] = row.food_share;
		data["service_share"] = row.service_share;
		data["food_spend"] = row.food_spend;
		data["rent"] = row.rent;
		data["budget"] = row.budget;
		data["consumption_target"] = row.consumption_target;
		data["consumption_realized"] = row.consumption_realized;
		data["basket_target"] = row.basket_target;
		data["basket_realized"] = row.basket_realized;
		data["basket_shortfall"] = row.shortfall;
		data["goods_target"] = row.goods_target;
		data["goods_feasible"] = row.goods_feasible;
		data["goods_realized"] = row.goods_realized;
		data["shortfall_budget"] = row.shortfall_budget;
		data["shortfall_offer"] = row.shortfall_offer;
		data["service_target"] = row.service_target;
		data["service_realized"] = row.service_realized;
		data["food_over_c"] = row.consumption_realized > 0.0
			? row.food_spend / row.consumption_realized : 0.0;
		data["service_over_c"] = row.consumption_realized > 0.0
			? row.service_realized / row.consumption_realized : 0.0;
		data["shortfall_share"] = row.basket_target > 0.0
			? row.shortfall / row.basket_target : 0.0;
		nations[String(entry.first.c_str())] = data;
	}
	out["nations"] = nations;
	return out;
}

// ---------------------------------------------------------------------------
// ESCALA leva 4 (D-ESC-11) - EMPREGO SETORIAL ILO 2026
// (data/definitions/economy/sector_employment_2026.json ->
// `nations.<tag>.{agri,industry,services}`). DEFINICAO estatica, so' lida com
// `rework.day0_realistic` ON. Shares tem de fechar em 1; nacao invalida fica
// FORA do mapa (no_data) e o seed recusa. Nenhum fallback para 0,30.
// ---------------------------------------------------------------------------

void EconomySim::set_sector_employment_2026(const Variant& data) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	if (data.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary root = data;
	const Dictionary nations = root.get("nations", Dictionary());
	if (nations.is_empty()) {
		return;
	}
	std::map<std::string, WorldState::SectorEmployment2026> parsed;
	const Array tags = nations.keys();
	for (int index = 0; index < tags.size(); ++index) {
		const String tag = String(tags[index]);
		if (tag.is_empty()) {
			continue;
		}
		const Variant entry = nations.get(tag, Variant());
		if (entry.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary d = entry;
		WorldState::SectorEmployment2026 row;
		row.agriculture = static_cast<double>(d.get("agri", -1.0));
		row.industry = static_cast<double>(d.get("industry", -1.0));
		row.services = static_cast<double>(d.get("services", -1.0));
		row.share_of_total = static_cast<double>(d.get("share_of_total", -1.0));
		row.year = int(d.get("year", 0));
		row.status = std::string(
			String(d.get("status", "")).utf8().get_data());
		row.method = std::string(
			String(d.get("method", "")).utf8().get_data());
		row.group = std::string(
			String(d.get("group", "")).utf8().get_data());
		row.proxy = bool(d.get("proxy", false));
		const double sum = row.agriculture + row.industry + row.services;
		if (!std::isfinite(sum) || row.agriculture < 0.0
				|| row.industry < 0.0 || row.services < 0.0
				|| std::fabs(sum - 1.0) > 1e-4) {
			continue;
		}
		row.valid = true;
		parsed[std::string(tag.utf8().get_data())] = row;
	}
	if (parsed.empty()) {
		return;
	}
	ws_.sector_employment_2026 = std::move(parsed);
	ws_.sector_employment_2026_loaded = true;
	status_invalidate();
}

Dictionary EconomySim::get_sector_employment_2026_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["nations"] = static_cast<int>(ws_.sector_employment_2026.size());
	out["loaded"] = ws_.sector_employment_2026_loaded;
	int ok = 0;
	int stale = 0;
	int proxy = 0;
	int proxy_flag = 0;
	for (const auto& entry : ws_.sector_employment_2026) {
		if (entry.second.status == "ok") {
			++ok;
		} else if (entry.second.status == "stale") {
			++stale;
		} else {
			++proxy;
		}
		if (entry.second.proxy) {
			++proxy_flag;
		}
	}
	out["status_ok"] = ok;
	out["status_stale"] = stale;
	out["status_proxy"] = proxy;
	out["proxy_flag"] = proxy_flag;
	out["source"] = String("sector_employment_2026.json:nations");
	return out;
}

// ---------------------------------------------------------------------------
// ESCALA leva 4 (D-ESC-12) - SALARIO CONVERGIDO DO ESTRATO
// (data/definitions/economy/service_wage_seed_2026.json). DEFINICAO estatica,
// so' lida com `rework.day0_realistic` ON. `nations.<tag>.wage` e' medido;
// `proxy.by_group`/`proxy.global` sao a mediana declarada da amostra. Nacao
// sem medida usa o proxy do grupo; sem grupo, o global; nunca 0,15 silencioso.
// ---------------------------------------------------------------------------

void EconomySim::set_service_wage_seed(const Variant& data) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	if (data.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary root = data;
	const Dictionary nations = root.get("nations", Dictionary());
	const Array tags = nations.keys();
	std::map<std::string, double> parsed;
	for (int index = 0; index < tags.size(); ++index) {
		const String tag = String(tags[index]);
		if (tag.is_empty()) {
			continue;
		}
		const Variant entry = nations.get(tag, Variant());
		double wage = -1.0;
		if (entry.get_type() == Variant::DICTIONARY) {
			const Dictionary d = entry;
			wage = static_cast<double>(d.get("wage", -1.0));
		} else if (entry.get_type() == Variant::FLOAT
				|| entry.get_type() == Variant::INT) {
			wage = static_cast<double>(entry);
		}
		if (!std::isfinite(wage) || wage <= 0.0) {
			continue;
		}
		parsed[std::string(tag.utf8().get_data())] = wage;
	}
	const Dictionary proxy = root.get("proxy", Dictionary());
	const Dictionary by_group = proxy.get("by_group", Dictionary());
	std::map<std::string, double> group_proxy;
	const Array groups = by_group.keys();
	for (int index = 0; index < groups.size(); ++index) {
		const String group = String(groups[index]);
		const double value = static_cast<double>(by_group.get(group, -1.0));
		if (!group.is_empty() && std::isfinite(value) && value > 0.0) {
			group_proxy[std::string(group.utf8().get_data())] = value;
		}
	}
	const double global = static_cast<double>(proxy.get("global", -1.0));
	if (parsed.empty() && group_proxy.empty()) {
		return;
	}
	ws_.service_wage_seed = std::move(parsed);
	ws_.service_wage_seed_by_group = std::move(group_proxy);
	ws_.service_wage_seed_global = (std::isfinite(global) && global > 0.0)
		? global : 0.0;
	ws_.service_wage_seed_loaded = true;
	status_invalidate();
}

Dictionary EconomySim::get_service_wage_seed_info() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	out["nations"] = static_cast<int>(ws_.service_wage_seed.size());
	out["loaded"] = ws_.service_wage_seed_loaded;
	Dictionary by_group;
	for (const auto& entry : ws_.service_wage_seed_by_group) {
		by_group[String(entry.first.c_str())] = entry.second;
	}
	out["by_group"] = by_group;
	out["global"] = ws_.service_wage_seed_global;
	out["source"] = String("service_wage_seed_2026.json:nations.wage");
	return out;
}

Dictionary EconomySim::get_rework_params() const {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	Dictionary out;
	Dictionary block;
	block["enabled"] = ws_.regional_cash;
	if (ws_.external_subceiling == 0) {
		block["external_subceiling"] = String("off");
	} else if (ws_.external_subceiling == 2) {
		block["external_subceiling"] = String("nonessential");
	} else {
		block["external_subceiling"] = String("all");
	}
	out["regional_cash"] = block;
	// R1b: estado do Tesouro (flag, config inválida e parâmetros do orçamento
	// regional).
	Dictionary treasury;
	treasury["enabled"] = ws_.national_treasury;
	if (!ws_.treasury_config_error.empty()) {
		treasury["config_error"] = String(ws_.treasury_config_error.c_str());
	}
	Dictionary regional_budget;
	regional_budget["share"] = ws_.regional_budget_share;
	regional_budget["population_floor_fraction"] =
		ws_.regional_budget_floor_fraction;
	regional_budget["works_share"] = ws_.regional_budget_works_share;
	regional_budget["maintenance_share"] =
		ws_.regional_budget_maintenance_share;
	treasury["regional_budget"] = regional_budget;
	treasury["collected_total"] = ws_.treasury_collected_total;
	treasury["spent_total"] = ws_.treasury_spent_total;
	out["national_treasury"] = treasury;
	// R1c: estado da flag `firms_own_cash` (ligada e motivo da config inválida).
	Dictionary firms;
	firms["enabled"] = ws_.firms_own_cash;
	if (!ws_.firms_config_error.empty()) {
		firms["config_error"] = String(ws_.firms_config_error.c_str());
	}
	out["firms_own_cash"] = firms;
	// Usinas privadas: só publica a chave quando a flag/erro existe. No OFF
	// default o dicionário continua byte-idêntico ao anterior.
	if (ws_.private_plants || !ws_.private_plants_config_error.empty()) {
		Dictionary private_plants;
		private_plants["enabled"] = ws_.private_plants;
		if (!ws_.private_plants_config_error.empty()) {
			private_plants["config_error"] =
				String(ws_.private_plants_config_error.c_str());
		}
		out["private_plants"] = private_plants;
	}
	// R2a: bloco `banks` (flags, parâmetros e diagnóstico do seed).
	Dictionary banks;
	banks["enabled"] = ws_.banks_rework.enabled;
	banks["capital"] = ws_.banks_rework.capital;
	banks["deposits"] = ws_.banks_rework.deposits;
	banks["resolution"] = ws_.banks_rework.resolution;
	banks["seed_source"] =
		String(ws_.banks_rework.seed_source.c_str());
	if (!ws_.banks_rework.config_error.empty()) {
		banks["config_error"] =
			String(ws_.banks_rework.config_error.c_str());
	}
	Dictionary dividend;
	dividend["target_ratio"] = ws_.banks_rework.dividend_target_ratio;
	dividend["cash_floor_ratio"] =
		ws_.banks_rework.dividend_cash_floor_ratio;
	banks["dividend"] = dividend;
	Dictionary seed;
	seed["enabled"] = ws_.banks_rework.seed_enabled;
	seed["floor_days_treasury"] =
		ws_.banks_rework.seed_floor_days_treasury;
	seed["public_month_frac"] = ws_.banks_rework.seed_public_month_frac;
	seed["public_min_ticket_frac"] =
		ws_.banks_rework.seed_public_min_ticket_frac;
	banks["seed"] = seed;
	Dictionary alloc;
	alloc["min_capital_ratio"] = ws_.banks_rework.alloc_min_capital_ratio;
	alloc["pendulum_month"] = ws_.banks_rework.alloc_pendulum_month;
	Dictionary weights;
	weights["rel"] = ws_.banks_rework.alloc_w_rel;
	weights["sol"] = ws_.banks_rework.alloc_w_sol;
	weights["pend"] = ws_.banks_rework.alloc_w_pend;
	alloc["weights"] = weights;
	banks["deposits_alloc"] = alloc;
	Dictionary liquidity;
	liquidity["min_reserve_ratio"] =
		ws_.banks_rework.liquidity_min_reserve_ratio;
	liquidity["protected_food_months"] =
		ws_.banks_rework.protected_food_months;
	banks["liquidity"] = liquidity;
	out["banks"] = banks;
	// R3 (rework.external): flags do setor externo. `probe_effective` e o
	// estado real da sonda (`--r3-diag` pode liga-la fora do JSON).
	Dictionary external;
	external["probe"] = ws_.external_rework.probe;
	external["probe_effective"] = ws_.r3.enabled;
	external["national_layer"] = ws_.external_rework.national_layer;
	external["freight_owner"] = ws_.external_rework.freight_owner;
	external["transport_cash_return_daily_frac"] =
		ws_.external_rework.transport_cash_return_daily_frac;
	external["world_trade"] = ws_.external_rework.world_trade;
	external["services_grant"] = ws_.external_rework.services_grant;
	external["grant_share_cap"] = ws_.external_rework.grant_share_cap;
	external["position_cap_multiple"] =
		ws_.external_rework.position_cap_multiple;
	external["grant_sunset"] = ws_.external_rework.grant_sunset;
	external["bop"] = ws_.external_rework.bop;
	external["port_budget"] = ws_.external_rework.port_budget;
	external["b2b_v1"] = ws_.external_rework.b2b_v1;
	out["external"] = external;
	// R4a0 (rework.prices): flags e defaults declarados (todos OFF por
	// padrao). `config_note` so aparece quando a combinacao foi rejeitada.
	Dictionary prices;
	prices["floor_cost"] = ws_.prices_rework.floor_cost;
	prices["arbitrage"] = ws_.prices_rework.arbitrage;
	prices["arb_sell"] = ws_.prices_rework.arb_sell;
	prices["arb_food"] = ws_.prices_rework.arb_food;
	prices["arb_min_spread"] = ws_.prices_rework.arb_min_spread;
	prices["arb_cover_days"] = ws_.prices_rework.arb_cover_days;
	prices["arb_min_cover_days"] = ws_.prices_rework.arb_min_cover_days;
	prices["bubble_multiple"] = ws_.prices_rework.bubble_multiple;
	if (!ws_.prices_rework.config_note.empty()) {
		prices["config_note"] =
			String(ws_.prices_rework.config_note.c_str());
	}
	out["prices"] = prices;
	// R6a (rework.basket_split): estado efetivo da reparticao da cesta.
	out["basket_split"] = ws_.basket_split;
	// R6b (rework.services_demand): estado efetivo dos servicos por demanda.
	out["services_demand"] = ws_.services_demand;
	// ESCALA leva 4 (rework.day0_realistic): estado efetivo do seed do dia 0.
	out["day0_realistic"] = ws_.day0_realistic;
	// ESCALA §17.13/B1: estado efetivo do seed dos portos reais.
	out["ports_day0"] = ws_.ports_day0;
	// D-MEM-03: estado efetivo da cauda agregada.
	out["service_tail_aggregate"] = ws_.service_tail_aggregate;
	out["day0_goods"] = ws_.day0_goods;
	out["day0_goods_seeded"] = ws_.day0_goods_seeded;
	// H5: estado efetivo da ancora da comida (configuracao de mundo novo).
	Dictionary food_anchor;
	food_anchor["enabled"] = ws_.food_price_anchor;
	food_anchor["factor"] = ws_.food_price_anchor_factor;
	food_anchor["k_min"] = ws_.food_price_anchor_k_min;
	food_anchor["applied"] = ws_.food_price_anchor_applied;
	out["food_price_anchor"] = food_anchor;
	// ESCALA §13.10/§13.11: estado efetivo da re-ancora da cesta.
	out["basket_reanchor"] = ws_.basket_reanchor;
	if (!ws_.day0_config_note.empty()) {
		out["day0_config_note"] = String(ws_.day0_config_note.c_str());
	}
	// R6c (rework.informality_endogenous): estado efetivo + curva declarada.
	out["informality_endogenous"] = ws_.informality_endogenous;
	out["informality_hazard_delay"] = ws_.informality_hazard_delay;
	out["informality_hazard_slope"] = ws_.informality_hazard_slope;
	out["informality_hazard_max"] = ws_.informality_hazard_max;
	out["informality_ramp_months"] = ws_.informality_ramp_months;
	out["informality_formalization_demand"] =
		ws_.informality_formalization_demand;
	// R6d (rework.underemployment): estado efetivo da flag do subemprego.
	out["underemployment"] = ws_.underemployment;
	// FB b1 (rework.investment_endogenous): estado efetivo + escopo declarado.
	// O bloco "investment_endogenous_scope" evita ler o "false" da industria
	// (b2) como se o investimento de servico estivesse desligado.
	out["investment_endogenous"] = ws_.investment_endogenous;
	out["investment_endogenous_industry"] =
		ws_.investment_endogenous_industry;
	// §2.1/§2.2/§2.3 (R6): estado efetivo das flags declaradas.
	out["plant_maintenance"] = ws_.plant_maintenance;
	out["maintenance_efficiency"] = ws_.maintenance_efficiency;
	out["demolition_scrap"] = ws_.demolition_scrap;
	out["infra_production"] = ws_.infra_production;
	out["infra_freight"] = ws_.infra_freight;
	// R7.3 etapa 1 (rework.housing_credit): estado efetivo e motivo da config
	// recusada (ausente quando a flag foi aceita ou esta OFF sem erro).
	Dictionary housing_credit;
	housing_credit["enabled"] = ws_.housing_credit;
	if (!ws_.housing_credit_config_error.empty()) {
		housing_credit["config_error"] =
			String(ws_.housing_credit_config_error.c_str());
	}
	out["housing_credit"] = housing_credit;
	// R7.4 (rework.housing_supply): estado efetivo e motivo da config recusada.
	// OFF sem erro nao cria chave alguma (mundo/status byte a bit).
	if (ws_.housing_supply || !ws_.housing_supply_config_error.empty()) {
		Dictionary housing_supply;
		housing_supply["enabled"] = ws_.housing_supply;
		if (!ws_.housing_supply_config_error.empty()) {
			housing_supply["config_error"] =
				String(ws_.housing_supply_config_error.c_str());
		}
		out["housing_supply"] = housing_supply;
	}
	// R8.0 (rework.fleet_diag): so aparece com a flag ON (OFF sem chave nova).
	if (ws_.fleet_diag) {
		out["fleet_diag"] = true;
	}
	// R8.1 (rework.fleet_entities): so aparece com a flag ON (OFF sem chave).
	if (ws_.fleet_entities) {
		out["fleet_entities"] = true;
	}
	// R8.2 etapa 1 (rework.fleet_freight): so aparece com a flag ON/erro
	// (OFF sem erro nao cria chave nenhuma).
	if (ws_.fleet_freight || !ws_.fleet_freight_config_error.empty()) {
		Dictionary fleet_freight;
		fleet_freight["enabled"] = ws_.fleet_freight;
		if (!ws_.fleet_freight_config_error.empty()) {
			fleet_freight["config_error"] =
				String(ws_.fleet_freight_config_error.c_str());
		}
		out["fleet_freight"] = fleet_freight;
	}
	// R8.3 etapa 1 (rework.fleet_acquisition): so aparece com a flag ON/erro
	// (OFF sem erro nao cria chave nenhuma).
	if (ws_.fleet_acquisition
			|| !ws_.fleet_acquisition_config_error.empty()) {
		Dictionary fleet_acquisition;
		fleet_acquisition["enabled"] = ws_.fleet_acquisition;
		if (!ws_.fleet_acquisition_config_error.empty()) {
			fleet_acquisition["config_error"] =
				String(ws_.fleet_acquisition_config_error.c_str());
		}
		out["fleet_acquisition"] = fleet_acquisition;
	}
	// R8.5 etapa 1 (rework.fleet_replacement_signal): so aparece com a flag
	// ON/erro (OFF sem erro nao cria chave nenhuma).
	if (ws_.fleet_replacement_signal
			|| !ws_.fleet_replacement_signal_config_error.empty()) {
		Dictionary fleet_replacement_signal;
		fleet_replacement_signal["enabled"] =
			ws_.fleet_replacement_signal;
		if (!ws_.fleet_replacement_signal_config_error.empty()) {
			fleet_replacement_signal["config_error"] =
				String(ws_.fleet_replacement_signal_config_error.c_str());
		}
		out["fleet_replacement_signal"] = fleet_replacement_signal;
	}
	// R8.6 (rework.vehicle_seed): so aparece com a flag ON/erro (OFF sem erro
	// nao cria chave nova no status/save).
	if (ws_.vehicle_seed || !ws_.vehicle_seed_config_error.empty()) {
		Dictionary vehicle_seed;
		vehicle_seed["enabled"] = ws_.vehicle_seed;
		if (!ws_.vehicle_seed_config_error.empty()) {
			vehicle_seed["config_error"] =
				String(ws_.vehicle_seed_config_error.c_str());
		}
		out["vehicle_seed"] = vehicle_seed;
	}
	// R8.7 (rework.vehicle_inputs): so aparece com a flag ON/erro (OFF sem
	// erro nao cria chave nova no status/save).
	if (ws_.vehicle_inputs || !ws_.vehicle_inputs_config_error.empty()) {
		Dictionary vehicle_inputs;
		vehicle_inputs["enabled"] = ws_.vehicle_inputs;
		if (!ws_.vehicle_inputs_config_error.empty()) {
			vehicle_inputs["config_error"] =
				String(ws_.vehicle_inputs_config_error.c_str());
		}
		out["vehicle_inputs"] = vehicle_inputs;
	}
	// R8.7 (rework.vehicle_pop_demand): so aparece com a flag ON (OFF sem
	// chave nova).
	if (ws_.vehicle_pop_demand) {
		Dictionary vehicle_pop_demand;
		vehicle_pop_demand["enabled"] = ws_.vehicle_pop_demand;
		out["vehicle_pop_demand"] = vehicle_pop_demand;
	}
	// R5 (rework.people): flags de pessoas + os parametros declarados. O bloco
	// sai sempre (mesmo sem definitions) para o status/harness poderem declarar
	// o estado efetivo; `config_note` so' aparece quando houve rejeicao.
	Dictionary people;
	people["cohorts"] = ws_.people_rework.cohorts;
	people["maslow"] = ws_.people_rework.maslow;
	people["tfr"] = ws_.people_rework.tfr;
	people["employment"] = ws_.people_rework.employment;
	people["education"] = ws_.people_rework.education;
	people["education_floor_off"] = ws_.people_rework.education_floor_off;
	people["education_parametric_mix"] =
		ws_.people_rework.education_parametric_mix;
	people["migration"] = ws_.people_rework.migration;
	people["cushion_months"] = ws_.people_rework.cushion_months;
	people["study_premium_threshold"] =
		ws_.people_rework.study_premium_threshold;
	people["education_seed"] =
		String(ws_.people_rework.education_seed.c_str());
	if (ws_.people_rework.maslow_elasticity_valid) {
		people["maslow_elasticity"] = Array{
			ws_.people_rework.maslow_elasticity[0],
			ws_.people_rework.maslow_elasticity[1],
			ws_.people_rework.maslow_elasticity[2]};
	} else {
		people["maslow_elasticity"] = Array();
	}
	if (ws_.people_rework.maslow_income_exponent_valid) {
		people["maslow_income_exponent"] = Array{
			ws_.people_rework.maslow_income_exponent[0],
			ws_.people_rework.maslow_income_exponent[1],
			ws_.people_rework.maslow_income_exponent[2]};
	} else {
		people["maslow_income_exponent"] = Array();
	}
	Dictionary tfr_exponents;
	tfr_exponents["income"] = ws_.people_rework.tfr_exponents_valid
		? Variant(ws_.people_rework.tfr_exponent_income) : Variant();
	tfr_exponents["education"] = ws_.people_rework.tfr_exponents_valid
		? Variant(ws_.people_rework.tfr_exponent_education) : Variant();
	tfr_exponents["urban"] = ws_.people_rework.tfr_exponents_valid
		? Variant(ws_.people_rework.tfr_exponent_urban) : Variant();
	people["tfr_exponents"] = tfr_exponents;
	people["match_rate_month"] = ws_.people_rework.employment_rates_valid
		? Variant(ws_.people_rework.match_rate_month) : Variant();
	people["separation_rate_month"] =
		ws_.people_rework.employment_rates_valid
		? Variant(ws_.people_rework.separation_rate_month) : Variant();
	if (!ws_.people_rework.config_note.empty()) {
		people["config_note"] =
			String(ws_.people_rework.config_note.c_str());
	}
	out["people"] = people;
	return out;
}

void EconomySim::set_bootstrap_industry(const Dictionary& values) {	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	BootstrapIndustry cfg;
	cfg.loaded = true;
	cfg.enabled = bool(values.get("enabled", false));
	cfg.budget_share = std::clamp(
		double(values.get("budget_share", cfg.budget_share)), 0.0, 1.0);
	cfg.seed_fraction = std::max(0.0,
		double(values.get("seed_fraction", cfg.seed_fraction)));
	cfg.capacity_min = std::max(0.0,
		double(values.get("capacity_min", cfg.capacity_min)));
	cfg.capacity_max = std::max(cfg.capacity_min,
		double(values.get("capacity_max", cfg.capacity_max)));
	cfg.max_cities_per_nation = std::max(1,
		int(values.get("max_cities_per_nation",
			cfg.max_cities_per_nation)));
	const Array score_inputs = values.get("score_inputs", Array());
	for (int index = 0; index < score_inputs.size(); ++index) {
		cfg.score_inputs.push_back(
			std::string(String(score_inputs[index]).utf8().get_data()));
	}
	const Array goods = values.get("goods", Array());
	for (int index = 0; index < goods.size(); ++index) {
		const Dictionary entry = goods[index];
		BootstrapGood good;
		good.id = std::string(String(entry.get("id", "")).utf8().get_data());
		if (good.id.empty()) {
			continue;
		}
		good.source =
			std::string(String(entry.get("source", "")).utf8().get_data());
		good.params_source = std::string(
			String(entry.get("params_source", "")).utf8().get_data());
		// G3 (D-G3-1): fração por bem (0 = herda o `seed_fraction` global).
		good.seed_fraction = std::max(0.0,
			double(entry.get("seed_fraction", 0.0)));
		// G3 (correção 2): teto proporcional por cidade em t/dia por 100 mil
		// habitantes simulados (0/ausente = teto fixo `capacity_max` do G2).
		good.max_plant_capacity_per_100k = std::max(0.0,
			double(entry.get("max_plant_capacity_per_100k", 0.0)));
		// G3 (L2): insumo do lote dimensionado pelos planos do bem-fonte.
		good.capacity_from = std::string(
			String(entry.get("capacity_from", "")).utf8().get_data());
		// G3 (L2, correção 2): `funding: "none"` marca entrada NOVA que é
		// ativo herdado do dia 0 — não consome orçamento municipal. Ausente
		// (ou qualquer outro valor) mantém o caminho G2 bit a bit.
		good.funded = String(entry.get("funding", "budget")) != "none";
		const Dictionary producers = entry.get("producers", Dictionary());
		for (const Variant& key : producers.keys()) {
			BootstrapProducer producer;
			producer.nation = std::string(String(key).utf8().get_data());
			producer.share = std::max(0.0, double(producers.get(key, 0.0)));
			if (producer.share > 0.0) {
				good.producers.push_back(producer);
			}
		}
		cfg.goods.push_back(good);
	}
	ws_.bootstrap = cfg;
	ws_.bootstrap_rows.clear();
	ws_.bootstrap_shortfall = 0.0;
	ws_.bootstrap_unseeded_share = 0.0;
	ws_.bootstrap_plants = 0;
	status_invalidate();
}

void EconomySim::set_goods_production(const Dictionary& values) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	GoodsProductionData data;
	const Dictionary goods = values.get("goods", Dictionary());
	for (const Variant& key : goods.keys()) {
		const Dictionary entry = goods.get(key, Dictionary());
		GoodsProductionCategory category;
		category.id = std::string(String(key).utf8().get_data());
		category.world_value_usd = std::max(0.0,
			double(entry.get("world_value_usd", 0.0)));
		category.isic_class =
			std::string(String(entry.get("class", "")).utf8().get_data());
		const Dictionary nations = entry.get("nations", Dictionary());
		for (const Variant& nation_key : nations.keys()) {
			const Dictionary nation = nations.get(nation_key, Dictionary());
			const double share = double(nation.get("share", 0.0));
			if (!std::isfinite(share) || share <= 0.0) {
				continue;
			}
			const std::string nation_id =
				std::string(String(nation_key).utf8().get_data());
			category.nations.push_back({nation_id, share});
			// §17.2.4: share da classe no VA da manufatura (G1). E' a
			// unica medida de classe carregada; o seed a declara como
			// proxy do emprego MFG/ISIC ao publicar `cap_16`.
			const double class_share =
				double(nation.get("class_share_of_manufacturing", 0.0));
			if (std::isfinite(class_share) && class_share > 0.0) {
				category.class_share_of_manufacturing[nation_id] =
					std::min(1.0, class_share);
			}
		}
		if (category.id.empty() || category.nations.empty()) {
			continue;
		}
		data.index[category.id] = data.categories.size();
		data.categories.push_back(std::move(category));
	}
	data.loaded = !data.categories.empty();
	ws_.goods_production = std::move(data);
	status_invalidate();
}

// ESCALA §17.4.1 (G5) — DADO ICP 2021 DO SPLIT COICOP DO `B_n`
// (`goods_consumption_shares.json` -> `nations.<tag>.shares.<produto>`).
// Definicao estatica de boot: nao entra no save e so' e' lida no caminho ON.
// A share e' normalizada para 1; produto desconhecido no catalogo e' ignorado
// (se o arquivo nao casar com o mundo, a nacao fica ausente e o consumo cai no
// caminho existente, declarado).
void EconomySim::set_goods_consumption_shares(const Dictionary& values) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	const Dictionary nations = values.get("nations", Dictionary());
	if (nations.is_empty() || ws_.products <= 0) {
		return;
	}
	std::map<std::string, std::vector<double>> parsed;
	for (const Variant& key : nations.keys()) {
		const String tag = String(key);
		if (tag.is_empty()) {
			continue;
		}
		const Variant entry = nations.get(key, Variant());
		if (entry.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary d = entry;
		const Dictionary shares = d.get("shares", Dictionary());
		if (shares.is_empty()) {
			continue;
		}
		std::vector<double> vec(static_cast<std::size_t>(ws_.products), 0.0);
		double sum = 0.0;
		for (const Variant& product_key : shares.keys()) {
			const String product = String(product_key);
			int index = -1;
			for (int p = 0; p < ws_.products; ++p) {
				if (ws_.product_names[static_cast<std::size_t>(p)]
						== std::string(product.utf8().get_data())) {
					index = p;
					break;
				}
			}
			if (index < 0) {
				continue;
			}
			const double value = std::max(0.0,
				double(shares.get(product_key, 0.0)));
			if (!std::isfinite(value) || value <= 0.0) {
				continue;
			}
			vec[static_cast<std::size_t>(index)] += value;
			sum += value;
		}
		if (!(sum > 0.0)) {
			continue;
		}
		if (!goods_demand::normalize_shares(vec.data(), vec.size())) {
			continue;
		}
		parsed[std::string(tag.utf8().get_data())] = std::move(vec);
	}
	if (parsed.empty()) {
		return;
	}
	ws_.goods_consumption_shares = std::move(parsed);
	ws_.goods_consumption_loaded = true;
	status_invalidate();
}

void EconomySim::set_needs(const Dictionary& needs) {
	const std::lock_guard<std::recursive_mutex> lock(mutex_);
	// Cesta alimentar a partir do nÃ­vel bÃ¡sico de needs.json. SÃ³ a categoria
	// `food` tem Ã¢ncora fÃ­sica no nÃºcleo hoje (kNeedPerCapita); as demais
	// categorias ficam para F3.
	const Dictionary levels = needs.get("levels", Dictionary());
	const Dictionary basic = levels.get("basic", Dictionary());
	const Dictionary categories = basic.get("categories", Dictionary());
	const Dictionary food = categories.get("food", Dictionary());
	const Array substitutes = food.get("substitutes", Array());
	if (substitutes.is_empty()) {
		return;  // mantÃ©m a cesta validada (5 culturas)
	}
	const Dictionary equivalence = needs.get("equivalence", Dictionary());
	const Dictionary calories = equivalence.get("calories", Dictionary());
	std::vector<int> products;
	std::vector<double> factors;
	for (int index = 0; index < substitutes.size()
			&& static_cast<int>(products.size()) < kMaxFoodProducts; ++index) {
		const String id = String(substitutes[index]);
		const int product = product_index(id);
		if (product < 0) {
			continue;
		}
		double factor = 1.0;
		if (calories.has(id)) {
			factor = static_cast<double>(calories[id]);
		}
		factor = std::clamp(factor, 0.05, 4.0);
		// MantÃ©m a ordem data-driven, mas garante os 5 grÃ£os validados no
		// inÃ­cio quando estÃ£o entre os substitutos (a ordem de consumo importa
		// sob orÃ§amento apertado: os mais baratos/legados primeiro).
		products.push_back(product);
		factors.push_back(factor);
	}
	if (products.size() < 2) {
		return;
	}
	// Ordem de consumo: os 5 grÃ£os/raÃ­zes validados primeiro (a ordem importa
	// sob orÃ§amento apertado e no fallback "sem estoque"); os processados
	// (bread/meat/canned_food/bagged_rice) entram depois.
	static const char* const kLegacyFood[] = {
		"wheat", "rice", "maize", "potato", "soy"};
	std::vector<int> ordered_products;
	std::vector<double> ordered_factors;
	for (const char* legacy : kLegacyFood) {
		const int index = product_index(String(legacy));
		for (std::size_t slot = 0; slot < products.size(); ++slot) {
			if (products[slot] == index) {
				ordered_products.push_back(products[slot]);
				ordered_factors.push_back(factors[slot]);
				break;
			}
		}
	}
	for (std::size_t slot = 0; slot < products.size(); ++slot) {
		bool duplicate = false;
		for (const int existing : ordered_products) {
			if (existing == products[slot]) {
				duplicate = true;
				break;
			}
		}
		if (!duplicate) {
			ordered_products.push_back(products[slot]);
			ordered_factors.push_back(factors[slot]);
		}
	}
	ws_.food_products = std::move(ordered_products);
	ws_.food_factors = std::move(ordered_factors);

	// F3: nÃ­veis completos (basic/life/luxury). A cesta alimentar acima Ã© o
	// contrato validado e continua com o laÃ§o prÃ³prio no tick; aqui entram os
	// nÃ­veis e as categorias nÃ£o alimentares, com a ordem dos substitutos
	// preservada (do melhor ao Ãºltimo caso).
	ws_.needs_levels.clear();
	ws_.needs_food_level = -1;
	ws_.needs_loaded = false;
	ws_.government_products.clear();
	ws_.government_per_capita_day.clear();
	const Dictionary levels_dict = needs.get("levels", Dictionary());
	const Array level_names = levels_dict.keys();
	struct ParsedLevel {
		int priority = 1;
		String name;
		Dictionary data;
	};
	std::vector<ParsedLevel> parsed_levels;
	parsed_levels.reserve(static_cast<std::size_t>(level_names.size()));
	for (int index = 0; index < level_names.size(); ++index) {
		const String name = String(level_names[index]);
		const Dictionary data = levels_dict.get(name, Dictionary());
		if (data.is_empty()) {
			continue;
		}
		ParsedLevel entry;
		entry.priority = int(data.get("priority", index + 1));
		entry.name = name;
		entry.data = data;
		parsed_levels.push_back(std::move(entry));
	}
	std::stable_sort(parsed_levels.begin(), parsed_levels.end(),
		[](const ParsedLevel& left, const ParsedLevel& right) {
			return left.priority < right.priority;
		});
	for (const ParsedLevel& parsed : parsed_levels) {
		if (static_cast<int>(ws_.needs_levels.size()) >= kMaxNeedsLevels) {
			break;
		}
		NeedsLevel level;
		level.id = std::string(parsed.name.utf8().get_data());
		level.priority = parsed.priority;
		level.weight = std::clamp(
			static_cast<double>(parsed.data.get("satisfaction_weight", 0.0)), 0.0, 1.0);
		const int level_index = static_cast<int>(ws_.needs_levels.size());
		const Dictionary categories = parsed.data.get("categories", Dictionary());
		const Array category_names = categories.keys();
		for (int ci = 0; ci < category_names.size(); ++ci) {
			const String category_name = String(category_names[ci]);
			const Dictionary category_data = categories.get(category_name, Dictionary());
			const Array substitutes = category_data.get("substitutes", Array());
			if (substitutes.is_empty()) {
				continue;
			}
			NeedsCategory category;
			category.id = std::string(category_name.utf8().get_data());
			category.per_capita_day = std::max(0.0,
				static_cast<double>(category_data.get("per_capita_t_month", 0.0)))
				/ 30.0;
			// Cada categoria declara a tabela de equivalÃªncia que usa
			// (ex.: basic/food â†’ equivalence.calories).
			const String eq_key = String(category_data.get("equivalence_key", ""));
			Dictionary eq_table;
			if (!eq_key.is_empty()) {
				eq_table = equivalence.get(eq_key, Dictionary());
			}
			for (int si = 0; si < substitutes.size(); ++si) {
				const String id = String(substitutes[si]);
				const int product = product_index(id);
				if (product < 0) {
					continue;
				}
				double factor = 1.0;
				if (eq_table.has(id)) {
					factor = static_cast<double>(eq_table[id]);
				}
				factor = std::clamp(factor, 0.05, 8.0);
				category.substitutes.push_back(product);
				category.equivalence.push_back(factor);
			}
			if (category.substitutes.empty()) {
				continue;
			}
			if (category_name == String("food") && ws_.needs_food_level < 0) {
				ws_.needs_food_level = level_index;
			}
			level.categories.push_back(std::move(category));
		}
		if (level.categories.empty()) {
			continue;
		}
		ws_.needs_levels.push_back(std::move(level));
	}
	if (ws_.needs_levels.empty()) {
		++status_static_version_;
		status_invalidate();
		return;
	}
	ws_.needs_loaded = true;
	const double replacement_per_year = std::clamp(
		static_cast<double>(needs.get("durable_replacement_per_year", 0.1)), 0.0, 0.99);
	ws_.durable_decay = replacement_per_year > 0.0
		? 1.0 - std::pow(1.0 - replacement_per_year, 1.0 / 365.0) : 0.0;
	// Consumo institucional (decisÃ£o Â§12.10): o Estado compra paper/computer.
	// O dado de needs.json lista os BENS (`institutional.government`); a
	// quantidade nÃ£o existe na spec, entÃ£o usa-se uma fraÃ§Ã£o ESTIMADA da Ã¢ncora
	// alimentar (kNeedPerCapita), declarada na tabela abaixo e registrada em
	// GAME_STATE/perf como estimativa â€” nunca como mediÃ§Ã£o. Se um needs.json
	// futuro trouxer `institutional_per_capita_t_month.government.<bem>`, ele
	// vence a estimativa.
	const Dictionary institutional = needs.get("institutional", Dictionary());
	const Array government = institutional.get("government", Array());
	const Dictionary quantities_root =
		needs.get("institutional_per_capita_t_month", Dictionary());
	const Dictionary quantities = quantities_root.get("government", Dictionary());
	static const struct {
		const char* id;
		double anchor_share;  // fraÃ§Ã£o de kNeedPerCapita por dia
	} kEstimatedGovernmentNeeds[] = {
		{"paper", 0.005},
		{"computer", 0.0001},
	};
	for (int index = 0; index < government.size(); ++index) {
		const String id = String(government[index]);
		const int product = product_index(id);
		if (product < 0) {
			continue;
		}
		double per_day = 0.0;
		if (quantities.has(id)) {
			per_day = std::max(0.0, static_cast<double>(quantities[id])) / 30.0;
		} else {
			for (const auto& estimate : kEstimatedGovernmentNeeds) {
				if (id == String(estimate.id)) {
					per_day = kNeedPerCapita * estimate.anchor_share;
					break;
				}
			}
		}
		if (per_day <= 0.0) {
			continue;
		}
		ws_.government_products.push_back(product);
		ws_.government_per_capita_day.push_back(per_day);
	}
	// Necessidades carregadas depois do mundo: o estado por cidade acompanha.
	for (City& city : ws_.cities) {
		init_pop_needs(city.pop);
	}
	++status_static_version_;
	status_invalidate();
}

} // namespace godot
