#pragma once
// Tipos POD + enums + constantes do núcleo econômico (S1 do
// docs/economy/core_refactor_plan.md). Sem dependência do engine Godot: só STL.
// S5a: os tipos deixam de ser aninhados em EconomySim e passam a viver no
// namespace `ogs` (STL puro), para o WorldState/SimCore os usarem sem godot_cpp.
// economy_sim.* passa a ser fachada (conversão Godot <-> sim). Nada de godot_cpp.

#include <array>
#include <cstddef>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "urban_types.h"
#include "deposit.h"
#include "money.h"
#include "sim_constants.h"

namespace ogs {

struct WorldState;

// ==== BLOCO DE TIPOS (extraído de economy_sim.h) ====
	enum class TransportMode { Truck, Ship, Plane };

	// Camadas de mercado, resolvidas nesta ordem: a cidade compra primeiro de
	// vizinhas do próprio país, depois do resto do país e por último no exterior.
	enum class MarketScope { Regional, National, International };

	struct ModeSpec {
		TransportMode mode;
		const char* name;
		double speed_kmh;
		double batch_capacity_tons;
		double cost_per_ton_km;
		double turnaround_hours;
		// F4: o frete deixa de ser só distância × tarifa. `fuel_per_ton_km` é o
		// combustível físico consumido (t de fuel por t·km) e
		// `fleet_cost_per_ton_km` é o uso da frota (depreciação/crew/seguro)
		// somado ao preço do frete. Coeficientes de combustível na ordem física
		// (caminhão com retorno vazio, navio a 20 kn, avião cargueiro).
		double fuel_per_ton_km;
		double fleet_cost_per_ton_km;
		// Jornada real: o caminhão roda só ~10 h/dia (motorista/descanso), navio
		// e avião operam 24 h. A velocidade do trecho é `speed_kmh` durante a
		// jornada; o tempo de calendário usa a média `speed * duty / 24`.
		double duty_hours_per_day;
		// Desvio entre a rota real e a distância em linha reta (grande círculo):
		// estrada contorna relevo/fronteira, navio contorna continente/canal.
		// O avião voa praticamente em linha reta.
		double route_factor;
	};

	// Coordenadas no grid do mapa (5000x2500), na projeção equiretangular.
	struct MapPoint {
		double x;
		double y;
	};

	struct Leg {
		TransportMode mode;
		std::string from;
		std::string to;
		MapPoint from_point;
		MapPoint to_point;
		double distance_km;
		double load_tons;
		int trips;
		double transit_hours;
		double cost;
	};

	struct Port {
		std::string id;
		std::string name;
		std::string nation;  // dono (estratégico: sem porto, sem mar)
		MapPoint center;
		std::string landmass;
		// Cidade-sede (`port_of`). NÃO é dono exclusivo: qualquer cidade da
		// nação na mesma massa de terra usa o porto (ver port_design.md).
		std::string host_city;
		// Capacidade e fila (t/dia). `base_capacity_t_per_day` é o nível 1
		// (população da cidade-sede); `capacity_t_per_day` já inclui a expansão.
		// B1/§17.13: `data_capacity` marca que a capacidade veio do arquivo
		// real (`ports_2026.json`, flag `ports_day0`) e `init_port_capacities`
		// não pode sobrescrevê-la pela fórmula de população. Não vai ao save.
		bool data_capacity = false;
		double base_capacity_t_per_day = 0.0;
		double capacity_t_per_day = 0.0;
		double used_today_t = 0.0;  // carga comprometida no dia corrente
		double queue_t = 0.0;       // pico de carga acima da capacidade no dia
		double delay_hours = 0.0;   // atraso acumulado do dia (fila)
		// B8: custo de fila do dia (pago ao frete) em ticks; quantizado UMA
		// vez na porta de `port_charge` e zerado no reset do dia.
		Money demurrage = Money{};
		// Obra de expansão em andamento (API expand_port).
		double pending_capacity_t_per_day = 0.0;
		int pending_days = 0;
	};

	struct TradeOrder {
		std::string from_city;
		std::string to_city;
		std::string from_nation;
		std::string to_nation;
		MarketScope scope = MarketScope::Regional;
		int product = -1;
		double amount = 0.0;
		double transit_hours = 0.0;
		double freight_cost = 0.0;
		// F5: decomposição do preço entregue, por tonelada. `origin_price` está
		// na moeda do vendedor; os demais valores em âncora. `delivered_price`
		// está na moeda do comprador.
		double origin_price = 0.0;
		double origin_price_anchor = 0.0;
		double tariff = 0.0;
		double delivered_price = 0.0;
		double fx_rate = 1.0;          // âncora por unidade da moeda compradora
		double seller_fx_rate = 1.0;   // âncora por unidade da moeda vendedora
		std::string buyer_currency;
		std::string seller_currency;
		std::vector<Leg> legs;
	};

	// ------------------------------------------------------------------
	// Cenário de validação: duas cidades, população agregada (POPs) e trigo
	// consumido diretamente. Vive no mesmo núcleo para validar as regras antes
	// de generalizar o modo europeu; a ordem dos produtos é a de
	// data/definitions/economy/goods.json (não há enum de produtos).
	// ------------------------------------------------------------------
	// Mesma ordem de data/definitions/economy/goods.json. A contagem é variável
	// (set_goods): os 21 primários continuam nas posições 0..20 e os 92
	// bens industriais entram em 21..112. kMaxProducts é só o teto de
	// segurança do vetor.
	static constexpr int kMaxProducts = 160;
	static constexpr int kMaxRecipeInputs = 6;
	// §15: materiais de uma obra (construction_material, steel_structure,
	// electrical_material; fábricas acrescentam industrial_machinery).
	static constexpr int kMaxConstructionMaterials = 4;
	// F3: níveis de necessidade (basic/life/luxury, needs.json).
	static constexpr int kMaxNeedsLevels = 3;
	// R5b: os 5 degraus de Maslow são um eixo PRÓPRIO (P3), não substituem os 3
	// níveis de necessidade. Ordem fixa: 0 comida, 1 moradia reservada, 2
	// serviços básicos, 3 conforto, 4 luxo.
	static constexpr int kMaslowLevels = 5;
	// F7 calibração: níveis de consumo alcançáveis pela renda de um estrato
	// (0 = nenhum, 1 = basic, 2 = life, 3 = luxury). É a fatia da POP por nível
	// publicada no status — por isso tem uma posição a mais que a cesta.
	static constexpr int kIncomeLevels = kMaxNeedsLevels + 1;
	// F7: níveis de educação (básico, intermediário, superior). Não é dado de
	// catálogo: são três faixas de escolaridade da população em idade ativa.
	static constexpr int kEducationLevels = 3;
	// B2: cinco estratos de renda (quintis) por cidade. SEPARADOS da educação:
	// a escolaridade define o acesso a vaga; o quintil define a renda de
	// capital/dispersão salarial, o consumo, a poupança e o patrimônio. Os
	// nomes antigos `stratum_*[kEducationLevels]` continuam existindo como
	// espelho educacional (contrato de status/UI); os campos novos abaixo são
	// indexados por quintil.
	static constexpr int kIncomeStrata = 5;
	// B2: posse de moradia por estrato (própria, alugada, informal). Mesma
	// ordem de housing.h (TENURE_*), para a ligação com o §19.
	static constexpr int kStrataTenureCount = 3;
	// F8: setores de serviço (services.json). O teto é fixo para o estado por
	// cidade caber em arrays planos; os dados declaram 20 e o loader recusa
	// arquivo com contagem diferente (a publicação/UI indexa por posição).
	static constexpr int kMaxServiceSectors = 20;
	// Campos publicados por setor na cidade (ver service_publish_fields em
	// economy_sim.cpp): demanda, oferta, preço, receita, emprego, negócios,
	// demanda não atendida, exportação (unidades), exportação (receita),
	// cobertura privada, custo de insumos e custo de serviços.
	static constexpr int kServiceFields = 12;
	// G — safras por (cidade, produto). O teto cobre as 2 safras declaradas nos
	// dados (1ª e 2ª soja da ARG, kharif/rabi da IND); 4 é folga de segurança.
	static constexpr int kMaxCropSeasons = 4;
	// G — bens da CADEIA alimentar com prazo de prateleira publicado
	// (product_shelf_life.json: 12 produtos). O índice é a POSIÇÃO na lista
	// `ws_.agri_chain` (resolvida no catálogo), não o índice do produto.
	static constexpr int kMaxAgriChain = 12;
	// Limite de negócios por cidade/setor e de aberturas por cidade/dia.
	static constexpr int kServiceMaxPerSector = 4;
	static constexpr int kServiceOpensPerDay = 5;
	// Cesta alimentar (B3/B4) agora data-driven (set_needs), derivada de
	// needs.json (basic/food/substitutes + equivalence.calories). O padrão
	// preserva a cesta validada de 5 culturas até o autoload carregar o dado.
	// A necessidade é medida em toneladas-equivalentes de grão: o fator calórico
	// converte tonelada real em tonelada-equivalente (batata ~1/4 das calorias).
	static constexpr int kMaxFoodProducts = 16;
	static constexpr int kFoodProductIds[5] = {0, 2, 3, 16, 17};
	static constexpr double kCaloricFactor[5] = {1.0, 1.0, 1.0, 0.25, 1.3};

	// Os 8 campos PUBLICADOS no status ficam primeiro e em ordem fixa: o cache
	// de publicação compara o bloco inteiro com um memcmp de 64 bytes (um
	// único teste em vez de 8 comparações de double por produto/cidade).
	// `sold_prev` é interno (muda todo dia) e fica no fim, fora da comparação.
	struct Market {
		double stock = 0.0;
		double price = 1.0;
		double demand = 0.0;   // compras realizadas (consumo, insumos e exportação)
		double supply = 0.0;   // produção ofertada no dia
		double desired = 0.0;  // demanda desejada antes de estoque/orçamento
		double sold = 0.0;     // vendas realizadas no dia
		double shortage = 0.0; // demanda desejada não atendida
		double surplus = 0.0;  // estoque acima do necessário
		double sold_prev = 0.0; // vendas do dia anterior (base da produção) - interno
		// F7 calibração: parte da demanda desejada que NÃO tem renda/renda
		// disponível por trás. É sinal de escassez para a IA (entra em
		// `desired`/`shortage`), mas não pressiona o preço: preço é formado por
		// demanda financiada, não por desejo sem poder de compra.
		double latent = 0.0;
		// D-091 — demanda EFETIVA (fluxo diário, interno, fora do bloco de 8
		// campos publicados): o que os compradores REALMENTE tentam comprar dado
		// caixa/insumos/uso, acumulado na fonte. `desired`/`latent` continuam
		// sendo o sinal da IA (incluindo o bootstrap de plena capacidade da usina
		// ociosa); `effective` é o que pressiona o preço. Documentado em
		// docs/economy/price_formation.md.
		double effective = 0.0;
		// R8.7 iteracao 2 (rework.vehicle_pop_demand): parcela do `sold` que
		// veio do varejo das pops (truck/ship/plane). Interno, fora do bloco
		// publicado e do save OFF; `sold_pop_prev` e' rotacionado junto de
		// `sold_prev` no reset e descontado do teste de bootstrap industrial
		// (production_day.cpp) para o consumo das pops nao desligar a primeira
		// oferta da planta semeada. Persistido SO com a flag ON (save aditivo).
		double sold_pop = 0.0;
		double sold_pop_prev = 0.0;
	};
	static_assert(offsetof(Market, stock) == 0, "Market: stock primeiro");
	static_assert(offsetof(Market, surplus) == 7 * sizeof(double),
		"Market: os 8 campos publicados precisam ser contíguos");

	// ------------------------------------------------------------------
	// G — PLANO DE SAFRA por (cidade, produto). É DADO (calendário FAO/USDA,
	// rendimento FAOSTAT, área colhida) que chega pelo AgricultureService e
	// viaja no bloco `definitions` do snapshot — não é estado do jogo. O
	// ESTADO da safra (o que já foi entregue/plantado no ano) mora no mesmo
	// struct e é serializado no save v24.
	// ------------------------------------------------------------------
	// Janela de uma safra em DIA DO ANO (1..365, calendário civil do jogo, que
	// começa em 2027-01-01). `start > end` = janela que atravessa o ano.
	struct CropSeasonPlan {
		int plant_start_doy = 0;
		int plant_end_doy = 0;
		int harvest_start_doy = 0;
		int harvest_end_doy = 0;
		// Fração do orçamento anual desta safra. Sem dado de participação por
		// safra nos arquivos, o AgricultureService declara 1/n (regra
		// declarada) — nunca um número inventado por país.
		double share = 1.0;
	};
	// Estado persistente de uma safra (save v24).
	struct CropSeasonState {
		// Ano civil (chave da instância) do último PLANTIO cobrado. 0 = nunca.
		int planted_year = 0;
		// Fator de rendimento da safra (1 = fertilizante comprado integral;
		// < 1 = faltou insumo no mercado). Aplicado à entrega da colheita.
		double yield_scale = 1.0;
		// Rendimento CONGELADO no início da instância de colheita: o plantio
		// seguinte (janelas agregadas se sobrepõem) não pode reescrever o
		// orçamento de uma safra que já está sendo entregue.
		double harvest_yield_scale = 1.0;
		// Fertilizante efetivamente comprado no plantio (t do bem
		// `fertilizer`), para auditoria.
		double fertilizer_t = 0.0;
		// Chave (ano civil de início da janela) da instância de colheita em
		// curso e o que já foi entregue nela (t BRUTAS, antes da perda).
		int harvest_year = 0;
		double delivered_t = 0.0;
		// Perda de entrada (pós-colheita) do mês, para o status por nação.
		double loss_month_t = 0.0;
		int loss_month_key = 0;
		// D-126 (save v41) — ÁREA plantada nesta estação (fração da área do
		// plano) e a área CONGELADA no início da colheita. A redução de crise
		// vale só para o próximo plantio; a safra em curso mantém a área.
		double planted_area_scale = 1.0;
		double harvest_area_scale = 1.0;
	};
	struct CropPlan {
		std::string city;
		int product = -1;
		int city_index = -1;  // derivado (não serializado)
		double area_ha = 0.0;
		double yield_t_ha = 0.0;
		// Fertilizante nitrogenado aplicado (dado IFA FUBC, kg N/ha).
		double n_kg_ha = 0.0;
		int season_count = 0;
		CropSeasonPlan seasons[kMaxCropSeasons] = {};
		CropSeasonState state[kMaxCropSeasons] = {};
		// Derivado (NÃO serializado): toneladas líquidas entregues hoje por
		// este plano. Serve ao status e ao teste de sazonalidade.
		double delivered_today_t = 0.0;
		// D-126 (save v41) — ÁREA EFETIVA do plano (0..1). A crise reduz a área
		// da fazenda para a PRÓXIMA janela de plantio: o valor entra no plantio
		// e fica congelado na estação (`CropSeasonState::planted_area_scale`).
		// 1.0 = área cheia do dado.
		double area_scale = 1.0;
	};

	// F3: uma categoria de necessidade (needs.json → levels.<nível>.categories).
	// `substitutes` mantém a ordem declarada (do melhor ao último caso) e
	// `equivalence` converte tonelada real em tonelada-equivalente da categoria.
	struct NeedsCategory {
		std::string id;
		double per_capita_day = 0.0;  // per_capita_t_month / 30
		std::vector<int> substitutes;
		std::vector<double> equivalence;
	};

	// F3: um nível (basic/life/luxury) com peso na satisfação agregada.
	struct NeedsLevel {
		std::string id;
		int priority = 1;
		double weight = 0.0;
		std::vector<NeedsCategory> categories;
	};

	struct Recipe {
		std::string id;
		int output = -1;
		double yield = 1.0;
		int input_count = 0;
		int inputs[kMaxRecipeInputs] = {};
		double input_qty[kMaxRecipeInputs] = {};
		int byproduct_count = 0;
		int byproducts[kMaxRecipeInputs] = {};
		double byproduct_qty[kMaxRecipeInputs] = {};
		// Engenharia do processo (data/definitions/economy/recipes.json).
		double capital_per_capacity = 2000.0;
		double jobs_per_ton = 7.5;
		double wage = 2.0;
		double opex_per_ton = 2.5;
		// F7: mistura de escolaridade das vagas da receita (básico,
		// intermediário, superior), soma 1. Lida de `education_mix` no
		// recipes.json quando declarada; senão derivada do `sector` (tabela
		// documentada em set_recipes).
		double education_mix[kEducationLevels] = {0.60, 0.30, 0.10};
		// G1: prazo de obra declarado em recipes.json (`construction_days`).
		// 0/ausente = tabela atual (kConstructionFactoryDays), escalada pelo
		// tamanho pela mesma regra da construção; nunca menos que 1 dia.
		int construction_days = 0;
		// G1: classe da planta (`plant_class` em recipes.json). Metadado de
		// exibição/status — NÃO entra na simulação (sem classe de eficiência
		// nova, D5). Vazio = planta sem classe declarada.
		std::string plant_class;
	};

	struct Building {
		std::string id;
		std::string city;
		// A2: índice de cidade derivado (não serializado). Evita o hash de
		// `city` a cada reconstrução do índice por cidade (todo tick).
		int city_index = -1;
		int kind = 0; // 0=fazenda (único tipo hoje; campo mantido por exibição)
		std::string resource;  // recurso produzido (id de goods.json)
		std::string owner = "private"; // private ou state
		int input_product = -1; // -1 = extração primária (sem insumo)
		int output_product = 0;
		// Receita industrial (-1 = produtor primário com input_product/ratio).
		// A receita completa (até 6 insumos + subprodutos) vive em recipes_.
		int recipe = -1;
		double capacity = 0.0;
		double input_per_output = 0.0;
		double capital_per_capacity = 2000.0;
		double jobs = 0.0;
		// ESCALA §17 (G2): contagem estatistica de firmas representadas
		// quando o predio e' a linha AGREGADA cidade x categoria. 0 = planta
		// individual (icônica/construcao normal). Serializado so' quando > 0.
		double aggregate_count = 0.0;
		double wage = 0.0;
		// B3 (producao): opex e' custo diario em dinheiro -> ticks (1e-4).
		Money opex = Money{};
		double workers = 0.0;
		double utilization = 0.0;
		double last_utilization = 1.0; // operação do dia anterior (custos)
		double output_scale = 1.0; // reduzido por prejuízos persistentes
		// Rampa de operação de planta nova (construída via projeto físico):
		// dias restantes de carência. Enquanto > 0, output_scale cresce
		// linearmente de kRampStart até 1,0 e a falência por prejuízo NÃO
		// conta (empresa nova real). Planta madura/semeada = 0.
		int ramp_days = 0;
		int loss_days = 0;
		bool bankrupt = false; // fechada por insolvência (prejuízo persistente)
		// D-086 (decisão do dono): SEMPRE false — o recurso nunca acaba, então
		// nenhuma mina encerra por depleção. Campo mantido por contrato de
		// save/status (v18 ignora o valor salvo e força false ao carregar).
		bool depleted = false;
		// Planta estratégica semeada no bootstrap industrial (decisão §12.3):
		// não fecha por insolvência enquanto não há demanda final (F3); o
		// governo cobre o prejuízo. Marcada explicitamente para o save/status.
		bool strategic = false;
		// F9: participação do parceiro local em joint venture. `owner` guarda
		// o grupo estrangeiro; `partner_group` o grupo nacional que divide o
		// lucro na fração `local_share`. Fora de JV, local_share = 0.
		double local_share = 0.0;
		std::string partner_group;
		// B5 (save v21): royalty/imposto de concessão - fração da receita da
		// mina/fazenda CONCEDIDA paga ao Estado (governo nacional). 0 fora de
		// concessão. `owner` continua o grupo concessionário (F9, sem duplicar
		// donos); o royalty é o efeito de renda da concessão. Modelo declarado.
		double royalty = 0.0;
		// B3 (producao): livro da planta em ticks (1e-4). A receita/custo/lucro
		// sao acumuladores do dia (nao entram em money_total); os pagos sao o
		// que saiu de fato do caixa. Calculo interno pode seguir `double`; estas
		// folhas so' mudam pela porta port_to_money/port_to_double.
		// Royalty efetivamente pago no dia.
		Money royalty_paid = Money{};
		Money revenue = Money{};
		Money input_value = Money{};
		Money costs = Money{};
		Money profit = Money{};
		// Valores efetivamente pagos no dia (podem ser menores que o contrato
		// quando o caixa da empresa não cobre a folha e o opex).
		Money paid_wages = Money{};
		Money paid_opex = Money{};
		// C1 (save v26) — PASSIVO da firma: salário atrasado do PERÍODO
		// corrente. É a parcela da folha contratada que o caixa da cidade não
		// cobriu (`pay_scale`); a folha reduzida pela D-099 por ILIQUIDEZ da
		// safra NÃO é dívida (não é devida — o contrato é a folha efetiva).
		// O par é o ativo das famílias em `Pop::arrears_receivable` (plantas +
		// serviços) e `Region::arrears_receivable` (rural); some dos dois lados
		// quando a planta fecha. A rolagem/liquidação com juros é a C3.
		Money wage_arrears = Money{};
		// F7: mistura de escolaridade das vagas da construção (soma 1). Fazenda
		// e extração quase só básico; indústria segue a receita/setor.
		double education_mix[kEducationLevels] = {0.90, 0.09, 0.01};
		// D-086 — ESTÁGIO DE MINA (extração primária com jazida rastreada).
		// `stage` é a profundidade de operação (0 = primeiro poço/galeria);
		// `stage_reserve_kt` é o que o estágio corrente ainda pode extrair
		// antes de cair ao piso e `stage_mined_kt` o que ele já extraiu. O
		// estágio NÃO é uma reserva paralela: cada tonelada também debita
		// `Deposit::remaining_kt` (contabilidade — a jazida é a referência de
		// profundidade, não um limite físico; o recurso nunca acaba).
		// `stage_reserve_kt <= 0` = estágio esgotado (produção no piso).
		// Fazenda/indústria mantêm 0/0/0 e produção relativa 1,0.
		int stage = 0;
		double stage_reserve_kt = 0.0;
		double stage_mined_kt = 0.0;
		// D-086b: a mina foi semeada OPERANDO pela produção real e ainda espera
		// a declaração da jazida para abrir a reserva do estágio
		// (`EconomySim::apply_set_deposit`). Não vai ao save: depois do dia 0 a
		// reserva está no próprio `stage_reserve_kt`.
		bool stage_pending = false;
		// -------------------------------------------------------------------
		// D-125 (save v40) — EFICIÊNCIA DE PRODUÇÃO (estilo HOI4).
		// `production_efficiency` multiplica a produção da planta (principal,
		// insumos e subprodutos na mesma proporção); a folha/opex continuam
		// cheios — o operador emprega a equipe enquanto aprende. Cresce com
		// `efficiency_days` (dias de operação desde a construção ou a última
		// troca de produto), por classe: fábrica/refinaria 30% -> 90% em 90 d
		// -> 100% em 180 d; mina 25% -> 100% em 240 d; fazenda 20% -> 100% em
		// 365 d; pecuária 20% -> 100% em 540 d. Parâmetros declarados em
		// `data/definitions/production/efficiency.json` (espelho C++:
		// EfficiencyParams).
		double production_efficiency = 1.0;
		int efficiency_days = 9999;
		// Dias restantes de TRANSIÇÃO sem produção depois de trocar produto ou
		// modo da refinaria (7 refinaria/fábrica, 14 militar, 30 semicondutor;
		// fazenda = próxima janela de plantio). `idle_today` é derivado do dia
		// corrente e NÃO vai ao save.
		int transition_days = 0;
		bool idle_today = false;
		// Equipamento (trator/máquina) 0..1. Sem equipamento o teto de
		// maturação é `cap_without` (85%); com equipamento, 100% e crescimento
		// acelerado. Equipamento sem diesel no mercado da cidade fica parado
		// no dia (não acelera, não consome); a eficiência já conquistada não
		// cai. `equipment_active` é derivado do dia e NÃO vai ao save.
		double equipment = 0.0;
		bool equipment_active = false;
		// Modo da refinaria: 0 padrão (45/29/9), 1 foco diesel (38/36/9),
		// 2 foco querosene (40/28/15). Fora da refinaria fica 0 e é inerte.
		int refinery_mode = 0;
		// -------------------------------------------------------------------
		// D-126 (save v41) — SOBREVIVÊNCIA EM CRISE. `crisis_stage` guarda o
		// degrau já alcançado na ordem declarada (0 nenhum, 1 corte, 2 demissão,
		// 3 crédito, 4 liquidação, 5 hibernação, 6 falência/leilão). Os dias
		// são o cooldown de cada ação; `mothballed` é o prédio hibernado (sem
		// produção/folha, com manutenção mínima) e `mothball_unpaid_days` conta
		// os dias sem pagar essa manutenção até o leilão.
		int crisis_stage = 0;
		int last_layoff_day = -1000000;
		int last_credit_day = -1000000;
		int last_liquidation_day = -1000000;
		bool mothballed = false;
		int mothball_day = -1;
		int mothball_unpaid_days = 0;
		int reopen_signal_days = 0;
		// Custo de reabertura pago no dia (diagnóstico, não persistido).
		// B9: ticks (1e-4) - e' o MESMO `Money` debitado do dono e creditado
		// nos servicos, sem segunda quantizacao.
		Money reopen_paid_today = Money{};
		// D-126: a redução de área da fazenda é única por episódio de crise.
		bool farm_area_reduced = false;
		// ------------------------------------------------------------------
		// FB b2 (rework.investment_endogenous + industry): estado ADITIVO por
		// planta. So' e' escrito/serializado com a sub-chave ON; OFF mantem
		// todos os campos em zero e nenhum caminho novo roda.
		// `margin_ema` e' a EMA de 30 d do livro da planta (profit/revenue);
		// `capital_stock` e' o valor de reposicao depreciado; `shrinking` e'
		// a saida gradual; `idle_days` e' a rota D-083 (ociosidade -> hiberna).
		// ------------------------------------------------------------------
		double margin_ema = 0.0;
		int margin_obs = 0;
		int margin_last_day = 0;
		// B3 (producao): valor de reposicao depreciado em ticks (1e-4). A
		// depreciacao em si continua em `double`; a folha e' a porta.
		Money capital_stock = Money{};
		int consecutive_loss_months = 0;
		bool shrinking = false;
		int idle_days = 0;
		bool hibernated_by_b2 = false;
		// ------------------------------------------------------------------
		// §2.1 manutencao (rework.plant_maintenance / maintenance_efficiency):
		// DIAGNOSTICO/runtime. `maintenance_cost_today` e' o accrual diario do
		// custo de manutencao (nao monetario; o caixa e' debitado no fechamento
		// mensal, como hoje); `maintenance_paid_today` e' o diagnostico da
		// cobranca mensal; `maintenance_unpaid_days` e' a curva DIARIA que
		// alimenta o fator de eficiencia (nao substitui `loss_days`/D-126).
		// `demolished` e' a marca do comando `demolish` (remocao no prologo).
		// Nenhum desses campos vai ao save; OFF deixa todos em zero.
		// ------------------------------------------------------------------
		double maintenance_cost_today = 0.0;
		double maintenance_paid_today = 0.0;
		int maintenance_unpaid_days = 0;
		bool maintenance_delinquent = false;
		double maintenance_factor = 1.0;
		bool demolished = false;
		// ESCALA §17.14 (C-TRADE-COVERAGE): diagnostico do ultimo insumo que a
		// planta nao conseguiu comprar e cuja cobertura mundial de 30 d esta
		// abaixo do limiar declarado (`kInputCoverageUnavailable`). Runtime
		// puro: nao vai ao save e so' e' escrito com `day0_goods` ON.
		int input_unavailable_product = -1;
		int input_unavailable_day = -1;
		double input_unavailable_t = 0.0;
		// ------------------------------------------------------------------
		// T2 da energia por predio (`power_bybuilding` ON; desenho §4.1/§6.2):
		// consumo fisico do dia, realizado e a atribuicao da conta industrial
		// da cidade pelo MWh fisico. Tudo DERIVADO (recalculado no
		// `phase_power`), nao vai ao save; OFF deixa em 0 e nenhum caminho le.
		// ------------------------------------------------------------------
		double power_plan_mwh = 0.0;
		double power_realized_mwh = 0.0;
		double power_energy_cost = 0.0;
		double power_unit_cost = 0.0;
		double power_cost_share = 0.0;
		double power_cost_share_raw = 0.0;
	};

	// ------------------------------------------------------------------
	// G2 — ARMAZENAGEM (save v25). 6 tipos operacionais + cofre/paiol só
	// estrutura. O armazém é AGREGADO por (cidade, tipo, dono) — o núcleo não
	// modela prédio a prédio; a obra continua sendo um projeto físico §15.
	//   * silo / tanque / gás / pátio ficam na REGIÃO (pulmão da cidade-polo);
	//   * câmara fria / armazém geral ficam na CIDADE;
	//   * cofre e paiol são só estrutura nesta parte (sem fluxo de estoque).
	// O estoque de MERCADO continua em `City::markets`; `StorageSite::stock` é
	// o estoque GUARDADO do dono (reserva do governo ou estoque privado).
	// ------------------------------------------------------------------
	enum StorageType : int {
		STORAGE_SILO = 0,
		STORAGE_COLD = 1,
		STORAGE_FUEL = 2,
		STORAGE_GAS = 3,
		STORAGE_BULK = 4,
		STORAGE_GENERAL = 5,
		STORAGE_VAULT = 6,
		STORAGE_MAGAZINE = 7,
		kStorageTypeCount = 8,
	};
	enum StorageScope : int {
		STORAGE_GOVERNMENT = 0,
		STORAGE_PRIVATE = 1,
		kStorageScopeCount = 2,
	};

	struct StorageSite {
		std::string city;
		// Índice derivado (não serializado) da cidade em `WorldState::cities`.
		int city_index = -1;
		int type = STORAGE_SILO;
		int scope = STORAGE_GOVERNMENT;
		// Capacidade instalada (t) e estoque guardado por produto (t).
		double capacity_t = 0.0;
		std::vector<double> stock;
		// Parcela de PULMÃO do estoque: toneladas que entraram pela colheita e
		// ainda não escoaram para o mercado da cidade-polo. Subconjunto de
		// `stock`; a liberação gradual consome só ele (compra/liberação da IA
		// mexe no estoque retido, não no pulmão).
		std::vector<double> inflow_stock;
		// Fluxos do dia (derivados, zerados no `phase_reset`).
		double bought_today_t = 0.0;   // compra do mercado para o armazém
		double released_today_t = 0.0; // devolução do armazém ao mercado
		double received_today_t = 0.0; // colheita desviada para o silo da região
		double loss_today_t = 0.0;     // perecibilidade + perda de armazenagem
		// B7: custo de armazenagem e acesso da estrada pagos no dia. Sao
		// dinheiro (nao quantidade): o valor e' quantizado UMA vez na porta de
		// pagamento e o MESMO `Money` vai ao recebedor. Diagnostico do dia —
		// nao vao ao save nem entram em `money_total`.
		Money maintenance_paid_today = Money{};
		Money access_paid_today = Money{}; // custo de acesso região→cidade
	};

	// ------------------------------------------------------------------
	// §15 (construction as physical project, 2026-11-16). Toda construção ou
	// expansão vira um PROJETO que avança por dia: materiais entregues pelo
	// mercado, mão de obra/capacidade do setor de construção, prazo e dono
	// (state/private/grupo F9). O pagamento sai do dono conforme avança; sem
	// material ele PARA (não falha). Ao concluir, o prédio entra em operação
	// (ou a expansão soma capacidade). Ver sim/construction.{h,cpp}.
	// ------------------------------------------------------------------
	// Kind da obra na fila única da cidade (§15 unificado): prédio econômico,
	// moradia (§19 W3) ou infraestrutura urbana (§19 W1). Capacidade de
	// construção, materiais (mercado), terra (prefeitura) e dono são os MESMOS
	// para todos; a conclusão despacha pelo kind.
	enum ConstructionKind : int {
		CONSTRUCTION_BUILDING = 0,
		CONSTRUCTION_HOUSING = 1,
		CONSTRUCTION_URBAN_INFRA = 2,
		// B5: obra de infraestrutura da REGIÃO/estado (estrada/energia/água).
		// Não cria prédio: ao concluir sobe o nível no Region da cidade.
		CONSTRUCTION_REGION_INFRA = 3,
		// G2: obra de ARMAZÉM agregado (silo/tanque/câmara fria/...). Não cria
		// prédio: ao concluir soma capacidade ao `StorageSite` do dono.
		CONSTRUCTION_STORAGE = 4,
		// PARTE E (D-116): usina nova e linha de conexão à rede. A usina vira
		// `PowerPlant` ao concluir; a linha muda o estado da cidade
		// (isolada/parcial → conectada) com a capacidade `power_mw`.
		CONSTRUCTION_POWER_PLANT = 5,
		CONSTRUCTION_POWER_LINE = 6,
		// E5 (D-117): interconexão nova entre duas redes NACIONAIS. Ao
		// concluir soma capacidade ao `InterconnectState` do par (ou cria a
		// linha, se ainda não existir).
		CONSTRUCTION_INTERCONNECT = 7,
	};

	struct ConstructionProject {
		std::string id;          // id do projeto (== building_id em obra nova)
		std::string city;
		std::string owner;       // "state" | "private" | "national:<g>" | "foreign:<g>@<n>"
		std::string group_id;    // grupo financiador (vazio p/ state/private)
		std::string resource;    // bem produzido (id de goods.json)
		int output_product = -1;
		int recipe = -1;
		int input_product = -1;
		double capacity = 0.0;   // capacidade nova (obra) ou adicionada (expansão)
		double jobs = 0.0;
		double wage = 0.0;
		double opex = 0.0;
		double input_per_output = 0.0;
		double education_mix[kEducationLevels] = {0.90, 0.09, 0.01};
		double local_share = 0.0;
		std::string partner_group;
		bool strategic = false;      // planta estratégica (bootstrap industrial)
		bool expand_existing = false; // true = soma capacidade a building_id
		// FB b2: expansão criada pelo canal industrial. Ao concluir, além da
		// capacidade, soma `jobs`/`opex` na mesma proporção e repõe a rampa de
		// 90 dias (o ativo novo/reformado precisa formar carteira).
		bool industry_expansion = false;
		std::string building_id;     // prédio final (obra) ou alvo (expansão)
		// Economia do projeto: `total_cost` é o orçamento estimado; o dono paga
		// conforme a obra avança (não tudo no início).
		// B3 (producao): as folhas monetarias da obra sao ticks (1e-4).
		Money total_cost = Money{};
		Money labor_cost_total = Money{}; // parcela de mão de obra
		Money paid = Money{};             // total pago pelo dono até agora
		Money labor_paid = Money{};       // mão de obra paga até agora
		// §15 calibração: o capital da obra é INVESTIMENTO, não caixa de giro.
		// O dono reserva o custo total no início (`reserved`, debitado do caixa)
		// e a obra paga material/serviço desse fundo ao avançar — NÃO compete
		// com a folha/opex e não pausa por liquidez temporária (uma mina em
		// cidade importadora pausava por "dono sem dinheiro" e nunca concluía,
		// tirando a renda que paga a importação de comida — SOL/DJI/SAH). O
		// `reserved` entra em `money_total` para a conservação valer.
		Money reserved = Money{};      // fundo de obra ainda não gasto
		// Materiais da receita de obra (construction_material, steel_structure,
		// electrical_material; fábricas também industrial_machinery).
		int material_count = 0;
		int materials[kMaxConstructionMaterials] = {};
		double material_qty[kMaxConstructionMaterials] = {};      // t totais
		double material_delivered[kMaxConstructionMaterials] = {}; // t entregues
		// Cronograma. Sem material/sem dinheiro, `days_elapsed` não avança e o
		// projeto para (pausa declarada em pause_reason).
		int duration_days = 30;
		int days_elapsed = 0;
		bool paused = false;
		std::string pause_reason;
		int created_day = 0;
		// §19 (W1): obra de INFRAESTRUTURA URBANA (não cria prédio). 0 = obra
		// econômica normal; 1 = expandir zona (soma area_km2 e infra_capacity);
		// 2 = adensar zona (sobe max_density em um passo). `urban_zone` é o
		// Zone alvo e `urban_km2` a área adicionada (só expansão).
		int urban_action = 0;
		int urban_zone = 0;
		double urban_km2 = 0.0;
		int kind = CONSTRUCTION_BUILDING;
		// Moradia (kind HOUSING): densidade, padrão, unidades entregues e dono
		// (HOUSING_PROJECT_PRIVATE/SELF/GOVERNMENT, ver housing.h).
		int housing_density = 0;
		int housing_tier = 0;
		int housing_owner = 0;
		double housing_units = 0.0;
		// Parcela do `total_cost` paga à PREFEITURA pelo uso do solo
		// (land_price da zona × área ocupada). Já saiu do caixa do dono na
		// abertura; `reserved` é o resto (material + mão de obra).
		double land_cost = 0.0;
		// D-086: obra de APROFUNDAMENTO de mina. >= 0 = o estágio que a obra
		// abre ao concluir (building_id é a mina alvo; a capacidade é somada e
		// o estágio novo reivindica uma fatia da reserva restante da jazida).
		// -1 = obra normal (prédio novo, expansão, moradia, infra).
		int deepen_stage = -1;
		// B5: tipo de infra da região (0 estrada, 1 energia, 2 água) quando
		// kind == CONSTRUCTION_REGION_INFRA. -1 = não se aplica.
		int infra_type = -1;
		// G2: armazém agregado quando kind == CONSTRUCTION_STORAGE. O dono vem
		// de `owner` ("state" = governo, "private" = firma/cooperativa).
		int storage_type = -1;
		double storage_capacity_t = 0.0;
		// PARTE E (D-116): obra de energia — fonte (PowerFuel), potência em MW
		// da usina nova ou capacidade da linha. -1 = não se aplica.
		int power_fuel = -1;
		double power_mw = 0.0;
		// E5 (D-117): par de nações da interconexão nova (canônico a < b).
		// Vazio = não se aplica.
		std::string power_nation_a;
		std::string power_nation_b;
	};

	// ------------------------------------------------------------------
	// R5a — UMA CÉLULA DE COORTE (8 faixas × 5 estratos). Layout P2 (R5-D2):
	// 64 B, com o gênero como SPLIT (`people` / `female`), não como dimensão.
	// `edu_years = -1.0f` é a sentinela `no_data` (N12). O vetor fica VAZIO
	// quando a flag `rework.people.cohorts` está OFF: a estrutura não é
	// alocada e o save continua v45.
	// ------------------------------------------------------------------
	struct CohortCell {
		double people = 0.0;       //  0 pessoas na célula (Σ sobre gênero)
		double female = 0.0;       //  8 mulheres na célula
		double employed = 0.0;     // 16 emprego PERSISTENTE (R5d)
		double unemployed = 0.0;   // 24 força − emprego, com memória
		double wage_income = 0.0;  // 32 salário do dia (derivado; NÃO no save)
		double savings = 0.0;      // 40 poupança da célula (projeção no R5a)
		float edu_years = -1.0f;   // 48 escolaridade média (atributo; R5e)
		                           //    -1 = no_data (nacao sem Barro-Lee)
		float hires_ema = 0.0f;    // 52 contratações (EMA; R5d)
		float layoffs_ema = 0.0f;  // 56 demissões (EMA; R5d)
		float u_rate_ema = 0.0f;   // 60 desemprego com história (R5d)
	};
	static_assert(sizeof(CohortCell) == 64,
		"R5a: CohortCell deve ter 64 bytes (plano §3.1, variante A)");

	struct Pop {
		double population = 0.0;
		double labor_force = 0.0;
		double employed = 0.0;
		double unemployed = 0.0;
		double dependents = 0.0;
		double wage_income = 0.0;
		double capital_income = 0.0;
		double transfers = 0.0;
		// B2: o lado FAMILIA do consumo e' `Money` (ticks 1e-4). O pagador
		// (familia) e o registro (servico/prefeitura) usam o MESMO `Money`
		// da porta `charge_households`, entao "caixa fecha" vira `== 0`.
		// Calculos internos (cestas, precos, coeficientes) seguem `double`.
		Money taxes = Money{};
		Money service_spend = Money{};
		Money disposable = Money{};
		// Renda externa do dia (serviços urbanos/pesca vendidos ao resto do
		// mundo). Não é salário doméstico: entra no orçamento das famílias e é
		// paga pelo setor externo (foreign_cash), conservando o dinheiro total.
		Money external_income = Money{};
		// B2: aluguel RECEBIDO pelas famílias donas no dia (credita no próximo
		// dia, como o lucro distribuído). Separado do capital para o status por
		// estrato; os dois vão para os quintis donos.
		Money rent_income = Money{};
		Money food_spend = Money{};
		double consumed = 0.0;
		double need = 0.0;
		double satisfaction = 0.0;
		Money savings = Money{};
		// C1 (save v26) — ATIVO financeiro das famílias: salário atrasado a
		// receber (o espelho do passivo das firmas da cidade + região). NÃO é
		// poupança e NÃO entra em `money_total` (é uma obrigação, não dinheiro).
		// O rateio por quintil é DERIVADO na leitura (participação da folha do
		// dia anterior), não é um segundo número persistido.
		Money arrears_receivable = Money{};
		// Consumo por categoria/slot da cesta alimentar (data-driven).
		std::vector<double> desired_by_category;
		std::vector<double> consumed_by_category;
		// F3: necessidades em três níveis. `level_*` têm kMaxNeedsLevels
		// posições (t-eq/dia). `needs_satisfaction` é a média ponderada dos
		// níveis com dado; `needs_level` é o maior nível atendido (>= metade da
		// cesta). `pop.satisfaction` continua sendo a satisfação ALIMENTAR
		// (contrato do status/UI legado e do teste de fome).
		std::vector<double> level_want;
		std::vector<double> level_consumed;
		std::vector<double> level_satisfaction;
		std::vector<double> durable_stock;  // por produto (toneladas)
		Money needs_spend = Money{};        // life + luxury no dia
		// R5b — consumo por Maslow (derivado; NÃO é chave do save). Cada
		// `maslow_spend[k]` é o valor COMPROMETIDO no degrau k (a mesma compra
		// que escreve `level_spend`); `maslow_level[k]` é o número de PESSOAS
		// cujo maior degrau plenamente atendido é k. Arrays vazios/zerados com
		// a flag OFF (o status continua sem valor inventado).
		// B2: o valor comprometido por degrau e' dinheiro (ticks 1e-4).
		Money maslow_spend[kMaslowLevels] = {};
		double maslow_level[kMaslowLevels] = {};
		// R6b (rework.services_demand): dinheiro do envelope D1 por degrau
		// Maslow (2 = basicos, 3 = conforto, 4 = luxo). Derivado todo dia em
		// `allocate_maslow`; NAO e' chave do save (a demanda e' reconstruida
		// pelo estado do dia). Array zerado com a flag OFF.
		double maslow_service_money[kMaslowLevels] = {};
		double durable_spend = 0.0;         // compras de duráveis no dia
		double needs_satisfaction = 0.0;
		int needs_level = 0;
		// ------------------------------------------------------------------
		// F7 — população ativa, educação e mercado de trabalho.
		//
		// A POP é dividida em: idade ativa (15–64), força de trabalho (idade
		// ativa × participação, menos quem estuda), empregados/desempregados por
		// nível de educação, e fora da força (crianças, aposentados, estudantes).
		// `education` guarda a escolaridade da população em idade ativa; quem
		// estuda continua contado no nível de ORIGEM até concluir e migrar.
		// `population` continua sendo a unidade de simulação (cidade), e
		// `dependents = population - labor_force` preserva o contrato anterior.
		// ------------------------------------------------------------------
		double working_age = 0.0;      // 15–64 anos
		double retirees = 0.0;         // 65+ (fora da força por idade)
		double students = 0.0;         // em formação (fora da força)
		double recruit_reserve = 0.0;  // 18–49 (só número; exército futuro)
		// ------------------------------------------------------------------
		// B1 — demografia por coortes. `age_band` é a POP em pessoas nas cinco
		// faixas (0-14, 15-24, 25-44, 45-64, 65+), semeada da estrutura etária
		// nacional e movida um mês por vez pela fase de demografia.
		// `demography_ready` falso = cidade sem dado nacional: idade ativa,
		// aposentados e reserva recrutável continuam vindos do perfil
		// paramétrico (comportamento legado). `children` é a coorte 0-14 e entra
		// na POP fora da força (`students`). Os fatores de necessidade são o
		// peso das coortes relativo à composição do dia da semeadura (1,0 no
		// legado), aplicados sobre a necessidade per capita de saúde/educação.
		// ------------------------------------------------------------------
		double age_band[5] = {};
		bool demography_ready = false;
		// R5a: coortes 8×5 (vazio = flag OFF ou pool sem fonte demográfica).
		// Quando `cohorts_ready`, as células são a verdade da IDADE e da
		// população; `age_band[5]`/`stratum_people[5]` são projeções P4.
		std::vector<CohortCell> cohorts;
		bool cohorts_ready = false;
		// R5e: `edu_years` foi semeado neste pool? A semente roda uma vez
		// (dado da nacao) e o marcador impede o load de semear estado que a
		// memoria nao tinha (a licao do R5d). `education_source` publica a
		// origem: "barro_lee" quando o pais esta no D1, "no_data" quando nao
		// esta (edu_years continua -1 e o perfil parametrico legado vale,
		// declarado no status). Vazio = ainda nao semeado / flag OFF.
		bool education_seeded = false;
		std::string education_source;
		// R5d: demissoes EXTRA pendentes por nivel (hibernacao/fechamento de
		// planta), consumidas no proximo `labor_day`; vai ao save no bloco
		// `cohorts` (so' com a flag de emprego). `seasonal_layoffs` e
		// `unemployment_history` sao DERIVADOS do dia (nao vao ao save).
		double pending_layoffs[kEducationLevels] = {};
		double seasonal_layoffs = 0.0;
		double unemployment_history = 0.0;
		// R5d: matrícula do dia (fluxo derivado; não vai ao save). O estoque
		// `studying` sozinho não prova que a escola abriu no dia.
		double study_enrollment = 0.0;
		double children = 0.0;
		double health_need_factor = 1.0;
		double education_need_factor = 1.0;
		double health_weight_ref = 0.0;
		double education_weight_ref = 0.0;
		double education[kEducationLevels] = {};
		double participation[kEducationLevels] = {};
		double labor_force_by_level[kEducationLevels] = {};
		double employed_by_level[kEducationLevels] = {};
		double unemployed_by_level[kEducationLevels] = {};
		double vacancies_by_level[kEducationLevels] = {};
		// Vagas que sobraram SEM candidato após a alocação em cascata (nem
		// sobrequalificados). É a escassez real do nível; o desemprego do mesmo
		// nível é a sobra. juntos, definem o aperto que move o salário.
		double unfilled_by_level[kEducationLevels] = {};
		double wage_by_level[kEducationLevels] = {};
		// B1: a folha PAGA por nivel de escolaridade e' dinheiro (ticks 1e-4).
		// `wage_by_level` continua taxa/dia (`double`): e' preco, nao caixa.
		Money wage_income_by_level[kEducationLevels] = {};
		// `true` depois do primeiro ajuste ancorado no valor adicionado: a
		// âncora inicial de criação do mundo é um palpite, não um salário
		// histórico que precise de inércia.
		bool wage_anchored = false;
		// Em formação para o nível 1 (intermediário) e 2 (superior). A
		// conclusão é gradual (coorte exponencial com duração em dias).
		double studying[kEducationLevels - 1] = {};
		// Nível de consumo alcançável pela RENDA corrente (0 = nenhum,
		// 1 = basic, 2 = life, 3 = luxury). O gasto sequencial da F3 continua
		// sendo o que compra; este nível é o teto que a renda permite.
		int income_level = 0;
		// Gasto do dia por nível de necessidade (para estimar o custo unitário
		// da cesta que a renda consegue pagar amanhã).
		std::vector<double> level_spend;
		// Vagas EFETIVAMENTE preenchidas por nível (inclui o sobrequalificado
		// que ocupa a vaga de baixo). É o peso da folha: o salário-alvo de cada
		// nível é normalizado por ele para que a folha total seja exatamente a
		// parcela do trabalho no valor adicionado.
		double filled_by_slot[kEducationLevels] = {};
		// ------------------------------------------------------------------
		// F7 calibração — RENDA POR ESTRATO. A POP é dividida em estratos de
		// renda alinhados ao nível de educação/ocupação (básico, intermediário,
		// superior). Cada estrato tem a sua própria renda e o seu próprio nível
		// de consumo (basic/life/luxury), então um país tem fatias em níveis
		// diferentes em vez de um único nível para a cidade inteira. O lucro
		// (renda de capital) vai só para os DONOS — o estrato superior —, não
		// é dividido igualmente entre toda a POP.
		// ------------------------------------------------------------------
		double stratum_population[kEducationLevels] = {};
		double stratum_wage_income[kEducationLevels] = {};
		double stratum_external_income[kEducationLevels] = {};
		double stratum_capital_income[kEducationLevels] = {};
		double stratum_disposable[kEducationLevels] = {};
		int stratum_income_level[kEducationLevels] = {};
		// ------------------------------------------------------------------
		// F7 calibração — CLASSES DE CONSUMO ANCORADAS NO GINI.
		//
		// Quando a nação tem Gini declarado (`income_gini > 0`), a repartição
		// da POP em basic/life/luxury NÃO vem da escolaridade: vem de uma
		// distribuição lognormal com média no PIB PPP per capita real
		// (índice × kIncomeAnchorWorldMean cestas básicas) e sigma derivado do
		// Gini. Classe 0 = abaixo da cesta básica; 1 = acima da básica e abaixo
		// do luxo; 2 = acima de kIncomeLuxuryMultiple cestas básicas. Os estratos
		// de escolaridade continuam existindo para o mercado de trabalho; a
		// classe é quem define o teto de consumo (e o que o status publica).
		// Sem Gini (`income_gini == 0`, cidades sintéticas/save antigo), as
		// classes espelham os estratos e o comportamento anterior é preservado.
		// ------------------------------------------------------------------
		double class_population[kEducationLevels] = {};
		int class_income_level[kEducationLevels] = {};
		// Fração da POP por nível de consumo alcançado (índice 0 = nenhum,
		// 1 = basic, 2 = life, 3 = luxury). É o que o status/report publica.
		double income_level_share[kIncomeLevels] = {};
		// ------------------------------------------------------------------
		// B2 — ESTRATOS DE RENDA (QUINTIS) COM PATRIMÔNIO.
		//
		// A POP é repartida em 5 quintis de renda (20% de pessoas cada) numa
		// dimensão INDEPENDENTE da escolaridade. Cada estrato tem composição
		// educacional própria (acesso a vaga), dispersão salarial própria
		// (`wage_factor`), participação no capital (`capital_share`), poupança,
		// dívida (0 até a Parte C), patrimônio e posse de moradia.
		//
		// A repartição INICIAL vem de dado real por nação (quintis de renda do
		// World Bank SI.DST via `strata_baseline.json`); sem o dado, o núcleo
		// deriva a proxy lognormal do Gini declarado. O Gini do dia 365 NÃO é
		// imposto: ele emerge das rendas pagas (salário por escolaridade ×
		// fator de dispersão, capital pelos donos, aluguel recebido).
		// `strata_ready` distingue a cidade semeada do save legado/sintético.
		// ------------------------------------------------------------------
		bool strata_ready = false;
		double strata_income_share[kIncomeStrata] = {};
		double stratum_people[kIncomeStrata] = {};
		// B1: salario, poupanca e divida dos quintis sao dinheiro (ticks
		// 1e-4). Renda/patrimonio/avaliacoes seguem `double` (nao sao caixa).
		Money stratum_wage[kIncomeStrata] = {};
		double stratum_capital[kIncomeStrata] = {};
		double stratum_rent[kIncomeStrata] = {};
		double stratum_transfer[kIncomeStrata] = {};
		double stratum_net_income[kIncomeStrata] = {};
		Money stratum_savings[kIncomeStrata] = {};
		Money stratum_debt[kIncomeStrata] = {};
		// Participações em grupos (avaliação, não dinheiro): semeada como
		// resíduo da riqueza-alvo documentada; sem fluxo até a Parte C5.
		double stratum_equity[kIncomeStrata] = {};
		double stratum_wealth[kIncomeStrata] = {};
		double stratum_saving_rate[kIncomeStrata] = {};
		double stratum_service_spend[kIncomeStrata] = {};
		double stratum_rent_paid[kIncomeStrata] = {};
		double stratum_rent_bill[kIncomeStrata] = {};
		// R7.3 (secao 5.2): parcela hipotecaria devida/paga no dia por
		// quintil (mesma regra diaria do aluguel; derivado, nao vai ao save).
		// O historico de credito (update_credit_history) combina as duas
		// obrigacoes do dia quando existirem.
		double stratum_mortgage_paid[kIncomeStrata] = {};
		double stratum_mortgage_bill[kIncomeStrata] = {};
		// R7.1 (save v49, aditivo): historico de credito do tomador por quintil
		// (double 0..1, 0.5 = "sem historico" neutro). EMA diaria H=90 de dias
		// em dia com o aluguel SO com `rework.housing_rating` ON; OFF mantem o
		// default 0.5 e nenhum fluxo le o campo. Nao e' dinheiro.
		double stratum_credit_history[kIncomeStrata] = {
			0.5, 0.5, 0.5, 0.5, 0.5};
		double stratum_food_spend[kIncomeStrata] = {};
		double stratum_need[kIncomeStrata] = {};
		// ESCALA §13.10/§13.11 (rework.basket_reanchor): publicacao DERIVADA
		// do dia. Nao e' estado de simulação nem vai ao save; so' e' preenchida
		// com a flag ON (OFF mantem zero e nao publica).
		bool basket_reanchor_valid = false;
		double basket_food_share = 0.0;        // t (share_food_hfce)
		double basket_service_share = 0.0;     // sigma (service share_total)
		double basket_budget = 0.0;            // disposivel para bens+servico
		double basket_consumption_target = 0.0; // C = F/t
		double basket_consumption_realized = 0.0;
		double basket_target = 0.0;            // B = aluguel + bens (alvo)
		double basket_realized = 0.0;          // aluguel + bens realizados
		double basket_shortfall = 0.0;         // max(0, alvo - realizado)
		double basket_goods_target = 0.0;      // G = max(0, B - aluguel)
		double basket_goods_feasible = 0.0;    // G sob o orcamento
		double basket_goods_realized = 0.0;
		double basket_shortfall_budget = 0.0;  // alvo - factivel (renda)
		double basket_shortfall_offer = 0.0;   // factivel - realizado (oferta)
		double basket_service_target = 0.0;    // H = sigma*C
		double basket_service_realized = 0.0;
		bool basket_budget_capped = false;
		double stratum_consumed[kIncomeStrata] = {};
		// Dispersão salarial DENTRO do nível de escolaridade (experiência,
		// jornada, informalidade): normalizada para média 1 no dia da
		// semeadura a partir dos quintis de renda observados.
		double stratum_wage_factor[kIncomeStrata] = {};
		// Participação na renda de capital/aluguel (riqueza mais concentrada
		// que a renda; proxy documentada, ver `set_city_strata`).
		double stratum_capital_share[kIncomeStrata] = {};
		double stratum_education_mix[kIncomeStrata][kEducationLevels] = {};
		double stratum_tenure[kIncomeStrata][kStrataTenureCount] = {};
		// Teto de consumo alcançado pelo estrato hoje (0 = nenhum, 1 = basic,
		// 2 = life, 3 = luxury).
		int stratum_level[kIncomeStrata] = {};
		// B2 (correção): a repartição vigente veio de DADO observado
		// (`set_city_strata`) e não da proxy lognormal do Gini. Só a proxy é
		// re-semeada quando o Gini é declarado depois do `initialize_world`.
		// Não entra no save: é derivado (o load mantém a repartição gravada).
		bool strata_from_data = false;
		// Fator de ciclo de vida da taxa de poupança por faixa etária da
		// cidade (B1): crianças 0, jovens/idiosos < meia-idade. Publicado
		// para a validação "meia-idade poupa mais".
		double lifecycle_saving[5] = {};

		// ------------------------------------------------------------------
		// B7 — INFORMALIDADE, MORTALIDADE E INSATISFAÇÃO (save v22).
		// ------------------------------------------------------------------
		// Trabalho informal: fração informal do emprego (agregado) e por
		// quintil; renda informal e folha do dia (informativas). A fração é
		// semeada do dado nacional e formaliza mensalmente (cadência A6).
		double informal_share = 0.0;
		double informal_labor_share[kIncomeStrata] = {};
		// R6d (rework.underemployment): SUBEMPREGO D4. Trabalhador de origem
		// `origin` ocupando vaga `slot < origin` e' subempregado. A matriz 3x3
		// e' o estado persistido (save aditivo so' ON); `by_origin`/`by_slot`
		// e os totais/taxas sao derivados dela. `promoted_today`/`reserved_today`
		// e `displaced_today` sao medicao do dia (nao vao ao save).
		double underemployed_matrix[kEducationLevels][kEducationLevels] = {};
		double underemployed_by_origin[kEducationLevels] = {};
		double underemployed_by_slot[kEducationLevels] = {};
		double underemployed = 0.0;
		double underemployment_rate = 0.0;
		double underemployment_share_labor_force = 0.0;
		double underemployed_rate_by_origin[kEducationLevels] = {};
		double underemployed_income_gap[kEducationLevels] = {};
		double underemployed_avg_slot_wage[kEducationLevels] = {};
		double underemployed_promoted_today[kEducationLevels] = {};
		double underemployed_reserved_today[kEducationLevels] = {};
		double underemployed_displaced_today = 0.0;
		double underemployment_conservation_residual = 0.0;
		double underemployment_identity_residual = 0.0;
		bool underemployment_ready = false;
		int underemployment_last_day = -1;
		// R6c (rework.informality_endogenous): estoque informal POR ESTRATO
		// (pessoas cortadas de `unemployed`), as 4 faixas de duracao do fluxo
		// novo (0-3, 3-6, 6-12, 12+ meses) e o marcador da semeadura/rampa.
		// `informal_share` (R5d) = stock total / desemprego; a leitura B7 e'
		// publicada como `informal_labor_share` = stock / forca do estrato.
		// Bloco ADITIVO no save, so' gravado com a flag ON.
		double informal_stock[kIncomeStrata] = {};
		double informal_duration_bins[kIncomeStrata][4] = {};
		int informal_ramp_months_left = 0;
		int informal_last_month = -1;
		bool informal_endogenous_ready = false;
		// Fluxos do ultimo fechamento mensal (auditoria; vao ao save ON para o
		// round-trip bit-exato nao depender da data do save).
		double informal_converted_month = 0.0;
		double informal_formalized_month = 0.0;
		// Derivado do dia (NAO vai ao save): desemprego do dia anterior, usado
		// para reconciliar hires/separacoes com o estoque na MESMA proporcao.
		double informal_unemployed_prev = 0.0;
		double informal_income[kIncomeStrata] = {};
		double informal_wage_bill = 0.0;
		// Serviços informais (agregado, SEM firma individual).
		double informal_service_workers = 0.0;
		double informal_service_output = 0.0;
		double informal_service_demand = 0.0;
		Money informal_service_revenue = Money{};
		double informal_service_price = 0.0;
		double informal_service_share = 0.0;
		// Mortalidade: base da tabela (esperada) e efetiva do último
		// fechamento; excesso acumulado desde o dia 0 (fome + saúde e só a
		// parcela de comida); meses consecutivos de fome (migração B4);
		// custo da cesta no último fechamento e a variação desde então.
		double deaths_expected = 0.0;
		double deaths_total = 0.0;
		double excess_deaths_total = 0.0;
		double excess_deaths_famine_total = 0.0;
		int famine_months = 0;
		double food_price_ref = 0.0;
		double food_inflation_month = 0.0;
		double health_access_ref = 0.0;
		// Insatisfação (medição 0..1) e componentes publicados.
		double dissatisfaction = 0.0;
		double dissatisfaction_by_stratum[kIncomeStrata] = {};
		double dissatisfaction_unemployment = 0.0;
		double dissatisfaction_rent = 0.0;
		double dissatisfaction_food = 0.0;
		double dissatisfaction_inflation = 0.0;
		double dissatisfaction_informality = 0.0;
		// Derivados (NÃO persistidos): satisfação do dia anterior (insumo da
		// mortalidade mensal, que roda antes da renda recomputar a de hoje) e
		// o fator de crise da renda informal (pay_scale do dia). Semeado o
		// informal a partir do dado nacional (evita re-semear em re-seed).
		double satisfaction_prev = 1.0;
		double informal_crisis_factor = 1.0;
		bool informality_seeded = false;

	};

	// B2/B1: o escalar `Pop::savings` e' o CACHE da soma dos quintis (mesma
	// convencao do save, que grava a soma). Com os quintis em ticks, a soma e'
	// EXATA: nenhuma quantizacao na reconstrucao do caixa.
	inline Money household_savings_sum(const Pop& pop) {
		Money total = Money{};
		for (int s = 0; s < kIncomeStrata; ++s) {
			total += std::max(Money{}, pop.stratum_savings[s]);
		}
		return total;
	}

	// ------------------------------------------------------------------
	// F8 — SERVIÇOS. 20 setores data-driven (services.json). O núcleo guarda
	// definições carregadas uma vez e, por cidade/setor, um mercado de
	// unidades/dia (preço na âncora XGS) + os negócios que ofertam.
	//
	// O dinheiro NÃO nasce em lugar novo: as famílias pagam com
	// `pop.service_spend`, as empresas com `opex_revenue`, o governo com o
	// orçamento e o resto do mundo com `foreign_cash`; a receita dos negócios é
	// uma ALOCAÇÃO do `city.service_cash` que já recebeu esses fluxos. Entrada
	// de negócio financia o capital com o CAIXA DO PRÓPRIO SETOR (service_cash,
	// lucros retidos) — a poupança que paga comida não é tocada — e a saída
	// baixa a equity residual; `money_total` continua conservado.
	// ------------------------------------------------------------------
	struct ServiceSector {
		std::string id;
		std::string name_pt;
		std::string name_en;
		std::string name_es;
		std::string icon;
		double price = 1.0;
		double pop_share[kMaxNeedsLevels] = {};
		double business_share = 0.0;
		double freight_share = 0.0;
		double government_share = 0.0;
		struct Input {
			int product = -1;
			double qty = 0.0;
		};
		std::vector<Input> inputs;
		std::vector<int> service_inputs;
		std::vector<double> service_input_qty;
		double education_mix[kEducationLevels] = {0.70, 0.25, 0.05};
		double jobs_per_unit = 3.0;
		double capital_per_unit = 96.0;
		double min_capacity = 5.0;
		bool exportable = false;
		double export_share = 0.0;
		bool health = false;
		bool education = false;
		std::string source = "estimated:structure";
	};

	// Estado diário de um setor numa cidade. `revenue` é dinheiro do pool de
	// serviços (famílias + B2B + governo + exportação), não unidades.
	struct ServiceMarket {
		double demand = 0.0;       // unidades desejadas e financiadas
		double supply = 0.0;       // unidades ofertadas pelos negócios
		double unmet = 0.0;        // demanda financiada sem oferta
		double price = 1.0;        // âncora XGS por unidade
		double base_price = 1.0;
		// B2: a receita do pool de servicos do dia e' dinheiro (ticks 1e-4).
		Money revenue = Money{};
		double input_cost = 0.0;   // bens comprados no mercado da cidade
		double service_cost = 0.0; // serviços intermediários comprados
		double jobs = 0.0;         // fatia de city.service_jobs
		double businesses = 0.0;
		double exports = 0.0;      // unidades exportadas
		double export_revenue = 0.0;
		double coverage = 0.0;     // saúde/educação privadas: 0..1
		// F8: demanda das famílias por nível de consumo (unidades/dia), o que
		// permite testar/auditar a separação basic/life/luxury.
		double pop_demand[kMaxNeedsLevels] = {};
	};

	struct ServiceBusiness {
		// D-MEM-02: origem do negocio. A cauda generica (0) e' absorvida pelo
		// agregado por cidade x setor quando `service_tail_aggregate` esta ON;
		// so' as individuais (1..3) viram linha. `group_id` vazio = sem grupo.
		static constexpr int kOwnerTail = 0;
		static constexpr int kOwnerIconic = 1;
		static constexpr int kOwnerState = 2;
		static constexpr int kOwnerPlayer = 3;
		int id = 0;
		int sector = -1;
		std::string city;
		int owner_kind = kOwnerTail;
		std::string group_id;
		int owner_stratum = kEducationLevels - 1;
		double capacity = 0.0;
		double jobs = 0.0;
		double workers = 0.0;
		double capital = 0.0;
		double capital_left = 0.0;
		double utilization = 0.0;
		double revenue = 0.0;
		double wages = 0.0;
		double input_cost = 0.0;
		double service_cost = 0.0;
		double profit = 0.0;
		int loss_days = 0;
		bool bankrupt = false;
		int opened_day = 0;
		// Semente estável do nome: o rótulo é gerado no GDScript por cultura do
		// dono (`BusinessNameGenerator`); o núcleo guarda só o número.
		unsigned long long name_seed = 0;
	};

	// D-MEM-01 (ESCALA §12.3): agregado representativo da cauda de servicos
	// por cidade x setor. Substitui as firmas genericas homogeneas; os campos
	// sao as SOMAS das firmas representadas e `count` e' a contagem
	// estatistica publicada. Nao guarda derivados (`capacity_per_firm`,
	// `jobs_per_firm`): sao `soma/count` e sao recomputados.
	struct ServiceAggregate {
		std::string city;
		int sector = -1;
		int count = 0;
		double capacity = 0.0;
		double jobs = 0.0;
		double workers = 0.0;
		double capital = 0.0;
		double capital_left = 0.0;
		double utilization = 0.0;
		double revenue = 0.0;
		double wages = 0.0;
		double input_cost = 0.0;
		double service_cost = 0.0;
		double profit = 0.0;
		int loss_days = 0;
		int opened_day = 0;
		unsigned long long name_seed = 0;
	};

	// FB b1 (rework.investment_endogenous): projeto de capex de servico na
	// fila por cidade. O financiamento e o capital sao decididos uma vez (no
	// fechamento mensal); a capacidade entra em `service_open_funded` depois
	// de `kServiceInvestmentBuildDays`. Nenhum campo e' dinheiro: o caixa ja'
	// foi movido no ato do funding; `capital` e' o ativo criado.
	struct ServiceCapexProject {
		// 0 = aguardando funding; 1 = em obra (financiado).
		static constexpr int kQueued = 0;
		static constexpr int kBuilding = 1;
		// Origem do funding (relatorio; nunca decide sozinha).
		static constexpr int kFundingNone = 0;
		static constexpr int kFundingCash = 1;
		static constexpr int kFundingSavings = 2;
		static constexpr int kFundingCredit = 3;
		static constexpr int kFundingMixed = 4;
		int sector = -1;
		double capacity = 0.0;
		double capital = 0.0;
		int created_day = 0;
		int ready_day = 0;
		double ema_at_decision = 0.0;
		int funding_source = kFundingNone;
		int status = kQueued;
		double from_cash = 0.0;
		double from_savings = 0.0;
		double from_credit = 0.0;
	};

	// Reserva mineral do território da cidade para um produto. D-086 (decisão do
	// dono): é só REFERÊNCIA de profundidade — escala a curva de custo do
	// aprofundamento e a fatia que cada estágio reivindica; a extração NUNCA
	// zera nem bloqueia obra. `remaining_kt` continua sendo debitado
	// (contabilidade, cai a 0 e fica lá) e `extracted_kt` acumula o que já saiu
	// (ultrapassar a referência encarece o aprofundamento). Sem `tracked`, o
	// produto não tem reserva declarada e a extração é ilimitada (comportamento
	// legado, p.ex. ferro sem dados de depósito).
	struct Deposit {
		bool tracked = false;
		double initial_kt = 0.0;   // reserva de REFERÊNCIA (escala de custo)
		double remaining_kt = 0.0; // saldo contábil (pode chegar a 0 e seguir)
		double quality = 1.0;      // 0..1: eficiência da extração
		double depth_m = 0.0;      // profundidade média: encarece o opex
		double extracted_kt = 0.0; // extraído acumulado (além da referência encarece)
	};

	// F4: frota nacional de frete. Os veículos são um estoque físico (1 t do
	// bem `truck`/`cargo_ship`/`cargo_plane` = 1 veículo — a produção da F2
	// entra no estoque) e o combustível é consumido por t·km de cada trecho.
	// `health` (0,5..1,0) reduz a capacidade quando faltam `spare_parts` na
	// manutenção mensal.
	struct Fleet {
		double trucks = 0.0;
		double ships = 0.0;
		double planes = 0.0;
		// Veículos ocupados por cargas em trânsito (liberados na chegada).
		double trucks_busy = 0.0;
		double ships_busy = 0.0;
		double planes_busy = 0.0;
		// Alvo derivado de população/PIB (init_fleets), usado pela
		// reposição mensal do governo.
		double target_trucks = 0.0;
		double target_ships = 0.0;
		double target_planes = 0.0;
		double health[3] = {1.0, 1.0, 1.0};
		// F0: estoques separados por grau. Caminhão/navio queimam diesel;
		// avião queima querosene de aviação (jet_fuel).
		double diesel = 0.0;
		double diesel_target = 0.0;
		double jet_fuel = 0.0;
		double jet_target = 0.0;
		double spare_parts = 0.0;  // t de peças no estoque da nação
		// Totais (soma dos dois graus) mantidos no status/save para a UI e o
		// contrato anterior; os medidores por grau ficam ao lado.
		double fuel_used_today = 0.0;
		double fuel_used_total = 0.0;
		double fuel_bought_total = 0.0;
		double diesel_used_today = 0.0;
		double diesel_used_total = 0.0;
		double jet_used_today = 0.0;
		double jet_used_total = 0.0;
		double diesel_bought_total = 0.0;
		double jet_bought_total = 0.0;
		double parts_used_total = 0.0;
		double vehicles_bought_total = 0.0;
		// R8.5 iteracao 3: contadores de diagnostico (RUNTIME, nao persistidos
		// nem no digest/save) de compras de veiculos domesticas x
		// internacionais (canal B2B mundial). Publicados em `get_fleet` so'
		// com `fleet_replacement_signal` ON (OFF sem chave nova).
		double vehicles_bought_domestic_total = 0.0;
		double vehicles_bought_abroad_total = 0.0;
		// R8.2 etapa 1 (rework.fleet_freight): receita de frete recebida pelos
		// pools donos desta nacao (folhas nominais
		// `fleets[*].freight_total`/`freight_today`, so' com ON).
		Money freight_total = Money{};
		Money freight_today = Money{};
		// R8.3 etapa 1 (rework.fleet_acquisition): compras de veiculos feitas
		// pelos grupos donos dos pools desta nacao (folha nominal
		// `fleets[*].capex_total`, ticks; so' com ON).
		Money capex_total = Money{};
		// Carga (t) que não embarcou no dia por falta de veículo/combustível.
		double queue_today = 0.0;
		double missed_no_fleet = 0.0;
		double missed_no_fuel = 0.0;
		// true = frota inicial derivada de população/PIB (source: derived).
		bool derived = true;
	};

	// R8.1 (rework.fleet_entities, save v51): pool de frota com dono
	// (docs/economy/fleet_r8.md secao 5). Unidade = pool por (dono, modal,
	// classe); `cargo_class` fica "missing" ate o R8.4 (cargo_class.json).
	// Veiculos sao o mesmo estoque fisico (1 t do bem = 1 veiculo); health,
	// busy, combustivel e pecas seguem o mecanismo F4/F0. Dono e um Group
	// existente (`owner_kind` "private"/"state") ou estatal declarado quando
	// a nacao nao tem grupo (I6, `owner_reason`). Nao tem caixa proprio.
	struct FleetEntity {
		std::string id;
		std::string owner_group_id;
		std::string owner_kind;    // "private" | "state"
		std::string owner_reason;  // motivo declarado da atribuicao
		std::string nation;        // nacao-base
		std::string base_city;     // cidade-sede/base
		std::string modal;         // "truck" | "ship" | "plane"
		std::string cargo_class;   // "missing" ate o R8.4
		double vehicles = 0.0;
		double health = 1.0;
		double busy = 0.0;
		double diesel = 0.0;
		double jet_fuel = 0.0;
		double spare_parts = 0.0;
		// R8.2 etapa 1 (rework.fleet_freight): contador por frota (pool) da
		// receita de frete creditada ao dono. Folhas nominais
		// `fleet_entities[*].freight_total`/`freight_today` (so' com ON).
		Money freight_total = Money{};
		Money freight_today = Money{};
		// R8.4 iteracao 2 (rework.fleet_acquisition): veiculos baixados pelo
		// atrito mensal no mes corrente (unidade fisica, nao monetaria; so'
		// serializado com ON). `prev_month_baixas` guarda as baixas do mes
		// anterior (alvo rolling da reserva diaria).
		double month_baixas = 0.0;
		double prev_month_baixas = 0.0;
	};

	// F5: moeda de uma nação. `rate` = valor em âncora (XGS) de 1 unidade
	// local. `balance_ema` é a balança comercial (exportações - importações,
	// em âncora) suavizada em 30 dias; `gross_ema` é o volume (export+import)
	// suavizado, usado para normalizar a pressão cambial. `peg` congela a taxa,
	// `float` (padrão quando o dado não declara regime) aplica o drift dentro
	// da banda [kFxBandLow, kFxBandHigh] × taxa inicial.
	struct Currency {
		std::string code;
		std::vector<std::string> nations;
		double rate = 1.0;
		double base_rate = 1.0;
		bool floating = true;
		bool fallback = false;
		std::string source = "default";
		double balance_ema = 0.0;
		double gross_ema = 0.0;
		// C2a (D-103) — POLÍTICA da moeda (salva no v27, sem mecânica nesta
		// fase; C2b liga emissão/juros/intervenção). Os enums estão em
		// central_bank.h: 0 floating / 1 peg / 2 band;
		// 0 no_data / 1 independent / 2 controlled. `exchange_regime` nasce do
		// `floating` atual (peg é o default do dado, que não traz fonte de
		// regime) e `bank_independence` nasce `no_data` — ausência declarada.
		int exchange_regime = 1;
		int bank_independence = 0;
	};

	// F5: tarifa declarada (buyer, seller, product, ad valorem). O lookup usa
	// uma chave textual buyer|seller|product; a ordem do vetor é determinística
	// para o status.
	struct Tariff {
		std::string buyer;
		std::string seller;
		std::string product;
		double rate = 0.0;
	};

	// R2b (servicing por banco): divida do tomador POR CREDOR. `Group::debt`
	// e `City::firm_debt` continuam como AGREGADOS (compatibilidade e status),
	// mas o servicing itera estes claims - juro/amortizacao/calote creditam e
	// debitam o banco que efetivamente concedeu, nao um credor recalculado.
	// `rate_add` guarda o spread do banco no momento da concessao (oferta -
	// base+spread da politica) para a taxa nao depender do estado de hoje.
	struct BankLoan {
		std::string bank_id;
		// B5a: principal em `Money` (ticks 1e-4). Juro/atraso seguem double e
		// cruzam a porta `port_to_money`/`port_to_double` uma vez por fronteira.
		Money principal = Money{};
		double arrears = 0.0;
		double rate_add = 0.0;
		int default_days = 0;
		// B5b (doc 3.1): juro diario ainda nao cobrado, inteiro no numerador
		// pendente (unidades de 1/D tick, D = 365e9; sempre < 1 tick). Entra
		// no save como INT; `money_total` nao o soma (nao e' dinheiro).
		std::int64_t interest_carry = 0;
	};

	// F9: grupo/empresa com identidade. O nome vem do cliente (cultura de
	// origem); o núcleo guarda só o que precisa para conservar dinheiro e
	// publicar o status. `profit_by_host` acumula o lucro ainda não distribuído
	// por nação anfitriã — é o que permite separar repatriação (IDE) de
	// dividendo doméstico sem varrer as construções a cada pagamento.
	struct Group {
		std::string id;
		std::string name;
		std::string origin_nation;
		std::string sector;
		// D-139 (leva 2): caixa e lucro distribuível do grupo em `Money`
		// (ticks). Leitura para cálculo passa por `port_to_double`; pagamento
		// quantiza UMA vez (`pay_cash`) e a contraparte credita o EFETIVO.
		Money cash = Money{};
		// Lucro acumulado ainda não distribuído. Separado do caixa para que uma
		// capitalização (fund_group) não vire dividendo no dia seguinte.
		Money distributable = Money{};
		double revenue_total = 0.0;
		double profit_total = 0.0;
		double dividends_total = 0.0;
		double taxes_total = 0.0;
		double capex_total = 0.0;
		// R8.2 etapa 1 (rework.fleet_freight): receita de frete recebida como
		// dono de pool de frota. `Money`/ticks; folhas nominais
		// `groups[*].fleet_freight_total`/`fleet_freight_today` (so' ON).
		Money fleet_freight_total = Money{};
		Money fleet_freight_today = Money{};
		// R8.3 etapa 1 (rework.fleet_acquisition): compra de veiculos do pool
		// dono paga do caixa do grupo (folha nominal
		// `groups[*].fleet_capex_total`, ticks; so' com ON).
		Money fleet_capex_total = Money{};
		// R8.4 iteracao 2 (rework.fleet_acquisition): reserva de capex designada
		// dentro de `cash` no fiscal DIARIO (folha nominal
		// `groups[*].fleet_capex_reserve`, ticks; so' com ON). Reter so'
		// marca destinacao; gastar usa `pay_cash_money` (mesma porta da compra).
		Money fleet_capex_reserve = Money{};
		// R8.4 iteracao 2: `profit_total` de referencia do fechamento fiscal
		// do DIA anterior (lucro do dia = `profit_total - base`; a chave de
		// save mantem o nome `fleet_month_profit_base` do v54).
		double fleet_month_profit_base = 0.0;
		bool state_owned = false;
		std::map<std::string, double> profit_by_host;
		// C3 (D-107) - CRÉDITO DE EMPRESA: o grupo passa a ter balanço com
		// dívida. `debt` é o principal em aberto com o banco agregado da nação
		// de origem; `credit_arrears` é o juro vencido e NÃO pago (não é
		// capitalizado em silêncio: fica como conta a pagar do grupo e a
		// receber do banco, como o salário atrasado da C1).
		Money debt = Money{};
		double credit_arrears = 0.0;
		double credit_total = 0.0;   // principal emprestado acumulado
		double credit_repaid = 0.0;  // principal pago acumulado
		int credit_default_days = 0;
		int credit_defaults = 0;
		// D-126 (save v41): prêmio de juro do capital de giro de crise (a taxa
		// do banco + este adicional) e o contador de renegociações (máx. 1 no
		// default declarado). Não muda a dívida por si só.
		double credit_rate_add = 0.0;
		int credit_renegotiations = 0;
		int credit_arrears_days = 0;
		// §12 (R6) - CRÉDITO DE CAPACIDADE: principal tomado para REABRIR uma
		// mina/planta hibernada com demanda não atendida comprovada. Entra pela
		// infraestrutura de crédito existente (`bank::lend` -> `debt`/claims),
		// sem prêmio de crise; a atribuição abaixo só separa, dentro do claim
		// agregado do grupo, quanto é dívida de capacidade.
		//   `credit_reopen_total`       - principal de capacidade concedido.
		//   `credit_reopen_outstanding` - principal de capacidade em aberto.
		//   `credit_reopen_today`/`_day` - concedido NO DIA (earmark: o caixa do
		//     empréstimo não pode ser capturado pela reserva antes da reabertura
		//     nem sair como dividendo no mesmo dia). Serializado como o
		//     `b2b_spend_day`; a janela é do dia.
		double credit_reopen_total = 0.0;
		double credit_reopen_outstanding = 0.0;
		double credit_reopen_today = 0.0;
		int credit_reopen_count = 0;
		int credit_reopen_day = -1;
		// §13 (R6) - CRÉDITO DE SAFRA (perfil de GIRO SAZONAL do mesmo módulo
		// de crédito): principal tomado na janela de plantio e pago pela
		// receita da colheita. Usa o MESMO claim (`debt`/`debt_claims`), o
		// mesmo servicing e o mesmo calote; estes campos só separam a fatia
		// sazonal para atribuição e medição, como o `credit_reopen_*` acima.
		// Dinheiro em `Money` (ticks) — folhas novas no manifesto.
		Money credit_season_total = Money{};
		Money credit_season_outstanding = Money{};
		Money credit_season_today = Money{};
		int credit_season_count = 0;
		int credit_season_day = -1;
		struct CreditRepaySplit {
			double reopen = 0.0;
			Money season = Money{};
		};
		// Atribuição única da amortização entre os perfis do claim agregado:
		// dívida geral primeiro, depois safra, depois capacidade (a capacidade
		// continua servida por último, como no §12.3.4). Com a safra zerada o
		// resultado é idêntico ao `credit_reopen_repay` antigo. Todos os
		// valores saem do MESMO `repaid` (ticks), sem dupla atribuição.
		CreditRepaySplit credit_repay_profiles(Money repaid) {
			CreditRepaySplit out;
			if (repaid.ticks <= 0) {
				return out;
			}
			const std::int64_t debt_ticks = std::max<std::int64_t>(
				0, debt.ticks);
			// `credit_reopen_outstanding` é double no grid de ticks (§12);
			// converte pela porta uma vez e cada perfil só usa inteiros.
			const std::int64_t reopen_ticks = std::max<std::int64_t>(0,
				port_to_money(std::max(0.0, credit_reopen_outstanding)).ticks);
			const std::int64_t season_ticks = std::max<std::int64_t>(0,
				credit_season_outstanding.ticks);
			const std::int64_t other_ticks = std::max<std::int64_t>(0,
				debt_ticks - reopen_ticks - season_ticks);
			std::int64_t left = std::min<std::int64_t>(
				std::max<std::int64_t>(0, repaid.ticks), debt_ticks);
			const std::int64_t pay_other = std::min(left, other_ticks);
			left -= pay_other;
			const std::int64_t pay_season = std::min(left, season_ticks);
			left -= pay_season;
			const std::int64_t pay_reopen = std::min(left, reopen_ticks);
			if (pay_season > 0) {
				credit_season_outstanding = Money::from_ticks(
					season_ticks - pay_season);
				out.season = Money::from_ticks(pay_season);
			}
			if (pay_reopen > 0) {
				credit_reopen_outstanding = std::max(0.0,
					port_to_double(Money::from_ticks(
						reopen_ticks - pay_reopen)));
				out.reopen = port_to_double(
					Money::from_ticks(pay_reopen));
			}
			return out;
		}
		// §13: mesma porta do `credit_reopen_repay` para o perfil de safra.
		Money credit_season_repay(Money repaid) {
			return credit_repay_profiles(repaid).season;
		}
		// §12.3.4: a amortização do claim é do GRUPO; a fatia de capacidade é
		// servida por ÚLTIMO (o giro de curto prazo sai antes). Devolve o que
		// desta amortização foi atribuído ao principal de capacidade. `debt`
		// ainda é o agregado ANTES do débito do chamador.
		double credit_reopen_repay(double repaid) {
			if (!(repaid > 0.0) || credit_reopen_outstanding <= 1e-12) {
				return 0.0;
			}
			const double other = std::max(0.0,
				port_to_double(debt) - credit_reopen_outstanding);
			const double to_capacity = std::max(0.0, repaid - other);
			const double applied = std::min(credit_reopen_outstanding,
				to_capacity);
			credit_reopen_outstanding = std::max(0.0,
				credit_reopen_outstanding - applied);
			return applied;
		}
		// R2a (rework.banks.deposits): deposito de funding do grupo no banco
		// de relacionamento (o mesmo `lender()` da concessao). Nao e caixa:
		// o caixa real correspondente e `Bank::cash`.
		Money bank_deposit = Money{};
		std::string deposit_bank_id;
		// R2b1: deposito liquido - o caixa do grupo pode pagar com o claim do
		// banco de relacionamento no mesmo dia (4.3). `ws_link` e' derivado
		// (nao serializado); nullptr = caminho caixa puro (OFF/legado).
		WorldState* ws_link = nullptr;
		std::vector<BankLoan> debt_claims;
		double liquid_cash() const {
			return std::max(0.0, port_to_double(cash)) + (ws_link == nullptr
				? 0.0 : deposit::liquid_group(*ws_link, *this));
		}
		// Pagamento caixa->deposito (mesma ordem do contrato). Devolve o
		// EFETIVO em unidades; o débito quantiza UMA vez (floor) e o resto
		// sub-tick fica com o pagador. A contraparte credita esse mesmo valor.
		double pay_cash(double value) {
			if (!(value > 0.0)) {
				return 0.0;
			}
			const Money want = port_to_money_floor(value);
			Money from_cash = std::min(want, std::max(Money{}, cash));
			cash -= from_cash;
			Money from_claim = Money{};
			if (from_cash < want && ws_link != nullptr) {
				const double got = deposit::withdraw_group(*ws_link, *this,
					port_to_double(want - from_cash));
				from_claim = port_to_money_floor(got);
				cash -= from_claim;
				if (cash.ticks < 0) {
					cash = Money{};
				}
			}
			return port_to_double(from_cash + from_claim);
		}
		// Porta `Money` do mesmo pagamento: o chamador que JÁ tem o valor em
		// ticks recebe o EFETIVO no mesmo tipo (nenhuma segunda quantização).
		Money pay_cash_money(Money want) {
			if (want.ticks <= 0) {
				return Money{};
			}
			Money from_cash = std::min(want, std::max(Money{}, cash));
			cash -= from_cash;
			Money from_claim = Money{};
			if (from_cash < want && ws_link != nullptr) {
				const double got = deposit::withdraw_group(*ws_link, *this,
					port_to_double(want - from_cash));
				from_claim = port_to_money_floor(got);
				cash -= from_claim;
				if (cash.ticks < 0) {
					cash = Money{};
				}
			}
			return from_cash + from_claim;
		}
		// R6 - RESERVA DE CAPITAL DE GIRO. Media movel simples (ate 30 dias)
		// da DEMANDA B2B diaria atribuida ao grupo (valor pedido ao grupo no
		// lote, antes do cap de caixa, MENOS o estorno D5 do proprio lote) -
		// ver `B2bLotNote` em b2b.cpp. A reserva e' uma trava de SAIDA:
		// dividendos e investimento enxergam `spendable_cash`, que desconta a
		// reserva. Nao e' dinheiro separado - nada e' transferido, creditado
		// ou debitado aqui. O pagador B2B continua vendo `liquid_cash` cheio,
		// que e' o proposito da reserva.
		//
		// Anotar a demanda (e nao o pago) rompe a espiral: um grupo
		// descapitalizado pagava 0, a media ficava ~0, a reserva ~0 e
		// dividendo/investimento drenavam qualquer caixa que entrasse, sem
		// nunca reconstruir capital de giro. Descontar o estorno do MESMO
		// lote e' o outro lado: o ator adianta o valor CHEIO e o D5 devolve
		// o que a liquidacao nao consumiu no mesmo dia. Anotar o bruto inflava
		// a reserva ~77x o gasto real (98,7% estornado) e zerava o
		// `spendable_cash`, fechando portoes de reabertura/investimento.
		//
		// Serializado no save (chaves aditivas do bloco de grupos): o load no
		// meio do dia nao muda a media nem diverge. Save anterior carrega com a
		// janela vazia e reconstroi uma amostra por dia.
		double b2b_spend_today = 0.0;
		double b2b_spend_window[kGroupWorkingCapitalWindowDays] = {};
		double b2b_spend_window_sum = 0.0;
		int b2b_spend_window_pos = 0;
		int b2b_spend_window_count = 0;
		int b2b_spend_day = -1;
		double b2b_spend_average() const {
			return b2b_spend_window_count > 0
				? b2b_spend_window_sum / b2b_spend_window_count : 0.0;
		}
		double working_capital_reserve() const {
			return kGroupWorkingCapitalDays * b2b_spend_average();
		}
		double spendable_cash() const {
			// EXPERIMENTO: reserva efetiva capada a kGroupReserveCashCapFrac do
			// caixa liquido (fonte unica do cap). Sem cap, reserva > caixa zerava
			// `spendable_cash` e fechava os portoes de reabertura/investimento.
			const double liquid = liquid_cash();
			const double reserve = std::min(working_capital_reserve(),
				kGroupReserveCashCapFrac * liquid);
			return std::max(0.0, liquid - reserve);
		}
		// Fecha a amostra do dia anterior UMA vez. Chamadas no mesmo dia sao
		// no-op; a primeira chamada de um dia novo empurra o total do dia que
		// terminou para a janela. A soma e' recomputada na ordem fixa do array,
		// entao o resultado nao depende da ordem de quem chamou.
		void b2b_spend_advance_day(int day) {
			if (b2b_spend_day == day) {
				return;
			}
			if (b2b_spend_day >= 0) {
				b2b_spend_window[b2b_spend_window_pos] =
					std::max(0.0, b2b_spend_today);
				b2b_spend_window_pos = (b2b_spend_window_pos + 1)
					% kGroupWorkingCapitalWindowDays;
				b2b_spend_window_count = std::min(
					b2b_spend_window_count + 1,
					kGroupWorkingCapitalWindowDays);
				b2b_spend_window_sum = 0.0;
				for (int i = 0; i < kGroupWorkingCapitalWindowDays; ++i) {
					b2b_spend_window_sum += b2b_spend_window[i];
				}
			}
			b2b_spend_today = 0.0;
			b2b_spend_day = day;
		}
		void b2b_spend_note(double amount, int day) {
			if (!(amount > 0.0)) {
				return;
			}
			b2b_spend_advance_day(day);
			b2b_spend_today += amount;
		}
	};

	// C4 (D-110) - BANCO COM DONO: a C3 tinha "1 banco agregado por nação";
	// aqui cada nação ganha até TRÊS bancos, identificados por papel: público
	// (dono Estado/Tesouro), privado nacional (dono as famílias da nação) e
	// estrangeiro (dono grupo/nação de outro país; só existe quando o dado
	// declara). Contrato em docs/economy/C4_banks.md.
	//
	// Dinheiro bancário: o empréstimo cria DEPÓSITO (`deposits`, passivo do
	// banco e caixa do tomador), não M0 — `money_total` sobe, `M0` não
	// (M1 = M0 + depósitos). O capital pago pelo dono é claim dele
	// (`capital`), o lucro retido é `equity − capital` e o dividendo mensal
	// converte parte do retido em depósito do dono. Calote e resolução são
	// C6: o patrimônio pode ficar negativo e nada socorre o banco.
	struct Bank {
		std::string id;             // "<NAÇÃO>/<papel>"
		std::string nation;
		std::string currency;
		// 0 = público (Estado), 1 = privado nacional (famílias), 2 = estrangeiro.
		int role = 1;
		std::string name;           // banks.json (fictício/genérico); vazio = no_data
		std::string name_status = "no_data";  // present | no_data
		std::string owner_kind = "national";  // state | national | foreign
		std::string owner_nation;   // país de origem do banco estrangeiro
		double share = 0.0;         // participação inicial declarada (soma 1)
		Money loans = Money{};      // principal a receber (ativo)
		double arrears = 0.0;       // juros vencidos a receber (ativo)
		Money deposits = Money{};   // depósitos à vista (passivo; dinheiro bancário)
		double bc_borrowing = 0.0;  // dívida com o BC (reserva criada; 0 na C4)
		Money cash = Money{};       // caixa do banco (dinheiro do mundo)
		Money capital = Money{};    // capital pago pelo dono (claim do dono)
		double interest_income = 0.0;
		double interest_expense = 0.0;
		double writeoffs = 0.0;     // perda acumulada por calote
		double dividends = 0.0;     // dividendo distribuído acumulado (âncora)
		double remittance = 0.0;    // remessa do estrangeiro ao país de origem (âncora)
		double remittance_origin = 0.0;  // a mesma remessa na moeda de origem (C2c)
		// B7: juro do envelope da safra recebido. Acumulador de vida no
		// manifesto (`banks.banks.*.harvest_interest`, role `accumulator`):
		// nao entra em `money_total`, pode saturar e NUNCA passa por
		// `check_nonneg`. O credito e' o MESMO `Money` debitado do tomador
		// (porta unica; o caixa do banco continua `double` e le uma vez).
		Money harvest_interest = Money{};
		int defaults = 0;
		int loans_count = 0;
		int last_default_day = -1;
		int last_dividend_day = -1;
		// ------------------------------------------------------------------
		// C6 (D-114) - CRISE, CORRIDA E RESOLUCAO. Contrato em
		// docs/economy/C6_bank_crisis.md e parametros em
		// data/definitions/economy/bank_crisis.json (default de jogo).
		//
		// `confidence` e a confianca do depositante (0..1), suavizada por dia:
		// nasce 1,0 e converge para a leitura MEDIDA de solvencia, liquidez,
		// perdas recentes, contagio da mesma nacao e confianca da bolsa (C5).
		// Abaixo de `run_threshold` o banco entra em corrida: uma fracao
		// declarada dos depositos sai por dia e vira papel-moeda (reserva
		// liberada), deposito do banco publico (fuga para qualidade) ou
		// remessa ao exterior (banco estrangeiro). Tudo conserva dinheiro.
		//
		// O banco abaixo do capital minimo corta credito novo; o insolvente
		// (patrimonio < 0) passa pela hierarquia de resolucao: acionistas
		// zerados -> deposito nao segurado cortado -> fundo de seguro ->
		// Tesouro/divida publica -> incorporacao pelo banco publico. Os
		// custos ficam registrados em `BankCrisisEvent` e somam o rombo.
		// ------------------------------------------------------------------
		double confidence = 1.0;
		bool loss_seeded = false;    // 1a perda entra inteira na EMA
		double loss_ema = 0.0;       // perda recente (EMA, valor absoluto)
		// Choque reconhecido HOJE (medicao). Vai ao save v34: sem ele, um load
		// no meio do dia perdia a perda do dia e a continuação divergia.
		double loss_today = 0.0;
		// C6: a confianca mede DETERIORACAO contra a referencia do proprio
		// banco (o estado que o depositante conhecia), nao um nivel absoluto:
		// o banco da C4 nasce com patrimonio fino e sem reserva, e usar o
		// nivel absoluto faria todo o mundo base correr sem nenhum choque.
		bool baseline_seeded = false;
		double open_capital_ratio = 0.0;
		double open_liquidity_ratio = 0.0;
		int run_days = 0;
		int last_run_day = -1;
		double run_withdrawn = 0.0;  // saques acumulados (ancora)
		double run_cash = 0.0;       // parte paga em papel-moeda
		double run_public = 0.0;     // parte migrada ao banco publico
		double lolr_borrowed = 0.0;  // redesconto acumulado (BC)
		double lolr_interest = 0.0;  // juro de penalidade pago
		int lolr_days = 0;
		double insured_payout = 0.0; // seguro de deposito recebido
		double bailin_cut = 0.0;     // deposito NAO segurado cortado
		double treasury_rescue = 0.0;// Tesouro (caixa + divida emitida)
		double capital_flight = 0.0; // remessa da matriz estrangeira (ancora)
		int resolution_day = -1;
		bool resolved = false;
		std::string resolution = "none";  // bailin|insurance|treasury|takeover|liquidation
		// Banco absorvido pelo publico: a linha fica como casca (saldos 0,
		// share 0) para nao recriar o papel e para o tomador continuar mapeado.
		std::string absorbed_into;
		// Indicadores do ULTIMO fechamento (publicados; recomputados por dia).
		double last_capital_ratio = 0.0;
		double last_liquidity_ratio = 0.0;
		double last_npl_ratio = 0.0;
		// ------------------------------------------------------------------
		// R2a (rework.banks) - CAPITAL + DEPOSITOS DE FUNDING.
		//
		// `deposits` continua sendo SO o deposito criado por emprestimo
		// (D_l). `deposits_funding` e o CLAIM do depositante (cidade/grupo),
		// lastreado pelo caixa do banco (D_f); `D_t = deposits +
		// deposits_funding` e a base que a C6 usa. O sweep nunca cria M0:
		// move caixa privado para o banco e cria o claim correspondente.
		// ------------------------------------------------------------------
		Money deposits_funding = Money{};
		// Meta de adequacao da carteira (equity / loans). 0 = default do
		// bloco `banks` (0,10); a rampa de 24 meses fica em `bank::phase`.
		double capital_ratio_target = 0.0;
		// Alvo do modelo (capital_to_loans_target x steady_loans) do PAPEL,
		// publicado e usado pela capitalizacao publica mensal.
		double capital_target = 0.0;
		// Semeado / alvo do modelo e capital / alvo de referencia (dado real).
		double seed_scale = 0.0;
		double reference_scale = 0.0;
		// Gancho da fase politica; 0 no R2.
		Money gov_bonds = Money{};
		// declared | chartered_in_crisis | none | no_data (deserto explicito).
		std::string charter = "declared";
		// Motivo publicado quando a capitalizacao publica do mes foi adiada.
		std::string public_cap_deferred;
		// R2b1 (fix A3): sinal de liquidez da C6 acendido quando um saque
		// deixa `cash < liquidity_floor`. Nao bloqueia o pagamento (o plano
		// 4.3/4.4 manda REGISTRAR); o contador e o dia da ultima violacao vao
		// ao save v44 no ON. `breaches` conta a primeira violacao de cada dia.
		int liquidity_floor_breaches = 0;
		int last_liquidity_floor_breach_day = -1;
		// ------------------------------------------------------------------
		// R7.3 etapa 3 (docs/economy/housing_r7.md secao 5.3; save v50
		// aditivo): REO da retomada hipotecaria. Vetores indexados pelo indice
		// da cidade (alinhados a `ws.cities`); `reo_since_day` guarda o dia
		// mais antigo das unidades retomadas no tier (gatilho de leilao apos
		// kReoHoldingDays). `reo_book_value` e' o valor de livro em `Money`
		// (audit, fora do equity()/money_total).
		// ------------------------------------------------------------------
		std::vector<std::array<double, TIER_COUNT>> reo_units;
		std::vector<std::array<int, TIER_COUNT>> reo_since_day;
		Money reo_book_value = Money{};
	};

	// C6 (D-114) - FUNDO DE SEGURO DE DEPOSITO por nacao. Entra no dinheiro
	// do mundo (o premio sai do caixa do banco e o pagamento volta como caixa
	// do banco resolvido): nenhuma etapa cria ou some com dinheiro.
	struct DepositInsurance {
		Money fund = Money{};
		double premiums = 0.0;
		double payouts = 0.0;
		int last_payout_day = -1;
	};

	// C6 (D-114) - evento de crise (anel de 64; o contador total fica no
	// `WorldState`). Todo custo e registrado por PARTE: o que o acionista
	// perdeu, o que o depositante nao segurado perdeu, o que o fundo pagou, o
	// que o Tesouro pagou e o que a incorporacao custou ao banco publico.
	struct BankCrisisEvent {
		int day = -1;
		std::string bank;      // "<NACAO>/<papel>"
		std::string nation;
		// run | lolr | resolution | insurance | treasury | takeover |
		// liquidation | credit_cut
		std::string kind;
		std::string cause;
		double gap = 0.0;               // rombo reconhecido (patrimonio < 0)
		double cost_shareholders = 0.0;
		double cost_depositors = 0.0;
		double cost_fund = 0.0;
		double cost_treasury = 0.0;
		double cost_takeover = 0.0;
		double capital_flight = 0.0;
		double lolr = 0.0;
		double emission = 0.0;
		// R2c: episodio de resolucao (leilao/cascata) para a futura UI.
		// `buyer` = banco que comprou a carteira; `auction_*` medem o leilao;
		// `charter_*` o custo e o teto do charter publico; `austerity` a
		// reducao dos orcamentos regionais; `desert` a nacao ficou sem banco.
		std::string buyer;
		double auction_book = 0.0;
		double auction_price = 0.0;
		double charter_cost = 0.0;
		double charter_cap = 0.0;
		double austerity = 0.0;
		bool desert = false;
		bool recapitalized = false;
	};

	// C6 (D-114) - REGRAS da crise (0 = default declarado em
	// `sim/bank_crisis.h`, espelho de bank_crisis.json). `enabled` e ESTADO
	// (vai ao save); o resto e regra carregada pelo dado/comando.
	struct BankCrisisPolicy {
		bool enabled = true;
		double capital_min = 0.0;         // 0 = kCapitalMinDefault
		double capital_cut_floor = 0.0;   // 0 = kCapitalCutFloorDefault
		// RESERVADO: nenhuma regra consome o minimo de liquidez hoje (o sinal
		// de confianca usa a referencia do proprio banco, nao um piso). Fica
		// no save/status como parametro declarado, sem prometer efeito.
		double liquidity_min = 0.0;       // reservado (0 = kLiquidityMinDefault)
		double loss_scale = 0.0;          // 0 = kLossScaleDefault
		double loss_ema_days = 0.0;       // 0 = kLossEmaDaysDefault
		double confidence_start = 0.0;    // 0 = kConfidenceStartDefault
		double smoothing = 0.0;           // 0 = kConfidenceSmoothingDefault
		double w_solvency = 0.0;
		double w_liquidity = 0.0;
		double w_losses = 0.0;
		double w_contagion = 0.0;
		double w_market = 0.0;
		double run_threshold = 0.0;       // 0 = kRunThresholdDefault
		double run_share = 0.0;           // 0 = kRunShareDefault
		double flight_to_quality = 0.0;   // 0 = kFlightToQualityDefault
		double lolr_spread = 0.0;         // 0 = kLolrSpreadDefault
		double lolr_haircut = 0.0;        // 0 = kLolrHaircutDefault
		double lolr_max_assets = 0.0;     // 0 = kLolrMaxAssetsDefault
		double insured_share = 0.0;       // 0 = kInsuredShareDefault
		double premium_daily = 0.0;       // 0 = kPremiumDailyDefault
		double fund_target_ratio = 0.0;   // 0 = kFundTargetRatioDefault
		double capital_flight_share = 0.0;// 0 = kCapitalFlightShareDefault
		// Materialidade: patrimonio so e' "insolvente" abaixo desta tolerancia
		// (0 = default declarado). Sem ela, o arredondamento do juro deixava
		// equity = -1e-9 e o banco era "resolvido" por zero.
		double insolvency_tolerance = 0.0;  // 0 = kInsolvencyToleranceDefault
		// Tolerancia RELATIVA aos ativos (1e-6 = 1 parte por milhao): bancos
		// grandes tem ruido de juro maior que bancos pequenos.
		double insolvency_tolerance_ratio = 0.0;
		// Alavancas de resolucao (laboratorio/teste; default de jogo = false no R2c).
		bool treasury_debt_rescue = false; // Tesouro emite divida / BC carrega
		bool takeover_public = true;      // residual vira banco publico
	};

	// C5 (D-112) - BOLSA DE VALORES POR PAÍS: uma praça por nação com os grupos
	// listados. A ação é ativo do detentor e claim do emissor; o preço é de
	// ativo (valorização NÃO cria dinheiro) e só o dividendo move caixa.
	// Contrato em docs/economy/C5_stock_exchange.md.
	struct StockHoldings {
		double households_high = 0.0;         // ações do estrato alto da nação
		std::map<std::string, double> banks;  // banco -> ações
		std::map<std::string, double> groups; // grupo -> ações
		double foreign = 0.0;                 // exterior (banco estrangeiro)
		double total() const;
	};
	struct StockTicker {
		std::string group_id;
		std::string nation;    // nação da bolsa (origem do grupo)
		std::string exchange;  // id da bolsa == nação
		double shares = 0.0;
		double price = 0.0;
		// Patrimônio medido do grupo no último fechamento semanal (base do q de
		// Tobin, gravado para o score da IA não varrer as construções).
		double book_equity = 0.0;
		// Lucro diário esperado (EMA do lucro medido) e o acumulado do grupo no
		// último fechamento de dividendo (base do lucro do período).
		double profit_ema = 0.0;
		double profit_at_last_dividend = 0.0;
		double dividend_last = 0.0;
		double dividend_limited = 0.0;
		int dividend_day = -1;
		int listed_day = 0;
		int delisted_day = -1;
		bool listed = false;
		std::string reason = "listed"; // listed | no_origin | state_owned | ...
		StockHoldings holdings;
	};
	struct StockExchange {
		std::string nation;
		std::string name;                  // fictício/genérico; nunca marca real
		std::string name_status = "game_default";
		std::string currency;
		double confidence = 1.0;           // expectativa adaptativa
		double index_base = 0.0;           // market cap no dia de formação
		int last_price_day = -1;
		// Distribuição acumulada (soma zero: sai do emissor, entra no detentor).
		double dividends_paid = 0.0;
		double remittance = 0.0;           // fatia do exterior (âncora)
		double remittance_origin = 0.0;    // a mesma remessa na moeda de origem
		// Medição do dia (não serializada).
		double production_ema = 0.0;
		bool production_seeded = false;
	};

	// F9: abertura ao capital estrangeiro por (nação, setor).
	struct FdiPolicy {
		std::string nation;
		std::string sector;
		int mode = 0;  // 0 open, 1 restricted, 2 joint_venture, 3 closed
		double min_local = 0.0;
	};

	// F9: incentivo setorial (isenção/subsídio).
	struct SectorIncentive {
		std::string nation;
		std::string sector;
		double tax_holiday = 0.0;
		double subsidy = 0.0;
	};

	// F9: fluxo acumulado de lucro por nação (balança/câmbio futuros).
	struct GroupFlow {
		double repatriated_out = 0.0;  // lucro de estrangeiro que saiu do anfitrião
		double repatriated_in = 0.0;   // lucro recebido pela origem
		double dividends = 0.0;        // dividendos pagos aos donos nacionais
		double taxes = 0.0;            // imposto corporativo recebido
		double subsidy = 0.0;          // incentivo pago ao grupo
	};

	// Necessidade de transporte de um pedido (por trecho): veículos e o
	// combustível do modal (diesel em caminhão/navio; jet_fuel em avião).
	struct TransportDemand {
		double trucks = 0.0;
		double ships = 0.0;
		double planes = 0.0;
		double diesel = 0.0;
		double jet_fuel = 0.0;
		double distance_truck_km = 0.0;
		double distance_ship_km = 0.0;
	};

	// F9 — emprego setorial. Âncoras (renda, agro, indústria, informalidade)
	// ordenadas por renda; interpoladas no log da renda. Ver
	// data/definitions/economy/sector_employment.json (fonte ILO/ILOSTAT).
	struct SectorAnchor {
		double income = 1.0;
		double agriculture = 0.0;
		double industry = 0.0;
		double informal = 0.0;
	};

// ---------------------------------------------------------------------------
// B3 — REGIÃO DA CIDADE (estados inteiros, admin-1 do Natural Earth).
//
// Um bloco por cidade: toda a população fora da aglomeração (o interior) vive
// aqui. Bloco SIMPLIFICADO por decisão do dono: sem mercado de solo/moradia e
// sem prefeitura própria — a simulação urbana completa existe só na cidade. O
// interior reaproveita B1 (5 coortes etárias) e B2 (5 quintis de renda) numa
// dimensão separada da POP urbana. O caixa (`cash`) é dinheiro do mundo e entra
// em `money_total`. Ver docs/plans/b3_state_regions.md e a decisão D-085.
// ---------------------------------------------------------------------------
// Um estado admin-1 anexado à região da cidade (id estável do Natural Earth).
struct RegionState {
	std::string id;
	std::string name;
	double population = 0.0;
	double area_km2 = 0.0;
};

struct Region {
	// `ready` = tem dado de região (state_regions.json ou migração v17).
	// Falso em cenário sintético (AGRIA/PORTUS) e em cidade sem entrada.
	bool ready = false;
	// Nome do estado principal (maior população); vazio sem dado.
	std::string name;
	// População total da região (urbano + interior), a aglomeração (urbana) e o
	// interior. Invariante: population_region = urban_population + region_pop.
	double population_region = 0.0;
	double urban_population = 0.0;
	double region_pop = 0.0;
	// Urbanização nacional (World Bank SP.URB.TOTL.IN.ZS); -1 = sem dado
	// (mix neutro declarado). Alimenta `employment_mix` (fórmula em
	// sim_constants.h, kRegion*).
	double urban_share = -1.0;
	// Mix de emprego do interior: [0] agro/extração (primário), [1] indústria
	// leve, [2] serviços locais — soma 1. Derivado de `urban_share` (modelo).
	double employment_mix[3] = {};
	std::vector<RegionState> states;
	// B1: coortes etárias do interior (mesma ordem de Pop::age_band).
	double age_band[5] = {};
	bool demography_ready = false;
	// R5a: coortes 8×5 do interior (mesmo contrato de Pop).
	std::vector<CohortCell> cohorts;
	bool cohorts_ready = false;
	// R5e: marcador de semente da escolaridade do interior (mesmo contrato
	// de Pop; o interior nao tem education[3]/matriz de nivel, so' anos).
	bool education_seeded = false;
	std::string education_source;
	// B2: quintis do interior (20% de pessoas cada; renda por quintil).
	bool strata_ready = false;
	double strata_income_share[kIncomeStrata] = {};
	double stratum_people[kIncomeStrata] = {};
	// B1: poupanca do quintil do interior e caixa agregado (cache da soma)
	// sao dinheiro (ticks 1e-4); `stratum_net_income`/food/need seguem double.
	Money stratum_savings[kIncomeStrata] = {};
	double stratum_net_income[kIncomeStrata] = {};
	double stratum_food_spend[kIncomeStrata] = {};
	double stratum_need[kIncomeStrata] = {};
	double stratum_consumed[kIncomeStrata] = {};
	// Caixa do interior (dinheiro do mundo) e fluxos do dia (derivados; não
	// precisam ser persistidos — são recalculados a cada dia).
	Money cash = Money{};
	// C1 (save v26) — ATIVO financeiro das famílias do interior: salário
	// rural atrasado a receber (o espelho do passivo `City::rural_wage_arrears`,
	// pago pelo caixa da firma da cidade-polo). Não é dinheiro.
	Money arrears_receivable = Money{};
	double wage_income = 0.0;   // salário do setor primário (semana)
	double income = 0.0;        // renda disponível do dia
	double employment = 0.0;    // empregados no setor primário
	double food_spend = 0.0;    // gasto com comida no dia
	// R5b: degrau 2 (serviços básicos) do interior. O interior não tem o
	// orçamento completo por célula do urbano; este é o pool EFETIVO calculado
	// pela mesma forma elástica (alocador declarado, `maslow_region_service_pool`).
	double maslow_spend[kMaslowLevels] = {};
	double maslow_level[kMaslowLevels] = {};
	double food_need = 0.0;     // necessidade (t-eq de grão)
	double food_consumed = 0.0; // consumido (t-eq de grão)
	double satisfaction = 0.0;  // satisfação alimentar (0..1)
	double taxes = 0.0;         // imposto pago à prefeitura
	// ------------------------------------------------------------------
	// B4 — migração (save v20): acumuladores persistentes + fluxos do último
	// fechamento mensal (derivados). A migração move PESSOAS (coortes e quintis)
	// e a POUPANÇA que as acompanha entre a região e o polo urbano (êxodo) e
	// entre cidades da mesma nação — conservando pessoas e dinheiro. Os
	// acumuladores contam desde o dia 0 do save; o fluxo do mês é sobrescrito no
	// dia da cadência A6 da cidade (como wage_income/income).
	// ------------------------------------------------------------------
	double migration_rural_in_total = 0.0;  // interior → urbano (êxodo) acumulado
	double migration_city_in_total = 0.0;   // outras cidades → esta, acumulado
	double migration_city_out_total = 0.0;  // esta → outras cidades, acumulado
	double migration_month_rural_in = 0.0;  // êxodo do último fechamento
	double migration_month_city_in = 0.0;   // entrada de outras cidades (janela própria)
	double migration_month_city_out = 0.0;  // saída cidade→cidade do último fecho
	double migration_month_net = 0.0;       // rural_in + city_in − city_out (último fecho)
	double migration_month_rate = 0.0;      // net ÷ população regional (fração/mês)
	// ------------------------------------------------------------------
	// B5 (save v21) - INFRAESTRUTURA do estado: níveis 0..kInfraMaxLevel de
	// estrada, energia (luz) e água. Persistidos. Efeitos: custo de acesso
	// (estrada), produtividade do trabalho primário (os três com pesos) e
	// êxodo (B4). Os multiplicadores são DERIVADOS (recalculados a cada
	// uso, não persistidos). Nível inicial sem dado = 0 (ausência explícita).
	// ------------------------------------------------------------------
	int infra_road = 0;
	int infra_power = 0;
	int infra_water = 0;
	// Manutenção do dia (derivada, recalculada todo dia; não persistida).
	double infra_maintenance = 0.0;
	// ------------------------------------------------------------------
	// B7 — INFORMALIDADE, MORTALIDADE E INSATISFAÇÃO (save v22). Mesmos
	// campos do bloco urbano (Pop), com os fluxos do interior.
	// ------------------------------------------------------------------
	double informal_share = 0.0;
	double informal_labor_share[kIncomeStrata] = {};
	double informal_income[kIncomeStrata] = {};
	double informal_wage_bill = 0.0;
	double informal_service_workers = 0.0;
	double informal_service_output = 0.0;
	double informal_service_demand = 0.0;
	Money informal_service_revenue = Money{};
	double informal_service_price = 0.0;
	double informal_service_share = 0.0;
	double deaths_expected = 0.0;
	double deaths_total = 0.0;
	double excess_deaths_total = 0.0;
	double excess_deaths_famine_total = 0.0;
	int famine_months = 0;
	double food_price_ref = 0.0;
	double food_inflation_month = 0.0;
	double health_access_ref = 0.0;
	double dissatisfaction = 0.0;
	double dissatisfaction_by_stratum[kIncomeStrata] = {};
	double dissatisfaction_unemployment = 0.0;
	double dissatisfaction_rent = 0.0;
	double dissatisfaction_food = 0.0;
	double dissatisfaction_inflation = 0.0;
	double dissatisfaction_informality = 0.0;
	// Derivados (NÃO persistidos): satisfação do dia anterior e a marca de
	// informalidade semeada (evita re-semear em re-seed). A região usa a
	// satisfação FRESCA (region_demography_month roda depois do consumo).
	double satisfaction_prev = 1.0;
	double informal_crisis_factor = 1.0;
	bool informality_seeded = false;
	// ------------------------------------------------------------------
	// B6 — PATRIMÔNIO IMOBILIÁRIO DA REGIÃO (save v23), cadência MENSAL (A6):
	// terra produtiva, moradia do interior e ANEL PERIURBANO da cidade-polo.
	// Os valores de ativo NÃO são dinheiro (`money_total` não os inclui): o
	// único fluxo é o aluguel do anel, debitado e creditado DENTRO da região.
	// `property_ready` = os hectares vieram do dado (`land_property.json` + a
	// regra de rateio aplicada no GDScript); falso = região inerte para a B6
	// (save v22 carregado antes de o dado ser reaplicado).
	// `ring_population` é um SUBCONJUNTO de `region_pop` (moradores da
	// periferia da cidade-polo, ainda contados no interior): pessoas nunca são
	// criadas nem somadas duas vezes em `city.population`.
	// ------------------------------------------------------------------
	bool property_ready = false;
	double land_ha = 0.0;                 // hectares agrícolas (dado × rateio)
	double land_gini = 0.0;               // Gini fundiário efetivo (0..1)
	bool land_gini_observed = false;      // veio do dado (não do fallback)
	double land_value_per_ha = 0.0;       // XGS/ha (mercado)
	double land_book_value_per_ha = 0.0;  // base contábil (1ª avaliação)
	double land_income_month = 0.0;       // renda primária do mês (fecho)
	double commodity_index = 1.0;         // preço ÷ preço-base D0 dos primários
	double housing_price = 0.0;           // XGS/unidade (moradia do interior)
	double housing_book_price = 0.0;      // base contábil da moradia
	double housing_rent = 0.0;            // XGS/unidade/mês
	double ring_population = 0.0;         // pessoas no anel (⊆ region_pop)
	double ring_price = 0.0;              // XGS/unidade no anel
	double ring_book_price = 0.0;         // base contábil do anel
	double ring_rent = 0.0;               // XGS/unidade/mês no anel
	double ring_rent_paid_month = 0.0;    // aluguel do anel pago no fecho
	double migration_ring_in_total = 0.0; // excedente assentado no anel (acum.)
	double migration_month_ring_in = 0.0; // idem, último fecho
	double property_tax_rate = 0.0;       // alíquota anual (0 = sem imposto)
	double property_tax_potential = 0.0;  // receita potencial do mês
	// Distribuição por quintil (valor de mercado; NÃO é dinheiro).
	double stratum_land_value[kIncomeStrata] = {};
	double stratum_home_value[kIncomeStrata] = {};
	double stratum_ring_value[kIncomeStrata] = {};
	double stratum_wealth[kIncomeStrata] = {};
};


// B1: mesma convencao do interior (`Region::cash` = soma dos quintis).
inline Money region_savings_sum(const Region& region) {
	Money total = Money{};
	for (int s = 0; s < kIncomeStrata; ++s) {
		total += std::max(Money{}, region.stratum_savings[s]);
	}
	return total;
}

	// ------------------------------------------------------------------
	// PARTE E / D-116 — ENERGIA ELÉTRICA (save v35). Ver sim/power.{h,cpp}
	// e docs/economy/E2E3_power_grid.md.
	//
	// A rede NÃO nasce nacional para todos: cada nação só tem OPERADOR
	// NACIONAL quando o dado público declara acesso à eletricidade suficiente
	// (regra declarada em power_params.json), e o operador só inclui as
	// cidades CONECTADAS. Cidade tem três estados: conectada (compartilha a
	// rede nacional), parcial (troca até `line_mw`) e isolada (só as usinas
	// da própria cidade/arredor, com preço e racionamento próprios).
	//
	// Dinheiro: `WorldState::power_cash` é o caixa agregado do setor elétrico;
	// consumidor paga ao gerador, combustível sai do mercado, O&M/salários e
	// lucro vão ao dono. Tudo soma zero (conservação intocada).
	// ------------------------------------------------------------------
	enum PowerFuel : int {
		POWER_HYDRO = 0,
		POWER_SOLAR = 1,
		POWER_WIND = 2,
		POWER_COAL = 3,
		POWER_GAS = 4,
		POWER_OIL = 5,
		POWER_NUCLEAR = 6,
		POWER_BIOMASS = 7,
		POWER_OTHER = 8,
		kPowerFuelCount = 9,
	};
	// `solar_month` usa 12 posições (janeiro..dezembro).
	constexpr int kPowerMonthCount = 12;

	enum PowerConnection : int {
		POWER_ISOLATED = 0,
		POWER_PARTIAL = 1,
		POWER_CONNECTED = 2,
	};

	struct PowerCityState {
		// Estado da conexão (persistido): isolada/parcial/conectada e a
		// capacidade da linha em MW (parcial = teto de troca; conectada =
		// capacidade da subestação, 0 = sem limite declarado).
		int connection = POWER_ISOLATED;
		double line_mw = 0.0;
		// `has_data` = a cidade tem parque/potencial declarado no dado. Cidade
		// fora do dado não é simulada como falta (ausência explícita), e sim
		// isenta de racionamento — nunca se inventa um blecaute.
		bool has_data = false;
		// Acesso à eletricidade (%) do dado público aplicado à cidade e a perda
		// T&D inicial da nação (%). A perda EFETIVA do dia = base × infra B5,
		// com piso técnico > 0 (kPowerLossFloorPct).
		double access_pct = 100.0;
		double loss_pct = 10.0;
		// Teto (potencial) por fonte em MW — dado do mapa; 0 = sem potencial
		// declarado (nenhuma usina nova daquela fonte).
		double cap_mw[kPowerFuelCount] = {};
		// Fator de capacidade SOLAR por mês (PVOUT mensal do Global Solar
		// Atlas ÷ 24 h). Vazio/0 = usa o fator anual declarado.
		double solar_month[kPowerMonthCount] = {};
		// D-122: vento médio anual a 100 m do sítio (GWA, E6), persistido para
		// a obra NOVA render pelo potencial local. 0 = sem amostra de vento.
		double wind_ms = 0.0;
		// Ancoragem nacional (E2/E3, D-116): demanda-base da cidade em MWh/dia
		// (Ember do ano-base × fração simulada, rateada pelo peso de demanda da
		// cidade), o índice de renda e a perda T&D do ano-base. Base 0 = sem
		// âncora nacional: usa a curva global declarada.
		double demand_base_mwh = 0.0;
		double demand_income0 = 0.0;
		double demand_loss0 = 0.0;
		// Calibração do fator de capacidade por fonte: geração Ember real do
		// ano-base ÷ geração do modelo (parque × CF anual). 1 = fator global
		// declarado; 0 = a fonte não gerou no ano-base (dado).
		double cf_scale[kPowerFuelCount] = {1.0, 1.0, 1.0, 1.0, 1.0,
			1.0, 1.0, 1.0, 1.0};
		// Indicadores do dia/rede (persistidos para o status e a duração do
		// blecaute): demanda/servido em MWh, preço da rede (XGS/MWh), dias
		// seguidos de racionamento e PIB perdido ESTIMADO (VOLL declarado).
		double demand_mwh = 0.0;
		double served_mwh = 0.0;
		double price = 0.0;
		// E7 (D-120): preço de ATACADO médio do período (média móvel do custo
		// ponderado da energia entregue à rede, XGS/MWh), a TARIFA de varejo
		// paga pelo consumidor e o repasse de escassez suavizado embutido nela.
		// `price` continua sendo o spot marginal (preço de escassez quando
		// falta) — forma intacta (D-116/D-119).
		double average_cost = 0.0;
		double tariff = 0.0;
		double scarcity_pass = 0.0;
		int ration_days = 0;
		double lost_gdp = 0.0;
		// ------------------------------------------------------------------
		// T2 da energia por predio (`power_bybuilding` ON; save aditivo):
		// ancora do dia antes da composicao, bloco industrial alocado pelo
		// fisico, fisico planejado da cidade, razao de composicao
		// (s'_c/w_c, clampada), EMA 180 da propria rede (cidade isolada),
		// fator elastico do dia anterior (guarda de degrau) e a reducao do
		// dia. OFF = 0/1 e nada e' escrito.
		// ------------------------------------------------------------------
		double demand_anchor_mwh = 0.0;
		double demand_industry_mwh = 0.0;
		double demand_physical_mwh = 0.0;
		double composition_factor = 1.0;
		double composition_share_ratio = 1.0;
		double reference_cost = 0.0;
		double elastic_factor = 1.0;
		double elastic_reduction_mwh = 0.0;
		// Conta industrial atribuida aos predios da cidade (derivado do dia,
		// NAO persistido). A fonte e' a conta da cidade `City::power_cost_industry`,
		// que e' `Money`; a atribuicao por predio continua em unidades de
		// display (o rateio soma exatamente o valor da conta).
		double power_cost_buildings = 0.0;
		double power_cost_fallback = 0.0;
	};

	// Usinas privadas (flag `rework.private_plants`): livro estreito do dono
	// nominal de energia (`companies.json`). Só caixa/receita/custo/capacidade,
	// sem dívida, acionista ou mercado de capitais no v1. O bloco só é
	// criado/escrito com a flag ligada; OFF não tem empresa no mundo.
	struct EnergyCompany {
		std::string id;
		std::string name;  // catálogo (não vai ao save; resolve pelo id)
		std::string nation;
		// Papel no `companies.json`: national/regional/private (o slot 0..5
		// preserva a ordem determinística regional1..3, private1..2).
		std::string role;
		// `owner_kind` do catálogo: só "state" é a campeã estatal; "national"
		// das demais é capital DOMÉSTICO privado, não estatal.
		std::string kind;
		int slot = 0;
		// B6 (energia): o livro da empresa e' dinheiro do mundo em ticks
		// (1e-4). `cash` entra em `money_total`; receita/custo e o valor do
		// dia sao acumuladores do periodo (nunca passam por check_nonneg).
		Money cash = Money{};
		Money revenue_total = Money{};
		Money cost_total = Money{};
		Money last_day_revenue = Money{};
		Money last_day_cost = Money{};
		int last_invest_day = -1000000;
	};

	// Definição declarada do mix estatal por nação
	// (`state_ownership_2026.json`, pipeline declarado). `basis` descreve a
	// origem: `declared_default` (âncora IEA 2016) ou `source` (com ref).
	struct StateOwnershipDef {
		double state_share_capacity = 0.483;
		std::string basis = "declared_default";
		bool documented_state_power = false;
		bool documented_partial = false;
	};

	struct PowerPlant {
		std::string id;
		int city_index = -1;
		int fuel = POWER_OTHER;
		double mw = 0.0;
		// Dono: vazio = Estado (nação do controlador da cidade); senão id de
		// grupo da F9. `owner_company` (flag private_plants) tem PRECEDÊNCIA:
		// empresa > grupo > estado legado. `owner_nation` é a nação que recebe
		// o resultado estatal.
		std::string owner_group;
		std::string owner_company;
		std::string owner_nation;
		// Economia da usina (XGS): capital de obra, O&M por MWh, empregos e
		// salário por emprego/dia.
		double capex = 0.0;
		double opex_per_mwh = 0.0;
		double jobs = 0.0;
		double wage = 0.0;
		// B1 (power_fuel ON): caixa PROPRIO da usina. A conta de luz paga
		// pela cidade/rede entra aqui e a usina paga combustivel/O&M/salario
		// do proprio caixa; o residuo fica como capital de giro. OFF = 0 e a
		// chave nao vai ao save (caminho anterior byte-identico). Entra em
		// `money_total`/balanco (e' dinheiro do mundo). B6: ticks (1e-4).
		Money cash = Money{};
		int built_day = 0;
		bool initial = false;
		// D-122: CF de SÍTIO da usina NOVA (potencial local com teto/penalidade,
		// ver `power_local_cf`). 0 = usina do ano-base (usa o `cf_scale`
		// calibrado pela Ember). Campo de save (v38).
		double cf_base = 0.0;
		// Geração do dia (derivada do despacho; NÃO persistida).
		double generated_mwh = 0.0;
		// D-126: disponibilidade usada pelo mérito hoje e o custo de caixa do
		// dia (combustível + O&M + salários proporcionais à geração, o mesmo
		// que `phase_power_settle` paga). Derivados do despacho; NÃO
		// persistidos (zerados no início do dia). A crise compara a receita do
		// despacho com `day_cost`, não com a folha cheia de uma usina ociosa.
		double day_avail_mw = 0.0;
		double day_cost = 0.0;
		// D-126 (save v41) — MESMAS REGRAS DAS CONSTRUÇÕES: dias de prejuízo,
		// hibernação, eficiência inicial na reabertura e falência/leilão.
		int loss_days = 0;
		bool mothballed = false;
		int mothball_day = -1;
		int mothball_unpaid_days = 0;
		int crisis_stage = 0;
		int last_layoff_day = -1000000;
		int reopen_signal_days = 0;
		bool bankrupt = false;  // marcada no dia; leilão/remoção no fechamento
		// D-125/D-126: eficiência da usina (1 = madura). Entra no despacho como
		// teto de disponibilidade; hibernar retém 60%, leilão reabre na inicial.
		double production_efficiency = 1.0;
	};

	struct PowerGridState {
		std::string nation;
		bool exists = false;
		double price = 0.0;
		// E7 (D-120): atacado médio, tarifa de varejo, repasse de escassez
		// suavizado e a margem de rede/estado do dia (ledger de conservação).
		double average_cost = 0.0;
		double tariff = 0.0;
		double scarcity_pass = 0.0;
		// B6: margem de rede/estado do dia em ticks (ledger de conservacao;
		// negativa = subsidio do Estado coberto no dia).
		Money retail_margin = Money{};
		// T2 (`power_bybuilding` ON): EMA lenta (180 d) da mesma amostra
		// diaria que alimenta `average_cost`; referencia do sinal elastico da
		// rede. Save aditivo; OFF fica 0 e nada e' escrito.
		double reference_cost = 0.0;
		// R1c (diagnostico do QA t177): parcela do deficit tarifario do dia
		// que o Estado NAO cobriu. Com `firms_own_cash` ON e o deficit
		// integral; com OFF, o excedente ao orcamento da cidade. Derivado,
		// nao entra na liquidacao nem no save (so status/probe).
		double retail_uncovered = 0.0;
		double demand_mwh = 0.0;
		double served_mwh = 0.0;
		int ration_days = 0;
		double lost_gdp = 0.0;
		int connected = 0;
		int partial = 0;
		int isolated = 0;
		// Cooldown da decisão de obra da IA (dia do último projeto aberto).
		int last_build_day = -1000000;
		double generation_by_fuel[kPowerFuelCount] = {};
		// E5 (D-117): comércio do dia com redes vizinhas. O importado já está
		// dentro de `served_mwh`; estes campos são o LEDGER do fluxo (MWh e
		// valor a preço de fronteira em XGS) para o status e o round-trip.
		double import_mwh = 0.0;
		double export_mwh = 0.0;
		// B6: valores em ticks; o MESMO valor e' somado ao importador e ao
		// exportador (soma zero exata).
		Money import_value = Money{};
		Money export_value = Money{};
		int interconnect_count = 0;
		// D-122: energia renovável DISPONÍVEL e não despachada no dia (MWh):
		// sem armazenamento, o excedente é desperdiçado (curtailment).
		double curtailment_mwh = 0.0;
	};

	// E5 (D-117) — INTERCONEXÃO entre duas redes NACIONAIS. O estado guarda o
	// par canônico (a < b), a capacidade da linha em MW e o fluxo do dia. A
	// capacidade do ano-base vem do dado derivado (data/definitions/energy/
	// interconnects.json) escalada como o parque; `built_day`/`initial` marcam
	// a obra nova (§15) contra a linha do ano-base.
	struct InterconnectState {
		std::string a;
		std::string b;
		// Nações do dia: quem importou/exportou de fato (vazio = linha ociosa).
		std::string importer_today;
		std::string exporter_today;
		double capacity_mw = 0.0;
		int built_day = 0;
		bool initial = false;
		// E7 (D-120): CONTRATO de suprimento do ano-base. A direção vem do
		// dado (`importer`), não do déficit do dia; o contrato é entregue antes
		// da demanda marginal do exportador, até a capacidade, e cai
		// proporcionalmente quando o exportador fica curto.
		std::string contract_importer;
		std::string contract_exporter;
		double contract_mw = 0.0;
		double contract_flow_mwh = 0.0;  // entregue ao importador (lado da carga)
		double contract_sent_mwh = 0.0;  // gerado pelo exportador (inclui a perda)
		double contract_price = 0.0;     // custo médio de atacado do exportador
		Money contract_value = Money{};  // B6: valor em ticks
		// Fluxos do dia (persistidos para o status e o round-trip).
		double flow_mwh = 0.0;   // entregue ao importador (lado da carga)
		double sent_mwh = 0.0;   // gerado pelo exportador (inclui a perda)
		double price = 0.0;      // preço de fronteira (XGS/MWh)
		Money value = Money{};   // B6: flow_mwh x price (dinheiro pago)
	};

	struct City {
		std::string id;
		std::string name;
		std::string nation;
		std::string home_nation;  // região natural (território que controla)
		std::string landmass;     // massa de terra contínua (rota terrestre)
		// D-158 (R8.6): capital do país (campo do cenário `cities.json`);
		// usado só como desempate da cidade-anfitriã da semente de veículos.
		// Não vai ao save: a semente só roda em mundo novo.
		bool capital = false;
		// A2: índices derivados de `nation`/`landmass` na tabela de nomes do
		// WorldState (índice = posição lexicográfica; ver NameTable). NÃO são
		// serializados: rebuild_indexes(true) os preenche no carregamento. O
		// caminho quente compara ints em vez de strings.
		int nation_index = -1;
		int landmass_index = -1;
		MapPoint center{0.0, 0.0};
		// `population` é a população REAL exibida (2026, nação inteira rateada
		// entre as cidades). `simulation_population` é a aglomeração da fonte,
		// a unidade de simulação: TODO o cálculo econômico usa esta, para o
		// balanço (comida, caixa, empregos, preços) continuar calibrado. Campo
		// de save; cenário antigo/sintético sem ele usa `population`.
		double population = 0.0;
		double simulation_population = 0.0;
		// D-139 (2) leva 1: os dois caixas do setor privado em `Money` (ticks).
		// A escrita passa pelos primitivos, que quantizam UMA vez na entrada e
		// devolvem o EFETIVO (mesmo `Money` nas duas pontas da transferencia).
		Money firm_cash = Money{};
		Money service_cash = Money{};
		// ------------------------------------------------------------------
		// R1a - CAIXA UNICO REGIONAL (flag `rework.regional_cash`).
		//
		// Desligado (default): `firm_cash`/`service_cash` sao os dois caixas
		// do setor privado, como sempre foram, e `private_cash` fica 0.
		//
		// Ligado: `private_cash` e o dinheiro REAL do setor privado da regiao
		// (firmas + servicos) e `firm_cash`/`service_cash` viram espelhos/
		// estatistica por setor (podem ficar negativos quando um setor gasta
		// alem do que arrecadou - e a transferencia cruzada, registrada). Toda
		// debito/credito dos dois mexe no pool E no espelho (`firm_pay`,
		// `firm_receive`, `service_pay`, `service_receive`); uma transferencia
		// interna (opex firmas->servicos, insumos servicos->firmas, frete,
		// construcao) vira NO-OP monetario e continua como estatistica.
		//
		// O save carrega `private_cash` SO quando ligado (save antigo nao tem
		// a chave e carrega no modo desligado, byte-identico ao anterior).
		//
		// R1a (correcao aprovada) - SUB-SALDOS VIRTUAIS. O pool continua sendo
		// UMA carteira armazenada (`private_cash`), mas o direito de gastar e
		// rastreado por origem em `firm_sub`/`service_sub`, com a invariante
		// DURA `firm_sub + service_sub == private_cash` (a menos de 1e-6).
		//
		//   - credito: `firm_receive` -> firm_sub; `service_receive` ->
		//     service_sub (a origem e o primitivo do design antigo);
		//   - debito: `firm_pay` so autoriza ate firm_sub; `service_pay` ate
		//     service_sub. Nada de transferencia automatica: o setor que zerou
		//     PARA, como no caixa separado (OFF);
		//   - transferencia interna (opex firmas->servicos, insumos, frete,
		//     construcao) e o par pay/receive de sempre: move valor de um
		//     sub-saldo para o outro e continua no-op no total;
		//   - `firm_cash`/`service_cash` seguem publicados como estatistica por
		//     setor e espelham os sub-saldos no ON (nunca negativos).
		// ------------------------------------------------------------------
		Money private_cash = Money{};
		bool unified_cash = false;
		Money firm_sub = Money{};
		Money service_sub = Money{};
		// R1a (continuacao) - SUB-TETO DOS PAGAMENTOS EXTERNOS.
		//
		// Cada setor pode pagar por dia, FORA do setor privado (tarifa de
		// energia, importacao de bens/comida, juros e taxas), no maximo a sua
		// fatia do pool. A fatia e a participacao estatistica de cada setor na
		// receita privada (vendas das firmas x receita de servicos), com
		// "pendulo mensal": EMA de 30 dias (1/30 por dia), presa em 5%..95%
		// para nenhum setor ser zerado. Pagamento INTERNO (opex, insumos,
		// frete, construcao) continua no-op monetario e NAO consome o teto.
		// Desligada a flag, os tetos sao os proprios caixas (caminho antigo,
		// bit a bit). -1 = ainda nao medido: usa a razao dos espelhos.
		static constexpr double kExternalShareFloor = 0.05;
		static constexpr double kRevenueSharePendulumDays = 30.0;
		// R1a (medicao R1a-M1/M2) - calibracao do sub-teto externo, lida de
		// `regional_cash.external_subceiling` em rework.json:
		//   kSubceilingOff (DEFAULT a partir da correcao dos sub-saldos) = sem
		//     sub-teto de fatia; quem limita o pagamento externo e o proprio
		//     sub-saldo do setor. O modo e o experimento t160-t163, SUPERADO
		//     pelos sub-saldos; o codigo fica documentado e inativo por padrao;
		//   kSubceilingAll = cada setor paga fora no maximo a fatia (nunca
		//     acima do sub-saldo);
		//   kSubceilingNonessential = a fatia vale para pagamentos nao
		//     essenciais, mas a importacao de bem ESSENCIAL (cesta alimentar,
		//     `food_calories(product) > 0`, a mesma classificacao do food_ratio)
		//     pode usar o sub-saldo inteiro. Energia/juros/taxas seguem no teto.
		// Sem a flag `regional_cash` o modo e irrelevante (teto = caixa).
		static constexpr int kSubceilingOff = 0;
		static constexpr int kSubceilingAll = 1;
		static constexpr int kSubceilingNonessential = 2;
		int external_subceiling = kSubceilingOff;
		double firm_revenue_share = -1.0;
		double firm_external_paid_today = 0.0;
		double service_external_paid_today = 0.0;
		// ------------------------------------------------------------------
		// R1a (t163) - INSTRUMENTACAO DE MEDICAO (`--r1-diag`), so leitura.
		//
		// Nao entra em nenhuma decisao: com `r1_diag` falso, nenhuma escrita
		// acontece e o mundo e bit-identico ao de antes da sonda. Cada debito/
		// credito dos quatro primitivos (`firm_pay`, `service_pay`,
		// `firm_receive`, `service_receive`) soma no livro do setor e da
		// categoria; os pagamentos externos levam a categoria do destino
		// (importacao, energia, juros, IPTU/taxas) passada pelo chamador.
		// `*_external_room_request` mede se o SUB-TETO cortou o pedido: guarda
		// quantas vezes o teto ficou abaixo do que o chamador queria pagar e a
		// soma cortada (por setor). Tudo zerado no inicio de cada dia
		// (`phase_reset`) e publicado por `get_r1_diag_status`.
		// ------------------------------------------------------------------
		enum R1Flow {
			kR1Other = 0,
			kR1Wages = 1,
			kR1ImportsAbroad = 2,
			kR1TradeDomestic = 3,
			kR1Energy = 4,
			kR1Finance = 5,
			kR1Taxes = 6,
			kR1Invest = 7,
			kR1Dividends = 8,
			kR1FlowCount = 9
		};
		bool r1_diag = false;
		double r1_firm_out[kR1FlowCount] = {};
		double r1_service_out[kR1FlowCount] = {};
		double r1_firm_in = 0.0;
		double r1_service_in = 0.0;
		double r1_ext_cut_firm = 0.0;
		double r1_ext_cut_service = 0.0;
		int r1_ext_cut_n_firm = 0;
		int r1_ext_cut_n_service = 0;
		// Comercio INTERNACIONAL liquidado neste dia (valor de origem da carga):
		// saida = comprado de vendedor de outra nacao; entrada = vendido para
		// comprador de outra nacao. Frete/tarifa ficam no pais do comprador.
		double r1_import_abroad = 0.0;
		double r1_export_abroad = 0.0;
		void r1_reset_day() {
			for (int i = 0; i < kR1FlowCount; ++i) {
				r1_firm_out[i] = 0.0;
				r1_service_out[i] = 0.0;
			}
			r1_firm_in = 0.0;
			r1_service_in = 0.0;
			r1_ext_cut_firm = 0.0;
			r1_ext_cut_service = 0.0;
			r1_ext_cut_n_firm = 0;
			r1_ext_cut_n_service = 0;
			r1_import_abroad = 0.0;
			r1_export_abroad = 0.0;
		}

		// Liquidez que cada setor pode gastar HOJE (leitura). Com o caixa
		// unico, e o SUB-SALDO do setor (nunca o pool inteiro): cada um paga
		// apenas o que arrecadou, como no caixa separado. Nunca somar as duas
		// leituras. R2b1: soma o claim SACAVEL no dia (caixa + deposito).
		double claim_liquid(bool firm) const {
			return ws_link == nullptr ? 0.0
				: deposit::liquid_city(*ws_link, *this, firm);
		}
		double claim_liquid_total() const {
			return claim_liquid(true) + claim_liquid(false);
		}
		double firm_liquidity() const {
			return std::max(0.0, port_to_double(unified_cash ? firm_sub : firm_cash))
				+ claim_liquid(true);
		}
		double service_liquidity() const {
			return std::max(0.0, port_to_double(
				unified_cash ? service_sub : service_cash))
				+ claim_liquid(false);
		}
		// Dinheiro do setor privado (soma economica do que existe). A soma dos
		// dois caixas e' EXATA em ticks (D-139, leva 1).
		double private_total() const { return port_to_double(private_total_money()); }
		Money private_total_money() const {
			return unified_cash ? private_cash : firm_cash + service_cash;
		}
		// Liquidez agregada (nunca conta o mesmo dinheiro duas vezes). R2b1:
		// caixa do pool + claim sacavel dos dois sub-saldos.
		double private_liquidity() const {
			return (unified_cash ? std::max(0.0, port_to_double(private_cash))
				: std::max(0.0, port_to_double(firm_cash))
					+ std::max(0.0, port_to_double(service_cash)))
				+ claim_liquid_total();
		}
		// Participacao MEDIDA do setor de firmas na receita privada, presa em
		// [5%, 95%]. Sem medicao ainda (-1), deriva da razao dos sub-saldos.
		// Continua servindo so ao experimento t160-t163 (sub-teto externo);
		// a decisao de gasto dos setores e o sub-saldo, nao esta fatia.
		double measured_firm_revenue_share() const {
			if (firm_revenue_share >= 0.0) {
				return std::clamp(firm_revenue_share, kExternalShareFloor,
					1.0 - kExternalShareFloor);
			}
			const double firm = unified_cash
				? std::max(0.0, port_to_double(firm_sub))
				: std::max(0.0, port_to_double(firm_cash));
			const double service = unified_cash
				? std::max(0.0, port_to_double(service_sub))
				: std::max(0.0, port_to_double(service_cash));
			const double total = firm + service;
			if (total <= 1e-9) {
				return 0.5;
			}
			return std::clamp(firm / total, kExternalShareFloor,
				1.0 - kExternalShareFloor);
		}
		// Base do dia para o experimento de fatia (t160-t163): o pool que
		// existe agora mais o que os dois setores JA pagaram para fora hoje.
		double external_payment_base() const {
			return std::max(0.0, port_to_double(private_cash)
				+ firm_external_paid_today + service_external_paid_today);
		}
		// Quanto o setor ainda pode comprometer FORA do setor privado hoje.
		// Desligada a flag: o proprio caixa (caminho antigo, bit a bit).
		// Ligada: o SUB-SALDO do setor. O experimento t160-t163 (`all`/
		// `nonessential`) continua no codigo, mas nunca libera acima do
		// sub-saldo - o mecanismo esta superado e o default e `off`.
		// `essential` marca um pagamento externo por bem essencial (cesta
		// alimentar): no modo `nonessential` ele ignora a fatia.
		double firm_external_room(bool essential = false) const {
			if (!unified_cash) {
				return std::max(0.0, port_to_double(firm_cash)) + claim_liquid(true);
			}
			const double sub_room = std::max(0.0, port_to_double(firm_sub))
				+ claim_liquid(true);
			if (external_subceiling == kSubceilingOff
					|| (external_subceiling == kSubceilingNonessential
						&& essential)) {
				return sub_room;
			}
			const double share_room = external_payment_base()
				* measured_firm_revenue_share() - firm_external_paid_today;
			return std::max(0.0, std::min(share_room, sub_room));
		}
		double service_external_room(bool essential = false) const {
			if (!unified_cash) {
				return std::max(0.0, port_to_double(service_cash))
					+ claim_liquid(false);
			}
			const double sub_room = std::max(0.0, port_to_double(service_sub))
				+ claim_liquid(false);
			if (external_subceiling == kSubceilingOff
					|| (external_subceiling == kSubceilingNonessential
						&& essential)) {
				return sub_room;
			}
			const double share_room = external_payment_base()
				* (1.0 - measured_firm_revenue_share())
				- service_external_paid_today;
			return std::max(0.0, std::min(share_room, sub_room));
		}
		// R1a (QA t167): compra de outra cidade do MESMO pais. O pagamento vai
		// para o caixa de outra firma do setor privado nacional - NAO e um
		// pagamento EXTERNO (energia/importacao de fora do pais/juros/taxas) e
		// por isso nao consome o sub-teto do experimento t160-t163. Autoriza
		// so pelo sub-saldo do setor (desligada a flag, o proprio caixa - o
		// caminho antigo).
		double firm_internal_room() const {
			return std::max(0.0, port_to_double(unified_cash ? firm_sub : firm_cash))
				+ claim_liquid(true);
		}
		// Leitura/pagamento da compra inter-cidade: `abroad` = vendedor fora
		// do pais. So entao o experimento do sub-teto se aplica.
		double trade_firm_room(bool abroad, double want = 0.0,
				bool essential = false) {
			if (!abroad) {
				return firm_internal_room();
			}
			return want > 0.0 ? firm_external_room_request(want, essential)
				: firm_external_room(essential);
		}
		double trade_firm_pay(bool abroad, double value,
				int flow = kR1Other) {
			if (value <= 0.0) {
				return 0.0;
			}
			if (abroad) {
				return firm_external_pay(value, flow);
			}
			return firm_pay(value, flow);
		}
		// Semeia os sub-saldos a partir dos dois caixas antigos (conversao
		// flag-ON) ou de um save legado. Preserva o total armazenado e deixa
		// `firm_sub + service_sub == private_cash` exato. Cada espelho antigo
		// negativo e zerado (a dívida cruzada nao atravessa o sub-saldo).
		//
		// R1a (QA t167): `private_cash` e a fonte da verdade e NUNCA cresce
		// aqui. O total so sai dos espelhos quando a conversao ja o gravou em
		// `sync_private_cash` (pool = soma). O fallback antigo "pool 0 ->
		// total dos espelhos" criava dinheiro num save ON legado com pool 0 e
		// espelhos +X/-X (o estado do dreno t163): o clamp do espelho negativo
		// zerava a divida e injetava X. Agora pool 0 com espelhos opostos da
		// 0/0; o pool manda.
		void seed_subbalances_from_mirrors() {
			if (!unified_cash) {
				return;
			}
			const Money total = std::max(Money{}, private_cash);
			const Money firm = std::max(Money{}, firm_cash);
			const Money service = std::max(Money{}, service_cash);
			const Money mirror_total = firm + service;
			if (total.ticks <= 0) {
				firm_sub = Money{};
				service_sub = Money{};
			} else if (mirror_total.ticks <= 0) {
				firm_sub = Money{};
				service_sub = total;
			} else {
				// D-139 (leva 1): rateio por maior-resto em ticks - a soma
				// fecha o pool EXATA e nenhum sub-saldo nasce negativo.
				const std::vector<Money> parts = split_largest_remainder(total,
					{static_cast<double>(firm.ticks),
					 static_cast<double>(service.ticks)});
				firm_sub = parts[0];
				service_sub = parts[1];
			}
			private_cash = firm_sub + service_sub;
			firm_cash = firm_sub;
			service_cash = service_sub;
		}
		// Fecha a invariante depois do load (save novo ja traz os sub-saldos):
		// nao deixa negativo e mantem `firm_sub + service_sub == private_cash`
		// EXATO em ticks (o servico fica com o residuo, sem 1 ulp de deriva).
		void normalize_subbalances() {
			if (!unified_cash) {
				return;
			}
			private_cash = std::max(Money{}, private_cash);
			if (firm_sub.ticks < 0) {
				firm_sub = Money{};
			}
			if (firm_sub > private_cash) {
				firm_sub = private_cash;
			}
			service_sub = private_cash - firm_sub;
			if (service_sub.ticks < 0) {
				service_sub = Money{};
			}
			firm_cash = firm_sub;
			service_cash = service_sub;
		}
		// Espelho/legado: ao converter o caixa separado (OFF) para o pool, o
		// total nasce da soma e os sub-saldos sao semeados na mesma chamada.
		void sync_private_cash() {
			if (unified_cash) {
				private_cash = std::max(Money{}, firm_cash + service_cash);
				seed_subbalances_from_mirrors();
			}
		}
		// R1a (t163): registra se o SUB-TETO cortou o pedido do chamador.
		// `want` e o valor que o chamador queria pagar fora do setor privado.
		// So conta quando a FATIA e a restricao ativa (modo `off` desliga o
		// teto e `nonessential` ignora a fatia no pagamento essencial) E a
		// fatia e menor que o sub-saldo: se o sub-saldo ja era o limite, o
		// corte nao e do teto. Mede o que a fatia negou, nao o que o setor
		// ja nao tinha.
		void r1_note_external_request(double want, bool firm, bool essential) {
			if (!unified_cash) {
				return;
			}
			const bool share_applies = external_subceiling == kSubceilingAll
				|| (external_subceiling == kSubceilingNonessential
					&& !essential);
			if (!share_applies) {
				return;
			}
			const double share = firm ? measured_firm_revenue_share()
				: (1.0 - measured_firm_revenue_share());
			const double paid = firm ? firm_external_paid_today
				: service_external_paid_today;
			const double share_room = external_payment_base() * share - paid;
			const double sub_room = firm
				? std::max(0.0, port_to_double(firm_sub))
				: std::max(0.0, port_to_double(service_sub));
			if (share_room >= want - 1e-9) {
				return;
			}
			// O sub-saldo e mais restritivo que a fatia: o corte nao e do teto.
			if (sub_room <= share_room + 1e-9) {
				return;
			}
			const double gap = want - std::max(0.0, share_room);
			if (!(gap > 1e-9)) {
				return;
			}
			if (firm) {
				r1_ext_cut_firm += gap;
				++r1_ext_cut_n_firm;
			} else {
				r1_ext_cut_service += gap;
				++r1_ext_cut_n_service;
			}
		}
		// Leitura do teto que mede o corte (devolve o MESMO valor do teto).
		double firm_external_room_request(double want, bool essential = false) {
			const double room = firm_external_room(essential);
			if (r1_diag) {
				r1_note_external_request(want, true, essential);
			}
			return room;
		}
		double service_external_room_request(double want, bool essential = false) {
			const double room = service_external_room(essential);
			if (r1_diag) {
				r1_note_external_request(want, false, essential);
			}
			return room;
		}
		// Debito/credito de um setor. Desligado = a mesma conta de antes.
		// Ligado = autoriza SO ate o sub-saldo do setor (o pagamento pode ser
		// menor que o pedido; o retorno e o valor efetivamente debitado) e
		// mantem `firm_sub + service_sub == private_cash`. `flow` so alimenta
		// o livro de medicao.
		double firm_pay(double value, int flow = kR1Other) {
			const int flow_index = static_cast<int>(std::clamp(flow, 0,
				static_cast<int>(kR1FlowCount) - 1));
			// D-139 (leva 1): o debito e' quantizado UMA vez na entrada e o
			// EFETIVO (mesmo `Money`) volta ao chamador para creditar a
			// contraparte; a fracao sub-tick fica com o pagador.
			if (!unified_cash) {
				const Money amount = value < 0.0
					? port_to_money(value) : port_to_money_floor(value);
				if (r1_diag) {
					r1_firm_out[flow_index] += port_to_double(amount);
				}
				firm_cash -= amount;
				return port_to_double(amount);
			}
			if (value < 0.0) {
				// R1a (QA t167): estorno espelha o caminho OFF - credita o
				// setor e o pool pelo valor negativo (antes o clamp virava
				// no-op so no ON, quebrando a semantica de estorno).
				const Money amount = port_to_money(value);
				if (r1_diag) {
					r1_firm_out[flow_index] += port_to_double(amount);
				}
				firm_sub -= amount;
				private_cash -= amount;
				firm_cash = firm_sub;
				return port_to_double(amount);
			}
			const Money requested = port_to_money_floor(value);
			Money paid = std::min(requested, std::max(Money{}, firm_sub));
			if (paid < requested && ws_link != nullptr) {
				// R2b1: float nao cobre -> saque atomico do claim (4.4).
				const double extra = deposit::withdraw_city(*ws_link, *this,
					true, port_to_double(requested - paid));
				if (extra > 0.0) {
					paid += port_to_money(extra);
				}
			}
			if (std::getenv("OGS_BANK_TRACE") != nullptr
					&& requested > paid) {
				std::fprintf(stdout,
					"[pay-short] firm city=%s value=%.9f paid=%.9f"
					" short=%.9f\n", id.c_str(), value,
					port_to_double(paid),
					value - port_to_double(paid));
			}
			if (r1_diag) {
				r1_firm_out[flow_index] += port_to_double(paid);
			}
			firm_sub -= paid;
			private_cash -= paid;
			firm_cash = firm_sub;
			return port_to_double(paid);
		}
		double firm_receive(double value) {
			const Money amount = port_to_money(value);
			if (r1_diag) {
				r1_firm_in += port_to_double(amount);
			}
			if (unified_cash) {
				firm_sub += amount;
				private_cash += amount;
				firm_cash = firm_sub;
			} else {
				firm_cash += amount;
			}
			return port_to_double(amount);
		}
		// R7.3 (docs/economy/housing_r7.md 4.3): credito pelo MESMO `Money` ja'
		// quantizado pelo pagador (venda a vista FIRM -> HOUSEHOLD). Nao
		// re-quantiza: o valor creditado e' exatamente o debitado.
		double firm_receive_money(Money amount) {
			if (r1_diag) {
				r1_firm_in += port_to_double(amount);
			}
			if (unified_cash) {
				firm_sub += amount;
				private_cash += amount;
				firm_cash = firm_sub;
			} else {
				firm_cash += amount;
			}
			return port_to_double(amount);
		}
		double service_pay(double value, int flow = kR1Other) {
			const int flow_index = static_cast<int>(std::clamp(flow, 0,
				static_cast<int>(kR1FlowCount) - 1));
			// D-139 (leva 1): mesma receita do `firm_pay`.
			if (!unified_cash) {
				const Money amount = value < 0.0
					? port_to_money(value) : port_to_money_floor(value);
				if (r1_diag) {
					r1_service_out[flow_index] += port_to_double(amount);
				}
				service_cash -= amount;
				return port_to_double(amount);
			}
			if (value < 0.0) {
				// R1a (QA t167): mesmo estorno do caminho OFF (credita o
				// setor de servicos e o pool).
				const Money amount = port_to_money(value);
				if (r1_diag) {
					r1_service_out[flow_index] += port_to_double(amount);
				}
				service_sub -= amount;
				private_cash -= amount;
				service_cash = service_sub;
				return port_to_double(amount);
			}
			const Money requested = port_to_money_floor(value);
			Money paid = std::min(requested, std::max(Money{}, service_sub));
			if (paid < requested && ws_link != nullptr) {
				// R2b1: float nao cobre -> saque atomico do claim (4.4).
				const double extra = deposit::withdraw_city(*ws_link, *this,
					false, port_to_double(requested - paid));
				if (extra > 0.0) {
					paid += port_to_money(extra);
				}
			}
			if (std::getenv("OGS_BANK_TRACE") != nullptr
					&& requested > paid) {
				std::fprintf(stdout,
					"[pay-short] service city=%s value=%.9f paid=%.9f"
					" short=%.9f\n", id.c_str(), value,
					port_to_double(paid),
					value - port_to_double(paid));
			}
			if (r1_diag) {
				r1_service_out[flow_index] += port_to_double(paid);
			}
			service_sub -= paid;
			private_cash -= paid;
			service_cash = service_sub;
			return port_to_double(paid);
		}
		double service_receive(double value) {
			const Money amount = port_to_money(value);
			if (r1_diag) {
				r1_service_in += port_to_double(amount);
			}
			if (unified_cash) {
				service_sub += amount;
				private_cash += amount;
				service_cash = service_sub;
			} else {
				service_cash += amount;
			}
			return port_to_double(amount);
		}
		// R3a: debita o bolso privado INTEIRO da cidade (servicos e depois
		// firmas), cada sub-saldo com saque de claim do §4.6. Usado pelo custo
		// operacional da frota quando `national_layer` esta ligada: a receita
		// do frete vai ao setor privado da origem e o custo sai do mesmo lado
		// privado, sem subsidio do orcamento publico. A invariante
		// `firm_sub + service_sub == private_cash` e preservada pelos dois
		// primitivos; o retorno e o valor efetivamente debitado.
		double private_pay(double value, int flow = kR1Other) {
			if (value <= 0.0) {
				return 0.0;
			}
			double paid = service_pay(value, flow);
			if (paid < value - 1e-9) {
				paid += firm_pay(value - paid, flow);
			}
			return paid;
		}
		// Pagamento EXTERNO (fora do setor privado) de um setor. Desligada a
		// flag e o mesmo `firm_pay`/`service_pay` de antes; ligada, debita o
		// sub-saldo e consome o sub-teto diario (experimento) pelo efetivo.
		double firm_external_pay(double value, int flow = kR1Other) {
			if (value <= 0.0) {
				return 0.0;
			}
			const double paid = firm_pay(value, flow);
			if (unified_cash) {
				firm_external_paid_today += paid;
			}
			return paid;
		}
		double service_external_pay(double value, int flow = kR1Other) {
			if (value <= 0.0) {
				return 0.0;
			}
			const double paid = service_pay(value, flow);
			if (unified_cash) {
				service_external_paid_today += paid;
			}
			return paid;
		}
		// D-126 (save v41) — CRÉDITO DE CAPITAL DE GIRO da cidade (firmas
		// privadas e serviços, que compartilham o caixa agregado). O passivo é
		// da cidade/dono privado; a contraparte é o banco público da nação,
		// somado em `Bank::loans`. `firm_credit_rate_add` é o prêmio de crise
		// (juro do banco + este adicional). 1 renegociação com multa.
		// B5e: dívida em `Money` (ticks 1e-4). O servicing conversa com os
		// claims/`bank.loans` (já `Money`) em aritmética exata de ticks; os
		// passos que ainda calculam em double (juro/multa) cruzam a porta uma
		// vez por fronteira.
		Money firm_debt = Money{};
		double firm_credit_arrears = 0.0;
		double firm_credit_total = 0.0;
		double firm_credit_rate_add = 0.0;
		int firm_credit_default_days = 0;
		int firm_credit_defaults = 0;
		int firm_credit_renegotiations = 0;
		// C1 (save v26) — PASSIVOS das firmas da cidade, por origem do atraso:
		// folha do setor de serviços e folha rural (paga pelo caixa da firma da
		// cidade-polo). O atraso por planta fica em `Building::wage_arrears`.
		Money service_wage_arrears = Money{};
		Money rural_wage_arrears = Money{};
		// OFF: dinheiro do orcamento municipal. ON (Tesouro Nacional): NAO e
		// dinheiro — e a dotacao de SERVICOS ainda disponivel no mes. O gasto
		// publico debita o Tesouro no fecho do tick (treasury::reconcile) e
		// nunca deixa este contador negativo. D-139 (leva 2): contador em
		// `Money` (ticks) — o debito quantiza UMA vez e a contraparte credita
		// o EFETIVO (mesmo `Money` nas duas pontas).
		Money government_budget = Money{};
		// R1b: orcamento regional (Tesouro Nacional). `limit_month` e a
		// dotacao total do mes (servicos + obras); `spent_month/total` sao o
		// gasto publico efetivamente debitado do Tesouro. Os contadores
		// `open_*` sao apenas a marca do inicio do intervalo de reconciliacao
		// (nao entram no save).
		double regional_budget_limit_month = 0.0;
		double regional_budget_spent_month = 0.0;
		double regional_budget_spent_total = 0.0;
		double regional_budget_deferred_month = 0.0;
		double regional_budget_open_services = 0.0;
		double regional_budget_open_works = 0.0;
		// R2a (rework.banks.deposits): conta do setor privado no banco. O
		// vetor e ordenado por `bank_id` (determinismo do save/status) e o
		// claim de cada sub-saldo e o depositante do R2 (regiao). `protected`
		// e o piso do sweep (cesta de 6 meses + orcamento do mes), recalculado
		// todo dia; nao e saldo.
		struct BankAccount {
			std::string bank_id;
			Money firm = Money{};
			Money service = Money{};
		};
		std::vector<BankAccount> bank_accounts;
		double protected_cash = 0.0;
		// R2b1: elo com o WorldState (derivado, nao serializado) e a divida
		// POR CREDOR (`firm_debt`, em `Money` desde a B5e, continua o
		// agregado). Sem o elo, as leituras
		// de claim devolvem 0 e os pagamentos ficam no caixa puro.
		WorldState* ws_link = nullptr;
		std::vector<BankLoan> firm_debt_claims;
		// R2a (QA B4): media movel de 30 dias do `pop.food_spend`, usada pelo
		// colchao do sweep. Guardar a serie evita que um dia de escassez (gasto
		// instantaneo baixo) encolha o piso e libere caixa para o banco. O
		// buffer e' estado derivado (nao entra no save); `last_day` evita
		// amostrar duas vezes no mesmo dia.
		double food_spend_hist[30] = {};
		int food_spend_hist_pos = 0;
		int food_spend_hist_n = 0;
		int food_spend_hist_day = -1;
		double claim_total() const {
			double total = 0.0;
			for (const BankAccount& account : bank_accounts) {
				total += std::max(0.0, port_to_double(account.firm))
					+ std::max(0.0, port_to_double(account.service));
			}
			return total;
		}
		// Multiplicador da renda externa (PIB PPP per capita da nação,
		// normalizado pela média mundial ponderada = 1,0). Ver
		// set_external_income_index e §20 do balance_review.
		double external_income_index = 1.0;
		// F7 calibração: produtividade nacional (TFP). 0 = DERIVAR do índice de
		// renda real (`clamp(external_income_index, 0,25, 4,0)`, o PIB PPP per
		// capita já carregado, `source: derived:gdp_ppp`); > 0 = fator
		// explícito do laboratório. Multiplica o valor adicionado por
		// trabalhador na âncora salarial (update_wages); não move preços
		// nem cria dinheiro (o pagamento segue limitado ao caixa da firma).
		double productivity_index = 0.0;
		// F7 calibração: Gini de renda da nação (0..1). 0 = NÃO DECLARADO
		// (cidade sintética/save antigo) -> a repartição de consumo usa os
		// estratos de escolaridade (comportamento anterior). Quando declarado
		// (GeographyService, `estimated` quando vem da mediana regional da
		// distribuição), a POP é dividida em classes por uma lognormal de média
		// ancorada no PIB PPP per capita e sigma derivado do Gini.
		double income_gini = 0.0;
		double service_jobs = 0.0;
		// R6b (rework.services_demand): estoque de servico separado em formal
		// (Sigma business.jobs ativos) e legado (a diferenca do primeiro tick
		// ON, que decai pela separacao natural e nao e' reposta). `service_jobs`
		// publicado continua o TOTAL (formal + legado) para compatibilidade com
		// a UI; com a flag OFF os dois campos ficam 0 e o caminho e' o de hoje.
		double service_jobs_formal = 0.0;
		double service_jobs_legacy = 0.0;
		// ESCALA leva 4 (D-ESC-18/D-ESC-19): o pool informal de servico e' uma
		// ALOCACAO declarada (share_servico x emprego informal da nacao), nao
		// uma segunda contagem de postos. `service_jobs` continua o total
		// (formal + informal); `service_jobs_formal` e' o que as firmas
		// formais declaram; `service_jobs_informal` e' o pool own-account.
		// So' e' escrito com `day0_realistic` ON; OFF fica 0 (sem chave nova).
		double service_jobs_informal = 0.0;
		// Diagnostico do seed (ON): alvo ILO por setor, firmas semeadas, capital
		// de giro transferido e o marcador de que a cidade recebeu a semente.
		// Runtime/save aditivo; OFF nao ganha chave.
		double day0_service_jobs_ilo = 0.0;
		double day0_industry_jobs_ilo = 0.0;
		double day0_agri_jobs_ilo = 0.0;
		double day0_firms = 0.0;
		double day0_working_capital = 0.0;
		double day0_working_capital_transfer = 0.0;
		// §17.2 (G2): renda e comida do dia 0 usadas para estimar B_n no
		// seed da industria de bens (valor, nao massa). So' com ON.
		double day0_household_income = 0.0;
		double day0_food_spend_value = 0.0;
		// D-ESC-15 / H4: o pool NAO-familias do dia 0 (compra intermediaria de
		// servicos pelas firmas + compra do governo) e re-ancorado na receita
		// de servico do seed: (1 - phi) x R. O peso B2B/governo vem dos
		// `business_share`/`government_share` de services.json (nao e' numero
		// novo). `day0_*_paid` guarda a transferencia efetiva (capada pelo
		// caixa/liquidez da fonte); nenhuma moeda e' criada.
		double day0_service_revenue_target = 0.0;
		double day0_nonhousehold_target = 0.0;
		double day0_b2b_share = 0.0;
		double day0_government_share = 0.0;
		double day0_b2b_paid = 0.0;
		double day0_government_paid = 0.0;
		bool day0_seeded = false;
		// R6b: EMA de 30 d da demanda em unidades por setor (estado D7,
		// persistido no bloco aditivo), alvo bruto V* e vaga postada do dia
		// (derivados). `service_demand_day` e' o marcador de dia do ultimo
		// decaimento do legado (evita decair duas vezes na mesma data).
		double service_demand_ema[kMaxServiceSectors] = {};
		double service_v_star[kMaxServiceSectors] = {};
		double service_v_posted[kMaxServiceSectors] = {};
		double service_jobs_posted = 0.0;
		// ESCALA §15.7.4 (C-KNIFE): piso do contrato de FLUXO
		// (v0 = separacao_dia x E0), a declaracao `constrained` quando o
		// v_posted do dia fica abaixo dele e o u* implicito
		// (1 - v/(sep_dia x L); igual a s* quando o fluxo nao morde).
		// Derivados do dia, fora do save.
		double service_flow_floor = 0.0;
		bool service_flow_constrained = false;
		double service_flow_u_implicit = 0.0;
		int service_demand_day = -1;
		// ------------------------------------------------------------------
		// FB b1 (rework.investment_endogenous, SERVICOS): estado por cidade.
		// So' e' escrito, publicado e serializado com a flag ON; OFF nao
		// ganha chave, campo nem caminho (pins do R6a/R6b/R6c/R6d valem).
		//
		// EMA de 30 d da margem por setor calculada do LIVRO do negocio
		// (fallback no mercado quando nao ha negocio formal). `obs` conta dias
		// validos ate 30; antes disso o setor fica `no_data` e nao investe.
		// `shrinking` e' a saida gradual D-FB-09; `depreciation_acc` e' a baixa
		// contabil acumulada (nao e' dinheiro).
		// ------------------------------------------------------------------
		double service_margin_ema[kMaxServiceSectors] = {};
		int service_margin_obs[kMaxServiceSectors] = {};
		int service_margin_last_day[kMaxServiceSectors] = {};
		double service_depreciation_acc[kMaxServiceSectors] = {};
		double service_capital_stock[kMaxServiceSectors] = {};
		// Baixa do mes corrente ainda nao consumida pela contabilidade (custo
		// nao monetario que reduz o dividendo; ver phase_accounting).
		double service_depreciation_month = 0.0;
		bool service_shrinking[kMaxServiceSectors] = {};
		int service_shrink_months[kMaxServiceSectors] = {};
		std::vector<ServiceCapexProject> service_capex_queue;
		double service_profit_month = 0.0;
		double service_investment_budget = 0.0;
		// Caixa ja' comprometido com projetos NESTE mes. O pagamento a obra
		// fica no proprio pool de servicos (construcao e' servico), entao o
		// mesmo caixa nao pode financiar dois projetos no mesmo fechamento.
		double service_investment_cash_committed = 0.0;
		int service_investment_day = -1;
		double service_investment_capex_total = 0.0;
		int service_investment_started = 0;
		int service_investment_completed = 0;
		int service_opens_today = 0;
		// Contadores D-FB-16 (diagnostico obrigatorio). Primeiro gate que barra
		// o setor no fechamento mensal; acumulados no run (nao mudam o mundo).
		int service_diag_unmet_low[kMaxServiceSectors] = {};
		int service_diag_margin_low[kMaxServiceSectors] = {};
		int service_diag_affordable_low[kMaxServiceSectors] = {};
		int service_diag_no_land[kMaxServiceSectors] = {};
		int service_diag_daily_cap[kMaxServiceSectors] = {};
		int service_diag_sector_cap[kMaxServiceSectors] = {};
		int service_diag_queue_full[kMaxServiceSectors] = {};
		int service_diag_no_data[kMaxServiceSectors] = {};
		int service_diag_budget_low[kMaxServiceSectors] = {};
		// ------------------------------------------------------------------
		// FB b2 (rework.investment_endogenous + industry): estado por cidade.
		// So' escrito/publicado com a sub-chave ON; OFF nao ganha chave.
		// `profit_month` e' o lucro industrial positivo acumulado do mes;
		// `budget` e' o orcamento retido do fechamento mensal; os contadores
		// D-FB2 sao diagnostico (nao mudam o mundo e nao vao ao save).
		// ------------------------------------------------------------------
		double industry_profit_month = 0.0;
		double industry_investment_budget = 0.0;
		double industry_investment_capex_total = 0.0;
		int industry_investment_started = 0;
		int industry_investment_completed = 0;
		int industry_investment_day = -1;
		double industry_depreciation_month = 0.0;
		double industry_depreciation_due = 0.0;
		double industry_capital_stock = 0.0;
		int industry_diag_no_data = 0;
		int industry_diag_no_input = 0;
		int industry_diag_no_import = 0;
		int industry_diag_no_downstream = 0;
		int industry_diag_margin_low = 0;
		int industry_diag_unmet_low = 0;
		int industry_diag_budget_low = 0;
		int industry_diag_queue_full = 0;
		int industry_diag_affordable_low = 0;
		int industry_diag_idle_hibernate = 0;
		// ESCALA §17.14 (C-TRADE-COVERAGE): plant-days em que um insumo de
		// cobertura mundial < 0,5 faltou (runtime; nao vai ao save).
		int industry_diag_input_unavailable = 0;
		// ESCALA §17.14 (C-DERIVED-DEMAND): plant-days em que o alvo derivado
		// da BOM superou o alvo da venda local (runtime; nao vai ao save).
		int industry_diag_derived_demand = 0;
		// QA t16 industrial (D-FB2-15): diagnostico do livro do dia
		// (folha+opex+insumo <= receita + caixa). Runtime puro, nao vai ao save.
		double industry_t16_headroom = 0.0;
		long long industry_t16_violations = 0;
		// QA t16 (D-FB-13): diagnostico do assert salario <= receita + caixa
		// no pagamento da folha de servicos. Runtime puro (nao decide nada,
		// nao vai ao save); `service_revenue_prev` guarda a receita do dia
		// anterior antes do reset, porque a folha roda antes da contabilidade.
		double service_revenue_prev = 0.0;
		double service_t16_headroom = 0.0;
		long long service_t16_violations = 0;
		// F8: vagas de serviço efetivamente preenchidas (ver labor_day).
		double service_workers = 0.0;
		// F9: vagas de serviço PAGAS (preenchidas pelo setor simulado). O
		// emprego estrutural de serviços vai em `sector_workers[2]` e
		// `service_workers`; o salário do setor continua saindo daqui.
		double service_jobs_filled = 0.0;
		// ESCALA leva 1 (instrumentacao SEM mudanca de regra): folha
		// CONTRATADA do dia = postos de servico x potencia servida x salario
		// por posto preenchido (a mesma `full_service_bill` de `labor_day`).
		// Runtime puro: nao decide nada, nao vai ao save e so' e' escrito no
		// caminho `services_demand` ON. O efetivamente pago continua
		// `service_wage_bill`.
		double service_payroll_full = 0.0;
		// F9 — emprego setorial (docs/economy/sector_employment_report.md).
		// `sector_workers`: 0 agropecuária, 1 indústria/mineração, 2 serviços
		// (residual), 3 informal (SOBREPOSIÇÃO: parte dos três primeiros; não
		// soma com eles). `sector_share` é a fração do emprego (0..1).
		// Derivado todo dia em update_sector_employment; não é campo de
		// save (recalculado no primeiro tick após carregar).
		double sector_workers[4] = {};
		double sector_share[4] = {};
		// Produção agrícola declarada no dia (t/dia de alimentos primários) e
		// autoconsumo em espécie das famílias agrícolas (t-eq/dia) — ver o
		// piso de subsistência em tick_core.
		double agri_output_tons = 0.0;
		double in_kind_food = 0.0;
		double service_wage = 0.0;
		double service_wage_bill = 0.0;
		double service_revenue = 0.0;
		double service_profit = 0.0;
		// Receitas de serviços empresariais (opex), frete e construção.
		double opex_revenue = 0.0;
		// B4: frete recebido no dia em `Money` (ticks 1e-4).
		Money freight_revenue = Money{};
		double construction_revenue = 0.0;
		// Investimento/construção pedido entre ticks entra no PIB do próximo
		// dia, em vez de ser zerado pelo reset de fluxos antes de ser contado.
		double construction_revenue_pending = 0.0;
		// B1 (vazamento residual): o credito pendente as familias e' `Money`
		// (ticks 1e-4). O credito ja' sai do debito da firma rateado por
		// maior-resto; guardar em `double` fazia o fecho da renda re-quantizar
		// o total por cidade (ate meio tick cada). Folha do manifesto `cash`.
		Money capital_income_next = Money{};
		// B2: aluguel recebido pelas famílias donas no dia (fase de moradia),
		// pago junto do capital no dia seguinte. Fica separado para o relatório
		// por estrato; entra em `money_total` como o capital. B1: `Money`.
		Money rent_income_next = Money{};
		double gdp = 0.0;
		// F3: compra institucional do Estado no dia (paper/computer).
		double government_goods_spend = 0.0;
		// F5: última cotação de importação (preço entregue na moeda local) por
		// produto; forma o preço local em cidade sem produtor (§2.7).
		double import_price[kMaxProducts] = {};
		// F5: tarifa arrecadada no dia (receita do governo do comprador).
		// B4: dinheiro em `Money` (ticks 1e-4); o site de pagamento converte
		// UMA vez e credita o mesmo valor aqui e no caixa da cidade.
		Money tariff_revenue = Money{};
		Money revenue_by_product[kMaxProducts] = {};
		// Fluxos comerciais do dia, por produto.
		double imported[kMaxProducts] = {};
		double exported[kMaxProducts] = {};
		Money import_value[kMaxProducts] = {};
		Money export_value[kMaxProducts] = {};
		// R4a0/D13 - frete PAGO nas importacoes do dia, por produto. Fonte
		// real do `freight_share` do diagnostico de precos: o denominador e'
		// `import_value` (que ja' inclui o frete). Campo de INSTRUMENTACAO:
		// zerado junto de `import_value` em `phase_reset` e NAO serializado
		// (o save continua byte-identico; nenhuma regra o le). B4: `Money`
		// como o `import_value` que ele decompõe.
		Money import_freight[kMaxProducts] = {};
		// Aptidão territorial por produto (0..1). A produção primária é
		// multiplicada por ela; o GeographyService sobrescreve com dados reais.
		// Inicializador: trigo/ferro/arroz = 1.0, os demais = 0.0 (default).
		double suitability[kMaxProducts] = {1.0, 1.0, 1.0};
		// Teto de demanda externa (t/dia) por produto, declarado pelo
		// GeographyService (participação da nação no mercado mundial). 0 = sem
		// exportação deste bem nesta cidade.
		double external_demand[kMaxProducts] = {};
		// Teto físico de capacidade agrícola (t/dia) por produto, derivado da
		// geografia (área cultivável × produtividade FAO). NÃO entra no save:
		// chega por `set_land_capacity` (GeographyService) e viaja no bloco
		// `definitions` do snapshot.
		double land_capacity[kMaxProducts] = {};
		// ------------------------------------------------------------------
		// G — AGRICULTURA SAZONAL (save v24). A DEFINIÇÃO da safra (área,
		// rendimento, janelas) mora em `WorldState::crop_plans`, porque é
		// esparsa (poucas entradas por cidade) e estática; aqui ficam o hook de
		// qualidade do armazém e o livro de perdas do mês.
		// ------------------------------------------------------------------
		// Qualidade do armazém 0..1 (`set_storage_quality`). < 0 = DERIVAR da
		// infra B5 do estado (ver `SimCore::city_storage_quality`).
		double storage_quality = -1.0;
		// Perdas do mês por bem da CADEIA (posição em `ws_.agri_chain`):
		// perecibilidade (prazo de prateleira) e perda de armazenagem mensal.
		// Diagnóstico (não entra no save; recalculado a cada mês).
		double agri_loss_perishable[kMaxAgriChain] = {};
		double agri_loss_storage[kMaxAgriChain] = {};
		// G — consumo EM ESPÉCIE das famílias agrícolas por slot da cesta
		// (t/dia). Sai do estoque do mercado SEM entrar em `market.demand`
		// (consumption.cpp); é o que fecha a conta da entressafra. Diagnóstico.
		double agri_in_kind[kMaxFoodProducts] = {};
		// G — toneladas que CHEGARAM fisicamente ao estoque neste dia (o
		// `imported` do mercado conta a compra e é zerado logo depois da
		// chegada). Só para a conta da entressafra; zerado no phase_arrival.
		double agri_arrived[kMaxProducts] = {};
		// G — produção diária EQUIVALENTE da safra (t/dia): Σ área × rendimento
		// ÷ 365 dos planos da cidade. Derivada (`rebuild_crop_indexes`); é o
		// teto do autoconsumo das famílias agrícolas quando há plano sazonal —
		// a fazenda não produz pela capacidade nominal, e o autoconsumo não pode
		// comer um estoque que a lavoura não repõe.
		double agri_seasonal_daily = 0.0;
		// §13 (R6) - CRÉDITO DE SAFRA: carimbo do caixa do custeio por safra.
		// O dinheiro já está no pool de firmas (`firm_cash`/`firm_sub`) — este
		// livro só marca o quanto dele veio do empréstimo de custeio, para o
		// contrato de fertilizante o enxergar (B2B) e para o não usado voltar
		// ao banco no último dia da janela de plantio. `room` é `Money`
		// (ticks). Uma linha por (plano/produto, safra, ano da janela) — S5.
		struct SeasonalCreditGrant {
			// `product` é o bem do CARIMBO (fertilizer): é a chave que o B2B
			// lê. `crop_product` é o produto da safra do CropPlan (S5/chave).
			int product = -1;
			int crop_product = -1;
			int season_index = -1;
			int window_year = 0;
			int close_day = -1;
			std::string group_id;
			std::string bank_id;
			Money room = Money{};
		};
		std::vector<SeasonalCreditGrant> agri_seasonal_credit_room;
		Money agri_seasonal_credit_room_total(int product) const {
			Money total = Money{};
			for (const SeasonalCreditGrant& grant
					: agri_seasonal_credit_room) {
				if (grant.product == product && grant.room.ticks > 0) {
					total += grant.room;
				}
			}
			return total;
		}
		// Reservas minerais por produto (extração com esgotamento).
		Deposit deposits[kMaxProducts];
		Pop pop;
		// B3: região (estados inteiros) — bloco simplificado do interior.
		Region region;
		Market markets[kMaxProducts];
		// F8: mercados de serviço por setor (ordem de services.json).
		ServiceMarket service_markets[kMaxServiceSectors];
		double service_export_revenue = 0.0;
		double service_government_revenue = 0.0;
		double service_input_cost = 0.0;
		double service_business_profit = 0.0;
		int service_business_count = 0;
		double private_health_cover = 0.0;
		double private_education_cover = 0.0;
		// Tonelagem movimentada no dia anterior (base do B2B de logística).
		double service_tonnage_prev = 0.0;
		// PARTE E / D-116 — derivados do dia (NÃO persistidos; recalculados a
		// cada `phase_power`). `power_industry_factor` limita a produção e o
		// emprego industriais; `power_service_factor`, os serviços;
		// `power_stress` (0..1) entra na insatisfação B7 com peso declarado;
		// `power_cost_industry` é a conta de energia da indústria do dia
		// (XGS), usada no piso de custo da formação de preço.
		double power_price = 0.0;
		double power_served_ratio = 1.0;
		double power_industry_factor = 1.0;
		double power_service_factor = 1.0;
		Money power_cost_industry = Money{};
		double power_cost_per_value = 0.0;
		double power_stress = 0.0;
	};

	// Fases medidas por set_profiling (ordem = ordem do tick).
	enum Phase {
		kPhaseArrival = 0, kPhaseReset, kPhaseDemography, kPhaseLabor,
		kPhaseProduction, kPhaseRaw, kPhaseIncome,
		kPhaseServices, kPhaseTrade,
		kPhaseAccounting, kPhasePrices, kPhaseClamp,
		kPhaseFiscal, kPhaseFx, kPhaseInvariants, kPhaseStatus,
		// Sub-fases do comércio (perfil fino do tick). Medem só dentro da fase
		// `trade`: o custo total de comida/bens e o laço quente (compradores /
		// produto×comprador). O "prep" (índices/grade) sai por subtração.
		kPhaseTradeFood, kPhaseTradeFoodBuyers,
		kPhaseTradeGoods, kPhaseTradeGoodsLoop,
		// Zonas de perfil finas (A2): recortam trechos que hoje caem agregados
		// numa fase só (prólogo, trânsito de chegada e fiscal). Só medição —
		// nenhum efeito no jogo.
		kPhasePrologueSnapshot, kPhasePrologueIndexes, kPhasePrologueOther,
		kPhaseArrivalTransit,
		kPhaseFiscalCityGov, kPhaseFiscalEqualize, kPhaseFiscalGroups,
		// Zonas finas do comércio (A7): preparo, cálculo (paralelo) e liquidação
		// (serial) do comércio de alimento, mais candidatos/ofertas/liquidação
		// dentro do laço de bens. Só medição — nenhum efeito no jogo.
		kPhaseTradeFoodPrep, kPhaseTradeFoodCalc, kPhaseTradeFoodSettle,
		kPhaseTradeGoodsCand, kPhaseTradeGoodsOffers, kPhaseTradeGoodsSettle,
		// R3a: zona propria da camada nacional (antes caia em `trade_goods`).
		kPhaseTradeNational,
		// R4b-1: passada de arbitragem por preco (ultimo passo de `phase_trade`).
		kPhaseTradeArb,
		// R3d: liquidacao dos servicos exportados com comprador real (depois
		// da fase `services`); sem a flag nao executa.
		kPhaseServicesExternal,
		// Zonas de perfil da A6 (cadência): custo dos sistemas candidatos a sair
		// do diário (moradia, solo, prefeitura, decisões de serviço) e do
		// retrato/fase da IA. Só medição — nenhum efeito no jogo.
		kPhaseHousing, kPhaseLandMonth, kPhaseFleetDay, kPhaseServicesDecisions,
		kPhaseAi, kPhaseAiView,
		// B3: economia da região (estados inteiros) — consumo diário, salário
		// semanal e demografia mensal do interior.
		kPhaseRegion,
		// B4: migração (êxodo rural + cidade → cidade na mesma nação).
		kPhaseMigration,
		// B7: insatisfação (medição pura, sem dinheiro/pessoas) no fim do dia.
		kPhaseSocial,
		// B6: patrimônio da região (terra/moradia/anel), cadência mensal.
		kPhaseProperty,
		// G: agricultura sazonal (colheita na janela, plantio/fertilizante,
		// perdas de armazenagem e perecibilidade). Roda depois do reset e antes
		// da produção — a safra entra no estoque do dia.
		kPhaseAgriculture,
		// G2: armazenagem (colheita desviada para o silo da região, liberação
		// gradual ao mercado da cidade-polo pagando acesso, estoque guardado do
		// governo/privado, perdas e manutenção). Roda logo depois da agricultura
		// e antes da produção/comércio.
		kPhaseStorage,
		// C5 (D-112): bolsa de valores (confiança, preço semanal e dividendo
		// mensal). Roda depois do crédito e antes dos invariantes — o retrato do
		// tick e a reversão precisam ver o preço/confiança finais.
		kPhaseStock,
		// C6 (D-114): crise bancaria (confianca, corrida, redesconto,
		// aperto e resolucao). Roda depois da bolsa e antes dos invariantes.
		kPhaseBankCrisis,
		// D-126: reacao deterministica a crise (demissao, credito de giro,
		// liquidacao, hibernacao e leilao). Roda depois do credito bancario e
		// antes dos invariantes; o dinheiro bancario criado no dia entra no
		// `bank_money_today`.
		kPhaseCrisis,
		// PARTE E (D-116): despacho por merito, preco da rede e racionamento.
		// Roda ANTES do trabalho/producao (o fator de servico limita o emprego
		// e a producao do dia). A liquidacao financeira roda depois da
		// contabilidade, quando as firmas ja receberam a receita do dia.
		kPhasePower,
		kPhasePowerSettle,
		// G2 perf rodada 3: dissecação da fase `ai` (só medição). O piso de
		// demanda potencial (G2-B) só toca a view; estas zonas medem onde o
		// custo diário dela realmente cai — aplicação do piso, caches do dia
		// (oferta/exposição), varredura de cada investidor e os forecasts.
		kPhaseAiFloor, kPhaseAiPrepare, kPhaseAiSupplyCache,
		kPhaseAiExposureCache, kPhaseAiGroups, kPhaseAiPrivate,
		kPhaseAiGov, kPhaseAiStorage, kPhaseAiRefinery,
		kPhaseAiLossScan, kPhaseAiForecast,
		// §13 (R6): crédito de safra — desembolso do custeio na janela de
		// plantio (antes da agricultura do dia) e fecho/estorno do não usado.
		kPhaseSeasonalCredit,
		kPhaseCount
	};

	struct Shipment {
		std::string to_city;
		int product = 0;
		double amount = 0.0;
		int arrival_day = 0;
		// F4: frota reservada pelo pedido (liberada na chegada). O combustível
		// já foi debitado no embarque; fica registrado para auditoria/save.
		// F0: cada grau que o trecho queimou (diesel em caminhão/navio,
		// jet_fuel em avião) fica no seu próprio campo.
		std::string fleet_nation;
		double fleet_trucks = 0.0;
		double fleet_ships = 0.0;
		double fleet_planes = 0.0;
		double diesel = 0.0;
		double jet_fuel = 0.0;
		// R8.5 iteracao 3 (rework.fleet_replacement_signal): compra
		// internacional de veiculo pelo pool via canal B2B mundial. Vazio
		// = embarque comum (destino e' o mercado da cidade `to_city`); com
		// id, a chegada entrega os veiculos ao pool dono (nao ao mercado),
		// porque o pool ja' pagou o CIF na liquidacao. Serializado so' quando
		// nao-vazio (OFF/save comum sem chave nova).
		std::string fleet_pool_id;
	};

	// C2b1 (D-104) — estado da POLÍTICA MONETÁRIA de uma moeda: taxa básica
	// (anual; < 0 = nenhuma decisão ainda, resolve no neutro do jogo), M0
	// criado pelo BC por operação contabilizada, carteira de títulos e a
	// leitura (inflação/hiato) que a regra usou. `emission_today` alimenta o
	// invariante de conservação do dia.
	// C2b2 (D-106) - ESTADO CAMBIAL por moeda (save v29). A paridade e a
	// largura da banda salvas mandam; 0/-1 significam "o dado do F5 / o default
	// de jogo" (nunca um numero inventado). `reserves` e a moeda de reserva em
	// unidades de ancora; `funded` falso = fixo/banda ADMINISTRATIVO sem reserva
	// declarada (o F5 ja segurava a taxa sem custo) - a defesa medida so existe
	// com reserva.
	struct FxState {
		double parity = 0.0;
		double band_width = -1.0;
		double reserves = 0.0;
		double conversion_price = 0.0;
		bool funded = false;
		int devaluations = 0;
		int last_event_day = -1;
		// Medicao do dia (nao serializada).
		double intervention_today = 0.0;
		// C2c (D-108) - CESTA resolvida (moeda -> peso, soma 1). Vazia = cesta
		// declarada sem composicao (alvo nao calculado) ou ancora em moeda unica.
		// `basket_source` diz de onde os pesos vieram (nunca fica implicito).
		std::map<std::string, double> basket;
		std::string basket_source;
	};

	// C2c (D-108) - REGIME REAL por moeda (IMF AREAER 2026) e a regra de quem
	// pode muda-lo. Vem de data/definitions/economy/fx_regimes_2026.json pelo
	// carregador GDScript (`set_fx_regimes`); o status publica a fonte.
	struct FxRegimeInfo {
		int regime = 1;                  // central_bank::ExchangeRegime
		std::string anchor;              // moeda-ancora ("" = sem ancora)
		std::string anchor_type = "none";// none | currency | composite
		std::map<std::string, double> basket;  // pesos PUBLICADOS (raro)
		std::string anchor_source;       // onde a ancora esta declarada
		std::string issuer;              // nacao emissora ("" = sem emissor unico)
		bool locked = false;             // moeda de uniao (regra de bloco futura)
		std::string source;              // fonte do regime (AREAER / declaracao)
	};

	// C2b2 (D-106) - evento cambial do status (anel de 64; o contador total de
	// desvalorizacoes e a fonte de "quantas").
	struct FxEvent {
		int day = -1;
		std::string currency;
		std::string type;  // devaluation | reserve_purchase | gold_conversion
		double old_parity = 0.0;
		double new_parity = 0.0;
		double reserves_used = 0.0;
	};

	struct MonetaryState {
		double rate = -1.0;
		double emission = 0.0;
		double securities = 0.0;
		double emission_today = 0.0;
		double inflation_used = 0.0;
		bool has_inflation = false;
		double gap = 0.0;  // hiato de desemprego em pontos percentuais
		int last_day = -1;
		// C2b1 — medição do dia (não vai ao save): taxa que a regra queria e o
		// déficit que o BC viu/ deixou de financiar pelo teto de senhoriagem.
		double target_rate = 0.0;
		double deficit_measured = 0.0;
		double unfunded = 0.0;
	};

	// R3e - Balanco de Pagamentos por nacao/moeda (flag
	// `rework.external.bop`). Convencao declarada (plano §2.6): saldos de
	// financiamento recebidos positivos. Por nacao,
	// `CA + KA + dR + dF = 0`; no mundo, `Sigma_n (CA+KA+dR) + dX = 0`
	// (`dX` = variacao de `foreign_cash` no dia). `fx_private[c]` e o ativo
	// externo privado por MOEDA (fora de `M`), movido so pela defesa cambial.
	//
	// Tudo aqui e' inerte com a flag desligada: nenhum metodo escreve, nenhuma
	// chave vai ao save e o status nao muda. `enabled` e' derivado da flag.
	struct BopState {
		bool enabled = false;
		// Dia em que o estado foi zerado e o dia em que fechou (guarda contra
		// fechamento duplo e contra tick revertido).
		int day = -1;
		int closed_day = -1;
		// Acumulados do run.
		std::map<std::string, double> ca;
		std::map<std::string, double> ka;
		std::map<std::string, double> dr;
		std::map<std::string, double> df;
		// Acumulados por MOEDA (`dr`/`ka` incluem a defesa cambial).
		std::map<std::string, double> ca_currency;
		std::map<std::string, double> ka_currency;
		std::map<std::string, double> dr_currency;
		std::map<std::string, double> df_currency;
		// `settlement_n` (plano §2.6): a perna financeira do comercio/servico/
		// frete REAL entre residentes de nacoes diferentes, liquidada em XGS.
		// Entra TAMBEM no KA (e' conta de capital), e' publicada em separado e
		// e' zero-sum por construcao (cada liquidacao grava +v e -v). E' ela
		// que fecha `CA_n + KA_n + dR_n + dF_n = 0` por nacao.
		std::map<std::string, double> settlement;
		std::map<std::string, double> settlement_day;
		// Conta corrente COMERCIAL medida por moeda, do dia (fontes: os mesmos
		// ledgers `city.export_value/import_value` que a EMA usava, na mesma
		// ordem). A EMA le este bloco (`CA_c` comercial) em vez de varrer as
		// cidades; a captura reproduz a soma legada termo a termo, por isso a
		// trajetoria com a flag ligada e' bit a bit a mesma.
		std::map<std::string, double> ca_trade_exports_day;
		std::map<std::string, double> ca_trade_imports_day;
		std::map<std::string, double> ca_trade_exports;
		std::map<std::string, double> ca_trade_imports;
		// Valores do dia corrente.
		std::map<std::string, double> ca_day;
		std::map<std::string, double> ka_day;
		std::map<std::string, double> dr_day;
		std::map<std::string, double> df_day;
		std::map<std::string, double> ca_currency_day;
		std::map<std::string, double> ka_currency_day;
		std::map<std::string, double> dr_currency_day;
		std::map<std::string, double> df_currency_day;
		// Fluxo do dia por categoria (diagnostico; sinal = variacao de X).
		std::map<std::string, double> flow_day;
		// `foreign_cash` no inicio do dia e a variacao efetiva (X).
		double foreign_start = 0.0;
		double dx_day = 0.0;
		// Identidade do dia: `Sigma_n (ca+ka+dr) + dx` e o espelho
		// `Sigma_n df - dx`. Residuos acima da tolerancia contam violacao.
		double identity_residual = 0.0;
		double mirror_residual = 0.0;
		double max_abs_residual = 0.0;
		int violations = 0;
		bool unclosed = false;
		// Identidade POR NACAO (gate 4 do plano §3.3):
		// `ca_n + ka_n + dr_n + df_n = 0` (o `settlement_n` ja' dentro do ka_n).
		// A tolerancia e' por nacao, `1e-3 + 1e-12 * bruto_n`, a mesma forma do
		// mundo; residuo acima dela conta violacao (`nation_violations`).
		double nation_residual_day = 0.0;      // max |residuo| do dia
		std::string nation_residual_worst;     // nacao do pior residuo
		double max_abs_nation_residual = 0.0;  // max do run
		int nation_violations = 0;
		// Componentes de reserva do dia: financiamento da defesa (+ = reserva
		// vendida) e o swap de ouro do `gold_convert` (memo, liquido 0).
		double reserves_financing_day = 0.0;
		double gold_swap_day = 0.0;
		// Ativo externo privado por moeda (unidades da ancora), fora de `M`.
		std::map<std::string, double> fx_private;
		// Piso fisico: quando 7b (apreciacao) vende mais divisa do que o setor
		// privado detem, o estoque para em 0 e a diferenca e' DECLARADA aqui
		// (nao vira passivo negativo silencioso). `dR`/`KA` seguem o movimento
		// real da reserva (o gate 5 nao muda).
		std::map<std::string, double> fx_private_shortfall;
		std::map<std::string, double> fx_private_shortfall_day;

		void reset_day() {
			ca_day.clear();
			ka_day.clear();
			dr_day.clear();
			df_day.clear();
			ca_currency_day.clear();
			ka_currency_day.clear();
			dr_currency_day.clear();
			df_currency_day.clear();
			settlement_day.clear();
			ca_trade_exports_day.clear();
			ca_trade_imports_day.clear();
			flow_day.clear();
			fx_private_shortfall_day.clear();
			foreign_start = 0.0;
			dx_day = 0.0;
			identity_residual = 0.0;
			mirror_residual = 0.0;
			nation_residual_day = 0.0;
			nation_residual_worst.clear();
			reserves_financing_day = 0.0;
			gold_swap_day = 0.0;
			unclosed = false;
			closed_day = -1;
		}
		void reset_all() {
			const bool keep = enabled;
			*this = BopState{};
			enabled = keep;
		}
		void add(std::map<std::string, double>& total,
				std::map<std::string, double>& day,
				const std::string& key, double value) {
			if (!enabled || value == 0.0 || key.empty()) {
				return;
			}
			total[key] += value;
			day[key] += value;
		}
		void note_ca(const std::string& nation, double value) {
			add(ca, ca_day, nation, value);
		}
		void note_ka(const std::string& nation, double value) {
			add(ka, ka_day, nation, value);
		}
		void note_dr(const std::string& nation, double value) {
			add(dr, dr_day, nation, value);
		}
		void note_df(const std::string& nation, double value) {
			add(df, df_day, nation, value);
		}
		// Perna financeira de uma liquidacao REAL entre nacoes (XGS): entra no
		// `settlement_n` (publicado) e no `ka_n`, fechando a identidade por
		// nacao. Cada par de `note_ca` grava `+v` no vendedor e `-v` no
		// comprador, entao `Sigma_n settlement_n = 0` por construcao.
		void note_settlement(const std::string& nation, double value) {
			add(settlement, settlement_day, nation, value);
			add(ka, ka_day, nation, value);
		}
		void note_currency_dr(const std::string& currency, double value) {
			if (!enabled || value == 0.0 || currency.empty()) {
				return;
			}
			// So o dia: `close_day` soma o dia (nacao + moeda) aos totais.
			dr_currency_day[currency] += value;
		}
		void note_currency_ka(const std::string& currency, double value) {
			if (!enabled || value == 0.0 || currency.empty()) {
				return;
			}
			ka_currency_day[currency] += value;
		}
		// Registra um fluxo que move `foreign_cash`. `x_delta` e' a variacao de
		// X (sinal de `foreign_cash`); `ca`/`ka` sao as contrapartidas e
		// `dF = x_delta` (mirror `Sigma dF = dX`).
		void note_x(const std::string& nation, const std::string& category,
				double x_delta, double ca_value, double ka_value) {
			if (!enabled || x_delta == 0.0) {
				return;
			}
			note_ca(nation, ca_value);
			note_ka(nation, ka_value);
			note_df(nation, x_delta);
			flow_day[category] += x_delta;
		}
	};

	// Retrato do estado demo para reverter um tick que viole um invariante.
	struct Snapshot {
		std::vector<City> cities;
		std::vector<Building> buildings;
		std::vector<ConstructionProject> construction_projects;
		std::vector<ServiceBusiness> service_businesses;
		std::vector<ServiceAggregate> service_aggregates;
		int next_service_business_id = 1;
		int service_bankruptcies = 0;
		std::vector<Shipment> transit;
		std::unordered_map<std::string, Fleet> fleets;
		// R8.1: pools de frota com dono (vazio com a flag OFF).
		std::vector<FleetEntity> fleet_pools;
		// R8.2 etapa 1: acumulador do mundo de frete pago ao dono (medicao).
		Money fleet_freight_paid_total = Money{};
		// F9: estado dos grupos (caixa + lucro por anfitrião), confiança das
		// nações e fluxos acumulados — desfazer um tick corrompido também
		// desfaz a distribuição de lucro e a repatriação.
		std::vector<Group> groups;
		std::unordered_map<std::string, double> confidence;
		std::unordered_map<std::string, GroupFlow> group_flows;
		std::vector<Currency> currencies;
		// §19 (W2): solo e prefeitura. A prefeitura move área/capacidade do solo
		// (obra concluída) e o próprio caixa; desfazer o tick desfaz isso.
		std::vector<CityLand> land;
		std::vector<CityGov> city_gov;
		// R7.3 (D-154): estoque/contratos de moradia. O serviço hipotecário
		// (`bank_period.cpp`) altera `CityHousingLoan.principal/arrears` junto
		// com o banco; reverter o dia tem de devolver o `housing` junto ou o
		// `balance::ledger` acusa descasamento de claims.
		std::vector<CityHousing> housing;
		// G2: armazéns agregados (reserva do governo + estoque privado). A
		// reversão de um tick corrompido também desfaz compra/liberação/colheita.
		std::vector<StorageSite> storage_sites;
		// C2b1 (D-104): política monetária e emissão. Reverter um tick tem de
		// desfazer o M0 criado e a dívida pública que nasceu dele, e devolver a
		// janela do déficit (`gov_cash_open` é medição de runtime, mas tem de
		// voltar com o mundo reverted).
		std::map<std::string, MonetaryState> monetary;
		std::map<std::string, Money> gov_bonds;
		// C6 (D-114): títulos do resgate sem BC em poder do exterior. Reverter
		// um tick tem de desfazer o título junto com o caixa que o pagou.
		std::map<std::string, double> external_bonds;
		std::map<std::string, double> gov_cash_open;
		// R1b: saldo do Tesouro por nacao (dinheiro do mundo; reverter um tick
		// tem de desfazer a arrecadacao e o gasto publico junto).
		std::map<std::string, Money> nation_treasury;
		// R1b: acumulados desde o inicio. São medição, mas a conservação do
		// dia só vale se um tick revertido também desfizer os acumulados.
		double treasury_collected_total = 0.0;
		double treasury_spent_total = 0.0;
		// C2b2 (D-106): reservas/paridade/eventos. Reverter um tick tem de
		// desfazer a intervenção e a desvalorização do dia junto com o caixa.
		std::map<std::string, FxState> fx;
		std::vector<FxEvent> fx_events;
		// C3 (D-107): desfazer um tick tem de desfazer o empréstimo, o juro, o
		// pagamento e o calote junto com o caixa que eles moveram.
		std::map<std::string, Bank> banks;
		// C6 (D-114): fundo de seguro e eventos do dia. Reverter um tick tem de
		// desfazer premio/pagamento do fundo e os eventos registrados.
		std::map<std::string, DepositInsurance> deposit_insurance;
		std::vector<BankCrisisEvent> bank_crisis_events;
		int bank_crisis_events_total = 0;
		// C5 (D-112): bolsa por nação e papéis listados. A valorização não move
		// caixa; o dividendo move (soma zero). Reverter um tick corrompido tem
		// de desfazer preço, confiança e dividendo.
		std::map<std::string, StockExchange> stock_exchanges;
		std::map<std::string, StockTicker> stock_tickers;
		// PARTE E (D-116): parque, rede, racionamento e caixa do setor elétrico.
		// A liquidação move caixa de consumidores, geradores e governo; reverter
		// um tick tem de desfazer tudo isso junto com o estado da rede.
		std::vector<PowerCityState> power_cities;
		std::vector<PowerPlant> power_plants;
		std::map<std::string, PowerGridState> power_grids;
		// E5 (D-117): linhas entre redes nacionais (ano-base + obras). Vetor
		// ordenado por (a, b) no seed; obras novas entram no fim.
		std::vector<InterconnectState> interconnects;
		bool power_interconnects_ready = false;
		// B6: caixa do setor eletrico em ticks (1e-4).
		Money power_cash = Money{};
		// R1c (QA t177): diagnostico do dia (perda nao paga do setor); revertido
		// junto com o tick, como o caixa do setor.
		double power_cost_unpaid = 0.0;
		// Usinas privadas: o caixa da empresa de energia e' dinheiro do mundo
		// (mesmo tratamento de `groups`); reverter um tick tem de devolver o
		// caixa, a receita/custo e o acumulado de dividendos do Tesouro. Sem
		// isto o tick revertido deixava o cash criado no dia (QA t150: drift
		// de 151 k/dia no dia 3 da sonda private_plants).
		std::vector<EnergyCompany> energy_companies;
		double treasury_dividend_total = 0.0;
		double emission_today = 0.0;
		Money transport_cash = Money{};
		Money foreign_cash = Money{};
		Money construction_cash = Money{};
		// R3e: o BoP acompanha X/reservas/fx_private; um tick revertido
		// tambem desfaz as linhas do dia.
		BopState bop;
		// QA t155: o dinheiro bancario registrado do dia e os contadores do
		// canal B2B tambem sao estado do tick. Sem eles no retrato, um dia
		// revertido voltava com `bank_money_today`/janelas do attempt que
		// falhou e o attempt seguinte partia de outro estado: o drift crescia
		// a cada retry em vez de repetir o mesmo valor.
		double bank_money_today = 0.0;
		std::vector<Port> ports;
		std::vector<double> b2b_demand_t;
		std::vector<double> b2b_posted_t;
		std::vector<double> b2b_matched_national_t;
		std::vector<double> b2b_matched_world_t;
		std::vector<double> b2b_matched_value;
		std::vector<double> b2b_matched_value_national;
		std::vector<double> b2b_matched_value_world;
		std::vector<double> b2b_matched_fob_national;
		std::vector<double> b2b_matched_fob_world;
		std::vector<double> b2b_matched_freight_national;
		std::vector<double> b2b_matched_freight_world;
		std::vector<double> b2b_posted_window;
		std::vector<double> b2b_matched_window;
		int b2b_window_cover = 0;
		int b2b_window_pos = 0;
		int b2b_window_filled = 0;
		std::map<std::string, std::vector<double>> agri_posted_window;
		std::map<std::string, std::vector<double>> agri_consumed_window;
		int agri_window_pos = 0;
		int agri_window_filled = 0;
		int agri_window_day = -1;
		std::vector<double> b2b_blocked_port_t;
		std::vector<double> b2b_blocked_cash_t;
		std::vector<double> b2b_blocked_cash_value;
		std::vector<double> b2b_blocked_fleet_t;
		std::vector<double> b2b_import_residual_t;
		std::vector<double> b2b_blocked_cash_city_t;
		std::vector<double> b2b_blocked_cash_city_value;
		// Estado runtime do contrato B2B (marcadores do dia, lotes por
		// comprador, adiantamento de combustivel e retrato de ontem). Vive no
		// SimCore, mas e' mutado pelo tick e precisa voltar junto no restore.
		int b2b_counter_day = -1;
		bool b2b_national_done = false;
		bool b2b_world_done = false;
		std::vector<double> b2b_contract_room_day;
		std::vector<double> b2b_contract_delivered_day;
		std::vector<double> b2b_contract_paid_day;
		std::vector<double> b2b_contract_price_day;
		std::vector<double> b2b_contract_cash_blocked_day;
		std::vector<double> b2b_contract_port_blocked_day;
		std::vector<double> b2b_contract_fleet_blocked_day;
		std::vector<double> plant_fuel_prepaid_day;
		std::vector<double> b2b_prev_matched_t;
		std::vector<double> b2b_prev_posted_t;
		// B2: estado do dia do teto por cais (marcadores + reserva/bloqueio).
		int port_food_reserve_day = -1;
		int port_budget_day = -1;
		std::vector<double> port_food_reserve;
		std::map<std::string, double> port_blocked_by_nation;
		double produced[kMaxProducts] = {};
		double consumed_total[kMaxProducts] = {};
		double produced_today[kMaxProducts] = {};
		double consumed_today[kMaxProducts] = {};
		// §13 (R6): contadores do crédito de safra são estado do tick (o
		// desembolso/estorno mexe neles); reverter o dia devolve tudo.
		Money seasonal_credit_granted = Money{};
		Money seasonal_credit_refunded = Money{};
		Money seasonal_credit_repaid = Money{};
		int seasonal_credit_count = 0;
		int seasonal_credit_defaults = 0;
		int seasonal_credit_day = -1;
		std::map<std::string, int> seasonal_credit_per_nation_today;
		std::map<std::string, int> seasonal_credit_refused;
		int day = 0;
	};

} // namespace ogs
