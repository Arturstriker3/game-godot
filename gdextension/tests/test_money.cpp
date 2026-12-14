// Etapa A do Money int64 - testes do tipo `sim/money.h` (docs/economy/money_int64.md).
//
// Cobrem so' o andaime: construcao/conversao explicita, soma exata, ticks como
// verdade (sem roundtrip), estouro detectado e recusado, divisao com resto,
// rateio por maior-resto (incl. pesos degenerados) e juro com carry < 1 tick.
// Nada aqui liga o tipo ao jogo: nenhum campo de `WorldState` e' `Money` ainda.
#include "doctest/doctest.h"

#include "sim/money.h"

#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace {

// O tipo nao aceita conversao implicita de double nem de int (doc 2.4) e nao
// expoe `operator/` silencioso: cada fronteira usa `divmod`.
static_assert(!std::is_convertible_v<double, ogs::Money>,
	"Money nao pode converter double implicitamente");
static_assert(!std::is_convertible_v<std::int64_t, ogs::Money>,
	"Money nao pode converter int64 implicitamente");
static_assert(!std::is_constructible_v<ogs::Money, double>,
	"Money nao tem construtor de double");
static_assert(ogs::Money{}.ticks == 0, "Money{} e' zero");

template <typename T, typename = void>
struct has_division : std::false_type {};
template <typename T>
struct has_division<T, std::void_t<decltype(std::declval<T>() / 3)>> : std::true_type {};
static_assert(!has_division<ogs::Money>::value,
	"Money nao tem operator/ silencioso; use divmod");

// Handler de estouro que "recusa": registra a operacao e sai do fluxo como o
// nucleo fara' na Etapa B (revertendo o dia). Se ele voltasse, `money_overflow`
// abortaria o processo - por isso o teste sempre intercepta.
struct OverflowProbe {
	OverflowProbe() { ogs::set_money_overflow_handler(&OverflowProbe::handle); }
	~OverflowProbe() { ogs::set_money_overflow_handler(nullptr); }
	OverflowProbe(const OverflowProbe&) = delete;
	OverflowProbe& operator=(const OverflowProbe&) = delete;

	static void handle(const char* op) {
		last_op = op;
		throw 42;
	}

	static const char* last_op;
};

const char* OverflowProbe::last_op = nullptr;

// true se a operacao foi recusada (o handler nao retornou).
template <typename Fn>
bool refused(Fn fn) {
	try {
		fn();
	} catch (int) {
		return true;
	}
	return false;
}

std::int64_t sum_ticks(const std::vector<ogs::Money>& parts) {
	std::int64_t total = 0;
	for (const ogs::Money& part : parts) {
		total += part.ticks;
	}
	return total;
}

} // namespace

TEST_CASE("money: construcao e conversao explicita") {
	CHECK(ogs::Money{}.ticks == 0);
	CHECK(ogs::Money{}.is_zero());
	CHECK(ogs::Money::from_ticks(1).ticks == 1);
	CHECK(ogs::Money::from_units_double(0.0001).ticks == 1);
	CHECK(ogs::Money::from_units_double(1.0).ticks == 10000);
	CHECK(ogs::Money::from_units_double(22.5).ticks == 225000);
	CHECK(ogs::Money::from_units_double(-0.0001).ticks == -1);
	CHECK(ogs::Money::from_ticks(1).to_units_double() == 0.0001);
	CHECK(ogs::Money::from_ticks(225000).to_units_double() == 22.5);
	// magnitude real do mundo (doc 2.2): 6.523.551.982,90 unidades.
	const ogs::Money world = ogs::Money::from_units_double(6523551982.9);
	CHECK(world.ticks == 65235519829000);
	CHECK(world.ticks < ogs::kMoneyTicksSanity);
}

TEST_CASE("money: valor menor que 1 tick arredonda documentado") {
	// Porta de borda: llround(units * 10000), meio para longe do zero.
	CHECK(ogs::Money::from_units_double(0.0).ticks == 0);
	CHECK(ogs::Money::from_units_double(0.00004).ticks == 0);
	CHECK(ogs::Money::from_units_double(0.00006).ticks == 1);
	CHECK(ogs::Money::from_units_double(-0.00004).ticks == 0);
	CHECK(ogs::Money::from_units_double(-0.00006).ticks == -1);
	// menor folha medida (0,05956) vira 595,6 ticks (doc 2.2).
	CHECK(ogs::Money::from_units_double(0.05956).ticks == 596);
	// juro diario medido (0,1183) vira 1183 ticks.
	CHECK(ogs::Money::from_units_double(0.1183).ticks == 1183);
}

// D-143: a porta floor sobe a folga de ulp com a magnitude. Acima de ~1e6
// unidades o ulp do `double` ja' passa de 1e-6 tick, e o roundtrip
// `port_to_money_floor(port_to_double(t))` perdia 1 tick (gate 90 d, dias 70
// e 76: `delta_ticks=1`). O meio tick continua indo para baixo no floor e
// arredondando para longe do zero na porta de credito.
TEST_CASE("D-143: porta floor preserva a grade grande e respeita o meio tick") {
	CHECK(ogs::port_to_money_floor(0.00004).ticks == 0);
	CHECK(ogs::port_to_money_floor(0.00005).ticks == 0); // 0,5 tick -> baixo
	CHECK(ogs::port_to_money(0.00005).ticks == 1);
	CHECK(ogs::port_to_money_floor(0.00025).ticks == 2); // 2,5 ticks -> 2
	CHECK(ogs::port_to_money(0.00025).ticks == 3);
	// Valores de grade que falhavam no floor absoluto (1 tick perdido).
	const std::int64_t bad_cases[] = {
		43199104904LL, 94088481639LL, 10000000000000LL, 65235519829000LL};
	for (const std::int64_t t : bad_cases) {
		const ogs::Money money = ogs::Money::from_ticks(t);
		const double units = money.to_units_double();
		CHECK(ogs::port_to_money_floor(units).ticks == t);
		CHECK(ogs::port_to_money_bounded(units, units).ticks == t);
	}
	// Fracao real de tick (0,75) continua caindo para baixo em valor grande.
	const std::int64_t big = 43199104904LL;
	const double with_frac = ogs::Money::from_ticks(big).to_units_double()
		+ 0.000075;
	CHECK(ogs::port_to_money_floor(with_frac).ticks == big);
	// Saldo fracionario: o bounded nao passa do floor do caixa.
	CHECK(ogs::port_to_money_bounded(2.0, 1.5).ticks == 15000);
	CHECK(ogs::port_to_money_bounded(0.00075, 0.0007).ticks == 7);
}

TEST_CASE("money: soma exata (double nao serve como ledger)") {
	// Soma classica: 0,1 dez vezes em double nao fecha 1,0; em ticks fecha.
	const ogs::Money tent = ogs::Money::from_units_double(0.1);
	CHECK(tent.ticks == 1000);
	ogs::Money total{};
	for (int i = 0; i < 10; ++i) {
		total += tent;
	}
	CHECK(total.ticks == 10000);
	CHECK(total == ogs::Money::from_units_double(1.0));

	double drift = 0.0;
	for (int i = 0; i < 10; ++i) {
		drift += 0.1;
	}
	CHECK(drift != 1.0); // o mesmo somado em `double` deriva

	// Soma de valores grandes continua exata em ticks.
	const ogs::Money a = ogs::Money::from_ticks(9000000000000000000LL);
	const ogs::Money b = ogs::Money::from_ticks(200000000000000000LL);
	CHECK((a + b).ticks == 9200000000000000000LL);
	CHECK((a - b).ticks == 8800000000000000000LL);
	CHECK((ogs::Money::from_ticks(3) * 7).ticks == 21);
	CHECK((7 * ogs::Money::from_ticks(3)).ticks == 21);
	CHECK((ogs::Money::from_ticks(5) - ogs::Money::from_ticks(8)).ticks == -3);
}

TEST_CASE("money: os ticks sao a verdade (roundtrip nao e' usado)") {
	// Acima de 2^53 ticks o `double` nao resolve a unidade, mas o ledger segue
	// exato: dois valores diferentes em ticks sao o MESMO double.
	const ogs::Money big = ogs::Money::from_ticks((std::int64_t{1} << 53) + 3);
	const ogs::Money next = big + ogs::Money::from_ticks(1);
	CHECK(big != next);
	CHECK(next.ticks - big.ticks == 1);
	CHECK(static_cast<double>(big.ticks) == static_cast<double>(next.ticks));

	// Na faixa exata o roundtrip confere, mas a verdade continua sendo `ticks`.
	const ogs::Money one_tick = ogs::Money::from_ticks(1);
	CHECK(ogs::Money::from_units_double(one_tick.to_units_double()) == one_tick);
}

TEST_CASE("money: estouro detectado e recusado (nunca satura)") {
	OverflowProbe probe;
	constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
	constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

	CHECK(refused([] { return ogs::Money::from_ticks(kMax) + ogs::Money::from_ticks(1); }));
	CHECK(std::string(OverflowProbe::last_op) == "add");

	CHECK(refused([] { return ogs::Money::from_ticks(kMin) - ogs::Money::from_ticks(1); }));
	CHECK(std::string(OverflowProbe::last_op) == "sub");

	CHECK(refused([] { return -ogs::Money::from_ticks(kMin); }));
	CHECK(std::string(OverflowProbe::last_op) == "neg");

	CHECK(refused([] { return ogs::Money::from_ticks(kMax / 2 + 1) * 2; }));
	CHECK(std::string(OverflowProbe::last_op) == "mul");

	CHECK(refused([] { return ogs::Money::from_units_double(1.0e15); }));
	CHECK(std::string(OverflowProbe::last_op) == "from_units_double");

	CHECK(refused([] {
		return ogs::Money::from_units_double(std::numeric_limits<double>::quiet_NaN());
	}));
	CHECK(refused([] {
		return ogs::Money::from_units_double(std::numeric_limits<double>::infinity());
	}));

	CHECK(refused([] { return ogs::divmod(ogs::Money::from_ticks(kMin), -1); }));
	CHECK(std::string(OverflowProbe::last_op) == "divmod");
}

TEST_CASE("money: divisao com resto explicito") {
	const ogs::MoneyDivision d = ogs::divmod(ogs::Money::from_ticks(10), 3);
	CHECK(d.quotient.ticks == 3);
	CHECK(d.remainder.ticks == 1);
	CHECK(d.quotient * 3 + d.remainder == ogs::Money::from_ticks(10));

	// Quociente trunca para zero e o resto segue o sinal do dividendo.
	const ogs::MoneyDivision neg = ogs::divmod(ogs::Money::from_ticks(-10), 3);
	CHECK(neg.quotient.ticks == -3);
	CHECK(neg.remainder.ticks == -1);
	CHECK(neg.quotient * 3 + neg.remainder == ogs::Money::from_ticks(-10));

	const ogs::MoneyDivision zero = ogs::divmod(ogs::Money{}, 7);
	CHECK(zero.quotient.is_zero());
	CHECK(zero.remainder.is_zero());

	const ogs::MoneyDivision big = ogs::divmod(ogs::Money::from_ticks(1000001), 10000);
	CHECK(big.quotient.ticks == 100);
	CHECK(big.remainder.ticks == 1);
}

TEST_CASE("money: rateio por maior-resto conserva o total") {
	// Exemplo do doc 3.5: 101 ticks com 0,5 / 0,25 / 0,25 -> 51 / 25 / 25.
	const std::vector<ogs::Money> doc = ogs::split_largest_remainder(
		ogs::Money::from_ticks(101), {0.5, 0.25, 0.25});
	CHECK(doc.size() == 3);
	CHECK(doc[0].ticks == 51);
	CHECK(doc[1].ticks == 25);
	CHECK(doc[2].ticks == 25);
	CHECK(sum_ticks(doc) == 101);

	// Pesos iguais: empate de fracao -> menor indice primeiro (determinismo).
	const std::vector<ogs::Money> equal = ogs::split_largest_remainder(
		ogs::Money::from_ticks(100), {1.0, 1.0, 1.0});
	CHECK(equal[0].ticks == 34);
	CHECK(equal[1].ticks == 33);
	CHECK(equal[2].ticks == 33);
	CHECK(sum_ticks(equal) == 100);

	// Um unico peso fica com tudo.
	const std::vector<ogs::Money> single = ogs::split_largest_remainder(
		ogs::Money::from_ticks(101), {7.5});
	CHECK(single.size() == 1);
	CHECK(single[0].ticks == 101);

	// Pesos todos zero (degenerado): rateio equipes, soma continua exata.
	const std::vector<ogs::Money> zeros = ogs::split_largest_remainder(
		ogs::Money::from_ticks(101), {0.0, 0.0, 0.0});
	CHECK(zeros[0].ticks == 34);
	CHECK(zeros[1].ticks == 34);
	CHECK(zeros[2].ticks == 33);
	CHECK(sum_ticks(zeros) == 101);

	// Peso invalido (NaN/inf/negativo) conta como zero; o resto vai ao valido.
	const std::vector<ogs::Money> dirty = ogs::split_largest_remainder(
		ogs::Money::from_ticks(101),
		{std::numeric_limits<double>::quiet_NaN(),
			std::numeric_limits<double>::infinity(), -3.0, 1.0});
	CHECK(dirty[0].is_zero());
	CHECK(dirty[1].is_zero());
	CHECK(dirty[2].is_zero());
	CHECK(dirty[3].ticks == 101);

	// Total zero -> todas as partes zero.
	const std::vector<ogs::Money> nothing = ogs::split_largest_remainder(
		ogs::Money{}, {1.0, 2.0});
	CHECK(sum_ticks(nothing) == 0);
	CHECK(nothing[0].is_zero());
	CHECK(nothing[1].is_zero());

	// Total negativo: rateia pelo modulo e as partes saem negativas.
	const std::vector<ogs::Money> negative = ogs::split_largest_remainder(
		ogs::Money::from_ticks(-101), {0.5, 0.25, 0.25});
	CHECK(negative[0].ticks == -51);
	CHECK(negative[1].ticks == -25);
	CHECK(negative[2].ticks == -25);
	CHECK(sum_ticks(negative) == -101);

	// Magnitude real: soma das partes == total em ticks, sem resto perdido.
	const ogs::Money world = ogs::Money::from_units_double(6523551982.9);
	const std::vector<ogs::Money> big = ogs::split_largest_remainder(
		world, {1.0, 2.0, 3.0, 4.0});
	CHECK(sum_ticks(big) == world.ticks);
}

TEST_CASE("money: juro com carry sub-tick") {
	// Exemplo medido do doc 3.1: P = 9.312,00 (93.120.000 ticks), 0,4637% a.a.
	// B5b: carry inteiro no numerador pendente (1/D tick, D = 365e9).
	ogs::MoneyCarry carry;
	const ogs::Money principal = ogs::Money::from_ticks(93120000);
	const ogs::Money day1 = carry.accrue(principal, 0.004637);
	CHECK(day1.ticks == 1183); // 0,1183 unidade cobrada
	CHECK(carry.residual > 0);
	CHECK(carry.residual < ogs::kMoneyCarryDenom);
	CHECK(carry.residual == 2440000000LL); // 0,00668 tick em unidades de 1/D

	std::int64_t charged = day1.ticks;
	for (int day = 2; day <= 365; ++day) {
		const ogs::Money today = carry.accrue(principal, 0.004637);
		CHECK(today.ticks >= 1183);
		CHECK(today.ticks <= 1184);
		CHECK(carry.residual >= 0);
		CHECK(carry.residual < ogs::kMoneyCarryDenom);
		charged += today.ticks;
	}
	// B5b, identidade telescopica: 365 dias fecham EXATOS no total anual
	// floor(365 * N / D) — o resto da divisao por 365 esta' dentro do carry,
	// entao a diferenca para o exato e' sempre < 1 tick.
	const std::int64_t annual_ticks = (std::int64_t{365} *
		principal.ticks * 4637000LL) / ogs::kMoneyCarryDenom;
	CHECK(annual_ticks == 431797);
	CHECK(charged == annual_ticks);
	CHECK(carry.residual < ogs::kMoneyCarryDenom);

	// Juro diario < 1 tick: cobra zero ate' o carry completar o tick.
	ogs::MoneyCarry tiny;
	const ogs::Money cent = ogs::Money::from_ticks(100);
	CHECK(tiny.accrue(cent, 0.004637).is_zero());
	std::int64_t accumulated = 0;
	for (int day = 0; day < 1000; ++day) {
		accumulated += tiny.accrue(cent, 0.004637).ticks;
	}
	CHECK(accumulated == 1); // 100 ticks x 0,4637% a.a. x 1000 d = 1,27 ticks

	// Taxa zero nao move nada e nao acumula resto.
	ogs::MoneyCarry idle;
	CHECK(idle.accrue(principal, 0.0).is_zero());
	CHECK(idle.residual == 0);
}

TEST_CASE("money: formatacao de display") {
	CHECK(ogs::format_units(ogs::Money{}) == "0.00");
	CHECK(ogs::format_units(ogs::Money::from_units_double(1234.5678)) == "1234.57");
	CHECK(ogs::format_units(ogs::Money::from_units_double(-1234.5678)) == "-1234.57");
	CHECK(ogs::format_units(ogs::Money::from_units_double(-1234.5678), 4) == "-1234.5678");
	CHECK(ogs::format_units(ogs::Money::from_ticks(9999)) == "1.00");
	CHECK(ogs::format_units(ogs::Money::from_ticks(10000), 0) == "1");
	CHECK(ogs::format_units(ogs::Money::from_ticks(-10)) == "0.00"); // -0,001 < meio centavo
	CHECK(ogs::format_units(ogs::Money::from_ticks(1)) == "0.00");
	CHECK(ogs::format_units(ogs::Money::from_ticks(1), 4) == "0.0001");
}
