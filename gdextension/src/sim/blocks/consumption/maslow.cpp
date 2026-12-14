// B2/F7.1 (blocos) — sim/blocks/consumption/maslow.cpp: alocação das
// necessidades por nível (Maslow) e pool de serviços por região. Movido
// VERBATIM de `consumption.cpp`; nenhuma regra, ordem ou número mudou.
#include "consumption_internal.h"

#include "../../sim_core.h"

#include "../../goods_seed.h"
#include "../../services_demand.h"
#include "../../sim_constants.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>
#include <cmath>

using ogs::consumption_detail::needs_level_elasticity;

namespace ogs {

void SimCore::allocate_maslow(City& city, std::size_t city_index,
		CityAccumScratch& scratch, const double* cumulative_cost,
		const double* need_s, const double* consumed_s,
		const double* people_s, double people_total,
		const double* food_spend_s, const double* needs_budget,
		double food_unit_cost, double* spend_s, double& needs_spent) {
	(void)food_unit_cost;
	Pop& pop = city.pop;
	const PeopleRework& pr = ws_.people_rework;
	const double eps = 1e-9;
	const int needs_levels = std::min(
		static_cast<int>(ws_.needs_levels.size()), kMaxNeedsLevels);

	for (int k = 0; k < kMaslowLevels; ++k) {
		pop.maslow_spend[k] = Money{};
		pop.maslow_level[k] = 0.0;
		pop.maslow_service_money[k] = 0.0;
	}

	double ref_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		ref_total += std::max(0.0, needs_budget[s]);
	}
	const double ref_pool = people_total > eps
		? ref_total / people_total : 0.0;

	// Alvos por estrato (degraus 2, 3 e 4) e demandas por estrato, rateados às
	// células por população (R5_plano.md §2.2). A célula é o eixo elástico: a
	// fatia depende da renda per capita DELA contra o orçamento médio do pool.
	double target[3][kIncomeStrata] = {};
	double demand_basic[kIncomeStrata] = {};
	double demand_life[kIncomeStrata] = {};
	double demand_lux[kIncomeStrata] = {};
	long long cell_count = 0;
	double max_budget_error = 0.0;
	const double cost0 = cumulative_cost[0];
	const double cost_life = std::max(0.0,
		cumulative_cost[1] - cumulative_cost[0]);
	const double cost_lux = std::max(0.0,
		cumulative_cost[2] - cumulative_cost[1]);
	for (int band = 0; band < kCohortBands; ++band) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			const CohortCell& cell = pop.cohorts[static_cast<std::size_t>(
				band * kIncomeStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= eps || people_s[s] <= eps) {
				continue;
			}
			const double R = std::max(0.0, needs_budget[s]) * p / people_s[s];
			const double cesta_pc = food_spend_s[s] / people_s[s];
			const double rent_pc = pop.stratum_rent_bill[s] / people_s[s];
			const double renda_pc = R / p;
			const double ratio = std::clamp(
				renda_pc / std::max(ref_pool, 1e-6), 1e-6, 1e4);
			double share[3];
			for (int k = 0; k < 3; ++k) {
				share[k] = std::clamp(
					pr.maslow_elasticity[k] * std::pow(ratio,
						std::max(0.0, pr.maslow_income_exponent[k])),
					0.0, 1.0);
			}
			const double d_basic = std::max(0.0, cost0 - cesta_pc - rent_pc)
				* p;
			const double d_life = cost_life * p;
			const double d_lux = cost_lux * p;
			const double g_basic = std::min(d_basic, share[0] * R);
			const double rest_basic = std::max(0.0, R - g_basic);
			const double g_life = std::min(d_life, share[1] * rest_basic);
			const double g_lux = std::min(d_lux,
				share[2] * std::max(0.0, rest_basic - g_life));
			target[0][s] += g_basic;
			target[1][s] += g_life;
			target[2][s] += g_lux;
			demand_basic[s] += d_basic;
			demand_life[s] += d_life;
			demand_lux[s] += d_lux;
			const double overspend = (g_basic + g_life + g_lux) - R;
			max_budget_error = std::max(max_budget_error,
				std::max(0.0, overspend) / std::max(1.0, std::fabs(R)));
			++cell_count;
		}
	}

	// Degraus 0 e 1 fecham por construção com os agregados que já existem:
	// comida comprada e reserva de aluguel (o MESMO número, não uma cópia).
	double rent_total = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		rent_total += std::max(0.0, pop.stratum_rent_bill[s]);
	}
	pop.maslow_spend[0] = pop.food_spend;
	pop.maslow_spend[1] = port_to_money(rent_total);

	// ESCALA §13.10/§13.11 (rework.basket_reanchor): re-ancora da cesta
	// NAO-SERVICO. `t` = food/HFCE e `sigma` = service/HFCE sao DADO ICP; o
	// aluguel vem do modelo de moradia; `F` e' a comida realizada. O alvo de
	// bens `G = (1-t-sigma)/t * F - aluguel` e' um VALOR (nao uma constante):
	// a quantidade comprada e' derivada dele aos precos correntes. Onde o
	// orcamento nao cobre, `B` e `H` caem JUNTOS (realizacao proporcional) e a
	// carencia e' publicada; nunca se inventa renda. OFF = caminho legado.
	bool reanchor_active = false;
	bool reanchor_valid = false;
	services_demand::BasketAnchorPlan reanchor_plan;
	double reanchor_food_total = 0.0;
	double reanchor_scale[2][kIncomeStrata] = {};
	// G5 (§17.4.1): split COICOP do `B_n`. O alvo de valor de cada estrato
	// (`reanchor_goods_raw`) e o orcamento factivel (`reanchor_goods_budget`)
	// sao distribuidos pelas shares da nacao; sem dado da nacao o caminho
	// existente (massa do needs.json) continua, declarado.
	double reanchor_goods_raw[kIncomeStrata] = {};
	double reanchor_goods_budget[kIncomeStrata] = {};
	const std::vector<double>* reanchor_shares = nullptr;
	bool reanchor_g5 = false;
	if (ws_.basket_reanchor && ws_.day0_realistic) {
		const double food_share = nation_food_share(city);
		const double service_share = nation_service_share(city);
		double budget_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			reanchor_food_total += std::max(0.0, food_spend_s[s]);
			budget_total += std::max(0.0, needs_budget[s]);
		}
		reanchor_plan = services_demand::basket_anchor(reanchor_food_total,
			rent_total, service_share, food_share, budget_total);
		reanchor_valid = reanchor_plan.valid;
		reanchor_active = true;
		if (reanchor_valid) {
			// Distribuicao da CARENCIA por estrato pelo water-filling: o
			// desejo (alvo bruto) alimenta o mercado mesmo sem renda; o
			// orcamento factivel e' o que cada quintil pode pagar hoje.
			double weight[kIncomeStrata] = {};
			double weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				weight[s] = std::max(0.0, food_spend_s[s])
					+ std::max(0.0, pop.stratum_rent_bill[s]);
				weight_total += weight[s];
			}
			if (!(weight_total > eps)) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					weight[s] = std::max(0.0, target[1][s])
						+ std::max(0.0, target[2][s]);
					weight_total += weight[s];
				}
			}
			if (!(weight_total > eps)) {
				for (int s = 0; s < kIncomeStrata; ++s) {
					weight[s] = 1.0;
				}
				weight_total = static_cast<double>(kIncomeStrata);
			}
			double cap[kIncomeStrata] = {};
			double goods_budget_s[kIncomeStrata] = {};
			for (int s = 0; s < kIncomeStrata; ++s) {
				cap[s] = std::max(0.0, needs_budget[s]);
			}
			services_demand::water_fill(reanchor_plan.goods_feasible,
				weight, cap, kIncomeStrata, goods_budget_s);
			// G5: shares COICOP por produto da nacao. Soma 1 no loader; a
			// verificacao aqui impede um arquivo corrompido de virar regra.
			if (ws_.day0_goods) {
				const auto found = ws_.goods_consumption_shares.find(
					city.nation);
				if (found != ws_.goods_consumption_shares.end()
						&& found->second.size()
							== static_cast<std::size_t>(ws_.products)) {
					double share_sum = 0.0;
					for (const double share : found->second) {
						share_sum += std::max(0.0, share);
					}
					if (share_sum > eps) {
						reanchor_shares = &found->second;
					}
				}
			}
			const double population = std::max(1e-9,
				city.simulation_population);
			const double life_cost =
				level_basket_cost(city, 1) / population;
			const double lux_cost =
				level_basket_cost(city, 2) / population;
			for (int s = 0; s < kIncomeStrata; ++s) {
				const double share = weight_total > eps
					? weight[s] / weight_total : 0.0;
				const double raw_s = reanchor_plan.goods_target * share;
				const double base_life = std::max(0.0, target[1][s]);
				const double base_lux = std::max(0.0, target[2][s]);
				const double base_sum = base_life + base_lux;
				const double life_share = base_sum > eps
					? base_life / base_sum : 1.0;
				const double budget_life = goods_budget_s[s] * life_share;
				const double budget_lux = goods_budget_s[s]
					* (1.0 - life_share);
				const double want_life = raw_s * life_share;
				const double want_lux = raw_s * (1.0 - life_share);
				reanchor_goods_raw[s] = raw_s;
				reanchor_goods_budget[s] = goods_budget_s[s];
				const double catalog_life = life_cost * people_s[s];
				const double catalog_lux = lux_cost * people_s[s];
				reanchor_scale[0][s] = catalog_life > eps
					? want_life / catalog_life
					: (want_life > eps ? 1.0 : 0.0);
				reanchor_scale[1][s] = catalog_lux > eps
					? want_lux / catalog_lux
					: (want_lux > eps ? 1.0 : 0.0);
				// O orcamento efetivo do estrato (o que ele paga) e' o
				// water-filling; o desejo acima dele fica latente no mercado.
				target[1][s] = budget_life;
				target[2][s] = budget_lux;
			}
			reanchor_g5 = reanchor_shares != nullptr;
		}
	}

	// R6b (rework.services_demand, D1) + C-HH-H (leva B): envelope DOMESTICO de
	// servicos. A participacao de servicos no consumo e' a da NACAO — dado ICP
	// 2021 (`share_total`) ou fallback declarado do grupo de renda. `target` da'
	// a FORMA por degrau (basico < conforto < luxo); o TOTAL do servico e'
	// derivado do CONSUMO (comida + aluguel + bens realizados) por
	// `service_total_for_consumption` (S/(S+nao-servico) == sigma), DEPOIS que
	// os bens foram comprados, e capado pelo que sobrou do orcamento do dia.
	// O servico e' aditivo aos bens (nao reduz o `target`): comida e aluguel
	// continuam pagos primeiro e a poupanca-alvo continua reservada. Sem renda
	// sobrando a fatia realizada fica abaixo de sigma — nunca inventa gasto.
	double service_money[services_demand::kEnvelopeLevels][kIncomeStrata] = {};
	double basic_service_total = 0.0;
	double life_service_total = 0.0;
	double lux_service_total = 0.0;
	double basic_service_spend = 0.0;
	// B2: a fatia de servico de cada degrau vira `Money` UMA vez. O debito
	// (`service_spend`) e o credito comprometido (`maslow_spend[3..4]`) usam
	// exatamente as MESMAS pecas, entao a partida dobrada fecha em ticks.
	Money life_service_money = Money{};
	Money lux_service_money = Money{};
	if (ws_.services_demand) {
		const double nation_share = nation_service_share(city);
		for (int s = 0; s < kIncomeStrata; ++s) {
			double slot_target[services_demand::kEnvelopeLevels] = {
				target[0][s], target[1][s], target[2][s]};
			double slot_money[services_demand::kEnvelopeLevels];
			services_demand::service_envelope(
				slot_target, nation_share, slot_money);
			for (int slot = 0; slot < services_demand::kEnvelopeLevels;
					++slot) {
				service_money[slot][s] = slot_money[slot];
			}
		}
	} else {
		// OFF: caminho legado bit a bit. O rateio do degrau basico acontece
		// ANTES da compra de life/luxury, como antes do C-HH-H.
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase] = 0.0;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 1] = 0.0;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 2] = 0.0;
		double total_basic = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			total_basic += target[0][s];
		}
		total_basic = std::max(0.0, total_basic);
		basic_service_spend = total_basic;
		const Money basic_money = port_to_money(basic_service_spend);
		pop.maslow_spend[2] = basic_money;
		pop.service_spend = basic_money;
		if (basic_money.ticks > 0) {
			city.service_receive(port_to_double(basic_money));
		}
		// B1 (vazamento residual): o debito dos quintis e' o MESMO `Money`
		// creditado ao setor, rateado por maior-resto pelo alvo de cada um.
		const std::vector<Money> basic_parts = split_largest_remainder(
			basic_money, std::vector<double>(
				target[0], target[0] + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			spend_s[s] += port_to_double(
				basic_parts[static_cast<std::size_t>(s)]);
		}
	}

	// Degraus 3 e 4 compram as categorias dos níveis 1 e 2 (`life`/`luxury`),
	// limitados pelo alvo elástico do estrato. O estoque pode limitar a compra;
	// a sobra fica na poupança, nunca é consumo inventado.
	double paid_by_level[2][kIncomeStrata] = {};
	double got_by_stratum[2][kIncomeStrata] = {};
	double want_by_stratum[2][kIncomeStrata] = {};
	// G5 (§17.4.1): compra por PRODUTO com o split COICOP. Cada produto
	// recebe a fatia de valor do estrato no alvo (`B`) e no orcamento
	// factivel; a familia paga o preco do dia e a firma recebe pelo canal
	// existente (`firm_receive`). O desejo integral entra em `desired`; a
	// compra e' limitada por orcamento e estoque — a carência continua
	// publicada e nao ha' compra dupla com o caminho por categoria.
	if (reanchor_g5 && reanchor_valid && reanchor_shares != nullptr) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			const double raw_value = std::max(0.0, reanchor_goods_raw[s]);
			const double budget_value = std::max(0.0,
				reanchor_goods_budget[s]);
			if (!(raw_value > eps) && !(budget_value > eps)) {
				continue;
			}
			double paid_local[2] = {};
			double want_local[2] = {};
			double got_local[2] = {};
			// D-143: o orcamento de bens do estrato e' uma grade unica de
			// ticks; cada produto consome o saldo remanescente (antes cada
			// produto arredondava o seu proprio pagamento e a soma podia
			// exceder o caixa do quintil em 1+ tick, e o clamp do fecho criava
			// dinheiro).
			Money remaining_goods = port_to_money_floor(
				std::max(0.0, budget_value));
			for (int product = 0; product < ws_.products; ++product) {
				const double share = std::max(0.0,
					(*reanchor_shares)[static_cast<std::size_t>(product)]);
				if (share <= 0.0) {
					continue;
				}
				const std::string& id =
					ws_.product_names[static_cast<std::size_t>(product)];
				if (!goods_seed::is_final_goods(id)) {
					continue;
				}
				const int slot = goods_seed::is_luxury(id) ? 1 : 0;
				const double want_value = raw_value * share;
				const double product_budget = std::min(
					budget_value * share,
					port_to_double(remaining_goods));
				const double paid = consume_goods_value(city, product,
					want_value, product_budget, scratch, city_index);
				if (paid > 0.0) {
					const Money spent = std::min(remaining_goods,
						port_to_money(paid));
					remaining_goods -= spent;
				}
				want_local[slot] += want_value;
				got_local[slot] += paid;
				paid_local[slot] += paid;
			}
			for (int slot = 0; slot < 2; ++slot) {
				paid_by_level[slot][s] = paid_local[slot];
				got_by_stratum[slot][s] = got_local[slot];
				want_by_stratum[slot][s] = want_local[slot];
				spend_s[s] += paid_local[slot];
			}
		}
	}
	for (int slot = 0; slot < 2 && !reanchor_g5; ++slot) {
		const int level_index = slot + 1;
		if (level_index >= needs_levels) {
			continue;
		}
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			double budget = std::max(0.0,
				target[static_cast<std::size_t>(slot + 1)][s]);
			double spent = 0.0;
			double want_local = 0.0;
			double got_local = 0.0;
			// ESCALA §13.10: com a re-ancora o alvo e' um VALOR; a quantidade
			// desejada e' escalada por `alvo/custo da cesta` aos precos do dia.
			// O desejo integral vai ao mercado (sinal da IA) e o orcamento
			// factivel limita so' a compra.
			const double want_scale = reanchor_valid
				? reanchor_scale[slot][s] : 1.0;
			for (const NeedsCategory& category : level.categories) {
				const double want_ge = std::max(0.0,
					category.per_capita_day) * people_s[s] * want_scale;
				want_local += want_ge;
				got_local += consume_category(city, category, want_ge,
					budget, spent, scratch, city_index,
					needs_level_elasticity(level_index));
			}
			paid_by_level[slot][s] = spent;
			got_by_stratum[slot][s] = got_local;
			want_by_stratum[slot][s] = want_local;
			spend_s[s] += spent;
		}
	}

	// C-HH-H: o servico do dia e' uma FATIA DO CONSUMO TOTAL, decidida depois
	// dos bens realizados. `non_service` = comida + aluguel + bens efetivamente
	// pagos; `S/(S+non_service) == sigma` da' o total que o envelope deve pagar.
	// `budget_room` = o que ainda cabe no orcamento do dia depois dos bens
	// (comida, aluguel e poupanca-alvo ja' reservados em `needs_budget`), de
	// modo que a soma bens+servico nunca passa da renda disponivel.
	if (ws_.services_demand) {
		const double nation_share = nation_service_share(city);
		// O share sigma e' do CONSUMO AGREGADO da cidade. Aplicar a identidade
		// por quintil e depois somar subestima: o quintil pobre bate no teto de
		// renda e o rico, com consumo nao-servico pequeno, nao puxa o total.
		// Aqui o total S e' unico (Sigma S_s / (Sigma S_s + Sigma N_s) == sigma)
		// e o water-filling distribui por consumo nao-servico, capado pelo
		// orcamento de cada quintil; a sobra dos capados vai aos com folga.
		double non_service_s[kIncomeStrata] = {};
		double room_s[kIncomeStrata] = {};
		double shape_s[kIncomeStrata] = {};
		double service_s[kIncomeStrata] = {};
		double non_service_total = 0.0;
		double room_total = 0.0;
		double shape_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			const double goods_spend = paid_by_level[0][s] + paid_by_level[1][s];
			non_service_s[s] = std::max(0.0, food_spend_s[s])
				+ std::max(0.0, pop.stratum_rent_bill[s])
				+ std::max(0.0, goods_spend);
			room_s[s] = std::max(0.0,
				needs_budget[s] - std::max(0.0, goods_spend));
			shape_s[s] = service_money[0][s] + service_money[1][s]
				+ service_money[2][s];
			non_service_total += non_service_s[s];
			room_total += room_s[s];
			shape_total += shape_s[s];
		}
		const double service_total =
			services_demand::service_total_for_consumption(
				non_service_total, room_total, nation_share);
		if (service_total > 1e-12) {
			double weight_s[kIncomeStrata] = {};
			double weight_total = 0.0;
			for (int s = 0; s < kIncomeStrata; ++s) {
				weight_s[s] = non_service_total > 1e-12
					? non_service_s[s] : shape_s[s];
				weight_total += weight_s[s];
			}
			if (weight_total > 1e-12) {
				char active[kIncomeStrata] = {};
				for (int s = 0; s < kIncomeStrata; ++s) {
					active[s] = 1;
				}
				double remaining = service_total;
				for (int pass = 0; pass <= kIncomeStrata
						&& remaining > 1e-12; ++pass) {
					double active_weight = 0.0;
					for (int s = 0; s < kIncomeStrata; ++s) {
						if (active[s] != 0) {
							active_weight += weight_s[s];
						}
					}
					if (!(active_weight > 0.0)) {
						break;
					}
					double assigned = 0.0;
					for (int s = 0; s < kIncomeStrata; ++s) {
						if (active[s] == 0) {
							continue;
						}
						const double share = remaining
							* weight_s[s] / active_weight;
						const double allowed = std::max(0.0,
							room_s[s] - service_s[s]);
						double take = std::min(share, allowed);
						if (!std::isfinite(take) || take < 0.0) {
							take = 0.0;
						}
						service_s[s] += take;
						assigned += take;
						if (service_s[s] >= room_s[s] - 1e-9) {
							active[s] = 0;
						}
					}
					if (!(assigned > 0.0)) {
						break;
					}
					remaining = std::max(0.0, remaining - assigned);
				}
				for (int s = 0; s < kIncomeStrata; ++s) {
					if (!(service_s[s] > 1e-12)) {
						continue;
					}
					if (shape_s[s] > 1e-12) {
						const double scale = service_s[s] / shape_s[s];
						for (int slot = 0;
								slot < services_demand::kEnvelopeLevels;
								++slot) {
							service_money[slot][s] *= scale;
						}
					} else {
						// Sem alvo discricionario (renda so cobre comida/
						// aluguel): o servico incide sobre a cesta basica.
						service_money[0][s] = service_s[s];
					}
					basic_service_total += service_money[0][s];
					life_service_total += service_money[1][s];
					lux_service_total += service_money[2][s];
				}
			}
		}
		Money basic_money = port_to_money(basic_service_total);
		life_service_money = port_to_money(life_service_total);
		lux_service_money = port_to_money(lux_service_total);
		Money service_money_paid = basic_money + life_service_money
			+ lux_service_money;
		// D-143: o servico tambem e' limitado ao caixa/room em ticks. Cada
		// degrau arredondava o seu total e a soma podia passar do orcamento
		// bruto `service_s` em 1+ tick; o excesso virava deficit no quintil e
		// dinheiro criado no fecho. Corta o excedente pela ordem luxo -> vida
		// -> basico e mantem `maslow_spend`/`service_spend` com as MESMAS
		// pecas.
		double service_s_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			service_s_total += service_s[s];
		}
		const Money service_cap = port_to_money_floor(
			std::max(0.0, service_s_total));
		if (service_money_paid > service_cap) {
			Money excess = service_money_paid - service_cap;
			const auto trim = [&excess](Money& part) {
				if (excess.ticks <= 0 || part.ticks <= 0) {
					return;
				}
				const Money take = part < excess ? part : excess;
				part -= take;
				excess -= take;
			};
			trim(lux_service_money);
			trim(life_service_money);
			trim(basic_money);
			service_money_paid = basic_money + life_service_money
				+ lux_service_money;
		}
		basic_service_spend = port_to_double(basic_money);
		basic_service_total = basic_service_spend;
		life_service_total = port_to_double(life_service_money);
		lux_service_total = port_to_double(lux_service_money);
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase] =
			basic_service_total;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 1] =
			life_service_total;
		pop.maslow_service_money[services_demand::kEnvelopeMaslowBase + 2] =
			lux_service_total;
		pop.maslow_spend[2] = basic_money;
		pop.service_spend = service_money_paid;
		if (service_money_paid.ticks > 0) {
			city.service_receive(port_to_double(service_money_paid));
			// B1 (vazamento residual): o debito dos quintis e' o MESMO `Money`
			// creditado ao setor, rateado por maior-resto pela fatia de servico
			// de cada estrato (antes iam os `double` de `service_s`).
			const std::vector<Money> service_parts = split_largest_remainder(
				service_money_paid, std::vector<double>(
					service_s, service_s + kIncomeStrata));
			for (int s = 0; s < kIncomeStrata; ++s) {
				spend_s[s] += port_to_double(
					service_parts[static_cast<std::size_t>(s)]);
			}
		}
	}

	// Degrau 0: comida já comprada + a cesta básica NÃO-alimentar entregue como
	// fração do pool (proxy declarado: o pool é dinheiro; a quantidade é
	// dinheiro / custo da cesta, não um segundo consumo).
	double want_level[kMaxNeedsLevels] = {};
	double got_level[kMaxNeedsLevels] = {};
	if (needs_levels > 0) {
		const NeedsLevel& level0 = ws_.needs_levels[0];
		for (int s = 0; s < kIncomeStrata; ++s) {
			if (people_s[s] <= eps) {
				continue;
			}
			want_level[0] += need_s[s];
			got_level[0] += consumed_s[s];
			const double fraction = demand_basic[s] > eps
				? std::clamp(target[0][s] / demand_basic[s], 0.0, 1.0) : 1.0;
			for (const NeedsCategory& category : level0.categories) {
				if (category.id == std::string("food")) {
					continue;
				}
				const double want_ge = std::max(0.0,
					category.per_capita_day) * people_s[s];
				want_level[0] += want_ge;
				got_level[0] += want_ge * fraction;
				// O bem não é comprado neste caminho: a necessidade entra no
				// mercado como desejo/latente (sinal de escassez da IA).
				register_category_demand(city, category, want_ge);
			}
		}
	}
	for (int slot = 0; slot < 2; ++slot) {
		const int level_index = slot + 1;
		if (level_index >= needs_levels) {
			continue;
		}
		for (int s = 0; s < kIncomeStrata; ++s) {
			want_level[level_index] += want_by_stratum[slot][s];
			got_level[level_index] += got_by_stratum[slot][s];
		}
	}

	// As duas visões no MESMO ato: `level_spend[0]` inclui a comida (por isso a
	// subtração do gate), [1] e [2] são os degraus 3 e 4.
	double total_life = 0.0;
	double total_lux = 0.0;
	for (int s = 0; s < kIncomeStrata; ++s) {
		total_life += paid_by_level[0][s];
		total_lux += paid_by_level[1][s];
	}
	// R6b: o degrau COMPROMETIDO inclui a fatia de servico (paga no mesmo
	// ato); sem a flag os totais sao os de hoje.
	const double life_committed = total_life
		+ (ws_.services_demand ? life_service_total : 0.0);
	const double lux_committed = total_lux
		+ (ws_.services_demand ? lux_service_total : 0.0);
	const Money life_goods_money = port_to_money(total_life);
	const Money lux_goods_money = port_to_money(total_lux);
	pop.maslow_spend[3] = life_goods_money + life_service_money;
	pop.maslow_spend[4] = lux_goods_money + lux_service_money;
	if (pop.level_spend.size() >= static_cast<std::size_t>(kMaxNeedsLevels)) {
		// B2: a segunda visao e' LEITURA do ledger quantizado — as duas
		// identidades do gate B fecham exatas em ticks, nao em `double`.
		pop.level_spend[0] = port_to_double(pop.food_spend)
			+ port_to_double(pop.maslow_spend[2]);
		pop.level_spend[1] = port_to_double(pop.maslow_spend[3]);
		pop.level_spend[2] = port_to_double(pop.maslow_spend[4]);
	}
	needs_spent = basic_service_spend + life_committed + lux_committed;

	// ESCALA §13.10/§13.11: publica o realizado/alvo da cesta e a carencia.
	// Tudo derivado; nada entra no save. A carencia separa o que a RENDA cortou
	// (`shortfall_budget`) do que a OFERTA/estoque nao entregou
	// (`shortfall_offer`) — os dois publicados, nenhum calibrado.
	if (reanchor_active) {
		pop.basket_reanchor_valid = reanchor_valid;
		if (reanchor_valid) {
			const double goods_realized = total_life + total_lux;
			pop.basket_food_share = reanchor_plan.food_share;
			pop.basket_service_share = reanchor_plan.service_share;
			pop.basket_budget = reanchor_plan.budget;
			pop.basket_consumption_target =
				reanchor_plan.consumption_target;
			pop.basket_consumption_realized = reanchor_food_total
				+ rent_total + goods_realized
				+ port_to_double(pop.service_spend);
			pop.basket_target = reanchor_plan.basket_target;
			pop.basket_realized = rent_total + goods_realized;
			pop.basket_shortfall = std::max(0.0,
				pop.basket_target - pop.basket_realized);
			pop.basket_goods_target = reanchor_plan.goods_target;
			pop.basket_goods_feasible = reanchor_plan.goods_feasible;
			pop.basket_goods_realized = goods_realized;
			pop.basket_shortfall_budget =
				reanchor_plan.shortfall_budget;
			pop.basket_shortfall_offer = std::max(0.0,
				reanchor_plan.goods_feasible - goods_realized);
			pop.basket_service_target = reanchor_plan.service_target;
			pop.basket_service_realized = port_to_double(pop.service_spend);
			pop.basket_budget_capped = reanchor_plan.budget_capped;
		} else {
			// no_data/guardas: nenhuma divisao, nenhuma cesta publicada.
			pop.basket_food_share = 0.0;
			pop.basket_service_share = 0.0;
			pop.basket_budget = 0.0;
			pop.basket_consumption_target = 0.0;
			pop.basket_consumption_realized = 0.0;
			pop.basket_target = 0.0;
			pop.basket_realized = 0.0;
			pop.basket_shortfall = 0.0;
			pop.basket_goods_target = 0.0;
			pop.basket_goods_feasible = 0.0;
			pop.basket_goods_realized = 0.0;
			pop.basket_shortfall_budget = 0.0;
			pop.basket_shortfall_offer = 0.0;
			pop.basket_service_target = 0.0;
			pop.basket_service_realized = 0.0;
			pop.basket_budget_capped = false;
		}
	}

	// G4: guarda a demanda FINANCIADA de bens finais para a producao do dia
	// seguinte (a producao roda antes do consumo). So' com o combo ON; fora
	// dele o buffer nem e' escrito. `effective` ja' e' o que o orcamento
	// bancou — o desejo latente nao vira alvo de producao.
	if (ws_.day0_goods && ws_.day0_realistic && ws_.basket_reanchor
			&& !ws_.goods_demand_prev.empty()) {
		for (int product = 0; product < ws_.products; ++product) {
			const std::string& id =
				ws_.product_names[static_cast<std::size_t>(product)];
			if (!goods_seed::is_final_goods(id)) {
				continue;
			}
			const std::size_t offset = city_index
				* static_cast<std::size_t>(ws_.products)
				+ static_cast<std::size_t>(product);
			if (offset < ws_.goods_demand_prev.size()) {
				ws_.goods_demand_prev[offset] = std::max(0.0,
					city.markets[product].effective);
			}
		}
	}

	// Satisfação por nível (mesma média ponderada do caminho legado).
	double weighted = 0.0;
	double weight_sum = 0.0;
	for (int level_index = 0; level_index < needs_levels; ++level_index) {
		const NeedsLevel& level =
			ws_.needs_levels[static_cast<std::size_t>(level_index)];
		const double want = want_level[level_index];
		const double got = got_level[level_index];
		pop.level_want[level_index] = want;
		pop.level_consumed[level_index] = got;
		const double satisfaction = want > 0.0
			? std::clamp(got / want, 0.0, 1.0) : 0.0;
		pop.level_satisfaction[level_index] = satisfaction;
		if (want > 0.0 && level.weight > 0.0) {
			weighted += satisfaction * level.weight;
			weight_sum += level.weight;
		}
	}
	pop.needs_satisfaction = weight_sum > 0.0
		? std::clamp(weighted / weight_sum, 0.0, 1.0) : 0.0;
	pop.needs_satisfaction = std::clamp(pop.needs_satisfaction
		+ kServiceHealthSatisfactionBonus * city.private_health_cover,
		0.0, 1.0);
	pop.needs_level = 0;
	for (int level_index = 0; level_index < needs_levels; ++level_index) {
		if (pop.level_satisfaction[level_index] >= 0.5) {
			pop.needs_level = level_index + 1;
		} else {
			break;
		}
	}
	pop.needs_spend = port_to_money(needs_spent);

	// `maslow_level[k]` = pessoas que atingiram AO MENOS o degrau k (cumulativo,
	// contagem, não fração). Degrau 1 é a reserva de aluguel, que sempre existe
	// quando a comida foi paga; os demais exigem a demanda plenamente atendida.
	for (int band = 0; band < kCohortBands; ++band) {
		for (int s = 0; s < kIncomeStrata; ++s) {
			const CohortCell& cell = pop.cohorts[static_cast<std::size_t>(
				band * kIncomeStrata + s)];
			const double p = std::max(0.0, cell.people);
			if (p <= eps) {
				continue;
			}
			if (pop.satisfaction < 0.5) {
				continue;
			}
			pop.maslow_level[0] += p;
			pop.maslow_level[1] += p;
			const double basic_commit = ws_.services_demand
				? service_money[0][s] : target[0][s];
			if (demand_basic[s] > eps
					&& basic_commit + 1e-6 < demand_basic[s]) {
				continue;
			}
			pop.maslow_level[2] += p;
			if (want_by_stratum[0][s] > eps
					&& got_by_stratum[0][s] + 1e-9 < want_by_stratum[0][s]) {
				continue;
			}
			pop.maslow_level[3] += p;
			if (want_by_stratum[1][s] > eps
					&& got_by_stratum[1][s] + 1e-9 < want_by_stratum[1][s]) {
				continue;
			}
			pop.maslow_level[4] += p;
		}
	}

	// Identidades do gate B (relativas; 0 = exato). `level_spend` pode estar
	// menor que `kMaxNeedsLevels` num mundo sem `init_pop_needs` (teste/chamada
	// direta): a leitura é guardada e devolve 0 como a escrita acima.
	auto level_spend_at = [&pop](std::size_t index) {
		return index < pop.level_spend.size() ? pop.level_spend[index] : 0.0;
	};
	const double food_spend_units = port_to_double(pop.food_spend);
	const double id0 = std::fabs(port_to_double(pop.maslow_spend[0])
		- food_spend_units)
		/ std::max(1.0, std::fabs(food_spend_units));
	const double id1 = std::fabs(port_to_double(pop.maslow_spend[1])
		- rent_total)
		/ std::max(1.0, std::fabs(rent_total));
	const double id2 = std::fabs(port_to_double(pop.maslow_spend[2])
		- (level_spend_at(0) - food_spend_units))
		/ std::max(1.0, std::fabs(port_to_double(pop.maslow_spend[2])));
	const double id3 = std::fabs(port_to_double(pop.maslow_spend[3])
		- level_spend_at(1))
		/ std::max(1.0, std::fabs(port_to_double(pop.maslow_spend[3])));
	const double id4 = std::fabs(port_to_double(pop.maslow_spend[4])
		- level_spend_at(2))
		/ std::max(1.0, std::fabs(port_to_double(pop.maslow_spend[4])));
	const double identity_error = std::max(std::max(id0, id1),
		std::max(std::max(id2, id3), id4));
	// Debito e credito usam as MESMAS pecas de `Money` em cada compra: a
	// comparacao e' exata em ticks (dinheiro conservado), nao em `double`.
	const Money committed_money = pop.food_spend + pop.maslow_spend[2]
		+ pop.maslow_spend[3] + pop.maslow_spend[4];
	const Money paid_money = pop.food_spend + life_goods_money
		+ lux_goods_money + pop.service_spend;
	const double double_entry_error = committed_money.ticks == paid_money.ticks
		? 0.0
		: std::fabs(port_to_double(committed_money - paid_money))
			/ std::max(1.0, std::fabs(port_to_double(committed_money)));
	const bool violation = identity_error > 1e-6
		|| max_budget_error > 1e-6 || double_entry_error > 1e-9;
	if (city_index < scratch.maslow_diag.size()) {
		// Chamada pela fase paralela de renda: grava so' no slot da cidade; a
		// reducao para `ws_.maslow_diag` acontece serial e em ordem de indice.
		CityAccumScratch::MaslowDiagSlot& slot =
			scratch.maslow_diag[city_index];
		slot.checked = true;
		slot.cells = cell_count;
		slot.violation = violation;
		slot.max_identity_error = identity_error;
		slot.max_budget_error = max_budget_error;
		slot.max_double_entry_error = double_entry_error;
	} else {
		WorldState::MaslowDiag& diag = ws_.maslow_diag;
		diag.checks += 1;
		diag.cells += cell_count;
		diag.max_identity_error = std::max(diag.max_identity_error,
			identity_error);
		diag.max_budget_error = std::max(diag.max_budget_error,
			max_budget_error);
		diag.max_double_entry_error = std::max(diag.max_double_entry_error,
			double_entry_error);
		if (violation) {
			diag.violations += 1;
		}
	}
}

double SimCore::maslow_region_service_pool(const City& city,
		double* basic_cost_pc_out) const {
	const Region& region = city.region;
	const double population = std::max(0.0, region.region_pop);
	if (!region.ready || population <= 1e-9) {
		if (basic_cost_pc_out != nullptr) {
			*basic_cost_pc_out = 0.0;
		}
		return 0.0;
	}
	const PeopleRework& pr = ws_.people_rework;
	if (!pr.maslow || !pr.maslow_elasticity_valid
			|| !pr.maslow_income_exponent_valid) {
		if (basic_cost_pc_out != nullptr) {
			*basic_cost_pc_out = 0.0;
		}
		return 0.0;
	}
	// Custo da cesta básica NÃO-alimentar do degrau 2 aos preços da cidade-polo.
	double basic_cost_pc = 0.0;
	if (!ws_.needs_levels.empty()) {
		const NeedsLevel& level0 = ws_.needs_levels[0];
		for (const NeedsCategory& category : level0.categories) {
			if (category.id == std::string("food")) {
				continue;
			}
			basic_cost_pc += std::max(0.0, category.per_capita_day)
				* category_basket_cost_per_capita(city, category);
		}
	}
	const double food_pc = region.food_need > 1e-9
		? std::max(0.0, region.food_spend) / region.food_need : 0.0;
	const double food_cost_pc = std::max(0.0, kNeedPerCapita) * food_pc;
	const double income_pc = std::max(0.0, region.income) / population;
	const double R_pc = std::max(0.0, income_pc - food_cost_pc);
	double reference = R_pc;
	if (region.strata_ready) {
		double income_total = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			income_total += std::max(0.0, region.stratum_net_income[s]);
		}
		reference = std::max(0.0, income_total / population - food_cost_pc);
	}
	const double ratio = std::clamp(R_pc / std::max(reference, 1e-6),
		1e-6, 1e4);
	const double share = std::clamp(pr.maslow_elasticity[0]
		* std::pow(ratio, std::max(0.0, pr.maslow_income_exponent[0])),
		0.0, 1.0);
	if (basic_cost_pc_out != nullptr) {
		*basic_cost_pc_out = basic_cost_pc;
	}
	return std::min(basic_cost_pc, share * R_pc) * population;
}
} // namespace ogs
