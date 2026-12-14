// FIX da dieta (ESCALA §12.13) — EMPREGO formal com o agregado ON.
//
// O QA pos-dieta encontrou o bloqueador: `labor.cpp` e `seed_services_demand`
// somavam o formal apenas de `service_businesses` e ignoravam
// `service_aggregates`; no dia 1 o formal zerava e o ILO explodia (~20%).
//
// Este teste monta o MESMO livro formal em duas representacoes:
//   * OFF: 4 firmas genericas homogeneas (Sigma business.jobs = 80);
//   * ON:  1 agregado cidade x setor com count = 4 e jobs = 80.
// Roda a transicao (`seed_services_demand`) e o dia de trabalho (`labor_day`)
// e compara o EMPREGO publicado (formal, legado, total, preenchidos, folha)
// com a tolerancia declarada de <= 1e-9 relativo. Equivalencia de emprego, nao
// so' de dinheiro.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cmath>

using doctest::Approx;

namespace {

struct EmploymentResult {
	double seed_formal = 0.0;
	double seed_legacy = 0.0;
	double day_formal = 0.0;
	double day_legacy = 0.0;
	double day_jobs = 0.0;
	double day_posted = 0.0;
	double day_filled = 0.0;
	double day_workers = 0.0;
	double day_wage_bill = 0.0;
	double day_payroll_full = 0.0;
};

EmploymentResult run_day(bool aggregate_on) {
	ogs::test::PocketWorld world;
	REQUIRE(world.ws.cities.size() == 2);
	// O nucleo percorre kMaxServiceSectors; o fixture cresce para a mesma
	// dimensao (mesma preparacao de test_service_aggregate_day.cpp).
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	world.ws.services_loaded = true;
	ogs::ServiceSector& definition = world.ws.service_sectors[0];
	definition.id = "s0";
	definition.name_pt = "s0";
	definition.name_en = "s0";
	definition.name_es = "s0";
	definition.price = 1.0;
	definition.jobs_per_unit = 2.0;
	definition.capital_per_unit = 1.0;
	definition.min_capacity = 5.0;
	definition.pop_share[0] = 1.0;

	ogs::City& city = world.ws.cities[0];
	city.service_wage = 0.2;
	city.service_jobs = 80.0;
	city.service_jobs_formal = 0.0;
	city.service_jobs_legacy = 0.0;
	city.service_cash = ogs::port_to_money(1000.0);
	city.power_service_factor = 1.0;
	city.pop.service_spend = ogs::port_to_money(0.0);
	city.pop.savings = ogs::port_to_money(0.0);
	city.opex_revenue = 0.0;
	city.government_budget = ogs::port_to_money(0.0);
	city.external_income_index = 1.0;
	city.pop.children = 0.0;
	city.pop.education[0] = 1000.0;
	city.pop.participation[0] = 0.6;
	city.service_demand_day = -1;

	world.ws.services_demand = true;
	world.ws.service_tail_aggregate = aggregate_on;
	world.ws.day = 0;
	const int firms = 4;
	if (aggregate_on) {
		ogs::ServiceAggregate aggregate;
		aggregate.city = city.id;
		aggregate.sector = 0;
		aggregate.count = firms;
		aggregate.capacity = 10.0 * firms;
		aggregate.jobs = 20.0 * firms;
		aggregate.workers = 20.0 * firms;
		aggregate.capital_left = 25.0 * firms;
		aggregate.name_seed = 12345ULL;
		world.ws.service_aggregates.push_back(std::move(aggregate));
	} else {
		for (int index = 0; index < firms; ++index) {
			ogs::ServiceBusiness business;
			business.id = index + 1;
			business.city = city.id;
			business.sector = 0;
			business.owner_kind = ogs::ServiceBusiness::kOwnerTail;
			business.capacity = 10.0;
			business.jobs = 20.0;
			business.workers = 20.0;
			business.capital_left = 25.0;
			business.name_seed = 1000ULL + index;
			world.ws.service_businesses.push_back(std::move(business));
		}
	}
	world.core.rebuild_service_indexes();

	EmploymentResult out;
	// Transicao declarada (D3/D7): formal = businesses + aggregates; o legado
	// e' o residual do `service_jobs` corrente.
	world.core.seed_services_demand();
	out.seed_formal = city.service_jobs_formal;
	out.seed_legacy = city.service_jobs_legacy;

	// Dia 1: labor_day recomputa formal/legado e publica o emprego do setor.
	world.ws.day = 1;
	world.core.labor_day(city);
	out.day_formal = city.service_jobs_formal;
	out.day_legacy = city.service_jobs_legacy;
	out.day_jobs = city.service_jobs;
	out.day_posted = city.service_jobs_posted;
	out.day_filled = city.service_jobs_filled;
	out.day_workers = city.service_workers;
	out.day_wage_bill = city.service_wage_bill;
	out.day_payroll_full = city.service_payroll_full;
	return out;
}

void check_close(double left, double right, const char* label) {
	CAPTURE(label);
	CHECK(left == Approx(right).epsilon(1e-9));
}

}  // namespace

TEST_CASE("FIX dieta: emprego formal identico com agregado e com firmas") {
	const EmploymentResult off = run_day(false);
	const EmploymentResult on = run_day(true);

	// A prova do bloqueador: o formal nao pode zerar no dia 1.
	check_close(off.seed_formal, 80.0, "seed formal (individual)");
	check_close(on.seed_formal, 80.0, "seed formal (agregado)");
	check_close(off.day_formal, 80.0, "dia 1 formal (individual)");
	check_close(on.day_formal, 80.0, "dia 1 formal (agregado)");

	check_close(off.seed_formal, on.seed_formal, "seed formal");
	check_close(off.seed_legacy, on.seed_legacy, "seed legado");
	check_close(off.day_formal, on.day_formal, "dia 1 formal");
	check_close(off.day_legacy, on.day_legacy, "dia 1 legado");
	check_close(off.day_jobs, on.day_jobs, "dia 1 service_jobs");
	check_close(off.day_posted, on.day_posted, "dia 1 V_posted");
	check_close(off.day_filled, on.day_filled, "dia 1 preenchidos");
	check_close(off.day_workers, on.day_workers, "dia 1 workers");
	check_close(off.day_wage_bill, on.day_wage_bill, "dia 1 folha paga");
	check_close(off.day_payroll_full, on.day_payroll_full, "dia 1 folha devida");
}
