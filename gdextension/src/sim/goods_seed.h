#pragma once
// ESCALA §17 (G2) — planejamento PURO do dia 0 da industria de bens.
//
// O dado (`goods_production_2026.json`, G1) entrega o SHARE de valor por
// nacao x categoria; o alvo da cesta (`B_n` do §13.10) entrega o VALOR. O
// planejador converte valor -> tonelada pelo preco do jogo, separa as
// icônicas (top-N com X_c derivado da planta minima) da cauda agregada
// cidade x categoria e fecha a cadeia de insumos transitiva (~10
// intermediarios) para a planta nao nascer sem insumo no dia 1.
//
// Funcao pura: nao toca WorldState, Godot nem dinheiro. O chamador
// (`EconomySim::seed_goods_day0`) executa as linhas com `build_internal`
// (`funding none`) e o vetor de commodities de abertura.
#include "sim/goods_data.h"
#include "world_state.h"

#include <map>
#include <string>
#include <vector>

namespace ogs::goods_seed {

// "Planta minima viavel" e "teto da planta" em t/dia. DECLARADOS no §17.2.2
// (300-1.500 no desenho; o teto duro de memoria e' 3.000). A planta por
// cidade e' limitada tambem por `kMaxPlantCapacityPer100k` (mecanismo G3,
// correcao 2: max_plant_capacity_per_100k).
constexpr double kPlantMinCapacity = 300.0;
constexpr double kPlantMaxCapacity = 1500.0;
constexpr double kPlantHardCap = 3000.0;
constexpr double kMaxPlantCapacityPer100k = 10.0;
constexpr int kIconTarget = 1500;
constexpr int kIconHardCap = 3000;
// Dias de estoque de abertura quando `inventory_cover_days` nao foi carregado.
// O valor do jogo vem de balance.json (§17.3.2); o piso de 1 dia e' o do
// §17.2.5 ("uma t/dia necessaria"), declarado — nunca 0.
constexpr double kInputStockDaysFloor = 1.0;
// §17.6 fixa 10 d como janela do gate ("producao realizada dia 1 > 0; 10 d").
// A abertura cobre a janela inteira para o gate observar a CADEIA operando,
// e nao o estoque acabando no meio da medicao.
constexpr double kDay0GateDays = 10.0;
// §17.12 (leva A, candidata 2): aptidao minima para a RAIZ nascer local.
// Mesmo limiar do fechamento de cadeia ja' existente no `seed_final_chain`
// (definitions_loader: `city.suitability[raw] < 0.30` -> sem cadeia local).
// Nao e' numero calibrado: abaixo dele o proprio jogo ja' trata a lavoura como
// inviavel e a raiz passa a ser declarada IMPORTADA (sem planta inventada).
constexpr double kRootSuitabilityMin = 0.30;

using ProductionCategory = GoodsProductionCategory;
using ProductionData = GoodsProductionData;

// Linha executavel. `kind`:
//   Plant     -> icônica individual (Building);
//   Aggregate -> cauda cidade x categoria (Building com `aggregate_count`);
//   Stock     -> estoque de abertura de um primario (sem Building).
enum class RowKind { Plant, Aggregate, Stock };

struct Row {
	RowKind kind = RowKind::Plant;
	std::string good;
	std::string nation;
	std::string city;
	int product = -1;
	int recipe = -1;
	double capacity = 0.0;   // t/dia
	double jobs = 0.0;
	double count = 0.0;      // firmas representadas (aggregate)
	double stock = 0.0;      // t (Stock)
	bool iconic = false;
	bool luxury = false;
	bool chain = false;      // insumo da fechadura transitiva
	// §17.12 leva A (candidata 2): MATERIA-PRIMA da raiz (produto SEM receita)
	// semeada como lavoura/mina no dia 0, dimensionada pela demanda downstream.
	// `recipe` fica -1 e o apply cria a extracao primaria direto.
	bool root = false;
	double wage = 0.0;   // salario/t da raiz (tabela de primarios)
	double opex = 0.0;   // opex/t da raiz (tabela de primarios)
};

struct CategoryReport {
	std::string id;
	double target_units = 0.0;
	double seed_units = 0.0;
	double value_target = 0.0;
	double value_seed = 0.0;
	double icon_share = 0.0;   // share do dado coberto por icônicas
	double tail_share = 0.0;   // share do dado coberto pela cauda
	double x_required = 1.0;   // X_c derivado da planta minima
	int icons = 0;
	int aggregates = 0;
	double aggregate_count = 0.0;
};

struct Plan {
	bool valid = false;
	std::string error;
	std::vector<Row> rows;  // ordem de dependencia: insumos antes dos pais
	std::vector<CategoryReport> categories;
	double target_value = 0.0;
	double seed_value = 0.0;
	double icons = 0.0;
	double aggregates = 0.0;
	double icon_capacity = 0.0;
	double aggregate_capacity = 0.0;
	double aggregate_count = 0.0;
	double shortfall_land = 0.0;  // t/dia que nao coube na zona IND
	double shortfall_jobs = 0.0;  // postos de planta cortados pelo teto ILO
	// §17.2.4: teto em cadeia I >= MFG >= 16. `cap_16` e' a soma dos postos
	// que as 16 categorias podem ocupar, derivada da share da classe no VA
	// da manufatura (G1) sobre o cap_IND; o emprego ISIC 2 digitos nao esta
	// carregado, entao a fonte e' publicada como proxy declarado.
	double cap_16 = 0.0;              // postos (soma das cidades)
	double shortfall_cap16 = 0.0;     // postos cortados pelo cap_16
	bool cap_16_available = false;    // alguma nacao com dado de classe
	std::string cap_16_source;        // proveniencia publicada
	double icon_capped_share = 0.0;
	// §17.2.5/G3: estoque de abertura dos INSUMOS de cada linha que consome
	// (finais e intermediarios), em dias de consumo da propria capacidade.
	// W = `inventory_cover_days` (§17.3.2 ja usa o parametro como alvo de
	// estoque da industria; balance.json = 3 dias). Sem o parametro, 1 dia.
	double stock_days = 0.0;
	double input_stock_t = 0.0;  // toneladas de insumo abertas (soma das linhas)
	// §17.12 leva A (candidata 2): raiz da cadeia. `root_local_t` e' a demanda
	// downstream coberta por planta local; `root_data_t` e' a coberta pelo dado
	// de safra ja' declarado (crop plan — nada inventado); `root_imported_t` e'
	// a que NAO tem endowment local (raiz importada declarada, movida pela
	// camada mundial). As somas por bem ficam publicadas para a sonda.
	double root_capacity = 0.0;   // t/dia nominais semeadas
	int root_rows = 0;
	double root_local_t = 0.0;
	double root_data_t = 0.0;
	double root_imported_t = 0.0;
	std::map<std::string, double> root_local_by_good;
	std::map<std::string, double> root_data_by_good;
	std::map<std::string, double> root_imported_by_good;
	std::map<std::string, double> shortfall_land_by_city;
};

// `nation_goods_value`: valor B_n (XGS/dia) da cesta de bens nao-servico por
// nacao, calculado pelo chamador (a formula do §13.10 precisa do aluguel e da
// renda ja' semeados). `land_room_jobs`: trabalhadores livres na zona IND por
// cidade (vazio = sem limite de solo). Sem o dado ou sem valor, o plano e'
// invalido/parcial — nunca inventa nacao.
Plan plan(const WorldState& ws, const ProductionData& data,
		const std::map<std::string, double>& nation_goods_value,
		const std::map<std::string, double>& land_room_jobs);

// Nivel de necessidade do bem (basic/life = 0 -> seed 0,90; luxury = 1 ->
// 0,10), §17.2.1. Fora das 16 categorias o chamador usa `seed_fraction`.
int goods_level(const std::string& id);
bool is_luxury(const std::string& id);
// §17: produto e' uma das 16 categorias de bem final do seed (nao um
// insumo da cadeia). Usado pelo G4 para limitar a regra de demanda corrente
// ao varejo — insumo nao vira alvo de producao por demanda de consumo.
bool is_final_goods(const std::string& id);
// §17.14 (C-DERIVED-DEMAND): composicao da BOM usada pela fechadura
// transitiva do seed (`add_need`) e pela demanda derivada da producao — a
// MESMA regra nos dois lugares. `first_recipe` e' a primeira receita declarada
// do produto (-1 = sem receita); `declared_root` e' o `kind=raw` do catalogo
// (fallback: produto sem receita).
int first_recipe(const WorldState& ws, int product);
bool declared_root(const WorldState& ws, int product);

// Dias de estoque de abertura dos insumos (§17.2.5): o coeficiente declarado
// (`max(kDay0GateDays, clamp(inventory_cover_days, kInputStockDaysFloor, 30))`).
// Fonte unica do numero: o plano do seed usa para dimensionar o estoque de
// abertura de QUALQUER consumidor e a agricultura usa o MESMO coeficiente no
// estoque de abertura do fertilizante (nunca o lote inteiro da janela).
double day0_input_stock_days(const WorldState& ws);

}  // namespace ogs::goods_seed
