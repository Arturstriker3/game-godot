// Money - dinheiro do nucleo em ticks inteiros de 1e-4 (doc: money_int64.md).
//
// ETAPA A (andaime): este cabecalho define o tipo e as fronteiras explicitas
// (conversao, divisao com resto, rateio por maior-resto, juro com carry) e
// NADA do jogo o inclui ainda. Nenhum campo de `WorldState` e' `Money` nesta
// etapa; a migracao bloco a bloco comeca na Etapa B.
//
// Regras do tipo (doc 2.1/2.4):
//   - a verdade e' `ticks` (int64); `double` so entra/sai por porta explicita
//     (`from_units_double`/`to_units_double`) e nunca por conversao implicita;
//   - `+`, `-`, negacao e `*` por inteiro sao checados; estouro NUNCA satura
//     (saturar cria/destroi dinheiro e quebra a conservacao) - em debug
//     `assert`, em release a operacao e' recusada via handler/violacao;
//   - nao existe `operator/` silencioso: a fronteira declara quem arredonda
//     (doc 3.1-3.5) e a divisao com resto e' `divmod`.
//
// Sem godot-cpp: STL apenas, como o resto de `opengs_sim`.
#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h> // _umul128/_udiv128 (fallback 128 bits sem __int128)
#endif

namespace ogs {

// 1 unidade = 10.000 ticks (tick = 0,0001). Doc 2.2: maior multiplo de 10 que
// mantem margem >= 100x ate 2^53 (teto exato de `double`).
constexpr std::int64_t kMoneyScale = 10000;

// Guarda de diagnostico (doc 2.3): acima disso a sonda/gate nao converte para
// `float`; o save continua exato porque `Money` e' inteiro cru.
constexpr std::int64_t kMoneyTicksSanity = (std::int64_t{1} << 52);

// Denominador do carry de juro (doc 3.1, B5b): o resto da conta diaria fica em
// unidades de 1/D tick, com D = 365 * 1e9. O carry vive em [0, D), portanto
// sempre < 1 tick de dinheiro.
constexpr std::int64_t kMoneyCarryDenom = 365 * std::int64_t{1000000000};

// Dinheiro como agregado de um unico campo: `Money{}` e' zero e o valor so
// entra por `from_ticks`/`from_units_double` (construcao explicita; nao existe
// conversao implicita de int/double).
struct Money {
	std::int64_t ticks = 0;

	constexpr Money() = default;
	// Construcao so' por ticks, e explicita: `Money m = 5;` nao compila.
	explicit constexpr Money(std::int64_t t) : ticks(t) {}
	// NUNCA construir de ponto flutuante: unica porta e' from_units_double.
	template <typename T, std::enable_if_t<std::is_floating_point_v<T>, int> = 0>
	Money(T) = delete;

	static constexpr Money from_ticks(std::int64_t t) { return Money{t}; }

	// Porta de borda (dado/definicao/fixture/comando/save v47): nome longo e
	// explicito de proposito. Arredonda meio para longe do zero via llround
	// (doc 2.4): 0,00005 unidade = 0,5 tick -> 1 tick; 0,00004 -> 0 ticks.
	// NaN/inf/fora da faixa int64 e' estouro recusado, nunca clamp.
	static Money from_units_double(double units);

	// Porta "floor" (doc 3.3): a fracao multiplicada por uma participacao
	// arredonda para BAIXO e o resto fica com o pagador. Usada so' na
	// amortizacao por receita; o resto nunca vira carry.
	static Money from_units_floor(double units);

	// So display/status/diagnostico/log (doc 2.1). Nao use como caminho de
	// calculo nem para comparar dinheiro.
	double to_units_double() const;

	bool is_zero() const { return ticks == 0; }
};

// ---------------------------------------------------------------------------
// Estouro: nunca saturar. Em debug, `assert`; em release, a operacao e'
// recusada. Quem quiser reverter o dia instala um handler (o nucleo fara isso
// na Etapa B, registrando a violacao `money_overflow` e revertendo o tick como
// qualquer outro invariante). O handler NAO deve retornar: se retornar, o
// processo aborta - e' melhor perder o dia do que seguir com ledger errado.
// ---------------------------------------------------------------------------
namespace detail {

using MoneyOverflowHandler = void (*)(const char* op);

inline MoneyOverflowHandler& money_overflow_handler() {
	static MoneyOverflowHandler handler = nullptr;
	return handler;
}

[[noreturn]] inline void money_overflow(const char* op) {
	if (MoneyOverflowHandler handler = money_overflow_handler()) {
		handler(op); // deve abortar o dia (reverter); se retornar, cai no aborto.
	}
	assert(false && "Money: estouro de int64 recusado (nunca satura)");
	std::fprintf(stderr, "Money: estouro de int64 em %s recusado (nunca satura)\n", op);
	std::abort();
}

[[noreturn]] inline void money_division_by_zero() {
	assert(false && "Money: divisao por zero recusada");
	std::fprintf(stderr, "Money: divisao por zero recusada\n");
	std::abort();
}

} // namespace detail

// Instala (ou limpa, com nullptr) o handler de estouro. Escopo de processo:
// uma instalacao por sessao/run de simulacao.
inline void set_money_overflow_handler(detail::MoneyOverflowHandler handler) {
	detail::money_overflow_handler() = handler;
}

inline Money Money::from_units_double(double units) {
	// Mesma expressao do doc (llround(units * kMoneyScale)); o teto de faixa
	// confere com o valor ja multiplicado, entao `llround` nunca e' UB.
	const double scaled = units * static_cast<double>(kMoneyScale);
	constexpr double kInt64Top = 9223372036854775808.0; // 2^63
	if (!std::isfinite(scaled) || scaled >= kInt64Top || scaled < -kInt64Top) {
		detail::money_overflow("from_units_double");
	}
	return Money::from_ticks(static_cast<std::int64_t>(std::llround(scaled)));
}

inline Money Money::from_units_floor(double units) {
	// Doc 3.3 (amortizacao por receita): floor(receita_ticks x participacao).
	// A parte fracionaria de tick permanece com o pagador, entao nao ha carry.
	const double scaled = std::floor(units * static_cast<double>(kMoneyScale));
	constexpr double kInt64Top = 9223372036854775808.0; // 2^63
	if (!std::isfinite(scaled) || scaled >= kInt64Top || scaled < -kInt64Top) {
		detail::money_overflow("from_units_floor");
	}
	return Money::from_ticks(static_cast<std::int64_t>(scaled));
}

inline double Money::to_units_double() const {
	return static_cast<double>(ticks) / static_cast<double>(kMoneyScale);
}

// ---------------------------------------------------------------------------
// Portas do ledger (B5a). UMA conversao por fronteira: o calculo continua em
// `double` (juro/amortizacao so ganham quantizacao fina no B5b) e o
// armazenamento e' `Money`; leitura de campo migrado para `double` e escrita
// de valor calculado para o campo passam por aqui, nomeadas de proposito.
//
//   port_to_money(valor_double)  -> ticks (arredonda 0,5 tick para longe do 0)
//   port_to_double(campo_money)  -> unidades (display/calculo ja quantizado)
//
// Nao use estas portas dentro de aritmetica de dinheiro (Money + Money); elas
// existem para a fronteira `double` <-> ledger enquanto os blocos nao migram.
// ---------------------------------------------------------------------------
inline Money port_to_money(double units) { return Money::from_units_double(units); }

inline double port_to_double(Money amount) { return amount.to_units_double(); }

// Floor do EFETIVO em ticks (D-139, credit/R1b). O valor vem de um caixa/saldo
// `double` que JA' esta' (ou deveria estar) na grade de ticks: uma soma ou
// subtracao em `double` pode cair um ulp ABAIXO da grade (0,0547 - 0,0328 =
// 0,021899999999999996 -> floor cru = 218 ticks em vez de 219) e o pagador
// perderia um tick inteiro. A tolerancia absorve o ulp; a fracao REAL de tick
// (>= 0,5 tick) continua indo para baixo, entao o pagador nunca paga mais do
// que tem e o resto fica com ele.
//
// D-143: a folga NAO pode ser so' absoluta (1e-6 tick). Acima de ~1e6
// unidades (1e10 ticks) o ulp do `double` ja' passa de 1e-6 tick, entao o
// roundtrip `port_to_money_floor(port_to_double(t))` perdia 1 tick inteiro em
// ~5% dos valores: o pagador devia t e debitava t-1 (ou o contador queimava
// t e o caixa so' caia t-1), e o invariante de conservacao acusava
// `delta_ticks=1` em dias raros (gate 90 d: dias 70 e 76). A folga acompanha
// a representacao (4 ulps de |scaled|) e segue ordens de grandeza abaixo de
// 0,5 tick ate' |units| ~ 5e10 (o mundo tem ~6,6e9).
inline Money port_to_money_floor(double units) {
	if (!(units > 0.0)) {
		return Money{};
	}
	const double scaled = units * static_cast<double>(kMoneyScale);
	constexpr double kUlpTicks = 1e-6;
	const double ulp_margin = 4.0
		* std::numeric_limits<double>::epsilon() * std::abs(scaled);
	const double tolerance = std::max(kUlpTicks, ulp_margin);
	const double floored = std::floor(scaled + tolerance);
	constexpr double kInt64Top = 9223372036854775808.0; // 2^63
	if (!std::isfinite(scaled) || !std::isfinite(floored)
			|| floored >= kInt64Top || floored < -kInt64Top) {
		detail::money_overflow("port_to_money_floor");
	}
	return Money::from_ticks(static_cast<std::int64_t>(floored));
}

// Debito de um estagio `double` contra um caixa/saldo `double`. `port_to_money`
// arredonda ao tick mais proximo (0,5 para longe do zero), entao debitar
// `port_to_double(port_to_money(min(x, caixa)))` deixa ate meio tick NEGATIVO
// quando `x` encosta no saldo (sonda b5_branch10, dia 0: sweep de deposito dos
// grupos de eletronicos). Esta porta limita a parcela a floor(caixa) em ticks:
// o pagador fica com a fracao de tick, o caixa nunca negativa e a contraparte
// usa o MESMO `Money` (porta unica, sem segunda quantizacao).
inline Money port_to_money_bounded(double units, double cash_available) {
	Money amount = port_to_money(units);
	if (amount.ticks < 0) {
		amount = Money{};
	}
	const double cash = std::isfinite(cash_available)
		? std::max(0.0, cash_available) : 0.0;
	// D-143: o limite usa a MESMA porta floor da grade (ulp relativo). O
	// `Money::from_units_floor` cru perdia 1 tick em ~6% dos caixas que JA'
	// estavam na grade (inclusive pequenos: `from_units_floor(3e-4) == 2`),
	// entao um pedido que cabia no saldo era cortado em 1 tick e o chamador
	// que confia no retorno (ex.: autoconstrucao) creditava mais do que saiu.
	const Money limit = port_to_money_floor(cash);
	return amount.ticks > limit.ticks ? limit : amount;
}

// ---------------------------------------------------------------------------
// Comparacao exata sobre ticks.
// ---------------------------------------------------------------------------
constexpr bool operator==(Money a, Money b) { return a.ticks == b.ticks; }
constexpr std::strong_ordering operator<=>(Money a, Money b) {
	return a.ticks <=> b.ticks;
}

// ---------------------------------------------------------------------------
// Aritmetica checada. `-Wconversion` (doc 2.4) vale para o alvo, mas as
// conversoes aqui sao todas explicitas.
// ---------------------------------------------------------------------------
inline Money operator+(Money a, Money b) {
	std::int64_t out = 0;
	if (__builtin_add_overflow(a.ticks, b.ticks, &out)) {
		detail::money_overflow("add");
	}
	return Money{out};
}

inline Money operator-(Money a, Money b) {
	std::int64_t out = 0;
	if (__builtin_sub_overflow(a.ticks, b.ticks, &out)) {
		detail::money_overflow("sub");
	}
	return Money{out};
}

inline Money operator-(Money a) {
	if (a.ticks == std::numeric_limits<std::int64_t>::min()) {
		detail::money_overflow("neg");
	}
	return Money{-a.ticks};
}

inline Money operator*(Money a, std::int64_t factor) {
	std::int64_t out = 0;
	if (__builtin_mul_overflow(a.ticks, factor, &out)) {
		detail::money_overflow("mul");
	}
	return Money{out};
}

inline Money operator*(std::int64_t factor, Money a) { return a * factor; }

inline Money& operator+=(Money& a, Money b) { return a = a + b; }
inline Money& operator-=(Money& a, Money b) { return a = a - b; }
inline Money& operator*=(Money& a, std::int64_t factor) { return a = a * factor; }

// ---------------------------------------------------------------------------
// Divisao com resto explicito (nao existe `operator/` de proposito).
// ---------------------------------------------------------------------------
struct MoneyDivision {
	Money quotient;
	Money remainder; // mesmo sinal do dividendo (regra da divisao inteira)
};

// Divisao inteira truncada. Cada fronteira do doc (3.1-3.5) decide o
// arredondamento (floor/ceil) e quem fica com o resto; este helper nao esconde
// essa decisao.
inline MoneyDivision divmod(Money total, std::int64_t divisor) {
	if (divisor == 0) {
		detail::money_division_by_zero();
	}
	if (total.ticks == std::numeric_limits<std::int64_t>::min() && divisor == -1) {
		detail::money_overflow("divmod");
	}
	return MoneyDivision{Money::from_ticks(total.ticks / divisor),
		Money::from_ticks(total.ticks % divisor)};
}

// ---------------------------------------------------------------------------
// Rateio por maior-resto (doc 3.5): a soma das partes e' EXATA por construcao.
//
//   cota_i = floor(|total| * peso_i / soma_pesos); R = |total| - soma(floors)
//   vai para as R maiores fracoes, empate -> menor indice (deterministico).
//
// Pesos degenerados (declarado): peso nao-finito ou <= 0 conta como 0; se
// nenhum peso for positivo, todos pesam 1 (rateio equipes) - nunca perde o
// total. `total` negativo e' rateado pelo modulo e as partes sai negativas.
// Lista de pesos vazia com total != 0 e' recusada (nao ha' onde por o dinheiro).
// ---------------------------------------------------------------------------
inline std::vector<Money> split_largest_remainder(Money total,
		const std::vector<double>& weights) {
	const std::size_t n = weights.size();
	std::vector<Money> parts(n, Money{});
	if (n == 0) {
		if (!total.is_zero()) {
			detail::money_overflow("split");
		}
		return parts;
	}

	std::vector<long double> w(n, 0.0L);
	long double wsum = 0.0L;
	for (std::size_t i = 0; i < n; ++i) {
		const double raw = weights[i];
		if (std::isfinite(raw) && raw > 0.0) {
			w[i] = static_cast<long double>(raw);
			wsum += w[i];
		}
	}
	if (wsum <= 0.0L) {
		for (std::size_t i = 0; i < n; ++i) {
			w[i] = 1.0L;
		}
		wsum = static_cast<long double>(n);
	}

	const bool negative = total.ticks < 0;
	const std::uint64_t magnitude = negative
		? static_cast<std::uint64_t>(-(total.ticks + 1)) + 1u
		: static_cast<std::uint64_t>(total.ticks);

	std::vector<std::uint64_t> floors(n, 0);
	std::vector<long double> fractions(n, 0.0L);
	std::uint64_t assigned = 0;
	for (std::size_t i = 0; i < n; ++i) {
		const long double share =
			static_cast<long double>(magnitude) * w[i] / wsum;
		const long double fl = std::floor(share);
		floors[i] = static_cast<std::uint64_t>(fl);
		fractions[i] = share - fl;
		assigned += floors[i];
	}

	// Guarda de 1 tick para total perto de int64: o erro de arredondamento do
	// `long double` pode somar 1 tick a mais nos floors. Retira das primeiras
	// cotas nao-nulas (deterministico) para a soma continuar exata.
	std::uint64_t excess = assigned > magnitude ? assigned - magnitude : 0u;
	for (std::size_t i = 0; i < n && excess > 0; ++i) {
		if (floors[i] > 0) {
			--floors[i];
			--excess;
		}
	}
	assigned = 0;
	for (std::size_t i = 0; i < n; ++i) {
		assigned += floors[i];
	}
	const std::uint64_t leftover = magnitude - assigned; // < n

	std::vector<std::size_t> order(n, 0);
	for (std::size_t i = 0; i < n; ++i) {
		order[i] = i;
	}
	// stable_sort: empate de fracao mantem o menor indice primeiro.
	std::stable_sort(order.begin(), order.end(),
		[&fractions](std::size_t a, std::size_t b) {
			return fractions[a] > fractions[b];
		});
	for (std::uint64_t i = 0; i < leftover; ++i) {
		++floors[order[i]];
	}

	const std::uint64_t kInt64Top = std::uint64_t{1} << 63;
	for (std::size_t i = 0; i < n; ++i) {
		// total = INT64_MIN com um peso so': a magnitude = 2^63 nao cabe em
		// int64 positivo; o valor e' o proprio INT64_MIN.
		if (floors[i] == kInt64Top) {
			parts[i] = Money::from_ticks(std::numeric_limits<std::int64_t>::min());
			continue;
		}
		const std::int64_t part = static_cast<std::int64_t>(floors[i]);
		parts[i] = Money::from_ticks(negative ? -part : part);
	}
	return parts;
}

// ---------------------------------------------------------------------------
// Juro com carry sub-tick (doc 3.1, B5b): o resto < 1 tick fica com o devedor e
// so e' cobrado no dia em que completa o tick. O carry e' INTEIRO no numerador
// pendente: unidades de 1/D tick (D = 365 * 1e9), logo 0 <= residual < D.
// Nunca entra em `money_total`; entra no save como `BankLoan.interest_carry`.
//
//   juro_ticks = (P_ticks * r_nano + carry) / D
//   carry'     = (P_ticks * r_nano + carry) % D
//   r_nano     = llround(taxa_anual * 1e9)
// ---------------------------------------------------------------------------
namespace detail {

// Produto P_ticks x r_nano em 128 bits + carry, dividido por D com resto. O
// resultado (quociente) e' o juro em ticks; o resto volta ao carry. Nao usa
// ponto flutuante em nenhum passo.
inline void interest_divmod(std::int64_t principal_ticks,
		std::int64_t rate_nano, std::int64_t carry, std::int64_t* whole,
		std::int64_t* rest) {
	assert(principal_ticks >= 0 && "interest_divmod: principal negativo");
	assert(rate_nano >= 0 && "interest_divmod: taxa negativa");
	assert(carry >= 0 && carry < kMoneyCarryDenom
		&& "interest_divmod: carry fora de [0, D)");
#if defined(_MSC_VER) && !defined(__clang__)
	std::uint64_t high = 0;
	std::uint64_t low = _umul128(
		static_cast<std::uint64_t>(principal_ticks),
		static_cast<std::uint64_t>(rate_nano), &high);
	const std::uint64_t carry_u = static_cast<std::uint64_t>(carry);
	low += carry_u;
	if (low < carry_u) {
		++high;
	}
	std::uint64_t remainder = 0;
	const std::uint64_t quotient = _udiv128(high, low,
		static_cast<std::uint64_t>(kMoneyCarryDenom), &remainder);
	*whole = static_cast<std::int64_t>(quotient);
	*rest = static_cast<std::int64_t>(remainder);
#else
	const unsigned __int128 total =
		static_cast<unsigned __int128>(principal_ticks) *
			static_cast<unsigned __int128>(rate_nano) +
		static_cast<unsigned __int128>(carry);
	*whole = static_cast<std::int64_t>(
		total / static_cast<unsigned __int128>(kMoneyCarryDenom));
	*rest = static_cast<std::int64_t>(
		total % static_cast<unsigned __int128>(kMoneyCarryDenom));
#endif
}

} // namespace detail

struct MoneyCarry {
	// [0, kMoneyCarryDenom): unidades de 1/D tick que ainda nao viraram tick.
	std::int64_t residual = 0;

	// `annual_rate` e' fracao anual (0,004637 = 0,4637% a.a.). Quantiza a taxa
	// a 1e-9 a.a. e devolve o juro do dia em ticks inteiros; o resto fica em
	// `residual`.
	Money accrue(Money principal, double annual_rate);
};

// Merge de dois carries do mesmo credor (doc 3.1): soma por modulo D; a parte
// inteira (<= 1 tick por merge) e' descartada, nunca vira principal.
constexpr std::int64_t merge_carries(std::int64_t a, std::int64_t b) {
	assert(a >= 0 && a < kMoneyCarryDenom);
	assert(b >= 0 && b < kMoneyCarryDenom);
	return (a + b) % kMoneyCarryDenom;
}

inline Money MoneyCarry::accrue(Money principal, double annual_rate) {
	assert(principal.ticks >= 0 && "MoneyCarry: principal negativo");
	assert(annual_rate >= 0.0 && "MoneyCarry: taxa negativa");
	assert(residual >= 0 && residual < kMoneyCarryDenom
		&& "MoneyCarry: carry fora de [0, D)");
	const std::int64_t rate_nano = static_cast<std::int64_t>(
		std::llround(std::max(0.0, annual_rate) * 1e9));
	std::int64_t whole = 0;
	std::int64_t rest = 0;
	detail::interest_divmod(principal.ticks, rate_nano, residual, &whole, &rest);
	residual = rest;
	return Money::from_ticks(whole);
}

// ---------------------------------------------------------------------------
// Formatacao de display (log/status). ASCII, sem agrupamento e com ponto
// decimal: agrupamento e separador por locale/i18n sao da UI (doc 19/408).
// Arredonda meio para longe do zero no numero de casas pedido.
// ---------------------------------------------------------------------------
inline std::string format_units(Money amount, int decimals = 2) {
	static constexpr std::uint64_t kPow10[5] = {1u, 10u, 100u, 1000u, 10000u};
	const int d = decimals < 0 ? 0 : (decimals > 4 ? 4 : decimals);
	const std::uint64_t magnitude = amount.ticks < 0
		? static_cast<std::uint64_t>(-(amount.ticks + 1)) + 1u
		: static_cast<std::uint64_t>(amount.ticks);
	std::uint64_t unit = magnitude / static_cast<std::uint64_t>(kMoneyScale);
	const std::uint64_t rem = magnitude % static_cast<std::uint64_t>(kMoneyScale);
	const std::uint64_t scale10 = kPow10[d];
	std::uint64_t frac = (rem * scale10 + static_cast<std::uint64_t>(kMoneyScale) / 2u) /
		static_cast<std::uint64_t>(kMoneyScale);
	if (frac >= scale10) {
		frac -= scale10;
		++unit;
	}

	std::string out;
	if (amount.ticks < 0 && (unit != 0 || frac != 0)) {
		out.push_back('-');
	}
	out += std::to_string(unit);
	if (d > 0) {
		out.push_back('.');
		std::string digits = std::to_string(frac);
		out.append(static_cast<std::size_t>(d) - digits.size(), '0');
		out += digits;
	}
	return out;
}

} // namespace ogs
