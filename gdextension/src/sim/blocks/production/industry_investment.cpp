// FB b2 (rework.investment_endogenous + sub-chave `industry`) - circuito de
// capital INDUSTRIAL. A regra pura/testavel esta em `investment_industry.h`;
// este TU e' a integracao com o dia (observacao do livro, fechamento mensal,
// funding e obra/rampa existentes).
//
// OFF (flag mestra ou sub-chave) nao executa nenhuma linha daqui: os chamadores
// so' entram com as duas ligadas e o mundo fica byte-identico aos pins.
// F5 (blocos): `set_investment_industry`/`phase_plant_maintenance` vivem
// em `blocks/production/plant_maintenance.cpp` e o helper compartilhado
// `industry_capital_per_capacity` em
// `blocks/production/production_internal.h`.
#include "../../sim_core.h"

#include "../../bank.h"
#include "../../crisis.h"
#include "../../goods_seed.h"
#include "../../investment_endogenous.h"
#include "../../investment_industry.h"
#include "../../potential_demand.h"
#include "../../vehicle_inputs.h"
#include "../../sim_constants.h"
#include "../../treasury.h"
#include "production_internal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

using ogs::production_detail::industry_capital_per_capacity;

namespace ogs {
namespace {

// F9: mesmo prefixo do `crisis.cpp` (dono grupo/estrangeiro).
std::string industry_group_id(const std::string& owner) {
	static const std::string national = "national:";
	static const std::string foreign = "foreign:";
	if (owner.rfind(national, 0) == 0) {
		return owner.substr(national.size());
	}
	if (owner.rfind(foreign, 0) == 0) {
		std::string id = owner.substr(foreign.size());
		const std::size_t at = id.find('@');
		if (at != std::string::npos) {
			id = id.substr(0, at);
		}
		return id;
	}
	return {};
}

Group* industry_owner_group(WorldState& ws, const Building& building) {
	const std::string id = industry_group_id(building.owner);
	if (id.empty()) {
		return nullptr;
	}
	// F9 (perf): indice pelo `group_lookup` (id -> indice em `ws.groups`) em
	// vez da varredura linear; bounds/identidade defendem save editado.
	const auto found = ws.group_lookup.find(id);
	if (found == ws.group_lookup.end() || found->second < 0
			|| found->second >= static_cast<int>(ws.groups.size())
			|| ws.groups[static_cast<std::size_t>(found->second)].id != id) {
		return nullptr;
	}
	return &ws.groups[static_cast<std::size_t>(found->second)];
}

double industry_owner_cash(const WorldState& ws, const City& city,
		const Building& building, bool exclude_reopen_credit = false) {
	if (building.owner == "state") {
		return std::max(0.0, port_to_double(city.government_budget));
	}
	if (building.owner == "private") {
		return std::max(0.0, city.firm_liquidity());
	}
	const std::string id = industry_group_id(building.owner);
	if (id.empty()) {
		return 0.0;
	}
	const auto found = ws.group_lookup.find(id);
	if (found == ws.group_lookup.end() || found->second < 0
			|| found->second >= static_cast<int>(ws.groups.size())
			|| ws.groups[static_cast<std::size_t>(found->second)].id != id) {
		return 0.0;
	}
	// R6: investimento enxerga o caixa disponivel (descontada a reserva de
	// capital de giro); o pagador B2B segue vendo o cheio.
	const Group& group = ws.groups[static_cast<std::size_t>(found->second)];
	double cash = std::max(0.0, group.spendable_cash());
	// §12.3.6(d): manutencao e expansao nao podem desviar o caixa do credito
	// de reabertura do proprio dia (o portao de reabertura o soma de volta).
	if (exclude_reopen_credit && group.credit_reopen_day == ws.day) {
		cash = std::max(0.0, cash - std::max(0.0, group.credit_reopen_today));
	}
	return cash;
}

// §12.3.6(b): caixa do credito de CAPACIDADE concedido HOJE ao dono grupo.
// E' um contador do dia (earmark conceitual), nao uma conta nova: o portao de
// reabertura soma este valor para a reserva de giro nao capturar o dinheiro do
// emprestimo antes da reabertura.
double industry_reopen_credit_today(const WorldState& ws,
		const Building& building) {
	const std::string id = industry_group_id(building.owner);
	if (id.empty()) {
		return 0.0;
	}
	const auto found = ws.group_lookup.find(id);
	if (found == ws.group_lookup.end() || found->second < 0
			|| found->second >= static_cast<int>(ws.groups.size())
			|| ws.groups[static_cast<std::size_t>(found->second)].id != id) {
		return 0.0;
	}
	const Group& group = ws.groups[static_cast<std::size_t>(found->second)];
	return group.credit_reopen_day == ws.day
		? std::max(0.0, group.credit_reopen_today) : 0.0;
}

// §12.3.1/E3: demanda nao atendida do produto da planta somada nas cidades da
// nacao (a MESMA conta do sinal downstream: `desired - demand`).
double industry_unmet_qty(const WorldState& ws, const City& city,
		int product) {
	if (product < 0 || product >= ws.products) {
		return 0.0;
	}
	double total = 0.0;
	for (const City& other : ws.cities) {
		if (other.nation != city.nation) {
			continue;
		}
		total += std::max(0.0,
			other.markets[product].desired - other.markets[product].demand);
	}
	return total;
}

// ESCALA §17.14 (C-REOPEN): sinal downstream do dia por nacao x produto.
//
// Direto: `desired - demand` do dia > 0 (a mesma conta de `prices.cpp`; o
// campo `shortage` é zerado no início do dia e não serve na contabilidade) ou
// `input_unavailable` publicado por planta ATIVA (a falta declarada da leva 1).
// Transitivo: o sinal sobe para os insumos pela BOM — uma raiz é "ancestral"
// do produto com shortage. Pela BOM só entram as arestas da primeira receita,
// a MESMA composição do seed; a raiz declarada (`kind=raw`) não desce.
void refresh_reopen_downstream_signal(WorldState& ws) {
	ws.reopen_downstream_signal.clear();
	if (!ws.day0_goods || ws.products <= 0) {
		return;
	}
	const std::size_t products = static_cast<std::size_t>(ws.products);
	for (const City& city : ws.cities) {
		std::vector<char>& signal = ws.reopen_downstream_signal[city.nation];
		if (signal.size() != products) {
			signal.assign(products, 0);
		}
		for (std::size_t product = 0; product < products; ++product) {
			if (city.markets[product].desired
					- city.markets[product].demand > 1e-9) {
				signal[product] = 1;
			}
		}
		// R8.5: com a flag ON, o sinal de reposicao da frota tambem conta
		// como demanda real dos 3 bens de veiculo (mesma ancora derivada;
		// OFF nao chama nada).
		if (ws.fleet_replacement_signal) {
			const int fleet_products[3] = {ws.fleet_product_truck,
				ws.fleet_product_ship, ws.fleet_product_plane};
			for (int modal = 0; modal < 3; ++modal) {
				const int product = fleet_products[modal];
				if (product < 0 || product >= ws.products) {
					continue;
				}
				if (fleet_replacement_nation_product(ws, city.nation,
						product) > 0.0) {
					signal[static_cast<std::size_t>(product)] = 1;
				}
			}
		}
	}
	// R8.7 (rework.vehicle_inputs): sinal 1 nivel da frota aos insumos
	// diretos listados marca `reopen_downstream_signal` (planejamento de
	// producao/reabertura). Grade calculada uma vez; OFF nao calcula nada.
	if (ws.vehicle_inputs && ws.fleet_replacement_signal
			&& ws.fleet_acquisition && ws.fleet_entities) {
		std::vector<double> input_grid;
		vehicle_inputs::fleet_input_anchor_grid(ws, input_grid);
		const std::size_t expected = ws.cities.size()
			* static_cast<std::size_t>(ws.products);
		if (input_grid.size() == expected) {
			for (std::size_t ci = 0; ci < ws.cities.size(); ++ci) {
				std::vector<char>& signal = ws.reopen_downstream_signal[
					ws.cities[ci].nation];
				if (signal.size() != static_cast<std::size_t>(ws.products)) {
					signal.assign(static_cast<std::size_t>(ws.products), 0);
				}
				for (int product = 0; product < ws.products; ++product) {
					if (input_grid[ci * static_cast<std::size_t>(ws.products)
							+ static_cast<std::size_t>(product)] > 0.0) {
						signal[static_cast<std::size_t>(product)] = 1;
					}
				}
			}
		}
	}
	for (const Building& building : ws.buildings) {
		if (building.bankrupt || building.mothballed
				|| building.input_unavailable_product < 0
				|| building.input_unavailable_product >= ws.products) {
			continue;
		}
		const auto found = ws.city_lookup.find(building.city);
		if (found == ws.city_lookup.end()) {
			continue;
		}
		const City& city = ws.cities[static_cast<std::size_t>(found->second)];
		std::vector<char>& signal = ws.reopen_downstream_signal[city.nation];
		if (signal.size() != products) {
			signal.assign(products, 0);
		}
		signal[static_cast<std::size_t>(
			building.input_unavailable_product)] = 1;
	}
	// Arestas da BOM do produtor de cada produto (primeira receita do seed).
	std::vector<std::vector<int>> recipe_inputs(products);
	for (const Recipe& recipe : ws.recipes) {
		if (recipe.output < 0 || recipe.output >= ws.products
				|| recipe.yield <= 1e-12) {
			continue;
		}
		std::vector<int>& inputs = recipe_inputs[
			static_cast<std::size_t>(recipe.output)];
		if (!inputs.empty()) {
			continue;
		}
		for (int slot = 0; slot < recipe.input_count; ++slot) {
			const int input = recipe.inputs[slot];
			if (input >= 0 && input < ws.products) {
				inputs.push_back(input);
			}
		}
	}
	for (int round = 0; round < ws.products; ++round) {
		bool changed = false;
		for (auto& entry : ws.reopen_downstream_signal) {
			std::vector<char>& signal = entry.second;
			if (signal.size() != products) {
				continue;
			}
			for (std::size_t output = 0; output < products; ++output) {
				if (signal[output] == 0
						|| goods_seed::declared_root(
							ws, static_cast<int>(output))) {
					continue;
				}
				for (const int input : recipe_inputs[output]) {
					const std::size_t at = static_cast<std::size_t>(input);
					if (signal[at] == 0) {
						signal[at] = 1;
						changed = true;
					}
				}
			}
		}
		if (!changed) {
			break;
		}
	}
}

double industry_debit_owner(WorldState& ws, City& city, Building& building,
		double amount) {
	if (!(amount > 0.0)) {
		return 0.0;
	}
	if (building.owner == "state") {
		// B4: contador pela porta unica (ticks) - a contraparte credita o
		// MESMO valor (conservacao exata no fecho).
		return treasury::take_budget(city, amount);
	}
	if (building.owner == "private") {
		const double want = std::min(amount,
			std::max(0.0, city.firm_liquidity()));
		// D-139 (leva 1): devolve o EFETIVO (ticks) para o chamador creditar
		// exatamente o que saiu do caixa da cidade.
		return city.firm_pay(want);
	}
	Group* group = industry_owner_group(ws, building);
	if (group == nullptr) {
		return 0.0;
	}
	// R6: manutencao e investimento (os dois chamadores) so' gastam o caixa
	// disponivel; a reserva de capital de giro nao e' queimada. O teto e'
	// exatamente o que pode sair, entao o debito nunca deixa o caixa negativo.
	const double paid = std::min(amount,
		std::max(0.0, group->spendable_cash()));
	// D-139 (leva 2): devolve o EFETIVO de `pay_cash` (floor do claim/caixa).
	// Antes o `paid` NAO quantizado ia para o chamador, que creditava o servico
	// da cidade pelo valor pedido: cada manutencao/investimento de dono grupo
	// criava ate 1 tick de dinheiro na ponta da cidade.
	return group->pay_cash(paid);
}

// §12.3.1/§12.3.2 (R6): portao e dimensionamento do credito de CAPACIDADE.
// Todas as condicoes sao obrigatorias (E1 ja filtrou pelo chamador). Devolve
// true quando o emprestimo foi CONCEDIDO; a reabertura fica com o chamador,
// com o MESMO custo/demanda (nada de mercado entre o portao e a chamada).
// Recusa explicita: `refusal` recebe o motivo; nenhum emprestimo e' emitido.
bool industry_try_reopen_credit(WorldState& ws, City& city,
		Building& building, double demand, double cost, double spendable,
		std::string* refusal) {
	const auto refuse = [refusal](const char* reason) {
		if (refusal != nullptr) {
			*refusal = reason;
		}
		return false;
	};
	const Group* owner = industry_owner_group(ws, building);
	if (owner == nullptr) {
		return refuse("dono");
	}
	// E2 - a serie do sinal downstream so' existe com `day0_goods`, e o relogio
	// so' avanca com ela. Sem sinal por `reopen_signal_days` nao ha credito.
	if (!ws.day0_goods) {
		return refuse("legado");
	}
	if (building.reopen_signal_days
			< std::max(1, ws.crisis.reopen_signal_days)) {
		return refuse("sinal");
	}
	// E3 - pelo menos UM dia da propria producao operavel em falta.
	const double operable = std::max(0.0, building.capacity)
		* std::clamp(building.output_scale, 0.0, 1.0);
	if (operable <= 1e-9) {
		return refuse("capacidade");
	}
	const double unmet = industry_unmet_qty(ws, city,
		building.output_product);
	if (unmet / operable + 1e-9 < 1.0) {
		return refuse("backlog");
	}
	// Dimensionamento (§12.3.2): custo de reabertura + giro (60 d, capado por
	// 50% do ativo), descontado o caixa disponivel.
	const double daily_cost = std::max(0.0,
		port_to_double(building.opex))
		+ std::max(0.0, building.jobs) * std::max(0.0, building.wage);
	double working = std::max(0.0, ws.crisis.credit_working_days)
		* daily_cost;
	const double asset = std::max(0.0, building.capital_per_capacity)
		* std::max(0.0, building.capacity);
	working = std::min(working,
		std::max(0.0, ws.crisis.credit_asset_share) * asset);
	const double shortfall = std::max(0.0, cost - spendable);
	if (shortfall <= 1e-9) {
		return refuse("caixa");
	}
	// E5 - limite projetado: margem anualizada da capacidade que o mercado
	// pede hoje (o lucro do ultimo dia de uma hibernada e' ~0).
	const double unit = building.capacity > 1e-9
		? daily_cost / building.capacity : 0.0;
	const Market& market = city.markets[building.output_product];
	const double qty = std::min(unmet, operable);
	const double margin = std::max(0.0, market.price - unit);
	const double annual = margin * qty * bank::kDaysPerYear;
	const double limit = bank::credit_limit_for_capacity(ws, *owner, annual);
	if (limit <= 1e-9) {
		return refuse("limite");
	}
	const double requested = std::min(cost + working - spendable, limit);
	if (requested <= 1e-9) {
		return refuse("limite");
	}
	// Anti-explosao (§12.3.7): cap declarado por nacao/dia.
	ws.reopen_credit_roll_day();
	const int cap = bank::reopen_credit_max_per_nation_day(ws);
	if (ws.reopen_credit_per_nation_today[city.nation] >= cap) {
		return refuse("cap");
	}
	// Tudo ou nada (§12.3.2): `lend` recusa o emprestimo INTEIRO se o valor
	// disponivel nao cobre o custo de reabertura. Nada e' mutado na recusa.
	double granted = 0.0;
	std::string error;
	if (!bank::lend(ws, owner->id, requested, &granted, &error, &limit,
			shortfall)) {
		// §12.3.9 (R6-diag): NAO colapsar os cinco sub-motivos de `lend` num
		// contador unico "banco" (era 81,8% das recusas do gate capcred sem
		// distincao). O rotulo vem do proprio texto do `lend`; nenhuma regra
		// economica muda - so' a classificacao da recusa ja' ocorrida.
		return refuse(bank::reopen_credit_refusal_reason(error));
	}
	// A partir daqui o dinheiro existe e a reabertura e' obrigatoria (I5).
	Group* group = industry_owner_group(ws, building);
	if (group != nullptr) {
		group->credit_reopen_total += granted;
		group->credit_reopen_outstanding += granted;
		group->credit_reopen_today += granted;
		group->credit_reopen_day = ws.day;
		++group->credit_reopen_count;
	}
	// Conservacao: o M1 criado entra no fluxo bancario do dia (mesmo padrao de
	// `industry_start_project`).
	ws.bank_money_today += granted;
	ws.reopen_credit_granted += granted;
	++ws.reopen_credit_count;
	++ws.reopen_credit_per_nation_today[city.nation];
	return true;
}


int industry_inputs(const WorldState& ws, const Building& building,
		int* products, double* quantities, int max_products) {
	int count = 0;
	if (building.recipe >= 0
			&& building.recipe < static_cast<int>(ws.recipes.size())) {
		const Recipe& recipe = ws.recipes[
			static_cast<std::size_t>(building.recipe)];
		for (int slot = 0; slot < recipe.input_count
				&& count < max_products; ++slot) {
			const int product = recipe.inputs[slot];
			if (product < 0 || product >= ws.products) {
				continue;
			}
			products[count] = product;
			quantities[count] = std::max(0.0, recipe.input_qty[slot]);
			++count;
		}
		return count;
	}
	if (building.input_product >= 0
			&& building.input_product < ws.products
			&& count < max_products) {
		products[count] = building.input_product;
		quantities[count] = std::max(0.0, building.input_per_output);
		++count;
	}
	return count;
}

bool industry_has_local_input(const WorldState& ws, const City& city,
		std::size_t city_index, int product) {
	if (product < 0 || product >= ws.products) {
		return true;
	}
	if (city.markets[product].stock > 1e-9) {
		return true;
	}
	// Producao possivel na propria cidade (capacidade instalada do bem ou
	// aptidao territorial para a extracao primaria).
	if (city.suitability[product] > 0.0) {
		return true;
	}
	if (city_index < ws.buildings_by_city.size()) {
		for (const int bi : ws.buildings_by_city[city_index]) {
			const Building& other =
				ws.buildings[static_cast<std::size_t>(bi)];
			if (!other.bankrupt && other.output_product == product
					&& other.capacity > 1e-9) {
				return true;
			}
		}
	}
	return false;
}

bool industry_has_import(const City& city, int product) {
	return product >= 0 && product < kMaxProducts
		&& city.import_price[product] > 1e-9;
}

double industry_unmet_share(const Market& market) {
	const double demand = std::max(market.desired, market.demand);
	return investment_endogenous::unmet_share(market.shortage, demand);
}

bool industry_has_downstream(const WorldState& ws, const City& city,
		std::size_t city_index, int product) {
	if (product < 0 || product >= ws.products) {
		return false;
	}
	if (std::max(city.markets[product].desired,
			city.markets[product].demand) > 1e-9) {
		return true;
	}
	if (city_index < ws.buildings_by_city.size()) {
		for (const int bi : ws.buildings_by_city[city_index]) {
			const Building& other =
				ws.buildings[static_cast<std::size_t>(bi)];
			if (other.bankrupt) {
				continue;
			}
			int products[kMaxRecipeInputs] = {};
			double quantities[kMaxRecipeInputs] = {};
			const int count = industry_inputs(ws, other, products, quantities,
				kMaxRecipeInputs);
			for (int slot = 0; slot < count; ++slot) {
				if (products[slot] == product) {
					return true;
				}
			}
		}
	}
	return false;
}

void industry_note(City& city, investment_endogenous::Reject reason) {
	using R = investment_endogenous::Reject;
	switch (reason) {
		case R::kNoData:
			++city.industry_diag_no_data;
			break;
		case R::kNoInput:
			++city.industry_diag_no_input;
			break;
		case R::kNoImport:
			++city.industry_diag_no_import;
			break;
		case R::kNoDownstream:
			++city.industry_diag_no_downstream;
			break;
		case R::kUnmetLow:
			++city.industry_diag_unmet_low;
			break;
		case R::kMarginLow:
			++city.industry_diag_margin_low;
			break;
		case R::kAffordableLow:
			++city.industry_diag_affordable_low;
			break;
		case R::kQueueFull:
			++city.industry_diag_queue_full;
			break;
		case R::kBudgetLow:
			++city.industry_diag_budget_low;
			break;
		case R::kIdleHibernate:
			++city.industry_diag_idle_hibernate;
			break;
		case R::kNone:
		case R::kNoLand:
		case R::kDailyCap:
		case R::kSectorCap:
			break;
	}
}

} // namespace

void SimCore::industry_investment_observe(City& city) {
	if (!ws_.investment_endogenous
			|| !ws_.investment_endogenous_industry) {
		return;
	}
	if (city.industry_investment_day < 0) {
		city.industry_investment_day = ws_.day;
	}
	if (ws_.investment_industry_day < 0) {
		ws_.investment_industry_day = ws_.day;
	}
	// ESCALA §17.14 (C-REOPEN): o sinal downstream do dia é reconstruído uma
	// vez (a contabilidade roda cidade a cidade, depois dos preços e da
	// produção do dia). Runtime puro; nada vai ao save.
	if (ws_.day0_goods && ws_.reopen_downstream_signal_day != ws_.day) {
		refresh_reopen_downstream_signal(ws_);
		ws_.reopen_downstream_signal_day = ws_.day;
	}
	const std::size_t city_index =
		static_cast<std::size_t>(&city - ws_.cities.data());
	if (city_index >= ws_.buildings_by_city.size()) {
		return;
	}
	for (const int bi : ws_.buildings_by_city[city_index]) {
		Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.bankrupt) {
			continue;
		}
		// §17.14 (C-REOPEN): relógio DIÁRIO da hibernada pelo sinal downstream
		// do produto (o sinal de preço próprio fica no caminho legado do
		// `crisis.cpp`, que não roda com a sub-chave industrial ON). O
		// fechamento mensal reabre quando o relógio atinge
		// `ws_.crisis.reopen_signal_days` e o dono paga o C6.
		if (ws_.day0_goods && building.mothballed
				&& building.hibernated_by_b2
				&& building.output_product >= 0
				&& building.output_product < ws_.products) {
			bool signaled = false;
			const auto found =
				ws_.reopen_downstream_signal.find(city.nation);
			if (found != ws_.reopen_downstream_signal.end()
					&& static_cast<std::size_t>(building.output_product)
						< found->second.size()) {
				signaled = found->second[static_cast<std::size_t>(
					building.output_product)] != 0;
			}
			building.reopen_signal_days = signaled
				? building.reopen_signal_days + 1 : 0;
		}
		const double costs = port_to_double(building.paid_wages)
			+ port_to_double(building.paid_opex)
			+ port_to_double(building.input_value)
			+ building.maintenance_cost_today;
		const double owner_cash = industry_owner_cash(ws_, city, building);
		const double headroom = investment_industry::book_headroom(
			costs, port_to_double(building.revenue), owner_cash);
		city.industry_t16_headroom = headroom;
		if (!investment_industry::book_within_revenue_cash(costs,
				port_to_double(building.revenue), owner_cash)) {
			++city.industry_t16_violations;
		}
		const double sample = investment_endogenous::margin_sample(
			port_to_double(building.revenue),
			port_to_double(building.paid_wages),
			port_to_double(building.input_value),
			port_to_double(building.paid_opex), building.maintenance_cost_today);
		if (std::isfinite(sample)) {
			if (building.margin_obs == 0) {
				building.margin_ema = sample;
			} else {
				building.margin_ema = investment_endogenous::ema_step(
					building.margin_ema, sample,
					kIndustryInvestmentEmaAlpha);
			}
			if (building.margin_obs < kIndustryInvestmentMinObs) {
				++building.margin_obs;
			}
			building.margin_last_day = ws_.day;
		}
		// D-FB2-03: livro do mes da INDUSTRIA (positivo ou negativo; o
		// orcamento mensal usa max(0, profit_month)).
		if (investment_industry::is_industrial(building)) {
			city.industry_profit_month += port_to_double(building.profit);
		}
		// D-FB2-09/D-083: ociosidade de mina sem trabalhador entra no caminho
		// ociosidade -> hibernacao ANTES do relogio de falencia D-126.
		if (!building.mothballed && building.ramp_days <= 0
				&& building.transition_days <= 0) {
			// §17.14 (C-IDLE-STOCK): a mina que VENDE do estoque nao e'
			// ociosa. O alvo de producao zera quando
			// `stock > sold_prev * (cover + 1/recovery)` (mesma formula de
			// production.cpp), mas a planta continua atendendo o mercado com
			// o proprio estoque. Sem esta excecao, 30 d vendendo do estoque
			// levam ao mothball falso (D-083/B2).
			bool selling_from_stock = false;
			if (ws_.day0_goods
					&& investment_industry::is_industrial(building) == false
					&& SimCore::is_mine_building(city, building)
					&& building.output_product >= 0
					&& building.output_product < ws_.products) {
				const Market& market =
					city.markets[building.output_product];
				const double sold_prev = market.sold_prev;
				const double recovery = ws_.inventory_recovery;
				const double cover = ws_.inventory_cover_days;
				if (sold_prev > 1e-9 && recovery > 1e-9 && cover > 0.0) {
					const double target_zero_at =
						sold_prev * (cover + 1.0 / recovery);
					selling_from_stock =
						market.stock > target_zero_at + 1e-9;
				}
			}
			const bool idle = (building.workers <= 1e-9
				|| building.utilization <= 1e-9) && !selling_from_stock;
			// §17.16 (fecho): a mina com demanda downstream ALCANCAVEL na
			// nacao nao esta' morrendo. O sinal e' o mesmo do C-REOPEN
			// (`reopen_downstream_signal`, §17.14): shortage/`desired` real do
			// dia propagado pela BOM. Sem downstream (o controle do teste
			// C-DERIVED-DEMAND) o sinal e' zero e a mina hiberna como antes.
			bool demanded_today = false;
			if (ws_.day0_goods && building.output_product >= 0
					&& building.output_product < ws_.products) {
				const auto signal_found =
					ws_.reopen_downstream_signal.find(city.nation);
				if (signal_found != ws_.reopen_downstream_signal.end()
						&& static_cast<std::size_t>(
							building.output_product)
							< signal_found->second.size()) {
					demanded_today = signal_found->second[
						static_cast<std::size_t>(
							building.output_product)] != 0;
				}
			}
			building.idle_days = idle ? building.idle_days + 1 : 0;
			if (!demanded_today
					&& investment_industry::is_industrial(building) == false
					&& SimCore::is_mine_building(city, building)
					&& investment_industry::idle_should_hibernate(
						building.idle_days)) {
				if (crisis::mothball(ws_, *this, city.id, building.id,
						nullptr)) {
					building.hibernated_by_b2 = true;
					++city.industry_diag_idle_hibernate;
				}
			}
		} else if (!building.mothballed) {
			building.idle_days = 0;
		}
	}
}

void SimCore::industry_investment_monthly(City& city) {
	if (!ws_.investment_endogenous
			|| !ws_.investment_endogenous_industry) {
		return;
	}
	if (city.industry_investment_day < 0) {
		city.industry_investment_day = ws_.day;
	}
	if (ws_.investment_industry_day < 0) {
		ws_.investment_industry_day = ws_.day;
	}
	const std::size_t city_index =
		static_cast<std::size_t>(&city - ws_.cities.data());
	if (city_index >= ws_.buildings_by_city.size()) {
		return;
	}
	const std::vector<int>& indexes = ws_.buildings_by_city[city_index];
	// R8.5: ancora da frota da cidade (vetor zero com a flag OFF; leitura pura
	// da mesma derivacao do potential_demand). O(1) para os bens sem sinal.
	std::vector<double> fleet_anchor;
	if (ws_.fleet_replacement_signal) {
		fleet_replacement_city_anchor(ws_, static_cast<int>(city_index),
			fleet_anchor);
		// R8.7 (rework.vehicle_inputs): soma o sinal 1 nivel dos insumos
		// diretos listados a mesma ancora da cidade; OFF nao calcula.
		if (ws_.vehicle_inputs) {
			std::vector<double> input_anchor;
			vehicle_inputs::fleet_input_city_anchor(ws_,
				static_cast<int>(city_index), input_anchor);
			if (fleet_anchor.size() < input_anchor.size()) {
				fleet_anchor.resize(input_anchor.size(), 0.0);
			}
			for (std::size_t index = 0; index < input_anchor.size();
					++index) {
				fleet_anchor[index] += input_anchor[index];
			}
		}
	}

	// D-139 (leva 4): marcos EXATOS (int64) do fechamento industrial, para
	// localizar qual sub-bloco nao fecha a troca de dinheiro (so' leitura).
	const bool ind_trace = std::getenv("OGS_ACCOUNTING_TRACE") != nullptr;
	const auto ind_mark = [&](const char* mark) {
		if (!ind_trace) {
			return;
		}
		std::fprintf(stdout,
			"[ind-mark] day=%d city=%s mark=%s ticks=%lld\n",
			ws_.day, city.id.c_str(), mark,
			static_cast<long long>(audit_money_ticks(false).ticks));
	};

	// 1. Depreciacao e manutencao (D-FB2-07). A baixa e' contabil (nao e'
	// dinheiro); a manutencao paga sai do caixa do dono e vira receita de
	// servico (conservada). Sem caixa, o ativo decai 2x e acumula loss_days.
	city.industry_depreciation_month = 0.0;
	city.industry_capital_stock = 0.0;
	for (const int bi : indexes) {
		Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.bankrupt) {
			continue;
		}
		const double cpc = industry_capital_per_capacity(ws_, building);
		if (cpc <= 0.0 || building.capacity <= 1e-9) {
			continue;
		}
		// B3: a depreciacao continua em `double`; o valor de reposicao e'
		// gravado pela porta (uma quantizacao por mes de planta).
		building.capital_stock = port_to_money(
			investment_industry::capital_stock(
				port_to_double(building.capital_stock), building.capacity,
				cpc));
		const double rate = investment_industry::depreciation_rate(building);
		const double maintenance = investment_industry::maintenance_cost(
			building.capacity, cpc, rate);
		bool paid = maintenance <= 1e-9;
		if (!paid) {
			// §12.3.6(d): a manutencao nao enxerga o caixa do credito de
			// reabertura do dia (ele e' earmark da reabertura).
			const double cash = industry_owner_cash(ws_, city, building, true);
			// D-139 (leva 2): o caixa do dono chega aqui quantizado em ticks
			// (`Money`) e a manutencao carrega a fracao sub-tick do mes. O gate
			// usa a MESMA tolerancia de 1 tick da aprovacao abaixo - sem isso o
			// caixa "justo" era recusado antes mesmo do debito (a planta perdia
			// a capacidade do mes e nada era cobrado).
			if (cash + 1.0 / static_cast<double>(kMoneyScale)
					>= maintenance) {
				const double debited = industry_debit_owner(
					ws_, city, building, maintenance);
				if (ind_trace && debited > 0.0
						&& debited + 1.0 / static_cast<double>(
							kMoneyScale) < maintenance) {
					// So' o caso da borda: o efetivo ficou >= 1 tick abaixo e a
					// manutencao nao conta como paga (mas o credito acontece).
					std::fprintf(stdout,
						"[ind-maint] day=%d city=%s building=%s"
						" owner=%s maintenance=%.9f debited=%.9f\n",
						ws_.day, city.id.c_str(), building.id.c_str(),
						building.owner.c_str(), maintenance, debited);
				}
				// D-139 (leva 4): o setor recebe SEMPRE o que saiu do dono.
				// Antes, quando o efetivo ficava >= 1 tick abaixo do pedido (a
				// liquidez do grupo/dono nao cobre o claim inteiro), o credito
				// era PULADO e o debito virava dinheiro DESTRUIDO (sonda 8 d:
				// -4 ticks em LSO-MAP no dia 7, -2 em CAN-HAP no dia 8, os
				// dois no fechamento mensal industrial). A manutencao conta
				// como PAGA so' quando o efetivo cobre o pedido (mesma
				// tolerancia de 1 tick das outras portas).
				if (debited > 0.0) {
					city.service_receive(debited);
				}
				paid = debited
					+ 1.0 / static_cast<double>(kMoneyScale) >= maintenance;
			}
		}
		if (!paid && maintenance > 1e-9) {
			++building.loss_days;
		}
		// §2.1 (R6): diagnostico da cobranca e a curva DIARIA da manutencao
		// impaga (alimenta o fator de eficiencia, nao o gatilho D-126). So'
		// escreve com a flag; OFF mantem o caminho antigo sem campo novo.
		if (ws_.plant_maintenance || ws_.maintenance_efficiency) {
			building.maintenance_paid_today = paid ? maintenance : 0.0;
			if (paid) {
				building.maintenance_delinquent = false;
				building.maintenance_unpaid_days = 0;
			} else if (maintenance > 1e-9) {
				building.maintenance_delinquent = true;
				building.maintenance_unpaid_days = std::max(
					1, building.maintenance_unpaid_days);
			}
		}
		const double old_capacity = std::max(1e-9, building.capacity);
		const investment_endogenous::Depreciation depreciation =
			investment_endogenous::depreciate(building.capacity,
				port_to_double(building.capital_stock), rate,
				kIndustryInvestmentMinCapacity, paid);
		building.capacity = depreciation.capacity;
		building.capital_stock =
			port_to_money(depreciation.capital_left);
		building.jobs *= building.capacity / old_capacity;
		building.workers = std::min(building.workers, building.jobs);
		city.industry_depreciation_month += depreciation.writeoff;
		city.industry_capital_stock += building.capacity * cpc;
	}
	// A baixa do mes e' custo nao monetario: ela reduz o dividendo no proximo
	// fechamento contabil ate' ser consumida (phase_accounting).
	city.industry_depreciation_due += city.industry_depreciation_month;
	ind_mark("maintenance");

	// 2. Saida D-FB2-08: -5% por 6 meses -> encolhe 10%/mes -> hiberna/fecha
	// abaixo do piso. A divida segue com o tomador (o C6 e' quem provisiona).
	for (const int bi : indexes) {
		Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.bankrupt) {
			continue;
		}
		// k.9: cpc degenerado fica fora do bloco de depreciacao/exit.
		if (industry_capital_per_capacity(ws_, building) <= 0.0) {
			continue;
		}
		const double margin = building.margin_ema;
		if (std::isfinite(margin)
				&& margin < kIndustryInvestmentShrinkMargin) {
			++building.consecutive_loss_months;
		} else {
			building.consecutive_loss_months = 0;
		}
		if (building.consecutive_loss_months
				>= kIndustryInvestmentShrinkMonths) {
			building.shrinking = true;
		}
		if (!building.shrinking) {
			continue;
		}
		// k.1: o unico fornecedor de um bem essencial nao e' liquidado; hiberna
		// com protecao e reabre quando houver demanda.
		const Market& output_market =
			city.markets[building.output_product];
		const double output_demand = std::max(output_market.desired,
			output_market.demand);
		const bool sole_supplier = output_demand > 1e-9
			&& output_market.shortage >= output_demand * 0.999;
		const double released =
			investment_industry::shrink_building(building);
		if (released > 0.0) {
			double mix[kEducationLevels] = {};
			if (building.recipe >= 0
					&& building.recipe < static_cast<int>(
						ws_.recipes.size())) {
				const Recipe& recipe = ws_.recipes[
					static_cast<std::size_t>(building.recipe)];
				for (int level = 0; level < kEducationLevels; ++level) {
					mix[level] = recipe.education_mix[level];
				}
			} else {
				for (int level = 0; level < kEducationLevels; ++level) {
					mix[level] = building.education_mix[level];
				}
			}
			investment_endogenous::add_layoffs(city.pop, released, mix);
		}
		building.capital_stock = port_to_money(
			port_to_double(building.capital_stock)
				* (1.0 - kIndustryInvestmentShrinkRate));
		if (investment_industry::should_close(building.capacity,
				port_to_double(building.capital_stock),
				kIndustryInvestmentMinCapacity)) {
			if (building.strategic || sole_supplier) {
				crisis::mothball(ws_, *this, city.id, building.id, nullptr);
			} else {
				// D-FB2 fix: o leilao industrial tambem move dinheiro bancario
				// (os credores do vendedor sao pagos com os depositos do banco).
				// O delta tem de entrar em `bank_money_today`, como nos outros
				// callers de `auction_building`; sem isso o invariante do dia
				// acusa dinheiro nao conservado e reverte o tick.
				double bank_money_delta = 0.0;
				if (!crisis::auction(ws_, *this, city.id, building.id,
						nullptr, &bank_money_delta)) {
					// Sem comprador: `auction_building` ja' marca `bankrupt`;
					// o projeto/ativo e' removido pela regra existente do tick.
				}
				ws_.bank_money_today += bank_money_delta;
			}
		}
	}

	// 2b. Reabertura das hibernadas pelo b2 (D-083/k.1): quando ha demanda
	// insatisfeita e o dono paga o custo de reabertura do C6. A divida nunca e'
	// tocada; o capital e a eficiencia sao preservados pela hibernacao.
	//
	// §12 (R6): quem nao tem caixa para o valor CHEIO, num unico dia, entra na
	// segunda passada como candidato ao credito de CAPACIDADE (reabertura
	// financiada). O passe antigo (caixa proprio) fica intacto: com
	// `spendable_cash >= cost` nada muda (I6).
	struct CreditCandidate {
		int index = -1;
		int signal_days = 0;
		double backlog_days = 0.0;
		double cost = 0.0;
		double demand = 0.0;
		std::string id;
	};
	std::vector<CreditCandidate> credit_candidates;
	for (const int bi : indexes) {
		Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
		if (!building.mothballed || !building.hibernated_by_b2
				|| building.bankrupt) {
			continue;
		}
		const Market& market = city.markets[building.output_product];
		const double fleet_reopen_anchor =
			building.output_product >= 0
			&& building.output_product < static_cast<int>(fleet_anchor.size())
			? fleet_anchor[static_cast<std::size_t>(
				building.output_product)] : 0.0;
		const double demand = std::max(market.desired, market.demand)
			+ fleet_reopen_anchor;
		const double unit = building.capacity > 1e-9
			? (std::max(0.0, port_to_double(building.opex))
				+ std::max(0.0, building.jobs)
					* std::max(0.0, building.wage))
				/ building.capacity
			: 0.0;
		const bool price_ok = market.price > unit * 1.05 && unit > 0.0;
		// §17.14/§17.16 (C-REOPEN): o premio acompanha o porte
		// realizado/necessario (producao recente x demanda a servir), nao a
		// capacidade nominal que o P2 inflou. OFF mantem a formula legada.
		const double reopen_cost = crisis::reopen_cost(ws_, building, demand);
		// §17.14 (C-REOPEN): com `day0_goods` ON, a demanda insatisfeita do
		// produto em QUALQUER cidade da nação (ou a falta declarada por uma
		// planta ativa, propagada pela BOM) também reabre — o sinal é o
		// downstream, não só o preço/mercado local. Exige o relógio diário
		// (`reopen_signal_days`) cheio; sem isso `reopens=0` seria permanente.
		bool downstream_reopen = false;
		if (ws_.day0_goods && building.output_product >= 0) {
			const auto found = ws_.reopen_downstream_signal.find(city.nation);
			downstream_reopen = found != ws_.reopen_downstream_signal.end()
				&& static_cast<std::size_t>(building.output_product)
					< found->second.size()
				&& found->second[static_cast<std::size_t>(
					building.output_product)] != 0
				&& building.reopen_signal_days
					>= std::max(1, ws_.crisis.reopen_signal_days);
		}
		const bool own_shortage = market.shortage + fleet_reopen_anchor > 1e-9
			&& (demand > 1e-9 || price_ok);
		if (!(own_shortage || downstream_reopen)) {
			continue;
		}
		// §12.3.6(b): o caixa do credito de capacidade do dia nao pode ser
		// travado pela reserva antes da reabertura — o portao o soma.
		const double gate_cash = industry_owner_cash(ws_, city, building)
			+ industry_reopen_credit_today(ws_, building);
		// B5a: 1 tick cobre o arredondamento entre caixa (double) e o custo.
		if (gate_cash + 1.0 / static_cast<double>(kMoneyScale)
				>= reopen_cost) {
			if (crisis::reopen(ws_, *this, city.id, building.id, nullptr)) {
				building.hibernated_by_b2 = false;
			}
			continue;
		}
		// §12.3.7: ordem deterministica quando o cap aperta — relogio desc,
		// backlog desc, id da construcao (nenhum campo novo).
		const double operable = std::max(0.0, building.capacity)
			* std::clamp(building.output_scale, 0.0, 1.0);
		CreditCandidate candidate;
		candidate.index = bi;
		candidate.signal_days = building.reopen_signal_days;
		candidate.backlog_days = operable > 1e-9
			? industry_unmet_qty(ws_, city, building.output_product) / operable
			: 0.0;
		candidate.cost = reopen_cost;
		candidate.demand = demand;
		candidate.id = building.id;
		credit_candidates.push_back(std::move(candidate));
	}
	if (!credit_candidates.empty()) {
		std::stable_sort(credit_candidates.begin(), credit_candidates.end(),
			[](const CreditCandidate& left, const CreditCandidate& right) {
				if (left.signal_days != right.signal_days) {
					return left.signal_days > right.signal_days;
				}
				if (left.backlog_days != right.backlog_days) {
					return left.backlog_days > right.backlog_days;
				}
				return left.id < right.id;
			});
		for (const CreditCandidate& candidate : credit_candidates) {
			Building& building =
				ws_.buildings[static_cast<std::size_t>(candidate.index)];
			if (!building.mothballed || !building.hibernated_by_b2
					|| building.bankrupt) {
				continue;
			}
			const double spendable = industry_owner_cash(ws_, city, building);
			if (spendable + industry_reopen_credit_today(ws_, building)
					+ 1.0 / static_cast<double>(kMoneyScale) >= candidate.cost) {
				if (crisis::reopen(ws_, *this, city.id, building.id,
						nullptr)) {
					building.hibernated_by_b2 = false;
				}
				continue;
			}
			std::string refusal;
			if (!industry_try_reopen_credit(ws_, city, building,
					candidate.demand, candidate.cost, spendable, &refusal)) {
				++ws_.reopen_credit_refused[refusal];
				continue;
			}
			// I5: concedido -> reabertura obrigatoria na MESMA chamada. O
			// caixa do emprestimo ja' esta' no grupo e `crisis::reopen` ve
			// `liquid_cash` (>= spendable), entao o debito fecha exato.
			if (crisis::reopen(ws_, *this, city.id, building.id, nullptr)) {
				building.hibernated_by_b2 = false;
			} else {
				++ws_.reopen_credit_refused["sem_reabertura"];
			}
		}
	}

	// 3. Orcamento do mes (D-FB2-05/06): retencao x lucro industrial positivo.
	ind_mark("reopen");
	const double budget = investment_endogenous::monthly_budget(
		city.industry_profit_month, kIndustryInvestmentRetention);
	city.industry_profit_month = 0.0;
	city.industry_investment_budget = budget;
	double budget_remaining = budget;

	// 4. Fila/candidatos: um projeto por cidade x produto por mes, ordem
	// deterministica (score, produto, id da planta). A obra e' a expansao
	// fisica existente (`ConstructionProject`), sem sistema novo.
	struct Candidate {
		int index = -1;
		int product = -1;
		double score = 0.0;
		double capacity = 0.0;
		double capital = 0.0;
	};
	std::vector<int> queued_products;
	int in_flight = 0;
	for (const ConstructionProject& project : ws_.construction_projects) {
		if (project.city == city.id && project.industry_expansion) {
			++in_flight;
			queued_products.push_back(project.output_product);
		}
	}
	std::vector<Candidate> candidates;
	const double min_viable = std::max(kIndustryInvestmentMinCapacity,
		ws_.bootstrap.loaded ? ws_.bootstrap.capacity_min
			: kIndustryInvestmentMinCapacity);
	for (const int bi : indexes) {
		Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
		if (building.bankrupt || building.mothballed
				|| !investment_industry::is_industrial(building)) {
			continue;
		}
		const int product = building.output_product;
		if (product < 0 || product >= ws_.products) {
			industry_note(city, investment_endogenous::Reject::kNoData);
			continue;
		}
		bool already = false;
		for (const int queued : queued_products) {
			if (queued == product) {
				already = true;
				break;
			}
		}
		if (already) {
			continue;
		}
		const Market& market = city.markets[product];
		const double fleet_anchor_qty = product >= 0
			&& product < static_cast<int>(fleet_anchor.size())
			? fleet_anchor[static_cast<std::size_t>(product)] : 0.0;
		// R8.5: com a ancora da frota ON (3 bens de veiculo), a MESMA ancora
		// entra na leitura de unmet/entry_gate/project_capacity; OFF cai no
		// caminho identico (fleet_anchor_qty == 0).
		double share_unmet = 0.0;
		double effective_shortage = market.shortage;
		if (fleet_anchor_qty > 0.0) {
			const double effective_demand =
				std::max(market.desired, market.demand) + fleet_anchor_qty;
			effective_shortage = market.shortage + fleet_anchor_qty;
			share_unmet = investment_endogenous::unmet_share(
				effective_shortage, effective_demand);
		} else {
			share_unmet = industry_unmet_share(market);
		}
		int products[kMaxRecipeInputs] = {};
		double quantities[kMaxRecipeInputs] = {};
		const int input_count = industry_inputs(ws_, building, products,
			quantities, kMaxRecipeInputs);
		bool local_all = true;
		bool importable_any = false;
		bool no_import_input = false;
		for (int slot = 0; slot < input_count; ++slot) {
			const bool local = industry_has_local_input(ws_, city,
				city_index, products[slot]);
			const bool importable = industry_has_import(city, products[slot]);
			local_all = local_all && (local || importable);
			importable_any = importable_any || importable;
			if (!local && !importable) {
				no_import_input = true;
			}
		}
		if (!local_all) {
			industry_note(city, no_import_input
				? investment_endogenous::Reject::kNoInput
				: investment_endogenous::Reject::kNoImport);
			continue;
		}
		const bool downstream = fleet_anchor_qty > 0.0
			|| industry_has_downstream(ws_, city, city_index, product);
		const investment_endogenous::Reject reject =
			investment_industry::entry_gate(building.margin_ema,
				building.margin_obs, share_unmet, true, downstream);
		if (reject != investment_endogenous::Reject::kNone) {
			industry_note(city, reject);
			continue;
		}
		const double cpc = industry_capital_per_capacity(ws_, building);
		if (cpc <= 0.0) {
			industry_note(city, investment_endogenous::Reject::kNoData);
			continue;
		}
		const double affordable = budget_remaining > 1e-9
			? budget_remaining / cpc : 0.0;
		const double capacity = investment_endogenous::project_capacity(
			effective_shortage, min_viable, affordable);
		if (capacity <= 0.0) {
			industry_note(city,
				investment_endogenous::Reject::kBudgetLow);
			continue;
		}
		const double capital = capacity * cpc;
		if (capital > budget_remaining + 1e-9) {
			industry_note(city,
				investment_endogenous::Reject::kBudgetLow);
			continue;
		}
		if (static_cast<int>(queued_products.size() + candidates.size())
				>= kIndustryInvestmentQueueMax || in_flight
					>= kIndustryInvestmentQueueMax) {
			industry_note(city,
				investment_endogenous::Reject::kQueueFull);
			continue;
		}
		Candidate candidate;
		candidate.index = bi;
		candidate.product = product;
		candidate.score = (building.margin_ema
			- kIndustryInvestmentEntryMargin) * share_unmet;
		candidate.capacity = capacity;
		candidate.capital = capital;
		candidates.push_back(candidate);
	}
	std::stable_sort(candidates.begin(), candidates.end(),
		[this](const Candidate& left, const Candidate& right) {
			if (left.score != right.score) {
				return left.score > right.score;
			}
			if (left.product != right.product) {
				return left.product < right.product;
			}
			return ws_.buildings[static_cast<std::size_t>(left.index)].id
				< ws_.buildings[static_cast<std::size_t>(right.index)].id;
		});
	for (const Candidate& candidate : candidates) {
		if (static_cast<int>(queued_products.size()) >=
				kIndustryInvestmentQueueMax) {
			industry_note(city,
				investment_endogenous::Reject::kQueueFull);
			continue;
		}
		if (candidate.capital > budget_remaining + 1e-9) {
			industry_note(city,
				investment_endogenous::Reject::kBudgetLow);
			continue;
		}
		budget_remaining = std::max(0.0,
			budget_remaining - candidate.capital);
		queued_products.push_back(candidate.product);
		// A criacao da obra/funding e' feita no helper abaixo.
		industry_start_project(city, candidate.index, candidate.capacity,
			candidate.capital);
	}
	ind_mark("invest");
}

void SimCore::industry_start_project(City& city, int building_index,
		double capacity, double capital) {
	if (building_index < 0
			|| building_index >= static_cast<int>(ws_.buildings.size())
			|| capacity <= 0.0 || capital <= 0.0) {
		industry_note(city, investment_endogenous::Reject::kNoData);
		return;
	}
	Building& building =
		ws_.buildings[static_cast<std::size_t>(building_index)];
	const double cpc = industry_capital_per_capacity(ws_, building);
	if (cpc <= 0.0) {
		industry_note(city, investment_endogenous::Reject::kNoData);
		return;
	}
	const double food_reserve = city_food_reserve(city);
	const double savings_surplus = std::max(0.0,
		port_to_double(city.pop.savings) - food_reserve);
	// §12.3.6(d): a expansao do mes nao pode desviar o caixa do credito de
	// reabertura do proprio dia (earmark da reabertura).
	const double cash_available = industry_owner_cash(ws_, city, building, true);
	investment_endogenous::FundingPlan plan =
		investment_endogenous::plan_funding(capital, cash_available,
			savings_surplus);
	if (plan.credit > 1e-9) {
		const double requested = plan.credit;
		double granted = 0.0;
		std::string error;
		bool ok = false;
		if (building.owner == "private") {
			ok = crisis::borrow_city(ws_, city.id, requested, &granted,
				&error);
		} else if (building.owner != "state") {
			Group* group = industry_owner_group(ws_, building);
			if (group != nullptr) {
				ok = bank::lend(ws_, group->id, requested, &granted, &error);
			}
		}
		// B5a: o ledger grava ticks; ate' 1 tick nao e' credito parcial.
		if (!ok || granted + 1.0 / static_cast<double>(kMoneyScale) < requested) {
			// Parcial/sem credito: o dinheiro eventualmente concedido fica no
			// caixa do tomador e entra no funding do mes seguinte. Nada de
			// ativo sem custo nem reserva criada, mas o M1 concedido (se
			// houver) precisa entrar no fluxo bancario do dia - sem isso o
			// caixa do tomador sobe sem contraparte em `emission/bank_money`
			// e o invariante de conservacao acusa dinheiro criado.
			if (granted > 0.0) {
				ws_.bank_money_today += granted;
			}
			industry_note(city,
				investment_endogenous::Reject::kAffordableLow);
			return;
		}
		plan.credit = granted;
		ws_.bank_money_today += granted;
	}
	const double owner_debit = plan.cash + plan.credit;
	const double paid = industry_debit_owner(ws_, city, building,
		owner_debit);
	if (paid + 1.0 / static_cast<double>(kMoneyScale) < owner_debit) {
		if (std::getenv("OGS_ACCOUNTING_TRACE") != nullptr) {
			std::fprintf(stdout,
				"[ind-reject] day=%d city=%s building=%s owner=%s"
				" paid=%.9f debit=%.9f\n",
				ws_.day, city.id.c_str(), building.id.c_str(),
				building.owner.c_str(), paid, owner_debit);
		}
		// D-139 (leva 4): o credito parcial NUNCA some - volta ao MESMO dono
		// (mesma borda do `crisis::reopen`). Antes a recusa deixava o debito
		// ja' feito sem contraparte (dinheiro destruido).
		if (paid > 0.0) {
			const Money refund = port_to_money(paid);
			if (building.owner == "state") {
				city.government_budget += refund;
			} else if (building.owner == "private") {
				city.firm_receive(port_to_double(refund));
			} else {
				Group* owner = industry_owner_group(ws_, building);
				if (owner != nullptr) {
					owner->cash += refund;
				} else {
					city.firm_receive(port_to_double(refund));
				}
			}
		}
		industry_note(city,
			investment_endogenous::Reject::kAffordableLow);
		return;
	}
	// D-139 (leva 4): a poupanca das familias que fecha o funding e' custo da
	// obra, como no capex de servicos (FB b1). Antes o debito das familias
	// era executado e NAO ia a fundo nenhum: o `total_cost` valia so'
	// `cash + credito` e a poupanca era DESTRUIDA (sonda 8 d: -4 ticks em
	// LSO-MAP no dia 7 e -2 em CAN-HAP no dia 8, os dois no fechamento mensal
	// industrial). Quantiza UMA vez e leva o EFETIVO para o orcamento da obra,
	// que o `add_construction_project` reparte em terra + fundo reservado.
	Money savings_money = Money{};
	if (plan.savings > 0.0) {
		// B2: a familia paga pela porta das familias (o efetivo pode ser
		// limitado ao caixa; aqui o gate acima ja' garantiu a folga).
		savings_money = charge_households(city.pop,
			port_to_money(plan.savings));
	}
	ConstructionProject project;
	project.id = building.id + "-FB2";
	project.building_id = building.id;
	project.city = city.id;
	project.owner = building.owner;
	project.group_id = industry_group_id(building.owner);
	project.resource = building.resource;
	project.input_product = building.input_product;
	project.output_product = building.output_product;
	project.recipe = building.recipe;
	project.capacity = capacity;
	project.input_per_output = building.input_per_output;
	for (int level = 0; level < kEducationLevels; ++level) {
		project.education_mix[level] = building.education_mix[level];
	}
	const double scale = capacity
		/ std::max(1e-9, building.capacity);
	project.jobs = building.jobs * scale;
	project.wage = building.wage;
	project.opex = port_to_double(building.opex) * scale;
	project.expand_existing = true;
	project.industry_expansion = true;
	project.kind = CONSTRUCTION_BUILDING;
	// B3: o orcamento da obra e' o EFETIVO debitado do dono MAIS a poupanca
	// das familias que entrou no funding (mesmo `Money` que saiu de cada
	// pagador): nada e' criado nem destruido.
	project.total_cost = port_to_money(paid) + savings_money;
	project.duration_days = kServiceInvestmentBuildDays;
	project.created_day = ws_.day;
	add_construction_project(project);
	city.industry_investment_capex_total += capital;
	++city.industry_investment_started;
}

} // namespace ogs
