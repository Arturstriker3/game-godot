#pragma once
// R1b - Tesouro Nacional + ORCAMENTO REGIONAL (flag
// `rework.national_treasury`).
//
// Contrato da fase (decisao do dono, 27/11):
//   * TODA a arrecadacao de impostos que hoje entra no caixa da cidade/prefeitura
//     (IPTU + taxas locais; o imposto de renda do modelo e 100% rebatido) passa a
//     entrar no Tesouro da nacao (`WorldState::nation_treasury`) com a flag ON;
//   * a equalizacao fiscal per capita e o repasse municipal morrem;
//   * o dinheiro NAO e transferido para a regiao. Cada regiao recebe um LIMITE
//     mensal de gasto (`City::regional_budget_limit_month`), proporcional a
//     populacao simulada com piso minimo por regiao (`floor_fraction` do rateio
//     igualitario). A dotacao e dividida entre servicos
//     (`City::government_budget`, restante do mes) e obras
//     (`CityGov::cash`, restante do mes);
//   * toda despesa publica debita o TESOURO na reconciliacao do tick, ate o
//     limite; o que excede o limite nao e executado (adiado deterministicamente)
//     e o que nao foi gasto permanece no Tesouro;
//   * a conservacao fica simples: um saldo (Tesouro) + contadores de
//     limite/gasto por regiao. Nenhuma rubrica cria/destroi dinheiro.
//
// Desligada (default): `start_month`/`reconcile` nao mudam nada e o mundo
// continua bit-identico ao anterior.
#include "world_state.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace ogs {
namespace treasury {

// B4: porta do CONTADOR municipal de servicos (`City::government_budget`).
// A mesma cirurgia "quantiza uma vez" das outras portas: o valor pedido e'
// convertido para ticks UMA vez, limitado ao restante do contador (o caixa
// nunca fica negativo em fracao de tick) e a funcao devolve o EFETIVO - quem
// chama credita esse MESMO valor na contraparte. Com ON o contador e' LIMITE
// do mes (nao caixa): o debito do Tesouro no `reconcile` le a diferenca do
// contador, entao quantizar aqui e' o que faz o fecho cair em ticks exatos
// (sem residuo de arredondamento). Com OFF o contador E' caixa contado pelo
// `money_total`: a quantizacao tambem vale.
//
// Contrato (B4 final): `government_budget` NUNCA fica negativo. Todo debito do
// contador passa por aqui; subsidio/compra paga o que o contador cobre e o resto
// nao e' executado (quem chama ajusta a quantidade/valor ao efetivo).
// Obrigacao integral nao usa esta porta: vai pelo deficit do Tesouro (D-138).
inline Money take_budget_money(City& city, Money want) {
	// D-139 (leva 2): o contador e' `Money`; o limite e' o proprio saldo em
	// ticks (nunca negativo) e o debito move o MESMO valor que o chamador
	// credita. A fracao sub-tick do pedido nao entra (want ja' e' `Money`).
	const Money room = city.government_budget.ticks > 0
		? city.government_budget : Money{};
	if (want.ticks <= 0 || room.ticks <= 0) {
		return Money{};
	}
	const Money ticks = want.ticks > room.ticks ? room : want;
	city.government_budget -= ticks;
	return ticks;
}

inline double take_budget(City& city, double want) {
	const double room = city.government_budget.ticks > 0
		? port_to_double(city.government_budget) : 0.0;
	if (!(want > 0.0) || room <= 0.0) {
		return 0.0;
	}
	// B3: o chamador com campos `Money` usa `take_budget_money` e recebe o
	// EFETIVO no mesmo tipo; esta porta de unidades e' a mesma conta.
	return port_to_double(take_budget_money(city,
		port_to_money(std::min(want, room))));
}

// A flag esta ligada e a configuracao e valida?
bool enabled(const WorldState& ws);

// Credita a receita publica no Tesouro da nacao. O DEBITO ja aconteceu no
// caixa do pagador (familia/firma/servico); esta funcao so move a contraparte.
void collect(WorldState& ws, const std::string& nation, double amount);

// B4 final: porta `Money` da mesma receita. O chamador que ja' tem o valor em
// ticks (o rateio por nacao do `reconcile`) credita este MESMO `Money`, sem
// uma segunda quantizacao entre o debito e a contraparte.
void collect_money(WorldState& ws, const std::string& nation, Money amount);

// Usinas privadas: lucro da campeã estatal entra no Tesouro como DIVIDENDO,
// não como imposto. Mantém a identidade nova
// `collected + dividends == spent + balance` sem poluir a arrecadação.
void credit_dividend(WorldState& ws, const std::string& nation,
	double amount);

// R1c (QA t177): debito DIRETO do saldo do Tesouro para uma alavanca explicita
// (aporte de capital a grupo estatal / criacao de estatal). Devolve o valor
// efetivamente debitado (limitado ao saldo) e o soma em
// `treasury_spent_total`, para a identidade `arrecadado == gasto + saldo`
// continuar valendo. Nao toca nos contadores regionais (que sao limite do mes)
// e nao cria dinheiro: o credito na contraparte e exatamente o devolvido.
double spend(WorldState& ws, const std::string& nation, double amount);

// B6: porta `Money` do mesmo debito. O chamador que JA' tem o valor em ticks
// usa esta funcao e recebe o EFETIVO no mesmo tipo — nenhuma segunda
// quantizacao entre o debito e o credito. (A porta `double` acima quantiza uma
// vez e delega para ca'.)
Money spend_money(WorldState& ws, const std::string& nation, Money amount);

// Saldo do Tesouro de uma nacao / do mundo.
double balance(const WorldState& ws, const std::string& nation);
double total_balance(const WorldState& ws);

// Peso de uma regiao no rateio: max(pop_share, floor_fraction / n_regioes).
// pop_share/finito sao saneados; n_regioes <= 0 devolve 0.
double budget_weight(double pop_share, int city_count, double floor_fraction);

// Abre o mes do orcamento regional: calcula a dotacao de cada regiao a partir
// de `regional_budget_share` do saldo de cada Tesouro (populacao + piso) e
// grava limite/restante de servicos e obras. NAO move dinheiro. Devolve a soma
// das dotacoes.
double start_month(WorldState& ws);

// Leva o caixa publico regional existente para o Tesouro e zera os contadores
// regionais (ao ligar a flag, para nao sobrar saldo estacionado na regiao).
void absorb_public_cash(WorldState& ws);

// Reconcilia o gasto/receita publica do intervalo desde a ultima chamada:
// consome o saldo do Tesouro pelo gasto dos contadores e credita receitas
// publicas. Idempotente quando nada mudou. Devolve o gasto debitado. O gasto
// do intervalo ja' foi EXECUTADO (a contraparte recebeu), entao o debito e'
// integral: se o saldo nao cobre, o Tesouro da nacao fica NEGATIVO (divida do
// Estado) em vez de anular a despesa nao paga (o que criava dinheiro - QA
// private_plants, sonda 10 d). A dotacao do mes seguinte segue nascendo de
// max(0, saldo).
//
// Fecho conservativo (B4 final): o total de cada ponta (gasto, receita) e'
// somado no MUNDO e quantizado para ticks UMA vez; a cota de cada nacao e,
// depois, de cada cidade vem de `split_largest_remainder` (cada tick
// excedente vai para alguem; a soma das partes e' o total exato). Nenhuma
// cidade/nacao re-quantiza a sua fracao: o Tesouro move exatamente o total
// quantizado e o residuo do fecho fica limitado a meio tick por chamada.
double reconcile(WorldState& ws);

// Zera os contadores regionais (ao desligar a flag). O Tesouro fica intacto:
// o dinheiro nao foi da regiao, entao nao ha o que devolver.
void clear_counters(WorldState& ws);

// Dissolve o Tesouro + os contadores virtuais (mundo ON) em dinheiro real,
// devolvendo o total de cada nacao ao orcamento da primeira cidade da nacao.
// Usado so ao DESLIGAR a flag/num save ON carregado sem `regional_cash`: o
// mundo OFF nao pode ficar com dinheiro em `nation_treasury` (senao o save
// OFF perde o saldo). Nao cria nem destroi dinheiro.
void drain_to_regions(WorldState& ws);

} // namespace treasury
} // namespace ogs
