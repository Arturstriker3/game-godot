// FASE Blocos / F7.2 - casos do bloco Consumo (B2) sobre a fixture consume_1c
// (1 nacao, 1 cidade de 20 mil habitantes, comida + 1 duravel + 2 servicos,
// 3 niveis de necessidade e 5 quintis com renda fixa declarada).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `phase_income` aloca a renda por quintil, compra a cesta (split/legado),
//     sobe a escada de Maslow e fecha a poupanca das familias;
//   * `set_basket_split`/`set_basket_reanchor`/`set_day0_realistic` sao as
//     chaves de fluxo do proprio jogo (OFF = caminho legado bit a bit);
//   * `money_total` fecha a conservacao quando ha transferencia.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e o caso de
// renda alta injeta a renda no proprio TEST_CASE. O que NAO e' coberto esta
// listado no fim do arquivo. Ver docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_contract.h"
#include "block_world.h"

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

double stratum_savings_total(const ogs::Pop& pop) {
	double total = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		total += ogs::port_to_double(pop.stratum_savings[s]);
	}
	return total;
}

// Injeta a renda alta do caso de Maslow completo (andaime do TEST_CASE, nao
// da fixture): o valor nao e' dado de jogo, so' o minimo para pagar os degraus
// de vida e luxo inteiros.
void raise_income(ogs::test::BlockWorld& world) {
	ogs::City& city = world.city("CONS");
	city.pop.wage_income = 50000.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.wage_income_by_level[level] = ogs::port_to_money(50000.0
			/ static_cast<double>(ogs::kEducationLevels));
	}
}

} // namespace

TEST_CASE("consumo: fixture consume_1c carrega cidade, bens, servicos e cesta") {
	ogs::test::BlockWorld world("consume_1c.json");
	const int wheat = world.product("wheat");
	const int cloth = world.product("cloth");
	const int service_home = world.product("service_home");
	const int service_lux = world.product("service_lux");

	CHECK(world.ws.products == 4);
	CHECK(world.ws.cities.size() == 1);
	CHECK(wheat == 0);
	CHECK(cloth == 1);
	CHECK(service_home == 2);
	CHECK(service_lux == 3);
	CHECK(world.ws.day == 0);

	ogs::City& city = world.city("CONS");
	CHECK(city.simulation_population == Approx(20000.0));
	CHECK(city.pop.population == Approx(20000.0));

	// Mercados: comida, duravel e os dois servicos declarados.
	CHECK(city.markets[wheat].price == Approx(40.0));
	CHECK(city.markets[wheat].stock == Approx(10000.0));
	CHECK(city.markets[cloth].price == Approx(50.0));
	CHECK(city.markets[cloth].stock == Approx(1000.0));
	CHECK(city.markets[service_home].price == Approx(10.0));
	CHECK(city.markets[service_home].stock == Approx(1000.0));
	CHECK(city.markets[service_lux].price == Approx(20.0));
	CHECK(city.markets[service_lux].stock == Approx(1000.0));

	// A cesta alimentar e o duravel entram pelo catalogo (flags do produto).
	REQUIRE(world.ws.food_products.size() == 1);
	CHECK(world.ws.food_products[0] == wheat);
	CHECK(world.core.food_calories(wheat) == Approx(1.0));
	REQUIRE(world.ws.product_durable.size() == 4);
	CHECK(world.ws.product_durable[cloth] != 0);
	CHECK(city.pop.durable_stock[static_cast<std::size_t>(cloth)]
		== Approx(1000.0));

	// Necessidades: 3 niveis; basic tem comida + roupa, life/luxury 1 servico.
	CHECK(world.ws.needs_loaded);
	REQUIRE(world.ws.needs_levels.size() == 3);
	const ogs::NeedsLevel& basic = world.ws.needs_levels[0];
	REQUIRE(basic.categories.size() == 2);
	CHECK(basic.categories[0].id == "food");
	CHECK(basic.categories[0].substitutes[0] == wheat);
	CHECK(basic.categories[1].id == "clothing");
	CHECK(basic.categories[1].substitutes[0] == cloth);
	REQUIRE(world.ws.needs_levels[1].categories.size() == 1);
	CHECK(world.ws.needs_levels[1].categories[0].substitutes[0]
		== service_home);
	REQUIRE(world.ws.needs_levels[2].categories.size() == 1);
	CHECK(world.ws.needs_levels[2].categories[0].substitutes[0]
		== service_lux);

	// Quintis e renda fixa declarada por nivel: a soma fecha e preserva o
	// numero de pessoas da cidade.
	CHECK(city.pop.strata_ready);
	double people = 0.0;
	double shares = 0.0;
	double wages = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		people += city.pop.stratum_people[s];
		shares += city.pop.strata_income_share[s];
	}
	CHECK(people == Approx(city.pop.population));
	CHECK(shares == Approx(1.0));
	CHECK(city.pop.wage_income == Approx(300.0));
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		wages += city.pop.wage_income_by_level[level].to_units_double();
	}
	CHECK(wages == Approx(city.pop.wage_income));

	// Coortes 8x5 semeadas pelas portas publicas (o Maslow exige as celulas).
	CHECK(city.pop.cohorts_ready);
	REQUIRE(city.pop.cohorts.size()
		== static_cast<std::size_t>(ogs::kCohortCells));
	CHECK(world.ws.people_rework.maslow);
	CHECK(world.ws.people_rework.cohorts);
	CHECK(world.ws.people_rework.maslow_elasticity_valid);
}

TEST_CASE("consumo: Maslow paga o necessario antes de vida e luxo") {
	ogs::test::BlockWorld world("consume_1c.json");
	ogs::City& city = world.city("CONS");
	const double population = city.simulation_population;

	world.core.phase_income();

	// Comida e a cesta basica (degraus 0-1) foram pagas: os dois primeiros
	// degraus contam a cidade inteira. Vida/luxo NAO foram atendidos por
	// inteiro com a renda baixa, logo os degraus 3 e 4 ficam em zero.
	CHECK(ogs::port_to_double(city.pop.food_spend) > 0.0);
	CHECK(city.pop.satisfaction == Approx(1.0));
	CHECK(city.pop.maslow_level[0] == Approx(population));
	CHECK(city.pop.maslow_level[1] == Approx(population));
	CHECK(city.pop.maslow_level[2] == Approx(population));
	CHECK(city.pop.maslow_level[3] == Approx(0.0));
	CHECK(city.pop.maslow_level[4] == Approx(0.0));
	CHECK(city.pop.needs_level >= 1);
	CHECK(city.pop.needs_level < 3);

	// O degrau de comida e' exatamente a compra da cesta; vida comecou mas nao
	// terminou, e o luxo so' recebe o que sobrou de vida.
	CHECK(ogs::port_to_double(city.pop.maslow_spend[0])
		== Approx(ogs::port_to_double(city.pop.food_spend)));
	CHECK(ogs::port_to_double(city.pop.maslow_spend[3]) > 0.0);
	CHECK(city.pop.level_consumed[1] < city.pop.level_want[1]);
	CHECK(city.pop.level_satisfaction[1] > 0.0);
	CHECK(city.pop.level_satisfaction[1] < 1.0);
	CHECK(ogs::port_to_double(city.pop.maslow_spend[4]) > 0.0);
	CHECK(ogs::port_to_double(city.pop.maslow_spend[4])
		< ogs::port_to_double(city.pop.maslow_spend[3]));

	// Renda alta: os mesmos degraus sao pagos inteiros e a escada sobe.
	ogs::test::BlockWorld rich("consume_1c.json");
	raise_income(rich);
	ogs::City& rich_city = rich.city("CONS");
	rich.core.phase_income();

	CHECK(rich_city.pop.maslow_level[3]
		== Approx(rich_city.simulation_population));
	CHECK(rich_city.pop.maslow_level[4]
		== Approx(rich_city.simulation_population));
	CHECK(rich_city.pop.needs_level == 3);
	CHECK(rich_city.pop.level_satisfaction[1] == Approx(1.0));
	CHECK(rich_city.pop.level_satisfaction[2] == Approx(1.0));
	CHECK(ogs::port_to_double(rich_city.pop.maslow_spend[3])
		> ogs::port_to_double(city.pop.maslow_spend[3]));
	CHECK(ogs::port_to_double(rich_city.pop.maslow_spend[4])
		> ogs::port_to_double(city.pop.maslow_spend[4]));
}

TEST_CASE("consumo: teto de orcamento e partida dobrada") {
	ogs::test::BlockWorld world("consume_1c.json");
	raise_income(world);
	ogs::City& city = world.city("CONS");

	world.core.phase_income();

	// O alocador publica o diagnostico do gate B: nenhuma celula gasta mais
	// que o seu orcamento, as identidades de level_spend fecham e debito e
	// credito usam o mesmo valor.
	CHECK(world.ws.maslow_diag.checks > 0);
	CHECK(world.ws.maslow_diag.violations == 0);
	CHECK(world.ws.maslow_diag.max_identity_error <= 1e-9);
	CHECK(world.ws.maslow_diag.max_budget_error <= 1e-9);
	CHECK(world.ws.maslow_diag.max_double_entry_error <= 1e-9);

	// As duas visoes do mesmo ato: degrau 0 = comida, degrau 2 = o resto do
	// basico, 3 e 4 = vida e luxo.
	REQUIRE(city.pop.level_spend.size()
		>= static_cast<std::size_t>(ogs::kMaxNeedsLevels));
	CHECK(city.pop.level_spend[0] == Approx(ogs::port_to_double(city.pop.food_spend)
		+ ogs::port_to_double(city.pop.maslow_spend[2])));
	CHECK(city.pop.level_spend[1] == Approx(ogs::port_to_double(
		city.pop.maslow_spend[3])));
	CHECK(city.pop.level_spend[2] == Approx(ogs::port_to_double(
		city.pop.maslow_spend[4])));

	// O caixa das familias nunca fica negativo e o escalar e' a soma dos
	// quintis (a poupanca fecha).
	CHECK(ogs::port_to_double(city.pop.savings) >= 0.0);
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		CHECK(city.pop.stratum_savings[s].ticks >= 0);
	}
	CHECK(ogs::port_to_double(city.pop.savings)
		== Approx(stratum_savings_total(city.pop)));
}

TEST_CASE("consumo: cesta split conserva massa e dinheiro") {
	ogs::test::BlockWorld world("consume_1c.json");
	world.core.set_basket_split(true);
	ogs::City& city = world.city("CONS");
	// Andaime do caso de conservacao: a fixture declara a renda sem rodar o
	// mercado de trabalho (quem paga o salario e' a fase de trabalho, com
	// caixa proprio). Aqui o salario declarado e' zerado e a renda externa
	// (240) financia a cesta, para o `money_total` medir so' as transferencias
	// da fase de consumo.
	city.pop.wage_income = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.wage_income_by_level[level] = ogs::Money{};
	}
	const int wheat = world.product("wheat");
	ogs::Market& market = city.markets[wheat];
	const double price = market.price;
	const double stock_before = market.stock;
	const double demand_before = market.demand;
	const double sold_before = market.sold;
	const ogs::Money revenue_before = city.revenue_by_product[wheat];
	const double money_before = world.core.money_total();

	world.core.phase_income();

	const double consumed = stock_before - market.stock;
	REQUIRE(consumed > 0.0);
	// A massa sai do mercado e entra no consumo medido: sem criacao.
	CHECK(city.pop.consumed_by_category[0] == Approx(consumed));
	CHECK(market.demand - demand_before == Approx(consumed));
	CHECK(market.sold - sold_before == Approx(consumed));
	CHECK(ogs::port_to_double(city.revenue_by_product[wheat] - revenue_before)
		== Approx(consumed * price));
	// Pagamento = recebimento (transferencia interna): o dinheiro do mundo
	// nao muda.
	CHECK(world.core.money_total() == Approx(money_before));
	CHECK(ogs::port_to_double(city.pop.savings)
		== Approx(stratum_savings_total(city.pop)));
}

TEST_CASE("consumo: subsidio local de comida so' devolve o caixa efetivo") {
	// D-142: o top-up local sai do contador publico e entra nas familias; o
	// que sobrar em caixa depois da compra volta ao contador. O estorno tem
	// de ser o EFETIVO (limitado ao caixa), nunca o top-up inteiro: antes o
	// contador era restaurado por inteiro mesmo quando o caixa pos-comida era
	// menor, criando dinheiro na fase de renda (drift 391,5893 no dia 37).
	ogs::test::BlockWorld world("consume_1c.json");
	ogs::City& city = world.city("CONS");
	city.pop.wage_income = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.wage_income_by_level[level] = ogs::Money{};
	}
	// Sem renda externa e sem poupanca: o caixa antes da cesta e' zero, e o
	// deficit local e' financiado pelo orcamento publico (top-up local).
	city.external_income_index = 0.0;
	city.pop.savings = ogs::Money{};
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_savings[s] = ogs::Money{};
	}
	city.government_budget = ogs::port_to_money(1000.0);
	const ogs::Money money_before = ogs::port_to_money(
		world.core.money_total());
	world.core.phase_income();
	const ogs::Money money_after = ogs::port_to_money(
		world.core.money_total());
	// A comida foi comprada com o subsidio local.
	REQUIRE(ogs::port_to_double(city.pop.food_spend) > 0.0);
	// Debito do contador e credito das familias/firmas fecham no mesmo tick.
	CHECK(money_after == money_before);
	// O contador publico pagou exatamente o que foi gasto em comida.
	const double spent = ogs::port_to_double(city.pop.food_spend);
	CHECK(ogs::port_to_double(city.government_budget)
		== Approx(1000.0 - spent).epsilon(1e-9));
}

TEST_CASE("consumo: reanchor publica a cesta e conserva dinheiro") {
	ogs::test::BlockWorld world("consume_1c.json");
	world.core.set_day0_realistic(true);
	world.core.set_basket_reanchor(true);
	world.ws.food_consumption_shares["AAA"] = 0.35;
	world.ws.service_consumption_shares["AAA"] = 0.45;
	ogs::City& city = world.city("CONS");
	// Mesmo andaime do caso acima: sem o mercado de trabalho, a renda
	// declarada nao tem caixa por tras; a renda externa financia a cesta e o
	// `money_total` mede so' as transferencias da fase de consumo.
	city.pop.wage_income = 0.0;
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		city.pop.wage_income_by_level[level] = ogs::Money{};
	}
	// Poupanca declarada (dinheiro que ja' esta no `money_total`): da' folga
	// para a re-ancora ter orcamento de bens/servico acima da comida.
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_savings[s] = ogs::port_to_money(50000.0);
	}
	city.pop.savings = ogs::port_to_money(50000.0 * ogs::kIncomeStrata);
	const double money_before = world.core.money_total();

	world.core.phase_income();

	REQUIRE(city.pop.basket_reanchor_valid);
	CHECK(city.pop.basket_food_share == Approx(0.35));
	CHECK(city.pop.basket_service_share == Approx(0.45));
	CHECK(city.pop.basket_budget > 0.0);
	CHECK(city.pop.basket_target >= 0.0);
	CHECK(city.pop.basket_goods_target >= 0.0);
	// Realizado nunca passa do alvo e a carencia e' exatamente a diferenca.
	// B1: cada linha de compra e' quantizada em ticks (1e-4), entao o realizado
	// pode exceder o alvo em ate algumas resolucoes de moeda — isso nao e'
	// gasto inventado, e' a propria resolucao (o excesso aqui e' ~1,4 tick).
	CHECK(city.pop.basket_realized - city.pop.basket_target <= 1e-3);
	CHECK(city.pop.basket_shortfall == Approx(std::max(0.0,
		city.pop.basket_target - city.pop.basket_realized)));
	CHECK(world.core.money_total() == Approx(money_before));
}

TEST_CASE("consumo: satisfacao em 0..1 e reage a falta de comida") {
	// Sem estoque: a cesta nao compra nada e a satisfacao alimentar zera.
	ogs::test::BlockWorld hungry("consume_1c.json");
	ogs::City& hungry_city = hungry.city("CONS");
	hungry_city.markets[hungry.product("wheat")].stock = 0.0;
	hungry.core.phase_income();
	CHECK(hungry_city.pop.satisfaction == Approx(0.0));
	CHECK(hungry_city.pop.satisfaction >= 0.0);
	CHECK(hungry_city.pop.satisfaction <= 1.0);
	CHECK(hungry_city.pop.consumed == Approx(0.0));
	CHECK(hungry_city.pop.maslow_level[0] == Approx(0.0));

	// Com estoque: a cesta plena da' satisfacao 1 e a escada comeca.
	ogs::test::BlockWorld fed("consume_1c.json");
	ogs::City& fed_city = fed.city("CONS");
	fed.core.phase_income();
	CHECK(fed_city.pop.satisfaction == Approx(1.0));
	CHECK(fed_city.pop.consumed == Approx(fed_city.pop.need));
	CHECK(fed_city.pop.maslow_level[0]
		== Approx(fed_city.simulation_population));
}

TEST_CASE("contrato: consumption.writes.json carrega") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("consumption"), contract, error), error);
	CHECK(contract.block == "consumption");
	CHECK(contract.fixture == "consume_1c.json");
	REQUIRE(contract.phases.size() == 1);
	CHECK(contract.phases[0] == "phase_income");
	CHECK_FALSE(contract.allow.empty());
}

TEST_CASE("contrato: consume_1c so' escreve os caminhos congelados") {
	ogs::test::WriteContract contract;
	std::string error;
	REQUIRE_MESSAGE(ogs::test::load_contract(
		ogs::test::contract_path("consumption"), contract, error), error);

	ogs::test::BlockWorld world(contract.fixture);
	REQUIRE(world.ws.cities.size() == 1);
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

// Limites honestos do F7.2 (nao cobertos aqui):
//   * a fixture NAO roda trabalho/comercio/producao: a renda por nivel e' um
//     numero declarado (andaime), nao um salario ancorado no mercado;
//   * o caminho de SERVICOS por demanda (`rework.services_demand` +
//     `service_markets[].pop_demand`) fica fora: o B2 aqui paga a fatia
//     basica de servico via `City::service_receive`, que e' a porta que a fase
//     realmente escreve; o `pop_demand` por setor e' da fase de servicos (B1),
//     nao de `phase_income`;
//   * a re-ancora e' provada com as shares ICP declaradas no proprio caso, sem
//     `day0_goods`/COICOP (o split G5 e' de outra leva); a conservacao de massa
//     e' provada no caminho `basket_split`;
//   * `phase_income` e' a unica fase do B2 cadastrada no contrato: `allocate_
//     maslow`/`consume_*` sao helpers chamados por ela, nao fases do dia.
