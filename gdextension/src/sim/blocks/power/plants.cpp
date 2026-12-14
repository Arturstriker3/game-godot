// H1f — sim/power/plants.cpp: usinas (custo, construção, combustível,
// parque inicial e estabilização pós-load). Blocos movidos VERBATIM de
// `sim/power.cpp`; nenhuma regra, ordem ou número mudou.
#include "power_internal.h"

#include "../../sim_core.h"
#include "../../world_state.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ogs {

namespace {

const char* const kFuelNames[kPowerFuelCount] = {
	"hydro", "solar", "wind", "coal", "gas", "oil", "nuclear", "biomass",
	"other"};

} // namespace

const char* power_fuel_name(int fuel) {
	if (fuel < 0 || fuel >= kPowerFuelCount) {
		return "unknown";
	}
	return kFuelNames[fuel];
}

int power_fuel_from_name(const std::string& name) {
	for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
		if (name == kFuelNames[fuel]) {
			return fuel;
		}
	}
	return -1;
}

bool power_fuel_is_thermal(int fuel) {
	return fuel == POWER_COAL || fuel == POWER_GAS || fuel == POWER_OIL
		|| fuel == POWER_NUCLEAR || fuel == POWER_BIOMASS
		|| fuel == POWER_OTHER;
}

bool power_fuel_is_renewable(int fuel) {
	return fuel == POWER_HYDRO || fuel == POWER_SOLAR || fuel == POWER_WIND;
}

double power_local_cf(const PowerParams& params, int fuel,
		double solar_month_mean, double wind_ms) {
	if (fuel < 0 || fuel >= kPowerFuelCount) {
		return 0.0;
	}
	double cf = std::clamp(params.cf[fuel], 0.0, 1.0);
	if (fuel == POWER_SOLAR && solar_month_mean > 0.0) {
		// PVOUT médio do sítio (kWh/kWp/dia ÷ 24 h) é o CF solar local.
		cf = solar_month_mean;
	} else if (fuel == POWER_WIND && wind_ms > 0.0) {
		// Curva declarada: a potência do vento cresce com v^3; o teto abaixo
		// mantém o CF dentro da faixa realista (Betz, disponibilidade, esteira).
		cf = params.wind_cf_ref * std::pow(
			std::max(0.0, wind_ms) / params.wind_cf_ref_ms,
			params.wind_cf_exponent);
	}
	cf = std::clamp(cf, 0.0, std::clamp(params.cf_cap[fuel], 0.0, 1.0));
	return std::clamp(cf * params.balance_penalty[fuel], 0.0, 1.0);
}


double power_new_capex_per_mw(const PowerParams& params, int fuel) {
	if (fuel < 0 || fuel >= kPowerFuelCount) {
		return 0.0;
	}
	return std::max(0.0, params.capex_per_mw[fuel])
		* std::max(0.0, params.capex_mult[fuel]);
}

int power_build_days(const PowerParams& params, int fuel) {
	if (fuel == POWER_HYDRO) {
		return std::max(params.build_days_plant, params.build_days_hydro);
	}
	return std::max(0, params.build_days_plant);
}

EnergyCompany* find_energy_company(WorldState& ws, const std::string& id) {
	for (EnergyCompany& company : ws.energy_companies) {
		if (company.id == id) {
			return &company;
		}
	}
	return nullptr;
}

const EnergyCompany* find_energy_company(const WorldState& ws,
		const std::string& id) {
	for (const EnergyCompany& company : ws.energy_companies) {
		if (company.id == id) {
			return &company;
		}
	}
	return nullptr;
}

bool energy_company_is_state(const EnergyCompany& company) {
	return company.kind == "state";
}

namespace {

// Fatiamento exato do parque por nação (§3.3 do desenho). Roda UMA vez no
// seed, depois de todas as usinas do mundo existirem e antes de `after_load`.
// Ordena por (MW desc, city_id asc, fuel asc, id asc) e consome os alvos na
// ordem [national, regional1..3, private1..2]. Cada pedaço vira uma usina com
// id `<original>-o<slot>`; MW/capex/jobs são proporcionais e o dinheiro nasce
// em 0 (a receita B1 começa no primeiro dia de operação).
void seed_private_plants(WorldState& ws) {
	if (!ws.private_plants || ws.energy_companies.empty()
			|| ws.power_plants.empty()) {
		return;
	}
	std::map<std::string, std::vector<int>> companies_by_nation;
	for (std::size_t index = 0; index < ws.energy_companies.size(); ++index) {
		const EnergyCompany& company = ws.energy_companies[index];
		if (company.nation.empty()) {
			continue;
		}
		companies_by_nation[company.nation].push_back(
			static_cast<int>(index));
	}
	for (auto& row : companies_by_nation) {
		std::sort(row.second.begin(), row.second.end(),
			[&ws](int a, int b) {
				const EnergyCompany& ca = ws.energy_companies[
					static_cast<std::size_t>(a)];
				const EnergyCompany& cb = ws.energy_companies[
					static_cast<std::size_t>(b)];
				if (ca.slot != cb.slot) {
					return ca.slot < cb.slot;
				}
				return ca.id < cb.id;
			});
	}
	std::map<std::string, std::vector<int>> plants_by_nation;
	for (std::size_t index = 0; index < ws.power_plants.size(); ++index) {
		const PowerPlant& plant = ws.power_plants[index];
		if (plant.city_index < 0
				|| plant.city_index >= static_cast<int>(ws.cities.size())
				|| !(plant.mw > 0.0)) {
			continue;
		}
		plants_by_nation[
			ws.cities[static_cast<std::size_t>(plant.city_index)].nation]
			.push_back(static_cast<int>(index));
	}
	std::map<int, std::vector<PowerPlant>> replacements;
	bool sliced_any = false;
	for (const auto& row : plants_by_nation) {
		const std::string& nation = row.first;
		const auto companies_found = companies_by_nation.find(nation);
		const auto ownership_found = ws.state_ownership.find(nation);
		if (companies_found == companies_by_nation.end()
				|| ownership_found == ws.state_ownership.end()
				|| companies_found->second.size() != 6) {
			// Sem 6 empresas/mix declarado: ausência declarada, usinas ficam no
			// caminho legado de estado (o status publica a lacuna).
			continue;
		}
		std::vector<int> order = row.second;
		std::sort(order.begin(), order.end(), [&ws](int a, int b) {
			const PowerPlant& pa =
				ws.power_plants[static_cast<std::size_t>(a)];
			const PowerPlant& pb =
				ws.power_plants[static_cast<std::size_t>(b)];
			if (pa.mw != pb.mw) {
				return pa.mw > pb.mw;
			}
			const City& ca =
				ws.cities[static_cast<std::size_t>(pa.city_index)];
			const City& cb =
				ws.cities[static_cast<std::size_t>(pb.city_index)];
			if (ca.id != cb.id) {
				return ca.id < cb.id;
			}
			if (pa.fuel != pb.fuel) {
				return pa.fuel < pb.fuel;
			}
			return pa.id < pb.id;
		});
		double total_mw = 0.0;
		for (const int plant_index : order) {
			total_mw += ws.power_plants[
				static_cast<std::size_t>(plant_index)].mw;
		}
		if (!(total_mw > 0.0)) {
			continue;
		}
		const double state_share = std::clamp(
			ownership_found->second.state_share_capacity, 0.0, 1.0);
		const double private_share = (1.0 - state_share) / 5.0;
		double target[6] = {};
		double target_sum = 0.0;
		for (int slot = 0; slot < 5; ++slot) {
			target[slot] = (slot == 0 ? state_share : private_share)
				* total_mw;
			target_sum += target[slot];
		}
		// Último papel leva o resto EXATO: a soma dos alvos é total_mw.
		target[5] = std::max(0.0, total_mw - target_sum);
		std::vector<std::vector<PowerPlant>> pieces(order.size());
		const double eps = 1e-9 * std::max(1.0, total_mw);
		std::size_t pointer = 0;
		double remaining = ws.power_plants[
			static_cast<std::size_t>(order[0])].mw;
		for (int slot = 0; slot < 6; ++slot) {
			double need = target[slot];
			int company_index = companies_found->second[
				static_cast<std::size_t>(slot)];
			const EnergyCompany& company = ws.energy_companies[
				static_cast<std::size_t>(company_index)];
			while (need > eps && pointer < order.size()) {
				const int plant_index = order[pointer];
				const PowerPlant& original =
					ws.power_plants[static_cast<std::size_t>(plant_index)];
				const double take = std::min(need, remaining);
				if (take > eps) {
					PowerPlant slice = original;
					const double fraction = original.mw > 0.0
						? take / original.mw : 0.0;
					slice.mw = take;
					slice.capex = original.capex * fraction;
					slice.jobs = original.jobs * fraction;
					slice.cash = Money{};
					slice.id = original.id + "-o" + std::to_string(slot);
					slice.owner_company = company.id;
					slice.owner_group.clear();
					pieces[pointer].push_back(std::move(slice));
					remaining -= take;
					need -= take;
				}
				if (remaining <= eps) {
					pointer += 1;
					remaining = pointer < order.size()
						? ws.power_plants[
							static_cast<std::size_t>(order[pointer])].mw
						: 0.0;
				}
			}
		}
		bool nation_sliced = false;
		for (std::size_t position = 0; position < order.size(); ++position) {
			if (pieces[position].empty()) {
				continue;
			}
			replacements[order[position]] = std::move(pieces[position]);
			nation_sliced = true;
		}
		sliced_any = sliced_any || nation_sliced;
	}
	if (!sliced_any) {
		return;
	}
	std::vector<PowerPlant> rebuilt;
	rebuilt.reserve(ws.power_plants.size() + 8);
	for (std::size_t index = 0; index < ws.power_plants.size(); ++index) {
		const auto found = replacements.find(static_cast<int>(index));
		if (found != replacements.end()) {
			for (PowerPlant& slice : found->second) {
				rebuilt.push_back(std::move(slice));
			}
		} else {
			rebuilt.push_back(std::move(ws.power_plants[index]));
		}
	}
	ws.power_plants.swap(rebuilt);
	ws.energy_seed_mode = "sliced_exact";
}

} // namespace

// Save antigo com parque já semeado (sem dono nominal) e usina nova concluída
// depois do dia 0: atribui usinas INTEIRAS pelo maior déficit de alvo. Não
// re-semeia MW/capex nem move dinheiro; só metadado. Idempotente.
void assign_energy_owners(WorldState& ws) {
	if (!ws.private_plants || ws.energy_companies.empty()
			|| ws.power_plants.empty()) {
		return;
	}
	std::map<std::string, std::vector<int>> companies_by_nation;
	for (std::size_t index = 0; index < ws.energy_companies.size(); ++index) {
		const EnergyCompany& company = ws.energy_companies[index];
		if (company.nation.empty()) {
			continue;
		}
		companies_by_nation[company.nation].push_back(
			static_cast<int>(index));
	}
	for (auto& row : companies_by_nation) {
		std::sort(row.second.begin(), row.second.end(),
			[&ws](int a, int b) {
				const EnergyCompany& ca = ws.energy_companies[
					static_cast<std::size_t>(a)];
				const EnergyCompany& cb = ws.energy_companies[
					static_cast<std::size_t>(b)];
				if (ca.slot != cb.slot) {
					return ca.slot < cb.slot;
				}
				return ca.id < cb.id;
			});
	}
	std::map<std::string, std::vector<int>> plants_by_nation;
	for (std::size_t index = 0; index < ws.power_plants.size(); ++index) {
		PowerPlant& plant = ws.power_plants[index];
		if (plant.city_index < 0
				|| plant.city_index >= static_cast<int>(ws.cities.size())
				|| !(plant.mw > 0.0)) {
			continue;
		}
		const std::string& nation =
			ws.cities[static_cast<std::size_t>(plant.city_index)].nation;
		plants_by_nation[nation].push_back(static_cast<int>(index));
	}
	bool assigned_any = false;
	for (auto& row : plants_by_nation) {
		const auto companies_found = companies_by_nation.find(row.first);
		const auto ownership_found = ws.state_ownership.find(row.first);
		if (companies_found == companies_by_nation.end()
				|| ownership_found == ws.state_ownership.end()
				|| companies_found->second.size() != 6) {
			continue;
		}
		std::vector<int>& companies = companies_found->second;
		std::vector<int> unassigned;
		double total_mw = 0.0;
		double assigned_mw[6] = {};
		for (const int plant_index : row.second) {
			PowerPlant& plant =
				ws.power_plants[static_cast<std::size_t>(plant_index)];
			total_mw += plant.mw;
			const auto company_slot = std::find_if(
				companies.begin(), companies.end(),
				[&ws, &plant](int company_index) {
					return ws.energy_companies[
						static_cast<std::size_t>(company_index)].id
						== plant.owner_company;
				});
			if (company_slot != companies.end()) {
				const std::size_t slot = static_cast<std::size_t>(
					company_slot - companies.begin());
				assigned_mw[slot] += plant.mw;
			} else if (plant.owner_company.empty()
					&& plant.owner_group.empty()) {
				unassigned.push_back(plant_index);
			}
		}
		if (unassigned.empty() || !(total_mw > 0.0)) {
			continue;
		}
		const double state_share = std::clamp(
			ownership_found->second.state_share_capacity, 0.0, 1.0);
		double target[6] = {};
		double target_sum = 0.0;
		for (int slot = 0; slot < 5; ++slot) {
			target[slot] = (slot == 0 ? state_share
				: (1.0 - state_share) / 5.0) * total_mw;
			target_sum += target[slot];
		}
		target[5] = std::max(0.0, total_mw - target_sum);
		std::sort(unassigned.begin(), unassigned.end(),
			[&ws](int a, int b) {
				const PowerPlant& pa =
					ws.power_plants[static_cast<std::size_t>(a)];
				const PowerPlant& pb =
					ws.power_plants[static_cast<std::size_t>(b)];
				if (pa.mw != pb.mw) {
					return pa.mw > pb.mw;
				}
				return pa.id < pb.id;
			});
		for (const int plant_index : unassigned) {
			int chosen = 0;
			double best = -1e300;
			for (int slot = 0; slot < 6; ++slot) {
				const double deficit = target[slot] - assigned_mw[slot];
				if (deficit > best + 1e-12) {
					best = deficit;
					chosen = slot;
				}
			}
			PowerPlant& plant =
				ws.power_plants[static_cast<std::size_t>(plant_index)];
			const EnergyCompany& company = ws.energy_companies[
				static_cast<std::size_t>(companies[
					static_cast<std::size_t>(chosen)])];
			plant.owner_company = company.id;
			assigned_mw[chosen] += plant.mw;
			assigned_any = true;
		}
	}
	if (assigned_any) {
		ws.energy_seed_mode = "whole_plant_legacy_save";
	}
}

void apply_power_plant_project(WorldState& ws,
		const ConstructionProject& project) {
	if (ws.power_cities.size() != ws.cities.size()) {
		ws.power_cities.resize(ws.cities.size());
	}
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		if (ws.cities[index].id != project.city) {
			continue;
		}
		PowerCityState& state = ws.power_cities[index];
		state.has_data = true;
		PowerPlant plant;
		plant.id = project.id;
		plant.city_index = static_cast<int>(index);
		plant.fuel = std::clamp(project.power_fuel, 0, kPowerFuelCount - 1);
		plant.mw = std::max(0.0, project.power_mw);
		plant.owner_group = project.group_id;
		plant.owner_nation = ws.cities[index].nation;
		plant.capex = port_to_double(project.total_cost);
		plant.opex_per_mwh = ws.power_params.opex_per_mwh[plant.fuel];
		// D-122: CF de sítio da usina nova (potencial local com teto e
		// penalidade). Térmica recebe o CF declarado da fonte.
		double solar_mean = 0.0;
		int solar_months = 0;
		for (int month = 0; month < kPowerMonthCount; ++month) {
			if (state.solar_month[month] > 0.0) {
				solar_mean += state.solar_month[month];
				solar_months += 1;
			}
		}
		if (solar_months > 0) {
			solar_mean /= static_cast<double>(solar_months);
		}
		plant.cf_base = power_local_cf(ws.power_params, plant.fuel,
			solar_mean, state.wind_ms);
		plant.jobs = plant.mw * 0.4;
		// Leva P (etapa 1 / P-D7): o 20,0 fixo era 362x o salario-dia do mundo
		// (`salary_day_xgs` ~ 0,0553). Com a flag ligada a folha da usina nova
		// segue a ancora salarial derivada do proprio sim (a mesma de D-118);
		// desligada, o caminho anterior bit a bit.
		plant.wage = ws.power_fuel
			? (ws.power_params.salary_day_xgs > 0.0
				? ws.power_params.salary_day_xgs : kLaborWageInitial)
			: 20.0;
		plant.built_day = ws.day;
		ws.power_plants.push_back(plant);
		after_load(ws);
		return;
	}
}

void PowerParams::apply(const std::map<std::string, double>& v) {
	const auto get = [&v](const std::string& key, double& out) {
		const auto found = v.find(key);
		if (found != v.end()) {
			out = found->second;
		}
	};
	get("kwh_per_capita_day", kwh_per_capita_day);
	get("income_elasticity", income_elasticity);
	get("income_index_cap", income_index_cap);
	get("share_households", share_households);
	get("share_industry", share_industry);
	get("share_services", share_services);
	get("share_other", share_other);
	get("access_floor", access_floor);
	get("loss_floor_pct", loss_floor_pct);
	get("loss_max_pct", loss_max_pct);
	get("loss_infra_reduction", loss_infra_reduction);
	get("operator_access_pct", operator_access_pct);
	get("connected_score", connected_score);
	get("partial_score", partial_score);
	get("partial_line_share", partial_line_share);
	get("partial_line_min_mw", partial_line_min_mw);
	get("price_scale", price_scale);
	get("price_floor", price_floor_sd);
	get("price_ceiling", price_ceiling_sd);
	// D-118: âncora salário-dia -> XGS (derivada do mundo no seed; no save
	// ela vem no mesmo mapa). Ausente = 0 -> `resolve_money` usa o salário
	// inicial declarado até o seed derivar do sim.
	get("salary_day_xgs", salary_day_xgs);
	get("fuel_import_premium", fuel_import_premium);
	get("industry_floor", industry_floor);
	get("self_generation_floor", self_generation_floor);
	get("service_factor_min", service_factor_min);
	get("industry_cost_share_max", industry_cost_share_max);
	get("stress_per_unserved", stress_per_unserved);
	get("stress_duration_days", stress_duration_days);
	get("ration_threshold", ration_threshold);
	get("voll_multiple", voll_multiple);
	get("retail_network_share", retail_network_share);
	get("retail_scarcity_days", retail_scarcity_days);
	// R6: nível de partida e escala simulada do caminho ON (docs/economy/
	// power_anchor.md). Lidos sempre; só usados com `power_fuel` ON.
	get("price_anchor", price_anchor);
	get("retail_network_share_on", retail_network_share_on);
	get("demand_scale", demand_scale);
	get("build_share_demand", build_share_demand);
	get("thermal_cap_multiple", thermal_cap_multiple);
	get("capex_per_mw_line", capex_per_mw_line_sd);
	get("line_build_share_demand", line_build_share_demand);
	for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
		const std::string name = kFuelNames[fuel];
		get("cf_" + name, cf[fuel]);
		get("fuel_t_per_mwh_" + name, fuel_t_per_mwh[fuel]);
		get("capex_per_mw_" + name, capex_per_mw_sd[fuel]);
		get("opex_per_mwh_" + name, opex_per_mwh_sd[fuel]);
		// D-122: balanceamento das renováveis (defaults declarados).
		get("capex_mult_" + name, capex_mult[fuel]);
		get("cf_cap_" + name, cf_cap[fuel]);
		get("balance_penalty_" + name, balance_penalty[fuel]);
		get("capacity_credit_" + name, capacity_credit[fuel]);
		get("weather_amp_" + name, weather_amp[fuel]);
	}
	{
		double days = static_cast<double>(build_days_hydro);
		get("build_days_hydro", days);
		build_days_hydro = static_cast<int>(days);
	}
	get("hydro_season_amp", hydro_season_amp);
	get("wind_cf_ref_ms", wind_cf_ref_ms);
	get("wind_cf_ref", wind_cf_ref);
	get("wind_cf_exponent", wind_cf_exponent);
	const auto get_int = [&v](const std::string& key, int& out) {
		const auto found = v.find(key);
		if (found != v.end()) {
			out = static_cast<int>(found->second);
		}
	};
	get_int("build_ration_days", build_ration_days);
	get_int("build_cooldown_days", build_cooldown_days);
	get_int("build_days_plant", build_days_plant);
	get_int("build_days_line", build_days_line);
	// Normaliza as participações de demanda (soma 1; tudo zero = default).
	const double share_sum = share_households + share_industry
		+ share_services + share_other;
	if (share_sum <= 1e-9) {
		share_households = 0.30;
		share_industry = 0.42;
		share_services = 0.21;
		share_other = 0.07;
	} else {
		share_households /= share_sum;
		share_industry /= share_sum;
		share_services /= share_sum;
		share_other /= share_sum;
	}
	price_scale = std::max(0.0, price_scale);
	price_floor_sd = std::max(0.0, price_floor_sd);
	price_ceiling_sd = std::max(price_floor_sd, price_ceiling_sd);
	retail_network_share = std::clamp(retail_network_share, 0.0, 0.9);
	retail_scarcity_days = std::max(0.0, retail_scarcity_days);
	// R6: nunca 0 no preço (o custo marginal não colapsa); a escala é uma
	// fração do mundo (0 = legado no caminho OFF).
	price_anchor = std::clamp(price_anchor, 0.01, 10.0);
	retail_network_share_on = std::clamp(
		retail_network_share_on, 0.0, 0.9);
	demand_scale = std::clamp(demand_scale, 0.0, 1.0);
	loss_floor_pct = std::clamp(loss_floor_pct, 0.0, 50.0);
	loss_max_pct = std::clamp(loss_max_pct, loss_floor_pct, 80.0);
	kwh_per_capita_day = std::max(0.0, kwh_per_capita_day);
	income_elasticity = std::max(0.0, income_elasticity);
	income_index_cap = std::max(0.1, income_index_cap);
	for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
		cf[fuel] = std::clamp(cf[fuel], 0.0, 1.0);
		fuel_t_per_mwh[fuel] = std::max(0.0, fuel_t_per_mwh[fuel]);
		opex_per_mwh_sd[fuel] = std::max(0.0, opex_per_mwh_sd[fuel]);
		capex_per_mw_sd[fuel] = std::max(0.0, capex_per_mw_sd[fuel]);
		capex_mult[fuel] = std::clamp(capex_mult[fuel], 0.0, 20.0);
		cf_cap[fuel] = std::clamp(cf_cap[fuel], 0.0, 1.0);
		balance_penalty[fuel] = std::clamp(balance_penalty[fuel], 0.0, 1.0);
		capacity_credit[fuel] = std::clamp(capacity_credit[fuel], 0.0, 1.0);
		weather_amp[fuel] = std::clamp(weather_amp[fuel], 0.0, 0.9);
	}
	capex_per_mw_line_sd = std::max(0.0, capex_per_mw_line_sd);
	build_days_hydro = std::max(0, build_days_hydro);
	hydro_season_amp = std::clamp(hydro_season_amp, 0.0, 0.9);
	wind_cf_ref_ms = std::max(0.1, wind_cf_ref_ms);
	wind_cf_ref = std::clamp(wind_cf_ref, 0.0, 1.0);
	wind_cf_exponent = std::clamp(wind_cf_exponent, 0.0, 6.0);
	salary_day_xgs = std::max(0.0, salary_day_xgs);
	resolve_money();
}


void PowerParams::resolve_money() {
	// Âncora do mundo (XGS por salário-dia). Sem a âncora derivada, usa o
	// salário inicial declarado do núcleo — nunca 0 (preço não colapsa).
	const double anchor = salary_day_xgs > 0.0
		? salary_day_xgs : kLaborWageInitial;
	price_floor = std::max(0.0, price_floor_sd) * anchor;
	price_ceiling = std::max(price_floor_sd, price_ceiling_sd) * anchor;
	capex_per_mw_line = std::max(0.0, capex_per_mw_line_sd) * anchor;
	for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
		opex_per_mwh[fuel] = std::max(0.0, opex_per_mwh_sd[fuel]) * anchor;
		capex_per_mw[fuel] = std::max(0.0, capex_per_mw_sd[fuel]) * anchor;
	}
}

// ---------------------------------------------------------------------------
// Semeadura (dado público) e load.
// ---------------------------------------------------------------------------
void power_params_to_map(const PowerParams& p,
		std::map<std::string, double>& out) {
	out.clear();
	const auto put = [&out](const std::string& key, double value) {
		out[key] = value;
	};
	put("kwh_per_capita_day", p.kwh_per_capita_day);
	put("income_elasticity", p.income_elasticity);
	put("income_index_cap", p.income_index_cap);
	put("share_households", p.share_households);
	put("share_industry", p.share_industry);
	put("share_services", p.share_services);
	put("share_other", p.share_other);
	put("access_floor", p.access_floor);
	put("loss_floor_pct", p.loss_floor_pct);
	put("loss_max_pct", p.loss_max_pct);
	put("loss_infra_reduction", p.loss_infra_reduction);
	put("operator_access_pct", p.operator_access_pct);
	put("connected_score", p.connected_score);
	put("partial_score", p.partial_score);
	put("partial_line_share", p.partial_line_share);
	put("partial_line_min_mw", p.partial_line_min_mw);
	put("price_scale", p.price_scale);
	put("price_floor", p.price_floor_sd);
	put("price_ceiling", p.price_ceiling_sd);
	put("fuel_import_premium", p.fuel_import_premium);
	put("industry_floor", p.industry_floor);
	put("self_generation_floor", p.self_generation_floor);
	put("service_factor_min", p.service_factor_min);
	put("industry_cost_share_max", p.industry_cost_share_max);
	put("stress_per_unserved", p.stress_per_unserved);
	put("stress_duration_days", p.stress_duration_days);
	put("ration_threshold", p.ration_threshold);
	put("voll_multiple", p.voll_multiple);
	put("retail_network_share", p.retail_network_share);
	put("retail_scarcity_days", p.retail_scarcity_days);
	put("build_ration_days", static_cast<double>(p.build_ration_days));
	put("build_cooldown_days", static_cast<double>(p.build_cooldown_days));
	put("build_share_demand", p.build_share_demand);
	put("thermal_cap_multiple", p.thermal_cap_multiple);
	put("build_days_plant", static_cast<double>(p.build_days_plant));
	put("build_days_line", static_cast<double>(p.build_days_line));
	put("capex_per_mw_line", p.capex_per_mw_line_sd);
	put("line_build_share_demand", p.line_build_share_demand);
	// D-118: a âncora salário-dia -> XGS vai no mapa (save v36) para o load
	// converter a regra com o MESMO fator do dia do seed, não com o salário
	// de hoje.
	put("salary_day_xgs", p.salary_day_xgs);
	for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
		const std::string name = kFuelNames[fuel];
		put("cf_" + name, p.cf[fuel]);
		put("fuel_t_per_mwh_" + name, p.fuel_t_per_mwh[fuel]);
		put("capex_per_mw_" + name, p.capex_per_mw_sd[fuel]);
		put("opex_per_mwh_" + name, p.opex_per_mwh_sd[fuel]);
		// D-122 (save v38): balanceamento das renováveis no mapa de regra.
		put("capex_mult_" + name, p.capex_mult[fuel]);
		put("cf_cap_" + name, p.cf_cap[fuel]);
		put("balance_penalty_" + name, p.balance_penalty[fuel]);
		put("capacity_credit_" + name, p.capacity_credit[fuel]);
		put("weather_amp_" + name, p.weather_amp[fuel]);
	}
	put("build_days_hydro", static_cast<double>(p.build_days_hydro));
	put("hydro_season_amp", p.hydro_season_amp);
	put("wind_cf_ref_ms", p.wind_cf_ref_ms);
	put("wind_cf_ref", p.wind_cf_ref);
	put("wind_cf_exponent", p.wind_cf_exponent);
}

// D-118 — âncora salarial do sim: XGS por SALÁRIO-DIA. Média ponderada pela
// população simulada do salário diário semeado do trabalhador não qualificado
// (`Pop::wage_by_level[0]` — o mesmo nível da comparação real do §8.2 do doc
// da E2/E3). Derivada do estado do mundo no seed: determinística, não muda
// com o salário do dia e não é um número escolhido à mão. Sem população ou
// sem salário, usa o salário inicial declarado do núcleo (kLaborWageInitial).
double power_salary_day_xgs(const WorldState& ws) {
	double weighted = 0.0;
	double people = 0.0;
	for (const City& city : ws.cities) {
		const double pop = city.simulation_population > 0.0
			? city.simulation_population : city.population;
		const double wage = city.pop.wage_by_level[0];
		if (pop <= 0.0 || wage <= 0.0) {
			continue;
		}
		weighted += pop * wage;
		people += pop;
	}
	if (people <= 1e-9) {
		return kLaborWageInitial;
	}
	return std::clamp(weighted / people, 1e-4, 10.0);
}

void seed(WorldState& ws, const PowerParams& params,
		const std::map<std::string, PowerNationDef>& nations,
		const std::map<std::string, PowerCityDef>& cities,
		bool only_missing) {
	// D-118: a âncora salarial é derivada do mundo UMA vez (no seed) e vai ao
	// save; um save com o estado de energia manda, inclusive a regra já
	// convertida. Save anterior à âncora (sem a chave) é migrado aqui, uma vez.
	const bool has_save = only_missing && ws.power_ready;
	if (!has_save || ws.power_params.salary_day_xgs <= 0.0) {
		ws.power_params = params;
		ws.power_params.salary_day_xgs = power_salary_day_xgs(ws);
		ws.power_params.resolve_money();
	}
	// Save já tem estado de energia: as definições NÃO sobrescrevem o mundo.
	if (has_save) {
		return;
	}
	const PowerParams& money = ws.power_params;
	const std::size_t count = ws.cities.size();
	ws.power_cities.assign(count, PowerCityState());
	ws.power_plants.clear();
	ws.power_grids.clear();
	ws.interconnects.clear();
	ws.power_interconnects_ready = false;
	// Escala do universo simulado: a economia modela a população simulada
	// (aglomerações urbanas), não a população exibida do mapa. O dado de parque
	// é NACIONAL (mundo exibido); para MW e dinheiro viverem na mesma escala,
	// o parque de cada nação é multiplicado pela fração simulada/exibida da
	// nação. Sem simulação (fixture), a fração é 1 e o parque é o do dado.
	std::map<std::string, double> sim_pop;
	std::map<std::string, double> shown_pop;
	for (const City& city : ws.cities) {
		if (city.population > 0.0 && city.simulation_population > 0.0) {
			sim_pop[city.nation] += city.simulation_population;
			shown_pop[city.nation] += city.population;
		}
	}
	const auto nation_scale = [&sim_pop, &shown_pop](const std::string& nation) {
		const auto sim = sim_pop.find(nation);
		const auto shown = shown_pop.find(nation);
		if (sim == sim_pop.end() || shown == shown_pop.end()
				|| shown->second <= 0.0) {
			return 1.0;
		}
		return std::clamp(sim->second / shown->second, 0.0, 1.0);
	};
	// Ancoragem nacional (D-116): a demanda-base Ember do ano-base e a geração
	// real por fonte são rateadas entre as cidades e viram fator de capacidade
	// por nação × fonte. O rateio usa o MESMO peso da curva global (população
	// simulada × renda^e × acesso / (1 - perda)) medido no seed; a calibração
	// divide a geração real pela geração do modelo com o parque REAL (antes da
	// escala simulada, que se cancela na razão).
	struct NationAnchor {
		double park[kPowerFuelCount] = {};
		double model_gen_mwh[kPowerFuelCount] = {};
		double demand_weight = 0.0;
	};
	std::map<std::string, NationAnchor> anchors;
	std::vector<double> city_weight(count, 0.0);
	std::vector<double> city_income0(count, 0.0);
	std::vector<double> city_loss0(count, 0.0);
	const auto annual_cf = [&params](const PowerCityDef& def, int fuel) {
		double cf = std::clamp(params.cf[fuel], 0.0, 1.0);
		if (fuel == POWER_SOLAR) {
			double sum = 0.0;
			int months = 0;
			for (int month = 0; month < kPowerMonthCount; ++month) {
				if (def.solar_month[month] > 0.0) {
					sum += def.solar_month[month];
					months += 1;
				}
			}
			if (months > 0) {
				cf = sum / static_cast<double>(months);
			}
		}
		return std::clamp(cf, 0.0, 1.0);
	};
	for (std::size_t index = 0; index < count; ++index) {
		const City& city = ws.cities[index];
		const auto city_found = cities.find(city.id);
		const auto nation_found = nations.find(city.nation);
		if (city_found == cities.end() && nation_found == nations.end()) {
			continue;
		}
		PowerCityDef def;
		double access_pct = 100.0;
		double loss_pct = 10.0;
		if (nation_found != nations.end()) {
			access_pct = nation_found->second.access_pct;
			loss_pct = nation_found->second.loss_pct;
		}
		if (city_found != cities.end()) {
			def = city_found->second;
			access_pct = def.access_pct;
			loss_pct = def.loss_pct;
		}
		const double loss0 = std::clamp(loss_pct, params.loss_floor_pct,
			params.loss_max_pct);
		const double people = city.simulation_population > 0.0
			? city.simulation_population : city.population;
		const double income0 = std::clamp(
			std::max(0.0, city.external_income_index), 0.05,
			params.income_index_cap);
		const double access = std::clamp(access_pct / 100.0,
			params.access_floor, 1.0);
		const double loss = std::clamp(loss0 / 100.0, 0.0, 0.8);
		city_weight[index] = std::max(0.0, people)
			* std::pow(income0, params.income_elasticity) * access
			/ std::max(1e-9, 1.0 - loss);
		city_income0[index] = income0;
		city_loss0[index] = loss0;
		NationAnchor& anchor = anchors[city.nation];
		anchor.demand_weight += city_weight[index];
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			const double park = std::max(0.0, def.park[fuel]);
			anchor.park[fuel] += park;
			anchor.model_gen_mwh[fuel] += park * annual_cf(def, fuel)
				* kPowerHoursPerYear;
		}
	}
	for (std::size_t index = 0; index < count; ++index) {
		City& city = ws.cities[index];
		PowerCityState& state = ws.power_cities[index];
		const auto city_found = cities.find(city.id);
		const auto nation_found = nations.find(city.nation);
		if (city_found == cities.end() && nation_found == nations.end()) {
			// Sem dado de energia para a cidade/nação: ausência declarada.
			state.has_data = false;
			continue;
		}
		PowerCityDef def;
		double nation_access = 100.0;
		double nation_urban = 100.0;
		double nation_rural = 100.0;
		double nation_loss = 10.0;
		bool nation_data = false;
		if (nation_found != nations.end()) {
			const PowerNationDef& nation = nation_found->second;
			nation_access = nation.access_pct;
			nation_urban = nation.access_urban_pct;
			nation_rural = nation.access_rural_pct;
			nation_loss = nation.loss_pct;
			nation_data = nation.has_data;
		}
		if (city_found != cities.end()) {
			def = city_found->second;
		}
		// Parque e teto do dado nacional na escala da economia simulada.
		// R6: com `power_fuel` ON a escala é a fração simulada OFICIAL do
		// mundo (Σ sim_population/Σ population, R5-D1/R5-D8), não a fração
		// urbana por nação; OFF mantém a fração simulada/exibida legada.
		const double scale = power_scale_fraction(params, ws.power_fuel,
			nation_scale(city.nation));
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			def.park[fuel] = std::max(0.0, def.park[fuel]) * scale;
			def.cap[fuel] = std::max(0.0, def.cap[fuel]) * scale;
		}
		state.has_data = true;
		state.access_pct = std::clamp(
			city_found != cities.end() ? def.access_pct : nation_access,
			0.0, 100.0);
		state.loss_pct = std::clamp(
			city_found != cities.end() ? def.loss_pct : nation_loss,
			params.loss_floor_pct, params.loss_max_pct);
		// Âncora nacional (D-116): demanda-base × fração simulada, rateada pelo
		// peso de demanda da cidade no seed, e calibração do CF por fonte.
		const auto anchor_found = anchors.find(city.nation);
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			state.cf_scale[fuel] = 1.0;
			if (nation_found == nations.end() || anchor_found == anchors.end()) {
				continue;
			}
			const double real = nation_found->second.generation_mwh_year[fuel];
			const double model = anchor_found->second.model_gen_mwh[fuel];
			if (real >= 0.0 && model > 0.0) {
				// Dado, não chute: a fonte reproduz a geração Ember do ano-base.
				state.cf_scale[fuel] = std::clamp(real / model, 0.0, 5.0);
			}
		}
		if (nation_found != nations.end() && nation_found->second.has_demand
				&& nation_found->second.demand_base_mwh_day > 0.0
				&& anchor_found != anchors.end()
				&& anchor_found->second.demand_weight > 0.0) {
			state.demand_base_mwh = nation_found->second.demand_base_mwh_day
				* scale
				* (city_weight[index] / anchor_found->second.demand_weight);
			state.demand_income0 = city_income0[index];
			state.demand_loss0 = city_loss0[index];
		}
		double park_total = 0.0;
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			const double park = std::max(0.0, def.park[fuel]);
			park_total += park;
			state.cap_mw[fuel] = std::max(0.0, def.cap[fuel]);
			if (power_fuel_is_thermal(fuel)) {
				// Teto de expansão térmica: modelo declarado (não há potencial
				// geográfico para carvão/gás/óleo/nuclear).
				state.cap_mw[fuel] = std::max(state.cap_mw[fuel],
					park * params.thermal_cap_multiple);
			} else {
				// Renovável: o teto é o potencial declarado; sem potencial, o
				// próprio parque (não se inventa local novo).
				state.cap_mw[fuel] = std::max(state.cap_mw[fuel], park);
			}
			for (int month = 0; month < kPowerMonthCount; ++month) {
				state.solar_month[month] = def.solar_month[month];
			}
		}
		// D-122: vento do sítio (GWA) para a obra NOVA render pelo potencial.
		state.wind_ms = std::max(0.0, def.wind_ms);
		const bool operator_nation = nation_data
			&& nation_access >= params.operator_access_pct;
		const double score = 0.65 * nation_urban + 0.35 * nation_rural;
		if (operator_nation && score >= params.connected_score) {
			state.connection = POWER_CONNECTED;
			state.line_mw = 0.0;
		} else if (operator_nation && score >= params.partial_score) {
			state.connection = POWER_PARTIAL;
			state.line_mw = std::max(params.partial_line_min_mw,
				park_total * params.partial_line_share);
		} else {
			state.connection = POWER_ISOLATED;
			state.line_mw = 0.0;
		}
		for (int fuel = 0; fuel < kPowerFuelCount; ++fuel) {
			const double mw = std::max(0.0, def.park[fuel]);
			if (mw <= 0.0) {
				continue;
			}
			PowerPlant plant;
			plant.id = "PWR-" + city.id + "-" + kFuelNames[fuel];
			plant.city_index = static_cast<int>(index);
			plant.fuel = fuel;
			plant.mw = mw;
			plant.owner_nation = city.nation;
			plant.capex = mw * money.capex_per_mw[fuel];
			plant.opex_per_mwh = money.opex_per_mwh[fuel];
			plant.jobs = mw * 0.4;
			// Leva P (etapa 1 / P-D7): folha ancorada no salario-dia do mundo
			// (o 20,0 fixo era 362x). OFF mantem o valor anterior bit a bit.
			plant.wage = ws.power_fuel
				? (money.salary_day_xgs > 0.0
					? money.salary_day_xgs : kLaborWageInitial)
				: 20.0;
			plant.built_day = ws.day;
			plant.initial = true;
			ws.power_plants.push_back(plant);
		}
		PowerGridState& grid = ws.power_grids[city.nation];
		grid.nation = city.nation;
	}
	// Contagem de membros e existência da rede nacional.
	for (auto& row : ws.power_grids) {
		PowerGridState& grid = row.second;
		grid.exists = false;
		grid.connected = 0;
		grid.partial = 0;
		grid.isolated = 0;
		grid.ration_days = 0;
		grid.last_build_day = -1000000;
	}
	for (std::size_t index = 0; index < count; ++index) {
		const PowerCityState& state = ws.power_cities[index];
		PowerGridState& grid = ws.power_grids[ws.cities[index].nation];
		grid.nation = ws.cities[index].nation;
		if (state.connection == POWER_CONNECTED) {
			grid.connected += 1;
			grid.exists = true;
		} else if (state.connection == POWER_PARTIAL) {
			grid.partial += 1;
			grid.exists = true;
		} else {
			grid.isolated += 1;
		}
	}
	// Usinas privadas: fatia exata do parque entre as 6 empresas da nação
	// (só com a flag ON; OFF não toca em nenhuma usina).
	seed_private_plants(ws);
	ws.power_ready = !ws.power_cities.empty();
	after_load(ws);
}

// SimCore — API de declaração de parâmetros e obra de usina (a API de
// rede/obra de linha continua em grid.cpp).
void SimCore::set_power_definitions(const PowerParams& params,
		const std::map<std::string, PowerNationDef>& nations,
		const std::map<std::string, PowerCityDef>& cities,
		bool only_missing) {
	seed(ws_, params, nations, cities, only_missing);
}

void SimCore::set_power_params(const std::map<std::string, double>& values) {
	ws_.power_params.apply(values);
}

void SimCore::set_power_bybuilding(bool enabled) {
	// T2: a flag liga composicao/elasticidade/custo por predio no tick e o
	// status `by_building`; OFF mantem o caminho anterior bit a bit.
	ws_.power_bybuilding = enabled;
}

void SimCore::set_power_intensity(
		const std::map<std::string, double>& values) {
	// Dado declarado (`power_intensity_2026.json`): so' entram produtos com
	// valor finito e > 0; `absent` fica fora do mapa (consumo 0).
	ws_.power_intensity_mwh_per_t.clear();
	for (const auto& row : values) {
		if (row.first.empty() || !std::isfinite(row.second)
				|| row.second <= 0.0) {
			continue;
		}
		ws_.power_intensity_mwh_per_t[row.first] = row.second;
	}
}

void SimCore::set_power_fuel(bool enabled) {
	// Leva P (etapa 1): liga a compra do combustivel DENTRO do mercado (demanda
	// postada em `phase_power`, antes das camadas de comercio), a massa em
	// t/MWh e a folha da usina ancorada no salario-dia do mundo. Sem flag o
	// caminho anterior continua bit a bit (save, status e digest).
	ws_.power_fuel = enabled;
	if (!enabled) {
		ws_.power_fuel_demand.clear();
		// Usinas privadas dependem do B1: sem ele a flag é tratada como
		// desligada (config inválida declarada no log/status).
		if (ws_.private_plants) {
			ws_.private_plants = false;
			ws_.private_plants_config_error =
				"rework.private_plants requer rework.power_fuel";
			ws_.energy_companies.clear();
			ws_.state_ownership.clear();
			ws_.energy_seed_mode = "whole_plant_legacy_save";
		}
	}
}

void SimCore::set_private_plants(bool enabled) {
	if (!enabled) {
		ws_.private_plants = false;
		ws_.private_plants_config_error.clear();
		ws_.energy_companies.clear();
		ws_.state_ownership.clear();
		ws_.energy_seed_mode = "whole_plant_legacy_save";
		return;
	}
	if (!ws_.power_fuel) {
		// Mesma convenção de firms_own_cash/national_treasury: erro visível,
		// flag tratada como desligada.
		ws_.private_plants = false;
		ws_.private_plants_config_error =
			"rework.private_plants requer rework.power_fuel";
		return;
	}
	ws_.private_plants = true;
	ws_.private_plants_config_error.clear();
}

int SimCore::set_energy_companies(
		const std::vector<EnergyCompany>& companies,
		const std::map<std::string, StateOwnershipDef>& ownership) {
	if (!ws_.private_plants) {
		// OFF é inerte: nem catálogo nem mix são guardados no mundo.
		return 0;
	}
	// Merge por id: um save ON que já tem caixa/contabilidade não pode ser
	// zerado quando o PowerService reaplica o catálogo no boot.
	std::map<std::string, std::size_t> existing;
	for (std::size_t index = 0; index < ws_.energy_companies.size(); ++index) {
		existing[ws_.energy_companies[index].id] = index;
	}
	for (const EnergyCompany& incoming : companies) {
		if (incoming.id.empty() || incoming.nation.empty()) {
			continue;
		}
		const auto found = existing.find(incoming.id);
		if (found != existing.end()) {
			EnergyCompany& company =
				ws_.energy_companies[found->second];
			if (!incoming.name.empty()) {
				company.name = incoming.name;
			}
			company.nation = incoming.nation;
			company.role = incoming.role;
			company.kind = incoming.kind;
			company.slot = incoming.slot;
			continue;
		}
		EnergyCompany company = incoming;
		// Definição de catálogo não traz dinheiro nem história.
		company.cash = Money{};
		company.revenue_total = Money{};
		company.cost_total = Money{};
		company.last_day_revenue = Money{};
		company.last_day_cost = Money{};
		company.last_invest_day = -1000000;
		existing[company.id] = ws_.energy_companies.size();
		ws_.energy_companies.push_back(std::move(company));
	}
	if (!ownership.empty()) {
		ws_.state_ownership = ownership;
	}
	return static_cast<int>(ws_.energy_companies.size());
}

void SimCore::set_private_plants_config_error(const std::string& error) {
	ws_.private_plants_config_error = error;
}

bool SimCore::build_power_plant(const std::string& city_id,
		const std::string& fuel_name, double mw, const std::string& group_id,
		std::string* err, bool instant) {
	const auto fail = [&err](const char* message) {
		if (err != nullptr) {
			*err = message;
		}
		return false;
	};
	City* city = find_city(city_id);
	if (city == nullptr) {
		return fail("cidade desconhecida");
	}
	const int fuel = power_fuel_from_name(fuel_name);
	if (fuel < 0) {
		return fail("fonte desconhecida");
	}
	if (!(mw > 0.0)) {
		return fail("capacidade inválida");
	}
	if (ws_.power_cities.size() != ws_.cities.size()) {
		ws_.power_cities.resize(ws_.cities.size());
	}
	const std::size_t index = static_cast<std::size_t>(city - ws_.cities.data());
	PowerCityState& state = ws_.power_cities[index];
	const double cap = state.cap_mw[fuel];
	double used = 0.0;
	for (const PowerPlant& plant : ws_.power_plants) {
		if (plant.city_index == static_cast<int>(index) && plant.fuel == fuel) {
			used += plant.mw;
		}
	}
	for (const ConstructionProject& project : ws_.construction_projects) {
		if (project.kind == CONSTRUCTION_POWER_PLANT
				&& project.city == city->id && project.power_fuel == fuel) {
			used += project.power_mw;
		}
	}
	if (cap > 0.0 && used + mw > cap + 1e-9) {
		return fail("potencial esgotado");
	}
	const PowerParams& params = ws_.power_params;
	// D-122: a obra NOVA paga o capex com o multiplicador declarado da fonte;
	// o parque do ano-base mantém o capex semeado (só a jogabilidade muda).
	const double cost = mw * power_new_capex_per_mw(params, fuel);
	Money* cash = nullptr;
	std::string owner = "state";
	if (group_id.empty()) {
		cash = &city->government_budget;
	} else {
		Group* group = find_group(group_id);
		if (group == nullptr) {
			return fail("grupo desconhecido");
		}
		cash = &group->cash;
		// F9: a obra do grupo viaja com o dono no formato canônico — o refund
		// e a conclusão usam a mesma string.
		owner = group->origin_nation == city->nation
			? "national:" + group->id
			: "foreign:" + group->id + "@" + group->origin_nation;
	}
	if (*cash < port_to_money(cost)) {
		return fail("orçamento insuficiente");
	}
	ConstructionProject project;
	project.id = "PWR-" + city->id + "-" + fuel_name + "-"
		+ std::to_string(ws_.day) + "-" + std::to_string(ws_.power_plants.size());
	project.building_id = project.id;
	project.city = city->id;
	project.owner = owner;
	project.group_id = group_id;
	project.kind = CONSTRUCTION_POWER_PLANT;
	project.power_fuel = fuel;
	project.power_mw = mw;
	project.output_product = -1;
	// B3: quantiza o capex UMA vez; caixa e projeto usam o MESMO Money.
	const Money cost_ticks = port_to_money_bounded(cost,
		port_to_double(*cash));
	if (cost_ticks.ticks <= 0) {
		return fail("orçamento insuficiente");
	}
	project.total_cost = cost_ticks;
	project.duration_days = power_build_days(params, fuel);
	*cash -= cost_ticks;
	if (instant) {
		// Hook de teste/depuração (D-122): a usina entra em operação na hora.
		apply_power_plant_project(ws_, project);
		return true;
	}
	add_construction_project(project);
	return true;
}

} // namespace ogs
