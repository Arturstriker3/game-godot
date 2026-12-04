// FB b1 (rework.investment_endogenous) - investimento endogeno em SERVICOS.
//
// Cobre o assert obrigatorio da ressalva QA t16 (salario <= receita + caixa
// no pagamento da folha de servicos) e a conservacao do funding:
//   a) as fontes somam exatamente o capex (caixa/poupanca/credito);
//   b) caixa e poupanca NAO criam dinheiro (money_total constante);
//   c) credito cria M1 contra divida: o aumento de money_total e' o emprestimo
//      e `firm_debt` sobe na mesma medida (nada de dinheiro gratis);
//   d) o fechamento nao apaga a divida do tomador (o C6 resolve depois).
//
// Os numeros abaixo sao o fixture do teste, nao dado de simulacao. O mundo de
// bolso nao carrega servicos: o teste monta o setor minimo no proprio teste.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/bank.h"
#include "sim/investment_endogenous.h"
#include "sim/sim_core.h"

#include <cmath>

using doctest::Approx;

namespace {

void setup_service(ogs::test::PocketWorld& world) {
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	ogs::ServiceSector& definition = world.ws.service_sectors[0];
	definition.id = "basic_services";
	definition.name_pt = "Servicos basicos";
	definition.name_en = "Basic services";
	definition.name_es = "Servicios basicos";
	definition.price = 1.0;
	definition.jobs_per_unit = 1.0;
	definition.capital_per_unit = 2.0;
	definition.min_capacity = 1.0;
	world.core.rebuild_service_indexes();
}

ogs::ServiceCapexProject make_project(double capital = 20.0) {
	ogs::ServiceCapexProject project;
	project.sector = 0;
	project.capacity = capital / 2.0;
	project.capital = capital;
	project.created_day = 0;
	project.status = ogs::ServiceCapexProject::kQueued;
	return project;
}

void clear_household_savings(ogs::City& city) {
	city.pop.savings = 0.0;
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		city.pop.stratum_savings[stratum] = 0.0;
	}
}

void fill_household_savings(ogs::City& city, double each) {
	city.pop.savings = each * ogs::kIncomeStrata;
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		city.pop.stratum_savings[stratum] = each;
	}
}

}  // namespace

TEST_CASE("FB b1: assert t16 aceita folha coberta por receita + caixa") {
	using ogs::investment_endogenous::wage_headroom;
	using ogs::investment_endogenous::wage_within_revenue_cash;
	// Coberto: receita de ontem + caixa >= folha.
	CHECK(wage_within_revenue_cash(100.0, 80.0, 40.0));
	CHECK(wage_headroom(100.0, 80.0, 40.0) == Approx(20.0));
	// Exatamente no limite.
	CHECK(wage_within_revenue_cash(100.0, 60.0, 40.0));
	// Estouro: a folha passa da receita + caixa.
	CHECK_FALSE(wage_within_revenue_cash(100.0, 30.0, 40.0));
	CHECK(wage_headroom(100.0, 30.0, 40.0) == Approx(-30.0));
	// Nan/inf nunca passam (o assert e' de finitude).
	const double nan = std::nan("");
	CHECK_FALSE(wage_within_revenue_cash(nan, 10.0, 10.0));
	CHECK_FALSE(wage_within_revenue_cash(1.0, nan, 10.0));
	// Caixa/receita negativos nao viram credito.
	CHECK(wage_within_revenue_cash(0.0, -10.0, -10.0));
}

TEST_CASE("FB b1: funding soma as fontes e nao cria dinheiro do caixa") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	clear_household_savings(city);
	city.service_cash = 100.0;
	const double before = world.core.money_total();
	ogs::ServiceCapexProject project = make_project();
	REQUIRE(world.core.service_investment_fund(city, project));
	CHECK(project.from_cash == Approx(project.capital));
	CHECK(project.from_savings == Approx(0.0));
	CHECK(project.from_credit == Approx(0.0));
	CHECK(project.from_cash + project.from_savings + project.from_credit
		== Approx(project.capital));
	// Caixa do proprio setor: nenhuma moeda nasce/destroi.
	CHECK(world.core.money_total() == Approx(before));
	CHECK(project.status == ogs::ServiceCapexProject::kBuilding);
	CHECK(project.ready_day == ogs::kServiceInvestmentBuildDays);
	CHECK(city.service_investment_capex_total == Approx(project.capital));
}

TEST_CASE("FB b1: funding de poupanca move savings->service sem criar dinheiro") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	city.service_cash = 0.0;
	fill_household_savings(city, 1.0e9);
	const double before = world.core.money_total();
	ogs::ServiceCapexProject project = make_project();
	REQUIRE(world.core.service_investment_fund(city, project));
	CHECK(project.from_cash == Approx(0.0));
	CHECK(project.from_savings == Approx(project.capital));
	CHECK(project.from_credit == Approx(0.0));
	CHECK(project.from_cash + project.from_savings + project.from_credit
		== Approx(project.capital));
	CHECK(world.core.money_total() == Approx(before));
	CHECK(city.pop.savings == Approx(1.0e9 * ogs::kIncomeStrata
		- project.capital).epsilon(1e-9));
}

TEST_CASE("FB b1: credito e' M1 contra divida, nunca dinheiro gratis") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	city.service_cash = 0.0;
	city.firm_cash = 0.0;
	clear_household_savings(city);
	city.firm_debt = 0.0;
	const double before = world.core.money_total();
	ogs::ServiceCapexProject project = make_project();
	REQUIRE(world.core.service_investment_fund(city, project));
	REQUIRE(project.from_credit > 0.0);
	CHECK(project.from_cash + project.from_savings + project.from_credit
		== Approx(project.capital));
	// O unico dinheiro novo e' o M1 do emprestimo, coberto pela divida.
	CHECK(world.core.money_total() - before
		== Approx(project.from_credit));
	CHECK(city.firm_debt == Approx(project.from_credit));
	CHECK(world.ws.bank_money_today == Approx(project.from_credit));
}

TEST_CASE("FB b1: fechamento nao apaga a divida do tomador") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	city.firm_debt = 50.0;
	ogs::ServiceBusiness business;
	business.id = 1;
	business.sector = 0;
	business.city = city.id;
	business.capacity = 0.5;
	business.jobs = 0.5;
	business.capital = 10.0;
	business.capital_left = 10.0;
	world.ws.service_businesses.push_back(business);
	world.core.rebuild_service_indexes();
	world.core.service_close(world.ws.service_businesses.back());
	CHECK(world.ws.service_businesses.back().bankrupt);
	// A divida segue com o tomador; o C6 e' quem provisiona/renegocia.
	CHECK(city.firm_debt == Approx(50.0));
}
