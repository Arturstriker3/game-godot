// D-MEM-04 (ESCALA §12.6) — save v47: `service_aggregates` + individuais e a
// compactacao ONE-TIME de save antigo por firma quando a flag esta ON.
//
// 1) roundtrip do mundo ja' agregado: o bloco e o marcador voltam iguais e o
//    dinheiro nao muda;
// 2) save antigo (sem bloco) + flag ON: o loader compacta uma vez, declara
//    quantas firmas da cauda foram agregadas e preserva todas as somas;
// 3) OFF: o save continua sem bloco novo (compat).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"

#include <string>

using doctest::Approx;

namespace {

const ogs::save::Value kEmpty;

// `save::Value::get` exige fallback; a fixture usa o mesmo helper.
const ogs::save::Value& field(const ogs::save::Value& value, const char* key) {
	return value.get(key, kEmpty);
}

void add_tail(ogs::test::PocketWorld& world, const std::string& city,
		int sector, int count, double capacity, double jobs,
		double capital_left) {
	for (int index = 0; index < count; ++index) {
		ogs::ServiceBusiness business;
		business.id = static_cast<int>(world.ws.service_businesses.size()) + 1;
		business.city = city;
		business.sector = sector;
		business.owner_kind = ogs::ServiceBusiness::kOwnerTail;
		business.capacity = capacity;
		business.jobs = jobs;
		business.workers = jobs;
		business.capital_left = capital_left;
		business.opened_day = 0;
		business.name_seed = 1000ULL + business.id;
		world.ws.service_businesses.push_back(std::move(business));
	}
}

void add_iconic(ogs::test::PocketWorld& world, const std::string& city,
		int sector, const std::string& group_id) {
	ogs::ServiceBusiness business;
	business.id = static_cast<int>(world.ws.service_businesses.size()) + 1;
	business.city = city;
	business.sector = sector;
	business.owner_kind = ogs::ServiceBusiness::kOwnerIconic;
	business.group_id = group_id;
	business.capacity = 9.0;
	business.jobs = 18.0;
	business.workers = 18.0;
	business.capital_left = 7.0;
	business.name_seed = 9000ULL + business.id;
	world.ws.service_businesses.push_back(std::move(business));
}

}  // namespace

TEST_CASE("D-MEM save v47: roundtrip do agregado preserva somas e marcador") {
	ogs::test::PocketWorld source;
	REQUIRE(source.ws.cities.size() == 2);
	source.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	source.ws.services_loaded = true;
	const std::string city = source.ws.cities[0].id;
	add_tail(source, city, 0, 4, 10.0, 20.0, 25.0);
	source.core.rebuild_service_indexes();
	source.core.set_service_tail_aggregate(true);
	source.core.compact_service_tail();
	add_iconic(source, city, 1, "G1");
	source.core.rebuild_service_indexes();
	const double money = source.core.money_total();
	REQUIRE(source.ws.service_aggregates.size() == 1);
	REQUIRE(source.ws.service_businesses.size() == 1);

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	CHECK(static_cast<int>(field(saved, "version")) == 47);
	CHECK(saved.has("service_aggregates"));
	CHECK(static_cast<int>(field(saved, "service_aggregate_layout")) == 1);
	const ogs::save::Value& saved_aggregates =
		field(saved, "service_aggregates");
	REQUIRE(saved_aggregates.size() == 1);
	CHECK(static_cast<int>(field(saved_aggregates[0], "count")) == 4);
	CHECK(static_cast<int>(field(saved_aggregates[0], "loss_days")) == 0);

	ogs::test::PocketWorld target;
	// A config do alvo pode estar OFF: o bloco salvo manda (save ON carregado
	// com a flag OFF continua agregado e nao perde a cauda).
	target.ws.service_tail_aggregate = false;
	ogs::save::from_value(target.ws, target.core, saved);
	REQUIRE(target.ws.service_aggregates.size() == 1);
	CHECK(static_cast<int>(target.ws.service_aggregates[0].count) == 4);
	CHECK(target.ws.service_aggregates[0].capacity == Approx(40.0));
	CHECK(target.ws.service_aggregates[0].jobs == Approx(80.0));
	CHECK(target.ws.service_aggregates[0].capital_left == Approx(100.0));
	REQUIRE(target.ws.service_businesses.size() == 1);
	CHECK(target.ws.service_businesses[0].owner_kind
		== ogs::ServiceBusiness::kOwnerIconic);
	CHECK(target.ws.service_businesses[0].group_id == "G1");
	CHECK(target.core.money_total() == Approx(money));
	CHECK_FALSE(target.ws.service_aggregate_compacted);

	// O documento volta igual (save_sha256 do caminho ON).
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK_MESSAGE(after == before, "roundtrip do save v47 difere");
}

TEST_CASE("D-MEM save: compactacao one-time de save antigo com a flag ON") {
	ogs::test::PocketWorld source;
	REQUIRE(source.ws.cities.size() == 2);
	source.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	source.ws.services_loaded = true;
	const std::string city = source.ws.cities[0].id;
	add_tail(source, city, 0, 6, 5.0, 7.5, 11.0);
	add_iconic(source, city, 0, "G2");
	source.core.rebuild_service_indexes();
	const double money = source.core.money_total();
	const ogs::save::Value old_save =
		ogs::save::to_value(source.ws, source.core);
	CHECK_FALSE(old_save.has("service_aggregates"));

	ogs::test::PocketWorld target;
	target.ws.service_tail_aggregate = true;
	ogs::save::from_value(target.ws, target.core, old_save);
	CHECK(target.ws.service_aggregate_compacted);
	CHECK(target.ws.service_aggregate_compacted_firms == 6);
	REQUIRE(target.ws.service_aggregates.size() == 1);
	CHECK(static_cast<int>(target.ws.service_aggregates[0].count) == 6);
	CHECK(target.ws.service_aggregates[0].capacity == Approx(30.0));
	CHECK(target.ws.service_aggregates[0].jobs == Approx(45.0));
	CHECK(target.ws.service_aggregates[0].capital_left == Approx(66.0));
	// A individual continua linha e nao entra no `count` do representante.
	REQUIRE(target.ws.service_businesses.size() == 1);
	CHECK(target.ws.service_businesses[0].owner_kind
		== ogs::ServiceBusiness::kOwnerIconic);
	CHECK(target.core.money_total() == Approx(money));
	// O save seguinte ja' nasce v47 agregado.
	const ogs::save::Value compacted =
		ogs::save::to_value(target.ws, target.core);
	CHECK(compacted.has("service_aggregates"));
	CHECK(static_cast<int>(field(compacted, "service_aggregate_layout")) == 1);
}

TEST_CASE("D-MEM save: OFF continua sem bloco de agregado") {
	ogs::test::PocketWorld world;
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	world.ws.services_loaded = true;
	add_tail(world, world.ws.cities[0].id, 0, 3, 2.0, 3.0, 4.0);
	world.core.rebuild_service_indexes();
	world.core.set_service_tail_aggregate(false);
	const ogs::save::Value saved = ogs::save::to_value(world.ws, world.core);
	CHECK_FALSE(saved.has("service_aggregates"));
	CHECK_FALSE(saved.has("service_aggregate_layout"));
	// v47 e' o schema novo, mas o CONTEUDO do caminho OFF nao ganha cauda
	// agregada; as firmas continuam individuais.
	const ogs::save::Value& businesses = field(saved, "service_businesses");
	CHECK(businesses.size() == 3);
}
