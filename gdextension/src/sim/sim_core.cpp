#include "sim_core.h"

#include "balance.h"
#include "bank.h"
#include "bop.h"
#include "central_bank.h"
#include "cohorts.h"
#include "deposit.h"
#include "monetary.h"
#include "city_gov.h"
#include "profiling.h"
#include "services_demand.h"
#include "storage.h"
#include "sim_constants.h"
#include "sim_labor.h"
#include "treasury.h"
#include "underemployment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ogs {

SimCore::SimCore(WorldState& ws) : ws_(ws) {}

// ------------------------------------------------------------------
// S16 — paralelismo determinístico por cidade.
// ------------------------------------------------------------------

int SimCore::effective_threads() const {
	if (sim_threads_ <= 0) {
		// FASE MT (docs/economy/parallel_sim.md sec 5.1): `OGS_THREADS=N`
		// escolhe o numero de threads quando o chamador nao fixou um valor
		// explicito via `set_sim_threads`. Teto 8; ausente mantem o automatico.
		if (const char *env_threads = std::getenv("OGS_THREADS")) {
			char *end = nullptr;
			const long parsed = std::strtol(env_threads, &end, 10);
			if (end != env_threads && parsed > 0) {
				return std::clamp(static_cast<int>(parsed), 1, 8);
			}
		}
		const int hw = static_cast<int>(std::thread::hardware_concurrency());
		return std::clamp(hw - 2, 1, 8);
	}
	return sim_threads_;
}

ThreadPool& SimCore::pool() {
	const int n = effective_threads();
	if (!pool_ || pool_->thread_count() != n) {
		pool_.reset(new ThreadPool(n));
	}
	return *pool_;
}

void SimCore::set_sim_threads(int threads) {
	// Guarda o valor; o pool é (re)criado sob demanda na próxima fase paralela.
	sim_threads_ = std::max(0, threads);
}

// ------------------------------------------------------------------
// Helpers compartilhados.
// ------------------------------------------------------------------

City* SimCore::find_city(const std::string& id) {
	const auto found = ws_.city_lookup.find(id);
	if (found == ws_.city_lookup.end()) {
		return nullptr;
	}
	return &ws_.cities[static_cast<std::size_t>(found->second)];
}

const City* SimCore::find_city(const std::string& id) const {
	const auto found = ws_.city_lookup.find(id);
	if (found == ws_.city_lookup.end()) {
		return nullptr;
	}
	return &ws_.cities[static_cast<std::size_t>(found->second)];
}

void SimCore::set_regional_cash(bool enabled, int external_subceiling) {
	// R1b (QA t173): o Tesouro Nacional so existe com o caixa unico regional.
	// Desligar o caixa regional desliga o Tesouro na MESMA chamada —
	// reconcilia o gasto pendente, devolve o saldo do Tesouro ao mundo OFF
	// (dinheiro real na primeira cidade da nacao) e limpa a flag. Sem isso a
	// combinacao invalida sobrevivia e `treasury::enabled()` continuava true.
	if (!enabled && ws_.national_treasury) {
		treasury::reconcile(ws_);
		treasury::clear_counters(ws_);
		treasury::drain_to_regions(ws_);
		ws_.national_treasury = false;
		ws_.gov_cash_open.clear();
		ws_.treasury_config_error =
			"regional_cash desligado; national_treasury tratado como desligado";
	}
	// R1c: desligar o caixa regional desliga as empresas-do-caixa-proprio na
	// mesma chamada (a flag nao tem sentido sem o pool).
	if (!enabled) {
		ws_.firms_own_cash = false;
		ws_.firms_config_error.clear();
	}
	ws_.regional_cash = enabled;
	ws_.external_subceiling = external_subceiling;
	for (City& city : ws_.cities) {
		// R1a (medicao): o modo do sub-teto vale em qualquer chamada - trocar
		// de modo nao mexe no dinheiro, so na leitura do teto.
		city.external_subceiling = external_subceiling;
		// Preserva o total: ao ligar, o pool nasce da soma dos dois caixas;
		// ao desligar, os dois campos seguem como o estado (private_cash sai
		// do save).
		if (enabled && !city.unified_cash) {
			city.unified_cash = true;
			// Semeadura ANTES da fatia: `measured_firm_revenue_share` le os
			// sub-saldos quando o pool esta ligado; sincronizar primeiro evita
			// medir 50/50 com os subs ainda zerados.
			city.sync_private_cash();
			// R1a (continuacao): a fatia inicial do experimento t160-t163 e a
			// razao dos dois caixas no instante da fusao; o pendulo mensal a
			// atualiza depois.
			if (city.firm_revenue_share < 0.0) {
				city.firm_revenue_share =
					city.measured_firm_revenue_share();
			}
		} else if (enabled) {
			// Save/cidade que ja veio com o pool: garante a invariante dos
			// sub-saldos (idempotente em save novo).
			city.normalize_subbalances();
		} else {
			city.unified_cash = false;
			city.private_cash = Money{};
			city.firm_sub = Money{};
			city.service_sub = Money{};
			city.firm_revenue_share = -1.0;
			city.firm_external_paid_today = 0.0;
			city.service_external_paid_today = 0.0;
		}
	}
}

void SimCore::set_r1_diag(bool enabled) {
	// R1a (t163): instrumentacao de medicao. Nao decide nada; so habilita as
	// escritas do livro por cidade (com false, nenhum numero do mundo muda).
	for (City& city : ws_.cities) {
		city.r1_diag = enabled;
		city.r1_reset_day();
	}
}

void SimCore::set_r3_diag(bool enabled) {
	// R3.0: instrumentacao de medicao do setor externo. Nao decide nada; com
	// false nenhuma escrita acontece e o mundo e bit-identico ao de antes.
	ws_.r3.enabled = enabled;
	if (!enabled) {
		ws_.r3.reset_all();
	}
}

void SimCore::set_world_price_min_volume_share(double share) {
	// R3c: parametro de publicacao do preco mundial (nao entra na trajetoria).
	ws_.world_price.min_volume_share = std::clamp(share, 0.0, 1.0);
}

void SimCore::set_external_rework(const ExternalRework& flags) {
	ws_.external_rework = flags;
	ws_.r3.enabled = flags.probe;
	if (!flags.probe) {
		ws_.r3.reset_all();
	}
	// R3b: a rampa le a fracao declarada no rework.json. Desligada a flag, a
	// base de rateio e descartada (nao ha devolucao possivel).
	ws_.transport_cash_return_daily_frac =
		std::clamp(flags.transport_cash_return_daily_frac, 0.0, 1.0);
	if (!flags.freight_owner) {
		ws_.freight_owner_activity.clear();
	}
	// R3c: o preco mundial e estado de RUNTIME. Desligado, o anel e descartado
	// (nada sobrevive ao save nem a um A/B com a flag OFF).
	if (!flags.world_trade) {
		ws_.world_price.reset();
	} else {
		ws_.world_price.ensure(ws_.products);
	}
	// R3e: o BoP/fx_private e' estado do mundo quando ligado (save v45). Ao
	// LIGAR a flag pela primeira vez (ou desligar), o estado e' zerado; uma
	// reaplicacao das mesmas flags (ex.: depois de um load) preserva o que veio
	// do save.
	if (!flags.bop || !ws_.bop.enabled) {
		ws_.bop.reset_all();
	}
	ws_.bop.enabled = flags.bop;
}

void SimCore::phase_freight_return() {
	if (!ws_.external_rework.freight_owner) {
		return;
	}
	const double frac = std::clamp(
		ws_.transport_cash_return_daily_frac, 0.0, 1.0);
	if (frac <= 0.0 || ws_.transport_cash.ticks <= 0) {
		return;
	}
	// Base de rateio: atividade de frete acumulada por cidade de ORIGEM. Sem
	// nenhuma atividade medida nao ha como ratear (o estoque fica parado; o
	// estado e honesto, nunca um rateio igualitario inventado).
	std::vector<double> weights(ws_.cities.size(), 0.0);
	double total = 0.0;
	for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
		const auto found =
			ws_.freight_owner_activity.find(ws_.cities[index].id);
		if (found != ws_.freight_owner_activity.end() && found->second > 0.0) {
			weights[index] = found->second;
			total += found->second;
		}
	}
	if (total <= 0.0) {
		return;
	}
	// BORDA: o orcamento do dia e' uma fracao do vaso em TICKS. A fracao e'
	// quantizada UMA vez (nanos inteiros) e o produto cai para baixo: a parte
	// sub-tick fica no vaso, nunca e' inventada. O rateio por maior-resto
	// entrega a soma EXATA do orcamento (nenhum tick sobra ou some).
	const std::int64_t frac_nano =
		static_cast<std::int64_t>(std::llround(frac * 1.0e9));
	Money budget = Money::from_ticks(static_cast<std::int64_t>(
		(static_cast<__int128>(ws_.transport_cash.ticks) * frac_nano)
		/ 1000000000));
	if (budget.ticks > ws_.transport_cash.ticks) {
		budget = ws_.transport_cash;
	}
	if (budget.ticks <= 0) {
		return;
	}
	const std::vector<Money> parts =
		split_largest_remainder(budget, weights);
	for (std::size_t index = 0; index < parts.size(); ++index) {
		if (parts[index].ticks <= 0) {
			continue;
		}
		City& city = ws_.cities[index];
		// Transferencia estrita: o vaso perde exatamente o que a cidade
		// recebe; `money_total` nao muda. O credito no caixa (ainda `double`,
		// B5 pendente) recebe o MESMO valor quantizado uma unica vez.
		const double paid = port_to_double(parts[index]);
		ws_.transport_cash -= parts[index];
		city.service_receive(paid);
		ws_.r3.note_transport_return(city.nation, city.id, paid);
	}
}

void SimCore::apply_regional_cash_after_load(bool saved_flag,
		bool has_saved_flag) {
	const bool enabled = has_saved_flag ? saved_flag : ws_.regional_cash;
	ws_.regional_cash = enabled;
	for (City& city : ws_.cities) {
		// R1a (medicao): o modo vem da configuracao ja aplicada (rework.json).
		city.external_subceiling = ws_.external_subceiling;
		if (enabled) {
			if (!city.unified_cash) {
				// Save anterior a flag (ou sem a chave): o pool nasce da soma
				// e os sub-saldos sao semeados dos dois caixas antigos.
				city.unified_cash = true;
				city.sync_private_cash();
			} else {
				// Save ON: `normalize_subbalances` fecha a invariante e e
				// idempotente quando o save ja trouxe os dois sub-saldos.
				city.normalize_subbalances();
			}
			// Save sem a fatia medida (anterior a esta correcao): deriva da
			// razao dos espelhos, que o load preservou.
			if (city.firm_revenue_share < 0.0) {
				city.firm_revenue_share =
					city.measured_firm_revenue_share();
			}
		} else {
			city.unified_cash = false;
			city.private_cash = Money{};
			city.firm_sub = Money{};
			city.service_sub = Money{};
			city.firm_revenue_share = -1.0;
			city.firm_external_paid_today = 0.0;
			city.service_external_paid_today = 0.0;
		}
	}
}

void SimCore::set_national_treasury(bool enabled, double budget_share,
		double floor_fraction, double works_share,
		double maintenance_share) {
	// R1b - configuracao invalida: o Tesouro so existe com o caixa unico
	// regional (R1a). A flag e tratada como desligada e o motivo fica no
	// `treasury_config_error` (a fachada imprime no log do Godot).
	if (enabled && !ws_.regional_cash) {
		ws_.treasury_config_error =
			"rework.national_treasury requer rework.regional_cash ligado; "
			"flag tratada como desligada";
		if (ws_.national_treasury) {
			treasury::reconcile(ws_);
			treasury::clear_counters(ws_);
			treasury::drain_to_regions(ws_);
		}
		ws_.national_treasury = false;
		return;
	}
	ws_.treasury_config_error.clear();
	ws_.regional_budget_share = std::isfinite(budget_share)
		? std::clamp(budget_share, 0.0, 1.0) : 1.0;
	ws_.regional_budget_floor_fraction = std::isfinite(floor_fraction)
		? std::clamp(floor_fraction, 0.0, 1.0) : 0.5;
	ws_.regional_budget_works_share = std::isfinite(works_share)
		? std::clamp(works_share, 0.0, 1.0) : 0.35;
	ws_.regional_budget_maintenance_share = std::isfinite(maintenance_share)
		? std::clamp(maintenance_share, 0.0, 1.0) : 0.5;
	if (enabled && !ws_.national_treasury) {
		ws_.national_treasury = true;
	}
	if (!enabled && ws_.national_treasury) {
		// Desligar nao destroi dinheiro: o saldo do Tesouro (o unico caixa
		// publico sob ON) vira dinheiro real na primeira cidade da nacao
		// (mundo OFF). Os contadores regionais sao LIMITE do mes: entram
		// zerados (somar os dois contava o mesmo dinheiro duas vezes e criava
		// moeda com o mes aberto — QA t173).
		treasury::reconcile(ws_);
		treasury::clear_counters(ws_);
		treasury::drain_to_regions(ws_);
		ws_.national_treasury = false;
		ws_.gov_cash_open.clear();
		return;
	}
	if (ws_.national_treasury && !ws_.regional_budget_started
			&& !ws_.cities.empty()) {
		// Primeira aplicacao com mundo montado: nao pode sobrar caixa
		// publico estacionado na regiao (vira saldo do Tesouro) e o mes
		// corrente ja abre com dotacao.
		treasury::absorb_public_cash(ws_);
		treasury::start_month(ws_);
		ws_.gov_cash_open.clear();
	}
}

void SimCore::set_firms_own_cash(bool enabled) {
	// R1c: a flag so existe sobre o caixa unico regional (mesma regra do
	// Tesouro). A combinacao invalida e tratada como desligada e o motivo fica
	// em `firms_config_error` (a fachada imprime no log do Godot).
	if (enabled && !ws_.regional_cash) {
		ws_.firms_config_error =
			"rework.firms_own_cash requer rework.regional_cash ligado; "
			"flag tratada como desligada";
		ws_.firms_own_cash = false;
		return;
	}
	ws_.firms_config_error.clear();
	ws_.firms_own_cash = enabled;
}

void SimCore::apply_firms_own_cash_after_load(bool saved_flag,
		bool has_saved_flag) {
	// A flag do save vence a configuracao; save sem a chave mantem a flag ja
	// aplicada (configuracao). A validacao com `regional_cash` e a mesma.
	const bool enabled = has_saved_flag ? saved_flag : ws_.firms_own_cash;
	set_firms_own_cash(enabled);
}

void SimCore::set_banks_rework(const BanksRework& cfg) {
	// R2a (QA M1): reconfigurar depois de um load NAO pode reabilitar a
	// capitalizacao retroativa. `seed_source = loaded_save` e `seeded` sao
	// estado do MUNDO, nao da configuracao: a config nova (sem esses campos)
	// nao os apaga. Sem isto, `set_rework_params` chamado depois do load
	// devolvia o gancho mensal publico ao mundo carregado (plano 7.7).
	const std::string prev_seed_source = ws_.banks_rework.seed_source;
	const bool prev_seeded = ws_.banks_rework.seeded;
	ws_.banks_rework = cfg;
	BanksRework& br = ws_.banks_rework;
	br.config_error.clear();
	const auto add_error = [&br](const char* text) {
		if (!br.config_error.empty()) {
			br.config_error += "; ";
		}
		br.config_error += text;
	};
	if (br.enabled && !ws_.regional_cash) {
		add_error("rework.banks requer rework.regional_cash");
		br.enabled = false;
	}
	if (br.capital && !br.enabled) {
		add_error("banks.capital requer banks.enabled");
		br.capital = false;
	}
	if (br.deposits && (!br.enabled || !br.capital)) {
		add_error("banks.deposits requer banks.enabled e banks.capital");
		br.deposits = false;
	}
	if (br.resolution && !br.enabled) {
		add_error("banks.resolution requer banks.enabled");
		br.resolution = false;
	}
	br.dividend_target_ratio = std::clamp(
		br.dividend_target_ratio > 0.0 ? br.dividend_target_ratio : 0.10,
		0.0, 1.0);
	br.dividend_cash_floor_ratio = std::clamp(
		br.dividend_cash_floor_ratio, 0.0, 1.0);
	br.seed_floor_days_treasury = std::max(0.0,
		br.seed_floor_days_treasury);
	br.seed_public_month_frac = std::clamp(br.seed_public_month_frac,
		0.0, 1.0);
	br.seed_public_min_ticket_frac = std::clamp(
		br.seed_public_min_ticket_frac, 0.0, 1.0);
	br.protected_food_months = std::max(0.0, br.protected_food_months);
	br.alloc_min_capital_ratio = std::max(0.0, br.alloc_min_capital_ratio);
	br.alloc_pendulum_month = std::clamp(br.alloc_pendulum_month, 0.0, 1.0);
	br.liquidity_min_reserve_ratio = std::max(0.0,
		br.liquidity_min_reserve_ratio);
	br.auction_discount_private = std::clamp(
		br.auction_discount_private, 0.0, 1.0);
	br.auction_discount_public = std::clamp(
		br.auction_discount_public, 0.0, 1.0);
	br.charter_max_pct_gdp = std::max(0.0, br.charter_max_pct_gdp);
	br.charter_max_treasury_months = std::max(0.0,
		br.charter_max_treasury_months);
	// §12.6.3-C (R6): o fundo de capitalizacao so' existe com os depositos
	// (e' o mesmo `capacity()` que ele destrava). Teto/fracao/piso sao
	// declarados; valor invalido cai no default de jogo.
	if (br.capacity_fund && (!br.enabled || !br.deposits)) {
		add_error("banks.capacity_fund requer banks.enabled e banks.deposits");
		br.capacity_fund = false;
	}
	br.capacity_fund_max_pct_gdp = std::clamp(
		br.capacity_fund_max_pct_gdp, 0.0, 1.0);
	br.capacity_fund_ticket_frac = std::clamp(
		br.capacity_fund_ticket_frac, 0.0, 1.0);
	br.capacity_fund_floor_days = std::max(0.0,
		br.capacity_fund_floor_days);
	if (!br.enabled) {
		// OFF: nenhuma sub-flag ligada e nenhum campo novo e escrito.
		br.capital = false;
		br.deposits = false;
		br.resolution = false;
		br.capacity_fund = false;
		br.seed_source = "disabled";
	} else if (prev_seed_source == "loaded_save") {
		// Mundo carregado: continua sem seed retroativo, qualquer que seja a
		// chamada de configuracao que veio depois.
		br.seed_source = "loaded_save";
	} else if (prev_seeded) {
		// Mundo novo ja semeado: a identidade e o "ja rodou" sobrevivem a uma
		// reconfiguracao da mesma sessao.
		br.seed_source = prev_seed_source;
		br.seeded = true;
	}
}

void SimCore::apply_banks_rework_after_load(bool has_saved_flag) {
	// O bloco salvo (ou a configuracao do rework.json quando o save e anterior
	// ao v44) passa pela MESMA validacao. O seed NAO roda em save carregado:
	// `seed_source = loaded_save` desliga o gancho privado e o mensal publico.
	const BanksRework saved = ws_.banks_rework;
	(void)has_saved_flag;
	set_banks_rework(saved);
	if (ws_.banks_rework.enabled) {
		ws_.banks_rework.seed_source = "loaded_save";
	}
	// R2b1: reconstroi o elo derivado cidade/grupo -> mundo.
	deposit::link(ws_);
	// R2b1 (fix A1): save sem `debt_claims` (v44 antigo/v43) tem a divida
	// atribuida ao credor da regra de hoje. Sem isto a divida sem claim
	// ficaria zumbi assim que um emprestimo novo acendesse o modo por claim.
	bank::rebuild_claims_after_load(ws_);
}

void SimCore::phase_bank_deposits() {
	bank::sweep_deposits(ws_);
}

void SimCore::apply_national_treasury_after_load(bool saved_flag,
		bool has_saved_flag, const std::map<std::string, Money>& saved_balances,
		double collected_total, double spent_total) {
	const bool was_on = has_saved_flag && saved_flag;
	bool enabled = has_saved_flag ? saved_flag : ws_.national_treasury;
	if (enabled && !ws_.regional_cash) {
		ws_.treasury_config_error =
			"save com national_treasury sem regional_cash; flag tratada como "
			"desligada";
		enabled = false;
	}
	if (!enabled) {
		ws_.national_treasury = false;
		if (was_on) {
			// Os saldos/contadores do save eram virtuais (ON); no mundo OFF
			// eles viram dinheiro real, sem criar nem destruir total.
			ws_.nation_treasury = saved_balances;
			for (auto& row : ws_.nation_treasury) {
				// B5a: o saldo vem em ticks; a guarda de finitude roda na
				// porta (o mapa antigo podia carregar NaN).
				const double value = port_to_double(row.second);
				row.second = std::isfinite(value)
					? port_to_money(std::max(0.0, value)) : Money{};
			}
			treasury::drain_to_regions(ws_);
		}
		return;
	}
	ws_.treasury_config_error.clear();
	ws_.national_treasury = true;
	ws_.nation_treasury = saved_balances;
	for (auto& row : ws_.nation_treasury) {
		// O saldo do Tesouro pode ser NEGATIVO (divida do Estado desde o fix
		// do vazamento `private_plants`): preservar o sinal conserva o
		// `money_total` no save/load; zerar criaria dinheiro ao carregar.
		const double value = port_to_double(row.second);
		row.second = std::isfinite(value) ? port_to_money(value) : Money{};
	}
	ws_.treasury_collected_total = std::isfinite(collected_total)
		? std::max(0.0, collected_total) : 0.0;
	ws_.treasury_spent_total = std::isfinite(spent_total)
		? std::max(0.0, spent_total) : 0.0;
	if (!has_saved_flag) {
		// Migracao v42->v43 (save anterior ao R1b) carregado com a flag ON
		// pela configuracao: no mundo antigo `government_budget` e
		// `CityGov::cash` eram dinheiro real, mas sob ON os contadores sao
		// limite e nao entram em `money_total`. Sem absorver, o caixa
		// municipal saia do total (o dinheiro sumia) e a dotacao derivada
		// ficava sem lastro (o 1o gasto adiava tudo) — QA t173. Absorver
		// conserva o total: o caixa vira saldo do Tesouro e o mes corrente
		// abre com dotacao, o mesmo caminho da primeira aplicacao em mundo
		// vivo. O valor absorvido entra em `treasury_collected_total`, para a
		// identidade `coletado == gasto + saldo` continuar valendo. Nada e
		// criado nem destruido.
		treasury::absorb_public_cash(ws_);
		treasury::start_month(ws_);
		ws_.gov_cash_open.clear();
		return;
	}
	ws_.regional_budget_started = true;
	const std::size_t gov_count = std::min(ws_.cities.size(),
		ws_.city_gov.size());
	for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
		City& city = ws_.cities[index];
		// Save antigo/sem os contadores: deriva o limite do que ainda existe
		// nos restantes (nada e criado; o Tesouro continua a fonte).
		if (city.regional_budget_limit_month <= 0.0) {
			city.regional_budget_limit_month =
				std::max(0.0, port_to_double(city.government_budget))
				+ (index < gov_count
					? std::max(0.0,
						port_to_double(ws_.city_gov[index].cash)) : 0.0);
		}
		city.regional_budget_open_services =
			std::max(0.0, port_to_double(city.government_budget));
		city.regional_budget_open_works = index < gov_count
			? std::max(0.0, port_to_double(ws_.city_gov[index].cash)) : 0.0;
	}
}

void SimCore::reconcile_regional_budget() {
	treasury::reconcile(ws_);
}

void SimCore::set_land_capacity(const std::string& city_id, int product,
		double value) {
	if (product < 0 || product >= ws_.products) {
		return;
	}
	City* city = find_city(city_id);
	if (city == nullptr) {
		return;
	}
	city->land_capacity[product] = std::max(0.0, value);
}

void SimCore::rebuild_indexes(bool full) {
	// Caminho barato (todo tick): SÓ o índice de construções por cidade, que é
	// o único que muda dentro do jogo (falida removida no prólogo, obra
	// concluída no tick). Cidades, nações, massas de terra e o lookup por id só
	// mudam no carregamento — esses são refeitos com full=true (load, set_urban,
	// cenário de validação e rollback de invariante).
	if (full) {
		// A2: tabelas de nomes (ordem lexicográfica: reproduz a ordem das somas
		// que hoje itera std::map<std::string, ...>).
		std::vector<std::string> nations;
		std::vector<std::string> landmasses;
		nations.reserve(ws_.cities.size() / 4 + 8);
		landmasses.reserve(ws_.cities.size() / 8 + 8);
		for (const City& city : ws_.cities) {
			nations.push_back(city.nation);
			landmasses.push_back(city.landmass);
		}
		for (const Port& port : ws_.ports) {
			nations.push_back(port.nation);
			landmasses.push_back(port.landmass);
		}
		for (const std::string& nation : ws_.fleet_order) {
			nations.push_back(nation);
		}
		for (const Group& group : ws_.groups) {
			nations.push_back(group.origin_nation);
		}
		for (const Currency& currency : ws_.currencies) {
			for (const std::string& nation : currency.nations) {
				nations.push_back(nation);
			}
		}
		for (const Tariff& tariff : ws_.tariffs) {
			if (tariff.buyer != "*") {
				nations.push_back(tariff.buyer);
			}
			if (tariff.seller != "*") {
				nations.push_back(tariff.seller);
			}
		}
		for (const FdiPolicy& policy : ws_.fdi_policies) {
			nations.push_back(policy.nation);
		}
		for (const SectorIncentive& incentive : ws_.incentives) {
			nations.push_back(incentive.nation);
		}
		for (const auto& row : ws_.confidence) {
			nations.push_back(row.first);
		}
		for (const auto& row : ws_.group_flows) {
			nations.push_back(row.first);
		}
		for (const auto& row : ws_.minimum_wages) {
			nations.push_back(row.first);
		}
		ws_.nation_table.build(nations);
		ws_.landmass_table.build(landmasses);
		for (City& city : ws_.cities) {
			city.nation_index = ws_.nation_table.find(city.nation);
			city.landmass_index = ws_.landmass_table.find(city.landmass);
		}
		ws_.city_lookup.clear();
		ws_.city_lookup.reserve(ws_.cities.size() * 2);
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			ws_.city_lookup.emplace(ws_.cities[index].id, static_cast<int>(index));
		}
		// F9 (perf): o mapa de grupos por id tambem e' derivado. Refazer no
		// rebuild completo garante que todo construtor de mundo (load,
		// rollback, cenario de validacao, fixture de teste) chegue ao tick
		// com o lookup completo; os caminhos de save/seed ja' o registram.
		ws_.group_lookup.clear();
		ws_.group_lookup.reserve(ws_.groups.size() * 2);
		for (std::size_t index = 0; index < ws_.groups.size(); ++index) {
			ws_.group_lookup[ws_.groups[index].id] =
				static_cast<int>(index);
		}
		// F4: cidades por nação, na ordem estável dos índices de cidade. A frota
		// é nacional (o governo compra combustível/peças/veículos no mercado
		// interno), então a compra visita só as cidades da nação, nunca o mundo.
		ws_.cities_by_nation.clear();
		ws_.cities_by_nation.reserve(ws_.nation_table.size() + 8);
		ws_.fleet_order.clear();
		ws_.fleet_order.reserve(ws_.nation_table.size() + 8);
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			const std::string& nation = ws_.cities[index].nation;
			auto found = ws_.cities_by_nation.find(nation);
			if (found == ws_.cities_by_nation.end()) {
				found = ws_.cities_by_nation.emplace(nation, std::vector<int>{}).first;
				ws_.fleet_order.push_back(nation);
			}
			found->second.push_back(static_cast<int>(index));
		}
		// A2: o índice de tarifas usa as tabelas de nação/produto; refaz aqui
		// (o load chama rebuild_tariff_lookup antes das cidades existirem).
		rebuild_tariff_lookup();
		// G2: mapeamento produto→tipo e o índice de cidade dos armazéns
		// (depende do city_lookup, criado acima).
		ogs::rebuild_storage_indexes(ws_);
		// Caminho quente abaixo: o índice por cidade e o de construções.
	}
	// Uma lista de construções por cidade: as fases do tick e o resumo passam a
	// visitar só as construções locais, em vez de varrer o mundo inteiro.
	if (ws_.buildings_by_city.size() != ws_.cities.size()) {
		ws_.buildings_by_city.resize(ws_.cities.size());
	}
	for (std::vector<int>& list : ws_.buildings_by_city) {
		list.clear();  // preserva a capacidade: nada de 834 realocações por dia
	}
	for (std::size_t index = 0; index < ws_.buildings.size(); ++index) {
		Building& building = ws_.buildings[index];
		if (building.city_index < 0 && !building.city.empty()) {
			const auto found = ws_.city_lookup.find(building.city);
			building.city_index =
				found == ws_.city_lookup.end() ? -1 : found->second;
		}
		if (building.city_index < 0
				|| building.city_index >= static_cast<int>(ws_.buildings_by_city.size())) {
			continue;
		}
		ws_.buildings_by_city[static_cast<std::size_t>(building.city_index)]
			.push_back(static_cast<int>(index));
	}
}

// B4 (diagnostico, so leitura): mesma contagem com a poupanca por ESTRATO no
// lugar do escalar `pop.savings`. O escalar so' e' recomposto no fecho da
// renda; no meio do dia os salarios vivem em `pop.stratum_savings[]` e o
// escalar fica defasado (a diferenca chega a dezenas de milhoes e nao e'
// dinheiro criado nem destruido). Serve para medir a conservacao em qualquer
// fronteira de fase; no fecho do dia o valor coincide com `money_total`.
//
// MEDICAO (caca de conservacao): a soma e' em TICKS inteiros. Todos os campos
// monetarios ja' sao `Money`; o unico resto `double` (fundo de obra da
// prefeitura) e' gravado a partir de ticks e entra por `city_gov::money_ticks`
// (porta explicita). `extras` fica em 0.0 como campo de compatibilidade.
double SimCore::audit_money_total() const {
	const AuditTicks audit = audit_money_ticks(false);
	return static_cast<double>(audit.ticks) / static_cast<double>(kMoneyScale)
		+ audit.extras;
}

SimCore::AuditTicks SimCore::audit_money_ticks(bool inflight) const {
	AuditTicks out;
	std::int64_t& ticks = out.ticks;
	out.extras = 0.0;
	auto add_money = [&ticks](Money amount) { ticks += amount.ticks; };
	add_money(ws_.transport_cash);
	add_money(ws_.foreign_cash);
	add_money(ws_.construction_cash);
	add_money(ws_.power_cash);
	for (const PowerPlant& plant : ws_.power_plants) {
		add_money(plant.cash);
	}
	// R1b: Tesouro Nacional em ticks (era `treasury::total_balance`, soma
	// ingenua de doubles).
	for (const auto& row : ws_.nation_treasury) {
		add_money(row.second);
	}
	for (const City& city : ws_.cities) {
		add_money(city.pop.savings);
		// D-139 (leva 1): os caixas do setor privado sao `Money` - somam em
		// ticks inteiros, sem a fracao sub-tick que a serie de unidades
		// carregava.
		if (!ws_.national_treasury) {
			add_money(city.firm_cash);
			add_money(city.service_cash);
			add_money(city.government_budget);
		} else {
			add_money(city.private_total_money());
		}
		add_money(city.capital_income_next);
		add_money(city.rent_income_next);
		add_money(city.region.cash);
	}
	for (const Group& group : ws_.groups) {
		add_money(group.cash);
	}
	for (const EnergyCompany& company : ws_.energy_companies) {
		add_money(company.cash);
	}
	for (const auto& row : ws_.banks) {
		add_money(row.second.cash);
	}
	for (const auto& row : ws_.deposit_insurance) {
		add_money(row.second.fund);
	}
	for (const ConstructionProject& project : ws_.construction_projects) {
		add_money(project.reserved);
	}
	add_money(city_gov::money_ticks(ws_));
	// D-139 (so' quando `inflight`): dinheiro que ja' saiu do pagador e ainda
	// nao virou poupanca dos quintis - o salario do dia por nivel e por
	// quintil e a receita informal realizada. Sem essas contas o audit
	// "perde" o valor entre a folha (labor) e o fecho da renda (income) e a
	// oscilacao esconde qualquer vazamento de fase.
	if (inflight) {
		for (const City& city : ws_.cities) {
			const Pop& pop = city.pop;
			for (int level = 0; level < kEducationLevels; ++level) {
				add_money(pop.wage_income_by_level[level]);
			}
			add_money(pop.informal_service_revenue);
			add_money(city.region.informal_service_revenue);
		}
	}
	// B4: troca o escalar defasado pela soma dos estratos (mesma correcao do
	// `money_total`; o escalar ja' entrou acima). Os dois sao `Money`: a
	// correcao e' exata em ticks.
	for (const City& city : ws_.cities) {
		const Pop& pop = city.pop;
		if (!pop.strata_ready) {
			continue;
		}
		ticks -= pop.savings.ticks;
		for (int s = 0; s < kIncomeStrata; ++s) {
			add_money(std::max(Money{}, pop.stratum_savings[s]));
		}
	}
	return out;
}

double SimCore::money_total() const {
	double total = port_to_double(ws_.transport_cash)
		+ port_to_double(ws_.foreign_cash)
		+ port_to_double(ws_.construction_cash)
		+ port_to_double(ws_.power_cash);
	// B1 (`power_fuel` ON): o caixa proprio de cada usina e' dinheiro do
	// mundo. OFF fica 0 e a soma nao muda. B6: ticks (porta de display).
	for (const PowerPlant& plant : ws_.power_plants) {
		total += port_to_double(plant.cash);
	}
	// R1b: o saldo do Tesouro Nacional por nacao e o UNICO caixa publico com a
	// flag ligada. Os restantes de orcamento regional de servicos
	// (`City::government_budget`) e de obras (`CityGov::cash`) sao apenas
	// contadores de limite do mes — nao sao dinheiro e nao entram no total.
	total += treasury::total_balance(ws_);
	for (const City& city : ws_.cities) {
		// capital_income_next é um crédito pendente às famílias: entra no total
		// para a conservação valer em qualquer ponto do tick. O caixa da região
		// (B3) é dinheiro do mundo, como o das famílias.
		// A expressão do OFF é a MESMA do mundo anterior, termo a termo: em
		// debug (sem otimização) reordenar a soma muda ulps e o digest.
		if (!ws_.national_treasury) {
			total += port_to_double(city.pop.savings)
			       + port_to_double(city.firm_cash)
			       + port_to_double(city.service_cash)
			       + port_to_double(city.government_budget)
			       + port_to_double(city.capital_income_next)
			       + port_to_double(city.rent_income_next)
			       + port_to_double(city.region.cash);
		} else {
			total += port_to_double(city.pop.savings) + city.private_total()
			       + port_to_double(city.capital_income_next)
			       + port_to_double(city.rent_income_next)
			       + port_to_double(city.region.cash);
		}
	}
	// F9: o caixa dos grupos é dinheiro do mundo (capital retido/dividendos a
	// pagar). Sem ele, mover lucro da firma para o grupo pareceria destruição.
	for (const Group& group : ws_.groups) {
		total += port_to_double(group.cash);
	}
	// Usinas privadas: o caixa da empresa de energia é caixa de dono, como o
	// do grupo F9. Vazio no OFF; nenhum termo muda no caminho anterior.
	for (const EnergyCompany& company : ws_.energy_companies) {
		total += port_to_double(company.cash);
	}
	// C3 (D-107): o caixa do banco agregado também é dinheiro do mundo (lucro
	// retido do spread e o capital pago pelo Tesouro).
	for (const auto& row : ws_.banks) {
		total += port_to_double(row.second.cash);
	}
	// C6 (D-114): o fundo de seguro de depósito é dinheiro do mundo (o
	// prêmio sai do caixa do banco; o pagamento volta como caixa do banco
	// resolvido). Sem fundo (mundo base) o total é idêntico à C4.
	for (const auto& row : ws_.deposit_insurance) {
		total += port_to_double(row.second.fund);
	}
	// §15: o fundo reservado de cada obra (capital do investimento debitado no
	// início) é dinheiro do mundo — soma para a conservação valer entre o débito
	// (na decisão) e o pagamento incremental (no tick).
	for (const ConstructionProject& project : ws_.construction_projects) {
		total += port_to_double(project.reserved);
	}
	// §19 W2/W3: caixa da prefeitura (inclui aluguel pago a dono público) e
	// fundo das obras urbanas ainda não pagos — dinheiro do mundo.
	total += city_gov::money_total(ws_);
	return total;
}

std::int64_t SimCore::money_total_ticks() const {
	// D-140 (QA a): espelho de `money_total()` em TICKS, folha a folha, mesma
	// ordem e mesmas condicoes (`national_treasury`). Qualquer folha nova em
	// `money_total` precisa entrar AQUI tambem (o invariante compara este
	// numero com `cash_residual_ticks()` do balanco).
	std::int64_t total = 0;
	const auto add = [&total](std::int64_t amount) {
		std::int64_t next = 0;
		if (__builtin_add_overflow(total, amount, &next)) {
			detail::money_overflow("money_total_ticks");
		}
		total = next;
	};
	add(ws_.transport_cash.ticks);
	add(ws_.foreign_cash.ticks);
	add(ws_.construction_cash.ticks);
	add(ws_.power_cash.ticks);
	for (const PowerPlant& plant : ws_.power_plants) {
		add(plant.cash.ticks);
	}
	for (const auto& row : ws_.nation_treasury) {
		add(row.second.ticks);
	}
	for (const City& city : ws_.cities) {
		add(city.pop.savings.ticks);
		if (!ws_.national_treasury) {
			add(city.firm_cash.ticks);
			add(city.service_cash.ticks);
			add(city.government_budget.ticks);
		} else {
			add(city.private_total_money().ticks);
		}
		add(city.capital_income_next.ticks);
		add(city.rent_income_next.ticks);
		add(city.region.cash.ticks);
	}
	for (const Group& group : ws_.groups) {
		add(group.cash.ticks);
	}
	for (const EnergyCompany& company : ws_.energy_companies) {
		add(company.cash.ticks);
	}
	for (const auto& row : ws_.banks) {
		add(row.second.cash.ticks);
	}
	for (const auto& row : ws_.deposit_insurance) {
		add(row.second.fund.ticks);
	}
	for (const ConstructionProject& project : ws_.construction_projects) {
		add(project.reserved.ticks);
	}
	add(city_gov::money_ticks(ws_).ticks);
	return total;
}

// C4 (D-110): base monetária = dinheiro total − depósitos à vista (dinheiro
// bancário criado pelo crédito). Sem crédito os depósitos são 0 e `m0_total`
// é exatamente o `money_total` da C2a/C3.
void SimCore::debug_money_buckets(const char* label) const {
	if (std::getenv("OGS_BANK_TRACE") == nullptr) {
		return;
	}
	double plants = 0.0;
	for (const PowerPlant& plant : ws_.power_plants) {
		plants += port_to_double(plant.cash);
	}
	double savings = 0.0;
	double private_cash = 0.0;
	double pending = 0.0;
	double region_cash = 0.0;
	for (const City& city : ws_.cities) {
		savings += port_to_double(city.pop.savings);
		private_cash += city.private_total();
		pending += port_to_double(city.capital_income_next)
			+ port_to_double(city.rent_income_next);
		region_cash += port_to_double(city.region.cash);
	}
	double groups = 0.0;
	for (const Group& group : ws_.groups) {
		groups += port_to_double(group.cash);
	}
	double companies = 0.0;
	for (const EnergyCompany& company : ws_.energy_companies) {
		companies += port_to_double(company.cash);
	}
	double banks = 0.0;
	double bank_deposits = 0.0;
	for (const auto& row : ws_.banks) {
		banks += port_to_double(row.second.cash);
		bank_deposits += port_to_double(row.second.deposits);
	}
	double fund = 0.0;
	for (const auto& row : ws_.deposit_insurance) {
		fund += port_to_double(row.second.fund);
	}
	double projects = 0.0;
	for (const ConstructionProject& project : ws_.construction_projects) {
		projects += port_to_double(project.reserved);
	}
	std::fprintf(stdout,
		"[bucket-trace] day=%d label=%s total=%.6f transport=%.6f"
		" foreign=%.6f construction=%.6f power=%.6f plants=%.6f"
		" treasury=%.6f savings=%.6f private=%.6f pending=%.6f"
		" region=%.6f groups=%.6f companies=%.6f banks=%.6f fund=%.6f"
		" projects=%.6f citygov=%.6f deposits=%.6f bank_money=%.6f\n",
		ws_.day, label, money_total(), port_to_double(ws_.transport_cash),
		port_to_double(ws_.foreign_cash),
		port_to_double(ws_.construction_cash),
		port_to_double(ws_.power_cash), plants,
		treasury::total_balance(ws_), savings, private_cash, pending,
		region_cash, groups, companies, banks, fund, projects,
		city_gov::money_total(ws_), bank_deposits, ws_.bank_money_today);
}
double SimCore::m0_total() const {
	double deposits = 0.0;
	for (const auto& row : ws_.banks) {
		deposits += std::max(0.0, port_to_double(row.second.deposits));
	}
	return money_total() - deposits;
}

double SimCore::m0_gross() const { return m0_total(); }

double SimCore::monetary_claims() const {
	const balance::Ledger book = balance::ledger(ws_, money_total(),
		money_total_ticks());
	return book.monetary_claims;
}

double SimCore::broad_money() const {
	// broad = M1_legacy + Σ D_f = (T − Σ caixa dos bancos) + Σ D_f. O claim de
	// funding entra no lugar do caixa que saiu do setor privado: o sweep
	// conserva o agregado (R2, §2.2).
	double vault = 0.0;
	double funding = 0.0;
	for (const auto& row : ws_.banks) {
		vault += std::max(0.0, port_to_double(row.second.cash));
		funding += std::max(0.0, port_to_double(row.second.deposits_funding));
	}
	return std::max(0.0, money_total() - vault) + funding;
}

void SimCore::snapshot_state(Snapshot& out) const {
	out.cities = ws_.cities;
	out.buildings = ws_.buildings;
	out.construction_projects = ws_.construction_projects;
	out.service_businesses = ws_.service_businesses;
	out.service_aggregates = ws_.service_aggregates;
	out.next_service_business_id = ws_.next_service_business_id;
	out.service_bankruptcies = ws_.service_bankruptcies;
	out.transit = ws_.in_transit;
	out.fleets = ws_.fleets;
	out.fleet_pools = ws_.fleet_pools;
	out.fleet_freight_paid_total = ws_.fleet_freight_paid_total;
	out.groups = ws_.groups;
	out.confidence = ws_.confidence;
	out.group_flows = ws_.group_flows;
	out.currencies = ws_.currencies;
	city_gov::snapshot(ws_, out);
	// R7.3 (D-154): moradia/hipotecas voltam junto com o banco no restore.
	out.housing = ws_.housing;
	out.storage_sites = ws_.storage_sites;
	// C2b1: política monetária, dívida pública e emissão do dia.
	out.monetary = ws_.monetary;
	out.gov_bonds = ws_.gov_bonds;
	out.external_bonds = ws_.external_bonds;
	out.gov_cash_open = ws_.gov_cash_open;
	// R1b: saldo do Tesouro por nacao (arrecadacao/gasto do dia) e os
	// acumulados diagnosticos. Um tick revertido devolve os dois.
	out.nation_treasury = ws_.nation_treasury;
	out.treasury_collected_total = ws_.treasury_collected_total;
	out.treasury_spent_total = ws_.treasury_spent_total;
	out.treasury_dividend_total = ws_.treasury_dividend_total;
	// C2b2 (D-106): a intervenção cambial e a desvalorização são estado do dia.
	out.fx = ws_.fx;
	out.fx_events = ws_.fx_events;
	// C3 (D-107): o banco agregado (crédito, juro, calote) e a emissão líquida.
	out.banks = ws_.banks;
	// C6 (D-114): fundo de seguro e eventos entram no retrato (a crise move
	// caixa e destrói depósito; reverter tem de desfazer os dois).
	out.deposit_insurance = ws_.deposit_insurance;
	out.bank_crisis_events = ws_.bank_crisis_events;
	out.bank_crisis_events_total = ws_.bank_crisis_events_total;
	// C5 (D-112): preço, confiança e dividendo da bolsa são estado do dia.
	out.stock_exchanges = ws_.stock_exchanges;
	out.stock_tickers = ws_.stock_tickers;
	out.power_cities = ws_.power_cities;
	out.power_plants = ws_.power_plants;
	out.power_grids = ws_.power_grids;
	// E5 (D-117): o comércio do dia gera energia e move a conta da rede;
	// reverter o tick precisa devolver as linhas e o preço/servido do dia.
	out.interconnects = ws_.interconnects;
	out.power_interconnects_ready = ws_.power_interconnects_ready;
	out.power_cash = ws_.power_cash;
	out.power_cost_unpaid = ws_.power_cost_unpaid;
	// Usinas privadas: o caixa/receita/custo da empresa de energia e' dinheiro
	// e escrituracao do dia; o retrato tem de devolve-los junto com o parque.
	out.energy_companies = ws_.energy_companies;
	out.emission_today = ws_.emission_today;
	out.transport_cash = ws_.transport_cash;
	out.foreign_cash = ws_.foreign_cash;
	out.construction_cash = ws_.construction_cash;
	// R3e: as linhas do BoP (e `fx_private`) acompanham X/reservas no retrato.
	out.bop = ws_.bop;
	// QA t155: o dinheiro bancario do dia e o estado do canal B2B (contadores,
	// janelas, bloqueios e o teto por cais) sao estado do tick; um retrato sem
	// eles nao devolve o dia ao ponto de partida.
	out.bank_money_today = ws_.bank_money_today;
	out.ports = ws_.ports;
	out.b2b_demand_t = ws_.b2b_demand_t;
	out.b2b_posted_t = ws_.b2b_posted_t;
	out.b2b_matched_national_t = ws_.b2b_matched_national_t;
	out.b2b_matched_world_t = ws_.b2b_matched_world_t;
	out.b2b_matched_value = ws_.b2b_matched_value;
	out.b2b_matched_value_national = ws_.b2b_matched_value_national;
	out.b2b_matched_value_world = ws_.b2b_matched_value_world;
	out.b2b_matched_fob_national = ws_.b2b_matched_fob_national;
	out.b2b_matched_fob_world = ws_.b2b_matched_fob_world;
	out.b2b_matched_freight_national =
		ws_.b2b_matched_freight_national;
	out.b2b_matched_freight_world = ws_.b2b_matched_freight_world;
	out.b2b_posted_window = ws_.b2b_posted_window;
	out.b2b_matched_window = ws_.b2b_matched_window;
	out.b2b_window_cover = ws_.b2b_window_cover;
	out.b2b_window_pos = ws_.b2b_window_pos;
	out.b2b_window_filled = ws_.b2b_window_filled;
	out.agri_posted_window = ws_.agri_posted_window;
	out.agri_consumed_window = ws_.agri_consumed_window;
	out.agri_window_pos = ws_.agri_window_pos;
	out.agri_window_filled = ws_.agri_window_filled;
	out.agri_window_day = ws_.agri_window_day;
	out.b2b_blocked_port_t = ws_.b2b_blocked_port_t;
	out.b2b_blocked_cash_t = ws_.b2b_blocked_cash_t;
	out.b2b_blocked_cash_value = ws_.b2b_blocked_cash_value;
	out.b2b_blocked_fleet_t = ws_.b2b_blocked_fleet_t;
	out.b2b_import_residual_t = ws_.b2b_import_residual_t;
	out.b2b_blocked_cash_city_t = ws_.b2b_blocked_cash_city_t;
	out.b2b_blocked_cash_city_value = ws_.b2b_blocked_cash_city_value;
	out.b2b_counter_day = b2b_counter_day_;
	out.b2b_national_done = b2b_national_done_;
	out.b2b_world_done = b2b_world_done_;
	out.seasonal_credit_granted = ws_.seasonal_credit_granted;
	out.seasonal_credit_refunded = ws_.seasonal_credit_refunded;
	out.seasonal_credit_repaid = ws_.seasonal_credit_repaid;
	out.seasonal_credit_count = ws_.seasonal_credit_count;
	out.seasonal_credit_defaults = ws_.seasonal_credit_defaults;
	out.seasonal_credit_day = ws_.seasonal_credit_day;
	out.seasonal_credit_per_nation_today =
		ws_.seasonal_credit_per_nation_today;
	out.seasonal_credit_refused = ws_.seasonal_credit_refused;
	out.b2b_contract_room_day = b2b_contract_room_day_;
	out.b2b_contract_delivered_day = b2b_contract_delivered_day_;
	out.b2b_contract_paid_day = b2b_contract_paid_day_;
	out.b2b_contract_price_day = b2b_contract_price_day_;
	out.b2b_contract_cash_blocked_day = b2b_contract_cash_blocked_day_;
	out.b2b_contract_port_blocked_day = b2b_contract_port_blocked_day_;
	out.b2b_contract_fleet_blocked_day = b2b_contract_fleet_blocked_day_;
	out.plant_fuel_prepaid_day = plant_fuel_prepaid_day_;
	out.b2b_prev_matched_t = b2b_prev_matched_t_;
	out.b2b_prev_posted_t = b2b_prev_posted_t_;
	out.port_food_reserve_day = port_food_reserve_day_;
	out.port_budget_day = port_budget_day_;
	out.port_food_reserve = port_food_reserve_;
	out.port_blocked_by_nation = port_blocked_by_nation_;
	for (int index = 0; index < ws_.products; ++index) {
		out.produced[index] = ws_.produced[index];
		out.consumed_total[index] = ws_.consumed_total[index];
		out.produced_today[index] = ws_.produced_today[index];
		out.consumed_today[index] = ws_.consumed_today[index];
	}
	out.day = ws_.day;
}

// ------------------------------------------------------------------
// Ordem do dia (fases).
// ------------------------------------------------------------------

void SimCore::prologue() {
	// R1b (t172): fecha o gasto publico ja realizado ANTES do retrato do dia
	// contra o Tesouro. O orcamento regional e um limite: gastar do contador
	// (capital publico do banco no setup, comando A3 entre dias, etc.) move
	// dinheiro para o destinatario, mas a contraparte no Tesouro so existe na
	// reconciliacao. Se ela ficar para a primeira fase do dia, o tick debita o
	// Tesouro por um gasto cuja criacao de dinheiro ficou ANTES do
	// `money_before` e o invariante ve um drift do tamanho exato desse gasto
	// (~31,36 M no dia 1; ~6,25 M no dia 2 com comandos). Reconciliar aqui poe
	// os dois lados antes do retrato; a reconciliacao intradiaria (fronteiras
	// de fase) continua igual. No OFF e no-op.
	if (ws_.national_treasury && ws_.regional_budget_started) {
		treasury::reconcile(ws_);
	}
	// Retrato para reverter o tick se um invariante rígido for violado.
	// Buffer PERSISTENTE: os vetores são reutilizados entre dias (com 114 bens
	// uma cidade custa ~27 KB; realocar 834 cópias por tick custava ~5 ms).
	Snapshot& before = ws_.snapshot_buffer;
	// C2b1 (D-104): o reset do dia vem ANTES do retrato — reverter um tick que
	// violou o invariante devolve o dia sem emissão (o dia não aconteceu) e sem
	// a medição de déficit dele.
	ws_.emission_today = 0.0;
	ws_.bank_money_today = 0.0;
	for (auto& row : ws_.monetary) {
		row.second.emission_today = 0.0;
		row.second.deficit_measured = 0.0;
		row.second.unfunded = 0.0;
	}
	{
		OGS_SIM_ZONE(kPhasePrologueSnapshot);
		snapshot_state(before);
	}
	money_before_ = money_total();
	// D-140 (QA a): o MESMO instante em ticks; o invariante compara exato.
	money_before_ticks_ = money_total_ticks();
	if (std::getenv("OGS_BANK_TRACE") != nullptr) {
		std::fprintf(stdout,
			"[bank-trace] day=%d prologue money_before=%.6f ticks=%lld\n",
			ws_.day, money_before_,
			static_cast<long long>(money_before_ticks_));
	}
	// Janela do déficit: abertura do mundo (dia 1) e, depois, o fecho de cada
	// dia (`monetary::tick` refresca) — um gasto público entre dois dias conta.
	if (ws_.gov_cash_open.empty()) {
		const std::size_t gov_count = std::min(ws_.cities.size(),
			ws_.city_gov.size());
		for (std::size_t index = 0; index < ws_.cities.size(); ++index) {
			const City& city = ws_.cities[index];
			double cash = ws_.national_treasury ? 0.0
				: port_to_double(city.government_budget);
			if (index < gov_count) {
				const CityGov& gov = ws_.city_gov[index];
				// O fundo das obras ja iniciadas e dinheiro publico reservado
				// nos dois modos; o caixa corrente da prefeitura so e dinheiro
				// no modo OFF.
				if (!ws_.national_treasury) {
					cash += std::max(0.0, port_to_double(gov.cash));
				}
				for (int slot = 0; slot < gov.project_count; ++slot) {
					cash += std::max(0.0,
						port_to_double(gov.projects[slot].reserved));
				}
			}
			ws_.gov_cash_open[city.nation] += cash;
		}
		// R1b: o Tesouro Nacional e o caixa publico da nacao na janela do
		// deficit (o orcamento regional e limite, nao saldo).
		for (const auto& row : ws_.nation_treasury) {
			ws_.gov_cash_open[row.first] += port_to_double(row.second);
		}
	}

	// O "resto do prólogo" cobre esta faixa inteira; o bloco de índices abaixo é
	// uma zona ANINHADA (o tempo dele também aparece em `prologue_other`, porque
	// `rebuild_indexes()` cai no meio da faixa).
	{
	OGS_SIM_ZONE(kPhasePrologueOther);
	++ws_.day;
	ws_.last_orders.clear();
	// Obras de porto com prazo vencido entram em operação neste dia.
	tick_port_expansion();
	// §15: obras de construção (projeto físico) avançam por materiais +
	// capacidade do setor de construção; as concluídas entram em operação.
	tick_construction();

	// Encerra as construções falidas no início do tick: assim o PIB do dia já
	// não as inclui e o status fica consistente (a falência foi marcada no tick
	// anterior, no fim da fase 7).
	// D-086 (decisão do dono): o recurso NUNCA acaba — `depleted` nunca é marcado
	// em lugar nenhum do núcleo (a produção não zera e o aprofundamento não é
	// bloqueado por reserva), então não há o ramo de "mina com jazida esgotada"
	// aqui. `ws_.depleted_mines` permanece 0 e é mantido no estado/save/status
	// por contrato.
	for (auto it = ws_.buildings.begin(); it != ws_.buildings.end();) {
		// §2.2 (R6): a demolição voluntária usa o MESMO prologo da falência
		// (ordem do tick), mas NÃO é falência: não conta em `bankruptcies` nem
		// `bankrupt_by_output`. Em ambos os casos o prédio desaparece, o salário
		// atrasado é baixado dos dois lados e os trabalhadores do dia são
		// demitidos antes da remoção.
		if (!it->bankrupt && !it->demolished) {
			++it;
			continue;
		}
		const bool bankruptcy = it->bankrupt;
		if (bankruptcy) {
			++ws_.bankruptcies;
			// D-099: composição para o aceite do 365 d (runtime, não vai ao
			// save). A primária COM plano de safra é o caso que a regra de
			// liquidez poupa; o contador mostra quem ainda fecha.
			if (it->output_product >= 0
					&& it->output_product < kMaxProducts) {
				++ws_.bankrupt_by_output[it->output_product];
			}
			if (it->recipe < 0 && it->input_product < 0
					&& it->city_index >= 0
					&& it->city_index < static_cast<int>(ws_.cities.size())
					&& crop_planned_at(static_cast<std::size_t>(it->city_index),
						it->output_product)) {
				++ws_.bankrupt_planned_primary;
			}
		}
		// C1: o salário atrasado da planta é baixado dos DOIS lados quando
		// ela fecha — a obligation morre com a firma (o ativo das famílias
		// deixa de existir; é perda do credor, não dinheiro que some).
		if (it->city_index >= 0
				&& it->city_index < static_cast<int>(ws_.cities.size())
				&& it->wage_arrears.ticks > 0) {
			City& city_ref = ws_.cities[static_cast<std::size_t>(
				it->city_index)];
			city_ref.pop.arrears_receivable = std::max(Money{},
				city_ref.pop.arrears_receivable - it->wage_arrears);
		}
		// R5d: o fechamento (leilão sem comprador/falência/demolição) demite os
		// trabalhadores do dia ANTES de remover o prédio. A ordem é a mesma
		// do handler de hibernação: `workers` é o do último `labor_day`.
		if (it->city_index >= 0
				&& it->city_index < static_cast<int>(ws_.cities.size())) {
			record_plant_layoffs(ws_.cities[static_cast<std::size_t>(
				it->city_index)], *it);
		}
		it = ws_.buildings.erase(it);
	}
	// O tick apaga construções falidas: os índices por cidade são refeitos
	// antes de qualquer fase usá-los. A2: caminho barato — cidades, nações e
	// tarifas só mudam no carregamento, então só o índice de construções por
	// cidade é reconstruído aqui.
	{
		OGS_SIM_ZONE(kPhasePrologueIndexes);
		rebuild_indexes(false);
	}

	// Preço de abertura do dia por cidade/produto. O limite de variação é
	// aplicado UMA vez, no fim do tick: importação e reação de mercado não
	// podem somar dois passos de 5% e produzir um salto de 10% no mesmo dia.
	open_prices_.assign(ws_.cities.size(), {});
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		open_prices_[city_index].resize(ws_.products);
		for (int product = 0; product < ws_.products; ++product) {
			open_prices_[city_index][product] =
				ws_.cities[city_index].markets[product].price;
		}
	}
	}
}

void SimCore::phase_reset() {
	OGS_SIM_PHASE_BEGIN();
	// 2. Zera os fluxos do dia.
	// §12.6.3-C (R6): base M0 do dia para a valvula de 1%/dia do fundo de
	// capitalizacao (mesma contagem canonica do `money_total`).
	ws_.m0_last = money_total();
	// R8.2 etapa 1: zera o frete do dia dos donos/frotas (o acumulado total
	// permanece). No-op com a flag OFF (OFF bit a bit).
	if (ws_.fleet_freight) {
		for (Group& group : ws_.groups) {
			group.fleet_freight_today = Money{};
		}
		for (auto& row : ws_.fleets) {
			row.second.freight_today = Money{};
		}
		for (FleetEntity& entity : ws_.fleet_pools) {
			entity.freight_today = Money{};
		}
	}
	// §12 (R6): carimba o dia do credito de capacidade (earmark do dia) e zera
	// o contador por nacao/dia do cap anti-explosao.
	ws_.reopen_credit_roll_day();
	// §13 (R6): idem para o credito de safra (no-op com a feature nunca ligada).
	ws_.seasonal_credit_roll_day();
	if (ws_.r3.enabled) {
		ws_.r3.reset_day();
	}
	// R3e: zera o BoP do dia e guarda `foreign_cash` como ponto de partida.
	bop::reset_day(ws_);
	// R3a: contador unico de embarques do dia (nacional + comida + bens), com
	// teto `kMaxShipmentsPerDayShared`. So consumido com `national_layer` ON;
	// runtime puro, nunca vai ao save.
	ws_.shipments_today = 0;
	for (int index = 0; index < ws_.products; ++index) {
		ws_.produced_today[index] = 0.0;
		ws_.consumed_today[index] = 0.0;
	}
	for (City& city : ws_.cities) {
		// R1a (continuacao): pendulo mensal da participacao por setor. A
		// receita do dia que acabou (vendas das firmas por produto + receita
		// de servicos) entra como amostra; a fatia anda 1/30 por dia e fica em
		// [5%, 95%]. So com o caixa unico (desligada nao muda nada).
		if (city.unified_cash) {
			double firm_gross = 0.0;
			for (int product = 0; product < ws_.products; ++product) {
				firm_gross += std::max(0.0,
					port_to_double(city.revenue_by_product[product]));
			}
			const double service_gross = std::max(0.0, city.service_revenue);
			const double gross = firm_gross + service_gross;
			if (gross > 1e-9) {
				const double current = city.measured_firm_revenue_share();
				const double sample = firm_gross / gross;
				city.firm_revenue_share = std::clamp(
					current + (sample - current)
						/ City::kRevenueSharePendulumDays,
					City::kExternalShareFloor,
					1.0 - City::kExternalShareFloor);
			}
		}
		// Sub-teto diario dos pagamentos externos: recomeca zerado todo dia.
		city.firm_external_paid_today = 0.0;
		city.service_external_paid_today = 0.0;
		// R1a (t163): o livro de medicao tambem e do dia.
		city.r1_reset_day();
		city.pop.wage_income = 0.0;
		city.pop.capital_income = 0.0;
		city.pop.transfers = 0.0;
		city.pop.taxes = Money{};
		city.pop.service_spend = Money{};
		city.pop.disposable = Money{};
		city.pop.external_income = Money{};
		city.pop.rent_income = Money{};
		for (int s = 0; s < kIncomeStrata; ++s) {
			// B2: fluxos do dia por quintil (poupança/patrimônio persistem).
			city.pop.stratum_wage[s] = Money{};
			city.pop.stratum_capital[s] = 0.0;
			city.pop.stratum_rent[s] = 0.0;
			city.pop.stratum_transfer[s] = 0.0;
			city.pop.stratum_net_income[s] = 0.0;
			city.pop.stratum_service_spend[s] = 0.0;
			city.pop.stratum_rent_paid[s] = 0.0;
			city.pop.stratum_rent_bill[s] = 0.0;
			city.pop.stratum_mortgage_paid[s] = 0.0;
			city.pop.stratum_mortgage_bill[s] = 0.0;
			city.pop.stratum_food_spend[s] = 0.0;
			city.pop.stratum_need[s] = 0.0;
			city.pop.stratum_consumed[s] = 0.0;
			// B2 (correção): `stratum_level` NÃO é fluxo do dia — é o teto de
			// consumo que a fase de consumo recalcula e que o save persiste
			// (`strata_level`). Zerá-lo aqui deixava `refresh_income_classes`
			// publicando 100% basic enquanto o dia não chegava ao consumo
			// (serviços liam a classe zerada). Mantém o valor do dia anterior.
		}
		city.pop.food_spend = Money{};
		city.pop.consumed = 0.0;
		city.pop.need = 0.0;
		city.pop.satisfaction = 0.0;
		city.pop.needs_spend = Money{};
		city.pop.durable_spend = 0.0;
		city.pop.needs_satisfaction = 0.0;
		city.pop.needs_level = 0;
		// F3: níveis e duráveis (redimensiona só quando o mundo mudou).
		init_pop_needs(city.pop);
		for (int need_level = 0; need_level < kMaxNeedsLevels; ++need_level) {
			city.pop.level_want[need_level] = 0.0;
			city.pop.level_consumed[need_level] = 0.0;
			city.pop.level_satisfaction[need_level] = 0.0;
		}
		city.government_goods_spend = 0.0;
		city.tariff_revenue = Money{};
		city.service_wage_bill = 0.0;
		// QA t16: a folha roda antes da contabilidade do dia; guarda a receita
		// realizada ONTEM para o assert salario <= receita + caixa. Runtime
		// puro (nao entra no save nem decide nada).
		city.service_revenue_prev = city.service_revenue;
		city.service_revenue = 0.0;
		city.service_profit = 0.0;
		city.opex_revenue = 0.0;
		city.freight_revenue = Money{};
		city.construction_revenue = city.construction_revenue_pending;
		city.construction_revenue_pending = 0.0;
		city.gdp = 0.0;
		// F8: fluxos do dia dos serviços (preço/base persistidos).
		city.service_export_revenue = 0.0;
		city.service_government_revenue = 0.0;
		city.service_input_cost = 0.0;
		city.service_business_profit = 0.0;
		for (int sector = 0; sector < kMaxServiceSectors; ++sector) {
			ServiceMarket& service = city.service_markets[sector];
			service.demand = 0.0;
			service.supply = 0.0;
			service.unmet = 0.0;
			service.revenue = Money{};
			service.input_cost = 0.0;
			service.service_cost = 0.0;
			service.jobs = 0.0;
			service.businesses = 0.0;
			service.exports = 0.0;
			service.export_revenue = 0.0;
			service.coverage = 0.0;
			for (int level = 0; level < kMaxNeedsLevels; ++level) {
				service.pop_demand[level] = 0.0;
			}
		}
		for (int product = 0; product < ws_.products; ++product) {
			city.markets[product].demand = 0.0;
			city.markets[product].supply = 0.0;
			city.markets[product].desired = 0.0;
			city.markets[product].latent = 0.0;
			city.markets[product].effective = 0.0;
			city.markets[product].sold_prev = city.markets[product].sold;
			city.markets[product].sold = 0.0;
			// R8.7 iteracao 2 (rework.vehicle_pop_demand): rotaciona a parcela
			// de varejo das pops junto de `sold_prev`. So ON; OFF nao toca.
			if (ws_.vehicle_pop_demand) {
				city.markets[product].sold_pop_prev =
					city.markets[product].sold_pop;
				city.markets[product].sold_pop = 0.0;
			}
			city.markets[product].shortage = 0.0;
			city.markets[product].surplus = 0.0;
			city.revenue_by_product[product] = Money{};
			city.imported[product] = 0.0;
			city.exported[product] = 0.0;
			city.import_value[product] = Money{};
			city.export_value[product] = Money{};
			// R4a0/D13: o frete do dia acompanha o valor importado.
			city.import_freight[product] = Money{};
		}
		if (city.pop.desired_by_category.size() != ws_.food_products.size()) {
			city.pop.desired_by_category.assign(ws_.food_products.size(), 0.0);
			city.pop.consumed_by_category.assign(ws_.food_products.size(), 0.0);
		}
		for (int product = 0; product < static_cast<int>(ws_.food_products.size()); ++product) {
			city.pop.desired_by_category[product] = 0.0;
			city.pop.consumed_by_category[product] = 0.0;
			city.agri_in_kind[product] = 0.0;
		}
	}
	for (Building& building : ws_.buildings) {
		building.workers = 0.0;
		building.utilization = 0.0;
		building.revenue = Money{};
		building.input_value = Money{};
		building.costs = Money{};
		building.profit = Money{};
		building.paid_wages = Money{};
		building.paid_opex = Money{};
		building.royalty_paid = Money{};
		// §2.1 (R6): diagnostics diarios da manutencao. Zerar aqui garante que
		// OFF nunca publica soma de dias; a fase de manutencao reescreve com a
		// flag. `maintenance_unpaid_days`/`maintenance_delinquent` persistem
		// (sao a memoria da cobranca mensal).
		building.maintenance_cost_today = 0.0;
		building.maintenance_paid_today = 0.0;
		building.maintenance_factor = 1.0;
	}

	OGS_SIM_PHASE_LAP(kPhaseReset);
}

void SimCore::phase_accounting() {
	OGS_SIM_PHASE_BEGIN();
	// R6 t5 (diagnostico, so com OGS_BANK_TRACE): credito de dividendo
	// (capital_income_next) x debito efetivamente pago pelas firmas/servicos.
	double debug_dist_gap = 0.0;
	// Caca de conservacao (diagnostico, so leitura): mede o audit total antes/
	// depois de CADA cidade nesta fase (env `OGS_ACCOUNTING_TRACE`). Se o
	// delta por cidade for zero, o residuo da fronteira nao vem da fase.
	const bool accounting_trace =
		std::getenv("OGS_ACCOUNTING_TRACE") != nullptr;
	// 7. Receita por construção, lucro, distribuição de capital e PIB.
	for (std::size_t city_index = 0; city_index < ws_.cities.size(); ++city_index) {
		City& city = ws_.cities[city_index];
		const double city_audit_before =
			accounting_trace ? audit_money_total() : 0.0;
		const std::int64_t city_counter_before = accounting_trace
			? city.government_budget.ticks
				+ (city_index < ws_.city_gov.size()
					? ws_.city_gov[city_index].cash.ticks : 0)
			: 0;
		// D-139 (leva 4): marcos EXATOS (int64) da fase por cidade. So'
		// leitura; localiza o sub-bloco que nao fecha a troca de dinheiro.
		const std::int64_t city_audit_ticks_before = accounting_trace
			? audit_money_ticks(false).ticks : 0;
		const auto acct_mark = [&](const char* mark) {
			if (!accounting_trace) {
				return;
			}
			const std::int64_t now = audit_money_ticks(false).ticks;
			std::fprintf(stdout,
				"[acct-mark] day=%d city=%s mark=%s delta_ticks=%lld\n",
				ws_.day, city.id.c_str(), mark,
				static_cast<long long>(now - city_audit_ticks_before));
		};
		const std::vector<int>& local_buildings =
			ws_.buildings_by_city[city_index];
		std::array<double, kMaxProducts> capacity_by_output{};
		// D-086: a fatia de receita segue a capacidade EFETIVA do dia — mina com
		// estágio esgotado produz 5% e não pode levar 100% da receita da cidade
		// (isso maquiava o lucro da mina parada e afundava a mina ativa).
		auto effective_capacity = [&city](const Building& building) {
			return building.capacity * building.output_scale
				* mine_stage_factor(city, building);
		};
		// D-124 (F0): a co-produção também OFERTA o produto extra, então a
		// receita do lote tem de ser rateada entre o produtor principal e o
		// co-produtor. A capacidade é declarada em toneladas do produto
		// PRINCIPAL; a capacidade equivalente da saída extra é a mesma fração
		// do lote (`byproduct_qty / yield`). Antes, diesel/querosene vendidos
		// ficavam sem dono e a refinaria aparecia com prejuízo de −39,39/t
		// (diagnóstico t141): ela fechava mesmo com os três graus vendáveis.
		// B3: a receita da cidade por produto (Money) e' rateada entre as
		// plantas desse produto por MAIOR-RESTO — a soma das fatias E' a
		// receita do produto, sem sobra de arredondamento. O peso continua a
		// capacidade efetiva do dia (D-086) e a co-producao equivalente
		// (D-124: a saida extra do mesmo lote pertence a quem produziu o lote).
		std::array<std::vector<std::pair<int, double>>, kMaxProducts>
			revenue_weights;
		for (const int bi : local_buildings) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			const double effective = effective_capacity(building);
			capacity_by_output[building.output_product] += effective;
			if (effective > 0.0) {
				revenue_weights[static_cast<std::size_t>(
					building.output_product)].push_back({bi, effective});
			}
			if (building.recipe < 0
					|| building.recipe >= static_cast<int>(ws_.recipes.size())) {
				continue;
			}
			const Recipe& recipe =
				ws_.recipes[static_cast<std::size_t>(building.recipe)];
			if (recipe.yield <= 0.0) {
				continue;
			}
			for (int slot = 0; slot < recipe.byproduct_count; ++slot) {
				const int product = recipe.byproducts[slot];
				if (product < 0 || product >= ws_.products
						|| product == building.output_product) {
					continue;
				}
				const double extra = effective
					* recipe.byproduct_qty[slot] / recipe.yield;
				if (extra > 0.0) {
					revenue_weights[static_cast<std::size_t>(product)]
						.push_back({bi, extra});
				}
			}
		}
		for (std::size_t product = 0;
				product < revenue_weights.size(); ++product) {
			const std::vector<std::pair<int, double>>& weights =
				revenue_weights[product];
			if (weights.empty()) {
				continue;
			}
			std::vector<double> share_weights;
			share_weights.reserve(weights.size());
			for (const std::pair<int, double>& weight : weights) {
				share_weights.push_back(weight.second);
			}
			const std::vector<Money> parts = split_largest_remainder(
				city.revenue_by_product[product], share_weights);
			for (std::size_t slot = 0; slot < weights.size(); ++slot) {
				ws_.buildings[static_cast<std::size_t>(weights[slot].first)]
					.revenue += parts[slot];
			}
		}
		for (const int bi : local_buildings) {
			Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			// O custo do dia e' a soma das folhas monetarias ja' pagas + o
			// accrual de manutencao (nao monetario; quantizado na porta).
			building.costs = building.paid_wages + building.paid_opex
				+ building.input_value
				+ port_to_money(std::max(0.0,
					building.maintenance_cost_today));
			building.profit = building.revenue - building.costs;
		}
		acct_mark("book");
		// Planta estratégica (bootstrap industrial §12.3): enquanto a demanda
		// final não existe (F3), o governo cobre o prejuízo da planta de
		// referência em vez de deixá-la fechar. Transferência explícita
		// governo -> firma: conserva o dinheiro e não maquia o resultado do
		// setor (a perda continua visível em `profit` antes do subsídio).
		// R1c: com `firms_own_cash` ligada esse socorro automático morre - a
		// planta opera do caixa próprio (a perda fica com a firma).
		if (!ws_.firms_own_cash) {
			for (const int bi : local_buildings) {
				Building& building =
					ws_.buildings[static_cast<std::size_t>(bi)];
				if (!building.strategic || building.profit.ticks >= 0) {
					continue;
				}
				// B3: a planta recebe exatamente o que o contador cobre (o
				// MESMO Money); o resto do prejuizo fica com a firma.
				const Money subsidy = treasury::take_budget_money(city,
					-building.profit);
				if (subsidy.ticks > 0) {
					city.firm_receive(port_to_double(subsidy));
					building.profit += subsidy;
				}
			}
		}

		// B5: royalty de concessão — fração da RECEITA da mina/fazenda concedida
		// paga ao Estado (governo nacional). Reduz o lucro do grupo
		// concessionário: o caixa da firma paga o royalty ao governo (dinheiro
		// conservado). Cap no lucro (não se paga royalty de prejuízo).
		for (const int bi : local_buildings) {
			Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.royalty <= 0.0 || building.owner == "state") {
				continue;
			}
			// O royalty é limitado TAMBÉM pelo caixa da firma (a fonte de onde
			// o lucro do concessionário sai): sem o teto, o clamp de
			// `max(0, ...)` criava dinheiro quando a firma tinha menos caixa
			// que o royalty (o governo recebia o cheio, a firma pagava menos).
			// B3: quantiza UMA vez, limitado ao caixa disponivel; o mesmo
			// Money reduz o lucro e credita o orcamento municipal.
			const double want = std::min(
				port_to_double(building.revenue) * building.royalty,
				std::max(0.0, port_to_double(building.profit)));
			if (want <= 0.0) {
				continue;
			}
			const Money royalty_ticks = port_to_money_bounded(want,
				city.firm_external_room_request(want));
			if (royalty_ticks.ticks <= 0) {
				continue;
			}
			const double royalty_paid = city.firm_external_pay(
				port_to_double(royalty_ticks), City::kR1Taxes);
			// D-139 (R1b): o EFETIVO debitado pode nao ser multiplo de tick
			// (fracao do sub-saldo). O contador recebe o `floor` e a fracao
			// volta ao MESMO setor, para o `reconcile` ler uma grade exata.
			const Money moved = port_to_money_floor(royalty_paid);
			const double leftover = royalty_paid - port_to_double(moved);
			if (leftover > 0.0) {
				city.firm_receive(leftover);
			}
			if (moved.ticks <= 0) {
				continue;
			}
			building.profit -= moved;
			building.royalty_paid = moved;
			city.government_budget += moved;
		}
		acct_mark("royalty");

		// A receita de serviços inclui consumo das famílias, opex empresarial,
		// frete e construção: são serviços domésticos, não importações. F8 soma
		// a exportação de serviços (paga pelo setor externo) e a compra do
		// governo (transferência do orçamento); os insumos comprados pelos
		// negócios reduzem o lucro do setor (o dinheiro foi para as firmas).
		city.service_revenue = port_to_double(city.pop.service_spend)
			+ city.opex_revenue
			+ port_to_double(city.freight_revenue)
			+ city.construction_revenue
			+ city.service_export_revenue + city.service_government_revenue;
		city.service_profit = city.service_revenue - city.service_wage_bill
			- city.service_input_cost;

		double private_profit = 0.0;
		double state_profit = 0.0;
		double value_added = 0.0;
		// F9: lucro e faturamento por grupo presente na cidade. O JV divide a
		// linha do ativo entre o grupo estrangeiro e o parceiro nacional.
		std::vector<std::array<double, 3>> group_rows;  // índice, lucro, receita
		auto add_group_row = [&group_rows](int group_index, double profit,
				double revenue) {
			for (std::array<double, 3>& row : group_rows) {
				if (static_cast<int>(row[0]) == group_index) {
					row[1] += profit;
					row[2] += revenue;
					return;
				}
			}
			group_rows.push_back({static_cast<double>(group_index), profit, revenue});
		};
		for (const int bi : local_buildings) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			if (building.owner == "state") {
				state_profit += port_to_double(building.profit);
			} else {
				std::string group_id;
				std::string origin;
				const int owner_code = owner_kind(building.owner, &group_id,
					&origin);
				const int group_slot = owner_code == 1 || owner_code == 2
					? group_index(group_id) : -1;
				if (group_slot >= 0) {
					const double local_share = std::clamp(building.local_share, 0.0, 1.0);
					const int partner_index = building.partner_group.empty()
						? -1 : group_index(building.partner_group);
					if (local_share > 0.0 && partner_index >= 0) {
						add_group_row(group_slot,
							port_to_double(building.profit) * (1.0 - local_share),
							port_to_double(building.revenue) * (1.0 - local_share));
						add_group_row(partner_index,
							port_to_double(building.profit) * local_share,
							port_to_double(building.revenue) * local_share);
					} else {
						add_group_row(group_slot, port_to_double(building.profit),
											port_to_double(building.revenue));
					}
				} else {
					// Dono de grupo desconhecido (save antigo/editado): cai no
					// privado agregado, sem criar dinheiro.
					private_profit += port_to_double(building.profit);
				}
			}
			value_added += port_to_double(building.revenue)
											- port_to_double(building.input_value);
		}

		// Dividendos só depois de reconstituir o capital de giro. Lucros de
		// estatais vão para o orçamento público; privados, para as famílias.
		const double firm_target =
			city.simulation_population * kFirmCashPerCapita;
		double firm_surplus = std::max(0.0, city.firm_liquidity() - firm_target);
		// F9: o lucro dos ativos de grupo sai da firma para o grupo (imposto
		// corporativo fica no anfitrião; o resto vira caixa do grupo e, no
		// fechamento do dia, dividendo ao estrato dono). A retenção é o que
		// financia o investimento seguinte; nada é criado ou destruído.
		for (const std::array<double, 3>& row : group_rows) {
			route_group_profit(static_cast<int>(row[0]), city.nation,
				row[1], row[2], city, firm_surplus);
		}
		firm_surplus = std::max(0.0, city.firm_liquidity() - firm_target);
		acct_mark("groups");
		double industry_depreciation = 0.0;
		if (ws_.investment_endogenous
				&& ws_.investment_endogenous_industry) {
			const double gross_positive = std::max(0.0, private_profit)
				+ std::max(0.0, state_profit);
			industry_depreciation = std::min(
				std::max(0.0, city.industry_depreciation_due),
				gross_positive);
			city.industry_depreciation_due = std::max(0.0,
				city.industry_depreciation_due - industry_depreciation);
		}
		const double positive_total = std::max(0.0, private_profit)
			+ std::max(0.0, state_profit) - industry_depreciation;
		const double distributable = std::min(
			positive_total * kCapitalDistribution, firm_surplus);
		// FB b2: a depreciacao industrial nao monetaria pode consumir o lucro
		// estatal inteiro e ainda encostar no privado, deixando
		// `positive_total < private_profit`. A fatia tem de ficar em [0,1];
		// sem o teto, `state_distribution` virava NEGATIVA e o credito de
		// `capital_income_next` excedia o debito da firma (dinheiro criado;
		// drift 5.053,83 no dia 90 do gate ON).
		const double private_share = positive_total > 0.0
			? std::clamp(std::max(0.0, private_profit) / positive_total,
				0.0, 1.0) : 0.0;
		const double modeled_distribution = distributable * private_share;
		const double state_distribution = distributable - modeled_distribution;
		const double service_target =
			(city.service_wage_bill + city.service_input_cost)
			* kServiceCashBufferDays;
		// R1a: o debito das firmas acontece ANTES de ler a liquidez dos servicos;
		// com caixa unico os dois dividem o pool e o pagamento conjunto nao pode
		// exceder o que existe. Desligado, a ordem nao muda numero nenhum.
		// B1 (vazamento residual): o debito e' quantizado UMA vez (limitado a
		// liquidez) e o credito usa o MESMO `Money` — antes o credito era o
		// pedido em `double` e o debito o efetivo (ou vice-versa), deixando a
		// fracao de tick na fronteira firma -> familia/governo.
		const double firm_dist_request =
			modeled_distribution + state_distribution;
		const Money firm_dist_want = port_to_money_bounded(firm_dist_request,
			city.firm_liquidity());
		const double firm_dist_paid = city.firm_pay(
			port_to_double(firm_dist_want), City::kR1Dividends);
		const double service_surplus = std::max(0.0,
			city.service_liquidity() - service_target);
		// F8: o lucro do setor é renda da POP dona (plano §13). O caixa guarda
		// só o capital de giro (dias de folha + insumos); o resto do lucro é
		// distribuído no dia seguinte. O alvo antigo por habitante (0,05/pessoa)
		// quase nunca era alcançado e retinha o lucro para sempre: a cidade
		// pagava serviços sem receber o lucro de volta e esgotava a poupança
		// que compra comida (SDN-KHA, SOL-HAR em 365 d, F8).
		// FB b1 (rework.investment_endogenous): retencao de 50% do lucro de
		// servico (D-FB-03) e a depreciacao como custo nao monetario. O que
		// fica retido permanece no service_cash e e' o orcamento dos projetos
		// do mes; nada e' criado/destruido. OFF mantem a expressao de sempre,
		// termo a termo.
		double service_distribution = 0.0;
		if (ws_.investment_endogenous) {
			const double profit_after_depreciation = std::max(0.0,
				city.service_profit - city.service_depreciation_month);
			city.service_profit_month += profit_after_depreciation;
			service_distribution = std::min(
				profit_after_depreciation * kCapitalDistribution
					* (1.0 - kServiceInvestmentRetention),
				service_surplus);
			city.service_depreciation_month = 0.0;
		} else {
			service_distribution = std::min(
				std::max(0.0, city.service_profit * kCapitalDistribution),
				service_surplus);
		}
		// B1 (vazamento residual): o pagamento de servico tambem e' quantizado
		// uma vez, limitado a liquidez do setor, e o credito usa o mesmo
		// `Money`.
		const Money service_dist_want = port_to_money_bounded(
			service_distribution, city.service_liquidity());
		const double service_dist_paid = city.service_pay(
			port_to_double(service_dist_want), City::kR1Dividends);
		// B1 (vazamento residual): o credito usa o EFETIVO debitado das
		// firmas/servicos, rateado por maior-resto entre a fatia privada das
		// familias e o repasse ao governo. Antes o pedido integral era
		// creditado mesmo quando a liquidez pagava menos (dinheiro criado).
		// `firm_pay`/`service_pay` sacam do claim quando o caixa nao cobre e a
		// perna do saque e' quantizada: o EFETIVO pode nao ser multiplo de tick.
		// Quantiza UMA vez (floor: a fracao fica com o pagador, doc 3.3) e
		// devolve a fracao ao MESMO setor que pagou.
		const Money firm_dist_money = Money::from_units_floor(firm_dist_paid);
		city.firm_receive(firm_dist_paid - port_to_double(firm_dist_money));
		const Money service_dist_money =
			Money::from_units_floor(service_dist_paid);
		city.service_receive(service_dist_paid
			- port_to_double(service_dist_money));
		const std::vector<Money> firm_parts = split_largest_remainder(
			firm_dist_money, std::vector<double>{modeled_distribution,
				state_distribution});
		city.government_budget += firm_parts[1];
		debug_dist_gap += (modeled_distribution + state_distribution
			+ service_distribution)
			- (firm_dist_paid + service_dist_paid);
		// §19 W3: a renda de capital do dia SOMA ao crédito pendente em vez de
		// substituí-lo — o aluguel pago às famílias donas (fase 5b) já está
		// aqui. Sem o "+", o aluguel à família era anulado na contabilidade
		// (dinheiro não conservado). B1: o credito e' o `Money` efetivamente
		// debitado (mesmos ticks), sem segunda quantizacao.
		city.capital_income_next += firm_parts[0] + service_dist_money;
		city.gdp = value_added + city.service_revenue;
		acct_mark("dist");

		// Comportamento das empresas: prejuízo persistente reduz a produção;
		// demanda acima da capacidade com lucro permite expansão.
		for (const int bi : local_buildings) {
			Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			// Carência de falência (planta nova, §15): a planta construída não é
			// avaliada por prejuízo durante os primeiros kRampDays de
			// operação — o capital da obra é investimento, não prejuízo
			// operacional; a planta precisa de tempo para formar carteira antes
			// de ser avaliada. O output_scale segue o valor de entrada (100%
			// para primária, 25% para fábrica) e as regras de corte abaixo.
			if (building.ramp_days > 0) {
				--building.ramp_days;
				building.loss_days = 0;
				continue;
			}
			// Planta secundária ociosa não é insolvente: sem operação no dia,
			// não acumula dias de prejuízo (o custo de stand-by já é pequeno).
			// D-086: mina com o estágio esgotado é o mesmo caso — o poço parado
			// aguarda aprofundamento; ele não "faliu" e não pode desaparecer.
			const bool secondary =
				building.recipe >= 0 || building.input_product >= 0;
			const bool mine_idle = !secondary && is_mine_building(city, building)
				&& mine_stage_factor(city, building) <= kMineStageFloor + 1e-12;
			const bool operating = mine_idle ? false
				: secondary ? building.utilization > 1e-9 : true;
			// D-099 (liquidez × solvência): fazenda PRIMÁRIA cujo par
			// (cidade, produto) tem plano de safra não está insolvente
			// enquanto a colheita não vendida está no estoque da cidade. O
			// teste antigo olhava só caixa/receita: a soja de AUS-DAR não tem
			// comprador local (`sold` = 0), então a folha da janela de colheita
			// não tinha receita e a fazenda fechava mesmo com o celeiro cheio.
			// O estoque do produto, na FATIA da firma (a mesma regra de
			// rateio da receita: capacidade efetiva ÷ capacidade do produto),
			// vale a preço de mercado da cidade e é ativo — não é isenção: se
			// o estoque não cobre o prejuízo do dia, `loss_days` volta a
			// acumular e a firma fecha. A lavoura em pé (safra ainda não
			// entregue do plano) entra como o mesmo ativo: é a carência até a
			// próxima colheita que a decisão pede — o custo de plantio é
			// capital de giro da safra, não prejuízo. Nada de dinheiro é criado
			// (estoque e lavoura são avaliados, não vendidos) e a folha
			// continua limitada ao caixa da cidade (pay_scale em `labor_day`),
			// então a folha devida é REDUZIDA quando falta liquidez; a dívida
			// com os trabalhadores e a venda com desconto ficam para a
			// contabilidade da C1/C3.
			bool covered_by_stock = false;
			if (!secondary && operating && building.output_product >= 0
					&& building.output_product < ws_.products
					&& crop_planned_at(city_index, building.output_product)) {
				const double product_capacity =
					capacity_by_output[building.output_product];
				const double effective = effective_capacity(building);
				const double share = product_capacity > 0.0
					? effective / product_capacity : 0.0;
				const Market& market =
					city.markets[building.output_product];
				const double price = std::max(0.0, market.price);
				// Estoque do produto na cidade (colheita já entregue e não
				// vendida) + safra ainda no campo/por entregar do plano. Os
				// dois são avaliados a preço de mercado e rateados pela
				// capacidade, como a receita.
				const double collateral = (std::max(0.0, market.stock)
					+ crop_standing_value(city.id,
						building.output_product, price))
					* price * share;
				covered_by_stock = collateral > 0.0
					&& collateral >= -port_to_double(building.profit);
			}
			// R5a: a fazenda sazonal na própria entressafra (fora da janela de
			// colheita do plano, com safra prometida) não acumula o relógio de
			// execução da D-126 — a carência cobre o ciclo até a próxima
			// colheita. A dormência continua (sem equipe, custo ocioso
			// contabilizado); só o relógio pausa. Com `people.cohorts` OFF a
			// consulta devolve `false` e o caminho é o de sempre.
			const bool seasonal_grace = seasonal_offseason_grace(building);
			if (building.profit.ticks < 0 && operating && !covered_by_stock
					&& !seasonal_grace) {
				++building.loss_days;
			} else {
				building.loss_days = 0;
			}
			// Falência: prejuízo persistente além do corte fecha a firma. A
			// regra é explícita — a construção some (capacidade e empregos), em
			// vez de ficar produzindo no piso no vermelho para sempre. Planta
			// estratégica é mantida pelo governo (ver subsídio acima).
			// D-126: com a sobrevivência em crise ligada, a falência passa pela
			// reação (hibernação e leilão) na fase `phase_crisis`; o prédio só
			// some se o leilão não tiver comprador.
			if (!ws_.crisis.enabled
					&& building.loss_days >= kLossDaysBeforeClose
					&& !building.strategic) {
				building.bankrupt = true;
			}
			if (building.loss_days >= kLossDaysBeforeCut) {
				building.output_scale = std::max(kMinOutputScale,
					building.output_scale * kLossCut);
			} else if (building.profit.ticks > 0) {
				// Recuperação gradual após um período de prejuízo.
				building.output_scale = std::min(1.0, building.output_scale * 1.02);
			}
		}

		// F7: salários por nível reagem ao fechamento do dia — aperto do
		// mercado (vagas × trabalhadores), margem das firmas e âncora de renda
		// do país, com rigidez. O prêmio por educação emerge da escassez.
		double building_revenue = 0.0;
		double building_profit = 0.0;
		for (const int bi : local_buildings) {
			const Building& building =
				ws_.buildings[static_cast<std::size_t>(bi)];
			building_revenue += port_to_double(building.revenue);
			building_profit += port_to_double(building.profit);
		}
		const double firm_margin = building_revenue > 1e-9
			? std::clamp(building_profit / building_revenue, -0.25, 0.25) : 0.0;
		update_wages(city, firm_margin);

		// O salário de serviços se ajusta ao mercado de trabalho residual e o
		// emprego segue a receita do setor ao novo salário. Se a receita não
		// sustenta nem o salário de subsistência, sobra desemprego de verdade —
		// não um piso artificial de 5% de vagas.
		double cheapest_food = 0.0;
		for (int slot = 0; slot < static_cast<int>(ws_.food_products.size()); ++slot) {
			const int product = food_product(slot);
			const double factor = food_calories(product);
			if (factor <= 0.0) {
				continue;
			}
			const double per_calorie = city.markets[product].price / factor;
			if (per_calorie > 0.0
					&& (cheapest_food <= 0.0 || per_calorie < cheapest_food)) {
				cheapest_food = per_calorie;
			}
		}
		const double subsistence_wage = kNeedPerCapita * cheapest_food;
		double modeled_jobs_total = 0.0;
		for (const int bi : local_buildings) {
			modeled_jobs_total += ws_.buildings[static_cast<std::size_t>(bi)].jobs;
		}
		const double residual_labor = std::max(0.0,
			city.pop.labor_force - modeled_jobs_total);
		const double service_supply = residual_labor
			* (1.0 - ws_.natural_unemployment);
		// F7: quem define o salário do setor de serviços é o MERCADO DE TRABALHO
		// (labor_day grava aqui a média ponderada por nível/mistura). A
		// antiga regra de "receita ÷ força residual" brigava com ela e travava o
		// mundo em ~15% de desemprego. A receita continua limitando as VAGAS: se
		// ela não paga nem o salário de subsistência, sobra desemprego de
		// verdade — não um piso artificial de vagas.
		// F7 calibração: o setor de serviços é o empregador RESIDUAL do modelo
		// (serviços urbanos absorvem quem não está nas construções). Quem limita
		// a FOLHA é o caixa do setor (liquidez, em labor_day), não o número
		// de vagas: cortar vagas pela receita transformava um salário-alvo alto
		// em desemprego em massa (1ª medição da calibração: EUA 41,8%, DEU
		// 48,8%), porque a receita de serviços é uma fração da renda das
		// famílias e não acompanha a parcela do trabalho no valor adicionado.
		(void)subsistence_wage;
		// R6b fix 4 (D2): com `services_demand` ON o publicado e' a folha
		// unica (`formal + legado + informal`) e NAO volta ao alvo residual — o ajuste de
		// 10%/dia aqui depois do `labor_day` violava o contrato D2 e sujava
		// status/UI (o `labor_day` seguinte recalculava a alocacao, entao a
		// simulacao ficava igual). Sem a flag, o ajuste residual de sempre.
		city.service_jobs = services_demand::accounting_jobs(
			ws_.services_demand, city.service_jobs,
			city.service_jobs_formal, city.service_jobs_legacy,
			service_supply, kServiceAdjust, city.service_jobs_informal);

		// FB b2 (industria): a observacao da margem por planta roda no fim do
		// livro do dia; o fechamento (depreciacao/saida/orcamento/projetos)
		// usa a cadencia mensal A6. OFF (mestra ou sub-chave) nao executa.
		if (ws_.investment_endogenous
				&& ws_.investment_endogenous_industry) {
			industry_investment_observe(city);
			const int month_period = std::max(1,
				ws_.cadence.monthly_period);
			if (cadence_due(ws_.day, city_index, month_period)) {
				industry_investment_monthly(city);
			}
		}
		if (accounting_trace) {
			acct_mark("industry");
			const double city_delta =
				(audit_money_total() - city_audit_before) * 10000.0;
			const std::int64_t city_counter_after =
				city.government_budget.ticks
				+ (city_index < ws_.city_gov.size()
					? ws_.city_gov[city_index].cash.ticks : 0);
			const std::int64_t counter_delta =
				city_counter_after - city_counter_before;
			std::fprintf(stdout,
				"[accounting-trace] day=%d city=%s delta_ticks=%.4f"
				" counter_ticks=%lld resid_ticks=%.4f\n",
				ws_.day, city.id.c_str(), city_delta,
				static_cast<long long>(counter_delta),
				city_delta + static_cast<double>(counter_delta));
		}
	}

	if (std::getenv("OGS_BANK_TRACE") != nullptr) {
		std::fprintf(stdout,
			"[bank-trace] day=%d dist_gap=%.9f\n",
			ws_.day, debug_dist_gap);
	}
	OGS_SIM_PHASE_LAP(kPhaseAccounting);
}

void SimCore::phase_invariants() {
	OGS_SIM_PHASE_BEGIN();
	// 10. Invariantes: se o tick corrompeu o estado (dinheiro não conservado,
	// caixa/estoque negativo ou preço inválido — NaN/inf/≤0; sem banda), registra
	// e reverte.
	ws_.invariant_violations = check_invariants(money_before(),
		money_before_ticks_);
	if (!ws_.invariant_violations.empty()) {
		restore_state(ws_.snapshot_buffer);
		if (std::getenv("OGS_BANK_TRACE") != nullptr) {
			std::fprintf(stdout,
				"[bank-trace] day=%d reverted money_after_restore=%.6f"
				" money_before=%.6f\n",
				ws_.day, money_total(), money_before_);
		}
	} else {
		// D-126: dia válido - acumula a criação/destruição bancária registrada
		// (crédito de giro da crise + fase C3/C4). Um tick revertido não conta.
		ws_.bank_money_delta_total += ws_.bank_money_today;
		// C2a (D-103): com o dia válido, a série mensal do CPI recebe a amostra
		// (a cada 30 dias por nação). Só medição — nenhum preço/caixa muda, e
		// um tick revertido não amostra (o dia não aconteceu).
		std::vector<double> base_list(
			static_cast<std::size_t>(ws_.products), 0.0);
		for (int product = 0; product < ws_.products; ++product) {
			base_list[static_cast<std::size_t>(product)] = base_price(product);
		}
		central_bank::observe_cpi(ws_, base_list);
	}
	OGS_SIM_PHASE_LAP(kPhaseInvariants);
}

void SimCore::restore_state(const Snapshot& in) {
	ws_.cities = in.cities;
	ws_.buildings = in.buildings;
	ws_.construction_projects = in.construction_projects;
	ws_.service_businesses = in.service_businesses;
	ws_.service_aggregates = in.service_aggregates;
	ws_.next_service_business_id = in.next_service_business_id;
	ws_.service_bankruptcies = in.service_bankruptcies;
	ws_.in_transit = in.transit;
	ws_.fleets = in.fleets;
	ws_.fleet_pools = in.fleet_pools;
	ws_.fleet_freight_paid_total = in.fleet_freight_paid_total;
	ws_.groups = in.groups;
	ws_.confidence = in.confidence;
	ws_.group_flows = in.group_flows;
	// F5: o drift cambial roda antes do invariante; desfazer um tick
	// corrompido também desfaz a taxa do dia.
	ws_.currencies = in.currencies;
	city_gov::restore(ws_, in);
	// R7.3 (D-154): moradia/hipotecas voltam junto com o banco no restore.
	ws_.housing = in.housing;
	ws_.storage_sites = in.storage_sites;
	// C2b1: desfazer o tick desfaz a taxa, o M0 emitido e a dívida pública.
	ws_.monetary = in.monetary;
	ws_.gov_bonds = in.gov_bonds;
	ws_.external_bonds = in.external_bonds;
	ws_.gov_cash_open = in.gov_cash_open;
	ws_.nation_treasury = in.nation_treasury;
	ws_.treasury_collected_total = in.treasury_collected_total;
	ws_.treasury_spent_total = in.treasury_spent_total;
	ws_.treasury_dividend_total = in.treasury_dividend_total;
	ws_.fx = in.fx;
	ws_.fx_events = in.fx_events;
	ws_.banks = in.banks;
	// C6 (D-114): fundo de seguro, eventos e a resolução andam juntos.
	ws_.deposit_insurance = in.deposit_insurance;
	ws_.bank_crisis_events = in.bank_crisis_events;
	ws_.bank_crisis_events_total = in.bank_crisis_events_total;
	// C5 (D-112): desfazer o tick desfaz preço, confiança e dividendo pago.
	ws_.stock_exchanges = in.stock_exchanges;
	ws_.stock_tickers = in.stock_tickers;
	// PARTE E (D-116): parque, rede, racionamento e caixa do setor.
	ws_.power_cities = in.power_cities;
	ws_.power_plants = in.power_plants;
	ws_.power_grids = in.power_grids;
	ws_.interconnects = in.interconnects;
	ws_.power_interconnects_ready = in.power_interconnects_ready;
	ws_.power_cash = in.power_cash;
	ws_.power_cost_unpaid = in.power_cost_unpaid;
	ws_.energy_companies = in.energy_companies;
	ws_.emission_today = in.emission_today;
	rebuild_currency_indexes();
	ws_.transport_cash = in.transport_cash;
	ws_.foreign_cash = in.foreign_cash;
	ws_.construction_cash = in.construction_cash;
	ws_.bop = in.bop;
	// QA t155: devolve o dinheiro bancario do dia e o estado do canal B2B ao
	// retrato do prologo (retry do mesmo dia parte do MESMO ponto).
	ws_.bank_money_today = in.bank_money_today;
	ws_.ports = in.ports;
	ws_.b2b_demand_t = in.b2b_demand_t;
	ws_.b2b_posted_t = in.b2b_posted_t;
	ws_.b2b_matched_national_t = in.b2b_matched_national_t;
	ws_.b2b_matched_world_t = in.b2b_matched_world_t;
	ws_.b2b_matched_value = in.b2b_matched_value;
	ws_.b2b_matched_value_national = in.b2b_matched_value_national;
	ws_.b2b_matched_value_world = in.b2b_matched_value_world;
	ws_.b2b_matched_fob_national = in.b2b_matched_fob_national;
	ws_.b2b_matched_fob_world = in.b2b_matched_fob_world;
	ws_.b2b_matched_freight_national =
		in.b2b_matched_freight_national;
	ws_.b2b_matched_freight_world = in.b2b_matched_freight_world;
	ws_.b2b_posted_window = in.b2b_posted_window;
	ws_.b2b_matched_window = in.b2b_matched_window;
	ws_.b2b_window_cover = in.b2b_window_cover;
	ws_.b2b_window_pos = in.b2b_window_pos;
	ws_.b2b_window_filled = in.b2b_window_filled;
	ws_.agri_posted_window = in.agri_posted_window;
	ws_.agri_consumed_window = in.agri_consumed_window;
	ws_.agri_window_pos = in.agri_window_pos;
	ws_.agri_window_filled = in.agri_window_filled;
	ws_.agri_window_day = in.agri_window_day;
	ws_.b2b_blocked_port_t = in.b2b_blocked_port_t;
	ws_.b2b_blocked_cash_t = in.b2b_blocked_cash_t;
	ws_.b2b_blocked_cash_value = in.b2b_blocked_cash_value;
	ws_.b2b_blocked_fleet_t = in.b2b_blocked_fleet_t;
	ws_.b2b_import_residual_t = in.b2b_import_residual_t;
	ws_.b2b_blocked_cash_city_t = in.b2b_blocked_cash_city_t;
	ws_.b2b_blocked_cash_city_value = in.b2b_blocked_cash_city_value;
	b2b_counter_day_ = in.b2b_counter_day;
	b2b_national_done_ = in.b2b_national_done;
	b2b_world_done_ = in.b2b_world_done;
	ws_.seasonal_credit_granted = in.seasonal_credit_granted;
	ws_.seasonal_credit_refunded = in.seasonal_credit_refunded;
	ws_.seasonal_credit_repaid = in.seasonal_credit_repaid;
	ws_.seasonal_credit_count = in.seasonal_credit_count;
	ws_.seasonal_credit_defaults = in.seasonal_credit_defaults;
	ws_.seasonal_credit_day = in.seasonal_credit_day;
	ws_.seasonal_credit_per_nation_today =
		in.seasonal_credit_per_nation_today;
	ws_.seasonal_credit_refused = in.seasonal_credit_refused;
	b2b_contract_room_day_ = in.b2b_contract_room_day;
	b2b_contract_delivered_day_ = in.b2b_contract_delivered_day;
	b2b_contract_paid_day_ = in.b2b_contract_paid_day;
	b2b_contract_price_day_ = in.b2b_contract_price_day;
	b2b_contract_cash_blocked_day_ = in.b2b_contract_cash_blocked_day;
	b2b_contract_port_blocked_day_ = in.b2b_contract_port_blocked_day;
	b2b_contract_fleet_blocked_day_ = in.b2b_contract_fleet_blocked_day;
	plant_fuel_prepaid_day_ = in.plant_fuel_prepaid_day;
	b2b_prev_matched_t_ = in.b2b_prev_matched_t;
	b2b_prev_posted_t_ = in.b2b_prev_posted_t;
	port_food_reserve_day_ = in.port_food_reserve_day;
	port_budget_day_ = in.port_budget_day;
	port_food_reserve_ = in.port_food_reserve;
	port_blocked_by_nation_ = in.port_blocked_by_nation;
	for (int index = 0; index < ws_.products; ++index) {
		ws_.produced[index] = in.produced[index];
		ws_.consumed_total[index] = in.consumed_total[index];
		ws_.produced_today[index] = in.produced_today[index];
		ws_.consumed_today[index] = in.consumed_today[index];
	}
	ws_.day = in.day;
	rebuild_indexes();
	rebuild_service_indexes();
	// F9: o índice de grupos acompanha o vetor restaurado.
	ws_.group_lookup.clear();
	for (std::size_t index = 0; index < ws_.groups.size(); ++index) {
		ws_.group_lookup[ws_.groups[index].id] = static_cast<int>(index);
	}
	b2b_actors_day_ = -1;
}

std::vector<std::string> SimCore::check_invariants(double money_before,
		std::int64_t money_before_ticks) const {
	std::vector<std::string> violations;

	// 1. Conservação de dinheiro em TICKS (D-140/QA a): toda transação move
	// dinheiro entre caixas (firma, serviço, governo, poupança, transporte,
	// exterior, construção). O resto do mundo (foreign_cash) pode ficar
	// negativo por design.
	//
	// C2b1 (D-104): a conservação é "dinheiro total = anterior + emissão
	// líquida REGISTRADA + dinheiro bancário do dia". A conta é feita na
	// verdade do ledger (ticks inteiros) e com TOLERÂNCIA ZERO: a criação
	// legítima é o valor registrado convertido UMA vez para ticks; qualquer
	// outro tick (inclusive emissão sem registro) reprova.
	const double money_after = money_total();
	const double emission = ws_.emission_today;
	const double bank_money = ws_.bank_money_today;
	if (!std::isfinite(money_after) || !std::isfinite(emission)
			|| !std::isfinite(bank_money)
			|| !std::isfinite(money_before)) {
		violations.push_back("dinheiro não finito: dia="
			+ std::to_string(ws_.day) + " antes="
			+ std::to_string(money_before) + " depois="
			+ std::to_string(money_after) + " emissão="
			+ std::to_string(emission) + " bancário="
			+ std::to_string(bank_money));
		return violations;
	}
	const std::int64_t money_after_ticks = money_total_ticks();
	const std::int64_t created_ticks =
		Money::from_units_double(emission).ticks
		+ Money::from_units_double(bank_money).ticks;
	std::int64_t expected_ticks = 0;
	if (__builtin_add_overflow(money_before_ticks, created_ticks,
			&expected_ticks)) {
		violations.push_back("dinheiro: contagem em ticks estourou: dia="
			+ std::to_string(ws_.day));
		return violations;
	}
	if (money_after_ticks != expected_ticks) {
		violations.push_back("dinheiro não conservado (ticks): dia="
			+ std::to_string(ws_.day) + " antes="
			+ std::to_string(money_before_ticks) + " depois="
			+ std::to_string(money_after_ticks) + " criado="
			+ std::to_string(created_ticks) + " delta_ticks="
			+ std::to_string(money_after_ticks - expected_ticks));
	}

	// 2. C1 — IDENTIDADE FINANCEIRA DO MUNDO (novo invariante diário): todo
	// ativo financeiro é passivo de alguém. A soma das posições financeiras
	// (famílias + firmas + governo + exterior) menos o passivo da autoridade
	// monetária (a moeda em circulação, placeholder até a C2) tem de ser 0.
	// `cash_residual` é a checagem CRUZADA: o balanço enumera os caixas por
	// conta própria e tem de reproduzir o `money_total` canônico — se um caixa
	// ficar de fora de um dos dois lados, este teste acusa.
	{
		const balance::Ledger book = balance::ledger(ws_, money_after,
			money_after_ticks);
		const double book_tolerance = std::max(1e-3,
			std::abs(money_after) * 1e-12);
		const double financial_sum = book.financial_sum();
		if (!std::isfinite(financial_sum)
				|| std::abs(financial_sum) > book_tolerance) {
			violations.push_back("posições financeiras não fecham: dia="
				+ std::to_string(ws_.day) + " soma="
				+ std::to_string(financial_sum)
				+ " (famílias=" + std::to_string(book.families)
				+ " firmas=" + std::to_string(book.firms)
				+ " governo=" + std::to_string(book.government)
				+ " exterior=" + std::to_string(book.external)
				+ " base monetária=" + std::to_string(book.monetary_base)
				+ ")");
		}
		// D-140 (QA a): a checagem cruzada é EXATA em ticks — o balanço
		// enumera os caixas por conta própria e o inteiro tem de bater com o
		// `money_total` canônico. Tolerância zero: um tick fora reprova.
		const std::int64_t cash_residual_ticks = book.cash_residual_ticks();
		if (cash_residual_ticks != 0) {
			violations.push_back("enumeração de caixa diverge do money_total (ticks): dia="
				+ std::to_string(ws_.day) + " balanço_ticks="
				+ std::to_string(book.cash_ticks) + " money_ticks="
				+ std::to_string(book.money_ticks) + " residual_ticks="
				+ std::to_string(cash_residual_ticks));
		}
		if (!std::isfinite(book.receivables) || book.receivables < -1e-6
				|| !std::isfinite(book.payables) || book.payables < -1e-6) {
			violations.push_back("salário atrasado negativo: dia="
				+ std::to_string(ws_.day) + " a receber="
				+ std::to_string(book.receivables) + " a pagar="
				+ std::to_string(book.payables));
		}
		// C3 (D-107) - CRÉDITO DE EMPRESA: a dívida do grupo é o empréstimo do
		// banco agregado, e o juro vencido é o mesmo dos dois lados. Posição
		// negativa de qualquer um dos dois é erro de conta, não perda (a perda
		// é o patrimônio do banco, que pode ficar negativo).
		// R7.3: o perfil hipotecario soma na identidade de claims (bank.loans/
		// arrears == grupo + cidade + contratos hipotecarios).
		const double loans_gap = book.bank_loans - book.group_debt
			- book.household_debt;
		const double arrears_gap = book.bank_arrears - book.group_arrears
			- book.household_arrears;
		// R2b1 (diagnostico, so leitura): com o gap de juros, mostra a entidade
		// cujo arrears nao bate com o claim (banco, grupo ou cidade).
		if (std::getenv("OGS_R2B1_ARREARS_TRACE") != nullptr
				&& (std::abs(loans_gap) > book_tolerance
					|| std::abs(arrears_gap) > book_tolerance)) {
			for (const auto& row : ws_.banks) {
				double claims_debt = 0.0;
				double claims_arrears = 0.0;
				for (const Group& group : ws_.groups) {
					for (const BankLoan& claim : group.debt_claims) {
						if (claim.bank_id == row.first) {
							claims_debt += port_to_double(claim.principal);
							claims_arrears += claim.arrears;
						}
					}
				}
				for (const City& city : ws_.cities) {
					for (const BankLoan& claim : city.firm_debt_claims) {
						if (claim.bank_id == row.first) {
							claims_debt += port_to_double(claim.principal);
							claims_arrears += claim.arrears;
						}
					}
				}
				if (std::abs(port_to_double(row.second.loans) - claims_debt)
						> 1e-6
						|| std::abs(row.second.arrears - claims_arrears)
							> 1e-6) {
					std::fprintf(stderr,
						"[arrears-trace] bank=%s loans=%.6f claims_debt=%.6f"
						" arrears=%.6f claims_arrears=%.6f\n",
						row.first.c_str(), port_to_double(row.second.loans),
						claims_debt, row.second.arrears, claims_arrears);
					// Diagnostico do R6: nomeia o TOMADOR do claim quando o
					// principal do banco nao bate com a soma dos claims.
					if (std::abs(port_to_double(row.second.loans) - claims_debt)
							> 1e-6) {
						for (const Group& group : ws_.groups) {
							for (const BankLoan& claim : group.debt_claims) {
								if (claim.bank_id != row.first
										|| port_to_double(claim.principal)
											+ claim.arrears <= 1e-9) {
									continue;
								}
								std::fprintf(stderr,
									"[arrears-trace] bank=%s borrower=group:%s"
									" claim=%.9f claim_arrears=%.9f"
									" debt=%.9f credit_arrears=%.9f\n",
									row.first.c_str(), group.id.c_str(),
									port_to_double(claim.principal),
									claim.arrears,
									port_to_double(group.debt),
									group.credit_arrears);
							}
						}
						for (const City& city : ws_.cities) {
							for (const BankLoan& claim : city.firm_debt_claims) {
								if (claim.bank_id != row.first
										|| port_to_double(claim.principal)
											+ claim.arrears <= 1e-9) {
									continue;
								}
								std::fprintf(stderr,
									"[arrears-trace] bank=%s borrower=city:%s"
									" claim=%.9f claim_arrears=%.9f"
									" firm_debt=%.9f firm_arrears=%.9f\n",
									row.first.c_str(), city.id.c_str(),
									port_to_double(claim.principal),
									claim.arrears,
									port_to_double(city.firm_debt),
									city.firm_credit_arrears);
							}
						}
					}
				}
			}
			for (const Group& group : ws_.groups) {
				double sum = 0.0;
				double sum_principal = 0.0;
				for (const BankLoan& claim : group.debt_claims) {
					sum += claim.arrears;
					sum_principal += port_to_double(claim.principal);
				}
				if (std::abs(group.credit_arrears - sum) > 1e-6
						|| std::abs(port_to_double(group.debt)
							- sum_principal) > 1e-6) {
					std::fprintf(stderr,
						"[arrears-trace] group=%s aggregate=%.6f claims=%.6f"
						" debt=%.6f claims_debt=%.6f\n",
						group.id.c_str(), group.credit_arrears, sum,
						port_to_double(group.debt), sum_principal);
				}
			}
			for (const City& city : ws_.cities) {
				double sum = 0.0;
				// B5e: o lado local do credito tambem e' `Money`; o agregado
				// `firm_debt` e' comparado com Sigma claim.principal por
				// IGUALDADE EXATA de ticks (mesmo invariante do banco).
				Money sum_principal{};
				for (const BankLoan& claim : city.firm_debt_claims) {
					sum += claim.arrears;
					sum_principal += claim.principal;
				}
				if (std::abs(city.firm_credit_arrears - sum) > 1e-6
						|| city.firm_debt != sum_principal) {
					std::fprintf(stderr,
						"[arrears-trace] city=%s aggregate=%.6f claims=%.6f"
						" firm_debt=%.6f claims_debt=%.6f"
						" delta_ticks=%lld\n",
						city.id.c_str(), city.firm_credit_arrears, sum,
						port_to_double(city.firm_debt),
						port_to_double(sum_principal),
						static_cast<long long>(
							city.firm_debt.ticks - sum_principal.ticks));
				}
			}
		}
		if (!std::isfinite(loans_gap)
				|| std::abs(loans_gap) > book_tolerance
				|| !std::isfinite(arrears_gap)
				|| std::abs(arrears_gap) > book_tolerance) {
			violations.push_back("credito nao fecha dos dois lados: dia="
				+ std::to_string(ws_.day) + " banco="
				+ std::to_string(book.bank_loans) + " grupos="
				+ std::to_string(book.group_debt) + " gap="
				+ std::to_string(loans_gap) + " juros gap="
				+ std::to_string(arrears_gap));
		}
		if (book.bank_loans < -1e-6 || book.bank_arrears < -1e-6
				|| book.bank_borrowing < -1e-6 || book.bank_cash < -1e-6
				|| book.group_debt < -1e-6
				|| book.group_arrears < -1e-6
				|| book.household_debt < -1e-6
				|| book.household_arrears < -1e-6
				|| book.bank_deposits < -1e-6
				|| book.bank_deposits_funding < -1e-6
				|| book.deposit_claims < -1e-6) {
			violations.push_back("posicao de credito negativa: dia="
				+ std::to_string(ws_.day) + " banco="
				+ std::to_string(book.bank_loans) + " reservas="
				+ std::to_string(book.bank_borrowing) + " divida="
				+ std::to_string(book.group_debt) + " depositos="
				+ std::to_string(book.bank_deposits) + " funding="
				+ std::to_string(book.bank_deposits_funding));
		}
		// R2a: `Σ claims == Σ D_f` ao centavo (só quando há funding; OFF não
		// escreve nenhuma chave e a identidade é 0 = 0).
		if (book.bank_deposits_funding > 1e-9
				|| book.deposit_claims > 1e-9) {
			const double claim_gap = book.deposit_claims
				- book.bank_deposits_funding;
			if (!std::isfinite(claim_gap)
					|| std::abs(claim_gap) > book_tolerance) {
				violations.push_back("claim de funding nao fecha: dia="
					+ std::to_string(ws_.day) + " claims="
					+ std::to_string(book.deposit_claims) + " D_f="
					+ std::to_string(book.bank_deposits_funding) + " gap="
					+ std::to_string(claim_gap));
			}
		}
		// C5 (D-112) - BOLSA: a carteira dos detentores tem de fechar com as
		// ações emitidas (senão haveria ação criada do nada) e o preço é um
		// ativo — finito e não negativo. Valorização não entra na conservação
		// de dinheiro: só o dividendo move caixa.
		const double stock_gap = book.stock_assets - book.stock_claims;
		if (!std::isfinite(stock_gap)
				|| std::abs(stock_gap) > book_tolerance) {
			violations.push_back("bolsa: acoes nao fecham dos dois lados: dia="
				+ std::to_string(ws_.day) + " carteiras="
				+ std::to_string(book.stock_assets) + " emissores="
				+ std::to_string(book.stock_claims) + " gap="
				+ std::to_string(stock_gap));
		}
		for (const auto& row : ws_.stock_tickers) {
			const StockTicker& ticker = row.second;
			const double claims = ticker.holdings.total() - ticker.shares;
			const double tolerance = std::max(1e-6,
				std::abs(ticker.shares) * 1e-9);
			if (!std::isfinite(ticker.price) || ticker.price < 0.0
					|| !std::isfinite(claims)
					|| std::abs(claims) > tolerance) {
				violations.push_back("bolsa: papel inconsistente: dia="
					+ std::to_string(ws_.day) + " grupo="
					+ ticker.group_id + " preco="
					+ std::to_string(ticker.price) + " carteira="
					+ std::to_string(ticker.holdings.total()) + " acoes="
					+ std::to_string(ticker.shares));
			}
		}
		for (const auto& row : ws_.banks) {
			const Bank& bank = row.second;
			const double deposits = port_to_double(bank.deposits);
			const double funding = port_to_double(bank.deposits_funding);
			const double capital = port_to_double(bank.capital);
			const double cash = port_to_double(bank.cash);
			if (!std::isfinite(deposits) || deposits < -1e-6
					|| !std::isfinite(funding) || funding < -1e-6
					|| !std::isfinite(capital) || capital < -1e-6
					|| !std::isfinite(cash) || cash < -1e-6) {
				violations.push_back("banco com posicao negativa: dia="
					+ std::to_string(ws_.day) + " " + bank.id + " depositos="
					+ std::to_string(deposits) + " funding="
					+ std::to_string(funding) + " capital="
					+ std::to_string(capital) + " caixa="
					+ std::to_string(cash));
			}
		}
	}

	// 2b. C2a (D-103) — BANCO CENTRAL POR MOEDA: o caixa do dia tem de ser
	// integralmente atribuível às moedas do mundo (ou declarado como não
	// atribuível). C4 (D-110): a atribuição é de CAIXA; o M0 por moeda é
	// `caixa − depósitos` e o M1 é `caixa − reservas`.
	{
		const central_bank::MoneyAllocation money =
			central_bank::allocate_money(ws_, money_after);
		const double bc_tolerance = std::max(1e-3,
			std::abs(money_after) * 1e-12);
		const double residual = money.residual();
		if (!std::isfinite(residual) || std::abs(residual) > bc_tolerance) {
			violations.push_back("moeda não atribuível às moedas do mundo: dia="
				+ std::to_string(ws_.day) + " atribuído="
				+ std::to_string(money.allocated_total()) + " money_total="
				+ std::to_string(money.total) + " residual="
				+ std::to_string(residual));
		}
		for (std::size_t index = 0; index < money.by_currency.size();
				++index) {
			const double m0 = money.by_currency[index];
			if (!std::isfinite(m0) || m0 < -1e-6) {
				violations.push_back("M0 inválido em "
					+ ws_.currencies[index].code + ": "
					+ std::to_string(m0));
			}
		}
	}

	for (const City& city : ws_.cities) {
		auto check_nonneg = [&violations, &city](const char* label, double value) {
			if (!std::isfinite(value) || value < -1e-6) {
				violations.push_back(std::string("caixa negativo (") + label + ") em "
					+ city.id + ": " + std::to_string(value));
			}
		};
		// D-139 (leva 1): caixa `Money` e' exato em ticks - negativo e' o
		// proprio sinal do tick (nao ha' fracao de ulp a tolerar).
		auto check_nonneg_money = [&violations, &city](const char* label,
				Money value) {
			if (value.ticks < 0) {
				violations.push_back(std::string("caixa negativo (") + label
					+ ") em " + city.id + ": "
					+ std::to_string(port_to_double(value)));
			}
		};
		if (city.unified_cash) {
			// R1a: com o pool unico, o dinheiro real e `private_cash` e o
			// direito de gastar de cada setor e o sub-saldo. Os dois sub-saldos
			// nunca ficam negativos e a soma TEM de fechar o total (invariante
			// dura dos sub-saldos virtuais). Em ticks a soma e' exata.
			check_nonneg_money("private", city.private_cash);
			check_nonneg_money("firm_sub", city.firm_sub);
			check_nonneg_money("service_sub", city.service_sub);
			const Money sub_sum = city.firm_sub + city.service_sub;
			if (sub_sum != city.private_cash) {
				violations.push_back("sub-saldos nao somam o pool em "
					+ city.id + ": firm_sub=" + std::to_string(city.firm_sub.ticks)
					+ " service_sub="
					+ std::to_string(city.service_sub.ticks)
					+ " private_cash="
					+ std::to_string(city.private_cash.ticks)
					+ " (ticks)");
			}
		} else {
			check_nonneg_money("firm", city.firm_cash);
			check_nonneg_money("service", city.service_cash);
		}
		check_nonneg_money("government", city.government_budget);
		check_nonneg("savings", port_to_double(city.pop.savings));
		// B2: a soma dos quintis é o escalar da cidade; negativo em um estrato
		// é corrupção de estado, não "dívida" (a dívida é campo próprio, zero
		// até a Parte C).
		for (int s = 0; s < kIncomeStrata; ++s) {
			check_nonneg("stratum_savings",
				port_to_double(city.pop.stratum_savings[s]));
		}

		// Preço na âncora: o câmbio não move mais o preço interno (só a
		// competitividade das ofertas float e a exibição local). D-091: SEM
		// banda econômica fixa — o preço varia livremente. O único invariante
		// numérico é ser finito e > 0 (NaN/inf/negativo = corrupção, revertida).
		for (int product = 0; product < ws_.products; ++product) {
			const Market& market = city.markets[product];
			if (!std::isfinite(market.price) || market.price <= 0.0) {
				violations.push_back("preço inválido (NaN/inf/≤0) em " + city.id + " "
					+ product_name(product) + ": " + std::to_string(market.price)
					+ " (base âncora " + std::to_string(base_price(product))
					+ ", moeda " + currency_code(city.nation) + " taxa "
					+ std::to_string(fx_rate(city.nation)) + ")");
			}
			if (!std::isfinite(market.stock) || market.stock < -1e-6) {
				violations.push_back("estoque negativo em " + city.id + " "
					+ product_name(product) + ": " + std::to_string(market.stock));
			}
		}
	}

	// BORDA: os dois vasos do mundo sao `Money`; o guardiao de sinal e' por
	// ticks (negativo = erro de conta, nunca "dívida").
	auto check_global_money = [&violations](const char* label, Money value) {
		if (value.ticks < 0) {
			violations.push_back(std::string("caixa global negativo (") + label
				+ "): " + std::to_string(port_to_double(value)) + " un"
				+ " (" + std::to_string(value.ticks) + " ticks)");
		}
	};
	check_global_money("transport", ws_.transport_cash);
	check_global_money("construction", ws_.construction_cash);
	// F9: caixa de grupo é dinheiro do mundo; não pode ser negativo nem NaN.
	for (const Group& group : ws_.groups) {
		if (group.cash.ticks < 0) {
			violations.push_back("caixa de grupo inválido (" + group.id + "): "
				+ std::to_string(port_to_double(group.cash)) + " un ("
				+ std::to_string(group.cash.ticks) + " ticks)");
		}
		if (group.distributable.ticks < 0) {
			violations.push_back("distribuível de grupo inválido ("
				+ group.id + "): "
				+ std::to_string(group.distributable.ticks) + " ticks");
		}
	}

	// R6d (rework.underemployment): o subemprego e' estado de PESSOAS. NaN,
	// negativo, matriz acima do emprego ou identidade por nivel fora da
	// tolerancia e' violacao; o tick reverte (D-R6d-8). So' com a flag ON e a
	// matriz pronta; OFF nao paga este custo.
	if (ws_.underemployment) {
		for (const City& city : ws_.cities) {
			const Pop& pop = city.pop;
			if (!pop.underemployment_ready) {
				continue;
			}
			const double employed = underemployment::safe_nonneg(pop.employed);
			const double tolerance = std::max(1e-6,
				std::abs(employed) * 1e-12);
			if (!std::isfinite(pop.underemployed)
					|| pop.underemployed < -tolerance
					|| pop.underemployed > employed + tolerance) {
				violations.push_back("subemprego invalido em " + city.id
					+ ": total=" + std::to_string(pop.underemployed)
					+ " emprego=" + std::to_string(employed));
			}
			for (int origin = 0; origin < kEducationLevels; ++origin) {
				for (int slot = 0; slot < kEducationLevels; ++slot) {
					const double value =
						pop.underemployed_matrix[origin][slot];
					if (!std::isfinite(value) || value < -tolerance) {
						violations.push_back("matriz de subemprego invalida em "
							+ city.id + " [" + std::to_string(origin) + "]["
							+ std::to_string(slot) + "]="
							+ std::to_string(value));
					}
				}
			}
			const double people = std::max(1.0, pop.population);
			const double identity_tolerance = std::max(1e-6,
				people * 1e-9);
			if (!std::isfinite(pop.underemployment_identity_residual)
					|| std::abs(pop.underemployment_identity_residual)
						> identity_tolerance) {
				violations.push_back(
					"identidade de pessoas do subemprego nao fecha em "
					+ city.id + ": residual="
					+ std::to_string(
						pop.underemployment_identity_residual));
			}
		}
	}

	return violations;
}

// ---------------------------------------------------------------------------
// B3 — REGIÃO (estados inteiros): semeadura do bloco do interior.
// ---------------------------------------------------------------------------
void SimCore::seed_region_demography(City& city) {
	Region& region = city.region;
	if (!region.ready || region.demography_ready) {
		return;
	}
	const auto found = ws_.age_structures.find(city.nation);
	if (found == ws_.age_structures.end() || !found->second.valid) {
		return;
	}
	const AgeStructure& structure = found->second;
	const double population = std::max(0.0, region.region_pop);
	double total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		region.age_band[band] = population * structure.band[band];
		total += region.age_band[band];
	}
	region.age_band[2] = std::max(0.0,
		region.age_band[2] + (population - total));
	region.demography_ready = true;
}

void SimCore::apply_region_demography(City& city, bool project_from_cells,
		bool seed_if_missing) {
	Region& region = city.region;
	seed_region_demography(city);
	if (!region.demography_ready) {
		return;
	}
	// R5a: as células do interior são a verdade da idade quando prontas.
	// `project_from_cells=false` (load): as 5 faixas vêm exatas do save e o
	// `region_pop` gravado (soma das faixas na ordem da memória) é mantido.
	if (seed_if_missing) {
		seed_region_cohorts(city);
		seed_region_education(region, city.nation);
	}
	if (region.cohorts_ready && project_from_cells) {
		cohorts::project_age_bands(region.cohorts, region.age_band);
		region.region_pop = cohorts::people_total(region.cohorts);
	}
	double total = 0.0;
	for (int band = 0; band < kAgeBands; ++band) {
		region.age_band[band] = std::max(0.0, region.age_band[band]);
		total += region.age_band[band];
	}
	if (project_from_cells) {
		region.region_pop = total;
	}
	reconcile_city_population(city);
}

void SimCore::seed_region_strata(City& city, const double* shares) {
	Region& region = city.region;
	if (!region.ready) {
		return;
	}
	double income_share[kIncomeStrata];
	if (shares != nullptr) {
		double sum = 0.0;
		for (int s = 0; s < kIncomeStrata; ++s) {
			income_share[s] = std::max(0.0, shares[s]);
			sum += income_share[s];
		}
		if (sum <= 1e-9) {
			for (int s = 0; s < kIncomeStrata; ++s) {
				income_share[s] = 1.0 / double(kIncomeStrata);
			}
		} else {
			for (int s = 0; s < kIncomeStrata; ++s) {
				income_share[s] /= sum;
			}
		}
	} else {
		for (int s = 0; s < kIncomeStrata; ++s) {
			income_share[s] = 1.0 / double(kIncomeStrata);
		}
	}
	for (int s = 0; s < kIncomeStrata; ++s) {
		region.strata_income_share[s] = income_share[s];
		region.stratum_people[s] = std::max(0.0, region.region_pop)
			/ double(kIncomeStrata);
		region.stratum_net_income[s] = 0.0;
		region.stratum_food_spend[s] = 0.0;
		region.stratum_need[s] = 0.0;
		region.stratum_consumed[s] = 0.0;
	}
	// Poupança inicial (bootstrap): o interior começa com caixa para comprar
	// comida antes do primeiro salário semanal (cadência A6), repartida pela
	// renda — mesma convenção da poupança urbana.
	{
		const Money bootstrap = port_to_money(std::max(0.0, region.region_pop)
			* kRegionSavingsPerCapita);
		const std::vector<Money> parts = split_largest_remainder(bootstrap,
			std::vector<double>(income_share, income_share + kIncomeStrata));
		for (int s = 0; s < kIncomeStrata; ++s) {
			region.stratum_savings[s] = parts[static_cast<std::size_t>(s)];
		}
	}
	// O caixa do interior É a soma dos quintis (round-trip exato).
	region.cash = region_savings_sum(region);
	region.strata_ready = true;
	// B7: semeia a informalidade (urbano + interior) e a referência de saúde.
	seed_informality(city);
	// R5a: coortes do interior (população e margens prontas).
	seed_region_cohorts(city);
	if (region.cohorts_ready) {
		cohorts::project_age_bands(region.cohorts, region.age_band);
		region.region_pop = cohorts::people_total(region.cohorts);
		sync_region_cohorts(region);
	}
}

void SimCore::recompute_region_mix(City& city) {
	Region& region = city.region;
	const double urban = region.urban_share >= 0.0
		? std::clamp(region.urban_share, 0.0, 1.0)
		: kRegionUrbanShareNeutral;
	const double agri = kRegionAgriAtRural
		+ (kRegionAgriAtUrban - kRegionAgriAtRural) * urban;
	const double industry = kRegionIndustryAtRural
		+ (kRegionIndustryAtUrban - kRegionIndustryAtRural) * urban;
	region.employment_mix[0] = agri;
	region.employment_mix[1] = industry;
	region.employment_mix[2] = std::max(0.0, 1.0 - agri - industry);
}

void SimCore::seed_region(City& city) {
	Region& region = city.region;
	if (!region.ready) {
		return;
	}
	recompute_region_mix(city);
	apply_region_demography(city);
	// Quintis do interior: usa os alvos do país quando a POP urbana já foi
	// semeada com eles (set_city_strata), senão 20% iguais (ausência explícita).
	if (city.pop.strata_ready) {
		seed_region_strata(city, city.pop.strata_income_share);
	} else {
		seed_region_strata(city, nullptr);
	}
}

void SimCore::reconcile_city_population(City& city) {
	// A população URBANA (unidade de simulação) acompanha a POP (soma das
	// coortes, já atualizada pela demografia B1); o total exibido é urbano +
	// interior (invariante B3). Sem esta passada o total não cresce com a B1.
	const double simulation = std::max(0.0, city.pop.population);
	const double region_pop = city.region.ready
		? std::max(0.0, city.region.region_pop) : 0.0;
	const double total = simulation + region_pop;
	// R5a: com as células prontas, uma diferença de 1 ulp entre a soma e o
	// valor cacheado não é uma mudança de população — reescrever quebraria o
	// round-trip do v46 (o save é a verdade). Com a flag OFF, o caminho é o de
	// sempre, byte a byte.
	if (city.pop.cohorts_ready) {
		const bool same_simulation = std::fabs(simulation
			- city.simulation_population)
			<= 1e-12 * std::max(1.0,
				std::fabs(city.simulation_population));
		const bool same_total = std::fabs(total - city.population)
			<= 1e-12 * std::max(1.0, std::fabs(city.population));
		if (same_simulation && same_total) {
			return;
		}
	}
	city.simulation_population = simulation;
	city.population = total;
}

} // namespace ogs
