// ESCALA §17 (G2) — aplicacao do planejamento do dia 0 da industria de bens.
//
// O planejamento e' puro (`sim/goods_seed.*`); aqui ele e' aplicado ao
// WorldState: estoque de abertura dos primarios e predios-semeados (icônicas
// individuais e cauda agregada cidade x categoria, `aggregate_count`). Nada
// debita orcamento nem credita obra (`funding none`, ativo herdado). So' roda
// com `rework.day0_goods` ON + `day0_realistic` ON, em mundo NOVO e uma vez.
#include "sim/goods_seed.h"

#include "sim/agriculture_demand.h"
#include "sim/services_demand.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/urban_land.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>

namespace ogs {

namespace {

int product_index(const WorldState& ws, const std::string& id) {
	for (std::size_t i = 0; i < ws.product_names.size(); ++i) {
		if (ws.product_names[i] == id) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

std::string aggregate_id(const std::string& good, const std::string& city) {
	return "SEED-GOODS-AGG-" + good + "-" + city;
}

}  // namespace

void SimCore::set_day0_goods(bool on) {
	// Configuracao de mundo novo; desligar depois do mundo nao apaga o
	// estado (o save e' a verdade) e apenas impede uma nova semeadura.
	ws_.day0_goods = on;
	if (!on) {
		ws_.day0_goods_seeded = false;
	}
}

void SimCore::seed_goods_day0() {
	if (!ws_.day0_goods || ws_.day0_goods_seeded) {
		return;
	}
	if (!ws_.day0_realistic || !ws_.world_mode) {
		ws_.day0_config_note = "day0_goods exige day0_realistic + world_mode";
		return;
	}
	if (!ws_.goods_production.loaded) {
		ws_.day0_config_note =
			"no_data: goods_production_2026.json ausente/vazio";
		return;
	}
	// B_n (§13.10) por nacao a partir da renda/comida JA' semeadas no dia 0.
	// `rent` fica 0 no seed (aluguel so' existe depois do tick); o cap do
	// `basket_anchor` usa food + budget, entao o alvo nao estoura a renda.
	std::map<std::string, double> nation_value;
	for (const City& city : ws_.cities) {
		const double income = std::max(0.0, city.day0_household_income);
		if (income <= 1e-9) {
			continue;
		}
		const double food = std::max(0.0, city.day0_food_spend_value);
		const double budget = std::max(0.0, income - food);
		const double t = nation_food_share(city);
		const double sigma = nation_service_share(city);
		const services_demand::BasketAnchorPlan anchor =
			services_demand::basket_anchor(food, 0.0, sigma, t, budget);
		if (!anchor.valid || anchor.goods_target <= 1e-9) {
			continue;
		}
		nation_value[city.nation] += anchor.goods_target;
	}
	if (nation_value.empty()) {
		ws_.day0_config_note = "no_data: B_n zerado (renda/comida do dia 0)";
		return;
	}
	// Solo IND disponivel (trabalhadores) por cidade. Sem o mapa de solo
	// carregado, o planejador usa o teto ILO como limite (nunca solo gratis).
	std::map<std::string, double> land_room;
	if (!ws_.land.empty() && ws_.land.size() == ws_.cities.size()) {
		for (std::size_t city_index = 0; city_index < ws_.cities.size();
				++city_index) {
			const double capacity = urban_land::zone_capacity_for(
				ws_, city_index, ZONE_IND);
			const double usage = urban_land::zone_usage(
				ws_, city_index, ZONE_IND);
			land_room[ws_.cities[city_index].id] =
				std::max(0.0, capacity - usage);
		}
	}
	const goods_seed::Plan plan = goods_seed::plan(
		ws_, ws_.goods_production, nation_value, land_room);
	if (!plan.valid) {
		ws_.day0_config_note = plan.error.empty()
			? "no_data: plano de bens vazio" : plan.error;
		ws_.day0_goods_seeded = true;
		return;
	}
	// Executa na ordem do plano (insumos antes dos pais).
	std::map<std::pair<std::string, int>, std::size_t> aggregate_index;
	int icon_serial = 0;
	for (const goods_seed::Row& row : plan.rows) {
		if (row.city.empty() || row.product < 0 || row.product >= ws_.products) {
			continue;
		}
		const auto city_it = std::find_if(ws_.cities.begin(), ws_.cities.end(),
			[&row](const City& city) { return city.id == row.city; });
		if (city_it == ws_.cities.end()) {
			continue;
		}
		City& city = *city_it;
		if (row.kind == goods_seed::RowKind::Stock) {
			if (row.product >= 0 && row.product < kMaxProducts) {
				city.markets[row.product].stock += std::max(0.0, row.stock);
			}
			continue;
		}
		if (row.recipe < 0 && !row.root) {
			continue;
		}
		const Recipe* recipe = nullptr;
		if (row.recipe >= 0) {
			if (row.recipe >= static_cast<int>(ws_.recipes.size())) {
				continue;
			}
			recipe = &ws_.recipes[static_cast<std::size_t>(row.recipe)];
		}
		const bool aggregate = row.kind == goods_seed::RowKind::Aggregate;
		if (aggregate && recipe != nullptr) {
			const std::pair<std::string, int> key{row.city, row.product};
			const auto found = aggregate_index.find(key);
			if (found != aggregate_index.end()) {
				Building& building = ws_.buildings[found->second];
				building.capacity += row.capacity;
				building.jobs += row.jobs;
				building.aggregate_count += row.count;
				building.capital_per_capacity = std::max(
					building.capital_per_capacity,
					recipe->capital_per_capacity);
				continue;
			}
		}
		Building building;
		building.id = aggregate
			? aggregate_id(row.good, row.city)
			: "SEED-GOODS-ICON-" + row.good + "-" + row.nation + "-"
				+ std::to_string(icon_serial++);
		building.city = row.city;
		building.kind = 0;
		building.resource = row.good;
		building.owner = "private";
		building.input_product = -1;
		building.output_product = row.product;
		building.recipe = row.recipe;
		building.capacity = std::max(0.0, row.capacity);
		building.input_per_output = 0.0;
		if (row.root) {
			// §17.12 leva A (candidata 2): lavoura/mina da raiz. Ativo herdado
			// do dia 0 como as demais linhas do seed; a engenharia
			// (empregos/salario/opex) vem da tabela unica dos primarios.
			building.capital_per_capacity = kCapitalPerCapacity;
			building.jobs = std::max(0.0, row.jobs);
			building.aggregate_count = std::max(0.0, row.count);
			building.wage = std::max(0.0, row.wage);
			building.opex = port_to_money(std::max(0.0, row.opex));
		} else {
			building.capital_per_capacity =
				std::max(1.0, recipe->capital_per_capacity);
			building.jobs = std::max(0.0, row.jobs);
			building.aggregate_count = aggregate ? std::max(0.0, row.count) : 0.0;
			building.wage = 0.0;
			building.opex = Money{};
			for (int level = 0; level < kEducationLevels; ++level) {
				building.education_mix[level] = recipe->education_mix[level];
			}
		}
		// Ativo herdado do dia 0: maduro, sem rampa e sem carencia de
		// falencia (mesmo tratamento do bootstrap `funding none`).
		building.production_efficiency = 1.0;
		building.efficiency_days = 9999;
		building.equipment = 1.0;
		building.equipment_active = true;
		building.ramp_days = 0;
		// §17.2.6: `strategic` e' muleta declarada so' da icônica (categoria
		// ainda sem demanda realizada), com data para morrer. A cauda
		// agregada e a cadeia de insumos NAO sao estrategicas.
		building.strategic = row.iconic;
		const std::size_t building_index = ws_.buildings.size();
		ws_.buildings.push_back(std::move(building));
		const std::size_t city_index = static_cast<std::size_t>(
			&city - ws_.cities.data());
		if (city_index < ws_.buildings_by_city.size()) {
			ws_.buildings_by_city[city_index].push_back(
				static_cast<int>(building_index));
		}
		// §17.12 leva A: mina da raiz entra no fluxo de estagio da jazida
		// (mesmo contrato de `action_build`); sem jazida rastreada a extracao
		// segue ilimitada como no caminho legado.
		if (row.root && SimCore::is_mine_building(city,
				ws_.buildings[building_index])) {
			SimCore::set_mine_stage(city, ws_.buildings[building_index], 0);
		}
		if (aggregate) {
			aggregate_index[{row.city, row.product}] = building_index;
		}
	}
	// §17.16 (fecho da Parte E) — BOOTSTRAP DO FERTILIZANTE. O análogo do
	// estoque de abertura dos insumos (§17.2.5): a MESMA quantidade de dias
	// (`goods_seed::day0_input_stock_days`) aplicada ao fluxo diário da
	// lavoura — nunca o lote inteiro da primeira janela. O lote inteiro
	// pré-posicionado na cidade do consumidor (77,6% do consumo anual)
	// substituía meses de compra de comércio e cegava `coverage`/C-REOPEN
	// (achado do gate 90 d da Parte E). A indústria de fertilizante é semeada
	// pela fechadura transitiva acima (demanda de seed do plano).
	{
		const std::vector<double> bootstrap =
			agriculture_fertilizer_bootstrap(ws_);
		const std::size_t n_products = static_cast<std::size_t>(
			std::max(0, ws_.products));
		double bootstrap_t = 0.0;
		if (n_products > 0 && !bootstrap.empty()
				&& bootstrap.size() == ws_.cities.size() * n_products) {
			for (std::size_t ci = 0; ci < ws_.cities.size(); ++ci) {
				for (std::size_t product = 0; product < n_products;
						++product) {
					const double tons = bootstrap[ci * n_products + product];
					if (!(tons > 0.0)) {
						continue;
					}
					ws_.cities[ci].markets[product].stock += tons;
					bootstrap_t += tons;
				}
			}
		}
		ws_.day0_goods_report.fertilizer_bootstrap_t = bootstrap_t;
	}
	// Publica o relatorio (§17.2): icônicas, cauda, cobertura e cortes.
	ws_.day0_goods_report.enabled = true;
	ws_.day0_goods_report.seeded = true;
	ws_.day0_goods_report.source = "goods_production_2026";
	ws_.day0_goods_report.target_value = plan.target_value;
	ws_.day0_goods_report.seed_value = plan.seed_value;
	ws_.day0_goods_report.icons = plan.icons;
	ws_.day0_goods_report.aggregates = plan.aggregates;
	ws_.day0_goods_report.icon_capacity = plan.icon_capacity;
	ws_.day0_goods_report.aggregate_capacity = plan.aggregate_capacity;
	ws_.day0_goods_report.firm_count = plan.aggregate_count;
	ws_.day0_goods_report.shortfall_land = plan.shortfall_land;
	ws_.day0_goods_report.shortfall_jobs = plan.shortfall_jobs;
	ws_.day0_goods_report.shortfall_cap16 = plan.shortfall_cap16;
	ws_.day0_goods_report.cap_16 = plan.cap_16;
	ws_.day0_goods_report.cap_16_available = plan.cap_16_available;
	ws_.day0_goods_report.cap_16_source = plan.cap_16_source;
	ws_.day0_goods_report.icon_capped_share = plan.icon_capped_share;
	ws_.day0_goods_report.root_capacity = plan.root_capacity;
	ws_.day0_goods_report.roots = static_cast<double>(plan.root_rows);
	ws_.day0_goods_report.root_local_t = plan.root_local_t;
	ws_.day0_goods_report.root_data_t = plan.root_data_t;
	ws_.day0_goods_report.root_imported_t = plan.root_imported_t;
	ws_.day0_goods_report.root_local_by_good = plan.root_local_by_good;
	ws_.day0_goods_report.root_data_by_good = plan.root_data_by_good;
	ws_.day0_goods_report.root_imported_by_good = plan.root_imported_by_good;
	for (const goods_seed::CategoryReport& report : plan.categories) {
		ws_.day0_goods_report.coverage[report.id] = report.icon_share;
	}
	ws_.day0_goods_seeded = true;
	// Sinaliza a prefeitura nas cidades cujo alvo nao coube na zona IND.
	for (const auto& row : plan.shortfall_land_by_city) {
		if (row.second <= 1e-9) {
			continue;
		}
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			if (ws_.cities[index].id == row.first
					&& index < ws_.land.size()) {
				urban_land::signal_zone_demand(ws_.land[index], ZONE_IND);
				break;
			}
		}
	}
}

}  // namespace ogs
