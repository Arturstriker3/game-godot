// R4a0 - CUSTO VARIAVEL UNITARIO e extracao de `operating_of`/`opex_factor`.
// (docs/economy/rework/R4_plano.md §2.1, §4.1 e §4.2-R4a0.)
//
// Os caminhos LEGADOS reproduzem, expressao por expressao, o que `prices.cpp`
// e `production.cpp` ja' calculavam (mesma ordem de soma, mesma capacidade
// nominal, mesmo preco de fechamento) e sao o mundo com `floor_cost` OFF. O
// caminho OPERADO/OpenSnapshot e' o piso do R4a (D2/D3), ligado pela flag
// `rework.prices.floor_cost`; `floor_price_target` concentra o alvo e o ramo
// congelado da §2.1 para que a regra e o teste unitario leiam o MESMO codigo.
#include "../../sim_core.h"

#include "../../ai/ai_templates.h"
#include "../../efficiency.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace ogs {
namespace {

// Indice da cidade no vetor do mundo (o mesmo que `prices.cpp` percorre).
// Devolve false quando a referencia nao pertence a `ws_.cities`.
bool city_index_of(const WorldState& ws, const City& city, std::size_t& out) {
	const City* base = ws.cities.data();
	const City* end = base + ws.cities.size();
	if (&city < base || &city >= end) {
		return false;
	}
	out = static_cast<std::size_t>(&city - base);
	return true;
}

double market_price(const City& city, int product) {
	if (product < 0 || product >= kMaxProducts) {
		return 0.0;
	}
	return city.markets[product].price;
}

} // namespace

double SimCore::opex_factor(const City& owner_city,
		const Building& building) const {
	// Multiplicador de profundidade da jazida. Copia exata da lambda de
	// `labor.cpp` (D-086): so' extracao primaria com deposito rastreado.
	if (building.input_product >= 0 || building.output_product < 0
			|| building.output_product >= ws_.products) {
		return 1.0;
	}
	return depth_opex_factor(owner_city.deposits[building.output_product]);
}

double SimCore::operating_of(const City& owner_city,
		const Building& building, bool mothballed_stops) const {
	// Copia exata da lambda de `labor.cpp:39-60`. `mothballed_stops = false`
	// reproduz as copias inline da folha (historico: a hibernada nao zera a
	// taxa de operacao no calculo da folha; ver `labor.cpp`).
	if (mothballed_stops && building.mothballed) {
		return 0.0;
	}
	if (building.recipe >= 0 || building.input_product >= 0) {
		return std::clamp(building.last_utilization, 0.05, 1.0);
	}
	if (is_mine_building(owner_city, building)) {
		return std::clamp(std::min(
			mine_stage_factor(owner_city, building),
			building.last_utilization), kMineStageFloor, 1.0);
	}
	std::size_t city_index = 0;
	if (!city_index_of(ws_, owner_city, city_index)) {
		return 1.0;
	}
	// D-096 (folha sazonal): fazenda COM plano parada na entressafra opera 0%.
	if (!crop_working_at(city_index, building.output_product)) {
		return 0.0;
	}
	return 1.0;
}

double SimCore::unit_labor_opex(const City& city, int product,
		LaborCostSource source) const {
	if (source == LaborCostSource::LegacyNominal) {
		// `prices.cpp:128-145`: capacidade NOMINAL (sem `output_scale`, sem
		// `operating`) e a folha OBSERVADA (`workers*wage + opex`).
		double kind_capacity = 0.0;
		double kind_labor_opex = 0.0;
		std::size_t city_index = 0;
		if (!city_index_of(ws_, city, city_index)) {
			return 0.0;
		}
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.output_product != product) {
				continue;
			}
			kind_capacity += building.capacity;
			kind_labor_opex += building.workers * building.wage
				+ port_to_double(building.opex);
		}
		return kind_capacity > 0.0
			? kind_labor_opex / kind_capacity : 0.0;
	}
	// D2/D3 - regua OPERADA: numerador e denominador carregam `operating`.
	// Primario declarado usa a tabela unica de engenharia (`kPrimaries`).
	bool industrial = false;
	std::size_t city_index = 0;
	if (!city_index_of(ws_, city, city_index)) {
		return 0.0;
	}
	for (const int bi : ws_.buildings_by_city[city_index]) {
		const Building& building =
			ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.output_product == product
				&& (building.recipe >= 0 || building.input_product >= 0)) {
			industrial = true;
			break;
		}
	}
	if (!industrial && product >= 0 && product < ws_.products) {
		const std::string& name =
			ws_.product_names[static_cast<std::size_t>(product)];
		for (const PrimaryTemplateInfo& info : primary_template_table()) {
			if (info.resource != name) {
				continue;
			}
			const double depth = product < kMaxProducts
				? depth_opex_factor(city.deposits[product]) : 1.0;
			return info.jobs_per_ton * info.wage
				+ info.opex_per_ton * depth;
		}
		// Sem declaracao: cai no observado (mesma razao de `labor_opex_b`).
	}
	double labor_total = 0.0;
	double operated_capacity = 0.0;
	for (const int bi : ws_.buildings_by_city[city_index]) {
		const Building& building =
			ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.output_product != product) {
			continue;
		}
		const double operating = operating_of(city, building);
		labor_total += (building.jobs * building.wage
			+ port_to_double(building.opex) * opex_factor(city, building))
			* operating;
		operated_capacity += building.capacity * building.output_scale
			* operating;
	}
	constexpr double kEps = 1e-9;
	return operated_capacity > kEps
		? labor_total / operated_capacity : 0.0;
}

double SimCore::unit_input_cost(const City& city, int product,
		PriceSource source) const {
	// `prices.cpp:147-180`: PRIMEIRO predio do produto com receita (soma dos
	// insumos por `recipe.yield`); se nao houver, o primeiro com insumo unico.
	// O `break` depois da receita e' intencional e identico ao legado.
	double unit_input_cost = 0.0;
	std::size_t city_index = 0;
	if (!city_index_of(ws_, city, city_index)) {
		return 0.0;
	}
	const std::vector<std::vector<double>>& open = open_prices();
	const bool has_open = city_index < open.size();
	for (const int bi : ws_.buildings_by_city[city_index]) {
		const Building& building =
			ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.output_product != product) {
			continue;
		}
		if (building.recipe >= 0
				&& building.recipe < static_cast<int>(ws_.recipes.size())) {
			const Recipe& recipe =
				ws_.recipes[static_cast<std::size_t>(building.recipe)];
			if (recipe.yield > 0.0) {
				for (int slot = 0; slot < recipe.input_count; ++slot) {
					const int input = recipe.inputs[slot];
					if (input < 0 || input >= ws_.products) {
						continue;
					}
					double price = market_price(city, input);
					if (source == PriceSource::OpenSnapshot && has_open
							&& static_cast<std::size_t>(input)
								< open[city_index].size()) {
						price = open[city_index][static_cast<std::size_t>(input)];
					}
					unit_input_cost += recipe.input_qty[slot] / recipe.yield
						* price;
				}
			}
			break;
		}
		if (building.input_product >= 0
				&& building.input_product < ws_.products) {
			double price = market_price(city, building.input_product);
			if (source == PriceSource::OpenSnapshot && has_open
					&& static_cast<std::size_t>(building.input_product)
						< open[city_index].size()) {
				price = open[city_index][
					static_cast<std::size_t>(building.input_product)];
			}
			unit_input_cost = price * building.input_per_output;
			break;
		}
	}
	return unit_input_cost;
}

double SimCore::building_unit_labor_opex(const City& city,
		const Building& building, LaborCostSource source) const {
	if (source == LaborCostSource::LegacyNominal) {
		// `production.cpp:183-185`: predio, capacidade do predio, folha
		// observada. Mesma expressao e mesma ordem.
		return building.capacity > 0.0
			? (building.workers * building.wage
				+ port_to_double(building.opex)) / building.capacity : 0.0;
	}
	const double operating = operating_of(city, building);
	const double operated_capacity =
		building.capacity * building.output_scale * operating;
	if (!(operated_capacity > 1e-9)) {
		return 0.0;
	}
	return (building.jobs * building.wage
		+ port_to_double(building.opex) * opex_factor(city, building))
		* operating / operated_capacity;
}

double SimCore::building_unit_input_cost(const City& city,
		const Building& building, int recipe_index, double out_yield,
		PriceSource source) const {
	std::size_t city_index = 0;
	const bool has_city = city_index_of(ws_, city, city_index);
	const std::vector<std::vector<double>>& open = open_prices();
	const bool has_open = has_city && city_index < open.size();
	double unit_input_cost = 0.0;
	if (recipe_index >= 0
			&& recipe_index < static_cast<int>(ws_.recipes.size())) {
		const Recipe& recipe =
			ws_.recipes[static_cast<std::size_t>(recipe_index)];
		if (out_yield > 0.0) {
			for (int slot = 0; slot < recipe.input_count; ++slot) {
				const int input = recipe.inputs[slot];
				if (input < 0 || input >= ws_.products) {
					continue;
				}
				double price = market_price(city, input);
				if (source == PriceSource::OpenSnapshot && has_open
						&& static_cast<std::size_t>(input)
							< open[city_index].size()) {
					price = open[city_index][static_cast<std::size_t>(input)];
				}
				unit_input_cost += recipe.input_qty[slot] / out_yield
					* price;
			}
		}
		return unit_input_cost;
	}
	if (building.input_product >= 0
			&& building.input_product < ws_.products) {
		double price = market_price(city, building.input_product);
		if (source == PriceSource::OpenSnapshot && has_open
				&& static_cast<std::size_t>(building.input_product)
					< open[city_index].size()) {
			price = open[city_index][
				static_cast<std::size_t>(building.input_product)];
		}
		unit_input_cost = price * building.input_per_output;
	}
	return unit_input_cost;
}

double SimCore::building_unit_byproduct_revenue(const City& city,
		const Building& building, int recipe_index, double out_yield,
		PriceSource source) const {
	// `production.cpp:289-310` (F0/M3): a margem soma a receita de
	// co-produto; o preco sem mercado cai no MESMO base do `pick_recipe`.
	double unit_byproduct_revenue = 0.0;
	if (recipe_index < 0
			|| recipe_index >= static_cast<int>(ws_.recipes.size())
			|| !(out_yield > 0.0)) {
		return 0.0;
	}
	const Recipe& recipe =
		ws_.recipes[static_cast<std::size_t>(recipe_index)];
	std::size_t city_index = 0;
	const bool has_city = city_index_of(ws_, city, city_index);
	const std::vector<std::vector<double>>& open = open_prices();
	const bool has_open = has_city && city_index < open.size();
	for (int slot = 0; slot < recipe.byproduct_count; ++slot) {
		const int product = recipe.byproducts[slot];
		if (product < 0 || product >= ws_.products) {
			continue;
		}
		double price = market_price(city, product);
		if (source == PriceSource::OpenSnapshot && has_open
				&& static_cast<std::size_t>(product)
					< open[city_index].size()) {
			price = open[city_index][static_cast<std::size_t>(product)];
		}
		if (price <= 0.0) {
			price = base_price(product);
		}
		unit_byproduct_revenue += eff::byproduct_yield(ws_, building, recipe,
			slot) / out_yield * price;
	}
	return unit_byproduct_revenue;
}

UnitCostParts SimCore::unit_cost_parts(const City& city, int product,
		PriceSource price_source, LaborCostSource labor_source) const {
	UnitCostParts parts;
	parts.labor_opex = unit_labor_opex(city, product, labor_source);
	parts.input = unit_input_cost(city, product, price_source);
	std::size_t city_index = 0;
	double power_value = 0.0;
	double power_capacity = 0.0;
	if (city_index_of(ws_, city, city_index)) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.output_product != product) {
				continue;
			}
			parts.capacity += building.capacity;
			if (building.recipe >= 0 || building.input_product >= 0) {
				parts.industrial = true;
				// T2 (`power_bybuilding` ON): energia do produto pela media
				// ponderada por capacidade dos predios (§4.1); OFF mantem a
				// conta city-wide de hoje.
				if (ws_.power_bybuilding) {
					const double capacity =
						std::max(0.0, building.capacity);
					power_value += capacity
						* building.power_cost_share * base_price(product);
					power_capacity += capacity;
				}
			}
		}
	}
	if (!parts.industrial) {
		parts.power = 0.0;
	} else if (ws_.power_bybuilding) {
		parts.power = power_capacity > 1e-12
			? power_value / power_capacity : 0.0;
	} else {
		parts.power = city.power_cost_per_value * base_price(product);
	}
	return parts;
}

double SimCore::unit_variable_cost(const City& city, int product,
		PriceSource price_source, LaborCostSource labor_source) const {
	// Ordem de soma de `prices.cpp:181-183` (labor + input + power).
	const UnitCostParts parts =
		unit_cost_parts(city, product, price_source, labor_source);
	return parts.labor_opex + parts.input + parts.power;
}

double SimCore::unit_operated_capacity(const City& city, int product) const {
	// D2 (§2.1): mesma soma do diagnostico (`operating_sum` ponderado pela
	// capacidade). `operating_of` no default reproduz a lambda de labor.cpp
	// (hibernada opera 0; entressafra com plano opera 0; mina no piso do
	// estagio opera 5%).
	std::size_t city_index = 0;
	if (!city_index_of(ws_, city, city_index)) {
		return 0.0;
	}
	double operated = 0.0;
	for (const int bi : ws_.buildings_by_city[city_index]) {
		const Building& building =
			ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.output_product != product) {
			continue;
		}
		operated += building.capacity * building.output_scale
			* operating_of(city, building);
	}
	return operated;
}

PriceFloorTarget SimCore::floor_price_target(const City& city, int product,
		const UnitCostParts& parts, double markup) const {
	PriceFloorTarget out;
	// Ordem de soma do piso (`prices.cpp`: labor + input + power).
	out.var_unit = parts.labor_opex + parts.input + parts.power;
	out.operated_capacity = unit_operated_capacity(city, product);
	// D12/N1: os dois gatilhos publicados como `no_operated_capacity` e
	// `no_cost_floor`; as funcoes sao as mesmas do diagnostico.
	out.no_operated_capacity = !has_operated_capacity(out.operated_capacity);
	out.no_cost_floor = !has_cost_floor(out.var_unit);
	out.frozen = out.no_operated_capacity || out.no_cost_floor;
	if (product < 0 || product >= ws_.products) {
		return out;
	}
	const Market& market = city.markets[product];
	// D12: congelado mantem o preco ANTERIOR, sem ×(1+markup).
	out.target = out.frozen ? market.price
		: out.var_unit * (1.0 + markup);
	// D13/D11: teto da concorrencia importada = REFERENCIA DE ORIGEM (ancora +
	// tarifa, SEM frete); nao e' o custo entregue/CIF. No congelado derruba ate
	// a referencia; no normal nunca abaixo do custo variavel (o piso continua
	// sendo o custo).
	const double origin_reference = city.import_price[product];
	if (origin_reference > 0.0 && city.imported[product] > 0.0
			&& origin_reference < out.target) {
		out.target = out.frozen ? origin_reference
			: std::max(origin_reference, out.var_unit);
	}
	return out;
}

void SimCore::set_prices_rework(const PricesRework& flags) {
	// R4a: `floor_cost` e' lida por `prices.cpp` (piso) e `production.cpp`
	// (corte por margem); as demais flags seguem reservadas/publicadas.
	ws_.prices_rework = flags;
}

void SimCore::set_people_rework(const PeopleRework& flags) {
	// R5a: o estado efetivo das flags de pessoas. Um mundo sem definitions
	// fica com `PeopleRework{}` (OFF compilado) e, sem `cohorts`, nenhum pool
	// aloca celula: save e trajetoria continuam os de antes.
	ws_.people_rework = flags;
}

void SimCore::set_basket_split(bool on) {
	// R6a: configuracao de fluxo diario, nunca serializada. OFF = caminho
	// antigo de `phase_income` intocado.
	ws_.basket_split = on;
}

void SimCore::set_basket_reanchor(bool on) {
	// ESCALA §13.10/§13.11: configuracao de fluxo diario (nao serializada).
	// So' age com `day0_realistic` ON (o loader garante); OFF = caminho
	// legado de `allocate_maslow` intocado.
	ws_.basket_reanchor = on;
}

} // namespace ogs
