// R1b - Tesouro Nacional + ORCAMENTO REGIONAL (flag
// `rework.national_treasury`).
//
// Garantias, com o fixture `pocket_world` e o MESMO caminho do save real:
//   a) configuracao invalida (Tesouro ON sem `regional_cash`) e tratada como
//      desligada e deixa o motivo em `treasury_config_error`;
//   b) o dinheiro NAO e transferido para a regiao: `start_month` grava apenas
//      limite/contadores e nao move o saldo do Tesouro;
//   c) o gasto publico debita o Tesouro na reconciliacao, ate o limite; o
//      contador nunca fica negativo e a soma gasta <= arrecadado + saldo;
//   d) a dotacao e proporcional a populacao com piso minimo por regiao;
//   e) o saldo do Tesouro e atribuido a moeda da nacao (regressao t170);
//   f) o orcamento regional nao toca os sub-saldos privados do R1a;
//   g) save/load ON preserva flag, saldos e contadores; OFF nao ganha chave.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/central_bank.h"
#include "sim/city_gov.h"
#include "sim/save_state.h"
#include "sim/sim_core.h"
#include "sim/treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>

using doctest::Approx;

namespace {

void seed_cash(ogs::test::PocketWorld& world, double firm, double service) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(service);
	}
}

// Liga as duas flags (R1b so existe com R1a) com parametros explicitos.
void enable_treasury(ogs::test::PocketWorld& world, double floor_fraction,
		double works_share = 0.0) {
	world.core.set_regional_cash(true);
	world.core.set_national_treasury(true, 1.0, floor_fraction, works_share, 0.5);
}

// Gasta do restante de servicos como os chamadores reais fazem: o gasto e
// limitado pelo contador (o excesso simplesmente nao acontece = adiado).
double spend_services(ogs::City& city, double demand) {
	const double paid = std::min(demand, std::max(0.0, ogs::port_to_double(city.government_budget)));
	city.government_budget -= ogs::port_to_money(paid);
	return paid;
}

// Camada urbana completa: o save so grava o bloco `urban` (e o
// `city_gov.cash` de obras) quando land/housing/city_gov estao dimensionados.
void resize_urban(ogs::test::PocketWorld& world) {
	const std::size_t count = world.ws.cities.size();
	world.ws.land.resize(count);
	world.ws.housing.resize(count);
	world.ws.city_gov.resize(count);
}

} // namespace

TEST_CASE("R1b: configuracao invalida (Tesouro sem caixa regional) desliga") {
	ogs::test::PocketWorld world;
	world.core.set_regional_cash(false);
	world.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
	CHECK_FALSE(world.ws.national_treasury);
	CHECK_FALSE(world.ws.treasury_config_error.empty());

	// Com o caixa regional ligado a mesma chamada vale.
	ogs::test::PocketWorld valid;
	valid.core.set_regional_cash(true);
	valid.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
	CHECK(valid.ws.national_treasury);
	CHECK(valid.ws.treasury_config_error.empty());

	// Desligar nao destroi dinheiro: o Tesouro e os contadores virtuais viram
	// dinheiro real da primeira cidade da nacao (mundo OFF).
	ogs::treasury::collect(valid.ws, "AAA", 123.0);
	const double total_before = valid.core.money_total();
	valid.core.set_national_treasury(false);
	CHECK_FALSE(valid.ws.national_treasury);
	CHECK(ogs::treasury::total_balance(valid.ws) == Approx(0.0));
	CHECK(valid.core.money_total() == Approx(total_before));
}

TEST_CASE("R1b: arrecadar conserva e o dinheiro fica no Tesouro") {
	ogs::test::PocketWorld world;
	seed_cash(world, 50000.0, 30000.0);
	enable_treasury(world, 0.5);
	const double money_before = world.core.money_total();

	// O debito do pagador ja aconteceu; aqui so a contraparte no Tesouro.
	ogs::treasury::collect(world.ws, "AAA", 900.0);
	CHECK(world.core.money_total() == Approx(money_before + 900.0));
	CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(900.0));
	CHECK(ogs::port_to_double(world.ws.cities[0].government_budget) == Approx(0.0));
	CHECK(ogs::port_to_double(world.ws.cities[1].government_budget) == Approx(0.0));

	// Abrir o mes NAO transfere: grava dotacao/contadores e o saldo fica.
	const double limit = ogs::treasury::start_month(world.ws);
	CHECK(limit == Approx(900.0));
	CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(900.0));
	CHECK(world.core.money_total() == Approx(money_before + 900.0));
	CHECK(world.ws.cities[0].regional_budget_limit_month
		+ world.ws.cities[1].regional_budget_limit_month == Approx(900.0));
}

TEST_CASE("R1b: o saldo do Tesouro e atribuido a moeda da nacao") {
	// Regressao (t170): o saldo do Tesouro entrou no `money_total`, mas a
	// alocacao por moeda (invariante da C2a) nao o conhecia e o tick era
	// revertido todo dia (smoke ON travado em 10/10). O caixa arrecadado tem
	// de ser integralmente atribuido: residual zero, nenhuma violacao.
	ogs::test::PocketWorld world;
	seed_cash(world, 50000.0, 30000.0);
	enable_treasury(world, 0.5);
	ogs::treasury::collect(world.ws, "AAA", 900.0);
	const double money = world.core.money_total();
	const ogs::central_bank::MoneyAllocation before =
		ogs::central_bank::allocate_money(world.ws, money);
	CHECK(before.residual() == Approx(0.0));
	CHECK(before.allocated_total() == Approx(money));

	// Abrir o mes (sem transferir) mantem a atribuicao fechando.
	ogs::treasury::start_month(world.ws);
	const double after_limit = world.core.money_total();
	const ogs::central_bank::MoneyAllocation allocated =
		ogs::central_bank::allocate_money(world.ws, after_limit);
	CHECK(allocated.residual() == Approx(0.0));
	CHECK(allocated.allocated_total() == Approx(after_limit));

	// Gasto publico: o Tesouro cai, o contador cai junto e a atribuicao segue
	// fechando (sem o orcamento regional no total).
	ogs::City& city = world.ws.cities[0];
	city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
	spend_services(city, 100.0);
	ogs::treasury::reconcile(world.ws);
	const double after_spend = world.core.money_total();
	const ogs::central_bank::MoneyAllocation spent =
		ogs::central_bank::allocate_money(world.ws, after_spend);
	CHECK(spent.residual() == Approx(0.0));
	CHECK(spent.allocated_total() == Approx(after_spend));
}

TEST_CASE("R1b: dotacao e proporcional a populacao com piso por regiao") {
	// Sem piso: rateio puro pela populacao (2/3 e 1/3 no fixture 1M/500k).
	{
		ogs::test::PocketWorld world;
		enable_treasury(world, 0.0);
		ogs::treasury::collect(world.ws, "AAA", 900.0);
		ogs::treasury::start_month(world.ws);
		CHECK(world.ws.cities[0].regional_budget_limit_month
			== Approx(600.0));
		CHECK(world.ws.cities[1].regional_budget_limit_month
			== Approx(300.0));
	}
	// Piso: uma regiao minuscula (1.000 de 1.001.000) recebe ao menos metade do
	// rateio igualitario (floor/n = 0,25 => ~18% da dotacao, nao 0,1%).
	{
		ogs::test::PocketWorld world;
		enable_treasury(world, 0.5);
		world.ws.cities[0].simulation_population = 1000000.0;
		world.ws.cities[1].simulation_population = 1000.0;
		ogs::treasury::collect(world.ws, "AAA", 900.0);
		ogs::treasury::start_month(world.ws);
		const double agra = world.ws.cities[0].regional_budget_limit_month;
		const double portus = world.ws.cities[1].regional_budget_limit_month;
		CHECK(agra + portus == Approx(900.0));
		CHECK(portus > 179.0);       // muito acima dos 0,9 do rateio puro
		CHECK(portus < 181.0);       // e abaixo do rateio igualitario (450)
		CHECK(portus == Approx(900.0 * 0.25 / 1.249000999).epsilon(1e-6));
	}
	// works_share: a fatia de obras vai para `CityGov::cash`; o resto para o
	// limite de servicos (a soma e a dotacao).
	{
		ogs::test::PocketWorld world;
		world.ws.city_gov.resize(world.ws.cities.size());
		enable_treasury(world, 0.0, 0.25);
		ogs::treasury::collect(world.ws, "AAA", 800.0);
		ogs::treasury::start_month(world.ws);
		const double services =
			ogs::port_to_double(world.ws.cities[0].government_budget)
			+ ogs::port_to_double(world.ws.cities[1].government_budget);
		const double works = ogs::port_to_double(world.ws.city_gov[0].cash)
			+ ogs::port_to_double(world.ws.city_gov[1].cash);
		CHECK(works == Approx(200.0));
		CHECK(services == Approx(600.0));
		CHECK(works + services == Approx(800.0));
	}
}

TEST_CASE("R1b: limite exato debita o Tesouro; estouro fica adiado") {
	ogs::test::PocketWorld world;
	world.ws.city_gov.resize(world.ws.cities.size());
	enable_treasury(world, 0.0);
	ogs::treasury::collect(world.ws, "AAA", 1000.0);
	ogs::treasury::start_month(world.ws);
	ogs::City& city = world.ws.cities[0];
	const double limit = city.regional_budget_limit_month;
	CHECK(limit > 0.0);
	city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
	const double treasury_before = ogs::treasury::balance(world.ws, "AAA");

	// Demanda acima do limite: o chamador so consegue debitar o contador.
	const double paid = spend_services(city, limit * 3.0);
	CHECK(paid == Approx(limit));
	CHECK(ogs::port_to_double(city.government_budget) == Approx(0.0));
	CHECK(ogs::port_to_double(city.government_budget) >= -1e-9);
	ogs::treasury::reconcile(world.ws);
	CHECK(city.regional_budget_spent_month == Approx(limit));
	CHECK(ogs::treasury::balance(world.ws, "AAA")
		== Approx(treasury_before - limit));
	CHECK(world.ws.treasury_spent_total == Approx(limit));

	// A soma gasta nunca passa do arrecadado + saldo inicial.
	CHECK(world.ws.treasury_spent_total
		<= world.ws.treasury_collected_total + 1000.0 + 1e-6);
}

TEST_CASE("R1b: gastos <= arrecadacao + saldo ao longo dos meses") {
	ogs::test::PocketWorld world;
	world.ws.city_gov.resize(world.ws.cities.size());
	enable_treasury(world, 0.0);
	const double seed = 500.0;
	ogs::treasury::collect(world.ws, "AAA", seed);
	for (int month = 0; month < 6; ++month) {
		ogs::treasury::start_month(world.ws);
		for (ogs::City& city : world.ws.cities) {
			city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
			spend_services(
				city, ogs::port_to_double(city.government_budget) * 0.75);
		}
		ogs::treasury::reconcile(world.ws);
		CHECK(ogs::treasury::total_balance(world.ws) >= -1e-9);
		// Imposto do dia seguinte repoe o Tesouro.
		ogs::treasury::collect(world.ws, "AAA", 120.0);
	}
	CHECK(world.ws.treasury_spent_total
		== Approx(seed + 6.0 * 120.0
			- ogs::treasury::total_balance(world.ws)));
	CHECK(world.ws.treasury_spent_total
		<= world.ws.treasury_collected_total + 1e-6);
}

TEST_CASE("R1b: orcamento regional nao toca os sub-saldos privados (R1a)") {
	ogs::test::PocketWorld world;
	seed_cash(world, 50000.0, 30000.0);
	enable_treasury(world, 0.5);
	ogs::City& city = world.ws.cities[0];
	const double firm_sub = ogs::port_to_double(city.firm_sub);
	const double service_sub = ogs::port_to_double(city.service_sub);
	const double private_cash = ogs::port_to_double(city.private_cash);
	const double firm_cash = ogs::port_to_double(city.firm_cash);
	const double service_cash = ogs::port_to_double(city.service_cash);

	ogs::treasury::collect(world.ws, "AAA", 500.0);
	ogs::treasury::start_month(world.ws);

	CHECK(ogs::port_to_double(city.firm_sub) == Approx(firm_sub));
	CHECK(ogs::port_to_double(city.service_sub) == Approx(service_sub));
	CHECK(ogs::port_to_double(city.private_cash) == Approx(private_cash));
	CHECK(ogs::port_to_double(city.firm_cash) == Approx(firm_cash));
	CHECK(ogs::port_to_double(city.service_cash) == Approx(service_cash));
}

TEST_CASE("R1b: save ON preserva o Tesouro; OFF nao ganha chave") {
	// OFF: sem chave nova e documento igual ao de antes.
	{
		ogs::test::PocketWorld world;
		seed_cash(world, 50000.0, 30000.0);
		const ogs::save::Value saved =
			ogs::save::to_value(world.ws, world.core);
		CHECK_FALSE(saved.has("national_treasury"));
		CHECK_FALSE(saved.has("treasury"));
		const std::string before = ogs::save::dump_json(saved);
		ogs::test::PocketWorld target;
		ogs::save::from_value(target.ws, target.core, saved);
		CHECK_FALSE(target.ws.national_treasury);
		CHECK(ogs::treasury::total_balance(target.ws) == Approx(0.0));
		CHECK(ogs::save::dump_json(
			ogs::save::to_value(target.ws, target.core)) == before);
	}
	// ON: flag, saldos por nacao, contadores e acumulados sobrevivem.
	{
		ogs::test::PocketWorld world;
		seed_cash(world, 50000.0, 30000.0);
		enable_treasury(world, 0.5);
		ogs::treasury::collect(world.ws, "AAA", 700.0);
		ogs::treasury::start_month(world.ws);
		ogs::City& city = world.ws.cities[0];
		city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
		spend_services(city, 40.0);
		ogs::treasury::reconcile(world.ws);
		CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(660.0));

		const ogs::save::Value saved =
			ogs::save::to_value(world.ws, world.core);
		CHECK(saved.has("national_treasury"));
		CHECK(saved.has("treasury"));
		const std::string before = ogs::save::dump_json(saved);
		ogs::test::PocketWorld target;
		ogs::save::from_value(target.ws, target.core, saved);
		CHECK(target.ws.national_treasury);
		CHECK(ogs::treasury::balance(target.ws, "AAA") == Approx(660.0));
		CHECK(target.ws.treasury_collected_total == Approx(700.0));
		CHECK(target.ws.treasury_spent_total == Approx(40.0));
		CHECK(target.ws.cities[0].regional_budget_spent_month == Approx(40.0));
		CHECK(target.ws.cities[0].regional_budget_limit_month
			== Approx(world.ws.cities[0].regional_budget_limit_month));
		const std::string after = ogs::save::dump_json(
			ogs::save::to_value(target.ws, target.core));
		CHECK(after == before);
	}
	// Flag do save ON aplicada sem o caixa regional: config invalida =>
	// desligado e o total publico vira dinheiro real (nao se destroi nada).
	{
		ogs::test::PocketWorld target;
		target.core.set_regional_cash(false);
		target.ws.cities[0].government_budget = ogs::port_to_money(10.0);
		const double money_before = target.core.money_total();
		std::map<std::string, ogs::Money> balances;
		balances["AAA"] = ogs::port_to_money(25.0);
		target.core.apply_national_treasury_after_load(
			true, true, balances, 25.0, 0.0);
		CHECK_FALSE(target.ws.national_treasury);
		CHECK_FALSE(target.ws.treasury_config_error.empty());
		CHECK(ogs::treasury::total_balance(target.ws) == Approx(0.0));
		CHECK(target.core.money_total() == Approx(money_before + 25.0));
	}
}

TEST_CASE("R1b: save/load ON preserva a dotacao de obras (QA t173)") {
	// QA t173: `apply_national_treasury_after_load` rodava ANTES de
	// `read_urban`; o resto de `CityGov::cash` chegava 0 no apply, entao o 1o
	// reconcile (prologue) tratava o caixa de obras como RECEITA do Tesouro
	// (criava dinheiro) e zerava a dotacao de obras do mes. Usa
	// `works_share > 0` de proposito: o teste antigo so cobria 0.
	ogs::test::PocketWorld world;
	seed_cash(world, 50000.0, 30000.0);
	resize_urban(world);
	enable_treasury(world, 0.0, 0.25);
	ogs::treasury::collect(world.ws, "AAA", 800.0);
	ogs::treasury::start_month(world.ws);
	const double works_start = ogs::port_to_double(world.ws.city_gov[0].cash)
		+ ogs::port_to_double(world.ws.city_gov[1].cash);
	CHECK(works_start == Approx(200.0));
	CHECK(works_start
		+ ogs::port_to_double(world.ws.cities[0].government_budget)
		+ ogs::port_to_double(world.ws.cities[1].government_budget)
		== Approx(800.0));

	ogs::City& city = world.ws.cities[0];
	city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
	spend_services(city, 40.0);
	world.ws.city_gov[0].cash -= ogs::port_to_money(30.0);
	CHECK(ogs::treasury::reconcile(world.ws) == Approx(70.0));
	const double works_left = ogs::port_to_double(world.ws.city_gov[0].cash);
	CHECK(works_left > 0.0);
	CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(730.0));
	const double money_before = world.core.money_total();

	const ogs::save::Value saved =
		ogs::save::to_value(world.ws, world.core);
	ogs::test::PocketWorld target;
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.national_treasury);
	CHECK(target.core.money_total() == Approx(money_before));
	CHECK(target.ws.city_gov.size() == target.ws.cities.size());
	CHECK(ogs::port_to_double(target.ws.city_gov[0].cash) == Approx(works_left));
	CHECK(target.ws.cities[0].regional_budget_open_works
		== Approx(works_left));
	CHECK(target.ws.cities[0].regional_budget_open_services
		== Approx(ogs::port_to_double(
			target.ws.cities[0].government_budget)));
	// O 1o reconcile depois do load nao inventa receita nem zera as obras.
	CHECK(ogs::treasury::reconcile(target.ws) == Approx(0.0));
	CHECK(ogs::treasury::balance(target.ws, "AAA") == Approx(730.0));
	CHECK(target.ws.treasury_collected_total == Approx(800.0));
	CHECK(target.ws.treasury_spent_total == Approx(70.0));
	CHECK(ogs::port_to_double(target.ws.city_gov[0].cash) == Approx(works_left));
	CHECK(target.core.money_total() == Approx(money_before));
}

TEST_CASE("R1b: save v42 com a flag ON absorve o caixa municipal (QA t173)") {
	// Save anterior ao R1b (sem `national_treasury`/`treasury`) carregado com
	// a flag ligada pela configuracao: no mundo antigo `government_budget` e
	// `CityGov::cash` eram dinheiro real; sob ON sao limite. Sem absorver, o
	// caixa municipal saia de `money_total` (o dinheiro sumia). Absorver
	// conserva o total e o mes abre com dotacao.
	ogs::test::PocketWorld source;
	seed_cash(source, 50000.0, 30000.0);
	resize_urban(source);
	source.ws.cities[0].government_budget = ogs::port_to_money(120.0);
	source.ws.cities[1].government_budget = ogs::port_to_money(80.0);
	source.ws.city_gov[0].cash = ogs::port_to_money(300.0);
	source.ws.city_gov[1].cash = ogs::port_to_money(200.0);
	const double money_before = source.core.money_total();
	ogs::save::Value saved = ogs::save::to_value(source.ws, source.core);
	REQUIRE_FALSE(saved.has("national_treasury"));
	REQUIRE_FALSE(saved.has("treasury"));
	// v42: o estado real de um save pre-R1b.
	saved["version"] = ogs::save::Value(42);
	// D-139 (leva 1/2): v42 gravava dinheiro em FLOAT de UNIDADES; o documento
	// gerado pelo build atual e' v48 (INT em ticks). Sem rebaixar TODAS as
	// folhas de caixa da cidade (firm/service/government e o caixa de obras do
	// bloco `urban`), o load v42 leria os ticks como unidades (10.000x).
	{
		const auto to_units = [](ogs::save::Value& leaf) {
			const long long ticks = static_cast<long long>(leaf);
			leaf = ogs::save::Value(static_cast<double>(ticks)
				/ static_cast<double>(ogs::kMoneyScale));
		};
		ogs::save::Value& cities = saved["cities"];
		for (int index = 0; index < cities.size(); ++index) {
			for (const char* key : {"firm_cash", "service_cash",
					"government_budget"}) {
				to_units(cities[index][key]);
			}
		}
		ogs::save::Value& urban = saved["urban"];
		for (int index = 0; index < urban.size(); ++index) {
			to_units(urban[index]["gov"]["cash"]);
		}
		// O mundo de bolso tem grupos (2000 de caixa): `money_total` os soma e
		// o load v42 tambem os le como unidades.
		ogs::save::Value& groups = saved["groups"];
		for (int index = 0; index < groups.size(); ++index) {
			to_units(groups[index]["cash"]);
			to_units(groups[index]["distributable"]);
		}
	}

	ogs::test::PocketWorld target;
	target.core.set_regional_cash(true);
	target.core.set_national_treasury(true, 1.0, 0.5, 0.35, 0.5);
	REQUIRE(target.ws.national_treasury);
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(target.ws.national_treasury);
	CHECK(target.core.money_total() == Approx(money_before));
	// O caixa municipal (700) virou saldo do Tesouro e arrecadacao.
	CHECK(ogs::treasury::balance(target.ws, "AAA") == Approx(700.0));
	CHECK(target.ws.treasury_collected_total == Approx(700.0));
	CHECK(target.ws.treasury_spent_total == Approx(0.0));
	CHECK(target.ws.regional_budget_started);
	double limit = 0.0;
	double services = 0.0;
	double works = 0.0;
	for (std::size_t index = 0; index < target.ws.cities.size(); ++index) {
		limit += target.ws.cities[index].regional_budget_limit_month;
		services += ogs::port_to_double(
			target.ws.cities[index].government_budget);
		works += index < target.ws.city_gov.size()
			? ogs::port_to_double(target.ws.city_gov[index].cash) : 0.0;
	}
	CHECK(limit == Approx(700.0));
	CHECK(services + works == Approx(700.0));
	CHECK(works == Approx(245.0));
	// Nada a reconciliar: o 1o tick nao adia nem cria receita.
	CHECK(ogs::treasury::reconcile(target.ws) == Approx(0.0));
	CHECK(ogs::treasury::balance(target.ws, "AAA") == Approx(700.0));
	CHECK(target.core.money_total() == Approx(money_before));
}

TEST_CASE("R1b: despesa executada sem lastro vira divida no Tesouro (private_plants)") {
	// Ramo antes "defensivo" do `reconcile`: o gasto ja saiu dos contadores (e
	// foi creditado ao destinatario) mas o Tesouro nao tem saldo. Honrar so' o
	// saldo anulava o resto (`deferred = min(spent - paid, saldo)` = 0) e o
	// dinheiro ja' creditado virava M0 - vazamento `private_plants` (sonda
	// 10 d, dia 6, drift 53,877: o dono ESTATAL da usina privada drena o
	// Tesouro por `treasury::spend` fora dos contadores regionais). Agora o
	// debito correspondente ao credito cai inteiro no Tesouro e o saldo fica
	// negativo (divida do Estado); nada e' criado nem adiado.
	ogs::test::PocketWorld world;
	world.ws.city_gov.resize(world.ws.cities.size());
	enable_treasury(world, 0.0);
	ogs::treasury::collect(world.ws, "AAA", 1000.0);
	ogs::treasury::start_month(world.ws);
	ogs::City& city = world.ws.cities[0];
	city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
	const double services_open = ogs::port_to_double(city.government_budget);
	// Tesouro curto: 40 para honrar um gasto de 400 ja' executado.
	world.ws.nation_treasury["AAA"] = ogs::port_to_money(40.0);
	const double money_before = world.core.money_total();
	const double spent = spend_services(city, 400.0);
	city.service_receive(spent);
	CHECK(spent == Approx(400.0));
	CHECK(ogs::treasury::reconcile(world.ws) == Approx(400.0));
	CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(-360.0));
	CHECK(city.regional_budget_spent_month == Approx(400.0));
	// Nada fica adiado: a despesa existiu e o contador nao volta.
	CHECK(city.regional_budget_deferred_month == Approx(0.0));
	CHECK(ogs::port_to_double(city.government_budget) == Approx(services_open - 400.0));
	CHECK(city.regional_budget_open_services
		== Approx(ogs::port_to_double(city.government_budget)));
	// Conservacao exata: o credito ao servico tem o debito correspondente no
	// Tesouro (o dinheiro do mundo nao muda).
	CHECK(world.core.money_total() == Approx(money_before));

	// Com lastro o pagamento e integral e o saldo continua positivo.
	ogs::test::PocketWorld backed;
	backed.ws.city_gov.resize(backed.ws.cities.size());
	enable_treasury(backed, 0.0);
	ogs::treasury::collect(backed.ws, "AAA", 1000.0);
	ogs::treasury::start_month(backed.ws);
	ogs::City& paid_city = backed.ws.cities[0];
	paid_city.regional_budget_open_services =
		ogs::port_to_double(paid_city.government_budget);
	spend_services(paid_city, 100.0);
	CHECK(ogs::treasury::reconcile(backed.ws) == Approx(100.0));
	CHECK(paid_city.regional_budget_deferred_month == Approx(0.0));
	CHECK(paid_city.regional_budget_spent_month == Approx(100.0));
	CHECK(ogs::treasury::balance(backed.ws, "AAA") == Approx(900.0));
}

TEST_CASE("R1b: Tesouro drenado fora dos contadores nao cria dinheiro") {
	// Mecanismo do vazamento `private_plants` sem depender do bloco de energia:
	// um debito direto no Tesouro (`treasury::spend`, a carteira do dono
	// estatal da usina) drena o caixa SEM consumir os contadores regionais. O
	// gasto publico da regiao segue, o contador nao cabe no saldo e o fecho do
	// dia tem de debitar o Tesouro (divida) - nunca anular o gasto.
	ogs::test::PocketWorld world;
	world.ws.city_gov.resize(world.ws.cities.size());
	enable_treasury(world, 0.0);
	ogs::treasury::collect(world.ws, "AAA", 1000.0);
	ogs::treasury::start_month(world.ws);
	ogs::City& city = world.ws.cities[0];
	city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget);
	// A estatal drena 990 do Tesouro e credita a contraparte (conserva).
	const double drained = ogs::treasury::spend(world.ws, "AAA", 990.0);
	CHECK(drained == Approx(990.0));
	city.service_receive(drained);
	const double money_before = world.core.money_total();
	// A regiao gasta 100 do contador que sobrou da abertura (>= 100).
	const double spent = spend_services(city, 100.0);
	city.service_receive(spent);
	// O Tesouro tem 10 para honrar 100: o debito integral deixa -90.
	CHECK(ogs::treasury::reconcile(world.ws) == Approx(spent));
	CHECK(ogs::treasury::balance(world.ws, "AAA") == Approx(10.0 - spent));
	// O credito ao servico tem o debito correspondente: dinheiro conservado.
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("R1b: desligar o caixa regional desliga o Tesouro (QA t173)") {
	// Configuracao coerente: o Tesouro so existe com o caixa unico regional.
	// Desligar o caixa regional desliga o Tesouro na mesma chamada e devolve
	// o saldo ao mundo OFF sem criar nem destruir dinheiro (com o mes aberto
	// os contadores sao limite, nao caixa).
	ogs::test::PocketWorld world;
	enable_treasury(world, 0.5);
	ogs::treasury::collect(world.ws, "AAA", 500.0);
	ogs::treasury::start_month(world.ws);
	CHECK(ogs::treasury::enabled(world.ws));
	const double money_before = world.core.money_total();
	world.core.set_regional_cash(false);
	CHECK_FALSE(world.ws.regional_cash);
	CHECK_FALSE(world.ws.national_treasury);
	CHECK_FALSE(ogs::treasury::enabled(world.ws));
	CHECK_FALSE(world.ws.treasury_config_error.empty());
	CHECK(ogs::treasury::total_balance(world.ws) == Approx(0.0));
	CHECK_FALSE(world.ws.regional_budget_started);
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::port_to_double(world.ws.cities[0].government_budget) == Approx(500.0));
	CHECK(world.ws.cities[0].regional_budget_limit_month == Approx(0.0));
	const bool no_works_cash = world.ws.city_gov.empty()
		|| ogs::port_to_double(world.ws.city_gov[0].cash) == Approx(0.0);
	CHECK(no_works_cash);
}

TEST_CASE("B4: contador municipal debita em ticks e nunca fica negativo") {
	ogs::test::PocketWorld world;
	ogs::City& city = world.ws.cities.front();
	// D-139 (leva 2): o contador e' `Money`, entao o saldo ja' esta' na grade
	// de ticks. O pedido acima do contador para no saldo e o pagador nunca fica
	// negativo.
	city.government_budget = ogs::port_to_money(2.0001);
	const double first = ogs::treasury::take_budget(city, 5.0);
	CHECK(first == Approx(2.0001));
	CHECK(city.government_budget.ticks >= 0);
	CHECK(city.government_budget.is_zero());
	// Contador zerado nao paga nada (devolve 0 sem mexer no contador).
	CHECK(ogs::treasury::take_budget(city, 1.0) == Approx(0.0));
	city.government_budget = ogs::port_to_money(-3.0);
	CHECK(ogs::treasury::take_budget(city, 1.0) == Approx(0.0));
	CHECK(ogs::port_to_double(city.government_budget) == Approx(-3.0));

	// Regressao B4 (sonda b5_branch10, dia 7: governo CAN-HAL -0,000026):
	// pedido sub-tick arredonda para o tick mais proximo; o contador paga o
	// que tem e NUNCA fica negativo (nem em fracao de tick).
	city.government_budget = ogs::port_to_money(0.0001); // 1 tick
	CHECK(ogs::treasury::take_budget(city, 0.00006) == Approx(0.0001));
	CHECK(city.government_budget.ticks >= 0);
	CHECK(city.government_budget.is_zero());
	// Pedido acima do saldo por fracao de tick para no saldo exato.
	city.government_budget = ogs::port_to_money(1.0001);
	CHECK(ogs::treasury::take_budget(city, 1.00015) == Approx(1.0001));
	CHECK(city.government_budget.ticks >= 0);
	CHECK(city.government_budget.is_zero());
}

TEST_CASE("R1b: fecho quantiza o total uma vez e rateia por maior-resto") {
	// Duas cidades da MESMA nacao com gasto fracionario de 0,5 tick cada. O
	// fecho antigo quantizava cidade a cidade: 1 tick + 1 tick = 2 ticks para
	// um gasto que soma 1 tick, ou seja, criava dinheiro. O fecho novo soma o
	// total, converte UMA vez (1 tick) e entrega a cota ao maior resto: a soma
	// das partes e' o total exato.
	ogs::test::PocketWorld world;
	world.ws.city_gov.resize(world.ws.cities.size());
	enable_treasury(world, 0.0);
	ogs::treasury::collect(world.ws, "AAA", 1000.0);
	ogs::treasury::start_month(world.ws);
	const double treasury_before = ogs::treasury::balance(world.ws, "AAA");
	for (ogs::City& city : world.ws.cities) {
		// Gastos de 0,5 tick por cidade: o contador `Money` anda so' em ticks
		// inteiros, entao a fracao fica na ABERTURA (`open_services`, double) -
		// a mesma fronteira que o `reconcile` le.
		city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget) + 0.00005;
	}
	const double spent = ogs::treasury::reconcile(world.ws);
	// Total da nacao = 0,0001 = 1 tick, debitado UMA vez.
	CHECK(ogs::port_to_money(spent).ticks == 1);
	CHECK(ogs::port_to_money(
		treasury_before - ogs::treasury::balance(world.ws, "AAA")).ticks
		== 1);
	// Cada cidade recebeu uma cota INTEIRA em ticks e a soma e' o total.
	const ogs::Money first = ogs::port_to_money(
		world.ws.cities[0].regional_budget_spent_month);
	const ogs::Money second = ogs::port_to_money(
		world.ws.cities[1].regional_budget_spent_month);
	CHECK((first + second).ticks == 1);
	CHECK(ogs::port_to_double(first)
		== world.ws.cities[0].regional_budget_spent_month);
	CHECK(ogs::port_to_double(second)
		== world.ws.cities[1].regional_budget_spent_month);
	// Empate de fracao: o tick excedente vai para o menor indice.
	CHECK(first.ticks == 1);
	CHECK(second.ticks == 0);
	// Nada re-quantizado: o debito do Tesouro e' exatamente a soma do gasto
	// em ticks (residuo conservativo do fecho = 0).
	CHECK(ogs::treasury::balance(world.ws, "AAA")
		== Approx(treasury_before - 0.0001).epsilon(1e-12));

	// Receita publica: a MESMA regra na outra ponta. Duas cidades com 0,5 tick
	// de receita somam 1 tick; o fecho credita 1 tick (antes 0,4 + 0,4 virava
	// 0 e o dinheiro sumia do Tesouro).
	ogs::test::PocketWorld revenue;
	revenue.ws.city_gov.resize(revenue.ws.cities.size());
	enable_treasury(revenue, 0.0);
	ogs::treasury::collect(revenue.ws, "AAA", 1000.0);
	ogs::treasury::start_month(revenue.ws);
	const double collected_before = revenue.ws.treasury_collected_total;
	for (ogs::City& city : revenue.ws.cities) {
		// Receita de 0,5 tick por cidade: a abertura fica MEIO TICK abaixo do
		// contador (mesma fronteira `double` do `reconcile`).
		city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget) - 0.00005;
	}
	CHECK(ogs::treasury::reconcile(revenue.ws) == Approx(0.0));
	CHECK(ogs::port_to_money(revenue.ws.treasury_collected_total
		- collected_before).ticks == 1);
	// Receita nao aumenta a dotacao: o contador volta ao valor de abertura.
	for (const ogs::City& city : revenue.ws.cities) {
		CHECK(ogs::port_to_double(city.government_budget) == Approx(city.regional_budget_open_services));
	}

	// Tercao cruzado: uma cidade em AAA e outra em BBB, 0,5 tick cada. Duas
	// quantizacoes por nacao dariam 1 + 1 = 2 ticks; o total do mundo e' 1
	// tick e o rateio entrega esse tick a UMA das nacoes (soma exata).
	ogs::test::PocketWorld cross;
	cross.ws.cities[1].id = "BBB-C1";
	cross.ws.cities[1].nation = "BBB";
	cross.ws.cities[1].home_nation = "BBB";
	cross.ws.city_gov.resize(cross.ws.cities.size());
	enable_treasury(cross, 0.0);
	ogs::treasury::collect(cross.ws, "AAA", 1000.0);
	ogs::treasury::collect(cross.ws, "BBB", 1000.0);
	ogs::treasury::start_month(cross.ws);
	const double world_before = cross.core.money_total();
	for (ogs::City& city : cross.ws.cities) {
		city.regional_budget_open_services =
			ogs::port_to_double(city.government_budget) + 0.00005;
	}
	CHECK(ogs::port_to_money(ogs::treasury::reconcile(cross.ws)).ticks == 1);
	CHECK(ogs::port_to_money(world_before - cross.core.money_total()).ticks
		== 1);
	const ogs::Money cross_first =
		ogs::port_to_money(cross.ws.cities[0].regional_budget_spent_month);
	const ogs::Money cross_second =
		ogs::port_to_money(cross.ws.cities[1].regional_budget_spent_month);
	CHECK((cross_first + cross_second).ticks == 1);
}

// D-139 (credit/R1b, leva 2): o caixa de obras da prefeitura e' `Money`
// (ticks). A reserva entra na grade e o MESMO `Money` sai do contador; antes o
// contador era `double`, a reserva carregava a fracao de tick e o debito
// ficava fora da grade, que o `treasury::reconcile` lia como residuo por obra.
TEST_CASE("D-139: obra reserva em ticks e debita exatamente a reserva") {
	ogs::test::PocketWorld world;
	resize_urban(world);
	REQUIRE(world.ws.city_gov.size() == world.ws.cities.size());

	// Cidade 0: adensar com 1 tick a mais que o custo pedido no caixa.
	ogs::CityGov& densify_gov = world.ws.city_gov[0];
	densify_gov.cash = ogs::port_to_money(1000.0001);
	const double densify_before = ogs::port_to_double(densify_gov.cash);
	REQUIRE(ogs::city_gov::start_densify(densify_gov, 0, 1000.0, 1));
	REQUIRE(densify_gov.project_count == 1);
	const ogs::CityGovProject& densify = densify_gov.projects[0];
	// Reserva na grade: o custo pedido, em ticks (nunca fora da grade).
	CHECK(densify.reserved == Approx(1000.0));
	CHECK(std::llround(densify.reserved * 1e4)
		== ogs::port_to_money(densify.reserved).ticks);
	// O debito do contador e' EXATAMENTE a reserva; o tick extra fica no caixa.
	CHECK(densify.cost == Approx(densify.reserved));
	CHECK(densify_before - ogs::port_to_double(densify_gov.cash)
		== Approx(densify.reserved));
	CHECK(densify_gov.cash == ogs::port_to_money(0.0001));
	CHECK(densify_gov.cash.ticks >= 0);

	// Cidade 1: expansao de solo com o mesmo tipo de caixa.
	ogs::CityGov& expand_gov = world.ws.city_gov[1];
	ogs::CityLand land;
	land.reserve_km2 = 5.0;
	expand_gov.cash = ogs::port_to_money(600.0001);
	const double expand_before = ogs::port_to_double(expand_gov.cash);
	REQUIRE(ogs::city_gov::start_expansion(expand_gov, land, 0, 1.0, 2000.0, 1));
	REQUIRE(expand_gov.project_count == 1);
	const ogs::CityGovProject& expand = expand_gov.projects[0];
	CHECK(expand.reserved == Approx(600.0001));
	CHECK(expand_before - ogs::port_to_double(expand_gov.cash)
		== Approx(expand.reserved));
	CHECK(expand_gov.cash.is_zero());
	CHECK(expand_gov.cash.ticks >= 0);
	// A area contratada e' limitada pelo orcamento pago (nada sem fundo):
	// 600 de 2.000 = 30% da reserva pedida.
	CHECK(expand.area_km2 == Approx(0.3));
	CHECK(expand.cost == Approx(expand.reserved));
}
