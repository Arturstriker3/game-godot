// R3e - Balanco de Pagamentos por nacao/moeda (flag rework.external.bop).
//
// O invariante do dia e' `Sigma_n (CA+KA+dR) + dX = 0` com o espelho
// `Sigma_n dF = dX`. A defesa cambial nao toca X: `KA=-dR` e `fx_private`
// (ativo externo de residente, fora de M) anda junto. Com a flag desligada
// nenhum metodo escreve.
#include "doctest/doctest.h"

#include "sim/bop.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cmath>
#include <string>

using doctest::Approx;

namespace {

ogs::WorldState single_currency_world() {
	ogs::WorldState ws;
	ws.day = 1;
	ws.foreign_cash = ogs::port_to_money(0.0);
	ogs::Currency currency;
	currency.code = "AAA";
	currency.nations = {"AAA"};
	ws.currencies.push_back(currency);
	ws.nation_currency["AAA"] = 0;
	ws.bop.enabled = true;
	return ws;
}

} // namespace

TEST_CASE("R3e: BoP desligado nao escreve nada") {
	ogs::WorldState ws;
	ws.bop.enabled = false;
	ogs::bop::reset_day(ws);
	ogs::bop::note_x(ws, "AAA", "subsistence_transfer", -10.0, 10.0, 0.0);
	ogs::bop::note_ca(ws, "AAA", 5.0);
	REQUIRE(ws.bop.ca.empty());
	REQUIRE(ws.bop.ka.empty());
	REQUIRE(ws.bop.dr.empty());
	REQUIRE(ws.bop.df.empty());
	REQUIRE(ws.bop.fx_private.empty());
}

TEST_CASE("R3e: fluxo com X fecha a identidade do mundo") {
	ogs::WorldState ws = single_currency_world();
	ws.foreign_cash = ogs::port_to_money(100.0);
	ogs::bop::reset_day(ws);
	// Renda de subsistencia: CA +10, dF -10, X -10 (o fantasma paga).
	ogs::bop::note_x(ws, "AAA", "subsistence_transfer", -10.0, 10.0, 0.0);
	ws.foreign_cash -= ogs::port_to_money(10.0);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.ca["AAA"] == Approx(10.0));
	CHECK(ws.bop.df["AAA"] == Approx(-10.0));
	CHECK(ws.bop.dx_day == Approx(-10.0));
	CHECK(std::abs(ws.bop.identity_residual) < 1e-9);
	CHECK(std::abs(ws.bop.mirror_residual) < 1e-9);
	CHECK(ws.bop.violations == 0);
	CHECK_FALSE(ws.bop.unclosed);
}

TEST_CASE("R3e: fluxo nao registrado acusa violacao (nao maquia)") {
	ogs::WorldState ws = single_currency_world();
	ws.foreign_cash = ogs::port_to_money(100.0);
	ogs::bop::reset_day(ws);
	// X cai 10 sem nenhuma linha: o fecho tem de acusar, nao fechar em zero.
	// Identidade: `Sigma (CA+KA+dR) + dX = 0 + (-10)`; espelho: `Sigma dF - dX
	// = 0 - (-10)` — os dois residuos nao podem ser zerados.
	ws.foreign_cash -= ogs::port_to_money(10.0);
	ogs::bop::close_day(ws);
	CHECK(std::abs(ws.bop.identity_residual + 10.0) < 1e-9);
	CHECK(std::abs(ws.bop.mirror_residual - 10.0) < 1e-9);
	CHECK(ws.bop.violations == 1);
	CHECK(ws.bop.unclosed);
}

TEST_CASE("R3e: defesa cambial move dR/KA e fx_private sem tocar X") {
	ogs::WorldState ws = single_currency_world();
	ws.foreign_cash = ogs::port_to_money(100.0);
	ogs::bop::reset_day(ws);
	const ogs::Currency& currency = ws.currencies[0];
	// 7a: BC vende 5 de reserva; o residente compra a divisa.
	ogs::bop::note_defence(ws, currency, 5.0, true);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.dr["AAA"] == Approx(5.0));
	CHECK(ws.bop.ka["AAA"] == Approx(-5.0));
	CHECK(ws.bop.fx_private["AAA"] == Approx(5.0));
	CHECK(ws.bop.reserves_financing_day == Approx(5.0));
	CHECK(ws.bop.dx_day == Approx(0.0));
	CHECK(std::abs(ws.bop.identity_residual) < 1e-9);
	CHECK(ws.bop.violations == 0);
	// 7b no dia seguinte: BC compra 3 de volta (simetrico).
	ws.day = 2;
	ogs::bop::reset_day(ws);
	ogs::bop::note_defence(ws, currency, 3.0, false);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.dr["AAA"] == Approx(2.0));
	CHECK(ws.bop.ka["AAA"] == Approx(-2.0));
	CHECK(ws.bop.fx_private["AAA"] == Approx(2.0));
	CHECK(ws.bop.violations == 0);
}

TEST_CASE("R3e: moeda compartilhada publica dR/KA na moeda, nao na nacao") {
	ogs::WorldState ws;
	ws.day = 1;
	ws.foreign_cash = ogs::port_to_money(0.0);
	ogs::Currency currency;
	currency.code = "EUR";
	currency.nations = {"AAA", "BBB"};
	ws.currencies.push_back(currency);
	ws.nation_currency["AAA"] = 0;
	ws.nation_currency["BBB"] = 0;
	ws.bop.enabled = true;
	ogs::bop::reset_day(ws);
	ogs::bop::note_defence(ws, ws.currencies[0], 7.0, true);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.dr.empty());
	CHECK(ws.bop.ka.empty());
	CHECK(ws.bop.dr_currency["EUR"] == Approx(7.0));
	CHECK(ws.bop.ka_currency["EUR"] == Approx(-7.0));
	CHECK(ws.bop.fx_private["EUR"] == Approx(7.0));
	CHECK(std::abs(ws.bop.identity_residual) < 1e-9);
	CHECK(ws.bop.violations == 0);
}

TEST_CASE("R3e: comercio real e' par de CA de soma zero, sem X") {
	ogs::WorldState ws = single_currency_world();
	ws.bop.note_ca("AAA", 40.0);
	ws.bop.note_ca("AAA", -40.0);
	ws.bop.day = ws.day;
	ws.bop.foreign_start = ogs::port_to_double(ws.foreign_cash);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.ca["AAA"] == Approx(0.0));
	CHECK(ws.bop.dx_day == Approx(0.0));
	CHECK(ws.bop.violations == 0);
}

TEST_CASE("R3e: liquidacao real fecha a identidade POR NACAO (settlement_n)") {
	ogs::WorldState ws;
	ws.day = 1;
	ws.foreign_cash = ogs::port_to_money(0.0);
	ogs::Currency aaa;
	aaa.code = "AAA";
	aaa.nations = {"AAA"};
	ogs::Currency bbb;
	bbb.code = "BBB";
	bbb.nations = {"BBB"};
	ws.currencies.push_back(aaa);
	ws.currencies.push_back(bbb);
	ws.nation_currency["AAA"] = 0;
	ws.nation_currency["BBB"] = 1;
	ws.bop.enabled = true;
	ogs::bop::reset_day(ws);
	// Vendedor AAA exporta 40 para o comprador BBB: par de CA e a perna
	// financeira (liquidacao em XGS) em settlement/KA.
	ogs::bop::note_ca(ws, "AAA", 40.0);
	ogs::bop::note_ca(ws, "BBB", -40.0);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.ca["AAA"] == Approx(40.0));
	CHECK(ws.bop.ca["BBB"] == Approx(-40.0));
	CHECK(ws.bop.settlement["AAA"] == Approx(-40.0));
	CHECK(ws.bop.settlement["BBB"] == Approx(40.0));
	CHECK(ws.bop.ka["AAA"] == Approx(-40.0));
	CHECK(ws.bop.ka["BBB"] == Approx(40.0));
	// Zero-sum por construcao (nao e' plug do residuo).
	CHECK(ws.bop.settlement["AAA"] + ws.bop.settlement["BBB"]
		== Approx(0.0));
	// `CA_n + KA_n + dR_n + dF_n = 0` em cada nacao (o settlement_n esta'
	// dentro do KA; `settlement_n` e' publicado em separado).
	CHECK(std::abs(ws.bop.ca["AAA"] + ws.bop.ka["AAA"]) == Approx(0.0));
	CHECK(std::abs(ws.bop.ca["BBB"] + ws.bop.ka["BBB"]) == Approx(0.0));
	CHECK(ws.bop.nation_violations == 0);
	CHECK(ws.bop.violations == 0);
	CHECK(ws.bop.max_abs_nation_residual < 1e-9);
	// O mundo continua fechando e X nao se moveu.
	CHECK(std::abs(ws.bop.identity_residual) < 1e-9);
	CHECK(std::abs(ws.bop.mirror_residual) < 1e-9);
	CHECK(ws.bop.dx_day == Approx(0.0));
}

TEST_CASE("R3e: fx_private nao fica negativo (piso declarado)") {
	ogs::WorldState ws = single_currency_world();
	ogs::bop::reset_day(ws);
	// 7b sem estoque privado previo: o BC compra 5 do residente que nao tem a
	// divisa. O estoque para em 0 e a diferenca e' publicada; dR/KA seguem o
	// movimento real da reserva (gate 5 intacto).
	ogs::bop::note_defence(ws, ws.currencies[0], 5.0, false);
	ogs::bop::close_day(ws);
	CHECK(ws.bop.fx_private["AAA"] == Approx(0.0));
	CHECK(ws.bop.fx_private_shortfall["AAA"] == Approx(5.0));
	CHECK(ws.bop.fx_private_shortfall_day["AAA"] == Approx(5.0));
	CHECK(ws.bop.dr["AAA"] == Approx(-5.0));
	CHECK(ws.bop.ka["AAA"] == Approx(5.0));
	CHECK(std::abs(ws.bop.identity_residual) < 1e-9);
	CHECK(ws.bop.violations == 0);
	// Depois de uma depreciacao de 3 o estoque volta a 3 (sem herdar o piso).
	ws.day = 2;
	ogs::bop::reset_day(ws);
	ogs::bop::note_defence(ws, ws.currencies[0], 3.0, true);
	CHECK(ws.bop.fx_private["AAA"] == Approx(3.0));
	CHECK(ws.bop.fx_private_shortfall["AAA"] == Approx(5.0));
}

TEST_CASE("R3e: a captura de CA comercial reproduz a soma legada da EMA") {
	ogs::WorldState ws;
	ws.products = 2;
	ws.foreign_cash = ogs::port_to_money(0.0);
	ogs::Currency ccy;
	ccy.code = "AAA";
	ccy.nations = {"AAA", "BBB"};
	ws.currencies.push_back(ccy);
	ws.nation_currency["AAA"] = 0;
	ws.nation_currency["BBB"] = 0;
	ws.bop.enabled = true;
	ogs::City first;
	first.nation = "AAA";
	first.export_value[0] = ogs::port_to_money(0.1);
	first.export_value[1] = ogs::port_to_money(0.2);
	first.import_value[0] = ogs::port_to_money(0.3);
	first.import_value[1] = ogs::port_to_money(0.4);
	ogs::City second;
	second.nation = "BBB";
	second.export_value[0] = ogs::port_to_money(0.5);
	second.export_value[1] = ogs::port_to_money(0.6);
	second.import_value[0] = ogs::port_to_money(0.7);
	second.import_value[1] = ogs::port_to_money(0.8);
	ws.cities.push_back(first);
	ws.cities.push_back(second);
	// Soma legada, cidade -> produto, exatamente como `exchange::tick` fazia.
	double legacy_exports = 0.0;
	double legacy_imports = 0.0;
	for (const ogs::City& city : ws.cities) {
		for (int product = 0; product < ws.products; ++product) {
			legacy_exports += ogs::port_to_double(city.export_value[product]);
			legacy_imports += ogs::port_to_double(city.import_value[product]);
		}
	}
	ogs::bop::measure_trade(ws);
	// Igualdade EXATA: bits, nao tolerancia (o sha pina a trajetoria).
	CHECK(ws.bop.ca_trade_exports_day["AAA"] == legacy_exports);
	CHECK(ws.bop.ca_trade_imports_day["AAA"] == legacy_imports);
}
