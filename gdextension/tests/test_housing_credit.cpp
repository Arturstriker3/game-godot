// R7.3 etapa 2 - perfil hipotecario no modulo unico de credito
// (docs/economy/housing_r7.md secao 5.1/5.2/5.4).
//
// Testes C++ puros sobre a fixture sintetica `housing_1c` (1 cidade HOUSE,
// 1 nacao AAA). Os numeros existem SO como andaime de teste: cobrem a origem
// via `lend_housing`/`choose_credit_bank` (LTV e premio por rating, M1
// registrado, entrada soma-zero), o cronograma diario (juros primeiro,
// principal destroi M1, divida fecha exata em ticks), a identidade de claims
// com grupo+hipoteca no mesmo banco, a parcela respeitando a reserva, as
// recusas por motivo, a flag OFF e o round-trip do save v50.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/balance.h"
#include "sim/bank.h"
#include "sim/bank_crisis.h"
#include "sim/deposit.h"
#include "sim/housing.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void setup_credit_base(ogs::test::BlockWorld& world, bool with_bank = true) {
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	const std::size_t index = world.city_index("HOUSE");
	world.ws.land.resize(world.ws.cities.size());
	world.ws.city_gov.resize(world.ws.cities.size());
	pop.strata_ready = true;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_people[s] = 100.0;
		pop.stratum_net_income[s] = 4000.0;
		pop.informal_labor_share[s] = 0.0;
		pop.stratum_credit_history[s] = 0.5;
		pop.stratum_savings[s] = ogs::port_to_money(0.0);
		pop.stratum_debt[s] = ogs::Money{};
		pop.stratum_tenure[s][ogs::TENURE_OWN] = 1.0;
		pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		pop.stratum_tenure[s][ogs::TENURE_INFORMAL] = 0.0;
		pop.stratum_mortgage_paid[s] = 0.0;
		pop.stratum_mortgage_bill[s] = 0.0;
	}
	pop.disposable = ogs::port_to_money(12000.0);
	pop.need = 0.3;
	pop.food_spend = ogs::port_to_money(9.0);
	world.ws.food_products.clear();
	world.ws.food_factors.clear();
	world.ws.food_products.push_back(0);
	world.ws.food_factors.push_back(1.0);
	pop.desired_by_category.assign(world.ws.food_products.size(), 0.0);
	pop.consumed_by_category.assign(world.ws.food_products.size(), 0.0);
	world.ws.housing_rating = true;
	world.ws.housing_market = true;
	world.ws.housing_credit = true;
	// Somente Q0 aluga (Q1..Q4 sao proprietarios) por default.
	pop.stratum_tenure[0][ogs::TENURE_OWN] = 0.0;
	pop.stratum_tenure[0][ogs::TENURE_RENT] = 1.0;
	ogs::CityHousing& house = world.ws.housing[index];
	for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
		house.owner_share[owner] = 0.0;
	}
	house.owner_share[ogs::OWNER_FIRM] = 1.0;
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		double tier_total = 0.0;
		for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
			tier_total += house.units[density][tier];
		}
		for (int owner = 0; owner < ogs::OWNER_COUNT; ++owner) {
			house.owner_units[tier][owner] = 0.0;
		}
		house.owner_units[tier][ogs::OWNER_FIRM] = tier_total;
	}
	house.housing_loans.clear();
	for (int rating = 0; rating < 5; ++rating) {
		house.credit_grants_by_rating[rating] = 0;
	}
	for (int reason = 0; reason < ogs::HOUSING_LOAN_REFUSAL_COUNT; ++reason) {
		house.credit_refusals[reason] = 0;
	}
	house.credit_down_payments = ogs::Money{};
	house.credit_principal_created = ogs::Money{};
	house.credit_interest_paid = ogs::Money{};
	house.credit_principal_paid = ogs::Money{};
	house.credit_arrears_added = ogs::Money{};
	for (int s = 0; s < 5; ++s) {
		house.last_purchase_day[s] = -1;
	}
	house.credit_day = -1;
	house.credit_today = 0;
	house.service_day = -1;
	for (int s = 0; s < 5; ++s) {
		house.credit_default_day[s] = -1;
	}
	house.credit_defaults = 0;
	house.credit_repossessions = 0;
	house.credit_repossessed_units = 0.0;
	house.reo_resales = 0;
	house.reo_auctions = 0;
	house.reo_rent_to_bank = ogs::Money{};
	house.reo_sale_proceeds = ogs::Money{};
	if (with_bank) {
		ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
			ogs::bank::kRolePublic);
		bank.name = "AAA Public Bank";
		bank.name_status = "present";
		bank.share = 1.0;
		// Carteira corporativa existente: a exposicao hipotecaria de 30% da
		// carteira precisa de uma base sobre a qual incidir.
		bank.loans = ogs::port_to_money(1000000.0);
		bank.arrears = 0.0;
		bank.writeoffs = 0.0;
		bank.defaults = 0;
		bank.reo_units.clear();
		bank.reo_since_day.clear();
		bank.reo_book_value = ogs::Money{};
	}
}

void enable_claims_mode(ogs::test::BlockWorld& world) {
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
	world.ws.banks_rework.protected_food_months = 0.0;
}

ogs::Bank& present_bank(ogs::test::BlockWorld& world) {
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.name = "AAA Public Bank";
	bank.name_status = "present";
	bank.share = 1.0;
	return bank;
}

void originate_stratum0(ogs::test::BlockWorld& world) {
	ogs::Pop& pop = world.city("HOUSE").pop;
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	world.ws.day = 0;
	ogs::bank::originate_housing_month(world.ws, world.core,
		world.city_index("HOUSE"));
}

// Forca o calote no proximo servico diario: deixa o contrato a um dia do
// default_days da politica e zera a poupanca do quintil (sem pagamento).
void force_default_next_service(ogs::test::BlockWorld& world,
		std::int64_t* money_before_service = nullptr) {
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	const int default_days = ogs::bank::policy(world.ws).default_days;
	for (ogs::CityHousingLoan& loan : house.housing_loans) {
		if (loan.state != ogs::HOUSING_LOAN_REPOSSESSED) {
			loan.days_overdue = std::max(0, default_days - 1);
		}
	}
	ogs::Pop& pop = world.city("HOUSE").pop;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_savings[s] = ogs::Money{};
	}
	pop.savings = ogs::household_savings_sum(pop);
	if (money_before_service != nullptr) {
		*money_before_service = world.core.money_total_ticks();
	}
	world.ws.day += 1;
	ogs::Money delta{};
	ogs::bank::service_housing_loans_city(world.ws, world.core, index,
		&delta);
}

int refusal_count(const ogs::CityHousing& house, int reason) {
	return house.credit_refusals[reason];
}

double price_for_tier(const ogs::test::BlockWorld& world, int tier) {
	const std::size_t index = world.city_index("HOUSE");
	const ogs::housing::HousingMarketMetrics m =
		ogs::housing::market_metrics(world.ws, index);
	if (!m.valid) {
		return 0.0;
	}
	return m.price[std::clamp(tier, 0, ogs::TIER_COUNT - 1)];
}

void inject_contract(ogs::test::BlockWorld& world, const std::string& id,
		int stratum, ogs::Money principal, double rate) {
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::City& city = world.city("HOUSE");
	ogs::Bank& bank = present_bank(world);
	ogs::CityHousingLoan loan;
	loan.id = id;
	loan.bank_id = bank.id;
	loan.stratum = stratum;
	loan.tier = 0;
	loan.density = 0;
	loan.units = 1.0;
	loan.principal = principal;
	loan.arrears = ogs::Money{};
	loan.rate = rate;
	loan.term_days = ogs::kMortgageTermDays;
	loan.days_overdue = 0;
	loan.state = ogs::HOUSING_LOAN_ACTIVE;
	loan.interest_carry = 0;
	house.housing_loans.push_back(loan);
	std::sort(house.housing_loans.begin(), house.housing_loans.end(),
		[](const ogs::CityHousingLoan& a, const ogs::CityHousingLoan& b) {
			return a.id < b.id;
		});
	bank.loans += principal;
	bank.deposits += principal;
	city.pop.stratum_debt[stratum] += principal;
}

}  // namespace

TEST_CASE("moradia R7.3 credito: tabela LTV e premio por rating") {
	CHECK(ogs::bank::housing_ltv_max("A") == Approx(0.90));
	CHECK(ogs::bank::housing_ltv_max("BBB") == Approx(0.80));
	CHECK(ogs::bank::housing_ltv_max("BB") == Approx(0.70));
	CHECK(ogs::bank::housing_ltv_max("B") == Approx(0.60));
	CHECK(ogs::bank::housing_ltv_max("CCC") == Approx(0.40));
	CHECK(ogs::bank::housing_ltv_max("desconhecido") == Approx(0.0));
	CHECK(ogs::bank::housing_rate_premium("A") == Approx(0.00));
	CHECK(ogs::bank::housing_rate_premium("BBB") == Approx(0.01));
	CHECK(ogs::bank::housing_rate_premium("BB") == Approx(0.02));
	CHECK(ogs::bank::housing_rate_premium("B") == Approx(0.03));
	CHECK(ogs::bank::housing_rate_premium("CCC") == Approx(0.05));
}

TEST_CASE("moradia R7.3 credito: origem conserva ticks, registra M1 e move posse") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	ogs::CityHousing& house = world.ws.housing[index];
	pop.stratum_savings[0] = ogs::port_to_money(100000.0);
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::housing::CreditRating rating =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	REQUIRE(rating.valid);
	CHECK(rating.rating == "BB");
	const double price = price_for_tier(world, 0);
	REQUIRE(price > 0.0);
	const ogs::Money principal_expected = ogs::port_to_money(
		price * ogs::bank::housing_ltv_max(rating.rating));
	const ogs::Money down_expected = ogs::port_to_money(
		price * (1.0 - ogs::bank::housing_ltv_max(rating.rating)));

	const std::int64_t money_before = world.core.money_total_ticks();
	const ogs::Money bank_loans_before = present_bank(world).loans;
	const ogs::Money bank_deposits_before = present_bank(world).deposits;
	const double bank_money_before = world.ws.bank_money_today;
	const ogs::Money savings_before = pop.stratum_savings[0];
	const double firm_before = ogs::port_to_double(city.firm_cash);
	const double firm_sub_before = ogs::port_to_double(city.firm_sub);
	const double private_before = ogs::port_to_double(city.private_cash);

	REQUIRE(ogs::bank::originate_housing_month(
		world.ws, world.core, index) == 1);
	REQUIRE(house.housing_loans.size() == 1);
	const ogs::CityHousingLoan& loan = house.housing_loans[0];
	CHECK(loan.id == "HMG-HOUSE-0-0");
	CHECK(loan.bank_id == present_bank(world).id);
	CHECK(loan.stratum == 0);
	CHECK(loan.tier == 0);
	CHECK(loan.units == Approx(1.0));
	CHECK(loan.principal == principal_expected);
	CHECK(loan.principal.ticks > 0);
	CHECK(loan.arrears.ticks == 0);
	CHECK(loan.rate == Approx(ogs::bank::offer_rate(world.ws,
		present_bank(world)) + ogs::bank::housing_rate_premium("BB")));
	CHECK(loan.term_days == ogs::kMortgageTermDays);
	CHECK(loan.days_overdue == 0);
	CHECK(loan.state == ogs::HOUSING_LOAN_ACTIVE);
	CHECK(loan.interest_carry == 0);

	// M1 criado = registrado; o principal sai do banco e vai ao vendedor pelo
	// MESMO Money; a entrada sai da poupanca e credita o vendedor (soma-zero).
	CHECK(present_bank(world).loans - bank_loans_before
		== principal_expected);
	CHECK(present_bank(world).deposits - bank_deposits_before
		== principal_expected);
	CHECK(ogs::Money::from_units_double(world.ws.bank_money_today).ticks
		- ogs::Money::from_units_double(bank_money_before).ticks
		== principal_expected.ticks);
	CHECK(savings_before - pop.stratum_savings[0] == down_expected);
	CHECK(pop.stratum_savings[0]
		== ogs::port_to_money(100000.0) - down_expected);
	CHECK(world.core.money_total_ticks() - money_before
		== principal_expected.ticks);
	const double firm_after = ogs::port_to_double(city.firm_cash)
		- firm_before + (ogs::port_to_double(city.firm_sub) - firm_sub_before)
		+ (ogs::port_to_double(city.private_cash) - private_before);
	CHECK(firm_after == Approx(ogs::port_to_double(
		down_expected + principal_expected)));
	// Lado tomador e posse/tenure.
	CHECK(pop.stratum_debt[0] == principal_expected);
	CHECK(house.owner_units[0][ogs::OWNER_FIRM] == Approx(99.0));
	CHECK(house.owner_units[0][ogs::OWNER_HOUSEHOLD] == Approx(1.0));
	CHECK(house.owner_share[ogs::OWNER_HOUSEHOLD] > 0.0);
	CHECK(pop.stratum_tenure[0][ogs::TENURE_OWN] > 0.0);
	CHECK(pop.stratum_tenure[0][ogs::TENURE_RENT] < 1.0);
	CHECK(house.credit_grants_by_rating[2] == 1);
	CHECK(house.credit_down_payments == down_expected);
	CHECK(house.credit_principal_created == principal_expected);
	CHECK(house.credit_day == world.ws.day);
	CHECK(house.credit_today == 1);
	CHECK(house.last_purchase_day[0] == world.ws.day);
}

TEST_CASE("moradia R7.3 credito: LTV/entrada/premio aplicados por rating no contrato") {
	struct Case {
		int stratum;
		const char* rating;
		double income;
		double informal;
		double history;
	};
	const Case cases[] = {
		{4, "A", 4800.0, 0.0, 1.0},
		{3, "BBB", 4800.0, 0.0, 0.25},
		{1, "BB", 1200.0, 0.0, 0.5},
		{1, "B", 0.0, 0.0, 0.5},
		{0, "CCC", 0.0, 1.0, 0.0},
	};
	for (const Case& item : cases) {
		CAPTURE(item.rating);
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		ogs::Pop& pop = world.city("HOUSE").pop;
		for (int s = 0; s < ogs::kIncomeStrata; ++s) {
			pop.stratum_tenure[s][ogs::TENURE_OWN] = 1.0;
			pop.stratum_tenure[s][ogs::TENURE_RENT] = 0.0;
		}
		pop.stratum_tenure[item.stratum][ogs::TENURE_OWN] = 0.0;
		pop.stratum_tenure[item.stratum][ogs::TENURE_RENT] = 1.0;
		pop.stratum_net_income[item.stratum] = item.income;
		pop.informal_labor_share[item.stratum] = item.informal;
		pop.stratum_credit_history[item.stratum] = item.history;
		pop.stratum_savings[item.stratum] = ogs::port_to_money(1000000.0);
		pop.savings = ogs::household_savings_sum(pop);
		const std::size_t index = world.city_index("HOUSE");
		const ogs::housing::CreditRating rating =
			ogs::housing::credit_rating(world.ws, world.core, index,
				item.stratum);
		REQUIRE(rating.valid);
		CHECK(rating.rating == item.rating);
		const double ltv = ogs::bank::housing_ltv_max(item.rating);
		const double premium = ogs::bank::housing_rate_premium(item.rating);
		const int tier = std::clamp(
			ogs::kHousingTierOfQuintil[item.stratum], 0,
			ogs::TIER_COUNT - 1);
		const double price = price_for_tier(world, tier);
		const ogs::Money principal_expected =
			ogs::port_to_money(price * ltv);
		const ogs::Money down_expected =
			ogs::port_to_money(price * (1.0 - ltv));
		REQUIRE(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 1);
		const ogs::CityHousing& house = world.ws.housing[index];
		REQUIRE(house.housing_loans.size() == 1);
		const ogs::CityHousingLoan& loan = house.housing_loans[0];
		CHECK(loan.principal == principal_expected);
		CHECK(house.credit_down_payments == down_expected);
		CHECK(loan.rate == Approx(ogs::bank::offer_rate(world.ws,
			present_bank(world)) + premium));
		const std::string rating_name(item.rating);
		const int expected_index = rating_name == "A" ? 0
			: rating_name == "BBB" ? 1
			: rating_name == "BB" ? 2
			: rating_name == "B" ? 3 : 4;
		CHECK(house.credit_grants_by_rating[expected_index] == 1);
		CHECK(pop.stratum_debt[item.stratum] == principal_expected);
	}
}

TEST_CASE("moradia R7.3 credito: cronograma paga juros primeiro, destroi M1 e fecha exato") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Bank& bank = present_bank(world);
	bank.loans = ogs::Money{};
	bank.deposits = ogs::Money{};
	bank.arrears = 0.0;
	bank.cash = ogs::port_to_money(50.0);
	bank.interest_income = 0.0;
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = city.pop;
	// Renda mensal por domicilio = 4000*30/40 = 3000; parcela_max =
	// 0.30*3000/30 = 30/dia. Principal 90 -> some em poucos dias.
	const ogs::Money principal = ogs::port_to_money(90.0);
	const double rate = 0.073;  // ~20% de juro no ano? nao: 7.3% a.a.
	inject_contract(world, "HMG-HOUSE-0-0", 0, principal, rate);
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	const std::int64_t money_initial = world.core.money_total_ticks();
	ogs::Money burned_total{};
	ogs::Money paid_total{};
	int days = 0;
	const ogs::Money carry_expected_day1 = [&]() {
		ogs::MoneyCarry carry;
		carry.residual = 0;
		return carry.accrue(principal, rate);
	}();
	CHECK(carry_expected_day1.ticks > 0);
	while (!house.housing_loans.empty() && days < 100) {
		++days;
		world.ws.day += 1;
		ogs::Money delta{};
		REQUIRE(ogs::bank::service_housing_loans_city(
			world.ws, world.core, index, &delta));
		world.ws.bank_money_today += ogs::port_to_double(delta);
		burned_total += -delta;
		paid_total += ogs::port_to_money(
			pop.stratum_mortgage_paid[0]);
		if (days == 1) {
			// Juros primeiro: o juro do dia foi integralmente pago antes de
			// qualquer amortizacao de principal.
			CHECK(house.credit_interest_paid == carry_expected_day1);
			CHECK(house.credit_principal_paid.ticks
				== ogs::port_to_money(30.0).ticks
					- carry_expected_day1.ticks);
			CHECK(house.housing_loans.size() == 1);
			CHECK(house.housing_loans[0].principal.ticks
				< principal.ticks);
			CHECK(bank.deposits.ticks == principal.ticks
				- ogs::port_to_money(30.0).ticks);
		}
	}
	REQUIRE(days > 1);
	REQUIRE(days < 100);
	CHECK(house.housing_loans.empty());
	CHECK(bank.loans.ticks == 0);
	// O principal foi amortizado exatamente (soma em ticks, sem residuo).
	CHECK(house.credit_principal_paid.ticks == principal.ticks);
	CHECK(house.credit_interest_paid.ticks > 0);
	CHECK(bank.arrears == Approx(0.0));
	CHECK(pop.stratum_debt[0].ticks == 0);
	// M1 destruido = queima nos depositos; o resto do pagamento vai ao caixa
	// do banco sem criar/destruir dinheiro (money_total cai so o queimado).
	CHECK(world.core.money_total_ticks() - money_initial
		== -burned_total.ticks);
	CHECK(ogs::Money::from_units_double(world.ws.bank_money_today).ticks
		== -burned_total.ticks);
	CHECK(bank.deposits.ticks == 0);
	CHECK(bank.interest_income == Approx(
		ogs::port_to_double(house.credit_interest_paid)));
	CHECK(paid_total.ticks
		== principal.ticks + house.credit_interest_paid.ticks);
}

TEST_CASE("moradia R7.3 credito: parcela respeita poupanca acima da reserva e rateia por maior-resto") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Bank& bank = present_bank(world);
	bank.loans = ogs::Money{};
	bank.deposits = ogs::Money{};
	bank.arrears = 0.0;
	bank.cash = ogs::Money{};
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = city.pop;
	const ogs::Money principal = ogs::port_to_money(1000.0);
	const double rate = 0.0365;
	inject_contract(world, "HMG-HOUSE-0-0", 0, principal, rate);
	const ogs::Money reserve = ogs::port_to_money(
		ogs::housing::household_cushion_target(world.ws, world.core,
			index, 0));
	REQUIRE(reserve.ticks > 0);
	// Poupanca = reserva + 3,5 unidades: a parcela (30/dia) nao cabe, o
	// pagamento e' limitado pela sobra acima da reserva.
	const ogs::Money extra = ogs::port_to_money(3.5);
	pop.stratum_savings[0] = reserve + extra;
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::Money accrued = [&]() {
		ogs::MoneyCarry carry;
		carry.residual = 0;
		return carry.accrue(principal, rate);
	}();
	world.ws.day = 1;
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	// A reserva fica intocada em ticks; pagou exatamente a sobra.
	CHECK(pop.stratum_savings[0] == reserve);
	REQUIRE(house.housing_loans.size() == 1);
	const ogs::CityHousingLoan& loan = house.housing_loans[0];
	CHECK(loan.days_overdue == 1);
	CHECK(loan.state == ogs::HOUSING_LOAN_DELINQUENT);
	CHECK(loan.arrears.ticks > 0);
	CHECK(house.credit_principal_paid + house.credit_interest_paid == extra);
	// Ordem juros primeiro: o juro devido (accrued) saiu antes do principal.
	const ogs::Money pay_interest = std::min(extra, accrued);
	CHECK(house.credit_interest_paid == pay_interest);
	CHECK(house.credit_principal_paid == extra - pay_interest);
	CHECK(loan.principal + loan.arrears
		== principal + accrued - extra);
	CHECK(bank.arrears == Approx(ogs::port_to_double(loan.arrears)));

	// Dois contratos no mesmo quintil: o pagamento disponivel e' rateado por
	// maior-resto (soma exata) e cada um fica limitado a sua parcela devida.
	ogs::test::BlockWorld multi("housing_1c.json");
	setup_credit_base(multi, false);
	const std::size_t midx = multi.city_index("HOUSE");
	ogs::Bank& mbank = present_bank(multi);
	mbank.loans = ogs::Money{};
	mbank.deposits = ogs::Money{};
	mbank.arrears = 0.0;
	mbank.cash = ogs::Money{};
	ogs::Pop& mpop = multi.city("HOUSE").pop;
	mpop.stratum_net_income[0] = 4000.0;
	inject_contract(multi, "HMG-HOUSE-0-001", 0,
		ogs::port_to_money(1000.0), rate);
	inject_contract(multi, "HMG-HOUSE-0-002", 0,
		ogs::port_to_money(500.0), rate);
	const ogs::Money mreserve = ogs::port_to_money(
		ogs::housing::household_cushion_target(multi.ws, multi.core,
			midx, 0));
	// Sobra 15 (due total 60: 30+30): rateio 50/50 => cada um paga 7,5.
	const ogs::Money mextra = ogs::port_to_money(15.0);
	mpop.stratum_savings[0] = mreserve + mextra;
	mpop.savings = ogs::household_savings_sum(mpop);
	multi.ws.day = 1;
	ogs::Money mdelta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		multi.ws, multi.core, midx, &mdelta));
	CHECK(mpop.stratum_savings[0] == mreserve);
	CHECK(multi.ws.housing[midx].credit_principal_paid
		+ multi.ws.housing[midx].credit_interest_paid == mextra);
	CHECK(multi.ws.housing[midx].housing_loans.size() == 2);
	const ogs::Money p1 = multi.ws.housing[midx].housing_loans[0].principal;
	const ogs::Money p2 = multi.ws.housing[midx].housing_loans[1].principal;
	CHECK(p1.ticks < ogs::port_to_money(1000.0).ticks);
	CHECK(p2.ticks < ogs::port_to_money(500.0).ticks);
}

TEST_CASE("moradia R7.3 credito: recusas contadas por motivo") {
	// rating (sem dado honesto no quintil -> rating invalido)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		world.city("HOUSE").pop.strata_ready = false;
		world.city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, world.city_index("HOUSE")) == 0);
		const ogs::CityHousing& house =
			world.ws.housing[world.city_index("HOUSE")];
		CHECK(refusal_count(house, ogs::HOUSING_LOAN_REFUSAL_RATING) == 1);
		CHECK(house.housing_loans.empty());
	}
	// entrada (poupanca nao cobre entrada + colchao)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		ogs::Pop& pop = world.city("HOUSE").pop;
		const ogs::housing::CreditRating rating =
			ogs::housing::credit_rating(world.ws, world.core, index, 0);
		REQUIRE(rating.valid);
		const double price = price_for_tier(world, 0);
		const ogs::Money down = ogs::port_to_money(price
			* (1.0 - ogs::bank::housing_ltv_max(rating.rating)));
		const ogs::Money cushion = ogs::port_to_money(
			ogs::housing::household_cushion_target(world.ws, world.core,
				index, 0));
		pop.stratum_savings[0] = down + cushion - ogs::Money::from_ticks(1);
		pop.savings = ogs::household_savings_sum(pop);
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		const ogs::CityHousing& house = world.ws.housing[index];
		CHECK(refusal_count(house,
			ogs::HOUSING_LOAN_REFUSAL_DOWN_PAYMENT) == 1);
		CHECK(house.housing_loans.empty());
	}
	// limite (cap por nacao/dia)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		ogs::Pop& pop = world.city("HOUSE").pop;
		pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
		pop.savings = ogs::household_savings_sum(pop);
		world.ws.bank_housing_credit_max_per_nation_day = 1;
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 1);
		// Segundo comprador no mesmo dia: o cap por nacao/dia barra.
		pop.stratum_tenure[1][ogs::TENURE_OWN] = 0.0;
		pop.stratum_tenure[1][ogs::TENURE_RENT] = 1.0;
		pop.stratum_savings[1] = ogs::port_to_money(1000000.0);
		pop.savings = ogs::household_savings_sum(pop);
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		const ogs::CityHousing& house = world.ws.housing[index];
		CHECK(refusal_count(house, ogs::HOUSING_LOAN_REFUSAL_LIMIT) == 1);
		CHECK(house.housing_loans.size() == 1);
	}
	// limite (exposicao por banco > 30% da carteira)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		world.city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		present_bank(world).loans = ogs::Money{};
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		const ogs::CityHousing& house = world.ws.housing[index];
		CHECK(refusal_count(house, ogs::HOUSING_LOAN_REFUSAL_LIMIT) == 1);
	}
	// banco (credito desligado)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		world.city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		world.ws.bank_credit_enabled = false;
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		CHECK(refusal_count(world.ws.housing[index],
			ogs::HOUSING_LOAN_REFUSAL_BANK) == 1);
	}
	// cooldown (divida ativa no quintil)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		ogs::Pop& pop = world.city("HOUSE").pop;
		pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
		pop.stratum_debt[0] = ogs::port_to_money(1.0);
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		CHECK(refusal_count(world.ws.housing[index],
			ogs::HOUSING_LOAN_REFUSAL_COOLDOWN) == 1);
	}
	// estoque (sem unidade FIRM no tier alvo)
	{
		ogs::test::BlockWorld world("housing_1c.json");
		setup_credit_base(world);
		const std::size_t index = world.city_index("HOUSE");
		world.city("HOUSE").pop.stratum_savings[0] =
			ogs::port_to_money(1000000.0);
		ogs::CityHousing& house = world.ws.housing[index];
		house.owner_units[0][ogs::OWNER_FIRM] = 0.0;
		CHECK(ogs::bank::originate_housing_month(
			world.ws, world.core, index) == 0);
		CHECK(refusal_count(house,
			ogs::HOUSING_LOAN_REFUSAL_STOCK) == 1);
	}
}

TEST_CASE("moradia R7.3 credito: identidade de claims com grupo e hipoteca no mesmo banco") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	enable_claims_mode(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Bank& bank = present_bank(world);
	bank.loans = ogs::Money{};
	bank.arrears = 0.0;
	bank.deposits = ogs::Money{};
	bank.deposits_funding = ogs::Money{};
	bank.cash = ogs::port_to_money(2000000.0);
	bank.capital = ogs::port_to_money(2000000.0);
	bank.capital_ratio_target = 0.10;
	bank.loans_count = 0;
	ogs::Group group;
	group.id = "AAA_MIX";
	group.name = "AAA Mix";
	group.origin_nation = "AAA";
	group.state_owned = true;
	world.ws.groups.push_back(group);
	ogs::Money delta{};
	double granted = 0.0;
	std::string error;
	const double limit = 1000000.0;
	REQUIRE(ogs::bank::lend(world.ws, "AAA_MIX", 100000.0, &granted,
		&error, &limit));
	REQUIRE(granted == Approx(100000.0));
	world.city("HOUSE").pop.stratum_savings[0] =
		ogs::port_to_money(1000000.0);
	world.city("HOUSE").pop.savings = ogs::household_savings_sum(
		world.city("HOUSE").pop);
	REQUIRE(ogs::bank::originate_housing_month(
		world.ws, world.core, index) == 1);
	ogs::CityHousing& house = world.ws.housing[index];
	REQUIRE(house.housing_loans.size() == 1);
	ogs::Group* mix = nullptr;
	for (ogs::Group& row : world.ws.groups) {
		if (row.id == "AAA_MIX") {
			mix = &row;
			break;
		}
	}
	REQUIRE(mix != nullptr);
	REQUIRE(mix->debt_claims.size() == 1);

	auto check_identity = [&]() {
		std::int64_t claim_principal = 0;
		double claim_arrears = 0.0;
		for (const ogs::BankLoan& claim : mix->debt_claims) {
			claim_principal += claim.principal.ticks;
			claim_arrears += claim.arrears;
		}
		for (const ogs::City& c : world.ws.cities) {
			for (const ogs::BankLoan& claim : c.firm_debt_claims) {
				claim_principal += claim.principal.ticks;
				claim_arrears += claim.arrears;
			}
		}
		for (const ogs::CityHousingLoan& loan : house.housing_loans) {
			claim_principal += loan.principal.ticks;
			claim_arrears += ogs::port_to_double(loan.arrears);
		}
		CHECK(claim_principal == bank.loans.ticks);
		CHECK(claim_arrears == Approx(bank.arrears).epsilon(1e-9));
		const ogs::balance::Ledger book = ogs::balance::ledger(
			world.ws, world.core.money_total(),
			world.core.money_total_ticks());
		CHECK(book.bank_loans
			== Approx(book.group_debt + book.household_debt)
				.epsilon(1e-9));
		CHECK(book.bank_arrears
			== Approx(book.group_arrears + book.household_arrears)
				.epsilon(1e-9));
		CHECK(book.financial_sum() == Approx(0.0).epsilon(1e-6));
	};
	check_identity();
	// Sem pagamento (poupanca zerada): juro vira arrears do contrato e do
	// banco; a identidade com o claim do grupo continua fechando.
	world.city("HOUSE").pop.stratum_savings[0] = ogs::Money{};
	world.ws.day += 1;
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	CHECK(house.housing_loans[0].arrears.ticks > 0);
	CHECK(house.housing_loans[0].days_overdue == 1);
	CHECK(house.housing_loans[0].state == ogs::HOUSING_LOAN_DELINQUENT);
	check_identity();
}

TEST_CASE("moradia R7.3 credito: historico do quintil conta dia de hipoteca em dia") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Bank& bank = present_bank(world);
	bank.loans = ogs::Money{};
	bank.deposits = ogs::Money{};
	bank.arrears = 0.0;
	bank.cash = ogs::Money{};
	ogs::Pop& pop = world.city("HOUSE").pop;
	inject_contract(world, "HMG-HOUSE-0-0", 0,
		ogs::port_to_money(100.0), 0.0365);
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	pop.stratum_rent_bill[0] = 0.0;
	pop.stratum_rent_paid[0] = 0.0;
	pop.stratum_credit_history[0] = 0.5;
	world.ws.day = 1;
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	REQUIRE(pop.stratum_mortgage_bill[0] > 1e-9);
	CHECK(pop.stratum_mortgage_paid[0]
		== Approx(pop.stratum_mortgage_bill[0]));
	ogs::housing::update_credit_history(pop);
	CHECK(pop.stratum_credit_history[0]
		== Approx(0.5 + (1.0 - 0.5) / ogs::kHousingCreditHistoryDays));
	// Dia sem pagamento: historico cai com on_time 0.
	world.ws.day = 2;
	pop.stratum_savings[0] = ogs::Money{};
	delta = ogs::Money{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	REQUIRE(pop.stratum_mortgage_bill[0] > 1e-9);
	CHECK(pop.stratum_mortgage_paid[0] == Approx(0.0));
	const double before = pop.stratum_credit_history[0];
	ogs::housing::update_credit_history(pop);
	CHECK(pop.stratum_credit_history[0]
		== Approx(before + (0.0 - before) / ogs::kHousingCreditHistoryDays));
	// Quintil com aluguel e hipoteca no mesmo dia combina as duas obrigacoes.
	pop.stratum_rent_bill[0] = 10.0;
	pop.stratum_rent_paid[0] = 10.0;
	pop.stratum_mortgage_bill[0] = 10.0;
	pop.stratum_mortgage_paid[0] = 10.0;
	const double before_mix = pop.stratum_credit_history[0];
	ogs::housing::update_credit_history(pop);
	CHECK(pop.stratum_credit_history[0]
		== Approx(before_mix
			+ (1.0 - before_mix) / ogs::kHousingCreditHistoryDays));
}

TEST_CASE("moradia R7.3 credito: flag OFF nao muda nenhum fluxo e save nao ganha chaves") {
	ogs::test::BlockWorld off("housing_1c.json");
	ogs::test::BlockWorld control("housing_1c.json");
	for (ogs::test::BlockWorld* w : {&off, &control}) {
		setup_credit_base(*w);
		w->ws.housing_credit = false;
		ogs::City& c = w->city("HOUSE");
		c.pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
		c.pop.savings = ogs::household_savings_sum(c.pop);
		w->ws.cadence.monthly_period = 1;
		w->ws.day = 0;
	}
	ogs::CityHousing& house = off.ws.housing[off.city_index("HOUSE")];
	const std::int64_t money_before = off.core.money_total_ticks();
	const ogs::Money loans_before = present_bank(off).loans;
	const ogs::Money deposits_before = present_bank(off).deposits;
	CHECK(ogs::bank::originate_housing_month(
		off.ws, off.core, off.city_index("HOUSE")) == 0);
	ogs::Money delta{};
	CHECK_FALSE(ogs::bank::service_housing_loans_city(
		off.ws, off.core, off.city_index("HOUSE"), &delta));
	off.core.phase_housing();
	control.core.phase_housing();
	CHECK(off.core.money_total_ticks() == money_before);
	CHECK(off.core.money_total_ticks() == control.core.money_total_ticks());
	CHECK(present_bank(off).loans == loans_before);
	CHECK(present_bank(off).deposits == deposits_before);
	CHECK(off.city("HOUSE").pop.stratum_savings[0]
		== control.city("HOUSE").pop.stratum_savings[0]);
	CHECK(off.city("HOUSE").pop.savings
		== control.city("HOUSE").pop.savings);
	CHECK(ogs::port_to_double(off.city("HOUSE").firm_cash)
		== Approx(ogs::port_to_double(control.city("HOUSE").firm_cash)));
	CHECK(house.owner_units[0][ogs::OWNER_HOUSEHOLD]
		== Approx(control.ws.housing[control.city_index("HOUSE")]
			.owner_units[0][ogs::OWNER_HOUSEHOLD]));
	CHECK(off.city("HOUSE").pop.stratum_tenure[0][ogs::TENURE_RENT]
		== Approx(control.city("HOUSE").pop.stratum_tenure[0]
			[ogs::TENURE_RENT]));
	CHECK(house.housing_loans.empty());
	for (int rating = 0; rating < 5; ++rating) {
		CHECK(house.credit_grants_by_rating[rating] == 0);
	}
	for (int reason = 0; reason < ogs::HOUSING_LOAN_REFUSAL_COUNT;
			++reason) {
		CHECK(house.credit_refusals[reason] == 0);
	}
	CHECK(house.credit_down_payments.ticks == 0);
	CHECK(house.credit_principal_created.ticks == 0);
	CHECK(house.credit_interest_paid.ticks == 0);
	CHECK(house.credit_principal_paid.ticks == 0);
	CHECK(house.credit_arrears_added.ticks == 0);
	CHECK(ogs::save::dump_json(ogs::save::to_value(off.ws, off.core))
		== ogs::save::dump_json(
			ogs::save::to_value(control.ws, control.core)));
	const ogs::save::Value saved =
		ogs::save::to_value(off.ws, off.core);
	const ogs::save::Value& entry = saved["housing"][0];
	CHECK_FALSE(entry.has("housing_loans"));
	CHECK_FALSE(entry.has("credit_down_payments"));
	CHECK_FALSE(entry.has("credit_principal_created"));
	CHECK_FALSE(entry.has("credit_interest_paid"));
	CHECK_FALSE(entry.has("credit_principal_paid"));
	CHECK_FALSE(entry.has("credit_arrears_added"));
}

TEST_CASE("moradia R7.3 credito: save v50 preserva contrato e estatisticas") {
	ogs::test::BlockWorld source("housing_1c.json");
	setup_credit_base(source);
	source.city("HOUSE").pop.stratum_savings[0] =
		ogs::port_to_money(1000000.0);
	source.city("HOUSE").pop.savings = ogs::household_savings_sum(
		source.city("HOUSE").pop);
	const std::size_t index = source.city_index("HOUSE");
	REQUIRE(ogs::bank::originate_housing_month(
		source.ws, source.core, index) == 1);
	source.ws.day = 5;
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		source.ws, source.core, index, &delta));
	const ogs::CityHousing& src_house = source.ws.housing[index];
	REQUIRE(src_house.housing_loans.size() == 1);
	const ogs::CityHousingLoan src_loan = src_house.housing_loans[0];
	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(ogs::kSaveVersion == 55);
	const ogs::save::Value& entry = saved["housing"][0];
	REQUIRE(entry.has("housing_loans"));
	CHECK(entry["housing_loans"].size() == 1);
	CHECK(entry.has("credit_down_payments"));
	CHECK(entry.has("credit_principal_created"));
	CHECK(entry.has("credit_interest_paid"));
	CHECK(entry.has("credit_principal_paid"));
	CHECK(entry.has("credit_arrears_added"));

	ogs::test::BlockWorld target("housing_1c.json");
	target.ws.food_products = source.ws.food_products;
	target.ws.food_factors = source.ws.food_factors;
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	target.ws.housing_credit = true;
	target.ws.housing_market = true;
	target.ws.housing_rating = true;
	REQUIRE(target.ws.housing.size() > index);
	const ogs::CityHousing& dst_house = target.ws.housing[index];
	REQUIRE(dst_house.housing_loans.size() == 1);
	const ogs::CityHousingLoan& dst_loan = dst_house.housing_loans[0];
	CHECK(dst_loan.id == src_loan.id);
	CHECK(dst_loan.bank_id == src_loan.bank_id);
	CHECK(dst_loan.stratum == src_loan.stratum);
	CHECK(dst_loan.tier == src_loan.tier);
	CHECK(dst_loan.density == src_loan.density);
	CHECK(dst_loan.units == Approx(src_loan.units));
	CHECK(dst_loan.principal == src_loan.principal);
	CHECK(dst_loan.arrears == src_loan.arrears);
	CHECK(dst_loan.interest_carry == src_loan.interest_carry);
	CHECK(dst_loan.rate == Approx(src_loan.rate));
	CHECK(dst_loan.term_days == src_loan.term_days);
	CHECK(dst_loan.days_overdue == src_loan.days_overdue);
	CHECK(dst_loan.state == src_loan.state);
	for (int rating = 0; rating < 5; ++rating) {
		CHECK(dst_house.credit_grants_by_rating[rating]
			== src_house.credit_grants_by_rating[rating]);
	}
	for (int reason = 0; reason < ogs::HOUSING_LOAN_REFUSAL_COUNT;
			++reason) {
		CHECK(dst_house.credit_refusals[reason]
			== src_house.credit_refusals[reason]);
	}
	CHECK(dst_house.credit_down_payments == src_house.credit_down_payments);
	CHECK(dst_house.credit_principal_created
		== src_house.credit_principal_created);
	CHECK(dst_house.credit_interest_paid
		== src_house.credit_interest_paid);
	CHECK(dst_house.credit_principal_paid
		== src_house.credit_principal_paid);
	CHECK(dst_house.credit_arrears_added
		== src_house.credit_arrears_added);
	CHECK(dst_house.last_purchase_day[0]
		== src_house.last_purchase_day[0]);
	CHECK(dst_house.credit_day == src_house.credit_day);
	CHECK(dst_house.credit_today == src_house.credit_today);
	CHECK(dst_house.service_day == src_house.service_day);
	CHECK(target.ws.cities[index].pop.stratum_debt[0]
		== source.ws.cities[index].pop.stratum_debt[0]);
	// Round-trip bit-exato (mesmas chaves/valores no documento).
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK(after == before);

	// Save v49/v48 sem os campos novos: default vazio/zero.
	for (const int legacy_version : {49, 48}) {
		CAPTURE(legacy_version);
		ogs::save::Value legacy = saved;
		legacy["version"] = legacy_version;
		ogs::save::Value& old_entry = legacy["housing"][0];
		old_entry["housing_loans"] = ogs::save::Value();
		old_entry["credit_grants_by_rating"] = ogs::save::Value();
		old_entry["credit_refusals"] = ogs::save::Value();
		old_entry["credit_down_payments"] = ogs::save::Value();
		old_entry["credit_principal_created"] = ogs::save::Value();
		old_entry["credit_interest_paid"] = ogs::save::Value();
		old_entry["credit_principal_paid"] = ogs::save::Value();
		old_entry["credit_arrears_added"] = ogs::save::Value();
		old_entry["last_purchase_day"] = ogs::save::Value();
		old_entry["credit_day"] = ogs::save::Value();
		old_entry["credit_today"] = ogs::save::Value();
		old_entry["service_day"] = ogs::save::Value();
		ogs::test::BlockWorld old("housing_1c.json");
		ogs::save::reset_money_load_diagnostics();
		ogs::save::from_value(old.ws, old.core, legacy);
		CHECK(ogs::save::money_load_diagnostics().errors == 0);
		REQUIRE(old.ws.active);
		REQUIRE(old.ws.housing.size() > index);
		const ogs::CityHousing& oh = old.ws.housing[index];
		CHECK(oh.housing_loans.empty());
		for (int rating = 0; rating < 5; ++rating) {
			CHECK(oh.credit_grants_by_rating[rating] == 0);
		}
		for (int reason = 0; reason < ogs::HOUSING_LOAN_REFUSAL_COUNT;
				++reason) {
			CHECK(oh.credit_refusals[reason] == 0);
		}
		CHECK(oh.credit_down_payments.ticks == 0);
		CHECK(oh.credit_principal_created.ticks == 0);
		CHECK(oh.credit_interest_paid.ticks == 0);
		CHECK(oh.credit_principal_paid.ticks == 0);
		CHECK(oh.credit_arrears_added.ticks == 0);
		for (int s = 0; s < 5; ++s) {
			CHECK(oh.last_purchase_day[s] == -1);
		}
		CHECK(oh.credit_day == -1);
		CHECK(oh.credit_today == 0);
		CHECK(oh.service_day == -1);
	}
}

TEST_CASE("moradia R7.3 etapa3: calote conserva money_total, zera divida e retoma REO") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::Pop& pop = city.pop;
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Bank& bank = present_bank(world);
	bank.loans = ogs::Money{};
	bank.deposits = ogs::Money{};
	bank.arrears = 0.0;
	world.ws.bank_housing_credit_max_share_of_loans = 1.0;
	originate_stratum0(world);
	REQUIRE(house.housing_loans.size() == 1);
	const ogs::CityHousingLoan before = house.housing_loans[0];
	REQUIRE(before.state == ogs::HOUSING_LOAN_ACTIVE);
	const ogs::Money principal_before = before.principal;
	const double rate_before = before.rate;
	const ogs::Money bank_loans_before = bank.loans;
	const double writeoffs_before = bank.writeoffs;
	const int defaults_before = bank.defaults;
	const int default_days = ogs::bank::policy(world.ws).default_days;
	REQUIRE(default_days == 30);
	std::int64_t money_before = 0;
	ogs::MoneyCarry expected_carry;
	expected_carry.residual = 0;
	const ogs::Money accrued_expected = expected_carry.accrue(
		principal_before, rate_before);
	REQUIRE(accrued_expected.ticks > 0);
	const ogs::Money expected_outstanding = principal_before
		+ accrued_expected;

	force_default_next_service(world, &money_before);
	REQUIRE(house.housing_loans.size() == 1);
	const ogs::CityHousingLoan& loan = house.housing_loans[0];
	CHECK(loan.state == ogs::HOUSING_LOAN_REPOSSESSED);
	CHECK(loan.principal.ticks == 0);
	CHECK(loan.arrears.ticks == 0);
	CHECK(loan.interest_carry == 0);
	CHECK(loan.days_overdue >= default_days);
	CHECK(loan.id == before.id);
	CHECK(pop.stratum_debt[0].ticks == 0);
	CHECK(pop.stratum_credit_history[0] == Approx(0.0));
	CHECK(house.credit_default_day[0] == world.ws.day);
	CHECK(house.credit_defaults == 1);
	CHECK(house.credit_repossessions == 1);
	CHECK(house.credit_repossessed_units == Approx(1.0));
	CHECK(bank.defaults == defaults_before + 1);
	CHECK(bank.last_default_day == world.ws.day);
	CHECK(bank.loans == bank_loans_before - principal_before);
	CHECK(bank.arrears == Approx(0.0));
	CHECK(bank.writeoffs - writeoffs_before
		== Approx(ogs::port_to_double(expected_outstanding)));
	CHECK(world.core.money_total_ticks() == money_before);
	// Identidade de claims pos-writeoff: o contrato REPOSSESSED tem saldo
	// zero, nao ha divida de familias e o balanco fecha.
	const ogs::balance::Ledger book = ogs::balance::ledger(
		world.ws, world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.household_debt == Approx(0.0));
	CHECK(book.household_arrears == Approx(0.0));
	CHECK(book.bank_loans == Approx(book.group_debt + book.household_debt)
		.epsilon(1e-9));
	CHECK(book.bank_arrears == Approx(book.group_arrears
		+ book.household_arrears).epsilon(1e-9));
	CHECK(book.financial_sum() == Approx(0.0).epsilon(1e-6));
	// Retomada: posse do quintil OWN -> RENT, estoque do tier segue FIRM e a
	// unidade vira REO do banco com valor de livro em Money.
	CHECK(house.owner_units[0][ogs::OWNER_HOUSEHOLD] == Approx(0.0));
	CHECK(house.owner_units[0][ogs::OWNER_FIRM] == Approx(100.0));
	CHECK(house.owner_share[ogs::OWNER_FIRM] == Approx(1.0));
	CHECK(pop.stratum_tenure[0][ogs::TENURE_OWN] == Approx(0.0));
	CHECK(pop.stratum_tenure[0][ogs::TENURE_RENT] == Approx(1.0));
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_OWN]
		== Approx(0.5));
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		== Approx(0.4));
	REQUIRE(bank.reo_units.size() > index);
	CHECK(bank.reo_units[index][0] == Approx(1.0));
	CHECK(bank.reo_since_day[index][0] == world.ws.day);
	CHECK(bank.reo_book_value == expected_outstanding);
	CHECK(ogs::bank::reo_units_city(world.ws, index) == Approx(1.0));
	CHECK(ogs::bank::reo_book_value_city(world.ws, index)
		== Approx(ogs::port_to_double(expected_outstanding)));
}

TEST_CASE("moradia R7.3 etapa3: gatilho por atraso de juros respeita policy.interest_arrears_days") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = world.city("HOUSE").pop;
	originate_stratum0(world);
	REQUIRE(house.housing_loans.size() == 1);
	// default_days alto: quem dispara e' o atraso de juros (> 2 dias).
	world.ws.bank_default_days = 1000;
	world.ws.bank_interest_arrears_days = 2;
	house.housing_loans[0].days_overdue = 2;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		pop.stratum_savings[s] = ogs::Money{};
	}
	pop.savings = ogs::household_savings_sum(pop);
	world.ws.day += 1;
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	REQUIRE(house.housing_loans.size() == 1);
	CHECK(house.housing_loans[0].state == ogs::HOUSING_LOAN_REPOSSESSED);
	CHECK(house.housing_loans[0].days_overdue == 3);
	CHECK(house.credit_defaults == 1);
}

TEST_CASE("moradia R7.3 etapa3: cooldown bloqueia credito e trava rating em CCC") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = world.city("HOUSE").pop;
	originate_stratum0(world);
	force_default_next_service(world);
	REQUIRE(house.housing_loans.size() == 1);
	const int default_day = house.credit_default_day[0];
	REQUIRE(default_day == world.ws.day);
	// Quintil com score alto (historico e colchao cheios): sem a trava seria
	// BB; em cooldown o rating e' CCC.
	pop.stratum_credit_history[0] = 1.0;
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::housing::CreditRating locked =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	REQUIRE(locked.valid);
	CHECK(locked.score >= 50.0);
	CHECK(locked.rating == "CCC");
	// Cooldown bloqueia credito novo (recusa contada no motivo cooldown).
	world.ws.day = default_day + 1;
	CHECK(ogs::bank::originate_housing_month(
		world.ws, world.core, index) == 0);
	CHECK(house.credit_refusals[ogs::HOUSING_LOAN_REFUSAL_COOLDOWN] == 1);
	CHECK(house.housing_loans.size() == 1);
	CHECK(house.housing_loans[0].state == ogs::HOUSING_LOAN_REPOSSESSED);
	// Depois do cooldown a trava sai (a classe volta a ser a do score) e o
	// credito pode voltar se as demais condicoes fecham.
	world.ws.day = default_day + ogs::kMortgageDefaultCooldownDays;
	const ogs::housing::CreditRating unlocked =
		ogs::housing::credit_rating(world.ws, world.core, index, 0);
	REQUIRE(unlocked.valid);
	CHECK(unlocked.rating == ogs::housing::credit_rating_class(
		unlocked.score));
	CHECK(unlocked.rating == "BBB");
	CHECK(ogs::bank::originate_housing_month(
		world.ws, world.core, index) == 1);
	CHECK(house.housing_loans.size() == 2);
	CHECK(house.housing_loans[0].state == ogs::HOUSING_LOAN_REPOSSESSED);
	CHECK(house.housing_loans[1].state == ogs::HOUSING_LOAN_ACTIVE);
	CHECK(house.housing_loans[1].stratum == 0);
}

TEST_CASE("moradia R7.3 etapa3: aluguel da unidade REO vai ao banco e soma-zero") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = city.pop;
	ogs::Bank& bank = present_bank(world);
	originate_stratum0(world);
	force_default_next_service(world);
	REQUIRE(bank.reo_units.size() > index);
	REQUIRE(bank.reo_units[index][0] == Approx(1.0));
	// Paga o aluguel no dia seguinte, fora do fechamento mensal (sem venda).
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	world.ws.cadence.monthly_period = 30;
	world.ws.day += 1;
	const ogs::Money bank_before = bank.cash;
	const double firm_before = ogs::port_to_double(city.firm_cash);
	const std::int64_t money_before = world.core.money_total_ticks();
	world.core.phase_housing();
	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(house.rent_paid_today > 0.0);
	CHECK(house.reo_rent_to_bank.ticks > 0);
	CHECK(bank.cash == bank_before + house.reo_rent_to_bank);
	// O restante da fatia FIRM continua indo ao pool de firmas (menor que
	// antes do aluguel inteiro; o banco recebeu a parte REO).
	CHECK(ogs::port_to_double(city.firm_cash) >= firm_before);
	const double net_rent = house.rent_paid_today
		* (1.0 - ogs::kHousingMaintenanceShare);
	CHECK(ogs::port_to_double(house.reo_rent_to_bank)
		== Approx(net_rent / 175.0).epsilon(1e-4));
}

TEST_CASE("moradia R7.3 etapa3: revenda REO paga bank.cash e transfere posse") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = city.pop;
	ogs::Bank& bank = present_bank(world);
	originate_stratum0(world);
	force_default_next_service(world);
	REQUIRE(bank.reo_units.size() > index);
	REQUIRE(bank.reo_units[index][0] == Approx(1.0));
	const ogs::Money book_before = bank.reo_book_value;
	const double price = price_for_tier(world, 0);
	REQUIRE(price > 0.0);
	const ogs::Money price_money = ogs::port_to_money(price);
	const ogs::Money cushion = ogs::port_to_money(
		ogs::housing::household_cushion_target(world.ws, world.core,
			index, 0));
	pop.stratum_savings[0] = price_money + cushion
		+ ogs::port_to_money(1000.0);
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::Money savings_before = pop.stratum_savings[0];
	const ogs::Money bank_before = bank.cash;
	const ogs::Money firm_before = city.firm_cash;
	const std::int64_t money_before = world.core.money_total_ticks();
	const double owner_units_firm_before =
		house.owner_units[0][ogs::OWNER_FIRM];
	const double owner_units_hh_before =
		house.owner_units[0][ogs::OWNER_HOUSEHOLD];
	const double tenure_rent_before =
		house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT];
	const double stratum_rent_before =
		pop.stratum_tenure[0][ogs::TENURE_RENT];
	REQUIRE(ogs::housing::cash_sales_month(world.ws, world.core, index) == 1);
	CHECK(pop.stratum_savings[0] == savings_before - price_money);
	CHECK(bank.cash == bank_before + price_money);
	CHECK(city.firm_cash == firm_before);
	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(house.reo_resales == 1);
	CHECK(house.reo_sale_proceeds == price_money);
	CHECK(house.dry_sales == 0);
	CHECK(bank.reo_units[index][0] == Approx(0.0));
	CHECK(bank.reo_book_value.ticks == 0);
	CHECK(bank.reo_book_value <= book_before);
	CHECK(ogs::bank::reo_units_city(world.ws, index) == Approx(0.0));
	CHECK(house.owner_units[0][ogs::OWNER_FIRM]
		== Approx(owner_units_firm_before - 1.0));
	CHECK(house.owner_units[0][ogs::OWNER_HOUSEHOLD]
		== Approx(owner_units_hh_before + 1.0));
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		< tenure_rent_before);
	CHECK(pop.stratum_tenure[0][ogs::TENURE_RENT]
		< stratum_rent_before);
	CHECK(pop.stratum_tenure[0][ogs::TENURE_OWN] > 0.0);
}

TEST_CASE("moradia R7.3 etapa3: revenda REO por nova hipoteca paga o banco e cria M1") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = city.pop;
	ogs::Bank& bank = present_bank(world);
	originate_stratum0(world);
	force_default_next_service(world);
	REQUIRE(bank.reo_units.size() > index);
	REQUIRE(bank.reo_units[index][0] == Approx(1.0));
	// Comprador do quintil 1 (tier alvo POPULAR, igual ao REO): alugando,
	// poupanca cobre a entrada mas nao o preco a vista.
	pop.stratum_tenure[1][ogs::TENURE_OWN] = 0.0;
	pop.stratum_tenure[1][ogs::TENURE_RENT] = 1.0;
	pop.stratum_tenure[1][ogs::TENURE_INFORMAL] = 0.0;
	pop.stratum_savings[0] = ogs::Money{};
	const double price = price_for_tier(world, 0);
	REQUIRE(price > 0.0);
	const ogs::Money cushion = ogs::port_to_money(
		ogs::housing::household_cushion_target(world.ws, world.core,
			index, 1));
	// O colchao ja cheio (savings >= alvo => cushion = 1) para o rating
	// calculado ser o mesmo depois de depositar a entrada.
	pop.stratum_savings[1] = cushion;
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::housing::CreditRating rating =
		ogs::housing::credit_rating(world.ws, world.core, index, 1);
	REQUIRE(rating.valid);
	const double ltv = ogs::bank::housing_ltv_max(rating.rating);
	REQUIRE(ltv > 0.0);
	const ogs::Money principal_money = ogs::port_to_money(price * ltv);
	const ogs::Money down_money = ogs::port_to_money(price * (1.0 - ltv));
	pop.stratum_savings[1] = down_money + cushion
		+ ogs::port_to_money(10.0);
	pop.savings = ogs::household_savings_sum(pop);
	const ogs::Money bank_before = bank.cash;
	const ogs::Money firm_before = city.firm_cash;
	const std::int64_t money_before = world.core.money_total_ticks();
	const double firm_units_before = house.owner_units[0][ogs::OWNER_FIRM];
	const double hh_units_before =
		house.owner_units[0][ogs::OWNER_HOUSEHOLD];
	REQUIRE(ogs::bank::originate_housing_month(
		world.ws, world.core, index) == 1);
	REQUIRE(house.housing_loans.size() == 2);
	const ogs::CityHousingLoan& new_loan = house.housing_loans[1];
	CHECK(new_loan.stratum == 1);
	CHECK(new_loan.principal == principal_money);
	CHECK(house.reo_resales == 1);
	CHECK(house.reo_sale_proceeds == down_money + principal_money);
	CHECK(bank.cash == bank_before + down_money + principal_money);
	CHECK(city.firm_cash == firm_before);
	CHECK(world.core.money_total_ticks() - money_before
		== principal_money.ticks);
	CHECK(bank.reo_units[index][0] == Approx(0.0));
	CHECK(bank.reo_book_value.ticks == 0);
	CHECK(house.owner_units[0][ogs::OWNER_FIRM]
		== Approx(firm_units_before - 1.0));
	CHECK(house.owner_units[0][ogs::OWNER_HOUSEHOLD]
		== Approx(hh_units_before + 1.0));
	CHECK(pop.stratum_tenure[1][ogs::TENURE_OWN] > 0.0);
}

TEST_CASE("moradia R7.3 etapa3: leilao apos 365 dias usa crisis.auction_discount") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Bank& bank = present_bank(world);
	originate_stratum0(world);
	force_default_next_service(world);
	REQUIRE(bank.reo_units.size() > index);
	REQUIRE(bank.reo_units[index][0] == Approx(1.0));
	const int since = bank.reo_since_day[index][0];
	REQUIRE(since == world.ws.day);
	const double discount = world.ws.crisis.auction_discount;
	REQUIRE(discount == Approx(0.30));
	const double price = price_for_tier(world, 0);
	REQUIRE(price > 0.0);
	const ogs::Money auction_price = ogs::port_to_money(
		price * (1.0 - discount));
	REQUIRE(auction_price.ticks > 0);
	city.firm_cash = ogs::port_to_money(100000.0);
	const double owner_firm_before = house.owner_units[0][ogs::OWNER_FIRM];
	const double tenure_rent_before =
		house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT];
	// Antes de 365 dias: sem leilao.
	world.ws.day = since + ogs::kReoHoldingDays - 1;
	CHECK(ogs::bank::auction_reo_month(world.ws, world.core, index) == 0);
	CHECK(bank.reo_units[index][0] == Approx(1.0));
	CHECK(house.reo_auctions == 0);
	// No dia 365+: leilao ao desconto de crise, produto em bank.cash.
	world.ws.day = since + ogs::kReoHoldingDays;
	const ogs::Money bank_before = bank.cash;
	const ogs::Money firm_before = city.firm_cash;
	const std::int64_t money_before = world.core.money_total_ticks();
	CHECK(ogs::bank::auction_reo_month(world.ws, world.core, index) == 1);
	CHECK(bank.cash - bank_before == auction_price);
	CHECK(firm_before - city.firm_cash == auction_price);
	CHECK(world.core.money_total_ticks() == money_before);
	CHECK(house.reo_auctions == 1);
	CHECK(house.reo_sale_proceeds == auction_price);
	CHECK(bank.reo_units[index][0] == Approx(0.0));
	CHECK(bank.reo_book_value.ticks == 0);
	// Comprador institucional: a unidade permanece FIRM e o tenure acompanha
	// (continua alugada, como no REO).
	CHECK(house.owner_units[0][ogs::OWNER_FIRM]
		== Approx(owner_firm_before));
	CHECK(house.tenure[ogs::TIER_POPULAR][ogs::TENURE_RENT]
		== Approx(tenure_rent_before));
}

TEST_CASE("moradia R7.3 etapa3: save v50 preserva REO, REPOSSESSED e cooldown") {
	ogs::test::BlockWorld source("housing_1c.json");
	setup_credit_base(source);
	const std::size_t index = source.city_index("HOUSE");
	ogs::City& src_city = source.city("HOUSE");
	ogs::CityHousing& src_house = source.ws.housing[index];
	ogs::Bank& src_bank = present_bank(source);
	originate_stratum0(source);
	force_default_next_service(source);
	// Revende o REO a vista para o proprio quintil 0 (reo_resales/proceeds).
	ogs::Pop& src_pop = src_city.pop;
	const double price = price_for_tier(source, 0);
	REQUIRE(price > 0.0);
	const ogs::Money price_money = ogs::port_to_money(price);
	const ogs::Money cushion = ogs::port_to_money(
		ogs::housing::household_cushion_target(source.ws, source.core,
			index, 0));
	src_pop.stratum_savings[0] = price_money + cushion
		+ ogs::port_to_money(1000.0);
	src_pop.savings = ogs::household_savings_sum(src_pop);
	REQUIRE(ogs::housing::cash_sales_month(source.ws, source.core, index)
		== 1);
	REQUIRE(src_house.reo_resales == 1);
	REQUIRE(src_bank.reo_units[index][0] == Approx(0.0));
	// Novo comprador (quintil 1) origina hipoteca e entra em calote: gera
	// outro REO e cooldown do segundo quintil. s0 esta em cooldown (recusa);
	// s1 tem posse alugada e poupanca para a entrada.
	src_city.pop.stratum_tenure[1][ogs::TENURE_OWN] = 0.0;
	src_city.pop.stratum_tenure[1][ogs::TENURE_RENT] = 1.0;
	src_city.pop.stratum_tenure[1][ogs::TENURE_INFORMAL] = 0.0;
	src_pop.stratum_savings[1] = ogs::port_to_money(1000000.0);
	src_pop.savings = ogs::household_savings_sum(src_pop);
	REQUIRE(ogs::bank::originate_housing_month(
		source.ws, source.core, index) == 1);
	REQUIRE(src_house.housing_loans.size() == 2);
	// Forca o calote do contrato ativo de s1 no dia seguinte.
	source.ws.day += 1;
	for (ogs::CityHousingLoan& loan : src_house.housing_loans) {
		if (loan.state != ogs::HOUSING_LOAN_REPOSSESSED) {
			loan.days_overdue = ogs::bank::policy(source.ws).default_days;
		}
	}
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		src_pop.stratum_savings[s] = ogs::Money{};
	}
	src_pop.savings = ogs::household_savings_sum(src_pop);
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		source.ws, source.core, index, &delta));
	REQUIRE(src_house.housing_loans.size() == 2);
	// Renda de REO ao banco no dia seguinte (fora do fechamento mensal).
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		src_pop.stratum_savings[s] = ogs::port_to_money(1000000.0);
	}
	src_pop.savings = ogs::household_savings_sum(src_pop);
	source.ws.cadence.monthly_period = 30;
	source.ws.day += 1;
	source.core.phase_housing();
	REQUIRE(src_house.reo_rent_to_bank.ticks > 0);
	REQUIRE(src_house.reo_sale_proceeds.ticks > 0);
	REQUIRE(src_bank.reo_units.size() > index);
	REQUIRE(src_bank.reo_units[index][0] == Approx(1.0));
	REQUIRE(src_house.credit_defaults == 2);

	const ogs::save::Value saved =
		ogs::save::to_value(source.ws, source.core);
	REQUIRE(int(saved["version"]) == ogs::kSaveVersion);
	REQUIRE(ogs::kSaveVersion == 55);
	const ogs::save::Value& entry = saved["housing"][0];
	CHECK(entry.has("credit_default_day"));
	CHECK(entry.has("credit_defaults"));
	CHECK(entry.has("credit_repossessions"));
	CHECK(entry.has("reo_resales"));
	CHECK(entry.has("reo_auctions"));
	CHECK(entry.has("reo_rent_to_bank"));
	CHECK(entry.has("reo_sale_proceeds"));

	ogs::test::BlockWorld target("housing_1c.json");
	target.ws.food_products = source.ws.food_products;
	target.ws.food_factors = source.ws.food_factors;
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(target.ws, target.core, saved);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(target.ws.active);
	target.ws.housing_credit = true;
	target.ws.housing_market = true;
	target.ws.housing_rating = true;
	REQUIRE(target.ws.housing.size() > index);
	const ogs::CityHousing& dst_house = target.ws.housing[index];
	REQUIRE(dst_house.housing_loans.size() == 2);
	CHECK(dst_house.housing_loans[0].state == ogs::HOUSING_LOAN_REPOSSESSED);
	CHECK(dst_house.housing_loans[1].state == ogs::HOUSING_LOAN_REPOSSESSED);
	for (int s = 0; s < 5; ++s) {
		CHECK(dst_house.credit_default_day[s]
			== src_house.credit_default_day[s]);
	}
	CHECK(dst_house.credit_defaults == src_house.credit_defaults);
	CHECK(dst_house.credit_repossessions == src_house.credit_repossessions);
	CHECK(dst_house.credit_repossessed_units
		== Approx(src_house.credit_repossessed_units));
	CHECK(dst_house.reo_resales == src_house.reo_resales);
	CHECK(dst_house.reo_auctions == src_house.reo_auctions);
	CHECK(dst_house.reo_rent_to_bank == src_house.reo_rent_to_bank);
	CHECK(dst_house.reo_sale_proceeds == src_house.reo_sale_proceeds);
	REQUIRE(target.ws.banks.count(src_bank.id) == 1);
	const ogs::Bank& dst_bank = target.ws.banks.at(src_bank.id);
	REQUIRE(dst_bank.reo_units.size() > index);
	CHECK(dst_bank.reo_units[index][0] == Approx(1.0));
	CHECK(dst_bank.reo_since_day[index][0]
		== src_bank.reo_since_day[index][0]);
	CHECK(dst_bank.reo_book_value == src_bank.reo_book_value);
	// Round-trip bit-exato.
	const std::string before = ogs::save::dump_json(saved);
	const std::string after = ogs::save::dump_json(
		ogs::save::to_value(target.ws, target.core));
	CHECK(after == before);

	// Save v50 sem os campos novos (etapa 2) = default seguro.
	ogs::save::Value legacy = saved;
	ogs::save::Value& old_entry = legacy["housing"][0];
	old_entry["credit_default_day"] = ogs::save::Value();
	old_entry["credit_defaults"] = ogs::save::Value();
	old_entry["credit_repossessions"] = ogs::save::Value();
	old_entry["credit_repossessed_units"] = ogs::save::Value();
	old_entry["reo_resales"] = ogs::save::Value();
	old_entry["reo_auctions"] = ogs::save::Value();
	old_entry["reo_rent_to_bank"] = ogs::save::Value();
	old_entry["reo_sale_proceeds"] = ogs::save::Value();
	ogs::save::Value& legacy_banks = legacy["banks"]["banks"];
	std::vector<std::string> bank_keys;
	for (const auto& bank_row : legacy_banks.entries()) {
		bank_keys.push_back(bank_row.first);
	}
	for (const std::string& bank_key : bank_keys) {
		legacy_banks[bank_key]["reo_units"] = ogs::save::Value();
		legacy_banks[bank_key]["reo_since_day"] = ogs::save::Value();
		legacy_banks[bank_key]["reo_book_value"] = ogs::save::Value();
	}
	ogs::test::BlockWorld old("housing_1c.json");
	ogs::save::reset_money_load_diagnostics();
	ogs::save::from_value(old.ws, old.core, legacy);
	CHECK(ogs::save::money_load_diagnostics().errors == 0);
	REQUIRE(old.ws.active);
	REQUIRE(old.ws.housing.size() > index);
	const ogs::CityHousing& old_house = old.ws.housing[index];
	for (int s = 0; s < 5; ++s) {
		CHECK(old_house.credit_default_day[s] == -1);
	}
	CHECK(old_house.credit_defaults == 0);
	CHECK(old_house.credit_repossessions == 0);
	CHECK(old_house.credit_repossessed_units == Approx(0.0));
	CHECK(old_house.reo_resales == 0);
	CHECK(old_house.reo_auctions == 0);
	CHECK(old_house.reo_rent_to_bank.ticks == 0);
	CHECK(old_house.reo_sale_proceeds.ticks == 0);
	REQUIRE(old.ws.banks.count(src_bank.id) == 1);
	CHECK(old.ws.banks.at(src_bank.id).reo_units.empty());
	CHECK(old.ws.banks.at(src_bank.id).reo_since_day.empty());
	CHECK(old.ws.banks.at(src_bank.id).reo_book_value.ticks == 0);
}

TEST_CASE("moradia R7.3 etapa3: flag OFF nao dispara calote, REO nem leilao") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	world.ws.housing_credit = false;
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = world.city("HOUSE").pop;
	ogs::Bank& bank = present_bank(world);
	const ogs::Money principal = ogs::port_to_money(100.0);
	inject_contract(world, "HMG-HOUSE-0-0", 0, principal, 0.0365);
	REQUIRE(house.housing_loans.size() == 1);
	house.housing_loans[0].days_overdue = 100;
	const ogs::Money bank_loans_before = bank.loans;
	const double bank_writeoffs_before = bank.writeoffs;
	const int bank_defaults_before = bank.defaults;
	const std::int64_t money_before = world.core.money_total_ticks();
	world.ws.day = 50;
	ogs::Money delta{};
	CHECK_FALSE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	CHECK(ogs::bank::auction_reo_month(world.ws, world.core, index) == 0);
	CHECK(house.housing_loans[0].state == ogs::HOUSING_LOAN_ACTIVE);
	CHECK(house.housing_loans[0].principal == principal);
	CHECK(house.credit_defaults == 0);
	CHECK(house.credit_default_day[0] == -1);
	CHECK(bank.loans == bank_loans_before);
	CHECK(bank.writeoffs == Approx(bank_writeoffs_before));
	CHECK(bank.defaults == bank_defaults_before);
	CHECK(bank.reo_units.empty());
	CHECK(bank.reo_book_value.ticks == 0);
	CHECK(world.core.money_total_ticks() == money_before);
	// A fase de moradia tambem fica identica a um controle OFF.
	ogs::test::BlockWorld control("housing_1c.json");
	setup_credit_base(control);
	control.ws.housing_credit = false;
	const ogs::Money cprincipal = ogs::port_to_money(100.0);
	inject_contract(control, "HMG-HOUSE-0-0", 0, cprincipal, 0.0365);
	control.ws.housing[index].housing_loans[0].days_overdue = 100;
	control.ws.day = 50;
	world.ws.cadence.monthly_period = 30;
	control.ws.cadence.monthly_period = 30;
	world.core.phase_housing();
	control.core.phase_housing();
	CHECK(ogs::save::dump_json(ogs::save::to_value(world.ws, world.core))
		== ogs::save::dump_json(
			ogs::save::to_value(control.ws, control.core)));
	const ogs::save::Value saved = ogs::save::to_value(world.ws, world.core);
	const ogs::save::Value& entry = saved["housing"][0];
	CHECK_FALSE(entry.has("credit_default_day"));
	CHECK_FALSE(entry.has("reo_rent_to_bank"));
	CHECK_FALSE(entry.has("reo_sale_proceeds"));
}

TEST_CASE("moradia R7.3 bloqueio3: liquidacao sem comprador baixa hipoteca e preserva REO acessivel") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	enable_claims_mode(world);
	world.ws.banks_rework.resolution = true;
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Bank& failing = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	failing.name = "AAA Private";
	failing.name_status = "present";
	failing.share = 1.0;
	failing.cash = ogs::Money{};
	failing.deposits_funding = ogs::Money{};
	failing.deposits = ogs::port_to_money(20000.0);
	failing.capital = ogs::Money{};
	failing.bc_borrowing = 0.0;
	failing.loans = ogs::port_to_money(10000.0);
	failing.arrears = 200.0;
	ogs::CityHousingLoan loan;
	loan.id = "HMG-HOUSE-0-0";
	loan.bank_id = failing.id;
	loan.stratum = 0;
	loan.tier = 0;
	loan.units = 1.0;
	loan.principal = ogs::port_to_money(10000.0);
	loan.arrears = ogs::port_to_money(200.0);
	loan.rate = 0.05;
	loan.term_days = ogs::kMortgageTermDays;
	loan.state = ogs::HOUSING_LOAN_ACTIVE;
	house.housing_loans.push_back(loan);
	city.pop.stratum_debt[0] = ogs::port_to_money(10200.0);
	ogs::bank::ensure_reo_shape(failing, world.ws.cities.size());
	failing.reo_units[index][0] = 1.0;
	failing.reo_since_day[index][0] = 7;
	failing.reo_book_value = ogs::port_to_money(500.0);

	const double gap = ogs::bank_crisis::resolve(world.ws, failing.id);
	CHECK(gap == Approx(9800.0));
	// apply_loss zerou o claim hipotecario junto com o ativo do banco.
	REQUIRE(house.housing_loans.size() == 1);
	CHECK(house.housing_loans[0].principal.ticks == 0);
	CHECK(house.housing_loans[0].arrears.ticks == 0);
	CHECK(house.housing_loans[0].interest_carry == 0);
	CHECK(city.pop.stratum_debt[0].ticks == 0);
	CHECK(failing.loans.ticks == 0);
	CHECK(failing.arrears == Approx(0.0));
	CHECK(failing.name_status == "none");
	// Identidade de claims fecha sem orfaos.
	const ogs::balance::Ledger book = ogs::balance::ledger(
		world.ws, world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.household_debt == Approx(0.0));
	CHECK(book.household_arrears == Approx(0.0));
	CHECK(book.bank_loans
		== Approx(book.group_debt + book.household_debt).epsilon(1e-9));
	CHECK(book.bank_arrears
		== Approx(book.group_arrears + book.household_arrears)
			.epsilon(1e-9));
	// REO nao some (spec 5.3): banco liquidado sem sucessor segue alcancavel.
	CHECK(ogs::bank::reo_units_city(world.ws, index) == Approx(1.0));
	CHECK(ogs::bank::reo_book_value_city(world.ws, index)
		== Approx(500.0));
	ogs::Bank* holder = ogs::bank::reo_holder(world.ws, index, 0);
	REQUIRE(holder != nullptr);
	CHECK(holder->id == failing.id);
	CHECK(failing.reo_since_day[index][0] == 7);
}

TEST_CASE("moradia R7.3 bloqueio3: leilao/absorcao leva contrato hipotecario e REO ao sucessor") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world, false);
	enable_claims_mode(world);
	world.ws.banks_rework.resolution = true;
	const std::size_t index = world.city_index("HOUSE");
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Bank& failing = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePrivate);
	failing.name = "AAA Private";
	failing.name_status = "present";
	failing.share = 1.0;
	failing.cash = ogs::Money{};
	failing.deposits_funding = ogs::Money{};
	failing.deposits = ogs::port_to_money(20000.0);
	failing.capital = ogs::Money{};
	failing.bc_borrowing = 0.0;
	failing.loans = ogs::port_to_money(10000.0);
	failing.arrears = 200.0;
	failing.loans_count = 1;
	ogs::Bank& buyer = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRoleForeign);
	buyer.name = "AAA Foreign";
	buyer.name_status = "present";
	buyer.share = 0.0;
	buyer.cash = ogs::port_to_money(20000.0);
	buyer.loans = ogs::Money{};
	buyer.arrears = 0.0;
	buyer.deposits = ogs::Money{};
	buyer.deposits_funding = ogs::Money{};
	ogs::CityHousingLoan loan;
	loan.id = "HMG-HOUSE-0-0";
	loan.bank_id = failing.id;
	loan.stratum = 0;
	loan.tier = 0;
	loan.units = 1.0;
	loan.principal = ogs::port_to_money(10000.0);
	loan.arrears = ogs::port_to_money(200.0);
	loan.rate = 0.05;
	loan.term_days = ogs::kMortgageTermDays;
	loan.state = ogs::HOUSING_LOAN_ACTIVE;
	house.housing_loans.push_back(loan);
	city.pop.stratum_debt[0] = ogs::port_to_money(10200.0);
	ogs::bank::ensure_reo_shape(failing, world.ws.cities.size());
	failing.reo_units[index][0] = 1.0;
	failing.reo_since_day[index][0] = 7;
	failing.reo_book_value = ogs::port_to_money(500.0);

	const double gap = ogs::bank_crisis::resolve(world.ws, failing.id);
	CHECK(gap == Approx(9800.0));
	REQUIRE(house.housing_loans.size() == 1);
	const ogs::CityHousingLoan& moved = house.housing_loans[0];
	// O contrato hipotecario acompanha a carteira vendida no leilao.
	CHECK(moved.bank_id == buyer.id);
	CHECK(moved.principal == ogs::port_to_money(10000.0));
	CHECK(moved.arrears == ogs::port_to_money(200.0));
	CHECK(moved.state == ogs::HOUSING_LOAN_ACTIVE);
	CHECK(buyer.loans == ogs::port_to_money(10000.0));
	CHECK(buyer.arrears == Approx(200.0));
	CHECK(city.pop.stratum_debt[0] == ogs::port_to_money(10200.0));
	// A casca perdeu os saldos; o sucessor tem o REO (spec 5.3: nao some).
	CHECK(failing.loans.ticks == 0);
	CHECK(failing.arrears == Approx(0.0));
	CHECK(failing.reo_book_value.ticks == 0);
	REQUIRE(buyer.reo_units.size() > index);
	CHECK(buyer.reo_units[index][0] == Approx(1.0));
	CHECK(buyer.reo_since_day[index][0] == 7);
	CHECK(buyer.reo_book_value == ogs::port_to_money(500.0));
	CHECK(ogs::bank::reo_units_city(world.ws, index) == Approx(1.0));
	ogs::Bank* holder = ogs::bank::reo_holder(world.ws, index, 0);
	REQUIRE(holder != nullptr);
	CHECK(holder->id == buyer.id);
	// Identidade de claims fecha com o contrato no sucessor.
	const ogs::balance::Ledger book = ogs::balance::ledger(
		world.ws, world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.bank_loans
		== Approx(book.group_debt + book.household_debt).epsilon(1e-9));
	CHECK(book.bank_arrears
		== Approx(book.group_arrears + book.household_arrears)
			.epsilon(1e-9));
	CHECK(book.household_debt == Approx(10000.0));
	CHECK(book.household_arrears == Approx(200.0));
}

TEST_CASE("moradia R7.3 bloqueio2: onus mensal usa renda acumulada e fica no teto com queda de renda") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_credit_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::Pop& pop = world.city("HOUSE").pop;
	pop.stratum_people[0] = 100.0;
	pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	pop.savings = ogs::household_savings_sum(pop);
	world.ws.cadence.monthly_period = 30;
	for (int d = 0; d < 30; ++d) {
		world.ws.day = d;
		pop.disposable = ogs::port_to_money(12000.0);
		world.core.phase_housing();
	}
	REQUIRE(house.rent_paid_month > 0.0);
	REQUIRE(house.rent_income_month > 0.0);
	// No dia do fechamento (offset 0 == dia 30) a renda corrente despenca.
	// A medicao antiga dividia o aluguel do mes por esta renda de um unico
	// dia e estourava o teto 0.40; a base acumulada do periodo segura o ratio.
	world.ws.day = 30;
	pop.disposable = ogs::port_to_money(1.0);
	world.core.phase_housing();
	CHECK(house.rent_burden > 0.0);
	CHECK(house.rent_burden <= ogs::kHousingRentBurdenCap + 1e-9);
}
