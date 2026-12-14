// Módulo de domínio: construção como projeto físico (§15, 2026-11-16).
// Toda obra (fábrica, mina, fazenda, expansão) vira um cronograma de materiais
// + mão de obra do setor de construção, com prazo e dono (state/private/grupo
// F9). O pagamento sai do dono conforme avança; sem material a obra PARA (não
// falha). Ao concluir, o prédio entra em operação (ou a expansão soma
// capacidade). C++ puro (STL via sim_core.h), sem godot_cpp.
#include "../../sim_core.h"

#include "../../construction.h"
#include "../../efficiency.h"
#include "../../housing.h"
#include "../power/power.h"
#include "../../storage.h"
#include "../../sim_constants.h"
#include "../../urban_land.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace {
// Segurança numérica: nada de NaN/Inf no estado nem nos outputs.
inline double safe_nonneg(double v) {
	return std::isfinite(v) ? std::max(0.0, v) : 0.0;
}
} // namespace

namespace ogs {

int SimCore::project_index(const std::string& building_id) const {
	for (std::size_t index = 0; index < ws_.construction_projects.size(); ++index) {
		if (ws_.construction_projects[index].building_id == building_id) {
			return static_cast<int>(index);
		}
	}
	return -1;
}

void SimCore::mark_project_strategic(const std::string& building_id) {
	for (ConstructionProject& project : ws_.construction_projects) {
		if (project.building_id == building_id) {
			project.strategic = true;
			return;
		}
	}
}

// Parcela de TERRA de uma obra: o que o dono paga à prefeitura pelo uso do
// solo ocupado (land_price da zona × área). É uma FATIA do `total_cost`, não
// um custo extra. Sem preço de terra na cidade/zona devolve 0 (ausência
// explícita — não se inventa preço).
double SimCore::project_land_cost(
		const ConstructionProject& project) const {
	// URBAN_INFRA: a obra É a abertura do solo (a prefeitura paga a
	// infraestrutura, não o lote) — sem parcela de terra.
	if (project.kind == CONSTRUCTION_URBAN_INFRA
			|| project.urban_action != urban_land::URBAN_NONE) {
		return 0.0;
	}
	// PARTE E (D-116): usina e linha ficam no interior/rede, não ocupam lote
	// urbano — sem parcela de terra municipal.
	if (project.kind == CONSTRUCTION_POWER_PLANT
			|| project.kind == CONSTRUCTION_POWER_LINE
			|| project.kind == CONSTRUCTION_INTERCONNECT) {
		return 0.0;
	}
	const City* city = find_city(project.city);
	if (city == nullptr) {
		return 0.0;
	}
	const std::size_t city_index =
		static_cast<std::size_t>(city - ws_.cities.data());
	if (city_index >= ws_.land.size() || city_index >= ws_.city_gov.size()) {
		// Solo não carregado (cenário sintético/save antigo) ou prefeitura
		// ausente: sem preço e sem destino para a terra — ausência explícita.
		return 0.0;
	}
	const CityLand& land = ws_.land[city_index];
	const double budget = std::max(0.0,
		port_to_double(project.total_cost));
	double area_m2 = 0.0;
	double price_per_m2 = 0.0;
	if (project.kind == CONSTRUCTION_HOUSING) {
		// Moradia: as unidades entregues ocupam a área do padrão residencial
		// (m² por unidade da densidade/padrão do projeto).
		const int density = std::clamp(
			project.housing_density, 0, DENSITY_COUNT - 1);
		const int tier = std::clamp(project.housing_tier, 0, TIER_COUNT - 1);
		area_m2 = std::max(0.0, project.housing_units)
			* kUrbanUnitM2[density][tier]
			/ std::max(1.0, kUrbanFar[density]);
		price_per_m2 = std::max(0.0, land.land_price[ZONE_RES]);
	} else {
		// Prédio econômico URBANO (receita industrial ou fábrica legada com
		// insumo declarado) e a expansão de um deles: a planta ocupa a zona
		// industrial, m² por vaga. Fazenda/mina (extração primária, solo rural,
		// sem zona) não paga terra.
		const bool urban_factory = project.recipe >= 0
			|| project.input_product >= 0;
		if (!urban_factory) {
			return 0.0;
		}
		area_m2 = std::max(0.0, project.jobs) * kUrbanFactoryM2PerWorker;
		price_per_m2 = std::max(0.0, land.land_price[ZONE_IND]);
	}
	if (area_m2 <= 0.0 || price_per_m2 <= 0.0) {
		return 0.0;
	}
	double cost = area_m2 * price_per_m2;
	if (project.kind == CONSTRUCTION_HOUSING) {
		// Moradia (Q-015, integração): a parcela de terreno é a MESMA que entra
		// no custo da unidade (`build_cost_unit`): lote = m² ÷ FAR, limitado a
		// kHousingLandShareMax do valor. As duas contas precisam bater, ou a
		// terra creditada à prefeitura volta a comer o orçamento inteiro.
		cost = std::min(cost, kHousingLandShareMax * budget);
	} else {
		// Prédio econômico: a terra fica limitada a uma fração do orçamento,
		// para o material + mão de obra ficarem com o resto.
		cost = std::min(cost, kConstructionLandShareMax * budget);
	}
	// A terra é uma fatia: nunca mais que o orçamento do dono.
	cost = std::min(cost, budget);
	return std::isfinite(cost) ? std::max(0.0, cost) : 0.0;
}

// Calcula materiais (receita de obra), prazo e parcela de mão de obra, e
// empilha o projeto. A ordem dos materiais segue a tabela de
// construction.h; bens ausentes do catálogo são pulados (não bloqueiam).
void SimCore::add_construction_project(ConstructionProject& project) {
	const bool factory = project.recipe >= 0;
	const construction::MaterialSpec* specs = nullptr;
	const int spec_count = factory ? construction::factory_materials(specs)
		: construction::base_materials(specs);

	project.material_count = 0;
	// Terra: parcela do orçamento que vai para a prefeitura pelo uso do solo.
	// O dono já debitou o `total_cost` inteiro no ponto de criação; aqui a
	// terra é creditada no caixa municipal e sai do fundo reservado. Dinheiro
	// conservado (prefeitura + reserved). B3: quantiza a terra UMA vez e usa o
	// MESMO valor no caixa municipal e no fundo reservado.
	project.land_cost = project_land_cost(project);
	const Money land_ticks = port_to_money_bounded(project.land_cost,
		port_to_double(project.total_cost));
	project.land_cost = port_to_double(land_ticks);
	project.reserved = project.total_cost - land_ticks;
	{
		City* land_city = find_city(project.city);
		if (land_city != nullptr && land_ticks.ticks > 0) {
			const std::size_t land_index =
				static_cast<std::size_t>(land_city - ws_.cities.data());
			if (land_index < ws_.city_gov.size()) {
				// D-139 (leva 2): o MESMO `Money` da terra vai ao caixa.
				ws_.city_gov[land_index].cash += land_ticks;
			}
		}
	}
	const double build_cost = port_to_double(project.reserved);
	// Parcela MATERIAL do orçamento: a moradia (§19 W3) consome mais material
	// por unidade que um prédio econômico (kHousingMaterialShare).
	const double material_share = project.kind == CONSTRUCTION_HOUSING
		? kHousingMaterialShare : kConstructionMaterialShare;
	for (int slot = 0; slot < spec_count; ++slot) {
		const int product = product_index(specs[slot].good);
		if (product < 0) {
			continue;  // bem ausente do catálogo: a obra não exige
		}
		const double base = base_price(product);
		if (base <= 1e-9) {
			continue;
		}
		const int m = project.material_count;
		project.materials[m] = product;
		// Quantidade contratada no preço-base (contrato de obra declarado):
		// peso × material_share × build_cost ÷ base_price.
		project.material_qty[m] = specs[slot].weight
			* material_share * build_cost
			/ base;
		project.material_delivered[m] = 0.0;
		++project.material_count;
	}
	project.labor_cost_total = port_to_money(
		(1.0 - material_share) * build_cost);
	if (project.deepen_stage >= 0) {
		// D-086: o aprofundamento tem prazo próprio (90 dias + 30 por estágio
		// aberto), independente da escala de tamanho da obra nova.
		project.duration_days = kMineDeepenBaseDays
			+ kMineDeepenDaysPerStage * project.deepen_stage;
	} else if (project.kind == CONSTRUCTION_REGION_INFRA) {
		// B5: obra de infra da região — prazo declarado, independente do tamanho.
		project.duration_days = std::max(1, kInfraBuildDays);
	} else if (project.kind == CONSTRUCTION_HOUSING) {
		// Moradia (§19 W3): prazo declarado, sem escala por tamanho (é a
		// mesma obra de unidades do W3, agora na fila única).
		project.duration_days = std::max(1, kHousingBuildDays);
	} else if (project.kind == CONSTRUCTION_STORAGE) {
		// G2: armazém tem prazo declarado (kStorageBuildDays), independente do
		// tamanho do lote de capacidade.
		project.duration_days = std::max(1, kStorageBuildDays);
	} else if (project.kind == CONSTRUCTION_POWER_PLANT
			|| project.kind == CONSTRUCTION_POWER_LINE
			|| project.kind == CONSTRUCTION_INTERCONNECT) {
		// PARTE E (D-116): prazo declarado do parâmetro de energia (o valor
		// já veio do construtor da obra; guarda de sanidade só).
		project.duration_days = std::max(1, project.duration_days);
	} else {
		// Duração por tipo + escala pelo tamanho (§15). Comida (fazenda da cesta) é
		// rápida para não travar a oferta alimentar; mina (primária com jazida) é
		// média; fábrica (receita) é pesada. O tamanho (capacidade em t/dia) escala
		// o prazo com fator logarítmico limitado — estimativa declarada.
		const bool is_food = project.recipe < 0 && project.input_product < 0
			&& food_calories(project.output_product) > 0.0;
		City* project_city = find_city(project.city);
		const bool is_mine = !factory && !is_food && project_city != nullptr
			&& project.output_product >= 0
			&& project_city->deposits[project.output_product].tracked;
		double base_days = static_cast<double>(kConstructionPrimaryDays);
		if (factory) {
			base_days = static_cast<double>(kConstructionFactoryDays);
			// G1: a receita pode declarar o próprio prazo de obra
			// (`construction_days`); 0/ausente mantém a tabela atual.
			if (project.recipe >= 0
					&& project.recipe < static_cast<int>(ws_.recipes.size())) {
				const Recipe& project_recipe =
					ws_.recipes[static_cast<std::size_t>(project.recipe)];
				if (project_recipe.construction_days > 0) {
					base_days = static_cast<double>(
						project_recipe.construction_days);
				}
			}
		} else if (is_food) {
			base_days = static_cast<double>(kConstructionFoodDays);
		} else if (is_mine) {
			base_days = static_cast<double>(kConstructionMineDays);
		}
		const double size_ratio = std::max(1.0, project.capacity)
			/ kConstructionSizeReference;
		const double size_scale = std::clamp(
			1.0 + kConstructionSizeLogScale * std::log2(size_ratio),
			kConstructionSizeScaleMin, kConstructionSizeScaleMax);
		project.duration_days = std::max(1,
			static_cast<int>(std::llround(base_days * size_scale)));
	}
	project.days_elapsed = 0;
	project.paid = Money{};
	project.labor_paid = Money{};
	project.paused = false;
	project.pause_reason.clear();
	project.created_day = ws_.day;
	ws_.construction_projects.push_back(project);
}

namespace {
// §15/D-086 — saldo NÃO gasto do fundo reservado de uma obra que sai da fila.
// O dono debitou o orçamento inteiro na abertura e a obra pagou material/mão de
// obra conforme avançou; o que sobrar (preços de material abaixo do contrato,
// obra que perdeu o alvo) volta ao dono. Sem isso o capital reservado evaporava
// com a remoção do projeto (dinheiro não conservado).
void refund_project_reserved(WorldState& ws, const ConstructionProject& p) {
	// B3: o fundo reservado e' Money; devolve exatamente esse valor (quem
	// recebe credita o mesmo numero, sem segunda quantizacao).
	const Money refund = p.reserved.ticks < 0 ? Money{} : p.reserved;
	if (refund.ticks <= 0) {
		return;
	}
	const double amount = port_to_double(refund);
	City* owner_city = nullptr;
	for (City& city : ws.cities) {
		if (city.id == p.city) {
			owner_city = &city;
			break;
		}
	}
	if (p.owner == "state") {
		if (owner_city != nullptr) {
			// D-139 (leva 2): o MESMO `Money` reservado volta ao contador.
			owner_city->government_budget += refund;
		} else {
			// BORDA: o vaso recebe o MESMO `Money` (sem re-quantizar).
			ws.construction_cash += refund;
		}
		return;
	}
	if (p.owner == "private") {
		if (owner_city != nullptr) {
			owner_city->firm_receive(amount);
		} else {
			ws.construction_cash += refund;
		}
		return;
	}
	// Grupo F9: `national:<g>` / `foreign:<g>@<nação>`.
	std::string group_id = p.owner;
	const std::string national = "national:";
	const std::string foreign = "foreign:";
	if (group_id.rfind(national, 0) == 0) {
		group_id = group_id.substr(national.size());
	} else if (group_id.rfind(foreign, 0) == 0) {
		group_id = group_id.substr(foreign.size());
		const std::size_t at = group_id.find('@');
		if (at != std::string::npos) {
			group_id = group_id.substr(0, at);
		}
	} else {
		group_id.clear();
	}
	for (Group& group : ws.groups) {
		if (!group_id.empty() && group.id == group_id) {
			group.cash += refund;
			return;
		}
	}
	// Dono não localizado: o saldo fica no setor de construção (dinheiro do
	// mundo), nunca desaparece.
	ws.construction_cash += refund;
}

// Materializa o prédio de uma obra concluída (ou soma capacidade numa expansão).
// O dinheiro já foi pago ao longo da obra; aqui só entra a operação.
void complete_project(WorldState& ws, const ConstructionProject& p) {
	// O saldo não gasto do fundo volta ao dono (conservação entre o débito na
	// abertura e a remoção do projeto).
	refund_project_reserved(ws, p);
	// HOUSING (§19 W3 / fatia A2): a obra entrega UNIDADES de moradia ao
	// estoque da cidade e à posse do dono — não materializa prédio.
	if (p.kind == CONSTRUCTION_HOUSING) {
		housing::apply_completed_project(ws, p);
		return;
	}
	// §19 W1: obra de infraestrutura urbana altera o solo (área/densidade/infra)
	// em vez de materializar prédio.
	if (p.kind == CONSTRUCTION_URBAN_INFRA
			|| p.urban_action != urban_land::URBAN_NONE) {
		urban_land::apply_completed_project(ws, p);
		return;
	}
	// G2: obra de ARMAZÉM — soma capacidade ao site agregado do dono (governo
	// ou privado). Não materializa prédio.
	if (p.kind == CONSTRUCTION_STORAGE) {
		apply_completed_storage_project(ws, p);
		return;
	}
	// B5: obra de infra da região — sobe UM nível do tipo (estrada/energia/
	// água) na região da cidade. Não materializa prédio.
	if (p.kind == CONSTRUCTION_REGION_INFRA) {
		for (City& city : ws.cities) {
			if (city.id == p.city) {
				SimCore::infra_level_up(city.region, p.infra_type);
				break;
			}
		}
		return;
	}
	// PARTE E (D-116): obra de energia — a usina entra no parque da cidade ou
	// a linha MUDA o estado de conexão para conectada (capacidade nova).
	if (p.kind == CONSTRUCTION_POWER_PLANT
			|| p.kind == CONSTRUCTION_POWER_LINE) {
		if (ws.power_cities.size() != ws.cities.size()) {
			ws.power_cities.resize(ws.cities.size());
		}
		for (std::size_t index = 0; index < ws.cities.size(); ++index) {
			if (ws.cities[index].id != p.city) {
				continue;
			}
			PowerCityState& state = ws.power_cities[index];
			state.has_data = true;
			if (p.kind == CONSTRUCTION_POWER_PLANT) {
				// D-122: a usina nova nasce com o CF de sítio (potencial local
				// com teto e penalidade) — mesma função do hook instantâneo.
				apply_power_plant_project(ws, p);
				return;
			}
			state.connection = POWER_CONNECTED;
			state.line_mw = std::max(state.line_mw, p.power_mw);
			break;
		}
		after_load(ws);
		return;
	}
	// E5 (D-117): interconexão entre redes nacionais — soma capacidade ao par
	// (obra nova de um par que já existe) ou cria a linha. O dinheiro já saiu
	// do dono na abertura; aqui só entra a capacidade.
	if (p.kind == CONSTRUCTION_INTERCONNECT) {
		bool found = false;
		for (InterconnectState& line : ws.interconnects) {
			if (line.a == p.power_nation_a && line.b == p.power_nation_b) {
				line.capacity_mw += std::max(0.0, p.power_mw);
				found = true;
				break;
			}
		}
		if (!found && !p.power_nation_a.empty() && !p.power_nation_b.empty()) {
			InterconnectState line;
			line.a = p.power_nation_a;
			line.b = p.power_nation_b;
			line.capacity_mw = std::max(0.0, p.power_mw);
			line.built_day = ws.day;
			line.initial = false;
			ws.interconnects.push_back(line);
		}
		ws.power_interconnects_ready = true;
		return;
	}
	if (p.expand_existing) {
		for (Building& building : ws.buildings) {
			if (building.id == p.building_id && building.city == p.city) {
				const double old_capacity = std::max(1e-9, building.capacity);
				building.capacity += std::max(0.0, p.capacity);
				// FB b2: a expansão industrial soma também vagas/opex na mesma
				// proporção e repõe a rampa de 90 d. Só o projeto criado pelo
				// canal (`industry_expansion`) faz isso; OFF nem chega aqui.
				if (p.industry_expansion) {
					building.jobs += std::max(0.0, p.jobs);
					building.opex += port_to_money(std::max(0.0, p.opex));
					building.ramp_days = std::max(building.ramp_days, kRampDays);
					for (City& city : ws.cities) {
						if (city.id == p.city) {
							++city.industry_investment_completed;
							break;
						}
					}
				}
				// D-086: aprofundamento — abre o estágio novo na MESMA mina, usando
				// a reserva de REFERÊNCIA da jazida (não o saldo restante), e volta
				// a produzir 100% enquanto ela durar. A folha/opex sobem na mesma
				// proporção da capacidade (a mina reaberta volta a operar cheia).
				if (p.deepen_stage >= 0) {
					for (City& city : ws.cities) {
						if (city.id != p.city) {
							continue;
						}
						SimCore::set_mine_stage(city, building, p.deepen_stage);
						const double scale = building.capacity / old_capacity;
						building.jobs *= scale;
						building.opex = port_to_money(
							port_to_double(building.opex) * scale);
						building.loss_days = 0;
						break;
					}
				}
				return;
			}
		}
		// O alvo sumiu (ex.: faliu durante a obra): a expansão se perde. O
		// dinheiro já saiu do dono e foi pago a material/serviço — conservado.
		return;
	}
	Building building;
	building.id = p.building_id;
	building.city = p.city;
	building.kind = 0;
	building.resource = p.resource;
	building.owner = p.owner;
	building.input_product = p.input_product;
	building.output_product = p.output_product;
	building.recipe = p.recipe;
	building.capacity = std::max(0.0, p.capacity);
	building.input_per_output = p.input_per_output;
	building.capital_per_capacity = p.capacity > 0.0
		? std::max(1.0, port_to_double(p.total_cost) / p.capacity)
		: kCapitalPerCapacity;
	building.jobs = std::max(0.0, p.jobs);
	building.wage = std::max(0.0, p.wage);
	building.opex = port_to_money(std::max(0.0, p.opex));
	for (int level = 0; level < kEducationLevels; ++level) {
		building.education_mix[level] = p.education_mix[level];
	}
	building.local_share = std::clamp(p.local_share, 0.0, 1.0);
	building.partner_group = p.partner_group;
	building.strategic = p.strategic;
	// D-125: prédio concluído nasce na eficiência inicial da classe; a curva
	// substitui a rampa antiga de `output_scale` (não são duas penalidades).
	for (City& city : ws.cities) {
		if (city.id == building.city) {
			eff::init_new(ws, city, building);
			break;
		}
	}
	// Carência de falência (empresa nova real, §15): a planta construída não é
	// avaliada por prejuízo durante os primeiros kRampDays de operação — o
	// capital da obra é investimento, não prejuízo operacional.
	building.ramp_days = kRampDays;
	// D-086: mina concluída abre o estágio 0 (fatia da reserva da jazida).
	for (City& city : ws.cities) {
		if (city.id == building.city) {
			if (SimCore::is_mine_building(city, building)) {
				SimCore::set_mine_stage(city, building, 0);
			}
			break;
		}
	}
	ws.buildings.push_back(building);
}
} // namespace

// Avança as obras do dia, na ordem de criação (determinístico). Por cidade há
// um orçamento diário de obra (trabalhadores do setor de construção ×
// produtividade); cada projeto consome materiais do mercado local, paga o dono
// conforme avança e conclui quando o prazo fecha.
void SimCore::tick_construction() {
	if (ws_.construction_projects.empty()) {
		return;
	}

	// Capacidade diária por cidade (XGS/dia): sector_workers[1] é
	// indústria/mineração/construção (F9), o espelho mais próximo do setor de
	// construção. Piso declarado evita travar cidade só-agrícola ou no 1º dia
	// (sector_workers ainda 0).
	std::vector<double> capacity(ws_.cities.size(), 0.0);
	for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
		const double workers = std::max(kConstructionWorkerFloor,
			ws_.cities[index].sector_workers[1]);
		capacity[index] = workers * kConstructionValuePerWorkerDay;
	}

	std::vector<std::size_t> completed;
	for (std::size_t index = 0; index < ws_.construction_projects.size(); ++index) {
		ConstructionProject& project = ws_.construction_projects[index];
		project.paused = false;
		project.pause_reason.clear();

		City* city = find_city(project.city);
		if (city == nullptr) {
			// Cidade sumiu (não deveria): descarta a obra devolvendo o fundo ao
			// setor de construção (dinheiro conservado).
			ws_.construction_cash += project.reserved.ticks < 0
				? Money{} : project.reserved;
			completed.push_back(index);
			continue;
		}
		const std::size_t city_index =
			static_cast<std::size_t>(city - ws_.cities.data());

		// Necessidades diárias de material (taxa constante: completa no prazo).
		double day_material_cost = 0.0;
		double need[kMaxConstructionMaterials] = {};
		bool short_material = false;
		for (int m = 0; m < project.material_count; ++m) {
			const int product = project.materials[m];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			need[m] = project.material_qty[m]
				/ std::max(1, project.duration_days);
			Market& market = city->markets[product];
			if (market.stock + 1e-9 < need[m]) {
				short_material = true;
				project.pause_reason = std::string("sem material: ")
					+ product_name(product);
				break;
			}
			day_material_cost += need[m]
				* std::max(1e-9, market.price);
		}
		if (short_material) {
			project.paused = true;
			continue;
		}
		// Parcela de mão de obra (serviço de construção) do dia.
		const double day_labor_cost = port_to_double(project.labor_cost_total)
			/ std::max(1, project.duration_days);
		const double total_out_units = day_material_cost + day_labor_cost;

		// Capacidade do setor de construção da cidade.
		if (city_index < capacity.size()
				&& capacity[city_index] + 1e-9 < total_out_units) {
			project.paused = true;
			project.pause_reason = "sem capacidade de construção";
			continue;
		}

		// O capital da obra já está RESERVADO no início (investimento, §15): a
		// obra paga material/serviço do fundo reservado e NÃO pausa por
		// liquidez temporária do dono (que já comprometeu o custo no limite de
		// comprometimento). Sem material ela ainda para; sem reserva (save
		// antigo/estado raro) cai no comportamento anterior (pausa).
		if (port_to_double(project.reserved) + 1e-9 < total_out_units) {
			project.paused = true;
			project.pause_reason = "reserva de obra esgotada";
			continue;
		}

		// Avança: debita o fundo reservado, compra materiais do mercado e paga
		// o serviço de construção. B3: o total do dia e' quantizado UMA vez,
		// limitado ao fundo; material e mão de obra sao fatias exatas do MESMO
		// Money e o fundo cai exatamente o que foi pago.
		const Money total_out = port_to_money_bounded(total_out_units,
			port_to_double(project.reserved));
		const std::vector<Money> split = split_largest_remainder(total_out,
			{day_material_cost, day_labor_cost});
		const Money material_money = split[0];
		const Money labor_money = split[1];
		project.reserved -= material_money + labor_money;
		{
			std::vector<int> material_products;
			std::vector<double> material_weights;
			for (int m = 0; m < project.material_count; ++m) {
				const int product = project.materials[m];
				if (product < 0 || product >= ws_.products) {
					continue;
				}
				const double weight = need[m]
					* std::max(1e-9, city->markets[product].price);
				if (weight > 0.0) {
					material_products.push_back(product);
					material_weights.push_back(weight);
				}
			}
			const std::vector<Money> material_parts =
				split_largest_remainder(material_money, material_weights);
			for (std::size_t slot = 0; slot < material_products.size();
					++slot) {
				city->firm_receive(port_to_double(material_parts[slot]));
				city->revenue_by_product[static_cast<std::size_t>(
					material_products[slot])] += material_parts[slot];
			}
		}
		for (int m = 0; m < project.material_count; ++m) {
			const int product = project.materials[m];
			if (product < 0 || product >= ws_.products) {
				continue;
			}
			Market& market = city->markets[product];
			const double bought = need[m];
			market.stock -= bought;
			market.demand += bought;
			market.sold += bought;
			market.desired += bought;
			market.effective += bought;
			project.material_delivered[m] += bought;
		}
		city->service_receive(port_to_double(labor_money));
		city->construction_revenue_pending += port_to_double(total_out);
		project.paid += total_out;
		project.labor_paid += labor_money;
		project.days_elapsed += 1;
		if (city_index < capacity.size()) {
			capacity[city_index] -= port_to_double(total_out);
		}

		if (project.days_elapsed >= project.duration_days) {
			complete_project(ws_, project);
			completed.push_back(index);
		}
	}

	// Remove as obras concluídas (ordem inversa para não invalidar índices).
	for (auto it = completed.rbegin(); it != completed.rend(); ++it) {
		ws_.construction_projects.erase(
			ws_.construction_projects.begin()
			+ static_cast<std::ptrdiff_t>(*it));
	}
}

} // namespace ogs
