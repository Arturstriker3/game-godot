// FASE 2 MT (docs/economy/parallel_sim.md sec 10.4): determinismo do
// THINK/ACT de trade_services_external em 1 e 4 threads.
//
// O mesmo mundo de bolso (4 setores exportaveis, vendedor AAA e compradores de
// varias nacoes com caixa compartilhado entre setores, mais uma cidade da
// mesma nacao para exercitar a exclusao domestica) roda `phase_services` +
// `phase_services_external` em 1 e 4 threads. O THINK paralelo por setor tem
// de produzir as mesmas listas de ofertas elegiveis e o ACT serial tem de
// fechar o MESMO save/status (digest FNV do mundo serializado), os mesmos
// fluxos r3 e as mesmas exportacoes publicadas.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr int kSectors = ogs::kMaxServiceSectors;
constexpr int kExportableSectors = 4;

void seed_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(true);
}

// Catalogo minimo com 4 setores exportaveis e preco/participacao fracionarios
// (o floor do pagamento deixa poeira na oferta, exercitando a poda do ACT).
void load_services(ogs::test::PocketWorld& world) {
	static const double kPrices[kExportableSectors] = {
		73.17, 99.99, 41.37, 120.03
	};
	static const double kShares[kExportableSectors] = {
		0.1370034, 0.0912345, 0.2111111, 0.0737777
	};
	world.ws.service_sectors.assign(kSectors, ogs::ServiceSector{});
	for (int sector = 0; sector < kSectors; ++sector) {
		ogs::ServiceSector& definition =
			world.ws.service_sectors[static_cast<std::size_t>(sector)];
		definition.id = "s" + std::to_string(sector);
		definition.name_pt = definition.id;
		definition.name_en = definition.id;
		definition.name_es = definition.id;
		definition.price = sector < kExportableSectors
			? kPrices[sector] : 1.0;
		definition.min_capacity = 1000.0;
		definition.capital_per_unit = 1.0;
		definition.jobs_per_unit = 1.0;
		if (sector < kExportableSectors) {
			definition.id = "export_" + std::to_string(sector);
			definition.exportable = true;
			definition.export_share = kShares[sector];
			definition.pop_share[0] = 1.0;
			definition.pop_share[1] = 1.0;
			definition.pop_share[2] = 1.0;
		}
	}
	world.ws.services_loaded = true;
	for (ogs::City& city : world.ws.cities) {
		for (int sector = 0; sector < kExportableSectors; ++sector) {
			city.service_markets[sector].price =
				world.ws.service_sectors[static_cast<std::size_t>(sector)].price;
			city.service_markets[sector].base_price =
				city.service_markets[sector].price;
		}
		city.power_service_factor = 1.0;
		city.external_income_index = 1.0;
	}
	world.core.rebuild_service_indexes();
}

void add_service_business(ogs::test::PocketWorld& world,
		const std::string& city, int sector, double capacity) {
	ogs::ServiceBusiness business;
	business.id = static_cast<int>(world.ws.service_businesses.size()) + 1;
	business.sector = sector;
	business.city = city;
	business.capacity = capacity;
	business.jobs = capacity;
	business.workers = capacity;
	business.capital = capacity;
	business.capital_left = capacity;
	business.utilization = 1.0;
	world.ws.service_businesses.push_back(business);
	world.core.rebuild_service_indexes();
}

// Cidade compradora de OUTRA nacao: tem caixa de servico compartilhado entre
// os setores e demanda insatisfeita grande o bastante para varrer a escada.
void add_foreign_buyer(ogs::test::PocketWorld& world, const std::string& id,
		const std::string& nation, double service_cash,
		double service_spend) {
	ogs::City foreign;
	foreign.id = id;
	foreign.name = id;
	foreign.nation = nation;
	foreign.home_nation = nation;
	foreign.landmass = "L2";
	foreign.center = {4000.0, 4000.0};
	foreign.population = 500000.0;
	foreign.simulation_population = 500000.0;
	foreign.pop.population = 500000.0;
	for (int product = 0; product < world.ws.products; ++product) {
		foreign.markets[product].price = world.ws.base_prices[product];
	}
	for (int sector = 0; sector < kExportableSectors; ++sector) {
		foreign.service_markets[sector].price =
			world.ws.service_sectors[static_cast<std::size_t>(sector)].price;
		foreign.service_markets[sector].base_price =
			foreign.service_markets[sector].price;
	}
	foreign.power_service_factor = 1.0;
	foreign.external_income_index = 1.0;
	foreign.firm_cash = ogs::port_to_money(0.0);
	foreign.service_cash = ogs::port_to_money(service_cash);
	foreign.pop.savings = ogs::port_to_money(0.0);
	world.ws.cities.push_back(std::move(foreign));
	world.core.rebuild_indexes(true);
	world.core.seed_strata(world.ws.cities.back(), nullptr);
	world.ws.cities.back().pop.service_spend = ogs::port_to_money(service_spend);
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		world.ws.cities.back().pop.class_population[level] =
			500000.0 / double(ogs::kEducationLevels);
	}
	world.core.rebuild_service_indexes();
}

void build_world(ogs::test::PocketWorld& world) {
	seed_cash(world, 1000000.0);
	load_services(world);
	for (int sector = 0; sector < kExportableSectors; ++sector) {
		add_service_business(world, "AGRA", sector, 1000.0);
	}
	// PORTUS (AAA) tambem compra servicos, mas e' domestica: nao pode casar
	// com a oferta de AGRA (mesma nacao).
	world.ws.cities[0].pop.service_spend = ogs::port_to_money(0.0);
	world.ws.cities[1].pop.service_spend = ogs::port_to_money(50000.0);
	add_foreign_buyer(world, "BBB_CITY", "BBB", 2500.0, 1000000.0);
	add_foreign_buyer(world, "CCC_CITY", "CCC", 7000.0, 1000000.0);
	add_foreign_buyer(world, "DDD_CITY", "DDD", 15000.0, 1000000.0);
	world.ws.external_rework.world_trade = true;
	world.ws.external_rework.services_grant = true;
	world.ws.r3.enabled = true;
}

struct Result {
	std::uint64_t digest = 0;
	std::vector<double> exports;
	double real_value = 0.0;
	double real_qty = 0.0;
	double unserved = 0.0;
	double import_paid = 0.0;
	std::vector<double> service_sub;
};

Result run_world(int threads) {
	ogs::test::PocketWorld world;
	build_world(world);
	world.core.set_sim_threads(threads);
	world.core.phase_services();
	world.core.phase_services_external();
	Result out;
	out.digest = ogs::test::digest(world.ws, world.core);
	for (const ogs::City& city : world.ws.cities) {
		for (int sector = 0; sector < kExportableSectors; ++sector) {
			out.exports.push_back(city.service_markets[sector].exports);
		}
		out.service_sub.push_back(ogs::port_to_double(city.service_sub));
	}
	for (const auto& entry : world.ws.r3.service_real_value) {
		out.real_value += entry.second;
	}
	for (const auto& entry : world.ws.r3.service_real_qty) {
		out.real_qty += entry.second;
	}
	for (const auto& entry : world.ws.r3.service_unserved) {
		out.unserved += entry.second;
	}
	for (const auto& entry : world.ws.r3.day_flow) {
		if (entry.first == "services_import_paid") {
			out.import_paid += entry.second;
		}
	}
	return out;
}

} // namespace

TEST_CASE("FASE 2 MT: services_external THINK/ACT deterministico em 1 e 4 threads") {
	const Result one = run_world(1);
	const Result four = run_world(4);
	// O cenario casa de verdade: houve exportacao, servico real e sobra.
	CHECK(one.real_value > 0.0);
	CHECK(one.real_qty > 0.0);
	CHECK(one.unserved > 0.0);
	CHECK(one.import_paid > 0.0);
	double exported = 0.0;
	for (double value : one.exports) {
		exported += value;
	}
	CHECK(exported > 0.0);
	// Matching/ACT identicos: mesmo save, mesmas exportacoes, mesmos fluxos
	// r3 e mesmos caixas de servico.
	CHECK(one.digest == four.digest);
	CHECK(one.exports == four.exports);
	CHECK(one.service_sub == four.service_sub);
	CHECK(one.real_value == four.real_value);
	CHECK(one.real_qty == four.real_qty);
	CHECK(one.unserved == four.unserved);
	CHECK(one.import_paid == four.import_paid);
}
