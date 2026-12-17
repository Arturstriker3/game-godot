// §19 (W3) — MERCADO DE MORADIA. Módulo de domínio do SimCore, como
// freight/logistics/trade: C++ puro (STL via sim_core.h), sem godot_cpp.
//
// A fase roda depois de `phase_income` (comida e necessidades do dia já
// compradas) e ANTES do consumo de life/luxury do dia seguinte: a fase de
// renda reserva o aluguel do dia no orçamento discricionário (depois da
// comida, antes de life/luxury) e esta fase executa a transferência para os
// donos. Por cidade, em ordem determinística:
//   1. depreciação do estoque;
//   2. demanda por padrão (domicílios do estrato, com transbordo para baixo);
//   3. reancoragem do nível de aluguel na renda medida (uma vez) e ajuste
//      mensal por desequilíbrio (passo limitado, teto de ônus de aluguel);
//   4. pagamento diário do aluguel (renda do dia; nunca abaixo da reserva de
//      comida) e repasse aos donos por owner_share + manutenção;
//   5. abertura de obra de moradia na FILA ÚNICA §15 (`start_project`); o
//      avanço/entrega é o tick da construção (construction.cpp) e a conclusão
//      entra por `apply_completed_project`;
//   6. favela só no último caso (falta popular prolongada e nenhuma vaga);
//   7. sinal `housing_stress` por cidade.
//
// Determinístico: laço serial em ordem de cidade, sem acumulador global — o
// resultado é idêntico com threads=1 e 8 (a fase nem usa o pool).
#include "sim_core.h"

#include "bank.h"
#include "housing.h"

#include "profiling.h"
#include "sim_constants.h"

#include <algorithm>
#include <cmath>

namespace {

// Evita NaN/Inf no estado: o invariante do tick reverte um estado corrompido,
// mas a fase não deve produzi-lo.
inline double safe_nonneg(double value) {
	return std::isfinite(value) ? std::max(0.0, value) : 0.0;
}

inline double safe_unit(double value) {
	return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}

// Densidade máxima permitida para o padrão, limitada pelo gabarito da cidade:
// o padrão médio constrói prédio, o alto só torre onde o gabarito permite;
// popular é casa (LOW).
inline int density_for_tier(ogs::Density max_density, int tier) {
	const int low = static_cast<int>(ogs::DENSITY_LOW);
	const int mid = static_cast<int>(ogs::DENSITY_MID);
	const int high = static_cast<int>(ogs::DENSITY_HIGH);
	const int allowed = static_cast<int>(max_density);
	if (tier == ogs::TIER_ALTO) {
		return std::clamp(allowed, low, high);
	}
	if (tier == ogs::TIER_MEDIO) {
		return std::clamp(allowed, low, mid);
	}
	return low;
}

// Soma das unidades do estoque (todas as densidades e padrões).
inline double stock_units(const ogs::CityHousing& house) {
	double total = 0.0;
	for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
			total += safe_nonneg(house.units[density][tier]);
		}
	}
	return total;
}

// Unidades de um padrão somadas em todas as densidades.
inline double tier_units(const ogs::CityHousing& house, int tier) {
	const int t = std::clamp(tier, 0, ogs::TIER_COUNT - 1);
	double total = 0.0;
	for (int density = 0; density < ogs::DENSITY_COUNT; ++density) {
		total += safe_nonneg(house.units[density][t]);
	}
	return total;
}

// R7.4 (secao 6.2.2): ha obra social ou autoconstrucao POPULAR em andamento
// nesta cidade? Autoconstrucao e moradia social continuam com prioridade no
// POPULAR; o incorporador so abre POPULAR quando nenhuma das duas cobre o lote.
inline bool has_popular_self_or_social_project(const ogs::WorldState& ws,
		std::size_t city_index) {
	if (city_index >= ws.cities.size()) {
		return false;
	}
	const std::string& city_id = ws.cities[city_index].id;
	for (const ogs::ConstructionProject& project : ws.construction_projects) {
		if (project.city != city_id
				|| project.kind != ogs::CONSTRUCTION_HOUSING
				|| project.housing_tier != ogs::TIER_POPULAR) {
			continue;
		}
		if (project.housing_owner == ogs::HOUSING_PROJECT_SELF
				|| project.housing_owner == ogs::HOUSING_PROJECT_GOVERNMENT) {
			return true;
		}
	}
	return false;
}

// R7.2 (correcao pos-sonda): preco do mercado ON e' funcao DERIVADA diaria
// (docs/economy/housing_r7.md secao 4.2): min(rent[tier]*12/cap_rate_eff,
// kHousingPriceIncomeMax*renda_anual_do_domicilio). Calculado no ponto unico
// de publicacao/leitura (status e metricas) a partir do aluguel corrente, do
// deficit corrente e da renda corrente. NAO sobrescreve `house.price` (o
// estado legado que alimenta fluxos): preco ON nao move dinheiro e a
// trajectory fica identica ao OFF.
inline void market_prices(const ogs::CityHousing& house, double deficit_pct,
		double income_year, double out[ogs::TIER_COUNT]) {
	const double cap_rate_eff =
		ogs::housing::effective_cap_rate(deficit_pct);
	for (int tier = 0; tier < ogs::TIER_COUNT; ++tier) {
		out[tier] = ogs::housing::market_unit_price(
			house.rent[tier], cap_rate_eff, income_year);
	}
}

} // namespace

namespace ogs {

// ------------------------------------------------------------------
// Fase 5b — aluguel, construção e aperto de moradia.
// ------------------------------------------------------------------
void SimCore::phase_housing() {
	// Sem dado urbano (cenário sintético AGRIA/PORTUS, save anterior ao W0) a
	// fase não existe: ausência explícita, nenhum número é inventado.
	if (ws_.housing.size() < ws_.cities.size()
			|| ws_.land.size() < ws_.cities.size()
			|| ws_.city_gov.size() < ws_.cities.size()) {
		return;
	}
	OGS_SIM_ZONE(kPhaseHousing);
	// R7.3: queima de M1 do servico hipotecario (soma em ticks; registrada
	// uma vez no fim da fase, como o delta bancario da fase de credito).
	Money housing_service_delta{};

	for (std::size_t city_index = 0; city_index < ws_.cities.size();
			++city_index) {
		City& city = ws_.cities[city_index];
		CityHousing& house = ws_.housing[city_index];
		CityLand& land = ws_.land[city_index];
		CityGov& gov = ws_.city_gov[city_index];
		Pop& pop = city.pop;

		// --- 1a. Depreciação do estoque (demolição/substituição) ------------
		const double decay = kUrbanDepreciationPerYear / 365.0;
		for (int density = 0; density < DENSITY_COUNT; ++density) {
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				house.units[density][tier] =
					safe_nonneg(house.units[density][tier] * (1.0 - decay));
			}
		}
		// A condição média acompanha a idade do estoque (0..1).
		house.condition = safe_unit(house.condition - decay);
		// R7.3 (save v50): o vetor aditivo de posse por unidade/tier acompanha
		// a depreciação do estoque SO com `housing_credit` ON (OFF mantem o
		// estado exatamente como veio, bit a bit).
		if (ws_.housing_credit) {
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				for (int owner = 0; owner < OWNER_COUNT; ++owner) {
					house.owner_units[tier][owner] =
						safe_nonneg(house.owner_units[tier][owner])
						* (1.0 - decay);
				}
			}
		}

		// --- 1b. Obras de moradia: sem avanço aqui --------------------------
		// A obra de moradia vive na FILA ÚNICA da cidade
		// (`ws_.construction_projects`, kind CONSTRUCTION_HOUSING). O avanço é o
		// tick do §15 (SimCore::tick_construction) e a entrega entra por
		// housing::apply_completed_project — não há lista própria a percorrer.

		// --- 2. Oferta, demanda e base de domicílios ------------------------
		double supply[TIER_COUNT] = {};
		double stock_total = 0.0;
		for (int density = 0; density < DENSITY_COUNT; ++density) {
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				supply[tier] += house.units[density][tier];
				stock_total += house.units[density][tier];
			}
		}
		if (stock_total <= 0.0) {
			house.housing_stress = 0.0;
			house.stress_days = 0;
			continue;  // cidade sem estoque: não há mercado a simular
		}
		// A fonte define o estoque da cidade como população ÷ tamanho do
		// domicílio E reparte esse estoque por padrão pela MESMA distribuição de
		// renda que define os estratos (housing_stock_by_tier). Então a base de
		// domicílios do mercado é a repartição do estoque carregado: o mundo
		// nasce em equilíbrio e só o desvio (construção, decadência, população)
		// gera aperto/sobra. Copiado UMA vez.
		if (house.households <= 0.0) {
			house.households = stock_total;
		}
		if (house.pop_anchor <= 0.0) {
			house.pop_anchor = std::max(1.0, city.simulation_population);
		}
		double tier_base_sum = 0.0;
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			tier_base_sum += safe_nonneg(house.households_by_tier[tier]);
		}
		if (tier_base_sum <= 0.0) {
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				house.households_by_tier[tier] = supply[tier];
			}
			tier_base_sum = stock_total;
		}
		const double households = safe_nonneg(house.households);
		// A população da cidade escala a demanda (migração do W4 muda esse
		// número; hoje ele é constante e a demanda acompanha o estoque).
		const double population_scale = std::max(0.0,
			city.simulation_population) / std::max(1e-9, house.pop_anchor);
		double demand[TIER_COUNT] = {};
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			demand[tier] = safe_nonneg(house.households_by_tier[tier])
				* population_scale;
		}
		// Filtragem: o excedente de demanda do padrão alto desce para o médio e
		// o do médio desce para o popular. Quem não cabe em padrão algum é falta
		// de moradia de verdade (favela, último caso).
		// R7.4 (QA R7.4 bloqueio 1): guarda o shortage BRUTO por tier antes de
		// filtrar — e' ele que transborda e alimenta o sinal de aperto/evidencia
		// (nao muda nenhuma decisao de construcao).
		double raw_shortage[TIER_COUNT] = {};
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			raw_shortage[tier] = std::max(0.0, demand[tier] - supply[tier]);
		}
		for (int tier = TIER_ALTO; tier > TIER_POPULAR; --tier) {
			const double overflow = std::max(0.0, demand[tier] - supply[tier]);
			demand[tier] -= overflow;
			demand[tier - 1] += overflow;
		}
		const double popular_shortage_units = std::max(0.0,
			demand[TIER_POPULAR] - supply[TIER_POPULAR]);
		const double popular_shortage = popular_shortage_units
			/ std::max(1.0, demand[TIER_POPULAR]);
		// Falta PRÓPRIA do padrão popular (sem o transbordo dos padrões altos):
		// é a única medida que pode abrir favela. Assim a depreciação de 1%/ano
		// do estoque MÉDIO não fabrica falta popular e não gera favela num
		// mercado que só perdeu unidade média (Q-015/B5).
		const double poor_demand_units = std::max(1.0,
			safe_nonneg(house.households_by_tier[TIER_POPULAR])
				* population_scale);
		const double poor_shortage_units = std::max(0.0,
			poor_demand_units - supply[TIER_POPULAR]);
		const double poor_shortage = poor_shortage_units / poor_demand_units;
		double vacancy_units = 0.0;
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			house.vacancy[tier] = std::max(0.0, supply[tier] - demand[tier]);
			vacancy_units += house.vacancy[tier];
		}

		// --- 3. Renda de referência e reserva de comida ---------------------
		// Renda mensal por domicílio (âncora do aluguel) e a reserva de comida
		// que o aluguel NUNCA toca: comida tem prioridade sobre moradia.
		const double income_per_household_month = households > 1e-9
			? safe_nonneg(port_to_double(pop.disposable)) * 30.0 / households
			: 0.0;
		const double food_unit_cost = pop.need > 1e-9
			? safe_nonneg(port_to_double(pop.food_spend)) / pop.need : 0.0;
		const double food_reserve = safe_nonneg(pop.need)
			* kHousingFoodReserveDays * food_unit_cost;
		const double spendable = std::max(0.0,
			safe_nonneg(port_to_double(pop.savings)) - food_reserve);
		// Unidades efetivamente alugadas (inquilinos) - só elas pagam.
		double tenant_units = 0.0;
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			tenant_units += supply[tier]
				* safe_unit(house.tenure[tier][TENURE_RENT]);
		}

		// --- 4. Reancoragem do nível e fechamento do mês --------------------
		// A fonte publica aluguel/preço em USD/m²; o núcleo usa XGS numa escala
		// própria (a renda medida da POP). O nível absoluto da fonte é ~2,7
		// ordens de grandeza acima da renda do núcleo, então o nível é
		// REANCORADO uma única vez na renda medida, preservando o gradiente
		// entre padrões da fonte (médio/alto relativos ao popular).
		if (!house.rent_anchored && income_per_household_month > 1e-9) {
			double base = 0.0;
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				const double rent = safe_nonneg(house.rent[tier]);
				if (rent > 0.0 && (base <= 0.0 || rent < base)) {
					base = rent;
				}
			}
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				double rent = safe_nonneg(house.rent[tier]);
				const double ratio = base > 0.0 ? rent / base : 1.0;
				house.rent_cap_ratio[tier] = std::clamp(ratio, 1.0, 2.5);
				rent = income_per_household_month * kHousingInitialBurden
					* house.rent_cap_ratio[tier];
				house.rent[tier] = safe_nonneg(rent);
				house.price[tier] = house.rent[tier] * 12.0
					/ kUrbanCapRate;
			}
			house.rent_anchored = true;
		}

		// A6: o fechamento do mês (nível de aluguel, incorporadora, favela) roda no
		// dia da cidade (`(dia - índice) % 30 == 0`), não para todas no dia 30. A
		// cobrança do aluguel e o sinal de aperto continuam DIÁRIOS: é o que
		// conserva dinheiro todo dia e mantém a comida à frente do aluguel.
		// `month_period <= 1` = todas as cidades todo dia (interruptor de teste,
		// mesmo sentido dos outros sistemas). `month_marker` guarda a janela
		// acumulada do ônus.
		const int month_period = ws_.cadence.monthly_period;
		const bool month_close = month_period <= 1
			? true
			: cadence_due(ws_.day, city_index, month_period);
		// Favela (ÚLTIMO caso): só quando não há vaga em padrão algum E a falta
		// é da própria POP pobre (> 5% dos domicílios populares) E os pobres
		// estão sem renda para o aluguel (aluguel popular no teto de ônus) ou a
		// falta é severa (≥ 20%: não é preço, é estoque). A depreciação do
		// padrão médio não entra nesta conta (Q-015/B5).
		const bool poor_priced_out = income_per_household_month > 1e-9
			&& house.rent[TIER_POPULAR] >= income_per_household_month
				* kHousingRentBurdenCap;
		const bool slum_conditions =
			vacancy_units <= households * kHousingSlumVacancyMax
			&& poor_shortage > kHousingSlumShortage
			&& (poor_priced_out
				|| poor_shortage >= kHousingSlumSevereShortage);
		house.stress_days = slum_conditions ? house.stress_days + 1 : 0;
		if (month_close) {
			// Fecha o mês: publica o ônus do mês QUE TERMINOU (acumulado cheio)
			// antes de zerar os acumuladores. Ler `rent_paid_month` no meio do
			// mês dava ~20% da fatura sempre (6 dias ÷ 30) — era o defeito de
			// medição que o Q-015/B2 leu como "só 20% é pago" (Q-015 fix).
			if (ws_.housing_credit && house.rent_income_month > 1e-9) {
				// R7.3 (QA R7.3 bloqueio 2): com o perfil ON o ônus do mês é
				// o aluguel pago ÷ renda dos inquilinos ACUMULADA no período
				// (mesma base do teto diário). Assim o ônus fica <= 0.40
				// mesmo quando a renda cai dentro do mês; o denominador de
				// um único dia (fechamento) não representa o mês. O min ao
				// teto absorve o arredondamento ao tick do pagamento diário
				// (`port_to_money_bounded`, até 0,5 tick/dia) que pode somar
				// ~1e-6 acima do teto sem furar a regra diária.
				house.rent_burden = std::min(kHousingRentBurdenCap,
					safe_unit(house.rent_paid_month / house.rent_income_month));
			} else if (income_per_household_month > 0.0) {
				const double tenant_income_month =
					income_per_household_month * tenant_units;
				house.rent_burden = tenant_income_month > 1e-9
					? safe_unit(house.rent_paid_month / tenant_income_month)
					: 0.0;
			} else {
				house.rent_burden = 0.0;
			}
			house.month_marker = ws_.day;
			house.rent_paid_month = 0.0;
			house.rent_income_month = 0.0;
			house.rent_households_month = 0.0;
			house.rent_firms_month = 0.0;
			house.rent_government_month = 0.0;
			house.units_built_month = 0.0;

			// Ônus de MERCADO do mês fechado: fatura mensal (unidades alugadas ×
			// aluguel) ÷ renda mensal dos inquilinos. Usa o nível, não o pago,
			// para o piso não depender de liquidez/fome do dia.
			double bill_month = 0.0;
			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				bill_month += tier_units(house, tier)
					* safe_unit(house.tenure[tier][TENURE_RENT])
					* safe_nonneg(house.rent[tier]);
			}
			const double tenant_income_month =
				income_per_household_month * tenant_units;
			const double market_burden =
				tenant_income_month > 1e-9
					? bill_month / tenant_income_month : 0.0;

			for (int tier = 0; tier < TIER_COUNT; ++tier) {
				// Desequilíbrio relativo no padrão (após a filtragem):
				// positivo = falta de unidade, negativo = sobra.
				const double imbalance = demand[tier] > 1e-9
					? (demand[tier] - supply[tier]) / demand[tier] : 0.0;
				const double step = std::clamp(
					imbalance * kHousingRentElasticity,
					-kHousingRentStepMax, kHousingRentStepMax);
				double rent = safe_nonneg(house.rent[tier]) * (1.0 + step);
				// Piso da faixa de ônus: se o ônus de MERCADO do mês fechado
				// (fatura ÷ renda dos inquilinos, independente do que foi pago)
				// caiu abaixo do piso, o nível é reancorado na renda corrente.
				// É a conversão do nível da fonte (renda de hoje), não um passo
				// de mercado — o passo de mercado é o `step` acima.
				if (market_burden > 0.0
						&& market_burden < kHousingBurdenFloor) {
					const double floor_rent = income_per_household_month
						* kHousingBurdenFloor * house.rent_cap_ratio[tier];
					rent = std::max(rent, floor_rent);
				}
				// Âncora de renda: o aluguel de um domicílio não passa de
				// kHousingRentBurdenCap da renda mensal do domicílio,
				// ponderado pelo gradiente de padrão da fonte.
				const double anchor = income_per_household_month
					* kHousingRentBurdenCap * house.rent_cap_ratio[tier];
				if (anchor > 0.0) {
					rent = std::min(rent, anchor);
				}
				house.rent[tier] = safe_nonneg(rent);
				// §19.6: valor do imóvel = aluguel anual ÷ cap rate.
				// OFF e ON mantem o estado legado (consumido por fluxos
				// existentes como land_price e patrimônio); o preco ON e'
				// derivado diariamente na leitura/publicacao (market_metrics
				// e status), sem tocar dinheiro nem mudar a trajectory.
				house.price[tier] = house.rent[tier] * 12.0
					/ kUrbanCapRate;
			}
		}

		// --- 4b. R7.3: venda a vista FIRM -> HOUSEHOLD ----------------------
		// SO com `rework.housing_credit` ON (que exige housing_market e
		// housing_rating no load). Compra avaliada no fechamento mensal da
		// cidade (uma unidade por quintil elegivel por mes); roda ANTES do
		// pagamento do aluguel para o comprador deixar de pagar o aluguel da
		// unidade no mesmo dia e o rateio de owner_share ja sair coerente.
		if (month_close && ws_.housing_credit) {
			housing::cash_sales_month(ws_, *this, city_index);
			bank::originate_housing_month(ws_, *this, city_index);
			// R7.3 etapa 3: depois de kReoHoldingDays sem venda, o banco
			// leiloa o REO remanescente com o desconto de crise existente.
			bank::auction_reo_month(ws_, *this, city_index);
		}

		// --- 5. Pagamento do aluguel ---------------------------------------
		// Aluguel cobrado da RENDA do dia: a fase de renda já reservou
		// `daily_rent_obligation` no orçamento discricionário (depois da comida,
		// antes de life/luxury). Aqui a obrigação é transferida aos donos; o
		// pagamento nunca passa da poupança acima da reserva de comida (se a
		// comida consumiu o orçamento, o aluguel do dia fica em falta — comida
		// primeiro). O que falta não vira dívida inventada.
		const double due = safe_nonneg(std::min(
			housing::daily_rent_obligation(ws_, city_index), spendable));
		// B2: o aluguel é pago pelos INQUILINOS de cada quintil (posse do §19
		// por estrato), limitado à poupança de cada um. O que a soma não cobre
		// fica em falta — comida e reserva primeiro (nunca dívida inventada).
		double paid = due;
		if (due > 0.0 && pop.strata_ready) {
			double weight[kIncomeStrata] = {};
			double weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				weight[s] = std::max(0.0, pop.stratum_people[s])
					* safe_unit(pop.stratum_tenure[s][TENURE_RENT]);
				weight_total += weight[s];
			}
			if (weight_total <= 1e-9) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					weight[s] = std::max(Money{}, pop.stratum_savings[s])
						.to_units_double();
					weight_total += weight[s];
				}
			}
			double capacity[kIncomeStrata] = {};
			double capacity_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = weight_total > 1e-9
					? due * weight[s] / weight_total : 0.0;
				capacity[s] = std::min(share,
					std::max(Money{}, pop.stratum_savings[s]).to_units_double());
				capacity_total += capacity[s];
			}
			paid = std::min(due, capacity_total);
			const double scale = capacity_total > 1e-9 && paid < capacity_total
				? paid / capacity_total : 1.0;
			// B1: o aluguel e' debitado em ticks; o rateio por maior-resto
			// sobre as parcelas devidas fecha a soma EXATA e nunca passa do
			// saldo do quintil.
			std::vector<double> amount_weights(kIncomeStrata, 0.0);
			for (int s = 0; s < kIncomeStrata; ++s) {
				amount_weights[static_cast<std::size_t>(s)] =
					capacity[s] * scale;
			}
			const Money paid_money = port_to_money_bounded(paid, port_to_double(
				household_savings_sum(pop)));
			const std::vector<Money> parts = split_largest_remainder(
				paid_money, amount_weights);
			// B1 (vazamento residual): dono e manutencao recebem o MESMO
			// `Money` debitado dos quintis; antes a contraparte usava o
			// `double` cru e criava ate um tick por cidade.
			// d361/D-142: o clamp por quintil pode descartar 1 tick quando
			// um quintil ja' esta' no teto e recebe o maior-resto; o efetivo
			// debitado e' a soma dos debitos reais (o mesmo `Money` segue ao
			// rateio dos donos — pedido nunca excede o efetivo).
			Money debited{};
			for (int s = 0; s < kIncomeStrata; ++s) {
				const Money part = parts[static_cast<std::size_t>(s)];
				const Money available = std::max(Money{},
					pop.stratum_savings[s]);
				const Money debit = std::min(part, available);
				pop.stratum_savings[s] = available - debit;
				pop.stratum_rent_paid[s] += debit.to_units_double();
				debited += debit;
			}
			paid = port_to_double(debited);
			// B1: o escalar e' o cache da soma (soma exata em ticks).
			pop.savings = household_savings_sum(pop);
		} else if (paid > 0.0) {
			const Money paid_money = port_to_money(paid);
			pop.savings = pop.savings - paid_money;
			paid = port_to_double(paid_money);
		}
		house.rent_paid_today = paid;
		if (paid > 0.0) {
			// Manutenção: os donos pagam a conservação do estoque ao setor de
			// serviços (reparos). Fração declarada do aluguel — o valor de
			// reposição do estoque é ordens de grandeza maior que a moeda em
			// circulação, então a manutenção só pode sair da renda dele.
			const double maintenance_weight = kHousingMaintenanceShare;
			const double net_weight = 1.0 - maintenance_weight;
			double share_house = safe_unit(house.owner_share[OWNER_HOUSEHOLD]);
			double share_firm = safe_unit(house.owner_share[OWNER_FIRM]);
			double share_gov = safe_unit(house.owner_share[OWNER_GOVERNMENT]);
			const double share_sum = share_house + share_firm + share_gov;
			if (share_sum <= 1e-9) {
				share_house = 1.0;
				share_firm = 0.0;
				share_gov = 0.0;
			} else {
				share_house /= share_sum;
				share_firm /= share_sum;
				share_gov /= share_sum;
			}
			// Família dona → renda de capital da POP (creditada no próximo dia,
			// como o lucro distribuído); empresa → caixa das firmas; prefeitura
			// → caixa municipal (despesa do W2). Tudo é transferência: o
			// dinheiro total não muda. B1 (vazamento residual): manutenção,
			// famílias, firmas e prefeitura usam o MESMO `Money` debitado dos
			// quintis, rateado por maior-resto (soma exata por construção).
			// R7.3 etapa 3: unidades REO dos bancos recebem a fatia de dono
			// correspondente (mesma fatia FIRM, trocando só o destinatário
			// para bank.cash; soma-zero). Sem REO/flag OFF os 4 pesos são
			// exatamente os de antes (OFF bit a bit).
			std::vector<std::string> reo_bank_ids;
			std::vector<double> reo_bank_weights;
			double firm_left_weight = net_weight * share_firm;
			if (ws_.housing_credit) {
				double firm_units_total = 0.0;
				for (int tier = 0; tier < TIER_COUNT; ++tier) {
					firm_units_total += safe_nonneg(
						house.owner_units[tier][OWNER_FIRM]);
				}
				double reo_units_total = 0.0;
				for (const auto& row : ws_.banks) {
					const Bank& bank = row.second;
					if (city_index >= bank.reo_units.size()) {
						continue;
					}
					double units = 0.0;
					for (int tier = 0; tier < TIER_COUNT; ++tier) {
						units += safe_nonneg(bank.reo_units[city_index][tier]);
					}
					if (units <= 1e-12) {
						continue;
					}
					reo_bank_ids.push_back(row.first);
					reo_bank_weights.push_back(units);
					reo_units_total += units;
				}
				if (reo_units_total > 1e-12 && firm_units_total > 1e-12) {
					const double firm_weight = net_weight * share_firm;
					for (double& weight : reo_bank_weights) {
						weight = firm_weight * (weight / firm_units_total);
					}
					const double bank_total = firm_weight
						* (reo_units_total / firm_units_total);
					firm_left_weight = std::max(0.0,
						firm_weight - bank_total);
				} else {
					reo_bank_ids.clear();
					reo_bank_weights.clear();
				}
			}
			std::vector<double> rent_weights{maintenance_weight,
				net_weight * share_house, firm_left_weight,
				net_weight * share_gov};
			if (!reo_bank_ids.empty()) {
				rent_weights.insert(rent_weights.end(),
					reo_bank_weights.begin(), reo_bank_weights.end());
			}
			const std::vector<Money> parts = split_largest_remainder(
				port_to_money(paid), rent_weights);
			const double maintenance = port_to_double(parts[0]);
			const double to_households = port_to_double(parts[1]);
			const double to_firms = port_to_double(parts[2]);
			const double to_government = port_to_double(parts[3]);
			city.service_receive(maintenance);
			city.rent_income_next += parts[1];
			if (ws_.housing_credit) {
				// R7.3: o aluguel que o rateio manda as familias (dono
				// HOUSEHOLD) em vez do pool de firmas; estatistica em Money
				// no manifesto money_paths.json (aluguel redirecionado).
				house.rent_redirected += parts[1];
			}
			city.firm_receive(to_firms);
			gov.cash += parts[3];
			for (std::size_t i = 0; i < reo_bank_ids.size(); ++i) {
				const Money to_bank = parts[4 + i];
				if (to_bank.ticks <= 0) {
					continue;
				}
				const auto bank_found = ws_.banks.find(reo_bank_ids[i]);
				if (bank_found == ws_.banks.end()) {
					continue;
				}
				bank_found->second.cash += to_bank;
				house.reo_rent_to_bank += to_bank;
			}
			house.rent_households_month += to_households;
			house.rent_firms_month += to_firms;
			house.rent_government_month += to_government;
			house.rent_paid_month += paid;
		}

		// --- 5a. R7.3: servico diario do perfil hipotecario ---------------
		// Depois do aluguel (comida > aluguel > hipoteca, I9) e antes do
		// historico de credito (5b le a parcela paga/devida do dia). A fase
		// bancaria (`bank::phase`) tambem chama o servico; a guarda
		// `service_day` torna a chamada idempotente no mesmo dia.
		bool housing_serviced = false;
		if (ws_.housing_credit) {
			housing_serviced = bank::service_housing_loans_city(ws_, *this,
				city_index, &housing_service_delta);
		}

		// --- 5b. R7.1: historico de credito do tomador (EMA H=90) -----------
		// Cosmetico (nao cria nem move Money): le o aluguel efetivamente pago
		// (`stratum_rent_paid`) contra a obrigacao reservada do dia
		// (`stratum_rent_bill`, preenchida em income.cpp). SO roda com
		// `rework.housing_rating` ON; OFF deixa o campo em 0.5 e o mundo
		// continua byte a byte.
		if (ws_.housing_rating
				&& (!ws_.housing_credit || housing_serviced)) {
			housing::update_credit_history(pop);
		}
		// R7.3 etapa 3: no dia do calote o historico do quintil fica em 0
		// (a EMA nao pode desfazer a queda no mesmo fechamento).
		if (ws_.housing_credit) {
			for (int s = 0; s < kIncomeStrata; ++s) {
				if (house.credit_default_day[s] == ws_.day) {
					pop.stratum_credit_history[s] = 0.0;
				}
			}
		}

		// --- 6. Construção de moradia (fila única §15, kind HOUSING) --------
		if (month_close) {
			// R7.4: com `rework.housing_supply` ON o gatilho compara o preco
			// derivado diario da secao 4.2 (mercado ligado) com o custo; OFF
			// mantem o `house.price` legado byte a bit.
			double supply_price[TIER_COUNT] = {};
			if (ws_.housing_supply) {
				const double deficit_pct = std::clamp(
					std::max(0.0, households - stock_total)
						/ std::max(1.0, households),
					0.0, 1.0);
				const double income_year = income_per_household_month * 12.0;
				market_prices(house, deficit_pct, income_year, supply_price);
			} else {
				for (int tier = 0; tier < TIER_COUNT; ++tier) {
					supply_price[tier] = house.price[tier];
				}
			}
			// Incorporadora: constrói MID/ALTO quando há falta E o preço cobre
			// o custo com margem. O custo é expresso em ANOS DE ALUGUEL do
			// padrão (parâmetro declarado, independente da escala monetária do
			// mundo) mais a terra da zona residencial (W1 move o land_price).
			for (int tier = TIER_MEDIO; tier <= TIER_ALTO; ++tier) {
				const double shortage = std::max(0.0, demand[tier] - supply[tier]);
				// R7.4 (QA R7.4 bloqueio 1): o shortage MID/ALTO BRUTO (antes
				// da filtragem) e' o que transborda para o popular; publica
				// cidades/eventos e o motivo de bloqueio no --housing-check
				// (diagnostico de runtime, so com a flag ON; OFF inerte).
				if (ws_.housing_supply && raw_shortage[tier] > 0.0) {
					house.supply_tier_shortage_seen[tier] = true;
					++house.supply_tier_shortage_events[tier];
				}
				if (housing::project_count(ws_, city_index)
						>= kHousingMaxProjects) {
					if (ws_.housing_supply) {
						++house.supply_tier_blocked_slot[tier];
					}
					// Sem vaga: `continue` (em vez de `break`) conta o
					// bloqueio nos dois tiers sem mudar nenhuma decisao (o
					// contador de projetos nao diminui dentro do laco).
					continue;
				}
				// R7.4 (secao 6.2.1): desired_units = max(shortage_units,
				// alpha + stock[tier] * kHousingReplacementShare *
				// kUrbanDepreciationPerYear / 12). O termo aditivo `alpha` da
				// spec nao tem valor definido no documento e e' tomado como 0
				// (nao se inventa default). OFF mantem desired = shortage.
				double desired = shortage;
				int supply_trigger = 0;
				if (ws_.housing_supply) {
					const double replacement = supply[tier]
						* kHousingReplacementShare
						* kUrbanDepreciationPerYear / 12.0;
					desired = std::max(shortage, replacement);
					supply_trigger = replacement > shortage ? 1 : 0;
				}
				if (desired <= 0.0) {
					continue;
				}
				const int density = density_for_tier(
					land.max_density[ZONE_RES], tier);
				const double cost_unit = housing::build_cost_unit(
					ws_, city_index, density, tier);
				if (cost_unit <= 0.0) {
					if (ws_.housing_supply) {
						++house.supply_tier_blocked_cost[tier];
					}
					continue;
				}
				if (supply_price[tier]
						< cost_unit * (1.0 + kHousingDeveloperMargin)) {
					if (ws_.housing_supply) {
						++house.supply_tier_blocked_price[tier];
					}
					continue;
				}
				const double short_batch = std::min(desired,
					demand[tier] * kHousingBatchShare);
				// O caixa das firmas limita o lote: a incorporadora não abre
				// obra que não pode pagar (sem isso a falta de caixa viraria
				// um no-op silencioso em start_project). Mínimo de 1 unidade.
				const double units = std::min(short_batch,
					std::max(0.0, city.firm_liquidity()) / cost_unit);
				if (units < 1.0) {
					if (ws_.housing_supply) {
						++house.supply_tier_blocked_cash[tier];
					}
					continue;
				}
				// A obra entra na fila única; o tick do §15 compra material,
				// paga o setor e entrega as unidades ao fim do prazo.
				const bool started = housing::start_project(ws_, *this,
					city_index, HOUSING_PROJECT_PRIVATE, density, tier, units);
				if (ws_.housing_supply) {
					if (started) {
						++house.supply_dev_projects[tier][supply_trigger];
						house.supply_dev_units[tier][supply_trigger] += units;
					} else {
						++house.supply_tier_blocked_start[tier];
					}
				}
			}
			// Autoconstrução da POP: só o padrão popular, só com falta e só com
			// a poupança acima da reserva de comida (a comida vem primeiro).
			if (popular_shortage > 0.02
					&& housing::project_count(ws_, city_index)
						< kHousingMaxProjects) {
				const double cost_unit = housing::build_cost_unit(
					ws_, city_index, DENSITY_LOW, TIER_POPULAR);
				const double units = std::min(popular_shortage_units,
					supply[TIER_POPULAR] * kHousingSelfBuildShare);
				const double cost = units * cost_unit;
				// Não compromete mais de um quarto da folga de poupança.
				if (cost > 0.0 && cost * 4.0 <= spendable) {
					housing::start_project(ws_, *this, city_index,
						HOUSING_PROJECT_SELF, DENSITY_LOW, TIER_POPULAR, units);
				}
			}
			// R7.4 (secao 6.2.2): o incorporador tambem pode abrir POPULAR,
			// com o lucro normal, quando a falta popular persiste
			// (`poor_shortage > kHousingSlumShortage`) e nao ha obra social
			// nem autoconstrucao cobrindo o lote. Roda DEPOIS da
			// autoconstrucao (prioridade POPULAR); OFF nao entra aqui.
			if (ws_.housing_supply && poor_shortage > kHousingSlumShortage) {
				++house.supply_poor_above_events;
				const bool covered_popular =
					has_popular_self_or_social_project(ws_, city_index);
				if (covered_popular) {
					++house.supply_popular_blocked_self_social;
				} else if (housing::project_count(ws_, city_index)
						>= kHousingMaxProjects) {
					++house.supply_popular_blocked_slot;
				} else {
					const int tier = TIER_POPULAR;
					const double shortage = std::max(0.0,
						demand[tier] - supply[tier]);
					const double replacement = supply[tier]
						* kHousingReplacementShare
						* kUrbanDepreciationPerYear / 12.0;
					const double desired = std::max(shortage, replacement);
					const int supply_trigger =
						replacement > shortage ? 1 : 0;
					if (desired > 0.0) {
						const int density = density_for_tier(
							land.max_density[ZONE_RES], tier);
						const double cost_unit = housing::build_cost_unit(
							ws_, city_index, density, tier);
						if (cost_unit > 0.0
								&& supply_price[tier] >= cost_unit
									* (1.0 + kHousingDeveloperMargin)) {
							const double short_batch = std::min(desired,
								demand[tier] * kHousingBatchShare);
							const double units = std::min(short_batch,
								std::max(0.0, city.firm_liquidity())
									/ cost_unit);
							if (units >= 1.0
									&& housing::start_project(ws_, *this,
										city_index, HOUSING_PROJECT_PRIVATE,
										density, tier, units)) {
								++house.supply_dev_projects[tier][supply_trigger];
								house.supply_dev_units[tier][supply_trigger] += units;
								++house.supply_popular_dev_projects;
								house.supply_popular_dev_units += units;
							} else {
								++house.supply_popular_blocked_units;
							}
						} else {
							++house.supply_popular_blocked_price;
						}
					}
				}
			}
		}

		// --- 7. Favela (ÚLTIMO caso) ---------------------------------------
		// Só abre área informal quando a falta popular é grande, não há vaga em
		// padrão algum e o aperto já dura kHousingSlumDays dias seguidos.
		if (month_close && house.stress_days >= kHousingSlumDays
				&& slum_conditions) {
			double added = std::min(popular_shortage_units,
				demand[TIER_POPULAR] * kHousingSlumShare);
			added = safe_nonneg(added);
			if (added >= 1.0) {
				house.units[DENSITY_LOW][TIER_POPULAR] += added;
				if (ws_.housing_credit) {
					house.owner_units[TIER_POPULAR][OWNER_HOUSEHOLD] =
						safe_nonneg(
							house.owner_units[TIER_POPULAR][OWNER_HOUSEHOLD])
						+ added;
				}
				house.informal_units = safe_nonneg(house.informal_units + added);
				land.informal_km2 = safe_nonneg(land.informal_km2
					+ added * kUrbanUnitM2[DENSITY_LOW][TIER_POPULAR]
						/ 1.0e6);
				// Posse: a unidade informal sai do aluguel/da casa própria e a
				// linha do padrão volta a somar 1.
				const double informal = safe_unit(
					house.informal_units
					/ std::max(1.0, supply[TIER_POPULAR] + added));
				const double legal = 1.0 - informal;
				const double own = safe_unit(
					house.tenure[TIER_POPULAR][TENURE_OWN]);
				const double rent = safe_unit(
					house.tenure[TIER_POPULAR][TENURE_RENT]);
				const double legal_sum = own + rent;
				house.tenure[TIER_POPULAR][TENURE_INFORMAL] = informal;
				house.tenure[TIER_POPULAR][TENURE_OWN] = legal_sum > 1e-9
					? own / legal_sum * legal : 0.0;
				house.tenure[TIER_POPULAR][TENURE_RENT] = legal_sum > 1e-9
					? rent / legal_sum * legal : 0.0;
				// Penalidade declarada de satisfação/saúde (moradia precária),
				// proporcional à fatia informal e limitada a 5 p.p.
				pop.needs_satisfaction = safe_unit(pop.needs_satisfaction
					- kHousingSlumSatisfaction * informal);
			}
		}

		// --- 8. Sinal de aperto habitacional -------------------------------
		// 0..1: falta de unidade no padrão popular + ônus de aluguel acima do
		// teto. É o insumo do W4 (migração) e da UI.
		const double burden_excess = income_per_household_month > 0.0
			? std::max(0.0, house.rent_burden - kHousingRentBurdenCap) : 0.0;
		house.housing_stress = safe_unit(
			popular_shortage + burden_excess * 2.0);
		// R7.3 (QA R7.3 bloqueio 2): acumula a base diária de renda dos
		// inquilinos do mês (mesma conta de `daily_rent_obligation`). O
		// fechamento zera o acumulador ANTES do pagamento do dia e esta soma
		// entra depois, cobrindo o mesmo período do `rent_paid_month`.
		if (ws_.housing_credit) {
			house.rent_income_month += income_per_household_month
				* tenant_units / 30.0;
		}
	}
	if (housing_service_delta.ticks != 0) {
		ws_.bank_money_today += port_to_double(housing_service_delta);
	}
}

// ------------------------------------------------------------------
// Moradia na fila única §15 (kind CONSTRUCTION_HOUSING).
// ------------------------------------------------------------------
namespace housing {

// R7.3 (save v50, aditivo): posse por unidade/tier. Ausente no load v49/v48
// (ou em fixture antiga) = default "tudo FIRM" (sem estado R7.3): todas as
// unidades do tier ficam com dono FIRM e households/government zerados.
void ensure_owner_units(CityHousing& house) {
	double total = 0.0;
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		for (int owner = 0; owner < OWNER_COUNT; ++owner) {
			total += safe_nonneg(house.owner_units[tier][owner]);
		}
	}
	if (total > 1e-9) {
		return;
	}
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		for (int owner = 0; owner < OWNER_COUNT; ++owner) {
			house.owner_units[tier][owner] = 0.0;
		}
		house.owner_units[tier][OWNER_FIRM] = tier_units(house, tier);
	}
}

double apply_repossession_transfer(WorldState& ws, std::size_t city_index,
		int stratum, int tier, double units) {
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()) {
		return 0.0;
	}
	City& city = ws.cities[city_index];
	CityHousing& house = ws.housing[city_index];
	Pop& pop = city.pop;
	const double stock_total = stock_units(house);
	if (stock_total <= 0.0) {
		return 0.0;
	}
	ensure_owner_units(house);
	const double requested = std::max(0.0, units);
	if (requested <= 0.0) {
		return 0.0;
	}
	const double have_household = safe_nonneg(
		house.owner_units[tier][OWNER_HOUSEHOLD]);
	const double moved = std::min(requested, have_household);
	if (moved <= 0.0) {
		return 0.0;
	}
	// Posse por unidade/tier: a unidade sai de HOUSEHOLD e volta para FIRM
	// (o banco e' instituicao financeira privada; o estoque segue FIRM).
	house.owner_units[tier][OWNER_HOUSEHOLD] =
		std::max(0.0, have_household - moved);
	house.owner_units[tier][OWNER_FIRM] =
		safe_nonneg(house.owner_units[tier][OWNER_FIRM]) + moved;
	double previous[OWNER_COUNT] = {};
	double previous_sum = 0.0;
	for (int i = 0; i < OWNER_COUNT; ++i) {
		previous[i] = safe_unit(house.owner_share[i]);
		previous_sum += previous[i];
	}
	double units_by_owner[OWNER_COUNT] = {};
	if (previous_sum > 1e-9) {
		for (int i = 0; i < OWNER_COUNT; ++i) {
			units_by_owner[i] = previous[i] / previous_sum * stock_total;
		}
	} else {
		units_by_owner[OWNER_HOUSEHOLD] = stock_total;
	}
	const double move_units = std::min(moved,
		safe_nonneg(units_by_owner[OWNER_HOUSEHOLD]));
	units_by_owner[OWNER_HOUSEHOLD] -= move_units;
	units_by_owner[OWNER_FIRM] += move_units;
	for (int i = 0; i < OWNER_COUNT; ++i) {
		house.owner_share[i] = std::clamp(
			safe_nonneg(units_by_owner[i]) / std::max(1e-9, stock_total),
			0.0, 1.0);
	}
	// Tenure inversa: o tier e o quintil cedem OWN -> RENT na fracao retomada.
	const double tier_stock = std::max(1e-9, tier_units(house, tier));
	const double delta = moved / tier_stock;
	const double tier_own = safe_unit(house.tenure[tier][TENURE_OWN]);
	const double tier_move = std::min(delta, tier_own);
	house.tenure[tier][TENURE_OWN] = std::max(0.0, tier_own - tier_move);
	house.tenure[tier][TENURE_RENT] = std::clamp(
		safe_unit(house.tenure[tier][TENURE_RENT]) + tier_move, 0.0, 1.0);
	const double stratum_own = safe_unit(
		pop.stratum_tenure[stratum][TENURE_OWN]);
	const double stratum_move = std::min(tier_move, stratum_own);
	pop.stratum_tenure[stratum][TENURE_OWN] =
		std::max(0.0, stratum_own - stratum_move);
	pop.stratum_tenure[stratum][TENURE_RENT] = std::clamp(
		safe_unit(pop.stratum_tenure[stratum][TENURE_RENT]) + stratum_move,
		0.0, 1.0);
	return moved;
}

void apply_sale_transfer(WorldState& ws, std::size_t city_index, int stratum,
		int tier, double units) {
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()) {
		return;
	}
	City& city = ws.cities[city_index];
	CityHousing& house = ws.housing[city_index];
	Pop& pop = city.pop;
	const double stock_total = stock_units(house);
	if (stock_total <= 0.0) {
		return;
	}
	ensure_owner_units(house);
	const double moved = std::max(0.0, units);
	if (moved <= 0.0) {
		return;
	}
	// Posse por unidade/tier: a unidade sai de FIRM para HOUSEHOLD.
	house.owner_units[tier][OWNER_FIRM] = std::max(0.0,
		safe_nonneg(house.owner_units[tier][OWNER_FIRM]) - moved);
	house.owner_units[tier][OWNER_HOUSEHOLD] =
		safe_nonneg(house.owner_units[tier][OWNER_HOUSEHOLD]) + moved;
	// owner_share global recomputado em unidades (como
	// apply_completed_project): a fracao comprada sai de FIRM e vai para
	// HOUSEHOLD, com a soma renormalizada para 1 (soma-zero no rateio).
	double previous[OWNER_COUNT] = {};
	double previous_sum = 0.0;
	for (int i = 0; i < OWNER_COUNT; ++i) {
		previous[i] = safe_unit(house.owner_share[i]);
		previous_sum += previous[i];
	}
	double units_by_owner[OWNER_COUNT] = {};
	if (previous_sum > 1e-9) {
		for (int i = 0; i < OWNER_COUNT; ++i) {
			units_by_owner[i] = previous[i] / previous_sum * stock_total;
		}
	} else {
		units_by_owner[OWNER_HOUSEHOLD] = stock_total;
	}
	const double move_units = std::min(moved,
		safe_nonneg(units_by_owner[OWNER_FIRM]));
	units_by_owner[OWNER_FIRM] -= move_units;
	units_by_owner[OWNER_HOUSEHOLD] += move_units;
	for (int i = 0; i < OWNER_COUNT; ++i) {
		house.owner_share[i] = std::clamp(
			safe_nonneg(units_by_owner[i]) / std::max(1e-9, stock_total),
			0.0, 1.0);
	}
	// Tenure: `house.tenure[tier][RENT]` cede a `[OWN]` na fracao comprada
	// e `pop.stratum_tenure[stratum][RENT]` cede a `[OWN]` na mesma fracao.
	const double tier_stock = std::max(1e-9, tier_units(house, tier));
	const double delta = moved / tier_stock;
	const double tier_rent = safe_unit(house.tenure[tier][TENURE_RENT]);
	const double tier_move = std::min(delta, tier_rent);
	house.tenure[tier][TENURE_RENT] =
		std::max(0.0, tier_rent - tier_move);
	house.tenure[tier][TENURE_OWN] = std::clamp(
		safe_unit(house.tenure[tier][TENURE_OWN]) + tier_move, 0.0, 1.0);
	const double stratum_rent = safe_unit(
		pop.stratum_tenure[stratum][TENURE_RENT]);
	const double stratum_move = std::min(tier_move, stratum_rent);
	pop.stratum_tenure[stratum][TENURE_RENT] =
		std::max(0.0, stratum_rent - stratum_move);
	pop.stratum_tenure[stratum][TENURE_OWN] = std::clamp(
		safe_unit(pop.stratum_tenure[stratum][TENURE_OWN]) + stratum_move,
		0.0, 1.0);
}

// R7.0: metricas derivadas (leitura pura; docs/economy/housing_r7.md 4.1).
HousingMetrics metrics(const WorldState& ws, std::size_t city_index) {
	HousingMetrics out;
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()) {
		return out;  // cidade sem dado urbano: ausencia explicita
	}
	const City& city = ws.cities[city_index];
	const CityHousing& house = ws.housing[city_index];
	const Pop& pop = city.pop;
	double supply[TIER_COUNT] = {};
	double stock_total = 0.0;
	for (int density = 0; density < DENSITY_COUNT; ++density) {
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			const double units = safe_nonneg(house.units[density][tier]);
			supply[tier] += units;
			stock_total += units;
		}
	}
	if (stock_total <= 0.0) {
		return out;  // estoque zero = sem dado urbano, como a fase nao roda
	}
	out.valid = true;
	const double households = house.households > 0.0
		? safe_nonneg(house.households) : stock_total;
	out.households = households;
	out.stock_units = stock_total;
	out.deficit_units = std::max(0.0, households - stock_total);
	out.deficit_pct = out.deficit_units / std::max(1.0, households);

	// Mesma demanda filtrada da fase de moradia (sem mutar o estado): os
	// domicilios por padrao escalam pela populacao corrente contra a ancora e
	// o excedente dos padroes altos desce para o medio e o popular.
	double base_by_tier[TIER_COUNT] = {};
	double base_sum = 0.0;
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		base_by_tier[tier] = safe_nonneg(house.households_by_tier[tier]);
		base_sum += base_by_tier[tier];
	}
	if (base_sum <= 0.0) {
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			base_by_tier[tier] = supply[tier];
		}
	}
	const double anchor = house.pop_anchor > 0.0
		? house.pop_anchor : std::max(1.0, city.simulation_population);
	const double population_scale = std::max(0.0,
		city.simulation_population) / std::max(1e-9, anchor);
	double demand[TIER_COUNT] = {};
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		demand[tier] = base_by_tier[tier] * population_scale;
	}
	// R7.4 (QA R7.4 bloqueio 1): falta bruta antes da filtragem (transbordo).
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		out.raw_deficit_by_tier[tier] =
			std::max(0.0, demand[tier] - supply[tier]);
	}
	for (int tier = TIER_ALTO; tier > TIER_POPULAR; --tier) {
		const double overflow = std::max(0.0, demand[tier] - supply[tier]);
		demand[tier] -= overflow;
		demand[tier - 1] += overflow;
	}
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		out.deficit_by_tier[tier] = std::max(0.0, demand[tier] - supply[tier]);
		out.tier_stock[tier] = supply[tier];
	}
	out.shelter_shortfall_units = std::max(0.0,
		demand[TIER_POPULAR] - supply[TIER_POPULAR]);

	// Preco/renda: preco da unidade / renda anual do domicilio (renda mensal
	// por domicilio x 12; a mesma base do aluguel em phase_housing).
	const double income_month = households > 1e-9
		? safe_nonneg(port_to_double(pop.disposable)) * 30.0 / households
		: 0.0;
	const double income_year = income_month * 12.0;
	double market_price[TIER_COUNT] = {};
	if (ws.housing_market) {
		// R7.2: preco ON derivado diariamente (secao 4.2), sem estado novo.
		market_prices(house, std::clamp(out.deficit_pct, 0.0, 1.0),
			income_year, market_price);
	}
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		const double price = ws.housing_market
			? market_price[tier] : house.price[tier];
		out.price_to_income[tier] = income_year > 1e-9
			? safe_nonneg(price) / income_year : 0.0;
	}

	// Abrigo: so' quando Maslow ON (curvas validas, mesmo criterio do status).
	// Sem a flag, ausencia declarada (`shelter_unmet_available = false`).
	const bool maslow_on = ws.people_rework.maslow
		&& ws.people_rework.maslow_elasticity_valid
		&& ws.people_rework.maslow_income_exponent_valid;
	if (maslow_on) {
		double unmet = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double people = safe_nonneg(pop.stratum_people[s]);
			if (people <= 0.0) {
				continue;
			}
			const double bill = safe_nonneg(pop.stratum_rent_bill[s]);
			const double paid = safe_nonneg(pop.stratum_rent_paid[s]);
			const double reach = bill > 1e-9
				? std::clamp(paid / bill, 0.0, 1.0) : 1.0;
			unmet += people * (1.0 - reach);
		}
		out.shelter_unmet_available = true;
		out.shelter_unmet_people = safe_nonneg(unmet);
	}

	// Participacao da construcao de moradia na capacidade diaria do setor:
	// mesma formula da fila unica (construction.cpp). Obra pausada nao usa
	// capacidade; a obra de moradia ativa usa material + mao de obra do dia.
	const double workers = std::max(kConstructionWorkerFloor,
		city.sector_workers[1]);
	const double capacity = workers * kConstructionValuePerWorkerDay;
	out.construction_capacity = capacity;
	double used = 0.0;
	for (const ConstructionProject& project : ws.construction_projects) {
		if (project.kind != CONSTRUCTION_HOUSING
				|| project.city != city.id || project.paused) {
			continue;
		}
		const int duration = std::max(1, project.duration_days);
		double day_cost = port_to_double(project.labor_cost_total)
			/ static_cast<double>(duration);
		for (int m = 0; m < project.material_count; ++m) {
			const int product = project.materials[m];
			if (product < 0 || product >= ws.products) {
				continue;
			}
			const double need = project.material_qty[m]
				/ static_cast<double>(duration);
			day_cost += need * std::max(1e-9, city.markets[product].price);
		}
		if (std::isfinite(day_cost) && day_cost > 0.0) {
			used += day_cost;
		}
	}
	out.construction_used = used;
	out.construction_share = capacity > 1e-9
		? std::clamp(used / capacity, 0.0, 1.0) : 0.0;

	out.housing_stress = safe_unit(house.housing_stress);
	out.informal_units = safe_nonneg(house.informal_units);
	return out;
}

HousingMetrics aggregate_metrics(const std::vector<HousingMetrics>& list) {
	HousingMetrics out;
	double households_sum = 0.0;
	double stress_weighted = 0.0;
	double pti_weight[TIER_COUNT] = {};
	double pti_sum[TIER_COUNT] = {};
	bool any_valid = false;
	bool any_shelter = false;
	double shelter_sum = 0.0;
	for (const HousingMetrics& item : list) {
		if (!item.valid) {
			continue;
		}
		any_valid = true;
		out.deficit_units += item.deficit_units;
		out.shelter_shortfall_units += item.shelter_shortfall_units;
		out.informal_units += item.informal_units;
		out.households += item.households;
		out.stock_units += item.stock_units;
		out.construction_used += item.construction_used;
		out.construction_capacity += item.construction_capacity;
		stress_weighted += item.housing_stress * item.households;
		households_sum += item.households;
		if (item.shelter_unmet_available) {
			any_shelter = true;
			shelter_sum += item.shelter_unmet_people;
		}
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			out.deficit_by_tier[tier] += item.deficit_by_tier[tier];
			out.raw_deficit_by_tier[tier] += item.raw_deficit_by_tier[tier];
			out.tier_stock[tier] += item.tier_stock[tier];
			pti_weight[tier] += item.tier_stock[tier];
			pti_sum[tier] += item.price_to_income[tier]
				* item.tier_stock[tier];
		}
	}
	if (!any_valid) {
		return out;  // nenhuma cidade com dado urbano: ausencia
	}
	out.valid = true;
	out.deficit_pct = out.deficit_units / std::max(1.0, households_sum);
	out.shelter_unmet_available = any_shelter;
	out.shelter_unmet_people = any_shelter ? safe_nonneg(shelter_sum) : 0.0;
	out.housing_stress = households_sum > 1e-9
		? safe_unit(stress_weighted / households_sum) : 0.0;
	out.construction_share = out.construction_capacity > 1e-9
		? std::clamp(out.construction_used / out.construction_capacity,
			0.0, 1.0) : 0.0;
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		out.price_to_income[tier] = pti_weight[tier] > 1e-9
			? pti_sum[tier] / pti_weight[tier] : 0.0;
	}
	return out;
}

double build_cost_unit(const WorldState& ws, std::size_t city_index,
		int density, int tier) {
	if (city_index >= ws.housing.size() || city_index >= ws.land.size()) {
		return 0.0;
	}
	const CityHousing& house = ws.housing[city_index];
	const CityLand& land = ws.land[city_index];
	const int d = std::clamp(density, 0, DENSITY_COUNT - 1);
	const int t = std::clamp(tier, 0, TIER_COUNT - 1);
	const double rent = std::max(0.0, house.rent[t]);
	// Q-015 (integração): a terra que sustenta a unidade é o LOTE
	// (m² construído ÷ FAR da densidade), não a área construída. Sem o FAR o
	// custo da terra em zona de torre (FAR 6) entrava 6× acima do lote real e
	// o preço do solo calibrado (Q-015-C) re-quebrava o gate do incorporador.
	const double far = std::max(1.0, kUrbanFar[d]);
	const double land_area_m2 = kUrbanUnitM2[d][t] / far;
	const double unit_value = rent * 12.0 / kUrbanCapRate;
	const double land_cost = std::min(land_area_m2 * std::max(0.0, land.land_price[ZONE_RES]),
		kHousingLandShareMax * unit_value);
	if (rent <= 0.0 && land_cost <= 0.0) {
		return 0.0;  // sem preço nem terra: ausência explícita
	}
	return rent * 12.0 * kHousingBuildCostYears + land_cost;
}

double daily_rent_obligation(const WorldState& ws, std::size_t city_index) {
	if (city_index >= ws.cities.size() || city_index >= ws.housing.size()) {
		return 0.0;  // sem dado urbano: ausência explícita
	}
	const CityHousing& house = ws.housing[city_index];
	const City& city = ws.cities[city_index];
	const double stock_total = stock_units(house);
	if (stock_total <= 0.0 || !house.rent_anchored) {
		// Sem nível de aluguel em XGS (fonte ainda não reancorada) não há
		// obrigação a reservar: o primeiro tick ancora o nível na renda.
		return 0.0;
	}
	// Fatura mensal dos inquilinos e a renda deles. A fatura usa a posse de
	// ALUGUEL de cada padrão e as unidades do estoque (mesma conta da fase).
	double bill_month = 0.0;
	double tenant_units = 0.0;
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		const double tenants = tier_units(house, tier)
			* safe_unit(house.tenure[tier][TENURE_RENT]);
		tenant_units += tenants;
		bill_month += tenants * safe_nonneg(house.rent[tier]);
	}
	// Mesma base de domicílios da fase: o estoque é a base até o primeiro tick
	// definir `households`.
	const double households = house.households > 0.0
		? safe_nonneg(house.households) : stock_total;
	if (households <= 1e-9 || tenant_units <= 1e-9) {
		return 0.0;
	}
	const double income_per_household_month =
		safe_nonneg(port_to_double(city.pop.disposable)) * 30.0 / households;
	const double tenant_income_day =
		income_per_household_month * tenant_units / 30.0;
	// Aluguel do dia = menor entre a fatura ÷ 30 e o teto de ônus da renda
	// dos inquilinos. É o valor que a fase de renda desconta do orçamento
	// discricionário e que a fase de moradia transfere aos donos.
	return safe_nonneg(std::min(bill_month / 30.0,
		tenant_income_day * kHousingRentBurdenCap));
}

void update_credit_history(Pop& pop) {
	if (!pop.strata_ready) {
		return;
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		// R7.3: a obrigacao do dia soma aluguel e parcela hipotecaria (quando
		// o quintil e' inquilino e proprietario financiado ao mesmo tempo).
		const double bill = safe_nonneg(pop.stratum_rent_bill[s])
			+ safe_nonneg(pop.stratum_mortgage_bill[s]);
		if (bill <= 1e-9) {
			continue;  // sem obrigacao reservada hoje: historico nao muda
		}
		const double paid = safe_nonneg(pop.stratum_rent_paid[s])
			+ safe_nonneg(pop.stratum_mortgage_paid[s]);
		const double on_time = std::clamp(paid / bill, 0.0, 1.0);
		double& history = pop.stratum_credit_history[s];
		const double current = std::isfinite(history)
			? std::clamp(history, 0.0, 1.0) : 0.5;
		history = std::clamp(
			current + (on_time - current) / kHousingCreditHistoryDays,
			0.0, 1.0);
	}
}

const char* credit_rating_class(double score) {
	const double value = std::isfinite(score) ? score : 0.0;
	if (value >= kHousingRatingCutA) {
		return "A";
	}
	if (value >= kHousingRatingCutBBB) {
		return "BBB";
	}
	if (value >= kHousingRatingCutBB) {
		return "BB";
	}
	if (value >= kHousingRatingCutB) {
		return "B";
	}
	return "CCC";
}

CreditRating credit_rating(const WorldState& ws, const SimCore& core,
		std::size_t city_index, int stratum) {
	CreditRating out;
	out.stratum = stratum;
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()
			|| stratum < 0 || stratum >= kIncomeStrata) {
		return out;  // sem dado urbano ou quintil invalido: ausencia
	}
	const City& city = ws.cities[city_index];
	const CityHousing& house = ws.housing[city_index];
	const Pop& pop = city.pop;
	if (!pop.strata_ready) {
		return out;
	}
	const double households = safe_nonneg(house.households);
	if (households <= 1e-9) {
		return out;
	}
	double people_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		people_total += safe_nonneg(pop.stratum_people[s]);
	}
	const double people_s = safe_nonneg(pop.stratum_people[stratum]);
	if (people_total <= 1e-9 || people_s <= 1e-9) {
		return out;
	}
	const double households_s = households * people_s / people_total;
	if (households_s <= 1e-9) {
		return out;
	}
	out.valid = true;

	// rank_s = s / 4 (0 no Q1, 1 no Q5).
	out.rank_s = static_cast<double>(stratum)
		/ static_cast<double>(kIncomeStrata - 1);

	// Renda mensal por domicilio do quintil e da cidade: o quintil reparte os
	// domicilios por populacao (households_s) e a renda diaria do estrato vira
	// mensal (x30). A referencia da cidade e' a mesma de metrics()/phase_housing.
	const double stratum_income_month =
		safe_nonneg(pop.stratum_net_income[stratum]) * 30.0 / households_s;
	const double city_income_month =
		safe_nonneg(port_to_double(pop.disposable)) * 30.0 / households;
	const double relative = city_income_month > 1e-9
		? stratum_income_month / city_income_month : 0.0;
	out.inc = std::clamp(relative / 2.0, 0.0, 1.0);

	const double informal = std::isfinite(pop.informal_labor_share[stratum])
		? pop.informal_labor_share[stratum] : 0.0;
	out.formal = std::clamp(1.0 - informal, 0.0, 1.0);

	const double raw_history = pop.stratum_credit_history[stratum];
	out.history = std::isfinite(raw_history)
		? std::clamp(raw_history, 0.0, 1.0) : 0.5;
	out.history_source = std::fabs(out.history - 0.5) > 1e-12
		? "rent" : "none";

	// Colchao: 6 meses da cesta completa da familia quando Maslow ON (mesma
	// formula do R5-D7, via full_basket_daily_pc); senao 6 x a reserva de
	// comida de 30 dias. Sem alvo mensuravel (cidade sem preco/necessidade) o
	// componente e' 0 — ausencia honesta de colchao, nunca divisao por zero.
	const double cushion_target = household_cushion_target(
		ws, core, city_index, stratum);
	const double savings =
		safe_nonneg(port_to_double(pop.stratum_savings[stratum]));
	out.cushion = cushion_target > 1e-9
		? std::clamp(savings / cushion_target, 0.0, 1.0) : 0.0;

	const double weighted =
		kHousingRatingWeightRank * out.rank_s
		+ kHousingRatingWeightIncome * out.inc
		+ kHousingRatingWeightFormal * out.formal
		+ kHousingRatingWeightHistory * out.history
		+ kHousingRatingWeightCushion * out.cushion;
	out.score = std::clamp(100.0 * weighted, 0.0, 100.0);
	out.rating = credit_rating_class(out.score);
	// R7.3 etapa 3 (secao 5.3): cooldown pos-calote trava o rating em CCC
	// ate default_day + kMortgageDefaultCooldownDays (o score continua
	// publicado; a classe e' a trava contratada).
	const int default_day = house.credit_default_day[stratum];
	if (default_day >= 0
			&& ws.day < default_day + kMortgageDefaultCooldownDays) {
		out.rating = "CCC";
	}
	return out;
}

double household_cushion_target(const WorldState& ws, const SimCore& core,
		std::size_t city_index, int stratum) {
	if (city_index >= ws.cities.size() || city_index >= ws.housing.size()
			|| stratum < 0 || stratum >= kIncomeStrata) {
		return 0.0;  // sem dado honesto: ausencia explicita
	}
	const City& city = ws.cities[city_index];
	const Pop& pop = city.pop;
	if (!pop.strata_ready) {
		return 0.0;
	}
	const double people_s = safe_nonneg(pop.stratum_people[stratum]);
	if (people_s <= 1e-9) {
		return 0.0;
	}
	double food_unit_cost = 0.0;
	const double need = safe_nonneg(pop.need);
	if (need > 1e-9) {
		double local_cost = 0.0;
		double import_cost = 0.0;
		core.food_basket_cost(city, need, local_cost, import_cost,
			food_unit_cost);
	}
	food_unit_cost = safe_nonneg(food_unit_cost);
	const bool maslow_on = ws.people_rework.maslow
		&& ws.people_rework.maslow_elasticity_valid
		&& ws.people_rework.maslow_income_exponent_valid;
	if (maslow_on) {
		const double cushion_days =
			safe_nonneg(ws.people_rework.cushion_months) * 30.0;
		const double full_basket_pc =
			safe_nonneg(core.full_basket_daily_pc(city, food_unit_cost));
		return cushion_days * full_basket_pc * people_s;
	}
	const double need_s = people_s * kNeedPerCapita;
	const double food_reserve_30d =
		need_s * kHousingFoodReserveDays * food_unit_cost;
	return kHousingRatingCushionMonths * food_reserve_30d;
}

std::vector<CreditRating> credit_ratings(const WorldState& ws,
		const SimCore& core, std::size_t city_index) {
	std::vector<CreditRating> out;
	if (!ws.housing_rating) {
		return out;  // OFF: nenhuma chave de rating no status (ausencia)
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		CreditRating rating = credit_rating(ws, core, city_index, s);
		if (rating.valid) {
			out.push_back(std::move(rating));
		}
	}
	return out;
}

double effective_cap_rate(double deficit_pct) {
	// O chamador (fase/status) ja aplica o clamp 0..1 da secao 4.2; aqui so'
	// protege o piso de entrada para o piso da cap rate continuar valendo como
	// guarda para qualquer deficit_pct recebido.
	const double pct = std::isfinite(deficit_pct)
		? std::max(0.0, deficit_pct) : 0.0;
	return std::max(kHousingCapRateFloor,
		kUrbanCapRate / (1.0 + kHousingScarcityCapSlope * pct));
}

double market_unit_price(double rent_month, double cap_rate_effective,
		double income_year) {
	const double rent = safe_nonneg(rent_month);
	const double cap = std::isfinite(cap_rate_effective)
		&& cap_rate_effective > 1e-9 ? cap_rate_effective : kUrbanCapRate;
	const double by_cap = rent * 12.0 / cap;
	const double income = safe_nonneg(income_year);
	const double cap_by_income = kHousingPriceIncomeMax * income;
	// Formula exata da secao 4.2: o teto preco/renda e' um minimo, inclusive
	// quando a renda anual e' 0 (teto = 0 => preco = 0). Nao existe fuga para
	// publicar preco acima do teto com renda zero.
	return std::min(safe_nonneg(by_cap), cap_by_income);
}

HousingMarketMetrics market_metrics(const WorldState& ws,
		std::size_t city_index) {
	HousingMarketMetrics out;
	if (!ws.housing_market) {
		return out;  // OFF: nenhuma chave de mercado no status (ausencia)
	}
	if (city_index >= ws.cities.size()
			|| city_index >= ws.housing.size()) {
		return out;  // cidade sem dado urbano: ausencia explicita
	}
	const City& city = ws.cities[city_index];
	const CityHousing& house = ws.housing[city_index];
	const double stock_total = stock_units(house);
	if (stock_total <= 0.0) {
		return out;
	}
	const double households = house.households > 0.0
		? safe_nonneg(house.households) : stock_total;
	const double deficit_units = std::max(0.0, households - stock_total);
	out.deficit_pct = std::clamp(
		deficit_units / std::max(1.0, households), 0.0, 1.0);
	out.cap_rate_effective = effective_cap_rate(out.deficit_pct);
	const double income_month = households > 1e-9
		? safe_nonneg(port_to_double(city.pop.disposable)) * 30.0 / households
		: 0.0;
	const double income_year = income_month * 12.0;
	market_prices(house, out.deficit_pct, income_year, out.price);
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		out.price_to_income[tier] = income_year > 1e-9
			? safe_nonneg(out.price[tier]) / income_year : 0.0;
	}
	out.valid = true;
	return out;
}

int cash_sales_month(WorldState& ws, SimCore& core, std::size_t city_index) {
	if (!ws.housing_credit) {
		return 0;  // OFF: nenhum fluxo muda (bit a bit)
	}
	if (city_index >= ws.cities.size() || city_index >= ws.housing.size()) {
		return 0;  // sem dado urbano: ausencia explicita
	}
	City& city = ws.cities[city_index];
	CityHousing& house = ws.housing[city_index];
	Pop& pop = city.pop;
	if (!pop.strata_ready) {
		return 0;
	}
	const double stock_total = stock_units(house);
	if (stock_total <= 0.0) {
		return 0;
	}
	ensure_owner_units(house);
	const HousingMarketMetrics market = market_metrics(ws, city_index);
	if (!market.valid) {
		return 0;  // sem preco da secao 4.2: nao se inventa preco
	}
	double people_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		people_total += safe_nonneg(pop.stratum_people[s]);
	}
	if (people_total <= 1e-9) {
		return 0;
	}
	int sold = 0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		const double people_s = safe_nonneg(pop.stratum_people[s]);
		if (people_s <= 1e-9) {
			continue;
		}
		const double tenure_rent = safe_unit(pop.stratum_tenure[s][TENURE_RENT]);
		if (tenure_rent <= 1e-9) {
			continue;  // so quem aluga compra (sem segunda casa)
		}
		if (house.last_purchase_day[s] == ws.day) {
			continue;  // uma unidade por comprador-por-mes
		}
		const int tier = std::clamp(
			kHousingTierOfQuintil[s], 0, TIER_COUNT - 1);
		if (safe_nonneg(house.owner_units[tier][OWNER_FIRM]) + 1e-9
				< kHousingDrySaleUnits) {
			++house.dry_sale_refusals[HOUSING_SALE_REFUSAL_STOCK];
			continue;
		}
		const double price = safe_nonneg(market.price[tier]);
		const Money price_money = port_to_money(price);
		if (price <= 1e-9 || price_money.ticks <= 0) {
			++house.dry_sale_refusals[HOUSING_SALE_REFUSAL_PRICE];
			continue;
		}
		const double cushion = household_cushion_target(
			ws, core, city_index, s);
		const Money cushion_money = port_to_money(cushion);
		const Money available = pop.stratum_savings[s];
		// A poupanca precisa cobrir o preco SEM tocar o colchao/reserva:
		// saldo apos o pagamento >= colchao. Insuficiente = recusa contada.
		if (available < price_money
				|| available - price_money < cushion_money) {
			++house.dry_sale_refusals[HOUSING_SALE_REFUSAL_SAVINGS];
			continue;
		}
		// Debito e credito usam o MESMO Money (quantizado uma vez aqui; a
		// contraparte recebe exatamente o mesmo valor em ticks). R7.3 etapa
		// 3: se o tier tem REO do banco, a oferta REO tem preferencia e o
		// produto vai a bank.cash (o banco e' o vendedor); senao o pool de
		// firmas recebe como antes.
		const Money paid = price_money;
		Bank* reo_bank = bank::reo_holder(ws, city_index, tier);
		pop.stratum_savings[s] = pop.stratum_savings[s] - paid;
		pop.savings = household_savings_sum(pop);
		if (reo_bank != nullptr) {
			reo_bank->cash += paid;
			house.reo_sale_proceeds += paid;
			house.reo_resales += 1;
		} else {
			city.firm_receive_money(paid);
			house.dry_sales += 1;
			house.dry_sale_value += paid;
		}
		house.last_purchase_day[s] = ws.day;
		// Posse por unidade/tier: a unidade sai de FIRM para HOUSEHOLD e a
		// tenure cede RENT -> OWN (o mesmo helper da origem hipotecaria).
		apply_sale_transfer(ws, city_index, s, tier, kHousingDrySaleUnits);
		if (reo_bank != nullptr) {
			bank::release_reo(*reo_bank, city_index, tier,
				kHousingDrySaleUnits);
		}
		++sold;
	}
	return sold;
}

HousingMarketMetrics aggregate_market_metrics(const WorldState& ws,
		const std::vector<std::size_t>& city_indices) {
	HousingMarketMetrics out;
	if (!ws.housing_market) {
		return out;  // OFF: nenhuma chave de mercado no status (ausencia)
	}
	double deficit_units_sum = 0.0;
	double households_sum = 0.0;
	double price_sum[TIER_COUNT] = {};
	double pti_sum[TIER_COUNT] = {};
	double stock_weight[TIER_COUNT] = {};
	bool any = false;
	for (const std::size_t city_index : city_indices) {
		if (city_index >= ws.cities.size()
				|| city_index >= ws.housing.size()) {
			continue;
		}
		const CityHousing& house = ws.housing[city_index];
		const double stock_total = stock_units(house);
		if (stock_total <= 0.0) {
			continue;
		}
		const double households = house.households > 0.0
			? safe_nonneg(house.households) : stock_total;
		const double deficit_units = std::max(0.0, households - stock_total);
		const double deficit_pct = std::clamp(
			deficit_units / std::max(1.0, households), 0.0, 1.0);
		const double cap = effective_cap_rate(deficit_pct);
		const double income_month = households > 1e-9
			? safe_nonneg(port_to_double(ws.cities[city_index].pop.disposable))
				* 30.0 / households
			: 0.0;
		const double income_year = income_month * 12.0;
		double prices[TIER_COUNT] = {};
		market_prices(house, deficit_pct, income_year, prices);
		any = true;
		deficit_units_sum += deficit_units;
		households_sum += households;
		for (int tier = 0; tier < TIER_COUNT; ++tier) {
			const double weight = tier_units(house, tier);
			stock_weight[tier] += weight;
			price_sum[tier] += prices[tier] * weight;
			const double pti = income_year > 1e-9
				? safe_nonneg(prices[tier]) / income_year : 0.0;
			pti_sum[tier] += pti * weight;
		}
	}
	if (!any) {
		return out;
	}
	out.deficit_pct = std::clamp(
		deficit_units_sum / std::max(1.0, households_sum), 0.0, 1.0);
	out.cap_rate_effective = effective_cap_rate(out.deficit_pct);
	for (int tier = 0; tier < TIER_COUNT; ++tier) {
		out.price[tier] = stock_weight[tier] > 1e-9
			? price_sum[tier] / stock_weight[tier] : 0.0;
		out.price_to_income[tier] = stock_weight[tier] > 1e-9
			? pti_sum[tier] / stock_weight[tier] : 0.0;
	}
	out.valid = true;
	return out;
}

int project_count(const WorldState& ws, std::size_t city_index) {
	if (city_index >= ws.cities.size()) {
		return 0;
	}
	const std::string& city_id = ws.cities[city_index].id;
	int count = 0;
	for (const ConstructionProject& project : ws.construction_projects) {
		if (project.city == city_id && project.kind == CONSTRUCTION_HOUSING) {
			++count;
		}
	}
	return count;
}

bool start_project(WorldState& ws, SimCore& core, std::size_t city_index,
		int owner_state, int density, int tier, double units) {
	if (city_index >= ws.cities.size() || city_index >= ws.housing.size()
			|| city_index >= ws.land.size() || city_index >= ws.city_gov.size()) {
		return false;
	}
	if (!std::isfinite(units) || units <= 0.0) {
		return false;
	}
	const int owner = std::clamp(owner_state, 0,
		static_cast<int>(HOUSING_PROJECT_GOVERNMENT));
	if (owner == HOUSING_PROJECT_IDLE) {
		return false;  // obra sem dono não existe
	}
	// Limite de obras de moradia SIMULTÂNEAS da cidade na fila única.
	if (project_count(ws, city_index) >= kHousingMaxProjects) {
		return false;
	}
	const int d = std::clamp(density, 0, DENSITY_COUNT - 1);
	const int t = std::clamp(tier, 0, TIER_COUNT - 1);
	const double cost_unit = build_cost_unit(ws, city_index, d, t);
	if (cost_unit <= 0.0) {
		return false;
	}
	City& city = ws.cities[city_index];
	ConstructionProject project;
	// Id determinístico por cidade/dono/padrão/densidade/dia: o mesmo dia não
	// abre duas obras iguais (o id duplicado é recusado abaixo).
	project.id = "HSG-" + city.id + "-" + std::to_string(owner) + "-"
		+ std::to_string(t) + "-" + std::to_string(d) + "-"
		+ std::to_string(ws.day);
	for (const ConstructionProject& existing : ws.construction_projects) {
		if (existing.id == project.id) {
			return false;  // id duplicado: nada é pago
		}
	}
	const double total_cost = units * cost_unit;
	if (!std::isfinite(total_cost) || total_cost <= 0.0) {
		return false;
	}
	// Caixa do dono: poupança da POP (autoconstrução), caixa das firmas
	// (incorporadora) ou caixa da prefeitura (moradia social). Sem caixa, a
	// obra não abre e NADA é pago.
	double budget = 0.0;
	if (owner == HOUSING_PROJECT_SELF) {
		budget = safe_nonneg(port_to_double(city.pop.savings));
	} else if (owner == HOUSING_PROJECT_GOVERNMENT) {
		budget = safe_nonneg(port_to_double(ws.city_gov[city_index].cash));
	} else {
		budget = city.firm_liquidity();
	}
	if (budget + 1e-9 < total_cost) {
		return false;
	}
	project.building_id = project.id;
	project.city = city.id;
	// Só a moradia social é do estado; incorporadora e autoconstrução são
	// capital privado (firmas e famílias).
	project.owner = owner == HOUSING_PROJECT_GOVERNMENT ? "state" : "private";
	project.resource.clear();
	project.output_product = -1;
	project.recipe = -1;
	project.input_product = -1;
	project.kind = CONSTRUCTION_HOUSING;
	project.capacity = units;
	// D-142/D-143 (d361): quantiza o pedido UMA vez, mas a obra vale o
	// EFETIVO debitado — o mesmo `Money` sai do pagador e entra no projeto
	// (`total_cost`/`reserved`; o add deriva terra+reserva de `total_cost`).
	// Quando o pagador paga `cost_ticks - 1` (saque de claim arredondado,
	// charge_households ou clamp municipal), creditar `cost_ticks` criaria
	// 1 tick.
	const Money cost_ticks = port_to_money(total_cost);
	const double cost_units = port_to_double(cost_ticks);
	project.housing_owner = owner;
	project.housing_density = d;
	project.housing_tier = t;
	project.housing_units = units;
	// O dono paga o custo inteiro na abertura; o add credita a parcela de
	// TERRA à prefeitura e reserva o resto (material + mão de obra).
	Money paid{};
	if (owner == HOUSING_PROJECT_SELF) {
		// B2: a autoconstrução sai da poupança das famílias rateada pelos
		// quintis (a soma dos estratos acompanha o escalar).
		paid = core.charge_households(city.pop, cost_ticks);
	} else if (owner == HOUSING_PROJECT_GOVERNMENT) {
		// D-139 (leva 2): o caixa da prefeitura debita o MESMO `Money` do
		// projeto, limitado ao caixa disponível (clamp municipal).
		paid = std::min(cost_ticks,
			std::max(Money{}, ws.city_gov[city_index].cash));
		ws.city_gov[city_index].cash -= paid;
	} else {
		// `firm_pay` devolve o double do MESMO `Money` debitado (grade de
		// ticks exata); converter de volta recupera os ticks efetivos.
		paid = port_to_money(city.firm_pay(cost_units, City::kR1Invest));
	}
	if (paid.ticks <= 0) {
		return false;  // nada foi debitado: nenhuma obra aberta
	}
	project.total_cost = paid;
	project.reserved = paid;
	core.add_construction_project(project);
	return true;
}

bool resolve_supply_flag(bool requested, bool market, bool credit,
		std::string* config_error) {
	if (config_error != nullptr) {
		config_error->clear();
	}
	if (requested && !(market && credit)) {
		if (config_error != nullptr) {
			*config_error = "rework.housing_supply requer "
				"rework.housing_market e rework.housing_credit";
		}
		return false;
	}
	return requested && market && credit;
}

bool has_social_project(const WorldState& ws, std::size_t city_index) {
	if (city_index >= ws.cities.size()) {
		return false;
	}
	const std::string& city_id = ws.cities[city_index].id;
	for (const ConstructionProject& project : ws.construction_projects) {
		if (project.city == city_id && project.kind == CONSTRUCTION_HOUSING
				&& project.housing_owner == HOUSING_PROJECT_GOVERNMENT) {
			return true;
		}
	}
	return false;
}

bool start_social_housing(WorldState& ws, SimCore& core,
		std::size_t city_index, double units) {
	if (city_index >= ws.cities.size() || city_index >= ws.housing.size()
			|| city_index >= ws.land.size() || city_index >= ws.city_gov.size()) {
		return false;
	}
	if (!std::isfinite(units) || units < 1.0) {
		return false;
	}
	const double cost_unit = build_cost_unit(
		ws, city_index, DENSITY_LOW, TIER_POPULAR);
	if (cost_unit <= 0.0) {
		return false;
	}
	// A prefeitura não contrata obra sem caixa: as unidades são reduzidas ao
	// que o caixa paga (mesma regra do W2 para expansão/adensamento).
	const double budget =
		safe_nonneg(port_to_double(ws.city_gov[city_index].cash));
	const double affordable = budget / cost_unit;
	const double paid_units = std::min(units, affordable);
	if (paid_units < 1.0) {
		return false;
	}
	return start_project(ws, core, city_index, HOUSING_PROJECT_GOVERNMENT,
		DENSITY_LOW, TIER_POPULAR, paid_units);
}

void apply_completed_project(WorldState& ws,
		const ConstructionProject& project) {
	const auto found = ws.city_lookup.find(project.city);
	if (found == ws.city_lookup.end() || found->second < 0
			|| static_cast<std::size_t>(found->second) >= ws.housing.size()) {
		return;  // cidade sumiu: a obra se perde, o dinheiro já foi pago
	}
	CityHousing& house = ws.housing[static_cast<std::size_t>(found->second)];
	const int density = std::clamp(project.housing_density, 0, DENSITY_COUNT - 1);
	const int tier = std::clamp(project.housing_tier, 0, TIER_COUNT - 1);
	const double units = safe_nonneg(project.housing_units);
	const int owner_state = std::clamp(project.housing_owner, 0,
		static_cast<int>(HOUSING_PROJECT_GOVERNMENT));
	// Estoque ANTES da entrega: a posse é recomputada em unidades.
	const double total_before = stock_units(house);
	house.units[density][tier] =
		safe_nonneg(house.units[density][tier] + units);
	house.units_built_month = safe_nonneg(house.units_built_month + units);
	if (units <= 0.0) {
		return;
	}
	// R7.3 (save v50): as unidades entregues entram no dono do projeto no
	// vetor aditivo de posse por unidade/tier SO com a flag ON (OFF mantem o
	// mundo e o estado novo intactos).
	if (ws.housing_credit) {
		const int delivered_owner = owner_state == HOUSING_PROJECT_SELF
			? OWNER_HOUSEHOLD : owner_state == HOUSING_PROJECT_GOVERNMENT
			? OWNER_GOVERNMENT : OWNER_FIRM;
		house.owner_units[tier][delivered_owner] =
			safe_nonneg(house.owner_units[tier][delivered_owner]) + units;
	}
	// Posse GENÉRICA pelo dono do projeto: família na autoconstrução, firma na
	// incorporadora, prefeitura na moradia social. `owner_units` = unidades do
	// dono antes + as novas; a fração dele sai daí e as dos demais mantêm a
	// proporção (renormalizadas).
	const int owner = owner_state == HOUSING_PROJECT_SELF ? OWNER_HOUSEHOLD
		: owner_state == HOUSING_PROJECT_GOVERNMENT ? OWNER_GOVERNMENT
		: OWNER_FIRM;
	const double total_after = total_before + units;
	double previous[OWNER_COUNT] = {};
	for (int i = 0; i < OWNER_COUNT; ++i) {
		previous[i] = safe_unit(house.owner_share[i]);
	}
	const double owner_units = total_before * previous[owner] + units;
	const double owner_share = total_after > 1e-9
		? std::clamp(owner_units / total_after, 0.0, 1.0) : 0.0;
	double other_sum = 0.0;
	for (int i = 0; i < OWNER_COUNT; ++i) {
		if (i != owner) {
			other_sum += previous[i];
		}
	}
	for (int i = 0; i < OWNER_COUNT; ++i) {
		house.owner_share[i] = i == owner ? owner_share : 0.0;
	}
	if (other_sum <= 1e-9) {
		// Nenhum outro dono com fração: o resto vai para a família (fallback
		// declarado, o mesmo do W3 para a moradia social), somando 1. Quando
		// o próprio dono é a família, ela fica com tudo.
		if (owner != OWNER_HOUSEHOLD) {
			house.owner_share[OWNER_HOUSEHOLD] = std::max(
				0.0, 1.0 - owner_share);
		}
	} else {
		const double scale = std::max(0.0, 1.0 - owner_share) / other_sum;
		for (int i = 0; i < OWNER_COUNT; ++i) {
			if (i != owner) {
				house.owner_share[i] = previous[i] * scale;
			}
		}
	}
	if (owner_state == HOUSING_PROJECT_GOVERNMENT) {
		// Moradia social (W3): o estoque novo é do governo e a posse entra como
		// ALUGUEL subsidiado. A fração é recomputada em unidades e depois
		// renormalizada para o estoque legal do padrão.
		const double tier_after = std::max(1.0, tier_units(house, tier));
		const double tier_before = std::max(1.0, tier_after - units);
		const double informal = safe_unit(house.tenure[tier][TENURE_INFORMAL]);
		const double legal = std::max(0.0, 1.0 - informal);
		const double legal_before = tier_before * legal;
		const double rent_units_before =
			safe_unit(house.tenure[tier][TENURE_RENT]) * legal_before;
		const double own_units_before =
			safe_unit(house.tenure[tier][TENURE_OWN]) * legal_before;
		const double legal_after =
			std::max(1e-9, rent_units_before + units + own_units_before);
		const double rent_frac = (rent_units_before + units) / legal_after;
		house.tenure[tier][TENURE_INFORMAL] = informal;
		house.tenure[tier][TENURE_RENT] = std::clamp(
			rent_frac * legal, 0.0, legal);
		house.tenure[tier][TENURE_OWN] =
			std::max(0.0, legal - house.tenure[tier][TENURE_RENT]);
	}
}

} // namespace housing

} // namespace ogs
