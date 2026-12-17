// R8.7 (rework.vehicle_pop_demand) - parametros declarados e deterministicos
// do consumo de veiculos pelas familias. docs/economy/vehicle_inputs_r8_7.md.
#include "sim/vehicle_pop_demand.h"

namespace ogs {
namespace vehicle_pop_demand {
namespace {

constexpr double kDaysPerYear = 365.0;
// Pesos por quintil (declared:balancing), soma 4,0.
constexpr double kTruckQuintileWeight[5] = {0.05, 0.15, 0.40, 1.00, 2.40};
// Unidades/ano por pessoa (declared:balancing, calibracao pequena).
constexpr double kTruckAnnualPerCapita = 1.5e-8;
constexpr double kShipAnnualPerCapita = 2.0e-8;
constexpr double kPlaneAnnualPerCapita = 8.0e-9;

}  // namespace

double quintile_weight(int quintile) {
	if (quintile < 0 || quintile >= 5) {
		return 0.0;
	}
	return kTruckQuintileWeight[quintile];
}

bool is_high_income(const WorldState& ws, const std::string& nation) {
	const auto found = ws.income_groups.find(nation);
	return found != ws.income_groups.end() && found->second == "HIC";
}

double annual_units_per_capita(int modal, int quintile, bool high_income) {
	if (quintile < 0 || quintile >= 5) {
		return 0.0;
	}
	if (modal == kModalTruck) {
		return kTruckAnnualPerCapita * quintile_weight(quintile);
	}
	if (!high_income || quintile != 4) {
		return 0.0;
	}
	if (modal == kModalShip) {
		return kShipAnnualPerCapita;
	}
	if (modal == kModalPlane) {
		return kPlaneAnnualPerCapita;
	}
	return 0.0;
}

double daily_want_tons(int modal, int quintile, double people,
		bool high_income) {
	if (!(people > 0.0)) {
		return 0.0;
	}
	return people * annual_units_per_capita(modal, quintile, high_income)
		/ kDaysPerYear;
}

}  // namespace vehicle_pop_demand
}  // namespace ogs
