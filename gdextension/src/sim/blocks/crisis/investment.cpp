// Módulo de domínio: investimento, propriedade e grupos (F9)
// (S14 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../sim_constants.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

namespace ogs {

// ------------------------------------------------------------------
// F9 — investimento e propriedade
// ------------------------------------------------------------------

int SimCore::owner_kind(const std::string& owner, std::string* group_id,
		std::string* origin_nation) const {
	if (group_id != nullptr) {
		group_id->clear();
	}
	if (origin_nation != nullptr) {
		origin_nation->clear();
	}
	if (owner == "state") {
		return 0;
	}
	const std::string national_prefix = "national:";
	if (owner.rfind(national_prefix, 0) == 0) {
		if (group_id != nullptr) {
			*group_id = owner.substr(national_prefix.size());
		}
		return 1;
	}
	const std::string foreign_prefix = "foreign:";
	if (owner.rfind(foreign_prefix, 0) == 0) {
		const std::string rest = owner.substr(foreign_prefix.size());
		const std::size_t at = rest.find('@');
		if (group_id != nullptr) {
			*group_id = at == std::string::npos ? rest : rest.substr(0, at);
		}
		if (origin_nation != nullptr) {
			*origin_nation = at == std::string::npos
				? std::string() : rest.substr(at + 1);
		}
		return 2;
	}
	return 3;  // "private" e qualquer dono desconhecido
}
int SimCore::group_index(const std::string& id) const {
	const auto found = ws_.group_lookup.find(id);
	return found == ws_.group_lookup.end() ? -1 : found->second;
}
Group* SimCore::find_group(const std::string& id) {
	const int index = group_index(id);
	return index < 0 ? nullptr : &ws_.groups[static_cast<std::size_t>(index)];
}
const Group* SimCore::find_group(
		const std::string& id) const {
	const int index = group_index(id);
	return index < 0 ? nullptr : &ws_.groups[static_cast<std::size_t>(index)];
}
int SimCore::fdi_mode(const std::string& nation,
		const std::string& sector) const {
	const auto found = ws_.fdi_lookup.find(nation + "|" + sector);
	return found == ws_.fdi_lookup.end()
		? 0 : ws_.fdi_policies[static_cast<std::size_t>(found->second)].mode;
}
double SimCore::sector_tax_holiday(const std::string& nation,
		const std::string& sector) const {
	const auto found = ws_.incentive_lookup.find(nation + "|" + sector);
	if (found == ws_.incentive_lookup.end()) {
		return 0.0;
	}
	return std::clamp(
		ws_.incentives[static_cast<std::size_t>(found->second)].tax_holiday,
		0.0, 1.0);
}
double SimCore::sector_subsidy(const std::string& nation,
		const std::string& sector) const {
	const auto found = ws_.incentive_lookup.find(nation + "|" + sector);
	if (found == ws_.incentive_lookup.end()) {
		return 0.0;
	}
	return std::max(0.0,
		ws_.incentives[static_cast<std::size_t>(found->second)].subsidy);
}
double SimCore::nation_confidence(const std::string& nation) const {
	const auto found = ws_.confidence.find(nation);
	return found == ws_.confidence.end() ? 1.0
		: std::clamp(found->second, 0.0, 1.0);
}
double SimCore::credit_nation_households(const std::string& nation,
		double amount) {
	if (amount <= 0.0) {
		return 0.0;
	}
	// F9-perf: só as cidades da nação (índice ws_.cities_by_nation), não o
	// mundo. Antes eram duas varreduras de 834 cidades por grupo com dividendo
	// a pagar — a fase `fiscal` do tick pagava isso todo dia.
	const auto found = ws_.cities_by_nation.find(nation);
	if (found == ws_.cities_by_nation.end() || found->second.empty()) {
		return 0.0;
	}
	const std::vector<int>& indices = found->second;
	// O dono do capital é aproximado pelo estrato de maior escolaridade (a
	// proxy disponível no modelo para os proprietários); sem ele, população.
	double weight_total = 0.0;
	std::vector<double> weights;
	weights.reserve(indices.size());
	for (const int index : indices) {
		const City& city = ws_.cities[static_cast<std::size_t>(index)];
		double weight = city.pop.class_population[kEducationLevels - 1];
		if (!(weight > 0.0)) {
			weight = city.simulation_population;
		}
		weights.push_back(weight);
		weight_total += weight;
	}
	if (!(weight_total > 0.0)) {
		return 0.0;
	}
	// B1 (vazamento residual): o total pago pelo grupo e' quantizado UMA vez e
	// rateado por maior-resto entre as cidades. Antes cada cidade recebia um
	// `double` e o fecho da renda re-quantizava cada uma (ate meio tick por
	// cidade); a soma das partes agora e' exatamente o `Money` debitado.
	const Money total = port_to_money(amount);
	const std::vector<Money> parts = split_largest_remainder(total, weights);
	double debug_credited = 0.0;
	for (std::size_t slot = 0; slot < indices.size(); ++slot) {
		City& city = ws_.cities[static_cast<std::size_t>(indices[slot])];
		const Money share = parts[slot];
		city.capital_income_next += share;
		debug_credited += port_to_double(share);
	}
	// R6 t5 (diagnostico, so com OGS_BANK_TRACE): mede quanto o credito
	// efetivo difere do valor debitado (sempre o arredondamento do total).
	if (std::getenv("OGS_BANK_TRACE") != nullptr) {
		const double gap = debug_credited - amount;
		if (std::fabs(gap) > 1e-12) {
			std::fprintf(stdout,
				"[dist-split] day=%d nation=%s amount=%.9f"
				" credited=%.9f gap=%.9f\n",
				ws_.day, nation.c_str(), amount, debug_credited, gap);
		}
	}
	return port_to_double(total);
}
void SimCore::route_group_profit(int group_index,
		const std::string& host_nation, double profit, double revenue,
		City& city, double& firm_surplus) {
	if (group_index < 0 || group_index >= static_cast<int>(ws_.groups.size())) {
		return;
	}
	Group& group = ws_.groups[static_cast<std::size_t>(group_index)];
	group.revenue_total += revenue;
	group.profit_total += profit;
	if (profit > 0.0) {
		if (group.state_owned) {
			// Lucro de estatal -> orçamento do anfitrião (dinheiro conservado).
			// D-139 (leva 1): o orçamento recebe o EFETIVO devolvido pelo
			// primitivo (ticks); o pedido cru deixava a fracao sub-tick
			// "criada" na contraparte.
			const double moved = std::min(profit, firm_surplus);
			const double paid = city.firm_pay(moved, City::kR1Dividends);
			city.government_budget += port_to_money(paid);
			firm_surplus -= paid;
			return;
		}
		// Imposto corporativo: fica no anfitrião. A isenção do incentivo
		// setorial reduz a alíquota.
		const double holiday = sector_tax_holiday(host_nation, group.sector);
		const double tax_rate = std::clamp(
			kCorporateTaxRate * (1.0 - holiday), 0.0, 1.0);
		const double tax = std::min(profit * tax_rate, firm_surplus);
		const double tax_paid = city.firm_pay(tax, City::kR1Taxes);
		city.government_budget += port_to_money(tax_paid);
		firm_surplus -= tax_paid;
		group.taxes_total += tax_paid;
		ws_.group_flows[host_nation].taxes += tax_paid;
		const double net = profit - tax_paid;
		const double moved = std::min(net, firm_surplus);
		const double paid = city.firm_pay(moved, City::kR1Dividends);
		group.cash += port_to_money(paid);
		group.distributable += port_to_money(paid);
		firm_surplus -= paid;
		group.profit_by_host[host_nation] += paid;
		// Incentivo: subsídio ad valorem sobre a receita do ativo, pago pelo
		// governo do anfitrião (política explícita; 0 por padrão).
		// R1c: com `firms_own_cash` ligada não existe aporte público automático
		// a empresa - o incentivo fica registrado como política, mas não paga.
		if (!ws_.firms_own_cash) {
			const double subsidy_rate = sector_subsidy(host_nation, group.sector);
			if (subsidy_rate > 0.0 && revenue > 0.0) {
				const double subsidy = treasury::take_budget(city,
					revenue * subsidy_rate);
				if (subsidy > 0.0) {
					group.cash += port_to_money(subsidy);
					group.distributable += port_to_money(subsidy);
					ws_.group_flows[host_nation].subsidy += subsidy;
				}
			}
		}
	} else if (profit < 0.0) {
		// O grupo recapitaliza o ativo até o limite do caixa; o resto da perda
		// continua na firma (pode levar a falência, como antes).
		// R2b1: o limite é caixa + claim sacável do dia (ordem caixa ->
		// depósito); o sweep não pode estrangular a cobertura do prejuízo.
		const double inject = std::min(-profit, group.liquid_cash());
		if (inject > 0.0) {
			// D-139 (leva 2): a cidade recebe o EFETIVO debitado do grupo.
			const double paid = group.pay_cash(inject);
			city.firm_receive(paid);
		}
	}
}

// ------------------------------------------------------------------
// S6b — helpers de load/setup movidos da fachada (economy_sim.cpp).
// ------------------------------------------------------------------

void SimCore::seed_groups() {
	if (ws_.groups_seeded || !ws_.groups.empty()) {
		// R8.1: mundo/comando que ja' tem grupos e frota ganha os pools na
		// primeira chamada com a flag ON (migracao determinista em sombra).
		if (ws_.fleet_entities && ws_.fleet_pools.empty()
				&& !ws_.fleets.empty()) {
			init_fleet_entities();
		}
		return;
	}
	promote_private_buildings_to_groups();
	ws_.groups_seeded = true;
	if (ws_.fleet_entities && !ws_.fleets.empty()) {
		init_fleet_entities();
	}
}

// D4b — SEGUNDA PASSADA da promocao a grupos. O `seed_groups` do dia 0 roda em
// `initialize_world` ANTES de `seed_industry`/`seed_goods_day0`, entao a
// industria semeada (que ja' nasce `private`, D4a) ficaria sem grupo dono e o
// pagador B2B cairia no tesouro municipal. Esta passada cobre so' os predios
// que ainda estao `private`; os ja' promovidos carregam `national:<grupo>` e
// ficam de fora. E' idempotente por construcao: sem predio `private` nao cria
// grupo, e o serial do id vem de `ws_.groups.size()`, entao a segunda chamada
// nunca colide nem duplica (a primeira passada comeca em 0, como antes).
void SimCore::promote_private_buildings_to_groups() {
	// Agrupa por (nação, setor do produto) — a regra documentada no
	// GAME_STATE/docs. `std::map` mantém a ordem determinística.
	std::map<std::string, std::vector<int>> buckets;
	for (std::size_t index = 0; index < ws_.buildings.size(); ++index) {
		const Building& building = ws_.buildings[index];
		if (building.owner != "private") {
			continue;
		}
		const City* city = find_city(building.city);
		if (city == nullptr) {
			continue;
		}
		std::string sector;
		if (building.output_product >= 0
				&& building.output_product < static_cast<int>(ws_.product_sectors.size())) {
			sector = ws_.product_sectors[static_cast<std::size_t>(building.output_product)];
		}
		if (sector.empty()) {
			sector = (building.recipe >= 0 || building.input_product >= 0)
				? "industry" : "primary";
		}
		buckets[city->nation + "|" + sector].push_back(static_cast<int>(index));
	}
	int chunk_serial = static_cast<int>(ws_.groups.size());
	for (auto& entry : buckets) {
		std::vector<int>& indices = entry.second;
		const std::size_t separator = entry.first.find('|');
		const std::string nation = entry.first.substr(0, separator);
		const std::string sector = separator == std::string::npos
			? std::string("primary") : entry.first.substr(separator + 1);
		std::sort(indices.begin(), indices.end(), [this](int a, int b) {
			return ws_.buildings[static_cast<std::size_t>(a)].id
				< ws_.buildings[static_cast<std::size_t>(b)].id;
		});
		for (std::size_t start = 0; start < indices.size();
				start += static_cast<std::size_t>(kGroupChunkAssets)) {
			Group group;
			group.id = "G-" + sane_token(nation) + "-"
				+ sane_token(sector) + "-" + std::to_string(chunk_serial);
			group.origin_nation = nation;
			group.sector = sector;
			const int group_index = static_cast<int>(ws_.groups.size());
			ws_.group_lookup[group.id] = group_index;
			ws_.groups.push_back(group);
			const std::size_t end = std::min(indices.size(),
				start + static_cast<std::size_t>(kGroupChunkAssets));
			for (std::size_t i = start; i < end; ++i) {
				Building& building =
					ws_.buildings[static_cast<std::size_t>(indices[i])];
				building.owner = "national:" + group.id;
			}
			++chunk_serial;
		}
	}
}
int SimCore::recipe_index(const std::string& recipe_id) const {
	const auto found = ws_.recipe_lookup.find(recipe_id);
	if (found == ws_.recipe_lookup.end()) {
		return -1;
	}
	return found->second;
}
} // namespace ogs
