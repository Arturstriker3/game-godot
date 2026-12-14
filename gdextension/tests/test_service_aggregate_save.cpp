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

// Copia o objeto de save sem as chaves dadas (monta o formato v9, que nao
// tinha o bloco de servicos).
ogs::save::Value without_keys(const ogs::save::Value& source,
		std::initializer_list<const char*> keys) {
	ogs::save::Value out = ogs::save::Value::make_object();
	for (const auto& entry : source.entries()) {
		bool skip = false;
		for (const char* key : keys) {
			if (entry.first == key) {
				skip = true;
				break;
			}
		}
		if (!skip) {
			out[entry.first] = entry.second;
		}
	}
	return out;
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
	CHECK(static_cast<int>(field(saved, "version")) == ogs::kSaveVersion);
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

TEST_CASE("D-MEM save: bloco vazio NAO re-semeia servicos") {
	// QA §61.1: no mundo default todos os negocios fecham e o save do dia 30
	// sai com `service_businesses`/`service_aggregates` vazios. A presenca da
	// chave (escrita sempre desde o v10) tem de bastar para o load NAO chamar
	// `seed_services()` — antes ele re-semeava 12 negocios por cidade.
	ogs::test::PocketWorld source;
	REQUIRE(source.ws.cities.size() == 2);
	source.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	source.ws.services_loaded = true;
	source.core.set_service_tail_aggregate(true);
	source.core.rebuild_service_indexes();
	source.ws.service_bankruptcies = 7;
	for (ogs::City& city : source.ws.cities) {
		city.service_business_count = 0;
	}
	REQUIRE(source.ws.service_businesses.empty());
	REQUIRE(source.ws.service_aggregates.empty());

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(saved.has("service_businesses"));
	CHECK(field(saved, "service_businesses").size() == 0);
	REQUIRE(saved.has("service_aggregates"));
	CHECK(field(saved, "service_aggregates").size() == 0);

	ogs::test::PocketWorld target;
	target.ws.services_loaded = true;
	target.ws.service_tail_aggregate = true;
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.service_businesses.empty());
	CHECK(target.ws.service_aggregates.empty());
	// `seed_services()` zeraria o contador; ele tem de sobreviver.
	CHECK(target.ws.service_bankruptcies == 7);
	for (const ogs::City& city : target.ws.cities) {
		CHECK(city.service_business_count == 0);
	}
}

TEST_CASE("D-MEM save: save v9 sem o bloco continua semeando servicos") {
	// Compatibilidade: save sem `service_businesses`/`service_aggregates` e o
	// caminho antigo (v9 e anteriores), que ainda precisa do seed no load.
	ogs::test::PocketWorld source;
	REQUIRE(source.ws.cities.size() == 2);
	source.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	source.ws.services_loaded = true;
	source.core.rebuild_service_indexes();
	source.ws.service_bankruptcies = 7;
	const ogs::save::Value saved = ogs::save::to_value(source.ws, source.core);
	const ogs::save::Value legacy = without_keys(saved, {
		"service_businesses", "service_aggregates",
		"service_aggregate_layout"});
	CHECK_FALSE(legacy.has("service_businesses"));
	CHECK_FALSE(legacy.has("service_aggregates"));

	ogs::test::PocketWorld target;
	target.ws.services_loaded = true;
	ogs::save::from_value(target.ws, target.core, legacy);
	// O seed reinicia o contador; sem ele, o valor salvo (7) ficaria.
	CHECK(target.ws.service_bankruptcies == 0);
	CHECK(target.ws.service_aggregates.empty());
}
