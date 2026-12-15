// C6 (D-114) — crise bancaria, corrida e resolucao.
// Contrato em bank_crisis.h e docs/economy/C6_bank_crisis.md. Todo parametro
// vem de data/definitions/economy/bank_crisis.json (default de jogo) e as
// taxas vem da politica monetaria da moeda (C2b1). Nada aqui inventa numero.

#include "../../bank_crisis.h"

#include "../../bank.h"
#include "../../bop.h"
#include "../../central_bank.h"
#include "../../city_gov.h"
#include "../../deposit.h"
#include "../../monetary.h"
#include "../../stock.h"
#include "../../treasury.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace ogs {
namespace bank_crisis {

namespace {

constexpr double kEps = 1e-9;

double pick(double value, double fallback) {
	return value > 0.0 ? value : fallback;
}

double clamp01(double value) {
	if (!std::isfinite(value)) {
		return 0.0;
	}
	return std::clamp(value, 0.0, 1.0);
}

// R2b1 (fix A1): o gate de servicing/C6 e' POR TOMADOR (ver `bank::phase` e
// `apply_loss`), nao global. Um mundo misto (save legado + emprestimo novo)
// nao pode congelar a divida que ainda nao tem claim nem deixar a antiga fora
// da C6. Por isso nao existe mais `has_debt_claims(ws)`.

// Codigo da moeda da nacao (vazio = sem moeda no estado: ausencia declarada).
std::string currency_of(const WorldState& ws, const std::string& nation) {
	return bank::currency_of_nation(ws, nation);
}

bool nation_in(const Currency& currency, const std::string& nation) {
	return std::find(currency.nations.begin(), currency.nations.end(), nation)
		!= currency.nations.end();
}

MonetaryState* monetary_of(WorldState& ws, const std::string& currency) {
	const auto found = ws.monetary.find(currency);
	return found == ws.monetary.end() ? nullptr : &found->second;
}

const StockExchange* exchange_of(const WorldState& ws,
		const std::string& nation) {
	const auto found = ws.stock_exchanges.find(nation);
	return found == ws.stock_exchanges.end() ? nullptr : &found->second;
}

// Tesouro do modelo: o orcamento das cidades da nacao (a maior primeiro,
// ordem deterministica). Devolve o efetivamente pago.
double pay_from_government(WorldState& ws, const std::string& nation,
		double amount) {
	if (!(amount > 0.0)) {
		return 0.0;
	}
	std::vector<City*> cities;
	for (City& city : ws.cities) {
		if (city.nation == nation) {
			cities.push_back(&city);
		}
	}
	std::sort(cities.begin(), cities.end(), [](const City* a, const City* b) {
		if (a->simulation_population != b->simulation_population) {
			return a->simulation_population > b->simulation_population;
		}
		return a->id < b->id;
	});
	double paid = 0.0;
	for (City* city : cities) {
		if (paid >= amount) {
			break;
		}
		const double take = treasury::take_budget(*city, amount - paid);
		paid += take;
	}
	return paid;
}

} // namespace

// Dívida pública carregada pelo BC da moeda (ou pelo exterior quando a nação
// não tem BC: dolarizado/sem moeda própria). Conserva dinheiro: com BC, ele
// emite o valor creditado ao banco e o título entra na carteira dele; sem BC,
// o título fica com o SETOR EXTERIOR, pago da posição externa (`foreign_cash`,
// que pode ficar negativa por desenho, como na C4) e registrado em
// `external_bonds` (claim do credor em `Ledger.external_claims`). A ponta do
// credor é obrigatória: sem ela `financial_sum = −valor` e o tick é revertido.
double rescue_with_debt(WorldState& ws, const std::string& nation,
		double amount, bool* out_emitted) {
	if (out_emitted != nullptr) {
		*out_emitted = false;
	}
	if (!(amount > 0.0)) {
		return 0.0;
	}
	// B5a (fronteira): o resgate e' quantizado UMA vez. O titulo, a emissao e a
	// posicao externa (dolarizado) usam o MESMO `Money` que o chamador credita
	// ao banco - antes o `foreign_cash` saia arredondado e o credito ficava com
	// a fracao de tick.
	const Money rescue_money = port_to_money(amount);
	amount = port_to_double(rescue_money);
	if (!(amount > 0.0)) {
		return 0.0;
	}
	ws.gov_bonds[nation] += rescue_money;
	const std::string code = currency_of(ws, nation);
	const bool lender = !code.empty()
		&& std::find(ws.fx_no_policy_nations.begin(),
			ws.fx_no_policy_nations.end(), nation)
			== ws.fx_no_policy_nations.end();
	// Moeda com BC, mas SEM estado monetário salvo: não há carteira do BC nem
	// emissão registrada possível. O título vai para o exterior (nunca um
	// `emission_today` sem o título correspondente).
	MonetaryState* state = lender ? monetary_of(ws, code) : nullptr;
	if (state != nullptr) {
		state->emission += amount;
		state->emission_today += amount;
		state->securities += amount;
		ws.emission_today += amount;
		if (out_emitted != nullptr) {
			*out_emitted = true;
		}
		return amount;
	}
	// Sem BC: o Tesouro toma do exterior (posição externa). O dinheiro sai da
	// posição do exterior e entra no banco (soma zero); o título é o claim do
	// credor.
	ws.external_bonds[nation] += amount;
	// R3.0 (sonda): titulo externo da C6 resgatado com o fantasma pagando.
	ws.r3.note("external_bond_rescue", nation, amount);
	ws.foreign_cash -= rescue_money;
	// R3e: o exterior financia o resgate (entrada de capital KA +amount;
	// dF = -amount, X cai).
	bop::note_x(ws, nation, "external_bond", -amount, 0.0, amount);
	return amount;
}

namespace {

std::string join_kind(const std::vector<std::string>& parts) {
	std::string out;
	for (const std::string& part : parts) {
		if (part.empty()) {
			continue;
		}
		if (!out.empty()) {
			out += "+";
		}
		out += part;
	}
	return out.empty() ? "none" : out;
}

// --- R2c: resolucao com leilao, charter e cascata -------------------------
bool resolution_enabled(const WorldState& ws) {
	return ws.banks_rework.enabled && ws.banks_rework.resolution;
}

} // namespace

// PIB anual do MODELO por nacao (bank_seed) e receita mensal declarada das
// regioes (CityGov.target_revenue_month). Ausencia = 0, nunca completada.
double nation_gdp(const WorldState& ws, const std::string& nation) {
	const auto found = ws.bank_seed.nations.find(nation);
	if (found == ws.bank_seed.nations.end()) {
		return 0.0;
	}
	return std::max(0.0, found->second.model_gdp_annual);
}

namespace {

double nation_monthly_revenue(const WorldState& ws,
		const std::string& nation) {
	double total = 0.0;
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		if (ws.cities[index].nation != nation) {
			continue;
		}
		if (index < ws.city_gov.size()) {
			total += std::max(0.0,
				ws.city_gov[index].target_revenue_month);
		}
	}
	return total;
}

// Teto do charter: min(max_pct_gdp x PIB, max_treasury_months x receita
// mensal). Uma perna ausente nao zera a outra; as duas ausentes = 0 (sem
// charter). O numero e' declarado no bloco `banks` do rework.json.
double charter_cap(const WorldState& ws, const std::string& nation) {
	const BanksRework& br = ws.banks_rework;
	bool has = false;
	double cap = 0.0;
	const double gdp = nation_gdp(ws, nation);
	if (gdp > kEps && br.charter_max_pct_gdp > 0.0) {
		cap = gdp * br.charter_max_pct_gdp;
		has = true;
	}
	const double revenue = nation_monthly_revenue(ws, nation);
	if (revenue > kEps && br.charter_max_treasury_months > 0.0) {
		const double leg = revenue * br.charter_max_treasury_months;
		cap = has ? std::min(cap, leg) : leg;
		has = true;
	}
	return has ? std::max(0.0, cap) : 0.0;
}

double government_cash_available(const WorldState& ws,
		const std::string& nation) {
	if (treasury::enabled(ws)) {
		return std::max(0.0, treasury::balance(ws, nation));
	}
	double total = 0.0;
	for (const City& city : ws.cities) {
		if (city.nation == nation) {
			total += std::max(0.0,
				port_to_double(city.government_budget));
		}
	}
	return total;
}

// Tesouro com caixa real quando a flag esta ON; sem ela, o orcamento
// municipal (dinheiro real) do caminho legado.
double pay_government(WorldState& ws, const std::string& nation,
		double amount) {
	if (!(amount > 0.0)) {
		return 0.0;
	}
	if (treasury::enabled(ws)) {
		return treasury::spend(ws, nation, amount);
	}
	return pay_from_government(ws, nation, amount);
}

// Austeridade do resgate: corta os LIMITES regionais (servicos + obras) pro
// rata pelo valor pago. So com o Tesouro ON: os contadores sao limite, nao
// caixa; no OFF eles sao dinheiro e cortar destruiria dinheiro.
//
// R2c: o corte do limite NAO e' despesa da cidade. `treasury::reconcile`
// mede o gasto pela queda do contador contra a abertura do intervalo; cortar
// o contador sem mover a abertura fazia a austeridade virar despesa fantasma
// e o Tesouro pagava duas vezes (o resgate + o corte), destruindo dinheiro sem
// contrapartida (dia 82 do gate de 365 d). A abertura acompanha o corte, entao
// a austeridade continua valendo como limite e o reconcile nao a cobra.
double apply_austerity(WorldState& ws, const std::string& nation,
		double amount) {
	if (!(amount > 0.0) || !treasury::enabled(ws)) {
		return 0.0;
	}
	double total = 0.0;
	for (const City& city : ws.cities) {
		if (city.nation == nation) {
			total += std::max(0.0, city.regional_budget_limit_month);
		}
	}
	if (total <= kEps) {
		return 0.0;
	}
	const double take = std::min(amount, total);
	const double factor = 1.0 - take / total;
	for (std::size_t index = 0; index < ws.cities.size(); ++index) {
		City& city = ws.cities[index];
		if (city.nation != nation) {
			continue;
		}
		city.regional_budget_limit_month = std::max(0.0,
			city.regional_budget_limit_month * factor);
		const double services_before = std::max(0.0,
			port_to_double(city.government_budget));
		city.government_budget = port_to_money(
			std::max(0.0, services_before * factor));
		city.regional_budget_open_services = std::max(0.0,
			city.regional_budget_open_services
				- (services_before
					- port_to_double(city.government_budget)));
		if (index < ws.city_gov.size()) {
			CityGov& gov = ws.city_gov[index];
			const double works_before =
				std::max(0.0, port_to_double(gov.cash));
			gov.cash = port_to_money(std::max(0.0, works_before * factor));
			city.regional_budget_open_works = std::max(0.0,
				city.regional_budget_open_works
					- (works_before - port_to_double(gov.cash)));
		}
	}
	return take;
}

// Sobra de caixa da liquidacao volta ao governo da nacao (nunca fica
// estacionada numa casca morta). Conserva: o dinheiro muda de dono.
void credit_government(WorldState& ws, const std::string& nation,
		Money amount) {
	if (amount.ticks <= 0) {
		return;
	}
	if (treasury::enabled(ws)) {
		ws.nation_treasury[nation] += amount;
		return;
	}
	City* best = nullptr;
	for (City& city : ws.cities) {
		if (city.nation != nation) {
			continue;
		}
		if (best == nullptr
				|| city.simulation_population > best->simulation_population
				|| (city.simulation_population == best->simulation_population
					&& city.id < best->id)) {
			best = &city;
		}
	}
	if (best != nullptr) {
		best->government_budget += amount;
	}
}

// M0 da moeda do banco (leitura por moeda; 0 = ausente).
double m0_of_nation(const WorldState& ws, const std::string& nation,
		double m0_total) {
	if (!(m0_total > 0.0)) {
		return 0.0;
	}
	const std::string code = currency_of(ws, nation);
	if (code.empty()) {
		return 0.0;
	}
	int index = -1;
	for (std::size_t slot = 0; slot < ws.currencies.size(); ++slot) {
		if (ws.currencies[slot].code == code) {
			index = static_cast<int>(slot);
			break;
		}
	}
	if (index < 0) {
		return 0.0;
	}
	const central_bank::MoneyAllocation money =
		central_bank::allocate_money(ws, m0_total);
	return index < static_cast<int>(money.by_currency.size())
		? std::max(0.0, money.by_currency[static_cast<std::size_t>(index)])
		: 0.0;
}

// Valvula de monetizacao <= 1% do M0/dia: mesma independencia e mesmo teto da
// C2b1, descontando o que o BC ja emitiu no dia. Devolve o efetivamente
// emitido; o titulo entra na carteira do BC e em `gov_bonds` (o
// `Bank::gov_bonds` continua 0: gancho da fase politica).
double rescue_with_valve(WorldState& ws, const std::string& nation,
		double amount, double m0_total, bool* out_emitted) {
	if (out_emitted != nullptr) {
		*out_emitted = false;
	}
	if (!(amount > 0.0)) {
		return 0.0;
	}
	const std::string code = currency_of(ws, nation);
	if (code.empty()) {
		return 0.0;
	}
	if (monetary::effective_independence(ws, code)
			!= central_bank::kIndependenceControlled) {
		return 0.0;
	}
	MonetaryState* state = monetary_of(ws, code);
	if (state == nullptr) {
		return 0.0;
	}
	const double m0 = m0_of_nation(ws, nation, m0_total);
	const double cap = monetary::kControlledEmissionShareOfM0 * m0;
	const double used = std::max(0.0, state->emission_today);
	const double headroom = std::max(0.0, cap - used);
	// D-143: a valvula quantiza o emitido UMA vez em ticks; o titulo, o caixa
	// que o chamador credita e o contador `emission_today` usam o MESMO
	// `Money` (antes o contador recebia a fracao sub-tick crua enquanto o
	// credito arredondava, e o invariante podia acusar 1 tick).
	const Money paid_money = port_to_money(std::min(amount, headroom));
	const double paid = port_to_double(paid_money);
	if (paid <= kEps) {
		return 0.0;
	}
	state->emission += paid;
	state->emission_today += paid;
	state->securities += paid;
	ws.emission_today += paid;
	ws.gov_bonds[nation] += paid_money;
	if (out_emitted != nullptr) {
		*out_emitted = true;
	}
	return paid;
}

bool has_other_present_bank(const WorldState& ws, const std::string& nation,
		const std::string& exclude_id) {
	for (const auto& row : ws.banks) {
		const Bank& bank = row.second;
		if (bank.id == exclude_id || bank.nation != nation) {
			continue;
		}
		if (bank.name_status != "present" || !bank.absorbed_into.empty()) {
			continue;
		}
		if (bank.resolved && bank.name_status != "present") {
			continue;
		}
		return true;
	}
	return false;
}

// --- R2c: sonda de dinheiro (so diagnostico, env `OGS_BANK_TRACE`) ----------
// Replica o `SimCore::money_total` termo a termo para medir o efeito de cada
// degrau do resolvedor no dinheiro do mundo. Nao muda estado nem regra: sem a
// variavel de ambiente nada e' calculado e nada e' impresso.
struct MoneyProbe {
	double total = 0.0;
	double sector = 0.0;
	double treasury = 0.0;
	double cities = 0.0;
	double groups = 0.0;
	double banks = 0.0;
	double fund = 0.0;
	double projects = 0.0;
	double citygov = 0.0;
};

bool bank_trace_on() {
	static const bool on = std::getenv("OGS_BANK_TRACE") != nullptr;
	return on;
}

MoneyProbe money_probe(const WorldState& ws) {
	MoneyProbe out;
	out.sector = port_to_double(ws.transport_cash)
		+ port_to_double(ws.foreign_cash)
		+ port_to_double(ws.construction_cash)
		+ port_to_double(ws.power_cash);
	// B1 (`power_fuel` ON): caixa proprio das usinas (0 no OFF). B6: ticks.
	for (const PowerPlant& plant : ws.power_plants) {
		out.sector += port_to_double(plant.cash);
	}
	out.treasury = treasury::total_balance(ws);
	for (const City& city : ws.cities) {
		if (!ws.national_treasury) {
			out.cities += port_to_double(city.pop.savings)
				+ port_to_double(city.firm_cash)
				+ port_to_double(city.service_cash)
				+ port_to_double(city.government_budget)
				+ port_to_double(city.capital_income_next)
				+ port_to_double(city.rent_income_next)
				+ port_to_double(city.region.cash);
		} else {
			out.cities += port_to_double(city.pop.savings)
				+ city.private_total()
				+ port_to_double(city.capital_income_next)
				+ port_to_double(city.rent_income_next)
				+ port_to_double(city.region.cash);
		}
	}
	for (const Group& group : ws.groups) {
		out.groups += port_to_double(group.cash);
	}
	// Usinas privadas: caixa da empresa no mesmo bucket de capital privado
	// (o total da sonda tem de fechar com o `money_total`). OFF = vazio.
	for (const EnergyCompany& company : ws.energy_companies) {
		out.groups += port_to_double(company.cash);
	}
	for (const auto& row : ws.banks) {
		out.banks += port_to_double(row.second.cash);
	}
	for (const auto& row : ws.deposit_insurance) {
		out.fund += port_to_double(row.second.fund);
	}
	for (const ConstructionProject& project : ws.construction_projects) {
		out.projects += port_to_double(project.reserved);
	}
	out.citygov = city_gov::money_total(ws);
	out.total = out.sector + out.treasury + out.cities + out.groups
		+ out.banks + out.fund + out.projects + out.citygov;
	return out;
}

void trace_step(const WorldState& ws, const std::string& bank,
		const char* step, const MoneyProbe& before, const MoneyProbe& after) {
	if (!bank_trace_on()) {
		return;
	}
	std::fprintf(stdout,
		"[bank-trace] day=%d bank=%s step=%s d_total=%.6f"
		" d_sector=%.6f d_treasury=%.6f d_cities=%.6f d_groups=%.6f"
		" d_banks=%.6f d_fund=%.6f d_projects=%.6f d_citygov=%.6f\n",
		ws.day, bank.c_str(), step, after.total - before.total,
		after.sector - before.sector, after.treasury - before.treasury,
		after.cities - before.cities, after.groups - before.groups,
		after.banks - before.banks, after.fund - before.fund,
		after.projects - before.projects, after.citygov - before.citygov);
}

// Marca e mede um degrau; sem a env ligada nao calcula nada.
void trace_probe_step(const WorldState& ws, const std::string& bank,
		const char* step, MoneyProbe& mark) {
	if (!bank_trace_on()) {
		return;
	}
	const MoneyProbe now = money_probe(ws);
	trace_step(ws, bank, step, mark, now);
	mark = now;
}

} // namespace

Policy policy(const WorldState& ws) {
	const BankCrisisPolicy& saved = ws.bank_crisis;
	Policy out;
	out.enabled = saved.enabled;
	out.capital_min = pick(saved.capital_min, kCapitalMinDefault);
	out.capital_cut_floor = saved.capital_cut_floor;
	out.liquidity_min = saved.liquidity_min;
	out.loss_scale = pick(saved.loss_scale, kLossScaleDefault);
	out.loss_ema_days = pick(saved.loss_ema_days, kLossEmaDaysDefault);
	out.confidence_start = pick(saved.confidence_start,
		kConfidenceStartDefault);
	out.smoothing = pick(saved.smoothing, kConfidenceSmoothingDefault);
	out.w_solvency = pick(saved.w_solvency, kWeightSolvencyDefault);
	out.w_liquidity = pick(saved.w_liquidity, kWeightLiquidityDefault);
	out.w_losses = pick(saved.w_losses, kWeightLossesDefault);
	out.w_contagion = pick(saved.w_contagion, kWeightContagionDefault);
	out.w_market = pick(saved.w_market, kWeightMarketDefault);
	out.run_threshold = pick(saved.run_threshold, kRunThresholdDefault);
	out.run_share = pick(saved.run_share, kRunShareDefault);
	out.flight_to_quality = saved.flight_to_quality > 0.0
		? saved.flight_to_quality : kFlightToQualityDefault;
	out.lolr_spread = pick(saved.lolr_spread, kLolrSpreadDefault);
	out.lolr_haircut = pick(saved.lolr_haircut, kLolrHaircutDefault);
	out.lolr_max_assets = pick(saved.lolr_max_assets,
		kLolrMaxAssetsDefault);
	out.insured_share = pick(saved.insured_share, kInsuredShareDefault);
	out.premium_daily = pick(saved.premium_daily, kPremiumDailyDefault);
	out.fund_target_ratio = pick(saved.fund_target_ratio,
		kFundTargetRatioDefault);
	out.capital_flight_share = saved.capital_flight_share > 0.0
		? saved.capital_flight_share : kCapitalFlightShareDefault;
	out.insolvency_tolerance = saved.insolvency_tolerance > 0.0
		? saved.insolvency_tolerance : kInsolvencyToleranceDefault;
	out.insolvency_tolerance_ratio =
		saved.insolvency_tolerance_ratio > 0.0
		? saved.insolvency_tolerance_ratio
		: kInsolvencyToleranceRatioDefault;
	out.treasury_debt_rescue = saved.treasury_debt_rescue;
	out.takeover_public = saved.takeover_public;
	return out;
}

Indicators indicators(const Bank& bank) {
	Indicators out;
	out.loans = std::max(0.0, port_to_double(bank.loans));
	out.arrears = std::max(0.0, bank.arrears);
	out.cash = std::max(0.0, port_to_double(bank.cash));
	out.deposits = bank::total_deposits(bank);
	out.capital = std::max(0.0, port_to_double(bank.capital));
	out.assets = out.cash + out.loans + out.arrears;
	out.equity = bank::equity(bank);
	out.capital_ratio = out.assets > kEps ? out.equity / out.assets : 0.0;
	out.liquidity_ratio = out.deposits > kEps
		? out.cash / out.deposits : 0.0;
	const double book = out.loans + out.arrears;
	out.npl_ratio = book > kEps ? out.arrears / book : 0.0;
	return out;
}

double credit_factor(const WorldState& ws, const Bank& bank) {
	const Policy pol = policy(ws);
	const Indicators ind = indicators(bank);
	if (ind.assets <= kEps) {
		return 1.0;
	}
	if (ind.capital_ratio >= pol.capital_min) {
		return 1.0;
	}
	if (pol.capital_min <= kEps) {
		return 1.0;
	}
	const double factor = ind.capital_ratio / pol.capital_min;
	return std::clamp(factor, clamp01(pol.capital_cut_floor), 1.0);
}

bool has_lender(const WorldState& ws, const std::string& nation) {
	if (nation.empty()) {
		return false;
	}
	if (std::find(ws.fx_no_policy_nations.begin(),
			ws.fx_no_policy_nations.end(), nation)
			!= ws.fx_no_policy_nations.end()) {
		return false;
	}
	// Sem moeda no estado nao ha banco central (ausencia declarada).
	return !currency_of(ws, nation).empty();
}

void register_event(WorldState& ws, const BankCrisisEvent& event) {
	ws.bank_crisis_events.push_back(event);
	ws.bank_crisis_events_total += 1;
	if (static_cast<int>(ws.bank_crisis_events.size()) > kEventRing) {
		ws.bank_crisis_events.erase(ws.bank_crisis_events.begin());
	}
}

// --- Choque de perda -------------------------------------------------------
namespace {

struct DepositRow {
	int index = -1;
	double debt = 0.0;
	double arrears = 0.0;
};

// Tomadores do banco NESTE momento. R2b1 (fix A1): o bail-in cobra quem deve
// A ESTE banco (claim por credor). O modo e' POR TOMADOR: grupo com claims e'
// cobrado pelo claim; grupo sem claim (save legado) continua no hash
// `lender()`, para a divida antiga nao sumir do servicing quando outro
// tomador cria claim.
//
// R2c: o leilao (passo 3 do plano) migra o claim para o comprador ANTES do
// bail-in. O snapshot e' tirado antes do leilao para que D_l continue
// cobrando quem devia a ESTE banco na quebra: o deposito de credito segue
// passivo do banco falido mesmo depois de vendida a carteira.
std::vector<DepositRow> collect_deposit_rows(const WorldState& ws,
		const Bank& bank) {
	std::vector<DepositRow> rows;
	const bool claims_mode = ws.banks_rework.enabled
		&& ws.banks_rework.deposits;
	for (int index = 0; index < static_cast<int>(ws.groups.size());
			++index) {
		const Group& group = ws.groups[static_cast<std::size_t>(index)];
		double debt = 0.0;
		double arrears = 0.0;
		if (claims_mode && !group.debt_claims.empty()) {
			for (const BankLoan& loan : group.debt_claims) {
				if (loan.bank_id == bank.id) {
					debt = std::max(0.0, port_to_double(loan.principal));
					arrears = std::max(0.0, loan.arrears);
					break;
				}
			}
		} else {
			const Bank* lender = bank::lender(ws, group);
			if (lender == nullptr || lender->id != bank.id) {
				continue;
			}
			debt = std::max(0.0, port_to_double(group.debt));
			arrears = std::max(0.0, group.credit_arrears);
		}
		const double claim = debt + arrears;
		if (claim <= kEps) {
			continue;
		}
		rows.push_back({index, debt, arrears});
	}
	return rows;
}

// Charge o corte de deposito nao segurado nos grupos tomadores, proporcional
// a divida e limitado pelo caixa de cada um. Devolve o total efetivamente
// cobrado (o que nao couber fica para o seguro/Tesouro).
double charge_depositors(WorldState& ws, const Bank& bank, double target,
		const std::vector<DepositRow>& rows) {
	if (!(target > 0.0)) {
		return 0.0;
	}
	double total = 0.0;
	for (const DepositRow& row : rows) {
		total += row.debt + row.arrears;
	}
	if (rows.empty() || total <= kEps) {
		return 0.0;
	}
	double charged = 0.0;
	// Duas passadas: a 1a cobra proporcional; a 2a redistribui o que sobrou
	// entre quem ainda tem caixa (deterministico pela ordem dos grupos).
	for (int pass = 0; pass < 2 && charged < target - kEps; ++pass) {
		double remaining = target - charged;
		double weight = 0.0;
		for (const DepositRow& row : rows) {
			const Group& group = ws.groups[static_cast<std::size_t>(
				row.index)];
			if (group.liquid_cash() > kEps) {
				weight += row.debt + row.arrears;
			}
		}
		if (weight <= kEps) {
			break;
		}
		for (const DepositRow& row : rows) {
			if (remaining <= kEps) {
				break;
			}
			Group& group = ws.groups[static_cast<std::size_t>(row.index)];
			if (group.liquid_cash() <= kEps) {
				continue;
			}
			const double share = (row.debt + row.arrears) / weight;
			const double take = std::min({ remaining * share,
				std::max(0.0, group.liquid_cash()) });
			if (take <= kEps) {
				continue;
			}
			group.pay_cash(take);
			charged += take;
			remaining -= take;
		}
	}
	return charged;
}

double charge_depositors(WorldState& ws, const Bank& bank, double target) {
	return charge_depositors(ws, bank, target,
		collect_deposit_rows(ws, bank));
}

// B5a: quantiza `units` UMA vez e devolve o `Money` que os dois lados do
// lancamento usam (baixa do claim e do ativo do banco). Clampa ao saldo; a
// perda de arredondamento e' de menos de 1 tick.
Money b5a_take(const Money& balance, double units) {
	Money amount = port_to_money(units);
	if (amount.ticks < 0) {
		amount = Money{};
	}
	const Money limit = balance.ticks > 0 ? balance : Money{};
	if (amount > limit) {
		amount = limit;
	}
	return amount;
}

} // namespace

double apply_loss(WorldState& ws, const std::string& bank_id, double amount) {
	const auto found = ws.banks.find(bank_id);
	if (found == ws.banks.end() || !(amount > 0.0)
			|| !std::isfinite(amount)) {
		return 0.0;
	}
	Bank& bank = found->second;
	// R2b1 (fix A1): com depositos a baixa e' POR CLAIM (o ativo do credor e'
	// o claim de cada tomador, grupo ou cidade). O modo e' POR TOMADOR:
	// tomador sem claim (save legado) continua no caminho antigo
	// (hash `lender()` para grupo, banco publico para a cidade), bit a bit.
	const bool claims_mode = ws.banks_rework.enabled
		&& ws.banks_rework.deposits;
	double book = 0.0;
	if (claims_mode) {
		for (const Group& group : ws.groups) {
			if (!group.debt_claims.empty()) {
				for (const BankLoan& claim : group.debt_claims) {
					if (claim.bank_id == bank.id) {
						book += std::max(0.0,
							port_to_double(claim.principal))
							+ std::max(0.0, claim.arrears);
						break;
					}
				}
				continue;
			}
			const Bank* lender = bank::lender(ws, group);
			if (lender != nullptr && lender->id == bank.id) {
				book += std::max(0.0, port_to_double(group.debt))
					+ std::max(0.0, group.credit_arrears);
			}
		}
		for (const City& city : ws.cities) {
			if (!city.firm_debt_claims.empty()) {
				for (const BankLoan& claim : city.firm_debt_claims) {
					if (claim.bank_id == bank.id) {
						book += std::max(0.0,
							port_to_double(claim.principal))
							+ std::max(0.0, claim.arrears);
						break;
					}
				}
				continue;
			}
			const Bank* public_bank = bank::find(ws, city.nation,
				bank::kRolePublic);
			if (public_bank != nullptr && public_bank->id == bank.id) {
				book += std::max(0.0, port_to_double(city.firm_debt))
					+ std::max(0.0, city.firm_credit_arrears);
			}
		}
	} else {
		for (Group& group : ws.groups) {
			const Bank* lender = bank::lender(ws, group);
			if (lender != nullptr && lender->id == bank.id) {
				book += std::max(0.0, port_to_double(group.debt))
					+ std::max(0.0, group.credit_arrears);
			}
		}
	}
	// R7.3 (QA R7.3 bloqueio 3): os contratos hipotecarios sao claims do
	// perfil no mesmo banco (`Bank::loans`/`arrears`); entram no book e sao
	// baixados junto dos claims de grupo/cidade para nao deixar claim orfao
	// na identidade (`bank.loans == grupo + cidade + quintis`).
	for (const CityHousing& house : ws.housing) {
		for (const CityHousingLoan& loan : house.housing_loans) {
			if (loan.bank_id != bank.id
					|| loan.state == HOUSING_LOAN_REPOSSESSED) {
				continue;
			}
			book += std::max(0.0, port_to_double(loan.principal))
				+ std::max(0.0, port_to_double(loan.arrears));
		}
	}
	const double loss = std::min({ amount, book,
		std::max(0.0, port_to_double(bank.loans))
			+ std::max(0.0, bank.arrears) });
	if (loss <= kEps) {
		return 0.0;
	}
	double written = 0.0;
	// R7.3: baixa pro rata dos contratos hipotecarios do credor. Mesma regua
	// do `write_claim`: principal e atraso caem na mesma razao do claim; o
	// `Money` baixado do contrato e do ativo do banco e o MESMO, e o agregado
	// do quintil (`stratum_debt`, que soma principal + atraso) baixa igual.
	const auto write_housing = [&]() {
		if (written >= loss - kEps) {
			return;
		}
		for (std::size_t ci = 0;
				ci < ws.housing.size() && ci < ws.cities.size(); ++ci) {
			if (written >= loss - kEps) {
				break;
			}
			CityHousing& house = ws.housing[ci];
			City& city = ws.cities[ci];
			for (CityHousingLoan& loan : house.housing_loans) {
				if (written >= loss - kEps) {
					break;
				}
				if (loan.bank_id != bank.id
						|| loan.state == HOUSING_LOAN_REPOSSESSED) {
					continue;
				}
				const double principal_units = std::max(0.0,
					port_to_double(loan.principal));
				const double arrears_units = std::max(0.0,
					port_to_double(loan.arrears));
				const double total = principal_units + arrears_units;
				if (total <= kEps) {
					continue;
				}
				double take = std::min(total,
					loss * (total / std::max(kEps, book)));
				if (written + take > loss) {
					take = loss - written;
				}
				if (take <= kEps) {
					continue;
				}
				const double share_arrears = arrears_units / total;
				double take_arrears = std::min(arrears_units,
					take * share_arrears);
				const Money arrears_cut = b5a_take(loan.arrears,
					take_arrears);
				take_arrears = port_to_double(arrears_cut);
				double take_debt = std::min(principal_units,
					take - take_arrears);
				if (take_debt < 0.0) {
					take_debt = 0.0;
				}
				const Money debt_cut = b5a_take(loan.principal,
					take_debt);
				const double debt_units = port_to_double(debt_cut);
				if (take_arrears + debt_units <= kEps) {
					continue;
				}
				loan.arrears -= arrears_cut;
				loan.principal -= debt_cut;
				if (loan.principal.ticks <= 0
						&& loan.arrears.ticks <= 0) {
					loan.principal = Money{};
					loan.arrears = Money{};
					loan.interest_carry = 0;
				}
				bank.arrears = std::max(0.0,
					bank.arrears - take_arrears);
				bank.loans -= b5a_take(bank.loans, debt_units);
				bank.writeoffs += take_arrears + debt_units;
				bank.loss_today += take_arrears + debt_units;
				written += take_arrears + debt_units;
				const int s = std::clamp(loan.stratum, 0,
					kIncomeStrata - 1);
				const Money cut = debt_cut + arrears_cut;
				if (city.pop.stratum_debt[s] > cut) {
					city.pop.stratum_debt[s] -= cut;
				} else {
					city.pop.stratum_debt[s] = Money{};
				}
			}
		}
	};
	if (claims_mode) {
		// A proporcao e' sobre o book do CREDOR; principal e juros vencidos
		// caem juntos na mesma razao do claim. `out_debt`/`out_arrears`
		// devolvem a parcela para o agregado do tomador; o principal sai em
		// `Money` EXATO (B5e) para o passivo baixar a mesma parcela em ticks.
		const auto write_claim = [&](BankLoan& claim, Money* out_debt,
				double* out_arrears) {
			*out_debt = Money{};
			*out_arrears = 0.0;
			const double total = std::max(0.0,
				port_to_double(claim.principal))
				+ std::max(0.0, claim.arrears);
			if (total <= kEps || written >= loss - kEps) {
				return;
			}
			double take = std::min(total,
				loss * (total / std::max(kEps, book)));
			if (written + take > loss) {
				take = loss - written;
			}
			if (take <= kEps) {
				return;
			}
			const double share_arrears = claim.arrears / total;
			const double take_arrears = std::min(
				std::max(0.0, claim.arrears), take * share_arrears);
			const double take_debt = std::min(
				std::max(0.0, port_to_double(claim.principal)),
				take - take_arrears);
			claim.arrears = std::max(0.0, claim.arrears - take_arrears);
			// B5a: principal baixado do claim e do ativo do banco com o MESMO
			// `Money`.
			const Money debt_cut = b5a_take(claim.principal, take_debt);
			const double debt_units = port_to_double(debt_cut);
			claim.principal -= debt_cut;
			// B5b (doc 3.1): claim baixado ate' zero descarta o carry.
			if (claim.principal.ticks <= 0 && claim.arrears <= 1e-9) {
				claim.interest_carry = 0;
			}
			bank.arrears = std::max(0.0, bank.arrears - take_arrears);
			bank.loans -= b5a_take(bank.loans, debt_units);
			bank.writeoffs += take_arrears + debt_units;
			bank.loss_today += take_arrears + debt_units;
			written += take_arrears + debt_units;
			*out_debt = debt_cut;
			*out_arrears = take_arrears;
		};
		// Tomador legado (sem claim): a baixa segue o agregado, na mesma
		// proporcao do book.
		const auto write_aggregate = [&](Money& debt, double& arrears) {
			const double total = std::max(0.0, port_to_double(debt))
				+ std::max(0.0, arrears);
			if (total <= kEps || written >= loss - kEps) {
				return;
			}
			double take = std::min(total,
				loss * (total / std::max(kEps, book)));
			if (written + take > loss) {
				take = loss - written;
			}
			if (take <= kEps) {
				return;
			}
			const double share_arrears = arrears / total;
			const double take_arrears = std::min(std::max(0.0, arrears),
				take * share_arrears);
			const double take_debt = std::min(
				std::max(0.0, port_to_double(debt)),
				take - take_arrears);
			arrears = std::max(0.0, arrears - take_arrears);
			const Money debt_cut = b5a_take(debt, take_debt);
			const double debt_units = port_to_double(debt_cut);
			debt -= debt_cut;
			bank.arrears = std::max(0.0, bank.arrears - take_arrears);
			bank.loans -= b5a_take(bank.loans, debt_units);
			bank.writeoffs += take_arrears + debt_units;
			bank.loss_today += take_arrears + debt_units;
			written += take_arrears + debt_units;
		};
		for (Group& group : ws.groups) {
			if (written >= loss - kEps) {
				break;
			}
			if (!group.debt_claims.empty()) {
				for (BankLoan& claim : group.debt_claims) {
					if (claim.bank_id != bank.id) {
						continue;
					}
					Money take_debt{};
					double take_arrears = 0.0;
					write_claim(claim, &take_debt, &take_arrears);
					group.debt = group.debt > take_debt
						? group.debt - take_debt : Money{};
					group.credit_arrears = std::max(0.0,
						group.credit_arrears - take_arrears);
					break;
				}
				continue;
			}
			const Bank* lender = bank::lender(ws, group);
			if (lender != nullptr && lender->id == bank.id) {
				write_aggregate(group.debt, group.credit_arrears);
			}
		}
		for (City& city : ws.cities) {
			if (written >= loss - kEps) {
				break;
			}
			if (!city.firm_debt_claims.empty()) {
				for (BankLoan& claim : city.firm_debt_claims) {
					if (claim.bank_id != bank.id) {
						continue;
					}
					Money take_debt{};
					double take_arrears = 0.0;
					write_claim(claim, &take_debt, &take_arrears);
					city.firm_debt = city.firm_debt > take_debt
						? city.firm_debt - take_debt : Money{};
					city.firm_credit_arrears = std::max(0.0,
						city.firm_credit_arrears - take_arrears);
					break;
				}
				continue;
			}
			const Bank* public_bank = bank::find(ws, city.nation,
				bank::kRolePublic);
			if (public_bank != nullptr && public_bank->id == bank.id) {
				// B5e: o agregado da cidade e' `Money`; a parcela baixada do
				// ativo do banco e do passivo e' o MESMO `Money` em ticks.
				const double total = std::max(0.0,
					port_to_double(city.firm_debt))
					+ std::max(0.0, city.firm_credit_arrears);
				if (total > kEps && written < loss - kEps) {
					double take = std::min(total,
						loss * (total / std::max(kEps, book)));
					if (written + take > loss) {
						take = loss - written;
					}
					const double share_arrears =
						city.firm_credit_arrears / total;
					const double take_arrears = std::min(
						std::max(0.0, city.firm_credit_arrears),
						take * share_arrears);
					const double take_debt = std::min(
						std::max(0.0, port_to_double(city.firm_debt)),
						take - take_arrears);
					city.firm_credit_arrears = std::max(0.0,
						city.firm_credit_arrears - take_arrears);
					const Money debt_cut = b5a_take(bank.loans, take_debt);
					const double debt_units = port_to_double(debt_cut);
					city.firm_debt = city.firm_debt > debt_cut
						? city.firm_debt - debt_cut : Money{};
					bank.arrears = std::max(0.0,
						bank.arrears - take_arrears);
					bank.loans -= debt_cut;
					bank.writeoffs += take_arrears + debt_units;
					bank.loss_today += take_arrears + debt_units;
					written += take_arrears + debt_units;
				}
			}
		}
		write_housing();
		return written;
	}
	for (Group& group : ws.groups) {
		if (written >= loss - kEps) {
			break;
		}
		const Bank* lender = bank::lender(ws, group);
		if (lender == nullptr || lender->id != bank.id) {
			continue;
		}
		const double claim = std::max(0.0, port_to_double(group.debt))
			+ std::max(0.0, group.credit_arrears);
		if (claim <= kEps) {
			continue;
		}
		const double share = claim / book;
		double take = std::min(claim, loss * share);
		if (written + take > loss) {
			take = loss - written;
		}
		const double share_arrears = group.credit_arrears / claim;
		const double take_arrears = std::min(group.credit_arrears,
			take * share_arrears);
		const double take_debt = std::min(
			port_to_double(group.debt), take - take_arrears);
		group.credit_arrears -= take_arrears;
		const Money debt_cut = b5a_take(group.debt, take_debt);
		const double debt_units = port_to_double(debt_cut);
		group.debt -= debt_cut;
		bank.arrears = std::max(0.0, bank.arrears - take_arrears);
		bank.loans -= b5a_take(bank.loans, debt_units);
		bank.writeoffs += take_arrears + debt_units;
		bank.loss_today += take_arrears + debt_units;
		written += take_arrears + debt_units;
	}
	write_housing();
	return written;
}

double apply_loss_share(WorldState& ws, const std::string& bank_id,
		double share) {
	const auto found = ws.banks.find(bank_id);
	if (found == ws.banks.end() || !(share > 0.0)) {
		return 0.0;
	}
	const double book = std::max(0.0, port_to_double(found->second.loans))
		+ std::max(0.0, found->second.arrears);
	return apply_loss(ws, bank_id, book * std::min(1.0, share));
}

// --- Resolucao -------------------------------------------------------------
// C6 legado: preservado bit a bit para `banks.resolution=false`.
double resolve_c6(WorldState& ws, const std::string& bank_id,
		const std::string& cause) {
	const auto found = ws.banks.find(bank_id);
	if (found == ws.banks.end()) {
		return 0.0;
	}
	Bank& bank = found->second;
	if (!bank.absorbed_into.empty()) {
		return 0.0;
	}
	// Uma liquidacao sem lastro nao se repete (nao ha o que cortar). Bail-in,
	// fundo ou Tesouro deixam o banco monitorado: se voltar a ficar insolvente
	// por nova perda, passa pela hierarquia de novo.
	if (bank.resolved && bank.resolution == "liquidation") {
		return 0.0;
	}
	const Policy pol = policy(ws);
	const Indicators ind = indicators(bank);
	const double tolerance = std::max(pol.insolvency_tolerance,
		ind.assets * pol.insolvency_tolerance_ratio);
	if (ind.equity >= -tolerance) {
		return 0.0;
	}
	const double gap0 = -ind.equity;
	double gap = gap0;
	BankCrisisEvent event;
	event.day = ws.day;
	event.bank = bank.id;
	event.nation = bank.nation;
	event.kind = "resolution";
	event.cause = cause;
	event.gap = gap0;
	std::vector<std::string> kinds;

	// 1. Acionistas: o capital e' um claim do dono; com patrimonio negativo o
	// claim ja vale zero. A baixa NAO fecha o rombo (o buraco e' contra os
	// depositos); o custo fica registrado.
	event.cost_shareholders = std::max(0.0, port_to_double(bank.capital));
	bank.capital = Money{};
	// Hook C5: se o banco tiver papel listado, ele e' baixado a zero (a C5
	// lista grupos, entao hoje isso nao acontece; a regra fica pronta).
	StockTicker* ticker = stock::find_ticker(ws, bank.id);
	if (ticker != nullptr && ticker->listed) {
		ticker->listed = false;
		ticker->price = 0.0;
		ticker->reason = "bank_resolution";
		ticker->delisted_day = ws.day;
	}

	// 2. Bail-in: deposito NAO segurado acima do teto sofre corte. O corte e'
	// cobrado do caixa dos tomadores (o dinheiro deles) e destroi o deposito:
	// conserva a soma e a variacao entra em `bank_money_today`.
	const double uninsured = ind.deposits
		* clamp01(1.0 - pol.insured_share);
	if (uninsured > kEps && gap > kEps) {
		double cut_total = 0.0;
		// R2a (QA M3, plano 9.2): o bail-in e' PRO RATA entre D_f e D_l. O
		// alvo nao segurado se reparte pela fatia de cada tipo no passivo; o
		// funding corta o claim do depositante (sem tocar em caixa) e o
		// deposito de credito mantem o caminho legado (corta o caixa do
		// tomador). O que o caixa do tomador nao cobrir continua no `gap` e vai
		// ao fundo/Tesouro - nao se inventa caixa.
		const double deposits_total = std::max(0.0, ind.deposits);
		const double funding_units = port_to_double(bank.deposits_funding);
		const double funding_share = deposits_total > kEps
			? std::clamp(funding_units / deposits_total, 0.0, 1.0)
			: 0.0;
		const double bailin_target = std::min(uninsured, gap);
		if (funding_share > 0.0 && funding_units > kEps) {
			const double funding_cut = bank::cut_funding_claims(ws, bank.id,
				bailin_target * funding_share);
			cut_total += funding_cut;
			gap -= funding_cut;
		}
		const double legacy = std::min(
			bailin_target * (1.0 - funding_share), gap);
		if (legacy > kEps) {
			double cut = charge_depositors(ws, bank, legacy);
			if (cut > kEps) {
				// B5a: o deposito de credito destruido e o corte registrado no
				// evento usam o MESMO valor quantizado.
				const Money burned = b5a_take(bank.deposits, cut);
				bank.deposits -= burned;
				cut = port_to_double(burned);
				cut_total += cut;
				gap -= cut;
			}
		}
		if (cut_total > kEps) {
			bank.bailin_cut += cut_total;
			event.cost_depositors = cut_total;
			kinds.push_back("bailin");
		}
	}

	// 3. Seguro de deposito: o fundo da nacao paga ate o saldo (e ate o teto
	// declarado). O pagamento ENTRA no banco (cobre o buraco), sem criar
	// dinheiro.
	if (gap > kEps) {
		DepositInsurance& fund = ws.deposit_insurance[bank.nation];
		const double insured = ind.deposits * clamp01(pol.insured_share);
		const Money pay_money = std::min(fund.fund,
			port_to_money(std::min(gap, insured)));
		const double pay = port_to_double(pay_money);
		if (pay > kEps) {
			fund.fund -= pay_money;
			fund.payouts += pay;
			fund.last_payout_day = ws.day;
			bank.cash += pay_money;
			bank.insured_payout += pay;
			event.cost_fund = pay;
			gap -= pay;
			kinds.push_back("insurance");
		}
	}

	// 4. Tesouro: primeiro o caixa do orcamento publico (transferencia).
	if (gap > kEps) {
		const double paid = pay_from_government(ws, bank.nation, gap);
		if (paid > kEps) {
			bank.cash += port_to_money(paid);
			bank.treasury_rescue += paid;
			event.cost_treasury += paid;
			gap -= paid;
			kinds.push_back("treasury");
		}
	}

	// 5. Divida publica carregada pelo BC (ou pelo exterior, sem BC). So com
	// a alavanca declarada; e' a monetizacao registrada do resgate.
	if (gap > kEps && pol.treasury_debt_rescue) {
		bool emitted = false;
		const double paid = rescue_with_debt(ws, bank.nation, gap, &emitted);
		if (paid > kEps) {
			bank.cash += port_to_money(paid);
			bank.treasury_rescue += paid;
			event.cost_treasury += paid;
			event.emission += emitted ? paid : 0.0;
			gap -= paid;
			// `treasury` ja entrou; nao duplica no rotulo.
		}
	}

	// 6. Incorporacao pelo banco publico: o residual vira perda do publico.
	if (gap > kEps && pol.takeover_public) {
		Bank* pub = nullptr;
		const auto pub_found = ws.banks.find(
			bank::bank_id(bank.nation, bank::kRolePublic));
		if (pub_found != ws.banks.end()
				&& pub_found->second.id != bank.id
				&& pub_found->second.absorbed_into.empty()) {
			pub = &pub_found->second;
		}
		if (pub != nullptr) {
			// Tomadores do banco quebrado (antes de a casca mudar de share).
			std::vector<int> borrowers;
			for (int index = 0; index < static_cast<int>(ws.groups.size());
					++index) {
				const Bank* lender = bank::lender(ws,
					ws.groups[static_cast<std::size_t>(index)]);
				if (lender != nullptr && lender->id == bank.id) {
					borrowers.push_back(index);
				}
			}
			pub->cash += bank.cash;
			pub->loans += bank.loans;
			pub->arrears += bank.arrears;
			pub->deposits += bank.deposits;
			pub->deposits_funding += bank.deposits_funding;
			pub->capital_target += bank.capital_target;
			if (port_to_double(bank.deposits_funding) > kEps) {
				// O claim do depositante acompanha o passivo: o dono passa a
				// ser o banco público (Σ claims == Σ D_f continua valendo).
				bank::reassign_claims(ws, bank.id, pub->id);
			}
			// R7.3: contratos hipotecarios e REO acompanham a incorporacao
			// (SO com o perfil ligado; C6 legado sem a flag fica bit a bit).
			if (ws.housing_credit) {
				bank::reassign_debt_claims(ws, bank.id, pub->id);
				bank::transfer_reo(bank, *pub);
			}
			pub->bc_borrowing += bank.bc_borrowing;
			pub->writeoffs += bank.writeoffs;
			pub->defaults += bank.defaults;
			pub->loans_count += bank.loans_count;
			pub->interest_income += bank.interest_income;
			pub->interest_expense += bank.interest_expense;
			pub->dividends += bank.dividends;
			pub->harvest_interest += bank.harvest_interest;
			pub->last_default_day = std::max(pub->last_default_day,
				bank.last_default_day);
			pub->last_dividend_day = std::max(pub->last_dividend_day,
				bank.last_dividend_day);
			const std::string pub_id = pub->id;
			// Casca: saldos zerados, share 0 (nao entra no sorteio de tomador).
			bank.cash = Money{};
			bank.loans = Money{};
			bank.arrears = 0.0;
			bank.deposits = Money{};
			bank.deposits_funding = Money{};
			bank.capital_target = 0.0;
			bank.bc_borrowing = 0.0;
			bank.share = 0.0;
			// Resolvido e absorvido: não está mais "em corrida hoje". O
			// acumulado de saques fica para a medição.
			bank.run_days = 0;
			// Acumulados JA copiados para o banco publico: a casca zera para
			// `bank::totals` nao contar duas vezes (writeoffs/defaults/
			// loans_count/juros/dividendos/juro da safra). A ANCORA da
			// resolucao continua na casca (`resolution`, `resolution_day`).
			bank.writeoffs = 0.0;
			bank.defaults = 0;
			bank.loans_count = 0;
			bank.interest_income = 0.0;
			bank.interest_expense = 0.0;
			bank.dividends = 0.0;
			bank.harvest_interest = Money{};
			bank.absorbed_into = pub_id;
			// Redistribui a participacao entre os bancos que sobraram na nacao.
			double share_sum = 0.0;
			for (auto& row : ws.banks) {
				if (row.second.nation == bank.nation
						&& row.second.absorbed_into.empty()
						&& row.first != bank.id) {
					share_sum += row.second.share;
				}
			}
			for (auto& row : ws.banks) {
				if (row.second.nation == bank.nation
						&& row.second.absorbed_into.empty()
						&& row.first != bank.id) {
					row.second.share = share_sum > kEps
						? row.second.share / share_sum
						: 1.0;
				}
			}
			// O tomador sortudo pode cair em outro banco depois da saida do
			// papel: move a divida para o novo credor para o par
			// banco<->grupo continuar batendo.
			for (int index : borrowers) {
				const Bank* chosen = bank::lender(ws,
					ws.groups[static_cast<std::size_t>(index)]);
				if (chosen == nullptr || chosen->id == pub_id
						|| chosen->id == bank.id) {
					continue;
				}
				Group& group = ws.groups[static_cast<std::size_t>(index)];
				const Money move_debt = b5a_take(group.debt,
					port_to_double(pub->loans));
				const double move_arrears = std::min(group.credit_arrears,
					std::max(0.0, pub->arrears));
				pub->loans -= move_debt;
				pub->arrears -= move_arrears;
				auto new_found = ws.banks.find(chosen->id);
				if (new_found == ws.banks.end()) {
					continue;
				}
				new_found->second.loans += move_debt;
				new_found->second.arrears += move_arrears;
			}
			event.cost_takeover = gap;
			gap = 0.0;
			kinds.push_back("takeover");
		}
	}

	// 7. Liquidacao (sem Tesouro/BC/banco publico): o residual fica declarado
	// no patrimonio negativo; nenhuma soma quebra porque os depositos nao sao
	// ativos de ninguem no livro (o dinheiro real esta com os depositantes).
	bank.resolved = true;
	bank.resolution_day = ws.day;
	bank.resolution = join_kind(kinds);
	if (kinds.empty()) {
		bank.resolution = "liquidation";
	}
	register_event(ws, event);
	return gap0;
}

// R2c: resolvedor novo (banks.resolution=true). A ordem e' a do plano rev3:
//   privado: leilao -> bail-in pro rata -> fundo -> charter com teto -> deserto;
//   publico: Tesouro (austeridade) -> leilao/bail-in/fundo -> valvula 1% M0 ->
//            liquidacao/deserto (sem charter).
// Todo ramo conserva dinheiro; claims de divida e funding migram JUNTO com a
// carteira/passivo (t200).
double resolve_r2(WorldState& ws, const std::string& bank_id,
		const std::string& cause, double m0_total) {
	const auto found = ws.banks.find(bank_id);
	if (found == ws.banks.end()) {
		return 0.0;
	}
	Bank& bank = found->second;
	if (!bank.absorbed_into.empty()) {
		return 0.0;
	}
	// Banco ja liquidado/deserto nao se repete.
	if (bank.resolved && (bank.resolution == "liquidation"
			|| bank.name_status != "present")) {
		return 0.0;
	}
	const Policy pol = policy(ws);
	const Indicators ind = indicators(bank);
	const double tolerance = std::max(pol.insolvency_tolerance,
		ind.assets * pol.insolvency_tolerance_ratio);
	if (ind.equity >= -tolerance) {
		return 0.0;
	}
	const double gap0 = -ind.equity;
	const bool is_public = bank.role == bank::kRolePublic;
	BankCrisisEvent event;
	event.day = ws.day;
	event.bank = bank.id;
	event.nation = bank.nation;
	event.kind = "resolution";
	event.cause = cause;
	event.gap = gap0;
	std::vector<std::string> kinds;
	// Sonda R2c: dinheiro do mundo antes e depois de cada degrau. Desligada
	// (sem a env) nao calcula nada: custo zero e nenhum efeito no mundo.
	MoneyProbe probe;
	if (bank_trace_on()) {
		probe = money_probe(ws);
	}
	const auto trace = [&](const char* step) {
		if (!bank_trace_on()) {
			return;
		}
		const MoneyProbe now = money_probe(ws);
		trace_step(ws, bank.id, step, probe, now);
		probe = now;
	};
	if (bank_trace_on()) {
		std::fprintf(stdout,
			"[bank-trace] day=%d bank=%s resolve_start gap=%.6f public=%d"
			" cash=%.6f loans=%.6f arrears=%.6f deposits=%.6f"
			" funding=%.6f borrowing=%.6f capital=%.6f\n",
			ws.day, bank.id.c_str(), gap0, is_public ? 1 : 0, bank.cash,
			port_to_double(bank.loans), bank.arrears,
			port_to_double(bank.deposits),
			port_to_double(bank.deposits_funding), bank.bc_borrowing,
			port_to_double(bank.capital));
	}

	// 1. Acionistas: capital do dono e' claim e ja vale zero.
	event.cost_shareholders = std::max(0.0, port_to_double(bank.capital));
	bank.capital = Money{};
	StockTicker* ticker = stock::find_ticker(ws, bank.id);
	if (ticker != nullptr && ticker->listed) {
		ticker->listed = false;
		ticker->price = 0.0;
		ticker->reason = "bank_resolution";
		ticker->delisted_day = ws.day;
	}

	double treasury_paid = 0.0;
	// D_l: snapshot dos tomadores ANTES do leilao (passo 3), que migra os
	// claims da carteira vendida para o comprador. O bail-in (passo 4) tem de
	// cobrar o caixa de quem devia a ESTE banco na quebra; reler o claim
	// depois do leilao acharia zero (o vendedor nao tem mais a carteira).
	const std::vector<DepositRow> bailin_rows =
		collect_deposit_rows(ws, bank);
	// 2. CASCATA PUBLICA: o Tesouro recapitaliza ate o saldo real, com a
	// austeridade regional declarada. Isto vem ANTES do bail-in (plano 5.4).
	if (is_public) {
		const double open_gap = std::max(0.0, -bank::equity(bank));
		if (open_gap > kEps) {
			const double available = government_cash_available(ws,
				bank.nation);
			const double want = std::min(open_gap, available);
			if (want > kEps) {
				const double paid = pay_government(ws, bank.nation, want);
				if (paid > kEps) {
					const Money injected = port_to_money(paid);
					bank.cash += injected;
					bank.capital += injected;
					bank.treasury_rescue += paid;
					event.cost_treasury += paid;
					event.recapitalized = true;
					event.austerity += apply_austerity(ws, bank.nation,
						paid);
					treasury_paid += paid;
					kinds.push_back("treasury");
				}
			}
		}
		if (-bank::equity(bank) <= tolerance) {
			bank.resolved = true;
			bank.resolution_day = ws.day;
			bank.resolution = join_kind(kinds);
			register_event(ws, event);
			return gap0;
		}
	}
	trace("cascade");

	// 3. LEILAO da carteira (loans + arrears), book inteiro, comprador
	// solvente por patrimonio decrescente. O comprador paga em CAIXA e herda
	// o ativo e o claim de divida do tomador; o passivo fica com o falido.
	const double book = std::max(0.0, port_to_double(bank.loans))
		+ std::max(0.0, bank.arrears);
	if (book > kEps) {
		struct Candidate {
			Bank* bank = nullptr;
			double equity = 0.0;
			std::string id;
		};
		std::vector<Candidate> candidates;
		for (auto& row : ws.banks) {
			Bank& buyer = row.second;
			if (&buyer == &bank || !buyer.absorbed_into.empty()
					|| buyer.resolved
					|| buyer.name_status != "present"
					|| buyer.role == bank::kRolePublic) {
				continue;
			}
			const double eq = bank::equity(buyer);
			if (eq <= kEps || port_to_double(buyer.cash) <= kEps) {
				continue;
			}
			candidates.push_back({&buyer, eq, buyer.id});
		}
		std::sort(candidates.begin(), candidates.end(),
			[](const Candidate& a, const Candidate& b) {
				if (a.equity != b.equity) {
					return a.equity > b.equity;
				}
				return a.id < b.id;
			});
		const auto sell_to = [&](Bank& buyer, double discount,
				bool public_buyer) {
			const double price = book * (1.0 - discount);
			const Money price_money = port_to_money(price);
			buyer.cash = std::max(Money{}, buyer.cash - price_money);
			bank.cash += price_money;
			buyer.loans += bank.loans;
			buyer.arrears += bank.arrears;
			bank.loans = Money{};
			bank.arrears = 0.0;
			bank::reassign_debt_claims(ws, bank.id, buyer.id);
			// R7.3: o REO da retomada acompanha a carteira vendida.
			bank::transfer_reo(bank, buyer);
			event.buyer = buyer.id;
			event.auction_book = book;
			event.auction_price = port_to_double(price_money);
			kinds.push_back(public_buyer ? "auction_public" : "auction");
		};
		bool sold = false;
		for (Candidate& candidate : candidates) {
			const double price = book
				* (1.0 - ws.banks_rework.auction_discount_private);
			if (port_to_double(candidate.bank->cash) + kEps >= price) {
				sell_to(*candidate.bank,
					ws.banks_rework.auction_discount_private, false);
				sold = true;
				break;
			}
		}
		if (!sold && !is_public) {
			// O publico compra por ULTIMO, com desagio maior.
			Bank* pub = nullptr;
			const auto pub_found = ws.banks.find(
				bank::bank_id(bank.nation, bank::kRolePublic));
			if (pub_found != ws.banks.end()
					&& pub_found->second.id != bank.id
					&& pub_found->second.absorbed_into.empty()
					&& !pub_found->second.resolved
					&& pub_found->second.name_status == "present") {
				pub = &pub_found->second;
			}
			if (pub != nullptr) {
				const double price = book
					* (1.0 - ws.banks_rework.auction_discount_public);
				if (port_to_double(pub->cash) + kEps >= price) {
					sell_to(*pub,
						ws.banks_rework.auction_discount_public, true);
					sold = true;
				}
			}
		}
		if (!sold) {
			// Sem comprador: o book e' baixado (perda reconhecida). O claim de
			// divida do tomador cai junto (apply_loss), nunca fica orfao.
			apply_loss(ws, bank.id, book);
		}
	}
	trace("auction");

	// 4. Bail-in pro rata D_f/D_l do deposito NAO segurado, limitado ao
	// rombo de caixa (o que o caixa nao cobre). D_f corta o claim; D_l corta
	// o caixa do tomador (proxy do deposito de credito).
	double shortfall = std::max(0.0, bank::total_deposits(bank)
		+ std::max(0.0, bank.bc_borrowing)
		- std::max(0.0, port_to_double(bank.cash)));
	if (shortfall > kEps) {
		const double uninsured = ind.deposits
			* clamp01(1.0 - pol.insured_share);
		const double target = std::min(uninsured, shortfall);
		if (target > kEps) {
			const double deposits_total = std::max(0.0, ind.deposits);
			const double funding_units = port_to_double(bank.deposits_funding);
			const double funding_share = deposits_total > kEps
				? std::clamp(funding_units / deposits_total,
					0.0, 1.0)
				: 0.0;
			double cut_total = 0.0;
			if (funding_share > 0.0 && funding_units > kEps) {
				const double cut = bank::cut_funding_claims(ws, bank.id,
					target * funding_share);
				cut_total += cut;
				shortfall -= cut;
				if (bank_trace_on()) {
					std::fprintf(stdout,
						"[bank-trace] day=%d bank=%s bailin_funding"
						" cut=%.6f target=%.6f funding=%.6f\n",
						ws.day, bank.id.c_str(), cut, target,
						funding_units);
				}
			}
			const double legacy = std::min(
				target * (1.0 - funding_share), shortfall);
			if (legacy > kEps) {
				double cut = charge_depositors(ws, bank, legacy,
					bailin_rows);
				if (bank_trace_on()) {
					std::fprintf(stdout,
						"[bank-trace] day=%d bank=%s bailin_legacy"
						" cut=%.6f legacy=%.6f deposits_before=%.6f"
						" rows=%d\n",
						ws.day, bank.id.c_str(), cut, legacy,
						port_to_double(bank.deposits),
						static_cast<int>(bailin_rows.size()));
				}
				if (cut > kEps) {
					const Money burned = b5a_take(bank.deposits, cut);
					bank.deposits -= burned;
					cut = port_to_double(burned);
					cut_total += cut;
					shortfall -= cut;
				}
			}
			if (cut_total > kEps) {
				bank.bailin_cut += cut_total;
				event.cost_depositors += cut_total;
				kinds.push_back("bailin");
			}
		}
	}
	trace("bailin");

	// 5. Fundo garantidor ate o saldo e o teto segurado.
	if (shortfall > kEps) {
		DepositInsurance& fund = ws.deposit_insurance[bank.nation];
		const double insured = ind.deposits * clamp01(pol.insured_share);
		const Money pay_money = std::min(fund.fund,
			port_to_money(std::min(shortfall, insured)));
		const double pay = port_to_double(pay_money);
		if (pay > kEps) {
			fund.fund -= pay_money;
			fund.payouts += pay;
			fund.last_payout_day = ws.day;
			bank.cash += pay_money;
			bank.insured_payout += pay;
			event.cost_fund += pay;
			shortfall -= pay;
			kinds.push_back("insurance");
		}
	}
	trace("insurance");

	// 6. Privado: charter publico emergencial com TETO de custo pago pelo
	// Tesouro. Acima do teto (ou sem caixa) = deserto. Publico: a valvula de
	// monetizacao <= 1% M0/dia (nunca o `rescue_with_debt` sem limite).
	if (shortfall > kEps && !is_public) {
		const double cap = charter_cap(ws, bank.nation);
		event.charter_cap = cap;
		if (cap > kEps && shortfall <= cap + kEps) {
			const double available = government_cash_available(ws,
				bank.nation);
			if (available + kEps >= shortfall) {
				const double paid = pay_government(ws, bank.nation,
					shortfall);
				if (paid + kEps >= shortfall) {
					bank.cash += port_to_money(paid);
					bank.treasury_rescue += paid;
					event.cost_treasury += paid;
					event.charter_cost = paid;
					event.austerity += apply_austerity(ws, bank.nation,
						paid);
					treasury_paid += paid;
					shortfall = std::max(0.0, shortfall - paid);
					kinds.push_back("charter");
				}
			}
		}
	} else if (shortfall > kEps && is_public) {
		bool emitted = false;
		const double paid = rescue_with_valve(ws, bank.nation, shortfall,
			m0_total, &emitted);
		if (paid > kEps) {
			bank.cash += port_to_money(paid);
			bank.treasury_rescue += paid;
			event.cost_treasury += paid;
			event.emission += emitted ? paid : 0.0;
			shortfall = std::max(0.0, shortfall - paid);
			kinds.push_back("valve");
		}
	}
	trace("charter_valve");

	// 7. Charter concretizado: banco privado recapitalizado pelo Tesouro
	// passa ao banco publico (cria/reusa o papel), levando caixa, carteira e
	// os DOIS tipos de claim juntos.
	if (shortfall <= kEps && !is_public && treasury_paid > kEps) {
		Bank& pub = bank::ensure(ws, bank.nation, bank::kRolePublic);
		if (pub.id != bank.id) {
			pub.cash += bank.cash;
			pub.loans += bank.loans.ticks > 0 ? bank.loans : Money{};
			pub.arrears += std::max(0.0, bank.arrears);
			pub.deposits += bank.deposits.ticks > 0
				? bank.deposits : Money{};
			pub.deposits_funding += bank.deposits_funding.ticks > 0
				? bank.deposits_funding : Money{};
			pub.bc_borrowing += std::max(0.0, bank.bc_borrowing);
			pub.capital_target += bank.capital_target;
			pub.capital += port_to_money(treasury_paid);
			bank::reassign_claims(ws, bank.id, pub.id);
			bank::reassign_debt_claims(ws, bank.id, pub.id);
			// R7.3: REO acompanha o charter/absorcao (spec 5.3: nao some).
			bank::transfer_reo(bank, pub);
			pub.name_status = "present";
			pub.owner_kind = "state";
			pub.charter = "chartered_in_crisis";
			// Casca: saldos zerados, share 0; ancora da resolucao fica nela.
			bank.cash = Money{};
			bank.loans = Money{};
			bank.arrears = 0.0;
			bank.deposits = Money{};
			bank.deposits_funding = Money{};
			bank.bc_borrowing = 0.0;
			bank.capital_target = 0.0;
			bank.share = 0.0;
			bank.name_status = "none";
			bank.charter = "none";
			bank.absorbed_into = pub.id;
			bank.run_days = 0;
			// R2c: renormaliza DEPOIS de marcar a casca como absorvida; a
			// participacao do papel extinto sai do bolo e as restantes fecham 1
			// (antes a casca ainda contava e a fatia de papel novo ficava orfa).
			bank::refresh_shares(ws, bank.nation);
		}
	}

	trace("charter_transfer");
	if (shortfall <= kEps) {
		bank.resolved = true;
		bank.resolution_day = ws.day;
		bank.resolution = join_kind(kinds);
		register_event(ws, event);
		if (bank_trace_on()) {
			std::fprintf(stdout,
				"[bank-trace] day=%d bank=%s resolve_done kinds=%s"
				" shortfall=0 cash=%.6f deposits=%.6f"
				" treasury_paid=%.6f\n",
				ws.day, bank.id.c_str(), bank.resolution.c_str(),
				bank.cash, port_to_double(bank.deposits), treasury_paid);
		}
		return gap0;
	}

	// 8. Nao ha socorro suficiente: liquidacao (e deserto se nao sobrar
	// nenhum banco presente na nacao). Paga o funding com o caixa pro rata,
	// corta o resto dos claims e baixa D_l: nada de dinheiro inventado.
	const bool desert = !has_other_present_bank(ws, bank.nation, bank.id);
	if (ws.banks_rework.deposits) {
		deposit::link(ws);
		// R2c (QA t206): pro rata com SNAPSHOT. A razao de cobertura e' fixa
		// no inicio da liquidacao (`cash / D_f`, teto 1) e cada claim recebe
		// `claim x razao`. A formula sequencial antiga deixava um claim maior
		// que D_f drenar o caixa inteiro e os seguintes ficarem sem nada.
		const double start_cash = std::max(0.0,
			port_to_double(bank.cash));
		const double start_funding = std::max(0.0,
			port_to_double(bank.deposits_funding));
		const double cover_ratio = start_funding > kEps
			? std::min(1.0, start_cash / start_funding) : 0.0;
		for (City& city : ws.cities) {
			for (City::BankAccount& account : city.bank_accounts) {
				if (account.bank_id != bank.id) {
					continue;
				}
				const auto pay_leg = [&](Money& claim, bool firm) {
					const double claim_units = std::max(0.0,
						port_to_double(claim));
					if (claim_units <= kEps
							|| port_to_double(bank.cash) <= kEps
							|| cover_ratio <= 0.0) {
						return;
					}
					const double covered = std::min(claim_units * cover_ratio,
						port_to_double(bank.cash));
					if (covered <= kEps) {
						return;
					}
					// B5a: claim, D_f e caixa do banco com o MESMO `Money`.
					const Money ticks = b5a_take(claim, covered);
					const double paid = port_to_double(ticks);
					claim -= ticks;
					bank.cash = std::max(Money{}, bank.cash - ticks);
					bank.deposits_funding -= b5a_take(
						bank.deposits_funding, paid);
					if (firm) {
						city.firm_sub += ticks;
						city.firm_cash = city.firm_sub;
					} else {
						city.service_sub += ticks;
						city.service_cash = city.service_sub;
					}
					city.private_cash += ticks;
				};
				pay_leg(account.firm, true);
				pay_leg(account.service, false);
			}
		}
		for (Group& group : ws.groups) {
			const double bank_deposit = port_to_double(group.bank_deposit);
			if (group.deposit_bank_id != bank.id
					|| bank_deposit <= kEps) {
				continue;
			}
			const double covered = std::min(bank_deposit * cover_ratio,
				port_to_double(bank.cash));
			if (covered <= kEps) {
				continue;
			}
			// B5a: claim do grupo, D_f e caixa com o MESMO `Money`.
			const Money ticks = b5a_take(group.bank_deposit, covered);
			const double paid = port_to_double(ticks);
			group.bank_deposit -= ticks;
			bank.cash = std::max(Money{}, bank.cash - ticks);
			bank.deposits_funding -= b5a_take(bank.deposits_funding, paid);
			// D-139 (leva 2): o grupo recebe o MESMO `Money` sacado.
			group.cash += ticks;
		}
	}
	bank::cut_funding_claims(ws, bank.id,
		port_to_double(bank.deposits_funding));
	trace("liquidation_cut_funding");
	// D_l NAO e' zerado: o deposito de credito e' passivo/claim do tomador.
	// Zerar a divida sem cobrar o caixa quebraria `money_total == antes +
	// bank_money_today`; o banco fica como casca com patrimonio negativo
	// (mesma convencao da liquidacao C6). O bail-in ja cortou a fatia nao
	// segurada; o resto permanece como claim nao pago.
	//
	// R2c (QA t206): a sobra depois do funding NAO vai direto ao governo.
	// Segue a ordem do plano (leilao -> bail-in -> fundo -> Tesouro): o
	// fundo de seguro recupera primeiro o que pagou por ESTE banco
	// (sub-rogacao); so o residual fica com o Tesouro, o credor residual.
	if (bank.cash.ticks > 0 && bank.insured_payout > kEps) {
		DepositInsurance& fund = ws.deposit_insurance[bank.nation];
		const Money back_money = std::min(bank.cash,
			port_to_money(bank.insured_payout));
		const double back = port_to_double(back_money);
		fund.fund += back_money;
		bank.insured_payout = std::max(0.0, bank.insured_payout - back);
		bank.cash -= back_money;
	}
	if (bank.cash.ticks > 0) {
		credit_government(ws, bank.nation, bank.cash);
		bank.cash = Money{};
	}
	// R7.3 (QA R7.3 bloqueio 3): a liquidacao baixa os contratos hipotecarios
	// remanescentes do banco (mesma escrituracao dos demais claims) para a
	// identidade `bank.loans == grupo + cidade + quintis` fechar sem orfaos.
	for (std::size_t ci = 0;
			ci < ws.housing.size() && ci < ws.cities.size(); ++ci) {
		CityHousing& house = ws.housing[ci];
		City& city = ws.cities[ci];
		for (CityHousingLoan& loan : house.housing_loans) {
			if (loan.bank_id != bank.id
					|| loan.state == HOUSING_LOAN_REPOSSESSED) {
				continue;
			}
			const Money principal = loan.principal.ticks > 0
				? loan.principal : Money{};
			const Money arrears = loan.arrears.ticks > 0
				? loan.arrears : Money{};
			if (principal.ticks <= 0 && arrears.ticks <= 0) {
				continue;
			}
			const Money cut = principal + arrears;
			const int s = std::clamp(loan.stratum, 0, kIncomeStrata - 1);
			if (city.pop.stratum_debt[s] > cut) {
				city.pop.stratum_debt[s] -= cut;
			} else {
				city.pop.stratum_debt[s] = Money{};
			}
			loan.principal = Money{};
			loan.arrears = Money{};
			loan.interest_carry = 0;
			loan.days_overdue = 0;
			loan.state = HOUSING_LOAN_ACTIVE;
		}
	}
	// REO nao some (spec 5.3): migra para o banco sucessor presente da nacao
	// (preferindo o publico). Sem sucessor (deserto) fica no proprio banco,
	// que `reo_holder` continua alcancando enquanto houver unidade REO.
	Bank* reo_successor = nullptr;
	{
		const auto public_found = ws.banks.find(
			bank::bank_id(bank.nation, bank::kRolePublic));
		if (public_found != ws.banks.end()
				&& public_found->second.id != bank.id
				&& public_found->second.absorbed_into.empty()
				&& !public_found->second.resolved
				&& public_found->second.name_status == "present") {
			reo_successor = &public_found->second;
		}
		if (reo_successor == nullptr) {
			for (auto& row : ws.banks) {
				Bank& candidate = row.second;
				if (&candidate == &bank
						|| candidate.nation != bank.nation
						|| !candidate.absorbed_into.empty()
						|| candidate.resolved
						|| candidate.name_status != "present") {
					continue;
				}
				reo_successor = &candidate;
				break;
			}
		}
	}
	if (reo_successor != nullptr) {
		bank::transfer_reo(bank, *reo_successor);
	}
	bank.loans = Money{};
	bank.arrears = 0.0;
	bank.bc_borrowing = 0.0;
	bank.capital = Money{};
	bank.capital_target = 0.0;
	bank.share = 0.0;
	bank.name_status = "none";
	bank.charter = "none";
	// R2c: a participacao do papel liquidado nao pode ficar orfa. O dono do
	// papel perde no banco quebrado; a fatia e' CANCELADA e os bancos que
	// sobraram sao renormalizados para 1 (senao um papel criado depois aloca
	// so `20 % x soma das shares` e sobram acoes sem dono). Nacao sem nenhum
	// banco presente e' deserto: os 20 % vao para as familias em
	// `stock::default_holdings`.
	bank::refresh_shares(ws, bank.nation);
	bank.resolved = true;
	bank.resolution_day = ws.day;
	bank.run_days = 0;
	event.desert = desert;
	event.cost_takeover = std::max(0.0, shortfall);
	kinds.push_back(desert ? "desert" : "liquidation");
	bank.resolution = join_kind(kinds);
	register_event(ws, event);
	trace("resolve_end");
	if (bank_trace_on()) {
		std::fprintf(stdout,
			"[bank-trace] day=%d bank=%s resolve_done kinds=%s"
			" shortfall=%.6f cash=%.6f deposits=%.6f treasury_paid=%.6f\n",
			ws.day, bank.id.c_str(), bank.resolution.c_str(), shortfall,
			bank.cash, port_to_double(bank.deposits), treasury_paid);
	}
	return gap0;
}

double resolve(WorldState& ws, const std::string& bank_id,
		const std::string& cause, double m0_total) {
	if (resolution_enabled(ws)) {
		return resolve_r2(ws, bank_id, cause, m0_total);
	}
	return resolve_c6(ws, bank_id, cause);
}

// --- Fase do dia -----------------------------------------------------------
void phase(WorldState& ws, double m0_total) {
	const Policy pol = policy(ws);
	if (!pol.enabled) {
		return;
	}
	double deposits_before = 0.0;
	std::map<std::string, double> nation_deposits;
	for (const auto& row : ws.banks) {
		const Bank& bank = row.second;
		deposits_before += port_to_double(bank.deposits);
		nation_deposits[bank.nation] += bank::total_deposits(bank);
	}
	MoneyProbe phase_mark;
	if (bank_trace_on()) {
		phase_mark = money_probe(ws);
	}

	// 1. Premio do seguro de deposito: sai do caixa do banco, entra no fundo
	// da nacao (conserva dinheiro). O fundo tem alvo declarado por nacao; sem
	// caixa o banco nao paga (ausencia declarada).
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.resolved || !bank.absorbed_into.empty()
				|| bank::total_deposits(bank) <= kEps) {
			continue;
		}
		DepositInsurance& fund = ws.deposit_insurance[bank.nation];
		const double target = nation_deposits[bank.nation]
			* clamp01(pol.insured_share) * pol.fund_target_ratio;
		const double room = std::max(0.0,
			target - port_to_double(fund.fund));
		// O premio nao pode levar o patrimonio a negativo: um banco sem
		// capital (o mundo base da C4) pagaria o premio com o proprio buraco
		// e entraria em resolucao por centavos. Sem patrimonio nao ha premio
		// (ausencia declarada) — o fundo so acumula do que o banco ganhou.
		const Money premium_money = port_to_money(std::min({
			bank::total_deposits(bank) * pol.premium_daily,
			room, std::max(0.0, port_to_double(bank.cash)),
			std::max(0.0, bank::equity(bank)) }));
		const double premium = port_to_double(premium_money);
		if (premium <= kEps) {
			continue;
		}
		bank.cash -= premium_money;
		fund.fund += premium_money;
		fund.premiums += premium;
	}
	trace_probe_step(ws, "-", "phase_premium", phase_mark);

	// 2. Indicadores, perdas recentes e confianca. Contagio usa a confianca
	// do fecho ANTERIOR (duas passadas: leitura e atualizacao), para a ordem
	// do mapa nao mudar o resultado.
	std::map<std::string, double> confidence_before;
	std::map<std::string, int> nation_banks;
	std::map<std::string, double> nation_conf_sum;
	for (const auto& row : ws.banks) {
		const Bank& bank = row.second;
		if (bank.resolved || !bank.absorbed_into.empty()) {
			continue;
		}
		if (bank.loans.ticks <= 0 && bank.arrears <= kEps
				&& bank::total_deposits(bank) <= kEps
				&& port_to_double(bank.cash) <= kEps) {
			continue;
		}
		confidence_before[bank.id] = bank.confidence;
		nation_banks[bank.nation] += 1;
		nation_conf_sum[bank.nation] += bank.confidence;
	}
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (!bank.absorbed_into.empty()) {
			continue;
		}
		const Indicators ind = indicators(bank);
		const bool any = ind.assets > kEps || ind.deposits > kEps;
		if (!any) {
			continue;
		}
		bank.last_capital_ratio = ind.capital_ratio;
		bank.last_liquidity_ratio = ind.liquidity_ratio;
		bank.last_npl_ratio = ind.npl_ratio;
		// Referencia do depositante: o estado do PRIMEIRO fecho com posicao,
		// seguido para CIMA quando o banco melhora (capital novo, caixa que
		// entra). A confianca mede DETERIORACAO contra o melhor estado
		// conhecido, nao um nivel absoluto (ver `baseline_note`).
		if (!bank.baseline_seeded) {
			bank.open_capital_ratio = ind.capital_ratio;
			bank.open_liquidity_ratio = ind.liquidity_ratio;
			bank.baseline_seeded = true;
		} else {
			bank.open_capital_ratio = std::max(bank.open_capital_ratio,
				ind.capital_ratio);
			bank.open_liquidity_ratio = std::max(
				bank.open_liquidity_ratio, ind.liquidity_ratio);
		}
		// EMA da perda: a 1a perda entra inteira; depois k = 1/dias.
		const double k = pol.loss_ema_days > kEps
			? 1.0 / pol.loss_ema_days : 1.0;
		if (bank.loss_today > kEps) {
			if (!bank.loss_seeded) {
				bank.loss_ema = bank.loss_today;
				bank.loss_seeded = true;
			} else {
				bank.loss_ema += k * (bank.loss_today - bank.loss_ema);
			}
		} else {
			bank.loss_ema += k * (0.0 - bank.loss_ema);
		}
		bank.loss_today = 0.0;

		// Solvencia e liquidez RELATIVAS a referencia do banco: 1 = sem
		// deterioracao. Um banco que sempre teve patrimonio fino e caixa zero
		// (o mundo base da C4) nao perde confianca por isso; um choque que
		// derruba o indice contra a referencia perde.
		const double solvency = bank.open_capital_ratio > kEps
			? clamp01(ind.capital_ratio / bank.open_capital_ratio) : 1.0;
		const double liquidity = bank.open_liquidity_ratio > kEps
			? clamp01(ind.liquidity_ratio / bank.open_liquidity_ratio)
			: 1.0;
		const double loss_share = ind.assets > kEps
			? bank.loss_ema / ind.assets : 0.0;
		const double losses = pol.loss_scale > kEps
			? clamp01(1.0 - loss_share / pol.loss_scale) : 1.0;
		double contagion = 1.0;
		const auto count = nation_banks.find(bank.nation);
		if (count != nation_banks.end() && count->second > 1) {
			const double others = nation_conf_sum[bank.nation]
				- confidence_before[bank.id];
			contagion = clamp01(others / (count->second - 1));
		}
		double market = 1.0;
		const StockExchange* exchange = exchange_of(ws, bank.nation);
		if (exchange != nullptr) {
			market = clamp01((exchange->confidence - 0.65) / 0.70);
		}
		const double weight = pol.w_solvency + pol.w_liquidity + pol.w_losses
			+ pol.w_contagion + pol.w_market;
		double raw = 1.0;
		if (weight > kEps) {
			raw = (pol.w_solvency * solvency
				+ pol.w_liquidity * liquidity
				+ pol.w_losses * losses
				+ pol.w_contagion * contagion
				+ pol.w_market * market) / weight;
		}
		const double next = bank.confidence
			+ (raw - bank.confidence) * clamp01(pol.smoothing);
		bank.confidence = clamp01(next);
	}

	// 3. Corrida + emprestador de ultima instancia + fuga de capital.
	std::vector<std::string> ids;
	for (const auto& row : ws.banks) {
		ids.push_back(row.first);
	}
	for (const std::string& id : ids) {
		auto found = ws.banks.find(id);
		if (found == ws.banks.end()) {
			continue;
		}
		Bank& bank = found->second;
		if (!bank.absorbed_into.empty()) {
			continue;
		}
		if (port_to_double(bank.deposits) <= kEps
				|| bank.confidence >= pol.run_threshold) {
			bank.run_days = 0;
			continue;
		}
		const bool first = bank.run_days == 0;
		bank.run_days += 1;
		bank.last_run_day = ws.day;
		const double deposits_units = port_to_double(bank.deposits);
		const double requested = std::min(deposits_units,
			deposits_units * clamp01(pol.run_share));
		// Fuga de capital da matriz estrangeira: sai do caixa do proprio
		// banco e vai para a posicao do exterior (soma zero, nao mexe em
		// deposito). Antes do saque, para o redesconto cobrir a falta.
		double remitted = 0.0;
		if (bank.role == bank::kRoleForeign && bank.cash.ticks > 0
				&& pol.capital_flight_share > kEps) {
			// B5a (fronteira): quantiza UMA vez, limitado ao caixa do banco
			// (floor em ticks); o caixa debita e o exterior credita o MESMO
			// `Money`.
			const Money remitted_money = port_to_money_bounded(
				requested * clamp01(pol.capital_flight_share),
				port_to_double(bank.cash));
			remitted = port_to_double(remitted_money);
			if (remitted_money.ticks > 0) {
				bank.cash -= remitted_money;
				// R3.0 (sonda): remessa/fuga de capital para a matriz
				// estrangeira (credito no fantasma).
				ws.r3.note("bank_remittance", bank.nation, remitted);
				ws.foreign_cash += remitted_money;
				// R3e: fuga de capital (saida financeira KA -remitted;
				// dF = +remitted, X sobe).
				bop::note_x(ws, bank.nation, "capital_flight", remitted,
					0.0, -remitted);
				bank.capital_flight += remitted;
			}
		}
		// Redesconto: cobre o que falta de caixa para o saque, contra o
		// colateral da carteira, com o BC da moeda (dolarizado nao tem).
		double borrowed = 0.0;
		if (has_lender(ws, bank.nation)) {
			const double need = std::max(0.0,
				requested - port_to_double(bank.cash));
			if (need > kEps) {
				const Indicators ind = indicators(bank);
				const double collateral = (ind.loans + ind.arrears)
					* clamp01(pol.lolr_haircut);
				const double cap = std::min(collateral,
					ind.assets * clamp01(pol.lolr_max_assets));
				double headroom = std::max(0.0,
					cap - std::max(0.0, bank.bc_borrowing));
				// R2c (QA t206): o redesconto do C6 tambem e' emissao; fica
				// limitado pela MESMA valvula de 1% do M0/dia usada na
				// resolucao. Sem isso o LoLR contornava o teto.
				const double m0 = m0_of_nation(ws, bank.nation, m0_total);
				const double valve_cap =
					monetary::kControlledEmissionShareOfM0 * m0;
				MonetaryState* valve_state = monetary_of(ws,
					currency_of(ws, bank.nation));
				double valve_headroom = valve_cap;
				if (valve_state != nullptr) {
					valve_headroom = std::max(0.0, valve_cap
						- std::max(0.0, valve_state->emission_today));
				}
				headroom = std::min(headroom, valve_headroom);
				const Money borrowed_money =
					port_to_money(std::min(need, headroom));
				borrowed = port_to_double(borrowed_money);
				if (borrowed > kEps) {
					bank.cash += borrowed_money;
					bank.bc_borrowing += borrowed;
					bank.lolr_borrowed += borrowed;
					bank.lolr_days += 1;
					ws.emission_today += borrowed;
					MonetaryState* state = monetary_of(ws,
						currency_of(ws, bank.nation));
					if (state != nullptr) {
						state->emission += borrowed;
						state->emission_today += borrowed;
					}
				}
			}
		}
		const double paid = std::min(requested,
			std::max(0.0, port_to_double(bank.cash)));
		if (paid > kEps) {
			// Fuga para qualidade: parte vai ao banco publico da nacao (se
			// existir e nao for o proprio banco); o resto vira papel-moeda
			// (a reserva e' liberada e o M0 mantem a soma — muda a
			// composicao, como uma corrida de verdade).
			Bank* pub = nullptr;
			const auto pub_found = ws.banks.find(
				bank::bank_id(bank.nation, bank::kRolePublic));
			if (pub_found != ws.banks.end()
					&& pub_found->second.id != bank.id
					&& pub_found->second.absorbed_into.empty()
					&& pub_found->second.name_status != "none") {
				pub = &pub_found->second;
			}
			const double to_public = pub != nullptr
				? paid * clamp01(pol.flight_to_quality) : 0.0;
			const double to_cash = paid - to_public;
			// B5a: deposito destruido e caixa que sai com o MESMO `Money`.
			const Money withdrawn = b5a_take(bank.deposits, paid);
			const double paid_units = port_to_double(withdrawn);
			bank.deposits -= withdrawn;
			bank.cash -= withdrawn;
			if (to_public > kEps && pub != nullptr) {
				// Fuga para qualidade: deposito do publico e caixa com o MESMO
				// valor quantizado.
				const Money moved = port_to_money(to_public);
				pub->deposits += moved;
				pub->cash += moved;
			}
			bank.run_withdrawn += paid_units;
			bank.run_cash += to_cash;
			bank.run_public += to_public;
			if (first) {
				BankCrisisEvent event;
				event.day = ws.day;
				event.bank = bank.id;
				event.nation = bank.nation;
				event.kind = "run";
				event.cause = "confidence_below_threshold";
				event.lolr = borrowed;
				event.capital_flight = remitted;
				register_event(ws, event);
			}
		}
	}

	// 3b. Juro de penalidade do redesconto (SO o spread: a taxa basica ja e'
	// cobrada pela fase de credito da C3/C4). Mesma convencao do C3: pagar o
	// BC destroi reserva e reduz a divida registrada no dia.
	trace_probe_step(ws, "-", "phase_run", phase_mark);
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		if (bank.bc_borrowing <= kEps || bank.cash.ticks <= 0) {
			continue;
		}
		const double due = bank.bc_borrowing * pol.lolr_spread / kDaysPerYear;
		const Money paid_money = port_to_money(std::min(
			std::max(0.0, port_to_double(bank.cash)),
			std::max(0.0, due)));
		const double paid = port_to_double(paid_money);
		if (paid <= kEps) {
			continue;
		}
		bank.cash -= paid_money;
		bank.bc_borrowing -= paid;
		bank.interest_expense += paid;
		bank.lolr_interest += paid;
		ws.emission_today -= paid;
	}
	trace_probe_step(ws, "-", "phase_lolr_interest", phase_mark);

	// 4. Resolucao dos insolventes (patrimonio < 0). A casca absorvida nao
	// volta para a fila; um banco por vez, ordem do mapa (deterministica).
	for (const std::string& id : ids) {
		auto found = ws.banks.find(id);
		if (found == ws.banks.end()) {
			continue;
		}
		if (!found->second.absorbed_into.empty()) {
			continue;
		}
		// Uma liquidacao sem lastro nao se repete todo dia (nao ha o que
		// cortar); os demais casos podem voltar se houver nova perda.
		if (found->second.resolved
				&& found->second.resolution == "liquidation") {
			continue;
		}
		// R2c: banco deserto/liquidado nao volta para a fila.
		if (resolution_enabled(ws) && found->second.resolved
				&& found->second.name_status != "present") {
			continue;
		}
		// `resolve` aplica a tolerancia de materialidade (absoluta + razao
		// dos ativos); aqui so os negativos entram na fila.
		if (indicators(found->second).equity < 0.0) {
			resolve(ws, id, "equity_negative", m0_total);
		}
	}

	// 5. Variacao de deposito da fase de crise entra no dinheiro bancario do
	// dia (a conservacao do dia soma `bank_money_today`, como na C4).
	double deposits_after = 0.0;
	for (const auto& row : ws.banks) {
		deposits_after += port_to_double(row.second.deposits);
	}
	ws.bank_money_today += deposits_after - deposits_before;
	trace_probe_step(ws, "-", "phase_end", phase_mark);
	if (bank_trace_on()) {
		std::fprintf(stdout,
			"[bank-trace] day=%d phase_end deposits_delta=%.6f"
			" bank_money_today=%.6f emission_today=%.6f\n",
			ws.day, deposits_after - deposits_before,
			ws.bank_money_today, ws.emission_today);
	}
}

double probe_money_total(const WorldState& ws) {
	return money_probe(ws).total;
}

Totals totals(const WorldState& ws) {
	Totals out;
	for (const auto& row : ws.banks) {
		const Bank& bank = row.second;
		if (!bank.absorbed_into.empty()) {
			// Casca absorvida: sem saldo, mas os acumuladores de medição que
			// NÃO foram copiados ao banco público continuam aqui e entram UMA
			// vez no total (corrida, redesconto, seguro, bail-in, Tesouro e
			// fuga). Os copiados foram zerados na incorporação.
			out.capital_flight += bank.capital_flight;
			out.run_withdrawn += bank.run_withdrawn;
			out.run_cash += bank.run_cash;
			out.run_public += bank.run_public;
			out.lolr_borrowed += bank.lolr_borrowed;
			out.lolr_interest += bank.lolr_interest;
			out.insured_payout += bank.insured_payout;
			out.bailin_cut += bank.bailin_cut;
			out.treasury_rescue += bank.treasury_rescue;
			continue;
		}
		const bool any = bank.loans.ticks > 0 || bank.arrears > kEps
			|| bank::total_deposits(bank) > kEps || bank.cash.ticks > 0;
		if (!any) {
			continue;
		}
		out.banks += 1;
		out.confidence_sum += bank.confidence;
		out.confidence_min = std::min(out.confidence_min, bank.confidence);
		out.confidence_max = std::max(out.confidence_max, bank.confidence);
		out.capital_flight += bank.capital_flight;
		out.run_withdrawn += bank.run_withdrawn;
		out.run_cash += bank.run_cash;
		out.run_public += bank.run_public;
		out.lolr_borrowed += bank.lolr_borrowed;
		out.lolr_interest += bank.lolr_interest;
		out.insured_payout += bank.insured_payout;
		out.bailin_cut += bank.bailin_cut;
		out.treasury_rescue += bank.treasury_rescue;
		if (bank.run_days > 0) {
			out.runs += 1;
		}
		out.run_days += bank.run_days;
		if (bank.resolution_day >= 0) {
			out.resolved_markets += 1;
		}
	}
	// Resoluções: conta o dia de TODO banco, inclusive a casca absorvida pelo
	// banco público (a linha não tem saldo, mas a resolução aconteceu). Contar
	// no laço acima perdia a resolução no momento da incorporação.
	for (const auto& row : ws.banks) {
		if (row.second.resolution_day >= 0) {
			out.resolutions += 1;
		}
	}
	for (const auto& row : ws.deposit_insurance) {
		out.fund_total += port_to_double(row.second.fund);
		out.premiums += row.second.premiums;
		out.payouts += row.second.payouts;
	}
	out.events_total = ws.bank_crisis_events_total;
	return out;
}

void reset(WorldState& ws) {
	ws.deposit_insurance.clear();
	ws.bank_crisis_events.clear();
	ws.bank_crisis_events_total = 0;
	for (auto& row : ws.banks) {
		Bank& bank = row.second;
		bank.confidence = policy(ws).confidence_start;
		bank.loss_seeded = false;
		bank.loss_ema = 0.0;
		bank.loss_today = 0.0;
		bank.run_days = 0;
		bank.last_run_day = -1;
		bank.run_withdrawn = 0.0;
		bank.run_cash = 0.0;
		bank.run_public = 0.0;
		bank.lolr_borrowed = 0.0;
		bank.lolr_interest = 0.0;
		bank.lolr_days = 0;
		bank.insured_payout = 0.0;
		bank.bailin_cut = 0.0;
		bank.treasury_rescue = 0.0;
		bank.capital_flight = 0.0;
		bank.resolution_day = -1;
		bank.resolved = false;
		bank.resolution = "none";
		bank.absorbed_into.clear();
		bank.last_capital_ratio = 0.0;
		bank.last_liquidity_ratio = 0.0;
		bank.last_npl_ratio = 0.0;
		bank.baseline_seeded = false;
		bank.open_capital_ratio = 0.0;
		bank.open_liquidity_ratio = 0.0;
	}
}

void after_load(WorldState& ws, int version) {
	if (version < 34) {
		// v33 e anteriores nao tem estado de crise: bancos iniciam calmos
		// (confianca 1,0), sem fundo e sem eventos. Nada e inventado.
		ws.deposit_insurance.clear();
		ws.bank_crisis_events.clear();
		ws.bank_crisis_events_total = 0;
		for (auto& row : ws.banks) {
			Bank& bank = row.second;
			bank.confidence = policy(ws).confidence_start;
			bank.loss_seeded = false;
			bank.loss_ema = 0.0;
			bank.loss_today = 0.0;
			bank.run_days = 0;
			bank.last_run_day = -1;
			bank.resolved = false;
			bank.resolution = "none";
			bank.absorbed_into.clear();
			bank.resolution_day = -1;
			bank.baseline_seeded = false;
			bank.open_capital_ratio = 0.0;
			bank.open_liquidity_ratio = 0.0;
		}
	}
}

} // namespace bank_crisis
} // namespace ogs
