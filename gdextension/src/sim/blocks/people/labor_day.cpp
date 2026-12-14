// Módulo de domínio: trabalho — mercado de trabalho, educação, estratos,
// classes, salários e âncoras setoriais (S12 do docs/economy/core_refactor_plan.md).
// SimCore:: métodos movidos de sim_core.cpp — realocação byte-idêntica.
#include "../../sim_core.h"

#include "../../bank.h"
#include "../../education.h"
#include "../../employment.h"
#include "../../investment_endogenous.h"
#include "../../monetary.h"
#include "../../profiling.h"
#include "../../sim_constants.h"
#include "../../sim_labor.h"
#include "../../services_demand.h"
#include "../../underemployment.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace ogs {
void SimCore::phase_labor() {
	OGS_SIM_PHASE_BEGIN();
	// R4a0 (M2): `opex_factor` e `operating_of` saíram daqui para métodos
	// reutilizáveis em `prices_cost.cpp`, sem mudança de semântica. As chamadas
	// abaixo resolvem para os métodos do SimCore.
	// S16: o trabalho é independente por cidade (escreve só na própria cidade e
	// nas suas construções; lê só dados globais imutáveis no dia) — paralelizável
	// com resultado bit-idêntico ao serial. A redução não é necessária (não há
	// acumulador global nesta fase).
	// R6b (rework.services_demand): a transicao D3/D7 e' semeada ANTES do
	// primeiro `labor_day` com a flag ON — dia 0 = estado corrente (legado =
	// service_jobs - Sigma business.jobs, EMA = demanda do dia). Serial, fora do
	// laco paralelo; uma vez por mundo.
	if (ws_.services_demand && !ws_.services_demand_ready) {
		seed_services_demand();
	}
	// `firm_pay`/`service_pay` podem sacar claims do banco da nacao
	// (`deposit::withdraw_city`) e ler `covered` do mesmo `Bank`; por isso o
	// trabalho e' agrupado por nacao (cidades em ordem de indice dentro da
	// nacao), preservando a ordem do loop serial e isolando bancos de nacoes
	// diferentes.
	auto process_city = [this](std::size_t city_index) {
			City& city = ws_.cities[city_index];
			const std::vector<int>& local_buildings =
				ws_.buildings_by_city[city_index];
			// F7: o dia do mercado de trabalho resolve qualificação, força de
			// trabalho por nível, vagas, emprego e folha. O opex continua sendo o
			// custo de operação das plantas (pago em seguida, também limitado ao
			// caixa da firma).
			double opex_total = 0.0;
			for (const int bi : local_buildings) {
				Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
				// Planta secundária ociosa não paga o opex cheio: o custo acompanha
				// a operação do dia anterior (piso de 5% de stand-by). Mina no
				// último estágio idem (D-086).
				const double operating = operating_of(city, building);
				// D-099: a fazenda com plano paga o opex só até o que a safra
				// cobre (mesmo fator da folha) — a decisão é a folha/opex
				// REDUZIDOS, nunca dinheiro criado.
				const double daily_cost = port_to_double(building.opex)
					* opex_factor(city, building) * operating
					+ building.jobs * building.wage * operating;
				const double liquidity = crop_liquidity_factor(city, building,
					daily_cost);
				opex_total += port_to_double(building.opex)
					* opex_factor(city, building) * operating * liquidity;
			}
			labor_day(city);
			// Opex é comprado de serviços domésticos (manutenção, energia), não é
			// uma importação: mantém o dinheiro dentro da economia. A liquidez do
			// opex é a que sobrou do caixa depois da folha.
			const double opex_available = std::max(0.0, city.firm_liquidity());
			const double opex_scale = opex_total > opex_available
				? (opex_total > 0.0 ? opex_available / opex_total : 1.0) : 1.0;
			// B3: o opex e' quantizado UMA vez no debito da firma e a MESMA
			// fatia entra no servico (recebedor) e no livro de cada planta
			// (rateio por maior-resto dos pesos ja' calculados).
			std::vector<int> opex_buildings;
			std::vector<double> opex_weights;
			for (const int bi : local_buildings) {
				Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
				const double operating = operating_of(city, building);
				const double daily_cost = port_to_double(building.opex)
					* opex_factor(city, building) * operating
					+ building.jobs * building.wage * operating;
				const double liquidity = crop_liquidity_factor(city, building,
					daily_cost);
				const double weight = port_to_double(building.opex)
					* opex_factor(city, building)
					* operating * opex_scale * liquidity;
				building.paid_opex = Money{};
				if (weight > 0.0) {
					opex_buildings.push_back(bi);
					opex_weights.push_back(weight);
				}
			}
			const double paid_opex = opex_total * opex_scale;
			const Money opex_ticks = port_to_money_bounded(paid_opex,
				opex_available);
			const double opex_paid = city.firm_pay(
				port_to_double(opex_ticks));
			const Money opex_moved = port_to_money(opex_paid);
			if (!opex_weights.empty()) {
				const std::vector<Money> parts = split_largest_remainder(
					opex_moved, opex_weights);
				for (std::size_t slot = 0; slot < opex_buildings.size();
						++slot) {
					ws_.buildings[static_cast<std::size_t>(
						opex_buildings[slot])].paid_opex = parts[slot];
				}
			}
			city.service_receive(port_to_double(opex_moved));
			city.opex_revenue = port_to_double(opex_moved);
			// ESCALA leva 4 / H4 (D-ESC-15): o seed re-ancorou o pool
			// nao-familias na receita de servico; aqui o B2B e' mantido no alvo
			// enquanto a liquidez das firmas sustentar. E' transferencia
			// (firm_pay -> service_receive): nenhuma moeda e' criada. O cap
			// pela liquidez e' exatamente o gate "o caixa/receita das firmas
			// sustenta o pool" - sem caixa, o B2B nao infla.
			if (ws_.day0_realistic && city.day0_seeded
					&& city.day0_nonhousehold_target > 0.0) {
				const double b2b_target = city.day0_nonhousehold_target
					* city.day0_b2b_share;
				const double b2b_want = std::max(0.0,
					b2b_target - city.opex_revenue);
				if (b2b_want > 0.0) {
					const double b2b_paid = city.firm_pay(std::min(b2b_want,
						std::max(0.0, city.firm_liquidity())));
					if (b2b_paid > 0.0) {
						city.service_receive(b2b_paid);
						city.opex_revenue += b2b_paid;
					}
				}
			}
	};
	parallel_for_cities_by_nation(process_city, kPhaseLabor);

	// C4 (D-110) + D-105 + D-111: com o juro da safra LIGADO (default do jogo
	// desde a D-111), o valor que o envelope desconta da lavoura deixa de ser
	// custo sem recebedor — é cobrado do tomador (caixa da cidade) e creditado
	// no banco PÚBLICO da nação. Sem banco público NADA é cobrado (ausência
	// declarada; comportamento da D-105).
	if (ws_.harvest_credit_rate) {
		const double span = double(kLossDaysBeforeClose) / 365.0;
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			City& city = ws_.cities[index];
			if (index >= ws_.buildings_by_city.size()) {
				continue;
			}
			const double rate = monetary::rate_for_nation(ws_, city.nation);
			if (rate <= 0.0) {
				continue;
			}
			// R2b1 (contrato #20): o juro da safra vai ao banco do claim de
			// giro da cidade (o financiador do envelope). Sem claim de giro,
			// `bank_id` fica vazio e a competicao/publico decide como antes.
			std::string creditor;
			for (const BankLoan& claim : city.firm_debt_claims) {
				if (port_to_double(claim.principal) + claim.arrears > 1e-9) {
					creditor = claim.bank_id;
					break;
				}
			}
			for (const int bi : ws_.buildings_by_city[index]) {
				Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
				if (building.bankrupt) {
					continue;
				}
				const double paid = std::max(0.0,
					port_to_double(building.paid_wages))
					+ std::max(0.0, port_to_double(building.paid_opex));
				if (paid <= 1e-12) {
					continue;
				}
				const double operating = operating_of(city, building);
				const double daily_cost = port_to_double(building.opex)
					* opex_factor(city, building) * operating
					+ building.jobs * building.wage * operating;
				const double liquidity = crop_liquidity_factor(city, building,
					daily_cost);
				if (liquidity >= 1.0 - 1e-9) {
					continue;
				}
				const double interest = paid * rate * span;
				// B7: o juro do envelope e' dinheiro — quantiza UMA vez em
				// ticks e limita ao floor do teto externo do setor
				// (port_to_money_bounded). O banco credita o MESMO `Money` e o
				// tomador debita exatamente o efetivo creditado.
				const Money interest_want = port_to_money_bounded(interest,
					city.firm_external_room_request(interest));
				if (interest_want.ticks <= 0) {
					continue;
				}
				const Money credited = bank::receive_harvest_interest(ws_,
					city.nation, interest_want, creditor);
				if (credited.ticks <= 0) {
					continue;
				}
				city.firm_external_pay(port_to_double(credited),
					City::kR1Finance);
			}
		}
	}

	OGS_SIM_PHASE_LAP(kPhaseLabor);
}

// ------------------------------------------------------------------
// F7/F9 — trabalho, educação, renda e emprego setorial.
// ------------------------------------------------------------------

void SimCore::refresh_strata(Pop& pop) const {
	// Estrato = escolaridade/ocupação (básico, intermediário, superior). A
	// população do estrato inclui os dependentes: a escolaridade é medida na
	// idade ativa, mas a renda do estrato sustenta toda a sua população.
	double education_total = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		education_total += std::max(0.0, pop.education[level]);
	}
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.stratum_population[level] = education_total > 1e-9
			? pop.population * std::max(0.0, pop.education[level]) / education_total
			: pop.population / double(kEducationLevels);
	}
}
void SimCore::education_mix_for_sector(const std::string& sector,
		double* mix) {	// Escolaridade das vagas por setor (recipes.json `sector`). Semicondutores/
	// eletrônicos e máquinas pedem mais superior; alimentos, têxteis, madeira e
	// embalagem são intensivos em básico. Tabela de engenharia do modelo.
	struct Row {
		const char* sector;
		double mix[3];
	};
	static const Row kRows[] = {
		{"electronics", {0.22, 0.40, 0.38}},
		{"machinery", {0.30, 0.45, 0.25}},
		{"chemical", {0.40, 0.42, 0.18}},
		{"military", {0.35, 0.45, 0.20}},
		{"luxury", {0.45, 0.38, 0.17}},
		{"metal", {0.50, 0.38, 0.12}},
		{"transport", {0.55, 0.35, 0.10}},
		{"construction", {0.65, 0.30, 0.05}},
		{"food", {0.70, 0.25, 0.05}},
		{"packaging", {0.70, 0.25, 0.05}},
		{"textile", {0.72, 0.24, 0.04}},
		{"wood", {0.72, 0.24, 0.04}},
		{"agro", {0.88, 0.10, 0.02}},
	};
	for (const Row& row : kRows) {
		if (sector == row.sector) {
			for (int level = 0; level < kEducationLevels; ++level) {
				mix[level] = row.mix[level];
			}
			return;
		}
	}
	const double fallback[3] = {0.60, 0.30, 0.10};
	for (int level = 0; level < kEducationLevels; ++level) {
		mix[level] = fallback[level];
	}
}
void SimCore::sector_anchor_values(double income, double* out) const {
	// Interpolação linear no log da renda entre as âncoras observadas (ILO).
	// Fora da faixa, vale o extremo (nação mais pobre/rica do conjunto).
	double incomes[kSectorAnchorCount];
	double agri[kSectorAnchorCount];
	double industry[kSectorAnchorCount];
	double informal[kSectorAnchorCount];
	int count = 0;
	if (!ws_.sector_anchors.empty()) {
		for (const SectorAnchor& anchor : ws_.sector_anchors) {
			incomes[count] = anchor.income;
			agri[count] = anchor.agriculture;
			industry[count] = anchor.industry;
			informal[count] = anchor.informal;
			++count;
		}
	} else {
		for (int i = 0; i < kSectorAnchorCount; ++i) {
			incomes[i] = kSectorAnchorDefaults[i].income;
			agri[i] = kSectorAnchorDefaults[i].agriculture;
			industry[i] = kSectorAnchorDefaults[i].industry;
			informal[i] = kSectorAnchorDefaults[i].informal;
		}
		count = kSectorAnchorCount;
	}
	const double x = std::log(std::clamp(income, 0.02, 10.0));
	if (x <= std::log(incomes[0])) {
		out[0] = agri[0];
		out[1] = industry[0];
		out[2] = informal[0];
		return;
	}
	if (x >= std::log(incomes[count - 1])) {
		out[0] = agri[count - 1];
		out[1] = industry[count - 1];
		out[2] = informal[count - 1];
		return;
	}
	for (int i = 1; i < count; ++i) {
		const double x0 = std::log(incomes[i - 1]);
		const double x1 = std::log(incomes[i]);
		if (x > x1) {
			continue;
		}
		const double t = x1 > x0 ? std::clamp((x - x0) / (x1 - x0), 0.0, 1.0) : 0.0;
		out[0] = agri[i - 1] + (agri[i] - agri[i - 1]) * t;
		out[1] = industry[i - 1] + (industry[i] - industry[i - 1]) * t;
		out[2] = informal[i - 1] + (informal[i] - informal[i - 1]) * t;
		return;
	}
	out[0] = agri[count - 1];
	out[1] = industry[count - 1];
	out[2] = informal[count - 1];
}
void SimCore::update_sector_employment(City& city) {
	Pop& pop = city.pop;
	const double tfp = std::clamp(effective_productivity(city), 0.25, 4.0);
	double anchors[3] = {0.0, 0.0, 0.0};
	sector_anchor_values(tfp, anchors);
	// 1. Produção agrícola local (t/dia): construções PRIMÁRIAS cujo produto
	// está na cesta alimentar. É a capacidade declarada — a mesma que o status
	// publica em `production` —, não o vendido do dia (preço/caixa não muda a
	// necessidade de mão de obra da lavoura).
	city.agri_output_tons = 0.0;
	double industry_va = 0.0;
	const std::size_t city_index =
		static_cast<std::size_t>(&city - ws_.cities.data());
	if (city_index < ws_.buildings_by_city.size()) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.output_product < 0) {
				continue;
			}
			if (building.input_product >= 0 || building.recipe >= 0) {
				// Valor adicionado do dia da planta secundária (receita menos
				// insumos, como no PIB da cidade).
				industry_va += std::max(0.0,
					port_to_double(building.revenue)
						- port_to_double(building.input_value));
				continue;
			}
			for (const int food : ws_.food_products) {
				if (food == building.output_product) {
					city.agri_output_tons +=
						std::max(0.0, building.capacity * building.output_scale);
					break;
				}
			}
		}
	}
	const double employed = std::max(0.0, pop.employed);
	if (employed <= 0.0) {
		for (int i = 0; i < 4; ++i) {
			city.sector_workers[i] = 0.0;
			city.sector_share[i] = 0.0;
		}
		return;
	}
	const double labor_force = std::max(pop.labor_force, 1e-9);
	// 2. Demanda de trabalho agrícola: t/dia × base / TFP^expoente. A âncora
	// ILO dá a ESTRUTURA (share of total employment); a produção local modula
	// em [band_min, band_max] — a capacidade de fazenda do cenário (1 por
	// cidade) não é uma função de produção calibrada, então ela não pode
	// substituir a estrutura observada (ver o relatório F9).
	const double production_share = city.agri_output_tons
		* ws_.agri_labor_per_ton / std::pow(tfp, ws_.agri_labor_exponent)
		/ labor_force;
	const double production_factor = anchors[0] > 1e-9
		? std::clamp(production_share / anchors[0],
			ws_.agri_production_band_min, ws_.agri_production_band_max)
		: 1.0;
	double agri = std::clamp(anchors[0] * production_factor, 0.0, 0.65)
		* employed;
	// 3. Indústria/mineração: âncora de renda (ILO) e, como piso adicional, o
	// valor adicionado simulado por trabalhador (1/TFP). No cenário atual a
	// indústria é um esqueleto (poucas plantas), então a âncora domina.
	const double va_jobs = ws_.industry_labor_per_va > 0.0
		? industry_va * ws_.industry_labor_per_va
			/ std::pow(tfp, ws_.industry_labor_exponent)
		: 0.0;
	double industry = std::clamp(
		std::max(anchors[1] * employed, va_jobs), 0.0, 0.60 * employed);
	// 4. Serviços é o residual. A soma nunca passa do emprego; a informalidade
	// é uma sobreposição (parte dos três setores), não um quarto setor.
	if (agri + industry > employed) {
		const double scale = employed / std::max(agri + industry, 1e-9);
		agri *= scale;
		industry *= scale;
	}
	const double services = std::max(0.0, employed - agri - industry);
	city.sector_workers[0] = agri;
	city.sector_workers[1] = industry;
	city.sector_workers[2] = services;
	city.sector_workers[3] = std::clamp(anchors[2], 0.0, 1.0) * employed;
	for (int i = 0; i < 4; ++i) {
		city.sector_share[i] = employed > 1e-9
			? city.sector_workers[i] / employed : 0.0;
	}
	// F8 → F9: `service_workers` publica o EMPREGO do setor de serviços (a
	// fatia estrutural), não mais as vagas pagas pelo setor. As vagas pagas
	// continuam em `service_jobs_filled` — salário e folha seguem por elas.
	city.service_workers = services;
}
double SimCore::labor_day(City& city) {
	Pop& pop = city.pop;
	// R5d: métricas DERIVADAS do dia (não vão ao save). OFF fica em 0 para o
	// status não publicar valor velho de outro braço A/B.
	pop.unemployment_history = 0.0;
	pop.seasonal_layoffs = 0.0;
	pop.study_enrollment = 0.0;
	const bool education_active = education_on(pop);
	if (education_active) {
		// R5e: `education[3]` e a matriz de nivel sao derivadas das celulas
		// (a mesma fonte do R5d); o que muda e' a origem, nao o mecanismo.
		refresh_education(pop);
	}
	// 1. QUALIFICAÇÃO — conclusão. A coorte em formação conclui a uma taxa
	// constante (coorte exponencial com duração média de 3/4 anos): quem
	// conclui muda de nível de escolaridade e passa a disputar as vagas do
	// nível acima. A população não muda; só a distribuição de educação.
	if (education_active) {
		// R5e: a conclusao soma ANOS a quem estudava, rateada entre as
		// celulas do nivel de origem; a duracao da formacao (3/4 anos) E' o
		// ganho de anos. Nenhum adulto fora da formacao se move de banda.
		for (int dst = 1; dst < kEducationLevels; ++dst) {
			double& cohort = pop.studying[dst - 1];
			const double duration = kLaborStudyDurationDays[dst - 1];
			if (cohort <= 0.0 || duration <= 0.0) {
				continue;
			}
			const double completed = cohort / duration
				* (1.0 + kServiceEducationRateBonus
					* city.private_education_cover);
			const int src = dst - 1;
			const double moved = std::min(completed, pop.education[src]);
			cohort = std::max(0.0, cohort - moved);
			education::add_completed_years(pop.cohorts, src, moved,
				duration / 365.0);
		}
		refresh_education(pop);
	} else {
		for (int dst = 1; dst < kEducationLevels; ++dst) {
			double& cohort = pop.studying[dst - 1];
			const double duration = kLaborStudyDurationDays[dst - 1];
			if (cohort <= 0.0 || duration <= 0.0) {
				continue;
			}
			const double completed = cohort / duration
				* (1.0 + kServiceEducationRateBonus
					* city.private_education_cover);
			const int src = dst - 1;
			const double moved = std::min(completed, pop.education[src]);
			cohort = std::max(0.0, cohort - moved);
			pop.education[src] = std::max(0.0, pop.education[src] - moved);
			pop.education[dst] += moved;
		}
	}
	// 2. QUALIFICAÇÃO — matrícula. O prêmio salarial do nível acima (que
	// EMERGE do aperto de cada mercado) atrai jovens do nível de origem. Sem
	// vagas no destino (desemprego alto), a escola não cresce: não se forma
	// gente para ficar desempregada. Não há custo de escola nesta fase.
	//
	// R5d (A8/N3): com `employment` ON o limiar é o DECLARADO no rework.json
	// (`study_premium_threshold = 1,10`, comparação ESTRITA `>`), não o
	// `kLaborStudyPremiumThreshold = 1,15` da base. O fix do piso por nível
	// (update_wages) é o que faz o prêmio consecutivo existir em país pobre.
	// R5e: a escolaridade usa o MESMO limiar declarado do R5d (1,10 ESTRITO)
	// quando a flag de educacao esta ON. O premio consecutivo (1,15/1,1304)
	// e' o que move a matricula; o piso por nivel do R5d e' pre-requisito.
	const bool r5_study = ws_.people_rework.employment
		|| ws_.people_rework.education;
	const double premium_threshold = r5_study
		? ws_.people_rework.study_premium_threshold
		: kLaborStudyPremiumThreshold;
	for (int dst = 1; dst < kEducationLevels; ++dst) {
		const int src = dst - 1;
		const double premium = pop.wage_by_level[dst]
			/ std::max(pop.wage_by_level[src], 1e-9);
		if (premium <= premium_threshold) {
			continue;
		}
		const double target_supply = pop.labor_force_by_level[dst];
		const double target_unemployment = target_supply > 0.0
			? pop.unemployed_by_level[dst] / target_supply : 0.0;
		const double scarcity = std::clamp(
			1.0 - target_unemployment / 0.08, 0.0, 1.0);
		const double annual = std::clamp(
			(premium - premium_threshold) * kLaborStudyElasticity,
			0.0, kLaborStudyMaxAnnual) * scarcity;
		double& cohort = pop.studying[dst - 1];
		double flow = pop.education[src] * kLaborStudyYouthShare * annual / 365.0;
		flow = std::min(flow,
			std::max(0.0, pop.unemployed_by_level[src])
				* kLaborStudyJoblessShare);
		flow = std::min(flow,
			std::max(0.0, pop.education[src] - cohort)
				* kLaborStudyMaxDailyShare);
		if (flow > 0.0) {
			cohort += flow;
			pop.study_enrollment += flow;
		}
	}
	// 3. FORÇA DE TRABALHO por nível (estudantes ficam fora; educação de
	// origem permanece até a conclusão). B1: crianças (coorte 0-14) também
	// estão fora da força.
	pop.labor_force = 0.0;
	pop.students = pop.children;
	for (int level = 0; level < kEducationLevels; ++level) {
		const double studying = level < kEducationLevels - 1
			? pop.studying[level] : 0.0;
		pop.students += studying;
		pop.labor_force_by_level[level] = std::max(0.0,
			pop.education[level] * pop.participation[level] - studying);
		pop.labor_force += pop.labor_force_by_level[level];
	}
	// 4. VAGAS por nível: serviços urbanos + cada construção (a mistura da
	// receita/setor). É a DEMANDA que o mercado de trabalho precisa preencher.
	double vacancy[kEducationLevels] = {};
	const double service_power = std::clamp(city.power_service_factor, 0.0, 1.0);
	// R6b (rework.services_demand): a vaga de servico nasce da DEMANDA, nao do
	// residuo de forca. O estoque de servico e' separado em formal (Sigma
	// business.jobs + Sigma aggregate.jobs) + legado (D2/D3): o legado decai
	// pela separacao natural do R5d uma vez por dia e NAO e' reposto; as vagas
	// novas sao apenas `V_posted` (D6: so com caixa). O caminho OFF continua
	// exatamente abaixo.
	double service_posted_total = 0.0;
	double service_posted_by_level[kEducationLevels] = {};
	if (ws_.services_demand) {
		// FIX da dieta (ESCALA §12.13): formal = Sigma business.jobs +
		// Sigma aggregate.jobs. A cauda agregada representa as firmas
		// migradas (D-MEM-01); sem somar as duas, o dia 1 zerava o formal.
		const std::size_t city_index =
			static_cast<std::size_t>(&city - ws_.cities.data());
		city.service_jobs_formal = service_formal_jobs(city_index);
		if (city.service_demand_day >= 0
				&& city.service_demand_day < ws_.day) {
			const double separation_day = employment::kSeparationRateMonth
				/ employment::kDaysPerMonth;
			city.service_jobs_legacy = services_demand::
				legacy_after_separation(city.service_jobs_legacy,
					separation_day);
			city.service_demand_day = ws_.day;
		}
		// ESCALA §15.6-A: o estoque PAGO e' formal + legado + informal. O pool
		// informal do seed (`service_jobs_informal`) e' emprego own-account ja'
		// ocupado; deixa-lo fora de `service_jobs` zerava o credito da folha
		// (`service_jobs - posted` clampado em 0) e derrubava a renda informal.
		// Com `day0_realistic` OFF o campo e' 0 e o caminho fica identico.
		city.service_jobs = city.service_jobs_formal
			+ city.service_jobs_legacy + city.service_jobs_informal;
		// D6: vaga so' com caixa. O teto e' por setor (design §2(b)): o salario
		// do setor vem da matriz de escolaridade dele e o caixa e' o disponivel
		// do dia (`service_liquidity`, sem credito novo).
		const double cash = std::max(0.0, city.service_liquidity());
		// Bound pelo tamanho REAL do vetor (`kMaxServiceSectors` e' o teto do
		// catalogo, nao o numero carregado): mundo com menos setores lia fora
		// do fim do heap.
		const int sectors_loaded =
			static_cast<int>(ws_.service_sectors.size());
		for (int sector = 0; sector < sectors_loaded; ++sector) {
			const ServiceSector& definition =
				ws_.service_sectors[static_cast<std::size_t>(sector)];
			double wage_sector = 0.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				wage_sector += std::max(0.0, definition.education_mix[level])
					* std::max(0.0, pop.wage_by_level[level]);
			}
			const double v_ema = std::max(0.0,
				city.service_demand_ema[sector])
				* std::max(0.0, definition.jobs_per_unit);
			const double posted = services_demand::posted_cap(cash, v_ema,
				wage_sector, kServiceCashBufferDays);
			city.service_v_posted[sector] = posted;
			service_posted_total += posted;
		}
		city.service_jobs_posted = service_posted_total;
		for (int level = 0; level < kEducationLevels; ++level) {
			service_posted_by_level[level] = service_posted_total
				* service_power * kLaborServiceMix[level];
			vacancy[level] += service_posted_by_level[level];
		}
	} else {
		for (int level = 0; level < kEducationLevels; ++level) {
			vacancy[level] += city.service_jobs * service_power
				* kLaborServiceMix[level];
		}
	}
	const std::size_t city_index =
		static_cast<std::size_t>(&city - ws_.cities.data());
	if (city_index < ws_.buildings_by_city.size()) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.jobs <= 0.0) {
				continue;
			}
			// D-096: a fazenda sazonal fora da janela não abre vaga — a cidade
			// não pode contar emprego que não existe na entressafra.
			const double seasonal = crop_working_at(city_index,
				building.output_product) ? 1.0 : 0.0;
			if (seasonal <= 0.0) {
				continue;
			}
			const bool industrial = building.recipe >= 0
				|| building.input_product >= 0;
			const double power = industrial
				? std::clamp(city.power_industry_factor, 0.0, 1.0) : 1.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				vacancy[level] += building.jobs * power
					* building.education_mix[level];
			}
		}
	}
	// 5. ALOCAÇÃO: cada trabalhador procura a vaga do SEU nível e, se não
	// houver, aceita uma vaga ABAIXO (sobrequalificado); nunca o contrário.
	// `remaining` guarda as vagas não preenchidas por nível (escassez).
	//
	// R5d: com `people.employment` ON e as células prontas, a alocação deixa de
	// ser um recálculo diário do zero: o emprego por célula evolui pelo pêndulo
	// (contratação - demissão, com memória). A cascata abaixo passa a alocar o
	// EMPREGO persistente nos slots (para folha/escassez), não a força cheia.
	double remaining[kEducationLevels];
	double assigned[kEducationLevels][kEducationLevels] = {};
	const bool employment_on = ws_.people_rework.employment
		&& pop.cohorts_ready
		&& pop.cohorts.size() == static_cast<std::size_t>(kCohortCells);
	const auto cascade_assign = [&](const double supply_by_level[kEducationLevels],
			const double slots[kEducationLevels]) {
		for (int level = 0; level < kEducationLevels; ++level) {
			remaining[level] = slots[level];
			pop.vacancies_by_level[level] = slots[level];
			pop.unfilled_by_level[level] = 0.0;
		}
		for (int edu = kEducationLevels - 1; edu >= 0; --edu) {
			double supply = supply_by_level[edu];
			for (int slot = edu; slot >= 0 && supply > 1e-12; --slot) {
				const double take = std::min(supply, remaining[slot]);
				if (take <= 0.0) {
					continue;
				}
				assigned[edu][slot] += take;
				remaining[slot] -= take;
				supply -= take;
			}
		}
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.unfilled_by_level[level] = std::max(0.0, remaining[level]);
		}
	};
	bool seeded_today = false;
	// R6d (rework.underemployment): retrato do subemprego de ONTEM antes de
	// qualquer passo. A reserva/promocao compara com ele; no primeiro dia ON
	// (ou load antigo sem bloco) ele e' vazio - dia 0 honesto, ninguem marcado.
	double under_prev[kEducationLevels] = {};
	double own_prev[kEducationLevels] = {};
	if (ws_.underemployment) {
		for (int level = 0; level < kEducationLevels; ++level) {
			under_prev[level] = underemployment::safe_nonneg(
				pop.underemployed_by_origin[level]);
			own_prev[level] = std::max(0.0,
				pop.employed_by_level[level] - under_prev[level]);
		}
	}
	double reserved_today[kEducationLevels] = {};
	double promoted_today[kEducationLevels] = {};
	double displaced_today = 0.0;
	if (employment_on) {
		// Primeiro dia com a flag: semeia o emprego das células a partir da
		// alocação legada do dia (o mundo que vinha sem memória de emprego).
		bool needs_seed = true;
		for (const CohortCell& cell : pop.cohorts) {
			if (cell.employed > employment::kEmploymentEps
					|| cell.unemployed > employment::kEmploymentEps) {
				needs_seed = false;
				break;
			}
		}
		if (needs_seed && pop.labor_force > employment::kEmploymentEps) {
			// R6b: o DIA 0 e' o estado corrente. Com a vaga ON vindo da
			// demanda, a semeadura usaria so' os postos financiados e jogaria
			// quase toda a forca em desemprego (o legado ja' esta empregado).
			// A RESTAURACAO abaixo devolve ao slot o estoque de servico nao
			// postado (formal + legado), reproduzindo a alocacao de hoje.
			//
			// C-EMP-SEED (ESCALA §14.6): com o seed do dia 0 realista, o E0
			// JA' e' o estoque de emprego que o desenho publica (servico +
			// industria + agricultura ILO). Re-semear as celulas a partir das
			// vagas perderia os postos sem vaga modelada e faria o ILO saltar
			// no primeiro tick. A celula nasce do E0 (`employed_by_level`),
			// nunca de uma releitura das vagas. O caminho sem o seed mantem a
			// restauracao de servico de hoje, bit a bit.
			double legacy_employed[kEducationLevels] = {};
			bool seeded_from_day0 = false;
			if (ws_.day0_realistic && city.day0_seeded) {
				for (int level = 0; level < kEducationLevels; ++level) {
					legacy_employed[level] =
						std::max(0.0, pop.employed_by_level[level]);
				}
				seeded_from_day0 = true;
			} else {
				double vacancy_seed[kEducationLevels];
				for (int level = 0; level < kEducationLevels; ++level) {
					vacancy_seed[level] = vacancy[level];
					if (ws_.services_demand) {
						vacancy_seed[level] += std::max(0.0,
							city.service_jobs - service_posted_total)
							* service_power * kLaborServiceMix[level];
					}
				}
				cascade_assign(pop.labor_force_by_level, vacancy_seed);
				for (int level = 0; level < kEducationLevels; ++level) {
					for (int slot = 0; slot < kEducationLevels; ++slot) {
						legacy_employed[level] += assigned[level][slot];
					}
				}
			}
			const employment::StepResult seeded = employment::seed(
				pop.cohorts, pop.stratum_education_mix, pop.participation,
				pop.labor_force_by_level, legacy_employed);
			for (int level = 0; level < kEducationLevels; ++level) {
				pop.employed_by_level[level] = seeded.employed_by_level[level];
				pop.unemployed_by_level[level] =
					seeded.unemployed_by_level[level];
			}
			seeded_today = true;
		} else {
			double match_month = ws_.people_rework.employment_rates_valid
				? ws_.people_rework.match_rate_month
				: employment::kMatchRateMonth;
			const double separation_month =
				ws_.people_rework.employment_rates_valid
				? ws_.people_rework.separation_rate_month
				: employment::kSeparationRateMonth;
			// ESCALA §15.4 C2: no mundo day0_realistic a friccao e' POR NACAO,
			// derivada do alvo ILO (C1-A: s* = u_alvo; match = sep(1-s*)/s*).
			// O override explicito de `people.match_rate_month` vence (braco
			// de laboratorio); nacao sem alvo mantem o default global.
			if (ws_.day0_realistic
					&& !ws_.people_rework.employment_rates_valid) {
				const auto target = ws_.unemployment_rates.find(city.nation);
				if (target != ws_.unemployment_rates.end()) {
					const double equilibrium =
						employment::c2_equilibrium_formal(target->second);
					match_month = employment::c2_match_rate_month(equilibrium,
						separation_month);
				}
			}
			const employment::Rates rates = employment::rates_from_month(
				match_month, separation_month);
			// R6d (D2): a vaga do proprio nivel e' reservada para o
			// subemprego de ontem ANTES do matching; so' o residual vai ao
			// `employment::step`. A cascata abaixo continua com a vaga CHEIA
			// (ela aloca o emprego persistente, nao o fluxo de contratacao).
			// ESCALA §15.7.4 (C-MATCH-TIME): `V_posted` e' FLUXO de vagas
			// novas/dia; `employment::step` le a vaga como ESTOQUE total de
			// posicoes. A vaga do matching e' o estoque-equivalente
			// (v / match_day) somado ao emprego (o passo subtrai o emprego
			// para achar a vaga aberta), de modo que
			//     match_day x min(U, v / match_day) = min(match_day x U, v).
			// OFF continua passando a vaga do caminho legado, byte a byte.
			double vacancy_match[kEducationLevels];
			double vacancy_counter[kEducationLevels];
			for (int level = 0; level < kEducationLevels; ++level) {
				if (ws_.services_demand) {
					vacancy_counter[level] =
						std::max(0.0, pop.employed_by_level[level])
						+ employment::flow_vacancy_equivalent(
							service_posted_by_level[level],
							rates.match_day);
				} else {
					vacancy_counter[level] = vacancy[level];
				}
				vacancy_match[level] = vacancy_counter[level];
			}
			// ESCALA §15.7.4 (C-KNIFE): o seed publica
			// v0 = separacao_dia x E0 = separacao_dia x (1 - s*) x L0 como
			// PISO do contrato de fluxo. Quando caixa/demanda postam menos
			// que v0, o alvo deixa de ser s*: u* = 1 - v / (sep_dia x L).
			// Declarar `constrained` (como `no_data`) em vez de derivar em
			// silencio; `power` e o mix de escolaridade apertam o vinculo por
			// nivel e ficam visiveis nos insumos do matching.
			//
			// ESCALA §18.4 (C-MATCH-FLOOR-RATE): o piso é TAXA, não nível.
			// v0_t = separacao_dia x (1 - s*) x L_t acompanha a força do dia;
			// montar o piso a partir de `day0_*_jobs_ilo` congelava o estoque
			// do dia 0 e, com L crescendo (~3,2-3,6%/ano), cobria só 89-94%
			// do fluxo exigido (deriva do ILO no §18.3.4). `flow_floor` já é
			// a mesma conta do seed no dia 0 (E0 = (1 - s*) x L0), sem
			// constante nova; abaixo do piso o `constrained` publica o desvio.
			const double equilibrium_formal =
				employment::equilibrium_formal_rate(match_month,
					separation_month);
			const double separation_day =
				employment::kSeparationRateMonth / employment::kDaysPerMonth;
			const double v0_floor = employment::flow_floor(equilibrium_formal,
				separation_day, pop.labor_force);
			city.service_flow_floor = v0_floor;
			const bool flow_constrained = ws_.day0_realistic
				&& city.day0_seeded && v0_floor > 0.0
				&& service_posted_total
					< v0_floor - 1e-9 * std::max(1.0, v0_floor);
			city.service_flow_constrained = flow_constrained;
			city.service_flow_u_implicit = flow_constrained
				? employment::flow_equilibrium(service_posted_total,
					separation_day, pop.labor_force)
				: equilibrium_formal;
			double reserved_total = 0.0;
			if (ws_.underemployment) {
				for (int level = 0; level < kEducationLevels; ++level) {
					reserved_today[level] = underemployment::reservation(
						under_prev[level], vacancy[level]);
					reserved_total += reserved_today[level];
					vacancy_match[level] = std::max(0.0,
						vacancy_counter[level] - reserved_today[level]);
				}
			}
			// D9: o deslocamento e' a diferenca de contratacoes do MESMO
			// passo com a vaga cheia (sem reserva). A copia e' feita antes do
			// passo real porque ele consome `pending_layoffs` e atualiza as
			// celulas; a medicao nao muda o estado do jogo.
			std::vector<CohortCell> shadow;
			double shadow_layoffs[kEducationLevels] = {};
			const bool measure_displacement =
				ws_.underemployment && reserved_total > 0.0;
			if (measure_displacement) {
				shadow = pop.cohorts;
				for (int level = 0; level < kEducationLevels; ++level) {
					shadow_layoffs[level] = pop.pending_layoffs[level];
				}
			}
			const employment::StepResult step = employment::step(
				pop.cohorts, pop.stratum_education_mix, pop.participation,
				pop.labor_force_by_level, vacancy_match, rates,
				pop.pending_layoffs, ws_.services_demand);
			if (measure_displacement) {
				const employment::StepResult counter = employment::step(
					shadow, pop.stratum_education_mix, pop.participation,
					pop.labor_force_by_level, vacancy_counter, rates,
					shadow_layoffs, ws_.services_demand);
				displaced_today = std::max(0.0,
					counter.hires - step.hires);
			}
			for (int level = 0; level < kEducationLevels; ++level) {
				pop.employed_by_level[level] = step.employed_by_level[level];
				pop.unemployed_by_level[level] =
					step.unemployed_by_level[level];
			}
			// A história agregada (EMA ponderada pela força da célula).
			double weighted = 0.0;
			double force_total = 0.0;
			for (const CohortCell& cell : pop.cohorts) {
				const double cell_force = cell.employed + cell.unemployed;
				weighted += double(cell.u_rate_ema) * cell_force;
				force_total += cell_force;
			}
			pop.unemployment_history = force_total > 1e-9
				? weighted / force_total : 0.0;
			cascade_assign(pop.employed_by_level, vacancy);
		}
	} else {
		cascade_assign(pop.labor_force_by_level, vacancy);
		for (int edu = 0; edu < kEducationLevels; ++edu) {
			pop.employed_by_level[edu] = 0.0;
			for (int slot = 0; slot < kEducationLevels; ++slot) {
				pop.employed_by_level[edu] += assigned[edu][slot];
			}
			pop.unemployed_by_level[edu] =
				std::max(0.0, pop.labor_force_by_level[edu]
					- pop.employed_by_level[edu]);
		}
	}
	if (employment_on && seeded_today) {
		// Sem pêndulo no dia da semeadura: o emprego do dia É a alocação
		// legada (senão o primeiro dia com a flag já divergiria por completo).
		// R6b: a semeadura acima usou o ESTOQUE de servico; zerar `assigned`
		// aqui impede que a folha de servico entre duas vezes no dia 0 (a
		// renda do servico e' creditada explicitamente mais abaixo).
		if (ws_.services_demand) {
			for (int edu = 0; edu < kEducationLevels; ++edu) {
				for (int slot = 0; slot < kEducationLevels; ++slot) {
					assigned[edu][slot] = 0.0;
				}
			}
		}
		cascade_assign(pop.employed_by_level, vacancy);
	}
	double fill[kEducationLevels];
	for (int level = 0; level < kEducationLevels; ++level) {
		fill[level] = vacancy[level] > 1e-12
			? std::clamp((vacancy[level] - remaining[level]) / vacancy[level],
				0.0, 1.0)
			: 1.0;
		// Vagas efetivamente preenchidas: peso da folha no salário ancorado no
		// valor adicionado (inclui o sobrequalificado que ocupa a vaga de baixo).
		pop.filled_by_slot[level] = std::max(0.0, vacancy[level] - remaining[level]);
	}
	// R6b (rework.services_demand): o estoque de servico (legado + formal) e'
	// EMPREGO ja' preenchido, nao vaga aberta. `filled_by_slot` alimenta a
	// ancora salarial (`update_wages`: valor adicionado / preenchidos); sem
	// somar o estoque, os preenchidos viram so' as construcoes, o salario-alvo
	// explode e a folha de servico sai do controle (medido: divida dobrando
	// ao dia no ON). O posto de `V_posted` ja' entra pela cascata acima.
	if (ws_.services_demand) {
		const double service_stock = std::max(0.0,
			city.service_jobs - service_posted_total) * service_power;
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.filled_by_slot[level] += service_stock
				* kLaborServiceMix[level] * fill[level];
		}
	}
	// 6. FOLHA: cada construção emprega `jobs × Σ(mix × preenchimento)` e paga
	// o salário do NÍVEL DA VAGA. Vaga qualificada sem trabalhador qualificado
	// reduz o emprego (e a produção, via `workers/jobs`) proporcionalmente.
	double buildings_payroll = 0.0;
	if (city_index < ws_.buildings_by_city.size()) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			double workers_fraction = 0.0;
			double contract_wage = 0.0;
			double plant_payroll = 0.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				workers_fraction += building.education_mix[level] * fill[level];
				contract_wage += building.education_mix[level]
					* pop.wage_by_level[level];
				plant_payroll += building.education_mix[level] * fill[level]
					* pop.wage_by_level[level];
			}
			// D-096: fora da janela de plantio/colheita a fazenda sazonal não
			// emprega ninguém (equipe liberada). `building.jobs` continua sendo
			// a CAPACIDADE publicada; `workers` é o emprego do dia.
			const double seasonal = crop_working_at(city_index,
				building.output_product) ? 1.0 : 0.0;
			// R5d: postos SAZONAIS fechados no dia (estoque declarado do
			// calendário, não fluxo): a fazenda fora da janela NÃO emprega e o
			// desemprego agregado passa a enxergar a entressafra.
			if (employment_on && seasonal <= 0.0 && !building.mothballed) {
				double would_be = 0.0;
				for (int level = 0; level < kEducationLevels; ++level) {
					would_be += building.jobs * building.education_mix[level]
						* std::clamp(pop.participation[level], 0.0, 1.0);
				}
				pop.seasonal_layoffs += would_be;
			}
			building.workers = building.jobs * workers_fraction * seasonal;
			if (building.mothballed) {
				building.workers = 0.0;
			}
			building.wage = contract_wage;
			// R4a0 (M2): a cópia inline passa a chamar `operating_of`. A folha
			// historicamente NÃO zera a planta hibernada (o `mothballed` só
			// zera `workers`); `false` preserva o comportamento bit a bit.
			double operating = operating_of(city, building, false);
			if (building.recipe >= 0 || building.input_product >= 0) {
				// PARTE E (D-116): energia servida limita a folha industrial.
				operating *= std::clamp(city.power_industry_factor, 0.0, 1.0);
			}
			const double crop_liquidity = crop_liquidity_factor(city, building,
				building.jobs * plant_payroll * operating
				+ port_to_double(building.opex) * operating);
			buildings_payroll += building.jobs * plant_payroll * operating
				* crop_liquidity;
		}
	}
	double service_fraction = 0.0;
	double service_contract_wage = 0.0;
	double service_payroll_per_job = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		service_fraction += kLaborServiceMix[level] * fill[level];
		service_contract_wage += kLaborServiceMix[level]
			* pop.wage_by_level[level];
		service_payroll_per_job += kLaborServiceMix[level] * fill[level]
			* pop.wage_by_level[level];
	}
	// F8: vagas de serviço efetivamente preenchidas (peso da mistura de
	// escolaridade × preenchimento). É o emprego real do setor, não a meta.
	city.service_jobs_filled = city.service_jobs * service_fraction
		* std::clamp(city.power_service_factor, 0.0, 1.0);
	city.service_workers = city.service_jobs_filled;
	pop.employed = 0.0;
	pop.unemployed = 0.0;
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.employed += pop.employed_by_level[level];
		pop.unemployed += pop.unemployed_by_level[level];
		pop.wage_income_by_level[level] = Money{};
		double level_income = 0.0;
		for (int slot = 0; slot < kEducationLevels; ++slot) {
			level_income += assigned[level][slot]
				* pop.wage_by_level[slot];
		}
		pop.wage_income_by_level[level] = port_to_money(level_income);
	}
	pop.dependents = std::max(0.0, pop.population - pop.labor_force);
	// R6b (rework.services_demand): com a vaga de servico vindo da DEMANDA, a
	// cascata nao preenche mais os postos de servico antigos e a renda do
	// trabalho perderia a folha do setor (a folha paga sairia do caixa sem
	// credito das familias — dinheiro destruido). A folha UNICA (D2) credita a
	// renda de servico explicitamente pelo nivel de escolaridade do setor, o
	// MESMO numero debitado abaixo (`service_jobs x power x mix x fill x
	// wage`). Os postos de `V_posted` ja' entram na cascata: desconta para nao
	// contar duas vezes.
	if (ws_.services_demand) {
		const double service_income_jobs = std::max(0.0,
			city.service_jobs - service_posted_total) * service_power;
		for (int level = 0; level < kEducationLevels; ++level) {
			pop.wage_income_by_level[level] += port_to_money(
				service_income_jobs * kLaborServiceMix[level] * fill[level]
				* pop.wage_by_level[level]);
		}
	}
	// F9: decompõe o emprego do dia em agro/indústria/serviços + informalidade.
	update_sector_employment(city);
	// F7 calibração: estratos de renda = escolaridade/ocupação (ver
	// refresh_strata). A população do estrato inclui os dependentes.
	refresh_strata(pop);
	// 7. Caixa da firma e do setor de serviços: a folha total é paga só até o
	// caixa disponível (restrição de liquidez do modelo, preservada). O setor de
	// serviços também só paga até o próprio caixa.
	const double buildings_full_payroll = buildings_payroll;
	const double firm_available = std::max(0.0, city.firm_liquidity());
	const double committed = buildings_full_payroll;
	const double pay_scale = committed > firm_available
		? firm_available / committed : 1.0;
	// B7: a renda informal sofre o dobro na crise (desconto de liquidez). A
	// folha efetiva já descontada pelas firmas é a fonte; o que o informal
	// deixa de receber permanece no caixa de quem pagou (conservação).
	pop.informal_crisis_factor = std::clamp(
		1.0 - (1.0 - pay_scale) * kInformalCrisisSensitivity, 0.0, 1.0);
	// B3: a folha da firma e' quantizada UMA vez no debito; a MESMA fatia
	// e' rateada entre as plantas (maior-resto) para o livro de cada uma
	// somar exatamente o que saiu do caixa.
	std::vector<int> payroll_buildings;
	std::vector<double> payroll_weights;
	if (city_index < ws_.buildings_by_city.size()) {
		for (const int bi : ws_.buildings_by_city[city_index]) {
			Building& building = ws_.buildings[static_cast<std::size_t>(bi)];
			// R4a0 (M2): mesma chamada da folha; `false` preserva a hibernada
			// histórica (ver o primeiro bloco de folha em `labor_day`).
			double operating = operating_of(city, building, false);
			double plant_payroll = 0.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				plant_payroll += building.education_mix[level] * fill[level]
					* pop.wage_by_level[level];
			}
			if (building.recipe >= 0 || building.input_product >= 0) {
				operating *= std::clamp(city.power_industry_factor, 0.0, 1.0);
			}
			const double paid_wages_units =
				building.jobs * plant_payroll * operating * pay_scale;
			// D-099: a fazenda com plano paga só o que a safra cobre (fator da
			// lavoura em pé/estoque). Vale sobre a folha já limitada pelo
			// caixa da cidade — dinheiro continua conservado.
			const double crop_liquidity = crop_liquidity_factor(city, building,
				building.jobs * plant_payroll * operating
				+ port_to_double(building.opex) * operating);
			const double paid_wages_final = paid_wages_units
				* crop_liquidity;
			building.paid_wages = Money{};
			if (paid_wages_final > 0.0) {
				payroll_buildings.push_back(bi);
				payroll_weights.push_back(paid_wages_final);
			}
			// C1: a folha DEVIDA do dia (já com a redução da safra da D-099) e
			// o que o caixa não cobriu. Essa diferença é SALÁRIO ATRASADO —
			// passivo da firma e ativo das famílias. A folha reduzida pela
			// D-099 (liquidez da lavoura) NÃO é dívida: ela não é devida.
			// O pagamento em si não muda (dinheiro conservado como antes).
			//
			// O estoque é o "a pagar" do PERÍODO CORRENTE (como toda folha em
			// atraso): a folha não paga do dia substitui a anterior. Acumular e
			// liquidar com juros é a C3 (balanço da empresa); fingir que a
			// carência do dia 1 vira uma dívida eterna inflaria o patrimônio
			// das famílias sem lastro. Nada de dinheiro se move aqui.
			if (pay_scale < 1.0) {
				const double due_wages = building.jobs * plant_payroll
					* operating * crop_liquidity;
				building.wage_arrears = port_to_money(
					std::max(0.0, due_wages - paid_wages_final));
			} else {
				building.wage_arrears = Money{};
			}
		}
	}
	// PARTE E (D-116): a folha de serviços segue a energia SERVIDA — a vaga de
	// serviço já nasce limitada por `service_power` (linha ~435) e é esse o
	// valor creditado às famílias. Cobrar a folha CHEIA aqui destruiria a
	// diferença (violação de conservação de dinheiro).
	// R1a: com o caixa unico regional o debito das firmas tem de acontecer ANTES
	// da leitura de liquidez dos servicos - senao os dois leriam o mesmo pool
	// cheio e o pagamento conjunto excederia o caixa. Desligado (default), os
	// caixas sao separados e nenhum numero muda com a antecipacao.
	const double firm_payroll = buildings_payroll * pay_scale;
	const Money payroll_ticks = port_to_money_bounded(firm_payroll,
		firm_available);
	const double payroll_paid = city.firm_pay(
		port_to_double(payroll_ticks), City::kR1Wages);
	const Money payroll_moved = port_to_money(payroll_paid);
	if (!payroll_weights.empty()) {
		const std::vector<Money> parts = split_largest_remainder(
			payroll_moved, payroll_weights);
		for (std::size_t slot = 0; slot < payroll_buildings.size(); ++slot) {
			ws_.buildings[static_cast<std::size_t>(
				payroll_buildings[slot])].paid_wages = parts[slot];
		}
	}
	const double full_service_bill = city.service_jobs * service_power
		* service_payroll_per_job;
	// QA t16 (D-FB-13, ressalva do verificador): assert de que a folha de
	// servicos cabe na receita do dia anterior + caixa disponivel. E' SO'
	// diagnostico (nao muda o pagamento nem o mundo); no caminho ON de
	// `services_demand` e' o gate que impede calibrar o circuito sobre um
	// livro inconsistente (salario publicado x livro do negocio).
	if (ws_.services_demand) {
		// ESCALA leva 1: publica a folha CONTRATADA do setor (postos x
		// potencia x salario por posto). So' leitura para o status; nao entra
		// em nenhuma conta do dia. OFF nao escreve o campo.
		city.service_payroll_full = std::max(0.0, full_service_bill);
		city.service_t16_headroom =
			investment_endogenous::wage_headroom(full_service_bill,
				city.service_revenue_prev, city.service_liquidity());
		if (!investment_endogenous::wage_within_revenue_cash(
				full_service_bill, city.service_revenue_prev,
				city.service_liquidity())) {
			++city.service_t16_violations;
		}
	}
	const double paid_service_bill = std::min(full_service_bill,
		std::max(0.0, city.service_liquidity()));
	// B1 (vazamento residual): o setor de servicos debita o MESMO `Money`
	// que sera' creditado as familias. Antes o debito era o `double` cru e o
	// credito quantizava a soma, criando ate um tick por cidade por dia.
	const Money service_money = port_to_money_bounded(paid_service_bill,
		city.service_liquidity());
	const double service_paid = city.service_pay(
		port_to_double(service_money), City::kR1Wages);
	const Money service_moved = port_to_money(service_paid);
	// C1: atraso da folha do setor de serviços (caixa insuficiente) — passivo
	// das firmas de serviço e ativo das famílias. Vale a mesma regra do
	// período corrente (substitui o do dia anterior). O pagamento não muda.
	{
		const double service_arrears = full_service_bill
			- port_to_double(service_moved);
		city.service_wage_arrears = port_to_money(
			std::max(0.0, service_arrears));
	}
	// C1: o "a pagar" das famílias é a soma das folhas não pagas do período
	// (plantas + serviços). Recalculado aqui — não é um segundo acumulador.
	{
		Money households_arrears = city.service_wage_arrears;
		if (city_index < ws_.buildings_by_city.size()) {
			for (const int bi : ws_.buildings_by_city[city_index]) {
				households_arrears += ws_.buildings[static_cast<std::size_t>(bi)]
					.wage_arrears;
			}
		}
		city.pop.arrears_receivable = households_arrears;
	}
	// Ganchos do laboratório mantidos: `service_wage_adjust` é a velocidade com
	// que o salário pago do setor converge para a média do mercado de trabalho
	// e `service_wage_max` limita o valor (parâmetros de balanceamento, não
	// política). Com os padrões (0,10 e 1,0) o salário acompanha o mercado.
	const double market_service_wage = service_fraction > 1e-12
		? service_contract_wage / std::max(service_fraction, 1e-12) : 0.0;
	if (market_service_wage > 0.0) {
		city.service_wage += (market_service_wage - city.service_wage)
			* std::clamp(ws_.service_wage_adjust, 0.0, 1.0);
	}
	city.service_wage = std::min(
		std::max(0.0, city.service_wage), ws_.service_wage_max);
	city.service_wage_bill = paid_service_bill;
	// A renda por nível é a folha CHEIA por nível. B1: o total efetivo e' a
	// soma dos DOIS `Money` efetivamente debitados (firmas + servicos) e o
	// rateio por maior-resto fecha a soma EXATA; nenhuma segunda quantizacao.
	Money full_level_money = Money{};
	for (int level = 0; level < kEducationLevels; ++level) {
		full_level_money += std::max(Money{}, pop.wage_income_by_level[level]);
	}
	const Money paid_levels = payroll_moved + service_moved;
	std::vector<double> level_weights(kEducationLevels, 0.0);
	for (int level = 0; level < kEducationLevels; ++level) {
		level_weights[static_cast<std::size_t>(level)] =
			std::max(Money{}, pop.wage_income_by_level[level])
				.to_units_double();
	}
	const std::vector<Money> level_parts =
		split_largest_remainder(paid_levels, level_weights);
	Money wage_total = Money{};
	for (int level = 0; level < kEducationLevels; ++level) {
		pop.wage_income_by_level[level] =
			level_parts[static_cast<std::size_t>(level)];
		wage_total += pop.wage_income_by_level[level];
	}
	pop.wage_income = wage_total.to_units_double();
	// R6c: reconcilia o estoque informal com o desemprego final do dia
	// (hires reduzem o pool na mesma fracao; separacoes novas entram no bin
	// 0-3). Sem a flag, nenhuma linha roda e o dia e' o de hoje.
	if (ws_.informality_endogenous) {
		sync_informality_after_labor(city);
	}
	// R6d (D2/D5/D6): passo 5 do desenho - grava a matriz 3x3 da cascata
	// (origem -> slot) e deriva totais/taxas/renda/residuos. O R6c ja' fechou
	// o estoque informal do dia, entao a visao da coorte e' a final. A matriz
	// e' o unico estado; o resto e' leitura. Sem a flag, nada aqui roda.
	if (ws_.underemployment) {
		// Reproduz a MESMA cascata do fim do dia (origem de cima para baixo,
		// slot do proprio nivel para baixo) sobre `employed_by_level`. Usar
		// `assigned` diretamente somaria a semeadura do dia 0 (que acumula);
		// aqui a matriz e' a alocacao efetiva do emprego, na ordem fixa.
		double slot_remaining[kEducationLevels] = {};
		for (int level = 0; level < kEducationLevels; ++level) {
			slot_remaining[level] = std::max(0.0, vacancy[level]);
		}
		double matrix_assigned[kEducationLevels][kEducationLevels] = {};
		for (int origin = kEducationLevels - 1; origin >= 0; --origin) {
			double supply = std::max(0.0, pop.employed_by_level[origin]);
			for (int slot = origin; slot >= 0
					&& supply > underemployment::kEps; --slot) {
				const double take = std::min(supply, slot_remaining[slot]);
				if (take <= 0.0) {
					continue;
				}
				matrix_assigned[origin][slot] += take;
				slot_remaining[slot] -= take;
				supply -= take;
			}
		}
		double matrix[kEducationLevels][kEducationLevels] = {};
		double total = 0.0;
		for (int origin = 0; origin < kEducationLevels; ++origin) {
			for (int slot = 0; slot < origin; ++slot) {
				const double value = underemployment::safe_nonneg(
					matrix_assigned[origin][slot]);
				matrix[origin][slot] = value;
				total += value;
			}
		}
		// Borda: subemprego nunca passa do emprego. A escala e' declarada e
		// preserva a proporcao origem/slot.
		const double employed_total = underemployment::safe_nonneg(
			pop.employed);
		if (total > employed_total + underemployment::kEps
				&& total > underemployment::kEps) {
			const double keep = employed_total / total;
			for (int origin = 0; origin < kEducationLevels; ++origin) {
				for (int slot = 0; slot < origin; ++slot) {
					matrix[origin][slot] *= keep;
				}
			}
		}
		for (int origin = 0; origin < kEducationLevels; ++origin) {
			for (int slot = 0; slot < kEducationLevels; ++slot) {
				pop.underemployed_matrix[origin][slot] = matrix[origin][slot];
			}
		}
		// Promocao efetiva do dia (so' no caminho com pendulo; no dia da
		// semeadura nao houve promocao, foi semeadura).
		for (int level = 0; level < kEducationLevels; ++level) {
			promoted_today[level] = (employment_on && !seeded_today)
				? underemployment::promotion(
					matrix_assigned[level][level], own_prev[level])
				: 0.0;
			pop.underemployed_promoted_today[level] = promoted_today[level];
			pop.underemployed_reserved_today[level] = reserved_today[level];
		}
		pop.underemployed_displaced_today = displaced_today;
		refresh_underemployment(pop);
		pop.underemployment_ready = true;
		pop.underemployment_last_day = ws_.day;
	}
	return pop.wage_income;
}
} // namespace ogs
