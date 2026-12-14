// ESCALA §17 — G4 (comprador familia / producao contra demanda corrente) e
// G5 (split COICOP do `B_n`).
//
// O que estes casos provam:
//   a) o split do dado versionado soma 1 por nacao (e a normalizacao rejeita
//      lixo em vez de inventar share);
//   b) a regra de producao so' acelera com sinal FINANCIADO (> sold_prev) e
//      nao inventa alvo sem demanda;
//   c) a compra do bem final baixa estoque e credita a firma exatamente o que
//      a familia paga — dinheiro total constante quando o chamador debita a
//      familia (o fluxo fechado do §17.3.3);
//   d) o alvo e' limitado por estoque e orcamento (shortfall nao vira compra);
//   e) o catalogo das 16 categorias finais e' o do seed (insumo nao entra).
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/goods_demand.h"
#include "sim/goods_seed.h"
#include "sim/save_value.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

constexpr int kCityIndex = 0;

ogs::CityAccumScratch make_scratch(const ogs::WorldState& ws) {
	ogs::CityAccumScratch scratch;
	const std::size_t count = static_cast<std::size_t>(ws.products);
	scratch.consumed_total.assign(count, 0.0);
	scratch.consumed_today.assign(count, 0.0);
	scratch.n_products = count;
	return scratch;
}

}  // namespace

TEST_CASE("G5 goods: split do dado versionado soma 1 por nacao") {
	const std::string path = std::string(OPENGS_SOURCE_DIR)
		+ "/../data/definitions/economy/goods_consumption_shares.json";
	ogs::save::Value root;
	std::string error;
	REQUIRE(ogs::save::parse_json_file(path, root, error));
	const ogs::save::Value& nations = root.get("nations",
		ogs::save::Value());
	REQUIRE(nations.get_type() == ogs::save::Value::DICTIONARY);
	int seen = 0;
	for (const auto& nation : nations.entries()) {
		const ogs::save::Value& shares = nation.second.get("shares",
			ogs::save::Value());
		REQUIRE(shares.get_type() == ogs::save::Value::DICTIONARY);
		double sum = 0.0;
		for (const auto& share : shares.entries()) {
			const double value = double(share.second);
			CHECK(value >= 0.0);
			CHECK(value <= 1.0);
			sum += value;
		}
		CHECK(sum == Approx(1.0).epsilon(1e-6));
		++seen;
	}
	CHECK(seen >= 170);
}

TEST_CASE("G5 goods: normalizacao rejeita lixo e soma 1") {
	double shares[4] = {1.0, 1.0, 2.0, 0.0};
	REQUIRE(ogs::goods_demand::normalize_shares(shares, 4));
	CHECK(shares[0] == Approx(0.25));
	CHECK(shares[1] == Approx(0.25));
	CHECK(shares[2] == Approx(0.50));
	double zero[2] = {0.0, 0.0};
	CHECK_FALSE(ogs::goods_demand::normalize_shares(zero, 2));
	double bad[2] = {1.0, -0.5};
	CHECK_FALSE(ogs::goods_demand::normalize_shares(bad, 2));
	double nan[2] = {1.0, std::nan("")};
	CHECK_FALSE(ogs::goods_demand::normalize_shares(nan, 2));
	CHECK_FALSE(ogs::goods_demand::normalize_shares(nullptr, 0));
}

TEST_CASE("G4 goods: alvo de producao so' acelera com demanda financiada") {
	// Sem sinal > sold_prev: caminho legado (-1).
	CHECK(ogs::goods_demand::target_with_demand(0.0, 0.0, 0.0,
		3.0, 0.5) < 0.0);
	CHECK(ogs::goods_demand::target_with_demand(10.0, 10.0, 0.0,
		3.0, 0.5) < 0.0);
	CHECK(ogs::goods_demand::target_with_demand(10.0, -5.0, 0.0,
		3.0, 0.5) < 0.0);
	// Demanda > vendas: repoe o estoque-alvo de 3 dias a 50%.
	const double target = ogs::goods_demand::target_with_demand(0.0, 100.0,
		0.0, 3.0, 0.5);
	CHECK(target == Approx(250.0));  // 100 + (300 - 0) * 0,5
	// Estoque ja' cobre o alvo: nao produz (0), nunca negativo.
	const double covered = ogs::goods_demand::target_with_demand(0.0, 100.0,
		1000.0, 3.0, 0.5);
	CHECK(covered == Approx(0.0));
}

TEST_CASE("G4 goods: compra do bem final conserva o dinheiro do mundo") {
	ogs::test::PocketWorld world;
	const int gasoline = world.product("gasoline");
	REQUIRE(gasoline >= 0);
	ogs::City& city = world.ws.cities[kCityIndex];
	city.markets[gasoline].stock = 100.0;
	city.markets[gasoline].price = 10.0;
	city.pop.savings = ogs::port_to_money(1000.0);
	const double money_before = world.core.money_total();
	ogs::CityAccumScratch scratch = make_scratch(world.ws);

	// Alvo 200 XGS (20 t), orcamento 80 XGS (8 t): compra 8 t a 10.
	const double paid = world.core.consume_goods_value(city, gasoline,
		200.0, 80.0, scratch, kCityIndex);
	REQUIRE(paid == Approx(80.0));
	CHECK(city.markets[gasoline].stock == Approx(92.0));
	CHECK(city.markets[gasoline].sold == Approx(8.0));
	CHECK(city.markets[gasoline].demand == Approx(8.0));
	CHECK(city.markets[gasoline].desired == Approx(20.0));
	CHECK(city.markets[gasoline].effective == Approx(8.0));
	CHECK(city.markets[gasoline].latent == Approx(12.0));
	CHECK(ogs::port_to_double(city.revenue_by_product[
		static_cast<std::size_t>(gasoline)]) == Approx(80.0));

	// O chamador debita a familia; a firma ja' recebeu. Total constante.
	city.pop.savings -= ogs::port_to_money(paid);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));
}

TEST_CASE("G4 goods: estoque/orcamento limitam a compra sem inventar caixa") {
	ogs::test::PocketWorld world;
	const int clothes = world.product("meat");  // qualquer bem do fixture
	REQUIRE(clothes >= 0);
	ogs::City& city = world.ws.cities[kCityIndex];
	city.markets[clothes].stock = 3.0;
	city.markets[clothes].price = 10.0;
	city.pop.savings = ogs::port_to_money(1000.0);
	const double money_before = world.core.money_total();
	ogs::CityAccumScratch scratch = make_scratch(world.ws);

	// Alvo 1000 XGS, orcamento 1000 XGS; so' ha' 3 t.
	const double paid = world.core.consume_goods_value(city, clothes,
		1000.0, 1000.0, scratch, kCityIndex);
	CHECK(paid == Approx(30.0));
	CHECK(city.markets[clothes].stock == Approx(0.0));
	CHECK(city.markets[clothes].sold == Approx(3.0));
	CHECK(city.markets[clothes].desired == Approx(100.0));
	city.pop.savings -= ogs::port_to_money(paid);
	CHECK(world.core.money_total() == Approx(money_before).epsilon(1e-9));

	// Preco invalido: nada comprado, nada creditado.
	city.markets[clothes].price = 0.0;
	const double none = world.core.consume_goods_value(city, clothes,
		100.0, 100.0, scratch, kCityIndex);
	CHECK(none == Approx(0.0));
}

TEST_CASE("G4 goods: catalogo final e' o das 16 categorias do seed") {
	CHECK(ogs::goods_seed::is_final_goods("clothes"));
	CHECK(ogs::goods_seed::is_final_goods("medicine"));
	CHECK(ogs::goods_seed::is_final_goods("car"));
	CHECK_FALSE(ogs::goods_seed::is_final_goods("fabric"));
	CHECK_FALSE(ogs::goods_seed::is_final_goods("steel_sheet"));
	CHECK(ogs::goods_seed::goods_level("clothes") == 0);
	CHECK(ogs::goods_seed::goods_level("car") == 1);
}
