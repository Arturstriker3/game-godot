// D-154 - clamp do settle pre-pago e dos consumos institucionais que derivam
// a quantidade de um pagamento em ticks arredondado para cima.
//
// Cobre a familia do estoque negativo (`flour` em MEX-CHI >100 d e o paper de
// FRA-PAR):
//   * `settle_shipment` FirmOnly com `cap_by_payable` + `reconcile_to_paid`
//     nao debita alem do `amount` (o `paid` pode exceder `total_cost` em ate
//     0,5 tick);
//   * `consume_government`, `action_storage_trade` (governo) e
//     `gold_trade` (compra do cofre) nao deixam o estoque negativo;
//   * `snapshot_state`/`restore_state` devolvem `ws.housing` junto com o banco,
//     preservando contratos hipotecarios ativos e fechando o `balance::ledger`.
#include "doctest/doctest.h"
#include "block_world.h"
#include "pocket_world.h"

#include "sim/actions.h"
#include "sim/balance.h"
#include "sim/bank.h"
#include "sim/exchange.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/storage.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

using doctest::Approx;

namespace {

void seed_firm_cash(ogs::test::PocketWorld& world, double firm) {
	for (ogs::City& city : world.ws.cities) {
		city.firm_cash = ogs::port_to_money(firm);
		city.service_cash = ogs::port_to_money(0.0);
		city.government_budget = ogs::port_to_money(0.0);
	}
	world.core.set_regional_cash(false);
}

void setup_housing_base(ogs::test::BlockWorld& world) {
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
	house.credit_day = -1;
	house.credit_today = 0;
	house.service_day = -1;
	for (int s = 0; s < 5; ++s) {
		house.last_purchase_day[s] = -1;
		house.credit_default_day[s] = -1;
	}
}

void inject_housing_loan(ogs::test::BlockWorld& world, ogs::Bank& bank,
		const std::string& id, int stratum, ogs::Money principal,
		double rate) {
	const std::size_t index = world.city_index("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	ogs::City& city = world.city("HOUSE");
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
	bank.loans += principal;
	bank.deposits += principal;
	city.pop.stratum_debt[stratum] += principal;
}

}  // namespace

TEST_CASE("D-154: settle FirmOnly reconcilia sem debitar alem do lote") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	seed_firm_cash(world, 1000.0);
	ogs::City& seller = world.ws.cities[0];
	ogs::City& buyer = world.ws.cities[1];
	const double amount = 0.00002625025;
	const double delivered = 40.0;
	seller.markets[wheat].stock = amount;
	buyer.markets[wheat].price = 38.548648195;
	// total_cost = 0.00105001 -> round para 11 ticks = 0.0011;
	// paid/delivered = 0.0000275 > amount (excesso de 1,24975e-6 t).
	ogs::ArbOffer offer;
	offer.seller_index = 0;
	offer.origin_anchor = 37.896;
	offer.unit_freight = 2.104;
	offer.unit_tariff = 0.0;
	offer.delivered = delivered;
	offer.sort_cost = delivered;
	ogs::ShipmentParams params;
	params.payment = ogs::ShipmentPaymentMode::FirmOnly;
	params.cap_by_payable = true;
	params.reconcile_to_paid = true;
	const std::int64_t money_before = world.core.money_total_ticks();
	const ogs::ArbShipmentResult settled =
		world.core.settle_shipment_for_test(
			wheat, 1, 0, offer, amount, -1, -1, params);
	REQUIRE(settled.settled);
	CHECK(settled.paid == Approx(0.0011).epsilon(1e-12));
	CHECK(settled.amount <= amount);
	CHECK(settled.amount == Approx(amount).epsilon(1e-12));
	CHECK(seller.markets[wheat].stock >= 0.0);
	CHECK(seller.markets[wheat].stock == Approx(0.0).epsilon(1e-12));
	CHECK(seller.markets[wheat].sold == Approx(amount).epsilon(1e-12));
	CHECK(seller.exported[wheat] == Approx(amount).epsilon(1e-12));
	// A transferencia privada inteira fecha em ticks exatos.
	CHECK(world.core.money_total_ticks() == money_before);
}

TEST_CASE("D-154: consume_government nao deixa estoque negativo") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	seed_firm_cash(world, 1000.0);
	ogs::City& city = world.ws.cities[0];
	world.ws.needs_loaded = true;
	world.ws.government_products.clear();
	world.ws.government_products.push_back(wheat);
	world.ws.government_per_capita_day.clear();
	world.ws.government_per_capita_day.push_back(1.0);
	city.simulation_population = 1000.0;
	city.government_budget = ogs::port_to_money(1000.0);
	ogs::Market& market = city.markets[wheat];
	market.price = 1.0;
	// 0,0000525 * 1,0 = 0,0000525 -> arredonda para 1 tick = 0,0001 >
	// estoque vivo (antes o debito deixava stock = -0,0000475).
	const double stock = 0.0000525;
	market.stock = stock;
	ogs::CityAccumScratch scratch;
	scratch.n_products = static_cast<std::size_t>(world.ws.products);
	scratch.consumed_total.assign(scratch.n_products, 0.0);
	scratch.consumed_today.assign(scratch.n_products, 0.0);
	world.core.consume_government(city, scratch, 0);
	CHECK(market.stock >= 0.0);
	CHECK(market.stock == Approx(0.0).epsilon(1e-12));
	CHECK(market.sold == Approx(stock).epsilon(1e-12));
	CHECK(city.government_goods_spend == Approx(0.0001).epsilon(1e-12));
	CHECK(scratch.consumed_today[static_cast<std::size_t>(wheat)]
		== Approx(stock).epsilon(1e-12));
}

TEST_CASE("D-154: action_storage_trade governo nao deixa estoque negativo") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	seed_firm_cash(world, 1000.0);
	ogs::rebuild_storage_indexes(world.ws);
	ogs::set_storage_product_type(world.ws, wheat, ogs::STORAGE_GENERAL);
	ogs::add_storage_capacity(world.ws, 0, ogs::STORAGE_GENERAL,
		ogs::STORAGE_GOVERNMENT, 10.0);
	ogs::rebuild_storage_indexes(world.ws);
	ogs::City& city = world.ws.cities[0];
	city.government_budget = ogs::port_to_money(1.0);
	ogs::Market& market = city.markets[wheat];
	market.price = 1.0;
	const double stock = 0.0000525;
	market.stock = stock;
	const ogs::StorageTradeResult traded = ogs::action_storage_trade(
		world.ws, world.core, city.id, ogs::STORAGE_GENERAL,
		ogs::STORAGE_GOVERNMENT, wheat, 5.0, true, false);
	REQUIRE(traded.ok);
	CHECK(market.stock >= 0.0);
	CHECK(market.stock == Approx(0.0).epsilon(1e-12));
	CHECK(traded.tons == Approx(stock).epsilon(1e-12));
	CHECK(traded.value == Approx(0.0001).epsilon(1e-12));
	const ogs::StorageSite& site = world.ws.storage_sites[0];
	CHECK(site.stock[static_cast<std::size_t>(wheat)]
		== Approx(stock).epsilon(1e-12));
}

TEST_CASE("D-154: gold_trade compra do cofre nao deixa estoque negativo") {
	ogs::test::PocketWorld world;
	const int wheat = world.product("wheat");
	REQUIRE(wheat >= 0);
	seed_firm_cash(world, 1000.0);
	// O pocket_world nao tem o bem "gold"; o teste usa um alias para o indice
	// de wheat em um mundo isolado (a porta le `product_lookup["gold"]`).
	const int gold = wheat;
	world.ws.product_lookup["gold"] = gold;
	ogs::rebuild_storage_indexes(world.ws);
	ogs::set_storage_product_type(world.ws, gold, ogs::STORAGE_VAULT);
	ogs::add_storage_capacity(world.ws, 0, ogs::STORAGE_VAULT,
		ogs::STORAGE_GOVERNMENT, 10.0);
	ogs::rebuild_storage_indexes(world.ws);
	ogs::Currency currency;
	currency.code = "XGS";
	currency.nations.push_back("AAA");
	world.ws.currency_by_code[currency.code] = 0;
	world.ws.currencies.push_back(currency);
	ogs::City& city = world.ws.cities[0];
	city.government_budget = ogs::port_to_money(1.0);
	ogs::Market& market = city.markets[gold];
	market.price = 1.0;
	const double stock = 0.0000525;
	market.stock = stock;
	const ogs::exchange::GoldTrade bought =
		ogs::exchange::gold_trade(world.ws, "XGS", 5.0, true);
	REQUIRE(bought.ok);
	CHECK(market.stock >= 0.0);
	CHECK(market.stock == Approx(0.0).epsilon(1e-12));
	CHECK(bought.tons == Approx(stock).epsilon(1e-12));
	CHECK(bought.value == Approx(0.0001).epsilon(1e-12));
	const ogs::StorageSite& vault = world.ws.storage_sites[0];
	CHECK(vault.stock[static_cast<std::size_t>(gold)]
		== Approx(stock).epsilon(1e-12));
}

TEST_CASE("D-154: snapshot/restore preserva housing e contratos ativos") {
	ogs::test::BlockWorld world("housing_1c.json");
	setup_housing_base(world);
	const std::size_t index = world.city_index("HOUSE");
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.name = "AAA Public Bank";
	bank.name_status = "present";
	bank.share = 1.0;
	bank.loans = ogs::Money{};
	bank.deposits = ogs::Money{};
	bank.arrears = 0.0;
	bank.cash = ogs::port_to_money(50.0);
	ogs::City& city = world.city("HOUSE");
	ogs::CityHousing& house = world.ws.housing[index];
	const ogs::Money principal = ogs::port_to_money(90.0);
	inject_housing_loan(world, bank, "HMG-HOUSE-0-0", 0, principal, 0.073);
	city.pop.stratum_savings[0] = ogs::port_to_money(1000000.0);
	city.pop.savings = ogs::household_savings_sum(city.pop);
	world.ws.day = 4;
	// O prologo tira o retrato do estado pre-dia em `ws.snapshot_buffer` e
	// avanca o dia para 5 (mesma porta usada pelo tick real).
	world.core.prologue();
	REQUIRE(!world.ws.snapshot_buffer.housing.empty());
	REQUIRE(world.ws.snapshot_buffer.housing[index].housing_loans.size() == 1);
	// Avanca o servico hipotecario do dia: o banco/cidade E o housing mudam.
	ogs::Money delta{};
	REQUIRE(ogs::bank::service_housing_loans_city(
		world.ws, world.core, index, &delta));
	CHECK(world.ws.housing[index].housing_loans[0].principal.ticks
		< principal.ticks);
	CHECK(world.ws.housing[index].service_day == 5);
	CHECK(world.ws.housing[index].credit_principal_paid.ticks > 0);
	// Reverte o dia: o retrato precisa devolver housing junto com banco/cidade.
	world.core.restore_state(world.ws.snapshot_buffer);
	CHECK(world.ws.day == 4);
	const ogs::CityHousing& restored = world.ws.housing[index];
	REQUIRE(restored.housing_loans.size() == 1);
	CHECK(restored.housing_loans[0].id == "HMG-HOUSE-0-0");
	CHECK(restored.housing_loans[0].principal.ticks == principal.ticks);
	CHECK(restored.housing_loans[0].arrears.ticks == 0);
	CHECK(restored.housing_loans[0].days_overdue == 0);
	CHECK(restored.housing_loans[0].state == ogs::HOUSING_LOAN_ACTIVE);
	CHECK(restored.housing_loans[0].interest_carry == 0);
	CHECK(restored.service_day == -1);
	CHECK(restored.credit_principal_paid.ticks == 0);
	CHECK(restored.credit_interest_paid.ticks == 0);
	CHECK(restored.condition == Approx(1.0));
	// Identidade de claims: banco restaurado == contratos/arrears restaurados.
	const ogs::balance::Ledger book = ogs::balance::ledger(
		world.ws, world.core.money_total(), world.core.money_total_ticks());
	CHECK(book.household_debt == Approx(90.0));
	CHECK(book.household_arrears == Approx(0.0));
	CHECK(book.bank_loans
		== Approx(book.group_debt + book.household_debt).epsilon(1e-9));
	CHECK(book.bank_arrears
		== Approx(book.group_arrears + book.household_arrears).epsilon(1e-9));
	CHECK(book.financial_sum() == Approx(0.0).epsilon(1e-6));
}
