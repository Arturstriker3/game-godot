// dissatisfaction.cpp — B7/F6.3: insatisfação (medição 0..1) e fase social.
// Parte 3/3 do antigo informality.cpp. Módulo de domínio do núcleo.
//
// Cada componente (comida, desemprego, aluguel, inflação, informalidade) é uma
// medição normalizada POR BLOCO (urbano e interior) e agregada por população;
// phase_social só aplica compute_dissatisfaction às cidades do WorldState.
// Peso sem dado fica em zero (gancho B6).
//
// Dono de: compute_dissatisfaction, phase_social.
//
// C++ puro (STL via sim_core.h), sem godot_cpp.

#include "../../sim_core.h"

#include "../../informality_endogenous.h"
#include "../../services_demand.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"

#include <algorithm>
#include <cmath>

namespace ogs {

namespace {

// Constante TU-local: no pai vivia no namespace anônimo único do arquivo e era
// usada também aqui. Cada TU tem agora seu próprio namespace, então ela é
// repetida (mesmo valor) em vez de virar header novo.
constexpr double kB7Eps = 1e-12;

} // namespace

void SimCore::compute_dissatisfaction(City& city) {
	// Normalização POR BLOCO: cada bloco (urbano e interior) divide pela soma
	// dos pesos que ele APLICA de fato. Normalizar o interior pelo total (1,00)
	// o capava em 0,50 (só comida+inflação+informalidade = 0,50) e o índice não
	// alcançava 1,0 no cenário extremo. Terra (kDissatisfactionLand) segue como
	// gancho B6 (peso 0) e não entra em nenhum dos dois blocos hoje.
	//
	// ENERGIA (D-116, correção t106): o divisor NÃO inclui `kDissatisfactionPower`.
	// A falta de energia entra ADITIVA sobre o índice que já existia — com
	// `power_stress == 0` (energia plenamente servida) o índice é IDÊNTICO ao de
	// antes da energia. Somar o peso novo ao divisor (1,00 → 1,20 no urbano,
	// 0,50 → 0,70 no interior) diluía a insatisfação de base em 16,7%/28,6%
	// mesmo sem racionamento, o que amolecia o sistema (viola a D-116).
	const double urban_weight_sum = kDissatisfactionUnemployment
		+ kDissatisfactionRent + kDissatisfactionFood
		+ kDissatisfactionInflation + kDissatisfactionInformality;
	const double urban_weight_div = urban_weight_sum > kB7Eps
		? urban_weight_sum : 1.0;
	const double region_weight_sum = kDissatisfactionFood
		+ kDissatisfactionInflation + kDissatisfactionInformality;
	const double region_weight_div = region_weight_sum > kB7Eps
		? region_weight_sum : 1.0;

	// Urbano.
	{
		Pop& pop = city.pop;
		const double power_stress = std::clamp(city.power_stress, 0.0, 1.0);
		double people_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			people_total += std::max(0.0, pop.stratum_people[s]);
		}
		const double unemployment_rate = pop.unemployed
			/ std::max(pop.labor_force, 1e-9);
		double youth_share = 0.0;
		if (pop.demography_ready) {
			youth_share = std::clamp(pop.age_band[1]
				/ std::max(pop.labor_force, 1e-9), 0.0, 1.0);
		}
		const double u = unemployment_rate
			* (1.0 + kDissatisfactionYouthWeight * youth_share);
		const double infl = std::clamp(
			std::max(pop.food_inflation_month, 0.0), 0.0, 1.0);
		double agg = 0.0;
		double comp_unemployment = 0.0;
		double comp_rent = 0.0;
		double comp_food = 0.0;
		double comp_inflation = 0.0;
		double comp_informality = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double rent = std::clamp(pop.stratum_rent_paid[s]
				/ std::max(pop.stratum_net_income[s], 1e-9), 0.0, 1.0);
			const double food = std::clamp(1.0 - pop.stratum_consumed[s]
				/ std::max(pop.stratum_need[s], 1e-9), 0.0, 1.0);
			const double inf = std::clamp(pop.informal_labor_share[s], 0.0, 1.0);
			const double idx = std::clamp(
				(kDissatisfactionUnemployment * u
					+ kDissatisfactionRent * rent
					+ kDissatisfactionFood * food
					+ kDissatisfactionInflation * infl
					+ kDissatisfactionInformality * inf) / urban_weight_div
					+ kDissatisfactionPower * power_stress,
				0.0, 1.0);
			pop.dissatisfaction_by_stratum[s] = idx;
			const double people = std::max(0.0, pop.stratum_people[s]);
			agg += idx * people;
			comp_unemployment += kDissatisfactionUnemployment * u / urban_weight_div
				* people;
			comp_rent += kDissatisfactionRent * rent / urban_weight_div * people;
			comp_food += kDissatisfactionFood * food / urban_weight_div * people;
			comp_inflation += kDissatisfactionInflation * infl / urban_weight_div
				* people;
			comp_informality += kDissatisfactionInformality * inf / urban_weight_div
				* people;
		}
		pop.dissatisfaction = people_total > kB7Eps
			? std::clamp(agg / people_total, 0.0, 1.0) : 0.0;
		pop.dissatisfaction_unemployment = people_total > kB7Eps
			? comp_unemployment / people_total : 0.0;
		pop.dissatisfaction_rent = people_total > kB7Eps
			? comp_rent / people_total : 0.0;
		pop.dissatisfaction_food = people_total > kB7Eps
			? comp_food / people_total : 0.0;
		pop.dissatisfaction_inflation = people_total > kB7Eps
			? comp_inflation / people_total : 0.0;
		pop.dissatisfaction_informality = people_total > kB7Eps
			? comp_informality / people_total : 0.0;
	}

	// Interior.
	{
		Region& region = city.region;
		const double power_stress = std::clamp(city.power_stress, 0.0, 1.0);
		if (!region.ready || !region.strata_ready) {
			return;
		}
		double people_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			people_total += std::max(0.0, region.stratum_people[s]);
		}
		const double infl = std::clamp(
			std::max(region.food_inflation_month, 0.0), 0.0, 1.0);
		double agg = 0.0;
		double comp_food = 0.0;
		double comp_inflation = 0.0;
		double comp_informality = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double food = std::clamp(1.0 - region.stratum_consumed[s]
				/ std::max(region.stratum_need[s], 1e-9), 0.0, 1.0);
			const double inf = std::clamp(region.informal_labor_share[s], 0.0, 1.0);
			const double idx = std::clamp(
				(kDissatisfactionFood * food
					+ kDissatisfactionInflation * infl
					+ kDissatisfactionInformality * inf) / region_weight_div
					+ kDissatisfactionPower * power_stress,
				0.0, 1.0);
			region.dissatisfaction_by_stratum[s] = idx;
			const double people = std::max(0.0, region.stratum_people[s]);
			agg += idx * people;
			comp_food += kDissatisfactionFood * food / region_weight_div * people;
			comp_inflation += kDissatisfactionInflation * infl / region_weight_div
				* people;
			comp_informality += kDissatisfactionInformality * inf / region_weight_div
				* people;
		}
		region.dissatisfaction = people_total > kB7Eps
			? std::clamp(agg / people_total, 0.0, 1.0) : 0.0;
		region.dissatisfaction_unemployment = 0.0;
		region.dissatisfaction_rent = 0.0;
		region.dissatisfaction_food = people_total > kB7Eps
			? comp_food / people_total : 0.0;
		region.dissatisfaction_inflation = people_total > kB7Eps
			? comp_inflation / people_total : 0.0;
		region.dissatisfaction_informality = people_total > kB7Eps
			? comp_informality / people_total : 0.0;
	}
}

void SimCore::phase_social() {
	// R6c: fecha as DUAS leituras do estoque no fim do dia, depois de toda
	// fase que move populacao (migracao/servicos). E' medicao derivada: nao
	// move dinheiro nem pessoas; deixa o save consistente para o load derivar
	// `informal_share` sem depender de quando o ultimo sync rodou.
	if (ws_.informality_endogenous) {
		for (City& city : ws_.cities) {
			if (city.pop.informal_endogenous_ready) {
				refresh_informality_endogenous_shares(city.pop);
			}
		}
	}
	// Insatisfação é MEDIÇÃO pura (não move dinheiro nem pessoas): laço SERIAL
	// para a ordem de soma ficar determinística (não há acumulador global, mas
	// a ordem fixa preserva o determinismo como nas demais fases mensais).
	for (std::size_t city_index = 0; city_index < ws_.cities.size();
			++city_index) {
		compute_dissatisfaction(ws_.cities[city_index]);
	}
}

} // namespace ogs
