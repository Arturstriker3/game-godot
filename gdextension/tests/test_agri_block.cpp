// FASE Blocos / F2.2 - casos do bloco B7 (Agricultura e Armazenagem) sobre a
// fixture agri_1c (1 nacao, 1 cidade, 1 bem, 1 plano de safra e 1 silo).
//
// O teste exercita somente as portas PUBLICAS do nucleo:
//   * `phase_agriculture` abre o plantio e a colheita nas janelas do
//     calendario, entrega a safra concentrada e cobra a perda de entrada;
//   * `phase_storage` desvia a colheita para o silo regional, aplica a perda
//     de armazenagem e libera o pulmao ao mercado da cidade-polo.
//
// Nenhum numero aqui e' dado de simulacao: a fixture e' sintetica e serve so
// para provar cada regra do bloco em milissegundos. Ver
// docs/economy/blocks/README.md.
#include "doctest/doctest.h"
#include "block_world.h"

#include "sim/agriculture.h"
#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/storage.h"

#include <cmath>

using doctest::Approx;

namespace {

// Safra declarada na fixture: 1000 ha x 3 t/ha, colhida em 10 dias iguais.
constexpr double kAnnualT = 1000.0 * 3.0;
constexpr double kHarvestDays = 10.0;
constexpr double kGrossPerDay = kAnnualT / kHarvestDays;
constexpr double kEntryLoss = 0.08 * ogs::kAgriEntryLossShare;
constexpr double kNetPerDay = kGrossPerDay * (1.0 - kEntryLoss);
constexpr double kShelfDays = 120.0;
// pow nao e' constexpr no libc do clang: a fracao diaria fica const em
// runtime (mesmo valor, calculado uma vez).
const double kDailyLoss =
	1.0 - std::pow(ogs::kAgriShelfHalfLife, 1.0 / kShelfDays);
// Fatia de armazenagem declarada: 5% ao ano -> 5%/12 por virada de mes.
constexpr double kMonthlyLoss = 0.05 / 12.0;
constexpr double kSiloCapacity = 500.0;

} // namespace

TEST_CASE("agricultura: fixture agri_1c carrega 1 cidade, 1 plano e 1 silo") {
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");

	CHECK(world.ws.products == 1);
	CHECK(world.ws.cities.size() == 1);
	CHECK(wheat == 0);
	CHECK(world.ws.day == 149);

	REQUIRE(world.ws.crop_plans.size() == 1);
	const ogs::CropPlan& plan = world.ws.crop_plans[0];
	CHECK(plan.city == "AGRO");
	CHECK(plan.product == wheat);
	CHECK(plan.area_ha == Approx(1000.0));
	CHECK(plan.yield_t_ha == Approx(3.0));
	CHECK(plan.n_kg_ha == Approx(0.0));
	REQUIRE(plan.season_count == 1);
	CHECK(plan.seasons[0].plant_start_doy == 60);
	CHECK(plan.seasons[0].plant_end_doy == 90);
	CHECK(plan.seasons[0].harvest_start_doy == 150);
	CHECK(plan.seasons[0].harvest_end_doy == 159);
	CHECK(plan.seasons[0].share == Approx(1.0));

	// Dado da prateleira/perda: entra na cadeia de bens da agricultura.
	REQUIRE(world.ws.agri_chain.size() == 1);
	CHECK(world.ws.agri_chain[0] == wheat);
	REQUIRE(static_cast<std::size_t>(wheat)
		< world.ws.crop_shelf_days.size());
	CHECK(world.ws.crop_shelf_days[wheat] == 120);
	REQUIRE(static_cast<std::size_t>(wheat) < world.ws.crop_loss_pct.size());
	CHECK(world.ws.crop_loss_pct[wheat] == Approx(8.0));
	CHECK(world.ws.crop_storage_share_pct[wheat] == Approx(5.0));
	CHECK(world.city("AGRO").storage_quality == Approx(1.0));

	REQUIRE(world.ws.storage_sites.size() == 1);
	const ogs::StorageSite& site = world.ws.storage_sites[0];
	CHECK(site.type == ogs::STORAGE_SILO);
	CHECK(site.scope == ogs::STORAGE_PRIVATE);
	CHECK(site.city == "AGRO");
	CHECK(site.capacity_t == Approx(kSiloCapacity));
	CHECK(ogs::storage_stock(site, wheat) == Approx(0.0));
}

TEST_CASE("agricultura: plantio so' abre na janela e rearma a safra") {
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");
	REQUIRE(world.ws.crop_plans.size() == 1);
	ogs::CropPlan& plan = world.ws.crop_plans[0];

	// Dia 58 (doy 59, 28/02/2027): fora da janela 60..90.
	world.ws.day = 58;
	world.core.phase_agriculture();
	CHECK(plan.state[0].planted_year == 0);
	CHECK_FALSE(world.core.crop_working_at(0, wheat));

	// Dia 59 (doy 60, 01/03/2027): primeiro dia da janela.
	world.ws.day = 59;
	world.core.phase_agriculture();
	CHECK(plan.state[0].planted_year == 2027);
	// Sem N declarado na fixture, a safra nasce cheia (piso nao e' aplicado).
	CHECK(plan.state[0].yield_scale == Approx(1.0));
	CHECK(plan.state[0].planted_area_scale == Approx(1.0));
	CHECK(world.core.crop_working_at(0, wheat));

	// Dia 90 (doy 91, 01/04/2027): fora das duas janelas; o plantio nao
	// reabre o ano (idempotente) e a fazenda sazonal para de trabalhar.
	world.ws.day = 90;
	world.core.phase_agriculture();
	CHECK(plan.state[0].planted_year == 2027);
	CHECK_FALSE(world.core.crop_working_at(0, wheat));
}

TEST_CASE("agricultura: colheita entrega so' na janela e desconta a perda") {
	// Fora da janela: nada e' colhido.
	ogs::test::BlockWorld outside("agri_1c.json");
	outside.ws.day = 140;  // doy 141, 21/05/2027
	outside.core.phase_agriculture();
	CHECK(outside.ws.agri_harvests_today == 0);
	CHECK(outside.ws.agri_delivered_today == Approx(0.0));
	CHECK(outside.city("AGRO").markets[outside.product("wheat")].stock
		== Approx(0.0));

	// Primeiro dia da janela (doy 150, dia 149): entrega 1/10 do orcamento.
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");
	REQUIRE(world.ws.crop_plans.size() == 1);
	ogs::CropPlan& plan = world.ws.crop_plans[0];

	world.core.phase_agriculture();
	CHECK(world.ws.agri_harvests_today == 1);
	CHECK(world.ws.agri_delivered_today == Approx(kNetPerDay));
	// O estado da safra acumula a tonelagem BRUTA; a perda de entrada (60% da
	// perda total declarada) sai antes de chegar ao mercado.
	CHECK(plan.state[0].delivered_t == Approx(kGrossPerDay));
	CHECK(world.ws.agri_entry_total[wheat]
		== Approx(kGrossPerDay * kEntryLoss));
	CHECK(world.city("AGRO").markets[wheat].stock == Approx(kNetPerDay));
	CHECK(world.city("AGRO").markets[wheat].supply == Approx(kNetPerDay));

	// Repetir o mesmo dia nao entrega a mesma safra de novo.
	const double stock_after = world.city("AGRO").markets[wheat].stock;
	world.core.phase_agriculture();
	CHECK(world.ws.agri_harvests_today == 0);
	CHECK(world.city("AGRO").markets[wheat].stock <= stock_after);
}

TEST_CASE("agricultura: silo desvia a colheita e libera o pulmao ao mercado") {
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");
	const double money_before = world.core.money_total();
	ogs::City& city = world.city("AGRO");
	REQUIRE(world.ws.storage_sites.size() == 1);
	ogs::StorageSite& site = world.ws.storage_sites[0];

	world.core.phase_agriculture();
	REQUIRE(city.markets[wheat].stock == Approx(kNetPerDay));

	world.core.phase_storage();

	// 1. A colheita do dia sai do mercado e entra no silo privado (pulmao).
	CHECK(site.received_today_t == Approx(kNetPerDay));
	// 2. Perda sobre o estoque guardado: prateleira diaria + armazenagem
	// mensal. A primeira chamada da fixture (dia 149) tambem abre a chave do
	// mes, entao as duas incidem sobre a tonelagem recebida neste dia.
	const double loss_fraction = kDailyLoss + kMonthlyLoss;
	const double held = kNetPerDay * (1.0 - loss_fraction);
	// 3. O pulmao devolve 1/60 do que entrou ao mercado da cidade-polo.
	const double released = held / ogs::kStorageLungReleaseDays;
	CHECK(site.loss_today_t == Approx(kNetPerDay * loss_fraction));
	CHECK(ogs::storage_stock(site, wheat) == Approx(held - released));
	CHECK(site.released_today_t == Approx(released));
	CHECK(city.markets[wheat].stock == Approx(released));

	// Manutencao do silo e acesso da estrada saem do caixa da firma e entram
	// no setor de servicos/transporte: o dinheiro do mundo nao muda.
	// B7: as duas parcelas sao `Money` (ticks 1e-4) — o valor pedido e'
	// quantizado UMA vez e o efetivo e' o que o recebedor credita.
	CHECK(ogs::port_to_double(site.maintenance_paid_today) == Approx(kSiloCapacity
		* ogs::kStorageMaintenancePerTonDay[ogs::STORAGE_SILO]));
	CHECK(site.maintenance_paid_today.ticks > 0);
	CHECK(site.access_paid_today.ticks > 0);
	CHECK(site.access_paid_today.ticks
		== ogs::port_to_money(ogs::port_to_double(site.access_paid_today)).ticks);
	CHECK(std::abs(world.core.money_total() - money_before) < 1e-6);
}

TEST_CASE("agricultura: perda de armazenagem so' roda quando o mes vira") {
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");
	ogs::City& city = world.city("AGRO");

	// Primeira chamada em janeiro fixa a chave do mes; sem estoque nao perde.
	world.ws.day = 30;  // 31/01/2027
	world.core.phase_agriculture();
	city.markets[wheat].stock = 1000.0;

	// Mesmo mes: so' a prateleira diaria, nenhuma perda de armazenagem.
	world.core.phase_agriculture();
	const double after_daily = 1000.0 * (1.0 - kDailyLoss);
	CHECK(city.markets[wheat].stock == Approx(after_daily));
	CHECK(city.agri_loss_storage[0] == Approx(0.0));

	// Virada de mes (01/02/2027): a perda mensal (fatia de armazenagem / 12)
	// incide sobre o que sobrou depois da perda diaria.
	world.ws.day = 31;
	world.core.phase_agriculture();
	const double before_monthly = after_daily * (1.0 - kDailyLoss);
	const double after_monthly = before_monthly * (1.0 - kMonthlyLoss);
	CHECK(city.markets[wheat].stock == Approx(after_monthly));
	CHECK(city.agri_loss_storage[0]
		== Approx(before_monthly - after_monthly));
}

TEST_CASE("agricultura: 365 mini-dias entregam uma safra e conservam massa/dinheiro") {
	ogs::test::BlockWorld world("agri_1c.json");
	const int wheat = world.product("wheat");
	const double money_before = world.core.money_total();

	double delivered = 0.0;
	int harvest_days = 0;
	double silo_losses = 0.0;
	for (int step = 0; step < 365; ++step) {
		world.ws.day = 149 + step;
		world.core.phase_agriculture();
		delivered += world.ws.agri_delivered_today;
		if (world.ws.agri_harvests_today > 0) {
			++harvest_days;
		}
		world.core.phase_storage();
		for (const ogs::StorageSite& site : world.ws.storage_sites) {
			silo_losses += site.loss_today_t;
		}
	}

	// Uma safra de 2027: 10 dias de colheita, 3000 t brutas e 144 t de perda
	// de entrada; nenhuma colheita fora da janela no resto do ano.
	CHECK(harvest_days == 10);
	CHECK(delivered == Approx(kAnnualT * (1.0 - kEntryLoss)));
	CHECK(world.ws.agri_entry_total[wheat]
		== Approx(kAnnualT * kEntryLoss));

	// Conservacao de massa: o que foi entregue esta' no mercado, no silo ou
	// saiu como perda de prateleira/armazenagem (entrada ja' descontada).
	const double stock = world.city("AGRO").markets[wheat].stock
		+ ogs::storage_stock(world.ws.storage_sites[0], wheat);
	const double losses = world.ws.agri_perishable_total[wheat]
		+ world.ws.agri_storage_total[wheat] + silo_losses;
	CHECK(stock + losses == Approx(delivered));
	CHECK(stock >= 0.0);

	// Manutencao e acesso pagos pelo silo movem dinheiro dentro da cidade.
	CHECK(std::abs(world.core.money_total() - money_before) < 1e-6);
}
