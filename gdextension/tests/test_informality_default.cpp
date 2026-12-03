// R5g - default de informalidade por grupo de renda.
//
// Casos:
//   1) nacao COM dado ILOSTAT usa o dado, mesmo que o grupo diga outro valor
//      (o dado vence; nada muda para as nacoes com dado);
//   2) nacao SEM dado cai no default EXATO do grupo de renda do Banco Mundial
//      (HIC 0,13 / UMC 0,35 / LMC 0,55 / LIC 0,82) em `nation_informal_base`;
//   3) grupo ausente ou INX (nao classificado) mantem o fallback legado
//      declarado (ancora de renda), sem virar default de grupo;
//   4) a reparticao por quintil reproduz a base do grupo (media ponderada) e
//      concentra a informalidade na base (Q1 > Q5) ENQUANTO nenhum quintil
//      satura no clamp 1,0. A partir de base ~0,6516 (populacao uniforme) o
//      Q1 chega a 1,0 e o agregado semeado fica abaixo da base: limite
//      PRE-EXISTENTE do modelo, coberto aqui e declarado no R5.md §R5g;
//   5) a semeadura e' idempotente (segunda chamada nao muda a fracao).
#include "doctest/doctest.h"

#include "sim/sim_constants.h"
#include "sim/sim_core.h"
#include "sim/sim_types.h"
#include "sim/world_state.h"

#include <cmath>
#include <string>

namespace {

ogs::City make_city(const std::string& nation) {
	ogs::City city;
	city.nation = nation;
	city.pop.strata_ready = true;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		city.pop.stratum_people[s] = 1.0;
	}
	city.pop.informality_seeded = false;
	// Ancoragem de renda legada: productivity_index 0,37 e' a ancora NGA do
	// espelho compilado de sector_employment.json (informal 0,92). Usada so'
	// pelos casos de fallback (grupo ausente/INX).
	city.productivity_index = 0.37;
	return city;
}

double seed_and_read(ogs::WorldState& ws, ogs::SimCore& core,
		const std::string& nation, ogs::City* out_city = nullptr) {
	ogs::City city = make_city(nation);
	core.seed_informality(city);
	if (out_city != nullptr) {
		*out_city = city;
	}
	return city.pop.informal_share;
}

} // namespace

TEST_CASE("R5g: dado ILOSTAT vence o grupo de renda") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.informal_rates["AAA"] = 0.0395; // DEU na serie ICLS-13
	ws.income_groups["AAA"] = "LIC";  // grupo errado de proposito
	ogs::SimCore core(ws);
	CHECK(seed_and_read(ws, core, "AAA") == doctest::Approx(0.0395));
}

TEST_CASE("R5g: default exato por grupo de renda") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["HIC"] = "HIC";
	ws.income_groups["UMC"] = "UMC";
	ws.income_groups["LMC"] = "LMC";
	ws.income_groups["LIC"] = "LIC";
	ogs::SimCore core(ws);
	// A base nacional (o DADO efetivo) e' exata por grupo.
	CHECK(core.nation_informal_base(make_city("HIC")) == doctest::Approx(ogs::kInformalDefaultHic));
	CHECK(core.nation_informal_base(make_city("UMC")) == doctest::Approx(ogs::kInformalDefaultUmc));
	CHECK(core.nation_informal_base(make_city("LMC")) == doctest::Approx(ogs::kInformalDefaultLmc));
	CHECK(core.nation_informal_base(make_city("LIC")) == doctest::Approx(ogs::kInformalDefaultLic));
	CHECK(ogs::kInformalDefaultHic == doctest::Approx(0.13));
	CHECK(ogs::kInformalDefaultUmc == doctest::Approx(0.35));
	CHECK(ogs::kInformalDefaultLmc == doctest::Approx(0.55));
	CHECK(ogs::kInformalDefaultLic == doctest::Approx(0.82));
	// Sem saturacao de quintil (base <= ~0,6516), a semeadura reproduz a base.
	CHECK(seed_and_read(ws, core, "HIC") == doctest::Approx(ogs::kInformalDefaultHic));
	CHECK(seed_and_read(ws, core, "UMC") == doctest::Approx(ogs::kInformalDefaultUmc));
	CHECK(seed_and_read(ws, core, "LMC") == doctest::Approx(ogs::kInformalDefaultLmc));
	// LIC (0,82) satura o Q1 no clamp 1,0: base exata, agregado menor. Limite
	// pre-existente do modelo (nao introduzido pelo R5g), declarado no R5.md.
	CHECK(seed_and_read(ws, core, "LIC") < ogs::kInformalDefaultLic);
}

TEST_CASE("R5g: grupo INX ou ausente mantem o fallback legado") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["INX"] = "INX";
	ogs::SimCore core(ws);
	// Com productivity_index 0,37 a ancora legada devolve 0,92 (NGA).
	CHECK(core.nation_informal_base(make_city("INX")) == doctest::Approx(0.92));
	CHECK(core.nation_informal_base(make_city("SEMGRUPO")) == doctest::Approx(0.92));
	// INX nao vira default de grupo: a base e' a ancoragem de renda, nao 0,82.
	CHECK(core.nation_informal_base(make_city("INX"))
		!= doctest::Approx(ogs::kInformalDefaultLic));
	// A semeadura dessas nacoes satura o Q1 (base 0,92 > 0,6516).
	CHECK(seed_and_read(ws, core, "INX") < 0.92);
}

TEST_CASE("R5g: quintis reproduzem a base do grupo e concentram na base") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ogs::SimCore core(ws);
	ogs::City city;
	const double share = seed_and_read(ws, core, "AAA", &city);
	CHECK(share == doctest::Approx(ogs::kInformalDefaultUmc));
	double people_total = 0.0;
	double weighted = 0.0;
	for (int s = 0; s < ogs::kIncomeStrata; ++s) {
		people_total += city.pop.stratum_people[s];
		weighted += city.pop.informal_labor_share[s]
			* city.pop.stratum_people[s];
	}
	CHECK(people_total > 0.0);
	CHECK(weighted / people_total == doctest::Approx(ogs::kInformalDefaultUmc));
	CHECK(city.pop.informal_labor_share[0]
		> city.pop.informal_labor_share[ogs::kIncomeStrata - 1]);
}

TEST_CASE("R5g: base alta satura o quintil de baixo (limite declarado)") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "LIC";
	ogs::SimCore core(ws);
	ogs::City city;
	const double share = seed_and_read(ws, core, "AAA", &city);
	CHECK(core.nation_informal_base(make_city("AAA")) == doctest::Approx(ogs::kInformalDefaultLic));
	CHECK(city.pop.informal_labor_share[0] == doctest::Approx(1.0));
	CHECK(share < ogs::kInformalDefaultLic);
	CHECK(share > ogs::kInformalDefaultLmc);
}

TEST_CASE("R5g: semeadura e' idempotente") {
	ogs::WorldState ws;
	ws.world_mode = true;
	ws.income_groups["AAA"] = "UMC";
	ogs::SimCore core(ws);
	ogs::City city = make_city("AAA");
	core.seed_informality(city);
	const double first = city.pop.informal_share;
	const double first_q1 = city.pop.informal_labor_share[0];
	core.seed_informality(city);
	CHECK(city.pop.informal_share == doctest::Approx(first));
	CHECK(city.pop.informal_labor_share[0] == doctest::Approx(first_q1));
}

TEST_CASE("R5g: cenario sintetico (world_mode false) nao semeia") {
	ogs::WorldState ws;
	ws.world_mode = false;
	ws.income_groups["AAA"] = "LIC";
	ogs::SimCore core(ws);
	ogs::City city = make_city("AAA");
	core.seed_informality(city);
	CHECK(city.pop.informal_share == doctest::Approx(0.0));
	CHECK_FALSE(city.pop.informality_seeded);
}
