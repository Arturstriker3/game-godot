// §19 (W2) — prefeitura: fluxo mensal de caixa e obras urbanas.
// C++ puro (STL via world_state.h/sim_constants.h), sem godot_cpp em sim/.
//
// Ordem: (1) avança as obras legadas do W2 (saves anteriores à integração);
// (2) no fechamento do mês cobra IPTU e taxas, paga o repasse do tesouro
// nacional, paga a manutenção urbana e decide a próxima obra. Tudo em série, na
// ordem de índice de cidade — determinístico com qualquer número de threads.
//
// INTEGRAÇÃO (spec §19, seção "Integração"): a prefeitura NÃO executa mais a
// obra física. Expansão e adensamento chamam `urban_land::start_project` (obra
// §15 tipo `infra_urbana`, com materiais/prazo do setor de construção) pagando
// do CAIXA DA PREFEITURA; moradia social chama `housing::start_social_housing`
// (projeto de moradia do W3, dono GOVERNMENT). Os `CityGovProject` locais ficam
// apenas para LER saves escritos antes desta integração.
#include "../../city_gov.h"

#include "../../bank.h"
#include "../../housing.h"
#include "../../sim_constants.h"
#include "../../sim_core.h"
#include "../../treasury.h"
#include "../../urban_land.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
// Nada de NaN/Inf no estado nem nos fluxos.
inline double safe_nonneg(double value) {
	return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}
inline double safe_unit(double value) {
	return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}
} // namespace

namespace ogs {
namespace city_gov {
namespace {

// Unidades residenciais do estoque (todas as densidades e padrões).
double housing_units(const CityHousing& house) {
	double total = 0.0;
	for (int density = 0; density < DENSITY_COUNT; ++density) {
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			total += safe_nonneg(house.units[density][tier]);
		}
	}
	return total;
}

// Habitantes que `km2` da zona passam a atender quando a infraestrutura chega,
// no gabarito atual da zona.
double infra_people_from_area(const CityLand& land, int zone, double km2) {
	const int density = std::clamp(
		static_cast<int>(land.max_density[zone]), 0, DENSITY_COUNT - 1);
	const double unit_m2 = std::max(1.0, kUrbanUnitM2[density][TIER_POPULAR]);
	return 1.0e6 * kUrbanFar[density] / unit_m2
		* safe_nonneg(km2) * kPeoplePerDwelling;
}

// Unidades por km² que o gabarito permite (FAR ÷ m² da unidade popular).
double units_per_km2(int density) {
	const int d = std::clamp(density, 0, DENSITY_COUNT - 1);
	const double unit_m2 = std::max(1.0, kUrbanUnitM2[d][TIER_POPULAR]);
	return 1.0e6 * kUrbanFar[d] / unit_m2;
}

// Fecha a obra: o fundo reservado vira pagamento ao setor de construção
// (dinheiro conservado) e o efeito físico entra no estado urbano.
void complete_project(WorldState& ws, std::size_t city_index,
		CityGovProject& project) {
	// BORDA: o fundo reservado ja' e' `Money` (D-141): vai para o vaso de obra
	// sem segunda quantizacao, limitado ao nao negativo.
	ws.construction_cash += std::max(Money{}, project.reserved);
	project.reserved = Money{};
	project.days_left = 0;
	switch (project.kind) {
	case URBAN_PROJECT_EXPAND: {
		if (city_index >= ws.land.size()) {
			return;
		}
		CityLand& land = ws.land[city_index];
		const int zone = std::clamp(project.zone, 0, ZONE_COUNT - 1);
		const double km2 = std::min(safe_nonneg(project.area_km2),
			safe_nonneg(land.reserve_km2));
		if (km2 <= 0.0) {
			return;  // reserva consumida por outra obra: nada a abrir
		}
		land.area_km2[zone] += km2;
		land.reserve_km2 = std::max(0.0, land.reserve_km2 - km2);
		land.infra_capacity += infra_people_from_area(land, zone, km2);
		return;
	}
	case URBAN_PROJECT_DENSIFY: {
		if (city_index >= ws.land.size()) {
			return;
		}
		CityLand& land = ws.land[city_index];
		const int zone = std::clamp(project.zone, 0, ZONE_COUNT - 1);
		const int old_density = static_cast<int>(land.max_density[zone]);
		if (old_density < DENSITY_COUNT - 1) {
			land.max_density[zone] = static_cast<Density>(old_density + 1);
			// A capacidade de infraestrutura sobe pela diferença de unidades
			// por km² entre o gabarito antigo e o novo, na área da zona.
			land.infra_capacity += (units_per_km2(old_density + 1)
				- units_per_km2(old_density))
				* safe_nonneg(land.area_km2[zone]) * kPeoplePerDwelling;
		}
		return;
	}
	case URBAN_PROJECT_SOCIAL_HOUSING: {
		if (city_index >= ws.housing.size()) {
			return;
		}
		CityHousing& house = ws.housing[city_index];
		const double units = safe_nonneg(project.units);
		if (units <= 0.0) {
			return;
		}
		const double total_before = housing_units(house);
		house.units[DENSITY_LOW][TIER_POPULAR] += units;
		// R7.3 (save v50): moradia social entra como unidade do governo no
		// vetor aditivo de posse por unidade/tier.
		if (ws.housing_credit) {
			house.owner_units[TIER_POPULAR][OWNER_GOVERNMENT] =
				safe_nonneg(house.owner_units[TIER_POPULAR][OWNER_GOVERNMENT])
				+ units;
		}
		const double total_after = total_before + units;
		// A fração do governo sobe pelo estoque novo; os demais donos são
		// renormalizados para a soma continuar 1 (W3 assume daqui em diante).
		const double gov_units =
			total_before * safe_unit(house.owner_share[OWNER_GOVERNMENT]) + units;
		const double gov_share = total_after > 1e-9
			? std::clamp(gov_units / total_after, 0.0, 1.0) : 0.0;
		const double other_sum = safe_nonneg(house.owner_share[OWNER_HOUSEHOLD])
			+ safe_nonneg(house.owner_share[OWNER_FIRM]);
		if (other_sum <= 1e-9) {
			house.owner_share[OWNER_HOUSEHOLD] = 1.0 - gov_share;
			house.owner_share[OWNER_FIRM] = 0.0;
		} else {
			const double scale = (1.0 - gov_share) / other_sum;
			house.owner_share[OWNER_HOUSEHOLD] =
				safe_nonneg(house.owner_share[OWNER_HOUSEHOLD]) * scale;
			house.owner_share[OWNER_FIRM] =
				safe_nonneg(house.owner_share[OWNER_FIRM]) * scale;
		}
		house.owner_share[OWNER_GOVERNMENT] =
			1.0 - house.owner_share[OWNER_HOUSEHOLD] - house.owner_share[OWNER_FIRM];
		return;
	}
	default:
		return;
	}
}

// Avança o prazo das obras do dia e compacta os slots concluídos.
void advance_projects(WorldState& ws, std::size_t count) {
	for (std::size_t city_index = 0; city_index < count; ++city_index) {
		CityGov& gov = ws.city_gov[city_index];
		if (gov.project_count <= 0) {
			continue;
		}
		for (int slot = 0; slot < gov.project_count; ++slot) {
			CityGovProject& project = gov.projects[slot];
			if (project.days_left > 0) {
				--project.days_left;
			}
			if (project.days_left <= 0) {
				complete_project(ws, city_index, project);
			}
		}
		int kept = 0;
		for (int slot = 0; slot < gov.project_count; ++slot) {
			if (gov.projects[slot].days_left > 0) {
				if (kept != slot) {
					gov.projects[kept] = gov.projects[slot];
				}
				++kept;
			}
		}
		for (int slot = kept; slot < gov.project_count; ++slot) {
			gov.projects[slot] = CityGovProject{};
		}
		gov.project_count = kept;
	}
}

// Repasse do tesouro nacional: o orçamento público das cidades da nação paga o
// que a prefeitura de cada cidade pediu, na ordem do índice de cidade (nunca na
// ordem de um unordered_map). Se o tesouro não cobre, todos recebem na mesma
// proporção. Cada débito e cada crédito usam o MESMO número — conserva dinheiro.
void pay_transfers(WorldState& ws, std::size_t count,
		const std::vector<double>& want) {
	std::vector<std::string> order;
	std::unordered_map<std::string, std::vector<std::size_t>> by_nation;
	for (std::size_t city_index = 0; city_index < count; ++city_index) {
		const std::string& nation = ws.cities[city_index].nation;
		auto found = by_nation.find(nation);
		if (found == by_nation.end()) {
			order.push_back(nation);
			found = by_nation.emplace(nation, std::vector<std::size_t>{}).first;
		}
		found->second.push_back(city_index);
	}
	for (const std::string& nation : order) {
		const std::vector<std::size_t>& cities = by_nation.at(nation);
		double available = 0.0;
		double total_want = 0.0;
		for (const std::size_t city_index : cities) {
			available += std::max(0.0, port_to_double(ws.cities[city_index].government_budget));
			total_want += safe_nonneg(want[city_index]);
		}
		if (total_want <= 1e-9) {
			continue;
		}
		const double scale = available + 1e-9 < total_want
			? available / total_want : 1.0;
		for (const std::size_t city_index : cities) {
			const double take = safe_nonneg(want[city_index]) * scale;
			if (take <= 1e-9) {
				continue;
			}
			City& city = ws.cities[city_index];
			CityGov& gov = ws.city_gov[city_index];
			const double paid = treasury::take_budget(city, take);
			if (paid <= 0.0) {
				continue;
			}
			gov.cash += port_to_money(paid);
			gov.month_revenue_transfer += paid;
			gov.month_transfer_paid += paid;
		}
	}
}

// Decisão de obra do mês (regra simples e determinística da spec §19 W2):
// zona acima de kBusyOccupancy -> adensar se a infraestrutura atende a
// população, senão expandir se há reserva de solo; déficit popular -> moradia
// social. Respeita o caixa (sem dívida) e não gasta o caixa inteiro de uma vez:
// cada frente consome no máximo kWorksCashShare do que existe em caixa.
//
// As duas frentes são INDEPENDENTES (spec W2 e city_gov.h): uma obra de solo
// por vez por cidade e uma de moradia. Antes, a cidade com zona cheia saía da
// função mesmo quando a obra de solo era recusada e nunca avaliava o déficit
// popular.
//
// INTEGRAÇÃO: as obras de solo são projetos §15 do W1 (`urban_land::
// start_project`), pagos pelo CAIXA da prefeitura; a moradia social é o projeto
// de moradia do W3 (`housing::start_social_housing`) com dono GOVERNMENT.
void decide_works(WorldState& ws, SimCore& core, std::size_t city_index, int day) {
	City& city = ws.cities[city_index];
	CityGov& gov = ws.city_gov[city_index];
	const CityLand& land = ws.land[city_index];
	const CityHousing& house = ws.housing[city_index];

	// Ocupação das zonas pela regra do W1 (capacidade por trabalhador/unidade).
	// A prefeitura reage ao pior caso; sem solo carregado a fase nem roda.
	int busy_zone = -1;
	double worst = kBusyOccupancy;
	for (int zone = 0; zone < ZONE_COUNT; ++zone) {
		const double occupancy = urban_land::zone_occupancy(ws, city_index, zone);
		if (occupancy > worst) {
			worst = occupancy;
			busy_zone = zone;
		}
	}

	bool project_active = false;
	for (const ConstructionProject& project : ws.construction_projects) {
		if (project.city == city.id && project.urban_action != urban_land::URBAN_NONE) {
			project_active = true;
			break;
		}
	}
	// Frente de solo: uma por vez e só em cidade acima do gatilho (nada de obra
	// em cidade com folga). O que a obra pode gastar é uma fração do caixa.
	bool soil_opened = false;
	if (!project_active && busy_zone >= 0) {
		const double spendable = std::max(0.0, port_to_double(gov.cash)) * kWorksCashShare;
		// Adensar: só se o gabarito permite e a infraestrutura já atende a
		// população atual (densidade nova exige infra, spec W2).
		const bool can_densify =
			static_cast<int>(land.max_density[busy_zone]) < DENSITY_COUNT - 1
			&& land.infra_capacity + 1e-9 >= city.simulation_population;
		if (can_densify) {
			const double cost = urban_land::densify_cost(ws, city_index, busy_zone);
			if (cost > 0.0 && spendable + 1e-9 >= cost) {
				std::string error;
				std::string project_id;
				if (urban_land::start_project(ws, core, city_index, busy_zone,
						urban_land::URBAN_DENSIFY, 0.0, "state", &error,
						&project_id, &gov)) {
					gov.month_expense_infrastructure += cost;
					soil_opened = true;
				}
			}
		}
		if (!soil_opened && land.reserve_km2 > 1e-9) {
			const double per_km2 =
				urban_land::expansion_cost_per_km2(ws, city_index);
			const double km2_by_cash = per_km2 > 0.0 ? spendable / per_km2 : 0.0;
			const double km2 = std::min({kExpansionKm2, land.reserve_km2,
				km2_by_cash});
			if (km2 > 1e-6) {
				std::string error;
				std::string project_id;
				const double cost = km2 * per_km2;
				if (urban_land::start_project(ws, core, city_index, busy_zone,
						urban_land::URBAN_EXPAND, km2, "state", &error,
						&project_id, &gov)) {
					gov.month_expense_infrastructure += cost;
					soil_opened = true;
				}
			}
		}
	}

	// Déficit popular -> moradia social pelo projeto de moradia do W3. A
	// demanda por estrato do W3 é o déficit do padrão popular; sem o mercado
	// rodado (save antigo) o déficit é o que falta de unidades para os
	// domicílios estimados (população ÷ pessoas por domicílio).
	if (housing::has_social_project(ws, city_index)) {
		return;
	}
	// R7.4 (secao 6.2.3): com `rework.housing_supply` ON a moradia social e'
	// contraciclica - a prefeitura so abre POPULAR quando o aperto habitacional
	// atinge kSocialHousingStress (0,50), alem de caixa e slot livre (regras
	// atuais mantidas). OFF mantem o gatilho legado por deficit.
	if (ws.housing_supply && house.housing_stress < kSocialHousingStress) {
		return;
	}
	const double stock = housing_units(house);
	const double households = house.households > 0.0
		? safe_nonneg(house.households)
		: safe_nonneg(city.simulation_population) / kPeoplePerDwelling;
	const double deficit = households - stock;
	const double cost_unit = housing::build_cost_unit(
		ws, city_index, DENSITY_LOW, TIER_POPULAR);
	if (deficit <= 1.0 || cost_unit <= 0.0) {
		return;
	}
	// A moradia social também é uma fração do caixa (mesma régua da obra de
	// solo): a prefeitura não zera o caixa numa única frente.
	const double affordable = std::max(0.0, port_to_double(gov.cash)) * kWorksCashShare
		/ std::max(1e-9, cost_unit);
	const double units = std::min(deficit, affordable);
	if (units < 1.0) {
		return;
	}
	const double cash_before = std::max(0.0, port_to_double(gov.cash));
	if (housing::start_social_housing(ws, core, city_index, units)) {
		// O custo registrado é o que efetivamente saiu do caixa.
		gov.month_expense_social_housing +=
			std::max(0.0, cash_before - std::max(0.0, port_to_double(gov.cash)));
		// R7.4: contadores de runtime do gate (nao persistidos; OFF inerte).
		if (ws.housing_supply && city_index < ws.housing.size()) {
			CityHousing& supply_house = ws.housing[city_index];
			++supply_house.supply_social_opened;
			supply_house.supply_social_units += units;
			if (house.housing_stress < kSocialHousingStress) {
				++supply_house.supply_social_opened_below_stress;
			}
		}
	}
}

// Fechamento mensal: receita, repasse, manutenção e decisão.
void monthly_cash_flow(WorldState& ws, SimCore& core, std::size_t count,
		int day) {
	const int period = ws.cadence.monthly_period;
	std::vector<double> transfer_want(count, 0.0);
	for (std::size_t city_index = 0; city_index < count; ++city_index) {
		// A6: a prefeitura de cada cidade fecha o mês no seu dia. O repasse do
		// tesouro é pago no lote do dia (só as cidades com `want > 0`).
		if (!cadence_due(day, city_index, period)) {
			continue;
		}
		City& city = ws.cities[city_index];
		CityGov& gov = ws.city_gov[city_index];
		const CityHousing& house = ws.housing[city_index];
		// O acumulado do mês anterior fica no save (a UI testemunha o último
		// fechamento); aqui começa o mês novo.
		gov.month_revenue_iptu = 0.0;
		gov.month_revenue_fees = 0.0;
		gov.month_revenue_transfer = 0.0;
		gov.month_expense_maintenance = 0.0;
		gov.month_expense_infrastructure = 0.0;
		gov.month_expense_social_housing = 0.0;
		gov.month_transfer_paid = 0.0;

		const double monthly_gdp =
			safe_nonneg(city.gdp) * static_cast<double>(kMonthDays);
		gov.target_revenue_month =
			safe_unit(gov.revenue_pct_gdp) * monthly_gdp;

		// A6: a janela real desde o último fechamento desta cidade. A primeira é
		// curta (a cidade fecha no dia do seu índice) e um save v14 no meio do
		// mês carrega `month_marker` — a cobrança é sempre proporcional aos dias
		// de PIB que existiram, nunca um mês cheio sobre poucos dias.
		const int elapsed = std::clamp(
			day - gov.month_marker, 1, kMonthDays);
		const double month_fraction =
			static_cast<double>(elapsed) / static_cast<double>(kMonthDays);

		// IPTU: alíquota efetiva (peso do IPTU no total de tributos × carga
		// tributária) × PIB do mês. É a mesma forma "alíquota × valor do
		// estoque" da spec, com a alíquota calibrada pelo PIB — a alíquota crua
		// do W0 (~5-10% ao ano do estoque) cobraria ~10× a real.
		const double iptu_due = safe_nonneg(gov.iptu_rate)
			* kTotalTaxPctOfGdp * monthly_gdp * month_fraction;
		if (iptu_due > 0.0) {
			const double non_gov = 1.0
				- safe_unit(house.owner_share[OWNER_GOVERNMENT]);
			const double private_share =
				safe_nonneg(house.owner_share[OWNER_HOUSEHOLD])
				+ safe_nonneg(house.owner_share[OWNER_FIRM]);
			const double household_part = private_share > 1e-9
				? safe_nonneg(house.owner_share[OWNER_HOUSEHOLD]) / private_share
				: 0.0;
			const double due = iptu_due * non_gov;
			// Só se cobra o que existe em caixa: o modelo não tem dívida nem
			// execução fiscal (spec W2: "respeita caixa").
			const double hh_paid = std::min(due * household_part,
				safe_nonneg(port_to_double(city.pop.savings)));
			const Money hh_money = core.charge_households(city.pop,
				port_to_money(hh_paid));
			const double hh_charged = port_to_double(hh_money);
			const double firm_room = city.firm_external_room_request(
				due * (1.0 - household_part));
			const Money firm_want = port_to_money_bounded(
				due * (1.0 - household_part), firm_room);
			double firm_charged = 0.0;
			if (city.unified_cash) {
				firm_charged = city.firm_external_pay(
					port_to_double(firm_want), City::kR1Taxes);
			} else {
				// Caminho OFF preservado bit a bit: o MESMO primitivo de
				// antes (`firm_pay`), que debita o caixa inclusive quando um
				// save editado o deixou negativo. O clamp extra de `max(0,
				// cash)` divergia nesse caso (QA t167).
				firm_charged = city.firm_pay(
					port_to_double(firm_want), City::kR1Taxes);
			}
			// B1 (vazamento residual): o Tesouro recebe o MESMO `Money` que
			// saiu da familia e da firma; antes a coleta re-quantizava a soma
			// em `double` (ate meio tick por cidade por arrecadacao).
			if (ws.national_treasury) {
				// D-139 (R1b): `firm_pay` pode devolver um EFETIVO fracionario
				// (caixa/sub-saldo com fracao de tick). O Tesouro coleta o
				// `floor` em ticks e a fracao volta ao MESMO setor pagador; o
				// debito e o credito passam a ser o mesmo `Money`.
				const Money firm_money =
					port_to_money_floor(firm_charged);
				const double leftover =
					firm_charged - port_to_double(firm_money);
				if (leftover > 0.0) {
					city.firm_receive(leftover);
					firm_charged = port_to_double(firm_money);
				}
				// R1b: a arrecadacao vai ao Tesouro da nacao; o caixa da
				// prefeitura nao tem receita propria (vive do limite mensal).
				treasury::collect_money(ws, city.nation, hh_money + firm_money);
			} else {
				gov.cash += port_to_money(hh_charged + firm_charged);
			}
			gov.month_revenue_iptu = hh_charged + firm_charged;
		}

		// Taxas locais: alíquota sobre o faturamento de serviços do mês (o
		// faturamento do dia × dias do mês). Sai do caixa dos serviços, de onde
		// o faturamento saiu.
		const double fee_due = safe_nonneg(gov.fee_rate)
			* safe_nonneg(city.service_revenue)
			* static_cast<double>(kMonthDays) * month_fraction;
		const double fee_room = city.service_external_room_request(fee_due);
		const Money fee_want = port_to_money_bounded(fee_due, fee_room);
		if (fee_want.ticks > 0) {
			double fee_charged = 0.0;
			if (city.unified_cash) {
				fee_charged = city.service_external_pay(
					port_to_double(fee_want), City::kR1Taxes);
			} else {
				// Caminho OFF preservado bit a bit: `service_pay` e o
				// primitivo antigo (sem clamp extra de max(0, cash)).
				fee_charged = city.service_pay(
					port_to_double(fee_want), City::kR1Taxes);
			}
			// B1 (vazamento residual): mesma porta para a taxa de servicos.
			if (ws.national_treasury) {
				// D-139 (R1b): mesmo tratamento do IPTU - o Tesouro recebe o
				// `floor` e a fracao sub-tick volta ao setor de servicos.
				const Money fee_money =
					port_to_money_floor(fee_charged);
				const double leftover =
					fee_charged - port_to_double(fee_money);
				if (leftover > 0.0) {
					city.service_receive(leftover);
				}
				treasury::collect_money(ws, city.nation, fee_money);
				gov.month_revenue_fees = port_to_double(fee_money);
			} else {
				const Money fee_money = port_to_money(fee_charged);
				gov.cash += fee_money;
				gov.month_revenue_fees = port_to_double(fee_money);
			}
		}

		// Repasse desejado: fração observada da receita municipal alvo. O
		// pagamento é por nação no passo seguinte (tesouro comum). R1b: com o
		// Tesouro Nacional o repasse municipal morre; a região gasta direto do
		// Tesouro até o limite mensal.
		if (!ws.national_treasury) {
			transfer_want[city_index] = safe_unit(gov.transfer_share)
				* gov.target_revenue_month * month_fraction;
		}
	}
	pay_transfers(ws, count, transfer_want);
	for (std::size_t city_index = 0; city_index < count; ++city_index) {
		if (!cadence_due(day, city_index, period)) {
			continue;  // fora do lote do dia (A6)
		}
		City& city = ws.cities[city_index];
		CityGov& gov = ws.city_gov[city_index];
		// Manutenção urbana paga ao setor de serviços da cidade (o serviço é
		// real; o lucro segue a distribuição normal do setor). A6: proporcional
		// à janela real do fechamento (a primeira é curta).
		const int elapsed = std::clamp(day - gov.month_marker, 1, kMonthDays);
		const double maintenance_due =
			gov.target_revenue_month * kMaintenanceShareOfTarget
			* static_cast<double>(elapsed) / static_cast<double>(kMonthDays);
		// R1b: com o Tesouro, a manutenção sai do limite de serviços do
		// orçamento regional (`government_budget`). O teto é
		// `maintenance_share` da DOTAÇÃO de serviços do mês — não do
		// restante: o teto da manutenção não encolhe conforme o mês consome
		// (QA t173). O restante do contador continua sendo o limite duro.
		// Sem a flag, o caminho antigo (caixa municipal).
		double maintenance_paid = 0.0;
		if (ws.national_treasury) {
			const double services_now = std::max(0.0, port_to_double(city.government_budget));
			double services_dotation = services_now;
			if (city.regional_budget_limit_month > 0.0) {
				services_dotation = city.regional_budget_limit_month
					* (1.0 - safe_unit(ws.regional_budget_works_share));
			}
			const double services_cap = std::min(services_now,
				services_dotation
					* safe_unit(ws.regional_budget_maintenance_share));
			maintenance_paid = treasury::take_budget(city,
				std::min(maintenance_due, services_cap));
		} else {
			maintenance_paid = std::min(maintenance_due,
				std::max(0.0, port_to_double(gov.cash)));
			if (maintenance_paid > 0.0) {
				gov.cash -= port_to_money(maintenance_paid);
			}
		}
		if (maintenance_paid > 0.0) {
			city.service_receive(maintenance_paid);
			gov.month_expense_maintenance = maintenance_paid;
		}
		if (!has_project(gov)) {
			decide_works(ws, core, city_index, day);
		}
		// Fecha a janela: o próximo fechamento desta cidade mede a partir daqui.
		gov.month_marker = day;
	}
}

} // namespace

bool has_project(const CityGov& gov) {
	return gov.project_count > 0;
}

bool start_expansion(CityGov& gov, const CityLand& land, int zone, double km2,
		double cost, int day) {
	if (zone < 0 || zone >= ZONE_COUNT
			|| gov.project_count >= kCityGovMaxProjects) {
		return false;
	}
	const double area = std::min(safe_nonneg(km2), safe_nonneg(land.reserve_km2));
	// D-139 (R1b): o caixa de obras e' `double`; a reserva e' o EFETIVO em
	// ticks (floor) e o MESMO valor sai do caixa. O `reconcile` le a diferenca
	// do contador - sem a grade de ticks, cada obra deixava uma fracao de tick
	// no `money_total`.
	const Money budget_money = port_to_money_floor(std::min(
		safe_nonneg(cost), std::max(0.0, port_to_double(gov.cash))));
	const double budget = port_to_double(budget_money);
	if (area <= 1e-9 || budget <= 1e-9) {
		return false;
	}
	// Contrata-se só a área que o orçamento paga (obra não fica sem fundo).
	const double paid_area = safe_nonneg(cost) > budget
		? area * (budget / safe_nonneg(cost)) : area;
	CityGovProject& project = gov.projects[gov.project_count];
	project = CityGovProject{};
	project.kind = URBAN_PROJECT_EXPAND;
	project.zone = zone;
	project.area_km2 = paid_area;
	project.cost = budget;
	project.reserved = budget_money;
	project.days_left = kProjectDaysExpand;
	project.created_day = day;
	++gov.project_count;
	gov.cash = std::max(Money{}, gov.cash) - budget_money;
	return true;
}

bool start_densify(CityGov& gov, int zone, double cost, int day) {
	if (zone < 0 || zone >= ZONE_COUNT
			|| gov.project_count >= kCityGovMaxProjects) {
		return false;
	}
	// D-139 (R1b): reserva = EFETIVO em ticks, o mesmo valor debitado.
	const Money budget_money = port_to_money_floor(std::min(
		safe_nonneg(cost), std::max(0.0, port_to_double(gov.cash))));
	const double budget = port_to_double(budget_money);
	if (budget <= 1e-9) {
		return false;
	}
	CityGovProject& project = gov.projects[gov.project_count];
	project = CityGovProject{};
	project.kind = URBAN_PROJECT_DENSIFY;
	project.zone = zone;
	project.cost = budget;
	project.reserved = budget_money;
	project.days_left = kProjectDaysDensify;
	project.created_day = day;
	++gov.project_count;
	gov.cash = std::max(Money{}, gov.cash) - budget_money;
	return true;
}

bool start_social_housing(CityGov& gov, double units, double cost, int day) {
	if (gov.project_count >= kCityGovMaxProjects) {
		return false;
	}
	// D-139 (R1b): reserva = EFETIVO em ticks, o mesmo valor debitado.
	const Money budget_money = port_to_money_floor(std::min(
		safe_nonneg(cost), std::max(0.0, port_to_double(gov.cash))));
	const double budget = port_to_double(budget_money);
	if (budget <= 1e-9 || safe_nonneg(units) < 1.0) {
		return false;
	}
	const double paid_units = safe_nonneg(cost) > budget
		? safe_nonneg(units) * (budget / safe_nonneg(cost)) : safe_nonneg(units);
	if (paid_units < 1.0) {
		return false;
	}
	CityGovProject& project = gov.projects[gov.project_count];
	project = CityGovProject{};
	project.kind = URBAN_PROJECT_SOCIAL_HOUSING;
	project.units = paid_units;
	project.cost = budget;
	project.reserved = budget_money;
	project.days_left = kProjectDaysSocialHousing;
	project.created_day = day;
	++gov.project_count;
	gov.cash = std::max(Money{}, gov.cash) - budget_money;
	return true;
}

void tick(WorldState& ws, int day, SimCore* core) {
	const std::size_t count = std::min({ws.cities.size(), ws.land.size(),
		ws.housing.size(), ws.city_gov.size()});
	if (count == 0) {
		return;  // cenário sintético/save antigo: sem estado urbano
	}
	advance_projects(ws, count);
	// R1b: abre o mês do orçamento regional (regra única e determinística:
	// população com piso por região). O dinheiro fica no Tesouro; só o LIMITE
	// do mês é gravado. Roda no fecho do mês do calendário, antes dos
	// fechamentos escalonados das cidades, para a região já estar dotada.
	if (ws.day % kMonthDays == 0) {
		// R2a: capitalizacao publica mensal ANTES de abrir o limite do mes, para
		// o orcamento regional enxergar o saldo pos-aporte (o corte e explicito).
		// Sem a flag `banks` a funcao retorna sem tocar no estado.
		bank::capitalize_public_monthly(ws);
		if (ws.national_treasury) {
			treasury::start_month(ws);
		}
	}
	if (core == nullptr) {
		return;
	}
	// A6: o fluxo mensal (IPTU, taxas, repasse, manutenção, decisão de obra) roda
	// no dia de cada cidade — `monthly_cash_flow` filtra pelo período. O avanço
	// das obras continua diário.
	monthly_cash_flow(ws, *core, count, day);
}

double money_total(const WorldState& ws) {
	double total = 0.0;
	for (const CityGov& gov : ws.city_gov) {
		// R1b: com o Tesouro Nacional o caixa corrente da prefeitura e apenas
		// o restante do limite de obras do mes (nao e dinheiro). O fundo
		// reservado das obras ja iniciadas continua sendo dinheiro publico.
		if (!ws.national_treasury) {
			total += std::max(0.0, port_to_double(gov.cash));
		}
		for (int slot = 0; slot < gov.project_count; ++slot) {
			// D-141: o fundo e' `Money`; a leitura para o display passa pela
			// porta, sem re-quantizar.
			total += std::max(0.0, port_to_double(gov.projects[slot].reserved));
		}
	}
	return total;
}

Money money_ticks(const WorldState& ws) {
	// D-140 (QA a): espelho EXATO de `money_total` em ticks. Caixa e fundo
	// de obra ja' sao `Money` (D-141 no fundo): nenhuma quantizacao aqui.
	Money total{};
	for (const CityGov& gov : ws.city_gov) {
		if (!ws.national_treasury && gov.cash.ticks > 0) {
			total += gov.cash;
		}
		for (int slot = 0; slot < gov.project_count; ++slot) {
			// D-141: o fundo ja' e' `Money`; entra em ticks, sem quantizar.
			if (gov.projects[slot].reserved.ticks > 0) {
				total += gov.projects[slot].reserved;
			}
		}
	}
	return total;
}

void snapshot(const WorldState& ws, Snapshot& out) {
	out.land = ws.land;
	out.city_gov = ws.city_gov;
}

void restore(WorldState& ws, const Snapshot& in) {
	ws.land = in.land;
	ws.city_gov = in.city_gov;
}

} // namespace city_gov
} // namespace ogs
