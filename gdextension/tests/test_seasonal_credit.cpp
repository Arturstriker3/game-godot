// §13 (R6) - CRÉDITO DE SAFRA (custeio) no mundo de bolso.
//
// O fixture NÃO é dado de jogo: os números existem para provar elegibilidade,
// dimensionamento, tudo-ou-nada, ciclo conservado (tomada/consumo/estorno),
// servicing/amortização, calote e a recusa S6 da safra seguinte. Todos os
// valores monetários comparados são `Money` (ticks) — tolerância zero onde o
// teste lê o ledger.
#include "doctest/doctest.h"
#include "pocket_world.h"

#include "sim/agriculture_demand.h"
#include "sim/bank.h"
#include "sim/balance.h"
#include "sim/deposit.h"
#include "sim/save/money_io.h"
#include "sim/save_state.h"
#include "sim/seasonal_credit.h"
#include "sim/sim_core.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

void enable_banks(ogs::test::PocketWorld& world) {
	world.ws.regional_cash = true;
	ogs::BanksRework cfg;
	cfg.enabled = true;
	cfg.capital = true;
	cfg.deposits = true;
	world.core.set_banks_rework(cfg);
}

ogs::Bank& present_bank(ogs::test::PocketWorld& world) {
	ogs::Bank& bank = ogs::bank::ensure(world.ws, "AAA",
		ogs::bank::kRolePublic);
	bank.name = "AAA Public Bank";
	bank.name_status = "present";
	bank.share = 1.0;
	return bank;
}

ogs::Group& group_by_id(ogs::test::PocketWorld& world,
		const std::string& id) {
	for (ogs::Group& group : world.ws.groups) {
		if (group.id == id) {
			return group;
		}
	}
	throw std::runtime_error("pocket_world: grupo ausente: " + id);
}

int refusal_count(const ogs::WorldState& ws, const char* reason) {
	const auto found = ws.seasonal_credit_refused.find(reason);
	return found == ws.seasonal_credit_refused.end() ? 0 : found->second;
}

// Mundo canônico do §13: banco público com folga, fazenda de trigo de AGRA
// pertencente ao grupo AAA_WOOD, produto "fertilizer" mapeado para o bem de
// preço controlado do fixture, plano com plantio em doy 11..40 (lead 10 =>
// concessão no dia 0: today doy 1, plant_delta 10).
struct SeasonalCase {
	ogs::Building* farm = nullptr;
	ogs::Group* group = nullptr;
	ogs::Bank* bank = nullptr;
	int wheat = -1;
	int fert = -1;
};

SeasonalCase prepare(ogs::test::PocketWorld& world) {
	enable_banks(world);
	world.ws.bank_credit_enabled = true;
	world.ws.crisis.enabled = false;
	world.ws.day = 0;
	world.ws.day0_goods = false;
	world.ws.bank_seasonal_credit_enabled = true;
	world.ws.bank_seasonal_credit_lead_days = 10;
	world.ws.bank_seasonal_credit_revenue_share = 0.5;
	world.ws.bank_seasonal_credit_max_per_nation_day = 24;
	for (auto& row : world.ws.banks) {
		row.second.name_status = "none";
		row.second.loans = ogs::Money{};
		row.second.deposits = ogs::Money{};
		row.second.deposits_funding = ogs::Money{};
		row.second.arrears = 0.0;
		row.second.cash = ogs::Money{};
		row.second.capital = ogs::Money{};
		row.second.bc_borrowing = 0.0;
	}
	ogs::Bank& bank = present_bank(world);
	bank.capital = ogs::port_to_money(1e9);
	bank.cash = ogs::port_to_money(1e9);
	bank.capital_ratio_target = 0.10;
	ogs::Group& group = group_by_id(world, "AAA_WOOD");
	group.cash = ogs::Money{};
	group.debt = ogs::Money{};
	group.debt_claims.clear();
	group.credit_arrears = 0.0;
	group.credit_defaults = 0;
	group.credit_default_days = 0;
	group.credit_renegotiations = 1;
	group.credit_repaid = 0.0;
	group.credit_season_total = ogs::Money{};
	group.credit_season_outstanding = ogs::Money{};
	group.credit_season_today = ogs::Money{};
	group.credit_season_count = 0;
	group.credit_season_day = -1;
	world.ws.seasonal_credit_granted = ogs::Money{};
	world.ws.seasonal_credit_refunded = ogs::Money{};
	world.ws.seasonal_credit_repaid = ogs::Money{};
	world.ws.seasonal_credit_count = 0;
	world.ws.seasonal_credit_defaults = 0;
	world.ws.seasonal_credit_day = -1;
	world.ws.seasonal_credit_per_nation_today.clear();
	world.ws.seasonal_credit_refused.clear();
	for (ogs::Building& building : world.ws.buildings) {
		building.profit = ogs::port_to_money(1e9);
	}
	for (ogs::City& city : world.ws.cities) {
		city.unified_cash = false;
		city.firm_cash = ogs::Money{};
		city.service_cash = ogs::Money{};
		city.firm_sub = ogs::Money{};
		city.service_sub = ogs::Money{};
		city.agri_seasonal_credit_room.clear();
	}
	ogs::deposit::link(world.ws);
	// O fixture de bolso não tem o bem "fertilizer"; renomeia o 13º produto
	// (índice 9) no teste para o `rebuild_crop_indexes` achar o bem pelo nome.
	const int old_fert = world.product("ammo");
	REQUIRE(old_fert >= 0);
	world.ws.product_names[static_cast<std::size_t>(old_fert)] =
		"fertilizer";
	world.ws.product_lookup.erase("ammo");
	world.ws.product_lookup["fertilizer"] = old_fert;
	const int wheat = world.product("wheat");
	const int fert = world.product("fertilizer");
	REQUIRE(wheat >= 0);
	REQUIRE(fert >= 0);
	world.ws.fertilizer_product = fert;
	world.ws.cities[0].markets[fert].price = 200.0;
	world.ws.cities[0].markets[wheat].price = 40.0;
	ogs::Building* farm = world.building("AGRA_FARM");
	REQUIRE(farm != nullptr);
	farm->owner = "national:AAA_WOOD";
	farm->jobs = 0.0;
	farm->wage = 0.0;
	farm->opex = ogs::port_to_money(10.0);
	farm->output_scale = 1.0;
	farm->capacity = 10.0;
	farm->last_utilization = 1.0;
	ogs::CropSeasonPlan season;
	season.plant_start_doy = 11;
	season.plant_end_doy = 40;
	season.harvest_start_doy = 100;
	season.harvest_end_doy = 140;
	season.share = 1.0;
	world.core.set_crop_plan("AGRA", wheat, 100.0, 2.0, {season});
	world.core.set_fertilizer_n("AGRA", wheat, 30.0);
	SeasonalCase out;
	out.farm = farm;
	out.group = &group;
	out.bank = &bank;
	out.wheat = wheat;
	out.fert = fert;
	return out;
}

double claim_principal(const ogs::Group& group, const std::string& bank_id) {
	for (const ogs::BankLoan& claim : group.debt_claims) {
		if (claim.bank_id == bank_id) {
			return ogs::port_to_double(claim.principal);
		}
	}
	return 0.0;
}

}  // namespace

TEST_CASE("SeasonalCredit: elegibilidade e cadencia pela janela do CropPlan") {
	SUBCASE("plant_delta == lead concede uma linha e carimba o caixa") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		world.core.phase_seasonal_credit();
		CHECK(ogs::port_to_double(
			world.ws.seasonal_credit_granted) == Approx(2600.0));
		CHECK(world.ws.seasonal_credit_count == 1);
		CHECK(c.group->credit_season_count == 1);
		CHECK(ogs::port_to_double(c.group->credit_season_outstanding)
			== Approx(2600.0));
		CHECK(ogs::port_to_double(c.group->credit_season_today)
			== Approx(2600.0));
		CHECK(c.group->credit_season_day == world.ws.day);
		CHECK(ogs::port_to_double(
			world.ws.cities[0].agri_seasonal_credit_room_total(c.fert))
			== Approx(2600.0));
		CHECK(claim_principal(*c.group, c.bank->id) == Approx(2600.0));
		CHECK(ogs::port_to_double(c.bank->loans) == Approx(2600.0));
		CHECK(ogs::port_to_double(c.bank->deposits) == Approx(2600.0));
		CHECK(ogs::port_to_double(c.group->debt) == Approx(2600.0));
		CHECK(ogs::port_to_double(c.group->cash) == Approx(0.0));
	}

	SUBCASE("lead+1 nao concede (a cadencia e' o calendario)") {
		ogs::test::PocketWorld world;
		SeasonalCase c = prepare(world);
		// Mesmo plano com inicio 12: day0 doy1 => delta 11 > lead 10.
		const int wheat = c.wheat;
		ogs::CropSeasonPlan season;
		season.plant_start_doy = 12;
		season.plant_end_doy = 40;
		season.harvest_start_doy = 100;
		season.harvest_end_doy = 140;
		season.share = 1.0;
		world.core.set_crop_plan("AGRA", wheat, 100.0, 2.0, {season});
		world.core.set_fertilizer_n("AGRA", wheat, 30.0);
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(world.ws.seasonal_credit_granted.ticks == 0);
		CHECK(world.ws.seasonal_credit_refused.empty());
		CHECK(ogs::port_to_double(c.group->debt) == Approx(0.0));
		CHECK(ogs::port_to_double(c.bank->loans) == Approx(0.0));
	}

	SUBCASE("depois do inicio da janela nao financia retroativo") {
		ogs::test::PocketWorld world;
		SeasonalCase c = prepare(world);
		// day 2 => doy 3, depois do inicio (doy 1..10) de uma janela nova.
		ogs::CropSeasonPlan season;
		season.plant_start_doy = 1;
		season.plant_end_doy = 10;
		season.harvest_start_doy = 100;
		season.harvest_end_doy = 140;
		season.share = 1.0;
		world.core.set_crop_plan("AGRA", c.wheat, 100.0, 2.0, {season});
		world.core.set_fertilizer_n("AGRA", c.wheat, 30.0);
		world.ws.day = 2;
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(ogs::port_to_double(c.group->debt) == Approx(0.0));
	}

	SUBCASE("plano sem safra nao concede") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		REQUIRE(!world.ws.crop_plans.empty());
		world.ws.crop_plans[0].season_count = 0;
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(c.group->debt.ticks == 0);
	}

	SUBCASE("fazenda private fica fora (sem_dono)") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		c.farm->owner = "private";
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(refusal_count(world.ws, "sem_dono") == 1);
		CHECK(c.group->debt.ticks == 0);
		CHECK(world.ws.seasonal_credit_granted.ticks == 0);
	}
}

TEST_CASE("SeasonalCredit: dimensionamento e tudo-ou-nada") {
	SUBCASE("requested = min(shortfall + folha, cap, limite)") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		// fert 10 t x 200 = 2000; folha/opex 10 x 30 = 300 (janela 30 d);
		// shortfall 2300; requested = min(2300+300, 0,5*8000=4000, limite) =
		// 2600; min_ok = 2300.
		world.core.phase_seasonal_credit();
		CHECK(ogs::port_to_double(
			world.ws.seasonal_credit_granted) == Approx(2600.0));
		CHECK(ogs::port_to_double(c.group->credit_season_total)
			== Approx(2600.0));
	}

	SUBCASE("preco baixo capa pelo revenue_share x receita esperada") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		// preco do trigo 15: expected_rev = 3000, cap = 1500; caixa da
		// cidade 1000 => shortfall 1300; requested = min(1600, 1500, limit) =
		// 1500 >= 1300 (tudo-ou-nada passa).
		world.ws.cities[0].markets[c.wheat].price = 15.0;
		world.ws.cities[0].firm_cash = ogs::port_to_money(1000.0);
		world.core.phase_seasonal_credit();
		CHECK(ogs::port_to_double(
			world.ws.seasonal_credit_granted) == Approx(1500.0));
		CHECK(ogs::port_to_double(
			world.ws.cities[0].agri_seasonal_credit_room_total(c.fert))
			== Approx(1500.0));
	}

	SUBCASE("cap menor que o insumo recusa 'cap' (tudo ou nada)") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		// preco 15, cap 1500 < shortfall 2300: nao emite divida sem insumo.
		world.ws.cities[0].markets[c.wheat].price = 15.0;
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(refusal_count(world.ws, "cap") == 1);
		CHECK(c.group->debt.ticks == 0);
		CHECK(c.bank->loans.ticks == 0);
	}

	SUBCASE("limite do tomador morde (projected_margin pequeno)") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		// share=1,0 tira o cap da frente; caixa da cidade 2200 => shortfall
		// 100; folha 300 => requested base 400; limite projetado ~200.
		world.ws.bank_seasonal_credit_revenue_share = 1.0;
		world.ws.cities[0].firm_cash = ogs::port_to_money(2200.0);
		const ogs::balance::GroupSheet before =
			ogs::balance::group_sheet(world.ws, *c.group);
		const double assets = before.net_worth() + before.debt;
		REQUIRE(assets > 400.0);
		c.group->debt = ogs::port_to_money((assets - 200.0) / 2.0);
		world.core.phase_seasonal_credit();
		REQUIRE(world.ws.seasonal_credit_count == 1);
		CHECK(ogs::port_to_double(
			world.ws.seasonal_credit_granted) == Approx(200.0).epsilon(1e-6));
	}

	SUBCASE("tudo ou nada: capacidade do banco abaixo do insumo nao muta nada") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		// capital 50 @ alvo 10% => capacidade ~500 < shortfall 2300.
		c.bank->capital = ogs::port_to_money(50.0);
		c.bank->cash = ogs::port_to_money(50.0);
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(world.ws.seasonal_credit_granted.ticks == 0);
		CHECK(refusal_count(world.ws, "banco") == 1);
		CHECK(c.group->debt.ticks == 0);
		CHECK(c.group->cash.ticks == 0);
		CHECK(c.bank->loans.ticks == 0);
		CHECK(world.ws.cities[0].firm_cash.ticks == 0);
		CHECK(world.ws.cities[0].agri_seasonal_credit_room.empty());
		CHECK(c.group->credit_season_outstanding.ticks == 0);
	}

	SUBCASE("flag desligada e/ou shortfall <= 0 nao mexe em nada") {
		ogs::test::PocketWorld world;
		const SeasonalCase c = prepare(world);
		world.ws.bank_seasonal_credit_enabled = false;
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_granted.ticks == 0);
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(world.ws.seasonal_credit_refused.empty());
		CHECK(world.ws.seasonal_credit_day == -1);
		CHECK(c.group->credit_season_day == -1);
		CHECK(c.group->debt.ticks == 0);
		CHECK(world.ws.cities[0].agri_seasonal_credit_room.empty());

		world.ws.bank_seasonal_credit_enabled = true;
		// Caixa da cidade cobre o insumo inteiro (2300): sem shortfall.
		world.ws.cities[0].firm_cash = ogs::port_to_money(5000.0);
		world.core.phase_seasonal_credit();
		CHECK(world.ws.seasonal_credit_granted.ticks == 0);
		CHECK(world.ws.seasonal_credit_count == 0);
		CHECK(world.ws.seasonal_credit_refused.empty());
		CHECK(world.ws.seasonal_credit_day == -1);
		CHECK(c.group->debt.ticks == 0);
		CHECK(world.ws.cities[0].agri_seasonal_credit_room.empty());
	}
}

TEST_CASE("SeasonalCredit: ciclo conservado (tomada, consumo do carimbo, estorno)") {
	ogs::test::PocketWorld world;
	const SeasonalCase c = prepare(world);
	const double money0 = world.core.money_total();
	const double reserve0 = c.group->working_capital_reserve();
	const double b2b0 = c.group->b2b_spend_today;
	world.core.phase_seasonal_credit();
	REQUIRE(world.ws.seasonal_credit_count == 1);
	const double granted = ogs::port_to_double(
		world.ws.seasonal_credit_granted);
	REQUIRE(granted == Approx(2600.0));

	// I1 (emissão/bancário) + I2 (soma debt == soma bank.loans) + I4 (reserva).
	CHECK(world.core.money_total() - money0 == Approx(granted));
	CHECK(ogs::port_to_double(c.group->debt) == Approx(granted));
	CHECK(ogs::port_to_double(c.bank->loans) == Approx(granted));
	CHECK(claim_principal(*c.group, c.bank->id) == Approx(granted));
	CHECK(c.group->working_capital_reserve() == Approx(reserve0));
	CHECK(c.group->b2b_spend_today == Approx(b2b0));
	CHECK(world.ws.bank_money_today == Approx(granted));

	// O lote do fertilizante consome o carimbo sem criar/destruir dinheiro.
	const double money_after_grant = world.core.money_total();
	ogs::City& city = world.ws.cities[0];
	const ogs::Money consumed = ogs::seasonal_credit::consume_stamp(
		city, c.fert, 1000.5);
	CHECK(consumed.ticks == ogs::port_to_money_floor(1000.5).ticks);
	CHECK(ogs::port_to_double(city.agri_seasonal_credit_room_total(
		c.fert)) == Approx(granted - ogs::port_to_double(consumed)));
	CHECK(world.core.money_total() == Approx(money_after_grant));

	// Estorno do não usado no último dia da janela: cidade -> grupo -> banco,
	// o MESMO Money reduz o principal (soma-zero; M1 destruído registrado).
	const int close_day = city.agri_seasonal_credit_room.front().close_day;
	REQUIRE(close_day > world.ws.day);
	world.ws.day = close_day;
	const double money_before_refund = world.core.money_total();
	const double city_before = ogs::port_to_double(city.firm_cash);
	const double stamp_before = ogs::port_to_double(
		city.agri_seasonal_credit_room_total(c.fert));
	const double outstanding_before = ogs::port_to_double(
		c.group->credit_season_outstanding);
	const ogs::Money refunded = ogs::seasonal_credit::refund_due(
		world.ws, city);
	REQUIRE(refunded.ticks > 0);
	const double refunded_units = ogs::port_to_double(refunded);
	CHECK(refunded_units == Approx(stamp_before));
	CHECK(ogs::port_to_double(city.firm_cash)
		== Approx(city_before - refunded_units));
	CHECK(ogs::port_to_double(c.group->cash) == Approx(0.0));
	CHECK(ogs::port_to_double(c.group->debt)
		== Approx(granted - refunded_units));
	CHECK(ogs::port_to_double(c.bank->loans)
		== Approx(granted - refunded_units));
	CHECK(ogs::port_to_double(c.bank->deposits)
		== Approx(granted - refunded_units));
	CHECK(claim_principal(*c.group, c.bank->id)
		== Approx(granted - refunded_units));
	CHECK(ogs::port_to_double(c.group->credit_season_outstanding)
		== Approx(outstanding_before - refunded_units));
	CHECK(ogs::port_to_double(world.ws.seasonal_credit_refunded)
		== Approx(refunded_units));
	CHECK(city.agri_seasonal_credit_room_total(c.fert).ticks == 0);
	CHECK(money_before_refund - world.core.money_total()
		== Approx(refunded_units));
	// `bank_money_today` registrou a criação (concessão) e a destruição
	// (estorno): o invariante do dia fecha com o delta líquido.
	CHECK(world.ws.bank_money_today == Approx(granted - refunded_units));
}

TEST_CASE("SeasonalCredit: servicing e amortizacao na colheita") {
	ogs::test::PocketWorld world;
	const SeasonalCase c = prepare(world);
	world.core.phase_seasonal_credit();
	REQUIRE(world.ws.seasonal_credit_count == 1);
	const double granted = ogs::port_to_double(
		world.ws.seasonal_credit_granted);

	// Banco com outro tomador: o depósito criado pelo empréstimo precisa
	// lastrear também o juro pago em caixa (mesmo fixture do S12).
	ogs::Group& other = group_by_id(world, "AAA_FUEL");
	double other_out = 0.0;
	std::string other_error;
	REQUIRE_MESSAGE(ogs::bank::lend(world.ws, other.id, 1000.0,
		&other_out, &other_error), other_error);
	other.cash = ogs::Money{};
	const double bank_loans0 = ogs::port_to_double(c.bank->loans);

	// Dia seguinte: juro do dia é cobrado sobre o principal; sem caixa, vira
	// atraso e o principal NÃO cai (carência natural até a colheita).
	world.ws.day = 1;
	double money_delta = 0.0;
	ogs::bank::phase(world.ws, &money_delta);
	CHECK(c.group->credit_arrears > 0.0);
	CHECK(ogs::port_to_double(c.group->debt) == Approx(granted));
	CHECK(ogs::port_to_double(c.group->credit_season_outstanding)
		== Approx(granted));

	// Colheita: receita no caixa do grupo -> amortização por fração do
	// excedente (repay_share 0,5) reduz debt, bank.loans e a fatia sazonal.
	c.group->cash = ogs::port_to_money(2000.0);
	ogs::bank::phase(world.ws, &money_delta);
	const double repaid = ogs::port_to_double(
		world.ws.seasonal_credit_repaid);
	CHECK(repaid > 0.0);
	CHECK(repaid < granted);
	CHECK(ogs::port_to_double(c.group->credit_season_outstanding)
		== Approx(granted - repaid).epsilon(1e-9));
	CHECK(ogs::port_to_double(c.group->debt)
		== Approx(granted - repaid).epsilon(1e-9));
	CHECK(ogs::port_to_double(c.bank->loans)
		== Approx(bank_loans0 - repaid).epsilon(1e-9));
	CHECK(claim_principal(*c.group, c.bank->id)
		== Approx(granted - repaid).epsilon(1e-9));

	// Segunda receita quita o principal restante dos dois lados.
	c.group->cash += ogs::port_to_money(10000.0);
	ogs::bank::phase(world.ws, &money_delta);
	CHECK(ogs::port_to_double(c.group->credit_season_outstanding)
		== Approx(0.0).epsilon(1e-6));
	CHECK(ogs::port_to_double(c.group->debt) == Approx(0.0).epsilon(1e-6));
	CHECK(claim_principal(*c.group, c.bank->id) == Approx(0.0).epsilon(1e-6));
	CHECK(ogs::port_to_double(c.bank->loans)
		== Approx(bank_loans0 - granted).epsilon(1e-6));
	CHECK(ogs::port_to_double(world.ws.seasonal_credit_repaid)
		== Approx(granted).epsilon(1e-6));
}

TEST_CASE("SeasonalCredit: calote existente e S6 na safra seguinte") {
	ogs::test::PocketWorld world;
	SeasonalCase c = prepare(world);
	world.core.phase_seasonal_credit();
	REQUIRE(c.group->credit_season_outstanding.ticks > 0);
	const double granted = ogs::port_to_double(
		world.ws.seasonal_credit_granted);

	// Insolvência por net_worth < 0 no prazo (default_days = 1): a execução
	// usa principal/atraso correntes e baixa o resto no banco (cfa67681).
	c.group->debt = ogs::port_to_money(1e9);
	REQUIRE(c.group->debt_claims.size() == 1);
	c.group->debt_claims[0].principal = ogs::port_to_money(1e9);
	c.bank->loans = ogs::port_to_money(1e9);
	c.group->cash = ogs::Money{};
	c.group->credit_default_days = 1;
	c.bank->deposits = ogs::Money{};
	world.ws.bank_default_days = 1;
	double money_delta = 0.0;
	ogs::bank::phase(world.ws, &money_delta);
	CHECK(c.group->credit_defaults > 0);
	CHECK(world.ws.seasonal_credit_defaults == 1);
	CHECK(c.group->credit_season_outstanding.ticks == 0);
	CHECK(c.group->debt.ticks == 0);
	CHECK(c.bank->loans.ticks == 0);

	// Safra seguinte (mesmo plano, ano da janela seguinte): S6 recusa por
	// inadimplência até sanear; nenhum contrato novo é emitido "para ver".
	world.ws.day = 365;  // 2027-12-31 + 1 = 2028-01-01; doy 1, delta 10.
	world.core.phase_seasonal_credit();
	CHECK(world.ws.seasonal_credit_count == 1);
	CHECK(ogs::port_to_double(world.ws.seasonal_credit_granted)
		== Approx(granted));
	CHECK(refusal_count(world.ws, "inadimplente") == 1);
	CHECK(c.bank->loans.ticks == 0);
	CHECK(c.group->debt.ticks == 0);
}

TEST_CASE("SeasonalCredit: rolacao parcial deixa principal para a safra seguinte") {
	ogs::test::PocketWorld world;
	const SeasonalCase c = prepare(world);
	world.core.phase_seasonal_credit();
	REQUIRE(world.ws.seasonal_credit_count == 1);
	const double granted = ogs::port_to_double(
		world.ws.seasonal_credit_granted);
	// Amortização parcial (metade) sem calote: S6 continua limpo.
	world.ws.day = 1;
	c.group->cash = ogs::port_to_money(2000.0);
	double money_delta = 0.0;
	ogs::bank::phase(world.ws, &money_delta);
	const double outstanding =
		ogs::port_to_double(c.group->credit_season_outstanding);
	CHECK(outstanding > 0.0);
	CHECK(outstanding < granted);
	CHECK(c.group->credit_defaults == 0);
	CHECK(c.group->credit_arrears >= 0.0);
	// Com atraso zerado (juro pago pelo excedente), o portão S6 deixa a safra
	// seguinte tomar novo contrato: o principal rolado continua no claim.
	CHECK(outstanding > 0.0);
	// Garante que não há recusa por inadimplência se o grupo está limpo.
	c.group->credit_arrears = 0.0;
	c.group->debt_claims[0].arrears = 0.0;
	world.ws.day = 365;
	world.core.phase_seasonal_credit();
	CHECK(refusal_count(world.ws, "inadimplente") == 0);
}

TEST_CASE("SeasonalCredit: persiste carimbo e campos do grupo no save") {
	ogs::test::PocketWorld source;
	const SeasonalCase c = prepare(source);
	source.core.phase_seasonal_credit();
	REQUIRE(source.ws.seasonal_credit_count == 1);
	const ogs::Money stamp =
		source.ws.cities[0].agri_seasonal_credit_room_total(c.fert);
	REQUIRE(stamp.ticks > 0);
	const ogs::save::Value document =
		ogs::save::to_value(source.ws, source.core);

	ogs::test::PocketWorld target;
	enable_banks(target);
	// O alvo também precisa do bem "fertilizer" para o remap de produtos
	// do save reconhecer o índice renomeado do fixture.
	const int old_fert = target.product("ammo");
	REQUIRE(old_fert >= 0);
	target.ws.product_names[static_cast<std::size_t>(old_fert)] =
		"fertilizer";
	target.ws.product_lookup.erase("ammo");
	target.ws.product_lookup["fertilizer"] = old_fert;
	ogs::save::from_value(target.ws, target.core, document);
	REQUIRE(target.ws.active);
	CHECK(target.ws.bank_seasonal_credit_enabled);
	CHECK(target.ws.seasonal_credit_count == 1);
	CHECK(target.ws.seasonal_credit_granted.ticks
		== source.ws.seasonal_credit_granted.ticks);
	ogs::Group* loaded = nullptr;
	for (ogs::Group& group : target.ws.groups) {
		if (group.id == "AAA_WOOD") {
			loaded = &group;
			break;
		}
	}
	REQUIRE(loaded != nullptr);
	CHECK(loaded->credit_season_total.ticks
		== c.group->credit_season_total.ticks);
	CHECK(loaded->credit_season_outstanding.ticks
		== c.group->credit_season_outstanding.ticks);
	CHECK(loaded->credit_season_today.ticks
		== c.group->credit_season_today.ticks);
	CHECK(loaded->credit_season_count == 1);
	CHECK(loaded->credit_season_day == c.group->credit_season_day);
	REQUIRE(target.ws.cities.size() == source.ws.cities.size());
	const int loaded_fert = target.product("fertilizer");
	REQUIRE(loaded_fert >= 0);
	CHECK(target.ws.cities[0].agri_seasonal_credit_room_total(
		loaded_fert).ticks == stamp.ticks);
}
