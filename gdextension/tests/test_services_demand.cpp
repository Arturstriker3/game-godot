// R6b (rework.services_demand) — servicos por demanda atras de flag.
//
// Prova as funcoes PURAS do canal (services_demand.h), que sao o contrato
// usado por `consumption.cpp` (envelope D1), `services.cpp` (V*/EMA) e
// `labor.cpp` (D2/D3/D6):
//   a) envelope por nivel/grupo soma <= renda e reproduz o agregado do quintil;
//   b) fracao de servico crescente por nivel Maslow (basico < conforto < luxo);
//   c) EMA de 30 d (passo, alpha 0/1 e valor invalido);
//   d) cap de caixa D6 (sem caixa = 0, caixa insuficiente corta, salario 0);
//   e) folha unica (D2/C1): pago <= caixa e pago + atraso == folha;
//   f) legado D3: decai monotonico e nunca fica negativo;
//   g) bordas: demanda 0, produtividade invalida e setor vazio.
//
// Nenhum numero de simulacao e' introduzido: os alvos/orcamentos abaixo sao
// parametros do TESTE (o fixture e' um mundo de bolso), nao dado de jogo.
#include "doctest/doctest.h"

#include "sim/services_demand.h"
#include "sim/sim_constants.h"

#include <cmath>

using doctest::Approx;

namespace {

constexpr int kEnvelope = ogs::services_demand::kEnvelopeLevels;

}  // namespace

TEST_CASE("R6b services_demand: envelope soma <= orcamento e reproduz o grupo") {
	const double target[kEnvelope] = {1000.0, 500.0, 100.0};
	const double total_target = 1600.0;
	for (int stratum = 0; stratum < 5; ++stratum) {
		double out[kEnvelope] = {};
		ogs::services_demand::service_envelope(target, stratum, out);
		double total = 0.0;
		double share_total = 0.0;
		for (int level = 0; level < kEnvelope; ++level) {
			CHECK(out[level] >= 0.0);
			CHECK(out[level] <= target[level] + 1e-12);
			total += out[level];
			share_total += out[level];
		}
		// Nada de renda nova: o servico cabe no MESMO orcamento.
		CHECK(total <= total_target + 1e-9);
		// O agregado do quintil e' a constante PROXY declarada do grupo.
		CHECK(share_total / total_target
			== Approx(ogs::services_demand::aggregate_share(stratum)));
	}
}

TEST_CASE("R6b services_demand: fracao de servico cresce por nivel Maslow") {
	const double target[kEnvelope] = {400.0, 800.0, 800.0};
	for (int stratum = 0; stratum < 5; ++stratum) {
		double out[kEnvelope] = {};
		ogs::services_demand::service_envelope(target, stratum, out);
		const double share_basic = out[0] / target[0];
		const double share_life = out[1] / target[1];
		const double share_lux = out[2] / target[2];
		CHECK(share_basic <= share_life + 1e-12);
		CHECK(share_life <= share_lux + 1e-12);
		CHECK(share_lux > share_basic);
	}
}

TEST_CASE("R6b services_demand: envelope sem orcamento nao inventa gasto") {
	double target[kEnvelope] = {0.0, 0.0, 0.0};
	double out[kEnvelope] = {1.0, 2.0, 3.0};
	ogs::services_demand::service_envelope(target, 4, out);
	for (int level = 0; level < kEnvelope; ++level) {
		CHECK(out[level] == 0.0);
	}
	// Orcamento negativo tambem zera (nunca gasto negativo).
	target[0] = -100.0;
	target[1] = -1.0;
	target[2] = -5.0;
	ogs::services_demand::service_envelope(target, 0, out);
	for (int level = 0; level < kEnvelope; ++level) {
		CHECK(out[level] == 0.0);
	}
}

TEST_CASE("R6b services_demand: EMA de 30 dias converge e aceita bordas") {
	const double alpha = ogs::kServicesDemandEmaAlpha;
	CHECK(alpha == Approx(1.0 / 30.0));
	double value = 0.0;
	for (int day = 0; day < 30; ++day) {
		value = ogs::services_demand::ema_step(value, 30.0, alpha);
	}
	// 30 passos de 1/30 sobre um alvo constante nao chegam ao alvo (EMA),
	// mas ficam a ~1/e; o importante e' ser monotono e <= alvo.
	CHECK(value > 0.0);
	CHECK(value < 30.0);
	// alpha 1 = salto para o alvo; alpha 0 = memoria congelada.
	CHECK(ogs::services_demand::ema_step(3.0, 9.0, 1.0) == Approx(9.0));
	CHECK(ogs::services_demand::ema_step(3.0, 9.0, 0.0) == Approx(3.0));
	// Valor invalido nao vira NaN no estado.
	const double nan = std::nan("");
	CHECK(ogs::services_demand::ema_step(nan, 5.0, alpha) == Approx(5.0 / 30.0));
	CHECK(ogs::services_demand::ema_step(2.0, nan, alpha) == Approx(2.0));
}

TEST_CASE("R6b services_demand: cap de caixa D6") {
	// Sem caixa nao ha vaga, mesmo com alvo alto.
	CHECK(ogs::services_demand::posted_cap(0.0, 1000.0, 2.0, 8.0) == 0.0);
	CHECK(ogs::services_demand::posted_cap(-5.0, 1000.0, 2.0, 8.0) == 0.0);
	// Caixa cobre 80 postos x 8 dias de salario 2 = 20 postos.
	CHECK(ogs::services_demand::posted_cap(320.0, 1000.0, 2.0, 8.0)
		== Approx(20.0));
	// Alvo abaixo do teto: vale o alvo.
	CHECK(ogs::services_demand::posted_cap(320.0, 5.0, 2.0, 8.0)
		== Approx(5.0));
	// Salario invalido nao cobra nada: o teto e' o alvo.
	CHECK(ogs::services_demand::posted_cap(320.0, 1000.0, 0.0, 8.0)
		== Approx(1000.0));
	// Alvo 0 ou invalido: nenhuma vaga.
	CHECK(ogs::services_demand::posted_cap(320.0, 0.0, 2.0, 8.0) == 0.0);
}

TEST_CASE("R6b services_demand: folha unica conserva dinheiro (D2/C1)") {
	// A folha paga nunca excede o caixa; o resto e' atraso (passivo).
	const double bill = 500.0;
	struct Case {
		double cash;
		double expected_paid;
	};
	const Case cases[] = {{1000.0, 500.0}, {200.0, 200.0}, {0.0, 0.0},
		{-10.0, 0.0}};
	for (const Case& item : cases) {
		const double paid = ogs::services_demand::payroll_paid(bill, item.cash);
		CHECK(paid == Approx(item.expected_paid));
		CHECK(paid <= std::max(0.0, item.cash) + 1e-12);
		const double arrears = bill - paid;
		CHECK(paid + arrears == Approx(bill));
		CHECK(arrears >= 0.0);
	}
	// Folha negativa nao paga nada (nunca credito inventado).
	CHECK(ogs::services_demand::payroll_paid(-1.0, 100.0) == 0.0);
}

TEST_CASE("R6b services_demand: publicado e' formal+legado no ON (fix 4)") {
	// D2/fix 4: no fecho da contabilidade (`phase_accounting`) o ON publica a
	// folha unica e NAO e' puxado de volta para o alvo residual.
	struct Case {
		double formal;
		double legacy;
	};
	const Case cases[] = {{0.0, 0.0}, {123.5, 0.0}, {0.0, 42.0},
		{1000.0, 2500.0}};
	for (const Case& item : cases) {
		const double published =
			ogs::services_demand::published_jobs(item.formal, item.legacy);
		CHECK(published == Approx(item.formal + item.legacy));
		// Alvo residual bem acima do publicado: com ON ele e' ignorado (era o
		// defeito: o ajuste residual de 10%/dia somava ao publicado).
		const double close_on = ogs::services_demand::accounting_jobs(
			true, 999.0, item.formal, item.legacy, 5.0e8,
			ogs::kServiceAdjust);
		CHECK(close_on == Approx(item.formal + item.legacy));
	}
	// OFF inalterado: mesmo ajuste residual de 10% do gap por dia, para cima
	// e para baixo (o caminho de hoje nao muda).
	const double close_off_up = ogs::services_demand::accounting_jobs(
		false, 100.0, 40.0, 30.0, 200.0, ogs::kServiceAdjust);
	CHECK(close_off_up == Approx(110.0));
	const double close_off_down = ogs::services_demand::accounting_jobs(
		false, 200.0, 0.0, 0.0, 50.0, ogs::kServiceAdjust);
	CHECK(close_off_down == Approx(185.0));
}

TEST_CASE("R6b services_demand: legado decai monotonico e nao reposto") {
	const double separation_day = 0.02 / 30.0;
	double legacy = 1.0e6;
	double previous = legacy;
	int days_to_half = -1;
	for (int day = 0; day < 3650; ++day) {
		legacy = ogs::services_demand::legacy_after_separation(legacy,
			separation_day);
		CHECK(legacy <= previous);
		CHECK(legacy >= 0.0);
		if (days_to_half < 0 && legacy <= 0.5e6) {
			days_to_half = day + 1;
		}
		previous = legacy;
	}
	// 2%/mes -> meia-vida ~ 34 meses (~1030 dias), nunca reposto. Em 10 anos
	// (3650 d, ~3,5 meias-vidas) o estoque cai para ~9% e nao volta.
	CHECK(days_to_half > 900);
	CHECK(days_to_half < 1200);
	CHECK(legacy < 1.0e5);
	CHECK(ogs::services_demand::legacy_after_separation(-3.0, 0.5) == 0.0);
	CHECK(ogs::services_demand::legacy_after_separation(10.0, 1.0) == 0.0);
}

TEST_CASE("R6b services_demand: V* e bordas de demanda/produtividade") {
	CHECK(ogs::services_demand::jobs_for_demand(10.0, 3.0) == Approx(30.0));
	// Demanda 0 (setor sem comprador) nao cria vaga.
	CHECK(ogs::services_demand::jobs_for_demand(0.0, 3.0) == 0.0);
	// Setor vazio/invalido (jobs_per_unit <= 0) nao divide por zero.
	CHECK(ogs::services_demand::jobs_for_demand(10.0, 0.0) == 0.0);
	CHECK(ogs::services_demand::jobs_for_demand(10.0, -2.0) == 0.0);
	// Entrada invalida nunca devolve vaga negativa.
	CHECK(ogs::services_demand::jobs_for_demand(-10.0, 3.0) == 0.0);
}
