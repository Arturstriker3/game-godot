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
#include "sim/save_state.h"
#include "sim/sim_core.h"

#include <cmath>
#include <string>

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
	city.pop.savings = ogs::port_to_money(0.0);
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		city.pop.stratum_savings[stratum] = ogs::port_to_money(0.0);
	}
}

void fill_household_savings(ogs::City& city, double each) {
	city.pop.savings = ogs::port_to_money(each * ogs::kIncomeStrata);
	for (int stratum = 0; stratum < ogs::kIncomeStrata; ++stratum) {
		city.pop.stratum_savings[stratum] = ogs::port_to_money(each);
	}
}

std::string first_difference(const std::string& left,
		const std::string& right) {
	std::size_t line = 1;
	std::size_t begin_left = 0;
	std::size_t begin_right = 0;
	std::string previous;
	while (begin_left <= left.size() && begin_right <= right.size()) {
		std::size_t end_left = left.find('\n', begin_left);
		std::size_t end_right = right.find('\n', begin_right);
		if (end_left == std::string::npos) { end_left = left.size(); }
		if (end_right == std::string::npos) { end_right = right.size(); }
		const std::string left_line = left.substr(begin_left,
			end_left - begin_left);
		const std::string right_line = right.substr(begin_right,
			end_right - begin_right);
		if (left_line != right_line) {
			return "linha " + std::to_string(line) + "\n  contexto: "
				+ previous + "\n  antes: " + left_line
				+ "\n  depois: " + right_line;
		}
		previous = left_line;
		if (end_left == left.size() || end_right == right.size()) {
			break;
		}
		begin_left = end_left + 1;
		begin_right = end_right + 1;
		++line;
	}
	return "sem linha diferente (tamanho diverge)";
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
	city.service_cash = ogs::port_to_money(100.0);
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
	city.service_cash = ogs::port_to_money(0.0);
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
	CHECK(ogs::port_to_double(city.pop.savings) == Approx(1.0e9 * ogs::kIncomeStrata
		- project.capital).epsilon(1e-9));
}

TEST_CASE("FB b1: credito e' M1 contra divida, nunca dinheiro gratis") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	city.service_cash = ogs::port_to_money(0.0);
	city.firm_cash = ogs::port_to_money(0.0);
	clear_household_savings(city);
	city.firm_debt = ogs::Money{};
	const double before = world.core.money_total();
	ogs::ServiceCapexProject project = make_project();
	REQUIRE(world.core.service_investment_fund(city, project));
	REQUIRE(project.from_credit > 0.0);
	CHECK(project.from_cash + project.from_savings + project.from_credit
		== Approx(project.capital));
	// O unico dinheiro novo e' o M1 do emprestimo, coberto pela divida.
	CHECK(world.core.money_total() - before
		== Approx(project.from_credit));
	CHECK(ogs::port_to_double(city.firm_debt)
		== Approx(project.from_credit));
	CHECK(world.ws.bank_money_today == Approx(project.from_credit));
}

TEST_CASE("FB b1: EMA 30d da margem ignora receita invalida") {
	namespace inv = ogs::investment_endogenous;
	CHECK(inv::margin_sample(100.0, 50.0, 10.0, 5.0) == Approx(0.35));
	CHECK(std::isnan(inv::margin_sample(0.0, 1.0, 1.0, 1.0)));
	CHECK(std::isnan(inv::margin_sample(-1.0, 1.0, 1.0, 1.0)));
	CHECK(std::isnan(inv::margin_sample(100.0, -1.0, 0.0, 0.0)));
	const double nan = std::nan("");
	CHECK(std::isnan(inv::margin_sample(nan, 0.0, 0.0, 0.0)));
	// `ema_step` e' funcao PURA: nao semeia. Com current=0 e o alpha padrao
	// (1/30) o primeiro passo vale so' 0,20/30; quem semeia e' a integracao
	// (`service_investment_observe` grava a amostra direto quando
	// `service_margin_obs == 0`, exercitado no teste de semeadura abaixo).
	CHECK(inv::ema_step(0.0, 0.20) == Approx(0.20 / 30.0));
	// alpha 1 e' o caminho explicito para saltar direto no alvo.
	double ema = inv::ema_step(0.0, 0.20, 1.0);
	CHECK(ema == Approx(0.20));
	for (int day = 0; day < 300; ++day) {
		ema = inv::ema_step(ema, 0.10);
	}
	CHECK(ema == Approx(0.10).epsilon(0.01));
	// Amostra invalida mantem a memoria; alpha 1 salta; alpha 0 congela.
	CHECK(inv::ema_step(0.3, nan) == Approx(0.3));
	CHECK(inv::ema_step(0.3, 0.9, 1.0) == Approx(0.9));
	CHECK(inv::ema_step(0.3, 0.9, 0.0) == Approx(0.3));
	// current invalido adota a amostra (unico caso em que a funcao "semeia").
	CHECK(inv::ema_step(nan, 0.4) == Approx(0.4));
	// unmet share e s_L com bordas seguras.
	CHECK(inv::unmet_share(10.0, 100.0) == Approx(0.10));
	CHECK(inv::unmet_share(10.0, 0.0) == 0.0);
	CHECK(inv::unmet_share(-1.0, 100.0) == 0.0);
	CHECK(inv::labor_share(30.0, 100.0) == Approx(0.30));
	CHECK(std::isnan(inv::labor_share(10.0, 0.0)));
	CHECK(inv::labor_share_ok(0.30));
	CHECK_FALSE(inv::labor_share_ok(0.10));
	CHECK_FALSE(inv::labor_share_ok(0.99));
}

TEST_CASE("FB b1: integracao semeia a EMA na primeira observacao") {
	// A semeadura NAO mora em `ema_step` (funcao pura): mora no chamador.
	// Com `service_margin_obs == 0` a amostra entra inteira e so' depois o
	// alpha padrao (1/30) passa a valer.
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	ogs::ServiceBusiness business;
	business.id = 1;
	business.sector = 0;
	business.city = city.id;
	business.capacity = 10.0;
	business.jobs = 10.0;
	business.revenue = 100.0;
	business.wages = 30.0;
	business.input_cost = 5.0;
	business.service_cost = 5.0;
	world.ws.service_businesses.push_back(business);
	world.core.rebuild_service_indexes();
	city.service_margin_ema[0] = 0.0;
	city.service_margin_obs[0] = 0;
	world.core.service_investment_observe(city);
	CHECK(city.service_margin_ema[0] == Approx(0.60));
	CHECK(city.service_margin_obs[0] == 1);
	// Segunda observacao ja' usa o alpha padrao (amostra 0,80).
	world.ws.service_businesses[0].revenue = 200.0;
	world.core.service_investment_observe(city);
	CHECK(city.service_margin_ema[0]
		== Approx(0.60 + (0.80 - 0.60) / 30.0));
	CHECK(city.service_margin_obs[0] == 2);
}

TEST_CASE("FB b1: gatilho exige janela de observacoes, margem, unmet e teto") {
	namespace inv = ogs::investment_endogenous;
	using inv::Reject;
	const double ema = 0.15;
	const double unmet = 0.20;
	const double revenue = 100.0;
	const double s_l = 0.40;
	const int min_obs = ogs::kServiceInvestmentMinObs;
	CHECK(inv::entry_gate(ema, min_obs - 1, unmet, revenue, s_l, 1)
		== Reject::kNoData);
	CHECK(inv::entry_gate(ema, min_obs, unmet, revenue, s_l, 1)
		== Reject::kNone);
	// Margem abaixo do limiar do gatilho endogeno.
	CHECK(inv::entry_gate(ogs::kServiceInvestmentEntryMargin - 0.01, min_obs,
		unmet, revenue, s_l, 1) == Reject::kMarginLow);
	// Demanda insatisfeita abaixo do limiar declarado.
	CHECK(inv::entry_gate(ema, min_obs, ogs::kServiceInvestmentUnmetShare - 0.01,
		revenue, s_l, 1) == Reject::kUnmetLow);
	// Teto de 4 mantido (D-FB-10).
	CHECK(inv::entry_gate(ema, min_obs, unmet, revenue, s_l, 4)
		== Reject::kSectorCap);
	// Sem dado: receita zero, s_L fora da banda, NaN.
	CHECK(inv::entry_gate(ema, min_obs, unmet, 0.0, s_l, 1)
		== Reject::kNoData);
	CHECK(inv::entry_gate(ema, min_obs, unmet, revenue, 0.10, 1)
		== Reject::kNoData);
	CHECK(inv::entry_gate(std::nan(""), min_obs, unmet, revenue, s_l, 1)
		== Reject::kNoData);
}

TEST_CASE("FB b1: tamanho do projeto e orcamento mensal") {
	namespace inv = ogs::investment_endogenous;
	// clamp(unmet x 1,25, min_capacity, affordable)
	CHECK(inv::project_capacity(10.0, 5.0, 100.0) == Approx(12.5));
	CHECK(inv::project_capacity(1.0, 5.0, 100.0) == Approx(5.0));
	CHECK(inv::project_capacity(100.0, 5.0, 20.0) == Approx(20.0));
	CHECK(inv::project_capacity(100.0, 5.0, 4.0) == 0.0);
	CHECK(inv::project_capacity(std::nan(""), 5.0, 100.0) == 0.0);
	// B_city = retencao declarada x lucro positivo (D-FB-03).
	CHECK(inv::monthly_budget(1000.0)
		== Approx(1000.0 * ogs::kServiceInvestmentRetention));
	CHECK(inv::monthly_budget(-10.0) == 0.0);
	CHECK(inv::monthly_budget(std::nan("")) == 0.0);
	CHECK(inv::monthly_budget(1000.0, 0.3) == Approx(300.0));
}

TEST_CASE("FB b1: funding nunca cria dinheiro (soma fontes = capex)") {
	namespace inv = ogs::investment_endogenous;
	const double capital = 100.0;
	const inv::FundingPlan plan = inv::plan_funding(capital, 30.0, 40.0);
	CHECK(plan.cash == Approx(30.0));
	CHECK(plan.savings == Approx(40.0));
	CHECK(plan.credit == Approx(30.0));
	CHECK(plan.total() == Approx(capital));
	// Fontes acima do capital: capa no capex, sem sobra.
	const inv::FundingPlan oversupply = inv::plan_funding(10.0, 100.0, 100.0);
	CHECK(oversupply.cash == Approx(10.0));
	CHECK(oversupply.savings == Approx(0.0));
	CHECK(oversupply.credit == Approx(0.0));
	CHECK(oversupply.total() == Approx(10.0));
	// Entradas invalidas nunca inventam credito negativo.
	const inv::FundingPlan empty = inv::plan_funding(0.0, 10.0, 10.0);
	CHECK(empty.total() == 0.0);
	const inv::FundingPlan invalid = inv::plan_funding(std::nan(""), 10.0,
		10.0);
	CHECK(invalid.total() == 0.0);
}

TEST_CASE("FB b1: depreciacao decai capacidade e respeita piso") {
	namespace inv = ogs::investment_endogenous;
	const double monthly = ogs::kServiceInvestmentDepreciationService / 12.0;
	const inv::Depreciation paid = inv::depreciate(100.0, 200.0,
		ogs::kServiceInvestmentDepreciationService, 5.0, true);
	CHECK(paid.capacity == Approx(100.0 * (1.0 - monthly)));
	CHECK(paid.capital_left == Approx(200.0 * (1.0 - monthly)));
	CHECK(paid.writeoff == Approx(200.0 * monthly));
	// Sem caixa para manutencao: 2x a taxa no mes.
	const inv::Depreciation unpaid = inv::depreciate(100.0, 200.0,
		ogs::kServiceInvestmentDepreciationService, 5.0, false);
	CHECK(unpaid.capacity == Approx(100.0 * (1.0 - 2.0 * monthly)));
	// Piso: a capacidade nao cai abaixo de min_capacity por depreciacao.
	const inv::Depreciation floor = inv::depreciate(5.01, 1.0,
		ogs::kServiceInvestmentDepreciationService * 12.0, 5.0, false);
	CHECK(floor.capacity == Approx(5.0));
	// Entradas zeradas/negativas nao geram NaN.
	const inv::Depreciation zero = inv::depreciate(-1.0, -1.0, 0.04, 1.0,
		true);
	CHECK(zero.capacity == 0.0);
	CHECK(zero.capital_left == 0.0);
	CHECK(zero.writeoff == 0.0);
}

TEST_CASE("FB b1: saida corta capacidade e so' demite quando jobs apertam") {
	namespace inv = ogs::investment_endogenous;
	CHECK_FALSE(inv::should_shrink(5));
	CHECK(inv::should_shrink(6));
	// D-FB-09: o encolhimento corta CAPACIDADE e `jobs` em 10%/mes. Os
	// trabalhadores NAO caem na mesma proporcao (demissao proporcional foi
	// rejeitada): eles seguem empregados ate a capacidade de emprego cair
	// abaixo deles, quando `min(workers, jobs)` os demite.
	ogs::ServiceBusiness business;
	business.capacity = 100.0;
	business.jobs = 100.0;
	business.workers = 80.0;
	business.capital_left = 200.0;
	double released = inv::shrink_business(business);
	CHECK(business.capacity == Approx(90.0));
	CHECK(business.jobs == Approx(90.0));
	CHECK(business.workers == Approx(80.0));  // jobs 90 ainda cabe os 80
	CHECK(released == Approx(0.0));
	released = inv::shrink_business(business);
	CHECK(business.jobs == Approx(81.0));
	CHECK(business.workers == Approx(80.0));  // jobs 81 ainda cabe os 80
	CHECK(released == Approx(0.0));
	released = inv::shrink_business(business);
	CHECK(business.jobs == Approx(72.9));     // agora jobs < 80
	CHECK(business.workers == Approx(72.9));
	CHECK(released == Approx(7.1).epsilon(1e-9));
	// Workers acima de jobs caem para jobs mesmo sem capacidade restante.
	business.jobs = 0.0;
	business.workers = 10.0;
	CHECK(inv::shrink_business(business) == Approx(10.0));
	CHECK(business.workers == 0.0);
	CHECK_FALSE(inv::should_close(business.capacity, business.capital_left,
		5.0));
	CHECK(inv::should_close(4.9, 10.0, 5.0));
	CHECK(inv::should_close(100.0, 0.0, 5.0));
	CHECK(inv::should_close(std::nan(""), 10.0, 5.0));
}

TEST_CASE("FB b1: bordas de cidade sem banco, margem NaN e setor vazio") {
	namespace inv = ogs::investment_endogenous;
	// Sem banco: caixa e poupanca zerados -> o projeto fica na fila, nada de
	// credito inventado nem divida.
	ogs::test::PocketWorld no_bank(false);
	setup_service(no_bank);
	no_bank.core.set_investment_endogenous(true);
	ogs::City& city = no_bank.ws.cities[0];
	city.service_cash = ogs::port_to_money(0.0);
	city.firm_cash = ogs::port_to_money(0.0);
	clear_household_savings(city);
	const double before = no_bank.core.money_total();
	ogs::ServiceCapexProject project = make_project();
	CHECK_FALSE(no_bank.core.service_investment_fund(city, project));
	CHECK(project.status == ogs::ServiceCapexProject::kQueued);
	CHECK(no_bank.core.money_total() == Approx(before));
	CHECK(city.firm_debt == ogs::Money{});
	// Margem NaN: observacao nao atualiza a EMA nem as observacoes.
	ogs::ServiceBusiness flat;
	flat.id = 1;
	flat.sector = 0;
	flat.city = city.id;
	flat.capacity = 10.0;
	flat.jobs = 10.0;
	flat.revenue = 0.0;
	no_bank.ws.service_businesses.push_back(flat);
	no_bank.core.rebuild_service_indexes();
	city.service_margin_ema[0] = 0.33;
	city.service_margin_obs[0] = 7;
	no_bank.core.service_investment_observe(city);
	CHECK(city.service_margin_ema[0] == Approx(0.33));
	CHECK(city.service_margin_obs[0] == 7);
	// Setor vazio: nenhuma das rotinas divide por zero.
	no_bank.ws.service_sectors.clear();
	no_bank.core.rebuild_service_indexes();
	no_bank.core.service_investment_observe(city);
	no_bank.core.service_investment_daily(city);
	no_bank.core.service_investment_monthly(city);
	CHECK(inv::entry_gate(0.0, 0, 0.0, 0.0, 0.0, 0) == inv::Reject::kNoData);
}

TEST_CASE("FB b1: flag OFF e' inerte nas rotinas novas") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(false);
	ogs::City& city = world.ws.cities[0];
	city.service_margin_obs[0] = 3;
	city.service_profit_month = 1000.0;
	const double before = world.core.money_total();
	world.core.service_investment_observe(city);
	world.core.service_investment_daily(city);
	world.core.service_investment_monthly(city);
	CHECK(city.service_margin_obs[0] == 3);
	CHECK(city.service_profit_month == Approx(1000.0));
	CHECK(city.service_capex_queue.empty());
	CHECK(city.service_business_count == 0);
	CHECK(world.core.money_total() == Approx(before));
}

TEST_CASE("FB b1: fechamento mensal cria e conclui projeto do gatilho") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	ogs::ServiceBusiness business;
	business.id = 1;
	business.sector = 0;
	business.city = city.id;
	business.capacity = 10.0;
	business.jobs = 10.0;
	business.revenue = 100.0;
	business.wages = 30.0;
	business.input_cost = 5.0;
	business.service_cost = 5.0;
	world.ws.service_businesses.push_back(business);
	world.core.rebuild_service_indexes();
	city.service_margin_ema[0] = 0.20;
	city.service_margin_obs[0] = 30;
	city.service_profit_month = 1000.0;
	city.service_cash = ogs::port_to_money(1000.0);
	city.service_markets[0].demand = 100.0;
	city.service_markets[0].unmet = 50.0;
	const double before = world.core.money_total();
	world.core.service_investment_monthly(city);
	REQUIRE(city.service_capex_queue.size() == 1);
	CHECK(city.service_capex_queue[0].status
		== ogs::ServiceCapexProject::kBuilding);
	CHECK(city.service_investment_capex_total > 0.0);
	CHECK(world.core.money_total() == Approx(before));
	// A conclusao cria o ativo sem debitar caixa de novo.
	world.ws.day = city.service_capex_queue[0].ready_day;
	int businesses_before = 0;
	for (const ogs::ServiceBusiness& item : world.ws.service_businesses) {
		if (!item.bankrupt) {
			++businesses_before;
		}
	}
	world.core.service_investment_daily(city);
	CHECK(city.service_capex_queue.empty());
	int businesses_after = 0;
	for (const ogs::ServiceBusiness& item : world.ws.service_businesses) {
		if (!item.bankrupt) {
			++businesses_after;
		}
	}
	CHECK(businesses_after == businesses_before + 1);
	CHECK(world.core.money_total() == Approx(before));
}

TEST_CASE("FB b1: save/load roundtrip preserva o bloco investment ON") {
	ogs::test::PocketWorld source;
	setup_service(source);
	source.core.set_investment_endogenous(true);
	ogs::City& city = source.ws.cities[0];
	city.service_investment_day = 5;
	city.service_margin_ema[0] = 0.123;
	// O contador satura na janela declarada (o load normaliza para ela).
	city.service_margin_obs[0] = ogs::kServiceInvestmentMinObs;
	city.service_margin_last_day[0] = 5;
	city.service_depreciation_acc[0] = 7.5;
	city.service_capital_stock[0] = 100.0;
	city.service_shrinking[0] = true;
	city.service_shrink_months[0] = 6;
	city.service_profit_month = 42.0;
	city.service_investment_budget = 21.0;
	city.service_investment_cash_committed = 3.0;
	city.service_depreciation_month = 1.25;
	city.service_investment_capex_total = 20.0;
	city.service_investment_started = 1;
	city.service_investment_completed = 0;
	city.service_opens_today = 0;
	city.service_diag_margin_low[0] = 4;
	city.service_diag_no_land[0] = 2;
	source.ws.service_businesses.push_back(ogs::ServiceBusiness{});
	source.ws.service_businesses.back().id = 1;
	source.ws.service_businesses.back().sector = 0;
	source.ws.service_businesses.back().city = city.id;
	source.ws.service_businesses.back().capacity = 10.0;
	source.ws.service_businesses.back().jobs = 10.0;
	// Nome estavel: o load migra seed 0 para um hash (save antigo); usar um
	// valor nao nulo mantem o round-trip do documento exato.
	source.ws.service_businesses.back().name_seed = 123456789ULL;
	source.core.rebuild_service_indexes();
	ogs::ServiceCapexProject project = make_project();
	project.status = ogs::ServiceCapexProject::kBuilding;
	project.ready_day = 30;
	project.from_savings = 20.0;
	project.funding_source = ogs::ServiceCapexProject::kFundingSavings;
	city.service_capex_queue.push_back(project);
	const std::string before = ogs::save::dump_json(
		ogs::save::to_value(source.ws, source.core));

	ogs::test::PocketWorld target;
	target.core.set_investment_endogenous(true);
	ogs::save::from_value(target.ws, target.core,
		ogs::save::to_value(source.ws, source.core));
	const ogs::City& loaded = target.ws.cities[0];
	CHECK(loaded.service_investment_day == 5);
	CHECK(loaded.service_margin_ema[0] == Approx(0.123));
	CHECK(loaded.service_margin_obs[0] == ogs::kServiceInvestmentMinObs);
	CHECK(loaded.service_depreciation_acc[0] == Approx(7.5));
	CHECK(loaded.service_capital_stock[0] == Approx(100.0));
	CHECK(loaded.service_shrinking[0]);
	CHECK(loaded.service_shrink_months[0] == 6);
	CHECK(loaded.service_profit_month == Approx(42.0));
	CHECK(loaded.service_investment_budget == Approx(21.0));
	CHECK(loaded.service_diag_margin_low[0] == 4);
	REQUIRE(loaded.service_capex_queue.size() == 1);
	CHECK(loaded.service_capex_queue[0].ready_day == 30);
	CHECK(loaded.service_capex_queue[0].from_savings == Approx(20.0));
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK_MESSAGE(after == before, first_difference(before, after));
}

TEST_CASE("FB b1: fechamento nao apaga a divida do tomador") {
	ogs::test::PocketWorld world;
	setup_service(world);
	world.core.set_investment_endogenous(true);
	ogs::City& city = world.ws.cities[0];
	city.firm_debt = ogs::port_to_money(50.0);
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
	CHECK(city.firm_debt == ogs::port_to_money(50.0));
}
