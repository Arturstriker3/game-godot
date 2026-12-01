#pragma once
// R4a0 - CUSTO VARIAVEL UNITARIO (SimCore::unit_variable_cost e helpers).
//
// A instrumentacao do R4a0 precisa de DUAS leituras do mesmo custo:
//   * LEGADA (`LegacyNominal` + `Market`): exatamente a conta de hoje em
//     `prices.cpp` (media por produto, capacidade NOMINAL, preco de fechamento)
//     e a conta por predio de `production.cpp` (capacidade do predio, receita
//     do proprio predio). E o caminho que o mundo continua usando no R4a0.
//   * OPERADA (`Operated` + `OpenSnapshot`): a regua do piso do R4a (D2): o
//     numerador e o denominador carregam o mesmo `operating`, o preco do
//     insumo e o da ABERTURA do dia e o primario declarado usa a tabela
//     `kPrimaries` (D3).
//
// Nenhuma regra muda no R4a0: as funcoes sao puras/read-only e as flag de
// `rework.prices` so' sao publicadas. `set_prices_rework` apenas guarda as
// flags em `ws_.prices_rework` (defaults OFF compilados). No R4a (flag ON)
// `floor_price_target` e' a UNICA regra que muda: o piso passa a ser o custo
// variavel operado (§2.1), consumido por `prices.cpp` e `production.cpp`.

#include <cmath>

namespace ogs {

// Origem do preco do insumo: fechamento de hoje (legado) ou abertura do dia
// (fecho de ontem, D2).
enum class PriceSource { OpenSnapshot, Market };

// Origem da folha/opex por tonelada: capacidade nominal (legado) ou a regua
// operada do piso (D2/D3).
enum class LaborCostSource { LegacyNominal, Operated };

// D12/N1 - as duas condicoes que congelam o par cidade x produto no
// diagnostico. Existem como funcoes para o teste unitario pinar EXATAMENTE o
// gatilho dos contadores `no_operated_capacity` (capacidade operada ~0, ex.:
// entressafra e mina no piso de estagio) e `no_cost_floor` (var_unit nao
// finito ou <= 0). Nenhuma regra as usa: o R4a0 so' publica.
inline bool has_operated_capacity(double operated_capacity) {
	return operated_capacity >= 1e-9;
}
inline bool has_cost_floor(double var_unit) {
	return var_unit > 0.0 && std::isfinite(var_unit);
}

// R4a (§2.1): alvo da regra de preco com PISO = CUSTO VARIAVEL. O `target`
// ja' inclui o markup e o teto de concorrencia importada (referencia de
// origem sem frete, D11/D13). No ramo CONGELADO (D12) o alvo e' o preco
// anterior (`market.price`), SEM markup; o teto da referencia de origem
// continua valendo e derruba o congelado ate ela.
struct PriceFloorTarget {
	double var_unit = 0.0;
	double operated_capacity = 0.0;
	bool no_operated_capacity = false;
	bool no_cost_floor = false;
	bool frozen = false;
	double target = 0.0;
};

// Decomposicao do custo variavel por produto (cidade x produto). A soma e'
// feita pelo CHAMADOR na ordem que ele sempre usou: `prices.cpp` soma
// labor+input+power e `production.cpp` soma input+labor+power. Manter a ordem
// e' o que garante o resultado bit a bit.
struct UnitCostParts {
	double labor_opex = 0.0;
	double input = 0.0;
	double power = 0.0;
	// Capacidade nominal dos predios do produto na cidade (o `kind_capacity`
	// de `prices.cpp`); NAO entra no custo, serve ao markup/ocupacao.
	double capacity = 0.0;
	// Ha' predio industrial (receita ou insumo) do produto na cidade? E' o
	// `kind_industrial` que liga o termo de energia.
	bool industrial = false;
};

} // namespace ogs
