// §13 (R6) — CRÉDITO DE SAFRA (custeio). Perfil de GIRO SAZONAL do módulo
// único de crédito: mesma infraestrutura de `bank::lend` (claim/debt/banco),
// mesmo servicing (`bank_period`) e mesmo calote (cfa67681) do crédito de
// capacidade (§12). O que é próprio do perfil é só elegibilidade e
// dimensionamento (docs/economy/seasonal_credit.md §2-§3).
//
// Dinheiro só em `Money`/ticks pelas portas do `money.h`: o valor concedido
// já sai quantizado de `bank::lend` (`out_money`), é transferido ao pool da
// cidade com o MESMO `Money`, o carimbo é guardado em `Money` e o estorno
// reduz cidade, grupo e banco pelo MESMO valor (sem segunda quantização).
#include "../../seasonal_credit.h"

#include "../../agriculture.h"
#include "../../agriculture_demand.h"
#include "../../bank.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_core.h"
#include "../money/money_internal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ogs {

namespace seasonal_credit {

namespace {

std::string owner_group_id(const std::string& owner) {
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
	return std::string();
}

Group* find_group(WorldState& ws, const std::string& id) {
	if (id.empty()) {
		return nullptr;
	}
	for (Group& group : ws.groups) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

// Último dia (dia absoluto do jogo) da instância da janela de plantio cujo
// ano de início é `window_year`. Percorre o calendário em vez de somar dias:
// janela que vira o ano e ano bissexto saem certos sem fórmula paralela.
int plant_window_close_day(int today_day, int start_doy, int end_doy,
		int window_year) {
	const int length = window_length(start_doy, end_doy);
	if (length <= 0) {
		return -1;
	}
	for (int offset = 0; offset <= 800; ++offset) {
		const GameDate date = game_date_from_day(today_day + offset);
		const int position = window_position(date.doy, start_doy, end_doy);
		if (position < 0) {
			continue;
		}
		if (window_start_year(date.year, date.doy, start_doy)
				!= window_year) {
			continue;
		}
		if (position == length - 1) {
			return today_day + offset;
		}
	}
	return -1;
}

void sort_stamps(City& city) {
	std::sort(city.agri_seasonal_credit_room.begin(),
		city.agri_seasonal_credit_room.end(),
		[](const City::SeasonalCreditGrant& a,
				const City::SeasonalCreditGrant& b) {
			if (a.product != b.product) {
				return a.product < b.product;
			}
			if (a.crop_product != b.crop_product) {
				return a.crop_product < b.crop_product;
			}
			if (a.season_index != b.season_index) {
				return a.season_index < b.season_index;
			}
			if (a.window_year != b.window_year) {
				return a.window_year < b.window_year;
			}
			if (a.close_day != b.close_day) {
				return a.close_day < b.close_day;
			}
			if (a.group_id != b.group_id) {
				return a.group_id < b.group_id;
			}
			return a.bank_id < b.bank_id;
		});
}

void refuse(WorldState& ws, const char* reason) {
	++ws.seasonal_credit_refused[reason];
}

}  // namespace

Money stamp_total(const City& city, int product) {
	return city.agri_seasonal_credit_room_total(product);
}

double stamp_total_units(const City& city, int product) {
	return port_to_double(stamp_total(city, product));
}

Money consume_stamp(City& city, int product, double covered_units) {
	if (!(covered_units > 0.0) || product < 0) {
		return Money{};
	}
	const Money total = city.agri_seasonal_credit_room_total(product);
	if (total.ticks <= 0) {
		return Money{};
	}
	const double total_units = port_to_double(total);
	Money want = covered_units >= total_units - 1e-9
		? total : port_to_money_floor(covered_units);
	if (want.ticks <= 0) {
		return Money{};
	}
	Money left = want;
	for (City::SeasonalCreditGrant& grant
			: city.agri_seasonal_credit_room) {
		if (left.ticks <= 0) {
			break;
		}
		if (grant.product != product || grant.room.ticks <= 0) {
			continue;
		}
		const Money take = std::min(grant.room, left);
		grant.room -= take;
		left -= take;
	}
	return want - left;
}

bool has_stamp(const City& city) {
	for (const City::SeasonalCreditGrant& grant
			: city.agri_seasonal_credit_room) {
		if (grant.room.ticks > 0) {
			return true;
		}
	}
	return false;
}

Money refund_due(WorldState& ws, City& city) {
	Money refunded_total = Money{};
	for (auto it = city.agri_seasonal_credit_room.begin();
			it != city.agri_seasonal_credit_room.end();) {
		City::SeasonalCreditGrant& grant = *it;
		if (grant.room.ticks <= 0) {
			it = city.agri_seasonal_credit_room.erase(it);
			continue;
		}
		if (grant.close_day < 0 || ws.day < grant.close_day) {
			++it;
			continue;
		}
		Group* group = find_group(ws, grant.group_id);
		const auto bank_found = ws.banks.find(grant.bank_id);
		Bank* bank = bank_found == ws.banks.end()
			? nullptr : &bank_found->second;
		BankLoan* claim = group != nullptr && bank != nullptr
			? bank::find_loan_mut(group->debt_claims, bank->id) : nullptr;
		if (group == nullptr || bank == nullptr || claim == nullptr) {
			// Sem tomador/claim correspondente (save editado ou calote já
			// executado): não há o que abater; o carimbo não vira crédito
			// órfão nem trava a próxima safra.
			it = city.agri_seasonal_credit_room.erase(it);
			continue;
		}
		// O dinheiro do carimbo está no pool de firmas; o estorno só pode
		// devolver o que existe nele e o que ainda há nos dois lados do claim.
		Money city_available = city.unified_cash
			? std::max(Money{}, city.firm_sub)
			: std::max(Money{}, city.firm_cash);
		Money want = std::min({
			grant.room, claim->principal, group->debt, bank->loans,
			bank->deposits, city_available });
		if (want.ticks <= 0) {
			// Cidade sem caixa hoje: tenta de novo no próximo dia (o carimbo
			// permanece com o fecho da janela já vencido).
			++it;
			continue;
		}
		// 1. cidade -> grupo (mesmo `Money` nos dois lados).
		const double moved_units = city.firm_pay(port_to_double(want));
		const Money moved = port_to_money_floor(moved_units);
		if (moved.ticks <= 0) {
			++it;
			continue;
		}
		group->cash += moved;
		// 2. grupo -> banco: reduz o principal do claim pelo MESMO valor
		// (mesmo caminho do servicing: caixa do grupo sai, depósito do banco
		// é queimado, `bank.loans`/`group.debt`/claim caem juntos). Sem juro
		// sobre o estornado: o carimbo volta e o principal cai pelo mesmo X.
		Money repay_cap = std::min({
			moved, claim->principal, group->debt, bank->loans,
			bank->deposits });
		if (repay_cap.ticks > 0) {
			const Money paid_back = group->pay_cash_money(repay_cap);
			const Money applied = std::min({
				paid_back, claim->principal, group->debt, bank->loans,
				bank->deposits });
			if (applied.ticks > 0) {
				bank->deposits -= applied;
				bank->loans -= applied;
				group->debt -= applied;
				claim->principal -= applied;
				if (claim->principal.ticks <= 0
						&& claim->arrears <= 1e-9) {
					claim->interest_carry = 0;
				}
				const Money season_cut = std::min(
					group->credit_season_outstanding, applied);
				group->credit_season_outstanding -= season_cut;
				group->credit_repaid += port_to_double(applied);
				ws.seasonal_credit_refunded += applied;
				ws.seasonal_credit_repaid += applied;
				// Dinheiro bancário destruído: o depósito queimado sai do
				// M1 e o invariante do dia soma este delta em
				// `bank_money_today` (mesma convenção do servicing).
				ws.bank_money_today -= port_to_double(applied);
				refunded_total += applied;
				grant.room -= applied;
			}
		}
		if (grant.room.ticks <= 0) {
			it = city.agri_seasonal_credit_room.erase(it);
		} else {
			++it;
		}
	}
	return refunded_total;
}

}  // namespace seasonal_credit

namespace {

struct SeasonalCandidate {
	std::size_t plan_index = 0;
	int season_index = 0;
	int product = -1;
	int city_index = -1;
	int plant_delta = 0;
	int window_year = 0;
	int close_day = -1;
	std::size_t building_index = 0;
	std::string group_id;
	std::string bank_id;
	double shortfall = 0.0;
	double window_v = 0.0;
	double limit = 0.0;
	double requested = 0.0;
};

}  // namespace

// §13.3.4: desembolso no dia em que `plant_delta == seasonal_credit_lead_days`
// (a cadência é o próprio calendário do `CropPlan`). Roda imediatamente antes
// de `phase_agriculture` para o lote diário do plantio consumir o room.
void SimCore::phase_seasonal_credit() {
	OGS_SIM_PHASE_BEGIN();
	ws_.seasonal_credit_roll_day();
	if (!bank::seasonal_credit_enabled(ws_)) {
		OGS_SIM_PHASE_LAP(kPhaseSeasonalCredit);
		return;
	}
	if (!ws_.crop_index_ready) {
		rebuild_crop_indexes();
	}
	const GameDate today = game_date_from_day(ws_.day);
	const int year_days = std::max(1, game_year_days(today.year));
	const int lead = bank::seasonal_credit_lead_days(ws_);
	const double revenue_share =
		bank::seasonal_credit_revenue_share(ws_);
	const int fert = fertilizer_product_index(ws_);
	if (fert < 0 || fert >= ws_.products) {
		OGS_SIM_PHASE_LAP(kPhaseSeasonalCredit);
		return;
	}
	std::vector<SeasonalCandidate> candidates;

	for (std::size_t pi = 0; pi < ws_.crop_plans.size(); ++pi) {
		CropPlan& plan = ws_.crop_plans[pi];
		if (plan.city_index < 0
				|| plan.city_index >= static_cast<int>(ws_.cities.size())) {
			continue;
		}
		if (plan.product < 0 || plan.product >= ws_.products) {
			continue;
		}
		if (plan.season_count <= 0) {
			continue;
		}
		City& city = ws_.cities[static_cast<std::size_t>(plan.city_index)];
		for (int si = 0; si < plan.season_count; ++si) {
			const CropSeasonPlan& season = plan.seasons[si];
			if (season.plant_start_doy <= 0
					|| season.plant_end_doy <= 0) {
				continue;
			}
			if (window_length(season.plant_start_doy,
					season.plant_end_doy) <= 0) {
				continue;
			}
			if (!(season.share > 0.0)) {
				continue;
			}
			// S1 + cadência (§7): só o dia `delta == lead` emite. A janela é
			// `0 <= plant_delta <= lead`; depois de iniciada a janela o
			// delta volta ao próximo ciclo do ano (não financia retroativo).
			int delta = season.plant_start_doy - today.doy;
			if (delta < 0) {
				delta += year_days;
			}
			if (delta < 0 || delta > lead || delta != lead) {
				continue;
			}
			const int window_year = today.doy <= season.plant_start_doy
				? today.year : today.year + 1;
			// S5: uma linha por (plano/produto, safra, ano da janela).
			bool repeated = false;
			for (const City::SeasonalCreditGrant& grant
					: city.agri_seasonal_credit_room) {
				if (grant.crop_product == plan.product
						&& grant.season_index == si
						&& grant.window_year == window_year) {
					repeated = true;
					break;
				}
			}
			if (repeated) {
				continue;
			}
			// S2: fazenda primária do produto na cidade (mesmo filtro de
			// `buy_fertilizer`).
			std::size_t building_index = ws_.buildings.size();
			if (static_cast<std::size_t>(plan.city_index)
					< ws_.buildings_by_city.size()) {
				for (const int bi : ws_.buildings_by_city[
						static_cast<std::size_t>(plan.city_index)]) {
					if (bi < 0
							|| bi >= static_cast<int>(
								ws_.buildings.size())) {
						continue;
					}
					const Building& building = ws_.buildings[
						static_cast<std::size_t>(bi)];
					if (building.output_product == plan.product
							&& building.recipe < 0
							&& building.input_product < 0) {
						building_index = static_cast<std::size_t>(bi);
						break;
					}
				}
			}
			if (building_index >= ws_.buildings.size()) {
				++ws_.seasonal_credit_refused["sem_dono"];
				continue;
			}
			const Building& building = ws_.buildings[building_index];
			// S4: dono de grupo (`national:<g>`/`foreign:<g>@<n>`). Fazenda
			// `private`/`state` fica FORA desta leva (o pagador é o pool).
			const std::string group_id =
				seasonal_credit::owner_group_id(building.owner);
			Group* owner = seasonal_credit::find_group(ws_, group_id);
			if (owner == nullptr) {
				++ws_.seasonal_credit_refused["sem_dono"];
				continue;
			}
			// S6: sem inadimplência (atraso ou calote) até sanear.
			if (owner->credit_arrears > 1e-9
					|| owner->credit_defaults > 0) {
				++ws_.seasonal_credit_refused["inadimplente"];
				continue;
			}
			// §3.2 dimensionamento. Rendimento histórico (`yield_t_ha` do
			// dado) e preço de HOJE; folha/opex da janela pela mesma expressão
			// do envelope D-099 (dentro da janela a lavoura opera 100%:
			// `crop_working` é true no plantio/colheita).
			const double fert_t =
				crop_season_fertilizer_t_annual(plan, si);
			const double fert_price = fert >= 0 && fert < ws_.products
				? (city.markets[fert].price > 0.0
					? city.markets[fert].price : base_price(fert))
				: 0.0;
			const double fert_v = fert_t * fert_price;
			const double operating = 1.0;
			const double daily = port_to_double(building.opex)
				* opex_factor(city, building) * operating
				+ building.jobs * building.wage * operating;
			const int length = window_length(season.plant_start_doy,
				season.plant_end_doy);
			const double window_v = daily * static_cast<double>(length);
			const double input_cost = fert_v + window_v;
			const double room_city = city.trade_firm_room(true);
			const double shortfall_in =
				std::max(0.0, input_cost - room_city);
			// S3 / I6: sem shortfall de insumo não há crédito e NÃO há
			// contador (caminho antigo bit a bit).
			if (!(shortfall_in > 1e-9)) {
				continue;
			}
			const double product_price =
				city.markets[plan.product].price > 0.0
				? city.markets[plan.product].price
				: base_price(plan.product);
			const double expected_rev = plan.area_ha * plan.area_scale
				* plan.yield_t_ha * season.share * product_price;
			const double projected_margin =
				std::max(0.0, expected_rev - input_cost);
			// S7: mesmo teto do §12 (leverage_cap/interest_cover).
			const double limit = bank::credit_limit_for_capacity(ws_,
				*owner, projected_margin);
			if (!(limit > 1e-9)) {
				++ws_.seasonal_credit_refused["limite"];
				continue;
			}
			const double cap = revenue_share * expected_rev;
			const double requested = std::min({
				shortfall_in + window_v, cap, limit });
			if (!(requested > 1e-9)) {
				++ws_.seasonal_credit_refused[
					cap < limit ? "cap" : "limite"];
				continue;
			}
			// Tudo ou nada para o insumo: se o teto não cobre o shortfall o
			// empréstimo inteiro é recusado, sem chamar o banco.
			if (requested < shortfall_in - 1e-9) {
				++ws_.seasonal_credit_refused[
					cap < shortfall_in - 1e-9 ? "cap" : "limite"];
				continue;
			}
			const int close_day = seasonal_credit::plant_window_close_day(
				ws_.day, season.plant_start_doy, season.plant_end_doy,
				window_year);
			if (close_day < 0) {
				++ws_.seasonal_credit_refused["janela"];
				continue;
			}
			SeasonalCandidate candidate;
			candidate.plan_index = pi;
			candidate.season_index = si;
			candidate.product = fert;
			candidate.city_index = plan.city_index;
			candidate.plant_delta = delta;
			candidate.window_year = window_year;
			candidate.close_day = close_day;
			candidate.building_index = building_index;
			candidate.group_id = group_id;
			candidate.shortfall = shortfall_in;
			candidate.window_v = window_v;
			candidate.limit = limit;
			candidate.requested = requested;
			candidates.push_back(std::move(candidate));
		}
	}
	if (candidates.empty()) {
		OGS_SIM_PHASE_LAP(kPhaseSeasonalCredit);
		return;
	}
	// §7: ordem determinística quando o cap aperta — plant_delta asc,
	// shortfall desc, índice do plano (e da safra) asc.
	std::sort(candidates.begin(), candidates.end(),
		[](const SeasonalCandidate& a, const SeasonalCandidate& b) {
			if (a.plant_delta != b.plant_delta) {
				return a.plant_delta < b.plant_delta;
			}
			if (a.shortfall != b.shortfall) {
				return a.shortfall > b.shortfall;
			}
			if (a.plan_index != b.plan_index) {
				return a.plan_index < b.plan_index;
			}
			return a.season_index < b.season_index;
		});
	const int nation_cap = bank::seasonal_credit_max_per_nation_day(ws_);
	for (const SeasonalCandidate& candidate : candidates) {
		City& city = ws_.cities[
			static_cast<std::size_t>(candidate.city_index)];
		Group* owner = seasonal_credit::find_group(ws_,
			candidate.group_id);
		if (owner == nullptr) {
			++ws_.seasonal_credit_refused["sem_dono"];
			continue;
		}
		// Cap anti-explosão por nação/dia (`cap` declarado no JSON).
		const int used =
			ws_.seasonal_credit_per_nation_today[city.nation];
		if (used >= nation_cap) {
			++ws_.seasonal_credit_refused["cap"];
			continue;
		}
		double granted_units = 0.0;
		std::string error;
		Money granted_money{};
		std::string bank_id;
		if (!bank::lend(ws_, owner->id, candidate.requested,
				&granted_units, &error, &candidate.limit,
				candidate.shortfall, &granted_money, &bank_id)) {
			++ws_.seasonal_credit_refused["banco"];
			continue;
		}
		if (granted_money.ticks <= 0) {
			++ws_.seasonal_credit_refused["banco"];
			continue;
		}
		// Primeira concessão do dia: o relógio lazy do perfil começa aqui.
		if (ws_.seasonal_credit_day != ws_.day) {
			ws_.seasonal_credit_day = ws_.day;
			ws_.seasonal_credit_per_nation_today.clear();
		}
		// §3.1: o valor entra no grupo e é IMEDIATAMENTE transferido ao pool
		// de firmas da cidade do plano (soma-zero), onde o contrato de
		// fertilizante procura o room. O MESMO `Money` nas duas pontas.
		const Money moved = owner->pay_cash_money(granted_money);
		const double credited_units =
			city.firm_receive(port_to_double(moved));
		const Money credited = port_to_money(credited_units);
		City::SeasonalCreditGrant grant;
		grant.product = candidate.product;
		grant.crop_product =
			ws_.crop_plans[candidate.plan_index].product;
		grant.season_index = candidate.season_index;
		grant.window_year = candidate.window_year;
		grant.close_day = candidate.close_day;
		grant.group_id = owner->id;
		grant.bank_id = bank_id;
		grant.room = credited;
		city.agri_seasonal_credit_room.push_back(std::move(grant));
		seasonal_credit::sort_stamps(city);

		owner->credit_season_total += granted_money;
		owner->credit_season_outstanding += granted_money;
		owner->credit_season_today += granted_money;
		owner->credit_season_day = ws_.day;
		++owner->credit_season_count;

		ws_.seasonal_credit_granted += granted_money;
		++ws_.seasonal_credit_count;
		++ws_.seasonal_credit_per_nation_today[city.nation];
		// M1 criado pelo empréstimo entra no fluxo bancário do dia (mesmo
		// padrão do §12/`industry_try_reopen_credit`).
		ws_.bank_money_today += port_to_double(granted_money);
	}
	OGS_SIM_PHASE_LAP(kPhaseSeasonalCredit);
}

}  // namespace ogs
