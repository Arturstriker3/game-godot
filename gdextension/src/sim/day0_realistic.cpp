// ESCALA leva 4 (D-ESC-11/12/17/18) — seed do dia 0 realista.
//
// SO' roda com `rework.day0_realistic` ON, em mundo NOVO e uma vez. O load
// nunca chama este arquivo: save legado/ON carrega o estado pelo caminho
// normal (§10), sem re-semear. OFF e' no-op byte-identico.
//
// Fluxo:
//   1. forca de trabalho por nacao = soma das cidades (R5d);
//   2. plano de ponto fixo (day0_realistic.h) com shares ILO, u_ILO, w_s;
//   3. rateio nacional -> cidades por forca de trabalho (ordem fixa);
//   4. split informal (D-ESC-18) e contabilidade unica de postos;
//   5. capital de giro W = um dia de folha, transferido da poupanca para o
//      caixa de servico (conservacao; capado pela reserva de comida);
//   6. estoque de firmas formais com jobs agregados (D-ESC-16), capital do
//      caixa existente rateado (soma igual, nenhum dinheiro impresso).
//
// H4 (pool nao-familias, D-ESC-15) ENTRA nesta leva: o seed re-ancora a
// compra intermediaria das firmas + a compra do governo em (1 - phi) x R,
// com os pesos de services.json, e o tick mantem o alvo por transferencia
// (labor/services) enquanto o caixa das fontes sustentar. H5 (comida) fica
// FORA: o seed publica o piso alimentar, mas nao re-ancora preco/necessidade.

#include "sim/day0_realistic.h"

#include "sim/employment.h"
#include "sim/sim_core.h"
#include "sim/sim_labor.h"
#include "sim/sim_types.h"
#include "sim/urban_land.h"
#include "sim/world_state.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace ogs {

namespace {

// D-ESC-16: teto representativo por cidade. O plano publica a razao alvo
// (S_formal/28,5); quando o teto morde, os postos sao agregados na mesma
// firma e o relatorio declara a diferenca. 6.000 x ~60 cidades ~= 360 mil
// objetos, muito abaixo do 1,72 M bruto do USA e ainda com receita/firma
// plausivel para o porte.
constexpr double kDay0MaxFirmsPerCity = 6000.0;

// H4 (D-ESC-15): o pool nao-familias e' dividido entre a compra intermediaria
// das firmas e a compra do governo pelos pesos DECLARADOS de services.json
// (soma de `business_share` e de `government_share`). Nao e' numero novo: a
// mesma tabela que ja' reparte o pool B2B/governo do tick. Sem peso, o pool
// inteiro fica em B2B (compra intermediaria), que e' o canal do H4.
struct PoolWeights {
	double b2b = 1.0;
	double government = 0.0;
};

PoolWeights service_pool_weights(const std::vector<ServiceSector>& sectors) {
	double business = 0.0;
	double government = 0.0;
	for (const ServiceSector& definition : sectors) {
		business += std::max(0.0, definition.business_share);
		government += std::max(0.0, definition.government_share);
	}
	const double total = business + government;
	PoolWeights out;
	if (total > 1e-9) {
		out.b2b = std::clamp(business / total, 0.0, 1.0);
		out.government = std::clamp(government / total, 0.0, 1.0);
	}
	return out;
}

double service_jobs_per_unit(const ServiceSector& definition) {
	return definition.jobs_per_unit > 1e-9 ? definition.jobs_per_unit : 1.0;
}

unsigned long long service_name_seed(const std::string& city,
		const std::string& sector, int id) {
	unsigned long long seed = 1469598103934665603ULL;
	auto mix = [&seed](const std::string& text) {
		for (const char c : text) {
			seed ^= static_cast<unsigned char>(c);
			seed *= 1099511628211ULL;
		}
		seed ^= 0xffULL;
		seed *= 1099511628211ULL;
	};
	mix(city);
	mix(sector);
	mix(std::to_string(id));
	return seed;
}

}  // namespace

void SimCore::set_day0_realistic(bool on) {
	// Configuracao de mundo novo. Desligar depois do mundo nao apaga o estado
	// (o save continua sendo a verdade); apenas impede uma nova semeadura.
	ws_.day0_realistic = on;
	if (!on) {
		ws_.day0_seeded = false;
	}
}

void SimCore::seed_day0_realistic() {
	if (!ws_.day0_realistic || ws_.day0_seeded) {
		return;
	}
	if (!ws_.world_mode) {
		ws_.day0_config_note = "day0_realistic exige world_mode";
		return;
	}
	if (!ws_.sector_employment_2026_loaded) {
		// A guarda de boot do GDScript publica push_error; aqui o status marca
		// no_data e o mundo NAO cai no kServiceShare=0,30.
		ws_.day0_config_note =
			"no_data: sector_employment_2026.json ausente/vazio";
		return;
	}
	if (!ws_.service_wage_seed_loaded) {
		ws_.day0_config_note =
			"no_data: service_wage_seed_2026.json ausente/vazio";
		return;
	}
	// 1. Forca de trabalho por nacao (deterministico: std::map ordena a tag).
	std::map<std::string, double> nation_labor;
	for (const City& city : ws_.cities) {
		if (city.pop.labor_force > day0_realistic::kEps) {
			nation_labor[city.nation] += city.pop.labor_force;
		}
	}
	if (nation_labor.empty()) {
		ws_.day0_config_note = "no_data: nenhuma cidade com forca de trabalho";
		return;
	}
	// 2/3. Plano por nacao e rateio para as cidades.
	ws_.service_businesses.clear();
	ws_.service_businesses.shrink_to_fit();
	ws_.service_aggregates.clear();
	ws_.service_aggregates.shrink_to_fit();
	ws_.service_by_city.assign(ws_.cities.size(), {});
	ws_.service_by_sector.assign(ws_.service_sectors.size(), {});
	ws_.next_service_business_id = 1;
	const PoolWeights pool_weights = service_pool_weights(ws_.service_sectors);
	std::size_t seeded_nations = 0;
	std::string note;
	for (const auto& [nation, labor] : nation_labor) {
		const auto found = ws_.sector_employment_2026.find(nation);
		if (found == ws_.sector_employment_2026.end() || !found->second.valid) {
			if (!note.empty()) {
				note += "; ";
			}
			note += nation + ": sem sector_employment_2026";
			continue;
		}
		const auto rate = ws_.unemployment_rates.find(nation);
		if (rate == ws_.unemployment_rates.end()) {
			if (!note.empty()) {
				note += "; ";
			}
			note += nation + ": sem unemployment_rate";
			continue;
		}
		// D-ESC-12: w_s medido; nacao sem medida usa o proxy declarado do
		// grupo de renda e, sem grupo, a mediana global. Nunca 0,15 silencioso.
		double wage = 0.0;
		const auto measured = ws_.service_wage_seed.find(nation);
		if (measured != ws_.service_wage_seed.end()) {
			wage = measured->second;
		} else {
			const auto group = ws_.income_groups.find(nation);
			if (group != ws_.income_groups.end()) {
				const auto proxy =
					ws_.service_wage_seed_by_group.find(group->second);
				if (proxy != ws_.service_wage_seed_by_group.end()) {
					wage = proxy->second;
				}
			}
			if (wage <= day0_realistic::kEps) {
				wage = ws_.service_wage_seed_global;
			}
		}
		if (wage <= day0_realistic::kEps) {
			if (!note.empty()) {
				note += "; ";
			}
			note += nation + ": sem w_s";
			continue;
		}
		// Piso do consumo: comida do dia aos precos da cidade (pelo menos a
		// primeira cidade da nacao; o piso e' nacional no desenho).
		double food_daily = 0.0;
		double sigma = 1.0;
		for (const City& city : ws_.cities) {
			if (city.nation != nation) {
				continue;
			}
			sigma = nation_service_share(city);
			const double need = std::max(0.0,
				city.simulation_population * kNeedPerCapita);
			double local_cost = 0.0;
			double import_cost = 0.0;
			double per_ge = 0.0;
			food_basket_cost(city, need, local_cost, import_cost, per_ge);
			food_daily = need * per_ge;
			break;
		}
		day0_realistic::Inputs in;
		in.labor_force = labor;
		in.unemployment_rate = rate->second;
		in.agriculture_share = found->second.agriculture;
		in.industry_share = found->second.industry;
		in.services_share = found->second.services;
		in.informal_share = 0.0;  // por cidade (B7 e' cidade/estrato)
		in.service_wage = wage;
		in.sigma = std::clamp(sigma, 0.01, 1.0);
		in.food_spend = std::max(0.0, food_daily);
		const day0_realistic::Plan national = day0_realistic::plan(in,
			day0_realistic::kJobsPerFirm, 0.0);
		if (!national.valid) {
			if (!note.empty()) {
				note += "; ";
			}
			note += nation + ": " + national.error;
			continue;
		}
		++seeded_nations;
		// Rateio deterministico pela forca da cidade (mesma ordem do vetor).
		for (std::size_t city_index = 0; city_index < ws_.cities.size();
				++city_index) {
			City& city = ws_.cities[city_index];
			if (city.nation != nation) {
				continue;
			}
			const double weight = labor > day0_realistic::kEps
				? city.pop.labor_force / labor : 0.0;
			if (weight <= 0.0) {
				continue;
			}
			const double informal = std::clamp(nation_informal_base(city),
				0.0, 0.999999);
			const double service_jobs = national.service_jobs * weight;
			double informal_jobs = service_jobs * informal;
			double formal_jobs = std::max(0.0,
				service_jobs - informal_jobs);
			// FIX (ESCALA §12.13): o estoque formal do dia 0 tem de caber na
			// zona COMERCIAL. O agregado (D-MEM-01) ocupa o mesmo envelope que
			// as firmas individuais; se a cidade nao comporta, o excedente e'
			// DECLARADO — sai do formal, entra no split informal (nunca some) e
			// o motivo fica no `day0_config_note`.
			double com_overflow = 0.0;
			if (ws_.service_tail_aggregate && !ws_.land.empty()
					&& ws_.land.size() == ws_.cities.size()) {
				const double capacity = urban_land::zone_capacity_for(
					ws_, city_index, ZONE_COM);
				const double usage = urban_land::zone_usage(
					ws_, city_index, ZONE_COM);
				const double room = std::max(0.0, capacity - usage);
				if (formal_jobs > room) {
					com_overflow = formal_jobs - room;
					formal_jobs = room;
					// Sinaliza a prefeitura (W2): faltou zona, nao demanda.
					urban_land::signal_zone_demand(
						ws_.land[city_index], ZONE_COM);
					if (!note.empty()) {
						note += "; ";
					}
					note += city.id + ": com cheio: "
						+ std::to_string(static_cast<long long>(
							std::llround(com_overflow)))
						+ " postos formais -> informal";
				}
			}
			if (com_overflow > 0.0) {
				informal_jobs += com_overflow;
			}
			city.service_jobs = service_jobs;
			city.service_jobs_formal = formal_jobs;
			city.service_jobs_informal = informal_jobs;
			city.service_jobs_legacy = 0.0;
			city.service_wage = wage;
			// C-WAGE-SEED (ESCALA §14.6): o `w_s` do desenho E' o salario da
			// folha. A folha do tick le `pop.wage_by_level`, nao
			// `city.service_wage`; semear um e nao o outro deixava o dia 1
			// pagar com o palpite inicial e o dia 2 reancorar na TFP (salto
			// 3,4x). Distribui `w_s` pela razao de escolaridade DECLARADA de
			// modo que a folha por posto (Sigma mix x salario) seja `w_s`, e
			// marca a ancora para o `update_wages` usar a rigidez em vez de
			// entrar direto no primeiro dia.
			double wage_weight = 0.0;
			for (int level = 0; level < kEducationLevels; ++level) {
				wage_weight += kLaborServiceMix[level]
					* kLaborWageRatio[level];
			}
			if (wage_weight > 1e-9) {
				for (int level = 0; level < kEducationLevels; ++level) {
					city.pop.wage_by_level[level] = wage
						* kLaborWageRatio[level] / wage_weight;
				}
			}
			city.pop.wage_anchored = true;
			city.day0_service_jobs_ilo = service_jobs;
			city.day0_industry_jobs_ilo = national.industry_jobs * weight;
			city.day0_agri_jobs_ilo = national.agriculture_jobs * weight;
			// C1 (ESCALA §15.4-A): o alvo ILOSTAT (UNE_DEAP) e' taxa do
			// DESEMPREGO, nao a fracao absorvida. A formula antiga
			// `u_alvo/(1 - informal)` estourava >= 1 em 8 nacoes (AGO, MWI,
			// LSO, SDN, TCD, GAB, BFA, BWA) e o clamp zerava o emprego ja' no
			// dia 0. `u_formal = u_alvo`; o estoque informal continua separado
			// (service_jobs_informal no serviço e o bloco B7 endogeno), com a
			// semantica de EMP_NIFL = share do emprego, nao absorcao.
			const double lf = std::max(0.0, city.pop.labor_force);
			const double formal_u = rate->second * lf;
			city.pop.unemployed = std::clamp(formal_u, 0.0, lf);
			city.pop.employed = std::max(0.0, lf - city.pop.unemployed);
			for (int level = 0; level < kEducationLevels; ++level) {
				const double level_force =
					std::max(0.0, city.pop.labor_force_by_level[level]);
				const double level_unemployed = lf > 1e-9
					? std::min(level_force,
						city.pop.unemployed * level_force / lf) : 0.0;
				city.pop.unemployed_by_level[level] = level_unemployed;
				city.pop.employed_by_level[level] = std::max(0.0,
					level_force - level_unemployed);
			}
			// D-ESC-14 + C-H4-DENOM (ESCALA §14.6): W = um dia da folha que o
			// tick realmente paga. A folha do tick usa `city.service_jobs`
			// TOTAL (formal + informal); financiar W/H4 so' sobre o formal
			// re-baselizava o alvo (NGA: 6,8% do desenho). A mesma base nos
			// dois lados (P e W/H4). Transfere so' o que falta no caixa do
			// setor, capado pela poupanca acima da reserva de comida. Nunca
			// imprime: `money_total` fica igual.
			const double working_capital = service_jobs * wage;
			const double cash = std::max(0.0,
				port_to_double(city.service_cash));
			const double need_cash = std::max(0.0, working_capital - cash);
			const double food_reserve = city_food_reserve(city);
			const double surplus = std::max(0.0,
				port_to_double(city.pop.savings) - food_reserve);
			const double transfer = std::min(need_cash, surplus);
			if (transfer > 0.0) {
				const Money charged = charge_households(city.pop,
					port_to_money(transfer));
				city.service_receive(port_to_double(charged));
			}
			city.day0_working_capital = working_capital;
			city.day0_working_capital_transfer = transfer;
			// §17.2 (G2): renda/comida do dia 0 para o alvo de VALOR da
			// industria de bens. Derivado do mesmo plano do servico; nenhum
			// numero novo.
			{
				const double need = std::max(0.0,
					city.simulation_population * kNeedPerCapita);
				double local_cost = 0.0;
				double import_cost = 0.0;
				double per_ge = 0.0;
				food_basket_cost(city, need, local_cost, import_cost, per_ge);
				city.day0_food_spend_value = need * per_ge;
			}
			city.day0_household_income = national.income * weight;
			// ------------------------------------------------------------------
			// H4 (D-ESC-15) - POOL NAO-FAMILIAS RE-ANCorado na receita.
			// O ponto fixo pede R = P/h; as familias pagam phi x R e o resto
			// (1-phi) x R tem de vir de B2B + governo. No seed essa compra e'
			// transferencia (firm_liquidity/government_budget -> service_cash),
			// nunca emissao. O peso B2B/governo vem da propria services.json.
			// O top-up diario (labor/services) mantem o alvo enquanto o caixa
			// das fontes sustentar; o cap e' a prova do gate.
			// ------------------------------------------------------------------
			const double service_revenue_target =
				working_capital / day0_realistic::kSeedPayrollShare;
			const double nonhousehold_target =
				(1.0 - day0_realistic::kSeedHouseholdShare)
				* service_revenue_target;
			const double b2b_target = nonhousehold_target
				* pool_weights.b2b;
			const double government_target = nonhousehold_target
				* pool_weights.government;
			const double b2b_room = std::max(0.0, city.firm_liquidity());
			const double b2b_paid = b2b_target > 0.0
				? city.firm_pay(std::min(b2b_target, b2b_room)) : 0.0;
			if (b2b_paid > 0.0) {
				city.service_receive(b2b_paid);
				city.opex_revenue += b2b_paid;
			}
			double government_room =
				std::max(0.0, port_to_double(city.government_budget));
			if (ws_.national_treasury) {
				// Sob o Tesouro o orcamento regional e' LIMITE, nao dinheiro:
				// debita o saldo do Tesouro e o contador juntos, para o
				// reconcile nao debitar duas vezes (a identidade do seed fica
				// fechada sem moeda nova).
				const auto treasury_row = ws_.nation_treasury.find(nation);
				const double treasury_cash = treasury_row
					!= ws_.nation_treasury.end()
					? std::max(0.0, port_to_double(treasury_row->second)) : 0.0;
				government_room = std::min(government_room,
					std::min(treasury_cash,
						std::max(0.0,
							city.regional_budget_open_services)));
			}
			const double government_paid = std::min(government_target,
				government_room);
			if (government_paid > 0.0) {
				// D-139 (leva 2): contador e Tesouro debitam o MESMO `Money`;
				// o serviço recebe esse mesmo efetivo.
				const Money paid_money = port_to_money(government_paid);
				city.government_budget = std::max(Money{},
					city.government_budget - paid_money);
				if (ws_.national_treasury) {
					const auto treasury_row = ws_.nation_treasury.find(nation);
					if (treasury_row != ws_.nation_treasury.end()) {
						treasury_row->second = std::max(Money{},
							treasury_row->second - paid_money);
					}
					city.regional_budget_open_services = std::max(0.0,
						city.regional_budget_open_services
						- port_to_double(paid_money));
				}
				city.service_receive(port_to_double(paid_money));
				city.service_government_revenue += port_to_double(paid_money);
			}
			city.day0_service_revenue_target = service_revenue_target;
			city.day0_nonhousehold_target = nonhousehold_target;
			city.day0_b2b_share = pool_weights.b2b;
			city.day0_government_share = pool_weights.government;
			city.day0_b2b_paid = b2b_paid;
			city.day0_government_paid = government_paid;
			city.service_revenue = std::max(0.0,
				port_to_double(city.pop.service_spend))
				+ city.opex_revenue + port_to_double(city.freight_revenue)
				+ city.construction_revenue
				+ city.service_export_revenue
				+ city.service_government_revenue;
			// 6. Firmas formais: razao alvo S_formal/28,5. D-MEM-06: com o
			// agregado a cauda NAO cria objeto por firma, entao o teto de
			// 6.000/cidade (dieta provisoria) e' levantado e a contagem
			// publicada volta a S/28,5. OFF mantem o teto de hoje.
			double firms = formal_jobs / day0_realistic::kJobsPerFirm;
			if (!ws_.service_tail_aggregate && firms > kDay0MaxFirmsPerCity) {
				firms = kDay0MaxFirmsPerCity;
			}
			const int firm_count = formal_jobs > 0.0
				? std::max(1, static_cast<int>(std::llround(firms))) : 0;
			city.day0_firms = firm_count;
			city.service_business_count = firm_count;
			if (firm_count <= 0 || ws_.service_sectors.empty()) {
				city.day0_seeded = true;
				continue;
			}
			// Pesos setoriais: os mesmos do seed de servicos (demanda das
			// familias + B2B + governo/2), normalizados.
			const std::size_t sectors = ws_.service_sectors.size();
			std::vector<double> weights(sectors, 0.0);
			double weight_sum = 0.0;
			for (std::size_t sector = 0; sector < sectors; ++sector) {
				const ServiceSector& definition = ws_.service_sectors[sector];
				double value = std::max(0.0, definition.pop_share[0])
					+ std::max(0.0, definition.pop_share[1]) * 1.4
					+ std::max(0.0, definition.pop_share[2]) * 1.8
					+ std::max(0.0, definition.business_share)
					+ std::max(0.0, definition.government_share) * 0.5;
				if (value <= 0.0) {
					value = 1.0;
				}
				weights[sector] = value;
				weight_sum += value;
			}
			// Maior resto deterministico (desempate por indice do setor).
			std::vector<int> firms_by_sector(sectors, 0);
			std::vector<double> remainder(sectors, 0.0);
			int allocated = 0;
			for (std::size_t sector = 0; sector < sectors; ++sector) {
				const double raw = firm_count * weights[sector] / weight_sum;
				const int base = static_cast<int>(std::floor(raw));
				firms_by_sector[sector] = base;
				remainder[sector] = raw - base;
				allocated += base;
			}
			while (allocated < firm_count) {
				std::size_t best = 0;
				for (std::size_t sector = 1; sector < sectors; ++sector) {
					if (remainder[sector] > remainder[best]) {
						best = sector;
					}
				}
				++firms_by_sector[best];
				remainder[best] = -1.0;
				++allocated;
			}
			const double service_cash = std::max(0.0,
				port_to_double(city.service_cash));
			// C3 corrigido (ESCALA §15.6-A): `V_posted` e' FLUXO de vagas
			// NOVAS (C-MATCH, §14), nao estoque. O fluxo do primeiro tick e' a
			// reposicao natural do E0 semeado (servico + industria +
			// agricultura), `E0 x separacao_dia` — a mesma taxa que decai o
			// legado. A EMA nasce desse fluxo convertido em unidades de demanda
			// (`/ jobs_per_unit`), de modo que o `labor_day` do primeiro tick
			// calcule a MESMA vaga. O estoque (formal + informal + legado) e'
			// emprego ja' ocupado e nao vira vaga: semear o estoque inteiro
			// fazia `service_jobs - posted` clampar em 0 e zerava a folha
			// informal (`labor.cpp`).
			const double separation_day = employment::kSeparationRateMonth
				/ employment::kDaysPerMonth;
			const double seeded_employment = city.day0_service_jobs_ilo
				+ city.day0_industry_jobs_ilo + city.day0_agri_jobs_ilo;
			// C-SEED (ESCALA §15.7.4): v0 = sigma_dia x E0 =
			// sigma_dia x (1 - s*) x L0. E' o PISO do contrato de fluxo: o
			// matching consome v (nao `match x v`) e, abaixo de v0, o
			// `labor.cpp` publica `constrained` com u* implicito.
			const double posted_flow = std::max(0.0,
				seeded_employment * separation_day);
			if (ws_.services_demand) {
				for (int sector = 0; sector < kMaxServiceSectors; ++sector) {
					city.service_demand_ema[sector] = 0.0;
					city.service_v_posted[sector] = 0.0;
				}
			}
			for (std::size_t sector = 0; sector < sectors; ++sector) {
				const ServiceSector& definition = ws_.service_sectors[sector];
				if (ws_.services_demand) {
					const double flow_sector = posted_flow
						* weights[sector] / weight_sum;
					const double per_unit =
						service_jobs_per_unit(definition);
					city.service_demand_ema[sector] = per_unit > 1e-9
						? flow_sector / per_unit : 0.0;
					city.service_v_posted[sector] = flow_sector;
				}
				const int count = firms_by_sector[sector];
				if (count <= 0) {
					continue;
				}
				const double jobs_sector = formal_jobs
					* weights[sector] / weight_sum;
				const double jobs_each = jobs_sector / count;
				const double capital_each = service_cash
					* (jobs_sector / std::max(formal_jobs, 1e-9)) / count;
				if (ws_.service_tail_aggregate) {
					// D-MEM-01: uma linha por cidade x setor; `count` e' a
					// contagem estatistica e os campos sao as somas exatas da
					// cauda que o caminho OFF criaria.
					ServiceAggregate aggregate;
					aggregate.city = city.id;
					aggregate.sector = static_cast<int>(sector);
					aggregate.count = count;
					aggregate.capacity = jobs_sector
						/ service_jobs_per_unit(definition);
					aggregate.jobs = jobs_sector;
					aggregate.workers = jobs_sector;
					aggregate.capital = 0.0;
					aggregate.capital_left = capital_each
						* static_cast<double>(count);
					aggregate.opened_day = 0;
					aggregate.name_seed = service_name_seed(city.id,
						definition.id, 0);
					ws_.service_aggregates.push_back(std::move(aggregate));
					continue;
				}
				for (int index = 0; index < count; ++index) {
					ServiceBusiness business;
					business.id = ws_.next_service_business_id++;
					business.sector = static_cast<int>(sector);
					business.city = city.id;
					business.owner_stratum = kEducationLevels - 1;
					business.capacity = jobs_each
						/ service_jobs_per_unit(definition);
					business.jobs = jobs_each;
					business.workers = jobs_each;
					business.capital = 0.0;
					business.capital_left = capital_each;
					business.opened_day = 0;
					business.name_seed = service_name_seed(city.id,
						definition.id, business.id);
					ws_.service_businesses.push_back(std::move(business));
				}
			}
			if (ws_.services_demand) {
				// Marcador: o `seed_services_demand` do primeiro tick nao
				// reescreve a EMA/V_posted semeados aqui. O publicado e' o
				// FLUXO de vagas novas, nunca o estoque empregado.
				city.service_jobs_posted = posted_flow;
				// C-SEED (ESCALA §15.7.4): o seed entrega o PISO do contrato
				// de fluxo por construcao: v0 = sigma_dia x (1 - s*) x L0 e
				// u* = s* = alvo. Nada `constrained` no dia 0.
				city.service_flow_floor = posted_flow;
				city.service_flow_constrained = false;
				city.service_flow_u_implicit = std::clamp(rate->second,
					0.0, 1.0);
				city.service_demand_day = ws_.day;
			}
			city.day0_seeded = true;
		}
	}
	rebuild_service_indexes();
	ws_.day0_seeded = seeded_nations > 0;
	if (!note.empty()) {
		ws_.day0_config_note = note;
	}
}

}  // namespace ogs
