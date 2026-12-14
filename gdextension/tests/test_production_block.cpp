// FASE Blocos / F5.3 - casos do bloco B3 (Producao) sobre a fixture prod_1c
// (1 nacao, 1 cidade, 4 bens, 1 fazenda, 1 mina com jazida e 1 fabrica).
//
// O teste exercita somente as portas PUBLICAS do nucleo: a rampa D-125
// (`phase_efficiency`), a fase diaria (`phase_production`), a exportacao do
// bruto (`phase_raw`), o criterio de eficiencia (`eff::classify`/`eff::step`)
// e o fechamento mensal industrial que paga a manutencao do ativo
// (`industry_investment_monthly`). Nenhum numero aqui e' dado de simulacao: a
// fixture e' sintetica e existe so' para cada regra ser observavel em
// milissegundos. Os pontos que usam andaime no proprio TEST_CASE (mina
// hibernada para zerar o insumo, flags do investimento endogeno ligadas para
// o fechamento mensal) estao comentados no lugar. Ver
// docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

#include "sim/efficiency.h"
#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

using ogs::test::LeafChange;
using ogs::test::LeafMap;

bool allowed_by(const std::vector<std::string>& patterns,
		const std::string& path) {
	for (const std::string& pattern : patterns) {
		if (ogs::test::path_matches(pattern, path)) {
			return true;
		}
	}
	return false;
}

// Soma o estoque fisico dos bens da fixture (todos os mercados da cidade).
double stock_total(const ogs::City& city, int products) {
	double total = 0.0;
	for (int product = 0; product < products; ++product) {
		total += city.markets[product].stock;
	}
	return total;
}

} // namespace

TEST_CASE("producao: fixture prod_1c carrega fazenda, fabrica e mina") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int wheat = world.product("wheat");
	const int ore = world.product("ore");
	const int steel = world.product("steel");
	const int coal = world.product("coal");

	CHECK(world.ws.products == 4);
	REQUIRE(world.ws.cities.size() == 1);
	REQUIRE(world.ws.buildings.size() == 3);
	REQUIRE(wheat >= 0);
	REQUIRE(ore >= 0);
	REQUIRE(steel >= 0);
	REQUIRE(coal >= 0);

	ogs::City& city = world.city("PROD");
	ogs::Building* farm = world.building("PROD_FARM");
	ogs::Building* mine = world.building("PROD_MINE");
	ogs::Building* mill = world.building("PROD_MILL");
	REQUIRE(farm != nullptr);
	REQUIRE(mine != nullptr);
	REQUIRE(mill != nullptr);

	// A classificacao D-125 e' a mesma do jogo: depósito rastreado faz a mina;
	// receita faz a fabrica; primario sem jazida e' lavoura.
	CHECK(ogs::eff::classify(world.ws, city, *farm)
		== ogs::EfficiencyClass::kFarm);
	CHECK(ogs::eff::classify(world.ws, city, *mine)
		== ogs::EfficiencyClass::kMine);
	CHECK(ogs::eff::classify(world.ws, city, *mill)
		== ogs::EfficiencyClass::kFactory);

	// Estado declarado pela fixture (andaime: rampa baixa e jornada cheia).
	CHECK(farm->production_efficiency == Approx(0.20));
	CHECK(mine->production_efficiency == Approx(0.25));
	CHECK(mill->production_efficiency == Approx(1.0));
	CHECK(farm->workers == Approx(farm->jobs));
	CHECK(mine->workers == Approx(mine->jobs));
	CHECK(mill->workers == Approx(mill->jobs));

	// Jazida declarada e estágio aberto pela mesma regra do jogo.
	const ogs::Deposit& deposit = city.deposits[ore];
	CHECK(deposit.tracked);
	CHECK(deposit.initial_kt == Approx(400.0));
	CHECK(deposit.remaining_kt == Approx(400.0));
	CHECK(deposit.quality == Approx(1.0));
	REQUIRE(mine->stage_reserve_kt > 0.0);
	CHECK(mine->stage_mined_kt == Approx(60.0));

	// Teto externo e cesta alimentar por NOME do bem.
	CHECK(city.external_demand[coal] == Approx(60.0));
	CHECK(city.suitability[wheat] == Approx(1.0));
	REQUIRE(world.ws.food_products.size() == 1);
	CHECK(world.ws.food_products[0] == wheat);

	// A fabrica abre com sinal de venda (sold_prev), sem depender de um dia
	// de comercio antes.
	CHECK(city.markets[steel].sold_prev == Approx(100.0));
	CHECK(city.markets[ore].stock == Approx(1000.0));
}

TEST_CASE("producao: rampa D-125 acelera a eficiencia e a producao dia a dia") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int wheat = world.product("wheat");
	ogs::City& city = world.city("PROD");
	ogs::Building& farm = *world.building("PROD_FARM");

	// Sem equipamento (fixture), o teto da maturacao e' o declarado.
	const ogs::EfficiencyClass cls =
		ogs::eff::classify(world.ws, city, farm);
	const double start = farm.production_efficiency;
	const double cap = world.ws.efficiency.equipment_cap_without;
	REQUIRE(start == Approx(0.20));
	REQUIRE(start < cap);

	// Um passo de eficiencia e' o `eff::step` da curva da classe: o teste nao
	// repete constante nenhuma.
	const double step = ogs::eff::step(world.ws, farm, cls, false);
	REQUIRE(step > 0.0);
	world.core.phase_efficiency();
	CHECK(farm.production_efficiency == Approx(start + step));
	CHECK(farm.efficiency_days >= 1);

	double previous = 0.0;
	for (int day = 0; day < 4; ++day) {
		const double before = world.ws.produced_today[wheat];
		world.core.phase_production();
		const double output = world.ws.produced_today[wheat] - before;
		// A lavoura primaria sem venda produz ate a capacidade efetiva;
		// a eficiencia corrente multiplica o teto.
		CHECK(output == Approx(farm.capacity
			* farm.production_efficiency));
		if (day > 0) {
			CHECK(output > previous);
		}
		previous = output;
		world.core.phase_efficiency();
	}

	CHECK(farm.production_efficiency > start);
	CHECK(farm.production_efficiency <= cap + 1e-12);
	CHECK(farm.efficiency_days >= 5);
}

TEST_CASE("producao: insumo disponivel produz e consome o estoque na receita") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int ore = world.product("ore");
	const int steel = world.product("steel");
	const int coal = world.product("coal");
	ogs::City& city = world.city("PROD");
	ogs::Building& mill = *world.building("PROD_MILL");

	const double ore_price = city.markets[ore].price;
	const double ore_before = city.markets[ore].stock;
	const double firm_before = ogs::port_to_double(city.firm_cash);
	const double money_before = world.core.money_total();
	const double stock_before = stock_total(city, world.ws.products);

	world.core.phase_production();

	const double output = world.ws.produced_today[steel];
	REQUIRE(output > 0.0);
	// Capacidade x eficiencia (a fabrica esta' madura na fixture).
	CHECK(output == Approx(mill.capacity * mill.production_efficiency));
	// Receita 1:1: a tonelada de ore consumida vira tonelada de steel. A mina
	// repoe um pouco de ore no mesmo dia, antes da fabrica.
	const double mine_output = world.ws.produced_today[ore];
	CHECK(city.markets[ore].stock
		== Approx(ore_before + mine_output - output));
	CHECK(city.markets[steel].stock == Approx(output));
	CHECK(ogs::port_to_double(mill.input_value)
		== Approx(output * ore_price));
	CHECK(ogs::port_to_double(city.revenue_by_product[ore])
		== Approx(output * ore_price));

	// Conservacao de massa: a fase industrial 1:1 nao cria nem perde tonelada;
	// o delta do estoque total e' exatamente a extracao primaria do dia.
	const double primary = world.ws.produced_today[world.product("wheat")]
		+ world.ws.produced_today[ore];
	CHECK(stock_total(city, world.ws.products) - stock_before
		== Approx(primary));
	CHECK(city.markets[coal].stock == Approx(30.0));

	// A producao publica receita, nao move dinheiro.
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_before));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("producao: sem insumo a planta para e publica a demanda") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int ore = world.product("ore");
	const int steel = world.product("steel");
	ogs::City& city = world.city("PROD");
	ogs::Building& mill = *world.building("PROD_MILL");
	ogs::Building& mine = *world.building("PROD_MINE");

	// Andaime do caso: a fixture tem a mina produzindo ore todos os dias, o
	// que reporia o estoque antes da fabrica. Hibernar a mina deixa o insumo
	// realmente zerado (estado de jogo, sem mexer em regra).
	mine.mothballed = true;
	city.markets[ore].stock = 0.0;
	const double firm_before = ogs::port_to_double(city.firm_cash);
	const double money_before = world.core.money_total();

	world.core.phase_production();

	CHECK(world.ws.produced_today[steel] == Approx(0.0));
	CHECK(city.markets[steel].stock == Approx(0.0));
	CHECK(city.markets[ore].stock == Approx(0.0));
	CHECK(mill.input_value == ogs::Money{});
	// A demanda do insumo e' publicada mesmo sem estoque (sinal, nao venda).
	CHECK(city.markets[ore].desired > 0.0);
	CHECK(city.markets[ore].effective > 0.0);
	CHECK(city.markets[ore].sold == Approx(0.0));
	// Nada movido em caixa: sem insumo nao ha compra.
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_before));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("producao: sem caixa a manutencao nao e' paga (ativo e vagas caem)") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int steel = world.product("steel");
	ogs::City& city = world.city("PROD");
	ogs::Building& mill = *world.building("PROD_MILL");

	REQUIRE(ogs::port_to_double(city.firm_cash) == Approx(0.0));
	const double capacity_before = mill.capacity;
	const double jobs_before = mill.jobs;
	REQUIRE(capacity_before > 0.0);
	REQUIRE(jobs_before > 0.0);

	world.core.phase_production();
	const double output_before = world.ws.produced_today[steel];
	REQUIRE(output_before > 0.0);

	// Andaime: liga o investimento endogeno industrial pelas portas publicas
	// (o fechamento mensal nao roda com a flag OFF). O caso e' o prédio SEM
	// caixa: a maintenance do mes nao pode ser paga.
	world.core.set_investment_endogenous(true);
	world.core.set_investment_industry(true);
	const double money_before = world.core.money_total();
	REQUIRE(mill.loss_days == 0);
	world.core.industry_investment_monthly(city);

	// Sem caixa: a manutencao nao saiu, `loss_days` sobe e o ativo decai 2x
	// (a mesma curva da depreciacao, sem manutencao paga).
	CHECK(mill.loss_days == 1);
	CHECK(mill.capacity < capacity_before);
	CHECK(ogs::port_to_double(mill.capital_stock)
		< capacity_before * mill.capital_per_capacity);
	CHECK(mill.jobs < jobs_before);
	CHECK(mill.workers == Approx(mill.jobs));
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(0.0));
	CHECK(world.core.money_total() == Approx(money_before));

	// O dia seguinte produz menos porque o teto caiu com o ativo.
	const double before = world.ws.produced_today[steel];
	world.core.phase_production();
	const double output_after = world.ws.produced_today[steel] - before;
	CHECK(output_after < output_before);
	CHECK(output_after == Approx(mill.capacity
		* mill.production_efficiency));
}

TEST_CASE("producao: a mina extrai do estagio e debita a jazida") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int ore = world.product("ore");
	ogs::City& city = world.city("PROD");
	ogs::Building& mine = *world.building("PROD_MINE");
	ogs::Deposit& deposit = city.deposits[ore];

	const double remaining_before = deposit.remaining_kt;
	const double extracted_before = deposit.extracted_kt;
	const double stage_before = mine.stage_mined_kt;
	const double factor = ogs::SimCore::mine_stage_factor(city, mine);
	REQUIRE(factor > 0.0);
	REQUIRE(factor < 1.0);

	world.core.phase_production();

	const double output = world.ws.produced_today[ore];
	REQUIRE(output > 0.0);
	CHECK(output == Approx(mine.capacity * mine.production_efficiency
		* factor));
	// D-086: cada tonelada debita o saldo contabil da jazida E o estagio.
	const double extracted_kt = output / ogs::kTonsPerKiloton;
	CHECK(deposit.remaining_kt == Approx(remaining_before - extracted_kt));
	CHECK(deposit.extracted_kt == Approx(extracted_before + extracted_kt));
	CHECK(mine.stage_mined_kt == Approx(stage_before + extracted_kt));
	// O estagio nao e' a reserva: `stage_reserve_kt` fica fixo.
	CHECK(mine.stage_reserve_kt > mine.stage_mined_kt);
}

TEST_CASE("producao: phase_raw exporta o bruto e conserva massa e dinheiro") {
	ogs::test::BlockWorld world("prod_1c.json");
	const int wheat = world.product("wheat");
	const int ore = world.product("ore");
	const int coal = world.product("coal");
	ogs::City& city = world.city("PROD");

	const double price = city.markets[coal].price;
	const double stock_before = city.markets[coal].stock;
	const double foreign_before = ogs::port_to_double(world.ws.foreign_cash);
	const double money_before = world.core.money_total();
	const double ore_before = city.markets[ore].stock;
	REQUIRE(stock_before > 0.0);

	world.core.phase_raw();

	// So' o carvao (bruto que nao e' insumo de nenhuma planta ativa) sai: o
	// trigo e' cesta alimentar e o ore e' insumo da fabrica.
	const double sold = std::min(stock_before,
		city.external_demand[coal]);
	REQUIRE(sold > 0.0);
	const double revenue = sold * price;
	CHECK(city.markets[coal].stock == Approx(stock_before - sold));
	CHECK(city.markets[coal].sold == Approx(sold));
	CHECK(city.exported[coal] == Approx(sold));
	CHECK(ogs::port_to_double(city.export_value[coal]) == Approx(revenue));
	CHECK(ogs::port_to_double(city.revenue_by_product[coal])
		== Approx(revenue));
	CHECK(world.ws.consumed_total[coal] == Approx(sold));
	CHECK(city.markets[wheat].stock == Approx(0.0));
	CHECK(city.exported[wheat] == Approx(0.0));
	CHECK(city.markets[ore].stock == Approx(ore_before));
	CHECK(city.exported[ore] == Approx(0.0));

	// O resto do mundo paga: caixa da firma sobe, `foreign_cash` cai o mesmo
	// valor e o dinheiro do mundo nao muda (soma zero).
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(revenue));
	CHECK(ogs::port_to_double(world.ws.foreign_cash) == Approx(foreign_before - revenue));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("contrato: production.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("production"), contract, error), error);
	CHECK(contract.block == "production");
	CHECK(contract.fixture == "prod_1c.json");
	REQUIRE(contract.phases.size() == 2);
	CHECK(contract.phases[0] == "phase_production");
	CHECK(contract.phases[1] == "phase_raw");
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: prod_1c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("production"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.buildings.size() == 3);
	// B3 nao depende do preco de abertura: sem `prologue`, o retrato e' o dia
	// declarado na fixture (0), como num save em curso. A fixture declara
	// `sold_prev` para a fabrica e 60 kt ja' extraidos no estagio da mina.
	const LeafMap before =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	for (const std::string& phase : contract.phases) {
		REQUIRE_MESSAGE(
			ogs::test::run_block_phase(world.core, phase, error), error);
	}
	const LeafMap after =
		ogs::test::flatten_leaves(ogs::save::to_value(world.ws, world.core));

	const std::vector<LeafChange> changes =
		ogs::test::diff_leaves(before, after);
	CHECK_FALSE(changes.empty());

	std::string outside;
	for (const LeafChange& change : changes) {
		if (!allowed_by(contract.allow, change.path)) {
			outside += "\n  " + change.path;
		}
	}
	CHECK_MESSAGE(outside.empty(),
		"escritas fora do contrato congelado:" << outside);

	// Entrada congelada sem efeito e' aviso, nunca erro (caso degenerado).
	std::string stale;
	for (const std::string& pattern : contract.allow) {
		bool used = false;
		for (const LeafChange& change : changes) {
			if (ogs::test::path_matches(pattern, change.path)) {
				used = true;
				break;
			}
		}
		if (!used) {
			stale += "\n  " + pattern;
		}
	}
	WARN_MESSAGE(stale.empty(),
		"entradas congeladas sem efeito neste caso:" << stale);
}
