// D-MEM-01/04 (ESCALA §12.3) — agregado representativo por cidade x setor.
//
// Passo 1: a MIGRACAO de representacao nao muda nenhuma soma. Todas as firmas
// genericas de um par cidade x setor viram um unico ServiceAggregate; as
// individuais (owner_kind != tail) permanecem linha. O dinheiro do mundo nao e'
// tocado (a compactacao e' contabil, nao fluxo).
//
// A tolerancia do desenho e' <= 1e-9 relativo; aqui a soma e' feita na MESMA
// ordem do vetor original, entao o erro observado deve ser apenas de associacao
// do proprio agregado.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

struct Totals {
	int count = 0;
	double capacity = 0.0;
	double jobs = 0.0;
	double workers = 0.0;
	double capital = 0.0;
	double capital_left = 0.0;
	double revenue = 0.0;
	double wages = 0.0;
	double input_cost = 0.0;
	double service_cost = 0.0;
	double profit = 0.0;
	int max_loss_days = 0;
};

void add_totals(Totals& totals, const ogs::ServiceBusiness& business) {
	++totals.count;
	totals.capacity += business.capacity;
	totals.jobs += business.jobs;
	totals.workers += business.workers;
	totals.capital += business.capital;
	totals.capital_left += business.capital_left;
	totals.revenue += business.revenue;
	totals.wages += business.wages;
	totals.input_cost += business.input_cost;
	totals.service_cost += business.service_cost;
	totals.profit += business.profit;
	totals.max_loss_days = std::max(totals.max_loss_days,
		business.loss_days);
}

void add_totals(Totals& totals, const ogs::ServiceAggregate& aggregate) {
	totals.count += aggregate.count;
	totals.capacity += aggregate.capacity;
	totals.jobs += aggregate.jobs;
	totals.workers += aggregate.workers;
	totals.capital += aggregate.capital;
	totals.capital_left += aggregate.capital_left;
	totals.revenue += aggregate.revenue;
	totals.wages += aggregate.wages;
	totals.input_cost += aggregate.input_cost;
	totals.service_cost += aggregate.service_cost;
	totals.profit += aggregate.profit;
	totals.max_loss_days = std::max(totals.max_loss_days,
		aggregate.loss_days);
}

void check_same(const Totals& before, const Totals& after) {
	// <= 1e-9 relativo (D-MEM-01/§12.9). Approx usa epsilon relativo.
	CHECK(before.count == after.count);
	CHECK(before.capacity == Approx(after.capacity).epsilon(1e-9));
	CHECK(before.jobs == Approx(after.jobs).epsilon(1e-9));
	CHECK(before.workers == Approx(after.workers).epsilon(1e-9));
	CHECK(before.capital == Approx(after.capital).epsilon(1e-9));
	CHECK(before.capital_left == Approx(after.capital_left).epsilon(1e-9));
	CHECK(before.revenue == Approx(after.revenue).epsilon(1e-9));
	CHECK(before.wages == Approx(after.wages).epsilon(1e-9));
	CHECK(before.input_cost == Approx(after.input_cost).epsilon(1e-9));
	CHECK(before.service_cost == Approx(after.service_cost).epsilon(1e-9));
	CHECK(before.profit == Approx(after.profit).epsilon(1e-9));
	CHECK(before.max_loss_days == after.max_loss_days);
}

}  // namespace

TEST_CASE("D-MEM: compactar a cauda preserva todas as somas") {
	ogs::test::PocketWorld world;
	REQUIRE(world.ws.cities.size() == 2);
	world.ws.service_sectors.assign(2, ogs::ServiceSector{});
	world.ws.services_loaded = true;
	const std::string city_a = world.ws.cities[0].id;
	const std::string city_b = world.ws.cities[1].id;
	REQUIRE_FALSE(city_a.empty());
	REQUIRE_FALSE(city_b.empty());

	const int per_pair = 40;
	int next_id = 1;
	for (const std::string& city : {city_a, city_b}) {
		for (int sector = 0; sector < 2; ++sector) {
			for (int index = 0; index < per_pair; ++index) {
				ogs::ServiceBusiness business;
				business.id = next_id++;
				business.city = city;
				business.sector = sector;
				business.owner_kind = ogs::ServiceBusiness::kOwnerTail;
				business.capacity = 2.0 + 0.125 * index + 0.5 * sector;
				business.jobs = business.capacity * 1.75;
				business.workers = business.jobs * 0.7;
				business.capital = 0.01 * index;
				business.capital_left = 3.0 + 0.2 * index;
				business.utilization = 0.7;
				business.revenue = business.capacity * 1.3;
				business.wages = business.workers * 0.4;
				business.input_cost = business.capacity * 0.05;
				business.service_cost = business.capacity * 0.02;
				business.profit = business.revenue - business.wages
					- business.input_cost - business.service_cost;
				business.loss_days = index % 3;
				business.opened_day = 2 + (index % 7);
				business.name_seed = static_cast<unsigned long long>(
					1000 + next_id);
				world.ws.service_businesses.push_back(std::move(business));
			}
		}
	}
	// Uma individual (icone/estatal) nao pode ser absorvida.
	ogs::ServiceBusiness iconic;
	iconic.id = next_id++;
	iconic.city = city_a;
	iconic.sector = 0;
	iconic.owner_kind = ogs::ServiceBusiness::kOwnerIconic;
	iconic.capacity = 9.0;
	iconic.jobs = 4.0;
	iconic.capital_left = 7.0;
	iconic.revenue = 5.0;
	iconic.workers = 2.0;
	iconic.name_seed = 999999ULL;
	world.ws.service_businesses.push_back(std::move(iconic));
	// Falida antiga: tombstone nao conta e deve sair na compactacao.
	ogs::ServiceBusiness dead;
	dead.id = next_id++;
	dead.city = city_a;
	dead.sector = 1;
	dead.bankrupt = true;
	dead.capacity = 100.0;
	dead.jobs = 100.0;
	world.ws.service_businesses.push_back(std::move(dead));

	world.core.rebuild_service_indexes();
	Totals before;
	for (const ogs::ServiceBusiness& business : world.ws.service_businesses) {
		if (!business.bankrupt) {
			add_totals(before, business);
		}
	}
	const double money_before = world.core.money_total();
	int count_before = 0;
	for (const ogs::ServiceBusiness& business : world.ws.service_businesses) {
		if (!business.bankrupt) {
			++count_before;
		}
	}
	REQUIRE(before.count == 2 * 2 * per_pair + 1);
	CHECK(count_before == before.count);

	world.core.compact_service_tail();

	CHECK(world.ws.service_aggregates.size() == 4);
	CHECK(world.ws.service_businesses.size() == 1);
	CHECK(world.ws.service_businesses[0].owner_kind
		== ogs::ServiceBusiness::kOwnerIconic);
	Totals after;
	for (const ogs::ServiceAggregate& aggregate : world.ws.service_aggregates) {
		CHECK(aggregate.count == per_pair);
		CHECK(aggregate.sector >= 0);
		const bool known_city =
			aggregate.city == city_a || aggregate.city == city_b;
		CHECK(known_city);
		add_totals(after, aggregate);
	}
	for (const ogs::ServiceBusiness& business : world.ws.service_businesses) {
		add_totals(after, business);
	}
	int count_after = 0;
	for (const ogs::ServiceBusiness& business : world.ws.service_businesses) {
		++count_after;
	}
	check_same(before, after);
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(count_after == 1);
	// A contagem publicada e' Sigma aggregate.count + individuais ativos.
	CHECK(world.ws.cities[0].service_business_count
		== 2 * per_pair + 1);
	CHECK(world.ws.cities[1].service_business_count == 2 * per_pair);
	// Utilizacao do representante e' a fracao comum do seed.
	for (const ogs::ServiceAggregate& aggregate : world.ws.service_aggregates) {
		CHECK(aggregate.utilization == Approx(0.7).epsilon(1e-9));
	}
}

TEST_CASE("D-MEM: flag da cauda e' OFF por padrao e setter so guarda") {
	ogs::test::PocketWorld world;
	CHECK_FALSE(world.ws.service_tail_aggregate);
	world.core.set_service_tail_aggregate(true);
	CHECK(world.ws.service_tail_aggregate);
	world.core.set_service_tail_aggregate(false);
	CHECK_FALSE(world.ws.service_tail_aggregate);
	// OFF nao inventa agregado nenhum no mundo existente.
	CHECK(world.ws.service_aggregates.empty());
}
