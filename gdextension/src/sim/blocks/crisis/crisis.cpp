// D-126 — SOBREVIVÊNCIA EM CRISE (núcleo puro, sem godot-cpp).
//
// Contrato: docs/economy/D126_crisis.md. A ordem da reação é fixa e a visita é
// determinística (ordem do save). Nenhum número é inventado: os parâmetros vêm
// de data/definitions/economy/crisis.json (defaults declarados) ou do save.
#include "../../crisis.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "../../bank.h"
#include "../../bank_crisis.h"
#include "../../bop.h"
#include "../../efficiency.h"
#include "../power/power_internal.h"
#include "../../sim_core.h"
#include "../../treasury.h"

namespace ogs {
namespace crisis {

namespace {

constexpr const char* kPrefixNational = "national:";
constexpr const char* kPrefixForeign = "foreign:";

bool starts_with(const std::string& text, const char* prefix) {
	return text.rfind(prefix, 0) == 0;
}

City* find_city(WorldState& ws, const std::string& id) {
	for (City& city : ws.cities) {
		if (city.id == id) {
			return &city;
		}
	}
	return nullptr;
}

Building* find_building(WorldState& ws, const std::string& city_id,
		const std::string& building_id) {
	for (Building& building : ws.buildings) {
		if (building.id == building_id && building.city == city_id) {
			return &building;
		}
	}
	return nullptr;
}

Group* find_group(WorldState& ws, const std::string& id) {
	for (Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

// Campeã estatal da nação (owner_kind == "state"), menor slot no desempate.
EnergyCompany* champion_company(WorldState& ws, const std::string& nation) {
	EnergyCompany* best = nullptr;
	for (EnergyCompany& company : ws.energy_companies) {
		if (company.nation != nation
				|| !energy_company_is_state(company)) {
			continue;
		}
		if (best == nullptr || company.slot < best->slot) {
			best = &company;
		}
	}
	return best;
}

std::string owner_group_id(const std::string& owner) {
	if (starts_with(owner, kPrefixNational)) {
		return owner.substr(std::char_traits<char>::length(kPrefixNational));
	}
	if (starts_with(owner, kPrefixForeign)) {
		const std::size_t begin = std::char_traits<char>::length(kPrefixForeign);
		const std::size_t at = owner.find('@', begin);
		return at == std::string::npos ? owner.substr(begin)
			: owner.substr(begin, at - begin);
	}
	return {};
}

Group* owner_group(WorldState& ws, const Building& building) {
	const std::string id = owner_group_id(building.owner);
	return id.empty() ? nullptr : find_group(ws, id);
}

double building_daily_cost(const Building& building) {
	if (building.mothballed) {
		return 0.0;
	}
	double operating = 1.0;
	if (building.recipe >= 0 || building.input_product >= 0) {
		operating = std::clamp(building.last_utilization, 0.05, 1.0);
	}
	return std::max(0.0, port_to_double(building.opex)) * operating
		+ std::max(0.0, building.jobs) * std::max(0.0, building.wage)
			* operating;
}

double owner_cash(const WorldState& ws, const City& city,
		const Building& building) {
	if (building.owner == "state") {
		return std::max(0.0, city.government_budget);
	}
	if (building.owner == "private") {
		return std::max(0.0, city.firm_liquidity());
	}
	const std::string id = owner_group_id(building.owner);
	if (id.empty()) {
		return 0.0;
	}
	for (const Group& group : ws.groups) {
		if (group.id == id) {
			return std::max(0.0, group.liquid_cash());
		}
	}
	return 0.0;
}

// B9: porta unica do dinheiro do bloco. O chamador entrega o valor JA'
// quantizado (ticks 1e-4) e recebe o EFETIVO - o mesmo `Money` vai para a
// contraparte, sem segunda quantizacao. O caixa nunca fica negativo: o limite
// e' `port_to_money_bounded` (floor do caixa disponivel em ticks).
Money debit_owner(WorldState& ws, City& city, Building& building, Money want) {
	if (want.ticks <= 0) {
		return Money{};
	}
	if (building.owner == "state") {
		// B4: contador pela porta unica (ticks); o chamador credita o MESMO
		// valor devolvido.
		return treasury::take_budget_money(city, want);
	}
	if (building.owner == "private") {
		const Money bounded = port_to_money_bounded(
			port_to_double(want), city.firm_liquidity());
		if (bounded.ticks <= 0) {
			return Money{};
		}
		// B4 (fix conservacao): o primitivo devolve o EFETIVO (o saque do claim
		// e' quantizado a tick); o chamador credita exatamente o devolvido.
		return port_to_money(city.firm_pay(port_to_double(bounded)));
	}
	Group* group = owner_group(ws, building);
	if (group == nullptr) {
		return Money{};
	}
	const Money bounded = port_to_money_bounded(
		port_to_double(want), group->liquid_cash());
	if (bounded.ticks <= 0) {
		return Money{};
	}
	return port_to_money(group->pay_cash(port_to_double(bounded)));
}

void credit_owner(WorldState& ws, City& city, Building& building,
		Money amount) {
	if (amount.ticks <= 0) {
		return;
	}
	const double units = port_to_double(amount);
	if (building.owner == "state") {
		city.government_budget += units;
		return;
	}
	if (building.owner == "private") {
		city.firm_receive(units);
		return;
	}
	Group* group = owner_group(ws, building);
	if (group != nullptr) {
		group->cash += units;
		return;
	}
	// Dono desconhecido: mantém o dinheiro no caixa das firmas da cidade em vez
	// de destruí-lo (conservação antes de semântica de propriedade).
	city.firm_receive(units);
}

// Capacidade efetiva do par (cidade, produto), sem depender de `last_*`.
double city_product_capacity(const WorldState& ws, std::size_t city_index,
		int product) {
	if (city_index >= ws.buildings_by_city.size()) {
		return 0.0;
	}
	double total = 0.0;
	for (const int bi : ws.buildings_by_city[city_index]) {
		const Building& building = ws.buildings[static_cast<std::size_t>(bi)];
		if (building.output_product == product) {
			total += std::max(0.0, building.capacity)
				* std::max(0.0, building.output_scale);
		}
	}
	return total;
}

double stock_share(const WorldState& ws, std::size_t city_index,
		const Building& building) {
	const double total = city_product_capacity(ws, city_index,
		building.output_product);
	if (total <= 1e-12) {
		return 0.0;
	}
	return std::clamp(std::max(0.0, building.capacity)
		* std::max(0.0, building.output_scale) / total, 0.0, 1.0);
}

double city_credit_limit_impl(const WorldState& ws, std::size_t city_index) {
	if (city_index >= ws.cities.size()) {
		return 0.0;
	}
	const City& city = ws.cities[city_index];
	double assets = city.private_liquidity();
	if (city_index < ws.buildings_by_city.size()) {
		for (const int bi : ws.buildings_by_city[city_index]) {
			const Building& building =
				ws.buildings[static_cast<std::size_t>(bi)];
			if (building.owner == "private" || building.owner == "state") {
				assets += std::max(0.0, building.capital_per_capacity)
					* std::max(0.0, building.capacity);
			}
		}
	}
	return std::max(0.0, ws.crisis.credit_asset_share * assets
		- port_to_double(city.firm_debt) - city.firm_credit_arrears);
}

bool borrow_city_impl(WorldState& ws, const std::string& city_id, double amount,
		double* out_granted, std::string* error) {
	City* city = find_city(ws, city_id);
	if (city == nullptr) {
		if (error != nullptr) {
			*error = "cidade desconhecida";
		}
		return false;
	}
	// D-126: o teto de crédito da cidade vale para TODO caminho, inclusive o
	// comando `city_borrow` (que entra pela fila A3 e pode vir de
	// `replay_commands`). A escada da crise já pede `min(need, limit)`; aqui o
	// capa para o handler da API/IA não ter um caminho sem limite.
	const std::size_t city_index = static_cast<std::size_t>(
		city - ws.cities.data());
	const double limit = city_credit_limit_impl(ws, city_index);
	const double ask = std::min(std::max(0.0, amount), limit);
	if (!(ask > 1e-9)) {
		if (error != nullptr) {
			*error = "sem limite de credito";
		}
		return false;
	}
	double granted = 0.0;
	std::string bank_error;
	if (!bank::lend_city(ws, city_id, ask, &granted, &bank_error)) {
		if (error != nullptr) {
			*error = bank_error.empty() ? "credito recusado" : bank_error;
		}
		return false;
	}
	city->firm_credit_rate_add = std::max(city->firm_credit_rate_add,
		std::max(0.0, ws.crisis.credit_rate_add));
	// B9: o concedido ja' vem em ticks exatos da porta do banco (B5a).
	ws.crisis_loans += port_to_money(granted);
	if (out_granted != nullptr) {
		*out_granted = granted;
	}
	return granted > 0.0;
}

bool borrow_group(WorldState& ws, Group& group, double amount,
		double* out_granted, std::string* error) {
	double granted = 0.0;
	std::string bank_error;
	if (!bank::lend(ws, group.id, amount, &granted, &bank_error)) {
		if (error != nullptr) {
			*error = bank_error.empty() ? "credito recusado" : bank_error;
		}
		return false;
	}
	group.credit_rate_add = std::max(group.credit_rate_add,
		std::max(0.0, ws.crisis.credit_rate_add));
	// B9: idem cidade - o `lend` do banco devolve ticks exatos.
	ws.crisis_loans += port_to_money(granted);
	if (out_granted != nullptr) {
		*out_granted = granted;
	}
	return granted > 0.0;
}

double start_efficiency(const WorldState& ws) {
	return std::clamp(
		eff::curve(ws, EfficiencyClass::kFactory).start, 0.0, 1.0);
}

double building_start_efficiency(const WorldState& ws, const City& city,
		const Building& building) {
	return std::clamp(
		eff::curve(ws, eff::classify(ws, city, building)).start, 0.0, 1.0);
}

// Paga a rescisão ao mercado de trabalho da cidade. B9: recebe o EFETIVO em
// ticks que saiu do dono e credita o MESMO `Money` (sem re-quantizar).
void pay_severance(SimCore& core, City& city, Money amount) {
	if (amount.ticks > 0) {
		core.credit_households(city.pop, amount);
	}
}

// Comprador do leilão: grupos na ordem do save e, depois, o Estado. Devolve o
// índice do grupo (-1 = nenhum) e marca `state_buyer`.
int choose_buyer(WorldState& ws, const City& city, double price,
		const std::string& seller_group, bool* state_buyer) {
	*state_buyer = false;
	if (!(price > 0.0)) {
		return -1;
	}
	for (std::size_t index = 0; index < ws.groups.size(); ++index) {
		const Group& group = ws.groups[index];
		if (group.id == seller_group) {
			continue;
		}
		if (group.liquid_cash() + 1e-9 >= price) {
			return static_cast<int>(index);
		}
	}
	const double cap = std::max(0.0, city.government_budget)
		* std::clamp(ws.crisis.auction_state_share, 0.0, 1.0);
	if (cap + 1e-9 >= price) {
		*state_buyer = true;
	}
	return -1;
}

// R2b1: paga os credores do VENDEDOR com o produto do leilao e devolve o que
// sobra para o caixa dele. Modo claims: paga por credor, na ordem do vetor
// (`bank_id`), reduzindo claim, agregado do tomador e livro do banco juntos —
// o mesmo par que o servicing le. Sem claims: caminho legado do `lender()`
// (bit a bit no OFF).
// B9: o produto do leilao entra JA' quantizado (ticks) e o resto sai no mesmo
// `Money`; principal do claim, agregado do tomador, ativo do banco e deposito
// queimado usam o MESMO numero (aritmetica exata de ticks). O atraso continua
// `double` no estado (B5), entao passa pela porta `port_to_money` UMA vez por
// credor.
Money pay_seller_creditors(WorldState& ws, Group& seller, Money value,
		double* bank_money_delta) {
	Money remainder = std::max(Money{}, value);
	if (remainder.ticks <= 0) {
		return Money{};
	}
	const bool claims_mode = ws.banks_rework.enabled
		&& ws.banks_rework.deposits;
	if (claims_mode && !seller.debt_claims.empty()) {
		for (BankLoan& claim : seller.debt_claims) {
			if (remainder.ticks <= 0) {
				break;
			}
			const Money principal = std::max(Money{}, claim.principal);
			const Money arrears = port_to_money(
				std::max(0.0, claim.arrears));
			const Money total = principal + arrears;
			if (total.ticks <= 0) {
				continue;
			}
			const auto found = ws.banks.find(claim.bank_id);
			if (found == ws.banks.end()) {
				continue;
			}
			Bank& bank = found->second;
			const Money paid = std::min({remainder, total,
				std::max(Money{}, bank.deposits)});
			if (paid.ticks <= 0) {
				continue;
			}
			const Money debt_paid = std::min(paid, principal);
			const Money arrears_paid = std::min(paid - debt_paid, arrears);
			// B5a/B9: claim do tomador, agregado e ativo do banco com o MESMO
			// `Money`; o deposito queimado fecha com o delta.
			claim.principal -= debt_paid;
			claim.arrears = std::max(0.0,
				claim.arrears - port_to_double(arrears_paid));
			seller.debt -= debt_paid;
			seller.credit_arrears = std::max(0.0,
				seller.credit_arrears - port_to_double(arrears_paid));
			bank.loans -= debt_paid;
			bank.arrears = std::max(0.0,
				bank.arrears - port_to_double(arrears_paid));
			bank.deposits -= paid;
			if (bank_money_delta != nullptr) {
				*bank_money_delta -= port_to_double(paid);
			}
			remainder -= paid;
		}
		return remainder;
	}
	Bank* bank = bank::lender(ws, seller);
	const Money claim = std::max(Money{}, seller.debt)
		+ port_to_money(std::max(0.0, seller.credit_arrears));
	if (bank != nullptr && claim.ticks > 0 && remainder.ticks > 0) {
		const Money paid = std::min({remainder, claim,
			std::max(Money{}, bank->deposits)});
		if (paid.ticks > 0) {
			const Money debt_paid = std::min(paid,
				std::max(Money{}, seller.debt));
			const Money arrears_paid = std::min(paid - debt_paid,
				port_to_money(std::max(0.0, seller.credit_arrears)));
			// B5a: divida, ativo e deposito queimado do MESMO lançamento.
			seller.debt -= debt_paid;
			seller.credit_arrears = std::max(0.0,
				seller.credit_arrears - port_to_double(arrears_paid));
			bank->loans -= debt_paid;
			bank->arrears = std::max(0.0,
				bank->arrears - port_to_double(arrears_paid));
			bank->deposits -= paid;
			if (bank_money_delta != nullptr) {
				*bank_money_delta -= port_to_double(paid);
			}
			remainder -= paid;
		}
	}
	return remainder;
}

void pay_auction_proceeds(WorldState& ws, SimCore& core, City& city,
		Building& building, Money price, double* bank_money_delta) {
	Money remainder = std::max(Money{}, price);
	// 1. Rescisão em atraso vai às famílias (obrigação morre com a venda).
	// B1/B9: o passivo da planta, o ativo das famílias e o crédito usam o
	// MESMO `Money` (ticks), sem fracao de tick em nenhuma ponta.
	const Money arrears = std::max(Money{}, building.wage_arrears);
	const Money wage_money = std::min(remainder, arrears);
	if (wage_money.ticks > 0) {
		building.wage_arrears = std::max(Money{},
			building.wage_arrears - wage_money);
		city.pop.arrears_receivable = std::max(Money{},
			city.pop.arrears_receivable - wage_money);
		core.credit_households(city.pop, wage_money);
		remainder -= wage_money;
	}
	Group* seller = owner_group(ws, building);
	if (seller != nullptr) {
		seller->cash += port_to_double(pay_seller_creditors(ws, *seller,
			remainder, bank_money_delta));
		return;
	}
	if (building.owner == "state") {
		city.government_budget += port_to_double(remainder);
		return;
	}
	city.firm_receive(port_to_double(remainder));
}

// Venda imediata do prédio. Sem comprador marca `bankrupt` (remoção no
// início do próximo tick, regra existente).
// R2b1 (diagnostico, so leitura): comprador do leilao e os dois lados da
// autorizacao. `choose_buyer` decide por `liquid_cash()` (caixa + deposito
// sacavel); se o debito usar so `cash`, o caixa fica negativo. A linha mostra
// price x cash x liquid x deposit no momento exato do debito.
void trace_auction_buyer(const WorldState& ws, const char* kind,
		const City& city, const Group& buyer, const std::string& asset,
		double price) {
	if (std::getenv("OGS_CRISIS_TRACE") == nullptr) {
		return;
	}
	std::fprintf(stdout,
		"[crisis-auction-buyer] day=%d kind=%s city=%s asset=%s group=%s "
		"price=%.2f cash=%.2f liquid=%.2f deposit=%.2f\n",
		ws.day, kind, city.id.c_str(), asset.c_str(), buyer.id.c_str(),
		price, buyer.cash, buyer.liquid_cash(),
		port_to_double(buyer.bank_deposit));
}

// D-126 (lab): `OGS_CRISIS_TRACE=1` imprime o leilão SEM comprador com
// cidade/nação e bem — só mede o mundo real; não muda estado nem regra.
void trace_unsold_auction(const WorldState& ws, const char* kind,
		const City& city, const std::string& id, const char* detail,
		double price) {
	if (std::getenv("OGS_CRISIS_TRACE") == nullptr) {
		return;
	}
	std::fprintf(stdout,
		"[crisis-auction-unsold] day=%d kind=%s city=%s nation=%s id=%s "
		"detail=%s price=%.2f gov=%.2f\n",
		ws.day, kind, city.id.c_str(), city.nation.c_str(), id.c_str(),
		detail, price, city.government_budget);
}

bool auction_building(WorldState& ws, SimCore& core, Building& building,
		double* bank_money_delta, std::string* error) {
	City* city = find_city(ws, building.city);
	if (city == nullptr) {
		if (error != nullptr) {
			*error = "cidade desconhecida";
		}
		return false;
	}
	const double book = std::max(1.0,
		std::max(0.0, building.capital_per_capacity)
			* std::max(0.0, building.capacity));
	// B9: o preco do leilao e' quantizado UMA vez (ticks); a autorizacao, o
	// debito, o credito e o acumulador usam esse MESMO numero.
	const Money price_money = port_to_money(book * (1.0 - std::clamp(
		ws.crisis.auction_discount, 0.0, 1.0)));
	const double price = port_to_double(price_money);
	const std::string seller = owner_group_id(building.owner);
	bool state_buyer = false;
	int buyer_index = choose_buyer(ws, *city, price, seller,
		&state_buyer);
	// R2b1: a autorizacao e o debito tem de usar a MESMA fronteira
	// (`liquid_cash` = caixa + deposito sacavel). O comprador sem liquido
	// suficiente adia o leilao, como o "sem comprador" - nunca compra por
	// menos do preco nem deixa o caixa negativo.
	if (buyer_index >= 0
			&& ws.groups[static_cast<std::size_t>(buyer_index)].liquid_cash()
				+ 1e-9 < price) {
		buyer_index = -1;
	}
	if (state_buyer && building.owner == "state") {
		state_buyer = false;
	}
	// QA t150: com o Tesouro ligado, `city.government_budget` e' LIMITE do mes,
	// nao caixa. O Estado so' compra o que o saldo real do Tesouro cobre; sem
	// isso o credito ao vendedor criava dinheiro (o drift de 151 k/dia).
	if (state_buyer && treasury::enabled(ws)
			&& treasury::balance(ws, city->nation) + 1e-9 < price) {
		state_buyer = false;
	}
	if (buyer_index < 0 && !state_buyer) {
		building.bankrupt = true;
		ws.crisis_auctions_unsold += 1;
		const int output = building.output_product;
		const char* detail = output >= 0
			&& output < static_cast<int>(ws.product_names.size())
			? ws.product_names[static_cast<std::size_t>(output)].c_str()
			: (building.input_product >= 0
				&& building.input_product
					< static_cast<int>(ws.product_names.size())
				? ws.product_names[static_cast<std::size_t>(
					building.input_product)].c_str() : "-");
		trace_unsold_auction(ws, "building", *city, building.id, detail,
			price);
		if (error != nullptr) {
			*error = "sem comprador no leilao";
		}
		return false;
	}
	std::string new_owner;
	if (buyer_index >= 0) {
		Group& buyer = ws.groups[static_cast<std::size_t>(buyer_index)];
		trace_auction_buyer(ws, "building", *city, buyer, building.id,
			price);
		// R2b1: mesmo primitivo dos outros caminhos (caixa -> deposito). O
		// debito antigo (`cash -= price`) ignorava o deposito que a
		// autorizacao contou e deixava o caixa negativo.
		if (buyer.ws_link == nullptr) {
			deposit::link(ws);
		}
		// B9: o pagamento e' o EFETIVO do primitivo caixa->deposito, limitado
		// em ticks pelo liquido do comprador (nunca round-up alem do caixa).
		const Money paid = port_to_money_bounded(price,
			buyer.liquid_cash());
		const double moved = buyer.pay_cash(port_to_double(paid));
		const Money paid_money = port_to_money_bounded(moved, moved);
		new_owner = buyer.origin_nation == city->nation
			? std::string(kPrefixNational) + buyer.id
			: std::string(kPrefixForeign) + buyer.id + "@" + city->nation;
		pay_auction_proceeds(ws, core, *city, building, paid_money,
			bank_money_delta);
	} else {
		// R1b/t150: dinheiro REAL. Com o Tesouro ligado o debito sai do saldo
		// (nunca do contador fantasma); OFF mantem o orcamento da cidade.
		Money paid = price_money;
		if (treasury::enabled(ws)) {
			paid = treasury::spend_money(ws, city->nation, price_money);
		} else {
			// B4: contador municipal bounded (compra de ultimo recurso paga o
			// que da); sem caixa nenhum nao ha' comprador.
			paid = treasury::take_budget_money(*city, price_money);
			if (paid.ticks <= 0) {
				building.bankrupt = true;
				ws.crisis_auctions_unsold += 1;
				trace_unsold_auction(ws, "building", *city, building.id,
					"estado sem orcamento", price);
				if (error != nullptr) {
					*error = "sem comprador no leilao";
				}
				return false;
			}
		}
		new_owner = "state";
		pay_auction_proceeds(ws, core, *city, building, paid,
			bank_money_delta);
	}
	building.owner = new_owner;
	building.local_share = 0.0;
	building.partner_group.clear();
	building.royalty = 0.0;
	building.bankrupt = false;
	building.loss_days = 0;
	building.crisis_stage = 0;
	building.mothballed = false;
	building.mothball_day = -1;
	building.mothball_unpaid_days = 0;
	building.reopen_signal_days = 0;
	building.output_scale = 1.0;
	building.production_efficiency = building_start_efficiency(ws, *city,
		building);
	building.efficiency_days = 0;
	building.transition_days = 0;
	building.equipment = 0.0;
	building.last_layoff_day = -1000000;
	building.last_credit_day = -1000000;
	building.last_liquidation_day = -1000000;
	ws.crisis_auctions += 1;
	ws.crisis_auction_value += price_money;
	return true;
}

bool auction_power_plant(WorldState& ws, PowerPlant& plant,
		double* bank_money_delta, std::string* error) {
	if (plant.city_index < 0
			|| plant.city_index >= static_cast<int>(ws.cities.size())) {
		plant.bankrupt = true;
		plant.mothballed = false;
		ws.crisis_auctions_unsold += 1;
		if (error != nullptr) {
			*error = "usina sem cidade";
		}
		return false;
	}
	City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
	const double book = std::max(1.0, std::max(0.0, plant.capex));
	// B9: preco quantizado UMA vez; todos os lados usam o mesmo `Money`.
	const Money price_money = port_to_money(book * (1.0 - std::clamp(
		ws.crisis.auction_discount, 0.0, 1.0)));
	const double price = port_to_double(price_money);
	bool state_buyer = false;
	int buyer_index = choose_buyer(ws, city, price,
		plant.owner_group, &state_buyer);
	// R2b1: mesma fronteira da autorizacao e do debito (`liquid_cash`).
	if (buyer_index >= 0
			&& ws.groups[static_cast<std::size_t>(buyer_index)].liquid_cash()
				+ 1e-9 < price) {
		buyer_index = -1;
	}
	// O Estado não compra de si mesmo (usina legada sem dono), mas PODE
	// comprar uma usina de empresa (privada ou campeã) no leilão D-126.
	if (state_buyer && plant.owner_group.empty()
			&& plant.owner_company.empty()) {
		state_buyer = false;
	}
	// QA t150: o Estado comprador paga do saldo REAL do Tesouro. Sem lastro,
	// o leilao segue sem comprador (nao se credita dinheiro que nao existe).
	if (state_buyer && treasury::enabled(ws)
			&& treasury::balance(ws, city.nation) + 1e-9 < price) {
		state_buyer = false;
	}
	if (buyer_index < 0 && !state_buyer) {
		plant.bankrupt = true;
		plant.mothballed = false;
		ws.crisis_auctions_unsold += 1;
		trace_unsold_auction(ws, "plant", city, plant.id,
			power_fuel_name(plant.fuel), price);
		if (error != nullptr) {
			*error = "sem comprador no leilao da usina";
		}
		return false;
	}
	if (buyer_index >= 0) {
		Group& buyer = ws.groups[static_cast<std::size_t>(buyer_index)];
		trace_auction_buyer(ws, "plant", city, buyer, plant.id, price);
		// R2b1: caixa -> deposito (o mesmo `Group::pay_cash` dos outros
		// caminhos); a autorizacao contou o deposito sacavel.
		if (buyer.ws_link == nullptr) {
			deposit::link(ws);
		}
		const Money paid_price = port_to_money_bounded(price,
			buyer.liquid_cash());
		const double paid_units = buyer.pay_cash(port_to_double(paid_price));
		const Money paid_money = port_to_money_bounded(paid_units,
			paid_units);
		const std::string old_group = plant.owner_group;
		const std::string old_company = plant.owner_company;
		// Comprador grupo assume a usina: limpa o dono nominal de empresa.
		plant.owner_company.clear();
		plant.owner_group = buyer.id;
		plant.owner_nation = buyer.origin_nation;
		EnergyCompany* company_seller = old_company.empty()
			? nullptr : find_energy_company(ws, old_company);
		if (company_seller != nullptr) {
			// Empresa não tem dívida no v1: o preço inteiro vai ao caixa (a
			// campeã estatal não acumula caixa; o lucro é do Tesouro/cidade).
			if (energy_company_is_state(*company_seller)) {
				if (treasury::enabled(ws)) {
					treasury::credit_dividend(ws, city.nation,
						port_to_double(paid_money));
				} else {
					city.government_budget += port_to_double(paid_money);
				}
			} else {
				// B6/B9: o credito da empresa e' o MESMO `Money` pago pelo
				// comprador (uma quantizacao por fluxo).
				company_seller->cash += paid_money;
			}
		} else {
			Group* seller = old_group.empty()
				? nullptr : find_group(ws, old_group);
			if (seller != nullptr) {
				// R6 (dia 66 do gate "atacado/pagador"): o leilao de USINA
				// pagava o credito pelo caminho legado — baixava o agregado
				// `debt` so ate zero e o banco pelo valor CHEIO, sem separar
				// principal de atraso e sem baixar o claim. Um pagamento que
				// incluia atraso deixava gap NEGATIVO no principal com
				// `juros gap == 0`. O mesmo contrato do leilao de predio
				// (`pay_seller_creditors`) tira claim, agregado e livro do
				// banco do MESMO numero ja' calculado.
				const Money remainder = pay_seller_creditors(ws, *seller,
					paid_money, bank_money_delta);
				seller->cash += port_to_double(remainder);
			} else {
				city.government_budget += port_to_double(paid_money);
			}
		}
	} else {
		// R1b/t150: o comprador Estado debita dinheiro REAL (Tesouro com a
		// flag; orcamento da cidade no legado) e o vendedor recebe EXATAMENTE
		// o que saiu. Antes o debito era no contador e o credito no caixa,
		// criando o drift diario da sonda private_plants.
		Money paid = price_money;
		if (treasury::enabled(ws)) {
			paid = treasury::spend_money(ws, city.nation, price_money);
		} else {
			// B4: contador municipal bounded (compra de ultimo recurso paga o
			// que da); sem caixa nenhum nao ha' comprador.
			paid = treasury::take_budget_money(city, price_money);
			if (paid.ticks <= 0) {
				plant.bankrupt = true;
				plant.mothballed = false;
				ws.crisis_auctions_unsold += 1;
				trace_unsold_auction(ws, "plant", city, plant.id,
					power_fuel_name(plant.fuel), price);
				if (error != nullptr) {
					*error = "sem comprador no leilao da usina";
				}
				return false;
			}
		}
		const std::string old_group = plant.owner_group;
		const std::string old_company = plant.owner_company;
		plant.owner_group.clear();
		EnergyCompany* company_seller = old_company.empty()
			? nullptr : find_energy_company(ws, old_company);
		if (company_seller != nullptr) {
			if (energy_company_is_state(*company_seller)) {
				if (treasury::enabled(ws)) {
					treasury::credit_dividend(ws, city.nation,
						port_to_double(paid));
				} else {
					city.government_budget += port_to_double(paid);
				}
			} else {
				// B6/B9: o credito da empresa e' o MESMO `Money` debitado do
				// Estado (uma quantizacao por fluxo).
				company_seller->cash += paid;
			}
		} else {
			Group* seller = old_group.empty()
				? nullptr : find_group(ws, old_group);
			if (seller != nullptr) {
				seller->cash += port_to_double(paid);
			} else {
				// Estado comprando do Estado: a troca de caixa é conservada.
				city.government_budget += port_to_double(paid);
			}
		}
		// Comprador Estado: a usina passa à campeã estatal da nação (se a flag
		// está ON e a empresa existe); sem campeã fica no estado legado.
		EnergyCompany* champion = ws.private_plants
			? champion_company(ws, city.nation) : nullptr;
		if (champion != nullptr) {
			plant.owner_company = champion->id;
			plant.owner_nation = city.nation;
		} else {
			plant.owner_company.clear();
		}
	}
	plant.bankrupt = false;
	plant.loss_days = 0;
	plant.mothballed = false;
	plant.mothball_day = -1;
	plant.mothball_unpaid_days = 0;
	plant.crisis_stage = 0;
	plant.reopen_signal_days = 0;
	plant.production_efficiency = start_efficiency(ws);
	ws.crisis_auctions += 1;
	ws.crisis_auction_value += price_money;
	ws.crisis_power_auctions += 1;
	ws.crisis_power_auction_value += price_money;
	return true;
}

} // namespace

// §2.2 (R6): superficie publica do credito ao dono (o corpo e' o primitivo da
// D-126, `credit_owner`, sem mudanca de regra).
void credit_building_owner(WorldState& ws, City& city, Building& building,
		double amount) {
	// B9: porta `double` de compatibilidade - quantiza UMA vez e credita o
	// MESMO `Money` no dono.
	credit_owner(ws, city, building, port_to_money(amount));
}

// D-131/t151: `plant_owner_cash`/`debit_plant_owner` sao publicos (crisis.h)
// para o canal B2B pagar o combustivel do dono da usina (F3). O corpo e' o
// mesmo da escada D-126: empresa > grupo > estado (Tesouro quando ligado).
double plant_owner_cash(WorldState& ws, const City& city,
		const PowerPlant& plant) {
	// Usinas privadas: empresa tem precedência sobre grupo/estado legado.
	if (ws.private_plants && !plant.owner_company.empty()) {
		const EnergyCompany* company = find_energy_company(ws,
			plant.owner_company);
		if (company == nullptr) {
			return 0.0;
		}
		if (energy_company_is_state(*company)) {
			return treasury::enabled(ws)
				? std::max(0.0, treasury::balance(ws, city.nation))
				: std::max(0.0, city.government_budget);
		}
		return std::max(0.0, port_to_double(company->cash));
	}
	if (plant.owner_group.empty()) {
		return std::max(0.0, city.government_budget);
	}
	Group* group = find_group(ws, plant.owner_group);
	return group == nullptr ? 0.0 : std::max(0.0, group->liquid_cash());
}

// B9: porta `Money` do debito do dono da usina - o MESMO valor e' debitado e
// devolvido, limitado ao caixa (nunca round-up alem do que existe).
Money debit_plant_owner_money(WorldState& ws, City& city, PowerPlant& plant,
		Money want) {
	if (want.ticks <= 0) {
		return Money{};
	}
	if (ws.private_plants && !plant.owner_company.empty()) {
		EnergyCompany* company = find_energy_company(ws, plant.owner_company);
		if (company == nullptr) {
			return Money{};
		}
		if (energy_company_is_state(*company)) {
			// B6: a perna do Tesouro devolve o EFETIVO em ticks.
			return treasury::enabled(ws)
				? treasury::spend_money(ws, city.nation, want)
				: treasury::take_budget_money(city, want);
		}
		// B6: o debito da empresa e' quantizado UMA vez e limitado ao caixa;
		// devolve o EFETIVO (nunca o pedido).
		const Money paid = port_to_money_bounded(port_to_double(want),
			port_to_double(company->cash));
		company->cash -= paid;
		return paid;
	}
	if (plant.owner_group.empty()) {
		// B4/B9: contador municipal pela porta unica em ticks.
		return treasury::take_budget_money(city, want);
	}
	Group* group = find_group(ws, plant.owner_group);
	if (group == nullptr) {
		return Money{};
	}
	const Money bounded = port_to_money_bounded(port_to_double(want),
		group->liquid_cash());
	if (bounded.ticks <= 0) {
		return Money{};
	}
	// B4 (fix conservacao): devolve o EFETIVO de `pay_cash` (claim quantizado).
	return port_to_money(group->pay_cash(port_to_double(bounded)));
}

double debit_plant_owner(WorldState& ws, City& city, PowerPlant& plant,
		double amount) {
	// Porta `double` de compatibilidade: quantiza UMA vez e delega.
	return port_to_double(debit_plant_owner_money(ws, city, plant,
		port_to_money(amount)));
}

namespace {

double plant_unit_cost(const PowerPlant& plant) {
	return std::max(0.0, plant.opex_per_mwh)
		+ (std::max(0.0, plant.mw) > 1e-9
			? std::max(0.0, plant.jobs) * std::max(0.0, plant.wage)
				/ std::max(0.0, plant.mw)
			: 0.0);
}

// D-126 (correção): energia que a usina consegue entregar no pico, na escala
// do dia. Ativa = a disponibilidade que o mérito usou hoje (`day_avail_mw`,
// já com CF/calibração/eficiência). Hibernada = o potencial que ela teria ao
// reabrir (CF declarado × calibração × eficiência retida) — é o que entra na
// decisão de reabertura quando a rede fica curta.
double plant_potential_mwh(const WorldState& ws, const PowerPlant& plant) {
	if (plant.city_index < 0
			|| plant.city_index >= static_cast<int>(ws.cities.size())) {
		return 0.0;
	}
	if (!plant.mothballed && plant.day_avail_mw > 0.0) {
		return std::max(0.0, plant.day_avail_mw) * 24.0;
	}
	if (plant.city_index >= static_cast<int>(ws.power_cities.size())) {
		return 0.0;
	}
	const double mw = std::max(0.0, plant.mw);
	if (mw <= 0.0 || plant.fuel < 0 || plant.fuel >= kPowerFuelCount) {
		return 0.0;
	}
	const PowerCityState& state = ws.power_cities[
		static_cast<std::size_t>(plant.city_index)];
	double cf = std::clamp(ws.power_params.cf[plant.fuel], 0.0, 1.0);
	const double scale = std::clamp(state.cf_scale[plant.fuel], 0.0, 5.0);
	const double efficiency = std::clamp(plant.production_efficiency, 0.0,
		1.0);
	return mw * 24.0 * std::clamp(cf * scale, 0.0, 1.0) * efficiency;
}

// D-126 (correção): capacidade FIRME que a crise tem de manter por rede/nacão.
// A demanda do dia (`PowerGridState::demand_mwh`) é o único sinal de carga que
// o despacho E2/E3 modela, então o pico é a própria demanda diária; a margem
// de reserva é declarada em `crisis.power_reserve_margin`. Usinas ATIVAS mais
// baratas por custo marginal formam o prefixo necessário; se elas não cobrem
// o pico × (1 + margem), as hibernadas mais baratas são necessárias e podem
// reabrir. Só o que está fora do prefixo é excedente (candidato a demitir,
// hibernar e ir a leilão).
std::vector<char> plant_necessity(const WorldState& ws) {
	std::vector<char> needed(ws.power_plants.size(), 0);
	std::map<std::string, std::vector<std::size_t>> by_nation;
	for (std::size_t index = 0; index < ws.power_plants.size(); ++index) {
		const PowerPlant& plant = ws.power_plants[index];
		if (plant.bankrupt || plant.city_index < 0
				|| plant.city_index >= static_cast<int>(ws.cities.size())) {
			continue;
		}
		by_nation[ws.cities[static_cast<std::size_t>(plant.city_index)].nation]
			.push_back(index);
	}
	const double margin = std::clamp(ws.crisis.power_reserve_margin, 0.0, 1.0);
	const auto by_cost = [&ws](const std::vector<std::size_t>& pool) {
		std::vector<std::size_t> sorted = pool;
		std::stable_sort(sorted.begin(), sorted.end(),
			[&ws](std::size_t a, std::size_t b) {
				const PowerPlant& pa = ws.power_plants[a];
				const PowerPlant& pb = ws.power_plants[b];
				// Ordem de mérito ESTRUTURAL: o custo marginal declarado
				// (O&M por MWh; o termo de combustível do dia vive no despacho
				// E2/E3 e não muda o prefixo de capacidade). Não usar a folha:
				// demitir reduziria o custo unitário e mudaria a ordem, o que
				// inverteria a histerese.
				const double ca = std::max(0.0, pa.opex_per_mwh);
				const double cb = std::max(0.0, pb.opex_per_mwh);
				if (ca != cb) {
					return ca < cb;
				}
				if (pa.fuel != pb.fuel) {
					return pa.fuel < pb.fuel;
				}
				if (pa.city_index != pb.city_index) {
					return pa.city_index < pb.city_index;
				}
				return pa.id < pb.id;
			});
		return sorted;
	};
	for (const auto& row : by_nation) {
		const std::vector<std::size_t>& pool = row.second;
		const auto grid = ws.power_grids.find(row.first);
		const double demand = grid == ws.power_grids.end()
			? 0.0 : std::max(0.0, grid->second.demand_mwh);
		if (!(demand > 0.0)) {
			// Sem carga medida (ausência declarada): não se hiberna nada por
			// falta de necessidade — o comportamento conservador é manter.
			for (const std::size_t index : pool) {
				needed[index] = 1;
			}
			continue;
		}
		const double required = demand * (1.0 + margin);
		std::vector<std::size_t> active;
		std::vector<std::size_t> mothballed;
		for (const std::size_t index : pool) {
			if (ws.power_plants[index].mothballed) {
				mothballed.push_back(index);
			} else {
				active.push_back(index);
			}
		}
		double covered = 0.0;
		for (const std::size_t index : by_cost(active)) {
			if (covered + 1e-9 >= required) {
				break;
			}
			needed[index] = 1;
			covered += plant_potential_mwh(ws, ws.power_plants[index]);
		}
		if (covered + 1e-9 < required) {
			// A rede está curta com o parque ativo: as hibernadas mais baratas
			// são necessárias e reabrem (sujeitas à histerese do sinal).
			for (const std::size_t index : by_cost(mothballed)) {
				if (covered + 1e-9 >= required) {
					break;
				}
				needed[index] = 1;
				covered += plant_potential_mwh(ws,
					ws.power_plants[index]);
			}
		}
	}
	return needed;
}

void react_power(WorldState& ws, SimCore& core, PowerPlant& plant,
		bool needed, double* bank_money_delta) {
	if (plant.bankrupt) {
		return;
	}
	if (plant.city_index < 0
			|| plant.city_index >= static_cast<int>(ws.cities.size())) {
		return;
	}
	City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
	const double price = [&]() {
		const auto found = ws.power_grids.find(city.nation);
		if (found != ws.power_grids.end() && found->second.price > 0.0) {
			return found->second.price;
		}
		return std::max(0.0, city.power_price);
	}();
	const double gen = std::max(0.0, plant.generated_mwh);
	const double revenue = gen * price;
	const double payroll = std::max(0.0, plant.jobs)
		* std::max(0.0, plant.wage);
	if (plant.mothballed) {
		// D-126: manutencao de hibernacao = `mothball_opex_share` (10%) do
		// OPEX diario da usina (O&M por MWh x capacidade x 24 h), NAO da folha
		// parada. A folha nao e' custo de hibernacao: sem producao nao ha salario
		// proporcional, e a spec manda pagar o opex minimo.
		const double daily_opex = std::max(0.0, plant.opex_per_mwh)
			* std::max(0.0, plant.mw) * 24.0;
		// B9: a manutencao e' quantizada UMA vez; o mesmo `Money` sai do dono
		// e entra nos servicos (sem fracao de tick em nenhuma ponta).
		const Money maintenance = port_to_money(daily_opex
			* std::clamp(ws.crisis.mothball_opex_share, 0.0, 1.0));
		const Money paid = debit_plant_owner_money(ws, city, plant,
			maintenance);
		if (paid.ticks > 0) {
			city.service_receive(port_to_double(paid));
		}
		if (paid.ticks < maintenance.ticks) {
			plant.mothball_unpaid_days += 1;
		} else {
			plant.mothball_unpaid_days = 0;
		}
		const double unit = plant_unit_cost(plant);
		// D-126 (correção): reabre pelo sinal de preço que já existia OU
		// porque a rede voltou a precisar da usina (pico × reserva). O mesmo
		// contador de dias dá a histerese nos dois casos.
		if (needed || (price > unit * 1.05 && unit > 0.0)) {
			plant.reopen_signal_days += 1;
		} else {
			plant.reopen_signal_days = 0;
		}
		const double reopen_cost = std::max(0.0, plant.mw)
			* std::max(0.0, ws.crisis.reopen_cost_per_capacity);
		if (plant.reopen_signal_days
				>= std::max(1, ws.crisis.reopen_signal_days)
				&& plant_owner_cash(ws, city, plant) + 1e-9 >= reopen_cost) {
			const Money cost_money = port_to_money(reopen_cost);
			const Money paid_reopen = debit_plant_owner_money(ws, city, plant,
				cost_money);
			// Tolerancia de 1 tick pos-debito (o mesmo contrato da reabertura
			// de predio).
			if (paid_reopen.ticks + 1 >= cost_money.ticks
					&& paid_reopen.ticks > 0) {
				city.service_receive(port_to_double(paid_reopen));
				plant.mothballed = false;
				plant.mothball_day = -1;
				plant.reopen_signal_days = 0;
				// Histerese: zerar os dias de prejuízo evita que a usina
				// hiberne de novo no dia seguinte só por herdar o contador.
				plant.loss_days = 0;
				plant.crisis_stage = 0;
				ws.crisis_reopens += 1;
				ws.crisis_reopen_paid += paid_reopen;
			}
		}
		if (plant.mothball_unpaid_days
				>= std::max(1, ws.crisis.mothball_grace_days)) {
			auction_power_plant(ws, plant, bank_money_delta, nullptr);
		}
		return;
	}
	// D-126 (correção): a usina paga só o custo de caixa do dia (`day_cost`,
	// o mesmo de `phase_power_settle`: combustível + O&M + salários
	// proporcionais à geração). A folha parada de uma usina ociosa não é
	// prejuízo de operação — é custo de RESERVA. Para a usina NECESSÁRIA ao
	// pico da rede (pico × (1 + margem)) esse custo não vira gatilho de
	// demissão/hibernação/leilão: sem pagamento de capacidade, apenas se
	// registra o prejuízo. Só a usina EXCEDENTE é candidata, comparando a
	// receita com o custo cheio (reserva desperdiçada).
	const double avail_mw = std::max(0.0, plant.day_avail_mw);
	const double operating = avail_mw > 1e-9
		? std::clamp((gen / 24.0) / avail_mw, 0.0, 1.0)
		: (gen > 0.0 ? 1.0 : 0.0);
	double variable_cost = gen > 0.0
		? std::max(0.0, plant.day_cost) : 0.0;
	if (variable_cost <= 0.0 && gen > 0.0) {
		// Fallback quando a liquidação do dia não rodou (sem energia pronta):
		// O&M + salários proporcionais, sem inventar combustível.
		variable_cost = gen * std::max(0.0, plant.opex_per_mwh)
			+ payroll * operating;
	}
	const double idle_fixed = payroll * (1.0 - operating);
	const double cost = needed ? variable_cost
		: variable_cost + idle_fixed;
	if (revenue + 1e-9 < cost) {
		plant.loss_days += 1;
	} else {
		plant.loss_days = 0;
	}
	if (needed) {
		return;
	}
	if (plant.loss_days >= std::max(1, ws.crisis.layoff_days)
			&& ws.day - plant.last_layoff_day
				>= std::max(1, ws.crisis.layoff_cooldown_days)
			&& plant.jobs > 1.0) {
		const double share = std::clamp(ws.crisis.layoff_share, 0.0, 1.0);
		const double keep = std::max(0.0,
			ws.crisis.layoff_min_jobs_share);
		double cut = std::max(0.0, plant.jobs * share);
		cut = std::min(cut, std::max(0.0, plant.jobs * (1.0 - keep)));
		const double per_job = std::max(0.0, plant.wage)
			* std::max(0.0, ws.crisis.severance_days);
		if (per_job > 0.0) {
			const double affordable = std::floor(
				plant_owner_cash(ws, city, plant) / per_job);
			cut = std::min(cut, std::max(0.0, affordable));
		}
		if (cut >= 1.0 - 1e-9) {
			const Money paid = debit_plant_owner_money(ws, city, plant,
				port_to_money(cut * per_job));
			if (paid.ticks > 0) {
				pay_severance(core, city, paid);
				plant.jobs = std::max(0.0, plant.jobs - cut);
				plant.last_layoff_day = ws.day;
				ws.crisis_layoffs += 1;
				ws.crisis_jobs_cut += cut;
				ws.crisis_severance_paid += paid;
			}
		}
	}
	if (plant.loss_days >= std::max(1, ws.crisis.mothball_days)) {
		plant.mothballed = true;
		plant.mothball_day = ws.day;
		plant.mothball_unpaid_days = 0;
		plant.reopen_signal_days = 0;
		plant.crisis_stage = 5;
		plant.production_efficiency = std::clamp(
			plant.production_efficiency
				* std::clamp(ws.crisis.mothball_efficiency_retention,
					0.0, 1.0), 0.0, 1.0);
		ws.crisis_mothballs += 1;
		return;
	}
	if (plant.loss_days >= std::max(1, ws.crisis.bankrupt_days)) {
		auction_power_plant(ws, plant, bank_money_delta, nullptr);
	}
}

} // namespace

// D-131 (R5): superfície pública do crédito de INVESTIMENTO da cidade. São os
// mesmos helpers internos da escada D-126 — expostos para o forecast da IA não
// reimplementar o teto (0,5 × ativos − dívida) nem o empréstimo.
double city_credit_limit(const WorldState& ws, std::size_t city_index) {
	return city_credit_limit_impl(ws, city_index);
}

bool borrow_city(WorldState& ws, const std::string& city_id, double amount,
		double* out_granted, std::string* error) {
	double granted = 0.0;
	const bool ok = borrow_city_impl(ws, city_id, amount, &granted, error);
	// D-131: o comando `city_borrow`/IA roda fora da fase da crise (o tick já
	// fechou), então o M1 criado não passa por `bank_money_today`; entra no
	// acumulado que os guardas de conservação leem.
	// NÃO chame esta função dentro da escada da crise: lá o delta do dia já
	// entra em `bank_money_today` (`crisis.cpp`/`bank_crisis.cpp`) e o `+=`
	// abaixo contaria o mesmo M1 duas vezes. A escada continua em
	// `borrow_city_impl`.
	if (granted > 0.0) {
		ws.bank_money_delta_total += granted;
	}
	if (out_granted != nullptr) {
		*out_granted = granted;
	}
	return ok;
}

void apply_params(WorldState& ws, const std::map<std::string, double>& values) {
	CrisisParams& p = ws.crisis;
	const auto get = [&values](const char* key, double fallback) {
		const auto found = values.find(key);
		return found == values.end() ? fallback : found->second;
	};
	p.enabled = get("enabled", p.enabled ? 1.0 : 0.0) > 0.5;
	p.cut_days = std::max(0, int(get("cut_days", p.cut_days)));
	p.layoff_days = std::max(0, int(get("layoff_days", p.layoff_days)));
	p.layoff_share = std::clamp(get("layoff_share", p.layoff_share), 0.0, 1.0);
	p.layoff_min_jobs_share = std::clamp(
		get("layoff_min_jobs_share", p.layoff_min_jobs_share), 0.0, 1.0);
	p.severance_days = std::max(0.0,
		get("severance_days", p.severance_days));
	p.layoff_cooldown_days = std::max(1,
		int(get("layoff_cooldown_days", p.layoff_cooldown_days)));
	p.credit_days = std::max(0, int(get("credit_days", p.credit_days)));
	p.credit_working_days = std::max(0.0,
		get("credit_working_days", p.credit_working_days));
	p.credit_asset_share = std::clamp(
		get("credit_asset_share", p.credit_asset_share), 0.0, 1.0);
	p.credit_rate_add = std::max(0.0,
		get("credit_rate_add", p.credit_rate_add));
	p.credit_renegotiation_days = std::max(1,
		int(get("credit_renegotiation_days", p.credit_renegotiation_days)));
	p.credit_penalty = std::clamp(
		get("credit_penalty", p.credit_penalty), 0.0, 1.0);
	p.credit_max_renegotiations = std::max(0,
		int(get("credit_max_renegotiations", p.credit_max_renegotiations)));
	p.liquidate_days = std::max(0,
		int(get("liquidate_days", p.liquidate_days)));
	p.liquidation_discount = std::clamp(
		get("liquidation_discount", p.liquidation_discount), 0.0, 1.0);
	p.liquidation_share = std::clamp(
		get("liquidation_share", p.liquidation_share), 0.0, 1.0);
	p.mothball_days = std::max(0,
		int(get("mothball_days", p.mothball_days)));
	p.mothball_opex_share = std::clamp(
		get("mothball_opex_share", p.mothball_opex_share), 0.0, 1.0);
	p.mothball_efficiency_retention = std::clamp(
		get("mothball_efficiency_retention",
			p.mothball_efficiency_retention), 0.0, 1.0);
	p.reopen_cost_per_capacity = std::max(0.0,
		get("reopen_cost_per_capacity", p.reopen_cost_per_capacity));
	p.reopen_signal_days = std::max(1,
		int(get("reopen_signal_days", p.reopen_signal_days)));
	p.mothball_grace_days = std::max(1,
		int(get("mothball_grace_days", p.mothball_grace_days)));
	p.bankrupt_days = std::max(1,
		int(get("bankrupt_days", p.bankrupt_days)));
	p.auction_discount = std::clamp(
		get("auction_discount", p.auction_discount), 0.0, 1.0);
	p.auction_state_share = std::clamp(
		get("auction_state_share", p.auction_state_share), 0.0, 1.0);
	p.farm_area_reduction = std::clamp(
		get("farm_area_reduction", p.farm_area_reduction), 0.0, 1.0);
	p.farm_area_reduction_days = std::max(0,
		int(get("farm_area_reduction_days", p.farm_area_reduction_days)));
	p.power_reserve_margin = std::clamp(
		get("power_reserve_margin", p.power_reserve_margin), 0.0, 1.0);
}

std::map<std::string, double> params_map(const WorldState& ws) {
	const CrisisParams& p = ws.crisis;
	return {
		{"enabled", p.enabled ? 1.0 : 0.0},
		{"cut_days", double(p.cut_days)},
		{"layoff_days", double(p.layoff_days)},
		{"layoff_share", p.layoff_share},
		{"layoff_min_jobs_share", p.layoff_min_jobs_share},
		{"severance_days", p.severance_days},
		{"layoff_cooldown_days", double(p.layoff_cooldown_days)},
		{"credit_days", double(p.credit_days)},
		{"credit_working_days", p.credit_working_days},
		{"credit_asset_share", p.credit_asset_share},
		{"credit_rate_add", p.credit_rate_add},
		{"credit_renegotiation_days", double(p.credit_renegotiation_days)},
		{"credit_penalty", p.credit_penalty},
		{"credit_max_renegotiations", double(p.credit_max_renegotiations)},
		{"liquidate_days", double(p.liquidate_days)},
		{"liquidation_discount", p.liquidation_discount},
		{"liquidation_share", p.liquidation_share},
		{"mothball_days", double(p.mothball_days)},
		{"mothball_opex_share", p.mothball_opex_share},
		{"mothball_efficiency_retention", p.mothball_efficiency_retention},
		{"reopen_cost_per_capacity", p.reopen_cost_per_capacity},
		{"reopen_signal_days", double(p.reopen_signal_days)},
		{"mothball_grace_days", double(p.mothball_grace_days)},
		{"bankrupt_days", double(p.bankrupt_days)},
		{"auction_discount", p.auction_discount},
		{"auction_state_share", p.auction_state_share},
		{"farm_area_reduction", p.farm_area_reduction},
		{"farm_area_reduction_days", double(p.farm_area_reduction_days)},
		{"power_reserve_margin", p.power_reserve_margin},
	};
}

bool layoff(WorldState& ws, SimCore& core, const std::string& city_id,
		const std::string& building_id, double share, std::string* error) {
	Building* building = find_building(ws, city_id, building_id);
	City* city = find_city(ws, city_id);
	if (building == nullptr || city == nullptr) {
		if (error != nullptr) {
			*error = "construcao/cidade desconhecida";
		}
		return false;
	}
	if (building->mothballed || building->bankrupt) {
		if (error != nullptr) {
			*error = "construcao hibernada/falida";
		}
		return false;
	}
	const double requested = share > 0.0 ? share : ws.crisis.layoff_share;
	const double keep = std::max(0.0, ws.crisis.layoff_min_jobs_share);
	double cut = std::max(0.0, building->jobs * std::clamp(requested, 0.0, 1.0));
	cut = std::min(cut, std::max(0.0, building->jobs * (1.0 - keep)));
	const double per_job = std::max(0.0, building->wage)
		* std::max(0.0, ws.crisis.severance_days);
	if (cut < 1.0 - 1e-9 || per_job <= 0.0) {
		if (error != nullptr) {
			*error = "sem vagas ou salario para demitir";
		}
		return false;
	}
	const double affordable = std::floor(
		owner_cash(ws, *city, *building) / per_job);
	cut = std::min(cut, std::max(0.0, affordable));
	if (cut < 1.0 - 1e-9) {
		if (error != nullptr) {
			*error = "caixa insuficiente para a rescisao";
		}
		return false;
	}
	// B9: rescisao quantizada UMA vez; o dono paga EXATAMENTE o que as
	// familias recebem (o EFETIVO devolvido pela porta do dono).
	const Money paid = debit_owner(ws, *city, *building,
		port_to_money(cut * per_job));
	if (paid.ticks <= 0) {
		if (error != nullptr) {
			*error = "caixa insuficiente para a rescisao";
		}
		return false;
	}
	pay_severance(core, *city, paid);
	building->jobs = std::max(0.0, building->jobs - cut);
	building->workers = std::min(building->workers, building->jobs);
	building->last_layoff_day = ws.day;
	building->crisis_stage = std::max(building->crisis_stage, 2);
	ws.crisis_layoffs += 1;
	ws.crisis_jobs_cut += cut;
	ws.crisis_severance_paid += paid;
	return true;
}

bool borrow_working_capital(WorldState& ws, SimCore& core,
		const std::string& city_id, double amount, std::string* error) {
	(void)core;
	City* city = find_city(ws, city_id);
	if (city == nullptr) {
		if (error != nullptr) {
			*error = "cidade desconhecida";
		}
		return false;
	}
	const std::size_t city_index = static_cast<std::size_t>(
		city - ws.cities.data());
	double need = amount;
	if (!(need > 0.0)) {
		double daily = 0.0;
		if (city_index < ws.buildings_by_city.size()) {
			for (const int bi : ws.buildings_by_city[city_index]) {
				daily += building_daily_cost(
					ws.buildings[static_cast<std::size_t>(bi)]);
			}
		}
		need = std::max(0.0, ws.crisis.credit_working_days * daily
			- std::max(0.0, city->firm_liquidity()));
	}
	const double limit = city_credit_limit_impl(ws, city_index);
	const double ask = std::min(need, limit);
	if (!(ask > 1e-9)) {
		if (error != nullptr) {
			*error = "sem limite de credito de giro";
		}
		return false;
	}
	double granted = 0.0;
	const bool ok = borrow_city_impl(ws, city_id, ask, &granted, error);
	// D-131: a API de giro (comando/IA) roda fora da fase da crise, depois de
	// o tick fechar; o M1 criado aqui entra direto no acumulado auditável.
	if (granted > 0.0) {
		ws.bank_money_delta_total += granted;
	}
	return ok;
}

bool borrow_plant_working_capital(WorldState& ws, SimCore& core,
		PowerPlant& plant, double amount, double* out_granted,
		double* bank_money_delta) {
	(void)core;
	if (out_granted != nullptr) {
		*out_granted = 0.0;
	}
	if (!(amount > 1e-9) || plant.city_index < 0
			|| plant.city_index >= static_cast<int>(ws.cities.size())) {
		return false;
	}
	City& city = ws.cities[static_cast<std::size_t>(plant.city_index)];
	double granted = 0.0;
	if (!plant.owner_group.empty()) {
		Group* group = find_group(ws, plant.owner_group);
		if (group == nullptr) {
			return false;
		}
		const double limit = std::max(0.0,
			bank::credit_limit(ws, *group));
		const double ask = std::min(amount, limit);
		if (!(ask > 1e-9)
				|| !borrow_group(ws, *group, ask, &granted, nullptr)) {
			return false;
		}
		// O D-126 credita o dono; a usina recebe o valor no proprio caixa.
		// B6: a usina credita ticks; a fracao de tick fica com o grupo.
		const double moved = group->pay_cash(granted);
		const Money moved_money = port_to_money_bounded(moved, moved);
		plant.cash += moved_money;
		if (moved + 1e-9 < granted) {
			group->cash += granted - moved;
		}
		if (moved - port_to_double(moved_money) > 1e-12) {
			group->cash += moved - port_to_double(moved_money);
		}
		if (std::getenv("OGS_BANK_TRACE") != nullptr) {
			std::fprintf(stdout,
				"[plant-loan] day=%d plant=%s granted=%.9f moved=%.9f\n",
				ws.day, plant.id.c_str(), granted, moved);
		}
	} else {
		const std::size_t city_index = static_cast<std::size_t>(
			plant.city_index);
		const double limit = city_credit_limit_impl(ws, city_index);
		const double ask = std::min(amount, limit);
		if (!(ask > 1e-9) || !borrow_city_impl(ws, city.id, ask,
				&granted, nullptr)) {
			return false;
		}
		const double moved = city.firm_pay(granted);
		// B6: mesma porta da perna de grupo; o residuo de tick fica na firma.
		const Money moved_money = port_to_money_bounded(moved, moved);
		plant.cash += moved_money;
		if (moved + 1e-9 < granted) {
			city.firm_receive(granted - moved);
		}
		if (moved - port_to_double(moved_money) > 1e-12) {
			city.firm_receive(moved - port_to_double(moved_money));
		}
		if (std::getenv("OGS_BANK_TRACE") != nullptr) {
			std::fprintf(stdout,
				"[plant-loan] day=%d plant=%s granted=%.9f moved=%.9f\n",
				ws.day, plant.id.c_str(), granted, moved);
		}
	}
	if (granted > 0.0 && bank_money_delta != nullptr) {
		*bank_money_delta += granted;
	}
	if (out_granted != nullptr) {
		*out_granted = granted;
	}
	return granted > 0.0;
}

bool liquidate_stock(WorldState& ws, SimCore& core, const std::string& city_id,
		const std::string& building_id, double share, std::string* error) {
	(void)core;
	Building* building = find_building(ws, city_id, building_id);
	City* city = find_city(ws, city_id);
	if (building == nullptr || city == nullptr) {
		if (error != nullptr) {
			*error = "construcao/cidade desconhecida";
		}
		return false;
	}
	if (building->output_product < 0
			|| building->output_product >= ws.products) {
		if (error != nullptr) {
			*error = "construcao sem produto";
		}
		return false;
	}
	const std::size_t city_index = static_cast<std::size_t>(
		city - ws.cities.data());
	Market& market = city->markets[building->output_product];
	const double price = std::max(0.0, market.price);
	if (price <= 1e-12 || market.stock <= 1e-12) {
		if (error != nullptr) {
			*error = "sem estoque/preco para liquidar";
		}
		return false;
	}
	const double fraction = std::clamp(
		share > 0.0 ? share : ws.crisis.liquidation_share, 0.0, 1.0);
	double tons = std::max(0.0, market.stock)
		* stock_share(ws, city_index, *building) * fraction;
	const double unit = price * (1.0 - std::clamp(
		ws.crisis.liquidation_discount, 0.0, 1.0));
	if (unit <= 1e-12 || tons <= 1e-12) {
		if (error != nullptr) {
			*error = "estoque atribuido insuficiente";
		}
		return false;
	}
	// B9: o valor e' quantizado UMA vez; a compra do exterior (money_total,
	// assinado por desenho), o credito ao dono e o acumulador usam o MESMO
	// `Money` - nenhuma ponta fica com fracao de tick.
	const Money value = port_to_money(tons * unit);
	if (value.ticks <= 0) {
		if (error != nullptr) {
			*error = "exterior sem caixa para a liquidacao";
		}
		return false;
	}
	const double value_units = port_to_double(value);
	// O caixa do exterior pode ficar negativo por design (é o espelho do
	// comércio): a compra de liquidação entra inteira, sem truncar o lote.
	// R3.0 (sonda): liquidacao de crise - o fantasma compra o lote inteiro.
	ws.r3.note("crisis_liquidation", city->nation, value_units);
	ws.foreign_cash -= value;
	// R3e: o fantasma compra o lote (exportacao de bens CA +value; dF = -value).
	bop::note_x(ws, city->nation, "crisis_liquidation", -value_units,
		value_units, 0.0);
	market.stock = std::max(0.0, market.stock - tons);
	credit_owner(ws, *city, *building, value);
	building->last_liquidation_day = ws.day;
	building->crisis_stage = std::max(building->crisis_stage, 4);
	ws.crisis_liquidations += 1;
	ws.crisis_liquidated_t += tons;
	ws.crisis_liquidated_value += value;
	return true;
}

bool mothball(WorldState& ws, SimCore& core, const std::string& city_id,
		const std::string& building_id, std::string* error) {
	Building* building = find_building(ws, city_id, building_id);
	if (building == nullptr) {
		if (error != nullptr) {
			*error = "construcao desconhecida";
		}
		return false;
	}
	if (building->mothballed) {
		if (error != nullptr) {
			*error = "construcao ja hibernada";
		}
		return false;
	}
	// R5d: a planta hibernada DEMITE os trabalhadores do dia (workers lido
	// antes de zerar a folha). O consumo fica no próximo `labor_day`.
	City* city = find_city(ws, city_id);
	if (city != nullptr) {
		core.record_plant_layoffs(*city, *building);
	}
	building->mothballed = true;
	building->mothball_day = ws.day;
	building->mothball_unpaid_days = 0;
	building->reopen_signal_days = 0;
	building->crisis_stage = 5;
	building->production_efficiency = std::clamp(
		building->production_efficiency
			* std::clamp(ws.crisis.mothball_efficiency_retention, 0.0, 1.0),
		0.0, 1.0);
	ws.crisis_mothballs += 1;
	return true;
}

double reopen_cost(const WorldState& ws, const Building& building,
		double demand) {
	const double rate = std::max(0.0, ws.crisis.reopen_cost_per_capacity);
	const double nominal = std::max(0.0, building.capacity);
	// OFF: caminho legado, expressao por expressao.
	if (!ws.day0_goods) {
		// B5a: custo de reabertura e' dinheiro de ledger - quantizado UMA vez.
		return port_to_double(port_to_money(nominal * rate));
	}
	// §17.14/§17.16 (C-REOPEN): o premio de reabertura acompanha o porte que a
	// planta REALIZA/PRECISA, nao o nome da capacidade. A capacidade operada
	// (output_scale) e a eficiencia corrente entram uma vez; a demanda a
	// servir e' o fluxo do mercado do produto, capado pelo que a planta
	// consegue operar. Nao ha piso inventado: sem demanda e sem operacao
	// recente nao ha porte a reabrir.
	const double operable = nominal
		* std::clamp(building.output_scale, 0.0, 1.0);
	const double realized = operable
		* std::clamp(building.last_utilization, 0.0, 1.0)
		* std::clamp(building.production_efficiency, 0.0, 1.0);
	const double needed = std::isfinite(demand)
		? std::clamp(demand, 0.0, operable) : 0.0;
	// B5a: custo de reabertura e' dinheiro de ledger - quantizado UMA vez,
	// entao o portao e o debito enxergam o MESMO numero em ticks.
	return port_to_double(port_to_money(
		std::clamp(std::max(realized, needed), 0.0, operable) * rate));
}

bool reopen(WorldState& ws, SimCore& core, const std::string& city_id,
		const std::string& building_id, std::string* error) {
	(void)core;
	Building* building = find_building(ws, city_id, building_id);
	City* city = find_city(ws, city_id);
	if (building == nullptr || city == nullptr) {
		if (error != nullptr) {
			*error = "construcao/cidade desconhecida";
		}
		return false;
	}
	if (!building->mothballed) {
		if (error != nullptr) {
			*error = "construcao nao esta hibernada";
		}
		return false;
	}
	double demand = 0.0;
	if (building->output_product >= 0
			&& building->output_product < ws.products) {
		const Market& market = city->markets[building->output_product];
		demand = std::max(0.0, std::max(market.desired, market.demand));
	}
	// `reopen_cost` ja' devolve ticks (B5a): o portao e o debito comparam o
	// mesmo valor. B9: o custo e o EFETIVO ficam em `Money`; a tolerancia de
	// 1 tick pos-debito e' a mesma do contrato.
	const Money cost = port_to_money(reopen_cost(ws, *building, demand));
	const Money paid = debit_owner(ws, *city, *building, cost);
	if (paid.ticks + 1 < cost.ticks) {
		if (paid.ticks > 0) {
			credit_owner(ws, *city, *building, paid);
		}
		if (error != nullptr) {
			*error = "caixa insuficiente para reabrir";
		}
		return false;
	}
	city->service_receive(port_to_double(paid));
	building->mothballed = false;
	building->mothball_day = -1;
	building->mothball_unpaid_days = 0;
	building->reopen_signal_days = 0;
	building->reopen_paid_today = paid;
	ws.crisis_reopens += 1;
	ws.crisis_reopen_paid += paid;
	return true;
}

bool auction(WorldState& ws, SimCore& core, const std::string& city_id,
		const std::string& building_id, std::string* error,
		double* bank_money_delta) {
	Building* building = find_building(ws, city_id, building_id);
	if (building == nullptr) {
		if (error != nullptr) {
			*error = "construcao desconhecida";
		}
		return false;
	}
	return auction_building(ws, core, *building, bank_money_delta, error);
}

void phase(WorldState& ws, SimCore& core, double* bank_money_delta) {
	if (!ws.crisis.enabled) {
		return;
	}
	if (bank_money_delta != nullptr) {
		*bank_money_delta = 0.0;
	}
	// R2c: sonda de dinheiro por secao (env `OGS_BANK_TRACE`). So leitura.
	double probe_money = 0.0;
	double probe_bank = 0.0;
	const auto probe = [&](const char* name) {
		if (std::getenv("OGS_BANK_TRACE") == nullptr) {
			return;
		}
		const double money = bank_crisis::probe_money_total(ws);
		const double bank = bank_money_delta != nullptr
			? *bank_money_delta : 0.0;
		std::fprintf(stdout,
			"[bank-trace] day=%d crisis=%s d_money=%.6f d_bank=%.6f\n",
			ws.day, name, money - probe_money, bank - probe_bank);
		probe_money = money;
		probe_bank = bank;
	};
	// Sem a env a sonda nao calcula nada (custo zero, sem efeito no mundo).
	if (std::getenv("OGS_BANK_TRACE") != nullptr) {
		probe_money = bank_crisis::probe_money_total(ws);
	}
	// 1. Construções (inclui refinarias e fazendas), na ordem do save.
	// FB b2: com a sub-chave industrial ON, o canal b2 decide QUANDO encolher/
	// hibernar/fechar (e chama as acoes C6 abaixo); o relogio legado de
	// `loss_days` nao pode antecipar a saida. OFF mantem o caminho de sempre.
	const bool b2_buildings = ws.investment_endogenous
		&& ws.investment_endogenous_industry;
	// F2/a4 (B2B v1): a reabertura tambem olha a DEMANDA. So' com o canal
	// ligado (OFF byte-identico); sem demanda a mina reabriria para operar a
	// zero, tomar prejuizo e hibernar de novo (churn 246/258).
	const bool b2b_demand_gate = ws.external_rework.b2b_v1
		&& ws.external_rework.national_layer
		&& ws.external_rework.world_trade;
	for (Building& building : ws.buildings) {
		if (b2_buildings) {
			break;
		}
		if (building.bankrupt || building.strategic) {
			continue;
		}
		City* city = find_city(ws, building.city);
		if (city == nullptr) {
			continue;
		}
		const std::size_t city_index = static_cast<std::size_t>(
			city - ws.cities.data());
		// Fazenda: reduz a área para a próxima safra (uma vez por episódio).
		if (!building.mothballed
				&& building.recipe < 0 && building.input_product < 0
				&& building.output_product >= 0
				&& !building.farm_area_reduced
				&& building.loss_days
					>= std::max(1, ws.crisis.farm_area_reduction_days)) {
			const auto found = ws.crop_plan_lookup.find(
				city->id + "|" + std::to_string(building.output_product));
			if (found != ws.crop_plan_lookup.end()) {
				const int plan_index = found->second;
				if (plan_index >= 0
						&& plan_index < static_cast<int>(ws.crop_plans.size())) {
					CropPlan& plan = ws.crop_plans[
						static_cast<std::size_t>(plan_index)];
					plan.area_scale = std::clamp(plan.area_scale
						* (1.0 - std::clamp(
							ws.crisis.farm_area_reduction, 0.0, 1.0)),
						0.10, 1.0);
					building.farm_area_reduced = true;
					building.crisis_stage = std::max(
						building.crisis_stage, 1);
					ws.crisis_farm_area_reductions += 1;
				}
			}
		}
		if (building.mothballed) {
			// B9: a manutencao e' quantizada UMA vez; o dono paga o MESMO
			// `Money` que os servicos recebem (`paid_opex` guarda o efetivo).
			const Money maintenance = port_to_money(
				std::max(0.0, port_to_double(building.opex))
					* std::clamp(ws.crisis.mothball_opex_share, 0.0, 1.0));
			const Money paid = debit_owner(ws, *city, building, maintenance);
			if (paid.ticks > 0) {
				city->service_receive(port_to_double(paid));
				building.paid_opex = paid;
			}
			if (paid.ticks < maintenance.ticks) {
				building.mothball_unpaid_days += 1;
			} else {
				building.mothball_unpaid_days = 0;
			}
			const bool output_known = building.output_product >= 0
				&& building.output_product < ws.products;
			const double price = output_known
				? std::max(0.0,
					city->markets[building.output_product].price) : 0.0;
			const double demand = output_known
				? std::max(0.0,
					std::max(city->markets[building.output_product].desired,
						city->markets[building.output_product].demand))
				: 0.0;
			const double unit = std::max(0.0, building.capacity) > 1e-9
				? (std::max(0.0, port_to_double(building.opex))
					+ std::max(0.0, building.jobs)
						* std::max(0.0, building.wage))
					/ std::max(0.0, building.capacity)
				: 0.0;
			const bool demand_signal = !b2b_demand_gate
				|| demand > 1e-9;
			if (price > unit * 1.05 && unit > 0.0 && demand_signal) {
				building.reopen_signal_days += 1;
			} else {
				building.reopen_signal_days = 0;
			}
			if (building.reopen_signal_days
					>= std::max(1, ws.crisis.reopen_signal_days)
					&& owner_cash(ws, *city, building) + 1e-9
						>= reopen_cost(ws, building, demand)) {
				reopen(ws, core, building.city, building.id, nullptr);
			}
			if (building.mothball_unpaid_days
					>= std::max(1, ws.crisis.mothball_grace_days)) {
				auction_building(ws, core, building, bank_money_delta,
					nullptr);
			}
			continue;
		}
		// 2. Demissão (determinística; sem caixa, a parte não paga não demite).
		if (building.loss_days >= std::max(1, ws.crisis.layoff_days)
				&& ws.day - building.last_layoff_day
					>= std::max(1, ws.crisis.layoff_cooldown_days)
				&& building.jobs > 1.0) {
			layoff(ws, core, building.city, building.id,
				ws.crisis.layoff_share, nullptr);
		}
		// 3. Crédito de capital de giro.
		if (building.loss_days >= std::max(1, ws.crisis.credit_days)
				&& ws.day - building.last_credit_day
					>= std::max(1, ws.crisis.credit_days)) {
			const double daily = building_daily_cost(building);
			const double need = std::max(0.0,
				ws.crisis.credit_working_days * daily
				- owner_cash(ws, *city, building));
			if (need > 1e-9) {
				Group* group = owner_group(ws, building);
				double granted = 0.0;
				if (group != nullptr) {
					const double limit = std::max(0.0,
						bank::credit_limit(ws, *group));
					if (limit > 1e-9 && borrow_group(ws, *group,
							std::min(need, limit), &granted, nullptr)) {
						if (bank_money_delta != nullptr) {
							*bank_money_delta += granted;
						}
						building.last_credit_day = ws.day;
						building.crisis_stage = std::max(
							building.crisis_stage, 3);
					}
				} else if (city_credit_limit_impl(ws, city_index) > 1e-9
						&& borrow_city_impl(ws, city->id,
							std::min(need,
								city_credit_limit_impl(ws, city_index)),
							&granted, nullptr)) {
					if (bank_money_delta != nullptr) {
						*bank_money_delta += granted;
					}
					building.last_credit_day = ws.day;
					building.crisis_stage = std::max(
						building.crisis_stage, 3);
				}
			}
		}
		// 4. Liquidação de estoque com desconto.
		if (building.loss_days >= std::max(1, ws.crisis.liquidate_days)
				&& ws.day - building.last_liquidation_day
					>= std::max(1, ws.crisis.credit_days)
				&& liquidate_stock(ws, core, building.city, building.id,
					ws.crisis.liquidation_share, nullptr)) {
			building.crisis_stage = std::max(building.crisis_stage, 4);
		}
		// 5. Hibernação.
		if (building.loss_days >= std::max(1, ws.crisis.mothball_days)) {
			mothball(ws, core, building.city, building.id, nullptr);
			continue;
		}
		// 6. Falência -> leilão (o prédio não some; sem comprador, remove).
		if (building.loss_days >= std::max(1, ws.crisis.bankrupt_days)) {
			auction_building(ws, core, building, bank_money_delta, nullptr);
		}
	}
	// 2. Serviços: crédito de giro agregado quando o caixa do setor está sem
	// fôlego e algum negócio acumulou prejuízo. Mesmo credor/limite da cidade.
	probe("buildings");
	for (std::size_t index = 0; index < ws.service_businesses.size();
			++index) {
		const ServiceBusiness& business = ws.service_businesses[index];
		if (business.bankrupt || business.loss_days
				< std::max(1, ws.crisis.credit_days)) {
			continue;
		}
		City* city = find_city(ws, business.city);
		if (city == nullptr) {
			continue;
		}
		if (city->service_liquidity() >= std::max(0.0, city->service_wage_bill)
				* std::max(1.0, ws.crisis.credit_working_days)) {
			continue;
		}
		if (city->firm_debt.ticks > 0
				|| city->firm_credit_arrears > 1e-9) {
			continue;
		}
		const double need = std::max(0.0,
			ws.crisis.credit_working_days
				* (std::max(0.0, city->service_wage_bill)
					+ std::max(0.0, city->service_input_cost))
				- std::max(0.0, city->service_liquidity()));
		const std::size_t city_index = static_cast<std::size_t>(
			city - ws.cities.data());
		const double limit = city_credit_limit_impl(ws, city_index);
		if (need > 1e-9 && limit > 1e-9) {
			double granted = 0.0;
			if (borrow_city_impl(ws, city->id, std::min(need, limit), &granted,
					nullptr) && bank_money_delta != nullptr) {
				*bank_money_delta += granted;
			}
		}
	}
	// 3. Usinas (mesmas regras das construções: corte, demissão, hibernação e
	// leilão; sem estoque de produto para liquidar). D-126 (correção): a
	// necessidade é calculada UMA vez por rede, antes do laço, e só a usina
	// excedente ao pico × (1 + margem de reserva) é candidata.
	probe("services");
	const std::vector<char> power_needed = plant_necessity(ws);
	for (std::size_t index = 0; index < ws.power_plants.size(); ++index) {
		react_power(ws, core, ws.power_plants[index],
			index < power_needed.size() && power_needed[index] != 0,
			bank_money_delta);
	}
	// Remove usinas sem comprador no leilão (regra antiga de falência).
	for (auto it = ws.power_plants.begin(); it != ws.power_plants.end();) {
		if (it->bankrupt) {
			// B1: o caixa proprio da usina nao pode sumir com a remocao (o
			// dinheiro ja' e' do mundo). Volta ao dono/cidade; no OFF e' 0.
			if (it->cash.ticks > 0 && it->city_index >= 0
					&& it->city_index < static_cast<int>(
						ws.cities.size())) {
				City& city = ws.cities[
					static_cast<std::size_t>(it->city_index)];
				// B6: o caixa da usina e' `Money`; a unica conversao e' na
				// fronteira com os campos legados que ainda sao `double`.
				const double own_cash = port_to_double(it->cash);
				Group* group = it->owner_group.empty() ? nullptr
					: find_group(ws, it->owner_group);
				if (group != nullptr) {
					group->cash += own_cash;
				} else {
					city.government_budget += own_cash;
				}
				it->cash = Money{};
			}
			it = ws.power_plants.erase(it);
			continue;
		}
		++it;
	}
	probe("power");
}

} // namespace crisis

void SimCore::phase_crisis() {
	double bank_money_delta = 0.0;
	crisis::phase(ws_, *this, &bank_money_delta);
	ws_.bank_money_today += bank_money_delta;
}

} // namespace ogs
