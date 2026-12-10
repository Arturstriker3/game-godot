// mortality.cpp — B7/F6.3: mortalidade mensal (fome + saúde). Parte 2/3 do
// antigo informality.cpp. Módulo de domínio do núcleo.
//
// A tabela base de vida e as coortes vêm de fora; aqui só se aplica o EXCESSO
// declarado (kFamineMortalityWeight, kHealthMortalityWeight) sobre a
// satisfação alimentar e o gap de saúde, com contador de meses de fome
// (kFoodMortalityThreshold, kMortalityMaxExcess).
//
// Dono de: mortality_severity (helper TU-local), mortality_month,
// region_mortality_month.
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

// Severidade de mortalidade (fome + saúde) a partir da satisfação alimentar e
// do gap de saúde. `food_gap^2` concentra o efeito de fome aguda.
double mortality_severity(double satisfaction, double health_ref,
		double health_access) {
	const double food_gap = std::clamp(
		(kFoodMortalityThreshold - satisfaction) / kFoodMortalityThreshold,
		0.0, 1.0);
	const double health_gap = std::clamp(
		1.0 - health_access / std::max(health_ref, 1e-9), 0.0, 1.0);
	return std::clamp(kFamineMortalityWeight * food_gap * food_gap
			+ kHealthMortalityWeight * health_gap, 0.0, kMortalityMaxExcess);
}

} // namespace

double SimCore::mortality_month(Pop& pop, const City& city,
		double* death_band) const {
	for (int band = 0; band < kAgeBands; ++band) {
		death_band[band] = 0.0;
	}
	const auto found = ws_.age_structures.find(city.nation);
	if (found == ws_.age_structures.end() || !found->second.valid
			|| !pop.demography_ready) {
		return 0.0;
	}
	const AgeStructure& structure = found->second;
	double total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		total += std::max(0.0, pop.age_band[band]);
	}
	if (total <= 0.0) {
		return 0.0;
	}
	const double base_deaths = total
		* structure.deaths_per_1000 / 1000.0 / 12.0;
	const double severity = mortality_severity(
		std::clamp(pop.satisfaction_prev, 0.0, 1.0),
		std::max(pop.health_access_ref, 1e-9), nation_health_access(city));
	const double mult = 1.0 + severity;
	// Repartição por faixa com vulnerabilidade (crianças 0-14 e idosos 65+
	// pesam mais).
	double shape[kAgeBands];
	double shape_total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		shape[band] = std::max(0.0, pop.age_band[band])
			* kAgeDeathWeight[band]
			* (1.0 + severity * kAgeMortalityVulnerability[band]);
		shape_total += shape[band];
	}
	for (int band = 0; band < kAgeBands; ++band) {
		death_band[band] = shape_total > 0.0
			? base_deaths * mult * shape[band] / shape_total
			: base_deaths * mult / double(kAgeBands);
	}
	const double famine_severity = std::clamp(
		kFamineMortalityWeight
			* std::pow(std::clamp((kFoodMortalityThreshold
				- std::clamp(pop.satisfaction_prev, 0.0, 1.0))
				/ kFoodMortalityThreshold, 0.0, 1.0), 2.0),
		0.0, kMortalityMaxExcess);
	pop.deaths_expected = base_deaths;
	pop.deaths_total = base_deaths * mult;
	pop.excess_deaths_total += base_deaths * severity;
	pop.excess_deaths_famine_total += base_deaths * famine_severity;
	if (std::clamp(pop.satisfaction_prev, 0.0, 1.0) < kFoodMortalityThreshold) {
		pop.famine_months += 1;
	} else {
		pop.famine_months = 0;
	}
	return base_deaths;
}

double SimCore::region_mortality_month(Region& region, const City& city,
		double* death_band) const {
	for (int band = 0; band < kAgeBands; ++band) {
		death_band[band] = 0.0;
	}
	const auto found = ws_.age_structures.find(city.nation);
	if (found == ws_.age_structures.end() || !found->second.valid
			|| !region.demography_ready) {
		return 0.0;
	}
	const AgeStructure& structure = found->second;
	double total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		total += std::max(0.0, region.age_band[band]);
	}
	if (total <= 0.0) {
		return 0.0;
	}
	const double base_deaths = total
		* structure.deaths_per_1000 / 1000.0 / 12.0;
	const double severity = mortality_severity(
		std::clamp(region.satisfaction, 0.0, 1.0),
		std::max(region.health_access_ref, 1e-9), nation_health_access(city));
	const double mult = 1.0 + severity;
	double shape[kAgeBands];
	double shape_total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		shape[band] = std::max(0.0, region.age_band[band])
			* kAgeDeathWeight[band]
			* (1.0 + severity * kAgeMortalityVulnerability[band]);
		shape_total += shape[band];
	}
	for (int band = 0; band < kAgeBands; ++band) {
		death_band[band] = shape_total > 0.0
			? base_deaths * mult * shape[band] / shape_total
			: base_deaths * mult / double(kAgeBands);
	}
	const double famine_severity = std::clamp(
		kFamineMortalityWeight
			* std::pow(std::clamp((kFoodMortalityThreshold
				- std::clamp(region.satisfaction, 0.0, 1.0))
				/ kFoodMortalityThreshold, 0.0, 1.0), 2.0),
		0.0, kMortalityMaxExcess);
	region.deaths_expected = base_deaths;
	region.deaths_total = base_deaths * mult;
	region.excess_deaths_total += base_deaths * severity;
	region.excess_deaths_famine_total += base_deaths * famine_severity;
	if (std::clamp(region.satisfaction, 0.0, 1.0) < kFoodMortalityThreshold) {
		region.famine_months += 1;
	} else {
		region.famine_months = 0;
	}
	return base_deaths;
}

// ---------------------------------------------------------------------------
// Insatisfação (medição 0..1) e fase social.
// ---------------------------------------------------------------------------

} // namespace ogs
