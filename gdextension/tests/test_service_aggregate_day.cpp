// D-MEM-01/08 (ESCALA §12.3) — caminho ON usa o agregado nas equacoes.
//
// O teste monta o MESMO mundo de bolso em duas representacoes:
//   * OFF: 4 firmas genericas homogeneas (caminho por firma de hoje);
//   * ON:  1 agregado cidade x setor com count = 4 e as somas das firmas.
// Roda `services_day` (demanda, oferta, receita, folha, insumo escasso,
// servico intermediario, lucro, EMA/V*) e `service_investment_monthly`
// (depreciacao/encolhimento) nos dois e compara os totais publicados com a
// tolerancia declarada de <= 1e-9 relativo.
#include "doctest/doctest.h"

#include "pocket_world.h"

#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cmath>
#include <cstdio>
#include <string>

using doctest::Approx;

namespace {

struct DayResult {
	double capacity = 0.0;
	double jobs = 0.0;
	double workers = 0.0;
	double capital_left = 0.0;
	double revenue = 0.0;
	double wages = 0.0;
	double input_cost = 0.0;
	double service_cost = 0.0;
	double profit = 0.0;
	double market_demand = 0.0;
	double market_supply = 0.0;
	double market_price = 0.0;
	double market_revenue = 0.0;
	double market_businesses = 0.0;
	double market_input_cost = 0.0;
	double market_jobs = 0.0;
	double city_input_cost = 0.0;
	double v_star = 0.0;
	double demand_ema = 0.0;
	double margin_ema = 0.0;
	double service_cash = 0.0;
	double firm_cash = 0.0;
	double money_total = 0.0;
	double goods_stock = 0.0;
	int bankruptcies = 0;
	// Depois do fechamento mensal.
	double month_capacity = 0.0;
	double month_jobs = 0.0;
	double month_workers = 0.0;
	double month_capital_left = 0.0;
	double depreciation_month = 0.0;
	double capital_stock = 0.0;
	double layoffs = 0.0;
};

void add_business(DayResult& out, const ogs::ServiceBusiness& business) {
	out.capacity += business.capacity;
	out.jobs += business.jobs;
	out.workers += business.workers;
	out.capital_left += business.capital_left;
	out.revenue += business.revenue;
	out.wages += business.wages;
	out.input_cost += business.input_cost;
	out.service_cost += business.service_cost;
	out.profit += business.profit;
}

void add_aggregate(DayResult& out, const ogs::ServiceAggregate& aggregate) {
	out.capacity += aggregate.capacity;
	out.jobs += aggregate.jobs;
	out.workers += aggregate.workers;
	out.capital_left += aggregate.capital_left;
	out.revenue += aggregate.revenue;
	out.wages += aggregate.wages;
	out.input_cost += aggregate.input_cost;
	out.service_cost += aggregate.service_cost;
	out.profit += aggregate.profit;
}

DayResult run_day(bool aggregate_on) {
	ogs::test::PocketWorld world;
	REQUIRE(world.ws.cities.size() == 2);
	const int input_product = world.product("planks");
	REQUIRE(input_product >= 0);
	// O nucleo percorre kMaxServiceSectors em `services_day`; o mundo real
	// carrega exatamente essa contagem. O fixture usa a mesma dimensao.
	world.ws.service_sectors.assign(ogs::kMaxServiceSectors,
		ogs::ServiceSector{});
	world.ws.services_loaded = true;
	ogs::ServiceSector& definition = world.ws.service_sectors[0];
	definition.id = "s0";
	definition.name_pt = "s0";
	definition.name_en = "s0";
	definition.name_es = "s0";
	definition.price = 1.0;
	definition.jobs_per_unit = 2.0;
	definition.capital_per_unit = 1.0;
	definition.min_capacity = 5.0;
	definition.pop_share[0] = 1.0;
	definition.inputs.push_back(
		ogs::ServiceSector::Input{input_product, 0.1});

	ogs::City& city = world.ws.cities[0];
	city.service_wage = 0.2;
	city.service_jobs = 80.0;
	city.service_cash = ogs::port_to_money(1000.0);
	city.pop.class_population[0] = 100.0;
	city.pop.service_spend = ogs::port_to_money(100.0);
	city.pop.savings = ogs::port_to_money(0.0);
	city.opex_revenue = 0.0;
	city.government_budget = ogs::port_to_money(0.0);
	city.external_income_index = 1.0;
	city.power_service_factor = 1.0;
	city.markets[input_product].price = 2.0;
	// Estoque escasso: as 4 firmas precisam de 4 unidades e so' ha 3. O
	// total comprado tem de ser 3 nas duas representacoes (D-MEM-08).
	city.markets[input_product].stock = 3.0;
	city.markets[input_product].sold_prev = 0.0;

	world.ws.services_demand = true;
	world.ws.services_demand_ready = true;
	world.ws.investment_endogenous = true;
	world.ws.service_tail_aggregate = aggregate_on;
	world.ws.day = 1;
	city.service_demand_day = 0;
	const int firms = 4;
	if (aggregate_on) {
		ogs::ServiceAggregate aggregate;
		aggregate.city = city.id;
		aggregate.sector = 0;
		aggregate.count = firms;
		aggregate.capacity = 10.0 * firms;
		aggregate.jobs = 20.0 * firms;
		aggregate.workers = 20.0 * firms;
		aggregate.capital_left = 25.0 * firms;
		aggregate.name_seed = 12345ULL;
		world.ws.service_aggregates.push_back(std::move(aggregate));
	} else {
		for (int index = 0; index < firms; ++index) {
			ogs::ServiceBusiness business;
			business.id = index + 1;
			business.city = city.id;
			business.sector = 0;
			business.owner_kind = ogs::ServiceBusiness::kOwnerTail;
			business.capacity = 10.0;
			business.jobs = 20.0;
			business.workers = 20.0;
			business.capital_left = 25.0;
			business.name_seed = 1000ULL + index;
			world.ws.service_businesses.push_back(std::move(business));
		}
	}
	world.core.rebuild_service_indexes();

	// `phase_services` faz a 1a passada (services_day) e, no dia 1 com as
	// cadencias default, so' a cidade 1 (sem firmas) cai nas decisoes; a
	// cidade 0 e' a comparada.
	world.core.phase_services();
	world.core.service_investment_observe(city);

	DayResult out;
	if (aggregate_on) {
		for (const ogs::ServiceAggregate& aggregate :
				world.ws.service_aggregates) {
			add_aggregate(out, aggregate);
		}
	} else {
		for (const ogs::ServiceBusiness& business :
				world.ws.service_businesses) {
			add_business(out, business);
		}
	}
	const ogs::ServiceMarket& market = city.service_markets[0];
	out.market_demand = market.demand;
	out.market_supply = market.supply;
	out.market_price = market.price;
	out.market_revenue = ogs::port_to_double(market.revenue);
	out.market_businesses = market.businesses;
	out.market_input_cost = market.input_cost;
	out.market_jobs = market.jobs;
	out.city_input_cost = city.service_input_cost;
	out.v_star = city.service_v_star[0];
	out.demand_ema = city.service_demand_ema[0];
	out.margin_ema = city.service_margin_ema[0];
	out.service_cash = ogs::port_to_double(city.service_cash);
	out.firm_cash = ogs::port_to_double(city.firm_cash);
	out.money_total = world.core.money_total();
	out.goods_stock = city.markets[input_product].stock;
	out.bankruptcies = world.ws.service_bankruptcies;

	// Fechamento mensal: 6 meses de margem negativa marcam o setor; os dois
	// caminhos encolhem 10% e depreciam a mesma massa de capital.
	city.service_margin_ema[0] = -0.20;
	city.service_shrink_months[0] = ogs::kServiceInvestmentShrinkMonths;
	city.service_shrinking[0] = true;
	city.service_profit_month = 0.0;
	city.service_markets[0].unmet = 0.0;
	city.service_markets[0].demand = 0.0;
	world.core.service_investment_monthly(city);
	if (aggregate_on) {
		for (const ogs::ServiceAggregate& aggregate :
				world.ws.service_aggregates) {
			out.month_capacity += aggregate.capacity;
			out.month_jobs += aggregate.jobs;
			out.month_workers += aggregate.workers;
			out.month_capital_left += aggregate.capital_left;
		}
	} else {
		for (const ogs::ServiceBusiness& business :
				world.ws.service_businesses) {
			if (business.bankrupt) {
				continue;
			}
			out.month_capacity += business.capacity;
			out.month_jobs += business.jobs;
			out.month_workers += business.workers;
			out.month_capital_left += business.capital_left;
		}
	}
	out.depreciation_month = city.service_depreciation_month;
	out.capital_stock = city.service_capital_stock[0];
	for (int level = 0; level < ogs::kEducationLevels; ++level) {
		out.layoffs += city.pop.pending_layoffs[level];
	}
	return out;
}

void check_close(double left, double right, const std::string& label) {
	CAPTURE(label);
	// <= 1e-9 relativo (ESCALA §12.9). O epsilon do doctest e' relativo.
	CHECK(left == Approx(right).epsilon(1e-9));
}

}  // namespace

TEST_CASE("D-MEM: caminho ON entrega as mesmas equacoes do caminho por firma") {
	const DayResult off = run_day(false);
	const DayResult on = run_day(true);

	check_close(off.capacity, on.capacity, "capacity");
	check_close(off.jobs, on.jobs, "jobs");
	check_close(off.workers, on.workers, "workers");
	check_close(off.capital_left, on.capital_left, "capital_left");
	check_close(off.revenue, on.revenue, "revenue");
	check_close(off.wages, on.wages, "wages");
	check_close(off.input_cost, on.input_cost, "input_cost");
	check_close(off.service_cost, on.service_cost, "service_cost");
	check_close(off.profit, on.profit, "profit");
	check_close(off.market_demand, on.market_demand, "market.demand");
	check_close(off.market_supply, on.market_supply, "market.supply");
	check_close(off.market_price, on.market_price, "market.price");
	check_close(off.market_revenue, on.market_revenue, "market.revenue");
	check_close(off.market_businesses, on.market_businesses,
		"market.businesses (contagem publicada)");
	check_close(off.market_input_cost, on.market_input_cost,
		"market.input_cost");
	check_close(off.market_jobs, on.market_jobs, "market.jobs");
	check_close(off.city_input_cost, on.city_input_cost,
		"city.service_input_cost");
	check_close(off.v_star, on.v_star, "V*");
	check_close(off.demand_ema, on.demand_ema, "EMA de demanda");
	check_close(off.margin_ema, on.margin_ema, "EMA de margem");
	check_close(off.service_cash, on.service_cash, "service_cash");
	check_close(off.firm_cash, on.firm_cash, "firm_cash");
	check_close(off.money_total, on.money_total, "money_total");
	check_close(off.goods_stock, on.goods_stock, "estoque final do insumo");
	CHECK(off.bankruptcies == on.bankruptcies);
	// A borda de estoque escasso preserva 100% dos totais.
	check_close(off.input_cost, 3.0 * 2.0, "insumo comprado = estoque");
	// Fechamento mensal.
	check_close(off.month_capacity, on.month_capacity, "month capacity");
	check_close(off.month_jobs, on.month_jobs, "month jobs");
	check_close(off.month_workers, on.month_workers, "month workers");
	check_close(off.month_capital_left, on.month_capital_left,
		"month capital_left");
	check_close(off.depreciation_month, on.depreciation_month,
		"depreciacao do mes");
	check_close(off.capital_stock, on.capital_stock,
		"estoque de capital");
	check_close(off.layoffs, on.layoffs, "demitidos");
}
