// B1 — regressao do FECHO DA RENDA (`split_household_savings`).
//
// O fecho quantiza o total das familias UMA vez por cidade e rateia por
// maior-resto. O defeito que este teste prende: arredondar cada quintil
// separadamente (ate meio tick por estrato por cidade) muda a soma do mundo —
// foi o vazamento residual nomeado na caca de conservacao.
#include "doctest/doctest.h"

#include "sim/household_close.h"
#include "sim/money.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr std::size_t kStrata = 5;

std::int64_t sum_ticks(const std::vector<ogs::Money>& parts) {
	std::int64_t total = 0;
	for (const ogs::Money& part : parts) {
		total += part.ticks;
	}
	return total;
}

} // namespace

TEST_CASE("renda: fecho com input em tick nao cria nem perde tick (N cidades)") {
	// O caso do jogo depois do B1: cada debito/credito ja' move o MESMO
	// `Money`, entao o caixa dos quintis fecha em tick. O fecho tem de
	// devolver exatamente esse total — antes cada quintil era arredondado
	// sozinho e o mundo ganhava/perdia ate meio tick por cidade.
	std::int64_t world_input = 0;
	std::int64_t world_parts = 0;
	for (int city = 0; city < 8; ++city) {
		const double bump = 0.0001 * city;
		const double cash[kStrata] = {
			10.0001 + bump,
			10.0002 + bump,
			10.0003 + bump,
			10.0004 + bump,
			10.0005 + bump,
		};
		double total_units = 0.0;
		for (const double value : cash) {
			total_units += value;
		}
		const ogs::Money expected = ogs::port_to_money(total_units);
		const std::vector<ogs::Money> parts =
			ogs::split_household_savings(cash, kStrata);
		REQUIRE(parts.size() == kStrata);
		CHECK(sum_ticks(parts) == expected.ticks);
		world_input += expected.ticks;
		world_parts += sum_ticks(parts);
	}
	// A soma do mundo e' o total exato — nenhum residuo por cidade.
	CHECK(world_parts == world_input);
}

TEST_CASE("renda: fecho com resto fracionario quantiza o total UMA vez") {
	// 2.469.145 ticks por quintil (meio tick): arredondar cada quintil antes
	// de somar daria 2 ticks a mais que quantizar o total uma vez.
	const double per_stratum_units = 24.69145;
	double cash[kStrata] = {};
	double total_units = 0.0;
	for (double& value : cash) {
		value = per_stratum_units;
		total_units += value;
	}
	const ogs::Money expected = ogs::port_to_money(total_units);
	const std::vector<ogs::Money> parts =
		ogs::split_household_savings(cash, kStrata);
	REQUIRE(parts.size() == kStrata);
	CHECK(sum_ticks(parts) == expected.ticks);
	const std::int64_t per_stratum_total =
		static_cast<std::int64_t>(kStrata)
		* static_cast<std::int64_t>(std::llround(
			per_stratum_units * static_cast<double>(ogs::kMoneyScale)));
	CHECK(expected.ticks != per_stratum_total);
}

TEST_CASE("renda: fecho de cidade sem caixa nao inventa dinheiro") {
	const double cash[kStrata] = {0.0, 0.0, 0.0, 0.0, 0.0};
	const std::vector<ogs::Money> parts =
		ogs::split_household_savings(cash, kStrata);
	REQUIRE(parts.size() == kStrata);
	CHECK(sum_ticks(parts) == 0);
	for (const ogs::Money& part : parts) {
		CHECK(part.ticks == 0);
	}
}

// D-143: o fecho soma o caixa CRU dos quintis (peso negativo vira 0, mas o
// deficit desconta do total). Antes o total somava `max(0, cash[s])`: um
// quintil que estourou o caixa em 1 tick por arredondamento de pagamento
// (firmas ja' creditadas pelo valor cheio) tinha o deficit ignorado e o
// mundo ganhava 1 tick (gate 90 d, dias 70 e 76, nascido na fase income).
TEST_CASE("D-143: fecho absorve deficit de 1 tick em vez de criar dinheiro") {
	const double cash[kStrata] = {10.0, -0.0001, 0.0, 0.0, 0.0};
	const std::vector<ogs::Money> parts =
		ogs::split_household_savings(cash, kStrata);
	REQUIRE(parts.size() == kStrata);
	CHECK(sum_ticks(parts) == 99999);
	CHECK(parts[0].ticks == 99999);
	CHECK(parts[1].ticks == 0);
}
