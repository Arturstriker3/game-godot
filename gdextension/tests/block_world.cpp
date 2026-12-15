// Implementacao da fixture "mundo de bloco" (ver block_world.h).
#include "block_world.h"

#include "sim/bank.h"
#include "sim/blocks/power/power.h"
#include "sim/central_bank.h"
#include "sim/crisis.h"
#include "sim/efficiency.h"
#include "sim/save_definitions.h"
#include "sim/save_value.h"
#include "sim/sim_constants.h"
#include "sim/storage.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ogs::test {
namespace {

const save::Value kEmpty;

const save::Value& field(const save::Value& value, const char* key) {
	return value.get(key, kEmpty);
}

std::string text(const save::Value& value, const char* key,
		const std::string& fallback = std::string()) {
	const save::Value& item = field(value, key);
	return item.get_type() == save::Value::NIL
		? fallback : std::string(static_cast<std::string>(item));
}

double number(const save::Value& value, const char* key, double fallback = 0.0) {
	const save::Value& item = field(value, key);
	return item.get_type() == save::Value::NIL ? fallback : double(item);
}

// B5d: folha MONETARIA da fixture. A UNIDADE e' declarada pela propria
// fixture (`"money_ticks": true`): nesse modo o save v48 manda e um valor INT
// e' lido como TICK por `from_ticks` (sem passar por `double`). Sem a chave a
// fixture antiga continua em UNIDADES (INT e FLOAT iguais ao `number`), para
// nao reinterpretar os milhares de valores ja' congelados dos outros blocos.
bool g_money_in_ticks = false;

double money_value(const save::Value& item, double fallback) {
	switch (item.get_type()) {
	case save::Value::NIL:
		return fallback;
	case save::Value::INT:
		if (g_money_in_ticks) {
			return ogs::port_to_double(ogs::Money::from_ticks(
				static_cast<std::int64_t>(static_cast<long long>(item))));
		}
		return double(item);
	default:
		return double(item);
	}
}

double money_units(const save::Value& value, const char* key,
		double fallback = 0.0) {
	return money_value(field(value, key), fallback);
}

bool flag(const save::Value& value, const char* key, bool fallback = false) {
	const save::Value& item = field(value, key);
	return item.get_type() == save::Value::NIL ? fallback : bool(item);
}

// Ponto do mapa declarado como [x, y]; ausente mantem o default do struct.
MapPoint point(const save::Value& value, const char* key) {
	const save::Value& item = field(value, key);
	MapPoint point{0.0, 0.0};
	if (item.get_type() == save::Value::ARRAY && item.size() >= 2) {
		point.x = double(item[0]);
		point.y = double(item[1]);
	}
	return point;
}

} // namespace

std::string block_fixture_path(const std::string& name) {
	const std::string base = std::string(OPENGS_SOURCE_DIR)
		+ "/tests/fixtures/blocks/";
	return name.size() >= 5 && name.compare(name.size() - 5, 5, ".json") == 0
		? base + name : base + name + ".json";
}

int BlockWorld::product(const std::string& id) const {
	const auto found = ws.product_lookup.find(id);
	return found == ws.product_lookup.end() ? -1 : found->second;
}

int BlockWorld::recipe(const std::string& id) const {
	const auto found = ws.recipe_lookup.find(id);
	return found == ws.recipe_lookup.end() ? -1 : found->second;
}

std::size_t BlockWorld::city_index(const std::string& id) const {
	const auto found = ws.city_lookup.find(id);
	if (found == ws.city_lookup.end()) {
		throw std::runtime_error("block_world: cidade ausente: " + id);
	}
	return static_cast<std::size_t>(found->second);
}

const City& BlockWorld::city(const std::string& id) const {
	return ws.cities[city_index(id)];
}

City& BlockWorld::city(const std::string& id) {
	return ws.cities[city_index(id)];
}

Building* BlockWorld::building(const std::string& id) {
	for (Building& item : ws.buildings) {
		if (item.id == id) {
			return &item;
		}
	}
	return nullptr;
}

const Building* BlockWorld::building(const std::string& id) const {
	for (const Building& item : ws.buildings) {
		if (item.id == id) {
			return &item;
		}
	}
	return nullptr;
}

BlockWorld::BlockWorld(const std::string& fixture) {
	save::Value root;
	std::string error;
	const std::string path = block_fixture_path(fixture);
	if (!save::parse_json_file(path, root, error)) {
		throw std::runtime_error("block_world: " + error + " (" + path + ")");
	}
	// B5d: unidade das folhas monetarias declarada pela fixture. Sem a chave,
	// INT continua em UNIDADES (as fixtures dos outros blocos nao mudam).
	g_money_in_ticks = flag(root, "money_ticks");

	// Mundo ATIVO e em modo mundo. O dia 0 e' o inicial; a fixture pode abrir
	// noutro dia (ex.: dentro de uma janela de safra) e o teste chama
	// `prologue()` quando a fase depende do preco de abertura.
	ws.active = true;
	ws.world_mode = true;
	ws.day = static_cast<int>(number(root, "day", 0.0));
	ws.bank_credit_enabled = true;

	// 1. Produtos pelo parser do snapshot real (mesmo caminho do save).
	save::Value products_block = save::Value::make_object();
	products_block["products"] = field(root, "products");
	save::definitions_from(ws, products_block);

	// 2. Receitas: o fixture legivel declara bens por NOME; o parser do save
	// usa INDICE (como o snapshot real). Converte antes de entregar.
	save::Value recipes = field(root, "recipes");
	for (int index = 0; index < recipes.size(); ++index) {
		save::Value& entry = recipes[index];
		if (entry.get_type() != save::Value::DICTIONARY) {
			continue;
		}
		const std::string id = text(entry, "id");
		if (entry.has("output")) {
			const int output_index = product(text(entry, "output"));
			if (output_index < 0) {
				throw std::runtime_error("block_world: bem de saida '"
					+ id + "' ausente no catalogo da fixture");
			}
			entry["output"] = save::Value(output_index);
		}
		for (const char* list : { "inputs", "byproducts" }) {
			save::Value& items = entry[list];
			for (int slot = 0; slot < items.size(); ++slot) {
				save::Value& item = items[slot];
				if (item.get_type() != save::Value::DICTIONARY) {
					continue;
				}
				const int product_index = product(text(item, "product"));
				if (product_index < 0) {
					throw std::runtime_error("block_world: bem da receita '"
						+ id + "' ausente no catalogo da fixture");
				}
				item["product"] = save::Value(product_index);
			}
		}
	}
	save::Value recipes_block = save::Value::make_object();
	recipes_block["recipes"] = recipes;
	save::definitions_from(ws, recipes_block);

	// 3. Cesta alimentar opcional (lista de NOMES). Sem ela, todo bem e'
	// tratado pelo caminho de bens (trade_goods), como no fixture de mercado.
	const save::Value foods = field(root, "food_products");
	if (foods.get_type() == save::Value::ARRAY) {
		ws.food_products.clear();
		ws.food_factors.clear();
		for (int index = 0; index < foods.size(); ++index) {
			const int product_index = product(
				static_cast<std::string>(save::String(foods[index])));
			if (product_index >= 0) {
				ws.food_products.push_back(product_index);
				ws.food_factors.push_back(1.0);
			}
		}
	}

	// 3b. Necessidades (Maslow) declaradas (opcional, F7.2 / B2). O bloco
	// `consumption.needs` entra pela MESMA porta do save (`definitions_from`):
	// no fixture os substitutos sao NOME do bem; o parser do save usa INDICE,
	// entao a conversao acontece aqui, como nas receitas. Sem a chave,
	// `needs_loaded` fica false e nenhuma fixture anterior muda.
	const save::Value& consumption = field(root, "consumption");
	if (consumption.get_type() == save::Value::DICTIONARY) {
		const save::Value& needs = field(consumption, "needs");
		if (needs.get_type() == save::Value::DICTIONARY) {
			save::Value block = save::Value::make_object();
			save::Value need_block = save::Value::make_object();
			need_block["loaded"] = save::Value(true);
			need_block["food_level"] = save::Value(static_cast<int>(
				number(needs, "food_level", 0.0)));
			need_block["durable_decay"] = save::Value(number(needs,
				"durable_decay", 0.0));
			save::Value levels = save::Value::make_array();
			const save::Value& level_rows = field(needs, "levels");
			for (int index = 0; index < level_rows.size(); ++index) {
				const save::Value& row = level_rows[index];
				save::Value level = save::Value::make_object();
				level["id"] = save::Value(text(row, "id"));
				level["priority"] = save::Value(static_cast<int>(
					number(row, "priority", 1.0)));
				level["weight"] = save::Value(number(row, "weight", 1.0));
				save::Value categories = save::Value::make_array();
				const save::Value& category_rows = field(row, "categories");
				for (int slot = 0; slot < category_rows.size(); ++slot) {
					const save::Value& source = category_rows[slot];
					save::Value category = save::Value::make_object();
					category["id"] = save::Value(text(source, "id"));
					category["per_capita_day"] = save::Value(
						number(source, "per_capita_day", 0.0));
					const save::Value& substitutes = field(source,
						"substitutes");
					save::Value indexes = save::Value::make_array();
					for (int item = 0; item < substitutes.size(); ++item) {
						const int product_index = product(static_cast<std::string>(
							save::String(substitutes[item])));
						if (product_index < 0) {
							throw std::runtime_error(
								"block_world: bem da necessidade ausente: "
								+ static_cast<std::string>(
									save::String(substitutes[item])));
						}
						indexes.append(save::Value(product_index));
					}
					category["substitutes"] = indexes;
					const save::Value& equivalence = field(source,
						"equivalence");
					save::Value factors = save::Value::make_array();
					for (int item = 0; item < equivalence.size(); ++item) {
						factors.append(save::Value(double(equivalence[item])));
					}
					category["equivalence"] = factors;
					categories.append(category);
				}
				level["categories"] = categories;
				levels.append(level);
			}
			need_block["levels"] = levels;
			block["needs"] = need_block;
			save::definitions_from(ws, block);
		}
	}

	// 4. Cidades. A populacao de simulacao e' a unidade economica; os caixas
	// declarados existem para a liquidacao do comercio fechar.
	const save::Value cities = field(root, "cities");
	for (int index = 0; index < cities.size(); ++index) {
		const save::Value& row = cities[index];
		City city;
		city.id = text(row, "id");
		city.name = text(row, "name", city.id);
		city.nation = text(row, "nation");
		city.home_nation = text(row, "home_nation", city.nation);
		city.landmass = text(row, "landmass");
		city.center = point(row, "center");
		city.population = number(row, "population");
		city.simulation_population = number(row, "simulation_population",
			city.population);
		// Valor adicionado do dia (F6.4): o salario do bloco Pessoas ancora na
		// parcela do trabalho sobre `city.gdp`; a fixture de teste declara o
		// valor porque as fases economicas (producao/comercio) nao rodam aqui.
		city.gdp = number(row, "gdp", city.gdp);
		city.firm_cash = ogs::port_to_money(money_units(row, "firm_cash"));
		city.service_cash = ogs::port_to_money(money_units(row, "service_cash"));
		city.government_budget = ogs::port_to_money(
			money_units(row, "government_budget"));
		Pop& pop = city.pop;
		pop.population = city.simulation_population;
		pop.dependents = pop.population;
		// Poupanca das familias declarada pela fixture: a liquidacao de energia
		// cobra parte da conta das familias dessa poupanca (dado de teste).
		pop.savings = ogs::port_to_money(number(row, "pop_savings",
			ogs::port_to_double(pop.savings)));
		// F8.5: necessidade alimentar diaria declarada (t/dia). E' o valor que
		// `phase_income`/o load do save gravam em `pop.need`; as fixtures que
		// querem exercitar o `trade_food` sem rodar a renda declaram-no aqui.
		// Sem a chave, o default do struct (0) continua valendo.
		pop.need = number(row, "pop_need", pop.need);
		// A cesta alimentar (passo 3) dimensiona os livros por categoria do
		// pop, como no load do save (`save/pop.cpp`); sem cesta, vazios.
		pop.desired_by_category.assign(ws.food_products.size(), 0.0);
		pop.consumed_by_category.assign(ws.food_products.size(), 0.0);
		// Mercado base (preco do catalogo, estoque 0) e, por cima, o que a
		// fixture declarar por NOME do bem.
		for (int product_index = 0; product_index < ws.products; ++product_index) {
			city.markets[product_index].price = ws.base_prices[product_index];
		}
		const save::Value& markets = field(row, "markets");
		if (markets.get_type() == save::Value::DICTIONARY) {
			for (int product_index = 0; product_index < ws.products;
					++product_index) {
				const std::string& id =
					ws.product_names[static_cast<std::size_t>(product_index)];
				const save::Value& entry = markets.get(id, kEmpty);
				if (entry.get_type() != save::Value::DICTIONARY) {
					continue;
				}
				Market& market = city.markets[product_index];
				market.price = number(entry, "price", market.price);
				market.stock = number(entry, "stock", market.stock);
				market.demand = number(entry, "demand", market.demand);
				market.supply = number(entry, "supply", market.supply);
				market.desired = number(entry, "desired", market.desired);
				market.sold = number(entry, "sold", market.sold);
				// Vendas do dia anterior (F5.3): a fase de producao le o sinal
				// sem depender de um dia de comercio antes.
				market.sold_prev = number(entry, "sold_prev", market.sold_prev);
				market.effective = number(entry, "effective", market.effective);
			}
		}
		ws.cities.push_back(std::move(city));
	}

	// 5. Predios: receita/bem/insumo por NOME -> indice. Nascem maduros, como
	// no mundo inicial; a fixture pode sobrescrever jobs/wage/opex.
	const save::Value buildings = field(root, "buildings");
	for (int index = 0; index < buildings.size(); ++index) {
		const save::Value& row = buildings[index];
		Building building;
		building.id = text(row, "id");
		building.city = text(row, "city");
		building.owner = text(row, "owner", "private");
		building.output_product = product(text(row, "output"));
		const std::string recipe_id = text(row, "recipe");
		building.recipe = recipe_id.empty() ? -1 : recipe(recipe_id);
		building.input_product = product(text(row, "input_product"));
		building.input_per_output = number(row, "input_per_output", 1.0);
		building.capacity = number(row, "capacity");
		building.output_scale = number(row, "output_scale", 1.0);
		if (building.recipe >= 0) {
			const Recipe& recipe = ws.recipes[
				static_cast<std::size_t>(building.recipe)];
			building.capital_per_capacity = recipe.capital_per_capacity;
			building.jobs = building.capacity * recipe.jobs_per_ton;
			building.wage = recipe.wage;
			building.opex = ogs::port_to_money(
				building.capacity * recipe.opex_per_ton);
		}
		building.jobs = number(row, "jobs", building.jobs);
		building.wage = number(row, "wage", building.wage);
		building.opex = ogs::port_to_money(money_units(row, "opex",
			ogs::port_to_double(building.opex)));
		// F9.3: livro do predio declarado (andaime do credito). O limite usa o
		// patrimonio do grupo, que soma `capital_per_capacity x capacidade`;
		// a fixture declara o valor para o caso ser verificavel no papel. Sem
		// a chave, o default do struct (2.000, o do catalogo) continua.
		building.capital_per_capacity = number(row, "capital_per_capacity",
			building.capital_per_capacity);
		// F9.3: lucro do dia declarado (andaime do credito). O limite de credito
		// do grupo usa a cobertura de juros sobre o lucro medido; as fases de
		// producao/comercio nao rodam no bloco, entao a fixture declara o valor.
		// Sem a chave, o default do struct (0) continua valendo.
		building.profit = ogs::port_to_money(number(row, "profit",
			ogs::port_to_double(building.profit)));
		eff::mature(building, false);
		ws.buildings.push_back(std::move(building));
	}

	// 6. Grupos (donos de planta), quando declarados.
	const save::Value groups = field(root, "groups");
	for (int index = 0; index < groups.size(); ++index) {
		const save::Value& row = groups[index];
		Group group;
		group.id = text(row, "id");
		group.name = text(row, "name", group.id);
		group.origin_nation = text(row, "origin_nation");
		group.sector = text(row, "sector");
		group.cash = ogs::port_to_money(money_units(row, "cash"));
		group.state_owned = flag(row, "state_owned");
		// F9.3 (B5): divida, lucro a distribuir e o deposito de funding do
		// grupo entram declarados. O credito normal cria esses campos pelas
		// portas publicas; aqui a fixture pode abrir o mundo com eles para o
		// caso comecar de um estado conhecido. Ausente = default do struct.
		group.debt = ogs::port_to_money(money_units(row, "debt",
			ogs::port_to_double(group.debt)));
		group.distributable = ogs::port_to_money(money_units(row,
			"distributable", ogs::port_to_double(group.distributable)));
		group.bank_deposit = ogs::port_to_money(money_units(row,
			"bank_deposit", ogs::port_to_double(group.bank_deposit)));
		group.deposit_bank_id = text(row, "deposit_bank_id",
			group.deposit_bank_id);
		const save::Value& claims = field(row, "debt_claims");
		for (int claim_index = 0; claim_index < claims.size();
				++claim_index) {
			const save::Value& claim_row = claims[claim_index];
			BankLoan claim;
			claim.bank_id = text(claim_row, "bank_id");
			if (claim.bank_id.empty()) {
				continue;
			}
			claim.principal = ogs::port_to_money(money_units(claim_row,
				"principal"));
			claim.arrears = money_units(claim_row, "arrears");
			claim.rate_add = number(claim_row, "rate_add");
			group.debt_claims.push_back(std::move(claim));
		}
		ws.groups.push_back(std::move(group));
	}

	// 7. Portos declarados (capacidade e centro do cais).
	const save::Value ports = field(root, "ports");
	for (int index = 0; index < ports.size(); ++index) {
		const save::Value& row = ports[index];
		Port port;
		port.id = text(row, "id");
		port.name = text(row, "name", port.id);
		port.nation = text(row, "nation");
		port.landmass = text(row, "landmass");
		port.center = point(row, "center");
		port.host_city = text(row, "host_city");
		// Capacidade vinda do arquivo (como no `ports_day0` do mundo real):
		// `init_port_capacities` nao pode sobrescreve-la pela formula de
		// populacao. Ausente = false, o default de toda fixture anterior.
		port.data_capacity = flag(row, "data_capacity");
		port.base_capacity_t_per_day =
			number(row, "base_capacity_t_per_day");
		port.capacity_t_per_day = number(row, "capacity_t_per_day",
			port.base_capacity_t_per_day);
		ws.ports.push_back(std::move(port));
	}

	// 8. Parametros de mercado/flags declarados pela fixture.
	ws.inventory_cover_days = number(root, "inventory_cover_days",
		ws.inventory_cover_days);
	ws.trade_neighbors = static_cast<int>(number(root, "trade_neighbors",
		static_cast<double>(ws.trade_neighbors)));
	ws.trade_external = static_cast<int>(number(root, "trade_external",
		static_cast<double>(ws.trade_external)));
	const save::Value& rework = field(root, "external_rework");
	ws.external_rework.national_layer = flag(rework, "national_layer");
	ws.external_rework.world_trade = flag(rework, "world_trade");
	ws.external_rework.b2b_v1 = flag(rework, "b2b_v1");
	ws.external_rework.freight_owner = flag(rework, "freight_owner");
	// F8.5: teto por cais (`rework.external.port_budget`). Opcional e
	// aditivo: sem a chave o caminho continua o historico (flag OFF).
	ws.external_rework.port_budget = flag(rework, "port_budget");
	// F9.3 (B5): a balanca de pagamentos (`rework.external.bop`) e estado de
	// mundo e entra pela porta da fachada (`set_external_rework`), que liga
	// `ws.bop.enabled`. So quando a chave e' declarada — sem ela nenhuma
	// fixture anterior muda de comportamento.
	if (rework.get_type() == save::Value::DICTIONARY && rework.has("bop")) {
		ws.external_rework.bop = flag(rework, "bop");
		core.set_external_rework(ws.external_rework);
	}

	// 9. Banco publico opcional (o fixture de mercado nao precisa dele).
	if (flag(root, "seed_public_bank", true)) {
		const std::string nation = ws.cities.empty()
			? std::string("AAA") : ws.cities.front().nation;
		if (!nation.empty()) {
			Bank& bank = bank::ensure(ws, nation, bank::kRolePublic);
			bank.name = nation + " Public Bank";
			bank.name_status = "present";
			bank.share = 1.0;
		}
	}

	// 10. Caixa unico regional, quando pedido. `set_regional_cash` semeia os
	// sub-saldos a partir dos dois caixas antigos (nao cria dinheiro).
	if (flag(root, "regional_cash")) {
		core.set_regional_cash(true);
	}

	// 11. Indices derivados (cidade, nacao, predios por cidade).
	core.rebuild_indexes();

	// 12. Frota derivada e combustiveis por indice de produto. Mesmo sem bloco
	// `fleets`, o mundo de bloco nasce com a frota minima do nucleo.
	core.init_fleets();
	const save::Value& fleets = field(root, "fleets");
	if (fleets.get_type() == save::Value::DICTIONARY) {
		for (const auto& entry : fleets.entries()) {
			Fleet& fleet = ws.fleets[entry.first];
			const save::Value& row = entry.second;
			fleet.trucks = number(row, "trucks", fleet.trucks);
			fleet.ships = number(row, "ships", fleet.ships);
			fleet.planes = number(row, "planes", fleet.planes);
			fleet.diesel = number(row, "diesel", fleet.diesel);
			fleet.jet_fuel = number(row, "jet_fuel", fleet.jet_fuel);
			fleet.spare_parts = number(row, "spare_parts", fleet.spare_parts);
			fleet.target_trucks = fleet.trucks;
			fleet.target_ships = fleet.ships;
			fleet.target_planes = fleet.planes;
			fleet.derived = flag(row, "derived", false);
		}
	}

	// 12b. Cargas em transito declaradas (opcional, F3.2). O ciclo de vida do
	// `in_transit` e' do B8 (`phase_arrival`); no jogo quem agenda e' o
	// comercio, entao a fixture declara o embarque ja' agendado. O produto e'
	// por NOME; o combustivel do trecho fica so como auditoria (ja' debitado no
	// embarque, como no save).
	const save::Value& transit = field(root, "in_transit");
	for (int index = 0; index < transit.size(); ++index) {
		const save::Value& row = transit[index];
		Shipment shipment;
		shipment.to_city = text(row, "to_city");
		const int product_index = product(text(row, "product"));
		if (product_index < 0) {
			throw std::runtime_error(
				"block_world: bem da carga em transito ausente: "
				+ text(row, "product"));
		}
		shipment.product = product_index;
		shipment.amount = number(row, "amount");
		shipment.arrival_day = static_cast<int>(number(row, "arrival_day"));
		shipment.fleet_nation = text(row, "fleet_nation");
		shipment.fleet_trucks = number(row, "fleet_trucks");
		shipment.fleet_ships = number(row, "fleet_ships");
		shipment.fleet_planes = number(row, "fleet_planes");
		shipment.diesel = number(row, "diesel");
		shipment.jet_fuel = number(row, "jet_fuel");
		ws.in_transit.push_back(std::move(shipment));
	}

	// 13. Energia declarada (opcional): estado por cidade, usinas e parametros.
	// O bloco `power` da fixture e' estado de TESTE: as fases leem exatamente o
	// que esta' escrito, sem replay do seed real (que depende do dado publico).
	const save::Value& power = field(root, "power");
	if (power.get_type() == save::Value::DICTIONARY) {
		const save::Value& params = field(power, "params");
		if (params.get_type() == save::Value::DICTIONARY) {
			std::map<std::string, double> values;
			for (const auto& entry : params.entries()) {
				if (entry.second.get_type() != save::Value::NIL) {
					values[entry.first] = double(entry.second);
				}
			}
			ws.power_params.apply(values);
		}
		ws.power_params.resolve_money();

		const auto read_slots = [](const save::Value& row, const char* key,
				double* out, int count) {
			const save::Value& list = field(row, key);
			if (list.get_type() != save::Value::ARRAY) {
				return;
			}
			const int available = std::min(count, list.size());
			for (int slot = 0; slot < available; ++slot) {
				out[slot] = double(list[slot]);
			}
		};

		ws.power_cities.assign(ws.cities.size(), PowerCityState());
		const save::Value& power_cities = field(power, "cities");
		for (int index = 0; index < power_cities.size(); ++index) {
			const save::Value& row = power_cities[index];
			const std::string city_id = text(row, "city", text(row, "id"));
			const auto found = ws.city_lookup.find(city_id);
			if (found == ws.city_lookup.end()) {
				throw std::runtime_error(
					"block_world: cidade da energia ausente: " + city_id);
			}
			PowerCityState& state = ws.power_cities[
				static_cast<std::size_t>(found->second)];
			state.has_data = flag(row, "has_data", true);
			state.connection = static_cast<int>(number(row, "connection",
				state.connection));
			state.line_mw = number(row, "line_mw", state.line_mw);
			state.access_pct = number(row, "access_pct", state.access_pct);
			state.loss_pct = number(row, "loss_pct", state.loss_pct);
			state.wind_ms = number(row, "wind_ms", state.wind_ms);
			state.demand_base_mwh = number(row, "demand_base_mwh",
				state.demand_base_mwh);
			state.demand_income0 = number(row, "demand_income0",
				state.demand_income0);
			state.demand_loss0 = number(row, "demand_loss0",
				state.demand_loss0);
			read_slots(row, "cap_mw", state.cap_mw, kPowerFuelCount);
			read_slots(row, "solar_month", state.solar_month,
				kPowerMonthCount);
			read_slots(row, "cf_scale", state.cf_scale, kPowerFuelCount);
		}

		const save::Value& power_plants = field(power, "plants");
		for (int index = 0; index < power_plants.size(); ++index) {
			const save::Value& row = power_plants[index];
			PowerPlant plant;
			plant.id = text(row, "id");
			const std::string city_id = text(row, "city");
			const auto found = ws.city_lookup.find(city_id);
			plant.city_index = found == ws.city_lookup.end()
				? -1 : found->second;
			const save::Value& fuel_value = field(row, "fuel");
			plant.fuel = fuel_value.get_type() == save::Value::STRING
				? power_fuel_from_name(static_cast<std::string>(fuel_value))
				: static_cast<int>(number(row, "fuel", POWER_OTHER));
			if (plant.fuel < 0 || plant.fuel >= kPowerFuelCount) {
				throw std::runtime_error("block_world: fonte de energia invalida: "
					+ plant.id);
			}
			plant.mw = number(row, "mw", plant.mw);
			plant.owner_group = text(row, "owner_group");
			plant.owner_nation = text(row, "owner_nation");
			plant.capex = number(row, "capex", plant.capex);
			plant.opex_per_mwh = number(row, "opex_per_mwh",
				ws.power_params.opex_per_mwh[plant.fuel]);
			plant.jobs = number(row, "jobs", plant.jobs);
			plant.wage = number(row, "wage", plant.wage);
			// B6: `plant.cash` e' `Money` (ticks 1e-4).
			plant.cash = ogs::port_to_money(money_units(row, "cash",
				ogs::port_to_double(plant.cash)));
			plant.built_day = static_cast<int>(number(row, "built_day",
				static_cast<double>(plant.built_day)));
			plant.initial = flag(row, "initial", true);
			plant.cf_base = number(row, "cf_base", plant.cf_base);
			plant.production_efficiency = number(row, "production_efficiency",
				plant.production_efficiency);
			ws.power_plants.push_back(std::move(plant));
		}

		// `after_load` reconstroi a contagem das redes (conectada/parcial/
		// isolada) a partir das conexoes declaradas, como no load do save.
		ws.power_ready = true;
		after_load(ws);
	}

	// 13b. Agricultura e armazenagem declaradas (opcional, F2.2). A fixture
	// declara o plano de safra, a perda, a prateleira e os armazens do mesmo
	// jeito que o `AgricultureService`/`StorageService` declaram no jogo: so
	// chamadas publicas de `SimCore`, sem replay do dado publico.
	const save::Value& agri = field(root, "agri");
	if (agri.get_type() == save::Value::DICTIONARY) {
		const auto slot = [&](const std::string& id) {
			const int index = product(id);
			if (index < 0) {
				throw std::runtime_error(
					"block_world: bem da agricultura ausente: " + id);
			}
			return index;
		};

		// Prateleira, perda total e fatia de armazenagem por NOME do bem.
		const save::Value& shelf = field(agri, "shelf_days");
		for (const auto& entry : shelf.entries()) {
			core.set_shelf_life(slot(entry.first),
				static_cast<int>(double(entry.second)));
		}
		const save::Value& loss = field(agri, "loss_pct");
		const save::Value& share = field(agri, "storage_share_pct");
		for (const auto& entry : loss.entries()) {
			const int index = slot(entry.first);
			const save::Value& share_item = share.get(entry.first, kEmpty);
			const double share_value = share_item.get_type() == save::Value::NIL
				? -1.0 : double(share_item);
			core.set_crop_loss(index, double(entry.second), share_value);
		}
		const save::Value& quality = field(agri, "storage_quality");
		for (const auto& entry : quality.entries()) {
			core.set_storage_quality(entry.first, double(entry.second));
		}

		// Plano de safra: area, rendimento, N e as janelas de plantio/colheita.
		const save::Value& plans = field(agri, "crop_plans");
		for (int index = 0; index < plans.size(); ++index) {
			const save::Value& row = plans[index];
			std::vector<CropSeasonPlan> seasons;
			const save::Value& rows = field(row, "seasons");
			for (int season_index = 0; season_index < rows.size();
					++season_index) {
				const save::Value& season_row = rows[season_index];
				CropSeasonPlan season;
				season.plant_start_doy = static_cast<int>(
					number(season_row, "plant_start_doy"));
				season.plant_end_doy = static_cast<int>(
					number(season_row, "plant_end_doy"));
				season.harvest_start_doy = static_cast<int>(
					number(season_row, "harvest_start_doy"));
				season.harvest_end_doy = static_cast<int>(
					number(season_row, "harvest_end_doy"));
				season.share = number(season_row, "share", 1.0);
				seasons.push_back(season);
			}
			const std::string city_id = text(row, "city");
			const int product_index = slot(text(row, "product"));
			core.set_crop_plan(city_id, product_index, number(row, "area_ha"),
				number(row, "yield_t_ha"), seasons);
			core.set_fertilizer_n(city_id, product_index,
				number(row, "n_kg_ha"));
		}

		// Armazens: capacidade e estoque por (cidade, tipo, dono). O mapeamento
		// produto->tipo e' o mesmo do catalogo (silo para wheat), reconstruido
		// antes de semear o estoque.
		core.rebuild_storage_indexes();
		const save::Value& sites = field(agri, "storage_sites");
		for (int index = 0; index < sites.size(); ++index) {
			const save::Value& row = sites[index];
			int type = 0;
			int scope = 0;
			if (!storage_type_from_name(text(row, "type"), type)
					|| !storage_scope_from_name(text(row, "scope"), scope)) {
				throw std::runtime_error(
					"block_world: armazem invalido na fixture");
			}
			const std::string city_id = text(row, "city");
			core.set_storage_capacity(city_id, type, scope,
				number(row, "capacity_t"));
			const save::Value& stock = field(row, "stock");
			for (const auto& entry : stock.entries()) {
				core.set_storage_stock(city_id, type, scope,
					slot(entry.first), double(entry.second));
			}
		}
	}

	// 13c. Crise declarada (opcional, F4.2 / B9). O bloco `crisis` e' estado de
	// TESTE da D-126: os parametros entram pela mesma porta do jogo
	// (`crisis::apply_params`, o `set_crisis_params` da fachada), os bancos pelo
	// papel declarado (`bank::ensure`, nunca inventa banco) e cada predio
	// recebe o degrau/dia da escada que o caso quer exercitar. Nenhum numero
	// daqui e' dado de jogo: a fixture declara so' o andaime (dias de perda,
	// caixa do dono, manutencao da hibernacao).
	const save::Value& crisis = field(root, "crisis");
	if (crisis.get_type() == save::Value::DICTIONARY) {
		const save::Value& params = field(crisis, "params");
		if (params.get_type() == save::Value::DICTIONARY) {
			std::map<std::string, double> values;
			for (const auto& entry : params.entries()) {
				if (entry.second.get_type() != save::Value::NIL) {
					values[entry.first] = double(entry.second);
				}
			}
			crisis::apply_params(ws, values);
		}

		// Bancos por (nacao, papel). Ausente = o default do loader (banco
		// publico semeado) continua valendo; o estado declarado so' sobrescreve.
		const save::Value& banks = field(crisis, "banks");
		for (int index = 0; index < banks.size(); ++index) {
			const save::Value& row = banks[index];
			const std::string nation = text(row, "nation",
				ws.cities.empty() ? std::string() : ws.cities.front().nation);
			const int role = bank::role_from_key(text(row, "role", "public"));
			if (nation.empty() || role < 0) {
				throw std::runtime_error(
					"block_world: banco da crise invalido na fixture");
			}
			Bank& entry_bank = bank::ensure(ws, nation, role);
			const std::string name = text(row, "name");
			if (!name.empty()) {
				entry_bank.name = name;
			}
			entry_bank.name_status = text(row, "name_status",
				entry_bank.name_status);
			entry_bank.share = number(row, "share", entry_bank.share);
			entry_bank.cash = ogs::port_to_money(number(row, "cash",
				ogs::port_to_double(entry_bank.cash)));
			entry_bank.deposits = ogs::port_to_money(number(row,
				"deposits", ogs::port_to_double(entry_bank.deposits)));
			entry_bank.loans = ogs::port_to_money(number(row,
				"loans", ogs::port_to_double(entry_bank.loans)));
			entry_bank.arrears = number(row, "arrears", entry_bank.arrears);
			entry_bank.capital = ogs::port_to_money(number(row,
				"capital", ogs::port_to_double(entry_bank.capital)));
		}

		// Estado de crise por predio (id). Campo ausente mantem o default do
		// struct: a fixture so' declara o que a escada precisa ler.
		const save::Value& rows = field(crisis, "buildings");
		for (int index = 0; index < rows.size(); ++index) {
			const save::Value& row = rows[index];
			Building* target = building(text(row, "id"));
			if (target == nullptr) {
				throw std::runtime_error(
					"block_world: predio da crise ausente: "
					+ text(row, "id"));
			}
			target->loss_days = static_cast<int>(number(row, "loss_days",
				static_cast<double>(target->loss_days)));
			target->workers = number(row, "workers", target->workers);
			target->utilization = number(row, "utilization",
				target->utilization);
			target->last_utilization = number(row, "last_utilization",
				target->last_utilization);
			target->crisis_stage = static_cast<int>(number(row,
				"crisis_stage", static_cast<double>(target->crisis_stage)));
			target->last_layoff_day = static_cast<int>(number(row,
				"last_layoff_day",
				static_cast<double>(target->last_layoff_day)));
			target->last_credit_day = static_cast<int>(number(row,
				"last_credit_day",
				static_cast<double>(target->last_credit_day)));
			target->last_liquidation_day = static_cast<int>(number(row,
				"last_liquidation_day",
				static_cast<double>(target->last_liquidation_day)));
			target->mothballed = flag(row, "mothballed",
				target->mothballed);
			target->mothball_day = static_cast<int>(number(row,
				"mothball_day", static_cast<double>(target->mothball_day)));
			target->mothball_unpaid_days = static_cast<int>(number(row,
				"mothball_unpaid_days",
				static_cast<double>(target->mothball_unpaid_days)));
			target->reopen_signal_days = static_cast<int>(number(row,
				"reopen_signal_days",
				static_cast<double>(target->reopen_signal_days)));
			target->farm_area_reduced = flag(row, "farm_area_reduced",
				target->farm_area_reduced);
		}
	}

	// 13d. Producao declarada (opcional, F5.3 / B3). O bloco `production` e'
	// estado de TESTE do bloco de producao: jornada (`workers`), rampa D-125,
	// aptidao/teto externo por produto e a jazida da mina. Entra pela porta
	// publica (`SimCore::set_mine_stage`) ou pelo `WorldState`, como nos
	// blocos anteriores; nenhum numero daqui e' dado de jogo.
	const save::Value& production = field(root, "production");
	if (production.get_type() == save::Value::DICTIONARY) {
		const auto slot = [&](const std::string& id) {
			const int index = product(id);
			if (index < 0) {
				throw std::runtime_error(
					"block_world: bem da producao ausente: " + id);
			}
			return index;
		};
		const auto city_by_id = [&](const std::string& id) -> City& {
			const auto found = ws.city_lookup.find(id);
			if (found == ws.city_lookup.end()) {
				throw std::runtime_error(
					"block_world: cidade da producao ausente: " + id);
			}
			return ws.cities[static_cast<std::size_t>(found->second)];
		};

		// Aptidao territorial e teto de demanda externa por NOME do bem (os
		// arrays do save sao por indice, como nos blocos anteriores).
		const save::Value& prod_cities = field(production, "cities");
		for (int index = 0; index < prod_cities.size(); ++index) {
			const save::Value& row = prod_cities[index];
			City& target = city_by_id(text(row, "city", text(row, "id")));
			const save::Value& fit = field(row, "suitability");
			for (const auto& entry : fit.entries()) {
				target.suitability[static_cast<std::size_t>(
					slot(entry.first))] = double(entry.second);
			}
			const save::Value& demand = field(row, "external_demand");
			for (const auto& entry : demand.entries()) {
				target.external_demand[static_cast<std::size_t>(
					slot(entry.first))] = double(entry.second);
			}
		}

		// Jazidas: o MESMO caminho do `apply_set_deposit` (tracked +
		// referencia de profundidade). Produto ausente aborta o teste.
		const save::Value& deposits = field(production, "deposits");
		for (int index = 0; index < deposits.size(); ++index) {
			const save::Value& row = deposits[index];
			City& target = city_by_id(text(row, "city"));
			const int product_index = slot(text(row, "product"));
			Deposit& deposit = target.deposits[
				static_cast<std::size_t>(product_index)];
			deposit.tracked = true;
			const double reserve = number(row, "reserve_kt");
			deposit.initial_kt = reserve;
			deposit.remaining_kt = number(row, "remaining_kt", reserve);
			deposit.extracted_kt = number(row, "extracted_kt", 0.0);
			deposit.quality = number(row, "quality", 1.0);
			deposit.depth_m = number(row, "depth_m", 0.0);
		}

		// Estado por predio. `stage` abre a reserva do estagio pela MESMA
		// regra do jogo (`set_mine_stage`); `stage_mined_kt` declara a mina
		// ja' operando no estagio (estado de save, nao dado de jogo).
		const save::Value& prod_buildings = field(production, "buildings");
		for (int index = 0; index < prod_buildings.size(); ++index) {
			const save::Value& row = prod_buildings[index];
			Building* target = building(text(row, "id"));
			if (target == nullptr) {
				throw std::runtime_error(
					"block_world: predio da producao ausente: "
					+ text(row, "id"));
			}
			target->workers = number(row, "workers", target->workers);
			target->production_efficiency = number(row,
				"production_efficiency", target->production_efficiency);
			target->efficiency_days = static_cast<int>(number(row,
				"efficiency_days",
				static_cast<double>(target->efficiency_days)));
			target->transition_days = static_cast<int>(number(row,
				"transition_days",
				static_cast<double>(target->transition_days)));
			target->equipment = number(row, "equipment", target->equipment);
			target->refinery_mode = static_cast<int>(number(row,
				"refinery_mode",
				static_cast<double>(target->refinery_mode)));
			target->ramp_days = static_cast<int>(number(row, "ramp_days",
				static_cast<double>(target->ramp_days)));
			target->capital_stock = ogs::port_to_money(number(row,
				"capital_stock", ogs::port_to_double(
					target->capital_stock)));
			City& owner_city = city_by_id(target->city);
			const save::Value& stage = field(row, "stage");
			if (stage.get_type() != save::Value::NIL
					&& SimCore::is_mine_building(owner_city, *target)) {
				SimCore::set_mine_stage(owner_city, *target,
					static_cast<int>(double(stage)));
			}
			target->stage_mined_kt = number(row, "stage_mined_kt",
				target->stage_mined_kt);
		}
	}

	// 13e. Pessoas declaradas (opcional, F6.4 / B1-B2-B4-B7). O bloco `people`
	// e' estado de TESTE do bloco Pessoas: a definicao estatica (estrutura
	// etaria) entra pela MESMA porta do save (`definitions_from`), o perfil de
	// trabalho pela porta publica (`apply_labor_profile`), a regiao (interior da
	// cidade-polo) pelos campos do `Region` + `seed_region` e a vaga de moradia
	// pelo `ws.housing` (a migracao B4 so' acolhe quem tem unidade vazia).
	// Nenhum numero daqui e' dado de jogo: os defaults sao os do struct e toda
	// fixture anterior (sem a chave) continua identica.
	const save::Value& people = field(root, "people");
	if (people.get_type() == save::Value::DICTIONARY) {
		// Estrutura etaria (definicao estatica, nao estado do dia). Declarada no
		// topo do fixture, como o `age_structure` do save.
		const save::Value& ages = field(root, "age_structure");
		if (ages.get_type() == save::Value::ARRAY) {
			save::Value block = save::Value::make_object();
			block["age_structure"] = ages;
			save::definitions_from(ws, block);
		}

		// Estoque de moradia por cidade: unidades vazias (vaga que a migracao
		// respeita), domicilios e populacao de ancora da mesma base.
		const save::Value& housing = field(people, "housing");
		if (housing.get_type() == save::Value::DICTIONARY) {
			ws.housing.assign(ws.cities.size(), CityHousing());
			for (CityHousing& house : ws.housing) {
				const save::Value& vacancy = field(housing, "vacancy");
				const int slots = std::min(static_cast<int>(TIER_COUNT),
					vacancy.size());
				for (int tier = 0; tier < slots; ++tier) {
					house.vacancy[tier] = double(vacancy[tier]);
				}
				house.households = number(housing, "households",
					house.households);
				house.pop_anchor = number(housing, "pop_anchor",
					house.pop_anchor);
			}
		}

		// Interior da cidade-polo. A regiao declarada vale para TODAS as cidades
		// da fixture (o passo usa 1c); sem a chave, `Region` fica no default
		// (`ready = false`), que faz `phase_migration` ser inerte.
		const save::Value& region = field(people, "region");
		const bool region_declared =
			region.get_type() == save::Value::DICTIONARY;
		if (region_declared) {
			for (City& city : ws.cities) {
				Region& interior = city.region;
				interior.ready = flag(region, "ready", true);
				interior.region_pop = number(region, "population",
					interior.region_pop);
				interior.income = number(region, "income",
					interior.income);
				interior.urban_share = number(region, "urban_share",
					interior.urban_share);
				interior.ring_rent = number(region, "ring_rent",
					interior.ring_rent);
				interior.property_ready = flag(region, "property_ready",
					interior.property_ready);
			}
		}

		// Demografia urbana (sem ela a migracao B4 nao aloca pessoas).
		if (flag(people, "demography")) {
			for (City& city : ws.cities) {
				core.apply_demography(city);
			}
		}
		// Perfil de trabalho (educacao/participacao/forca e salario inicial).
		if (flag(people, "labor_profile")) {
			for (City& city : ws.cities) {
				core.apply_labor_profile(city);
			}
		}
		// Quintis e demografia do interior (o mesmo caminho do load do jogo).
		if (region_declared && flag(people, "seed_region", true)) {
			for (City& city : ws.cities) {
				core.seed_region(city);
			}
		}
	}

	// 13e2. Moradia urbana declarada (opcional, R7.0). O bloco `housing` do
	// topo e' estado de TESTE do nucleo de moradia: alimenta CityHousing com
	// formulas fechadas e, opcionalmente, os insumos de Pop usados nas
	// metricas derivadas (renda disponivel, quintis e aluguel pago/faturado).
	// Sem a chave, nenhuma fixture anterior muda.
	const save::Value& housing_state = field(root, "housing");
	if (housing_state.get_type() == save::Value::DICTIONARY) {
		if (ws.housing.size() < ws.cities.size()) {
			ws.housing.resize(ws.cities.size());
		}
		const std::string city_id = text(housing_state, "city",
			ws.cities.empty() ? std::string() : ws.cities.front().id);
		std::size_t target = ws.cities.size();
		for (std::size_t index = 0; index < ws.cities.size(); ++index) {
			if (ws.cities[index].id == city_id) {
				target = index;
				break;
			}
		}
		if (target < ws.cities.size()) {
			CityHousing& house = ws.housing[target];
			City& city = ws.cities[target];
			house.condition = number(housing_state, "condition",
				house.condition);
			house.households = number(housing_state, "households",
				house.households);
			house.pop_anchor = number(housing_state, "pop_anchor",
				house.pop_anchor);
			house.informal_units = number(housing_state, "informal_units",
				house.informal_units);
			house.rent_anchored = flag(housing_state, "rent_anchored",
				house.rent_anchored);
			house.housing_stress = number(housing_state, "housing_stress",
				house.housing_stress);
			house.rent_paid_today = number(housing_state, "rent_paid_today",
				house.rent_paid_today);
			house.rent_burden = number(housing_state, "rent_burden",
				house.rent_burden);
			const auto read_row = [&housing_state](const char* key,
					double* out, int count) {
				const save::Value& list = field(housing_state, key);
				const int slots = std::min(count, list.size());
				for (int slot = 0; slot < slots; ++slot) {
					out[slot] = double(list[slot]);
				}
			};
			read_row("owner_share", house.owner_share, OWNER_COUNT);
			read_row("rent", house.rent, TIER_COUNT);
			read_row("price", house.price, TIER_COUNT);
			read_row("vacancy", house.vacancy, TIER_COUNT);
			read_row("households_by_tier", house.households_by_tier,
				TIER_COUNT);
			read_row("rent_cap_ratio", house.rent_cap_ratio, TIER_COUNT);
			const save::Value& units = field(housing_state, "units");
			for (int density = 0; density < DENSITY_COUNT; ++density) {
				if (density >= units.size()) {
					break;
				}
				const save::Value& row = units[density];
				for (int tier = 0; tier < TIER_COUNT; ++tier) {
					if (tier < row.size()) {
						house.units[density][tier] = double(row[tier]);
					}
				}
			}
			const save::Value& tenure = field(housing_state, "tenure");
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				if (tier >= tenure.size()) {
					break;
				}
				const save::Value& row = tenure[tier];
				for (int kind = 0; kind < TENURE_COUNT; ++kind) {
					if (kind < row.size()) {
						house.tenure[tier][kind] = double(row[kind]);
					}
				}
			}
			const save::Value& pop_state = field(housing_state, "pop");
			if (pop_state.get_type() == save::Value::DICTIONARY) {
				city.pop.disposable = ogs::port_to_money(money_units(
					pop_state, "disposable",
					ogs::port_to_double(city.pop.disposable)));
				const save::Value& people_list =
					field(pop_state, "stratum_people");
				for (int s = 0; s < kIncomeStrata
						&& s < people_list.size(); ++s) {
					city.pop.stratum_people[s] = double(people_list[s]);
				}
				const save::Value& paid_list =
					field(pop_state, "stratum_rent_paid");
				for (int s = 0; s < kIncomeStrata
						&& s < paid_list.size(); ++s) {
					city.pop.stratum_rent_paid[s] = double(paid_list[s]);
				}
				const save::Value& bill_list =
					field(pop_state, "stratum_rent_bill");
				for (int s = 0; s < kIncomeStrata
						&& s < bill_list.size(); ++s) {
					city.pop.stratum_rent_bill[s] = double(bill_list[s]);
				}
				if (flag(pop_state, "strata_ready", false)) {
					city.pop.strata_ready = true;
				}
			}
			const save::Value& rework = field(housing_state, "rework");
			if (rework.get_type() == save::Value::DICTIONARY
					&& flag(rework, "maslow", false)) {
				PeopleRework flags = ws.people_rework;
				flags.maslow = true;
				for (int level = 0; level < 3; ++level) {
					flags.maslow_elasticity[level] =
						kMaslowElasticity[level];
					flags.maslow_income_exponent[level] =
						kMaslowIncomeExponent[level];
				}
				flags.maslow_elasticity_valid = true;
				flags.maslow_income_exponent_valid = true;
				core.set_people_rework(flags);
			}
		}
	}

	// 13f. Consumo declarado (opcional, F7.2 / B2). O bloco `consumption` e'
	// estado de TESTE do bloco de consumo: as flags de pessoas (Maslow +
	// coortes) entram pelo mesmo setter do jogo (`set_people_rework`), a
	// estrutura de 8 faixas e' a definicao estatica do `WorldState`, a
	// demografia/perfil/quintis passam pelas portas publicas
	// (`apply_demography`, `seed_strata`, `init_pop_needs`) e a renda fixa por
	// estrato e' declarada no fixture (as fases economicas nao rodam aqui).
	// Sem a chave, nada muda nas fixtures anteriores.
	if (consumption.get_type() == save::Value::DICTIONARY) {
		PeopleRework flags;
		const save::Value& rework = field(consumption, "rework");
		flags.maslow = flag(rework, "maslow", flags.maslow);
		flags.cohorts = flag(rework, "cohorts", flags.cohorts);
		if (flags.maslow) {
			// Curvas PROVISORIAS DECLARADAS do proprio nucleo (sim_constants.h),
			// as mesmas que o load exige validas para o braco Maslow.
			for (int level = 0; level < 3; ++level) {
				flags.maslow_elasticity[level] = kMaslowElasticity[level];
				flags.maslow_income_exponent[level] =
					kMaslowIncomeExponent[level];
			}
			flags.maslow_elasticity_valid = true;
			flags.maslow_income_exponent_valid = true;
		}
		core.set_people_rework(flags);

		// Estrutura etaria de 5 faixas: mesma porta do save do bloco Pessoas.
		const save::Value& ages = field(consumption, "age_structure");
		if (ages.get_type() == save::Value::ARRAY) {
			save::Value block = save::Value::make_object();
			block["age_structure"] = ages;
			save::definitions_from(ws, block);
		}

		// Coortes 8 faixas: definicao estatica do `WorldState` (nao e' save).
		const save::Value& cohort_rows = field(consumption, "age_structure8");
		for (int index = 0; index < cohort_rows.size(); ++index) {
			const save::Value& row = cohort_rows[index];
			AgeStructure8 structure;
			const save::Value& bands = field(row, "bands");
			for (int band = 0; band < kCohortBands; ++band) {
				structure.band[band] = band < bands.size()
					? double(bands[band]) : 0.0;
			}
			const save::Value& women = field(row, "female_share");
			for (int band = 0; band < kCohortBands; ++band) {
				structure.female_share[band] = band < women.size()
					? double(women[band]) : 0.5;
			}
			structure.births_per_1000 = number(row, "births_per_1000", 0.0);
			structure.deaths_per_1000 = number(row, "deaths_per_1000", 0.0);
			structure.tfr = number(row, "tfr", 0.0);
			structure.valid = true;
			ws.age_structures8[text(row, "nation")] = structure;
		}

		const save::Value& income = field(consumption, "income");
		const save::Value& strata = field(consumption, "strata");
		const save::Value& durable = field(consumption, "durable_stock");
		for (City& city : ws.cities) {
			// Demografia e quintis pelas portas publicas do nucleo. A renda
			// total de poupanca declarada entra antes da reparticao (o
			// `seed_strata` distribui pela share de renda).
			city.pop.savings = ogs::port_to_money(number(consumption, "savings",
				ogs::port_to_double(city.pop.savings)));
			if (flag(consumption, "demography", true)) {
				core.apply_demography(city);
			}
			double shares[kIncomeStrata] = {};
			const save::Value& share_list = field(strata, "income_share");
			const bool has_shares = share_list.size() >= kIncomeStrata;
			for (int s = 0; s < kIncomeStrata; ++s) {
				shares[s] = has_shares ? double(share_list[s])
					: 1.0 / double(kIncomeStrata);
			}
			core.seed_strata(city, has_shares ? shares : nullptr);
			// Dimensiona as visoes de necessidade (level_*/durable_stock) como
			// no caminho real; sem isso as fases de Maslow nao tem onde ler.
			core.init_pop_needs(city.pop);

			// Renda fixa declarada por nivel de educacao (andaime do teste:
			// as fases de trabalho/comercio nao rodam nesta fixture).
			city.pop.wage_income = number(income, "wage_income",
				city.pop.wage_income);
			const save::Value& wage_by_level_rows = field(income,
				"wage_income_by_level");
			for (int level = 0; level < kEducationLevels; ++level) {
				if (level < wage_by_level_rows.size()) {
					city.pop.wage_income_by_level[level] =
						ogs::port_to_money(double(wage_by_level_rows[level]));
				}
				const save::Value& wage_rows = field(income, "wage_by_level");
				if (level < wage_rows.size()) {
					city.pop.wage_by_level[level] = double(wage_rows[level]);
				}
			}
			city.capital_income_next = ogs::port_to_money(number(income,
				"capital_income", ogs::port_to_double(city.capital_income_next)));
			city.rent_income_next = ogs::port_to_money(number(income,
				"rent_income", ogs::port_to_double(city.rent_income_next)));

			// Patrimonio por quintil (opcional): se declarado, o escalar e' a
			// soma (dinheiro do mundo conservado).
			const save::Value& savings_rows = field(strata, "savings");
			if (savings_rows.size() >= kIncomeStrata) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					city.pop.stratum_savings[s] =
						ogs::port_to_money(double(savings_rows[s]));
				}
				city.pop.savings = household_savings_sum(city.pop);
			}

			// Estoque de duraveis por NOME do bem (posse declarada).
			for (const auto& entry : durable.entries()) {
				const int product_index = product(entry.first);
				if (product_index >= 0 && product_index
						< static_cast<int>(city.pop.durable_stock.size())) {
					city.pop.durable_stock[
						static_cast<std::size_t>(product_index)] =
						double(entry.second);
				}
			}
		}
	}

	// 13g. Dinheiro declarado (opcional, F9.3 / B5). O bloco `money` e' estado
	// de TESTE do bloco Dinheiro: moedas, politica monetaria (taxa base),
	// flags do rework bancario, os bancos por papel (nunca inventados), o
	// Tesouro nacional/orcamento regional e a divida/deposito declarados dos
	// grupos. Cada campo entra pela MESMA porta do save ou pela fachada
	// (`set_banks_rework`, `set_national_treasury`, `rebuild_currency_indexes`);
	// sem a chave, nada muda nas fixtures anteriores.
	const save::Value& money = field(root, "money");
	if (money.get_type() == save::Value::DICTIONARY) {
		// Moedas (F5/C2): a lista do save, com a taxa, a banda do regime e a
		// independencia do BC pelo nome. `rebuild_currency_indexes` e' a mesma
		// chamada do load.
		const save::Value& currency_rows = field(money, "currencies");
		if (currency_rows.get_type() == save::Value::ARRAY) {
			ws.currencies.clear();
			for (int index = 0; index < currency_rows.size(); ++index) {
				const save::Value& row = currency_rows[index];
				Currency currency;
				currency.code = text(row, "code");
				if (currency.code.empty()) {
					continue;
				}
				currency.rate = number(row, "rate", 1.0);
				if (!std::isfinite(currency.rate) || currency.rate <= 0.0) {
					currency.rate = 1.0;
				}
				currency.base_rate = number(row, "base_rate", currency.rate);
				if (!std::isfinite(currency.base_rate)
						|| currency.base_rate <= 0.0) {
					currency.base_rate = currency.rate;
				}
				currency.floating = flag(row, "floating", true);
				currency.source = text(row, "source", "default");
				currency.balance_ema = number(row, "balance_ema", 0.0);
				currency.gross_ema = number(row, "gross_ema", 0.0);
				// Regime/independencia pelo nome, com o fallback do save.
				currency.exchange_regime = central_bank::regime_from_name(
					text(row, "exchange_regime"),
					currency.floating ? central_bank::kRegimeFloating
						: central_bank::kRegimePeg);
				currency.bank_independence =
					central_bank::independence_from_name(
						text(row, "bank_independence"),
						central_bank::kIndependenceNoData);
				const save::Value& nations = field(row, "nations");
				for (int slot = 0; slot < nations.size(); ++slot) {
					const std::string nation = static_cast<std::string>(
						save::String(nations[slot]));
					if (!nation.empty()) {
						currency.nations.push_back(nation);
					}
				}
				ws.currencies.push_back(std::move(currency));
			}
			core.rebuild_currency_indexes();
		}

		// Politica monetaria por moeda (C2b1): a taxa basica decidida do dia.
		const save::Value& monetary = field(money, "monetary");
		for (const auto& entry : monetary.entries()) {
			if (entry.second.get_type() != save::Value::DICTIONARY) {
				continue;
			}
			MonetaryState& state = ws.monetary[entry.first];
			state.rate = number(entry.second, "rate", state.rate);
		}

		// Rework bancario (R2a/R2b/R2c): as flags entram pela fachada, que
		// valida a combinacao (exige `regional_cash`). `seed_source` e'
		// estado do mundo e fica preservado, como no `set_banks_rework`.
		const save::Value& banks_rework = field(money, "banks_rework");
		if (banks_rework.get_type() == save::Value::DICTIONARY) {
			BanksRework config = ws.banks_rework;
			config.enabled = flag(banks_rework, "enabled", config.enabled);
			config.capital = flag(banks_rework, "capital", config.capital);
			config.deposits = flag(banks_rework, "deposits",
				config.deposits);
			config.resolution = flag(banks_rework, "resolution",
				config.resolution);
			config.seed_enabled = flag(banks_rework, "seed_enabled",
				config.seed_enabled);
			config.dividend_target_ratio = number(banks_rework,
				"dividend_target_ratio", config.dividend_target_ratio);
			config.dividend_cash_floor_ratio = number(banks_rework,
				"dividend_cash_floor_ratio",
				config.dividend_cash_floor_ratio);
			config.liquidity_min_reserve_ratio = number(banks_rework,
				"liquidity_min_reserve_ratio",
				config.liquidity_min_reserve_ratio);
			config.protected_food_months = number(banks_rework,
				"protected_food_months", config.protected_food_months);
			core.set_banks_rework(config);
			const std::string source = text(banks_rework, "seed_source");
			if (!source.empty()) {
				ws.banks_rework.seed_source = source;
			}
		}

		// Bancos por (nacao, papel). Ausente = banco nenhum; a fixture nunca
		// inventa um estrangeiro. O estado declarado entra pelo `ensure` +
		// campos, o mesmo caminho do load do save.
		const save::Value& bank_rows = field(money, "banks");
		for (int index = 0; index < bank_rows.size(); ++index) {
			const save::Value& row = bank_rows[index];
			const std::string nation = text(row, "nation",
				ws.cities.empty() ? std::string() : ws.cities.front().nation);
			const int role = bank::role_from_key(text(row, "role",
				"public"));
			if (nation.empty() || role < 0) {
				throw std::runtime_error(
					"block_world: banco invalido na fixture");
			}
			Bank& bank = bank::ensure(ws, nation, role);
			const std::string name = text(row, "name");
			if (!name.empty()) {
				bank.name = name;
			}
			bank.name_status = text(row, "name_status",
				bank.name_status);
			bank.owner_kind = text(row, "owner_kind", bank.owner_kind);
			bank.owner_nation = text(row, "owner_nation",
				bank.owner_nation);
			bank.share = number(row, "share", bank.share);
			bank.currency = text(row, "currency", bank.currency);
			bank.cash = ogs::port_to_money(money_units(row, "cash",
				ogs::port_to_double(bank.cash)));
			bank.capital = ogs::port_to_money(money_units(row, "capital",
				ogs::port_to_double(bank.capital)));
			bank.loans = ogs::port_to_money(money_units(row, "loans",
				ogs::port_to_double(bank.loans)));
			bank.arrears = money_units(row, "arrears", bank.arrears);
			bank.deposits = ogs::port_to_money(money_units(row, "deposits",
				ogs::port_to_double(bank.deposits)));
			bank.deposits_funding = ogs::port_to_money(money_units(row,
				"deposits_funding",
				ogs::port_to_double(bank.deposits_funding)));
			bank.bc_borrowing = money_units(row, "bc_borrowing",
				bank.bc_borrowing);
			bank.capital_target = money_units(row, "capital_target",
				bank.capital_target);
			bank.capital_ratio_target = number(row, "capital_ratio_target",
				bank.capital_ratio_target);
		}

		// Tesouro nacional + orcamento regional (R1b). O setter e' o do jogo:
		// liga a flag, absorve o caixa publico regional e abre o mes. Os
		// saldos/contadores declarados substituem os do load.
		const save::Value& treasury = field(money, "treasury");
		if (treasury.get_type() == save::Value::DICTIONARY) {
			if (flag(treasury, "enabled")) {
				core.set_national_treasury(true,
					number(treasury, "budget_share", 1.0),
					number(treasury, "floor_fraction", 0.5),
					number(treasury, "works_share", 0.35),
					number(treasury, "maintenance_share", 0.5));
				const save::Value& balance = field(treasury, "balance");
				for (const auto& entry : balance.entries()) {
					if (entry.second.get_type() != save::Value::NIL) {
						ws.nation_treasury[entry.first] = ogs::port_to_money(
							money_value(entry.second, 0.0));
					}
				}
				ws.treasury_collected_total = money_units(treasury,
					"collected_total", ws.treasury_collected_total);
				ws.treasury_spent_total = money_units(treasury,
					"spent_total", ws.treasury_spent_total);
			} else {
				ws.national_treasury = false;
			}
		}
	}

	// 14. Strata semeada: mantem o save/roundtrip coerente, como no
	// PocketWorld. Nao muda nenhuma fase do teste.
	if (flag(root, "seed_strata", true)) {
		for (City& city : ws.cities) {
			if (!city.pop.strata_ready) {
				core.seed_strata(city, nullptr);
			}
		}
	}
}

} // namespace ogs::test
